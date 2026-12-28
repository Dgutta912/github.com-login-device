#pragma once
#include "PluginProcessor.h"

// ZERO DRAWING (Gutta, 2026-12-28): "Don't draw nothing on my picture.
// Nothing at all. Absolutely nothing. Drawing is purge. All I need is
// the invisible wire connected to everything."
// Face renders ONLY his exact plate pixels (33035_5_kijg.jpg sent 3x
// identical, 1344x756), static, once. No button brighten/press shift,
// no knob disc rotation, no teach/preset/output/meter/EQ drawing, no
// dim/brighten, no repaint visual change. Every button/knob/box/power/
// top/preset/output/learn/EQ control is an INVISIBLE hit area wired to
// its function only. Consequence: no visible state change on the plate.
// Default 1200x675, resizable 960x540..1440x810, fits 2017 Air LUNA.
// FORBIDDEN: anything painted over the face. Verified by tools grep.
namespace geo {
inline constexpr int faceW = 1344, faceH = 756;
struct KnobDef{const char* id;int cx,cy,r;bool bipolar;float defNorm;}; // defNorm: pictured pointer angle = default value
inline const KnobDef knobs[]={
 {"in_trim",244,168,15,true,0.5},
 {"analog_drive",91,293,39,false,0},{"analog_warmth",215,293,39,false,0},
 {"dyn_comp",411,282,55,false,0},
 {"eq_low",588,444,26,true,0.5},{"eq_high",669,444,26,true,0.5},{"eq_air",751,444,26,false,0},
 {"delay_time_ms",837,297,20,false,0.18709},{"delay_mix",896,297,20,false,0},
 {"delay_ducking",956,297,20,false,0},{"delay_feedback",1018,297,20,false,0.27778},
 {"reverb_size",1096,297,20,false,0.5},{"reverb_decay",1158,297,20,false,0.20513},
 {"reverb_mix",1220,297,20,false,0},{"reverb_predelay",1281,297,20,false,0.08},
};
inline const juce::Rectangle<int> teach[5]={
 {34,524,238,172},{303,524,223,172},{559,524,228,172},
 {815,524,231,172},{1078,524,230,172}};
// Measured from pictured pills (press3 fault: 2-5 were ~45px too low,
// clicks on pictured ON missed the hit area entirely).
inline const juce::Rectangle<int> onSwitch[5]={
 {214,198,59,28},{467,165,60,28},{727,165,63,28},{984,165,62,28},{1248,165,62,28}};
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
public:
    juce::Image face;
private:
    float scale() const { return (float)getWidth()/(float)geo::faceW; }
    juce::Rectangle<int> scaled(juce::Rectangle<int> r) const {
        float s=scale();
        return {(int)std::lround(r.getX()*s),(int)std::lround(r.getY()*s),
                (int)std::lround(r.getWidth()*s),(int)std::lround(r.getHeight()*s)}; }

    struct Knob : juce::Slider { // invisible wire only, paints NOTHING
        geo::KnobDef def{"",0,0,10,false};
        void paint(juce::Graphics&) override {}
    };
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> knobAtt;
    struct OutSlider : juce::Slider { // wired over pictured track, draws NOTHING
        void paint(juce::Graphics&) override {} };
    std::unique_ptr<OutSlider> outSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outAtt;

    struct Btn : juce::TextButton { // invisible wire only, paints NOTHING
        std::function<void()> clickFn;
        std::function<void(juce::Point<int>)> clickPosFn; // teach boxes
        std::function<void(float)> onDragDelta; // vertical drag amount
        int dragStartY=0,dragStartX=0; bool dragged=false; juce::Point<int> lastPos;
        void clicked() override { if(!dragged){ if(clickPosFn)clickPosFn(lastPos); else if(clickFn)clickFn(); }
            dragged=false; }
        void mouseDown(const juce::MouseEvent& e) override {
            dragStartY=e.getPosition().y; dragStartX=e.getPosition().x; lastPos=e.getPosition(); dragged=false; juce::TextButton::mouseDown(e); }
        void mouseDrag(const juce::MouseEvent& e) override {
            if(onDragDelta){ int d=(dragStartY-e.getPosition().y)+(e.getPosition().x-dragStartX);
                if(std::abs(d)>4){ dragged=true; onDragDelta((float)d);
                    dragStartY=e.getPosition().y; dragStartX=e.getPosition().x; } }
            juce::TextButton::mouseDrag(e); }
        void paintButton(juce::Graphics&,bool,bool) override {} // paints NOTHING
        bool hitTest(int,int) override { return true; }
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
