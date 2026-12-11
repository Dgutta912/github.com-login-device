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
//
// MIX mode (default prepare): window 2048, centre 1024 (21.3 ms).
// At small corrections crossfades are rare and the shift is clean;
// at +-6 semitones artefacts grow (disclosed). Math unchanged from
// the shipped build - bench-proven, do not "improve" casually.
//
// TRACK mode (trackingStyle): centre 192 samples (4.0 ms @48k) so
// the singer can hear tune while recording (LUNA ARM). Two delay
// taps drift at (1-ratio) - that drift is the pitch shift - each
// tap full gain except fading at its own splice, partner tap hides
// the splice. (Symmetric Hann OLA was bench-proven to preserve
// pitch: time-stretch identity. Plateau gains are load-bearing.)
// Splice S (240..352) adapts to the detected period, chosen by
// predicted harmonic ripple, with a phase-adaptive gain scale
// flattening the fundamental. Grain is shorter than a deep-voice
// period, so correction is partial and sustained notes warble
// ~1-2 dB - rougher than MIX, disclosed in manual. Phase
// recentres when ratio==1: single clean tap at exactly centre.
class PitchShifter
{
public:
    static constexpr int kWindow = 2048;
    static constexpr int kCentreDelay = 1024;   // MIX, samples @ host rate
    static constexpr int kTrackWindow = 352;    // max TRACK splice
    static constexpr int kTrackCentre = 192;    // TRACK centre delay

    void prepare (double sampleRate) { prepare (sampleRate, kWindow, kCentreDelay, false); }

    void prepare (double sampleRate, int window_, int centre_, bool trackingStyle)
    {
        sr = sampleRate;
        window = window_; centre = centre_; tracking = trackingStyle;
        bufSize = 8192;
        bufL.assign (bufSize, 0.0f);
        bufR.assign (bufSize, 0.0f);
        writePos = 0;
        delay = (double) centre;
        phase = 0.5;
        splice = (double) window;
        period = 0.0;
        ratio = 1.0; targetRatio = 1.0;
        smoothCoeff = coeffForMs (40.0);
    }

    void setTargetRatio (double r) { targetRatio = std::max (0.5, std::min (2.0, r)); }
    void setRetuneMs (double ms) { smoothCoeff = coeffForMs (std::max (2.0, ms)); }
    // TRACK only: detected period in samples (0 = unvoiced, keep last)
    void setPeriodSamples (double p) { if (p > 20.0) period = p; }
    double currentRatio() const { return ratio; }
    double currentSplice() const { return splice; }
    int latencySamples() const { return centre; }

    void process (float* left, float* right, int numSamples)
    {
        if (tracking) { processTracking (left, right, numSamples); return; }
        for (int i = 0; i < numSamples; ++i)
        {
            bufL[(size_t) writePos] = left[i];
            bufR[(size_t) writePos] = right[i];

            ratio += (targetRatio - ratio) * smoothCoeff;
            delay += (1.0 - ratio);
            // keep delay inside [centre-W/2, centre+W/2] by wrapping;
            // the second tap sits one window away and the crossfade
            // hides the wrap.
            if (delay > centre + window / 2) delay -= window;
            if (delay < centre - window / 2) delay += window;

            double d1 = delay;
            double d2 = (delay > centre) ? delay - window : delay + window;
            // equal-power crossfade: linear gains dip -3 dB power when
            // the two taps are decorrelated (bench: tune ate 1.25 LU)
            double pos = std::abs (delay - centre) / (window / 2); // 0..1
            double g1 = std::cos (pos * kPi / 2.0);
            double g2 = std::sqrt (std::max (0.0, 1.0 - g1 * g1)); // sin via identity, one trig/sample
            if (period > 0.0)
            {
                // Power-normalise like TRACK: correlated taps made MIX
                // wander 1.5-3 dB quiet on some programmes (bench
                // switch test), which read as a loudness jump to TRACK.
                // Effective tap separation: window, or bufSize-window
                // when d2 wraps negative through the ring buffer.
                static const double aw[4] = { 1.0, 0.45, 0.22, 0.10 };
                const double pin = 1.0 + 0.2025 + 0.0484 + 0.01;
                double sep = (delay > centre) ? (double) (bufSize - window) : (double) window;
                double phi = 2.0 * kPi * sep / period;
                double tot = 0.0;
                for (int h = 1; h <= 4; ++h)
                {
                    double a2 = g1*g1 + g2*g2 + 2.0*g1*g2*std::cos (h * phi);
                    tot += aw[h-1] * aw[h-1] * a2;
                }
                double scale = std::min (1.8, std::sqrt (pin / std::max (tot, 0.31 * pin)));
                g1 *= scale; g2 *= scale;
            }

            left[i]  = (float) (g1 * read (bufL, d1) + g2 * read (bufL, d2));
            right[i] = (float) (g1 * read (bufR, d1) + g2 * read (bufR, d2));
            writePos = (writePos + 1) % bufSize;
        }
    }

    void reset()
    {
        std::fill (bufL.begin(), bufL.end(), 0.0f);
        std::fill (bufR.begin(), bufR.end(), 0.0f);
        delay = centre; phase = 0.5; ratio = 1.0; targetRatio = 1.0;
    }

private:
    // Splice choice for TRACK: tap separation is splice/2, phase
    // diff phi = 2pi*(splice/2)/period per harmonic. Pick the
    // splice (240..352, larger grain preferred) minimising predicted
    // harmonic power ripple across the crossfade cycle, including
    // the adaptive gain scale. Bench sweep: residuals within ~10
    // cents at MIDI 41, ripple ~1-2 dB, vs 7-8 dB / no correction
    // for naive short-window choices.
    static double chooseSplice (double periodSamples)
    {
        static const double aw[4] = { 1.0, 0.45, 0.22, 0.10 };
        double bestS = 352.0, bestScore = 1e18;
        for (double s = 240.0; s <= 352.0; s += 2.0)
        {
            double phi = 2.0 * kPi * (s / 2.0) / periodSamples;
            double pw[64], mean = 0.0;
            for (int i = 0; i < 64; ++i)
            {
                double p = i / 64.0, p2 = p + 0.5; if (p2 >= 1.0) p2 -= 1.0;
                auto plateau = [] (double q) {
                    double e = std::min (q, 1.0 - q) / 0.08;
                    e = std::max (0.0, std::min (1.0, e));
                    return e * e * (3.0 - 2.0 * e);
                };
                double g1 = plateau (p), g2 = plateau (p2);
                double amp2 = g1*g1 + g2*g2 + 2.0*g1*g2*std::cos (phi);
                double scale = 1.0 / std::sqrt (std::max (amp2, 0.31));
                double tot = 0.0;
                for (int h = 1; h <= 4; ++h)
                {
                    double a2 = g1*g1 + g2*g2 + 2.0*g1*g2*std::cos (h * phi);
                    tot += aw[h-1] * aw[h-1] * a2 * scale * scale;
                }
                pw[i] = tot; mean += tot / 64.0;
            }
            double var = 0.0;
            for (int i = 0; i < 64; ++i) var += (pw[i] - mean) * (pw[i] - mean) / 64.0;
            double score = var + 0.02 * std::pow ((352.0 - s) / 352.0, 2.0);
            if (score < bestScore) { bestScore = score; bestS = s; }
        }
        return bestS;
    }

    void processTracking (float* left, float* right, int numSamples)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            bufL[(size_t) writePos] = left[i];
            bufR[(size_t) writePos] = right[i];

            ratio += (targetRatio - ratio) * smoothCoeff;
            // phase advance: delay drift (1-ratio) over splice, plus a
            // recentring pull (<=0.0025 delay-rate = <=4.3 cents bend)
            // so ratio==1 settles at phase 0.5: single tap, exact centre
            double pull = 0.5 - phase;
            if (pull > 0.5) pull -= 1.0; else if (pull < -0.5) pull += 1.0;
            double pullRate = std::max (-0.0025, std::min (0.0025, pull * splice * 0.00004));
            phase += ((1.0 - ratio) + pullRate) / splice;
            phase -= std::floor (phase);
            // splice may only change where tap delays are splice-
            // independent (phase 0 / 0.5 / 1): no click. Cached by
            // period so the selector does not run per cycle.
            if (period > 0.0 && std::abs (period - splicePeriod) > 6.0
                && (std::abs (phase - 0.5) < 0.01 || phase < 0.01 || phase > 0.99))
            { splice = chooseSplice (period); splicePeriod = period; }

            double p2 = phase + 0.5; if (p2 >= 1.0) p2 -= 1.0;
            double d1 = centre + splice * (phase - 0.5);
            double d2 = centre + splice * (p2 - 0.5);
            // Plateau gains, NOT Hann: symmetric Hann OLA is a time-
            // stretch identity (pitch preserved - bench-proven here).
            // Each tap runs full gain except fading at its own splice
            // (phase 0/1), so the delay drift really shifts pitch and
            // the partner tap hides the splice.
            auto plateau = [] (double p) {
                const double w = 0.08;
                double e = std::min (p, 1.0 - p) / w; // 0 at splice, 1 on plateau
                e = std::max (0.0, std::min (1.0, e));
                return e * e * (3.0 - 2.0 * e);      // smoothstep
            };
            double g1 = plateau (phase), g2 = plateau (p2);
            if (period > 0.0)
            {
                // Power-normalise across the crossfade: predicted
                // harmonic power (weights 1/.45/.22/.1) held constant.
                // Fundamental-only flattening boosted harmonics up to
                // +1.7 dB (loudness jump on mode switch - bench).
                // Scale capped so breath/noise swell stays bounded.
                static const double aw[4] = { 1.0, 0.45, 0.22, 0.10 };
                const double pin = 1.0 + 0.2025 + 0.0484 + 0.01;
                double phi = 2.0 * kPi * (splice / 2.0) / period;
                double tot = 0.0;
                for (int h = 1; h <= 4; ++h)
                {
                    double a2 = g1*g1 + g2*g2 + 2.0*g1*g2*std::cos (h * phi);
                    tot += aw[h-1] * aw[h-1] * a2;
                }
                double scale = std::min (1.8, std::sqrt (pin / std::max (tot, 0.31 * pin)));
                g1 *= scale; g2 *= scale;
            }
            left[i]  = (float) (g1 * read (bufL, d1) + g2 * read (bufL, d2));
            right[i] = (float) (g1 * read (bufR, d1) + g2 * read (bufR, d2));
            writePos = (writePos + 1) % bufSize;
        }
    }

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
    int window = kWindow, centre = kCentreDelay;
    bool tracking = false;
    std::vector<float> bufL, bufR;
    double delay = kCentreDelay, ratio = 1.0, targetRatio = 1.0, smoothCoeff = 0.001;
    double phase = 0.5, splice = kWindow, period = 0.0, splicePeriod = 0.0;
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
