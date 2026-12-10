#pragma once

#include "PluginProcessor.h"

//==============================================================================
/** Dressed controls for Gutta Golden Ears. STANDARDS FIX
    (2026-12-09): the baked face IS the approved design image -
    there is no other face. Every live control sits over its own
    picture in that design (poster-face method, as on the dressed
    Twin Clip): the five jeweled knobs, the spectrum window, the
    trainer display and gold plaques, the score bar, the preset
    plaque, the A-B plate, the BYPASS plaque and the crown. Real
    controls all - a painted plaque that only looks like a
    control is a lie (Twin Clip round-4 law). */
class GoldenLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    GoldenLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox&) override;
    // The resize grip stays draggable but paints nothing -
    // FIT round 3 caught the stock grip striping a poster's
    // corner; the same law applies here (fix round D).
    void drawCornerResizer (juce::Graphics&, int, int, bool, bool) override {}
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area,
                            bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                            bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText,
                            const juce::Drawable* icon, const juce::Colour* textColour) override;
    juce::Font getPopupMenuFont() override;
};

//==============================================================================
/** The crown LEARN button: a REAL transparent hit area over the
    design's baked crown. It never paints over the crown art -
    idle it paints nothing; while learning it breathes a gold
    halo around the crown; once LEARN has landed the halo turns
    red (family colour law: gold while learning, the finished
    state announced by colour + the status line). */
class CrownButton final : public juce::Component
{
public:
    explicit CrownButton (GoldenEarsProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    GoldenEarsProcessor& proc;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrownButton)
};

/** FET / OPTO selector: a real control seated exactly over the
    design's printed FET | OPTO segmented toggle under COMP. */
class ModePlate final : public juce::Component
{
public:
    explicit ModePlate (GoldenEarsProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    GoldenEarsProcessor& proc;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModePlate)
};

/** Gain reduction bar - reads the processor's truthful GR.
    Lives in the reserved bottom band of the spectrum window
    (the window is a live display; the meter is part of it). */
class GrMeter final : public juce::Component
{
public:
    explicit GrMeter (GoldenEarsProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
private:
    GoldenEarsProcessor& proc;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GrMeter)
};

/** The spectrum + EQ graph: paints inside the design's spectrum
    window only - an opaque dark pane over the design's printed
    glow art, then the live filled spectrum shape (Pocket
    standard, never a thin wavy line) under one smooth gold EQ
    curve computed from the same biquads the audio runs through
    (with the EQ face knob's scale applied, so the drawn curve
    is the heard curve). The bottom band is reserved for the
    GR meter. */
class GraphView final : public juce::Component
{
public:
    explicit GraphView (GoldenEarsProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
private:
    GoldenEarsProcessor& proc;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GraphView)
};

/** A-B COMPARE: a real control over the design's A-B switch
    plate. The inactive half paints nothing (the design's own
    letter shows); the active half fills gold and draws its
    letter dark, exactly like the design's lit A. */
class ABPlate final : public juce::Component
{
public:
    explicit ABPlate (GoldenEarsProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    GoldenEarsProcessor& proc;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ABPlate)
};

/** BYPASS: a real control over the design's BYPASS plaque.
    Off it paints nothing (the design's plaque shows, red dot
    and all). On it lays a red state over the plaque so the
    bypassed state can never be missed. */
class BypassPlate final : public juce::Component
{
public:
    explicit BypassPlate (GoldenEarsProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool isOn() const;
private:
    GoldenEarsProcessor& proc;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BypassPlate)
};

/** Gold plaque button. In transparent dress (the poster-face
    way) it paints nothing but its highlight state - the
    design's own plaque and lettering show through - and works
    as the real control over its picture: used for the trainer
    display (press to start a round) and COMPARE A / B. */
class PlaqueButton final : public juce::Component
{
public:
    PlaqueButton (juce::String text, std::function<void()> onClick)
        : label (std::move (text)), click (std::move (onClick)) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { if (click) click(); repaint(); }
    void setText (const juce::String& t) { label = t; repaint(); }
    void setClick (std::function<void()> f) { click = std::move (f); }
    void setHighlighted (bool h) { highlighted = h; repaint(); }
    void setEnabled2 (bool e) { enabledFlag = e; repaint(); }
    void setTransparentDress (bool t) { transparentDress = t; repaint(); }
private:
    juce::String label;
    std::function<void()> click;
    bool highlighted = false;
    bool enabledFlag = true;
    bool transparentDress = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlaqueButton)
};

/** One Frequency Hunt answer button: a real transparent control
    over the design's gold answer plaque (250 / 1k / 4k / 8k -
    the lettering is the design's own). It outlines itself while
    a round is live and lays the verdict colour over the plaque
    the moment the guess lands. */
class AnswerButton final : public juce::Component
{
public:
    AnswerButton (GoldenEarsProcessor& p, int bandIndex);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    GoldenEarsProcessor& proc;
    int band;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AnswerButton)
};

//==============================================================================
class GoldenEarsContent final : public juce::Component, private juce::Timer
{
public:
    explicit GoldenEarsContent (GoldenEarsProcessor&);
    ~GoldenEarsContent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void timerCallback() override; // public: the harness pumps it directly

    static constexpr int designW = 960;
    static constexpr int designH = 640;

private:
    float scale() const noexcept { return (float) getWidth() / (float) designW; }
    juce::Rectangle<int> ds (int x, int y, int w, int h) const noexcept
    {
        const float s = scale();
        return { juce::roundToInt (x * s), juce::roundToInt (y * s),
                 juce::roundToInt (w * s), juce::roundToInt (h * s) };
    }
    void setParam01 (const char* id, float v01);

    GoldenEarsProcessor& proc;
    GoldenLookAndFeel laf;
    juce::Image faceImage;

    // The design's five face knobs. EQ is the design's single
    // EQ knob (the balance scale); OUTPUT is not a face control
    // - it lives inside LEARN + the strip, as the design intends.
    juce::Slider eqKnob, compKnob, satKnob, clipKnob, airKnob;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SliderAttachment> eqAtt, compAtt, satAtt, clipAtt, airAtt;

    CrownButton crown { proc };
    ModePlate modePlate { proc };
    GrMeter grMeter { proc };
    GraphView graph { proc };
    ABPlate abPlate { proc };
    BypassPlate bypassPlate { proc };

    PlaqueButton startButton { "", nullptr };   // over the trainer display: press to start a round
    PlaqueButton listenA { "", nullptr };       // over the design's COMPARE A plaque
    PlaqueButton listenB { "", nullptr };       // over the design's COMPARE B plaque
    AnswerButton answer0 { proc, 0 };
    AnswerButton answer1 { proc, 1 };
    AnswerButton answer2 { proc, 2 };
    AnswerButton answer3 { proc, 3 };

    juce::ComboBox presetBox;

    juce::Label eqVal, compVal, satVal, clipVal, airVal;
    juce::Label statusLabel, inLabel, outLabel, grNumLabel;
    juce::Label questionLabel, feedbackLabel;
    juce::Label scoreLabel, xpLabel, rankLabel;

    // LEARN stall watch (fix round C): LEARN's own clock only
    // advances inside processBlock, so a host that stops
    // feeding blocks mid-listen (transport stopped, editor
    // left open) would hang on LISTENING forever. The editor
    // watches its wall clock: if the processor's elapsed
    // listen time has not advanced for this long, the headline
    // tells the truth and the processor is asked to settle
    // into the no-signal end state.
    static constexpr double learnStallMs = 10000.0;
    float lastLearnElapsedSeen = -1.0f;
    double learnAdvanceWallMs = -1.0;
    bool learnStalledOut = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GoldenEarsContent)
};

//==============================================================================
class GoldenEarsEditor final : public juce::AudioProcessorEditor
{
public:
    explicit GoldenEarsEditor (GoldenEarsProcessor&);
    ~GoldenEarsEditor() override;
    void resized() override;
private:
    GoldenLookAndFeel editorLaf; // styles the corner grip (paints nothing)
    GoldenEarsContent content;
    juce::ComponentBoundsConstrainer constrainer;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GoldenEarsEditor)
};
