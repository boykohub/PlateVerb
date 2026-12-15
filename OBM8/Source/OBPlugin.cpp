// OBM-32: 32-voice analog synth. Minimoog controls, Oberheim Matrix-12 oscillators, 15-mode filter and circuits,
// six MIDI zones (channel, keys, transpose, Rotate / Reassign / Reset / Unison), modulation matrix, arpeggiator,
// chorus / flanger, delay and reverb. Pages for the zones, the matrix and the arpeggiator open over the panel.
#include "OBProcessor.h"
#include "FlexFonts.h"
#include <map>

#include "OBTheme.h"

// every text in the plugin is drawn this much larger than its nominal size (then times TEXT SIZE in the settings)
static constexpr float kTextBoost = 1.3f;
// the fonts, like the textures, belong to JUCE's lifetime (released while JUCE shuts down, not when the host
// unloads the plugin)
struct UiFonts : public DeletedAtShutdown
{
    Typeface::Ptr r = Typeface::createSystemTypefaceFor (flexfonts::InterRegular, (size_t) flexfonts::InterRegularSize);
    Typeface::Ptr s = Typeface::createSystemTypefaceFor (flexfonts::InterSemiBold, (size_t) flexfonts::InterSemiBoldSize);
    Typeface::Ptr b = Typeface::createSystemTypefaceFor (flexfonts::InterBold, (size_t) flexfonts::InterBoldSize);
    ~UiFonts() override { clearSingletonInstance(); }
    JUCE_DECLARE_SINGLETON_INLINE (UiFonts, false)
};
static Font uiFont (float h, int weight)        // 0 regular, 1 semibold, 2 bold
{
    auto* f = UiFonts::getInstance(); auto& r = f->r; auto& s = f->s; auto& b = f->b;
    return Font (FontOptions (weight == 2 ? b : weight == 1 ? s : r).withHeight (h * Look::get().textScale * kTextBoost).withKerningFactor (weight == 2 ? 0.06f : 0.0f));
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
    String name, tag; std::vector<Mark> marks; float forceD = 0; const float* led = nullptr;   // led: voice playing; tag: under the knob
    static float labelH() { return 11.5f * Look::get().textScale * kTextBoost + 5.0f; }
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
            g.drawText (m.text, Rectangle<float> (70, q.np * kTextBoost + 2).withCentre (q.c.getPointOnCircumference (q.rad, a)), Justification::centred, false);
        }
        // the knob, in 3D: shadow, knurled skirt, bevel, cap, engraved pointer
        draw3d::knob (g, q.c, q.d, ang (pos));
        if (tag.isNotEmpty()) {
            g.setFont (uiFont (7.5f, 2)); g.setColour (L.dim);
            g.drawFittedText (tag, Rectangle<float> (q.d * 0.95f, 12).withCentre ({ q.c.x, q.c.y + q.d * 0.5f + q.np * 0.8f }).toNearestInt(), Justification::centred, 1, 0.85f);
        }
        g.setFont (uiFont (11.5f, 2)); g.setColour (L.text);
        g.drawFittedText (name, getLocalBounds().withTop (getHeight() - (int) labelH()), Justification::centred, 1, 0.8f);
        if (led != nullptr) {
            const auto lr = Rectangle<float> (8, 8).withCentre ({ 9.0f, 9.0f });
            g.setColour (Colours::black.withAlpha (0.4f)); g.fillEllipse (lr);
            g.setColour (L.accent.withAlpha (jlimit (0.0f, 1.0f, *led))); g.fillEllipse (lr.reduced (1));
        }
    }
};

//==============================================================================
// word switch: the word is the button, lit yellow when on
class Word : public TextButton
{
public:
    Word (const String& t = {}) { setButtonText (t); }
    void paintButton (Graphics& g, bool over, bool down) override
    {
        draw3d::button (g, getLocalBounds().toFloat(), getButtonText(), getToggleState() || down, over, isEnabled());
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
        draw3d::well (g, r);
        Path p; const float ax = r.getRight() - 10, ay = r.getCentreY();
        p.startNewSubPath (ax - 3.5f, ay - 2); p.lineTo (ax, ay + 2); p.lineTo (ax + 3.5f, ay - 2);
        g.setColour (L.menuText.withAlpha (isMouseOver (true) ? 1.0f : 0.7f)); g.strokePath (p, PathStrokeType (1.5f));
        if (getSelectedId() == 0 && getTextWhenNothingSelected().isNotEmpty()) {
            g.setFont (uiFont (12.0f, 1)); g.setColour (L.menuText.withAlpha (isMouseOver (true) ? 1.0f : 0.8f));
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
        const Colour mb = L.surf[SMenu].average();
        setColour (ComboBox::textColourId, L.menuText); setColour (Label::textColourId, L.menuText);
        setColour (PopupMenu::backgroundColourId, mb); setColour (PopupMenu::textColourId, L.menuText);
        setColour (PopupMenu::highlightedBackgroundColourId, mb.brighter (0.35f)); setColour (PopupMenu::highlightedTextColourId, L.lit);
        setColour (PopupMenu::headerTextColourId, L.menuText.withAlpha (0.6f));
        setColour (TooltipWindow::backgroundColourId, mb); setColour (TooltipWindow::textColourId, L.menuText);
        setColour (BubbleComponent::backgroundColourId, mb); setColour (BubbleComponent::outlineColourId, L.menuText.withAlpha (0.4f));
        setColour (TooltipWindow::outlineColourId, L.menuText.withAlpha (0.4f));
        setColour (TextEditor::backgroundColourId, mb); setColour (TextEditor::textColourId, L.menuText); setColour (TextEditor::outlineColourId, L.menuText.withAlpha (0.4f));
        setColour (AlertWindow::backgroundColourId, L.section); setColour (AlertWindow::textColourId, L.text); setColour (AlertWindow::outlineColourId, L.dim);
        setColour (TextButton::buttonColourId, L.surf[SButton].average()); setColour (TextButton::textColourOffId, L.buttonText); setColour (TextButton::textColourOnId, L.lit);
    }
    Font getComboBoxFont (ComboBox&) override { return uiFont (12.0f, 1); }
    Font getPopupMenuFont() override { return uiFont (13.0f, 1); }
    void positionComboBoxText (ComboBox& b, Label& l) override { l.setBounds (2, 0, b.getWidth() - 14, b.getHeight()); l.setFont (getComboBoxFont (b)); l.setJustificationType (Justification::centred); }
    void drawPopupMenuBackground (Graphics& g, int, int) override { g.fillAll (Look::get().surf[SMenu].average()); }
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
        draw3d::well (g, r);
        g.setColour (L.menuText); g.setFont (uiFont (12.0f, 1));
        g.drawText (noteName ((int) getValue()), r, Justification::centred, false);
    }
};

//==============================================================================
// value box: drag up / down, shows the value as text (keys, transpose, detune, CC numbers)
class DragBox : public Slider
{
public:
    std::function<String (int)> fmt;
    DragBox() : Slider (Slider::LinearBarVertical, Slider::NoTextBox) { setMouseDragSensitivity (300); setSliderSnapsToMousePosition (false); setDoubleClickReturnValue (true, 0.0); }
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        draw3d::well (g, r);
        if (isMouseOverOrDragging()) { g.setColour (L.menuText.withAlpha (0.35f)); g.drawRoundedRectangle (r, 4, 1.0f); }
        g.setColour (L.menuText); g.setFont (uiFont (12.0f, 1));
        g.drawText (fmt ? fmt ((int) std::round (getValue())) : String ((int) getValue()), r, Justification::centred, false);
    }
};

// matrix amount: a bar that fills from the centre, drag left / right, double-click for zero
class AmtBar : public Slider
{
public:
    AmtBar() : Slider (Slider::LinearHorizontal, Slider::NoTextBox) { setSliderSnapsToMousePosition (false); setDoubleClickReturnValue (true, 0.0); setMouseDragSensitivity (220); setVelocityBasedMode (false); }
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        draw3d::well (g, r);
        const float v = (float) getValue() / 100.0f, cx = r.getCentreX(), w = r.getWidth() * 0.5f - 3;
        auto bar = Rectangle<float> (v >= 0 ? cx : cx + v * w, r.getY() + 3, std::abs (v) * w, r.getHeight() - 6);
        g.setColour (L.lit.withAlpha (0.75f)); g.fillRoundedRectangle (bar, 2);
        g.setColour (L.dim.withAlpha (0.5f)); g.drawLine (cx, r.getY() + 1, cx, r.getY() + 4, 1.0f); g.drawLine (cx, r.getBottom() - 4, cx, r.getBottom() - 1, 1.0f);
        if (isMouseOverOrDragging()) { g.setColour (L.menuText.withAlpha (0.35f)); g.drawRoundedRectangle (r, 4, 1.0f); }
        g.setColour (L.menuText); g.setFont (uiFont (12.0f, 1));
        const int iv = (int) std::round (getValue());
        g.drawText ((iv > 0 ? "+" : "") + String (iv), r, Justification::centred, false);
    }
};

// the X that closes a page
struct CloseX : public Button
{
    CloseX() : Button ("close") {}
    void paintButton (Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds().toFloat().reduced (7);
        g.setColour (over ? Look::get().lit : Look::get().text.withAlpha (0.8f));
        g.drawLine (r.getX(), r.getY(), r.getRight(), r.getBottom(), 2.0f); g.drawLine (r.getRight(), r.getY(), r.getX(), r.getBottom(), 2.0f);
    }
};

// a page over the panel: dark backdrop, a box with its title, an X. Its header key or the X closes it.
class Page : public Component
{
public:
    std::function<void()> onClose;
    String title; int boxW = 800, boxH = 400;
    std::vector<std::pair<String, Rectangle<int>>> labels, heads;
    Page (const String& t, int w, int h) : title (t), boxW (w), boxH (h) { addAndMakeVisible (close); close.onClick = [this] { if (onClose) onClose(); }; }
    Rectangle<int> box;
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        g.fillAll (Colours::black.withAlpha (0.55f));
        draw3d::plate (g, SSection, box.toFloat(), 8, false);
        g.setColour (L.text); g.setFont (uiFont (18.0f, 2)); g.drawText (title, box.getX() + 20, box.getY() + 14, 400, 24, Justification::left);
        for (auto& h : heads) { g.setColour (Colours::black.withAlpha (L.surf[SSection].light() ? 0.07f : 0.16f)); g.fillRoundedRectangle (h.second.toFloat(), 6);
                                g.setColour (Colours::black.withAlpha (0.25f)); g.drawRoundedRectangle (h.second.toFloat(), 6, 0.8f); g.setColour (L.text); g.setFont (uiFont (12.0f, 2)); g.drawText (h.first, h.second.getX() + 10, h.second.getY() + 6, h.second.getWidth() - 20, 14, Justification::left); }
        g.setColour (L.dim); g.setFont (uiFont (10.5f, 2));
        for (auto& l : labels) g.drawFittedText (l.first, l.second, Justification::centred, 2);
        paintExtra (g);
    }
    virtual void paintExtra (Graphics&) {}
    virtual void layoutPage() {}
    void resized() override
    {
        box = getLocalBounds().withSizeKeepingCentre (boxW, boxH);
        close.setBounds (box.getRight() - 40, box.getY() + 12, 28, 28);
        labels.clear(); heads.clear();
        layoutPage();
    }
    void mouseDown (const MouseEvent& e) override { if (! box.contains (e.getPosition()) && onClose) onClose(); }
private:
    CloseX close;
};

using SA = AudioProcessorValueTreeState::SliderAttachment;
using BA = AudioProcessorValueTreeState::ButtonAttachment;
using CA = AudioProcessorValueTreeState::ComboBoxAttachment;
struct Attach
{
    AudioProcessorValueTreeState& st;
    std::vector<std::unique_ptr<SA>> s; std::vector<std::unique_ptr<BA>> b; std::vector<std::unique_ptr<CA>> c;
    explicit Attach (AudioProcessorValueTreeState& a) : st (a) {}
    void slider (Slider& k, const String& id) { s.push_back (std::make_unique<SA> (st, id, k)); }
    void toggle (Button& w, const String& id) { w.setClickingTogglesState (true); b.push_back (std::make_unique<BA> (st, id, w)); }
    void box (ComboBox& x, const String& id)
    {
        if (auto* p = dynamic_cast<AudioParameterChoice*> (st.getParameter (id))) { x.clear (dontSendNotification); for (int i = 0; i < p->choices.size(); ++i) x.addItem (p->choices[i], i + 1); }
        c.push_back (std::make_unique<CA> (st, id, x));
    }
    void clear() { s.clear(); b.clear(); c.clear(); }
};
static std::vector<Mark> zeroTen() { std::vector<Mark> m; for (int i = 0; i <= 10; ++i) m.push_back ({ i / 10.0f, i % 2 == 0 ? String (i) : String() }); return m; }
static std::vector<Mark> pctMarks() { return { { 0.0f, "0" }, { 0.25f, "" }, { 0.5f, "50" }, { 0.75f, "" }, { 1.0f, "100" } }; }
static std::vector<Mark> pctProp (const NormalisableRange<float>& r, std::initializer_list<float> vals, std::function<String (float)> f)
{
    std::vector<Mark> m; for (float v : vals) m.push_back ({ r.convertTo0to1 (v), f ? f (v) : String() }); return m;
}
static void equalise (const std::vector<Knob*>& ks)
{
    float D = 1e9f; for (auto* k : ks) { k->forceD = 0; D = jmin (D, k->naturalD()); }
    for (auto* k : ks) { k->forceD = D; k->repaint(); }
}

//==============================================================================
// ZONES: MIDI only. Which channel and keys go to which voices, transposed. Several zones may cover the same keys:
// give each its own transpose and voices, and one key plays a chord that rotates through the voices.
class ZonesPage : public Page
{
public:
    explicit ZonesPage (OBProcessor& p) : Page ("ZONES  -  VOICES", 1370, 752), proc (p), at (p.apvts)
    {
        for (int z = 0; z < obm::kZones; ++z) {
            on[z].setButtonText ("ON"); addAndMakeVisible (on[z]); at.toggle (on[z], zid (z, "on"));
            addAndMakeVisible (ch[z]); at.box (ch[z], zid (z, "ch"));
            addAndMakeVisible (as[z]); at.box (as[z], zid (z, "assign"));
            for (auto* d : { &lo[z], &hi[z] }) { d->fmt = [] (int v) { return noteName (v); }; addAndMakeVisible (*d); }
            at.slider (lo[z], zid (z, "lo")); at.slider (hi[z], zid (z, "hi"));
            tr[z].fmt = [] (int v) { return (v > 0 ? "+" : "") + String (v) + " st"; }; addAndMakeVisible (tr[z]); at.slider (tr[z], zid (z, "trans"));
        }
        for (int v = 0; v < obm::kVoices; ++v) {
            addAndMakeVisible (vz[v]); at.box (vz[v], vid (v, "zone"));
            vt[v].fmt = [] (int x) { return (x > 0 ? "+" : "") + String (x) + " st"; }; addAndMakeVisible (vt[v]); at.slider (vt[v], vid (v, "trans"));
            vd[v].fmt = [] (int x) { return (x > 0 ? "+" : "") + String (x) + " ct"; }; addAndMakeVisible (vd[v]); at.slider (vd[v], vid (v, "det"));
            pan[v].name = String (v + 1); pan[v].marks = { { 0.0f, "L" }, { 0.25f, "" }, { 0.5f, "C" }, { 0.75f, "" }, { 1.0f, "R" } };
            addAndMakeVisible (pan[v]); at.slider (pan[v], vid (v, "pan"));
        }
    }
    float lights[obm::kVoices] {};
    void layoutPage() override
    {
        const int x0 = box.getX() + 16, w = box.getWidth() - 32;
        Rectangle<int> zr (x0, box.getY() + 52, w, 222); heads.push_back ({ "ZONES  -  MIDI CHANNEL, KEYS, VOICE ASSIGNMENT, TRANSPOSE", zr });
        const int zw = (w - 16) / obm::kZones;
        for (int z = 0; z < obm::kZones; ++z) {
            const int zx = zr.getX() + 8 + z * zw, y = zr.getY() + 28, cw = zw - 16;
            labels.push_back ({ "ZONE " + String (z + 1), { zx, y, zw, 16 } });
            on[z].setBounds (zx + zw / 2 - 24, y + 18, 48, 24);
            ch[z].setBounds (zx + 8, y + 46, cw, 26);
            lo[z].setBounds (zx + 8, y + 76, (cw - 6) / 2, 26); hi[z].setBounds (zx + 14 + (cw - 6) / 2, y + 76, (cw - 6) / 2, 26);
            as[z].setBounds (zx + 8, y + 106, cw, 26);
            labels.push_back ({ "TRANSPOSE", { zx, y + 134, zw, 16 } });
            tr[z].setBounds (zx + 8, y + 150, cw, 26);
            countArea[z] = { zx, y + 178, zw, 16 };
        }
        // the 32 voices in two rows of 16
        Rectangle<int> vr (x0, zr.getBottom() + 10, w, 2 * 186 + 30); heads.push_back ({ "VOICES  -  ZONE, TRANSPOSE, DETUNE, PAN", vr });
        const int perRow = obm::kVoices / 2, vw = (w - 8) / perRow;
        for (int v = 0; v < obm::kVoices; ++v) {
            const int vx = vr.getX() + 4 + (v % perRow) * vw, vy = vr.getY() + 28 + (v / perRow) * 186;
            vz[v].setBounds (vx + 3, vy, vw - 6, 24);
            vt[v].setBounds (vx + 3, vy + 27, vw - 6, 24);
            vd[v].setBounds (vx + 3, vy + 54, vw - 6, 24);
            pan[v].setBounds (vx, vy + 80, vw, 102);
            pan[v].led = &lights[v];
        }
        std::vector<Knob*> ks; for (auto& k : pan) ks.push_back (&k); equalise (ks);
        helpArea = { x0, vr.getBottom() + 6, w, 34 };
    }
    void paintExtra (Graphics& g) override
    {
        const auto& L = Look::get();
        g.setFont (uiFont (10.5f, 1));
        for (int z = 0; z < obm::kZones; ++z) {
            const int c = proc.voiceCount (z);
            g.setColour (c == 0 ? L.lit.withAlpha (0.8f) : L.dim);
            g.drawText (c == 0 ? String ("NO VOICES - SET BELOW") : String (c) + (c == 1 ? " VOICE" : " VOICES"), countArea[z], Justification::centred, false);
        }
        g.setColour (L.dim); g.setFont (uiFont (11.0f, 1));
        g.drawFittedText ("Zones only route MIDI to the voices; all voices play the same sound. For a chord from one key, let several zones cover the same keys "
                          "and channel, each with its own transpose and voices: in ROTATE every new note moves on to the next voices.", helpArea, Justification::centred, 2);
    }
private:
    OBProcessor& proc; Attach at;
    Word on[obm::kZones]; Box ch[obm::kZones], as[obm::kZones], vz[obm::kVoices];
    DragBox lo[obm::kZones], hi[obm::kZones], tr[obm::kZones], vt[obm::kVoices], vd[obm::kVoices];
    Knob pan[obm::kVoices];
    Rectangle<int> countArea[obm::kZones], helpArea;
};

//==============================================================================
// MATRIX: 16 slots, source x via x amount -> destination; LFO 2 and the two free CCs
class MatrixPage : public Page
{
public:
    explicit MatrixPage (OBProcessor& p) : Page ("MODULATION MATRIX", 1370, 600), at (p.apvts)
    {
        for (int s = 0; s < obm::kSlots; ++s) {
            for (auto* b : { &src[s], &via[s], &dst[s] }) addAndMakeVisible (*b);
            at.box (src[s], mid (s, "src")); at.box (via[s], mid (s, "via")); at.box (dst[s], mid (s, "dst"));
            via[s].setTooltip ("Scales the amount: NONE = full amount");
            addAndMakeVisible (amt[s]); at.slider (amt[s], mid (s, "amt"));
        }
        addAndMakeVisible (lfoWave); at.box (lfoWave, "lfo2wave");
        speed.name = "LFO 2 SPEED"; speed.marks = { { 0.0f, ".05" }, { 0.25f, "" }, { 0.5f, "4" }, { 0.75f, "" }, { 1.0f, "40" } };
        addAndMakeVisible (speed); at.slider (speed, "lfo2speed");
        for (auto* d : { &ccA, &ccB }) { d->fmt = [] (int v) { return "CC " + String (v); }; addAndMakeVisible (*d); }
        at.slider (ccA, "cca"); at.slider (ccB, "ccb");
    }
    void layoutPage() override
    {
        const int x0 = box.getX() + 16, w = box.getWidth() - 32;
        Rectangle<int> top (x0, box.getY() + 52, w, 146); heads.push_back ({ "LFO 2  -  FREE CONTROLLERS", top });
        labels.push_back ({ "LFO 2 WAVE", { top.getX() + 20, top.getY() + 38, 150, 16 } });
        lfoWave.setBounds (top.getX() + 20, top.getY() + 58, 150, 28);
        speed.setBounds (top.getX() + 186, top.getY() + 22, 130, 122);
        labels.push_back ({ "CC A", { top.getX() + 340, top.getY() + 38, 100, 16 } }); ccA.setBounds (top.getX() + 340, top.getY() + 58, 100, 28);
        labels.push_back ({ "CC B", { top.getX() + 460, top.getY() + 38, 100, 16 } }); ccB.setBounds (top.getX() + 460, top.getY() + 58, 100, 28);
        helpArea = { top.getX() + 590, top.getY() + 26, top.getWidth() - 610, 110 };
        Rectangle<int> mr (x0, top.getBottom() + 10, w, box.getBottom() - top.getBottom() - 26); heads.push_back ({ "SLOTS", mr });
        const int colW = (w - 24) / 2;
        for (int c = 0; c < 2; ++c) {
            const int cx = mr.getX() + 12 + c * colW, y = mr.getY() + 28;
            const int ws[4] = { 160, 136, 124, 168 };
            int x = cx + 26; const char* hd[4] = { "SOURCE", "VIA", "AMOUNT", "DESTINATION" };
            for (int i = 0; i < 4; ++i) { labels.push_back ({ hd[i], { x, y, ws[i], 16 } }); x += ws[i] + 8; }
            for (int r = 0; r < 8; ++r) {
                const int s = c * 8 + r, ry = y + 22 + r * 38;
                labels.push_back ({ String (s + 1), { cx, ry + 4, 22, 18 } });
                x = cx + 26;
                src[s].setBounds (x, ry, ws[0], 28); x += ws[0] + 8;
                via[s].setBounds (x, ry, ws[1], 28); x += ws[1] + 8;
                amt[s].setBounds (x, ry, ws[2], 28); x += ws[2] + 8;
                dst[s].setBounds (x, ry, ws[3], 28);
            }
        }
        equalise ({ &speed });
    }
    void paintExtra (Graphics& g) override
    {
        g.setColour (Look::get().dim); g.setFont (uiFont (11.0f, 1));
        g.drawFittedText ("Every slot adds SOURCE x VIA x AMOUNT to its destination, in the destination knob's own travel: AMOUNT 100 turns it through its whole range "
                          "(cutoff at 0 + breath x 100 = cutoff at 10), AMOUNT 70 as far as 7 on the knob. LFO 1 is the MOD MIX wave and SPEED on the panel. "
                          "Breath is CC2, foot CC4, expression CC11; CC A and CC B are any two controllers you choose. "
                          "Chorus, delay and reverb mix follow only the controllers and LFOs.", helpArea, Justification::centredLeft, 6);
    }
private:
    Attach at;
    Box src[obm::kSlots], via[obm::kSlots], dst[obm::kSlots], lfoWave;
    AmtBar amt[obm::kSlots]; Knob speed; DragBox ccA, ccB;
    Rectangle<int> helpArea;
};

//==============================================================================
class ArpPage : public Page
{
public:
    explicit ArpPage (OBProcessor& p) : Page ("ARPEGGIATOR", 760, 230), at (p.apvts)
    {
        on.setButtonText ("ON"); hold.setButtonText ("HOLD");
        for (auto* b : { &on, &hold }) addAndMakeVisible (*b);
        at.toggle (on, "arpon"); at.toggle (hold, "arphold");
        for (auto* b : { &mode, &oct, &rate }) addAndMakeVisible (*b);
        at.box (mode, "arpmode"); at.box (oct, "arpoct"); at.box (rate, "arprate");
        gate.name = "GATE"; gate.marks = { { 0.0f, "5" }, { 0.25f, "" }, { 0.5f, "50" }, { 0.75f, "" }, { 1.0f, "100" } };
        swing.name = "SWING"; swing.marks = { { 0.0f, "0" }, { 1.0f / 3, "25" }, { 2.0f / 3, "50" }, { 1.0f, "75" } };
        for (auto* k : { &gate, &swing }) addAndMakeVisible (*k);
        at.slider (gate, "arpgate"); at.slider (swing, "arpswing");
    }
    void layoutPage() override
    {
        Rectangle<int> r (box.getX() + 16, box.getY() + 52, box.getWidth() - 32, box.getHeight() - 68); heads.push_back ({ "PATTERN  -  FOLLOWS THE HOST TEMPO", r });
        const int y = r.getY() + 50;
        on.setBounds (r.getX() + 20, y + 18, 44, 22); hold.setBounds (r.getX() + 70, y + 18, 60, 22);
        const char* hd[3] = { "MODE", "OCTAVES", "RATE" }; Box* bx[3] = { &mode, &oct, &rate };
        for (int i = 0; i < 3; ++i) { labels.push_back ({ hd[i], { r.getX() + 150 + i * 118, y, 110, 14 } }); bx[i]->setBounds (r.getX() + 150 + i * 118, y + 18, 110, 24); }
        gate.setBounds (r.getX() + 510, r.getY() + 22, 110, r.getHeight() - 24);
        swing.setBounds (r.getX() + 615, r.getY() + 22, 110, r.getHeight() - 24);
        equalise ({ &gate, &swing });
    }
private:
    Attach at; Word on, hold; Box mode, oct, rate; Knob gate, swing;
};

//==============================================================================
// more 3D parts: the program screen and the keys
namespace draw3d
{
inline void screen (Graphics& g, Rectangle<float> r, const String& txt, float fontH = 15.0f)
{
    const auto& L = Look::get();
    g.setColour (Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (r.expanded (2.0f).translated (0, 1.0f), 5);
    g.setColour (Colours::black.withAlpha (0.8f)); g.fillRoundedRectangle (r.expanded (1.0f), 5);
    tex::paint (g, SScreen, r, 4);
    ColourGradient gl (Colours::white.withAlpha (0.10f), r.getX(), r.getY(), Colours::white.withAlpha (0.0f), r.getX(), r.getCentreY(), false);
    g.setGradientFill (gl); g.fillRoundedRectangle (r, 4);
    g.setColour (L.screenText.withAlpha (0.05f));
    for (float y = r.getY() + 2; y < r.getBottom() - 1; y += 2.0f) g.drawHorizontalLine ((int) y, r.getX() + 2, r.getRight() - 2);
    g.setFont (uiFont (fontH, 2));
    g.setColour (L.screenText.withAlpha (0.22f));
    for (auto d : { Point<float> (-1, 0), Point<float> (1, 0), Point<float> (0, -1), Point<float> (0, 1) }) g.drawText (txt, r.translated (d.x, d.y).reduced (8, 0), Justification::centred, true);
    g.setColour (L.screenText); g.drawText (txt, r.reduced (8, 0), Justification::centred, true);
}
inline void whiteKey (Graphics& g, Rectangle<float> r, bool down, bool over)
{
    const auto& L = Look::get();
    auto k = r.reduced (0.6f, 0).withTrimmedBottom (down ? 0.0f : 2.0f);
    L.surf[SKeys].setFill (g, k); g.fillRoundedRectangle (k.withTrimmedTop (-4), 3);
    if (down) { g.setColour (Colours::black.withAlpha (0.16f)); g.fillRoundedRectangle (k, 3); g.setColour (L.lit.withAlpha (0.18f)); g.fillRoundedRectangle (k.withTrimmedTop (k.getHeight() * 0.6f), 3); }
    else if (over) { g.setColour (Colours::white.withAlpha (0.12f)); g.fillRoundedRectangle (k, 3); }
    g.setColour (Colours::black.withAlpha (0.35f)); g.drawRoundedRectangle (k.withTrimmedTop (-4), 3, 0.8f);
    if (! down) { g.setColour (Colours::black.withAlpha (0.28f)); g.fillRect (k.withTop (k.getBottom()).withHeight (2.0f)); }
}
inline void blackKey (Graphics& g, Rectangle<float> r, bool down, bool over)
{
    const auto& L = Look::get();
    g.setColour (Colours::black.withAlpha (0.4f)); g.fillRoundedRectangle (r.translated (1.2f, 1.5f), 2.5f);
    L.surf[SBlackKeys].setFill (g, r); g.fillRoundedRectangle (r.withTrimmedTop (-4), 2.5f);
    auto top = r.reduced (r.getWidth() * 0.14f, 0).withTrimmedBottom (r.getHeight() * (down ? 0.05f : 0.12f));
    ColourGradient tg (Colours::white.withAlpha (0.16f), top.getX(), top.getY(), Colours::white.withAlpha (0.02f), top.getX(), top.getBottom(), false);
    g.setGradientFill (tg); g.fillRoundedRectangle (top, 2);
    if (down) { g.setColour (L.lit.withAlpha (0.25f)); g.fillRoundedRectangle (r, 2.5f); }
    else if (over) { g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (r, 2.5f); }
}
}

//==============================================================================
// a colour you can click (colour picker) or drag onto a gradient
struct LivePicker : public ColourSelector, private ChangeListener
{
    LivePicker (Colour c, std::function<void (Colour)> cb) : ColourSelector (showColourAtTop | showSliders | showColourspace), done (std::move (cb))
    { setCurrentColour (c); addChangeListener (this); setSize (300, 300); }
    ~LivePicker() override { removeChangeListener (this); }
    void changeListenerCallback (ChangeBroadcaster*) override { if (done) done (getCurrentColour()); }
    std::function<void (Colour)> done;
};
static void pickColour (Component* near, Colour c, std::function<void (Colour)> cb)
{
    CallOutBox::launchAsynchronously (std::make_unique<LivePicker> (c, std::move (cb)), near->getScreenBounds(), nullptr);
}
class ColourChip : public Component
{
public:
    Colour colour { Colours::grey }; std::function<void (Colour)> onClick;
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.5f);
        g.setColour (Colours::black.withAlpha (0.45f)); g.fillRoundedRectangle (r.translated (0, 1.2f), 3.5f);
        g.setColour (colour); g.fillRoundedRectangle (r, 3.5f);
        g.setColour (Colours::white.withAlpha (isMouseOver() ? 0.7f : 0.3f)); g.drawRoundedRectangle (r, 3.5f, 1.0f);
    }
    void mouseEnter (const MouseEvent&) override { repaint(); }
    void mouseExit (const MouseEvent&) override { repaint(); }
    void mouseDrag (const MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 4) return;
        if (auto* dc = DragAndDropContainer::findParentDragContainerFor (this)) {
            dragging = true;
            Image im (Image::ARGB, 24, 24, true);
            { Graphics g (im); g.setColour (colour); g.fillRoundedRectangle (1, 1, 22, 22, 4); g.setColour (Colours::white); g.drawRoundedRectangle (1, 1, 22, 22, 4, 1.2f); }
            dc->startDragging ("colour:" + colour.toString(), this, ScaledImage (im));
        }
    }
    void mouseUp (const MouseEvent& e) override { if (! dragging && e.mouseWasClicked() && onClick) onClick (colour); dragging = false; }
private:
    bool dragging = false;
};

//==============================================================================
// the gradient of one surface, edited as in Photoshop: click the bar to add a stop, drag a stop to move it,
// drag it away to remove it, double-click it for its colour; drop a colour from the swatches onto the bar to add
// a stop there, or onto a stop to recolour it
class GradientBar : public Component, public DragAndDropTarget
{
public:
    std::function<void (bool final)> onChange; std::function<void()> onSelect;
    int surf = SPanel, sel = 0;
    Surface& S() { return Look::get().surf[surf]; }
    Rectangle<float> bar() const { return getLocalBounds().toFloat().withTrimmedBottom (24).reduced (9, 2); }
    float xOf (float pos) const { const auto b = bar(); return b.getX() + pos * b.getWidth(); }
    float posOf (float x) const { const auto b = bar(); return jlimit (0.0f, 1.0f, (x - b.getX()) / b.getWidth()); }
    Rectangle<float> handle (int i) { return { xOf (S().stops[(size_t) i].pos) - 7.0f, bar().getBottom() + 3.0f, 14.0f, 19.0f }; }
    void setSurface (int s) { surf = s; sel = jlimit (0, (int) S().stops.size() - 1, sel); repaint(); }
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        auto b = bar();
        { Graphics::ScopedSaveState ss (g); g.reduceClipRegion (b.toNearestInt());
          for (int i = 0; i < (int) b.getWidth(); i += 8) for (int j = 0; j < (int) b.getHeight(); j += 8)
            { g.setColour (((i + j) / 8) % 2 ? Colours::white : Colours::lightgrey); g.fillRect (b.getX() + i, b.getY() + j, 8.0f, 8.0f); } }
        g.setGradientFill (S().gradient (b, 0.0f)); g.fillRoundedRectangle (b, 3);
        g.setColour (Colours::black.withAlpha (0.6f)); g.drawRoundedRectangle (b, 3, 1);
        for (int i = 0; i < (int) S().stops.size(); ++i) {
            if (i == dragging && removing) continue;
            auto h = handle (i); const bool on = i == sel;
            Path tri; tri.addTriangle (h.getCentreX(), h.getY() - 1, h.getX() + 2, h.getY() + 6, h.getRight() - 2, h.getY() + 6);
            g.setColour (on ? L.lit : L.text.withAlpha (0.85f)); g.fillPath (tri);
            auto sq = h.withTrimmedTop (6).reduced (0.5f);
            g.setColour (Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (sq.translated (0, 1), 2);
            g.setColour (S().stops[(size_t) i].c); g.fillRoundedRectangle (sq, 2);
            g.setColour (on ? L.lit : Colours::white.withAlpha (0.6f)); g.drawRoundedRectangle (sq, 2, on ? 1.8f : 1.0f);
        }
        if (dropX >= 0) { g.setColour (L.lit); g.drawLine (dropX, b.getY() - 2, dropX, b.getBottom() + 22, 2.0f); }
    }
    void mouseDown (const MouseEvent& e) override
    {
        for (int i = (int) S().stops.size() - 1; i >= 0; --i)
            if (handle (i).expanded (2).contains (e.position)) { sel = dragging = i; if (onSelect) onSelect(); repaint(); return; }
        if (bar().expanded (0, 4).contains (e.position)) {
            const float p = posOf (e.position.x);
            S().stops.push_back ({ p, S().at (p) });
            sel = dragging = (int) S().stops.size() - 1; if (onSelect) onSelect(); changed (false);
        }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (dragging < 0) return;
        removing = S().stops.size() > 2 && std::abs (e.position.y - (bar().getBottom() + 12.0f)) > 42.0f;
        if (! removing) S().stops[(size_t) dragging].pos = posOf (e.position.x);
        changed (false);
    }
    void mouseUp (const MouseEvent&) override
    {
        if (dragging < 0) return;
        if (removing) { S().stops.erase (S().stops.begin() + dragging); sel = jlimit (0, (int) S().stops.size() - 1, sel > dragging ? sel - 1 : sel); }
        else sortKeeping();
        dragging = -1; removing = false;
        if (onSelect) onSelect();
        changed (true);
    }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        for (int i = 0; i < (int) S().stops.size(); ++i) if (handle (i).expanded (2).contains (e.position)) { sel = i; openPicker(); return; }
    }
    void openPicker()
    {
        const int i = sel; if (i < 0 || i >= (int) S().stops.size()) return;
        auto* tgt = this;
        CallOutBox::launchAsynchronously (std::make_unique<LivePicker> (S().stops[(size_t) i].c, [tgt, i] (Colour c) {
            if (i < (int) tgt->S().stops.size()) { tgt->S().stops[(size_t) i].c = c; tgt->changed (true); } }),
            localAreaToGlobal (handle (i).toNearestInt()), nullptr);
    }
    void setSelectedColour (Colour c) { if (sel >= 0 && sel < (int) S().stops.size()) { S().stops[(size_t) sel].c = c; changed (true); } }
    // drag and drop of colours
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("colour:"); }
    void itemDragMove (const SourceDetails& d) override { dropX = jlimit (bar().getX(), bar().getRight(), (float) d.localPosition.x); repaint(); }
    void itemDragExit (const SourceDetails&) override { dropX = -1; repaint(); }
    void itemDropped (const SourceDetails& d) override
    {
        const Colour c = Colour::fromString (d.description.toString().fromFirstOccurrenceOf ("colour:", false, false));
        dropX = -1;
        for (int i = 0; i < (int) S().stops.size(); ++i) if (handle (i).expanded (3).contains (d.localPosition.toFloat())) { S().stops[(size_t) i].c = c; sel = i; if (onSelect) onSelect(); changed (true); return; }
        const float p = posOf ((float) d.localPosition.x);
        S().stops.push_back ({ p, c }); sel = (int) S().stops.size() - 1; sortKeeping();
        if (onSelect) onSelect(); changed (true);
    }
    void changed (bool final) { tex::draft() = ! final; Look::get().edited = true; Look::get().touch (surf); repaint(); if (onChange) onChange (final); }
private:
    int dragging = -1; bool removing = false; float dropX = -1;
    void sortKeeping()
    {
        auto& st = S().stops; if (sel < 0 || sel >= (int) st.size()) { std::stable_sort (st.begin(), st.end(), [] (const Stop& a, const Stop& b) { return a.pos < b.pos; }); return; }
        const Stop keep = st[(size_t) sel];
        std::stable_sort (st.begin(), st.end(), [] (const Stop& a, const Stop& b) { return a.pos < b.pos; });
        for (int i = 0; i < (int) st.size(); ++i) if (st[(size_t) i].pos == keep.pos && st[(size_t) i].c == keep.c) { sel = i; break; }
    }
};

//==============================================================================
// EYEDROPPER: the whole window as it looks, click anywhere for that colour (right click or Esc cancels)
class EyeDropper : public Component
{
public:
    Image snap; std::function<void (Colour)> onPick; std::function<void()> onCancel;
    EyeDropper() { setMouseCursor (MouseCursor::CrosshairCursor); setWantsKeyboardFocus (true); }
    Colour colourAt (Point<int> p) const
    {
        if (! snap.isValid() || getWidth() <= 0 || getHeight() <= 0) return Colours::black;
        const int x = jlimit (0, snap.getWidth() - 1, p.x * snap.getWidth() / getWidth()), y = jlimit (0, snap.getHeight() - 1, p.y * snap.getHeight() / getHeight());
        return snap.getPixelAt (x, y).withAlpha (1.0f);
    }
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        auto hint = Rectangle<float> (520, 30).withCentre ({ getWidth() * 0.5f, 28.0f });
        g.setColour (Colours::black.withAlpha (0.75f)); g.fillRoundedRectangle (hint, 15);
        g.setColour (Colours::white); g.setFont (uiFont (12.5f, 2));
        g.drawText ("EYEDROPPER  -  CLICK A COLOUR ANYWHERE  -  RIGHT CLICK OR ESC CANCELS", hint, Justification::centred, false);
        if (pos.x < 0) return;
        const Colour c = colourAt (pos);
        auto e = Rectangle<float> (46, 46).withCentre (pos.toFloat().translated (34, -34));
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillEllipse (e.expanded (3).translated (0, 2));
        g.setColour (c); g.fillEllipse (e);
        g.setColour (Colours::white); g.drawEllipse (e, 2.0f); g.setColour (Colours::black); g.drawEllipse (e.expanded (1.5f), 1.0f);
        auto t = Rectangle<float> (74, 18).withCentre ({ e.getCentreX(), e.getBottom() + 14 });
        g.setColour (Colours::black.withAlpha (0.75f)); g.fillRoundedRectangle (t, 9);
        g.setColour (Colours::white); g.setFont (uiFont (11.0f, 1)); g.drawText ("#" + c.toDisplayString (false), t, Justification::centred, false);
        g.setColour (L.lit); g.drawLine ((float) pos.x - 6, (float) pos.y, (float) pos.x + 6, (float) pos.y, 1.0f); g.drawLine ((float) pos.x, (float) pos.y - 6, (float) pos.x, (float) pos.y + 6, 1.0f);
    }
    void mouseMove (const MouseEvent& e) override { pos = e.getPosition(); repaint(); }
    void mouseDrag (const MouseEvent& e) override { pos = e.getPosition(); repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (onCancel) onCancel(); return; }
        if (onPick) onPick (colourAt (e.getPosition()));
    }
    bool keyPressed (const KeyPress& k) override { if (k == KeyPress::escapeKey) { if (onCancel) onCancel(); return true; } return false; }
private:
    Point<int> pos { -1, -1 };
};

//==============================================================================
// the list of themes: built in, then your own
class ThemeList : public Component
{
public:
    std::function<void (int builtin, const String& user)> onPick;
    void refresh() { builtin = Look::builtinNames(); user = Look::userThemes(); repaint(); }
    int rowH() const { return 22; }
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        g.setColour (Colours::black.withAlpha (L.surf[SSection].light() ? 0.07f : 0.18f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6);
        int y = 4;
        auto row = [&] (const String& n, bool current) {
            const auto r = Rectangle<int> (4, y, getWidth() - 8, rowH());
            const bool lightPlate = L.surf[SSection].light();
            if (current) { g.setColour (L.lit.withAlpha (lightPlate ? 0.55f : 0.16f)); g.fillRoundedRectangle (r.toFloat(), 4); }
            else if (r.contains (hover)) { g.setColour (L.text.withAlpha (0.07f)); g.fillRoundedRectangle (r.toFloat(), 4); }
            g.setColour (current && ! lightPlate ? L.lit : L.text); g.setFont (uiFont (12.0f, current ? 2 : 1));
            g.drawText (n + (current && L.edited ? "  *" : ""), r.reduced (8, 0), Justification::centredLeft, true);
            y += rowH();
        };
        for (auto& n : builtin) row (n, n == L.theme);
        y += 8; g.setColour (L.dim); g.setFont (uiFont (10.5f, 2)); g.drawText ("YOUR THEMES", 12, y, getWidth() - 20, 14, Justification::left); y += 18;
        if (user.isEmpty()) { g.setColour (L.dim.withAlpha (0.8f)); g.setFont (uiFont (11.0f, 1)); g.drawFittedText ("Change a theme, then SAVE THEME", 12, y, getWidth() - 20, 32, Justification::topLeft, 2); }
        for (auto& n : user) row (n, n == L.theme);
    }
    int indexAt (Point<int> p, bool& isUser) const
    {
        int y = 4;
        for (int i = 0; i < builtin.size(); ++i, y += rowH()) if (p.y >= y && p.y < y + rowH()) { isUser = false; return i; }
        y += 26;
        for (int i = 0; i < user.size(); ++i, y += rowH()) if (p.y >= y && p.y < y + rowH()) { isUser = true; return i; }
        return -1;
    }
    void mouseMove (const MouseEvent& e) override { hover = e.getPosition(); repaint(); }
    void mouseExit (const MouseEvent&) override { hover = { -1, -1 }; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        bool u = false; const int i = indexAt (e.getPosition(), u);
        if (i >= 0 && onPick) onPick (u ? -1 : i, u ? user[i] : String());
    }
    StringArray builtin, user;
private:
    Point<int> hover { -1, -1 };
};

// how the chosen surface looks on the synth
class SurfacePreview : public Component
{
public:
    int surf = SPanel;
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (3);
        switch (surf) {
            case SKnob: case SCap: {
                draw3d::plate (g, SSection, r, 6, false);
                const float d = jmin (r.getWidth(), r.getHeight()) * 0.58f;
                draw3d::knob (g, r.getCentre().translated (-d * 0.7f, 0), d, -0.9f);
                draw3d::knob (g, r.getCentre().translated (d * 0.75f, 0), d * 0.72f, 1.2f);
            } break;
            case SButton: {
                draw3d::plate (g, SSection, r, 6, false);
                draw3d::button (g, r.withSizeKeepingCentre (60, 24).translated (-70, 0), "ON", true, false);
                draw3d::button (g, r.withSizeKeepingCentre (60, 24), "SAW", false, false);
                draw3d::button (g, r.withSizeKeepingCentre (70, 24).translated (75, 0), "PULSE", false, true);
            } break;
            case SMenu: {
                draw3d::plate (g, SSection, r, 6, false);
                auto w = r.withSizeKeepingCentre (130, 24); draw3d::well (g, w);
                g.setColour (Look::get().menuText); g.setFont (uiFont (12.0f, 1)); g.drawText ("HP2 + LP1", w, Justification::centred, false);
            } break;
            case SScreen: draw3d::plate (g, SSection, r, 6, false); draw3d::screen (g, r.withSizeKeepingCentre (jmin (220.0f, r.getWidth() - 30), 30), "WARM PAD"); break;
            case SKeys: case SBlackKeys: {
                g.setColour (Colours::black.withAlpha (0.8f)); g.fillRoundedRectangle (r, 6);
                auto k = r.reduced (8); const float w = k.getWidth() / 10.0f;
                for (int i = 0; i < 10; ++i) draw3d::whiteKey (g, { k.getX() + i * w, k.getY(), w, k.getHeight() }, i == 2, false);
                for (int i : { 0, 1, 3, 4, 5, 7, 8 }) draw3d::blackKey (g, { k.getX() + (i + 1) * w - w * 0.3f, k.getY(), w * 0.6f, k.getHeight() * 0.6f }, i == 4, false);
            } break;
            case SSection: draw3d::plate (g, SSection, r, 6); break;
            default: tex::paint (g, surf, r, 6); g.setColour (Colours::black.withAlpha (0.5f)); g.drawRoundedRectangle (r, 6, 1); break;
        }
    }
};

//==============================================================================
// the reverb EQ's curve: the analog response of the four bands; drag a point (frequency and gain), the wheel
// over a point sets its Q, a double click sets its gain back to 0
class EqCurve : public Component, private Timer
{
public:
    explicit EqCurve (AudioProcessorValueTreeState& s) : st (s) { startTimerHz (25); }
    std::function<obm::EqSettings()> get;
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        auto r = getLocalBounds().toFloat();
        draw3d::well (g, r, 6.0f);
        const auto a = area();
        g.setFont (uiFont (9.5f, 1));
        for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 }) {
            const float x = xOf (f); g.setColour (L.menuText.withAlpha (0.13f)); g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
            g.setColour (L.menuText.withAlpha (0.5f));
            g.drawText (f >= 1000 ? String ((int) (f / 1000)) + "k" : String ((int) f), Rectangle<float> (34, 12).withCentre ({ x, a.getBottom() + 8 }), Justification::centred, false);
        }
        for (int d : { -18, -12, -6, 0, 6, 12, 18 }) {
            const float y = yOf (d); g.setColour (L.menuText.withAlpha (d == 0 ? 0.3f : 0.12f)); g.drawHorizontalLine ((int) y, a.getX(), a.getRight());
            g.setColour (L.menuText.withAlpha (0.5f)); g.drawText ((d > 0 ? "+" : "") + String (d), Rectangle<float> (26, 12).withCentre ({ a.getX() - 14, y }), Justification::centred, false);
        }
        const auto e = get ? get() : obm::EqSettings();
        const float alpha = e.on ? 1.0f : 0.35f;
        Path p; bool first = true;
        for (float x = a.getX(); x <= a.getRight(); x += 1.5f) {
            const double f = fOf (x); double m2 = 1.0;
            for (int b = 0; b < 4; ++b) m2 *= obm::eqMag2 (obm::eqKind (e, b), f, e.f[b], e.g[b], e.q[b]);
            const float y = yOf (jlimit (-24.0, 24.0, 10.0 * std::log10 (m2)));
            if (first) { p.startNewSubPath (x, y); first = false; } else p.lineTo (x, y);
        }
        Path fill (p); fill.lineTo (a.getRight(), yOf (0)); fill.lineTo (a.getX(), yOf (0)); fill.closeSubPath();
        g.setColour (L.accent.withAlpha (0.12f * alpha)); g.fillPath (fill);
        g.setColour (L.accent.withAlpha (alpha)); g.strokePath (p, PathStrokeType (2.0f));
        static const char* nm[4] = { "1", "2", "3", "4" };
        for (int b = 0; b < 4; ++b) {
            const Point<float> c (xOf (e.f[b]), yOf (e.g[b]));
            g.setColour (Colours::black.withAlpha (0.5f)); g.fillEllipse (Rectangle<float> (18, 18).withCentre (c.translated (0, 1)));
            g.setColour (b == drag || b == hover ? L.accent : L.menuText.withAlpha (0.85f * alpha + 0.1f)); g.fillEllipse (Rectangle<float> (16, 16).withCentre (c));
            g.setColour (Colours::black.withAlpha (0.85f)); g.setFont (uiFont (10.0f, 2)); g.drawText (nm[b], Rectangle<float> (16, 16).withCentre (c), Justification::centred, false);
        }
    }
    void mouseMove (const MouseEvent& e) override { const int h = nodeAt (e.position); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        drag = nodeAt (e.position);
        if (drag >= 0) for (auto* id : { "f", "g" }) if (auto* q = par (drag, id)) q->beginChangeGesture();
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (drag < 0) return;
        const auto a = area();
        set (drag, "f", (float) fOf (jlimit (a.getX(), a.getRight(), e.position.x)));
        set (drag, "g", (float) jlimit (-18.0, 18.0, gOf (e.position.y)));
        repaint();
    }
    void mouseUp (const MouseEvent&) override
    {
        if (drag >= 0) for (auto* id : { "f", "g" }) if (auto* q = par (drag, id)) q->endChangeGesture();
        drag = -1; repaint();
    }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        const int b = nodeAt (e.position); if (b < 0) return;
        if (auto* q = par (b, "g")) { q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (0.0f)); q->endChangeGesture(); }
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        const int b = nodeAt (e.position); if (b < 0) return;
        if (auto* q = par (b, "q")) {
            const float v = q->convertFrom0to1 (q->getValue()) * std::pow (2.0f, w.deltaY * 1.5f);
            q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (jlimit (0.3f, 8.0f, v))); q->endChangeGesture();
        }
    }
private:
    AudioProcessorValueTreeState& st; int drag = -1, hover = -1; uint64 lastHash = 0;
    Rectangle<float> area() const { return getLocalBounds().toFloat().withTrimmedLeft (34).withTrimmedRight (14).withTrimmedTop (12).withTrimmedBottom (22); }
    float xOf (double f) const { const auto a = area(); return a.getX() + a.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); }
    double fOf (float x) const { const auto a = area(); return 20.0 * std::pow (1000.0, (double) jlimit (0.0f, 1.0f, (x - a.getX()) / a.getWidth())); }
    float yOf (double d) const { const auto a = area(); return a.getCentreY() - (float) (d / 20.0) * a.getHeight() * 0.5f; }
    double gOf (float y) const { const auto a = area(); return (a.getCentreY() - y) / (a.getHeight() * 0.5) * 20.0; }
    RangedAudioParameter* par (int b, const char* k) const { return st.getParameter ("rveq" + String (b + 1) + k); }
    void set (int b, const char* k, float v) { if (auto* q = par (b, k)) q->setValueNotifyingHost (q->convertTo0to1 (v)); }
    int nodeAt (Point<float> p) const
    {
        if (! get) return -1;
        const auto e = get(); int best = -1; float bd = 15.0f;
        for (int b = 0; b < 4; ++b) { const float d = p.getDistanceFrom ({ xOf (e.f[b]), yOf (e.g[b]) }); if (d < bd) { bd = d; best = b; } }
        return best;
    }
    void timerCallback() override
    {
        if (! isShowing() || ! get) return;
        const auto e = get(); uint64 h = (uint64) e.on * 7 + (uint64) e.t1 * 13 + (uint64) e.t4 * 17;
        for (int b = 0; b < 4; ++b) h = h * 1000003ull + (uint64) (e.f[b] * 10) * 31 + (uint64) ((e.g[b] + 40) * 100) * 37 + (uint64) (e.q[b] * 1000) * 41;
        if (h != lastHash) { lastHash = h; repaint(); }
    }
};

// the panel's IR box: the file in use; a click opens the menu (load, built-in, the EQ page)
class IrBox : public Component, public SettableTooltipClient
{
public:
    String text { "BUILT-IN ROOM" }; std::function<void()> onClick;
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        draw3d::well (g, r);
        Path p; const float ax = r.getRight() - 10, ay = r.getCentreY();
        p.startNewSubPath (ax - 3.5f, ay - 2); p.lineTo (ax, ay + 2); p.lineTo (ax + 3.5f, ay - 2);
        g.setColour (L.menuText.withAlpha (isMouseOver (true) ? 1.0f : 0.7f)); g.strokePath (p, PathStrokeType (1.5f));
        g.setFont (uiFont (12.0f, 1)); g.setColour (L.menuText.withAlpha (isMouseOver (true) ? 1.0f : 0.85f));
        g.drawFittedText (text, getLocalBounds().withTrimmedLeft (6).withTrimmedRight (18), Justification::centred, 1, 0.75f);
    }
    void mouseEnter (const MouseEvent&) override { repaint(); }
    void mouseExit (const MouseEvent&) override { repaint(); }
    void mouseDown (const MouseEvent&) override { if (onClick) onClick(); }
};

// SETTINGS: THEMES (gradients and materials of every surface), LOOK (text colours and size),
// HARDWARE (the circuits, components, stages and oversampling), EFFECTS (BBD), REVERB (the IR files and the EQ)
class SettingsPage : public Page
{
public:
    std::function<void()> onLook;                                   // the look changed: repaint everything
    std::function<void (std::function<void (Colour)>)> onEyedropper;
    explicit SettingsPage (OBProcessor& p) : Page ("SETTINGS", 1340, 626), proc (p), at (p.apvts)
    {
        const char* tn[5] = { "THEMES", "LOOK", "HARDWARE", "EFFECTS", "REVERB" };
        for (int i = 0; i < 5; ++i) { tabKey[i].setButtonText (tn[i]); addAndMakeVisible (tabKey[i]); tabKey[i].onClick = [this, i] { showTab (i); }; }
        // THEMES
        addChildComponent (themes); themes.refresh();
        themes.onPick = [this] (int b, const String& u) { if (b >= 0) Look::get().applyBuiltin (b); else Look::get().loadUserTheme (u); Look::get().save(); lookChanged (true); };
        saveTheme.setButtonText ("SAVE THEME"); delTheme.setButtonText ("DELETE"); eyeKey.setButtonText ("EYEDROPPER");
        for (auto* w : { &saveTheme, &delTheme, &eyeKey }) addChildComponent (w);
        saveTheme.onClick = [this] { askSaveTheme(); };
        delTheme.onClick = [this] { if (Look::userThemes().contains (Look::get().theme)) { Look::themeDir().getChildFile (Look::get().theme + ".xml").deleteFile(); themes.refresh(); updateKeys(); } };
        eyeKey.onClick = [this] { if (onEyedropper) onEyedropper ([this] (Colour c) { addRecent (c); bar.setSelectedColour (c); syncStop(); }); };
        for (int i = 0; i < kSurfaces; ++i) {
            surfKey[i].setButtonText (surfName (i)); addChildComponent (surfKey[i]);
            surfKey[i].onClick = [this, i] { selectSurface (i); };
        }
        addChildComponent (bar);
        bar.onSelect = [this] { syncStop(); };
        bar.onChange = [this] (bool final) { syncStop(); lookChanged (final); };
        addChildComponent (stopChip); stopChip.onClick = [this] (Colour) { bar.openPicker(); };
        angle.name = "ANGLE"; angle.marks = { { 0.0f, "0" }, { 0.25f, "90" }, { 0.5f, "180" }, { 0.75f, "270" }, { 1.0f, "360" } };
        angle.setRange (0, 360, 1); angle.setDoubleClickReturnValue (true, 90);
        amount.name = "AMOUNT"; amount.marks = { { 0.0f, "0" }, { 0.5f, "50" }, { 1.0f, "100" } };
        amount.setRange (0, 1, 0.01); amount.setDoubleClickReturnValue (true, 0.6);
        for (auto* k : { &angle, &amount }) {
            addChildComponent (k);
            k->onDragStart = [] { tex::draft() = true; };
            k->onDragEnd = [this] { tex::draft() = false; Look::get().touch (bar.surf); lookChanged (true); };
        }
        angle.onValueChange = [this] { if (syncing) return; Look::get().surf[bar.surf].angle = (float) angle.getValue(); Look::get().edited = true; Look::get().touch (bar.surf); lookChanged (! angle.isMouseButtonDown()); };
        amount.onValueChange = [this] { if (syncing) return; Look::get().surf[bar.surf].amount = (float) amount.getValue(); Look::get().edited = true; Look::get().touch (bar.surf); lookChanged (! amount.isMouseButtonDown()); };
        for (int m = 0; m < kMaterials; ++m) material.addItem (matName (m), m + 1);
        addChildComponent (material);
        material.onChange = [this] { if (syncing) return; Look::get().surf[bar.surf].material = material.getSelectedId() - 1; Look::get().edited = true; Look::get().touch (bar.surf); lookChanged (true); };
        static const uint32 fixed[] = { 0xff000000, 0xff1b1c1e, 0xff3a3d42, 0xff7d8288, 0xffb9bdc1, 0xffdcdfe2, 0xffffffff, 0xff160b04, 0xff3b2416, 0xff5e3b25,
                                        0xff7a5234, 0xffa77a4f, 0xffe6e1d6, 0xff0f1a14, 0xff9df0b0, 0xffffb43c, 0xffff3b2a, 0xff59a5ff };
        for (auto c : fixed) { auto* ch = palette.add (new ColourChip()); ch->colour = Colour (c); }
        for (int i = 0; i < 6; ++i) { auto* ch = recent.add (new ColourChip()); ch->colour = Colours::transparentBlack; }
        for (auto* ch : palette) { addChildComponent (ch); ch->onClick = [this] (Colour c) { bar.setSelectedColour (c); syncStop(); }; }
        for (auto* ch : recent) { addChildComponent (ch); ch->onClick = [this] (Colour c) { if (! c.isTransparent()) { bar.setSelectedColour (c); syncStop(); } }; }
        addChildComponent (preview);
        // LOOK
        for (auto& it : Look::items()) {
            auto* ch = lookChips.add (new ColourChip()); addChildComponent (ch);
            const auto item = it;
            ch->onClick = [this, ch, item] (Colour c) { pickColour (ch, c, [this, ch, item] (Colour n) { Look::get().*item.c = n; Look::get().edited = true; Look::get().derive(); ch->colour = n; Look::get().save(); lookChanged (true); }); };
        }
        textSize.setRange (0.8, 1.4, 0.01); textSize.setSliderStyle (Slider::LinearHorizontal); textSize.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        textSize.onValueChange = [this] { Look::get().textScale = (float) textSize.getValue(); Look::get().save(); lookChanged (true); };
        addChildComponent (textSize);
        resetLook.setButtonText ("RESET TO THEME"); addChildComponent (resetLook);
        resetLook.onClick = [this] { const int b = Look::builtinNames().indexOf (Look::get().theme); if (b >= 0) Look::get().applyBuiltin (b); else Look::get().loadUserTheme (Look::get().theme); Look::get().save(); lookChanged (true); };
        // HARDWARE and EFFECTS: the parameters themselves
        // the third box is the matching of the chosen filter's active parts: ladder pairs, Curtis chips or SEM OTAs
        const char* hw[10] = { "hwfilt", "hwfcap", "hwpairs", "hwvco", "caps", "volstage", "mststage", "osq", "hwcem", "hwota" };
        for (int i = 0; i < 10; ++i) { addChildComponent (hwBox[i]); at.box (hwBox[i], hw[i]); }
        hwBox[0].onChange = [this] { updateMatch(); };
        const char* fx[2] = { "bbdbw", "bbdnoise" };
        for (int i = 0; i < 2; ++i) { addChildComponent (fxBox[i]); at.box (fxBox[i], fx[i]); }
        // REVERB: the IR files and the EQ
        irLoad[0].setButtonText ("LOAD"); irLoad[1].setButtonText ("LOAD"); irClear[0].setButtonText ("CLEAR"); irClear[1].setButtonText ("CLEAR");
        irBuiltin.setButtonText ("BUILT-IN ROOM");
        for (int i = 0; i < 2; ++i) {
            addChildComponent (irLoad[i]); addChildComponent (irClear[i]);
            irLoad[i].onClick = [this, i] { if (onChooseIr) onChooseIr (i); };
            irClear[i].onClick = [this, i] { proc.clearIr (i); repaint(); };
        }
        addChildComponent (irBuiltin); irBuiltin.onClick = [this] { proc.clearIr (-1); repaint(); };
        eqOn.setButtonText ("EQ ON"); addChildComponent (eqOn); at.toggle (eqOn, "rveqon");
        addChildComponent (eqType[0]); at.box (eqType[0], "rveq1t"); addChildComponent (eqType[1]); at.box (eqType[1], "rveq4t");
        auto& R = proc.apvts;
        for (int b = 0; b < 4; ++b) {
            const String id = "rveq" + String (b + 1);
            eqF[b].name = "FREQ"; eqF[b].marks = pctProp (R.getParameterRange (id + "f"), { 20, 100, 1000, 10000, 20000 }, [] (float v) { return v >= 1000 ? String ((int) (v / 1000)) + "k" : String ((int) v); });
            eqG[b].name = "GAIN"; eqG[b].marks = pctProp (R.getParameterRange (id + "g"), { -18, -6, 0, 6, 18 }, [] (float v) { return (v > 0 ? "+" : "") + String ((int) v); });
            eqQ[b].name = "Q"; eqQ[b].marks = pctProp (R.getParameterRange (id + "q"), { 0.3f, 1.0f, 2.0f, 4.0f, 8.0f }, [] (float v) { return v < 1 ? String (".3") : String ((int) v); });
            for (auto* k : { &eqF[b], &eqG[b], &eqQ[b] }) addChildComponent (k);
            at.slider (eqF[b], id + "f"); at.slider (eqG[b], id + "g"); at.slider (eqQ[b], id + "q");
        }
        curve.get = [this] { return proc.eqNow(); };
        addChildComponent (curve);
        selectSurface (0);
        showTab (0);
    }
    ~SettingsPage() override { at.clear(); }
    void showTab (int t)
    {
        tab = t;
        static const int hgt[5] = { 520, 470, 540, 330, 560 };
        boxH = hgt[jlimit (0, 4, t)]; resized();
        for (int i = 0; i < 5; ++i) tabKey[i].setToggleState (i == t, dontSendNotification);
        const bool th = t == 0, lk = t == 1, hw = t == 2, fx = t == 3, rv = t == 4;
        for (Component* c : std::initializer_list<Component*> { &themes, &saveTheme, &delTheme, &eyeKey, &bar, &stopChip, &angle, &amount, &material, &preview }) c->setVisible (th);
        for (auto& k : surfKey) k.setVisible (th);
        for (auto* ch : palette) ch->setVisible (th);
        for (auto* ch : recent) ch->setVisible (th && ! ch->colour.isTransparent());
        for (auto* ch : lookChips) ch->setVisible (lk);
        textSize.setVisible (lk); resetLook.setVisible (lk);
        for (auto& b : hwBox) b.setVisible (hw);
        shownFt = -1; updateMatch();
        for (auto& b : fxBox) b.setVisible (fx);
        for (Component* c : std::initializer_list<Component*> { &irLoad[0], &irLoad[1], &irClear[0], &irClear[1], &irBuiltin, &eqOn, &eqType[0], &eqType[1], &curve }) c->setVisible (rv);
        for (int b = 0; b < 4; ++b) for (auto* k : { &eqF[b], &eqG[b], &eqQ[b] }) k->setVisible (rv);
        refresh();
        repaint();
    }
    void refresh()
    {
        themes.refresh(); syncStop();
        int i = 0; for (auto& it : Look::items()) lookChips[i++]->colour = Look::get().*it.c;
        textSize.setValue (Look::get().textScale, dontSendNotification);
        updateKeys(); repaint();
    }
    void openTab (int t) { showTab (jlimit (0, 4, t)); }
    std::function<void (int)> onChooseIr;                          // side 0: LEFT (or the one file), 1: RIGHT
    int shownIr = -1;
    void updateIr() { if (proc.irSerial.load() != shownIr) { shownIr = proc.irSerial.load(); repaint(); } }
    int filterType() const { return (int) proc.apvts.getRawParameterValue ("hwfilt")->load(); }
    // only the matching that belongs to the chosen filter is shown
    void updateMatch()
    {
        const int ft = filterType(); if (ft == shownFt && tab == 2) return;
        shownFt = ft; const bool hw = tab == 2;
        hwBox[2].setVisible (hw && ft == obm::FtLadder); hwBox[8].setVisible (hw && ft == obm::FtCem); hwBox[9].setVisible (hw && ft == obm::FtSem);
        repaint();
    }
    void paintExtra (Graphics& g) override
    {
        const auto& L = Look::get();
        g.setFont (uiFont (10.5f, 2)); g.setColour (L.dim);
        auto lab = [&] (const String& t, Rectangle<int> r) { g.drawText (t, r, Justification::left, false); };
        if (tab == 0) {
            lab ("SURFACE", { surfKey[0].getX() + 2, surfKey[0].getY() - 16, 200, 14 });
            lab ("GRADIENT  -  CLICK TO ADD A STOP, DRAG TO MOVE, DRAG AWAY TO REMOVE, DOUBLE-CLICK FOR ITS COLOUR", { bar.getX() + 8, bar.getY() - 16, 700, 14 });
            lab ("STOP COLOUR", { stopChip.getX(), stopChip.getY() - 16, 120, 14 });
            lab ("MATERIAL", { material.getX(), material.getY() - 16, 120, 14 });
            lab ("SWATCHES  -  CLICK FOR THE SELECTED STOP, OR DRAG ONTO THE GRADIENT", { palette[0]->getX(), palette[0]->getY() - 16, 600, 14 });
            if (! recent[0]->colour.isTransparent()) lab ("PICKED", { recent[0]->getX(), recent[0]->getY() - 16, 120, 14 });
            lab ("PREVIEW", { preview.getX() + 2, preview.getY() - 16, 120, 14 });
            lab ("THEMES", { themes.getX() + 2, themes.getY() - 16, 120, 14 });
        } else if (tab == 1) {
            g.setFont (uiFont (12.0f, 1));
            int i = 0; for (auto& it : Look::items()) { auto* ch = lookChips[i++]; g.setColour (L.text); g.drawText (it.name, ch->getRight() + 10, ch->getY(), 220, ch->getHeight(), Justification::left); }
            g.setFont (uiFont (10.5f, 2)); g.setColour (L.dim); lab ("TEXT SIZE", { textSize.getX(), textSize.getY() - 16, 200, 14 });
            g.setFont (uiFont (11.5f, 1)); g.drawFittedText ("The text colours of the theme in use. Surfaces (panel, sections, knobs, buttons, menus, screen, keys) are edited in THEMES.",
                                                         Rectangle<int> (box.getX() + 540, box.getY() + 92, 440, 60), Justification::topLeft, 3);
        } else if (tab == 2) {
            const int ft = filterType();
            static const char* hn[8] = { "FILTER CIRCUIT", "FILTER CAPACITORS", "LADDER TRANSISTORS", "OSCILLATOR CIRCUIT", "COUPLING CAPACITORS", "VOLUME STAGE", "MASTER STAGE", "OVERSAMPLING" };
            static const char* hd[8] = {
                "CEM3372: the Matrix-12's 4-pole OTA filter and its 15 modes. Transistor ladder: the Minimoog's 24 dB filter. CA3080 2-pole: the SEM / 8-Voice state-variable filter, 12 dB, it never self-oscillates. In all three the active parts curve as in the chips: hotter signals round the edges and hold the resonance back. All three equally loud.",
                "The four filter capacitors of each voice card. Polystyrene: 1 % tolerance, the tightest peak. Polycarbonate: 2.5 %. Polyester (the tropical fish of the period): 5 % and more loss - the stages spread a little, the peak a little softer.",
                "For the ladder. Early: all five transistor pairs matched. Late: only the top and bottom pairs matched - the middle stages offset a little, more even harmonics.",
                "CEM3374 (Matrix-12) and CEM3340 (Memorymoog): chip cores, clean and stable. Discrete Minimoog: the saw slightly curved, round triangle tops, pulses that sag, more drift. Discrete SEM: in between.",
                "In the voice outputs, the summing bus and the output. Black Gate: the cleanest. 70s electrolytic, 80s tantalum and polyester film: the corner, the slight smear and the trace of distortion of each.",
                "Also a right click on VOLUME. The stage the VOLUME knob drives: the summing bus. Op-amp: the original, soft only when driven. Transformer: iron, thicker lows. Tube: a triode, even harmonics. Clean: no colour.",
                "Also a right click on MASTER. After MASTER: clean (as before), or an op-amp, transformer or tube stage that MASTER drives.",
                "The voices run at 2x, 4x or 8x the host rate: higher is cleaner in the very top (sync, fast modulation, high notes played hot). 4x takes about 1.8 times the CPU of 2x, 8x about 3.4 times." };
            static const char* mn[3] = { "CURTIS CHIP MATCHING", "LADDER TRANSISTORS", "SEM OTA MATCHING" };
            static const char* md[3] = {
                "For the CEM3372. Calibrated: the voice cards' chips matched and trimmed - every voice's filter alike. Stock: the spread of the chips as they came. Uncalibrated: aged chips never re-trimmed - each voice's cutoff, emphasis and offsets drift apart, a looser ensemble with a trace of even harmonics.",
                "For the ladder. Early: all five transistor pairs matched. Late: only the top and bottom pairs matched - the middle stages offset a little, more even harmonics.",
                "For the SEM. Matched: the two CA3080s of each card chosen as a pair. Unmatched: as they came - the two integrators differ, so peak and notch sit a little differently on each card, and their offsets add a trace of even harmonics." };
            for (int i = 0; i < 8; ++i) {
                const bool match = i == 2;
                g.setFont (uiFont (11.0f, 2)); g.setColour (L.dim); lab (match ? mn[jlimit (0, 2, ft)] : hn[i], { hwBox[i].getX(), hwBox[i].getY() - 22, 400, 18 });
                g.setFont (uiFont (11.0f, 1)); g.setColour (L.text.withAlpha (0.9f));
                g.drawFittedText (match ? md[jlimit (0, 2, ft)] : hd[i], Rectangle<int> (hwBox[i].getRight() + 14, hwBox[i].getY() - 22, 352, 110), Justification::topLeft, 7, 1.0f);
            }
        } else if (tab == 4) {
            const auto& P = proc;
            auto file = [&] (int s, Rectangle<int> r) {
                draw3d::well (g, r.toFloat());
                const bool has = P.hasIr (s), missing = ! has && P.irPath[s].isNotEmpty();
                g.setFont (uiFont (12.0f, 1)); g.setColour (L.menuText.withAlpha (has ? 1.0f : 0.55f));
                const String t = has ? File (P.irPath[s]).getFileName() : (missing ? "MISSING: " + File (P.irPath[s]).getFileName() : String (s == 0 ? "- (BUILT-IN ROOM)" : "-"));
                g.drawFittedText (t, r.reduced (10, 0), Justification::centredLeft, 1, 0.8f);
            };
            g.setFont (uiFont (11.0f, 2)); g.setColour (L.dim);
            lab ("LEFT  -  OR THE ONE FILE (STEREO OR MONO)", { irFileR[0].getX(), irFileR[0].getY() - 20, 420, 18 });
            lab ("RIGHT  -  FOR A PAIR OF FILES", { irFileR[1].getX(), irFileR[1].getY() - 20, 420, 18 });
            file (0, irFileR[0]); file (1, irFileR[1]);
            g.setFont (uiFont (12.0f, 2)); g.setColour (L.text);
            g.drawText (P.irInfo, irBuiltin.getRight() + 14, irBuiltin.getY(), 360, irBuiltin.getHeight(), Justification::centredLeft, false);
            g.setFont (uiFont (11.0f, 1)); g.setColour (L.text.withAlpha (0.9f));
            g.drawFittedText ("One stereo file: its left channel for the left side, its right for the right. One mono file: the same on both sides. "
                              "A pair: LEFT and RIGHT files. Two stereo files are a true-stereo pair (the LEFT file is the room's answer to the left input, "
                              "in both outputs; the RIGHT file to the right input). Two mono files: the left input through LEFT, the right through RIGHT. "
                              "WAV, AIFF, FLAC or OGG, any rate, up to 15 s. Every IR is matched in energy - all equally loud. "
                              "LENGTH (on the panel) shortens the tail with a smooth fade; loading a file sets it to the file's length.",
                              Rectangle<int> (irFileR[0].getX(), irBuiltin.getBottom() + 14, 500, 140), Justification::topLeft, 9, 1.0f);
            g.setFont (uiFont (11.0f, 2)); g.setColour (L.dim);
            lab ("REVERB EQ  -  DRAG A POINT, THE WHEEL FOR ITS Q, DOUBLE-CLICK FOR 0 dB", { curve.getX(), curve.getY() - 20, 600, 18 });
            static const char* bn[4] = { "1  LOW", "2  LOW MID", "3  HIGH MID", "4  HIGH" };
            for (int b = 0; b < 4; ++b) {
                g.setFont (uiFont (12.0f, 2)); g.setColour (L.text);
                g.drawText (bn[b], eqF[b].getX() + 6, eqF[b].getY() - 26, 160, 20, Justification::left, false);
            }
            g.setFont (uiFont (11.0f, 1)); g.setColour (L.text.withAlpha (0.85f));
            g.drawFittedText ("Analog curves: each band is matched to the analog circuit's response, so the high bands keep their shape up to 20 kHz. On the reverb only - the dry sound stays as it is.",
                              Rectangle<int> (curve.getX(), curve.getBottom() + 6, curve.getWidth(), 30), Justification::topLeft, 2, 1.0f);
        } else {
            static const char* fn[2] = { "BBD FILTERS", "BBD HISS" };
            static const char* fd[2] = {
                "Chorus and flanger are bucket-brigade (MN3009-class) models: two BBDs swept 180 degrees apart, a filter before and after each, the BBD's soft saturation and the highs it loses as its clock slows. Vintage: 8 kHz filters, as in the period units. Wide: 12 kHz.",
                "The BBDs' own hiss, very low. Off by default." };
            for (int i = 0; i < 2; ++i) {
                g.setFont (uiFont (10.5f, 2)); g.setColour (L.dim); lab (fn[i], { fxBox[i].getX(), fxBox[i].getY() - 20, 300, 18 });
                g.setFont (uiFont (10.5f, 1)); g.setColour (L.text.withAlpha (0.85f));
                g.drawFittedText (fd[i], Rectangle<int> (fxBox[i].getRight() + 16, fxBox[i].getY() - 20, 900, 84), Justification::topLeft, 4, 1.0f);
            }
        }
    }
    void layoutPage() override
    {
        const int x0 = box.getX() + 20, y0 = box.getY() + 56;
        int tx = box.getX() + 150;
        for (auto& k : tabKey) { const int w = (int) GlyphArrangement::getStringWidth (uiFont (12.0f, 2), k.getButtonText()) + 22; k.setBounds (tx, box.getY() + 14, w, 24); tx += w + 6; }
        // THEMES
        themes.setBounds (x0, y0 + 18, 200, box.getBottom() - y0 - 70);
        saveTheme.setBounds (x0, box.getBottom() - 42, 100, 24); delTheme.setBounds (x0 + 104, box.getBottom() - 42, 70, 24);
        const int rx = x0 + 222;
        int sx = rx, sy = y0 + 18;
        for (int i = 0; i < kSurfaces; ++i) {
            const int w = (int) GlyphArrangement::getStringWidth (uiFont (12.0f, 2), surfKey[i].getButtonText()) + 20;
            if (sx + w > box.getRight() - 20) { sx = rx; sy += 26; }
            surfKey[i].setBounds (sx, sy, w, 24); sx += w + 4;
        }
        bar.setBounds (rx - 9, sy + 46, box.getRight() - 20 - rx + 18, 66);
        const int cy = bar.getBottom() + 28;
        stopChip.setBounds (rx, cy, 56, 30); eyeKey.setBounds (rx + 64, cy + 3, 100, 24);
        material.setBounds (rx + 186, cy + 3, 150, 24);
        angle.setBounds (rx + 360, cy - 24, 110, 104); amount.setBounds (rx + 470, cy - 24, 110, 104);
        const int py = cy + 104;
        int px = rx; for (auto* ch : palette) { ch->setBounds (px, py, 26, 26); px += 30; }
        px = rx + 580; for (auto* ch : recent) { ch->setBounds (px, py + 56, 26, 26); px += 30; }
        preview.setBounds (rx + 600, cy - 6, box.getRight() - 20 - rx - 600, box.getBottom() - 22 - (cy - 6));
        for (auto* ch : recent) ch->setBounds (ch->getBounds().withX (rx + (int) (ch->getX() - rx - 580)).withY (py + 50));
        // LOOK
        int li = 0; for (auto* ch : lookChips) { ch->setBounds (x0 + 4 + (li / 5) * 250, y0 + 34 + (li % 5) * 40, 40, 26); ++li; }
        textSize.setBounds (x0 + 4, y0 + 270, 300, 22); resetLook.setBounds (x0 + 4, y0 + 320, 130, 24);
        // HARDWARE: two columns
        for (int i = 0; i < 8; ++i) hwBox[i].setBounds (x0 + 4 + (i / 4) * 650, y0 + 38 + (i % 4) * 116, 270, 28);
        hwBox[8].setBounds (hwBox[2].getBounds()); hwBox[9].setBounds (hwBox[2].getBounds());
        for (int i = 0; i < 2; ++i) fxBox[i].setBounds (x0 + 4, y0 + 38 + i * 110, 270, 28);
        // REVERB: the files on the left, the EQ curve on the right, the four bands' knobs underneath
        for (int i = 0; i < 2; ++i) {
            irFileR[i] = { x0 + 4, y0 + 38 + i * 64, 330, 28 };
            irLoad[i].setBounds (irFileR[i].getRight() + 8, irFileR[i].getY() + 2, 64, 24);
            irClear[i].setBounds (irLoad[i].getRight() + 6, irFileR[i].getY() + 2, 64, 24);
        }
        irBuiltin.setBounds (x0 + 4, y0 + 150, 130, 24);
        const int cx = x0 + 560;
        curve.setBounds (cx, y0 + 38, box.getRight() - 20 - cx, 210);
        eqOn.setBounds (curve.getRight() - 74, y0 + 10, 74, 22);
        const int gw = (box.getWidth() - 40) / 4, ky = y0 + 318, kh = 126;
        for (int b = 0; b < 4; ++b) {
            const int gx = box.getX() + 20 + b * gw, kw = (gw - 12) / 3;
            eqF[b].setBounds (gx, ky, kw, kh); eqG[b].setBounds (gx + kw, ky, kw, kh); eqQ[b].setBounds (gx + 2 * kw, ky, kw, kh);
        }
        eqType[0].setBounds (eqF[0].getX() + 90, ky - 30, 90, 22); eqType[1].setBounds (eqF[3].getX() + 90, ky - 30, 90, 22);
        { std::vector<Knob*> ks; for (int b = 0; b < 4; ++b) { ks.push_back (&eqF[b]); ks.push_back (&eqG[b]); ks.push_back (&eqQ[b]); } equalise (ks); }
        // the X stays on top
        for (auto* c : getChildren()) if (dynamic_cast<CloseX*> (c) != nullptr) c->toFront (false);
    }
private:
    OBProcessor& proc; Attach at; int tab = 0; bool syncing = false;
    Word tabKey[5], saveTheme, delTheme, eyeKey, surfKey[kSurfaces], resetLook;
    Word irLoad[2], irClear[2], irBuiltin, eqOn; Box eqType[2]; Knob eqF[4], eqG[4], eqQ[4]; EqCurve curve { proc.apvts }; Rectangle<int> irFileR[2];
    ThemeList themes; GradientBar bar; ColourChip stopChip; Knob angle, amount; Box material; SurfacePreview preview;
    OwnedArray<ColourChip> palette, recent, lookChips;
    Slider textSize; Box hwBox[10], fxBox[2]; int shownFt = -1;
    void selectSurface (int i)
    {
        for (int k = 0; k < kSurfaces; ++k) surfKey[k].setToggleState (k == i, dontSendNotification);
        bar.setSurface (i); preview.surf = i; syncStop();
    }
    void syncStop()
    {
        const auto& S = Look::get().surf[bar.surf];
        syncing = true;
        if (bar.sel >= 0 && bar.sel < (int) S.stops.size()) stopChip.colour = S.stops[(size_t) bar.sel].c;
        angle.setValue (S.angle, dontSendNotification); amount.setValue (S.amount, dontSendNotification); material.setSelectedId (S.material + 1, dontSendNotification);
        syncing = false;
        stopChip.repaint(); preview.repaint(); bar.repaint(); themes.repaint();
    }
    void addRecent (Colour c)
    {
        for (int i = recent.size() - 1; i > 0; --i) recent[i]->colour = recent[i - 1]->colour;
        recent[0]->colour = c;
        for (auto* ch : recent) { ch->setVisible (tab == 0 && ! ch->colour.isTransparent()); ch->repaint(); }
        repaint();
    }
    void lookChanged (bool final)
    {
        if (final) { tex::draft() = false; Look::get().save(); }
        themes.refresh(); updateKeys(); preview.repaint(); stopChip.repaint();
        if (final) { int i = 0; for (auto& it : Look::items()) { lookChips[i]->colour = Look::get().*it.c; lookChips[i++]->repaint(); } syncStop(); }
        if (onLook) onLook();
        repaint();
    }
    void updateKeys() { const bool u = Look::userThemes().contains (Look::get().theme); delTheme.setEnabled (u); }
    void askSaveTheme()
    {
        auto* w = new AlertWindow ("SAVE THEME", "Every surface (gradient, angle, material) and every text colour.", MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", Look::get().theme + (Look::builtinNames().contains (Look::get().theme) ? " MINE" : ""), "NAME");
        w->addButton ("SAVE", 1, KeyPress (KeyPress::returnKey)); w->addButton ("CANCEL", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([this, w] (int r) {
            if (r == 1 && Look::get().saveTheme (w->getTextEditorContents ("name"))) { themes.refresh(); updateKeys(); lookChanged (true); }
        }), true);
    }
};

//==============================================================================
// PRESETS: the banks as folders on the left, the whole bank as a grid on the right; no scrolling.
// USER holds your own (SAVE stores the sound, DELETE removes the selected one of yours).
class Browser : public Page
{
public:
    std::function<void()> onLoaded;
    explicit Browser (OBProcessor& p) : Page ("PRESETS", 760, 304), proc (p)
    {
        saveKey.setButtonText ("SAVE"); delKey.setButtonText ("DELETE");
        for (auto* w : { &saveKey, &delKey }) addAndMakeVisible (w);
        saveKey.onClick = [this] { askSave(); }; delKey.onClick = [this] { askDelete(); };
        pgPrev.setButtonText ("<"); pgNext.setButtonText (">");
        for (auto* w : { &pgPrev, &pgNext }) addChildComponent (w);
        pgPrev.onClick = [this] { page = std::max (0, page - 1); repaint(); updateKeys(); };
        pgNext.onClick = [this] { page = std::min (pages() - 1, page + 1); repaint(); updateKeys(); };
        rebuild();
    }
    void rebuild()
    {
        cats.clear(); for (auto& e : obpresets::list()) if (! cats.contains (e.category)) cats.add (e.category);
        cats.add ("USER"); user = OBProcessor::userPresets();
        selCat = jlimit (0, cats.size() - 1, selCat); refill(); repaint(); updateKeys();
    }
    void showCurrent()
    {
        user = OBProcessor::userPresets();
        const auto& all = obpresets::list();
        for (int i = 0; i < (int) all.size(); ++i) if (proc.presetName == all[(size_t) i].name) { selCat = cats.indexOf (all[(size_t) i].category); break; }
        if (user.contains (proc.presetName) && ! isFactory (proc.presetName)) selCat = cats.indexOf ("USER");
        selCat = jmax (0, selCat); refill();
        const int k = items.indexOf (proc.presetName); if (k >= 0) page = k / perPage();
        repaint(); updateKeys();
    }
    void paintExtra (Graphics& g) override
    {
        const auto& L = Look::get();
        const auto ca = catArea();
        g.setColour (Colours::black.withAlpha (L.surf[SSection].light() ? 0.07f : 0.18f)); g.fillRoundedRectangle (ca.toFloat(), 6);
        for (int c = 0; c < cats.size(); ++c) {
            const auto r = catRect (c); const bool on = c == selCat, hv = c == hoverCat;
            const bool lp = L.surf[SSection].light();
            if (on) { g.setColour (L.lit.withAlpha (lp ? 0.55f : 0.14f)); g.fillRoundedRectangle (r.toFloat().reduced (3, 1), 4); }
            else if (hv) { g.setColour (L.text.withAlpha (0.06f)); g.fillRoundedRectangle (r.toFloat().reduced (3, 1), 4); }
            g.setColour (on && ! lp ? L.lit : L.text); g.setFont (uiFont (12.5f, on ? 2 : 1));
            g.drawText (cats[c], r.reduced (12, 0).withTrimmedRight (30), Justification::centredLeft, true);
            g.setColour (L.dim); g.setFont (uiFont (11.0f, 1)); g.drawText (String (count (cats[c])), r.reduced (12, 0), Justification::centredRight, false);
        }
        const int pp = perPage(), first = page * pp;
        for (int k = first; k < std::min (items.size(), first + pp); ++k) {
            const auto r = cellRect (k - first); const bool cur = items[k] == proc.presetName, hv = k == hoverItem;
            const bool lp = L.surf[SSection].light();
            if (cur) { g.setColour (L.lit.withAlpha (lp ? 0.55f : 0.16f)); g.fillRoundedRectangle (r.toFloat().reduced (3, 2), 4); }
            else if (hv) { g.setColour (L.text.withAlpha (0.07f)); g.fillRoundedRectangle (r.toFloat().reduced (3, 2), 4); }
            g.setColour (L.dim); g.setFont (uiFont (11.0f, 1)); g.drawText (String (k + 1).paddedLeft ('0', 2), r.withWidth (34).withTrimmedLeft (8), Justification::centredLeft, false);
            g.setColour (cur && ! lp ? L.lit : L.text); g.setFont (uiFont (13.0f, cur ? 2 : 1));
            g.drawText (items[k], r.withTrimmedLeft (38).withTrimmedRight (6), Justification::centredLeft, true);
        }
        if (items.isEmpty()) { g.setColour (L.dim); g.setFont (uiFont (13.0f, 1)); g.drawText ("No presets of yours yet. SAVE stores the sound as it is now.", gridArea().withHeight (40), Justification::centred, true); }
        if (pages() > 1) { g.setColour (L.dim); g.setFont (uiFont (12.0f, 1)); g.drawText ("PAGE " + String (page + 1) + " / " + String (pages()), pgArea(), Justification::centred, false); }
    }
    void layoutPage() override
    {
        saveKey.setBounds (box.getX() + 16, box.getBottom() - 38, 70, 24); delKey.setBounds (box.getX() + 92, box.getBottom() - 38, 80, 24);
        const auto pa = pgArea(); pgPrev.setBounds (pa.getX() - 30, pa.getY(), 26, pa.getHeight()); pgNext.setBounds (pa.getRight() + 4, pa.getY(), 26, pa.getHeight());
        page = jlimit (0, std::max (0, pages() - 1), page); updateKeys();
    }
    void mouseMove (const MouseEvent& e) override { setHover (e.getPosition()); }
    void mouseExit (const MouseEvent&) override { hoverCat = hoverItem = -1; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        const auto pt = e.getPosition();
        if (! box.contains (pt)) { Page::mouseDown (e); return; }
        for (int c = 0; c < cats.size(); ++c) if (catRect (c).contains (pt)) { selCat = c; page = 0; refill(); repaint(); updateKeys(); return; }
        const int k = itemAt (pt);
        if (k >= 0) {
            if (cats[selCat] == "USER") proc.loadUserPreset (items[k]);
            else { const auto& all = obpresets::list(); for (int i = 0; i < (int) all.size(); ++i) if (items[k] == all[(size_t) i].name) { proc.loadPreset (i); break; } }
            repaint(); updateKeys(); if (onLoaded) onLoaded();
        }
    }
private:
    OBProcessor& proc; Word saveKey, delKey, pgPrev, pgNext;
    StringArray cats, items, user; int selCat = 0, page = 0, hoverCat = -1, hoverItem = -1;
    static bool isFactory (const String& n) { for (auto& e : obpresets::list()) if (n == e.name) return true; return false; }
    Rectangle<int> catArea() const { return { box.getX() + 14, box.getY() + 50, 200, box.getHeight() - 100 }; }
    Rectangle<int> catRect (int c) const { return { box.getX() + 14, box.getY() + 54 + c * 31, 200, 31 }; }
    Rectangle<int> gridArea() const { return { box.getX() + 228, box.getY() + 50, box.getWidth() - 244, box.getHeight() - 96 }; }
    Rectangle<int> pgArea() const { return { box.getRight() - 170, box.getBottom() - 38, 110, 24 }; }
    int cols() const { return 2; }
    int rowsPer() const { return std::max (1, gridArea().getHeight() / 32); }
    int rowsUsed() const { return jlimit (1, rowsPer(), (items.size() + cols() - 1) / cols()); }
    int perPage() const { return cols() * rowsPer(); }
    int pages() const { return std::max (1, (items.size() + perPage() - 1) / perPage()); }
    Rectangle<int> cellRect (int k) const { const auto ga = gridArea(); const int rp = rowsUsed(), cw = ga.getWidth() / cols(); return { ga.getX() + (k / rp) * cw, ga.getY() + (k % rp) * 32, cw, 32 }; }
    int itemAt (Point<int> pt) const { const int pp = perPage(), first = page * pp; for (int k = first; k < std::min (items.size(), first + pp); ++k) if (cellRect (k - first).contains (pt)) return k; return -1; }
    void setHover (Point<int> pt)
    {
        int hc = -1; for (int c = 0; c < cats.size(); ++c) if (catRect (c).contains (pt)) hc = c;
        const int hi = itemAt (pt); if (hc != hoverCat || hi != hoverItem) { hoverCat = hc; hoverItem = hi; repaint(); }
    }
    int count (const String& cat) const { if (cat == "USER") return user.size(); int n = 0; for (auto& e : obpresets::list()) if (cat == e.category) ++n; return n; }
    void refill()
    {
        items.clear();
        if (cats[selCat] == "USER") items = user;
        else for (auto& e : obpresets::list()) if (cats[selCat] == e.category) items.add (e.name);
    }
    void updateKeys()
    {
        const bool multi = pages() > 1; pgPrev.setVisible (multi); pgNext.setVisible (multi);
        delKey.setEnabled (user.contains (proc.presetName) && ! isFactory (proc.presetName));
    }
    void askSave()
    {
        auto* w = new AlertWindow ("SAVE PRESET", "Everything: the sound, the matrix, effects and arpeggiator, the zones and voices, the hardware and settings, and the theme.", MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", proc.presetName.isEmpty() ? String ("NEW SOUND") : proc.presetName, "NAME");
        w->addButton ("SAVE", 1, KeyPress (KeyPress::returnKey)); w->addButton ("CANCEL", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([this, w] (int r) {
            if (r == 1 && proc.saveUserPreset (w->getTextEditorContents ("name"), Look::get().toLine())) { user = OBProcessor::userPresets(); selCat = cats.indexOf ("USER"); refill(); showCurrent(); if (onLoaded) onLoaded(); }
        }), true);
    }
    void askDelete()
    {
        const String n = proc.presetName; if (! user.contains (n)) return;
        auto* w = new AlertWindow ("DELETE PRESET", "Delete " + n + "?", MessageBoxIconType::NoIcon, this);
        w->addButton ("DELETE", 1); w->addButton ("CANCEL", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([this, n] (int r) { if (r == 1) { proc.deleteUserPreset (n); user = OBProcessor::userPresets(); refill(); repaint(); updateKeys(); } }), true);
    }
};

// the program screen in the header: shows the sound, click for the presets
class ProgramDisplay : public Component, public SettableTooltipClient
{
public:
    String text { "PRESETS" }; std::function<void()> onClick;
    void paint (Graphics& g) override { draw3d::screen (g, getLocalBounds().toFloat().reduced (3.0f), text, 14.0f); }
    void mouseUp (const MouseEvent& e) override { if (e.mouseWasClicked() && onClick) onClick(); }
};

// VOLUME and MASTER: a right click chooses the stage they drive
class StageKnob : public Knob
{
public:
    std::function<void()> onMenu;
    void mouseDown (const MouseEvent& e) override { if (e.mods.isPopupMenu()) { if (onMenu) onMenu(); return; } Knob::mouseDown (e); }
    void mouseDrag (const MouseEvent& e) override { if (e.mods.isPopupMenu()) return; Knob::mouseDrag (e); }
    void mouseUp (const MouseEvent& e) override { if (e.mods.isPopupMenu()) return; Knob::mouseUp (e); }
};

// the keyboard that folds out under the panel: play it with the mouse (MIDI channel 1, velocity from where the key
// is struck); it also shows the notes coming in
class Keys : public Component, private MidiKeyboardState::Listener, private Timer
{
public:
    explicit Keys (MidiKeyboardState& s) : state (s) { state.addListener (this); startTimerHz (30); setRepaintsOnMouseActivity (false); }
    ~Keys() override { state.removeListener (this); }
    static constexpr int lo = 24, hi = 96;
    static bool isBlack (int n) { const int k = n % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }
    static int whiteIndex (int n) { int w = 0; for (int i = lo; i < n; ++i) if (! isBlack (i)) ++w; return w; }
    static int nWhite() { return whiteIndex (hi + 1); }
    Rectangle<float> keyRect (int n) const
    {
        const float ww = getWidth() / (float) nWhite();
        if (! isBlack (n)) return { whiteIndex (n) * ww, 0.0f, ww, (float) getHeight() };
        return { whiteIndex (n) * ww - ww * 0.31f, 0.0f, ww * 0.62f, getHeight() * 0.62f };
    }
    int noteAt (Point<float> p) const
    {
        for (int n = lo; n <= hi; ++n) if (isBlack (n) && keyRect (n).contains (p)) return n;
        for (int n = lo; n <= hi; ++n) if (! isBlack (n) && keyRect (n).contains (p)) return n;
        return -1;
    }
    bool isOn (int n) const { return n == mouseNote || state.isNoteOnForChannels (0xffff, n); }
    void paint (Graphics& g) override
    {
        g.setColour (Colours::black.withAlpha (0.85f)); g.fillRect (getLocalBounds());
        for (int n = lo; n <= hi; ++n) if (! isBlack (n)) {
            const auto r = keyRect (n); draw3d::whiteKey (g, r, isOn (n), n == hover);
            if (n % 12 == 0) { g.setColour (Colours::black.withAlpha (0.45f)); g.setFont (uiFont (9.0f, 1)); g.drawText ("C" + String (n / 12 - 1), r.withTrimmedTop (r.getHeight() - 16), Justification::centred, false); }
        }
        for (int n = lo; n <= hi; ++n) if (isBlack (n)) draw3d::blackKey (g, keyRect (n), isOn (n), n == hover);
    }
    void mouseDown (const MouseEvent& e) override { press (e); }
    void mouseDrag (const MouseEvent& e) override { const int n = noteAt (e.position); if (n != mouseNote) { release(); if (n >= 0) press (e); } }
    void mouseUp (const MouseEvent&) override { release(); }
    void mouseMove (const MouseEvent& e) override { const int n = noteAt (e.position); if (n != hover) { hover = n; repaint(); } }
    void mouseExit (const MouseEvent&) override { hover = -1; repaint(); }
private:
    MidiKeyboardState& state; int mouseNote = -1, hover = -1; std::atomic<bool> dirty { false };
    void press (const MouseEvent& e)
    {
        const int n = noteAt (e.position); if (n < 0) return;
        const auto r = keyRect (n);
        mouseNote = n; state.noteOn (1, n, jlimit (0.25f, 1.0f, 0.35f + 0.65f * (e.position.y - r.getY()) / r.getHeight())); repaint();
    }
    void release() { if (mouseNote >= 0) { state.noteOff (1, mouseNote, 0.0f); mouseNote = -1; repaint(); } }
    void handleNoteOn (MidiKeyboardState*, int, int, float) override { dirty = true; }
    void handleNoteOff (MidiKeyboardState*, int, int, float) override { dirty = true; }
    void timerCallback() override { if (dirty.exchange (false)) repaint(); }
};

//==============================================================================
class OBEditor : public AudioProcessorEditor, public DragAndDropContainer, private Timer
{
public:
    static constexpr int kW = 1400, kH = 800, kKb = 124;
    explicit OBEditor (OBProcessor& p) : AudioProcessorEditor (p), proc (p), at (p.apvts), zonesPage (p), matrixPage (p), arpPage (p),
                                         settings (p), browser (p), keys (p.keyState)
    {
        ++openEditors();
        setLookAndFeel (&lnf);
        addAndMakeVisible (content);
        // header
        pageKey[0].setButtonText ("ZONES"); pageKey[1].setButtonText ("MATRIX"); pageKey[2].setButtonText ("ARP");
        Page* pages[3] = { &zonesPage, &matrixPage, &arpPage };
        for (int i = 0; i < 3; ++i) {
            content.addAndMakeVisible (pageKey[i]);
            pageKey[i].onClick = [this, i] { showPage (openPage == i ? -1 : i); };
            content.addChildComponent (*pages[i]);
            pages[i]->onClose = [this] { showPage (-1); };
        }
        // the program: < screen >, the screen opens the presets
        content.addAndMakeVisible (display); display.onClick = [this] { showBrowser (! browser.isVisible()); };
        display.setTooltip ("The presets: banks and your own (SAVE / DELETE)");
        prevKey.setButtonText ("<"); nextKey.setButtonText (">");
        for (auto* w : { &prevKey, &nextKey }) content.addAndMakeVisible (*w);
        prevKey.onClick = [this] { stepProgram (-1); }; nextKey.onClick = [this] { stepProgram (1); };
        content.addChildComponent (browser); browser.onClose = [this] { showBrowser (false); };
        browser.onLoaded = [this] { display.text = proc.presetName; display.repaint(); };
        keysKey.setButtonText ("KEYS"); keysKey.setTooltip ("A keyboard to play with the mouse"); content.addAndMakeVisible (keysKey);
        keysKey.onClick = [this] { setKeyboard (! kbOpen); };
        content.addChildComponent (keys);
        settingsKey.setButtonText ("SETTINGS"); settingsKey.onClick = [this] { showSettings (! settings.isVisible()); };
        content.addAndMakeVisible (settingsKey);
        for (auto* b : { &zoomOut, &zoomIn, &zoomPct }) content.addAndMakeVisible (*b);
        zoomOut.setButtonText ("-"); zoomIn.setButtonText ("+");
        zoomOut.onClick = [this] { setScale (scale - 0.1f); }; zoomIn.onClick = [this] { setScale (scale + 0.1f); };
        zoomPct.onClick = [this] { PopupMenu m; for (int pc : { 70, 80, 90, 100, 110, 125, 150, 175, 200 }) m.addItem (pc, String (pc) + "%", true, (int) std::round (scale * 100) == pc);
                                   m.showMenuAsync (PopupMenu::Options().withTargetComponent (&zoomPct), [this] (int r) { if (r > 0) setScale (r / 100.0f); }); };

        // oscillators
        const char* rng[5] = { "32", "16", "8", "4", "2" };
        for (int o = 0; o < 3; ++o) {
            const String O = "osc" + String (o + 1);
            std::vector<Mark> rm; for (int i = 0; i < 5; ++i) rm.push_back ({ i / 4.0f, rng[i] });
            knob (oRange[o], "RANGE", rm, O + "rng");
            std::vector<Mark> tm;
            if (o == 0) tm = { { 0.0f, "-1" }, { 0.25f, "" }, { 0.5f, "0" }, { 0.75f, "" }, { 1.0f, "+1" } };
            else for (int s = -7; s <= 7; ++s) tm.push_back ({ (s + 7) / 14.0f, s == -7 || s == -3 || s == 0 || s == 3 || s == 7 ? (s > 0 ? "+" : "") + String (s) : String() });
            knob (oTune[o], o == 0 ? "TUNE" : "FREQUENCY", tm, O + "tune");
            std::vector<Mark> pm; for (int i = 0; i <= 9; ++i) pm.push_back ({ i / 9.0f, i % 3 == 0 ? String (5 + i * 10) : String() });
            knob (oPw[o], "PULSE WIDTH", pm, O + "pw");
            knob (oLvl[o], "LEVEL", zeroTen(), O + "lvl");
            oSaw[o].setButtonText ("SAW"); oTri[o].setButtonText ("TRI"); oPul[o].setButtonText ("PULSE");
            word (oSaw[o], O + "saw"); word (oTri[o], O + "tri"); word (oPul[o], O + "pul");
        }
        sync.setButtonText ("SYNC 2>1"); o3kb.setButtonText ("KB CONTROL"); o3lo.setButtonText ("LO");
        sync.setTooltip ("Osc 2 synced to osc 1"); o3kb.setTooltip ("Osc 3 follows the keyboard"); o3lo.setTooltip ("Osc 3 as a slow modulator");
        pink.setButtonText ("PINK"); glon.setButtonText ("GLIDE ON"); oscmod.setButtonText ("OSC MOD"); filtmod.setButtonText ("FILTER MOD");
        word (sync, "sync"); word (o3kb, "o3kb"); word (o3lo, "o3lo"); word (pink, "pink"); word (glon, "glon"); word (oscmod, "oscmod"); word (filtmod, "filtmod");
        // filter and contours
        content.addAndMakeVisible (mode); at.box (mode, "mode"); mode.setTooltip ("Matrix-12 filter mode");
        knob (cut, "CUTOFF", zeroTen(), "cut"); knob (emph, "EMPHASIS", zeroTen(), "emph"); knob (contour, "CONTOUR", zeroTen(), "contour");
        knob (ktrk, "KB TRACK", zeroTen(), "ktrk"); knob (drift, "DRIFT", zeroTen(), "drift");
        const char* adsr[4] = { "ATTACK", "DECAY", "SUSTAIN", "RELEASE" };
        const char* fe[4] = { "fa", "fd", "fs", "fr" }; const char* ae[4] = { "aa", "ad", "as", "ar" };
        for (int i = 0; i < 4; ++i) { knob (fEnv[i], adsr[i], zeroTen(), fe[i]); knob (aEnv[i], adsr[i], zeroTen(), ae[i]); }
        knob (vel, "VELOCITY", zeroTen(), "vel"); knob (vol, "VOLUME", zeroTen(), "vol");
        vol.setTooltip ("Right-click: the stage VOLUME drives (the summing bus)"); vol.onMenu = [this] { stageMenu (vol, "volstage"); };
        // modulation and output
        knob (modmix, "MOD MIX", { { 0.0f, "SRC" }, { 0.2f, "" }, { 0.4f, "" }, { 0.6f, "" }, { 0.8f, "" }, { 1.0f, "NOISE" } }, "modmix");
        content.addAndMakeVisible (modWave); at.box (modWave, "modwave");
        modWave.setTooltip ("What MOD MIX blends with noise: osc 3, or LFO 1 with this wave (osc 3 then stays free as a sound source)");
        knob (modspeed, "SPEED", { { 0.0f, ".05" }, { 0.25f, "" }, { 0.5f, "4" }, { 0.75f, "" }, { 1.0f, "40" } }, "modspeed");
        knob (modamt, "MOD AMOUNT", zeroTen(), "modamt");
        knob (glide, "GLIDE", zeroTen(), "glide"); knob (noise, "NOISE", zeroTen(), "noise");
        std::vector<Mark> bm; for (int s = 1; s <= 12; ++s) bm.push_back ({ (s - 1) / 11.0f, s == 1 || s == 2 || s == 5 || s == 7 || s == 12 ? String (s) : String() });
        knob (bend, "BEND RANGE", bm, "bend");
        knob (spread, "SPREAD", zeroTen(), "spread");
        spread.setTooltip ("Spreads the voices left and right, on top of each voice's own pan");
        knob (master, "MASTER", { { 0.0f, "-24" }, { 0.2f, "-18" }, { 0.4f, "-12" }, { 0.6f, "-6" }, { 0.8f, "0" }, { 1.0f, "+6" } }, "master");
        master.setTooltip ("Right-click: the stage after MASTER"); master.onMenu = [this] { stageMenu (master, "mststage"); };
        // effects
        fxOn[0].setButtonText ("ON"); fxOn[1].setButtonText ("ON"); fxOn[2].setButtonText ("ON");
        word (fxOn[0], "fxmodon"); word (fxOn[1], "dlon"); word (fxOn[2], "rvon");
        content.addAndMakeVisible (fxType); at.box (fxType, "fxmodtype");
        content.addAndMakeVisible (irBox); irBox.setTooltip ("The reverb's impulse response: load a file (or a LEFT and RIGHT pair), or the built-in room");
        irBox.onClick = [this] { irMenu(); }; refreshIrBox();
        dlSync.setButtonText ("SYNC"); dlPing.setButtonText ("PING-PONG"); word (dlSync, "dlsync"); word (dlPing, "dlping");
        auto& R = proc.apvts;
        auto rangeOf = [&R] (const char* id) { return R.getParameterRange (id); };
        auto f1 = [] (float v) { return v < 1 ? String (v, 1).trimCharactersAtStart ("0") : String ((int) std::round (v)); };
        knob (chRate, "RATE", pctProp (rangeOf ("chrate"), { 0.05f, 0.2f, 0.8f, 2.f, 8.f }, f1), "chrate");
        knob (chDepth, "DEPTH", pctMarks(), "chdepth");
        knob (chDelay, "DELAY", pctProp (rangeOf ("chdelay"), { 1, 7, 13, 19, 25 }, f1), "chdelay");
        knob (chMix, "MIX", pctMarks(), "chmix");
        knob (flRate, "RATE", pctProp (rangeOf ("flrate"), { 0.02f, 0.1f, 0.5f, 1.5f, 5.f }, [] (float v) { return v < 1 ? String (v, 2).trimCharactersAtStart ("0") : String (v, 1); }), "flrate");
        knob (flDepth, "DEPTH", pctMarks(), "fldepth");
        knob (flManual, "MANUAL", pctProp (rangeOf ("flmanual"), { 0.1f, 0.5f, 2.f, 5.f, 10.f }, f1), "flmanual");
        knob (flFb, "FEEDBACK", { { 0.0f, "-95" }, { 0.25f, "" }, { 0.5f, "0" }, { 0.75f, "" }, { 1.0f, "+95" } }, "flfb");
        knob (flMix, "MIX", pctMarks(), "flmix");
        knob (dlTime, "TIME", pctProp (rangeOf ("dltime"), { 1, 50, 300, 1000, 2000 }, [] (float v) { return v >= 1000 ? String ((int) (v / 1000)) + "s" : String ((int) v); }), "dltime");
        { std::vector<Mark> dm; for (int i = 0; i < 13; ++i) dm.push_back ({ i / 12.0f, i == 5 ? "1/8" : i == 8 ? "1/4" : i == 11 ? "1/2" : i == 12 ? "1/1" : String() }); knob (dlDiv, "TIME", dm, "dldiv"); }
        knob (dlFb, "FEEDBACK", { { 0.0f, "0" }, { 0.5f, "" }, { 1.0f, "95" } }, "dlfb");
        knob (dlTone, "TONE", pctProp (rangeOf ("dltone"), { 500, 2000, 4000, 10000, 20000 }, [] (float v) { return v >= 1000 ? String ((int) (v / 1000)) + "k" : String ((int) v); }), "dltone");
        knob (dlMix, "MIX", pctMarks(), "dlmix");
        knob (rvDecay, "LENGTH", pctProp (rangeOf ("rvdecay"), { 0.3f, 1.f, 3.f, 7.f, 15.f }, f1), "rvdecay");
        rvDecay.setTooltip ("How long the IR runs: shortens its tail with a smooth fade (loading a file sets it to the file's length)");
        knob (rvPre, "PRE-DELAY", { { 0.0f, "0" }, { 0.25f, "50" }, { 0.5f, "100" }, { 0.75f, "150" }, { 1.0f, "200" } }, "rvpre");
        auto dbm = [] { return std::vector<Mark> { { 0.0f, "-18" }, { 1.0f / 6, "" }, { 2.0f / 6, "-6" }, { 0.5f, "0" }, { 4.0f / 6, "+6" }, { 5.0f / 6, "" }, { 1.0f, "+18" } }; };
        knob (rvLow, "EQ LOW", dbm(), "rveq1g"); knob (rvHigh, "EQ HIGH", dbm(), "rveq4g");
        rvLow.setTooltip ("The reverb EQ's band 1 (all four bands: SETTINGS > REVERB, or the IR menu)"); rvHigh.setTooltip ("The reverb EQ's band 4 (all four bands: SETTINGS > REVERB, or the IR menu)");
        knob (rvMix, "MIX", pctMarks(), "rvmix");

        content.addChildComponent (settings);
        settings.onClose = [this] { showSettings (false); };
        settings.onChooseIr = [this] (int side) { chooseIr (side); };
        settings.onLook = [this] { lnf.refresh(); repaintAll(); };
        settings.onEyedropper = [this] (std::function<void (Colour)> cb) { startEyedropper (std::move (cb)); };
        addChildComponent (dropper);
        tooltips = std::make_unique<TooltipWindow> (this, 700);

        setResizable (true, true);
        updateConstrainer();
        setSize (kW, kH); shownLook = proc.lookSerial.load();
        display.text = proc.presetName.isEmpty() ? String ("PRESETS") : proc.presetName;
        startTimerHz (30);
    }
    ~OBEditor() override
    {
        at.clear(); setLookAndFeel (nullptr);
        if (--openEditors() == 0) tex::releaseAll();      // the last window: give the textures back while JUCE is alive
    }
    static int& openEditors() { static int n = 0; return n; }

    // for pictures: page 0-2 the pages, 3 settings, 4 presets, 5 the keyboard, 6-9 settings tabs; theme: a built-in theme
    void openForShot (int i, int theme = -1)
    {
        if (theme >= 0) { Look::get().applyBuiltin (theme); lnf.refresh(); repaintAll(); }
        if (i == 3 || (i >= 6 && i <= 10)) { showSettings (true); settings.openTab (i >= 6 ? i - 6 : 0); }
        else if (i == 4) showBrowser (true);
        else if (i == 5) setKeyboard (true);
        else showPage (i);
    }
    int contentH() const { return kH + (kbOpen ? kKb : 0); }
    // the IR in use, on the panel
    void refreshIrBox()
    {
        shownIrSerial = proc.irSerial.load();
        irBox.text = proc.hasIr (0) || proc.hasIr (1) ? File (proc.irPath[proc.hasIr (0) ? 0 : 1]).getFileNameWithoutExtension() + (proc.hasIr (0) && proc.hasIr (1) ? "  + R" : "")
                                                     : (proc.irPath[0].isNotEmpty() ? String ("MISSING FILE") : String ("BUILT-IN ROOM"));
        irBox.repaint();
    }
    void irMenu()
    {
        PopupMenu m;
        m.addItem (1, "LOAD IR  -  STEREO OR MONO FILE...");
        m.addItem (2, "LOAD RIGHT IR  -  FOR A LEFT + RIGHT PAIR...", proc.hasIr (0));
        m.addItem (3, "BUILT-IN ROOM", proc.hasIr (0) || proc.hasIr (1));
        m.addSeparator();
        m.addItem (4, "REVERB EQ AND IR FILES...");
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&irBox), [this] (int r) {
            if (r == 1) chooseIr (0); else if (r == 2) chooseIr (1);
            else if (r == 3) proc.clearIr (-1);
            else if (r == 4) { showSettings (true); settings.openTab (4); }
        });
    }
    void chooseIr (int side)
    {
        const File start = proc.irPath[side].isNotEmpty() ? File (proc.irPath[side]).getParentDirectory() : File::getSpecialLocation (File::userDocumentsDirectory);
        irChooser = std::make_unique<FileChooser> (side == 0 ? "Load an impulse response (stereo or mono, or the LEFT file of a pair)" : "Load the RIGHT impulse response of the pair",
                                                   start, "*.wav;*.aif;*.aiff;*.flac;*.ogg");
        irChooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, side] (const FileChooser& fc) {
            const File f = fc.getResult();
            if (f.existsAsFile() && ! proc.loadIr (side, f))
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "IMPULSE RESPONSE", "This file could not be read as audio: " + f.getFileName());
            settings.repaint();
        });
    }
    void paint (Graphics& g) override { g.fillAll (Look::get().panel); }
    void resized() override
    {
        scale = (float) getWidth() / kW;
        content.setBounds (0, 0, kW, contentH()); content.setTransform (AffineTransform::scale (scale));
        zoomPct.setButtonText (String ((int) std::round (scale * 100)) + "%");
        dropper.setBounds (getLocalBounds());
        layout();
    }

private:
    struct Content : public Component
    {
        std::vector<std::pair<String, Rectangle<int>>> sections, labels; Rectangle<int> keyBed;
        void paint (Graphics& g) override
        {
            const auto& L = Look::get();
            tex::paint (g, SPanel, getLocalBounds().toFloat(), 0);
            // the header strip
            tex::paint (g, SHeader, Rectangle<float> (0, 0, (float) getWidth(), 50.0f), 0);
            g.setColour (Colours::black.withAlpha (0.55f)); g.fillRect (0.0f, 50.0f, (float) getWidth(), 1.2f);
            g.setColour (Colours::white.withAlpha (0.07f)); g.fillRect (0.0f, 51.2f, (float) getWidth(), 1.0f);
            g.setColour (Colours::black.withAlpha (0.35f)); g.setFont (uiFont (22.0f, 2)); g.drawText ("OBM-32", 20, 8, 170, 36, Justification::left);
            g.setColour (L.headText); g.drawText ("OBM-32", 20, 7, 170, 36, Justification::left);
            g.setColour (L.headText.withAlpha (0.7f)); g.setFont (uiFont (10.0f, 1));
            g.drawText ("32 VOICES  -  ANALOG CIRCUITS", 180, 18, 260, 16, Justification::left);
            for (auto& s : sections) {
                draw3d::plate (g, SSection, s.second.toFloat(), 6);
                g.setColour (L.text); g.setFont (uiFont (12.0f, 2));
                g.drawText (s.first, s.second.getX() + 16, s.second.getY() + 6, s.second.getWidth() - 32, 14, Justification::left);
            }
            g.setFont (uiFont (10.5f, 2));
            for (auto& l : labels) { g.setColour (l.second.getY() < 50 ? L.headText.withAlpha (0.75f) : L.dim); g.drawFittedText (l.first, l.second, Justification::centred, 2); }
            if (keyBed.getHeight() > 0) {      // the key bed: a dark slot, the case around it
                auto kb = keyBed.toFloat();
                draw3d::plate (g, SHeader, kb.expanded (6, 6), 6, false);
                g.setColour (Colours::black.withAlpha (0.9f)); g.fillRoundedRectangle (kb.expanded (2), 3);
            }
        }
    } content;

    void knob (Knob& k, const String& name, std::vector<Mark> m, const String& id) { k.name = name; k.marks = std::move (m); content.addAndMakeVisible (k); at.slider (k, id); }
    void word (Word& w, const String& id) { content.addAndMakeVisible (w); at.toggle (w, id); }
    // < and >: every factory preset, then yours
    void stepProgram (int d)
    {
        StringArray all; for (auto& e : obpresets::list()) all.add (e.name);
        const auto user = OBProcessor::userPresets(); const int nf = all.size(); all.addArray (user);
        if (all.isEmpty()) return;
        int i = all.indexOf (proc.presetName);
        i = i < 0 ? (d > 0 ? 0 : all.size() - 1) : (i + d + all.size()) % all.size();
        if (i < nf) proc.loadPreset (i); else proc.loadUserPreset (all[i]);
        display.text = proc.presetName; display.repaint();
        if (browser.isVisible()) browser.showCurrent();
    }
    void stageMenu (StageKnob& k, const char* id)
    {
        auto* prm = proc.apvts.getParameter (id); if (prm == nullptr) return;
        const int cur = (int) proc.apvts.getRawParameterValue (id)->load();
        PopupMenu m; m.addSectionHeader (String (id) == "volstage" ? "VOLUME DRIVES" : "AFTER MASTER");
        for (int t = 0; t < obm::kStageTypes; ++t) m.addItem (t + 1, obm::stageName (t), true, t == cur);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&k), [prm] (int r) {
            if (r > 0) { prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->convertTo0to1 ((float) (r - 1))); prm->endChangeGesture(); } });
    }
    void updateConstrainer()
    {
        if (auto* c = getConstrainer()) { c->setFixedAspectRatio ((double) kW / contentH()); c->setSizeLimits (kW * 6 / 10, contentH() * 6 / 10, kW * 2, contentH() * 2); }
    }
    void setKeyboard (bool on)
    {
        kbOpen = on; keysKey.setToggleState (on, dontSendNotification);
        updateConstrainer();
        setSize (getWidth(), (int) std::round (getWidth() * (double) contentH() / kW));
        resized();
    }
    void startEyedropper (std::function<void (Colour)> cb)
    {
        settings.setVisible (false);
        dropper.snap = createComponentSnapshot (getLocalBounds(), true, 1.0f);
        dropper.onPick = [this, cb] (Colour c) { dropper.setVisible (false); showSettings (true); if (cb) cb (c); };
        dropper.onCancel = [this] { dropper.setVisible (false); showSettings (true); };
        dropper.setVisible (true); dropper.toFront (true); dropper.grabKeyboardFocus();
    }

    void layout()
    {
        auto& S = content.sections; S.clear(); auto& Lb = content.labels; Lb.clear();
        const int pad = 10, R = 119, head = 24;
        // header: page keys, presets, capacitors, zoom, settings
        // buttons as wide as their words, all the same height
        auto tw = [] (Button& k) { return (int) GlyphArrangement::getStringWidth (uiFont (12.0f, 2), k.getButtonText()) + 22; };
        int x = 440;
        for (int i = 0; i < 3; ++i) { const int w = tw (pageKey[i]); pageKey[i].setBounds (x, 12, w, 26); x += w + 6; }
        x += 10;
        prevKey.setBounds (x, 12, 28, 26); display.setBounds (x + 31, 8, 230, 34); nextKey.setBounds (x + 264, 12, 28, 26); x += 304;
        keysKey.setBounds (x, 12, tw (keysKey), 26);
        const int sw = tw (settingsKey);
        settingsKey.setBounds (kW - 18 - sw, 12, sw, 26);
        zoomIn.setBounds (settingsKey.getX() - 36, 12, 28, 26); zoomPct.setBounds (zoomIn.getX() - 62, 12, 58, 26); zoomOut.setBounds (zoomPct.getX() - 32, 12, 28, 26);

        const int top = 52;
        Rectangle<int> osc (pad, top, 646, 3 * R + head + 4); S.push_back ({ "OSCILLATORS  -  MIXER", osc });
        const int cw = 114;
        for (int o = 0; o < 3; ++o) {
            const int y = top + head + o * R;
            Knob* ks[4] = { &oRange[o], &oTune[o], &oPw[o], &oLvl[o] };
            for (int i = 0; i < 4; ++i) ks[i]->setBounds (osc.getX() + 4 + i * cw, y, cw, R);
            const int bx = osc.getX() + 4 + 4 * cw + 14;
            Lb.push_back ({ "OSC " + String (o + 1), { bx, y + 6, 156, 14 } });
            oSaw[o].setBounds (bx + 2, y + 26, 46, 22); oTri[o].setBounds (bx + 52, y + 26, 42, 22); oPul[o].setBounds (bx + 98, y + 26, 56, 22);
            if (o == 1) sync.setBounds (bx + 38, y + 58, 80, 22);
            if (o == 2) { o3kb.setBounds (bx + 6, y + 58, 96, 22); o3lo.setBounds (bx + 106, y + 58, 40, 22); }
        }
        Rectangle<int> fl (osc.getRight() + pad, top, kW - osc.getRight() - 2 * pad, 3 * R + head + 4); S.push_back ({ "FILTER  -  CONTOURS", fl });
        const int fw = (fl.getWidth() - 8) / 6;
        auto cell = [&] (int c, int r) { return Rectangle<int> (fl.getX() + 4 + c * fw, top + head + r * R, fw, R); };
        Lb.push_back ({ "MODE", cell (0, 0).withHeight (40).translated (0, 18) });
        mode.setBounds (cell (0, 0).getCentreX() - 42, cell (0, 0).getY() + 44, 84, 24);
        Knob* f1[4] = { &cut, &emph, &contour, &ktrk };
        for (int i = 0; i < 4; ++i) f1[i]->setBounds (cell (i + 1, 0));
        drift.setBounds (cell (5, 0));
        Lb.push_back ({ "FILTER CONTOUR", cell (0, 1).reduced (6, 30) });
        Lb.push_back ({ "LOUDNESS CONTOUR", cell (0, 2).reduced (6, 30) });
        for (int i = 0; i < 4; ++i) { fEnv[i].setBounds (cell (i + 1, 1)); aEnv[i].setBounds (cell (i + 1, 2)); }
        vel.setBounds (cell (5, 1)); vol.setBounds (cell (5, 2));
        // MODULATION and OUTPUT: the MOD MIX source menu under its knob, SPEED next to it
        Rectangle<int> mod (pad, osc.getBottom() + pad, kW - 2 * pad, R + head + 28); S.push_back ({ "MODULATION  -  OUTPUT", mod });
        const int bwid = 96, kwid = (mod.getWidth() - 8 - 3 * bwid) / 8, my = mod.getY() + head - 2;
        int mx = mod.getX() + 4;
        auto kc = [&] (Knob& k) { k.setBounds (mx, my, kwid, R); mx += kwid; };
        auto bc = [&] (Button& a, Button* b) { const int cx = mx + bwid / 2; if (b) { a.setBounds (cx - 45, my + 30, 90, 22); b->setBounds (cx - 45, my + 60, 90, 22); } else a.setBounds (cx - 45, my + 45, 90, 22); mx += bwid; };
        modWave.setBounds (mx + kwid / 2 - 52, my + R + 2, 104, 24);
        kc (modmix); kc (modspeed); kc (modamt); bc (oscmod, &filtmod); kc (glide); bc (glon, nullptr); kc (noise); bc (pink, nullptr); kc (bend); kc (spread); kc (master);
        // EFFECTS
        const int fy = mod.getBottom() + pad, fh = kH - fy - pad, slot = (kW - 2 * pad - 2 * pad) / 14;
        Rectangle<int> fxr[3] = { { pad, fy, slot * 5, fh }, { pad + slot * 5 + pad, fy, slot * 4, fh }, { pad + slot * 9 + 2 * pad, fy, kW - 3 * pad - slot * 9 - pad, fh } };
        S.push_back ({ "CHORUS  -  FLANGER", fxr[0] }); S.push_back ({ "DELAY", fxr[1] }); S.push_back ({ "REVERB", fxr[2] });
        fxOn[0].setBounds (fxr[0].getRight() - 158, fy + 3, 40, 20); fxType.setBounds (fxr[0].getRight() - 112, fy + 3, 104, 20);
        fxOn[1].setBounds (fxr[1].getRight() - 206, fy + 3, 42, 20); dlSync.setBounds (fxr[1].getRight() - 160, fy + 3, 58, 20); dlPing.setBounds (fxr[1].getRight() - 98, fy + 3, 90, 20);
        fxOn[2].setBounds (fxr[2].getRight() - 48, fy + 3, 40, 20); irBox.setBounds (fxr[2].getRight() - 246, fy + 3, 194, 20);
        auto row = [&] (Rectangle<int> r, std::initializer_list<Knob*> ks) {
            const int n = (int) ks.size(), w = (r.getWidth() - 8) / n; int i = 0;
            for (auto* k : ks) k->setBounds (r.getX() + 4 + i++ * w, r.getY() + head, w, r.getHeight() - head - 4);
        };
        row (fxr[0], { &chRate, &chDepth, &chDelay, &chMix });
        row (fxr[0], { &flRate, &flDepth, &flManual, &flFb, &flMix });
        row (fxr[1], { &dlTime, &dlFb, &dlTone, &dlMix }); dlDiv.setBounds (dlTime.getBounds());
        row (fxr[2], { &rvDecay, &rvPre, &rvLow, &rvHigh, &rvMix });
        // one size for the panel knobs, one for the effect knobs
        std::vector<Knob*> all { &cut, &emph, &contour, &ktrk, &noise, &glide, &vel, &modmix, &modspeed, &modamt, &bend, &drift, &vol, &spread, &master };
        for (int o = 0; o < 3; ++o) for (auto* k : { &oRange[o], &oTune[o], &oPw[o], &oLvl[o] }) all.push_back (k);
        for (int i = 0; i < 4; ++i) { all.push_back (&fEnv[i]); all.push_back (&aEnv[i]); }
        equalise (all);
        equalise ({ &chRate, &chDepth, &chDelay, &chMix, &flRate, &flDepth, &flManual, &flFb, &flMix, &dlTime, &dlDiv, &dlFb, &dlTone, &dlMix, &rvDecay, &rvPre, &rvLow, &rvHigh, &rvMix });
        Page* pages[3] = { &zonesPage, &matrixPage, &arpPage };
        for (auto* pg : pages) pg->setBounds (0, 0, kW, kH);
        settings.setBounds (0, 0, kW, kH); browser.setBounds (0, 0, kW, kH);
        // the keyboard, folded out under the panel
        keys.setVisible (kbOpen);
        if (kbOpen) {
            const int kx = 24, kwid = kW - 48;
            keys.setBounds (kx, kH + 6, kwid, kKb - 22);
            content.keyBed = keys.getBounds();
        } else content.keyBed = {};
        vol.tag = obm::stageName ((int) proc.apvts.getRawParameterValue ("volstage")->load());
        master.tag = obm::stageName ((int) proc.apvts.getRawParameterValue ("mststage")->load());
        updateVisibility();
        content.repaint();
    }
    void updateVisibility()
    {
        const bool fl = (int) proc.apvts.getRawParameterValue ("fxmodtype")->load() == 1;
        for (auto* k : { &chRate, &chDepth, &chDelay, &chMix }) k->setVisible (! fl);
        for (auto* k : { &flRate, &flDepth, &flManual, &flFb, &flMix }) k->setVisible (fl);
        const bool sy = proc.apvts.getRawParameterValue ("dlsync")->load() > 0.5f;
        dlDiv.setVisible (sy); dlTime.setVisible (! sy);
        shownFl = fl; shownSync = sy;
    }
    void showPage (int i)
    {
        Page* pages[3] = { &zonesPage, &matrixPage, &arpPage };
        openPage = i;
        for (int k = 0; k < 3; ++k) { pages[k]->setVisible (k == i); pageKey[k].setToggleState (k == i, dontSendNotification); }
        if (i >= 0) { pages[i]->toFront (false); for (int k = 0; k < 3; ++k) pageKey[k].toFront (false); showSettings (false); showBrowser (false); }
    }
    void showSettings (bool on)
    {
        settings.setVisible (on); settingsKey.setToggleState (on, dontSendNotification);
        if (on) { showPage (-1); showBrowser (false); settings.refresh(); settings.toFront (true); settingsKey.toFront (false); }
    }
    void showBrowser (bool on)
    {
        browser.setVisible (on);
        if (on) { showPage (-1); showSettings (false); browser.showCurrent(); browser.toFront (true); for (auto* c : std::initializer_list<Component*> { &display, &prevKey, &nextKey }) c->toFront (false); }
    }
    void repaintAll() { layout(); content.repaint(); for (auto* c : content.getChildren()) c->repaint(); repaint(); }
    void setScale (float s) { s = jlimit (0.6f, 2.0f, std::round (s * 10.0f) / 10.0f); setSize ((int) std::round (kW * s), (int) std::round (contentH() * s)); }
    void timerCallback() override
    {
        const bool fl = (int) proc.apvts.getRawParameterValue ("fxmodtype")->load() == 1, sy = proc.apvts.getRawParameterValue ("dlsync")->load() > 0.5f;
        if (fl != shownFl || sy != shownSync) updateVisibility();
        if (settings.isVisible()) { settings.updateMatch(); settings.updateIr(); }
        if (proc.irSerial.load() != shownIrSerial) refreshIrBox();
        if (proc.lookSerial.load() != shownLook) {          // a preset of yours brought its theme
            shownLook = proc.lookSerial.load();
            if (Look::get().fromLine (proc.pendingLook)) { lnf.refresh(); settings.refresh(); repaintAll(); }
        }
        const String pn = proc.presetName.isEmpty() ? "PRESETS" : proc.presetName;
        if (display.text != pn) { display.text = pn; display.repaint(); if (browser.isVisible()) browser.repaint(); }
        const int vs = (int) proc.apvts.getRawParameterValue ("volstage")->load(), ms = (int) proc.apvts.getRawParameterValue ("mststage")->load();
        if (vs != shownVs || ms != shownMs) { shownVs = vs; shownMs = ms; vol.tag = obm::stageName (vs); master.tag = obm::stageName (ms); vol.repaint(); master.repaint(); }
        if (zonesPage.isVisible()) {
            bool any = false;
            for (int v = 0; v < obm::kVoices; ++v) { const float a = proc.activity[v].load(); if (std::abs (a - zonesPage.lights[v]) > 0.01f) { zonesPage.lights[v] = a; any = true; } }
            int sum = 0; for (int z = 0; z < obm::kZones; ++z) sum = sum * 13 + proc.voiceCount (z);
            if (any || sum != shownCounts) { shownCounts = sum; zonesPage.repaint(); }
        }
    }

    OBProcessor& proc;
    BoxLnF lnf;
    Attach at;
    Word pageKey[3], settingsKey, zoomOut, zoomIn, zoomPct, prevKey, nextKey, keysKey;
    Box mode, modWave, fxType; IrBox irBox; std::unique_ptr<FileChooser> irChooser; int shownIrSerial = -1;
    ProgramDisplay display;
    Knob oRange[3], oTune[3], oPw[3], oLvl[3], noise, cut, emph, contour, ktrk, fEnv[4], aEnv[4], glide, modmix, modspeed, modamt, vel, bend, drift, spread;
    StageKnob vol, master;
    Knob chRate, chDepth, chDelay, chMix, flRate, flDepth, flManual, flFb, flMix, dlTime, dlDiv, dlFb, dlTone, dlMix, rvDecay, rvPre, rvLow, rvHigh, rvMix;
    Word oSaw[3], oTri[3], oPul[3], sync, o3kb, o3lo, pink, glon, oscmod, filtmod, fxOn[3], dlSync, dlPing;
    ZonesPage zonesPage; MatrixPage matrixPage; ArpPage arpPage;
    SettingsPage settings; Browser browser; Keys keys; EyeDropper dropper;
    std::unique_ptr<TooltipWindow> tooltips;
    float scale = 1.0f;
    int openPage = -1, shownCounts = -1, shownVs = -1, shownMs = -1, shownLook = 0; bool kbOpen = false;
    bool shownFl = false, shownSync = false;
};

AudioProcessorEditor* OBProcessor::createEditor() { return new OBEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new OBProcessor(); }
