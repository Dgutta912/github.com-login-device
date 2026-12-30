#pragma once
#include "PluginProcessor.h"
#include <array>
#include <memory>
#include <vector>
// Native-widget editor (2026-12-29 litmus fix): NO background image,
// no BinaryData face, no invisible controls. Real juce::Slider /
// TextButton / ToggleButton / Label bound via APVTS attachments.
// Processor DSP, CC captions and effects unchanged.
struct CaptionBox : public juce::Component {
    using HeardWord = GuttaSlicerAudioProcessor::HeardWord;
    std::vector<HeardWord> words; std::vector<float> wordX, wordW;
    float totalW=0; double playPos=-1; juce::String teachText;
    std::vector<std::pair<double,int>> painted;
    std::function<void(float,bool,bool)> onPaint;
    void mouseDown(const juce::MouseEvent& e) override { if(onPaint) onPaint(float(e.x)/float(juce::jmax(1,getWidth())), e.mods.isRightButtonDown(), false); }
    void mouseDrag(const juce::MouseEvent& e) override { if(onPaint && !e.mods.isRightButtonDown()) onPaint(float(e.x)/float(juce::jmax(1,getWidth())), false, true); }
    void setWords(std::vector<HeardWord> w){ words=std::move(w); wordX.clear(); wordW.clear();
        juce::Font f(juce::FontOptions(24.0f)); f=f.boldened(); float cx=0;
        for(auto& wd:words){ juce::GlyphArrangement ga; ga.addLineOfText(f,wd.text,0,0);
            float ww=ga.getBoundingBox(0,ga.getNumGlyphs(),true).getWidth()+34.0f;
            wordX.push_back(cx); wordW.push_back(ww); cx+=ww; } totalW=cx; }
    float ribbonOffset() const { if(words.empty()) return 0; double t=playPos;
        if(!std::isfinite(t)||t<0) t=words.front().start;
        if(t<=words.front().start) return wordX.front();
        for(size_t i=0;i<words.size();++i){ double start=words[i].start;
            double next=(i+1<words.size())?words[i+1].start:words[i].end;
            if(t<next||i+1==words.size()){ double span=juce::jmax(0.05,next-start);
                double frac=juce::jlimit(0.0,1.0,(t-start)/span);
                float nextX=(i+1<words.size())?wordX[i+1]:totalW;
                return wordX[i]+float(frac)*(nextX-wordX[i]); } } return totalW; }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colours::black); // black box: song words only
        if(teachText.isNotEmpty()){ g.setColour(juce::Colours::white);
            g.setFont(juce::Font(juce::FontOptions(20.0f)).boldened());
            g.drawFittedText(teachText,getLocalBounds().reduced(12),juce::Justification::centredLeft,4); return; }
        if(words.empty()) return;
        const float anchorX=140.0f, offset=ribbonOffset();
        juce::Graphics::ScopedSaveState clip(g); g.reduceClipRegion(getLocalBounds());
        for(size_t i=0;i<words.size();++i){ float x=anchorX+(wordX[i]-offset), w=wordW[i];
            if(x+w<0||x>float(getWidth())) continue;
            bool current=playPos>=words[i].start&&playPos<words[i].end; bool marked=false;
            for(auto& mk:painted) if(std::abs(mk.first-words[i].start)<0.001) marked=true;
            g.setColour(current?juce::Colours::white:marked?juce::Colour(0xffdc1923):juce::Colour(0xff9aa3ad));
            g.setFont(juce::Font(juce::FontOptions(24.0f)).boldened());
            g.drawFittedText(words[i].text,juce::Rectangle<float>(x+2,float(getHeight())/2-15,w-4,30).toNearestInt(),juce::Justification::centred,1); } }
};
class GuttaSlicerAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit GuttaSlicerAudioProcessorEditor(GuttaSlicerAudioProcessor&);
    ~GuttaSlicerAudioProcessorEditor() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    GuttaSlicerAudioProcessor& audioProcessor;
    juce::Label title, meterLabel, levelsLabel, audioModeLabel, chopLabel;
    CaptionBox captionBox;
    std::array<juce::Slider,6> knobs; // pictured: RATE REPEATS MIX LENGTH DECAY OUTPUT
    std::array<juce::Label,6> knobLabels;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> knobAtts;
    std::array<juce::TextButton,21> fxButtons;
    // FREEZE is fxButtons[9], a pictured TextButton like the other 20;
    // ButtonAttachment binds it to the freeze parameter.
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAtt;
    juce::TextButton presetButton{"AUDIO MODE"}, aButton{"A"}, bButton{"B"},
                     defaultButton{"DEFAULT"}, learnButton{"LEARN"}, classButton{"CLASS IS IN SESSION"};
    int seenWordVersion=-1, seenMarkVersion=-1, teachStep=0;
    bool freezeSync=false; // guard: attachment toggle must not re-enter FREEZE onClick
    double lastPaintPos=-1;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GuttaSlicerAudioProcessorEditor)
};
