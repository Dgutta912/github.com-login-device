#include "PluginEditor.h"
#include "FaceData.h"
#include "PresetTextData.h"

#include <cmath>

//==============================================================================
// GUTTA THRONE - BUILD V2 (2026-12-05). One round, two jobs:
//
// PART A - bug fixes from bug-hunt/REPORT.md:
//   F2 (the load that matters): the old editor repainted the WHOLE
//   face unconditionally at 30 Hz (~11.75 ms per paint at his
//   1100x550 - ~35% of a core on his dual-core 2017 Air, 10-25x
//   the entire audio DSP). Now: everything static is rendered
//   once into an image and blitted; paint() draws each dynamic
//   zone only when the repaint clip touches it; the timer
//   repaints only the rectangles whose inputs actually changed.
//   Idle or bypassed, the face costs nothing per tick.
//   F6: the preset popup's callback captured a raw this; it now
//   goes through a Component::SafePointer.
//   (F1 NaN state restore and F3 bypass analysis skip live in
//   PluginProcessor.cpp.)
//
// PART B - the v2 face (face-v2/LAYOUT-SPEC.md governs): the
// ChatGPT-reference composition Gutta chose ("use ChatGPT design
// and use our function") baked as Artwork/face_v2.jpg with EMPTY
// seats; every live control sits on the spec's box map at design
// 2240x1120 - GUTTA/THRONE wordmarks, crowned throne + crown
// LEARN centre-top, lions, five jeweled knobs (number boxes
// ABOVE, labels BELOW), BYPASS plate left, A/B plate right with
// the COMPARE status inside it, wide EQ strip along the bottom
// (red bars + gold trace from the same 8 real bands, freq scale
// under the glass), PRESET box bottom-right, POCKET the hero
// knob on the throne cushion with the widened readout carrying
// value + CARVE caption; the LEARN status line rides as the
// top line of that same plate (build-v2-fix merge - the separate
// 560-wide status bar overran the lions and is gone).
// The old build's frameShrink / topBias hacks are retired.
//
// Measured on the generated art (native 2240x1120, gold-cluster
// centroids): the five knob rings sit at (481,728), (801,735),
// (1121,739), (1438,733), (1765,721) - within 15 design px of the
// spec axes (480/800/1120/1440/1760, disc centre y 724), so the
// live discs land inside the art's rings with the jeweled ring
// left visible as the bezel, exactly like the v1 face. The crown
// gold spans x 851..1387 - the spec ring (852,96,536,162) matches
// it. The art's own side plates sit ~100 px lower than the spec
// plates, so both plates are code-drawn at the spec rects over
// panel mattes (the rounds 9/10 method: boxes never move to fit
// art; a seat that disagrees is matted and the box drawn clean).

//==============================================================================
// Spec box map (face-v2/LAYOUT-SPEC.md S3), design coordinates.
namespace
{
    const juce::Rectangle<int> kGlass       { 254, 914, 1378, 84 };
    // The centre stack, MERGED (build-v2-fix): ONE plate carries
    // the LEARN status line (top) and the POCKET readout (value +
    // carve) under it - (925,270,390,116), centred on 1120. The
    // build-v2 face had TWO stacked boxes here, and the 560-wide
    // status bar (840..1400) overran both lion faces (measured on
    // the baked art: lion inner edges x 871 L / 1356 R at stack
    // heights) - Gutta caught it on the render ("it's going into
    // the lion's face", "you're doing too much"). The merged plate
    // keeps the old readout's x-extent, so the lion gaps are
    // 54 / 41 design px = 26.5 / 20.1 px at his size (lioncheck
    // proves them on the render).
    const juce::Rectangle<int> kStack       { 925, 270, 390, 116 };
    const juce::Rectangle<int> kStackPlate  { 941, 278, 358, 100 };
    const juce::Rectangle<int> kRing        { 852, 96, 536, 162 };
    const juce::Rectangle<int> kRingZone    { 838, 82, 564, 190 };
    const juce::Rectangle<int> kABStatus    { 1938, 756, 198, 72 };
    const juce::Rectangle<int> kBypassState { 108, 758, 190, 36 };
    const int kKnobAxes[5] = { 480, 800, 1120, 1440, 1760 };

    juce::Rectangle<int> numberBox (int i)
    {
        return { kKnobAxes[i] - 90, 566, 180, 50 };
    }

    // A small gold crown glyph for the code-drawn plates.
    void drawCrownGlyph (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col)
    {
        juce::Path crown;
        const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
        crown.startNewSubPath (x, y + h);
        crown.lineTo (x, y + h * 0.30f);
        crown.lineTo (x + w * 0.25f, y + h * 0.66f);
        crown.lineTo (x + w * 0.50f, y);
        crown.lineTo (x + w * 0.75f, y + h * 0.66f);
        crown.lineTo (x + w, y + h * 0.30f);
        crown.lineTo (x + w, y + h);
        crown.closeSubPath();
        g.setColour (col);
        g.fillPath (crown);
        g.fillRect (x, y + h * 0.88f, w, h * 0.12f);
    }
}

//==============================================================================
ThroneLookAndFeel::ThroneLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, ThroneColours::gold);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, ThroneColours::textMain);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff14100a));
    setColour (juce::PopupMenu::textColourId, ThroneColours::textMain);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3a2c10));
    setColour (juce::PopupMenu::highlightedTextColourId, ThroneColours::gold);
    setColour (juce::ToggleButton::textColourId, ThroneColours::textMain);
    setColour (juce::ToggleButton::tickColourId, ThroneColours::gold);
    setColour (juce::ToggleButton::tickDisabledColourId, ThroneColours::textDim);
}

void ThroneLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPosProportional, float rotaryStartAngle,
                                          float rotaryEndAngle, juce::Slider& slider)
{
    // Live jeweled knob over the art's EMPTY seat. Spec S3:
    //   POCKET: disc (1046,396,148,148) - centre (1120,470),
    //     r 74, inside slider bounds (1000,388,240,160); it gets
    //     a live jeweled trim ring (r 80) because its seat is the
    //     bare throne cushion - there is no printed ring to borrow.
    //   Minis: disc (axis-95,629,190,190) - centre (axis,724),
    //     r 95, inside slider bounds (axis-105,622,210,204). The
    //     art's jeweled ring (outer ~r 117) stays visible around
    //     the disc as the bezel.
    // The value arc runs INSIDE the disc rim, stroked after the
    // disc so it reads (round-10 order). The pointer is a full
    // spoke (round 7: position = value, readable at a glance).
    // The numeric value is NOT drawn here - the content paints it
    // into the number box above the knob (spec S3), so a value
    // change repaints the box, not the whole knob region, unless
    // the pointer itself moved (the slider repaints itself then).
    const bool isPocket = slider.getComponentID() == "pocketKnob";
    const auto centre = juce::Point<float> ((float) x + (float) width * 0.5f,
                                            (float) y + (float) height * 0.5f);
    const float radius = isPocket ? 74.0f : 95.0f;
    const float angle = rotaryStartAngle
                        + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    // POCKET trim ring: a live jeweled bezel on the cushion -
    // gold annulus r 74..80 with dark edge strokes and 12 fixed
    // jewel dots at r 77, alternating crimson and dark bronze.
    // Drawn first: the disc nests inside it and nothing rotating
    // ever crosses it. The outer radius is 80, not more: the
    // readout box above ends at design y 386 and the slider's
    // top is 388 - the ring's top (470-80 = 390) keeps a clean
    // 4 design px clearance from the readout with zero overlap
    // (spec S5's smallest-gap discipline, build-v2/REPORT.md).
    if (isPocket)
    {
        const float ringR = 80.0f;
        juce::ColourGradient ringGrad (juce::Colour (0xffffe9a8), centre.x, centre.y - ringR,
                                       ThroneColours::goldDeep, centre.x, centre.y + ringR, false);
        g.setGradientFill (ringGrad);
        g.fillEllipse (centre.x - ringR, centre.y - ringR, ringR * 2.0f, ringR * 2.0f);
        g.setColour (juce::Colour (0xff6a4a00));
        g.drawEllipse (centre.x - ringR, centre.y - ringR, ringR * 2.0f, ringR * 2.0f, 2.0f);
        g.drawEllipse (centre.x - 74.0f, centre.y - 74.0f, 148.0f, 148.0f, 1.6f);
        for (int i = 0; i < 12; ++i)
        {
            const float a = (float) i * juce::MathConstants<float>::twoPi / 12.0f;
            const float jx = centre.x + 77.0f * std::sin (a);
            const float jy = centre.y - 77.0f * std::cos (a);
            g.setColour (i % 2 == 0 ? juce::Colour (0xff9e1420)
                                    : juce::Colour (0xff3a2408));
            g.fillEllipse (jx - 2.4f, jy - 2.4f, 4.8f, 4.8f);
        }
    }

    // The gold disc.
    {
        juce::ColourGradient grad (juce::Colour (0xffffe9a8), centre.x, centre.y - radius,
                                   ThroneColours::goldDeep, centre.x, centre.y + radius, false);
        g.setGradientFill (grad);
        g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (juce::Colour (0xff6a4a00));
        g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 2.0f);
        g.setColour (ThroneColours::gold.withAlpha (0.55f));
        g.drawEllipse (centre.x - radius * 0.72f, centre.y - radius * 0.72f,
                       radius * 1.44f, radius * 1.44f, 1.6f);
    }

    // Value arc inside the disc rim, over the disc.
    {
        juce::Path arc;
        const float arcRadius = radius - (isPocket ? 10.0f : 13.0f);
        arc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                           rotaryStartAngle, angle, true);
        g.setColour (ThroneColours::gold.withAlpha (0.9f));
        g.strokePath (arc, juce::PathStrokeType (isPocket ? 5.0f : 5.5f,
                                                 juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
    }

    // Pointer: a dark jewel spoke from near the rim almost to the
    // centre dot + a gold dot (round 7 full-spoke rule).
    {
        juce::Path pointer;
        const float pw = isPocket ? 9.0f : 7.0f;
        pointer.addRoundedRectangle (-pw * 0.5f, -radius * 0.92f, pw, radius * 0.80f, pw * 0.4f);
        g.setColour (juce::Colour (0xff2a1602));
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
        g.setColour (ThroneColours::goldBright);
        const float dot = isPocket ? 6.0f : 5.5f;
        g.fillEllipse (centre.x - dot, centre.y - dot, dot * 2.0f, dot * 2.0f);
    }
}

void ThroneLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                          bool shouldDrawButtonAsHighlighted, bool)
{
    // The crown LEARN button is transparent: the crown itself is
    // the artwork. A soft gold aura shows while LEARNing.
    if (button.getComponentID() == "crownLearn")
    {
        if (button.getToggleState())
        {
            g.setColour (ThroneColours::gold.withAlpha (0.14f));
            g.fillEllipse (button.getLocalBounds().toFloat().reduced (40.0f, 14.0f));
        }
        else if (shouldDrawButtonAsHighlighted)
        {
            g.setColour (ThroneColours::gold.withAlpha (0.08f));
            g.fillEllipse (button.getLocalBounds().toFloat().reduced (40.0f, 14.0f));
        }
        return;
    }

    // COMPARE A / B circles (spec S3: buttons (1946,616,84,84)
    // and (2046,616,84,84)). The active side is unmissable
    // (Element round-2 lesson): a near-half gold fill and a
    // bright-gold border; the idle side wears a dark veil and a
    // dim border. The letter is drawn live, centred - one letter
    // cannot poison anything, and a live letter is always exactly
    // on the circle's centre (the old build leaned on printed
    // letters under exact-cover plates).
    if (button.getComponentID() == "abA" || button.getComponentID() == "abB")
    {
        const auto bounds = button.getLocalBounds().toFloat();
        const auto circle = bounds.reduced (2.0f);
        if (button.getToggleState())
        {
            g.setColour (ThroneColours::gold.withAlpha (0.48f));
            g.fillEllipse (circle);
            g.setColour (ThroneColours::goldBright);
            g.drawEllipse (circle, 4.0f);
            g.setColour (ThroneColours::goldBright);
        }
        else
        {
            g.setColour (juce::Colour (0xff000000).withAlpha (0.45f));
            g.fillEllipse (circle);
            g.setColour (juce::Colour (0xff664422).withAlpha (0.9f));
            g.drawEllipse (circle, 2.0f);
            g.setColour (ThroneColours::goldDeep);
        }
        g.setFont (juce::Font (juce::FontOptions (32.0f, juce::Font::bold)));
        g.drawText (button.getButtonText(), bounds, juce::Justification::centred, false);
        return;
    }

    // BYPASS jewel (spec S3: button (138,615,130,130)): a red gem
    // in a gold bezel. Bright and glowing while the effect is
    // bypassed, deep and dim while the Throne is live - the state
    // also reads in words under the plate (content-painted).
    {
        const auto bounds = button.getLocalBounds().toFloat();
        const auto centre = bounds.getCentre();
        const bool on = button.getToggleState();

        if (on)
        {
            g.setColour (ThroneColours::red.withAlpha (0.18f));
            g.fillEllipse (centre.x - 65.0f, centre.y - 65.0f, 130.0f, 130.0f);
        }
        juce::ColourGradient bezel (juce::Colour (0xffffe9a8), centre.x, centre.y - 63.0f,
                                    ThroneColours::goldDeep, centre.x, centre.y + 63.0f, false);
        g.setGradientFill (bezel);
        g.fillEllipse (centre.x - 63.0f, centre.y - 63.0f, 126.0f, 126.0f);
        g.setColour (juce::Colour (0xff6a4a00));
        g.drawEllipse (centre.x - 63.0f, centre.y - 63.0f, 126.0f, 126.0f, 2.0f);

        juce::ColourGradient gem (on ? juce::Colour (0xffc22430) : juce::Colour (0xff6d141c),
                                  centre.x, centre.y - 54.0f,
                                  on ? juce::Colour (0xff570a12) : juce::Colour (0xff2a0609),
                                  centre.x, centre.y + 54.0f, false);
        g.setGradientFill (gem);
        g.fillEllipse (centre.x - 54.0f, centre.y - 54.0f, 108.0f, 108.0f);
        g.setColour (juce::Colour (0xff2a0609));
        g.drawEllipse (centre.x - 54.0f, centre.y - 54.0f, 108.0f, 108.0f, 1.6f);
        g.setColour (juce::Colours::white.withAlpha (on ? 0.38f : 0.20f));
        g.fillEllipse (centre.x - 20.0f, centre.y - 34.0f, 17.0f, 10.0f);
    }
}

//==============================================================================
// The five THRONE presets. One list, used by the preset box paint
// (via the baked images) and its popup menu.
static const char* const thronePresetNames[] = {
    "GUTTA Coronation", "GUTTA Heavy Crown", "GUTTA Velvet Throne",
    "GUTTA War Ready", "GUTTA Still Reignin'"
};
static constexpr int numThronePresets = 5;

juce::Rectangle<int> ThronePresetBox::glyphSrc (const juce::Image& img, int idx)
{
    if (idx >= 0 && idx < 5 && glyphCached[idx])
        return glyphCache[idx];

    juce::Rectangle<int> box;
    if (img.isValid())
    {
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
        int x0 = bd.width, y0 = bd.height, x1 = -1, y1 = -1;
        for (int y = 0; y < bd.height; ++y)
            for (int x = 0; x < bd.width; ++x)
                if (bd.getPixelColour (x, y).getAlpha() > 40)
                {
                    x0 = juce::jmin (x0, x); x1 = juce::jmax (x1, x);
                    y0 = juce::jmin (y0, y); y1 = juce::jmax (y1, y);
                }
        if (x1 >= x0 && y1 >= y0)
            box = juce::Rectangle<int> (x0, y0, x1 - x0 + 1, y1 - y0 + 1);
    }
    if (idx >= 0 && idx < 5)
    {
        glyphCache[idx] = box;
        glyphCached[idx] = true;
    }
    return box;
}

void ThronePresetBox::paint (juce::Graphics& g)
{
    // The component IS the spec box (1692,952,440,58): a chamfered
    // dark gradient patch. The code-drawn PRESET frame around it
    // (static layer) is the border - the patch carries no border
    // or shadow of its own, so the eye sees one box.
    auto bounds = getLocalBounds().toFloat();

    juce::Path facePath;
    {
        const float ch = 5.0f;
        facePath.startNewSubPath (bounds.getX() + ch, bounds.getY());
        facePath.lineTo (bounds.getRight() - ch, bounds.getY());
        facePath.lineTo (bounds.getRight(), bounds.getY() + ch);
        facePath.lineTo (bounds.getRight(), bounds.getBottom() - ch);
        facePath.lineTo (bounds.getRight() - ch, bounds.getBottom());
        facePath.lineTo (bounds.getX() + ch, bounds.getBottom());
        facePath.lineTo (bounds.getX(), bounds.getBottom() - ch);
        facePath.lineTo (bounds.getX(), bounds.getY() + ch);
        facePath.closeSubPath();
    }
    juce::ColourGradient face (hovered ? juce::Colour (0xff2a1e0e) : juce::Colour (0xff1c150a),
                               0.0f, 0.0f,
                               juce::Colour (0xff0a0803), 0.0f, bounds.getHeight(), false);
    g.setGradientFill (face);
    g.fillPath (facePath);

    // Baked words: "GUTTA" caps over the preset name in gold
    // script, with the PRESET tag at the right - one baked piece,
    // drawn from its GLYPH bounding box (alpha scan, see
    // glyphSrc) scaled to the patch and centred, kept clear of
    // the dropdown triangle. Drawn with drawImage only - never
    // live text (the Magic Mic v5/v6 blank-box lesson).
    if (ownerImages != nullptr)
    {
        const int idx = juce::jlimit (0, numThronePresets - 1, currentIndex);
        const auto& img = ownerImages[idx];
        if (img.isValid())
        {
            const auto src = glyphSrc (img, idx);
            if (! src.isEmpty())
            {
                int destH = (int) bounds.getHeight() - 10;
                int destW = (int) std::round ((double) destH * src.getWidth()
                                              / (double) src.getHeight());
                const int maxW = (int) bounds.getWidth() - 64;
                if (destW > maxW)
                {
                    destH = (int) std::round ((double) maxW * src.getHeight()
                                              / (double) src.getWidth());
                    destW = maxW;
                }
                const int destX = (int) std::round (bounds.getCentreX() - destW * 0.5) - 8;
                const int destY = (int) std::round (bounds.getCentreY() - destH * 0.5);
                g.drawImage (img, destX, destY, destW, destH,
                             src.getX(), src.getY(), src.getWidth(), src.getHeight(),
                             false);
            }
        }
    }

    // Dropdown triangle (spec S3: drawn by the component).
    {
        const float cx = bounds.getRight() - 24.0f;
        const float cy = bounds.getCentreY();
        juce::Path tri;
        tri.startNewSubPath (cx - 8.0f, cy - 5.0f);
        tri.lineTo (cx + 8.0f, cy - 5.0f);
        tri.lineTo (cx, cy + 6.0f);
        tri.closeSubPath();
        g.setColour (ThroneColours::gold);
        g.fillPath (tri);
    }
}

void ThronePresetBox::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    for (int i = 0; i < numThronePresets; ++i)
        menu.addItem (i + 1, thronePresetNames[i], true, i == currentIndex);

    // Bug-hunt F6: the callback used to capture a raw this - if
    // the editor died with the menu open, the callback would fire
    // into a dead component. SafePointer now (trivially safe: the
    // behaviour is identical while the box is alive).
    juce::Component::SafePointer<ThronePresetBox> safeThis (this);
    menu.showMenuAsync (juce::PopupMenu::Options {}.withTargetComponent (this)
                                                    .withMinimumWidth (getWidth()),
                        [safeThis] (int result)
                        {
                            if (safeThis != nullptr && result > 0
                                && safeThis->onSelect != nullptr)
                                safeThis->onSelect (result - 1);
                        });
}

//==============================================================================
// The centre stack plate (build-v2-fix - MERGED): ONE box on the
// throne back carrying, top to bottom, the LEARN status line,
// the POCKET value digits, and the POCKET % / CARVE caption.
// Build v2 shipped TWO stacked boxes here (a 560-wide status bar
// over a 390-wide readout); the bar's ends ran into the lions'
// faces and Gutta called the stack "too much" - so the status
// line now lives INSIDE the readout plate as its top line, and
// the separate status plate is gone. No new box was added
// anywhere else to compensate.
//
// The plate discipline is rounds 6/7/9's: a bright BRONZE matte
// (0xff4a3018) with a drawn gold trim ring, and the black PLATE
// (941,278,358,100) inside it, so at HIS size the eye reads
// scene -> bronze margin -> black plate on every side (sizecheck
// measures the four bands in snapshot px). Text: status at 19,
// digits at 27, caption at 13 - the sizes build-v2 proved
// readable at his size; the full "POCKET % - CARVE -x.x dB" line
// and the longest status ("READY - LEARNED! FINISHED") both fit
// the 358 width with clearance (carvecheck proves the ink).
void ThroneContent::drawPocketReadout (juce::Graphics& g)
{
    auto window = kStack.toFloat();
    g.setColour (juce::Colour (0xff4a3018));
    g.fillRoundedRectangle (window, 4.0f);
    g.setColour (ThroneColours::gold.withAlpha (0.9f));
    g.drawRoundedRectangle (window.reduced (1.0f), 4.0f, 2.0f);

    auto box = kStackPlate.toFloat();
    g.setColour (juce::Colour (0xff0d0906));
    g.fillRoundedRectangle (box, 3.0f);
    g.setColour (ThroneColours::gold.withAlpha (0.85f));
    g.drawRoundedRectangle (box, 3.0f, 1.2f);

    // Line 1: the LEARN status (the old status plate's words and
    // its state colour: red once LEARNED, gold otherwise).
    const int status = processor.getLearnStatus();
    g.setColour (status == 2 ? ThroneColours::red : ThroneColours::gold);
    g.setFont (juce::Font (juce::FontOptions (19.0f, juce::Font::bold)));
    g.drawText (learnStatusText,
                box.withHeight (24.0f).translated (0.0f, 7.0f),
                juce::Justification::centred, false);

    // Line 2: the POCKET value.
    const float pocket = processor.getValueTreeState()
                             .getRawParameterValue ("pocket")->load();
    g.setColour (ThroneColours::goldBright);
    g.setFont (juce::Font (juce::FontOptions (27.0f, juce::Font::bold)));
    g.drawText (juce::String (pocket, 1),
                box.withHeight (30.0f).translated (0.0f, 36.0f),
                juce::Justification::centred, false);

    // Line 3: the caption / live carve depth.
    const float carve = processor.getCarveReductionDb();
    if (carve > 0.1f)
    {
        g.setColour (ThroneColours::red.interpolatedWith (ThroneColours::gold, 0.35f));
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        g.drawText ("POCKET % - CARVE -" + juce::String (carve, 1) + " dB",
                    box.withHeight (16.0f).translated (0.0f, 72.0f),
                    juce::Justification::centred, false);
    }
    else
    {
        g.setColour (ThroneColours::gold);
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        g.drawText ("POCKET %", box.withHeight (16.0f).translated (0.0f, 72.0f),
                    juce::Justification::centred, false);
    }
}

//==============================================================================
// The live EQ analyzer, inside the spec glass (254,914,1378,84).
// Red bars + a gold trace, both from the same 8 real bands
// (spec S8 C1 - the EQ is display-only, so no node handles).
// Rasterised offscreen and BLITTED into the glass rectangle:
// containment is a property of the blit, not of any clip
// (fix round 2). The vertical map is round 9's: a plain linear
// -52..0 dB window (norm = (v+38)/52) so real programme lives in
// the MIDDLE band of the box - 0 dB at 0.73, the quietest band of
// his track at 0.36 - never a line pinned to the ceiling.
void ThroneContent::renderSpectrumImage()
{
    const int numBands = 8;
    const auto glass = kGlass.toFloat();
    const auto play = glass.reduced (6.0f, 6.0f);
    constexpr int ss = 1;   // 1x design px: still 2x oversampled at his size (glass displays at ~0.49 scale), half the raster cost (bug-hunt F2)

    auto cleanDb = [] (float v)
    {
        // A non-finite band value must read as silence, never as a
        // wild trace point (see feedSpectrum's sanitising).
        return std::isfinite (v) ? juce::jlimit (-70.0f, 0.0f, v) : -70.0f;
    };

    // First paint: snap every trace to the processor's CURRENT band
    // values, so no phantom line hangs at the top on window open.
    if (! spectrumInit)
    {
        spectrumInit = true;
        for (int b = 0; b < numBands; ++b)
            spectrumDisplay[b] = spectrumSlow[b]
                = cleanDb (processor.getSpectrumBandDb (b));
    }

    // Tamed ballistics (fix round 1): fast trace + slow echo.
    for (int b = 0; b < numBands; ++b)
    {
        const float db = cleanDb (processor.getSpectrumBandDb (b));

        float& fast = spectrumDisplay[b];
        fast += (db - fast) * (db > fast ? 0.38f : 0.055f);

        float& slow = spectrumSlow[b];
        slow += (db - slow) * (db > slow ? 0.12f : 0.02f);
    }

    if (! spectrumImage.isValid())
        spectrumImage = juce::Image (juce::Image::ARGB,
                                     (int) (glass.getWidth() * ss),
                                     (int) (glass.getHeight() * ss), true);
    spectrumImage.clear (spectrumImage.getBounds(), juce::Colours::transparentBlack);

    juce::Graphics ig (spectrumImage);
    ig.addTransform (juce::AffineTransform::translation (-glass.getX(), -glass.getY())
                         .followedBy (juce::AffineTransform::scale ((float) ss)));

    // The dark glass, fully opaque: the only things in the box
    // are the live bars and trace.
    {
        juce::Path tintPath;
        tintPath.addRoundedRectangle (glass, 6.0f);
        ig.setColour (juce::Colour (0xff04050d));
        ig.fillPath (tintPath);
        ig.setColour (ThroneColours::goldDeep.withAlpha (0.55f));
        ig.drawRoundedRectangle (glass.reduced (0.75f), 6.0f, 1.5f);
    }

    // Catmull-Rom interpolation of the 8 measured bands.
    auto bandValue = [numBands] (const float* vals, float t)
    {
        const int idx = juce::jmin ((int) t, numBands - 2);
        const float f = t - (float) idx;
        auto P = [&vals, numBands] (int k)
        {
            return vals[juce::jlimit (0, numBands - 1, k)];
        };
        return 0.5f * ((2.0f * P (idx))
                       + (-P (idx - 1) + P (idx + 1)) * f
                       + (2.0f * P (idx - 1) - 5.0f * P (idx)
                          + 4.0f * P (idx + 1) - P (idx + 2)) * f * f
                       + (-P (idx - 1) + 3.0f * P (idx)
                          - 3.0f * P (idx + 1) + P (idx + 2)) * f * f * f);
    };
    auto normOf = [] (float v)
    {
        return juce::jlimit (0.0f, 1.0f, (v + 38.0f) / 52.0f);
    };

    // Red bars (the reference's look): 96 columns across the
    // playground, height = the band value at that column.
    {
        const int cols = 96;
        const float colW = play.getWidth() / (float) cols;
        for (int i = 0; i < cols; ++i)
        {
            const float t = (float) i / (float) (cols - 1) * (float) (numBands - 1);
            const float norm = normOf (bandValue (spectrumDisplay, t));
            const float h = norm * play.getHeight();
            if (h < 0.75f)
                continue;
            ig.setColour (juce::Colour (0xffe01e26).withAlpha (0.50f + 0.38f * norm));
            ig.fillRect (play.getX() + (float) i * colW + colW * 0.16f,
                         play.getBottom() - h, colW * 0.68f, h);
        }
    }

    auto makeTrace = [&play, &bandValue, &normOf, numBands] (const float* vals)
    {
        juce::Path path;
        const int steps = 64;
        for (int i = 0; i <= steps; ++i)
        {
            const float t = (float) i / (float) steps * (float) (numBands - 1);
            const float norm = normOf (bandValue (vals, t));
            const float px = play.getX() + play.getWidth() * (float) i / (float) steps;
            const float py = play.getY() + (1.0f - norm) * play.getHeight();
            if (i == 0) path.startNewSubPath (px, py);
            else        path.lineTo (px, py);
        }
        return path;
    };

    auto drawTrace = [&ig] (juce::Path& path, juce::Colour col, float width)
    {
        ig.setColour (col.withAlpha (0.15f));
        ig.strokePath (path, juce::PathStrokeType (width * 3.2f,
                                                   juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
        ig.setColour (col);
        ig.strokePath (path, juce::PathStrokeType (width,
                                                   juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
    };

    auto echoPath = makeTrace (spectrumSlow);
    auto mainPath = makeTrace (spectrumDisplay);
    // The echo rides softer so it reads as the main trace's
    // shadow, not a second line - one curve in the box.
    drawTrace (echoPath, ThroneColours::gold.withAlpha (0.22f), 1.6f);
    drawTrace (mainPath, ThroneColours::gold, 2.2f);
}

void ThroneContent::drawSpectrum (juce::Graphics& g)
{
    renderSpectrumImage();
    if (spectrumImage.isValid())
        g.drawImage (spectrumImage, kGlass.toFloat());
}

//==============================================================================
// The static layer (spec S6 layer 2), rendered ONCE: the baked
// face plus every code-drawn plate/frame/matte. paint() blits
// this image; the dynamic zones paint over it. Mattes retire art
// features that disagree with the box map (rounds 9/10 method):
// the art's number boxes (taller than spec), its side plates
// (~100 px low), its EQ glass and scale (wider than spec) and its
// preset frame - each is covered with panel tone and the spec
// box is drawn clean over it.
void ThroneContent::buildStaticImage()
{
    staticImage = juce::Image (juce::Image::ARGB, designWidth, designHeight, true);
    juce::Graphics g (staticImage);

    if (faceRest.isValid())
        g.drawImage (faceRest, juce::Rectangle<float> (0.0f, 0.0f,
                                                       (float) designWidth,
                                                       (float) designHeight),
                     juce::RectanglePlacement::stretchToFit, false);
    else
        g.fillAll (ThroneColours::background);

    const auto panelGrad = [] (juce::Graphics& gg, juce::Rectangle<float> r)
    {
        juce::ColourGradient grad (juce::Colour (0xff181009), r.getX(), r.getY(),
                                   juce::Colour (0xff0e0906), r.getX(), r.getBottom(), false);
        gg.setGradientFill (grad);
        gg.fillRect (r);
    };

    // --- POCKET cushion matte -------------------------------------
    // The disc sits on the throne cushion (velvet x 914..1314,
    // y 330..519 in the art); its bottom crosses onto the seat's
    // gold base trim. A velvet matte in the cushion's own reds
    // retires the trim under the disc, and the knob casts a soft
    // shadow on it (round-10 method).
    {
        juce::ColourGradient velvet (juce::Colour (0xff7a0e14), 1120.0f, 440.0f,
                                     juce::Colour (0xff1c0205), 1120.0f, 580.0f, true);
        g.setGradientFill (velvet);
        g.fillEllipse (996.0f, 368.0f, 248.0f, 204.0f);
        g.setColour (juce::Colours::black.withAlpha (0.30f));
        g.fillEllipse (1050.0f, 404.0f, 140.0f, 140.0f);
    }

    // --- Number-box mattes + the panel divider line ----------------
    // The art's number boxes span ~(axis-97, 548)..(axis+97, 628);
    // the spec pill is (axis-90, 566, 180, 50). Matte the art box
    // away, restore the divider line the matte crosses, and the
    // live pill (dynamic layer) is the one and only number box.
    for (int i = 0; i < 5; ++i)
    {
        const float ax = (float) kKnobAxes[i];
        panelGrad (g, juce::Rectangle<float> (ax - 105.0f, 540.0f, 210.0f, 96.0f));
        g.setColour (juce::Colour (0xff8a6a20));
        g.fillRect (ax - 105.0f, 604.0f, 210.0f, 2.0f);
    }

    // --- Side mattes (the art's plates sit ~100 px low) ------------
    panelGrad (g, juce::Rectangle<float> (92.0f, 545.0f, 222.0f, 362.0f));
    panelGrad (g, juce::Rectangle<float> (1916.0f, 545.0f, 240.0f, 362.0f));

    // --- The code-drawn plates (spec S3 plate rects) ---------------
    auto drawPlate = [&g] (juce::Rectangle<float> plate)
    {
        juce::ColourGradient grad (juce::Colour (0xff1a1109), plate.getX(), plate.getY(),
                                   juce::Colour (0xff0c0805), plate.getX(), plate.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRect (plate);
        g.setColour (ThroneColours::goldDeep);
        g.drawRect (plate, 2.5f);
        g.setColour (ThroneColours::gold.withAlpha (0.35f));
        g.drawRect (plate.reduced (6.0f), 1.0f);
        g.setColour (ThroneColours::goldDeep.withAlpha (0.8f));
        for (auto corner : { plate.getTopLeft(), plate.getTopRight(),
                             plate.getBottomLeft(), plate.getBottomRight() })
        {
            const float sx = corner.x + (corner.x < plate.getCentreX() ? 13.0f : -13.0f);
            const float sy = corner.y + (corner.y < plate.getCentreY() ? 13.0f : -13.0f);
            g.fillEllipse (sx - 4.0f, sy - 4.0f, 8.0f, 8.0f);
        }
    };
    drawPlate (juce::Rectangle<float> (88.0f, 540.0f, 230.0f, 310.0f));    // BYPASS
    drawPlate (juce::Rectangle<float> (1922.0f, 540.0f, 230.0f, 310.0f));  // A/B

    // BYPASS caption + crown glyph (spec: caption is art-zone
    // (108,562,190,36); the glyph rides just above the words).
    drawCrownGlyph (g, juce::Rectangle<float> (182.0f, 556.0f, 42.0f, 28.0f),
                    ThroneColours::gold);
    g.setColour (ThroneColours::gold);
    g.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    g.drawText ("BYPASS", juce::Rectangle<float> (108.0f, 586.0f, 190.0f, 28.0f),
                juce::Justification::centred, false);

    // A/B mini-crown (spec (2012,556,50,36)) + "A / B" caption
    // (spec (1952,712,170,34)).
    drawCrownGlyph (g, juce::Rectangle<float> (2012.0f, 556.0f, 50.0f, 36.0f),
                    ThroneColours::gold);
    g.setColour (ThroneColours::gold);
    g.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    g.drawText ("A / B", juce::Rectangle<float> (1952.0f, 712.0f, 170.0f, 34.0f),
                juce::Justification::centred, false);

    // --- EQ strip ---------------------------------------------------
    // Matte the art's glass + scale + the strip's right end, then
    // the spec frame: label cell, glass backing, freq scale under
    // the glass at log positions matching the trace's axis.
    g.setColour (juce::Colour (0xff0b0806));
    g.fillRect (juce::Rectangle<float> (120.0f, 885.0f, 1740.0f, 205.0f));
    {
        auto frame = juce::Rectangle<float> (88.0f, 902.0f, 1560.0f, 128.0f);
        g.setColour (juce::Colour (0xff100c07));
        g.fillRect (frame);
        g.setColour (ThroneColours::goldDeep);
        g.drawRect (frame, 2.5f);
        g.setColour (ThroneColours::gold.withAlpha (0.35f));
        g.drawRect (frame.reduced (6.0f), 1.0f);

        g.setColour (juce::Colour (0xff04050d));
        g.fillRect (kGlass.toFloat());

        g.setColour (ThroneColours::gold);
        g.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)));
        g.drawText ("EQ", juce::Rectangle<float> (88.0f, 928.0f, 150.0f, 44.0f),
                    juce::Justification::centred, false);
        g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        g.drawText ("ANALYZER", juce::Rectangle<float> (88.0f, 976.0f, 150.0f, 20.0f),
                    juce::Justification::centred, false);

        // Freq scale (spec: art-zone (254,1002,1378,24)) - drawn
        // in code because the art's own scale spans its wider
        // glass and would misalign with the trace's axis.
        g.setColour (ThroneColours::goldDeep);
        g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        const char* labels[10] = { "20", "50", "100", "200", "500",
                                   "1K", "2K", "5K", "10K", "20K" };
        const double freqs[10] = { 20, 50, 100, 200, 500,
                                   1000, 2000, 5000, 10000, 20000 };
        for (int i = 0; i < 10; ++i)
        {
            const float fx = 254.0f + 1378.0f
                             * (float) (std::log10 (freqs[i] / 20.0) / 3.0);
            g.drawText (labels[i],
                        juce::Rectangle<float> (fx - 30.0f, 1002.0f, 60.0f, 22.0f),
                        juce::Justification::centred, false);
        }
    }

    // --- PRESET frame ------------------------------------------------
    g.setColour (juce::Colour (0xff0b0806));
    g.fillRect (juce::Rectangle<float> (1660.0f, 885.0f, 500.0f, 160.0f));
    {
        auto frame = juce::Rectangle<float> (1672.0f, 902.0f, 480.0f, 128.0f);
        g.setColour (juce::Colour (0xff100c07));
        g.fillRect (frame);
        g.setColour (ThroneColours::goldDeep);
        g.drawRect (frame, 2.5f);
        g.setColour (ThroneColours::gold.withAlpha (0.35f));
        g.drawRect (frame.reduced (6.0f), 1.0f);
        g.setColour (ThroneColours::gold);
        g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
        g.drawText ("PRESET", juce::Rectangle<float> (1692.0f, 912.0f, 440.0f, 32.0f),
                    juce::Justification::centred, false);
    }
}

//==============================================================================
// Dynamic zones. Each is called from paint() only when the
// repaint clip intersects its rect (bug-hunt F2).

void ThroneContent::drawCrownState (juce::Graphics& g)
{
    const int status = processor.getLearnStatus();
    const auto ring = kRing.toFloat();

    // Aura while learning (soft gold bloom inside the ring).
    if (status == 1)
    {
        const float pulse = 0.5f + 0.5f * std::sin (learnPulse * 2.0f);
        g.setColour (ThroneColours::gold.withAlpha (0.05f + 0.06f * pulse));
        g.fillEllipse (ring.reduced (18.0f, 12.0f));
    }

    // The state ring AROUND the crown (fix round 2's rule: the
    // aura alone was invisible in a real room): LEARNING = a
    // thick gold ring breathing with the pulse; LEARNED = a
    // steady bright ring with an inner echo; TOO SHORT = red.
    if (status == 1)
    {
        const float pulse = 0.5f + 0.5f * std::sin (learnPulse * 2.0f);
        g.setColour (ThroneColours::gold.withAlpha (0.10f + 0.10f * pulse));
        g.drawEllipse (ring, 16.0f);
        g.setColour (ThroneColours::goldBright.withAlpha (0.60f + 0.40f * pulse));
        g.drawEllipse (ring.reduced (8.0f, 8.0f), 7.0f);
    }
    else if (status == 2)
    {
        g.setColour (ThroneColours::goldBright.withAlpha (0.95f));
        g.drawEllipse (ring.reduced (8.0f, 8.0f), 5.0f);
        g.setColour (ThroneColours::gold.withAlpha (0.55f));
        g.drawEllipse (ring.reduced (18.0f, 14.0f), 2.0f);
    }
    else if (status == 3)
    {
        g.setColour (ThroneColours::red.withAlpha (0.90f));
        g.drawEllipse (ring.reduced (8.0f, 8.0f), 5.0f);
    }
}

void ThroneContent::drawABStatus (juce::Graphics& g)
{
    // Spec S4: the COMPARE status lives INSIDE the A/B plate -
    // two centred lines under the "A / B" caption. (The old
    // build's floating plaque above the panel caused two rounds
    // of sliver fights; inside the plate it can crowd nothing.)
    auto zone = kABStatus.toFloat();
    g.setColour (ThroneColours::gold);
    g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
    g.drawText (abLine1, zone.withHeight (30.0f), juce::Justification::centred, false);
    g.setColour (ThroneColours::goldDeep);
    g.drawText (abLine2, zone.withHeight (30.0f).translated (0.0f, 34.0f),
                juce::Justification::centred, false);
}

void ThroneContent::drawBypassState (juce::Graphics& g)
{
    const bool bypassed = processor.getValueTreeState()
                              .getRawParameterValue ("bypass")->load() > 0.5f;
    g.setColour (bypassed ? ThroneColours::red : ThroneColours::goldDeep);
    g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
    g.drawText (bypassed ? "BYPASSED" : "ACTIVE", kBypassState.toFloat(),
                juce::Justification::centred, false);
}

void ThroneContent::drawNumberBox (juce::Graphics& g, int knobIndex)
{
    // Spec S3: the number box (axis-90,566,180,50) - an opaque
    // black pill with a gold edge and the rounded value in gold.
    // Numbers ALWAYS visible (blueprint); painted by the content
    // (not the slider's L&F) so a value change repaints only this
    // box (bug-hunt F2).
    juce::Slider* sliders[5] = { &knockSlider, &glueSlider, &spaceSlider,
                                 &airSlider, &rideSlider };
    auto pill = numberBox (knobIndex).toFloat();
    g.setColour (juce::Colour (0xff0a0806));
    g.fillRoundedRectangle (pill, 6.0f);
    g.setColour (ThroneColours::goldDeep);
    g.drawRoundedRectangle (pill, 6.0f, 1.6f);
    g.setColour (ThroneColours::gold);
    g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
    g.drawText (juce::String ((int) std::round (sliders[knobIndex]->getValue())),
                pill, juce::Justification::centred, false);
}

//==============================================================================
ThroneContent::ThroneContent (ThroneProcessor& p)
    : processor (p)
{
    setLookAndFeel (&lookAndFeel);

    faceRest = juce::ImageFileFormat::loadFrom (ThroneFaceData::throneFaceRest,
                                                ThroneFaceData::throneFaceRestSize);

    // Baked preset words (see PresetTextData.h).
    const unsigned char* textData[5] = { ThronePresetText::thronePresetText0,
                                         ThronePresetText::thronePresetText1,
                                         ThronePresetText::thronePresetText2,
                                         ThronePresetText::thronePresetText3,
                                         ThronePresetText::thronePresetText4 };
    const int textSizes[5] = { ThronePresetText::thronePresetText0Size,
                               ThronePresetText::thronePresetText1Size,
                               ThronePresetText::thronePresetText2Size,
                               ThronePresetText::thronePresetText3Size,
                               ThronePresetText::thronePresetText4Size };
    for (int i = 0; i < 5; ++i)
        presetTextImages[i] = juce::ImageFileFormat::loadFrom (textData[i], textSizes[i]);
    presetBox.ownerImages = presetTextImages;

    // POCKET: the hero rotary on the throne cushion.
    pocketSlider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    pocketSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    pocketSlider.setComponentID ("pocketKnob");
    addAndMakeVisible (pocketSlider);

    // The five knobs on the spec row.
    for (auto* s : { &knockSlider, &glueSlider, &spaceSlider, &airSlider, &rideSlider })
    {
        s->setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->setComponentID ("miniKnob");
        addAndMakeVisible (*s);
    }

    // Preset picker in the spec box (bottom right).
    addAndMakeVisible (presetBox);
    presetBox.onSelect = [this] (int idx)
    {
        if (idx >= 0 && idx != lastAppliedPreset)
        {
            lastAppliedPreset = idx;
            presetBox.setCurrentIndex (idx);
            if (auto* param = processor.getValueTreeState().getParameter ("preset"))
                param->setValueNotifyingHost (param->convertTo0to1 ((float) idx));
            processor.applyPreset (idx);
        }
    };

    // COMPARE A-B: two circles inside the A/B plate.
    abButtonA.setComponentID ("abA");
    abButtonB.setComponentID ("abB");
    addAndMakeVisible (abButtonA);
    addAndMakeVisible (abButtonB);
    abButtonA.onClick = [this] { selectAB (0); };
    abButtonB.onClick = [this] { selectAB (1); };

    bypassButton.setComponentID ("bypassJewel");
    addAndMakeVisible (bypassButton);

    // Crown LEARN: transparent toggle over the crown.
    learnButton.setComponentID ("crownLearn");
    addAndMakeVisible (learnButton);

    auto& vts = processor.getValueTreeState();
    pocketAttachment = std::make_unique<SliderAttachment> (vts, "pocket", pocketSlider);
    knockAttachment = std::make_unique<SliderAttachment> (vts, "knock", knockSlider);
    glueAttachment = std::make_unique<SliderAttachment> (vts, "glue", glueSlider);
    spaceAttachment = std::make_unique<SliderAttachment> (vts, "space", spaceSlider);
    airAttachment = std::make_unique<SliderAttachment> (vts, "air", airSlider);
    rideAttachment = std::make_unique<SliderAttachment> (vts, "ride", rideSlider);
    bypassAttachment = std::make_unique<ButtonAttachment> (vts, "bypass", bypassButton);
    learnAttachment = std::make_unique<ButtonAttachment> (vts, "learn", learnButton);

    // The preset box is driven manually (like A-B below): it shows
    // the stored choice on window reopen without re-applying it over
    // settings the user has since changed; the timer applies an
    // external change of the parameter exactly once.
    lastAppliedPreset = (int) std::round (vts.getRawParameterValue ("preset")->load());
    presetBox.setCurrentIndex (lastAppliedPreset);
    lastAppliedAB = (int) std::round (vts.getRawParameterValue ("ab")->load());
    abButtonA.setToggleState (lastAppliedAB == 0, juce::dontSendNotification);
    abButtonB.setToggleState (lastAppliedAB == 1, juce::dontSendNotification);
    // Seed / reconcile the A-B snapshot before the first timer
    // tick, so a session restored from an older state opens with
    // both COMPARE sides real - the first click can no longer be a
    // silent lights-only flip (see reconcileABOnOpen).
    processor.reconcileABOnOpen();
    refreshABStatusText();
    lastLearnStatus = processor.getLearnStatus();

    buildStaticImage();

    // Dirty-region trackers start at the current state, so the
    // first timer tick repaints nothing (bug-hunt F2).
    lastPocketShown = vts.getRawParameterValue ("pocket")->load();
    lastCarveShown = processor.getCarveReductionDb();
    lastStatusShown = lastLearnStatus;
    lastStatusTextShown = learnStatusText;
    lastABLineShown = abLine1 + abLine2;
    lastBypassShown = (int) std::round (vts.getRawParameterValue ("bypass")->load());
    {
        juce::Slider* sliders[5] = { &knockSlider, &glueSlider, &spaceSlider,
                                     &airSlider, &rideSlider };
        for (int i = 0; i < 5; ++i)
            lastKnobShown[i] = (int) std::round (sliders[i]->getValue());
    }

    setSize (designWidth, designHeight);
    startTimerHz (30);
}

ThroneContent::~ThroneContent()
{
    setLookAndFeel (nullptr);
}

void ThroneContent::selectAB (int index)
{
    if (index != lastAppliedAB)
    {
        lastAppliedAB = index;
        if (auto* param = processor.getValueTreeState().getParameter ("ab"))
            param->setValueNotifyingHost (param->convertTo0to1 ((float) index));
        processor.applyAB (index);
    }
    abButtonA.setToggleState (index == 0, juce::dontSendNotification);
    abButtonB.setToggleState (index == 1, juce::dontSendNotification);
    refreshABStatusText();
}

void ThroneContent::refreshABStatusText()
{
    // The B side's name is honest about what B recalls: the LEARNED
    // sound once a pass has landed, the current PRESET before that.
    // Spec S4: two lines inside the A/B plate.
    if (lastAppliedAB == 0)
    {
        abLine1 = "COMPARE: A";
        abLine2 = "YOUR SOUND";
    }
    else
    {
        abLine1 = "COMPARE: B";
        abLine2 = processor.getLearnStatus() == 2 ? "LEARNED" : "PRESET";
    }
}

void ThroneContent::timerCallback()
{
    // Preset discipline: an external change of the "preset"
    // parameter (host automation / state restore) applies exactly
    // once here; a change made through the box itself has already
    // applied and set the guard in onSelect.
    const int presetIdx = (int) std::round (
        processor.getValueTreeState().getRawParameterValue ("preset")->load());
    if (presetIdx != lastAppliedPreset)
    {
        lastAppliedPreset = presetIdx;
        presetBox.setCurrentIndex (presetIdx);
        processor.applyPreset (presetIdx);
    }

    // Same discipline for A-B.
    const int abIdx = (int) std::round (
        processor.getValueTreeState().getRawParameterValue ("ab")->load());
    if (abIdx != lastAppliedAB)
    {
        lastAppliedAB = abIdx;
        abButtonA.setToggleState (abIdx == 0, juce::dontSendNotification);
        abButtonB.setToggleState (abIdx == 1, juce::dontSendNotification);
        processor.applyAB (abIdx);
        refreshABStatusText();
    }

    // LEARN finishing on its own flips the toggle off in the
    // processor; mirror it here.
    if (processor.consumeLearnAutoFinalized())
        learnButton.setToggleState (false, juce::dontSendNotification);

    const int status = processor.getLearnStatus();
    if (status == 1)
    {
        const int secs = (int) processor.getLearnElapsedSeconds();
        learnStatusText = "LEARNING... " + juce::String (secs) + "s";
        learnPulse += 0.35f;
    }
    else if (status == 2)
    {
        learnStatusText = "READY \u2014 LEARNED! FINISHED";
    }
    else if (status == 3)
    {
        learnStatusText = "TOO SHORT \u2014 TRY AGAIN";
    }
    else
    {
        learnStatusText = "PRESS THE CROWN \u2014 LEARN";
    }
    if (status != lastLearnStatus)
        refreshABStatusText();   // a landed pass renames the B side
    lastLearnStatus = status;

    //==========================================================================
    // Dirty-region repaint (bug-hunt F2). The old build ended this
    // callback with a bare repaint() - the whole 2240x1120 face,
    // 30 times a second, forever. Now each dynamic zone is
    // repainted only when its inputs moved; the components
    // (sliders, buttons, preset box) repaint themselves on their
    // own changes as JUCE components always have.
    //==========================================================================

    // Spectrum: any band moved more than 0.05 dB.
    {
        bool moved = ! bandsInit;
        for (int b = 0; b < 8; ++b)
        {
            const float v = processor.getSpectrumBandDb (b);
            if (bandsInit && std::abs (v - lastBands[b]) > 0.05f)
                moved = true;
            lastBands[b] = v;
        }
        bandsInit = true;
        if (moved)
            repaint (kGlass);
    }

    // Centre stack plate: POCKET value or carve depth moved.
    {
        const float pocket = processor.getValueTreeState()
                                 .getRawParameterValue ("pocket")->load();
        const float carve = processor.getCarveReductionDb();
        if (std::abs (pocket - lastPocketShown) > 0.01f
            || std::abs (carve - lastCarveShown) > 0.05f)
        {
            lastPocketShown = pocket;
            lastCarveShown = carve;
            repaint (kStack);
        }
    }

    // Crown ring + stack plate: status or its words changed (the
    // status line is the stack plate's top line now);
    // while LEARNING the ring breathes, so it repaints per tick.
    if (status != lastStatusShown || learnStatusText != lastStatusTextShown)
    {
        lastStatusShown = status;
        lastStatusTextShown = learnStatusText;
        repaint (kStack);
        repaint (kRingZone);
    }
    else if (status == 1)
    {
        repaint (kRingZone);
    }

    // COMPARE status lines.
    if (abLine1 + abLine2 != lastABLineShown)
    {
        lastABLineShown = abLine1 + abLine2;
        repaint (kABStatus);
    }

    // BYPASS state line.
    {
        const int bypass = (int) std::round (
            processor.getValueTreeState().getRawParameterValue ("bypass")->load());
        if (bypass != lastBypassShown)
        {
            lastBypassShown = bypass;
            repaint (kBypassState);
        }
    }

    // Number boxes: a knob's rounded value changed.
    {
        juce::Slider* sliders[5] = { &knockSlider, &glueSlider, &spaceSlider,
                                     &airSlider, &rideSlider };
        for (int i = 0; i < 5; ++i)
        {
            const int v = (int) std::round (sliders[i]->getValue());
            if (v != lastKnobShown[i])
            {
                lastKnobShown[i] = v;
                repaint (numberBox (i));
            }
        }
    }
}

//==============================================================================
void ThroneContent::paint (juce::Graphics& g)
{
    // The static layer: one blit (bug-hunt F2 - the face, plates
    // and frames were re-drawn from scratch on every paint).
    if (staticImage.isValid())
        g.drawImageAt (staticImage, 0, 0);
    else if (faceRest.isValid())
        g.drawImage (faceRest, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit, false);
    else
        g.fillAll (ThroneColours::background);

    // Dynamic zones, each drawn only when this paint's clip
    // touches it - a repaint of the readout never re-renders the
    // spectrum, and vice versa.
    const auto clip = g.getClipBounds();
    if (clip.intersects (kGlass))       drawSpectrum (g);
    if (clip.intersects (kStack))       drawPocketReadout (g);
    if (clip.intersects (kRingZone))    drawCrownState (g);
    if (clip.intersects (kABStatus))    drawABStatus (g);
    if (clip.intersects (kBypassState)) drawBypassState (g);
    for (int i = 0; i < 5; ++i)
        if (clip.intersects (numberBox (i)))
            drawNumberBox (g, i);
}

void ThroneContent::resized()
{
    // Every bound is the spec box (face-v2/LAYOUT-SPEC.md S3).
    pocketSlider.setBounds (1000, 388, 240, 160);

    for (int i = 0; i < 5; ++i)
    {
        juce::Slider* sliders[5] = { &knockSlider, &glueSlider, &spaceSlider,
                                     &airSlider, &rideSlider };
        sliders[i]->setBounds (kKnobAxes[i] - 105, 622, 210, 204);
    }

    presetBox.setBounds (1692, 952, 440, 58);
    abButtonA.setBounds (1946, 616, 84, 84);
    abButtonB.setBounds (2046, 616, 84, 84);
    learnButton.setBounds (870, 94, 500, 168);
    bypassButton.setBounds (138, 615, 130, 130);
}

//==============================================================================
ThroneEditor::ThroneEditor (ThroneProcessor& p)
    : AudioProcessorEditor (&p), content (p)
{
    addAndMakeVisible (content);
    content.setSize (ThroneContent::designWidth, ThroneContent::designHeight);

    setResizable (true, true);
    if (auto* constrainer = getConstrainer())
    {
        constrainer->setFixedAspectRatio ((double) ThroneContent::designWidth
                                          / (double) ThroneContent::designHeight);
        setResizeLimits (550, 275,
                         ThroneContent::designWidth, ThroneContent::designHeight);
    }
    setSize (1100, 550);
}

void ThroneEditor::paint (juce::Graphics& g)
{
    // Near-black mat behind the content for any letterbox slack
    // (non-2:1 host windows); at 2:1 there is no slack at all -
    // the frameShrink mat of the old build is retired (spec S1).
    g.fillAll (juce::Colour (0xff0b0906));
}

void ThroneEditor::resized()
{
    // Spec S1: uniform scale, centred - no shrink, no bias. The
    // content fills the window edge to edge at any 2:1 size.
    const float scale = juce::jmin ((float) getWidth() / (float) ThroneContent::designWidth,
                                    (float) getHeight() / (float) ThroneContent::designHeight);
    const float tx = ((float) getWidth()  - (float) ThroneContent::designWidth  * scale) * 0.5f;
    const float ty = ((float) getHeight() - (float) ThroneContent::designHeight * scale) * 0.5f;
    content.setTransform (juce::AffineTransform::scale (scale).translated (tx, ty));
}
