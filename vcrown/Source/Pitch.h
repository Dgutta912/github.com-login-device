// GUTTA V-CROWN — pitch detection (YIN), pitch shifting (dual-tap
// crossfaded delay line), note math and key suggestion.
// Own implementation, no third-party DSP. No JUCE dependency so the
// bench harness can test it directly.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>

namespace vcrown
{
constexpr double kPi = 3.14159265358979323846;

inline double hzToMidi (double hz) { return 69.0 + 12.0 * std::log2 (hz / 440.0); }
inline double midiToHz (double m)  { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }
inline double centsBetween (double hz, double refHz) { return 1200.0 * std::log2 (hz / refHz); }

inline const char* noteName (int midiNote)
{
    static const char* names[12] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
    int pc = ((midiNote % 12) + 12) % 12;
    static thread_local char buf[8];
    std::snprintf (buf, sizeof buf, "%s%d", names[pc], midiNote / 12 - 1);
    return buf;
}

//======================================================================
// YIN pitch detector (de Cheveigne & Kawahara), mono, decimated x2.
// Analysis rate ~24 kHz at 48 kHz host rate. Range 60..1000 Hz.
// Returns confidence 0..1; low confidence = unvoiced, caller must not
// invent a pitch (truth rule).
class YinDetector
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        decim = (sampleRate >= 88200.0) ? 4 : 2;
        analysisRate = sampleRate / decim;
        frameSize = 1024;                       // at analysis rate
        minTau = (int) (analysisRate / 1000.0); // 1000 Hz ceiling
        maxTau = (int) (analysisRate / 60.0);   // 60 Hz floor
        if (maxTau > frameSize / 2) maxTau = frameSize / 2;
        ring.assign (frameSize * 2, 0.0f);
        diff.assign (maxTau + 2, 0.0f);
        cmndf.assign (maxTau + 2, 0.0f);
        frame.assign (frameSize, 0.0f);
        writePos = 0; decimCount = 0; decimAcc = 0.0f; samplesSinceHop = 0;
        lastHz = 0.0; lastConfidence = 0.0f; lastRms = 0.0f;
    }

    // Feed mono samples; returns true when a new estimate is ready
    // (every hopSamples host samples).
    bool push (const float* mono, int numSamples, int hopSamples = 256)
    {
        bool ready = false;
        for (int i = 0; i < numSamples; ++i)
        {
            decimAcc += mono[i];
            if (++decimCount >= decim)
            {
                ring[(size_t) writePos] = decimAcc / (float) decim;
                writePos = (writePos + 1) % (int) ring.size();
                decimAcc = 0.0f; decimCount = 0;
            }
            if (++samplesSinceHop >= hopSamples)
            {
                samplesSinceHop = 0;
                analyse();
                ready = true;
            }
        }
        return ready;
    }

    double hz() const { return lastHz; }
    float confidence() const { return lastConfidence; }
    float rms() const { return lastRms; }
    bool voiced() const { return lastConfidence >= 0.80f && lastHz > 0.0; }

private:
    void analyse()
    {
        // copy most recent frameSize analysis samples, oldest first
        int start = writePos - frameSize;
        double energy = 0.0;
        for (int i = 0; i < frameSize; ++i)
        {
            int idx = start + i;
            idx %= (int) ring.size(); if (idx < 0) idx += (int) ring.size();
            frame[(size_t) i] = ring[(size_t) idx];
            energy += (double) frame[(size_t) i] * frame[(size_t) i];
        }
        lastRms = (float) std::sqrt (energy / frameSize);
        if (lastRms < 0.0015f) { lastHz = 0.0; lastConfidence = 0.0f; return; } // ~-56 dBFS gate

        const int W = frameSize - maxTau;
        // difference function
        for (int tau = 0; tau <= maxTau; ++tau)
        {
            float sum = 0.0f; // float: vectorises, detector is the CPU hot spot
            const float* a = frame.data();
            const float* b = frame.data() + tau;
            for (int j = 0; j < W; ++j)
            {
                float d = a[j] - b[j];
                sum += d * d;
            }
            diff[(size_t) tau] = sum;
        }
        // cumulative mean normalised difference
        cmndf[0] = 1.0f;
        double running = 0.0;
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            running += diff[(size_t) tau];
            cmndf[(size_t) tau] = running > 0.0
                ? (float) (diff[(size_t) tau] * tau / running) : 1.0f;
        }
        // absolute threshold search
        const float threshold = 0.12f;
        int tauEst = -1;
        for (int tau = minTau; tau <= maxTau; ++tau)
        {
            if (cmndf[(size_t) tau] < threshold)
            {
                while (tau + 1 <= maxTau && cmndf[(size_t) tau + 1] < cmndf[(size_t) tau]) ++tau;
                tauEst = tau;
                break;
            }
        }
        if (tauEst < 0)
        {
            // no tau under threshold: take global min, confidence will say no
            float best = 1e9f;
            for (int tau = minTau; tau <= maxTau; ++tau)
                if (cmndf[(size_t) tau] < best) { best = cmndf[(size_t) tau]; tauEst = tau; }
        }
        // parabolic interpolation
        double shift = 0.0;
        if (tauEst > 0 && tauEst < maxTau)
        {
            double a = cmndf[(size_t) tauEst - 1], b = cmndf[(size_t) tauEst], c = cmndf[(size_t) tauEst + 1];
            double denom = a - 2.0 * b + c;
            if (std::abs (denom) > 1e-12) shift = 0.5 * (a - c) / denom;
            shift = std::max (-1.0, std::min (1.0, shift));
        }
        double period = tauEst + shift;
        lastHz = analysisRate / period;
        lastConfidence = std::max (0.0f, std::min (1.0f, 1.0f - cmndf[(size_t) tauEst]));
        if (lastHz < 55.0 || lastHz > 1100.0) { lastHz = 0.0; lastConfidence = 0.0f; }
    }

    double sr = 48000.0, analysisRate = 24000.0;
    int decim = 2, frameSize = 1024, minTau = 24, maxTau = 400;
    std::vector<float> ring, diff, cmndf, frame;
    int writePos = 0, decimCount = 0, samplesSinceHop = 0;
    float decimAcc = 0.0f;
    double lastHz = 0.0;
    float lastConfidence = 0.0f, lastRms = 0.0f;
};

//======================================================================
// Dual-tap crossfaded delay-line pitch shifter (stereo-linked taps).
// Fixed centre delay = latency of the tune stage. Ratio smoothed
// per-sample; retune speed sets the smoothing time constant.
// Window 2048 samples: at small corrections crossfades are rare and
// the shift is clean; at +-6 semitones artefacts grow (disclosed).
class PitchShifter
{
public:
    static constexpr int kWindow = 2048;
    static constexpr int kCentreDelay = 1024;   // samples @ host rate

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        bufSize = 8192;
        bufL.assign (bufSize, 0.0f);
        bufR.assign (bufSize, 0.0f);
        writePos = 0;
        delay = (double) kCentreDelay;
        ratio = 1.0; targetRatio = 1.0;
        smoothCoeff = coeffForMs (40.0);
    }

    void setTargetRatio (double r) { targetRatio = std::max (0.5, std::min (2.0, r)); }
    void setRetuneMs (double ms) { smoothCoeff = coeffForMs (std::max (2.0, ms)); }
    double currentRatio() const { return ratio; }
    int latencySamples() const { return kCentreDelay; }

    void process (float* left, float* right, int numSamples)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            bufL[(size_t) writePos] = left[i];
            bufR[(size_t) writePos] = right[i];

            ratio += (targetRatio - ratio) * smoothCoeff;
            delay += (1.0 - ratio);
            // keep delay inside [centre-W/2, centre+W/2] by wrapping;
            // the second tap sits one window away and the crossfade
            // hides the wrap.
            if (delay > kCentreDelay + kWindow / 2) delay -= kWindow;
            if (delay < kCentreDelay - kWindow / 2) delay += kWindow;

            double d1 = delay;
            double d2 = (delay > kCentreDelay) ? delay - kWindow : delay + kWindow;
            // equal-power crossfade: linear gains dip -3 dB power when
            // the two taps are decorrelated (bench: tune ate 1.25 LU)
            double pos = std::abs (delay - kCentreDelay) / (kWindow / 2); // 0..1
            double g1 = std::cos (pos * kPi / 2.0);
            double g2 = std::sqrt (std::max (0.0, 1.0 - g1 * g1)); // sin via identity, one trig/sample

            left[i]  = (float) (g1 * read (bufL, d1) + g2 * read (bufL, d2));
            right[i] = (float) (g1 * read (bufR, d1) + g2 * read (bufR, d2));
            writePos = (writePos + 1) % bufSize;
        }
    }

    void reset()
    {
        std::fill (bufL.begin(), bufL.end(), 0.0f);
        std::fill (bufR.begin(), bufR.end(), 0.0f);
        delay = kCentreDelay; ratio = 1.0; targetRatio = 1.0;
    }

private:
    double coeffForMs (double ms) const
    {
        double samples = ms * 0.001 * sr;
        return 1.0 - std::exp (-1.0 / std::max (1.0, samples));
    }
    float read (const std::vector<float>& buf, double delaySamples) const
    {
        double pos = (double) writePos - delaySamples;
        long i0 = (long) std::floor (pos);
        double frac = pos - (double) i0;
        auto at = [&] (long idx) {
            long m = idx % bufSize; if (m < 0) m += bufSize;
            return buf[(size_t) m];
        };
        // cubic (Catmull-Rom) interpolation
        double p0 = at (i0 - 1), p1 = at (i0), p2 = at (i0 + 1), p3 = at (i0 + 2);
        return (float) (p1 + 0.5 * frac * (p2 - p0 + frac * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3
                        + frac * (3.0 * (p1 - p2) + p3 - p0))));
    }

    double sr = 48000.0;
    int bufSize = 8192, writePos = 0;
    std::vector<float> bufL, bufR;
    double delay = kCentreDelay, ratio = 1.0, targetRatio = 1.0, smoothCoeff = 0.001;
};

//======================================================================
// Scale tables + target note. scale: 0 chromatic, 1 major, 2 minor.
inline bool pitchClassInScale (int pc, int keyPc, int scale)
{
    if (scale == 0) return true;
    static const int major[7] = { 0, 2, 4, 5, 7, 9, 11 };
    static const int minor[7] = { 0, 2, 3, 5, 7, 8, 10 };
    int rel = ((pc - keyPc) % 12 + 12) % 12;
    const int* table = (scale == 1) ? major : minor;
    for (int i = 0; i < 7; ++i) if (table[i] == rel) return true;
    return false;
}

// Nearest allowed note (midi, fractional input) for key/scale.
inline double targetNote (double midiFloat, int keyPc, int scale)
{
    int centre = (int) std::round (midiFloat);
    double best = centre, bestDist = 1e9;
    for (int n = centre - 6; n <= centre + 6; ++n)
    {
        int pc = ((n % 12) + 12) % 12;
        if (! pitchClassInScale (pc, keyPc, scale)) continue;
        double d = std::abs (midiFloat - n);
        if (d < bestDist) { bestDist = d; best = n; }
    }
    return best;
}

//======================================================================
// Key suggestion from a pitch-class histogram (Krumhansl-Schmuckler).
// Suggestion only — never locks (build plan law).
struct KeySuggestion { int keyPc = 0; int scale = 0; double strength = 0.0; bool valid = false; };

inline KeySuggestion suggestKey (const double hist[12])
{
    static const double majorProfile[12] = { 6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88 };
    static const double minorProfile[12] = { 6.33,2.68,3.52,5.38,2.60,3.53,2.54,4.75,3.98,2.69,3.34,3.17 };
    double total = 0; for (int i = 0; i < 12; ++i) total += hist[i];
    KeySuggestion out;
    if (total < 20.0) return out; // not enough sung notes to say anything
    double best = -1e9, second = -1e9;
    for (int scale = 1; scale <= 2; ++scale)
    {
        const double* prof = (scale == 1) ? majorProfile : minorProfile;
        for (int key = 0; key < 12; ++key)
        {
            double score = 0;
            for (int pc = 0; pc < 12; ++pc)
                score += hist[pc] * prof[((pc - key) % 12 + 12) % 12];
            if (score > best) { second = best; best = score; out.keyPc = key; out.scale = scale; }
            else if (score > second) second = score;
        }
    }
    out.strength = (best - second) / std::max (1.0, best);
    out.valid = true;
    return out;
}

} // namespace vcrown
