// M12: Oberheim Matrix-12 / Xpander voice. VCO, VCF / VCA, FM / LAG, ENV, LFO, RAMP, TRACK and OUTPUT on the panel,
// the 20-page matrix, zones, master settings and the arpeggiator on pages over it, and a preset browser that stays open.
#include "M12Processor.h"
#include "FlexFonts.h"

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
    static File file() { auto d = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("BD Plugins").getChildFile ("M12"); d.createDirectory(); return d.getChildFile ("Look.xml"); }
    void save() const
    {
        XmlElement x ("M12Look"); x.setAttribute ("textScale", textScale);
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
    float range = 100.0f;
    AmtBar() : Slider (Slider::LinearHorizontal, Slider::NoTextBox) { setSliderSnapsToMousePosition (false); setDoubleClickReturnValue (true, 0.0); setMouseDragSensitivity (220); setVelocityBasedMode (false); }
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (L.panel.darker (0.3f)); g.fillRoundedRectangle (r, 4);
        const float v = (float) getValue() / range, cx = r.getCentreX(), w = r.getWidth() * 0.5f - 3;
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
        g.setColour (L.text); g.setFont (uiFont (18.0f, 2)); g.drawText (title, box.getX() + 20, box.getY() + 14, box.getWidth() - 80, 24, Justification::left);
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
    explicit ZonesPage (M12Processor& p) : Page ("ZONES  -  VOICES", 1220, 570), proc (p), at (p.apvts)
    {
        for (int z = 0; z < m12::kZones; ++z) {
            on[z].setButtonText ("ON"); addAndMakeVisible (on[z]); at.toggle (on[z], zid (z, "on"));
            addAndMakeVisible (ch[z]); at.box (ch[z], zid (z, "ch"));
            addAndMakeVisible (as[z]); at.box (as[z], zid (z, "assign"));
            for (auto* d : { &lo[z], &hi[z] }) { d->fmt = [] (int v) { return noteName (v); }; addAndMakeVisible (*d); }
            at.slider (lo[z], zid (z, "lo")); at.slider (hi[z], zid (z, "hi"));
            tr[z].fmt = [] (int v) { return (v > 0 ? "+" : "") + String (v) + " st"; }; addAndMakeVisible (tr[z]); at.slider (tr[z], zid (z, "trans"));
        }
        for (int v = 0; v < m12::kVoices; ++v) {
            addAndMakeVisible (vz[v]); at.box (vz[v], vid (v, "zone"));
            vt[v].fmt = [] (int x) { return (x > 0 ? "+" : "") + String (x) + " st"; }; addAndMakeVisible (vt[v]); at.slider (vt[v], vid (v, "trans"));
            vd[v].fmt = [] (int x) { return (x > 0 ? "+" : "") + String (x) + " ct"; }; addAndMakeVisible (vd[v]); at.slider (vd[v], vid (v, "det"));
            pan[v].name = "VOICE " + String (v + 1); pan[v].marks = { { 0.0f, "L" }, { 0.25f, "" }, { 0.5f, "C" }, { 0.75f, "" }, { 1.0f, "R" } };
            addAndMakeVisible (pan[v]); at.slider (pan[v], vid (v, "pan"));
        }
    }
    float lights[m12::kVoices] {};
    void layoutPage() override
    {
        const int x0 = box.getX() + 16, w = box.getWidth() - 32;
        Rectangle<int> zr (x0, box.getY() + 52, w, 236); heads.push_back ({ "ZONES  -  MIDI CHANNEL, KEYS, VOICE ASSIGNMENT, TRANSPOSE", zr });
        const int zw = (w - 16) / m12::kZones;
        for (int z = 0; z < m12::kZones; ++z) {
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
        const int vw = (w - 8) / m12::kVoices;
        for (int v = 0; v < m12::kVoices; ++v) {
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
        for (int z = 0; z < m12::kZones; ++z) {
            const int c = proc.voiceCount (z);
            g.setColour (c == 0 ? L.lit.withAlpha (0.8f) : L.dim);
            g.drawText (c == 0 ? String ("NO VOICES - SET BELOW") : String (c) + (c == 1 ? " VOICE" : " VOICES"), countArea[z], Justification::centred, false);
        }
        g.setColour (L.dim); g.setFont (uiFont (11.0f, 1));
        g.drawFittedText ("Zones only route MIDI to the voices; all voices play the same sound. For a chord from one key, let several zones cover the same keys "
                          "and channel, each with its own transpose and voices: in ROTATE every new note moves on to the next voices.", helpArea, Justification::centred, 2);
    }
private:
    M12Processor& proc; Attach at;
    Word on[m12::kZones]; Box ch[m12::kZones], as[m12::kZones], vz[m12::kVoices];
    DragBox lo[m12::kZones], hi[m12::kZones], tr[m12::kZones], vt[m12::kVoices], vd[m12::kVoices];
    Knob pan[m12::kVoices];
    Rectangle<int> countArea[m12::kZones], helpArea;
};

//==============================================================================
class ArpPage : public Page
{
public:
    explicit ArpPage (M12Processor& p) : Page ("ARPEGGIATOR", 760, 230), at (p.apvts)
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
// MATRIX: the 20 modulation pages, SOURCE x AMOUNT (Q = quantize) -> DESTINATION
class MatrixPage : public Page
{
public:
    explicit MatrixPage (M12Processor& p) : Page ("MATRIX MODULATION  -  27 SOURCES, 47 DESTINATIONS", 1240, 560), at (p.apvts)
    {
        for (int s = 0; s < m12::kSlots; ++s) {
            const String M = "m" + String (s + 1);
            addAndMakeVisible (src[s]); at.box (src[s], M + "src");
            addAndMakeVisible (dst[s]); at.box (dst[s], M + "dst");
            amt[s].range = 63.0f; addAndMakeVisible (amt[s]); at.slider (amt[s], M + "amt");
            q[s].setButtonText ("Q"); q[s].setTooltip ("Quantize: the modulation moves in whole steps (semitones on VCO and VCF)");
            addAndMakeVisible (q[s]); at.toggle (q[s], M + "q");
        }
    }
    void layoutPage() override
    {
        const int x0 = box.getX() + 16, w = box.getWidth() - 32;
        Rectangle<int> mr (x0, box.getY() + 52, w, box.getHeight() - 68); heads.push_back ({ "MODULATION PAGES  -  ALSO FIXED: KEYBD, LAG, LEV 1, VIB ON VCO 1, VCO 2 AND VCF", mr });
        const int colW = (w - 24) / 2;
        for (int c = 0; c < 2; ++c) {
            const int cx = mr.getX() + 12 + c * colW, y = mr.getY() + 28;
            const int ws[4] = { 150, 150, 34, 180 };
            int x = cx + 28; const char* hd[4] = { "SOURCE", "AMOUNT", "", "DESTINATION" };
            for (int i = 0; i < 4; ++i) { labels.push_back ({ hd[i], { x, y, ws[i], 14 } }); x += ws[i] + 8; }
            for (int r = 0; r < 10; ++r) {
                const int s = c * 10 + r, ry = y + 20 + r * 40;
                labels.push_back ({ String (s + 1), { cx, ry + 5, 24, 16 } });
                x = cx + 28;
                src[s].setBounds (x, ry, ws[0], 26); x += ws[0] + 8;
                amt[s].setBounds (x, ry, ws[1], 26); x += ws[1] + 8;
                q[s].setBounds (x, ry + 2, ws[2], 22); x += ws[2] + 8;
                dst[s].setBounds (x, ry, ws[3], 26);
            }
        }
    }
private:
    Attach at;
    Box src[m12::kSlots], dst[m12::kSlots]; AmtBar amt[m12::kSlots]; Word q[m12::kSlots];
};

//==============================================================================
// MASTER: the master vibrato (VIB), levers and pedals, transpose, timing and oversampling
class MasterPage : public Page
{
public:
    explicit MasterPage (M12Processor& p) : Page ("MASTER", 980, 300), at (p.apvts)
    {
        auto k = [&] (Knob& kn, const String& name, const String& id, std::vector<Mark> m) { kn.name = name; kn.marks = std::move (m); addAndMakeVisible (kn); at.slider (kn, id); };
        k (vibSpd, "SPEED", "vibspd", sixtyThree()); k (vibAmp, "AMP", "vibamp", sixtyThree());
        k (vibLev, "BY LEVER 2", "viblev", { { 0.0f, "-63" }, { 0.25f, "" }, { 0.5f, "0" }, { 0.75f, "" }, { 1.0f, "+63" } });
        k (bend, "BEND RANGE", "bendrng", { { 0.0f, "1" }, { 1.0f / 11, "2" }, { 4.0f / 11, "5" }, { 6.0f / 11, "7" }, { 1.0f, "12" } });
        addAndMakeVisible (vibWave); at.box (vibWave, "vibwav");
        for (auto* d : { &ccLev2, &ccPed1, &ccPed2 }) { d->fmt = [] (int v) { return "CC " + String (v); }; addAndMakeVisible (*d); }
        at.slider (ccLev2, "cclev2"); at.slider (ccPed1, "ccped1"); at.slider (ccPed2, "ccped2");
        transp.fmt = [] (int v) { return (v > 0 ? "+" : "") + String (v) + " st"; }; addAndMakeVisible (transp); at.slider (transp, "transp");
        addAndMakeVisible (timing); at.box (timing, "ctlrate"); addAndMakeVisible (quality); at.box (quality, "quality");
        timing.setTooltip ("HARDWARE: the voice processor's 10 ms update with its RC smoothing, as on the Matrix-12. FAST: 1 ms.");
        quality.setTooltip ("Voices run at 4x (best) or 2x (lighter on the CPU) the host rate");
    }
    void layoutPage() override
    {
        const int y = box.getY() + 52, h = box.getHeight() - 68;
        Rectangle<int> a (box.getX() + 16, y, 470, h), b (a.getRight() + 10, y, box.getRight() - 16 - a.getRight() - 10, h);
        heads.push_back ({ "VIB  -  MASTER VIBRATO", a }); heads.push_back ({ "LEVERS, PEDALS, TUNING", b });
        labels.push_back ({ "WAVE", { a.getX() + 10, a.getY() + 40, 110, 14 } }); vibWave.setBounds (a.getX() + 10, a.getY() + 58, 110, 24);
        const int kw = (a.getWidth() - 140) / 3;
        Knob* ks[3] = { &vibSpd, &vibAmp, &vibLev };
        for (int i = 0; i < 3; ++i) ks[i]->setBounds (a.getX() + 130 + i * kw, a.getY() + 24, kw, h - 28);
        bend.setBounds (b.getX() + 6, b.getY() + 24, 110, h - 28);
        const int bx = b.getX() + 130, cw = 104;
        const char* hd[4] = { "LEVER 2", "PEDAL 1", "PEDAL 2", "TRANSPOSE" }; DragBox* db[4] = { &ccLev2, &ccPed1, &ccPed2, &transp };
        for (int i = 0; i < 4; ++i) { labels.push_back ({ hd[i], { bx + i * cw, b.getY() + 40, cw - 8, 14 } }); db[i]->setBounds (bx + i * cw, b.getY() + 58, cw - 8, 24); }
        labels.push_back ({ "CONTROL TIMING", { bx, b.getY() + 120, 200, 14 } }); timing.setBounds (bx, b.getY() + 138, 200, 24);
        labels.push_back ({ "OVERSAMPLING", { bx + 216, b.getY() + 120, 120, 14 } }); quality.setBounds (bx + 216, b.getY() + 138, 120, 24);
        labels.push_back ({ "LEVER 1 = PITCH BEND, PRESS = AFTERTOUCH", { bx, b.getY() + 180, 400, 14 } });
        equalise ({ &vibSpd, &vibAmp, &vibLev, &bend });
    }
    static std::vector<Mark> sixtyThree() { return { { 0.0f, "0" }, { 0.25f, "" }, { 0.5f, "31" }, { 0.75f, "" }, { 1.0f, "63" } }; }
private:
    Attach at; Knob vibSpd, vibAmp, vibLev, bend; Box vibWave, timing, quality; DragBox ccLev2, ccPed1, ccPed2, transp;
};

//==============================================================================
// the preset browser: stays open beside the panel while you play; click a sound to load it
// The preset browser: banks on the left, the whole bank on the right as a grid of names (no scrolling).
// Click a name to load it - the browser stays open; the header's < > step through presets.
class Browser : public Component
{
public:
    std::function<void()> onClose, onImport;
    explicit Browser (M12Processor& p) : proc (p)
    {
        addAndMakeVisible (close); close.onClick = [this] { if (onClose) onClose(); };
        importKey.setButtonText ("IMPORT .SYX"); addAndMakeVisible (importKey); importKey.onClick = [this] { if (onImport) onImport(); };
        saveKey.setButtonText ("SAVE"); addAndMakeVisible (saveKey); saveKey.onClick = [this] { askSave(); };
        delKey.setButtonText ("DELETE"); addAndMakeVisible (delKey); delKey.onClick = [this] { askDelete(); };
        pgPrev.setButtonText ("<"); pgNext.setButtonText (">");
        for (auto* w : { &pgPrev, &pgNext }) addChildComponent (w);
        pgPrev.onClick = [this] { page = std::max (0, page - 1); repaint(); updateKeys(); };
        pgNext.onClick = [this] { page = std::min (pages() - 1, page + 1); repaint(); updateKeys(); };
        rebuild();
    }
    void rebuild()
    {
        cats.clear();
        for (auto& e : proc.library) if (! cats.contains (e.category)) cats.add (e.category);
        if (! cats.contains ("USER")) cats.add ("USER");
        selCat = jlimit (0, cats.size() - 1, selCat);
        refill(); repaint(); updateKeys();
    }
    void showCurrent()
    {
        if (proc.current >= 0 && proc.current < (int) proc.library.size()) {
            const int c = cats.indexOf (proc.library[(size_t) proc.current].category);
            if (c >= 0 && c != selCat) { selCat = c; refill(); }
            const int k = items.indexOf (proc.current); if (k >= 0 && perPage() > 0) page = k / perPage();
        }
        repaint(); updateKeys();
    }
    void paint (Graphics& g) override
    {
        const auto& L = Look::get();
        g.setColour (L.panel.brighter (0.05f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8);
        g.setColour (L.dim.withAlpha (0.4f)); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8, 1.0f);
        g.setColour (L.text); g.setFont (uiFont (16.0f, 2)); g.drawText ("PRESETS", 16, 12, 200, 24, Justification::left);
        // banks
        g.setColour (L.section); g.fillRoundedRectangle (catArea().toFloat(), 6);
        for (int c = 0; c < cats.size(); ++c) {
            const auto r = catRect (c); const bool on = c == selCat, hv = c == hoverCat;
            if (on) { g.setColour (L.lit.withAlpha (0.10f)); g.fillRoundedRectangle (r.toFloat().reduced (2, 1), 4); }
            String t = cats[c]; if (t.startsWith ("IMPORTED: ")) t = t.substring (10);
            const int n = count (cats[c]);
            g.setColour (on ? L.lit : (hv ? L.text : L.text.withAlpha (0.75f))); g.setFont (uiFont (12.5f, on ? 2 : 1));
            g.drawText (t, r.reduced (10, 0).withTrimmedRight (34), Justification::centredLeft, true);
            g.setColour (L.dim); g.setFont (uiFont (11.0f, 1)); g.drawText (String (n), r.reduced (10, 0), Justification::centredRight, false);
        }
        // the bank
        const auto ga = gridArea(); const int pp = perPage(), first = page * pp;
        for (int k = first; k < std::min ((int) items.size(), first + pp); ++k) {
            const auto r = cellRect (k - first); const int idx = items[k];
            const bool cur = idx == proc.current, hv = k == hoverItem;
            if (cur) { g.setColour (L.lit.withAlpha (0.13f)); g.fillRoundedRectangle (r.toFloat().reduced (2, 1), 4); }
            else if (hv) { g.setColour (L.text.withAlpha (0.06f)); g.fillRoundedRectangle (r.toFloat().reduced (2, 1), 4); }
            g.setColour (L.dim); g.setFont (uiFont (11.0f, 1)); const int num = proc.library[(size_t) idx].number; g.drawText (String (num >= 0 ? num : k).paddedLeft ('0', 2), r.withWidth (30).withTrimmedLeft (6), Justification::centredLeft, false);
            g.setColour (cur ? L.lit : L.text); g.setFont (uiFont (13.0f, cur ? 2 : 1));
            g.drawText (proc.library[(size_t) idx].name, r.withTrimmedLeft (34).withTrimmedRight (4), Justification::centredLeft, true);
        }
        if (items.isEmpty()) {
            g.setColour (L.dim); g.setFont (uiFont (13.0f, 1));
            g.drawText (cats[selCat] == "USER" ? "No saved presets yet. Press SAVE to store the current sound with all its settings." : "Empty", ga.withHeight (40), Justification::centred, true);
        }
        if (pages() > 1) { g.setColour (L.dim); g.setFont (uiFont (12.0f, 1)); g.drawText ("PAGE " + String (page + 1) + " / " + String (pages()), pgArea(), Justification::centred, false); }
    }
    void resized() override
    {
        close.setBounds (getWidth() - 40, 10, 28, 28);
        const int y = getHeight() - 34;
        int x = 16;
        for (auto* w : { &saveKey, &delKey, &importKey }) { const int ww = (int) uiFont (12.0f, 2).getStringWidthFloat (w->getButtonText()) + 22; w->setBounds (x, y, ww, 24); x += ww + 8; }
        const auto pa = pgArea(); pgPrev.setBounds (pa.getX() - 28, pa.getY(), 24, pa.getHeight()); pgNext.setBounds (pa.getRight() + 4, pa.getY(), 24, pa.getHeight());
        page = jlimit (0, std::max (0, pages() - 1), page); updateKeys();
    }
    void mouseMove (const MouseEvent& e) override { setHover (e.getPosition()); }
    void mouseExit (const MouseEvent&) override { hoverCat = hoverItem = -1; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        const auto pt = e.getPosition();
        for (int c = 0; c < cats.size(); ++c) if (catRect (c).contains (pt)) { selCat = c; page = 0; refill(); repaint(); updateKeys(); return; }
        const int k = itemAt (pt);
        if (k >= 0) { proc.loadEntry (items[k]); repaint(); updateKeys(); }
    }
private:
    Rectangle<int> catArea() const { return { 12, 46, 210, getHeight() - 92 }; }
    Rectangle<int> catRect (int c) const { return { 12, 50 + c * 26, 210, 26 }; }
    Rectangle<int> gridArea() const { return { 234, 46, getWidth() - 246, getHeight() - 92 }; }
    Rectangle<int> pgArea() const { return { getWidth() - 160, getHeight() - 34, 110, 24 }; }
    int cols() const { return std::max (1, gridArea().getWidth() / 200); }
    int rowsPer() const { return std::max (1, gridArea().getHeight() / 24); }
    int perPage() const { return cols() * rowsPer(); }
    int pages() const { return std::max (1, (items.size() + perPage() - 1) / perPage()); }
    Rectangle<int> cellRect (int k) const    // column by column, like a printed patch list
    {
        const auto ga = gridArea(); const int rp = rowsPer(), cw = ga.getWidth() / cols();
        return { ga.getX() + (k / rp) * cw, ga.getY() + (k % rp) * 24, cw, 24 };
    }
    int itemAt (Point<int> pt) const
    {
        const int pp = perPage(), first = page * pp;
        for (int k = first; k < std::min ((int) items.size(), first + pp); ++k) if (cellRect (k - first).contains (pt)) return k;
        return -1;
    }
    void setHover (Point<int> pt)
    {
        int hc = -1; for (int c = 0; c < cats.size(); ++c) if (catRect (c).contains (pt)) hc = c;
        const int hi = itemAt (pt);
        if (hc != hoverCat || hi != hoverItem) { hoverCat = hc; hoverItem = hi; repaint(); }
    }
    int count (const String& cat) const { int n = 0; for (auto& e : proc.library) if (e.category == cat) ++n; return n; }
    void refill() { items.clear(); for (int i = 0; i < (int) proc.library.size(); ++i) if (proc.library[(size_t) i].category == cats[selCat]) items.add (i); }
    void updateKeys()
    {
        const bool multi = pages() > 1; pgPrev.setVisible (multi); pgNext.setVisible (multi);
        delKey.setEnabled (proc.current >= 0 && proc.current < (int) proc.library.size() && proc.library[(size_t) proc.current].category == "USER");
        delKey.setAlpha (delKey.isEnabled() ? 1.0f : 0.35f);
    }
    void askSave()
    {
        auto* w = new AlertWindow ("SAVE PRESET", "The sound is saved with all its settings: voice, matrix, master, output, effects, arpeggiator, zones and voices.", MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", proc.currentName.isEmpty() ? String ("NEW SOUND") : proc.currentName, "NAME");
        w->addButton ("SAVE", 1, KeyPress (KeyPress::returnKey)); w->addButton ("CANCEL", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([this, w] (int r) {
            if (r == 1) { proc.savePreset (w->getTextEditorContents ("name")); rebuild(); selCat = cats.indexOf ("USER"); refill(); showCurrent(); }
        }), true);
    }
    void askDelete()
    {
        const int i = proc.current; if (i < 0 || i >= (int) proc.library.size() || proc.library[(size_t) i].category != "USER") return;
        auto* w = new AlertWindow ("DELETE PRESET", "Delete " + proc.library[(size_t) i].name + "?", MessageBoxIconType::NoIcon, this);
        w->addButton ("DELETE", 1); w->addButton ("CANCEL", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([this, i] (int r) { if (r == 1) { proc.deletePreset (i); rebuild(); } }), true);
    }
    M12Processor& proc; CloseX close; Word importKey, saveKey, delKey, pgPrev, pgNext;
    StringArray cats; Array<int> items; int selCat = 0, page = 0, hoverCat = -1, hoverItem = -1;
};

//==============================================================================
// the OUTPUT knob: right-click chooses the character of the output stage
class OutKnob : public Knob
{
public:
    std::function<void()> onMenu;
    void mouseDown (const MouseEvent& e) override { if (e.mods.isPopupMenu()) { if (onMenu) onMenu(); return; } Knob::mouseDown (e); }
};

//==============================================================================
class M12Editor : public AudioProcessorEditor, private Timer
{
public:
    static constexpr int kW = 1400, kH = 776;
    explicit M12Editor (M12Processor& p) : AudioProcessorEditor (p), proc (p), at (p.apvts), sel (p.apvts),
                                           zonesPage (p), matrixPage (p), masterPage (p), arpPage (p), browser (p)
    {
        setLookAndFeel (&lnf);
        addAndMakeVisible (content);
        const char* pk[4] = { "MATRIX", "ZONES", "MASTER", "ARP" };
        Page* pages[4] = { &matrixPage, &zonesPage, &masterPage, &arpPage };
        for (int i = 0; i < 4; ++i) {
            pageKey[i].setButtonText (pk[i]); content.addAndMakeVisible (pageKey[i]);
            pageKey[i].onClick = [this, i] { showPage (openPage == i ? -1 : i); };
            content.addChildComponent (*pages[i]); pages[i]->onClose = [this] { showPage (-1); };
        }
        prev.setButtonText ("<"); next.setButtonText (">"); browseKey.setButtonText ("BROWSE");
        for (auto* b : { &prev, &next, &browseKey }) content.addAndMakeVisible (*b);
        prev.onClick = [this] { step (-1); }; next.onClick = [this] { step (1); };
        browseKey.onClick = [this] { showBrowser (! browser.isVisible()); };
        content.addAndMakeVisible (nameBox); nameBox.onClick = [this] { showBrowser (! browser.isVisible()); };
        content.addChildComponent (browser);
        browser.onClose = [this] { showBrowser (false); };
        browser.onImport = [this] { importSyx(); };
        proc.onLibraryChanged = [this] { browser.rebuild(); };
        settingsKey.setButtonText ("SETTINGS"); settingsKey.onClick = [this] { showSettings (! settings.isVisible()); };
        content.addAndMakeVisible (settingsKey);
        for (auto* b : { &zoomOut, &zoomIn, &zoomPct }) content.addAndMakeVisible (*b);
        zoomOut.setButtonText ("-"); zoomIn.setButtonText ("+");
        zoomOut.onClick = [this] { setScale (scale - 0.1f); }; zoomIn.onClick = [this] { setScale (scale + 0.1f); };
        zoomPct.onClick = [this] { PopupMenu m; for (int pc : { 70, 80, 90, 100, 110, 125, 150, 175, 200 }) m.addItem (pc, String (pc) + "%", true, (int) std::round (scale * 100) == pc);
                                   m.showMenuAsync (PopupMenu::Options().withTargetComponent (&zoomPct), [this] (int r) { if (r > 0) setScale (r / 100.0f); }); };

        // VCOs
        for (int o = 0; o < 2; ++o) {
            const String O = "o" + String (o + 1);
            knob (vFreq[o], "FREQ", sixtyThree(), O + "frq"); knob (vDet[o], "DETUNE", { { 0.0f, "-31" }, { 0.25f, "" }, { 0.5f, "0" }, { 0.75f, "" }, { 1.0f, "+31" } }, O + "det");
            knob (vPw[o], "PULSE WIDTH", sixtyThree(), O + "pw"); knob (vVol[o], "VOLUME", sixtyThree(), O + "vol");
            const char* wn[3] = { "TRI", "SAW", "PULSE" }; const char* wi[3] = { "tri", "saw", "pul" };
            for (int i = 0; i < 3; ++i) { vWave[o][i].setButtonText (wn[i]); word (vWave[o][i], O + wi[i]); }
            const char* mn[4] = { "KEYBD", "LAG", "LEV 1", "VIB" }; const char* mi[4] = { "kb", "lag", "lev", "vib" };
            for (int i = 0; i < 4; ++i) { vMod[o][i].setButtonText (mn[i]); word (vMod[o][i], O + mi[i]); }
        }
        noise.setButtonText ("NOISE"); word (noise, "o2noi"); sync.setButtonText ("SYNC"); word (sync, "o2syn");
        sync.setTooltip ("VCO 2 synced to VCO 1"); noise.setTooltip ("VCO 2 replaced by the noise generator");
        // VCF / VCA
        knob (fFreq, "FREQ", { { 0.0f, "0" }, { 0.25f, "" }, { 0.5f, "63" }, { 0.75f, "" }, { 1.0f, "127" } }, "ffrq"); knob (fRes, "RESONANCE", sixtyThree(), "fres");
        knob (vca1, "VCA 1", sixtyThree(), "vca1"); knob (vca2, "VCA 2", sixtyThree(), "vca2");
        content.addAndMakeVisible (fMode); at.box (fMode, "fmode");
        const char* fm[4] = { "KEYBD", "LAG", "LEV 1", "VIB" }; const char* fi[4] = { "fkb", "flag", "flev", "fvib" };
        for (int i = 0; i < 4; ++i) { fMod[i].setButtonText (fm[i]); word (fMod[i], fi[i]); }
        // FM / LAG
        knob (fmAmt, "FM AMOUNT", sixtyThree(), "fmamt"); knob (lagRate, "LAG RATE", sixtyThree(), "lagrt");
        content.addAndMakeVisible (fmDst); at.box (fmDst, "fmdst"); content.addAndMakeVisible (lagIn); at.box (lagIn, "lagin");
        lagLeg.setButtonText ("LEGATO"); lagExp.setButtonText ("EXPO"); lagEq.setButtonText ("EQUAL TIME");
        word (lagLeg, "lagleg"); word (lagExp, "lagexp"); word (lagEq, "lageq");
        // ENV, LFO, RAMP, TRACK: one set of controls, the number keys choose which one
        const char* en[6] = { "DELAY", "ATTACK", "DECAY", "SUSTAIN", "RELEASE", "AMP" };
        for (int i = 0; i < 6; ++i) { eK[i].name = en[i]; eK[i].marks = sixtyThree(); content.addAndMakeVisible (eK[i]); }
        const char* ef[6] = { "RESET", "MULTI", "GATED", "DADR", "FREE RUN", "LFO TRIG" };
        for (int i = 0; i < 6; ++i) { eF[i].setButtonText (ef[i]); content.addAndMakeVisible (eF[i]); eF[i].setClickingTogglesState (true); }
        content.addAndMakeVisible (eLfs);
        const char* ln[3] = { "SPEED", "AMP", "RETRIG POINT" };
        for (int i = 0; i < 3; ++i) { lK[i].name = ln[i]; lK[i].marks = sixtyThree(); content.addAndMakeVisible (lK[i]); }
        for (auto* b : { &lWave, &lRtm, &lSmp, &lLag }) content.addAndMakeVisible (*b);
        rK.name = "RATE"; rK.marks = sixtyThree(); content.addAndMakeVisible (rK);
        const char* rf[3] = { "MULTI", "GATED", "LFO TRIG" };
        for (int i = 0; i < 3; ++i) { rF[i].setButtonText (rf[i]); content.addAndMakeVisible (rF[i]); rF[i].setClickingTogglesState (true); }
        content.addAndMakeVisible (rLfs);
        content.addAndMakeVisible (tIn);
        for (int i = 0; i < 5; ++i) { tK[i].name = "POINT " + String (i + 1); tK[i].marks = sixtyThree(); content.addAndMakeVisible (tK[i]); }
        const int counts[4] = { 5, 5, 4, 3 };
        for (int s = 0; s < 4; ++s) for (int i = 0; i < counts[s]; ++i) {
            selKey[s][i].setButtonText (String (i + 1)); content.addAndMakeVisible (selKey[s][i]);
            selKey[s][i].onClick = [this, s, i] { selected[s] = i; attachSelected(); };
        }
        // OUTPUT
        knob (outDrv, "OUTPUT", { { 0.0f, "0" }, { 0.2f, "2" }, { 0.4f, "4" }, { 0.6f, "6" }, { 0.8f, "8" }, { 1.0f, "10" } }, "outdrv");
        outDrv.setTooltip ("Drive into the output stage. Right-click for its character.");
        outDrv.onMenu = [this] {
            PopupMenu m; const int cur = (int) proc.P ("outchar");
            m.addSectionHeader ("OUTPUT CHARACTER");
            for (int i = 0; i < outChars().size(); ++i) m.addItem (i + 1, outChars()[i], true, i == cur);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (&outDrv), [this] (int r) {
                if (r > 0) if (auto* q = proc.apvts.getParameter ("outchar")) { q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 ((float) (r - 1))); q->endChangeGesture(); } });
        };
        knob (spread, "SPREAD", zeroTen(), "spread"); spread.setTooltip ("Spreads the voices left and right, on top of each voice's own pan");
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
        attachSelected();
        setResizable (true, true);
        if (auto* c = getConstrainer()) { c->setFixedAspectRatio ((double) kW / kH); c->setSizeLimits (kW * 5 / 10, kH * 5 / 10, kW * 2, kH * 2); }
        setSize (kW, kH);
        timerCallback();
        startTimerHz (30);
    }
    ~M12Editor() override { proc.onLibraryChanged = nullptr; sel.clear(); at.clear(); setLookAndFeel (nullptr); }

    void openForShot (int i) { if (i == 5) showSettings (true); else if (i == 4) showBrowser (true); else showPage (i); }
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
        String outChar;
        Rectangle<int> outCharArea;
        void paint (Graphics& g) override
        {
            const auto& L = Look::get();
            g.fillAll (L.panel);
            g.setColour (L.text); g.setFont (uiFont (30.0f, 2)); g.drawText ("M12", 20, 10, 90, 36, Justification::left);
            g.setColour (L.dim); g.setFont (uiFont (10.5f, 1));
            g.drawText ("OBERHEIM MATRIX-12 / XPANDER VOICE", 92, 22, 260, 14, Justification::left);
            for (auto& s : sections) {
                g.setColour (L.section); g.fillRoundedRectangle (s.second.toFloat(), 6);
                g.setColour (L.text); g.setFont (uiFont (12.0f, 2));
                g.drawText (s.first, s.second.getX() + 10, s.second.getY() + 6, s.second.getWidth() - 20, 14, Justification::left);
            }
            g.setColour (L.dim); g.setFont (uiFont (10.5f, 2));
            for (auto& l : labels) g.drawFittedText (l.first, l.second, Justification::centred, 2);
            g.setColour (L.lit.withAlpha (0.85f)); g.setFont (uiFont (10.5f, 2));
            g.drawFittedText (outChar, outCharArea, Justification::centred, 1);
        }
    } content;

    struct NameBox : public Component
    {
        std::function<void()> onClick; String text, cat;
        void paint (Graphics& g) override
        {
            const auto& L = Look::get(); auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (L.panel.darker (0.35f)); g.fillRoundedRectangle (r, 4);
            g.setColour (L.dim.withAlpha (isMouseOver() ? 0.7f : 0.35f)); g.drawRoundedRectangle (r, 4, 1.0f);
            g.setColour (L.dim); g.setFont (uiFont (9.5f, 2)); g.drawText (cat, r.reduced (10, 0), Justification::centredRight, false);
            g.setColour (L.lit); g.setFont (uiFont (14.0f, 2)); g.drawText (text, r.reduced (10, 0), Justification::centredLeft, false);
        }
        void mouseUp (const MouseEvent&) override { if (onClick) onClick(); }
        void mouseEnter (const MouseEvent&) override { repaint(); } void mouseExit (const MouseEvent&) override { repaint(); }
    } nameBox;

    static std::vector<Mark> sixtyThree() { return { { 0.0f, "0" }, { 0.25f, "" }, { 0.5f, "31" }, { 0.75f, "" }, { 1.0f, "63" } }; }
    void knob (Knob& k, const String& name, std::vector<Mark> m, const String& id) { k.name = name; k.marks = std::move (m); content.addAndMakeVisible (k); at.slider (k, id); }
    void word (Word& w, const String& id) { content.addAndMakeVisible (w); at.toggle (w, id); }

    // the ENV / LFO / RAMP / TRACK controls follow the chosen number
    void attachSelected()
    {
        sel.clear();
        const String E = "e" + String (selected[0] + 1), L = "l" + String (selected[1] + 1), R = "r" + String (selected[2] + 1), T = "t" + String (selected[3] + 1);
        const char* ek[6] = { "del", "att", "dec", "sus", "rel", "amp" };
        for (int i = 0; i < 6; ++i) sel.slider (eK[i], E + ek[i]);
        const char* efl[6] = { "rst", "mul", "gat", "dadr", "free", "lft" };
        for (int i = 0; i < 6; ++i) sel.toggle (eF[i], E + efl[i]);
        sel.box (eLfs, E + "lfs");
        const char* lk[3] = { "spd", "amp", "rtp" };
        for (int i = 0; i < 3; ++i) sel.slider (lK[i], L + lk[i]);
        sel.box (lWave, L + "wav"); sel.box (lRtm, L + "rtm"); sel.box (lSmp, L + "smp"); sel.box (lLag, L + "lag");
        sel.slider (rK, R + "rt");
        const char* rfl[3] = { "mul", "gat", "lft" };
        for (int i = 0; i < 3; ++i) sel.toggle (rF[i], R + rfl[i]);
        sel.box (rLfs, R + "lfs");
        sel.box (tIn, T + "in");
        for (int i = 0; i < 5; ++i) sel.slider (tK[i], T + "p" + String (i + 1));
        const int counts[4] = { 5, 5, 4, 3 };
        for (int s = 0; s < 4; ++s) for (int i = 0; i < counts[s]; ++i) selKey[s][i].setToggleState (i == selected[s], dontSendNotification);
        content.repaint();
    }

    void layout()
    {
        auto& S = content.sections; S.clear(); auto& Lb = content.labels; Lb.clear();
        const int pad = 10, R = 107, head = 24, rowH = R + head + 4;
        // header
        prev.setBounds (300, 16, 24, 24); nameBox.setBounds (328, 16, 300, 24); next.setBounds (632, 16, 24, 24); browseKey.setBounds (662, 16, 74, 24);
        int x = 770; const int kw[4] = { 70, 62, 70, 44 };
        for (int i = 0; i < 4; ++i) { pageKey[i].setBounds (x, 16, kw[i], 24); x += kw[i] + 6; }
        zoomOut.setBounds (kW - 226, 16, 22, 24); zoomPct.setBounds (kW - 202, 16, 46, 24); zoomIn.setBounds (kW - 154, 16, 22, 24);
        settingsKey.setBounds (kW - 116, 16, 96, 24);
        const int half = (kW - 3 * pad) / 2, xL = pad, xR = pad * 2 + half;
        auto kcell = [&] (Rectangle<int> sec, int i, int cw) { return Rectangle<int> (sec.getX() + 4 + i * cw, sec.getY() + head - 2, cw, R); };
        // row 1: the VCOs
        int y = 52;
        for (int o = 0; o < 2; ++o) {
            Rectangle<int> sec (o == 0 ? xL : xR, y, half, rowH); S.push_back ({ "VCO " + String (o + 1), sec });
            Knob* ks[4] = { &vFreq[o], &vDet[o], &vPw[o], &vVol[o] };
            for (int i = 0; i < 4; ++i) ks[i]->setBounds (kcell (sec, i, 112));
            const int bx = sec.getX() + 4 + 4 * 112 + 10, bw = sec.getRight() - bx - 8;
            const int n = o == 1 ? 5 : 3, ww = bw / n;
            for (int i = 0; i < 3; ++i) vWave[o][i].setBounds (bx + i * ww, y + 34, ww - 4, 22);
            if (o == 1) { noise.setBounds (bx + 3 * ww, y + 34, ww - 4, 22); sync.setBounds (bx + 4 * ww, y + 34, ww - 4, 22); }
            Lb.push_back ({ "WAVE", { bx, y + 20, bw, 12 } }); Lb.push_back ({ "FIXED MODULATION", { bx, y + 70, bw, 12 } });
            for (int i = 0; i < 4; ++i) vMod[o][i].setBounds (bx + i * (bw / 4), y + 84, bw / 4 - 4, 22);
        }
        // row 2: VCF / VCA and FM / LAG
        y += rowH + pad;
        {
            Rectangle<int> sec (xL, y, half, rowH); S.push_back ({ "VCF  -  VCA", sec });
            Knob* ks[4] = { &fFreq, &fRes, &vca1, &vca2 };
            for (int i = 0; i < 4; ++i) ks[i]->setBounds (kcell (sec, i, 112));
            const int bx = sec.getX() + 4 + 4 * 112 + 10, bw = sec.getRight() - bx - 8;
            Lb.push_back ({ "MODE", { bx, y + 20, bw, 12 } }); fMode.setBounds (bx + 10, y + 34, bw - 20, 24);
            Lb.push_back ({ "FIXED MODULATION", { bx, y + 70, bw, 12 } });
            for (int i = 0; i < 4; ++i) fMod[i].setBounds (bx + i * (bw / 4), y + 84, bw / 4 - 4, 22);
            Rectangle<int> s2 (xR, y, half, rowH); S.push_back ({ "FM  -  LAG", s2 });
            fmAmt.setBounds (kcell (s2, 0, 112));
            Lb.push_back ({ "FM TO", { s2.getX() + 120, y + 40, 120, 12 } }); fmDst.setBounds (s2.getX() + 120, y + 56, 120, 24);
            lagRate.setBounds (kcell (s2, 0, 112).withX (s2.getX() + 258));
            const int lx = s2.getX() + 378;
            Lb.push_back ({ "LAG INPUT", { lx, y + 20, 140, 12 } }); lagIn.setBounds (lx, y + 34, 140, 24);
            lagLeg.setBounds (lx, y + 84, 80, 22); lagExp.setBounds (lx + 84, y + 84, 60, 22); lagEq.setBounds (lx + 150, y + 84, 110, 22);
        }
        // row 3: ENV and LFO
        y += rowH + pad;
        {
            Rectangle<int> sec (xL, y, half, rowH); S.push_back ({ "ENV", sec });
            for (int i = 0; i < 5; ++i) selKey[0][i].setBounds (sec.getX() + 50 + i * 28, y + 3, 24, 20);
            const int cw = 92;
            for (int i = 0; i < 6; ++i) eK[i].setBounds (kcell (sec, i, cw));
            const int bx = sec.getX() + 4 + 6 * cw + 8, bw = sec.getRight() - bx - 6;
            for (int i = 0; i < 6; ++i) eF[i].setBounds (bx + (i % 2) * (bw / 2), y + 8 + (i / 2) * 24, bw / 2 - 2, 20);
            eLfs.setBounds (bx + 4, y + 84, bw - 8, 24);
            Rectangle<int> s2 (xR, y, half, rowH); S.push_back ({ "LFO", s2 });
            for (int i = 0; i < 5; ++i) selKey[1][i].setBounds (s2.getX() + 50 + i * 28, y + 3, 24, 20);
            for (int i = 0; i < 3; ++i) lK[i].setBounds (kcell (s2, i, 112));
            const int lx = s2.getX() + 4 + 3 * 112 + 12, lw = (s2.getRight() - lx - 10) / 2;
            Lb.push_back ({ "WAVE", { lx, y + 20, lw - 8, 12 } }); lWave.setBounds (lx, y + 34, lw - 8, 24);
            Lb.push_back ({ "RETRIGGER", { lx + lw, y + 20, lw - 8, 12 } }); lRtm.setBounds (lx + lw, y + 34, lw - 8, 24);
            Lb.push_back ({ "SAMPLE INPUT", { lx, y + 70, lw - 8, 12 } }); lSmp.setBounds (lx, y + 84, lw - 8, 24);
            Lb.push_back ({ "LAG", { lx + lw, y + 70, lw - 8, 12 } }); lLag.setBounds (lx + lw, y + 84, lw - 8, 24);
        }
        // row 4: RAMP, TRACK, OUTPUT
        y += rowH + pad;
        {
            Rectangle<int> rs (xL, y, 330, rowH); S.push_back ({ "RAMP", rs });
            for (int i = 0; i < 4; ++i) selKey[2][i].setBounds (rs.getX() + 60 + i * 28, y + 3, 24, 20);
            rK.setBounds (kcell (rs, 0, 112));
            const int bx = rs.getX() + 124, bw = rs.getRight() - bx - 8;
            for (int i = 0; i < 3; ++i) rF[i].setBounds (bx, y + 26 + i * 24, bw, 20);
            rLfs.setBounds (bx + 4, y + 100, bw - 8, 24);
            Rectangle<int> ts (rs.getRight() + pad, y, 640, rowH); S.push_back ({ "TRACK", ts });
            for (int i = 0; i < 3; ++i) selKey[3][i].setBounds (ts.getX() + 64 + i * 28, y + 3, 24, 20);
            Lb.push_back ({ "INPUT", { ts.getX() + 10, y + 40, 120, 12 } }); tIn.setBounds (ts.getX() + 10, y + 56, 120, 24);
            for (int i = 0; i < 5; ++i) tK[i].setBounds (ts.getX() + 140 + i * 98, y + head - 2, 98, R);
            Rectangle<int> os (ts.getRight() + pad, y, kW - pad - ts.getRight() - pad, rowH); S.push_back ({ "OUTPUT", os });
            const int ow = (os.getWidth() - 8) / 3;
            outDrv.setBounds (os.getX() + 4, y + head - 2, ow, R - 6); spread.setBounds (os.getX() + 4 + ow, y + head - 2, ow, R); master.setBounds (os.getX() + 4 + 2 * ow, y + head - 2, ow, R);
            content.outCharArea = { os.getX() + 4, y + rowH - 16, ow, 13 };
        }
        // row 5: effects
        y += rowH + pad;
        {
            const int fh = kH - y - pad, slot = (kW - 4 * pad) / 14;
            Rectangle<int> fxr[3] = { { pad, y, slot * 5, fh }, { pad + slot * 5 + pad, y, slot * 4, fh }, { pad + slot * 9 + 2 * pad, y, kW - 3 * pad - slot * 9 - pad, fh } };
            S.push_back ({ "CHORUS  -  FLANGER", fxr[0] }); S.push_back ({ "DELAY", fxr[1] }); S.push_back ({ "REVERB", fxr[2] });
            fxOn[0].setBounds (fxr[0].getRight() - 158, y + 3, 40, 20); fxType.setBounds (fxr[0].getRight() - 112, y + 3, 104, 20);
            fxOn[1].setBounds (fxr[1].getRight() - 186, y + 3, 40, 20); dlSync.setBounds (fxr[1].getRight() - 142, y + 3, 50, 20); dlPing.setBounds (fxr[1].getRight() - 88, y + 3, 80, 20);
            fxOn[2].setBounds (fxr[2].getRight() - 48, y + 3, 40, 20);
            auto row = [&] (Rectangle<int> r, std::initializer_list<Knob*> ks) {
                const int n = (int) ks.size(), w = (r.getWidth() - 8) / n; int i = 0;
                for (auto* k : ks) k->setBounds (r.getX() + 4 + i++ * w, r.getY() + head - 2, w, r.getHeight() - head);
            };
            row (fxr[0], { &chRate, &chDepth, &chDelay, &chMix }); row (fxr[0], { &flRate, &flDepth, &flManual, &flFb, &flMix });
            row (fxr[1], { &dlTime, &dlFb, &dlTone, &dlMix }); dlDiv.setBounds (dlTime.getBounds());
            row (fxr[2], { &rvDecay, &rvSize, &rvPre, &rvDamp, &rvMix });
        }
        // one knob size for the synth, one for the effects
        std::vector<Knob*> all { &fFreq, &fRes, &vca1, &vca2, &fmAmt, &lagRate, &rK, &outDrv, &spread, &master };
        for (int o = 0; o < 2; ++o) for (auto* k : { &vFreq[o], &vDet[o], &vPw[o], &vVol[o] }) all.push_back (k);
        for (auto& k : eK) all.push_back (&k); for (auto& k : lK) all.push_back (&k); for (auto& k : tK) all.push_back (&k);
        equalise (all);
        equalise ({ &chRate, &chDepth, &chDelay, &chMix, &flRate, &flDepth, &flManual, &flFb, &flMix, &dlTime, &dlDiv, &dlFb, &dlTone, &dlMix, &rvDecay, &rvSize, &rvPre, &rvDamp, &rvMix });
        Page* pages[4] = { &zonesPage, &matrixPage, &masterPage, &arpPage };
        for (auto* pg : pages) pg->setBounds (0, 0, kW, kH);
        browser.setBounds (10, 50, kW - 20, kH - 60);
        updateVisibility();
        content.repaint();
    }
    void updateVisibility()
    {
        const bool fl = (int) proc.P ("fxmodtype") == 1, sy = proc.P ("dlsync") > 0.5f;
        for (auto* k : { &chRate, &chDepth, &chDelay, &chMix }) k->setVisible (! fl);
        for (auto* k : { &flRate, &flDepth, &flManual, &flFb, &flMix }) k->setVisible (fl);
        dlDiv.setVisible (sy); dlTime.setVisible (! sy);
        shownFl = fl; shownSync = sy;
    }
    void step (int d)
    {
        const int n = (int) proc.library.size(); if (n == 0) return;
        int i = proc.current < 0 ? (d > 0 ? 0 : n - 1) : (proc.current + d + n) % n;
        proc.loadEntry (i); browser.showCurrent();
    }
    void importSyx()
    {
        chooser = std::make_unique<FileChooser> ("Import Matrix-12 / Xpander patches", File::getSpecialLocation (File::userDocumentsDirectory), "*.syx;*.SYX");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems, [this] (const FileChooser& fc) {
            int total = 0; for (auto& f : fc.getResults()) total += proc.importFile (f);
            if (total == 0 && fc.getResults().size() > 0)
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::NoIcon, "M12", "No Matrix-12 / Xpander single patches were found in that file.");
            browser.rebuild();
        });
    }
    void showBrowser (bool on) { browser.setVisible (on); browseKey.setToggleState (on, dontSendNotification); if (on) { browser.toFront (false); browser.showCurrent(); } }
    void showPage (int i)
    {
        Page* pages[4] = { &matrixPage, &zonesPage, &masterPage, &arpPage };
        openPage = i;
        for (int k = 0; k < 4; ++k) { pages[k]->setVisible (k == i); pageKey[k].setToggleState (k == i, dontSendNotification); }
        if (i >= 0) { pages[i]->toFront (false); for (auto& k : pageKey) k.toFront (false); showSettings (false); }
    }
    void showSettings (bool on) { settings.setVisible (on); settingsKey.setToggleState (on, dontSendNotification); if (on) { showPage (-1); settings.refresh(); settings.toFront (true); } }
    void repaintAll() { layout(); content.repaint(); for (auto* c : content.getChildren()) c->repaint(); repaint(); }
    void setScale (float s) { s = jlimit (0.5f, 2.0f, std::round (s * 10.0f) / 10.0f); setSize ((int) std::round (kW * s), (int) std::round (kH * s)); }
    void timerCallback() override
    {
        const bool fl = (int) proc.P ("fxmodtype") == 1, sy = proc.P ("dlsync") > 0.5f;
        if (fl != shownFl || sy != shownSync) updateVisibility();
        const String nm = proc.currentName.isEmpty() ? "BASIC PATCH" : proc.currentName;
        const String cat = proc.current >= 0 && proc.current < (int) proc.library.size() ? proc.library[(size_t) proc.current].category : String();
        if (nameBox.text != nm || nameBox.cat != cat) { nameBox.text = nm; nameBox.cat = cat; nameBox.repaint(); if (browser.isVisible()) browser.showCurrent(); }
        const String oc = outChars()[jlimit (0, outChars().size() - 1, (int) proc.P ("outchar"))];
        if (content.outChar != oc) { content.outChar = oc; content.repaint (content.outCharArea); }
        if (zonesPage.isVisible()) {
            bool any = false;
            for (int v = 0; v < m12::kVoices; ++v) { const float a = proc.activity[v].load(); if (std::abs (a - zonesPage.lights[v]) > 0.01f) { zonesPage.lights[v] = a; any = true; } }
            int sum = 0; for (int z = 0; z < m12::kZones; ++z) sum = sum * 13 + proc.voiceCount (z);
            if (any || sum != shownCounts) { shownCounts = sum; zonesPage.repaint(); }
        }
    }

    M12Processor& proc;
    BoxLnF lnf;
    Attach at, sel;
    Word pageKey[4], settingsKey, zoomOut, zoomIn, zoomPct, prev, next, browseKey;
    Knob vFreq[2], vDet[2], vPw[2], vVol[2], fFreq, fRes, vca1, vca2, fmAmt, lagRate, eK[6], lK[3], rK, tK[5], spread, master;
    OutKnob outDrv;
    Word vWave[2][3], vMod[2][4], noise, sync, fMod[4], lagLeg, lagExp, lagEq, eF[6], rF[3], selKey[4][5];
    Box fMode, fmDst, lagIn, eLfs, lWave, lRtm, lSmp, lLag, rLfs, tIn, fxType;
    Knob chRate, chDepth, chDelay, chMix, flRate, flDepth, flManual, flFb, flMix, dlTime, dlDiv, dlFb, dlTone, dlMix, rvDecay, rvSize, rvPre, rvDamp, rvMix;
    Word fxOn[3], dlSync, dlPing;
    ZonesPage zonesPage; MatrixPage matrixPage; MasterPage masterPage; ArpPage arpPage;
    Browser browser;
    SettingsPage settings;
    std::unique_ptr<TooltipWindow> tooltips;
    std::unique_ptr<FileChooser> chooser;
    float scale = 1.0f;
    int openPage = -1, shownCounts = -1, selected[4] {};
    bool shownFl = false, shownSync = false;
};

AudioProcessorEditor* M12Processor::createEditor() { return new M12Editor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new M12Processor(); }
