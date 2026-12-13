// OBM-32 sound engine (no JUCE): one patch played by 32 voices. Minimoog-style voice (3 oscillators, noise, mixer,
// contours, glide, osc 3 / LFO / noise modulation) with Oberheim Matrix-12 character: CEM3374-type oscillators
// (triangle, saw and pulse in any combination, VCO 2 sync), the Xpander / Matrix-12 15-mode filter (4 one-pole OTA
// stages, resonance feedback, modes by mixing the stage outputs), analog drift, the voice VCA and output coupling,
// the summing bus and the output stage with a choice of capacitors. A 16-slot modulation matrix, two LFOs per voice.
// Effects: chorus / flanger, delay, reverb (the 480L programs).
#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <array>
#include <vector>
#include <memory>
#include "Engine.h"        // Flexiverb building blocks: pv::Line, pv::Transformer
#include "L480Dsp.h"      // the 480L programs, for the reverb

namespace obm {

constexpr int kVoices = 32, kZones = 6, kModes = 15, kSlots = 16, kTick = 16;   // kTick: control step at 2x (scaled with the oversampling)
constexpr double kPi = 3.14159265358979323846;

inline const char* modeName (int m)
{
    static const char* n[kModes] = { "LP4", "LP3", "LP2", "LP1", "HP3", "HP2", "HP1", "BP4", "BP2", "N2", "PH3",
                                     "HP2+LP1", "HP3+LP1", "N2+LP1", "PH3+LP1" };
    return n[std::clamp (m, 0, kModes - 1)];
}
// output = sum c[i] * y[i], y0 = the filter input after the resonance feedback, y1..y4 the four stage outputs
inline const float* modeMix (int m)
{
    static const float c[kModes][5] = {
        { 0, 0, 0, 0, 1 }, { 0, 0, 0, 1, 0 }, { 0, 0, 1, 0, 0 }, { 0, 1, 0, 0, 0 },
        { 1, -3, 3, -1, 0 }, { 1, -2, 1, 0, 0 }, { 1, -1, 0, 0, 0 },
        { 0, 0, 4, -8, 4 }, { 0, 2, -2, 0, 0 }, { 1, -2, 2, 0, 0 }, { 1, -3, 6, -4, 0 },
        { 0, 1, -2, 1, 0 }, { 0, 1, -3, 3, -1 }, { 0, 1, -2, 2, 0 }, { 0, 1, -3, 6, -4 } };
    return c[std::clamp (m, 0, kModes - 1)];
}

// ------------------------------------------------------------------ hardware: the components the voices are built from
// The filter circuit, its capacitors, the ladder's transistor pairs and the oscillator circuit, as used in the
// Matrix-12, the Minimoog, the Memorymoog and the Oberheim SEM / 8-Voice. Chosen in SETTINGS > HARDWARE.
enum FilterType { FtCem = 0, FtLadder, FtSem, kFilterTypes };
inline const char* filterTypeName (int t)
{
    static const char* n[] = { "CEM3372 4-POLE (MATRIX-12)", "TRANSISTOR LADDER (MINIMOOG)", "CA3080 2-POLE (SEM / 8-VOICE)" };
    return n[std::clamp (t, 0, kFilterTypes - 1)];
}
enum FilterCaps { FcPolystyrene = 0, FcPolycarbonate, FcPolyester, kFilterCaps };
inline const char* filterCapsName (int t) { static const char* n[] = { "POLYSTYRENE", "POLYCARBONATE", "POLYESTER (TROPICAL FISH)" }; return n[std::clamp (t, 0, kFilterCaps - 1)]; }
enum LadderPairs { LpEarly = 0, LpLate, kLadderPairs };
inline const char* ladderPairsName (int t) { static const char* n[] = { "EARLY: ALL PAIRS MATCHED", "LATE: TOP + BOTTOM MATCHED" }; return n[std::clamp (t, 0, kLadderPairs - 1)]; }
// how well the filter chips of the voice cards match: Curtis chips calibrated, as they came, or drifted with age
enum CemMatch { CmCalibrated = 0, CmStock, CmAged, kCemMatch };
inline const char* cemMatchName (int t) { static const char* n[] = { "CALIBRATED: MATCHED CHIPS", "STOCK: FACTORY SPREAD", "UNCALIBRATED: AGED CHIPS" }; return n[std::clamp (t, 0, kCemMatch - 1)]; }
// the SEM's two CA3080 OTAs: a matched pair or two taken as they came
enum OtaMatch { OmMatched = 0, OmUnmatched, kOtaMatch };
inline const char* otaMatchName (int t) { static const char* n[] = { "MATCHED CA3080 PAIR", "UNMATCHED PAIR" }; return n[std::clamp (t, 0, kOtaMatch - 1)]; }
enum VcoType { VcCem3374 = 0, VcCem3340, VcMoog, VcSem, kVcoTypes };
inline const char* vcoTypeName (int t) { static const char* n[] = { "CEM3374 (MATRIX-12)", "CEM3340 (MEMORYMOOG)", "DISCRETE (MINIMOOG)", "DISCRETE (SEM / 8-VOICE)" }; return n[std::clamp (t, 0, kVcoTypes - 1)]; }
struct Hardware { int filter = FtCem, fcaps = FcPolystyrene, ladder = LpEarly, vco = VcCem3374, cem = CmStock, ota = OmMatched; };

// ------------------------------------------------------------------ fast maths
inline double ftanh (double x)                       // Pade tanh, exact to 0.3 % below |x| = 2, saturates at 3
{
    x = std::clamp (x, -3.0, 3.0); const double x2 = x * x;
    return x * (27.0 + x2) / (27.0 + 9.0 * x2);
}
// the same curve for the filter stages, whose inputs stay within +-1.25: a polynomial, no division
inline double stageSat (double x)
{
    x = std::clamp (x, -1.25, 1.25); const double x2 = x * x;
    return x * (0.99938509 + x2 * (-0.29012111 + x2 * (0.08146547 - 0.01299419 * x2)));
}
// antiderivative of ftanh, for anti-aliased saturation (first-order ADAA)
inline double ftanhF (double x)
{
    static const double F3 = 9.0 / 18.0 + 4.0 / 3.0 * std::log (108.0);
    const double ax = std::abs (x);
    if (ax > 3.0) return F3 + (ax - 3.0);
    return x * x / 18.0 + 4.0 / 3.0 * std::log (9.0 * x * x + 27.0);
}
struct Adaa
{
    double px = 0, pF = ftanhF (0);
    inline double operator() (double x)
    {
        const double F = ftanhF (x), d = x - px;
        const double y = std::abs (d) < 1e-6 ? ftanh (0.5 * (x + px)) : (F - pF) / d;
        px = x; pF = F; return y;
    }
    void reset() { px = 0; pF = ftanhF (0); }
};
inline float fexp2 (float x)                          // 2^x, 5th-order polynomial, for audio-rate FM only
{
    x = std::clamp (x, -20.0f, 20.0f);
    const float fi = std::floor (x), f = x - fi;
    const float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * (0.0096181f + f * 0.0013334f))));
    return std::ldexp (p, (int) fi);
}
struct Rng { uint32_t s = 0x12345678u; float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s & 0xffffff) / 8388607.5f - 1.0f; } };

// ------------------------------------------------------------------ knob ranges (the same curves as the panel's knobs)
// The matrix adds to a destination in the knob's own travel: amount 100 moves it over the knob's whole range, so
// cutoff at 0 plus breath x 100 opens the filter fully, amount 70 moves it as far as turning the knob by 7 of 10.
struct KnobRange
{
    double lo, hi, sk;
    KnobRange (double l, double h, double centre) : lo (l), hi (h), sk (std::log (0.5) / std::log ((centre - l) / (h - l))) {}
    double toN (double v) const { return std::pow (std::clamp ((v - lo) / (hi - lo), 0.0, 1.0), sk); }
    double fromN (double n) const { return lo + (hi - lo) * std::exp (std::log (std::clamp (n, 1.0e-9, 1.0)) / sk); }
};
inline const KnobRange& cutRange()  { static const KnobRange r (20.0, 20000.0, 800.0); return r; }
inline const KnobRange& timeRange() { static const KnobRange r (0.001, 10.0, 0.4); return r; }
inline const KnobRange& lfoRange()  { static const KnobRange r (0.05, 40.0, 4.0); return r; }

// ------------------------------------------------------------------ band-limited oscillator
// Cubic B-spline step residual (C(t) - H(t)), 4 samples wide: far less aliasing than the 2-sample polyBLEP,
// which is what made high chords ring with tones that do not belong to them.
inline double bsResidual (double t)
{
    if (t <= -2.0 || t >= 2.0) return 0.0;
    auto half = [] (double u) { return (4.0 * u - 2.0 * u * u * u - 0.75 * u * u * u * u + 2.75) / 6.0 + 1.0 / 24.0; };   // C on [-1, 0]
    if (t < -1.0) { const double u = t + 2.0; return u * u * u * u / 24.0; }
    if (t < 0.0) return half (t);
    if (t < 1.0) return (1.0 - half (-t)) - 1.0;
    const double u = 2.0 - t; return -(u * u * u * u / 24.0);
}
inline double blamp2 (double t, double dt)            // 2-sample polyBLAMP (triangle corners)
{
    if (t < dt) { t = t / dt - 1.0; return -1.0 / 3.0 * t * t * t; }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt + 1.0; return 1.0 / 3.0 * t * t * t; }
    return 0.0;
}
enum { WSaw = 1, WTri = 2, WPulse = 4 };
// CEM3374-type core: one ramp, saw / triangle / pulse taken from it. Output 2 samples late (the residual needs them).
struct Osc
{
    double phase = 0.0, wrapFrac = -1.0;
    float buf[8] {}; int n = 0;
    // the oscillator circuit: saw curvature (a discrete core's capacitor does not charge perfectly linearly),
    // rounded triangle peaks (a discrete waveshaper), pulse tops that sag (AC coupling). All 0 = CEM chip.
    double curv = 0.0, triRound = 0.0, tiltA = 0.0, tiltS = 0.0;
    static constexpr float kPul = 0.9f, kTri = 1.1f;
    inline void step (double frac, float h) { for (int m = -1; m <= 2; ++m) buf[(n + m) & 7] += h * (float) bsResidual ((double) m - frac); }
    static float tri (double p) { return (float) (p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p); }
    // syncFrac >= 0: the master wrapped at that fraction of this sample, so this core resets there
    inline float tick (double dt, double pw, int w, double syncFrac)
    {
        const double p = phase;
        float y = 0.0f;
        if (w & WSaw) { const double sw = 2.0 * p - 1.0; y += (float) (sw + curv * (sw * sw - 1.0 / 3.0)); }
        if (w & WPulse) {
            float pu = p < pw ? kPul : -kPul;
            if (tiltA > 0.0) { tiltS += (pu - tiltS) * tiltA; pu -= (float) tiltS; }
            y += pu;
        }
        if (w & WTri) {
            double tr = tri (p) + 4.0 * dt * blamp2 (p, dt);
            double t2 = p - 0.5; if (t2 < 0) t2 += 1.0;
            tr -= 4.0 * dt * blamp2 (t2, dt);
            if (triRound > 0.0) tr += 0.5 * triRound * (tr - tr * tr * tr);
            y += (float) tr * kTri;
        }
        buf[n & 7] += y;
        const float sawH = (w & WSaw) ? -2.0f : 0.0f, pulH = (w & WPulse) ? 2.0f * kPul : 0.0f;
        wrapFrac = -1.0;
        if (syncFrac >= 0.0) {
            double ps = p + syncFrac * dt;
            if (ps >= 1.0) { step ((1.0 - p) / dt, sawH + pulH); ps -= 1.0; }
            else if ((w & WPulse) && p < pw && ps >= pw) step ((pw - p) / dt, -pulH);
            float h = 0.0f;
            if (w & WSaw) h += (float) (-2.0 * ps);
            if ((w & WPulse) && ps >= pw) h += pulH;
            if (w & WTri) h += (-1.0f - tri (ps)) * kTri;
            step (syncFrac, h);
            phase = (1.0 - syncFrac) * dt;
        } else {
            double q = p + dt;
            if ((w & WPulse) && p < pw && q >= pw) step ((pw - p) / dt, -pulH);
            if (q >= 1.0) {
                wrapFrac = (1.0 - p) / dt;
                step (wrapFrac, sawH + pulH);
                q -= 1.0;
                if ((w & WPulse) && q >= pw) step ((1.0 - p + pw) / dt, -pulH);
            }
            phase = q;
        }
        const float out = buf[(n - 2) & 7]; buf[(n - 2) & 7] = 0.0f; ++n;
        return out;
    }
};

// ------------------------------------------------------------------ the filters
// Three circuits, one interface: g = tan (pi fc / fs), k = resonance feedback, r = the SEM's damping.
// In each, the active parts are curved as in the chips, and that curve is what makes the filter analog:
//  CEM3372: four OTA one-pole stages. An OTA's output current follows tanh of the difference between its input
//           and its own output, so it only works hard where the filter is working - on the edges of a saw, around
//           the cutoff and in the resonance - and softens and compresses there, while the passband stays clean.
//           The resonance is fed back into the first OTA, so the loop limits itself through the same curves.
//  LADDER:  four transistor stages, each a differential pair: tanh of the input against tanh of the output
//           (the Minimoog's saturation, and its bass loss with emphasis).
//  SEM:     the CA3080 state-variable filter, 12 dB: both integrators are OTAs; it never self-oscillates.
// Solved per sample: each curve is replaced by its secant through the last operating point, and the stages with
// the resonance feedback are then solved exactly (zero delay), so the loop stays stable at any emphasis and the
// curves cost one division each. drive = how hard the signal works the curves.
inline double secT (double a)              // tanh (a) / a, from the Pade tanh (exact to 0.3 %), no division by a
{
    const double x = std::abs (a);
    if (x >= 3.0) return 1.0 / x;
    const double z = x * x;
    return (27.0 + z) / (27.0 + 9.0 * z);
}
struct VFilter
{
    double s[4] {}, y[5] {}, sv1 = 0, sv2 = 0;
    double v[4] {}, vy[4] {}, hpL = 0, bpL = 0, yF = 0;               // the curves' last operating points
    double fbDrive = 1.1;                                             // the resonance VCA's curve
    double m[4] { 1, 1, 1, 1 }, b[4] {}, gm[4] { 1, 1, 1, 1 };       // this card's stage spread, offsets and pair gains
    double drive = 1.0;
    int type = FtCem;
    void reset() { for (auto& x : s) x = 0; for (auto& x : y) x = 0; for (auto& x : v) x = 0; for (auto& x : vy) x = 0; sv1 = sv2 = hpL = bpL = yF = 0; }
    int passes = 1;                    // one linear solve per sample with the secants (a second refining pass can period-double when driven hard)
    inline double process (double x, double g, double k, const float* c)
    {
        if (type == FtLadder) return ladder (x, g, k, c);
        // stage i: y = s + g T (x_i - y + b), T the OTA's secant at the estimated difference -> y = G (x_i + b) + (1 - G) s
        double e[4] { v[0], v[1], v[2], v[3] }, o[4], in0 = x, eF = yF;
        for (int pass = 0; pass < passes; ++pass) {
            double G[4], B[4];
            const double kf = k * secT (fbDrive * eF);               // the resonance VCA: its own curve on the fed-back signal
            for (int i = 0; i < 4; ++i) {
                const double gi = g * m[i] * secT (drive * (e[i] + b[i]));
                G[i] = gi / (1.0 + gi); B[i] = G[i] * b[i] + (1.0 - G[i]) * s[i];
            }
            const double S = ((B[0] * G[1] + B[1]) * G[2] + B[2]) * G[3] + B[3];
            const double Gp = G[0] * G[1] * G[2] * G[3];
            const double y4 = (Gp * x + S) / (1.0 + kf * Gp);
            double in = x - kf * y4; in0 = in;
            for (int i = 0; i < 4; ++i) { o[i] = G[i] * in + B[i]; e[i] = in - o[i]; in = o[i]; }
            eF = y4;
            if (pass + 1 < passes) { for (int i = 0; i < 4; ++i) e[i] = 0.5 * (e[i] + v[i]); eF = 0.5 * (y4 + yF); }   // the mid-point for the final solve
        }
        y[0] = in0; yF = eF;
        for (int i = 0; i < 4; ++i) { v[i] = e[i]; s[i] = 2.0 * o[i] - s[i]; y[i + 1] = o[i]; }
        return c[0] * y[0] + c[1] * y[1] + c[2] * y[2] + c[3] * y[3] + c[4] * y[4];
    }
    // the ladder: y = s + g (tanh (x_i + b) - tanh (y + b)), both pairs as secants
    inline double ladder (double x, double g, double k, const float* c)
    {
        double ex[4] { v[0], v[1], v[2], v[3] }, ey[4] { vy[0], vy[1], vy[2], vy[3] }, o[4], in0 = x, eF = yF;
        for (int pass = 0; pass < passes; ++pass) {
            double A[4], B[4];
            const double kf = k * secT (fbDrive * eF);
            for (int i = 0; i < 4; ++i) {
                const double gi = g * m[i] * gm[i];
                const double tx = secT (drive * (ex[i] + b[i])), ty = secT (drive * (ey[i] + b[i]));
                const double den = 1.0 / (1.0 + gi * ty);
                A[i] = gi * tx * den; B[i] = (s[i] + gi * b[i] * (tx - ty)) * den;
            }
            const double Ap = A[0] * A[1] * A[2] * A[3];
            const double Bs = ((B[0] * A[1] + B[1]) * A[2] + B[2]) * A[3] + B[3];
            const double y4 = (Ap * x + Bs) / (1.0 + kf * Ap);
            double in = x - kf * y4; in0 = in; eF = y4;
            for (int i = 0; i < 4; ++i) { o[i] = A[i] * in + B[i]; ex[i] = in; ey[i] = o[i]; in = o[i]; }
        }
        y[0] = in0; yF = eF;
        for (int i = 0; i < 4; ++i) { v[i] = ex[i]; vy[i] = ey[i]; s[i] = 2.0 * o[i] - s[i]; y[i + 1] = o[i]; }
        return c[0] * y[0] + c[1] * y[1] + c[2] * y[2] + c[3] * y[3] + c[4] * y[4];
    }
    // the SEM: hp = x - 2 r bp - lp, bp and lp the two OTA integrators (g1, g2 their secant gains)
    inline double sem (double x, double g, double r, int mode)
    {
        g = std::min (g, 3.0);
        double eh = hpL, eb = bpL, hp = 0, bp = 0, lp = 0;
        for (int pass = 0; pass < passes; ++pass) {
            const double g1 = g * m[0] * secT (drive * (eh + b[0])), g2 = g * m[1] * secT (drive * (eb + b[1]));
            hp = (x - (2.0 * r + g2) * sv1 - sv2 - g1 * b[0] * (2.0 * r + g2) - g2 * b[1]) / (1.0 + 2.0 * r * g1 + g1 * g2);
            bp = sv1 + g1 * (hp + b[0]); lp = sv2 + g2 * (bp + b[1]);
            eh = hp; eb = bp;
        }
        sv1 = 2.0 * bp - sv1; sv2 = 2.0 * lp - sv2; hpL = hp; bpL = bp;
        const double bpn = bp * 2.0 * r, notch = x - 2.0 * r * bp, ap = x - 4.0 * r * bp;
        switch (mode) {
            case 0: case 1: case 2: case 3: return lp;
            case 4: case 5: case 6:         return hp;
            case 9:                          return notch;
            case 10:                         return ap;
            case 13:                         return 0.5 * (notch + lp);
            case 14:                         return 0.5 * (ap + lp);
            default:                         return bpn;          // BP4, BP2, HP2+LP1, HP3+LP1
        }
    }
};

// how hard the signal works each circuit's curves (calibrated against the linear filter: the passband clean,
// the edges, the cutoff region and the resonance softened)
constexpr double kDriveCem = 1.4, kDriveLadder = 1.1, kDriveSem = 1.4;
inline double driveScale = 1.0, fbScale = 1.0;      // for measuring only
#define OBM_HAS_DRIVESCALE 1
// the filter's input bandwidth: the mixer op-amp and the input network let nothing far above the audio band into
// the curves - so the curves never fold the oscillators' ultrasonic edges back down as grit (4-pole, 20 kHz)
struct InLp
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, c0 = 1, c1 = 0, c2 = 0, d1 = 0, d2 = 0, z[4] {};
    void set (double fs, double f)
    {
        auto bq = [&] (double q, double& B0, double& B1, double& B2, double& A1, double& A2) {
            const double w = 2.0 * kPi * std::min (f, 0.45 * fs) / fs, cw = std::cos (w), al = std::sin (w) / (2.0 * q), a0 = 1.0 + al;
            B0 = (1.0 - cw) * 0.5 / a0; B1 = (1.0 - cw) / a0; B2 = B0; A1 = -2.0 * cw / a0; A2 = (1.0 - al) / a0;
        };
        bq (0.5411961, b0, b1, b2, a1, a2); bq (1.3065630, c0, c1, c2, d1, d2);
    }
    void reset() { for (auto& v : z) v = 0; }
    inline double process (double x)
    {
        const double y = b0 * x + z[0]; z[0] = b1 * x - a1 * y + z[1]; z[1] = b2 * x - a2 * y;
        const double o = c0 * y + z[2]; z[2] = c1 * y - d1 * o + z[3]; z[3] = c2 * y - d2 * o;
        return o;
    }
};

// ------------------------------------------------------------------ the filter controls, as the circuits respond
// Emphasis: the knob sets the resonance so that the peak rises evenly; only the top few percent reach
// self-oscillation (k = 4). (The previous straight line put most of the change into the last third of the knob.)
inline double emphasisK (double em)
{
    static const double t[11] = { 0.0, 0.40, 0.80, 1.18, 1.55, 1.90, 2.24, 2.57, 2.90, 3.28, 4.10 };
    em = std::clamp (em, 0.0, 1.0) * 10.0;
    const int i = std::min (9, (int) em); const double f = em - i;
    return t[i] + (t[i + 1] - t[i]) * f;
}
// Contour amount in octaves: a gentle curve, so the low and middle settings move the filter less sharply
inline double contourOct (double c) { return (c < 0 ? -1.0 : 1.0) * 6.5 * std::pow (std::abs (c), 1.2); }
// The exponential converter runs out at the top (its bulk resistance): the cutoff bends softly towards a ceiling
// of 26 kHz instead of rising without limit, whatever the oversampling.
inline double cutoffCurve (double fc) { const double r = fc / 26000.0, r2 = r * r; return 26000.0 * r / std::sqrt (std::sqrt (1.0 + r2 * r2)); }
// The resonance fades at the top of the range (the circuit's own limited bandwidth), so high notes and open
// sweeps do not whistle.
inline double resoAtCutoff (double fc) { const double r = fc / 15000.0; return 1.0 / (1.0 + r * r); }

// ------------------------------------------------------------------ envelope (CEM3310-like RC curves)
struct Env
{
    enum Stage { Idle, Att, Dec, Sus, Rel } st = Idle;
    float v = 0.0f, cA = 0.01f, cD = 0.001f, cR = 0.001f, s = 0.7f;
    void gate (bool on) { if (on) st = Att; else if (st != Idle) st = Rel; }
    void kill() { st = Idle; v = 0; }
    static float coef (double t, double fs) { return (float) (1.0 - std::exp (-1.0 / (std::max (0.0005, t) * fs))); }
    void set (double a, double d, double sus, double r, double fs) { cA = coef (a * 0.62, fs); cD = coef (d * 0.32, fs); cR = coef (r * 0.32, fs); s = (float) sus; }
    inline float next()
    {
        switch (st) {
            case Att: v += (1.25f - v) * cA; if (v >= 1.0f) { v = 1.0f; st = Dec; } break;
            case Dec: v += (s - v) * cD; if (std::abs (v - s) < 1e-4f) st = Sus; break;
            case Sus: v += (s - v) * 0.002f; break;
            case Rel: v -= v * cR; if (v < 1e-5f) { v = 0; st = Idle; } break;
            default: break;
        }
        return v;
    }
    bool active() const { return st != Idle; }
};

// ------------------------------------------------------------------ LFO
enum LfoWave { LSine = 0, LTri, LSawUp, LSawDown, LSquare, LSH, LRandom, kLfoWaves };
inline const char* lfoName (int w) { static const char* n[] = { "SINE", "TRIANGLE", "SAW UP", "SAW DOWN", "SQUARE", "S&H", "RANDOM" }; return n[std::clamp (w, 0, 6)]; }
struct Lfo
{
    double ph = 0; float sh = 0, ra = 0, rb = 0;
    inline float step (double inc, int wave, Rng& r)
    {
        ph += inc;
        if (ph >= 1.0) { ph -= std::floor (ph); sh = r.next(); ra = rb; rb = r.next(); }
        switch (wave) {
            case LSine:    return (float) std::sin (2.0 * kPi * ph);
            case LTri:     return (float) (ph < 0.5 ? 4.0 * ph - 1.0 : 3.0 - 4.0 * ph);
            case LSawUp:   return (float) (2.0 * ph - 1.0);
            case LSawDown: return (float) (1.0 - 2.0 * ph);
            case LSquare:  return ph < 0.5 ? 1.0f : -1.0f;
            case LSH:      return sh;
            default:       return ra + (rb - ra) * (float) (0.5 - 0.5 * std::cos (kPi * ph));
        }
    }
};

// ------------------------------------------------------------------ modulation matrix
enum Src { SNone = 0, SLfo1, SLfo2, SFEnv, SAEnv, SOsc3, SNoise, SVel, SRelVel, SKey, SWheel, SBend, SAT, SPolyAT,
           SBreath, SFoot, SExpr, SSus, SCCA, SCCB, SRandom, SVoice, kNumSrc };
inline const char* srcName (int s)
{
    static const char* n[kNumSrc] = { "NONE", "LFO 1", "LFO 2", "FILTER ENV", "LOUDNESS ENV", "OSC 3", "NOISE", "VELOCITY", "REL VELOCITY",
                                      "KEY", "MOD WHEEL", "PITCH BEND", "AFTERTOUCH", "POLY AT", "BREATH CC2", "FOOT CC4", "EXPRESSION CC11",
                                      "SUSTAIN", "CC A", "CC B", "RANDOM", "VOICE" };
    return n[std::clamp (s, 0, kNumSrc - 1)];
}
enum Dst { DNone = 0, DPitch, DPitch1, DPitch2, DPitch3, DPw1, DPw2, DPw3, DLvl1, DLvl2, DLvl3, DNoise, DCutoff, DEmph, DContour,
           DAmp, DPan, DModAmt, DLfo1Rate, DLfo2Rate, DFAtt, DFDec, DFRel, DAAtt, DADec, DARel, DChorus, DDelay, DReverb, kNumDst };
inline const char* dstName (int d)
{
    static const char* n[kNumDst] = { "NONE", "PITCH", "OSC 1 PITCH", "OSC 2 PITCH", "OSC 3 PITCH", "OSC 1 PW", "OSC 2 PW", "OSC 3 PW",
                                      "OSC 1 LEVEL", "OSC 2 LEVEL", "OSC 3 LEVEL", "NOISE LEVEL", "CUTOFF", "EMPHASIS", "CONTOUR AMOUNT",
                                      "VOLUME", "PAN", "MOD AMOUNT", "LFO 1 SPEED", "LFO 2 SPEED", "FILTER ATTACK", "FILTER DECAY", "FILTER RELEASE",
                                      "LOUD ATTACK", "LOUD DECAY", "LOUD RELEASE", "CHORUS MIX", "DELAY MIX", "REVERB MIX" };
    return n[std::clamp (d, 0, kNumDst - 1)];
}
struct Slot { int src = 0, via = 0, dst = 0; float amt = 0; };

// controllers of a zone (its MIDI channel)
struct Ctl { float mw = 0, bend = 0, at = 0, breath = 0, foot = 0, expr = 0, sus = 0, ccA = 0, ccB = 0; };

// ------------------------------------------------------------------ the patch (one for the whole synth)
struct Patch
{
    int range[3] { 0, 0, -1 };
    // knob positions 0..1 (the matrix adds to these): levels, noise, volume, mod amount, cutoff
    double lvlN[3] { 0.7, 0.7, 0 }, noiseN = 0, volN = 0.9, modAmtN = 0, cutN = 0.6;
    double tune[3] { 0, 0, 0 };
    int waves[3] { WSaw, WSaw, WSaw };
    double pw[3] { 0.5, 0.5, 0.5 };
    bool pink = false, sync2 = false, osc3Kb = true, osc3Lo = false;
    int mode = 0; double emphasis = 0, contour = 0.5, keytrack = 0.5;
    double fa = 0.01, fd = 0.5, fs = 0.5, fr = 0.5, aa = 0.005, ad = 0.3, as = 1.0, ar = 0.3;
    double glide = 0; bool glideOn = false;
    double modMix = 0; bool oscMod = false, filtMod = false;
    int modWave = 0;               // 0 = osc 3 (as on the Minimoog), 1.. = LFO 1 wave + 1
    double modSpeed = 5, lfo2Speed = 1; int lfo2Wave = 0;
    double velocity = 0.3, bend = 2, drift = 0.3;
    Slot slot[kSlots]; int nSlots = 0;
};

// ------------------------------------------------------------------ voice
struct Voice
{
    double fs = 96000; int tick = kTick;
    Osc osc[3]; VFilter flt; Env fenv, aenv; Rng rng; Lfo lfo1, lfo2;
    int note = -1, zone = -1, index = 0; bool held = false, keyDown = false; uint32_t age = 0;
    double pitch = 60, target = 60; float vel = 1, relVel = 0, polyAT = 0, rnd = 0;
    double transpose = 0, detune = 0, pan = 0, spreadPos = 0;
    // analog: fixed spread per voice, slow drift
    double offs[3] {}, cutOff = 0, drift[3] {}, driftT[3] {}, driftA = 0.0006; int driftCount = 0;
    double pinkState[3] {};
    // this voice's card: the circuit chosen in SETTINGS > HARDWARE, with this card's own component spread
    int fType = FtCem; double hwDrift = 1.0, kLoss = 1.0, compAmt = 0.35, outTrim = 1.0, cutSpread = 1.0, resSpread = 1.0;
    // control-rate state
    int tickLeft = 0; double dt[3] {}, pwN[3] {}, lvl[3] {}, nz = 0, k = 0, kOut = 1, modDepth = 0, lfo1Val = 0;
    double gT = 0.1, gI = 0.1, gIInc = 0, semR = 1;
    // the filter's control voltages, smoothed as the circuit does it: knob and modulation (a few ms), the envelope's
    // start rounded (two RC stages), the whole CV slewed by the exponential converter's input
    double cutSm = 0, emSm = 0, conSm = 0, envS1 = 0, envS2 = 0, cvSm = 0;
    float gainL = 0, gainR = 0, gLInc = 0, gRInc = 0, lastO3 = 0;
    double capS = 0, capA = 0.00025;   // voice output coupling capacitor
    Adaa vcaSat; double mixLo = 0, vcaLo = 0, mixA = 0.2; InLp inLp;
    Ctl cs; float polyS = 0;           // the controllers, smoothed
    const float* mix = modeMix (0);

    void init (uint32_t seed, int i)
    {
        index = i; rng.s = seed * 2654435761u + 1u;
        for (int o = 0; o < 3; ++o) { offs[o] = rng.next() * 0.035; osc[o].phase = 0.5 + 0.5 * rng.next(); }
        cutOff = rng.next() * 0.04;
    }
    // the sample rate (with the oversampling) and the hardware: called when either changes
    void setup (double rate, int osFactor, const Hardware& h)
    {
        fs = rate; tick = std::max (8, 8 * osFactor);
        capA = 1.0 - std::exp (-2.0 * kPi * 3.8 / fs);
        mixA = 1.0 - std::exp (-2.0 * kPi * 3500.0 / fs);
        driftA = 1.0 - std::exp (-tick / (0.26 * fs));
        fType = std::clamp (h.filter, 0, kFilterTypes - 1); flt.type = fType;
        Rng r; r.s = 0x9E3779B9u * (uint32_t) (index + 1) + 977u;           // the same card every time
        const int fc = std::clamp (h.fcaps, 0, kFilterCaps - 1);
        const double tol[3] = { 0.01, 0.025, 0.05 }, loss[3] = { 0.004, 0.009, 0.02 };
        for (int i = 0; i < 4; ++i) flt.m[i] = 1.0 + tol[fc] * r.next();
        kLoss = 1.0 - loss[fc];                                            // the capacitors' loss softens the peak a little
        // the active parts of this card's filter: their offsets, gains and how far the card sits from the others
        for (int i = 0; i < 4; ++i) { flt.b[i] = 0; flt.gm[i] = 1.0; }
        cutSpread = 1.0; resSpread = 1.0;
        if (fType == FtLadder) {
            const bool late = h.ladder == LpLate;
            for (int i = 0; i < 4; ++i) {
                const bool mid = late && (i == 1 || i == 2);               // late boards: only the top and bottom pairs matched
                flt.b[i] = (mid ? 0.06 : 0.006) * r.next();
                flt.gm[i] = 1.0 + (mid ? 0.03 : 0.004) * r.next();
            }
        } else if (fType == FtCem) {
            const int mt = std::clamp (h.cem, 0, kCemMatch - 1);
            const double gmS[3] = { 0.002, 0.006, 0.015 }, ofS[3] = { 0.002, 0.008, 0.02 }, cS[3] = { 0.4, 1.0, 2.5 }, rS[3] = { 0.01, 0.03, 0.08 };
            for (int i = 0; i < 4; ++i) { flt.m[i] *= 1.0 + gmS[mt] * r.next(); flt.b[i] = ofS[mt] * r.next(); }
            cutSpread = cS[mt]; resSpread = 1.0 + rS[mt] * r.next();
        } else {
            const bool un = h.ota == OmUnmatched;
            for (int i = 0; i < 2; ++i) { flt.m[i] *= 1.0 + (un ? 0.05 : 0.005) * r.next(); flt.b[i] = (un ? 0.02 : 0.002) * r.next(); }
            cutSpread = un ? 1.6 : 0.6; resSpread = 1.0 + (un ? 0.06 : 0.01) * r.next();
        }
        flt.drive = (fType == FtSem ? kDriveSem : (fType == FtLadder ? kDriveLadder : kDriveCem)) * driveScale;
        flt.fbDrive = flt.drive * (fType == FtLadder ? 1.48 : 3.0) * fbScale;     // the resonance VCA works as hard as the stages
        inLp.set (fs, 20000.0);
        compAmt = fType == FtLadder ? 0.2 : (fType == FtSem ? 0.0 : 0.35);
        // the circuits matched in loudness (measured, K-weighted, over cutoff and emphasis), so a choice is heard
        // for its sound and not for being louder: the 12 dB SEM lets more through
        // (measured again with the nonlinear stages, over all 50 presets: each circuit as loud as the CEM3372 was before)
        outTrim = fType == FtSem ? 0.7562 : (fType == FtLadder ? 0.9858 : 0.8190);
        // the oscillator circuit
        double curv = 0, round = 0, tiltHz = 0; hwDrift = 1.0;
        switch (h.vco) {
            case VcCem3340: round = 0.04; hwDrift = 0.6; break;
            case VcMoog:    curv = 0.05; round = 0.18; tiltHz = 12.0; hwDrift = 1.7; break;
            case VcSem:     curv = 0.03; round = 0.12; tiltHz = 25.0; hwDrift = 1.4; break;
            default: break;
        }
        for (int o = 0; o < 3; ++o) {
            osc[o].curv = curv * (1.0 + 0.2 * r.next()); osc[o].triRound = round;
            osc[o].tiltA = tiltHz > 0 ? 1.0 - std::exp (-2.0 * kPi * tiltHz * (1.0 + 0.2 * r.next()) / fs) : 0.0;
        }
    }
    void start (int n, float velocity, bool legato, double lfoPhase1, double lfoPhase2)
    {
        note = n; held = true; vel = velocity; target = n; rnd = rng.next(); relVel = 0;
        if (! legato || ! aenv.active()) {
            if (! aenv.active()) { lfo1.ph = lfoPhase1; lfo2.ph = lfoPhase2; tickLeft = -1; }
            fenv.gate (true); aenv.gate (true);
        }
    }
    void release (float rv = 0) { held = false; relVel = rv; fenv.gate (false); aenv.gate (false); }
    bool active() const { return aenv.active(); }

    // the control step: modulation matrix, pitches, filter coefficient, envelopes, pan (every tick samples)
    void control (const Patch& p, const Ctl& c, double bendSemi, double spread)
    {
        const double tsec = tick / fs;
        const bool first = tickLeft < 0;
        // per-voice sources
        float S[kNumSrc] {};
        // the controllers as control voltages: MIDI moves in 128 steps, and a step straight onto the filter or the
        // VCA ticks. Each is smoothed (about 8 ms) the way a CV input's RC filter does it.
        {
            const float aC = first ? 1.0f : (float) (1.0 - std::exp (-tsec / 0.008));
            auto sm = [aC] (float& v, float t) { v += (t - v) * aC; };
            sm (cs.mw, c.mw); sm (cs.bend, c.bend); sm (cs.at, c.at); sm (cs.breath, c.breath); sm (cs.foot, c.foot);
            sm (cs.expr, c.expr); sm (cs.sus, c.sus); sm (cs.ccA, c.ccA); sm (cs.ccB, c.ccB); sm (polyS, polyAT);
        }
        S[SFEnv] = fenv.v; S[SAEnv] = aenv.v; S[SOsc3] = lastO3; S[SNoise] = rng.next(); S[SVel] = vel; S[SRelVel] = relVel;
        S[SKey] = (float) ((pitch - 60.0) / 60.0); S[SWheel] = cs.mw; S[SBend] = cs.bend; S[SAT] = cs.at; S[SPolyAT] = polyS;
        S[SBreath] = cs.breath; S[SFoot] = cs.foot; S[SExpr] = cs.expr; S[SSus] = cs.sus; S[SCCA] = cs.ccA; S[SCCB] = cs.ccB;
        S[SRandom] = rnd; S[SVoice] = (float) (index / (double) (kVoices - 1) * 2.0 - 1.0);
        // LFO rates may be modulated: first pass for the rates only
        double D[kNumDst] {};
        auto runMatrix = [&] {
            for (int i = 0; i < kNumDst; ++i) D[i] = 0;
            for (int i = 0; i < p.nSlots; ++i) { const auto& s = p.slot[i]; D[s.dst] += s.amt * S[s.src] * (s.via ? S[s.via] : 1.0f); }
        };
        runMatrix();
        const int w1 = p.modWave > 0 ? p.modWave - 1 : LTri;
        const auto& LR = lfoRange();
        const double r1 = D[DLfo1Rate] != 0.0 ? LR.fromN (LR.toN (p.modSpeed) + D[DLfo1Rate]) : p.modSpeed;
        const double r2 = D[DLfo2Rate] != 0.0 ? LR.fromN (LR.toN (p.lfo2Speed) + D[DLfo2Rate]) : p.lfo2Speed;
        S[SLfo1] = lfo1.step (r1 * tsec, w1, rng);
        S[SLfo2] = lfo2.step (r2 * tsec, p.lfo2Wave, rng);
        lfo1Val = S[SLfo1];
        if (p.nSlots > 0) runMatrix();

        // envelopes (times scaled by the matrix, 3 octaves each way)
        auto tm = [] (double t, double d) { const auto& TR = timeRange(); return d != 0.0 ? TR.fromN (TR.toN (t) + d) : t; };
        fenv.set (tm (p.fa, D[DFAtt]), tm (p.fd, D[DFDec]), p.fs, tm (p.fr, D[DFRel]), fs);
        aenv.set (tm (p.aa, D[DAAtt]), tm (p.ad, D[DADec]), p.as, tm (p.ar, D[DARel]), fs);
        // glide, drift
        if (p.glideOn && p.glide > 0.001) pitch += (target - pitch) * (1.0 - std::exp (-tsec / (p.glide * 0.35)));
        else pitch = target;
        if ((driftCount -= tick) <= 0) { driftCount = (int) (fs * 0.05); for (int i = 0; i < 3; ++i) driftT[i] = rng.next() * 0.06; }
        for (int i = 0; i < 3; ++i) drift[i] += (driftT[i] - drift[i]) * driftA;
        const double ma = std::clamp (p.modAmtN + D[DModAmt], 0.0, 1.0);
        modDepth = std::clamp (cs.mw + ma * ma, 0.0, 1.0);
        // pitches
        const double base = pitch + transpose + detune * 0.01 - 69.0, dr = p.drift * hwDrift;
        const double dP[3] = { D[DPitch1], D[DPitch2], D[DPitch3] };
        for (int i = 0; i < 3; ++i) {
            const bool kb = i < 2 || p.osc3Kb;
            double semi = (kb ? base + bendSemi : 60.0 - 69.0) + p.tune[i] + 12.0 * p.range[i] + dr * (offs[i] + drift[i]) + (D[DPitch] + dP[i]) * 24.0;
            double f = 440.0 * std::exp2 (semi / 12.0);
            if (i == 2 && p.osc3Lo) f *= 1.0 / 128.0;
            dt[i] = std::min (0.45, f / fs);
        }
        const double dW[3] = { D[DPw1], D[DPw2], D[DPw3] }, dL[3] = { D[DLvl1], D[DLvl2], D[DLvl3] };
        for (int i = 0; i < 3; ++i) {
            pwN[i] = std::clamp (p.pw[i] + dW[i] * 0.9, 0.05, 0.95);                 // the knob's 5..95 %
            const double l = std::clamp (p.lvlN[i] + dL[i], 0.0, 1.0); lvl[i] = l * l;
        }
        { const double n = std::clamp (p.noiseN + D[DNoise], 0.0, 1.0); nz = n * n; }

        // ---- filter: cutoff, emphasis, contour - each smoothed the way the circuit's control inputs are
        const double cutHz = D[DCutoff] != 0.0 ? cutRange().fromN (p.cutN + D[DCutoff]) : cutRange().fromN (p.cutN);
        const double cutT = std::log2 (std::max (20.0, cutHz) / 261.6);
        const double emT = std::clamp (p.emphasis + D[DEmph], 0.0, 1.0);
        const double conT = contourOct (std::clamp (p.contour + D[DContour], -1.0, 1.5));
        const double aK = 1.0 - std::exp (-tsec / 0.006), aE = 1.0 - std::exp (-tsec / 0.0004), aCv = 1.0 - std::exp (-tsec / 0.0003);
        if (first) { cutSm = cutT; emSm = emT; conSm = conT; envS1 = envS2 = fenv.v; }
        else { cutSm += (cutT - cutSm) * aK; emSm += (emT - emSm) * aK; conSm += (conT - conSm) * aK; }
        envS1 += (fenv.v - envS1) * aE; envS2 += (envS1 - envS2) * aE;          // a rounded start, not a corner
        const double oct = cutSm + conSm * envS2 + p.keytrack * (pitch - 60.0) / 12.0 + cutOff * cutSpread + dr * drift[0] * 0.3;
        if (first) cvSm = oct; else cvSm += (oct - cvSm) * aCv;
        const double fc = std::clamp (cutoffCurve (261.6 * std::exp2 (cvSm)), 15.0, fs * 0.42);
        const double kq = emphasisK (emSm) * kLoss * resSpread * resoAtCutoff (fc);
        const double gNew = std::tan (kPi * fc / fs);
        k = fType == FtSem ? 0.0 : kq;
        kOut = 1.0 + compAmt * kq;                                    // the passband partly made up: the bass drops a little
        semR = std::max (0.035, 1.0 - kq * 0.25);
        if (first) gI = gNew;
        const double inv = 1.0 / tick;
        gIInc = (gNew - gI) * inv;                                   // the coefficient glides sample by sample
        gT = gNew;
        mix = modeMix (p.mode);
        // amplitude and pan
        const double velGain = 1.0 - p.velocity + p.velocity * vel;
        const double vn = std::clamp (p.volN + D[DAmp], 0.0, 1.0);
        const double amp = velGain * vn * vn * outTrim;
        const double pn = std::clamp (pan + spread * spreadPos + D[DPan], -1.0, 1.0);
        const double a = (pn + 1.0) * kPi * 0.25;
        const float tl = (float) (std::cos (a) * amp), tr = (float) (std::sin (a) * amp);
        gLInc = (float) ((tl - gainL) * inv); gRInc = (float) ((tr - gainR) * inv);
    }

    // render n samples at the internal rate into L / R (added)
    void render (const Patch& p, const Ctl& c, double bendSemi, double spread, float* L, float* R, int n)
    {
        const bool useO3 = p.modWave == 0;
        const double mm = p.modMix;
        int w3 = p.waves[2]; if (w3 == 0) w3 = WPulse;           // osc 3 with no wave chosen still runs (a square) for modulation
        for (int i = 0; i < n; ++i) {
            if (tickLeft <= 0) { const bool first = tickLeft < 0; control (p, c, bendSemi, spread); if (first) { gainL += gLInc * tick; gainR += gRInc * tick; gLInc = gRInc = 0; } tickLeft = tick; }
            --tickLeft;
            const double white = rng.next();
            // osc 3 first: it is the modulation source
            const float o3 = osc[2].tick (dt[2], pwN[2], w3, -1.0);
            lastO3 = o3;
            const double modSrc = ((1.0 - mm) * (useO3 ? (double) o3 : lfo1Val) + mm * white) * modDepth;
            double d0 = dt[0], d1 = dt[1];
            if (p.oscMod) { const float m = fexp2 ((float) modSrc); d0 = std::min (0.45, d0 * m); d1 = std::min (0.45, d1 * m); }
            const float o1 = osc[0].tick (d0, pwN[0], p.waves[0], -1.0);
            const float o2 = osc[1].tick (d1, pwN[1], p.waves[1], p.sync2 ? osc[0].wrapFrac : -1.0);
            double nzv = white;
            if (p.pink) {
                pinkState[0] = 0.99765 * pinkState[0] + white * 0.0990460;
                pinkState[1] = 0.96300 * pinkState[1] + white * 0.2965164;
                pinkState[2] = 0.57000 * pinkState[2] + white * 1.0526913;
                nzv = (pinkState[0] + pinkState[1] + pinkState[2] + white * 0.1848) * 0.25;
            }
            double mx = lvl[0] * o1 + lvl[1] * o2 + (p.waves[2] ? lvl[2] * o3 : 0.0) + nz * nzv;
            // mixer: the summing op-amp drives the filter like the Minimoog mixer - hot levels thicken the sound
            // only the lower band drives the curve (the op-amp's own slew keeps the top out of it), so the mixer
            // thickens the sound without folding new harmonics back down as digital grit
            mixLo += (mx - mixLo) * mixA;
            mx = 0.9 * mx + 0.9 * (ftanh (mixLo * 0.62) / 0.62 - mixLo);
            // filter
            mx = inLp.process (mx);
            gI += gIInc;
            const double gg = p.filtMod ? std::min (gT * fexp2 ((float) (modSrc * 3.0)), 6.0) : gI;
            const double y = fType == FtSem ? flt.sem (mx, gg, semR, p.mode) : flt.process (mx * kOut, gg, k, mix);
            // VCA (CA3280-type OTA): a little asymmetry, the 2nd harmonic that gives body
            const double ae = aenv.next(); fenv.next();
            double v = y * ae;
            vcaLo += (v - vcaLo) * mixA;
            v = vcaSat (v * 0.7) / 0.7 + 0.06 * vcaLo * vcaLo;      // the even part from the lower band
            // voice output coupling cap: blocks the DC the VCA asymmetry makes
            capS += (v - capS) * capA;
            v -= capS;
            gainL += gLInc; gainR += gRInc;
            L[i] += (float) v * gainL; R[i] += (float) v * gainR;
        }
    }
};

// ------------------------------------------------------------------ zones and voice assignment (Matrix-12)
enum AssignMode { Rotate = 0, Reassign, Reset, UniLo, UniHi, UniLast, kNumAssign };
inline const char* assignName (int m) { static const char* n[] = { "ROTATE", "REASSIGN", "RESET", "UNI LO", "UNI HI", "UNI LAST" }; return n[std::clamp (m, 0, 5)]; }

struct Zone
{
    bool on = false; int channel = 0 /* 0 = omni */, lo = 0, hi = 127, mode = Rotate, transpose = 0;
    int rot = 0; int held[128] {}; int nHeld = 0; bool sustain = false;
    Ctl ctl;
    bool listens (int ch) const { return on && (channel == 0 || channel == ch); }
    bool accepts (int ch, int n) const { return listens (ch) && n >= lo && n <= hi; }
    void addHeld (int n) { removeHeld (n); if (nHeld < 128) held[nHeld++] = n; }
    void removeHeld (int n) { for (int i = 0; i < nHeld; ++i) if (held[i] == n) { for (int j = i; j < nHeld - 1; ++j) held[j] = held[j + 1]; --nHeld; return; } }
    int unisonNote() const
    {
        if (nHeld == 0) return -1;
        if (mode == UniLast) return held[nHeld - 1];
        int b = held[0]; for (int i = 1; i < nHeld; ++i) b = mode == UniLo ? std::min (b, held[i]) : std::max (b, held[i]); return b;
    }
};

// ------------------------------------------------------------------ analog stages: capacitors, bus, output
// Capacitor character (subtle on purpose, as in the real thing): the coupling corner, dielectric absorption
// (a slight smear of the top) and a trace of distortion. Black Gate, and the types of the period.
enum CapType { CapBlackGate = 0, CapElectro70, CapTantalum80, CapFilm, kNumCaps };
inline const char* capName (int c) { static const char* n[] = { "BLACK GATE", "70s ELECTROLYTIC", "80s TANTALUM", "POLYESTER FILM" }; return n[std::clamp (c, 0, kNumCaps - 1)]; }
struct Cap
{
    double hp = 0, da = 0, aHp = 0.0001, aDa = 0.05, daAmt = 0, h2 = 0, h3 = 0;
    void set (double fs, int type)
    {
        const double corner[kNumCaps] = { 2.0, 4.0, 5.0, 2.5 }, daMix[kNumCaps] = { 0.0, 0.03, 0.02, 0.008 },
                     d2[kNumCaps] = { 0.0, 0.0007, 0.0003, 0.0001 }, d3[kNumCaps] = { 0.0, 0.0002, 0.0010, 0.0001 };
        type = std::clamp (type, 0, kNumCaps - 1);
        aHp = 1.0 - std::exp (-2.0 * kPi * corner[type] / fs);
        aDa = 1.0 - std::exp (-2.0 * kPi * 2500.0 / fs);
        daAmt = daMix[type]; h2 = d2[type]; h3 = d3[type];
    }
    void reset() { hp = da = 0; }
    inline double process (double x)
    {
        hp += (x - hp) * aHp; double y = x - hp;
        if (daAmt > 0) { da += (y - da) * aDa; y += daAmt * (da - y); }
        return y + h2 * y * y + h3 * y * y * y;
    }
};
// the summing bus: the voices into an op-amp stage (TL082-class), soft only when driven
inline double busAmp (double x) { return ftanh (x * 0.45) / 0.45; }
// output line driver: a little softer still
inline double lineAmp (double x) { return ftanh (x * 0.35) / 0.35; }

// The stage the VOLUME knob drives (the summing bus) and the stage after MASTER, chosen with a right click on the knob.
enum StageType { StOpAmp = 0, StTransformer, StTube, StClean, kStageTypes };
inline const char* stageName (int t) { static const char* n[] = { "OP-AMP", "TRANSFORMER", "TUBE", "CLEAN" }; return n[std::clamp (t, 0, kStageTypes - 1)]; }
struct Stage
{
    int type = StOpAmp; double drive = 0.45, tubeBias = 0.22, tbOff = 0, tbNorm = 1, dc[2] {}, dcA = 0.0003; pv::Transformer xf;
    // drive: how hard the stage is hit (bus 0.45, output 0.35, as the original op-amps)
    void prepare (double fs, int t, double drv)
    {
        type = std::clamp (t, 0, kStageTypes - 1); drive = drv;
        dcA = 1.0 - std::exp (-2.0 * kPi * 4.0 / fs);
        dc[0] = dc[1] = 0;
        xf.fs = (float) fs; xf.set (0, 80.0f, (float) (0.6 * drv)); xf.clear();
        const double d = 1.4 * drv; tbOff = std::tanh (d * tubeBias); tbNorm = 1.0 / (d * (1.0 - tbOff * tbOff));
    }
    inline double process (int c, double x)
    {
        switch (type) {
            case StOpAmp:       return ftanh (x * drive) / drive;
            case StTransformer: return xf.process (c, (float) x);
            case StTube: {      // a triode: asymmetric (2nd harmonic), soft, the bias shift taken out by its coupling cap
                const double d = 1.4 * drive;
                const double y = (std::tanh (d * (x + tubeBias)) - tbOff) * tbNorm;
                dc[c] += (y - dc[c]) * dcA; return y - dc[c];
            }
            default:            return x;
        }
    }
};

// ------------------------------------------------------------------ effects (run at the host rate)
// Bucket-brigade delay (MN3009 class, 256 stages): the input filter, the BBD's soft saturation, the highs it loses
// as its clock slows down (longer delays), the output filter, and its hiss if wanted.
struct Bbd
{
    pv::Line line; pv::Biquad pre, post; double fs = 48000, lp = 0; uint32_t seed = 1u;
    void prepare (double r, double maxMs, uint32_t sd) { fs = r; line.init ((int) (fs * maxMs * 0.001) + 16); seed = sd; setBandwidth (9000.0); lp = 0; }
    void setBandwidth (double hz) { pre.lowpass ((float) fs, (float) std::min (hz, 0.45 * fs), 0.707f); post.lowpass ((float) fs, (float) std::min (hz, 0.45 * fs), 0.707f); }
    void clear() { line.clear(); pre.reset(); post.reset(); lp = 0; }
    inline float noise() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.0f - 1.0f; }
    // write x, read at 'ms'; returns the BBD output
    inline float process (float x, double ms, float hiss)
    {
        const float in = pre.process (x);
        line.push ((float) (ftanh (in * 0.8) / 0.8));
        const double dS = std::max (2.0, ms * 0.001 * fs);
        float w = line.readC ((float) dS);
        // the clock: 256 stages over the delay time; the hold between clock pulses takes off the top
        const double fClk = 128.0 / std::max (0.0003, ms * 0.001), fLp = std::min (0.4 * fs, 0.35 * fClk);
        lp += (w - lp) * (1.0 - std::exp (-2.0 * kPi * fLp / fs)); w = (float) lp;
        if (hiss > 0.0f) w += hiss * noise();
        return post.process (w);
    }
};
// Chorus (Juno-60 style: two BBDs, left and right swept 180 degrees apart by one triangle) and BBD flanger
struct ChorusFlanger
{
    Bbd bbd[2]; double fs = 48000, ph = 0, lfoS[2] {}; float fbL = 0, fbR = 0, dSm[2] {}; double bw = -1;
    void prepare (double r) { fs = r; bbd[0].prepare (fs, 60.0, 11u); bbd[1].prepare (fs, 60.0, 23u); ph = 0; fbL = fbR = 0; dSm[0] = dSm[1] = 0; lfoS[0] = lfoS[1] = 0; bw = -1; }
    void clear() { for (auto& b : bbd) b.clear(); fbL = fbR = 0; }
    // type 0 chorus (rate Hz, depth 0..1, delay ms, mix), type 1 flanger (rate, depth, manual ms, feedback -1..1, mix)
    // bandwidth: the BBD filters (Hz); hiss: 0 = none
    void process (float* L, float* R, int n, int type, double rate, double depth, double dms, double fb, double mixv, double bandwidth, float hiss)
    {
        if (bandwidth != bw) { bw = bandwidth; for (auto& b : bbd) b.setBandwidth (bw); }
        const double inc = rate / fs, aL = 1.0 - std::exp (-2.0 * kPi * std::max (2.0, 8.0 * rate) / fs);
        auto tri = [] (double p) { p -= std::floor (p); return p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p; };
        for (int i = 0; i < n; ++i) {
            ph += inc; if (ph >= 1.0) ph -= 1.0;
            // the triangle as the BBD clock oscillator follows it: corners a little round
            const double t0 = tri (ph), t1 = type == 0 ? tri (ph + 0.5) : tri (ph + 0.25);
            lfoS[0] += (t0 - lfoS[0]) * aL; lfoS[1] += (t1 - lfoS[1]) * aL;
            double d[2];
            if (type == 0) {
                const double sweep = 6.0 * depth;
                d[0] = dms + sweep * (0.5 + 0.5 * lfoS[0]); d[1] = dms + sweep * (0.5 + 0.5 * lfoS[1]);
            } else {
                d[0] = dms * (1.0 + 0.95 * depth * lfoS[0]); d[1] = dms * (1.0 + 0.95 * depth * lfoS[1]);
            }
            const float xL = L[i], xR = R[i];
            float w[2];
            for (int c = 0; c < 2; ++c) dSm[c] += (float) ((std::max (0.05, d[c]) - dSm[c]) * 0.01);
            if (type == 0) { w[0] = bbd[0].process (xL, dSm[0], hiss); w[1] = bbd[1].process (xR, dSm[1], hiss); }
            else {
                w[0] = bbd[0].process (xL + (float) fb * fbL, dSm[0], hiss); w[1] = bbd[1].process (xR + (float) fb * fbR, dSm[1], hiss);
                fbL = w[0]; fbR = w[1];
            }
            const float m = (float) mixv, norm = 1.0f / (1.0f + 0.5f * m);
            L[i] = (xL + m * w[0]) * norm; R[i] = (xR + m * w[1]) * norm;
        }
    }
};
struct Delay
{
    pv::Line l[2]; double fs = 48000, cur = -1; float lp[2] {};
    void prepare (double r) { fs = r; for (auto& x : l) x.init ((int) (fs * 2.6) + 8); cur = -1; lp[0] = lp[1] = 0; }
    void clear() { for (auto& x : l) x.clear(); lp[0] = lp[1] = 0; }
    void process (float* L, float* R, int n, double ms, double fb, double toneHz, bool ping, double mixv)
    {
        const double target = std::clamp (ms, 1.0, 2500.0) * 0.001 * fs;
        if (cur < 0) cur = target;
        const float a = (float) (1.0 - std::exp (-2.0 * kPi * toneHz / fs)), f = (float) fb, m = (float) mixv;
        for (int i = 0; i < n; ++i) {
            cur += (target - cur) * 0.0005;
            const float wL = l[0].readC ((float) cur), wR = l[1].readC ((float) cur);
            lp[0] += (wL - lp[0]) * a; lp[1] += (wR - lp[1]) * a;
            if (ping) { l[0].push (0.5f * (L[i] + R[i]) + f * lp[1]); l[1].push (f * lp[0]); }
            else { l[0].push (L[i] + f * lp[0]); l[1].push (R[i] + f * lp[1]); }
            L[i] += m * wL; R[i] += m * wR;
        }
    }
};
// Reverb: the Lexicon 480L's own factory programs, as Flexiverb 480 runs them - each type is the 480L program
// it is named after, with all of that program's settings (shape, spread, size, diffusion, bass multiply,
// crossover, the treble decay, the pre-echoes):
//   PLATE    4.1 A Plate          ROOM  2.2 Large Room        CHAMBER  2.8 Large Chamber
//   HALL     1.1 Large Hall       480   11.1 Large Random Hall (the 480L's own sound: the moving, random tank)
// DECAY sets the mid reverb time, SIZE scales the program's size, PRE-DELAY and DAMP (the high cut) are the
// program's own; choosing a type on the panel loads that program's decay, pre-delay and damping onto the knobs.
// The dry signal passes untouched; MIX adds the reverb. All five are matched in loudness.
enum RevType { RvPlate = 0, RvRoom, RvChamber, RvHall, Rv480, kRevTypes };
inline const char* revName (int t) { static const char* n[] = { "PLATE", "ROOM", "CHAMBER", "HALL", "480" }; return n[std::clamp (t, 0, kRevTypes - 1)]; }
inline const l480::Program& revProgram (int t)
{
    static const int bank[kRevTypes] = { 4, 2, 2, 1, 11 }, num[kRevTypes] = { 1, 2, 8, 1, 1 };
    t = std::clamp (t, 0, kRevTypes - 1);
    const int i = l480::findProgram (bank[t], num[t]);
    return l480::programs()[(size_t) std::max (0, i)];
}
// the program's own values for the panel's knobs: decay (s), pre-delay (ms), damping (Hz)
inline double revDefaultDecay (int t) { const auto& p = revProgram (t); return l480::programValue (p, 0); }
inline double revDefaultPre (int t)   { const auto& p = revProgram (t); return l480::programValue (p, 5); }
inline double revDefaultDamp (int t)  { const auto& p = revProgram (t); return std::min (20000.0f, l480::programValue (p, 4)); }
struct Reverb
{
    std::unique_ptr<l480::AlgoBase> algo[kRevTypes]; double fs = 48000; int cur = -1, next = -1; float fade = 1.0f;
    float v[l480::kMaxParams] {};
    // the five matched in loudness (K-weighted wet level on a sustained chord, each at its own program settings)
    static constexpr float revTrim[kRevTypes] = { 0.4340f, 0.4236f, 0.3576f, 0.3780f, 0.3077f };   // HALL as loud at MIX as the earlier reverb
    void prepare (double r, int)
    {
        fs = r;
        for (int t = 0; t < kRevTypes; ++t) {
            if (! algo[t]) algo[t] = l480::makeAlgo (revProgram (t).algo);
            algo[t]->prepare ((float) fs); algo[t]->reset();
        }
        cur = next = -1; fade = 1.0f;
    }
    void clear() { for (auto& a : algo) if (a) a->reset(); }
    void process (float* L, float* R, int n, int type, double decay, double size, double preMs, double dampHz, double mixv)
    {
        if (n <= 0 || ! algo[0]) return;
        type = std::clamp (type, 0, kRevTypes - 1);
        if (cur < 0) { cur = next = type; algo[cur]->reset(); fade = 1.0f; }
        else if (type != next) next = type;                          // fade the old one out, then the new one in
        const auto& pr = revProgram (cur);
        for (int i = 0; i < l480::kMaxParams; ++i) v[i] = l480::programValue (pr, i);
        v[0] = (float) std::clamp (decay, 0.1, 30.0);
        v[3] = (float) std::clamp (l480::programValue (pr, 3) * size, 1.0, 40.0);
        v[4] = (float) std::clamp (dampHz, 1000.0, 20000.0);
        v[5] = (float) std::clamp (preMs, 0.0, 250.0);
        v[11] = 100.0f;                                                // wet only: the dry stays outside
        algo[cur]->set (v, pr.bank);
        // the five matched in loudness (K-weighted, measured on a chord at each program's own settings)
        const float m = (float) mixv, step = (float) (1.0 / (0.012 * fs));
        l480::Ctx c;
        for (int i = 0; i < n; ++i) {
            float wl = L[i], wr = R[i];
            algo[cur]->process (wl, wr, c);
            if (next != cur) {
                fade -= step;
                if (fade <= 0.0f) { cur = next; algo[cur]->reset(); fade = 0.0f;
                                    const auto& p2 = revProgram (cur); for (int k = 0; k < l480::kMaxParams; ++k) v[k] = l480::programValue (p2, k);
                                    v[0] = (float) std::clamp (decay, 0.1, 30.0); v[3] = (float) std::clamp (l480::programValue (p2, 3) * size, 1.0, 40.0);
                                    v[4] = (float) std::clamp (dampHz, 1000.0, 20000.0); v[5] = (float) std::clamp (preMs, 0.0, 250.0); v[11] = 100.0f;
                                    algo[cur]->set (v, p2.bank); }
            } else if (fade < 1.0f) fade = std::min (1.0f, fade + step);
            const float g = m * revTrim[cur] * fade;
            L[i] += g * wl; R[i] += g * wr;
        }
    }
};

// ------------------------------------------------------------------ arpeggiator
enum ArpMode { AUp = 0, ADown, AUpDown, ARandom, AAsPlayed, AChord, kArpModes };
inline const char* arpModeName (int m) { static const char* n[] = { "UP", "DOWN", "UP/DOWN", "RANDOM", "AS PLAYED", "CHORD" }; return n[std::clamp (m, 0, 5)]; }
inline const char* arpRateName (int r) { static const char* n[] = { "1/4", "1/8 D", "1/8", "1/8 T", "1/16", "1/16 T", "1/32" }; return n[std::clamp (r, 0, 6)]; }
inline double arpRateBeats (int r) { static const double b[] = { 1.0, 0.75, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 }; return b[std::clamp (r, 0, 6)]; }

} // namespace obm
