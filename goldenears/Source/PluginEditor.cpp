#include "PluginEditor.h"
#include "FaceData.h"

#include <cmath>

namespace
{
const juce::Colour goldHi   { 0xfffff3b0 };
const juce::Colour gold     { 0xffffd34d };
const juce::Colour goldDeep { 0xff9a6a00 };
const juce::Colour inkDark  { 0xff1a0d00 };
// The design's score-bar interior, sampled from the artwork:
// the live SCORE / XP / RANK labels sit on this so they cover
// the design's printed example values (87% / +420 / MIX
// ENGINEER) with the bar's own colour and show the real ones.
const juce::Colour scoreBarInk { 0xff14100c };
}

//==============================================================================
GoldenLookAndFeel::GoldenLookAndFeel()
{
    // The preset box is dressed as the design's own plaque:
    // solid gold, dark lettering.
    setColour (juce::ComboBox::backgroundColourId, gold);
    setColour (juce::ComboBox::textColourId, inkDark);
    setColour (juce::ComboBox::outlineColourId, goldDeep);
    setColour (juce::ComboBox::arrowColourId, inkDark);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff200505));
    setColour (juce::PopupMenu::textColourId, gold);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff5a1010));
    setColour (juce::PopupMenu::highlightedTextColourId, goldHi);
    setColour (juce::Label::textColourId, gold);
    setColour (juce::Slider::textBoxTextColourId, gold);
}

void GoldenLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                                          juce::Slider& slider)
{
    // A live jeweled gold knob drawn over the design's printed
    // knob, same size, same gold: sunburst tick ring, gold body,
    // dark jewel heart, and a dark pointer so the position reads
    // at a glance (the printed knob underneath never moves).
    const float radius = (float) juce::jmin (width, height) * 0.5f - 4.0f;
    const float centreX = x + width * 0.5f, centreY = y + height * 0.5f;
    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
    const bool isDown = slider.isMouseButtonDown();

    // Sunburst ticks, like the design's knobs.
    g.setColour (goldDeep);
    const int ticks = 11;
    for (int i = 0; i < ticks; ++i)
    {
        const float a = rotaryStartAngle + (float) i / (float) (ticks - 1) * (rotaryEndAngle - rotaryStartAngle);
        const float c = std::cos (a), s = std::sin (a);
        g.drawLine (centreX + s * (radius - 1.0f), centreY - c * (radius - 1.0f),
                    centreX + s * (radius + 3.0f), centreY - c * (radius + 3.0f), 1.6f);
    }
    // Body: gold, lit from the top.
    juce::ColourGradient bodyGrad (juce::Colour (0xffffe27a), centreX, centreY - radius,
                                   juce::Colour (0xffb8860b), centreX, centreY + radius, false);
    g.setGradientFill (bodyGrad);
    g.fillEllipse (centreX - radius, centreY - radius, radius * 2.0f, radius * 2.0f);
    g.setColour (isDown ? goldHi : goldDeep);
    g.drawEllipse (centreX - radius, centreY - radius, radius * 2.0f, radius * 2.0f, 2.0f);
    g.setColour (goldHi.withAlpha (0.7f));
    g.drawEllipse (centreX - radius * 0.74f, centreY - radius * 0.74f,
                   radius * 1.48f, radius * 1.48f, 1.0f);
    // Pointer: a dark wedge from the jewel to the rim.
    juce::Path pointer;
    pointer.addTriangle (-3.2f, -radius * 0.30f, 3.2f, -radius * 0.30f, 0.0f, -radius * 0.94f);
    g.setColour (inkDark);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centreX, centreY));
    // The jewel heart.
    juce::ColourGradient jewel (juce::Colour (0xff8a1420), centreX, centreY - radius * 0.4f,
                                juce::Colour (0xff2a0208), centreX, centreY + radius * 0.4f, false);
    g.setGradientFill (jewel);
    g.fillEllipse (centreX - radius * 0.34f, centreY - radius * 0.34f, radius * 0.68f, radius * 0.68f);
    g.setColour (goldHi);
    g.drawEllipse (centreX - radius * 0.34f, centreY - radius * 0.34f, radius * 0.68f, radius * 0.68f, 1.2f);
    g.setColour (goldHi);
    g.fillEllipse (centreX - 2.2f, centreY - 2.2f, 4.4f, 4.4f);
}

void GoldenLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                      int buttonX, int buttonY, int buttonW, int buttonH,
                                      juce::ComboBox& box)
{
    // A real ComboBox dressed as the design's preset plaque:
    // solid gold plate, raised, dark lettering, dark chevron.
    auto bounds = juce::Rectangle<int> (0, 0, width, height).toFloat();
    juce::ColourGradient grad (goldHi, 0.0f, 0.0f, juce::Colour (0xffc99700), 0.0f, (float) height, false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (bounds, 7.0f);
    g.setColour (goldDeep);
    g.drawRoundedRectangle (bounds.reduced (1.0f), 7.0f, 2.0f);
    g.setColour (inkDark.withAlpha (0.55f));
    g.drawRoundedRectangle (bounds.reduced (4.0f), 5.0f, 1.0f);
    juce::Path arrow;
    const float cx = buttonX + buttonW * 0.5f, cy = buttonY + buttonH * 0.5f;
    arrow.addTriangle (cx - 6.0f, cy - 3.5f, cx + 6.0f, cy - 3.5f, cx, cy + 5.0f);
    g.setColour (inkDark);
    g.fillPath (arrow);
    juce::ignoreUnused (box);
}

juce::Font GoldenLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return juce::Font (juce::FontOptions (16.0f, juce::Font::bold));
}

void GoldenLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (10, 1, box.getWidth() - 34, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
    label.setJustificationType (juce::Justification::centredLeft);
}

void GoldenLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (juce::Colour (0xff200505));
    g.setColour (goldDeep);
    g.drawRect (0, 0, width, height, 2);
}

juce::Font GoldenLookAndFeel::getPopupMenuFont()
{
    return juce::Font (juce::FontOptions (17.0f, juce::Font::bold));
}

void GoldenLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area,
                                           bool isSeparator, bool, bool isHighlighted, bool isTicked,
                                           bool, const juce::String& text, const juce::String&,
                                           const juce::Drawable*, const juce::Colour*)
{
    if (isSeparator)
    {
        g.setColour (goldDeep);
        g.fillRect (area.getX() + 6, area.getCentreY(), area.getWidth() - 12, 1);
        return;
    }
    if (isHighlighted)
    {
        g.setColour (juce::Colour (0xff5a1010));
        g.fillRect (area);
    }
    g.setColour (isHighlighted ? goldHi : gold);
    g.setFont (getPopupMenuFont());
    g.drawText ((isTicked ? juce::String (juce::CharPointer_UTF8 ("\xe2\x9c\x93 ")) : juce::String()) + text,
                area.reduced (10, 0), juce::Justification::centredLeft, true);
}

//==============================================================================
void CrownButton::paint (juce::Graphics& g)
{
    // Transparent over the design's crown: only the LEARN state
    // halo is painted, around the crown, never across it.
    const int status = proc.getLearnStatus();
    if (status != 1 && status != 2) return;
    auto bounds = getLocalBounds().toFloat().reduced (2.0f);
    if (status == 1)
    {
        const double now = juce::Time::getMillisecondCounter();
        const float pulse = 0.5f + 0.5f * (float) std::sin (now * 0.012);
        g.setColour (gold.withAlpha (0.08f + 0.08f * pulse));
        g.fillEllipse (bounds);
        g.setColour (gold.withAlpha (0.45f + 0.40f * pulse));
        g.drawEllipse (bounds, 3.0f);
    }
    else
    {
        g.setColour (juce::Colour (0xffd21f3c).withAlpha (0.13f));
        g.fillEllipse (bounds);
        g.setColour (juce::Colour (0xffd21f3c).withAlpha (0.55f));
        g.drawEllipse (bounds, 3.0f);
    }
}

void CrownButton::mouseDown (const juce::MouseEvent&)
{
    if (auto* p = proc.getValueTreeState().getParameter ("learn"))
        p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f);
    repaint();
}

//==============================================================================
void ModePlate::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const int mode = (int) proc.getValueTreeState().getRawParameterValue ("compmode")->load();
    g.setColour (juce::Colour (0xff0d0202));
    g.fillRoundedRectangle (bounds, 4.0f);
    g.setColour (goldDeep);
    g.drawRoundedRectangle (bounds.reduced (0.75f), 4.0f, 1.2f);
    auto half = bounds.withWidth (bounds.getWidth() * 0.5f);
    for (int i = 0; i < 2; ++i)
    {
        auto r = half.translated (i * half.getWidth(), 0.0f);
        const bool active = mode == i;
        if (active)
        {
            g.setColour (gold);
            g.fillRoundedRectangle (r.reduced (1.5f), 3.0f);
        }
        g.setColour (active ? inkDark : gold);
        g.setFont (juce::Font (juce::FontOptions (juce::jmin (11.0f, bounds.getHeight() * 0.58f), juce::Font::bold)));
        g.drawText (i == 0 ? "FET" : "OPTO", r, juce::Justification::centred, false);
    }
}

void ModePlate::mouseDown (const juce::MouseEvent& e)
{
    const int mode = e.x < getWidth() / 2 ? 0 : 1;
    if (auto* p = proc.getValueTreeState().getParameter ("compmode"))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) mode));
    repaint();
}

//==============================================================================
void GrMeter::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff0d0202));
    g.fillRoundedRectangle (bounds, 3.0f);
    const float gr = juce::jlimit (0.0f, 24.0f, proc.getGrDb());
    if (gr > 0.05f)
    {
        auto fill = bounds.reduced (1.5f).withWidth ((bounds.getWidth() - 3.0f) * (gr / 24.0f));
        juce::ColourGradient grad (juce::Colour (0xffffb84d), fill.getX(), 0.0f,
                                   juce::Colour (0xffd21f3c), fill.getRight(), 0.0f, false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (fill, 2.0f);
    }
    g.setColour (goldDeep);
    g.drawRoundedRectangle (bounds.reduced (0.75f), 3.0f, 1.0f);
}

//==============================================================================
void GraphView::paint (juce::Graphics& g)
{
    // Inside the design's spectrum window only: an opaque dark
    // pane covers the design's printed glow art, then the LIVE
    // spectrum + curve draw on it. The bottom band is left dark
    // for the GR meter that sits there.
    auto bounds = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xf50a0303));
    g.fillRect (bounds);
    const float w = bounds.getWidth();
    const float h = bounds.getHeight() - 22.0f; // drawing height above the GR band
    auto freqToX = [w] (double f) {
        return (float) ((std::log10 (f) - std::log10 (20.0)) / (std::log10 (20000.0) - std::log10 (20.0)) * w);
    };
    // Grid: 0 dB line + freq markers.
    const float zeroY = h * 0.40f;
    g.setColour (gold.withAlpha (0.18f));
    g.drawHorizontalLine ((int) zeroY, 4.0f, w - 4.0f);
    g.setFont (juce::Font (juce::FontOptions (8.5f)));
    g.setColour (juce::Colours::grey);
    for (double f : { 100.0, 1000.0, 10000.0 })
    {
        const float x = freqToX (f);
        g.drawVerticalLine ((int) x, 4.0f, h - 12.0f);
        g.drawText (f == 100.0 ? "100" : (f == 1000.0 ? "1k" : "10k"),
                    juce::Rectangle<float> (x - 12.0f, h - 12.0f, 24.0f, 10.0f),
                    juce::Justification::centred, false);
    }
    // Filled spectrum (input tap): smooth shape through the 32
    // band readings - hills, never a thin wavy line.
    juce::Path spec;
    bool started = false;
    float prevX = 0.0f, prevY = 0.0f;
    for (int band = 0; band < GoldenEarsProcessor::numSpecBands; ++band)
    {
        const float x = freqToX (GoldenEarsProcessor::specCentreHz (band));
        const float db = proc.getSpecDb (band);
        const float v = juce::jlimit (0.0f, 1.0f, (db + 66.0f) / 54.0f);
        const float y = (h - 14.0f) - v * (h - 26.0f);
        if (! started) { spec.startNewSubPath (x, y); started = true; }
        else spec.quadraticTo (prevX, prevY, (prevX + x) * 0.5f, (prevY + y) * 0.5f);
        prevX = x; prevY = y;
    }
    if (started)
    {
        spec.lineTo (prevX, prevY);
        juce::Path fill = spec;
        fill.lineTo (w - 2.0f, h - 13.0f);
        fill.lineTo (2.0f, h - 13.0f);
        fill.closeSubPath();
        g.setColour (juce::Colour (0xff8a7f72).withAlpha (0.45f));
        g.fillPath (fill);
        g.setColour (juce::Colour (0xffcfc4b4).withAlpha (0.8f));
        g.strokePath (spec, juce::PathStrokeType (1.4f));
    }
    // The EQ curve: the actual biquad response at the EFFECTIVE
    // gains (balance x the EQ face knob's scale), drawn thick gold.
    auto& apvts = proc.getValueTreeState();
    const float f = GoldenEarsProcessor::eqScale (apvts.getRawParameterValue ("eq")->load());
    const float eql = apvts.getRawParameterValue ("eqlow")->load() * f;
    const float eqm = apvts.getRawParameterValue ("eqmid")->load() * f;
    const float eqh = apvts.getRawParameterValue ("eqhigh")->load() * f;
    const float air = apvts.getRawParameterValue ("air")->load();
    const double sr = juce::jmax (proc.getSampleRate(), 8000.0);
    juce::Path curve;
    const float yScale = (h * 0.34f) / 15.0f;
    for (float px = 2.0f; px <= w - 2.0f; px += 3.0f)
    {
        const double fr = 20.0 * std::pow (1000.0, (double) px / (double) w);
        const float db = GoldenEarsProcessor::eqResponseDb (eql, eqm, eqh, air, sr, fr);
        const float y = juce::jlimit (3.0f, h - 13.0f, zeroY - db * yScale);
        if (px <= 2.5f) curve.startNewSubPath (px, y);
        else curve.lineTo (px, y);
    }
    g.setColour (gold.withAlpha (0.25f));
    g.strokePath (curve, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (gold);
    g.strokePath (curve, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

//==============================================================================
void ABPlate::paint (juce::Graphics& g)
{
    // Seated exactly on the design's printed A-B switch (fix
    // round B): the frame holds three segments - A | blank |
    // B. Showing A paints nothing at all: the design's own lit
    // A and dark B already read as that state. Showing B
    // covers A with the inactive dress (dark segment, gold
    // letter - the design's own language, mirrored from its
    // printed B) and lights B gold with a dark letter, like
    // the design's lit A. Nothing ever paints outside the two
    // segments, and the blank middle segment is never touched.
    if (! proc.isShowingB()) return;
    auto b = getLocalBounds().toFloat();
    // Segment interiors as fractions of the frame (design px:
    // A 450..471, B 499..528 of frame 443..529; y 582..602 of
    // 579..607) so the dress scales with the window.
    auto segA = juce::Rectangle<float> (b.getX() + b.getWidth() * (7.0f / 86.0f),
                                        b.getY() + b.getHeight() * (3.0f / 28.0f),
                                        b.getWidth() * (21.0f / 86.0f),
                                        b.getHeight() * (20.0f / 28.0f));
    auto segB = juce::Rectangle<float> (b.getX() + b.getWidth() * (56.0f / 86.0f),
                                        b.getY() + b.getHeight() * (3.0f / 28.0f),
                                        b.getWidth() * (29.0f / 86.0f),
                                        b.getHeight() * (20.0f / 28.0f));
    g.setColour (juce::Colour (0xff17110a));
    g.fillRoundedRectangle (segA, 3.0f);
    g.setColour (gold);
    g.setFont (juce::Font (juce::FontOptions (segA.getHeight() * 0.72f, juce::Font::bold)));
    g.drawText ("A", segA, juce::Justification::centred, false);
    g.setColour (gold.withAlpha (0.95f));
    g.fillRoundedRectangle (segB, 3.0f);
    g.setColour (inkDark);
    g.setFont (juce::Font (juce::FontOptions (segB.getHeight() * 0.72f, juce::Font::bold)));
    g.drawText ("B", segB, juce::Justification::centred, false);
}

void ABPlate::mouseDown (const juce::MouseEvent&) { proc.toggleAB(); repaint(); }

//==============================================================================
bool BypassPlate::isOn() const
{
    return proc.getValueTreeState().getRawParameterValue ("bypass")->load() > 0.5f;
}

void BypassPlate::paint (juce::Graphics& g)
{
    // Off: nothing - the design's gold BYPASS plaque shows.
    // On: a red state laid over the plaque, readable across the room.
    if (! isOn()) return;
    auto bounds = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff7d1a1a).withAlpha (0.88f));
    g.fillRoundedRectangle (bounds, 7.0f);
    g.setColour (juce::Colour (0xffff5a5a));
    g.drawRoundedRectangle (bounds.reduced (1.0f), 7.0f, 2.0f);
    g.setColour (juce::Colour (0xffffd7d7));
    g.setFont (juce::Font (juce::FontOptions (bounds.getHeight() * 0.32f, juce::Font::bold)));
    g.drawText ("BYPASS ON - DRY", bounds, juce::Justification::centred, false);
}

void BypassPlate::mouseDown (const juce::MouseEvent&)
{
    if (auto* p = proc.getValueTreeState().getParameter ("bypass"))
        p->setValueNotifyingHost (isOn() ? 0.0f : 1.0f);
    repaint();
}

//==============================================================================
void PlaqueButton::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    if (transparentDress)
    {
        // Poster-face dress: the design's own plaque + lettering
        // show; only the live highlight is painted.
        if (highlighted)
        {
            g.setColour (goldHi.withAlpha (0.35f));
            g.fillRoundedRectangle (bounds.reduced (3.0f), 8.0f);
            g.setColour (gold.withAlpha (0.85f));
            g.drawRoundedRectangle (bounds.reduced (2.0f), 8.0f, 2.0f);
        }
        return;
    }
    g.setColour (juce::Colour (0xff0d0202));
    g.fillRoundedRectangle (bounds, 6.0f);
    if (highlighted)
    {
        g.setColour (gold);
        g.fillRoundedRectangle (bounds.reduced (2.0f), 5.0f);
    }
    g.setColour (enabledFlag ? gold : goldDeep);
    g.drawRoundedRectangle (bounds.reduced (1.0f), 6.0f, 1.8f);
    g.setColour (highlighted ? inkDark : (enabledFlag ? gold : goldDeep));
    g.setFont (juce::Font (juce::FontOptions (juce::jmin (17.0f, bounds.getHeight() * 0.42f), juce::Font::bold)));
    g.drawText (label, bounds, juce::Justification::centred, false);
}

//==============================================================================
AnswerButton::AnswerButton (GoldenEarsProcessor& p, int bandIndex) : proc (p), band (bandIndex) {}

void AnswerButton::paint (juce::Graphics& g)
{
    // Transparent over the design's gold answer plaque: the
    // lettering is the design's own. Live round = a gold inner
    // outline; the verdict lays its colour over the plaque.
    auto bounds = getLocalBounds().toFloat();
    const bool active = proc.getTrainActive();
    const int verdict = proc.getTrainVerdict();
    const bool isAnswer = verdict > 0 && proc.getTrainLastAnswer() == band;
    const bool isWrongPick = verdict == 2 && proc.getTrainLastGuess() == band;
    if (isAnswer)
    {
        g.setColour (juce::Colour (0xff2e7d32).withAlpha (0.45f));
        g.fillRoundedRectangle (bounds.reduced (4.0f), 9.0f);
        g.setColour (goldHi);
        g.drawRoundedRectangle (bounds.reduced (3.0f), 9.0f, 3.0f);
    }
    else if (isWrongPick)
    {
        g.setColour (juce::Colour (0xffb02020).withAlpha (0.50f));
        g.fillRoundedRectangle (bounds.reduced (4.0f), 9.0f);
        g.setColour (juce::Colour (0xffff5a5a));
        g.drawRoundedRectangle (bounds.reduced (3.0f), 9.0f, 3.0f);
    }
    else if (active)
    {
        g.setColour (gold.withAlpha (0.55f));
        g.drawRoundedRectangle (bounds.reduced (6.0f), 8.0f, 2.0f);
    }
}

void AnswerButton::mouseDown (const juce::MouseEvent&)
{
    if (! proc.getTrainActive()) return;
    if (auto* p = proc.getValueTreeState().getParameter ("trainguess"))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) (band + 1)));
    repaint();
}

//==============================================================================
GoldenEarsContent::GoldenEarsContent (GoldenEarsProcessor& p) : proc (p)
{
    // THE face: the approved design itself, embedded.
    faceImage = juce::ImageFileFormat::loadFrom (GoldenEarsFaceData::goldenEarsFace,
                                                 (size_t) GoldenEarsFaceData::goldenEarsFaceSize);
    setLookAndFeel (&laf);
    auto setupKnob = [this] (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setLookAndFeel (&laf);
        addAndMakeVisible (s);
    };
    setupKnob (eqKnob); setupKnob (compKnob); setupKnob (satKnob);
    setupKnob (clipKnob); setupKnob (airKnob);
    auto& st = proc.getValueTreeState();
    eqAtt = std::make_unique<SliderAttachment> (st, "eq", eqKnob);
    compAtt = std::make_unique<SliderAttachment> (st, "comp", compKnob);
    satAtt = std::make_unique<SliderAttachment> (st, "sat", satKnob);
    clipAtt = std::make_unique<SliderAttachment> (st, "clip", clipKnob);
    airAtt = std::make_unique<SliderAttachment> (st, "air", airKnob);

    addAndMakeVisible (crown);
    addAndMakeVisible (modePlate);
    addAndMakeVisible (grMeter);
    addAndMakeVisible (graph);
    statusLabel.toFront (false); // status headlines the window
    addAndMakeVisible (abPlate);
    addAndMakeVisible (bypassPlate);

    // The trainer display is the START control (press it to
    // start a round); COMPARE A / B sit on their plaques.
    startButton.setTransparentDress (true);
    startButton.setClick ([this] { setParam01 ("trainstart", 1.0f); });
    listenA.setTransparentDress (true);
    listenA.setClick ([this] { setParam01 ("trainab", 0.0f); });
    listenB.setTransparentDress (true);
    listenB.setClick ([this] { setParam01 ("trainab", 1.0f); });
    addAndMakeVisible (startButton);
    addAndMakeVisible (listenA);
    addAndMakeVisible (listenB);
    addAndMakeVisible (answer0); addAndMakeVisible (answer1);
    addAndMakeVisible (answer2); addAndMakeVisible (answer3);

    presetBox.setLookAndFeel (&laf);
    for (int i = 0; i < GoldenEarsProcessor::numPresets; ++i)
        presetBox.addItem (GoldenEarsProcessor::presetName (i), i + 1);
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedId() - 1;
        if (idx >= 0) proc.applyPreset (idx);
    };
    presetBox.setSelectedId (proc.getCurrentPreset() + 1, juce::dontSendNotification);
    addAndMakeVisible (presetBox);

    auto styleLabel = [] (juce::Label& l, float fontSize, juce::Justification just)
    {
        l.setFont (juce::Font (juce::FontOptions (fontSize, juce::Font::bold)));
        l.setColour (juce::Label::textColourId, gold);
        l.setJustificationType (just);
        l.setInterceptsMouseClicks (false, false);
    };
    for (auto* l : { &eqVal, &compVal, &satVal, &clipVal, &airVal })
    {
        styleLabel (*l, 10.5f, juce::Justification::centred);
        addAndMakeVisible (*l);
    }
    styleLabel (statusLabel, 10.5f, juce::Justification::centred);
    // LEARN status lives as the spectrum window's headline
    // line: the design leaves no clear marble pocket for it
    // (the caption plaques' flourishes take both), and the
    // window is a live display we own. A near-opaque dark
    // backing keeps it readable over the curve.
    statusLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xd90c0302));
    styleLabel (inLabel, 11.0f, juce::Justification::centred);
    styleLabel (outLabel, 11.0f, juce::Justification::centred);
    styleLabel (grNumLabel, 10.5f, juce::Justification::centred);
    styleLabel (questionLabel, 13.5f, juce::Justification::centred);
    questionLabel.setColour (juce::Label::textColourId, goldHi);
    // The display labels are opaque in the display's own
    // interior colour: the design's display carries its printed
    // example question, and the live question/feedback must
    // cover it completely, edge to edge of the interior.
    questionLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff0c0302));
    styleLabel (feedbackLabel, 11.0f, juce::Justification::centred);
    feedbackLabel.setMinimumHorizontalScale (0.8f);
    feedbackLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff0c0302));
    // SCORE / XP / RANK: live readouts on the bar's own colour,
    // covering the design's printed example values.
    for (auto* l : { &scoreLabel, &xpLabel })
    {
        styleLabel (*l, 17.0f, juce::Justification::centred);
        l->setColour (juce::Label::backgroundColourId, scoreBarInk);
        addAndMakeVisible (*l);
    }
    styleLabel (rankLabel, 10.5f, juce::Justification::centred);
    rankLabel.setColour (juce::Label::backgroundColourId, scoreBarInk);
    rankLabel.setMinimumHorizontalScale (0.6f); // "ASSISTANT ENGINEER" must survive 600x400 whole
    addAndMakeVisible (rankLabel);
    for (auto* l : { &statusLabel, &inLabel, &outLabel, &grNumLabel, &questionLabel, &feedbackLabel })
        addAndMakeVisible (*l);

    // A fresh editor open shows a clean trainer (fix round
    // A): a verdict left over from a previous window must
    // never greet him. Score/XP/history are the processor's
    // and are untouched.
    proc.clearTrainVerdict();

    startTimerHz (30);
    timerCallback();
}

GoldenEarsContent::~GoldenEarsContent()
{
    stopTimer();
    setLookAndFeel (nullptr);
    for (auto* s : { &eqKnob, &compKnob, &satKnob, &clipKnob, &airKnob })
        s->setLookAndFeel (nullptr);
    presetBox.setLookAndFeel (nullptr);
}

void GoldenEarsContent::setParam01 (const char* id, float v01)
{
    if (auto* p = proc.getValueTreeState().getParameter (id))
        p->setValueNotifyingHost (v01);
}

void GoldenEarsContent::paint (juce::Graphics& g)
{
    // The approved design, drawn as the face (aspect is locked
    // by the editor constrainer, so it never distorts).
    g.drawImage (faceImage, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
}

void GoldenEarsContent::resized()
{
    // Every bounds below is a seat measured on the approved
    // design (960x640 design space). See REPORT.md STANDARDS
    // FIX for the full mapping table.
    crown.setBounds (ds (392, 57, 175, 105));
    inLabel.setBounds (ds (58, 112, 320, 20));
    outLabel.setBounds (ds (582, 112, 320, 20));
    eqKnob.setBounds (ds (70, 182, 64, 64));
    compKnob.setBounds (ds (152, 182, 64, 64));
    satKnob.setBounds (ds (232, 182, 64, 64));
    clipKnob.setBounds (ds (313, 182, 64, 64));
    airKnob.setBounds (ds (393, 182, 64, 64));
    eqVal.setBounds (ds (67, 292, 70, 12));
    compVal.setBounds (ds (149, 292, 70, 12));
    satVal.setBounds (ds (229, 292, 70, 12));
    clipVal.setBounds (ds (310, 292, 70, 12));
    airVal.setBounds (ds (390, 292, 70, 12));
    modePlate.setBounds (ds (141, 272, 83, 18));
    graph.setBounds (ds (76, 314, 388, 190));
    statusLabel.setBounds (ds (84, 318, 372, 15));
    grMeter.setBounds (ds (84, 486, 176, 9));
    grNumLabel.setBounds (ds (264, 483, 64, 14));
    questionLabel.setBounds (ds (522, 164, 336, 27));
    feedbackLabel.setBounds (ds (522, 191, 336, 21));
    startButton.setBounds (ds (522, 164, 336, 46));
    listenA.setBounds (ds (540, 420, 150, 52));
    listenB.setBounds (ds (698, 420, 150, 52));
    answer0.setBounds (ds (530, 230, 167, 74));
    answer1.setBounds (ds (698, 230, 167, 74));
    answer2.setBounds (ds (530, 313, 167, 74));
    answer3.setBounds (ds (698, 313, 167, 74));
    scoreLabel.setBounds (ds (540, 483, 64, 26));
    xpLabel.setBounds (ds (606, 480, 94, 28));
    rankLabel.setBounds (ds (732, 487, 140, 22));
    presetBox.setBounds (ds (100, 576, 272, 40));
    abPlate.setBounds (ds (443, 579, 86, 28)); // the design's printed switch frame (fix round B)
    bypassPlate.setBounds (ds (622, 575, 230, 42));
}

void GoldenEarsContent::timerCallback()
{
    auto& st = proc.getValueTreeState();
    auto raw = [&st] (const char* id) { return st.getRawParameterValue (id)->load(); };
    auto fmtDb = [] (float v) { return (v >= 0.0f ? "+" : "") + juce::String (v, 1) + " dB"; };
    eqVal.setText (fmtDb (raw ("eq")), juce::dontSendNotification);
    compVal.setText (juce::String (juce::roundToInt (raw ("comp"))), juce::dontSendNotification);
    satVal.setText (juce::String (juce::roundToInt (raw ("sat"))), juce::dontSendNotification);
    clipVal.setText (juce::String (juce::roundToInt (raw ("clip"))), juce::dontSendNotification);
    airVal.setText (fmtDb (raw ("air")), juce::dontSendNotification);

    // LEARN stall watch (fix round C): if LEARN's elapsed
    // listen time stops advancing while the wall clock runs
    // (the host stopped feeding blocks), say so plainly and
    // ask the processor to settle into the no-signal end
    // state on the next block that ever arrives.
    if (proc.getLearnStatus() == 1)
    {
        const float el = proc.getLearnElapsedSeconds();
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        if (learnAdvanceWallMs < 0.0 || el != lastLearnElapsedSeen)
        {
            lastLearnElapsedSeen = el;
            learnAdvanceWallMs = nowMs;
            learnStalledOut = false;
        }
        else if (! learnStalledOut && nowMs - learnAdvanceWallMs >= learnStallMs)
        {
            learnStalledOut = true;
            proc.requestLearnAbort();
        }
    }
    else
    {
        lastLearnElapsedSeen = -1.0f;
        learnAdvanceWallMs = -1.0;
        learnStalledOut = false;
    }

    switch (proc.getLearnStatus())
    {
        case 1:
            // The headline tells the same truth as the IN
            // meter (fix round C): the live input loudness
            // while there is signal, a plain NO SIGNAL when
            // there is not - never the accumulator's floor
            // value dressed up as a measurement.
            if (learnStalledOut)
                statusLabel.setText ("NO SIGNAL - PLAY THE TRACK", juce::dontSendNotification);
            else if (proc.getInputPeakDb() < -59.9f)
                statusLabel.setText ("LISTENING... NO SIGNAL", juce::dontSendNotification);
            else
                statusLabel.setText ("LISTENING... " + juce::String (proc.getInputLufs(), 1) + " LUFS",
                                     juce::dontSendNotification);
            break;
        case 2: statusLabel.setText ("READY - LEARNED! FINISHED", juce::dontSendNotification); break;
        case 3: statusLabel.setText ("NO SIGNAL - PLAY THE TRACK",
                                     juce::dontSendNotification); break;
        default: statusLabel.setText ("PRESS LEARN - PLAY THE TRACK", juce::dontSendNotification); break;
    }
    inLabel.setText ("IN " + juce::String (proc.getInputLufs(), 1) + " LUFS", juce::dontSendNotification);
    outLabel.setText ("OUT " + juce::String (proc.getOutputLufs(), 1) + " LUFS", juce::dontSendNotification);
    grNumLabel.setText (juce::String (-proc.getGrDb(), 1) + " dB", juce::dontSendNotification);

    const bool active = proc.getTrainActive();
    const int verdict = proc.getTrainVerdict();
    if (active)
        questionLabel.setText ("ROUND " + juce::String (proc.getTrainRound())
                               + " - WHICH FREQUENCY WAS BOOSTED?", juce::dontSendNotification);
    else
        questionLabel.setText ("GUESS THE BOOSTED FREQUENCY", juce::dontSendNotification);
    if (verdict == 1)
        feedbackLabel.setText ("CORRECT! IT WAS " + juce::String (GoldenEarsProcessor::trainBandName (proc.getTrainLastAnswer()))
                               + " - +100 XP", juce::dontSendNotification);
    else if (verdict == 2)
        feedbackLabel.setText ("NOT QUITE - IT WAS " + juce::String (GoldenEarsProcessor::trainBandName (proc.getTrainLastAnswer()))
                               + " - +0 XP", juce::dontSendNotification);
    else if (active)
        feedbackLabel.setText ("A IS YOUR TRACK - B HAS THE BOOST. PICK THE FREQUENCY.",
                               juce::dontSendNotification);
    else
        feedbackLabel.setText ("PRESS THE DISPLAY TO START A ROUND.", juce::dontSendNotification);
    scoreLabel.setText (juce::String (proc.getScorePercent()) + "%", juce::dontSendNotification);
    xpLabel.setText ("XP +" + juce::String (proc.getTrainXp()), juce::dontSendNotification);
    rankLabel.setText (juce::String (GoldenEarsProcessor::rankName (proc.getRank())).toUpperCase(),
                       juce::dontSendNotification);

    listenA.setHighlighted (active && ! proc.getTrainListeningB());
    listenB.setHighlighted (active && proc.getTrainListeningB());

    crown.repaint();
    modePlate.repaint();
    grMeter.repaint();
    graph.repaint();
    abPlate.repaint();
    bypassPlate.repaint();
    answer0.repaint(); answer1.repaint(); answer2.repaint(); answer3.repaint();
}

//==============================================================================
GoldenEarsEditor::GoldenEarsEditor (GoldenEarsProcessor& p)
    : AudioProcessorEditor (p), content (p)
{
    // Fix round D: the family resize recipe (Twin Clip / FIT).
    // The old code set a custom constrainer and then called
    // setResizeLimits - which JUCE silently ignores when a
    // custom constrainer is attached (its own comment: "these
    // settings won't have any effect"), so the limits never
    // existed, and setResizable was never called, so the
    // editor carried no corner grip - the in-host resize path.
    // In LUNA the window simply had no way to size.
    setLookAndFeel (&editorLaf);
    constrainer.setFixedAspectRatio ((double) GoldenEarsContent::designW / (double) GoldenEarsContent::designH);
    constrainer.setSizeLimits (600, 400, 1140, 760); // max fits his 1280x800 screen with margin
    setConstrainer (&constrainer);
    setResizable (true, true);
    addAndMakeVisible (content);
    setSize (GoldenEarsContent::designW, GoldenEarsContent::designH);
}

GoldenEarsEditor::~GoldenEarsEditor()
{
    setLookAndFeel (nullptr);
}

void GoldenEarsEditor::resized()
{
    content.setBounds (getLocalBounds());
}

juce::AudioProcessorEditor* GoldenEarsProcessor::createEditor()
{
    return new GoldenEarsEditor (*this);
}

// This plugin also builds as a standalone app for bench testing.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GoldenEarsProcessor();
}
