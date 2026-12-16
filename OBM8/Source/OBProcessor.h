// OBM-32 processor: parameters, MIDI zones (Matrix-12 style: channel, key range, transpose, voice assignment),
// the arpeggiator, the 32 voices at 2x, the analog bus, the effects and the output stage.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "OBEngine.h"
#include "OBReverb.h"
#include <map>

using namespace juce;

// every global parameter, once: the id string and the index into the cached pointers
#define OB_PARAMS \
    X(osc1rng) X(osc2rng) X(osc3rng) X(osc1tune) X(osc2tune) X(osc3tune) X(osc1saw) X(osc2saw) X(osc3saw) X(osc1tri) X(osc2tri) X(osc3tri) \
    X(osc1pul) X(osc2pul) X(osc3pul) X(osc1pw) X(osc2pw) X(osc3pw) X(osc1lvl) X(osc2lvl) X(osc3lvl) X(sync) X(o3kb) X(o3lo) X(noise) X(pink) \
    X(mode) X(cut) X(emph) X(contour) X(ktrk) X(fa) X(fd) X(fs) X(fr) X(aa) X(ad) X(as) X(ar) X(glide) X(glon) X(modmix) X(modamt) \
    X(oscmod) X(filtmod) X(vel) X(vol) X(bend) X(drift) X(modwave) X(modspeed) X(lfo2wave) X(lfo2speed) X(cca) X(ccb) \
    X(fxmodon) X(fxmodtype) X(chrate) X(chdepth) X(chdelay) X(chmix) X(flrate) X(fldepth) X(flmanual) X(flfb) X(flmix) \
    X(dlon) X(dlsync) X(dlping) X(dltime) X(dldiv) X(dlfb) X(dltone) X(dlmix) X(rvon) X(rvdecay) X(rvpre) X(rvmix) \
    X(rveqon) X(rveq1t) X(rveq1f) X(rveq1g) X(rveq1q) X(rveq2f) X(rveq2g) X(rveq2q) X(rveq3f) X(rveq3g) X(rveq3q) X(rveq4t) X(rveq4f) X(rveq4g) X(rveq4q) \
    X(spread) X(caps) X(master) X(arpon) X(arphold) X(arpmode) X(arpoct) X(arprate) X(arpgate) X(arpswing) \
    X(osq) X(hwfilt) X(hwfcap) X(hwpairs) X(hwcem) X(hwota) X(hwvco) X(volstage) X(mststage) X(bbdnoise) X(bbdbw)
enum PIdx {
#define X(n) P_##n,
    OB_PARAMS
#undef X
    P_COUNT
};
inline const char* pid (int i)
{
    static const char* n[] = {
#define X(n) #n,
        OB_PARAMS
#undef X
    };
    return n[i];
}
inline String zid (int z, const char* k) { return "z" + String (z + 1) + k; }
inline String vid (int v, const char* k) { return "v" + String (v + 1) + k; }
inline String mid (int s, const char* k) { return "m" + String (s + 1) + k; }
inline String noteName (int n) { static const char* nn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; n = jlimit (0, 127, n); return String (nn[n % 12]) + String (n / 12 - 1); }
inline String secs (float v) { return v < 1.0f ? String (v * 1000.0f, 0) + " ms" : String (v, 2) + " s"; }
inline String hz (float v) { return v >= 1000 ? String (v / 1000.f, 2) + " kHz" : (v < 10 ? String (v, 2) : String ((int) std::round (v))) + " Hz"; }

inline const StringArray& delayDivs() { static StringArray a { "1/32", "1/16 T", "1/16", "1/8 T", "1/16 D", "1/8", "1/4 T", "1/8 D", "1/4", "1/2 T", "1/4 D", "1/2", "1/1" }; return a; }
inline double delayDivBeats (int i) { static const double b[] = { 0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75, 1.0, 4.0 / 3.0, 1.5, 2.0, 4.0 }; return b[jlimit (0, 12, i)]; }

inline AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    auto flt = [&] (const String& id, const String& name, NormalisableRange<float> r, float def, std::function<String (float)> txt) {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
                   AudioParameterFloatAttributes().withStringFromValueFunction ([txt] (float v, int) { return txt (v); })));
    };
    auto bln = [&] (const String& id, const String& name, bool def) { l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto chc = [&] (const String& id, const String& name, StringArray items, int def) { l.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def)); };
    auto itg = [&] (const String& id, const String& name, int lo, int hi, int def, std::function<String (int)> txt) {
        l.add (std::make_unique<AudioParameterInt> (ParameterID { id, 1 }, name, lo, hi, def, AudioParameterIntAttributes().withStringFromValueFunction ([txt] (int v, int) { return txt (v); })));
    };
    auto skew = [] (float lo, float hi, float centre) { NormalisableRange<float> r (lo, hi, 0.f); r.setSkewForCentre (centre); return r; };
    auto ten = [] (float v) { return String (v, 1); };
    auto pct = [] (float v) { return String ((int) std::round (v)) + " %"; };
    auto semis = [] (float v) { return (v > 0.005f ? "+" : "") + String (v, 2) + " st"; };
    auto ms = [] (float v) { return v < 10 ? String (v, 2) + " ms" : String ((int) std::round (v)) + " ms"; };
    auto st = [] (int v) { return (v > 0 ? "+" : "") + String (v) + " st"; };

    for (int o = 0; o < 3; ++o) {
        const String O = "osc" + String (o + 1), N = "Osc " + String (o + 1) + " ";
        chc (O + "rng", N + "Range", { "32'", "16'", "8'", "4'", "2'" }, o == 2 ? 1 : 2);
        if (o == 0) flt (O + "tune", N + "Tune", NormalisableRange<float> (-1.f, 1.f), 0.f, semis);
        else        flt (O + "tune", N + "Frequency", NormalisableRange<float> (-7.f, 7.f), o == 1 ? 0.08f : 0.f, semis);
        bln (O + "saw", N + "Saw", o < 2);
        bln (O + "tri", N + "Triangle", o == 2);
        bln (O + "pul", N + "Pulse", false);
        flt (O + "pw", N + "Pulse Width", NormalisableRange<float> (5.f, 95.f), 50.f, pct);
        flt (O + "lvl", N + "Level", NormalisableRange<float> (0.f, 10.f), o < 2 ? 7.f : 0.f, ten);
    }
    bln ("sync", "Osc 2 Sync", false); bln ("o3kb", "Osc 3 Keyboard Control", true); bln ("o3lo", "Osc 3 Lo", false);
    flt ("noise", "Noise", NormalisableRange<float> (0.f, 10.f), 0.f, ten); bln ("pink", "Pink Noise", false);
    StringArray modes; for (int m = 0; m < obm::kModes; ++m) modes.add (obm::modeName (m));
    chc ("mode", "Filter Mode", modes, 0);
    flt ("cut", "Cutoff", skew (20.f, 20000.f, 800.f), 2400.f, hz);
    flt ("emph", "Emphasis", NormalisableRange<float> (0.f, 10.f), 1.f, ten);
    flt ("contour", "Contour Amount", NormalisableRange<float> (0.f, 10.f), 3.f, ten);
    flt ("ktrk", "Keyboard Tracking", NormalisableRange<float> (0.f, 100.f), 50.f, pct);
    const char* fe[4] = { "fa", "fd", "fs", "fr" }; const char* ae[4] = { "aa", "ad", "as", "ar" };
    const char* en[4] = { "Attack", "Decay", "Sustain", "Release" };
    const float fdef[4] = { 0.4f, 1.5f, 6.f, 0.9f }, adef[4] = { 0.01f, 1.0f, 9.f, 0.6f };
    for (int i = 0; i < 4; ++i) {
        if (i == 2) { flt (fe[i], "Filter Sustain", NormalisableRange<float> (0.f, 10.f), fdef[i], ten);
                      flt (ae[i], "Loudness Sustain", NormalisableRange<float> (0.f, 10.f), adef[i], ten); }
        else { flt (fe[i], String ("Filter ") + en[i], skew (0.001f, 10.f, 0.4f), fdef[i], secs);
               flt (ae[i], String ("Loudness ") + en[i], skew (0.001f, 10.f, 0.4f), adef[i], secs); }
    }
    flt ("glide", "Glide", skew (0.f, 10.f, 0.5f), 0.f, secs); bln ("glon", "Glide On", false);
    flt ("modmix", "Modulation Mix", NormalisableRange<float> (0.f, 10.f), 0.f, ten);
    flt ("modamt", "Modulation Amount", NormalisableRange<float> (0.f, 10.f), 0.f, ten);
    bln ("oscmod", "Oscillator Modulation", false); bln ("filtmod", "Filter Modulation", false);
    flt ("vel", "Velocity", NormalisableRange<float> (0.f, 100.f), 30.f, pct);
    flt ("vol", "Volume", NormalisableRange<float> (0.f, 10.f), 8.f, ten);
    flt ("bend", "Bend Range", NormalisableRange<float> (1.f, 12.f, 1.f), 2.f, [] (float v) { return String ((int) v) + " st"; });
    flt ("drift", "Analog Drift", NormalisableRange<float> (0.f, 100.f), 35.f, pct);
    StringArray mw { "OSC 3" }; for (int w = 0; w < obm::kLfoWaves; ++w) mw.add (obm::lfoName (w));
    chc ("modwave", "Modulation Wave", mw, 0);
    flt ("modspeed", "Modulation Speed", skew (0.05f, 40.f, 4.f), 5.f, hz);
    StringArray lw; for (int w = 0; w < obm::kLfoWaves; ++w) lw.add (obm::lfoName (w));
    chc ("lfo2wave", "LFO 2 Wave", lw, 0);
    flt ("lfo2speed", "LFO 2 Speed", skew (0.05f, 40.f, 4.f), 1.f, hz);
    itg ("cca", "Matrix CC A", 0, 127, 16, [] (int v) { return "CC " + String (v); });
    itg ("ccb", "Matrix CC B", 0, 127, 17, [] (int v) { return "CC " + String (v); });
    // effects
    bln ("fxmodon", "Chorus On", false); chc ("fxmodtype", "Chorus Type", { "CHORUS", "FLANGER" }, 0);
    flt ("chrate", "Chorus Rate", skew (0.05f, 8.f, 0.8f), 0.6f, hz);
    flt ("chdepth", "Chorus Depth", NormalisableRange<float> (0.f, 100.f), 50.f, pct);
    flt ("chdelay", "Chorus Delay", NormalisableRange<float> (1.f, 25.f), 7.f, ms);
    flt ("chmix", "Chorus Mix", NormalisableRange<float> (0.f, 100.f), 50.f, pct);
    flt ("flrate", "Flanger Rate", skew (0.02f, 5.f, 0.5f), 0.25f, hz);
    flt ("fldepth", "Flanger Depth", NormalisableRange<float> (0.f, 100.f), 70.f, pct);
    flt ("flmanual", "Flanger Manual", skew (0.1f, 10.f, 2.f), 2.f, ms);
    flt ("flfb", "Flanger Feedback", NormalisableRange<float> (-95.f, 95.f), 50.f, pct);
    flt ("flmix", "Flanger Mix", NormalisableRange<float> (0.f, 100.f), 50.f, pct);
    bln ("dlon", "Delay On", false); bln ("dlsync", "Delay Sync", true); bln ("dlping", "Delay Ping-Pong", false);
    flt ("dltime", "Delay Time", skew (1.f, 2000.f, 300.f), 375.f, ms);
    chc ("dldiv", "Delay Note", delayDivs(), 7);
    flt ("dlfb", "Delay Feedback", NormalisableRange<float> (0.f, 95.f), 35.f, pct);
    flt ("dltone", "Delay Tone", skew (500.f, 20000.f, 4000.f), 6000.f, hz);
    flt ("dlmix", "Delay Mix", NormalisableRange<float> (0.f, 100.f), 25.f, pct);
    bln ("rvon", "Reverb On", false);
    flt ("rvdecay", "Reverb Length", skew (0.3f, 15.f, 3.f), 3.5f, [] (float v) { return String (v, 1) + " s"; });
    flt ("rvpre", "Reverb Pre-Delay", NormalisableRange<float> (0.f, 200.f), 20.f, ms);
    flt ("rvmix", "Reverb Mix", NormalisableRange<float> (0.f, 100.f), 25.f, pct);
    // the reverb's EQ: LOW and HIGH as shelf or bell, LOW MID and HIGH MID bells
    bln ("rveqon", "Reverb EQ On", true);
    {
        const char* bn[4] = { "Low", "Low Mid", "High Mid", "High" };
        const float fd[4] = { 100.f, 400.f, 2500.f, 8000.f }, qd[4] = { 0.71f, 1.0f, 1.0f, 0.71f };
        auto db = [] (float v) { return (v > 0.04f ? "+" : "") + String (v, 1) + " dB"; };
        auto qf = [] (float v) { return String (v, 2); };
        for (int b = 0; b < 4; ++b) {
            const String id = "rveq" + String (b + 1), nm = String ("Reverb EQ ") + bn[b] + " ";
            if (b == 0 || b == 3) chc (id + "t", nm + "Type", { "SHELF", "BELL" }, 0);
            flt (id + "f", nm + "Frequency", skew (20.f, 20000.f, 1000.f), fd[b], hz);
            flt (id + "g", nm + "Gain", NormalisableRange<float> (-18.f, 18.f, 0.1f), 0.f, db);
            flt (id + "q", nm + "Q", skew (0.3f, 8.f, 1.0f), qd[b], qf);
        }
    }
    flt ("spread", "Spread", NormalisableRange<float> (0.f, 100.f), 0.f, pct);
    StringArray caps; for (int c = 0; c < obm::kNumCaps; ++c) caps.add (obm::capName (c));
    chc ("caps", "Capacitors", caps, 0);
    flt ("master", "Master Volume", NormalisableRange<float> (-24.f, 6.f), 0.f, [] (float v) { return String (v, 1) + " dB"; });
    // hardware (SETTINGS > HARDWARE): kept when presets load, like the capacitors and master
    chc ("osq", "Oversampling", { "2X", "4X", "8X" }, 0);
    StringArray hf, hc, hp, hv, stg;
    for (int t = 0; t < obm::kFilterTypes; ++t) hf.add (obm::filterTypeName (t));
    for (int t = 0; t < obm::kFilterCaps; ++t) hc.add (obm::filterCapsName (t));
    for (int t = 0; t < obm::kLadderPairs; ++t) hp.add (obm::ladderPairsName (t));
    for (int t = 0; t < obm::kVcoTypes; ++t) hv.add (obm::vcoTypeName (t));
    for (int t = 0; t < obm::kStageTypes; ++t) stg.add (obm::stageName (t));
    chc ("hwfilt", "Filter Circuit", hf, 0); chc ("hwfcap", "Filter Capacitors", hc, 0);
    chc ("hwpairs", "Ladder Transistors", hp, 0); chc ("hwvco", "Oscillator Circuit", hv, 0);
    StringArray hcm, hot;
    for (int t = 0; t < obm::kCemMatch; ++t) hcm.add (obm::cemMatchName (t));
    for (int t = 0; t < obm::kOtaMatch; ++t) hot.add (obm::otaMatchName (t));
    chc ("hwcem", "Curtis Chip Matching", hcm, obm::CmStock); chc ("hwota", "SEM OTA Matching", hot, obm::OmMatched);
    chc ("volstage", "Volume Stage", stg, obm::StOpAmp); chc ("mststage", "Master Stage", stg, obm::StClean);
    chc ("bbdnoise", "BBD Hiss", { "OFF", "ON" }, 0); chc ("bbdbw", "BBD Filters", { "VINTAGE 8 kHz", "WIDE 12 kHz" }, 0);
    // arpeggiator
    bln ("arpon", "Arp On", false); bln ("arphold", "Arp Hold", false);
    StringArray am; for (int m = 0; m < obm::kArpModes; ++m) am.add (obm::arpModeName (m));
    chc ("arpmode", "Arp Mode", am, 0);
    chc ("arpoct", "Arp Octaves", { "1 OCT", "2 OCT", "3 OCT", "4 OCT" }, 0);
    StringArray ar; for (int r = 0; r < 7; ++r) ar.add (obm::arpRateName (r));
    chc ("arprate", "Arp Rate", ar, 4);
    flt ("arpgate", "Arp Gate", NormalisableRange<float> (5.f, 100.f), 60.f, pct);
    flt ("arpswing", "Arp Swing", NormalisableRange<float> (0.f, 75.f), 0.f, pct);
    // modulation matrix
    StringArray srcs, dsts; for (int s = 0; s < obm::kNumSrc; ++s) srcs.add (obm::srcName (s)); for (int d = 0; d < obm::kNumDst; ++d) dsts.add (obm::dstName (d));
    for (int s = 0; s < obm::kSlots; ++s) {
        const String S = "Matrix " + String (s + 1) + " ";
        chc (mid (s, "src"), S + "Source", srcs, 0);
        chc (mid (s, "via"), S + "Via", srcs, 0);
        flt (mid (s, "amt"), S + "Amount", NormalisableRange<float> (-100.f, 100.f), 0.f, [] (float v) { return (v > 0.5f ? "+" : "") + String ((int) std::round (v)); });
        chc (mid (s, "dst"), S + "Destination", dsts, 0);
    }
    // zones: MIDI only (which channel and keys go to which voices, transposed)
    StringArray ch { "OMNI" }; for (int c = 1; c <= 16; ++c) ch.add ("CH " + String (c));
    StringArray as; for (int a = 0; a < obm::kNumAssign; ++a) as.add (obm::assignName (a));
    for (int z = 0; z < obm::kZones; ++z) {
        const String Z = "Zone " + String (z + 1) + " ";
        bln (zid (z, "on"), Z + "On", z == 0);
        chc (zid (z, "ch"), Z + "MIDI Channel", ch, 0);
        itg (zid (z, "lo"), Z + "Low Key", 0, 127, 0, noteName);
        itg (zid (z, "hi"), Z + "High Key", 0, 127, 127, noteName);
        chc (zid (z, "assign"), Z + "Voice Assign", as, 0);
        itg (zid (z, "trans"), Z + "Transpose", -36, 36, 0, st);
    }
    StringArray zs; for (int z = 1; z <= obm::kZones; ++z) zs.add ("ZONE " + String (z));
    for (int v = 0; v < obm::kVoices; ++v) {
        const String V = "Voice " + String (v + 1) + " ";
        chc (vid (v, "zone"), V + "Zone", zs, 0);
        flt (vid (v, "pan"), V + "Pan", NormalisableRange<float> (-100.f, 100.f), 0.f,
             [] (float x) { return std::abs (x) < 0.5f ? String ("C") : (x < 0 ? "L" : "R") + String ((int) std::round (std::abs (x))); });
        itg (vid (v, "trans"), V + "Transpose", -24, 24, 0, st);
        itg (vid (v, "det"), V + "Detune", -50, 50, 0, [] (int c) { return (c > 0 ? "+" : "") + String (c) + " ct"; });
    }
    return l;
}

#include "OBPresets.h"

// Documents/BD Plugins/OBM-32: presets, themes and the look. The OBM-8's folder is copied over the first time.
inline File obmDataDir()
{
    const auto base = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("BD Plugins");
    const auto d = base.getChildFile ("OBM-32"), old = base.getChildFile ("OBM-8");
    if (! d.isDirectory() && old.isDirectory()) old.copyDirectoryTo (d);
    d.createDirectory();
    return d;
}

//==============================================================================
class OBProcessor : public AudioProcessor, private AsyncUpdater
{
public:
    OBProcessor() : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
                    apvts (*this, nullptr, "OBM8", makeLayout())
    {
        for (int i = 0; i < P_COUNT; ++i) { g[i] = apvts.getRawParameterValue (pid (i)); jassert (g[i] != nullptr); }
        for (int z = 0; z < obm::kZones; ++z) {
            const char* k[6] = { "on", "ch", "lo", "hi", "assign", "trans" };
            for (int i = 0; i < 6; ++i) zp[z][i] = apvts.getRawParameterValue (zid (z, k[i]));
        }
        for (int v = 0; v < obm::kVoices; ++v) {
            const char* k[4] = { "zone", "pan", "trans", "det" };
            for (int i = 0; i < 4; ++i) vpp[v][i] = apvts.getRawParameterValue (vid (v, k[i]));
            voices[v].init ((uint32_t) (v * 7919 + 17), v);
            voices[v].spreadPos = ((v % 2) ? 1.0 : -1.0) * (0.3 + 0.7 * ((v % 12) / 2) / 5.0);   // the 12 spread places, repeated
        }
        for (int s = 0; s < obm::kSlots; ++s) {
            const char* k[4] = { "src", "via", "amt", "dst" };
            for (int i = 0; i < 4; ++i) mp[s][i] = apvts.getRawParameterValue (mid (s, k[i]));
        }
        irFormats.registerBasicFormats();
        rebuildIr();
        lenWatch.startTimer (150);
    }
    ~OBProcessor() override { lenWatch.stopTimer(); }
    const String getName() const override { return "OBM-32"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == AudioChannelSet::stereo(); }
    bool hasEditor() const override { return true; }
    AudioProcessorEditor* createEditor() override;

    void prepareToPlay (double sr, int block) override
    {
        fsHost = sr;
        for (int i = 0; i < 3; ++i) {
            osArr[i] = std::make_unique<dsp::Oversampling<float>> (2, (size_t) (i + 1), dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
            osArr[i]->initProcessing ((size_t) block);
        }
        for (auto& v : voices) { v.flt.reset(); v.fenv.kill(); v.aenv.kill(); v.note = -1; v.zone = -1; v.capS = 0; }
        osIdx = -1; hwKey = -1; volSt = mstSt = -1;
        applyOversampling (jlimit (0, 2, (int) G (P_osq)));
        setLatencySamples (pendingLatency.load());
        masterSm.reset (sr, 0.05);
        chorus.prepare (sr); delay.prepare (sr); reverb.prepare (sr, block); rebuildIr();
        for (int c = 0; c < 2; ++c) { busCap[c].reset(); outCap[c].reset(); }
        capType = -1;
        tmpL.assign ((size_t) block + 16, 0.0f); tmpR.assign ((size_t) block + 16, 0.0f);
        arpHeld.clear(); arpPhys = 0; arpPlaying.clear(); arpWasOn = false;
    }
    void releaseResources() override {}

    // the oversampling (2x / 4x / 8x): the voices, the bus and its capacitors run at the higher rate
    void applyOversampling (int idx)
    {
        osIdx = idx; osF = 1 << (idx + 1); os = osArr[idx].get(); os->reset();
        hwKey = -1; applyHardware();
        for (auto& v : voices) { v.flt.reset(); v.capS = 0; v.tickLeft = -1; }
        capType = -1; volSt = -1;
        pendingLatency.store ((int) std::round (os->getLatencyInSamples()));
        triggerAsyncUpdate();
    }
    void handleAsyncUpdate() override
    {
        setLatencySamples (pendingLatency.load());
    }

    // ---------------------------------------------------------------- the reverb's impulse responses
    // side 0: LEFT (or the one stereo / mono file), side 1: RIGHT. Kept by path in the session and in user presets.
    String irPath[2]; AudioBuffer<float> irFile[2]; double irRate[2] { 48000, 48000 };
    String irInfo; std::atomic<int> irSerial { 0 }; double builtLen = -1;
    AudioBuffer<float> irRs[2]; double rsRate[2] { 0, 0 }; String rsPath[2]; int rsLen[2] { 0, 0 };
    AudioFormatManager irFormats;
    static constexpr double kIrMax = 15.0;
    bool loadIr (int side, const File& f)
    {
        side = jlimit (0, 1, side);
        std::unique_ptr<AudioFormatReader> rd (irFormats.createReaderFor (f));
        if (rd == nullptr || rd->lengthInSamples < 8) return false;
        const int n = (int) std::min<int64> (rd->lengthInSamples, (int64) (kIrMax * rd->sampleRate) + 1);
        AudioBuffer<float> b ((int) jlimit (1u, 2u, rd->numChannels), n);
        rd->read (&b, 0, n, 0, true, b.getNumChannels() > 1);
        irFile[side] = std::move (b); irRate[side] = rd->sampleRate; irPath[side] = f.getFullPathName();
        // the length of the file onto LENGTH (shorter files keep their own end)
        double len = n / irRate[side];
        if (! irFile[1 - side].hasBeenCleared() && irFile[1 - side].getNumSamples() > 0) len = jmax (len, irFile[1 - side].getNumSamples() / irRate[1 - side]);
        if (auto* rp = apvts.getParameter ("rvdecay")) { rp->beginChangeGesture(); rp->setValueNotifyingHost (rp->convertTo0to1 ((float) jlimit (0.3, kIrMax, len))); rp->endChangeGesture(); }
        rebuildIr();
        return true;
    }
    // one place to load: a file; if its name ends in L or R (" L", "_L", "-L", "(L)", "LEFT"...) and its partner is
    // in the same folder, the two are loaded as a pair (true stereo for two stereo files)
    static bool splitLR (const String& stem, String& key, int& side)
    {
        const String lo = stem.toLowerCase().trimEnd();
        static const char* seps[] = { " ", "_", "-", "." };
        static const char* toks[2][2] = { { "l", "left" }, { "r", "right" } };
        for (int sd = 0; sd < 2; ++sd)
            for (auto* t : toks[sd]) {
                for (auto* sp : seps) if (lo.endsWith (String (sp) + t)) { key = lo.dropLastCharacters ((int) strlen (t) + 1).trimEnd(); side = sd; return key.isNotEmpty(); }
                for (auto* br : { "()", "[]" }) {
                    const String b = String::charToString ((juce_wchar) br[0]) + t + String::charToString ((juce_wchar) br[1]);
                    if (lo.endsWith (b)) { key = lo.dropLastCharacters (b.length()).trimEnd(); side = sd; return key.isNotEmpty(); }
                }
            }
        return false;
    }
    // the folder's IRs in order, a pair counting as one: { left (or the one file), right (or none) }
    static std::vector<std::pair<File, File>> irEntries (const File& dir)
    {
        auto files = dir.findChildFiles (File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac;*.ogg");
        std::sort (files.begin(), files.end(), [] (const File& a, const File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
        std::vector<std::pair<File, File>> out; std::map<String, size_t> pairAt;
        for (auto& f : files) {
            String key; int side = 0;
            if (splitLR (f.getFileNameWithoutExtension(), key, side)) {
                key << "|" << f.getFileExtension().toLowerCase();
                auto it = pairAt.find (key);
                if (it == pairAt.end()) { pairAt[key] = out.size(); out.push_back (side == 0 ? std::make_pair (f, File()) : std::make_pair (File(), f)); }
                else { auto& e = out[it->second]; (side == 0 ? e.first : e.second) = f; }
            } else out.push_back ({ f, File() });
        }
        for (auto& e : out) if (e.first == File()) std::swap (e.first, e.second);   // a lone R file: as one file
        return out;
    }
    bool readIr (int side, const File& f)
    {
        std::unique_ptr<AudioFormatReader> rd (f.existsAsFile() ? irFormats.createReaderFor (f) : nullptr);
        if (rd == nullptr || rd->lengthInSamples < 8) return false;
        const int n = (int) std::min<int64> (rd->lengthInSamples, (int64) (kIrMax * rd->sampleRate) + 1);
        AudioBuffer<float> b ((int) jlimit (1u, 2u, rd->numChannels), n);
        rd->read (&b, 0, n, 0, true, b.getNumChannels() > 1);
        irFile[side] = std::move (b); irRate[side] = rd->sampleRate; irPath[side] = f.getFullPathName();
        return true;
    }
    bool loadIrEntry (const File& l, const File& r)
    {
        AudioBuffer<float> keep[2] { irFile[0], irFile[1] }; const String kp[2] { irPath[0], irPath[1] }; const double kr[2] { irRate[0], irRate[1] };
        irFile[1].setSize (0, 0); irPath[1].clear();
        if (! readIr (0, l) || (r != File() && ! readIr (1, r))) {
            for (int s = 0; s < 2; ++s) { irFile[s] = keep[s]; irPath[s] = kp[s]; irRate[s] = kr[s]; }
            return false;
        }
        double len = irFile[0].getNumSamples() / irRate[0];
        if (hasIr (1)) len = jmax (len, irFile[1].getNumSamples() / irRate[1]);
        if (auto* rp = apvts.getParameter ("rvdecay")) { rp->beginChangeGesture(); rp->setValueNotifyingHost (rp->convertTo0to1 ((float) jlimit (0.3, kIrMax, len))); rp->endChangeGesture(); }
        rebuildIr();
        return true;
    }
    bool loadIrFile (const File& f)
    {
        for (auto& e : irEntries (f.getParentDirectory()))
            if (e.first == f || e.second == f) return loadIrEntry (e.first, e.second);
        return loadIrEntry (f, File());
    }
    // < >: the next or previous IR (or pair) in the folder of the one in use
    bool stepIr (int dir)
    {
        if (irPath[0].isEmpty()) return false;
        const File cur (irPath[0]);
        auto es = irEntries (cur.getParentDirectory());
        if (es.empty()) return false;
        int at = -1;
        for (int i = 0; i < (int) es.size(); ++i) if (es[(size_t) i].first == cur || es[(size_t) i].second == cur) at = i;
        for (int tries = 0; tries < (int) es.size(); ++tries) {
            at = (at + dir + (int) es.size()) % (int) es.size();
            if (loadIrEntry (es[(size_t) at].first, es[(size_t) at].second)) return true;
        }
        return false;
    }
    void clearIr (int side)
    {
        if (side < 0) { for (int s = 0; s < 2; ++s) { irFile[s].setSize (0, 0); irPath[s].clear(); } }
        else { irFile[side].setSize (0, 0); irPath[side].clear(); }
        rebuildIr();
    }
    bool hasIr (int side) const { return irFile[side].getNumSamples() > 0; }
    // loads the paths a session or preset names (a missing file: the built-in room, the path kept)
    void setIrPaths (const String& l, const String& r)
    {
        for (int s = 0; s < 2; ++s) {
            const String p = s == 0 ? l : r;
            irFile[s].setSize (0, 0); irPath[s] = p;
            if (p.isNotEmpty()) {
                const File f (p);
                std::unique_ptr<AudioFormatReader> rd (f.existsAsFile() ? irFormats.createReaderFor (f) : nullptr);
                if (rd != nullptr && rd->lengthInSamples >= 8) {
                    const int n = (int) std::min<int64> (rd->lengthInSamples, (int64) (kIrMax * rd->sampleRate) + 1);
                    AudioBuffer<float> b ((int) jlimit (1u, 2u, rd->numChannels), n);
                    rd->read (&b, 0, n, 0, true, b.getNumChannels() > 1);
                    irFile[s] = std::move (b); irRate[s] = rd->sampleRate;
                }
            }
        }
        rebuildIr();
    }
    // builds the four paths (LL, LR, RL, RR), shortened to LENGTH, matched in energy, and hands them over
    void rebuildIr()
    {
        const double len = jlimit (0.3, kIrMax, (double) g[P_rvdecay]->load());
        builtLen = len;
        const bool hl = hasIr (0), hr = hasIr (1);
        AudioBuffer<float> ir; double rate = fsHost > 0 ? fsHost : 48000.0;
        String info;
        if (! hl && ! hr) {
            auto b = obm::builtinIr (rate, len);
            ir.setSize (4, b.getNumSamples()); ir.clear();
            ir.copyFrom (0, 0, b, 0, 0, b.getNumSamples()); ir.copyFrom (3, 0, b, 1, 0, b.getNumSamples());
            info = "BUILT-IN ROOM";
        } else {
            const int a = hl ? 0 : 1, c = hl && hr ? 1 : -1;
            // every file at the plugin's own rate, by a windowed-sinc resampler (kept until the file or rate changes)
            for (int sd = 0; sd < 2; ++sd)
                if (hasIr (sd) && (rsRate[sd] != rate || rsPath[sd] != irPath[sd] || rsLen[sd] != irFile[sd].getNumSamples())) {
                    irRs[sd] = obm::resampleSinc (irFile[sd], irRate[sd], rate); rsRate[sd] = rate; rsPath[sd] = irPath[sd]; rsLen[sd] = irFile[sd].getNumSamples();
                }
            const int n = jmax (irRs[a].getNumSamples(), c >= 0 ? irRs[c].getNumSamples() : 0);
            ir.setSize (4, n); ir.clear();
            const auto& A = irRs[a];
            if (c < 0) {
                // one file: stereo = left to left, right to right; mono = the same on both sides
                ir.copyFrom (0, 0, A, 0, 0, A.getNumSamples());
                ir.copyFrom (3, 0, A, A.getNumChannels() > 1 ? 1 : 0, 0, A.getNumSamples());
                info = String (A.getNumChannels() > 1 ? "STEREO" : "MONO");
            } else {
                // two files: each a stereo pair (true stereo) or mono (one side each)
                const auto& B = irRs[c];
                const bool ts = A.getNumChannels() > 1 || B.getNumChannels() > 1;
                ir.copyFrom (0, 0, A, 0, 0, A.getNumSamples());
                if (A.getNumChannels() > 1) ir.copyFrom (1, 0, A, 1, 0, A.getNumSamples());
                if (B.getNumChannels() > 1) ir.copyFrom (2, 0, B, 0, 0, jmin (n, B.getNumSamples()));
                ir.copyFrom (3, 0, B, B.getNumChannels() > 1 ? 1 : 0, 0, jmin (n, B.getNumSamples()));
                info = ts ? "TRUE STEREO (L + R)" : "DUAL MONO (L + R)";
            }
            // LENGTH: a smooth fade over the last quarter, when it is shorter than the file
            const int keep = (int) (len * rate);
            if (keep < ir.getNumSamples()) {
                const int fl = jmax (1, keep / 4);
                for (int ch = 0; ch < 4; ++ch) { auto* d = ir.getWritePointer (ch);
                    for (int i = 0; i < fl; ++i) d[keep - fl + i] *= (float) (0.5 + 0.5 * std::cos (MathConstants<double>::pi * (i + 1) / fl)); }
                ir.setSize (4, keep, true);
            }
            info << "  -  " << String (ir.getNumSamples() / rate, 2) << " s  -  " << String (irRate[a] / 1000.0, 1) << " kHz file";
        }
        // matched in energy: each output side carries the same energy (from both inputs together), whatever the file
        double eL = 0, eR = 0;
        for (int i = 0; i < ir.getNumSamples(); ++i) {
            const double a0 = ir.getSample (0, i), a1 = ir.getSample (1, i), a2 = ir.getSample (2, i), a3 = ir.getSample (3, i);
            eL += a0 * a0 + a2 * a2; eR += a1 * a1 + a3 * a3;
        }
        const double e = jmax (eL, eR, 1e-12);
        ir.applyGain ((float) std::sqrt (1.0 / e));
        reverb.load (ir, rate);
        irInfo = info; ++irSerial;
    }
    struct LenWatch : Timer
    {
        OBProcessor& o; explicit LenWatch (OBProcessor& p) : o (p) {}
        void timerCallback() override
        {
            const double len = jlimit (0.3, kIrMax, (double) o.g[P_rvdecay]->load());
            if (std::abs (len - o.builtLen) > 0.005 * len) o.rebuildIr();
        }
    } lenWatch { *this };
    obm::EqSettings eqNow() const
    {
        obm::EqSettings e; e.on = g[P_rveqon]->load() > 0.5f;
        e.t1 = (int) g[P_rveq1t]->load(); e.t4 = (int) g[P_rveq4t]->load();
        const int f[4] = { P_rveq1f, P_rveq2f, P_rveq3f, P_rveq4f }, gg[4] = { P_rveq1g, P_rveq2g, P_rveq3g, P_rveq4g }, q[4] = { P_rveq1q, P_rveq2q, P_rveq3q, P_rveq4q };
        for (int b = 0; b < 4; ++b) { e.f[b] = g[f[b]]->load(); e.g[b] = g[gg[b]]->load(); e.q[b] = g[q[b]]->load(); }
        return e;
    }
    // SETTINGS > HARDWARE: every voice card rebuilt with the chosen circuit
    void applyHardware()
    {
        obm::Hardware h; h.filter = (int) G (P_hwfilt); h.fcaps = (int) G (P_hwfcap); h.ladder = (int) G (P_hwpairs); h.vco = (int) G (P_hwvco);
        h.cem = (int) G (P_hwcem); h.ota = (int) G (P_hwota);
        const int key = h.filter + 4 * h.fcaps + 16 * h.ladder + 64 * h.vco + 256 * h.cem + 1024 * h.ota;
        if (key == hwKey) return;
        const bool typeChanged = hwKey < 0 || (hwKey & 3) != h.filter;
        hwKey = key;
        for (auto& v : voices) { v.setup (fsHost * osF, osF, h); if (typeChanged) v.flt.reset(); }
    }

    void processBlock (AudioBuffer<float>& buf, MidiBuffer& midi) override
    {
        ScopedNoDenormals nd;
        const int n = buf.getNumSamples();
        buf.clear();
        readParams();
        // tempo
        double bpm = 120.0, ppq = -1.0; bool playing = false;
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) {
            if (auto b = pos->getBpm()) bpm = *b;
            playing = pos->getIsPlaying();
            if (playing) if (auto q = pos->getPpqPosition()) ppq = *q;
        }
        bpm = jlimit (20.0, 400.0, bpm); curBpm = bpm;
        getPlayHeadPlaying = playing;
        const double spb = fsHost * 60.0 / bpm;                       // samples per beat
        if (ppq < 0) ppq = freePpq;
        freePpq = ppq + n / spb;

        { const int oi = jlimit (0, 2, (int) G (P_osq)); if (oi != osIdx) applyOversampling (oi); }
        applyHardware();
        const int vs = (int) G (P_volstage), ms = (int) G (P_mststage);
        if (vs != volSt) { volSt = vs; busStage.prepare (fsHost * osF, vs, 0.45); }
        if (ms != mstSt) { mstSt = ms; outStage.prepare (fsHost, ms, 0.35); }
        keyState.processNextMidiBuffer (midi, 0, n, true);           // the on-screen keyboard

        dsp::AudioBlock<float> block (buf);
        auto up = os->processSamplesUp (block);
        up.clear();
        L2 = up.getChannelPointer (0); R2 = up.getChannelPointer (1);
        renderPos = 0;

        const bool arpOn = g[P_arpon]->load() > 0.5f;
        if (! arpOn && arpWasOn) arpStop (0);
        if (arpOn && ! arpWasOn) arpHeld.clear(), arpPhys = 0;
        arpWasOn = arpOn;

        auto it = midi.begin();
        for (int s = 0; s < n; ++s) {
            while (it != midi.end() && (*it).samplePosition <= s) {
                const auto m = (*it).getMessage();
                renderTo (s);
                if (arpOn && (m.isNoteOn() || m.isNoteOff())) arpInput (m, ppq + s / spb);
                else handle (m);
                ++it;
            }
            if (arpOn) arpClock (s, ppq + s / spb, spb);
        }
        while (it != midi.end()) { renderTo (n); const auto m = (*it).getMessage(); if (arpOn && (m.isNoteOn() || m.isNoteOff())) arpInput (m, ppq + n / spb); else handle (m); ++it; }
        renderTo (n);

        // the summing bus (the stage VOLUME drives) and its coupling caps, at the oversampled rate
        const int n2 = (int) up.getNumSamples();
        for (int i = 0; i < n2; ++i) {
            L2[i] = (float) busCap[0].process (busStage.process (0, L2[i] * 0.7));
            R2[i] = (float) busCap[1].process (busStage.process (1, R2[i] * 0.7));
        }
        os->processSamplesDown (block);

        // effects at the host rate
        float* L = buf.getWritePointer (0); float* R = buf.getWritePointer (1);
        const double fxMod[3] = { globalMod (obm::DChorus), globalMod (obm::DDelay), globalMod (obm::DReverb) };
        auto mixOf = [] (float pct, double mod) { return jlimit (0.0, 1.0, pct * 0.01 + mod); };
        const double bbdBw = G (P_bbdbw) > 0.5f ? 12000.0 : 8000.0; const float bbdHiss = G (P_bbdnoise) > 0.5f ? 1.0e-4f : 0.0f;
        if (g[P_fxmodon]->load() > 0.5f) {
            if ((int) g[P_fxmodtype]->load() == 0)
                chorus.process (L, R, n, 0, g[P_chrate]->load(), g[P_chdepth]->load() * 0.01, g[P_chdelay]->load(), 0.0, mixOf (g[P_chmix]->load(), fxMod[0]), bbdBw, bbdHiss);
            else
                chorus.process (L, R, n, 1, g[P_flrate]->load(), g[P_fldepth]->load() * 0.01, g[P_flmanual]->load(), g[P_flfb]->load() * 0.01, mixOf (g[P_flmix]->load(), fxMod[0]), bbdBw, bbdHiss);
        }
        if (g[P_dlon]->load() > 0.5f) {
            const double ms = g[P_dlsync]->load() > 0.5f ? delayDivBeats ((int) g[P_dldiv]->load()) * 60000.0 / bpm : g[P_dltime]->load();
            delay.process (L, R, n, ms, g[P_dlfb]->load() * 0.01, g[P_dltone]->load(), g[P_dlping]->load() > 0.5f, mixOf (g[P_dlmix]->load(), fxMod[1]));
        }
        if (g[P_rvon]->load() > 0.5f)
            reverb.process (L, R, n, g[P_rvpre]->load(), mixOf (g[P_rvmix]->load(), fxMod[2]), eqNow());
        // output stage: line driver and its coupling caps
        for (int i = 0; i < n; ++i) { L[i] = (float) outCap[0].process (obm::lineAmp (L[i])); R[i] = (float) outCap[1].process (obm::lineAmp (R[i])); }
        masterSm.setTargetValue (Decibels::decibelsToGain (g[P_master]->load()));
        masterSm.applyGain (buf, n);
        if (mstSt != obm::StClean)                                      // the stage after MASTER (right click on MASTER)
            for (int i = 0; i < n; ++i) { L[i] = (float) outStage.process (0, L[i]); R[i] = (float) outStage.process (1, R[i]); }
        for (int v = 0; v < obm::kVoices; ++v) activity[v].store (voices[v].active() ? (float) voices[v].aenv.v : 0.0f);
        // the global LFO phases new notes start from (so that the voices' LFOs run together)
        lfoPh[0] += patch.modSpeed * n / fsHost; lfoPh[0] -= std::floor (lfoPh[0]);
        lfoPh[1] += patch.lfo2Speed * n / fsHost; lfoPh[1] -= std::floor (lfoPh[1]);
    }

    // the session: every parameter, the preset's name, and the format of the matrix amounts (2 = in knob travel)
    void getStateInformation (MemoryBlock& d) override
    {
        auto st = apvts.copyState(); st.setProperty ("preset", presetName, nullptr); st.setProperty ("fmt", 2, nullptr);
        st.setProperty ("irL", irPath[0], nullptr); st.setProperty ("irR", irPath[1], nullptr);
        if (auto x = st.createXml()) copyXmlToBinary (*x, d);
    }
    void setStateInformation (const void* d, int s) override
    {
        if (auto x = getXmlFromBinary (d, s)) if (x->hasTagName (apvts.state.getType())) {
            auto st = ValueTree::fromXml (*x); presetName = st.getProperty ("preset", "").toString();
            const bool legacy = ! st.hasProperty ("fmt");
            apvts.replaceState (st);
            if (legacy) {                       // a session from the OBM-8: its matrix amounts in the old scales
                std::map<String, float> v;
                for (auto* p : getParameters()) if (auto* rp = dynamic_cast<RangedAudioParameter*> (p)) v[rp->getParameterID()] = rp->convertFrom0to1 (rp->getValue());
                convertLegacy (v);
                for (int sl = 0; sl < obm::kSlots; ++sl) if (auto* rp = apvts.getParameter (mid (sl, "amt"))) rp->setValueNotifyingHost (rp->convertTo0to1 (v[mid (sl, "amt")]));
            }
            setIrPaths (st.getProperty ("irL", "").toString(), st.getProperty ("irR", "").toString());
        }
    }

    // The OBM-8 matrix scaled each destination its own way (cutoff 5 octaves, times 3 octaves, pulse width
    // +-45 %, levels and volume on top of the squared knob). Now 100 = the knob's whole travel. Presets and
    // sessions made before are converted so that they sound as they did, at full source.
    static void convertLegacy (std::map<String, float>& v)
    {
        auto get = [&v] (const String& id, float def) { auto f = v.find (id); return f != v.end() ? f->second : def; };
        const auto& CR = obm::cutRange(); const auto& TR = obm::timeRange(); const auto& LR = obm::lfoRange();
        const char* tId[6] = { "fa", "fd", "fr", "aa", "ad", "ar" }; const float tDef[6] = { 0.4f, 1.5f, 0.9f, 0.01f, 1.0f, 0.6f };
        for (int s = 0; s < obm::kSlots; ++s) {
            const String A = mid (s, "amt");
            const double a = get (A, 0.0f) * 0.01; const int d = (int) get (mid (s, "dst"), 0.0f);
            if (a == 0.0 || d == 0) continue;
            double n = a;
            auto sq = [] (double knob, double add) { return std::sqrt (std::clamp (knob * knob + add, 0.0, 1.0)) - knob; };
            switch (d) {
                case obm::DPw1: case obm::DPw2: case obm::DPw3: n = a * 0.5; break;
                case obm::DCutoff: { const double c = get ("cut", 2400.0f); n = CR.toN (std::clamp (c * std::exp2 (5.0 * a), 20.0, 20000.0)) - CR.toN (c); break; }
                case obm::DLvl1: case obm::DLvl2: case obm::DLvl3: { const int o = d - obm::DLvl1; n = sq (get ("osc" + String (o + 1) + "lvl", o < 2 ? 7.0f : 0.0f) / 10.0, a); break; }
                case obm::DNoise:  n = sq (get ("noise", 0.0f) / 10.0, a); break;
                case obm::DModAmt: n = sq (get ("modamt", 0.0f) / 10.0, a); break;
                case obm::DAmp:    { const double vo = get ("vol", 8.0f) / 10.0; n = vo * std::sqrt (std::max (0.0, 1.0 + a)) - vo; break; }
                case obm::DLfo1Rate: { const double r = get ("modspeed", 5.0f); n = LR.toN (std::clamp (r * std::exp2 (3.0 * a), 0.05, 40.0)) - LR.toN (r); break; }
                case obm::DLfo2Rate: { const double r = get ("lfo2speed", 1.0f); n = LR.toN (std::clamp (r * std::exp2 (3.0 * a), 0.05, 40.0)) - LR.toN (r); break; }
                case obm::DFAtt: case obm::DFDec: case obm::DFRel: case obm::DAAtt: case obm::DADec: case obm::DARel: {
                    const int k = d - obm::DFAtt; const double t = get (tId[k], tDef[k]);
                    n = TR.toN (std::clamp (t * std::exp2 (3.0 * std::clamp (a, -1.0, 1.0)), 0.001, 10.0)) - TR.toN (t); break; }
                default: break;
            }
            v[A] = (float) std::clamp (std::round (n * 1000.0) / 10.0, -100.0, 100.0);
        }
    }
    // A preset is the whole instrument: the sound, the zones and voices, the hardware, the effects and the
    // settings. Anything a preset does not list goes back to its default.
    void applyValues (const String& values, const String& name)
    {
        std::map<String, float> v;
        for (auto& tok : StringArray::fromTokens (values.upToFirstOccurrenceOf ("\n", false, false), " ", "")) {
            const int eq = tok.indexOfChar ('='); if (eq <= 0) continue;
            v[tok.substring (0, eq)] = tok.substring (eq + 1).getFloatValue();
        }
        if (v.find ("fmt") == v.end()) convertLegacy (v);
        for (auto* p : getParameters())
            if (auto* rp = dynamic_cast<RangedAudioParameter*> (p)) {
                const String id = rp->getParameterID();
                auto f = v.find (id);
                const float norm = f != v.end() ? rp->convertTo0to1 (f->second) : rp->getDefaultValue();
                rp->beginChangeGesture(); rp->setValueNotifyingHost (norm); rp->endChangeGesture();
            }
        presetName = name;
    }
    void loadPreset (int i)
    {
        const auto& all = obpresets::list();
        if (i < 0 || i >= (int) all.size()) return;
        applyValues (all[(size_t) i].values, all[(size_t) i].name);
        setIrPaths ({}, {});                                         // the factory presets use the built-in room
    }
    // user presets: one text file each in Documents/BD Plugins/OBM-32/Presets
    static File userDir() { return obmDataDir().getChildFile ("Presets"); }
    static StringArray userPresets()
    {
        StringArray r;
        for (auto& f : userDir().findChildFiles (File::findFiles, false, "*.obm8")) r.add (f.getFileNameWithoutExtension());
        r.sortNatural(); return r;
    }
    String currentValues() const
    {
        String out ("fmt=2 ");
        for (auto* p : const_cast<OBProcessor*> (this)->getParameters())
            if (auto* rp = dynamic_cast<RangedAudioParameter*> (p)) {
                const String id = rp->getParameterID();
                const float val = rp->convertFrom0to1 (rp->getValue());
                if (std::abs (rp->getValue() - rp->getDefaultValue()) < 1.0e-6f) continue;
                out << id << "=" << String (val, 4) << " ";
            }
        return out.trim();
    }
    // lookXml: the theme (every surface and text colour, and the text size), kept with the preset
    bool saveUserPreset (const String& rawName, const String& lookXml = {})
    {
        const String name = File::createLegalFileName (rawName.trim());
        if (name.isEmpty()) return false;
        userDir().createDirectory();
        String txt = currentValues();
        if (irPath[0].isNotEmpty()) txt << "\nirL=" << irPath[0];
        if (irPath[1].isNotEmpty()) txt << "\nirR=" << irPath[1];
        if (lookXml.isNotEmpty()) txt << "\n" << lookXml;
        const bool ok = userDir().getChildFile (name + ".obm8").replaceWithText (txt);
        if (ok) presetName = name;
        return ok;
    }
    void loadUserPreset (const String& name)
    {
        const File f = userDir().getChildFile (name + ".obm8");
        if (! f.existsAsFile()) return;
        const String txt = f.loadFileAsString();
        applyValues (txt, name);
        // after the values: the reverb's IR files, then the theme
        String irl, irr, rest;
        for (auto& line : StringArray::fromLines (txt.fromFirstOccurrenceOf ("\n", false, false))) {
            if (line.startsWith ("irL=")) irl = line.substring (4).trim();
            else if (line.startsWith ("irR=")) irr = line.substring (4).trim();
            else rest << line << "\n";
        }
        setIrPaths (irl, irr);
        const String look = rest.trim();
        if (look.startsWithChar ('<')) { pendingLook = look; ++lookSerial; }
    }
    String pendingLook; std::atomic<int> lookSerial { 0 };      // a preset's theme, for the editor to apply
    bool deleteUserPreset (const String& name) { return userDir().getChildFile (name + ".obm8").deleteFile(); }

    AudioProcessorValueTreeState apvts;
    MidiKeyboardState keyState;
    std::atomic<float> activity[obm::kVoices] {};
    String presetName;
    int voiceCount (int z) const { int c = 0; for (int v = 0; v < obm::kVoices; ++v) if ((int) vpp[v][0]->load() == z) ++c; return c; }

private:
    std::atomic<float>* g[P_COUNT] {};
    std::atomic<float>* zp[obm::kZones][6] {};
    std::atomic<float>* vpp[obm::kVoices][4] {};
    std::atomic<float>* mp[obm::kSlots][4] {};
    float G (int i) const { return g[i]->load(); }
    bool B (int i) const { return g[i]->load() > 0.5f; }

    void readParams()
    {
        auto& p = patch;
        for (int o = 0; o < 3; ++o) {
            p.range[o] = (int) G (P_osc1rng + o) - 2;
            p.tune[o] = G (P_osc1tune + o);
            p.waves[o] = (B (P_osc1saw + o) ? obm::WSaw : 0) | (B (P_osc1tri + o) ? obm::WTri : 0) | (B (P_osc1pul + o) ? obm::WPulse : 0);
            p.pw[o] = G (P_osc1pw + o) * 0.01;
            p.lvlN[o] = G (P_osc1lvl + o) / 10.0;
        }
        p.sync2 = B (P_sync); p.osc3Kb = B (P_o3kb); p.osc3Lo = B (P_o3lo);
        p.noiseN = G (P_noise) / 10.0; p.pink = B (P_pink);
        p.mode = (int) G (P_mode); p.cutN = obm::cutRange().toN (G (P_cut)); p.emphasis = G (P_emph) / 10.0;
        p.contour = G (P_contour) / 10.0; p.keytrack = G (P_ktrk) / 100.0;
        p.fa = G (P_fa); p.fd = G (P_fd); p.fs = G (P_fs) / 10.0; p.fr = G (P_fr);
        p.aa = G (P_aa); p.ad = G (P_ad); p.as = G (P_as) / 10.0; p.ar = G (P_ar);
        p.glide = G (P_glide); p.glideOn = B (P_glon);
        p.modMix = G (P_modmix) / 10.0; p.modAmtN = G (P_modamt) / 10.0;
        p.oscMod = B (P_oscmod); p.filtMod = B (P_filtmod);
        p.velocity = G (P_vel) / 100.0; p.volN = G (P_vol) / 10.0;
        p.bend = G (P_bend); p.drift = G (P_drift) / 100.0 * 2.0;
        p.modWave = (int) G (P_modwave); p.modSpeed = G (P_modspeed);
        p.lfo2Wave = (int) G (P_lfo2wave); p.lfo2Speed = G (P_lfo2speed);
        ccA = (int) G (P_cca); ccB = (int) G (P_ccb);
        p.nSlots = 0;
        for (int s = 0; s < obm::kSlots; ++s) {
            obm::Slot sl; sl.src = (int) mp[s][0]->load(); sl.via = (int) mp[s][1]->load(); sl.amt = mp[s][2]->load() * 0.01f; sl.dst = (int) mp[s][3]->load();
            if (sl.src != 0 && sl.dst != 0 && sl.amt != 0.0f) p.slot[p.nSlots++] = sl;
        }
        spread = G (P_spread) * 0.01;
        const int ct = (int) G (P_caps);
        if (ct != capType) { capType = ct; for (int c = 0; c < 2; ++c) { busCap[c].set (fsHost * osF, ct); outCap[c].set (fsHost, ct); } }
        for (int z = 0; z < obm::kZones; ++z) {
            auto& zn = zones[z];
            const bool on = zp[z][0]->load() > 0.5f;
            if (zn.on && ! on) for (auto& vc : voices) if (vc.zone == z) { vc.keyDown = false; vc.release(); }
            zn.on = on; zn.channel = (int) zp[z][1]->load(); zn.lo = (int) zp[z][2]->load(); zn.hi = (int) zp[z][3]->load();
            const int mode = (int) zp[z][4]->load();
            if (mode != zn.mode) { zn.mode = mode; zn.nHeld = 0; }
            zn.transpose = (int) zp[z][5]->load();
        }
        for (int v = 0; v < obm::kVoices; ++v) {
            voiceZone[v] = (int) vpp[v][0]->load();
            voices[v].pan = vpp[v][1]->load() / 100.0;
            voices[v].transpose = vpp[v][2]->load();
            voices[v].detune = vpp[v][3]->load();
        }
    }

    // matrix modulation of the effects: only sources that are not per voice
    double globalMod (int dst) const
    {
        double d = 0;
        for (int i = 0; i < patch.nSlots; ++i) {
            const auto& s = patch.slot[i]; if (s.dst != dst) continue;
            auto val = [this] (int src) -> double {
                switch (src) {
                    case obm::SWheel: return lastCtl.mw; case obm::SBend: return lastCtl.bend; case obm::SAT: return lastCtl.at;
                    case obm::SBreath: return lastCtl.breath; case obm::SFoot: return lastCtl.foot; case obm::SExpr: return lastCtl.expr;
                    case obm::SSus: return lastCtl.sus; case obm::SCCA: return lastCtl.ccA; case obm::SCCB: return lastCtl.ccB;
                    case obm::SLfo1: return std::sin (2.0 * obm::kPi * lfoPh[0]); case obm::SLfo2: return std::sin (2.0 * obm::kPi * lfoPh[1]);
                    default: return 0.0;
                }
            };
            d += s.amt * val (s.src) * (s.via ? val (s.via) : 1.0);
        }
        return d;
    }

    void renderTo (int s)
    {
        const int from = renderPos * osF, to = s * osF;
        if (to <= from) return;
        for (int v = 0; v < obm::kVoices; ++v) {
            auto& vc = voices[v];
            if (! vc.active() || vc.zone < 0) continue;
            const auto& zn = zones[vc.zone];
            vc.render (patch, zn.ctl, zn.ctl.bend * patch.bend, spread, L2 + from, R2 + from, to - from);
        }
        renderPos = s;
    }

    // -------------------------------------------------------------- notes into zones
    std::vector<int> voicesOf (int z) const { std::vector<int> r; for (int v = 0; v < obm::kVoices; ++v) if (voiceZone[v] == z) r.push_back (v); return r; }
    void play (int v, int z, int note, int pitchNote, float vel)
    {
        auto& vc = voices[v];
        if (vc.zone != z || ! vc.active()) { if (vc.zone != z) vc.flt.reset(); vc.pitch = pitchNote; }
        vc.zone = z; vc.age = ++ageCounter; vc.keyDown = true; vc.polyAT = 0;
        vc.start (note, vel, false, lfoPh[0], lfoPh[1]);
        vc.target = pitchNote;
    }
    void noteOn (int ch, int note, float vel)
    {
        for (int z = 0; z < obm::kZones; ++z) {
            auto& zn = zones[z];
            if (! zn.accepts (ch, note)) continue;
            const auto list = voicesOf (z);
            if (list.empty()) continue;
            const int pn = jlimit (0, 127, note + zn.transpose);
            if (zn.mode >= obm::UniLo) {                                   // unison: every voice of the zone on one note
                zn.addHeld (note);
                const int u = zn.unisonNote(), up = jlimit (0, 127, u + zn.transpose);
                for (int v : list) {
                    auto& vc = voices[v];
                    if (vc.zone == z && vc.keyDown && vc.active()) { vc.target = up; vc.note = u; }
                    else play (v, z, u, up, vel);
                }
                continue;
            }
            int pick = -1;
            if (zn.mode == obm::Rotate) { pick = list[(size_t) (zn.rot % (int) list.size())]; zn.rot = (zn.rot + 1) % (int) list.size(); }
            else if (zn.mode == obm::Reassign) {
                for (int v : list) if (voices[v].note == note && voices[v].zone == z) { pick = v; break; }
                if (pick < 0) pick = oldestFree (list);
            } else {
                for (int v : list) if (! voices[v].active()) { pick = v; break; }
                if (pick < 0) pick = oldest (list);
            }
            play (pick, z, note, pn, vel);
        }
    }
    void noteOff (int ch, int note, float rv)
    {
        for (int z = 0; z < obm::kZones; ++z) {
            auto& zn = zones[z];
            if (! zn.accepts (ch, note)) continue;
            if (zn.mode >= obm::UniLo) {
                zn.removeHeld (note);
                const int u = zn.unisonNote();
                for (int v : voicesOf (z)) {
                    auto& vc = voices[v]; if (vc.zone != z) continue;
                    if (u < 0) { vc.keyDown = false; if (! zn.sustain) vc.release (rv); }
                    else { vc.target = jlimit (0, 127, u + zn.transpose); vc.note = u; }
                }
                continue;
            }
            for (auto& vc : voices)
                if (vc.zone == z && vc.note == note && vc.keyDown) { vc.keyDown = false; if (! zn.sustain) vc.release (rv); }
        }
    }
    void handle (const MidiMessage& m)
    {
        const int ch = m.getChannel();
        if (m.isNoteOn()) { noteOn (ch, m.getNoteNumber(), m.getFloatVelocity()); return; }
        if (m.isNoteOff()) { noteOff (ch, m.getNoteNumber(), m.getFloatVelocity()); return; }
        if (m.isAftertouch()) {
            for (auto& vc : voices) if (vc.zone >= 0 && zones[vc.zone].listens (ch) && vc.note == m.getNoteNumber()) vc.polyAT = m.getAfterTouchValue() / 127.0f;
            return;
        }
        auto setCtl = [&] (obm::Ctl& c) {
            if (m.isPitchWheel()) c.bend = (m.getPitchWheelValue() - 8192) / 8192.0f;
            else if (m.isChannelPressure()) c.at = m.getChannelPressureValue() / 127.0f;
            else if (m.isController()) {
                const int cc = m.getControllerNumber(); const float v = m.getControllerValue() / 127.0f;
                if (cc == 1) c.mw = v; if (cc == 2) c.breath = v; if (cc == 4) c.foot = v; if (cc == 11) c.expr = v; if (cc == 64) c.sus = v;
                if (cc == ccA) c.ccA = v; if (cc == ccB) c.ccB = v;
            }
        };
        setCtl (lastCtl);
        for (int z = 0; z < obm::kZones; ++z) {
            auto& zn = zones[z];
            if (! zn.listens (ch)) continue;
            if (m.isAllNotesOff() || m.isAllSoundOff()) { zn.nHeld = 0; for (auto& vc : voices) if (vc.zone == z) { vc.keyDown = false; vc.release(); } continue; }
            setCtl (zn.ctl);
            if (m.isController() && m.getControllerNumber() == 64) {
                zn.sustain = m.getControllerValue() >= 64;
                if (! zn.sustain) for (auto& vc : voices) if (vc.zone == z && ! vc.keyDown && vc.held) vc.release();
            }
        }
    }
    int oldest (const std::vector<int>& list) const { int b = list[0]; for (int v : list) if (voices[v].age < voices[b].age) b = v; return b; }
    int oldestFree (const std::vector<int>& list) const
    {
        int b = -1; for (int v : list) if (! voices[v].active() && (b < 0 || voices[v].age < voices[b].age)) b = v;
        return b >= 0 ? b : oldest (list);
    }

    // -------------------------------------------------------------- arpeggiator
    struct ArpNote { int note, ch; float vel; };
    std::vector<ArpNote> arpHeld, arpPlaying;
    int arpPhys = 0, arpStep = 0; long long arpGrid = 0; double arpOrigin = 0, arpNext = 0, arpOffAt = -1; bool arpWasOn = false, arpRunning = false;
    Random arpRand;
    void arpInput (const MidiMessage& m, double ppqNow)
    {
        const bool hold = B (P_arphold);
        const int note = m.getNoteNumber();
        if (m.isNoteOn()) {
            if (hold && arpPhys == 0) arpHeld.clear();
            ++arpPhys;
            for (auto& h : arpHeld) if (h.note == note) return;
            arpHeld.push_back ({ note, m.getChannel(), m.getFloatVelocity() });
            if (! arpRunning) {                                        // first note: start the pattern on the grid
                arpRunning = true; arpStep = 0;
                const double step = obm::arpRateBeats ((int) G (P_arprate));
                if (getPlayHeadPlaying) { arpOrigin = 0; arpGrid = (long long) std::ceil (ppqNow / step - 1e-6); }
                else { arpOrigin = ppqNow; arpGrid = 0; }
                arpNext = arpOrigin + arpGrid * step;
            }
        } else {
            arpPhys = std::max (0, arpPhys - 1);
            if (! hold) {
                arpHeld.erase (std::remove_if (arpHeld.begin(), arpHeld.end(), [note] (const ArpNote& a) { return a.note == note; }), arpHeld.end());
                if (arpHeld.empty()) arpStop (0);
            }
        }
    }
    void arpStop (int) { for (auto& p : arpPlaying) noteOff (p.ch, p.note, 0); arpPlaying.clear(); arpRunning = false; arpOffAt = -1; if (! B (P_arphold)) arpHeld.clear(); }
    bool getPlayHeadPlaying = false;
    void arpClock (int s, double ppqNow, double spb)
    {
        if (arpOffAt >= 0 && ppqNow >= arpOffAt) { renderTo (s); for (auto& p : arpPlaying) noteOff (p.ch, p.note, 0); arpPlaying.clear(); arpOffAt = -1; }
        if (! arpRunning || arpHeld.empty() || ppqNow < arpNext) return;
        renderTo (s);
        for (auto& p : arpPlaying) noteOff (p.ch, p.note, 0);
        arpPlaying.clear();
        const int mode = (int) G (P_arpmode), oct = (int) G (P_arpoct) + 1;
        const double step = obm::arpRateBeats ((int) G (P_arprate));
        std::vector<ArpNote> base = arpHeld;
        if (mode != obm::AAsPlayed) std::sort (base.begin(), base.end(), [] (const ArpNote& a, const ArpNote& b) { return a.note < b.note; });
        std::vector<ArpNote> seq;
        for (int o = 0; o < oct; ++o) for (auto a : base) { a.note += 12 * o; if (a.note <= 127) seq.push_back (a); }
        if (mode == obm::AChord) {
            const int o = arpStep % oct;
            for (auto a : base) { a.note += 12 * o; if (a.note <= 127) { noteOn (a.ch, a.note, a.vel); arpPlaying.push_back (a); } }
        } else if (! seq.empty()) {
            const int len = (int) seq.size();
            int idx = 0;
            if (mode == obm::ADown) idx = len - 1 - (arpStep % len);
            else if (mode == obm::AUpDown) { const int cyc = std::max (1, 2 * len - 2); const int k = arpStep % cyc; idx = len == 1 ? 0 : (k < len ? k : cyc - k); }
            else if (mode == obm::ARandom) idx = arpRand.nextInt (len);
            else idx = arpStep % len;
            const auto a = seq[(size_t) idx];
            noteOn (a.ch, a.note, a.vel); arpPlaying.push_back (a);
        }
        ++arpStep; ++arpGrid;
        const double swing = G (P_arpswing) * 0.01;
        arpOffAt = ppqNow + step * G (P_arpgate) * 0.01;
        arpNext = arpOrigin + arpGrid * step + ((arpGrid & 1) ? swing * step * 0.5 : 0.0);
        (void) spb;
    }

    // -------------------------------------------------------------- state
    obm::Voice voices[obm::kVoices];
    obm::Patch patch;
    obm::Zone zones[obm::kZones];
    obm::Ctl lastCtl;
    int voiceZone[obm::kVoices] {};
    int ccA = 16, ccB = 17, capType = -1, renderPos = 0;
    double spread = 0, fsHost = 48000, freePpq = 0, curBpm = 120, lfoPh[2] {};
    uint32_t ageCounter = 0;
    float* L2 = nullptr; float* R2 = nullptr;
    std::unique_ptr<dsp::Oversampling<float>> osArr[3]; dsp::Oversampling<float>* os = nullptr;
    int osIdx = -1, osF = 2, hwKey = -1, volSt = -1, mstSt = -1; std::atomic<int> pendingLatency { 0 };
    obm::Stage busStage, outStage;
    SmoothedValue<float, ValueSmoothingTypes::Multiplicative> masterSm { 1.0f };
    obm::Cap busCap[2], outCap[2];
    obm::ChorusFlanger chorus; obm::Delay delay; obm::IrReverb reverb;
    std::vector<float> tmpL, tmpR;
};
