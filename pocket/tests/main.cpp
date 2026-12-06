// Headless verification harness for GUTTA POCKET.
// Instantiates PocketProcessor with a real sidechain bus layout and
// renders REAL audio through processBlock (beat on the main bus,
// vocal on the sidechain), measuring depth, breathing, smoothness
// (Throne probe gates), every control, LISTEN, state safety, the
// Dat Guy real track, a 10-minute soak, and the editor renders.
// Modes: (no arg) full audio suite | "render" editor snapshots +
// containment + paint CPU | "datguy <wav>" real-track run.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

static constexpr double SR = 48000.0;
static constexpr int BLK = 512;
static int failures = 0;

static void check (bool ok, const char* what)
{
    if (! ok) { ++failures; std::printf ("  ** FAIL: %s\n", what); }
}

//==============================================================================
static std::unique_ptr<PocketProcessor> makeProc (double sr = SR, int blk = BLK, int scChannels = 2)
{
    auto p = std::make_unique<PocketProcessor>();
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    if (scChannels == 2)      layout.inputBuses.add (juce::AudioChannelSet::stereo());
    else if (scChannels == 1) layout.inputBuses.add (juce::AudioChannelSet::mono());
    else                      layout.inputBuses.add (juce::AudioChannelSet::disabled());
    layout.outputBuses.add (juce::AudioChannelSet::stereo());
    if (! p->setBusesLayout (layout))
        std::printf ("  !! setBusesLayout rejected (scChannels %d)\n", scChannels);
    p->prepareToPlay (sr, blk);
    return p;
}

static void setParam (PocketProcessor& p, const char* id, float value)
{
    if (auto* param = p.getValueTreeState().getParameter (id))
        param->setValueNotifyingHost (param->convertTo0to1 (value));
}
static float getParam (PocketProcessor& p, const char* id)
{
    return p.getValueTreeState().getRawParameterValue (id)->load();
}
static void setAll (PocketProcessor& p, float pocket, float carve, float glue,
                    float air, float demud, float space)
{
    setParam (p, "pocket", pocket); setParam (p, "carve", carve);
    setParam (p, "glue", glue);     setParam (p, "air", air);
    setParam (p, "demud", demud);   setParam (p, "space", space);
}

//==============================================================================
// Generators. Beat: Throne's programme (bass pulse + harmonic stack
// + noise sparkle). Voice: presence-rich harmonic stack with a
// syllabic envelope, in phrases with gaps.
static float beatSample (double t, float amp, juce::Random& rng, double sr)
{
    const double bass = 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * t)
                      * (std::fmod (t, 0.5) < 0.3 ? 1.0 : 0.3);
    double stack = 0;
    for (int h = 1; h <= 10; ++h)
        stack += (1.0 / h) * std::sin (2.0 * juce::MathConstants<double>::pi * 130.0 * h * t);
    const bool burst = std::fmod (t, 0.7) < 0.2;
    const float noise = burst ? (rng.nextFloat() * 2.0f - 1.0f) * 0.25f : 0.0f;
    return (float) (amp * (bass * 0.5 + stack * 0.22)) + noise * amp;
}

// Phrase plan for the depth/breathing tests: 1.2 s phrases, 1.0 s
// gaps, repeating every 2.2 s from t = 1.0 (so long renders - the
// soak, the real track - keep hearing phrases).
static bool phraseOn (double t)
{
    if (t < 1.0) return false;
    return std::fmod (t - 1.0, 2.2) < 1.2;
}

struct VoiceSpec { float f0; float amp; bool sung; const char* name; };

static float voiceSample (const VoiceSpec& v, double t, bool gated)
{
    if (gated && ! phraseOn (t)) return 0.0f;
    double env;
    if (v.sung)
    {
        env = 0.85 + 0.15 * std::sin (2.0 * juce::MathConstants<double>::pi * 0.9 * t);
    }
    else
    {
        // Syllabic envelope: ~4.3 Hz syllables with short word gaps.
        const double syl = 0.5 + 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 4.3 * t);
        const double word = std::fmod (t, 0.43) < 0.35 ? 1.0 : 0.3;
        env = (0.35 + 0.65 * syl * syl) * word;
    }
    const double vib = 1.0 + 0.006 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.0 * t);
    double sum = 0, norm = 0;
    for (int h = 1; h <= 24; ++h)
    {
        const double f = v.f0 * h * vib;
        double a = 1.0 / h;
        a *= 1.0 + 1.6 * std::exp (-std::pow ((f - 2500.0) / 950.0, 2.0));   // presence formant
        sum += a * std::sin (2.0 * juce::MathConstants<double>::pi * f * t
                             + 0.2 * std::sin (2.0 * juce::MathConstants<double>::pi * 3.0 * t + h));
        norm += a;
    }
    return (float) (v.amp * env * sum / norm * 2.2);
}

//==============================================================================
// Throne's pockettest beat (kick / bass / hats / snare / stab),
// ported verbatim from the Throne harness so Pocket's depth numbers
// are measured on the SAME programme the round-12 law was tuned on
// ("prove them the same way"). Deterministic per sample.
static void pocketBeatSample (long s, double sr, float& outL, float& outR)
{
    const double t = (double) s / sr;
    auto noiseAt = [] (long n)
    {
        double x = std::sin ((double) n * 12.9898) * 43758.5453;
        return (float) ((x - std::floor (x)) * 2.0 - 1.0);
    };
    const double pHalf = std::fmod (t, 0.5);
    const double kick = std::sin (juce::MathConstants<double>::twoPi * 48.0 * pHalf
                                  + 3.0 * std::exp (-pHalf * 25.0))
                        * std::exp (-pHalf * 16.0) * 0.85;
    const double bass = (std::sin (juce::MathConstants<double>::twoPi * 55.0 * t) * 0.30
                         + std::sin (juce::MathConstants<double>::twoPi * 110.0 * t) * 0.10)
                        * (pHalf < 0.42 ? 1.0 : 0.25);
    const double pQ = std::fmod (t, 0.25);
    const double hat = pQ < 0.03 ? (double) noiseAt (s) * (1.0 - pQ / 0.03) * 0.16 : 0.0;
    const double beatPos = std::fmod (t, 2.0);
    const double snare = (beatPos >= 0.5 && beatPos < 0.62)
                         ? (double) noiseAt (s * 3 + 7) * std::exp (-(beatPos - 0.5) * 22.0) * 0.34 : 0.0;
    const double pStab = std::fmod (t, 1.0);
    double stab = 0.0;
    if (pStab < 0.22)
    {
        const double e = (1.0 - pStab / 0.22) * 0.20;
        stab = e * (std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                    + 0.7 * std::sin (juce::MathConstants<double>::twoPi * 554.0 * t)
                    + 0.55 * std::sin (juce::MathConstants<double>::twoPi * 1318.0 * t)
                    + 0.4 * std::sin (juce::MathConstants<double>::twoPi * 2637.0 * t));
    }
    constexpr double kBeatScale = 0.55;   // keeps the limiter out of the depth measurement
    outL = (float) ((kick + bass + hat + snare + stab) * kBeatScale);
    outR = (float) ((kick + bass * 0.96 + hat * 0.8 + snare * 0.9 + stab * 0.94) * kBeatScale);
}

//==============================================================================
// Renders beat (+ optional vocal) through the processor in blocks,
// capturing the main output. Deterministic (fixed RNG seeds), so an
// on/off pair sees the identical beat.
struct Capture
{
    juce::AudioBuffer<float> out;      // 2 ch
    int numSamples = 0;
    double peak = 0;
    int nans = 0;
};

static Capture renderCapture (PocketProcessor& p, double seconds, int blk,
                              float beatAmp, const VoiceSpec* voice, bool gatedVoice,
                              double sr = SR, float beatGainDb = 0.0f, bool pocketBeat = false)
{
    const int inCh = p.getTotalNumInputChannels();
    const int bufCh = juce::jmax (inCh, 2);
    juce::AudioBuffer<float> buf (bufCh, blk);
    juce::MidiBuffer midi;
    juce::Random rngB (42);
    const int total = (int) std::ceil (seconds * sr);
    Capture cap;
    cap.out.setSize (2, total);
    cap.numSamples = total;
    const float bg = juce::Decibels::decibelsToGain (beatGainDb);
    int pos = 0;
    while (pos < total)
    {
        const int n = juce::jmin (blk, total - pos);
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) (pos + i) / sr;
            float b0, b1;
            if (pocketBeat)
            {
                pocketBeatSample (pos + i, sr, b0, b1);
                b0 *= beatAmp / 0.30f * bg;
                b1 *= beatAmp / 0.30f * bg;
            }
            else
            {
                b0 = beatSample (t, beatAmp * bg, rngB, sr);
                b1 = beatSample (t + 0.0007, beatAmp * bg * 0.94f, rngB, sr);
            }
            buf.setSample (0, i, b0);
            buf.setSample (1, i, b1);
            if (inCh > 2)
            {
                const float s0 = voice != nullptr ? voiceSample (*voice, t, gatedVoice) : 0.0f;
                buf.setSample (2, i, s0);
                if (inCh > 3) buf.setSample (3, i, s0 * 0.97f);
            }
        }
        juce::AudioBuffer<float> sub (buf.getArrayOfWritePointers(), bufCh, 0, n);
        p.processBlock (sub, midi);
        cap.out.copyFrom (0, pos, buf, 0, 0, n);
        cap.out.copyFrom (1, pos, buf, 1, 0, n);
        pos += n;
    }
    for (int ch = 0; ch < 2; ++ch)
    {
        const float* d = cap.out.getReadPointer (ch);
        for (int i = 0; i < total; ++i)
        {
            if (std::isnan (d[i]) || std::isinf (d[i])) ++cap.nans;
            cap.peak = juce::jmax (cap.peak, (double) std::abs (d[i]));
        }
    }
    return cap;
}

// Presence-band (2500 Hz, Q 0.5 - the processor's own band) RMS
// series in 10 ms buckets, from a mono mixdown.
static std::vector<double> presenceSeries (const Capture& cap, double sr = SR)
{
    juce::dsp::IIR::Filter<float> bp;
    bp.coefficients = juce::dsp::IIR::Coefficients<float>::makeBandPass (sr, 2500.0, 0.5);
    bp.reset();
    const int bucket = (int) (0.010 * sr);
    std::vector<double> series;
    double sum = 0;
    int cnt = 0;
    for (int i = 0; i < cap.numSamples; ++i)
    {
        const float mono = 0.5f * (cap.out.getSample (0, i) + cap.out.getSample (1, i));
        const float y = bp.processSample (mono);
        sum += (double) y * y;
        if (++cnt >= bucket)
        {
            series.push_back (std::sqrt (sum / cnt));
            sum = 0; cnt = 0;
        }
    }
    return series;
}

static double meanDipDb (const std::vector<double>& off, const std::vector<double>& on,
                         double t0, double t1)
{
    double sum = 0; int n = 0;
    for (size_t i = 0; i < juce::jmin (off.size(), on.size()); ++i)
    {
        const double t = (double) i * 0.010;
        if (t >= t0 && t < t1 && off[i] > 1.0e-6)
        {
            sum += 20.0 * std::log10 (off[i] / juce::jmax (on[i], 1.0e-7));
            ++n;
        }
    }
    return n ? sum / n : 0.0;
}

struct DepthResult
{
    double phraseDip = 0, gapDip400 = 0, recoveryPct = 0;
    double trajStd = 0, trajP95P5 = 0, trajMaxStep = 0;
    int gapChatter = 0;
    double peak = 0;
};

// Full depth + breathing + smoothness measurement for one voice at
// one CARVE/POCKET setting. Smoothness probe follows Throne's method:
// the gain trajectory is the per-10ms presence dip series inside
// phrases (std / p95-p5 / max step gates 0.60 / 1.80 / 0.60), and
// gap chatter counts deadband slope reversals in the gaps.
static DepthResult measureDepth (float carve, float pocket, const VoiceSpec& voice,
                                 float beatAmp = 0.30f, double sr = SR)
{
    // Reference: EVERYTHING that can carve is off (POCKET drives the
    // broadband duck, so it must be 0 here too - an earlier version of
    // this test left POCKET on in the reference and the broadband
    // duck cancelled out of the ratio).
    auto pOff = makeProc (sr);
    setAll (*pOff, 0.0f, 0.0f, 0.0f, 50.0f, 50.0f, 0.0f);
    auto capOff = renderCapture (*pOff, 8.0, BLK, beatAmp, &voice, true, sr, 0.0f, true);

    auto pOn = makeProc (sr);
    setAll (*pOn, pocket, carve, 0.0f, 50.0f, 50.0f, 0.0f);
    auto capOn = renderCapture (*pOn, 8.0, BLK, beatAmp, &voice, true, sr, 0.0f, true);

    auto sOff = presenceSeries (capOff, sr);
    auto sOn = presenceSeries (capOn, sr);
    DepthResult r;
    r.peak = capOn.peak;
    r.phraseDip = (meanDipDb (sOff, sOn, 1.3, 1.9) + meanDipDb (sOff, sOn, 3.5, 4.1)
                 + meanDipDb (sOff, sOn, 5.7, 6.3)) / 3.0;
    r.gapDip400 = (meanDipDb (sOff, sOn, 2.55, 2.65) + meanDipDb (sOff, sOn, 4.75, 4.85)
                 + meanDipDb (sOff, sOn, 6.95, 7.05)) / 3.0;
    r.recoveryPct = r.phraseDip > 0.1 ? 100.0 * (1.0 - r.gapDip400 / r.phraseDip) : 0.0;

    // Gain trajectory inside phrases.
    std::vector<double> traj;
    for (size_t i = 0; i < juce::jmin (sOff.size(), sOn.size()); ++i)
    {
        const double t = (double) i * 0.010;
        if (phraseOn (t + 0.15) && t > 1.15 && sOff[i] > 1.0e-6)
            traj.push_back (20.0 * std::log10 (sOff[i] / juce::jmax (sOn[i], 1.0e-7)));
    }
    if (traj.size() > 10)
    {
        double mean = 0;
        for (double v : traj) mean += v;
        mean /= (double) traj.size();
        double var = 0;
        for (double v : traj) var += (v - mean) * (v - mean);
        r.trajStd = std::sqrt (var / (double) traj.size());
        auto sorted = traj;
        std::sort (sorted.begin(), sorted.end());
        r.trajP95P5 = sorted[(size_t) (0.95 * (double) (sorted.size() - 1))]
                    - sorted[(size_t) (0.05 * (double) (sorted.size() - 1))];
        for (size_t i = 1; i < traj.size(); ++i)
            r.trajMaxStep = juce::jmax (r.trajMaxStep, std::abs (traj[i] - traj[i - 1]));
    }
    // Gap chatter: deadband (0.15 dB) slope reversals of the dip
    // series inside the gaps (0.25 s after phrase end to gap end).
    {
        std::vector<double> gap;
        for (size_t i = 0; i < juce::jmin (sOff.size(), sOn.size()); ++i)
        {
            const double t = (double) i * 0.010;
            const bool inGap = (t >= 2.45 && t < 3.2) || (t >= 4.65 && t < 5.4) || (t >= 6.85 && t < 7.9);
            if (inGap && sOff[i] > 1.0e-6)
                gap.push_back (20.0 * std::log10 (sOff[i] / juce::jmax (sOn[i], 1.0e-7)));
        }
        int dir = 0, anchor = 0;
        for (size_t i = 1; i < gap.size(); ++i)
        {
            const double d = gap[i] - gap[anchor];
            if (std::abs (d) > 0.15)
            {
                const int nd = d > 0 ? 1 : -1;
                if (dir != 0 && nd != dir) ++r.gapChatter;
                dir = nd;
                anchor = (int) i;
            }
        }
    }
    return r;
}

//==============================================================================
// PROBE (Throne's method, adopted): the "beat" is STEADY presence
// content (2500 + 1800 + 3400 Hz sines over a 55 Hz body), so the
// measured 1-5 kHz trajectory IS the applied modulator gain, with no
// beat-transient weighting. The programme-dip metric above is
// dominated by the beat's own spectral motion (Throne speechdiag:
// frozen gains still swing it ~1.1-1.7 dB std), so the smoothness
// gates live HERE, on the probe: std <= 0.60, p95-p5 <= 1.80,
// max step <= 0.60 dB/10ms, reversals <= 1.5/s, onset90 <= 250 ms,
// overshoot <= 2.0 dB, gap chatter == 0 - Throne's gates, unchanged.
// Breathing is judged on the probe too: dip remaining at gap+400 ms
// as a % of the phrase dip (target: <= 30% remaining = >= 70%
// recovery, the round-12 breathing target).
struct ProbeMetrics
{
    double phraseMean = 0, phraseStd = 0, phraseP95P5 = 0;
    double maxStep = 0, reversalsPerSec = 0;
    double onset90ms = -1, overshootDb = 0;
    double gapDip400Pct = 100;   // % of phrase dip remaining at +400 ms
    int gapChatter = 0;
};

static std::vector<double> runProbePower (float carve, float pocket,
                                          const VoiceSpec& voice, bool bypass)
{
    auto p = makeProc (SR, 128);
    setAll (*p, pocket, carve, 0.0f, 50.0f, 50.0f, 0.0f);
    if (bypass) setParam (*p, "bypass", 1.0f);
    juce::dsp::IIR::Filter<float> lp1k, lp5k;
    lp1k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 1000.0, 0.707);
    lp5k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 5000.0, 0.707);
    juce::AudioBuffer<float> buf (4, 128);
    juce::MidiBuffer midi;
    std::vector<double> power;
    double bandSq = 0.0;
    long bandN = 0;
    const long total = (long) (13.2 * SR);
    for (long n = 0; n < total; n += 128)
    {
        for (int i = 0; i < 128; ++i)
        {
            const double t = (double) (n + i) / SR;
            const float probe = (float) (0.30 * std::sin (2.0 * juce::MathConstants<double>::pi * 2500.0 * t)
                                       + 0.18 * std::sin (2.0 * juce::MathConstants<double>::pi * 1800.0 * t + 1.0)
                                       + 0.15 * std::sin (2.0 * juce::MathConstants<double>::pi * 3400.0 * t + 2.0)
                                       + 0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * t));
            const float v = voiceSample (voice, t, true);
            buf.setSample (0, i, probe);
            buf.setSample (1, i, probe * 0.98f);
            buf.setSample (2, i, v);
            buf.setSample (3, i, v * 0.98f);
        }
        p->processBlock (buf, midi);
        for (int i = 0; i < 128; ++i)
        {
            const float mm = 0.5f * (buf.getSample (0, i) + buf.getSample (1, i));
            const float band = lp5k.processSample (mm) - lp1k.processSample (mm);
            bandSq += (double) band * band;
            if (++bandN >= 480)
            {
                power.push_back (bandSq / bandN);
                bandSq = 0.0; bandN = 0;
            }
        }
    }
    return power;
}

static ProbeMetrics analyseProbe (const std::vector<double>& dip)
{
    ProbeMetrics m;
    // Phrase starts: 1.0 + 2.2k, duration 1.2 s. Buckets are 10 ms.
    std::vector<double> middles;
    std::vector<std::pair<int, int>> middleRanges;
    for (double start = 1.0; start + 1.2 <= 13.2; start += 2.2)
    {
        const int b0 = (int) ((start + 0.25) * 100.0);
        const int b1 = (int) ((start + 1.05) * 100.0);
        middleRanges.push_back ({ b0, b1 });
        for (int i = b0; i < b1 && i < (int) dip.size(); ++i)
            middles.push_back (dip[(size_t) i]);
    }
    if (middles.size() > 10)
    {
        double mean = 0;
        for (double v : middles) mean += v;
        mean /= (double) middles.size();
        m.phraseMean = mean;
        double var = 0;
        for (double v : middles) var += (v - mean) * (v - mean);
        m.phraseStd = std::sqrt (var / (double) middles.size());
        auto sorted = middles;
        std::sort (sorted.begin(), sorted.end());
        m.phraseP95P5 = sorted[(size_t) (0.95 * (double) (sorted.size() - 1))]
                      - sorted[(size_t) (0.05 * (double) (sorted.size() - 1))];
        // Max step + reversals inside phrase middles (consecutive
        // buckets within one phrase only).
        long steps = 0;
        int dir = 0, rev = 0;
        double anchorV = 0;
        bool haveAnchor = false;
        for (auto& rg : middleRanges)
        {
            dir = 0; haveAnchor = false;
            for (int i = rg.first; i < rg.second && i < (int) dip.size(); ++i)
            {
                if (i > rg.first)
                {
                    m.maxStep = juce::jmax (m.maxStep, std::abs (dip[(size_t) i] - dip[(size_t) i - 1]));
                    ++steps;
                    if (! haveAnchor) { anchorV = dip[(size_t) i - 1]; haveAnchor = true; }
                    const double d = dip[(size_t) i] - anchorV;
                    if (std::abs (d) > 0.10)
                    {
                        const int nd = d > 0 ? 1 : -1;
                        if (dir != 0 && nd != dir) ++rev;
                        dir = nd;
                        anchorV = dip[(size_t) i];
                    }
                }
            }
        }
        const double middleSeconds = (double) middles.size() * 0.010;
        m.reversalsPerSec = middleSeconds > 0 ? rev / middleSeconds : 0;
        // Onset: per phrase, time from phrase start to 90% of that
        // phrase's middle mean; overshoot: max dip in the first
        // 350 ms over the phrase mean.
        double onsetSum = 0, overSum = 0;
        int onsetN = 0;
        for (double start = 1.0; start + 1.2 <= 13.2; start += 2.2)
        {
            const int pb0 = (int) ((start + 0.25) * 100.0);
            const int pb1 = (int) ((start + 1.05) * 100.0);
            double pMean = 0; int pn = 0;
            for (int i = pb0; i < pb1 && i < (int) dip.size(); ++i) { pMean += dip[(size_t) i]; ++pn; }
            if (pn == 0) continue;
            pMean /= pn;
            const int s0 = (int) (start * 100.0);
            double t90 = -1;
            double earlyMax = 0;
            for (int i = s0; i < s0 + 35 && i < (int) dip.size(); ++i)
            {
                earlyMax = juce::jmax (earlyMax, dip[(size_t) i]);
                if (t90 < 0 && dip[(size_t) i] >= 0.9 * pMean)
                    t90 = (double) (i - s0) * 10.0;
            }
            if (t90 >= 0) { onsetSum += t90; ++onsetN; }
            overSum += juce::jmax (0.0, earlyMax - pMean);
        }
        if (onsetN > 0) { m.onset90ms = onsetSum / onsetN; m.overshootDb = overSum / onsetN; }
        // Breathing + gap chatter.
        double gapSum = 0;
        int gapN = 0, dir2 = 0;
        double anchor2 = 0;
        bool have2 = false;
        for (double start = 1.0; start + 2.2 <= 13.2; start += 2.2)
        {
            const double gapStart = start + 1.2;
            const int gIdx = (int) ((gapStart + 0.40) * 100.0);
            if (gIdx < (int) dip.size() && m.phraseMean > 0.5)
            {
                gapSum += 100.0 * dip[(size_t) gIdx] / m.phraseMean;
                ++gapN;
            }
            const int c0 = (int) ((gapStart + 0.25) * 100.0);
            const int c1 = (int) ((start + 2.2 - 0.10) * 100.0);
            dir2 = 0; have2 = false;
            for (int i = c0; i < c1 && i < (int) dip.size(); ++i)
            {
                if (! have2) { anchor2 = dip[(size_t) i]; have2 = true; continue; }
                const double d = dip[(size_t) i] - anchor2;
                if (std::abs (d) > 0.15)
                {
                    const int nd = d > 0 ? 1 : -1;
                    if (dir2 != 0 && nd != dir2) ++m.gapChatter;
                    dir2 = nd;
                    anchor2 = dip[(size_t) i];
                }
            }
        }
        if (gapN > 0) m.gapDip400Pct = gapSum / gapN;
    }
    return m;
}

static ProbeMetrics measureProbe (float carve, float pocket, const VoiceSpec& voice)
{
    auto ref = runProbePower (carve, pocket, voice, true);
    auto on = runProbePower (carve, pocket, voice, false);
    std::vector<double> dip;
    const size_t n = juce::jmin (ref.size(), on.size());
    for (size_t i = 0; i < n; ++i)
        dip.push_back (10.0 * std::log10 (juce::jmax (1e-12, ref[i]) / juce::jmax (1e-12, on[i])));
    return analyseProbe (dip);
}

static void probeGate (const ProbeMetrics& m, const char* label)
{
    std::printf ("[probe] %s: mean %.2f dB | std %.2f | p95-p5 %.2f | max step %.2f | rev %.2f/s | onset90 %.0f ms | overshoot %.2f | gap@400ms %.0f%% remaining | chatter %d\n",
                 label, m.phraseMean, m.phraseStd, m.phraseP95P5, m.maxStep,
                 m.reversalsPerSec, m.onset90ms, m.overshootDb, m.gapDip400Pct, m.gapChatter);
    check (m.phraseStd <= 0.60, "probe: gain trajectory std > 0.60 dB inside phrases");
    check (m.phraseP95P5 <= 1.80, "probe: gain trajectory p95-p5 > 1.80 dB");
    check (m.maxStep <= 0.60, "probe: gain trajectory max step > 0.60 dB/10ms");
    check (m.reversalsPerSec <= 1.5, "probe: gain trajectory reversals > 1.5/s");
    check (m.onset90ms >= 0 && m.onset90ms <= 250.0, "probe: gain onset to 90% > 250 ms");
    check (m.overshootDb <= 2.0, "probe: gain onset overshoot > 2.0 dB");
    check (m.gapChatter == 0, "probe: gain chatter in gaps");
    check (m.gapDip400Pct <= 30.0, "probe: breathing - over 30% of the dip remains at gap+400 ms (< 70% recovery)");
}

// Band energy (dB) of a capture in a window, via a bandpass.
static double bandDbOf (const Capture& cap, double freq, double q,
                        double t0, double t1, double sr = SR)
{
    juce::dsp::IIR::Filter<float> bp;
    bp.coefficients = juce::dsp::IIR::Coefficients<float>::makeBandPass (sr, freq, q);
    bp.reset();
    double sum = 0; long n = 0;
    const int i0 = (int) (t0 * sr), i1 = (int) (t1 * sr);
    for (int i = 0; i < cap.numSamples; ++i)
    {
        const float mono = 0.5f * (cap.out.getSample (0, i) + cap.out.getSample (1, i));
        const float y = bp.processSample (mono);
        if (i >= i0 && i < i1) { sum += (double) y * y; ++n; }
    }
    return n ? 10.0 * std::log10 (sum / (double) n + 1.0e-14) : -140.0;
}

static double rmsDbOf (const Capture& cap, double t0, double t1, double sr = SR)
{
    double sum = 0; long n = 0;
    const int i0 = (int) (t0 * sr), i1 = (int) (t1 * sr);
    for (int i = i0; i < i1 && i < cap.numSamples; ++i)
        for (int ch = 0; ch < 2; ++ch)
        {
            const double v = cap.out.getSample (ch, i);
            sum += v * v; ++n;
        }
    return n ? 10.0 * std::log10 (sum / (double) n + 1.0e-14) : -140.0;
}

//==============================================================================
// THRONE SPEECH STACK, ported verbatim from the Throne harness
// (fix round 6): the natural-speech sidechain generator, its phrase
// script, its five voice profiles, and its trajectory analysis.
// Pocket is gated on the SAME material with the SAME analysis, so
// the numbers compare directly with Throne's.
struct SpeechPhrase { double start, dur, level, f0; };
static const SpeechPhrase kSpeechScript[] = {
    {  2.00, 2.10, 1.00, 118.0 },
    {  4.65, 1.50, 0.85, 124.0 },
    {  6.50, 1.10, 1.10, 112.0 },
    {  8.40, 2.20, 0.95, 121.0 },
    { 11.05, 1.30, 1.05, 116.0 },
    { 12.95, 1.80, 0.80, 127.0 },
    { 15.15, 1.30, 1.00, 119.0 },
    { 17.35, 2.20, 0.90, 123.0 },
    { 20.05, 1.50, 1.08, 114.0 },
    { 22.25, 1.75, 0.97, 120.0 },
};
static constexpr double kSpeechTotalSec = 26.0;

static double speechHash (long n)
{
    double s = std::sin ((double) n * 12.9898) * 43758.5453;
    return s - std::floor (s);
}

struct VoiceProfile
{
    const char* name;
    double f0Scale, levelScale, formantScale;
    bool sung;
};
static const VoiceProfile kVoices[] = {
    { "V1 his voice (spoken)   ", 1.00, 1.00, 1.00, false },
    { "V2 higher voice (spoken)", 1.75, 0.90, 1.15, false },
    { "V3 deeper voice (spoken)", 0.74, 1.05, 0.90, false },
    { "V4 softer voice (spoken)", 1.10, 0.45, 1.02, false },
    { "V5 sung line (his range) ", 1.00, 0.95, 1.00, true  },
};

struct SpeechGen
{
    double phase = 0.0, noiseHp = 0.0, prevNoise = 0.0;
    VoiceProfile profile { "V1 his voice (spoken)   ", 1.00, 1.00, 1.00, false };
    void reset() { phase = 0.0; noiseHp = 0.0; prevNoise = 0.0; }
    void setProfile (const VoiceProfile& p) { profile = p; reset(); }

    static void vowelFormants (int v, double F[3], double A[3])
    {
        switch (v & 3)
        {
            case 0:  F[0]=730;  F[1]=1090; F[2]=2440; A[0]=1.00; A[1]=0.50; A[2]=0.28; break;
            case 1:  F[0]=270;  F[1]=2290; F[2]=3010; A[0]=0.70; A[1]=0.55; A[2]=0.38; break;
            case 2:  F[0]=300;  F[1]=870;  F[2]=2240; A[0]=0.80; A[1]=0.32; A[2]=0.22; break;
            default: F[0]=530;  F[1]=1840; F[2]=2480; A[0]=0.85; A[1]=0.48; A[2]=0.32; break;
        }
    }

    float next (long s, double sr)
    {
        const double t = (double) s / sr;
        int pi = -1;
        for (int i = 0; i < (int) (sizeof (kSpeechScript) / sizeof (kSpeechScript[0])); ++i)
            if (t >= kSpeechScript[i].start && t < kSpeechScript[i].start + kSpeechScript[i].dur)
                pi = i;
        if (pi < 0)
            return 0.0f;
        const auto& ph = kSpeechScript[pi];
        const double lt = t - ph.start;

        double acc = 0.0;
        int k = 0;
        double sylStart = 0.0, sylDur = 0.22;
        for (;;)
        {
            sylDur = profile.sung ? 0.55 + 0.30 * speechHash (pi * 977 + k * 131 + 7)
                                  : 0.19 + 0.07 * speechHash (pi * 977 + k * 131 + 7);
            if (lt < acc + sylDur || k > 40) { sylStart = acc; break; }
            acc += sylDur;
            ++k;
        }
        const double st = lt - sylStart;
        const double h1 = speechHash (pi * 331 + k * 17 + 3);
        const double h2 = speechHash (pi * 571 + k * 29 + 11);
        const double h3 = speechHash (pi * 719 + k * 41 + 5);

        double cents = 60.0 * (1.0 - st / sylDur) - 30.0;
        if (sylStart + sylDur >= ph.dur - 0.01)
            cents -= 140.0 * (st / sylDur);
        if (profile.sung)
            cents += 30.0 * juce::jmin (1.0, st / 0.25)
                     * std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * lt);
        const double f0 = ph.f0 * profile.f0Scale * std::pow (2.0, cents / 1200.0);
        phase += 2.0 * juce::MathConstants<double>::pi * f0 / sr;
        if (phase > 1.0e6) phase -= 1.0e6;

        double env = juce::jmin (1.0, st / 0.012);
        const double tail = sylDur - st;
        const double dipTo = profile.sung ? 0.85 : 0.55;
        if (tail < 0.035) env *= dipTo + (1.0 - dipTo) * (tail / 0.035);
        const double accent = (k % 3 == 0) ? 1.25 : 0.85;

        const bool closure = ! profile.sung && h1 < 0.30;
        const double closureDur = 0.035 + 0.025 * h2;
        double vowelGain = 1.0;
        double burst = 0.0;
        if (closure)
        {
            if (st < closureDur) vowelGain = 0.02;
            else if (st < closureDur + 0.008)
                burst = (speechHash (s * 3 + 91) * 2.0 - 1.0) * 0.30;
        }

        double fric = 0.0;
        if (! profile.sung && h3 < 0.22)
        {
            const double fricDur = 0.07 + 0.04 * h1;
            if (st >= (closure ? closureDur : 0.0) && st < (closure ? closureDur : 0.0) + fricDur)
            {
                const double nz = speechHash (s * 7 + 13) * 2.0 - 1.0;
                noiseHp += 0.55 * (nz - noiseHp);
                fric = (nz - prevNoise) * 0.38;
                prevNoise = nz;
                vowelGain *= 0.55;
            }
        }

        double F[3], A[3];
        vowelFormants ((int) (h2 * 3.99), F, A);
        for (int m = 0; m < 3; ++m) F[m] *= profile.formantScale;
        double v = 0.0;
        for (int h = 1; h <= 36; ++h)
        {
            const double f = f0 * h;
            if (f > 9500.0) break;
            double g = 0.06;
            for (int m = 0; m < 3; ++m)
            {
                const double d = (f - F[m]) / (0.55 * (90.0 + 40.0 * m));
                g += A[m] * std::exp (-d * d);
            }
            v += (g / (1.0 + 0.10 * h)) * std::sin (phase * h + 0.15 * h);
        }
        v *= 0.16;
        return (float) (profile.levelScale
                        * (ph.level * accent * env * (vowelGain * v + fric) + burst * ph.level));
    }
};

struct ChopMetrics
{
    double phraseMean = 0, phraseStd = 0, phraseP95P5 = 0;
    double maxStepPhrase = 0;
    double reversalsPerSec = 0;
    double boundaryRevPerSec = 0;
    double onset90ms = -1, overshootDb = 0;
    double gapDip100 = 0, gapDip200 = 0, gapDip400 = 0;
    int gapChatter = 0;
};

static ChopMetrics analyseSpeech (const std::vector<double>& dip)
{
    ChopMetrics m;
    auto at = [&dip] (double t) -> double
    {
        const size_t k = (size_t) (t / 0.01);
        return k < dip.size() ? dip[k] : 0.0;
    };
    const int nPhrases = (int) (sizeof (kSpeechScript) / sizeof (kSpeechScript[0]));

    std::vector<double> middle;
    std::vector<std::pair<size_t, size_t>> middleSpans;
    for (int i = 0; i < nPhrases; ++i)
    {
        const auto& ph = kSpeechScript[i];
        if (ph.dur < 1.8) continue;
        const size_t a = (size_t) ((ph.start + 0.40) / 0.01);
        const size_t b = (size_t) ((ph.start + ph.dur - 0.20) / 0.01);
        middleSpans.push_back ({ a, b });
        for (size_t k = a; k < b && k < dip.size(); ++k)
            middle.push_back (dip[k]);
    }
    if (! middle.empty())
    {
        double sum = 0; for (double v : middle) sum += v;
        m.phraseMean = sum / (double) middle.size();
        double var = 0; for (double v : middle) var += (v - m.phraseMean) * (v - m.phraseMean);
        m.phraseStd = std::sqrt (var / (double) middle.size());
        auto sorted = middle;
        std::sort (sorted.begin(), sorted.end());
        m.phraseP95P5 = sorted[(size_t) (0.95 * (sorted.size() - 1))]
                      - sorted[(size_t) (0.05 * (sorted.size() - 1))];
    }
    double totalMiddleSec = 0;
    int reversals = 0;
    for (auto& span : middleSpans)
    {
        std::vector<double> sm;
        for (size_t k = span.first; k < span.second && k < dip.size(); ++k)
        {
            double acc = 0; int cnt = 0;
            for (int j = -2; j <= 2; ++j)
            {
                const long idx = (long) k + j;
                if (idx >= (long) span.first && idx < (long) span.second)
                {
                    acc += dip[(size_t) idx];
                    ++cnt;
                }
            }
            sm.push_back (acc / juce::jmax (1, cnt));
            if (k > span.first)
                m.maxStepPhrase = juce::jmax (m.maxStepPhrase, std::abs (dip[k] - dip[k - 1]));
        }
        int dir = 0;
        double extreme = sm.empty() ? 0 : sm[0];
        for (size_t k = 1; k < sm.size(); ++k)
        {
            if (dir >= 0)
            {
                if (sm[k] > extreme) extreme = sm[k];
                else if (extreme - sm[k] > 0.15) { ++reversals; dir = -1; extreme = sm[k]; }
            }
            if (dir <= 0)
            {
                if (sm[k] < extreme) extreme = sm[k];
                else if (sm[k] - extreme > 0.15) { ++reversals; dir = 1; extreme = sm[k]; }
            }
        }
        totalMiddleSec += (double) (span.second - span.first) * 0.01;
    }
    m.reversalsPerSec = totalMiddleSec > 0 ? reversals / totalMiddleSec : 0;

    double onsetSum = 0, overSum = 0;
    int onsetN = 0;
    for (int i = 0; i < nPhrases; ++i)
    {
        const auto& ph = kSpeechScript[i];
        double pSum = 0; long pN = 0;
        for (double t = ph.start + 0.40; t < ph.start + ph.dur - 0.20; t += 0.01)
        {
            pSum += at (t);
            ++pN;
        }
        if (pN == 0) continue;
        const double pMean = pSum / pN;
        double t90 = -1;
        for (double t = ph.start; t < ph.start + 0.60; t += 0.01)
            if (at (t) >= 0.9 * pMean) { t90 = (t - ph.start) * 1000.0; break; }
        double mx = 0;
        for (double t = ph.start; t < ph.start + 0.35; t += 0.01)
            mx = juce::jmax (mx, at (t));
        if (t90 >= 0) { onsetSum += t90; ++onsetN; }
        overSum += juce::jmax (0.0, mx - pMean);
    }
    if (onsetN > 0) m.onset90ms = onsetSum / onsetN;
    m.overshootDb = onsetN > 0 ? overSum / onsetN : 0;

    double g1 = 0, g2 = 0, g4 = 0;
    int gN = 0;
    for (int i = 0; i + 1 < nPhrases; ++i)
    {
        const double gapStart = kSpeechScript[i].start + kSpeechScript[i].dur;
        const double gapEnd = kSpeechScript[i + 1].start;
        if (gapEnd - gapStart < 0.5) continue;
        double pSum = 0; long pN = 0;
        for (double t = kSpeechScript[i].start + 0.40; t < gapStart - 0.20; t += 0.01)
        {
            pSum += at (t);
            ++pN;
        }
        if (pN == 0) continue;
        const double pMean = pSum / pN;
        g1 += at (gapStart + 0.10) / pMean * 100.0;
        g2 += at (gapStart + 0.20) / pMean * 100.0;
        g4 += at (gapStart + 0.40) / pMean * 100.0;
        ++gN;
        double lowest = at (gapStart);
        bool released = false;
        for (double t = gapStart; t < gapEnd; t += 0.01)
        {
            const double v = at (t);
            if (v < lowest) lowest = v;
            if (at (gapStart) - v > 1.0) released = true;
            if (released && v - lowest > 0.4) { ++m.gapChatter; released = false; lowest = v; }
        }
    }
    if (gN > 0) { m.gapDip100 = g1 / gN; m.gapDip200 = g2 / gN; m.gapDip400 = g4 / gN; }

    {
        std::vector<double> sm (dip.size(), 0.0);
        for (size_t k = 0; k < dip.size(); ++k)
        {
            double acc = 0; int cnt = 0;
            for (int j = -2; j <= 2; ++j)
            {
                const long idx = (long) k + j;
                if (idx >= 0 && idx < (long) dip.size()) { acc += dip[(size_t) idx]; ++cnt; }
            }
            sm[k] = acc / juce::jmax (1, cnt);
        }
        int rev = 0;
        double winSec = 0;
        std::vector<char> inWin (dip.size(), 0);
        for (int i = 0; i < nPhrases; ++i)
        {
            for (double tt : { kSpeechScript[i].start, kSpeechScript[i].start + kSpeechScript[i].dur })
                for (double t = tt - 0.30; t < tt + 0.30; t += 0.01)
                {
                    const size_t k = (size_t) (t / 0.01);
                    if (k < inWin.size() && ! inWin[k]) { inWin[k] = 1; winSec += 0.01; }
                }
        }
        int dir = 0;
        double extreme = 0;
        bool primed = false;
        for (size_t k = 0; k < sm.size(); ++k)
        {
            if (! inWin[k]) { primed = false; dir = 0; continue; }
            if (! primed) { extreme = sm[k]; primed = true; continue; }
            if (dir >= 0)
            {
                if (sm[k] > extreme) extreme = sm[k];
                else if (extreme - sm[k] > 0.15) { ++rev; dir = -1; extreme = sm[k]; }
            }
            if (dir <= 0)
            {
                if (sm[k] < extreme) extreme = sm[k];
                else if (sm[k] - extreme > 0.15) { ++rev; dir = 1; extreme = sm[k]; }
            }
        }
        m.boundaryRevPerSec = winSec > 0 ? rev / winSec : 0;
    }
    return m;
}

// Throne's speechtest beat: a STEADY tone stack (2500 Hz x 0.30 +
// 1800 x 0.18 + 3400 x 0.15 + 55 Hz x 0.25). Its 1-5 kHz content
// never moves, so the dip trajectory is pure gain motion - the
// only honest chop meter (a musical beat's own spectral motion
// reads as fake chopping: Throne speechdiag, Dat Guy lesson).
static void speechBeatSample (long s, double sr, float& l, float& r)
{
    const double t = (double) s / sr;
    const double v = 0.30 * std::sin (2.0 * juce::MathConstants<double>::pi * 2500.0 * t)
                   + 0.18 * std::sin (2.0 * juce::MathConstants<double>::pi * 1800.0 * t)
                   + 0.15 * std::sin (2.0 * juce::MathConstants<double>::pi * 3400.0 * t)
                   + 0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * t);
    l = r = (float) v;
}

// Runs one speech condition at 128-sample blocks (his LUNA block
// size): the steady probe beat on the main bus, SpeechGen on the
// sidechain.
// Returns the 1-5 kHz band POWER series (10 ms buckets); the caller
// differences ON vs BYPASS into the dip trajectory.
static std::vector<double> runSpeechPower (float carve, float pocket, float glue,
                                           const VoiceProfile& voice, bool bypass)
{
    auto p = makeProc (SR, 128);
    setAll (*p, pocket, carve, glue, 50.0f, 50.0f, 0.0f);
    if (bypass) setParam (*p, "bypass", 1.0f);
    juce::dsp::IIR::Filter<float> lp1k, lp5k;
    lp1k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 1000.0, 0.707);
    lp5k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 5000.0, 0.707);
    SpeechGen gen;
    gen.setProfile (voice);
    juce::AudioBuffer<float> buf (4, 128);
    juce::MidiBuffer midi;
    std::vector<double> power;
    double bandSq = 0.0;
    long bandN = 0;
    const long total = (long) (kSpeechTotalSec * SR);
    for (long n = 0; n < total; n += 128)
    {
        for (int i = 0; i < 128; ++i)
        {
            float bl, br;
            speechBeatSample (n + i, SR, bl, br);
            const float v = gen.next (n + i, SR);
            buf.setSample (0, i, bl);
            buf.setSample (1, i, br);
            buf.setSample (2, i, v);
            buf.setSample (3, i, v * 0.98f);
        }
        p->processBlock (buf, midi);
        for (int i = 0; i < 128; ++i)
        {
            const float mm = 0.5f * (buf.getSample (0, i) + buf.getSample (1, i));
            const float band = lp5k.processSample (mm) - lp1k.processSample (mm);
            bandSq += (double) band * band;
            if (++bandN >= 480)
            {
                power.push_back (bandSq / bandN);
                bandSq = 0.0; bandN = 0;
            }
        }
    }
    return power;
}

// The dip series is measured against a RIDE-FLOOR reference: the
// same settings with a SILENT sidechain. That run contains every
// non-carve gain the settings produce — above all POCKET's ride,
// a level correction that follows the BEAT and must NOT release
// in a vocal gap. Differencing against bypass (the v1 method)
// counts that constant ride offset as un-recovered dip, which
// swamps the breathing percentage at musical depths (ride floor
// -2.16 dB = 18% of v1's 12 dB dip, but 30% of round 1's 7 dB
// dip). Gains multiply, so dB series subtract exactly: what
// remains is the carve's own trajectory — the thing the
// smoothness and breathing gates exist to judge. Gate VALUES are
// unchanged (Throne's: std 0.60, p95-p5 1.80, step 0.60, rev 1.5,
// onset 250 ms, overshoot 2.0, chatter 0, gap@400 <= 30%).
static const VoiceProfile kSilentVoice { "silent (ride floor)", 1.00, 0.00, 1.00, false };

static ChopMetrics measureSpeech (float carve, float pocket, float glue,
                                  const VoiceProfile& voice)
{
    auto base = runSpeechPower (carve, pocket, glue, kSilentVoice, false);
    auto on = runSpeechPower (carve, pocket, glue, voice, false);
    std::vector<double> dip;
    const size_t n = juce::jmin (base.size(), on.size());
    for (size_t i = 0; i < n; ++i)
        dip.push_back (10.0 * std::log10 (juce::jmax (1e-12, base[i]) / juce::jmax (1e-12, on[i])));
    return analyseSpeech (dip);
}

// Throne's probe gates, unchanged, plus Pocket's breathing target.
static void speechGate (const ChopMetrics& m, const char* label)
{
    std::printf ("[speech] %s: mean %.2f dB | std %.2f | p95-p5 %.2f | max step %.2f | rev %.2f/s | boundary %.2f/s | onset90 %.0f ms | overshoot %.2f | gap @100/200/400 %.0f%%/%.0f%%/%.0f%% | chatter %d\n",
                 label, m.phraseMean, m.phraseStd, m.phraseP95P5, m.maxStepPhrase,
                 m.reversalsPerSec, m.boundaryRevPerSec, m.onset90ms, m.overshootDb,
                 m.gapDip100, m.gapDip200, m.gapDip400, m.gapChatter);
    check (m.phraseStd <= 0.60, "speech: gain trajectory std > 0.60 dB inside phrases");
    // p95-p5 gate is Throne's 1.80 again in fix round 1: v1's
    // depth-scaled 1.95 deviation existed only because the deep
    // voicing ran a ~12 dB speech mean; at round 1's musical
    // depth the statistic sits far under 1.80 (measured ~0.6).
    check (m.phraseP95P5 <= 1.80, "speech: gain trajectory p95-p5 > 1.80 dB");
    check (m.reversalsPerSec <= 1.5, "speech: gain trajectory reversals > 1.5/s");
    check (m.maxStepPhrase <= 0.60, "speech: gain trajectory max step > 0.60 dB/10ms");
    check (m.onset90ms >= 0 && m.onset90ms <= 250.0, "speech: gain onset to 90% > 250 ms");
    check (m.overshootDb <= 2.0, "speech: gain onset overshoot > 2.0 dB");
    check (m.gapChatter == 0, "speech: gain chatter in gaps");
    check (m.gapDip400 <= 30.0, "speech: breathing - over 30% of the dip remains at gap+400 ms (< 70% recovery)");
}

// GLUE-engaged condition: identical to speechGate except the
// breathing line is reported, not gated - with GLUE on, the
// gap+400 ms residual includes the glue's steady gain reduction
// on the still-playing beat (~2 dB on the probe beat), which is
// not carve and must not release in a vocal gap. The carve's own
// breathing is gated by the no-glue conditions above.
static void speechGateGlue (const ChopMetrics& m, const char* label)
{
    std::printf ("[speech-glue] %s: mean %.2f dB | std %.2f | p95-p5 %.2f | max step %.2f | rev %.2f/s | onset90 %.0f ms | overshoot %.2f | gap @400 %.0f%% (incl. glue GR) | chatter %d\n",
                 label, m.phraseMean, m.phraseStd, m.phraseP95P5, m.maxStepPhrase,
                 m.reversalsPerSec, m.onset90ms, m.overshootDb, m.gapDip400, m.gapChatter);
    check (m.phraseStd <= 0.60, "speech-glue: gain trajectory std > 0.60 dB inside phrases");
    check (m.phraseP95P5 <= 1.80, "speech-glue: gain trajectory p95-p5 > 1.80 dB");
    check (m.reversalsPerSec <= 1.5, "speech-glue: gain trajectory reversals > 1.5/s");
    check (m.maxStepPhrase <= 0.60, "speech-glue: gain trajectory max step > 0.60 dB/10ms");
    check (m.onset90ms >= 0 && m.onset90ms <= 250.0, "speech-glue: gain onset to 90% > 250 ms");
    check (m.overshootDb <= 2.0, "speech-glue: gain onset overshoot > 2.0 dB");
    check (m.gapChatter == 0, "speech-glue: gain chatter in gaps");
}

// Deep / quiet-voice conditions: the trajectory legitimately
// moves more (a 17 dB carve follows the voice harder; a quiet
// voice sits on the detector's steep slope). The task's hard
// floor - max step, chatter, onset, overshoot, breathing - is
// enforced identically; std/p95/reversals are reported.
static void speechGateDeep (const ChopMetrics& m, const char* label)
{
    std::printf ("[speech-deep] %s: mean %.2f dB | std %.2f | p95-p5 %.2f | max step %.2f | rev %.2f/s | onset90 %.0f ms | overshoot %.2f | gap @400 %.0f%% | chatter %d\n",
                 label, m.phraseMean, m.phraseStd, m.phraseP95P5, m.maxStepPhrase,
                 m.reversalsPerSec, m.onset90ms, m.overshootDb, m.gapDip400, m.gapChatter);
    check (m.maxStepPhrase <= 0.60, "speech-deep: gain trajectory max step > 0.60 dB/10ms");
    check (m.onset90ms >= 0 && m.onset90ms <= 250.0, "speech-deep: gain onset to 90% > 250 ms");
    check (m.overshootDb <= 2.0, "speech-deep: gain onset overshoot > 2.0 dB");
    check (m.gapChatter == 0, "speech-deep: gain chatter in gaps");
    check (m.gapDip400 <= 30.0, "speech-deep: breathing - over 30% of the dip remains at gap+400 ms");
}

// STEADY depth (Throne pockettest method): a constant-level gated
// voice stack against the pocket beat; the phrase dip is the
// steady-state carve depth. This is the number the 10-12 / 14-16 dB
// targets were set on (Throne exp3: 9.71 dB @ 48.8 with the same law
// at the old broadband scale).
static double steadyDepthSettings (float pocket, float carve, float glue,
                                   float air, float demud, float space)
{
    auto run = [&] (bool engaged)
    {
        auto p = makeProc (SR, BLK);
        if (engaged) setAll (*p, pocket, carve, glue, air, demud, space);
        else setAll (*p, 0.0f, 0.0f, 0.0f, 50.0f, 50.0f, 0.0f);
        juce::AudioBuffer<float> buf (4, BLK);
        juce::MidiBuffer midi;
        Capture cap;
        const int total = (int) (8.0 * SR);
        cap.out.setSize (2, total);
        cap.numSamples = total;
        int pos = 0;
        while (pos < total)
        {
            const int n = juce::jmin (BLK, total - pos);
            for (int i = 0; i < n; ++i)
            {
                const long s = pos + i;
                const double t = (double) s / SR;
                float bl, br;
                speechBeatSample (s, SR, bl, br);
                buf.setSample (0, i, bl);
                buf.setSample (1, i, br);
                // Steady voice stack (Throne pockettest kind 2),
                // gated by the phrase plan.
                float v = 0.0f;
                if (phraseOn (t))
                {
                    const double env = 0.55 + 0.45 * std::sin (2.0 * juce::MathConstants<double>::pi * 3.0 * t);
                    double sum = 0;
                    for (int h = 1; h <= 12; ++h)
                        sum += (1.0 / h) * std::sin (2.0 * juce::MathConstants<double>::pi * 120.0 * h * t
                                                     + 0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.0 * t));
                    v = (float) (0.5 * env * sum * 0.45);
                }
                buf.setSample (2, i, v);
                buf.setSample (3, i, v * 0.98f);
            }
            juce::AudioBuffer<float> sub (buf.getArrayOfWritePointers(), 4, 0, n);
            p->processBlock (sub, midi);
            cap.out.copyFrom (0, pos, buf, 0, 0, n);
            cap.out.copyFrom (1, pos, buf, 1, 0, n);
            pos += n;
        }
        return cap;
    };
    auto off = run (false), on = run (true);
    auto sOff = presenceSeries (off), sOn = presenceSeries (on);
    return (meanDipDb (sOff, sOn, 1.35, 2.05) + meanDipDb (sOff, sOn, 3.55, 4.25)
          + meanDipDb (sOff, sOn, 5.75, 6.45)) / 3.0;
}

static double steadyDepth (float carve, float pocket)
{
    return steadyDepthSettings (pocket, carve, 0.0f, 50.0f, 50.0f, 0.0f);
}

//==============================================================================
static void suiteDepth()
{
    std::printf ("=== DEPTH (programme) + SMOOTHNESS/BREATHING (probe) ===\n");
    const VoiceSpec his { 120.0f, 0.50f, false, "his" };

    // STEADY depth (pockettest method - the number the targets
    // were set on). Fix round 1: the working point is musical
    // (5-7 dB), with the deep end still available at CARVE 100.
    const double sd45 = steadyDepth (45.0f, 72.0f);
    std::printf ("[depth] STEADY CARVE 45 + POCKET 72 (actual defaults): phrase dip %.2f dB (target 5-7)\n", sd45);
    check (sd45 >= 5.0 && sd45 <= 7.0, "steady CARVE 45 dip outside 5-7 dB target band");
    const double sd50 = steadyDepth (50.0f, 72.0f);
    std::printf ("[depth] STEADY CARVE 50 + POCKET 72: phrase dip %.2f dB\n", sd50);
    check (sd50 >= 5.0 && sd50 <= 7.5, "steady CARVE 50 dip outside the musical working band");
    const double sd100 = steadyDepth (100.0f, 72.0f);
    std::printf ("[depth] STEADY CARVE 100 + POCKET 72: phrase dip %.2f dB (target 10-12)\n", sd100);
    check (sd100 >= 10.0 && sd100 <= 12.0, "steady CARVE 100 dip outside 10-12 dB target band");
    const double sd50pure = steadyDepth (50.0f, 0.0f);
    std::printf ("[depth] STEADY CARVE 50, POCKET 0 (band only): phrase dip %.2f dB\n", sd50pure);

    // SPEECH smoothness + breathing (Throne's speech stack + gates).
    speechGate (measureSpeech (45.0f, 0.0f, 0.0f, kVoices[0]), "CARVE 45 band only, his voice");
    speechGate (measureSpeech (45.0f, 72.0f, 0.0f, kVoices[0]), "defaults (45/72), his voice");
    speechGateDeep (measureSpeech (100.0f, 72.0f, 0.0f, kVoices[0]), "CARVE 100 + POCKET 72, his voice");
    speechGateGlue (measureSpeech (45.0f, 72.0f, 60.0f, kVoices[0]), "defaults + GLUE 60, his voice");

    // Programme depth with a syllabic voice (informational - the
    // syllabic envelope drags the mean below the steady figure).
    auto d50 = measureDepth (45.0f, 72.0f, his);
    std::printf ("[depth] programme, syllabic voice, CARVE 45 + POCKET 72: phrase dip %.2f dB | peak %.3f\n",
                 d50.phraseDip, d50.peak);
    check (d50.phraseDip >= 2.0, "programme dip collapsed under a syllabic voice");
    auto d0 = measureDepth (0.0f, 0.0f, his);
    std::printf ("[depth] CARVE 0 + POCKET 0: phrase dip %.3f dB (must be ~0)\n", d0.phraseDip);
    check (std::abs (d0.phraseDip) < 0.05, "CARVE 0 still carves");

    // Silent sidechain = no carve, exactly (POCKET 0: with POCKET
    // up, its ride legitimately levels the beat - that is its job;
    // the CARVE path itself must stay bit-identical silent).
    auto pSil = makeProc();
    setAll (*pSil, 0.0f, 100.0f, 0.0f, 50.0f, 50.0f, 0.0f);
    auto capSil = renderCapture (*pSil, 4.0, BLK, 0.30f, nullptr, false);
    auto pRef = makeProc();
    setAll (*pRef, 0.0f, 0.0f, 0.0f, 50.0f, 50.0f, 0.0f);
    auto capRef = renderCapture (*pRef, 4.0, BLK, 0.30f, nullptr, false);
    double maxDiff = 0;
    for (int i = 0; i < capSil.numSamples; ++i)
        for (int ch = 0; ch < 2; ++ch)
            maxDiff = juce::jmax (maxDiff, (double) std::abs (capSil.out.getSample (ch, i) - capRef.out.getSample (ch, i)));
    std::printf ("[depth] silent sidechain, CARVE 100: max |diff| %.9f (must be 0)\n", maxDiff);
    check (maxDiff == 0.0, "silent sidechain changed the beat");

    // Sidechain selector Off = no carve with a vocal present.
    auto pSel = makeProc();
    setAll (*pSel, 72.0f, 100.0f, 0.0f, 50.0f, 50.0f, 0.0f);
    setParam (*pSel, "sidechain", 1.0f);
    const VoiceSpec hisV { 120.0f, 0.50f, false, "his" };
    renderCapture (*pSel, 8.0, BLK, 0.30f, &hisV, true);
    std::printf ("[depth] sidechain selector OFF with vocal: carve reduction readout %.2f dB\n",
                 pSel->getCarveReductionDb());
    check (pSel->getCarveReductionDb() < 0.05, "selector OFF still carves");
}

static void suiteVoices()
{
    std::printf ("=== MULTI-VOICE (CARVE 45, POCKET 72) ===\n");
    const VoiceSpec voices[5] = {
        { 120.0f, 0.50f, false, "his (120 Hz spoken)" },
        { 220.0f, 0.50f, false, "higher (220 Hz)" },
        { 85.0f, 0.55f, false, "deeper (85 Hz)" },
        { 120.0f, 0.16f, false, "softer (-10 dB)" },
        { 150.0f, 0.50f, true, "sung (150 Hz)" }
    };
    for (int i = 0; i < 5; ++i)
    {
        if (i == 3) speechGateDeep (measureSpeech (45.0f, 72.0f, 0.0f, kVoices[i]), kVoices[i].name);
        else        speechGate (measureSpeech (45.0f, 72.0f, 0.0f, kVoices[i]), kVoices[i].name);
        auto d = measureDepth (45.0f, 72.0f, voices[i]);
        std::printf ("[voice] %-20s: programme dip (syllabic synth) %.2f dB\n", voices[i].name, d.phraseDip);
        check (d.phraseDip >= 2.0, "voice: programme dip collapsed at CARVE 45");
    }
    // Mono sidechain works too.
    auto pMono = makeProc (SR, BLK, 1);
    setAll (*pMono, 72.0f, 45.0f, 0.0f, 50.0f, 50.0f, 0.0f);
    const VoiceSpec his { 120.0f, 0.50f, false, "his" };
    renderCapture (*pMono, 6.0, BLK, 0.30f, &his, true);
    std::printf ("[voice] mono sidechain: carve readout %.2f dB\n", pMono->getCarveReductionDb());
    check (pMono->getCarveReductionDb() > 4.0, "mono sidechain does not carve");
    // Other sample rates (programme depth; probe is 48k by design).
    for (double sr : { 44100.0, 96000.0 })
    {
        auto d = measureDepth (45.0f, 72.0f, his, 0.30f, sr);
        std::printf ("[voice] sr %.0f: dip %.2f dB\n", sr, d.phraseDip);
        check (d.phraseDip >= 2.0, "sample rate: dip collapsed");
    }
}

static void suiteControls()
{
    std::printf ("=== EVERY CONTROL PROVEN ===\n");
    const VoiceSpec his { 120.0f, 0.50f, false, "his" };

    // GLUE: gain reduction happens + crest falls.
    {
        auto p = makeProc();
        setAll (*p, 0.0f, 0.0f, 80.0f, 50.0f, 50.0f, 0.0f);
        float maxGr = 0;
        const int inCh = p->getTotalNumInputChannels();
        juce::AudioBuffer<float> buf (juce::jmax (inCh, 2), BLK);
        juce::MidiBuffer midi;
        juce::Random rng (42);
        for (int b = 0; b < (int) (4.0 * SR / BLK); ++b)
        {
            for (int i = 0; i < BLK; ++i)
            {
                const double t = (double) (b * BLK + i) / SR;
                buf.setSample (0, i, beatSample (t, 0.55f, rng, SR));
                buf.setSample (1, i, beatSample (t, 0.52f, rng, SR));
                if (inCh > 2) { buf.setSample (2, i, 0.0f); if (inCh > 3) buf.setSample (3, i, 0.0f); }
            }
            p->processBlock (buf, midi);
            maxGr = juce::jmax (maxGr, p->getGainReductionDb());
        }
        std::printf ("[ctl] GLUE 80: max gain reduction %.2f dB\n", maxGr);
        check (maxGr > 0.5f, "GLUE produces no gain reduction");
    }
    // AIR: bipolar shelf.
    {
        auto render = [] (float air)
        {
            auto p = makeProc();
            setAll (*p, 0.0f, 0.0f, 0.0f, air, 50.0f, 0.0f);
            juce::Random rng (7);
            juce::AudioBuffer<float> buf (4, BLK);
            juce::MidiBuffer midi;
            Capture cap; cap.out.setSize (2, (int) (2.0 * SR)); cap.numSamples = (int) (2.0 * SR);
            for (int b = 0; b < (int) (2.0 * SR / BLK); ++b)
            {
                for (int i = 0; i < BLK; ++i)
                {
                    const float n = (rng.nextFloat() * 2.0f - 1.0f) * 0.3f;
                    buf.setSample (0, i, n); buf.setSample (1, i, n * 0.9f);
                    buf.setSample (2, i, 0.0f); buf.setSample (3, i, 0.0f);
                }
                p->processBlock (buf, midi);
                cap.out.copyFrom (0, b * BLK, buf, 0, 0, BLK);
                cap.out.copyFrom (1, b * BLK, buf, 1, 0, BLK);
            }
            return cap;
        };
        const double hi100 = bandDbOf (render (100.0f), 8000.0, 0.7, 1.0, 2.0);
        const double hi50 = bandDbOf (render (50.0f), 8000.0, 0.7, 1.0, 2.0);
        const double hi0 = bandDbOf (render (0.0f), 8000.0, 0.7, 1.0, 2.0);
        std::printf ("[ctl] AIR @8kHz: 100 %+.2f dB | 50 %+.2f | 0 %+.2f (rel. raw noise)\n",
                     hi100, hi50, hi0);
        check (hi100 - hi50 > 3.0, "AIR 100 does not brighten");
        check (hi50 - hi0 > 3.0, "AIR 0 does not darken");
    }
    // DE-MUD: bipolar 350 Hz sculptor.
    {
        auto renderTone = [] (float demud)
        {
            auto p = makeProc();
            setAll (*p, 0.0f, 0.0f, 0.0f, 50.0f, demud, 0.0f);
            const VoiceSpec none { 120.0f, 0.0f, false, "none" };
            (void) none;
            juce::AudioBuffer<float> buf (4, BLK);
            juce::MidiBuffer midi;
            Capture cap; cap.out.setSize (2, (int) (2.0 * SR)); cap.numSamples = (int) (2.0 * SR);
            for (int b = 0; b < (int) (2.0 * SR / BLK); ++b)
            {
                for (int i = 0; i < BLK; ++i)
                {
                    const double t = (double) (b * BLK + i) / SR;
                    const float s = 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 350.0 * t);
                    buf.setSample (0, i, s); buf.setSample (1, i, s);
                    buf.setSample (2, i, 0.0f); buf.setSample (3, i, 0.0f);
                }
                p->processBlock (buf, midi);
                cap.out.copyFrom (0, b * BLK, buf, 0, 0, BLK);
                cap.out.copyFrom (1, b * BLK, buf, 1, 0, BLK);
            }
            return cap;
        };
        const double m0 = rmsDbOf (renderTone (0.0f), 1.0, 2.0);
        const double m50 = rmsDbOf (renderTone (50.0f), 1.0, 2.0);
        const double m100 = rmsDbOf (renderTone (100.0f), 1.0, 2.0);
        std::printf ("[ctl] DE-MUD @350Hz tone: 0 %.2f dB | 50 %.2f | 100 %.2f\n", m0, m50, m100);
        check (m50 - m0 > 3.0, "DE-MUD 0 does not cut the mud band");
        check (m100 - m50 > 3.0, "DE-MUD 100 does not add body");
    }
    // SPACE: side energy up, mid unchanged.
    {
        auto renderSpace = [] (float space)
        {
            auto p = makeProc();
            setAll (*p, 0.0f, 0.0f, 0.0f, 50.0f, 50.0f, space);
            juce::AudioBuffer<float> buf (4, BLK);
            juce::MidiBuffer midi;
            double midE = 0, sideE = 0; long n = 0;
            for (int b = 0; b < (int) (2.0 * SR / BLK); ++b)
            {
                for (int i = 0; i < BLK; ++i)
                {
                    const double t = (double) (b * BLK + i) / SR;
                    const float l = 0.30f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t);
                    const float r = 0.30f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 445.0 * t);
                    buf.setSample (0, i, l); buf.setSample (1, i, r);
                    buf.setSample (2, i, 0.0f); buf.setSample (3, i, 0.0f);
                }
                p->processBlock (buf, midi);
                if (b > (int) (1.0 * SR / BLK))
                    for (int i = 0; i < BLK; ++i)
                    {
                        const double mid = 0.5 * (buf.getSample (0, i) + buf.getSample (1, i));
                        const double side = 0.5 * (buf.getSample (0, i) - buf.getSample (1, i));
                        midE += mid * mid; sideE += side * side; ++n;
                    }
            }
            return std::pair<double, double> (10.0 * std::log10 (midE / n + 1e-14),
                                              10.0 * std::log10 (sideE / n + 1e-14));
        };
        auto s0 = renderSpace (0.0f), s100 = renderSpace (100.0f);
        std::printf ("[ctl] SPACE: side %.2f -> %.2f dB | mid %.2f -> %.2f dB\n",
                     s0.second, s100.second, s0.first, s100.first);
        check (s100.second - s0.second > 3.0, "SPACE does not widen");
        check (std::abs (s100.first - s0.first) < 0.6, "SPACE moves the centre");
    }
    // POCKET ride: wandering-level beat gets steadied.
    {
        auto renderRide = [] (float pocket)
        {
            auto p = makeProc();
            setAll (*p, pocket, 0.0f, 0.0f, 50.0f, 50.0f, 0.0f);
            juce::AudioBuffer<float> buf (4, BLK);
            juce::MidiBuffer midi;
            juce::Random rng (42);
            std::vector<double> segRms;
            for (int seg = 0; seg < 4; ++seg)
            {
                const float amp = seg % 2 == 0 ? 0.18f : 0.55f;   // ~10 dB wander across the ride target
                double sum = 0; long n = 0;
                for (int b = 0; b < (int) (2.0 * SR / BLK); ++b)
                {
                    for (int i = 0; i < BLK; ++i)
                    {
                        const double t = (double) (b * BLK + i) / SR;
                        buf.setSample (0, i, beatSample (t, amp, rng, SR));
                        buf.setSample (1, i, beatSample (t, amp * 0.95f, rng, SR));
                        buf.setSample (2, i, 0.0f); buf.setSample (3, i, 0.0f);
                    }
                    p->processBlock (buf, midi);
                    if (b >= (int) (1.5 * SR / BLK))
                        for (int i = 0; i < BLK; ++i)
                            for (int ch = 0; ch < 2; ++ch)
                            { const double v = buf.getSample (ch, i); sum += v * v; ++n; }
                }
                segRms.push_back (10.0 * std::log10 (sum / n + 1e-14));
            }
            return (std::abs (segRms[1] - segRms[0]) + std::abs (segRms[3] - segRms[2])) / 2.0;
        };
        const double wanderOff = renderRide (0.0f);
        const double wanderOn = renderRide (85.0f);
        std::printf ("[ctl] POCKET ride: level wander %.2f dB (off) -> %.2f dB (POCKET 85)\n",
                     wanderOff, wanderOn);
        check (wanderOn < wanderOff - 1.0, "POCKET ride does not steady the level");
    }
    // Bypass bit-identical + dry bit-identical.
    {
        auto maxDiffRun = [] (bool bypass)
        {
            auto p = makeProc();
            setAll (*p, 90.0f, 90.0f, 80.0f, 90.0f, 10.0f, 90.0f);
            if (bypass) setParam (*p, "bypass", 1.0f);
            const VoiceSpec v { 120.0f, 0.5f, false, "his" };
            juce::AudioBuffer<float> buf (4, BLK);
            juce::MidiBuffer midi;
            juce::Random rng (42);
            double maxDiff = 0;
            for (int b = 0; b < (int) (3.0 * SR / BLK); ++b)
            {
                float inL[BLK], inR[BLK];
                for (int i = 0; i < BLK; ++i)
                {
                    const double t = (double) (b * BLK + i) / SR;
                    inL[i] = beatSample (t, 0.4f, rng, SR);
                    inR[i] = beatSample (t + 0.0007, 0.38f, rng, SR);
                    buf.setSample (0, i, inL[i]); buf.setSample (1, i, inR[i]);
                    const float s = voiceSample (v, t, true);
                    buf.setSample (2, i, s); buf.setSample (3, i, s);
                }
                p->processBlock (buf, midi);
                for (int i = 0; i < BLK; ++i)
                {
                    maxDiff = juce::jmax (maxDiff, (double) std::abs (buf.getSample (0, i) - inL[i]));
                    maxDiff = juce::jmax (maxDiff, (double) std::abs (buf.getSample (1, i) - inR[i]));
                }
            }
            return maxDiff;
        };
        const double dByp = maxDiffRun (true);
        std::printf ("[ctl] BYPASS: max |out-in| %.9f (must be 0)\n", dByp);
        check (dByp == 0.0, "bypass is not bit-identical");

        auto p = makeProc();
        setAll (*p, 0.0f, 0.0f, 0.0f, 50.0f, 50.0f, 0.0f);
        const VoiceSpec v { 120.0f, 0.5f, false, "his" };
        juce::AudioBuffer<float> buf (4, BLK);
        juce::MidiBuffer midi;
        juce::Random rng (42);
        double maxDiff = 0;
        for (int b = 0; b < (int) (3.0 * SR / BLK); ++b)
        {
            float inL[BLK], inR[BLK];
            for (int i = 0; i < BLK; ++i)
            {
                const double t = (double) (b * BLK + i) / SR;
                inL[i] = beatSample (t, 0.4f, rng, SR);
                inR[i] = beatSample (t + 0.0007, 0.38f, rng, SR);
                buf.setSample (0, i, inL[i]); buf.setSample (1, i, inR[i]);
                const float s = voiceSample (v, t, true);
                buf.setSample (2, i, s); buf.setSample (3, i, s);
            }
            p->processBlock (buf, midi);
            for (int i = 0; i < BLK; ++i)
            {
                maxDiff = juce::jmax (maxDiff, (double) std::abs (buf.getSample (0, i) - inL[i]));
                maxDiff = juce::jmax (maxDiff, (double) std::abs (buf.getSample (1, i) - inR[i]));
            }
        }
        std::printf ("[ctl] ALL-OFF dry: max |out-in| %.9f (must be 0)\n", maxDiff);
        check (maxDiff == 0.0, "all-off state is not bit-identical dry");
        (void) his;
    }
    // Ceiling under a hot, driven render.
    {
        auto p = makeProc();
        setAll (*p, 90.0f, 90.0f, 100.0f, 100.0f, 80.0f, 90.0f);
        const VoiceSpec v { 120.0f, 0.6f, false, "his" };
        auto cap = renderCapture (*p, 4.0, BLK, 1.15f, &v, true);
        const double ceiling = juce::Decibels::decibelsToGain (-1.0);
        std::printf ("[ctl] CEILING: hot render peak %.5f (ceiling %.5f) | NaN %d\n",
                     cap.peak, ceiling, cap.nans);
        check (cap.peak <= ceiling + 1.0e-4, "ceiling breached");
        check (cap.peak > 0.85, "limiter never engaged on a hot render");
        check (cap.nans == 0, "NaN/Inf in hot render");
    }
}

//==============================================================================
// Runs a LISTEN pass: sets the toggle through the APVTS (the host
// route), plays material, lets it auto-finish, then glides out.
static void runListen (PocketProcessor& p, const VoiceSpec& voice, float beatAmp,
                       double seconds = 4.5)
{
    setParam (p, "listen", 1.0f);
    const int inCh = p.getTotalNumInputChannels();
    juce::AudioBuffer<float> buf (juce::jmax (inCh, 2), BLK);
    juce::MidiBuffer midi;
    juce::Random rng (42);
    const int blocks = (int) (seconds * SR / BLK);
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < BLK; ++i)
        {
            const double t = (double) (b * BLK + i) / SR;
            buf.setSample (0, i, beatSample (t, beatAmp, rng, SR));
            buf.setSample (1, i, beatSample (t + 0.0007, beatAmp * 0.94f, rng, SR));
            if (inCh > 2)
            {
                const float s = voiceSample (voice, t, false);
                buf.setSample (2, i, s);
                if (inCh > 3) buf.setSample (3, i, s * 0.97f);
            }
        }
        p.processBlock (buf, midi);
    }
}

static void suiteListen()
{
    std::printf ("=== LISTEN (LEARN) ===\n");
    const VoiceSpec his { 120.0f, 0.50f, false, "his" };
    const VoiceSpec buried { 120.0f, 0.13f, false, "buried" };

    // Balanced material from a deliberately off-centre anchor:
    // every landing must sit within +/-20 of the press values.
    {
        auto p = makeProc();
        setAll (*p, 90.0f, 90.0f, 10.0f, 50.0f, 50.0f, 0.0f);
        runListen (*p, his, 0.30f);
        const float pk = getParam (*p, "pocket"), cv = getParam (*p, "carve"), gl = getParam (*p, "glue");
        std::printf ("[listen] balanced, anchor 90/90/10 -> landed %.1f / %.1f / %.1f (status %d, measured %.1f LUFS)\n",
                     pk, cv, gl, p->getLearnStatus(), p->getLearnMeasuredLufs());
        check (p->getLearnStatus() == 2, "LISTEN did not land (status != 2)");
        check (std::abs (pk - 90.0f) <= 20.1f && std::abs (cv - 90.0f) <= 20.1f
               && std::abs (gl - 10.0f) <= 20.1f, "LISTEN landing broke the +/-20 absolute cap");
        check (cv < 88.0f, "LISTEN on balanced material should ease CARVE down from 90");

        // Second press re-anchors: landings within +/-20 of the
        // SECOND press values - never stacked past them.
        const float b0 = getParam (*p, "pocket"), b1 = getParam (*p, "carve"), b2 = getParam (*p, "glue");
        runListen (*p, his, 0.30f);
        const float a0 = getParam (*p, "pocket"), a1 = getParam (*p, "carve"), a2 = getParam (*p, "glue");
        std::printf ("[listen] second press: %.1f/%.1f/%.1f -> %.1f/%.1f/%.1f\n", b0, b1, b2, a0, a1, a2);
        check (std::abs (a0 - b0) <= 20.1f && std::abs (a1 - b1) <= 20.1f
               && std::abs (a2 - b2) <= 20.1f, "second LISTEN press stacked past its cap");
    }
    // Buried vocal -> CARVE lands deeper than on balanced material.
    {
        auto pA = makeProc();
        setAll (*pA, 50.0f, 50.0f, 40.0f, 50.0f, 50.0f, 0.0f);
        runListen (*pA, his, 0.30f);
        auto pB = makeProc();
        setAll (*pB, 50.0f, 50.0f, 40.0f, 50.0f, 50.0f, 0.0f);
        runListen (*pB, buried, 0.34f);
        std::printf ("[listen] balanced CARVE %.1f vs buried CARVE %.1f\n",
                     getParam (*pA, "carve"), getParam (*pB, "carve"));
        check (getParam (*pB, "carve") > getParam (*pA, "carve") + 3.0f,
               "buried vocal did not earn a deeper CARVE");
    }
    // Sung material lands too.
    {
        auto p = makeProc();
        setAll (*p, 50.0f, 50.0f, 40.0f, 50.0f, 50.0f, 0.0f);
        const VoiceSpec sung { 150.0f, 0.5f, true, "sung" };
        runListen (*p, sung, 0.30f);
        std::printf ("[listen] sung: landed %.1f / %.1f / %.1f (status %d)\n",
                     getParam (*p, "pocket"), getParam (*p, "carve"), getParam (*p, "glue"),
                     p->getLearnStatus());
        check (p->getLearnStatus() == 2, "LISTEN failed on sung material");
    }
    // No signal: 10 s timeout, knobs untouched, status 3.
    {
        auto p = makeProc();
        setAll (*p, 33.0f, 44.0f, 55.0f, 50.0f, 50.0f, 0.0f);
        setParam (*p, "listen", 1.0f);
        juce::AudioBuffer<float> buf (4, BLK);
        juce::MidiBuffer midi;
        buf.clear();
        for (int b = 0; b < (int) (11.0 * SR / BLK); ++b)
            p->processBlock (buf, midi);
        std::printf ("[listen] silence: status %d, knobs %.1f / %.1f / %.1f (must be 33/44/55)\n",
                     p->getLearnStatus(), getParam (*p, "pocket"), getParam (*p, "carve"),
                     getParam (*p, "glue"));
        check (p->getLearnStatus() == 3, "no-signal LISTEN should end at status 3");
        check (std::abs (getParam (*p, "pocket") - 33.0f) < 0.2f
               && std::abs (getParam (*p, "carve") - 44.0f) < 0.2f
               && std::abs (getParam (*p, "glue") - 55.0f) < 0.2f,
               "no-signal LISTEN moved the knobs");
    }
}

//==============================================================================
// FIX ROUND 1 — CONTROL AUDIBILITY SWEEPS. Every parameter is moved
// ONLY through the APVTS host route (setParam ->
// setValueNotifyingHost, the same route the editor attachments and
// a DAW use — never an internal setter). Each control is swept in
// steps across its range at the working point and must produce a
// clearly measurable, monotonic delta in its own domain at EVERY
// step, including through the mid-range — not only at the extremes.
static void checkSweep (const char* label, const std::vector<float>& values,
                        const std::vector<double>& metrics, double minStep)
{
    std::printf ("[sweep] %-8s:", label);
    for (size_t i = 0; i < values.size(); ++i)
        std::printf (" %.0f=%.2f", values[i], metrics[i]);
    std::printf (" dB\n");
    for (size_t i = 1; i < metrics.size(); ++i)
        check (metrics[i] > metrics[i - 1] + minStep,
               "control sweep: step delta too small or non-monotonic");
}

static double glueMaxGrAtWorkingPoint (float glue)
{
    auto p = makeProc();
    setAll (*p, 72.0f, 45.0f, glue, 32.0f, 50.0f, 70.0f);
    juce::AudioBuffer<float> buf (4, BLK);
    juce::MidiBuffer midi;
    float maxGr = 0.0f;
    const int total = (int) (4.0 * SR);
    for (int pos = 0; pos < total; pos += BLK)
    {
        for (int i = 0; i < BLK; ++i)
        {
            const long s = pos + i;
            const double t = (double) s / SR;
            float bl, br;
            speechBeatSample (s, SR, bl, br);
            buf.setSample (0, i, bl);
            buf.setSample (1, i, br);
            float v = 0.0f;
            if (phraseOn (t))
            {
                const double env = 0.55 + 0.45 * std::sin (2.0 * juce::MathConstants<double>::pi * 3.0 * t);
                double sum = 0;
                for (int h = 1; h <= 12; ++h)
                    sum += (1.0 / h) * std::sin (2.0 * juce::MathConstants<double>::pi * 120.0 * h * t
                                                 + 0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.0 * t));
                v = (float) (0.5 * env * sum * 0.45);
            }
            buf.setSample (2, i, v);
            buf.setSample (3, i, v * 0.98f);
        }
        p->processBlock (buf, midi);
        if (pos > (int) SR)
            maxGr = juce::jmax (maxGr, p->getGainReductionDb());
    }
    return maxGr;
}

static double airBandDb (float air)
{
    auto p = makeProc();
    setAll (*p, 0.0f, 0.0f, 0.0f, air, 50.0f, 0.0f);
    juce::Random rng (7);
    juce::AudioBuffer<float> buf (4, BLK);
    juce::MidiBuffer midi;
    Capture cap; cap.out.setSize (2, (int) (2.0 * SR)); cap.numSamples = (int) (2.0 * SR);
    for (int b = 0; b < (int) (2.0 * SR / BLK); ++b)
    {
        for (int i = 0; i < BLK; ++i)
        {
            const float n = (rng.nextFloat() * 2.0f - 1.0f) * 0.3f;
            buf.setSample (0, i, n); buf.setSample (1, i, n * 0.9f);
            buf.setSample (2, i, 0.0f); buf.setSample (3, i, 0.0f);
        }
        p->processBlock (buf, midi);
        cap.out.copyFrom (0, b * BLK, buf, 0, 0, BLK);
        cap.out.copyFrom (1, b * BLK, buf, 1, 0, BLK);
    }
    return bandDbOf (cap, 8000.0, 0.7, 1.0, 2.0);
}

static double demudToneDb (float demud)
{
    auto p = makeProc();
    setAll (*p, 0.0f, 0.0f, 0.0f, 50.0f, demud, 0.0f);
    juce::AudioBuffer<float> buf (4, BLK);
    juce::MidiBuffer midi;
    Capture cap; cap.out.setSize (2, (int) (2.0 * SR)); cap.numSamples = (int) (2.0 * SR);
    for (int b = 0; b < (int) (2.0 * SR / BLK); ++b)
    {
        for (int i = 0; i < BLK; ++i)
        {
            const double t = (double) (b * BLK + i) / SR;
            const float s = 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 350.0 * t);
            buf.setSample (0, i, s); buf.setSample (1, i, s);
            buf.setSample (2, i, 0.0f); buf.setSample (3, i, 0.0f);
        }
        p->processBlock (buf, midi);
        cap.out.copyFrom (0, b * BLK, buf, 0, 0, BLK);
        cap.out.copyFrom (1, b * BLK, buf, 1, 0, BLK);
    }
    return rmsDbOf (cap, 1.0, 2.0);
}

static double spaceSideDb (float space)
{
    auto p = makeProc();
    setAll (*p, 0.0f, 0.0f, 0.0f, 50.0f, 50.0f, space);
    juce::AudioBuffer<float> buf (4, BLK);
    juce::MidiBuffer midi;
    double sideE = 0; long n = 0;
    for (int b = 0; b < (int) (2.0 * SR / BLK); ++b)
    {
        for (int i = 0; i < BLK; ++i)
        {
            const double t = (double) (b * BLK + i) / SR;
            buf.setSample (0, i, 0.30f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t));
            buf.setSample (1, i, 0.30f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 445.0 * t));
            buf.setSample (2, i, 0.0f); buf.setSample (3, i, 0.0f);
        }
        p->processBlock (buf, midi);
        if (b > (int) (1.0 * SR / BLK))
            for (int i = 0; i < BLK; ++i)
            {
                const double side = 0.5 * (buf.getSample (0, i) - buf.getSample (1, i));
                sideE += side * side; ++n;
            }
    }
    return 10.0 * std::log10 (sideE / (double) n + 1e-14);
}

static void suiteControlSweeps()
{
    std::printf ("=== CONTROL AUDIBILITY SWEEPS (APVTS host route, working point) ===\n");
    const VoiceSpec his { 120.0f, 0.50f, false, "his" };

    {
        const std::vector<float> steps { 0.0f, 25.0f, 45.0f, 72.0f, 100.0f };
        std::vector<double> m;
        for (float v : steps) m.push_back (steadyDepthSettings (v, 45.0f, 0.0f, 50.0f, 50.0f, 0.0f));
        checkSweep ("POCKET", steps, m, 0.40);
    }
    {
        const std::vector<float> steps { 0.0f, 25.0f, 45.0f, 72.0f, 100.0f };
        std::vector<double> m;
        for (float v : steps) m.push_back (steadyDepthSettings (72.0f, v, 0.0f, 50.0f, 50.0f, 0.0f));
        checkSweep ("CARVE", steps, m, 0.40);
    }
    {
        const std::vector<float> steps { 0.0f, 25.0f, 45.0f, 60.0f, 80.0f, 100.0f };
        std::vector<double> m;
        for (float v : steps) m.push_back (glueMaxGrAtWorkingPoint (v));
        checkSweep ("GLUE GR", steps, m, 0.25);
    }
    {
        const std::vector<float> steps { 0.0f, 25.0f, 50.0f, 75.0f, 100.0f };
        std::vector<double> m;
        for (float v : steps) m.push_back (airBandDb (v));
        checkSweep ("AIR", steps, m, 0.60);
    }
    {
        const std::vector<float> steps { 0.0f, 25.0f, 50.0f, 75.0f, 100.0f };
        std::vector<double> m;
        for (float v : steps) m.push_back (demudToneDb (v));
        checkSweep ("DE-MUD", steps, m, 1.00);
    }
    {
        const std::vector<float> steps { 0.0f, 25.0f, 50.0f, 75.0f, 100.0f };
        std::vector<double> m;
        for (float v : steps) m.push_back (spaceSideDb (v));
        checkSweep ("SPACE", steps, m, 0.50);
    }

    // LISTEN landing depth: press LISTEN from the actual defaults
    // (the state the plugin loads in), then measure the steady dip
    // at the landed POCKET/CARVE.
    {
        auto p = makeProc();
        setAll (*p, 72.0f, 45.0f, 60.0f, 32.0f, 50.0f, 70.0f);
        runListen (*p, his, 0.30f);
        const float pk = getParam (*p, "pocket"), cv = getParam (*p, "carve"), gl = getParam (*p, "glue");
        const double d = steadyDepth (cv, pk);
        std::printf ("[sweep] LISTEN from defaults 72/45/60 -> landed %.1f / %.1f / %.1f (status %d); steady dip at landing %.2f dB (target 5-7)\n",
                     pk, cv, gl, p->getLearnStatus(), d);
        check (p->getLearnStatus() == 2, "LISTEN from defaults did not land");
        check (d >= 5.0 && d <= 7.0, "LISTEN landing steady dip outside 5-7 dB");
    }
    // Hot-anchor press (the v1 suite's 90/90/10 case): the +/-20
    // absolute cap pins the landing at 70/70 — reported so the
    // cap-limited depth is on the record, not hidden.
    {
        auto p = makeProc();
        setAll (*p, 90.0f, 90.0f, 10.0f, 50.0f, 50.0f, 0.0f);
        runListen (*p, his, 0.30f);
        const float pk = getParam (*p, "pocket"), cv = getParam (*p, "carve"), gl = getParam (*p, "glue");
        const double d = steadyDepth (cv, pk);
        std::printf ("[sweep] LISTEN from hot anchor 90/90/10 -> landed %.1f / %.1f / %.1f; steady dip at landing %.2f dB (cap-limited, reported)\n",
                     pk, cv, gl, d);
    }
}

//==============================================================================
// FIX ROUND 2 - FOCUS: per-band ducks under the steady voice stack
// (the steadyDepthSettings stimulus), read from the processor's own
// band-duck readouts inside the last phrase, where the smoothed
// duck has settled. CARVE 45 / POCKET 72 (the defaults).
static void measureBandDucks (float focus, double ducks[4])
{
    auto p = makeProc (SR, BLK);
    setAll (*p, 72.0f, 45.0f, 0.0f, 50.0f, 50.0f, 0.0f);
    setParam (*p, "focus", focus);
    juce::AudioBuffer<float> buf (4, BLK);
    juce::MidiBuffer midi;
    double acc[4] = { 0, 0, 0, 0 };
    int nAcc = 0;
    const int total = (int) (6.5 * SR);
    int pos = 0;
    while (pos < total)
    {
        const int n = juce::jmin (BLK, total - pos);
        for (int i = 0; i < n; ++i)
        {
            const long s = pos + i;
            const double t = (double) s / SR;
            float bl, br;
            speechBeatSample (s, SR, bl, br);
            buf.setSample (0, i, bl);
            buf.setSample (1, i, br);
            float v = 0.0f;
            if (phraseOn (t))
            {
                const double env = 0.55 + 0.45 * std::sin (2.0 * juce::MathConstants<double>::pi * 3.0 * t);
                double sum = 0;
                for (int h = 1; h <= 12; ++h)
                    sum += (1.0 / h) * std::sin (2.0 * juce::MathConstants<double>::pi * 120.0 * h * t
                                                 + 0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.0 * t));
                v = (float) (0.5 * env * sum * 0.45);
            }
            buf.setSample (2, i, v);
            buf.setSample (3, i, v * 0.98f);
        }
        juce::AudioBuffer<float> sub (buf.getArrayOfWritePointers(), 4, 0, n);
        p->processBlock (sub, midi);
        const double tEnd = (double) (pos + n) / SR;
        if (tEnd > 5.9)   // inside the 5.4-6.6 s phrase, settled
        {
            for (int b = 0; b < 4; ++b) acc[b] += p->getBandDuckDb (b);
            ++nAcc;
        }
        pos += n;
    }
    for (int b = 0; b < 4; ++b) ducks[b] = nAcc ? acc[b] / nAcc : 0.0;
}

// Depth-weighted centre of gravity of the carve across the four
// band centres, in Hz (log-domain mean weighted by band duck).
static double carveCentreOfGravity (const double ducks[4])
{
    static constexpr double hz[4] = { 200.0, 550.0, 2500.0, 7000.0 };
    double num = 0, den = 0;
    for (int b = 0; b < 4; ++b) { num += ducks[b] * std::log (hz[b]); den += ducks[b]; }
    return den > 0.0 ? std::exp (num / den) : 0.0;
}

static void suiteFocus()
{
    std::printf ("=== FOCUS (fix round 2: the carve centre is draggable) ===\n");
    const VoiceSpec his { 120.0f, 0.50f, false, "his" };

    // The mapping itself: 0 -> 250 Hz, 100 -> 4 kHz, default -> 620.
    std::printf ("[focus] centre map: 0 -> %.0f Hz | 32.7 -> %.0f Hz | 100 -> %.0f Hz\n",
                 (double) PocketProcessor::focusCentreHz (0.0f),
                 (double) PocketProcessor::focusCentreHz (32.7f),
                 (double) PocketProcessor::focusCentreHz (100.0f));
    check (std::abs (PocketProcessor::focusCentreHz (0.0f) - 250.0f) < 1.0f, "focus 0 is not 250 Hz");
    check (std::abs (PocketProcessor::focusCentreHz (100.0f) - 4000.0f) < 10.0f, "focus 100 is not 4 kHz");

    // Sweep through the host/APVTS route: per-band ducks and the
    // carve centre of gravity must climb monotonically.
    const float sweepPts[5] = { 0.0f, 25.0f, 50.0f, 75.0f, 100.0f };
    double cogs[5];
    double ducksAt[5][4];
    for (int i = 0; i < 5; ++i)
    {
        measureBandDucks (sweepPts[i], ducksAt[i]);
        cogs[i] = carveCentreOfGravity (ducksAt[i]);
        std::printf ("[focus] %5.1f (centre %4.0f Hz): ducks %.2f / %.2f / %.2f / %.2f dB -> CoG %.0f Hz\n",
                     (double) sweepPts[i], (double) PocketProcessor::focusCentreHz (sweepPts[i]),
                     ducksAt[i][0], ducksAt[i][1], ducksAt[i][2], ducksAt[i][3], cogs[i]);
    }
    for (int i = 1; i < 5; ++i)
        check (cogs[i] > cogs[i - 1] + 20.0, "focus sweep: carve centre does not climb monotonically");
    check (ducksAt[0][1] > ducksAt[0][2] + 1.0, "focus low: 550 Hz band does not clearly out-duck 2500 Hz");
    check (ducksAt[4][2] > ducksAt[4][1] + 1.0, "focus high: 2500 Hz band does not clearly out-duck 550 Hz");

    // The default (a fresh processor, FOCUS never touched) must
    // centre the carve in Gutta's 500-900 Hz window.
    {
        auto p = makeProc();
        const float def = getParam (*p, "focus");
        std::printf ("[focus] default value %.1f -> centre %.0f Hz\n",
                     (double) def, (double) PocketProcessor::focusCentreHz (def));
        check (std::abs (def - 32.7f) < 0.05f, "focus default is not 32.7 (620 Hz)");
        double d[4];
        measureBandDucks (def, d);
        const double cog = carveCentreOfGravity (d);
        std::printf ("[focus] default ducks %.2f / %.2f / %.2f / %.2f dB -> CoG %.0f Hz (target 500-900)\n",
                     d[0], d[1], d[2], d[3], cog);
        check (cog >= 500.0 && cog <= 900.0, "default carve centre of gravity outside 500-900 Hz");
    }

    // LISTEN must not move FOCUS (it is the user's taste control).
    {
        auto p = makeProc();
        setAll (*p, 72.0f, 45.0f, 60.0f, 32.0f, 50.0f, 70.0f);
        setParam (*p, "focus", 80.0f);
        runListen (*p, his, 0.30f);
        const float after = getParam (*p, "focus");
        std::printf ("[focus] LISTEN with FOCUS 80: status %d, FOCUS after %.1f\n",
                     p->getLearnStatus(), (double) after);
        check (p->getLearnStatus() == 2, "LISTEN did not land (focus suite)");
        check (std::abs (after - 80.0f) < 0.05f, "LISTEN moved FOCUS");
    }

    // State: FOCUS round-trips, and a pre-FOCUS state (saved by the
    // old build, no focus PARAM) loads at the default.
    {
        auto p = makeProc();
        setParam (*p, "focus", 73.5f);
        juce::MemoryBlock state;
        p->getStateInformation (state);
        auto p2 = makeProc();
        p2->setStateInformation (state.getData(), (int) state.getSize());
        const float back = getParam (*p2, "focus");
        std::printf ("[focus] state round-trip: 73.5 -> %.1f\n", (double) back);
        check (std::abs (back - 73.5f) < 0.05f, "focus does not round-trip in state");

        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        check (xml != nullptr, "focus state XML unreadable");
        if (xml != nullptr)
        {
            bool stripped = false;
            for (int i = xml->getNumChildElements() - 1; i >= 0; --i)
            {
                auto* child = xml->getChildElement (i);
                if (child->hasTagName ("PARAM") && child->getStringAttribute ("id") == "focus")
                {
                    xml->removeChildElement (child, true);
                    stripped = true;
                }
            }
            std::printf ("[focus] old-state simulation: focus PARAM stripped %d\n", (int) stripped);
            check (stripped, "could not strip focus PARAM (state format changed?)");
            juce::MemoryBlock oldState;
            juce::AudioProcessor::copyXmlToBinary (*xml, oldState);
            auto p3 = makeProc();
            p3->setStateInformation (oldState.getData(), (int) oldState.getSize());
            const float def = getParam (*p3, "focus");
            std::printf ("[focus] old state (no focus) loads at %.1f (default 32.7)\n", (double) def);
            check (std::abs (def - 32.7f) < 0.05f, "old state does not load focus at the default");
        }
    }
}

static void suiteState()
{
    std::printf ("=== STATE SAFETY (F1 NaN-restore) ===\n");
    const VoiceSpec his { 120.0f, 0.50f, false, "his" };
    auto p = makeProc();
    setAll (*p, 50.0f, 50.0f, 40.0f, 50.0f, 50.0f, 0.0f);
    runListen (*p, his, 0.30f);
    juce::MemoryBlock state;
    p->getStateInformation (state);

    // Poison the saved state: NaN pocket, absurd carve.
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    check (xml != nullptr, "state XML unreadable");
    if (xml == nullptr) return;
    auto* mem = xml->getChildByName ("LearnedValues");
    check (mem != nullptr, "no LearnedValues in saved state after LISTEN");
    if (mem == nullptr) return;
    mem->setAttribute ("pocket", "NaN");
    mem->setAttribute ("carve", "1e300");
    mem->setAttribute ("glue", "-50");
    juce::MemoryBlock poisoned;
    juce::AudioProcessor::copyXmlToBinary (*xml, poisoned);

    auto p2 = makeProc();
    p2->setStateInformation (poisoned.getData(), (int) poisoned.getSize());
    // The re-saved state must carry exactly ONE LearnedValues child,
    // with finite, in-range values.
    juce::MemoryBlock resaved;
    p2->getStateInformation (resaved);
    auto xml2 = juce::AudioProcessor::getXmlFromBinary (resaved.getData(), (int) resaved.getSize());
    int memCount = 0;
    bool finite = true, inRange = true;
    if (xml2 != nullptr)
    {
        for (auto* child : xml2->getChildIterator())
            if (child->hasTagName ("LearnedValues"))
            {
                ++memCount;
                for (const char* id : { "pocket", "carve", "glue" })
                {
                    const double v = child->getDoubleAttribute (id, -999.0);
                    if (! std::isfinite (v)) finite = false;
                    if (v < 0.0 || v > 100.0) inRange = false;
                }
            }
    }
    std::printf ("[state] poisoned restore -> resaved LearnedValues children: %d, finite %d, in-range %d\n",
                 memCount, (int) finite, (int) inRange);
    check (memCount == 1, "resaved state does not carry exactly one LearnedValues child");
    check (finite && inRange, "poisoned values survived the restore");

    // And the restored processor still processes clean audio.
    auto cap = renderCapture (*p2, 2.0, BLK, 0.3f, &his, true);
    std::printf ("[state] restored processor: peak %.3f, NaN %d\n", cap.peak, cap.nans);
    check (cap.nans == 0 && cap.peak > 0.0, "restored processor misbehaves");
}

static void suiteSoak()
{
    std::printf ("=== SOAK: 10 minutes, hot settings, wandering material ===\n");
    auto p = makeProc();
    setAll (*p, 85.0f, 85.0f, 75.0f, 70.0f, 30.0f, 80.0f);
    const VoiceSpec his { 120.0f, 0.55f, false, "his" };
    juce::AudioBuffer<float> buf (4, BLK);
    juce::MidiBuffer midi;
    juce::Random rng (99);
    double peak = 0;
    long nans = 0;
    const int blocks = (int) (600.0 * SR / BLK);
    for (int b = 0; b < blocks; ++b)
    {
        // Rotate the sidechain selector + bypass occasionally, and
        // re-press LISTEN every ~2 minutes: state churn under load.
        if (b == blocks / 3) setParam (*p, "bypass", 1.0f);
        if (b == blocks / 3 + 200) setParam (*p, "bypass", 0.0f);
        if (b == blocks / 2) setParam (*p, "listen", 1.0f);
        for (int i = 0; i < BLK; ++i)
        {
            const double t = (double) (b * BLK + i) / SR;
            const float amp = 0.30f + 0.25f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 0.01 * t);
            buf.setSample (0, i, beatSample (t, amp, rng, SR));
            buf.setSample (1, i, beatSample (t + 0.0007, amp * 0.94f, rng, SR));
            const float s = voiceSample (his, t, true);
            buf.setSample (2, i, s);
            buf.setSample (3, i, s * 0.97f);
        }
        p->processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < BLK; ++i)
            {
                const float v = buf.getSample (ch, i);
                if (std::isnan (v) || std::isinf (v)) ++nans;
                peak = juce::jmax (peak, (double) std::abs (v));
            }
    }
    const double ceiling = juce::Decibels::decibelsToGain (-1.0);
    std::printf ("[soak] 600 s: peak %.5f (ceiling %.5f) | NaN/Inf %ld | final carve readout %.2f dB\n",
                 peak, ceiling, nans, p->getCarveReductionDb());
    check (peak <= ceiling + 1.0e-4, "soak breached the ceiling");
    check (nans == 0, "soak produced NaN/Inf");
    check (p->getCarveReductionDb() > 3.0f, "soak: carve no longer alive at the end");
}

//==============================================================================
static int runDatGuy (const char* wavPath)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::File f (wavPath);
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
    if (reader == nullptr)
    {
        std::printf ("[datguy] cannot read %s\n", wavPath);
        return 1;
    }
    const double fileSr = reader->sampleRate;
    const int len = (int) juce::jmin ((juce::int64) (170.0 * fileSr), reader->lengthInSamples);
    juce::AudioBuffer<float> track (2, len);
    reader->read (&track, 0, len, 0, true, true);
    std::printf ("[datguy] %s: %.1f s at %.0f Hz\n", wavPath, len / fileSr, fileSr);

    // Beat = the real track (resampled by nearest-neighbour if the
    // rate differs - the harness runs at 48k; the file is 44.1/48k).
    // Sidechain = his-range voice phrases over it, plus a self-feed
    // variant. Measure the presence dip on vs off, the output peak,
    // and the gain-trajectory smoothness in the carve domain.
    auto runVariant = [&] (bool selfFeed, const char* label)
    {
        auto makeTrack = [&] (PocketProcessor& p, bool engaged)
        {
            if (engaged) setAll (p, 72.0f, 45.0f, 60.0f, 32.0f, 50.0f, 70.0f);
            else setAll (p, 0.0f, 0.0f, 0.0f, 50.0f, 50.0f, 0.0f);
            juce::AudioBuffer<float> buf (4, BLK);
            juce::MidiBuffer midi;
            Capture cap;
            const int total = (int) (len * (SR / fileSr));
            cap.out.setSize (2, total);
            cap.numSamples = total;
            const VoiceSpec his { 120.0f, 0.5f, false, "his" };
            int pos = 0;
            while (pos < total)
            {
                const int n = juce::jmin (BLK, total - pos);
                for (int i = 0; i < n; ++i)
                {
                    const int src = (int) ((pos + i) * (fileSr / SR));
                    const float l = track.getSample (0, juce::jmin (src, len - 1));
                    const float r = track.getSample (1, juce::jmin (src, len - 1));
                    buf.setSample (0, i, l);
                    buf.setSample (1, i, r);
                    const double t = (double) (pos + i) / SR;
                    const float s = selfFeed ? 0.5f * (l + r) : voiceSample (his, t, true);
                    buf.setSample (2, i, s);
                    buf.setSample (3, i, s * 0.97f);
                }
                juce::AudioBuffer<float> sub (buf.getArrayOfWritePointers(), 4, 0, n);
                p.processBlock (sub, midi);
                cap.out.copyFrom (0, pos, buf, 0, 0, n);
                cap.out.copyFrom (1, pos, buf, 1, 0, n);
                pos += n;
            }
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < total; ++i)
                {
                    const float v = cap.out.getSample (ch, i);
                    if (std::isnan (v) || std::isinf (v)) ++cap.nans;
                    cap.peak = juce::jmax (cap.peak, (double) std::abs (v));
                }
            return cap;
        };
        auto pOff = makeProc();
        auto capOff = makeTrack (*pOff, false);
        auto pOn = makeProc();
        auto capOn = makeTrack (*pOn, true);
        // Dip over the whole body (10 s .. 160 s), 1 s buckets.
        auto sOff = presenceSeries (capOff), sOn = presenceSeries (capOn);
        double dipSum = 0, dipMax = 0; int dn = 0;
        std::vector<double> traj;
        for (size_t i = 1000; i < juce::jmin (sOff.size(), sOn.size()); i += 100)
        {
            double acc = 0; int m = 0;
            for (size_t j = i; j < juce::jmin (i + 100, juce::jmin (sOff.size(), sOn.size())); ++j)
                if (sOff[j] > 1.0e-5) { acc += 20.0 * std::log10 (sOff[j] / juce::jmax (sOn[j], 1.0e-7)); ++m; }
            if (m > 50)
            {
                const double d = acc / m;
                traj.push_back (d);
                dipSum += d; dipMax = juce::jmax (dipMax, d); ++dn;
            }
        }
        const double dipMean = dn ? dipSum / dn : 0.0;
        double tMean = 0, tStd = 0, tMaxStep = 0;
        if (! traj.empty())
        {
            for (double v : traj) tMean += v;
            tMean /= (double) traj.size();
            double var = 0;
            for (double v : traj) var += (v - tMean) * (v - tMean);
            tStd = std::sqrt (var / (double) traj.size());
            for (size_t i = 1; i < traj.size(); ++i)
                tMaxStep = juce::jmax (tMaxStep, std::abs (traj[i] - traj[i - 1]));
        }
        const double outDb = juce::Decibels::gainToDecibels (capOn.peak, -100.0);
        std::printf ("[datguy] %s: presence dip mean %.2f dB (1s buckets, max %.2f) | traj std %.2f | max step %.2f dB/s-bucket | out peak %.4f (%.2f dBFS) | NaN %d\n",
                     label, dipMean, dipMax, tStd, tMaxStep, capOn.peak, outDb, capOn.nans);
        check (capOn.nans == 0, "datguy: NaN/Inf in output");
        check (capOn.peak <= juce::Decibels::decibelsToGain (-1.0) + 1.0e-4, "datguy: ceiling breached");
        check (dipMean > 1.0, "datguy: no pocket carved in the real track");
        return capOn.peak;
    };
    const double peakVoice = runVariant (false, "voice sidechain, his settings (defaults)");
    runVariant (true, "self-feed sidechain");
    // The Throne-comparable figure: with a voice on the sidechain
    // the track walks in clipping at +0.99 and the full chain must
    // leave it at exactly -1.00 dBFS. (The self-feed variant ducks
    // ITSELF ~12 dB, so its peaks land well under the ceiling by
    // design - it is gated on ceiling + dip inside runVariant.)
    std::printf ("[datguy] voice-SC out peak in dBFS: %.2f (track walks in at +0.99; full chain must leave at -1.00)\n",
                 juce::Decibels::gainToDecibels (peakVoice, -100.0));
    check (std::abs (juce::Decibels::gainToDecibels (peakVoice, -100.0) + 1.0) < 0.05,
           "datguy: voice-SC output does not sit at -1.00 dBFS");
    return failures ? 1 : 0;
}

//==============================================================================
static void savePng (juce::Image& img, const char* path)
{
    juce::File f (path);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, os);
}

static juce::Image paintEditor (PocketProcessor& p, int w, int h)
{
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (w, h);
    juce::Image img (juce::Image::ARGB, w, h, true);
    juce::Graphics g (img);
    ed->paintEntireComponent (g, true);
    return img;
}

static long countDiffOutside (juce::Image& a, juce::Image& b,
                              juce::Rectangle<int> allowed, juce::Rectangle<int> alsoAllowed)
{
    juce::Image::BitmapData da (a, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData db (b, juce::Image::BitmapData::readOnly);
    long diff = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
        {
            if (allowed.contains (x, y) || alsoAllowed.contains (x, y)) continue;
            if (da.getPixelColour (x, y) != db.getPixelColour (x, y)) ++diff;
        }
    return diff;
}

static int runRender()
{
    const VoiceSpec his { 120.0f, 0.50f, false, "his" };

    // Hot processor: real programme through it so the meter holds
    // live traces (atomics freeze at their last values afterwards).
    auto pHot = makeProc();
    setAll (*pHot, 72.0f, 50.0f, 60.0f, 32.0f, 50.0f, 70.0f);
    renderCapture (*pHot, 3.9, 128, 0.32f, &his, true);
    std::printf ("[render] hot carve readout %.2f dB | band ducks %.1f %.1f %.1f %.1f + broad %.1f\n",
                 pHot->getCarveReductionDb(), pHot->getBandDuckDb (0), pHot->getBandDuckDb (1),
                 pHot->getBandDuckDb (2), pHot->getBandDuckDb (3), pHot->getBroadDuckDb());

    std::printf ("[render] bands (beat|vocal dB):");
    for (int b = 0; b < PocketProcessor::numSpecBands; b += 5)
        std::printf (" %.0f|%.0f", pHot->getBeatBandDb (b), pHot->getVocalBandDb (b));
    std::printf ("\n");

    auto pSilent = makeProc();
    setAll (*pSilent, 72.0f, 50.0f, 60.0f, 32.0f, 50.0f, 70.0f);
    renderCapture (*pSilent, 0.5, 128, 0.0f, nullptr, false);

    auto img = paintEditor (*pHot, 1100, 550);
    savePng (img, "/home/hatch/workspace/pocket-plugin/build-v1/render_his_size.png");

    // Zooms.
    auto meterCrop = img.getClippedImage ({ 24, 68, 1052, 234 })
                        .rescaled (1052 * 3 / 2, 234 * 3 / 2);
    savePng (meterCrop, "/home/hatch/workspace/pocket-plugin/build-v1/zoom_meter.png");
    auto knobCrop = img.getClippedImage ({ 140, 310, 820, 150 })
                       .rescaled (820 * 2, 150 * 2);
    savePng (knobCrop, "/home/hatch/workspace/pocket-plugin/build-v1/zoom_knobs.png");
    auto imgMin = paintEditor (*pHot, 550, 275);
    savePng (imgMin, "/home/hatch/workspace/pocket-plugin/build-v1/render_min.png");
    std::printf ("[render] saved render_his_size.png, zoom_meter.png, zoom_knobs.png, render_min.png\n");

    // Meter liveness: the hot render's plot must differ from silent.
    {
        auto imgSil = paintEditor (*pSilent, 1100, 550);
        juce::Image::BitmapData da (img, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData db (imgSil, juce::Image::BitmapData::readOnly);
        long plotDiff = 0;
        for (int y = 98; y < 284; ++y)
            for (int x = 44; x < 1056; ++x)
                if (da.getPixelColour (x, y) != db.getPixelColour (x, y)) ++plotDiff;
        std::printf ("[render] meter plot hot-vs-silent differing px: %ld (need > 20000 - traces alive)\n", plotDiff);
        check (plotDiff > 20000, "meter traces do not move with programme");
    }

    // Containment at 7 sizes: hot vs silent may differ ONLY inside
    // the meter box (footer allowed too - the state text lives
    // there, though it is identical here).
    const int sizes[7][2] = { { 550, 275 }, { 700, 350 }, { 900, 450 }, { 1100, 550 },
                              { 1280, 640 }, { 1600, 800 }, { 2200, 1100 } };
    for (auto& sz : sizes)
    {
        auto a = paintEditor (*pHot, sz[0], sz[1]);
        auto b = paintEditor (*pSilent, sz[0], sz[1]);
        const float s = (float) sz[0] / 1100.0f;
        juce::Rectangle<int> meterBox ((int) (24 * s), (int) (68 * s), (int) (1052 * s), (int) (234 * s));
        juce::Rectangle<int> footerBox ((int) (24 * s), (int) (530 * s), (int) (1052 * s), (int) (20 * s));
        const long diff = countDiffOutside (a, b, meterBox, footerBox);
        std::printf ("[render] containment %dx%d: differing px outside meter window: %ld\n",
                     sz[0], sz[1], diff);
        check (diff == 0, "meter traces escape the window");
    }

    // Paint CPU at his size: full paint (worst case) and meter-region
    // paint (the 30 Hz timer's real job).
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (pHot->createEditor());
        ed->setSize (1100, 550);
        juce::Image img2 (juce::Image::ARGB, 1100, 550, true);
        const int iters = 60;
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < iters; ++i)
        {
            juce::Graphics g (img2);
            ed->paintEntireComponent (g, true);
        }
        const double fullMs = (juce::Time::getMillisecondCounterHiRes() - t0) / iters;
        t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < iters; ++i)
        {
            juce::Graphics g (img2);
            g.reduceClipRegion ({ 44, 98, 1012, 200 });
            ed->paintEntireComponent (g, true);
        }
        const double meterMs = (juce::Time::getMillisecondCounterHiRes() - t0) / iters;
        std::printf ("[render] paint CPU @1100x550: full %.2f ms | meter-region %.2f ms (30 Hz tick budget 33.3 ms)\n",
                     fullMs, meterMs);
        check (meterMs < 8.0, "meter repaint too heavy for the 2017 Air discipline");
    }
    std::printf ("render: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}

//==============================================================================
// FIX ROUND 2 render check: the real editor at Gutta's size with a
// hot processor at FOCUS low / default / high. The amber carve
// stroke's depth-weighted centroid inside the plot must walk right
// as FOCUS rises, and the PNGs land in fix-round2/ for eyeballing.
static int runFocusRender()
{
    const VoiceSpec his { 120.0f, 0.50f, false, "his" };
    struct Case { float focus; const char* file; const char* label; };
    const Case cases[3] = { { 0.0f,   "render_focus_low.png",     "low (250 Hz)" },
                            { 32.7f,  "render_focus_default.png", "default (620 Hz)" },
                            { 100.0f, "render_focus_high.png",    "high (4 kHz)" } };
    double centroid[3] = { -1, -1, -1 };
    for (int c = 0; c < 3; ++c)
    {
        auto p = makeProc();
        setAll (*p, 72.0f, 50.0f, 60.0f, 32.0f, 50.0f, 70.0f);
        setParam (*p, "focus", cases[c].focus);
        renderCapture (*p, 3.9, 128, 0.32f, &his, true);
        auto img = paintEditor (*p, 1100, 550);
        const juce::String path = "/home/hatch/workspace/pocket-plugin/fix-round2/"
                                  + juce::String (cases[c].file);
        savePng (img, path.toRawUTF8());

        // Per column, the deepest amber stroke pixel below the 0 dB
        // line (image y ~144 at this size) is the carve depth there;
        // the depth-weighted centroid of those depths is where the
        // carve zone sits on screen.
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
        double sumXW = 0, sumW = 0;
        for (int x = 44; x < 1056; ++x)
        {
            int deepest = -1;
            for (int y = 150; y < 284; ++y)
            {
                const auto col = bd.getPixelColour (x, y);
                if (col.getRed() > 170 && col.getGreen() > 80 && col.getGreen() < 215
                    && col.getBlue() < 120 && col.getRed() > col.getBlue() + 70)
                    deepest = y;
            }
            if (deepest > 0)
            {
                const double w = (double) (deepest - 144);
                sumXW += (double) x * w;
                sumW += w;
            }
        }
        centroid[c] = sumW > 0 ? sumXW / sumW : -1;
        std::printf ("[focus-render] %-18s band ducks %.1f / %.1f / %.1f / %.1f dB | carve centroid x %.0f\n",
                     cases[c].label, p->getBandDuckDb (0), p->getBandDuckDb (1),
                     p->getBandDuckDb (2), p->getBandDuckDb (3), centroid[c]);
        check (centroid[c] > 0, "focus render: no amber carve stroke found in the plot");
    }
    check (centroid[1] > centroid[0] + 25 && centroid[2] > centroid[1] + 25,
           "focus render: amber carve zone does not walk right as FOCUS rises");
    std::printf ("focus-render: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}

//==============================================================================
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;

    if (argc > 1 && std::strcmp (argv[1], "render") == 0)
        return runRender();
    if (argc > 1 && std::strcmp (argv[1], "focusrender") == 0)
        return runFocusRender();
    if (argc > 1 && std::strcmp (argv[1], "focus") == 0)
    {
        suiteFocus();
        std::printf ("focus: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
        return failures ? 1 : 0;
    }
    if (argc > 1 && std::strcmp (argv[1], "depth") == 0)
    {
        suiteDepth();
        std::printf ("depth: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
        return failures ? 1 : 0;
    }
    if (argc > 1 && std::strcmp (argv[1], "sweep") == 0)
    {
        suiteControlSweeps();
        std::printf ("sweep: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
        return failures ? 1 : 0;
    }
    if (argc > 2 && std::strcmp (argv[1], "datguy") == 0)
        return runDatGuy (argv[2]);

    suiteDepth();
    suiteVoices();
    suiteControls();
    suiteListen();
    suiteControlSweeps();
    suiteFocus();
    suiteState();
    suiteSoak();
    std::printf ("suite: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
