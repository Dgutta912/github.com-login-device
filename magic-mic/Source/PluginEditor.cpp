#include "PluginEditor.h"
#include "FaceData.h"
#include "PresetFont.h"

#include <cmath>

namespace
{
    namespace C = MagicMicColours;

    // One shared preset palette (house Run #48 pattern), used by the
    // spectrum, the LEARN crown jewel and the mic in the window:
    // 0 Sweet Spot gold, 1 Trap King red, 2 Pimp Talk pink-red,
    // 3 King Is Back purple, 4 I'm Still Here ice-blue. The gold frame
    // stays gold regardless of preset.
    inline juce::Colour presetAccentColour (int presetIndex)
    {
        static constexpr juce::uint32 accents[5] = { 0xfff2c14e, 0xffd21f2c, 0xfff06a8a,
                                                     0xff9b5de5, 0xff7ec8e3 };
        return juce::Colour (accents[juce::jlimit (0, 4, presetIndex)]);
    }

    // Mic scheme per preset (BLUEPRINT section 5): the microphone in
    // the big window changes with the preset - body gradient light/dark
    // and jewel colour. 0 gold mic, 1 black mic red jewels, 2 rose-gold
    // mic, 3 royal gold mic purple jewels, 4 silver mic ice-blue jewels.
    struct MicScheme { juce::Colour light, dark, jewel; };
    inline MicScheme micSchemeForPreset (int presetIndex)
    {
        static const MicScheme schemes[5] = {
            { juce::Colour (0xffffe9a8), juce::Colour (0xffc8891a), juce::Colour (0xffd21f2c) },
            { juce::Colour (0xff4a4a52), juce::Colour (0xff0c0c0e), juce::Colour (0xffd21f2c) },
            { juce::Colour (0xfff6c9b8), juce::Colour (0xffb76e79), juce::Colour (0xfff06a8a) },
            { juce::Colour (0xffffefb0), juce::Colour (0xffd4a017), juce::Colour (0xff9b5de5) },
            { juce::Colour (0xfff4f8ff), juce::Colour (0xff9aa7b8), juce::Colour (0xff7ec8e3) },
        };
        return schemes[juce::jlimit (0, 4, presetIndex)];
    }
}

namespace
{
    // Embedded blackletter face (Pirata One, see PresetFont.h) for the
    // preset-name lettering: Old English / old-kingdom, exotic but
    // legible at a glance, identical on every machine because the font
    // ships inside the plugin - no host font needs to exist.
    inline juce::Typeface::Ptr presetTypeface()
    {
        static juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor (
            PresetFontData::pirataOneTtf, (size_t) PresetFontData::pirataOneTtfSize);
        return tf;
    }

    inline juce::Font presetNameFont (float height)
    {
        return juce::Font (juce::FontOptions (presetTypeface()).withHeight (height));
    }

    // A crown drawn OVER the artwork's bottom-right crown inside the
    // LEARN button. Classic 5-point silhouette, metal gradient, orb
    // tips, jewelled band - drawn to sit naturally on the printed
    // crown's footprint. The COLOUR SCHEME is the state:
    //  - while LEARN has NOT landed (idle or listening): GOLD - the
    //    blueprint's gold crown (drawGoldCrownOverlay).
    //  - the moment a pass lands, the crown turns THE SAME COLOUR AS
    //    THE MICROPHONE of the current preset (blueprint section 1
    //    refinement, 2026-12-01): Sweet Spot gold, Trap King
    //    black/red, Pimp Talk rose-gold, The King Is Back
    //    purple+gold, I'm Still Here silver/ice-blue. The artwork's
    //    baked crown is black/red on most faces, so the learned state
    //    is drawn, not inherited from the artwork.
    struct CrownScheme
    {
        juce::Colour light, mid, dark, jewel, jewelAlt, edge;
    };

    void drawCrownOverlay (juce::Graphics& g, juce::Rectangle<float> area,
                           const CrownScheme& s)
    {
        const float x = area.getX(), y = area.getY();
        const float w = area.getWidth(), h = area.getHeight();
        const float bandTop = y + h * 0.70f;
        const float bandBot = y + h * 0.97f;
        const float valley = y + h * 0.52f;

        // Silhouette: band + five points (centre tallest).
        juce::Path crown;
        crown.startNewSubPath (x, bandBot);
        crown.lineTo (x, bandTop);
        const float tipY[5] = { 0.34f, 0.20f, 0.05f, 0.20f, 0.34f };
        for (int i = 0; i < 5; ++i)
        {
            const float tipX = x + w * (0.08f + 0.21f * (float) i);
            crown.lineTo (tipX, y + h * tipY[i]);
            if (i < 4)
                crown.lineTo (x + w * (0.185f + 0.21f * (float) i), valley);
        }
        crown.lineTo (x + w, bandTop);
        crown.lineTo (x + w, bandBot);
        crown.closeSubPath();

        juce::ColourGradient metal (s.light, x, y, s.dark, x, bandBot, false);
        metal.addColour (0.55, s.mid);
        g.setGradientFill (metal);
        g.fillPath (crown);
        g.setColour (s.edge);
        g.strokePath (crown, juce::PathStrokeType (1.6f));

        // Orb tips.
        for (int i = 0; i < 5; ++i)
        {
            const float tipX = x + w * (0.08f + 0.21f * (float) i);
            const float tipTop = y + h * tipY[i];
            const float r = w * 0.032f;
            g.setColour (s.light);
            g.fillEllipse (tipX - r, tipTop - r, r * 2.0f, r * 2.0f);
            g.setColour (s.edge);
            g.drawEllipse (tipX - r, tipTop - r, r * 2.0f, r * 2.0f, 1.0f);
            g.setColour (juce::Colours::white.withAlpha (0.9f));
            g.fillEllipse (tipX - r * 0.35f, tipTop - r * 0.45f, r * 0.55f, r * 0.55f);
        }

        // Jewelled band: scheme jewel / light alternating, dark settings.
        const float bandMid = (bandTop + bandBot) * 0.5f;
        for (int i = 0; i < 5; ++i)
        {
            const float jx = x + w * (0.13f + 0.185f * (float) i);
            const float r = w * (i == 2 ? 0.045f : 0.034f);
            g.setColour (i % 2 == 0 ? s.jewel : s.jewelAlt);
            g.fillEllipse (jx - r, bandMid - r, r * 2.0f, r * 2.0f);
            g.setColour (s.edge);
            g.drawEllipse (jx - r, bandMid - r, r * 2.0f, r * 2.0f, 1.0f);
        }

        // Centre jewel on the tall point.
        const float cx = x + w * 0.5f, cy = y + h * 0.38f, t = w * 0.045f;
        juce::Path gem;
        gem.startNewSubPath (cx, cy - t);
        gem.lineTo (cx + t, cy);
        gem.lineTo (cx, cy + t);
        gem.lineTo (cx - t, cy);
        gem.closeSubPath();
        g.setColour (s.jewel);
        g.fillPath (gem);
        g.setColour (s.edge);
        g.strokePath (gem, juce::PathStrokeType (1.0f));
    }

    // The pre-learn crown: gold metal, ruby / diamond band.
    void drawGoldCrownOverlay (juce::Graphics& g, juce::Rectangle<float> area)
    {
        drawCrownOverlay (g, area,
                          { juce::Colour (0xffffe9a8), juce::Colour (0xfff2c14e),
                            juce::Colour (0xffa8741a), juce::Colour (0xffd21f2c),
                            juce::Colour (0xfff4f8ff), juce::Colour (0xff6e4d0c) });
    }
}

//==============================================================================
MagicMicLookAndFeel::MagicMicLookAndFeel()
{
    setColour (juce::Slider::rotarySliderFillColourId, C::red);
    setColour (juce::Slider::rotarySliderOutlineColourId, C::panelEdge);
    setColour (juce::Slider::thumbColourId, C::red);
    setColour (juce::Slider::trackColourId, C::red);
    setColour (juce::Slider::backgroundColourId, C::darkRed);
    setColour (juce::ToggleButton::tickColourId, C::red);
    setColour (juce::ToggleButton::textColourId, C::textMain);
    setColour (juce::Label::textColourId, C::textMain);
    // Popup menus match the preset box: near-black face, gold text,
    // deep-red highlight (family standard).
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xf50a0a0c));
    setColour (juce::PopupMenu::textColourId, juce::Colour (0xfff2c14e));
    setColour (juce::PopupMenu::highlightedBackgroundColourId, C::darkRed);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colour (0xffffe9a8));
    setColour (juce::PopupMenu::headerTextColourId, juce::Colour (0xfff2c14e));
}

juce::Font MagicMicLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    // The preset box lettering is the embedded blackletter (its face
    // is drawn by drawComboBox, which fits the size itself); every
    // other combo keeps bold 14 pt gold-on-black (family standard).
    if (box.getComponentID() == "presetBox")
        return presetNameFont (20.0f);
    return juce::Font (juce::FontOptions (14.0f, juce::Font::bold));
}

juce::Font MagicMicLookAndFeel::getPopupMenuFont()
{
    // Menu items in the same blackletter as the preset names.
    return presetNameFont (17.0f);
}

void MagicMicLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height,
                                        bool isButtonDown, int buttonX, int buttonY,
                                        int buttonW, int buttonH, juce::ComboBox& box)
{
    if (box.getComponentID() != "presetBox")
    {
        juce::LookAndFeel_V4::drawComboBox (g, width, height, isButtonDown,
                                            buttonX, buttonY, buttonW, buttonH, box);
        return;
    }

    // THE POPPING PRESET BOX (blueprint): the component now covers the
    // artwork's whole printed preset box (measured 476,581 238x139 on
    // the 1200x800 face), so what is drawn here IS the box - raised,
    // 3D, ornate glowing gold frame, "PRESET:" caption and the preset
    // name in gold blackletter. No stock control, no printed text
    // showing through underneath.
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    const float corner = 16.0f;

    // Soft glow in the preset's accent colour, so the gold box sits
    // naturally on every face (red on Trap King, ice on Still Here).
    g.setColour (presetAccent.withAlpha (0.15f));
    g.drawRoundedRectangle (bounds.reduced (3.5f), corner, 7.0f);

    // Raised black face: near-black vertical gradient.
    auto face = bounds.reduced (5.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d1d24), face.getX(), face.getY(),
                                             juce::Colour (0xff060608), face.getX(), face.getBottom(),
                                             false));
    g.fillRoundedRectangle (face, corner - 3.0f);
    // Top sheen line, just under the frame - the 3D lift.
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawLine (face.getX() + corner, face.getY() + 2.0f,
                face.getRight() - corner, face.getY() + 2.0f, 1.2f);

    // Ornate double gold frame: dark groove, bright rim, fine inner line.
    g.setColour (juce::Colour (0xff6e4d0c));
    g.drawRoundedRectangle (bounds.reduced (1.0f), corner, 3.2f);
    g.setColour (juce::Colour (0xfff2c14e));
    g.drawRoundedRectangle (bounds.reduced (2.6f), corner - 1.0f, 1.6f);
    g.setColour (juce::Colour (0xffffe9a8).withAlpha (0.8f));
    g.drawRoundedRectangle (bounds.reduced (6.5f), corner - 4.5f, 1.0f);

    // Corner diamonds: gold settings with a ruby heart.
    auto cornerDiamond = [&g] (float cx, float cy)
    {
        const float r = 5.0f;
        juce::Path d;
        d.startNewSubPath (cx, cy - r);
        d.lineTo (cx + r, cy);
        d.lineTo (cx, cy + r);
        d.lineTo (cx - r, cy);
        d.closeSubPath();
        g.setColour (juce::Colour (0xfff2c14e));
        g.fillPath (d);
        g.setColour (C::red);
        g.fillEllipse (cx - 1.6f, cy - 1.6f, 3.2f, 3.2f);
    };
    cornerDiamond (bounds.getX() + 13.0f, bounds.getY() + 13.0f);
    cornerDiamond (bounds.getRight() - 13.0f, bounds.getY() + 13.0f);
    cornerDiamond (bounds.getX() + 13.0f, bounds.getBottom() - 13.0f);
    cornerDiamond (bounds.getRight() - 13.0f, bounds.getBottom() - 13.0f);

    // Caption, as printed on the artwork's box.
    g.setColour (juce::Colour (0xfff2c14e));
    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText ("P R E S E T :", juce::Rectangle<float> (face.getX(), face.getY() + 9.0f,
                                                         face.getWidth(), 14.0f),
                juce::Justification::centred);

    // The preset name: gold blackletter, auto-fitted so the longest
    // name ("GUTTA I'm Still Here") stays inside the box at a glance.
    const auto name = box.getText();
    auto nameArea = juce::Rectangle<float> (face.getX() + 8.0f, face.getY() + 26.0f,
                                            face.getWidth() - 42.0f, face.getHeight() - 34.0f);
    float fontSize = 27.0f;
    auto font = presetNameFont (fontSize);
    while (fontSize > 13.0f && font.getStringWidth (name) > (int) nameArea.getWidth())
    {
        fontSize -= 1.0f;
        font = presetNameFont (fontSize);
    }
    g.setFont (font);
    g.setColour (juce::Colour (0xff6e4d0c));
    g.drawText (name, nameArea.translated (0.0f, 1.6f), juce::Justification::centred);
    g.setColour (juce::Colour (0xfff2c14e));
    g.drawText (name, nameArea, juce::Justification::centred);

    // Gold drop triangle at the right, like the artwork prints.
    const float tx = face.getRight() - 21.0f;
    const float ty = face.getCentreY() + 6.0f;
    juce::Path tri;
    tri.startNewSubPath (tx - 7.0f, ty - 4.5f);
    tri.lineTo (tx + 7.0f, ty - 4.5f);
    tri.lineTo (tx, ty + 5.5f);
    tri.closeSubPath();
    g.setColour (isButtonDown ? juce::Colour (0xffffe9a8) : juce::Colour (0xfff2c14e));
    g.fillPath (tri);

    juce::ignoreUnused (buttonX, buttonY, buttonW, buttonH);
}

void MagicMicLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y,
                                            int width, int height,
                                            float sliderPos, float startAngle,
                                            float endAngle, juce::Slider& slider)
{
    auto bounds = juce::Rectangle<float> ((float) x, (float) y,
                                          (float) width, (float) height).reduced (3.0f);
    auto centre = bounds.getCentre();
    const float outerRadius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const float arcRadius = outerRadius - 7.0f;
    const float knobRadius = arcRadius - 8.0f;
    const float angle = startAngle + sliderPos * (endAngle - startAngle);

    // Gold pill number ABOVE the knob, ALWAYS visible (blueprint): the
    // large gold pill is drawn on every repaint, so a learned value is
    // visible the moment it lands - no hovering needed.
    {
        const juce::String valueText = slider.getTextFromValue (slider.getValue());
        g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
        const float pillW = juce::jmin (bounds.getWidth(),
                                        (float) g.getCurrentFont().getStringWidth (valueText) + 18.0f);
        auto pill = juce::Rectangle<float> (centre.x - pillW * 0.5f, bounds.getY() + 1.0f,
                                            pillW, 22.0f);
        g.setColour (juce::Colour (0xee0a0a0c));
        g.fillRoundedRectangle (pill, 6.0f);
        g.setColour (juce::Colour (0xfff2c14e));
        g.drawRoundedRectangle (pill, 6.0f, 1.5f);
        g.drawText (valueText, pill, juce::Justification::centred);
    }

    // Tick ring (11 ticks across the sweep)
    g.setColour (C::panelEdge);
    for (int i = 0; i <= 10; ++i)
    {
        const float a = startAngle + (endAngle - startAngle) * (float) i / 10.0f;
        const float c = std::cos (a), s = std::sin (a);
        g.drawLine (centre.x + c * (outerRadius - 3.5f), centre.y + s * (outerRadius - 3.5f),
                    centre.x + c * outerRadius,          centre.y + s * outerRadius, 1.4f);
    }

    // Background arc track
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                         startAngle, endAngle, true);
    g.setColour (juce::Colour (0xff26262e));
    g.strokePath (track, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));

    // Value arc (preset accent - the knob recolours with the preset)
    if (sliderPos > 0.001f)
    {
        juce::Path valueArc;
        valueArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                startAngle, angle, true);
        g.setColour (presetAccent);
        g.strokePath (valueArc, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
    }

    // The knob is a jewel set in a gold rim (family Crown look), and
    // its gem takes the CURRENT PRESET's scheme - the same light /
    // dark / jewel colours as the mic in the window (blueprint: mic +
    // knobs + EQ change colour together when a preset is pressed).
    // The gold rim, gold pointer and gold number pill never change.
    juce::Rectangle<float> knobBounds (centre.x - knobRadius, centre.y - knobRadius,
                                       knobRadius * 2.0f, knobRadius * 2.0f);
    const auto knobScheme = micSchemeForPreset (presetIndex);
    juce::ColourGradient gem (knobScheme.light, centre.x, knobBounds.getY(),
                              knobScheme.dark, centre.x, knobBounds.getBottom(), false);
    gem.addColour (0.45, knobScheme.light.interpolatedWith (knobScheme.dark, 0.35f));
    // Only a whisper of the jewel colour at the very bottom rim: the
    // old 0.72 stop washed the whole lower face in the jewel colour,
    // which made the GOLD Sweet Spot knobs render red (the jewel is
    // ruby) - the face must stay light -> dark (the preset's metal),
    // with the jewel living in the tiny centre cap below.
    gem.addColour (0.9, knobScheme.jewel.interpolatedWith (knobScheme.dark, 0.6f));
    g.setGradientFill (gem);
    g.fillEllipse (knobBounds);
    g.setColour (juce::Colour (0xfff2c14e));
    g.drawEllipse (knobBounds, 2.0f);
    g.setColour (C::darkRed);
    g.drawEllipse (knobBounds.expanded (1.5f), 1.0f);

    // Facets: lines from the centre stone out to the rim, and a small
    // diamond table in the middle, so the gem reads as cut, not flat.
    const float facetR = knobRadius * 0.92f;
    g.setColour (juce::Colours::white.withAlpha (0.45f));
    for (int i = 0; i < 6; ++i)
    {
        const float a = juce::MathConstants<float>::pi * (float) i / 3.0f;
        g.drawLine (centre.x, centre.y,
                    centre.x + std::cos (a) * facetR, centre.y + std::sin (a) * facetR, 1.0f);
    }
    juce::Path table;
    const float t = knobRadius * 0.34f;
    table.startNewSubPath (centre.x, centre.y - t);
    table.lineTo (centre.x + t, centre.y);
    table.lineTo (centre.x, centre.y + t);
    table.lineTo (centre.x - t, centre.y);
    table.closeSubPath();
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.fillPath (table);
    g.setColour (juce::Colour (0xff8a5f0e));
    g.strokePath (table, juce::PathStrokeType (1.0f));

    // Sparkles on the gem
    g.setColour (juce::Colours::white.withAlpha (0.9f));
    g.fillEllipse (centre.x - knobRadius * 0.45f, centre.y - knobRadius * 0.55f, 3.0f, 3.0f);
    g.fillEllipse (centre.x + knobRadius * 0.30f, centre.y - knobRadius * 0.25f, 2.0f, 2.0f);

    // Pointer (gold, on the jewel)
    juce::Path pointer;
    pointer.addRoundedRectangle (-1.8f, -knobRadius * 0.94f, 3.6f, knobRadius * 0.62f, 1.8f);
    pointer.applyTransform (juce::AffineTransform::rotation (angle)
                                .translated (centre.x, centre.y));
    g.setColour (juce::Colour (0xfff2c14e));
    g.fillPath (pointer);

    // Centre cap: a jewel in the preset's colour, set in gold
    g.setColour (knobScheme.jewel);
    g.fillEllipse (centre.x - 3.0f, centre.y - 3.0f, 6.0f, 6.0f);
    g.setColour (juce::Colour (0xfff2c14e));
    g.drawEllipse (centre.x - 3.0f, centre.y - 3.0f, 6.0f, 6.0f, 1.0f);
}

void MagicMicLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y,
                                            int width, int height, float sliderPos,
                                            float minSliderPos, float maxSliderPos,
                                            juce::Slider::SliderStyle, juce::Slider&)
{
    const float trackY = (float) y + (float) height * 0.5f;

    g.setColour (juce::Colour (0xff26262e));
    g.fillRoundedRectangle ((float) x, trackY - 2.5f, (float) width, 5.0f, 2.5f);

    if (sliderPos > minSliderPos)
    {
        g.setColour (C::red);
        g.fillRoundedRectangle ((float) x, trackY - 2.5f, sliderPos - (float) x, 5.0f, 2.5f);
    }

    juce::Rectangle<float> thumb (sliderPos - 6.0f, (float) y + 1.0f, 12.0f, (float) height - 2.0f);
    g.setColour (C::panelLight);
    g.fillRoundedRectangle (thumb, 3.0f);
    g.setColour (C::red);
    g.drawRoundedRectangle (thumb, 3.0f, 1.2f);

    juce::ignoreUnused (maxSliderPos);
}

void MagicMicLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                            bool highlighted, bool)
{
    // The crown LEARN button sits on the artwork's bottom-right crown.
    // While LEARN has not landed, a GOLD crown is drawn over the
    // artwork (idle: with a faint outline; listening: with a pulsing
    // red halo). The moment a pass lands, the crown is redrawn in the
    // CURRENT PRESET'S microphone colours (blueprint section 1
    // refinement) - gold for Sweet Spot, black/red for Trap King,
    // rose-gold, purple+gold, silver/ice for the others - ringed in
    // the preset accent: the flip Gutta watches for.
    if (button.getComponentID() == "crownLearn")
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (2.0f);
        if (! learnFinished)
        {
            drawGoldCrownOverlay (g, bounds.reduced (3.0f, 3.0f));
            if (button.getToggleState())
            {
                const double t = juce::Time::getMillisecondCounterHiRes();
                const float pulse = 0.45f + 0.30f * (float) std::sin (t * 0.006);
                g.setColour (C::red.withAlpha (pulse));
                g.drawRoundedRectangle (bounds, 14.0f, 3.0f);
            }
            else
            {
                g.setColour (juce::Colour (0xfff2c14e).withAlpha (highlighted ? 0.65f : 0.30f));
                g.drawRoundedRectangle (bounds, 14.0f, 1.5f);
            }
        }
        else
        {
            // LEARNED: the crown turns THE SAME COLOUR AS THE
            // MICROPHONE of the current preset (blueprint section 1
            // refinement, 2026-12-01) - the scheme-tinted crown is
            // drawn over the artwork's crown in the mic's own metal
            // and jewel colours, ringed in the preset accent. (The
            // artwork's baked crown is black/red on the Sweet Spot,
            // Pimp Talk and King Is Back faces, so without this the
            // learned crown would not match the mic on those presets.)
            const auto scheme = micSchemeForPreset (presetIndex);
            drawCrownOverlay (g, bounds.reduced (3.0f, 3.0f),
                              { scheme.light,
                                scheme.light.interpolatedWith (scheme.dark, 0.45f),
                                scheme.dark,
                                scheme.jewel,
                                scheme.light,
                                scheme.dark.interpolatedWith (juce::Colours::black, 0.55f) });
            g.setColour (presetAccent.withAlpha (0.9f));
            g.drawRoundedRectangle (bounds, 14.0f, 2.5f);
        }
        return;
    }

    auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = button.getToggleState();

    if (on)
    {
        g.setGradientFill (juce::ColourGradient (C::red, bounds.getX(), bounds.getY(),
                                                 C::darkRed, bounds.getX(), bounds.getBottom(),
                                                 false));
        g.fillRoundedRectangle (bounds, bounds.getHeight() * 0.5f);
        g.setColour (C::textMain);
    }
    else
    {
        g.setColour (C::panelLight);
        g.fillRoundedRectangle (bounds, bounds.getHeight() * 0.5f);
        g.setColour (highlighted ? C::darkRed : C::panelEdge);
    }
    g.drawRoundedRectangle (bounds, bounds.getHeight() * 0.5f, 1.2f);

    // LED dot
    const float dotR = 4.0f;
    const float dotX = bounds.getX() + 13.0f;
    const float dotY = bounds.getCentreY();
    g.setColour (on ? C::textMain : juce::Colour (0xff4a4a52));
    g.fillEllipse (dotX - dotR, dotY - dotR, dotR * 2.0f, dotR * 2.0f);

    g.setColour (on ? C::textMain : C::textDim);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawText (button.getButtonText(),
                bounds.withLeft (bounds.getX() + 22.0f),
                juce::Justification::centredLeft);
}

void MagicMicSpectrumPanel::setPresetScheme (int presetIndex)
{
    presetAccent = presetAccentColour (presetIndex);
    repaint();
}

void MagicMicSpectrumPanel::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    // Translucent smoke over the artwork's EQ window: the approved
    // face shows through, the live bars stay readable on top of it.
    g.setColour (juce::Colour (0xc0101013));
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.35f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.0f);

    auto& state = processor.getValueTreeState();
    const bool bypassed = state.getRawParameterValue ("bypass")->load (std::memory_order_relaxed) > 0.5f;

    // (No title text: the artwork already prints "EQ - LIVE SPECTRUM"
    // above this window. The IN / OUT readouts below are live data the
    // artwork cannot show, so those stay.)

    // Plot geometry.
    const juce::Rectangle<float> plot (16.0f, 32.0f,
                                       bounds.getWidth() - 32.0f, bounds.getHeight() - 58.0f);

    // In / out peak readouts: live data the artwork cannot print, so
    // they stay - tucked into the plot's top-right corner on a smoke
    // backing, clear of the artwork's printed "EQ - LIVE SPECTRUM".
    const float inDb = juce::Decibels::gainToDecibels (
        juce::jmax (processor.getInputLevel (0), processor.getInputLevel (1)), -48.0f);
    const float outDb = juce::Decibels::gainToDecibels (
        juce::jmax (processor.getOutputLevel (0), processor.getOutputLevel (1)), -48.0f);
    const juce::Rectangle<float> readoutBox (plot.getRight() - 168.0f, plot.getY() + 2.0f,
                                             164.0f, 17.0f);
    g.setColour (juce::Colour (0xb3000000));
    g.fillRoundedRectangle (readoutBox, 4.0f);
    g.setColour (C::textDim);
    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    g.drawText ("IN " + juce::String (juce::jlimit (-48.0f, 0.0f, inDb), 1)
                + "   OUT " + juce::String (juce::jlimit (-48.0f, 0.0f, outDb), 1) + " dB",
                readoutBox, juce::Justification::centredRight);

    g.setColour (C::gridLine);
    for (int i = 1; i < 4; ++i)
    {
        const float y = plot.getY() + plot.getHeight() * (float) i / 4.0f;
        g.drawLine (plot.getX(), y, plot.getRight(), y, 1.0f);
    }

    // 8 live bars from the processor's IIR analysis bank: tall,
    // glowing, accent at the top melting to gold at the bottom, with a
    // peak-hold cap and a smooth gold curve riding the bar tops - the
    // expensive EQ look (BLUEPRINT section 2).
    {
        static constexpr float bandCentreHz[8] = { 65.0f, 135.0f, 265.0f, 525.0f,
                                                   1050.0f, 2100.0f, 4200.0f, 12000.0f };
        const char* bandLabels[8] = { "65", "135", "265", "525", "1k", "2.1k", "4.2k", "12k" };
        const float slotW = plot.getWidth() / 8.0f;
        const float barWidth = slotW * 0.58f;
        const float maxBarH = plot.getHeight();

        juce::Path topCurve;
        for (int i = 0; i < 8; ++i)
        {
            const float db = processor.getSpectrumBandDb (i);
            const float norm = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            spectrumDisplay[i] = juce::jmax (norm, spectrumDisplay[i] * 0.80f);
            spectrumPeak[i] = juce::jmax (spectrumDisplay[i], spectrumPeak[i] * 0.93f);

            const float cx = plot.getX() + slotW * ((float) i + 0.5f);
            const float h = spectrumDisplay[i] * maxBarH;
            if (h > 1.0f)
            {
                auto bar = juce::Rectangle<float> (cx - barWidth * 0.5f,
                                                   plot.getBottom() - h, barWidth, h);
                g.setGradientFill (juce::ColourGradient (presetAccent,
                                                         bar.getX(), bar.getY(),
                                                         juce::Colour (0xfff2c14e),
                                                         bar.getX(), bar.getBottom(), false));
                g.fillRoundedRectangle (bar, 2.0f);
            }
            const float peakH = spectrumPeak[i] * maxBarH;
            if (peakH > 1.0f)
            {
                g.setColour (presetAccent);
                g.fillRect (cx - barWidth * 0.5f, plot.getBottom() - peakH - 2.0f,
                            barWidth, 2.0f);
            }

            const float topY = plot.getBottom() - juce::jmax (h, 2.0f);
            if (i == 0)
                topCurve.startNewSubPath (cx, topY);
            else
                topCurve.lineTo (cx, topY);

            g.setColour (C::textDim);
            g.setFont (juce::Font (juce::FontOptions (9.0f)));
            g.drawText (bandLabels[i], cx - slotW * 0.5f, plot.getBottom() + 4.0f,
                        slotW, 12.0f, juce::Justification::centred);
            juce::ignoreUnused (bandCentreHz);
        }

        // Smooth gold curve over the bar tops.
        g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.25f));
        g.strokePath (topCurve, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
        g.setColour (juce::Colour (0xfff2c14e));
        g.strokePath (topCurve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
    }

    if (bypassed)
    {
        g.setColour (C::textDim.withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        g.drawText ("BYPASSED", plot, juce::Justification::centred);
    }
}

//==============================================================================
MagicMicContent::MagicMicContent (MagicMicProcessor& p)
    : processor (p),
      spectrumPanel (p)
{
    setLookAndFeel (&lookAndFeel);

    // Load the five approved preset faces (base64-embedded in
    // FaceData.h). paint() draws the current preset's face full-bleed;
    // every control below overlays its matching printed part in the artwork.
    {
        const char* encoded[5] = { FaceData::face0Base64, FaceData::face1Base64,
                                   FaceData::face2Base64, FaceData::face3Base64,
                                   FaceData::face4Base64 };
        for (int i = 0; i < 5; ++i)
        {
            juce::MemoryOutputStream decoded;
            if (juce::Base64::convertFromBase64 (decoded, encoded[i]))
            {
                decoded.flush();
                faceImages[i] = juce::ImageFileFormat::loadFrom (decoded.getData(),
                                                                 decoded.getDataSize());
            }
        }
    }

    auto setupKnob = [this] (juce::Slider& slider, juce::Label& label,
                             const juce::String& name)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setColour (juce::Slider::textBoxTextColourId, C::textMain);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (slider);

        label.setText (name, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        label.setJustificationType (juce::Justification::centred);
        // Knob names in gold, like the titles (family look).
        label.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        addAndMakeVisible (label);
    };

    setupKnob (driveSlider, driveLabel, "DRIVE");
    setupKnob (bodySlider, bodyLabel, "BODY");
    setupKnob (airSlider, airLabel, "AIR");
    setupKnob (deessSlider, deessLabel, "DE-ESS");
    setupKnob (inputSlider, inputLabel, "INPUT");
    setupKnob (outputSlider, outputLabel, "OUTPUT");
    setupKnob (mixSlider, mixLabel, "MIX");
    setupKnob (reverbSlider, reverbLabel, "REVERB");
    setupKnob (delaySlider, delayLabel, "DELAY");
    setupKnob (characterSlider, characterLabel, "CHARACTER");
    setupKnob (rideSlider, rideLabel, "GAIN RIDE");
    setupKnob (memorySlider, memoryLabel, "VOICE MEMORY");
    // The two long names run smaller so they fit their knob column.
    characterLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    rideLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    memoryLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));

    // Little two-word down/up sublabel under EVERY knob, in small gold
    // letters - EXACT blueprint wording, down = one thing, up = the
    // other. Never left out.
    auto setupSublabel = [this] (juce::Label& label, const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (8.5f, juce::Font::bold)));
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        addAndMakeVisible (label);
    };
    setupSublabel (driveSubLabel,     "down clean / up grit");
    setupSublabel (bodySubLabel,      "down thin / up full");
    setupSublabel (airSubLabel,       "down dark / up bright");
    setupSublabel (deessSubLabel,     "down off / up smooth");
    setupSublabel (inputSubLabel,     "down quiet / up loud");
    setupSublabel (outputSubLabel,    "down quiet / up loud");
    setupSublabel (mixSubLabel,       "down dry / up wet");
    setupSublabel (reverbSubLabel,    "down dry / up big");
    setupSublabel (delaySubLabel,     "down off / up echo");
    setupSublabel (characterSubLabel, "down intimate / up big stage");
    setupSublabel (rideSubLabel,      "down off / up steady");
    setupSublabel (memorySubLabel,    "down slow learn / up fast learn");

    // MIC + SPACE strip combos: items come from the parameters
    // themselves, so the lists can never drift from the processor.
    auto& state = processor.getValueTreeState();
    auto setupStrip = [this, &state] (juce::ComboBox& box, juce::Label& label,
                                      const char* paramId, const juce::String& name)
    {
        label.setText (name, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        label.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
        addAndMakeVisible (label);

        if (auto* param = state.getParameter (paramId))
            box.addItemList (param->getAllValueStrings(), 1);
        box.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0a0a0c));
        box.setColour (juce::ComboBox::textColourId, juce::Colour (0xfff2c14e));
        box.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xfff2c14e));
        box.setColour (juce::ComboBox::arrowColourId, C::red);
        box.setColour (juce::ComboBox::buttonColourId, juce::Colour (0xff141418));
        addAndMakeVisible (box);
    };
    setupStrip (modelBox, modelStripLabel, "model", "MODEL");
    setupStrip (reverbPresetBox, reverbStripLabel, "reverbPreset", "REVERB");
    setupStrip (delayPresetBox, delayStripLabel, "delayPreset", "DELAY");

    // Model name label under the mic window (timer keeps it current).
    modelLabel.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    modelLabel.setJustificationType (juce::Justification::centred);
    modelLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
    addAndMakeVisible (modelLabel);

    addAndMakeVisible (bypassButton);

    // Learn: the crown toggle (crown standard) + its status line.
    learnButton.setComponentID ("crownLearn");
    addAndMakeVisible (learnButton);

    learnLabel.setText ("LEARN: PRESS THE CROWN, PLAY YOUR VOCAL - IT TUNES ITSELF TO YOUR MIC.",
                        juce::dontSendNotification);
    learnLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    learnLabel.setJustificationType (juce::Justification::centred);
    learnLabel.setColour (juce::Label::textColourId, C::textDim);
    addAndMakeVisible (learnLabel);

    addAndMakeVisible (spectrumPanel);

    driveAttachment = std::make_unique<SliderAttachment> (state, "drive", driveSlider);
    bodyAttachment = std::make_unique<SliderAttachment> (state, "body", bodySlider);
    airAttachment = std::make_unique<SliderAttachment> (state, "air", airSlider);
    deessAttachment = std::make_unique<SliderAttachment> (state, "deess", deessSlider);
    inputAttachment = std::make_unique<SliderAttachment> (state, "input", inputSlider);
    outputAttachment = std::make_unique<SliderAttachment> (state, "output", outputSlider);
    mixAttachment = std::make_unique<SliderAttachment> (state, "mix", mixSlider);
    reverbAttachment = std::make_unique<SliderAttachment> (state, "reverb", reverbSlider);
    delayAttachment = std::make_unique<SliderAttachment> (state, "delay", delaySlider);
    characterAttachment = std::make_unique<SliderAttachment> (state, "character", characterSlider);
    rideAttachment = std::make_unique<SliderAttachment> (state, "ride", rideSlider);
    memoryAttachment = std::make_unique<SliderAttachment> (state, "memory", memorySlider);
    bypassAttachment = std::make_unique<ButtonAttachment> (state, "bypass", bypassButton);
    learnAttachment = std::make_unique<ButtonAttachment> (state, "learn", learnButton);
    modelAttachment = std::make_unique<ComboBoxAttachment> (state, "model", modelBox);
    reverbPresetAttachment = std::make_unique<ComboBoxAttachment> (state, "reverbPreset", reverbPresetBox);
    delayPresetAttachment = std::make_unique<ComboBoxAttachment> (state, "delayPreset", delayPresetBox);

    // GUTTA preset picker, in the popping gold box at the bottom
    // centre. onChange calls processor.applyPreset - but only for a
    // genuine new pick (see lastAppliedPreset): the attachment
    // restoring the saved preset on window reopen must not reset
    // tweaked knobs. It also applies the preset's visual scheme.
    presetLabel.setText ("PRESET", juce::dontSendNotification);
    presetLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    presetLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
    addAndMakeVisible (presetLabel);

    // The component ID is how the look-and-feel knows to draw this
    // box as the popping preset box (drawComboBox / getComboBoxFont).
    presetBox.setComponentID ("presetBox");
    if (auto* presetParam = state.getParameter ("preset"))
        presetBox.addItemList (presetParam->getAllValueStrings(), 1);
    presetBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0a0a0c));
    // The name is painted by drawComboBox (fitted gold blackletter),
    // so the combo's own text label is made transparent - otherwise
    // JUCE's internal label prints the name a second time on top.
    presetBox.setColour (juce::ComboBox::textColourId, juce::Colours::transparentBlack);
    presetBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xfff2c14e));
    presetBox.setColour (juce::ComboBox::arrowColourId, C::red);
    presetBox.setColour (juce::ComboBox::buttonColourId, juce::Colour (0xff141418));
    addAndMakeVisible (presetBox);

    presetAttachment = std::make_unique<ComboBoxAttachment> (state, "preset", presetBox);
    lastAppliedPreset = juce::jlimit (0, 4, presetBox.getSelectedItemIndex());
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedItemIndex();
        if (idx >= 0 && idx != lastAppliedPreset)
        {
            lastAppliedPreset = idx;
            processor.applyPreset (idx);
            applyPresetVisuals (idx);
        }
    };
    // Paint the face in the restored preset's colours on open.
    applyPresetVisuals (lastAppliedPreset);

    // A-B compare box, bottom centre-right next to the preset box.
    // Guarded the same way: a reopen restore must not re-apply.
    abLabel.setText ("A-B", juce::dontSendNotification);
    abLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    abLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff2c14e));
    addAndMakeVisible (abLabel);

    if (auto* abParam = state.getParameter ("ab"))
        abBox.addItemList (abParam->getAllValueStrings(), 1);
    abBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0a0a0c));
    abBox.setColour (juce::ComboBox::textColourId, juce::Colour (0xfff2c14e));
    abBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xfff2c14e));
    abBox.setColour (juce::ComboBox::arrowColourId, C::red);
    abBox.setColour (juce::ComboBox::buttonColourId, juce::Colour (0xff141418));
    addAndMakeVisible (abBox);

    abAttachment = std::make_unique<ComboBoxAttachment> (state, "ab", abBox);
    lastAppliedAB = juce::jlimit (0, 1, abBox.getSelectedItemIndex());
    abBox.onChange = [this]
    {
        const int idx = abBox.getSelectedItemIndex();
        if (idx >= 0 && idx != lastAppliedAB)
        {
            lastAppliedAB = idx;
            processor.applyAB (idx);
        }
    };

    // The artwork already prints "PRESET:", "A-B" and the model name
    // captions in place, so the matching editor labels stay hidden -
    // the real ComboBoxes sit on top of the artwork's boxes instead.
    // Same for the 12 knob name / down-up labels: the artwork prints
    // every one of them under its knobs, and printing ours on top
    // produced a garbled double-print in the first face render.
    presetLabel.setVisible (false);
    abLabel.setVisible (false);
    modelLabel.setVisible (false);
    for (auto* l : { &driveLabel, &bodyLabel, &airLabel, &deessLabel,
                     &inputLabel, &outputLabel, &mixLabel, &reverbLabel,
                     &delayLabel, &characterLabel, &rideLabel, &memoryLabel,
                     &driveSubLabel, &bodySubLabel, &airSubLabel, &deessSubLabel,
                     &inputSubLabel, &outputSubLabel, &mixSubLabel, &reverbSubLabel,
                     &delaySubLabel, &characterSubLabel, &rideSubLabel, &memorySubLabel })
        l->setVisible (false);

    // The model-strip captions sit over the artwork's curtain/frame,
    // so they get a smoke backing for contrast.
    for (auto* l : { &modelStripLabel, &reverbStripLabel, &delayStripLabel })
        l->setColour (juce::Label::backgroundColourId, juce::Colour (0xb3000000));

    setSize (designWidth, designHeight);
    startTimerHz (30);
}

MagicMicContent::~MagicMicContent()
{
    setLookAndFeel (nullptr);
}

void MagicMicContent::applyPresetVisuals (int presetIndex)
{
    const int idx = juce::jlimit (0, 4, presetIndex);
    lookAndFeel.presetAccent = presetAccentColour (idx);
    lookAndFeel.presetIndex = idx;
    spectrumPanel.setPresetScheme (idx);
    // The mic in the window is drawn in paint() from the preset
    // parameter itself; the gold frame is never recoloured.
    repaint();
}

void MagicMicContent::timerCallback()
{
    spectrumPanel.repaint();

    // Host-driven preset changes (automation, session load) recolour
    // the face and re-apply, exactly like a picker pick (house
    // pattern). A reopen restore matches lastAppliedPreset, so it
    // never re-applies over tweaked knobs.
    if (auto* presetParam = processor.getValueTreeState().getRawParameterValue ("preset"))
    {
        const int idx = juce::jlimit (0, 4, (int) std::round (presetParam->load (std::memory_order_relaxed)));
        if (idx != lastAppliedPreset)
        {
            lastAppliedPreset = idx;
            processor.applyPreset (idx);
            applyPresetVisuals (idx);
        }
    }

    // Host-driven A-B changes apply too, guarded the same way.
    if (auto* abParam = processor.getValueTreeState().getRawParameterValue ("ab"))
    {
        const int idx = juce::jlimit (0, 1, (int) std::round (abParam->load (std::memory_order_relaxed)));
        if (idx != lastAppliedAB)
        {
            lastAppliedAB = idx;
            processor.applyAB (idx);
        }
    }

    // Model name under the mic window follows the model parameter.
    if (auto* modelParam = processor.getValueTreeState().getParameter ("model"))
    {
        const juce::String name = modelParam->getCurrentValueAsText()
                                + "  -  IN THE CHARACTER OF";
        if (modelLabel.getText() != name)
            modelLabel.setText (name, juce::dontSendNotification);
    }

    // Learn: if a pass finalized itself when the transport stopped,
    // switch the toggle back off so the crown tells the truth.
    if (processor.consumeLearnAutoFinalized())
    {
        if (auto* learnParam = processor.getValueTreeState().getParameter ("learn"))
            learnParam->setValueNotifyingHost (0.0f);
    }

    const int learnStatus = processor.getLearnStatus();
    // FINISHED pop: when a pass flips 1 -> 2, the pop frame shows for 3 s.
    if (lastLearnStatus == 1 && learnStatus == 2)
        learnPopUntilMs = juce::Time::getMillisecondCounterHiRes() + 3000.0;
    learnPopActive = learnStatus == 2
        && juce::Time::getMillisecondCounterHiRes() < learnPopUntilMs;
    lastLearnStatus = learnStatus;

    juce::String learnText;
    juce::Colour learnColour = C::textDim;

    if (learnStatus == 1)
    {
        // While learning the status under the crown shows progress %.
        const int pct = juce::jlimit (0, 100,
            (int) std::round (processor.getLearnElapsedSeconds() / 3.0f * 100.0f));
        learnText = "LEARNING... " + juce::String (pct) + "%";
        learnColour = C::red;
    }
    else if (learnStatus == 2)
    {
        learnText = juce::String (juce::CharPointer_UTF8 ("READY \xe2\x80\x94 LEARNED! FINISHED"));
        learnColour = C::red;
    }
    else if (learnStatus == 3)
    {
        learnText = "TOO SHORT - PLAY 3 SECONDS OF VOCAL";
        learnColour = C::textMain;
    }
    else
    {
        learnText = "PRESS THE CROWN + SING";
    }

    if (learnText != lastLearnText)
    {
        lastLearnText = learnText;
        learnLabel.setText (learnText, juce::dontSendNotification);
        learnLabel.setColour (juce::Label::textColourId, learnColour);
    }

    // Crown standard: gold while idle / learning; once a learn pass
    // has been applied (status 2) the crown takes the current preset's
    // microphone colours. The button MUST be repainted on the exact
    // tick the state flips - otherwise the gold crown overlay can
    // linger on screen after the pass has landed (a "crown never
    // flipped" failure mode in its own right).
    const bool finishedNow = (learnStatus == 2);
    if (finishedNow != lookAndFeel.learnFinished)
    {
        lookAndFeel.learnFinished = finishedNow;
        learnButton.repaint();
    }
    if (learnStatus == 1)
    {
        learnButton.repaint();
        repaint();
    }
    if (learnPopActive)
        repaint();
}

//==============================================================================
void MagicMicContent::paint (juce::Graphics& g)
{
    // THE FACE IS THE APPROVED ARTWORK (2026-12-01 design fix). Build
    // #82 shipped a flat red/black vector drawing that looked nothing
    // like the designs Gutta approved, so the vector scene (curtains,
    // drawn crown, drawn mic) is gone: the current preset's approved
    // face image is painted full-bleed and every real control is an
    // overlay on its matching printed part - the jeweled knobs sit
    // on the printed knobs, the live spectrum runs inside the printed
    // EQ window, the preset box covers the printed preset box, and the
    // crown LEARN button sits on the printed crown (gold overlay until
    // a learn pass lands, then a crown in the preset's mic colours).
    const int pi = juce::jlimit (0, 4, lastAppliedPreset);
    if (faceImages[pi].isValid())
        g.drawImage (faceImages[pi], getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit, false);
    else
        g.fillAll (C::background);

    // The artwork bakes the words "READY - LEARNED! FINISHED" under
    // its crown, which would be a lie before LEARN has run. Cover that
    // spot with a smoke plate; the LIVE learn status label (a child
    // component, painted after this) tells the truth on top of it.
    g.setColour (juce::Colour (0xff0b0b0e));
    g.fillRoundedRectangle (874.0f, 680.0f, 200.0f, 50.0f, 6.0f);

    const auto ls = processor.getLearnStatus();

    // The framed "pop" once a pass lands (checklist item 13).
    if (learnPopActive)
    {
        const auto b = learnButton.getBounds().toFloat().expanded (7.0f);
        g.setColour (C::red.withAlpha (0.85f));
        g.drawRoundedRectangle (b, 14.0f, 3.0f);
        g.setColour (juce::Colour (0xfff2c14e).withAlpha (0.55f));
        g.drawRoundedRectangle (b.expanded (3.0f), 16.0f, 1.5f);
    }

    juce::ignoreUnused (ls);
}

void MagicMicContent::resized()
{
    // Overlay layout on the 1200 x 800 approved artwork (positions
    // measured from the face images: every control sits on the
    // printed part the artwork draws for it).
    //
    // MIC MODEL / REVERB / DELAY pickers: the artwork has no strip
    // for these, so they stack compactly over the left curtain -
    // label over box per group, clear of the printed title and mic.
    modelStripLabel.setBounds (84, 146, 176, 13);
    modelBox.setBounds (84, 161, 176, 26);
    reverbStripLabel.setBounds (84, 196, 176, 13);
    reverbPresetBox.setBounds (84, 211, 176, 26);
    delayStripLabel.setBounds (84, 246, 176, 13);
    delayPresetBox.setBounds (84, 261, 176, 26);
    modelLabel.setBounds (84, 292, 176, 14); // hidden; kept in layout

    // ONE row of 12 knobs ON the printed knob row. Printed knob
    // centres run x 152 -> 1040 at y 465; the slider's own centre is
    // its knob centre, and its gold value pill lands on the printed
    // knob number above.
    juce::Slider* sliders[12] = { &driveSlider, &bodySlider, &airSlider, &deessSlider,
                                  &inputSlider, &outputSlider, &mixSlider, &reverbSlider,
                                  &delaySlider, &characterSlider, &rideSlider, &memorySlider };
    juce::Label* labels[12] = { &driveLabel, &bodyLabel, &airLabel, &deessLabel,
                                &inputLabel, &outputLabel, &mixLabel, &reverbLabel,
                                &delayLabel, &characterLabel, &rideLabel, &memoryLabel };
    juce::Label* subs[12] = { &driveSubLabel, &bodySubLabel, &airSubLabel, &deessSubLabel,
                              &inputSubLabel, &outputSubLabel, &mixSubLabel, &reverbSubLabel,
                              &delaySubLabel, &characterSubLabel, &rideSubLabel, &memorySubLabel };
    static const int knobCentreX[12] = { 155, 234, 314, 393, 472, 551,
                                         631, 709, 790, 870, 952, 1039 };
    for (int i = 0; i < 12; ++i)
    {
        const int centreX = knobCentreX[i];
        sliders[i]->setBounds (centreX - 40, 429, 80, 104);
        labels[i]->setBounds (centreX - 50, 524, 100, 15); // hidden; artwork prints them
        subs[i]->setBounds (centreX - 58, 541, 116, 13);   // hidden; artwork prints them
    }

    // Bottom row ON the artwork's bottom band: live spectrum inside
    // the printed EQ window (bottom-left)...
    spectrumPanel.setBounds (100, 562, 368, 168);

    // ...the preset picker inside the printed popping preset box
    // (centre), A-B on the printed A/B buttons (centre-right), the
    // bypass under them on plain panel...
    presetLabel.setBounds (490, 596, 216, 16); // hidden; artwork prints it
    // The picker covers the artwork's WHOLE printed preset box -
    // measured on face_0.jpg: printed gold frame x 478-712,
    // y 583-718, with the printed "PRESET:" caption and script name
    // inside it. The old 216x54 strip covered only the middle, which
    // left the printed caption above and the printed name below
    // showing through (double text, "ugly" - Gutta, 2026-12-01). At
    // 473,578 244x145 the drawn popping box (drawComboBox) replaces
    // the printed one exactly, frame and all (bounds sit a few px
    // outside the printed frame so no rim of it peeks out).
    presetBox.setBounds (473, 578, 244, 145);
    abLabel.setBounds (734, 606, 112, 16);     // hidden; artwork prints it
    abBox.setBounds (732, 628, 118, 50);
    bypassButton.setBounds (732, 690, 118, 26);

    // ...and the transparent crown LEARN button ON the printed crown
    // (bottom-right), its live status label on the smoke plate paint()
    // lays over the artwork's baked-in READY text. The button spans
    // the printed crown's full footprint (measured x 883-1063,
    // y 567-683 on the faces) so the drawn crown overlay covers it
    // edge to edge instead of floating small inside it.
    learnButton.setBounds (882, 572, 180, 112);
    learnLabel.setBounds (880, 692, 188, 26);
}

//==============================================================================
// Resizable editor shell: the design-size content lives at 1200 x 800
// (the approved artwork's aspect) and is scaled to whatever size the
// host/user picks. The default size is 0.8 scale (960 x 640);
// limits are 50%-150% of design size, aspect locked to design.
MagicMicEditor::MagicMicEditor (MagicMicProcessor& p)
    : AudioProcessorEditor (&p), content (p)
{
    addAndMakeVisible (content);

    setResizable (true, false);
    if (auto* boundsConstrainer = getConstrainer())
    {
        boundsConstrainer->setFixedAspectRatio ((double) MagicMicContent::designWidth
                                                / (double) MagicMicContent::designHeight);
        boundsConstrainer->setSizeLimits (MagicMicContent::designWidth / 2,
                                          MagicMicContent::designHeight / 2,
                                          (int) (MagicMicContent::designWidth * 1.5),
                                          (int) (MagicMicContent::designHeight * 1.5));
    }
    setResizeLimits (MagicMicContent::designWidth / 2,
                     MagicMicContent::designHeight / 2,
                     (int) (MagicMicContent::designWidth * 1.5),
                     (int) (MagicMicContent::designHeight * 1.5));

    setSize (960, 640);
}

void MagicMicEditor::resized()
{
    const float scale = (float) getWidth() / (float) MagicMicContent::designWidth;
    content.setTransform (juce::AffineTransform::scale (scale));
    content.setBounds (0, 0, MagicMicContent::designWidth,
                       MagicMicContent::designHeight);
}
