#include "PluginEditor.h"

// Gutta canonical artwork: Resources/face-canonical-gutta.jpg
// (1321x736, sha256 1b26cfb846ec054850314b8ed6af1c933e85da52cd9a6d06a9a2baaed1542002)
// drawn exactly as supplied. Nothing is painted over it.
Mp3PolisherEditor::Mp3PolisherEditor(Mp3PolisherProcessor& p)
    : AudioProcessorEditor(&p), proc(p) {
    setOpaque(true);
    face = juce::ImageCache::getFromMemory(
        BinaryData::facecanonicalgutta_jpg,
        BinaryData::facecanonicalgutta_jpgSize);
    jassert(face.isValid() && face.getWidth() == 1321
            && face.getHeight() == 736);

    knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    knob.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f,
                             juce::MathConstants<float>::pi * 2.75f, true);
    knob.setAlpha(0.0f); // hit area over pictured knob only
    addAndMakeVisible(knob);
    knobAtt = std::make_unique<
        juce::AudioProcessorValueTreeState::SliderAttachment>(
        proc.apvts, "pro", knob);

    for (auto* b : {&learnBtn, &zeroBtn, &aBtn, &bBtn}) {
        b->setAlpha(0.0f); // hit area over pictured button only
        addAndMakeVisible(*b);
    }
    learnBtn.onClick = [this] { proc.armLearn(); };
    zeroBtn.onClick  = [this] { proc.zeroAll(); };
    aBtn.onClick     = [this] { proc.setSideB(false); };
    bBtn.onClick     = [this] { proc.setSideB(true); };

    // Artwork aspect locked; native size is the maximum, opens at
    // 1056x588 (0.8x) for the 1280x800 laptop, min 792x441 (0.6x).
    setResizable(true, true);
    setResizeLimits(792, 441, 1321, 736);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio(1321.0 / 736.0);
    setSize(1056, 588);
}

void Mp3PolisherEditor::resized() {
    // Fractions measured on the 1321x736 canonical artwork.
    auto at = [this](float x, float y, float w, float h) {
        return juce::Rectangle<int>(
            int(x * getWidth()), int(y * getHeight()),
            int(w * getWidth()), int(h * getHeight()));
    };
    knob.setBounds(at(0.340f, 0.140f, 0.320f, 0.575f));
    learnBtn.setBounds(at(0.260f, 0.840f, 0.102f, 0.075f));
    zeroBtn.setBounds(at(0.449f, 0.840f, 0.102f, 0.075f));
    aBtn.setBounds(at(0.635f, 0.840f, 0.052f, 0.075f));
    bBtn.setBounds(at(0.687f, 0.840f, 0.052f, 0.075f));
}

void Mp3PolisherEditor::paint(juce::Graphics& g) {
    // Exact artwork, full bounds, aspect locked so no distortion.
    // No text, meters, ticks or state overlays are added on top.
    g.drawImage(face, getLocalBounds().toFloat(),
                juce::RectanglePlacement::stretchToFit);
}
