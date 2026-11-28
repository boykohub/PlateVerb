// OBM-8: 8-voice multi-timbral analog synth. Minimoog controls, Oberheim Matrix-12 oscillators and 15-mode filter,
// six Matrix-12 zones (MIDI channel, key range, Rotate / Reassign / Reset / Unison assignment), free pan per voice.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "OBEngine.h"
#include "FlexFonts.h"

using namespace juce;

//==============================================================================
// parameters
static String zp (int z, const char* id) { return "z" + String (z + 1) + "." + id; }
static String vp (int v, const char* id) { return "v" + String (v + 1) + "." + id; }
static String noteName (int n) { static const char* nn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; return String (nn[n % 12]) + String (n / 12 - 1); }
static String secs (float v) { return v < 1.0f ? String (v * 1000.0f, 0) + " ms" : String (v, 2) + " s"; }

static AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    auto flt = [&] (const String& id, const String& name, NormalisableRange<float> r, float def, std::function<String (float)> txt) {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
                   AudioParameterFloatAttributes().withStringFromValueFunction ([txt] (float v, int) { return txt (v); })));
    };
    auto bln = [&] (const String& id, const String& name, bool def) { l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto chc = [&] (const String& id, const String& name, StringArray items, int def) { l.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def)); };
    auto skew = [] (float lo, float hi, float centre) { NormalisableRange<float> r (lo, hi, 0.f); r.setSkewForCentre (centre); return r; };
    auto ten = [] (float v) { return String (v, 1); };
    auto pct = [] (float v) { return String ((int) std::round (v)) + " %"; };
    auto semis = [] (float v) { return (v > 0.005f ? "+" : "") + String (v, 2) + " st"; };

    for (int z = 0; z < obm::kZones; ++z) {
        const String Z = "Z" + String (z + 1) + " ";
        for (int o = 0; o < 3; ++o) {
            const String O = "osc" + String (o + 1), N = Z + "Osc " + String (o + 1) + " ";
            chc (zp (z, (O + "rng").toRawUTF8()), N + "Range", { "32'", "16'", "8'", "4'", "2'" }, o == 2 ? 1 : 2);
            if (o == 0) flt (zp (z, "osc1tune"), N + "Tune", NormalisableRange<float> (-1.f, 1.f), 0.f, semis);
            else        flt (zp (z, (O + "tune").toRawUTF8()), N + "Frequency", NormalisableRange<float> (-7.f, 7.f), o == 1 ? 0.08f : 0.f, semis);
            bln (zp (z, (O + "saw").toRawUTF8()), N + "Saw", o < 2);
            bln (zp (z, (O + "tri").toRawUTF8()), N + "Triangle", o == 2);
            bln (zp (z, (O + "pul").toRawUTF8()), N + "Pulse", false);
            flt (zp (z, (O + "pw").toRawUTF8()), N + "Pulse Width", NormalisableRange<float> (5.f, 95.f), 50.f, pct);
            flt (zp (z, (O + "lvl").toRawUTF8()), N + "Level", NormalisableRange<float> (0.f, 10.f), o < 2 ? 7.f : 0.f, ten);
        }
        bln (zp (z, "sync"), Z + "Osc 2 Sync", false);
        bln (zp (z, "o3kb"), Z + "Osc 3 Keyboard Control", true);
        bln (zp (z, "o3lo"), Z + "Osc 3 Lo", false);
        flt (zp (z, "noise"), Z + "Noise", NormalisableRange<float> (0.f, 10.f), 0.f, ten);
        bln (zp (z, "pink"), Z + "Pink Noise", false);
        StringArray modes; for (int m = 0; m < obm::kModes; ++m) modes.add (obm::modeName (m));
        chc (zp (z, "mode"), Z + "Filter Mode", modes, 2);
        flt (zp (z, "cut"), Z + "Cutoff", skew (20.f, 20000.f, 800.f), 2400.f, [] (float v) { return v >= 1000 ? String (v / 1000.f, 2) + " kHz" : String ((int) v) + " Hz"; });
        flt (zp (z, "emph"), Z + "Emphasis", NormalisableRange<float> (0.f, 10.f), 1.f, ten);
        flt (zp (z, "contour"), Z + "Contour Amount", NormalisableRange<float> (0.f, 10.f), 3.f, ten);
        flt (zp (z, "ktrk"), Z + "Keyboard Tracking", NormalisableRange<float> (0.f, 100.f), 50.f, pct);
        const char* fe[4] = { "fa", "fd", "fs", "fr" }; const char* ae[4] = { "aa", "ad", "as", "ar" };
        const char* en[4] = { "Attack", "Decay", "Sustain", "Release" };
        const float fdef[4] = { 0.4f, 1.5f, 6.f, 0.9f }, adef[4] = { 0.35f, 1.0f, 9.f, 1.2f };
        for (int i = 0; i < 4; ++i) {
            if (i == 2) { flt (zp (z, fe[i]), Z + "Filter Sustain", NormalisableRange<float> (0.f, 10.f), fdef[i], ten);
                          flt (zp (z, ae[i]), Z + "Loudness Sustain", NormalisableRange<float> (0.f, 10.f), adef[i], ten); }
            else { flt (zp (z, fe[i]), Z + "Filter " + en[i], skew (0.001f, 10.f, 0.4f), fdef[i], secs);
                   flt (zp (z, ae[i]), Z + "Loudness " + en[i], skew (0.001f, 10.f, 0.4f), adef[i], secs); }
        }
        flt (zp (z, "glide"), Z + "Glide", skew (0.f, 10.f, 0.5f), 0.f, secs);
        bln (zp (z, "glon"), Z + "Glide On", false);
        flt (zp (z, "modmix"), Z + "Modulation Mix", NormalisableRange<float> (0.f, 10.f), 0.f, ten);
        flt (zp (z, "modamt"), Z + "Modulation Amount", NormalisableRange<float> (0.f, 10.f), 0.f, ten);
        bln (zp (z, "oscmod"), Z + "Oscillator Modulation", false);
        bln (zp (z, "filtmod"), Z + "Filter Modulation", false);
        flt (zp (z, "vel"), Z + "Velocity", NormalisableRange<float> (0.f, 100.f), 30.f, pct);
        flt (zp (z, "vol"), Z + "Volume", NormalisableRange<float> (0.f, 10.f), 8.f, ten);
        flt (zp (z, "bend"), Z + "Bend Range", NormalisableRange<float> (1.f, 12.f, 1.f), 2.f, [] (float v) { return String ((int) v) + " st"; });
        flt (zp (z, "drift"), Z + "Analog Drift", NormalisableRange<float> (0.f, 100.f), 35.f, pct);
        // the zone itself
        bln (zp (z, "on"), Z + "On", z == 0);
        StringArray ch { "OMNI" }; for (int c = 1; c <= 16; ++c) ch.add (String (c));
        chc (zp (z, "ch"), Z + "MIDI Channel", ch, 0);
        l.add (std::make_unique<AudioParameterInt> (ParameterID { zp (z, "lo"), 1 }, Z + "Low Key", 0, 127, 0, AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return noteName (v); })));
        l.add (std::make_unique<AudioParameterInt> (ParameterID { zp (z, "hi"), 1 }, Z + "High Key", 0, 127, 127, AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return noteName (v); })));
        StringArray as; for (int a = 0; a < obm::kNumAssign; ++a) as.add (obm::assignName (a));
        chc (zp (z, "assign"), Z + "Voice Assign", as, 0);
    }
    for (int v = 0; v < obm::kVoices; ++v) {
        StringArray zs; for (int z = 1; z <= obm::kZones; ++z) zs.add ("ZONE " + String (z));
        chc (vp (v, "zone"), "Voice " + String (v + 1) + " Zone", zs, 0);
        flt (vp (v, "pan"), "Voice " + String (v + 1) + " Pan", NormalisableRange<float> (-100.f, 100.f), 0.f,
             [] (float x) { return std::abs (x) < 0.5f ? String ("C") : (x < 0 ? "L" : "R") + String ((int) std::round (std::abs (x))); });
    }
    flt ("master", "Master Volume", NormalisableRange<float> (-24.f, 6.f), 0.f, [] (float v) { return String (v, 1) + " dB"; });
    return l;
}

//==============================================================================
// factory sounds: loaded into the zone being edited
struct FactoryPreset { const char* name; std::vector<std::pair<const char*, float>> v; };
static const std::vector<FactoryPreset>& factory()
{
    static const std::vector<FactoryPreset> p = {
        { "Matrix Strings", { { "osc1saw", 1 }, { "osc1tri", 0 }, { "osc1pul", 0 }, { "osc2saw", 1 }, { "osc2tri", 0 }, { "osc2pul", 0 }, { "osc2tune", 0.08f },
                              { "osc1lvl", 7 }, { "osc2lvl", 7 }, { "osc3lvl", 0 }, { "osc3rng", 3 }, { "osc3tune", 0 }, { "osc3saw", 0 }, { "osc3tri", 1 }, { "o3kb", 0 }, { "o3lo", 1 },
                              { "mode", 2 }, { "cut", 2400 }, { "emph", 1 }, { "contour", 3 }, { "ktrk", 50 }, { "fa", 0.4f }, { "fd", 1.5f }, { "fs", 6 }, { "fr", 0.9f },
                              { "aa", 0.35f }, { "ad", 1 }, { "as", 9 }, { "ar", 1.2f }, { "oscmod", 1 }, { "modamt", 0.25f }, { "modmix", 0 }, { "vel", 30 }, { "drift", 40 }, { "noise", 0 } } },
        { "Slow Strings",   { { "osc1saw", 1 }, { "osc1tri", 0 }, { "osc1pul", 0 }, { "osc2saw", 1 }, { "osc2tri", 0 }, { "osc2pul", 1 }, { "osc2pw", 30 }, { "osc2tune", -0.1f },
                              { "osc1lvl", 7 }, { "osc2lvl", 6 }, { "osc3lvl", 0 }, { "osc3rng", 3 }, { "osc3tri", 1 }, { "osc3saw", 0 }, { "o3kb", 0 }, { "o3lo", 1 },
                              { "mode", 0 }, { "cut", 1800 }, { "emph", 0.5f }, { "contour", 2.5f }, { "ktrk", 60 }, { "fa", 1.4f }, { "fd", 2.5f }, { "fs", 6 }, { "fr", 2 },
                              { "aa", 1.2f }, { "ad", 2 }, { "as", 10 }, { "ar", 2.2f }, { "oscmod", 1 }, { "modamt", 0.2f }, { "vel", 20 }, { "drift", 45 }, { "noise", 0 } } },
        { "Warm Pad",       { { "osc1saw", 1 }, { "osc1tri", 0 }, { "osc1pul", 0 }, { "osc2saw", 0 }, { "osc2tri", 0 }, { "osc2pul", 1 }, { "osc2pw", 35 }, { "osc2tune", 0.1f },
                              { "osc1lvl", 7 }, { "osc2lvl", 6 }, { "osc3lvl", 3 }, { "osc3rng", 1 }, { "osc3tune", -0.05f }, { "osc3saw", 1 }, { "osc3tri", 0 }, { "o3kb", 1 }, { "o3lo", 0 },
                              { "mode", 0 }, { "cut", 900 }, { "emph", 2 }, { "contour", 4 }, { "ktrk", 40 }, { "fa", 1.5f }, { "fd", 3 }, { "fs", 4 }, { "fr", 2.5f },
                              { "aa", 0.8f }, { "ad", 2 }, { "as", 10 }, { "ar", 2.5f }, { "oscmod", 0 }, { "modamt", 0 }, { "vel", 35 }, { "drift", 40 }, { "noise", 0 } } },
        { "Glass Pad",      { { "osc1saw", 0 }, { "osc1tri", 1 }, { "osc1pul", 1 }, { "osc1pw", 20 }, { "osc2saw", 0 }, { "osc2tri", 1 }, { "osc2pul", 0 }, { "osc2tune", 12.0f - 7.0f },
                              { "osc2rng", 3 }, { "osc1lvl", 9 }, { "osc2lvl", 6 }, { "osc3lvl", 0 }, { "o3kb", 0 }, { "o3lo", 1 }, { "vol", 10 },
                              { "mode", 11 }, { "cut", 1300 }, { "emph", 4 }, { "contour", 3 }, { "ktrk", 70 }, { "fa", 0.8f }, { "fd", 3 }, { "fs", 5 }, { "fr", 3 },
                              { "aa", 0.6f }, { "ad", 2 }, { "as", 9 }, { "ar", 3 }, { "oscmod", 0 }, { "modamt", 0 }, { "vel", 30 }, { "drift", 30 }, { "noise", 0 } } },
        { "Sweep Pad",      { { "osc1saw", 1 }, { "osc1tri", 0 }, { "osc1pul", 0 }, { "osc2saw", 1 }, { "osc2tri", 0 }, { "osc2pul", 0 }, { "osc2tune", -0.12f },
                              { "osc1lvl", 7 }, { "osc2lvl", 7 }, { "osc3lvl", 0 }, { "osc3rng", 3 }, { "osc3tri", 1 }, { "osc3saw", 0 }, { "o3kb", 0 }, { "o3lo", 1 },
                              { "mode", 0 }, { "cut", 300 }, { "emph", 6 }, { "contour", 6 }, { "ktrk", 50 }, { "fa", 4 }, { "fd", 6 }, { "fs", 2 }, { "fr", 4 },
                              { "aa", 1.5f }, { "ad", 3 }, { "as", 10 }, { "ar", 3.5f }, { "oscmod", 0 }, { "filtmod", 0 }, { "modamt", 0 }, { "vel", 25 }, { "drift", 50 }, { "noise", 0.5f }, { "pink", 1 } } },
    };
    return p;
}

//==============================================================================
class OBProcessor : public AudioProcessor
{
public:
    OBProcessor() : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
                    apvts (*this, nullptr, "OBM8", makeLayout())
    {
        for (int v = 0; v < obm::kVoices; ++v) voices[v].init ((uint32_t) (v * 7919 + 17));
        // first voice of every zone set up so that each zone is playable at once: zone 1 owns all 8 voices
    }
    const String getName() const override { return "OBM-8"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 5.0; }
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
        os = std::make_unique<dsp::Oversampling<float>> (2, 1, dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
        os->initProcessing ((size_t) block);
        for (auto& v : voices) { v.fs = sr * 2.0; v.flt.reset(); v.fenv.kill(); v.aenv.kill(); v.note = -1; }
        setLatencySamples ((int) std::round (os->getLatencyInSamples()));
        masterSm.reset (sr, 0.05);
    }
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& buf, MidiBuffer& midi) override
    {
        ScopedNoDenormals nd;
        const int n = buf.getNumSamples();
        buf.clear();
        readParams();
        dsp::AudioBlock<float> block (buf);
        auto up = os->processSamplesUp (block);
        up.clear();
        float* L = up.getChannelPointer (0); float* R = up.getChannelPointer (1);
        int pos = 0;
        for (const auto m : midi) {
            const int at = jlimit (0, n, m.samplePosition);
            render (L, R, pos * 2, at * 2);
            handle (m.getMessage());
            pos = at;
        }
        render (L, R, pos * 2, n * 2);
        os->processSamplesDown (block);
        masterSm.setTargetValue (Decibels::decibelsToGain (apvts.getRawParameterValue ("master")->load()));
        masterSm.applyGain (buf, n);
        for (int v = 0; v < obm::kVoices; ++v) activity[v].store (voices[v].active() ? (float) voices[v].aenv.v : 0.0f);
    }

    void getStateInformation (MemoryBlock& d) override { auto st = apvts.copyState(); st.setProperty ("editZone", editZone, nullptr); if (auto x = st.createXml()) copyXmlToBinary (*x, d); }
    void setStateInformation (const void* d, int s) override
    {
        if (auto x = getXmlFromBinary (d, s)) if (x->hasTagName (apvts.state.getType())) {
            auto st = ValueTree::fromXml (*x); editZone = jlimit (0, obm::kZones - 1, (int) st.getProperty ("editZone", 0)); apvts.replaceState (st);
        }
    }

    void loadFactory (int i, int zone)
    {
        const auto& pr = factory()[(size_t) jlimit (0, (int) factory().size() - 1, i)];
        for (auto& kv : pr.v)
            if (auto* q = apvts.getParameter (zp (zone, kv.first))) { q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (kv.second)); q->endChangeGesture(); }
    }

    AudioProcessorValueTreeState apvts;
    std::atomic<float> activity[obm::kVoices] {};
    int editZone = 0;

private:
    float P (const String& id) const { auto* a = apvts.getRawParameterValue (id); return a ? a->load() : 0.0f; }
    void readParams()
    {
        for (int z = 0; z < obm::kZones; ++z) {
            auto& p = patch[z];
            for (int o = 0; o < 3; ++o) {
                const String O = "osc" + String (o + 1);
                p.range[o] = (int) P (zp (z, (O + "rng").toRawUTF8())) - 2;
                p.tune[o] = P (zp (z, (O + "tune").toRawUTF8()));
                p.saw[o] = P (zp (z, (O + "saw").toRawUTF8())) > 0.5f; p.tri[o] = P (zp (z, (O + "tri").toRawUTF8())) > 0.5f; p.pulse[o] = P (zp (z, (O + "pul").toRawUTF8())) > 0.5f;
                p.pw[o] = P (zp (z, (O + "pw").toRawUTF8())) * 0.01;
                const double lv = P (zp (z, (O + "lvl").toRawUTF8())) / 10.0; p.level[o] = lv * lv;
            }
            p.sync2 = P (zp (z, "sync")) > 0.5f; p.osc3Kb = P (zp (z, "o3kb")) > 0.5f; p.osc3Lo = P (zp (z, "o3lo")) > 0.5f;
            const double nz = P (zp (z, "noise")) / 10.0; p.noise = nz * nz; p.pink = P (zp (z, "pink")) > 0.5f;
            p.mode = (int) P (zp (z, "mode")); p.cutoff = P (zp (z, "cut")); p.emphasis = P (zp (z, "emph")) / 10.0;
            p.contour = P (zp (z, "contour")) / 10.0; p.keytrack = P (zp (z, "ktrk")) / 100.0;
            p.fa = P (zp (z, "fa")); p.fd = P (zp (z, "fd")); p.fs = P (zp (z, "fs")) / 10.0; p.fr = P (zp (z, "fr"));
            p.aa = P (zp (z, "aa")); p.ad = P (zp (z, "ad")); p.as = P (zp (z, "as")) / 10.0; p.ar = P (zp (z, "ar"));
            p.glide = P (zp (z, "glide")); p.glideOn = P (zp (z, "glon")) > 0.5f;
            p.modMix = P (zp (z, "modmix")) / 10.0; const double ma = P (zp (z, "modamt")) / 10.0; p.modAmt = ma * ma;
            p.oscMod = P (zp (z, "oscmod")) > 0.5f; p.filtMod = P (zp (z, "filtmod")) > 0.5f;
            p.velocity = P (zp (z, "vel")) / 100.0; const double vo = P (zp (z, "vol")) / 10.0; p.volume = vo * vo;
            p.bend = P (zp (z, "bend")); p.drift = P (zp (z, "drift")) / 100.0 * 2.0;
            auto& zn = zones[z];
            const bool on = P (zp (z, "on")) > 0.5f;
            if (zn.on && ! on) for (int v = 0; v < obm::kVoices; ++v) if (voices[v].zone == z) voices[v].release();
            zn.on = on; zn.channel = (int) P (zp (z, "ch")); zn.lo = (int) P (zp (z, "lo")); zn.hi = (int) P (zp (z, "hi"));
            const int mode = (int) P (zp (z, "assign"));
            if (mode != zn.mode) { zn.mode = mode; zn.nHeld = 0; }
        }
        for (int v = 0; v < obm::kVoices; ++v) {
            voiceZone[v] = (int) P (vp (v, "zone"));
            const double a = (P (vp (v, "pan")) / 100.0 + 1.0) * obm::kPi * 0.25;
            gL[v] = (float) std::cos (a); gR[v] = (float) std::sin (a);
        }
    }

    void render (float* L, float* R, int from, int to)
    {
        for (int v = 0; v < obm::kVoices; ++v) {
            auto& vc = voices[v];
            if (! vc.active() || vc.zone < 0) continue;
            const auto& p = patch[vc.zone]; const auto& zn = zones[vc.zone];
            const double bendSemi = zn.bend * p.bend;
            for (int i = from; i < to; ++i) {
                const float y = (float) vc.render (p, zn.mw, bendSemi) * 0.9f;
                L[i] += y * gL[v]; R[i] += y * gR[v];
            }
        }
    }

    std::vector<int> voicesOf (int z) const { std::vector<int> r; for (int v = 0; v < obm::kVoices; ++v) if (voiceZone[v] == z) r.push_back (v); return r; }
    void play (int v, int z, int note, double vel)
    {
        auto& vc = voices[v];
        if (vc.zone != z) { vc.flt.reset(); vc.pitch = note; }
        if (! vc.active()) vc.pitch = note;
        vc.zone = z; vc.age = ++ageCounter; vc.keyDown = true;
        vc.start (note, vel, false);
    }
    void handle (const MidiMessage& m)
    {
        const int ch = m.getChannel();
        if (m.isNoteOn()) {
            const int note = m.getNoteNumber(); const double vel = m.getFloatVelocity();
            for (int z = 0; z < obm::kZones; ++z) {
                auto& zn = zones[z];
                if (! zn.accepts (ch, note)) continue;
                const auto list = voicesOf (z);
                if (list.empty()) continue;
                if (zn.mode >= obm::UniLo) {                                   // unison: every voice of the zone on one note
                    zn.addHeld (note);
                    const int u = zn.unisonNote();
                    for (int v : list) {
                        auto& vc = voices[v];
                        const bool legato = vc.zone == z && vc.keyDown && vc.active();
                        if (legato) { vc.target = u; vc.note = u; }
                        else play (v, z, u, vel);
                    }
                    continue;
                }
                int pick = -1;
                if (zn.mode == obm::Rotate) { pick = list[(size_t) (zn.rot % (int) list.size())]; zn.rot = (zn.rot + 1) % (int) list.size(); }
                else if (zn.mode == obm::Reassign) {
                    for (int v : list) if (voices[v].note == note && voices[v].zone == z) { pick = v; break; }        // the voice that last played this note
                    if (pick < 0) pick = oldestFree (list);
                } else {                                                                                             // Reset: lowest free voice first
                    for (int v : list) if (! voices[v].active()) { pick = v; break; }
                    if (pick < 0) pick = oldest (list);
                }
                play (pick, z, note, vel);
            }
        } else if (m.isNoteOff()) {
            const int note = m.getNoteNumber();
            for (int z = 0; z < obm::kZones; ++z) {
                auto& zn = zones[z];
                if (! zn.accepts (ch, note)) continue;
                if (zn.mode >= obm::UniLo) {
                    zn.removeHeld (note);
                    const int u = zn.unisonNote();
                    for (int v : voicesOf (z)) {
                        auto& vc = voices[v]; if (vc.zone != z) continue;
                        if (u < 0) { vc.keyDown = false; if (! zn.sustain) vc.release(); }
                        else { vc.target = u; vc.note = u; }
                    }
                    continue;
                }
                for (int v = 0; v < obm::kVoices; ++v) {
                    auto& vc = voices[v];
                    if (vc.zone == z && vc.note == note && vc.keyDown) { vc.keyDown = false; if (! zn.sustain) vc.release(); }
                }
            }
        } else if (m.isController() || m.isPitchWheel() || m.isAllNotesOff() || m.isAllSoundOff()) {
            for (int z = 0; z < obm::kZones; ++z) {
                auto& zn = zones[z];
                if (! (zn.on && (zn.channel == 0 || zn.channel == ch))) continue;
                if (m.isPitchWheel()) zn.bend = (m.getPitchWheelValue() - 8192) / 8192.0;
                else if (m.isAllNotesOff() || m.isAllSoundOff()) { zn.nHeld = 0; for (auto& vc : voices) if (vc.zone == z) { vc.keyDown = false; vc.release(); } }
                else if (m.getControllerNumber() == 1) zn.mw = m.getControllerValue() / 127.0;
                else if (m.getControllerNumber() == 64) {
                    zn.sustain = m.getControllerValue() >= 64;
                    if (! zn.sustain) for (auto& vc : voices) if (vc.zone == z && ! vc.keyDown && vc.held) vc.release();
                }
            }
        }
    }
    int oldest (const std::vector<int>& list) const { int b = list[0]; for (int v : list) if (voices[v].age < voices[b].age) b = v; return b; }
    int oldestFree (const std::vector<int>& list) const
    {
        int b = -1; for (int v : list) if (! voices[v].active() && (b < 0 || voices[v].age < voices[b].age)) b = v;
        return b >= 0 ? b : oldest (list);
    }

    struct V : obm::Voice { bool keyDown = false; };
    V voices[obm::kVoices];
    obm::Patch patch[obm::kZones];
    obm::Zone zones[obm::kZones];
    int voiceZone[obm::kVoices] {};
    float gL[obm::kVoices] {}, gR[obm::kVoices] {};
    uint32_t ageCounter = 0;
    std::unique_ptr<dsp::Oversampling<float>> os;
    SmoothedValue<float, ValueSmoothingTypes::Multiplicative> masterSm { 1.0f };
};

//==============================================================================
// the look: every colour and the text size, editable in SETTINGS, saved for every OBM-8
struct Look
{
    Colour panel { 0xff1e2124 }, section { 0xff2a2e33 }, knob { 0xff3a3d42 }, pointer { 0xffece6d6 }, numbers { 0xffd8d2c4 },
           text { 0xffece6d6 }, dim { 0xff9aa1a6 }, lit { 0xffffb43c }, accent { 0xff6fa0d8 };
    float textScale = 1.0f;
    struct Item { const char* name; Colour Look::* c; };
    static const std::vector<Item>& items()
    {
        static const std::vector<Item> v { { "Panel", &Look::panel }, { "Sections", &Look::section }, { "Knobs", &Look::knob }, { "Knob pointers", &Look::pointer },
                                           { "Numbers around knobs", &Look::numbers }, { "Text", &Look::text }, { "Small text", &Look::dim },
                                           { "Lit buttons", &Look::lit }, { "Voice lights", &Look::accent } };
        return v;
    }
    static File file() { auto d = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("BD Plugins").getChildFile ("OBM-8"); d.createDirectory(); return d.getChildFile ("Look.xml"); }
    void save() const
    {
        XmlElement x ("OBM8Look"); x.setAttribute ("textScale", textScale);
        for (auto& it : items()) x.setAttribute (String (it.name).removeCharacters (" "), (this->*it.c).toString());
        x.writeTo (file());
    }
    void load()
    {
        auto x = XmlDocument::parse (file()); if (x == nullptr) return;
        textScale = (float) x->getDoubleAttribute ("textScale", 1.0);
        for (auto& it : items()) { const auto k = String (it.name).removeCharacters (" "); if (x->hasAttribute (k)) this->*it.c = Colour::fromString (x->getStringAttribute (k)); }
    }
    static Look& get() { static Look l; static bool once = [] { l.load(); return true; } (); (void) once; return l; }
};

static Font uiFont (float h, int weight)        // 0 regular, 1 semibold, 2 bold
{
    static Typeface::Ptr r = Typeface::createSystemTypefaceFor (flexfonts::InterRegular, (size_t) flexfonts::InterRegularSize);
    static Typeface::Ptr s = Typeface::createSystemTypefaceFor (flexfonts::InterSemiBold, (size_t) flexfonts::InterSemiBoldSize);
    static Typeface::Ptr b = Typeface::createSystemTypefaceFor (flexfonts::InterBold, (size_t) flexfonts::InterBoldSize);
    return Font (FontOptions (weight == 2 ? b : weight == 1 ? s : r).withHeight (h * Look::get().textScale).withKerningFactor (weight == 2 ? 0.06f : 0.0f));
}

//==============================================================================
// knob: Flexiverb compressor knob, flat, numbers printed around it, its name underneath
static constexpr float kSweep = MathConstants<float>::pi * 0.75f;
struct Mark { float prop; String text; };
class Knob : public Slider
{
public:
    Knob() : Slider (Slider::RotaryHorizontalVerticalDrag, Slider::NoTextBox)
    {
        setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
        setMouseDragSensitivity (260); setVelocityBasedMode (false);
        setPopupDisplayEnabled (true, false, nullptr);
    }
    String name; std::vector<Mark> marks; float forceD = 0; const float* led = nullptr;   // led: voice playing
    static float labelH() { return 11.5f * Look::get().textScale + 5.0f; }
    // single-knob geometry from Flexiverb's channel strip: numbers close around the knob, growing with it
    struct Geom { Point<float> c; float d, np, rad; };
    Geom geom() const
    {
        auto r = getLocalBounds().toFloat().withTrimmedBottom (labelH());
        int longest = 0; for (auto& m : marks) longest = jmax (longest, m.text.length());
        const float side = longest > 3 ? 4.6f : 3.6f, base = 10.0f;
        auto fit = [&r, side] (float n) { return jmin (60.0f, jmin (r.getWidth() - 8.0f - n * side, (r.getHeight() - 5.0f - n * 1.94f) / 0.855f)); };
        float np = base, d0 = fit (np);
        for (int it = 0; it < 4; ++it) { np = base * jlimit (0.7f, 1.6f, d0 / 56.0f); d0 = fit (np); }
        Geom q; q.d = forceD > 0 ? forceD : jmax (14.0f, d0); q.np = base * jlimit (0.7f, 1.6f, q.d / 56.0f);
        q.rad = q.d * 0.5f + 4.0f + q.np * 0.95f;
        const float top = q.rad + q.np * 0.5f, bot = jmax (q.d * 0.5f, q.rad * 0.71f + q.np * 0.5f);
        q.c = { r.getCentreX(), r.getY() + jmax (0.0f, (r.getHeight() - top - bot) * 0.5f) + top };
        return q;
    }
    float naturalD() const { auto f = forceD; const_cast<Knob*> (this)->forceD = 0; const float d = geom().d; const_cast<Knob*> (this)->forceD = f; return d; }
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        const auto q = geom();
        const float pos = (float) valueToProportionOfLength (getValue());
        auto ang = [] (float p) { return -kSweep + 2.0f * kSweep * jlimit (0.0f, 1.0f, p); };
        g.setFont (uiFont (q.np / L.textScale, 1));
        for (auto& m : marks) {
            const float a = ang (m.prop);
            if (m.text.isEmpty()) {
                g.setColour (L.numbers.withAlpha (0.4f));
                g.drawLine (Line<float> (q.c.getPointOnCircumference (q.rad - q.np * 0.9f, a), q.c.getPointOnCircumference (q.rad - q.np * 0.65f, a)), 0.8f);
                continue;
            }
            g.setColour (L.numbers.withAlpha (0.55f));
            g.drawLine (Line<float> (q.c.getPointOnCircumference (q.rad - q.np * 0.95f, a), q.c.getPointOnCircumference (q.rad - q.np * 0.55f, a)), 1.0f);
            g.setColour (L.numbers);
            g.drawText (m.text, Rectangle<float> (60, q.np * L.textScale + 2).withCentre (q.c.getPointOnCircumference (q.rad, a)), Justification::centred, false);
        }
        // the knob: flat, gripped skirt, body, pointer
        auto k = Rectangle<float> (q.d, q.d).withCentre (q.c);
        g.setColour (Colours::black.withAlpha (0.25f)); g.fillEllipse (k.translated (0.6f, 1.0f));
        g.setColour (L.knob.brighter (0.12f)); g.fillEllipse (k);
        g.setColour (Colours::black.withAlpha (0.12f));
        for (int i = 0; i < 36; ++i) { const float a = i * MathConstants<float>::twoPi / 36.0f; g.drawLine (Line<float> (q.c.getPointOnCircumference (q.d * 0.43f, a), q.c.getPointOnCircumference (q.d * 0.5f, a)), 0.6f); }
        k = k.reduced (q.d * 0.1f);
        g.setColour (L.knob); g.fillEllipse (k);
        g.setColour (Colours::black.withAlpha (0.35f)); g.drawEllipse (k, 0.8f);
        g.setColour (L.pointer);
        const float r = k.getWidth() * 0.5f, a = ang (pos);
        g.drawLine (Line<float> (q.c.getPointOnCircumference (r * 0.25f, a), q.c.getPointOnCircumference (r * 0.95f, a)), 2.2f);
        g.setFont (uiFont (11.5f, 2)); g.setColour (L.text);
        g.drawFittedText (name, getLocalBounds().withTop (getHeight() - (int) labelH()), Justification::centred, 1, 0.8f);
        if (led != nullptr) {
            const auto lr = Rectangle<float> (8, 8).withCentre ({ 9.0f, 9.0f });
            g.setColour (Colours::black.withAlpha (0.4f)); g.fillEllipse (lr);
            g.setColour (L.accent.withAlpha (jlimit (0.0f, 1.0f, *led))); g.fillEllipse (lr.reduced (1));
        }
    }
};
// numbers 0 ... 10 along the travel, as on a Minimoog panel
static std::vector<Mark> zeroTen() { std::vector<Mark> m; for (int i = 0; i <= 10; ++i) m.push_back ({ i / 10.0f, i % 2 == 0 ? String (i) : String() }); return m; }

//==============================================================================
// word switch: the word is the button, lit yellow when on
class Word : public TextButton
{
public:
    Word (const String& t = {}) { setButtonText (t); }
    void paintButton (Graphics& g, bool over, bool down) override
    {
        const auto& L = Look::get();
        const bool on = getToggleState() || down;
        const auto r = getLocalBounds().toFloat();
        g.setFont (uiFont (12.0f, 2));
        if (on) {
            g.setColour (L.lit.withAlpha (0.07f));
            for (float dx = -2; dx <= 2; dx += 1) for (float dy = -2; dy <= 2; dy += 1) if (std::abs (dx) + std::abs (dy) >= 2.5f) g.drawText (getButtonText(), r.translated (dx, dy), Justification::centred, false);
            g.setColour (L.lit.withAlpha (0.28f));
            for (auto d : { Point<float> (-1, 0), Point<float> (1, 0), Point<float> (0, -1), Point<float> (0, 1) }) g.drawText (getButtonText(), r.translated (d.x, d.y), Justification::centred, false);
        }
        g.setColour (on ? L.lit : (over ? L.text : L.text.withAlpha (0.6f)));
        g.drawText (getButtonText(), r, Justification::centred, false);
    }
};

// small menu box (filter mode, MIDI channel, assign mode, voice zone, presets)
class Box : public ComboBox
{
public:
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (L.panel.darker (0.3f)); g.fillRoundedRectangle (r, 4);
        g.setColour (L.dim.withAlpha (0.35f)); g.drawRoundedRectangle (r, 4, 1.0f);
        Path p; const float ax = r.getRight() - 10, ay = r.getCentreY();
        p.startNewSubPath (ax - 3.5f, ay - 2); p.lineTo (ax, ay + 2); p.lineTo (ax + 3.5f, ay - 2);
        g.setColour (L.text.withAlpha (isMouseOver (true) ? 1.0f : 0.7f)); g.strokePath (p, PathStrokeType (1.5f));
        if (getSelectedId() == 0 && getTextWhenNothingSelected().isNotEmpty()) {
            g.setFont (uiFont (12.0f, 1)); g.setColour (L.text.withAlpha (isMouseOver (true) ? 1.0f : 0.8f));
            g.drawText (getTextWhenNothingSelected(), getLocalBounds().withTrimmedRight (14), Justification::centred, false);
        }
    }
};
class BoxLnF : public LookAndFeel_V4
{
public:
    BoxLnF() { refresh(); }
    void refresh()
    {
        const auto& L = Look::get();
        setColour (ComboBox::textColourId, L.text); setColour (Label::textColourId, L.text);
        setColour (PopupMenu::backgroundColourId, L.panel.darker (0.2f)); setColour (PopupMenu::textColourId, L.text);
        setColour (PopupMenu::highlightedBackgroundColourId, L.section.brighter (0.2f)); setColour (PopupMenu::highlightedTextColourId, L.lit);
        setColour (TooltipWindow::backgroundColourId, L.panel.darker (0.3f)); setColour (TooltipWindow::textColourId, L.text);
        setColour (BubbleComponent::backgroundColourId, L.panel.darker (0.3f)); setColour (BubbleComponent::outlineColourId, L.dim);
        setColour (TooltipWindow::outlineColourId, L.dim);
    }
    Font getComboBoxFont (ComboBox&) override { return uiFont (12.0f, 1); }
    Font getPopupMenuFont() override { return uiFont (13.0f, 1); }
    void positionComboBoxText (ComboBox& b, Label& l) override { l.setBounds (2, 0, b.getWidth() - 14, b.getHeight()); l.setFont (getComboBoxFont (b)); l.setJustificationType (Justification::centred); }
    void drawPopupMenuBackground (Graphics& g, int, int) override { g.fillAll (Look::get().panel.darker (0.2f)); }
    Font getSliderPopupFont (Slider&) override { return uiFont (12.0f, 1); }
};

// key range: drag up / down, shows the note name
class KeyBox : public Slider
{
public:
    KeyBox() : Slider (Slider::LinearBarVertical, Slider::NoTextBox) { setMouseDragSensitivity (300); setSliderSnapsToMousePosition (false); }
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (L.panel.darker (0.3f)); g.fillRoundedRectangle (r, 4);
        g.setColour (L.dim.withAlpha (0.35f)); g.drawRoundedRectangle (r, 4, 1.0f);
        g.setColour (L.text); g.setFont (uiFont (12.0f, 1));
        g.drawText (noteName ((int) getValue()), r, Justification::centred, false);
    }
};

//==============================================================================
// SETTINGS: every colour and the text size. The SETTINGS button or the X closes it.
class SettingsPage : public Component
{
public:
    std::function<void()> onClose, onChange;
    SettingsPage()
    {
        addAndMakeVisible (close); close.onClick = [this] { if (onClose) onClose(); };
        for (auto& it : Look::items()) {
            auto* b = sw.add (new Swatch (it)); addAndMakeVisible (b);
            b->onPick = [this] { Look::get().save(); if (onChange) onChange(); repaint(); };
        }
        size.setRange (0.8, 1.4, 0.01); size.setValue (Look::get().textScale, dontSendNotification);
        size.setSliderStyle (Slider::LinearHorizontal); size.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        size.onValueChange = [this] { Look::get().textScale = (float) size.getValue(); Look::get().save(); if (onChange) onChange(); repaint(); };
        addAndMakeVisible (size);
        reset.setButtonText ("RESET ALL"); addAndMakeVisible (reset);
        reset.onClick = [this] { Look::get() = Look(); Look::get().save(); size.setValue (1.0, dontSendNotification); if (onChange) onChange(); repaint(); };
    }
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        g.fillAll (Colours::black.withAlpha (0.55f));
        g.setColour (L.panel.brighter (0.05f)); g.fillRoundedRectangle (box.toFloat(), 8);
        g.setColour (L.dim.withAlpha (0.4f)); g.drawRoundedRectangle (box.toFloat(), 8, 1.0f);
        g.setColour (L.text); g.setFont (uiFont (18.0f, 2)); g.drawText ("SETTINGS", box.getX() + 20, box.getY() + 14, 200, 24, Justification::left);
        g.setFont (uiFont (12.0f, 1)); g.setColour (L.dim);
        for (int i = 0; i < sw.size(); ++i) g.drawText (Look::items()[(size_t) i].name, sw[i]->getRight() + 10, sw[i]->getY(), 220, sw[i]->getHeight(), Justification::left);
        g.drawText ("TEXT SIZE", size.getX(), size.getY() - 18, 200, 16, Justification::left);
    }
    void resized() override
    {
        box = getLocalBounds().withSizeKeepingCentre (420, 470);
        close.setBounds (box.getRight() - 40, box.getY() + 12, 28, 28);
        int y = box.getY() + 56;
        for (auto* s : sw) { s->setBounds (box.getX() + 24, y, 36, 24); y += 32; }
        size.setBounds (box.getX() + 24, y + 22, box.getWidth() - 48, 22);
        reset.setBounds (box.getX() + 24, box.getBottom() - 40, 90, 24);
    }
    void refresh() { size.setValue (Look::get().textScale, dontSendNotification); repaint(); }
private:
    struct X : public Button
    {
        X() : Button ("close") {}
        void paintButton (Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().reduced (7);
            g.setColour (over ? Look::get().lit : Look::get().text.withAlpha (0.8f));
            g.drawLine (r.getX(), r.getY(), r.getRight(), r.getBottom(), 2.0f); g.drawLine (r.getRight(), r.getY(), r.getX(), r.getBottom(), 2.0f);
        }
    } close;
    struct Swatch : public Component
    {
        explicit Swatch (const Look::Item& i) : item (i) {}
        std::function<void()> onPick;
        Look::Item item;
        void paint (Graphics& g) override { auto r = getLocalBounds().toFloat().reduced (1); g.setColour (Look::get().*item.c); g.fillRoundedRectangle (r, 4); g.setColour (Colours::white.withAlpha (0.3f)); g.drawRoundedRectangle (r, 4, 1); }
        void mouseUp (const MouseEvent&) override
        {
            auto sel = std::make_unique<Picker> (item, onPick);
            sel->setSize (300, 300);
            CallOutBox::launchAsynchronously (std::move (sel), getScreenBounds(), nullptr);
        }
        struct Picker : public ColourSelector, private ChangeListener
        {
            Picker (Look::Item i, std::function<void()> cb) : ColourSelector (ColourSelector::showColourAtTop | ColourSelector::showSliders | ColourSelector::showColourspace), it (i), done (std::move (cb))
            { setCurrentColour (Look::get().*it.c); addChangeListener (this); }
            ~Picker() override { removeChangeListener (this); }
            void changeListenerCallback (ChangeBroadcaster*) override { Look::get().*it.c = getCurrentColour(); if (done) done(); }
            Look::Item it; std::function<void()> done;
        };
    };
    OwnedArray<Swatch> sw;
    Slider size; Word reset;
    Rectangle<int> box;
};

//==============================================================================
class OBEditor : public AudioProcessorEditor, private Timer
{
public:
    static constexpr int kW = 1180, kH = 720;
    explicit OBEditor (OBProcessor& p) : AudioProcessorEditor (p), proc (p)
    {
        setLookAndFeel (&lnf);
        addAndMakeVisible (content);
        // header
        for (int z = 0; z < obm::kZones; ++z) {
            zoneKey[z].setButtonText ("ZONE " + String (z + 1)); zoneKey[z].setClickingTogglesState (false);
            zoneKey[z].onClick = [this, z] { editZone (z); };
            content.addAndMakeVisible (zoneKey[z]);
        }
        presets.setTextWhenNothingSelected ("PRESETS");
        for (int i = 0; i < (int) factory().size(); ++i) presets.addItem (factory()[(size_t) i].name, i + 1);
        presets.onChange = [this] { const int i = presets.getSelectedItemIndex(); presets.setSelectedId (0, dontSendNotification); if (i >= 0) proc.loadFactory (i, proc.editZone); };
        presets.setTooltip ("Load a sound into the zone you are editing");
        content.addAndMakeVisible (presets);
        settingsKey.setButtonText ("SETTINGS"); settingsKey.onClick = [this] { showSettings (! settings.isVisible()); };
        content.addAndMakeVisible (settingsKey);
        for (auto* b : { &zoomOut, &zoomIn, &zoomPct }) content.addAndMakeVisible (*b);
        zoomOut.setButtonText ("-"); zoomIn.setButtonText ("+");
        zoomOut.onClick = [this] { setScale (scale - 0.1f); }; zoomIn.onClick = [this] { setScale (scale + 0.1f); };
        zoomPct.onClick = [this] { PopupMenu m; for (int pc : { 70, 80, 90, 100, 110, 125, 150, 175, 200 }) m.addItem (pc, String (pc) + "%", true, (int) std::round (scale * 100) == pc);
                                   m.showMenuAsync (PopupMenu::Options().withTargetComponent (&zoomPct), [this] (int r) { if (r > 0) setScale (r / 100.0f); }); };

        // patch controls
        const char* rng[5] = { "32", "16", "8", "4", "2" };
        for (int o = 0; o < 3; ++o) {
            std::vector<Mark> rm; for (int i = 0; i < 5; ++i) rm.push_back ({ i / 4.0f, rng[i] });
            knob (oRange[o], "RANGE", rm);
            std::vector<Mark> tm;
            if (o == 0) tm = { { 0.0f, "-1" }, { 0.25f, "" }, { 0.5f, "0" }, { 0.75f, "" }, { 1.0f, "+1" } };
            else for (int s = -7; s <= 7; ++s) tm.push_back ({ (s + 7) / 14.0f, s == -7 || s == -3 || s == 0 || s == 3 || s == 7 ? (s > 0 ? "+" : "") + String (s) : String() });
            knob (oTune[o], o == 0 ? "TUNE" : "FREQUENCY", tm);
            std::vector<Mark> pm; for (int i = 0; i <= 9; ++i) pm.push_back ({ i / 9.0f, i % 3 == 0 ? String (5 + i * 10) : String() });
            knob (oPw[o], "PULSE WIDTH", pm);
            knob (oLvl[o], "LEVEL", zeroTen());
            for (auto* b : { &oSaw[o], &oTri[o], &oPul[o] }) content.addAndMakeVisible (*b);
            oSaw[o].setButtonText ("SAW"); oTri[o].setButtonText ("TRI"); oPul[o].setButtonText ("PULSE");
        }
        sync.setButtonText ("SYNC 2>1"); o3kb.setButtonText ("KB CONTROL"); o3lo.setButtonText ("LO");
        sync.setTooltip ("Osc 2 synced to osc 1"); o3kb.setTooltip ("Osc 3 follows the keyboard"); o3lo.setTooltip ("Osc 3 as a slow modulator");
        for (auto* b : { &sync, &o3kb, &o3lo, &pink, &glon, &oscmod, &filtmod }) content.addAndMakeVisible (*b);
        pink.setButtonText ("PINK"); glon.setButtonText ("GLIDE ON"); oscmod.setButtonText ("OSC MOD"); filtmod.setButtonText ("FILTER MOD");
        knob (noise, "NOISE", zeroTen());
        for (int m = 0; m < obm::kModes; ++m) mode.addItem (obm::modeName (m), m + 1);
        mode.setTooltip ("Matrix-12 filter mode"); content.addAndMakeVisible (mode);
        knob (cut, "CUTOFF", zeroTen()); knob (emph, "EMPHASIS", zeroTen()); knob (contour, "CONTOUR", zeroTen());
        knob (ktrk, "KB TRACK", zeroTen());
        const char* adsr[4] = { "ATTACK", "DECAY", "SUSTAIN", "RELEASE" };
        for (int i = 0; i < 4; ++i) { knob (fEnv[i], adsr[i], zeroTen()); knob (aEnv[i], adsr[i], zeroTen()); }
        knob (glide, "GLIDE", zeroTen());
        knob (modmix, "MOD MIX", { { 0.0f, "OSC3" }, { 0.2f, "" }, { 0.4f, "" }, { 0.6f, "" }, { 0.8f, "" }, { 1.0f, "NOISE" } });
        knob (modamt, "MOD AMOUNT", zeroTen());
        knob (vel, "VELOCITY", zeroTen()); knob (vol, "VOLUME", zeroTen());
        std::vector<Mark> bm; for (int s = 1; s <= 12; ++s) bm.push_back ({ (s - 1) / 11.0f, s == 1 || s == 2 || s == 5 || s == 7 || s == 12 ? String (s) : String() });
        knob (bend, "BEND RANGE", bm); knob (drift, "DRIFT", zeroTen());
        knob (master, "MASTER", { { 0.0f, "-24" }, { 0.2f, "-18" }, { 0.4f, "-12" }, { 0.6f, "-6" }, { 0.8f, "0" }, { 1.0f, "+6" } });
        masterAtt = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "master", master);

        // zones
        for (int z = 0; z < obm::kZones; ++z) {
            zOn[z].setButtonText ("ON"); content.addAndMakeVisible (zOn[z]);
            zOnAtt[z] = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, zp (z, "on"), zOn[z]);
            zCh[z].addItem ("OMNI", 1); for (int c = 1; c <= 16; ++c) zCh[z].addItem ("CH " + String (c), c + 1);
            content.addAndMakeVisible (zCh[z]); zChAtt[z] = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, zp (z, "ch"), zCh[z]);
            for (int a = 0; a < obm::kNumAssign; ++a) zAs[z].addItem (obm::assignName (a), a + 1);
            content.addAndMakeVisible (zAs[z]); zAsAtt[z] = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, zp (z, "assign"), zAs[z]);
            content.addAndMakeVisible (zLo[z]); content.addAndMakeVisible (zHi[z]);
            zLoAtt[z] = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, zp (z, "lo"), zLo[z]);
            zHiAtt[z] = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, zp (z, "hi"), zHi[z]);
        }
        for (int v = 0; v < obm::kVoices; ++v) {
            for (int z = 1; z <= obm::kZones; ++z) vZone[v].addItem ("ZONE " + String (z), z);
            content.addAndMakeVisible (vZone[v]); vZoneAtt[v] = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, vp (v, "zone"), vZone[v]);
            knob (vPan[v], "VOICE " + String (v + 1), { { 0.0f, "L" }, { 0.25f, "" }, { 0.5f, "C" }, { 0.75f, "" }, { 1.0f, "R" } });
            vPanAtt[v] = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, vp (v, "pan"), vPan[v]);
        }

        addChildComponent (settings);
        settings.onClose = [this] { showSettings (false); };
        settings.onChange = [this] { lnf.refresh(); repaintAll(); };
        tooltips = std::make_unique<TooltipWindow> (this, 700);

        attachZone();
        setResizable (true, true);
        scale = 1.0f;
        if (auto* c = getConstrainer()) { c->setFixedAspectRatio ((double) kW / kH); c->setSizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2); }
        setSize (kW, kH);
        startTimerHz (30);
    }
    ~OBEditor() override { patchAtt.clear(); btnAtt.clear(); boxAtt.clear(); setLookAndFeel (nullptr); }

    void paint (Graphics& g) override { g.fillAll (Look::get().panel); }
    void resized() override
    {
        scale = (float) getWidth() / kW;
        content.setBounds (0, 0, kW, kH); content.setTransform (AffineTransform::scale (scale));
        zoomPct.setButtonText (String ((int) std::round (scale * 100)) + "%");
        settings.setBounds (getLocalBounds());
        layout();
    }

private:
    // the panel's drawing (sections, titles) lives in this component, so the whole panel scales as one
    struct Content : public Component
    {
        std::vector<std::pair<String, Rectangle<int>>> sections, labels;
        void paint (Graphics& g) override
        {
            const auto& L = Look::get();
            g.fillAll (L.panel);
            g.setColour (L.text); g.setFont (uiFont (30.0f, 2)); g.drawText ("OBM-8", 20, 10, 140, 36, Justification::left);
            g.setColour (L.dim); g.setFont (uiFont (10.5f, 1));
            g.drawText ("8 VOICE MULTI-TIMBRAL  -  OBERHEIM MATRIX-12 VOICES", 160, 22, 360, 14, Justification::left);
            for (auto& s : sections) {
                g.setColour (L.section); g.fillRoundedRectangle (s.second.toFloat(), 6);
                g.setColour (L.text); g.setFont (uiFont (12.0f, 2));
                g.drawText (s.first, s.second.getX() + 10, s.second.getY() + 6, s.second.getWidth() - 20, 14, Justification::left);
            }
            g.setColour (L.dim); g.setFont (uiFont (10.5f, 2));
            for (auto& l : labels) g.drawFittedText (l.first, l.second, Justification::centred, 2);
        }
    } content;

    void knob (Knob& k, const String& name, std::vector<Mark> m) { k.name = name; k.marks = std::move (m); content.addAndMakeVisible (k); }

    // the knobs and switches of the zone being edited
    void attachZone()
    {
        patchAtt.clear(); btnAtt.clear(); boxAtt.clear();
        const int z = proc.editZone;
        auto a = [&] (Slider& s, const String& id) { patchAtt.push_back (std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, zp (z, id.toRawUTF8()), s)); };
        auto b = [&] (Button& s, const String& id) { s.setClickingTogglesState (true); btnAtt.push_back (std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, zp (z, id.toRawUTF8()), s)); };
        for (int o = 0; o < 3; ++o) {
            const String O = "osc" + String (o + 1);
            a (oRange[o], O + "rng"); a (oTune[o], O + "tune"); a (oPw[o], O + "pw"); a (oLvl[o], O + "lvl");
            b (oSaw[o], O + "saw"); b (oTri[o], O + "tri"); b (oPul[o], O + "pul");
        }
        b (sync, "sync"); b (o3kb, "o3kb"); b (o3lo, "o3lo"); b (pink, "pink"); b (glon, "glon"); b (oscmod, "oscmod"); b (filtmod, "filtmod");
        a (noise, "noise"); a (cut, "cut"); a (emph, "emph"); a (contour, "contour"); a (ktrk, "ktrk");
        const char* fe[4] = { "fa", "fd", "fs", "fr" }; const char* ae[4] = { "aa", "ad", "as", "ar" };
        for (int i = 0; i < 4; ++i) { a (fEnv[i], fe[i]); a (aEnv[i], ae[i]); }
        a (glide, "glide"); a (modmix, "modmix"); a (modamt, "modamt"); a (vel, "vel"); a (vol, "vol"); a (bend, "bend"); a (drift, "drift");
        boxAtt.push_back (std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, zp (z, "mode"), mode));
        for (int i = 0; i < obm::kZones; ++i) zoneKey[i].setToggleState (i == z, dontSendNotification);
        content.repaint();
    }
    void editZone (int z) { proc.editZone = z; attachZone(); }

    void layout()
    {
        auto& S = content.sections; S.clear(); auto& Lb = content.labels; Lb.clear();
        const int pad = 10, R = 107, head = 24;
        // header
        int x = 524;
        for (int z = 0; z < obm::kZones; ++z) { zoneKey[z].setBounds (x, 16, 58, 24); x += 58; }
        presets.setBounds (x + 8, 16, 122, 24);
        zoomOut.setBounds (kW - 180, 16, 20, 24); zoomPct.setBounds (kW - 160, 16, 44, 24); zoomIn.setBounds (kW - 116, 16, 20, 24);
        settingsKey.setBounds (kW - 92, 16, 82, 24);

        const int top = 52;
        // OSCILLATORS: a row per oscillator (range, frequency, pulse width, level, waves)
        Rectangle<int> osc (pad, top, 556, 3 * R + head + 4); S.push_back ({ "OSCILLATORS  -  MIXER", osc });
        const int cw = 92;
        for (int o = 0; o < 3; ++o) {
            const int y = top + head + o * R;
            Knob* ks[4] = { &oRange[o], &oTune[o], &oPw[o], &oLvl[o] };
            for (int i = 0; i < 4; ++i) ks[i]->setBounds (osc.getX() + 4 + i * cw, y, cw, R);
            const int bx = osc.getX() + 4 + 4 * cw + 8;
            Lb.push_back ({ "OSC " + String (o + 1), { bx, y + 6, 150, 14 } });
            oSaw[o].setBounds (bx, y + 26, 46, 22); oTri[o].setBounds (bx + 48, y + 26, 42, 22); oPul[o].setBounds (bx + 92, y + 26, 56, 22);
            if (o == 1) sync.setBounds (bx + 35, y + 58, 80, 22);
            if (o == 2) { o3kb.setBounds (bx + 4, y + 58, 96, 22); o3lo.setBounds (bx + 104, y + 58, 40, 22); }
        }
        // FILTER and the two CONTOURS: three rows, same height as the oscillator rows
        Rectangle<int> fl (osc.getRight() + pad, top, kW - osc.getRight() - 2 * pad, 3 * R + head + 4); S.push_back ({ "FILTER  -  CONTOURS", fl });
        const int fw = (fl.getWidth() - 8) / 6;
        auto cell = [&] (int c, int r) { return Rectangle<int> (fl.getX() + 4 + c * fw, top + head + r * R, fw, R); };
        Lb.push_back ({ "MODE", cell (0, 0).withHeight (40).translated (0, 18) });
        mode.setBounds (cell (0, 0).getCentreX() - 40, cell (0, 0).getY() + 44, 80, 24);
        Knob* f1[4] = { &cut, &emph, &contour, &ktrk };
        for (int i = 0; i < 4; ++i) f1[i]->setBounds (cell (i + 1, 0));
        drift.setBounds (cell (5, 0));
        Lb.push_back ({ "FILTER CONTOUR", cell (0, 1).reduced (6, 30) });
        Lb.push_back ({ "LOUDNESS CONTOUR", cell (0, 2).reduced (6, 30) });
        for (int i = 0; i < 4; ++i) { fEnv[i].setBounds (cell (i + 1, 1)); aEnv[i].setBounds (cell (i + 1, 2)); }
        vel.setBounds (cell (5, 1)); vol.setBounds (cell (5, 2));
        // MODULATION and OUTPUT
        Rectangle<int> mod (pad, osc.getBottom() + pad, kW - 2 * pad, R + head + 2); S.push_back ({ "MODULATION  -  OUTPUT", mod });
        // knob columns and narrower switch columns, spread over the whole width
        const int bwid = 96, kwid = (mod.getWidth() - 8 - 3 * bwid) / 6, my = mod.getY() + head - 2;
        int mx = mod.getX() + 4;
        auto kc = [&] (Knob& k) { k.setBounds (mx, my, kwid, R); mx += kwid; };
        auto bc = [&] (Button& a, Button* b) { const int cx = mx + bwid / 2; if (b) { a.setBounds (cx - 45, my + 28, 90, 22); b->setBounds (cx - 45, my + 58, 90, 22); } else a.setBounds (cx - 45, my + 43, 90, 22); mx += bwid; };
        kc (modmix); kc (modamt); bc (oscmod, &filtmod); kc (glide); bc (glon, nullptr); kc (noise); bc (pink, nullptr); kc (bend); kc (master);
        // ZONES and VOICES
        Rectangle<int> zr (pad, mod.getBottom() + pad, 556, kH - mod.getBottom() - 2 * pad); S.push_back ({ "ZONES", zr });
        const int zw = (zr.getWidth() - 16) / 6;
        for (int z = 0; z < obm::kZones; ++z) {
            const int zx = zr.getX() + 8 + z * zw, y = zr.getY() + 24;
            Lb.push_back ({ String (z + 1), { zx, y, zw, 12 } });
            zOn[z].setBounds (zx + zw / 2 - 20, y + 14, 40, 20);
            zCh[z].setBounds (zx + 4, y + 38, zw - 8, 22);
            zLo[z].setBounds (zx + 4, y + 64, (zw - 12) / 2, 22); zHi[z].setBounds (zx + 8 + (zw - 12) / 2, y + 64, (zw - 12) / 2, 22);
            zAs[z].setBounds (zx + 4, y + 90, zw - 8, 22);
        }
        Rectangle<int> vr (zr.getRight() + pad, zr.getY(), kW - zr.getRight() - 2 * pad, zr.getHeight()); S.push_back ({ "VOICES  -  ZONE AND PAN", vr });
        const int vw = (vr.getWidth() - 8) / obm::kVoices;
        for (int v = 0; v < obm::kVoices; ++v) {
            const int vx = vr.getX() + 4 + v * vw;
            vZone[v].setBounds (vx + 3, vr.getY() + 24, vw - 6, 22);
            vPan[v].setBounds (vx, vr.getY() + 48, vw, vr.getHeight() - 50);
            vPan[v].led = &lights[v];
        }
        // one size for every main knob, one for the pan knobs
        std::vector<Knob*> all { &cut, &emph, &contour, &ktrk, &noise, &glide, &vel, &modmix, &modamt, &bend, &drift, &vol, &master };
        for (int o = 0; o < 3; ++o) for (auto* k : { &oRange[o], &oTune[o], &oPw[o], &oLvl[o] }) all.push_back (k);
        for (int i = 0; i < 4; ++i) { all.push_back (&fEnv[i]); all.push_back (&aEnv[i]); }
        equalise (all);
        std::vector<Knob*> pans; for (auto& k : vPan) pans.push_back (&k);
        equalise (pans);
        content.repaint();
    }
    static void equalise (const std::vector<Knob*>& ks)
    {
        float D = 1e9f; for (auto* k : ks) { k->forceD = 0; D = jmin (D, k->naturalD()); }
        for (auto* k : ks) { k->forceD = D; k->repaint(); }
    }

    void showSettings (bool on) { settings.setVisible (on); settingsKey.setToggleState (on, dontSendNotification); if (on) { settings.refresh(); settings.toFront (true); } }
    void repaintAll() { layout(); content.repaint(); for (auto* c : content.getChildren()) c->repaint(); repaint(); }
    void setScale (float s) { s = jlimit (0.6f, 2.0f, std::round (s * 10.0f) / 10.0f); setSize ((int) std::round (kW * s), (int) std::round (kH * s)); }
    void timerCallback() override
    {
        if (proc.editZone != shownZone) { shownZone = proc.editZone; attachZone(); }
        bool any = false;
        for (int v = 0; v < obm::kVoices; ++v) { const float a = proc.activity[v].load(); if (std::abs (a - lights[v]) > 0.01f) { lights[v] = a; any = true; } }
        if (any) for (auto& k : vPan) k.repaint();
    }

    OBProcessor& proc;
    BoxLnF lnf;
    Word zoneKey[obm::kZones], settingsKey, zoomOut, zoomIn, zoomPct;
    Box presets, mode;
    Knob oRange[3], oTune[3], oPw[3], oLvl[3], noise, cut, emph, contour, ktrk, fEnv[4], aEnv[4], glide, modmix, modamt, vel, vol, bend, drift, master, vPan[obm::kVoices];
    Word oSaw[3], oTri[3], oPul[3], sync, o3kb, o3lo, pink, glon, oscmod, filtmod;
    Word zOn[obm::kZones]; Box zCh[obm::kZones], zAs[obm::kZones], vZone[obm::kVoices]; KeyBox zLo[obm::kZones], zHi[obm::kZones];
    std::vector<std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment>> patchAtt;
    std::vector<std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment>> btnAtt;
    std::vector<std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment>> boxAtt;
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> zOnAtt[obm::kZones];
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> zChAtt[obm::kZones], zAsAtt[obm::kZones], vZoneAtt[obm::kVoices];
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> zLoAtt[obm::kZones], zHiAtt[obm::kZones], vPanAtt[obm::kVoices], masterAtt;
    SettingsPage settings;
    std::unique_ptr<TooltipWindow> tooltips;
    Rectangle<int> fEnvLabel, zoneHead;
    float scale = 1.0f, lights[obm::kVoices] {};
    int shownZone = 0;
};

AudioProcessorEditor* OBProcessor::createEditor() { return new OBEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new OBProcessor(); }
