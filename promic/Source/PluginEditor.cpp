#include "PluginEditor.h"

// Set paint to match the bundle: body #222428 family, panel #14161A,
// red #E01E2B, gold #F2B33D. One knob. LEARN red -> orange -> green.
static const juce::Colour kBody{0xff222428}, kPanel{0xff14161a},
    kBorder{0xff33383e}, kRed{0xffe01e2b}, kGold{0xfff2b33d},
    kText{0xffe8e9eb}, kMuted{0xff9aa0a8}, kGreen{0xff2ecc71}, kOrange{0xfff39c12};

ProMicEditor::ProMicEditor(ProMicProcessor& p) : AudioProcessorEditor(p), proc(p) {
    setSize(520, 640);
    setResizable(true, true);
    setResizeLimits(420, 520, 900, 1100);
    knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    knob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 90, 26);
    knob.setColour(juce::Slider::rotarySliderFillColourId, kRed);
    knob.setColour(juce::Slider::thumbColourId, kGold);
    knob.setColour(juce::Slider::textBoxTextColourId, kText);
    addAndMakeVisible(knob);
    knobAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        proc.apvts, "pro", knob);
    for (auto* b : {&learnBtn, &zeroBtn, &abBtn}) {
        b->setColour(juce::TextButton::textColourOffId, kText);
        addAndMakeVisible(b);
    }
    learnBtn.onClick = [this] { proc.armLearn(); };
    zeroBtn.onClick = [this] { proc.zeroAll(); };
    abBtn.setClickingTogglesState(true);
    abBtn.setToggleState(true, juce::dontSendNotification);
    abBtn.onClick = [this] {
        bool b = abBtn.getToggleState();
        abBtn.setButtonText(b ? "B" : "A");
        if (auto* par = proc.apvts.getParameter("ab"))
            par->setValueNotifyingHost(b ? 1.0f : 0.0f);
    };
    startTimerHz(12);
}

void ProMicEditor::resized() {
    auto r = getLocalBounds().reduced(24);
    r.removeFromTop(64);                       // title
    knob.setBounds(r.removeFromTop(280).withSizeKeepingCentre(260, 280));
    auto row = r.removeFromTop(56);
    learnBtn.setBounds(row.removeFromLeft(row.getWidth() * 2 / 4).reduced(4));
    zeroBtn.setBounds(row.removeFromLeft(row.getWidth() / 2).reduced(4));
    abBtn.setBounds(row.reduced(4));
}

void ProMicEditor::paint(juce::Graphics& g) {
    g.fillAll(kBody);
    auto r = getLocalBounds().reduced(14);
    g.setColour(kPanel);
    g.fillRoundedRectangle(r.toFloat(), 12.0f);
    g.setColour(kBorder);
    g.drawRoundedRectangle(r.toFloat(), 12.0f, 1.5f);

    g.setColour(kGold);
    g.setFont(juce::Font(30.0f, juce::Font::bold));
    g.drawText("GUTTA PRO MIC", r.removeFromTop(44), juce::Justification::centred);
    g.setColour(kMuted);
    g.setFont(14.0f);
    g.drawText("One knob. LEARN your voice. Sound pro at home.",
               r.removeFromTop(22), juce::Justification::centred);

    int state = proc.learnState.load();
    juce::Colour lc = state == 3 ? kGreen : (state == 0 ? kRed : kOrange);
    learnBtn.setColour(juce::TextButton::buttonColourId, lc);
    learnBtn.setButtonText(state == 3 ? "LEARNED"
        : state == 2 ? "LEARNING " + juce::String(int(proc.learnProgress.load() * 100)) + "%"
        : state == 1 ? "PRESS PLAY + SING" : "LEARN");

    auto c = proc.correction();
    auto box = getLocalBounds().reduced(38);
    box.removeFromTop(430);
    g.setColour(kText);
    g.setFont(15.0f);
    auto line = [&](const juce::String& s) {
        g.drawText(s, box.removeFromTop(22), juce::Justification::centredLeft);
    };
    if (!c.learned) {
        line("1. Press LEARN, then play / sing your take.");
        line("2. It listens to your mic + room for ~10 seconds of voice.");
        line("3. Turn PRO up: cleaner lows, forward voice, open air.");
    } else {
        auto db = [](float v) { return (v >= 0 ? "+" : "") + juce::String(v, 1); };
        line("1. Mud " + db(c.mudDb) + " / Box " + db(c.boxDb) + " — room build-up cut, voice clears.");
        line("2. Presence " + db(c.presenceDb) + " — voice steps forward in the beat.");
        line("3. Air " + db(c.airDb) + " — open top, that expensive sheen.");
        line("4. De-ess " + db(c.deEssDb) + " — harsh S sounds tamed, not dulled.");
        line("5. Level held at " + juce::String(c.compThreshDb, 0) + " — steady, pro, any song.");
    }
}
