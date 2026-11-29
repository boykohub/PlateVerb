// OBM-8 sound engine (no JUCE): one patch played by 12 voices. Minimoog-style voice (3 oscillators, noise, mixer,
// contours, glide, osc 3 / LFO / noise modulation) with Oberheim Matrix-12 character: CEM3374-type oscillators
// (triangle, saw and pulse in any combination, VCO 2 sync), the Xpander / Matrix-12 15-mode filter (4 one-pole OTA
// stages, resonance feedback, modes by mixing the stage outputs), analog drift, the voice VCA and output coupling,
// the summing bus and the output stage with a choice of capacitors. A 16-slot modulation matrix, two LFOs per voice.
// Effects: chorus / flanger, delay, reverb (the Flexiverb hall tank).
#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <array>
#include <vector>
#include "Engine.h"        // Flexiverb building blocks: pv::Line, pv::TankAlgo

namespace obm {

constexpr int kVoices = 12, kZones = 6, kModes = 15, kSlots = 16, kTick = 16;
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
    static constexpr float kPul = 0.9f, kTri = 1.1f;
    inline void step (double frac, float h) { for (int m = -1; m <= 2; ++m) buf[(n + m) & 7] += h * (float) bsResidual ((double) m - frac); }
    static float tri (double p) { return (float) (p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p); }
    // syncFrac >= 0: the master wrapped at that fraction of this sample, so this core resets there
    inline float tick (double dt, double pw, int w, double syncFrac)
    {
        const double p = phase;
        float y = 0.0f;
        if (w & WSaw) y += (float) (2.0 * p - 1.0);
        if (w & WPulse) y += p < pw ? kPul : -kPul;
        if (w & WTri) {
            double tr = tri (p) + 4.0 * dt * blamp2 (p, dt);
            double t2 = p - 0.5; if (t2 < 0) t2 += 1.0;
            tr -= 4.0 * dt * blamp2 (t2, dt);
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

// ------------------------------------------------------------------ the 15-mode filter
// Four one-pole OTA stages (zero-delay feedback, soft at each stage input), global resonance feedback.
struct XFilter
{
    double s[4] {}, y[5] {}; Adaa sat;
    void reset() { for (auto& v : s) v = 0; for (auto& v : y) v = 0; sat.reset(); }
    // G = g / (1 + g), ig = 1 / (1 + g), id = 1 / (1 + k G^4): worked out at the control rate and interpolated
    inline double process (double x, double G, double ig, double k, double id, const float* c)
    {
        const double G2 = G * G;
        const double S = (s[0] * G2 * G + s[1] * G2 + s[2] * G + s[3]) * ig;
        double u = sat ((x - k * S) * id);                       // OTA input: soft, anti-aliased
        y[0] = u;
        double in = u;
        for (int i = 0; i < 4; ++i) {
            const double v = ((i ? stageSat (in) : in) - s[i]) * G;     // the later stages bend a little each
            const double o = v + s[i];
            s[i] = o + v;
            y[i + 1] = o; in = o;
        }
        return c[0] * y[0] + c[1] * y[1] + c[2] * y[2] + c[3] * y[3] + c[4] * y[4];
    }
};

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
    double tune[3] { 0, 0, 0 };
    int waves[3] { WSaw, WSaw, WSaw };
    double pw[3] { 0.5, 0.5, 0.5 }, level[3] { 1, 1, 0 };
    double noise = 0; bool pink = false, sync2 = false, osc3Kb = true, osc3Lo = false;
    int mode = 0; double cutoff = 2000, emphasis = 0, contour = 0.5, keytrack = 0.5;
    double fa = 0.01, fd = 0.5, fs = 0.5, fr = 0.5, aa = 0.005, ad = 0.3, as = 1.0, ar = 0.3;
    double glide = 0; bool glideOn = false;
    double modMix = 0; bool oscMod = false, filtMod = false; double modAmt = 0;
    int modWave = 0;               // 0 = osc 3 (as on the Minimoog), 1.. = LFO 1 wave + 1
    double modSpeed = 5, lfo2Speed = 1; int lfo2Wave = 0;
    double velocity = 0.3, volume = 0.8, bend = 2, drift = 0.3;
    Slot slot[kSlots]; int nSlots = 0;
};

// ------------------------------------------------------------------ voice
struct Voice
{
    double fs = 96000;
    Osc osc[3]; XFilter flt; Env fenv, aenv; Rng rng; Lfo lfo1, lfo2;
    int note = -1, zone = -1, index = 0; bool held = false, keyDown = false; uint32_t age = 0;
    double pitch = 60, target = 60; float vel = 1, relVel = 0, polyAT = 0, rnd = 0;
    double transpose = 0, detune = 0, pan = 0, spreadPos = 0;
    // analog: fixed spread per voice, slow drift
    double offs[3] {}, cutOff = 0, drift[3] {}, driftT[3] {}; int driftCount = 0;
    double pinkState[3] {};
    // control-rate state
    int tickLeft = 0; double dt[3] {}, pwN[3] {}, lvl[3] {}, nz = 0, g = 0.1, gInc = 0, k = 0, kOut = 1, modDepth = 0, lfo1Val = 0;
    double G = 0.1, GInc = 0, ig = 0.9, igInc = 0, id = 1, idInc = 0;
    float gainL = 0, gainR = 0, gLInc = 0, gRInc = 0, lastO3 = 0;
    double capS = 0;               // voice output coupling capacitor
    const float* mix = modeMix (0);

    void init (uint32_t seed, int i)
    {
        index = i; rng.s = seed * 2654435761u + 1u;
        for (int o = 0; o < 3; ++o) { offs[o] = rng.next() * 0.035; osc[o].phase = 0.5 + 0.5 * rng.next(); }
        cutOff = rng.next() * 0.04;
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

    // the control step: modulation matrix, pitches, filter coefficient, envelopes, pan (every kTick samples)
    void control (const Patch& p, const Ctl& c, double bendSemi, double spread)
    {
        const double tsec = kTick / fs;
        // per-voice sources
        float S[kNumSrc] {};
        S[SFEnv] = fenv.v; S[SAEnv] = aenv.v; S[SOsc3] = lastO3; S[SNoise] = rng.next(); S[SVel] = vel; S[SRelVel] = relVel;
        S[SKey] = (float) ((pitch - 60.0) / 60.0); S[SWheel] = c.mw; S[SBend] = c.bend; S[SAT] = c.at; S[SPolyAT] = polyAT;
        S[SBreath] = c.breath; S[SFoot] = c.foot; S[SExpr] = c.expr; S[SSus] = c.sus; S[SCCA] = c.ccA; S[SCCB] = c.ccB;
        S[SRandom] = rnd; S[SVoice] = (float) (index / (double) (kVoices - 1) * 2.0 - 1.0);
        // LFO rates may be modulated: first pass for the rates only
        double D[kNumDst] {};
        auto runMatrix = [&] {
            for (int i = 0; i < kNumDst; ++i) D[i] = 0;
            for (int i = 0; i < p.nSlots; ++i) { const auto& s = p.slot[i]; D[s.dst] += s.amt * S[s.src] * (s.via ? S[s.via] : 1.0f); }
        };
        runMatrix();
        const int w1 = p.modWave > 0 ? p.modWave - 1 : LTri;
        S[SLfo1] = lfo1.step (p.modSpeed * std::exp2 (D[DLfo1Rate] * 3.0) * tsec, w1, rng);
        S[SLfo2] = lfo2.step (p.lfo2Speed * std::exp2 (D[DLfo2Rate] * 3.0) * tsec, p.lfo2Wave, rng);
        lfo1Val = S[SLfo1];
        if (p.nSlots > 0) runMatrix();

        // envelopes (times scaled by the matrix, 3 octaves each way)
        auto tm = [] (double t, double d) { return t * std::exp2 (std::clamp (d, -1.0, 1.0) * 3.0); };
        fenv.set (tm (p.fa, D[DFAtt]), tm (p.fd, D[DFDec]), p.fs, tm (p.fr, D[DFRel]), fs);
        aenv.set (tm (p.aa, D[DAAtt]), tm (p.ad, D[DADec]), p.as, tm (p.ar, D[DARel]), fs);
        // glide, drift
        if (p.glideOn && p.glide > 0.001) pitch += (target - pitch) * (1.0 - std::exp (-tsec / (p.glide * 0.35)));
        else pitch = target;
        if ((driftCount -= kTick) <= 0) { driftCount = (int) (fs * 0.05); for (int i = 0; i < 3; ++i) driftT[i] = rng.next() * 0.06; }
        for (int i = 0; i < 3; ++i) drift[i] += (driftT[i] - drift[i]) * 0.00004 * kTick;
        modDepth = std::clamp (c.mw + p.modAmt + D[DModAmt], 0.0, 1.0);
        // pitches
        const double base = pitch + transpose + detune * 0.01 - 69.0;
        const double dP[3] = { D[DPitch1], D[DPitch2], D[DPitch3] };
        for (int i = 0; i < 3; ++i) {
            const bool kb = i < 2 || p.osc3Kb;
            double semi = (kb ? base + bendSemi : 60.0 - 69.0) + p.tune[i] + 12.0 * p.range[i] + p.drift * (offs[i] + drift[i]) + (D[DPitch] + dP[i]) * 24.0;
            double f = 440.0 * std::exp2 (semi / 12.0);
            if (i == 2 && p.osc3Lo) f *= 1.0 / 128.0;
            dt[i] = std::min (0.45, f / fs);
        }
        const double dW[3] = { D[DPw1], D[DPw2], D[DPw3] }, dL[3] = { D[DLvl1], D[DLvl2], D[DLvl3] };
        for (int i = 0; i < 3; ++i) { pwN[i] = std::clamp (p.pw[i] + dW[i] * 0.45, 0.03, 0.97); lvl[i] = std::clamp (p.level[i] + dL[i], 0.0, 1.5); }
        nz = std::clamp (p.noise + D[DNoise], 0.0, 1.5);
        // filter
        const double fe = fenv.v;
        double oct = std::log2 (std::max (20.0, p.cutoff) / 261.6) + std::clamp (p.contour + D[DContour], -1.0, 1.5) * 7.0 * fe
                   + p.keytrack * (pitch - 60.0) / 12.0 + cutOff + p.drift * drift[0] * 0.3 + D[DCutoff] * 5.0;
        const double fc = std::clamp (261.6 * std::exp2 (oct), 15.0, fs * 0.42);
        const double gT = std::tan (kPi * fc / fs);
        const double em = std::clamp (p.emphasis + D[DEmph], 0.0, 1.0);
        k = em * 4.2;
        const double GT = gT / (1.0 + gT), igT = 1.0 / (1.0 + gT), GT2 = GT * GT, idT = 1.0 / (1.0 + k * GT2 * GT2);
        if (tickLeft < 0) { g = gT; G = GT; ig = igT; id = idT; }      // first tick of a note: no sweep in
        gInc = (gT - g) / kTick; GInc = (GT - G) / kTick; igInc = (igT - ig) / kTick; idInc = (idT - id) / kTick;
        kOut = 1.0 + em * 0.9;                                          // the bass lost to resonance made up, as on the hardware
        mix = modeMix (p.mode);
        // amplitude and pan
        const double velGain = 1.0 - p.velocity + p.velocity * vel;
        const double amp = velGain * p.volume * std::max (0.0, 1.0 + D[DAmp]);
        const double pn = std::clamp (pan + spread * spreadPos + D[DPan], -1.0, 1.0);
        const double a = (pn + 1.0) * kPi * 0.25;
        const float tl = (float) (std::cos (a) * amp), tr = (float) (std::sin (a) * amp);
        gLInc = (tl - gainL) / kTick; gRInc = (tr - gainR) / kTick;
    }

    // render n samples at the internal rate into L / R (added)
    void render (const Patch& p, const Ctl& c, double bendSemi, double spread, float* L, float* R, int n)
    {
        const bool useO3 = p.modWave == 0;
        const double mm = p.modMix;
        int w3 = p.waves[2]; if (w3 == 0) w3 = WPulse;           // osc 3 with no wave chosen still runs (a square) for modulation
        for (int i = 0; i < n; ++i) {
            if (tickLeft <= 0) { const bool first = tickLeft < 0; control (p, c, bendSemi, spread); if (first) { gainL += gLInc * kTick; gainR += gRInc * kTick; gLInc = gRInc = 0; } tickLeft = kTick; }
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
            mx = ftanh (mx * 0.62) * 1.45;
            // filter
            g += gInc; G += GInc; ig += igInc; id += idInc;
            double y;
            if (p.filtMod) {
                const double gg = std::min (g * fexp2 ((float) (modSrc * 3.0)), 6.0), i1 = 1.0 / (1.0 + gg), Gm = gg * i1, Gm2 = Gm * Gm;
                y = flt.process (mx * kOut, Gm, i1, k, 1.0 / (1.0 + k * Gm2 * Gm2), mix);
            } else y = flt.process (mx * kOut, G, ig, k, id, mix);
            // VCA (CA3280-type OTA): a little asymmetry, the 2nd harmonic that gives body
            const double ae = aenv.next(); fenv.next();
            double v = y * ae;
            v = ftanh (v * 0.7 + 0.06 * v * v) / 0.7;
            // voice output coupling cap: blocks the DC the VCA asymmetry makes
            capS += (v - capS) * 0.00025;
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
// (a slight smear of the top) and a trace of distortion.
enum CapType { CapBlackGate = 0, CapPhilips, CapStock, kNumCaps };
inline const char* capName (int c) { static const char* n[] = { "BLACK GATE", "PHILIPS", "STOCK" }; return n[std::clamp (c, 0, 2)]; }
struct Cap
{
    double hp = 0, da = 0, aHp = 0.0001, aDa = 0.05, daAmt = 0, h2 = 0, h3 = 0;
    void set (double fs, int type)
    {
        const double corner[3] = { 2.0, 3.5, 6.0 }, daMix[3] = { 0.0, 0.025, 0.05 }, d2[3] = { 0.0, 0.0006, 0.0004 }, d3[3] = { 0.0, 0.0002, 0.0009 };
        type = std::clamp (type, 0, 2);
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
// the summing bus: 12 voices into an op-amp stage (TL082-class), soft only when driven
inline double busAmp (double x) { return ftanh (x * 0.45) / 0.45; }
// output line driver: a little softer still
inline double lineAmp (double x) { return ftanh (x * 0.35) / 0.35; }

// ------------------------------------------------------------------ effects (run at the host rate)
struct ChorusFlanger
{
    pv::Line l[2]; double fs = 48000, ph = 0; float fbL = 0, fbR = 0, dSm[2] {};
    void prepare (double r) { fs = r; for (auto& x : l) x.init ((int) (fs * 0.06) + 8); ph = 0; fbL = fbR = 0; dSm[0] = dSm[1] = 0; }
    void clear() { for (auto& x : l) x.clear(); fbL = fbR = 0; }
    // type 0 chorus (rate Hz, depth 0..1, delay ms, mix), type 1 flanger (rate, depth, manual ms, feedback -1..1, mix)
    void process (float* L, float* R, int n, int type, double rate, double depth, double dms, double fb, double mixv)
    {
        const double inc = rate / fs;
        for (int i = 0; i < n; ++i) {
            ph += inc; if (ph >= 1.0) ph -= 1.0;
            auto tri = [] (double p) { p -= std::floor (p); return p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p; };
            double d[2];
            if (type == 0) {                                         // two taps a half cycle apart: wide, no pitch wobble in the middle
                const double sweep = 6.0 * depth;
                d[0] = dms + sweep * (0.5 + 0.5 * tri (ph)); d[1] = dms + sweep * (0.5 + 0.5 * tri (ph + 0.5));
            } else {
                d[0] = dms * (1.0 + 0.95 * depth * tri (ph)); d[1] = dms * (1.0 + 0.95 * depth * tri (ph + 0.25));
            }
            const float xL = L[i], xR = R[i];
            float w[2];
            for (int c = 0; c < 2; ++c) {
                dSm[c] += (float) ((std::max (0.05, d[c]) * 0.001 * fs - dSm[c]) * 0.01);
                w[c] = l[c].readC (std::max (2.0f, dSm[c]));
            }
            if (type == 0) { l[0].push (xL); l[1].push (xR); }
            else { l[0].push (xL + (float) fb * fbL); l[1].push (xR + (float) fb * fbR); fbL = w[0]; fbR = w[1]; }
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
// Reverb: Flexiverb's hall tank (a Lexicon-style ring of four modulated sections with early reflections)
struct Reverb
{
    pv::TankAlgo tank; pv::Line pre[2]; pv::OnePole hpL, hpR; double fs = 48000; pv::MaterialEffect me;
    float lastDecay = -1, lastSize = -1, lastDamp = -1;
    void prepare (double r)
    {
        fs = r; tank.fs = (float) fs; tank.init (pv::Hall, (float) fs);
        for (auto& p : pre) p.init ((int) (fs * 0.25) + 8);
        hpL.setCut ((float) fs, 160.0f); hpR.setCut ((float) fs, 160.0f); hpL.reset(); hpR.reset();
        lastDecay = -1; tank.clear();
    }
    void process (float* L, float* R, int n, double decay, double size, double preMs, double dampHz, double mixv)
    {
        if ((float) decay != lastDecay || (float) size != lastSize || (float) dampHz != lastDamp) {
            lastDecay = (float) decay; lastSize = (float) size; lastDamp = (float) dampHz;
            tank.update ((float) decay, (float) dampHz, (float) size, 1.25f, 0.6f, 22.0f, 0.86f, me, 1.0f);
        }
        const float pd = (float) std::max (1.0, preMs * 0.001 * fs), m = (float) mixv;
        for (int i = 0; i < n; ++i) {
            pre[0].push (L[i]); pre[1].push (R[i]);
            float iL = pre[0].read (pd), iR = pre[1].read (pd);
            iL -= hpL.lp (iL); iR -= hpR.lp (iR);
            float oL, oR; tank.process (iL * 0.6f, iR * 0.6f, 1.0f, 1.0f, oL, oR);
            L[i] += m * oL; R[i] += m * oR;
        }
    }
};

// ------------------------------------------------------------------ arpeggiator
enum ArpMode { AUp = 0, ADown, AUpDown, ARandom, AAsPlayed, AChord, kArpModes };
inline const char* arpModeName (int m) { static const char* n[] = { "UP", "DOWN", "UP/DOWN", "RANDOM", "AS PLAYED", "CHORD" }; return n[std::clamp (m, 0, 5)]; }
inline const char* arpRateName (int r) { static const char* n[] = { "1/4", "1/8 D", "1/8", "1/8 T", "1/16", "1/16 T", "1/32" }; return n[std::clamp (r, 0, 6)]; }
inline double arpRateBeats (int r) { static const double b[] = { 1.0, 0.75, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 }; return b[std::clamp (r, 0, 6)]; }

} // namespace obm
