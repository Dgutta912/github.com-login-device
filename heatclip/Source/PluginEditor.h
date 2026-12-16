#pragma once
#include "PluginProcessor.h"
#include <array>
#include <memory>

//==============================================================================
// GUTTA MIXTAPE (formerly Heat Clip) (Gutta, 2026-12-10:
// "This is how I want it no more excuses" / "Mixtape is the heat
// clip"). Transparent red boombox, handle inside the frame,
// BOUTIQUE AUDIO pill, LED GUTTA MIXTAPE, crowned cassette
// mascot top-left, cassette window centre (live transfer curve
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
class GuttaHeatClipEditor : public juce::AudioProcessorEditor, private juce::Timer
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
    void drawWindow (juce::Graphics& g);   // live curve in cassette window
    void drawReadouts (juce::Graphics& g); // knob numbers inside tape screen
    void drawMascotPanel (juce::Graphics& g); // Gutta's own 5-panel mascot art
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

    using SAttach = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SAttach> driveAtt, warmthAtt, outputAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuttaHeatClipEditor)
};
