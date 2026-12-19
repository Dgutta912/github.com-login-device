// GUTTA SLICER v1.0.11 (simple) — fresh processor, written from spec 2026-12-18.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "BundleHandshake.h" // v2: Slicer publishes slicer{}+tempo, consumes tempo/genre fp+fresh
#include "CanonicalMeasure.h" // THE fingerprint definition (trio byte-identical)
#include <algorithm>
#include <cmath>

namespace
{
    const char* moveName (int move)
    {
        switch (move)
        {
            case 0: return "RISER";
            case 1: return "CHOP";
            case 2: return "DOUBLE";
            case 3: return "REVERSE";
            case 4: return "WATERY";
            default: return "NONE";
        }
    }

    float dbOf (float peak)
    {
        return peak > 0.00001f ? juce::Decibels::gainToDecibels (peak) : -100.0f;
    }

    int16_t toInt16 (float s)
    {
        return (int16_t) juce::jlimit (-32768, 32767, (int) std::lround (juce::jlimit (-1.0f, 1.0f, s) * 32767.0f));
    }
}

//==============================================================================
// 20 presets: 10 VOCAL + 10 BEAT. A preset is just a saved set of move
// parameters; applying one locks those parameters into the marked word only.
const SlicerPreset& GuttaSlicerAudioProcessor::preset (int index)
{
    static const SlicerPreset presets[presetCount] =
    {
        // name               why                                                        category  move                 rep  rate  decay reverb watery rev    mult
        { "Reverse Riser",   "The word swells backwards and lands right into itself.",  "VOCAL",  SlicerMove::Riser,   1,  1.0,  1.00, 0.20,  0.00,  true,  1.00 },
        { "Word Chop x4",    "The front of the word stutters four times, classic chop.", "VOCAL",  SlicerMove::Chop,    4,  0.5,  0.75, 0.10,  0.00,  false, 1.00 },
        { "Double Tap",      "Say it, then say it again right behind itself.",           "VOCAL",  SlicerMove::Double,  2,  1.0,  0.70, 0.15,  0.00,  false, 1.00 },
        { "Backwards Word",  "The word flips backwards in its own spot.",                "VOCAL",  SlicerMove::Reverse, 1,  1.0,  1.00, 0.20,  0.00,  true,  1.00 },
        { "Underwater Word", "Only this word goes underwater, the song stays dry.",      "VOCAL",  SlicerMove::Watery,  1,  1.0,  1.00, 0.20,  0.85,  false, 1.00 },
        { "Stutter Run",     "Eight fast chops that run down like a drum fill.",         "VOCAL",  SlicerMove::Chop,    8,  0.25, 0.85, 0.10,  0.00,  false, 1.00 },
        { "Echo Double",     "The word repeats softer and softer behind itself.",        "VOCAL",  SlicerMove::Double,  3,  1.0,  0.55, 0.35,  0.00,  false, 1.00 },
        { "Ghost Reverse",   "Backwards word with a long ghost tail of reverb.",         "VOCAL",  SlicerMove::Reverse, 1,  1.0,  0.90, 0.55,  0.00,  true,  0.95 },
        { "Deep Water",      "Full underwater on this one word, nothing else wet.",      "VOCAL",  SlicerMove::Watery,  1,  1.0,  1.00, 0.35,  1.00,  false, 1.00 },
        { "Swell In",        "A soft reversed swell that breathes into the word.",       "VOCAL",  SlicerMove::Riser,   1,  1.0,  1.00, 0.40,  0.00,  true,  0.90 },
        { "Kick Chop",       "The hit chops four times on the beat.",                    "BEAT",   SlicerMove::Chop,    4,  0.5,  0.80, 0.05,  0.00,  false, 1.00 },
        { "Snare Double",    "One hit, then its echo hit right behind it.",              "BEAT",   SlicerMove::Double,  2,  1.0,  0.65, 0.10,  0.00,  false, 1.00 },
        { "Hat Stutter",     "Sixteen tiny repeats, like a hat roll.",                   "BEAT",   SlicerMove::Chop,    16, 0.125,0.90, 0.05,  0.00,  false, 0.95 },
        { "Beat Reverse",    "The hit sucks backwards into the next beat.",              "BEAT",   SlicerMove::Reverse, 1,  1.0,  1.00, 0.15,  0.00,  true,  1.00 },
        { "Underwater Beat", "Only this hit goes underwater, the groove stays dry.",     "BEAT",   SlicerMove::Watery,  1,  1.0,  1.00, 0.15,  0.70,  false, 1.00 },
        { "Drop Riser",      "A reversed swell that builds and drops into the hit.",     "BEAT",   SlicerMove::Riser,   1,  1.0,  1.00, 0.25,  0.00,  true,  1.05 },
        { "Boom Double",     "The low hit doubles up bigger and heavier.",               "BEAT",   SlicerMove::Double,  2,  1.0,  0.75, 0.20,  0.00,  false, 1.15 },
        { "Roll Chop",       "Eight chops rolling forward without fading.",              "BEAT",   SlicerMove::Chop,    8,  0.25, 0.95, 0.05,  0.00,  false, 1.00 },
        { "Tape Flip",       "Like flipping the tape backwards on this one hit.",        "BEAT",   SlicerMove::Reverse, 1,  1.0,  0.95, 0.30,  0.00,  true,  0.95 },
        { "Wet Beat Wash",   "A watery wash on this hit only, then dry again.",          "BEAT",   SlicerMove::Watery,  1,  1.0,  1.00, 0.50,  0.55,  false, 1.00 },
    };
    return presets[juce::jlimit (0, presetCount - 1, index)];
}

//==============================================================================
GuttaSlicerAudioProcessor::GuttaSlicerAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    brainMoves.fill (0);
    brainPresets.fill (0);
    brainFile = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                    .getChildFile ("DGUTTA912").getChildFile ("GuttaBrain.txt");
    syncBrainFile();          // merge whatever the shared brain already knows
    startTimer (100);         // message thread: LEARN finish (BPM/suggestion) + brain sync
}

GuttaSlicerAudioProcessor::~GuttaSlicerAudioProcessor()
{
    stopTimer();
    syncBrainFile();
}

void GuttaSlicerAudioProcessor::prepareToPlay (double newSampleRate, int)
{
    const juce::ScopedLock sl (lock);
    if (std::abs (newSampleRate - sampleRate) > 1.0)
    {
        sampleRate = newSampleRate;
        capture.clear(); bins.clear(); captureStartSec = -1.0; nextCaptureSec = -1.0;
        for (auto& r : remembered) renderRemembered (r);
    }
    // Preallocate the whole 8-minute capture + peak bins + voices here,
    // on the message thread, so processBlock never allocates growing
    // them (no vector-doubling copies of up to ~92 MB on the audio thread).
    capture.reserve ((size_t) (maxCaptureSeconds * sampleRate) * 2);
    bins.reserve ((size_t) (maxCaptureSeconds * sampleRate) / (size_t) binFrames + 1);
    voices.reserve (64);
    voices.clear();
    prevSongSec = -1.0;
    wasPlaying = false;
}

void GuttaSlicerAudioProcessor::releaseResources() {}

juce::AudioProcessorEditor* GuttaSlicerAudioProcessor::createEditor() { return new GuttaSlicerAudioProcessorEditor (*this); }

//==============================================================================
// Brain: move/preset use counts. Kept in plugin state AND in the shared
// DGUTTA912 brain file, merged by max so counts only ever grow across
// instances/plugins. All file work happens on the message thread (timer).
void GuttaSlicerAudioProcessor::timerCallback()
{
    // LEARN finish work (BPM estimate + suggestion refresh) runs here on
    // the message thread, never on the audio thread.
    if (learnFinishPending.exchange (false))
    {
        const juce::ScopedLock sl (lock);
        if (learnStateAtomic.load() == 1)
        {
            // v1.0.8 SMART P0: LEARNED only with a real BPM read.
            // No read (short/silent capture) = stay listening, count
            // restarts, capture keeps growing. Never a false green.
            double est = estimateBpmFromCapture();
            brotherGenre.clear();
            brotherTempoUsed = false;
            if (est > 0.0)
            {
                // Hand-to-hand, read-only: brother tempo/genre count
                // ONLY fresh (readGroup) + fingerprint-matched to THIS
                // capture. Absent/wrong song = solo BPM, untouched.
                double fpv[5];
                if (captureFingerprint (fpv))
                {
                    gutta_hs::Fingerprint mine;
                    mine.low = fpv[0]; mine.high = fpv[1]; mine.mud = fpv[2];
                    mine.side = fpv[3]; mine.crest = fpv[4]; mine.present = true;
                    auto tempoGroup = gutta_hs::readGroup ("tempo");
                    const bool tempoFpOk = tempoGroup.isObject()
                        && gutta_hs::fpMatch (mine, gutta_hs::fpFrom (tempoGroup));
                    gutta::TempoKey local;
                    local.valid = true; local.bpm = (float) est;
                    local.displayBpm = (int) std::lround (est);
                    local.bpmUnsure = local.memberUnsure = local.keyUnsure = true;
                    auto hs = gutta_hs::readTempo (tempoFpOk);
                    auto reconciled = gutta::reconcileTempoKey (
                        local, hs, gutta_hs::nowSec(), "SLICER");
                    if (reconciled.source == 1 && reconciled.bpm > 0.0f)
                    {
                        est = reconciled.bpm; // sure brother read, exact
                        brotherTempoUsed = true;
                    }
                    auto preciseGroup = gutta_hs::readGroup ("precise");
                    if (preciseGroup.isObject()
                        && gutta_hs::fpMatch (mine, gutta_hs::fpFrom (preciseGroup)))
                    {
                        const double conf = (double) preciseGroup.getProperty ("genreConf", 1.0);
                        auto genre = preciseGroup.getProperty ("genre", "").toString();
                        if (genre.isNotEmpty() && std::isfinite (conf) && conf >= 0.5)
                            brotherGenre = genre;
                    }
                }
                learnedBpm.store (est);
                learnStateAtomic.store (2);
                // v1.0.11: Slicer is a full Lego, not read-only. Publish
                // slicer{} + tempo{} with canonical fp (never genre:
                // Precise is sole genre publisher). Unsure flags stay
                // honest: Slicer BPM is an audio estimate, key unread.
                {
                    double fpv2[5];
                    gutta_hs::Fingerprint mine2;
                    if (captureFingerprint (fpv2))
                    {
                        mine2.low = fpv2[0]; mine2.high = fpv2[1]; mine2.mud = fpv2[2];
                        mine2.side = fpv2[3]; mine2.crest = fpv2[4]; mine2.present = true;
                    }
                    auto* o = new juce::DynamicObject();
                    o->setProperty ("bpm", est);
                    o->setProperty ("bpmUnsure", true);
                    o->setProperty ("keyRoot", -1);
                    o->setProperty ("keyUnsure", true);
                    o->setProperty ("words", (int) remembered.size());
                    if (mine2.present) o->setProperty ("fp", gutta_hs::fpVar (mine2));
                    gutta_hs::publishGroup ("slicer", o);
                    gutta::TempoKey tk;
                    tk.valid = est > 20.0; tk.bpm = (float) est;
                    tk.displayBpm = (int) std::lround (est);
                    tk.bpmUnsure = tk.memberUnsure = tk.keyUnsure = true;
                    tk.keyRoot = -1;
                    if (tk.valid) gutta_hs::setTempo (tk, "SLICER", mine2);
                }
                // Chop slices baked before LEARN (silent 120 fallback)
                // re-render at the learned BPM: same word+preset, same
                // sound, whatever order the buttons were pushed.
                for (auto& r : remembered) renderRemembered (r);
                refreshSuggestion();
            }
            else
            {
                learnSignalSeconds.store (0.0);
                learnProgressAtomic.store (0.0);
            }
        }
    }
    if (++brainTickCount >= 20) // brain file sync ~every 2 s, as before
    {
        brainTickCount = 0;
        if (brainDirty || (brainFile.existsAsFile()
                            && brainFile.getLastModificationTime().toMilliseconds() != brainFileSeenMtime))
            syncBrainFile();
    }
}

void GuttaSlicerAudioProcessor::flushBrain() { syncBrainFile(); }

void GuttaSlicerAudioProcessor::setBrainFileForTest (const juce::File& file)
{
    brainFile = file;
    brainFileSeenMtime = 0;
    syncBrainFile();
}

void GuttaSlicerAudioProcessor::syncBrainFile()
{
    if (brainFile == juce::File()) return;

    if (brainFile.existsAsFile())
    {
        for (auto& line : juce::StringArray::fromLines (brainFile.loadFileAsString()))
        {
            auto key = line.upToFirstOccurrenceOf ("=", false, false).trim();
            int value = line.fromFirstOccurrenceOf ("=", false, false).getIntValue();
            if (key.startsWith ("move"))
            {
                int i = key.substring (4).getIntValue();
                if (i >= 0 && i < 5) brainMoves[(size_t) i] = std::max (brainMoves[(size_t) i], value);
            }
            else if (key.startsWith ("preset"))
            {
                int i = key.substring (6).getIntValue();
                if (i >= 0 && i < presetCount) brainPresets[(size_t) i] = std::max (brainPresets[(size_t) i], value);
            }
        }
    }

    brainFile.getParentDirectory().createDirectory();
    juce::String out;
    for (int i = 0; i < 5; ++i)           out << "move"   << i << "=" << brainMoves[(size_t) i]   << "\n";
    for (int i = 0; i < presetCount; ++i) out << "preset" << i << "=" << brainPresets[(size_t) i] << "\n";
    if (brainFile.replaceWithText (out))
    {
        brainDirty = false;
        brainFileSeenMtime = brainFile.getLastModificationTime().toMilliseconds();
    }
}

int GuttaSlicerAudioProcessor::brainUses() const
{
    int total = 0;
    for (int n : brainMoves)   total += n;
    for (int n : brainPresets) total += n;
    return total;
}

int GuttaSlicerAudioProcessor::brainMoveUses (int move) const
{
    return (move >= 0 && move < 5) ? brainMoves[(size_t) move] : 0;
}

int GuttaSlicerAudioProcessor::brainPresetUses (int p) const
{
    return (p >= 0 && p < presetCount) ? brainPresets[(size_t) p] : 0;
}

//==============================================================================
// Simple getters for the editor
int GuttaSlicerAudioProcessor::rememberedCount() const
{
    const juce::ScopedLock sl (lock);
    return (int) remembered.size();
}

double GuttaSlicerAudioProcessor::rememberedSongSeconds (int i) const
{
    const juce::ScopedLock sl (lock);
    return (i >= 0 && i < (int) remembered.size()) ? remembered[(size_t) i].songSec : -1.0;
}

int GuttaSlicerAudioProcessor::rememberedMove (int i) const
{
    const juce::ScopedLock sl (lock);
    return (i >= 0 && i < (int) remembered.size()) ? remembered[(size_t) i].move : -1;
}

double GuttaSlicerAudioProcessor::rememberedLengthMs (int i) const
{
    const juce::ScopedLock sl (lock);
    return (i >= 0 && i < (int) remembered.size()) ? remembered[(size_t) i].lenMs : 0.0;
}

int GuttaSlicerAudioProcessor::rememberedPreset (int i) const
{
    const juce::ScopedLock sl (lock);
    return (i >= 0 && i < (int) remembered.size()) ? remembered[(size_t) i].preset : -1;
}

juce::String GuttaSlicerAudioProcessor::rememberedLabel (int i) const
{
    const juce::ScopedLock sl (lock);
    if (i < 0 || i >= (int) remembered.size()) return {};
    auto& r = remembered[(size_t) i];
    juce::String s = r.label;
    if (r.move >= 0)   s << " - " << moveName (r.move);
    if (r.preset >= 0) s << " (" << preset (r.preset).name << ")";
    return s;
}

void GuttaSlicerAudioProcessor::selectRemembered (int i)
{
    const juce::ScopedLock sl (lock);
    if (i >= 0 && i < (int) remembered.size())
    {
        marked = i;
        refreshSuggestion();
    }
}

double GuttaSlicerAudioProcessor::timelineStartSeconds() const
{
    const juce::ScopedLock sl (lock);
    return captureStartSec >= 0.0 ? captureStartSec : 0.0;
}

double GuttaSlicerAudioProcessor::timelineEndSeconds() const
{
    const juce::ScopedLock sl (lock);
    if (captureStartSec < 0.0) return 0.0;
    return captureStartSec + (double) (capture.size() / 2) / sampleRate;
}

double GuttaSlicerAudioProcessor::timelineDurationSeconds() const
{
    return timelineEndSeconds() - timelineStartSeconds();
}

double GuttaSlicerAudioProcessor::playheadSeconds() const { return playheadSec.load(); }

float GuttaSlicerAudioProcessor::peakAtSongTime (double songSeconds) const
{
    const juce::ScopedLock sl (lock);
    if (captureStartSec < 0.0) return 0.0f;
    auto frame = (juce::int64) std::llround ((songSeconds - captureStartSec) * sampleRate);
    if (frame < 0) return 0.0f;
    auto bin = (size_t) (frame / binFrames);
    return bin < bins.size() ? bins[bin] : 0.0f;
}

int    GuttaSlicerAudioProcessor::learnState()    const { return learnStateAtomic.load(); }
double GuttaSlicerAudioProcessor::learnProgress() const { return learnProgressAtomic.load(); }
float  GuttaSlicerAudioProcessor::inLevelDb()     const { return inDb.load(); }
float  GuttaSlicerAudioProcessor::outLevelDb()    const { return outDb.load(); }
bool   GuttaSlicerAudioProcessor::listeningB()    const { return listenB.load(); }

double GuttaSlicerAudioProcessor::bpm() const
{
    // v1.0.7: BPM comes from the AUDIO only. The host tempo (LUNA's
    // 120 default included) is never read, never shown. 0 = LEARN
    // has not read the song yet; the face shows "-- BPM".
    return learnedBpm.load();
}

bool GuttaSlicerAudioProcessor::captureFingerprint (double out[5]) const
{
    // INTEGRATION (SMART P0): THE fingerprint is the trio
    // CanonicalMeasure.h maths (byte-identical copy in this folder):
    // 7-band BP shares over the programme-gated canonical window,
    // fpLow = fourth-root low share, fpHigh/fpMud band shares,
    // fpSide side share, fpCrest origCrest. Slicer recomputes it
    // from its own stored capture (message thread, LEARN finish),
    // so its fp is on Precise's scale and fpMatch can actually
    // engage (its old low-pass ratio read low 0.283 on clicks vs
    // Precise canonical low ~0.889 on Made: fail-safe solo forever).
    // Capture/words/BPM/face untouched; mismatch still = solo.
    const auto frames = (juce::int64) (capture.size() / 2);
    if (frames < (juce::int64) (4.0 * sampleRate)) return false;
    gutta_canon::Measure canon;
    canon.prepare (sampleRate);
    float bufL[4096], bufR[4096];
    for (juce::int64 pos = 0; pos < frames && ! canon.isDone(); )
    {
        const int n = (int) std::min<juce::int64> (4096, frames - pos);
        for (int i = 0; i < n; ++i)
        {
            bufL[i] = capture[(size_t) (pos + i) * 2] / 32768.0f;
            bufR[i] = capture[(size_t) (pos + i) * 2 + 1] / 32768.0f;
        }
        canon.feed (bufL, bufR, n);
        pos += n;
    }
    const auto r = canon.read();
    if (! r.valid || r.signalSec < 4.0) return false;
    out[0] = r.fpLow; out[1] = r.fpHigh; out[2] = r.fpMud;
    out[3] = r.fpSide; out[4] = r.fpCrest;
    for (int i = 0; i < 5; ++i) if (! std::isfinite (out[i]) || out[i] < 0.0) return false;
    return true;
}

bool GuttaSlicerAudioProcessor::captureFingerprintForTest (double out[5]) const
{
    const juce::ScopedLock sl (lock);
    return captureFingerprint (out);
}

juce::String GuttaSlicerAudioProcessor::handshakeGenre() const
{
    const juce::ScopedLock sl (lock);
    return brotherGenre;
}

int GuttaSlicerAudioProcessor::rememberedRenderedFrames (int i) const
{
    const juce::ScopedLock sl (lock);
    return (i >= 0 && i < (int) remembered.size())
        ? (int) (remembered[(size_t) i].rendered.size() / 2) : 0;
}

bool GuttaSlicerAudioProcessor::handshakeTempoUsed() const
{
    const juce::ScopedLock sl (lock);
    return brotherTempoUsed;
}

void GuttaSlicerAudioProcessor::fadeVoicesOut (bool previewsToo)
{
    for (auto& v : voices)
        if (previewsToo || ! v.preview) v.dying = true;
}

int GuttaSlicerAudioProcessor::markedIndex() const
{
    const juce::ScopedLock sl (lock);
    return marked;
}

bool GuttaSlicerAudioProcessor::isWordLocked() const
{
    const juce::ScopedLock sl (lock);
    return marked >= 0 && marked < (int) remembered.size();
}

double GuttaSlicerAudioProcessor::lockedLengthMs() const
{
    const juce::ScopedLock sl (lock);
    return isWordLocked() ? remembered[(size_t) marked].lenMs : 0.0;
}

int GuttaSlicerAudioProcessor::activeVoiceCount() const
{
    const juce::ScopedLock sl (lock);
    return (int) voices.size();
}

juce::String GuttaSlicerAudioProcessor::presetName     (int i) const { return preset (i).name; }
juce::String GuttaSlicerAudioProcessor::presetWhy      (int i) const { return preset (i).why; }
juce::String GuttaSlicerAudioProcessor::presetCategory (int i) const { return preset (i).category; }

juce::String GuttaSlicerAudioProcessor::producerLine() const
{
    const juce::ScopedLock sl (lock);
    if (learnStateAtomic.load() == 1)
        return "LEARN is listening to the song... "
             + juce::String (juce::roundToInt (learnProgressAtomic.load() * 100.0)) + "%";
    if (captureStartSec < 0.0 || capture.empty())
        return "Press LEARN, then play the whole song once from the top.";
    if (marked < 0 || marked >= (int) remembered.size())
        return "Drag across one word on the timeline to mark it.";
    auto& r = remembered[(size_t) marked];
    if (r.move < 0)
        return "Word locked at " + juce::String (r.songSec, 2)
             + "s. Pick a move, or tap Smart Ear and I will suggest one.";
    return juce::String (moveName (r.move)) + " locked on the word at "
         + juce::String (r.songSec, 2) + "s. It fires itself every play.";
}

//==============================================================================
// Marking + locking
void GuttaSlicerAudioProcessor::pushUndo()
{
    undoStack.push_back ({ remembered, marked });
    if (undoStack.size() > 32) undoStack.erase (undoStack.begin());
}

void GuttaSlicerAudioProcessor::undoLastChop()
{
    const juce::ScopedLock sl (lock);
    if (undoStack.empty()) return;
    remembered = undoStack.back().remembered;
    marked     = undoStack.back().marked;
    undoStack.pop_back();
    voices.clear();
    refreshSuggestion();
}

void GuttaSlicerAudioProcessor::zeroAll()
{
    const juce::ScopedLock sl (lock);
    pushUndo(); // ZERO is undoable, brain counts are kept
    remembered.clear();
    marked = -1;
    pendingSec = -1.0; pendingLenMs = 0.0;
    voices.clear();
    suggestionMove = -1; suggestionWhyText.clear();
    learnFinishPending.store (false);
    learnStateAtomic.store (0);
    learnProgressAtomic.store (0.0);
    learnSignalSeconds.store (0.0);
    brotherGenre.clear(); brotherTempoUsed = false;
    gutta_hs::retractGroup ("slicer"); // ZERO retracts own group
    // ZERO = A lit red, B dark, no BPM, no capture: relearn from start.
    // This is also the clear path when the plugin was inserted mid-song
    // or at the end and the strip holds only a tail (or nothing).
    listenB.store (false);
    learnedBpm.store (0.0);
    capture.clear();
    bins.clear();
    captureStartSec = -1.0;
    nextCaptureSec = -1.0;
}

void GuttaSlicerAudioProcessor::setListenB (bool listenToB)
{
    listenB.store (listenToB);
    if (! listenToB)
    {
        const juce::ScopedLock sl (lock);
        fadeVoicesOut (true); // A = original; tails fade 5 ms, no pop cut
    }
}

bool GuttaSlicerAudioProcessor::extractWordAudio (double songSec, double lenMs,
                                                  std::vector<int16_t>& out) const
{
    auto frames = std::max (1, (int) std::llround (lenMs * 0.001 * sampleRate));
    out.assign ((size_t) frames * 2, 0);
    if (captureStartSec < 0.0) return false;
    auto startFrame = (juce::int64) std::llround ((songSec - captureStartSec) * sampleRate);
    auto captureFrames = (juce::int64) (capture.size() / 2);
    bool any = false;
    for (int i = 0; i < frames; ++i)
    {
        auto src = startFrame + i;
        if (src >= 0 && src < captureFrames)
        {
            out[(size_t) i * 2]     = capture[(size_t) src * 2];
            out[(size_t) i * 2 + 1] = capture[(size_t) src * 2 + 1];
            any = true;
        }
    }
    return any;
}

void GuttaSlicerAudioProcessor::selectWordAtSongTime (double songSeconds, double lengthMs, bool rememberNow)
{
    const juce::ScopedLock sl (lock);
    pendingSec   = std::max (0.0, songSeconds);
    pendingLenMs = juce::jlimit (20.0, 4000.0, lengthMs);
    if (rememberNow)
        commitWordSelection();
}

void GuttaSlicerAudioProcessor::commitWordSelection()
{
    const juce::ScopedLock sl (lock);
    if (pendingSec < 0.0) return;

    // Re-marking the same word just selects it — its locked move stays.
    for (int i = 0; i < (int) remembered.size(); ++i)
    {
        if (std::abs (remembered[(size_t) i].songSec - pendingSec) < 0.01)
        {
            marked = i;
            pendingSec = -1.0;
            refreshSuggestion();
            return;
        }
    }

    // No captured song under the drag = no word. Marking empty air
    // (fresh insert, end of song) must never create a silent slice.
    if (captureStartSec < 0.0 || capture.empty()
        || pendingSec < captureStartSec - 0.05
        || pendingSec > captureStartSec + (double) (capture.size() / 2) / sampleRate)
    {
        pendingSec = -1.0;
        return;
    }
    std::vector<int16_t> wordAudio;
    if (! extractWordAudio (pendingSec, pendingLenMs, wordAudio))
    {
        pendingSec = -1.0;
        return;
    }
    pushUndo();
    Remembered r;
    r.songSec = pendingSec;
    r.lenMs   = pendingLenMs;
    r.label   = "Word " + juce::String ((int) remembered.size() + 1)
              + " @ " + juce::String (r.songSec, 2) + "s";
    r.audio = std::move (wordAudio);
    remembered.push_back (std::move (r));
    if (remembered.size() > maxRemembered)
        remembered.erase (remembered.begin()); // oldest falls off, cap is 32
    marked = (int) remembered.size() - 1;
    pendingSec = -1.0;
    refreshSuggestion();
}

void GuttaSlicerAudioProcessor::queueVoice (int rememberedIndex, bool preview)
{
    if (rememberedIndex < 0 || rememberedIndex >= (int) remembered.size()) return;
    if (remembered[(size_t) rememberedIndex].rendered.empty()) return;
    for (auto& v : voices) // never double-fire the same word from one crossing
        if (v.rememberedIndex == rememberedIndex && v.preview == preview) return;
    voices.push_back ({ rememberedIndex, 0, 0, preview });
}

void GuttaSlicerAudioProcessor::applyMoveToMarkedWord (int move)
{
    const juce::ScopedLock sl (lock);
    if (marked < 0 || marked >= (int) remembered.size()) return;
    if (move < 0 || move > 4) return;
    pushUndo();
    auto& r = remembered[(size_t) marked];
    r.move = move;
    r.preset = -1; // a plain move replaces any preset on THIS word only
    renderRemembered (r);
    listenB.store (true); // user locked a move: B lights, word fires every play
    brainMoves[(size_t) move]++;
    brainDirty = true;
    queueVoice (marked, true); // preview it once, right now
}

void GuttaSlicerAudioProcessor::applyPresetToMarkedWord (int presetIndex)
{
    const juce::ScopedLock sl (lock);
    if (marked < 0 || marked >= (int) remembered.size()) return;
    if (presetIndex < 0 || presetIndex >= presetCount) return;
    pushUndo();
    auto& r = remembered[(size_t) marked];
    r.preset = presetIndex;                 // locks into THIS word only;
    r.move = (int) preset (presetIndex).move; // other words keep theirs
    renderRemembered (r);
    listenB.store (true); // user locked a preset: B lights, word fires every play
    brainPresets[(size_t) presetIndex]++;
    brainDirty = true;
    queueVoice (marked, true);
}

//==============================================================================
// Rendering: the move/preset is baked into the word when it is locked, so
// auto-fire on the audio thread is just playing a ready-made voice.
void GuttaSlicerAudioProcessor::renderRemembered (Remembered& r) const
{
    r.rendered.clear();
    r.duckFrames = 0;
    auto frames = (int) (r.audio.size() / 2);
    if (frames <= 0 || r.move < 0) return;

    // Effective parameters: preset if one is locked, else plain-move defaults.
    struct Params { int repeats; double rateBeats, decay, reverb, watery, mult; bool reverse; };
    Params p { 1, 1.0, 1.0, 0.2, 0.0, 1.0, false };
    if (r.preset >= 0)
    {
        auto& pr = preset (r.preset);
        p = { pr.repeats, pr.rateBeats, pr.decay, pr.reverb, pr.watery, pr.mult, pr.reverse };
    }
    else
    {
        switch ((SlicerMove) r.move)
        {
            case SlicerMove::Riser:   p = { 1, 1.0, 1.00, 0.20, 0.00, 1.0, true  }; break;
            case SlicerMove::Chop:    p = { 4, 0.5, 0.75, 0.10, 0.00, 1.0, false }; break;
            case SlicerMove::Double:  p = { 2, 1.0, 0.70, 0.15, 0.00, 1.0, false }; break;
            case SlicerMove::Reverse: p = { 1, 1.0, 1.00, 0.20, 0.00, 1.0, true  }; break;
            case SlicerMove::Watery:  p = { 1, 1.0, 1.00, 0.20, 0.85, 1.0, false }; break;
        }
    }

    auto src = [&r] (int frame, int ch) -> float
    {
        return (float) r.audio[(size_t) frame * 2 + (size_t) ch] / 32768.0f;
    };

    std::vector<float> out;
    auto move = (SlicerMove) r.move;

    if (move == SlicerMove::Riser)
    {
        // Reversed swell, exactly one word long, finishing INTO the word.
        // Auto-fire starts it early by its own length. No reverb tail, no duck:
        // the swell rides over whatever plays right before the word.
        out.assign ((size_t) frames * 2, 0.0f);
        for (int i = 0; i < frames; ++i)
        {
            double t = frames > 1 ? (double) i / (double) (frames - 1) : 1.0;
            float swell = (float) std::pow (t, 1.5);
            int s = frames - 1 - i;
            out[(size_t) i * 2]     = src (s, 0) * swell;
            out[(size_t) i * 2 + 1] = src (s, 1) * swell;
        }
        r.duckFrames = 0;
    }
    else if (p.watery > 0.01)
    {
        // Watery: modulated-delay chorus + darkening, hard-truncated to the
        // word's own length. The song before and after stays bone dry.
        out.assign ((size_t) frames * 2, 0.0f);
        double lp[2] = { 0.0, 0.0 };
        for (int i = 0; i < frames; ++i)
        {
            double lfo = std::sin (2.0 * juce::MathConstants<double>::pi * 0.7 * i / sampleRate);
            double delayFrames = (0.003 + 0.0025 * (0.5 + 0.5 * lfo) * p.watery) * sampleRate;
            for (int ch = 0; ch < 2; ++ch)
            {
                double readPos = i - delayFrames * (ch == 0 ? 1.0 : 0.83);
                int i0 = (int) std::floor (readPos);
                float frac = (float) (readPos - i0);
                float wet = 0.0f;
                if (i0 >= 0 && i0 + 1 < frames)
                    wet = src (i0, ch) * (1.0f - frac) + src (i0 + 1, ch) * frac;
                lp[ch] += 0.35 * (wet - lp[ch]); // darken it, underwater
                float dry = src (i, ch);
                out[(size_t) i * 2 + (size_t) ch] =
                    dry * (float) (1.0 - 0.75 * p.watery) + (float) lp[ch] * (float) (0.9 * p.watery);
            }
        }
        r.duckFrames = frames;
    }
    else if (move == SlicerMove::Chop)
    {
        double beatFrames = 60.0 / (bpm() > 0.0 ? bpm() : 120.0) * sampleRate; // slice math only; face shows -- BPM until LEARN reads audio
        int slice = juce::jlimit (64, frames, (int) std::llround (p.rateBeats * beatFrames));
        int repeats = juce::jlimit (1, 32, p.repeats);
        out.assign ((size_t) slice * (size_t) repeats * 2, 0.0f);
        const int sliceFade = juce::jmin (slice / 2, (int) (0.002 * sampleRate));
        for (int rep = 0; rep < repeats; ++rep)
        {
            float g = (float) std::pow (p.decay, rep);
            for (int i = 0; i < slice; ++i)
            {
                // 2 ms raised-cosine edges per slice: repeats butt
                // together without a click (pop law).
                float edge = 1.0f;
                if (sliceFade > 0 && i < sliceFade)
                    edge = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi
                                                   * (float) i / (float) sliceFade);
                else if (sliceFade > 0 && i >= slice - sliceFade)
                    edge = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi
                                                   * (float) (slice - 1 - i) / (float) sliceFade);
                out[((size_t) rep * (size_t) slice + (size_t) i) * 2]     = src (i, 0) * g * edge;
                out[((size_t) rep * (size_t) slice + (size_t) i) * 2 + 1] = src (i, 1) * g * edge;
            }
        }
        r.duckFrames = std::min (frames, slice * repeats);
    }
    else if (move == SlicerMove::Double)
    {
        int repeats = juce::jlimit (1, 8, p.repeats);
        int delay = std::max (1, frames / 2);
        int total = frames + (repeats - 1) * delay;
        out.assign ((size_t) total * 2, 0.0f);
        for (int rep = 0; rep < repeats; ++rep)
        {
            float g = (float) std::pow (p.decay, rep);
            for (int i = 0; i < frames; ++i)
            {
                out[((size_t) (rep * delay + i)) * 2]     += src (i, 0) * g;
                out[((size_t) (rep * delay + i)) * 2 + 1] += src (i, 1) * g;
            }
        }
        r.duckFrames = frames;
    }
    else // Reverse
    {
        out.assign ((size_t) frames * 2, 0.0f);
        for (int i = 0; i < frames; ++i)
        {
            int s = frames - 1 - i;
            out[(size_t) i * 2]     = src (s, 0);
            out[(size_t) i * 2 + 1] = src (s, 1);
        }
        r.duckFrames = frames;
    }

    // Reverb tail (never for Riser/Watery: those must end exactly on the word).
    if (p.reverb > 0.01 && move != SlicerMove::Riser && p.watery <= 0.01)
    {
        int tail = (int) (p.reverb * 0.8 * sampleRate);
        int base = (int) (out.size() / 2);
        out.resize ((size_t) (base + tail) * 2, 0.0f);
        const int delays[2] = { (int) (0.0297 * sampleRate), (int) (0.0371 * sampleRate) };
        for (int ch = 0; ch < 2; ++ch)
        {
            int d = std::max (1, delays[ch]);
            for (int i = d; i < base + tail; ++i)
                out[(size_t) i * 2 + (size_t) ch] +=
                    out[(size_t) (i - d) * 2 + (size_t) ch] * (float) (0.45 * p.reverb);
        }
    }

    // 3 ms raised-cosine in/out on every rendered voice (pop law):
    // a word edge never steps from silence to full level in one sample.
    {
        const int outFrames = (int) (out.size() / 2);
        const int fade = juce::jmin (outFrames / 2, (int) (0.003 * sampleRate));
        for (int i = 0; i < fade; ++i)
        {
            const float gIn  = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi
                                                       * (float) i / (float) fade);
            const float gOut = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi
                                                       * (float) (fade - 1 - i) / (float) fade);
            out[(size_t) i * 2] *= gIn; out[(size_t) i * 2 + 1] *= gIn;
            const int j = outFrames - fade + i;
            out[(size_t) j * 2] *= gOut; out[(size_t) j * 2 + 1] *= gOut;
        }
    }
    for (auto& s : out) s = juce::jlimit (-1.0f, 1.0f, s * (float) p.mult);
    r.rendered = std::move (out);
}

//==============================================================================
// LEARN + Smart Ear
void GuttaSlicerAudioProcessor::startLearn()
{
    const juce::ScopedLock sl (lock);
    learnedBpm.store (0.0); // relearn from the audio; face shows -- BPM meanwhile
    learnFinishPending.store (false);
    learnSignalSeconds.store (0.0);
    learnProgressAtomic.store (0.0);
    // v1.0.8: LEARN owns a FRESH capture. The old song's capture is
    // cleared here so a song-switch can never learn the previous
    // song; the user's marked words (their audio + moves) are kept.
    capture.clear();
    bins.clear();
    captureStartSec = -1.0;
    nextCaptureSec = -1.0;
    brotherGenre.clear();
    brotherTempoUsed = false;
    gutta_hs::retractGroup ("slicer"); // new LEARN retracts own group
    prevSongSec = -1.0; // first playing block is not a discontinuity
    learnStateAtomic.store (1);
}

double GuttaSlicerAudioProcessor::estimateBpmFromCapture() const
{
    // v1.0.7 tempo from the AUDIO itself: spectral-flux onset envelope
    // over the captured song, autocorrelation scored 50..200 BPM with a
    // mild tempo prior centred near 105. The old peak-bin read landed
    // on harmonic family members (180 on a ~120 song, 148 on a ~99
    // song) because peak height follows vocals, not the beat, and its
    // octave-up rule pushed half-tempo reads too far. Flux follows
    // every new hit; the prior settles the 74/99/148-type family on
    // the member a listener taps. Deterministic: same capture, same
    // read, locked until ZERO or a new LEARN.
    const auto captureFrames = (juce::int64) (capture.size() / 2);
    if (captureFrames < (juce::int64) (8.0 * sampleRate))
        return 0.0;

    // Start at the first real signal, analyse up to 90 s of it.
    juce::int64 firstFrame = 0;
    while (firstFrame < captureFrames
           && std::abs ((int) capture[(size_t) firstFrame * 2]) < 160
           && std::abs ((int) capture[(size_t) firstFrame * 2 + 1]) < 160)
        ++firstFrame;
    const auto analyseFrames = std::min<juce::int64> (
        captureFrames - firstFrame, (juce::int64) (90.0 * sampleRate));
    if (analyseFrames < (juce::int64) (8.0 * sampleRate))
        return 0.0;

    constexpr int fftOrder = 10;
    constexpr int fftSize = 1 << fftOrder;   // 1024
    constexpr int hop = fftSize / 2;         // 512
    juce::dsp::FFT fft (fftOrder);
    std::vector<float> window ((size_t) fftSize);
    for (int i = 0; i < fftSize; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (
            2.0f * juce::MathConstants<float>::pi * (float) i / (float) (fftSize - 1));

    const int numFrames = (int) ((analyseFrames - fftSize) / hop);
    if (numFrames < 128)
        return 0.0;
    const int minBin = juce::jmax (1, (int) std::ceil (40.0 * fftSize / sampleRate));
    std::vector<float> prevMag ((size_t) (fftSize / 2), 0.0f);
    std::vector<double> onset ((size_t) numFrames, 0.0);
    std::vector<float> fftData ((size_t) fftSize * 2, 0.0f);

    for (int f = 0; f < numFrames; ++f)
    {
        const auto base = firstFrame + (juce::int64) f * hop;
        for (int i = 0; i < fftSize; ++i)
        {
            const float mono = ((float) capture[(size_t) (base + i) * 2]
                              + (float) capture[(size_t) (base + i) * 2 + 1])
                             * 0.5f / 32768.0f;
            fftData[(size_t) i] = mono * window[(size_t) i];
            fftData[(size_t) fftSize + (size_t) i] = 0.0f;
        }
        fft.performRealOnlyForwardTransform (fftData.data());
        double flux = 0.0;
        for (int bin = minBin; bin < fftSize / 2; ++bin)
        {
            const float re = fftData[(size_t) bin * 2];
            const float im = fftData[(size_t) bin * 2 + 1];
            const float mag = std::sqrt (re * re + im * im);
            flux += std::max (0.0f, mag - prevMag[(size_t) bin]);
            prevMag[(size_t) bin] = mag;
        }
        onset[(size_t) f] = (f == 0 ? 0.0 : flux);
    }

    // Compress: sqrt against the 99th percentile, clamped, so one huge
    // hit cannot outvote the beat grid.
    std::vector<double> sorted = onset;
    std::nth_element (sorted.begin(),
                      sorted.begin() + (std::ptrdiff_t) (sorted.size() * 99 / 100),
                      sorted.end());
    const double p99 = sorted[sorted.size() * 99 / 100];
    if (p99 <= 0.0)
        return 0.0;
    for (auto& v : onset)
        v = std::min (2.0, std::sqrt (v / p99));

    const double hopSec = (double) hop / sampleRate;
    auto onsetAt = [&onset] (double x)
    {
        if (x < 0.0 || x >= (double) onset.size()) return 0.0;
        const auto i = (size_t) x;
        const double frac = x - (double) i;
        return onset[i] * (1.0 - frac)
             + (i + 1 < onset.size() ? onset[i + 1] * frac : 0.0);
    };

    double bestBpm = 0.0, bestScore = 0.0;
    const double weights[4] = { 1.0, 0.6, 0.4, 0.3 };
    for (double bpmTry = 50.0; bpmTry <= 200.0; bpmTry += 0.5)
    {
        const double lag = (60.0 / bpmTry) / hopSec;
        double score = 0.0, weightSum = 0.0;
        for (int m = 1; m <= 4; ++m)
        {
            const double L = lag * m;
            const auto count = (size_t) std::max (0.0, (double) onset.size() - L - 1.0);
            if (count == 0) continue;
            double sum = 0.0;
            for (size_t i = 0; i < count; ++i)
                sum += onset[i] * onsetAt ((double) i + L);
            score += weights[m - 1] * sum / (double) count;
            weightSum += weights[m - 1];
        }
        if (weightSum <= 0.0) continue;
        score /= weightSum;
        // Mild tempo prior: settles harmonic families, never overrides
        // a clearly stronger beat grid.
        const double octaves = std::log2 (bpmTry / 105.0) / 0.55;
        score *= 0.5 + 0.5 * std::exp (-0.5 * octaves * octaves);
        if (score > bestScore)
        {
            bestScore = score;
            bestBpm = bpmTry;
        }
    }
    return bestScore > 0.0 ? bestBpm : 0.0;
}

void GuttaSlicerAudioProcessor::refreshSuggestion()
{
    // Predicts for the marked word only. Existing locked moves are the
    // user's — LEARN/Smart Ear never overwrite them.
    suggestionMove = -1;
    suggestionWhyText.clear();
    if (marked < 0 || marked >= (int) remembered.size()) return;
    auto& r = remembered[(size_t) marked];
    auto frames = (int) (r.audio.size() / 2);
    if (frames <= 0) return;

    double sumSq = 0.0, diffSq = 0.0, peak = 0.0;
    float prev = 0.0f;
    for (int i = 0; i < frames; ++i)
    {
        float s = ((float) r.audio[(size_t) i * 2] + (float) r.audio[(size_t) i * 2 + 1]) * 0.5f / 32768.0f;
        sumSq += (double) s * s;
        diffSq += (double) (s - prev) * (s - prev);
        peak = std::max (peak, (double) std::abs (s));
        prev = s;
    }
    double rms = std::sqrt (sumSq / frames);
    double crest = rms > 0.0001 ? peak / rms : 1.0;
    double brightness = rms > 0.0001 ? std::sqrt (diffSq / frames) / rms : 0.0;
    float beforePeak = 0.0f;
    for (double t = r.songSec - 0.25; t < r.songSec - 0.02; t += 0.02)
        beforePeak = std::max (beforePeak, peakAtSongTime (t));

    if (beforePeak < 0.05f && r.lenMs >= 250.0)
    {
        suggestionMove = (int) SlicerMove::Riser;
        suggestionWhyText = "It is quiet right before this word, so a reversed swell can build and land into it.";
    }
    else if (crest > 4.0)
    {
        suggestionMove = (int) SlicerMove::Chop;
        suggestionWhyText = "This word hits sharp and punchy, so chopping its front will stutter clean.";
    }
    else if (brightness > 0.35 && r.lenMs >= 350.0)
    {
        suggestionMove = (int) SlicerMove::Watery;
        suggestionWhyText = "This word is bright and held out, so going underwater on just this word will stand out.";
    }
    else if (brightness < 0.08)
    {
        suggestionMove = (int) SlicerMove::Double;
        suggestionWhyText = "This word is low and heavy, so doubling it behind itself adds weight.";
    }
    else
    {
        suggestionMove = (int) SlicerMove::Reverse;
        suggestionWhyText = "This word is smooth and even, so flipping it backwards in its spot will turn heads.";
    }
    if (brotherGenre.isNotEmpty())
        suggestionWhyText = "Set hears " + brotherGenre + ". " + suggestionWhyText;
}

juce::String GuttaSlicerAudioProcessor::suggestionText() const
{
    const juce::ScopedLock sl (lock);
    if (suggestionMove < 0) return "Smart Ear: mark a word first.";
    return juce::String ("Smart Ear: try ") + moveName (suggestionMove) + " on this word.";
}

juce::String GuttaSlicerAudioProcessor::suggestionWhy() const
{
    const juce::ScopedLock sl (lock);
    return suggestionWhyText;
}

int GuttaSlicerAudioProcessor::suggestedMove() const
{
    const juce::ScopedLock sl (lock);
    return suggestionMove;
}

void GuttaSlicerAudioProcessor::applySuggestion()
{
    int move;
    {
        const juce::ScopedLock sl (lock);
        move = suggestionMove;
    }
    if (move >= 0)
        applyMoveToMarkedWord (move); // user's choice locks it + previews
}

//==============================================================================
// Whole-song capture: int16 stereo, 8-minute cap, peak bins for the timeline.
void GuttaSlicerAudioProcessor::captureBlock (const juce::AudioBuffer<float>& buffer, double blockStartSec)
{
    int numSamples = buffer.getNumSamples();
    auto maxFrames = (juce::int64) (maxCaptureSeconds * sampleRate);

    if (captureStartSec >= 0.0 && blockStartSec < captureStartSec - 0.05)
    {
        // Play jumped earlier than anything captured: start the capture over
        // from here so the timeline still covers the whole song.
        capture.clear(); bins.clear(); captureStartSec = -1.0;
    }
    if (captureStartSec < 0.0)
        captureStartSec = blockStartSec;

    auto haveFrames = (juce::int64) (capture.size() / 2);
    double expectedSec = captureStartSec + (double) haveFrames / sampleRate;

    if (blockStartSec < expectedSec - 0.05)
        return; // loop/restart over already-captured song: keep what we have

    if (blockStartSec > expectedSec + 0.05)
    {
        // Forward jump: pad the gap with silence so song time stays true.
        auto gapFrames = (juce::int64) std::llround ((blockStartSec - expectedSec) * sampleRate);
        gapFrames = std::min (gapFrames, std::max<juce::int64> (0, maxFrames - haveFrames));
        capture.resize (capture.size() + (size_t) gapFrames * 2, 0); // within reserved capacity
        haveFrames += gapFrames;
    }

    auto room = maxFrames - haveFrames;
    if (room <= 0) return; // 8-minute cap reached
    int take = (int) std::min<juce::int64> (numSamples, room);

    const float* inL = buffer.getReadPointer (0);
    const float* inR = buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : inL;
    auto baseFrame = (juce::int64) (capture.size() / 2);
    capture.resize (capture.size() + (size_t) take * 2); // within reserved capacity
    auto lastBin = (size_t) ((baseFrame + take - 1) / binFrames);
    if (lastBin >= bins.size()) bins.resize (lastBin + 1, 0.0f); // reserved too
    for (int i = 0; i < take; ++i)
    {
        capture[(size_t) (baseFrame + i) * 2]     = toInt16 (inL[i]);
        capture[(size_t) (baseFrame + i) * 2 + 1] = toInt16 (inR[i]);
        auto bin = (size_t) ((baseFrame + i) / binFrames);
        bins[bin] = std::max (bins[bin], std::max (std::abs (inL[i]), std::abs (inR[i])));
    }
    nextCaptureSec = captureStartSec + (double) (capture.size() / 2) / sampleRate;
}

//==============================================================================
void GuttaSlicerAudioProcessor::setTransportForTest (double songSeconds, bool playing, double hostBpmValue)
{
    const juce::ScopedLock sl (lock);
    testTransportOn = true;
    testSongSec = songSeconds;
    testPlaying = playing;
    juce::ignoreUnused (hostBpmValue); // host BPM is never used (v1.0.7)
}

void GuttaSlicerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0) return;

    const juce::ScopedTryLock tryLock (lock);
    if (! tryLock.isLocked()) return; // editor is mid-edit: pass dry, never glitch

    // --- transport ---
    bool playing = false;
    double blockSec = playheadSec.load();
    if (auto* playHead = getPlayHead())
    {
        if (auto pos = playHead->getPosition())
        {
            playing = pos->getIsPlaying();
            if (auto t = pos->getTimeInSeconds()) blockSec = *t;
            // Host BPM deliberately not read: tempo comes from audio only.
        }
    }
    else if (testTransportOn)
    {
        playing = testPlaying;
        blockSec = testSongSec;
    }
    playheadSec.store (blockSec);
    double blockDur = (double) numSamples / sampleRate;

    float inPeak = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
        inPeak = std::max (inPeak, buffer.getMagnitude (ch, 0, numSamples));
    inDb.store (dbOf (inPeak));

    // --- stopped = DRY PASS (v1.0.8): live input is heard untouched,
    // auto-fire tails fade out in 5 ms, an intentional preview still
    // overlays. The plugin never mutes the track. LEARN progress
    // stays 0 while stopped: capture/counting only while playing. ---
    if (! playing)
    {
        fadeVoicesOut (false);
        if (voices.empty() && duckGainCur > 0.999f)
        {
            outDb.store (dbOf (inPeak));
            wasPlaying = false;
            prevSongSec = blockSec;
            prevBlockDur = blockDur;
            return; // dry, bit-untouched
        }
        // fall through: render fading tails / preview over the dry input
    }
    else
    {
        // Seek / loop / song-switch mid-LEARN (>0.5 s jump either way):
        // capture restarts clean, count restarts. Never a stitched song.
        if (learnStateAtomic.load() == 1 && wasPlaying && prevSongSec >= 0.0
            && std::abs (blockSec - (prevSongSec + prevBlockDur)) > 0.5)
        {
            capture.clear(); bins.clear();
            captureStartSec = -1.0; nextCaptureSec = -1.0;
            learnSignalSeconds.store (0.0);
            learnProgressAtomic.store (0.0);
        }
        // Capture only when needed: LEARN listening, or this block is
        // new song material a word can be marked from. A loop/restart
        // over already-captured song (or past the 8-minute cap) does
        // no capture work at all. Same capture, same timeline.
        {
            const bool learnListening = learnStateAtomic.load() == 1;
            bool newMaterial = true;
            if (captureStartSec >= 0.0)
            {
                const double capturedEnd = captureStartSec
                    + (double) (capture.size() / 2) / sampleRate;
                newMaterial = blockSec < captureStartSec - 0.05
                           || blockSec + blockDur > capturedEnd + 0.05;
                if ((double) (capture.size() / 2) >= maxCaptureSeconds * sampleRate
                    && blockSec >= captureStartSec - 0.05)
                    newMaterial = false; // cap reached, nothing more to capture
            }
            if (learnListening || newMaterial)
                captureBlock (buffer, blockSec);
        }

        // --- LEARN: ~25 s of real signal, then predict (never overwrite).
        // The finish work (BPM estimate + suggestion) is handed to the
        // message thread via learnFinishPending; the audio thread only
        // counts signal seconds here. ---
        if (learnStateAtomic.load() == 1 && ! learnFinishPending.load()
            && inPeak > 0.003f)
        {
            const double counted = learnSignalSeconds.load() + blockDur;
            learnSignalSeconds.store (counted);
            learnProgressAtomic.store (std::min (1.0, counted / 25.0));
            if (counted >= 25.0)
                learnFinishPending.store (true);
        }

        // --- auto-fire: exact crossing of each locked word, every play,
        // restart and loop. Riser fires early by its own length so the
        // swell finishes into the word. A (original) never fires. ---
        if (listenB.load())
        {
            for (int i = 0; i < (int) remembered.size(); ++i)
            {
                auto& r = remembered[(size_t) i];
                if (r.move < 0 || r.rendered.empty()) continue;
                double fireSec = r.songSec - (r.move == (int) SlicerMove::Riser ? r.lenMs * 0.001 : 0.0);
                if (fireSec >= blockSec && fireSec < blockSec + blockDur)
                {
                    bool already = false;
                    for (auto& v : voices)
                        if (v.rememberedIndex == i && ! v.preview) already = true;
                    if (! already)
                    {
                        int delay = juce::jlimit (0, numSamples - 1,
                                                  (int) std::llround ((fireSec - blockSec) * sampleRate));
                        voices.push_back ({ i, 0, delay, false });
                    }
                }
            }
        }
        else
        {
            fadeVoicesOut (true); // A never fires; tails fade, no cut
        }
    }

    // --- render voices over the dry song, ducking dry under the word ---
    float* outL = buffer.getWritePointer (0);
    float* outR = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;
    const float fadeStep = (float) (1.0 / std::max (1.0, 0.005 * sampleRate)); // 5 ms
    const float duckStep = (float) (1.0 / std::max (1.0, 0.003 * sampleRate)); // 3 ms
    for (int i = 0; i < numSamples; ++i)
    {
        float duckTarget = 1.0f;
        float addL = 0.0f, addR = 0.0f;
        for (auto& v : voices)
        {
            if (v.delayFrames > 0) continue;
            auto& r = remembered[(size_t) v.rememberedIndex];
            if (v.posFrames * 2 + 1 >= r.rendered.size()) continue; // ended mid-block
            if (! v.dying && (int) v.posFrames < r.duckFrames)
                duckTarget = std::min (duckTarget, 0.2f);
            addL += r.rendered[v.posFrames * 2] * v.gain;
            addR += r.rendered[v.posFrames * 2 + 1] * v.gain;
        }
        // Duck ramps, never steps 1 -> 0.2 in one sample (pop law).
        duckGainCur += juce::jlimit (-duckStep, duckStep, duckTarget - duckGainCur);
        outL[i] = juce::jlimit (-1.0f, 1.0f, outL[i] * duckGainCur + addL);
        if (outR != nullptr)
            outR[i] = juce::jlimit (-1.0f, 1.0f, outR[i] * duckGainCur + addR);

        for (auto& v : voices)
        {
            if (v.delayFrames > 0) { v.delayFrames--; continue; }
            v.posFrames++;
            if (v.dying) v.gain = std::max (0.0f, v.gain - fadeStep);
        }
    }
    voices.erase (std::remove_if (voices.begin(), voices.end(),
                                  [this] (const Voice& v)
                                  {
                                      return v.delayFrames <= 0
                                          && (v.posFrames * 2 >= remembered[(size_t) v.rememberedIndex].rendered.size()
                                              || (v.dying && v.gain <= 0.0f));
                                  }),
                  voices.end());

    float outPeak = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
        outPeak = std::max (outPeak, buffer.getMagnitude (ch, 0, numSamples));
    outDb.store (dbOf (outPeak));

    if (testTransportOn && getPlayHead() == nullptr && playing)
        testSongSec = blockSec + blockDur;
    prevSongSec = blockSec;
    prevBlockDur = blockDur;
    wasPlaying = playing;
}

//==============================================================================
// State: remembered slices (audio included, so auto-fire works after recall)
// + brain counts. The whole-song capture itself is not saved; it recaptures
// on the next play.
void GuttaSlicerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const juce::ScopedLock sl (lock);
    juce::XmlElement xml ("GUTTASLICER");
    xml.setAttribute ("version", "1.0.11");
    xml.setAttribute ("marked", marked);
    xml.setAttribute ("listenB", listenB.load() ? 1 : 0);
    xml.setAttribute ("learnedBpm", learnedBpm.load());

    juce::String moves, presets;
    for (int i = 0; i < 5; ++i)           moves   << brainMoves[(size_t) i]   << ",";
    for (int i = 0; i < presetCount; ++i) presets << brainPresets[(size_t) i] << ",";
    xml.setAttribute ("brainMoves", moves);
    xml.setAttribute ("brainPresets", presets);

    for (auto& r : remembered)
    {
        auto* el = xml.createNewChildElement ("slice");
        el->setAttribute ("songSec", r.songSec);
        el->setAttribute ("lenMs", r.lenMs);
        el->setAttribute ("move", r.move);
        el->setAttribute ("preset", r.preset);
        el->setAttribute ("label", r.label);
        juce::MemoryBlock audio (r.audio.data(), r.audio.size() * sizeof (int16_t));
        el->addTextElement (audio.toBase64Encoding());
    }
    copyXmlToBinary (xml, destData);
}

void GuttaSlicerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const juce::ScopedLock sl (lock);
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName ("GUTTASLICER")) return;

    auto mergeCounts = [] (const juce::String& text, auto& counts)
    {
        auto parts = juce::StringArray::fromTokens (text, ",", "");
        for (int i = 0; i < (int) counts.size() && i < parts.size(); ++i)
            counts[(size_t) i] = std::max (counts[(size_t) i], parts[i].getIntValue());
    };
    mergeCounts (xml->getStringAttribute ("brainMoves"), brainMoves);
    mergeCounts (xml->getStringAttribute ("brainPresets"), brainPresets);

    remembered.clear();
    voices.clear();
    undoStack.clear();
    // BPM first: restored chops render at the learned tempo, not 120.
    learnedBpm.store (xml->getDoubleAttribute ("learnedBpm", 0.0));
    for (auto* el : xml->getChildIterator())
    {
        if (! el->hasTagName ("slice")) continue;
        if (remembered.size() >= maxRemembered) break;
        Remembered r;
        r.songSec = el->getDoubleAttribute ("songSec");
        r.lenMs   = el->getDoubleAttribute ("lenMs", 250.0);
        r.move    = el->getIntAttribute ("move", -1);
        r.preset  = el->getIntAttribute ("preset", -1);
        r.label   = el->getStringAttribute ("label");
        juce::MemoryBlock audio;
        if (audio.fromBase64Encoding (el->getAllSubText()))
        {
            auto count = audio.getSize() / sizeof (int16_t);
            r.audio.resize (count);
            std::memcpy (r.audio.data(), audio.getData(), count * sizeof (int16_t));
        }
        renderRemembered (r);
        remembered.push_back (std::move (r));
    }
    marked = juce::jlimit (-1, (int) remembered.size() - 1,
                           xml->getIntAttribute ("marked", (int) remembered.size() - 1));
    learnStateAtomic.store (learnedBpm.load() > 0.0 ? 2 : 0);
    learnProgressAtomic.store (learnedBpm.load() > 0.0 ? 1.0 : 0.0);
    if (xml->hasAttribute ("listenB"))
        listenB.store (xml->getIntAttribute ("listenB", 0) != 0);
    else
    {
        // Pre-v1.0.7 session: it always opened on B, keep its words firing.
        bool anyMove = false;
        for (auto& r : remembered) anyMove = anyMove || r.move >= 0;
        listenB.store (anyMove);
    }
    refreshSuggestion();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GuttaSlicerAudioProcessor();
}
