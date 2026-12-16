#include "PluginEditor.h"
#include <cmath>

static const juce::Colour bg { 0xff12060a }, panel { 0xff1e0a10 }, red { 0xffe01e2b },
    gold { 0xfff2b33d }, cream { 0xfffff3d6 }, dim { 0xffb8a58a }, green { 0xff35d461 };

struct PreciseLook : juce::LookAndFeel_V4
{
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h,
                           float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider& sl) override
    {
        auto track = juce::Rectangle<float> ((float) x, (float) y + h * 0.5f - 2.0f, (float) w, 4.0f);
        g.setColour (juce::Colour (0xff000000)); g.fillRoundedRectangle (track, 2.0f);
        g.setColour (red.withAlpha (0.75f)); g.fillRoundedRectangle (track.withWidth (pos - (float) x), 2.0f);
        float zx = (float) x + (float) w * (float) sl.valueToProportionOfLength (0.0);
        g.setColour (dim); g.fillRect (zx - 1.0f, track.getY() - 5.0f, 2.0f, 14.0f);
        auto handle = juce::Rectangle<float> (pos - 5.0f, (float) y + 3.0f, 10.0f, (float) h - 6.0f);
        g.setColour (juce::Colour (0xff2a2a30)); g.fillRoundedRectangle (handle, 3.0f);
        g.setColour (gold); g.drawRoundedRectangle (handle, 3.0f, 1.8f);
        g.setColour (cream); g.fillRect (pos - 1.0f, handle.getY() + 3.0f, 2.0f, handle.getHeight() - 6.0f);
    }
};

GuttaPreciseCutEditor::GuttaPreciseCutEditor (GuttaPreciseCutProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (new PreciseLook());
    for (int b = 0; b < GuttaPreciseCutProcessor::NumBands; ++b)
    {
        knobs[b].setSliderStyle (juce::Slider::LinearHorizontal);
        knobs[b].setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
        knobs[b].setColour (juce::Slider::textBoxTextColourId, gold);
        knobs[b].setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (knobs[b]);
        att[b] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            proc.apvts, GuttaPreciseCutProcessor::bandId (b), knobs[b]);
    }
    for (auto* s : { &breathe, &output })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
        s->setColour (juce::Slider::textBoxTextColourId, gold);
        s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (*s);
    }
    attBreathe = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "breathe", breathe);
    attOutput  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "output", output);
    for (int i = 0; i < GuttaPreciseCutProcessor::numPresets; ++i) presetBox.addItem (GuttaPreciseCutProcessor::presetName (i), i + 1);
    presetBox.setColour (juce::ComboBox::backgroundColourId, panel);
    presetBox.setColour (juce::ComboBox::textColourId, gold);
    presetBox.setColour (juce::ComboBox::outlineColourId, gold);
    presetBox.setSelectedId ((int) proc.apvts.getRawParameterValue ("preset")->load() + 1, juce::dontSendNotification);
    presetBox.onChange = [this] { proc.applyPreset (presetBox.getSelectedId() - 1); };
    addAndMakeVisible (presetBox);
    auto styleBtn = [this] (juce::TextButton& btn)
    {
        btn.setColour (juce::TextButton::buttonColourId, panel);
        btn.setColour (juce::TextButton::textColourOffId, cream);
        addAndMakeVisible (btn);
    };
    styleBtn (aBtn); styleBtn (bBtn); styleBtn (learnBtn);
    aBtn.onClick = [this] { if (auto* par = proc.apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f); repaint(); };
    bBtn.onClick = [this] { if (auto* par = proc.apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f); repaint(); };
    learnBtn.onClick = [this]
    {
        if (auto* par = proc.apvts.getParameter ("learn")) par->setValueNotifyingHost (1.0f);
        proc.startLearn(); repaint();
    };
    setResizable (true, true);
    setResizeLimits (720, 450, 1200, 750);
    setSize (960, 600); // right-sized on his 1280x800, no dragging owed
    startTimerHz (15);
}

void GuttaPreciseCutEditor::timerCallback()
{
    repaint (curveArea); repaint (teacherArea); repaint (titleArea);
}

void GuttaPreciseCutEditor::resized()
{
    auto r = getLocalBounds().reduced (16);
    titleArea = r.removeFromTop (54);
    auto top = r.removeFromTop (40);
    presetBox.setBounds (top.removeFromLeft (230).reduced (2));
    aBtn.setBounds (top.removeFromLeft (52).reduced (2));
    bBtn.setBounds (top.removeFromLeft (52).reduced (2));
    learnBtn.setBounds (top.removeFromRight (150).reduced (2));
    curveArea = r.removeFromTop ((int) (r.getHeight() * 0.34f)).reduced (4);
    teacherArea = r.removeFromBottom (34);
    auto rows = r.reduced (4); int rh = rows.getHeight() / 3;
    auto placeRow = [&] (juce::Slider** sl, int count) { auto row = rows.removeFromTop (rh); int cw = row.getWidth() / count;
        for (int i = 0; i < count; ++i) sl[i]->setBounds (row.removeFromLeft (cw).reduced (64, 10)); };
    juce::Slider* row1[] = { &knobs[0], &knobs[1], &knobs[2] };
    juce::Slider* row2[] = { &knobs[3], &knobs[4], &knobs[5], &knobs[6] };
    juce::Slider* row3[] = { &breathe, &output };
    placeRow (row1, 3); placeRow (row2, 4); placeRow (row3, 2);
}

void GuttaPreciseCutEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (gold); g.drawRect (getLocalBounds().reduced (6), 2);
    // Final Boss family face; teacher box, no pro standards shown
    g.setColour (gold); g.setFont (juce::Font (30.0f, juce::Font::bold));
    g.drawText ("GUTTA", titleArea.withWidth (150), juce::Justification::centredLeft);
    g.setColour (red);
    g.drawText ("PRECISE CUT", titleArea.withTrimmedLeft (150).withWidth (230), juce::Justification::centredLeft);
    g.setColour (dim); g.setFont (13.0f);
    g.drawText ("simple learning EQ - cut first, then delicious  v1.0.0",
                titleArea.withTrimmedLeft (390), juce::Justification::centredLeft);
    // LEARN state on the button
    int ls = proc.learnState.load();
    learnBtn.setButtonText (ls == 1 ? "LEARNING " + juce::String ((int) (proc.learnProgress.load() * 100)) + "%"
                          : ls == 2 ? "LEARNED" : "LEARN");
    learnBtn.setColour (juce::TextButton::buttonColourId, ls == 2 ? green.darker() : ls == 1 ? gold.darker() : red.darker());
    bool carved = proc.apvts.getRawParameterValue ("ab")->load() > 0.5f;
    aBtn.setColour (juce::TextButton::buttonColourId, carved ? panel : red.darker());
    bBtn.setColour (juce::TextButton::buttonColourId, carved ? green.darker() : panel);
    // Curve window: filled waterfall, truthful band levels + knob gains
    auto ca = curveArea.toFloat();
    const int nb = GuttaPreciseCutProcessor::NumBands;
    g.setColour (panel); g.fillRoundedRectangle (ca, 8.0f);
    for (float dx = ca.getX() + 14.0f; dx < ca.getRight() - 8.0f; dx += 22.0f)
        for (float dy = ca.getY() + 12.0f; dy < ca.getBottom() - 20.0f; dy += 18.0f)
        {
            float t = (dx - ca.getX()) / ca.getWidth(); float lvl = 0;
            for (int b = 0; b < nb; ++b) { float bt = std::log10 (GuttaPreciseCutProcessor::bandFreq (b) / 40.0f) / std::log10 (16000.0f / 40.0f);
                float w = std::exp (-std::pow ((t - bt) * 4.5f, 2.0f));
                lvl = juce::jmax (lvl, w * juce::jlimit (0.0f, 1.0f, (proc.bandLevelDb[b].load() + 50.0f) / 44.0f)); }
            bool lit = (1.0f - (dy - ca.getY()) / ca.getHeight()) < lvl * 0.85f;
            int col = ((int) ((dx - ca.getX()) / 22.0f) + (int) ((dy - ca.getY()) / 18.0f)) % 3;
            g.setColour (lit ? (col == 0 ? red : col == 1 ? gold : cream).withAlpha (0.85f) : juce::Colour (0xff000000).withAlpha (0.55f));
            g.fillEllipse (dx - 3.0f, dy - 3.0f, 6.0f, 6.0f);
        }
    g.setColour (gold); g.drawRoundedRectangle (ca, 8.0f, 1.5f);
    float midY = ca.getCentreY();
    g.setColour (dim.withAlpha (0.5f)); g.drawHorizontalLine ((int) midY, ca.getX(), ca.getRight());
    juce::Path curve;
    for (int i = 0; i <= 60; ++i)
    {
        float t = i / 60.0f;
        float gain = 0, wsum = 0;
        for (int b = 0; b < nb; ++b)
        {
            float bt = std::log10 (GuttaPreciseCutProcessor::bandFreq (b) / 40.0f) / std::log10 (16000.0f / 40.0f);
            float w = std::exp (-std::pow ((t - bt) * 4.5f, 2.0f));
            gain += w * (proc.apvts.getRawParameterValue (GuttaPreciseCutProcessor::bandId (b))->load()
                         + proc.dynCutDb[b].load());
            wsum += w;
        }
        gain /= juce::jmax (0.001f, wsum);
        float x = ca.getX() + t * ca.getWidth();
        float y = midY - gain * ca.getHeight() * 0.055f;
        if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
    }
    juce::Path fill = curve;
    fill.lineTo (ca.getRight(), ca.getBottom()); fill.lineTo (ca.getX(), ca.getBottom()); fill.closeSubPath();
    g.setColour (red.withAlpha (0.35f)); g.fillPath (fill);
    g.setColour (gold); g.strokePath (curve, juce::PathStrokeType (2.5f));
    // Band level bars + sidechain lights
    g.setFont (11.0f);
    float lastLabelX = -100.0f;
    static const int labelOrder[] = { 4, 3, 0, 1, 5, 2, 6 };
    for (int li = 0; li < nb; ++li)
    {
        int b = labelOrder[li];
        float bt = std::log10 (GuttaPreciseCutProcessor::bandFreq (b) / 40.0f) / std::log10 (16000.0f / 40.0f);
        float x = juce::jmax (ca.getX() + bt * ca.getWidth(), lastLabelX + 72.0f);
        lastLabelX = x;
        g.setColour (cream);
        g.drawText (GuttaPreciseCutProcessor::bandName (b),
                    juce::Rectangle<float> (x - 34, ca.getBottom() - 16, 68, 14), juce::Justification::centred);
    }
    auto scText = [this] (const char* name, float db)
    { return juce::String (name) + (db > -45.0f ? " LIVE" : " -"); };
    g.setColour (proc.sc1LevelDb.load() > -45.0f ? green : dim);
    g.drawText (scText ("SC1 VOCAL", proc.sc1LevelDb.load()), ca.reduced (10).removeFromTop (16), juce::Justification::topLeft);
    g.setColour (proc.sc2LevelDb.load() > -45.0f ? green : dim);
    g.drawText (scText ("SC2 KICK", proc.sc2LevelDb.load()), ca.reduced (10).removeFromTop (16), juce::Justification::topRight);
    // Knob labels + little down/up words
    static const char* sub[] = {"mud out","box out","harsh out","warm up","hit up","words up","shine up"};
    g.setFont (juce::Font (14.0f, juce::Font::bold));
    for (int b = 0; b < nb; ++b)
    {
        auto kb = knobs[b].getBounds();
        g.setColour (b < 3 ? red : gold);
        g.drawText (GuttaPreciseCutProcessor::bandName (b), juce::Rectangle<int> (kb.getX() - 62, kb.getY(), 60, 18), juce::Justification::centredRight);
        g.setColour (dim); g.setFont (11.0f);
        g.drawText (sub[b], juce::Rectangle<int> (kb.getX() - 62, kb.getY() + 18, 60, 13), juce::Justification::centredRight);
        g.setFont (juce::Font (14.0f, juce::Font::bold));
    }
    for (auto* s : { &breathe, &output })
    {
        auto kb = s->getBounds();
        g.setColour (gold);
        g.drawText (s == &breathe ? "BREATHE" : "OUTPUT", juce::Rectangle<int> (kb.getX() - 62, kb.getY(), 60, 18), juce::Justification::centredRight);
        g.setColour (dim); g.setFont (11.0f);
        g.drawText (s == &breathe ? "dynamics" : "trim", juce::Rectangle<int> (kb.getX() - 62, kb.getY() + 18, 60, 13), juce::Justification::centredRight);
        g.setFont (juce::Font (14.0f, juce::Font::bold));
    }
    // Teacher line
    g.setColour (panel); g.fillRoundedRectangle (teacherArea.toFloat(), 6.0f);
    g.setColour (cream); g.setFont (14.0f);
    g.drawText (proc.teacherLine(), teacherArea.reduced (10, 0), juce::Justification::centredLeft, true);
}
