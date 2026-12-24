#include "PluginEditor.h"
#include "BinaryData.h"

using namespace juce;

namespace ff
{
Font font (float height, float kerning)
{
    static Typeface::Ptr typeface = Typeface::createSystemTypefaceFor (BinaryData::RobotoCondensedBold_ttf, BinaryData::RobotoCondensedBold_ttfSize);
    return Font (FontOptions (typeface).withHeight (height).withKerningFactor (kerning));
}

void label (Graphics& g, const String& text, Rectangle<int> r, Justification j, Colour c, float size)
{
    g.setColour (c);
    g.setFont (font (size, 0.08f));
    g.drawText (text, r, j, false);
}
} // namespace ff

namespace ui
{
static double nowSeconds() { return Time::getMillisecondCounterHiRes() * 0.001; }
static float rawOf (WhiteoutProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); }
static int idxOf (WhiteoutProcessor& p, const char* id) { return roundToInt (rawOf (p, id)); }

static void setParam (RangedAudioParameter* p, float plain)
{
    if (p == nullptr) return;
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 (plain));
    p->endChangeGesture();
}

void pill (Graphics& g, Rectangle<float> b, const String& text, bool on, float size)
{
    const float r = b.getHeight() * 0.5f;
    if (on) { g.setColour (ff::ink); g.fillRoundedRectangle (b, r); }
    else { g.setColour (ff::line); g.drawRoundedRectangle (b.reduced (1.0f), r, 2.0f); }
    g.setColour (on ? ff::bg : ff::ink);
    g.setFont (ff::font (size, 0.06f));
    g.drawFittedText (text, b.reduced (4.0f, 0.0f).toNearestInt(), Justification::centred, 1, 0.8f);
}

// =====================================================================================
// FlipCard
// =====================================================================================
void FlipCard::setValue (const String& v)
{
    if (v == current) return;
    previous = current;
    current = v;
    progress = previous.isEmpty() ? 1.0f : 0.0f;
    repaint();
}

void FlipCard::advance (double dt)
{
    if (progress < 1.0f) { progress = jmin (1.0f, progress + (float) (dt / 0.26)); repaint(); }
}

void FlipCard::drawHalf (Graphics& g, Rectangle<float> card, const String& text, bool top, float scale, bool shade)
{
    const float hinge = card.getCentreY(), halfH = card.getHeight() * 0.5f;
    if (scale <= 0.001f) return;
    Graphics::ScopedSaveState save (g);
    auto clip = top ? Rectangle<float> (card.getX(), hinge - halfH * scale, card.getWidth(), halfH * scale)
                    : Rectangle<float> (card.getX(), hinge, card.getWidth(), halfH * scale);
    g.reduceClipRegion (clip.getSmallestIntegerContainer());
    g.addTransform (AffineTransform::scale (1.0f, scale, 0.0f, hinge));
    if (top) g.setGradientFill (ColourGradient (ff::cardHi, 0, card.getY(), ff::card, 0, hinge, false));
    else     g.setGradientFill (ColourGradient (ff::card, 0, hinge, ff::cardLow, 0, card.getBottom(), false));
    g.fillRoundedRectangle (card, 7.0f);
    g.setColour (ff::cardInk);
    g.setFont (ff::font (textHeight, 0.02f));
    g.drawFittedText (text, card.reduced (6.0f, 0.0f).toNearestInt(), Justification::centred, 1, 0.6f);
    if (shade) { g.setColour (Colours::black.withAlpha (0.45f * (1.0f - scale))); g.fillRoundedRectangle (card, 7.0f); }
}

void FlipCard::paint (Graphics& g)
{
    auto outer = getLocalBounds().toFloat();
    g.setColour (ff::housing);
    g.fillRoundedRectangle (outer, 10.0f);
    auto card = outer.reduced (6.0f);
    if (progress >= 1.0f) { drawHalf (g, card, current, true, 1.0f, false); drawHalf (g, card, current, false, 1.0f, false); }
    else
    {
        drawHalf (g, card, current, true, 1.0f, false);
        drawHalf (g, card, previous, false, 1.0f, false);
        const float eased = 1.0f - std::pow (1.0f - progress, 2.0f);
        if (eased < 0.5f) drawHalf (g, card, previous, true, 1.0f - eased * 2.0f, true);
        else              drawHalf (g, card, current, false, (eased - 0.5f) * 2.0f, true);
    }
    g.setColour (Colours::black);
    g.fillRect (card.getX(), card.getCentreY() - 1.5f, card.getWidth(), 3.0f);
    g.setColour (ff::pin);
    g.fillRoundedRectangle (outer.getX() + 1.0f, card.getCentreY() - 6.0f, 3.0f, 12.0f, 1.0f);
    g.fillRoundedRectangle (outer.getRight() - 4.0f, card.getCentreY() - 6.0f, 3.0f, 12.0f, 1.0f);
}

// =====================================================================================
// Pills
// =====================================================================================
Pills::Pills (AudioProcessorValueTreeState& s, const String& paramId, StringArray l, float size) : labels (std::move (l)), textSize (size)
{
    setMouseCursor (MouseCursor::PointingHandCursor);
    attachment = std::make_unique<ParameterAttachment> (*s.getParameter (paramId), [this] (float v) { selected = (int) std::lround (v); repaint(); });
    attachment->sendInitialUpdate();
}

Rectangle<float> Pills::cell (int i) const
{
    const int n = labels.size();
    const float gap = 8.0f, w = ((float) getWidth() - gap * (float) (n - 1)) / (float) n;
    return { (float) i * (w + gap), 0.0f, w, (float) getHeight() };
}

void Pills::paint (Graphics& g) { for (int i = 0; i < labels.size(); ++i) pill (g, cell (i).reduced (1.0f), labels[i], i == selected, textSize); }

void Pills::mouseDown (const MouseEvent& e)
{
    for (int i = 0; i < labels.size(); ++i)
        if (cell (i).contains (e.position)) { attachment->setValueAsCompleteGesture ((float) i); return; }
}

// =====================================================================================
// Knobs and sliders
// =====================================================================================
void FlipLookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider&)
{
    // the climb, from clean through grit and fuzz to white
    const float cy = (float) y + (float) h * 0.5f, left = (float) x + 7.0f, right = (float) (x + w) - 7.0f;
    ColourGradient track (Colour (0xff3a3a3a), left, 0, ff::ink, right, 0, false);
    track.addColour (0.4, ff::grit); track.addColour (0.75, ff::fuzz);
    g.setGradientFill (track);
    g.fillRoundedRectangle (left, cy - 4.0f, right - left, 8.0f, 4.0f);
    g.setColour (ff::ink);
    g.fillEllipse (pos - 11.0f, cy - 11.0f, 22.0f, 22.0f);
    g.setColour (ff::face);
    g.drawEllipse (pos - 11.0f, cy - 11.0f, 22.0f, 22.0f, 3.0f);
}

void FlipLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float start, float end, Slider& s)
{
    const Colour handColour ((uint32) (int64) s.getProperties().getWithDefault ("hand", (int64) ff::ink.getARGB()));
    const float size = (float) jmin (w, h);
    const Point<float> c ((float) x + (float) w * 0.5f, (float) y + (float) h * 0.5f);
    const float r = size * 0.5f - 1.0f;
    g.setColour (ff::ring);
    g.fillEllipse (c.x - r, c.y - r, r * 2, r * 2);
    g.setColour (ff::bg);
    g.fillEllipse (c.x - r * 0.9f, c.y - r * 0.9f, r * 1.8f, r * 1.8f);
    g.setColour (ff::ink);
    for (int i = 0; i <= 10; ++i)
    {
        const float a = start + (end - start) * (float) i / 10.0f;
        g.drawLine ({ { c.x + std::sin (a) * r * 0.80f, c.y - std::cos (a) * r * 0.80f }, { c.x + std::sin (a) * r * 0.92f, c.y - std::cos (a) * r * 0.92f } }, 2.0f);
    }
    Path hand;
    hand.addRoundedRectangle (-3.0f, -r * 0.68f, 6.0f, r * 0.83f, 2.0f);
    g.setColour (handColour);
    g.fillPath (hand, AffineTransform::rotation (start + pos * (end - start)).translated (c));
    g.setColour (ff::ink);
    g.fillEllipse (c.x - 5.0f, c.y - 5.0f, 10.0f, 10.0f);
    g.setColour (ff::bg);
    g.fillEllipse (c.x - 1.8f, c.y - 1.8f, 3.6f, 3.6f);
}

Dial::Dial (AudioProcessorValueTreeState& s, const String& paramId, const String& c, Colour hand, int size) : caption (c), knobSize (size)
{
    slider.getProperties().set ("hand", (int64) hand.getARGB());
    param = s.getParameter (paramId);
    slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
    slider.setMouseCursor (MouseCursor::PointingHandCursor);
    slider.onValueChange = [this] { repaint(); };
    addAndMakeVisible (slider);
    attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, paramId, slider);
    slider.setDoubleClickReturnValue (true, (double) param->convertFrom0to1 (param->getDefaultValue()));
}

void Dial::resized() { slider.setBounds (getLocalBounds().withTrimmedTop (18).withTrimmedBottom (22).withSizeKeepingCentre (knobSize, knobSize)); }

void Dial::paint (Graphics& g)
{
    auto r = getLocalBounds();
    ff::label (g, caption.toUpperCase(), r.removeFromTop (16), Justification::centred, ff::dim, 12.0f);
    ff::label (g, (shown ? shown() : param->getCurrentValueAsText()).toUpperCase(), r.removeFromBottom (18), Justification::centred, ff::ink, 14.0f);
}

ParamChip::ParamChip (AudioProcessorValueTreeState& s, const String& paramId, const String& t) : text (t)
{
    setMouseCursor (MouseCursor::PointingHandCursor);
    attachment = std::make_unique<ParameterAttachment> (*s.getParameter (paramId), [this] (float v) { lit = v > 0.5f; repaint(); });
    attachment->sendInitialUpdate();
}

// =====================================================================================
// Presets
// =====================================================================================
void PresetPicker::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (ff::line);
    g.drawRoundedRectangle (b, b.getHeight() * 0.5f, 2.0f);
    ff::label (g, "<", { 0, 0, 30, getHeight() }, Justification::centred, ff::ink, 16.0f);
    ff::label (g, ">", { getWidth() - 30, 0, 30, getHeight() }, Justification::centred, ff::ink, 16.0f);
    ff::label (g, proc.presetName().toUpperCase(), { 30, 0, getWidth() - 60, getHeight() }, Justification::centred, ff::ink, 14.0f);
}

void PresetPicker::mouseDown (const MouseEvent& e)
{
    if (e.x < 34) { proc.nextPreset (-1); return; }
    if (e.x > getWidth() - 34) { proc.nextPreset (1); return; }
    PopupMenu m;
    int i = 0;
    for (const auto& p : presets::all()) { m.addItem (i + 1, p.name, true, i == idxOf (proc, ParamIDs::preset)); ++i; }
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [this] (int r) { if (r > 0) proc.nextPreset (r - 1 - idxOf (proc, ParamIDs::preset)); });
}

// =====================================================================================
// The climb: four stages, one hand
// =====================================================================================
struct Stage { const char* name; float from, to; Colour colour; };
static const Stage& stageAt (float height)
{
    static const Stage s[4] = { { "QUIET", 0.0f, 0.12f, ff::dim }, { "GRIT", 0.12f, 0.45f, ff::grit }, { "FUZZ", 0.45f, 0.8f, ff::fuzz }, { "WALL", 0.8f, 1.01f, ff::ink } };
    return s[height < 0.12f ? 0 : (height < 0.45f ? 1 : (height < 0.8f ? 2 : 3))];
}
static float climbDeg (float v) { return -130.0f + 260.0f * v; }
static Point<float> at (Point<float> c, float deg, float r)
{
    const float a = degreesToRadians (deg);
    return { c.x + std::sin (a) * r, c.y - std::cos (a) * r };
}

void ClimbDial::mouseDown (const MouseEvent&) { start = rawOf (proc, ParamIDs::climb); }
void ClimbDial::mouseDrag (const MouseEvent& e)
{
    setParam (proc.apvts.getParameter (ParamIDs::climb), jlimit (0.0f, 1.0f, start + (float) (e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY()) / 220.0f));
}

void ClimbDial::paint (Graphics& g)
{
    const float v = proc.getEngine().ui.climb.load();
    const bool quiet = proc.getEngine().ui.silent.load() || rawOf (proc, ParamIDs::bypass) > 0.5f;
    const Point<float> c (194.0f, 136.0f);
    const float R = 102.0f;
    g.setColour (ff::ring);
    g.fillEllipse (c.x - (R - 8), c.y - (R - 8), (R - 8) * 2, (R - 8) * 2);
    // the face whites out near the top
    const float white = quiet ? 0.0f : jlimit (0.0f, 1.0f, (v - 0.62f) / 0.38f);
    const auto grey = (uint8) roundToInt (5.0f + white * 42.0f);
    g.setColour (Colour (grey, grey, (uint8) (grey + 2)));
    g.fillEllipse (c.x - (R - 13), c.y - (R - 13), (R - 13) * 2, (R - 13) * 2);

    auto arc = [&] (float a, float b) { Path p; p.addCentredArc (c.x, c.y, R, R, 0.0f, degreesToRadians (a), degreesToRadians (b), true); return p; };
    for (float x : { 0.05f, 0.3f, 0.6f, 0.9f })
    {
        const auto& s = stageAt (x);
        const float a = climbDeg (s.from) + 1.5f, b = climbDeg (jmin (1.0f, s.to)) - 1.5f, m = (a + b) * 0.5f;
        g.setColour (s.colour.withAlpha (0.38f));
        g.strokePath (arc (a, b), PathStrokeType (4.0f));
        const auto p = at (c, m, R + 13);
        const auto just = m < -15.0f ? Justification::centredRight : (m > 15.0f ? Justification::centredLeft : Justification::centred);
        ff::label (g, s.name, { (int) p.x - (m < -15.0f ? 60 : (m > 15.0f ? 0 : 30)), (int) p.y - 8, 60, 16 }, just, s.colour, 13.0f);
    }
    if (v > 0.01f)
    {
        g.setColour (stageAt (v).colour);
        g.strokePath (arc (-130.0f, climbDeg (v)), PathStrokeType (6.0f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    for (int i = 0; i <= 20; ++i)
    {
        const bool major = i % 5 == 0;
        g.setColour (major ? ff::ink : ff::faint);
        g.drawLine ({ at (c, climbDeg ((float) i / 20.0f), major ? R - 26 : R - 20), at (c, climbDeg ((float) i / 20.0f), R - 16) }, major ? 3.2f : 1.6f);
    }
    Path hand;
    hand.addRectangle (-1.8f, -(R - 22), 3.6f, R - 2);
    g.setColour (ff::red);
    g.fillPath (hand, AffineTransform::rotation (degreesToRadians (climbDeg (v))).translated (c));
    g.fillEllipse (c.x - 10, c.y - 10, 20, 20);
    g.setColour (ff::bg);
    g.fillEllipse (c.x - 3.5f, c.y - 3.5f, 7, 7);
}

// =====================================================================================
// Snow
// =====================================================================================
Snow::Snow (WhiteoutProcessor&)
{
    setInterceptsMouseClicks (false, false);
    Random r (24);
    for (int i = 0; i < 420; ++i) flakes.push_back ({ r.nextFloat() * 420.0f, r.nextFloat() * 440.0f, 0.6f + r.nextFloat() * 2.0f });
}

void Snow::update (double dt, float h, bool s)
{
    height = h; stopped = s;
    if (! stopped)
        for (auto& f : flakes)
        {
            f.x = std::fmod (f.x + (float) dt * (20.0f + h * 260.0f) * f.size * 0.6f, 420.0f);
            f.y = std::fmod (f.y + (float) dt * (24.0f + h * 150.0f) * f.size * 0.7f, 440.0f);
        }
    repaint();
}

void Snow::paint (Graphics& g)
{
    if (stopped) return;
    const int n = roundToInt (6.0f + height * height * 414.0f);
    g.setColour (ff::ink.withAlpha (0.16f + 0.3f * height));
    for (int i = 0; i < n; ++i) { const auto& f = flakes[(size_t) i]; g.fillEllipse (f.x - f.size * 0.8f, f.y - f.size * 0.8f, f.size * 1.6f, f.size * 1.6f); }
}

// =====================================================================================
// Scope and the shape of the wash
// =====================================================================================
void Scope::paint (Graphics& g)
{
    auto& u = proc.getEngine().ui;
    g.setColour (ff::housing);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    // start on a rising crossing so the picture holds still
    std::array<float, 256> v;
    for (size_t i = 0; i < 256; ++i) v[i] = u.scope[i].load (std::memory_order_relaxed);
    size_t s = 0;
    for (size_t i = 1; i < 100; ++i) if (v[i - 1] <= 0.0f && v[i] > 0.0f) { s = i; break; }
    Path p;
    const float mid = (float) getHeight() * 0.5f, w = (float) getWidth() - 8.0f;
    for (size_t i = 0; i < 150; ++i)
    {
        const float x = 4.0f + w * (float) i / 149.0f, y = mid - jlimit (-1.0f, 1.0f, v[s + i]) * (mid - 4.0f);
        if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    g.setColour (stageAt (u.climb.load()).colour);
    g.strokePath (p, PathStrokeType (2.0f, PathStrokeType::curved));
}

void WashShape::paint (Graphics& g)
{
    g.setColour (ff::housing);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    const int mode = idxOf (proc, ParamIDs::washMode);
    const float dec = rawOf (proc, ParamIDs::decay), dep = rawOf (proc, ParamIDs::depth), b = 0.25f + 0.75f * rawOf (proc, ParamIDs::blend);
    const bool on = rawOf (proc, ParamIDs::washOn) > 0.5f, held = rawOf (proc, ParamIDs::freeze) > 0.5f;
    g.setColour (ff::ink);
    g.fillRoundedRectangle (14.0f, 14.0f, 4.0f, 70.0f, 2.0f);
    g.setColour (ff::teal.withAlpha (on ? 0.9f : 0.25f));
    for (int i = 0; i < 46; ++i)
    {
        const float t = (float) i / 46.0f;
        float h;
        if (held) h = 46.0f + 8.0f * std::sin ((float) i * 1.7f);
        else if (mode == wo::WashFocus)
        {
            h = std::exp (-t * (5.0f - 3.6f * dec)) * 44.0f;
            for (auto e : { Point<float> (0.22f, 30.0f), { 0.34f, 26.0f }, { 0.56f, 16.0f }, { 0.7f, 12.0f } }) h += e.y * (0.35f + 0.65f * dec) * std::exp (-std::pow ((t - e.x) * 30.0f, 2.0f));
        }
        else if (mode == wo::WashReverse) { const float p = 0.16f + 0.2f * dec, q = std::fmod (t, p) / p; h = 72.0f * q * q * std::exp (-t * 1.5f); }
        else h = 64.0f * (1.0f - std::exp (-t * 14.0f)) * std::exp (-t * (3.2f - 2.6f * dec)) + (i % 3 == 0 ? dep * 22.0f * t : 0.0f);
        h = jlimit (1.0f, 74.0f, h * b);
        g.fillRoundedRectangle (24.0f + (float) i * 6.0f, 84.0f - h, 3.0f, h, 1.5f);
    }
}

// =====================================================================================
// Strip controls
// =====================================================================================
void FootButton::setJob (const String& a, const String& b, bool l)
{
    if (a != job1 || b != job2 || l != lit) { job1 = a; job2 = b; lit = l; repaint(); }
}

void FootButton::paint (Graphics& g)
{
    const bool down = (proc.uiFootDown.load() >> sw) & 1;
    auto b = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (down ? ff::ink : ff::bg);
    g.fillRoundedRectangle (b, 14.0f);
    g.setColour (down ? ff::ink : (lit ? ff::red : ff::line));
    g.drawRoundedRectangle (b, 14.0f, 2.0f);
    const auto text = down ? ff::bg : ff::ink, sub = down ? ff::bg : ff::dim;
    ff::label (g, String::charToString ((juce_wchar) ('A' + sw)), { 12, 6, 40, 28 }, Justification::centredLeft, text, 24.0f);
    ff::label (g, job1, { 12, 36, getWidth() - 16, 18 }, Justification::centredLeft, sub, 12.0f);
    ff::label (g, job2, { 12, 54, getWidth() - 16, 18 }, Justification::centredLeft, sub, 12.0f);
}

void BigButton::set (const String& m, const String& s, Colour c)
{
    if (m == mainText && s == smallText && c == borderColour) return;
    mainText = m; smallText = s; borderColour = c;
    repaint();
}

void BigButton::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (pressed ? ff::ring : ff::bg);
    g.fillRoundedRectangle (b, b.getHeight() * 0.5f);
    g.setColour (borderColour);
    g.drawRoundedRectangle (b, b.getHeight() * 0.5f, 2.0f);
    const float top = b.getCentreY() - 14.0f;
    ff::label (g, mainText, Rectangle<float> (b.getX(), top, b.getWidth(), 16.0f).toNearestInt(), Justification::centred, ff::ink, 16.0f);
    ff::label (g, smallText, Rectangle<float> (b.getX(), top + 18.0f, b.getWidth(), 12.0f).toNearestInt(), Justification::centred, ff::dim, 10.5f);
}

void BigButton::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); return; }
    pressed = true; repaint();
    if (onDown) onDown();
}

// =====================================================================================
// Pedal page
// =====================================================================================
FootswitchCard::FootswitchCard (WhiteoutProcessor& p, int s)
    : proc (p), sw (s), learn ("LEARN", [this] { proc.learnFootswitch (sw); }), reset ("DEFAULTS", [this] { proc.resetFootswitches(); })
{
    letter.setTextHeight (54.0f);
    letter.setValue (String::charToString ((juce_wchar) ('A' + s)));
    addAndMakeVisible (letter);
    addAndMakeVisible (learn);
    addAndMakeVisible (reset);
}

void FootswitchCard::resized()
{
    letter.setBounds (16, 40, getWidth() - 32, 90);
    learn.setBounds (16, getHeight() - 48, (getWidth() - 40) / 2, 32);
    reset.setBounds (getWidth() / 2 + 4, getHeight() - 48, (getWidth() - 40) / 2, 32);
}

void FootswitchCard::paint (Graphics& g)
{
    g.setColour (ff::face);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 12.0f);
    ff::label (g, "FOOTSWITCH", { 16, 14, 200, 18 });
    static const char* taps[4] = { "ON / OFF", "WALL IN / OUT", "WASH ON / OFF", "FREEZE / LET GO" };
    static const char* holds[4] = { "SILENCE", "WALL WHILE HELD", "NEXT WASH", "SAME AS A TAP" };
    struct Row { const char* k; String v; };
    const Row rows[3] = { { "TAP", taps[sw] }, { "HOLD", holds[sw] }, { "LISTENS FOR", sends } };
    int y = 142;
    for (const auto& r : rows)
    {
        g.setColour (ff::ring);
        g.fillRect (16, y, getWidth() - 32, 2);
        ff::label (g, r.k, { 16, y + 4, 110, 26 }, Justification::centredLeft, ff::dim, 12.0f);
        ff::label (g, r.v, { 110, y + 4, getWidth() - 126, 26 }, Justification::centredRight, ff::ink, 13.0f);
        y += 32;
    }
    ff::label (g, sw < 2 ? "A+B  NEXT PRESET" : "C+D  HOLD 1 S: KEEPER", { 16, y + 8, getWidth() - 32, 18 }, Justification::centredLeft, ff::dim, 11.0f);
}

void FootswitchCard::tick()
{
    const auto& s = proc.pedals();
    const String t = "CH " + String (s.fsChannel[(size_t) sw]) + String::fromUTF8 (" · CC ") + String (s.fsCC[(size_t) sw]);
    if (t != sends) { sends = t; repaint(); }
    learn.setLit (proc.learningWhat() == sw);
    learn.setText (proc.learningWhat() == sw ? "PRESS IT NOW" : "LEARN");
    letter.setAlpha (((proc.uiFootDown.load() >> sw) & 1) ? 0.6f : 1.0f);
}

void ExpressionMeter::paint (Graphics& g)
{
    const auto& s = proc.pedals();
    String text = String::fromUTF8 ("EXPRESSION · CH ") + String (s.expChannel) + String::fromUTF8 (" · CC ") + String (s.expCC)
                + String::fromUTF8 (" · MOVES CLIMB") + "  v";
    if (proc.isCalibrating()) text = "ROCK HEEL TO TOE";
    else if (proc.learningWhat() == WhiteoutProcessor::LearnExpression) text = "MOVE THE PEDAL";
    ff::label (g, text, { 0, 0, getWidth(), 18 }, Justification::centredLeft, proc.isCalibrating() ? ff::ink : ff::dim, 12.0f);
    const float v = proc.expressionLevel();
    const float x0 = 10.0f, w = (float) getWidth() - 20.0f, y = 26.0f;
    g.setColour (ff::ring);
    g.fillRoundedRectangle (x0, y, w, 10.0f, 5.0f);
    g.setColour (nowSeconds() - proc.lastExpressionMove() < 1.5 ? ff::ink : ff::dim);
    g.fillRoundedRectangle (x0, y, w * v, 10.0f, 5.0f);
    g.fillEllipse (x0 + w * v - 9.0f, y - 4.0f, 18.0f, 18.0f);
}

void ExpressionMeter::mouseDown (const MouseEvent&)
{
    PopupMenu curves, smooth;
    const char* const curveNames[3] = { "Linear", "Slow start", "Fast start" };
    for (int i = 0; i < 3; ++i) curves.addItem (200 + i, curveNames[i], true, proc.pedals().curve == i);
    const char* const smoothNames[3] = { "Off", "Low", "High" };
    for (int i = 0; i < 3; ++i) smooth.addItem (300 + i, smoothNames[i], true, proc.pedals().expSmooth == i);
    PopupMenu m;
    m.addItem (1, "Calibrate heel and toe");
    m.addItem (2, "Learn expression pedal");
    m.addSubMenu ("Curve", curves);
    m.addSubMenu ("Smoothing", smooth);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [this] (int r)
    {
        if (r == 1) proc.calibrateExpression();
        else if (r == 2) proc.learnExpression();
        else if (r >= 200 && r < 300) { proc.pedals().curve = r - 200; proc.savePedals(); }
        else if (r >= 300) { proc.pedals().expSmooth = r - 300; proc.savePedals(); }
        repaint();
    });
}

void FootInputLabel::paint (Graphics& g)
{
    g.setColour (proc.pedalsDirect() ? ff::green : ff::ring);
    g.fillEllipse (0.0f, (float) getHeight() * 0.5f - 4.0f, 8.0f, 8.0f);
    ff::label (g, String::fromUTF8 ("FOOTSWITCHES · ") + (proc.pedalsDirect() ? "HEARD DIRECTLY" : "THROUGH ABLETON") + "  v",
               getLocalBounds().withTrimmedLeft (14), Justification::centredLeft, ff::dim, 12.0f);
}

void FootInputLabel::mouseDown (const MouseEvent&)
{
    PopupMenu m;
    m.addSectionHeader ("Footswitch input");
    m.addItem (-1, proc.footInputStatus(), false, false);
    const auto chosen = proc.footDevice();
    m.addItem (10, "Find my footswitch automatically", true, chosen.isEmpty());
    const auto devices = DirectMidiInput::deviceNames();
    for (int i = 0; i < devices.size() && i < 40; ++i) m.addItem (100 + i, "Use " + devices[i], true, chosen == devices[i]);
    m.addItem (11, "Only from a MIDI track in Ableton", true, chosen == "none");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [this, devices] (int r)
    {
        if (r == 10) proc.setFootDevice ({});
        else if (r == 11) proc.setFootDevice ("none");
        else if (r >= 100 && r - 100 < devices.size()) proc.setFootDevice (devices[r - 100]);
        repaint();
    });
}

// =====================================================================================
// Pebble
// =====================================================================================
void Pebble::update (double t, double dt, float h, bool s)
{
    now = t; height = h; stopped = s;
    asleep = rawOf (proc, ParamIDs::bypass) > 0.5f;
    loud += (jmin (1.0f, proc.getEngine().ui.output.load() * 1.4f) - loud) * (float) (1.0 - std::exp (-dt / 0.05));
    const int pulse = proc.uiFootPulse.load();
    if (pulse != lastPulse) { lastPulse = pulse; jump = 0.5f; }
    jump *= (float) std::exp (-dt / 0.1);
    nodT *= (float) std::exp (-dt / 0.5);
    auto& r = Random::getSystemRandom();
    const float shake = stopped ? 0.0f : h * h * 2.4f;
    shakeX = (r.nextFloat() - 0.5f) * shake * 2.0f; shakeY = (r.nextFloat() - 0.5f) * shake;
    if (t > nextBlink) { blinkUntil = t + 0.14; nextBlink = t + 2.2 + r.nextDouble() * 3.0; }
    blinking = t < blinkUntil;
    repaint();
}

void Pebble::paint (Graphics& g)
{
    auto a = getLocalBounds().toFloat();
    const float s = a.getWidth() / 172.0f, u = asleep ? 0.0f : height;
    const float lift = jump * 14.0f - nodT * 10.0f * (float) std::sin (nodT * 12.0f);
    const float lean = u * 7.0f + (float) std::sin (now / 0.9) * 1.5f;
    const auto tf = AffineTransform::rotation (degreesToRadians (lean), 100.0f, 156.0f).translated (-100.0f + shakeX, -184.0f + shakeY - lift)
                        .scaled (s).translated (a.getCentreX() + 2.0f, a.getBottom());
    auto fill = [&] (const Path& p, Colour col, const AffineTransform& t) { g.setColour (col); g.fillPath (p, t); };
    auto ell = [&] (float cx, float cy, float rx, float ry, Colour col) { Path p; p.addEllipse (cx - rx, cy - ry, rx * 2, ry * 2); fill (p, col, tf); };
    auto stroke = [&] (const Path& p, float w, Colour col) { g.setColour (col); g.strokePath (p, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded), tf); };

    ell (107, 117, 58, 47, ff::blobShade);
    ell (100, 108, 58, 48, ff::blob);
    // eyes shut when he's asleep, blinking, or lost in it
    if (asleep || blinking || (u > 0.8f && ! stopped))
        for (float ex : { 82.0f, 122.0f }) { Path lid; lid.startNewSubPath (ex - 12, 104); lid.quadraticTo (ex, 94, ex + 12, 104); stroke (lid, 5.0f, ff::faceInk); }
    else
        for (float ex : { 82.0f, 122.0f }) { ell (ex, 102, 14, 14, ff::eye); ell (ex + 2, 103, 7, 7, ff::faceInk); }
    ell (102, 126, 6.0f + u * 7.0f, 2.5f + u * 4.0f + (asleep ? 0.0f : loud * u * 7.0f), ff::faceInk);

    // the scarf, its loose end out in the wind
    const Colour red = ff::red, darkRed (0xffc42a22);
    const float wind = degreesToRadians (u * 38.0f + (float) std::sin (now / (0.16 - 0.11 * u)) * (3.0f + u * 12.0f));
    Path tail; tail.startNewSubPath (50, 142); tail.lineTo (22, 154); tail.lineTo (30, 170); tail.lineTo (62, 156); tail.closeSubPath();
    fill (tail, darkRed, AffineTransform::rotation (wind, 58.0f, 146.0f).followedBy (tf));
    Path scarf; scarf.startNewSubPath (46, 132); scarf.quadraticTo (100, 164, 156, 130); scarf.lineTo (159, 143); scarf.quadraticTo (102, 178, 44, 146); scarf.closeSubPath();
    fill (scarf, red, tf);

    // the bobble hat
    Path hat; hat.startNewSubPath (44, 88); hat.cubicTo (46, 50, 72, 38, 101, 38); hat.cubicTo (130, 38, 156, 52, 158, 88); hat.closeSubPath();
    fill (hat, red, tf);
    Path zig; zig.startNewSubPath (58, 70);
    for (auto p : { Point<float> (70, 56), { 82, 70 }, { 94, 56 }, { 106, 70 }, { 118, 56 }, { 130, 70 }, { 142, 56 }, { 149, 66 } }) zig.lineTo (p);
    stroke (zig, 5.0f, ff::ink);
    Path brim; brim.addRoundedRectangle (38.0f, 78.0f, 126.0f, 16.0f, 8.0f);
    fill (brim, ff::ink, tf);
    ell (101, 32, 12, 12, ff::ink);
}
} // namespace ui

// =====================================================================================
// Editor
// =====================================================================================
using namespace ui;
namespace P = ParamIDs;

WhiteoutEditor::WhiteoutEditor (WhiteoutProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      presetPicker (p),
      input (p.apvts, P::input, { "GUITAR", "BASS", "SYNTH", "DRUMS" }, 12.0f),
      viewMain ("MAIN", [this] { setView (View::Main); }, 13.0f), viewDeep ("DEEP", [this] { setView (View::Deep); }, 13.0f), viewPedal ("PEDAL", [this] { setView (View::Pedal); }, 13.0f),
      snow (p), climbDial (p), scope (p),
      voice (p.apvts, P::voice, { "FLAT", "FULL", "SCOOP" }, 12.0f),
      gain (p.apvts, P::gain, "Gain", ff::grit), bass (p.apvts, P::bass, "Bass", ff::grit), treble (p.apvts, P::treble, "Treble", ff::grit),
      fuzz (p.apvts, P::fuzz, "Fuzz", ff::fuzz), tone (p.apvts, P::tone, "Tone", ff::fuzz), filter (p.apvts, P::filter, "Filter", ff::fuzz),
      mix (p.apvts, P::mix, "Mix"), level (p.apvts, P::level, "Level"), width (p.apvts, P::width, "Width"), split (p.apvts, P::split, "Low split"),
      lowGain (p.apvts, P::lowGain, "LOW GAIN"), tight (p.apvts, P::tight, "TIGHT"),
      washes (p.apvts, P::washMode, { "FOCUS", "REVERSE", "HALL" }, 12.0f), shape (p),
      blend (p.apvts, P::blend, "Blend", ff::teal), decay (p.apvts, P::decay, "Decay", ff::teal), warmth (p.apvts, P::warmth, "Warmth", ff::teal), depth (p.apvts, P::depth, "Depth", ff::teal),
      order (p.apvts, P::order, { "WALL INTO WASH", "WASH INTO WALL" }, 12.0f),
      rise (p.apvts, P::rise, "Rise", ff::red, 72), fall (p.apvts, P::fall, "Fall", ff::red, 72), keepClean (p.apvts, P::keepClean, "Keep clean", ff::red, 72), lift (p.apvts, P::lift, "Lift", ff::red, 72),
      gate (p.apvts, P::gate, "Gate", ff::ink, 72), output (p.apvts, P::output, "Output", ff::ink, 72),
      octave (p.apvts, P::octave, { "ONE UP", "TWO UP" }, 12.0f),
      expression (p), footInput (p), pebble (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (snow);
    for (auto* c : { &stageCard, &heightCard, &washCard }) addAndMakeVisible (c);
    stageCard.setTextHeight (38.0f); heightCard.setTextHeight (30.0f); washCard.setTextHeight (34.0f);

    climbSlider.setSliderStyle (Slider::LinearHorizontal);
    climbSlider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    climbSlider.setMouseCursor (MouseCursor::PointingHandCursor);
    climbAttach = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.apvts, P::climb, climbSlider);
    decay.shown = [this]
    {
        const float d = raw (P::decay);
        const int m = idx (P::washMode);
        return m == wo::WashReverse ? String (wo::reverseMs (d)) + " MS" : String (wo::washSeconds (m, d), 1) + " S";
    };

    mainOnly = { &snow, &stageCard, &heightCard, &washCard, &climbDial, &climbSlider, &scope, &voice, &gain, &bass, &treble, &fuzz, &tone, &filter, &mix, &level, &width, &split,
                 &lowGain, &tight, &washes, &shape, &blend, &decay, &warmth, &depth, &order };
    deepOnly = { &rise, &fall, &keepClean, &lift, &gate, &output, &octave };
    pedalOnly = { &expression, &footInput };
    for (auto* c : mainOnly) if (c != &snow) addAndMakeVisible (c);
    for (auto* c : deepOnly) addChildComponent (c);
    for (auto* c : pedalOnly) addChildComponent (c);
    for (auto* c : std::initializer_list<Component*> { &presetPicker, &input, &viewMain, &viewDeep, &viewPedal, &pebble, &keepButton, &bypassButton }) addAndMakeVisible (c);
    for (int i = 0; i < 4; ++i)
    {
        foot[(size_t) i] = std::make_unique<FootButton> (p, i);
        addAndMakeVisible (*foot[(size_t) i]);
        footCards[(size_t) i] = std::make_unique<FootswitchCard> (p, i);
        addChildComponent (*footCards[(size_t) i]);
        pedalOnly.push_back (footCards[(size_t) i].get());
    }

    keepButton.onDown = [this] { proc.keepNow(); };
    keepButton.onRightClick = [this] { keeperMenu(); };
    bypassButton.onDown = [this] { setParam (proc.apvts.getParameter (P::bypass), raw (P::bypass) > 0.5f ? 0.0f : 1.0f); };

    noteEditor.setTextToShowWhenEmpty ("Add a note, Enter saves", ff::dim);
    noteEditor.setFont (ff::font (13.0f));
    noteEditor.onReturnKey = [this] { closeNote (true); };
    noteEditor.onEscapeKey = [this] { closeNote (false); };
    addChildComponent (noteEditor);

    setSize (1260, 660);
    setResizable (true, true);
    setResizeLimits (630, 330, 2520, 1320);
    getConstrainer()->setFixedAspectRatio (1260.0 / 660.0);
    setView (View::Main);
    startTimerHz (60);
}

WhiteoutEditor::~WhiteoutEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void WhiteoutEditor::setView (View v)
{
    view = v;
    viewMain.setLit (v == View::Main); viewDeep.setLit (v == View::Deep); viewPedal.setLit (v == View::Pedal);
    for (auto* c : mainOnly) c->setVisible (v == View::Main);
    for (auto* c : deepOnly) c->setVisible (v == View::Deep);
    for (auto* c : pedalOnly) c->setVisible (v == View::Pedal);
    repaint();
}

void WhiteoutEditor::resized()
{
    const float s = (float) getWidth() / 1260.0f;
    for (auto* c : getChildren()) c->setTransform (AffineTransform::scale (s));

    presetPicker.setBounds (170, 24, 270, 32);
    input.setBounds (512, 24, 336, 32);
    viewMain.setBounds (968, 24, 86, 32); viewDeep.setBounds (1061, 24, 86, 32); viewPedal.setBounds (1154, 24, 86, 32);

    // climb
    snow.setBounds (20, 76, 420, 440);
    stageCard.setBounds (36, 116, 244, 76);
    heightCard.setBounds (290, 116, 134, 76);
    climbDial.setBounds (36, 196, 388, 262);
    climbSlider.setBounds (36, 460, 388, 28);

    // wall
    scope.setBounds (476, 116, 388, 62);
    voice.setBounds (580, 186, 284, 30);
    const int kx[4] = { 476, 575, 673, 772 };
    gain.setBounds (kx[1], 220, 92, 96); bass.setBounds (kx[2], 220, 92, 96); treble.setBounds (kx[3], 220, 92, 96);
    fuzz.setBounds (kx[1], 320, 92, 96); tone.setBounds (kx[2], 320, 92, 96); filter.setBounds (kx[3], 320, 92, 96);
    mix.setBounds (kx[0], 418, 92, 96); level.setBounds (kx[1], 418, 92, 96); width.setBounds (kx[2], 418, 92, 96); split.setBounds (kx[3], 418, 92, 96);
    lowGain.setBounds (476, 250, 88, 30); tight.setBounds (476, 350, 88, 30);

    // wash
    washCard.setBounds (916, 116, 308, 64);
    washes.setBounds (916, 190, 308, 32);
    shape.setBounds (916, 234, 308, 92);
    const int wx[4] = { 914, 991, 1069, 1147 };
    Dial* w[4] = { &blend, &decay, &warmth, &depth };
    for (int i = 0; i < 4; ++i) w[i]->setBounds (wx[i], 336, 78, 96);
    order.setBounds (916, 440, 308, 30);

    // deep page
    rise.setBounds (56, 124, 150, 120); fall.setBounds (254, 124, 150, 120);
    keepClean.setBounds (56, 316, 150, 120); lift.setBounds (254, 316, 150, 120);
    gate.setBounds (595, 124, 150, 120); output.setBounds (595, 316, 150, 120);
    octave.setBounds (916, 124, 308, 32);

    // pedal page
    for (int i = 0; i < 4; ++i) footCards[(size_t) i]->setBounds (20 + i * 305, 76, 290, 396);
    footInput.setBounds (24, 484, 380, 26);
    expression.setBounds (750, 482, 470, 40);

    // strip
    pebble.setBounds (28, 518, 118, 124);
    for (int i = 0; i < 4; ++i) foot[(size_t) i]->setBounds (322 + i * 142, 546, 132, 84);
    keepButton.setBounds (1046, 552, 84, 72);
    bypassButton.setBounds (1138, 552, 90, 72);
    noteEditor.setBounds (150, 604, 160, 26);
}

void WhiteoutEditor::paint (Graphics& g)
{
    g.fillAll (ff::bg);
    g.addTransform (AffineTransform::scale ((float) getWidth() / 1260.0f));
    ff::label (g, "WHITEOUT", { 20, 20, 150, 40 }, Justification::centredLeft, ff::ink, 28.0f);
    ff::label (g, "INPUT", { 460, 20, 50, 40 });

    auto face = [&] (int x, int y, int w, int h) { g.setColour (ff::face); g.fillRoundedRectangle ((float) x, (float) y, (float) w, (float) h, 12.0f); };
    auto text = [&] (const char* t, Rectangle<int> r, int lines, Justification j = Justification::topLeft)
    { g.setColour (ff::dim); g.setFont (ff::font (12.0f, 0.08f)); g.drawFittedText (String::fromUTF8 (t), r, j, lines); };
    if (view != View::Pedal) { face (20, 76, 420, 440); face (460, 76, 420, 440); face (900, 76, 340, 440); }
    if (view == View::Main)
    {
        ff::label (g, "CLIMB", { 36, 88, 200, 20 });
        ff::label (g, "EXPRESSION", { 224, 88, 200, 20 }, Justification::centredRight, ff::teal);
        ff::label (g, String::fromUTF8 ("HEEL · CLEAN"), { 36, 490, 180, 18 });
        ff::label (g, String::fromUTF8 ("TOE · EVERYTHING"), { 244, 490, 180, 18 }, Justification::centredRight, ff::red);
        ff::label (g, "WALL", { 476, 88, 100, 20 });
        ff::label (g, "TWO DISTORTIONS, SIDE BY SIDE", { 564, 88, 300, 20 }, Justification::centredRight);
        ff::label (g, "FUZZ VOICE", { 476, 190, 100, 22 });
        ff::label (g, "GRIT", { 476, 228, 80, 20 }, Justification::centredLeft, ff::grit);
        ff::label (g, "FUZZ", { 476, 328, 80, 20 }, Justification::centredLeft, ff::fuzz);
        ff::label (g, "WASH", { 916, 88, 200, 20 });
        static const char* hints[3] = { "DEPTH MOVES THE CHORUS, FROM STILL TO SEASICK", "DEPTH DIPS THE PITCH WHEN YOU DIG IN", "DEPTH FEEDS AN OCTAVE BACK INTO THE TAIL" };
        text (hints[jlimit (0, 2, idx (P::washMode))], { 916, 478, 308, 32 }, 2);
    }
    else if (view == View::Deep)
    {
        ff::label (g, String::fromUTF8 ("CLIMB · DEEPER"), { 36, 88, 200, 20 });
        text ("HOW LONG THE WALL TAKES TO ARRIVE AND LEAVE WHEN YOU STEP ON B. TURN RISE UP FOR A SWELL, DOWN FOR A SLAM", { 36, 250, 388, 50 }, 3);
        text ("KEEP CLEAN LEAVES SOME OF YOUR OWN SOUND UNDER THE WALL. LIFT IS HOW MUCH LOUDER THE TOP IS THAN YOUR PLAYING", { 36, 442, 388, 50 }, 3);
        ff::label (g, String::fromUTF8 ("WALL · DEEPER"), { 476, 88, 200, 20 });
        text ("THE GATE LISTENS TO HOW HARD YOU'VE BEEN PLAYING, SO QUIET NOTES STILL GET THROUGH. ALL THE WAY DOWN IS OFF", { 476, 250, 388, 50 }, 3);
        text ("OUTPUT TRIMS EVERYTHING, CLEAN SOUND INCLUDED", { 476, 442, 388, 50 }, 3);
        ff::label (g, String::fromUTF8 ("WASH · DEEPER"), { 916, 88, 200, 20 });
        text ("THE OCTAVE DEPTH ADDS TO THE HALL. TWO UP IS THINNER AND ICIER", { 916, 166, 308, 40 }, 2);
        ff::label (g, "THE FEET", { 916, 230, 200, 20 });
        struct Row { const char *k, *v; };
        int y = 256;
        for (const Row& r : { Row { "A", "TAP ON / OFF, HOLD FOR SILENCE" }, { "B", "TAP THE WALL IN, OR HOLD IT IN" }, { "C", "TAP WASH ON / OFF, HOLD FOR NEXT" }, { "D", "FREEZE THE WASH, TAP TO LET GO" }, { "A+B", "NEXT PRESET" }, { "C+D", "HOLD 1 S FOR KEEPER" } })
        {
            g.setColour (ff::ring); g.fillRect (916, y, 308, 2);
            ff::label (g, r.k, { 916, y + 4, 50, 28 }, Justification::centredLeft, ff::ink, 14.0f);
            ff::label (g, r.v, { 960, y + 4, 264, 28 }, Justification::centredRight, ff::dim, 12.0f);
            y += 36;
        }
    }
    else
        ff::label (g, "SET UP IN ABLETON: TURN TRACK, SYNC AND REMOTE OFF FOR YOUR FOOTSWITCH IN SETTINGS, TEMPO AND MIDI. WHITEOUT READS IT DIRECTLY.", { 24, 514, 1200, 18 }, Justification::centredLeft, ff::dim, 11.0f);

    // the strip
    face (20, 532, 1220, 112);
    ff::label (g, "PEBBLE", { 150, 548, 160, 16 });
    g.setColour (ff::ink); g.setFont (ff::font (22.0f, 0.04f));
    g.drawFittedText (mood, { 150, 566, 168, 30 }, Justification::centredLeft, 1, 0.6f);
    if (! noteEditor.isVisible()) ff::label (g, moodSub, { 150, 598, 170, 18 });
    ff::label (g, "EXPRESSION", { 892, 550, 150, 18 });
    ff::label (g, "CLIMB", { 892, 572, 150, 18 }, Justification::centredLeft, ff::teal);
    ff::label (g, "A+B NEXT PRESET", { 892, 594, 150, 18 });
}

void WhiteoutEditor::keeperMenu()
{
    PopupMenu m;
    m.addItem (1, "Add a note to Keeper No. " + String (proc.lastKeeper()), proc.lastKeeper() > 0);
    m.addItem (2, "Export for Claude");
    m.addItem (3, "Open the Keepers folder");
    m.addSeparator();
    m.addItem (5, "Live", true, proc.keeperLive());
    m.addItem (6, "Studio", true, ! proc.keeperLive());
    m.addItem (4, "Learn a Keeper footswitch");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&keepButton), [this] (int r)
    {
        if (r == 1)
        {
            noteNumber = proc.lastKeeper();
            noteEditor.clear();
            noteEditor.setVisible (true);
            noteEditor.grabKeyboardFocus();
            noteUntil = nowSeconds() + 20.0;
        }
        else if (r == 2) proc.exportKeepers();
        else if (r == 3) proc.openKeepersFolder();
        else if (r == 4) proc.learnKeeper();
        else if (r == 5 || r == 6) proc.setKeeperLive (r == 5);
    });
}

void WhiteoutEditor::closeNote (bool save)
{
    if (save) proc.addKeeperNote (noteNumber, noteEditor.getText());
    if (save && noteEditor.getText().trim().isNotEmpty()) proc.say ("NOTED");
    noteEditor.setVisible (false);
    noteEditor.clear();
    noteUntil = 0.0;
    repaint();
}

void WhiteoutEditor::timerCallback()
{
    const double now = nowSeconds();
    const double dt = jlimit (0.0, 0.1, now - lastTick);
    lastTick = now;
    auto& u = proc.getEngine().ui;
    const bool bypassed = raw (P::bypass) > 0.5f, stopped = u.silent.load();
    const float climbed = u.climb.load();
    height += ((bypassed ? 0.0f : climbed) - height) * (float) jmin (1.0, dt * 16.0);

    for (auto* c : { &stageCard, &heightCard, &washCard }) c->advance (dt);
    stageCard.setValue (stopped ? "DEAD STOP" : stageAt (climbed).name);
    heightCard.setNow (String (roundToInt (climbed * 100.0f)) + "%");
    static const char* names[3] = { "FOCUS", "REVERSE", "HALL" };
    const int wash = jlimit (0, 2, idx (P::washMode));
    washCard.setValue (names[wash]);
    if (wash != lastWash) { lastWash = wash; repaint(); }

    presetPicker.repaint();
    if (view == View::Main) { snow.update (dt, height, stopped); climbDial.repaint(); scope.repaint(); shape.repaint(); decay.repaint(); }

    // the strip
    const bool wallUp = raw (P::wallIn) > 0.5f, washOn = raw (P::washOn) > 0.5f, held = raw (P::freeze) > 0.5f;
    foot[0]->setJob ("ON / OFF", "HOLD SILENCE", stopped);
    foot[1]->setJob ("WALL IN / OUT", "OR WHILE HELD", wallUp);
    foot[2]->setJob ("WASH ON / OFF", "HOLD NEXT", washOn);
    foot[3]->setJob ("FREEZE WASH", "TAP TO LET GO", held);
    for (auto& f : foot) f->repaint();

    String md, sub = held ? "WASH FROZEN" : (washOn ? "WALL AND WASH" : "WALL ONLY");
    if (now - proc.uiMessageAt < 2.0 && proc.uiMessage.isNotEmpty() && ! stopped) md = proc.uiMessage;
    else if (bypassed) { md = "HIBERNATING"; sub = "BYPASSED"; }
    else if (stopped) md = "SILENCE";
    else md = climbed < 0.12f ? "HUSHED" : (climbed < 0.45f ? "GATHERING" : (climbed < 0.8f ? "ROARING" : "LOST IN IT"));
    if (md != mood || sub != moodSub) { mood = md; moodSub = sub; repaint (Rectangle<int> (140, 540, 190, 90).transformedBy (AffineTransform::scale ((float) getWidth() / 1260.0f))); }

    bypassButton.set (bypassed ? "OFF" : "ON", "BYPASS", bypassed ? ff::line : ff::ink);
    keepButton.set (proc.learningWhat() == WhiteoutProcessor::LearnKeeper ? "PRESS IT" : "KEEP", "HOLD C+D", ff::line);

    // Keeper: Pebble nods, a note field for ten seconds
    const int kp = proc.uiKeepPulse.load();
    if (kp != lastKeepPulse)
    {
        lastKeepPulse = kp;
        pebble.nod();
        noteNumber = proc.lastKeeper();
        noteEditor.clear();
        noteEditor.setVisible (true);
        noteUntil = now + 10.0;
    }
    if (noteEditor.isVisible() && now > noteUntil && ! noteEditor.hasKeyboardFocus (true)) closeNote (false);

    if (view == View::Pedal) { for (auto& c : footCards) c->tick(); expression.repaint(); footInput.repaint(); }
    pebble.update (now, dt, height, stopped);
}
