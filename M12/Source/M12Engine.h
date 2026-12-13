// M12 engine: the Oberheim Matrix-12 / Xpander voice, built from the Xpander service manual.
//   Audio: two CEM3374 VCOs (triangle, saw, pulse; VCO 2 noise and sync), dynamic linear FM from the VCO 2 triangle
//   to VCO 1 or the VCF, the CEM3372 (two-channel VCA mixer, 4-pole OTA low-pass with voltage-controlled resonance,
//   final VCA), Oberheim's 15-mode network (one-pole cells summed through a resistor array), VCA 2.
//   Control: 5 envelopes (DADSR), 5 LFOs, 4 ramps, 3 five-point tracking generators, a lag processor, a 20-page
//   matrix of 27 sources x 47 destinations and the 12 fixed routings (KEYBD, LAG, LEV 1, VIB on VCO 1, VCO 2 and VCF).
//   The voice processor updates the modulations every 10 ms, smoothed by an RC network after the sample-and-hold.
// The single patch is the Xpander's own 196-byte format, so real SysEx patches load unchanged.
#pragma once
#include "M12DSP.h"
#include <cstring>
#include <string>

#ifndef M12_VCA_ASYM
 #define M12_VCA_ASYM 0.0
#endif
namespace m12 {

using m12dsp::ftanh; using m12dsp::stageSat; using m12dsp::Rng; using m12dsp::Adaa;
constexpr int kVoices = 12, kZones = 6, kSlots = 20, kSrc = 27, kDst = 47;
constexpr double kPi = 3.14159265358979323846;

// ------------------------------------------------------------------ the single patch (Xpander layout)
enum ModFlag { MF_KEYB = 1, MF_LAG = 2, MF_LEV1 = 4, MF_VIB = 8 };
enum WaveFlag { WF_TRI = 1, WF_SAW = 2, WF_PULSE = 4, WF_SYNC = 8, WF_NOISE = 16 };
enum LagMode { LM_LEGATO = 1, LM_EXPO = 2, LM_EQUAL = 4 };
enum EnvFlag { EF_RESET = 1, EF_MULTI = 4, EF_GATED = 8, EF_EXTRIG = 16, EF_LFOTRIG = 32, EF_DADR = 64, EF_FREERUN = 128 };
enum RampFlag { RF_GATED = 1, RF_LFOTRIG = 2, RF_EXTRIG = 4, RF_MULTI = 8 };
enum LfoWave { LW_TRI = 0, LW_UP, LW_DOWN, LW_SQUARE, LW_RANDOM, LW_NOISE, LW_SAMPLE };
enum LfoRetrig { LR_OFF = 0, LR_SINGLE, LR_MULTI, LR_EXTRIG };

struct VcoP { int freq = 12, detune = 0, pw = 31, vol = 63; int mod = MF_KEYB | MF_LEV1 | MF_VIB, wave = WF_SAW; };
struct LfoP { int speed = 32, retrigMode = 0, lag = 0, wave = 0, retrig = 0, sample = 0, amp = 0; };
struct EnvP { int flags = EF_MULTI, lfotrig = 0, delay = 0, attack = 0, decay = 20, sustain = 40, release = 20, amp = 63; };
struct TrkP { int input = 0; int pts[5] { 0, 15, 31, 47, 63 }; };
struct RampP { int rate = 0, flags = RF_MULTI, lfotrig = 0; };
struct ModE { int src = 31, amt = 0; bool q = false; int dst = 63; bool used() const { return src < 27 && dst < 47 && amt != 0; } };
struct Patch
{
    VcoP vco[2];
    int vcfFreq = 60, vcfRes = 0, vcfMode = 3, vca1 = 63, vca2 = 0, vcfMod = MF_KEYB | MF_LEV1 | MF_VIB;
    int fmAmp = 0, fmDest = 0, lagIn = 0, lagRate = 0, lagMode = 0;
    LfoP lfo[5]; EnvP env[5]; TrkP trk[3]; RampP ramp[4]; ModE mod[20];
    char name[9] { 'B', 'A', 'S', 'I', 'C', ' ', ' ', ' ', 0 };
};

inline const char* srcName (int s)
{
    static const char* n[] = { "KEYBD", "LAG", "VEL", "R.VEL", "PRESS", "TRACK 1", "TRACK 2", "TRACK 3", "RAMP 1", "RAMP 2", "RAMP 3", "RAMP 4",
                               "ENV 1", "ENV 2", "ENV 3", "ENV 4", "ENV 5", "PED 1", "PED 2", "LFO 1", "LFO 2", "LFO 3", "LFO 4", "LFO 5",
                               "VIB", "LEV 1", "LEV 2" };
    return s >= 0 && s < 27 ? n[s] : "----";
}
inline const char* dstName (int d)
{
    static const char* n[] = { "VCO1 FREQ", "VCO1 PW", "VCO1 VOL", "VCO2 FREQ", "VCO2 PW", "VCO2 VOL", "VCF FREQ", "VCF RES", "VCA1 VOL", "VCA2 VOL",
                               "LFO1 SPEED", "LFO1 AMP", "LFO2 SPEED", "LFO2 AMP", "LFO3 SPEED", "LFO3 AMP", "LFO4 SPEED", "LFO4 AMP", "LFO5 SPEED", "LFO5 AMP",
                               "ENV1 DELAY", "ENV1 ATTACK", "ENV1 DECAY", "ENV1 RELEASE", "ENV1 AMP", "ENV2 DELAY", "ENV2 ATTACK", "ENV2 DECAY", "ENV2 RELEASE", "ENV2 AMP",
                               "ENV3 DELAY", "ENV3 ATTACK", "ENV3 DECAY", "ENV3 RELEASE", "ENV3 AMP", "ENV4 DELAY", "ENV4 ATTACK", "ENV4 DECAY", "ENV4 RELEASE", "ENV4 AMP",
                               "ENV5 DELAY", "ENV5 ATTACK", "ENV5 DECAY", "ENV5 RELEASE", "ENV5 AMP", "FM AMP", "LAG RATE" };
    return d >= 0 && d < 47 ? n[d] : "----";
}
inline const char* modeName (int m)
{
    static const char* n[] = { "1 POLE LP", "2 POLE LP", "3 POLE LP", "4 POLE LP", "1 POLE HP", "2 POLE HP", "3 POLE HP", "2 POLE BP", "4 POLE BP",
                               "2 POLE NOTCH", "3 POLE PHASE", "2 HP + 1 LP", "3 HP + 1 LP", "2 NOTCH + 1 LP", "3 PHASE + 1 LP" };
    return n[std::clamp (m, 0, 14)];
}
inline const char* lfoWaveName (int w) { static const char* n[] = { "TRIANGLE", "UP SAW", "DOWN SAW", "SQUARE", "RANDOM", "NOISE", "SAMPLE" }; return n[std::clamp (w, 0, 6)]; }

// Oberheim's network: output = sum c[i] * y[i], y0 the filter input (after the resonance loop), y1..y4 the four cells.
// The coefficients are the 1 % resistor array's: products of high-pass (1 - G), low-pass (G) and all-pass (2G - 1) cells.
inline const float* networkMix (int m)
{
    static const float c[15][5] = {
        { 0, 1, 0, 0, 0 }, { 0, 0, 1, 0, 0 }, { 0, 0, 0, 1, 0 }, { 0, 0, 0, 0, 1 },          // 1-4 pole low pass
        { 1, -1, 0, 0, 0 }, { 1, -2, 1, 0, 0 }, { 1, -3, 3, -1, 0 },                         // 1-3 pole high pass
        { 0, 2, -2, 0, 0 }, { 0, 0, 4, -8, 4 },                                              // 2, 4 pole band pass
        { 1, -2, 2, 0, 0 }, { -1, 6, -12, 8, 0 },                                            // 2 pole notch, 3 pole phase
        { 0, 1, -2, 1, 0 }, { 0, 1, -3, 3, -1 }, { 0, 1, -2, 2, 0 }, { 0, -1, 6, -12, 8 } }; // + 1 pole low pass
    return c[std::clamp (m, 0, 14)];
}

// ------------------------------------------------------------------ CEM3372 low-pass core
// Four OTA one-pole cells (zero-delay feedback), voltage-controlled resonance from the fourth cell to the input.
// Runs at the voice rate (4x), in double: in float the cells lost precision at low cutoffs (a fine grain on the sound).
// As in the OBM-32's CEM3372:
//  - the resonance loop limits itself softly (the feedback path saturates), so a high resonance stays round and
//    never stands out above the note as a thin, glassy whistle;
//  - the input pair's soft curve is driven by the lower band only, so it rounds the sound without folding the top
//    back down as grit;
//  - the later cells bend smoothly (no hard corner where the old curve was clamped).
struct Cem3372
{
    double s[4] {}, y[5] {}, uLo = 0, aLo = 0.08, lv = 0.9;
    void reset() { for (auto& v : s) v = 0; for (auto& v : y) v = 0; uLo = 0; }
    static inline double lim (double v, double L) { return L * ftanh (v / L); }
    inline double process (double x, double G, double ig, double k, double id, const float* c)
    {
        const double G2 = G * G, Gp = G2 * G2;
        const double S = (s[0] * G2 * G + s[1] * G2 + s[2] * G + s[3]) * ig;
        const double y4 = Gp * (x - k * S) * id + S;                  // the linear answer for the fourth cell
        const double uL = x - k * lim (y4, lv);
        uLo += (uL - uLo) * aLo;
        const double u = uL + (ftanh (uLo) - uLo);
        y[0] = u;
        double in = u;
        for (int i = 0; i < 4; ++i) {
            const double v = ((i ? ftanh (in * 0.8) * 1.25 : in) - s[i]) * G;
            const double o = v + s[i]; s[i] = o + v; y[i + 1] = o; in = o;
        }
        return c[0] * y[0] + c[1] * y[1] + c[2] * y[2] + c[3] * y[3] + c[4] * y[4];
    }
};

// ------------------------------------------------------------------ SysEx: the Xpander / Matrix-12 single patch dump
// F0 10 02 01 00 <program> then 196 bytes, each sent as two bytes (low 7 bits, then bit 7), then F7.
inline bool decodePatch (const uint8_t* d, size_t n, Patch& p)
{
    if (n < 6 + 392) return false;
    if (! (d[0] == 0xF0 && d[1] == 0x10 && d[2] == 0x02 && d[3] == 0x01 && d[4] == 0x00)) return false;
    const uint8_t* b = d + 6; int pos = 0;
    auto rd = [&] () -> int { const int v = (b[pos] & 0x7F) | ((b[pos + 1] & 1) << 7); pos += 2; return v; };
    auto sb = [] (int v) { return v > 127 ? v - 256 : v; };
    for (auto& v : p.vco) { v.freq = rd(); v.detune = sb (rd()); v.pw = rd(); v.vol = rd(); v.mod = rd(); v.wave = rd(); }
    p.vcfFreq = rd(); p.vcfRes = rd(); p.vcfMode = rd(); p.vca1 = rd(); p.vca2 = rd(); p.vcfMod = rd();
    p.fmAmp = rd(); p.fmDest = rd(); p.lagIn = rd(); p.lagRate = rd(); p.lagMode = rd();
    for (auto& l : p.lfo) { l.speed = rd(); l.retrigMode = rd(); l.lag = rd(); l.wave = rd(); l.retrig = rd(); l.sample = rd(); l.amp = rd(); }
    for (auto& e : p.env) { e.flags = rd(); e.lfotrig = rd(); e.delay = rd(); e.attack = rd(); e.decay = rd(); e.sustain = rd(); e.release = rd(); e.amp = rd(); }
    for (auto& t : p.trk) { t.input = rd(); for (auto& q : t.pts) q = rd(); }
    for (auto& r : p.ramp) { r.rate = rd(); r.flags = rd(); r.lfotrig = rd(); }
    for (auto& m : p.mod) {
        m.src = rd(); const int a = rd(); m.dst = rd();
        m.amt = (a & 0x3F) * ((a & 0x40) ? -1 : 1); m.q = (a & 0x80) != 0;
    }
    for (int i = 0; i < 8; ++i) { int c = rd(); p.name[i] = (char) (c >= 32 && c < 127 ? c : ' '); }
    p.name[8] = 0;
    // keep everything in range (some old dumps carry stray bits)
    auto cl = [] (int& v, int lo, int hi) { v = std::clamp (v, lo, hi); };
    for (auto& v : p.vco) { cl (v.freq, 0, 63); cl (v.detune, -31, 31); cl (v.pw, 0, 63); cl (v.vol, 0, 63); v.mod &= 15; v.wave &= 31; }
    cl (p.vcfFreq, 0, 127); cl (p.vcfRes, 0, 63); cl (p.vcfMode, 0, 14); cl (p.vca1, 0, 63); cl (p.vca2, 0, 63); p.vcfMod &= 15;
    cl (p.fmAmp, 0, 63); cl (p.fmDest, 0, 1); cl (p.lagIn, 0, 26); cl (p.lagRate, 0, 63); p.lagMode &= 7;
    for (auto& l : p.lfo) { cl (l.speed, 0, 63); cl (l.retrigMode, 0, 3); cl (l.lag, 0, 1); cl (l.wave, 0, 6); cl (l.retrig, 0, 63); cl (l.sample, 0, 26); cl (l.amp, 0, 63); }
    for (auto& e : p.env) { e.flags &= 255; cl (e.lfotrig, 0, 5); for (int* v : { &e.delay, &e.attack, &e.decay, &e.sustain, &e.release, &e.amp }) cl (*v, 0, 63); }
    for (auto& t : p.trk) { cl (t.input, 0, 26); for (auto& q : t.pts) cl (q, 0, 63); }
    for (auto& r : p.ramp) { cl (r.rate, 0, 63); r.flags &= 15; cl (r.lfotrig, 0, 5); }
    return true;
}
// every single patch in a .syx file (a single dump, a bank, or an all-data dump)
// the other way: a single patch dump, so a voice's own patch can be stored with a preset
inline std::vector<uint8_t> encodePatch (const Patch& p, int prog = 0)
{
    std::vector<uint8_t> o { 0xF0, 0x10, 0x02, 0x01, 0x00, (uint8_t) (prog & 0x7F) };
    auto wr = [&] (int v) { v &= 0xFF; o.push_back ((uint8_t) (v & 0x7F)); o.push_back ((uint8_t) (v >> 7)); };
    for (auto& v : p.vco) { wr (v.freq); wr (v.detune); wr (v.pw); wr (v.vol); wr (v.mod); wr (v.wave); }
    wr (p.vcfFreq); wr (p.vcfRes); wr (p.vcfMode); wr (p.vca1); wr (p.vca2); wr (p.vcfMod);
    wr (p.fmAmp); wr (p.fmDest); wr (p.lagIn); wr (p.lagRate); wr (p.lagMode);
    for (auto& l : p.lfo) { wr (l.speed); wr (l.retrigMode); wr (l.lag); wr (l.wave); wr (l.retrig); wr (l.sample); wr (l.amp); }
    for (auto& e : p.env) { wr (e.flags); wr (e.lfotrig); wr (e.delay); wr (e.attack); wr (e.decay); wr (e.sustain); wr (e.release); wr (e.amp); }
    for (auto& t : p.trk) { wr (t.input); for (auto q : t.pts) wr (q); }
    for (auto& r : p.ramp) { wr (r.rate); wr (r.flags); wr (r.lfotrig); }
    for (auto& m : p.mod) { wr (m.src); wr ((std::abs (m.amt) & 0x3F) | (m.amt < 0 ? 0x40 : 0) | (m.q ? 0x80 : 0)); wr (m.dst); }
    for (int i = 0; i < 8; ++i) wr (p.name[i] ? p.name[i] : ' ');
    o.push_back (0xF7);
    return o;
}
inline std::vector<Patch> decodeFile (const uint8_t* d, size_t n)
{
    std::vector<Patch> out;
    for (size_t i = 0; i + 6 + 392 <= n; ++i)
        if (d[i] == 0xF0 && d[i + 1] == 0x10 && d[i + 2] == 0x02 && d[i + 3] == 0x01 && d[i + 4] == 0x00) {
            Patch p; if (decodePatch (d + i, n - i, p)) { out.push_back (p); i += 6 + 392 - 1; }
        }
    return out;
}

// ------------------------------------------------------------------ value tables (0..63 front-panel values)
inline double envTime (double v) { v = std::clamp (v, 0.0, 63.0); return v <= 0.0 ? 0.0005 : 0.002 * std::exp (v * 0.13); }   // 2 ms ... 7 s
#ifndef M12_PARA
 #define M12_PARA 4.0
#endif
#ifndef M12_FLT_IN
 #define M12_FLT_IN 0.7
#endif
#ifndef M12_PRE_LP
 #define M12_PRE_LP 32000.0
#endif
#ifndef M12_DRIFT
 #define M12_DRIFT 0.05
#endif
#ifndef M12_NOISE
 #define M12_NOISE 2e-5
#endif
#ifndef M12_VCF_KREF
 #define M12_VCF_KREF 36.0
#endif
#ifndef M12_VCF_TRACK
 #define M12_VCF_TRACK 1.0
#endif
#ifndef M12_VCF_PIVOT
 #define M12_VCF_PIVOT 48.0
#endif
#ifndef M12_LFO_STEP
 #define M12_LFO_STEP 8.8
#endif
#ifndef M12_PITCH_P
 #define M12_PITCH_P 4.0
#endif
#ifndef M12_PITCH_K
 #define M12_PITCH_K 12.8
#endif
#ifndef M12_PW_P
 #define M12_PW_P 4.0
#endif
// LFO rate, fitted to the hardware demo: speed 40 ~ 2 Hz, 49 ~ 4 Hz (0.08 ... 12 Hz)
inline double lfoHz (double v) { return 0.084 * std::exp2 (std::clamp (v, 0.0, 63.0) / M12_LFO_STEP); }
// Matrix amount response on the VCO pitch and pulse-width destinations. Measured on the hardware demo:
// LFO amount 20 gives ~0.14 semitone of vibrato, envelope amount ~62 sweeps a tom by about an octave,
// so the response is strongly curved (fine control at small amounts). Keyboard and lag (tracking) stay linear.
inline double amountFor (const ModE& m)
{
    const bool pitch = m.dst == 0 || m.dst == 3, pw = m.dst == 1 || m.dst == 4;
    if ((! pitch && ! pw) || m.src == 0 || m.src == 1) return m.amt;
    const double a = std::abs (m.amt) / 63.0, sg = m.amt < 0 ? -1.0 : 1.0;
    return pitch ? sg * M12_PITCH_K * std::pow (a, M12_PITCH_P) : sg * 63.0 * std::pow (a, M12_PW_P);
}
inline double lagTime (double v) { v = std::clamp (v, 0.0, 63.0); return v <= 0.0 ? 0.0 : 30.0 * std::exp2 ((v - 63.0) / 5.0); } // s per octave (linear)

// ------------------------------------------------------------------ global performance state of a zone (its MIDI channel)
struct Ctl { float lev1 = 0, lev2 = 0, ped1 = 0, ped2 = 0, press = 0; bool sustain = false; };

// settings that are not part of the patch
struct Global
{
    float vib = 0;                 // VIB: the master vibrato LFO, -1..1 times its amplitude
    double bendSemis = 2.0;        // LEV 1 on the VCOs: up to a whole tone
    double fs = 192000;            // voice rate (host rate x oversampling)
    double ctlPeriod = 0.010;      // the voice processor's update period
    double rcTau = 0.0025;         // RC smoothing after the sample-and-hold
    int vcaType = 0;               // 0 = after ECO 601 (lower distortion), 1 = early
    double spread = 0;
    double card = 0.5;             // VOICE CARDS: how different the 12 voice cards are (0 = identical)
};

// ------------------------------------------------------------------ one voice
struct Voice
{
    // state the processor sets
    int note = -1, zone = -1, index = 0; bool held = false, keyDown = false, legato = false; uint32_t age = 0;
    float vel = 1, relVel = 0, polyAT = 0; double transpose = 0, detune = 0, pan = 0, spreadPos = 0;
    int pitchNote = 60;

    // control state
    struct EnvS { int st = 0; double v = 0, t = 0; bool gate = false; } env[5];          // st: 0 idle 1 delay 2 attack 3 decay 4 sustain 5 release
    struct LfoS { double ph = 0; float out = 0, sm = 0, rnd = 0, held = 0; bool wrapped = false; } lfo[5];
    struct RampS { double v = 1; bool run = false; } ramp[4];
    double lagOut = 0, lagFrom = 0, lagTo = 0, lagT = 0; bool lagInit = false;
    double ctlClock = 0;
    float S[27] {};
    // smoothed analog control values (after the RC network)
    double cP1 = 60, cP2 = 60, cPw1 = .5, cPw2 = .5, cV1 = 1, cV2 = 1, cF = 60, cR = 0, cA1 = 1, cA2 = 0, cFm = 0;
    double mid[11] {};   // first RC stage of the two-stage control smoothing
    double prevT[11] {}; // the voice processor's previous values (each new one is approached in a straight line)
    double tP1 = 60, tP2 = 60, tPw1 = .5, tPw2 = .5, tV1 = 1, tV2 = 1, tF = 60, tR = 0, tA1 = 1, tA2 = 0, tFm = 0;
    // audio state
    m12dsp::Osc o1, o2; Cem3372 flt; Adaa vcaSat; Rng rng; double capS = 0, vcaState = 0, inCap = 0, pre1 = 0, pre2 = 0, preA = 0.5;
    double drift[2] {}, driftT[2] {}, driftM[2] {}, offs[3] {}, driftClock = 0; int driftCount = 0;
    double cardOff[4] {}, para = 0, paraA = 0.5;   // this voice card's own tolerances; the filter's extra pole
    int inner = 0; double dt1 = 0, dt2 = 0, dInc1 = 0, dInc2 = 0, G = .1, GInc = 0, ig = .9, igInc = 0, id = 1, idInc = 0, k = 0;
    double pw1 = .5, pw2 = .5, v1 = 1, v2 = 1, a = 0, aInc = 0, fmd = 0;
    float gL = 0, gR = 0;
    double level = 1.0;      // the voice's own volume (multi patches)
    const float* mix = networkMix (3);
    bool silent = true; int silentCount = 0; double capIn = 0.0004, capOut = 0.0003;

    void init (uint32_t seed, int i)
    {
        index = i; rng.s = seed * 2654435761u + 7u;
        o1.phase = 0.5 + 0.5 * rng.next(); o2.phase = 0.5 + 0.5 * rng.next();
        for (auto& o : offs) o = rng.next();
        for (auto& c : cardOff) c = rng.next();
    }
    bool active() const { return ! silent; }

    // --------------------------------------------------------------- note events
    // legatoNote: a new note while this voice's key is still down (unison); SINGLE triggers then do not restart
    void start (int n, int pn, float velocity, bool legatoNote, const Patch& p)
    {
        const bool wasActive = active();
        note = n; pitchNote = pn; vel = velocity; held = true; keyDown = true; relVel = 0;
        legato = wasActive && legatoNote;
        for (int e = 0; e < 5; ++e) {
            const auto& ep = p.env[e];
            if (! legato || (ep.flags & EF_MULTI) || env[e].st == 0) trigEnv (e, ep);
            env[e].gate = true;
        }
        for (int r = 0; r < 4; ++r)
            if ((! legato || (p.ramp[r].flags & RF_MULTI)) && ! (p.ramp[r].flags & RF_LFOTRIG)) { ramp[r].v = 0; ramp[r].run = true; }
        for (int l = 0; l < 5; ++l) {
            const int m = p.lfo[l].retrigMode;
            if ((m == LR_SINGLE && ! legato) || m == LR_MULTI) lfo[l].ph = p.lfo[l].retrig / 64.0;
        }
        if (! wasActive) {
            silent = false; silentCount = 0; ctlClock = 1e9;        // control step at once
            lagInit = false; flt.reset(); vcaSat.reset(); capS = 0; inCap = 0; inner = 0; first = true; primeCap = true;
        }
    }
    void release (float rv)
    {
        held = false; keyDown = false; relVel = rv;
        for (auto& e : env) e.gate = false;
    }
    void kill() { silent = true; for (auto& e : env) { e.st = 0; e.v = 0; } }
    bool first = true, primeCap = true;

    void trigEnv (int e, const EnvP& ep)
    {
        auto& s = env[e];
        if (ep.flags & EF_RESET) s.v = 0;
        s.st = 1; s.t = 0;
    }

    // --------------------------------------------------------------- control: envelopes, LFOs, ramps, tracks, lag, matrix
    void control (const Patch& p, const Ctl& c, const Global& g, double dt)
    {
        // sources that need no computation
        S[0] = (float) ((pitchNote - 36) / 63.0);
        S[2] = vel; S[3] = relVel; S[4] = std::max (c.press, polyAT);
        S[17] = c.ped1; S[18] = c.ped2; S[24] = g.vib; S[25] = c.lev1; S[26] = c.lev2;
        // matrix sums: first the parts the modulators themselves need (rates, amps, times)
        double D[47] {};
        auto runMatrix = [&] {
            for (auto& v : D) v = 0;
            for (const auto& m : p.mod) {
                if (! m.used()) continue;
                double v = amountFor (m) * S[m.src];                   // in the destination's own units (semitones on VCO / VCF)
                if (m.q) v = std::round (v);                            // quantize: whole steps
                D[m.dst] += v;
            }
        };
        runMatrix();
        // LFOs
        for (int l = 0; l < 5; ++l) {
            const auto& lp = p.lfo[l]; auto& s = lfo[l];
            const double sp = std::clamp (lp.speed + D[10 + 2 * l], 0.0, 63.0);
            const double amp = std::clamp ((lp.amp + D[11 + 2 * l]) / 63.0, 0.0, 1.0);
            s.ph += lfoHz (sp) * dt; s.wrapped = false;
            if (s.ph >= 1.0) { s.ph -= std::floor (s.ph); s.wrapped = true; s.rnd = rng.next(); s.held = S[std::clamp (lp.sample, 0, 26)]; }
            double w;
            switch (lp.wave) {
                case LW_TRI: w = s.ph < 0.5 ? 4 * s.ph - 1 : 3 - 4 * s.ph; break;
                case LW_UP: w = 2 * s.ph - 1; break;
                case LW_DOWN: w = 1 - 2 * s.ph; break;
                case LW_SQUARE: w = s.ph < 0.5 ? 1 : -1; break;
                case LW_RANDOM: w = s.rnd; break;
                case LW_NOISE: w = rng.next(); break;
                default: w = s.held; break;
            }
            if (lp.lag) s.sm += (float) ((w - s.sm) * (1.0 - std::exp (-dt / 0.03))); else s.sm = (float) w;
            s.out = (float) (s.sm * amp);
            S[19 + l] = s.out;
        }
        auto lfoTrig = [&] (int src) { return src >= 0 && src < 5 ? lfo[src].wrapped : false; };
        // envelopes
        for (int e = 0; e < 5; ++e) {
            const auto& ep = p.env[e]; auto& s = env[e];
            if ((ep.flags & EF_LFOTRIG) && lfoTrig (ep.lfotrig) && (! (ep.flags & EF_GATED) || keyDown)) trigEnv (e, ep);
            const bool gate = s.gate || (ep.flags & EF_FREERUN);
            const double ts = 1.0 + g.card * 0.10 * cardOff[3];   // voice card: envelope timing capacitor tolerance
            const double tD = envTime (ep.delay + D[20 + 5 * e]) * ts, tA = envTime (ep.attack + D[21 + 5 * e]) * ts,
                         tDc = envTime (ep.decay + D[22 + 5 * e]) * ts, tR = envTime (ep.release + D[23 + 5 * e]) * ts;
            const double sus = ep.sustain / 63.0;
            switch (s.st) {
                case 1: s.t += dt; if (s.t >= tD || ep.delay == 0) { s.st = 2; } if (! gate && ! (ep.flags & EF_FREERUN)) s.st = 5; break;
                case 2: s.v += dt / std::max (0.0005, tA); if (s.v >= 1) { s.v = 1; s.st = 3; } if (! gate) s.st = 5; break;
                case 3: s.v += (sus - s.v) * (1 - std::exp (-dt / (tDc * 0.33)));
                        if (! gate) s.st = 5;
                        else if (std::abs (s.v - sus) < 2e-3) s.st = (ep.flags & (EF_DADR | EF_FREERUN)) ? 5 : 4;   // DADR: no sustain
                        break;
                case 4: s.v = sus; if (! gate || (ep.flags & EF_FREERUN)) s.st = 5; break;
                case 5: s.v -= s.v * (1 - std::exp (-dt / (tR * 0.33))); if (s.v < 1e-4) { s.v = 0; s.st = 0; } break;
                default: break;
            }
            const double amp = std::clamp ((ep.amp + D[24 + 5 * e]) / 63.0, 0.0, 1.0);
            S[12 + e] = (float) (s.v * amp);
        }
        // ramps
        for (int r = 0; r < 4; ++r) {
            const auto& rp = p.ramp[r]; auto& s = ramp[r];
            if ((rp.flags & RF_LFOTRIG) && lfoTrig (rp.lfotrig) && (! (rp.flags & RF_GATED) || keyDown)) { s.v = 0; s.run = true; }
            if (s.run) { const double t = envTime (rp.rate); s.v = rp.rate == 0 ? 1.0 : s.v + dt / t; if (s.v >= 1) { s.v = 1; s.run = false; } }
            S[8 + r] = (float) s.v;
        }
        // lag processor
        {
            const double in = S[std::clamp (p.lagIn, 0, 26)];
            const double rate = std::clamp (p.lagRate + D[46], 0.0, 63.0);
            if (! lagInit || rate <= 0.0 || ((p.lagMode & LM_LEGATO) && ! legato)) { lagOut = in; lagInit = true; lagFrom = lagTo = in; lagT = 0; }
            else {
                if (std::abs (in - lagTo) > 1e-6) { lagFrom = lagOut; lagTo = in; lagT = 0; }
                const double oct = std::abs (lagTo - lagFrom) * 63.0 / 12.0;              // keyboard units -> octaves
                if (p.lagMode & LM_EQUAL) {
                    const double T = lagTime (rate) * 1.8; lagT += dt; const double f = std::min (1.0, lagT / std::max (1e-4, T));
                    lagOut = lagFrom + (lagTo - lagFrom) * ((p.lagMode & LM_EXPO) ? 1 - std::exp (-4 * f) : f);
                } else if (p.lagMode & LM_EXPO) {
                    const double tau = lagTime (rate) * 1.8 / 4.0; lagOut += (lagTo - lagOut) * (1 - std::exp (-dt / std::max (1e-4, tau)));
                } else {
                    const double step = dt / std::max (1e-4, lagTime (rate)) * 12.0 / 63.0;      // linear: seconds per octave
                    if (lagOut < lagTo) lagOut = std::min (lagTo, lagOut + step); else lagOut = std::max (lagTo, lagOut - step);
                    (void) oct;
                }
            }
            S[1] = (float) lagOut;
        }
        // tracking generators (positive-only inputs use point 1 as zero, bipolar inputs point 3)
        for (int t = 0; t < 3; ++t) {
            const auto& tp = p.trk[t];
            const int in = std::clamp (tp.input, 0, 26);
            const bool bip = in == 19 || in == 20 || in == 21 || in == 22 || in == 23 || in == 24 || in == 25;
            double x = S[in]; double pos = bip ? (x + 1) * 2.0 : x * 4.0; pos = std::clamp (pos, 0.0, 4.0);
            const int i0 = std::min (3, (int) pos); const double f = pos - i0;
            const double y = (tp.pts[i0] + (tp.pts[i0 + 1] - tp.pts[i0]) * f) / 63.0;
            S[5 + t] = (float) (bip ? y * 2.0 - tp.pts[2] / 31.5 : y);
        }
        // second pass with every source in place
        runMatrix();

        // the 12 fixed routings and the audio-side targets
        const double bend = c.lev1 * g.bendSemis, vibS = g.vib;
        // KEYBD adds the key (VCOs from the bottom C of the keyboard, the VCF from MIDI note 0); LAG replaces it
        auto track = [&] (int flags, double keyRef, double slope = 1.0) {
            double v = 0;
            const double key = (flags & MF_LAG) ? lagOut * 63.0 + 36.0 : pitchNote;
            if (flags & (MF_LAG | MF_KEYB)) v += M12_VCF_PIVOT + slope * (key - M12_VCF_PIVOT) - keyRef;
            if (flags & MF_LEV1) v += bend;
            if (flags & MF_VIB) v += vibS;
            return v;
        };
        for (int o = 0; o < 2; ++o) {
            const auto& vp = p.vco[o];
            const double semi = 24.0 + vp.freq + D[o * 3] + vp.detune / 31.0 * 0.5 + track (vp.mod, 36.0) + transpose + detune * 0.01
                              + 0.012 * offs[o];
            const double pw = std::clamp (vp.pw + D[o * 3 + 1], 0.0, 63.0);
            const double vol = std::clamp (vp.vol + D[o * 3 + 2], 0.0, 63.0) / 63.0;
            (o == 0 ? tP1 : tP2) = semi; (o == 0 ? tPw1 : tPw2) = std::clamp (1.0 - pw / 63.0, 0.02, 0.98); (o == 0 ? tV1 : tV2) = vol;
        }
        tF = 12.0 + std::clamp (p.vcfFreq + D[6] + track (p.vcfMod, M12_VCF_KREF, M12_VCF_TRACK), -24.0, 140.0);  // VCF FREQ: one semitone per step, 0 = C0 (16 Hz) before tracking
        tF += g.card * 0.7 * cardOff[0];                     // voice card: cutoff trim (about +-0.35 semitone at 50 %)
        tR = std::clamp (p.vcfRes + D[7], 0.0, 63.0) / 63.0 * (1.0 + g.card * 0.10 * cardOff[1]);
        tA1 = std::clamp (p.vca1 + D[8], 0.0, 63.0) / 63.0;
        tA2 = std::clamp (p.vca2 + D[9], 0.0, 63.0) / 63.0;
        tFm = std::clamp (p.fmAmp + D[45], 0.0, 63.0) / 63.0;
        mix = networkMix (p.vcfMode);
        // analog drift
        // the voice is silent when every envelope that can open VCA 2 has finished and the VCAs are closed
        const double level = tA1 * tA2;
        bool anyEnv = false; for (auto& e : env) if (e.st != 0) anyEnv = true;
        if (! held && ! anyEnv && level * std::max (tV1, tV2) < 1e-4) { if (++silentCount > 3) silent = true; } else silentCount = 0;
        if (! held && ! anyEnv && cA2 < 1e-4 && tA2 < 1e-4) silent = true;
    }

    // --------------------------------------------------------------- audio, at the voice rate (4x the host)
    void render (const Patch& p, const Ctl& c, const Global& g, float* L, float* R, int n)
    {
        const int w1 = (p.vco[0].wave & 7), w2raw = p.vco[1].wave;
        const bool noise2 = (w2raw & WF_NOISE) != 0, sync = (w2raw & WF_SYNC) != 0;
        const int w2 = noise2 ? 0 : (w2raw & 7);
        const int sw1 = (w1 & WF_TRI ? m12dsp::WTri : 0) | (w1 & WF_SAW ? m12dsp::WSaw : 0) | (w1 & WF_PULSE ? m12dsp::WPulse : 0);
        const int sw2 = (w2 & WF_TRI ? m12dsp::WTri : 0) | (w2 & WF_SAW ? m12dsp::WSaw : 0) | (w2 & WF_PULSE ? m12dsp::WPulse : 0);
        const bool fmVco = p.fmDest == 0;
        const double ctlDt = g.ctlPeriod;
        const double vcaDrive = g.vcaType == 1 ? 0.9 : 0.4;
        preA = 1.0 - std::exp (-2.0 * kPi * std::min ((double) M12_PRE_LP, 0.45 * g.fs) / g.fs); capIn = 1.0 - std::exp (-2.0 * kPi * 12.0 / g.fs); capOut = 1.0 - std::exp (-2.0 * kPi * 8.0 / g.fs);
        flt.aLo = 1.0 - std::exp (-2.0 * kPi * 2500.0 / g.fs);
        for (int i = 0; i < n; ++i) {
            // the voice processor: a new set of values every ctlPeriod
            ctlClock += 1.0 / g.fs;
            if (ctlClock >= ctlDt) { ctlClock = 0; { const double t0[11] { tP1, tP2, tPw1, tPw2, tV1, tV2, tF, tR, tA1, tA2, tFm }; for (int q = 0; q < 11; ++q) prevT[q] = t0[q]; } control (p, c, g, ctlDt); if (first) { { const double t1[11] { tP1, tP2, tPw1, tPw2, tV1, tV2, tF, tR, tA1, tA2, tFm }; for (int q = 0; q < 11; ++q) prevT[q] = t1[q]; } cP1 = tP1; cP2 = tP2; cPw1 = tPw1; cPw2 = tPw2; cV1 = tV1; cV2 = tV2; cF = tF; cR = tR; cA1 = tA1; cA2 = tA2; cFm = tFm; const double v0[11] { cP1, cP2, cPw1, cPw2, cV1, cV2, cF, cR, cA1, cA2, cFm }; for (int q = 0; q < 11; ++q) mid[q] = v0[q]; } }
            // RC smoothing and the exponential converters, every 16 samples
            if (inner <= 0) {
                inner = 16;
                // two RC stages: the 10 ms steps of the voice processor are smoothed enough that they leave no
                // 100 Hz sidebands (a faint buzz on high notes) while the timing stays the hardware's
                const double a = 1.0 - std::exp (-16.0 / (g.fs * g.rcTau * 0.6));
                int si = 0;
                // each new value of the voice processor is reached by a straight line over its 10 ms period, not in
                // one step: a sweep is a smooth curve instead of a staircase of 100 small jumps per second, which a
                // resonant filter turned into a grainy, buzzing, digital-sounding edge
                const double fr = std::min (1.0, ctlClock / ctlDt);
                auto sm = [a, &si, fr, this] (double& cur, double tgt) { const double tg = prevT[si] + (tgt - prevT[si]) * fr; double& m = mid[si++]; m += (tg - m) * a; cur += (m - cur) * a; };
                sm (cP1, tP1); sm (cP2, tP2); sm (cPw1, tPw1); sm (cPw2, tPw2); sm (cV1, tV1); sm (cV2, tV2);
                sm (cF, tF); sm (cR, tR); sm (cA1, tA1); sm (cA2, tA2); sm (cFm, tFm);
                // slow, smooth thermal wander of each VCO (two RC stages, ~0.25 Hz). Run here, every 16 samples, and not
                // with the 10 ms voice-processor steps, so it leaves no 100 Hz sidebands (a faint buzz on high notes)
                {
                    const double dtw = 16.0 / g.fs;
                    driftClock -= dtw;
                    if (driftClock <= 0) { driftClock = 0.35 + 0.3 * (0.5 + 0.5 * rng.next()); for (int q = 0; q < 2; ++q) driftT[q] = rng.next(); }
                    const double ka = 1.0 - std::exp (-dtw / 0.6);
                    for (int q = 0; q < 2; ++q) { driftM[q] += (driftT[q] - driftM[q]) * ka; drift[q] += (driftM[q] - drift[q]) * ka; }
                }
                const double d1 = std::min (0.45, 440.0 * std::exp2 ((cP1 + M12_DRIFT * drift[0] - 69.0) / 12.0) / g.fs);
                const double d2 = std::min (0.45, 440.0 * std::exp2 ((cP2 + M12_DRIFT * drift[1] - 69.0) / 12.0) / g.fs);
                // CEM3372: the cutoff moves down a little as resonance rises (the manual's re-tune after calibration)
                const double fc = std::clamp (440.0 * std::exp2 ((cF - 69.0) / 12.0) * (1.0 - 0.05 * cR), 8.0, g.fs * 0.45);
                const double gT = std::tan (kPi * fc / g.fs);
                // the CEM3372's cells are not ideal integrators: a little extra loss well above the cutoff, so the
                // slope keeps falling smoothly instead of leaving a thin, glassy top (follows the cutoff)
                paraA = 1.0 - std::exp (-2.0 * kPi * std::min (fc * M12_PARA, 0.45 * g.fs) / g.fs);
                const double kk = 4.25 * cR, GT = gT / (1 + gT), igT = 1 / (1 + gT), G2 = GT * GT, idT = 1 / (1 + kk * G2 * G2);
                const double aT = cA1 * cA2;
                if (first) { dt1 = d1; dt2 = d2; G = GT; ig = igT; id = idT; this->a = aT; first = false; }
                dInc1 = (d1 - dt1) / 16; dInc2 = (d2 - dt2) / 16; GInc = (GT - G) / 16; igInc = (igT - ig) / 16; idInc = (idT - id) / 16; aInc = (aT - this->a) / 16;
                k = kk; pw1 = cPw1; pw2 = cPw2; v1 = cV1; v2 = cV2; fmd = cFm;
                // pan: the voice's own position plus the spread
                const double pn = std::clamp (pan + g.spread * spreadPos, -1.0, 1.0), an = (pn + 1) * kPi * 0.25;
                gL = (float) std::cos (an); gR = (float) std::sin (an);
            }
            --inner;
            // a voice coming out of silence: on the hardware the VCOs and the filter run all the time and only the VCAs
            // close, so the filter is already settled when the note starts. Run them ~25 ms ahead (output discarded)
            // so the note does not begin with the filter's own start-up transient (a low thump through a closed filter)
            if (primeCap) {
                primeCap = false;
                auto dc = [] (int w, double pw) { return (w & m12dsp::WPulse) ? m12dsp::Osc::kPul * (2.0 * pw - 1.0) : 0.0; };
                inCap = (v1 * (sw1 ? dc (sw1, pw1) : 0.0) + v2 * (noise2 ? 0.0 : dc (sw2, pw2))) * 0.55; pre1 = pre2 = inCap;
                const int pre = (int) (0.025 * g.fs);
                for (int j = 0; j < pre; ++j) {
                    const float q1 = sw1 ? o1.tick (dt1, pw1, sw1, -1.0) : (o1.tick (dt1, pw1, m12dsp::WSaw, -1.0), 0.0f);
                    const float q2 = noise2 ? (o2.tick (dt2, pw2, m12dsp::WSaw, -1.0), rng.next()) : (sw2 ? o2.tick (dt2, pw2, sw2, sync ? o1.wrapFrac : -1.0)
                                                                                                      : (o2.tick (dt2, pw2, m12dsp::WSaw, sync ? o1.wrapFrac : -1.0), 0.0f));
                    double xq = (v1 * q1 + v2 * q2) * 0.55;
                    pre1 += (xq - pre1) * preA; pre2 += (pre1 - pre2) * preA; xq = pre2;
                    inCap += (xq - inCap) * capIn; xq -= inCap;
                    flt.process (xq * M12_FLT_IN, G, ig, k, id, mix);
                }
            }
            dt1 += dInc1; dt2 += dInc2; G += GInc; ig += igInc; id += idInc; this->a += aInc;
            // dynamic FM: the VCO 2 triangle through the multiplying DAC into VCO 1's linear FM input or the VCF
            const double tri2 = o2.phase < 0.5 ? 4 * o2.phase - 1 : 3 - 4 * o2.phase;
            double d1 = dt1;
            if (fmVco && fmd > 0) d1 = std::clamp (dt1 * (1.0 + 2.0 * fmd * tri2), 0.0, 0.45);
            const float s1 = sw1 ? o1.tick (d1, pw1, sw1, -1.0) : (o1.tick (d1, pw1, m12dsp::WSaw, -1.0), 0.0f);
            const float s2 = noise2 ? (o2.tick (dt2, pw2, m12dsp::WSaw, -1.0), rng.next()) : (sw2 ? o2.tick (dt2, pw2, sw2, sync ? o1.wrapFrac : -1.0)
                                                                                              : (o2.tick (dt2, pw2, m12dsp::WSaw, sync ? o1.wrapFrac : -1.0), 0.0f));
            // CEM3372 two-channel mixer into the filter
            double x = (v1 * s1 + v2 * s2) * 0.55 + M12_NOISE * rng.next();      // + the circuit's noise floor (lets a resonant filter start)
            // the coupling capacitor into the CEM3372: a pulse wave's DC (narrow widths) never reaches the VCA, so the
            // envelopes cannot turn it into a sub-bass thump; the bass stays clean and round
            // the CEM3374 outputs and the mixer have a finite bandwidth: nothing ultrasonic reaches the CEM3372's input
            // stage, so its soft limiting has nothing up there to fold back into the audio band (a high, glassy buzz)
            pre1 += (x - pre1) * preA; pre2 += (pre1 - pre2) * preA; x = pre2;
            inCap += (x - inCap) * capIn; x -= inCap;
            double Gm = G, igm = ig, idm = id;
            if (! fmVco && fmd > 0) {                       // FM into the VCF's exponential frequency input
                const double gg = std::min (G / (1 - G) * std::exp2 (fmd * 4.0 * tri2), 8.0);
                igm = 1 / (1 + gg); Gm = gg * igm; const double G2 = Gm * Gm; idm = 1 / (1 + k * G2 * G2);
            }
            double y = (1.0 / M12_FLT_IN) * flt.process (x * M12_FLT_IN, Gm, igm, k, idm, mix);
            para += (y - para) * paraA; y = para;
            // VCA 1 (in the CEM3372) and VCA 2: OTA soft at high level; ECO 601 lowered the final VCA's distortion
            double v = y * this->a;
            v = vcaSat (v * vcaDrive + M12_VCA_ASYM * v * v) / vcaDrive;      // anti-aliased curve
            capS += (v - capS) * capOut;                  // output coupling
            v -= capS;
            const double lv = v * level * (1.0 + g.card * 0.08 * cardOff[2]);      // voice card: output level trim
            L[i] += (float) lv * gL; R[i] += (float) lv * gR;
        }
    }
};

} // namespace m12
