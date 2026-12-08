#include "PluginEditor.h"

#include <cmath>

namespace
{
const juce::Colour kPanel (0xff17181c);
const juce::Colour kPanelEdge (0xff3a3b42);
const juce::Colour kGold (0xffd4af37);
const juce::Colour kGoldDim (0xff8a6d2f);
const juce::Colour kText (0xffe8e6df);
const juce::Colour kTextDim (0xff9a978c);
const juce::Colour kKnobBody (0xff24252b);
const juce::Colour kBeat (0xff8f9299);   // grey, like the poster
const juce::Colour kAccent (0xffff7847); // heat orange-red (crown jewels)

juce::String fmtDb (float v, const char* unit = " dB")
{
    if (v <= -89.0f) return "--";
    return juce::String (v, 1) + unit;
}

// Magnitude response (dB) of one RBJ biquad at frequency f - the
// editor-side twin of the processor's coefficient math, used only
// to draw the EQ curve.
double biquadResponseDb (int kind, double sr, double fc, double qOrSlope,
                         double gainDb, double f)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
    const double cw = std::cos (w0), sw = std::sin (w0);
    double b0, b1, b2, a0, a1, a2;
    if (kind == 1 || kind == 2) // shelves
    {
        const double S = qOrSlope;
        const double alpha = sw * 0.5 * std::sqrt ((A + 1.0 / A) * (1.0 / S - 1.0) + 2.0);
        const double sqA = std::sqrt (A);
        if (kind == 1)
        {
            b0 = A * ((A + 1.0) - (A - 1.0) * cw + 2.0 * sqA * alpha);
            b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw);
            b2 = A * ((A + 1.0) - (A - 1.0) * cw - 2.0 * sqA * alpha);
            a0 = (A + 1.0) + (A - 1.0) * cw + 2.0 * sqA * alpha;
            a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw);
            a2 = (A + 1.0) + (A - 1.0) * cw - 2.0 * sqA * alpha;
        }
        else
        {
            b0 = A * ((A + 1.0) + (A - 1.0) * cw + 2.0 * sqA * alpha);
            b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw);
            b2 = A * ((A + 1.0) + (A - 1.0) * cw - 2.0 * sqA * alpha);
            a0 = (A + 1.0) - (A - 1.0) * cw + 2.0 * sqA * alpha;
            a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw);
            a2 = (A + 1.0) - (A - 1.0) * cw - 2.0 * sqA * alpha;
        }
    }
    else // peaking
    {
        const double alpha = sw / (2.0 * qOrSlope);
        b0 = 1.0 + alpha * A; b1 = -2.0 * cw; b2 = 1.0 - alpha * A;
        a0 = 1.0 + alpha / A; a1 = -2.0 * cw; a2 = 1.0 - alpha / A;
    }
    const double w = 2.0 * juce::MathConstants<double>::pi * f / sr;
    const double c1 = std::cos (w), s1 = std::sin (w);
    const double c2 = std::cos (2.0 * w), s2 = std::sin (2.0 * w);
    const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
    const double dr = a0 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
    const double mag2 = (nr * nr + ni * ni) / juce::jmax (1.0e-12, dr * dr + di * di);
    return 10.0 * std::log10 (juce::jmax (1.0e-9, mag2));
}
}

//==============================================================================
FitLookAndFeel::FitLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, kText);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff101116));
    setColour (juce::Slider::textBoxOutlineColourId, kPanelEdge);
    setColour (juce::Label::textColourId, kText);
    setColour (juce::TextButton::buttonColourId, juce::Colour (0xff24252b));
    setColour (juce::TextButton::textColourOffId, kText);
    setColour (juce::ToggleButton::textColourId, kText);
    setColour (juce::ToggleButton::tickColourId, kAccent);
}

void FitLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                       float pos, float startAngle, float endAngle,
                                       juce::Slider&)
{
    const float radius = (float) juce::jmin (width, height) * 0.38f;
    const juce::Point<float> centre ((float) x + (float) width * 0.5f,
                                     (float) y + (float) height * 0.5f);
    const float angle = startAngle + pos * (endAngle - startAngle);

    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius + 7.0f, radius + 7.0f, 0.0f,
                       startAngle, angle, true);
    g.setColour (kGold);
    g.strokePath (arc, juce::PathStrokeType (3.0f));

    g.setColour (kKnobBody);
    g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
    g.setColour (kPanelEdge);
    g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.5f);

    juce::Path pointer;
    pointer.addRectangle (-2.0f, -radius, 4.0f, radius * 0.55f);
    g.setColour (kGold);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle)
                            .translated (centre.x, centre.y));
}

//==============================================================================
void CrownButton::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const int status = proc.getLearnStatus();
    juce::Colour crown = kGold;
    if (status == 1)
        crown = kGold.brighter (0.25f + 0.35f * std::abs (std::sin (pulse * 6.28318f)));
    else if (status == 2)
        crown = kGold.brighter (0.3f);

    auto crownArea = bounds.removeFromTop (bounds.getHeight() * 0.68f)
                           .reduced (bounds.getWidth() * 0.16f, 2.0f);
    const float x0 = crownArea.getX(), x1 = crownArea.getRight();
    const float yTop = crownArea.getY(), yBase = crownArea.getBottom();
    const float w = crownArea.getWidth();

    juce::Path crownPath;
    crownPath.startNewSubPath (x0, yBase);
    crownPath.lineTo (x0 + w * 0.06f, yTop + crownArea.getHeight() * 0.35f);
    crownPath.lineTo (x0 + w * 0.27f, yBase - crownArea.getHeight() * 0.42f);
    crownPath.lineTo (x0 + w * 0.50f, yTop);
    crownPath.lineTo (x0 + w * 0.73f, yBase - crownArea.getHeight() * 0.42f);
    crownPath.lineTo (x0 + w * 0.94f, yTop + crownArea.getHeight() * 0.35f);
    crownPath.lineTo (x1, yBase);
    crownPath.closeSubPath();
    g.setColour (crown);
    g.fillPath (crownPath);
    g.setColour (kGoldDim);
    g.strokePath (crownPath, juce::PathStrokeType (1.5f));

    g.setColour (kAccent);
    for (float fx : { 0.06f, 0.50f, 0.94f })
    {
        const float cx = x0 + w * fx;
        const float cy = (fx == 0.50f) ? yTop : yTop + crownArea.getHeight() * 0.35f;
        g.fillEllipse (cx - 3.0f, cy - 3.0f, 6.0f, 6.0f);
    }

    g.setColour (status == 1 ? crown : kText);
    g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    g.drawText ("LEARN", bounds, juce::Justification::centredBottom, false);
}

void CrownButton::mouseDown (const juce::MouseEvent&)
{
    if (auto* param = proc.getValueTreeState().getParameter ("learn"))
        param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
}

//==============================================================================
void SpectrumView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colour (0xff101116));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (kPanelEdge);
    g.drawRoundedRectangle (bounds, 6.0f, 1.0f);

    const auto plot = bounds.reduced (34.0f, 14.0f);
    const double sr = juce::jmax (1000.0, proc.getSampleRate());
    auto xForFreq = [&plot] (double f)
    {
        const double t = (std::log10 (f) - std::log10 (20.0))
                       / (std::log10 (20000.0) - std::log10 (20.0));
        return plot.getX() + (float) (t * (double) plot.getWidth());
    };
    // EQ gain scale: +9 dB top .. -15 dB bottom.
    auto yForGain = [&plot] (double db)
    {
        const double t = (9.0 - juce::jlimit (-15.0, 9.0, db)) / 24.0;
        return plot.getY() + (float) (t * (double) plot.getHeight());
    };
    // Level scale for the band curves: 0 dBFS top .. -66 bottom.
    auto yForLevel = [&plot] (double db)
    {
        const double t = (0.0 - juce::jlimit (-66.0, 0.0, db)) / 66.0;
        return plot.getY() + (float) (t * (double) plot.getHeight());
    };

    // Grid: 0 dB gain line + frequency ticks.
    g.setColour (kPanelEdge);
    g.drawHorizontalLine ((int) yForGain (0.0), plot.getX(), plot.getRight());
    g.setFont (juce::Font (juce::FontOptions (9.0f)));
    g.setColour (kTextDim);
    for (double f : { 20.0, 50.0, 100.0, 500.0, 1000.0, 5000.0, 10000.0, 20000.0 })
    {
        const float x = xForFreq (f);
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k"
                               : juce::String ((int) f),
                    juce::Rectangle<float> (x - 14.0f, plot.getBottom() + 1.0f, 28.0f, 10.0f),
                    juce::Justification::centred, false);
    }
    g.drawText ("+9", juce::Rectangle<float> (bounds.getX() + 4.0f, plot.getY() - 4.0f, 26.0f, 10.0f),
                juce::Justification::centredLeft, false);
    g.drawText ("-15", juce::Rectangle<float> (bounds.getX() + 4.0f, plot.getBottom() - 6.0f, 26.0f, 10.0f),
                juce::Justification::centredLeft, false);

    // Band level curves: BEAT grey, VOCAL gold - smooth polylines
    // through the four band points, dots at the centres.
    auto drawBandCurve = [&] (bool vocal)
    {
        juce::Path path;
        for (int band = 0; band < FitProcessor::numBands; ++band)
        {
            const float lvl = vocal ? proc.getVocalBandDb (band) : proc.getBeatBandDb (band);
            const auto pt = juce::Point<float> (xForFreq ((double) FitProcessor::bandCentreHz[band]),
                                                yForLevel ((double) lvl));
            if (band == 0) path.startNewSubPath (pt);
            else path.lineTo (pt);
        }
        g.setColour (vocal ? kGold : kBeat);
        g.strokePath (path, juce::PathStrokeType (2.0f));
        for (int band = 0; band < FitProcessor::numBands; ++band)
        {
            const float lvl = vocal ? proc.getVocalBandDb (band) : proc.getBeatBandDb (band);
            const float x = xForFreq ((double) FitProcessor::bandCentreHz[band]);
            const float y = yForLevel ((double) lvl);
            g.fillEllipse (x - 3.0f, y - 3.0f, 6.0f, 6.0f);
        }
    };
    drawBandCurve (false);
    drawBandCurve (true);

    // The EQ curve itself: combined response of the four biquads at
    // the current effective (FIT-scaled) gains.
    auto& apvts = proc.getValueTreeState();
    const float fitFrac = apvts.getRawParameterValue ("fit")->load() * 0.01f;
    const float gains[4] = {
        apvts.getRawParameterValue ("low")->load() * fitFrac,
        apvts.getRawParameterValue ("lowmid")->load() * fitFrac,
        apvts.getRawParameterValue ("presence")->load() * fitFrac,
        apvts.getRawParameterValue ("air")->load() * fitFrac
    };
    juce::Path eqPath;
    const int steps = 96;
    for (int i = 0; i <= steps; ++i)
    {
        const double f = 20.0 * std::pow (1000.0, (double) i / (double) steps);
        double db = biquadResponseDb (1, sr, 120.0, 0.9, (double) gains[0], f)
                  + biquadResponseDb (0, sr, 400.0, 0.9, (double) gains[1], f)
                  + biquadResponseDb (0, sr, 3000.0, 0.9, (double) gains[2], f)
                  + biquadResponseDb (2, sr, 9000.0, 0.9, (double) gains[3], f);
        if (! std::isfinite (db)) db = 0.0; // never draw a 0/0 notch
        const auto pt = juce::Point<float> (xForFreq (f), yForGain (db));
        if (i == 0) eqPath.startNewSubPath (pt); else eqPath.lineTo (pt);
    }
    g.setColour (kText);
    g.strokePath (eqPath, juce::PathStrokeType (2.0f));

    // Legend.
    g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    g.setColour (kBeat);
    g.drawText ("BEAT", plot.getX() + 6.0f, plot.getY() + 4.0f, 44.0f, 12.0f,
                juce::Justification::centredLeft, false);
    g.setColour (kGold);
    g.drawText ("VOCAL", plot.getX() + 54.0f, plot.getY() + 4.0f, 48.0f, 12.0f,
                juce::Justification::centredLeft, false);
    g.setColour (kText);
    g.drawText ("EQ", plot.getX() + 106.0f, plot.getY() + 4.0f, 30.0f, 12.0f,
                juce::Justification::centredLeft, false);
}

//==============================================================================
void PresetBox::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colour (0xff101116));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (kGoldDim);
    g.drawRoundedRectangle (bounds, 6.0f, 1.5f);

    g.setColour (kTextDim);
    g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    g.drawText ("<   PRESET   >", bounds.removeFromTop (16.0f),
                juce::Justification::centred, false);
    g.setColour (kGold);
    g.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    g.drawText (FitProcessor::presetName (proc.getCurrentPreset()),
                bounds, juce::Justification::centred, false);
}

void PresetBox::mouseDown (const juce::MouseEvent& e)
{
    const int current = proc.getCurrentPreset();
    const int n = FitProcessor::numPresets;
    if (e.position.x < (float) getWidth() / 3.0f)
        proc.applyPreset ((current + n - 1) % n);
    else
        proc.applyPreset ((current + 1) % n);
    repaint();
}

//==============================================================================
FitContent::FitContent (FitProcessor& p)
    : proc (p), crownButton (p), presetBox (p), spectrum (p)
{
    setLookAndFeel (&lookAndFeel);

    titleLabel.setText ("GUTTA FIT", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
    titleLabel.setColour (juce::Label::textColourId, kGold);
    addAndMakeVisible (titleLabel);

    subLabel.setText ("AUTO EQ - 2-TRACK BEAT BUS", juce::dontSendNotification);
    subLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    subLabel.setColour (juce::Label::textColourId, kTextDim);
    addAndMakeVisible (subLabel);

    statusLabel.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    statusLabel.setColour (juce::Label::textColourId, kGold);
    statusLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (statusLabel);

    hintLabel.setText ("FEED THE VOCAL TO THE SIDECHAIN - FIT CARVES THE BEAT, NEVER THE VOICE",
                       juce::dontSendNotification);
    hintLabel.setFont (juce::Font (juce::FontOptions (10.0f)));
    hintLabel.setColour (juce::Label::textColourId, kTextDim);
    addAndMakeVisible (hintLabel);

    addAndMakeVisible (crownButton);
    addAndMakeVisible (presetBox);
    addAndMakeVisible (spectrum);

    auto setupKnob = [this] (juce::Slider& s, juce::Label& l, const char* name)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 20);
        addAndMakeVisible (s);
        l.setText (name, juce::dontSendNotification);
        l.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        l.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (l);
    };
    setupKnob (lowSlider, lowLabel, "LOW");
    setupKnob (lowmidSlider, lowmidLabel, "LOW MID");
    setupKnob (presenceSlider, presenceLabel, "PRESENCE");
    setupKnob (airSlider, airLabel, "AIR");
    setupKnob (fitSlider, fitLabel, "FIT");

    for (auto* l : { &beatLabel, &vocalLabel, &outLabel, &trimLabel })
    {
        l->setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        l->setJustificationType (juce::Justification::centred);
        addAndMakeVisible (*l);
    }
    // The face paints complete from the first frame (blueprint
    // section 14): honest placeholders until the first measurement.
    beatLabel.setText ("BEAT -- dB", juce::dontSendNotification);
    vocalLabel.setText ("VOCAL -- dB", juce::dontSendNotification);
    outLabel.setText ("OUT -- dB", juce::dontSendNotification);
    trimLabel.setText ("TRIM -- dB", juce::dontSendNotification);
    statusLabel.setText ("READY", juce::dontSendNotification);
    beatLabel.setColour (juce::Label::textColourId, kBeat);
    vocalLabel.setColour (juce::Label::textColourId, kGold);
    trimLabel.setColour (juce::Label::textColourId, kGold);

    abButton.setButtonText ("A-B: A");
    abButton.onClick = [this]
    {
        proc.toggleAB();
        abButton.setButtonText (proc.isShowingB() ? "A-B: B" : "A-B: A");
    };
    addAndMakeVisible (abButton);

    bypassButton.setButtonText ("BYPASS");
    addAndMakeVisible (bypassButton);

    auto& apvts = proc.getValueTreeState();
    lowAttachment = std::make_unique<SliderAttachment> (apvts, "low", lowSlider);
    lowmidAttachment = std::make_unique<SliderAttachment> (apvts, "lowmid", lowmidSlider);
    presenceAttachment = std::make_unique<SliderAttachment> (apvts, "presence", presenceSlider);
    airAttachment = std::make_unique<SliderAttachment> (apvts, "air", airSlider);
    fitAttachment = std::make_unique<SliderAttachment> (apvts, "fit", fitSlider);
    bypassAttachment = std::make_unique<ButtonAttachment> (apvts, "bypass", bypassButton);

    startTimerHz (20);
}

FitContent::~FitContent()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

juce::Rectangle<int> FitContent::scaled (juce::Rectangle<int> r) const noexcept
{
    const float s = scale();
    return { juce::roundToInt ((float) r.getX() * s),
             juce::roundToInt ((float) r.getY() * s),
             juce::roundToInt ((float) r.getWidth() * s),
             juce::roundToInt ((float) r.getHeight() * s) };
}

void FitContent::resized()
{
    titleLabel.setBounds (scaled ({ 24, 12, 420, 30 }));
    subLabel.setBounds (scaled ({ 24, 44, 420, 16 }));
    crownButton.setBounds (scaled ({ 836, 8, 100, 72 }));
    statusLabel.setBounds (scaled ({ 536, 84, 400, 16 }));

    spectrum.setBounds (scaled ({ 24, 106, 912, 226 }));

    beatLabel.setBounds (scaled ({ 24, 340, 220, 18 }));
    vocalLabel.setBounds (scaled ({ 264, 340, 220, 18 }));
    outLabel.setBounds (scaled ({ 504, 340, 200, 18 }));
    trimLabel.setBounds (scaled ({ 724, 340, 212, 18 }));

    juce::Slider* knobs[5] = { &lowSlider, &lowmidSlider, &presenceSlider, &airSlider, &fitSlider };
    juce::Label* labels[5] = { &lowLabel, &lowmidLabel, &presenceLabel, &airLabel, &fitLabel };
    for (int i = 0; i < 5; ++i)
    {
        const int x = 24 + i * 182;
        labels[i]->setBounds (scaled ({ x, 370, 176, 18 }));
        knobs[i]->setBounds (scaled ({ x, 390, 176, 142 }));
    }

    hintLabel.setBounds (scaled ({ 24, 552, 300, 34 }));
    presetBox.setBounds (scaled ({ 330, 540, 300, 52 }));
    abButton.setBounds (scaled ({ 658, 544, 100, 44 }));
    bypassButton.setBounds (scaled ({ 786, 544, 150, 44 }));
}

void FitContent::paint (juce::Graphics& g)
{
    g.fillAll (kPanel);
    g.setColour (kGoldDim);
    g.drawRect (getLocalBounds().reduced (1), 2);
    g.setColour (kPanelEdge);
    const float s = scale();
    g.drawHorizontalLine (juce::roundToInt (366.0f * s), 16.0f * s, (float) getWidth() - 16.0f * s);
    g.drawHorizontalLine (juce::roundToInt (536.0f * s), 16.0f * s, (float) getWidth() - 16.0f * s);
}

void FitContent::timerCallback()
{
    ++tick;
    crownButton.setPulsePhase ((float) tick / 20.0f);
    crownButton.repaint();
    spectrum.repaint();

    beatLabel.setText ("BEAT " + fmtDb (proc.getBeatLevelDb()), juce::dontSendNotification);
    vocalLabel.setText ("VOCAL " + fmtDb (proc.getVocalLevelDb()), juce::dontSendNotification);
    outLabel.setText ("OUT " + fmtDb (proc.getOutputLevelDb()), juce::dontSendNotification);
    const float fitFrac = proc.getValueTreeState().getRawParameterValue ("fit")->load() * 0.01f;
    const float trim = proc.getValueTreeState().getRawParameterValue ("trim")->load() * fitFrac;
    trimLabel.setText ("TRIM " + fmtDb (trim), juce::dontSendNotification);

    const int status = proc.getLearnStatus();
    if (status != lastLearnStatus)
    {
        lastLearnStatus = status;
        juce::String text = "READY";
        if (status == 1) text = "LEARNING...";
        else if (status == 2) text = "READY - LEARNED! FINISHED";
        else if (status == 3)
            text = proc.getLearnAbortReason() == 2 ? "LEARN - NO BEAT HEARD"
                                                   : "LEARN - NO VOCAL HEARD";
        statusLabel.setText (text, juce::dontSendNotification);
    }
    if (proc.consumeLearnAutoFinalized())
        statusLabel.setText ("READY - LEARNED! FINISHED", juce::dontSendNotification);

    const int preset = proc.getCurrentPreset();
    if (preset != lastPreset)
    {
        lastPreset = preset;
        presetBox.repaint();
    }
    const bool showingB = proc.isShowingB();
    if (showingB != lastShowingB)
    {
        lastShowingB = showingB;
        abButton.setButtonText (showingB ? "A-B: B" : "A-B: A");
    }
}

//==============================================================================
FitEditor::FitEditor (FitProcessor& p)
    : AudioProcessorEditor (p), content (p)
{
    addAndMakeVisible (content);
    setResizable (true, true);
    // Design size 960x600 fits a 1280x800 screen with DAW chrome to
    // spare; resize range 640x400 .. 1200x750 at a fixed aspect.
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio (960.0 / 600.0);
        c->setSizeLimits (640, 400, 1200, 750);
    }
    setSize (960, 600);
}

void FitEditor::resized()
{
    content.setBounds (getLocalBounds());
}
