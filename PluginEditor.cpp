#include "PluginEditor.h"
#include "BinaryData.h"   // logo.png (juce_add_binary_data in CMakeLists.txt)

using namespace juce;

namespace
{
    constexpr float kArcStart = -MathConstants<float>::pi * 0.75f;
    constexpr float kArcSpan  =  MathConstants<float>::pi * 1.5f;

    Point<float> onCircle (Point<float> c, float r, float a) { return { c.x + r * std::sin (a), c.y - r * std::cos (a) }; }

    void arc (Graphics& g, Point<float> c, float r, float from, float to, float thick, Colour col)
    {
        if (to - from < 0.002f) return;
        Path p;
        p.addCentredArc (c.x, c.y, r, r, 0.0f, kArcStart + from * kArcSpan, kArcStart + to * kArcSpan, true);
        g.setColour (col);
        g.strokePath (p, PathStrokeType (thick, PathStrokeType::curved, PathStrokeType::rounded));
    }

    double nowMs() { return Time::getMillisecondCounterHiRes(); }

    RangedAudioParameter* findParam (HarmonizerProcessor& p, const String& id)
    {
        return p.apvts.getParameter (id);
    }

    void setPlain (RangedAudioParameter* p, float plain)
    {
        if (p == nullptr) return;
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
        p->endChangeGesture();
    }

    float plainOf (RangedAudioParameter* p) { return p != nullptr ? p->convertFrom0to1 (p->getValue()) : 0.0f; }

    String noteName (int n) { return n < 0 ? String ("-") : MidiMessage::getMidiNoteName (n, true, true, 3); }

    void text (Graphics& g, const String& s, Rectangle<int> r, const Font& f, Colour c, Justification j = Justification::centredLeft)
    {
        g.setFont (f); g.setColour (c); g.drawFittedText (s, r, j, 1, 0.85f);
    }

    void para (Graphics& g, const String& s, Rectangle<int> r, const Font& f, Colour c)
    {
        g.setFont (f); g.setColour (c); g.drawFittedText (s, r, Justification::topLeft, 4, 1.0f);
    }

    // ---- v3.0 knob parts ---------------------------------------------------
    // the value as a clean arc around the knob
    void drawTicks (Graphics& g, Point<float> c, float r0, float r1, float pos, Colour on, Colour off, float)
    {
        const float r = 0.5f * (r0 + r1), th = jmax (2.5f, (r1 - r0) * 0.6f);
        arc (g, c, r, 0.0f, 1.0f, th, off.withMultipliedAlpha (0.55f));
        arc (g, c, r, 0.0f, jlimit (0.0f, 1.0f, pos), th, on);
    }

    // flat dark cap with one clear pointer
    void drawBody (Graphics& g, Point<float> c, float R, float pos, bool dimmed, bool learning, bool pointer = true)
    {
        if (R < 2.0f) return;
        g.setGradientFill (ColourGradient (Colour (0xff3b3530), c.x, c.y - R, Colour (0xff26211e), c.x, c.y + R, false));
        g.fillEllipse (c.x - R, c.y - R, R * 2.0f, R * 2.0f);
        g.setColour (learning ? Theme::orange : Colour (0xff4b443d));
        g.drawEllipse (c.x - R + 0.5f, c.y - R + 0.5f, R * 2.0f - 1.0f, R * 2.0f - 1.0f, learning ? 2.0f : 1.0f);
        if (! pointer) return;
        const float a = kArcStart + jlimit (0.0f, 1.0f, pos) * kArcSpan;
        Path p; p.startNewSubPath (onCircle (c, R * 0.42f, a)); p.lineTo (onCircle (c, R * 0.8f, a));
        g.setColour (dimmed ? Theme::mute : Theme::text);
        g.strokePath (p, PathStrokeType (jmax (2.0f, R * 0.1f), PathStrokeType::curved, PathStrokeType::rounded));
    }

    // the G logo as a white mask: brightness of logo.png = alpha. part 0 = all, 1 = round part, 2 = arm
    // (the arm is cut at u .505-.812, v .497-.622, its pivot sits at .505 / .522, same as in the design)
    Image logoMask (int size, int part)
    {
        auto src = ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);
        if (! src.isValid() || size < 8) return {};
        Image grey = src.rescaled (size, size, Graphics::highResamplingQuality);
        Image out (Image::ARGB, size, size, true);
        Image::BitmapData s (grey, Image::BitmapData::readOnly);
        Image::BitmapData d (out, Image::BitmapData::writeOnly);
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
            {
                const float u = (float) x / (float) size, v = (float) y / (float) size;
                const bool arm = u > 0.505f && u < 0.812f && v > 0.497f && v < 0.622f;
                if ((part == 1 && arm) || (part == 2 && ! arm)) continue;
                const Colour c = s.getPixelColour (x, y);
                const int a = jmax (c.getRed(), c.getGreen(), c.getBlue()) * c.getAlpha() / 255;
                if (a > 0) d.setPixelColour (x, y, Colour ((uint8) 255, (uint8) 255, (uint8) 255, (uint8) a));
            }
        return out;
    }

    Image tinted (const Image& mask, Colour c)
    {
        if (! mask.isValid()) return {};
        Image o (Image::ARGB, mask.getWidth(), mask.getHeight(), true);
        Graphics g (o);
        g.setColour (c);
        g.drawImageAt (mask, 0, 0, true);
        return o;
    }

    // lit version: a soft blurred halo under the glowing shape
    Image glowing (const Image& mask)
    {
        if (! mask.isValid()) return {};
        const Image sharp = tinted (mask, Colour (0xffa8622a));
        Image halo (Image::ARGB, mask.getWidth(), mask.getHeight(), true);
        ImageConvolutionKernel k (11);
        k.createGaussianBlur (3.5f);
        k.applyToImage (halo, sharp, halo.getBounds());
        Image o (Image::ARGB, mask.getWidth(), mask.getHeight(), true);
        Graphics g (o);
        g.drawImageAt (halo, 0, 0);
        g.drawImageAt (halo, 0, 0);
        g.drawImageAt (tinted (mask, Theme::accent), 0, 0);
        return o;
    }
}

//==============================================================================
Font Theme::sans (float size, bool bold)
{
    return Font (FontOptions (bold ? "Segoe UI Semibold" : "Segoe UI", size, Font::plain));
}
Font Theme::mono (float size, bool bold)
{
    return Font (FontOptions (bold ? "Segoe UI Semibold" : "Segoe UI", size + 1.0f, Font::plain));
}
void Theme::label (Graphics& g, const String& caps, Rectangle<int> r, Colour c, Justification j)
{
    auto f = sans (11.0f);
    f.setExtraKerningFactor (0.08f);
    g.setFont (f); g.setColour (c); g.drawText (caps, r, j, true);
}
void Theme::panel (Graphics& g, Rectangle<int> r, float radius, Colour c)
{
    const float rad = jmin (radius, 12.0f);
    g.setColour (c); g.fillRoundedRectangle (r.toFloat(), rad);
    g.setColour (Theme::line); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), rad, 1.0f);
}

HarmLookAndFeel::HarmLookAndFeel()
{
    setColour (ComboBox::backgroundColourId, Theme::card2);
    setColour (ComboBox::textColourId, Theme::text);
    setColour (ComboBox::outlineColourId, Theme::edge);
    setColour (ComboBox::arrowColourId, Theme::dim);
    setColour (PopupMenu::backgroundColourId, Theme::card2);
    setColour (PopupMenu::textColourId, Theme::text);
    setColour (PopupMenu::highlightedBackgroundColourId, Theme::accent);
    setColour (PopupMenu::highlightedTextColourId, Theme::bg);
    setColour (TextButton::buttonColourId, Theme::card2);
    setColour (TextButton::textColourOffId, Theme::soft);
    setColour (TextButton::textColourOnId, Theme::bg);
    setColour (TextEditor::backgroundColourId, Theme::hub);
    setColour (TextEditor::textColourId, Theme::text);
    setColour (TextEditor::highlightColourId, Theme::accent.withAlpha (0.35f));
    setColour (TextEditor::outlineColourId, Theme::edge);
    setColour (TextEditor::focusedOutlineColourId, Theme::accent);
    setColour (CaretComponent::caretColourId, Theme::accent);
}

void HarmLookAndFeel::fillTextEditorBackground (Graphics& g, int w, int h, TextEditor&)
{
    g.setColour (Theme::hub); g.fillRoundedRectangle (Rectangle<float> (0, 0, (float) w, (float) h), 8.0f);
}

void HarmLookAndFeel::drawTextEditorOutline (Graphics& g, int w, int h, TextEditor& t)
{
    g.setColour (t.hasKeyboardFocus (true) ? Theme::accent : Theme::edge);
    g.drawRoundedRectangle (Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f), 8.0f, 1.0f);
}

//==============================================================================
PresetDialog::PresetDialog()
{
    setWantsKeyboardFocus (true);
    name.setFont (Theme::sans (16.0f));
    name.setIndents (12, 10);
    name.setInputRestrictions (60);
    name.onReturnKey = [this] { ok(); };
    name.onEscapeKey = [this] { close(); };
    okButton.setColour (TextButton::buttonColourId, Theme::accent);
    okButton.setColour (TextButton::textColourOffId, Theme::bg);
    okButton.onClick = [this] { ok(); };
    cancelButton.onClick = [this] { close(); };
    addChildComponent (name);
    addAndMakeVisible (okButton);
    addAndMakeVisible (cancelButton);
    setVisible (false);
}

void PresetDialog::askName (const String& suggestion, std::function<void (const String&)> onSave)
{
    title = "SAVE PRESET"; message = "Saved in Documents / Glizzarine Presets. Your setup (input, gate, latency, MIDI out) is not part of a preset.";
    asking = true; nameFn = std::move (onSave); okFn = nullptr;
    okButton.setButtonText ("Save");
    name.setVisible (true);
    name.setText (suggestion, false);
    name.selectAll();
    setVisible (true); toFront (true);
    resized();
    name.grabKeyboardFocus();
}

void PresetDialog::askConfirm (const String& t, const String& m, const String& okText, std::function<void()> onOk)
{
    title = t; message = m; asking = false; okFn = std::move (onOk); nameFn = nullptr;
    okButton.setButtonText (okText);
    name.setVisible (false);
    setVisible (true); toFront (true);
    resized();
    grabKeyboardFocus();
}

void PresetDialog::ok()
{
    if (asking)
    {
        const auto n = name.getText().trim();
        if (n.isEmpty()) return;
        auto fn = nameFn; close(); if (fn) fn (n);
    }
    else { auto fn = okFn; close(); if (fn) fn(); }
}

bool PresetDialog::keyPressed (const KeyPress& k)
{
    if (k == KeyPress::escapeKey) { close(); return true; }
    if (k == KeyPress::returnKey) { ok(); return true; }
    return false;
}

void PresetDialog::resized()
{
    card = Rectangle<int> (460, asking ? 214 : 176).withCentre (getLocalBounds().getCentre());
    auto r = card.reduced (26, 22);
    r.removeFromTop (16 + 10 + 36);
    if (asking) { name.setBounds (r.removeFromTop (42)); r.removeFromTop (16); }
    auto b = r.removeFromBottom (40);
    okButton.setBounds (b.removeFromRight (120));
    b.removeFromRight (10);
    cancelButton.setBounds (b.removeFromRight (110));
}

void PresetDialog::paint (Graphics& g)
{
    g.fillAll (Colours::black.withAlpha (0.6f));
    Theme::panel (g, card, 20.0f, Theme::card2);
    g.setColour (Theme::edge); g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 12.0f, 1.0f);
    auto r = card.reduced (26, 22);
    Theme::label (g, title, r.removeFromTop (16), Theme::accent);
    r.removeFromTop (10);
    para (g, message, r.removeFromTop (36), Theme::sans (13.0f), Theme::soft);
}

void HarmLookAndFeel::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox&)
{
    auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (Theme::card2); g.fillRoundedRectangle (r, 9.0f);
    g.setColour (Theme::edge); g.drawRoundedRectangle (r, 9.0f, 1.0f);
    Path p; const float cx = (float) w - 18.0f, cy = (float) h * 0.5f;
    p.startNewSubPath (cx - 4, cy - 2); p.lineTo (cx, cy + 2); p.lineTo (cx + 4, cy - 2);
    g.setColour (Theme::dim); g.strokePath (p, PathStrokeType (1.6f));
}

void HarmLookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    if (b.findColour (TextButton::buttonColourId) == Theme::accent)   // the one main action
    {
        g.setColour (down ? Theme::accent.darker (0.2f) : (over ? Theme::accent.brighter (0.15f) : Theme::accent));
        g.fillRoundedRectangle (r, 9.0f);
        return;
    }
    g.setColour (down ? Theme::accent.withAlpha (0.25f) : (over ? Theme::edge : Theme::card2));
    g.fillRoundedRectangle (r, 9.0f);
    g.setColour (Theme::edge); g.drawRoundedRectangle (r, 9.0f, 1.0f);
}

//==============================================================================
AnimKnob::AnimKnob (HarmonizerProcessor& p, const String& paramId, const String& n, Style s, const String& h)
    : proc (p), id (paramId), name (n), help (h), style (s)
{
    param = findParam (p, id);
    setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    setRotaryParameters (kArcStart + MathConstants<float>::twoPi, kArcStart + kArcSpan + MathConstants<float>::twoPi, true);
    setMouseDragSensitivity (220);
    setVelocityModeParameters (0.6, 1, 0.08, true, ModifierKeys::shiftModifier);
    if (param != nullptr)
        attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.apvts, id, *this);
    if (param != nullptr) setDoubleClickReturnValue (true, (double) param->convertFrom0to1 (param->getDefaultValue()));
    disp = (float) valueToProportionOfLength (getValue());
    trailFrom = disp;
    first = false;
    // shown in the help line at the bottom while the mouse is over the knob
    getProperties().set ("help", n + ": " + (h.isNotEmpty() ? h + ".   " : String())
                                 + "Drag up / down, double-click = default, right-click = MIDI learn.");
}

String AnimKnob::valueText (RangedAudioParameter* p)
{
    if (p == nullptr) return {};
    if (auto* f = dynamic_cast<AudioParameterFloat*> (p))
    {
        const float v = f->get();
        const auto& r = f->range;
        const String lab = f->getLabel();
        if (r.interval >= 1.0f) return f->getCurrentValueAsText();
        if (f->paramID == "chord_glide" && v < 0.005f) return "Off";
        if (r.start >= 0.0f && r.end <= 2.0f && lab.isEmpty()) return String (roundToInt (v * 100.0f)) + " %";
        if (r.start == -1.0f && r.end == 1.0f) return (v > 0.005f ? "+" : "") + String (v, 2);
        if (lab == "Hz" && v >= 19500.0f) return "open";
        if (lab == "Hz" && v >= 1000.0f) return String (v / 1000.0f, 1) + " kHz";
        if (std::abs (v) >= 100.0f) return String (roundToInt (v)) + (lab.isEmpty() ? "" : " " + lab);
        if (lab == "dB") return (v > 0.05f ? "+" : "") + String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB";
        return String (v, std::abs (v) < 10.0f ? 2 : 1) + (lab.isEmpty() ? "" : " " + lab);
    }
    if (auto* c = dynamic_cast<AudioParameterChoice*> (p)) return c->getCurrentChoiceName();
    if (auto* b = dynamic_cast<AudioParameterBool*> (p)) return b->get() ? "On" : "Off";
    return p->getCurrentValueAsText();
}

void AnimKnob::valueChanged()
{
    if (first) return;
    if (trailAlpha < 0.03f) trailFrom = disp;
    trailAlpha = 0.28f;
    activeUntil = nowMs() + 1100.0;
}

void AnimKnob::tick (float dt)
{
    const float target = (float) valueToProportionOfLength (getValue());
    bool changed = false;
    if (std::abs (target - disp) > 0.0004f || std::abs (velo) > 0.001f)
    {
        // soft spring with a tiny overshoot: the knob glides instead of jumping
        const float k = 320.0f, c = 23.0f;
        const float steps = jlimit (1.0f, 8.0f, std::ceil (dt / 0.004f));
        const float h = dt / steps;
        for (int i = 0; i < (int) steps; ++i) { velo += (k * (target - disp) - c * velo) * h; disp += velo * h; }
        if (std::abs (target - disp) < 0.0004f && std::abs (velo) < 0.001f) { disp = target; velo = 0.0f; }
        changed = true;
    }
    if (trailAlpha > 0.0f) { trailAlpha = jmax (0.0f, trailAlpha - dt * 0.28f / 0.9f); changed = true; }
    const bool active = nowMs() < activeUntil;
    const float gT = active ? 1.0f : 0.0f;
    if (std::abs (glow - gT) > 0.001f) { glow += (gT - glow) * jmin (1.0f, dt * (active ? 14.0f : 4.0f)); changed = true; }
    const float bT = active ? 1.0f : 0.0f;
    if (std::abs (bubble - bT) > 0.001f) { bubble += (bT - bubble) * jmin (1.0f, dt * (active ? 18.0f : 6.0f)); changed = true; }
    const bool learning = param != nullptr && proc.ccLearningIndex() == param->getParameterIndex();
    if (learning) changed = true;
    if (changed) repaint();
}

void AnimKnob::drawKnob (Graphics& g, Point<float> c, float r, float th)
{
    // v2.6 classic knob: tick ring (lit up to the value), dark body, brass cap, pointer line
    const bool learning = param != nullptr && proc.ccLearningIndex() == param->getParameterIndex();
    const float pos = jlimit (0.0f, 1.0f, disp);
    const Colour onCol = dimmed ? Theme::mute.brighter (0.3f) : Theme::accent.interpolatedWith (Theme::wireLit, glow * 0.7f);
    drawTicks (g, c, r - th * 0.3f, r + th * 0.9f, pos, onCol, Theme::mute.withAlpha (0.75f), jmax (1.4f, th * 0.42f));
    if (trailAlpha > 0.004f && ! dimmed)
        arc (g, c, r + th * 1.5f, jmin (trailFrom, disp), jmax (trailFrom, disp), 1.6f, Theme::wireLit.withAlpha (trailAlpha));
    drawBody (g, c, r - th * 1.3f, disp, dimmed, learning);
}

void AnimKnob::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    const String val = valueText (param);

    if (style == Big)
    {
        const float top = 20.0f, textH = 38.0f;
        const float d = jmax (24.0f, jmin (b.getWidth() - 12.0f, b.getHeight() - top - textH));
        const Point<float> c (b.getCentreX(), top + d * 0.5f);
        drawKnob (g, c, d * 0.42f, jmax (3.0f, d * 0.075f));
        const int ty = (int) (top + d + 2);
        text (g, name, { 0, ty, getWidth(), 18 }, Theme::sans (14.0f), dimmed ? Theme::mute : Theme::text, Justification::centred);
        text (g, caption.isNotEmpty() ? caption + "  " + val : val, { 0, ty + 18, getWidth(), 16 }, Theme::mono (11.5f),
              Theme::dim, Justification::centred);
        if (bubble > 0.01f && ! dimmed)
        {
            const auto f = Theme::mono (12.5f, true);
            String s = name + " " + val;
            if (GlyphArrangement::getStringWidth (f, s) + 18.0f > b.getWidth()) s = val;   // narrow knob: just the number
            const float w = GlyphArrangement::getStringWidth (f, s) + 18.0f;
            auto r = Rectangle<float> (w, 22.0f).withCentre ({ b.getCentreX(), 12.0f + (1.0f - bubble) * 6.0f });
            g.setColour (Theme::accent.withAlpha (bubble)); g.fillRoundedRectangle (r, 7.0f);
            g.setFont (f); g.setColour (Theme::bg.withAlpha (bubble)); g.drawText (s, r, Justification::centred);
        }
    }
    else if (style == Inline)
    {
        const float d = jmin (b.getHeight() - 8.0f, 58.0f);
        const Point<float> c (8.0f + d * 0.5f, b.getCentreY());
        drawKnob (g, c, d * 0.42f, jmax (3.0f, d * 0.09f));
        const int tx = (int) (d + 18.0f), tw = getWidth() - tx - 4;
        const int lines = help.isNotEmpty() ? 3 : 2;
        int ty = (int) b.getCentreY() - lines * 9;
        text (g, name, { tx, ty, tw, 18 }, Theme::sans (14.0f), dimmed ? Theme::mute : Theme::text);
        text (g, bubble > 0.01f ? val : val, { tx, ty + 18, tw, 16 }, Theme::mono (12.0f), glow > 0.5f && ! dimmed ? Theme::accent : Theme::dim);
        if (help.isNotEmpty()) text (g, help, { tx, ty + 35, tw, 16 }, Theme::sans (12.0f), Theme::dim);
    }
    else // Ring: the big blend control on the vocoder tab
    {
        const float d = jmin (b.getWidth(), b.getHeight());
        const Point<float> c = b.getCentre();
        const float r = d * 0.5f - 10.0f;
        arc (g, c, r, 0.0f, 1.0f, 10.0f, Colour (0xff2a231d));
        if (trailAlpha > 0.004f) arc (g, c, r, jmin (trailFrom, disp), jmax (trailFrom, disp), 10.0f, Theme::accent.withAlpha (trailAlpha));
        arc (g, c, r, 0.0f, disp, 18.0f, Theme::accent.withAlpha (0.18f));
        arc (g, c, r, 0.0f, disp, 10.0f, Theme::accent);
        const float hubR = r - 18.0f;
        g.setColour (Theme::card2); g.fillEllipse (c.x - hubR, c.y - hubR, hubR * 2, hubR * 2);
        g.setColour (Colour (0xff3d342b)); g.drawEllipse (c.x - hubR, c.y - hubR, hubR * 2, hubR * 2, 1.0f);
        const float v = plainOf (param);
        const int cx = (int) c.x, cy = (int) c.y;
        Theme::label (g, "HARMONIZER " + String (roundToInt ((1.0f - v) * 100.0f)) + " %", { cx - 90, cy - 44, 180, 16 }, Theme::dim, Justification::centred);
        text (g, String (roundToInt (v * 100.0f)) + " %", { cx - 90, cy - 24, 180, 46 }, Theme::sans (40.0f, true), Theme::text, Justification::centred);
        Theme::label (g, "VOCODER", { cx - 90, cy + 26, 180, 16 }, Theme::accent, Justification::centred);
    }
}

void AnimKnob::mouseDown (const MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) { Slider::mouseDown (e); return; }
    const int cc = proc.ccFor (id);
    PopupMenu m;
    m.addSectionHeader (cc >= 0 ? "MIDI CC " + String (cc) : "No MIDI CC assigned");
    m.addItem (1, "MIDI Learn (turn a knob on your keyboard next)");
    m.addItem (2, "Forget MIDI CC", cc >= 0);
    m.addItem (3, "Reset to default");
    Component::SafePointer<AnimKnob> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [safe] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1) safe->proc.startCcLearn (safe->id);
        if (r == 2) safe->proc.forgetCc (safe->id);
        if (r == 3 && safe->param != nullptr) setPlain (safe->param, safe->param->convertFrom0to1 (safe->param->getDefaultValue()));
    });
}

//==============================================================================
Segments::Segments (HarmonizerProcessor& p, const String& paramId, StringArray l, bool j)
    : param (findParam (p, paramId)), labels (std::move (l)), joined (j) {}

int Segments::current() const
{
    if (param == nullptr) return 0;
    return roundToInt (plainOf (param) - param->getNormalisableRange().start);
}

void Segments::tick (float) { const int c = current(); if (c != shown) { shown = c; repaint(); } }

void Segments::paint (Graphics& g)
{
    const int n = labels.size();
    if (n == 0) return;
    const float gap = joined ? 3.0f : 5.0f;
    auto b = getLocalBounds().toFloat();
    if (joined) { g.setColour (Theme::hub); g.fillRoundedRectangle (b, 10.0f); b = b.reduced (3.0f); }
    const float w = (b.getWidth() - gap * (float) (n - 1)) / (float) n;
    const int cur = current();
    for (int i = 0; i < n; ++i)
    {
        auto r = Rectangle<float> (b.getX() + (float) i * (w + gap), b.getY(), w, b.getHeight());
        const bool on = i == cur;
        if (on) { g.setColour (Theme::accent); g.fillRoundedRectangle (r, 9.0f); }
        else if (! joined) { g.setColour (Theme::edge); g.drawRoundedRectangle (r.reduced (0.5f), 9.0f, 1.0f); }
        g.setFont (Theme::sans (w < 60.0f ? 12.0f : 13.5f));
        g.setColour (on ? Theme::bg : Theme::soft);
        g.drawFittedText (labels[i], r.toNearestInt().reduced (2, 0), Justification::centred, 1, 0.8f);
    }
}

void Segments::mouseDown (const MouseEvent& e)
{
    const int n = labels.size();
    if (n == 0 || param == nullptr) return;
    const int i = jlimit (0, n - 1, (int) ((float) e.x / (float) getWidth() * (float) n));
    setPlain (param, param->getNormalisableRange().start + (float) i);
    repaint();
}

//==============================================================================
ModeCards::ModeCards (HarmonizerProcessor& p) : param (findParam (p, "arp_mode")) {}
int ModeCards::current() const { return roundToInt (plainOf (param)); }
void ModeCards::tick (float) { const int c = current(); if (c != shown) { shown = c; repaint(); } }

void ModeCards::paint (Graphics& g)
{
    static const char* names[] = { "Off", "Pyramid", "Arp" };
    static const char* desc[] = { "All voices play together.", "Voices enter one by one and stay.", "Voices take turns." };
    const float gap = 10.0f, h = ((float) getHeight() - gap * 2.0f) / 3.0f;
    for (int i = 0; i < 3; ++i)
    {
        auto r = Rectangle<float> (0.0f, (float) i * (h + gap), (float) getWidth(), h);
        const bool on = i == current();
        g.setColour (on ? Theme::card2 : Theme::card); g.fillRoundedRectangle (r, 16.0f);
        g.setColour (on ? Theme::accent : Theme::line); g.drawRoundedRectangle (r.reduced (0.5f), 16.0f, 1.0f);
        // icon
        Path p; const float x = r.getX() + 20.0f, y = r.getCentreY() - 13.0f;
        if (i == 0) { for (int k = 0; k < 3; ++k) { p.startNewSubPath (x, y + 4 + k * 9); p.lineTo (x + 34, y + 4 + k * 9); } }
        else if (i == 1) { for (int k = 0; k < 4; ++k) { p.startNewSubPath (x + k * 8.5f, y + 24 - k * 7); p.lineTo (x + k * 8.5f + 8, y + 24 - k * 7); } }
        else { const float ys[] = { 24, 14, 4, 14 }; for (int k = 0; k < 4; ++k) { p.startNewSubPath (x + k * 9.0f, y + ys[k]); p.lineTo (x + k * 9.0f + 5, y + ys[k]); } }
        g.setColour (on ? Theme::accent : Colour (0xff8a7c66));
        g.strokePath (p, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
        const int tx = (int) r.getX() + 72;
        text (g, names[i], { tx, (int) r.getCentreY() - 21, (int) r.getWidth() - 80, 22 }, Theme::sans (18.0f, true), Theme::text);
        text (g, desc[i], { tx, (int) r.getCentreY() + 2, (int) r.getWidth() - 80, 18 }, Theme::sans (13.0f), Theme::dim);
    }
}

void ModeCards::mouseDown (const MouseEvent& e)
{
    const int i = jlimit (0, 2, (int) ((float) e.y / (float) getHeight() * 3.0f));
    setPlain (param, (float) i);
    repaint();
}

//==============================================================================
CarrierList::CarrierList (HarmonizerProcessor& p) : param (findParam (p, "voc_type")) {}
void CarrierList::tick (float) { const int c = roundToInt (plainOf (param)); if (c != shown) { shown = c; repaint(); } }

void CarrierList::paint (Graphics& g)
{
    static const char* names[] = { "Saw Pad", "Strings", "Glass", "Hollow Pulse", "Noise Choir" };
    Theme::label (g, "CARRIER SOUND", { 4, 0, getWidth(), 16 });
    const float top = 26.0f, gap = 8.0f, h = jmin (60.0f, ((float) getHeight() - top - gap * 4.0f) / 5.0f);
    const int cur = roundToInt (plainOf (param));
    for (int i = 0; i < 5; ++i)
    {
        auto r = Rectangle<float> (0.0f, top + (float) i * (h + gap), (float) getWidth(), h);
        const bool on = i == cur;
        g.setColour (on ? Theme::card2 : Theme::card); g.fillRoundedRectangle (r, 14.0f);
        g.setColour (on ? Theme::accent : Theme::line); g.drawRoundedRectangle (r.reduced (0.5f), 14.0f, 1.0f);
        Path p;
        const float x0 = r.getX() + 14.0f, w = 54.0f, cy = r.getCentreY();
        for (int k = 0; k <= 40; ++k)
        {
            const float t = (float) k / 40.0f;
            float v = 0.0f;
            switch (i)
            {
                case 0: v = std::fmod (t * 4.0f, 1.0f) * 2.0f - 1.0f; break;
                case 1: v = std::sin (t * 25.0f) * 0.6f + std::sin (t * 50.0f) * 0.3f; break;
                case 2: v = std::sin (t * 25.0f) * std::exp (-t * 2.0f); break;
                case 3: v = (std::sin (t * 25.0f) > 0.3f ? 0.8f : -0.8f); break;
                default: v = std::sin (t * 97.0f) * std::sin (t * 13.0f) * 0.9f; break;
            }
            const float px = x0 + t * w, py = cy - v * 10.0f;
            if (k == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
        }
        g.setColour (on ? Theme::accent : Colour (0xff8a7c66));
        g.strokePath (p, PathStrokeType (2.2f));
        text (g, names[i], r.toNearestInt().withTrimmedLeft (82), Theme::sans (14.5f), Theme::text);
    }
}

void CarrierList::mouseDown (const MouseEvent& e)
{
    const float top = 26.0f, gap = 8.0f, h = jmin (60.0f, ((float) getHeight() - top - gap * 4.0f) / 5.0f);
    const int i = (int) (((float) e.y - top) / (h + gap));
    if (i >= 0 && i < 5) { setPlain (param, (float) i); repaint(); }
}

//==============================================================================
Switch::Switch (HarmonizerProcessor& p, const String& paramId) : param (findParam (p, paramId)) { pos = isOn() ? 1.0f : 0.0f; }
bool Switch::isOn() const { return param != nullptr && param->getValue() > 0.5f; }
void Switch::tick (float dt)
{
    const float t = isOn() ? 1.0f : 0.0f;
    if (std::abs (t - pos) > 0.001f) { pos += (t - pos) * jmin (1.0f, dt * 16.0f); if (std::abs (t - pos) < 0.01f) pos = t; repaint(); }
}
void Switch::paint (Graphics& g)
{
    auto r = Rectangle<float> (40.0f, 22.0f).withCentre (getLocalBounds().toFloat().getCentre());
    g.setColour (Theme::edge.interpolatedWith (Theme::accent, pos)); g.fillRoundedRectangle (r, 11.0f);
    g.setColour (Theme::text); g.fillEllipse (r.getX() + 3.0f + pos * 18.0f, r.getY() + 3.0f, 16.0f, 16.0f);
}
void Switch::mouseDown (const MouseEvent&) { if (param != nullptr) setPlain (param, isOn() ? 0.0f : 1.0f); }

//==============================================================================
Bar::Bar (HarmonizerProcessor& p, const String& paramId)
{
    setSliderStyle (Slider::LinearHorizontal);
    setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    if (p.apvts.getParameter (paramId) != nullptr)
        attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.apvts, paramId, *this);
}
void Bar::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().withSizeKeepingCentre ((float) getWidth(), 6.0f);
    g.setColour (Theme::track); g.fillRoundedRectangle (r, 3.0f);
    const float p = (float) valueToProportionOfLength (getValue());
    g.setColour (dimmed ? Colour (0xff4a3f33) : (isMouseOverOrDragging() ? Theme::accent : Theme::knob));
    g.fillRoundedRectangle (r.withWidth (jmax (3.0f, r.getWidth() * p)), 3.0f);
    if (isMouseOverOrDragging())
    {
        g.setColour (Theme::text);
        g.fillEllipse (r.getX() + r.getWidth() * p - 6.0f, r.getCentreY() - 6.0f, 12.0f, 12.0f);
    }
}

//==============================================================================
Fader::Fader (HarmonizerProcessor& p, const String& paramId, const String& n, const String& cap)
    : proc (p), id (paramId), name (n), caption (cap), param (findParam (p, paramId))
{
    setSliderStyle (Slider::LinearVertical);
    setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    setSliderSnapsToMousePosition (false);
    setMouseDragSensitivity (220);
    if (param != nullptr) attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.apvts, paramId, *this);
    disp = (float) valueToProportionOfLength (getValue());
    first = false;
}
void Fader::valueChanged() { if (! first) activeUntil = nowMs() + 1100.0; }
void Fader::tick (float dt)
{
    const float target = (float) valueToProportionOfLength (getValue());
    bool changed = false;
    if (std::abs (target - disp) > 0.0005f) { disp += (target - disp) * jmin (1.0f, dt * 22.0f); changed = true; }
    else if (disp != target) { disp = target; changed = true; }
    const float gT = nowMs() < activeUntil ? 1.0f : 0.0f;
    if (std::abs (glow - gT) > 0.001f) { glow += (gT - glow) * jmin (1.0f, dt * (gT > 0.5f ? 14.0f : 4.0f)); changed = true; }
    if (param != nullptr && proc.ccLearningIndex() == param->getParameterIndex()) changed = true;
    if (changed) repaint();
}
void Fader::paint (Graphics& g)
{
    auto b = getLocalBounds();
    const bool learning = param != nullptr && proc.ccLearningIndex() == param->getParameterIndex();
    if (glow > 0.01f && ! dimmed)
    {
        g.setColour (Theme::accent.withAlpha (0.06f * glow)); g.fillRoundedRectangle (b.toFloat().reduced (1.0f), 12.0f);
        g.setColour (Theme::accent.withAlpha (0.8f * glow)); g.drawRoundedRectangle (b.toFloat().reduced (1.0f), 12.0f, 1.0f);
    }
    text (g, caption, { 0, 4, getWidth(), 14 }, Theme::mono (11.0f), learning ? Theme::orange : Theme::dim, Justification::centred);
    const float top = 24.0f, bottom = (float) getHeight() - 40.0f;
    const float cx = (float) getWidth() * 0.5f;
    auto track = Rectangle<float> (cx - 3.0f, top, 6.0f, jmax (10.0f, bottom - top));
    g.setColour (Theme::track); g.fillRoundedRectangle (track, 3.0f);
    const float y = bottom - (bottom - top) * jlimit (0.0f, 1.0f, disp);
    const Colour fill = dimmed ? Theme::mute : Theme::knob.interpolatedWith (Theme::accent, glow);
    g.setColour (fill); g.fillRoundedRectangle (Rectangle<float> (cx - 3.0f, y, 6.0f, bottom - y), 3.0f);
    if (glow > 0.01f && ! dimmed) { g.setColour (Theme::accent.withAlpha (0.2f * glow)); g.fillRoundedRectangle (Rectangle<float> (cx - 7.0f, y, 14.0f, bottom - y), 6.0f); }
    auto cap = Rectangle<float> (34.0f, 12.0f).withCentre ({ cx, y });
    g.setColour (Theme::hub); g.fillRoundedRectangle (cap, 4.0f);
    g.setColour (learning ? Theme::orange : (dimmed ? Theme::mute : Theme::text)); g.drawRoundedRectangle (cap, 4.0f, learning ? 2.0f : 1.2f);
    g.fillRect (cap.withSizeKeepingCentre (20.0f, 2.0f));
    text (g, name, { 2, getHeight() - 36, getWidth() - 4, 16 }, Theme::sans (13.0f), dimmed ? Theme::mute : Theme::text, Justification::centred);
    text (g, AnimKnob::valueText (param), { 2, getHeight() - 19, getWidth() - 4, 14 }, Theme::mono (11.0f),
          glow > 0.5f && ! dimmed ? Theme::accent : Theme::dim, Justification::centred);
}
void Fader::mouseDown (const MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) { Slider::mouseDown (e); return; }
    const int cc = proc.ccFor (id);
    PopupMenu m;
    m.addSectionHeader (cc >= 0 ? "MIDI CC " + String (cc) : "No MIDI CC assigned");
    m.addItem (1, "MIDI Learn (move a fader on your keyboard next)");
    m.addItem (2, "Forget MIDI CC", cc >= 0);
    m.addItem (3, "Reset to default");
    Component::SafePointer<Fader> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [safe] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1) safe->proc.startCcLearn (safe->id);
        if (r == 2) safe->proc.forgetCc (safe->id);
        if (r == 3 && safe->param != nullptr) setPlain (safe->param, safe->param->convertFrom0to1 (safe->param->getDefaultValue()));
    });
}

NumberBox::NumberBox (HarmonizerProcessor& p, const String& paramId, const String& s) : suffix (s)
{
    setSliderStyle (Slider::LinearBarVertical);
    setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    setMouseDragSensitivity (300);
    attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.apvts, paramId, *this);
}
void NumberBox::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Theme::hub); g.fillRoundedRectangle (r, 9.0f);
    g.setColour (isMouseOverOrDragging() ? Theme::accent : Theme::edge); g.drawRoundedRectangle (r, 9.0f, 1.0f);
    text (g, String (getValue(), 1) + " " + suffix, getLocalBounds(), Theme::mono (15.0f), isEnabled() ? Theme::text : Theme::mute, Justification::centred);
}

//==============================================================================
PadCell::PadCell (HarmonizerProcessor& p, int fxIndex) : proc (p), fx (fxIndex) {}

void PadCell::tick (float dt)
{
    const bool l = proc.padActive (fx), le = proc.padLearning() == fx;
    const auto m = proc.padLabel (fx);
    const float gT = l ? 1.0f : 0.0f;
    bool changed = (l != lit || le != learning || m != mapping);
    lit = l; learning = le; mapping = m;
    if (std::abs (glow - gT) > 0.001f) { glow += (gT - glow) * jmin (1.0f, dt * (l ? 20.0f : 5.0f)); changed = true; }
    if (changed) repaint();
}

void PadCell::paint (Graphics& g)
{
    static const char* groups[] = { "TIME", "TIME", "TIME", "TIME", "TIME", "PITCH", "PITCH", "TEXTURE", "TEXTURE", "BUILD", "PITCH", "PITCH" };
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    if (glow > 0.01f) { g.setColour (Theme::accent.withAlpha (0.25f * glow)); g.fillRoundedRectangle (r.expanded (1.0f), 17.0f); }
    g.setColour (Theme::card.interpolatedWith (Theme::accent, glow)); g.fillRoundedRectangle (r.reduced (2.0f), 16.0f);
    g.setColour (learning ? Theme::orange : Theme::line.interpolatedWith (Theme::accent, glow));
    g.drawRoundedRectangle (r.reduced (2.0f), 16.0f, learning ? 2.0f : 1.0f);
    const Colour fg = Theme::text.interpolatedWith (Theme::bg, glow);
    auto in = getLocalBounds().reduced (16, 12);
    text (g, "PAD " + String (fx + 1).paddedLeft ('0', 2), in.withHeight (16), Theme::mono (11.0f), fg.withAlpha (0.75f));
    text (g, groups[fx], in.withHeight (16), Theme::mono (11.0f), fg.withAlpha (0.75f), Justification::centredRight);
    text (g, PadFx::name (fx), in.withSizeKeepingCentre (in.getWidth(), 24), Theme::sans (17.0f, true), fg);
    text (g, learning ? String ("learning... hit a pad") : (lit ? String ("ON") : mapping), in.removeFromBottom (16),
          Theme::mono (11.0f), learning ? Theme::orange : fg.withAlpha (0.75f));
}

void PadCell::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        PopupMenu m;
        m.addItem (1, proc.padLearning() == fx ? "Stop learning" : "Learn (hit a pad on your KeyLab next)");
        Component::SafePointer<PadCell> safe (this);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [safe] (int r)
        {
            if (safe != nullptr && r == 1) safe->proc.startPadLearn (safe->proc.padLearning() == safe->fx ? -1 : safe->fx);
        });
        return;
    }
    const bool latch = proc.padLatches (fx);
    proc.triggerPadFromUi (fx, ! (latch && proc.padActive (fx)));
}

void PadCell::mouseUp (const MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    if (! proc.padLatches (fx)) proc.triggerPadFromUi (fx, false);
}

//==============================================================================
// Pages
namespace
{
    const Rectangle<int> kContent { 30, 128, 1140, 492 };   // everything below the tabs

    //==========================================================================
    // v2.6 PLAY page: the whole plugin as one chain.
    // Your voice (left) and your chord (right) meet in the G, then the sound runs through
    // the stops (effects) to the output. Click a station = its settings in the panel below.

    // right-click menu for any control bound to one parameter
    void learnMenu (Component* target, HarmonizerProcessor& proc, const String& id)
    {
        auto* param = findParam (proc, id);
        if (param == nullptr) return;
        const int cc = proc.ccFor (id);
        PopupMenu m;
        m.addSectionHeader (cc >= 0 ? "MIDI CC " + String (cc) : "No MIDI CC assigned");
        m.addItem (1, "MIDI Learn (turn a knob on your keyboard next)");
        m.addItem (2, "Forget MIDI CC", cc >= 0);
        m.addItem (3, "Reset to default");
        HarmonizerProcessor* pp = &proc;
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (target), [pp, id, param] (int r)
        {
            if (r == 1) pp->startCcLearn (id);
            if (r == 2) pp->forgetCc (id);
            if (r == 3) setPlain (param, param->convertFrom0to1 (param->getDefaultValue()));
        });
    }

    void setNorm (RangedAudioParameter* p, float norm)
    {
        if (p == nullptr) return;
        p->beginChangeGesture();
        p->setValueNotifyingHost (jlimit (0.0f, 1.0f, norm));
        p->endChangeGesture();
    }

    // an invisible click area over a display box
    class ClickArea : public Component
    {
    public:
        explicit ClickArea (const String& help) { getProperties().set ("help", help); }
        void mouseDown (const MouseEvent& e) override { if (! e.mods.isPopupMenu() && onClick) onClick(); }
        std::function<void()> onClick;
    };

    // a choice you step through: click the left half = back, the right half = next (also the mouse wheel)
    class Picker : public Component, public Animated
    {
    public:
        Picker (HarmonizerProcessor& p, const String& paramId, const String& lab, StringArray items, const String& help)
            : param (findParam (p, paramId)), label (lab), labels (std::move (items))
        {
            getProperties().set ("help", lab + ": " + help + "   Click left = back, right = next.");
        }
        int current() const
        {
            if (param == nullptr) return 0;
            return roundToInt (plainOf (param) - param->getNormalisableRange().start);
        }
        void tick (float) override { const int c = current(); if (c != shown || dimmed != shownDim) { shown = c; shownDim = dimmed; repaint(); } }
        void setDimmed (bool d) { dimmed = d; }
        void paint (Graphics& g) override
        {
            auto b = getLocalBounds();
            text (g, label, b.removeFromLeft (112), Theme::sans (14.0f), Theme::dim);
            auto r = b.toFloat();
            g.setColour (Theme::hub); g.fillRoundedRectangle (r, 9.0f);
            g.setColour (Theme::line); g.drawRoundedRectangle (r.reduced (0.5f), 9.0f, 1.0f);
            const Colour ink = dimmed ? Theme::mute : Theme::text;
            text (g, String::fromUTF8 ("\xe2\x80\xb9"), b.removeFromLeft (26), Theme::sans (19.0f), ink, Justification::centred);
            text (g, String::fromUTF8 ("\xe2\x80\xba"), b.removeFromRight (26), Theme::sans (19.0f), ink, Justification::centred);
            text (g, labels[current()], b, Theme::sans (15.0f), ink, Justification::centred);
        }
        void mouseDown (const MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) return;
            step (e.x < 112 + (getWidth() - 112) / 2 ? -1 : 1);
        }
        void mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w) override
        {
            if (std::abs (w.deltaY) > 0.0f) step (w.deltaY > 0.0f ? -1 : 1);
        }
    private:
        void step (int d)
        {
            if (param == nullptr || labels.isEmpty()) return;
            const int n = labels.size();
            const int next = (current() + d + n) % n;
            setPlain (param, param->getNormalisableRange().start + (float) next);
        }
        RangedAudioParameter* param = nullptr;
        String label;
        StringArray labels;
        int shown = -1;
        bool dimmed = false, shownDim = false;
    };

    // one station on the line: an ivory stop (effect) or the output knob
    class Stop : public Component, public Animated
    {
    public:
        enum Kind { Weird, Switched, Level };   // Weird: amount 0 = off; Switched: own on/off parameter; Level: always on
        Stop (HarmonizerProcessor& p, Kind k, const String& amountId, const String& onId, const String& nm, const String& num, const String& help)
            : proc (p), kind (k), amtId (amountId), amount (findParam (p, amountId)),
              onParam (onId.isNotEmpty() ? findParam (p, onId) : nullptr), name (nm), number (num)
        {
            getProperties().set ("help", help);
            if (amount != nullptr) { const float v = amount->getValue(); lastOn = v > 0.02f ? v : 0.5f; }
        }
        std::function<void()> onSelect;
        void setSelected (bool s) { if (s != selected) { selected = s; repaint(); } }

        bool isOn() const
        {
            if (kind == Level) return true;
            const bool amt = amount != nullptr && amount->getValue() > 0.001f;
            if (kind == Weird) return amt;
            return amt && onParam != nullptr && onParam->getValue() > 0.5f;
        }
        float amountNorm() const { return amount != nullptr ? amount->getValue() : 0.0f; }

        void tick (float) override
        {
            const float a = amountNorm();
            const bool o = isOn();
            const bool learning = amount != nullptr && proc.ccLearningIndex() == amount->getParameterIndex();
            if (kind != Level && o && a > 0.02f && ! dragging) lastOn = a;   // switching on again brings this back
            if (std::abs (a - shownAmt) > 0.0005f || o != shownOn || learning != shownLearn)
            {
                shownAmt = a; shownOn = o; shownLearn = learning;
                repaint();
            }
        }

        void paint (Graphics& g) override
        {
            const Point<float> c (46.0f, 44.0f);
            const bool on = isOn();
            const float v = amountNorm();
            drawTicks (g, c, 33.0f, 38.0f, on ? v : 0.0f, on ? Theme::accent : Theme::mute, Theme::mute, 1.7f);
            g.setColour (Theme::bg); g.fillEllipse (c.x - 29.0f, c.y - 29.0f, 58.0f, 58.0f);   // the line stops at the button
            if (kind == Level) drawBody (g, c, 26.0f, v, false, shownLearn);
            else
            {
                // on = filled gold, off = dark
                if (on) g.setGradientFill (ColourGradient (Theme::accent.brighter (0.12f), c.x, c.y - 26.0f, Theme::accent.darker (0.18f), c.x, c.y + 26.0f, false));
                else g.setColour (Theme::card2);
                g.fillEllipse (c.x - 26.0f, c.y - 26.0f, 52.0f, 52.0f);
                g.setColour (shownLearn ? Theme::orange : on ? Theme::accent : Colour (0xff4b443d));
                g.drawEllipse (c.x - 25.5f, c.y - 25.5f, 51.0f, 51.0f, shownLearn ? 2.0f : 1.0f);
                if (number.isNotEmpty())
                    text (g, number, { (int) c.x - 20, (int) c.y - 11, 40, 22 }, Theme::sans (18.0f, true), on ? Theme::bg : Theme::dim, Justification::centred);
            }
            text (g, name, { 0, 86, getWidth(), 17 }, Theme::sans (15.0f), selected ? Theme::accent : Theme::text, Justification::centred);
            const String val = kind == Level ? AnimKnob::valueText (amount) : (on ? String (roundToInt (v * 100.0f)) : String ("off"));
            text (g, val, { 0, 103, getWidth(), 16 }, Theme::sans (14.0f), Theme::dim, Justification::centred);
        }

        void mouseDown (const MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { learnMenu (this, proc, amtId); return; }
            dragging = false;
            startNorm = amountNorm();
        }
        void mouseDrag (const MouseEvent& e) override
        {
            if (amount == nullptr || e.mods.isPopupMenu()) return;
            const int dy = e.getDistanceFromDragStartY();
            if (! dragging)
            {
                if (std::abs (dy) < 4) return;
                dragging = true;
                if (kind == Switched && onParam != nullptr && onParam->getValue() < 0.5f) setPlain (onParam, 1.0f);
                amount->beginChangeGesture();
                gesture = true;
            }
            const float speed = e.mods.isShiftDown() ? 0.25f : 1.0f;
            amount->setValueNotifyingHost (jlimit (0.0f, 1.0f, startNorm - (float) dy / 200.0f * speed));
        }
        void mouseUp (const MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) return;
            if (gesture && amount != nullptr) amount->endChangeGesture();
            gesture = false;
            if (! dragging && kind != Level) toggle();
            dragging = false;
            if (onSelect) onSelect();
        }
        void mouseDoubleClick (const MouseEvent&) override
        {
            if (kind == Level && amount != nullptr) setNorm (amount, amount->getDefaultValue());
        }

    private:
        void toggle()
        {
            if (amount == nullptr) return;
            if (isOn())
            {
                lastOn = jmax (0.05f, amount->getValue());
                if (kind == Weird) setNorm (amount, 0.0f);
                else if (onParam != nullptr) setPlain (onParam, 0.0f);
            }
            else
            {
                if (kind == Switched && onParam != nullptr) setPlain (onParam, 1.0f);
                if (amount->getValue() < 0.001f) setNorm (amount, lastOn > 0.02f ? lastOn : 0.5f);
            }
        }
        HarmonizerProcessor& proc;
        Kind kind;
        String amtId;
        RangedAudioParameter* amount = nullptr;
        RangedAudioParameter* onParam = nullptr;
        String name, number;
        float lastOn = 0.5f, startNorm = 0.0f, shownAmt = -1.0f;
        bool dragging = false, gesture = false, selected = false, shownOn = false, shownLearn = false;
    };

    // the G: its round part is a ring around the main knob (Harmonies), its arm is the pointer.
    // It glows with the knob value, your level and every new chord.
    class HarmonyHub : public Component, public Animated
    {
    public:
        explicit HarmonyHub (HarmonizerProcessor& p) : proc (p), param (findParam (p, "harmony"))
        {
            getProperties().set ("help", "Harmonies: how loud the harmony voices are, the main control. Drag up / down, "
                                         "double-click = default, click = harmony sound settings, right-click = MIDI learn.");
            const auto ring = logoMask (kImg, 1), arm = logoMask (kImg, 2);
            ringDark = tinted (ring, Colour (0xff4b443d));
            ringLit = glowing (ring);
            armDark = tinted (arm, Theme::text);
            armLit = glowing (arm);
        }
        std::function<void()> onSelect;
        float light() const { return lit; }

        void tick (float dt) override
        {
            const float lvlDb = Decibels::gainToDecibels (proc.inputLevel.load(), -60.0f);
            const float lvl = jlimit (0.0f, 1.0f, (lvlDb + 50.0f) / 44.0f);
            level += (lvl - level) * jmin (1.0f, dt * (lvl > level ? 18.0f : 4.0f));
            unsigned sig = 17u;
            for (auto& vn : proc.voiceNotes) sig = sig * 31u + (unsigned) (vn.load() + 1);
            if (sig != chordSig) { if (proc.heldVoices.load() > 0) flash = 1.0f; chordSig = sig; }
            flash = jmax (0.0f, flash - dt * 2.2f);
            const float k = param != nullptr ? param->getValue() : 0.0f;
            const float target = jlimit (0.0f, 1.0f, 0.15f + 0.25f * k + 0.45f * level + 0.5f * flash);
            const float before = lit;
            lit += (target - lit) * jmin (1.0f, dt * 10.0f);
            const bool learning = param != nullptr && proc.ccLearningIndex() == param->getParameterIndex();
            if (std::abs (lit - before) > 0.004f || std::abs (k - shownK) > 0.0005f || learning != shownLearn)
            {
                shownK = k; shownLearn = learning;
                repaint();
            }
        }

        void paint (Graphics& g) override
        {
            const auto c = getLocalBounds().toFloat().getCentre();
            const float k = param != nullptr ? param->getValue() : 0.0f;
            const float sc = kSize / (float) kImg;
            if (ringDark.isValid())
            {
                const auto t = AffineTransform::translation (-0.505f * kImg, -0.522f * kImg).scaled (sc).translated (c.x, c.y);
                g.setOpacity (1.0f);
                g.drawImageTransformed (ringDark, t);
                g.setOpacity (0.8f * lit);
                g.drawImageTransformed (ringLit, t);
                g.setOpacity (1.0f);
            }
            else   // no logo: a plain ring
            {
                g.setColour (Theme::accent.withAlpha (0.3f + 0.6f * lit));
                g.drawEllipse (c.x - 50.0f, c.y - 50.0f, 100.0f, 100.0f, 9.0f);
            }
            drawBody (g, c, 0.185f * kSize, k, false, shownLearn, ! armDark.isValid());
            if (armDark.isValid())
            {
                const float angle = -2.36f + 4.72f * k - MathConstants<float>::halfPi;
                const auto t = AffineTransform::translation (-0.505f * kImg, -0.522f * kImg).scaled (sc).rotated (angle).translated (c.x, c.y);
                g.setOpacity (1.0f);
                g.drawImageTransformed (armDark, t);
                g.setOpacity (0.35f + 0.65f * lit);
                g.drawImageTransformed (armLit, t);
                g.setOpacity (1.0f);
            }
        }

        void mouseDown (const MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { learnMenu (this, proc, "harmony"); return; }
            dragging = false;
            startNorm = param != nullptr ? param->getValue() : 0.0f;
        }
        void mouseDrag (const MouseEvent& e) override
        {
            if (param == nullptr || e.mods.isPopupMenu()) return;
            const int dy = e.getDistanceFromDragStartY();
            if (! dragging)
            {
                if (std::abs (dy) < 4) return;
                dragging = true;
                param->beginChangeGesture();
            }
            const float speed = e.mods.isShiftDown() ? 0.25f : 1.0f;
            param->setValueNotifyingHost (jlimit (0.0f, 1.0f, startNorm - (float) dy / 220.0f * speed));
        }
        void mouseUp (const MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) return;
            if (dragging && param != nullptr) param->endChangeGesture();
            dragging = false;
            if (onSelect) onSelect();
        }
        void mouseDoubleClick (const MouseEvent&) override
        {
            if (param != nullptr) setNorm (param, param->getDefaultValue());
        }

    private:
        static constexpr int kImg = 200;          // working size of the logo parts
        static constexpr float kSize = 190.0f;    // drawn size of the whole logo (ring about 38..59 px from the centre)
        HarmonizerProcessor& proc;
        RangedAudioParameter* param = nullptr;
        Image ringDark, ringLit, armDark, armLit;
        float level = 0.0f, flash = 0.0f, lit = 0.0f, shownK = -1.0f, startNorm = 0.0f;
        unsigned chordSig = 0;
        bool dragging = false, shownLearn = false;
    };

    // chord name from the notes that sound ("A minor 7", "C major / E")
    String chordName (const int* notes, int n)
    {
        static const char* names[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        if (n <= 0) return {};
        int lowest = 127; unsigned mask = 0;
        for (int i = 0; i < n; ++i) { lowest = jmin (lowest, notes[i]); mask |= 1u << (notes[i] % 12); }
        struct Shape { unsigned bits; const char* suffix; };
        static const Shape shapes[] = {
            { 0x091, " major" }, { 0x089, " minor" }, { 0x491, "7" }, { 0x891, " major 7" }, { 0x489, " minor 7" },
            { 0x049, " dim" }, { 0x449, " minor 7 b5" }, { 0x249, " dim 7" }, { 0x111, " aug" }, { 0x085, " sus2" },
            { 0x0a1, " sus4" }, { 0x291, "6" }, { 0x289, " minor 6" }, { 0x095, " add9" }, { 0x08d, " minor add9" }, { 0x081, "5" } };
        const int bass = lowest % 12;
        auto tryRoot = [&] (int root) -> String
        {
            if (((mask >> root) & 1u) == 0) return {};
            const unsigned rel = ((mask >> root) | (mask << (12 - root))) & 0xfffu;
            for (auto& s : shapes)
                if (rel == s.bits)
                    return String (names[root]) + s.suffix + (root != bass ? String (" / ") + names[bass] : String());
            return {};
        };
        auto s = tryRoot (bass);
        for (int r = 0; r < 12 && s.isEmpty(); ++r) if (r != bass) s = tryRoot (r);
        if (s.isNotEmpty()) return s;
        String list;
        for (int pc = 0; pc < 12; ++pc) if ((mask >> ((bass + pc) % 12)) & 1u) list << names[(bass + pc) % 12] << " ";
        return list.trim();
    }

    class ChainPage : public Page
    {
    public:
        explicit ChainPage (HarmonizerProcessor& p) : Page (p)
        {
            panels.reserve (16);   // panel() hands out references: no reallocation
            sing = add<ClickArea> ("You sing: your voice as it comes in (level, note, tuning). Click for the voice settings.");
            play = add<ClickArea> ("You play: the chord the harmonies sing. Click for the chord settings.");
            sing->onClick = [this] { select (kVoice); };
            play->onClick = [this] { select (kChord); };
            hub = add<HarmonyHub> (p);
            hub->onSelect = [this] { select (kSound); };

            static const char* shortName[8] = { "Grain", "Warp", "Stutter", "Reverse", "Black Hole", "Resonator", "Ghosts", "Freeze" };
            const String how = "   Click = on / off, drag up / down = how much, right-click = MIDI learn.";
            for (int i = 0; i < 8; ++i)
                stops[i] = add<Stop> (p, Stop::Weird, WeirdKnobs::paramId (i), "", shortName[i], String (i + 1),
                                      String (i + 1) + " " + WeirdKnobs::name (i) + "." + how);
            stops[8] = add<Stop> (p, Stop::Switched, "delay_mix", "delay_on", "Echo", "", "Echo: repeats the sound in time." + how);
            stops[9] = add<Stop> (p, Stop::Switched, "reverb", "reverb_on", "Reverb", "", "Reverb: puts the voices into a room." + how);
            stops[10] = add<Stop> (p, Stop::Level, "output", "", "Output", "",
                                   "Output: loudness of the whole plugin. Drag up / down, double-click = 0 dB, click = output settings.");
            for (int i = 0; i < kStations; ++i) stops[i]->onSelect = [this, i] { select (kFirstStop + i); };

            // ---- the settings panels (one is shown at a time)
            auto& voice = panel (kVoice, "Your voice", "How your singing comes in. Set Input so the bar reaches about two thirds when you sing loud.");
            pk (voice, "input", "Input", "Gain on the mic before everything else");
            pk (voice, "voice_clean", "Voice Clean", "Evens out loud and soft singing, so your voice sits as steady as a preset sound");
            pk (voice, "gate", "Gate", "Below this level the mic is closed (the white mark on the level bar). Far left = off");
            pk (voice, "low_cut", "Low Cut", "Takes away rumble and breath pops below this frequency");
            pk (voice, "formant", "Formant", "Darker / brighter voice colour of the harmonies without changing the notes");
            pk (voice, "character", "Character", "Every harmony voice a slightly different singer");
            pp (voice, "lowest", "Lowest note", { "E2 (bass)", "A2", "D3", "G3 (high)" }, "The lowest note you sing, so the pitch tracking does not look too low");

            auto& chord = panel (kChord, "Your chord", "How the harmonies follow your keys.");
            pk (chord, "attack", "Attack", "How fast the harmonies come in");
            pk (chord, "sustain", "Ring Time", "How long a held chord goes on after you stop singing (all the way up = until you let go)");
            pk (chord, "release", "Release", "How long it fades after you let go of the keys");
            pk (chord, "chord_glide", "Glide", "Slide into the next chord instead of jumping");
            pk (chord, "humanize", "Human", "Loose timing, drift and own vibrato, like real singers");
            pk (chord, "width", "Width", "How far the voices spread left and right");
            pp (chord, "voicing", "Voicing", { "Close", "Bass down", "Top up", "Bass + top", "Spread" }, "Where the chord notes sit around your voice");
            pp (chord, "arp_mode", "Arp", { "Off", "Pyramid", "Arp" }, "Play the chord notes one after another (more on the ARP page)");
            pp (chord, "single_note", "One key", { "Just that note", "Big" }, "One key alone plays exactly that note. Big = octaves, swell and shimmer come along (chords always get them)");

            auto& sound = panel (kSound, "Harmony sound", "The colour of the voices, and how much of your own voice you hear.");
            pk (sound, "harmony", "Harmonies", "How loud the harmony voices are (same as the G)");
            pk (sound, "swell", "Swell", "The chord grows: bass, top, 9th, 7th, octave");
            pk (sound, "warmth", "Warmth", "Softer, rounder top on the harmonies");
            pk (sound, "tone", "Tone", "Filter on the harmonies; full right = open");
            pk (sound, "dry", "My Voice", "How much of your own voice you hear next to the harmonies");

            for (int i = 0; i < 8; ++i)
            {
                String colourHelp = String::fromUTF8 (WeirdKnobs::help (i));   // "fader: gentle -> ... -> wild"
                if (colourHelp.startsWith ("fader")) colourHelp = "Colour" + colourHelp.substring (5);
                auto& fx = panel (kFirstStop + i, String (i + 1) + "   " + WeirdKnobs::name (i),
                                  colourHelp + ".   On the KeyLab: knob E" + String (i + 1)
                                      + " (WEIRD bank) and fader F" + String (i + 2) + ".");
                pk (fx, WeirdKnobs::paramId (i), "Amount", "How much of the effect you hear (same as the stop above). 0 = off");
                pk (fx, WeirdKnobs::intensityId (i), "Colour", "Not louder but wilder: the effect changes its character as you turn it up");
            }

            auto& echo = panel (kFirstStop + 8, "Echo", "Repeats the sound in time with the song.");
            pk (echo, "delay_mix", "Mix", "How loud the echoes are (same as the stop above)");
            pk (echo, "feedback", "Repeats", "How many times it repeats");
            echoTime = pk (echo, "delay_time", "Time", "Time between the repeats, used when Sync is Free");
            pp (echo, "delay_sync", "Sync", { "Free", "1/4", "1/8", "1/8 dotted", "1/16", "1/4 T" }, "How far apart the repeats are, in time with the song");

            auto& rev = panel (kFirstStop + 9, "Reverb", "Puts the voices into a room.");
            pk (rev, "reverb", "Mix", "How much room you hear (same as the stop above)");
            pk (rev, "size", "Size", "From a small room to a big hall");
            pk (rev, "rev_damp", "Damping", "Higher = darker room");
            pk (rev, "shimmer", "Shimmer", "Adds a high, shining tail");

            auto& out = panel (kFirstStop + 10, "Output", "What leaves the plugin.");
            pk (out, "output", "Output", "Loudness of the whole plugin");
            pk (out, "mix_glue", "Glue", "Pulls the voices together (more on the MIX page)");
            pk (out, "mix_width", "Stereo", "Width of the whole plugin (more on the MIX page)");
            pp (out, "midi_out", "MIDI out", { "Off", "Melody", "All voices" }, "Sends the notes to another instrument in your DAW");

            select (kVoice);
        }

        void resized() override
        {
            sing->setBounds (singBox);
            play->setBounds (playBox);
            hub->setBounds (Rectangle<int> (140, 140).withCentre ({ kGX, kGY }));
            for (int i = 0; i < kStations; ++i) stops[i]->setBounds (stationX (i) - 46, kCY - 44, 92, 120);
            for (auto& pn : panels)
            {
                for (size_t i = 0; i < pn.knobs.size(); ++i) pn.knobs[i]->setBounds (panelBox.getX() + 24 + (int) i * 112, panelBox.getY() + 64, 100, 132);
                for (size_t i = 0; i < pn.pickers.size(); ++i) pn.pickers[i]->setBounds (panelBox.getRight() - 360, panelBox.getY() + 66 + (int) i * 46, 336, 34);
            }
            // the main line: from the G down, back to the left and along all stations to Out
            mainWire.clear();
            mainWire.startNewSubPath (556.0f, 226.0f);
            mainWire.quadraticTo (528.0f, 238.0f, 528.0f, 256.0f);
            mainWire.quadraticTo (528.0f, 272.0f, 512.0f, 272.0f);
            mainWire.lineTo (56.0f, 272.0f);
            mainWire.quadraticTo (40.0f, 272.0f, 40.0f, 288.0f);
            mainWire.lineTo (40.0f, (float) kCY - 16.0f);
            mainWire.quadraticTo (40.0f, (float) kCY, 56.0f, (float) kCY);
            mainWire.lineTo ((float) kOutX, (float) kCY);
            wireLen = mainWire.getLength();
        }

        void paint (Graphics& g) override
        {
            // wires first, everything else sits on top
            const float z = lamp;
            auto wire = [&] (const Path& p)
            {
                g.setColour (Theme::wire); g.strokePath (p, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
                g.setColour (Theme::wireLit.withAlpha (jmin (0.8f, 0.12f + z * 0.55f)));
                g.strokePath (p, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
            };
            Path a, b, c;
            a.startNewSubPath (57.0f, (float) kGY); a.lineTo ((float) singBox.getX(), (float) kGY);
            b.startNewSubPath ((float) singBox.getRight(), (float) kGY); b.lineTo ((float) kGX - 60.0f, (float) kGY);
            c.startNewSubPath ((float) playBox.getX(), (float) kGY); c.lineTo ((float) kGX + 60.0f, (float) kGY);
            wire (a); wire (b); wire (c); wire (mainWire);
            // a little light runs along the line now and then
            if (pulse >= 0.0f)
                for (int k = 0; k < 12; ++k)
                {
                    const float d = pulse - (float) k * 10.0f;
                    if (d < 0.0f || d > wireLen) continue;
                    const auto pt = mainWire.getPointAlongPath (d);
                    g.setColour (Colour (0xffffd9a0).withAlpha (0.6f * (1.0f - (float) k / 12.0f)));
                    g.fillEllipse (pt.x - 2.5f, pt.y - 2.5f, 5.0f, 5.0f);
                }
            plug (g, 44, kGY, "Mic");
            plug (g, kOutX + 8, kCY, "Out");

            paintSing (g);
            paintPlay (g);

            // under the G: the main value
            text (g, "Harmonies " + AnimKnob::valueText (findParam (proc, "harmony")), harmCaption, Theme::sans (14.0f),
                  current == kSound ? Theme::accent : Theme::dim, Justification::centred);

            // the settings panel with a caret pointing at the chosen station
            box (g, panelBox);
            const int cx = anchorX (current);
            Path caret;
            caret.addTriangle ((float) cx - 11.0f, (float) panelBox.getY(), (float) cx, (float) panelBox.getY() - 13.0f, (float) cx + 11.0f, (float) panelBox.getY());
            g.setColour (Theme::accent); g.fillPath (caret);
            if (auto* pn = find (current))
            {
                text (g, pn->title, { panelBox.getX() + 24, panelBox.getY() + 12, 600, 24 }, Theme::sans (19.0f, true), Theme::accent);
                text (g, pn->desc, { panelBox.getX() + 24, panelBox.getY() + 36, panelBox.getWidth() - 48, 20 }, Theme::sans (14.0f), Theme::dim);
            }
        }

        void tickPage (float dt) override
        {
            Page::tickPage (dt);
            ++frame;
            if (frame % 2 == 0) { repaint (singBox.expanded (2)); repaint (playBox.expanded (2)); repaint (harmCaption); }
            echoTime->setDimmed (roundToInt (plainOf (findParam (proc, "delay_sync"))) != 0);

            // the line glows with the G
            const float z = hub->light();
            if (std::abs (z - lamp) > 0.04f && frame % 3 == 0)
            {
                lamp = z;
                repaint (mainWire.getBounds().getSmallestIntegerContainer().expanded (6));
                repaint (0, kGY - 8, kGX, 16);
                repaint (kGX, kGY - 8, playBox.getX() - kGX, 16);
            }
            // travelling light: one run every 2.6 s
            if (frame % 2 == 0 && wireLen > 0.0f)
            {
                clock += dt * 2.0f;
                const float q = std::fmod (clock, 2.6f) / 2.2f;
                const float np = q < 1.0f ? q * (wireLen + 120.0f) : -1.0f;
                auto area = [this] (float p)
                {
                    if (p < 0.0f) return Rectangle<int>();
                    Rectangle<float> r;
                    for (float d = jmax (0.0f, p - 120.0f); d <= jmin (wireLen, p); d += 8.0f)
                        r = r.getUnion (Rectangle<float> (10.0f, 10.0f).withCentre (mainWire.getPointAlongPath (d)));
                    return r.getSmallestIntegerContainer().expanded (2);
                };
                const auto dirty = area (pulse).getUnion (area (np));
                pulse = np;
                if (! dirty.isEmpty()) repaint (dirty);
            }
        }

    private:
        enum { kVoice = 0, kChord, kSound, kFirstStop };
        static constexpr int kStations = 11, kGX = 600, kGY = 182, kCY = 328, kOutX = 1138;
        static int stationX (int i) { return 92 + i * 96; }
        const Rectangle<int> singBox { 78, 132, 262, 100 }, playBox { 860, 132, 262, 100 };
        const Rectangle<int> panelBox { 40, 422, 1120, 230 }, harmCaption { 540, 252, 120, 18 };

        struct Panel { int id = 0; String title, desc; std::vector<AnimKnob*> knobs; std::vector<Picker*> pickers; };
        std::vector<Panel> panels;

        Panel& panel (int id, const String& title, const String& desc)
        {
            Panel pn; pn.id = id; pn.title = title; pn.desc = desc;
            panels.push_back (pn);
            return panels.back();
        }
        AnimKnob* pk (Panel& pn, const String& id, const String& name, const String& help)
        {
            auto* k = knob (id, name, AnimKnob::Big, help);
            pn.knobs.push_back (k);
            return k;
        }
        void pp (Panel& pn, const String& id, const String& name, StringArray items, const String& help)
        {
            pn.pickers.push_back (add<Picker> (proc, id, name, std::move (items), help));
        }
        Panel* find (int id) { for (auto& pn : panels) if (pn.id == id) return &pn; return nullptr; }
        int anchorX (int id) const
        {
            if (id == kVoice) return singBox.getCentreX();
            if (id == kChord) return playBox.getCentreX();
            if (id == kSound) return kGX;
            return stationX (id - kFirstStop);
        }

        void select (int id)
        {
            current = id;
            for (auto& pn : panels)
            {
                const bool show = pn.id == id;
                for (auto* k : pn.knobs) k->setVisible (show);
                for (auto* pk2 : pn.pickers) pk2->setVisible (show);
            }
            for (int i = 0; i < kStations; ++i) stops[i]->setSelected (kFirstStop + i == id);
            repaint();
        }

        static void box (Graphics& g, Rectangle<int> r)
        {
            g.setColour (Theme::card); g.fillRoundedRectangle (r.toFloat(), 12.0f);
            g.setColour (Theme::line); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 12.0f, 1.0f);
        }
        static void plug (Graphics& g, int x, int y, const String& name)
        {
            g.setColour (Theme::bg); g.fillEllipse ((float) x - 11.0f, (float) y - 11.0f, 22.0f, 22.0f);
            g.setColour (Theme::accent); g.drawEllipse ((float) x - 9.0f, (float) y - 9.0f, 18.0f, 18.0f, 2.5f);
            text (g, name, { x - 30, y - 34, 60, 18 }, Theme::sans (15.0f, true), Theme::accent, Justification::centred);
        }

        void paintSing (Graphics& g)
        {
            box (g, singBox);
            auto r = singBox.reduced (14, 8);
            auto top = r.removeFromTop (20);
            text (g, "You sing", top, Theme::sans (15.0f, true), current == kVoice ? Theme::accent : Theme::text);
            const float lvlDb = Decibels::gainToDecibels (proc.inputLevel.load(), -100.0f);
            const float gateDb = plainOf (findParam (proc, "gate"));
            const bool gateOn = gateDb > -79.5f, sing = proc.singing.load();
            String status = "Silent"; Colour sc = Theme::mute;
            if (lvlDb > -3.0f) { status = "Too loud"; sc = Theme::orange; }
            else if (gateOn && lvlDb > -70.0f && lvlDb < gateDb) { status = "Gate closed"; sc = Theme::dim; }
            else if (sing) { status = "Good level"; sc = Theme::accent; }
            else if (lvlDb > -60.0f) { status = "Listening"; sc = Theme::dim; }
            text (g, status, top, Theme::sans (14.0f), sc, Justification::centredRight);

            // note and tuning
            const float hz = proc.detectedHz.load();
            const bool hasNote = sing && hz > 20.0f;
            const float m = hasNote ? 69.0f + 12.0f * std::log2 (hz / 440.0f) : 0.0f;
            const int note = roundToInt (m);
            const float cents = hasNote ? (m - (float) note) * 100.0f : 0.0f;
            auto mid = r.removeFromTop (44);
            text (g, hasNote ? noteName (note) : String ("-"), mid.removeFromLeft (70), Theme::sans (28.0f, true), hasNote ? Theme::text : Theme::mute);
            auto scale = mid.reduced (4, 10).toFloat();
            g.setColour (Theme::line); g.fillRect (scale.getX(), scale.getCentreY(), scale.getWidth(), 1.0f);
            for (int t = -2; t <= 2; ++t)
            {
                const float x = scale.getCentreX() + (float) t * scale.getWidth() * 0.25f;
                g.setColour (t == 0 ? Theme::dim : Theme::mute);
                g.fillRect (x - 0.5f, scale.getCentreY() - (t == 0 ? 8.0f : 5.0f), 1.0f, t == 0 ? 16.0f : 10.0f);
            }
            if (hasNote)
            {
                const float x = scale.getCentreX() + jlimit (-50.0f, 50.0f, cents) / 50.0f * scale.getWidth() * 0.5f;
                Path needle;
                needle.addTriangle (x - 5.0f, scale.getY() - 2.0f, x + 5.0f, scale.getY() - 2.0f, x, scale.getCentreY() + 2.0f);
                g.setColour (std::abs (cents) < 12.0f ? Theme::accent : Theme::soft);
                g.fillPath (needle);
            }
            // level bar with the gate mark
            r.removeFromTop (6);
            auto bar = r.removeFromTop (8).toFloat();
            g.setColour (Theme::track); g.fillRoundedRectangle (bar, 2.0f);
            g.setColour (Theme::line); g.drawRoundedRectangle (bar, 2.0f, 1.0f);
            const float f = jlimit (0.0f, 1.0f, (lvlDb + 60.0f) / 60.0f);
            if (f > 0.0f)
            {
                g.setGradientFill (ColourGradient (Theme::wire, bar.getX(), 0.0f, lvlDb > -3.0f ? Theme::orange : Theme::wireLit, bar.getRight(), 0.0f, false));
                g.fillRoundedRectangle (bar.reduced (1.0f).withWidth ((bar.getWidth() - 2.0f) * f), 1.5f);
            }
            if (gateOn)
            {
                const float gx = bar.getX() + bar.getWidth() * jlimit (0.0f, 1.0f, (gateDb + 60.0f) / 60.0f);
                g.setColour (Colours::white.withAlpha (0.9f)); g.fillRect (gx - 1.0f, bar.getY() - 3.0f, 2.0f, bar.getHeight() + 6.0f);
            }
        }

        void paintPlay (Graphics& g)
        {
            box (g, playBox);
            auto r = playBox.reduced (14, 8);
            auto top = r.removeFromTop (20);
            text (g, "You play", top, Theme::sans (15.0f, true), current == kChord ? Theme::accent : Theme::text);
            int notes[8]; int n = 0, lo = 127;
            for (auto& vn : proc.voiceNotes) if (const int nn = vn.load(); nn >= 0 && n < 8) { notes[n++] = nn; lo = jmin (lo, nn); }
            const String cn = chordName (notes, n);
            text (g, cn.isNotEmpty() ? cn : String ("no chord"), top.withTrimmedLeft (80), Theme::sans (cn.isNotEmpty() ? 16.0f : 14.0f),
                  cn.isNotEmpty() ? Theme::text : Theme::mute, Justification::centredRight);

            // two octaves of keys; held notes lit, a dot for the note you sing
            r.removeFromTop (8);
            auto kb = r.removeFromTop (52).toFloat();
            const int base = n > 0 ? jlimit (0, 96, (lo / 12) * 12) : 48;
            bool litKey[24] = {};
            for (int i = 0; i < n; ++i) { int k = notes[i] - base; while (k >= 24) k -= 12; while (k < 0) k += 12; litKey[k] = true; }
            int sungKey = -1;
            if (proc.singing.load() && proc.detectedHz.load() > 20.0f)
            {
                int k = roundToInt (69.0f + 12.0f * std::log2 (proc.detectedHz.load() / 440.0f)) - base;
                while (k >= 24) k -= 12; while (k < 0) k += 12;
                sungKey = k;
            }
            static const int whitePc[7] = { 0, 2, 4, 5, 7, 9, 11 };
            const float ww = kb.getWidth() / 14.0f;
            auto keyX = [&] (int k) -> float   // left edge of white key k (semitone index), or centre for black keys
            {
                const int oct = k / 12, pc = k % 12;
                int wi = 0; while (wi < 6 && whitePc[wi + 1] <= pc) ++wi;
                return kb.getX() + ((float) (oct * 7 + wi)) * ww;
            };
            for (int k = 0; k < 24; ++k)
            {
                const int pc = k % 12;
                if (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10) continue;
                auto key = Rectangle<float> (keyX (k) + 0.5f, kb.getY(), ww - 1.0f, kb.getHeight());
                g.setColour (litKey[k] ? Theme::accent : Colour (0xffd9d3c9));
                g.fillRoundedRectangle (key, 2.0f);
                if (k == sungKey) { g.setColour (Colour (0xff1a130d)); g.fillEllipse (key.getCentreX() - 3.0f, key.getBottom() - 10.0f, 6.0f, 6.0f); }
            }
            for (int k = 0; k < 24; ++k)
            {
                const int pc = k % 12;
                if (! (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10)) continue;
                const float x = keyX (k) + ww - ww * 0.32f;
                auto key = Rectangle<float> (x, kb.getY(), ww * 0.64f, kb.getHeight() * 0.6f);
                g.setColour (litKey[k] ? Theme::accent.darker (0.25f) : Colour (0xff1b1815));
                g.fillRoundedRectangle (key, 2.0f);
                if (k == sungKey) { g.setColour (Theme::text); g.fillEllipse (key.getCentreX() - 2.5f, key.getBottom() - 8.0f, 5.0f, 5.0f); }
            }
        }

        ClickArea* sing = nullptr;
        ClickArea* play = nullptr;
        HarmonyHub* hub = nullptr;
        Stop* stops[kStations] {};
        AnimKnob* echoTime = nullptr;
        int current = kVoice, frame = 0;
        Path mainWire;
        float wireLen = 0.0f, lamp = 0.0f, pulse = -1.0f, clock = 0.0f;
    };

    // v2.9 MIX: how notes come, ring and go (top), and the end of the chain from left to right (bottom)
    class MixPage : public Page
    {
    public:
        explicit MixPage (HarmonizerProcessor& p) : Page (p)
        {
            shape[0] = knob ("attack", "Attack", AnimKnob::Big, "How fast a note comes in");
            shape[1] = knob ("sustain", "Ring Time", AnimKnob::Big, "How long a held note goes on after you stop singing (all the way up = until you let go)");
            shape[2] = knob ("release", "Release", AnimKnob::Big, "How long a note fades after you let go of the key");
            shape[3] = knob ("chord_glide", "Glide", AnimKnob::Big, "Slide into the next chord instead of jumping");
            ring = add<Segments> (p, "ring_mode", StringArray { "Off", "Held notes", "+ Arp" }, true);
            ring->getProperties().set ("help", "What happens when you stop singing. Off: silence. Held notes: what you hold rings on. + Arp: the arp plays on as well.");
            single = add<Segments> (p, "single_note", StringArray { "Just that note", "Big" }, true);
            single->getProperties().set ("help", "One key alone: exactly that note, or Big with octaves, swell and shimmer. Chords always get the extra voices.");

            addBox ("Voices", { { "harmony", "Harmonies", "How loud the harmony voices are" }, { "steady", "Steady", "Evens out the volume swells of your singing. 0 = every loud and soft moment comes through" }, { "dry", "My Voice", "How much of your own voice you hear" } });
            addBox ("Space", { { "delay_mix", "Echo", "How loud the echoes are" }, { "reverb", "Reverb", "How much room you hear" } });
            addBox ("EQ", { { "mix_low", "Low", "Body and weight, below 130 Hz" }, { "mix_mid", "Mid", "Around 900 Hz: less = softer, more = closer" }, { "mix_high", "High", "Air and brightness, above 6 kHz" } });
            addBox ("Smooth", { { "mix_smooth", "Smooth", "Holds back harsh moments around 3 kHz, only when they stick out" } });
            addBox ("Glue", { { "mix_glue", "Glue", "Pulls the voices together, slow and gentle. The bar shows how much it turns down" } });
            addBox ("Stereo", { { "mix_width", "Width", "Lower = narrower. The bass always stays in the middle" } });
            addBox ("Output", { { "output", "Output", "Loudness of the whole plugin. The bars show left and right" } });
        }
        void resized() override
        {
            auto r = kContent;
            top = r.removeFromTop (216);
            r.removeFromTop (18);
            bottom = r;
            auto t = top.reduced (22, 16);
            t.removeFromTop (26);
            curve = t.removeFromLeft (320);
            t.removeFromLeft (24);
            auto seg = t.removeFromRight (290);
            t.removeFromRight (20);
            const int w = t.getWidth() / 4;
            for (int i = 0; i < 4; ++i) shape[i]->setBounds (t.getX() + i * w, t.getY() + 4, w, 138);
            ringLabel = seg.removeFromTop (18); seg.removeFromTop (4);
            ring->setBounds (seg.removeFromTop (38));
            seg.removeFromTop (14);
            singleLabel = seg.removeFromTop (18); seg.removeFromTop (4);
            single->setBounds (seg.removeFromTop (38));

            // seven boxes on one wire, as wide as their knobs need
            int count = 0; for (auto& b : boxes) count += (int) b.knobs.size();
            const int gap = 12, pad = 2, area = bottom.getWidth() - 44, cell = (area - gap * ((int) boxes.size() - 1) - 2 * pad * (int) boxes.size()) / count;
            int x = bottom.getX() + 22;
            for (auto& b : boxes)
            {
                b.rect = { x, bottom.getY() + 46, cell * (int) b.knobs.size() + 2 * pad, 192 };
                for (size_t i = 0; i < b.knobs.size(); ++i) b.knobs[i]->setBounds (x + pad + (int) i * cell, b.rect.getY() + 28, cell, 130);
                b.meter = Rectangle<int> (b.rect.getX() + 10, b.rect.getBottom() - 26, b.rect.getWidth() - 20, 14);
                x += b.rect.getWidth() + gap;
            }
        }
        void paint (Graphics& g) override
        {
            Theme::panel (g, top);
            auto h = top.reduced (22, 16).removeFromTop (18);
            text (g, "How notes come and go", h, Theme::sans (17.0f, true), Theme::accent);
            Theme::label (g, "WHEN YOU STOP SINGING", ringLabel);
            Theme::label (g, "ONE KEY PLAYS", singleLabel);
            paintCurve (g);

            Theme::panel (g, bottom);
            auto h2 = bottom.reduced (22, 14).removeFromTop (20);
            text (g, "The end of the chain", h2, Theme::sans (17.0f, true), Theme::accent);
            text (g, "everything passes through from left to right", h2, Theme::sans (13.0f), Theme::dim, Justification::centredRight);
            // the wire first, the boxes sit on it
            const float wy = (float) boxes.front().rect.getY() + 64.0f, x0 = (float) bottom.getX() + 8.0f, x1 = (float) bottom.getRight() - 8.0f;
            g.setColour (Theme::wire.interpolatedWith (Theme::wireLit, 0.35f)); g.drawLine (x0, wy, x1, wy, 3.0f);
            for (auto& b : boxes)
            {
                g.setColour (Theme::hub); g.fillRoundedRectangle (b.rect.toFloat(), 10.0f);
                g.setColour (Theme::line); g.drawRoundedRectangle (b.rect.toFloat().reduced (0.5f), 10.0f, 1.0f);
                text (g, b.name, b.rect.withHeight (26).translated (0, 3), Theme::sans (14.0f, true), Theme::soft, Justification::centred);
            }
            bar (g, boxes[4].meter.withSizeKeepingCentre (boxes[4].meter.getWidth(), 6), shownGlue / 6.0f, Theme::accent);
            auto m = boxes.back().meter;
            bar (g, m.removeFromTop (6), shownL, shownL > 0.93f ? Theme::orange : Theme::accent);
            bar (g, m.removeFromBottom (6), shownR, shownR > 0.93f ? Theme::orange : Theme::accent);
        }
        void tickPage (float dt) override
        {
            Page::tickPage (dt);
            // only what really changed is drawn again
            float now[4]; const char* ids[4] = { "attack", "sustain", "release", "ring_mode" };
            bool moved = false;
            for (int i = 0; i < 4; ++i) { auto* q = findParam (proc, ids[i]); now[i] = q != nullptr ? q->getValue() : 0.0f; if (std::abs (now[i] - shownShape[i]) > 0.0005f) moved = true; shownShape[i] = now[i]; }
            if (moved) repaint (curve.expanded (4));
            if (++frame % 2 != 0) return;
            auto level = [] (float v) { return jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (v, -60.0f) + 48.0f) / 48.0f); };
            const float l = level (proc.outShownL.load()), r = level (proc.outShownR.load()), gl = proc.glueShown.load();
            if (std::abs (l - shownL) > 0.004f || std::abs (r - shownR) > 0.004f) { shownL = l; shownR = r; repaint (boxes.back().meter.expanded (2)); }
            if (std::abs (gl - shownGlue) > 0.03f) { shownGlue = gl; repaint (boxes[4].meter.expanded (2)); }
        }
    private:
        struct Item { const char* id; const char* name; const char* help; };
        struct Box { String name; std::vector<AnimKnob*> knobs; Rectangle<int> rect, meter; };
        void addBox (const String& name, std::vector<Item> items)
        {
            Box b; b.name = name;
            for (auto& it : items) b.knobs.push_back (knob (it.id, it.name, AnimKnob::Big, it.help));
            boxes.push_back (b);
        }
        static void bar (Graphics& g, Rectangle<int> r, float v, Colour c)
        {
            const auto f = r.toFloat();
            g.setColour (Theme::track); g.fillRoundedRectangle (f, 2.0f);
            const float w = f.getWidth() * jlimit (0.0f, 1.0f, v);
            if (w > 1.0f) { g.setColour (c); g.fillRoundedRectangle (f.withWidth (w), 2.0f); }
        }
        // the life of one note: it comes in, you sing, it rings on, you let go
        void paintCurve (Graphics& g)
        {
            g.setColour (Theme::hub); g.fillRoundedRectangle (curve.toFloat(), 10.0f);
            g.setColour (Theme::line); g.drawRoundedRectangle (curve.toFloat().reduced (0.5f), 10.0f, 1.0f);
            const auto b = curve.reduced (12, 10).withTrimmedBottom (18).toFloat();
            const bool rings = shownShape[3] > 0.01f;
            const float a = 6.0f + 54.0f * shownShape[0], sing = 58.0f, rg = rings ? 34.0f + 56.0f * shownShape[1] : 14.0f, rl = 10.0f + 66.0f * shownShape[2];
            const float x0 = b.getX(), x1 = x0 + a, x2 = x1 + sing, x3 = x2 + rg, x4 = x3 + rl, yb = b.getBottom(), yt = b.getY() + 4.0f;
            const float hold = shownShape[1] > 0.995f ? 0.0f : 0.45f;               // how far it sinks while it rings
            const float y3 = rings ? yt + (yb - yt) * hold : yb;
            Path p;
            p.startNewSubPath (x0, yb);
            p.quadraticTo (x0 + a * 0.4f, yt, x1, yt);
            p.lineTo (x2, yt);
            p.quadraticTo (x2 + rg * 0.35f, y3, x3, y3);
            if (rings) p.quadraticTo (x3 + rl * 0.25f, yb, x4, yb);
            Path fill (p); fill.lineTo (rings ? x4 : x3, yb); fill.closeSubPath();
            g.setColour (Theme::accent.withAlpha (0.14f)); g.fillPath (fill);
            g.setColour (Theme::accent); g.strokePath (p, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (Theme::line);
            g.drawVerticalLine ((int) x2, yt, yb); if (rings) g.drawVerticalLine ((int) x3, yt, yb);
            const int ly = (int) yb + 5;
            text (g, "you sing", { (int) x0, ly, (int) (x2 - x0), 16 }, Theme::sans (12.0f), Theme::dim, Justification::centred);
            if (rings) text (g, "rings", { (int) x2, ly, (int) rg, 16 }, Theme::sans (12.0f), Theme::dim, Justification::centred);
            if (rings) text (g, "let go", { (int) x3 + 2, ly, 50, 16 }, Theme::sans (12.0f), Theme::dim);
        }

        AnimKnob* shape[4] {};
        Segments* ring = nullptr; Segments* single = nullptr;
        std::vector<Box> boxes;
        Rectangle<int> top, bottom, curve, ringLabel, singleLabel;
        float shownShape[4] { -1.0f, -1.0f, -1.0f, -1.0f }, shownL = 0.0f, shownR = 0.0f, shownGlue = 0.0f;
        int frame = 0;
    };

    //--------------------------------------------------------------------------
    class MainPage : public Page
    {
    public:
        explicit MainPage (HarmonizerProcessor& p) : Page (p)
        {
            const char* ids[] = { "blend", "harmony", "wah_mix", "tone", "chorus_mix", "delay_mix", "reverb", "shimmer" };
            const char* names[] = { "Blend", "Harmonies", "Env Filter", "Filter", "Motion", "Delay", "Reverb", "Shimmer" };
            for (int i = 0; i < 8; ++i) { knobs[i] = knob (ids[i], names[i]); knobs[i]->setCaption ("E" + String (i + 1)); }
            for (int i = 0; i < 8; ++i) { wknobs[i] = knob (WeirdKnobs::paramId (i), WeirdKnobs::name (i)); wknobs[i]->setCaption ("E" + String (i + 1) + " mix"); }
            bank = add<Segments> (p, "knob_bank", StringArray { "SOUND", "WEIRD" }, true);
            myVoice = knob ("dry", "My Voice");
            myVoice->setCaption ("0 = 100 % wet");
            swell = add<Fader> (p, "swell", "Harmony Swell", "F1");
            for (int i = 0; i < 8; ++i) faders[i] = add<Fader> (p, WeirdKnobs::intensityId (i), WeirdKnobs::name (i), "F" + String (i + 2) + "  intensity");
        }
        void resized() override
        {
            auto r = kContent;
            auto top = r.removeFromTop (96);
            meterRect = top.removeFromRight (240);
            top.removeFromRight (16);
            voiceRect = top;
            r.removeFromTop (20);
            knobRect = r;
            auto k = r.reduced (22, 18);
            k.removeFromTop (24);
            auto strip = k.removeFromBottom (168);
            k.removeFromBottom (6);
            // column 0: your voice (knob) and the harmony swell (fader 1); columns 1-8: the KeyLab knobs over their faders
            const int col0 = 132;
            auto c0 = k.removeFromLeft (col0);
            myVoice->setBounds (c0.reduced (2, 0));
            const int w = k.getWidth() / 8;
            for (int i = 0; i < 8; ++i) knobs[i]->setBounds (k.getX() + i * w + 4, k.getY(), w - 8, k.getHeight());
            for (int i = 0; i < 8; ++i) wknobs[i]->setBounds (knobs[i]->getBounds());
            {
                auto head = knobRect.reduced (22, 18).removeFromTop (16);
                bank->setBounds (head.withSizeKeepingCentre (220, 28).withX (head.getCentreX() - 110));
            }
            stripRect = strip;
            strip.removeFromTop (10);
            faderHead = strip.removeFromTop (16);
            strip.removeFromTop (4);
            swell->setBounds (strip.removeFromLeft (col0).reduced (14, 0));
            for (int i = 0; i < 8; ++i) faders[i]->setBounds (strip.getX() + i * w + 14, strip.getY(), w - 28, strip.getHeight());
        }
        void paint (Graphics& g) override
        {
            Theme::panel (g, voiceRect, 16.0f);
            Theme::label (g, "VOICES", voiceRect.withTrimmedLeft (22).withWidth (80));
            auto v = voiceRect.withTrimmedLeft (110).reduced (12, 0);
            const int w = v.getWidth() / 8;
            for (int i = 0; i < 8; ++i)
            {
                const int n = proc.voiceNotes[(size_t) i].load();
                auto s = Rectangle<int> (v.getX() + i * w + 6, v.getCentreY() - 14, w - 12, 6);
                if (n >= 0)
                {
                    g.setColour (Theme::accent.withAlpha (0.25f)); g.fillRoundedRectangle (s.toFloat().expanded (2.0f, 3.0f), 4.0f);
                    g.setColour (Theme::accent);
                }
                else g.setColour (Theme::track);
                g.fillRoundedRectangle (s.toFloat(), 3.0f);
                text (g, noteName (n), { s.getX(), s.getBottom() + 8, s.getWidth(), 16 }, Theme::mono (12.0f),
                      n >= 0 ? Theme::text : Theme::mute, Justification::centred);
            }
            Theme::panel (g, meterRect, 16.0f);
            auto m = meterRect.reduced (20, 14);
            Theme::label (g, "INPUT", m.removeFromTop (16));
            const float lvl = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (proc.inputLevel.load(), -60.0f) + 60.0f) / 60.0f);
            auto b1 = m.removeFromTop (12).withSizeKeepingCentre (m.getWidth(), 8).toFloat();
            g.setColour (Theme::track); g.fillRoundedRectangle (b1, 4.0f);
            g.setColour (lvl > 0.92f ? Theme::orange : Theme::violet); g.fillRoundedRectangle (b1.withWidth (b1.getWidth() * lvl), 4.0f);
            m.removeFromTop (8);
            Theme::label (g, "AFTERTOUCH", m.removeFromTop (16));
            auto b2 = m.removeFromTop (12).withSizeKeepingCentre (m.getWidth(), 8).toFloat();
            g.setColour (Theme::track); g.fillRoundedRectangle (b2, 4.0f);
            g.setColour (Theme::accent); g.fillRoundedRectangle (b2.withWidth (b2.getWidth() * jlimit (0.0f, 1.0f, proc.aftertouchShown.load())), 4.0f);

            Theme::panel (g, knobRect, 20.0f);
            auto h = knobRect.reduced (22, 18).removeFromTop (16);
            Theme::label (g, "KEYLAB KNOBS 1-8", h.withTrimmedLeft (132));
            text (g, weirdShown ? String ("knob = mix  ") + String (CharPointer_UTF8 ("\xc2\xb7")) + "  0 = off"
                                : String ("right-click a knob = MIDI learn"),
                  h, Theme::sans (12.0f), Theme::dim, Justification::centredRight);
            g.setColour (Theme::line); g.fillRect (stripRect.getX(), stripRect.getY(), stripRect.getWidth(), 1);
            Theme::label (g, "KEYLAB FADERS 1-9", faderHead);
            text (g, String::fromUTF8 (WeirdKnobs::help (hoverHelp)), faderHead.withTrimmedLeft (150), Theme::sans (12.0f), Theme::dim, Justification::centredRight);
        }
        void tickPageExtra()
        {
            // knob bank: SOUND = the 8 sound knobs, WEIRD = 8 crazy effects (the KeyLab encoders follow)
            const bool weird = proc.apvts.getRawParameterValue ("knob_bank")->load() > 0.5f;
            if (weird != weirdShown || first)
            {
                first = false; weirdShown = weird;
                for (int i = 0; i < 8; ++i) { knobs[i]->setVisible (! weird); wknobs[i]->setVisible (weird); }
                repaint (knobRect);
            }
            // a fader is dimmed while its effect is off (mix knob at 0)
            for (int i = 0; i < 8; ++i)
                faders[i]->setDimmed (proc.apvts.getRawParameterValue (WeirdKnobs::paramId (i))->load() < 0.001f);
            // the help line shows the effect under the mouse (or the one you moved last)
            int hh = hoverHelp;
            for (int i = 0; i < 8; ++i) if (wknobs[i]->isMouseOverOrDragging() || faders[i]->isMouseOverOrDragging()) hh = i;
            if (hh != hoverHelp) { hoverHelp = hh; repaint (faderHead); }
        }
        void tickPage (float dt) override
        {
            Page::tickPage (dt);
            tickPageExtra();
            if (++frame % 2 == 0) { repaint (voiceRect); repaint (meterRect); }
        }
    private:
        AnimKnob* knobs[8] {};
        AnimKnob* wknobs[8] {};
        AnimKnob* myVoice = nullptr;
        Fader* swell = nullptr;
        Fader* faders[8] {};
        Segments* bank = nullptr;
        bool weirdShown = false, first = true; int hoverHelp = 0;
        Rectangle<int> voiceRect, meterRect, knobRect, stripRect, faderHead;
        int frame = 0;
    };

    //--------------------------------------------------------------------------
    // CHOIR: how the harmonies are built (voicing, glide, swell) and how they sound (character, breath)
    class ChoirPage : public Page
    {
    public:
        explicit ChoirPage (HarmonizerProcessor& p) : Page (p)
        {
            voicing = add<Segments> (p, "voicing", StringArray { "Close", "Bass " + String (CharPointer_UTF8 ("\xe2\x86\x93")), "Top " + String (CharPointer_UTF8 ("\xe2\x86\x91")),
                                                                 "Bass + Top", "Spread" });
            glide = knob ("chord_glide", "Chord Glide", AnimKnob::Inline, "slide into the next chord");
            glideMode = add<Segments> (p, "glide_mode", StringArray { "Always", "Legato" }, true);
            swell = knob ("swell", "Harmony Swell", AnimKnob::Inline, "the chord grows: bass, top, 9th, 7th, octave");
            humanize = knob ("humanize", "Humanize", AnimKnob::Inline, "loose timing, drift, own vibrato");
            charSw = add<Switch> (p, "character_on");
            character = knob ("character", "Voice Character", AnimKnob::Inline, "every voice another singer, softer top");
            breathSw = add<Switch> (p, "breath_on");
            breath = knob ("breath", "Breath", AnimKnob::Inline, "airy breath on the harmonies (try it)");
        }
        void resized() override
        {
            auto r = kContent;
            leftRect = r.removeFromLeft ((r.getWidth() - 18) / 2);
            r.removeFromLeft (18);
            rightRect = r;
            auto l = leftRect.reduced (22, 18);
            l.removeFromTop (28);
            voicingLabel = l.removeFromTop (18); l.removeFromTop (6);
            voicing->setBounds (l.removeFromTop (40));
            l.removeFromTop (22);
            glideLabel = l.removeFromTop (18); l.removeFromTop (4);
            auto gr = l.removeFromTop (70);
            glide->setBounds (gr.removeFromLeft (gr.getWidth() / 2));
            glideMode->setBounds (gr.withSizeKeepingCentre (gr.getWidth() - 10, 40));
            l.removeFromTop (18);
            swell->setBounds (l.removeFromTop (70));
            l.removeFromTop (8);
            humanize->setBounds (l.removeFromTop (70));

            auto c = rightRect.reduced (22, 18);
            c.removeFromTop (28);
            auto row = [&] (Switch* sw, AnimKnob* k, Rectangle<int>& rowRect)
            {
                rowRect = c.removeFromTop (96);
                c.removeFromTop (14);
                auto in = rowRect.reduced (16, 12);
                sw->setBounds (in.removeFromLeft (44).withSizeKeepingCentre (44, 24));
                in.removeFromLeft (16);
                k->setBounds (in);
            };
            row (charSw, character, charRect);
            row (breathSw, breath, breathRect);
            noteRect = c.removeFromTop (90);
        }
        void paint (Graphics& g) override
        {
            Theme::panel (g, leftRect);
            auto h = leftRect.reduced (22, 18).removeFromTop (16);
            Theme::label (g, "CHORD", h, Theme::soft);
            text (g, "how the harmonies are built", h, Theme::sans (12.0f), Theme::dim, Justification::centredRight);
            Theme::label (g, "VOICING", voicingLabel);
            text (g, "extra voices: an octave below / above, or open", voicingLabel, Theme::sans (12.0f), Theme::dim, Justification::centredRight);
            Theme::label (g, "CHORD GLIDE", glideLabel);
            text (g, "Legato = only when the chords overlap", glideLabel, Theme::sans (12.0f), Theme::dim, Justification::centredRight);

            Theme::panel (g, rightRect);
            auto h2 = rightRect.reduced (22, 18).removeFromTop (16);
            Theme::label (g, "COLOUR OF THE VOICES", h2, Theme::soft);
            text (g, "switch off to compare", h2, Theme::sans (12.0f), Theme::dim, Justification::centredRight);
            Theme::panel (g, charRect, 14.0f, Theme::card2);
            Theme::panel (g, breathRect, 14.0f, Theme::card2);
            para (g, "Voice Character gives every harmony voice its own singer: lower voices get a deeper, darker colour, "
                     "higher ones a lighter one. That also takes the harsh edge off.\nBreath adds soft air, like singing close to the mic.",
                  noteRect.reduced (4, 6), Theme::sans (12.5f), Theme::dim);
        }
        void tickPage (float dt) override
        {
            Page::tickPage (dt);
            const bool off = proc.apvts.getRawParameterValue ("chord_glide")->load() < 0.005f;
            if (off != glideOff) { glideOff = off; glideMode->setAlpha (off ? 0.4f : 1.0f); }
            character->setDimmed (! charSw->isOn());
            breath->setDimmed (! breathSw->isOn());
        }
    private:
        Segments* voicing = nullptr; Segments* glideMode = nullptr;
        AnimKnob* glide = nullptr; AnimKnob* swell = nullptr; AnimKnob* humanize = nullptr;
        Switch* charSw = nullptr; Switch* breathSw = nullptr;
        AnimKnob* character = nullptr; AnimKnob* breath = nullptr;
        bool glideOff = false;
        Rectangle<int> leftRect, rightRect, voicingLabel, glideLabel, charRect, breathRect, noteRect;
    };

    //--------------------------------------------------------------------------
    class VoicePage : public Page
    {
    public:
        explicit VoicePage (HarmonizerProcessor& p) : Page (p)
        {
            in[0] = knob ("input", "Input Gain");
            in[1] = knob ("sens", "Sensitivity");
            in[2] = knob ("gate", "Noise Gate");
            in[3] = knob ("low_cut", "Low Cut");
            in[4] = knob ("voice_clean", "Voice Clean");
            ring = add<Segments> (p, "ring_mode", StringArray { "Off", "Held notes", "Held + Arp" }, true);
            lowest = add<Segments> (p, "lowest", StringArray { "E2 bass", "A2", "D3", "G3 high" });
            timing = add<Segments> (p, "dry_timing", StringArray { "Direct (live)", "Aligned" }, true);
            midiOut = add<Segments> (p, "midi_out", StringArray { "Off", "Melody", "+ Harmonies" }, true);
            latency = add<Segments> (p, "latency_mode", StringArray { "Normal", "Low" }, true);
            const char* ids[] = { "formant", "consonants", "follow", "leveling", "warmth", "width", "suboct", "humanize", "attack", "release", "sustain", "dry", "output" };
            const char* names[] = { "Formant", "Consonants", "Follow Pitch", "Leveling", "Warmth", "Width", "Octave Down", "Humanize", "Attack", "Release", "Ring Time", "My Voice", "Output" };
            const char* helps[] = { "down = darker, up = brighter", "S, T, K and breath", "copies your vibrato and bends", "evens out loud and soft",
                                    "more low-end body", "spread left / right", "extra voice an octave below", "loose timing, drift, vibrato",
                                    "fade-in of each voice", "fade-out after you let go", "how long a chord rings while you hold it (all the way up = until you let go)", "your own voice (0 = only harmonies)", "master level" };
            for (int i = 0; i < numCh; ++i) ch[i] = knob (ids[i], names[i], AnimKnob::Inline, helps[i]);
        }
        void resized() override
        {
            auto r = kContent;
            leftRect = r.removeFromLeft (420);
            r.removeFromLeft (18);
            rightRect = r;
            auto l = leftRect.reduced (20, 18);
            l.removeFromTop (24);
            meterRect = l.removeFromTop (40);
            l.removeFromTop (28);
            auto kr = l.removeFromTop (126);
            const int w = kr.getWidth() / 5;
            for (int i = 0; i < 5; ++i) in[i]->setBounds (kr.getX() + i * w, kr.getY(), w, kr.getHeight());
            l.removeFromTop (14);
            lowLabel = l.removeFromTop (18); l.removeFromTop (6);
            lowest->setBounds (l.removeFromTop (40));
            l.removeFromTop (14);
            timeLabel = l.removeFromTop (18); l.removeFromTop (6);
            timing->setBounds (l.removeFromTop (40));
            l.removeFromTop (14);
            auto lab = l.removeFromTop (18); l.removeFromTop (6);
            auto row = l.removeFromTop (40);
            midiLabel = lab.removeFromLeft (lab.getWidth() * 3 / 5); latLabel = lab.withTrimmedLeft (12);
            midiOut->setBounds (row.removeFromLeft (row.getWidth() * 3 / 5));
            latency->setBounds (row.withTrimmedLeft (12));

            auto c = rightRect.reduced (20, 18);
            c.removeFromTop (24);
            const int cw = c.getWidth() / 3, chh = c.getHeight() / 5;
            for (int i = 0; i < numCh; ++i)
                ch[i]->setBounds (c.getX() + (i % 3) * cw + 4, c.getY() + (i / 3) * chh + 2, cw - 8, chh - 4);
            auto rg = Rectangle<int> (c.getX() + cw + 10, c.getY() + 4 * chh + 8, 2 * cw - 14, chh - 12);
            ringLabel = rg.removeFromTop (18); rg.removeFromTop (4);
            ring->setBounds (rg.removeFromTop (38));
        }
        void paint (Graphics& g) override
        {
            Theme::panel (g, leftRect);
            auto h = leftRect.reduced (20, 18).removeFromTop (16);
            Theme::label (g, "INPUT", h, Theme::soft);
            text (g, "set once, applies to all presets", h, Theme::sans (12.0f), Theme::dim, Justification::centredRight);
            // LED meter with the gate and detection marks
            g.setColour (Theme::hub); g.fillRoundedRectangle (meterRect.toFloat(), 10.0f);
            auto seg = meterRect.reduced (8, 9);
            const float lvlDb = Decibels::gainToDecibels (proc.inputLevel.load(), -80.0f);
            const int n = 32; const float sw = ((float) seg.getWidth() - 3.0f * (n - 1)) / (float) n;
            for (int i = 0; i < n; ++i)
            {
                const float db = -80.0f + 80.0f * (float) (i + 1) / (float) n;
                const bool litSeg = db <= lvlDb + 2.5f;
                const Colour c = ! litSeg ? Theme::track : (db > -12.0f ? Theme::orange : (db < -50.0f ? Theme::violet : Theme::accent));
                g.setColour (c);
                g.fillRoundedRectangle ((float) seg.getX() + (float) i * (sw + 3.0f), (float) seg.getY(), sw, (float) seg.getHeight(), 3.0f);
            }
            auto mark = [&] (float db, Colour c)
            {
                const float x = (float) seg.getX() + (float) seg.getWidth() * jlimit (0.0f, 1.0f, (db + 80.0f) / 80.0f);
                g.setColour (c); g.fillRect (x - 1.0f, (float) meterRect.getY() + 4.0f, 2.0f, (float) meterRect.getHeight() - 8.0f);
            };
            mark (proc.apvts.getRawParameterValue ("gate")->load(), Theme::orange);
            mark (-30.0f - 60.0f * proc.apvts.getRawParameterValue ("sens")->load() * 0.01f, Theme::text);
            auto leg = meterRect.translated (0, 46).withHeight (16);
            text (g, "|  gate cuts below", leg, Theme::sans (12.0f), Theme::orange);
            text (g, "|  singing detected above", leg.withTrimmedLeft (150), Theme::sans (12.0f), Theme::soft);
            Theme::label (g, "LOWEST NOTE YOU SING", lowLabel);
            Theme::label (g, "MY VOICE TIMING", timeLabel);
            Theme::label (g, "MIDI OUT", midiLabel);
            Theme::label (g, "LATENCY", latLabel);

            Theme::panel (g, rightRect);
            Theme::label (g, "VOICE CHARACTER", rightRect.reduced (20, 18).removeFromTop (16), Theme::soft);
            Theme::label (g, "RING OUT", ringLabel);
            text (g, "after you stop singing", ringLabel, Theme::sans (12.0f), Theme::dim, Justification::centredRight);
        }
        void tickPage (float dt) override { Page::tickPage (dt); if (++frame % 2 == 0) repaint (meterRect); }
    private:
        static constexpr int numCh = 13;
        AnimKnob* in[5] {}; AnimKnob* ch[numCh] {}; Segments* ring = nullptr; Rectangle<int> ringLabel;
        Segments* lowest = nullptr; Segments* timing = nullptr; Segments* midiOut = nullptr; Segments* latency = nullptr;
        Rectangle<int> leftRect, rightRect, meterRect, lowLabel, timeLabel, midiLabel, latLabel;
        int frame = 0;
    };

    //--------------------------------------------------------------------------
    class VocoderPage : public Page
    {
    public:
        explicit VocoderPage (HarmonizerProcessor& p) : Page (p)
        {
            carriers = add<CarrierList> (p);
            blend = knob ("blend", "Blend", AnimKnob::Ring);
            const char* ids[] = { "voc_shift", "voc_sib", "voc_resp", "voc_width" };
            const char* names[] = { "Formant", "Sibilance", "Smooth", "Width" };
            for (int i = 0; i < 4; ++i) k[i] = knob (ids[i], names[i]);
            for (auto& b : bars) b = 0.0f;
        }
        void resized() override
        {
            auto r = kContent;
            carriers->setBounds (r.removeFromLeft (250));
            r.removeFromLeft (20);
            rightRect = r.removeFromRight (300);
            r.removeFromRight (20);
            centreRect = r;
            blend->setBounds (Rectangle<int> (230, 230).withCentre (centreRect.getCentre().translated (0, -8)));
            auto kr = rightRect.reduced (16, 30);
            const int w = kr.getWidth() / 2, h = kr.getHeight() / 2;
            for (int i = 0; i < 4; ++i) k[i]->setBounds (kr.getX() + (i % 2) * w + 4, kr.getY() + (i / 2) * h + 4, w - 8, h - 8);
        }
        void paint (Graphics& g) override
        {
            Theme::panel (g, centreRect, 24.0f);
            Theme::panel (g, rightRect, 24.0f);
            const auto c = blend->getBounds().getCentre().toFloat();
            const int n = 40;
            for (int i = 0; i < n; ++i)
            {
                const float a = degreesToRadians (-150.0f + 300.0f * (float) i / (float) (n - 1));
                const float len = 10.0f + bars[(size_t) i] * 62.0f;
                const float r0 = 128.0f;
                g.setColour (bars[(size_t) i] > 0.55f ? Theme::accent : Colour (0xff4a3f33));
                g.drawLine (Line<float> (onCircle (c, r0, a), onCircle (c, r0 + len, a)), 8.0f);
            }
            text (g, "ring = what your voice is shaping right now", centreRect.removeFromBottom (34), Theme::sans (12.0f), Theme::dim, Justification::centred);
        }
        void tickPage (float dt) override
        {
            Page::tickPage (dt);
            for (int i = 0; i < 40; ++i)
            {
                const float pos = (float) i * 19.0f / 39.0f;
                const int b0 = (int) pos; const float fr = pos - (float) b0;
                const float lv = proc.bandLevels[(size_t) b0].load() * (1.0f - fr) + proc.bandLevels[(size_t) jmin (19, b0 + 1)].load() * fr;
                const float t = jlimit (0.0f, 1.0f, std::sqrt (lv) * 2.4f);
                bars[(size_t) i] += (t - bars[(size_t) i]) * jmin (1.0f, dt * (t > bars[(size_t) i] ? 30.0f : 8.0f));
            }
            if (++frame % 2 == 0) repaint (centreRect);
        }
    private:
        CarrierList* carriers = nullptr; AnimKnob* blend = nullptr; AnimKnob* k[4] {};
        Rectangle<int> centreRect, rightRect;
        std::array<float, 40> bars {};
        int frame = 0;
    };

    //--------------------------------------------------------------------------
    class ArpPage : public Page
    {
    public:
        explicit ArpPage (HarmonizerProcessor& p) : Page (p)
        {
            modes = add<ModeCards> (p);
            rows[0] = add<Segments> (p, "arp_rate", StringArray { "1/4", "1/8", "1/16", "1/4 T", "1/8 T", "1/16 T" });
            rows[1] = add<Segments> (p, "arp_order", StringArray { "Up", "Down", "Up-Down", "Down-Up", "Crawl", "Out-In", "In-Out", "Random", "Played" });
            rows[2] = add<Segments> (p, "arp_style", StringArray { "Pluck", "Legato", "Swell" });
            rows[3] = add<Segments> (p, "arp_oct", StringArray { "1", "2", "3" });
            rows[4] = add<Segments> (p, "tempo_src", StringArray { "Host", "Own" });
            bpm = add<NumberBox> (p, "bpm", "BPM");
            tap = add<TextButton> ("TAP");
            tap->onClick = [&p] { p.tapTempo(); };
            const char* ids[] = { "arp_gate", "arp_release", "arp_spread", "arp_steps" };
            const char* names[] = { "Gate", "Release", "Spread", "Loop" };
            for (int i = 0; i < 4; ++i) k[i] = knob (ids[i], names[i], AnimKnob::Inline);
        }
        void resized() override
        {
            auto r = kContent;
            modes->setBounds (r.removeFromLeft (270).withTrimmedTop (24));
            r.removeFromLeft (20);
            panel = r;
            auto in = r.reduced (24, 6);
            auto kr = in.removeFromBottom (86);
            const int rh = in.getHeight() / 5;
            static const int widths[] = { 470, 650, 300, 220, 160 };
            for (int i = 0; i < 5; ++i)
            {
                auto row = in.removeFromTop (rh);
                rowRects[i] = row;
                auto ctl = row.withTrimmedLeft (160);
                rows[i]->setBounds (ctl.withWidth (jmin (ctl.getWidth(), widths[i])).withSizeKeepingCentre (jmin (ctl.getWidth(), widths[i]), 38));
                if (i == 4)
                {
                    auto rest = ctl.withTrimmedLeft (widths[4] + 16);
                    bpm->setBounds (rest.removeFromLeft (130).withSizeKeepingCentre (130, 38));
                    rest.removeFromLeft (8);
                    tap->setBounds (rest.removeFromLeft (70).withSizeKeepingCentre (70, 38));
                }
            }
            const int w = kr.getWidth() / 4;
            for (int i = 0; i < 4; ++i) k[i]->setBounds (kr.getX() + i * w, kr.getY() + 8, w - 8, kr.getHeight() - 12);
        }
        void paint (Graphics& g) override
        {
            Theme::label (g, "MODE", kContent.withWidth (270).withHeight (16));
            Theme::panel (g, panel, 22.0f);
            static const char* labels[] = { "Rate", "Order", "Sound", "Octaves", "Tempo" };
            static const char* hints[] = { "note speed", "which voice first", "shape of each note", "range upwards", "clock source" };
            const float a = modes->current() == 0 ? 0.35f : 1.0f;
            for (int i = 0; i < 5; ++i)
            {
                auto row = rowRects[i];
                g.setColour (Theme::line); g.fillRect (row.getX(), row.getBottom() - 1, row.getWidth(), 1);
                text (g, labels[i], { row.getX(), row.getCentreY() - 18, 150, 20 }, Theme::sans (15.0f, true), Theme::text.withAlpha (a));
                text (g, hints[i], { row.getX(), row.getCentreY() + 2, 150, 16 }, Theme::sans (12.0f), Theme::dim.withAlpha (a));
            }
        }
        void tickPage (float dt) override
        {
            Page::tickPage (dt);
            const bool off = modes->current() == 0;
            const float a = off ? 0.35f : 1.0f;
            if (a != alpha)
            {
                alpha = a;
                for (auto* s : rows) s->setAlpha (a);
                for (auto* kk : k) kk->setAlpha (a);
                bpm->setAlpha (a); tap->setAlpha (a);
                repaint();
            }
            const bool own = proc.apvts.getRawParameterValue ("tempo_src")->load() > 0.5f;
            bpm->setEnabled (own);
        }
    private:
        ModeCards* modes = nullptr; Segments* rows[5] {}; NumberBox* bpm = nullptr; TextButton* tap = nullptr; AnimKnob* k[4] {};
        Rectangle<int> panel, rowRects[5];
        float alpha = -1.0f;
    };

    //--------------------------------------------------------------------------
    class EffectsPage : public Page
    {
    public:
        explicit EffectsPage (HarmonizerProcessor& p) : Page (p)
        {
            addRow (true,  "Env Filter", "wah_on",     { { "wah_mix", "Mix" }, { "wah_sens", "Sensitivity" }, { "wah_range", "Range" } });
            addRow (true,  "Filter",     "tone_on",    { { "tone", "Cutoff" }, { "tone_res", "Resonance" }, { "warmth", "Warmth" } });
            addRow (true,  "Chorus",     "chorus_on",  { { "chorus_mix", "Mix" }, { "chorus_rate", "Rate" }, { "chorus_depth", "Depth" } });
            addRow (true,  "Phaser",     "phaser_on",  { { "phaser_mix", "Mix" }, { "phaser_rate", "Rate" }, { "phaser_depth", "Depth" } });
            addRow (true,  "Tremolo",    "trem_on",    { { "trem_depth", "Depth" }, { "trem_rate", "Rate" }, { "trem_shape", "Shape" } });
            addRow (true,  "Lo-Fi",      "lofi_on",    { { "lofi_mix", "Mix" }, { "lofi_amount", "Dirt" }, { "lofi_bw", "Bandwidth" } });
            addRow (false, "Delay",      "delay_on",   { { "delay_mix", "Mix" }, { "delay_sync", "Sync" }, { "feedback", "Feedback" }, { "delay_time", "Free time" } });
            addRow (false, "Reverb",     "reverb_on",  { { "reverb", "Mix" }, { "size", "Size" }, { "rev_damp", "Damping" }, { "rev_pre", "Pre-delay" } });
            addRow (false, "Shimmer",    "shimmer_on", { { "shimmer", "Mix" }, { "shim_int", "Interval" }, { "shim_decay", "Decay" }, { "shim_tone", "Tone" } });
        }
        void resized() override
        {
            auto r = kContent;
            const int lw = (int) ((float) r.getWidth() * 0.58f);
            leftCol = r.removeFromLeft (lw);
            r.removeFromLeft (18);
            rightCol = r;
            layoutCol (true, leftCol.withTrimmedTop (24));
            layoutCol (false, rightCol.withTrimmedTop (24));
        }
        void paint (Graphics& g) override
        {
            auto lh = leftCol.withHeight (16).withTrimmedLeft (4);
            Theme::label (g, "COLOUR", lh, Theme::soft);
            text (g, "harmonies only - your solo voice stays clean", lh, Theme::sans (12.0f), Theme::dim, Justification::centredRight);
            auto rh = rightCol.withHeight (16).withTrimmedLeft (4);
            Theme::label (g, "SPACE", rh, Theme::soft);
            text (g, "on everything", rh, Theme::sans (12.0f), Theme::dim, Justification::centredRight);
            for (auto& row : fx)
            {
                Theme::panel (g, row.rect, 14.0f);
                text (g, row.name, row.nameRect, Theme::sans (15.0f, true), row.sw->isOn() ? Theme::text : Colour (0xff6e604e));
            }
        }
        void tickPage (float dt) override
        {
            Page::tickPage (dt);
            for (auto& row : fx)
            {
                const bool on = row.sw->isOn();
                if (on != row.wasOn) { row.wasOn = on; for (auto* kk : row.knobs) kk->setDimmed (! on); repaint (row.nameRect); }
            }
        }
    private:
        struct Row { bool left; String name; Switch* sw; std::vector<AnimKnob*> knobs; Rectangle<int> rect, nameRect; bool wasOn = true; };
        void addRow (bool left, const String& name, const String& onId, std::vector<std::pair<const char*, const char*>> ks)
        {
            Row r; r.left = left; r.name = name; r.sw = add<Switch> (proc, onId);
            for (auto& kv : ks) r.knobs.push_back (knob (kv.first, kv.second, AnimKnob::Inline));
            r.wasOn = ! r.sw->isOn();
            fx.push_back (r);
        }
        void layoutCol (bool left, Rectangle<int> area)
        {
            int count = 0; for (auto& row : fx) if (row.left == left) ++count;
            const int gap = 6, h = (area.getHeight() - gap * (count - 1)) / count;
            int y = area.getY();
            for (auto& row : fx)
            {
                if (row.left != left) continue;
                row.rect = { area.getX(), y, area.getWidth(), h };
                y += h + gap;
                auto in = row.rect.reduced (14, 4);
                row.sw->setBounds (in.removeFromLeft (44));
                in.removeFromLeft (8);
                row.nameRect = in.removeFromLeft (left ? 104 : 80);
                const int n = (int) row.knobs.size();
                const int cols = left ? n : 2, rws = left ? 1 : 2;
                const int kw = in.getWidth() / cols, kh = in.getHeight() / rws;
                for (int i = 0; i < n; ++i)
                    row.knobs[(size_t) i]->setBounds (in.getX() + (i % cols) * kw, in.getY() + (i / cols) * kh, kw - 4, kh);
            }
        }
        std::vector<Row> fx;
        Rectangle<int> leftCol, rightCol;
    };

    //--------------------------------------------------------------------------
    class PadsPage : public Page
    {
    public:
        explicit PadsPage (HarmonizerProcessor& p) : Page (p)
        {
            for (int i = 0; i < PadFx::Count; ++i) pads[i] = add<PadCell> (p, i);
            latch = add<Segments> (p, "pad_latch", StringArray { "Hold", "Latch" }, true);
            glide = add<Bar> (p, "glide_time");
        }
        void resized() override
        {
            auto r = kContent;
            side = r.removeFromRight (260);
            r.removeFromRight (20);
            const int w = r.getWidth() / 4, h = r.getHeight() / 3;
            for (int i = 0; i < PadFx::Count; ++i) pads[i]->setBounds (r.getX() + (i % 4) * w + 5, r.getY() + (i / 4) * h + 5, w - 10, h - 10);
            auto s = side;
            behRect = s.removeFromTop (150); s.removeFromTop (12);
            glideRect = s.removeFromTop (100); s.removeFromTop (12);
            learnRect = s.removeFromTop (110);
            latch->setBounds (behRect.reduced (16).withTrimmedTop (26).withHeight (40));
            glide->setBounds (glideRect.reduced (16).withTrimmedTop (28).withHeight (20));
        }
        void paint (Graphics& g) override
        {
            Theme::panel (g, behRect, 16.0f); Theme::panel (g, glideRect, 16.0f); Theme::panel (g, learnRect, 16.0f);
            Theme::label (g, "PAD BEHAVIOUR", behRect.reduced (16).withHeight (16));
            const bool l = latch->current() == 1;
            text (g, l ? "Tap once = on, tap again = off." : "Effect is on while you hold the pad. Freeze: tap on, tap off.",
                  behRect.reduced (16).withTrimmedTop (76).withHeight (40), Theme::sans (13.0f), Theme::dim, Justification::topLeft);
            Theme::label (g, "GLIDE TIME", glideRect.reduced (16).withHeight (16));
            text (g, AnimKnob::valueText (proc.apvts.getParameter ("glide_time")), glideRect.reduced (16).withTrimmedTop (54).withHeight (16),
                  Theme::mono (12.0f), Theme::dim);
            Theme::label (g, "LEARN", learnRect.reduced (16).withHeight (16));
            para (g, "Right-click a pad > Learn > hit the pad on your KeyLab. Default: MIDI channel 10, from C1 upwards.",
                  learnRect.reduced (16).withTrimmedTop (24), Theme::sans (13.0f), Theme::soft);
        }
        void tickPage (float dt) override
        {
            Page::tickPage (dt);
            const int l = latch->current();
            if (l != shownLatch) { shownLatch = l; repaint (behRect); }
            if (++frame % 6 == 0) repaint (glideRect);
        }
    private:
        PadCell* pads[PadFx::Count] {}; Segments* latch = nullptr; Bar* glide = nullptr;
        Rectangle<int> side, behRect, glideRect, learnRect;
        int shownLatch = -1, frame = 0;
    };

    //--------------------------------------------------------------------------
    class AtVelPage : public Page
    {
    public:
        explicit AtVelPage (HarmonizerProcessor& p) : Page (p)
        {
            atOn = add<Switch> (p, "at_on");
            atResp = add<Bar> (p, "at_response");
            velCurve = add<Bar> (p, "vel_curve");
            addRow (true, "Swell", "at_swell_on", "at_swell", "chord gets louder");
            addRow (true, "Shimmer", "at_shimmer_on", "at_shimmer", "octave sparkle on top");
            addRow (true, "Reverb", "at_reverb_on", "at_reverb", "more space");
            addRow (true, "Filter", "at_filter_on", "at_filter", "sound opens up");
            addRow (true, "Vibrato", "at_vib_on", "at_vib", "voices wobble");
            addRow (true, "Detune", "at_detune_on", "at_detune", "wider, floating");
            addRow (true, "Formant", "at_formant_on", "at_formant", "vowel colour shifts");
            addRow (false, "Volume", "", "velocity", "hard = louder");
            addRow (false, "Brightness", "vel_bright_on", "vel_bright", "hard = brighter");
            addRow (false, "Soft attack", "vel_attack_on", "vel_attack", "soft = fades in");
            addRow (false, "Echo send", "vel_send_on", "vel_send", "hard = into the delay");
            addRow (false, "Pitch bend", "", "bend_range", "wheel: 1 to 12 semitones");
            addRow (false, "Modulation", "", "mod_depth", "wheel: how much");
            {
                Row r; r.at = false; r.name = "Mod wheel";
                r.seg = add<Segments> (proc, "mod_target", StringArray { "Vibrato", "Chorus", "Filter", "Space" });
                rowsV.push_back (r);
            }
        }
        void resized() override
        {
            auto r = kContent;
            const int w = (r.getWidth() - 18) / 2;
            cols[0] = r.removeFromLeft (w); r.removeFromLeft (18); cols[1] = r;
            for (int c = 0; c < 2; ++c)
            {
                auto in = cols[c].reduced (20, 18);
                head[c] = in.removeFromTop (40);
                live[c] = in.removeFromTop (14);
                in.removeFromTop (10);
                extra[c] = in.removeFromTop (22);
                in.removeFromTop (8);
                int count = 0; for (auto& rw : rowsV) if (rw.at == (c == 0)) ++count;
                const int rh = jmin (52, in.getHeight() / jmax (1, count));
                int y = in.getY();
                for (auto& rw : rowsV)
                {
                    if (rw.at != (c == 0)) continue;
                    rw.rect = { in.getX(), y, in.getWidth(), rh }; y += rh;
                    auto rr = rw.rect;
                    if (rw.sw != nullptr) rw.sw->setBounds (rr.removeFromLeft (44)); else rr.removeFromLeft (44);
                    rr.removeFromLeft (10);
                    rw.nameRect = rr.removeFromLeft (100);
                    if (rw.seg != nullptr) { rw.seg->setBounds (rr.withSizeKeepingCentre (rr.getWidth(), jmin (32, rr.getHeight())).reduced (6, 0)); continue; }
                    rw.helpRect = rr.removeFromRight (160);
                    rw.bar->setBounds (rr.reduced (6, 0));
                }
            }
            atOn->setBounds (head[0].withLeft (head[0].getRight() - 60).withHeight (24));
            atResp->setBounds (extra[0].withTrimmedLeft (90).withTrimmedRight (80));
            velCurve->setBounds (extra[1].withTrimmedLeft (90).withTrimmedRight (80));
        }
        void paint (Graphics& g) override
        {
            static const char* titles[] = { "AFTERTOUCH", "VELOCITY + WHEELS" };
            static const char* subs[] = { "hold a key and press harder", "how hard you hit the key" };
            for (int c = 0; c < 2; ++c)
            {
                Theme::panel (g, cols[c]);
                Theme::label (g, titles[c], head[c].withHeight (16), Theme::soft);
                text (g, subs[c], head[c].withTrimmedTop (18).withHeight (18), Theme::sans (13.0f), Theme::dim);
                const float v = c == 0 ? proc.aftertouchShown.load() : proc.lastVelocity.load();
                if (c == 1) text (g, "LAST HIT  " + String (roundToInt (v * 127.0f)), head[1].withHeight (16), Theme::mono (12.0f), Theme::text, Justification::centredRight);
                if (c == 1) text (g, "PITCH " + String (proc.bendShown.load(), 1) + " st    MOD " + String (roundToInt (proc.modShown.load() * 100.0f)) + " %",
                                  head[1].withTrimmedTop (18).withHeight (18).withLeft (head[1].getCentreX()), Theme::mono (12.0f), Theme::dim, Justification::centredRight);
                auto b = live[c].toFloat().withSizeKeepingCentre ((float) live[c].getWidth(), 10.0f);
                g.setColour (Theme::track); g.fillRoundedRectangle (b, 5.0f);
                g.setColour (Theme::accent); g.fillRoundedRectangle (b.withWidth (b.getWidth() * jlimit (0.0f, 1.0f, v)), 5.0f);
                text (g, c == 0 ? "Response" : "Curve", extra[c].withWidth (90), Theme::sans (13.0f), Theme::dim);
            }
            text (g, AnimKnob::valueText (proc.apvts.getParameter ("at_response")), extra[0].withLeft (extra[0].getRight() - 76), Theme::mono (12.0f), Theme::dim, Justification::centredRight);
            const float cv = proc.apvts.getRawParameterValue ("vel_curve")->load();
            text (g, cv < 0.4f ? "soft" : (cv > 0.6f ? "hard" : "linear"), extra[1].withLeft (extra[1].getRight() - 76), Theme::mono (12.0f), Theme::dim, Justification::centredRight);
            const bool atEnabled = atOn->isOn();
            for (auto& rw : rowsV)
            {
                const bool on = (rw.sw == nullptr || rw.sw->isOn()) && (! rw.at || atEnabled);
                text (g, rw.name, rw.nameRect, Theme::sans (14.0f), on ? Theme::text : Theme::mute);
                text (g, rw.help, rw.helpRect, Theme::sans (12.0f), on ? Theme::dim : Theme::mute);
            }
        }
        void tickPage (float dt) override
        {
            Page::tickPage (dt);
            const bool atEnabled = atOn->isOn();
            bool any = false;
            for (auto& rw : rowsV)
            {
                const bool on = (rw.sw == nullptr || rw.sw->isOn()) && (! rw.at || atEnabled);
                if (on != rw.wasOn && rw.bar != nullptr) { rw.wasOn = on; rw.bar->setDimmed (! on); any = true; }
            }
            if (any) repaint();
            if (++frame % 2 == 0) { repaint (live[0]); repaint (live[1]); repaint (head[1]); repaint (extra[0]); repaint (extra[1]); }
        }
    private:
        struct Row { bool at; String name, help; Switch* sw = nullptr; Bar* bar = nullptr; Segments* seg = nullptr; Rectangle<int> rect, nameRect, helpRect; bool wasOn = true; };
        void addRow (bool at, const String& name, const String& swId, const String& amtId, const String& help)
        {
            Row r; r.at = at; r.name = name; r.help = help;
            if (swId.isNotEmpty()) r.sw = add<Switch> (proc, swId);
            r.bar = add<Bar> (proc, amtId);
            r.wasOn = ! ((r.sw == nullptr || r.sw->isOn()));
            rowsV.push_back (r);
        }
        Switch* atOn = nullptr; Bar* atResp = nullptr; Bar* velCurve = nullptr;
        std::vector<Row> rowsV;
        Rectangle<int> cols[2], head[2], live[2], extra[2];
        int frame = 0;
    };
}

//==============================================================================
HarmonizerEditor::HarmonizerEditor (HarmonizerProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);
    pages.add (new ChainPage (p));
    pages.add (new MixPage (p));
    pages.add (new MainPage (p));
    pages.add (new VoicePage (p));
    pages.add (new ChoirPage (p));
    pages.add (new VocoderPage (p));
    pages.add (new ArpPage (p));
    pages.add (new EffectsPage (p));
    pages.add (new PadsPage (p));
    pages.add (new AtVelPage (p));
    for (auto* pg : pages) addChildComponent (pg);

    refreshPresetBox();
    presetBox.onChange = [this] { presetChosen (presetBox.getSelectedId()); };
    prevPreset.onClick = [this] { stepPreset (-1); };
    nextPreset.onClick = [this] { stepPreset (1); };
    saveButton.onClick = [this] { savePreset(); };
    saveButton.setComponentID ("save");
    prevPreset.setButtonText (String::fromUTF8 ("\xe2\x80\xb9"));
    nextPreset.setButtonText (String::fromUTF8 ("\xe2\x80\xba"));
    liveButton.onClick = [this]
    {
        auto* lat = proc.apvts.getParameter ("latency_mode");
        setPlain (lat, plainOf (lat) > 0.5f ? 0.0f : 1.0f);
    };
    presetBox.getProperties().set ("help", "Presets: factory sounds and your own. Your setup (input, gate, Live, MIDI out) stays when you change presets.");
    prevPreset.getProperties().set ("help", "Previous preset");
    nextPreset.getProperties().set ("help", "Next preset");
    saveButton.getProperties().set ("help", "Save the current sound as your own preset (Documents / Glizzarine Presets)");
    liveButton.getProperties().set ("help", "Live: lower latency for playing on stage (a little less smooth). Off = best sound for recording.");
    addAndMakeVisible (presetBox); addAndMakeVisible (prevPreset); addAndMakeVisible (nextPreset); addAndMakeVisible (saveButton);
    addAndMakeVisible (liveButton);
    addChildComponent (dialog);
    logo = tinted (logoMask (96, 0), Theme::accent);

    setSize (kWidth, kHeight);
    showTab (0);
    lastTick = nowMs();
    startTimerHz (60);
}

HarmonizerEditor::~HarmonizerEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void HarmonizerEditor::showTab (int i)
{
    currentTab = jlimit (0, pages.size() - 1, i);
    for (int k = 0; k < pages.size(); ++k) pages[k]->setVisible (k == currentTab);
    repaint (0, 64, getWidth(), 50);
}

void HarmonizerEditor::resized()
{
    for (auto* pg : pages) pg->setBounds (getLocalBounds());
    auto h = Rectangle<int> (0, 0, getWidth(), 64).reduced (30, 12);
    nextPreset.setBounds (h.removeFromRight (40));
    h.removeFromRight (6);
    presetBox.setBounds (h.removeFromRight (230));
    h.removeFromRight (6);
    prevPreset.setBounds (h.removeFromRight (40));
    h.removeFromRight (10);
    saveButton.setBounds (h.removeFromRight (64));
    h.removeFromRight (8);
    liveButton.setBounds (h.removeFromRight (64));
    dialog.setBounds (getLocalBounds());
}

Rectangle<int> HarmonizerEditor::tabBounds (int i) const
{
    auto f = Theme::sans (14.0f);
    f.setExtraKerningFactor (0.04f);
    int x = 30;
    for (int t = 0; t < tabNames.size(); ++t)
    {
        const int w = (int) GlyphArrangement::getStringWidth (f, tabNames[t]) + 4;
        if (t == i) return { x, 70, w, 36 };
        x += w + 28;
    }
    return {};
}

void HarmonizerEditor::paint (Graphics& g)
{
    g.fillAll (Theme::bg);

    // header: logo, name, version, status
    if (logo.isValid()) g.drawImage (logo, Rectangle<float> (22.0f, 12.0f, 42.0f, 42.0f), RectanglePlacement::centred);
    text (g, "Glizzarine Harmonizer", { 70, 16, 250, 30 }, Theme::sans (23.0f, true), Theme::text);
    text (g, String (GLZH_VERSION), { 318, 22, 56, 22 }, Theme::sans (15.0f), Theme::accent);
    auto st = Rectangle<int> (384, 18, 306, 28);
    g.setColour (statusSinging ? Theme::rec : Theme::mute);
    g.fillEllipse ((float) st.getX(), (float) st.getCentreY() - 4.5f, 9.0f, 9.0f);
    text (g, statusText, st.withTrimmedLeft (16), Theme::sans (14.0f), Theme::soft);
    if (statusHeal > 0)
        text (g, "repaired " + String (statusHeal) + "x", { 400, 42, 200, 16 }, Theme::sans (12.0f), Theme::orange);

    // pages
    auto f = Theme::sans (14.0f);
    f.setExtraKerningFactor (0.04f);
    for (int i = 0; i < tabNames.size(); ++i)
    {
        const auto r = tabBounds (i);
        const bool on = i == currentTab;
        g.setFont (f); g.setColour (on ? Theme::text : Theme::dim);
        g.drawText (tabNames[i], r, Justification::centred);
        if (on) { g.setColour (Theme::accent); g.fillRoundedRectangle ((float) r.getX(), 103.0f, (float) r.getWidth(), 3.0f, 1.5f); }
    }
    g.setColour (Theme::line); g.fillRect (0, 106, getWidth(), 1);

    // help line at the bottom
    g.setColour (Theme::line); g.fillRect (0, kHeight - 42, getWidth(), 1);
    text (g, helpText, { 30, kHeight - 36, 920, 24 }, Theme::sans (14.0f), Theme::dim);
    text (g, String (GLZH_VERSION) + "  built " + String (__DATE__), { 960, kHeight - 36, 210, 24 }, Theme::mono (11.0f), Theme::mute,
          Justification::centredRight);
}

void HarmonizerEditor::mouseDown (const MouseEvent& e)
{
    if (e.y < 66 || e.y > 108) return;
    for (int i = 0; i < tabNames.size(); ++i)
        if (tabBounds (i).expanded (14, 4).contains (e.getPosition())) { showTab (i); return; }
}

String HarmonizerEditor::helpUnderMouse()
{
    if (dialog.isVisible()) return {};
    const auto pos = getMouseXYRelative();
    if (! getLocalBounds().contains (pos)) return {};
    for (auto* c = getComponentAt (pos); c != nullptr && c != this; c = c->getParentComponent())
    {
        const auto h = c->getProperties()["help"].toString();
        if (h.isNotEmpty()) return h;
    }
    if (pos.y >= 66 && pos.y < 108)
        return "Pages: PLAY has the whole chain on one screen, the other pages hold the finer settings.";
    static const char* pageHelp[] = {
        "Click a station on the line to see its settings below. Effects: click = on / off, drag = how much.",
        "How notes come, ring and go, and the end of the chain: everything passes through it from left to right.",
        "The 8 knobs and 9 faders of your KeyLab. SOUND / WEIRD switches what the knobs do.",
        "How your voice is picked up and cleaned.",
        "How the harmony voices are built and how they sound.",
        "The vocoder: your voice shapes a synth sound.",
        "Pyramid and arpeggio: the chord notes one after another.",
        "Colour effects, echo and reverb.",
        "The KeyLab pads: tap effects. Right-click a pad to learn a key.",
        "Aftertouch and velocity: what pressing harder does." };
    return pageHelp[jlimit (0, numElementsInArray (pageHelp) - 1, currentTab)];
}

void HarmonizerEditor::timerCallback()
{
    const double now = nowMs();
    const float dt = (float) jlimit (0.0, 0.1, (now - lastTick) * 0.001);
    lastTick = now;
    pages[currentTab]->tickPage (dt);

    // status line
    const bool sing = proc.singing.load();
    String s;
    if (sing) s << "singing · " << noteName (roundToInt (69.0 + 12.0 * std::log2 (jmax (20.0f, proc.detectedHz.load()) / 440.0f)));
    else s << "silent";
    s << " · " << proc.heldVoices.load() << " voices · " << String (proc.bpmShown.load(), 1) << " BPM · "
      << roundToInt (1000.0 * proc.latencySamples.load() / jmax (1.0, proc.getCurrentSampleRate())) << " ms latency";
    const int heal = proc.healCount.load();
    if (s != statusText || sing != statusSinging || heal != statusHeal)
    {
        statusText = s; statusSinging = sing; statusHeal = heal;
        repaint (380, 10, 320, 50);
    }
    // help line follows the mouse
    if (const auto h = helpUnderMouse(); h != helpText) { helpText = h; repaint (0, kHeight - 40, 960, 30); }
    // Live button shows the latency mode (also when it changes from the host or a preset)
    const bool live = proc.apvts.getRawParameterValue ("latency_mode")->load() > 0.5f;
    if (live != liveShown)   // starts as "off", which is how the button looks before the first change
    {
        liveShown = live;
        liveButton.setColour (TextButton::buttonColourId, live ? Theme::accent : Theme::card2);
        liveButton.setColour (TextButton::textColourOffId, live ? Theme::bg : Theme::soft);
        liveButton.repaint();
    }
    // other instances may have saved presets: look at the folder now and then
    if (++presetScan >= 180) { presetScan = 0; if (HarmonizerProcessor::userPresetNames() != userNames) refreshPresetBox(); }
    if (! presetBox.isPopupActive() && presetBox.getSelectedId() != selectedIdForState())
        presetBox.setSelectedId (selectedIdForState(), dontSendNotification);
}

//==============================================================================
// Presets: factory 1..N, own presets 1001.., actions 9001..
namespace { enum { kUserBase = 1001, kSaveAs = 9001, kDelete = 9002, kFolder = 9003, kNone = 9000 }; }

int HarmonizerEditor::selectedIdForState() const
{
    const auto u = proc.getUserPresetName();
    if (u.isNotEmpty()) { const int i = userNames.indexOf (u); return i >= 0 ? kUserBase + i : 0; }
    return proc.getCurrentProgram() + 1;
}

void HarmonizerEditor::refreshPresetBox()
{
    userNames = HarmonizerProcessor::userPresetNames();
    presetBox.clear (dontSendNotification);
    presetBox.addSectionHeading ("FACTORY");
    for (int i = 0; i < proc.getNumPrograms(); ++i) presetBox.addItem (proc.getProgramName (i), i + 1);
    presetBox.addSeparator();
    presetBox.addSectionHeading ("MY PRESETS");
    if (userNames.isEmpty()) { presetBox.addItem ("(none saved yet)", kNone); presetBox.setItemEnabled (kNone, false); }
    for (int i = 0; i < userNames.size(); ++i) presetBox.addItem (userNames[i], kUserBase + i);
    presetBox.addSeparator();
    presetBox.addItem ("Save as new preset...", kSaveAs);
    const auto u = proc.getUserPresetName();
    presetBox.addItem (u.isNotEmpty() ? "Delete \"" + u + "\"" : String ("Delete (load one of your presets first)"), kDelete);
    presetBox.setItemEnabled (kDelete, u.isNotEmpty());
    presetBox.addItem ("Open preset folder", kFolder);
    presetBox.setSelectedId (selectedIdForState(), dontSendNotification);
    if (u.isNotEmpty() && userNames.indexOf (u) < 0) presetBox.setText (u, dontSendNotification);
}

void HarmonizerEditor::presetChosen (int id)
{
    if (id >= 1 && id <= proc.getNumPrograms()) proc.setCurrentProgram (id - 1);
    else if (id >= kUserBase && id < kUserBase + userNames.size())
    {
        if (! proc.loadUserPreset (userNames[id - kUserBase]))
            dialog.askConfirm ("PRESET", "This preset could not be read.", "OK", nullptr);
    }
    else if (id == kSaveAs) savePreset();
    else if (id == kDelete)
    {
        const auto u = proc.getUserPresetName();
        if (u.isNotEmpty())
            dialog.askConfirm ("DELETE PRESET", "Delete \"" + u + "\" for good?", "Delete", [this, u]
            {
                proc.deleteUserPreset (u);   // the sound stays as it is, only the file is gone
                refreshPresetBox();
            });
    }
    else if (id == kFolder)
    {
        auto dir = HarmonizerProcessor::userPresetFolder();
        dir.createDirectory();
        dir.startAsProcess();
    }
    refreshPresetBox();
}

void HarmonizerEditor::stepPreset (int delta)
{
    const int nf = proc.getNumPrograms(), total = nf + userNames.size();
    if (total <= 0) return;
    const auto u = proc.getUserPresetName();
    int cur = u.isNotEmpty() ? nf + jmax (0, userNames.indexOf (u)) : proc.getCurrentProgram();
    cur = (cur + delta + total) % total;
    presetChosen (cur < nf ? cur + 1 : kUserBase + cur - nf);
}

void HarmonizerEditor::savePreset()
{
    const auto u = proc.getUserPresetName();
    dialog.askName (u.isNotEmpty() ? u : String ("My ") + proc.getProgramName (proc.getCurrentProgram()), [this] (const String& name)
    {
        auto doSave = [this, name]
        {
            if (! proc.saveUserPreset (name))
                dialog.askConfirm ("SAVE PRESET", "Could not write the file to Documents / Glizzarine Presets.", "OK", nullptr);
            refreshPresetBox();
        };
        if (HarmonizerProcessor::userPresetFile (name).existsAsFile())
            dialog.askConfirm ("OVERWRITE?", "A preset called \"" + name + "\" already exists. Replace it with the current sound?", "Overwrite", doSave);
        else doSave();
    });
}
