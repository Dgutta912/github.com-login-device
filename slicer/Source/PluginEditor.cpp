#include "PluginEditor.h"
#include "ApprovedFace.h"
// GUTTA SLICER v1.0.13 - ACTUAL DESIGN ONLY. The approved picture is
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

    // 24-preset box drawer (?), incl SCREW/SPIN. Click = pops into word box.
    class PresetOverlay final : public juce::Component
    {
    public:
        PresetOverlay (GuttaSlicerAudioProcessor& p, std::function<void (int)> onPick,
                       std::function<void()> onClose)
            : processor (p), pick (std::move (onPick)), close (std::move (onClose))
        {
            for (int i = 0; i < GuttaSlicerAudioProcessor::presetCount; ++i)
            {
                auto* b = buttons.add (new juce::TextButton());
                b->setButtonText ((i + 1 < 10 ? "0" : "") + juce::String (i + 1) + "  " + processor.presetName (i) + "  [" + processor.moveTag ((int) GuttaSlicerAudioProcessor::preset (i).move) + "]");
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
            g.drawText ("Pick one. It pops into your yellow word box and locks.", p.getX() + 18, p.getY() + 40,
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
            const int gap = 5, rowH = (cols.first.getHeight() - gap * 11) / 12;
            const int vocalIdx[12] = { 0,1,2,3,4,5,6,7,8,9,20,21 };
            const int beatIdx[12]  = { 10,11,12,13,14,15,16,17,18,19,22,23 };
            for (int row = 0; row < 12; ++row)
            {
                buttons[vocalIdx[row]]->setBounds (cols.first.getX(),
                    cols.first.getY() + row * (rowH + gap), cols.first.getWidth(), rowH);
                buttons[beatIdx[row]]->setBounds (cols.second.getX(),
                    cols.second.getY() + row * (rowH + gap), cols.second.getWidth(), rowH);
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
        [this] (int i) { processor.applyPresetToMarkedWord (i); popStartMs = juce::Time::currentTimeMillis(); popCell = processor.markedIndex(); showPresetDrawer (false); },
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
        const int capIdx = processor.captionWindowStart() + dragCell;
        if (capIdx < processor.captionCount())
            processor.pickCaptionWord (capIdx); // MOVE 1: pick -> yellow
        else if (dragCell < processor.rememberedCount())
            processor.selectRemembered (dragCell);
        else
        {
            // Play/mark without LEARN: manual slice of the captured song.
            const double dur = processor.timelineDurationSeconds();
            if (dur > 0.0)
            {
                stagedManual = true;
                processor.selectWordAtSongTime (processor.timelineStartSeconds() + dur * dragCell / 16.0,
                                                dur / 16.0 * 1000.0, false);
            }
        }
    }
    requestRepaint();
}
void GuttaSlicerAudioProcessorEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragCell < 0 || ! stagedManual) return;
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
    if (stagedManual)
    {
        processor.commitWordSelection();
        stagedManual = false;
    }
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
                if (r >= 30 && r < 35)
                {
                    processor.applyMoveToMarkedWord (r - 30); // MOVE 2: lock
                    popStartMs = juce::Time::currentTimeMillis();
                    popCell = processor.markedIndex();
                }
                break;
        }
    }
    dragCell = -1; pressedRegion = -1;
    lastSignature.clear(); refreshState(); requestRepaint();
}

void GuttaSlicerAudioProcessorEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int r = regionAt (e.getPosition());
    if (r >= 10 && r < 26)
    {
        const int capIdx = processor.captionWindowStart() + (r - 10);
        int idx = capIdx < processor.captionCount()
                ? processor.captionRememberedIndex (capIdx) : (r - 10);
        if (idx >= 0) processor.unlockRemembered (idx); // MOVE 3: unlock
        lastSignature.clear(); refreshState(); requestRepaint();
    }
}
void GuttaSlicerAudioProcessorEditor::paint (juce::Graphics& g)
{
    if (! wasShowing) return;              // never paint a hidden face
    g.fillAll (juce::Colour (0xff17181c));  // clean surface first, no paint-over
    if (poster.isValid())
        g.drawImage (poster, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit);
    const float s = (float) getWidth() / DW;
    auto R = [s] (float x, float y, float w, float h)
    { return juce::Rectangle<float> (x * s, y * s, w * s, h * s); };
    auto font = [s] (float px, bool bold = true)
    { return juce::Font (juce::FontOptions (px * s, bold ? juce::Font::bold : juce::Font::plain)); };
    auto patch = [&g] (juce::Rectangle<float> r, juce::Colour top, juce::Colour bottom, float rad)
    {
        juce::ColourGradient grad (top, r.getX(), r.getY(), bottom, r.getX(), r.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, rad);
    };
    const juce::Colour hdrTop { 0xff2d3036 }, hdrBot { 0xff24282e };
    const juce::Colour barTop { 0xff232429 }, barBot { 0xff1c1d22 };
    const juce::Colour yellowColour { 0xffffd21f };
    const juce::Colour darkInk { 0xff14161a };

    // Centre read, lined inside its gray header box: BPM + locked key.
    // Never "KEY UNSURE": closest key locks, honesty in producer line.
    patch (R (800, 36, 690, 48), hdrTop, hdrBot, 6.0f * s);
    const double bpm = processor.bpm();
    juce::String centre = processor.learnState() == 1
        ? "LEARNING SLOW  " + juce::String (juce::roundToInt (processor.learnProgress() * 100.0)) + "%  -  PLAY THE SONG"
        : (bpm > 0.0 ? juce::String (juce::roundToInt (bpm)) + " BPM" : "-- BPM")
          + "  -  " + (processor.keyLocked() ? processor.keyText() : juce::String ("KEY --"))
          + (processor.handshakeGenre().isNotEmpty() ? "  -  " + processor.handshakeGenre() : juce::String());
    g.setColour (textColour); g.setFont (font (27.0f));
    g.drawText (centre, R (800, 36, 690, 48).toNearestInt(), juce::Justification::centred);

    // WORDS = caption words read (live), inside its little gray box.
    patch (R (130, 144, 52, 46), juce::Colour (0xff2f2e33), juce::Colour (0xff26262b), 4.0f * s);
    g.setColour (yellowColour); g.setFont (font (28.0f));
    g.drawText (juce::String (processor.captionCount() > 0 ? processor.captionCount()
                                                            : processor.rememberedCount()),
                R (130, 144, 52, 46).toNearestInt(), juce::Justification::centred);
    // The 3 moves, letters lined down inside the gray instruction box.
    patch (R (196, 144, 760, 46), juce::Colour (0xff2f2e33), juce::Colour (0xff26262b), 4.0f * s);
    g.setColour (textColour); g.setFont (font (24.0f));
    g.drawFittedText ("1 PICK WORD = YELLOW   2 PUSH PRESET = LOCK   3 DOUBLE-CLICK = UNLOCK",
                      R (206, 144, 740, 46).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);

    // LEARN + A/B: ONE colour family (gold), every fill/letter lined
    // exactly inside its own square. No green/orange multi-glow.
    const int state = processor.learnState();
    if (state != 0)
    {
        auto r = regionRect (2).reduced (2.0f * s);
        if (state == 2) { g.setColour (goldColour); g.fillRoundedRectangle (r, 9.0f * s); }
        else { patch (r, barTop, barBot, 9.0f * s);
               g.setColour (goldColour); g.drawRoundedRectangle (r, 9.0f * s, 2.5f * s); }
        g.setColour (state == 2 ? darkInk : goldColour); g.setFont (font (24.0f));
        g.drawText (state == 1 ? "LEARNING" : "LEARNED", r.toNearestInt(), juce::Justification::centred);
    }
    const bool useB = processor.listeningB();
    patch (R (1942, 138, 146, 68), barTop, barBot, 10.0f * s); // cover poster A-B pill arcs
    for (int side = 0; side < 2; ++side)
    {
        auto r = regionRect (4 + side).reduced (2.0f * s);
        const bool lit = (side == 1) == useB;
        if (lit) { g.setColour (goldColour); g.fillRoundedRectangle (r, 9.0f * s); }
        else patch (r, barTop, barBot, 9.0f * s);
        g.setColour (lit ? darkInk : dimColour); g.setFont (font (26.0f));
        g.drawText (side == 0 ? "A" : "B", r.toNearestInt(), juce::Justification::centred);
    }
    if (useB) // power: gold ring inside its square only, no glow wash
    {
        auto p = regionRect (1).reduced (3.0f * s);
        g.setColour (goldColour);
        g.drawRoundedRectangle (p, 10.0f * s, 2.5f * s);
    }

    // Caption word boxes: real caption timing + live lines inside the
    // design squares. Poster fake words are covered by the live header
    // strip inside each box - never shown as if they were the song.
    const int count = processor.rememberedCount();
    const int marked = processor.markedIndex();
    const int capCount = processor.captionCount();
    const int winStart = processor.captionWindowStart();
    const double dur = processor.timelineDurationSeconds();
    const double start = processor.timelineStartSeconds();
    for (int i = 0; i < 16; ++i)
    {
        auto r = regionRect (10 + i);
        // Clean box first: poster fake locks/lines never show.
        patch (r.withWidth (r.getWidth() + 6.0f * s).withHeight (r.getHeight() + 10.0f * s), juce::Colour (0xff20232a), juce::Colour (0xff191b20), 12.0f * s);
        g.setColour (juce::Colour (0xff3a3f47));
        g.drawRoundedRectangle (r.reduced (1.0f * s), 12.0f * s, 1.5f * s);
        const int capIdx = winStart + i;
        const bool hasCap = capIdx < capCount;
        const int remIdx = hasCap ? processor.captionRememberedIndex (capIdx)
                                  : (i < count ? i : -1);
        const bool isMarked = remIdx >= 0 && remIdx == marked;
        const int move = remIdx >= 0 ? processor.rememberedMove (remIdx) : -1;
        const bool locked = move >= 0;
        // Header strip inside the box (gray, letters lined in it).
        auto hdr = juce::Rectangle<float> (r.getX() + 6.0f * s, r.getY() + 6.0f * s,
                                           r.getWidth() - 12.0f * s, 42.0f * s);
        patch (hdr, juce::Colour (0xff262a31), juce::Colour (0xff1d2026), 6.0f * s);
        g.setColour (locked ? redColour : isMarked ? yellowColour : dimColour);
        // Real word text (UTF-8, any language) shrinks to fit its box;
        // a long word never spills over the LOCKED tag.
        const auto wordText = hasCap ? processor.captionLabel (capIdx)
                           : (remIdx >= 0 ? "WORD " + juce::String (i + 1).paddedLeft ('0', 2)
                                          : juce::String ("- - -"));
        auto wordRect = hdr.reduced (10.0f * s, 0);
        if (locked)
            wordRect.setWidth (juce::jmax (40.0f * s, wordRect.getWidth() - 92.0f * s));
        float wordPx = 22.0f;
        auto wordWidth = [&] (float px)
        {
            juce::GlyphArrangement glyphs;
            glyphs.addLineOfText (font (px), wordText, 0.0f, 0.0f);
            return glyphs.getBoundingBox (0, -1, true).getWidth();
        };
        while (wordPx > 11.0f && wordWidth (wordPx) > wordRect.getWidth())
            wordPx -= 1.0f;
        g.setFont (font (wordPx));
        g.drawFittedText (wordText, wordRect.toNearestInt(),
                          juce::Justification::centredLeft, 1, 0.55f);
        if (locked)
        {
            g.setColour (redColour); g.setFont (font (20.0f));
            g.drawText ("LOCKED", hdr.reduced (10.0f * s, 0).toNearestInt(),
                        juce::Justification::centredRight);
        }
        // Live waveform inside the box, under the header.
        auto wave = juce::Rectangle<float> (r.getX() + 8.0f * s, r.getY() + 56.0f * s,
                                            r.getWidth() - 16.0f * s, r.getHeight() - 104.0f * s);
        patch (wave, juce::Colour (0xff1e2026), juce::Colour (0xff17181d), 6.0f * s);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        for (int gl = 1; gl < 4; ++gl)
        {
            const float gy = wave.getY() + wave.getHeight() * (float) gl / 4.0f;
            g.drawLine (wave.getX(), gy, wave.getRight(), gy, 1.0f);
        }
        double t0 = -1.0, span = 0.0;
        if (hasCap) { t0 = processor.captionSongSeconds (capIdx);
                      span = juce::jmax (0.15, processor.captionLengthMs (capIdx) / 1000.0); }
        else if (remIdx >= 0) { t0 = processor.rememberedSongSeconds (remIdx);
                      span = juce::jmax (0.15, processor.rememberedLengthMs (remIdx) / 1000.0); }
        else if (dur > 0.0 && capCount == 0) { span = dur / 16.0; t0 = start + span * i; }
        if (dur > 0.0 && t0 >= 0.0)
        {
            const juce::Colour line = locked ? redColour
                                    : isMarked ? yellowColour
                                    : juce::Colour (0xffd8dbe2);
            g.setColour (line.withAlpha (0.92f));
            const int cols = juce::jmax (24, (int) (wave.getWidth() / (3.0f * s)));
            const float colW = wave.getWidth() / (float) cols;
            for (int c = 0; c < cols; ++c)
            {
                const double t = t0 + span * (c + 0.5) / cols;
                const float peak = std::sqrt (juce::jlimit (0.0f, 1.0f,
                                              processor.peakAtSongTime (t) * 0.8f));
                const float h = juce::jmax (2.5f * s, peak * wave.getHeight() * 0.94f);
                const float x = wave.getX() + colW * (c + 0.5f);
                g.drawLine (x, wave.getCentreY() - h * 0.5f,
                            x, wave.getCentreY() + h * 0.5f, juce::jmax (1.2f, colW * 0.62f));
            }
            const double ph = processor.playheadSeconds();
            if (ph >= t0 && ph <= t0 + span)
            {
                const float x = wave.getX() + wave.getWidth() * (float) ((ph - t0) / span);
                g.setColour (yellowColour);
                g.drawLine (x, wave.getY(), x, wave.getBottom(), 2.0f * s);
            }
        }
        else
        {
            g.setColour (dimColour); g.setFont (font (22.0f));
            g.drawText (capCount > 0 ? "" : "LEARN + PLAY", wave.toNearestInt(), juce::Justification::centred);
        }
        // Rings lined INSIDE the square: locked red, picked yellow.
        if (locked || isMarked)
        {
            auto ring = r.reduced (3.0f * s);
            g.setColour ((locked ? redColour : yellowColour).withAlpha (0.13f));
            g.fillRoundedRectangle (ring, 11.0f * s);
            g.setColour (locked ? redColour : yellowColour);
            g.drawRoundedRectangle (ring, 11.0f * s, 3.0f * s);
            if (locked && isMarked)
            {
                g.setColour (yellowColour);
                g.drawRoundedRectangle (ring.reduced (5.0f * s), 9.0f * s, 2.0f * s);
            }
        }
        // Bottom chips on ONE baseline inside the box: time left,
        // preset tag right (REV / RR^ / CHOP / UNDR / SCRW / SPIN),
        // popping in when the preset is clicked.
        const float chipY = r.getBottom() - 38.0f * s;
        if (t0 >= 0.0)
        {
            auto chip = juce::Rectangle<float> (r.getX() + 10.0f * s, chipY, 86.0f * s, 28.0f * s);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRoundedRectangle (chip, 6.0f * s);
            g.setColour (hasCap || remIdx >= 0 ? yellowColour : dimColour); g.setFont (font (21.0f));
            g.drawText (fmtTime (t0), chip.toNearestInt(), juce::Justification::centred);
        }
        if (locked)
        {
            float pop = 1.0f;
            const auto age = juce::Time::currentTimeMillis() - popStartMs;
            if (remIdx == popCell && age >= 0 && age < 220)
                pop = 1.0f + 0.30f * (1.0f - (float) age / 220.0f);
            auto tag = juce::Rectangle<float> (r.getRight() - 104.0f * s, chipY, 94.0f * s, 28.0f * s);
            tag = tag.withSizeKeepingCentre (tag.getWidth() * pop, tag.getHeight() * pop);
            g.setColour (redColour);
            g.fillRoundedRectangle (tag, 6.0f * s);
            g.setColour (juce::Colours::white); g.setFont (font (21.0f * pop));
            g.drawText (processor.moveTag (move), tag.toNearestInt(), juce::Justification::centred);
        }
    }

    // Preset box row (present, working): suggested gold ring, locked
    // red ring - both inset inside the button square, CHOP red lined
    // with its box, not too big.
    const int suggested = processor.suggestedMove();
    const int lockedMove = (marked >= 0 && marked < count) ? processor.rememberedMove (marked) : -1;
    for (int i = 0; i < 5; ++i)
    {
        auto r = regionRect (30 + i).reduced (4.0f * s);
        if (i == suggested && i != lockedMove)
        {
            g.setColour (goldColour.withAlpha (0.10f));
            g.fillRoundedRectangle (r, 12.0f * s);
            g.setColour (goldColour);
            g.drawRoundedRectangle (r, 12.0f * s, 3.0f * s);
        }
        if (i == lockedMove)
        {
            g.setColour (redColour);
            g.drawRoundedRectangle (r, 12.0f * s, 3.0f * s);
        }
    }

    // Producer in the room: suggestion + WHY, letters inside gray box.
    patch (R (116, 942, 900, 68), barTop, barBot, 6.0f * s);
    g.setColour (goldColour); g.setFont (font (22.0f));
    g.drawText ("PRODUCER", R (128, 944, 300, 28).toNearestInt(), juce::Justification::centredLeft);
    juce::String line = processor.suggestionText();
    if (processor.suggestedMove() >= 0 && marked >= 0 && processor.suggestionWhy().isNotEmpty())
        line += " " + processor.suggestionWhy(); // producer in the room: what + why
    if (processor.suggestedMove() < 0 || marked < 0
        || processor.captionReading() || processor.captionModelMissing())
        line = processor.producerLine();
    if (processor.keyLocked() && processor.keyWasUnsure())
        line += " Key locked closest: " + processor.keyText() + " - your ear is boss.";
    g.setColour (textColour); g.setFont (font (24.0f, false));
    g.drawFittedText (line, R (128, 972, 880, 30).toNearestInt(),
                      juce::Justification::centredLeft, 1, 0.65f);
    {
        auto r = regionRect (40);
        patch (R (1318, 944, 252, 70), barTop, barBot, 6.0f * s);
        // USE IT only lights when tapping it will lock the Smart Ear
        // suggestion on the picked, still-unlocked word - and it says
        // which move. Locked/no pick = dim, tap does nothing (never
        // silently changes a lock the user already made).
        const bool canUse = suggested >= 0 && marked >= 0 && lockedMove < 0;
        g.setColour (canUse ? goldColour : juce::Colour (0xff3a3d44));
        g.fillRoundedRectangle (r.reduced (2.0f * s), 10.0f * s);
        g.setColour (canUse ? darkInk : dimColour); g.setFont (font (25.0f));
        g.drawFittedText (canUse ? "USE IT: " + processor.moveTag (suggested)
                                 : juce::String ("USE IT"),
                          r.toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }
    // Selected / mode / out, lined in their gray boxes.
    patch (R (1644, 976, 140, 34), barTop, barBot, 4.0f * s);
    g.setColour (textColour); g.setFont (font (25.0f));
    g.drawText (juce::String (processor.lockedCount()) + " LOCKED",
                R (1648, 976, 140, 34).toNearestInt(), juce::Justification::centredLeft);
    patch (R (1792, 976, 180, 34), barTop, barBot, 4.0f * s);
    g.setColour (textColour);
    g.drawFittedText (lockedMove >= 0 ? processor.moveTag (lockedMove) + " LOCKED"
                                      : (marked >= 0 ? "PUSH PRESET" : "PICK WORD"),
                      R (1796, 976, 180, 34).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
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
    patch (R (1264, 1054, 104, 28), juce::Colour (0xff17181c), juce::Colour (0xff17181c), 3.0f * s);
    g.setColour (dimColour); g.setFont (font (22.0f, false));
    g.drawText ("v1.0.13", R (1268, 1054, 104, 28).toNearestInt(), juce::Justification::centredLeft);

    const int active = pressedRegion >= 0 ? pressedRegion : hoverRegion;
    if (active >= 0)
    {
        auto r = regionRect (active).reduced (2.0f * s);
        g.setColour (juce::Colours::white.withAlpha (pressedRegion >= 0 ? 0.12f : 0.06f));
        g.fillRoundedRectangle (r, 11.0f * s);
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
        + juce::String (juce::roundToInt (processor.playheadSeconds() * 10.0)) + "|"
        + juce::String (processor.captionCount()) + "|"
        + juce::String (processor.captionWindowStart()) + "|"
        + processor.captionSource() + processor.captionLanguage() + "|"
        + juce::String (juce::roundToInt (processor.captionReadProgress() * 100.0)) + "|"
        + juce::String ((int) processor.captionReading()) + "|"
        + (processor.captionCount() > processor.captionWindowStart()
               ? processor.captionLabel (processor.captionWindowStart()) : juce::String()) + "|"
        + juce::String (processor.lockedCount()) + "|" + processor.keyText() + "|"
        + juce::String (processor.markedIndex() >= 0
                        ? processor.rememberedMove (processor.markedIndex()) : -1) + "|"
        + juce::String ((int) std::min<long long> (999LL,
                        (long long) (juce::Time::currentTimeMillis() - popStartMs)));
    if (sig != lastSignature) { lastSignature = sig; requestRepaint(); }
}
