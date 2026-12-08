// M12 processor: the Matrix-12 control layer (zones, voice assignment, VIB, levers and pedals), the 12 voices at 4x,
// the summing bus, the output stage with its characters, the effects, and the preset library (factory banks, the
// M12's own presets and imported .syx files).
#pragma once
#include "M12Params.h"
#include "M12Factory.h"
#include "M12Presets.h"
#include <map>
#include <set>

//==============================================================================
// output characters (the OUTPUT knob drives the stage; right-click picks the character)
// a biquad (RBJ low-pass)
struct BQ
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void lowpass (double fs, double f, double q)
    {
        const double w = 2 * m12::kPi * std::min (f, fs * 0.49) / fs, c = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
        b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0; b2 = b0; a1 = -2 * c / a0; a2 = (1 - al) / a0;
    }
    void reset() { z1 = z2 = 0; }
    inline double process (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};
#ifndef M12_VOICE_LP
 #define M12_VOICE_LP 14000.0
#endif

// op-amp stages are linear until they come near the rails, then bend into them
inline double rail (double x, double r)
{
    const double k = 0.8 * r, a = std::abs (x);
    if (a <= k) return x;
    return (x > 0 ? 1 : -1) * (k + (r - k) * m12::ftanh ((a - k) / (r - k)));
}
struct OutStage
{
    double fs = 48000; double lp[2] {}, lo[2] {}, hp[2] {}, hs[2] {}; m12dsp::Cap cap[2];
    void prepare (double r) { fs = r; for (int c = 0; c < 2; ++c) { lp[c] = lo[c] = hp[c] = hs[c] = 0; cap[c].set (fs, m12dsp::CapBlackGate); cap[c].reset(); } }
    static double a (double f, double fs) { return 1.0 - std::exp (-2.0 * m12::kPi * f / fs); }
    inline float process (float xIn, int c, int type, double drive)
    {
        double x = xIn * drive, y;
        switch (type) {
            default:
            case 0: case 1:                                    // the Matrix-12's TL07x summing / line stages on +-12 V, electrolytic coupling
                y = rail (x, 1.6); y = cap[c].process (y); break;
            case 2: y = x; break;                              // clean
            case 3: {                                          // console with output transformer: lows saturate first, top softens
                lo[c] += (x - lo[c]) * a (180.0, fs);
                const double low = lo[c], high = x - low;
                y = 1.2 * m12::ftanh ((low * 1.25) / 1.2) / 1.25 * 1.25 + high;
                y = 1.4 * m12::ftanh (y / 1.4);
                lp[c] += (y - lp[c]) * a (18000.0, fs); y = lp[c];
                y = cap[c].process (y); break; }
            case 4: {                                          // tape: head bump, soft compression, a little top loss
                lo[c] += (x - lo[c]) * a (90.0, fs);
                double t = x + 0.25 * (lo[c] - (hs[c] += (lo[c] - hs[c]) * a (40.0, fs)));
                t = m12::ftanh (t * 0.9 + 0.05 * t * t) / 0.9;
                lp[c] += (t - lp[c]) * a (13000.0, fs); y = lp[c]; y = cap[c].process (y); break; }
            case 5: {                                          // tube: asymmetric triode curve, second harmonic
                const double t = x > 0 ? m12::ftanh (x * 1.15) / 1.15 : m12::ftanh (x * 0.85) / 0.85 * 0.95;
                y = cap[c].process (t + 0.04 * t * t); break; }
            case 6:                                            // an op-amp pushed into its rails
                y = std::clamp (x, -1.0, 1.0); y = y - 0.15 * y * y * y; y = y / 0.85; y = cap[c].process (y); break;
        }
        return (float) (y / std::sqrt (drive));                // part of the drive given back, so loudness changes less than colour
    }
};

//==============================================================================
class M12Processor : public AudioProcessor
{
public:
    struct Entry { String category, name; m12::Patch patch; String extras; std::map<String, float> values; File file; int number = -1; String voiceXml; };   // values: a saved M12 preset (every parameter)

    M12Processor() : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
                     apvts (*this, nullptr, "M12", makeLayout())
    {
        for (auto& f : fields()) fieldPtr.push_back (apvts.getRawParameterValue (f.id));
        for (int s = 0; s < m12::kSlots; ++s) {
            const char* k[4] = { "src", "amt", "q", "dst" };
            for (int i = 0; i < 4; ++i) mp[s][i] = apvts.getRawParameterValue ("m" + String (s + 1) + k[i]);
        }
        for (int z = 0; z < m12::kZones; ++z) { const char* k[6] = { "on", "ch", "lo", "hi", "assign", "trans" }; for (int i = 0; i < 6; ++i) zp[z][i] = apvts.getRawParameterValue (zid (z, k[i])); }
        for (int v = 0; v < m12::kVoices; ++v) {
            const char* k[5] = { "zone", "pan", "trans", "det", "vol" }; for (int i = 0; i < 5; ++i) vpp[v][i] = apvts.getRawParameterValue (vid (v, k[i]));
            voices[v].init ((uint32_t) (v * 7919 + 31), v);
            voices[v].spreadPos = ((v % 2) ? 1.0 : -1.0) * (0.3 + 0.7 * (v / 2) / 5.0);
        }
        buildLibrary();
    }
    const String getName() const override { return "M12"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }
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
        fsHost = sr; maxBlock = block;
        setupOversampling();
        out.prepare (sr);
        masterSm.reset (sr, 0.05); driveSm.reset (sr, 0.05);
        chorus.prepare (sr); delay.prepare (sr); reverb.prepare (sr);
        for (auto& c : busCap) { c.set (sr * osf, m12dsp::CapBlackGate); c.reset(); }
        arpHeld.clear(); arpPhys = 0; arpPlaying.clear(); arpWasOn = false;
    }
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& buf, MidiBuffer& midi) override
    {
        ScopedNoDenormals nd;
        const SpinLock::ScopedLockType vlk (voicePatchLock);
        const int n = buf.getNumSamples();
        buf.clear();
        if ((int) P ("quality") != qualityShown) setupOversampling();
        readParams();
        double bpm = 120.0, ppq = -1.0; bool playing = false;
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) {
            if (auto b = pos->getBpm()) bpm = *b;
            playing = pos->getIsPlaying();
            if (playing) if (auto q = pos->getPpqPosition()) ppq = *q;
        }
        bpm = jlimit (20.0, 400.0, bpm); hostPlaying = playing;
        const double spb = fsHost * 60.0 / bpm;
        if (ppq < 0) ppq = freePpq;
        freePpq = ppq + n / spb;
        // VIB: the master vibrato LFO, its amplitude also set by lever 2
        {
            vibPh += m12::lfoHz (P ("vibspd")) * n / fsHost;
            const bool wrap = vibPh >= 1.0; vibPh -= std::floor (vibPh);
            if (wrap) vibRnd = rng.nextFloat() * 2.0f - 1.0f;
            double w;
            switch ((int) P ("vibwav")) {
                case 0: w = vibPh < 0.5 ? 4 * vibPh - 1 : 3 - 4 * vibPh; break;
                case 1: w = 2 * vibPh - 1; break; case 2: w = 1 - 2 * vibPh; break;
                case 3: w = vibPh < 0.5 ? 1 : -1; break; case 4: w = vibRnd; break;
                default: w = rng.nextFloat() * 2.0f - 1.0f; break;
            }
            const double amp = jlimit (0.0, 63.0, (double) P ("vibamp") + P ("viblev") * lastCtl.lev2) / 63.0;
            glob.vib = (float) (w * amp);
        }

        dsp::AudioBlock<float> block (buf);
        auto up = os->processSamplesUp (block);
        up.clear();
        L2 = up.getChannelPointer (0); R2 = up.getChannelPointer (1);
        renderPos = 0;
        const bool arpOn = P ("arpon") > 0.5f;
        if (! arpOn && arpWasOn) arpStop();
        if (arpOn && ! arpWasOn) { arpHeld.clear(); arpPhys = 0; }
        arpWasOn = arpOn;
        auto it = midi.begin();
        for (int s = 0; s < n; ++s) {
            while (it != midi.end() && (*it).samplePosition <= s) {
                const auto m = (*it).getMessage();
                renderTo (s);
                if (arpOn && (m.isNoteOn() || m.isNoteOff())) arpInput (m, ppq + s / spb); else handle (m);
                ++it;
            }
            if (arpOn) arpClock (s, ppq + s / spb);
        }
        while (it != midi.end()) { renderTo (n); const auto m = (*it).getMessage(); if (arpOn && (m.isNoteOn() || m.isNoteOff())) arpInput (m, ppq + n / spb); else handle (m); ++it; }
        renderTo (n);
        // the summing bus (TL07x) and its coupling capacitors, at the voice rate
        const int n2 = (int) up.getNumSamples();
        for (int i = 0; i < n2; ++i) {
            const double l = voiceLp[0].process (L2[i]), r = voiceLp[1].process (R2[i]);
            L2[i] = (float) fold[0][1].process (fold[0][0].process (busCap[0].process (rail (l * 0.45, 2.0))));
            R2[i] = (float) fold[1][1].process (fold[1][0].process (busCap[1].process (rail (r * 0.45, 2.0))));
        }
        os->processSamplesDown (block);
        float* L = buf.getWritePointer (0); float* R = buf.getWritePointer (1);
        // the output stage
        const int ch = (int) P ("outchar");
        driveSm.setTargetValue ((float) Decibels::decibelsToGain ((P ("outdrv") - 5.0f) * 2.4f));
        for (int i = 0; i < n; ++i) { const double d = driveSm.getNextValue(); L[i] = out.process (L[i], 0, ch, d); R[i] = out.process (R[i], 1, ch, d); }
        // effects
        auto mix = [] (float pct) { return jlimit (0.0, 1.0, pct * 0.01); };
        if (P ("fxmodon") > 0.5f) {
            if ((int) P ("fxmodtype") == 0) chorus.process (L, R, n, 0, P ("chrate"), P ("chdepth") * 0.01, P ("chdelay"), 0.0, mix (P ("chmix")));
            else chorus.process (L, R, n, 1, P ("flrate"), P ("fldepth") * 0.01, P ("flmanual"), P ("flfb") * 0.01, mix (P ("flmix")));
        }
        if (P ("dlon") > 0.5f) {
            const double ms = P ("dlsync") > 0.5f ? delayDivBeats ((int) P ("dldiv")) * 60000.0 / bpm : P ("dltime");
            delay.process (L, R, n, ms, P ("dlfb") * 0.01, P ("dltone"), P ("dlping") > 0.5f, mix (P ("dlmix")));
        }
        if (P ("rvon") > 0.5f) reverb.process (L, R, n, P ("rvdecay"), P ("rvsize") * 0.01, P ("rvpre"), P ("rvdamp"), mix (P ("rvmix")));
        masterSm.setTargetValue (Decibels::decibelsToGain (P ("master")));
        masterSm.applyGain (buf, n);
        for (int v = 0; v < m12::kVoices; ++v) activity[v].store (voices[v].active() ? (float) std::min (1.0, voices[v].cA1 * voices[v].cA2 * 1.5) : 0.0f);
        {   // the newest voice's envelopes, for the envelope display: level and stage
            const auto& vc = voices[(size_t) jlimit (0, m12::kVoices - 1, lastVoice)];
            for (int e = 0; e < 5; ++e) { envView[e].store (vc.active() ? (float) vc.env[e].v : 0.0f); envStage[e].store (vc.active() ? vc.env[e].st : 0); }
        }
    }

    // ------------------------------------------------------------------ presets
    std::vector<Entry> library; int current = -1; String currentName;
    std::function<void()> onLibraryChanged;
    static File userDir() { auto d = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("BD Plugins").getChildFile ("M12").getChildFile ("Imported"); d.createDirectory(); return d; }
    void buildLibrary()
    {
        library.clear();
        for (auto& p : m12presets::list()) {
            m12::Patch pt; if (m12::decodePatch (p.sysex.data(), p.sysex.size(), pt)) library.push_back ({ String ("M12 ") + p.category, p.name, pt, p.extras });
        }
        auto bank = [this] (const unsigned char* d, size_t n, const String& cat) {
            int num = 0; for (auto& pt : m12::decodeFile (d, n)) { const int k = num++; String nm = String (pt.name).trim(); if (nm.isEmpty() || nm == "BLANK") continue; Entry e { cat, nm, pt, {} }; e.number = k; library.push_back (std::move (e)); }
        };
        bank (m12factory::kMatrix12, sizeof (m12factory::kMatrix12), "FACTORY MATRIX-12");
        bank (m12factory::kXpander, sizeof (m12factory::kXpander), "FACTORY XPANDER");
        for (auto& f : userDir().findChildFiles (File::findFiles, false, "*.syx;*.SYX")) {
            MemoryBlock mb; if (! f.loadFileAsData (mb)) continue;
            bank ((const unsigned char*) mb.getData(), mb.getSize(), "IMPORTED: " + f.getFileNameWithoutExtension());
        }
        auto files = presetDir().findChildFiles (File::findFiles, false, "*.m12p");
        files.sort();
        for (auto& f : files) {
            auto x = XmlDocument::parse (f); if (x == nullptr || ! x->hasTagName ("M12PRESET")) continue;
            Entry e; e.category = "USER"; e.name = x->getStringAttribute ("name", f.getFileNameWithoutExtension()); e.file = f;
            for (auto* c : x->getChildWithTagNameIterator ("P")) e.values[c->getStringAttribute ("id")] = (float) c->getDoubleAttribute ("v");
            { XmlElement vx ("VOICEPATCHES"); for (auto* c : x->getChildWithTagNameIterator ("VOICEPATCH")) vx.addChildElement (new XmlElement (*c)); e.voiceXml = vx.toString (XmlElement::TextFormat().singleLine().withoutHeader()); }
            library.push_back (std::move (e));
        }
    }
    static File presetDir() { auto d = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("BD Plugins").getChildFile ("M12").getChildFile ("Presets"); d.createDirectory(); return d; }
    // settings of the studio, not of a sound: they stay as they are when a preset loads
    static bool isSetupParam (const String& id) { return id == "quality" || id == "ctlrate" || id == "master" || id == "cclev2" || id == "ccped1" || id == "ccped2"; }
    // SAVE: every parameter of the sound (voice, matrix, master, output, effects, arp, zones, voices) into a USER preset
    bool savePreset (const String& nameIn)
    {
        setEditTarget (-1);
        const String name = nameIn.trim().toUpperCase().substring (0, 24); if (name.isEmpty()) return false;
        XmlElement x ("M12PRESET"); x.setAttribute ("name", name); x.setAttribute ("version", 1);
        for (auto* p : getParameters()) if (auto* rp = dynamic_cast<RangedAudioParameter*> (p)) {
            const String id = rp->getParameterID(); if (isSetupParam (id)) continue;
            auto* c = x.createNewChildElement ("P"); c->setAttribute ("id", id); c->setAttribute ("v", (double) rp->convertFrom0to1 (rp->getValue()));
        }
        writeVoicePatches (x);
        const auto f = presetDir().getChildFile (File::createLegalFileName (name) + ".m12p");
        if (! x.writeTo (f)) return false;
        buildLibrary();
        for (int i = 0; i < (int) library.size(); ++i) if (library[(size_t) i].file == f) { current = i; currentName = name; }
        if (onLibraryChanged) onLibraryChanged();
        return true;
    }
    bool deletePreset (int i)
    {
        if (i < 0 || i >= (int) library.size() || library[(size_t) i].file == File()) return false;
        library[(size_t) i].file.deleteFile(); const String nm = currentName; buildLibrary();
        current = -1; for (int k = 0; k < (int) library.size(); ++k) if (library[(size_t) k].name == nm && library[(size_t) k].category != "USER") current = k;
        if (onLibraryChanged) onLibraryChanged();
        return true;
    }
    // a .syx file: copied into the M12's folder so it stays in the library; returns how many patches it had
    int importFile (const File& f)
    {
        MemoryBlock mb; if (! f.loadFileAsData (mb)) return 0;
        const auto pts = m12::decodeFile ((const unsigned char*) mb.getData(), mb.getSize());
        if (pts.empty()) return 0;
        auto dst = userDir().getChildFile (f.getFileName());
        if (dst != f) f.copyFileTo (dst);
        buildLibrary();
        if (onLibraryChanged) onLibraryChanged();
        return (int) pts.size();
    }
    // Loading a preset sets every parameter of the sound: what the preset does not store goes back to its default
    // (zones, voices, effects, arp, output...), so nothing from the previous preset is left behind.
    void loadEntry (int i)
    {
        if (i < 0 || i >= (int) library.size()) return;
        editTarget.store (-2); clearVoicePatches();
        const auto& e = library[(size_t) i];
        if (! e.values.empty()) {                               // a saved M12 preset: all of it
            for (auto* p : getParameters()) if (auto* rp = dynamic_cast<RangedAudioParameter*> (p)) {
                const String id = rp->getParameterID(); if (isSetupParam (id)) continue;
                auto it = e.values.find (id); setParam (id, it != e.values.end() ? it->second : defaultOf (id));
            }
            if (auto vx = XmlDocument::parse (e.voiceXml)) readVoicePatches (*vx); else clearVoicePatches();
            editTarget.store (-1); current = i; currentName = e.name; return;
        }
        std::set<String> patchIds; for (auto& f : fields()) patchIds.insert (f.id);
        for (int s = 1; s <= m12::kSlots; ++s) for (auto* t : { "src", "amt", "q", "dst" }) patchIds.insert ("m" + String (s) + t);
        std::map<String, float> ex;
        for (auto& tok : StringArray::fromTokens (e.extras, " ", "")) { const int eq = tok.indexOfChar ('='); if (eq > 0) ex[tok.substring (0, eq)] = tok.substring (eq + 1).getFloatValue(); }
        for (auto* p : getParameters()) if (auto* rp = dynamic_cast<RangedAudioParameter*> (p)) {
            const String id = rp->getParameterID();
            if (isSetupParam (id) || patchIds.count (id)) continue;
            setParam (id, ex.count (id) ? ex[id] : defaultOf (id));
        }
        setPatch (e.patch);
        editTarget.store (-1); current = i; currentName = e.name;
    }
    void setPatch (const m12::Patch& pIn)
    {
        m12::Patch p = pIn;
        for (auto& f : fields()) {
            int& r = f.ref (p);
            const float v = f.mask ? ((r & f.mask) ? 1.0f : 0.0f) : (float) r;
            setParam (f.id, v);
        }
        for (int s = 0; s < m12::kSlots; ++s) {
            const auto& m = p.mod[s]; const bool u = m.src < 27 && m.dst < 47;
            const String M = "m" + String (s + 1);
            setParam (M + "src", u ? (float) m.src : 27.0f); setParam (M + "amt", u ? (float) m.amt : 0.0f);
            setParam (M + "q", u && m.q ? 1.0f : 0.0f); setParam (M + "dst", u ? (float) m.dst : 47.0f);
        }
    }

    //------------------------------------------------------------------ multi patches: a voice may play its own patch
    const m12::Patch& patchOf (int v) const { return voiceOwn[v] ? voicePatch[v] : patch; }
    m12::Patch panelPatch() const { const int et = editTarget.load(); return et >= 0 ? patchOf (et) : patch; }
    void setVoicePatch (int v, const m12::Patch& p, const String& nm) { const SpinLock::ScopedLockType l (voicePatchLock); voicePatch[v] = p; voiceOwn[v] = true; voiceName[v] = nm; }
    void clearVoicePatch (int v) { if (editTarget.load() == v) setEditTarget (-1); const SpinLock::ScopedLockType l (voicePatchLock); voiceOwn[v] = false; voiceName[v] = {}; }
    // put a voice's own patch on the panel to edit it (-1: back to the main patch)
    void setEditTarget (int t)
    {
        const int cur = editTarget.load(); if (t == cur) return;
        if (t >= 0 && (t >= m12::kVoices || ! voiceOwn[t])) return;
        if (cur < 0) mainBackup = patch;
        m12::Patch next = t < 0 ? mainBackup : voicePatch[t];
        editTarget.store (-2);                      // nothing written while the knobs move over
        setPatch (next);
        { const SpinLock::ScopedLockType l (voicePatchLock); editTarget.store (t); if (t < 0) patch = next; }
    }
    std::atomic<int> editTarget { -1 }; m12::Patch mainBackup;
    void clearVoicePatches() { for (int v = 0; v < m12::kVoices; ++v) clearVoicePatch (v); }
    bool hasOwnPatch (int v) const { return voiceOwn[v]; }
    String voicePatchName (int v) const { return voiceOwn[v] ? voiceName[v] : String(); }
    // the patch of a library entry, also for a saved M12 preset (its parameters)
    m12::Patch patchOfEntry (int i) const
    {
        const auto& e = library[(size_t) i]; if (e.values.empty()) return e.patch;
        m12::Patch p = patch;
        for (auto& f : fields()) { auto it = e.values.find (f.id); if (it == e.values.end()) continue; int& r = f.ref (p); const int v = (int) std::round (it->second); if (f.mask) { if (v) r |= f.mask; else r &= ~f.mask; } else r = v; }
        for (int s = 0; s < m12::kSlots; ++s) {
            const String M = "m" + String (s + 1); auto gv = [&] (const String& k, float d) { auto it = e.values.find (M + k); return it != e.values.end() ? it->second : d; };
            auto& m = p.mod[s]; const int src = (int) gv ("src", 27), dst = (int) gv ("dst", 47);
            m.src = src >= 27 ? 31 : src; m.dst = dst >= 47 ? 63 : dst; m.amt = (int) std::round (gv ("amt", 0)); m.q = gv ("q", 0) > 0.5f;
        }
        const String nm = e.name.substring (0, 8); for (int k = 0; k < 8; ++k) p.name[k] = k < nm.length() ? (char) nm[k] : ' ';
        return p;
    }
    void writeVoicePatches (XmlElement& x) const
    {
        for (int v = 0; v < m12::kVoices; ++v) if (voiceOwn[v]) {
            const auto b = m12::encodePatch (voicePatch[v]);
            auto* c = x.createNewChildElement ("VOICEPATCH"); c->setAttribute ("voice", v); c->setAttribute ("name", voiceName[v]);
            c->setAttribute ("data", String::toHexString (b.data(), (int) b.size(), 0));
        }
    }
    void readVoicePatches (const XmlElement& x)
    {
        clearVoicePatches();
        for (auto* c : x.getChildWithTagNameIterator ("VOICEPATCH")) {
            const int v = c->getIntAttribute ("voice", -1); if (v < 0 || v >= m12::kVoices) continue;
            MemoryBlock mb; mb.loadFromHexString (c->getStringAttribute ("data"));
            m12::Patch p; if (m12::decodePatch ((const uint8_t*) mb.getData(), mb.getSize(), p)) setVoicePatch (v, p, c->getStringAttribute ("name"));
        }
    }

    void getStateInformation (MemoryBlock& d) override
    {
        auto st = apvts.copyState(); st.setProperty ("preset", currentName, nullptr); st.setProperty ("presetIndex", current, nullptr);
        { XmlElement vx ("VOICEPATCHES"); writeVoicePatches (vx); st.setProperty ("voicePatches", vx.toString (XmlElement::TextFormat().singleLine().withoutHeader()), nullptr); }
        if (auto x = st.createXml()) copyXmlToBinary (*x, d);
    }
    void setStateInformation (const void* d, int s) override
    {
        if (auto x = getXmlFromBinary (d, s)) if (x->hasTagName (apvts.state.getType())) {
            auto st = ValueTree::fromXml (*x); currentName = st.getProperty ("preset", "").toString(); current = st.getProperty ("presetIndex", -1);
            if (auto vx = XmlDocument::parse (st.getProperty ("voicePatches", "").toString())) readVoicePatches (*vx); else clearVoicePatches();
            apvts.replaceState (st);
        }
    }

    AudioProcessorValueTreeState apvts;
    std::atomic<float> activity[m12::kVoices] {};
    std::atomic<float> envView[5] {}; std::atomic<int> envStage[5] {}; int lastVoice = 0;
    int voiceCount (int z) const { int c = 0; for (int v = 0; v < m12::kVoices; ++v) if ((int) vpp[v][0]->load() == z) ++c; return c; }
    float P (const String& id) const { auto* a = apvts.getRawParameterValue (id); return a ? a->load() : 0.0f; }

private:
    void setParam (const String& id, float v)
    {
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (apvts.getParameter (id))) { rp->beginChangeGesture(); rp->setValueNotifyingHost (rp->convertTo0to1 (v)); rp->endChangeGesture(); }
    }
    float defaultOf (const String& id) { if (auto* rp = dynamic_cast<RangedAudioParameter*> (apvts.getParameter (id))) return rp->convertFrom0to1 (rp->getDefaultValue()); return 0; }

    void setupOversampling()
    {
        qualityShown = (int) P ("quality");
        const int factor = qualityShown == 1 ? 1 : 2;                 // 2^factor: 4x or 2x
        osf = 1 << factor;
        os = std::make_unique<dsp::Oversampling<float>> (2, (size_t) factor, dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
        os->initProcessing ((size_t) jmax (1, maxBlock));
        glob.fs = fsHost * osf;
        for (auto& v : voices) { v.kill(); v.note = -1; v.zone = -1; v.flt.reset(); }
        for (auto& c : busCap) { c.set (fsHost * osf, m12dsp::CapBlackGate); c.reset(); }
        // the voice output's RC networks (the hardware's softer top), then a steep 19.5 kHz low-pass so nothing
        // between 20 and 24 kHz folds back when the 4x signal is brought down to the host rate
        for (int c = 0; c < 2; ++c) {
            voiceLp[c].lowpass (fsHost * osf, M12_VOICE_LP, 0.55); voiceLp[c].reset();
            fold[c][0].lowpass (fsHost * osf, std::min (19500.0, fsHost * 0.42), 0.5412); fold[c][1].lowpass (fsHost * osf, std::min (19500.0, fsHost * 0.42), 1.3066);
            fold[c][0].reset(); fold[c][1].reset();
        }
        setLatencySamples ((int) std::round (os->getLatencyInSamples()));
    }

    void readParams()
    {
        // the panel edits the main patch, or one voice's own patch (EDIT on the zones page)
        const int et = editTarget.load();
        m12::Patch& patch = et == -2 ? scratchPatch : (et >= 0 && et < m12::kVoices && voiceOwn[et]) ? voicePatch[et] : this->patch;
        for (size_t i = 0; i < fields().size(); ++i) {
            const auto& f = fields()[i]; int& r = f.ref (patch);
            const int v = (int) std::round (fieldPtr[i]->load());
            if (f.mask) { if (v) r |= f.mask; else r &= ~f.mask; } else r = v;
        }
        for (int s = 0; s < m12::kSlots; ++s) {
            auto& m = patch.mod[s];
            const int src = (int) mp[s][0]->load(), dst = (int) mp[s][3]->load();
            m.src = src >= 27 ? 31 : src; m.dst = dst >= 47 ? 63 : dst; m.amt = (int) std::round (mp[s][1]->load()); m.q = mp[s][2]->load() > 0.5f;
        }
        glob.bendSemis = P ("bendrng");
        const bool fast = (int) P ("ctlrate") == 1;
        glob.ctlPeriod = fast ? 0.001 : 0.010; glob.rcTau = fast ? 0.0006 : 0.0025;
        glob.vcaType = (int) P ("outchar") == 1 ? 1 : 0;
        glob.spread = P ("spread") * 0.01;
        glob.card = P ("vcard") * 0.01;
        ccLev2 = (int) P ("cclev2"); ccPed1 = (int) P ("ccped1"); ccPed2 = (int) P ("ccped2");
        masterTranspose = (int) P ("transp");
        for (int z = 0; z < m12::kZones; ++z) {
            auto& zn = zones[z];
            const bool on = zp[z][0]->load() > 0.5f;
            if (zn.on && ! on) for (auto& vc : voices) if (vc.zone == z) vc.release (0);
            zn.on = on; zn.channel = (int) zp[z][1]->load(); zn.lo = (int) zp[z][2]->load(); zn.hi = (int) zp[z][3]->load();
            const int mode = (int) zp[z][4]->load(); if (mode != zn.mode) { zn.mode = mode; zn.nHeld = 0; }
            zn.transpose = (int) zp[z][5]->load();
        }
        for (int v = 0; v < m12::kVoices; ++v) {
            voiceZone[v] = (int) vpp[v][0]->load();
            voices[v].pan = vpp[v][1]->load() / 100.0; voices[v].transpose = vpp[v][2]->load(); voices[v].detune = vpp[v][3]->load(); voices[v].level = Decibels::decibelsToGain ((double) vpp[v][4]->load(), -100.0);
        }
    }

    void renderTo (int s)
    {
        const int from = renderPos * osf, to = s * osf;
        if (to <= from) return;
        for (int v = 0; v < m12::kVoices; ++v) {
            auto& vc = voices[v];
            if (! vc.active() || vc.zone < 0) continue;
            vc.render (patchOf (v), zones[vc.zone].ctl, glob, L2 + from, R2 + from, to - from);
        }
        renderPos = s;
    }

    // ------------------------------------------------------------------ zones and voice assignment
    struct Zone
    {
        bool on = false; int channel = 0, lo = 0, hi = 127, mode = 0, transpose = 0, rot = 0;
        int held[128] {}; int nHeld = 0; bool sustain = false; m12::Ctl ctl;
        bool listens (int ch) const { return on && (channel == 0 || channel == ch); }
        bool accepts (int ch, int n) const { return listens (ch) && n >= lo && n <= hi; }
        void addHeld (int n) { removeHeld (n); if (nHeld < 128) held[nHeld++] = n; }
        void removeHeld (int n) { for (int i = 0; i < nHeld; ++i) if (held[i] == n) { for (int j = i; j < nHeld - 1; ++j) held[j] = held[j + 1]; --nHeld; return; } }
        int unisonNote() const
        {
            if (nHeld == 0) return -1;
            if (mode == 5) return held[nHeld - 1];
            int b = held[0]; for (int i = 1; i < nHeld; ++i) b = mode == 3 ? std::min (b, held[i]) : std::max (b, held[i]); return b;
        }
    };
    std::vector<int> voicesOf (int z) const { std::vector<int> r; for (int v = 0; v < m12::kVoices; ++v) if (voiceZone[v] == z) r.push_back (v); return r; }
    int pitchOf (const Zone& zn, int note) const { return jlimit (0, 127, note + zn.transpose + masterTranspose); }
    void play (int v, int z, int note, int pn, float vel, bool legato)
    {
        auto& vc = voices[v];
        vc.zone = z; vc.age = ++ageCounter; vc.polyAT = 0; lastVoice = v;
        vc.start (note, pn, vel, legato, patchOf (v));
    }
    void noteOn (int ch, int note, float vel)
    {
        for (int z = 0; z < m12::kZones; ++z) {
            auto& zn = zones[z];
            if (! zn.accepts (ch, note)) continue;
            const auto list = voicesOf (z); if (list.empty()) continue;
            if (zn.mode >= 3) {                                                         // unison
                zn.addHeld (note);
                const int u = zn.unisonNote();
                for (int v : list) { auto& vc = voices[v]; play (v, z, u, pitchOf (zn, u), vel, vc.zone == z && vc.keyDown && vc.active()); }
                continue;
            }
            int pick = -1;
            if (zn.mode == 0) { pick = list[(size_t) (zn.rot % (int) list.size())]; zn.rot = (zn.rot + 1) % (int) list.size(); }      // rotate
            else if (zn.mode == 1) {                                                                                                  // reassign
                for (int v : list) if (voices[v].note == note && voices[v].zone == z) { pick = v; break; }
                if (pick < 0) pick = oldestFree (list);
            } else {                                                                                                                   // reset
                for (int v : list) if (! voices[v].active()) { pick = v; break; }
                if (pick < 0) pick = oldest (list);
            }
            play (pick, z, note, pitchOf (zn, note), vel, false);
        }
    }
    void noteOff (int ch, int note, float rv)
    {
        for (int z = 0; z < m12::kZones; ++z) {
            auto& zn = zones[z];
            if (! zn.accepts (ch, note)) continue;
            if (zn.mode >= 3) {
                zn.removeHeld (note);
                const int u = zn.unisonNote();
                for (int v : voicesOf (z)) {
                    auto& vc = voices[v]; if (vc.zone != z) continue;
                    if (u < 0) { vc.keyDown = false; if (! zn.sustain) vc.release (rv); }
                    else { vc.note = u; vc.pitchNote = pitchOf (zn, u); }
                }
                continue;
            }
            for (auto& vc : voices) if (vc.zone == z && vc.note == note && vc.keyDown) { vc.keyDown = false; if (! zn.sustain) vc.release (rv); else vc.held = true; }
        }
    }
    void handle (const MidiMessage& m)
    {
        const int ch = m.getChannel();
        if (m.isNoteOn()) { noteOn (ch, m.getNoteNumber(), m.getFloatVelocity()); return; }
        if (m.isNoteOff()) { noteOff (ch, m.getNoteNumber(), m.getFloatVelocity()); return; }
        if (m.isAftertouch()) { for (auto& vc : voices) if (vc.zone >= 0 && zones[vc.zone].listens (ch) && vc.note == m.getNoteNumber()) vc.polyAT = m.getAfterTouchValue() / 127.0f; return; }
        auto setCtl = [&] (m12::Ctl& c) {
            if (m.isPitchWheel()) c.lev1 = (m.getPitchWheelValue() - 8192) / 8192.0f;
            else if (m.isChannelPressure()) c.press = m.getChannelPressureValue() / 127.0f;
            else if (m.isController()) {
                const int cc = m.getControllerNumber(); const float v = m.getControllerValue() / 127.0f;
                if (cc == ccLev2) c.lev2 = v; if (cc == ccPed1) c.ped1 = v; if (cc == ccPed2) c.ped2 = v;
            }
        };
        setCtl (lastCtl);
        for (int z = 0; z < m12::kZones; ++z) {
            auto& zn = zones[z];
            if (! zn.listens (ch)) continue;
            if (m.isAllNotesOff() || m.isAllSoundOff()) { zn.nHeld = 0; for (auto& vc : voices) if (vc.zone == z) { vc.keyDown = false; vc.release (0); } continue; }
            setCtl (zn.ctl);
            if (m.isController() && m.getControllerNumber() == 64) {
                zn.sustain = m.getControllerValue() >= 64;
                if (! zn.sustain) for (auto& vc : voices) if (vc.zone == z && ! vc.keyDown && vc.held) vc.release (0);
            }
        }
    }
    int oldest (const std::vector<int>& list) const { int b = list[0]; for (int v : list) if (voices[v].age < voices[b].age) b = v; return b; }
    int oldestFree (const std::vector<int>& list) const { int b = -1; for (int v : list) if (! voices[v].active() && (b < 0 || voices[v].age < voices[b].age)) b = v; return b >= 0 ? b : oldest (list); }

    // ------------------------------------------------------------------ arpeggiator (as on the OBM-8)
    struct ArpNote { int note, ch; float vel; };
    std::vector<ArpNote> arpHeld, arpPlaying;
    int arpPhys = 0, arpStep = 0; long long arpGrid = 0; double arpOrigin = 0, arpNext = 0, arpOffAt = -1; bool arpWasOn = false, arpRunning = false, hostPlaying = false;
    Random arpRand;
    void arpInput (const MidiMessage& m, double ppqNow)
    {
        const bool hold = P ("arphold") > 0.5f; const int note = m.getNoteNumber();
        if (m.isNoteOn()) {
            if (hold && arpPhys == 0) arpHeld.clear();
            ++arpPhys;
            for (auto& h : arpHeld) if (h.note == note) return;
            arpHeld.push_back ({ note, m.getChannel(), m.getFloatVelocity() });
            if (! arpRunning) {
                arpRunning = true; arpStep = 0;
                const double step = m12dsp::arpRateBeats ((int) P ("arprate"));
                if (hostPlaying) { arpOrigin = 0; arpGrid = (long long) std::ceil (ppqNow / step - 1e-6); } else { arpOrigin = ppqNow; arpGrid = 0; }
                arpNext = arpOrigin + arpGrid * step;
            }
        } else {
            arpPhys = std::max (0, arpPhys - 1);
            if (! hold) { arpHeld.erase (std::remove_if (arpHeld.begin(), arpHeld.end(), [note] (const ArpNote& a) { return a.note == note; }), arpHeld.end()); if (arpHeld.empty()) arpStop(); }
        }
    }
    void arpStop() { for (auto& p : arpPlaying) noteOff (p.ch, p.note, 0); arpPlaying.clear(); arpRunning = false; arpOffAt = -1; if (P ("arphold") < 0.5f) arpHeld.clear(); }
    void arpClock (int s, double ppqNow)
    {
        if (arpOffAt >= 0 && ppqNow >= arpOffAt) { renderTo (s); for (auto& p : arpPlaying) noteOff (p.ch, p.note, 0); arpPlaying.clear(); arpOffAt = -1; }
        if (! arpRunning || arpHeld.empty() || ppqNow < arpNext) return;
        renderTo (s);
        for (auto& p : arpPlaying) noteOff (p.ch, p.note, 0);
        arpPlaying.clear();
        const int mode = (int) P ("arpmode"), oct = (int) P ("arpoct") + 1;
        const double step = m12dsp::arpRateBeats ((int) P ("arprate"));
        std::vector<ArpNote> base = arpHeld;
        if (mode != m12dsp::AAsPlayed) std::sort (base.begin(), base.end(), [] (const ArpNote& a, const ArpNote& b) { return a.note < b.note; });
        std::vector<ArpNote> seq;
        for (int o = 0; o < oct; ++o) for (auto a : base) { a.note += 12 * o; if (a.note <= 127) seq.push_back (a); }
        if (mode == m12dsp::AChord) {
            const int o = arpStep % oct;
            for (auto a : base) { a.note += 12 * o; if (a.note <= 127) { noteOn (a.ch, a.note, a.vel); arpPlaying.push_back (a); } }
        } else if (! seq.empty()) {
            const int len = (int) seq.size(); int idx = 0;
            if (mode == m12dsp::ADown) idx = len - 1 - (arpStep % len);
            else if (mode == m12dsp::AUpDown) { const int cyc = std::max (1, 2 * len - 2); const int k = arpStep % cyc; idx = len == 1 ? 0 : (k < len ? k : cyc - k); }
            else if (mode == m12dsp::ARandom) idx = arpRand.nextInt (len);
            else idx = arpStep % len;
            const auto a = seq[(size_t) idx]; noteOn (a.ch, a.note, a.vel); arpPlaying.push_back (a);
        }
        ++arpStep; ++arpGrid;
        const double swing = P ("arpswing") * 0.01;
        arpOffAt = ppqNow + step * P ("arpgate") * 0.01;
        arpNext = arpOrigin + arpGrid * step + ((arpGrid & 1) ? swing * step * 0.5 : 0.0);
    }

    // ------------------------------------------------------------------ state
    std::vector<std::atomic<float>*> fieldPtr;
    std::atomic<float>* mp[m12::kSlots][4] {};
    std::atomic<float>* zp[m12::kZones][6] {};
    std::atomic<float>* vpp[m12::kVoices][5] {};
    m12::Voice voices[m12::kVoices];
    m12::Patch patch;
    m12::Patch scratchPatch, voicePatch[m12::kVoices]; bool voiceOwn[m12::kVoices] {}; String voiceName[m12::kVoices]; SpinLock voicePatchLock;
    m12::Global glob;
    Zone zones[m12::kZones];
    m12::Ctl lastCtl;
    int voiceZone[m12::kVoices] {};
    int ccLev2 = 1, ccPed1 = 4, ccPed2 = 2, masterTranspose = 0, renderPos = 0, osf = 4, qualityShown = -1, maxBlock = 512;
    bool zonesFromPreset = false;
    double fsHost = 48000, freePpq = 0, vibPh = 0; float vibRnd = 0;
    uint32_t ageCounter = 0;
    Random rng;
    float* L2 = nullptr; float* R2 = nullptr;
    std::unique_ptr<dsp::Oversampling<float>> os;
    SmoothedValue<float, ValueSmoothingTypes::Multiplicative> masterSm { 1.0f }, driveSm { 1.0f };
    OutStage out;
    m12dsp::Cap busCap[2]; BQ voiceLp[2], fold[2][2];
    m12dsp::ChorusFlanger chorus; m12dsp::Delay delay; m12dsp::Reverb reverb;
};
