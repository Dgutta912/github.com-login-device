#include "PluginEditor.h"
#include "FaceData.h"

#include <cmath>

//==============================================================================
// Meter band paths, measured from the approved artwork (segment-band
// centroids extracted from the design picture, design coordinates,
// top to bottom). The live segments follow these paths exactly, so
// the moving meter sits on the printed meter band.
static const juce::Point<float> grArcAnchors[] = {
    { 197.0f, 159.0f }, { 181.0f, 184.0f }, { 170.0f, 215.0f }, { 163.0f, 245.0f },
    { 158.0f, 275.0f }, { 149.0f, 305.0f }, { 141.0f, 335.0f }, { 133.0f, 365.0f },
    { 132.0f, 395.0f }, { 134.0f, 425.0f }, { 139.0f, 455.0f }, { 146.0f, 485.0f },
    { 156.0f, 512.0f }, { 168.0f, 540.0f }, { 184.0f, 562.0f }
};
static const juce::Point<float> outArcAnchors[] = {
    { 1006.0f, 178.0f }, { 1025.0f, 200.0f }, { 1043.0f, 229.0f }, { 1056.0f, 258.0f },
    { 1062.0f, 290.0f }, { 1063.0f, 325.0f }, { 1062.0f, 360.0f }, { 1066.0f, 392.0f },
    { 1065.0f, 425.0f }, { 1063.0f, 458.0f }, { 1058.0f, 490.0f }, { 1043.0f, 518.0f },
    { 1030.0f, 548.0f }, { 1022.0f, 578.0f }, { 1020.0f, 596.0f }
};
static constexpr int numMeterSegments = 30;

// The ELEMENT knob's gold ring radius in the artwork (design px);
// its centre is (597, 358), which the knob slider's bounds encode.
static constexpr float knobRingRadius = 119.0f;

//==============================================================================
ElementLookAndFeel::ElementLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, ElementColours::gold);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, ElementColours::textMain);
    setColour (juce::ComboBox::textColourId, ElementColours::gold);
    setColour (juce::ComboBox::backgroundColourId, ElementColours::panel);
    setColour (juce::ComboBox::outlineColourId, ElementColours::goldDeep);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff14121f));
    setColour (juce::PopupMenu::textColourId, ElementColours::textMain);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3a2c10));
    setColour (juce::PopupMenu::highlightedTextColourId, ElementColours::gold);
    setColour (juce::ToggleButton::textColourId, ElementColours::textMain);
    setColour (juce::ToggleButton::tickColourId, ElementColours::gold);
    setColour (juce::ToggleButton::tickDisabledColourId, ElementColours::textDim);
}

void ElementLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPosProportional, float rotaryStartAngle,
                                           float rotaryEndAngle, juce::Slider& slider)
{
    // Only the ELEMENT knob is rotary, and its molten core is the
    // artwork itself. Draw the live parts only: the value arc over
    // the printed tick ring, the pointer on the gold ring, and the
    // value pill under the ring (numbers ALWAYS visible - blueprint).
    if (slider.getComponentID() != "elementKnob")
        return;

    const float scale = (float) width / 250.0f;
    const auto centre = juce::Point<float> ((float) x + (float) width * 0.5f,
                                            (float) y + 130.0f * scale);
    const float angle = rotaryStartAngle
                        + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    // Value arc over the tick ring.
    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, 134.0f * scale, 134.0f * scale, 0.0f,
                       rotaryStartAngle, angle, true);
    g.setColour (ElementColours::gold.withAlpha (0.9f));
    g.strokePath (arc, juce::PathStrokeType (3.0f * scale, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    // Pointer: a dark jewel wedge on the gold ring + a gold dot.
    juce::Path pointer;
    pointer.addRoundedRectangle (-4.5f * scale, -knobRingRadius * scale,
                                 9.0f * scale, 34.0f * scale, 4.0f * scale);
    g.setColour (juce::Colour (0xff1c1002));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    g.setColour (ElementColours::gold);
    g.strokePath (pointer, juce::PathStrokeType (1.2f * scale),
                  juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));

    // Value pill at the bottom of the slider bounds (just under the
    // ring, above the printed "ELEMENT" caption).
    auto pill = juce::Rectangle<float> (centre.x - 24.0f * scale,
                                        (float) (y + height) - 25.0f * scale,
                                        48.0f * scale, 19.0f * scale);
    g.setColour (juce::Colour (0xff07060e).withAlpha (0.88f));
    g.fillRoundedRectangle (pill, 5.0f * scale);
    g.setColour (ElementColours::goldDeep);
    g.drawRoundedRectangle (pill, 5.0f * scale, 1.0f);
    g.setColour (ElementColours::gold);
    g.setFont (juce::Font (juce::FontOptions (13.0f * scale, juce::Font::bold)));
    g.drawText (juce::String ((int) std::round (slider.getValue())), pill,
                juce::Justification::centred, false);
}

void ElementLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int, int width, int,
                                           float sliderPos, float, float,
                                           juce::Slider::SliderStyle, juce::Slider& slider)
{
    // LOW / MID / HIGH faders: the track, scale and labels are the
    // artwork. Draw only the moving thumb - a gold jewel bar - with
    // the value on it (numbers always visible - blueprint).
    const float cx = (float) x + (float) width * 0.5f;
    auto thumb = juce::Rectangle<float> (cx - 20.0f, sliderPos - 9.0f, 40.0f, 18.0f);

    g.setColour (juce::Colour (0xff000000).withAlpha (0.45f));
    g.fillRoundedRectangle (thumb.translated (0.0f, 2.0f), 4.0f);
    juce::ColourGradient goldGrad (juce::Colour (0xffffe9a8), thumb.getX(), thumb.getY(),
                                   ElementColours::goldDeep, thumb.getX(), thumb.getBottom(), false);
    g.setGradientFill (goldGrad);
    g.fillRoundedRectangle (thumb, 4.0f);
    g.setColour (juce::Colour (0xff6a4a00));
    g.drawRoundedRectangle (thumb.reduced (0.5f), 4.0f, 1.0f);

    g.setColour (juce::Colour (0xff201203));
    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    g.drawText (juce::String ((int) std::round (slider.getValue())), thumb,
                juce::Justification::centred, false);
}

void ElementLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                           bool shouldDrawButtonAsHighlighted, bool)
{
    // The LEARN saucer button is fully transparent: the saucer itself
    // is the artwork (its colour is the learn state).
    if (button.getComponentID() == "saucerLearn")
    {
        if (shouldDrawButtonAsHighlighted)
        {
            g.setColour (ElementColours::gold.withAlpha (0.15f));
            g.fillEllipse (button.getLocalBounds().toFloat().reduced (6.0f));
        }
        return;
    }

    // COMPARE A / B plates: the letters are the artwork. The active
    // side gets a gold highlight; the idle side a dark veil.
    if (button.getComponentID() == "abA" || button.getComponentID() == "abB")
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
        if (button.getToggleState())
        {
            g.setColour (ElementColours::gold.withAlpha (0.30f));
            g.fillRoundedRectangle (bounds, 6.0f);
            g.setColour (ElementColours::gold);
            g.drawRoundedRectangle (bounds, 6.0f, 2.0f);
        }
        else
        {
            g.setColour (juce::Colour (0xff000000).withAlpha (0.42f));
            g.fillRoundedRectangle (bounds, 6.0f);
            g.setColour (juce::Colour (0xff664422).withAlpha (0.8f));
            g.drawRoundedRectangle (bounds, 6.0f, 1.0f);
        }
        return;
    }

    // Standard pill toggle (BYPASS).
    auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = button.getToggleState();
    g.setColour (on ? juce::Colour (0xff5a1014) : ElementColours::panel);
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (on ? ElementColours::red : ElementColours::goldDeep);
    g.drawRoundedRectangle (bounds, 6.0f, 1.5f);
    g.setColour (on ? ElementColours::textMain : ElementColours::textDim);
    g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    g.drawText (button.getButtonText(), bounds, juce::Justification::centred, false);
}

juce::Font ElementLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return juce::Font (juce::FontOptions (17.0f, juce::Font::bold));
}

void ElementLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                       int buttonX, int buttonY, int buttonW, int buttonH,
                                       juce::ComboBox& box)
{
    auto bounds = juce::Rectangle<int> (0, 0, width, height).toFloat();

    if (box.getComponentID() == "presetBox")
    {
        // The GOLDEN ELEMENT box: raised, 3D, ornate glowing gold
        // border, exactly one designed piece (house preset-box rule),
        // sitting over the box printed in the artwork.
        g.setColour (juce::Colour (0xff000000).withAlpha (0.55f));
        g.fillRoundedRectangle (bounds.translated (0.0f, 3.0f), 10.0f);
        juce::ColourGradient face (juce::Colour (0xff241a08), 0.0f, 0.0f,
                                   juce::Colour (0xff120d04), 0.0f, (float) height, false);
        g.setGradientFill (face);
        g.fillRoundedRectangle (bounds, 10.0f);
        g.setColour (ElementColours::gold);
        g.drawRoundedRectangle (bounds.reduced (1.5f), 9.0f, 3.0f);
        g.setColour (ElementColours::goldDeep);
        g.drawRoundedRectangle (bounds.reduced (5.0f), 7.0f, 1.2f);
    }
    else
    {
        g.setColour (ElementColours::panel);
        g.fillRoundedRectangle (bounds, 8.0f);
        g.setColour (ElementColours::goldDeep);
        g.drawRoundedRectangle (bounds.reduced (1.0f), 8.0f, 1.5f);
    }

    // Dropdown arrow.
    auto arrowBounds = juce::Rectangle<int> (buttonX, buttonY, buttonW, buttonH).toFloat();
    juce::Path arrow;
    const float cx = arrowBounds.getCentreX(), cy = arrowBounds.getCentreY();
    arrow.addTriangle (cx - 6.0f, cy - 3.0f, cx + 6.0f, cy - 3.0f, cx, cy + 5.0f);
    g.setColour (ElementColours::gold);
    g.fillPath (arrow);
}

//==============================================================================
void ElementSpectrumPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff0a0916));
    g.fillRoundedRectangle (bounds, 8.0f);
    g.setColour (ElementColours::panelEdge);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 8.0f, 1.0f);

    const int numBands = 8;
    const float w = bounds.getWidth();
    const float h = bounds.getHeight();
    const float barW = w / (float) (numBands * 2 - 1);

    juce::Path curve;
    bool curveStarted = false;

    for (int b = 0; b < numBands; ++b)
    {
        const float db = processor.getSpectrumBandDb (b);
        const float prev = spectrumDisplay[b];
        const float coeff = db > prev ? 0.7f : 0.12f;
        spectrumDisplay[b] = prev + coeff * (db - prev);
        spectrumPeak[b] = juce::jmax (spectrumDisplay[b], spectrumPeak[b] - 0.35f);

        const float norm = juce::jlimit (0.0f, 1.0f, (spectrumDisplay[b] + 70.0f) / 70.0f);
        const float barX = bounds.getX() + (float) b * barW * 2.0f;
        const float barH = norm * (h - 14.0f);
        const float barY = bounds.getBottom() - 7.0f - barH;

        juce::ColourGradient grad (ElementColours::red, barX, bounds.getY() + 4.0f,
                                   ElementColours::gold, barX, bounds.getBottom() - 7.0f, false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (barX, barY, barW, barH, 2.0f);

        const float peakNorm = juce::jlimit (0.0f, 1.0f, (spectrumPeak[b] + 70.0f) / 70.0f);
        const float peakY = bounds.getBottom() - 7.0f - peakNorm * (h - 14.0f);
        g.setColour (ElementColours::textMain);
        g.fillRect (barX, peakY - 1.0f, barW, 2.0f);

        const float topX = barX + barW * 0.5f;
        if (! curveStarted) { curve.startNewSubPath (topX, barY); curveStarted = true; }
        else curve.lineTo (topX, barY);
    }

    g.setColour (ElementColours::gold.withAlpha (0.9f));
    g.strokePath (curve, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
}

//==============================================================================
ElementContent::ElementContent (ElementProcessor& p)
    : processor (p), spectrumPanel (p)
{
    setLookAndFeel (&lookAndFeel);

    faceRest    = juce::ImageFileFormat::loadFrom (ElementFaceData::elementFaceRest,
                                                   ElementFaceData::elementFaceRestSize);
    faceWarp    = juce::ImageFileFormat::loadFrom (ElementFaceData::elementFaceWarp,
                                                   ElementFaceData::elementFaceWarpSize);
    faceLearned = juce::ImageFileFormat::loadFrom (ElementFaceData::elementFaceLearned,
                                                   ElementFaceData::elementFaceLearnedSize);

    // Big ELEMENT knob (rotary): the molten core is the artwork; the
    // L&F draws pointer, value arc and value pill over it.
    elementSlider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    elementSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    elementSlider.setComponentID ("elementKnob");
    addAndMakeVisible (elementSlider);

    // LOW / MID / HIGH: vertical faders over the printed tracks.
    for (auto* s : { &lowSlider, &midSlider, &highSlider })
    {
        s->setSliderStyle (juce::Slider::LinearVertical);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible (*s);
    }

    // Preset picker in the GOLDEN ELEMENT box (bottom centre).
    presetBox.setComponentID ("presetBox");
    presetBox.addItemList ({ "GUTTA Sweet Spot", "GUTTA Trap King", "GUTTA Pimp Talk",
                             "The King Is Back", "GUTTA I'm Still Here" }, 1);
    addAndMakeVisible (presetBox);

    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedItemIndex();
        if (idx >= 0 && idx != lastAppliedPreset)
        {
            lastAppliedPreset = idx;
            processor.applyPreset (idx);
        }
    };

    // COMPARE A-B (bottom right of the preset box): two plates over
    // the printed A / B buttons.
    abButtonA.setComponentID ("abA");
    abButtonB.setComponentID ("abB");
    addAndMakeVisible (abButtonA);
    addAndMakeVisible (abButtonB);
    abButtonA.onClick = [this] { selectAB (0); };
    abButtonB.onClick = [this] { selectAB (1); };

    addAndMakeVisible (bypassButton);

    // Saucer LEARN (bottom RIGHT): transparent toggle over the
    // artwork's saucer; the status plate is painted under it.
    learnButton.setComponentID ("saucerLearn");
    addAndMakeVisible (learnButton);

    spectrumPanel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (spectrumPanel);

    auto& vts = processor.getValueTreeState();
    elementAttachment = std::make_unique<SliderAttachment> (vts, "element", elementSlider);
    lowAttachment = std::make_unique<SliderAttachment> (vts, "low", lowSlider);
    midAttachment = std::make_unique<SliderAttachment> (vts, "mid", midSlider);
    highAttachment = std::make_unique<SliderAttachment> (vts, "high", highSlider);
    presetAttachment = std::make_unique<ComboBoxAttachment> (vts, "preset", presetBox);
    bypassAttachment = std::make_unique<ButtonAttachment> (vts, "bypass", bypassButton);
    learnAttachment = std::make_unique<ButtonAttachment> (vts, "learn", learnButton);

    // The attachments restoring saved choices on window reopen must
    // not re-apply them over settings the user has since changed.
    lastAppliedPreset = presetBox.getSelectedItemIndex();
    lastAppliedAB = (int) std::round (vts.getRawParameterValue ("ab")->load());
    abButtonA.setToggleState (lastAppliedAB == 0, juce::dontSendNotification);
    abButtonB.setToggleState (lastAppliedAB == 1, juce::dontSendNotification);
    lastLearnStatus = processor.getLearnStatus();

    setSize (designWidth, designHeight);
    startTimerHz (30);
}

ElementContent::~ElementContent()
{
    setLookAndFeel (nullptr);
}

void ElementContent::selectAB (int index)
{
    if (index != lastAppliedAB)
    {
        lastAppliedAB = index;
        if (auto* param = processor.getValueTreeState().getParameter ("ab"))
            param->setValueNotifyingHost (param->convertTo0to1 ((float) index));
        processor.applyAB (index);
    }
    abButtonA.setToggleState (index == 0, juce::dontSendNotification);
    abButtonB.setToggleState (index == 1, juce::dontSendNotification);
}

void ElementContent::timerCallback()
{
    // Keep the combo guard in step with the parameter (a host-side
    // preset change must not be re-applied by our own onChange).
    const int presetIdx = (int) std::round (
        processor.getValueTreeState().getRawParameterValue ("preset")->load());
    if (presetIdx != lastAppliedPreset && presetBox.getSelectedItemIndex() == presetIdx)
        lastAppliedPreset = presetIdx;

    // Same discipline for A-B: an external change of the "ab"
    // parameter (host automation / state restore) applies once here,
    // never twice.
    const int abIdx = (int) std::round (
        processor.getValueTreeState().getRawParameterValue ("ab")->load());
    if (abIdx != lastAppliedAB)
    {
        lastAppliedAB = abIdx;
        abButtonA.setToggleState (abIdx == 0, juce::dontSendNotification);
        abButtonB.setToggleState (abIdx == 1, juce::dontSendNotification);
        processor.applyAB (abIdx);
    }

    // LEARN finishing on its own (auto-finish / transport stop) flips
    // the toggle off in the processor; mirror it here.
    if (processor.consumeLearnAutoFinalized())
        learnButton.setToggleState (false, juce::dontSendNotification);

    const int status = processor.getLearnStatus();
    if (status == 1)
    {
        const int secs = (int) processor.getLearnElapsedSeconds();
        learnStatusText = "LEARNING... " + juce::String (secs) + "s";
        warpPhase += 0.35f;
    }
    else if (status == 2)
    {
        learnStatusText = "READY - LEARNED! FINISHED";
    }
    else if (status == 3)
    {
        learnStatusText = "TOO SHORT - PLAY + PRESS AGAIN";
    }
    else
    {
        learnStatusText = "PRESS THE SAUCER + PLAY";
    }
    lastLearnStatus = status;

    // Meter smoothing.
    const float gr = processor.getGainReductionDb();
    grDisplayDb += (gr - grDisplayDb) * 0.4f;
    const float outPeak = juce::jmax (processor.getOutputLevel (0), processor.getOutputLevel (1));
    const float outDb = juce::Decibels::gainToDecibels (outPeak, -70.0f);
    outDisplayDb = juce::jmax (outDb, outDisplayDb - 1.2f);

    repaint();
}

//==============================================================================
juce::Point<float> ElementContent::arcPoint (const juce::Point<float>* anchors, int numAnchors,
                                             float t, juce::Point<float>& tangentOut)
{
    // Catmull-Rom through the anchors (ends duplicated).
    const float scaled = juce::jlimit (0.0f, 0.99999f, t) * (float) (numAnchors - 1);
    const int i = (int) scaled;
    const float f = scaled - (float) i;
    auto P = [anchors, numAnchors] (int idx)
    {
        return anchors[juce::jlimit (0, numAnchors - 1, idx)];
    };
    const auto p0 = P (i - 1), p1 = P (i), p2 = P (i + 1), p3 = P (i + 2);
    auto cr = [f] (float a, float b, float c, float d)
    {
        return 0.5f * ((2.0f * b) + (-a + c) * f + (2.0f * a - 5.0f * b + 4.0f * c - d) * f * f
                       + (-a + 3.0f * b - 3.0f * c + d) * f * f * f);
    };
    auto crd = [f] (float a, float b, float c, float d)
    {
        return 0.5f * ((-a + c) + 2.0f * (2.0f * a - 5.0f * b + 4.0f * c - d) * f
                       + 3.0f * (-a + 3.0f * b - 3.0f * c + d) * f * f);
    };
    tangentOut = { crd (p0.x, p1.x, p2.x, p3.x), crd (p0.y, p1.y, p2.y, p3.y) };
    return { cr (p0.x, p1.x, p2.x, p3.x), cr (p0.y, p1.y, p2.y, p3.y) };
}

void ElementContent::drawArcMeter (juce::Graphics& g, const juce::Point<float>* anchors,
                                   int numAnchors, float norm, bool isGr)
{
    norm = juce::jlimit (0.0f, 1.0f, norm);
    for (int i = 0; i < numMeterSegments; ++i)
    {
        const float t = ((float) i + 0.5f) / (float) numMeterSegments;   // 0 top .. 1 bottom
        const float fromBottom = 1.0f - t;
        juce::Point<float> tangent;
        const auto pos = arcPoint (anchors, numAnchors, t, tangent);
        const float ang = std::atan2 (tangent.y, tangent.x);

        const bool lit = fromBottom <= norm;
        juce::Colour col;
        if (lit)
        {
            if (isGr)
            {
                col = ElementColours::gold.interpolatedWith (ElementColours::molten,
                                                             fromBottom * 0.85f);
            }
            else if (fromBottom < 0.62f) col = juce::Colour (0xff35d461);
            else if (fromBottom < 0.87f) col = ElementColours::gold;
            else                        col = ElementColours::red;
        }
        else
        {
            col = juce::Colour (0xff0a0a10).withAlpha (0.85f);
        }

        g.saveState();
        g.addTransform (juce::AffineTransform::rotation (ang).translated (pos.x, pos.y));
        if (lit)
        {
            g.setColour (col.withAlpha (0.22f));
            g.fillRoundedRectangle (-9.0f, -8.5f, 18.0f, 17.0f, 4.0f);
        }
        g.setColour (col);
        g.fillRoundedRectangle (-7.0f, -5.5f, 14.0f, 11.0f, 3.0f);
        g.restoreState();
    }

    if (! isGr)
    {
        // The -1 CEILING tick at its TRUE position on the -60..0
        // display scale (the ceiling law is absolute - blueprint).
        const float ceilFromBottom = 59.0f / 60.0f;
        juce::Point<float> tangent;
        const auto pos = arcPoint (anchors, numAnchors, 1.0f - ceilFromBottom, tangent);
        const float ang = std::atan2 (tangent.y, tangent.x);
        g.saveState();
        g.addTransform (juce::AffineTransform::rotation (ang).translated (pos.x, pos.y));
        g.setColour (ElementColours::red);
        g.fillRect (-13.0f, -1.5f, 26.0f, 3.0f);
        g.restoreState();
    }
}

//==============================================================================
void ElementContent::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const int status = processor.getLearnStatus();
    const bool learning = status == 1;
    const bool learned = status == 2;

    // --- The approved face ------------------------------------------------
    if (learning && faceWarp.isValid())
    {
        // Time-travel warp: the zoom-blurred face, breathing scale.
        const float pulse = 1.0f + 0.03f * (0.5f + 0.5f * std::sin (warpPhase * 0.9f));
        const float s = (1200.0f / 1920.0f) * pulse;
        auto t = juce::AffineTransform::scale (s, s)
                     .translated (600.0f - 600.0f * pulse, 400.0f - 400.0f * pulse);
        g.drawImageTransformed (faceWarp, t, false);
    }
    else
    {
        const auto& face = learned && faceLearned.isValid() ? faceLearned : faceRest;
        if (face.isValid())
            g.drawImage (face, bounds, juce::RectanglePlacement::stretchToFit, false);
        else
            g.fillAll (ElementColours::background);
    }

    // Gold aura around the saucer while LEARNing (the saucer itself
    // stays GOLD - it is the rest/warp artwork in this state).
    if (learning)
    {
        const float pulse = 0.5f + 0.5f * std::sin (warpPhase * 2.0f);
        g.setColour (ElementColours::gold.withAlpha (0.10f + 0.10f * pulse));
        g.fillEllipse (932.0f - 105.0f, 622.0f - 62.0f, 210.0f, 124.0f);
    }

    // --- Curved meters over the printed bands -----------------------------
    drawArcMeter (g, grArcAnchors, (int) (sizeof (grArcAnchors) / sizeof (grArcAnchors[0])),
                  grDisplayDb / 12.0f, true);
    drawArcMeter (g, outArcAnchors, (int) (sizeof (outArcAnchors) / sizeof (outArcAnchors[0])),
                  (outDisplayDb + 60.0f) / 60.0f, false);

    // --- LEARN status plate under the saucer -------------------------------
    {
        juce::Font font (juce::FontOptions (13.0f, juce::Font::bold));
        const float textW = juce::GlyphArrangement::getStringWidth (font, learnStatusText);
        auto plate = juce::Rectangle<float> (937.0f - (textW + 30.0f) * 0.5f, 664.0f,
                                             textW + 30.0f, 24.0f);
        g.setColour (juce::Colour (0xff07060e).withAlpha (0.88f));
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour (learned ? ElementColours::red : ElementColours::goldDeep);
        g.drawRoundedRectangle (plate, 6.0f, 1.2f);
        g.setColour (ElementColours::gold);
        g.setFont (font);
        g.drawText (learnStatusText, plate, juce::Justification::centred, false);
    }
}

void ElementContent::resized()
{
    // Big ELEMENT knob, dead centre of the artwork's molten knob.
    elementSlider.setBounds (472, 228, 250, 280);

    // LOW / MID / HIGH faders over the printed tracks.
    lowSlider.setBounds (435, 528, 60, 84);
    midSlider.setBounds (567, 528, 60, 84);
    highSlider.setBounds (688, 528, 60, 84);

    // Bottom row: spectrum left (rotated to the artwork panel's
    // tilt), preset centre, A-B centre-right, saucer right.
    // The printed spectrum window measures ~257 x 168 design px
    // centred ~(347, 662); the panel covers it. JUCE applies a
    // component transform in PARENT space, so the rotation pivot
    // must be the panel's centre in parent coordinates (212+126,
    // 582+79) - with the local centre here the panel was swung
    // ~106 px left, off the window and off the face.
    spectrumPanel.setBounds (212, 582, 252, 158);
    spectrumPanel.setTransform (juce::AffineTransform::rotation (
        juce::degreesToRadians (9.9f), 338.0f, 661.0f));
    presetBox.setBounds (468, 676, 258, 56);
    abButtonA.setBounds (756, 650, 46, 42);
    abButtonB.setBounds (802, 643, 46, 42);
    learnButton.setBounds (868, 585, 130, 80);

    // BYPASS: a functional extra the approved artwork does not print;
    // a small pill in the free nebula left of the LOW fader.
    bypassButton.setBounds (252, 498, 90, 30);
}

//==============================================================================
ElementEditor::ElementEditor (ElementProcessor& p)
    : AudioProcessorEditor (&p), content (p)
{
    addAndMakeVisible (content);
    content.setSize (ElementContent::designWidth, ElementContent::designHeight);

    setResizable (true, true);
    if (auto* constrainer = getConstrainer())
    {
        constrainer->setFixedAspectRatio ((double) ElementContent::designWidth
                                          / (double) ElementContent::designHeight);
        setResizeLimits (ElementContent::designWidth / 2, ElementContent::designHeight / 2,
                         (int) (ElementContent::designWidth * 1.5),
                         (int) (ElementContent::designHeight * 1.5));
    }
    setSize (1080, 720);
}

void ElementEditor::resized()
{
    const float scale = juce::jmin ((float) getWidth() / (float) ElementContent::designWidth,
                                    (float) getHeight() / (float) ElementContent::designHeight);
    content.setTransform (juce::AffineTransform::scale (scale));
}
