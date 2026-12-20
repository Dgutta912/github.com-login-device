// GUTTA SLICER v1.0.13 — real-words caption worker (see header).
// Decoding params are the bench-proven set on 100 NICCO: language=auto,
// translate=false, token_timestamps, split_on_word, max_len=1,
// beam 5 / best_of 5, suppress-NST and no-context left at defaults
// (both proven worse on that song). n_threads is capped at 2 so LUNA
// keeps its cores on the 2017 8 GB MacBook Air.
#include "CaptionWorker.h"

#include <whisper.h>

#include <algorithm>
#include <cmath>
#include <mutex>

namespace
{
    // ---- process-wide shared whisper context (one model load) ----
    std::mutex sharedMutex;        // guards context + refcount
    std::mutex jobSerialMutex;     // whisper_full is not thread-safe per context
    whisper_context* sharedCtx = nullptr;
    juce::String sharedCtxModelPath;
    int sharedRefCount = 0;   // jobs currently holding the context
    int sharedWorkerCount = 0; // live CaptionWorkers (context cache lifetime)

    whisper_context* acquireContext (const juce::File& modelFile)
    {
        std::lock_guard<std::mutex> guard (sharedMutex);
        if (sharedCtx != nullptr
            && sharedCtxModelPath != modelFile.getFullPathName())
        {
            // Model path changed (override/reinstall): drop the old one
            // only when nobody is using it.
            if (sharedRefCount > 0)
                return nullptr;
            whisper_free (sharedCtx);
            sharedCtx = nullptr;
            sharedCtxModelPath.clear();
        }
        if (sharedCtx == nullptr)
        {
            auto cparams = whisper_context_default_params();
            cparams.use_gpu = false; // CPU-only build, every platform
            sharedCtx = whisper_init_from_file_with_params (
                modelFile.getFullPathName().toRawUTF8(), cparams);
            if (sharedCtx == nullptr)
                return nullptr;
            sharedCtxModelPath = modelFile.getFullPathName();
        }
        ++sharedRefCount;
        return sharedCtx;
    }

    void maybeFreeContextLocked()
    {
        if (sharedRefCount == 0 && sharedWorkerCount == 0 && sharedCtx != nullptr)
        {
            // Last Slicer instance gone: give the ~293 MB back.
            whisper_free (sharedCtx);
            sharedCtx = nullptr;
            sharedCtxModelPath.clear();
        }
    }

    void releaseContext()
    {
        std::lock_guard<std::mutex> guard (sharedMutex);
        if (sharedRefCount > 0)
            --sharedRefCount;
        maybeFreeContextLocked();
    }

    void workerBorn()
    {
        std::lock_guard<std::mutex> guard (sharedMutex);
        ++sharedWorkerCount;
        // Keep whisper/ggml chatter out of the DAW console.
        whisper_log_set ([] (ggml_log_level, const char*, void*) {}, nullptr);
    }

    void workerDied()
    {
        std::lock_guard<std::mutex> guard (sharedMutex);
        if (sharedWorkerCount > 0)
            --sharedWorkerCount;
        maybeFreeContextLocked();
    }

    bool isNonSpeechLabel (const juce::String& raw)
    {
        auto t = raw.trim();
        if (t.isEmpty())
            return true;
        auto lower = t.toLowerCase();
        if (lower == "[music]" || lower == "[blank_audio]"
            || lower == "[silence]" || lower == "[noise]"
            || lower == "(music)" || lower == "[applause]"
            || lower == "[laughter]")
            return true;
        // Bracketed stage directions and pure punctuation/music notes
        // are never presented as lyrics.
        if (t.startsWithChar ('[') && t.endsWithChar (']'))
            return true;
        bool anyAlnum = false;
        for (auto c : t)
            if (juce::CharacterFunctions::isLetterOrDigit (c))
                anyAlnum = true;
        return ! anyAlnum;
    }

    struct AbortState
    {
        std::atomic<bool>* flag = nullptr;
        juce::Thread* thread = nullptr;
    };

    bool abortCallback (void* userData)
    {
        auto* state = static_cast<AbortState*> (userData);
        if (state == nullptr)
            return false;
        if (state->flag != nullptr && state->flag->load())
            return true;
        return state->thread != nullptr && state->thread->threadShouldExit();
    }

    struct ProgressState
    {
        int generation = 0;
        std::function<void (int, double)>* callback = nullptr;
    };

    void progressCallback (whisper_context*, whisper_state*, int progress, void* userData)
    {
        auto* state = static_cast<ProgressState*> (userData);
        if (state != nullptr && state->callback != nullptr && *state->callback)
            (*state->callback) (state->generation,
                                juce::jlimit (0.0, 1.0, progress / 100.0));
    }
}

CaptionWorker::CaptionWorker()
    : juce::Thread ("GUTTA SLICER captions")
{
    workerBorn();
}

CaptionWorker::~CaptionWorker()
{
    stopAndWait();
    workerDied();
}

void CaptionWorker::setModelFileOverride (const juce::File& file)
{
    const juce::ScopedLock sl (jobLock);
    modelOverride = file;
}

juce::File CaptionWorker::findModelFile (const juce::File& overrideFile)
{
    juce::Array<juce::File> candidates;

    if (overrideFile != juce::File())
        candidates.add (overrideFile);

    if (auto env = juce::SystemStats::getEnvironmentVariable ("DGUTTA_SLICER_MODEL", {});
        env.isNotEmpty())
        candidates.add (juce::File (env));

    const auto modelName = "ggml-base-q5_1.bin";

   #if JUCE_MAC
    // Installed once, shared by AU + VST3:
    // /Library/Application Support/DGUTTA912/GUTTA SLICER/…
    candidates.add (juce::File ("/Library/Application Support/DGUTTA912/GUTTA SLICER")
                        .getChildFile (modelName));
    // Per-user copy the postinstall drops (AU sandbox fallback):
    // ~/Library/Application Support/DGUTTA912/GUTTA SLICER/…
    candidates.add (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                        .getChildFile ("Application Support/DGUTTA912/GUTTA SLICER")
                        .getChildFile (modelName));
   #elif JUCE_WINDOWS
    // {commonappdata}\DGUTTA912\GUTTA SLICER\… (ProgramData)
    candidates.add (juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory)
                        .getChildFile ("DGUTTA912/GUTTA SLICER")
                        .getChildFile (modelName));
    candidates.add (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                        .getChildFile ("DGUTTA912/GUTTA SLICER")
                        .getChildFile (modelName));
   #else
    candidates.add (juce::File ("/opt/DGUTTA912/GUTTA SLICER").getChildFile (modelName));
    candidates.add (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                        .getChildFile ("DGUTTA912/GUTTA SLICER")
                        .getChildFile (modelName));
   #endif

    // Bundle Resources fallback (Mac: Contents/MacOS/<bin> ->
    // Contents/Resources; Windows VST3: Contents/x86_64-win -> ../Resources).
    auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    candidates.add (exe.getParentDirectory().getParentDirectory()
                        .getChildFile ("Resources").getChildFile (modelName));
    candidates.add (exe.getParentDirectory().getChildFile ("Resources").getChildFile (modelName));
    candidates.add (exe.getParentDirectory().getChildFile (modelName));

    for (auto& f : candidates)
        if (f.existsAsFile() && f.getSize() == expectedModelBytes)
            return f;
    return {};
}

bool CaptionWorker::enqueue (std::vector<float> mono16k, double windowStartSec,
                             double windowEndSec, int generation)
{
    if (mono16k.size() < 16000) // under a second: nothing to read
        return false;
    {
        const juce::ScopedLock sl (jobLock);
        if (busy.load() || hasPendingJob)
            return false;
        pendingJob.mono16k = std::move (mono16k);
        pendingJob.windowStartSec = windowStartSec;
        pendingJob.windowEndSec = windowEndSec;
        pendingJob.generation = generation;
        hasPendingJob = true;
        abortFlag.store (false);
        busy.store (true);
    }
    if (! isThreadRunning())
        startThread (juce::Thread::Priority::low);
    notify();
    return true;
}

void CaptionWorker::cancelCurrent()
{
    abortFlag.store (true);
    notify();
}

void CaptionWorker::stopAndWait()
{
    abortFlag.store (true);
    signalThreadShouldExit();
    notify();
    stopThread (30000);
}

void CaptionWorker::run()
{
    while (! threadShouldExit())
    {
        Job job;
        juce::File overrideFile;
        {
            const juce::ScopedLock sl (jobLock);
            if (! hasPendingJob)
            {
                busy.store (false);
            }
            else
            {
                job = std::move (pendingJob);
                pendingJob = Job();
                hasPendingJob = false;
                overrideFile = modelOverride;
            }
        }
        if (job.mono16k.empty())
        {
            wait (250);
            continue;
        }

        CaptionJobResult result;
        result.generation = job.generation;
        result.windowStartSec = job.windowStartSec;
        result.windowEndSec = job.windowEndSec;

        auto modelFile = findModelFile (overrideFile);
        if (modelFile == juce::File())
        {
            result.modelMissing = true;
            if (onResult)
                onResult (result);
            continue;
        }

        // Serialise across instances: one context, one job at a time.
        std::unique_lock<std::mutex> serial (jobSerialMutex);
        if (abortFlag.load() || threadShouldExit())
        {
            result.aborted = true;
            if (onResult)
                onResult (result);
            continue;
        }

        auto* ctx = acquireContext (modelFile);
        if (ctx == nullptr)
        {
            result.modelMissing = true; // load failed: same honest fallback
            if (onResult)
                onResult (result);
            continue;
        }

        auto params = whisper_full_default_params (WHISPER_SAMPLING_BEAM_SEARCH);
        params.n_threads = 2;                 // leave LUNA its cores
        params.translate = false;             // words as sung, any language
        params.language = "auto";             // multilingual model
        params.token_timestamps = true;
        params.split_on_word = true;
        params.max_len = 1;                   // one word per caption box
        params.beam_search.beam_size = 5;
        params.greedy.best_of = 5;
        params.print_special = false;
        params.print_progress = false;
        params.print_realtime = false;
        params.print_timestamps = false;
        params.suppress_nst = false;          // proven: suppressing hurt NICCO
        params.no_context = false;            // proven: no-context hurt NICCO

        AbortState abortState { &abortFlag, this };
        params.abort_callback = &abortCallback;
        params.abort_callback_user_data = &abortState;

        ProgressState progressState { job.generation, &onProgress };
        params.progress_callback = &progressCallback;
        params.progress_callback_user_data = &progressState;

        const int rc = whisper_full (ctx, params, job.mono16k.data(),
                                     (int) job.mono16k.size());

        if (abortFlag.load() || threadShouldExit())
        {
            result.aborted = true;
        }
        else if (rc != 0)
        {
            result.ok = false;
        }
        else
        {
            result.ok = true;
            if (auto langId = whisper_full_lang_id (ctx); langId >= 0)
                if (auto* lang = whisper_lang_str (langId))
                    result.language = lang;

            const int nSegments = whisper_full_n_segments (ctx);
            for (int i = 0; i < nSegments; ++i)
            {
                const char* text = whisper_full_get_segment_text (ctx, i);
                if (text == nullptr)
                    continue;
                auto label = juce::String::fromUTF8 (text).trim();
                if (isNonSpeechLabel (label))
                    continue;
                // Segment times are centiseconds inside the window.
                const double t0 = job.windowStartSec
                                + whisper_full_get_segment_t0 (ctx, i) / 100.0;
                const double t1 = job.windowStartSec
                                + whisper_full_get_segment_t1 (ctx, i) / 100.0;
                if (t1 < job.windowStartSec - 0.05 || t0 > job.windowEndSec + 0.05)
                    continue;
                CaptionWordData word;
                word.songSec = juce::jmax (job.windowStartSec, t0);
                word.lenMs = juce::jlimit (70.0, 900.0, (t1 - t0) * 1000.0);
                word.label = label;
                // Overlap-window duplicate: same time + same word.
                bool dup = false;
                for (auto& existing : result.words)
                    if (std::abs (existing.songSec - word.songSec) < 0.05
                        && existing.label.equalsIgnoreCase (word.label))
                        dup = true;
                if (! dup)
                    result.words.push_back (std::move (word));
            }
            std::sort (result.words.begin(), result.words.end(),
                       [] (const CaptionWordData& a, const CaptionWordData& b)
                       { return a.songSec < b.songSec; });
            // Clamp zero/tiny lengths from the next word's start.
            for (size_t i = 0; i < result.words.size(); ++i)
            {
                auto& w = result.words[i];
                const double next = i + 1 < result.words.size()
                                        ? result.words[i + 1].songSec
                                        : w.songSec + 0.3;
                if (w.lenMs < 70.0)
                    w.lenMs = juce::jlimit (70.0, 900.0, (next - w.songSec) * 1000.0);
                w.lenMs = juce::jlimit (70.0, 900.0, w.lenMs);
            }
        }

            // Hallucination-loop guard: the same word 5+ times in a
            // row inside 3 s (intro beat) is dropped, never shown
            // as lyrics. Real hooks do not read like that.
            {
                std::vector<CaptionWordData> cleaned;
                for (size_t i = 0; i < result.words.size();)
                {
                    size_t j = i + 1;
                    while (j < result.words.size()
                           && result.words[j].label.equalsIgnoreCase (result.words[i].label))
                        ++j;
                    const bool loop = j - i >= 5
                        && result.words[j - 1].songSec - result.words[i].songSec < 3.0;
                    if (! loop)
                        for (size_t k = i; k < j; ++k)
                            cleaned.push_back (result.words[k]);
                    i = j;
                }
                result.words = std::move (cleaned);
            }

        releaseContext();
        serial.unlock();

        if (onResult)
            onResult (result);
    }
    busy.store (false);
}
