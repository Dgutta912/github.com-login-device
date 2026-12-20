#include "PluginEditor.h"
#include "BinaryData.h"
// Gutta canonical artwork only. Baked in his picture: knob numbers
// 2.0/2.5/1.5/0.0, GUTTA PHONE TAKE preset, B red, before/after
// waveforms. Live feedback would need overlays breaking exact art.
// NOTE: no stem (VOCAL/BEAT) buttons pictured vs frozen stem layout
// — stem logic/params untouched, just no pictured hit area here.
static const char* knobIds[4] = {"clean", "debox", "clear", "level"};
BadTakeRescueEditor::BadTakeRescueEditor(BadTakeRescueProcessor& p)
    : AudioProcessorEditor(&p), proc(p) {
    face = juce::ImageCache::getFromMemory(BinaryData::facecanonicalgutta_jpg,
                                           BinaryData::facecanonicalgutta_jpgSize);
    setResizable(true, true);
    setResizeLimits(768, 476, 1280, 793);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(1280.0 / 793.0);
    setSize(1024, 634);
}
void BadTakeRescueEditor::paint(juce::Graphics& g) {
    g.drawImage(face, getLocalBounds().toFloat());
}
juce::Rectangle<float> BadTakeRescueEditor::knobBounds(int i) const {
    static const float cx[4] = {0.156f, 0.367f, 0.582f, 0.797f};
    return scaled(cx[i] - 0.066f, 0.252f, 0.132f, 0.214f);
}
void BadTakeRescueEditor::setParam(const char* pid, float v) {
    if (auto* par = proc.apvts.getParameter(pid))
        par->setValueNotifyingHost(par->convertTo0to1(v));
}
void BadTakeRescueEditor::mouseDown(const juce::MouseEvent& e) {
    auto pos = e.position;
    auto lb = learnBounds();
    if (pos.getDistanceFrom(lb.getCentre()) <= lb.getWidth() * 0.5f) {
        bool holdLanded = proc.learnState.load() == 2
            && (proc.stemStateUi.load() == 1 || proc.stemStateUi.load() == 4
                || proc.stemStateUi.load() == 5);
        if (!holdLanded) {
            if (proc.learnState.load() != 1) proc.learnProgress.store(0);
            proc.learnState.store(1);
        }
        proc.learnRequest.store(true);
        return;
    }
    for (int i = 0; i < 4; ++i) if (knobBounds(i).contains(pos)) {
        dragKnob = i; dragStartY = pos.y; dragStartVal = getParam(knobIds[i]); return;
    }
    if (abBounds(false).contains(pos) || abBounds(true).contains(pos)) {
        setParam("sideB", abBounds(true).contains(pos) ? 1.0f : 0.0f); return;
    }
    if (presetBounds().contains(pos)) {
        int idx = ((int)getParam("preset") + 1) % BadTakeRescueProcessor::numPresets;
        setParam("preset", (float)idx); setParam("presetLocked", 0.0f);
        setParam("sideB", 0.0f); setParam("muteBeat", 0.0f); setParam("muteWords", 0.0f);
        setParam("stemSolo", -1.0f); setParam("stemEngaged", 0.0f);
        for (int k = 0; k < 4; ++k) setParam(knobIds[k], 0.0f);
        proc.engineCombined.cancelLearn(); proc.engineCombined.learnState = 0;
        proc.engine.cancelLearn(); proc.cancelLearnForPreset();
    }
}
void BadTakeRescueEditor::mouseDrag(const juce::MouseEvent& e) {
    if (dragKnob < 0) return;
    // Bench note: direct combined-knob write; stem-column routing of
    // the old editor is not reproduced on this artwork face.
    setParam(knobIds[dragKnob],
             juce::jlimit(-5.0f, 5.0f, dragStartVal + (dragStartY - e.position.y) * 0.045f));
}
void BadTakeRescueEditor::mouseDoubleClick(const juce::MouseEvent& e) {
    for (int i = 0; i < 4; ++i)
        if (knobBounds(i).contains(e.position)) setParam(knobIds[i], 0.0f);
}
