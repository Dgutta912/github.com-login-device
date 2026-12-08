#include "PluginEditor.h"

namespace
{
const juce::Colour kPanel (0xff17181c);
const juce::Colour kPanelEdge (0xff3a3b42);
const juce::Colour kGold (0xffd4af37);
const juce::Colour kGoldDim (0xff8a6d2f);
const juce::Colour kText (0xffe8e6df);
const juce::Colour kTextDim (0xff9a978c);
const juce::Colour kKnobBody (0xff24252b);
const juce::Colour kAccent (0xffff7847); // clip heat orange-red

juce::String fmtDb (float v, const char* unit = " dB")
{
    if (v <= -69.0f) return "--";
    return juce::String (v, 1) + unit;
}
}

//==============================================================================
TwinClipLookAndFeel::TwinClipLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, kText);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff101116));
    setColour (juce::Slider::textBoxOutlineColourId, kPanelEdge);
    setColour (juce::Label::textColourId, kText);
    setColour (juce::TextButton::buttonColourId, juce::Colour (0xff24252b));
    setColour (juce::TextButton::textColourOffId, kText);
    setColour (juce::ToggleButton::textColourId, kText);
    setColour (juce::ToggleButton::tickColourId, kAccent);
}

void TwinClipLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                            float pos, float startAngle, float endAngle,
                                            juce::Slider&)
{
    const float radius = (float) juce::jmin (width, height) * 0.38f;
    const juce::Point<float> centre ((float) x + (float) width * 0.5f,
                                     (float) y + (float) height * 0.5f);
    const float angle = startAngle + pos * (endAngle - startAngle);

    // Value arc.
    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius + 7.0f, radius + 7.0f, 0.0f,
                       startAngle, angle, true);
    g.setColour (kGold);
    g.strokePath (arc, juce::PathStrokeType (3.0f));

    // Body.
    g.setColour (kKnobBody);
    g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
    g.setColour (kPanelEdge);
    g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.5f);

    // Pointer.
    juce::Path pointer;
    pointer.addRectangle (-2.0f, -radius, 4.0f, radius * 0.55f);
    g.setColour (kGold);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle)
                            .translated (centre.x, centre.y));
}

void TwinClipLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                            float sliderPos, float, float,
                                            juce::Slider::SliderStyle, juce::Slider&)
{
    const float cy = (float) y + (float) height * 0.5f;
    g.setColour (kPanelEdge);
    g.fillRect ((float) x, cy - 2.0f, (float) width, 4.0f);
    g.setColour (kGoldDim);
    g.fillRect ((float) x, cy - 2.0f, sliderPos - (float) x, 4.0f);
    g.setColour (kKnobBody);
    g.fillRect (sliderPos - 8.0f, cy - 12.0f, 16.0f, 24.0f);
    g.setColour (kGold);
    g.drawRect (sliderPos - 8.0f, cy - 12.0f, 16.0f, 24.0f, 1.5f);
}

//==============================================================================
void CrownButton::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const int status = proc.getLearnStatus();
    juce::Colour crown = kGold;
    if (status == 1) // learning: pulse
        crown = kGold.brighter (0.25f + 0.35f * std::abs (std::sin (pulse * 6.28318f)));
    else if (status == 2) // learned: steady lit gold with a hot edge
        crown = kGold.brighter (0.3f);

    auto crownArea = bounds.removeFromTop (bounds.getHeight() * 0.68f)
                           .reduced (bounds.getWidth() * 0.16f, 2.0f);
    const float x0 = crownArea.getX(), x1 = crownArea.getRight();
    const float yTop = crownArea.getY(), yBase = crownArea.getBottom();
    const float w = crownArea.getWidth();

    juce::Path crownPath;
    crownPath.startNewSubPath (x0, yBase);
    crownPath.lineTo (x0 + w * 0.06f, yTop + crownArea.getHeight() * 0.35f);
    crownPath.lineTo (x0 + w * 0.27f, yBase - crownArea.getHeight() * 0.42f);
    crownPath.lineTo (x0 + w * 0.50f, yTop);
    crownPath.lineTo (x0 + w * 0.73f, yBase - crownArea.getHeight() * 0.42f);
    crownPath.lineTo (x0 + w * 0.94f, yTop + crownArea.getHeight() * 0.35f);
    crownPath.lineTo (x1, yBase);
    crownPath.closeSubPath();
    g.setColour (crown);
    g.fillPath (crownPath);
    g.setColour (kGoldDim);
    g.strokePath (crownPath, juce::PathStrokeType (1.5f));

    // Jewels on the three tips.
    g.setColour (kAccent);
    for (float fx : { 0.06f, 0.50f, 0.94f })
    {
        const float cx = x0 + w * fx;
        const float cy = (fx == 0.50f) ? yTop : yTop + crownArea.getHeight() * 0.35f;
        g.fillEllipse (cx - 3.0f, cy - 3.0f, 6.0f, 6.0f);
    }

    g.setColour (status == 1 ? crown : kText);
    g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    g.drawText ("LEARN", bounds, juce::Justification::centredBottom, false);
}

void CrownButton::mouseDown (const juce::MouseEvent&)
{
    if (auto* param = proc.getValueTreeState().getParameter ("learn"))
        param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
}

//==============================================================================
void PresetBox::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colour (0xff101116));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (kGoldDim);
    g.drawRoundedRectangle (bounds, 6.0f, 1.5f);

    g.setColour (kTextDim);
    g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    g.drawText ("<   PRESET   >", bounds.removeFromTop (16.0f),
                juce::Justification::centred, false);
    g.setColour (kGold);
    g.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    g.drawText (TwinClipProcessor::presetName (proc.getCurrentPreset()),
                bounds, juce::Justification::centred, false);
}

void PresetBox::mouseDown (const juce::MouseEvent& e)
{
    const int current = proc.getCurrentPreset();
    const int n = TwinClipProcessor::numPresets;
    if (e.position.x < (float) getWidth() / 3.0f)
        proc.applyPreset ((current + n - 1) % n);
    else
        proc.applyPreset ((current + 1) % n);
    repaint();
}

//==============================================================================
TwinClipContent::TwinClipContent (TwinClipProcessor& p)
    : proc (p), crownButton (p), presetBox (p)
{
    setLookAndFeel (&lookAndFeel);

    titleLabel.setText ("GUTTA TWIN CLIP", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
    titleLabel.setColour (juce::Label::textColourId, kGold);
    addAndMakeVisible (titleLabel);

    subLabel.setText ("DUAL CLIPPER - MIX / MASTER BUS", juce::dontSendNotification);
    subLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    subLabel.setColour (juce::Label::textColourId, kTextDim);
    addAndMakeVisible (subLabel);

    statusLabel.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    statusLabel.setColour (juce::Label::textColourId, kGold);
    statusLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (statusLabel);

    addAndMakeVisible (crownButton);
    addAndMakeVisible (presetBox);

    auto setupKnob = [this] (juce::Slider& s, juce::Label& l, const char* name)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 20);
        addAndMakeVisible (s);
        l.setText (name, juce::dontSendNotification);
        l.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        l.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (l);
    };
    setupKnob (driveSlider, driveLabel, "DRIVE");
    setupKnob (clip1Slider, clip1Label, "CLIP 1 SOFT");
    setupKnob (clip2Slider, clip2Label, "CLIP 2 HARD");
    setupKnob (mixSlider, mixLabel, "MIX");
    setupKnob (outputSlider, outputLabel, "OUTPUT");

    // AUTO CEILING: there is no ceiling dial - it is locked at
    // -1.0 dBFS and LEARN/the safety stage enforce it. The face
    // shows it as a locked readout, not a control.
    ceilingLabel.setText ("CEILING  -1.0 dBFS  -  LOCKED (AUTO)", juce::dontSendNotification);
    ceilingLabel.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    ceilingLabel.setColour (juce::Label::textColourId, kGold);
    addAndMakeVisible (ceilingLabel);

    for (auto* l : { &inLufsLabel, &outLufsLabel, &peakLabel, &clipLabel })
    {
        l->setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        l->setJustificationType (juce::Justification::centred);
        addAndMakeVisible (*l);
    }
    // The face must paint complete from the first frame (blueprint
    // section 14) - the readouts carry honest placeholder text until
    // the timer's first measurement lands.
    inLufsLabel.setText ("IN -- LUFS", juce::dontSendNotification);
    outLufsLabel.setText ("OUT -- LUFS", juce::dontSendNotification);
    peakLabel.setText ("PEAK --", juce::dontSendNotification);
    clipLabel.setText ("CLIP -0.0 dB", juce::dontSendNotification);
    statusLabel.setText ("READY", juce::dontSendNotification);

    abButton.setButtonText ("A-B: A");
    abButton.onClick = [this]
    {
        proc.toggleAB();
        abButton.setButtonText (proc.isShowingB() ? "A-B: B" : "A-B: A");
    };
    addAndMakeVisible (abButton);

    bypassButton.setButtonText ("BYPASS");
    addAndMakeVisible (bypassButton);

    auto& apvts = proc.getValueTreeState();
    driveAttachment = std::make_unique<SliderAttachment> (apvts, "drive", driveSlider);
    clip1Attachment = std::make_unique<SliderAttachment> (apvts, "clip1", clip1Slider);
    clip2Attachment = std::make_unique<SliderAttachment> (apvts, "clip2", clip2Slider);
    mixAttachment = std::make_unique<SliderAttachment> (apvts, "mix", mixSlider);
    outputAttachment = std::make_unique<SliderAttachment> (apvts, "output", outputSlider);
    bypassAttachment = std::make_unique<ButtonAttachment> (apvts, "bypass", bypassButton);

    startTimerHz (20);
}

TwinClipContent::~TwinClipContent()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

juce::Rectangle<int> TwinClipContent::scaled (juce::Rectangle<int> r) const noexcept
{
    const float s = scale();
    return { juce::roundToInt ((float) r.getX() * s),
             juce::roundToInt ((float) r.getY() * s),
             juce::roundToInt ((float) r.getWidth() * s),
             juce::roundToInt ((float) r.getHeight() * s) };
}

void TwinClipContent::resized()
{
    titleLabel.setBounds (scaled ({ 24, 14, 420, 32 }));
    subLabel.setBounds (scaled ({ 24, 48, 420, 18 }));
    crownButton.setBounds (scaled ({ 782, 10, 96, 66 }));
    statusLabel.setBounds (scaled ({ 600, 80, 278, 18 }));

    inLufsLabel.setBounds (scaled ({ 24, 92, 150, 20 }));
    outLufsLabel.setBounds (scaled ({ 184, 92, 150, 20 }));
    peakLabel.setBounds (scaled ({ 344, 92, 150, 20 }));
    clipLabel.setBounds (scaled ({ 504, 92, 150, 20 }));

    juce::Slider* knobs[5] = { &driveSlider, &clip1Slider, &clip2Slider, &mixSlider, &outputSlider };
    juce::Label* labels[5] = { &driveLabel, &clip1Label, &clip2Label, &mixLabel, &outputLabel };
    for (int i = 0; i < 5; ++i)
    {
        const int x = 24 + i * 170;
        labels[i]->setBounds (scaled ({ x, 128, 160, 20 }));
        knobs[i]->setBounds (scaled ({ x, 150, 160, 168 }));
    }

    ceilingLabel.setBounds (scaled ({ 24, 372, 310, 34 }));
    presetBox.setBounds (scaled ({ 362, 344, 250, 64 }));
    abButton.setBounds (scaled ({ 640, 352, 96, 48 }));
    bypassButton.setBounds (scaled ({ 756, 352, 120, 48 }));
}

void TwinClipContent::paint (juce::Graphics& g)
{
    g.fillAll (kPanel);
    g.setColour (kGoldDim);
    g.drawRect (getLocalBounds().reduced (1), 2);
    g.setColour (kPanelEdge);
    // Readout strip divider + bottom row divider.
    const float s = scale();
    g.drawHorizontalLine (juce::roundToInt (120.0f * s), 16.0f * s, (float) getWidth() - 16.0f * s);
    g.drawHorizontalLine (juce::roundToInt (336.0f * s), 16.0f * s, (float) getWidth() - 16.0f * s);
}

void TwinClipContent::timerCallback()
{
    ++tick;
    crownButton.setPulsePhase ((float) tick / 20.0f);
    crownButton.repaint();

    inLufsLabel.setText ("IN " + fmtDb (proc.getInputLufs(), " LUFS"),
                         juce::dontSendNotification);
    outLufsLabel.setText ("OUT " + fmtDb (proc.getOutputLufs(), " LUFS"),
                          juce::dontSendNotification);
    peakLabel.setText ("PEAK " + fmtDb (proc.getOutputPeakDb()),
                       juce::dontSendNotification);
    clipLabel.setText ("CLIP -" + juce::String (proc.getClipReductionDb(), 1) + " dB",
                       juce::dontSendNotification);

    const int status = proc.getLearnStatus();
    if (status != lastLearnStatus)
    {
        lastLearnStatus = status;
        statusLabel.setText (status == 1 ? "LEARNING..."
                             : status == 2 ? "READY - LEARNED! FINISHED"
                             : status == 3 ? "LEARN - NOTHING HEARD"
                                           : "READY",
                             juce::dontSendNotification);
    }
    if (proc.consumeLearnAutoFinalized())
        statusLabel.setText ("READY - LEARNED! FINISHED", juce::dontSendNotification);

    const int preset = proc.getCurrentPreset();
    if (preset != lastPreset)
    {
        lastPreset = preset;
        presetBox.repaint();
    }
    const bool showingB = proc.isShowingB();
    if (showingB != lastShowingB)
    {
        lastShowingB = showingB;
        abButton.setButtonText (showingB ? "A-B: B" : "A-B: A");
    }
}

//==============================================================================
TwinClipEditor::TwinClipEditor (TwinClipProcessor& p)
    : AudioProcessorEditor (p), content (p)
{
    addAndMakeVisible (content);
    setResizable (true, true);
    // Design size 900x480 fits his 1280x800 screen with DAW chrome
    // to spare; resize range 600x320 .. 1350x720 at a fixed aspect.
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio (900.0 / 480.0);
        c->setSizeLimits (600, 320, 1350, 720);
    }
    setSize (900, 480);
}

void TwinClipEditor::resized()
{
    content.setBounds (getLocalBounds());
}
