// GUTTA SLICER v1.0.7 (simple) — bench harness.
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
        auto brain = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("gutta-slicer-harness-brain.txt");
        for (int run = 0; run < 3; ++run)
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
                reader->lengthInSamples, (juce::int64) (40.0 * fileSr));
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
            std::printf ("INFO  run %d hostBpm=%.0f learned=%.1f expected=%.1f+-%.1f\n",
                         run, hostBpm, proc->bpm(), expected, tolerance);
            check (proc->learnState() == 2
                   && std::abs (proc->bpm() - expected) <= tolerance,
                   "real song: LEARN BPM from audio, host tempo ignored");
            check (proc->timelineDurationSeconds() > 20.0,
                   "real song: waveform capture painted while playing");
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
    check (p->suggestedMove() >= 0 && p->suggestedMove() <= 4, "smart ear: predicts a move");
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
    // Stop: tails cleared, silence out, no tap on the next play
    //======================================================================
    p->selectRemembered (0);
    p->applyMoveToMarkedWord ((int) SlicerMove::Chop); // queues a preview tail
    auto stopped = feed (*p, 6.0, 6.5, songSample, false);
    check (stopped.rms (6.0, 6.5) > 0.001, "stop: intentional preview may sound over silence");
    feed (*p, 6.5, 7.5, songSample, false); // preview ends while stopped
    auto stopped2 = feed (*p, 7.5, 8.0, songSample, false);
    check (stopped2.rms (7.5, 8.0) < 0.0001, "stop: output is silence, tails cleared");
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
    check (GuttaSlicerAudioProcessor::presetCount == 20 && vocal == 10 && beat == 10,
           "presets: 20 total, 10 vocal + 10 beat");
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
        auto lp = makeProcessor (brainFile);
        feed (*lp, 0.0, 5.0, clickSongSample);
        lp->selectWordAtSongTime (1.0, 400.0, true);
        lp->applyMoveToMarkedWord ((int) SlicerMove::Double); // user-owned
        feed (*lp, 6.0, 7.0, clickSongSample);
        lp->startLearn();
        check (lp->learnState() == 1, "learn: listening state");
        feed (*lp, 0.0, 13.0, clickSongSample, true, 180.0); // host wrong on purpose
        check (lp->learnState() == 1 && lp->learnProgress() > 0.4 && lp->learnProgress() < 0.6,
               "learn: progress tracks signal seconds (~13/25)");
        feed (*lp, 13.0, 26.0, clickSongSample, true, 180.0);
        // v1.0.5: LEARN finish (BPM + suggestion) runs on the message
        // thread, not the audio thread — pump it like a DAW would.
        for (int i = 0; i < 40 && lp->learnState() != 2; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check (lp->learnState() == 2 && lp->learnProgress() >= 0.99,
               "learn: learned after 25 s of signal");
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

    std::printf ("\n%d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
