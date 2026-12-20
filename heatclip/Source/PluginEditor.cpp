#include "PluginEditor.h"
#include "BinaryData.h"

//==============================================================================
// Seat map, measured off Gutta's artwork itself (1376x731).
// Fractions of editor size, so the hit areas stay seated on the
// pictured knobs at every window size (aspect is locked).
//   DRIVE  x 0.318-0.412   y 0.750-0.932
//   WARMTH x 0.443-0.548   y 0.750-0.932
//   OUT    x 0.582-0.688   y 0.750-0.932
// The DRIVE hit area includes the part of the pictured knob
// the flame mascot stands in front of, so dragging there turns
// DRIVE even though the mascot is pictured over it.
namespace
{
    struct KnobSeat { float x0, y0, x1, y1; };
    constexpr KnobSeat driveSeat  { 0.318f, 0.750f, 0.412f, 0.932f };
    constexpr KnobSeat warmthSeat { 0.443f, 0.750f, 0.548f, 0.932f };
    constexpr KnobSeat outputSeat { 0.582f, 0.750f, 0.688f, 0.932f };

    juce::Rectangle<int> seatBounds (KnobSeat s, int w, int h)
    {
        const auto x0 = juce::roundToInt (s.x0 * (float) w);
        const auto y0 = juce::roundToInt (s.y0 * (float) h);
        const auto x1 = juce::roundToInt (s.x1 * (float) w);
        const auto y1 = juce::roundToInt (s.y1 * (float) h);
        return { x0, y0, x1 - x0, y1 - y0 };
    }
}

GuttaHeatClipEditor::GuttaHeatClipEditor (GuttaHeatClipProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      face (juce::ImageCache::getFromMemory (BinaryData::gutta_mixtape_face_jpg,
                                             BinaryData::gutta_mixtape_face_jpgSize))
{
    jassert (face.isValid());
    setOpaque (true);

    // Three knobs only, invisible: rotary drag + wheel over the
    // pictured knobs, double-click back to the factory value
    // (DRIVE 0.0 / WARMTH -4.0 / OUT 0.0, same as the DSP
    // defaults). No text box, no popup, nothing painted.
    struct KnobSetup { juce::Slider& knob; const char* title; double factory; };
    const KnobSetup setups[] = {
        { driveKnob,  "DRIVE",   0.0 },
        { warmthKnob, "WARMTH", -4.0 },
        { outputKnob, "OUT",     0.0 },
    };
    for (auto& s : setups)
    {
        s.knob.setLookAndFeel (&invisibleLnf);
        s.knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.knob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.knob.setDoubleClickReturnValue (true, s.factory);
        s.knob.setWantsKeyboardFocus (false);
        s.knob.setOpaque (false);
        s.knob.setTitle (s.title);
        addAndMakeVisible (s.knob);
    }

    driveAtt  = std::make_unique<SAttach> (proc.apvts, "drive",  driveKnob);
    warmthAtt = std::make_unique<SAttach> (proc.apvts, "warmth", warmthKnob);
    outputAtt = std::make_unique<SAttach> (proc.apvts, "output", outputKnob);

    setSize (defaultW, defaultH);
    setResizable (true, true);
    if (auto* cc = getConstrainer())
        cc->setFixedAspectRatio ((double) faceW / (double) faceH);
    setResizeLimits (minW, minH, maxW, maxH);
}

GuttaHeatClipEditor::~GuttaHeatClipEditor()
{
    driveKnob.setLookAndFeel (nullptr);
    warmthKnob.setLookAndFeel (nullptr);
    outputKnob.setLookAndFeel (nullptr);
}

void GuttaHeatClipEditor::paint (juce::Graphics& g)
{
    // Gutta's picture, whole and untouched. Nothing else.
    g.drawImage (face, getLocalBounds().toFloat());
}

void GuttaHeatClipEditor::resized()
{
    const auto w = getWidth();
    const auto h = getHeight();
    driveKnob.setBounds  (seatBounds (driveSeat,  w, h));
    warmthKnob.setBounds (seatBounds (warmthSeat, w, h));
    outputKnob.setBounds (seatBounds (outputSeat, w, h));
}
