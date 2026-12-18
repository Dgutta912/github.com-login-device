#pragma once
// MERGED genius3 compat: one worker-thread SmartEar analyze per
// plugin. Message thread snapshots the frozen capture prefix and
// posts; worker runs under the global AnalyzeGate at utility QoS
// with cancel; result is polled/applied on the message thread.
// Numbers never wait on this except Timer (its delay recipe reads
// BPM, so its finish flip waits for the worker -- frozen stats +
// frozen prefix, gate queueing cannot move numbers).
#include "SmartEarTempoKey.h"
#include "AnalyzeGate.h"
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace gutta {

class SmartAnalyzeWorker {
public:
    std::atomic<bool> busy{false};
    std::atomic<double> analyzeMs{0};
    std::atomic<int> completed{0};

    void start(std::function<void()> onReady)
    {
        onReady_ = std::move(onReady);
        if (!thread_.joinable())
            thread_ = std::thread([this] { loop(); });
    }
    // Message thread. Latest job wins; a running stale job is
    // cancelled (generation check on apply is the second lock).
    void post(std::vector<float> snap, double dsr, int gen, int tag)
    {
        cancel_.store(true);
        {
            std::lock_guard<std::mutex> lk(mutex_);
            jobSnap_ = std::move(snap); jobDsr_ = dsr;
            jobGen_ = gen; jobTag_ = tag; hasJob_ = true;
        }
        cv_.notify_one();
    }
    void cancel() { cancel_.store(true); }
    bool takeResult(TempoKey& tk, int& gen, int& tag)
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (!resultReady_) return false;
        tk = result_; gen = resultGen_; tag = resultTag_;
        resultReady_ = false;
        return true;
    }
    void stop()
    {
        cancel_.store(true);
        { std::lock_guard<std::mutex> lk(mutex_); stop_ = true; }
        cv_.notify_all();
        if (thread_.joinable()) thread_.join();
    }
    ~SmartAnalyzeWorker() { stop(); }

private:
    void loop()
    {
        gutta_analyze_gate::utilityQoS();
        for (;;) {
            std::vector<float> snap; double dsr = 11025; int gen = 0, tag = 0;
            {
                std::unique_lock<std::mutex> lk(mutex_);
                cv_.wait(lk, [&] { return stop_ || hasJob_; });
                if (stop_) return;
                snap = std::move(jobSnap_); dsr = jobDsr_;
                gen = jobGen_; tag = jobTag_; hasJob_ = false;
            }
            busy.store(true);
            cancel_.store(false); // fresh job; stop() re-sets via stop_ check below
            TempoKey tk;
            auto t0 = std::chrono::steady_clock::now();
            {
                gutta_analyze_gate::Guard gate;
                bool stopped;
                { std::lock_guard<std::mutex> lk(mutex_); stopped = stop_; }
                if (!stopped && gutta_analyze_gate::acquire(gate, &cancel_))
                    tk = SmartEarTempoKey::analyzeBuffer(snap.data(), snap.size(), dsr, &cancel_);
            }
            analyzeMs.store(std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - t0).count());
            {
                std::lock_guard<std::mutex> lk(mutex_);
                if (!stop_) {
                    result_ = tk; resultGen_ = gen; resultTag_ = tag;
                    resultReady_ = true;
                }
            }
            busy.store(false);
            completed.fetch_add(1);
            if (onReady_) onReady_();
        }
    }
    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::function<void()> onReady_;
    std::vector<float> jobSnap_;
    double jobDsr_ = 11025;
    int jobGen_ = 0, jobTag_ = 0;
    bool hasJob_ = false, stop_ = false;
    TempoKey result_;
    int resultGen_ = 0, resultTag_ = 0;
    bool resultReady_ = false;
    std::atomic<bool> cancel_{false};
};

} // namespace gutta
