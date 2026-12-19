#include "PluginEditor.h"
#include "ApprovedFace.h"
// GUTTA SLICER v1.0.11 - ACTUAL DESIGN ONLY. The approved picture is
// the face. Code draws NO face: it lays the poster down clean, then
// only live-truth overlays + invisible hit regions over the design's
// own LEARN/ZERO/A/B/UNDO, 16 word boxes, 5 preset buttons, ?/power.
// ? opens the 20-preset drawer; power = hear B/A. No extra paint:
// fillAll clean first every paint, change-only repaint, hidden =
// timer stopped, drawer closed, no paint.
namespace
{
    const juce::Colour goldColour  { 0xfff0b23e };
    const juce::Colour redColour   { 0xffd7263d };
    const juce::Colour greenColour { 0xff37c978 };
    const juce::Colour textColour  { 0xfff4f1ea };
    const juce::Colour dimColour   { 0xffa9aeb8 };
    constexpr float DW = 2288.0f, DH = 1088.0f; // approved design px

    // Hit regions in design px. 0 ?, 1 power, 2 LEARN, 3 ZERO, 4 A,
    // 5 B, 6 UNDO, 10..25 word boxes, 30..34 moves, 40 USE IT.
    juce::Rectangle<float> designRect (int region)
    {
        switch (region)
        {
            case 0: return { 2140, 36, 56, 56 };
            case 1: return { 2208, 36, 56, 56 };
            case 2: return { 1668, 144, 146, 46 };
            case 3: return { 1824, 144, 112, 46 };
            case 4: return { 1950, 144, 60, 46 };
            case 5: return { 2020, 144, 60, 46 };
            case 6: return { 2090, 144, 134, 46 };
            case 40: return { 1330, 970, 230, 42 };
            default: break;
        }
        if (region >= 10 && region < 26)
        {
            const int i = region - 10;
            return { 72.0f + (i % 8) * 269.5f, (i < 8 ? 242.0f : 478.0f), 257.0f, 222.0f };
        }
        if (region >= 30 && region < 35)
            return { 40.0f + (region - 30) * 446.0f, 756.0f, 426.0f, 106.0f };
        return {};
    }
    juce::String fmtTime (double s)
    {
        s = juce::jmax (0.0, s);
        return juce::String ((int) (s / 60.0)) + ":"
             + juce::String (s - (int) (s / 60.0) * 60.0, 1).paddedLeft ('0', 4);
    }

    // 20-preset drawer, hidden until ? - no face clutter.
    class PresetOverlay final : public juce::Component
    {
    public:
        PresetOverlay (GuttaSlicerAudioProcessor& p, std::function<void (int)> onPick,
                       std::function<void()> onClose)
            : processor (p), pick (std::move (onPick)), close (std::move (onClose))
        {
            for (int i = 0; i < 20; ++i)
            {
                auto* b = buttons.add (new juce::TextButton());
                b->setButtonText ((i + 1 < 10 ? "0" : "") + juce::String (i + 1) + "  " + processor.presetName (i));
                style (*b, juce::Colour (0xff1d2026), textColour);
                b->onClick = [this, i] { pick (i); };
                addAndMakeVisible (b);
            }
            closeButton.setButtonText ("X  CLOSE");
            style (closeButton, redColour, textColour);
            closeButton.onClick = [this] { close(); };
            addAndMakeVisible (closeButton);
        }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colours::black.withAlpha (0.78f));
            auto p = panelBounds();
            g.setColour (juce::Colour (0xff14161a));
            g.fillRoundedRectangle (p.toFloat(), 12.0f);
            g.setColour (goldColour);
            g.drawRoundedRectangle (p.toFloat().reduced (0.5f), 12.0f, 2.0f);
            g.setColour (textColour);
            g.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold)));
            g.drawText ("PRESETS", p.getX() + 18, p.getY() + 12, 200, 26, juce::Justification::centredLeft);
            g.setColour (dimColour);
            g.setFont (juce::Font (juce::FontOptions (13.0f)));
            g.drawText ("Pick one. It locks onto your marked word.", p.getX() + 18, p.getY() + 40,
                        p.getWidth() - 150, 16, juce::Justification::centredLeft);
            auto cols = columnsArea();
            g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
            g.setColour (redColour);
            g.drawText ("VOCAL", cols.first.getX(), cols.first.getY() - 20, cols.first.getWidth(), 16,
                        juce::Justification::centredLeft);
            g.setColour (goldColour);
            g.drawText ("BEAT", cols.second.getX(), cols.second.getY() - 20, cols.second.getWidth(), 16,
                        juce::Justification::centredLeft);
        }
        void resized() override
        {
            auto p = panelBounds();
            closeButton.setBounds (p.getRight() - 108, p.getY() + 14, 90, 30);
            auto cols = columnsArea();
            const int gap = 6, rowH = (cols.first.getHeight() - gap * 9) / 10;
            for (int i = 0; i < 20; ++i)
            {
                auto col = i < 10 ? cols.first : cols.second;
                buttons[i]->setBounds (col.getX(), col.getY() + (i % 10) * (rowH + gap), col.getWidth(), rowH);
            }
        }
    private:
        static void style (juce::TextButton& b, juce::Colour bg, juce::Colour fg)
        {
            b.setColour (juce::TextButton::buttonColourId, bg);
            b.setColour (juce::TextButton::buttonOnColourId, goldColour);
            b.setColour (juce::TextButton::textColourOffId, fg);
            b.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff14161a));
        }
        juce::Rectangle<int> panelBounds() const
        { return getLocalBounds().reduced (juce::jmax (18, getWidth() / 12), juce::jmax (12, getHeight() / 14)); }
        std::pair<juce::Rectangle<int>, juce::Rectangle<int>> columnsArea() const
        {
            auto area = panelBounds().reduced (18, 12).withTrimmedTop (76);
            const int gap = 14, colW = (area.getWidth() - gap) / 2;
            return { area.withWidth (colW), area.withX (area.getX() + colW + gap).withWidth (colW) };
        }
        GuttaSlicerAudioProcessor& processor;
        std::function<void (int)> pick; std::function<void()> close;
        juce::OwnedArray<juce::TextButton> buttons;
        juce::TextButton closeButton;
    };
} // namespace

GuttaSlicerAudioProcessorEditor::GuttaSlicerAudioProcessorEditor (GuttaSlicerAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setOpaque (true);
    poster = juce::ImageCache::getFromMemory (ApprovedFace::jpg, ApprovedFace::jpgSize);
    setResizable (true, true);
    setResizeLimits (900, 428, 1400, 666);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio (DW / DH);
    setSize (1144, 544); // approved design at half size, same shape
    presetOverlay = std::make_unique<PresetOverlay> (processor,
        [this] (int i) { processor.applyPresetToMarkedWord (i); showPresetDrawer (false); },
        [this] { showPresetDrawer (false); });
    addChildComponent (*presetOverlay);
    resized();
    refreshState();
    wasShowing = isShowing();
    if (wasShowing) startTimerHz (30);
}
GuttaSlicerAudioProcessorEditor::~GuttaSlicerAudioProcessorEditor() { stopTimer(); }

void GuttaSlicerAudioProcessorEditor::handleShowingChanged (bool showing)
{
    if (showing)
    {
        wasShowing = true; lastSignature.clear();
        startTimerHz (30); refreshState(); requestRepaint();
    }
    else
    {
        wasShowing = false; stopTimer();
        if (presetOverlay != nullptr) presetOverlay->setVisible (false);
    }
}
void GuttaSlicerAudioProcessorEditor::visibilityChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void GuttaSlicerAudioProcessorEditor::parentHierarchyChanged()
{ if (! showingForTest) handleShowingChanged (isShowing()); }
void GuttaSlicerAudioProcessorEditor::setEditorShowingForTest (bool s)
{ showingForTest = s; handleShowingChanged (s); }
void GuttaSlicerAudioProcessorEditor::showPresetDrawer (bool show)
{
    presetOverlay->setBounds (getLocalBounds());
    presetOverlay->setVisible (show);
    if (show) presetOverlay->toFront (true);
}
void GuttaSlicerAudioProcessorEditor::resized()
{
    if (presetOverlay != nullptr) presetOverlay->setBounds (getLocalBounds());
}

juce::Rectangle<float> GuttaSlicerAudioProcessorEditor::regionRect (int region) const
{
    auto r = designRect (region);
    const float sx = (float) getWidth() / DW, sy = (float) getHeight() / DH;
    return { r.getX() * sx, r.getY() * sy, r.getWidth() * sx, r.getHeight() * sy };
}
int GuttaSlicerAudioProcessorEditor::regionAt (juce::Point<int> pos) const
{
    const int regions[] = { 0, 1, 2, 3, 4, 5, 6, 40,
                            10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
                            30, 31, 32, 33, 34 };
    for (int r : regions)
        if (regionRect (r).contains (pos.toFloat())) return r;
    return -1;
}

void GuttaSlicerAudioProcessorEditor::mouseMove (const juce::MouseEvent& e)
{
    const int r = regionAt (e.getPosition());
    setMouseCursor (r >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    if (r != hoverRegion) { hoverRegion = r; requestRepaint(); }
}
void GuttaSlicerAudioProcessorEditor::mouseExit (const juce::MouseEvent&)
{ if (hoverRegion != -1) { hoverRegion = -1; requestRepaint(); } }

void GuttaSlicerAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    const int r = regionAt (e.getPosition());
    pressedRegion = r;
    if (r >= 10 && r < 26)
    {
        dragCell = r - 10;
        if (dragCell < processor.rememberedCount()) processor.selectRemembered (dragCell);
        else
        {
            const double dur = processor.timelineDurationSeconds();
            if (dur > 0.0)
                processor.selectWordAtSongTime (processor.timelineStartSeconds() + dur * dragCell / 16.0,
                                                dur / 16.0 * 1000.0, false);
        }
    }
    requestRepaint();
}
void GuttaSlicerAudioProcessorEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragCell < 0 || dragCell < processor.rememberedCount()) return;
    const int r = regionAt (e.getPosition());
    if (r < 10 || r >= 26) return;
    const int c = r - 10;
    const double dur = processor.timelineDurationSeconds();
    if (dur <= 0.0) return;
    const int a = juce::jmin (dragCell, c), b = juce::jmax (dragCell, c);
    processor.selectWordAtSongTime (processor.timelineStartSeconds() + dur * a / 16.0,
                                    (b - a + 1) * dur / 16.0 * 1000.0, false);
    requestRepaint();
}
void GuttaSlicerAudioProcessorEditor::mouseUp (const juce::MouseEvent& e)
{
    const int r = regionAt (e.getPosition());
    if (dragCell >= 0 && dragCell >= processor.rememberedCount())
        processor.commitWordSelection();
    else if (r == pressedRegion)
    {
        switch (r)
        {
            case 0: showPresetDrawer (true); break;
            case 1: processor.setListenB (! processor.listeningB()); break;
            case 2: processor.startLearn(); break;
            case 3: processor.zeroAll(); break;
            case 4: processor.setListenB (false); break;
            case 5: processor.setListenB (true); break;
            case 6: processor.undoLastChop(); break;
            case 40: processor.applySuggestion(); break;
            default:
                if (r >= 30 && r < 35) processor.applyMoveToMarkedWord (r - 30);
                break;
        }
    }
    dragCell = -1; pressedRegion = -1;
    lastSignature.clear(); refreshState(); requestRepaint();
}

void GuttaSlicerAudioProcessorEditor::paint (juce::Graphics& g)
{
    if (! wasShowing) return;              // never paint a hidden face
    g.fillAll (juce::Colour (0xff17181c));  // clean surface first
    if (poster.isValid())
        g.drawImage (poster, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit);
    const float s = (float) getWidth() / DW; // design px -> editor px
    auto R = [s] (float x, float y, float w, float h)
    { return juce::Rectangle<float> (x * s, y * s, w * s, h * s); };
    auto font = [s] (float px, bool bold = true)
    { return juce::Font (juce::FontOptions (px * s, bold ? juce::Font::bold : juce::Font::plain)); };
    // Live-truth patch: cover ONLY the design's fake value, same bg.
    auto patch = [&g] (juce::Rectangle<float> r, juce::Colour top, juce::Colour bottom, float rad)
    {
        juce::ColourGradient grad (top, r.getX(), r.getY(), bottom, r.getX(), r.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, rad);
    };
    const juce::Colour hdrTop { 0xff2d3036 }, hdrBot { 0xff24282e };
    const juce::Colour barTop { 0xff232429 }, barBot { 0xff1c1d22 };

    // Centre read: BPM from audio only, key honest, genre if brother read it
    patch (R (800, 36, 690, 48), hdrTop, hdrBot, 6.0f * s);
    const double bpm = processor.bpm();
    juce::String centre = processor.learnState() == 1
        ? "LEARNING  " + juce::String (juce::roundToInt (processor.learnProgress() * 100.0)) + "%  -  PLAY THE SONG"
        : (bpm > 0.0 ? juce::String (bpm, 1) + " BPM" : "-- BPM") + "  -  KEY UNSURE"
          + (processor.handshakeGenre().isNotEmpty() ? "  -  " + processor.handshakeGenre() : juce::String());
    g.setColour (dimColour); g.setFont (font (27.0f));
    g.drawText (centre, R (800, 36, 690, 48).toNearestInt(), juce::Justification::centred);

    // WORDS count (design's 16 -> live count)
    patch (R (128, 150, 42, 36), juce::Colour (0xff2f2e33), juce::Colour (0xff26262b), 4.0f * s);
    g.setColour (goldColour); g.setFont (font (30.0f));
    g.drawText (juce::String (processor.rememberedCount()), R (128, 150, 42, 36).toNearestInt(),
                juce::Justification::centred);

    // LEARN state over the design's LEARN button
    const int state = processor.learnState();
    if (state != 0)
    {
        auto r = regionRect (2);
        g.setColour ((state == 1 ? goldColour : greenColour).withAlpha (0.92f));
        g.fillRoundedRectangle (r, 10.0f * s);
        g.setColour (juce::Colour (0xff14161a)); g.setFont (font (25.0f));
        g.drawText (state == 1 ? "LEARNING" : "LEARNED", r.toNearestInt(), juce::Justification::centred);
    }
    // A/B: design shows A gold. Live: lit side gold, other side dimmed.
    const bool useB = processor.listeningB();
    {
        auto dim = useB ? regionRect (4) : regionRect (5);
        g.setColour (juce::Colours::black.withAlpha (0.68f));
        g.fillRoundedRectangle (dim, 10.0f * s);
        if (useB)
        {
            auto r = regionRect (5);
            g.setColour (goldColour.withAlpha (0.38f));
            g.fillRoundedRectangle (r, 10.0f * s);
            g.setColour (goldColour);
            g.drawRoundedRectangle (r.reduced (1.0f), 10.0f * s, 2.5f * s);
            g.setColour (juce::Colour (0xff14161a)); g.setFont (font (26.0f));
            g.drawText ("B", r.toNearestInt(), juce::Justification::centred);
            auto p = regionRect (1); // power lit = hearing B
            g.setColour (greenColour.withAlpha (0.35f));
            g.fillRoundedRectangle (p, 12.0f * s);
        }
    }

    // Word boxes: LIVE waveform lines from the captured song, drawn
    // inside the design's own boxes (v1.0.11: poster lines alone read
    // dead/blank to Gutta - his song's lines must show on LEARN/play).
    // No capture yet = plain LEARN + PLAY, never fake lines.
    const int count = processor.rememberedCount();
    const int marked = processor.markedIndex();
    const double dur = processor.timelineDurationSeconds();
    const double start = processor.timelineStartSeconds();
    for (int i = 0; i < 16; ++i)
    {
        auto r = regionRect (10 + i);
        const bool hasWord = i < count;
        const bool isMarked = hasWord && i == marked;
        const bool locked = hasWord && processor.rememberedMove (i) >= 0;
        // Live waveform area inside the box, under its label.
        {
            auto wave = juce::Rectangle<float> (r.getX() + 8.0f * s, r.getY() + 56.0f * s,
                                                r.getWidth() - 16.0f * s, r.getHeight() - 104.0f * s);
            patch (wave, juce::Colour (0xff1e2026), juce::Colour (0xff17181d), 6.0f * s);
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            for (int gl = 1; gl < 4; ++gl)
            {
                const float gy = wave.getY() + wave.getHeight() * (float) gl / 4.0f;
                g.drawLine (wave.getX(), gy, wave.getRight(), gy, 1.0f);
            }
            for (int gl = 1; gl < 6; ++gl)
            {
                const float gx = wave.getX() + wave.getWidth() * (float) gl / 6.0f;
                g.drawLine (gx, wave.getY(), gx, wave.getBottom(), 1.0f);
            }
            if (dur > 0.0)
            {
                const double span = dur / 16.0;
                const double tStart = hasWord
                    ? juce::jmax (start, processor.rememberedSongSeconds (i) - span * 0.25)
                    : start + span * i;
                const juce::Colour line = locked ? redColour
                                        : isMarked ? goldColour
                                        : juce::Colour (0xffd8dbe2);
                g.setColour (line.withAlpha (0.92f));
                const int cols = juce::jmax (24, (int) (wave.getWidth() / (3.0f * s)));
                const float colW = wave.getWidth() / (float) cols;
                for (int c = 0; c < cols; ++c)
                {
                    const double t = tStart + span * (c + 0.5) / cols;
                    const float peak = std::sqrt (juce::jlimit (0.0f, 1.0f,
                                                  processor.peakAtSongTime (t) * 0.8f));
                    const float h = juce::jmax (2.5f * s, peak * wave.getHeight() * 0.94f);
                    const float x = wave.getX() + colW * (c + 0.5f);
                    g.drawLine (x, wave.getCentreY() - h * 0.5f,
                                x, wave.getCentreY() + h * 0.5f, juce::jmax (1.2f, colW * 0.62f));
                }
                // Playhead inside its box while the song runs.
                const double ph = processor.playheadSeconds();
                if (ph >= tStart && ph <= tStart + span)
                {
                    const float x = wave.getX() + wave.getWidth()
                                  * (float) ((ph - tStart) / span);
                    g.setColour (goldColour);
                    g.drawLine (x, wave.getY(), x, wave.getBottom(), 2.0f * s);
                }
            }
            else
            {
                g.setColour (dimColour.withAlpha (0.35f));
                g.drawLine (wave.getX() + 8.0f * s, wave.getCentreY(),
                            wave.getRight() - 8.0f * s, wave.getCentreY(), 2.0f * s);
                g.setColour (dimColour); g.setFont (font (24.0f));
                g.drawText ("LEARN + PLAY", wave.toNearestInt(), juce::Justification::centred);
            }
        }
        if (locked || isMarked)
        {
            const juce::Colour c = locked ? redColour : goldColour;
            g.setColour (c.withAlpha (0.16f));
            g.fillRoundedRectangle (r, 12.0f * s);
            g.setColour (c);
            g.drawRoundedRectangle (r.reduced (1.5f * s), 12.0f * s, 3.5f * s);
            // lock, top-right of the box like the design
            auto lk = juce::Rectangle<float> (r.getRight() - 38.0f * s, r.getY() + 20.0f * s,
                                              20.0f * s, 17.0f * s);
            g.setColour (isMarked ? goldColour : redColour);
            g.fillRoundedRectangle (lk, 3.0f * s);
            g.drawEllipse (lk.withY (lk.getY() - 10.0f * s).withHeight (18.0f * s), 3.5f * s);
            g.setColour (juce::Colour (0xff14161a));
            g.fillEllipse (lk.getCentreX() - 3.0f * s, lk.getCentreY() - 3.0f * s, 6.0f * s, 6.0f * s);
        }
        // real time chip, bottom-left inside the box
        double t0 = -1.0;
        if (hasWord) t0 = processor.rememberedSongSeconds (i);
        else if (dur > 0.0) t0 = start + dur * i / 16.0;
        if (t0 >= 0.0)
        {
            auto chip = juce::Rectangle<float> (r.getX() + 10.0f * s, r.getBottom() - 38.0f * s,
                                                86.0f * s, 28.0f * s);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRoundedRectangle (chip, 6.0f * s);
            g.setColour (hasWord ? goldColour : dimColour); g.setFont (font (21.0f));
            g.drawText (fmtTime (t0), chip.toNearestInt(), juce::Justification::centred);
        }
    }

    // Move buttons: suggested = gold ring, locked-on-marked = red ring
    const int suggested = processor.suggestedMove();
    const int lockedMove = (marked >= 0 && marked < count) ? processor.rememberedMove (marked) : -1;
    for (int i = 0; i < 5; ++i)
    {
        auto r = regionRect (30 + i);
        if (i == suggested && i != lockedMove)
        {
            g.setColour (goldColour.withAlpha (0.10f));
            g.fillRoundedRectangle (r, 14.0f * s);
            g.setColour (goldColour);
            g.drawRoundedRectangle (r.reduced (1.5f * s), 14.0f * s, 3.0f * s);
        }
        if (i == lockedMove)
        {
            g.setColour (redColour);
            g.drawRoundedRectangle (r.reduced (1.5f * s), 14.0f * s, 3.5f * s);
        }
    }

    // Producer suggestion: live line over the design's fake line
    patch (R (116, 942, 900, 68), barTop, barBot, 6.0f * s);
    g.setColour (goldColour); g.setFont (font (24.0f));
    g.drawText ("PRODUCER SUGGESTION", R (128, 944, 500, 30).toNearestInt(),
                juce::Justification::centredLeft);
    juce::String line = processor.suggestionText();
    if (line.isEmpty()) line = processor.producerLine();
    if (line.isEmpty())
        line = dur <= 0.0 ? "Press LEARN, then play the whole song once from the top."
                          : "Drag across a word box, then push a preset. It fires every play.";
    g.setColour (textColour); g.setFont (font (26.0f, false));
    g.drawFittedText (line, R (128, 976, 880, 36).toNearestInt(),
                      juce::Justification::centredLeft, 1, 0.75f);
    // USE IT pill where the design's TRY IT ON chips sit
    {
        auto r = regionRect (40);
        patch (R (1318, 944, 252, 70), barTop, barBot, 6.0f * s);
        const bool canUse = suggested >= 0;
        g.setColour (canUse ? goldColour : juce::Colour (0xff3a3d44));
        g.fillRoundedRectangle (r, 10.0f * s);
        g.setColour (canUse ? juce::Colour (0xff14161a) : dimColour); g.setFont (font (25.0f));
        g.drawText ("USE IT", r.toNearestInt(), juce::Justification::centred);
    }

    // Selected / mode / out values
    patch (R (1644, 976, 140, 34), barTop, barBot, 4.0f * s);
    g.setColour (textColour); g.setFont (font (27.0f));
    g.drawText (juce::String (count) + " WORDS", R (1648, 976, 150, 34).toNearestInt(),
                juce::Justification::centredLeft);
    patch (R (1792, 976, 180, 34), barTop, barBot, 4.0f * s);
    g.setColour (textColour);
    g.drawText (lockedMove >= 0 ? "LOCKED" : "MARK + PUSH", R (1796, 976, 190, 34).toNearestInt(),
                juce::Justification::centredLeft);
    patch (R (2060, 964, 166, 28), barTop, barBot, 4.0f * s);
    {
        auto bar = R (2065, 970, 156, 15);
        g.setColour (juce::Colour (0xff2a2c31));
        g.fillRoundedRectangle (bar, 4.0f * s);
        const float db = processor.outLevelDb();
        const float frac = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        if (frac > 0.0f)
        {
            g.setColour (db > -3.0f ? redColour : goldColour);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 4.0f * s);
        }
    }
    // Version truth over the design's v2.0
    patch (R (1264, 1054, 104, 28), juce::Colour (0xff17181c), juce::Colour (0xff17181c), 3.0f * s);
    g.setColour (dimColour); g.setFont (font (22.0f, false));
    g.drawText ("v1.0.11", R (1268, 1054, 104, 28).toNearestInt(), juce::Justification::centredLeft);

    // Hover / press feedback, subtle, over the design's own control
    const int active = pressedRegion >= 0 ? pressedRegion : hoverRegion;
    if (active >= 0)
    {
        auto r = regionRect (active);
        g.setColour (juce::Colours::white.withAlpha (pressedRegion >= 0 ? 0.14f : 0.07f));
        g.fillRoundedRectangle (r, 12.0f * s);
    }
}

void GuttaSlicerAudioProcessorEditor::timerCallback()
{
    ++timerTicks;
    if (! isShowing() && ! showingForTest) { handleShowingChanged (false); return; }
    refreshState();
}
void GuttaSlicerAudioProcessorEditor::refreshState()
{
    const juce::String sig = juce::String (processor.learnState()) + "|"
        + juce::String (processor.bpm(), 1) + "|"
        + juce::String (processor.rememberedCount()) + "|"
        + juce::String (processor.markedIndex()) + "|"
        + juce::String (processor.suggestedMove()) + "|"
        + juce::String ((int) processor.listeningB()) + "|"
        + processor.suggestionText() + "|" + processor.handshakeGenre() + "|"
        + juce::String (juce::roundToInt (processor.learnProgress() * 20.0)) + "|"
        + juce::String (juce::roundToInt (processor.outLevelDb() * 2.0f)) + "|"
        + juce::String (juce::roundToInt (processor.timelineEndSeconds() * 10.0)) + "|"
        + juce::String (juce::roundToInt (processor.playheadSeconds() * 10.0));
    if (sig != lastSignature) { lastSignature = sig; requestRepaint(); }
}
