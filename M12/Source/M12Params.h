// M12 parameters: every field of the Xpander single patch as a plugin parameter, plus the master settings
// (VIB, levers and pedals, control timing, output stage), zones, voices, effects and arpeggiator.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "M12Engine.h"

using namespace juce;

inline String zid (int z, const char* k) { return "z" + String (z + 1) + k; }
inline String vid (int v, const char* k) { return "v" + String (v + 1) + k; }
inline String noteName (int n) { static const char* nn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; n = jlimit (0, 127, n); return String (nn[n % 12]) + String (n / 12 - 1); }
inline String hz (float v) { return v >= 1000 ? String (v / 1000.f, 2) + " kHz" : (v < 10 ? String (v, 2) : String ((int) std::round (v))) + " Hz"; }
inline const StringArray& delayDivs() { static StringArray a { "1/32", "1/16 T", "1/16", "1/8 T", "1/16 D", "1/8", "1/4 T", "1/8 D", "1/4", "1/2 T", "1/4 D", "1/2", "1/1" }; return a; }
inline double delayDivBeats (int i) { static const double b[] = { 0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75, 1.0, 4.0 / 3.0, 1.5, 2.0, 4.0 }; return b[jlimit (0, 12, i)]; }
inline const StringArray& outChars() { static StringArray a { "MATRIX-12", "MATRIX-12 EARLY VCA", "CLEAN", "CONSOLE TRANSFORMER", "TAPE", "TUBE", "OP-AMP DRIVEN" }; return a; }

// one patch field bound to one parameter: a value, or a bit of a flags byte
struct Field
{
    String id; std::function<int& (m12::Patch&)> ref; int mask = 0; int offset = 0;
};
inline const std::vector<Field>& fields()
{
    static std::vector<Field> f = [] {
        std::vector<Field> v;
        auto val = [&v] (const String& id, std::function<int& (m12::Patch&)> r, int offset = 0) { Field x; x.id = id; x.ref = r; x.offset = offset; v.push_back (x); };
        auto bit = [&v] (const String& id, std::function<int& (m12::Patch&)> r, int mask) { Field x; x.id = id; x.ref = r; x.mask = mask; v.push_back (x); };
        for (int o = 0; o < 2; ++o) {
            const String O = "o" + String (o + 1);
            val (O + "frq", [o] (m12::Patch& p) -> int& { return p.vco[o].freq; });
            val (O + "det", [o] (m12::Patch& p) -> int& { return p.vco[o].detune; });
            val (O + "pw", [o] (m12::Patch& p) -> int& { return p.vco[o].pw; });
            val (O + "vol", [o] (m12::Patch& p) -> int& { return p.vco[o].vol; });
            bit (O + "tri", [o] (m12::Patch& p) -> int& { return p.vco[o].wave; }, m12::WF_TRI);
            bit (O + "saw", [o] (m12::Patch& p) -> int& { return p.vco[o].wave; }, m12::WF_SAW);
            bit (O + "pul", [o] (m12::Patch& p) -> int& { return p.vco[o].wave; }, m12::WF_PULSE);
            if (o == 1) { bit ("o2noi", [] (m12::Patch& p) -> int& { return p.vco[1].wave; }, m12::WF_NOISE);
                          bit ("o2syn", [] (m12::Patch& p) -> int& { return p.vco[1].wave; }, m12::WF_SYNC); }
            bit (O + "kb", [o] (m12::Patch& p) -> int& { return p.vco[o].mod; }, m12::MF_KEYB);
            bit (O + "lag", [o] (m12::Patch& p) -> int& { return p.vco[o].mod; }, m12::MF_LAG);
            bit (O + "lev", [o] (m12::Patch& p) -> int& { return p.vco[o].mod; }, m12::MF_LEV1);
            bit (O + "vib", [o] (m12::Patch& p) -> int& { return p.vco[o].mod; }, m12::MF_VIB);
        }
        val ("ffrq", [] (m12::Patch& p) -> int& { return p.vcfFreq; }); val ("fres", [] (m12::Patch& p) -> int& { return p.vcfRes; });
        val ("fmode", [] (m12::Patch& p) -> int& { return p.vcfMode; });
        val ("vca1", [] (m12::Patch& p) -> int& { return p.vca1; }); val ("vca2", [] (m12::Patch& p) -> int& { return p.vca2; });
        bit ("fkb", [] (m12::Patch& p) -> int& { return p.vcfMod; }, m12::MF_KEYB); bit ("flag", [] (m12::Patch& p) -> int& { return p.vcfMod; }, m12::MF_LAG);
        bit ("flev", [] (m12::Patch& p) -> int& { return p.vcfMod; }, m12::MF_LEV1); bit ("fvib", [] (m12::Patch& p) -> int& { return p.vcfMod; }, m12::MF_VIB);
        val ("fmamt", [] (m12::Patch& p) -> int& { return p.fmAmp; }); val ("fmdst", [] (m12::Patch& p) -> int& { return p.fmDest; });
        val ("lagin", [] (m12::Patch& p) -> int& { return p.lagIn; }); val ("lagrt", [] (m12::Patch& p) -> int& { return p.lagRate; });
        bit ("lagleg", [] (m12::Patch& p) -> int& { return p.lagMode; }, m12::LM_LEGATO); bit ("lagexp", [] (m12::Patch& p) -> int& { return p.lagMode; }, m12::LM_EXPO);
        bit ("lageq", [] (m12::Patch& p) -> int& { return p.lagMode; }, m12::LM_EQUAL);
        for (int l = 0; l < 5; ++l) {
            const String L = "l" + String (l + 1);
            val (L + "spd", [l] (m12::Patch& p) -> int& { return p.lfo[l].speed; }); val (L + "amp", [l] (m12::Patch& p) -> int& { return p.lfo[l].amp; });
            val (L + "rtp", [l] (m12::Patch& p) -> int& { return p.lfo[l].retrig; }); val (L + "wav", [l] (m12::Patch& p) -> int& { return p.lfo[l].wave; });
            val (L + "rtm", [l] (m12::Patch& p) -> int& { return p.lfo[l].retrigMode; }); val (L + "lag", [l] (m12::Patch& p) -> int& { return p.lfo[l].lag; });
            val (L + "smp", [l] (m12::Patch& p) -> int& { return p.lfo[l].sample; });
        }
        for (int e = 0; e < 5; ++e) {
            const String E = "e" + String (e + 1);
            val (E + "del", [e] (m12::Patch& p) -> int& { return p.env[e].delay; }); val (E + "att", [e] (m12::Patch& p) -> int& { return p.env[e].attack; });
            val (E + "dec", [e] (m12::Patch& p) -> int& { return p.env[e].decay; }); val (E + "sus", [e] (m12::Patch& p) -> int& { return p.env[e].sustain; });
            val (E + "rel", [e] (m12::Patch& p) -> int& { return p.env[e].release; }); val (E + "amp", [e] (m12::Patch& p) -> int& { return p.env[e].amp; });
            const int masks[7] = { m12::EF_RESET, m12::EF_MULTI, m12::EF_GATED, m12::EF_EXTRIG, m12::EF_LFOTRIG, m12::EF_DADR, m12::EF_FREERUN };
            const char* names[7] = { "rst", "mul", "gat", "ext", "lft", "dadr", "free" };
            for (int i = 0; i < 7; ++i) bit (E + names[i], [e] (m12::Patch& p) -> int& { return p.env[e].flags; }, masks[i]);
            val (E + "lfs", [e] (m12::Patch& p) -> int& { return p.env[e].lfotrig; });
        }
        for (int t = 0; t < 3; ++t) {
            const String T = "t" + String (t + 1);
            val (T + "in", [t] (m12::Patch& p) -> int& { return p.trk[t].input; });
            for (int k = 0; k < 5; ++k) val (T + "p" + String (k + 1), [t, k] (m12::Patch& p) -> int& { return p.trk[t].pts[k]; });
        }
        for (int r = 0; r < 4; ++r) {
            const String R = "r" + String (r + 1);
            val (R + "rt", [r] (m12::Patch& p) -> int& { return p.ramp[r].rate; });
            const int masks[4] = { m12::RF_MULTI, m12::RF_GATED, m12::RF_EXTRIG, m12::RF_LFOTRIG }; const char* names[4] = { "mul", "gat", "ext", "lft" };
            for (int i = 0; i < 4; ++i) bit (R + names[i], [r] (m12::Patch& p) -> int& { return p.ramp[r].flags; }, masks[i]);
            val (R + "lfs", [r] (m12::Patch& p) -> int& { return p.ramp[r].lfotrig; });
        }
        return v;
    }();
    return f;
}

inline AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    auto itg = [&] (const String& id, const String& name, int lo, int hi, int def) { l.add (std::make_unique<AudioParameterInt> (ParameterID { id, 1 }, name, lo, hi, def)); };
    auto bln = [&] (const String& id, const String& name, bool def) { l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto chc = [&] (const String& id, const String& name, StringArray items, int def) { l.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def)); };
    auto flt = [&] (const String& id, const String& name, NormalisableRange<float> r, float def, std::function<String (float)> txt) {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def, AudioParameterFloatAttributes().withStringFromValueFunction ([txt] (float v, int) { return txt (v); })));
    };
    auto skew = [] (float lo, float hi, float c) { NormalisableRange<float> r (lo, hi, 0.f); r.setSkewForCentre (c); return r; };
    auto pct = [] (float v) { return String ((int) std::round (v)) + " %"; };
    auto ms = [] (float v) { return v < 10 ? String (v, 2) + " ms" : String ((int) std::round (v)) + " ms"; };
    StringArray srcs; for (int s = 0; s < 27; ++s) srcs.add (m12::srcName (s));
    StringArray srcsNone = srcs; srcsNone.add ("----");
    StringArray dsts; for (int d = 0; d < 47; ++d) dsts.add (m12::dstName (d)); dsts.add ("----");
    StringArray lfoSrc { "LFO 1", "LFO 2", "LFO 3", "LFO 4", "LFO 5", "VIB" };

    // ---- the single patch
    const m12::Patch d;
    for (int o = 0; o < 2; ++o) {
        const String O = "o" + String (o + 1), N = "VCO " + String (o + 1) + " ";
        itg (O + "frq", N + "Freq", 0, 63, d.vco[o].freq); itg (O + "det", N + "Detune", -31, 31, 0);
        itg (O + "pw", N + "Pulse Width", 0, 63, 31); itg (O + "vol", N + "Volume", 0, 63, 63);
        bln (O + "tri", N + "Triangle", false); bln (O + "saw", N + "Saw", true); bln (O + "pul", N + "Pulse", false);
        if (o == 1) { bln ("o2noi", "VCO 2 Noise", false); bln ("o2syn", "VCO 2 Sync", false); }
        bln (O + "kb", N + "Keyboard", true); bln (O + "lag", N + "Lag", false); bln (O + "lev", N + "Lever 1", true); bln (O + "vib", N + "Vibrato", true);
    }
    itg ("ffrq", "VCF Freq", 0, 127, 60); itg ("fres", "VCF Resonance", 0, 63, 0);
    StringArray modes; for (int m = 0; m < 15; ++m) modes.add (m12::modeName (m));
    chc ("fmode", "VCF Mode", modes, 3);
    itg ("vca1", "VCA 1 Volume", 0, 63, 63); itg ("vca2", "VCA 2 Volume", 0, 63, 0);
    bln ("fkb", "VCF Keyboard", true); bln ("flag", "VCF Lag", false); bln ("flev", "VCF Lever 1", true); bln ("fvib", "VCF Vibrato", true);
    itg ("fmamt", "FM Amount", 0, 63, 0); chc ("fmdst", "FM Destination", { "VCO 1", "VCF" }, 0);
    chc ("lagin", "Lag Input", srcs, 0); itg ("lagrt", "Lag Rate", 0, 63, 0);
    bln ("lagleg", "Lag Legato", false); bln ("lagexp", "Lag Exponential", false); bln ("lageq", "Lag Equal Time", false);
    StringArray waves; for (int w = 0; w < 7; ++w) waves.add (m12::lfoWaveName (w));
    for (int i = 0; i < 5; ++i) {
        const String L = "l" + String (i + 1), N = "LFO " + String (i + 1) + " ";
        itg (L + "spd", N + "Speed", 0, 63, 32); itg (L + "amp", N + "Amp", 0, 63, 0); itg (L + "rtp", N + "Retrigger Point", 0, 63, 0);
        chc (L + "wav", N + "Wave", waves, 0); chc (L + "rtm", N + "Retrigger", { "OFF", "SINGLE", "MULTI", "EXTRIG" }, 0);
        chc (L + "lag", N + "Lag", { "OFF", "ON" }, 0); chc (L + "smp", N + "Sample Input", srcs, 0);
    }
    for (int i = 0; i < 5; ++i) {
        const String E = "e" + String (i + 1), N = "Env " + String (i + 1) + " ";
        itg (E + "del", N + "Delay", 0, 63, 0); itg (E + "att", N + "Attack", 0, 63, 0); itg (E + "dec", N + "Decay", 0, 63, 20);
        itg (E + "sus", N + "Sustain", 0, 63, 40); itg (E + "rel", N + "Release", 0, 63, 20); itg (E + "amp", N + "Amp", 0, 63, 63);
        bln (E + "rst", N + "Reset", false); bln (E + "mul", N + "Multi Trigger", true); bln (E + "gat", N + "Gated", false);
        bln (E + "ext", N + "External Trigger", false); bln (E + "lft", N + "LFO Trigger", false); bln (E + "dadr", N + "DADR", false);
        bln (E + "free", N + "Free Run", false); chc (E + "lfs", N + "LFO Trigger Source", lfoSrc, 0);
    }
    for (int i = 0; i < 3; ++i) {
        const String T = "t" + String (i + 1), N = "Track " + String (i + 1) + " ";
        chc (T + "in", N + "Input", srcs, 0);
        const int dp[5] = { 0, 15, 31, 47, 63 };
        for (int k = 0; k < 5; ++k) itg (T + "p" + String (k + 1), N + "Point " + String (k + 1), 0, 63, dp[k]);
    }
    for (int i = 0; i < 4; ++i) {
        const String R = "r" + String (i + 1), N = "Ramp " + String (i + 1) + " ";
        itg (R + "rt", N + "Rate", 0, 63, 0);
        bln (R + "mul", N + "Multi Trigger", true); bln (R + "gat", N + "Gated", false); bln (R + "ext", N + "External Trigger", false);
        bln (R + "lft", N + "LFO Trigger", false); chc (R + "lfs", N + "LFO Trigger Source", lfoSrc, 0);
    }
    for (int s = 0; s < m12::kSlots; ++s) {
        const String M = "m" + String (s + 1), N = "Matrix " + String (s + 1) + " ";
        // the basic patch: ENV 2 opens VCA 2, ENV 1 sweeps the VCF
        const int ds = s == 0 ? 13 : s == 1 ? 12 : 27, da = s == 0 ? 63 : s == 1 ? 30 : 0, dd = s == 0 ? 9 : s == 1 ? 6 : 47;
        chc (M + "src", N + "Source", srcsNone, ds); itg (M + "amt", N + "Amount", -63, 63, da);
        bln (M + "q", N + "Quantize", false); chc (M + "dst", N + "Destination", dsts, dd);
    }
    // ---- master
    itg ("vibspd", "Vibrato Speed", 0, 63, 50);
    chc ("vibwav", "Vibrato Wave", { "TRIANGLE", "UP SAW", "DOWN SAW", "SQUARE", "RANDOM", "NOISE" }, 0);
    itg ("vibamp", "Vibrato Amp", 0, 63, 0); itg ("viblev", "Vibrato by Lever 2", -63, 63, 40);
    itg ("bendrng", "Lever 1 Bend Range", 1, 12, 2); itg ("transp", "Master Transpose", -36, 24, 0);
    itg ("cclev2", "Lever 2 CC", 0, 127, 1); itg ("ccped1", "Pedal 1 CC", 0, 127, 4); itg ("ccped2", "Pedal 2 CC", 0, 127, 2);
    chc ("ctlrate", "Control Timing", { "HARDWARE 10 MS", "FAST 1 MS" }, 0);
    chc ("quality", "Oversampling", { "4X", "2X" }, 0);
    flt ("outdrv", "Output", NormalisableRange<float> (0.f, 10.f), 5.f, [] (float v) { return String (v, 1); });
    chc ("outchar", "Output Character", outChars(), 0);
    flt ("master", "Master Volume", NormalisableRange<float> (-24.f, 6.f), 0.f, [] (float v) { return String (v, 1) + " dB"; });
    flt ("spread", "Spread", NormalisableRange<float> (0.f, 100.f), 0.f, pct);
    flt ("vcard", "Voice Cards", NormalisableRange<float> (0.f, 100.f), 50.f, pct);
    // ---- effects (as on the OBM-8)
    bln ("fxmodon", "Chorus On", false); chc ("fxmodtype", "Chorus Type", { "CHORUS", "FLANGER" }, 0);
    flt ("chrate", "Chorus Rate", skew (0.05f, 8.f, 0.8f), 0.6f, hz); flt ("chdepth", "Chorus Depth", NormalisableRange<float> (0.f, 100.f), 50.f, pct);
    flt ("chdelay", "Chorus Delay", NormalisableRange<float> (1.f, 25.f), 7.f, ms); flt ("chmix", "Chorus Mix", NormalisableRange<float> (0.f, 100.f), 50.f, pct);
    flt ("flrate", "Flanger Rate", skew (0.02f, 5.f, 0.5f), 0.25f, hz); flt ("fldepth", "Flanger Depth", NormalisableRange<float> (0.f, 100.f), 70.f, pct);
    flt ("flmanual", "Flanger Manual", skew (0.1f, 10.f, 2.f), 2.f, ms); flt ("flfb", "Flanger Feedback", NormalisableRange<float> (-95.f, 95.f), 50.f, pct);
    flt ("flmix", "Flanger Mix", NormalisableRange<float> (0.f, 100.f), 50.f, pct);
    bln ("dlon", "Delay On", false); bln ("dlsync", "Delay Sync", true); bln ("dlping", "Delay Ping-Pong", false);
    flt ("dltime", "Delay Time", skew (1.f, 2000.f, 300.f), 375.f, ms); chc ("dldiv", "Delay Note", delayDivs(), 7);
    flt ("dlfb", "Delay Feedback", NormalisableRange<float> (0.f, 95.f), 35.f, pct); flt ("dltone", "Delay Tone", skew (500.f, 20000.f, 4000.f), 6000.f, hz);
    flt ("dlmix", "Delay Mix", NormalisableRange<float> (0.f, 100.f), 25.f, pct);
    bln ("rvon", "Reverb On", false);
    flt ("rvdecay", "Reverb Decay", skew (0.3f, 15.f, 3.f), 3.5f, [] (float v) { return String (v, 1) + " s"; });
    flt ("rvsize", "Reverb Size", NormalisableRange<float> (50.f, 150.f), 100.f, pct); flt ("rvpre", "Reverb Pre-Delay", NormalisableRange<float> (0.f, 200.f), 20.f, ms);
    flt ("rvdamp", "Reverb Damping", skew (1000.f, 20000.f, 6000.f), 7000.f, hz); flt ("rvmix", "Reverb Mix", NormalisableRange<float> (0.f, 100.f), 25.f, pct);
    // ---- arpeggiator
    bln ("arpon", "Arp On", false); bln ("arphold", "Arp Hold", false);
    StringArray am; for (int m = 0; m < m12dsp::kArpModes; ++m) am.add (m12dsp::arpModeName (m));
    chc ("arpmode", "Arp Mode", am, 0); chc ("arpoct", "Arp Octaves", { "1 OCT", "2 OCT", "3 OCT", "4 OCT" }, 0);
    StringArray ar; for (int r = 0; r < 7; ++r) ar.add (m12dsp::arpRateName (r));
    chc ("arprate", "Arp Rate", ar, 4);
    flt ("arpgate", "Arp Gate", NormalisableRange<float> (5.f, 100.f), 60.f, pct); flt ("arpswing", "Arp Swing", NormalisableRange<float> (0.f, 75.f), 0.f, pct);
    // ---- zones (MIDI only) and voices
    StringArray ch { "OMNI" }; for (int c = 1; c <= 16; ++c) ch.add ("CH " + String (c));
    StringArray as { "ROTATE", "REASSIGN", "RESET", "UNI LO", "UNI HI", "UNI LAST" };
    for (int z = 0; z < m12::kZones; ++z) {
        const String Z = "Zone " + String (z + 1) + " ";
        bln (zid (z, "on"), Z + "On", z == 0); chc (zid (z, "ch"), Z + "MIDI Channel", ch, 0);
        itg (zid (z, "lo"), Z + "Low Key", 0, 127, 0); itg (zid (z, "hi"), Z + "High Key", 0, 127, 127);
        chc (zid (z, "assign"), Z + "Voice Assign", as, 0); itg (zid (z, "trans"), Z + "Transpose", -36, 36, 0);
    }
    StringArray zs; for (int z = 1; z <= m12::kZones; ++z) zs.add ("ZONE " + String (z));
    for (int v = 0; v < m12::kVoices; ++v) {
        const String V = "Voice " + String (v + 1) + " ";
        chc (vid (v, "zone"), V + "Zone", zs, 0);
        flt (vid (v, "pan"), V + "Pan", NormalisableRange<float> (-100.f, 100.f), 0.f,
             [] (float x) { return std::abs (x) < 0.5f ? String ("C") : (x < 0 ? "L" : "R") + String ((int) std::round (std::abs (x))); });
        itg (vid (v, "trans"), V + "Transpose", -24, 24, 0); itg (vid (v, "det"), V + "Detune", -50, 50, 0);
        flt (vid (v, "vol"), V + "Volume", NormalisableRange<float> (-30.f, 6.f), 0.f, [] (float x) { return (x > 0 ? "+" : "") + String (x, 1) + " dB"; });
    }
    return l;
}
