// 1081+ — 1081 channel amplifier, 2254 / VCA / 88R compressor and 88R gate, arrangeable left to right.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "N1081Engine.h"
#include "N1081Oversampler.h"
#include "FlexFonts.h"
#include "Engine.h"            // PlateVerb's compressor (pv::Compressor), unchanged — "Velvet" here

using namespace juce;

namespace ids {
    static const char* line = "line";   static const char* out = "output";  static const char* inGain = "ingain";
    static const char* hpf = "hpf";     static const char* lpf = "lpf";
    static const char* eqIn = "eqin";   static const char* phase = "phase";  static const char* chMode = "chmode";
    static const char* freq[4] = { "lf_freq", "lmf_freq", "hmf_freq", "hf_freq" };
    static const char* gain[4] = { "lf_gain", "lmf_gain", "hmf_gain", "hf_gain" };
    static const char* alt [4] = { "lf_peak", "lmf_hiq", "hmf_hiq", "hf_peak" };
    static const char* q   [4] = { "lf_q", "lmf_q", "hmf_q", "hf_q" };
    static const char* order = "order";
    static const char* cModel = "cmp_model"; static const char* cIn = "cmp_in"; static const char* cDrive = "cmp_drive";
    static const char* cMix = "cmp_mix"; static const char* cSc = "cmp_schpf";
    static const char* kThr = "c_thr"; static const char* kRatio = "c_ratio"; static const char* kRec = "c_rec";
    static const char* kGain = "c_gain"; static const char* kFast = "c_fast"; static const char* kComp = "c_comp";
    static const char* kAtk = "c_atk"; static const char* pWarm = "p_warm";
    static const char* kLim = "c_lim"; static const char* kLimLvl = "c_limlvl"; static const char* kLimRec = "c_limrec";
    static const char* pThr = "p_thr"; static const char* pRatio = "p_ratio"; static const char* pAtk = "p_atk";
    static const char* pRel = "p_rel"; static const char* pMk = "p_makeup"; static const char* pTone = "p_tone";
    static const char* gIn = "g_in"; static const char* gThr = "g_thr"; static const char* gRange = "g_range";
    static const char* gRel = "g_rel"; static const char* gFast = "g_fast"; static const char* gHyst = "g_hyst"; static const char* gPad = "g_pad";
    static const char* rThr = "r_thr"; static const char* rPad = "r_pad"; static const char* rRatio = "r_ratio"; static const char* rFast = "r_fast";
    static const char* rAtk = "r_atk"; static const char* rRel = "r_rel"; static const char* rAuto = "r_auto"; static const char* rGain = "r_gain";
    static const char* os = "os"; static const char* osFilt = "osfilt";
}

// module order: left to right on screen = signal order
enum Module { ModEq = 0, ModComp = 1, ModGate = 2 };
static const int kPerms[6][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };
static int permIndex (const int o[3]) { for (int i = 0; i < 6; ++i) if (kPerms[i][0] == o[0] && kPerms[i][1] == o[1] && kPerms[i][2] == o[2]) return i; return 4; }

static String hz (double f) { return f >= 1000 ? String (f / 1000.0, f < 10000 && std::fmod (f, 1000.0) != 0 ? 1 : 0) + "k" : String ((int) f); }
static StringArray freqNames (const double* t, int n) { StringArray a; for (int i = 0; i < n; ++i) a.add (hz (t[i])); return a; }
static String signedDb (double v, int dec = 0) { return (v > 0.04 ? "+" : "") + String (v, dec); }
// times in ms and s, rounded so they read at a glance: 0.25 ms, 5.0 ms, 35 ms, 1.50 s
static String timeText (double ms) { return ms < 1 ? String (ms, 2) + " ms" : ms < 10 ? String (ms, 1) + " ms" : ms < 1000 ? String ((int) std::round (ms)) + " ms" : String (ms / 1000.0, ms < 10000 ? 2 : 1) + " s"; }

static AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    auto choice = [&] (const char* id, const String& name, const StringArray& items, int def, bool automatable = true) {
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def, AudioParameterChoiceAttributes().withAutomatable (automatable)));
    };
    auto flt = [&] (const char* id, const String& name, NormalisableRange<float> r, float def, const String& unit, int dec) {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
                   AudioParameterFloatAttributes().withLabel (unit).withStringFromValueFunction ([dec] (float v, int) { return String (v, dec); })));
    };
    auto skewed = [] (float lo, float hi, float centre) { NormalisableRange<float> r (lo, hi, 0.f); r.setSkewForCentre (centre); return r; };
    auto bln = [&] (const char* id, const String& name, bool def) { l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };

    // INPUT: the 1081 line amplifier's gain (modelled stage), now continuous -24 ... +24 dB; the old stepped line gain is folded in on load
    flt (ids::inGain, "1081 Input", NormalisableRange<float> (-24.f, 24.f, 0.f), 0.f, "dB", 1);
    StringArray lineNames; for (int i = 0; i < n1081::kLineGainSteps; ++i) lineNames.add (signedDb (n1081::lineGainDb (i)) + " dB");
    choice (ids::line, "Line Gain", lineNames, 3);
    StringArray hp { "Off" }; hp.addArray (freqNames (n1081::kHpfFreqs, 5));
    StringArray lp { "Off" }; lp.addArray (freqNames (n1081::kLpfFreqs, 5));
    choice (ids::hpf, "High Pass", hp, 0);
    choice (ids::lpf, "Low Pass", lp, 0);
    const double* tabs[4] = { n1081::kLfFreqs, n1081::kLmfFreqs, n1081::kHmfFreqs, n1081::kHfFreqs };
    const int counts[4] = { 5, 10, 10, 5 }, defs[4] = { 2, 4, 5, 3 };
    const char* names[4] = { "LF", "Low Mid", "High Mid", "HF" };
    const char* altNames[4] = { "LF Peak", "Low Mid Hi-Q", "High Mid Hi-Q", "HF Peak" };
    for (int b = 0; b < 4; ++b) {
        choice (ids::freq[b], String (names[b]) + " Freq", freqNames (tabs[b], counts[b]), defs[b]);
        flt (ids::gain[b], String (names[b]) + " Gain", NormalisableRange<float> (-18.f, 18.f, 0.f), 0.f, "dB", 1);
        bln (ids::alt[b], altNames[b], false);
        flt (ids::q[b], String (names[b]) + " Q", skewed (0.25f, 4.f, 1.f), 1.f, "x", 2);
    }
    bln (ids::eqIn, "EQ In", true);
    bln (ids::phase, "Phase", false);
    choice (ids::chMode, "Channel Mode", { "Stereo", "Left", "Right", "Mid", "Side" }, 0);     // what the whole strip works on
    flt (ids::out, "1081 Output", NormalisableRange<float> (-24.f, 24.f, 0.f), 0.f, "dB", 1);
    choice (ids::order, "Module Order", { "EQ > Comp > Gate", "EQ > Gate > Comp", "Comp > EQ > Gate",
                                          "Comp > Gate > EQ", "Gate > EQ > Comp", "Gate > Comp > EQ" }, 1);

    // compressor
    choice (ids::cModel, "Comp Type", { "2254", "VCA", "88R" }, 0);          // old FET / Opto sessions (index 2 / 3) open on the 88R
    bln (ids::cIn, "Comp In", false);
    flt (ids::cDrive, "Comp Input", NormalisableRange<float> (-24.f, 24.f, 0.f), 0.f, "dB", 1);     // clean gain into the compressor
    flt (ids::cMix, "Comp Mix", NormalisableRange<float> (0.f, 100.f, 0.f), 100.f, "%", 0);
    StringArray sc { "Off" }; for (int i = 1; i < 7; ++i) sc.add (String ((int) n1081::kScHpf[i]) + " Hz");
    choice (ids::cSc, "Comp SC HPF", sc, 0);
    StringArray thr; for (int i = 0; i < 16; ++i) thr.add (signedDb (n1081::compThrDbu (i)) + " dBu");
    choice (ids::kThr, "2254 Threshold", thr, 8);
    choice (ids::kRatio, "2254 Ratio", { "1.5:1", "2:1", "3:1", "4:1", "6:1" }, 2);
    choice (ids::kRec, "2254 Release", { "400 ms", "800 ms", "1.5 s", "Auto" }, 1);
    StringArray mk; for (int i = 0; i < 11; ++i) mk.add (signedDb (n1081::compGainDb (i)) + " dB");
    choice (ids::kGain, "2254 Makeup Gain", mk, 0);
    flt (ids::kAtk, "2254 Attack", skewed (0.5f, 50.f, 5.f), 5.f, "ms", 1);
    bln (ids::kFast, "2254 Fast Attack", false);
    bln (ids::kComp, "2254 Compress", true);
    bln (ids::kLim, "2254 Limit", false);
    StringArray ll; for (int i = 0; i < 9; ++i) ll.add (signedDb (n1081::limThrDbu (i)) + " dBu");
    choice (ids::kLimLvl, "2254 Limit Level", ll, 4);
    choice (ids::kLimRec, "2254 Limit Recovery", { "100 ms", "200 ms", "800 ms", "Auto" }, 1);
    // Velvet = PlateVerb's compressor: same ranges and feel as in PlateVerb (threshold linear -80 ... 0 dB)
    flt (ids::pThr, "Velvet Threshold", NormalisableRange<float> (-80.f, 0.f, 0.f), -30.f, "dB", 1);
    flt (ids::pRatio, "Velvet Ratio", skewed (1.f, 20.f, 4.f), 4.f, ":1", 1);
    flt (ids::pAtk, "Velvet Attack", skewed (0.02f, 300.f, 10.f), 10.f, "ms", 2);
    flt (ids::pRel, "Velvet Release", skewed (20.f, 10000.f, 500.f), 300.f, "ms", 0);
    flt (ids::pMk, "VCA Output", NormalisableRange<float> (-24.f, 24.f, 0.f), 0.f, "dB", 1);   // clean
    choice (ids::pTone, "VCA Vintage", { "Clean", "Vintage" }, 0);
    choice (ids::pWarm, "VCA Vintage Amount", { "25%", "50%", "75%", "100%", "125%", "150%", "200%" }, 3);
    // 88R: the Neve 88R channel compressor's controls and ranges
    flt (ids::rThr, "88R Threshold", NormalisableRange<float> (-10.f, 20.f, 0.f), 0.f, "dBu", 1);
    bln (ids::rPad, "88R Threshold -20 dB", false);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::rRatio, 1 }, "88R Ratio", skewed (1.f, 30.f, 4.f), 4.f,
               AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return v >= 29.95f ? String ("inf") : String (v, 1) + ":1"; })));
    bln (ids::rFast, "88R Fast Attack", false);
    flt (ids::rAtk, "88R Attack", NormalisableRange<float> (3.f, 7.f, 0.f), 5.f, "ms", 1);
    flt (ids::rRel, "88R Release", skewed (30.f, 3000.f, 200.f), 300.f, "ms", 0);
    bln (ids::rAuto, "88R Auto Release", false);
    flt (ids::rGain, "88R Makeup Gain", NormalisableRange<float> (0.f, 30.f, 0.f), 0.f, "dB", 1);

    // gate
    bln (ids::gIn, "Gate In", false);
    // gate / expander after the Neve 88R: threshold -25 ... +15 dBu (-40 dB switch), range 0 ... 60 dB, attack 500 us (FAST 50 us),
    // release 10 ms ... 3 s, hysteresis 0 ... 25 dB (fully down = 1:2 expander)
    flt (ids::gThr, "Gate Threshold", NormalisableRange<float> (-25.f, 15.f, 0.f), 8.f, "dBu", 1);
    bln (ids::gPad, "Gate Threshold -40 dB", true);
    flt (ids::gRange, "Gate Range", NormalisableRange<float> (0.f, 60.f, 0.f), 40.f, "dB", 1);
    bln (ids::gFast, "Gate Fast Attack", false);
    flt (ids::gRel, "Gate Release", skewed (10.f, 3000.f, 150.f), 150.f, "ms", 0);
    flt (ids::gHyst, "Gate Hysteresis", NormalisableRange<float> (0.f, 25.f, 0.f), 3.f, "dB", 1);

    // settings (not automatable)
    choice (ids::os, "Oversampling", { "Auto", "Off", "2x", "4x", "6x", "8x" }, 0, false);
    choice (ids::osFilt, "Oversampling Filter", { "Low latency", "Linear phase" }, 0, false);
    return l;
}

//==============================================================================
class N1081Processor : public AudioProcessor
{
public:
    N1081Processor()
        : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                                           .withOutput ("Output", AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "N1081", makeLayout())
    {
        auto p = [this] (const char* id) { return apvts.getRawParameterValue (id); };
        pLine = p (ids::line); pOut = p (ids::out); pIn = p (ids::inGain); pHpf = p (ids::hpf); pLpf = p (ids::lpf);
        pEq = p (ids::eqIn); pPhase = p (ids::phase); pOrder = p (ids::order); pMode = p (ids::chMode);
        for (int b = 0; b < 4; ++b) { pFreq[b] = p (ids::freq[b]); pGain[b] = p (ids::gain[b]); pAlt[b] = p (ids::alt[b]); pQ[b] = p (ids::q[b]); }
        cModel = p (ids::cModel); cIn = p (ids::cIn); cDrive = p (ids::cDrive); cMix = p (ids::cMix); cSc = p (ids::cSc);
        kThr = p (ids::kThr); kRatio = p (ids::kRatio); kRec = p (ids::kRec); kGain = p (ids::kGain); kFast = p (ids::kFast);
        kAtk = p (ids::kAtk); qWarm = p (ids::pWarm); kComp = p (ids::kComp); kLim = p (ids::kLim); kLimLvl = p (ids::kLimLvl); kLimRec = p (ids::kLimRec);
        qThr = p (ids::pThr); qRatio = p (ids::pRatio); qAtk = p (ids::pAtk); qRel = p (ids::pRel); qMk = p (ids::pMk); qTone = p (ids::pTone);
        gIn = p (ids::gIn); gThr = p (ids::gThr); gRange = p (ids::gRange); gRel = p (ids::gRel); gFast = p (ids::gFast); gHyst = p (ids::gHyst); gPad = p (ids::gPad);
        rThr = p (ids::rThr); rPad = p (ids::rPad); rRatio = p (ids::rRatio); rFast = p (ids::rFast); rAtk = p (ids::rAtk); rRel = p (ids::rRel); rAuto = p (ids::rAuto); rGain = p (ids::rGain);
        pOs = p (ids::os); pOsFilt = p (ids::osFilt);
    }

    const String getName() const override { return "1081+"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    bool supportsDoublePrecisionProcessing() const override { return true; }

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto& o = l.getMainOutputChannelSet();
        return (o == AudioChannelSet::mono() || o == AudioChannelSet::stereo()) && o == l.getMainInputChannelSet();
    }

    std::pair<int, bool> osChoice (double sr) const
    {
        const int sel = (int) pOs->load();
        const bool lin = pOsFilt->load() > 0.5f;
        switch (sel) {
            case 1: return { 1, false };
            case 2: return { 2, lin };
            case 3: return { 4, lin };
            case 4: return { 6, true };            // 6x exists only as linear phase
            case 5: return { 8, lin };
            default: return { sr >= 88000.0 ? 2 : 4, lin };
        }
    }

    void prepareToPlay (double sr, int block) override
    {
        baseRate = sr; sampleRateUi = sr;
        maxBlock = jmax (1, block);
        for (int i = 0; i < 3; ++i) {
            iir[i] = std::make_unique<dsp::Oversampling<double>> ((size_t) 2, (size_t) (i + 1),
                         dsp::Oversampling<double>::filterHalfBandPolyphaseIIR, true, false);
            iir[i]->initProcessing ((size_t) maxBlock);
        }
        const int firF[4] = { 2, 4, 6, 8 };
        for (int i = 0; i < 4; ++i) fir[i].prepare (firF[i], maxBlock, 2);
        work.setSize (2, maxBlock);
        curFactor = -1;
        applyOsSetting (true);
        lineSm.reset (sr, 0.03); lineSm.setCurrentAndTargetValue ((float) Decibels::decibelsToGain (n1081::lineGainDb ((int) pLine->load())));
        outSm.reset (sr, 0.03);  outSm.setCurrentAndTargetValue ((float) Decibels::decibelsToGain (pOut->load()));
        inSm.reset (sr, 0.03);   inSm.setCurrentAndTargetValue ((float) Decibels::decibelsToGain (pIn->load()));
        drvSm.reset (sr, 0.03);  drvSm.setCurrentAndTargetValue ((float) Decibels::decibelsToGain (cDrive->load()));
        vOutSm.reset (sr, 0.03); vOutSm.setCurrentAndTargetValue ((float) Decibels::decibelsToGain (qMk->load()));
    }
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& b, MidiBuffer&) override  { processAny (b); }
    void processBlock (AudioBuffer<double>& b, MidiBuffer&) override { processAny (b); }

    n1081::Params currentParams() const
    {
        n1081::Params p;
        p.lineStep = (int) pLine->load(); p.outputDb = pOut->load();
        p.eqIn = pEq->load() > 0.5f; p.phase = pPhase->load() > 0.5f;
        p.hpf = (int) pHpf->load(); p.lpf = (int) pLpf->load();
        for (int b = 0; b < 4; ++b) {
            p.freqIdx[b] = (int) pFreq[b]->load(); p.gainDb[b] = pGain[b]->load(); p.alt[b] = pAlt[b]->load() > 0.5f; p.qMul[b] = pQ[b]->load();
        }
        return p;
    }
    void currentOrder (int o[3]) const { const int i = jlimit (0, 5, (int) pOrder->load()); for (int k = 0; k < 3; ++k) o[k] = kPerms[i][k]; }

    bool hasEditor() const override { return true; }
    AudioProcessorEditor* createEditor() override;

    void getStateInformation (MemoryBlock& d) override
    {
        auto st = apvts.copyState();
        st.setProperty ("uiScale", uiScale, nullptr);
        st.setProperty ("inputV2", true, nullptr);
        st.setProperty ("compOpen", compOpen, nullptr);
        st.setProperty ("gateOpen", gateOpen, nullptr);
        st.setProperty ("vuMode", vuMode, nullptr);
        st.setProperty ("compactEq", compactEq, nullptr);
        for (int b = 0; b < 4; ++b) {
            st.setProperty ("qOpen" + String (b), qOpen[b], nullptr);
            st.setProperty ("qLast" + String (b), qLast[b], nullptr);
        }
        if (auto x = st.createXml()) copyXmlToBinary (*x, d);
    }
    void setStateInformation (const void* d, int size) override
    {
        if (auto x = getXmlFromBinary (d, size)) {
            auto st = ValueTree::fromXml (*x);
            if (st.hasType (apvts.state.getType())) {
                uiScale = (float) (double) st.getProperty ("uiScale", 1.0);
                compOpen = (bool) st.getProperty ("compOpen", false);
                gateOpen = (bool) st.getProperty ("gateOpen", false);
                compOpen = true;                           // the dynamics panel is always shown now
                vuMode = (int) st.getProperty ("vuMode", 2);
                compactEq = (bool) st.getProperty ("compactEq", false);
                for (int b = 0; b < 4; ++b) {
                    qOpen[b] = (bool) st.getProperty ("qOpen" + String (b), false);
                    qLast[b] = (float) (double) st.getProperty ("qLast" + String (b), 1.0);
                }
                for (auto* k : { "uiScale", "compOpen", "gateOpen", "vuMode", "compactEq" }) st.removeProperty (k, nullptr);
                // songs saved before INPUT took over the stepped line gain: fold that gain into INPUT once
                if (! (bool) st.getProperty ("inputV2", false)) {
                    auto prm = [&st] (const char* id) { return st.getChildWithProperty ("id", id); };
                    auto ln = prm (ids::line), ig = prm (ids::inGain);
                    if (ln.isValid()) {
                        const double add = n1081::lineGainDb (jlimit (0, n1081::kLineGainSteps - 1, (int) std::round ((double) ln.getProperty ("value", 3)))) ;
                        if (ig.isValid()) ig.setProperty ("value", jlimit (-24.0, 24.0, (double) ig.getProperty ("value", 0.0) + add), nullptr);
                        ln.setProperty ("value", 3, nullptr);
                    }
                }
                st.removeProperty ("inputV2", nullptr);
                for (int b = 0; b < 4; ++b) { st.removeProperty ("qOpen" + String (b), nullptr); st.removeProperty ("qLast" + String (b), nullptr); }
                apvts.replaceState (st);
                uiStateVersion++;
            }
        }
    }

    AudioProcessorValueTreeState apvts;
    std::atomic<float> eqInMeter { 0 }, eqOutMeter { 0 }, meter { 0 }, vuIn { 0 }, vuOut { 0 }, vuGr { 0 }, gateAtten { 0 };
    std::atomic<int> activeFactor { 1 };
    std::atomic<double> sampleRateUi { 48000 };
    float uiScale = 1.0f; bool compOpen = true /* dynamics panel shown (always) */, gateOpen = false; int vuMode = 2;   // VU: 0 in, 1 out, 2 GR
    bool compactEq = false;                              // settings: concentric EQ / filter knobs (smaller plugin)
    bool qOpen[4] { false, false, false, false };        // Q button turned into a Q knob (right-click / Ctrl+click)
    float qLast[4] { 1, 1, 1, 1 };                       // last user Q of a knob that was closed, brought back on reopen
    bool qBack[4] { false, false, false, false };        // shape button reset the band to the hardware Q: next click brings qLast back
    std::atomic<int> uiStateVersion { 0 };               // bumped when a song is loaded, so an open editor re-reads the above
    static constexpr int kSpecSize = 8192;                  // output for the live spectrum (mono, base rate)
    float spec[kSpecSize] {}; std::atomic<int> specPos { 0 };

private:
    struct PvUnit {
        pv::Compressor c; pv::Biquad sc[2]; float fs = 96000; double scHz = -1;
        double dcX[2] {}, dcY[2] {}, dcR = 0.9999;
        void prepare (double f) { fs = (float) f; c.fs = fs; c.lastFs = -1; c.reset(); for (auto& b : sc) b.reset(); scHz = -1; dcR = std::exp (-2.0 * MathConstants<double>::pi * 10.0 / f); for (int i = 0; i < 2; ++i) dcX[i] = dcY[i] = 0; }
        // VINTAGE: the VCA's warm, slightly asymmetric soft clip; 100 % = the original Vintage setting, more = driven harder
        double warm (int ch, double x, double a)
        {
            const double k = 1.0 + 0.5 * a, b = 0.05 * a, tb = std::tanh (b);
            const double y = (std::tanh (k * x + b) - tb) / (k * (1.0 - tb * tb));
            const double d = y - dcX[ch] + dcR * dcY[ch]; dcX[ch] = y; dcY[ch] = d;
            return d;
        }
    };

    void applyOsSetting (bool force)
    {
        const auto ch0 = osChoice (baseRate);
        const int f = ch0.first; const bool lin = ch0.second;
        if (! force && f == curFactor && lin == curLinear) return;
        curFactor = f; curLinear = lin;
        osRate = baseRate * f;
        for (auto& c : ch) c.prepare (osRate);
        comp.prepare (osRate); c88.prepare (osRate); pv.prepare (osRate); gate.prepare (osRate);
        for (int i = 0; i < 4; ++i) fir[i].reset();
        for (auto& o : iir) if (o) o->reset();
        int lat = 0;
        if (f > 1) lat = lin ? fir[firIndex (f)].latency() : (int) std::round (iir[iirIndex (f)]->getLatencyInSamples());
        setLatencySamples (lat);
        for (int b = 0; b < 4; ++b) { gainSm[b].reset (osRate, 0.03); gainSm[b].setCurrentAndTargetValue (pEq->load() > 0.5f ? pGain[b]->load() : 0.f); }
        lastHpf = lastLpf = -1; for (auto& k : lastKey) k = -1;
        updateCoefs (true);
        activeFactor = f;
    }
    static int firIndex (int f) { return f == 2 ? 0 : f == 4 ? 1 : f == 6 ? 2 : 3; }
    static int iirIndex (int f) { return f == 2 ? 0 : f == 4 ? 1 : 2; }

    template <typename T>
    void processAny (AudioBuffer<T>& whole)
    {
        ScopedNoDenormals nd;
        applyOsSetting (false);
        const int total = whole.getNumSamples();
        for (int start = 0; start < total; start += maxBlock)
            processChunk (whole, start, jmin (maxBlock, total - start));
    }

    template <typename T>
    void processChunk (AudioBuffer<T>& buf, int start, int n)
    {
        const int nCh = jmin (2, buf.getNumChannels());
        for (int c = nCh; c < getTotalNumOutputChannels(); ++c) buf.clear (c, start, n);
        if (nCh == 0) return;

        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c) work.setSample (c, i, (double) buf.getSample (jmin (c, nCh - 1), start + i));

        // per-block targets; gains ramp linearly across the block
        auto ramp = [n] (SmoothedValue<float>& s, float target) { s.setTargetValue (target); const float a = s.getCurrentValue(); s.skip (n); return std::make_pair (a, s.getCurrentValue()); };
        // INPUT and OUTPUT belong to the EQ: with the EQ switched off they are out of the chain (0 dB)
        const bool eqOn = pEq->load() > 0.5f;
        const auto inG  = ramp (inSm,  eqOn ? (float) Decibels::decibelsToGain (pIn->load())  : 1.0f);
        const auto outG = ramp (outSm, eqOn ? (float) Decibels::decibelsToGain (pOut->load()) : 1.0f);
        const auto drv  = ramp (drvSm, (float) Decibels::decibelsToGain (cDrive->load()));
        for (int b = 0; b < 4; ++b) gainSm[b].setTargetValue (pEq->load() > 0.5f ? pGain[b]->load() : 0.f);
        const int hpf = (int) pHpf->load(), lpf = (int) pLpf->load();
        if (hpf != lastHpf || lpf != lastLpf) { for (auto& c : ch) c.setFilters (hpf, lpf); lastHpf = hpf; lastLpf = lpf; }

        const int f = curFactor;
        double* hi[2] {};
        int m = n;
        dsp::AudioBlock<double> wblock (work.getArrayOfWritePointers(), 2, (size_t) n);
        if (f == 1) { hi[0] = work.getWritePointer (0); hi[1] = work.getWritePointer (1); }
        else if (curLinear) {
            auto& o = fir[firIndex (f)];
            for (int c = 0; c < 2; ++c) { o.up (c, work.getReadPointer (c), n); hi[c] = o.channel (c); }
            m = n * f;
        } else {
            auto up = iir[iirIndex (f)]->processSamplesUp (wblock);
            hi[0] = up.getChannelPointer (0); hi[1] = up.getChannelPointer (1);
            m = (int) up.getNumSamples();
        }

        const bool compOn = cIn->load() > 0.5f, gateOn = gIn->load() > 0.5f;
        const int model = (int) cModel->load();
        if (model != lastModel) { comp.reset(); c88.reset(); pv.c.reset(); lastModel = model; }
        const n1081::CompParams2254 kp = params2254();
        const pv::CompParams pp = paramsPv();
        const bool vintageOn = qTone->load() > 0.5f;
        static const double warmTab[7] = { 0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 2.0 };
        const double warmAmt = warmTab[jlimit (0, 6, (int) qWarm->load())];
        const auto vOut = ramp (vOutSm, (float) Decibels::decibelsToGain (qMk->load()));
        const n1081::Comp88Params rp = params88();
        n1081::GateParams gp;
        gp.thrDb = gThr->load() - (gPad->load() > 0.5f ? 40.0 : 0.0) - n1081::kDbuOffset;     // dBu -> dBFS
        gp.rangeDb = gRange->load(); gp.atkMs = gFast->load() > 0.5f ? 0.05 : 0.5;
        gp.holdMs = 0; gp.relMs = gRel->load(); gp.keyHpf = 0;
        gp.hystDb = gHyst->load(); gp.expander = gp.hystDb < 0.1;
        updatePvSc();
        int order[3]; currentOrder (order);
        double sIn = 0, sOut = 0, grMax = 0, gateMax = 0, eqPk = 0, eqOutPk = 0;
        const int mode = jlimit (0, 4, (int) pMode->load());     // 0 stereo, 1 left, 2 right, 3 mid, 4 side

        constexpr int sub = 32;
        for (int s0 = 0; s0 < m; s0 += sub) {
            const int len = jmin (sub, m - s0);
            updateCoefs (false, len);
            for (int i = 0; i < len; ++i) {
                const int k = s0 + i;
                const double t = (double) k / (double) m;
                auto lerp = [t] (const std::pair<float, float>& p) { return (double) p.first + ((double) p.second - (double) p.first) * t; };
                double L = hi[0][k], R = hi[1][k];
                // LEFT / RIGHT / MID / SIDE: only that part goes through the strip, the rest passes untouched
                double keep = 0;
                if (mode != 0) {
                    double a = 0;
                    switch (mode) {
                        case 1: a = L; keep = R; break;
                        case 2: a = R; keep = L; break;
                        case 3: a = 0.5 * (L + R); keep = 0.5 * (L - R); break;
                        default: a = 0.5 * (L - R); keep = 0.5 * (L + R); break;
                    }
                    L = R = a;
                }
                for (int stage = 0; stage < 3; ++stage) {
                    switch (order[stage]) {
                        case ModEq: {                        // 1081: INPUT (line amplifier gain) -> circuit -> OUTPUT, which feeds the next module
                            const double gi = lerp (inG), go = lerp (outG);
                            eqPk = jmax (eqPk, std::abs (L * gi), std::abs (R * gi));   // EQ input meter: after INPUT
                            L = ch[0].process (L, gi, hpf, lpf) * go;
                            R = ch[1].process (R, gi, hpf, lpf) * go;
                            eqOutPk = jmax (eqOutPk, std::abs (L), std::abs (R));      // EQ output meter: after OUTPUT
                        } break;
                        case ModComp: if (compOn) {          // clean input gain into the compressor
                            sIn += L * L + R * R;                // VU IN: what arrives from the DAW or the EQ
                            const double d = lerp (drv); L *= d; R *= d;
                            double gr = 0;
                            if (model == 0) { comp.process (L, R, kp); gr = comp.gr; }
                            else if (model == 2) { c88.process (L, R, rp); gr = c88.gr; }
                            else {
                                const double dL = L, dR = R;
                                float fl = (float) L, fr = (float) R, kl = fl, kr = fr;
                                if (pv.scHz > 0) { kl = pv.sc[0].process (kl); kr = pv.sc[1].process (kr); }
                                pv.c.setTimes (pp.atkMs, pp.relMs);
                                pv.c.process (fl, fr, kl, kr, pp);              // clean VCA (make-up 0, mix 100 %)
                                double wL = fl, wR = fr;
                                if (vintageOn) { wL = pv.warm (0, wL, warmAmt); wR = pv.warm (1, wR, warmAmt); }
                                const double mx = cMix->load() * 0.01, o = lerp (vOut);   // clean output after the mix
                                L = (dL * (1 - mx) + wL * mx) * o; R = (dR * (1 - mx) + wR * mx) * o;
                                gr = pv.c.reductionDb();
                            }
                            grMax = jmax (grMax, gr);
                            sOut += L * L + R * R;
                        } break;
                        case ModGate: if (gateOn) { double a = 0; gate.process (L, R, gp, a); gateMax = jmax (gateMax, a); } break;
                        default: break;
                    }
                }
                switch (mode) {
                    case 1: R = keep; break;
                    case 2: R = L; L = keep; break;
                    case 3: { const double a = L; L = a + keep; R = a - keep; } break;
                    case 4: { const double a = L; L = keep + a; R = keep - a; } break;
                    default: break;
                }
                hi[0][k] = L; hi[1][k] = R;
            }
        }

        if (f > 1) {
            if (curLinear) { auto& o = fir[firIndex (f)]; for (int c = 0; c < 2; ++c) o.down (c, work.getWritePointer (c), n); }
            else iir[iirIndex (f)]->processSamplesDown (wblock);
        }

        const double sign = pPhase->load() > 0.5f ? -1.0 : 1.0;
        float peak = 0;
        int sp = specPos.load();
        for (int i = 0; i < n; ++i) {
            double mono = 0;
            for (int c = 0; c < nCh; ++c) {
                const double v = work.getSample (c, i) * sign;
                buf.setSample (c, start + i, (T) v);
                peak = jmax (peak, (float) std::abs (v));
                mono += v;
            }
            spec[sp] = (float) (mono / nCh); sp = (sp + 1) & (kSpecSize - 1);
        }
        specPos.store (sp);
        meter.store (jmax (peak, meter.load() * 0.85f));
        eqInMeter.store (jmax ((float) eqPk, eqInMeter.load() * 0.85f));
        eqOutMeter.store (jmax ((float) eqOutPk, eqOutMeter.load() * 0.85f));
        vuIn.store (compOn ? (float) std::sqrt (sIn / (2.0 * m)) : 0.f);
        vuOut.store (compOn ? (float) std::sqrt (sOut / (2.0 * m)) : 0.f);
        vuGr.store (compOn ? (float) grMax : 0.f);
        gateAtten.store (gateOn ? (float) gateMax : 0.f);
    }

    n1081::CompParams2254 params2254() const
    {
        n1081::CompParams2254 p;
        p.compOn = kComp->load() > 0.5f; p.limOn = kLim->load() > 0.5f; p.fastAtk = kFast->load() > 0.5f;
        p.thr = (int) kThr->load(); p.ratio = (int) kRatio->load(); p.rec = (int) kRec->load(); p.gain = (int) kGain->load();
        p.lim = (int) kLimLvl->load(); p.limRec = (int) kLimRec->load(); p.scHpf = (int) cSc->load();
        p.mix = cMix->load() * 0.01; p.atkMs = kAtk->load();
        return p;
    }
    n1081::Comp88Params params88() const
    {
        n1081::Comp88Params p;
        p.thrDbu = rThr->load() - (rPad->load() > 0.5f ? 20.0 : 0.0);
        p.ratio = rRatio->load();
        p.fast = rFast->load() > 0.5f;
        p.relMs = rRel->load(); p.autoRel = rAuto->load() > 0.5f;
        p.gainDb = rGain->load(); p.mix = cMix->load() * 0.01; p.scHpf = (int) cSc->load();
        return p;
    }
    pv::CompParams paramsPv() const
    {
        pv::CompParams p; p.on = true; p.duck = false;
        p.type = 0;                                       // the clean VCA (with its Vintage colour)
        p.vintage = false;                                // the warmth is added after it, by the amount chosen
        p.thr = qThr->load(); p.ratio = qRatio->load(); p.atkMs = qAtk->load(); p.relMs = qRel->load();
        p.makeup = 0; p.mix = 1;                          // output and mix are applied after the warmth
        return p;
    }
    void updatePvSc()
    {
        const int s = (int) cSc->load();
        const double hzv = s > 0 ? n1081::kScHpf[s] : 0.0;
        if (hzv != pv.scHz) { pv.scHz = hzv; if (hzv > 0) for (auto& b : pv.sc) b.highpass (pv.fs, (float) hzv, 0.707f); }
    }

    void updateCoefs (bool force, int advance = 0)
    {
        n1081::Params p = currentParams();
        for (int b = 0; b < 4; ++b) {
            if (advance > 0) gainSm[b].skip (advance);
            p.gainDb[b] = gainSm[b].getCurrentValue();
            const double key = p.freqIdx[b] * 2 + (p.alt[b] ? 1 : 0) + 100.0 * p.qMul[b];
            if (force || gainSm[b].isSmoothing() || key != lastKey[b] || std::abs (p.gainDb[b] - lastGain[b]) > 1e-4f) {
                const auto s = n1081::bandSpec (p, b);
                for (auto& c : ch) c.setBand (b, s, true);   // EQ in/out is a smoothed fade of the band gains
                lastKey[b] = key; lastGain[b] = (float) p.gainDb[b];
            }
        }
    }

    std::atomic<float>* pLine {}, * pOut {}, * pIn {}, * pHpf {}, * pLpf {}, * pEq {}, * pPhase {}, * pOrder {}, * pMode {};
    std::atomic<float>* pFreq[4] {}, * pGain[4] {}, * pAlt[4] {}, * pQ[4] {};
    std::atomic<float>* cModel {}, * cIn {}, * cDrive {}, * cMix {}, * cSc {};
    std::atomic<float>* kAtk {}, * qWarm {}, * kThr {}, * kRatio {}, * kRec {}, * kGain {}, * kFast {}, * kComp {}, * kLim {}, * kLimLvl {}, * kLimRec {};
    std::atomic<float>* qThr {}, * qRatio {}, * qAtk {}, * qRel {}, * qMk {}, * qTone {};
    std::atomic<float>* gIn {}, * gThr {}, * gRange {}, * gRel {}, * gFast {}, * gHyst {}, * gPad {};
    std::atomic<float>* rThr {}, * rPad {}, * rRatio {}, * rFast {}, * rAtk {}, * rRel {}, * rAuto {}, * rGain {};
    std::atomic<float>* pOs {}, * pOsFilt {};

    std::unique_ptr<dsp::Oversampling<double>> iir[3];
    n1081::FirOversampler fir[4];
    AudioBuffer<double> work;
    int maxBlock = 512, curFactor = -1, lastModel = -1; bool curLinear = false;
    double baseRate = 48000, osRate = 192000;
    n1081::Channel ch[2];
    n1081::Comp2254 comp;
    n1081::Comp88 c88;
    n1081::Gate gate;
    PvUnit pv;
    SmoothedValue<float> gainSm[4], lineSm, outSm, inSm, drvSm, vOutSm;
    int lastHpf = -1, lastLpf = -1;
    double lastKey[4] { -1, -1, -1, -1 };
    float lastGain[4] { 99, 99, 99, 99 };
};

//==============================================================================
// the text: Inter, thinner than before (medium where it was bold, regular elsewhere), same sizes
static Font uiFont (float size, bool medium)
{
    static Typeface::Ptr reg = Typeface::createSystemTypefaceFor (flexfonts::InterRegular, (size_t) flexfonts::InterRegularSize);
    static Typeface::Ptr med = Typeface::createSystemTypefaceFor (flexfonts::InterMedium, (size_t) flexfonts::InterMediumSize);
    return Font (FontOptions (medium ? med : reg).withHeight (size));
}
namespace col {
    static const Colour panel  (0xff4f5b66), panelDark (0xff3c4650), well (0xff2b3239);
    static const Colour comp   (0xff46525c), compDark (0xff353f48);
    static const Colour legend (0xffece6d6), dim (0xffa9b0b4);
    static const Colour capRed (0xffb8322c), capBlue (0xff2f5d8c), capGrey (0xff8c9196), capBlack (0xff23272b);
    static const Colour lampOn (0xffffb43c), curve (0xffffc864), vuFace (0xfff1e6c8), cream (0xffd9d4c6), ink (0xff23272b);
}
constexpr int kBtnW = 60, kBtnH = 26;     // one size for every push button (same as the EQ's PEAK / HI-Q)
constexpr int kSmallW = 34;               // ON/OFF and the VU IN / OUT / GR buttons: just as wide as their text

// curve symbols on the EQ shape buttons (as on a console's switch legends)
static Path shapeIcon (int icon, bool alt, Rectangle<float> r)
{
    Path p;
    const float x0 = r.getX(), x1 = r.getRight(), top = r.getY(), base = r.getBottom(), cx = r.getCentreX(), w = r.getWidth();
    auto bell = [&] (float half) {                     // half = half-width of the bell
        p.startNewSubPath (x0, base); p.lineTo (cx - half, base);
        p.cubicTo (cx - half * 0.45f, base, cx - half * 0.35f, top, cx, top);
        p.cubicTo (cx + half * 0.35f, top, cx + half * 0.45f, base, cx + half, base); p.lineTo (x1, base);
    };
    if (icon == 3) bell (alt ? w * 0.18f : w * 0.48f);                  // mids: wide / sharp
    else if (alt) bell (w * 0.36f);                                       // LF / HF peak
    else if (icon == 1) {                                                 // LF shelf
        p.startNewSubPath (x0, top); p.lineTo (x0 + w * 0.25f, top);
        p.cubicTo (x0 + w * 0.5f, top, x0 + w * 0.5f, base, x0 + w * 0.75f, base); p.lineTo (x1, base);
    } else {                                                              // HF shelf
        p.startNewSubPath (x0, base); p.lineTo (x0 + w * 0.25f, base);
        p.cubicTo (x0 + w * 0.5f, base, x0 + w * 0.5f, top, x0 + w * 0.75f, top); p.lineTo (x1, top);
    }
    return p;
}

//==============================================================================
// Compressor / gate knobs drawn as Flexiverb's channel strip compressor knobs (printed numbers around a knob
// with a gripped skirt; nested pairs with the inner knob's numbers in a red ring), in the 1081's colours.
struct FlexMark { float prop; String text; };          // position 0 ... 1 along the travel; empty text = a tick
struct FlexInfo { std::vector<FlexMark> outer, inner; String name; bool dual = false; float forceD = 0; float numPt = 0; Slider* innerKnob = nullptr; };   // numPt > 0: fixed number size   // forceD: one size for a group of knobs
static std::map<const Slider*, FlexInfo>& flexInfo() { static std::map<const Slider*, FlexInfo> m; return m; }
static constexpr float kFlexSweep = MathConstants<float>::pi * 0.75f;              // 270 degrees, centred
static float flexAngle (float prop) { return -kFlexSweep + 2.0f * kFlexSweep * jlimit (0.0f, 1.0f, prop); }
static constexpr float kFlexNumPt = 10.0f, kFlexNamePt = 11.5f;                     // numbers at a 56 px knob; knob names
static Font flexFont (float h, bool bold)
{
    static Typeface::Ptr semi = Typeface::createSystemTypefaceFor (flexfonts::InterSemiBold, (size_t) flexfonts::InterSemiBoldSize);
    static Typeface::Ptr bld  = Typeface::createSystemTypefaceFor (flexfonts::InterBold, (size_t) flexfonts::InterBoldSize);
    return Font (FontOptions (bold ? bld : semi).withHeight (h).withKerningFactor (bold ? 0.06f : 0.0f));
}
static float flexLabelH() { return kFlexNamePt + 5.0f; }
struct FlexGeom { Point<float> c; float d = 40, np = 10, rad = 30, rOuter = 20, rInner = 12, gn = 7, rNum = 20; };
// single knob: as big as the cell allows, numbers close around it and growing with the knob (Flexiverb ScaleKnob, strip)
static FlexGeom flexSingle (Rectangle<float> r, int longest, float forceD = 0, float fixNp = 0)
{
    FlexGeom q; r = r.withTrimmedBottom (flexLabelH());
    const float side = longest > 3 ? (longest > 4 ? 3.3f : 4.6f) : 3.6f, base = kFlexNumPt;
    auto fit = [&r, side] (float n) { return jmin (60.0f, jmin (r.getWidth() - 8.0f - n * side, (r.getHeight() - 5.0f - n * 1.94f) / 0.855f)); };
    float np = fixNp > 0 ? fixNp : base, d0 = fit (np);
    if (fixNp <= 0) for (int it = 0; it < 4; ++it) { np = base * jlimit (0.7f, 1.6f, d0 / 56.0f); d0 = fit (np); }
    q.d = forceD > 0 ? forceD : jmax (16.0f, d0); q.np = fixNp > 0 ? fixNp : base * jlimit (0.7f, 1.6f, q.d / 56.0f);
    q.rad = q.d * 0.5f + 4.0f + q.np * 0.95f;
    const float top = q.rad + q.np * 0.5f, bot = jmax (q.d * 0.5f, q.rad * 0.71f + q.np * 0.5f);
    q.c = { r.getCentreX(), r.getY() + jmax (0.0f, (r.getHeight() - top - bot) * 0.5f) + top };
    return q;
}
// nested pair (Flexiverb DualKnob): outer numbers, then the inner knob's red ring of numbers right around the outer knob
static FlexGeom flexDual (Rectangle<float> r, float forceD = 0, float fixNp = 0)
{
    FlexGeom q; r = r.withTrimmedBottom (flexLabelH());
    const float base = kFlexNumPt;
    auto fit = [&r] (float n)
    {
        const float g2 = n * 0.7f, off = 5.0f + g2 * 1.2f + n * 0.95f;
        return jmin (r.getWidth() * 0.5f - off - n * 0.9f - 1.0f, (r.getHeight() - 2.0f - n - 1.71f * off) / 1.71f);
    };
    float np = fixNp > 0 ? fixNp : base, ro = jmin (52.0f, fit (np));
    if (fixNp <= 0) for (int it = 0; it < 4; ++it) { np = base * jlimit (0.7f, 1.6f, ro * 2.0f / 56.0f); ro = jmin (52.0f, fit (np)); }
    q.rOuter = forceD > 0 ? forceD * 0.5f : jmax (10.0f, ro); q.np = fixNp > 0 ? fixNp : base * jlimit (0.7f, 1.6f, q.rOuter * 2.0f / 56.0f);
    q.gn = q.np * (fixNp > 0 ? 0.8f : 0.7f); q.rNum = 5.0f + q.gn * 1.2f + q.np * 0.95f; q.rInner = q.rOuter * 0.62f;
    const float top = q.rOuter + q.rNum + q.np * 0.5f, bot = jmax (q.rOuter, (q.rOuter + q.rNum) * 0.71f + q.np * 0.5f);
    q.c = { r.getCentreX(), r.getY() + jmax (0.0f, (r.getHeight() - top - bot) * 0.5f) + top };
    return q;
}
static void flexScale (Graphics& g, Point<float> c, float radius, const std::vector<FlexMark>& marks, Colour col, float fontH)
{
    g.setFont (flexFont (fontH, false));
    for (auto& m : marks) {
        const float a = flexAngle (m.prop);
        if (m.text.isEmpty()) {
            g.setColour (col.withAlpha (0.4f));
            g.drawLine (Line<float> (c.getPointOnCircumference (radius - fontH * 0.9f, a), c.getPointOnCircumference (radius - fontH * 0.65f, a)), 0.8f);
            continue;
        }
        g.setColour (col.withAlpha (0.55f));
        g.drawLine (Line<float> (c.getPointOnCircumference (radius - fontH * 0.95f, a), c.getPointOnCircumference (radius - fontH * 0.55f, a)), 1.0f);
        g.setColour (col);
        g.drawText (m.text, Rectangle<float> (60, fontH + 2).withCentre (c.getPointOnCircumference (radius, a)), Justification::centred, false);
    }
}
static void flexBody (Graphics& g, Rectangle<float> k, float angle, Colour body, Colour pointer, bool skirt)
{
    const float d = k.getWidth();
    if (true) {                                          // every knob flat, as Flexiverb's compressor knobs
        g.setColour (Colours::black.withAlpha (0.25f)); g.fillEllipse (k.translated (0.6f, 1.0f));
        if (skirt) {
            g.setColour (body.brighter (0.12f)); g.fillEllipse (k);
            g.setColour (Colours::black.withAlpha (0.12f));
            for (int i = 0; i < 36; ++i) { const float a = i * MathConstants<float>::twoPi / 36.0f; g.drawLine (Line<float> (k.getCentre().getPointOnCircumference (d * 0.43f, a), k.getCentre().getPointOnCircumference (d * 0.5f, a)), 0.6f); }
            k = k.reduced (d * 0.1f);
        }
        g.setColour (body); g.fillEllipse (k);
        g.setColour (Colours::black.withAlpha (0.35f)); g.drawEllipse (k, 0.8f);
    } else {
        g.setColour (Colours::black.withAlpha (0.45f)); g.fillEllipse (k.translated (1.5f, 2.5f));
        if (skirt) {
            ColourGradient gr (body.brighter (0.3f), k.getX(), k.getY(), body.darker (0.45f), k.getRight(), k.getBottom(), false); gr.addColour (0.5, body);
            g.setGradientFill (gr); g.fillEllipse (k);
            g.setColour (Colours::black.withAlpha (0.25f));
            for (int i = 0; i < 36; ++i) { const float a = i * MathConstants<float>::twoPi / 36.0f; g.drawLine (Line<float> (k.getCentre().getPointOnCircumference (d * 0.43f, a), k.getCentre().getPointOnCircumference (d * 0.5f, a)), 0.8f); }
            k = k.reduced (d * 0.1f);
        }
        g.setGradientFill (ColourGradient (body.brighter (0.25f), k.getCentreX(), k.getY(), body.darker (0.3f), k.getCentreX(), k.getBottom(), false));
        g.fillEllipse (k);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.10f), k.getCentreX(), k.getY(), Colours::transparentWhite, k.getCentreX(), k.getCentreY(), false));
        g.fillEllipse (k.reduced (1.5f));
        g.setColour (Colours::black.withAlpha (0.4f)); g.drawEllipse (k, 0.8f);
    }
    g.setColour (pointer);
    const auto c = k.getCentre(); const float r = k.getWidth() * 0.5f;
    g.drawLine (Line<float> (c.getPointOnCircumference (r * 0.25f, angle), c.getPointOnCircumference (r * 0.95f, angle)), 2.2f);
}

class KnobLnF : public LookAndFeel_V4
{
public:
    KnobLnF()
    {
        setColour (PopupMenu::backgroundColourId, col::well);
        setColour (PopupMenu::textColourId, col::legend);
        setColour (PopupMenu::highlightedBackgroundColourId, col::capBlue);
        setColour (PopupMenu::headerTextColourId, col::dim);
        setColour (ComboBox::backgroundColourId, col::well);
        setColour (ComboBox::textColourId, col::legend);
        setColour (ComboBox::outlineColourId, Colours::transparentBlack);
        setColour (ComboBox::arrowColourId, col::legend);
    }
    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s) override
    {
        if ((bool) s.getProperties()["flexInner"]) {        // the inner knob of a nested pair: just its cap
            const auto k = s.getLocalBounds().toFloat().reduced (1.0f);
            flexBody (g, k, flexAngle (pos), s.findColour (Slider::rotarySliderFillColourId), Colours::white, false);
            return;
        }
        const auto fi = flexInfo().find (&s);
        if (fi != flexInfo().end()) { drawFlex (g, s, pos, fi->second); return; }
        const auto cap = s.findColour (Slider::rotarySliderFillColourId);
        const bool stepped = s.getProperties()["stepped"];
        const bool ring = s.getProperties()["ring"], centre = s.getProperties()["centre"];
        auto r = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3);
        const float d = jmin (r.getWidth(), r.getHeight());
        r = r.withSizeKeepingCentre (d, d);
        const auto c = r.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        const int ticks = centre ? 0 : stepped ? jmin (17, (int) std::round (s.getMaximum() - s.getMinimum()) + 1) : 11;
        g.setColour (col::dim);
        for (int i = 0; i < ticks; ++i) {
            const float t = a0 + (a1 - a0) * (float) i / (float) jmax (1, ticks - 1);
            g.drawLine ({ c.getPointOnCircumference (d * 0.5f, t), c.getPointOnCircumference (d * 0.44f, t) }, 1.2f);
        }
        auto body = r.reduced (d * 0.11f);
        g.setColour (Colours::black.withAlpha (0.45f)); g.fillEllipse (body.translated (0, d * 0.03f));
        g.setGradientFill (ColourGradient (col::capBlack.brighter (0.4f), body.getTopLeft(), col::capBlack, body.getBottomRight(), false));
        g.fillEllipse (body);
        auto top = body.reduced (d * 0.085f);
        g.setGradientFill (ColourGradient (cap.brighter (0.35f), top.getTopLeft(), cap.darker (0.3f), top.getBottomRight(), false));
        g.fillEllipse (top);
        g.setColour (col::legend);
        const float rOut = body.getWidth() * 0.5f - 1;
        if (ring) g.drawLine ({ c.getPointOnCircumference (rOut * 0.74f, ang), c.getPointOnCircumference (rOut, ang) }, 3.0f);   // pointer on the skirt
        else g.drawLine ({ c.getPointOnCircumference (d * 0.08f, ang), c.getPointOnCircumference (rOut, ang) }, 2.4f);
    }
    static void drawFlex (Graphics& g, Slider& s, float pos, const FlexInfo& fi)
    {
        const auto r = s.getLocalBounds().toFloat();
        const auto body = s.findColour (Slider::rotarySliderFillColourId);
        const Colour nums = col::legend.withAlpha (0.85f), red (0xffff6a4a);
        if (fi.dual) {
            const auto q = flexDual (r, fi.forceD, fi.numPt);
            g.setColour (red.withAlpha (0.6f));
            for (auto& m : fi.inner) { const float a = flexAngle (m.prop); g.drawLine (Line<float> (q.c.getPointOnCircumference (q.rOuter + 1.5f, a), q.c.getPointOnCircumference (q.rOuter + 4.5f, a)), 1.0f); }
            flexScale (g, q.c, q.rOuter + 5.0f + q.gn * 0.6f, fi.inner, red, q.gn);
            flexScale (g, q.c, q.rOuter + q.rNum, fi.outer, col::legend.withAlpha (0.9f), q.np);
            flexBody (g, Rectangle<float> (q.rOuter * 2, q.rOuter * 2).withCentre (q.c), flexAngle (pos), body, col::legend, true);
        } else {
            int longest = 0; for (auto& m : fi.outer) longest = jmax (longest, m.text.length());
            const auto q = flexSingle (r, longest, fi.forceD, fi.numPt);
            flexScale (g, q.c, q.rad, fi.outer, nums, q.np);
            flexBody (g, Rectangle<float> (q.d, q.d).withCentre (q.c), flexAngle (pos), body, col::legend, true);
        }
        g.setFont (flexFont (kFlexNamePt, true)); g.setColour (col::legend);
        g.drawFittedText (fi.name, r.withTop (r.getBottom() - flexLabelH()).toNearestInt(), Justification::centred, 1, 0.8f);
    }
    void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        if ((bool) b.getProperties()["flat"]) {
            g.setColour (col::well.withAlpha (over ? 0.95f : 0.75f)); g.fillRoundedRectangle (r, 4);
            if (b.getToggleState()) { g.setColour (col::lampOn); g.drawRoundedRectangle (r, 4, 1.2f); }
            return;
        }
        const bool on = b.getToggleState();
        if ((int) b.getProperties()["icon"] != 0 || (bool) b.getProperties()["text"] || (bool) b.getProperties()["lamp"]) {     // no key: the wave or the word alone
            if (over || down) { g.setColour (Colours::white.withAlpha (down ? 0.10f : 0.05f)); g.fillRoundedRectangle (r, 4); }
            return;
        }
        g.setColour (col::well); g.fillRoundedRectangle (r, 3);
        auto face = r.reduced (2.0f);
        g.setGradientFill (ColourGradient (on ? col::lampOn : col::cream, face.getTopLeft(),
                                           on ? col::lampOn.darker (0.35f) : Colour (0xff9e998c), face.getBottomLeft(), false));
        g.fillRoundedRectangle (face, 2);
        if (over || down) { g.setColour (Colours::white.withAlpha (down ? 0.25f : 0.1f)); g.fillRoundedRectangle (face, 2); }
    }
    void drawButtonText (Graphics& g, TextButton& b, bool, bool) override
    {
        const bool flat = b.getProperties()["flat"];
        g.setColour (flat ? col::legend : col::ink);
        if (const int icon = b.getProperties()["icon"]) {                       // the wave alone: white, yellow when on
            const auto r = b.getLocalBounds().toFloat().reduced (b.getWidth() * 0.18f, b.getHeight() * 0.26f);
            g.setColour (b.getToggleState() ? col::lampOn : Colours::white.withAlpha (0.92f));
            g.strokePath (shapeIcon (icon, b.getToggleState(), r), PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
            return;
        }
        if ((bool) b.getProperties()["lamp"]) {                                 // EQ / COMP on-off: the word alone, yellow when on, grey when off
            g.setColour (b.getToggleState() ? col::lampOn : col::dim.darker (0.15f));
            g.setFont (uiFont (13.0f, true));
            g.drawFittedText (b.getButtonText(), b.getLocalBounds(), Justification::centred, 1);
            return;
        }
        if ((bool) b.getProperties()["text"]) {                                 // the word alone: white, yellow when on
            g.setColour (b.getToggleState() ? col::lampOn : col::legend);
            g.setFont (uiFont (11.5f, true));
            g.drawFittedText (b.getButtonText(), b.getLocalBounds(), Justification::centred, 1);
            return;
        }
        const auto text = b.getButtonText();
        g.setFont (uiFont (text.length() == 1 ? 15.0f : 11.0f, true));
        g.drawFittedText (text, b.getLocalBounds(), Justification::centred, 1);
    }
    void drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box) override
    {
        auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.0f);
        const bool asButton = box.getProperties()["button"];
        if (asButton) {                                         // looks like the cream push buttons
            g.setColour (col::well); g.fillRoundedRectangle (r, 3);
            auto face = r.reduced (2.0f);
            g.setGradientFill (ColourGradient (col::cream, face.getTopLeft(), Colour (0xff9e998c), face.getBottomLeft(), false));
            g.fillRoundedRectangle (face, 2);
        } else { g.setColour (col::well); g.fillRoundedRectangle (r, 4); }
        Path p; const float ax = (float) w - 11.0f, ay = (float) h * 0.5f;
        p.startNewSubPath (ax - 3.5f, ay - 2); p.lineTo (ax, ay + 2); p.lineTo (ax + 3.5f, ay - 2);
        g.setColour (asButton ? col::ink : col::legend); g.strokePath (p, PathStrokeType (1.6f));
    }
    Label* createSliderTextBox (Slider& s) override
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        if ((bool) s.getProperties()["ring"] || (bool) s.getProperties()["small"]) l->setFont (uiFont (11.5f, true));
        return l;
    }
    Font getComboBoxFont (ComboBox&) override { return uiFont (11.5f, true); }
    void positionComboBoxText (ComboBox& b, Label& l) override { l.setBounds (4, 0, b.getWidth() - 18, b.getHeight()); l.setFont (getComboBoxFont (b)); l.setJustificationType (Justification::centred); }
};

// PlateVerb-style knob: smooth linear drag, Alt/Option = ten times finer, gentle wheel
class FineKnob : public Slider
{
public:
    FineKnob() : Slider (Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow)
    {
        setRotaryParameters (MathConstants<float>::pi * 1.2f, MathConstants<float>::pi * 2.8f, true);
        setVelocityBasedMode (false);
        setMouseDragSensitivity (320);
    }
    void mouseDown (const MouseEvent& e) override { Slider::mouseDown (e); last = e.position; prop = valueToProportionOfLength (getValue()); }
    void mouseDrag (const MouseEvent& e) override
    {
        if (e.mods.isAltDown()) {
            const auto d = e.position - last; last = e.position;
            prop = jlimit (0.0, 1.0, prop + (double) (d.x - d.y) / 3200.0);
            setValue (proportionOfLengthToValue (prop), sendNotificationSync);
            return;
        }
        Slider::mouseDrag (e); last = e.position; prop = valueToProportionOfLength (getValue());
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        auto w2 = w; const float k = e.mods.isAltDown() ? 0.1f : 0.5f; w2.deltaY *= k; w2.deltaX *= k; Slider::mouseWheelMove (e, w2);
    }
private:
    Point<float> last; double prop = 0.0;
};

// centre knob of a concentric pair: only the round cap takes the mouse, the ring around it belongs to the outer knob
class CentreKnob : public FineKnob
{
public:
    CentreKnob() { getProperties().set ("centre", true); setTextBoxStyle (Slider::NoTextBox, false, 0, 0); }
    bool hitTest (int x, int y) override { const auto c = getLocalBounds().getCentre(); return c.getDistanceFrom ({ x, y }) <= getWidth() / 2 - 3; }
};

// Q knob that replaces a shape button; double-click closes it again
class QKnob : public FineKnob
{
public:
    std::function<void()> onClose;
    void mouseDoubleClick (const MouseEvent&) override { if (onClose) onClose(); }
};

// shape button: right-click or Ctrl+click asks for the Q knob instead of switching
class CurveButton : public TextButton
{
public:
    std::function<void()> onSecondary;
    std::function<bool()> onPrimary;                     // returns true when it handled the click (no shape switch)
    void mouseDown (const MouseEvent& e) override
    {
        secondary = e.mods.isPopupMenu() || e.mods.isCtrlDown();
        if (secondary) { if (onSecondary) onSecondary(); return; }
        if (onPrimary && onPrimary()) { secondary = true; return; }
        TextButton::mouseDown (e);
    }
    void mouseUp (const MouseEvent& e) override { if (secondary) { secondary = false; return; } TextButton::mouseUp (e); }
    void mouseDrag (const MouseEvent& e) override { if (! secondary) TextButton::mouseDrag (e); }
private:
    bool secondary = false;
};

struct Caption { String text; Rectangle<int> r; };

// shared base for the three module panels
class ModulePanel : public Component
{
public:
    ModulePanel (N1081Processor& p, KnobLnF& l) : proc (p) { setLookAndFeel (&l); }
    ~ModulePanel() override { for (auto* k : flexed) flexInfo().erase (k); setLookAndFeel (nullptr); }
    // a panel's attachments must go before its knobs and buttons (they are members of the panel subclass)
    void releaseAttachments() { attachments.clear(); buttonAtt.clear(); }
    std::function<void (int dir)> onMove;          // -1 = left (earlier), +1 = right (later)
protected:
    void knob (FineKnob& s, const char* id, Colour cap, bool stepped, std::function<String (double)> text = {})
    {
        s.setColour (Slider::rotarySliderFillColourId, cap);
        s.setColour (Slider::textBoxTextColourId, col::legend);
        s.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        s.setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        s.getProperties().set ("stepped", stepped);
        if (stepped) s.setMouseDragSensitivity (220);
        addAndMakeVisible (s);
        attachments.push_back (std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, s));
        if (auto* p = proc.apvts.getParameter (id)) s.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
        if (text) { s.textFromValueFunction = text; s.updateText(); }
    }
    void button (TextButton& b, const char* id, const String& text)
    {
        b.setButtonText (text); b.setClickingTogglesState (true);
        addAndMakeVisible (b);
        buttonAtt.push_back (std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, b));
    }
    // IN switch shown as ON / OFF, only as wide as its text
    void onOff (TextButton& b, const char* id)
    {
        button (b, id, "OFF");
        b.onStateChange = [&b] { const String t = b.getToggleState() ? "ON" : "OFF"; if (b.getButtonText() != t) b.setButtonText (t); };
        b.onStateChange();
    }
    void arrows (int x, int y)
    {
        for (int i = 0; i < 2; ++i) {
            mv[i].setButtonText (i == 0 ? "<" : ">"); mv[i].getProperties().set ("flat", true);
            mv[i].setTooltip (i == 0 ? "Move left (earlier in the chain)" : "Move right (later in the chain)");
            mv[i].onClick = [this, i] { if (onMove) onMove (i == 0 ? -1 : 1); };
            mv[i].setBounds (x + i * 24, y, 22, 20);          // not shown: the swap sign between the panels does it
        }
    }
    // knob centred at cx, top at y; the value box is exactly as wide as the knob column
    void put (Slider& s, const String& cap, int cx, int y, int size, int colW = 72)
    {
        s.setTextBoxStyle (Slider::TextBoxBelow, false, colW, 16);
        s.setBounds (cx - colW / 2, y, colW, size + 18);
        if (cap.isNotEmpty()) captions.push_back ({ cap, { cx - colW / 2, y + size + 18, colW, 12 } });
    }
    // concentric pair: outer ring + centre cap on one spot; one read-only readout "outer / inner" below
    void putConcentric (Slider& outer, Slider& inner, const String& cap, int cx, int y, int size, int colW)
    {
        outer.setTextBoxStyle (Slider::TextBoxBelow, true, colW, 16);
        outer.setBounds (cx - colW / 2, y, colW, size + 18);
        const int d = (int) std::round (size * 0.58f);
        inner.setBounds (cx - d / 2, y + size / 2 - d / 2, d, d);
        if (cap.isNotEmpty()) captions.push_back ({ cap, { cx - colW / 2, y + size + 18, colW, 12 } });
    }
    // concentric pair on two parameters; the outer slider's read-only box reads "outer / inner"
    void concentric (FineKnob& outer, CentreKnob& inner, const char* idO, const char* idI, Colour capO, Colour capI,
                     bool stepO, bool stepI, std::function<String (double)> tO = {}, std::function<String (double)> tI = {})
    {
        knob (outer, idO, capO, stepO);
        knob (inner, idI, capI, stepI);
        outer.getProperties().set ("ring", true);
        inner.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        auto* po = proc.apvts.getParameter (idO); auto* pi = proc.apvts.getParameter (idI);
        auto fmt = [] (RangedAudioParameter* prm, const std::function<String (double)>& f, double v) {
            return f ? f (v) : prm->getText (prm->convertTo0to1 ((float) v), 0); };
        outer.textFromValueFunction = [po, pi, tO, tI, fmt] (double v) { return fmt (po, tO, v) + " / " + fmt (pi, tI, pi->convertFrom0to1 (pi->getValue())); };
        inner.onValueChange = [&outer] { outer.updateText(); };
        outer.updateText();
    }
    // concentric pair with its readout to the right (one short row)
    void putConcentricRight (Slider& outer, Slider& inner, int x, int y, int size, int textW)
    {
        outer.setTextBoxStyle (Slider::TextBoxRight, true, textW, 16);
        outer.setBounds (x, y, size + textW, size);
        const int d = (int) std::round (size * 0.58f);
        inner.setBounds (x + size / 2 - d / 2, y + size / 2 - d / 2, d, d);
    }
    // Flexiverb-style knobs: printed numbers (values in the parameter's own units), the name under the knob
    using Marks = std::vector<std::pair<double, String>>;
    static std::vector<FlexMark> toMarks (Slider& s, const Marks& m)
    {
        std::vector<FlexMark> v; for (auto& x : m) v.push_back ({ (float) s.valueToProportionOfLength (x.first), x.second }); return v;
    }
    void flexKnob (FineKnob& s, const String& name, const Marks& m)
    {
        auto& fi = flexInfo()[&s]; fi.outer = toMarks (s, m); fi.name = name; fi.dual = false; flexed.push_back (&s);
        s.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
        s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        s.setPopupDisplayEnabled (true, false, this);
    }
    void flexPair (FineKnob& o, CentreKnob& i, const String& name, const Marks& mo, const Marks& mi)
    {
        flexKnob (o, name, mo);
        auto& fi = flexInfo()[&o]; fi.inner = toMarks (i, mi); fi.dual = true; fi.innerKnob = &i;
        o.getProperties().set ("ring", false);
        i.getProperties().set ("flexInner", true);
        i.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
        i.setPopupDisplayEnabled (true, false, this);
        i.onValueChange = [&o, &i] { o.updateText(); o.repaint(); i.repaint(); };
    }
    static void flexNumbers (std::initializer_list<Slider*> knobs, float pt) { for (auto* k : knobs) flexInfo()[k].numPt = pt; }
    void flexPlace (Slider& s, Rectangle<int> cell) { s.setBounds (cell); }
    void flexPlace (FineKnob& o, CentreKnob&, Rectangle<int> cell) { o.setBounds (cell); }
    static int longestMark (const FlexInfo& fi) { int n = 0; for (auto& m : fi.outer) n = jmax (n, m.text.length()); return n; }
    // one size for all the given knobs: the largest every one of them can have in its cell (nested pairs: the outer knob)
    void flexEqualise (std::initializer_list<Slider*> knobs)
    {
        float D = 1e9f;
        for (auto* k : knobs) {
            auto& fi = flexInfo()[k]; fi.forceD = 0;
            const auto r = k->getLocalBounds().toFloat();
            D = jmin (D, fi.dual ? flexDual (r, 0, fi.numPt).rOuter * 2.0f : flexSingle (r, longestMark (fi), 0, fi.numPt).d);
        }
        for (auto* k : knobs) {
            auto& fi = flexInfo()[k]; fi.forceD = D;
            if (fi.dual && fi.innerKnob != nullptr) {
                const auto q = flexDual (k->getLocalBounds().toFloat(), D, fi.numPt);
                const int d = (int) std::round (q.rInner * 2.0f) + 2;
                fi.innerKnob->setBounds (Rectangle<int> (d, d).withCentre ((q.c + k->getPosition().toFloat()).toInt()));
            }
            k->repaint();
        }
    }
    void paintPanel (Graphics& g, Colour top, Colour bottom, const String& title, bool centredTitles = false)
    {
        g.setGradientFill (ColourGradient (top, 0, 0, bottom, 0, (float) getHeight(), false));
        g.fillAll();
        g.setColour (Colours::black.withAlpha (0.35f)); g.drawVerticalLine (0, 0, (float) getHeight());
        for (auto pt : { Point<float> (getWidth() - 12.f, getHeight() - 12.f), Point<float> (12.f, getHeight() - 12.f) }) {
            g.setColour (Colour (0xff9aa1a6)); g.fillEllipse (Rectangle<float> (9, 9).withCentre (pt));
            g.setColour (Colour (0xff4a4f53)); g.drawLine (pt.x - 3, pt.y, pt.x + 3, pt.y, 1.3f);
        }
        if (title.isNotEmpty()) { g.setColour (col::legend); g.setFont (uiFont (20.f, true)); g.drawText (title, titleX, 10, 110, 26, Justification::left); }
        for (auto& s : rows) {
            g.setColour (Colours::black.withAlpha (0.17f)); g.fillRoundedRectangle (s.r.toFloat(), 6);
            g.setColour (col::legend); g.setFont (uiFont (centredTitles ? 12.f : 11.f, true));
            if (centredTitles) g.drawText (s.text, s.r.getX(), s.r.getY() + 5, s.r.getWidth(), 14, Justification::centred);
            else g.drawText (s.text, s.r.getX() + 8, s.r.getY() + 4, 200, 13, Justification::left);
        }
        g.setFont (uiFont (10.f, true)); g.setColour (col::dim);
        for (auto& c : captions) g.drawText (c.text, c.r, Justification::centred);
    }

    N1081Processor& proc;
    int titleX = 14;
    TextButton mv[2];
    std::vector<std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment>> attachments;
    std::vector<std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment>> buttonAtt;
    std::vector<Caption> rows, captions;
    std::vector<const Slider*> flexed;
};

//==============================================================================
// EQ graph: response curve, live output spectrum, draggable band dots (wheel = free Q)
class Graph : public Component, private Timer
{
public:
    explicit Graph (N1081Processor& p) : proc (p), fft (12) { startTimerHz (60); }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (col::well); g.fillRoundedRectangle (r, 5);
        auto mr = r.removeFromRight (10).reduced (2, 6);
        auto ml = r.removeFromLeft (10).reduced (2, 6);       // EQ input meter (after INPUT); right: EQ output (after OUTPUT)
        plot = r.reduced (8, 6);
        g.setFont (uiFont (10.f, false));
        for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 }) {
            g.setColour (Colours::white.withAlpha (0.07f)); g.drawVerticalLine ((int) xOf (f), plot.getY(), plot.getBottom());
            g.setColour (col::dim.withAlpha (0.7f)); g.drawText (hz (f), (int) xOf (f) + 2, (int) plot.getBottom() - 12, 30, 12, Justification::left);
        }
        for (double db : { -18.0, -12.0, -6.0, 6.0, 12.0, 18.0 }) {
            g.setColour (Colours::white.withAlpha (0.05f)); g.drawHorizontalLine ((int) yOf (db), plot.getX(), plot.getRight());
            g.setColour (col::dim.withAlpha (0.6f)); g.drawText (String ((int) db), (int) plot.getX() + 2, (int) yOf (db) - 6, 24, 12, Justification::left);
        }
        {   // live spectrum of the output, -90 ... 0 dBFS over the full height
            Path sp; bool started = false;
            const double sr = proc.sampleRateUi.load();
            const int W = (int) plot.getWidth();
            for (int x = 0; x <= W; x += 2) {
                const double f0 = 20.0 * std::pow (1000.0, (double) x / W), f1 = 20.0 * std::pow (1000.0, (double) (x + 2) / W);
                const int b0 = (int) (f0 / sr * kN), b1 = jmax (b0 + 1, (int) (f1 / sr * kN));
                float mx = -120.f;
                for (int b = jmax (1, b0); b < jmin (kN / 2, b1); ++b) mx = jmax (mx, smooth[b]);
                const float y = plot.getBottom() - jlimit (0.f, 1.f, (mx + 90.f) / 90.f) * plot.getHeight();
                if (! started) { sp.startNewSubPath (plot.getX() + x, plot.getBottom()); started = true; }
                sp.lineTo (plot.getX() + x, y);
            }
            sp.lineTo (plot.getRight(), plot.getBottom()); sp.closeSubPath();
            g.setColour (Colour (0xff7fa7c9).withAlpha (0.22f)); g.fillPath (sp);
        }
        g.setColour (Colours::white.withAlpha (0.18f)); g.drawHorizontalLine ((int) yOf (0), plot.getX(), plot.getRight());
        const auto p = proc.currentParams();
        Path path; const int N = (int) plot.getWidth();
        for (int i = 0; i <= N; ++i) {
            const double f = 20.0 * std::pow (1000.0, (double) i / N);
            const float y = jlimit (plot.getY(), plot.getBottom(), yOf (n1081::responseDb (p, f)));
            if (i == 0) path.startNewSubPath (xOf (f), y); else path.lineTo (xOf (f), y);
        }
        Path fill (path); fill.lineTo (plot.getRight(), yOf (0)); fill.lineTo (plot.getX(), yOf (0)); fill.closeSubPath();
        g.setColour (col::curve.withAlpha (p.eqIn ? 0.12f : 0.04f)); g.fillPath (fill);
        g.setColour (p.eqIn ? col::curve : col::curve.withAlpha (0.35f)); g.strokePath (path, PathStrokeType (2.f));
        const Colour dots[4] = { Colour (0xff6fa0d8), Colour (0xffd0d3d6), Colour (0xffd0d3d6), Colour (0xff6fa0d8) };
        for (int b = 0; b < 4; ++b) {
            const auto c = dotPos (p, b);
            const bool hot = b == hover || b == drag;
            const float d = hot ? 13.f : 10.f;
            g.setColour (dots[b].withAlpha (hot ? 1.f : 0.8f)); g.fillEllipse (Rectangle<float> (d, d).withCentre (c));
            g.setColour (col::ink); g.drawEllipse (Rectangle<float> (d, d).withCentre (c), 1.f);
            if (hot) {
                const auto s = n1081::bandSpec (p, b);
                const String txt = hz (s.f0) + "   " + signedDb (p.gainDb[b], 1) + " dB   Q " + String (s.Q, 2)
                                 + (std::abs (p.qMul[b] - 1.0) < 0.005 ? "  (hardware;  right-drag: Q)" : "   (right-drag or wheel: Q, double-click: hardware)");
                g.setColour (col::legend); g.setFont (uiFont (11.f, true));
                g.drawText (txt, plot.withHeight (14).translated (0, 2), Justification::centredTop);
            }
        }
        auto bar = [&g] (Rectangle<float> m, float level) {
            const float db = (float) Decibels::gainToDecibels (level, -60.0f);
            const float frac = jlimit (0.f, 1.f, (db + 60.f) / 60.f);
            g.setColour (Colours::black.withAlpha (0.4f)); g.fillRect (m);
            g.setColour (db > -1.f ? Colours::red : db > -12.f ? col::lampOn : Colour (0xff7fc97f));
            g.fillRect (m.withTop (m.getBottom() - m.getHeight() * frac));
        };
        bar (ml, proc.eqInMeter.load());              // after INPUT
        bar (mr, proc.eqOutMeter.load());             // after OUTPUT
    }

    // drag a dot: up/down = gain, left/right = frequency (hardware steps); right-drag up/down or mouse wheel = free Q
    void mouseMove (const MouseEvent& e) override { const int h = hit (e.position); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) {                              // right-click: this band's Q, up = narrower
            qDrag = hit (e.position);
            if (qDrag >= 0) {
                auto* qp = proc.apvts.getParameter (ids::q[qDrag]);
                qStart = qp->convertFrom0to1 (qp->getValue()); yStart = e.position.y;
                proc.qBack[qDrag] = false; qp->beginChangeGesture();
            }
            return;
        }
        drag = hit (e.position);
        if (drag >= 0) for (auto* id : { ids::gain[drag], ids::freq[drag] }) proc.apvts.getParameter (id)->beginChangeGesture();
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (qDrag >= 0) {
            auto* qp = proc.apvts.getParameter (ids::q[qDrag]);
            const float next = jlimit (0.25f, 4.0f, qStart * std::exp ((yStart - e.position.y) / (e.mods.isAltDown() ? 400.0f : 80.0f)));
            qp->setValueNotifyingHost (qp->convertTo0to1 (next));
            hover = qDrag; repaint();
            return;
        }
        if (drag < 0) return;
        const double gain = jlimit (-18.0, 18.0, ((plot.getCentreY() - e.position.y) / (plot.getHeight() * 0.5)) * 24.0);
        auto* gp = proc.apvts.getParameter (ids::gain[drag]);
        gp->setValueNotifyingHost (gp->convertTo0to1 ((float) gain));
        const double f = 20.0 * std::pow (1000.0, (e.position.x - plot.getX()) / plot.getWidth());
        const double* tab = drag == 0 ? n1081::kLfFreqs : drag == 1 ? n1081::kLmfFreqs : drag == 2 ? n1081::kHmfFreqs : n1081::kHfFreqs;
        const int cnt = drag == 1 || drag == 2 ? 10 : 5;
        int best = 0; for (int i = 1; i < cnt; ++i) if (std::abs (std::log (tab[i] / f)) < std::abs (std::log (tab[best] / f))) best = i;
        auto* fp = proc.apvts.getParameter (ids::freq[drag]);
        fp->setValueNotifyingHost (fp->convertTo0to1 ((float) best));
        repaint();
    }
    void mouseUp (const MouseEvent&) override
    {
        if (qDrag >= 0) { proc.apvts.getParameter (ids::q[qDrag])->endChangeGesture(); qDrag = -1; return; }
        if (drag >= 0) for (auto* id : { ids::gain[drag], ids::freq[drag] }) proc.apvts.getParameter (id)->endChangeGesture();
        drag = -1;
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        const int b = hit (e.position, 24.f);
        if (b < 0) return;
        auto* qp = proc.apvts.getParameter (ids::q[b]);
        const float cur = qp->convertFrom0to1 (qp->getValue());
        const float next = jlimit (0.25f, 4.0f, cur * std::exp (w.deltaY * (e.mods.isAltDown() ? 0.15f : 0.6f)));
        proc.qBack[b] = false;
        qp->beginChangeGesture(); qp->setValueNotifyingHost (qp->convertTo0to1 (next)); qp->endChangeGesture();
        hover = b; repaint();
    }
    void mouseDoubleClick (const MouseEvent& e) override        // double-click a dot: back to the hardware Q
    {
        const int b = hit (e.position);
        if (b < 0) return;
        auto* qp = proc.apvts.getParameter (ids::q[b]);
        qp->beginChangeGesture(); qp->setValueNotifyingHost (qp->convertTo0to1 (1.0f)); qp->endChangeGesture();
    }

private:
    static constexpr int kN = 4096;
    float xOf (double f) const { return plot.getX() + (float) (std::log (f / 20.0) / std::log (1000.0)) * plot.getWidth(); }
    float yOf (double db) const { return plot.getCentreY() - (float) (db / 24.0) * plot.getHeight() * 0.5f; }
    Point<float> dotPos (const n1081::Params& p, int b) const
    {
        const auto s = n1081::bandSpec (p, b);
        return { xOf (s.f0), jlimit (plot.getY() + 6, plot.getBottom() - 6, yOf (p.gainDb[b])) };
    }
    int hit (Point<float> pt, float radius = 12.f) const
    {
        const auto p = proc.currentParams();
        int best = -1; float bd = radius;
        for (int b = 0; b < 4; ++b) { const float d = dotPos (p, b).getDistanceFrom (pt); if (d < bd) { bd = d; best = b; } }
        return best;
    }
    void timerCallback() override
    {
        const int pos = proc.specPos.load();
        for (int i = 0; i < kN; ++i) {
            const float w = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) (kN - 1));
            fftData[i] = proc.spec[(pos - kN + i) & (N1081Processor::kSpecSize - 1)] * w;
        }
        std::fill (fftData + kN, fftData + 2 * kN, 0.f);
        fft.performFrequencyOnlyForwardTransform (fftData);
        for (int b = 0; b < kN / 2; ++b) {
            const float db = Decibels::gainToDecibels (fftData[b] * 4.0f / (float) kN, -120.f);
            smooth[b] = db > smooth[b] ? db : smooth[b] * 0.894f + db * 0.106f;  // fast rise, gentle fall (same speed at 60 redraws a second)
        }
        repaint();
    }
    N1081Processor& proc;
    dsp::FFT fft;
    float fftData[2 * kN] {}, smooth[kN / 2] {};
    Rectangle<float> plot;
    int hover = -1, drag = -1, qDrag = -1;
    float qStart = 1, yStart = 0;
};

// VU meter: cream face and needle. IN / OUT in VU (0 VU = +4 dBu); GR: the needle rests on 0 and falls with the gain reduction
class VuMeter : public Component
{
public:
    explicit VuMeter (N1081Processor& p) : proc (p) {}
    void reset() { level = proc.vuMode == 2 ? 0.0 : -20.0; repaint(); }
    void tick()
    {
        double target;
        if (proc.vuMode == 2) target = -proc.vuGr.load();
        else target = jlimit (-22.0, 4.0, 20.0 * std::log10 ((proc.vuMode == 0 ? proc.vuIn.load() : proc.vuOut.load()) + 1e-9) + n1081::kDbuOffset - 4.0);
        level += (target - level) * 0.16;                      // ~300 ms needle at 30 Hz
        repaint();
    }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colour (0xff1c2024)); g.fillRoundedRectangle (r, 6);
        g.setColour (Colours::white.withAlpha (0.10f)); g.drawRoundedRectangle (r.reduced (0.5f), 6, 1.0f);
        auto f = r.reduced (5.0f);
        g.setGradientFill (ColourGradient (col::vuFace.brighter (0.06f), 0, f.getY(), col::vuFace.darker (0.12f), 0, f.getBottom(), false));
        g.fillRoundedRectangle (f, 3);
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (f.toNearestInt());
        g.setGradientFill (ColourGradient (Colour (0x59ffd68c), f.getCentreX(), f.getBottom() + f.getHeight() * 0.05f,
                                           Colour (0x00ffd68c), f.getCentreX() + f.getWidth() * 0.75f, f.getBottom(), true));
        g.fillRect (f);
        const float R = f.getWidth() * 0.60f;
        const Point<float> c (f.getCentreX(), f.getY() + f.getHeight() * 0.36f + R * 0.80f);
        const float amin = -0.88f, amax = 0.88f;
        static const float vals[] = { -20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3 };
        static const float pos[]  = { 0.0f, 0.22f, 0.34f, 0.44f, 0.56f, 0.63f, 0.70f, 0.77f, 0.85f, 0.93f, 1.0f };
        auto angOf = [&] (float v) {
            float p = 0;
            if (v <= -20) p = 0; else if (v >= 3) p = 1;
            else for (int i = 0; i < 10; ++i) if (v <= vals[i + 1]) { p = pos[i] + (v - vals[i]) / (vals[i + 1] - vals[i]) * (pos[i + 1] - pos[i]); break; }
            return amin + (amax - amin) * p;
        };
        const Colour ink (0xff2b2116), red (0xffc0392b);
        { Path a; a.addCentredArc (c.x, c.y, R * 0.80f, R * 0.80f, 0, amin, angOf (0), true); g.setColour (ink); g.strokePath (a, PathStrokeType (1.2f)); }
        { Path a; a.addCentredArc (c.x, c.y, R * 0.805f, R * 0.805f, 0, angOf (0), amax, true); g.setColour (red); g.strokePath (a, PathStrokeType (4.0f)); }
        g.setFont (uiFont (9.0f, true));
        for (float v : vals) {
            const float a = angOf (v); const bool hot = v > 0;
            g.setColour (hot ? red : ink);
            g.drawLine (Line<float> (c.getPointOnCircumference (R * 0.80f, a), c.getPointOnCircumference (R * 0.88f, a)), 1.2f);
            g.drawText (hot ? "+" + String ((int) v) : String ((int) std::abs (v)), Rectangle<float> (24, 10).withCentre (c.getPointOnCircumference (R * 0.95f, a)), Justification::centred);
        }
        g.setColour (ink.withAlpha (0.55f));
        for (float p = 0.05f; p < 1.0f; p += 0.1f) { const float a = amin + (amax - amin) * p; g.drawLine (Line<float> (c.getPointOnCircumference (R * 0.80f, a), c.getPointOnCircumference (R * 0.835f, a)), 0.8f); }
        g.setColour (ink); g.setFont (uiFont (jlimit (10.0f, 16.0f, f.getHeight() * 0.2f), true));
        g.drawText (proc.vuMode == 2 ? "GR" : "VU", Rectangle<float> (60, 18).withCentre ({ f.getCentreX(), f.getY() + f.getHeight() * 0.66f }), Justification::centred);
        // needle
        const float na = angOf ((float) level);
        g.setColour (Colours::black.withAlpha (0.25f));
        g.drawLine (Line<float> (c.getPointOnCircumference (R * 0.40f, na).translated (1.5f, 1.5f), c.getPointOnCircumference (R * 0.90f, na).translated (1.5f, 1.5f)), 1.4f);
        g.setColour (Colour (0xff1a1410));
        g.drawLine (Line<float> (c.getPointOnCircumference (R * 0.40f, na), c.getPointOnCircumference (R * 0.90f, na)), 1.4f);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.28f), 0, f.getY(), Colours::transparentWhite, 0, f.getY() + f.getHeight() * 0.5f, false));
        g.fillRect (f.withHeight (f.getHeight() * 0.45f));
    }
private:
    N1081Processor& proc; double level = -20;
};

//==============================================================================
class EqPanel : public ModulePanel
{
public:
    static constexpr int kOutX = 704, kOutW = 102;           // OUTPUT column: the header tools use the same x and width
    static constexpr int kW = kOutX + kOutW + 14, kH = 446;
    static constexpr int kHc = 340;                          // height with concentric knobs (Settings > Layout)
    EqPanel (N1081Processor& p, KnobLnF& l) : ModulePanel (p, l), graph (p)
    {
        addAndMakeVisible (graph);
        auto db = [] (double v) { return signedDb (v, 1) + " dB"; };
        knob (inGain, ids::inGain, col::capGrey, false, db);
        knob (line, ids::line, col::capRed, true);
        knob (hpf, ids::hpf, col::capGrey, true);
        knob (lpf, ids::lpf, col::capGrey, true);
        const Colour caps[4] = { col::capBlue, col::capGrey, col::capGrey, col::capBlue };
        for (int b = 0; b < 4; ++b) {
            knob (freq[b], ids::freq[b], caps[b], true);
            knob (gain[b], ids::gain[b], col::capBlack.brighter (0.25f), false, db);
            button (alt[b], ids::alt[b], {});
            alt[b].getProperties().set ("icon", b == 0 ? 1 : b == 3 ? 2 : 3);
            alt[b].setTooltip (String (b == 0 || b == 3 ? "Click: shelf / peak" : "Click: wide / sharp (Hi-Q)")
                               + ".  Right-click: Q back to the original 1081 curve");
            // left-click: wide <-> sharp (shelf <-> peak); right-click: the band's Q back to the original
            alt[b].onSecondary = [this, b] { proc.qBack[b] = false; setQ (b, 1.0f); };
            knob (qk[b], ids::q[b], col::capGrey, false, [this, b] (double v) {
                auto prm = proc.currentParams(); prm.qMul[b] = v;
                const auto sp = n1081::bandSpec (prm, b);
                return sp.kind == n1081::Kind::Peak ? "Q " + String (sp.Q, 2) : String (v, 2) + "x"; });
            qk[b].setDoubleClickReturnValue (false, 1.0);
            qk[b].setTooltip ("Q range.  Double-click: back to the 1081 curve (right-click the button again to get this setting back)");
            qk[b].onClose = [this, b] { closeQ (b); };
        }
        knob (out, ids::out, col::capGrey, false, db);
        button (eqIn, ids::eqIn, "EQ");
        eqIn.getProperties().set ("lamp", true);
        eqIn.setTooltip ("EQ on / off (INPUT and OUTPUT are part of the EQ)");
        // channel: phase and STEREO / LEFT / RIGHT / MID / SIDE, for the whole strip (outside the EQ's dark area)
        button (phase, ids::phase, String (CharPointer_UTF8 ("\xc3\x98")));
        phase.setTooltip ("Phase (polarity) invert, whole channel");
        chMode.setTooltip ("What the whole strip works on: stereo, left, right, mid or side");
        chMode.onClick = [this] { modeMenu(); };
        addAndMakeVisible (chMode);
        syncChannel();

        // concentric pairs for the compact layout: frequency = outer ring, gain = centre cap; HPF ring + LPF cap
        concentric (cHpf, cLpf, ids::hpf, ids::lpf, col::capGrey, col::capGrey.darker (0.25f), true, true);
        for (int b = 0; b < 4; ++b) concentric (cFreq[b], cGain[b], ids::freq[b], ids::gain[b], caps[b], col::capBlack.brighter (0.25f), true, false, {}, db);

        // every knob as Flexiverb's channel strip compressor knobs: printed numbers around it, its name underneath
        auto every = [] (double lo, double hi, double lab, double tick, bool plus) {
            Marks m;
            for (double v = lo; v <= hi + 1e-6; v += tick) {
                const double k = std::fmod (v - lo, lab);
                const bool l = std::abs (k) < 1e-6 || std::abs (k - lab) < 1e-6;
                m.push_back ({ v, l ? (plus && v > 0 ? "+" : "") + String ((int) std::round (v)) : String() });
            }
            return m; };
        auto shortHz = [] (double f) {                  // 8k2 instead of 8.2k: narrower numbers, bigger knobs
            if (f < 1000) return String ((int) f);
            const int k = (int) (f / 1000.0), d = (int) std::round (std::fmod (f, 1000.0) / 100.0);
            return String (k) + "k" + (d > 0 ? String (d) : String());
        };
        auto table = [shortHz] (const double* t, int n, int labelEvery, bool off) {
            Marks m; if (off) m.push_back ({ 0.0, "OFF" });
            for (int i = 0; i < n; ++i) m.push_back ({ (double) (i + (off ? 1 : 0)), i % labelEvery == 0 ? shortHz (t[i]) : String() });
            return m; };
        Marks lineM; for (int i = 0; i < n1081::kLineGainSteps; ++i) lineM.push_back ({ (double) i, i % 2 == 0 ? signedDb (n1081::lineGainDb (i)) : String() });
        const auto gainM = every (-18, 18, 6, 3, true);
        const double* tabs[4] = { n1081::kLfFreqs, n1081::kLmfFreqs, n1081::kHmfFreqs, n1081::kHfFreqs };
        const int cnt[4] = { 5, 10, 10, 5 };
        flexKnob (inGain, "INPUT", every (-24, 24, 12, 6, true));
        flexKnob (line, "GAIN", lineM);
        flexKnob (hpf, "HIGH PASS", table (n1081::kHpfFreqs, 5, 1, true));
        flexKnob (lpf, "LOW PASS", table (n1081::kLpfFreqs, 5, 1, true));
        flexPair (cHpf, cLpf, "HP / LP", table (n1081::kHpfFreqs, 5, 1, true), table (n1081::kLpfFreqs, 5, 2, true));
        for (int b = 0; b < 4; ++b) {
            const int le = cnt[b] == 10 ? 2 : 1;
            flexKnob (freq[b], "FREQ", table (tabs[b], cnt[b], le, false));
            flexKnob (gain[b], "GAIN", gainM);
            flexPair (cFreq[b], cGain[b], "FREQ / GAIN", table (tabs[b], cnt[b], le, false), every (-18, 18, 9, 9, true));
        }
        flexKnob (out, "OUTPUT", every (-24, 24, 12, 6, true));
        arrows (26, 104);
        setSize (kW, kH);
    }
    ~EqPanel() override { releaseAttachments(); }
    Rectangle<int> toolArea() const { return { kOutX, 14, kOutW, 112 }; }
    void refresh() { for (int b = 0; b < 4; ++b) qk[b].updateText(); resized(); repaint(); }

    void paint (Graphics& g) override
    {
        paintPanel (g, col::panel.brighter (0.06f), col::panelDark, {}, true);
        g.setColour (col::legend); g.setFont (uiFont (30.f, true)); g.drawText ("1081+", 26, 22, 120, 34, Justification::left);
        g.setFont (uiFont (11.f, false)); g.setColour (col::dim);
        g.drawText ("CHANNEL AMPLIFIER", 26, 60, 130, 14, Justification::left);
        g.drawText ("CIRCUIT MODEL", 26, 76, 130, 14, Justification::left);
    }

    void resized() override
    {
        rows.clear(); captions.clear();
        const bool cmp = proc.compactEq;
        for (auto* c : std::initializer_list<Component*> { &hpf, &lpf, &freq[0], &freq[1], &freq[2], &freq[3], &gain[0], &gain[1], &gain[2], &gain[3] }) c->setVisible (! cmp);
        for (auto* c : std::initializer_list<Component*> { &cHpf, &cLpf, &cFreq[0], &cFreq[1], &cFreq[2], &cFreq[3], &cGain[0], &cGain[1], &cGain[2], &cGain[3] }) c->setVisible (cmp);
        const int lower = cmp ? 0 : 36;                       // classic knobs: the controls sit at the bottom of the dark panels; the graph gets the room
        graph.setBounds (156, 14, kOutX - 156 - 8, 112 + lower);
        const int top = 138 + lower, h = getHeight() - top - 12;
        const int off = cmp ? jmax (0, (h - (kHc - top - 12)) / 2) : 0;     // compact knobs centred if the strip is taller
        (void) off;
        const int btnY = cmp ? h - 32 : 228;                                  // all shape / phase / EQ buttons on one line
        int x = 14;
        auto section = [&] (const String& t, int w) { Rectangle<int> r (x, top, w, h); rows.push_back ({ t, r }); x += w + 6; return r; };
        auto btn = [&] (Button& b, const Rectangle<int>& r) { b.setBounds (r.getCentreX() - kBtnW / 2, r.getY() + btnY, kBtnW, kBtnH); };
        // knob cells under each section title, above the button line; every knob the same size
        const int k0 = top + 20, kAll = btnY - (cmp ? 4 : 6) - 20;
        auto r = section ("INPUT", 102);
        line.setVisible (false);                              // INPUT is the line amplifier's gain now: one knob, 0 in the middle
        inGain.setBounds (r.getX(), k0 + kAll / 4, r.getWidth(), kAll / 2);      // centred in the column
        // the channel switches sit under the INPUT column, outside its dark area
        rows.back().r.setHeight (btnY - 6);
        phase.setBounds (r.getX(), r.getY() + btnY, kSmallW, kBtnH);
        chMode.setBounds (phase.getRight() + 4, r.getY() + btnY, r.getWidth() - kSmallW - 4, kBtnH);
        r = section ("FILTERS", 96);
        if (cmp) cHpf.setBounds (r.getX(), k0, r.getWidth(), kAll);
        else { hpf.setBounds (r.getX(), k0, r.getWidth(), kAll / 2); lpf.setBounds (r.getX(), k0 + kAll / 2, r.getWidth(), kAll / 2); }
        const char* titles[4] = { "LF", "LOW MID", "HIGH MID", "HF" };
        for (int b = 0; b < 4; ++b) {
            r = section (titles[b], 114);
            if (cmp) cFreq[b].setBounds (r.getX(), k0, r.getWidth(), kAll);
            else { freq[b].setBounds (r.getX(), k0, r.getWidth(), kAll / 2); gain[b].setBounds (r.getX(), k0 + kAll / 2, r.getWidth(), kAll / 2); }
            btn (alt[b], r);
            qk[b].setTextBoxStyle (Slider::TextBoxRight, true, 52, 18);
            qk[b].setBounds (r.getCentreX() - 42, r.getY() + btnY - 1, 84, 28);
            alt[b].setVisible (true); qk[b].setVisible (false);      // the picture is the Q control now (no Q knob)
        }
        r = Rectangle<int> (kOutX, top, kOutW, h); rows.push_back ({ "OUTPUT", r });
        out.setBounds (r.getX(), k0 + kAll / 4 - (cmp ? 0 : 8), r.getWidth(), kAll / 2);
        if (cmp) { flexEqualise ({ &inGain, &out }); flexEqualise ({ &cHpf, &cFreq[0], &cFreq[1], &cFreq[2], &cFreq[3] }); }
        else flexEqualise ({ &inGain, &hpf, &lpf, &freq[0], &freq[1], &freq[2], &freq[3], &gain[0], &gain[1], &gain[2], &gain[3], &out });
        if (! cmp)                                             // the same size as the compressor's knobs (the biggest in the plugin)
            for (auto* k : std::initializer_list<Slider*> { &inGain, &hpf, &lpf, &freq[0], &freq[1], &freq[2], &freq[3], &gain[0], &gain[1], &gain[2], &gain[3], &out })
                { flexInfo()[k].forceD = jmax (flexInfo()[k].forceD, 55.6f); k->repaint(); }
        btn (eqIn, r);
        eqIn.setButtonText ("EQ");
    }
    // y of the button line (EQ on/off): the compressor's COMP sits at the same height
    static int switchY (bool cmp, int panelH) { const int top = 138 + (cmp ? 0 : 36), h = panelH - top - 12; return top + (cmp ? h - 32 : 228); }
    // EQ off: INPUT and OUTPUT are out of the chain, shown greyed
    void syncEqIn()
    {
        const bool on = proc.apvts.getRawParameterValue (ids::eqIn)->load() > 0.5f;
        for (auto* k : { &inGain, &out }) if (k->isEnabled() != on) { k->setEnabled (on); k->setAlpha (on ? 1.0f : 0.35f); }
        syncChannel();
    }
    void syncChannel()
    {
        static const char* t[5] = { "STEREO", "LEFT", "RIGHT", "MID", "SIDE" };
        const int m = jlimit (0, 4, (int) proc.apvts.getRawParameterValue (ids::chMode)->load());
        if (chMode.getButtonText() != t[m]) chMode.setButtonText (t[m]);
        chMode.setToggleState (m != 0, dontSendNotification);
    }

private:
    RangedAudioParameter* qParam (int b) const { return proc.apvts.getParameter (ids::q[b]); }
    float qNow (int b) const { auto* q = qParam (b); return q->convertFrom0to1 (q->getValue()); }
    void setQ (int b, float v) { auto* q = qParam (b); q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (v)); q->endChangeGesture(); }
    void modeMenu()
    {
        static const char* t[5] = { "Stereo", "Left", "Right", "Mid", "Side" };
        auto* prm = proc.apvts.getParameter (ids::chMode);
        const int cur = jlimit (0, 4, (int) proc.apvts.getRawParameterValue (ids::chMode)->load());
        PopupMenu m; m.setLookAndFeel (&getLookAndFeel());
        for (int i = 0; i < 5; ++i) m.addItem (i + 1, t[i], true, i == cur);
        Component::SafePointer<EqPanel> safe (this);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&chMode), [safe, prm] (int r) {
            if (safe == nullptr || r <= 0) return;
            prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->convertTo0to1 ((float) (r - 1))); prm->endChangeGesture();
            safe->syncChannel();
        });
    }
    void openQ (int b)
    {
        if (proc.qOpen[b]) return;
        proc.qOpen[b] = true;
        if (std::abs (qNow (b) - 1.0f) < 0.005f && std::abs (proc.qLast[b] - 1.0f) > 0.005f) setQ (b, proc.qLast[b]);   // the user's last range
        qk[b].updateText(); resized(); repaint();
    }
    void closeQ (int b)
    {
        if (std::abs (qNow (b) - 1.0f) > 0.005f) proc.qLast[b] = qNow (b);       // remembered for the next right-click
        setQ (b, 1.0f);
        proc.qOpen[b] = false;
        resized(); repaint();
    }

    Graph graph;
    FineKnob inGain, line, hpf, lpf, out, freq[4], gain[4], cHpf, cFreq[4];
    CentreKnob cLpf, cGain[4];
    QKnob qk[4];
    CurveButton alt[4];
    TextButton eqIn, phase, chMode;
};

//==============================================================================
// Dynamics: compressor (2254 diode bridge, VCA = PlateVerb's clean VCA, or the Neve 88R) and the 88R gate in one panel

// the preset menu: rebuilt each time it opens, so new user presets show up at once
class PresetBox : public ComboBox
{
public:
    std::function<void()> onBuild;
    void showPopup() override { if (onBuild) onBuild(); ComboBox::showPopup(); }
};

class DynPanel : public ModulePanel, private Timer
{
public:
    static constexpr int kW = 549;                 // five columns of 105 px: every knob full size
    std::function<void()> onGateOrder;                   // flip gate before / after the compressor
    std::function<bool()> gateFirst;
    // drag the panel by its top strip to the other side of the EQ
    std::function<void (const MouseEvent&)> onDragStart, onDragMove, onDragEnd;
    DynPanel (N1081Processor& p, KnobLnF& l) : ModulePanel (p, l), vu (p)
    {
        type.addItemList ({ "2254", "VCA", "88R" }, 1);
        type.getProperties().set ("button", true);
        type.setColour (ComboBox::textColourId, col::ink);
        type.setTooltip ("Compressor type");
        addAndMakeVisible (type);
        typeAtt = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, ids::cModel, type);
        type.onChange = [this] { layoutModel(); };

        // compressor on / off: the word COMP in the lower right corner, at the height of the EQ's EQ
        button (compIn, ids::cIn, "COMP");
        compIn.getProperties().set ("lamp", true);
        compIn.setTooltip ("Compressor on / off");
        addAndMakeVisible (vu);
        vu.setInterceptsMouseClicks (false, false);         // the header (VU included) drags the panel
        const char* vn[3] = { "IN", "OUT", "GR" };
        const char* vt[3] = { "VU: compressor input level", "VU: compressor output level", "VU: gain reduction" };
        for (int i = 0; i < 3; ++i) {
            vuKey[i].setButtonText (vn[i]); vuKey[i].setTooltip (vt[i]);
            vuKey[i].onClick = [this, i] { proc.vuMode = i; syncVu(); vu.reset(); };
            vuKey[i].getProperties().set ("text", true);
            addAndMakeVisible (vuKey[i]);
        }

        const Colour dark = col::capGrey.darker (0.35f), blue = col::capBlue, grey = col::capGrey;
        auto num = [] (double v) { return signedDb (v, 1) + " dB"; };
        auto pct = [] (double v) { return String ((int) std::round (v)) + "%"; };
        // shared by all three types: clean INPUT first in the chain, MIX, sidechain high-pass
        knob (mixK, ids::cMix, grey, false, pct);
        knob (scK, ids::cSc, dark, true, [] (double v) { const int i = jlimit (0, 6, (int) std::round (v)); return i == 0 ? String ("OFF") : String ((int) n1081::kScHpf[i]) + " Hz"; });
        scK.setTooltip ("Sidechain high-pass (up to 400 Hz): keeps the low end from pumping the compressor");
        knob (drvK, ids::cDrive, grey, false, num);
        drvK.setTooltip ("Clean input gain into the compressor (first in its chain)");
        // 2254: original controls + attack knob (5 ms = the original), make-up gain = the 2254's own (modelled)
        knob (kThr, ids::kThr, blue, true, [] (double v) { return signedDb (n1081::compThrDbu ((int) std::round (v))) + " dBu"; });
        knob (kRatio, ids::kRatio, dark, true, [] (double v) { const char* t[5] = { "1.5:1", "2:1", "3:1", "4:1", "6:1" }; return String (t[jlimit (0, 4, (int) std::round (v))]); });
        knob (kAtkK, ids::kAtk, grey, false, [] (double v) { return timeText (v); });
        kAtkK.setTooltip ("Attack. The original 2254 is fixed at 5 ms (double-click); FAST makes it 30 % of this");
        knob (kRec, ids::kRec, grey, true, [] (double v) { const char* t[4] = { "400 ms", "800 ms", "1.5 s", "AUTO" }; return String (t[jlimit (0, 3, (int) std::round (v))]); });
        kRec.setTooltip ("Release (the 2254's recovery switch): 400 ms, 800 ms, 1.5 s or AUTO");
        knob (kGain, ids::kGain, grey, true, [] (double v) { return signedDb (n1081::compGainDb ((int) std::round (v))) + " dB"; });
        kGain.setTooltip ("Make-up gain: the 2254's class A amplifier and output transformer (modelled), 0 ... +20 dB");
        knob (kLim, ids::kLimLvl, grey, true, [] (double v) { return signedDb (n1081::limThrDbu ((int) std::round (v))) + " dBu"; });
        kLim.setTooltip ("Limiter level in dBu");
        knob (kLimRec, ids::kLimRec, dark, true, [] (double v) { const char* t[4] = { "100 ms", "200 ms", "800 ms", "AUTO" }; return String (t[jlimit (0, 3, (int) std::round (v))]); });
        kLimRec.setTooltip ("Limiter recovery");
        button (kComp, ids::kComp, "COMP");
        button (kFast, ids::kFast, "FAST");
        button (kLimit, ids::kLim, "LIMIT");
        // VCA: clean input and output, VINTAGE with an amount
        knob (vThr, ids::pThr, blue, false, num);
        knob (vRatio, ids::pRatio, dark, false, [] (double v) { return String (v, 1) + ":1"; });
        knob (vAtk, ids::pAtk, grey, false, [] (double v) { return timeText (v); });
        knob (vRel, ids::pRel, grey, false, [] (double v) { return timeText (v); });
        knob (vMk, ids::pMk, grey, false, num);
        vMk.setTooltip ("Clean output gain");
        // VINTAGE: one button; clicking it opens its own list (Off or how much warmth), lit when on
        vTone.setTooltip ("Vintage warmth: click for Off or the amount (100 % = the original Vintage)");
        vTone.onClick = [this] { vintageMenu(); };
        addAndMakeVisible (vTone);
        syncVintage();
        // 88R: the console's controls (no attack knob: adaptive attack, FAST switch), make-up gain at the end
        auto* rPadP = proc.apvts.getRawParameterValue (ids::rPad);
        knob (rThr, ids::rThr, blue, false, [rPadP] (double v) { return signedDb (v - (rPadP->load() > 0.5f ? 20.0 : 0.0), 1) + " dBu"; });
        rThr.setTooltip ("Threshold in dBu, +20 ... -10 (with -20 dB: 0 ... -30)");
        knob (rRatio, ids::rRatio, dark, false, [] (double v) { return v >= 29.95 ? String ("inf") : String (v, 1) + ":1"; });
        knob (rRel, ids::rRel, grey, false, [] (double v) { return timeText (v); });
        rRel.setTooltip ("Release 30 ms ... 3 s; AUTO: programme dependent release");
        knob (rGain, ids::rGain, grey, false, num);
        rGain.setTooltip ("Make-up gain 0 ... +30 dB");
        button (rFast, ids::rFast, "FAST");
        rFast.setTooltip ("Fast attack: anything more than 4 dB over the threshold is caught in 0.1 ms");
        button (rAuto, ids::rAuto, "AUTO");
        button (rPad, ids::rPad, "-20 dB");
        rPad.onStateChange = [this] { rThr.updateText(); };
        // gate (88R gate / expander)
        onOff (gIn, ids::gIn);
        auto* gPadP = proc.apvts.getRawParameterValue (ids::gPad);
        knob (gThr, ids::gThr, blue, false, [gPadP] (double v) { return signedDb (v - (gPadP->load() > 0.5f ? 40.0 : 0.0), 1) + " dBu"; });
        gThr.setTooltip ("Threshold in dBu, -25 ... +15 (with -40 dB: -65 ... -25)");
        knob (gRange, ids::gRange, dark, false, [] (double v) { return String (v, 1) + " dB"; });
        knob (gRel, ids::gRel, grey, false, [] (double v) { return timeText (v); });
        knob (gHyst, ids::gHyst, dark, false, [] (double v) { return v < 0.1 ? String ("EXP") : String (v, 1) + " dB"; });
        gHyst.setTooltip ("Hysteresis 0 ... 25 dB; fully down = 1:2 expander");
        button (gFast, ids::gFast, "FAST");
        gFast.setTooltip ("Attack 500 us, FAST: 50 us");
        button (gPad, ids::gPad, "-40 dB");
        gPad.onStateChange = [this] { gThr.updateText(); };
        gOrder.setTooltip ("Gate before (PRE) or after (POST) the compressor");
        gOrder.onClick = [this] { if (onGateOrder) onGateOrder(); };
        gOrder.setButtonText ("POST");
        addAndMakeVisible (gOrder);

        // the knobs as Flexiverb's channel strip compressor: printed numbers around them, nested pairs with an inner ring
        auto steps = [] (int n, std::function<String (int)> f) { Marks m; for (int i = 0; i < n; ++i) m.push_back ({ (double) i, f (i) }); return m; };
        auto every = [] (double lo, double hi, double lab, double tick, bool plus) {
            Marks m;
            for (double v = lo; v <= hi + 1e-6; v += tick) {
                const double k = std::fmod (v - lo, lab);
                const bool l = std::abs (k) < 1e-6 || std::abs (k - lab) < 1e-6;
                m.push_back ({ v, l ? (plus && v > 0 ? "+" : "") + String ((int) std::round (v)) : String() });
            }
            return m; };
        flexKnob (mixK, "MIX", every (0, 100, 20, 10, false));
        flexKnob (scK, "SC HPF", { { 0, "OFF" }, { 1, "50" }, { 2, "80" }, { 3, "120" }, { 4, "160" }, { 5, "250" }, { 6, "400" } });
        flexKnob (drvK, "INPUT", every (-24, 24, 12, 6, true));
        flexKnob (kThr, "THRESHOLD", steps (16, [] (int i) { return i % 5 == 0 ? signedDb (n1081::compThrDbu (i)) : String(); }));
        flexKnob (kRatio, "RATIO", { { 0, "1.5" }, { 1, "2" }, { 2, "3" }, { 3, "4" }, { 4, "6" } });
        flexKnob (kAtkK, "ATTACK ms", { { 0.5, "0.5" }, { 1, "1" }, { 2, "2" }, { 5, "5" }, { 10, "10" }, { 20, "20" }, { 50, "50" } });
        flexKnob (kRec, "RELEASE", { { 0, "400ms" }, { 1, "800ms" }, { 2, "1.5s" }, { 3, "AUTO" } });
        flexKnob (kGain, "MAKEUP", steps (11, [] (int i) { return i % 2 == 0 ? String ((int) n1081::compGainDb (i)) : String(); }));
        flexKnob (kLim, "LIMIT", steps (9, [] (int i) { return i % 2 == 0 ? signedDb (n1081::limThrDbu (i)) : String(); }));
        flexKnob (kLimRec, "LIMIT REC", { { 0, "100ms" }, { 1, "200ms" }, { 2, "800ms" }, { 3, "AUTO" } });
        flexKnob (vThr, "THRESHOLD", every (-80, 0, 20, 10, false));
        flexKnob (vRatio, "RATIO", { { 1, "1" }, { 2, "2" }, { 4, "4" }, { 10, "10" }, { 20, "20" } });
        flexKnob (vAtk, "ATTACK ms", { { 0.02, ".02" }, { 0.1, "0.1" }, { 1, "1" }, { 10, "10" }, { 100, "100" }, { 300, "300" } });
        flexKnob (vRel, "RELEASE", { { 20, "20ms" }, { 100, "100ms" }, { 500, "500ms" }, { 2000, "2s" }, { 10000, "10s" } });
        flexKnob (vMk, "OUTPUT", every (-24, 24, 12, 6, true));
        flexKnob (rThr, "THRESHOLD", every (-10, 20, 10, 5, true));
        flexKnob (rRatio, "RATIO", { { 1, "1" }, { 2, "2" }, { 4, "4" }, { 10, "10" }, { 30, "inf" } });
        flexKnob (rRel, "RELEASE", { { 30, "30ms" }, { 100, "100ms" }, { 1000, "1s" }, { 3000, "3s" } });
        flexKnob (rGain, "MAKEUP", every (0, 30, 10, 5, false));
        flexKnob (gThr, "THRESHOLD", every (-25, 15, 10, 5, true));
        flexKnob (gRange, "RANGE", every (0, 60, 20, 10, false));
        flexKnob (gRel, "RELEASE", { { 10, "10ms" }, { 100, "100ms" }, { 1000, "1s" }, { 3000, "3s" } });
        flexKnob (gHyst, "HYST", every (0, 25, 5, 5, false));

        for (auto* b : std::initializer_list<Button*> { &kComp, &kFast, &kLimit, &vTone, &rFast, &rAuto, &rPad, &gIn, &gFast, &gPad, &gOrder })
            b->getProperties().set ("text", true);

        arrows (14, 44);
        setSize (kW, EqPanel::kHc);
        syncVu();
        layoutModel();
        startTimerHz (30);
    }
    ~DynPanel() override { typeAtt.reset(); releaseAttachments(); }
    void syncVu() { for (int i = 0; i < 3; ++i) vuKey[i].setToggleState (proc.vuMode == i, dontSendNotification); vu.repaint(); }

    void paint (Graphics& g) override
    {
        const char* names[3] = { "2254", "VCA", "88R" };
        paintPanel (g, col::comp.brighter (0.05f), col::compDark, names[model()]);
        g.setColour (col::legend); g.setFont (uiFont (14.f, true));
        g.drawText ("GATE", gateTitle, Justification::left);
        const float a = proc.gateAtten.load();
        const auto bar = gateBar.toFloat();
        g.setColour (col::well); g.fillRoundedRectangle (bar, 3);
        const float frac = jlimit (0.f, 1.f, a / jmax (1.f, proc.apvts.getRawParameterValue (ids::gRange)->load()));
        g.setColour (col::lampOn.withAlpha (0.85f)); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac).reduced (2), 2);
        const bool open = proc.apvts.getRawParameterValue (ids::gIn)->load() > 0.5f && a < 1.0f;
        g.setColour (open ? Colour (0xff7fc97f) : col::well.brighter (0.2f));
        g.fillEllipse (Rectangle<float> (9, 9).withCentre ({ bar.getRight() - 9, bar.getCentreY() }));
    }

    void layoutModel()
    {
        const int m = model();
        for (auto* c : std::initializer_list<Component*> { &kThr, &kRatio, &kAtkK, &kRec, &kGain, &kLim, &kLimRec, &kComp, &kFast, &kLimit }) c->setVisible (m == 0);
        for (auto* c : std::initializer_list<Component*> { &vThr, &vRatio, &vAtk, &vRel, &vMk, &vTone }) c->setVisible (m == 1);
        for (auto* c : std::initializer_list<Component*> { &rThr, &rRatio, &rRel, &rGain, &rFast, &rAuto, &rPad }) c->setVisible (m == 2);
        resized(); repaint();
    }

    void resized() override
    {
        rows.clear(); captions.clear();
        const int m = model();
        const int h = getHeight();
        // header: title and type on the left; the VU in the middle with IN / OUT / GR
        compIn.setBounds (kW - 20 - kBtnW, EqPanel::switchY (proc.compactEq, h), kBtnW, kBtnH);
        type.setBounds (14, 44, 66, 24);
        const int vh = 64, vw = 160, vx = (kW - vw) / 2 - 8, vy = 8;
        vu.setBounds (vx, vy, vw, vh);
        for (int i = 0; i < 3; ++i) vuKey[i].setBounds (vx + vw + 6, vy + i * 21, kSmallW, 21);

        // INPUT first, the make-up / output last; every knob on its own and full size. A row's knobs share its width.
        const int x0 = 12, W = kW - 24;
        auto cellN = [&] (int n, int c, int y, int hh) { const int w = W / n; return Rectangle<int> (x0 + c * w, y, w, hh); };
        const int sy = vy + vh + 6;                                   // the type's switches, above the knobs
        const int top = sy + 24, gHead = 26;
        const int R = jmax (50, ((h - 10) - top - 2 - 8 - gHead) / 3);  // two compressor rows and the gate row: same height
        std::vector<Component*> row1, row2;
        if (m == 0)      { row1 = { &drvK, &kThr, &kRatio, &kAtkK, &kRec }; row2 = { &kLim, &kLimRec, &mixK, &scK, &kGain }; }
        else if (m == 1) { row1 = { &drvK, &vThr, &vRatio, &vAtk, &vRel }; row2 = { &mixK, &scK, &vMk }; }
        else             { row1 = { &drvK, &rThr, &rRatio, &rRel };         row2 = { &mixK, &scK, &rGain }; }
        const int n1 = (int) row1.size(), n2 = (int) row2.size();
        for (int c = 0; c < n1; ++c) row1[(size_t) c]->setBounds (cellN (n1, c, top, R));
        for (int c = 0; c < n2; ++c) row2[(size_t) c]->setBounds (cellN (n2, c, top + R, R));
        // switches above the knob they belong to
        auto sw = [&] (Button& b, int n, int c, int w) { b.setBounds (cellN (n, c, sy, 24).getCentreX() - w / 2, sy, w, 22); };
        if (m == 0)      { sw (kComp, 5, 1, 56); sw (kFast, 5, 3, 56); sw (kLimit, 5, 0, 56); }
        else if (m == 1) { sw (vTone, 5, 0, 104); }
        else             { sw (rPad, 4, 1, 56); sw (rFast, 4, 2, 48); sw (rAuto, 4, 3, 48); }
        const int cBottom = top + 2 * R + 2;
        rows.push_back ({ {}, { 10, sy - 2, kW - 20, cBottom - sy + 2 } });

        const int gy = cBottom + 6;
        Rectangle<int> gbox (10, gy, kW - 20, jmax (0, h - 10 - gy)); rows.push_back ({ {}, gbox });
        gIn.setBounds (16, gy + 3, kSmallW, 22);
        gateTitle = { 16 + kSmallW + 6, gy + 3, 44, 22 };
        gOrder.setBounds (kW - 16 - 44, gy + 3, 44, 22);
        gateBar = { gateTitle.getRight() + 2, gy + 7, gOrder.getX() - 6 - gateTitle.getRight() - 2, 14 };
        const int gt = gy + gHead;
        gThr.setBounds (cellN (5, 0, gt, R)); gRange.setBounds (cellN (5, 1, gt, R));
        gRel.setBounds (cellN (5, 2, gt, R)); gHyst.setBounds (cellN (5, 3, gt, R));
        // -40 dB and FAST at the top of the last column: COMP has the lower right corner
        const auto c4 = cellN (5, 4, gt, R);
        if (compIn.getY() - gt >= 2 * 24 + 8) { gPad.setBounds (c4.getCentreX() - 28, gt + 2, 56, 24); gFast.setBounds (c4.getCentreX() - 28, gt + 28, 56, 24); }
        else { gPad.setBounds (c4.getX() + 1, gt + 2, 50, 24); gFast.setBounds (c4.getX() + 53, gt + 2, 50, 24); }

        // bigger printed numbers (at least the EQ's), one size for the whole panel; every knob the same size
        const float np = jlimit (9.0f, 11.5f, (float) R * 0.12f);
        flexNumbers ({ &mixK, &scK, &drvK, &kThr, &kRatio, &kAtkK, &kRec, &kGain, &kLim, &kLimRec, &vThr, &vRatio, &vAtk, &vRel, &vMk,
                       &rThr, &rRatio, &rRel, &rGain, &gThr, &gRange, &gRel, &gHyst }, np);
        if (m == 0)      flexEqualise ({ &drvK, &kThr, &kRatio, &kAtkK, &kRec, &kLim, &kLimRec, &mixK, &scK, &kGain, &gThr, &gRange, &gRel, &gHyst });
        else if (m == 1) flexEqualise ({ &drvK, &vThr, &vRatio, &vAtk, &vRel, &mixK, &scK, &vMk, &gThr, &gRange, &gRel, &gHyst });
        else             flexEqualise ({ &drvK, &rThr, &rRatio, &rRel, &mixK, &scK, &rGain, &gThr, &gRange, &gRel, &gHyst });
    }

    // the top strip (above the VU, not on a control) drags the panel
    void mouseMove (const MouseEvent& e) override { setMouseCursor (onStrip (e) ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor); }
    void mouseDown (const MouseEvent& e) override { dragging = onStrip (e); if (dragging && onDragStart) onDragStart (e); }
    void mouseDrag (const MouseEvent& e) override { if (dragging && onDragMove) onDragMove (e); }
    void mouseUp (const MouseEvent& e) override { if (dragging && onDragEnd) onDragEnd (e); dragging = false; }

private:
    bool onStrip (const MouseEvent& e) const { return e.y < 74; }
    void timerCallback() override
    {
        vu.tick();
        syncVintage();
        const String t = gateFirst && gateFirst() ? "PRE" : "POST";
        if (gOrder.getButtonText() != t) gOrder.setButtonText (t);
        repaint (gateBar.expanded (4));
    }
    int model() const { return jlimit (0, 2, type.getSelectedItemIndex()); }
    static constexpr const char* kWarmNames[7] = { "25%", "50%", "75%", "100%", "125%", "150%", "200%" };
    void syncVintage()
    {
        const bool on = proc.apvts.getRawParameterValue (ids::pTone)->load() > 0.5f;
        const int a = jlimit (0, 6, (int) proc.apvts.getRawParameterValue (ids::pWarm)->load());
        const String t = on ? "VINTAGE " + String (kWarmNames[a]) : String ("VINTAGE");
        if (vTone.getButtonText() != t) vTone.setButtonText (t);
        vTone.setToggleState (on, dontSendNotification);
    }
    void vintageMenu()
    {
        const bool on = proc.apvts.getRawParameterValue (ids::pTone)->load() > 0.5f;
        const int a = jlimit (0, 6, (int) proc.apvts.getRawParameterValue (ids::pWarm)->load());
        PopupMenu m; m.setLookAndFeel (&getLookAndFeel());
        m.addItem (1, "Off", true, ! on);
        for (int i = 0; i < 7; ++i) m.addItem (10 + i, kWarmNames[i], true, on && a == i);
        Component::SafePointer<DynPanel> safe (this);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&vTone), [safe] (int r) {
            if (safe == nullptr || r <= 0) return;
            auto set = [safe] (const char* id, float v) { auto* q = safe->proc.apvts.getParameter (id); q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (v)); q->endChangeGesture(); };
            if (r == 1) set (ids::pTone, 0.0f);
            else { set (ids::pWarm, (float) (r - 10)); set (ids::pTone, 1.0f); }
            safe->syncVintage();
        });
    }

    VuMeter vu;
    TextButton vuKey[3];
    ComboBox type;
    bool dragging = false;
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> typeAtt;
    TextButton compIn, kComp, kFast, kLimit, vTone, rFast, rAuto, rPad, gIn, gFast, gPad, gOrder;
    FineKnob mixK, scK, drvK, kThr, kRatio, kAtkK, kRec, kGain, kLim, kLimRec, vThr, vRatio, vAtk, vRel, vMk,
             rThr, rRatio, rRel, rGain, gThr, gRange, gRel, gHyst;
    Rectangle<int> gateTitle, gateBar;
};

//==============================================================================
// PRESETS for the whole strip: EQ only, compressor only, or the channel strip (EQ + compressor).
// Factory presets, and user presets saved as one file each in Documents / BD Plugins / 1081+ Presets
class StripPresets : public Component
{
public:
    explicit StripPresets (N1081Processor& p) : proc (p)
    {
        box.setTextWhenNothingSelected ("PRESETS");
        box.onBuild = [this] { buildMenu(); };
        box.onChange = [this] { const int id = box.getSelectedId(); box.setSelectedId (0, dontSendNotification); if (id > 0) chosen (id); };
        addAndMakeVisible (box);
    }
    void resized() override { box.setBounds (getLocalBounds()); }

private:
    enum Kind { KEq = 0, KComp = 1, KStrip = 2 };
    using Values = std::vector<std::pair<const char*, float>>;
    struct Preset { String name; Values values; };

    static const std::vector<const char*>& eqIds()
    {
        static const std::vector<const char*> v { ids::eqIn, ids::inGain, ids::out, ids::hpf, ids::lpf,
            ids::freq[0], ids::freq[1], ids::freq[2], ids::freq[3], ids::gain[0], ids::gain[1], ids::gain[2], ids::gain[3],
            ids::alt[0], ids::alt[1], ids::alt[2], ids::alt[3], ids::q[0], ids::q[1], ids::q[2], ids::q[3] };
        return v;
    }
    static const std::vector<const char*>& compIds()
    {
        static const std::vector<const char*> v { ids::cModel, ids::cIn, ids::cDrive, ids::cMix, ids::cSc, ids::kThr, ids::kRatio, ids::kRec, ids::kGain, ids::kAtk, ids::pWarm,
            ids::kFast, ids::kComp, ids::kLim, ids::kLimLvl, ids::kLimRec, ids::pThr, ids::pRatio, ids::pAtk, ids::pRel, ids::pMk, ids::pTone,
            ids::rThr, ids::rPad, ids::rRatio, ids::rFast, ids::rAtk, ids::rRel, ids::rAuto, ids::rGain,
            ids::gIn, ids::gThr, ids::gPad, ids::gRange, ids::gFast, ids::gRel, ids::gHyst };
        return v;
    }
    static std::vector<const char*> idsFor (int kind)
    {
        std::vector<const char*> v;
        if (kind != KComp) v = eqIds();
        if (kind != KEq) for (auto* i : compIds()) v.push_back (i);
        if (kind == KStrip) { v.push_back (ids::phase); v.push_back (ids::chMode); }
        return v;
    }

    // ---- factory presets
    // EQ: every EQ control is set (the rest at its default). hpf / lpf: 0 = off, 1... = 27/47/82/150/270 Hz and 18k/12k/8k2/5k6/3k9.
    // freq = index: LF 33/56/100/180/330, LOW MID 220 ... 1200, HIGH MID 1500 ... 8200, HF 3k3/4k7/6k8/10k/15k
    struct EqSet { int hpf = 0, lpf = 0; int f[4] { 2, 4, 5, 3 }; float g[4] { 0, 0, 0, 0 }; bool alt[4] { false, false, false, false }; };
    static Values eq (const EqSet& e)
    {
        Values v { { ids::eqIn, 1 }, { ids::inGain, 0 }, { ids::out, 0 }, { ids::hpf, (float) e.hpf }, { ids::lpf, (float) e.lpf } };
        for (int b = 0; b < 4; ++b) {
            v.push_back ({ ids::freq[b], (float) e.f[b] }); v.push_back ({ ids::gain[b], e.g[b] });
            v.push_back ({ ids::alt[b], e.alt[b] ? 1.0f : 0.0f }); v.push_back ({ ids::q[b], 1.0f });
        }
        return v;
    }
    static Values join (Values a, const Values& b) { a.insert (a.end(), b.begin(), b.end()); return a; }

    static EqSet eqVocal()    { EqSet e; e.hpf = 3; e.f[1] = 2; e.g[1] = -2; e.f[2] = 4; e.g[2] = 3; e.f[3] = 3; e.g[3] = 2; return e; }
    static EqSet eqAir()      { EqSet e; e.hpf = 3; e.f[1] = 0; e.g[1] = -1.5f; e.f[3] = 4; e.g[3] = 4; return e; }
    static EqSet eqKick()     { EqSet e; e.hpf = 1; e.f[0] = 1; e.g[0] = 4; e.alt[0] = true; e.f[1] = 3; e.g[1] = -4; e.alt[1] = true; e.f[2] = 4; e.g[2] = 3; return e; }
    static EqSet eqSnare()    { EqSet e; e.hpf = 3; e.f[0] = 3; e.g[0] = 2; e.alt[0] = true; e.f[1] = 7; e.g[1] = -2; e.f[2] = 6; e.g[2] = 3; e.f[3] = 3; e.g[3] = 2; return e; }
    static EqSet eqBass()     { EqSet e; e.hpf = 1; e.lpf = 2; e.f[0] = 2; e.g[0] = 3; e.f[1] = 1; e.g[1] = -3; e.f[2] = 0; e.g[2] = 3; return e; }
    static EqSet eqAcoustic() { EqSet e; e.hpf = 3; e.f[1] = 0; e.g[1] = -3; e.f[2] = 3; e.g[2] = 2; e.f[3] = 4; e.g[3] = 2; return e; }
    static EqSet eqElectric() { EqSet e; e.hpf = 3; e.lpf = 3; e.f[1] = 4; e.g[1] = -2; e.f[2] = 2; e.g[2] = 2; return e; }
    static EqSet eqOverhead() { EqSet e; e.hpf = 4; e.f[1] = 4; e.g[1] = -2; e.f[3] = 3; e.g[3] = 3; return e; }
    static EqSet eqPiano()    { EqSet e; e.hpf = 2; e.f[1] = 2; e.g[1] = -1.5f; e.f[2] = 5; e.g[2] = 1.5f; e.f[3] = 3; e.g[3] = 1.5f; return e; }
    static EqSet eqDrumBus()  { EqSet e; e.f[0] = 2; e.g[0] = 2; e.f[1] = 4; e.g[1] = -1.5f; e.f[3] = 3; e.g[3] = 2; return e; }
    static EqSet eqMixBus()   { EqSet e; e.f[0] = 1; e.g[0] = 1; e.f[3] = 4; e.g[3] = 1.5f; return e; }
    static EqSet eqPhone()    { EqSet e; e.hpf = 5; e.lpf = 5; e.f[2] = 0; e.g[2] = 6; e.alt[2] = true; return e; }

    // compressor: COMP on, clean INPUT at 0 dB, 2254 attack at the original 5 ms; the rest as listed
    static Values comp (Values v) { return join ({ { ids::cIn, 1 }, { ids::cDrive, 0 }, { ids::kAtk, 5.0f }, { ids::cMix, 100 } }, v); }
    static Values cVocal2254()  { return comp ({ { ids::cModel, 0 }, { ids::kComp, 1 }, { ids::kLim, 0 }, { ids::kThr, 6 }, { ids::kRatio, 2 }, { ids::kRec, 3 }, { ids::kGain, 3 }, { ids::kFast, 0 }, { ids::cSc, 2 } }); }
    static Values cDrum2254()   { return comp ({ { ids::cModel, 0 }, { ids::kComp, 1 }, { ids::kLim, 0 }, { ids::kThr, 8 }, { ids::kRatio, 1 }, { ids::kRec, 0 }, { ids::kGain, 2 }, { ids::kFast, 0 }, { ids::cSc, 3 }, { ids::cMix, 70 } }); }
    static Values cBass2254()   { return comp ({ { ids::cModel, 0 }, { ids::kComp, 1 }, { ids::kLim, 1 }, { ids::kLimLvl, 2 }, { ids::kLimRec, 1 }, { ids::kThr, 5 }, { ids::kRatio, 3 }, { ids::kRec, 1 }, { ids::kGain, 3 }, { ids::cSc, 0 } }); }
    static Values cMix2254()    { return comp ({ { ids::cModel, 0 }, { ids::kComp, 1 }, { ids::kLim, 0 }, { ids::kThr, 10 }, { ids::kRatio, 0 }, { ids::kRec, 3 }, { ids::kGain, 1 }, { ids::kFast, 0 }, { ids::cSc, 3 } }); }
    static Values cSmash2254()  { return comp ({ { ids::cModel, 0 }, { ids::kComp, 1 }, { ids::kLim, 0 }, { ids::kThr, 0 }, { ids::kRatio, 4 }, { ids::kRec, 0 }, { ids::kGain, 7 }, { ids::kFast, 1 }, { ids::cSc, 2 }, { ids::cMix, 35 } }); }
    static Values cLimit2254()  { return comp ({ { ids::cModel, 0 }, { ids::kComp, 0 }, { ids::kLim, 1 }, { ids::kLimLvl, 3 }, { ids::kLimRec, 1 }, { ids::kFast, 1 }, { ids::kGain, 0 } }); }
    static Values cGlueVca()    { return comp ({ { ids::cModel, 1 }, { ids::pThr, -18 }, { ids::pRatio, 2 }, { ids::pAtk, 30 }, { ids::pRel, 300 }, { ids::pMk, 2 }, { ids::pTone, 0 }, { ids::cSc, 3 } }); }
    static Values cVocalVca()   { return comp ({ { ids::cModel, 1 }, { ids::pThr, -24 }, { ids::pRatio, 3 }, { ids::pAtk, 5 }, { ids::pRel, 150 }, { ids::pMk, 4 }, { ids::pTone, 0 }, { ids::cSc, 2 } }); }
    static Values cDrumVca()    { return comp ({ { ids::cModel, 1 }, { ids::pThr, -20 }, { ids::pRatio, 4 }, { ids::pAtk, 30 }, { ids::pRel, 100 }, { ids::pMk, 3 }, { ids::pTone, 1 }, { ids::pWarm, 3 }, { ids::cSc, 3 }, { ids::cMix, 70 } }); }
    static Values cVocal88()    { return comp ({ { ids::cModel, 2 }, { ids::rPad, 0 }, { ids::rThr, -5 }, { ids::rRatio, 3 }, { ids::rFast, 0 }, { ids::rRel, 200 }, { ids::rAuto, 1 }, { ids::rGain, 4 }, { ids::cSc, 2 } }); }
    static Values cSnare88()    { return comp ({ { ids::cModel, 2 }, { ids::rPad, 0 }, { ids::rThr, 0 }, { ids::rRatio, 6 }, { ids::rFast, 1 }, { ids::rRel, 100 }, { ids::rAuto, 0 }, { ids::rGain, 5 }, { ids::cSc, 1 } }); }
    static Values cBass88()     { return comp ({ { ids::cModel, 2 }, { ids::rPad, 0 }, { ids::rThr, -5 }, { ids::rRatio, 4 }, { ids::rFast, 0 }, { ids::rRel, 300 }, { ids::rAuto, 0 }, { ids::rGain, 4 }, { ids::cSc, 0 } }); }
    static Values cMix88()      { return comp ({ { ids::cModel, 2 }, { ids::rPad, 0 }, { ids::rThr, 5 }, { ids::rRatio, 2 }, { ids::rFast, 0 }, { ids::rRel, 300 }, { ids::rAuto, 1 }, { ids::rGain, 2 }, { ids::cSc, 3 } }); }
    // channel strip: EQ + compressor, stereo, phase normal, gate off unless listed
    static Values strip (const EqSet& e, const Values& c, Values extra = {})
    {
        return join (join (join (eq (e), c), { { ids::gIn, 0 }, { ids::phase, 0 }, { ids::chMode, 0 } }), extra);
    }

    static const std::vector<Preset>& factory (int kind)
    {
        static const std::vector<Preset> e = {
            { "Vocal presence", eq (eqVocal()) },   { "Vocal air", eq (eqAir()) },        { "Kick punch", eq (eqKick()) },
            { "Snare crack", eq (eqSnare()) },      { "Bass definition", eq (eqBass()) }, { "Acoustic guitar", eq (eqAcoustic()) },
            { "Electric guitar", eq (eqElectric()) }, { "Drum overheads", eq (eqOverhead()) }, { "Piano", eq (eqPiano()) },
            { "Drum bus", eq (eqDrumBus()) },       { "Mix bus sheen", eq (eqMixBus()) }, { "Telephone", eq (eqPhone()) },
            { "Flat", eq (EqSet()) } };
        static const std::vector<Preset> c = {
            { "2254 - Vocal smooth", cVocal2254() }, { "2254 - Drum bus glue", cDrum2254() }, { "2254 - Bass even", cBass2254() },
            { "2254 - Mix bus", cMix2254() },        { "2254 - Parallel smash", cSmash2254() }, { "2254 - Peak limiter", cLimit2254() },
            { "VCA - Mix glue", cGlueVca() },        { "VCA - Vocal", cVocalVca() },           { "VCA - Drum bus vintage", cDrumVca() },
            { "88R - Vocal", cVocal88() },           { "88R - Snare", cSnare88() },             { "88R - Bass", cBass88() },
            { "88R - Mix bus", cMix88() } };
        static const std::vector<Preset> s = {
            { "Lead vocal (88R)", strip (eqVocal(), cVocal88()) },
            { "Vocal smooth (2254)", strip (eqAir(), cVocal2254()) },
            { "Kick (88R + gate)", strip (eqKick(), cSnare88(), { { ids::gIn, 1 }, { ids::gPad, 0 }, { ids::gThr, -10 }, { ids::gRange, 30 }, { ids::gRel, 120 }, { ids::gHyst, 3 }, { ids::gFast, 1 } }) },
            { "Snare (88R + gate)", strip (eqSnare(), cSnare88(), { { ids::gIn, 1 }, { ids::gPad, 0 }, { ids::gThr, -8 }, { ids::gRange, 20 }, { ids::gRel, 150 }, { ids::gHyst, 3 }, { ids::gFast, 1 } }) },
            { "Bass (2254)", strip (eqBass(), cBass2254()) },
            { "Acoustic guitar (VCA)", strip (eqAcoustic(), cVocalVca()) },
            { "Electric guitar (88R)", strip (eqElectric(), cBass88()) },
            { "Piano (2254)", strip (eqPiano(), cMix2254()) },
            { "Drum bus (2254)", strip (eqDrumBus(), cDrum2254()) },
            { "Drum bus vintage (VCA)", strip (eqDrumBus(), cDrumVca()) },
            { "Mix bus (88R)", strip (eqMixBus(), cMix88()) } };
        return kind == KEq ? e : kind == KComp ? c : s;
    }

    void apply (const Values& v)
    {
        for (auto& x : v)
            if (auto* q = proc.apvts.getParameter (x.first)) { q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (x.second)); q->endChangeGesture(); }
    }

    // ---- user presets (older compressor / gate presets open as compressor presets)
    static File userDir() { return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("BD Plugins").getChildFile ("1081+ Presets"); }
    static int kindOf (const File& f)
    {
        auto x = XmlDocument::parse (f);
        if (x == nullptr) return -1;
        if (x->hasTagName ("N1081DYN")) return KComp;
        if (x->hasTagName ("N1081PRESET")) return jlimit (0, 2, x->getIntAttribute ("kind", KStrip));
        return -1;
    }
    void scanUser()
    {
        for (auto& u : user) u.clear();
        auto f = userDir().findChildFiles (File::findFiles, false, "*.xml");
        struct ByName { static int compareElements (const File& a, const File& b) { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()); } } cmp;
        f.sort (cmp);
        for (auto& x : f) { const int k = kindOf (x); if (k >= 0) user[k].add (x); }
    }
    enum { kSave = 1, kFactory = 100, kUser = 1000, kDelete = 3000, kStride = 300 };
    void buildMenu()
    {
        box.clear (dontSendNotification);
        scanUser();
        auto* m = box.getRootMenu();
        const char* names[3] = { "EQ", "Compressor", "Channel strip (EQ + compressor)" };
        for (int k = 0; k < 3; ++k) {
            PopupMenu sub;
            sub.addSectionHeader ("FACTORY");
            const auto& list = factory (k);
            for (int i = 0; i < (int) list.size(); ++i) sub.addItem (kFactory + k * kStride + i, list[(size_t) i].name);
            sub.addSectionHeader ("USER");
            if (user[k].isEmpty()) sub.addItem (-1, "(none yet)", false);
            for (int i = 0; i < user[k].size(); ++i) sub.addItem (kUser + k * kStride + i, user[k][i].getFileNameWithoutExtension());
            m->addSubMenu (names[k], sub);
        }
        m->addSeparator();
        m->addItem (kSave + KEq, "Save EQ preset...");
        m->addItem (kSave + KComp, "Save compressor preset...");
        m->addItem (kSave + KStrip, "Save channel strip preset...");
        PopupMenu del; bool any = false;
        for (int k = 0; k < 3; ++k)
            for (int i = 0; i < user[k].size(); ++i) { del.addItem (kDelete + k * kStride + i, user[k][i].getFileNameWithoutExtension()); any = true; }
        m->addSubMenu ("Delete preset", del, any);
    }
    void chosen (int id)
    {
        if (id >= kSave && id <= kSave + 2) { askName (id - kSave); return; }
        auto split = [] (int v, int base, int& k, int& i) { k = (v - base) / kStride; i = (v - base) % kStride; return k >= 0 && k < 3; };
        int k = 0, i = 0;
        if (id >= kDelete) { if (split (id, kDelete, k, i) && i < user[k].size()) user[k][i].moveToTrash(); return; }
        if (id >= kUser)   { if (split (id, kUser, k, i) && i < user[k].size()) loadUser (user[k][i]); return; }
        if (id >= kFactory && split (id, kFactory, k, i) && i < (int) factory (k).size()) apply (factory (k)[(size_t) i].values);
    }
    void askName (int kind)
    {
        const char* what[3] = { "EQ", "compressor", "channel strip" };
        auto* w = new AlertWindow ("Save preset", "Name of the " + String (what[kind]) + " preset:", MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", {});
        w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
        w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        Component::SafePointer<StripPresets> safe (this);
        w->enterModalState (true, ModalCallbackFunction::create ([safe, w, kind] (int r) {
            const auto name = File::createLegalFileName (w->getTextEditorContents ("name").trim());
            if (r == 1 && safe != nullptr && name.isNotEmpty()) safe->saveUser (name, kind);
        }), true);
    }
    void saveUser (const String& name, int kind)
    {
        XmlElement x ("N1081PRESET"); x.setAttribute ("name", name); x.setAttribute ("kind", kind);
        for (auto* id : idsFor (kind)) if (auto* q = proc.apvts.getParameter (id)) {
            auto* e = x.createNewChildElement ("P"); e->setAttribute ("id", id); e->setAttribute ("v", q->convertFrom0to1 (q->getValue()));
        }
        userDir().createDirectory();
        x.writeTo (userDir().getChildFile (name + ".xml"));
    }
    void loadUser (const File& f)
    {
        auto x = XmlDocument::parse (f);
        if (x == nullptr) return;
        for (auto* e : x->getChildWithTagNameIterator ("P"))
            if (auto* q = proc.apvts.getParameter (e->getStringAttribute ("id"))) {
                q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 ((float) e->getDoubleAttribute ("v"))); q->endChangeGesture();
            }
    }

    N1081Processor& proc;
    PresetBox box;
    Array<File> user[3];
};

// settings: a small gear, light grey, brighter on hover
struct GearButton : public Button
{
    GearButton() : Button ("Settings") { setTooltip ("Settings"); }
    void paintButton (Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (2.0f);
        const auto c = r.getCentre(); const float ro = jmin (r.getWidth(), r.getHeight()) * 0.5f, ri = ro * 0.74f;
        Path p; const int teeth = 8;
        for (int i = 0; i < teeth * 2; ++i) {
            const float a0 = MathConstants<float>::twoPi * (float) i / (teeth * 2), a1 = MathConstants<float>::twoPi * (float) (i + 1) / (teeth * 2);
            const float rr = (i % 2 == 0) ? ro : ri;
            const auto p0 = c.getPointOnCircumference (rr, a0 + 0.06f), p1 = c.getPointOnCircumference (rr, a1 - 0.06f);
            if (i == 0) p.startNewSubPath (p0); else p.lineTo (p0);
            p.lineTo (p1);
        }
        p.closeSubPath();
        p.addEllipse (Rectangle<float> (ro * 0.7f, ro * 0.7f).withCentre (c));
        p.setUsingNonZeroWinding (false);
        g.setColour (down ? col::dim.darker (0.2f) : over ? col::legend : col::dim);
        g.fillPath (p);
    }
};

// zoom: just the percentage; mouse wheel = 10 % steps, click = list
struct ZoomButton : public TextButton
{
    std::function<void (int)> onWheel;
    void mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w) override
    {
        const float d = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX;
        if (d != 0 && onWheel) onWheel ((d > 0) != w.isReversed ? 1 : -1);
    }
};

//==============================================================================
// the swap sign between the EQ and the dynamics: click it and they change places (and order in the signal chain)
struct SwapButton : public Button
{
    SwapButton() : Button ("Swap") { setTooltip ("Swap: EQ and dynamics change places, and their order in the signal chain"); }
    void paintButton (Graphics& g, bool over, bool down) override
    {
        // two thin light-grey arrows (the colour of "CHANNEL AMPLIFIER"): no circle, no shadow, brighter on hover
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const auto c = r.getCentre(); const float w = r.getWidth() * 0.36f, h = r.getHeight() * 0.18f;
        Path p;
        p.startNewSubPath (c.x - w, c.y - h); p.lineTo (c.x + w, c.y - h);
        p.startNewSubPath (c.x + w * 0.5f, c.y - h * 2.1f); p.lineTo (c.x + w, c.y - h); p.lineTo (c.x + w * 0.5f, c.y + h * 0.1f);
        p.startNewSubPath (c.x + w, c.y + h); p.lineTo (c.x - w, c.y + h);
        p.startNewSubPath (c.x - w * 0.5f, c.y - h * 0.1f); p.lineTo (c.x - w, c.y + h); p.lineTo (c.x - w * 0.5f, c.y + h * 2.1f);
        const PathStrokeType st (1.3f, PathStrokeType::curved, PathStrokeType::rounded);
        g.setColour (down ? col::dim.darker (0.2f) : over ? col::dim.brighter (0.3f) : col::dim); g.strokePath (p, st);
    }
};

class N1081Editor : public AudioProcessorEditor, private Timer
{
public:
    explicit N1081Editor (N1081Processor& p) : AudioProcessorEditor (p), proc (p), eq (p, lnf), dyn (p, lnf), presets (p)
    {
        proc.compOpen = true;                                                    // the dynamics panel is always there
        addAndMakeVisible (eq); addAndMakeVisible (dyn);
        eq.onMove  = [this] (int d) { if (proc.compOpen) placeDyn (d > 0); };     // EQ right -> dynamics left
        dyn.onMove = [this] (int d) { placeDyn (d < 0); };
        dyn.gateFirst = [this] { int o[3]; proc.currentOrder (o); return pos (o, ModGate) < pos (o, ModComp); };
        // drag the dynamics panel by its top strip; dropped past the middle of the EQ it lands on the other side
        dyn.onDragStart = [this] (const MouseEvent& e) { dragX0 = dyn.getX(); dragM0 = e.getScreenX(); dyn.toFront (false); swap.setVisible (false); };
        dyn.onDragMove  = [this] (const MouseEvent& e) {
            const int maxX = EqPanel::kW;
            dyn.setTopLeftPosition (jlimit (0, maxX, dragX0 + (int) std::round ((e.getScreenX() - dragM0) / scale)), 0);
        };
        dyn.onDragEnd   = [this] (const MouseEvent&) {
            const bool left = dyn.getX() + DynPanel::kW / 2 < (EqPanel::kW + DynPanel::kW) / 2;
            placeDyn (left); resized();
        };
        dyn.onGateOrder = [this] { int o[3]; proc.currentOrder (o); setOrder (pos (o, ModComp) < pos (o, ModEq), ! dyn.gateFirst()); };
        // upper right: zoom (just the %, mouse wheel) and the settings gear; the presets under them
        zoomPct.getProperties().set ("text", true); zoomPct.setLookAndFeel (&lnf); addAndMakeVisible (zoomPct);
        zoomPct.setTooltip ("Zoom: mouse wheel, or click for a list");
        zoomPct.onClick = [this] { zoomMenu(); };
        zoomPct.onWheel = [this] (int d) { setScale (scale + 0.1f * (float) d); };
        addAndMakeVisible (settings);
        settings.onClick = [this] { settingsMenu(); };
        presets.setLookAndFeel (&lnf); addAndMakeVisible (presets);
        addChildComponent (swap);
        swap.onClick = [this] { int o[3]; proc.currentOrder (o); placeDyn (! (pos (o, ModComp) < pos (o, ModEq))); };
        scale = jlimit (0.6f, 2.0f, proc.uiScale);
        lastState = proc.uiStateVersion.load();
        setResizable (true, true);
        applySize();
        ready = true;
        timerCallback();
        startTimerHz (30);
    }
    ~N1081Editor() override { zoomPct.setLookAndFeel (nullptr); presets.setLookAndFeel (nullptr); }

    void resized() override
    {
        const float s = (float) getWidth() / (float) baseWidth();
        if (ready && std::abs (s - scale) > 0.004f) { scale = jlimit (0.6f, 2.0f, s); proc.uiScale = scale; }
        const auto t = AffineTransform::scale (scale);
        int o[3]; proc.currentOrder (o);
        const bool dynLeft = proc.compOpen && pos (o, ModComp) < pos (o, ModEq);
        dyn.setVisible (proc.compOpen);
        const int eqX = dynLeft ? DynPanel::kW : 0;
        eq.setBounds (eqX, 0, EqPanel::kW, baseHeight()); eq.setTransform (t);
        if (proc.compOpen) { dyn.setBounds (dynLeft ? 0 : EqPanel::kW, 0, DynPanel::kW, baseHeight()); dyn.setTransform (t); }
        swap.setVisible (proc.compOpen);
        if (proc.compOpen) { const int dx = dynLeft ? 0 : EqPanel::kW; swap.setBounds (dx + DynPanel::kW - 14 - 34, 44, 34, 24); swap.setTransform (t); swap.toFront (false); }
        // header tools: exactly the OUTPUT column's x and width
        const auto a = eq.toolArea().translated (eqX, 0);
        const int h = 22, gap = 6;
        auto place = [&] (Component& b, Rectangle<int> r) { b.setBounds (r); b.setTransform (t); };
        place (settings, { a.getRight() - h, a.getY(), h, h });                       // gear in the corner
        place (zoomPct,  { a.getRight() - h - 4 - 48, a.getY(), 48, h });            // the % just left of it
        place (presets,  { a.getX(), a.getY() + (h + gap), a.getWidth(), 26 });
        zoomPct.setButtonText (String ((int) std::round (scale * 100.0f)) + "%");
    }

private:
    static int pos (const int o[3], int m) { for (int i = 0; i < 3; ++i) if (o[i] == m) return i; return 0; }
    int baseWidth() const { return EqPanel::kW + (proc.compOpen ? DynPanel::kW : 0); }
    int baseHeight() const { return proc.compactEq ? EqPanel::kHc : EqPanel::kH; }
    // signal order follows the screen: dynamics left or right of the EQ; inside it the gate PRE or POST the compressor
    void setOrder (bool dynLeft, bool gateFirst)
    {
        const int a = gateFirst ? ModGate : ModComp, b = gateFirst ? ModComp : ModGate;
        const int o[3] = { dynLeft ? a : ModEq, dynLeft ? b : a, dynLeft ? ModEq : b };
        if (auto* prm = proc.apvts.getParameter (ids::order)) prm->setValueNotifyingHost (prm->convertTo0to1 ((float) permIndex (o)));
        resized();
    }
    void placeDyn (bool left) { setOrder (left, dyn.gateFirst()); }
    void applySize()
    {
        const int bw = baseWidth(), bh = baseHeight();
        if (auto* c = getConstrainer()) {
            c->setFixedAspectRatio ((double) bw / bh);
            c->setSizeLimits ((int) (bw * 0.6f), (int) (bh * 0.6f), bw * 2, bh * 2);
        }
        setSize ((int) std::round (bw * scale), (int) std::round (bh * scale));
        resized();
        timerCallback();
    }
    void setScale (float s) { scale = jlimit (0.6f, 2.0f, std::round (s * 10.0f) / 10.0f); proc.uiScale = scale; applySize(); }
    void zoomMenu()
    {
        PopupMenu m; m.setLookAndFeel (&lnf);
        for (int pc : { 70, 80, 90, 100, 110, 120, 130, 150, 175, 200 }) m.addItem (pc, String (pc) + "%", true, (int) std::round (scale * 100) == pc);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&zoomPct), [this] (int r) { if (r > 0) setScale (r / 100.0f); });
    }
    void settingsMenu()
    {
        auto* os = proc.apvts.getParameter (ids::os);
        auto* filt = proc.apvts.getParameter (ids::osFilt);
        const int cur = roundToInt (os->convertFrom0to1 (os->getValue()));
        const bool lin = filt->getValue() > 0.5f;
        PopupMenu m; m.setLookAndFeel (&lnf);
        m.addSectionHeader ("OVERSAMPLING");
        const char* names[] = { "Auto  (4x at 44.1/48k, 2x at 88.2/96k)", "Off  (1x)", "2x", "4x", "6x  (always linear phase)", "8x" };
        for (int i = 0; i < 6; ++i) m.addItem (1 + i, names[i], true, cur == i);
        m.addSectionHeader ("FILTERS");
        m.addItem (20, "Low latency", cur != 1 && cur != 4, ! lin && cur != 4);
        m.addItem (21, "Linear phase  (64 samples latency)", cur != 1, lin || cur == 4);
        m.addSectionHeader ("LAYOUT");
        m.addItem (40, "Classic knobs", true, ! proc.compactEq);
        m.addItem (41, "Concentric knobs  (frequency ring + gain cap, smaller plugin)", true, proc.compactEq);
        m.addSeparator();
        m.addItem (30, "Running at " + String (proc.activeFactor.load()) + "x, 64-bit processing", false, false);
        Component::SafePointer<N1081Editor> safe (this);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&settings), [os, filt, safe] (int r) {
            if (r >= 1 && r <= 6) os->setValueNotifyingHost (os->convertTo0to1 ((float) (r - 1)));
            if (r == 20) filt->setValueNotifyingHost (0.0f);
            if (r == 21) filt->setValueNotifyingHost (1.0f);
            if ((r == 40 || r == 41) && safe != nullptr) { safe->proc.compactEq = r == 41; safe->eq.refresh(); safe->applySize(); }
        });
    }
    void timerCallback() override
    {
        eq.syncEqIn();
        const int ord = (int) proc.apvts.getRawParameterValue (ids::order)->load();
        if (ord != lastOrder) { lastOrder = ord; resized(); }
        const int st = proc.uiStateVersion.load();
        if (st != lastState && ready) { lastState = st; scale = jlimit (0.6f, 2.0f, proc.uiScale); dyn.syncVu(); eq.refresh(); applySize(); }
    }

    N1081Processor& proc;
    KnobLnF lnf;
    EqPanel eq;
    DynPanel dyn;
    StripPresets presets;
    ZoomButton zoomPct;
    GearButton settings;
    SwapButton swap;
    TooltipWindow tips { this, 700 };
    float scale = 1.0f; bool ready = false; int lastOrder = -1, lastState = 0, dragX0 = 0, dragM0 = 0;
};

AudioProcessorEditor* N1081Processor::createEditor() { return new N1081Editor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new N1081Processor(); }
