#include "PluginEditor.h"
#include "FaceData.h"
#include "PresetTextData.h"

#include <cmath>

//==============================================================================
// All positions below are DESIGN coordinates (1200 x 600),
// re-measured off the approved artwork (2240 x 1120) with grid
// overlays + gold-cluster analysis (the first measurement pass was
// taken at a wrong x scale and put every overlay right of its
// printed feature - the offsets grew across the row, the tell-tale
// of a scale error; these are the corrected values).
//
// FIX ROUND 3 - the face below is the NEW approved face
// (whole-crown design, blessed 2026-12-04).
//
// FIX ROUND 4 - the round-3 overlay numbers were re-measured and
// several were WRONG (his annotated render: discs off their seats
// covering the labels' first letters, rings peeking, pills
// off-centre, A plate hanging below its frame, status plaque
// clipped at the window bottom, POCKET out of its frame). The
// round-3 pillcheck proved alignment by centre-of-brightness,
// which the printed discs' gem clusters bias - the wrong metric.
// Round 4 re-measured the PRINT by bounding box (labelled 5 px
// grid overlays read twice + Hough/radial edge profiles + printed
// digit and label glyph bboxes) and the LIVE paint by bbox in the
// new harness mode "aligncheck" (see fix-round4/REPORT.md):
//   LEARN crown:      COMPLETE inside the frame: points top
//                     y ~55, LEARN band y 100..132, pearl
//                     extremes x 478..712, centre (600, ~94)
//   POCKET knob:      printed FACE (the smooth disc the live
//                     knob replaces) centre (598, 287), bbox
//                     ~(562, 254)..(634, 320); the jeweled ring
//                     around it spans ~(548, 243)..(648, 327)
//                     and STAYS VISIBLE - the live disc (r 30)
//                     covers the face only. The printed POCKET
//                     nameplate below spans (548, 313)..
//                     (650, 333): the live disc bottom (316)
//                     clears its letters (top ~317). The
//                     printed readout frame spans (673, 250)..
//                     (822, 312), its dark interior (683, 258)..
//                     (812, 303) - the live panel sits inside it
//   bottom knobs:     axes (printed digit + label centres agree
//                     within ~1 px): KNOCK 331, GLUE 467,
//                     SPACE 599, AIR 734, RIDE 869. Printed FACE
//                     per knob: centre (axis, 433), radius ~16
//                     (bbox (axis-16, 417)..(axis+16, 449));
//                     the jeweled ring spans ~(axis-25, 414)..
//                     (axis+25, 453) and STAYS VISIBLE. Printed
//                     number boxes: (axis-26, 388)..(axis+26,
//                     412) - 52 x 24, centre (axis, 400).
//                     Printed labels: main glyphs y 458.6..
//                     466.6, sub-labels y 469.8..476.2 - the
//                     live disc bottom (449) clears them by ~10
//   EQ analyzer:      outer window (102, 472)..(398, 578); the
//                     grid glass inside it is (111, 482)..
//                     (387, 569); the printed curve dances in
//                     x 118..379, y 506..552 - the live trace
//                     playground is (116, 498, 268 x 52)
//   preset box:       (404, 476)..(808, 578), inner gold border
//                     (415, 490)..(793, 570)
//   COMPARE plates:   printed frames A (848, 497)..(967, 527),
//                     B (982, 497)..(1100, 527); inner openings
//                     A (855, 502)..(960, 522), B (989, 502)..
//                     (1093, 522). The buttons sit on the frames;
//                     the L&F draws the live plate INSIDE the
//                     opening (inset 7 x 5). Printed COMPARE
//                     caption strips below end at y ~548, the
//                     panel bottom border runs at y ~560..568 -
//                     no room under the plates, so the status
//                     plaque moved to the empty black band ABOVE
//                     the panel, centred (990, 467), clear of
//                     RIDE's labels (end x 889) and of the panel
//                     screw (x ~1085). Fix round 7: dropped to
//                     centre (990, 479) - a printed highlight
//                     fleck at (1049..1055, 448..461) crowded
//                     the old home's ring zone
//   throne seat:      the red cushion front spans roughly
//                     (495, 348)..(705, 390) - the LEARN status
//                     plate sits centred (600, 358) on it
//   BYPASS pill:      the empty black band left of KNOCK at
//                     (148, 437) - clear of the panel screw at
//                     (120..140, 443..462) and of KNOCK's disc
//
// FIX ROUND 5 - ZERO SLIVERS (his annotated round-4 render: the
// printed "POCKET %" caption ghosting under the readout panel,
// the preset box and A/B plates looking PASTED ON TOP of their
// printed frames). Round 4's print numbers for the bottom band
// were wrong again - it measured the plates' outer PANEL and
// guessed the readout interior - and its standard ("inside the
// frame on all sides") still left printed lines half-covered.
// Round 5 re-measured the baked face a third way (native-res
// 2240 x 1120 line/glyph scans + labelled grids, fix-round5/work)
// and the standard is now: every live overlay either sits fully
// INSIDE its printed frame's inner opening with an even margin,
// or EXACTLY COVERS its printed frame (same bbox +/-1 px) - the
// eye sees ONE box, never a sliver, doubled edge or ghost line.
//   readout:    printed frame outer (674, 250)..(820, 314); the
//               dark WINDOW inside it is (687, 258)..(806, 307),
//               holding the printed digits (692..770, 265..294),
//               a divider line at y ~297 and the printed caption
//               "POCKET %" at y 300..305. Round 4's panel bottom
//               (302) SLICED the caption - the ghost he circled.
//               The live panel now EXACTLY COVERS the window:
//               (687, 257)..(807, 308), square corners, opaque,
//               no border stroke (the window's edge is the frame)
//   preset box: printed PANEL (401, 477)..(808, 574); its gold
//               PINSTRIPE (top y 491..494, bottom y 567..569,
//               left x 418, right x 789..790, chamfer ~9) frames
//               the inner opening (420, 494)..(788, 566). Round
//               4's live box sat on the PANEL perimeter with its
//               own double border + drop shadow while the printed
//               pinstripe sat 13 px inside it - the pasted slab.
//               The live box now sits INSIDE the opening: patch
//               (423, 497)..(785, 563), chamfer 5, gradient fill,
//               NO border, NO shadow - the printed pinstripe is
//               the one and only border. The baked words are
//               drawn from their glyph bbox (alpha scan of the
//               PNGs) scaled to the patch, centred - the print's
//               own layout. Patch top (497) clears the knob
//               sub-labels (print y 470..477) by ~20 px
//   plates:     the printed plates are chamfered plaques whose
//               gold PINSTRIPE is the plate: A outer (846, 497)..
//               (951, 532), B outer (970, 497)..(1075, 532) -
//               both 105 x 35, chamfer ~8, letters centred
//               (898, 514) / (1022, 514). (Round 4's "frames"
//               (848, 497)..(967, 527) were the surrounding panel
//               + glow halo, and its "openings" were just the
//               plates' mid-band - the live plate covered the
//               middle and left the pinstripe's top and bottom
//               lines sticking out: the doubling he circled.)
//               The live plates now EXACTLY COVER the pinstripe
//               bboxes: buttons (846, 497, 105 x 35) and (970,
//               497, 105 x 35), the L&F draws a chamfered path
//               over the FULL bounds - active: translucent gold
//               fill + a 3 px bright border ON the pinstripe
//               path; inactive: dark veil + 1.5 px dim border on
//               the same path. The printed letters show through
//               the fills, as before. The printed caption strips
//               below the plates (y 533..544) stay untouched
//   Proof: harness mode "slivercheck" (tests/main.cpp) - for
//   each overlay, residual printed content still visible inside
//   its zone + live paint outside its zone + a ring sample of
//   the pixels just outside the live bbox (see fix-round5/
//   REPORT.md for the exact method and thresholds).
//
// FIX ROUND 10 - POCKET KNOB SHRUNK INSIDE ITS FRAME (his words
// on the round-9 render: "I'm looking at the gold trim around
// the pocket knob - it's still going outside the gold frame.
// You need to shrink that down at least two or three sizes so
// it'll fit inside"). He was right, and the overflow is in the
// ART: the printed jeweled ring around the POCKET face spans
// (548, 243)..(648, 327), but the throne-back panel's gold
// frame is only x 556..641 (border strips measured by density
// scan: left 556-560, right 637-641, arch top y ~239, bottom
// border y ~343-348) - the printed ring crosses BOTH side
// strips and eats the arch band. The live disc (r 30) was never
// the overflow; the eye reads disc + printed ring as one knob,
// and that assembly is 100 px wide in a 77 px frame. The baked
// face is never edited (house rule), so the panel is re-fitted
// at paint time in ThroneContent::paint, under the slider:
//   matte:      an ellipse (542, 236)..(654, 336), clipped at
//               y 312 (the printed nameplate plaque below is
//               solid brass and stays untouched), filled with
//               the panel's dark surround; inside it a velvet
//               window (x 561..637, arched top peaking y ~250)
//               in the panel's own deep reds, and the frame's
//               inner lines RE-DRAWN over the matte (double
//               gold lines at the printed strips' x positions,
//               y 252..312, plus the arch arc) - so the panel
//               keeps a complete gold frame and the printed
//               ring is fully retired underneath
//   assembly:   the live knob shrinks ~2 sizes: trim ring
//               outer r 25 (jeweled, drawn in the L&F), disc
//               r 19, value arc r 16, full-spoke pointer -
//               the whole assembly is 50 px across, centred
//               (598, 282), with margins to the frame's inner
//               edges of L 13 / R 14 / T 9 / B 6 design px
//               (frame inner: left 560, right 637, arch
//               underside ~248, nameplate top 313), proven at
//               HIS size by harness mode "pocketfit" at POCKET
//               0 / 48.8 / 100 (the assembly is rotationally
//               contained: ring static, arc + pointer inside
//               the disc at every value)
//   The five mini knobs are untouched, paint order included.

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
    // Live jeweled knob over the printed one: a gold disc with a
    // rotating pointer and value arc. The POCKET knob (the hero,
    // in the throne back) is bigger and shows no pill - its value
    // lives in the digital readout the content paints over the
    // printed display. The five bottom knobs carry their value
    // in a dark pill covering the printed number box (numbers
    // ALWAYS visible - blueprint).
    //
    // Fix round 4 geometry (bbox-measured on the baked face, see
    // the header block): the live disc covers the printed FACE
    // only - the jeweled ring printed around each face stays
    // fully visible as the knob's bezel. Mini knobs: disc centre
    // local (38, 53) lands on the printed face centre (design
    // (axis, 433)), radius 16 = the printed face radius; the pill
    // local (12, 8, 52 x 24) lands exactly on the printed number
    // box (design (axis-26, 388, 52 x 24)), centred on the axis,
    // 5 px clear of the disc top. POCKET: the slider bounds are
    // centred on the printed face centre (598, 286) and the disc
    // radius is a fixed 30 (the face is ~36 x 33 - a round disc
    // of 30 sits inside it on every side and its bottom (316)
    // clears the printed POCKET nameplate's letters). The value
    // arc now runs INSIDE the disc rim (radius - 3 / - 4): at
    // the old radius + 2 / + 5 it painted over the printed ring
    // and, on the minis, down toward the labels.
    //
    // Fix round 10 (POCKET only - see the header block): the
    // printed ring the disc relied on as its bezel CROSSES the
    // panel's gold frame, so the bezel is now drawn live and
    // small: trim ring outer r 25 with fixed jewel dots, disc
    // r 19, and the assembly centres on (598, 282) (the slider
    // bounds moved up 4 px in ThroneContent::resized). The
    // pocket value arc is stroked AFTER the disc: in the old
    // order the opaque disc fill painted over it and the arc
    // never showed; the minis keep the old order exactly, so
    // their rendering is unchanged byte for byte.
    const bool isPocket = slider.getComponentID() == "pocketKnob";
    const auto centre = isPocket
        ? juce::Point<float> ((float) x + (float) width * 0.5f,
                              (float) y + (float) height * 0.5f)
        : juce::Point<float> ((float) x + 38.0f, (float) y + 53.0f);
    const float radius = isPocket ? 19.0f : 16.0f;
    const float angle = rotaryStartAngle
                        + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    // POCKET trim ring (fix round 10): a live jeweled bezel in
    // place of the retired printed ring - gold annulus r 19.6..
    // 25 with dark edge strokes and 12 fixed jewel dots at
    // r 22.3, alternating crimson and dark bronze. Drawn first:
    // the disc (r 19) nests inside it and nothing rotating ever
    // crosses it - the whole assembly spans r 25 at every value.
    if (isPocket)
    {
        const float ringR = 25.0f;
        juce::ColourGradient ringGrad (juce::Colour (0xffffe9a8), centre.x, centre.y - ringR,
                                       ThroneColours::goldDeep, centre.x, centre.y + ringR, false);
        g.setGradientFill (ringGrad);
        g.fillEllipse (centre.x - ringR, centre.y - ringR, ringR * 2.0f, ringR * 2.0f);
        g.setColour (juce::Colour (0xff6a4a00));
        g.drawEllipse (centre.x - ringR, centre.y - ringR, ringR * 2.0f, ringR * 2.0f, 1.2f);
        g.drawEllipse (centre.x - 19.6f, centre.y - 19.6f, 39.2f, 39.2f, 1.0f);
        for (int i = 0; i < 12; ++i)
        {
            const float a = (float) i * juce::MathConstants<float>::twoPi / 12.0f;
            const float jx = centre.x + 22.3f * std::sin (a);
            const float jy = centre.y - 22.3f * std::cos (a);
            g.setColour (i % 2 == 0 ? juce::Colour (0xff9e1420)
                                    : juce::Colour (0xff3a2408));
            g.fillEllipse (jx - 1.9f, jy - 1.9f, 3.8f, 3.8f);
        }
    }

    // Value arc just inside the disc's rim (minis: the historic
    // order, stroked before the disc; POCKET: after the disc,
    // below).
    if (! isPocket)
    {
        juce::Path arc;
        const float arcRadius = radius - 3.0f;
        arc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                           rotaryStartAngle, angle, true);
        g.setColour (ThroneColours::gold.withAlpha (0.9f));
        g.strokePath (arc, juce::PathStrokeType (2.2f,
                                                 juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
    }

    // The gold disc.
    {
        juce::ColourGradient grad (juce::Colour (0xffffe9a8), centre.x, centre.y - radius,
                                   ThroneColours::goldDeep, centre.x, centre.y + radius, false);
        g.setGradientFill (grad);
        g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (juce::Colour (0xff6a4a00));
        g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.2f);
        g.setColour (ThroneColours::gold.withAlpha (0.55f));
        g.drawEllipse (centre.x - radius * 0.72f, centre.y - radius * 0.72f,
                       radius * 1.44f, radius * 1.44f, 1.0f);
    }

    // POCKET value arc (fix round 10): r 16, inside the disc at
    // every value, stroked over the disc so it actually reads.
    if (isPocket)
    {
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, 16.0f, 16.0f, 0.0f,
                           rotaryStartAngle, angle, true);
        g.setColour (ThroneColours::gold.withAlpha (0.9f));
        g.strokePath (arc, juce::PathStrokeType (2.4f,
                                                 juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
    }

    // Pointer: a dark jewel wedge from centre to rim + a gold dot.
    // Fix round 7: the wedge now runs from the rim almost to the
    // centre dot (0.92r back to 0.12r, was 0.30r). The angle math
    // was always exact (harness pointercheck measures every knob
    // against the sweep), but on a 26 px disc at his window size
    // the short wedge's tip moved only ~4 px between 39 and 60 -
    // the full-length spoke makes pointer position = value
    // position readable at a glance, which is what he asked for.
    juce::Path pointer;
    const float pw = isPocket ? 5.0f : 4.0f;
    pointer.addRoundedRectangle (-pw * 0.5f, -radius * 0.92f, pw, radius * 0.80f, pw * 0.4f);
    g.setColour (juce::Colour (0xff2a1602));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    g.setColour (ThroneColours::goldBright);
    g.fillEllipse (centre.x - 2.5f, centre.y - 2.5f, 5.0f, 5.0f);

    // Value pill for the bottom knobs, exactly over the printed
    // number box (fix round 4: local (12, 8, 52 x 24) = design
    // (axis-26, 388, 52 x 24), the printed box bbox-measured on
    // the baked face, centred on the knob axis).
    // Painted LAST in this call, so the disc, arc and pointer can
    // never crowd into it from below.
    if (! isPocket)
    {
        auto pill = juce::Rectangle<float> ((float) x + 12.0f, (float) y + 8.0f, 52.0f, 24.0f);
        // Fully opaque (fix round 3): the NEW art prints its own
        // numbers in these boxes, and at 0.92 alpha the printed
        // digits ghosted through behind the live digits.
        g.setColour (juce::Colour (0xff0a0806));
        g.fillRoundedRectangle (pill, 5.0f);
        g.setColour (ThroneColours::goldDeep);
        g.drawRoundedRectangle (pill, 5.0f, 1.0f);
        g.setColour (ThroneColours::gold);
        g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        g.drawText (juce::String ((int) std::round (slider.getValue())), pill,
                    juce::Justification::centred, false);
    }
}

void ThroneLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                          bool shouldDrawButtonAsHighlighted, bool)
{
    // The crown LEARN button is transparent: the crown itself is
    // the artwork. A soft gold aura shows while LEARNing (the
    // content also pulses it via the status plate).
    if (button.getComponentID() == "crownLearn")
    {
        if (button.getToggleState())
        {
            g.setColour (ThroneColours::gold.withAlpha (0.16f));
            g.fillEllipse (button.getLocalBounds().toFloat().reduced (10.0f, 4.0f));
        }
        else if (shouldDrawButtonAsHighlighted)
        {
            g.setColour (ThroneColours::gold.withAlpha (0.10f));
            g.fillEllipse (button.getLocalBounds().toFloat().reduced (10.0f, 4.0f));
        }
        return;
    }

    // COMPARE A / B plates: the letters are the artwork. The active
    // side is unmissable (Element round-2 lesson): a near-half gold
    // fill, a bright-gold border, and a solid gold bar along the
    // plate's bottom edge - plus the status line names the side
    // in words (see ThroneContent::paint).
    // Fix round 5 - EXACT COVER: the buttons now sit exactly on
    // the printed pinstripe bboxes (A (846, 497, 105 x 35),
    // B (970, 497, 105 x 35) - see the header block) and the live
    // plate is a CHAMFERED path over the FULL local bounds, so
    // the live border lands ON the printed pinstripe and the eye
    // sees one plate. Round 4 inset the plate into the middle
    // band of the printed plaque, leaving the pinstripe's top and
    // bottom lines sticking out above and below - the doubled
    // edges he circled. The active border is 3 px centred on the
    // pinstripe path (path inset 1.5); the bottom bar sits inside
    // the plate's lower glow band, below the printed letter.
    if (button.getComponentID() == "abA" || button.getComponentID() == "abB")
    {
        const auto bounds = button.getLocalBounds().toFloat();
        auto chamfered = [] (juce::Rectangle<float> r, float ch)
        {
            juce::Path p;
            p.startNewSubPath (r.getX() + ch, r.getY());
            p.lineTo (r.getRight() - ch, r.getY());
            p.lineTo (r.getRight(), r.getY() + ch);
            p.lineTo (r.getRight(), r.getBottom() - ch);
            p.lineTo (r.getRight() - ch, r.getBottom());
            p.lineTo (r.getX() + ch, r.getBottom());
            p.lineTo (r.getX(), r.getBottom() - ch);
            p.lineTo (r.getX(), r.getY() + ch);
            p.closeSubPath();
            return p;
        };
        if (button.getToggleState())
        {
            g.setColour (ThroneColours::gold.withAlpha (0.48f));
            g.fillPath (chamfered (bounds, 8.0f));
            g.setColour (ThroneColours::goldBright);
            g.strokePath (chamfered (bounds.reduced (1.5f), 6.5f),
                          juce::PathStrokeType (3.0f));
            auto bar = juce::Rectangle<float> (bounds.getX() + 13.0f,
                                               bounds.getBottom() - 7.0f,
                                               bounds.getWidth() - 26.0f, 4.0f);
            g.fillRoundedRectangle (bar, 2.0f);
        }
        else
        {
            g.setColour (juce::Colour (0xff000000).withAlpha (0.42f));
            g.fillPath (chamfered (bounds, 8.0f));
            g.setColour (juce::Colour (0xff664422).withAlpha (0.8f));
            g.strokePath (chamfered (bounds.reduced (0.75f), 7.25f),
                          juce::PathStrokeType (1.5f));
        }
        return;
    }

    // BYPASS: a functional extra the artwork does not print. Kept
    // deliberately quiet - a translucent dark plate with a thin gold
    // outline and small gold letters, engraved-plate style.
    auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = button.getToggleState();
    g.setColour (on ? juce::Colour (0xff5a1014).withAlpha (0.75f)
                    : juce::Colour (0xff0a0806).withAlpha (0.55f));
    g.fillRoundedRectangle (bounds, 5.0f);
    g.setColour (on ? ThroneColours::red : ThroneColours::goldDeep);
    g.drawRoundedRectangle (bounds, 5.0f, 1.0f);
    g.setColour (on ? ThroneColours::textMain : ThroneColours::gold);
    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText (button.getButtonText(), bounds, juce::Justification::centred, false);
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
    // Fix round 5 - the patch INSIDE the printed opening. The
    // component's bounds are the patch (design (423, 497)..
    // (785, 563)): the printed pinstripe opening (420, 494)..
    // (788, 566) inset by 3 on every side. A chamfered dark
    // gradient fill and NOTHING else of its own - no border
    // strokes, no drop shadow - so the printed pinstripe stays
    // the only border and the eye sees one box fitted into the
    // panel, not a slab pasted over it (round 4). Hover only
    // lifts the fill a touch; there is no border to recolour.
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
    // glyphSrc) scaled to the patch height minus 8 and centred
    // on the patch: the print's own layout (in the artwork the
    // words span y 497..558 inside the 494..566 opening; here
    // 58 tall centred in the 497..563 patch). Drawn with
    // drawImage only - never live text (the Magic Mic v5/v6
    // blank-box lesson).
    if (ownerImages != nullptr)
    {
        const int idx = juce::jlimit (0, numThronePresets - 1, currentIndex);
        const auto& img = ownerImages[idx];
        if (img.isValid())
        {
            const auto src = glyphSrc (img, idx);
            if (! src.isEmpty())
            {
                const int destH = (int) bounds.getHeight() - 8;
                const int destW = (int) std::round ((double) destH * src.getWidth()
                                                    / (double) src.getHeight());
                const int destX = (int) std::round (bounds.getCentreX() - destW * 0.5);
                const int destY = (int) std::round (bounds.getCentreY() - destH * 0.5);
                g.drawImage (img, destX, destY, destW, destH,
                             src.getX(), src.getY(), src.getWidth(), src.getHeight(),
                             false);
            }
        }
    }
}

void ThronePresetBox::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    for (int i = 0; i < numThronePresets; ++i)
        menu.addItem (i + 1, thronePresetNames[i], true, i == currentIndex);

    menu.showMenuAsync (juce::PopupMenu::Options {}.withTargetComponent (this)
                                                    .withMinimumWidth (getWidth()),
                        [this] (int result)
                        {
                            if (result > 0 && onSelect != nullptr)
                                onSelect (result - 1);
                        });
}

//==============================================================================
// The POCKET digital readout, painted over the display printed in
// the artwork. Big gold digits, the POCKET % caption, and the live
// carve depth on the caption line when the pocket is working.
// Fix round 5 - EXACT COVER of the printed WINDOW: the display's
// dark window (digits, divider line and the printed "POCKET %"
// caption all live inside it) is (687, 258)..(806, 307) inside
// the printed frame (674, 250)..(820, 314). Round 4's panel
// (684, 259, 127 x 43) ended at y 302 and SLICED the printed
// caption (y 300..305), leaving its lower half showing as a
// ghost sliver under the panel - the defect he circled. The
// panel now covers the whole window: (687, 257)..(807, 308),
// square corners (the window is square), fully opaque, and NO
// border stroke - the window's own edge is the border, a second
// stroke would double it. Layout inside the 120 x 51: digits at
// 22 in the top 30, caption line at +34, height 13; the carve
// variant runs at 8.0 so the full line fits the 120 width.
void ThroneContent::drawPocketReadout (juce::Graphics& g)
{
    // Fix round 6 (his steer, 2026-12-05): "bring it down about two
    // or three sizes" - the round-5 exact-cover panel read to him
    // as black bleeding outside the gold frame. Two layers now:
    // (1) a full matte cover over the printed window, fully opaque
    // (fix round 3) so the art's printed digits/caption can never
    // ghost through; (2) the visible readout PLATE at ~80% size
    // (98x38 inside the 120x51 window), centred with margin on all
    // sides and a gold-dim edge, carrying the live text.
    // Fix round 7 (his zoom of the round-6 render): the matte was
    // 0xff050403 and the plate 0xff0d0906 - eight levels apart, so
    // at 200% the margin between the gold frame and the plate
    // vanished into one black mass and the black STILL read as
    // spilling past the frame (the scene right of the frame is
    // near-black too). The matte is now a dark BRONZE (0xff2a1c0e),
    // a clear step lighter than the plate and darker than the
    // gold: at zoom the eye reads scene -> gold frame -> bronze
    // margin -> black plate, four distinct bands. The plate's own
    // gold edge is stronger too (0.55 -> 0.85 alpha).
    // Fix round 9 (his screenshot of the round-7 render AT HIS
    // SIZE, 1100x550): the round-7 proof was verified at DESIGN
    // size, but at his size the whole face is scaled by ~0.862, so
    // the bronze margins (11/6/11/7 design px) collapsed to
    // ~9.5/5.2/9.5/6.0 px of a (42,28,14) bronze only 5x the
    // plate's brightness - the top margin went first, and the
    // black again read as filling the frame (margin visible only
    // as a sliver on the left in his screenshot). His steer on
    // the fix, verbatim: "Make the gold frame bigger or black
    // box smaller I don't know" - dealer's choice, both levers
    // used, everything sized for HIS size, not design:
    // (1) the bronze steps UP to 0xff4a3018 (74,48,24), ~5x the
    // plate's channel sum - a band the eye cannot merge with the
    // plate at any size;
    // (2) the plate shrinks again - 80x27 at (707, 269), centred
    // on the window - so the margins are 20/12/20/12 design px =
    // ~17/10/17/10 px at his size, every side comfortably above
    // the 6 px floor (sizecheck measures them in snapshot px);
    // (3) a drawn GOLD TRIM RING just inside the window's edge
    // (2 px, flush with the printed frame's inner lip) visually
    // thickens the frame itself - the "bigger gold frame" lever.
    // Text reflows to the smaller plate: digits 15 in the top
    // 17, caption at +18 (carve line at 5.5 so the full string
    // fits the 80 width with >= 3 px clear of the plate edges -
    // carvecheck proves the ink at both sizes; its first round-9
    // runs at 6.0/5.5 on the 84 plate spanned 706..787 before the
    // border-row artefact was separated, ~1 px clear).
    auto window = juce::Rectangle<float> (687.0f, 257.0f, 120.0f, 51.0f);
    g.setColour (juce::Colour (0xff4a3018));
    g.fillRoundedRectangle (window, 2.0f);
    g.setColour (ThroneColours::gold.withAlpha (0.9f));
    g.drawRoundedRectangle (window.reduced (1.0f), 2.0f, 2.0f);

    auto box = juce::Rectangle<float> (707.0f, 269.0f, 80.0f, 27.0f);
    g.setColour (juce::Colour (0xff0d0906));
    g.fillRoundedRectangle (box, 2.0f);
    g.setColour (ThroneColours::gold.withAlpha (0.85f));
    g.drawRoundedRectangle (box, 2.0f, 1.0f);

    const float pocket = processor.getValueTreeState()
                             .getRawParameterValue ("pocket")->load();
    g.setColour (ThroneColours::goldBright);
    g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
    g.drawText (juce::String (pocket, 1),
                box.withHeight (17.0f).translated (0.0f, 1.0f),
                juce::Justification::centred, false);

    const float carve = processor.getCarveReductionDb();
    if (carve > 0.1f)
    {
        g.setColour (ThroneColours::red.interpolatedWith (ThroneColours::gold, 0.35f));
        g.setFont (juce::Font (juce::FontOptions (5.5f, juce::Font::bold)));
        g.drawText ("POCKET % - CARVE -" + juce::String (carve, 1) + " dB",
                    box.withHeight (8.0f).translated (0.0f, 18.0f),
                    juce::Justification::centred, false);
    }
    else
    {
        g.setColour (ThroneColours::gold);
        g.setFont (juce::Font (juce::FontOptions (7.0f, juce::Font::bold)));
        g.drawText ("POCKET %", box.withHeight (8.0f).translated (0.0f, 18.0f),
                    juce::Justification::centred, false);
    }
}

//==============================================================================
// The live EQ analyzer traces, inside the window printed in the
// artwork (fix round 3, NEW face: the grid glass is design
// (111, 482)..(387, 569); the printed curve dances in
// x 118..379, y 506..552, between the printed EQ ANALYZER
// caption above and the 20Hz-20kHz label below - the live
// trace playground is (116, 498, 268 x 52), strictly inside
// the glass on every side).
//
// FIX ROUND 2 - why this no longer paints paths into the host
// context: in his LUNA the round-1 build's slow ECHO trace - a
// smooth gold curve, every point of it inside the glass by
// construction, with the glass outline as a path clip - was
// photographed crossing the printed glass's right border and
// running straight to the preset box (photo 20261204_203524,
// fix-round2/photo_line_end.png). The identical code measures
// 0 px outside on the bench's software renderer at EVERY size,
// his included: the Mac host renderer's path clipping of the
// stroked trace does not hold the way the software renderer's
// does, and a clip that depends on the renderer is not a fence.
// So the traces are now rasterised into an offscreen image with
// the software renderer (the bench-proven path) and the image is
// BLITTED into the glass rectangle. A blit cannot paint outside
// its destination rectangle on any renderer - containment is a
// property of the blit, not of the clip. The trace points are
// still built inset inside the glass (first line of defence).
void ThroneContent::renderSpectrumImage()
{
    const int numBands = 8;
    const auto glass = juce::Rectangle<float> (116.0f, 498.0f, 268.0f, 52.0f);
    // Fix round 7: the offscreen canvas is BIGGER than the trace
    // playground. The artwork prints its own gold curve in the
    // glass (native-res scan: x 118..379, y 506..553), and the
    // old 0.22-alpha tint let it show straight through the blit -
    // so the box held TWO curves: the printed one dancing below
    // and the live trace riding above it, which at his zoom read
    // as "a straight line floating across the top over a curve"
    // (his Fix1 complaint, still present in the round-6 render:
    // face-vs-render diff puts the printed curve at design
    // y 508..552 and the live trace band at y 506..514). The
    // canvas now spans (112, 497)..(386, 556) - the printed
    // curve's full extent, inside the printed glass (111, 482)..
    // (387, 569) on every side - and the tint over it is fully
    // opaque, so the printed curve is covered (the readout-matte
    // technique) and the ONLY curve in the box is the live trace.
    // The traces themselves still map onto the playground, inset
    // as always.
    const auto canvas = juce::Rectangle<float> (112.0f, 497.0f, 274.0f, 59.0f);
    constexpr int ss = 2;   // supersample: image is 2x design px

    auto cleanDb = [] (float v)
    {
        // A non-finite band value must read as silence, never as a
        // wild trace point (see feedSpectrum's sanitising).
        return std::isfinite (v) ? juce::jlimit (-70.0f, 0.0f, v) : -70.0f;
    };

    // First paint: snap every trace to the processor's CURRENT band
    // values, so no phantom line hangs at the top of the window on
    // window open.
    if (! spectrumInit)
    {
        spectrumInit = true;
        for (int b = 0; b < numBands; ++b)
            spectrumDisplay[b] = spectrumSlow[b]
                = cleanDb (processor.getSpectrumBandDb (b));
    }

    // Tamed ballistics (fix round 1): ONE gold trace with musical
    // ballistics and a faint slow gold echo behind it, like the
    // single contained curve printed in the design.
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
                                     (int) (canvas.getWidth() * ss),
                                     (int) (canvas.getHeight() * ss), true);
    spectrumImage.clear (spectrumImage.getBounds(), juce::Colours::transparentBlack);

    juce::Graphics ig (spectrumImage);
    // Design coords -> image px: translate the canvas origin to
    // (0, 0), then supersample. One pre-combined transform.
    ig.addTransform (juce::AffineTransform::translation (-canvas.getX(), -canvas.getY())
                         .followedBy (juce::AffineTransform::scale ((float) ss)));

    // The dark tint over the canvas, rounded corners - fix round
    // 7: FULLY opaque (was 0.22; a 0.92 pass still let the
    // printed curve ghost through at zoom brightness), so the
    // artwork's printed curve under it cannot show through at
    // all - the canvas reads as a dark screen inset in the
    // printed glass. The image is still transparent outside the
    // canvas, so the artwork's glass frame shows around it
    // exactly as printed.
    {
        juce::Path tintPath;
        tintPath.addRoundedRectangle (canvas, 6.0f);
        ig.setColour (juce::Colour (0xff04050d));
        ig.fillPath (tintPath);
    }

    // Catmull-Rom interpolation of the 8 measured bands into a fine
    // trace (64 segments), mapped onto the glass height (soft-knee
    // mapping, fix round 1), inset 3 px from every edge.
    auto makeTrace = [&glass, numBands] (const float* vals)
    {
        juce::Path path;
        const int steps = 64;
        for (int i = 0; i <= steps; ++i)
        {
            const float t = (float) i / (float) steps * (float) (numBands - 1);
            const int idx = juce::jmin ((int) t, numBands - 2);
            const float f = t - (float) idx;
            auto P = [&vals, numBands] (int k)
            {
                return vals[juce::jlimit (0, numBands - 1, k)];
            };
            const float v = 0.5f * ((2.0f * P (idx))
                                    + (-P (idx - 1) + P (idx + 1)) * f
                                    + (2.0f * P (idx - 1) - 5.0f * P (idx)
                                       + 4.0f * P (idx + 1) - P (idx + 2)) * f * f
                                    + (-P (idx - 1) + 3.0f * P (idx)
                                       - 3.0f * P (idx + 1) + P (idx + 2)) * f * f * f);
            // Fix round 9 (his screenshot of the round-7 render
            // AT HIS SIZE): the trace rode FLAT ACROSS THE TOP of
            // the box with the whole box empty beneath it - his
            // oldest complaint ("one long straight line floating
            // through the box"). The old map put -8 dB at the
            // playground's ceiling (norm 1.0) and 0 dB at 0.96, so
            // any hot programme pinned every band to the top edge
            // and the trace became the ceiling line. The display
            // range is re-mapped so real programme lives in the
            // MIDDLE band of the box: a plain linear window of
            // -52..0 dB (the analyser's working range; the band
            // values are clamped to -70..0 upstream, and -52 is
            // the floor line). Measured against his own track
            // (bands 0 / -1.9 / -5 / -6.5 / -9.9 / -12 / -12 /
            // -19.3 dB through the realtrack harness): 0 dB ->
            // 0.73 (a clear headroom band above), the band mean
            // -8.3 -> 0.57, the quietest band -19.3 -> 0.36 - the
            // curve spans the middle of the box and slopes like
            // the printed curve come alive, instead of lying along
            // the ceiling. The proof is the realtrack mode: his
            // track as programme, trace centre-of-mass measured
            // inside the middle third at his size, peak <= 0.90,
            // spread >= 0.20.
            const float norm = juce::jlimit (0.0f, 1.0f, (v + 38.0f) / 52.0f);
            const float px = glass.getX() + 3.0f
                             + (glass.getWidth() - 6.0f) * (float) i / (float) steps;
            const float py = glass.getY() + 3.0f
                             + (1.0f - norm) * (glass.getHeight() - 6.0f);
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
    // Fix round 7: the echo rides softer (0.30 -> 0.22 alpha) so
    // it reads as the main trace's shadow, not a second line -
    // one curve in the box.
    drawTrace (echoPath, ThroneColours::gold.withAlpha (0.22f), 1.2f);
    drawTrace (mainPath, ThroneColours::gold, 1.5f);
}

void ThroneContent::drawSpectrum (juce::Graphics& g)
{
    renderSpectrumImage();
    if (spectrumImage.isValid())
        g.drawImage (spectrumImage,
                     juce::Rectangle<float> (112.0f, 497.0f, 274.0f, 59.0f));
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

    // POCKET: the hero rotary in the throne back.
    pocketSlider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    pocketSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    pocketSlider.setComponentID ("pocketKnob");
    addAndMakeVisible (pocketSlider);

    // The five bottom knobs.
    for (auto* s : { &knockSlider, &glueSlider, &spaceSlider, &airSlider, &rideSlider })
    {
        s->setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->setComponentID ("miniKnob");
        addAndMakeVisible (*s);
    }

    // Preset picker in the printed box (bottom centre).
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

    // COMPARE A-B (bottom right): two plates over the printed A / B
    // boxes.
    abButtonA.setComponentID ("abA");
    abButtonB.setComponentID ("abB");
    addAndMakeVisible (abButtonA);
    addAndMakeVisible (abButtonB);
    abButtonA.onClick = [this] { selectAB (0); };
    abButtonB.onClick = [this] { selectAB (1); };

    addAndMakeVisible (bypassButton);

    // Crown LEARN (top centre): transparent toggle over the
    // artwork's crown; the status plate on the seat carries the
    // state in words.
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
    if (lastAppliedAB == 0)
        abStatusText = "COMPARE: A - YOUR SOUND";
    else
        abStatusText = processor.getLearnStatus() == 2 ? "COMPARE: B - LEARNED"
                                                        : "COMPARE: B - PRESET";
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

    repaint();
}

//==============================================================================
void ThroneContent::paint (juce::Graphics& g)
{
    // --- The approved face, untouched --------------------------------
    if (faceRest.isValid())
        g.drawImage (faceRest, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit, false);
    else
        g.fillAll (ThroneColours::background);

    // --- POCKET panel matte (fix round 10) -----------------------------
    // The printed jeweled ring around the POCKET knob crosses
    // the throne-back panel's gold frame (see the header block),
    // so the panel interior is re-fitted here, over the baked
    // face and under the slider (children paint after this):
    // a velvet matte in the panel's own reds retires the
    // printed ring, the frame's inner gold lines are re-drawn
    // over the matte at the printed strips' positions, and the
    // shrunken knob (L&F: ring r 25, disc r 19 at (598, 282))
    // casts a soft shadow on the velvet. The matte is clipped
    // at y 312: the printed POCKET nameplate plaque below
    // (548, 313)..(650, 333) is solid brass in the art and
    // stays exactly as printed.
    {
        juce::Graphics::ScopedSaveState matteState (g);
        juce::Path blob;
        blob.addEllipse (542.0f, 236.0f, 112.0f, 100.0f);
        g.reduceClipRegion (juce::Rectangle<int> (0, 0, designWidth, 312));
        g.reduceClipRegion (blob, juce::AffineTransform());

        // The panel's own velvet over the whole blob: this
        // alone retires every printed ring pixel, and the panel
        // reads as one velvet field inside its frame (a first
        // version filled only an inner window and left the
        // blob's wings flat black - they read as cutouts beside
        // the arch). Radial falloff, lit at the knob, dark at
        // the corners - the panel's own shading.
        juce::ColourGradient velvet (juce::Colour (0xff7a0e14), 598.0f, 278.0f,
                                     juce::Colour (0xff1c0205), 598.0f, 373.0f, true);
        g.setGradientFill (velvet);
        g.fillRect (540.0f, 234.0f, 116.0f, 80.0f);

        // The knob's soft shadow on the velvet.
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillEllipse (571.0f, 260.0f, 54.0f, 54.0f);

        // The frame's inner lines, re-drawn at the printed
        // strips' x positions (double lines 556.4-558.0 +
        // 559.1-559.6 and their mirror about x 598), running
        // from under the arch down to the nameplate.
        g.setColour (ThroneColours::goldDeep.withAlpha (0.9f));
        g.fillRect (556.4f, 252.0f, 1.7f, 60.0f);
        g.fillRect (637.9f, 252.0f, 1.7f, 60.0f);
        g.setColour (ThroneColours::gold);
        g.fillRect (559.1f, 252.0f, 1.4f, 60.0f);
        g.fillRect (635.5f, 252.0f, 1.4f, 60.0f);

        // The arch arc: a dim echo line above the bright line,
        // standing in for the printed arch band's thickness.
        juce::Path arch;
        arch.startNewSubPath (561.0f, 264.0f);
        arch.quadraticTo (598.0f, 235.0f, 637.0f, 264.0f);
        g.setColour (ThroneColours::goldDeep.withAlpha (0.8f));
        g.strokePath (arch, juce::PathStrokeType (1.2f),
                      juce::AffineTransform::translation (0.0f, -4.0f));
        g.setColour (ThroneColours::gold);
        g.strokePath (arch, juce::PathStrokeType (2.0f));
    }

    // --- Live EQ analyzer traces inside their window ------------------
    drawSpectrum (g);

    // --- POCKET digital readout over the printed display --------------
    drawPocketReadout (g);

    // --- LEARN aura on the crown while learning ------------------------
    // Fix round 3: centred on the NEW crown (600, 94).
    const int status = processor.getLearnStatus();
    if (status == 1)
    {
        const float pulse = 0.5f + 0.5f * std::sin (learnPulse * 2.0f);
        g.setColour (ThroneColours::gold.withAlpha (0.05f + 0.06f * pulse));
        g.fillEllipse (492.0f, 48.0f, 216.0f, 92.0f);
    }

    // --- Crown state ring (fix round 2) --------------------------------
    // He "can't really tell if the crown is working": the round-1
    // aura above is alpha 0.05-0.16 - invisible in a real room.
    // The state is now drawn as a bold ring AROUND the crown,
    // code-drawn over the artwork (the artwork itself is never
    // touched): LEARNING = a thick gold ring breathing with the
    // pulse; LEARNED = a steady bright ring, thinner, with an
    // inner echo ring; TOO SHORT = a steady red ring. Idle = no
    // ring. Fix round 3: the ring hugs the NEW crown's printed
    // extent (pearls x 478..712, points top y ~55, LEARN band
    // bottom y ~132; centre (600, 94)) with margin, so it reads
    // at his window size across the room.
    {
        const auto ring = juce::Rectangle<float> (480.0f, 42.0f, 240.0f, 104.0f);
        if (status == 1)
        {
            const float pulse = 0.5f + 0.5f * std::sin (learnPulse * 2.0f);
            g.setColour (ThroneColours::gold.withAlpha (0.10f + 0.10f * pulse));
            g.drawEllipse (ring, 11.0f);
            g.setColour (ThroneColours::goldBright.withAlpha (0.60f + 0.40f * pulse));
            g.drawEllipse (ring.reduced (5.0f, 5.0f), 4.5f);
        }
        else if (status == 2)
        {
            g.setColour (ThroneColours::goldBright.withAlpha (0.95f));
            g.drawEllipse (ring.reduced (5.0f, 5.0f), 3.5f);
            g.setColour (ThroneColours::gold.withAlpha (0.55f));
            g.drawEllipse (ring.reduced (11.0f, 10.0f), 1.5f);
        }
        else if (status == 3)
        {
            g.setColour (ThroneColours::red.withAlpha (0.90f));
            g.drawEllipse (ring.reduced (5.0f, 5.0f), 3.5f);
        }
    }

    // --- LEARN status plate on the throne seat --------------------------
    // Fix round 3: the NEW cushion front spans (495, 348)..
    // (705, 390) - the plate is centred (600, 358) on it and
    // capped at 208 wide so it stays on the cushion.
    {
        juce::Font font (juce::FontOptions (12.0f, juce::Font::bold));
        const float textW = juce::GlyphArrangement::getStringWidth (font, learnStatusText);
        const float plateW = juce::jmin (textW + 26.0f, 208.0f);
        auto plate = juce::Rectangle<float> (600.0f - plateW * 0.5f, 358.0f, plateW, 24.0f);
        g.setColour (juce::Colour (0xff0a0806).withAlpha (0.88f));
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour (status == 2 ? ThroneColours::red : ThroneColours::goldDeep);
        g.drawRoundedRectangle (plate, 6.0f, 1.2f);
        g.setColour (ThroneColours::gold);
        g.setFont (font);
        g.drawText (learnStatusText, plate, juce::Justification::centred, false);
    }

    // --- COMPARE status line, above the A / B plates ---------------------
    // Fix round 4: round 3 laid this plaque across the panel's
    // bottom border at y 558 - in his LUNA it rendered clipped by
    // the window's bottom edge (his annotated picture). The new
    // face leaves no room under the plates (printed COMPARE
    // captions end ~548, panel border ~560), so the plaque moved
    // to the empty black band ABOVE the plates panel: centred
    // (990, 467), y 458..476 - right of RIDE's labels (which end
    // at x 889), left of the panel screw (x ~1085), 6 px clear
    // of the panel's top border (~482). Fully inside the window
    // with margin on every side. It still names the active side
    // in words, so which sound he is hearing is never in doubt.
    // Fix round 7: the plaque drops 12 px to y 470..488 (centre
    // (990, 479)). A native-res scan found a small printed
    // highlight fleck at design (1049..1055, 448..461) whose top
    // flecks sat inside the plaque's 5 px ring zone at the old
    // home (slivercheck's zero-crowding rule for live-only
    // plaques); the new home's ring bands measure ZERO printed
    // structure on all four sides - the fleck ends at y 461,
    // the ring starts at y 465, the panel's top gold border
    // (y ~497) clears the bottom ring (ends y 493).
    {
        juce::Font font (juce::FontOptions (10.5f, juce::Font::bold));
        const float textW = juce::GlyphArrangement::getStringWidth (font, abStatusText);
        const float plateW = textW + 24.0f;
        auto plate = juce::Rectangle<float> (990.0f - plateW * 0.5f, 470.0f, plateW, 18.0f);
        g.setColour (juce::Colour (0xff0a0806).withAlpha (0.88f));
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour (ThroneColours::goldDeep);
        g.drawRoundedRectangle (plate, 6.0f, 1.2f);
        g.setColour (ThroneColours::gold);
        g.setFont (font);
        g.drawText (abStatusText, plate, juce::Justification::centred, false);
    }
}

void ThroneContent::resized()
{
    // POCKET hero knob: fix round 10 - the bounds centre
    // (598, 282) is the shrunken assembly's centre (L&F: trim
    // ring r 25, disc r 19 - see the header block); the bounds
    // stay 98 x 98 so the grab area is unchanged, only the
    // painted assembly shrank. (Rounds 4-9: centre (598, 286),
    // disc r 30 over the printed face, ring printed around it.)
    pocketSlider.setBounds (549, 233, 98, 98);

    // Bottom knobs over the printed knobs. Fix round 4 geometry
    // (bbox-measured on the baked face - see the header block):
    // the bounds (axis-38, 380, 76x86) put the L&F's fixed local
    // layout on the print - pill local (12, 8, 52 x 24) lands on
    // the printed number box (design (axis-26, 388, 52 x 24)),
    // disc centre local (38, 53) lands on the printed face
    // centre (design (axis, 433)). The axes are the printed
    // digit/label centres: 331 / 467 / 599 / 734 / 869 (round 3
    // had them 3-6 px too far right, which is why the discs and
    // pills rode right over the labels' first letters).
    knockSlider.setBounds (331 - 38, 380, 76, 86);
    glueSlider.setBounds (467 - 38, 380, 76, 86);
    spaceSlider.setBounds (599 - 38, 380, 76, 86);
    airSlider.setBounds (734 - 38, 380, 76, 86);
    rideSlider.setBounds (869 - 38, 380, 76, 86);

    // Preset box: fix round 5 - the component IS the patch that
    // sits INSIDE the printed panel's pinstripe opening. Printed
    // panel (401, 477)..(808, 574), pinstripe opening (420, 494)..
    // (788, 566); the patch (423, 497)..(785, 563) insets the
    // opening by 3 on every side, and its top (497) clears the
    // knob sub-labels (printed y 470..477) by ~20 px - round 4's
    // slab started at y 476 with a shadow and two border strokes
    // ON the panel perimeter, crowding the sub-labels and doubling
    // every edge.
    presetBox.setBounds (423, 497, 362, 66);

    // COMPARE plates: fix round 5 - EXACT COVER. The buttons sit
    // exactly on the printed pinstripe bboxes (A (846, 497)..
    // (951, 532), B (970, 497)..(1075, 532), both 105 x 35,
    // re-measured on the baked face at native res in fix round 5)
    // and the L&F draws the chamfered plate over the FULL bounds,
    // so the live border lands on the printed pinstripe.
    abButtonA.setBounds (846, 497, 105, 35);
    abButtonB.setBounds (970, 497, 105, 35);

    // Crown LEARN over the artwork's crown (fix round 3: centre
    // (600, 94), printed extent x 478..712, y 55..132 - the
    // button covers all of it so a click anywhere on the crown
    // lands; the crown sits lower on the NEW face, below the
    // frame's top ornament).
    learnButton.setBounds (482, 40, 236, 108);

    // BYPASS: a functional extra the approved artwork does not
    // print; a small quiet plate on the empty black band left of
    // KNOCK, clear of the panel screw at (120..140, 443..462).
    bypassButton.setBounds (148, 437, 86, 24);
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
        setResizeLimits (ThroneContent::designWidth / 2, ThroneContent::designHeight / 2,
                         (int) (ThroneContent::designWidth * 1.5),
                         (int) (ThroneContent::designHeight * 1.5));
    }
    setSize (1200, 600);
}

void ThroneEditor::paint (juce::Graphics& g)
{
    // The picture-frame mat (fix round 2): near-black warm grey
    // behind the shrunken content, so the margin reads as the
    // inside of a frame, not as missing picture.
    g.fillAll (juce::Colour (0xff0b0906));
}

void ThroneEditor::resized()
{
    // Fix round 2 framing (his picture-frame call): the whole
    // design is drawn a little smaller (frameShrink) and centred
    // (fix round 7: centred across, hung with extra air above),
    // so the crown at the top of the design and the status line
    // at the bottom sit INSIDE the window with breathing room at
    // every size - the round-1 editor stretched the face to the
    // window edges, where the host's own window chrome could
    // crowd the crown out of the picture and cut the bottom off.
    // Pure draw-time scaling of the content component: the face
    // image, every overlay and every control shrink together, so
    // all printed/overlay registration is preserved exactly.
    const float scale = juce::jmin ((float) getWidth() / (float) ThroneContent::designWidth,
                                    (float) getHeight() / (float) ThroneContent::designHeight)
                        * frameShrink;
    const float tx = ((float) getWidth()  - (float) ThroneContent::designWidth  * scale) * 0.5f;
    // Fix round 7: the vertical slack is split by topBias (more
    // air above the picture than below), so the top of the
    // picture hangs deep inside the window - see the header.
    const float ty = ((float) getHeight() - (float) ThroneContent::designHeight * scale) * topBias;
    content.setTransform (juce::AffineTransform::scale (scale).translated (tx, ty));
}
