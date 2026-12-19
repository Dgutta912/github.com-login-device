#include "PluginEditor.h"

//==============================================================================
// GUTTA SLICER v1.0.7 — simple editor, written fresh from spec.
// v1.0.7: same face; waveform strip always legible (big empty-state
// instruction, live peaks, locked word boxes), BPM from audio only
// (-- BPM until LEARN reads it), fresh/ZERO = A lit red.
// CPU: change-only repaint, cached waveform/word-grid images, opaque.
// Same face, same pixels, same DSP/presets/word-lock.
// Kitchen set paint: gray-black body, #14161A panels, red / gold. NO knobs.
//   1 MARK WORD   2 PUSH PRESET
//==============================================================================

namespace
{
    const juce::Colour bodyColour   { 0xff23262c };  // gray-black body
    const juce::Colour panelColour  { 0xff14161a };  // #14161A panels
    const juce::Colour panelEdge    { 0xff343943 };
    const juce::Colour redColour    { 0xffd7263d };
    const juce::Colour goldColour   { 0xfff2b134 };
    const juce::Colour textColour   { 0xfff4f1ea };
    const juce::Colour dimColour    { 0xff9aa1ad };
    const juce::Colour greenColour  { 0xff37c978 };

    juce::String formatTime (double seconds)
    {
        if (seconds < 0.0)
            seconds = 0.0;
        const int minutes = (int) (seconds / 60.0);
        const double rest = seconds - minutes * 60.0;
        return juce::String (minutes) + ":" + juce::String (rest, 1).paddedLeft ('0', 4);
    }

    void styleButton (juce::TextButton& b, juce::Colour bg, juce::Colour fg)
    {
        b.setClickingTogglesState (false);   // momentary: never locks / toggles
        b.setColour (juce::TextButton::buttonColourId, bg);
        b.setColour (juce::TextButton::buttonOnColourId, goldColour); // press highlight
        b.setColour (juce::TextButton::textColourOffId, fg);
        b.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff14161a));
    }

    void styleLabel (juce::Label& l, float size, juce::Colour colour,
                     juce::Justification just = juce::Justification::centredLeft,
                     bool bold = false)
    {
        l.setFont (juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain)));
        l.setColour (juce::Label::textColourId, colour);
        l.setJustificationType (just);
        l.setInterceptsMouseClicks (false, false);
    }

    void drawPanel (juce::Graphics& g, juce::Rectangle<int> r)
    {
        g.setColour (panelColour);
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (panelEdge);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.0f);
    }

    //==========================================================================
    // Whole-song waveform strip. Drag on it to mark a word.
    class WaveformStrip final : public juce::Component, public SlicerPollable
    {
    public:
        explicit WaveformStrip (GuttaSlicerAudioProcessor& p) : processor (p)
        {
            setOpaque (true);
            setMouseCursor (juce::MouseCursor::CrosshairCursor);
        }

        // Change-only repaint: full strip only when the static picture
        // (timeline/words/drag/size) changed; otherwise just the old +
        // new playhead strips. Idle (playhead still) = zero repaints.
        void pollRepaint() override
        {
            const auto key = staticKey();
            bool full = false;
            if (key != cachedKey)
            {
                const bool onlyEndGrew = key.sameExceptEnd (cachedKey)
                                      && key.end > cachedKey.end;
                const auto now = juce::Time::getMillisecondCounter();
                if (onlyEndGrew && now - lastFullRepaintMs < 250)
                    pendingStatic = true; // capture still growing: 4 Hz max
                else
                {
                    repaint();
                    lastFullRepaintMs = now;
                    pendingStatic = false;
                    full = true;
                }
            }
            else if (pendingStatic
                     && juce::Time::getMillisecondCounter() - lastFullRepaintMs >= 250)
            {
                repaint();
                lastFullRepaintMs = juce::Time::getMillisecondCounter();
                pendingStatic = false;
                full = true;
            }

            const int x = playheadX();
            if (! full && x != lastPlayheadX)
            {
                auto wave = getLocalBounds().reduced (10, 8).withTrimmedTop (16);
                if (lastPlayheadX >= 0)
                    repaint (lastPlayheadX - 2, wave.getY(), 6, wave.getHeight());
                if (x >= 0)
                    repaint (x - 2, wave.getY(), 6, wave.getHeight());
            }
            lastPlayheadX = x;
        }

        void paint (juce::Graphics& g) override
        {
            const auto key = staticKey();
            // Rebuild the cached static picture on a full paint; a small
            // playhead-strip paint blits the cache as-is (a throttled
            // full repaint follows while capture is still growing).
            const bool fullPaint = g.getClipBounds().getWidth() > getWidth() / 2;
            if (! cachedImage.isValid() || (key != cachedKey && fullPaint))
            {
                cachedImage = juce::Image (juce::Image::ARGB,
                                           juce::jmax (1, getWidth()),
                                           juce::jmax (1, getHeight()), true);
                juce::Graphics cg (cachedImage);
                renderStatic (cg);
                cachedKey = key;
                pendingStatic = false;
            }
            g.drawImageAt (cachedImage, 0, 0);

            // Playhead: the only live pixel on this strip.
            const int x = playheadX();
            if (x >= 0)
            {
                auto wave = getLocalBounds().reduced (10, 8).withTrimmedTop (16);
                g.setColour (textColour);
                g.fillRect (x, wave.getY(), 2, wave.getHeight());
            }
        }

    private:
        struct StaticKey
        {
            double start = -1.0, end = -1.0;
            int count = -1, marked = -2, w = 0, h = 0;
            bool dragging = false;
            int dragStartX = 0, dragNowX = 0;
            juce::int64 wordsHash = 0;
            bool operator!= (const StaticKey& o) const
            {
                return start != o.start || end != o.end || count != o.count
                    || marked != o.marked || w != o.w || h != o.h
                    || dragging != o.dragging || dragStartX != o.dragStartX
                    || dragNowX != o.dragNowX || wordsHash != o.wordsHash;
            }
            bool sameExceptEnd (const StaticKey& o) const
            {
                return start == o.start && count == o.count && marked == o.marked
                    && w == o.w && h == o.h && dragging == o.dragging
                    && dragStartX == o.dragStartX && dragNowX == o.dragNowX
                    && wordsHash == o.wordsHash;
            }
        };

        StaticKey staticKey() const
        {
            StaticKey k;
            k.start = processor.timelineStartSeconds();
            k.end = processor.timelineEndSeconds();
            k.count = processor.rememberedCount();
            k.marked = processor.markedIndex();
            k.w = getWidth(); k.h = getHeight();
            k.dragging = dragging; k.dragStartX = dragStartX; k.dragNowX = dragNowX;
            juce::int64 hash = 146959;
            for (int i = 0; i < k.count; ++i)
            {
                hash = hash * 1099511628211LL
                     + (juce::int64) std::llround (processor.rememberedSongSeconds (i) * 1000.0);
                hash = hash * 1099511628211LL + processor.rememberedMove (i) + 2;
                hash = hash * 1099511628211LL + processor.rememberedPreset (i) + 2;
                hash = hash * 1099511628211LL
                     + (juce::int64) std::llround (processor.rememberedLengthMs (i));
            }
            k.wordsHash = hash;
            return k;
        }

        int playheadX() const
        {
            const double start = processor.timelineStartSeconds();
            const double end = processor.timelineEndSeconds();
            const double dur = processor.timelineDurationSeconds();
            const double playhead = processor.playheadSeconds();
            if (dur <= 0.0 || playhead < start || playhead > end)
                return -1;
            auto wave = getLocalBounds().reduced (10, 8).withTrimmedTop (16);
            return wave.getX() + (int) std::round ((playhead - start) / dur * wave.getWidth());
        }

        void renderStatic (juce::Graphics& g)
        {
            g.fillAll (bodyColour);
            auto r = getLocalBounds();
            drawPanel (g, r);
            auto inner = r.reduced (10, 8);

            const double start = processor.timelineStartSeconds();
            const double end   = processor.timelineEndSeconds();
            const double dur   = processor.timelineDurationSeconds();

            g.setColour (goldColour);
            g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
            g.drawText ("WHOLE SONG  -  DRAG TO MARK A WORD", inner.getX(), r.getY() + 4,
                        inner.getWidth(), 16, juce::Justification::centredLeft);

            auto wave = inner.withTrimmedTop (18);

            if (dur <= 0.0 || end <= start)
            {
                // Empty state must read as a timeline waiting for the
                // song, never a blank panel (v1.0.6 live-photo fault).
                const float midY = (float) wave.getCentreY();
                g.setColour (panelEdge);
                g.drawHorizontalLine ((int) midY, (float) wave.getX(), (float) wave.getRight());
                for (int i = 0; i <= 20; ++i)
                {
                    const int x = wave.getX() + wave.getWidth() * i / 20;
                    g.fillRect (x, (int) midY - (i % 5 == 0 ? 9 : 5), 1, i % 5 == 0 ? 18 : 10);
                }
                const float bigSize = juce::jlimit (16.0f, 30.0f,
                    juce::jmin ((float) wave.getHeight() * 0.30f,
                                (float) wave.getWidth() / 30.0f)); // never clipped
                g.setColour (textColour);
                g.setFont (juce::Font (juce::FontOptions (bigSize, juce::Font::bold)));
                g.drawText ("PRESS LEARN, THEN PLAY THE WHOLE SONG ONCE",
                            wave.withTrimmedBottom (wave.getHeight() / 3),
                            juce::Justification::centred);
                g.setColour (goldColour);
                g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
                g.drawText ("From the top. The whole song shows here - then drag across a word.",
                            wave.withTrimmedTop (wave.getHeight() / 2),
                            juce::Justification::centred);
                return;
            }

            const float midY = (float) wave.getCentreY();
            const float halfH = (float) wave.getHeight() * 0.5f - 2.0f;

            // Drag selection shade
            if (dragging)
            {
                const int x1 = juce::jmin (dragStartX, dragNowX);
                const int x2 = juce::jmax (dragStartX, dragNowX);
                g.setColour (goldColour.withAlpha (0.22f));
                g.fillRect (x1, wave.getY(), juce::jmax (2, x2 - x1), wave.getHeight());
            }

            // Peaks, whole song left to right, painting live as capture grows
            g.setColour (redColour);
            for (int x = 0; x < wave.getWidth(); x += 2)
            {
                const double t = start + dur * (double) x / (double) juce::jmax (1, wave.getWidth());
                const float peak = juce::jlimit (0.0f, 1.0f, processor.peakAtSongTime (t));
                const float h = juce::jmax (1.0f, peak * halfH);
                g.fillRect ((float) (wave.getX() + x), midY - h, 1.6f, h * 2.0f);
            }

            g.setColour (panelEdge);
            g.drawHorizontalLine ((int) midY, (float) wave.getX(), (float) wave.getRight());

            auto xForTime = [&] (double t)
            {
                return wave.getX() + (int) std::round ((t - start) / dur * wave.getWidth());
            };

            // Every marked word stays visible as a locked box on the
            // song: gold outline, red once a move is locked in, with
            // its number. The marked word's box is filled brighter.
            const int marked = processor.markedIndex();
            for (int i = 0; i < processor.rememberedCount(); ++i)
            {
                const double wordSec = processor.rememberedSongSeconds (i);
                const int x1 = xForTime (wordSec);
                const int x2 = xForTime (wordSec + processor.rememberedLengthMs (i) * 0.001);
                auto box = juce::Rectangle<int> (x1, wave.getY() + 2,
                                                 juce::jmax (10, x2 - x1),
                                                 wave.getHeight() - 16);
                const bool locked = processor.rememberedMove (i) >= 0;
                const bool isMarked = (i == marked);
                g.setColour ((locked ? redColour : goldColour)
                                 .withAlpha (isMarked ? 0.38f : 0.18f));
                g.fillRoundedRectangle (box.toFloat(), 4.0f);
                g.setColour (locked ? redColour : goldColour);
                g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 4.0f,
                                        isMarked ? 2.5f : 1.5f);
                const int labelX = juce::jlimit (wave.getX(), wave.getRight() - 34, box.getX() + 3);
                g.setColour (panelColour.withAlpha (0.85f));
                g.fillRoundedRectangle ((float) labelX, (float) box.getY() + 2.0f, 30.0f, 16.0f, 3.0f);
                g.setColour (textColour);
                g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
                g.drawText ("#" + juce::String (i + 1), labelX + 3, box.getY() + 2,
                            28, 15, juce::Justification::centredLeft);
            }

            // Mid-song capture note: the strip only holds a tail until
            // the song is played from the top.
            if (start > 2.0 && processor.rememberedCount() == 0)
            {
                g.setColour (textColour);
                g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
                g.drawText ("Started mid-song - go to the top, press LEARN, play the whole song once.",
                            wave.withTrimmedTop (wave.getHeight() / 2),
                            juce::Justification::centred);
            }

            // Time ruler
            g.setColour (dimColour);
            g.setFont (juce::Font (juce::FontOptions (10.0f)));
            g.drawText (formatTime (start), wave.getX(), wave.getBottom() - 12, 60, 12,
                        juce::Justification::centredLeft);
            g.drawText (formatTime (end), wave.getRight() - 60, wave.getBottom() - 12, 60, 12,
                        juce::Justification::centredRight);
        }

    public:
        void mouseDown (const juce::MouseEvent& e) override
        {
            dragging = true;
            dragStartX = dragNowX = e.x;
            processor.selectWordAtSongTime (timeAtX (e.x), 400.0, false);
            repaint();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! dragging)
                return;
            dragNowX = e.x;
            const double t0 = timeAtX (dragStartX), t1 = timeAtX (e.x);
            processor.selectWordAtSongTime (juce::jmin (t0, t1),
                                            juce::jmax (50.0, std::abs (t1 - t0) * 1000.0), false);
            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (! dragging)
                return;
            dragging = false;
            processor.commitWordSelection();
            repaint();
        }

    private:
        double timeAtX (int x) const
        {
            auto wave = getLocalBounds().reduced (10, 8).withTrimmedTop (16);
            const double start = processor.timelineStartSeconds();
            const double dur = processor.timelineDurationSeconds();
            if (dur <= 0.0 || wave.getWidth() <= 0)
                return start;
            const double frac = juce::jlimit (0.0, 1.0,
                                              (double) (x - wave.getX()) / (double) wave.getWidth());
            return start + frac * dur;
        }

        GuttaSlicerAudioProcessor& processor;
        bool dragging = false;
        int dragStartX = 0, dragNowX = 0;
        juce::Image cachedImage;
        StaticKey cachedKey;
        int lastPlayheadX = -2;
        bool pendingStatic = false;
        juce::uint32 lastFullRepaintMs = 0;
    };

    //==========================================================================
    // Remembered word boxes: numbered, time + move + lock. Click to select.
    class WordGrid final : public juce::Component, public SlicerPollable
    {
    public:
        explicit WordGrid (GuttaSlicerAudioProcessor& p) : processor (p)
        {
            setOpaque (true);
        }

        void pollRepaint() override
        {
            if (stateHash() != cachedHash)
                repaint();
        }

        void paint (juce::Graphics& g) override
        {
            const auto hash = stateHash();
            if (hash != cachedHash || ! cachedImage.isValid())
            {
                cachedImage = juce::Image (juce::Image::ARGB,
                                           juce::jmax (1, getWidth()),
                                           juce::jmax (1, getHeight()), true);
                juce::Graphics cg (cachedImage);
                renderStatic (cg);
                cachedHash = hash;
            }
            g.drawImageAt (cachedImage, 0, 0);
        }

    private:
        juce::int64 stateHash() const
        {
            juce::int64 hash = 146959;
            auto mix = [&hash] (juce::int64 v) { hash = hash * 1099511628211LL + v; };
            mix (getWidth()); mix (getHeight());
            mix (processor.rememberedCount());
            mix (processor.markedIndex());
            mix (processor.isWordLocked() ? 1 : 0);
            for (int i = 0; i < processor.rememberedCount(); ++i)
            {
                mix ((juce::int64) std::llround (processor.rememberedSongSeconds (i) * 1000.0));
                mix (processor.rememberedLabel (i).hashCode64());
            }
            return hash;
        }

        void renderStatic (juce::Graphics& g)
        {
            g.fillAll (bodyColour);
            auto r = getLocalBounds();
            drawPanel (g, r);
            auto inner = r.reduced (10, 8);

            g.setColour (dimColour);
            g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
            g.drawText ("YOUR WORDS  -  CLICK ONE, THEN PUSH A MOVE",
                        inner.getX(), r.getY() + 4, inner.getWidth(), 14,
                        juce::Justification::centredLeft);

            const int count = processor.rememberedCount();
            if (count <= 0)
            {
                auto box = inner.withTrimmedTop (20);
                g.setColour (goldColour);
                g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 8.0f, 2.0f);
                g.setFont (juce::Font (juce::FontOptions (28.0f, juce::Font::bold)));
                g.drawText ("MARK WORD", box.withTrimmedBottom (26), juce::Justification::centred);
                g.setColour (textColour);
                g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
                g.drawText ("Drag on the song above. The word lands here and stays.",
                            box.withTrimmedTop (box.getHeight() / 2), juce::Justification::centred);
                return;
            }

            const int marked = processor.markedIndex();
            const int shown = juce::jmin (count, maxCells());
            for (int i = 0; i < shown; ++i)
            {
                auto cell = cellBounds (i);
                const bool isMarked = (i == marked);
                g.setColour (isMarked ? redColour : juce::Colour (0xff1d2026));
                g.fillRoundedRectangle (cell.toFloat(), 7.0f);
                g.setColour (isMarked ? goldColour : panelEdge);
                g.drawRoundedRectangle (cell.toFloat().reduced (0.5f), 7.0f, isMarked ? 2.0f : 1.0f);

                auto text = cell.reduced (8, 4);
                g.setColour (isMarked ? textColour : goldColour);
                g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
                g.drawText ("#" + juce::String (i + 1) + "   "
                                + formatTime (processor.rememberedSongSeconds (i)),
                            text.removeFromTop (18), juce::Justification::centredLeft);

                g.setColour (textColour);
                g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
                static const char* moveNames[5] = { "RISER", "CHOP", "DOUBLE", "REVERSE", "WATERY" };
                const int moveIdx = processor.rememberedMove (i);
                const int presetIdx = processor.rememberedPreset (i);
                juce::String move = moveIdx >= 0 ? moveNames[moveIdx] : "NO MOVE YET";
                if (presetIdx >= 0)
                    move = processor.presetName (presetIdx);
                g.drawText (move, text.removeFromTop (16), juce::Justification::centredLeft);

                g.setColour (isMarked ? goldColour : dimColour);
                g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
                g.drawText (moveIdx >= 0 ? "LOCKED - FIRES EVERY PLAY"
                                         : (isMarked ? "SELECTED - PUSH A MOVE" : "SAVED"),
                            text, juce::Justification::centredLeft);
            }

            if (count > shown)
            {
                g.setColour (dimColour);
                g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
                g.drawText ("+ " + juce::String (count - shown) + " more words saved",
                            inner.getX(), r.getBottom() - 18, inner.getWidth(), 14,
                            juce::Justification::centredRight);
            }
        }

    public:
        void mouseDown (const juce::MouseEvent& e) override
        {
            const int count = juce::jmin (processor.rememberedCount(), maxCells());
            for (int i = 0; i < count; ++i)
            {
                if (cellBounds (i).contains (e.getPosition()))
                {
                    processor.selectRemembered (i);
                    repaint();
                    return;
                }
            }
        }

    private:
        int columns() const
        {
            return juce::jmax (2, getWidth() / 158);
        }

        int maxCells() const
        {
            const int rows = juce::jmax (1, (getHeight() - 30) / 62);
            return columns() * rows;
        }

        juce::Rectangle<int> cellBounds (int index) const
        {
            auto inner = getLocalBounds().reduced (10, 8).withTrimmedTop (20);
            const int cols = columns();
            const int gap = 8;
            const int cellW = (inner.getWidth() - gap * (cols - 1)) / cols;
            const int cellH = 56;
            const int col = index % cols;
            const int row = index / cols;
            return { inner.getX() + col * (cellW + gap),
                     inner.getY() + row * (cellH + gap),
                     cellW, cellH };
        }

        GuttaSlicerAudioProcessor& processor;
        juce::Image cachedImage;
        juce::int64 cachedHash = 0;
    };

    //==========================================================================
    // OUT meter.
    class OutMeter final : public juce::Component, public SlicerPollable
    {
    public:
        explicit OutMeter (GuttaSlicerAudioProcessor& p) : processor (p)
        {
            setOpaque (true);
        }

        // Peak decay lives in the poll (30 Hz, as the old paint tick did);
        // repaint only when a displayed pixel/text would change.
        void pollRepaint() override
        {
            const float db = processor.outLevelDb();
            peakDb = juce::jmax (db, peakDb - 0.6f);
            if (signature (db) != lastSignature)
            {
                lastSignature = signature (db);
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (bodyColour);
            auto r = getLocalBounds();
            const float db = processor.outLevelDb();

            g.setColour (dimColour);
            g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
            g.drawText ("OUT", r.getX(), r.getY(), 34, r.getHeight(),
                        juce::Justification::centredLeft);

            auto bar = r.withTrimmedLeft (38).withTrimmedRight (58).reduced (0, 5);
            g.setColour (panelColour);
            g.fillRoundedRectangle (bar.toFloat(), 4.0f);
            g.setColour (panelEdge);
            g.drawRoundedRectangle (bar.toFloat().reduced (0.5f), 4.0f, 1.0f);

            auto fracFor = [] (float v) { return juce::jlimit (0.0f, 1.0f, (v + 60.0f) / 60.0f); };
            auto fill = bar.withWidth ((int) (bar.getWidth() * fracFor (db)));
            g.setColour (db > -3.0f ? redColour : (db > -12.0f ? goldColour : greenColour));
            if (fill.getWidth() > 0)
                g.fillRoundedRectangle (fill.toFloat(), 4.0f);

            const int peakX = bar.getX() + (int) (bar.getWidth() * fracFor (peakDb));
            g.setColour (textColour);
            g.fillRect (peakX, bar.getY(), 2, bar.getHeight());

            g.setColour (textColour);
            g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
            g.drawText (db <= -59.0f ? "-inf dB" : juce::String (db, 1) + " dB",
                        r.getRight() - 56, r.getY(), 56, r.getHeight(),
                        juce::Justification::centredRight);
        }

    private:
        juce::int64 signature (float db) const
        {
            auto bar = getLocalBounds().withTrimmedLeft (38).withTrimmedRight (58).reduced (0, 5);
            auto fracFor = [] (float v) { return juce::jlimit (0.0f, 1.0f, (v + 60.0f) / 60.0f); };
            const int fillW = (int) (bar.getWidth() * fracFor (db));
            const int peakX = bar.getX() + (int) (bar.getWidth() * fracFor (peakDb));
            const int band = db > -3.0f ? 2 : (db > -12.0f ? 1 : 0);
            const int textDb = db <= -59.0f ? -999 : juce::roundToInt (db * 10.0f);
            return ((juce::int64) fillW << 42) ^ ((juce::int64) peakX << 24)
                 ^ ((juce::int64) (textDb + 1000) << 4) ^ (juce::int64) band
                 ^ ((juce::int64) getWidth() << 52) ^ (juce::int64) getHeight();
        }

        GuttaSlicerAudioProcessor& processor;
        float peakDb = -60.0f;
        juce::int64 lastSignature = -1;
    };

    //==========================================================================
    // PRESETS drawer overlay: 20 presets, 10 VOCAL / 10 BEAT.
    class PresetOverlay final : public juce::Component
    {
    public:
        PresetOverlay (GuttaSlicerAudioProcessor& p,
                       std::function<void (int)> onPick,
                       std::function<void()> onClose)
            : processor (p), pick (std::move (onPick)), close (std::move (onClose))
        {
            for (int i = 0; i < 20; ++i)
            {
                auto* b = presetButtons.add (new juce::TextButton());
                const juce::String name = processor.presetName (i);
                b->setButtonText ((i + 1 < 10 ? "0" : "") + juce::String (i + 1) + "  "
                                  + (name.isNotEmpty() ? name : "PRESET " + juce::String (i + 1)));
                styleButton (*b, juce::Colour (0xff1d2026), textColour);
                b->onClick = [this, i] { pick (i); };
                addAndMakeVisible (b);
            }

            closeButton.setButtonText ("X  CLOSE");
            styleButton (closeButton, redColour, textColour);
            closeButton.onClick = [this] { close(); };
            addAndMakeVisible (closeButton);
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (juce::Colours::black.withAlpha (0.72f));
            g.fillAll();

            auto panel = panelBounds();
            drawPanel (g, panel);
            g.setColour (goldColour);
            g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), 8.0f, 2.0f);

            g.setColour (textColour);
            g.setFont (juce::Font (juce::FontOptions (19.0f, juce::Font::bold)));
            g.drawText ("PRESETS", panel.getX() + 16, panel.getY() + 10, 200, 26,
                        juce::Justification::centredLeft);
            g.setColour (dimColour);
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawText ("Pick one. It locks onto your marked word.",
                        panel.getX() + 16, panel.getY() + 36, panel.getWidth() - 140, 16,
                        juce::Justification::centredLeft);

            // Column headings come from the processor's own categories.
            auto cols = columnsArea();
            g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
            g.setColour (redColour);
            g.drawText (categoryHeading (0), cols.first.getX(), cols.first.getY() - 20,
                        cols.first.getWidth(), 16, juce::Justification::centredLeft);
            g.setColour (goldColour);
            g.drawText (categoryHeading (10), cols.second.getX(), cols.second.getY() - 20,
                        cols.second.getWidth(), 16, juce::Justification::centredLeft);
        }

        void resized() override
        {
            auto panel = panelBounds();
            closeButton.setBounds (panel.getRight() - 104, panel.getY() + 12, 88, 30);

            auto cols = columnsArea();
            const int gap = 6;
            const int rowH = (cols.first.getHeight() - gap * 9) / 10;
            for (int i = 0; i < 20; ++i)
            {
                auto col = i < 10 ? cols.first : cols.second;
                const int row = i % 10;
                presetButtons[i]->setBounds (col.getX(), col.getY() + row * (rowH + gap),
                                             col.getWidth(), rowH);
            }
        }

    private:
        juce::String categoryHeading (int firstIndex) const
        {
            const juce::String cat = processor.presetCategory (firstIndex);
            if (cat.isNotEmpty())
                return cat.toUpperCase();
            return firstIndex == 0 ? "VOCAL" : "BEAT";
        }

        juce::Rectangle<int> panelBounds() const
        {
            return getLocalBounds().reduced (juce::jmax (18, getWidth() / 14),
                                             juce::jmax (14, getHeight() / 16));
        }

        std::pair<juce::Rectangle<int>, juce::Rectangle<int>> columnsArea() const
        {
            auto area = panelBounds().reduced (16, 12).withTrimmedTop (72);
            const int gap = 14;
            const int colW = (area.getWidth() - gap) / 2;
            return { area.withWidth (colW),
                     area.withX (area.getX() + colW + gap).withWidth (colW) };
        }

        GuttaSlicerAudioProcessor& processor;
        std::function<void (int)> pick;
        std::function<void()> close;
        juce::OwnedArray<juce::TextButton> presetButtons;
        juce::TextButton closeButton;
    };
} // namespace

//==============================================================================
GuttaSlicerAudioProcessorEditor::GuttaSlicerAudioProcessorEditor (GuttaSlicerAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setOpaque (true);
    setResizable (true, true);
    setResizeLimits (760, 500, 1400, 900);
    setSize (1050, 656);

    // Header
    titleLabel.setText ("GUTTA SLICER", juce::dontSendNotification);
    styleLabel (titleLabel, 30.0f, textColour, juce::Justification::centredLeft, true);
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText ("DGUTTA912  -  v1.0.7", juce::dontSendNotification);
    styleLabel (subtitleLabel, 11.0f, goldColour, juce::Justification::centredLeft, true);
    addAndMakeVisible (subtitleLabel);

    styleLabel (learnStatusLabel, 12.0f, dimColour, juce::Justification::centredRight, true);
    addAndMakeVisible (learnStatusLabel);

    styleButton (learnButton, redColour, textColour);
    learnButton.onClick = [this] { processor.startLearn(); };
    addAndMakeVisible (learnButton);

    styleButton (zeroButton, juce::Colour (0xff1d2026), textColour);
    zeroButton.onClick = [this] { processor.zeroAll(); };
    addAndMakeVisible (zeroButton);

    styleButton (aButton, juce::Colour (0xff1d2026), textColour);
    styleButton (bButton, juce::Colour (0xff1d2026), textColour);
    aButton.onClick = [this] { setAB (false); };
    bButton.onClick = [this] { setAB (true); };
    addAndMakeVisible (aButton);
    addAndMakeVisible (bButton);

    styleButton (undoButton, juce::Colour (0xff1d2026), goldColour);
    undoButton.onClick = [this] { processor.undoLastChop(); };
    addAndMakeVisible (undoButton);

    // Steps
    stepsLabel.setText ("1  MARK WORD          2  PUSH PRESET", juce::dontSendNotification);
    styleLabel (stepsLabel, 17.0f, goldColour, juce::Justification::centred, true);
    addAndMakeVisible (stepsLabel);

    // Song strip + word boxes + meter
    waveformStrip = std::make_unique<WaveformStrip> (processor);
    addAndMakeVisible (*waveformStrip);

    wordGrid = std::make_unique<WordGrid> (processor);
    addAndMakeVisible (*wordGrid);

    outMeter = std::make_unique<OutMeter> (processor);
    addAndMakeVisible (*outMeter);

    // Producer box
    producerTitleLabel.setText ("PRODUCER", juce::dontSendNotification);
    styleLabel (producerTitleLabel, 11.0f, dimColour, juce::Justification::centredLeft, true);
    addAndMakeVisible (producerTitleLabel);

    styleLabel (producerLineLabel, 13.0f, textColour);
    producerLineLabel.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (producerLineLabel);

    styleLabel (suggestionLabel, 17.0f, goldColour, juce::Justification::centredLeft, true);
    addAndMakeVisible (suggestionLabel);

    styleLabel (suggestionWhyLabel, 12.0f, dimColour, juce::Justification::topLeft);
    suggestionWhyLabel.setMinimumHorizontalScale (0.85f);
    suggestionLabel.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (suggestionWhyLabel);

    styleButton (useItButton, goldColour, juce::Colour (0xff14161a));
    useItButton.onClick = [this] { processor.applySuggestion(); };
    addAndMakeVisible (useItButton);

    // Five big moves: momentary highlight only, never lock/toggle.
    // 0 REVERSE RISER, 1 CHOP, 2 DOUBLE, 3 REVERSE, 4 WATERY.
    for (int i = 0; i < 5; ++i)
    {
        styleButton (moveButtons[i], i == 0 ? redColour : juce::Colour (0xff1d2026),
                     i == 0 ? textColour : goldColour);
        moveButtons[i].onClick = [this, i] { processor.applyMoveToMarkedWord (i); };
        addAndMakeVisible (moveButtons[i]);
    }

    styleButton (presetsButton, goldColour, juce::Colour (0xff14161a));
    presetsButton.onClick = [this] { showPresetDrawer (true); };
    addAndMakeVisible (presetsButton);

    // Footer
    styleLabel (selectedLabel, 13.0f, textColour, juce::Justification::centredLeft, true);
    addAndMakeVisible (selectedLabel);

    styleLabel (modeLabel, 13.0f, goldColour, juce::Justification::centredRight, true);
    addAndMakeVisible (modeLabel);

    // Presets drawer overlay (hidden until PRESETS is pushed)
    presetOverlay = std::make_unique<PresetOverlay> (
        processor,
        [this] (int index)
        {
            processor.applyPresetToMarkedWord (index);
            showPresetDrawer (false);
        },
        [this] { showPresetDrawer (false); });
    addChildComponent (*presetOverlay);

    refreshState();
    startTimerHz (30);
}

GuttaSlicerAudioProcessorEditor::~GuttaSlicerAudioProcessorEditor()
{
    stopTimer();
}

// v1.0.6 window law: LUNA owns the host window; our side leaves no
// reason for it to stay - hidden = timer stopped, preset drawer
// closed, zero poll/repaint. Re-show = refresh + full repaint so no
// stale skin survives a song switch.
void GuttaSlicerAudioProcessorEditor::updateVisibility()
{
    if (isShowing()) { startTimerHz (30); refreshState(); repaint(); }
    else { stopTimer(); if (presetOverlay != nullptr) presetOverlay->setVisible (false); }
}
void GuttaSlicerAudioProcessorEditor::visibilityChanged()      { updateVisibility(); }
void GuttaSlicerAudioProcessorEditor::parentHierarchyChanged() { updateVisibility(); }

void GuttaSlicerAudioProcessorEditor::setAB (bool useB)
{
    processor.setListenB (useB);
    abKnown = false; // force colour refresh on next tick
    refreshState();
}

void GuttaSlicerAudioProcessorEditor::showPresetDrawer (bool shouldShow)
{
    presetOverlay->setBounds (getLocalBounds());
    presetOverlay->setVisible (shouldShow);
    if (shouldShow)
        presetOverlay->toFront (true);
}

void GuttaSlicerAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (bodyColour);

    // Red rule under the header, gold rule above the footer.
    g.setColour (redColour);
    g.fillRect (0, 62, getWidth(), 3);
    g.setColour (goldColour.withAlpha (0.55f));
    g.fillRect (0, getHeight() - 44, getWidth(), 2);

    // Producer panel behind its labels.
    if (! producerBoxBounds.isEmpty()
        && g.getClipBounds().intersects (producerBoxBounds))
        drawPanel (g, producerBoxBounds);
}

void GuttaSlicerAudioProcessorEditor::resized()
{
    auto r = getLocalBounds().reduced (14, 10);

    // Header row
    auto header = r.removeFromTop (48);
    auto titleArea = header.removeFromLeft (juce::jmax (220, getWidth() / 3));
    titleLabel.setBounds (titleArea.removeFromTop (34));
    subtitleLabel.setBounds (titleArea);

    undoButton.setBounds (header.removeFromRight (76).reduced (3, 6));
    bButton.setBounds (header.removeFromRight (44).reduced (3, 6));
    aButton.setBounds (header.removeFromRight (44).reduced (3, 6));
    zeroButton.setBounds (header.removeFromRight (76).reduced (3, 6));
    learnButton.setBounds (header.removeFromRight (104).reduced (3, 6));
    learnStatusLabel.setBounds (header.reduced (4, 0));

    r.removeFromTop (8);
    stepsLabel.setBounds (r.removeFromTop (24));
    r.removeFromTop (6);

    // Whole-song strip
    // v1.0.6: resized() fires from ctor setSize before these exist.
    if (waveformStrip != nullptr) waveformStrip->setBounds (r.removeFromTop (juce::jmax (105, getHeight() * 26 / 100)));
    else r.removeFromTop (juce::jmax (105, getHeight() * 26 / 100));
    r.removeFromTop (8);

    // Footer: selected / mode / out meter
    auto footer = r.removeFromBottom (34);
    selectedLabel.setBounds (footer.removeFromLeft (footer.getWidth() * 38 / 100));
    modeLabel.setBounds (footer.removeFromRight (footer.getWidth() * 34 / 100));
    if (outMeter != nullptr) outMeter->setBounds (footer.reduced (8, 4));
    r.removeFromBottom (8);

    // Five big moves + PRESETS drawer button
    auto moves = r.removeFromBottom (juce::jmax (58, getHeight() / 8));
    presetsButton.setBounds (moves.removeFromRight (juce::jmax (118, getWidth() / 6)).reduced (4, 0));
    const int gap = 8;
    const int moveW = (moves.getWidth() - gap * 4) / 5;
    for (int i = 0; i < 5; ++i)
    {
        moveButtons[i].setBounds (moves.getX() + i * (moveW + gap), moves.getY(), moveW, moves.getHeight());
        moveButtons[i].setColour (juce::TextButton::textColourOffId,
                                  i == 0 ? textColour : goldColour);
    }
    r.removeFromBottom (8);

    // Middle: word boxes left, producer box right
    auto producer = r.removeFromRight (juce::jmax (240, getWidth() * 32 / 100));
    r.removeFromRight (8);
    if (wordGrid != nullptr) wordGrid->setBounds (r);

    producerBoxBounds = producer;
    auto p = producer.reduced (12, 8);
    producerTitleLabel.setBounds (p.removeFromTop (14));
    producerLineLabel.setBounds (p.removeFromTop (30));
    suggestionLabel.setBounds (p.removeFromTop (24));
    useItButton.setBounds (p.removeFromBottom (34));
    p.removeFromBottom (4);
    suggestionWhyLabel.setBounds (p);

    if (presetOverlay != nullptr)
        presetOverlay->setBounds (getLocalBounds());
}

void GuttaSlicerAudioProcessorEditor::timerCallback()
{
    if (! isShowing()) return; // belt-and-braces: host hid native view, no JUCE hook
    // Change-only: idle/silent = zero repaint requests from this timer.
    refreshState();
    if (auto* w = dynamic_cast<SlicerPollable*> (waveformStrip.get())) w->pollRepaint();
    if (auto* w = dynamic_cast<SlicerPollable*> (wordGrid.get()))      w->pollRepaint();
    if (auto* w = dynamic_cast<SlicerPollable*> (outMeter.get()))      w->pollRepaint();
}

void GuttaSlicerAudioProcessorEditor::refreshState()
{
    // LEARN state: 0 idle, 1 learning, 2 learned.
    const int state = processor.learnState();
    if (state != lastLearnState)
    {
        lastLearnState = state;
        learnButton.setButtonText (state == 1 ? "LEARNING" : (state == 2 ? "LEARNED" : "LEARN"));
        learnButton.setColour (juce::TextButton::buttonColourId,
                               state == 1 ? goldColour : (state == 2 ? greenColour : redColour));
        learnButton.setColour (juce::TextButton::textColourOffId,
                               state == 1 ? juce::Colour (0xff14161a) : textColour);
    }

    juce::String status;
    const float bpmValue = (float) processor.bpm();
    if (state == 1)
        status = "LEARNING  " + juce::String (juce::roundToInt (processor.learnProgress() * 100.0f)) + "%";
    else if (bpmValue > 0.0f)
        status = juce::String (bpmValue, 1) + " BPM"; // read from the audio by LEARN
    else
        status = "-- BPM"; // host tempo is never shown
    if (status != lastLearnStatus)
    {
        lastLearnStatus = status;
        learnStatusLabel.setText (status, juce::dontSendNotification);
    }

    // A / B colours follow the "ab" parameter.
    const bool useB = processor.listeningB();
    if (! abKnown || useB != lastUseB)
    {
        abKnown = true;
        lastUseB = useB;
        aButton.setColour (juce::TextButton::buttonColourId, useB ? juce::Colour (0xff1d2026) : redColour);
        bButton.setColour (juce::TextButton::buttonColourId, useB ? redColour : juce::Colour (0xff1d2026));
        aButton.repaint();
        bButton.repaint();
    }

    // Producer suggestion
    const juce::String line = processor.producerLine();
    if (line != lastProducerLine)
    {
        lastProducerLine = line;
        producerLineLabel.setText (line, juce::dontSendNotification);
    }
    const juce::String suggestion = processor.suggestionText();
    if (suggestion != lastSuggestion)
    {
        lastSuggestion = suggestion;
        suggestionLabel.setText (suggestion, juce::dontSendNotification);
    }
    const juce::String why = processor.suggestionWhy();
    if (why != lastWhy)
    {
        lastWhy = why;
        suggestionWhyLabel.setText (why, juce::dontSendNotification);
    }
    const bool canUse = processor.suggestedMove() >= 0;
    if (useItButton.isEnabled() != canUse)
        useItButton.setEnabled (canUse);

    // Selected word + mode
    const int marked = processor.markedIndex();
    juce::String selected;
    juce::String mode;
    if (state == 1)
    {
        selected = "LEARNING THE SONG...";
        mode = "MODE: LEARN";
    }
    else if (marked >= 0 && marked < processor.rememberedCount())
    {
        const juce::String move = processor.rememberedLabel (marked);
        selected = "WORD #" + juce::String (marked + 1) + "  -  "
                 + formatTime (processor.rememberedSongSeconds (marked))
                 + (move.isNotEmpty() ? "  -  " + move : juce::String());
        mode = processor.rememberedMove (marked) >= 0
                 ? "MODE: LOCKED - FIRES EVERY PLAY"
                 : "MODE: WORD MARKED - PUSH A MOVE";
    }
    else if (processor.timelineDurationSeconds() <= 0.0)
    {
        selected = "NO SONG CAPTURED YET";
        mode = "MODE: PRESS LEARN + PLAY";
    }
    else
    {
        selected = "NO WORD MARKED YET";
        mode = "MODE: MARK A WORD";
    }

    if (selected != lastSelected)
    {
        lastSelected = selected;
        selectedLabel.setText (selected, juce::dontSendNotification);
    }
    if (mode != lastMode)
    {
        lastMode = mode;
        modeLabel.setText (mode, juce::dontSendNotification);
    }
}
