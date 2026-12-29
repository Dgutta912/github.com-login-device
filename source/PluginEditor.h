// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
#pragma once
#include "PluginProcessor.h"
#include <array>
#include <memory>
#include <vector>
// His exact face (33044_1_zss6.jpg, embedded byte-identical) is the
// editor. NOTHING is drawn over it -- no lights, no tick, no meter
// or button or B-box alteration, knobs/meters untouched pictured.
// Controls paint NOTHING, mouse-opaque on pictured rects, wired to
// functions only. Only exception: song words inside his black box.
// Supplied code law kept: APVTS + Slider/Button attachments, display
// click-through toBack, controls toFront, partitioned pictured bounds
// (his face governs layout; FlexBox plain layout retired with the
// plain editor), zero allocations in processBlock.
struct CaptionBox : public juce::Component
{
    using HeardWord = GuttaSlicerAudioProcessor::HeardWord;
    std::vector<HeardWord> words;
    std::vector<float> wordX, wordW;
    float totalW = 0.0f;
    double playPos = -1.0;
    juce::String teachText; // only while CLASS open, else empty
    std::vector<std::pair<double,int>> painted; // marks: red on words
    std::function<void(float,bool,bool)> onPaint; // frac, erase, isDrag
    void mouseDown (const juce::MouseEvent& e) override
    { if (onPaint) onPaint (float (e.x) / float (juce::jmax (1, getWidth())),
                            e.mods.isRightButtonDown(), false); }
    void mouseDrag (const juce::MouseEvent& e) override
    { if (onPaint && ! e.mods.isRightButtonDown())
          onPaint (float (e.x) / float (juce::jmax (1, getWidth())), false, true); }
    void setWords (std::vector<HeardWord> w)
    {
        words = std::move (w);
        wordX.clear(); wordW.clear();
        juce::Font f (juce::FontOptions (27.0f)); f = f.boldened();
        float cx = 0.0f;
        for (auto& wd : words)
        {
            juce::GlyphArrangement ga;
            ga.addLineOfText (f, wd.text, 0.0f, 0.0f);
            float ww = ga.getBoundingBox (0, ga.getNumGlyphs(), true).getWidth() + 38.0f;
            wordX.push_back (cx); wordW.push_back (ww); cx += ww;
        }
        totalW = cx;
    }
    float ribbonOffset() const
    {
        if (words.empty()) return 0.0f;
        double t = playPos;
        if (! std::isfinite (t) || t < 0.0) t = words.front().start;
        if (t <= words.front().start) return wordX.front();
        for (size_t i = 0; i < words.size(); ++i)
        {
            double start = words[i].start;
            double next = (i + 1 < words.size()) ? words[i + 1].start : words[i].end;
            if (t < next || i + 1 == words.size())
            {
                double span = juce::jmax (0.05, next - start);
                double frac = juce::jlimit (0.0, 1.0, (t - start) / span);
                float nextX = (i + 1 < words.size()) ? wordX[i + 1] : totalW;
                return wordX[i] + float (frac) * (nextX - wordX[i]);
            }
        }
        return totalW;
    }
    void paint (juce::Graphics& g) override
    {
        // Transparent: his pictured black box shows through. Words
        // ONLY inside it, rolling, whole words only, current red.
        // Empty = his empty black box, nothing written in it.
        auto b = getLocalBounds().toFloat();
        float scale = b.getWidth() / 696.0f;
        if (teachText.isNotEmpty())
        {
            g.setColour (juce::Colours::white);
            g.setFont (juce::Font (juce::FontOptions (25.0f * scale)).boldened());
            g.drawFittedText (teachText, getLocalBounds().reduced (int (14 * scale)),
                              juce::Justification::centredLeft, 4);
            return;
        }
        if (words.empty()) return;
        const float anchorX = 154.0f * scale; // current word rolls here
        const float offset = ribbonOffset() * scale;
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (getLocalBounds());
        for (size_t i = 0; i < words.size(); ++i)
        {
            float x = anchorX + (wordX[i] * scale - offset);
            float w = wordW[i] * scale;
            if (x + 19.0f * scale < 0.0f || x + w - 19.0f * scale > b.getWidth())
                continue;
            bool current = playPos >= words[i].start && playPos < words[i].end;
            bool marked = false;
            for (auto& mk : painted)
                if (std::abs (mk.first - words[i].start) < 0.001) marked = true;
            g.setColour (current ? juce::Colours::white
                         : marked ? juce::Colour (0xffdc1923)
                                  : juce::Colour (0xff9aa3ad));
            g.setFont (juce::Font (juce::FontOptions (27.0f * scale)).boldened());
            g.drawFittedText (words[i].text,
                              juce::Rectangle<float> (x + 2.0f * scale,
                                  b.getCentreY() - 16.0f * scale,
                                  w - 4.0f * scale, 32.0f * scale).toNearestInt(),
                              juce::Justification::centred, 1);
        }
    }
};
// Pictured knob: paints nothing, mouse-opaque, attachment-synced.
// Knob pictured exact and untouched; drag wires the value only.
struct InvisibleSlider : public juce::Slider
{
    InvisibleSlider() : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag,
                                      juce::Slider::NoTextBox) {}
    void paint (juce::Graphics&) override {}
};
// Pictured button: paints nothing, mouse-opaque, wires function only.
struct ClickBox : public juce::Component
{
    std::function<void()> onClick;
    void paint (juce::Graphics&) override {}
    void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
};
// Pictured FREEZE: real ToggleButton + ButtonAttachment, paints nothing.
struct InvisibleToggle : public juce::ToggleButton
{
    void paintButton (juce::Graphics&, bool, bool) override {}
};
class GuttaSlicerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                        private juce::Timer
{
public:
    explicit GuttaSlicerAudioProcessorEditor (GuttaSlicerAudioProcessor&);
    ~GuttaSlicerAudioProcessorEditor() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
private:
    void timerCallback() override;
    GuttaSlicerAudioProcessor& audioProcessor;
    juce::Image face; // his plate, shown exact, never altered
    CaptionBox captionBox;
    std::array<InvisibleSlider, 6> knobs; // RATE REPEATS MIX LENGTH DECAY OUTPUT
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> knobAtts;
    InvisibleToggle freezeButton; // pictured FREEZE, ButtonAttachment
    juce::AudioProcessorValueTreeState::ButtonAttachment freezeAtt;
    std::vector<std::unique_ptr<ClickBox>> boxes;
    std::vector<juce::Rectangle<float>> boxRects; // face-space pictured rects
    int seenWordVersion = -1, seenMarkVersion = -1;
    int teachStep = 0;
    double lastPaintPos = -1.0; // drag-paint once per word
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaSlicerAudioProcessorEditor)
};
// DO NOT TOUCH
