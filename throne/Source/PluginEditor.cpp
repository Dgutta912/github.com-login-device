#include "PluginEditor.h"
#include "FaceData.h"
#include "PresetTextData.h"

#include <cmath>

//==============================================================================
// All positions below are DESIGN coordinates (1200 x 600),
// re-measured off the approved artwork (2240 x 1120) with grid
// overlays + gold-cluster analysis (the first measurement pass was
// taken at a wrong x scale and put every overlay right of its
// printed feature - the offsets grew across the row, the tell-tale
// of a scale error; these are the corrected values):
//   LEARN crown:      centre (600, 52), the crown spans x 477..728
//   POCKET knob:      centre (600, 252) in the throne back (gold
//                     face ~76 across, jeweled ring ~105); the
//                     printed readout display frame spans
//                     (672, 218)..(838, 305), its dark interior
//                     (685, 231)..(826, 293)
//   bottom knobs:     centres y 430; KNOCK x 310, GLUE x 456,
//                     SPACE x 602, AIR x 747, RIDE x 893; printed
//                     knob diameter ~54; printed number boxes
//                     ~50 x 30 centred on the knob x at y 382..412
//   EQ analyzer:      outer window (95, 491)..(423, 588); the grid
//                     glass inside it is (100, 503)..(405, 568)
//                     [fix round 1 re-measure - the build-time
//                     (110, 509)..(413, 569) overshot the printed
//                     right border by 8 px]
//   preset box:       (408, 478)..(800, 578)
//   COMPARE plates:   A (854, 504)..(963, 538), B (977, 504)..
//                     (1093, 538) [fix round 1 re-measure - the
//                     build-time (872, 497)..(1005, 548) / (1022,
//                     497)..(1155, 548) straddled both plates]
//   throne seat:      the red cushion spans roughly (504, 337)..
//                     (782, 385) - the LEARN status plate sits on it

//==============================================================================
ThroneLookAndFeel::ThroneLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, ThroneColours::gold);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, ThroneColours::textMain);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff14100a));
    setColour (juce::PopupMenu::textColourId, ThroneColours::textMain);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3a2c10));
    setColour (juce::PopupMenu::highlightedTextColourId, ThroneColours::gold);
    setColour (juce::ToggleButton::textColourId, ThroneColours::textMain);
    setColour (juce::ToggleButton::tickColourId, ThroneColours::gold);
    setColour (juce::ToggleButton::tickDisabledColourId, ThroneColours::textDim);
}

void ThroneLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPosProportional, float rotaryStartAngle,
                                          float rotaryEndAngle, juce::Slider& slider)
{
    // Live jeweled knob over the printed one: a gold disc with a
    // rotating pointer and value arc. The POCKET knob (the hero,
    // centre (600, 252) in the throne back) is bigger and shows no
    // pill - its value lives in the digital readout the content
    // paints over the printed display. The five bottom knobs carry
    // their value in a dark pill at the top of their bounds,
    // covering the printed number box (numbers ALWAYS visible -
    // blueprint).
    const bool isPocket = slider.getComponentID() == "pocketKnob";
    const auto centre = juce::Point<float> ((float) x + (float) width * 0.5f,
                                            (float) y + (float) height * 0.5f);
    const float radius = (isPocket ? 46.0f : 27.0f) * ((float) width / (isPocket ? 130.0f : 76.0f));
    const float angle = rotaryStartAngle
                        + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    // Value arc over the disc's rim.
    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius + 5.0f, radius + 5.0f, 0.0f,
                       rotaryStartAngle, angle, true);
    g.setColour (ThroneColours::gold.withAlpha (0.9f));
    g.strokePath (arc, juce::PathStrokeType (isPocket ? 3.0f : 2.2f,
                                             juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    // The gold disc.
    {
        juce::ColourGradient grad (juce::Colour (0xffffe9a8), centre.x, centre.y - radius,
                                   ThroneColours::goldDeep, centre.x, centre.y + radius, false);
        g.setGradientFill (grad);
        g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (juce::Colour (0xff6a4a00));
        g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.2f);
        g.setColour (ThroneColours::gold.withAlpha (0.55f));
        g.drawEllipse (centre.x - radius * 0.72f, centre.y - radius * 0.72f,
                       radius * 1.44f, radius * 1.44f, 1.0f);
    }

    // Pointer: a dark jewel wedge from centre to rim + a gold dot.
    juce::Path pointer;
    const float pw = isPocket ? 6.0f : 4.0f;
    pointer.addRoundedRectangle (-pw * 0.5f, -radius * 0.92f, pw, radius * 0.62f, pw * 0.4f);
    g.setColour (juce::Colour (0xff2a1602));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    g.setColour (ThroneColours::goldBright);
    g.fillEllipse (centre.x - 2.5f, centre.y - 2.5f, 5.0f, 5.0f);

    // Value pill for the bottom knobs, over the printed number box.
    if (! isPocket)
    {
        auto pill = juce::Rectangle<float> (centre.x - 26.0f, (float) y + 2.0f, 52.0f, 24.0f);
        g.setColour (juce::Colour (0xff0a0806).withAlpha (0.92f));
        g.fillRoundedRectangle (pill, 5.0f);
        g.setColour (ThroneColours::goldDeep);
        g.drawRoundedRectangle (pill, 5.0f, 1.0f);
        g.setColour (ThroneColours::gold);
        g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        g.drawText (juce::String ((int) std::round (slider.getValue())), pill,
                    juce::Justification::centred, false);
    }
}

void ThroneLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                          bool shouldDrawButtonAsHighlighted, bool)
{
    // The crown LEARN button is transparent: the crown itself is
    // the artwork. A soft gold aura shows while LEARNing (the
    // content also pulses it via the status plate).
    if (button.getComponentID() == "crownLearn")
    {
        if (button.getToggleState())
        {
            g.setColour (ThroneColours::gold.withAlpha (0.16f));
            g.fillEllipse (button.getLocalBounds().toFloat().reduced (10.0f, 4.0f));
        }
        else if (shouldDrawButtonAsHighlighted)
        {
            g.setColour (ThroneColours::gold.withAlpha (0.10f));
            g.fillEllipse (button.getLocalBounds().toFloat().reduced (10.0f, 4.0f));
        }
        return;
    }

    // COMPARE A / B plates: the letters are the artwork. The active
    // side is unmissable (Element round-2 lesson): a near-half gold
    // fill, a 3 px bright-gold border, and a solid gold bar along
    // the plate's bottom edge - plus the status line under the
    // plates names the side in words (see ThroneContent::paint).
    if (button.getComponentID() == "abA" || button.getComponentID() == "abB")
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
        if (button.getToggleState())
        {
            g.setColour (ThroneColours::gold.withAlpha (0.48f));
            g.fillRoundedRectangle (bounds, 6.0f);
            g.setColour (ThroneColours::goldBright);
            g.drawRoundedRectangle (bounds, 6.0f, 3.0f);
            auto bar = bounds.withTop (bounds.getBottom() - 6.0f).reduced (7.0f, 0.0f);
            g.setColour (ThroneColours::goldBright);
            g.fillRoundedRectangle (bar, 2.5f);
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

    // BYPASS: a functional extra the artwork does not print. Kept
    // deliberately quiet - a translucent dark plate with a thin gold
    // outline and small gold letters, engraved-plate style.
    auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = button.getToggleState();
    g.setColour (on ? juce::Colour (0xff5a1014).withAlpha (0.75f)
                    : juce::Colour (0xff0a0806).withAlpha (0.55f));
    g.fillRoundedRectangle (bounds, 5.0f);
    g.setColour (on ? ThroneColours::red : ThroneColours::goldDeep);
    g.drawRoundedRectangle (bounds, 5.0f, 1.0f);
    g.setColour (on ? ThroneColours::textMain : ThroneColours::gold);
    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText (button.getButtonText(), bounds, juce::Justification::centred, false);
}

//==============================================================================
// The five THRONE presets. One list, used by the preset box paint
// (via the baked images) and its popup menu.
static const char* const thronePresetNames[] = {
    "GUTTA Coronation", "GUTTA Heavy Crown", "GUTTA Velvet Throne",
    "GUTTA War Ready", "GUTTA Still Reignin'"
};
static constexpr int numThronePresets = 5;

void ThronePresetBox::paint (juce::Graphics& g)
{
    // The box, drawn as the artwork prints it: a raised black box
    // with an ornate gold border and the name in gold letters,
    // centred. No dropdown arrow, no stock combo look.
    auto bounds = getLocalBounds().toFloat();

    g.setColour (juce::Colour (0xff000000).withAlpha (0.55f));
    g.fillRoundedRectangle (bounds.translated (0.0f, 3.0f), 10.0f);

    juce::ColourGradient face (juce::Colour (0xff1c150a), 0.0f, 0.0f,
                               juce::Colour (0xff0a0803), 0.0f, bounds.getHeight(), false);
    g.setGradientFill (face);
    g.fillRoundedRectangle (bounds, 10.0f);

    // The gold border strokes are ISOLATED in a save/restore state,
    // and the preset words are drawn from the BAKED TEXT IMAGE
    // below - never live text after a stroke (the Magic Mic v5/v6
    // blank-box lesson).
    {
        juce::Graphics::ScopedSaveState saveState (g);
        g.setColour (hovered ? ThroneColours::goldBright : ThroneColours::gold);
        g.drawRoundedRectangle (bounds.reduced (1.5f), 9.0f, 3.0f);
        g.setColour (ThroneColours::goldDeep);
        g.drawRoundedRectangle (bounds.reduced (5.5f), 7.0f, 1.2f);
    }

    // Baked words: "GUTTA" caps over the preset name in gold script.
    // The image is the full box-face text at 3x; it is drawn into
    // the box interior, inset from the borders.
    if (ownerImages != nullptr)
    {
        const auto& img = ownerImages[juce::jlimit (0, numThronePresets - 1, currentIndex)];
        if (img.isValid())
            g.drawImage (img, bounds.reduced (14.0f, 10.0f),
                         juce::RectanglePlacement::centred, false);
    }
}

void ThronePresetBox::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    for (int i = 0; i < numThronePresets; ++i)
        menu.addItem (i + 1, thronePresetNames[i], true, i == currentIndex);

    menu.showMenuAsync (juce::PopupMenu::Options {}.withTargetComponent (this)
                                                    .withMinimumWidth (getWidth()),
                        [this] (int result)
                        {
                            if (result > 0 && onSelect != nullptr)
                                onSelect (result - 1);
                        });
}

//==============================================================================
// The POCKET digital readout, painted over the display printed in
// the artwork: the panel fills the display's dark interior
// (design (685, 231)..(826, 293)) and the printed gold frame stays
// visible around it as the border. Big gold digits, the POCKET %
// caption, and the live carve depth on the caption line when the
// pocket is working.
void ThroneContent::drawPocketReadout (juce::Graphics& g)
{
    auto box = juce::Rectangle<float> (685.0f, 231.0f, 140.0f, 61.0f);

    g.setColour (juce::Colour (0xff050403).withAlpha (0.96f));
    g.fillRoundedRectangle (box, 4.0f);
    {
        juce::Graphics::ScopedSaveState saveState (g);
        g.setColour (ThroneColours::goldDeep);
        g.drawRoundedRectangle (box.reduced (1.0f), 4.0f, 1.2f);
    }

    const float pocket = processor.getValueTreeState()
                             .getRawParameterValue ("pocket")->load();
    g.setColour (ThroneColours::goldBright);
    g.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)));
    g.drawText (juce::String (pocket, 1),
                box.withHeight (36.0f).translated (0.0f, 1.0f),
                juce::Justification::centred, false);

    const float carve = processor.getCarveReductionDb();
    if (carve > 0.1f)
    {
        g.setColour (ThroneColours::red.interpolatedWith (ThroneColours::gold, 0.35f));
        g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        g.drawText ("POCKET %  -  CARVE -" + juce::String (carve, 1) + " dB",
                    box.withHeight (20.0f).translated (0.0f, 39.0f),
                    juce::Justification::centred, false);
    }
    else
    {
        g.setColour (ThroneColours::gold);
        g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        g.drawText ("POCKET %", box.withHeight (20.0f).translated (0.0f, 39.0f),
                    juce::Justification::centred, false);
    }
}

//==============================================================================
// The live EQ analyzer traces, painted by the content itself in
// PARENT (design) coordinates inside the window printed in the
// artwork (the grid glass: design (110, 509)..(413, 569)). Every
// trace point is built inset inside the glass and the glass
// outline is the clip - the second line of defence - so a stroke
// whose every point starts inside the window cannot wander across
// the face on any renderer (the family spectrum lesson).
void ThroneContent::drawSpectrum (juce::Graphics& g)
{
    juce::Graphics::ScopedSaveState saveState (g);
    const int numBands = 8;

    auto cleanDb = [] (float v)
    {
        // A non-finite band value must read as silence, never as a
        // wild trace point (see feedSpectrum's sanitising).
        return std::isfinite (v) ? juce::jlimit (-70.0f, 0.0f, v) : -70.0f;
    };

    // First paint: snap every trace to the processor's CURRENT band
    // values, so no phantom line hangs at the top of the window on
    // window open.
    if (! spectrumInit)
    {
        spectrumInit = true;
        for (int b = 0; b < numBands; ++b)
            spectrumDisplay[b] = spectrumSlow[b]
                = cleanDb (processor.getSpectrumBandDb (b));
    }

    // Tamed ballistics (fix round 1): the pre-fix fast trace
    // (attack 0.7 / release 0.12 per 30 ms repaint) plus a peak-hold
    // trace falling a fixed 0.8 dB/frame made three crossing lines
    // slamming between mid-window and the floor - his "all over the
    // place". Now ONE gold trace with musical ballistics and a
    // faint slow gold echo behind it, like the single contained
    // curve printed in the design.
    for (int b = 0; b < numBands; ++b)
    {
        const float db = cleanDb (processor.getSpectrumBandDb (b));

        float& fast = spectrumDisplay[b];
        fast += (db - fast) * (db > fast ? 0.38f : 0.055f);

        float& slow = spectrumSlow[b];
        slow += (db - slow) * (db > slow ? 0.12f : 0.02f);
    }

    // The PRINTED glass, re-measured on the baked face in fix
    // round 1 (grid overlay fix-round1/fine_eq.png): the glass
    // interior runs x 100..405, y 503..568. The pre-fix rect
    // (112,511,299x56) floated inside it and its right edge poked
    // 6 px PAST the printed right border, so the trace visibly
    // spilled over the panel frame (53 escaping px in the max-size
    // hot/silent diff). The trace now fills the printed glass,
    // inset 2 px from its measured edges on every side.
    const auto glass = juce::Rectangle<float> (102.0f, 505.0f, 301.0f, 61.0f);
    {
        juce::Path clipPath;
        clipPath.addRoundedRectangle (glass, 4.0f);
        g.reduceClipRegion (clipPath);
        g.setColour (juce::Colour (0xff04050d).withAlpha (0.22f));
        g.fillRoundedRectangle (glass, 4.0f);
    }

    // Catmull-Rom interpolation of the 8 measured bands into a fine
    // trace (64 segments), mapped onto the glass height (see the
    // soft-knee mapping below), inset from every edge - so every
    // point starts inside the glass before the clip is consulted.
    auto makeTrace = [&glass, numBands] (const float* vals)
    {
        juce::Path path;
        const int steps = 64;
        for (int i = 0; i <= steps; ++i)
        {
            const float t = (float) i / (float) steps * (float) (numBands - 1);
            const int idx = juce::jmin ((int) t, numBands - 2);
            const float f = t - (float) idx;
            auto P = [&vals, numBands] (int k)
            {
                return vals[juce::jlimit (0, numBands - 1, k)];
            };
            const float v = 0.5f * ((2.0f * P (idx))
                                    + (-P (idx - 1) + P (idx + 1)) * f
                                    + (2.0f * P (idx - 1) - 5.0f * P (idx)
                                       + 4.0f * P (idx + 1) - P (idx + 2)) * f * f
                                    + (-P (idx - 1) + 3.0f * P (idx)
                                       - 3.0f * P (idx + 1) + P (idx + 2)) * f * f * f);
            // Vertical mapping (fix round 1): -58 dB at the glass
            // floor, with a soft knee above -18 so hot bands peak
            // around 88% height - where the printed curve peaks -
            // instead of slamming the top edge, and quiet bands
            // float just above the bottom instead of gluing a line
            // along it (the pre-fix -62..-8 map pinned the trace's
            // bottom edge to the floor in every bench frame).
            float vv = v;
            if (vv > -18.0f) vv = -18.0f + (vv + 18.0f) * 0.45f;
            const float norm = juce::jlimit (0.0f, 1.0f, (vv + 58.0f) / 50.0f);
            const float px = glass.getX() + 3.0f
                             + (glass.getWidth() - 6.0f) * (float) i / (float) steps;
            const float py = glass.getY() + 3.0f
                             + (1.0f - norm) * (glass.getHeight() - 6.0f);
            if (i == 0) path.startNewSubPath (px, py);
            else        path.lineTo (px, py);
        }
        return path;
    };

    auto drawTrace = [&g] (juce::Path& path, juce::Colour col, float width)
    {
        g.setColour (col.withAlpha (0.15f));
        g.strokePath (path, juce::PathStrokeType (width * 3.2f,
                                                  juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
        g.setColour (col);
        g.strokePath (path, juce::PathStrokeType (width,
                                                  juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
    };

    // ONE gold trace family, like the design's printed curve: a
    // faint slow gold echo underneath, the live gold trace on top.
    // (Fix round 1: the blue echo + green peak-hold lines were
    // foreign to the design - in his LUNA frame they merged into a
    // blue-green line sprawled across the window.)
    auto echoPath = makeTrace (spectrumSlow);
    auto mainPath = makeTrace (spectrumDisplay);
    drawTrace (echoPath, ThroneColours::gold.withAlpha (0.30f), 1.2f);
    drawTrace (mainPath, ThroneColours::gold, 1.5f);
}

//==============================================================================
ThroneContent::ThroneContent (ThroneProcessor& p)
    : processor (p)
{
    setLookAndFeel (&lookAndFeel);

    faceRest = juce::ImageFileFormat::loadFrom (ThroneFaceData::throneFaceRest,
                                                ThroneFaceData::throneFaceRestSize);

    // Baked preset words (see PresetTextData.h).
    const unsigned char* textData[5] = { ThronePresetText::thronePresetText0,
                                         ThronePresetText::thronePresetText1,
                                         ThronePresetText::thronePresetText2,
                                         ThronePresetText::thronePresetText3,
                                         ThronePresetText::thronePresetText4 };
    const int textSizes[5] = { ThronePresetText::thronePresetText0Size,
                               ThronePresetText::thronePresetText1Size,
                               ThronePresetText::thronePresetText2Size,
                               ThronePresetText::thronePresetText3Size,
                               ThronePresetText::thronePresetText4Size };
    for (int i = 0; i < 5; ++i)
        presetTextImages[i] = juce::ImageFileFormat::loadFrom (textData[i], textSizes[i]);
    presetBox.ownerImages = presetTextImages;

    // POCKET: the hero rotary in the throne back.
    pocketSlider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    pocketSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    pocketSlider.setComponentID ("pocketKnob");
    addAndMakeVisible (pocketSlider);

    // The five bottom knobs.
    for (auto* s : { &knockSlider, &glueSlider, &spaceSlider, &airSlider, &rideSlider })
    {
        s->setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->setComponentID ("miniKnob");
        addAndMakeVisible (*s);
    }

    // Preset picker in the printed box (bottom centre).
    addAndMakeVisible (presetBox);
    presetBox.onSelect = [this] (int idx)
    {
        if (idx >= 0 && idx != lastAppliedPreset)
        {
            lastAppliedPreset = idx;
            presetBox.setCurrentIndex (idx);
            if (auto* param = processor.getValueTreeState().getParameter ("preset"))
                param->setValueNotifyingHost (param->convertTo0to1 ((float) idx));
            processor.applyPreset (idx);
        }
    };

    // COMPARE A-B (bottom right): two plates over the printed A / B
    // boxes.
    abButtonA.setComponentID ("abA");
    abButtonB.setComponentID ("abB");
    addAndMakeVisible (abButtonA);
    addAndMakeVisible (abButtonB);
    abButtonA.onClick = [this] { selectAB (0); };
    abButtonB.onClick = [this] { selectAB (1); };

    addAndMakeVisible (bypassButton);

    // Crown LEARN (top centre): transparent toggle over the
    // artwork's crown; the status plate on the seat carries the
    // state in words.
    learnButton.setComponentID ("crownLearn");
    addAndMakeVisible (learnButton);

    auto& vts = processor.getValueTreeState();
    pocketAttachment = std::make_unique<SliderAttachment> (vts, "pocket", pocketSlider);
    knockAttachment = std::make_unique<SliderAttachment> (vts, "knock", knockSlider);
    glueAttachment = std::make_unique<SliderAttachment> (vts, "glue", glueSlider);
    spaceAttachment = std::make_unique<SliderAttachment> (vts, "space", spaceSlider);
    airAttachment = std::make_unique<SliderAttachment> (vts, "air", airSlider);
    rideAttachment = std::make_unique<SliderAttachment> (vts, "ride", rideSlider);
    bypassAttachment = std::make_unique<ButtonAttachment> (vts, "bypass", bypassButton);
    learnAttachment = std::make_unique<ButtonAttachment> (vts, "learn", learnButton);

    // The preset box is driven manually (like A-B below): it shows
    // the stored choice on window reopen without re-applying it over
    // settings the user has since changed; the timer applies an
    // external change of the parameter exactly once.
    lastAppliedPreset = (int) std::round (vts.getRawParameterValue ("preset")->load());
    presetBox.setCurrentIndex (lastAppliedPreset);
    lastAppliedAB = (int) std::round (vts.getRawParameterValue ("ab")->load());
    abButtonA.setToggleState (lastAppliedAB == 0, juce::dontSendNotification);
    abButtonB.setToggleState (lastAppliedAB == 1, juce::dontSendNotification);
    // Seed / reconcile the A-B snapshot before the first timer
    // tick, so a session restored from an older state opens with
    // both COMPARE sides real - the first click can no longer be a
    // silent lights-only flip (see reconcileABOnOpen).
    processor.reconcileABOnOpen();
    refreshABStatusText();
    lastLearnStatus = processor.getLearnStatus();

    setSize (designWidth, designHeight);
    startTimerHz (30);
}

ThroneContent::~ThroneContent()
{
    setLookAndFeel (nullptr);
}

void ThroneContent::selectAB (int index)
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
    refreshABStatusText();
}

void ThroneContent::refreshABStatusText()
{
    // The B side's name is honest about what B recalls: the LEARNED
    // sound once a pass has landed, the current PRESET before that.
    if (lastAppliedAB == 0)
        abStatusText = "COMPARE: A - YOUR SOUND";
    else
        abStatusText = processor.getLearnStatus() == 2 ? "COMPARE: B - LEARNED"
                                                        : "COMPARE: B - PRESET";
}

void ThroneContent::timerCallback()
{
    // Preset discipline: an external change of the "preset"
    // parameter (host automation / state restore) applies exactly
    // once here; a change made through the box itself has already
    // applied and set the guard in onSelect.
    const int presetIdx = (int) std::round (
        processor.getValueTreeState().getRawParameterValue ("preset")->load());
    if (presetIdx != lastAppliedPreset)
    {
        lastAppliedPreset = presetIdx;
        presetBox.setCurrentIndex (presetIdx);
        processor.applyPreset (presetIdx);
    }

    // Same discipline for A-B.
    const int abIdx = (int) std::round (
        processor.getValueTreeState().getRawParameterValue ("ab")->load());
    if (abIdx != lastAppliedAB)
    {
        lastAppliedAB = abIdx;
        abButtonA.setToggleState (abIdx == 0, juce::dontSendNotification);
        abButtonB.setToggleState (abIdx == 1, juce::dontSendNotification);
        processor.applyAB (abIdx);
        refreshABStatusText();
    }

    // LEARN finishing on its own flips the toggle off in the
    // processor; mirror it here.
    if (processor.consumeLearnAutoFinalized())
        learnButton.setToggleState (false, juce::dontSendNotification);

    const int status = processor.getLearnStatus();
    if (status == 1)
    {
        const int secs = (int) processor.getLearnElapsedSeconds();
        learnStatusText = "LEARNING... " + juce::String (secs) + "s";
        learnPulse += 0.35f;
    }
    else if (status == 2)
    {
        learnStatusText = "READY \u2014 LEARNED! FINISHED";
    }
    else if (status == 3)
    {
        learnStatusText = "TOO SHORT \u2014 TRY AGAIN";
    }
    else
    {
        learnStatusText = "PRESS THE CROWN \u2014 LEARN";
    }
    if (status != lastLearnStatus)
        refreshABStatusText();   // a landed pass renames the B side
    lastLearnStatus = status;

    repaint();
}

//==============================================================================
void ThroneContent::paint (juce::Graphics& g)
{
    // --- The approved face, untouched --------------------------------
    if (faceRest.isValid())
        g.drawImage (faceRest, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit, false);
    else
        g.fillAll (ThroneColours::background);

    // --- Live EQ analyzer traces inside their window ------------------
    drawSpectrum (g);

    // --- POCKET digital readout over the printed display --------------
    drawPocketReadout (g);

    // --- LEARN aura on the crown while learning ------------------------
    const int status = processor.getLearnStatus();
    if (status == 1)
    {
        const float pulse = 0.5f + 0.5f * std::sin (learnPulse * 2.0f);
        g.setColour (ThroneColours::gold.withAlpha (0.05f + 0.06f * pulse));
        g.fillEllipse (487.0f, 2.0f, 226.0f, 100.0f);
    }

    // --- LEARN status plate on the throne seat --------------------------
    {
        juce::Font font (juce::FontOptions (12.0f, juce::Font::bold));
        const float textW = juce::GlyphArrangement::getStringWidth (font, learnStatusText);
        const float plateW = juce::jmin (textW + 26.0f, 300.0f);
        auto plate = juce::Rectangle<float> (643.0f - plateW * 0.5f, 338.0f, plateW, 24.0f);
        g.setColour (juce::Colour (0xff0a0806).withAlpha (0.88f));
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour (status == 2 ? ThroneColours::red : ThroneColours::goldDeep);
        g.drawRoundedRectangle (plate, 6.0f, 1.2f);
        g.setColour (ThroneColours::gold);
        g.setFont (font);
        g.drawText (learnStatusText, plate, juce::Justification::centred, false);
    }

    // --- COMPARE status line under the A / B plates ----------------------
    // Centred on the pair (x 974 - the printed plates span
    // 854..1093 after the fix-round-1 re-measure), clear of the
    // preset box (ends x 800) and the bottom frame: names the
    // active side in words, so which sound he is hearing is never
    // in doubt.
    {
        juce::Font font (juce::FontOptions (11.0f, juce::Font::bold));
        const float textW = juce::GlyphArrangement::getStringWidth (font, abStatusText);
        const float plateW = textW + 24.0f;
        auto plate = juce::Rectangle<float> (974.0f - plateW * 0.5f, 566.0f, plateW, 20.0f);
        g.setColour (juce::Colour (0xff0a0806).withAlpha (0.88f));
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour (ThroneColours::goldDeep);
        g.drawRoundedRectangle (plate, 6.0f, 1.2f);
        g.setColour (ThroneColours::gold);
        g.setFont (font);
        g.drawText (abStatusText, plate, juce::Justification::centred, false);
    }
}

void ThroneContent::resized()
{
    // POCKET hero knob, dead centre of the knob printed in the
    // throne back (centre (600, 252)).
    pocketSlider.setBounds (535, 187, 130, 130);

    // Bottom knobs over the printed knobs (centres y 430; the
    // bounds reach up to cover the printed number boxes at
    // y 382..412 with the live value pill: pill lands at
    // y 386..410, the disc (radius 27) lands on the printed disc).
    knockSlider.setBounds (310 - 38, 384, 76, 92);
    glueSlider.setBounds (456 - 38, 384, 76, 92);
    spaceSlider.setBounds (602 - 38, 384, 76, 92);
    airSlider.setBounds (747 - 38, 384, 76, 92);
    rideSlider.setBounds (893 - 38, 384, 76, 92);

    // Preset box over the printed box: (408, 478)..(800, 578).
    presetBox.setBounds (408, 478, 392, 100);

    // COMPARE plates over the printed A / B boxes.
    // The PRINTED plates, re-measured on the baked face in fix
    // round 1 (grid overlays fix-round1/fine_plateA/B.png):
    // A (854,504)..(963,538), B (977,504)..(1093,538). The pre-fix
    // bounds (872,497,133x51 / 1022,497,133x51) sat 18 px right of
    // plate A and straddled BOTH plates, so the active glow painted
    // a bright rectangle floating between the plates, overlapping
    // the neighbour - his "the glow moves with it". The buttons now
    // sit exactly on the printed plates, so the glow is pinned to
    // the selected plate by construction.
    abButtonA.setBounds (854, 504, 109, 34);
    abButtonB.setBounds (977, 504, 116, 34);

    // Crown LEARN over the artwork's crown (centre (600, 52)).
    learnButton.setBounds (487, 4, 226, 96);

    // BYPASS: a functional extra the approved artwork does not
    // print; a small quiet plate on the empty black panel above
    // the EQ analyzer.
    bypassButton.setBounds (108, 452, 86, 26);
}

//==============================================================================
ThroneEditor::ThroneEditor (ThroneProcessor& p)
    : AudioProcessorEditor (&p), content (p)
{
    addAndMakeVisible (content);
    content.setSize (ThroneContent::designWidth, ThroneContent::designHeight);

    setResizable (true, true);
    if (auto* constrainer = getConstrainer())
    {
        constrainer->setFixedAspectRatio ((double) ThroneContent::designWidth
                                          / (double) ThroneContent::designHeight);
        setResizeLimits (ThroneContent::designWidth / 2, ThroneContent::designHeight / 2,
                         (int) (ThroneContent::designWidth * 1.5),
                         (int) (ThroneContent::designHeight * 1.5));
    }
    setSize (1200, 600);
}

void ThroneEditor::resized()
{
    const float scale = juce::jmin ((float) getWidth() / (float) ThroneContent::designWidth,
                                    (float) getHeight() / (float) ThroneContent::designHeight);
    content.setTransform (juce::AffineTransform::scale (scale));
}
