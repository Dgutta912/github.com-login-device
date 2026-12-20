// GUTTA SLICER v1.0.13 — real-words caption worker.
// Whisper base-q5_1 (multilingual) runs ONLY on this low-priority
// background thread: never the audio thread, never the message thread.
// One whisper_context is shared process-wide (refcounted, jobs
// serialised) so two Slicer instances never load the model twice
// (~293 MB RSS measured for one context). The model file itself is
// installed once, shared, by the installer — never embedded per
// AU/VST3 bundle. If the model is missing the worker says so plainly
// and the processor keeps its honest WORDnn timing boxes.
#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <functional>
#include <vector>

struct CaptionWordData
{
    double songSec = 0.0;
    double lenMs   = 0.0;
    juce::String label;
};

struct CaptionJobResult
{
    int generation = 0;
    double windowStartSec = 0.0;
    double windowEndSec   = 0.0;
    bool ok = false;              // whisper ran (words may still be empty: intro)
    bool modelMissing = false;    // no usable model file found / load failed
    bool aborted = false;
    juce::String language;        // auto-detected, e.g. "en" ("" if unknown)
    std::vector<CaptionWordData> words;
};

class CaptionWorker : private juce::Thread
{
public:
    CaptionWorker();
    ~CaptionWorker() override;

    // Called on the worker thread when a window finishes. The owner
    // must be safe to call from a background thread (processor merges
    // under its lock) and must outlive stopAndWait().
    std::function<void (const CaptionJobResult&)> onResult;
    // 0..1 progress inside the current window, worker thread.
    std::function<void (int generation, double fraction)> onProgress;

    // Queue one window of mono 16 kHz audio. Returns false if a job is
    // already running (the processor re-checks on its timer).
    bool enqueue (std::vector<float> mono16k, double windowStartSec,
                  double windowEndSec, int generation);

    bool isBusy() const { return busy.load(); }
    void cancelCurrent();          // abort callback fires inside whisper
    void stopAndWait();            // destructor path: abort + join

    // Bench/support override; empty = installed shared locations.
    void setModelFileOverride (const juce::File& file);
    static juce::File findModelFile (const juce::File& overrideFile);
    static constexpr juce::int64 expectedModelBytes = 59707625; // ggml-base-q5_1.bin

private:
    void run() override;

    struct Job
    {
        std::vector<float> mono16k;
        double windowStartSec = 0.0;
        double windowEndSec   = 0.0;
        int generation = 0;
    };

    juce::CriticalSection jobLock;
    Job pendingJob;
    bool hasPendingJob = false;
    std::atomic<bool> busy { false };
    std::atomic<bool> abortFlag { false };
    juce::File modelOverride;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CaptionWorker)
};
