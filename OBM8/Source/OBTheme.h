// OBM-8 themes: every surface (panel, header, sections, knobs, knob caps, buttons, menus, screen, keys) is a
// gradient of any number of colour stops at any angle, with a material drawn into it (brushed metal, wood grain,
// anodised metal). The text colours are flat. Built-in themes, your own themes saved to
// Documents/BD Plugins/OBM-8/Themes, and the look in use saved to Documents/BD Plugins/OBM-8/Look.xml.
#pragma once
static Font uiFont (float h, int weight);

enum SurfId { SPanel = 0, SHeader, SSection, SKnob, SCap, SButton, SMenu, SScreen, SKeys, SBlackKeys, kSurfaces };
inline const char* surfName (int i)
{
    static const char* n[kSurfaces] = { "PANEL", "HEADER", "SECTIONS", "KNOBS", "KNOB CAPS", "BUTTONS", "MENUS", "SCREEN", "KEYS", "BLACK KEYS" };
    return n[jlimit (0, kSurfaces - 1, i)];
}
enum Material { MatFlat = 0, MatBrushed, MatWood, MatAnodised, kMaterials };
inline const char* matName (int i) { static const char* n[] = { "FLAT", "BRUSHED METAL", "WOOD GRAIN", "ANODISED METAL" }; return n[jlimit (0, kMaterials - 1, i)]; }

struct Stop { float pos; Colour c; };
struct Surface
{
    std::vector<Stop> stops { { 0.0f, Colours::grey }, { 1.0f, Colours::darkgrey } };
    float angle = 90.0f;               // 90 = top to bottom, 0 = left to right
    int material = MatFlat; float amount = 0.6f;
    std::vector<Stop> sorted() const { auto s = stops; std::stable_sort (s.begin(), s.end(), [] (const Stop& a, const Stop& b) { return a.pos < b.pos; }); return s; }
    Colour at (float t) const
    {
        const auto s = sorted();
        if (t <= s.front().pos) return s.front().c;
        for (size_t i = 1; i < s.size(); ++i)
            if (t <= s[i].pos) { const float span = jmax (1.0e-4f, s[i].pos - s[i - 1].pos); return s[i - 1].c.interpolatedWith (s[i].c, (t - s[i - 1].pos) / span); }
        return s.back().c;
    }
    Colour average() const
    {
        float r = 0, g = 0, b = 0;
        for (int i = 0; i < 16; ++i) { const auto c = at ((i + 0.5f) / 16.0f); r += c.getFloatRed(); g += c.getFloatGreen(); b += c.getFloatBlue(); }
        return Colour::fromFloatRGBA (r / 16, g / 16, b / 16, 1.0f);
    }
    bool light() const { return average().getPerceivedBrightness() > 0.55f; }
    ColourGradient gradient (Rectangle<float> r, float ang) const
    {
        const float a = degreesToRadians (ang), dx = std::cos (a), dy = std::sin (a);
        const float ext = 0.5f * (std::abs (dx) * r.getWidth() + std::abs (dy) * r.getHeight());
        const auto c = r.getCentre();
        const auto s = sorted();
        ColourGradient cg (s.front().c, c.x - dx * ext, c.y - dy * ext, s.back().c, c.x + dx * ext, c.y + dy * ext, false);
        for (auto& st : s) if (st.pos > 0.0005f && st.pos < 0.9995f) cg.addColour (st.pos, st.c);
        return cg;
    }
    void setFill (Graphics& g, Rectangle<float> r) const { g.setGradientFill (gradient (r, angle)); }
    XmlElement* toXml (const String& id) const
    {
        auto* x = new XmlElement ("Surface"); x->setAttribute ("id", id); x->setAttribute ("angle", angle); x->setAttribute ("material", material); x->setAttribute ("amount", amount);
        for (auto& s : stops) { auto* p = x->createNewChildElement ("Stop"); p->setAttribute ("pos", s.pos); p->setAttribute ("colour", s.c.toString()); }
        return x;
    }
    void fromXml (const XmlElement& x)
    {
        angle = (float) x.getDoubleAttribute ("angle", 90); material = jlimit (0, kMaterials - 1, x.getIntAttribute ("material", 0)); amount = (float) x.getDoubleAttribute ("amount", 0.6);
        std::vector<Stop> st;
        for (auto* p : x.getChildWithTagNameIterator ("Stop")) st.push_back ({ (float) p->getDoubleAttribute ("pos"), Colour::fromString (p->getStringAttribute ("colour")) });
        if (st.size() >= 2) stops = st;
    }
};
inline Surface mk (std::initializer_list<Stop> st, int mat = MatFlat, float amt = 0.6f, float ang = 90.0f) { Surface s; s.stops = st; s.material = mat; s.amount = amt; s.angle = ang; return s; }
inline Colour C (uint32 argb) { return Colour (argb); }

struct Look
{
    Surface surf[kSurfaces];
    Colour pointer { 0xffece6d6 }, numbers { 0xffd8d2c4 }, text { 0xffece6d6 }, dim { 0xff9aa1a6 }, headText { 0xffece6d6 },
           buttonText { 0xffe8e4da }, menuText { 0xffece6d6 }, screenText { 0xff9df0b0 }, lit { 0xffffb43c }, accent { 0xff6fa0d8 };
    Colour panel, section, knob;       // flat averages, for the pages drawn plainly
    float textScale = 1.0f;
    String theme = "GRAPHITE"; bool edited = false;
    int version = 1, sv[kSurfaces] {};
    Look() { applyBuiltin (0); }

    struct Item { const char* name; Colour Look::* c; };
    static const std::vector<Item>& items()
    {
        static const std::vector<Item> v { { "Knob pointers", &Look::pointer }, { "Numbers around knobs", &Look::numbers }, { "Text", &Look::text },
                                           { "Small text", &Look::dim }, { "Header text", &Look::headText }, { "Button text", &Look::buttonText },
                                           { "Menu text", &Look::menuText }, { "Screen text", &Look::screenText }, { "Lit buttons", &Look::lit },
                                           { "Voice lights", &Look::accent } };
        return v;
    }
    void derive() { panel = surf[SPanel].average(); section = surf[SSection].average(); knob = surf[SKnob].average(); ++version; }
    void touch (int s) { if (s >= 0 && s < kSurfaces) ++sv[s]; else for (auto& v : sv) ++v; derive(); }

    // ---------------------------------------------------------------- built-in themes
    static StringArray builtinNames()
    {
        return { "GRAPHITE", "WALNUT", "BRUSHED ALUMINIUM", "BLACK ANODISED", "WALNUT + ALUMINIUM", "SILVER MODULES", "WOODEN MONO", "BLACK POLY", "THREE-WAY" };
    }
    void applyBuiltin (int t)
    {
        const Surface walnut = mk ({ { 0.0f, C (0xff5e3b25) }, { 0.45f, C (0xff6e462c) }, { 1.0f, C (0xff4a2d1b) } }, MatWood, 0.75f);
        const Surface walnutDark = mk ({ { 0.0f, C (0xff452a19) }, { 0.5f, C (0xff52321f) }, { 1.0f, C (0xff352013) } }, MatWood, 0.8f);
        const Surface alu = mk ({ { 0.0f, C (0xffc7cbcf) }, { 0.42f, C (0xffdcdfe2) }, { 1.0f, C (0xffb2b6bb) } }, MatBrushed, 0.8f);
        const Surface aluSection = mk ({ { 0.0f, C (0xffd2d5d8) }, { 1.0f, C (0xffaeb2b7) } }, MatBrushed, 0.75f);
        const Surface anod = mk ({ { 0.0f, C (0xff232528) }, { 0.5f, C (0xff1a1b1e) }, { 1.0f, C (0xff121315) } }, MatAnodised, 0.6f);
        const Surface anodSection = mk ({ { 0.0f, C (0xff2d2f34) }, { 1.0f, C (0xff1e2023) } }, MatAnodised, 0.5f);
        const Surface blackKnob = mk ({ { 0.0f, C (0xff3a3b3e) }, { 1.0f, C (0xff0e0e10) } });
        const Surface aluCap = mk ({ { 0.0f, C (0xffeef0f2) }, { 0.55f, C (0xffc2c6ca) }, { 1.0f, C (0xff969ba1) } }, MatBrushed, 0.9f);
        const Surface blackCap = mk ({ { 0.0f, C (0xff3c3d41) }, { 1.0f, C (0xff151618) } }, MatBrushed, 0.6f);
        const Surface darkBtn = mk ({ { 0.0f, C (0xff35383d) }, { 1.0f, C (0xff1b1d20) } });
        const Surface lightBtn = mk ({ { 0.0f, C (0xffeeece6) }, { 1.0f, C (0xffc6c2b8) } });
        const Surface menu = mk ({ { 0.0f, C (0xff141517) }, { 1.0f, C (0xff1f2124) } });
        const Surface green = mk ({ { 0.0f, C (0xff0f1a14) }, { 1.0f, C (0xff09110c) } });
        const Surface amber = mk ({ { 0.0f, C (0xff1d140b) }, { 1.0f, C (0xff120c06) } });
        const Surface red = mk ({ { 0.0f, C (0xff220606) }, { 1.0f, C (0xff150303) } });
        const Surface blue = mk ({ { 0.0f, C (0xff0b1722) }, { 1.0f, C (0xff070f17) } });
        const Surface ivory = mk ({ { 0.0f, C (0xfff6f3ec) }, { 0.8f, C (0xffe6e1d6) }, { 1.0f, C (0xffcfc9bc) } });
        const Surface ebony = mk ({ { 0.0f, C (0xff3a3a3d) }, { 0.15f, C (0xff1c1c1e) }, { 1.0f, C (0xff070708) } });
        // defaults: the graphite panel the OBM-8 always had
        surf[SPanel] = mk ({ { 0.0f, C (0xff22262a) }, { 1.0f, C (0xff1a1d20) } });
        surf[SHeader] = mk ({ { 0.0f, C (0xff272b2f) }, { 1.0f, C (0xff1c1f22) } });
        surf[SSection] = mk ({ { 0.0f, C (0xff30353a) }, { 1.0f, C (0xff262a2f) } });
        surf[SKnob] = mk ({ { 0.0f, C (0xff50545a) }, { 1.0f, C (0xff25282c) } });
        surf[SCap] = mk ({ { 0.0f, C (0xff4a4e54) }, { 1.0f, C (0xff2d3035) } });
        surf[SButton] = darkBtn; surf[SMenu] = menu; surf[SScreen] = green; surf[SKeys] = ivory; surf[SBlackKeys] = ebony;
        pointer = C (0xffece6d6); numbers = C (0xffd8d2c4); text = C (0xffece6d6); dim = C (0xff9aa1a6); headText = C (0xffece6d6);
        buttonText = C (0xffe8e4da); menuText = C (0xffece6d6); screenText = C (0xff9df0b0); lit = C (0xffffb43c); accent = C (0xff6fa0d8);
        auto darkText = [this] { numbers = C (0xff1c1e21); text = C (0xff16181b); dim = C (0xff3d434a); };
        switch (t) {
            case 1:     // WALNUT: wood everywhere, black knobs with machined caps, cream keys
                surf[SPanel] = walnut; surf[SHeader] = walnutDark;
                surf[SSection] = mk ({ { 0.0f, C (0xff34200f) }, { 1.0f, C (0xff28180b) } }, MatWood, 0.6f);
                surf[SKnob] = blackKnob; surf[SCap] = aluCap; surf[SButton] = lightBtn; surf[SMenu] = mk ({ { 0.0f, C (0xff1c120b) }, { 1.0f, C (0xff26180f) } }); surf[SScreen] = amber;
                pointer = C (0xff1a1a1a); numbers = C (0xfff3e6cc); text = C (0xfff6ead3); dim = C (0xffcdb898); headText = C (0xfff6ead3);
                buttonText = C (0xff1c1712); menuText = C (0xfff3e6cc); screenText = C (0xffffbf5a); lit = C (0xffffc23a); accent = C (0xffffb43c); break;
            case 2:     // BRUSHED ALUMINIUM
                surf[SPanel] = alu; surf[SHeader] = mk ({ { 0.0f, C (0xff9fa4a9) }, { 1.0f, C (0xffbabec2) } }, MatBrushed, 0.9f);
                surf[SSection] = aluSection; surf[SKnob] = blackKnob; surf[SCap] = aluCap; surf[SButton] = darkBtn; surf[SScreen] = blue;
                pointer = C (0xff111214); darkText(); headText = C (0xff15171a); buttonText = C (0xffe9e7e2); screenText = C (0xff7fd0ff); lit = C (0xffffb000); accent = C (0xff1f6fd6); break;
            case 3:     // BLACK ANODISED
                surf[SPanel] = anod; surf[SHeader] = mk ({ { 0.0f, C (0xff2b2d31) }, { 1.0f, C (0xff18191c) } }, MatAnodised, 0.6f);
                surf[SSection] = anodSection; surf[SKnob] = mk ({ { 0.0f, C (0xff4a4d52) }, { 1.0f, C (0xff16171a) } }, MatAnodised, 0.5f);
                surf[SCap] = mk ({ { 0.0f, C (0xff5d6066) }, { 1.0f, C (0xff22242a) } }, MatBrushed, 0.8f); surf[SButton] = darkBtn;
                pointer = C (0xfff2f2f2); numbers = C (0xffd9dce0); text = C (0xffeceef0); dim = C (0xff8f959c); headText = C (0xffeceef0); accent = C (0xff59a5ff); break;
            case 4:     // WALNUT + ALUMINIUM: a wooden case, aluminium plates
                surf[SPanel] = walnut; surf[SHeader] = walnutDark; surf[SSection] = aluSection; surf[SKnob] = blackKnob; surf[SCap] = aluCap;
                surf[SButton] = darkBtn; surf[SScreen] = amber;
                pointer = C (0xff121212); darkText(); headText = C (0xfff6ead3); buttonText = C (0xffe9e6df); screenText = C (0xffffbf5a); lit = C (0xffffb000); accent = C (0xffffb000); break;
            case 5:     // SILVER MODULES: a wooden cabinet of aluminium modules, black knobs, light keys (after the Oberheim 8-Voice)
                surf[SPanel] = walnut; surf[SHeader] = walnutDark;
                surf[SSection] = mk ({ { 0.0f, C (0xffd4d8dc) }, { 1.0f, C (0xffb4b9bf) } }, MatBrushed, 0.7f);
                surf[SKnob] = mk ({ { 0.0f, C (0xff2e2e31) }, { 1.0f, C (0xff0b0b0c) } }); surf[SCap] = blackCap; surf[SButton] = lightBtn; surf[SScreen] = red;
                pointer = C (0xfff0f0f0); numbers = C (0xff14161a); text = C (0xff121418); dim = C (0xff3a4048); headText = C (0xfff3e7d0);
                buttonText = C (0xff17191c); screenText = C (0xffff5a3a); lit = C (0xffffb000); accent = C (0xffff4a2a); break;
            case 6:     // WOODEN MONO: black panel in a wooden case, black knobs with silver caps (after the Minimoog)
                surf[SPanel] = mk ({ { 0.0f, C (0xff1b1b1b) }, { 1.0f, C (0xff111111) } }); surf[SHeader] = walnut;
                surf[SSection] = mk ({ { 0.0f, C (0xff212121) }, { 1.0f, C (0xff171717) } }); surf[SKnob] = blackKnob; surf[SCap] = aluCap;
                surf[SButton] = lightBtn; surf[SScreen] = amber;
                pointer = C (0xff111111); numbers = C (0xfff2f2f2); text = C (0xfff4f4f4); dim = C (0xffb9b9b9); headText = C (0xfff6ead3);
                buttonText = C (0xff151515); screenText = C (0xffffbf5a); lit = C (0xffffb43c); accent = C (0xffff9a2a); break;
            case 7:     // BLACK POLY: black panel, wooden sides, grey keys, red display (after the Memorymoog)
                surf[SPanel] = mk ({ { 0.0f, C (0xff1d1e20) }, { 1.0f, C (0xff111213) } }, MatAnodised, 0.5f); surf[SHeader] = walnut;
                surf[SSection] = mk ({ { 0.0f, C (0xff28292c) }, { 1.0f, C (0xff1c1d1f) } });
                surf[SKnob] = mk ({ { 0.0f, C (0xff3e3f42) }, { 1.0f, C (0xff141416) } }); surf[SCap] = mk ({ { 0.0f, C (0xff2c2d30) }, { 1.0f, C (0xff111113) } }, MatAnodised, 0.6f);
                surf[SButton] = mk ({ { 0.0f, C (0xffdcdcd8) }, { 1.0f, C (0xffaeaea9) } }); surf[SScreen] = red;
                pointer = C (0xfff5f5f5); numbers = C (0xffe2e2e2); text = C (0xfff0f0f0); dim = C (0xffa3a3a3); headText = C (0xfff6ead3);
                buttonText = C (0xff141414); screenText = C (0xffff3b2a); lit = C (0xffffb43c); accent = C (0xffff3b2a); break;
            case 8:     // THREE-WAY: black anodised panel, wooden header, aluminium plates, green screen
                surf[SPanel] = anod; surf[SHeader] = walnut; surf[SSection] = aluSection; surf[SKnob] = blackKnob; surf[SCap] = aluCap; surf[SButton] = darkBtn;
                pointer = C (0xff111111); darkText(); headText = C (0xfff6ead3); buttonText = C (0xffe9e7e2); lit = C (0xffffb000); accent = C (0xffffb000); break;
            default: break;
        }
        theme = builtinNames()[jlimit (0, builtinNames().size() - 1, t)]; edited = false;
        touch (-1);
    }

    // ---------------------------------------------------------------- files
    static File dir() { return obmDataDir(); }
    static File file() { return dir().getChildFile ("Look.xml"); }
    static File themeDir() { return dir().getChildFile ("Themes"); }
    static StringArray userThemes() { StringArray r; for (auto& f : themeDir().findChildFiles (File::findFiles, false, "*.xml")) r.add (f.getFileNameWithoutExtension()); r.sortNatural(); return r; }
    std::unique_ptr<XmlElement> themeXml() const
    {
        auto x = std::make_unique<XmlElement> ("OBM8Theme"); x->setAttribute ("name", theme);
        for (int i = 0; i < kSurfaces; ++i) x->addChildElement (surf[i].toXml (String (surfName (i)).removeCharacters (" ")));
        for (auto& it : items()) x->setAttribute (String (it.name).removeCharacters (" "), (this->*it.c).toString());
        return x;
    }
    void readTheme (const XmlElement& x)
    {
        for (int i = 0; i < kSurfaces; ++i)
            for (auto* s : x.getChildWithTagNameIterator ("Surface")) if (s->getStringAttribute ("id") == String (surfName (i)).removeCharacters (" ")) surf[i].fromXml (*s);
        for (auto& it : items()) { const auto k = String (it.name).removeCharacters (" "); if (x.hasAttribute (k)) this->*it.c = Colour::fromString (x.getStringAttribute (k)); }
        theme = x.getStringAttribute ("name", theme);
    }
    bool saveTheme (const String& rawName)
    {
        const String n = File::createLegalFileName (rawName.trim()); if (n.isEmpty()) return false;
        themeDir().createDirectory(); theme = n; edited = false;
        const bool ok = themeXml()->writeTo (themeDir().getChildFile (n + ".xml"));
        save(); return ok;
    }
    bool loadUserTheme (const String& n)
    {
        auto x = XmlDocument::parse (themeDir().getChildFile (n + ".xml")); if (x == nullptr) return false;
        applyBuiltin (0); readTheme (*x); theme = n; edited = false; touch (-1); save(); return true;
    }
    void save() const
    {
        XmlElement x ("OBM8Look"); x.setAttribute ("textScale", textScale); x.setAttribute ("edited", edited);
        x.addChildElement (themeXml().release());
        x.writeTo (file());
    }
    // the whole look as one line of XML (for presets), and back
    String toLine() const
    {
        XmlElement x ("OBM8Look"); x.setAttribute ("textScale", textScale); x.setAttribute ("edited", edited);
        x.addChildElement (themeXml().release());
        return x.toString (XmlElement::TextFormat().singleLine().withoutHeader());
    }
    bool fromLine (const String& s)
    {
        auto x = XmlDocument::parse (s); if (x == nullptr || ! x->hasTagName ("OBM8Look")) return false;
        textScale = (float) x->getDoubleAttribute ("textScale", textScale);
        if (auto* t = x->getChildByName ("OBM8Theme")) {
            const String n = t->getStringAttribute ("name"); const int bi = builtinNames().indexOf (n);
            applyBuiltin (bi >= 0 ? bi : 0); readTheme (*t); edited = x->getBoolAttribute ("edited", false);
        }
        touch (-1); save(); return true;
    }
    void load()
    {
        auto x = XmlDocument::parse (file()); if (x == nullptr) return;
        textScale = (float) x->getDoubleAttribute ("textScale", 1.0);
        if (auto* t = x->getChildByName ("OBM8Theme")) {
            const String n = t->getStringAttribute ("name"); const int bi = builtinNames().indexOf (n);
            applyBuiltin (bi >= 0 ? bi : 0); readTheme (*t); edited = x->getBoolAttribute ("edited", false);
        } else {
            // a look saved by an earlier OBM-8: its flat colours become flat surfaces
            auto col = [&] (const char* k, Colour def) { return x->hasAttribute (k) ? Colour::fromString (x->getStringAttribute (k)) : def; };
            const Colour p = col ("Panel", C (0xff1e2124)), s = col ("Sections", C (0xff2a2e33)), k = col ("Knobs", C (0xff3a3d42));
            surf[SPanel] = mk ({ { 0.0f, p.brighter (0.06f) }, { 1.0f, p.darker (0.06f) } });
            surf[SHeader] = mk ({ { 0.0f, p.brighter (0.08f) }, { 1.0f, p.darker (0.05f) } });
            surf[SSection] = mk ({ { 0.0f, s.brighter (0.06f) }, { 1.0f, s.darker (0.06f) } });
            surf[SKnob] = mk ({ { 0.0f, k.brighter (0.35f) }, { 1.0f, k.darker (0.4f) } });
            surf[SCap] = mk ({ { 0.0f, k.brighter (0.25f) }, { 1.0f, k.darker (0.2f) } });
            pointer = col ("Knobpointers", pointer); numbers = col ("Numbersaroundknobs", numbers); text = col ("Text", text); dim = col ("Smalltext", dim);
            lit = col ("Litbuttons", lit); accent = col ("Voicelights", accent); headText = text; menuText = text;
            edited = true;
        }
        touch (-1);
    }
    static Look& get() { static Look l; static bool once = [] { l.load(); return true; } (); (void) once; return l; }
};

//==============================================================================
// Materials, rendered once into an image per surface and size (and again when that surface changes)
namespace tex
{
inline bool& draft() { static bool d = false; return d; }       // while dragging: quicker, softer textures
inline void material (Image& img, const Surface& s, uint32 seed, float sc)
{
    const int W = img.getWidth(), H = img.getHeight();
    Graphics g (img);
    s.setFill (g, Rectangle<float> (0, 0, (float) W, (float) H)); g.fillAll();
    Random rnd ((int64) seed);
    const float a = jlimit (0.0f, 1.0f, s.amount);
    if (s.material == MatBrushed) {
        // fine streaks along the grain, then a broad sheen across
        for (int y = 0; y < H; ++y) {
            int x = -rnd.nextInt (jmax (1, W / 2));
            while (x < W) {
                const int len = 12 + rnd.nextInt (jmax (2, W / 3));
                const float v = rnd.nextFloat() * 2.0f - 1.0f;
                g.setColour ((v > 0 ? Colours::white : Colours::black).withAlpha (std::abs (v) * 0.075f * a));
                g.fillRect ((float) x, (float) y, (float) len, 1.0f);
                x += len + rnd.nextInt (30);
            }
        }
        ColourGradient sh (Colours::white.withAlpha (0.0f), 0, 0, Colours::white.withAlpha (0.0f), (float) W, (float) H * 0.6f, false);
        sh.addColour (0.38, Colours::white.withAlpha (0.08f * a)); sh.addColour (0.5, Colours::white.withAlpha (0.15f * a)); sh.addColour (0.62, Colours::white.withAlpha (0.08f * a));
        g.setGradientFill (sh); g.fillAll();
    } else if (s.material == MatWood) {
        // grain: long wavy lines, dark and light, a little closer in places; then pores
        const int lines = jmax (8, (int) (H / (2.6f * sc)));
        for (int i = 0; i < lines; ++i) {
            const float y0 = rnd.nextFloat() * H, amp = (1.5f + rnd.nextFloat() * 7.0f) * sc;
            const float fq = (0.0025f + rnd.nextFloat() * 0.004f) / sc, ph = rnd.nextFloat() * 6.283f, fq2 = fq * (2.3f + rnd.nextFloat()), ph2 = rnd.nextFloat() * 6.283f;
            Path p; p.startNewSubPath (0, y0);
            for (int x = 0; x <= W + 8; x += 8) p.lineTo ((float) x, y0 + amp * std::sin (x * fq + ph) + amp * 0.35f * std::sin (x * fq2 + ph2));
            const bool dark = rnd.nextFloat() < 0.72f;
            g.setColour ((dark ? C (0xff160b04) : C (0xffe0bc90)).withAlpha ((dark ? 0.08f + 0.2f * rnd.nextFloat() : 0.04f + 0.08f * rnd.nextFloat()) * a));
            g.strokePath (p, PathStrokeType ((0.5f + rnd.nextFloat() * 1.9f) * sc));
        }
        const int pores = (int) (W * H / (260.0f * sc * sc));
        g.setColour (C (0xff120802).withAlpha (0.22f * a));
        for (int i = 0; i < pores; ++i) { const float x = rnd.nextFloat() * W, y = rnd.nextFloat() * H; g.fillRect (x, y, (2.0f + rnd.nextFloat() * 6.0f) * sc, 0.7f * sc); }
        ColourGradient sh (Colours::white.withAlpha (0.07f * a), 0, 0, Colours::black.withAlpha (0.10f * a), 0, (float) H, false);
        g.setGradientFill (sh); g.fillAll();
    } else if (s.material == MatAnodised) {
        // the fine grain of anodised metal, and a soft sheen
        Image::BitmapData bd (img, Image::BitmapData::readWrite);
        const float k = 9.0f * a;
        for (int y = 0; y < H; ++y) {
            auto* p = bd.getLinePointer (y);
            for (int x = 0; x < W; ++x, p += bd.pixelStride) {
                const int n = (int) ((rnd.nextFloat() - 0.5f) * k);
                for (int c = 0; c < 3; ++c) p[c] = (uint8) jlimit (0, 255, (int) p[c] + n);
            }
        }
        ColourGradient sh (Colours::white.withAlpha (0.0f), 0, 0, Colours::white.withAlpha (0.0f), (float) W, (float) H, false);
        sh.addColour (0.45, Colours::white.withAlpha (0.06f * a)); sh.addColour (0.55, Colours::white.withAlpha (0.06f * a));
        g.setGradientFill (sh); g.fillAll();
    }
}
struct Entry { int w, h, ver; float sc; Image img; };
// The textures are graphics-card images (Direct2D on Windows). They must never outlive JUCE: a static holding them
// is destroyed only when the host unloads the plugin, after JUCE has shut its graphics down, and releasing them
// then can hang the host (removing the plugin froze Studio One). So they live in a JUCE singleton that JUCE deletes
// while it shuts down, and the editor empties it when the last window closes.
struct Store : public DeletedAtShutdown
{
    std::vector<Entry> c[kSurfaces];
    ~Store() override { clearSingletonInstance(); }
    JUCE_DECLARE_SINGLETON_INLINE (Store, false)
};
inline std::vector<Entry>& cache (int s) { return Store::getInstance()->c[jlimit (0, kSurfaces - 1, s)]; }
inline void releaseAll() { if (auto* st = Store::getInstanceWithoutCreating()) for (auto& v : st->c) v.clear(); }
// the texture of surface s for an area of w x h (logical pixels)
inline const Image& get (int s, int w, int h)
{
    const auto& L = Look::get();
    const float big = (float) jmax (w, h);
    const float sc = draft() ? 0.5f : jmin (2.0f, 2400.0f / jmax (1.0f, big));
    auto& c = cache (s);
    for (auto& e : c) if (e.w == w && e.h == h && e.ver == L.sv[s] && e.sc == sc) return e.img;
    c.erase (std::remove_if (c.begin(), c.end(), [&] (const Entry& e) { return e.ver != L.sv[s] || (e.w == w && e.h == h); }), c.end());
    Entry e { w, h, L.sv[s], sc, Image (Image::ARGB, jmax (1, (int) std::ceil (w * sc)), jmax (1, (int) std::ceil (h * sc)), false) };
    material (e.img, L.surf[s], (uint32) (s * 7919 + w * 31 + h), sc);
    c.push_back (std::move (e));
    if (c.size() > 24) c.erase (c.begin());
    return c.back().img;
}
// paint surface s into r, rounded by 'corner'
inline void paint (Graphics& g, int s, Rectangle<float> r, float corner)
{
    const auto& L = Look::get();
    if (L.surf[s].material == MatFlat) { L.surf[s].setFill (g, r); g.fillRoundedRectangle (r, corner); return; }
    Graphics::ScopedSaveState st (g);
    Path p; p.addRoundedRectangle (r, corner); g.reduceClipRegion (p);
    g.setOpacity (1.0f);                                    // images take the alpha of the colour set last
    g.drawImage (get (s, (int) std::ceil (r.getWidth()), (int) std::ceil (r.getHeight())), r.withSize (std::ceil (r.getWidth()), std::ceil (r.getHeight())));
}
}

//==============================================================================
// 3D parts
namespace draw3d
{
// a knob: shadow on the panel, the skirt with its knurl, a bevel, the cap (machined, anodised or moulded), the pointer
inline void knob (Graphics& g, Point<float> c, float d, float ang)
{
    const auto& L = Look::get(); const auto& sk = L.surf[SKnob]; const auto& cp = L.surf[SCap];
    {   // shadow, falling down and right
        const auto sc = c.translated (d * 0.05f, d * 0.1f);
        ColourGradient sh (Colours::black.withAlpha (0.5f), sc.x, sc.y, Colours::black.withAlpha (0.0f), sc.x + d * 0.62f, sc.y, true);
        g.setGradientFill (sh); g.fillEllipse (Rectangle<float> (d * 1.24f, d * 1.24f).withCentre (sc));
    }
    auto k = Rectangle<float> (d, d).withCentre (c);
    sk.setFill (g, k); g.fillEllipse (k);
    g.setColour (Colours::black.withAlpha (0.22f));
    for (int i = 0; i < 40; ++i) { const float a = i * MathConstants<float>::twoPi / 40.0f; g.drawLine (Line<float> (c.getPointOnCircumference (d * 0.41f, a), c.getPointOnCircumference (d * 0.495f, a)), 0.7f); }
    { ColourGradient rim (Colours::white.withAlpha (0.28f), c.x, k.getY(), Colours::black.withAlpha (0.45f), c.x, k.getBottom(), false);
      g.setGradientFill (rim); g.drawEllipse (k.reduced (0.5f), 1.1f); }
    // bevel down to the cap: darker above, catching light below
    auto t = k.reduced (d * 0.15f);
    { ColourGradient bev (Colours::black.withAlpha (0.42f), c.x, t.getY() - d * 0.03f, Colours::white.withAlpha (0.16f), c.x, t.getBottom() + d * 0.03f, false);
      g.setGradientFill (bev); g.fillEllipse (t.expanded (d * 0.035f)); }
    cp.setFill (g, t); g.fillEllipse (t);
    const float tr = t.getWidth() * 0.5f;
    if (cp.material == MatBrushed) {           // spun metal: fine rings, and the two bright wedges they throw
        for (int i = 1; i < 14; ++i) { g.setColour ((i & 1 ? Colours::white : Colours::black).withAlpha (0.05f * cp.amount)); g.drawEllipse (t.reduced (tr * i / 14.0f), 0.6f); }
        for (float a0 : { -0.8f, 2.35f }) {
            Path w; w.addPieSegment (t, a0 - 0.32f, a0 + 0.32f, 0.0f);
            ColourGradient wg (Colours::white.withAlpha (0.30f * cp.amount), c.x, c.y, Colours::white.withAlpha (0.0f), c.x + tr, c.y, true);
            g.setGradientFill (wg); g.fillPath (w);
        }
    } else {                                    // moulded or anodised: one soft highlight, upper left
        ColourGradient spec (Colours::white.withAlpha (cp.material == MatAnodised ? 0.18f : 0.24f), t.getX() + t.getWidth() * 0.34f, t.getY() + t.getHeight() * 0.26f,
                             Colours::white.withAlpha (0.0f), t.getCentreX() + tr * 0.2f, t.getCentreY() + tr * 0.35f, true);
        g.setGradientFill (spec); g.fillEllipse (t);
    }
    g.setColour (Colours::black.withAlpha (0.35f)); g.drawEllipse (t, 0.8f);
    // the pointer, engraved
    const auto p0 = c.getPointOnCircumference (tr * 0.22f, ang), p1 = c.getPointOnCircumference (tr * 0.94f, ang);
    g.setColour (Colours::black.withAlpha (0.45f)); g.drawLine (Line<float> (p0.translated (0, 1.0f), p1.translated (0, 1.0f)), 2.6f);
    g.setColour (L.pointer); g.drawLine (Line<float> (p0, p1), 2.2f);
}
// a key cap that fits its text, all the same height; lit = yellow (or the theme's lit colour)
inline void button (Graphics& g, Rectangle<float> r, const String& txt, bool on, bool over, bool enabled = true)
{
    const auto& L = Look::get(); const auto& s = L.surf[SButton];
    const auto f = uiFont (12.0f, 2);
    const float tw = GlyphArrangement::getStringWidth (f, txt);
    const float h = jmin (r.getHeight() - 2.0f, 20.0f), w = jmin (r.getWidth() - 2.0f, tw + 16.0f);
    auto cap = Rectangle<float> (w, h).withCentre (r.getCentre());
    g.setColour (Colours::black.withAlpha (0.38f)); g.fillRoundedRectangle (cap.translated (0, 1.6f).expanded (0.6f), 3.6f);
    s.setFill (g, cap); g.fillRoundedRectangle (cap, 3.0f);
    const bool light = s.light();
    if (on) {
        g.setColour (L.lit.withAlpha (light ? 0.55f : 0.14f)); g.fillRoundedRectangle (cap, 3.0f);
        if (! light) { ColourGradient gl (L.lit.withAlpha (0.22f), cap.getCentreX(), cap.getCentreY(), L.lit.withAlpha (0.0f), cap.getRight(), cap.getCentreY(), true); g.setGradientFill (gl); g.fillRoundedRectangle (cap, 3.0f); }
    } else if (over) { g.setColour (Colours::white.withAlpha (0.07f)); g.fillRoundedRectangle (cap, 3.0f); }
    g.setColour (Colours::white.withAlpha (light ? 0.55f : 0.2f)); g.drawLine (cap.getX() + 3, cap.getY() + 0.9f, cap.getRight() - 3, cap.getY() + 0.9f, 1.0f);
    g.setColour (Colours::black.withAlpha (0.5f)); g.drawRoundedRectangle (cap, 3.0f, 0.8f);
    g.setFont (f);
    if (on && ! light) {
        g.setColour (L.lit.withAlpha (0.3f));
        for (auto d : { Point<float> (-1, 0), Point<float> (1, 0), Point<float> (0, -1), Point<float> (0, 1) }) g.drawText (txt, cap.translated (d.x, d.y), Justification::centred, false);
    }
    g.setColour ((on ? (light ? L.buttonText : L.lit) : L.buttonText.withAlpha (over ? 1.0f : 0.86f)).withMultipliedAlpha (enabled ? 1.0f : 0.4f));
    g.drawText (txt, cap, Justification::centred, false);
}
// a recessed well (menus, value boxes): the menu surface, shaded in
inline void well (Graphics& g, Rectangle<float> r, float corner = 4.0f)
{
    const auto& L = Look::get();
    L.surf[SMenu].setFill (g, r); g.fillRoundedRectangle (r, corner);
    ColourGradient in (Colours::black.withAlpha (0.35f), r.getX(), r.getY(), Colours::black.withAlpha (0.0f), r.getX(), r.getY() + jmin (8.0f, r.getHeight() * 0.5f), false);
    g.setGradientFill (in); g.fillRoundedRectangle (r, corner);
    g.setColour (Colours::black.withAlpha (0.55f)); g.drawRoundedRectangle (r, corner, 1.0f);
    g.setColour (Colours::white.withAlpha (0.09f)); g.drawLine (r.getX() + corner, r.getBottom() + 0.6f, r.getRight() - corner, r.getBottom() + 0.6f, 1.0f);
}
// a raised plate (sections, page boxes): shadow, the surface, a bevel, and screws when it is metal
inline void plate (Graphics& g, int s, Rectangle<float> r, float corner = 6.0f, bool screws = true)
{
    const auto& L = Look::get();
    for (int i = 3; i >= 1; --i) { g.setColour (Colours::black.withAlpha (0.11f)); g.fillRoundedRectangle (r.translated (0, (float) i * 0.9f).expanded ((float) i * 0.6f), corner + i); }
    tex::paint (g, s, r, corner);
    g.setColour (Colours::white.withAlpha (L.surf[s].light() ? 0.5f : 0.1f)); g.drawLine (r.getX() + corner, r.getY() + 0.8f, r.getRight() - corner, r.getY() + 0.8f, 1.0f);
    g.setColour (Colours::black.withAlpha (0.5f)); g.drawRoundedRectangle (r.reduced (0.4f), corner, 0.9f);
    const int m = L.surf[s].material;
    if (screws && (m == MatBrushed || m == MatAnodised) && r.getWidth() > 120 && r.getHeight() > 60) {
        for (auto p : { Point<float> (r.getX() + 7, r.getY() + 7), Point<float> (r.getRight() - 7, r.getY() + 7), Point<float> (r.getX() + 7, r.getBottom() - 7), Point<float> (r.getRight() - 7, r.getBottom() - 7) }) {
            auto e = Rectangle<float> (7, 7).withCentre (p);
            g.setColour (Colours::black.withAlpha (0.4f)); g.fillEllipse (e.translated (0, 0.8f));
            ColourGradient sg (C (0xffe8eaec), e.getX(), e.getY(), C (0xff7d8288), e.getRight(), e.getBottom(), false);
            g.setGradientFill (sg); g.fillEllipse (e);
            g.setColour (Colours::black.withAlpha (0.55f)); g.drawLine (Line<float> (e.getCentre().getPointOnCircumference (2.6f, 0.6f), e.getCentre().getPointOnCircumference (2.6f, 0.6f + MathConstants<float>::pi)), 1.0f);
        }
    }
}
}
