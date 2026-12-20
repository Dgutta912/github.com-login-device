#include "PluginEditor.h"
#include "BinaryData.h"

// Gutta's exact artwork: Source/FaceArt.jpg (1311x736,
// sha256 329890a8d1c3365c167cb4e163157dadecb271c20c70c392c7301e355c4fc901)
// drawn exactly as supplied. Nothing is painted over it.
ProMicEditor::ProMicEditor(ProMicProcessor& p)
    : AudioProcessorEditor(&p), proc(p) {
    setOpaque(true);
    faceImage = juce::ImageCache::getFromMemory(BinaryData::FaceArt_jpg,
                                                BinaryData::FaceArt_jpgSize);
    jassert(faceImage.isValid() && faceImage.getWidth() == 1311
            && faceImage.getHeight() == 736);

    knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    knob.setRotaryParameters(juce::degreesToRadians(-135.0f),
                             juce::degreesToRadians(135.0f), true);
    knob.setAlpha(0.0f);
    knob.setMouseDragSensitivity(180);
    addAndMakeVisible(knob);
    knobAtt = std::make_unique<
        juce::AudioProcessorValueTreeState::SliderAttachment>(
        proc.apvts, "pro", knob);

    for (auto* b : {&learnBtn, &zeroBtn, &aBtn, &bBtn, &presetBtn}) {
        b->setAlpha(0.0f);
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    learnBtn.onClick = [this] { proc.armLearn(); };
    zeroBtn.onClick = [this] { proc.zeroAll(); };
    auto setAB = [this](bool bSide) {
        if (auto* par = proc.apvts.getParameter("ab"))
            par->setValueNotifyingHost(bSide ? 1.0f : 0.0f);
    };
    aBtn.onClick = [setAB] { setAB(false); };
    bBtn.onClick = [setAB] { setAB(true); };
    // Pictured preset box is decorative: no preset parameter exists
    // in the processor, so no action is faked here.
    presetBtn.onClick = [] {};

    setResizable(true, true);
    setResizeLimits(786, 441, 1311, 736);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio(1311.0 / 736.0);
    setSize(1048, 588);
    wasShowing = isShowing();
    if (wasShowing)
        startTimerHz(15);
}

ProMicEditor::~ProMicEditor() { stopTimer(); }

void ProMicEditor::handleShowingChanged(bool showing) {
    if (showing) {
        wasShowing = true;
        startTimerHz(15);
        ++repaintReqCount;
        repaint();
    } else {
        wasShowing = false;
        stopTimer();
    }
}
void ProMicEditor::visibilityChanged() {
    if (!showingForTest) handleShowingChanged(isShowing());
}
void ProMicEditor::parentHierarchyChanged() {
    if (!showingForTest) handleShowingChanged(isShowing());
}
void ProMicEditor::setEditorShowingForTest(bool showing) {
    showingForTest = showing;
    handleShowingChanged(showing);
}
void ProMicEditor::timerCallback() {
    ++timerTicks;
    if (!isShowing() && !showingForTest)
        handleShowingChanged(false);
    // Exact art only: no live repaint, baked readout/meters stay.
}

void ProMicEditor::resized() {
    auto at = [this](float x, float y, float w, float h) {
        return juce::Rectangle<int>(
            int(x * getWidth()), int(y * getHeight()),
            int(w * getWidth()), int(h * getHeight()));
    };
    // Fractions measured on the 1311x736 artwork.
    knob.setBounds(at(0.360f, 0.163f, 0.282f, 0.503f));
    learnBtn.setBounds(at(0.259f, 0.840f, 0.080f, 0.073f));
    zeroBtn.setBounds(at(0.449f, 0.840f, 0.095f, 0.073f));
    aBtn.setBounds(at(0.639f, 0.840f, 0.044f, 0.073f));
    bBtn.setBounds(at(0.683f, 0.840f, 0.044f, 0.073f));
    presetBtn.setBounds(at(0.763f, 0.071f, 0.168f, 0.049f));
}

void ProMicEditor::paint(juce::Graphics& g) {
    g.drawImage(faceImage, getLocalBounds().toFloat(),
                juce::RectanglePlacement::stretchToFit);
}
