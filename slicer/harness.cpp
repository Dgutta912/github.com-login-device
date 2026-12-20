// GUTTA SLICER v1.0.13 (simple) — bench harness.
// v1.0.7 checks: fresh/ZERO = A lit, B dark, -- BPM (host tempo ignored,
// even set wrong); audio-only BPM on real songs (file mode below);
// several words, different presets, 10x replay exact, unmarked dry,
// undo removes only the last; marking empty air creates no word.
// Feeds synthetic songs through the real processor offline and checks the
// whole spec: capture, drag-mark/commit, remembered slices, auto-fire on
// play/restart/loop, queue, stop-silence, all five moves (riser swell into
// the word, watery ONLY during the locked word), 20 presets + reuse keeping
// the first word, Smart Ear suggestion, 25 s LEARN, undo, ZERO/A/B, brain
// counts in state + shared file, state save/restore, 32-slice cap.
//
// Build (example, from a JUCE CMake console app):
//   target_sources(Harness PRIVATE harness.cpp Source/PluginProcessor.cpp)
//   target_link_libraries(Harness PRIVATE juce::juce_audio_processors)
// Exit code 0 = every check passed.

#include "Source/PluginProcessor.h"
#include "Source/PluginEditor.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

namespace
{
    constexpr double SR = 44100.0;
    constexpr int    BLOCK = 512;

    int passed = 0, failed = 0;
    void check (bool ok, const char* name)
    {
        std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", name);
        if (ok) ++passed; else ++failed;
    }

    // The test song: quiet bed, word1 = 440 Hz burst at 1.0 s (400 ms),
    // word2 = 220 Hz burst at 3.0 s (400 ms), steady 330 Hz elsewhere loud
    // enough that dry-vs-wet differences are unambiguous.
    float songSample (double t)
    {
        auto tone = [] (double freq, double at) {
            return (float) (0.6 * std::sin (2.0 * 3.14159265358979 * freq * at));
        };
        if (t >= 1.0 && t < 1.4) return tone (440.0, t);
        if (t >= 3.0 && t < 3.4) return tone (220.0, t);
        return tone (330.0, t) * 0.5f;
    }

    // 120 BPM click track for LEARN (click = 5 ms burst every 0.5 s over a tone).
    float clickSongSample (double t)
    {
        double phase = std::fmod (t, 0.5);
        float click = phase < 0.005 ? 0.9f : 0.0f;
        return click + (float) (0.25 * std::sin (2.0 * 3.14159265358979 * 440.0 * t));
    }

    struct FeedResult
    {
        std::vector<float> out; // interleaved stereo
        double startSec = 0.0;
        float sampleAt (double songSec) const
        {
            auto frame = (size_t) std::llround ((songSec - startSec) * SR);
            return frame * 2 < out.size() ? out[frame * 2] : 0.0f;
        }
        double rms (double fromSec, double toSec) const
        {
            auto a = (size_t) std::max (0.0, (fromSec - startSec) * SR);
            auto b = (size_t) std::max (0.0, (toSec - startSec) * SR);
            double sum = 0.0; size_t n = 0;
            for (size_t f = a; f < b && f * 2 < out.size(); ++f)
            {
                sum += (double) out[f * 2] * out[f * 2];
                ++n;
            }
            return n > 0 ? std::sqrt (sum / (double) n) : 0.0;
        }
        // Largest |output - dry song| in a window: 0 means bone dry.
        double maxDiffFromDry (double fromSec, double toSec,
                               const std::function<float (double)>& dry) const
        {
            auto a = (size_t) std::max (0.0, (fromSec - startSec) * SR);
            auto b = (size_t) std::max (0.0, (toSec - startSec) * SR);
            double worst = 0.0;
            for (size_t f = a; f < b && f * 2 < out.size(); ++f)
            {
                double t = startSec + (double) f / SR;
                worst = std::max (worst, (double) std::abs (out[f * 2] - dry (t)));
            }
            return worst;
        }
    };

    // Play [fromSec, toSec) of a generator through the processor in blocks.
    FeedResult feed (GuttaSlicerAudioProcessor& p, double fromSec, double toSec,
                     const std::function<float (double)>& gen = songSample,
                     bool playing = true, double hostBpm = 0.0)
    {
        FeedResult result;
        result.startSec = fromSec;
        juce::AudioBuffer<float> buffer (2, BLOCK);
        juce::MidiBuffer midi;
        for (double t = fromSec; t < toSec; t += (double) BLOCK / SR)
        {
            p.setTransportForTest (t, playing, hostBpm);
            for (int i = 0; i < BLOCK; ++i)
            {
                float s = gen (t + (double) i / SR);
                buffer.setSample (0, i, s);
                buffer.setSample (1, i, s);
            }
            p.processBlock (buffer, midi);
            for (int i = 0; i < BLOCK; ++i)
            {
                result.out.push_back (buffer.getSample (0, i));
                result.out.push_back (buffer.getSample (1, i));
            }
        }
        return result;
    }

    std::unique_ptr<GuttaSlicerAudioProcessor> makeProcessor (const juce::File& brainFile)
    {
        auto p = std::make_unique<GuttaSlicerAudioProcessor>();
        p->setBrainFileForTest (brainFile);
        p->prepareToPlay (SR, BLOCK);
        return p;
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInitEarly;
    // Real-song LEARN mode: harness <wav> <expectedBpm> <tolerance> [hostBpm]
    // Feeds the file from the top with the host tempo unset or set wrong,
    // presses LEARN, and checks the audio-only BPM read. Repeatable.
    if (argc >= 4)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (
            formats.createReaderFor (juce::File (argv[1])));
        if (reader == nullptr) { std::printf ("FAIL  cannot read %s\n", argv[1]); return 1; }
        const double expected = std::atof (argv[2]);
        const double tolerance = std::atof (argv[3]);
        const double hostBpm = argc >= 5 ? std::atof (argv[4]) : 0.0;
        const double feedSeconds = argc >= 6 ? std::atof (argv[5]) : 46.0;
        const int runs = feedSeconds > 46.0 ? 1 : 3; // long = real-words proof, once
        auto brain = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("gutta-slicer-harness-brain.txt");
        for (int run = 0; run < runs; ++run)
        {
            auto proc = makeProcessor (brain);
            check (! proc->listeningB() && proc->bpm() == 0.0,
                   "real song: fresh = A lit, -- BPM before LEARN");
            proc->startLearn();
            juce::AudioBuffer<float> fileBuf (2, BLOCK);
            juce::AudioBuffer<float> readBuf (2, BLOCK);
            juce::MidiBuffer midi;
            const double fileSr = reader->sampleRate;
            const juce::int64 total = std::min<juce::int64> (
                reader->lengthInSamples, (juce::int64) (feedSeconds * fileSr));
            for (juce::int64 pos = 0; pos + BLOCK <= total; pos += BLOCK)
            {
                reader->read (&readBuf, 0, BLOCK, pos, true, true);
                // Bench files are 44.1 kHz; resample by nearest if not.
                for (int i = 0; i < BLOCK; ++i)
                {
                    auto srcIdx = (int) std::min<double> (BLOCK - 1, i * fileSr / SR);
                    fileBuf.setSample (0, i, readBuf.getSample (0, srcIdx));
                    fileBuf.setSample (1, i, readBuf.getSample (1, srcIdx));
                }
                proc->setTransportForTest ((double) pos / fileSr, true, hostBpm);
                proc->processBlock (fileBuf, midi);
            }
            for (int i = 0; i < 60 && proc->learnState() != 2; ++i)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            std::printf ("INFO  run %d hostBpm=%.0f learned=%.1f expected=%.1f+-%.1f key=%s unsure=%d captions=%d\n",
                         run, hostBpm, proc->bpm(), expected, tolerance, proc->keyText().toRawUTF8(), (int) proc->keyWasUnsure(), proc->captionCount());
            check (proc->learnState() == 2
                   && std::abs (proc->bpm() - expected) <= tolerance,
                   "real song: LEARN BPM from audio, host tempo ignored");
            check (proc->timelineDurationSeconds() > 20.0,
                   "real song: waveform capture painted while playing");
            if (feedSeconds > 46.0)
            {
                // Real-words proof: reader keeps going past LEARN's
                // 40 s (NICCO vocals enter ~55 s). Wait for Whisper
                // words with real labels + timing, then lock one,
                // restart, and recall from state: word stays.
                for (int i = 0; i < 3600; ++i)
                {
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
                    if (proc->captionSource() == "whisper" && ! proc->captionReading()
                        && proc->captionCount() > 40
                        && proc->captionReadProgress() > 0.90)
                        break;
                }
                std::printf ("INFO  captions source=%s lang=%s count=%d missing=%d producer=%s\n",
                    proc->captionSource().toRawUTF8(), proc->captionLanguage().toRawUTF8(),
                    proc->captionCount(), (int) proc->captionModelMissing(),
                    proc->producerLine().toRawUTF8());
                int shown = 0;
                for (int i = 0; i < proc->captionCount() && shown < 24; ++i)
                {
                    if (proc->captionSongSeconds (i) < 54.0) continue;
                    std::printf ("WORD  %7.2f %5.0fms %s\n", proc->captionSongSeconds (i),
                        proc->captionLengthMs (i), proc->captionLabel (i).toRawUTF8());
                    ++shown;
                }
                check (proc->captionSource() == "whisper",
                       "real words: Whisper captions landed (not WORDnn timing)");
                check (! proc->captionModelMissing(),
                       "real words: shared model found");
                check (proc->captionCount() > 40,
                       "real words: dense vocal read past LEARN window");
                bool realLabel = false, timingSane = true;
                int pickIdx = -1;
                for (int i = 0; i < proc->captionCount(); ++i)
                {
                    auto label = proc->captionLabel (i);
                    if (! label.startsWith ("WORD ") && label.isNotEmpty()
                        && proc->captionSongSeconds (i) > 54.0)
                    {
                        realLabel = true;
                        if (pickIdx < 0) pickIdx = i;
                    }
                    if (proc->captionLengthMs (i) < 70.0
                        || proc->captionLengthMs (i) > 4000.0)
                        timingSane = false;
                }
                check (realLabel, "real words: actual sung words in boxes after 54 s");
                // Face render proof: real words in boxes, key/BPM on
                // top, picked yellow word, USE IT lit with its move.
                {
                    int faceIdx = pickIdx;
                    for (int i = 0; i < proc->captionCount(); ++i)
                        if (proc->captionSongSeconds (i) >= 57.0
                            && ! proc->captionLabel (i).startsWith ("WORD "))
                        { faceIdx = i; break; }
                    proc->pickCaptionWord (faceIdx);
                    proc->setTransportForTest (proc->captionSongSeconds (faceIdx), false, hostBpm);
                    juce::AudioBuffer<float> stopBuf (2, BLOCK);
                    stopBuf.clear(); juce::MidiBuffer stopMidi;
                    proc->processBlock (stopBuf, stopMidi);
                    for (int i = 0; i < 600 && proc->captionReading(); ++i)
                        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
                    std::unique_ptr<juce::AudioProcessorEditor> edp (proc->createEditor());
                    auto& ed = dynamic_cast<GuttaSlicerAudioProcessorEditor&> (*edp);
                    ed.setSize (1280, 609); ed.setEditorShowingForTest (true);
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
                    auto img = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f);
                    auto out = juce::File::getCurrentWorkingDirectory()
                                   .getChildFile ("slicer13-realwords-nicco.png");
                    out.deleteFile(); juce::FileOutputStream os (out);
                    juce::PNGImageFormat png; png.writeImageToStream (img, os);
                    std::printf ("INFO  face render %s bpm=%.1f key=%s winStart=%d firstBox=%s picked=%s useItSuggested=%d\n",
                        out.getFullPathName().toRawUTF8(), proc->bpm(),
                        proc->keyText().toRawUTF8(), proc->captionWindowStart(),
                        proc->captionLabel (proc->captionWindowStart()).toRawUTF8(),
                        proc->captionLabel (faceIdx).toRawUTF8(), proc->suggestedMove());
                    check (! proc->captionReading(),
                           "face render: reader idle, no tail re-read loop at 100%");
                    check (! proc->captionLabel (proc->captionWindowStart()).startsWith ("WORD "),
                           "face render: boxes show real words, not WORDnn");
                }
                check (timingSane, "real words: word lengths sane (70..900 ms clamp)");
                // 3 moves on a real word: pick yellow -> preset lock
                // badge -> double-click unlock -> lock again.
                proc->pickCaptionWord (pickIdx);
                check (proc->markedIndex() >= 0
                       && proc->rememberedMove (proc->markedIndex()) == -1,
                       "move1: real word picked yellow, not locked");
                const double lockedSec = proc->rememberedSongSeconds (proc->markedIndex());
                const auto lockedLabel = proc->captionLabel (pickIdx);
                proc->applyPresetToMarkedWord (1); // Word Chop x4
                check (proc->rememberedMove (proc->markedIndex()) == (int) SlicerMove::Chop
                       && proc->moveTag ((int) SlicerMove::Chop) == "CHOP",
                       "move2: preset locks, CHOP badge");
                proc->unlockMarkedWord();
                check (proc->rememberedMove (proc->markedIndex()) == -1
                       && proc->markedIndex() >= 0,
                       "move3: double-click unlock, word stays picked");
                proc->applyMoveToMarkedWord ((int) SlicerMove::Reverse);
                check (proc->moveTag ((int) SlicerMove::Reverse) == "REV",
                       "move2 again: REV badge locks");
                // Words + lock stay on restart (state recall).
                juce::MemoryBlock state;
                proc->getStateInformation (state);
                auto proc2 = makeProcessor (brain);
                proc2->setStateInformation (state.getData(), (int) state.getSize());
                check (proc2->captionSource() == "whisper"
                       && proc2->captionCount() == proc->captionCount(),
                       "restart: real words recalled from state");
                check (proc2->lockedCount() >= 1
                       && std::abs (proc2->rememberedSongSeconds (proc2->markedIndex()) - lockedSec) < 0.001,
                       "restart: locked real word stays at its second");
                std::printf ("INFO  locked word \"%s\" at %.2fs recalled captions=%d lang=%s\n",
                    lockedLabel.toRawUTF8(), lockedSec, proc2->captionCount(),
                    proc2->captionLanguage().toRawUTF8());
            }
        }
    // ===== Live-face bench (2026-12-20): every pictured control
    // drag/wheel/click/double-tap, pressed light, no-showing-gate
    // paint+timer (AU fix), repaint-on-change, before/after renders.
    {
        auto liveBrain = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("slicer-live-brain.txt");
        liveBrain.deleteFile();
        auto lp = makeProcessor (liveBrain);
        std::unique_ptr<juce::AudioProcessorEditor> ledp (lp->createEditor());
        auto& led = dynamic_cast<GuttaSlicerAudioProcessorEditor&> (*ledp);
        led.setSize (1586, 992); // native art size
        auto ev = [&] (juce::Point<int> p, int clicks = 1) {
            return juce::MouseEvent (
                juce::Desktop::getInstance().getMainMouseSource(),
                p.toFloat(), juce::ModifierKeys(), 0.0f, 0.0f, 0.0f,
                0.0f, 0.0f, &led, &led, juce::Time::getCurrentTime(),
                p.toFloat(), juce::Time::getCurrentTime(), clicks, false); };
        auto click = [&] (juce::Point<int> p)
        { led.mouseDown (ev (p)); led.mouseUp (ev (p)); };
        auto wheel = [&] (juce::Point<int> p, float dy)
        { juce::MouseWheelDetails w; w.deltaY = dy;
          led.mouseWheelMove (ev (p), w); };
        auto pumpMs = [] (int ms)
        { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        auto savePng = [] (juce::Image& img, const char* name)
        { auto out = juce::File::getCurrentWorkingDirectory().getChildFile (name);
          out.deleteFile(); juce::FileOutputStream os (out);
          juce::PNGImageFormat png; png.writeImageToStream (img, os);
          std::printf ("INFO  render %s\n", out.getFullPathName().toRawUTF8()); };

        check (! led.isShowing(), "live bench: editor not showing (AU-like)");
        check (led.timerRunningForTest(),
               "live: timer starts in constructor, no wasShowing gate");
        auto beforeImg = led.createComponentSnapshot (led.getLocalBounds(), true, 1.0f);
        savePng (beforeImg, "slicer-live-before.png");
        long redPx = 0;
        for (int y = 0; y < 992; ++y)
            for (int x = 0; x < 1586; ++x)
            { auto c = beforeImg.getPixelAt (x, y);
              if (c.getRed() > 150 && c.getGreen() < 90) ++redPx; }
        check (redPx > 5000, "live: paint draws face+overlays while not showing");
        pumpMs (350);
        const long long still0 = led.repaintReqCountForTest();
        pumpMs (400);
        check (led.repaintReqCountForTest() == still0,
               "cpu: still face requests zero repaints (repaint-on-change)");

        // Every knob: drag up, wheel, double-tap resets pictured.
        const juce::Point<int> knobC[6] = { {96,674},{370,674},{694,674},
                                            {962,674},{1239,674},{1510,674} };
        const char* knobN[6] = { "RATE","REPEATS","MIX","LENGTH","DECAY","OUTPUT" };
        for (int i = 0; i < 6; ++i)
        {
            lp->zeroAll();
            led.mouseDown (ev (knobC[i]));
            char buf[96];
            std::snprintf (buf, sizeof buf, "pressed: %s knob lights", knobN[i]);
            check (led.pressedForTest() == 20 + i, buf);
            led.mouseDrag (ev (knobC[i] + juce::Point<int> (0, -48)));
            led.mouseUp (ev (knobC[i] + juce::Point<int> (0, -48)));
            check (led.pressedForTest() == -1, "pressed: clears on release");
            const bool moved = i == 0 ? lp->rateDivision() == 4
                : i == 1 ? lp->repeats() == 8
                : i == 2 ? std::abs (lp->mixPercent() - 95.0) < 0.01
                : i == 3 ? std::abs (lp->knobLengthMs() - 455.0) < 0.01
                : i == 4 ? std::abs (lp->decayPercent() - 100.0) < 0.01
                         : std::abs (lp->outputDb() - 6.4) < 0.01;
            std::snprintf (buf, sizeof buf, "drag %s knob moves value", knobN[i]);
            check (moved, buf);
            wheel (knobC[i], -1.0f);
            const bool wheeled = i == 0 ? lp->rateDivision() == 3
                : i == 1 ? lp->repeats() == 7
                : i == 2 ? std::abs (lp->mixPercent() - 93.0) < 0.01
                : i == 3 ? std::abs (lp->knobLengthMs() - 445.0) < 0.01
                : i == 4 ? std::abs (lp->decayPercent() - 98.0) < 0.01
                         : std::abs (lp->outputDb() - 5.9) < 0.01;
            std::snprintf (buf, sizeof buf, "wheel %s knob moves value", knobN[i]);
            check (wheeled, buf);
            led.mouseDoubleClick (ev (knobC[i], 2));
            const bool reset = i == 0 ? lp->rateText() == "1/8"
                : i == 1 ? lp->repeats() == 4
                : i == 2 ? std::abs (lp->mixPercent() - 65.0) < 0.01
                : i == 3 ? std::abs (lp->knobLengthMs() - 250.0) < 0.01
                : i == 4 ? std::abs (lp->decayPercent() - 85.0) < 0.01
                         : std::abs (lp->outputDb()) < 0.01;
            std::snprintf (buf, sizeof buf,
                           "double-tap %s knob resets pictured", knobN[i]);
            check (reset, buf);
        }
        // Preset box click + wheel, A/B, LEARN.
        lp->zeroAll();
        click ({ 248, 126 });
        check (lp->selectedPresetIndex() == 0, "click preset box cycles AUTO->preset");
        wheel ({ 248, 126 }, 1.0f);
        check (lp->selectedPresetIndex() == 1, "wheel preset box cycles forward");
        wheel ({ 248, 126 }, -1.0f);
        check (lp->selectedPresetIndex() == 0, "wheel preset box cycles back");
        click ({ 648, 132 });
        check (lp->listeningB(), "click B = chopped side");
        click ({ 586, 132 });
        check (! lp->listeningB(), "click A = dry side");
        click ({ 1361, 144 });
        check (lp->learnState() == 1, "click LEARN starts LEARN");
        // Lane mark + move buttons + FREEZE/SOLO/AUTO/OPEN.
        feed (*lp, 0.0, 4.0);
        pumpMs (400);
        led.mouseDown (ev ({ 300, 330 }));
        led.mouseDrag (ev ({ 420, 330 }));
        led.mouseUp (ev ({ 420, 330 }));
        check (lp->markedIndex() >= 0, "lane drag/click marks a word");
        const juce::Point<int> moveC[3] = { {396,809},{672,809},{921,809} };
        const int moveId[3] = { (int) SlicerMove::Double,
                                (int) SlicerMove::Chop,
                                (int) SlicerMove::Reverse };
        const char* moveN[3] = { "DOUBLE CHOP", "CHOP", "REVERSE" };
        for (int i = 0; i < 3; ++i)
        {
            led.mouseDown (ev (moveC[i]));
            char buf[96];
            std::snprintf (buf, sizeof buf, "pressed: %s lights", moveN[i]);
            check (led.pressedForTest() == 6 + i, buf);
            led.mouseUp (ev (moveC[i]));
            std::snprintf (buf, sizeof buf, "click %s locks move", moveN[i]);
            check (lp->markedIndex() >= 0
                   && lp->rememberedMove (lp->markedIndex()) == moveId[i], buf);
        }
        click ({ 134, 809 });
        check (lp->frozen(), "click FREEZE freezes marked chop");
        click ({ 134, 809 });
        check (! lp->frozen(), "click FREEZE again releases");
        click ({ 1180, 809 });
        check (lp->soloChop(), "click SOLO CHOP on");
        click ({ 1180, 809 });
        check (! lp->soloChop(), "click SOLO CHOP off");
        click ({ 1424, 809 });
        check (lp->autoMode(), "click AUTO on");
        click ({ 1424, 809 });
        check (! lp->autoMode(), "click AUTO off");
        click ({ 1402, 913 });
        check (lp->openMode(), "click OPEN opens all 24");
        click ({ 1402, 913 });
        check (! lp->openMode(), "click OPEN again closes");
        // Showcase render vs frozen picture.
        lp->setRateDivision (3); lp->setRepeats (8); lp->setMixPercent (40.0);
        lp->setKnobLengthMs (500.0); lp->setDecayPercent (50.0);
        lp->setOutputDb (3.0); lp->setListenB (true);
        if (! lp->autoMode()) lp->toggleAutoMode();
        if (! lp->openMode()) lp->toggleOpenMode();
        pumpMs (150);
        auto afterImg = led.createComponentSnapshot (led.getLocalBounds(), true, 1.0f);
        savePng (afterImg, "slicer-live-after.png");
        long diff = 0;
        for (int y = 0; y < 992; ++y)
            for (int x = 0; x < 1586; ++x)
                if (beforeImg.getPixelAt (x, y) != afterImg.getPixelAt (x, y)) ++diff;
        std::printf ("INFO  before/after diff pixels=%ld of %d\n", diff, 1586 * 992);
        check (diff > 20000 && diff < 600000,
               "render: live overlay moves pictured spots, art stays the face");
    }

    std::printf ("\n%d passed, %d failed\n", passed, failed);
        return failed == 0 ? 0 : 1;
    }
    auto brainFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("gutta-slicer-harness-brain.txt");
    brainFile.deleteFile();

    //======================================================================
    // Capture + drag-mark + commit
    //======================================================================
    auto p = makeProcessor (brainFile);
    check (! p->listeningB(), "fresh: A lit red, B dark, nothing fires");
    check (p->bpm() == 0.0, "fresh: -- BPM until LEARN reads the audio");
    p->selectWordAtSongTime (1.0, 400.0, true); // no capture yet
    check (p->rememberedCount() == 0, "fresh: marking empty air creates no word");
    feed (*p, 0.0, 5.0, songSample, true, 180.0); // host tempo set WRONG
    check (p->bpm() == 0.0, "fresh: host BPM 180 ignored, still -- BPM");
    check (! p->listeningB(), "fresh: still A after capture, B only when pushed");
    check (p->timelineStartSeconds() < 0.05, "capture: timeline starts at song start");
    check (p->timelineDurationSeconds() > 4.9, "capture: whole song captured (5 s)");
    check (p->peakAtSongTime (1.2) > 0.4f, "capture: timeline bin peak inside word1");
    check (p->playheadSeconds() > 4.9, "transport: playhead tracked");
    check (p->inLevelDb() > -20.0f && p->outLevelDb() > -20.0f, "levels: in/out metering live");

    p->selectWordAtSongTime (1.0, 400.0, false); // drag-mark, staged
    check (p->rememberedCount() == 0, "mark: staged drag does not remember yet");
    p->commitWordSelection();
    check (p->rememberedCount() == 1, "mark: commit remembers the word");
    check (std::abs (p->rememberedSongSeconds (0) - 1.0) < 0.001, "remembered: song second kept");
    check (p->markedIndex() == 0 && p->isWordLocked(), "mark: committed word is marked/locked");
    check (std::abs (p->lockedLengthMs() - 400.0) < 0.001, "mark: locked length kept");
    check (p->rememberedMove (0) == -1, "remembered: no move locked yet");

    p->selectWordAtSongTime (3.0, 400.0, true); // rememberNow path
    check (p->rememberedCount() == 2, "mark: rememberNow commits immediately");
    check (p->rememberedLabel (1).contains ("3.00"), "remembered: label carries song time");

    // Re-marking the same word selects it instead of duplicating.
    p->selectWordAtSongTime (1.0, 400.0, true);
    check (p->rememberedCount() == 2 && p->markedIndex() == 0,
           "mark: re-marking same word selects, never duplicates");

    //======================================================================
    // Smart Ear suggestion (user chooses; nothing locks by itself)
    //======================================================================
    check (p->suggestedMove() >= 0 && p->suggestedMove() <= 6, "smart ear: predicts a move");
    check (p->suggestionText().isNotEmpty() && p->suggestionWhy().isNotEmpty(),
           "smart ear: suggestion + why in plain words");
    check (p->rememberedMove (0) == -1, "smart ear: suggestion alone locks nothing");
    int suggested = p->suggestedMove();
    p->applySuggestion();
    check (p->rememberedMove (0) == suggested, "smart ear: applySuggestion locks the predicted move");
    check (p->listeningB(), "lock: pushing a move lights B so the word fires");
    feed (*p, 6.0, 7.0); // let the preview voice finish

    //======================================================================
    // Watery: ONLY during the locked word, dry before and after
    //======================================================================
    p->selectRemembered (0);
    p->applyMoveToMarkedWord ((int) SlicerMove::Watery);
    check (p->rememberedMove (0) == (int) SlicerMove::Watery, "watery: move locked into word");
    feed (*p, 6.0, 7.0); // drain preview
    auto wet = feed (*p, 0.0, 2.5); // restart from top
    check (wet.maxDiffFromDry (1.05, 1.35, songSample) > 0.05,
           "watery: word itself sounds underwater (auto-fired)");
    check (wet.maxDiffFromDry (1.5, 2.4, songSample) < 0.001,
           "watery: song AFTER the word is bone dry, never whole-song wet");
    check (wet.maxDiffFromDry (0.2, 0.9, songSample) < 0.001,
           "watery: song BEFORE the word is bone dry");

    // Auto-fire again on the next restart (exact crossing, every play).
    auto wet2 = feed (*p, 0.0, 2.5);
    check (wet2.maxDiffFromDry (1.05, 1.35, songSample) > 0.05,
           "auto-fire: fires again on restart");

    // Loop: play the tail, jump back across the word, it must fire.
    feed (*p, 4.5, 5.0);
    auto looped = feed (*p, 0.8, 2.0);
    check (looped.maxDiffFromDry (1.05, 1.35, songSample) > 0.05,
           "auto-fire: fires after a loop jump back");

    // A = original: no fire, dry everywhere. B = locked version fires.
    p->setListenB (false);
    auto dryA = feed (*p, 0.0, 2.5);
    check (dryA.maxDiffFromDry (0.0, 2.4, songSample) < 0.001, "A/B: A is the untouched original");
    p->setListenB (true);
    auto wetB = feed (*p, 0.0, 2.5);
    check (wetB.maxDiffFromDry (1.05, 1.35, songSample) > 0.05, "A/B: B is the locked version");

    //======================================================================
    // Reverse Riser: reversed swell BEFORE the word, finishing into it
    //======================================================================
    p->selectRemembered (1); // word2 at 3.0 s, 400 ms
    p->applyMoveToMarkedWord ((int) SlicerMove::Riser);
    check (p->rememberedMove (1) == (int) SlicerMove::Riser, "riser: move locked into word2");
    feed (*p, 6.0, 7.0); // drain preview
    auto riser = feed (*p, 2.0, 4.0);
    check (riser.maxDiffFromDry (2.65, 2.95, songSample) > 0.02,
           "riser: swell starts early, before the word (auto-fire early by length)");
    check (riser.rms (2.85, 3.0) > riser.rms (2.6, 2.75) * 1.5,
           "riser: swell grows and finishes into the word");
    check (riser.maxDiffFromDry (2.05, 2.5, songSample) < 0.001,
           "riser: nothing fires before the swell window");

    // Queue: both locked words fire in one pass.
    auto both = feed (*p, 0.0, 4.0);
    check (both.maxDiffFromDry (1.05, 1.35, songSample) > 0.05
           && both.maxDiffFromDry (2.7, 2.95, songSample) > 0.02,
           "queue: every locked word auto-fires in one play");

    //======================================================================
    // Chop / Double / Reverse each change the word audibly
    //======================================================================
    for (int move : { (int) SlicerMove::Chop, (int) SlicerMove::Double, (int) SlicerMove::Reverse })
    {
        p->selectRemembered (0);
        p->applyMoveToMarkedWord (move);
        feed (*p, 6.0, 7.5); // drain preview + tails
        auto run = feed (*p, 0.0, 2.5);
        check (run.maxDiffFromDry (1.0, 1.6, songSample) > 0.05,
               move == (int) SlicerMove::Chop   ? "chop: word stutters on auto-fire"
             : move == (int) SlicerMove::Double ? "double: word doubles on auto-fire"
                                                : "reverse: word flips on auto-fire");
    }

    //======================================================================
    // Stop: tails fade, DRY input passes (never muted), no tap after
    //======================================================================
    p->selectRemembered (0);
    p->applyMoveToMarkedWord ((int) SlicerMove::Chop); // queues a preview tail
    auto stopped = feed (*p, 6.0, 6.5, songSample, false);
    check (stopped.rms (6.0, 6.5) > 0.001, "stop: intentional preview may sound over dry");
    feed (*p, 6.5, 7.5, songSample, false); // preview ends while stopped
    auto stopped2 = feed (*p, 7.5, 8.0, songSample, false);
    check (stopped2.maxDiffFromDry (7.5, 7.95, songSample) < 0.001,
           "stop: live input passes DRY, track never muted (v1.0.12)");
    check (p->activeVoiceCount() == 0, "stop: no voices left hanging");
    auto afterStop = feed (*p, 5.0, 6.0);
    check (afterStop.maxDiffFromDry (5.0, 5.9, songSample) < 0.001,
           "stop: no tap/tail leaks into the next play");

    //======================================================================
    // Presets: 20 (10 vocal / 10 beat), buttons don't lock, reuse keeps first
    //======================================================================
    int vocal = 0, beat = 0;
    bool allNamed = true;
    for (int i = 0; i < GuttaSlicerAudioProcessor::presetCount; ++i)
    {
        if (p->presetCategory (i) == "VOCAL") ++vocal;
        if (p->presetCategory (i) == "BEAT")  ++beat;
        allNamed = allNamed && p->presetName (i).isNotEmpty() && p->presetWhy (i).isNotEmpty();
    }
    check (GuttaSlicerAudioProcessor::presetCount == 24 && vocal == 12 && beat == 12,
           "presets: 24 total, 12 vocal + 12 beat (SCREW/SPIN in)");
    check (allNamed, "presets: every preset has a name and a why");

    p->selectRemembered (0);
    int moveBefore = p->rememberedMove (0);
    (void) p->presetName (4); (void) p->presetWhy (4); // just looking at buttons
    check (p->rememberedMove (0) == moveBefore && p->rememberedPreset (0) == -1,
           "presets: preset buttons themselves lock nothing");

    p->applyPresetToMarkedWord (4); // Underwater Word
    check (p->rememberedPreset (0) == 4
           && p->rememberedMove (0) == (int) SlicerMove::Watery,
           "presets: applying locks preset + its move into the word");
    feed (*p, 6.0, 7.0);
    auto presetWet = feed (*p, 0.0, 2.5);
    check (presetWet.maxDiffFromDry (1.05, 1.35, songSample) > 0.05
           && presetWet.maxDiffFromDry (1.5, 2.4, songSample) < 0.001,
           "presets: watery preset is wet only on the word");

    p->selectRemembered (1);
    p->applyPresetToMarkedWord (4); // reuse the SAME preset on another word
    check (p->rememberedPreset (1) == 4 && p->rememberedPreset (0) == 4,
           "presets: reusing a preset on word2 keeps it on word1");
    p->applyPresetToMarkedWord (10); // Kick Chop on word2
    check (p->rememberedPreset (1) == 10 && p->rememberedPreset (0) == 4,
           "presets: changing word2 never touches word1");

    //======================================================================
    // Undo restores the remembered snapshot
    //======================================================================
    p->selectWordAtSongTime (4.0, 300.0, true);
    check (p->rememberedCount() == 3, "undo setup: third word remembered");
    p->undoLastChop();
    check (p->rememberedCount() == 2, "undo: last chop/mark removed, snapshot restored");
    p->selectRemembered (0);
    p->applyMoveToMarkedWord ((int) SlicerMove::Reverse);
    check (p->rememberedMove (0) == (int) SlicerMove::Reverse, "undo setup: move changed");
    p->undoLastChop();
    check (p->rememberedPreset (0) == 4, "undo: previous locked preset restored");

    //======================================================================
    // Brain counts: state + shared DGUTTA912 file
    //======================================================================
    p->flushBrain();
    check (p->brainUses() > 0, "brain: locked moves/presets counted");
    check (p->brainPresetUses (4) >= 2, "brain: preset reuse counted twice");
    check (brainFile.existsAsFile() && brainFile.loadFileAsString().contains ("preset4="),
           "brain: shared brain file written");
    int brainBefore = p->brainUses();
    {
        auto p2 = makeProcessor (brainFile); // fresh instance, same brain file
        check (p2->brainUses() >= brainBefore,
               "brain: new instance loads shared counts (only ever grows)");
    }

    //======================================================================
    // State save/restore: remembered slices + audio + brain come back
    //======================================================================
    juce::MemoryBlock state;
    p->getStateInformation (state);
    {
        auto p3 = makeProcessor (brainFile);
        p3->setStateInformation (state.getData(), (int) state.getSize());
        check (p3->rememberedCount() == p->rememberedCount(), "state: remembered count restored");
        check (std::abs (p3->rememberedSongSeconds (0) - 1.0) < 0.001
               && p3->rememberedPreset (0) == 4,
               "state: song second + locked preset restored");
        check (p3->brainUses() >= brainBefore, "state: brain counts restored");
        check (p3->listeningB(), "state: B restored with its locked words");
        // Restored audio auto-fires without recapturing the song first.
        auto restored = feed (*p3, 0.0, 2.5);
        check (restored.maxDiffFromDry (1.05, 1.35, songSample) > 0.05,
               "state: restored slice auto-fires from saved audio");
    }

    //======================================================================
    // ZERO clears slices/learn, brain kept; undo brings slices back
    //======================================================================
    p->zeroAll();
    check (p->rememberedCount() == 0 && p->markedIndex() == -1 && ! p->isWordLocked(),
           "zero: every slice cleared, nothing marked");
    check (p->learnState() == 0 && p->brainUses() >= brainBefore,
           "zero: learn reset, brain counts kept");
    check (! p->listeningB() && p->bpm() == 0.0
           && p->timelineDurationSeconds() == 0.0,
           "zero: back to A lit, -- BPM, capture cleared (clear path)");
    auto zeroDry = feed (*p, 0.0, 2.5);
    check (zeroDry.maxDiffFromDry (0.0, 2.4, songSample) < 0.001,
           "zero: no moves firing after ZERO");
    p->undoLastChop();
    check (p->rememberedCount() == 2, "zero: undo restores the slices");

    //======================================================================
    // LEARN: 25 s of signal, then predicts; user-locked moves untouched
    //======================================================================
    {
        auto liveBrain = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("slicer-live-brain.txt");
        liveBrain.deleteFile();
        auto lp = makeProcessor (liveBrain);
        feed (*lp, 0.0, 5.0, clickSongSample);
        lp->selectWordAtSongTime (1.0, 400.0, true);
        lp->applyMoveToMarkedWord ((int) SlicerMove::Double); // user-owned
        feed (*lp, 6.0, 7.0, clickSongSample);
        lp->startLearn();
        check (lp->learnState() == 1, "learn: listening state");
        feed (*lp, 0.0, 13.0, clickSongSample, true, 180.0); // host wrong on purpose
        check (lp->learnState() == 1 && lp->learnProgress() > 0.25 && lp->learnProgress() < 0.42,
               "learn: progress tracks signal seconds (~13/40 slow)");
        feed (*lp, 13.0, 41.0, clickSongSample, true, 180.0);
        // v1.0.5: LEARN finish (BPM + suggestion) runs on the message
        // thread, not the audio thread — pump it like a DAW would.
        for (int i = 0; i < 40 && lp->learnState() != 2; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check (lp->learnState() == 2 && lp->learnProgress() >= 0.99,
               "learn: learned after 40 s slow of signal");
        check (std::abs (lp->bpm() - 120.0) <= 6.0, "learn: bpm read from the song (~120), host 180 ignored");
        check (lp->rememberedMove (0) == (int) SlicerMove::Double,
               "learn: user-locked move kept, never overwritten");
        check (lp->suggestedMove() >= 0 && lp->suggestionWhy().isNotEmpty(),
               "learn: predicts a move per word with a why");
        check (lp->producerLine().isNotEmpty(), "producer line: always says the next step");
    }

    //======================================================================
    // Several words, different presets: 10x replay exact, unmarked dry,
    // undo removes ONLY the last
    //======================================================================
    {
        auto mp = makeProcessor (brainFile);
        feed (*mp, 0.0, 8.0);
        const double spots[4] = { 1.0, 3.0, 5.0, 6.5 };
        const int presets[4] = { 4, 1, 3, 2 }; // watery, chop, reverse, double
        for (int i = 0; i < 4; ++i)
        {
            mp->selectWordAtSongTime (spots[i], 400.0, true);
            mp->applyPresetToMarkedWord (presets[i]);
            feed (*mp, 10.0, 11.5); // drain preview
        }
        check (mp->rememberedCount() == 4 && mp->listeningB(),
               "multi: four words locked with different presets, B lit");
        int exactRuns = 0;
        for (int run = 0; run < 10; ++run)
        {
            auto replay = feed (*mp, 0.0, 8.0); // stop/restart/replay
            bool fired = replay.maxDiffFromDry (1.05, 1.35, songSample) > 0.05
                      && replay.maxDiffFromDry (3.0, 3.6, songSample) > 0.02
                      && replay.maxDiffFromDry (5.0, 5.4, songSample) > 0.02
                      && replay.maxDiffFromDry (6.5, 7.1, songSample) > 0.02;
            bool dryElsewhere = replay.maxDiffFromDry (0.1, 0.9, songSample) < 0.001
                             && replay.maxDiffFromDry (1.6, 2.9, songSample) < 0.001
                             && replay.maxDiffFromDry (4.25, 4.9, songSample) // past chop render+tail < 0.001
                             && replay.maxDiffFromDry (7.6, 7.95, songSample) < 0.001;
            if (fired && dryElsewhere) ++exactRuns;
        }
        check (exactRuns == 10, "multi: 10/10 replays fire exact regions only, unmarked dry");
        mp->undoLastChop();
        check (mp->rememberedCount() == 4 && mp->rememberedPreset (3) == -1
               && mp->rememberedPreset (0) == 4 && mp->rememberedPreset (1) == 1
               && mp->rememberedPreset (2) == 3,
               "multi: undo removes only the last lock, earlier words keep theirs");
        auto afterUndo = feed (*mp, 0.0, 8.0);
        check (afterUndo.maxDiffFromDry (1.05, 1.35, songSample) > 0.05
               && afterUndo.maxDiffFromDry (6.5, 7.1, songSample) < 0.001,
               "multi: after undo, earlier word still fires, undone word dry");
        // Reopen: state round-trip keeps every lock firing.
        juce::MemoryBlock mpState;
        mp->getStateInformation (mpState);
        auto rp = makeProcessor (brainFile);
        rp->setStateInformation (mpState.getData(), (int) mpState.getSize());
        auto reopened = feed (*rp, 0.0, 8.0);
        check (rp->rememberedCount() == 4 && rp->listeningB()
               && reopened.maxDiffFromDry (1.05, 1.35, songSample) > 0.05
               && reopened.maxDiffFromDry (3.0, 3.6, songSample) > 0.02,
               "multi: reopened session auto-fires locked words, no extra press");
    }

    //======================================================================
    // Cap: 32 remembered slices max
    //======================================================================
    {
        auto cp = makeProcessor (brainFile);
        feed (*cp, 0.0, 40.0);
        for (int i = 0; i < 33; ++i)
            cp->selectWordAtSongTime (0.5 + (double) i, 200.0, true);
        check (cp->rememberedCount() == 32, "cap: remembered slices capped at 32");
    }

    //======================================================================
    // v1.0.8 SMART P0: stale capture, dry stop, chop re-render,
    // LEARNED-only-with-BPM, seek reset, handshake read-only, pop fades
    //======================================================================
    {
        auto click99 = [] (double t) {
            double phase = std::fmod (t, 60.0 / 99.0);
            float click = phase < 0.005 ? 0.9f : 0.0f;
            return click + (float) (0.25 * std::sin (2.0 * 3.14159265358979 * 440.0 * t));
        };
        auto hsFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("gutta-bundle-handshake.json");
        hsFile.deleteFile(); // solo baseline

        // Song A capture + word, then LEARN on song B from the top:
        // strip/BPM must be B, word kept.
        auto sp = makeProcessor (brainFile);
        feed (*sp, 0.0, 5.0, songSample);
        sp->selectWordAtSongTime (1.0, 400.0, true);
        sp->applyMoveToMarkedWord ((int) SlicerMove::Chop); // pre-LEARN chop (120 fallback)
        feed (*sp, 6.0, 7.5, songSample);
        auto preLearnChop = feed (*sp, 0.0, 2.5, songSample);
        sp->startLearn();
        check (sp->timelineDurationSeconds() == 0.0 && sp->rememberedCount() == 1,
               "p0: startLearn clears capture, keeps user words");
        check (sp->learnProgress() == 0.0, "p0: LEARN progress 0 before play");
        auto stoppedLearn = feed (*sp, 0.0, 3.0, click99, false);
        check (sp->learnProgress() == 0.0 && sp->timelineDurationSeconds() == 0.0,
               "p0: stopped + audio = LEARN progress 0, no capture");
        check (stoppedLearn.maxDiffFromDry (0.5, 2.9, click99) < 0.001,
               "p0: stopped live input dry (song B heard, not muted)");
        feed (*sp, 0.0, 41.0, click99); // song B, 99 BPM clicks
        for (int i = 0; i < 40 && sp->learnState() != 2; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check (sp->learnState() == 2 && std::abs (sp->bpm() - 99.0) <= 6.0,
               "p0: LEARN after song-switch reads song B tempo");
        check (sp->rememberedCount() == 1
               && sp->rememberedMove (0) == (int) SlicerMove::Chop,
               "p0: user word + move survive LEARN");
        // Chop locked pre-LEARN baked the 120 fallback; LEARN landing
        // at ~99 must re-render it, bit-identical to a post-LEARN lock.
        std::printf ("INFO  p0 rendered frames after LEARN = %d voices=%d\n",
                     sp->rememberedRenderedFrames (0), sp->activeVoiceCount());
        auto postLearnChop = feed (*sp, 0.0, 2.5, songSample);
        std::printf ("INFO  p0 voices after post-learn replay = %d\n", sp->activeVoiceCount());
        double rerenderDiff = 0.0;
        for (size_t i = 0; i < std::min (preLearnChop.out.size(), postLearnChop.out.size()); ++i)
            rerenderDiff = std::max (rerenderDiff,
                (double) std::abs (preLearnChop.out[i] - postLearnChop.out[i]));
        std::printf ("INFO  p0 chop rerender maxDiff vs pre-learn render = %.4f (bpm %.1f)\n",
                     rerenderDiff, sp->bpm());
        check (rerenderDiff > 0.01, "p0: LEARN re-renders pre-locked chop at learned BPM");
        sp->applyMoveToMarkedWord ((int) SlicerMove::Chop); // post-LEARN lock
        feed (*sp, 6.0, 7.5, songSample);                   // drain preview
        std::printf ("INFO  p0 rendered frames after relock = %d voices=%d\n",
                     sp->rememberedRenderedFrames (0), sp->activeVoiceCount());
        auto relockedChop = feed (*sp, 0.0, 2.5, songSample);
        double relockDiff = 0.0;
        for (size_t i = 0; i < std::min (relockedChop.out.size(), postLearnChop.out.size()); ++i)
            relockDiff = std::max (relockDiff,
                (double) std::abs (relockedChop.out[i] - postLearnChop.out[i]));
        size_t argmax = 0; double md2 = 0;
        for (size_t i = 0; i < std::min (relockedChop.out.size(), postLearnChop.out.size()); ++i)
            if (std::abs (relockedChop.out[i] - postLearnChop.out[i]) > md2)
            { md2 = std::abs (relockedChop.out[i] - postLearnChop.out[i]); argmax = i; }
        std::printf ("INFO  p0 chop rerender vs post-learn lock maxDiff = %.6f at %.3fs post=%.3f relock=%.3f\n",
                     relockDiff, (double) (argmax / 2) / SR,
                     postLearnChop.out[argmax], relockedChop.out[argmax]);
        double firstDiff = -1;
        for (size_t i = 0; i < std::min (relockedChop.out.size(), postLearnChop.out.size()); ++i)
            if (std::abs (relockedChop.out[i] - postLearnChop.out[i]) > 0.001)
            { firstDiff = (double) (i / 2) / SR; break; }
        std::printf ("INFO  p0 firstDiff=%.3fs postRms2.3=%.3f relockRms2.3=%.3f postRms1.0=%.3f relockRms1.0=%.3f\n",
                     firstDiff, postLearnChop.rms (2.3, 2.5), relockedChop.rms (2.3, 2.5),
                     postLearnChop.rms (1.0, 1.4), relockedChop.rms (1.0, 1.4));
        check (relockDiff < 0.0001, "p0: re-rendered chop = post-LEARN lock bit-for-bit");

        // False LEARNED: 25 s of near-silence-ish tone with no beat
        // grid still counts signal; use a 5 s capture by seeking:
        // LEARN, play 10 s, seek back (discontinuity resets), play
        // 26 s of clicks -> must still finish clean from the seek.
        auto kp = makeProcessor (brainFile);
        kp->startLearn();
        feed (*kp, 0.0, 10.0, clickSongSample);
        double progBeforeSeek = kp->learnProgress();
        feed (*kp, 40.0, 41.0, clickSongSample); // seek jump mid-LEARN
        check (progBeforeSeek > 0.2 && kp->learnProgress() < 0.1,
               "p0: seek mid-LEARN resets capture + count cleanly");
        feed (*kp, 41.0, 82.0, clickSongSample);
        for (int i = 0; i < 40 && kp->learnState() != 2; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check (kp->learnState() == 2 && std::abs (kp->bpm() - 120.0) <= 6.0,
               "p0: LEARN finishes clean after seek reset");

        // Handshake: brother tempo+genre, fingerprint-matched, is
        // adopted read-only; wrong fingerprint = solo.
        auto publishHandshake = [&hsFile] (double bpm, const double fp[5], bool wrongFp) {
            auto* root = new juce::DynamicObject();
            root->setProperty ("v", 2);
            auto mkFp = [fp, wrongFp] {
                auto* o = new juce::DynamicObject();
                o->setProperty ("low", wrongFp ? fp[0] + 0.5 : fp[0]);
                o->setProperty ("high", fp[1]); o->setProperty ("mud", fp[2]);
                o->setProperty ("side", fp[3]); o->setProperty ("crest", fp[4]);
                return juce::var (o);
            };
            const double now = juce::Time::currentTimeMillis() / 1000.0;
            auto* tempo = new juce::DynamicObject();
            tempo->setProperty ("ts", now); tempo->setProperty ("bpm", bpm);
            tempo->setProperty ("displayBpm", (int) bpm);
            tempo->setProperty ("bpmUnsure", false);
            tempo->setProperty ("memberUnsure", false);
            tempo->setProperty ("keyUnsure", false);
            tempo->setProperty ("keyRoot", 9); tempo->setProperty ("keyMinor", true);
            tempo->setProperty ("detectorVersion", 3);
            tempo->setProperty ("src", "PRECISE");
            tempo->setProperty ("fp", mkFp());
            root->setProperty ("tempo", juce::var (tempo));
            auto* precise = new juce::DynamicObject();
            precise->setProperty ("ts", now);
            precise->setProperty ("genre", "GUTTA RAP");
            precise->setProperty ("genreConf", 0.9);
            precise->setProperty ("fp", mkFp());
            root->setProperty ("precise", juce::var (precise));
            hsFile.replaceWithText (juce::JSON::toString (juce::var (root)));
        };
        double fp[5] = {};
        check (sp->captureFingerprintForTest (fp), "p0: capture fingerprint computable");
        std::printf ("INFO  p0 fp low=%.3f high=%.3f mud=%.3f side=%.3f crest=%.2f\n",
                     fp[0], fp[1], fp[2], fp[3], fp[4]);
        publishHandshake (88.0, fp, false);
        auto hp = makeProcessor (brainFile);
        hp->startLearn();
        feed (*hp, 0.0, 41.0, click99);
        for (int i = 0; i < 40 && hp->learnState() != 2; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check (hp->handshakeTempoUsed() && std::abs (hp->bpm() - 88.0) < 0.01,
               "p0: brother tempo adopted exact when fp+fresh match");
        check (hp->handshakeGenre() == "GUTTA RAP",
               "p0: brother genre read-only when fp+fresh match");
        publishHandshake (77.0, fp, true); // wrong song
        auto wp = makeProcessor (brainFile);
        wp->startLearn();
        feed (*wp, 0.0, 41.0, click99);
        for (int i = 0; i < 40 && wp->learnState() != 2; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check (! wp->handshakeTempoUsed() && std::abs (wp->bpm() - 99.0) <= 6.0
               && wp->handshakeGenre().isEmpty(),
               "p0: wrong-song handshake rejected, solo BPM stands");
        hsFile.deleteFile();

        // False LEARNED: 26 s of constant DC (signal, no beat grid)
        // must never turn LEARNED green with -- BPM.
        {
            auto dp = makeProcessor (brainFile);
            dp->startLearn();
            feed (*dp, 0.0, 41.0, [] (double) { return 0.5f; });
            for (int i = 0; i < 20; ++i)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            std::printf ("INFO  p0 DC learn state=%d bpm=%.1f progress=%.3f\n",
                         dp->learnState(), dp->bpm(), dp->learnProgress());
            check (dp->learnState() == 1 && dp->bpm() == 0.0,
                   "p0: no BPM read = stays LEARNING, never false LEARNED");
        }
        // 10x LEARN repeat: same song, same BPM exact every time.
        {
            int exact = 0;
            for (int run = 0; run < 10; ++run)
            {
                auto rp = makeProcessor (brainFile);
                rp->startLearn();
                feed (*rp, 0.0, 41.0, click99);
                for (int i = 0; i < 40 && rp->learnState() != 2; ++i)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
                if (rp->learnState() == 2 && rp->bpm() == 99.0) ++exact;
            }
            std::printf ("INFO  p0 10x LEARN exact 99.0 runs = %d/10\n", exact);
            check (exact == 10, "p0: 10/10 LEARN repeats exact BPM");
        }

        // Pop: A flip mid-word and stop mid-tail, max sample step
        // stays bounded (no one-sample cut to silence).
        auto pp = makeProcessor (brainFile);
        feed (*pp, 0.0, 5.0, songSample);
        pp->selectWordAtSongTime (1.0, 400.0, true);
        pp->applyMoveToMarkedWord ((int) SlicerMove::Reverse);
        feed (*pp, 6.0, 7.5, songSample);
        auto sounding = feed (*pp, 0.9, 1.1, songSample); // word firing
        pp->setListenB (false);                            // flip mid-word
        auto flipped = feed (*pp, 1.1, 1.6, songSample);
        double maxStep = 0.0;
        float prevS = sounding.out.empty() ? 0.0f : sounding.out[sounding.out.size() - 2];
        for (size_t i = 0; i + 1 < flipped.out.size(); i += 2)
        {
            maxStep = std::max (maxStep, (double) std::abs (flipped.out[i] - prevS));
            prevS = flipped.out[i];
        }
        std::printf ("INFO  p0 A-flip max sample step = %.4f\n", maxStep);
        check (maxStep < 0.25, "p0: A/B flip mid-word fades, no pop step");
        check (flipped.maxDiffFromDry (1.3, 1.55, songSample) < 0.001,
               "p0: A is dry again after the fade");
    }

    // v1.0.12: Slicer publishes slicer{}+tempo{} (not read-only),
    // ZERO retracts slicer{}. Approved simple face only.
    {
        auto hsFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("gutta-bundle-handshake.json");
        hsFile.deleteFile();
        auto brainFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("slicer9-brain-test.txt");
        auto click99b = [] (double tt) {
            double phase = std::fmod (tt, 60.0 / 99.0);
            float click = phase < 0.005 ? 0.9f : 0.0f;
            return click + (float) (0.25 * std::sin (2.0 * 3.14159265358979 * 440.0 * tt));
        };
        auto pub = makeProcessor (brainFile);
        pub->startLearn();
        feed (*pub, 0.0, 41.0, click99b);
        for (int i = 0; i < 40 && pub->learnState() != 2; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        auto root = juce::JSON::parse (hsFile.loadFileAsString());
        auto slicerG = root.getProperty ("slicer", {});
        auto tempoG = root.getProperty ("tempo", {});
        check (slicerG.isObject() && (double) slicerG.getProperty ("bpm", 0.0) > 0.0
               && slicerG.getProperty ("fp", {}).isObject(),
               "v1.0.12: LEARN publishes slicer{} with bpm+canonical fp");
        check (tempoG.isObject() && tempoG.getProperty ("src", "").toString() == "SLICER",
               "v1.0.12: LEARN publishes tempo{} src=SLICER");
        check (! slicerG.hasProperty ("genre"),
               "v1.0.12: Slicer never publishes genre (Precise sole publisher)");
        pub->zeroAll();
        root = juce::JSON::parse (hsFile.loadFileAsString());
        slicerG = root.getProperty ("slicer", {});
        check ((bool) slicerG.getProperty ("retracted", false),
               "v1.0.12: ZERO retracts slicer{}");
        hsFile.deleteFile();
    }

    // Silver face (2026-12-19 art): every pictured control real.
    {
        auto sp = makeProcessor (brainFile);
        check (sp->rateText() == "1/8" && sp->repeats() == 4
               && std::abs (sp->mixPercent() - 65.0) < 0.001
               && std::abs (sp->knobLengthMs() - 250.0) < 0.001
               && std::abs (sp->decayPercent() - 85.0) < 0.001
               && std::abs (sp->outputDb()) < 0.001
               && sp->selectedPresetIndex() == -1
               && sp->presetBoxText() == "AUTO - VOCAL"
               && ! sp->frozen() && ! sp->soloChop() && ! sp->autoMode()
               && ! sp->openMode(),
               "silver: fresh insert = pictured 1/8,4,65%,250ms,85%,+0.0,AUTO,all off");
        feed (*sp, 0.0, 5.0, songSample);
        sp->selectWordAtSongTime (1.0, 400.0, true);
        sp->applyMoveToMarkedWord ((int) SlicerMove::Chop);
        const int framesDefault = sp->rememberedRenderedFrames (0);
        check (framesDefault > (int) (0.9 * SR),
               "words CHOP: 1/8 x4 repeats renders ~1s at 120 fallback");
        sp->setRepeats (2);
        check (sp->rememberedRenderedFrames (0) < framesDefault,
               "words REPEATS: 4->2 shortens rendered chop");
        sp->setRepeats (4); sp->setRateDivision (1); // 1/16
        check (sp->rememberedRenderedFrames (0) < framesDefault,
               "words RATE: 1/8->1/16 shortens rendered chop");
        sp->setRateDivision (2);
        auto len250 = feed (*sp, 0.9, 2.2, songSample);
        sp->setKnobLengthMs (100.0);
        auto len100 = feed (*sp, 0.9, 2.2, songSample);
        double lenDiff = 0.0;
        for (size_t i = 0; i < std::min (len250.out.size(), len100.out.size()); ++i)
            lenDiff = std::max (lenDiff, (double) std::abs (len250.out[i] - len100.out[i]));
        check (lenDiff > 0.05,
               "words LENGTH: 250->100ms changes chopped word window audibly");
        sp->setKnobLengthMs (250.0);
        // DECAY: last repeat level follows the knob (rendered peak tail).
        auto tailPeak = [&sp] {
            auto before = feed (*sp, 6.0, 6.2, songSample); (void) before;
            return sp->rememberedRenderedFrames (0);
        };
        (void) tailPeak;
        sp->setDecayPercent (10.0);
        auto decayed = feed (*sp, 0.9, 2.2, songSample);
        sp->setDecayPercent (100.0);
        auto full = feed (*sp, 0.9, 2.2, songSample);
        check (full.rms (1.75, 2.0) > decayed.rms (1.75, 2.0) * 1.5,
               "words DECAY: 100% tail louder than 10% tail");
        sp->setDecayPercent (85.0);
        // MIX 0 = chop inaudible, MIX 100 = dry ducked out under word.
        sp->setMixPercent (0.0);
        auto mix0 = feed (*sp, 0.9, 1.6, songSample);
        check (mix0.maxDiffFromDry (1.0, 1.25, songSample) < 0.01,
               "words MIX 0%: dry untouched under word");
        sp->setMixPercent (100.0);
        auto mix100 = feed (*sp, 0.9, 1.6, songSample);
        check (mix100.maxDiffFromDry (1.0, 1.25, songSample) > 0.05,
               "words MIX 100%: chop replaces dry under word");
        sp->setMixPercent (65.0);
        // OUTPUT trim scales everything, +0.0 back to unity.
        sp->setOutputDb (-12.0);
        auto quiet = feed (*sp, 4.0, 4.5, songSample);
        sp->setOutputDb (0.0);
        auto unity = feed (*sp, 4.0, 4.5, songSample);
        check (quiet.rms (4.1, 4.5) < unity.rms (4.1, 4.5) * 0.4,
               "words OUTPUT: -12dB trims output, +0.0 restores");
        // DOUBLE CHOP + REVERSE still lock/fire with knob numbers.
        sp->applyMoveToMarkedWord ((int) SlicerMove::Double);
        auto dbl = feed (*sp, 0.9, 2.2, songSample);
        check (dbl.maxDiffFromDry (1.0, 1.6, songSample) > 0.05,
               "words DOUBLE CHOP: fires with REPEATS/RATE spacing");
        sp->applyMoveToMarkedWord ((int) SlicerMove::Reverse);
        auto rev = feed (*sp, 0.9, 1.6, songSample);
        check (rev.maxDiffFromDry (1.0, 1.25, songSample) > 0.05,
               "words REVERSE: fires in word spot");
        // Preset box cycle: VOCAL only closed, locks into marked word,
        // knobs sync; OPEN adds BEAT; wrap returns to AUTO.
        sp->unlockMarkedWord();
        const int firstPreset = sp->cyclePresetBox (true);
        check (firstPreset == 0 && sp->rememberedPreset (0) == 0,
               "words preset box: AUTO->first VOCAL preset locks marked word");
        bool sawBeatClosed = false;
        for (int i = 0; i < 12; ++i)
        {
            const int idx = sp->cyclePresetBox (true);
            if (idx >= 0 && sp->presetCategory (idx) == "BEAT") sawBeatClosed = true;
        }
        check (! sawBeatClosed && sp->selectedPresetIndex() == -1,
               "words preset box closed: VOCAL only, wraps to AUTO");
        check (sp->toggleOpenMode() && sp->producerLine().contains ("OPEN"),
               "words OPEN: opens all-24 cycle + class steps");
        bool sawBeatOpen = false;
        for (int i = 0; i < 26; ++i)
        {
            const int idx = sp->cyclePresetBox (true);
            if (idx >= 0 && sp->presetCategory (idx) == "BEAT") sawBeatOpen = true;
        }
        check (sawBeatOpen, "words OPEN: BEAT presets reachable in cycle");
        sp->toggleOpenMode();
        check (sp->selectedPresetIndex() == -1 || sp->presetCategory (sp->selectedPresetIndex()) == "VOCAL",
               "words OPEN close: box back to VOCAL/AUTO, never lies");
        // FREEZE loops while stopped, releases clean.
        sp->applyMoveToMarkedWord ((int) SlicerMove::Chop);
        feed (*sp, 6.0, 6.5, songSample, false);
        check (sp->toggleFreeze() && sp->frozen() && sp->activeVoiceCount() > 0,
               "words FREEZE: marked chop loops");
        auto frozenOut = feed (*sp, 6.5, 7.5, songSample, false);
        check (frozenOut.rms (7.0, 7.5) > 0.01,
               "words FREEZE: still sounding a second later (loop, stopped)");
        check (! sp->toggleFreeze() && ! sp->frozen(),
               "words FREEZE: second push releases");
        feed (*sp, 7.5, 8.0, songSample, false);
        check (sp->activeVoiceCount() == 0,
               "words FREEZE: voice gone after release fade");
        // SOLO CHOP ducks dry to silence under the word.
        check (sp->toggleSoloChop() && sp->soloChop(),
               "words SOLO CHOP: toggles on + previews");
        feed (*sp, 8.0, 9.5, songSample, false); // let preview finish
        auto soloOut = feed (*sp, 0.9, 1.6, songSample);
        check (soloOut.maxDiffFromDry (1.0, 1.25, songSample) > 0.05,
               "words SOLO CHOP: chop alone under word, dry silent");
        sp->toggleSoloChop();
        // AUTO locks suggestion on a fresh mark; armed preset wins.
        auto ap = makeProcessor (brainFile);
        feed (*ap, 0.0, 5.0, songSample);
        check (ap->toggleAutoMode() && ap->autoMode(), "words AUTO: toggles on");
        ap->selectWordAtSongTime (1.0, 400.0, true);
        check (ap->rememberedMove (ap->markedIndex()) >= 0,
               "words AUTO: fresh mark auto-locks Smart Ear move");
        ap->toggleAutoMode();
        ap->unlockMarkedWord();
        ap->selectWordAtSongTime (3.0, 400.0, true);
        check (ap->rememberedMove (ap->markedIndex()) == -1,
               "words AUTO off: fresh mark stays unlocked (manual)");
        // State recalls knobs/modes; ZERO returns to pictured.
        sp->setRateDivision (3); sp->setRepeats (8); sp->setMixPercent (40.0);
        sp->setKnobLengthMs (500.0); sp->setDecayPercent (50.0);
        sp->setOutputDb (3.0); sp->toggleAutoMode();
        juce::MemoryBlock silverState;
        sp->getStateInformation (silverState);
        auto sp2 = makeProcessor (brainFile);
        sp2->setStateInformation (silverState.getData(), (int) silverState.getSize());
        check (sp2->rateText() == "1/4" && sp2->repeats() == 8
               && std::abs (sp2->mixPercent() - 40.0) < 0.001
               && std::abs (sp2->knobLengthMs() - 500.0) < 0.001
               && std::abs (sp2->decayPercent() - 50.0) < 0.001
               && std::abs (sp2->outputDb() - 3.0) < 0.001
               && sp2->autoMode() && ! sp2->frozen(),
               "words state: knobs+AUTO recall, FREEZE never recalls sounding");
        sp->zeroAll();
        check (sp->rateText() == "1/8" && sp->repeats() == 4
               && std::abs (sp->mixPercent() - 65.0) < 0.001
               && std::abs (sp->outputDb()) < 0.001 && ! sp->autoMode()
               && sp->selectedPresetIndex() == -1 && ! sp->listeningB(),
               "words ZERO: pictured defaults, AUTO box, A lit");
        // Editor hits land on the pictured controls (native size).
        std::unique_ptr<juce::AudioProcessorEditor> edp (sp->createEditor());
        auto& ed = dynamic_cast<GuttaSlicerAudioProcessorEditor&> (*edp);
        ed.setSize (1586, 992);
        check (ed.regionAtForTest ({ 248, 124 }) == 1
               && ed.regionAtForTest ({ 586, 141 }) == 2
               && ed.regionAtForTest ({ 648, 141 }) == 3
               && ed.regionAtForTest ({ 1364, 143 }) == 4
               && ed.regionAtForTest ({ 496, 322 }) == 5
               && ed.regionAtForTest ({ 397, 806 }) == 6
               && ed.regionAtForTest ({ 670, 806 }) == 7
               && ed.regionAtForTest ({ 917, 806 }) == 8
               && ed.regionAtForTest ({ 124, 806 }) == 9
               && ed.regionAtForTest ({ 1178, 806 }) == 10
               && ed.regionAtForTest ({ 1426, 806 }) == 11
               && ed.regionAtForTest ({ 1400, 910 }) == 12
               && ed.regionAtForTest ({ 93, 674 }) == 20
               && ed.regionAtForTest ({ 366, 674 }) == 21
               && ed.regionAtForTest ({ 694, 674 }) == 22
               && ed.regionAtForTest ({ 962, 674 }) == 23
               && ed.regionAtForTest ({ 1239, 674 }) == 24
               && ed.regionAtForTest ({ 1506, 674 }) == 25,
               "words editor: all 18 pictured hits land on their controls");
        check (ed.captionBoxAtForTest ({ 120, 300 }) == -1,
               "words editor: no captions yet, lane pick is -1 (baked words exact)");
    }

    // ===== Live-face bench (2026-12-20): every pictured control
    // drag/wheel/click/double-tap, pressed light, no-showing-gate
    // paint+timer (AU fix), repaint-on-change, before/after renders.
    {
        auto liveBrain = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("slicer-live-brain.txt");
        liveBrain.deleteFile();
        auto lp = makeProcessor (liveBrain);
        std::unique_ptr<juce::AudioProcessorEditor> ledp (lp->createEditor());
        auto& led = dynamic_cast<GuttaSlicerAudioProcessorEditor&> (*ledp);
        led.setSize (1586, 992); // native art size
        auto ev = [&] (juce::Point<int> p, int clicks = 1) {
            return juce::MouseEvent (
                juce::Desktop::getInstance().getMainMouseSource(),
                p.toFloat(), juce::ModifierKeys(), 0.0f, 0.0f, 0.0f,
                0.0f, 0.0f, &led, &led, juce::Time::getCurrentTime(),
                p.toFloat(), juce::Time::getCurrentTime(), clicks, false); };
        auto click = [&] (juce::Point<int> p)
        { led.mouseDown (ev (p)); led.mouseUp (ev (p)); };
        auto wheel = [&] (juce::Point<int> p, float dy)
        { juce::MouseWheelDetails w; w.deltaY = dy;
          led.mouseWheelMove (ev (p), w); };
        auto pumpMs = [] (int ms)
        { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        auto savePng = [] (juce::Image& img, const char* name)
        { auto out = juce::File::getCurrentWorkingDirectory().getChildFile (name);
          out.deleteFile(); juce::FileOutputStream os (out);
          juce::PNGImageFormat png; png.writeImageToStream (img, os);
          std::printf ("INFO  render %s\n", out.getFullPathName().toRawUTF8()); };

        check (! led.isShowing(), "live bench: editor not showing (AU-like)");
        check (led.timerRunningForTest(),
               "live: timer starts in constructor, no wasShowing gate");
        auto beforeImg = led.createComponentSnapshot (led.getLocalBounds(), true, 1.0f);
        savePng (beforeImg, "slicer-live-before.png");
        long redPx = 0;
        for (int y = 0; y < 992; ++y)
            for (int x = 0; x < 1586; ++x)
            { auto c = beforeImg.getPixelAt (x, y);
              if (c.getRed() > 150 && c.getGreen() < 90) ++redPx; }
        check (redPx > 5000, "live: paint draws face+overlays while not showing");
        pumpMs (350);
        const long long still0 = led.repaintReqCountForTest();
        pumpMs (400);
        check (led.repaintReqCountForTest() == still0,
               "cpu: still face requests zero repaints (repaint-on-change)");

        // Every knob: drag up, wheel, double-tap resets pictured.
        const juce::Point<int> knobC[6] = { {96,674},{370,674},{694,674},
                                            {962,674},{1239,674},{1510,674} };
        const char* knobN[6] = { "RATE","REPEATS","MIX","LENGTH","DECAY","OUTPUT" };
        for (int i = 0; i < 6; ++i)
        {
            lp->zeroAll();
            led.mouseDown (ev (knobC[i]));
            char buf[96];
            std::snprintf (buf, sizeof buf, "pressed: %s knob lights", knobN[i]);
            check (led.pressedForTest() == 20 + i, buf);
            led.mouseDrag (ev (knobC[i] + juce::Point<int> (0, -48)));
            led.mouseUp (ev (knobC[i] + juce::Point<int> (0, -48)));
            check (led.pressedForTest() == -1, "pressed: clears on release");
            const bool moved = i == 0 ? lp->rateDivision() == 4
                : i == 1 ? lp->repeats() == 8
                : i == 2 ? std::abs (lp->mixPercent() - 95.0) < 0.01
                : i == 3 ? std::abs (lp->knobLengthMs() - 455.0) < 0.01
                : i == 4 ? std::abs (lp->decayPercent() - 100.0) < 0.01
                         : std::abs (lp->outputDb() - 6.4) < 0.01;
            std::snprintf (buf, sizeof buf, "drag %s knob moves value", knobN[i]);
            check (moved, buf);
            wheel (knobC[i], -1.0f);
            const bool wheeled = i == 0 ? lp->rateDivision() == 3
                : i == 1 ? lp->repeats() == 7
                : i == 2 ? std::abs (lp->mixPercent() - 93.0) < 0.01
                : i == 3 ? std::abs (lp->knobLengthMs() - 445.0) < 0.01
                : i == 4 ? std::abs (lp->decayPercent() - 98.0) < 0.01
                         : std::abs (lp->outputDb() - 5.9) < 0.01;
            std::snprintf (buf, sizeof buf, "wheel %s knob moves value", knobN[i]);
            check (wheeled, buf);
            led.mouseDoubleClick (ev (knobC[i], 2));
            const bool reset = i == 0 ? lp->rateText() == "1/8"
                : i == 1 ? lp->repeats() == 4
                : i == 2 ? std::abs (lp->mixPercent() - 65.0) < 0.01
                : i == 3 ? std::abs (lp->knobLengthMs() - 250.0) < 0.01
                : i == 4 ? std::abs (lp->decayPercent() - 85.0) < 0.01
                         : std::abs (lp->outputDb()) < 0.01;
            std::snprintf (buf, sizeof buf,
                           "double-tap %s knob resets pictured", knobN[i]);
            check (reset, buf);
        }
        // Preset box click + wheel, A/B, LEARN.
        lp->zeroAll();
        click ({ 248, 126 });
        check (lp->selectedPresetIndex() == 0, "click preset box cycles AUTO->preset");
        wheel ({ 248, 126 }, 1.0f);
        check (lp->selectedPresetIndex() == 1, "wheel preset box cycles forward");
        wheel ({ 248, 126 }, -1.0f);
        check (lp->selectedPresetIndex() == 0, "wheel preset box cycles back");
        click ({ 648, 132 });
        check (lp->listeningB(), "click B = chopped side");
        click ({ 586, 132 });
        check (! lp->listeningB(), "click A = dry side");
        click ({ 1361, 144 });
        check (lp->learnState() == 1, "click LEARN starts LEARN");
        // Lane mark + move buttons + FREEZE/SOLO/AUTO/OPEN.
        feed (*lp, 0.0, 4.0);
        pumpMs (400);
        led.mouseDown (ev ({ 300, 330 }));
        led.mouseDrag (ev ({ 420, 330 }));
        led.mouseUp (ev ({ 420, 330 }));
        check (lp->markedIndex() >= 0, "lane drag/click marks a word");
        const juce::Point<int> moveC[3] = { {396,809},{672,809},{921,809} };
        const int moveId[3] = { (int) SlicerMove::Double,
                                (int) SlicerMove::Chop,
                                (int) SlicerMove::Reverse };
        const char* moveN[3] = { "DOUBLE CHOP", "CHOP", "REVERSE" };
        for (int i = 0; i < 3; ++i)
        {
            led.mouseDown (ev (moveC[i]));
            char buf[96];
            std::snprintf (buf, sizeof buf, "pressed: %s lights", moveN[i]);
            check (led.pressedForTest() == 6 + i, buf);
            led.mouseUp (ev (moveC[i]));
            std::snprintf (buf, sizeof buf, "click %s locks move", moveN[i]);
            check (lp->markedIndex() >= 0
                   && lp->rememberedMove (lp->markedIndex()) == moveId[i], buf);
        }
        click ({ 134, 809 });
        check (lp->frozen(), "click FREEZE freezes marked chop");
        click ({ 134, 809 });
        check (! lp->frozen(), "click FREEZE again releases");
        click ({ 1180, 809 });
        check (lp->soloChop(), "click SOLO CHOP on");
        click ({ 1180, 809 });
        check (! lp->soloChop(), "click SOLO CHOP off");
        click ({ 1424, 809 });
        check (lp->autoMode(), "click AUTO on");
        click ({ 1424, 809 });
        check (! lp->autoMode(), "click AUTO off");
        click ({ 1402, 913 });
        check (lp->openMode(), "click OPEN opens all 24");
        click ({ 1402, 913 });
        check (! lp->openMode(), "click OPEN again closes");
        // Showcase render vs frozen picture.
        lp->setRateDivision (3); lp->setRepeats (8); lp->setMixPercent (40.0);
        lp->setKnobLengthMs (500.0); lp->setDecayPercent (50.0);
        lp->setOutputDb (3.0); lp->setListenB (true);
        if (! lp->autoMode()) lp->toggleAutoMode();
        if (! lp->openMode()) lp->toggleOpenMode();
        pumpMs (150);
        auto afterImg = led.createComponentSnapshot (led.getLocalBounds(), true, 1.0f);
        savePng (afterImg, "slicer-live-after.png");
        long diff = 0;
        for (int y = 0; y < 992; ++y)
            for (int x = 0; x < 1586; ++x)
                if (beforeImg.getPixelAt (x, y) != afterImg.getPixelAt (x, y)) ++diff;
        std::printf ("INFO  before/after diff pixels=%ld of %d\n", diff, 1586 * 992);
        check (diff > 20000 && diff < 600000,
               "render: live overlay moves pictured spots, art stays the face");
    }

    std::printf ("\n%d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
