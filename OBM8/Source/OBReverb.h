// OBM-32 reverb: impulse responses (convolution) and a 4-band EQ on the reverb.
//
// The IR: one stereo file (left side to the left, right to the right), one mono file (both sides), or two files,
// LEFT and RIGHT. Two stereo files are a true-stereo pair (as Bricasti and other libraries ship them: the LEFT file
// is what the room returns, left and right, for the left input; the RIGHT file the same for the right input).
// Two mono files: the left input through the LEFT file, the right through the RIGHT. With no file: the built-in
// room. Every IR is matched in energy, so they are all equally loud; LENGTH shortens the tail (a smooth fade).
//
// The EQ: low and high bands as shelf or bell, two bells between, each with its own frequency, gain and Q. The
// curves are matched to the analog circuit's response (matched poles, the magnitude matched at DC, the centre
// and the Nyquist frequency), and the EQ runs at twice the host rate (below 80 kHz), so the top bands keep their
// analog shape right up to 20 kHz - no cramping.
#pragma once
#define OBM_HAS_IRVERB 1
#ifndef OBM_RV_HEAD
#define OBM_RV_HEAD 4096
#endif
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <atomic>
#include <algorithm>

namespace obm {

enum EqType { EqShelf = 0, EqBell = 1 };

// the analog band's magnitude squared at frequency f (Hz)
inline double eqMag2 (int kind, double f, double f0, double gdb, double q)
{
    // kind: 0 low shelf, 1 bell, 2 high shelf
    const double A = std::pow (10.0, gdb / 40.0), x = f / f0, x2 = x * x;
    q = std::max (0.1, q);
    if (kind == 1) {
        const double r = (1.0 - x2) * (1.0 - x2), n = x * A / q, d = x / (A * q);
        return (r + n * n) / (r + d * d);
    }
    const double sA = std::sqrt (A), m = x2 * A / (q * q);
    if (kind == 0) { const double n = A - x2, d = 1.0 - A * x2; return A * A * (n * n + m) / (d * d + m); }
    const double n = 1.0 - A * x2, d = A - x2; (void) sA;
    return A * A * (n * n + m) / (d * d + m);
}

struct EqBand
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z[2][2] {};
    void reset() { for (auto& c : z) c[0] = c[1] = 0; }
    // matched design (Vicanek): poles by impulse invariance, the zeros from the magnitude at DC, centre, Nyquist
    void design (int kind, double f0, double gdb, double q, double fs)
    {
        if (std::abs (gdb) < 0.01) { b0 = 1; b1 = b2 = a1 = a2 = 0; return; }
        f0 = std::clamp (f0, 10.0, 0.47 * fs); q = std::clamp (q, 0.1, 20.0);
        const double A = std::pow (10.0, gdb / 40.0), w0 = 2.0 * juce::MathConstants<double>::pi * f0 / fs;
        double wp = w0, zeta = 0.5 / q;
        if (kind == 1) zeta = 0.5 / (A * q);
        else if (kind == 0) wp = w0 / std::sqrt (A);
        else wp = w0 * std::sqrt (A);
        const double e = std::exp (-zeta * wp);
        a1 = zeta < 1.0 ? -2.0 * e * std::cos (wp * std::sqrt (1.0 - zeta * zeta)) : -2.0 * e * std::cosh (wp * std::sqrt (zeta * zeta - 1.0));
        a2 = e * e;
        const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2), A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2), A2 = -4.0 * a2;
        const double H0 = eqMag2 (kind, 1e-9 * f0, f0, gdb, q), H1 = eqMag2 (kind, 0.5 * fs, f0, gdb, q), Hc = eqMag2 (kind, f0, f0, gdb, q);
        const double s = std::sin (0.5 * w0), p1 = s * s, p0 = 1.0 - p1, p2 = 4.0 * p0 * p1;
        const double B0 = A0 * H0, B1 = A1 * H1;
        const double B2 = (Hc * (A0 * p0 + A1 * p1 + A2 * p2) - B0 * p0 - B1 * p1) / p2;
        const double sB0 = std::sqrt (B0), sB1 = std::sqrt (B1), W = 0.5 * (sB0 + sB1);
        b0 = 0.5 * (W + std::sqrt (std::max (0.0, W * W + B2)));
        b1 = 0.5 * (sB0 - sB1);
        b2 = b0 > 1e-12 ? -B2 / (4.0 * b0) : 0.0;
    }
    inline float process (int c, float xf)
    {
        const double x = xf, y = b0 * x + z[c][0];
        z[c][0] = b1 * x - a1 * y + z[c][1]; z[c][1] = b2 * x - a2 * y;
        return (float) y;
    }
};

struct EqSettings { bool on = false; int t1 = EqShelf, t4 = EqShelf; double f[4] { 100, 400, 2500, 8000 }, g[4] {}, q[4] { 0.71, 1.0, 1.0, 0.71 }; };
inline int eqKind (const EqSettings& s, int b) { return b == 0 ? (s.t1 == EqShelf ? 0 : 1) : (b == 3 ? (s.t4 == EqShelf ? 2 : 1) : 1); }

// an IR to another rate: windowed sinc (Kaiser, 32 zero crossings each side), band-limited when going down
inline double besselI0 (double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; if (t < 1e-12 * s) break; } return s; }
inline juce::AudioBuffer<float> resampleSinc (const juce::AudioBuffer<float>& in, double from, double to)
{
    if (std::abs (from - to) < 0.5 || in.getNumSamples() == 0) return in;
    const double ratio = from / to, cut = std::min (1.0, to / from) * 0.96;
    const int nIn = in.getNumSamples(), nOut = (int) std::ceil (nIn / ratio);
    const double W = 32.0 / cut;                                   // the window's half-width, in input samples
    const double beta = 8.6, i0b = besselI0 (beta), pi = juce::MathConstants<double>::pi;
    // the kernel in a table, 512 steps per input sample (linear between)
    const int res = 512, half = (int) std::ceil (W * res) + 2;
    std::vector<float> tab ((size_t) half + 2);
    for (int j = 0; j < (int) tab.size(); ++j) {
        const double d = (double) j / res, r = std::min (1.0, d / W);
        const double sn = d < 1e-9 ? 1.0 : std::sin (pi * cut * d) / (pi * cut * d);
        tab[(size_t) j] = (float) (cut * sn * besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b);
    }
    auto ker = [&] (double d) { d = std::abs (d) * res; const int j = (int) d; if (j >= half) return 0.0f; const float f = (float) (d - j); return tab[(size_t) j] + (tab[(size_t) j + 1] - tab[(size_t) j]) * f; };
    juce::AudioBuffer<float> out (in.getNumChannels(), nOut);
    std::vector<float> w;
    for (int i = 0; i < nOut; ++i) {
        const double t = i * ratio; const int lo = std::max (0, (int) std::ceil (t - W)), hi = std::min (nIn - 1, (int) std::floor (t + W));
        w.clear(); for (int k = lo; k <= hi; ++k) w.push_back (ker (t - k));
        for (int c = 0; c < in.getNumChannels(); ++c) {
            const float* x = in.getReadPointer (c) + lo; float acc = 0;
            for (size_t j = 0; j < w.size(); ++j) acc += x[j] * w[j];
            out.setSample (c, i, acc);
        }
    }
    return out;
}

// the built-in room: decorrelated noise, a few early reflections, a tail that darkens as it decays (RT60 = len)
inline juce::AudioBuffer<float> builtinIr (double fs, double len)
{
    len = std::clamp (len, 0.2, 15.0);
    const int N = (int) (len * fs * 1.05);
    juce::AudioBuffer<float> b (2, N); b.clear();
    for (int c = 0; c < 2; ++c) {
        juce::Random rnd (0x5eed + 977 * c);
        double lp = 0, hp = 0, hpX = 0;
        const double hpA = std::exp (-2.0 * juce::MathConstants<double>::pi * 70.0 / fs);
        auto* d = b.getWritePointer (c);
        for (int i = 0; i < N; ++i) {
            const double t = i / fs, env = std::pow (10.0, -3.0 * t / len);            // -60 dB at len
            const double fc = 2500.0 + 11000.0 * std::exp (-2.2 * t / len);           // the air and walls take the top first
            const double a = 1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * fc / fs);
            const double nz = rnd.nextFloat() * 2.0 - 1.0;
            lp += (nz - lp) * a;
            hp = hpA * (hp + lp - hpX); hpX = lp;                                      // no rumble
            const double onset = std::min (1.0, t / 0.012);                            // the diffuse field builds up
            d[i] = (float) (hp * env * onset * onset);
        }
        // early reflections: sparse, a different pattern on each side
        static const double ert[2][8] = { { 7.1, 11.3, 17.9, 23.4, 31.0, 38.7, 47.2, 58.9 }, { 8.3, 13.6, 19.2, 26.1, 29.8, 41.5, 50.3, 61.7 } };
        for (int k = 0; k < 8; ++k) {
            const int at = (int) (ert[c][k] * 0.001 * fs);
            if (at < N) d[at] += (float) ((k % 2 ? -0.5 : 0.55) * std::pow (0.86, k));
        }
        // the end: a short fade so nothing stops abruptly
        const int fl = std::min (N, (int) (0.05 * fs));
        for (int i = 0; i < fl; ++i) d[N - 1 - i] *= (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * i / fl));
    }
    return b;
}

struct IrReverb
{
    static constexpr float kWet = 1.267f;      // the wet level: as loud at MIX as the previous reverb (HALL), on a sustained chord
    static constexpr int kHead = OBM_RV_HEAD;
    juce::dsp::Convolution convL { juce::dsp::Convolution::NonUniform { kHead } }, convR { juce::dsp::Convolution::NonUniform { kHead } };
    std::atomic<bool> ts { false };            // true stereo: four paths (else two: left to left, right to right)
    juce::AudioBuffer<float> bL, bR;
    std::vector<float> dly[2]; int dw = 0;
    EqBand band[4]; EqSettings cur; bool curValid = false;
    std::unique_ptr<juce::dsp::Oversampling<float>> eqOs; double eqFs = 96000;
    double fs = 48000; int maxBlock = 512;
    void prepare (double r, int block)
    {
        fs = r; maxBlock = std::max (1, block);
        juce::dsp::ProcessSpec spec { fs, (juce::uint32) maxBlock, 2 };
        convL.prepare (spec); convR.prepare (spec);
        bL.setSize (2, maxBlock); bR.setSize (2, maxBlock);
        eqOs.reset();
        if (fs < 80000.0) {
            eqOs = std::make_unique<juce::dsp::Oversampling<float>> (2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
            eqOs->initProcessing ((size_t) maxBlock);
        }
        eqFs = eqOs ? 2.0 * fs : fs;
        for (auto& d : dly) d.assign ((size_t) (0.26 * fs) + 4, 0.0f);
        dw = 0; for (auto& b : band) b.reset(); curValid = false;
    }
    void clear() { convL.reset(); convR.reset(); for (auto& d : dly) std::fill (d.begin(), d.end(), 0.0f); for (auto& b : band) b.reset(); if (eqOs) eqOs->reset(); }
    // ir: 4 channels - LL, LR (the left input to the left and right outputs), RL, RR - at the file's rate
    void load (const juce::AudioBuffer<float>& ir, double irRate)
    {
        const int n = ir.getNumSamples();
        const bool cross = ir.getRMSLevel (1, 0, n) > 0.0f || ir.getRMSLevel (2, 0, n) > 0.0f;
        using C = juce::dsp::Convolution;
        if (cross) {
            juce::AudioBuffer<float> l (2, n), r (2, n);
            l.copyFrom (0, 0, ir, 0, 0, n); l.copyFrom (1, 0, ir, 1, 0, n);
            r.copyFrom (0, 0, ir, 2, 0, n); r.copyFrom (1, 0, ir, 3, 0, n);
            convL.loadImpulseResponse (std::move (l), irRate, C::Stereo::yes, C::Trim::no, C::Normalise::no);
            convR.loadImpulseResponse (std::move (r), irRate, C::Stereo::yes, C::Trim::no, C::Normalise::no);
        } else {
            juce::AudioBuffer<float> l (2, n);
            l.copyFrom (0, 0, ir, 0, 0, n); l.copyFrom (1, 0, ir, 3, 0, n);
            convL.loadImpulseResponse (std::move (l), irRate, C::Stereo::yes, C::Trim::no, C::Normalise::no);
        }
        ts = cross;
    }
    void setEq (const EqSettings& s)
    {
        bool same = curValid && s.on == cur.on && s.t1 == cur.t1 && s.t4 == cur.t4;
        for (int b = 0; b < 4 && same; ++b) same = s.f[b] == cur.f[b] && s.g[b] == cur.g[b] && s.q[b] == cur.q[b];
        if (same) return;
        cur = s; curValid = true;
        for (int b = 0; b < 4; ++b) band[b].design (eqKind (s, b), s.f[b], s.g[b], s.q[b], eqFs);
    }
    void process (float* L, float* R, int n, double preMs, double mix, const EqSettings& eq)
    {
        setEq (eq);
        const int D = (int) dly[0].size(), pre = std::clamp ((int) std::round (preMs * 0.001 * fs), 0, D - 2);
        const bool stereo4 = ts.load();
        for (int done = 0; done < n;) {
            const int m = std::min (maxBlock, n - done);
            float* l = L + done; float* r = R + done;
            for (int i = 0; i < m; ++i) {
                dly[0][(size_t) dw] = l[i]; dly[1][(size_t) dw] = r[i];
                int rd = dw - pre; if (rd < 0) rd += D;
                const float xl = dly[0][(size_t) rd], xr = dly[1][(size_t) rd];
                if (stereo4) { bL.setSample (0, i, xl); bL.setSample (1, i, xl); bR.setSample (0, i, xr); bR.setSample (1, i, xr); }
                else { bL.setSample (0, i, xl); bL.setSample (1, i, xr); }
                if (++dw >= D) dw = 0;
            }
            juce::dsp::AudioBlock<float> al (bL.getArrayOfWritePointers(), 2, (size_t) m), ar (bR.getArrayOfWritePointers(), 2, (size_t) m);
            convL.process (juce::dsp::ProcessContextReplacing<float> (al));
            if (stereo4) convR.process (juce::dsp::ProcessContextReplacing<float> (ar));
            const float g = (float) mix * kWet;
            float* l0 = bL.getWritePointer (0); float* l1 = bL.getWritePointer (1);
            const float* r0 = bR.getReadPointer (0); const float* r1 = bR.getReadPointer (1);
            if (stereo4) for (int i = 0; i < m; ++i) { l0[i] += r0[i]; l1[i] += r1[i]; }     // the wet pair, in bL
            if (cur.on && (cur.g[0] != 0 || cur.g[1] != 0 || cur.g[2] != 0 || cur.g[3] != 0)) {
                juce::dsp::AudioBlock<float> wet (bL.getArrayOfWritePointers(), 2, (size_t) m);
                auto up = eqOs ? eqOs->processSamplesUp (wet) : wet;
                float* u0 = up.getChannelPointer (0); float* u1 = up.getChannelPointer (1);
                for (size_t i = 0; i < up.getNumSamples(); ++i)
                    for (auto& b : band) { u0[i] = b.process (0, u0[i]); u1[i] = b.process (1, u1[i]); }
                if (eqOs) eqOs->processSamplesDown (wet);
            }
            for (int i = 0; i < m; ++i) { l[i] += g * l0[i]; r[i] += g * l1[i]; }
            done += m;
        }
    }
};

} // namespace obm
