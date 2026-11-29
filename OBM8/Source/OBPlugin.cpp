// OBM-8: 12-voice analog synth. Minimoog controls, Oberheim Matrix-12 oscillators, 15-mode filter and circuits,
// six MIDI zones (channel, keys, transpose, Rotate / Reassign / Reset / Unison), modulation matrix, arpeggiator,
// chorus / flanger, delay and reverb. Pages for the zones, the matrix and the arpeggiator open over the panel.
#include "OBProcessor.h"
#include "FlexFonts.h"
#include <map>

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
        g.setColour (L.panel.darker (0.3f)); g.fillRoundedRectangle (r, 4);
        g.setColour (L.dim.withAlpha (isMouseOverOrDragging() ? 0.7f : 0.35f)); g.drawRoundedRectangle (r, 4, 1.0f);
        g.setColour (L.text); g.setFont (uiFont (12.0f, 1));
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
        g.setColour (L.panel.darker (0.3f)); g.fillRoundedRectangle (r, 4);
        const float v = (float) getValue() / 100.0f, cx = r.getCentreX(), w = r.getWidth() * 0.5f - 3;
        auto bar = Rectangle<float> (v >= 0 ? cx : cx + v * w, r.getY() + 3, std::abs (v) * w, r.getHeight() - 6);
        g.setColour (L.lit.withAlpha (0.75f)); g.fillRoundedRectangle (bar, 2);
        g.setColour (L.dim.withAlpha (0.5f)); g.drawLine (cx, r.getY() + 1, cx, r.getY() + 4, 1.0f); g.drawLine (cx, r.getBottom() - 4, cx, r.getBottom() - 1, 1.0f);
        g.setColour (L.dim.withAlpha (isMouseOverOrDragging() ? 0.7f : 0.35f)); g.drawRoundedRectangle (r, 4, 1.0f);
        g.setColour (L.text); g.setFont (uiFont (12.0f, 1));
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
        g.setColour (L.panel.brighter (0.05f)); g.fillRoundedRectangle (box.toFloat(), 8);
        g.setColour (L.dim.withAlpha (0.4f)); g.drawRoundedRectangle (box.toFloat(), 8, 1.0f);
        g.setColour (L.text); g.setFont (uiFont (18.0f, 2)); g.drawText (title, box.getX() + 20, box.getY() + 14, 400, 24, Justification::left);
        for (auto& h : heads) { g.setColour (L.section); g.fillRoundedRectangle (h.second.toFloat(), 6); g.setColour (L.text); g.setFont (uiFont (12.0f, 2)); g.drawText (h.first, h.second.getX() + 10, h.second.getY() + 6, h.second.getWidth() - 20, 14, Justification::left); }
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
    explicit ZonesPage (OBProcessor& p) : Page ("ZONES  -  VOICES", 1220, 570), proc (p), at (p.apvts)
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
            pan[v].name = "VOICE " + String (v + 1); pan[v].marks = { { 0.0f, "L" }, { 0.25f, "" }, { 0.5f, "C" }, { 0.75f, "" }, { 1.0f, "R" } };
            addAndMakeVisible (pan[v]); at.slider (pan[v], vid (v, "pan"));
        }
    }
    float lights[obm::kVoices] {};
    void layoutPage() override
    {
        const int x0 = box.getX() + 16, w = box.getWidth() - 32;
        Rectangle<int> zr (x0, box.getY() + 52, w, 236); heads.push_back ({ "ZONES  -  MIDI CHANNEL, KEYS, VOICE ASSIGNMENT, TRANSPOSE", zr });
        const int zw = (w - 16) / obm::kZones;
        for (int z = 0; z < obm::kZones; ++z) {
            const int zx = zr.getX() + 8 + z * zw, y = zr.getY() + 28, cw = zw - 16;
            labels.push_back ({ "ZONE " + String (z + 1), { zx, y, zw, 14 } });
            on[z].setBounds (zx + zw / 2 - 22, y + 18, 44, 20);
            ch[z].setBounds (zx + 8, y + 44, cw, 22);
            lo[z].setBounds (zx + 8, y + 72, (cw - 6) / 2, 22); hi[z].setBounds (zx + 14 + (cw - 6) / 2, y + 72, (cw - 6) / 2, 22);
            as[z].setBounds (zx + 8, y + 100, cw, 22);
            labels.push_back ({ "TRANSPOSE", { zx, y + 128, zw, 12 } });
            tr[z].setBounds (zx + 8, y + 142, cw, 22);
            countArea[z] = { zx, y + 172, zw, 14 };
        }
        Rectangle<int> vr (x0, zr.getBottom() + 10, w, 232); heads.push_back ({ "VOICES  -  ZONE, TRANSPOSE, DETUNE, PAN", vr });
        const int vw = (w - 8) / obm::kVoices;
        for (int v = 0; v < obm::kVoices; ++v) {
            const int vx = vr.getX() + 4 + v * vw;
            vz[v].setBounds (vx + 4, vr.getY() + 28, vw - 8, 22);
            vt[v].setBounds (vx + 4, vr.getY() + 56, vw - 8, 22);
            vd[v].setBounds (vx + 4, vr.getY() + 84, vw - 8, 22);
            pan[v].setBounds (vx, vr.getY() + 110, vw, vr.getHeight() - 112);
            pan[v].led = &lights[v];
        }
        std::vector<Knob*> ks; for (auto& k : pan) ks.push_back (&k); equalise (ks);
        helpArea = { x0, vr.getBottom() + 6, w, 30 };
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
    explicit MatrixPage (OBProcessor& p) : Page ("MODULATION MATRIX", 1220, 566), at (p.apvts)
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
        labels.push_back ({ "LFO 2 WAVE", { top.getX() + 20, top.getY() + 40, 140, 14 } });
        lfoWave.setBounds (top.getX() + 20, top.getY() + 58, 140, 24);
        speed.setBounds (top.getX() + 176, top.getY() + 22, 120, 122);
        labels.push_back ({ "CC A", { top.getX() + 320, top.getY() + 40, 90, 14 } }); ccA.setBounds (top.getX() + 320, top.getY() + 58, 90, 24);
        labels.push_back ({ "CC B", { top.getX() + 430, top.getY() + 40, 90, 14 } }); ccB.setBounds (top.getX() + 430, top.getY() + 58, 90, 24);
        helpArea = { top.getX() + 540, top.getY() + 30, top.getWidth() - 560, 100 };
        Rectangle<int> mr (x0, top.getBottom() + 10, w, box.getBottom() - top.getBottom() - 26); heads.push_back ({ "SLOTS", mr });
        const int colW = (w - 24) / 2;
        for (int c = 0; c < 2; ++c) {
            const int cx = mr.getX() + 12 + c * colW, y = mr.getY() + 28;
            const int ws[4] = { 140, 124, 120, 150 };
            int x = cx + 26; const char* hd[4] = { "SOURCE", "VIA", "AMOUNT", "DESTINATION" };
            for (int i = 0; i < 4; ++i) { labels.push_back ({ hd[i], { x, y, ws[i], 14 } }); x += ws[i] + 8; }
            for (int r = 0; r < 8; ++r) {
                const int s = c * 8 + r, ry = y + 20 + r * 36;
                labels.push_back ({ String (s + 1), { cx, ry + 4, 22, 16 } });
                x = cx + 26;
                src[s].setBounds (x, ry, ws[0], 24); x += ws[0] + 8;
                via[s].setBounds (x, ry, ws[1], 24); x += ws[1] + 8;
                amt[s].setBounds (x, ry, ws[2], 24); x += ws[2] + 8;
                dst[s].setBounds (x, ry, ws[3], 24);
            }
        }
        equalise ({ &speed });
    }
    void paintExtra (Graphics& g) override
    {
        g.setColour (Look::get().dim); g.setFont (uiFont (11.0f, 1));
        g.drawFittedText ("Every slot adds SOURCE x VIA x AMOUNT to its destination. LFO 1 is the MOD MIX wave and SPEED on the panel. "
                          "Breath is CC2, foot CC4, expression CC11; CC A and CC B are any two controllers you choose. "
                          "Chorus, delay and reverb mix follow only the controllers and LFOs.", helpArea, Justification::centredLeft, 4);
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
class OBEditor : public AudioProcessorEditor, private Timer
{
public:
    static constexpr int kW = 1400, kH = 730;
    explicit OBEditor (OBProcessor& p) : AudioProcessorEditor (p), proc (p), at (p.apvts), zonesPage (p), matrixPage (p), arpPage (p)
    {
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
        buildPresetMenu();
        presets.onChange = [this] { const int id = presets.getSelectedId(); if (id > 0) { proc.loadPreset (id - 1); } presets.setSelectedId (0, dontSendNotification); presets.setTextWhenNothingSelected (proc.presetName.isEmpty() ? "PRESETS" : proc.presetName); };
        presets.setTextWhenNothingSelected (proc.presetName.isEmpty() ? "PRESETS" : proc.presetName);
        content.addAndMakeVisible (presets);
        content.addAndMakeVisible (caps); at.box (caps, "caps");
        caps.setTooltip ("The capacitors in the voice outputs, the summing bus and the output stage");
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
        // effects
        fxOn[0].setButtonText ("ON"); fxOn[1].setButtonText ("ON"); fxOn[2].setButtonText ("ON");
        word (fxOn[0], "fxmodon"); word (fxOn[1], "dlon"); word (fxOn[2], "rvon");
        content.addAndMakeVisible (fxType); at.box (fxType, "fxmodtype");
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
        knob (rvDecay, "DECAY", pctProp (rangeOf ("rvdecay"), { 0.3f, 1.f, 3.f, 7.f, 15.f }, f1), "rvdecay");
        knob (rvSize, "SIZE", { { 0.0f, "50" }, { 0.5f, "100" }, { 1.0f, "150" } }, "rvsize");
        knob (rvPre, "PRE-DELAY", { { 0.0f, "0" }, { 0.25f, "50" }, { 0.5f, "100" }, { 0.75f, "150" }, { 1.0f, "200" } }, "rvpre");
        knob (rvDamp, "DAMP", pctProp (rangeOf ("rvdamp"), { 1000, 3000, 6000, 12000, 20000 }, [] (float v) { return String ((int) (v / 1000)) + "k"; }), "rvdamp");
        knob (rvMix, "MIX", pctMarks(), "rvmix");

        addChildComponent (settings);
        settings.onClose = [this] { showSettings (false); };
        settings.onChange = [this] { lnf.refresh(); repaintAll(); };
        tooltips = std::make_unique<TooltipWindow> (this, 700);

        setResizable (true, true);
        if (auto* c = getConstrainer()) { c->setFixedAspectRatio ((double) kW / kH); c->setSizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2); }
        setSize (kW, kH);
        startTimerHz (30);
    }
    ~OBEditor() override { at.clear(); setLookAndFeel (nullptr); }

    void openForShot (int i) { if (i == 3) showSettings (true); else showPage (i); }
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
    struct Content : public Component
    {
        std::vector<std::pair<String, Rectangle<int>>> sections, labels;
        void paint (Graphics& g) override
        {
            const auto& L = Look::get();
            g.fillAll (L.panel);
            g.setColour (L.text); g.setFont (uiFont (30.0f, 2)); g.drawText ("OBM-8", 20, 10, 140, 36, Justification::left);
            g.setColour (L.dim); g.setFont (uiFont (10.5f, 1));
            g.drawText ("12 VOICES  -  OBERHEIM MATRIX-12 CIRCUITS", 152, 22, 300, 14, Justification::left);
            for (auto& s : sections) {
                g.setColour (L.section); g.fillRoundedRectangle (s.second.toFloat(), 6);
                g.setColour (L.text); g.setFont (uiFont (12.0f, 2));
                g.drawText (s.first, s.second.getX() + 10, s.second.getY() + 6, s.second.getWidth() - 20, 14, Justification::left);
            }
            g.setColour (L.dim); g.setFont (uiFont (10.5f, 2));
            for (auto& l : labels) g.drawFittedText (l.first, l.second, Justification::centred, 2);
        }
    } content;

    void knob (Knob& k, const String& name, std::vector<Mark> m, const String& id) { k.name = name; k.marks = std::move (m); content.addAndMakeVisible (k); at.slider (k, id); }
    void word (Word& w, const String& id) { content.addAndMakeVisible (w); at.toggle (w, id); }
    void buildPresetMenu()
    {
        presets.clear (dontSendNotification);
        String cat;
        const auto& all = obpresets::list();
        for (int i = 0; i < (int) all.size(); ++i) {
            if (cat != all[(size_t) i].category) { cat = all[(size_t) i].category; presets.addSectionHeading (cat); }
            presets.addItem (all[(size_t) i].name, i + 1);
        }
    }

    void layout()
    {
        auto& S = content.sections; S.clear(); auto& Lb = content.labels; Lb.clear();
        const int pad = 10, R = 107, head = 24;
        // header: page keys, presets, capacitors, zoom, settings
        int x = 500;
        const int kw[3] = { 64, 70, 44 };
        for (int i = 0; i < 3; ++i) { pageKey[i].setBounds (x, 16, kw[i], 24); x += kw[i] + 6; }
        presets.setBounds (x + 14, 16, 220, 24); x += 244;
        Lb.push_back ({ "CAPS", { x + 4, 21, 40, 14 } }); caps.setBounds (x + 46, 16, 118, 24);
        zoomOut.setBounds (kW - 226, 16, 22, 24); zoomPct.setBounds (kW - 202, 16, 46, 24); zoomIn.setBounds (kW - 154, 16, 22, 24);
        settingsKey.setBounds (kW - 116, 16, 96, 24);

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
        fxOn[1].setBounds (fxr[1].getRight() - 186, fy + 3, 40, 20); dlSync.setBounds (fxr[1].getRight() - 142, fy + 3, 50, 20); dlPing.setBounds (fxr[1].getRight() - 88, fy + 3, 80, 20);
        fxOn[2].setBounds (fxr[2].getRight() - 48, fy + 3, 40, 20);
        auto row = [&] (Rectangle<int> r, std::initializer_list<Knob*> ks) {
            const int n = (int) ks.size(), w = (r.getWidth() - 8) / n; int i = 0;
            for (auto* k : ks) k->setBounds (r.getX() + 4 + i++ * w, r.getY() + head, w, r.getHeight() - head - 4);
        };
        row (fxr[0], { &chRate, &chDepth, &chDelay, &chMix });
        row (fxr[0], { &flRate, &flDepth, &flManual, &flFb, &flMix });
        row (fxr[1], { &dlTime, &dlFb, &dlTone, &dlMix }); dlDiv.setBounds (dlTime.getBounds());
        row (fxr[2], { &rvDecay, &rvSize, &rvPre, &rvDamp, &rvMix });
        // one size for the panel knobs, one for the effect knobs
        std::vector<Knob*> all { &cut, &emph, &contour, &ktrk, &noise, &glide, &vel, &modmix, &modspeed, &modamt, &bend, &drift, &vol, &spread, &master };
        for (int o = 0; o < 3; ++o) for (auto* k : { &oRange[o], &oTune[o], &oPw[o], &oLvl[o] }) all.push_back (k);
        for (int i = 0; i < 4; ++i) { all.push_back (&fEnv[i]); all.push_back (&aEnv[i]); }
        equalise (all);
        equalise ({ &chRate, &chDepth, &chDelay, &chMix, &flRate, &flDepth, &flManual, &flFb, &flMix, &dlTime, &dlDiv, &dlFb, &dlTone, &dlMix, &rvDecay, &rvSize, &rvPre, &rvDamp, &rvMix });
        Page* pages[3] = { &zonesPage, &matrixPage, &arpPage };
        for (auto* pg : pages) pg->setBounds (0, 0, kW, kH);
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
        if (i >= 0) { pages[i]->toFront (false); for (int k = 0; k < 3; ++k) pageKey[k].toFront (false); showSettings (false); }
    }
    void showSettings (bool on) { settings.setVisible (on); settingsKey.setToggleState (on, dontSendNotification); if (on) { showPage (-1); settings.refresh(); settings.toFront (true); } }
    void repaintAll() { layout(); content.repaint(); for (auto* c : content.getChildren()) c->repaint(); repaint(); }
    void setScale (float s) { s = jlimit (0.6f, 2.0f, std::round (s * 10.0f) / 10.0f); setSize ((int) std::round (kW * s), (int) std::round (kH * s)); }
    void timerCallback() override
    {
        const bool fl = (int) proc.apvts.getRawParameterValue ("fxmodtype")->load() == 1, sy = proc.apvts.getRawParameterValue ("dlsync")->load() > 0.5f;
        if (fl != shownFl || sy != shownSync) updateVisibility();
        const String pn = proc.presetName.isEmpty() ? "PRESETS" : proc.presetName;
        if (presets.getTextWhenNothingSelected() != pn) { presets.setTextWhenNothingSelected (pn); presets.repaint(); }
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
    Word pageKey[3], settingsKey, zoomOut, zoomIn, zoomPct;
    Box presets, mode, modWave, caps, fxType;
    Knob oRange[3], oTune[3], oPw[3], oLvl[3], noise, cut, emph, contour, ktrk, fEnv[4], aEnv[4], glide, modmix, modspeed, modamt, vel, vol, bend, drift, spread, master;
    Knob chRate, chDepth, chDelay, chMix, flRate, flDepth, flManual, flFb, flMix, dlTime, dlDiv, dlFb, dlTone, dlMix, rvDecay, rvSize, rvPre, rvDamp, rvMix;
    Word oSaw[3], oTri[3], oPul[3], sync, o3kb, o3lo, pink, glon, oscmod, filtmod, fxOn[3], dlSync, dlPing;
    ZonesPage zonesPage; MatrixPage matrixPage; ArpPage arpPage;
    SettingsPage settings;
    std::unique_ptr<TooltipWindow> tooltips;
    float scale = 1.0f;
    int openPage = -1, shownCounts = -1;
    bool shownFl = false, shownSync = false;
};

AudioProcessorEditor* OBProcessor::createEditor() { return new OBEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new OBProcessor(); }
