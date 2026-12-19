#pragma once
#include "PluginProcessor.h"
#include <array>
#include <cmath>
#include <memory>

//==============================================================================
// GUTTA MIXTAPE (formerly Heat Clip) (Gutta, 2026-12-10:
// "This is how I want it no more excuses" / "Mixtape is the heat
// clip"). Transparent red boombox, handle inside the frame,
// BOUTIQUE AUDIO pill, LED GUTTA MIXTAPE, crowned cassette
// man walking knob to knob (v1.0.4), cassette window centre (live transfer curve
// over the reels, SAT/BIAS readouts), speakers, three knobs
// DRIVE / WARMTH / OUT with screwed name plates. No presets,
// no menus, no extra words. Boxes first, artwork around them:
// live knobs/curve/numbers seated on his exact picture.
class HeatKnobLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float startAngle, float endAngle, juce::Slider&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
    {
        return juce::FontOptions (juce::jmax (9.0f, (float) buttonHeight * 0.58f), juce::Font::bold);
    }
};


//==============================================================================
class GuttaHeatClipEditor : public juce::AudioProcessorEditor,
                           private juce::Timer,
                           private juce::Slider::Listener
{
public:
    explicit GuttaHeatClipEditor (GuttaHeatClipProcessor&);
    ~GuttaHeatClipEditor() override;

    void paint (juce::Graphics&) override;
    // Play-well-with-others repaint budget (blueprint 19b):
    // counters the gauntlet reads to prove idle = no repaint,
    // active = dirty regions only, never full-face per frame.
    // v1.0.1 background dance readout (harness/proof): the
    // beat the notes/lights are dancing to. Faces never blink;
    // only the background notes + mood lights pulse.
    double getBeatBpm() const { return beatBpm; }
    double getBeatPhase() const { return beatPhase; }
    float getBeatPulse() const { return beatPulse; }
    int getPaintCount() const { return paintCount; }
    int getRepaintRequestCount() const { return repaintRequests; }
    int getSkippedFrameCount() const { return skippedFrames; }
    long long getPaintedPixels() const { return paintedPixels; }
    // v1.0.4 walking man (harness/proof): plate-px centre,
    // which knob he is turning, and whether he is still walking.
    float getManX() const { return manX; }
    float getManTargetX() const { return manTargetX; }
    int getActiveKnob() const { return activeKnob; }
    int getManKnob() const { return manKnob; }
    bool isManWalking() const { return std::abs (manTargetX - manX) > 1.0f; }
    float getManGlow() const { return manGlow; }
    void walkToKnobForTest (int idx, bool dragging);
    void advanceManForTest (float seconds);
    // CPU guard (2017 8GB Air): animation throttled, hidden
    // editor pauses its timer entirely.
    static constexpr int animationHz = 20;
    static constexpr int idlePollHz = 4;
    bool isAnimationTimerRunningForTest() const { return isTimerRunning(); }
    int getManDirtyAreaForTest() const
    { const auto r = mascotDirtyRect(); return r.getWidth() * r.getHeight(); }
    void setEditorShowingForTest (bool showing);
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;

    // The exact text a value tag shows (one decimal dB, optional
    // leading +, never "-0.0"). Static so the
    // numbers audit tests the same code the face paints.
    static juce::String formatDb (float valueDb, bool showPlus)
    {
        const float v = valueDb == 0.0f ? 0.0f : valueDb; // kill -0.0
        return (showPlus && v >= 0.0f ? "+" : "") + juce::String (v, 1) + " dB";
    }
    static juce::String formatPct (float pct)
    {
        return juce::String (juce::roundToInt (pct)) + "%";
    }

    // SAT share of the DRIVE sweep (top of knob = 50%).
    static int satPercent (float driveDb)
    {
        return juce::roundToInt ((juce::jlimit (-24.0f, 24.0f, driveDb) + 24.0f) / 48.0f * 100.0f);
    }

    // The three knob numbers, drawn INSIDE the tape screen
    // (Gutta 2026-12-11: no oval lights under the knobs).
    juce::String getReadoutText (int idx) const
    {
        if (idx == 0) return formatDb (proc.apvts.getRawParameterValue ("drive")->load(), false);
        if (idx == 1) { const float w = proc.apvts.getRawParameterValue ("warmth")->load();
                        return formatDb (w, false) + " / " + juce::String (GuttaHeatClipProcessor::warmthLinear (w), 2); }
        return formatDb (proc.apvts.getRawParameterValue ("output")->load(), true);
    }
    juce::String getTagText (int idx) const { return getReadoutText (idx); }

    // Native face size (approved MIXTAPE artwork plate).
    static constexpr int faceW = 1264;
    static constexpr int faceH = 672;

    // Auto-size law (Gutta LUNA verdict 2026-12-11: 980x521
    // opened "so big... stuff going out of the screen", bottom
    // unreadable in LUNA on his 1280x800 screen). Default open
    // is substantially smaller so the WHOLE face + labels sit
    // inside the LUNA window area (chrome, track headers and
    // dock eat the rest). An oversized size restored by the
    // host/session is clamped on first show; resizing after
    // that is his option, within limits that keep labels
    // legible and the face on screen.
    static constexpr int defaultW = 760;
    static constexpr int defaultH = 404;
    static constexpr int minW = 680;
    static constexpr int minH = 362;
    static constexpr int maxW = 880;
    static constexpr int maxH = 468;

private:
    void timerCallback() override;
    void sliderValueChanged (juce::Slider*) override;
    void sliderDragStarted (juce::Slider*) override;
    void sliderDragEnded (juce::Slider*) override;
    int knobIndex (juce::Slider*) const;
    static float manSeatX (int knobIdx);
    void sendManToKnob (int knobIdx, bool dragging);
    bool updateMan (float dtSeconds);
    juce::Rectangle<float> manRectPlate (int panel) const;
    void drawWindow (juce::Graphics& g);   // live curve in cassette window
    void drawReadouts (juce::Graphics& g); // knob numbers inside tape screen
    void drawMascotPanel (juce::Graphics& g); // glow + figure
    void drawKnobGlow (juce::Graphics& g);
    void drawManFigure (juce::Graphics& g);
    void repaintManLane();
    void handleShowingChanged (bool showing);
    // Transparent overlay ABOVE the knob children so the man
    // walks in front of the knobs, never hidden behind them.
    struct ManOverlay : public juce::Component
    {
        GuttaHeatClipEditor& owner;
        explicit ManOverlay (GuttaHeatClipEditor& o) : owner (o)
        { setInterceptsMouseClicks (false, false); }
        // Paint gate: never draw while the host has us hidden
        // (song switch). Showing state is the editor's wasShowing.
        void paint (juce::Graphics& g) override
        { if (owner.wasShowing) owner.drawManFigure (g); }
    };
    // v1.0.1: all-black background, boombox plate clipped to
    // its own silhouette (same red/black boombox), red screws,
    // black/red notes + mood lights dancing in the black band
    // inside the handle. Nothing here touches knobs, numbers,
    // mascot panels or audio.
    void drawPlate (juce::Graphics& g, juce::Rectangle<int> clip);
    void drawBackgroundFX (juce::Graphics& g); // notes/lights/screws
    juce::Rectangle<int> backgroundDirtyRect() const;
    float liveIn = 0.0f, liveOut = 0.0f;
    int idleFrames = 0; // transport stopped: face falls cool
    float flicker = 0.0f;                  // fire flicker phase
    // Repaint budget state: pre-scaled caches (rebuilt only
    // on resize) + last-drawn signature. Timer repaints only
    // what changed; in silence with still knobs it repaints
    // NOTHING, so other plugins' editors keep the GUI thread.
    juce::Image scaledFace;
    std::array<juce::Image, 6> scaledPanels;
    std::shared_ptr<void> strandCache; // burnt tape strands, per plot rect
    int paintCount = 0, repaintRequests = 0, skippedFrames = 0;
    long long paintedPixels = 0;
    int lastFaceState = -1, lastDotX = -9999, lastDotY = -9999;
    float lastDrive = 1.0e9f, lastWarmth = 1.0e9f, lastOutput = 1.0e9f;
    bool lastSignal = false, lastBypassed = false, timerFast = true;
    int flickerBucket = -1;
    // Smart beat read (editor only, no audio change): onset
    // detector on the input peak envelope + smoothed tempo.
    // Cool face dances on-time at the read tempo; hotter/off
    // faces (and no tempo lock) dance faster. Phase/pulse
    // drive ONLY notes+lights, never the mascot face.
    double beatPhase = 0.0, beatBpm = 100.0;
    double lastOnsetMs = 0.0, lastTimerMs = 0.0;
    float beatPulse = 0.0f, onsetEnv = 0.0f;
    bool beatLocked = false;
    int lastAnimBucket = -9999;
    // v1.0.4 walking man state (editor only, DSP untouched).
    // He stands left of the knob he is turning, feet on the
    // knob-row floor; dragging a knob sends him walking to it.
    float manX = 356.0f, manTargetX = 356.0f;
    float manWalkPhase = 0.0f, manGlow = 0.0f, manTurnPhase = 0.0f;
    int activeKnob = -1, manKnob = 0;
    float lastManX = -9999.0f, lastManGlow = -1.0f;
    int lastActiveKnob = -2;
    float paintedManX = 356.0f;
    int paintedManKnob = 0;
    bool wasShowing = false;
    bool showingForTest = false; // bench only; host never sets it
    void rebuildScaledCache();
    juce::Rectangle<int> windowDirtyRect() const;
    juce::Rectangle<int> mascotDirtyRect() const;
    void clampOversizedOnOpen();
    bool openSizeChecked = false;

    GuttaHeatClipProcessor& proc;
    juce::Image face;
    std::array<juce::Image, 6> mascotPanels; // six faces in Gutta order
    HeatKnobLookAndFeel knobLnf;

    juce::Slider driveKnob, warmthKnob, outputKnob;
    ManOverlay manOverlay;

    using SAttach = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SAttach> driveAtt, warmthAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaHeatClipEditor)
};
