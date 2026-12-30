// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <thread>
#if ! JUCE_WINDOWS
 #include <dlfcn.h>
#endif
#include "whisper.h"
using APVTS = juce::AudioProcessorValueTreeState;
struct GuttaSlicerAudioProcessor::FirState
{
    juce::dsp::FIR::Filter<float> filterL, filterR;
    juce::dsp::FIR::Coefficients<float>::Ptr coeffs;
};
static std::mutex whisperMutex; // multi-instance: one whisper at a time, 2017 Air
// Supplied reference parameters, exact ids/ranges/defaults.
APVTS::ParameterLayout GuttaSlicerAudioProcessor::createParams()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    // Readouts 1-2 decimals max, pictured units (250ms / 65% / +0.0).
    // SliderAttachment takes its text from the parameter, so the
    // formatting lives here, not on the slider.
    using Attr = juce::AudioParameterFloatAttributes;
    auto dec = [] (int n) { return Attr{}.withStringFromValueFunction (
        [n] (float v, int) { return n <= 0 ? juce::String (juce::roundToInt (v))
                                           : juce::String (v, n); }); };
    auto pct = [] (float scale) { return Attr{}.withStringFromValueFunction (
        [scale] (float v, int) { return juce::String (juce::roundToInt (v * scale)) + "%"; })
        .withValueFromStringFunction (
        [scale] (const juce::String& t) { return t.getFloatValue() / scale; }); };
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "sliceLen", 1 }, "Slice Length",
        juce::NormalisableRange<float> { 0.01f, 1.0f }, 0.25f,
        Attr{}.withStringFromValueFunction ([] (float v, int) {
            return juce::String (juce::roundToInt (v * 1000.0f)) + "ms"; })
        .withValueFromStringFunction ([] (const juce::String& t) {
            return t.getFloatValue() / 1000.0f; })));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "cutoff", 1 }, "FIR Cutoff",
        juce::NormalisableRange<float> { 80.0f, 18000.0f }, 12000.0f, dec (0)));
    // MIX default 0.65 = pictured 65% so the knob lines up as
    // pictured at open (supplied card default was 1.0; face governs).
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "mix", 1 }, "Dry/Wet Mix",
        juce::NormalisableRange<float> { 0.0f, 1.0f }, 0.65f, pct (100.0f)));
    // Pictured-face parameters, defaults = pictured values.
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "rate", 1 }, "Rate",
        juce::NormalisableRange<float> { 0.0f, 1.0f }, 0.5f, dec (2)));
    p.push_back (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "repeats", 1 }, "Repeats", 1, 8, 2));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "decay", 1 }, "Decay",
        juce::NormalisableRange<float> { 0.0f, 100.0f }, 85.0f, pct (1.0f)));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "output", 1 }, "Output",
        juce::NormalisableRange<float> { -12.0f, 12.0f }, 0.0f,
        Attr{}.withStringFromValueFunction ([] (float v, int) {
            return (v >= 0.0f ? "+" : "") + juce::String (v, 1); })));
    p.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "ab", 1 }, "B Effected", false)); // pictured A gold = dry at open
    p.push_back (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "preset", 1 }, "Audio Mode Preset", 0, 3, 0));
    p.push_back (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "move", 1 }, "Selected Effect", -1, 20, -1));
    p.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "teachOpen", 1 }, "Class Open", false));
    p.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "freeze", 1 }, "Buffer Freeze", false));
    return { p.begin(), p.end() };
}
GuttaSlicerAudioProcessor::GuttaSlicerAudioProcessor()
    : AudioProcessor (BusesProperties()
          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createParams()),
      fir (std::make_unique<FirState>())
{
    pSliceLen = apvts.getRawParameterValue ("sliceLen");
    pCutoff   = apvts.getRawParameterValue ("cutoff");
    pMix      = apvts.getRawParameterValue ("mix");
    pFreeze   = apvts.getRawParameterValue ("freeze");
    pRate     = apvts.getRawParameterValue ("rate");
    pRepeats  = apvts.getRawParameterValue ("repeats");
    pDecay    = apvts.getRawParameterValue ("decay");
    pOutput   = apvts.getRawParameterValue ("output");
    pAb       = apvts.getRawParameterValue ("ab");
    apvts.addParameterListener ("cutoff", this);
    apvts.addParameterListener ("preset", this);
    startTimerHz (4); // caption chunks apply even with editor closed
}
GuttaSlicerAudioProcessor::~GuttaSlicerAudioProcessor()
{
    stopTimer();
    cancelTranscribe(); // orphan detached job, never join/hang removal
    apvts.removeParameterListener ("cutoff", this);
    apvts.removeParameterListener ("preset", this);
}
bool GuttaSlicerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto ok = [] (const juce::AudioChannelSet& s)
    { return s == juce::AudioChannelSet::mono() || s == juce::AudioChannelSet::stereo(); };
    return ok (layouts.getMainInputChannelSet()) && ok (layouts.getMainOutputChannelSet());
}
void GuttaSlicerAudioProcessor::designFir (float cutoffHz)
{
    // Message/prepare thread only: coefficient design allocates.
    // Supplied card left cutoff unwired (FIR fixed at 12000); wired here
    // so the knob does what it says, never redesigned on audio thread.
    float fc = juce::jlimit (80.0f, float (currentSampleRate * 0.45), cutoffHz);
    fir->coeffs = juce::dsp::FilterDesign<float>::designFIRLowpassWindowMethod (
        fc, currentSampleRate, 63, juce::dsp::WindowingFunction<float>::hamming);
    fir->filterL.coefficients = fir->coeffs;
    fir->filterR.coefficients = fir->coeffs;
}
void GuttaSlicerAudioProcessor::parameterChanged (const juce::String& id, float newValue)
{
    if (id == "cutoff") { designFir (newValue); return; }
    if (id != "preset" || restoringState) return; // restore must not overwrite restored knobs
    // AUDIO MODE box: each mode sets the pictured chop knobs, so
    // tapping it audibly changes the slice (was a dead parameter).
    // rate, repeats, mix, sliceLen, decay, cutoff
    static const float modes[4][6] = {
        { 0.50f, 2.0f, 0.65f, 0.25f, 85.0f, 12000.0f }, // AUTO VOCAL pictured
        { 0.65f, 4.0f, 0.80f, 0.12f, 60.0f,  9000.0f },
        { 0.35f, 1.0f, 0.50f, 0.50f, 95.0f, 15000.0f },
        { 0.80f, 8.0f, 0.90f, 0.06f, 40.0f,  6000.0f } };
    const float* m = modes[juce::jlimit (0, 3, int (newValue + 0.5f))];
    const char* ids[6] = { "rate", "repeats", "mix", "sliceLen", "decay", "cutoff" };
    for (int i = 0; i < 6; ++i)
        if (auto* par = dynamic_cast<juce::RangedAudioParameter*> (
                apvts.getParameter (ids[i])))
            par->setValueNotifyingHost (par->convertTo0to1 (m[i]));
}
void GuttaSlicerAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    learnGeneration.fetch_add (1);
    cancelTranscribe(); // SR change: abort+orphan, do not join whisper
    currentSampleRate = std::isfinite (sampleRate)
        ? juce::jlimit (8000.0, 192000.0, sampleRate) : 44100.0;
    juce::dsp::ProcessSpec spec { currentSampleRate,
                                  (juce::uint32) juce::jmax (1, samplesPerBlock), 1 };
    designFir (pCutoff->load());
    fir->filterL.prepare (spec);
    fir->filterR.prepare (spec);
    fir->filterL.reset();
    fir->filterR.reset();
    // Preallocate slice ring: 2 seconds of vocal centre, reused later.
    sliceBuffer.setSize (1, int (currentSampleRate * 2.0), false, true, true);
    sliceBuffer.clear();
    fxBuffer.setSize (1, int (currentSampleRate * 4.0), false, true, true);
    fxBuffer.clear();
    snapBuffer.setSize (1, int (currentSampleRate * 2.0), false, true, true);
    snapBuffer.clear();
    fxWrite = 0; snapLen = 0; fxRemaining = 0; fxElapsed = 0;
    activeMove.store (-1);
    writePos = 0;
    readPos = 0;
    readPosF = 0.0;
    decayState = 0.0f;
    // Preallocate caption ring: 120s at 16k = 7.7MB, chunks drain it.
    if (captionAudio.capacity() < size_t (16000 * 120))
        captionAudio.reserve (size_t (16000 * 120));
    captionAudio.assign (size_t (16000 * 120), 0.0f);
    captionCount.store (0);
    chunkDone.store (0);
    captionPhase = 0.0;
    learning.store (false);
    learnArmed.store (false);
    // Was: wordStatus stayed 1 after prepare mid-capture and the
    // capture gate (wordStatus != 1) then blocked words forever.
    wordStatus.store (hasWords.load() ? 2 : 0);
    pendingWordsClear.store (false);
    pendingTranscribe.store (false);
    lastPos.store (-1.0);
    playClock.store (0.0);
    wasPlaying = false;
    setLatencySamples (0);
}
void GuttaSlicerAudioProcessor::startLearn()
{
    // LEARN is optional: captions already read first go on play.
    // Tapping it arms a fresh read on the next audible play.
    if (learning.load()) return;
    learnArmed.store (true); // tap = read again, never toggle off unseen
}
std::vector<GuttaSlicerAudioProcessor::HeardWord>
GuttaSlicerAudioProcessor::heardWords() const
{
    const_cast<GuttaSlicerAudioProcessor*> (this)->pollTranscribe();
    juce::ScopedLock sl (wordsLock);
    return words;
}
void GuttaSlicerAudioProcessor::setHeardWords (std::vector<HeardWord> w)
{
    std::vector<HeardWord> clean;
    for (auto& x : w)
    {
        if (! std::isfinite (x.start) || ! std::isfinite (x.end)
            || x.start < 0.0 || x.end <= x.start) continue;
        x.text = x.text.trim().removeCharacters ("|\n\r").substring (0, 64);
        if (x.text.isNotEmpty()) clean.push_back (x);
        if (int (clean.size()) >= 2048) break;
    }
    std::sort (clean.begin(), clean.end(),
               [] (const HeardWord& a, const HeardWord& b) { return a.start < b.start; });
    // Restored/set words win over deferred work: a stale clear or a
    // stale transcription landing after restore must not wipe them.
    learnGeneration.fetch_add (1);
    cancelTranscribe();
    pendingWordsClear.store (false);
    learning.store (false);
    learnArmed.store (false);
    juce::ScopedLock sl (wordsLock);
    words = std::move (clean);
    wordVersion.fetch_add (1);
    hasWords.store (! words.empty());
    wordStatus.store (words.empty() ? 0 : 2);
}
static juce::File findModelFile()
{
    const char* name = "ggml-base.en-q5_1.bin";
    // Bundle first: a stale cwd/env model must never beat the model
    // shipped inside this exact VST3. CRITICAL: currentExecutableFile is the HOST (LUNA.app), whose
    // parents never contain the VST3 bundle -- model was not found
    // in LUNA, so no words ever. dladdr finds THIS plugin binary:
    // .../GUTTA SLICER.vst3/Contents/MacOS/<bin> -> ../Resources.
#if ! JUCE_WINDOWS
    Dl_info info {};
    if (dladdr ((const void*) &findModelFile, &info) && info.dli_fname)
    {
        auto binDir = juce::File (juce::String::fromUTF8 (info.dli_fname))
                          .getParentDirectory();
        for (auto cand : { binDir.getParentDirectory()
                               .getChildFile ("Resources").getChildFile (name),
                           binDir.getChildFile ("Resources").getChildFile (name),
                           binDir.getChildFile (name) })
            if (cand.existsAsFile()) return cand;
    }
#endif
    if (auto env = juce::SystemStats::getEnvironmentVariable ("GUTTA_SLICER_MODEL", "");
        env.isNotEmpty())
        if (juce::File (env).existsAsFile()) return juce::File (env);
    auto cwd = juce::File::getCurrentWorkingDirectory()
                   .getChildFile ("models").getChildFile (name);
    if (cwd.existsAsFile()) return cwd;
    auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    for (auto dir = exe.getParentDirectory(); dir != juce::File();
         dir = dir.getParentDirectory())
    {
        for (auto cand : { dir.getChildFile ("Resources").getChildFile (name),
                           dir.getChildFile (name),
                           dir.getChildFile ("models").getChildFile (name) })
            if (cand.existsAsFile()) return cand;
        if (dir == dir.getParentDirectory()) break;
    }
    return {};
}
void GuttaSlicerAudioProcessor::cancelTranscribe()
{
    if (pendingJob) pendingJob->cancelled.store (true);
    pendingJob.reset();
    transcribing.store (false);
    pendingTranscribe.store (false);
}
void GuttaSlicerAudioProcessor::pollTranscribe()
{
    // Message thread only: service everything the audio thread deferred.
    if (pendingWordsClear.exchange (false))
    {
        { juce::ScopedLock sl (wordsLock); words.clear(); }
        wordVersion.fetch_add (1);
        hasWords.store (false);
    }
    auto job = pendingJob;
    if (job && job->done.load())
    {
        pendingJob.reset();
        transcribing.store (false);
        if (job->gen == learnGeneration.load() && ! job->cancelled.load())
        {
            if (job->clean.empty())
                wordStatus.store (hasWords.load() ? 2 : 3);
            else
            {
                juce::ScopedLock sl (wordsLock);
                auto clean = job->clean;
                if (job->append)
                {
                    for (auto& w : clean)
                    {
                        bool dup = false;
                        for (auto& old : words)
                            if (old.text == w.text
                                && std::abs (old.start - w.start) < 0.25)
                                dup = true;
                        if (! dup) words.push_back (w);
                    }
                    clean = words;
                }
                std::sort (clean.begin(), clean.end(),
                           [] (const HeardWord& a, const HeardWord& b)
                           { return a.start < b.start; });
                if (int (clean.size()) > 2048) clean.resize (2048);
                words = clean;
                wordVersion.fetch_add (1);
                hasWords.store (! words.empty());
                wordStatus.store (2);
            }
        }
    }
    if (pendingTranscribe.load() && ! transcribing.load())
    {
        pendingTranscribe.store (false);
        if (pendingGen.load() == learnGeneration.load())
            launchTranscribe (pendingFrom.load(), pendingAppend.load());
    }
}
void GuttaSlicerAudioProcessor::maybeChunkTranscribe()
{
    pollTranscribe();
    if (! learning.load() || transcribing.load()) return;
    // First words fast: first chunk at 3s, then 6s chunks. Waiting a
    // full 6s plus whisper time read as "nothing works" in LUNA.
    int need = chunkDone.load() == 0 ? 16000 * 3 : 16000 * 6;
    if (captionCount.load() - chunkDone.load() < need) return;
    int from = chunkDone.load();
    chunkDone.store (captionCount.load());
    launchTranscribe (from, true);
}
void GuttaSlicerAudioProcessor::launchTranscribe (int fromSample, bool append)
{
    // Snapshot PCM/model/offset here; detached thread owns them and
    // the result job only. No `this` capture: removal/SR-change
    // cannot hang or dangle. One whisper ctx at a time incl. init.
    int count = chunkDone.load();
    if (count - fromSample > 16000 * 12) // bound whisper latency on Air
        fromSample = count - 16000 * 12;
    if (captionAudio.empty()) { wordStatus.store (3); return; }
    if (count - fromSample > int (captionAudio.size()))
        fromSample = count - int (captionAudio.size());
    if (count - fromSample <= 8000)
    { wordStatus.store (hasWords.load() ? 2 : 3); return; }
    auto model = findModelFile();
    if (! model.existsAsFile())
    { wordStatus.store (hasWords.load() ? 2 : 3); return; }
    std::vector<float> pcm (size_t (count - fromSample));
    for (int i = fromSample; i < count; ++i)
        pcm[size_t (i - fromSample)] =
            captionAudio[size_t (i % int (captionAudio.size()))];
    double offset = captionStartPos + double (fromSample) / 16000.0;
    auto job = std::make_shared<TranscribeJob>();
    job->append = append;
    job->gen = learnGeneration.load();
    pendingJob = job;
    wordStatus.store (1);
    transcribing.store (true);
    juce::String modelPath = model.getFullPathName();
    std::thread ([job, pcm = std::move (pcm), offset, modelPath]
    {
        std::lock_guard<std::mutex> wg (whisperMutex);
        if (job->cancelled.load()) { job->done.store (true); return; }
        // Cache ctx: reloading the 57MB model every chunk on a
        // 2017 Air made words lag minutes behind the song.
        static whisper_context* cachedCtx = nullptr;
        static juce::String cachedPath;
        if (cachedCtx == nullptr || cachedPath != modelPath)
        {
            if (cachedCtx) whisper_free (cachedCtx);
            whisper_context_params cp = whisper_context_default_params();
            cp.use_gpu = false;
            cp.flash_attn = false;
            cachedCtx = whisper_init_from_file_with_params (
                modelPath.toRawUTF8(), cp);
            cachedPath = modelPath;
        }
        whisper_context* ctx = cachedCtx;
        if (ctx == nullptr) { job->done.store (true); return; }
        whisper_full_params wp =
            whisper_full_default_params (WHISPER_SAMPLING_GREEDY);
        wp.language = "en";
        wp.translate = false;
        wp.no_context = true;
        wp.single_segment = false;
        wp.print_progress = false;
        wp.print_realtime = false;
        wp.print_timestamps = false;
        wp.print_special = false;
        wp.token_timestamps = true;
        wp.split_on_word = true;
        wp.max_len = 0;
        wp.suppress_blank = true;
        wp.temperature = 0.0f;
        wp.n_threads = juce::jlimit (1, 4,
            int (std::thread::hardware_concurrency()));
        wp.abort_callback = [] (void* ud)
        { return static_cast<TranscribeJob*> (ud)->cancelled.load(); };
        wp.abort_callback_user_data = job.get();
        int rc = whisper_full (ctx, wp, pcm.data(), int (pcm.size()));
        std::vector<HeardWord> heard;
        if (rc == 0 && ! job->cancelled.load())
        {
            int nseg = whisper_full_n_segments (ctx);
            for (int i = 0; i < nseg; ++i)
            {
                int ntok = whisper_full_n_tokens (ctx, i);
                HeardWord cur;
                bool open = false;
                auto flush = [&]
                {
                    if (open && cur.text.trim().isNotEmpty())
                    {
                        cur.text = cur.text.trim().toUpperCase();
                        heard.push_back (cur);
                    }
                    open = false;
                    cur = {};
                };
                for (int t = 0; t < ntok; ++t)
                {
                    auto td = whisper_full_get_token_data (ctx, i, t);
                    juce::String tok = juce::String::fromUTF8 (
                        whisper_full_get_token_text (ctx, i, t));
                    if (tok.startsWith ("[") || tok.containsIgnoreCase ("music")
                        || tok.containsChar (juce::juce_wchar (0x266a)))
                        continue;
                    bool startsWord = tok.startsWith (" ") || ! open;
                    if (startsWord) flush();
                    if (! open)
                    {
                        open = true;
                        cur.start = offset + double (td.t0) / 100.0;
                    }
                    cur.text += tok;
                    cur.end = offset + double (td.t1) / 100.0;
                }
                flush();
            }
        }
        // ctx cached above, freed only when model path changes.
        for (auto& w : heard)
        {
            juce::String t;
            for (auto ch : w.text)
                if (juce::CharacterFunctions::isLetterOrDigit (ch) || ch == '\'')
                    t += ch;
            if (t.isNotEmpty() && w.end > w.start)
            { w.text = t; job->clean.push_back (w); }
        }
        job->done.store (true);
    }).detach();
}
// ---- Paint-on-words effect engine (pictured buttons, exact) ----
// Every pictured effect is its own move, different from the rest.
// Only DOUBLE (both pictured DOUBLE buttons) doubles. All moves run
// on the vocal centre (mid) only; stereo side (beat) passes dry,
// except THROWBACK whose vocal echo ping-pongs L/R by design while
// the beat underneath stays dry. Mono-centre beat shares centre.
void GuttaSlicerAudioProcessor::addMark (double pos, int move, double dur)
{
    if (! std::isfinite (pos) || pos < 0.0 || move < 0 || move > 20) return;
    if (move == 18) { eraseMarkAt (pos); return; } // WIPE paints off
    for (int i = 0; i < markCount.load(); ++i)
        if (std::abs (marks[size_t (i)].pos.load() - pos) < 0.001)
        {
            if (marks[size_t (i)].move.load() == move)
            { eraseMarkAt (pos); return; } // click highlighted word pops off
            marks[size_t (i)].move.store (move);
            marks[size_t (i)].dur.store (dur);
            markVersion.fetch_add (1);
            return;
        }
    int n = markCount.load();
    if (n >= 256) return;
    marks[size_t (n)].pos.store (pos);
    marks[size_t (n)].move.store (move);
    marks[size_t (n)].dur.store (dur);
    markCount.store (n + 1);
    markVersion.fetch_add (1);
}
void GuttaSlicerAudioProcessor::eraseMarkAt (double pos)
{
    int n = markCount.load();
    for (int i = 0; i < n; ++i)
        if (std::abs (marks[size_t (i)].pos.load() - pos) < 0.05)
        {
            marks[size_t (i)].pos.store (marks[size_t (n - 1)].pos.load());
            marks[size_t (i)].move.store (marks[size_t (n - 1)].move.load());
            marks[size_t (i)].dur.store (marks[size_t (n - 1)].dur.load());
            markCount.store (n - 1);
            markVersion.fetch_add (1);
            return;
        }
}
void GuttaSlicerAudioProcessor::clearMarks()
{ markCount.store (0); markVersion.fetch_add (1); }
float GuttaSlicerAudioProcessor::ringDelay (double delaySec) const
{
    int len = fxBuffer.getNumSamples();
    if (len <= 0) return 0.0f;
    double d = juce::jlimit (0.0, double (len - 2), delaySec * currentSampleRate);
    double rp = double (fxWrite) - d;
    while (rp < 0) rp += len;
    int i0 = int (rp) % len, i1 = (i0 + 1) % len;
    float f = float (rp - std::floor (rp));
    return fxBuffer.getSample (0, i0) * (1.0f - f)
         + fxBuffer.getSample (0, i1) * f;
}
float GuttaSlicerAudioProcessor::snapAt (double frac) const
{
    if (snapLen <= 1) return 0.0f;
    double p = juce::jlimit (0.0, 1.0, frac) * double (snapLen - 1);
    int i0 = int (p), i1 = juce::jmin (snapLen - 1, i0 + 1);
    float f = float (p - i0);
    return snapBuffer.getSample (0, i0) * (1.0f - f)
         + snapBuffer.getSample (0, i1) * f;
}
float GuttaSlicerAudioProcessor::pitchShift (float, double ratio)
{
    // Two-tap crossfaded delay pitch shift on the vocal centre.
    const double grain = 0.05; // 50ms grain
    pitchPhase += (1.0 - ratio) / (grain * currentSampleRate);
    if (pitchPhase >= 1.0) pitchPhase -= 1.0;
    if (pitchPhase < 0.0) pitchPhase += 1.0;
    double p2 = pitchPhase + 0.5; if (p2 >= 1.0) p2 -= 1.0;
    float w1 = float (std::sin (pitchPhase * juce::MathConstants<double>::pi));
    float w2 = float (std::sin (p2 * juce::MathConstants<double>::pi));
    return ringDelay (pitchPhase * grain) * w1 * w1
         + ringDelay (p2 * grain) * w2 * w2;
}
void GuttaSlicerAudioProcessor::fireMove (int move, double windowSec)
{
    // Snapshot the vocal window that just played (preallocated,
    // bounded copy, no allocation) for reverse/tape/freeze moves.
    fxWindowSec = juce::jlimit (0.15, 2.0, windowSec);
    int want = juce::jlimit (64, snapBuffer.getNumSamples(),
                             int (fxWindowSec * currentSampleRate));
    snapLen = want;
    int len = fxBuffer.getNumSamples();
    for (int i = 0; i < want; ++i)
    {
        int src = fxWrite - want + i;
        src = ((src % len) + len) % len;
        snapBuffer.setSample (0, i, fxBuffer.getSample (0, src));
    }
    activeMove.store (move);
    fxRemaining = want;
    fxElapsed = 0;
    bpX1 = bpX2 = bpY1 = bpY2 = 0.0f;
    if (move == 20) // AUTO: estimate f0, snap ratio to nearest semitone
    {
        autoRatio = 1.0;
        int n = juce::jmin (snapLen, 4096);
        double best = 1e18; int bestLag = 0;
        int minLag = int (currentSampleRate / 400.0);
        int maxLag = int (currentSampleRate / 80.0);
        for (int lag = minLag; lag <= maxLag && lag < n; ++lag)
        {
            double err = 0.0;
            for (int i = 0; i + lag < n; i += 2)
            {
                double d = snapBuffer.getSample (0, i)
                         - snapBuffer.getSample (0, i + lag);
                err += d * d;
            }
            if (err < best) { best = err; bestLag = lag; }
        }
        if (bestLag > 0)
        {
            double f0 = currentSampleRate / double (bestLag);
            double semis = 12.0 * std::log2 (f0 / 440.0);
            double snapped = std::round (semis);
            autoRatio = std::pow (2.0, (snapped - semis) / 12.0);
            autoRatio = juce::jlimit (0.89, 1.12, autoRatio);
        }
    }
}
float GuttaSlicerAudioProcessor::fxSample (float mid, float& sideAdd,
                                           float decayFb, float sliceSec)
{
    sideAdd = 0.0f;
    int move = activeMove.load();
    if (move < 0 || fxRemaining <= 0) return mid;
    double t = fxWindowSec > 0 ? double (fxElapsed) / (fxWindowSec * currentSampleRate) : 1.0;
    t = juce::jlimit (0.0, 1.0, t);
    float out = mid;
    auto gate = [this] (double hz, double duty)
    {
        double ph = std::fmod (double (fxElapsed) / currentSampleRate * hz, 1.0);
        return ph < duty ? 1.0f : 0.0f;
    };
    switch (move)
    {
        case 0: // REVERSE: reversed vocal swell + reverse-reverb tail
            decayState = juce::jlimit (-1.5f, 1.5f,
                snapAt (1.0 - t) + decayState * (0.55f + decayFb));
            out = decayState * float (0.25 + 0.75 * t * t);
            break;
        case 1: // STUTTER: first slice gated-repeat, fast
        {
            double seg = 1.0 / 16.0;
            double ph = std::fmod (t, seg) / seg;
            out = snapAt (ph * seg) * gate (16.0 / juce::jmax (0.15, fxWindowSec), 0.55);
            break;
        }
        case 2: // TAPE: long slow drag, pitch falls with playback
            out = snapAt (t - 0.475 * t * t) * float (1.0 - 0.35 * t);
            break;
        case 3: // DEMON: sub-octave growl under the vocal
            out = mid * 0.55f + pitchShift (mid, 0.5) * 0.95f;
            out = std::tanh (out * 1.6f);
            break;
        case 4: // ANGEL: octave + fifth harmony, shimmer tail
            decayState = juce::jlimit (-1.5f, 1.5f,
                pitchShift (mid, 2.0) * 0.5f + decayState * (0.5f + decayFb));
            out = mid * 0.7f + pitchShift (mid, 1.498) * 0.45f + decayState * 0.5f;
            break;
        case 5: case 12: // DOUBLE: the ONLY double, 28ms slap
            out = mid + ringDelay (0.028) * 0.72f;
            break;
        case 6: // PHONE: 300-3400 band, slight drive
        {
            // One-pole HP 300 + LP 3400 cascade on centre only.
            lpState += 0.42f * (mid - lpState);
            float hp = lpState - bpX1; bpX1 += 0.04f * (lpState - bpX1);
            out = std::tanh (hp * 2.2f) * 0.9f;
            break;
        }
        case 7: // RISE: reverse build-up into the word
            out = snapAt (1.0 - t) * float (t * t * 1.2);
            break;
        case 8: // CHOP: slice gate at chop rate
            out = mid * gate (8.0 / juce::jmax (0.15, fxWindowSec) * 2.0, 0.62);
            break;
        case 9: // FREEZE: granular sustain of the captured slice
        {
            double seg = 0.22;
            double ph = std::fmod (t, seg) / seg;
            float w = float (std::sin (ph * juce::MathConstants<double>::pi));
            out = snapAt (0.45 + ph * seg) * (0.35f + 0.65f * w);
            break;
        }
        case 10: // WARP: pitch bend half -> double across the word
            out = pitchShift (mid, std::pow (2.0, -1.0 + 2.0 * t));
            break;
        case 11: // RAT-TAT: ratchet bursts, decaying
            out = mid * gate (24.0 / juce::jmax (0.15, fxWindowSec), 0.4)
                * float (1.0 - 0.6 * t);
            break;
        case 13: // THROWBACK: ping-pong vocal echo, beat dry under it
        {
            float echo = ringDelay (juce::jmax (0.08, double (sliceSec)));
            echoState = juce::jlimit (-1.5f, 1.5f, echo + echoState * decayFb);
            double rep = std::floor (double (fxElapsed)
                                     / (juce::jmax (0.08, double (sliceSec))
                                        * currentSampleRate));
            float pan = std::fmod (rep, 2.0) < 1.0 ? 0.75f : -0.75f;
            out = mid + echoState * 0.55f;
            sideAdd = echoState * pan; // vocal echo pans, beat untouched
            break;
        }
        case 14: // TIN CAN: resonant comb, metallic ring
        {
            float comb = ringDelay (0.007);
            decayState = juce::jlimit (-1.5f, 1.5f, mid + comb * 0.72f);
            out = decayState * 0.8f;
            break;
        }
        case 15: // REEL SLOW: pitch-kept stretch, granular overlap
        {
            double grain = 0.09;
            double base = t * 0.5;
            double ph = std::fmod (double (fxElapsed) / currentSampleRate, grain) / grain;
            float w = float (std::sin (ph * juce::MathConstants<double>::pi));
            out = snapAt (base + ph * grain / fxWindowSec) * w
                + snapAt (base + std::fmod (ph + 0.5, 1.0) * grain / fxWindowSec) * (1.0f - w);
            break;
        }
        case 16: // HALO: fifth + shimmer halo around the vocal
            decayState = juce::jlimit (-1.5f, 1.5f,
                pitchShift (mid, 2.0) * 0.4f + decayState * (0.6f + decayFb));
            out = mid * 0.8f + pitchShift (mid, 1.498) * 0.5f + decayState * 0.45f;
            break;
        case 17: // BASEMENT: deep octave, dark and heavy
            lpState += 0.08f * (pitchShift (mid, 0.5) - lpState);
            out = mid * 0.35f + lpState * 1.25f;
            break;
        case 18: // WIPE: dry (painting it erases; firing is dry)
            out = mid;
            break;
        case 19: // SOLO: word upfront, presence, no replay/double
            out = std::tanh (mid * 1.9f) * 0.95f;
            break;
        case 20: // AUTO: semitone-snapped pitch correction
            out = pitchShift (mid, autoRatio);
            break;
        default: out = mid; break;
    }
    if (! std::isfinite (out)) out = 0.0f;
    return juce::jlimit (-1.8f, 1.8f, out);
}
void GuttaSlicerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                              juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int bufLen = sliceBuffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0 || bufLen <= 0) return;
    const double sr = currentSampleRate;
    const double blockDur = double (numSamples) / sr;
    // Transport: words read first go on play, LEARN optional.
    bool playing = false, havePos = false;
    double pos = -1.0;
    if (auto* ph = getPlayHead())
        if (auto pp = ph->getPosition())
        {
            playing = pp->getIsPlaying();
            havePos = true;
            if (pp->getTimeInSeconds()) pos = *pp->getTimeInSeconds();
        }
    if (! havePos) playing = true; // standalone: own clock
    if (playing && (! std::isfinite (pos) || pos < 0.0))
    {
        playClock.store (playClock.load() + blockDur);
        pos = playClock.load();
    }
    float inPeak = 0.0f;
    for (int ch = 0; ch < numCh; ++ch)
        for (int i = 0; i < numSamples; ++i)
        {
            float v = buffer.getSample (ch, i);
            if (std::isfinite (v)) inPeak = juce::jmax (inPeak, std::abs (v));
        }
    const bool audible = inPeak > 0.001f;
    const double prevPos = lastPos.load();
    const bool jumped = playing && prevPos >= 0.0
                        && std::abs (pos - prevPos) > blockDur + 0.05;
    if (! playing && wasPlaying && learning.load())
    {
        // Stopped: read the tail chunk (deferred to message thread).
        learning.store (false);
        if (captionCount.load() - chunkDone.load() <= 8000)
            wordStatus.store (hasWords.load() ? 2 : 3);
        else
        {
            int from = chunkDone.load();
            chunkDone.store (captionCount.load());
            pendingFrom.store (from);
            pendingAppend.store (from > 0);
            pendingGen.store (learnGeneration.load());
            pendingTranscribe.store (true);
        }
    }
    if (playing && jumped)
    {
        // Seek/loop/restart elsewhere: words clear, read from the
        // landing playhead first go, no stuck words from the old spot.
        playClock.store (pos);
        learning.store (false);
        learnArmed.store (true);
        learnGeneration.fetch_add (1);
        pendingTranscribe.store (false);
        pendingWordsClear.store (true);
        hasWords.store (false);
        wordStatus.store (0);
        activeMove.store (-1); fxRemaining = 0;
    }
    if (playing && audible && ! learning.load()
        && (learnArmed.load() || ! hasWords.load()))
    {
        // First go on play: capture starts at the first audible
        // sample, no LEARN press, no second pass, no typing.
        learnArmed.store (false);
        learning.store (true);
        captionCount.store (0);
        chunkDone.store (0);
        captionStartPos = pos;
        captionPhase = 0.0;
        learnGeneration.fetch_add (1);
        pendingTranscribe.store (false);
        pendingWordsClear.store (true);
        hasWords.store (false);
        wordStatus.store (1);
    }
    wasPlaying = playing;
    if (playing) lastPos.store (pos + blockDur);
    // Painted words fire when the playhead crosses their mark.
    if (playing)
        for (int i = 0; i < markCount.load(); ++i)
        {
            double mp = marks[size_t (i)].pos.load();
            if (mp >= pos && mp < pos + blockDur
                && pendingFireCount < int (pendingFires.size()))
            {
                pendingFires[size_t (pendingFireCount++)] = {
                    marks[size_t (i)].move.load(),
                    int ((mp - pos) * sr),
                    marks[size_t (i)].dur.load() };
            }
        }

    const float mix = juce::jlimit (0.0f, 1.0f, pMix->load());
    const bool freeze = pFreeze->load() > 0.5f;
    const bool effected = pAb->load() > 0.5f; // A dry / B effected
    const int repeats = juce::jlimit (1, 8, int (pRepeats->load() + 0.5f));
    const int sliceSamples = juce::jlimit (64, bufLen,
        int (juce::jlimit (0.01f, 1.0f, pSliceLen->load()) * sr) / repeats);
    const double readStep = std::pow (2.0,
        (juce::jlimit (0.0f, 1.0f, pRate->load()) - 0.5) * 2.0); // RATE
    const float decayFb = juce::jlimit (0.0f, 100.0f, pDecay->load())
                          / 100.0f * 0.35f; // DECAY feedback
    const float outGain = std::pow (10.0f,
        juce::jlimit (-12.0f, 12.0f, pOutput->load()) / 20.0f); // OUTPUT
    float outPeak = 0.0f;
    const bool capture = learning.load() && playing && ! captionAudio.empty();
    int capAt = captionCount.load();
    const int capRing = int (captionAudio.size());
    int capIdx = capRing > 0 ? capAt % capRing : 0;
    const double capStep = 16000.0 / sr;
    // Zero allocations, no locks, no lookups in this loop. Vocal
    // centre (mid) does the slice/FIR + caption capture; stereo
    // side (beat) passes dry sample-exact. Mono centre beat content
    // shares the centre and can be effected -- honest limit.
    for (int i = 0; i < numSamples; ++i)
    {
        float dryL = buffer.getSample (0, i);
        float dryR = numCh > 1 ? buffer.getSample (1, i) : dryL;
        if (! std::isfinite (dryL)) dryL = 0.0f;
        if (! std::isfinite (dryR)) dryR = 0.0f;
        const float mid = (dryL + dryR) * 0.5f;
        const float side = (dryL - dryR) * 0.5f;
        if (capture)
        {
            captionPhase += capStep;
            while (captionPhase >= 1.0)
            {
                captionPhase -= 1.0;
                captionAudio[size_t (capIdx)] = mid;
                if (++capIdx >= capRing) capIdx = 0;
                ++capAt;
            }
        }
        if (! freeze) sliceBuffer.setSample (0, writePos, mid);
        if (fxBuffer.getNumSamples() > 0)
        {
            fxBuffer.setSample (0, fxWrite, mid);
            fxWrite = (fxWrite + 1) % fxBuffer.getNumSamples();
        }
        for (int q = 0; q < pendingFireCount; ++q)
            if (pendingFires[size_t (q)].delay-- <= 0)
            {
                double dur = pendingFires[size_t (q)].dur;
                fireMove (pendingFires[size_t (q)].move,
                          dur > 0.0 ? juce::jlimit (0.15, 2.0, dur)
                                    : juce::jlimit (0.15, 2.0,
                                          double (pSliceLen->load()) * 2.0));
                pendingFires[size_t (q)] = pendingFires[size_t (--pendingFireCount)];
                --q;
            }
        // Slice read trails the write head by one slice, cycling at
        // RATE/REPEATS/LENGTH; FIR cutoff colours it. This is the
        // wet centre when no painted effect is firing, so every
        // pictured chop knob is audible (was discarded = dead).
        int rp = writePos - sliceSamples + readPos;
        rp = ((rp % bufLen) + bufLen) % bufLen;
        float sliced = sliceBuffer.getSample (0, rp);
        float filtered = fir->filterL.processSample (sliced);
        float sideAdd = 0.0f;
        float fxMid = (effected && activeMove.load() >= 0 && fxRemaining > 0)
            ? fxSample (mid, sideAdd, decayFb, pSliceLen->load())
            : filtered;
        if (fxRemaining > 0) { --fxRemaining; ++fxElapsed; }
        if (fxRemaining <= 0) activeMove.store (-1);
        float wetMid = effected ? mid * (1.0f - mix) + fxMid * mix : mid;
        if (! std::isfinite (wetMid)) wetMid = 0.0f;
        float outL = (wetMid + side + sideAdd * mix) * outGain;
        float outR = (wetMid - side - sideAdd * mix) * outGain;
        outPeak = juce::jmax (outPeak,
                              juce::jmax (std::abs (outL), std::abs (outR)));
        buffer.setSample (0, i, outL);
        if (numCh > 1) buffer.setSample (1, i, outR);
        if (! freeze) writePos = (writePos + 1) % bufLen;
        readPosF += readStep;
        if (readPosF >= sliceSamples) readPosF = std::fmod (readPosF, double (sliceSamples));
        readPos = juce::jlimit (0, sliceSamples - 1, int (readPosF));
    }
    if (capture) captionCount.store (capAt);
    inputLevel.store (inPeak);
    outputLevel.store (outPeak);
}
void GuttaSlicerAudioProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    juce::String ws;
    for (auto& w : heardWords())
        ws += w.text + "|" + juce::String (w.start, 3) + "|"
              + juce::String (w.end, 3) + "\n";
    state.setProperty ("heardWords", ws, nullptr);
    juce::String ms;
    for (int i = 0; i < markCount.load(); ++i)
        ms += juce::String (marks[size_t (i)].pos.load(), 3) + "|"
            + juce::String (marks[size_t (i)].move.load()) + "|"
            + juce::String (marks[size_t (i)].dur.load(), 3) + "\n";
    state.setProperty ("paintedMarks", ms, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}
void GuttaSlicerAudioProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            restoringState = true;
            apvts.replaceState (state);
            restoringState = false;
            std::vector<HeardWord> hw;
            for (auto& line : juce::StringArray::fromLines (
                     state.getProperty ("heardWords", "").toString()))
            {
                auto parts = juce::StringArray::fromTokens (line, "|", "");
                if (parts.size() == 3)
                    hw.push_back ({ parts[0], parts[1].getDoubleValue(),
                                    parts[2].getDoubleValue() });
            }
            if (! hw.empty()) setHeardWords (std::move (hw));
            clearMarks();
            for (auto& line : juce::StringArray::fromLines (
                     state.getProperty ("paintedMarks", "").toString()))
            {
                auto parts = juce::StringArray::fromTokens (line, "|", "");
                if (parts.size() >= 2)
                    addMark (parts[0].getDoubleValue(), parts[1].getIntValue(),
                             parts.size() >= 3 ? parts[2].getDoubleValue() : 0.0);
            }
        }
}
juce::AudioProcessorEditor* GuttaSlicerAudioProcessor::createEditor()
{
    return new GuttaSlicerAudioProcessorEditor (*this);
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GuttaSlicerAudioProcessor();
}
// DO NOT TOUCH
