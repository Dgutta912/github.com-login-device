#include "PluginEditor.h"
#include "FaceData.h"

namespace
{
const juce::Colour kGold (0xffd4af37);
const juce::Colour kGoldDim (0xff8a6d2f);
const juce::Colour kText (0xffe8e6df);
const juce::Colour kTextDim (0xff9a978c);
const juce::Colour kAccent (0xffff7847); // clip heat orange-red
const juce::Colour kValueOrange (0xffffa245);

juce::String fmtDb (float v, const char* unit = " dB")
{
    if (v <= -69.0f) return "--";
    return juce::String (v, 1) + unit;
}
}

//==============================================================================
TwinClipLookAndFeel::TwinClipLookAndFeel()
{
    setColour (juce::Label::textColourId, kText);
    // The preset ComboBox's drop-down menu, in the plaque's
    // colours (the menu itself is drawn by drawPopupMenuBackground).
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (14, 5, 1));
    setColour (juce::PopupMenu::textColourId, kText);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff4a3510));
    setColour (juce::PopupMenu::highlightedTextColourId, kGold.brighter (0.3f));
    setColour (juce::PopupMenu::headerTextColourId, kGold);
}

void TwinClipLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                            float pos, float startAngle, float endAngle,
                                            juce::Slider& slider)
{
    const bool big = (bool) slider.getProperties().getWithDefault ("bigKnob", false);
    const juce::Point<float> centre ((float) x + (float) width * 0.5f,
                                     (float) y + (float) height * 0.5f);
    const float radius = (float) juce::jmin (width, height) * 0.5f - 1.5f;
    const float angle = startAngle + pos * (endAngle - startAngle);

    // Seat shadow.
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillEllipse (centre.x - radius, centre.y - radius + radius * 0.06f,
                   radius * 2.0f, radius * 2.0f);

    // Value arc, burned over the outer ring.
    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius * 0.90f, radius * 0.90f, 0.0f,
                       startAngle, angle, true);
    g.setColour (kAccent);
    g.strokePath (arc, juce::PathStrokeType (juce::jmax (2.0f, radius * 0.09f),
                                             juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    // Gold body: radial gradient, lit from the top.
    juce::ColourGradient goldGrad (juce::Colour (0xfff3d27a), centre.x, centre.y - radius,
                                   juce::Colour (0xff7a5c14), centre.x, centre.y + radius, false);
    g.setGradientFill (goldGrad);
    g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
    g.setColour (juce::Colour (0xff5e470e));
    g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f,
                   juce::jmax (1.0f, radius * 0.045f));

    if (big)
    {
        // The gem ring: alternating ruby / diamond studs, like the poster.
        const int gems = 14;
        for (int i = 0; i < gems; ++i)
        {
            const float a = (float) i / (float) gems * juce::MathConstants<float>::twoPi;
            const float gx = centre.x + std::sin (a) * radius * 0.80f;
            const float gy = centre.y - std::cos (a) * radius * 0.80f;
            g.setColour ((i % 2 == 0) ? juce::Colour (0xffc22434)
                                      : juce::Colour (0xfff2ecd8));
            const float gr = radius * 0.075f;
            g.fillEllipse (gx - gr, gy - gr, gr * 2.0f, gr * 2.0f);
        }
    }

    // Inner disc.
    const float inner = radius * (big ? 0.60f : 0.68f);
    juce::ColourGradient discGrad (juce::Colour (0xffe9c25e), centre.x, centre.y - inner,
                                   juce::Colour (0xff9a741f), centre.x, centre.y + inner, false);
    g.setGradientFill (discGrad);
    g.fillEllipse (centre.x - inner, centre.y - inner, inner * 2.0f, inner * 2.0f);
    g.setColour (juce::Colour (0xff6d5312));
    g.drawEllipse (centre.x - inner, centre.y - inner, inner * 2.0f, inner * 2.0f, 1.0f);

    // Pointer.
    juce::Path pointer;
    const float pw = juce::jmax (2.0f, radius * 0.09f);
    pointer.addRectangle (-pw * 0.5f, -inner * 0.92f, pw, inner * 0.62f);
    g.setColour (juce::Colour (0xfffff3cf));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle)
                            .translated (centre.x, centre.y));
}

void TwinClipLookAndFeel::drawLinearSlider (juce::Graphics&, int, int, int, int,
                                            float, float, float,
                                            juce::Slider::SliderStyle, juce::Slider&)
{
    // No linear sliders on this face.
}

//==============================================================================
void CrownButton::paint (juce::Graphics& g)
{
    const int status = proc.getLearnStatus();
    if (status != 1 && status != 2)
        return;

    // The printed crown body inside this component's bounds
    // (measured on the poster: body x 395..565, y 4..110 in design
    // coords; this component sits at design x 375, y 0).
    auto halo = juce::Rectangle<float> (14.0f, 0.0f, 182.0f, 112.0f)
                    .expanded (6.0f) * (getWidth() / 250.0f);
    if (status == 1) // learning: pulse
    {
        const float a = 0.35f + 0.30f * std::abs (std::sin (pulse * 6.28318f));
        g.setColour (kGold.withAlpha (a * 0.35f));
        g.fillEllipse (halo);
        g.setColour (kGold.brighter (0.4f).withAlpha (a));
        g.drawEllipse (halo, 3.0f);
    }
    else // learned: steady lit halo
    {
        g.setColour (kGold.withAlpha (0.16f));
        g.fillEllipse (halo);
        g.setColour (kGold.brighter (0.3f).withAlpha (0.9f));
        g.drawEllipse (halo, 3.0f);
    }
}

void CrownButton::mouseDown (const juce::MouseEvent&)
{
    if (auto* param = proc.getValueTreeState().getParameter ("learn"))
        param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
}

//==============================================================================
//==============================================================================
// The preset box as a REAL ComboBox (fix round 4, method change
// ordered by Gutta: "try different stuff cause this isn't
// working"). Rounds 1-3 painted the plaque by hand - round 1/2
// left the plate's unfinished printed box showing, round 3's
// hand-drawn plaque sat on the printed MIX label. A ComboBox is
// a standard control in its own bounds (design x 364..596,
// y 562..613): it paints only inside them, so covering a
// neighbour is impossible by construction. The drawing below
// reproduces the approved plaque inside those bounds: the
// plate's own warm black, the double gold border, the top
// highlight, the PRESET caption, and a small gold chevron in
// the drop-down button zone - the one honest difference from
// the painting, because a real control has to show it opens.
// The preset name itself is drawn by the ComboBox's own label
// (real text, centred, gold - see getComboBoxFont and
// positionComboBoxText, which reserves the caption zone at the
// top and equal side padding so the name stays centred).
void TwinClipLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height,
                                        bool isButtonDown,
                                        int buttonX, int, int buttonW, int,
                                        juce::ComboBox&)
{
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    const float corner = juce::jmax (2.0f, (float) height * 0.10f);

    // Body: the plate's own warm black.
    g.setColour (juce::Colour (14, 5, 1));
    g.fillRoundedRectangle (bounds.reduced (0.5f), corner);

    // Double gold border: dim outer line, bright core inside it.
    g.setColour (kGoldDim);
    g.drawRoundedRectangle (bounds.reduced (1.0f), corner,
                            juce::jmax (1.0f, (float) height * 0.03f));
    g.setColour (kGold);
    g.drawRoundedRectangle (bounds.reduced (3.0f), corner * 0.8f,
                            juce::jmax (1.2f, (float) height * 0.04f));

    // Top inner highlight.
    g.setColour (juce::Colour (0xfffff3cf).withAlpha (0.28f));
    const float hy = 4.5f * ((float) height / 51.0f);
    g.drawLine (8.0f, hy, (float) width - 8.0f, hy, juce::jmax (1.0f, (float) height * 0.024f));

    // PRESET caption, in the zone the border size reserves.
    g.setColour (kTextDim);
    g.setFont (juce::Font (juce::FontOptions ((float) height * 0.205f, juce::Font::bold)));
    g.drawText ("PRESET", juce::Rectangle<float> (0.0f, (float) height * 0.06f,
                                                  (float) width, (float) height * 0.24f),
                juce::Justification::centred, false);

    // Chevron in the drop-down button zone, at the name line's
    // height - small, gold, dimmer while the button is pressed.
    const float cx = (float) buttonX + (float) buttonW * 0.5f;
    const float cy = (float) height * 0.64f;
    const float s = (float) height * 0.09f;
    g.setColour (kGold.withAlpha (isButtonDown ? 0.55f : 0.9f));
    juce::Path chevron;
    chevron.startNewSubPath (cx - s, cy - s * 0.55f);
    chevron.lineTo (cx, cy + s * 0.55f);
    chevron.lineTo (cx + s, cy - s * 0.55f);
    g.strokePath (chevron, juce::PathStrokeType (juce::jmax (1.2f, (float) height * 0.035f),
                                                 juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
}

juce::Font TwinClipLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return juce::Font (juce::FontOptions ((float) box.getHeight() * 0.36f,
                                          juce::Font::bold));
}

void TwinClipLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    const int h = box.getHeight();
    // Top reserves the caption zone; left/right are equal so the
    // name centres on the plaque (the chevron paints over the
    // right padding, clear of the longest preset name).
    const int top = juce::roundToInt ((float) h * 0.33f);
    const int side = juce::roundToInt ((float) h * 0.51f);
    label.setBounds (side, top, box.getWidth() - 2 * side,
                     h - top - juce::roundToInt ((float) h * 0.06f));
    label.setFont (getComboBoxFont (box));
    label.setJustificationType (juce::Justification::centred);
}

void TwinClipLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.setColour (juce::Colour (14, 5, 1));
    g.fillRect (0, 0, width, height);
    g.setColour (kGoldDim);
    g.drawRect (0, 0, width, height, 1);
    g.setColour (kGold);
    g.drawRect (1, 1, width - 2, height - 2, 1);
}

//==============================================================================
bool BypassPlate::isOn() const
{
    if (auto* p = proc.getValueTreeState().getRawParameterValue ("bypass"))
        return p->load (std::memory_order_relaxed) > 0.5f;
    return false;
}

void BypassPlate::paint (juce::Graphics& g)
{
    if (! isOn())
        return;
    auto bounds = getLocalBounds().toFloat().reduced (getWidth() * 0.045f);
    g.setColour (kAccent.withAlpha (0.14f));
    g.fillRoundedRectangle (bounds, 8.0f);
    g.setColour (kAccent.withAlpha (0.95f));
    g.drawRoundedRectangle (bounds, 8.0f, 3.0f);
}

void BypassPlate::mouseDown (const juce::MouseEvent&)
{
    if (auto* param = proc.getValueTreeState().getParameter ("bypass"))
        param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
    repaint();
}

//==============================================================================
void ABPlate::paint (juce::Graphics& g)
{
    // Fix round 2 (his words on the call): "when you push the A
    // button it lights up on the OUTSIDE of it - flip the B button,
    // B lit on the outside." The first build lit the WHOLE plate
    // when B was live and nothing at all when A was live, with the
    // A/B letter parked in the top-right corner either way - so A
    // looked dead and B lit both sides. Now the plate's own outer
    // edge lights on the LIVE side only (the outline is clipped to
    // that half), and each side carries its own letter: the live
    // one bright, the other dim.
    auto bounds = getLocalBounds().toFloat().reduced (2.0f);
    const bool showingB = proc.isShowingB();
    const auto half = showingB ? bounds.withLeft (bounds.getCentreX())
                               : bounds.withRight (bounds.getCentreX());

    g.saveState();
    g.reduceClipRegion (half.expanded (2.0f).toNearestInt());
    g.setColour (kGold.withAlpha (0.15f));
    g.fillRoundedRectangle (bounds, 8.0f);
    g.setColour (kGold);
    g.drawRoundedRectangle (bounds, 8.0f, 3.5f);
    g.restoreState();

    auto letter = [&g, &bounds] (bool isB, bool live)
    {
        g.setColour (live ? kGold.brighter (0.35f) : kGoldDim.withAlpha (0.85f));
        g.setFont (juce::Font (juce::FontOptions (
            bounds.getHeight() * (live ? 0.30f : 0.24f), juce::Font::bold)));
        const float w = bounds.getWidth() * 0.5f;
        g.drawText (isB ? "B" : "A",
                    juce::Rectangle<float> (isB ? bounds.getCentreX() : bounds.getX(),
                                            bounds.getY(), w, bounds.getHeight() * 0.40f),
                    juce::Justification::centred, false);
    };
    letter (false, ! showingB);
    letter (true, showingB);
}

void ABPlate::mouseDown (const juce::MouseEvent&)
{
    proc.toggleAB();
    repaint();
}

//==============================================================================
void MeterBar::paint (juce::Graphics& g)
{
    const float db = (kind == Kind::lufs) ? proc.getOutputLufs() : proc.getOutputPeakDb();
    const float frac = juce::jlimit (0.0f, 1.0f, (db + 42.0f) / 42.0f);
    const int segments = 16;
    const int lit = juce::roundToInt (frac * (float) segments);

    const float w = (float) getWidth();
    const float h = (float) getHeight();
    const float gap = juce::jmax (2.0f, h * 0.012f);
    const float segH = (h - gap * (float) (segments - 1)) / (float) segments;
    const float segW = w * 0.44f;
    const float x0 = (w - segW) * 0.5f;

    for (int i = 0; i < segments; ++i)
    {
        const float y = h - (float) (i + 1) * segH - (float) i * gap;
        juce::Rectangle<float> seg (x0, y, segW, segH);
        if (i < lit)
        {
            juce::Colour c;
            if (kind == Kind::lufs)
            {
                // Loudness is not an alarm: amber all the way up.
                c = (i >= segments - 3) ? juce::Colour (0xffffb52e)
                                        : juce::Colour (0xffffcf6e);
            }
            else
            {
                // Fix round 2: red means AT THE CEILING, nothing
                // else. The first build turned red from -5.25 dB
                // up, so a healthy signal parked at the locked
                // -1.0 ceiling "jumped into the red" in LUNA while
                // the audio never broke the ceiling. Now the top
                // segments burn orange, and red lights only when
                // the held peak actually reaches the ceiling.
                const bool atCeiling = db >= TwinClipProcessor::lockedCeilingDb - 0.05f;
                c = (atCeiling && i >= segments - 2) ? juce::Colour (0xffff3b26)
                                                     : juce::Colour (0xffff7847);
            }
            g.setColour (c);
        }
        else
        {
            g.setColour (juce::Colours::white.withAlpha (0.07f));
        }
        g.fillRect (seg);
    }
}

//==============================================================================
TwinClipContent::TwinClipContent (TwinClipProcessor& p)
    : proc (p), crownButton (p), bypassPlate (p), abPlate (p),
      lufsMeter (p, MeterBar::Kind::lufs), peakMeter (p, MeterBar::Kind::peak)
{
    setLookAndFeel (&lookAndFeel);

    faceImage = juce::ImageFileFormat::loadFrom (TwinClipFaceData::twinClipFace,
                                                 (size_t) TwinClipFaceData::twinClipFaceSize);

    addAndMakeVisible (crownButton);
    // The preset box: a real ComboBox (fix round 4). Items are
    // the five presets; choosing one applies it through the
    // processor. The timer keeps the selection in sync when the
    // preset changes any other way (e.g. a state restore).
    addAndMakeVisible (presetCombo);
    for (int i = 0; i < TwinClipProcessor::numPresets; ++i)
        presetCombo.addItem (TwinClipProcessor::presetName (i), i + 1);
    presetCombo.setSelectedItemIndex (proc.getCurrentPreset(),
                                      juce::dontSendNotification);
    presetCombo.setJustificationType (juce::Justification::centred);
    presetCombo.setColour (juce::ComboBox::textColourId, kGold);
    presetCombo.setTextWhenNothingSelected (
        TwinClipProcessor::presetName (proc.getCurrentPreset()));
    presetCombo.setTextWhenNoChoicesAvailable (
        TwinClipProcessor::presetName (proc.getCurrentPreset()));
    presetCombo.onChange = [this]
    {
        const int idx = presetCombo.getSelectedItemIndex();
        if (idx >= 0)
            proc.applyPreset (idx);
    };
    addAndMakeVisible (bypassPlate);
    addAndMakeVisible (abPlate);
    addAndMakeVisible (lufsMeter);
    addAndMakeVisible (peakMeter);

    auto setupKnob = [this] (juce::Slider& s, bool big)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.getProperties().set ("bigKnob", big);
        addAndMakeVisible (s);
    };
    setupKnob (driveSlider, false);
    setupKnob (clip1Slider, true);
    setupKnob (clip2Slider, true);
    setupKnob (mixSlider, false);
    setupKnob (outputSlider, false);

    auto setupValue = [this] (juce::Label& l)
    {
        l.setColour (juce::Label::textColourId, kValueOrange);
        l.setJustificationType (juce::Justification::centred);
        l.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        addAndMakeVisible (l);
    };
    setupValue (driveValue);
    setupValue (clip1Value);
    setupValue (clip2Value);
    setupValue (mixValue);
    setupValue (outputValue);

    // The CLIP 1 / SOFT and CLIP 2 / HARD label blocks are drawn
    // live (the printed lines were too fine to survive the poster
    // -> JPG -> editor downscale; the plate has clean black panel
    // where they were).
    for (auto* nl : { &clip1Name, &clip2Name })
    {
        nl->setColour (juce::Label::textColourId, kGold);
        nl->setJustificationType (juce::Justification::centred);
        nl->setFont (juce::Font (juce::FontOptions (14.5f, juce::Font::bold)));
        addAndMakeVisible (*nl);
    }
    for (auto* sl : { &clip1Sub, &clip2Sub })
    {
        sl->setColour (juce::Label::textColourId, kTextDim);
        sl->setJustificationType (juce::Justification::centred);
        sl->setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        addAndMakeVisible (*sl);
    }
    clip1Name.setText ("CLIP 1", juce::dontSendNotification);
    clip2Name.setText ("CLIP 2", juce::dontSendNotification);
    clip1Sub.setText ("SOFT", juce::dontSendNotification);
    clip2Sub.setText ("HARD", juce::dontSendNotification);

    statusLabel.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    statusLabel.setColour (juce::Label::textColourId, kGold);
    statusLabel.setColour (juce::Label::backgroundColourId,
                           juce::Colours::black.withAlpha (0.55f));
    addAndMakeVisible (statusLabel);

    for (auto* l : { &inLufsLabel, &outLufsLabel, &peakLabel, &clipLabel })
    {
        l->setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
        l->setColour (juce::Label::textColourId, kText);
        l->setColour (juce::Label::backgroundColourId,
                      juce::Colours::black.withAlpha (0.55f));
        addAndMakeVisible (*l);
    }
    // The face must paint complete from the first frame (blueprint
    // section 14) - the readouts carry honest placeholder text until
    // the timer's first measurement lands.
    inLufsLabel.setText ("IN -- LUFS", juce::dontSendNotification);
    outLufsLabel.setText ("OUT -- LUFS", juce::dontSendNotification);
    peakLabel.setText ("PEAK --", juce::dontSendNotification);
    clipLabel.setText ("CLIP -0.0 dB", juce::dontSendNotification);
    statusLabel.setText ("READY", juce::dontSendNotification);

    auto& apvts = proc.getValueTreeState();
    driveAttachment = std::make_unique<SliderAttachment> (apvts, "drive", driveSlider);
    clip1Attachment = std::make_unique<SliderAttachment> (apvts, "clip1", clip1Slider);
    clip2Attachment = std::make_unique<SliderAttachment> (apvts, "clip2", clip2Slider);
    mixAttachment = std::make_unique<SliderAttachment> (apvts, "mix", mixSlider);
    outputAttachment = std::make_unique<SliderAttachment> (apvts, "output", outputSlider);
    // Bypass is driven by the BypassPlate through the APVTS route
    // (no ButtonAttachment - the plate is a custom component).

    // First-frame completeness (blueprint section 14): the value
    // boxes show the real current values from the first paint, not
    // blanks the timer fills in later.
    {
        auto raw0 = [&apvts] (const char* id) {
            return apvts.getRawParameterValue (id)->load (std::memory_order_relaxed);
        };
        driveValue.setText (juce::String (raw0 ("drive"), 1), juce::dontSendNotification);
        clip1Value.setText (juce::String (raw0 ("clip1"), 1), juce::dontSendNotification);
        clip2Value.setText (juce::String (raw0 ("clip2"), 1), juce::dontSendNotification);
        mixValue.setText (juce::String (juce::roundToInt (raw0 ("mix"))) + "%",
                          juce::dontSendNotification);
        outputValue.setText (juce::String (raw0 ("output"), 1),
                             juce::dontSendNotification);
    }

    startTimerHz (20);
}

TwinClipContent::~TwinClipContent()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

juce::Rectangle<int> TwinClipContent::scaled (juce::Rectangle<int> r) const noexcept
{
    const float s = scale();
    return { juce::roundToInt ((float) r.getX() * s),
             juce::roundToInt ((float) r.getY() * s),
             juce::roundToInt ((float) r.getWidth() * s),
             juce::roundToInt ((float) r.getHeight() * s) };
}

void TwinClipContent::resized()
{
    // Boxes first (blueprint section 17): every live box below sits
    // on the seat measured on the approved poster - design coords on
    // the 960x640 face (poster / 2).
    crownButton.setBounds (scaled ({ 375, 0, 250, 112 }));

    statusLabel.setBounds (scaled ({ 122, 172, 320, 20 }));
    inLufsLabel.setBounds (scaled ({ 122, 338, 108, 18 }));
    outLufsLabel.setBounds (scaled ({ 234, 338, 108, 18 }));
    peakLabel.setBounds (scaled ({ 346, 338, 100, 18 }));
    clipLabel.setBounds (scaled ({ 450, 338, 140, 18 }));

    lufsMeter.setBounds (scaled ({ 800, 176, 60, 132 }));
    peakMeter.setBounds (scaled ({ 800, 330, 60, 133 }));

    clip1Value.setBounds (scaled ({ 352, 356, 70, 30 }));
    clip1Slider.setBounds (scaled ({ 354, 379, 92, 92 }));
    clip1Name.setBounds (scaled ({ 354, 462, 92, 17 }));
    clip1Sub.setBounds (scaled ({ 354, 480, 92, 13 }));
    clip2Value.setBounds (scaled ({ 535, 356, 70, 30 }));
    clip2Slider.setBounds (scaled ({ 513, 379, 92, 92 }));
    clip2Name.setBounds (scaled ({ 513, 462, 92, 17 }));
    clip2Sub.setBounds (scaled ({ 513, 480, 92, 13 }));

    driveValue.setBounds (scaled ({ 320, 475, 36, 20 }));
    driveSlider.setBounds (scaled ({ 310, 493, 54, 54 }));
    mixValue.setBounds (scaled ({ 464, 475, 35, 20 }));
    mixSlider.setBounds (scaled ({ 453, 493, 54, 54 }));
    outputValue.setBounds (scaled ({ 602, 475, 50, 20 }));
    outputSlider.setBounds (scaled ({ 598, 493, 54, 54 }));

    bypassPlate.setBounds (scaled ({ 87, 500, 173, 80 }));
    abPlate.setBounds (scaled ({ 750, 500, 143, 80 }));
    // The preset ComboBox's own bounds ARE the plaque (fix
    // round 4): design x 364..596, y 562..613 - clear under the
    // printed DRIVE / MIX / OUTPUT labels (glyphs at y 548..556),
    // covering the plate's unfinished printed box (its top
    // border at y 564..574), bottom edge inside the frame. A
    // real control paints only inside its bounds, so no label
    // can be covered again.
    presetCombo.setBounds (scaled ({ 364, 562, 232, 51 }));

    // Value + readout fonts scale with the window.
    const float s = scale();
    clip1Value.setFont (juce::Font (juce::FontOptions (16.0f * s, juce::Font::bold)));
    clip2Value.setFont (juce::Font (juce::FontOptions (16.0f * s, juce::Font::bold)));
    clip1Name.setFont (juce::Font (juce::FontOptions (14.5f * s, juce::Font::bold)));
    clip2Name.setFont (juce::Font (juce::FontOptions (14.5f * s, juce::Font::bold)));
    clip1Sub.setFont (juce::Font (juce::FontOptions (11.0f * s, juce::Font::bold)));
    clip2Sub.setFont (juce::Font (juce::FontOptions (11.0f * s, juce::Font::bold)));
    driveValue.setFont (juce::Font (juce::FontOptions (12.0f * s, juce::Font::bold)));
    mixValue.setFont (juce::Font (juce::FontOptions (12.0f * s, juce::Font::bold)));
    outputValue.setFont (juce::Font (juce::FontOptions (12.0f * s, juce::Font::bold)));
    statusLabel.setFont (juce::Font (juce::FontOptions (13.0f * s, juce::Font::bold)));
    for (auto* l : { &inLufsLabel, &outLufsLabel, &peakLabel, &clipLabel })
        l->setFont (juce::Font (juce::FontOptions (11.5f * s, juce::Font::bold)));
}

void TwinClipContent::paint (juce::Graphics& g)
{
    if (faceImage.isValid())
        g.drawImage (faceImage, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit);
    else
        g.fillAll (juce::Colour (0xff17181c));
}

void TwinClipContent::timerCallback()
{
    ++tick;
    crownButton.setPulsePhase ((float) tick / 20.0f);
    crownButton.repaint();
    lufsMeter.repaint();
    peakMeter.repaint();

    inLufsLabel.setText ("IN " + fmtDb (proc.getInputLufs(), " LUFS"),
                         juce::dontSendNotification);
    outLufsLabel.setText ("OUT " + fmtDb (proc.getOutputLufs(), " LUFS"),
                          juce::dontSendNotification);
    peakLabel.setText ("PEAK " + fmtDb (proc.getOutputPeakDb()),
                       juce::dontSendNotification);
    clipLabel.setText ("CLIP -" + juce::String (proc.getClipReductionDb(), 1) + " dB",
                       juce::dontSendNotification);

    auto& apvts = proc.getValueTreeState();
    auto raw = [&apvts] (const char* id) {
        return apvts.getRawParameterValue (id)->load (std::memory_order_relaxed);
    };
    driveValue.setText (juce::String (raw ("drive"), 1), juce::dontSendNotification);
    clip1Value.setText (juce::String (raw ("clip1"), 1), juce::dontSendNotification);
    clip2Value.setText (juce::String (raw ("clip2"), 1), juce::dontSendNotification);
    mixValue.setText (juce::String (juce::roundToInt (raw ("mix"))) + "%",
                      juce::dontSendNotification);
    outputValue.setText (juce::String (raw ("output"), 1),
                         juce::dontSendNotification);

    const int status = proc.getLearnStatus();
    if (status != lastLearnStatus)
    {
        lastLearnStatus = status;
        statusLabel.setText (status == 1 ? "LEARNING..."
                             : status == 2 ? "READY - LEARNED! FINISHED"
                             : status == 3 ? "LEARN - NOTHING HEARD"
                                           : "READY",
                             juce::dontSendNotification);
    }
    if (proc.consumeLearnAutoFinalized())
        statusLabel.setText ("READY - LEARNED! FINISHED", juce::dontSendNotification);

    const int preset = proc.getCurrentPreset();
    if (preset != lastPreset)
    {
        lastPreset = preset;
        presetCombo.setSelectedItemIndex (preset, juce::dontSendNotification);
    }
    const bool showingB = proc.isShowingB();
    if (showingB != lastShowingB)
    {
        lastShowingB = showingB;
        abPlate.repaint();
    }
    const bool bypass = bypassPlate.isOn();
    if (bypass != lastBypass)
    {
        lastBypass = bypass;
        bypassPlate.repaint();
    }
}

//==============================================================================
TwinClipEditor::TwinClipEditor (TwinClipProcessor& p)
    : AudioProcessorEditor (p), content (p)
{
    addAndMakeVisible (content);
    setResizable (true, true);
    // Design size 960x640 - the approved poster's native 3:2, so the
    // artwork is never squashed. Fits his 1280x800 screen with DAW
    // chrome to spare; resize range 600x400 .. 1140x760, fixed aspect.
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio (960.0 / 640.0);
        c->setSizeLimits (600, 400, 1140, 760);
    }
    setSize (960, 640);
}

void TwinClipEditor::resized()
{
    content.setBounds (getLocalBounds());
}
