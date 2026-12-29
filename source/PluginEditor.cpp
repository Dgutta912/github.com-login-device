// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>
// His exact face 33044_1_zss6.jpg is 1318x736 full-frame; the plate
// sits at ~(140,36) inside it (template-matched). Pictured rects
// below are plate-space (1042x660, measured on his plate) + offset.
// The JPG bytes are embedded untouched; nothing cropped/repainted.
static const float FW = 1318.0f, FH = 736.0f, OX = 140.0f, OY = 36.0f;
static juce::Rectangle<float> P (float x, float y, float w, float h)
{ return { x + OX, y + OY, w, h }; }
static const float KX[6] = { 128, 285, 442, 599, 756, 913 };
static const float KY = 470.0f; // pictured knob centre; knob never drawn on
static const char* KNOB_IDS[6] = { "rate", "repeats", "mix", "sliceLen", "decay", "output" };
static const char* KNOB_NAMES[6] = { "Rate", "Repeats", "Mix", "Length", "Decay", "Output" };
static const char* FX_NAMES[21] = {
    "REVERSE", "STUTTER", "TAPE", "DEMON", "ANGEL", "DOUBLE", "PHONE",
    "RISE", "CHOP", "FREEZE", "WARP", "RAT-TAT", "DOUBLE", "THROWBACK",
    "TIN CAN", "REEL SLOW", "HALO", "BASEMENT", "WIPE", "SOLO", "AUTO" };
static juce::Rectangle<float> brushRect (int i)
{ return P (48.0f + float (i % 11) * 86.4f, 562.0f + float (i / 11) * 36.0f, 78, 30); }
static const char* LESSONS[6] = {
    "CLASS IN SESSION 1: Hit play. Words roll in the black box first go, no typing.",
    "CLASS IN SESSION 2: Tap an effect button to select it, tap a word to put it on.",
    "CLASS IN SESSION 3: RATE and LENGTH set the chop. MIX blends dry and effected.",
    "CLASS IN SESSION 4: REPEATS subdivides the slice. DECAY feeds the tail back.",
    "CLASS IN SESSION 5: A is dry, B is effected. Compare at the same loudness.",
    "CLASS IN SESSION 6: OUTPUT trims level. Watch LEVELS, keep it out of the red." };
GuttaSlicerAudioProcessorEditor::GuttaSlicerAudioProcessorEditor (
        GuttaSlicerAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p),
      freezeAtt (p.apvts, "freeze", freezeButton)
{
    if (BinaryData::face_jpgSize > 0)
        face = juce::ImageCache::getFromMemory (BinaryData::face_jpg,
                                                BinaryData::face_jpgSize);
    setOpaque (true);
    // CC box: display-only, click-through, toBack (supplied law).
    // Words roll inside his pictured black interior only.
    addAndMakeVisible (captionBox);
    // Paint strip: tap/drag a word paints the selected pictured
    // effect on it; WIPE or right-click erases; tap same pops off.
    captionBox.setInterceptsMouseClicks (true, false);
    captionBox.toBack();
    captionBox.onPaint = [this] (float frac, bool erase, bool isDrag)
    {
        if (captionBox.words.empty()) return;
        float scale = float (captionBox.getWidth()) / 696.0f;
        float anchorX = 154.0f * scale;
        float ribbonX = (frac * float (captionBox.getWidth()) - anchorX)
                        / juce::jmax (0.01f, scale)
                        + captionBox.ribbonOffset();
        int best = -1; float bd = 1e9f;
        for (size_t i = 0; i < captionBox.words.size(); ++i)
        {
            float centre = captionBox.wordX[i] + captionBox.wordW[i] * 0.5f;
            float d = std::abs (centre - ribbonX);
            if (d < bd) { bd = d; best = int (i); }
        }
        if (best < 0) return;
        double pos = captionBox.words[size_t (best)].start;
        // Dragging across one word must paint it once, not toggle
        // it off/on per mouseDrag event. A fresh tap still pops off.
        if (isDrag && std::abs (pos - lastPaintPos) < 0.001) return;
        lastPaintPos = isDrag ? pos : -1.0;
        int move = int (audioProcessor.apvts
                            .getRawParameterValue ("move")->load());
        if (erase || move == 18) audioProcessor.eraseMarkAt (pos);
        else if (move >= 0) audioProcessor.addMark (pos, move);
        repaint();
    };
    auto setParam = [this] (const char* id, float v)
    { if (auto* par = audioProcessor.apvts.getParameter (id))
          par->setValueNotifyingHost (v); };
    auto getRaw = [this] (const char* id)
    { return audioProcessor.apvts.getRawParameterValue (id)->load(); };
    // Pictured knobs: SliderAttachments sync automation/presets/drags.
    for (int i = 0; i < 6; ++i)
    {
        auto& s = knobs[size_t (i)];
        s.setMouseDragSensitivity (110);
        s.setTitle (KNOB_NAMES[i]);
        s.setDescription (juce::String (KNOB_NAMES[i]) + " knob");
        s.onValueChange = [this] { repaint(); };
        addAndMakeVisible (s);
        s.toFront (false);
        knobAtts.push_back (std::make_unique<
            juce::AudioProcessorValueTreeState::SliderAttachment> (
                p.apvts, KNOB_IDS[i], s));
    }
    auto addBox = [this] (juce::Rectangle<float> r, const char* name,
                          std::function<void()> fn)
    {
        auto b = std::make_unique<ClickBox>();
        b->setTitle (name); b->setDescription (name); b->onClick = std::move (fn);
        addAndMakeVisible (*b); b->toFront (false);
        boxRects.push_back (r); boxes.push_back (std::move (b));
    };
    // AUDIO MODE preset box cycles the preset function only.
    addBox (P (217, 134, 238, 28), "Audio mode preset", [this, setParam, getRaw]
    {
        int nv = (int (getRaw ("preset")) + 1) % 4;
        if (auto* par = dynamic_cast<juce::RangedAudioParameter*> (
                audioProcessor.apvts.getParameter ("preset")))
            par->setValueNotifyingHost (par->convertTo0to1 (float (nv)));
        repaint();
    });
    addBox (P (482, 132, 42, 36), "A dry",
            [this, setParam] { setParam ("ab", 0.0f); repaint(); });
    addBox (P (525, 132, 41, 36), "B effected",
            [this, setParam] { setParam ("ab", 1.0f); repaint(); });
    // LEARN optional: words auto first go on play; tap arms re-read.
    addBox (P (597, 134, 205, 28), "Learn words",
            [this] { audioProcessor.startLearn(); repaint(); });
    // 21 pictured effect buttons: tap selects, tap again off.
    // FREEZE (index 9) is the ToggleButton below, not a ClickBox.
    for (int i = 0; i < 21; ++i)
    {
        if (i == 9) continue;
        addBox (brushRect (i), FX_NAMES[i], [this, i, getRaw]
        {
            int cur = int (getRaw ("move"));
            if (auto* par = dynamic_cast<juce::RangedAudioParameter*> (
                    audioProcessor.apvts.getParameter ("move")))
                par->setValueNotifyingHost (
                    par->convertTo0to1 (float (cur == i ? -1 : i)));
            repaint();
        });
    }
    // CLASS IS IN SESSION: lesson in his black box, tap cycles/closes.
    addBox (P (912, 598, 78, 30), "Class is in session",
            [this, setParam, getRaw]
            {
                bool open = getRaw ("teachOpen") > 0.5f;
                if (! open) { teachStep = 0; setParam ("teachOpen", 1.0f); }
                else if (teachStep >= 5) setParam ("teachOpen", 0.0f);
                else ++teachStep;
                repaint();
            });
    // Pictured FREEZE: ButtonAttachment toggles freeze; also selects.
    freezeButton.setTitle ("FREEZE");
    freezeButton.onClick = [this, getRaw]
    {
        int cur = int (getRaw ("move"));
        if (auto* par = dynamic_cast<juce::RangedAudioParameter*> (
                audioProcessor.apvts.getParameter ("move")))
            par->setValueNotifyingHost (par->convertTo0to1 (float (cur == 9 ? -1 : 9)));
        repaint();
    };
    addAndMakeVisible (freezeButton);
    freezeButton.toFront (false);
    setResizable (true, true);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio (FW / FH);
        c->setSizeLimits (660, 369, 1318, 736);
    }
    setSize (1318, 736); // native plate pixels, no dull downscale
    startTimerHz (24); // words roll / functions poll; plate untouched
}
void GuttaSlicerAudioProcessorEditor::visibilityChanged()
{ if (isVisible()) startTimerHz (24); } // never stop on hide (still face)
void GuttaSlicerAudioProcessorEditor::parentHierarchyChanged()
{ if (getParentComponent() != nullptr) startTimerHz (24); }
void GuttaSlicerAudioProcessorEditor::resized()
{
    float sx = float (getWidth()) / FW, sy = float (getHeight()) / FH;
    auto R = [sx, sy] (juce::Rectangle<float> r)
    { return juce::Rectangle<float> (r.getX() * sx, r.getY() * sy,
                                     r.getWidth() * sx, r.getHeight() * sy)
                 .toNearestInt(); };
    captionBox.setBounds (R (P (96, 196, 696, 132)));
    captionBox.toBack();
    for (int i = 0; i < 6; ++i)
    {
        knobs[size_t (i)].setBounds (R (P (KX[i] - 55, KY - 55, 110, 110)));
        knobs[size_t (i)].toFront (false);
    }
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        boxes[i]->setBounds (R (boxRects[i]));
        boxes[i]->toFront (false);
    }
    freezeButton.setBounds (R (brushRect (9)));
    freezeButton.toFront (false);
}
void GuttaSlicerAudioProcessorEditor::timerCallback()
{
    audioProcessor.pollTranscribe();
    audioProcessor.maybeChunkTranscribe();
    int v = audioProcessor.wordVersion.load();
    if (v != seenWordVersion)
    {
        seenWordVersion = v;
        captionBox.setWords (audioProcessor.heardWords());
    }
    captionBox.playPos = audioProcessor.playPosition();
    {
        int mv = audioProcessor.markVersion.load();
        if (mv != seenMarkVersion)
        {
            seenMarkVersion = mv;
            captionBox.painted.clear();
            for (int i = 0; i < audioProcessor.markCount.load(); ++i)
                captionBox.painted.push_back (
                    { audioProcessor.marks[size_t (i)].pos.load(),
                      audioProcessor.marks[size_t (i)].move.load() });
        }
    }
    bool teach = audioProcessor.apvts.getRawParameterValue ("teachOpen")->load() > 0.5f;
    captionBox.teachText = teach ? LESSONS[juce::jlimit (0, 5, teachStep)] : "";
    repaint();
}
void GuttaSlicerAudioProcessorEditor::paint (juce::Graphics& g)
{
    // His plate exact, full-frame, nothing drawn over it. No knob
    // tick, no B-box swap, no meter/button/LEARN light, no dim or
    // bright copy. Words in the black box are the only exception
    // (CaptionBox child). Functions are wired invisibly only.
    if (! face.isValid()) return;
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (face, juce::Rectangle<float> (0, 0, float (getWidth()),
                                               float (getHeight())));
}
// DO NOT TOUCH
