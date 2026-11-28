// OBM-8 sound engine: Minimoog-style voice (3 oscillators, noise, mixer, contours, glide, osc 3 / noise
// modulation) with Oberheim Matrix-12 character: CEM3340-type oscillators (triangle, saw and pulse, any
// combination, VCO 2 sync), the Xpander / Matrix-12 15-mode filter (4 one-pole OTA stages, resonance feedback,
// modes by mixing the stage outputs), analog drift. 8 voices, 6 zones with Matrix-12 voice assignment.
#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <array>

namespace obm {

constexpr int kVoices = 8, kZones = 6, kModes = 15;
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
        { 0, 0, 0, 0, 1 },          // LP4
        { 0, 0, 0, 1, 0 },          // LP3
        { 0, 0, 1, 0, 0 },          // LP2
        { 0, 1, 0, 0, 0 },          // LP1
        { 1, -3, 3, -1, 0 },        // HP3
        { 1, -2, 1, 0, 0 },         // HP2
        { 1, -1, 0, 0, 0 },         // HP1
        { 0, 0, 4, -8, 4 },         // BP4
        { 0, 2, -2, 0, 0 },         // BP2
        { 1, -2, 2, 0, 0 },         // N2
        { 1, -3, 6, -4, 0 },        // PH3
        { 0, 1, -2, 1, 0 },         // HP2 + LP1
        { 0, 1, -3, 3, -1 },        // HP3 + LP1
        { 0, 1, -2, 2, 0 },         // N2 + LP1
        { 0, 1, -3, 6, -4 } };      // PH3 + LP1
    return c[std::clamp (m, 0, kModes - 1)];
}

// small fast random
struct Rng { uint32_t s = 0x12345678u; float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s & 0xffffff) / 8388607.5f - 1.0f; } };

// ------------------------------------------------------------------ band-limited steps
inline double blep (double t, double dt)            // polyBLEP residual
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0; }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
    return 0.0;
}
inline double blamp (double t, double dt)           // polyBLAMP residual (corners of the triangle)
{
    if (t < dt) { t = t / dt - 1.0; return -1.0 / 3.0 * t * t * t; }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt + 1.0; return 1.0 / 3.0 * t * t * t; }
    return 0.0;
}

// CEM3340-type oscillator: one core, saw / triangle / pulse outputs mixed as switched on
struct Osc
{
    double phase = 0.0;
    double out (double dt, double pw, bool saw, bool tri, bool pulse) const
    {
        double y = 0.0;
        if (saw) y += (2.0 * phase - 1.0) - blep (phase, dt);
        if (pulse) {
            double p = phase < pw ? 1.0 : -1.0;
            p += blep (phase, dt);
            double t2 = phase - pw; if (t2 < 0) t2 += 1.0;
            p -= blep (t2, dt);
            y += p * 0.9;
        }
        if (tri) {
            double tr = phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase;
            tr += 4.0 * dt * blamp (phase, dt);
            double t2 = phase - 0.5; if (t2 < 0) t2 += 1.0;
            tr -= 4.0 * dt * blamp (t2, dt);
            y += tr * 1.1;                          // the 3340's triangle sits a little lower than the ramp: levelled
        }
        return y;
    }
    // advance; returns the fraction of the sample after the wrap (for sync), or -1
    double step (double dt) { phase += dt; if (phase >= 1.0) { phase -= 1.0; return phase / dt; } return -1.0; }
};

// ------------------------------------------------------------------ the 15-mode filter
// Four one-pole OTA stages (zero-delay feedback, tanh at each stage input), global resonance feedback.
struct XFilter
{
    double s[4] {}, y[5] {};
    void reset() { for (auto& v : s) v = 0; for (auto& v : y) v = 0; }
    inline double process (double x, double g, double k, int mode)
    {
        const double G = g / (1.0 + g);
        // estimate of the output from the states (linear), for the feedback
        const double G2 = G * G, G4 = G2 * G2;
        const double S = (s[0] * G * G * G + s[1] * G * G + s[2] * G + s[3]) / (1.0 + g);   // stage contributions
        double u = (x - k * S) / (1.0 + k * G4);
        u = std::tanh (u);                                   // OTA input stage: soft at high levels / resonance
        y[0] = u;
        double in = u;
        for (int i = 0; i < 4; ++i) {
            const double v = (std::tanh (in) - s[i]) * G;     // each OTA stage bends a little
            const double o = v + s[i];
            s[i] = o + v;
            y[i + 1] = o; in = o;
        }
        const float* c = modeMix (mode);
        return c[0] * y[0] + c[1] * y[1] + c[2] * y[2] + c[3] * y[3] + c[4] * y[4];
    }
};

// ------------------------------------------------------------------ envelope (CEM3310-like RC curves)
struct Env
{
    enum Stage { Idle, Att, Dec, Sus, Rel } st = Idle;
    double v = 0.0;
    double a = 0.01, d = 0.2, s = 0.7, r = 0.3, fs = 96000;
    void gate (bool on) { if (on) st = Att; else if (st != Idle) st = Rel; }
    void kill() { st = Idle; v = 0; }
    static double coef (double t, double fs) { return 1.0 - std::exp (-1.0 / (std::max (0.0005, t) * fs)); }
    inline double next()
    {
        switch (st) {
            case Att: v += (1.25 - v) * coef (a * 0.62, fs); if (v >= 1.0) { v = 1.0; st = Dec; } break;   // aims past the top: analog attack curve
            case Dec: v += (s - v) * coef (d * 0.32, fs); if (std::abs (v - s) < 1e-4) st = Sus; break;
            case Sus: v += (s - v) * 0.002; break;
            case Rel: v += (0.0 - v) * coef (r * 0.32, fs); if (v < 1e-5) { v = 0; st = Idle; } break;
            default: break;
        }
        return v;
    }
    bool active() const { return st != Idle; }
};

// ------------------------------------------------------------------ a patch (one per zone)
struct Patch
{
    // oscillators: range in octaves from 8' (-2 = 32' ... +2 = 2'), osc 3 can be LO (a modulator)
    int range[3] { 0, 0, -1 };
    double tune[3] { 0, 0, 0 };                 // semitones (osc 1: fine only, osc 2 / 3: +-7)
    bool saw[3] { true, true, true }, tri[3] { false, false, false }, pulse[3] { false, false, false };
    double pw[3] { 0.5, 0.5, 0.5 };
    double level[3] { 1, 1, 0 };
    double noise = 0; bool pink = false;
    bool sync2 = false, osc3Kb = true, osc3Lo = false;
    // filter
    int mode = 0; double cutoff = 2000, emphasis = 0, contour = 0.5, keytrack = 0.5;
    double fa = 0.01, fd = 0.5, fs = 0.5, fr = 0.5;
    double aa = 0.005, ad = 0.3, as = 1.0, ar = 0.3;
    // controllers
    double glide = 0; bool glideOn = false;
    double modMix = 0;                          // 0 = osc 3, 1 = noise
    bool oscMod = false, filtMod = false;
    double modAmt = 0;                          // base modulation amount (added to the mod wheel)
    double velocity = 0.3, volume = 0.8, bend = 2;
    double drift = 0.3;                         // analog: oscillator drift and voice-to-voice spread
};

// ------------------------------------------------------------------ voice
struct Voice
{
    double fs = 96000;
    Osc osc[3]; XFilter flt; Env fenv, aenv; Rng rng;
    int note = -1, zone = -1; bool held = false; uint32_t age = 0;
    double pitch = 60, target = 60, vel = 1;
    double pan = 0;                             // -1 ... +1, set per voice
    // analog: fixed spread per voice, slow drift
    double offs[3] {}, cutOff = 0, drift[3] {}, driftT[3] {}; int driftCount = 0;
    double pinkState[3] {};
    void init (uint32_t seed)
    {
        rng.s = seed * 2654435761u + 1u;
        for (int i = 0; i < 3; ++i) { offs[i] = rng.next() * 0.035; osc[i].phase = 0.5 + 0.5 * rng.next(); }   // up to +-3.5 cents
        cutOff = rng.next() * 0.04;                                                                                // +-4 % cutoff
    }
    void start (int n, double velocity, bool legato)
    {
        note = n; held = true; vel = velocity; target = n;
        if (! legato || ! aenv.active()) { fenv.gate (true); aenv.gate (true); }
        if (pitch < 0) pitch = n;
    }
    void release() { held = false; fenv.gate (false); aenv.gate (false); }
    bool active() const { return aenv.active(); }

    // one sample at the internal rate; mw = mod wheel 0..1, bendSemi = pitch bend in semitones
    inline double render (const Patch& p, double mw, double bendSemi)
    {
        fenv.a = p.fa; fenv.d = p.fd; fenv.s = p.fs; fenv.r = p.fr; fenv.fs = fs;
        aenv.a = p.aa; aenv.d = p.ad; aenv.s = p.as; aenv.r = p.ar; aenv.fs = fs;
        // glide (portamento): exponential in pitch
        if (p.glideOn && p.glide > 0.001) pitch += (target - pitch) * (1.0 - std::exp (-1.0 / (p.glide * 0.35 * fs)));
        else pitch = target;
        // analog drift: a new random target every ~50 ms, slewed
        if (--driftCount <= 0) { driftCount = (int) (fs * 0.05); for (int i = 0; i < 3; ++i) driftT[i] = rng.next() * 0.06; }
        for (int i = 0; i < 3; ++i) drift[i] += (driftT[i] - drift[i]) * 0.00004;
        // modulation source: osc 3 (as heard) or noise, scaled by mod wheel + base amount
        const double white = rng.next();
        const double modDepth = std::clamp (mw + p.modAmt, 0.0, 1.0);
        double o3dt;
        {
            const double kb = p.osc3Kb ? pitch : 60.0;
            const double semi = kb - 69.0 + p.tune[2] + 12.0 * p.range[2] + bendSemi * (p.osc3Kb ? 1 : 0) + p.drift * (offs[2] + drift[2]);
            double f = 440.0 * std::pow (2.0, semi / 12.0);
            if (p.osc3Lo) f *= 1.0 / 128.0;                  // LO: a sub-audio modulator
            o3dt = std::min (0.45, f / fs);
        }
        const double o3 = osc[2].out (o3dt, p.pw[2], p.saw[2], p.tri[2], p.pulse[2] || ! (p.saw[2] || p.tri[2]));
        const double modSrc = ((1.0 - p.modMix) * o3 + p.modMix * white) * modDepth;
        // oscillators 1 and 2
        double dt[2];
        for (int i = 0; i < 2; ++i) {
            double semi = pitch - 69.0 + p.tune[i] + 12.0 * p.range[i] + bendSemi + p.drift * (offs[i] + drift[i]);
            if (p.oscMod) semi += modSrc * 12.0;
            dt[i] = std::min (0.45, 440.0 * std::pow (2.0, semi / 12.0) / fs);
        }
        double mix = p.level[0] * osc[0].out (dt[0], p.pw[0], p.saw[0], p.tri[0], p.pulse[0])
                   + p.level[1] * osc[1].out (dt[1], p.pw[1], p.saw[1], p.tri[1], p.pulse[1])
                   + p.level[2] * o3;
        // noise: white or pink (three-pole approximation)
        double nz = white;
        if (p.pink) {
            pinkState[0] = 0.99765 * pinkState[0] + white * 0.0990460;
            pinkState[1] = 0.96300 * pinkState[1] + white * 0.2965164;
            pinkState[2] = 0.57000 * pinkState[2] + white * 1.0526913;
            nz = (pinkState[0] + pinkState[1] + pinkState[2] + white * 0.1848) * 0.25;
        }
        mix += p.noise * nz;
        // advance: osc 1 is the sync master for osc 2
        const double wrap = osc[0].step (dt[0]);
        if (p.sync2 && wrap >= 0.0) osc[1].phase = wrap * dt[1];
        else osc[1].step (dt[1]);
        osc[2].step (o3dt);
        // mixer: the summing amp saturates gently when pushed
        mix = std::tanh (mix * 0.45) / 0.45 * 0.5;
        // filter: cutoff, contour, keyboard tracking, osc 3 / noise modulation, voice spread
        const double fe = fenv.next();
        double oct = std::log2 (std::max (20.0, p.cutoff) / 261.6) + p.contour * 7.0 * fe
                   + p.keytrack * (pitch - 60.0) / 12.0 + cutOff + p.drift * drift[0] * 0.3;
        if (p.filtMod) oct += modSrc * 3.0;
        const double fc = std::clamp (261.6 * std::pow (2.0, oct), 15.0, fs * 0.42);
        const double g = std::tan (kPi * fc / fs);
        const double k = p.emphasis * 4.2;
        double y = flt.process (mix * (1.0 + p.emphasis * 0.7), g, k, p.mode);   // some of the level lost to resonance made up, as on the hardware
        const double ae = aenv.next();
        const double velGain = 1.0 - p.velocity + p.velocity * vel;
        return y * ae * velGain * p.volume;
    }
};

// ------------------------------------------------------------------ zones and voice assignment (Matrix-12)
enum AssignMode { Rotate = 0, Reassign, Reset, UniLo, UniHi, UniLast, kNumAssign };
inline const char* assignName (int m) { static const char* n[] = { "ROTATE", "REASSIGN", "RESET", "UNI LO", "UNI HI", "UNI LAST" }; return n[std::clamp (m, 0, 5)]; }

struct Zone
{
    bool on = false; int channel = 0 /* 0 = omni */, lo = 0, hi = 127, mode = Rotate;
    int rot = 0;                              // rotate pointer
    int held[128] {}; int nHeld = 0;          // notes held (unison modes), in order
    bool sustain = false;
    double mw = 0, bend = 0;
    bool accepts (int ch, int n) const { return on && (channel == 0 || channel == ch) && n >= lo && n <= hi; }
    void addHeld (int n) { removeHeld (n); if (nHeld < 128) held[nHeld++] = n; }
    void removeHeld (int n) { for (int i = 0; i < nHeld; ++i) if (held[i] == n) { for (int j = i; j < nHeld - 1; ++j) held[j] = held[j + 1]; --nHeld; return; } }
    int unisonNote() const
    {
        if (nHeld == 0) return -1;
        if (mode == UniLast) return held[nHeld - 1];
        int b = held[0]; for (int i = 1; i < nHeld; ++i) b = mode == UniLo ? std::min (b, held[i]) : std::max (b, held[i]); return b;
    }
};

} // namespace obm
