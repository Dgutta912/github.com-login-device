#include "PluginEditor.h"

//==============================================================================
// Brand look: black body, red rotary arcs, gold pointers (king colors).
class KingLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider&) override
    {
        auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (4.0f);
        auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        auto centre = bounds.getCentre();
        auto angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

        // body
        g.setColour (juce::Colour (0xff1a1a1e));
        g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (juce::Colour (0xff3a3a42));
        g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.5f);

        // value arc (red)
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, radius - 3.0f, radius - 3.0f, 0.0f,
                           rotaryStartAngle, angle, true);
        g.setColour (juce::Colour (0xffd21f2c));
        g.strokePath (arc, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // pointer (gold)
        juce::Path pointer;
        pointer.addRectangle (-2.0f, -radius + 8.0f, 4.0f, radius * 0.42f);
        g.setColour (juce::Colour (0xfff2c14e));
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    }
};

static KingLookAndFeel kingLookAndFeel;

//==============================================================================
VocalReadyEditor::VocalReadyEditor (VocalReadyProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&kingLookAndFeel);
    setSize (780, 470);

    setupKnob (cleanupKnob, "cleanup", "CLEANUP");
    setupKnob (tuneKnob, "tune", "TUNE");
    setupKnob (retuneKnob, "retune", "RETUNE");
    setupKnob (toneKnob, "tone", "TONE");
    setupKnob (dynKnob, "dynamics", "DYNAMICS");
    setupKnob (spaceKnob, "space", "SPACE");
    setupKnob (outputKnob, "output", "OUTPUT");

    keyLabel.setText ("KEY", juce::dontSendNotification);
    scaleLabel.setText ("SCALE", juce::dontSendNotification);
    for (auto* l : { &keyLabel, &scaleLabel })
    {
        l->setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        l->setJustificationType (juce::Justification::centred);
        l->setFont (juce::Font (13.0f, juce::Font::bold));
        addAndMakeVisible (*l);
    }

    auto& params = proc.getParams();
    keyBox.addItemList (params.getParameter ("key")->getAllValueStrings(), 1);
    scaleBox.addItemList (params.getParameter ("scale")->getAllValueStrings(), 1);
    for (auto* box : { &keyBox, &scaleBox })
    {
        box->setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff1a1a1e));
        box->setColour (juce::ComboBox::textColourId, juce::Colours::white);
        box->setColour (juce::ComboBox::outlineColourId, juce::Colour (0xffd21f2c));
        addAndMakeVisible (*box);
    }
    keyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (params, "key", keyBox);
    scaleAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (params, "scale", scaleBox);

    autoButton.setColour (juce::ToggleButton::textColourId, juce::Colours::white);
    autoButton.setColour (juce::ToggleButton::tickColourId, juce::Colour (0xffd21f2c));
    autoButton.setColour (juce::ToggleButton::tickDisabledColourId, juce::Colour (0xff555560));
    addAndMakeVisible (autoButton);
    autoAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (params, "auto", autoButton);

    readout.setColour (juce::Label::textColourId, juce::Colour (0xff9be29b));
    readout.setJustificationType (juce::Justification::centred);
    readout.setFont (juce::Font (15.0f, juce::Font::bold));
    readout.setText ("sing something - I'm listening...", juce::dontSendNotification);
    addAndMakeVisible (readout);

    startTimerHz (8);
}

void VocalReadyEditor::setupKnob (Knob& knob, const juce::String& paramId, const juce::String& text)
{
    knob.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    knob.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 16);
    knob.slider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
    knob.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff101014));
    knob.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (knob.slider);

    knob.label.setText (text, juce::dontSendNotification);
    knob.label.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
    knob.label.setJustificationType (juce::Justification::centred);
    knob.label.setFont (juce::Font (13.0f, juce::Font::bold));
    addAndMakeVisible (knob.label);

    knob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.getParams(), paramId, knob.slider);
}

void VocalReadyEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff101014));

    // crown-red header band
    g.setColour (juce::Colour (0xffd21f2c));
    g.fillRect (0, 0, getWidth(), 6);

    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (30.0f, juce::Font::bold));
    g.drawText ("GUTTA VOCAL KING", 0, 18, getWidth(), 36, juce::Justification::centred);

    g.setColour (juce::Colour (0xfff2c14e));
    g.setFont (juce::Font (14.0f));
    g.drawText ("THE PLUGIN THAT MIXES FOR YOU  -  DGUTTA912", 0, 54, getWidth(), 20, juce::Justification::centred);
}

void VocalReadyEditor::resized()
{
    auto area = getLocalBounds();
    area.removeFromTop (86);

    // knob row: 7 knobs
    auto knobRow = area.removeFromTop (170);
    const int knobW = knobRow.getWidth() / 7;
    Knob* knobs[] = { &cleanupKnob, &tuneKnob, &retuneKnob, &toneKnob, &dynKnob, &spaceKnob, &outputKnob };
    for (auto* k : knobs)
    {
        auto cell = knobRow.removeFromLeft (knobW);
        k->label.setBounds (cell.removeFromTop (20));
        k->slider.setBounds (cell.reduced (6, 2));
    }

    area.removeFromTop (14);
    auto row = area.removeFromTop (34);
    keyLabel.setBounds (row.removeFromLeft (50));
    keyBox.setBounds (row.removeFromLeft (110).reduced (2, 4));
    row.removeFromLeft (16);
    scaleLabel.setBounds (row.removeFromLeft (60));
    scaleBox.setBounds (row.removeFromLeft (140).reduced (2, 4));
    row.removeFromLeft (24);
    autoButton.setBounds (row.removeFromLeft (130).reduced (2, 4));

    area.removeFromTop (16);
    readout.setBounds (area.removeFromTop (28));
}

juce::String VocalReadyEditor::midiToName (float midi)
{
    if (midi < 0.0f) return "--";
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    int m = (int) std::round (midi);
    int pc = ((m % 12) + 12) % 12;
    int oct = m / 12 - 1;
    return juce::String (names[pc]) + juce::String (oct);
}

void VocalReadyEditor::timerCallback()
{
    float det = proc.getDetectedMidi();
    float tgt = proc.getTargetMidi();
    bool autoOn = proc.getAutoActive();

    juce::String text;
    if (det < 0.0f)
        text = "sing something - I'm listening...";
    else if (std::abs (det - tgt) < 0.6f)
        text = "you're singing " + midiToName (det) + " - locked in, on key";
    else
        text = "you're singing " + midiToName (det) + " - I'm pulling you to " + midiToName (tgt);

    if (autoOn)
        text += "   |   AUTO MIX: on";

    readout.setText (text, juce::dontSendNotification);
}
