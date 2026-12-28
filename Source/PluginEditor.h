#pragma once
#include "PluginProcessor.h"

// FACE EXACT PERIOD (Gutta, 2026-12-27): blueprint, wire knobs only.
// The face image is shown exact at native 2048x1152. The ONLY
// pixels that move are the pictured knob discs themselves, rotated
// in a circular mask (pictured pixels only). Every box:
// Analog / Dynamics / EQ / Delay / Reverb — knobs wired, buttons wired
// invisibly over pictured art, nothing added: no EQ line (pictured
// red line stays exactly as pictured), no yellow/second line, no
// meters, no teach text, no badge, no captions, nothing added.
// Teach/LEARN/copy/preset/A-B functions stay wired; they add nothing.
// Geometry is native face pixels, measured from the picture.
//
// FORBIDDEN / RESTRICTED GUARDS (Gutta order, do not remove):
//  FORBIDDEN: anything added over the face — replacement knobs/buttons/
//  lettering, EQ lines, meters, dimming, captions,
//  tooltips, teach/badge text. RESTRICTED: pictured knob disc
//  pixels rotated only. Everything else: wire functions only, face alone.
//  Verified by the tools grep check (must return 0 hits).
namespace geo {
inline constexpr int faceW = 2048, faceH = 1152;
struct KnobDef{const char* id;int cx,cy,r;bool bipolar;};
inline const KnobDef knobs[]={
 {"in_trim",372,256,23,true},
 {"analog_drive",138,447,60,false},{"analog_warmth",327,447,60,false},
 {"dyn_comp",627,430,84,false},
 {"eq_low",896,677,40,true},{"eq_high",1020,677,40,true},{"eq_air",1145,677,40,false},
 {"delay_time_ms",1276,452,31,false},{"delay_mix",1366,452,31,false},
 {"delay_ducking",1457,452,31,false},{"delay_feedback",1551,452,31,false},
 {"reverb_size",1670,452,31,false},{"reverb_decay",1765,452,31,false},
 {"reverb_mix",1859,452,31,false},{"reverb_predelay",1952,452,31,false},
};
inline const juce::Rectangle<int> teach[5]={
 {52,798,362,262},{462,798,340,262},{852,798,348,262},
 {1242,798,352,262},{1642,798,350,262}};
inline const juce::Rectangle<int> onSwitch[5]={
 {328,298,92,38},{702,298,96,38},{1092,298,96,38},{1482,298,96,38},{1896,298,96,38}};
} // namespace geo

class OnlyFinalBossEditor : public juce::AudioProcessorEditor {
public:
    explicit OnlyFinalBossEditor(OnlyFinalBossProcessor&);
    ~OnlyFinalBossEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    OnlyFinalBossProcessor& proc;
    juce::Image face;
    float scale() const { return (float)getWidth()/(float)geo::faceW; }
    juce::Rectangle<int> scaled(juce::Rectangle<int> r) const {
        float s=scale();
        return {(int)std::lround(r.getX()*s),(int)std::lround(r.getY()*s),
                (int)std::lround(r.getWidth()*s),(int)std::lround(r.getHeight()*s)}; }

    // Slider showing ONLY the pictured disc, rotated.
    struct Knob : juce::Slider {
        juce::Image face; geo::KnobDef def{"",0,0,10,false};
        void paint(juce::Graphics&) override;
    };
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> knobAtt;
    std::unique_ptr<juce::Slider> outSlider; // invisible, over pictured track
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outAtt;

    // Button over pictured art: wired, shows NOTHING extra.
    struct Btn : juce::TextButton {
        std::function<void()> clickFn;
        std::function<void(float)> onDragDelta; // vertical drag amount
        int dragStartY=0; bool dragged=false;
        void clicked() override { if(!dragged&&clickFn) clickFn(); dragged=false; }
        void mouseDown(const juce::MouseEvent& e) override {
            dragStartY=e.getPosition().y; dragged=false; juce::TextButton::mouseDown(e); }
        void mouseDrag(const juce::MouseEvent& e) override {
            if(onDragDelta){ int dy=dragStartY-e.getPosition().y;
                if(std::abs(dy)>4){ dragged=true; onDragDelta((float)dy); dragStartY=e.getPosition().y; } }
            juce::TextButton::mouseDrag(e); }
        void paintButton(juce::Graphics&,bool,bool) override {} // empty
    };
    std::vector<std::unique_ptr<Btn>> btns;
    std::vector<juce::Rectangle<int>> btnNative; // parallel to btns
    Btn* addBtn(juce::Rectangle<int> native,std::function<void()> onClick);
    // teach
    gutta::TeachBox teachBox[5];
    gutta::CopyPaste copyPaste;
    int presetIndex=0; gutta::Params slotA,slotB; bool onB=false; bool slotsInit=false;
    gutta::LearnAnalyzer::Proposal lastProposal; bool haveProposal=false;
    void teachClick(int section,juce::Point<int> pos);
    void cyclePreset(int dir);
    void toggleAB();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OnlyFinalBossEditor)
};
