// Headless verification harness for GUTTA FIT.
// Instantiates FitProcessor with a real sidechain bus layout and
// renders REAL audio through processBlock: a beat on the main bus,
// a vocal on the sidechain. Measures the LEARN carve on synthetic
// spectra with known answers, FIT scaling, every control through
// the APVTS route, presets, A-B, LEARN's refusal to fit what it
// cannot hear, no-stacking, NaN state safety, bypass / flat
// bit-identity, the sample-rate / block-size / channel matrix, the
// editor renders - and the headline test Gutta ordered: a real
// 2-track master + a real vocal take, dropped in dry vs dropped in
// through FIT, with the masking measured both ways.
// Modes: (no arg) full suite | "render" editor snapshots only |
// "dropin" the real-world drop-in test only | "edgeprobe"
// learned-state editor renders | "gauntlet" the fix-round-3
// gauntlet only (restored state, pixel occlusion, 2nd real voice)
// | "round4" the fix-round-4 quick-fix-law proof only.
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
    std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok) ++failures;
}

//==============================================================================
// Harness biquad (RBJ) - used for cluster generation and for the
// INDEPENDENT band measurement of rendered output.
struct HBiquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    void bandpass (double sr, double fc, double Q)
    {
        const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
        const double cw = std::cos (w0), sw = std::sin (w0);
        const double alpha = sw / (2.0 * Q);
        const double a0 = 1.0 + alpha;
        b0 = alpha / a0; b1 = 0.0; b2 = -alpha / a0;
        a1 = -2.0 * cw / a0; a2 = (1.0 - alpha) / a0;
    }
    float process (float x) noexcept
    {
        const float y = (float) (b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2);
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
};

static const double anaCentre[4] = { 90.0, 400.0, 2800.0, 10000.0 };
static const double anaQ[4] = { 1.4, 1.4, 1.4, 1.4 };
static const char* bandLabel[4] = { "LOW", "LOWMID", "PRESENCE", "AIR" };

//==============================================================================
static std::unique_ptr<FitProcessor> makeProc (double sr = SR, int blk = BLK,
                                               int mainCh = 2, int scCh = 2)
{
    auto p = std::make_unique<FitProcessor>();
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (mainCh == 1 ? juce::AudioChannelSet::mono()
                                       : juce::AudioChannelSet::stereo());
    if (scCh == 2)      layout.inputBuses.add (juce::AudioChannelSet::stereo());
    else if (scCh == 1) layout.inputBuses.add (juce::AudioChannelSet::mono());
    else                layout.inputBuses.add (juce::AudioChannelSet::disabled());
    layout.outputBuses.add (mainCh == 1 ? juce::AudioChannelSet::mono()
                                        : juce::AudioChannelSet::stereo());
    if (! p->setBusesLayout (layout))
        std::printf ("  !! setBusesLayout rejected (main %d, sc %d)\n", mainCh, scCh);
    // Hosts set the rate/details before prepareToPlay; the editor
    // reads getSampleRate() for its curve maths, so emulate it.
    p->setRateAndBufferSizeDetails (sr, blk);
    p->prepareToPlay (sr, blk);
    return p;
}

static void setParam (FitProcessor& p, const char* id, float value)
{
    if (auto* param = p.getValueTreeState().getParameter (id))
        param->setValueNotifyingHost (param->convertTo0to1 (value));
}
static float getParam (FitProcessor& p, const char* id)
{
    return p.getValueTreeState().getRawParameterValue (id)->load();
}
static void setBool (FitProcessor& p, const char* id, bool on)
{
    if (auto* param = p.getValueTreeState().getParameter (id))
        param->setValueNotifyingHost (on ? 1.0f : 0.0f);
}

//==============================================================================
// Sources. A cluster is white noise through a bandpass at a centre
// frequency, scaled to an exact RMS - a synthetic signal with a
// KNOWN spectrum, so LEARN's answer can be checked against maths.
static juce::AudioBuffer<float> makeCluster (double sr, double seconds, double fc,
                                             double Q, double rmsDb, int seed,
                                             int channels = 2)
{
    const int n = (int) (sr * seconds);
    juce::AudioBuffer<float> buf (channels, n);
    for (int ch = 0; ch < channels; ++ch)
    {
        juce::Random rng (seed + ch * 7919);
        HBiquad bp; bp.bandpass (sr, fc, Q);
        double sum = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const float y = bp.process (rng.nextFloat() * 2.0f - 1.0f);
            buf.setSample (ch, i, y);
            sum += (double) y * (double) y;
        }
        const double rms = std::sqrt (sum / (double) n);
        const float gain = (float) (juce::Decibels::decibelsToGain (rmsDb) / juce::jmax (1.0e-9, rms));
        buf.applyGain (ch, 0, n, gain);
    }
    return buf;
}

// A truly narrowband source: three close sines. Unlike a
// bandpassed-noise cluster (whose own skirts put real energy
// -14 dB into the neighbouring analysis bands), a sine cluster
// is genuinely ABSENT from the other bands - the only neighbour
// reading is the analysis filters' own skirt leakage, which is
// the plugin's measurement floor, not the source's energy.
static juce::AudioBuffer<float> makeSineCluster (double sr, double seconds, double fc,
                                                 double rmsDb, int channels = 2)
{
    const int n = (int) (sr * seconds);
    juce::AudioBuffer<float> buf (channels, n);
    const double freqs[3] = { fc * 0.96, fc, fc * 1.04 };
    const double gains[3] = { 0.8, 1.0, 0.8 };
    double norm = 0.0;
    for (int k = 0; k < 3; ++k) norm += gains[k] * gains[k] * 0.5;
    const double amp = juce::Decibels::decibelsToGain (rmsDb) / std::sqrt (norm);
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < n; ++i)
        {
            double x = 0.0;
            for (int k = 0; k < 3; ++k)
                x += gains[k] * std::sin (2.0 * juce::MathConstants<double>::pi
                                          * freqs[k] * (double) i / sr + 0.7 * k);
            buf.setSample (ch, i, (float) (amp * x));
        }
    return buf;
}

static juce::AudioBuffer<float> mixSources (const std::vector<juce::AudioBuffer<float>>& parts)
{
    int ch = 0, n = 0;
    for (auto& p : parts) { ch = juce::jmax (ch, p.getNumChannels()); n = juce::jmax (n, p.getNumSamples()); }
    juce::AudioBuffer<float> out (ch, n);
    out.clear();
    for (auto& p : parts)
        for (int c = 0; c < p.getNumChannels(); ++c)
            out.addFrom (c, 0, p, c, 0, p.getNumSamples());
    return out;
}

// The standard synthetic beat: energy in all four bands, strongest
// in LOW MID and PRESENCE (where a vocal also lives).
static juce::AudioBuffer<float> makeSynthBeat (double sr, double seconds = 8.0)
{
    return mixSources ({
        makeCluster (sr, seconds, 90.0, 0.7, -22.0, 101),
        makeCluster (sr, seconds, 400.0, 0.8, -18.0, 202),
        makeCluster (sr, seconds, 2800.0, 0.7, -18.0, 303),
        makeCluster (sr, seconds, 10000.0, 0.7, -22.0, 404) });
}

static juce::AudioBuffer<float> silentSource (double sr, double seconds, int channels = 2)
{
    juce::AudioBuffer<float> buf (channels, (int) (sr * seconds));
    buf.clear();
    return buf;
}

//==============================================================================
// Render beat (main) + vocal (sidechain) through the processor,
// looping both sources. Captures the main output if asked.
struct DualRender
{
    juce::AudioBuffer<float> out; // main output (captured if requested)
    int nonFinite = 0;
};

static DualRender renderDual (FitProcessor& p, const juce::AudioBuffer<float>& beat,
                              const juce::AudioBuffer<float>& vocal,
                              double seconds, double sr, int blk,
                              bool capture = true)
{
    const int mainCh = p.getMainBusNumInputChannels();
    const int scCh = p.getTotalNumInputChannels() - mainCh;
    const int totalCh = juce::jmax (p.getTotalNumInputChannels(), mainCh);
    const int total = (int) (sr * seconds);
    DualRender r;
    if (capture) r.out.setSize (mainCh, total);
    juce::AudioBuffer<float> buf (totalCh, blk);
    juce::MidiBuffer midi;
    int pos = 0;
    while (pos < total)
    {
        const int len = juce::jmin (blk, total - pos);
        buf.clear();
        for (int i = 0; i < len; ++i)
        {
            const int bp = (pos + i) % juce::jmax (1, beat.getNumSamples());
            for (int ch = 0; ch < mainCh; ++ch)
                buf.setSample (ch, i, beat.getSample (juce::jmin (ch, beat.getNumChannels() - 1), bp));
            if (scCh > 0 && vocal.getNumSamples() > 0)
            {
                const int vp = (pos + i) % vocal.getNumSamples();
                for (int ch = 0; ch < scCh; ++ch)
                    buf.setSample (mainCh + ch, i,
                                   vocal.getSample (juce::jmin (ch, vocal.getNumChannels() - 1), vp));
            }
        }
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), totalCh, 0, len);
        p.processBlock (view, midi);
        for (int ch = 0; ch < mainCh; ++ch)
            for (int i = 0; i < len; ++i)
            {
                const float v = buf.getSample (ch, i);
                if (! std::isfinite (v)) ++r.nonFinite;
                if (capture) r.out.setSample (ch, pos + i, v);
            }
        pos += len;
    }
    return r;
}

//==============================================================================
// Measurement: band energy and broadband level of a captured buffer
// over a window, with the harness's own independent filter bank.
static double bandDbOf (const juce::AudioBuffer<float>& buf, int band,
                        double fromSec, double toSec, double sr)
{
    const int from = (int) (fromSec * sr);
    const int to = juce::jmin (buf.getNumSamples(), (int) (toSec * sr));
    if (to <= from) return -120.0;
    double sum = 0.0; long count = 0;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
    {
        // One wide section: the result meter measures the region
        // the EQ bell actually works on, independently of the
        // plugin's own analysis implementation.
        HBiquad bp; bp.bandpass (sr, anaCentre[band], anaQ[band]);
        // Warm the filter on the lead-in so the window is steady.
        for (int i = juce::jmax (0, from - (int) (0.25 * sr)); i < from; ++i)
            bp.process (buf.getSample (ch, i));
        for (int i = from; i < to; ++i)
        {
            const float y = bp.process (buf.getSample (ch, i));
            sum += (double) y * (double) y;
            ++count;
        }
    }
    return 10.0 * std::log10 (juce::jmax (1.0e-12, sum / (double) count));
}

static double broadDbOf (const juce::AudioBuffer<float>& buf,
                         double fromSec, double toSec, double sr)
{
    const int from = (int) (fromSec * sr);
    const int to = juce::jmin (buf.getNumSamples(), (int) (toSec * sr));
    if (to <= from) return -120.0;
    double sum = 0.0; long count = 0;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        for (int i = from; i < to; ++i)
        {
            const float v = buf.getSample (ch, i);
            sum += (double) v * (double) v;
            ++count;
        }
    return 10.0 * std::log10 (juce::jmax (1.0e-12, sum / (double) count));
}

static double peakDbOf (const juce::AudioBuffer<float>& buf)
{
    float peak = 0.0f;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        peak = juce::jmax (peak, buf.getMagnitude (ch, 0, buf.getNumSamples()));
    return peak > 0.0f ? juce::Decibels::gainToDecibels (peak) : -120.0;
}

static int countNonFinite (const juce::AudioBuffer<float>& buf)
{
    int n = 0;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        for (int i = 0; i < buf.getNumSamples(); ++i)
            if (! std::isfinite (buf.getSample (ch, i))) ++n;
    return n;
}

static bool buffersIdentical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
        return false;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        if (std::memcmp (a.getReadPointer (ch), b.getReadPointer (ch),
                         (size_t) a.getNumSamples() * sizeof (float)) != 0)
            return false;
    return true;
}

static juce::AudioBuffer<float> windowOf (const juce::AudioBuffer<float>& in,
                                          double fromSec, double toSec, double sr)
{
    const int from = (int) (fromSec * sr);
    const int len = juce::jmin (in.getNumSamples() - from, (int) ((toSec - fromSec) * sr));
    juce::AudioBuffer<float> out (in.getNumChannels(), juce::jmax (0, len));
    for (int ch = 0; ch < in.getNumChannels(); ++ch)
        out.copyFrom (ch, 0, in, ch, from, out.getNumSamples());
    return out;
}

//==============================================================================
static bool loadWav (const juce::String& path, juce::AudioBuffer<float>& out, double& srOut)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::File f (path);
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
    if (reader == nullptr) return false;
    srOut = reader->sampleRate;
    out.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
    reader->read (&out, 0, (int) reader->lengthInSamples, 0, true, true);
    return true;
}

// Windowed-sinc resampler (Kaiser beta 7, +-16 input taps) - used to
// bring the 16 kHz voice takes up to the 48 kHz session rate.
static juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in,
                                          double srIn, double srOut)
{
    const double ratio = srOut / srIn;
    const int outLen = (int) ((double) in.getNumSamples() * ratio);
    juce::AudioBuffer<float> out (in.getNumChannels(), outLen);
    const double beta = 7.0;
    auto i0 = [] (double x)
    {
        double sum = 1.0, term = 1.0;
        const double x2 = x * x * 0.25;
        for (int k = 1; k < 24; ++k)
        {
            term *= x2 / ((double) k * (double) k);
            sum += term;
            if (term < 1e-12 * sum) break;
        }
        return sum;
    };
    const double i0b = i0 (beta);
    for (int ch = 0; ch < in.getNumChannels(); ++ch)
        for (int i = 0; i < outLen; ++i)
        {
            const double pos = (double) i / ratio;
            const int base = (int) std::floor (pos);
            double acc = 0.0, wsum = 0.0;
            for (int k = -16; k <= 16; ++k)
            {
                const int idx = base + k;
                if (idx < 0 || idx >= in.getNumSamples()) continue;
                const double d = pos - (double) idx;
                const double sinc = std::abs (d) < 1e-9 ? 1.0
                    : std::sin (juce::MathConstants<double>::pi * d)
                        / (juce::MathConstants<double>::pi * d);
                const double u = d / 16.0;
                const double win = std::abs (u) < 1.0
                    ? i0 (beta * std::sqrt (1.0 - u * u)) / i0b : 0.0;
                const double cutoff = ratio >= 1.0 ? 1.0 : ratio; // anti-alias on downsample
                const double w = sinc * win * cutoff;
                acc += (double) in.getSample (ch, idx) * w;
                wsum += w;
            }
            out.setSample (ch, i, (float) (wsum > 1e-9 ? acc : 0.0));
        }
    return out;
}

//==============================================================================
// Press LEARN and run programme long enough for the listen (~3 s),
// the glide (~0.5 s) and a settle. Returns the render.
static DualRender pressLearn (FitProcessor& p, const juce::AudioBuffer<float>& beat,
                              const juce::AudioBuffer<float>& vocal,
                              double seconds = 6.0, double sr = SR, int blk = BLK)
{
    setBool (p, "learn", true);
    auto r = renderDual (p, beat, vocal, seconds, sr, blk);
    setBool (p, "learn", false);
    return r;
}

static void readFit (FitProcessor& p, float out[5])
{
    out[0] = getParam (p, "low"); out[1] = getParam (p, "lowmid");
    out[2] = getParam (p, "presence"); out[3] = getParam (p, "air");
    out[4] = getParam (p, "trim");
}

//==============================================================================
static void testCarve()
{
    std::printf ("=== 1. THE CARVE (synthetic, known spectra) ===\n");
    auto beat = makeSynthBeat (SR, 8.0);
    auto sil = silentSource (SR, 8.0);

    // Case A: the vocal lives in PRESENCE (2800 Hz cluster, -20 dB).
    {
        // A genuinely narrowband vocal (three close sines): it
        // lives in ONE band and is truly absent from the others.
        // (Runs 1-2 used the wide Q 0.7 noise cluster here and
        // LEARN carved wide - correctly: that source occupies
        // every band. Run 3's Q 5 cluster still put real energy
        // -14 dB into neighbour bands through its own skirts.
        // The premise of this test needs a source whose absence
        // is a fact, not an approximation.)
        auto vocal = makeSineCluster (SR, 8.0, 2800.0, -20.0, 1);
        auto p = makeProc();
        pressLearn (*p, beat, vocal);
        check (p->getLearnStatus() == 2, "presence case: LEARN applied");
        float g[5]; readFit (*p, g);
        std::printf ("  [learn] presence vocal -> low %.1f, lowmid %.1f, presence %.1f, air %.1f, trim %.1f\n",
                     g[0], g[1], g[2], g[3], g[4]);
        check (g[2] <= -2.5f, "presence band cut hard (vocal's home)");
        check (g[1] >= -0.6f && g[0] >= -0.6f && g[3] >= -0.6f,
               "bands where the vocal is absent are NOT cut");

        // Measure the carve itself (band gains only, trim zeroed so
        // the broadband trim cannot masquerade as a band cut). The
        // learned FIT goes across too (fix round 2): the params are
        // compensated for it, so the pair reproduces the effective
        // carve exactly.
        auto q = makeProc();
        setParam (*q, "low", g[0]); setParam (*q, "lowmid", g[1]);
        setParam (*q, "presence", g[2]); setParam (*q, "air", g[3]);
        setParam (*q, "fit", getParam (*p, "fit"));
        auto wet = renderDual (*q, beat, sil, 4.0, SR, BLK).out;
        auto dryP = makeProc();
        setBool (*dryP, "bypass", true);
        auto dry = renderDual (*dryP, beat, sil, 4.0, SR, BLK).out;
        const double dPres = bandDbOf (wet, 2, 1.0, 4.0, SR) - bandDbOf (dry, 2, 1.0, 4.0, SR);
        const double dLowMid = bandDbOf (wet, 1, 1.0, 4.0, SR) - bandDbOf (dry, 1, 1.0, 4.0, SR);
        std::printf ("  [carve] measured: presence %.2f dB, lowmid %.2f dB\n", dPres, dLowMid);
        // The applied cut is verified at the knob above (<= -2.5).
        // The independent meter reads ~0.7x of a Q 0.9 bell's
        // centre depth on a wideband source (its own band is
        // narrower than the bell's working region) - consistent
        // across every run (e.g. applied -3.6 -> measured -2.54,
        // applied -2.7 -> measured -1.92). -1.8 is the honest
        // "the carve is real in the audio" line for this meter.
        check (dPres <= -1.8, "measured presence energy drops after LEARN");
        check (dLowMid >= -0.5, "measured lowmid energy NOT cut (vocal absent there)");
    }

    // Case B: the vocal lives in LOW MID (400 Hz cluster, -20 dB).
    {
        auto vocal = makeSineCluster (SR, 8.0, 400.0, -20.0, 1);
        auto p = makeProc();
        pressLearn (*p, beat, vocal);
        check (p->getLearnStatus() == 2, "lowmid case: LEARN applied");
        float g[5]; readFit (*p, g);
        std::printf ("  [learn] lowmid vocal -> low %.1f, lowmid %.1f, presence %.1f, air %.1f, trim %.1f\n",
                     g[0], g[1], g[2], g[3], g[4]);
        check (g[1] <= -2.5f, "lowmid band cut hard (vocal's home)");
        check (g[2] >= -0.6f, "presence NOT cut (vocal absent there)");

        auto q = makeProc();
        setParam (*q, "low", g[0]); setParam (*q, "lowmid", g[1]);
        setParam (*q, "presence", g[2]); setParam (*q, "air", g[3]);
        setParam (*q, "fit", getParam (*p, "fit"));
        auto wet = renderDual (*q, beat, sil, 4.0, SR, BLK).out;
        auto dryP = makeProc();
        setBool (*dryP, "bypass", true);
        auto dry = renderDual (*dryP, beat, sil, 4.0, SR, BLK).out;
        const double dLowMid = bandDbOf (wet, 1, 1.0, 4.0, SR) - bandDbOf (dry, 1, 1.0, 4.0, SR);
        const double dPres = bandDbOf (wet, 2, 1.0, 4.0, SR) - bandDbOf (dry, 2, 1.0, 4.0, SR);
        std::printf ("  [carve] measured: lowmid %.2f dB, presence %.2f dB\n", dLowMid, dPres);
        check (dLowMid <= -1.8, "measured lowmid energy drops after LEARN");
        check (dPres >= -0.5, "measured presence energy NOT cut (vocal absent there)");
    }
}

//==============================================================================
static void testFitScaling()
{
    std::printf ("=== 2. FIT KNOB SCALES THE CARVE ===\n");
    auto beat = makeSynthBeat (SR, 8.0);
    auto sil = silentSource (SR, 8.0);
    double prev = 1.0e9;
    bool mono = true;
    for (float fit : { 0.0f, 25.0f, 50.0f, 75.0f, 100.0f })
    {
        auto p = makeProc();
        setParam (*p, "presence", -6.0f);
        setParam (*p, "trim", -4.0f);
        setParam (*p, "fit", fit);
        auto r = renderDual (*p, beat, sil, 4.0, SR, BLK);
        if (fit == 0.0f)
        {
            auto dryWin = windowOf (beat, 0.0, 4.0, SR);
            check (buffersIdentical (r.out, dryWin), "FIT 0 = bit-transparent (flat, no latency)");
        }
        const double e = bandDbOf (r.out, 2, 1.0, 4.0, SR);
        std::printf ("  [fit] %5.1f%% -> presence band %.2f dB\n", fit, e);
        if (e > prev + 0.05) mono = false;
        prev = e;
    }
    check (mono, "presence energy falls monotonically as FIT rises");
    auto p = makeProc();
    setParam (*p, "presence", -6.0f); setParam (*p, "trim", -4.0f); setParam (*p, "fit", 100.0f);
    auto r = renderDual (*p, beat, sil, 4.0, SR, BLK);
    auto dryP = makeProc(); setBool (*dryP, "bypass", true);
    auto dry = renderDual (*dryP, beat, sil, 4.0, SR, BLK).out;
    const double full = bandDbOf (r.out, 2, 1.0, 4.0, SR) - bandDbOf (dry, 2, 1.0, 4.0, SR);
    std::printf ("  [fit] full-depth presence delta %.2f dB\n", full);
    check (full <= -4.0, "FIT 100 = full depth");
}

//==============================================================================
static void testControls()
{
    std::printf ("=== 3. EVERY CONTROL (APVTS route) ===\n");
    auto sil = silentSource (SR, 8.0);
    const char* ids[4] = { "low", "lowmid", "presence", "air" };
    for (int band = 0; band < 4; ++band)
    {
        auto src = makeCluster (SR, 8.0, anaCentre[band], anaQ[band], -16.0, 500 + band);
        auto flat = makeProc();
        auto rFlat = renderDual (*flat, src, sil, 3.0, SR, BLK).out;
        auto up = makeProc();
        setParam (*up, ids[band], 8.0f);
        auto rUp = renderDual (*up, src, sil, 3.0, SR, BLK).out;
        auto dn = makeProc();
        setParam (*dn, ids[band], -8.0f);
        auto rDn = renderDual (*dn, src, sil, 3.0, SR, BLK).out;
        const double eFlat = bandDbOf (rFlat, band, 1.0, 3.0, SR);
        const double eUp = bandDbOf (rUp, band, 1.0, 3.0, SR);
        const double eDn = bandDbOf (rDn, band, 1.0, 3.0, SR);
        std::printf ("  [knob] %s: flat %.2f, +8 -> %.2f, -8 -> %.2f\n",
                     bandLabel[band], eFlat, eUp, eDn);
        check (eUp >= eFlat + 2.0 && eDn <= eFlat - 2.0,
               (juce::String (bandLabel[band]) + " knob moves its band both ways").toRawUTF8());
    }
    // TRIM moves the whole level.
    {
        auto beat = makeSynthBeat (SR, 8.0);
        auto p = makeProc();
        setParam (*p, "trim", 6.0f);
        auto r = renderDual (*p, beat, sil, 3.0, SR, BLK).out;
        const double d = broadDbOf (r, 1.0, 3.0, SR) - broadDbOf (beat, 1.0, 3.0, SR);
        std::printf ("  [knob] TRIM +6 -> broadband %.2f dB\n", d);
        check (std::abs (d - 6.0) < 0.4, "TRIM knob moves the level by its value");
    }
    // Presets render clean and change the sound.
    {
        auto beat = makeSynthBeat (SR, 8.0);
        auto flatP = makeProc();
        auto rFlat = renderDual (*flatP, beat, sil, 3.0, SR, BLK).out;
        for (int i = 0; i < FitProcessor::numPresets; ++i)
        {
            auto p = makeProc();
            p->applyPreset (i);
            auto r = renderDual (*p, beat, sil, 3.0, SR, BLK);
            double maxDelta = 0.0;
            for (int band = 0; band < 4; ++band)
                maxDelta = juce::jmax (maxDelta, std::abs (
                    bandDbOf (r.out, band, 1.0, 3.0, SR) - bandDbOf (rFlat, band, 1.0, 3.0, SR)));
            std::printf ("  [preset] %s: max band delta %.2f dB, nonfinite %d\n",
                         FitProcessor::presetName (i), maxDelta, r.nonFinite);
            check (r.nonFinite == 0 && maxDelta > 0.3,
                   (juce::String ("preset ") + FitProcessor::presetName (i) + " renders clean and changes the sound").toRawUTF8());
        }
    }
    // A-B round trip returns to A: same params, same sound.
    {
        auto beat = makeSynthBeat (SR, 8.0);
        auto p = makeProc();
        setParam (*p, "low", -3.0f); setParam (*p, "presence", -4.0f);
        setParam (*p, "fit", 80.0f); setParam (*p, "trim", -1.0f);
        renderDual (*p, beat, sil, 1.5, SR, BLK, false); // settle
        auto capA = renderDual (*p, beat, sil, 2.0, SR, BLK).out;
        p->toggleAB(); // to B (seeded = A: no learn yet)
        setParam (*p, "presence", 4.0f); // mess with B
        p->toggleAB(); // back to A
        const bool paramsBack = std::abs (getParam (*p, "low") - -3.0f) < 0.11f
                             && std::abs (getParam (*p, "presence") - -4.0f) < 0.11f
                             && std::abs (getParam (*p, "fit") - 80.0f) < 0.11f
                             && std::abs (getParam (*p, "trim") - -1.0f) < 0.11f;
        check (paramsBack, "A-B round trip restores A's parameters");
        renderDual (*p, beat, sil, 1.5, SR, BLK, false); // settle states
        auto capA2 = renderDual (*p, beat, sil, 2.0, SR, BLK).out;
        double maxDiff = 0.0;
        for (int ch = 0; ch < capA.getNumChannels(); ++ch)
            for (int i = 0; i < capA.getNumSamples(); ++i)
                maxDiff = juce::jmax (maxDiff, (double) std::abs (capA.getSample (ch, i) - capA2.getSample (ch, i)));
        std::printf ("  [ab] max sample diff after round trip %.6f\n", maxDiff);
        check (maxDiff < 2.0e-3, "A-B round trip reproduces A's sound");
    }
}

//==============================================================================
static void testLearnRefusals()
{
    std::printf ("=== 4. LEARN REFUSES WHAT IT CANNOT HEAR ===\n");
    auto beat = makeSynthBeat (SR, 12.0);
    auto sil = silentSource (SR, 12.0);
    auto vocal = makeCluster (SR, 12.0, 2800.0, 0.7, -20.0, 909, 1);

    // No vocal on the sidechain.
    {
        auto p = makeProc();
        setBool (*p, "learn", true);
        renderDual (*p, beat, sil, 11.0, SR, BLK, false);
        std::printf ("  [refuse] silent sidechain: status %d, reason %d\n",
                     p->getLearnStatus(), p->getLearnAbortReason());
        check (p->getLearnStatus() == 3 && p->getLearnAbortReason() == 1,
               "no vocal -> LEARN aborts, says NO VOCAL");
        float g[5]; readFit (*p, g);
        check (g[0] == 0.0f && g[1] == 0.0f && g[2] == 0.0f && g[3] == 0.0f && g[4] == 0.0f,
               "no vocal -> nothing applied");
    }
    // Sidechain bus not even routed (disabled).
    {
        auto p = makeProc (SR, BLK, 2, 0);
        setBool (*p, "learn", true);
        renderDual (*p, beat, sil, 11.0, SR, BLK, false);
        check (p->getLearnStatus() == 3 && p->getLearnAbortReason() == 1,
               "sidechain unrouted -> LEARN aborts, says NO VOCAL");
    }
    // Vocal present but the beat is silent.
    {
        auto p = makeProc();
        setBool (*p, "learn", true);
        renderDual (*p, sil, vocal, 11.0, SR, BLK, false);
        std::printf ("  [refuse] silent beat: status %d, reason %d\n",
                     p->getLearnStatus(), p->getLearnAbortReason());
        check (p->getLearnStatus() == 3 && p->getLearnAbortReason() == 2,
               "no beat -> LEARN aborts, says NO BEAT");
        float g[5]; readFit (*p, g);
        check (g[2] == 0.0f && g[4] == 0.0f, "no beat -> nothing applied");
    }
}

//==============================================================================
static void testLearnRepeat()
{
    std::printf ("=== 5. LEARN NEVER STACKS + STILLNESS ===\n");
    auto beat = makeSynthBeat (SR, 8.0);
    auto vocal = makeCluster (SR, 8.0, 2800.0, 0.7, -20.0, 909, 1);
    auto p = makeProc();
    float first[5] {};
    for (int press = 0; press < 3; ++press)
    {
        pressLearn (*p, beat, vocal);
        float g[5]; readFit (*p, g);
        if (press == 0) for (int i = 0; i < 5; ++i) first[i] = g[i];
        std::printf ("  [learn] press %d: presence %.2f, trim %.2f\n", press + 1, g[2], g[4]);
        if (press > 0)
        {
            bool same = true;
            for (int i = 0; i < 5; ++i)
                if (std::abs (g[i] - first[i]) > 0.15f) same = false;
            check (same, "repeat press lands in the same place (no stacking)");
        }
        // The cap window lives in EFFECTIVE space (fix round 2):
        // the parameter is compensated for the learned FIT.
        const float effPres = g[2] * getParam (*p, "fit") * 0.01f;
        check (effPres >= -6.06f && effPres <= 0.06f, "landing stays inside the baseline cap window (effective)");
    }
    // Stillness: no press, no movement, ever.
    auto q = makeProc();
    renderDual (*q, beat, vocal, 10.0, SR, BLK, false);
    float g[5]; readFit (*q, g);
    check (g[0] == 0.0f && g[1] == 0.0f && g[2] == 0.0f && g[3] == 0.0f && g[4] == 0.0f,
           "no LEARN press -> knobs never move on their own");
}

//==============================================================================
static void testStateSafety()
{
    std::printf ("=== 6. STATE SAFETY (NaN restore) ===\n");
    auto p = makeProc();
    setParam (*p, "presence", -4.0f);
    juce::MemoryBlock state;
    p->getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    check (xml != nullptr, "state parses");
    if (xml != nullptr)
    {
        auto* mem = new juce::XmlElement ("LearnedValues");
        mem->setAttribute ("low", "NaN");
        mem->setAttribute ("lowmid", "1e30");
        mem->setAttribute ("presence", "-inf");
        mem->setAttribute ("air", "7.5");
        mem->setAttribute ("trim", "NaN");
        xml->addChildElement (mem);
        for (auto* child : xml->getChildIterator())
            if (child->hasTagName ("PARAM")
                && child->getStringAttribute ("id") == "presence")
                child->setAttribute ("value", "NaN");

        juce::MemoryBlock poisoned;
        juce::AudioProcessor::copyXmlToBinary (*xml, poisoned);

        auto p2 = makeProc();
        p2->setStateInformation (poisoned.getData(), (int) poisoned.getSize());
        const float pres = getParam (*p2, "presence");
        std::printf ("  [state] poisoned presence restores as %.2f (finite, in range)\n", pres);
        check (std::isfinite (pres) && pres >= -15.0f && pres <= 15.0f,
               "NaN param restore sanitised");

        auto beat = makeSynthBeat (SR, 4.0);
        auto sil = silentSource (SR, 4.0);
        auto r = renderDual (*p2, beat, sil, 2.0, SR, BLK);
        check (r.nonFinite == 0, "restored processor renders finite audio");

        juce::MemoryBlock resaved;
        p2->getStateInformation (resaved);
        auto xml2 = juce::AudioProcessor::getXmlFromBinary (resaved.getData(), (int) resaved.getSize());
        bool poisonGone = true;
        if (xml2 != nullptr)
            for (auto* child : xml2->getChildIterator())
                if (child->hasTagName ("LearnedValues"))
                    for (int i = 0; i < child->getNumAttributes(); ++i)
                    {
                        const auto v = child->getAttributeValue (i);
                        if (v == "NaN" || v == "1e30" || v.containsIgnoreCase ("inf"))
                            poisonGone = false;
                    }
        check (poisonGone, "re-save carries no poison");
    }

    // Round-trip: clean state restores the same values.
    auto a = makeProc();
    a->applyPreset (3);
    setParam (*a, "presence", -6.5f);
    juce::MemoryBlock s1; a->getStateInformation (s1);
    auto b = makeProc();
    b->setStateInformation (s1.getData(), (int) s1.getSize());
    check (std::abs (getParam (*b, "presence") - -6.5f) < 0.11f
           && b->getCurrentPreset() == 3, "clean state round-trips (params + preset)");
}

//==============================================================================
static void testBypassFlat()
{
    std::printf ("=== 7. BYPASS + FLAT BIT-IDENTITY ===\n");
    auto beat = makeSynthBeat (SR, 4.0);
    auto sil = silentSource (SR, 4.0);
    auto dryWin = windowOf (beat, 0.0, 4.0, SR);
    {
        auto p = makeProc();
        setParam (*p, "presence", -6.0f); setParam (*p, "low", 4.0f);
        setParam (*p, "trim", -3.0f);
        setBool (*p, "bypass", true);
        auto r = renderDual (*p, beat, sil, 4.0, SR, BLK);
        check (buffersIdentical (r.out, dryWin), "BYPASS is bit-identical");
    }
    {
        auto p = makeProc(); // fresh: every gain at zero
        auto r = renderDual (*p, beat, sil, 4.0, SR, BLK);
        check (buffersIdentical (r.out, dryWin), "fresh flat state is bit-identical");
    }
}

//==============================================================================
static void testEverywhere()
{
    std::printf ("=== 8. EVERYWHERE (rates x blocks x channels) ===\n");
    struct Cfg { double sr; int blk; int mainCh; int scCh; const char* name; };
    const Cfg cfgs[] = {
        { 44100.0, 512, 2, 2, "44.1k stereo" },
        { 48000.0, 64, 2, 2, "48k block 64" },
        { 48000.0, 4096, 2, 2, "48k block 4096" },
        { 96000.0, 512, 2, 2, "96k stereo" },
        { 48000.0, 512, 1, 2, "48k mono main" },
        { 48000.0, 512, 2, 1, "48k mono sidechain" },
        { 44100.0, 128, 1, 1, "44.1k mono/mono" },
    };
    for (auto& c : cfgs)
    {
        auto beat = makeSynthBeat (c.sr, 8.0);
        auto vocal = makeCluster (c.sr, 8.0, 2800.0, 0.7, -20.0, 909, 1);
        auto p = makeProc (c.sr, c.blk, c.mainCh, c.scCh);
        auto r = pressLearn (*p, beat, vocal, 6.0, c.sr, c.blk);
        const float pres = getParam (*p, "presence");
        std::printf ("  [matrix] %s: status %d, presence %.2f, nonfinite %d\n",
                     c.name, p->getLearnStatus(), pres, r.nonFinite);
        check (p->getLearnStatus() == 2 && pres <= -2.0f && r.nonFinite == 0,
               (juce::String ("LEARN carve works at ") + c.name).toRawUTF8());
    }
    // Disabled sidechain: renders the beat untouched at defaults.
    {
        auto beat = makeSynthBeat (SR, 4.0);
        auto p = makeProc (SR, BLK, 2, 0);
        auto r = renderDual (*p, beat, silentSource (SR, 4.0), 4.0, SR, BLK);
        check (r.nonFinite == 0 && buffersIdentical (r.out, windowOf (beat, 0.0, 4.0, SR)),
               "no sidechain routed: beat passes untouched");
    }
}

//==============================================================================
static void testEditor()
{
    std::printf ("=== 9. EDITOR RENDERS ===\n");
    auto p = makeProc();
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    check (ed != nullptr, "editor created");
    if (ed == nullptr) return;
    const int sizes[3][2] = { { 640, 400 }, { 960, 600 }, { 1200, 750 } };
    for (auto& s : sizes)
    {
        ed->setSize (s[0], s[1]);
        juce::Image img (juce::Image::RGB, s[0], s[1], true);
        juce::Graphics g (img);
        ed->paintEntireComponent (g, true);
        std::vector<juce::Colour> seen;
        for (int y = 0; y < s[1]; y += 7)
            for (int x = 0; x < s[0]; x += 7)
            {
                const auto col = img.getPixelAt (x, y);
                bool found = false;
                for (auto& o : seen) if (o == col) { found = true; break; }
                if (! found) seen.push_back (col);
            }
        std::printf ("  [editor] %dx%d: %zu distinct colours\n", s[0], s[1], seen.size());
        check (seen.size() > 12, "editor paints a real face (not blank)");
        auto pngFile = juce::File::getCurrentWorkingDirectory()
                           .getChildFile ("render_" + juce::String (s[0]) + "x" + juce::String (s[1]) + ".png");
        pngFile.deleteFile();
        juce::FileOutputStream stream (pngFile);
        if (stream.openedOk())
        {
            juce::PNGImageFormat png;
            png.writeImageToStream (img, stream);
        }
    }
}

//==============================================================================
// THE DROP-IN TEST - Gutta's order: a real 2-track + real vocals.
// The "2-track" is a full mixed/mastered stereo track (Pull Up Pop
// Out master) - the beat that arrives "already ready". The vocal is
// a real take (the same takes Twin Clip was tested with), resampled
// to the session rate. DRY: vocal over the raw beat. FIT: the beat
// runs through FIT, LEARN hears the same vocal, the same vocal goes
// over the processed beat at the same level. The masking is
// measured both ways, per band.
static void testDropIn()
{
    std::printf ("=== 10. THE DROP-IN TEST (real 2-track + real vocal) ===\n");
    juce::AudioBuffer<float> beatFile, vocalFile;
    double beatSr = 0.0, vocalSr = 0.0;
    const juce::String beatPath = "/home/hatch/workspace/mastering/Pull_Up_Pop_Out_MASTER.wav";
    const juce::String vocalPath = "/home/hatch/workspace/made-for-this/newA.wav";
    if (! loadWav (beatPath, beatFile, beatSr) || ! loadWav (vocalPath, vocalFile, vocalSr))
    {
        check (false, "drop-in assets load (master + voice take)");
        return;
    }
    check (true, "drop-in assets load (master + voice take)");
    std::printf ("  [dropin] beat: %.0f Hz, %d ch, %.1f s | vocal: %.0f Hz, %d ch, %.1f s\n",
                 beatSr, beatFile.getNumChannels(), beatFile.getNumSamples() / beatSr,
                 vocalSr, vocalFile.getNumChannels(), vocalFile.getNumSamples() / vocalSr);

    const double sr = beatSr; // 48000
    auto beat = windowOf (beatFile, 20.0, 50.0, sr); // a 30 s working section
    auto vocal = resample (vocalFile, vocalSr, sr);  // looped by the renderer

    // What the raw materials measure, band by band.
    double beatBand[4], vocalBand[4];
    for (int band = 0; band < 4; ++band)
    {
        beatBand[band] = bandDbOf (beat, band, 2.0, 28.0, sr);
        vocalBand[band] = bandDbOf (vocal, band, 2.0, 24.0, sr);
    }
    const double beatBroad = broadDbOf (beat, 2.0, 28.0, sr);
    const double vocalBroad = broadDbOf (vocal, 2.0, 24.0, sr);
    std::printf ("  [dropin] broadband: beat %.2f dBFS, vocal %.2f dBFS (vocal %+0.2f vs beat)\n",
                 beatBroad, vocalBroad, vocalBroad - beatBroad);

    // LEARN on the real pair.
    auto p = makeProc (sr, BLK, 2, 2);
    setBool (*p, "learn", true);
    auto learnRender = renderDual (*p, beat, vocal, 12.0, sr, BLK);
    setBool (*p, "learn", false);
    check (learnRender.nonFinite == 0, "drop-in LEARN render is clean");
    check (p->getLearnStatus() == 2, "drop-in: LEARN applied on the real pair");
    float g[5]; readFit (*p, g);
    std::printf ("  [dropin] LEARN chose: low %.1f, lowmid %.1f, presence %.1f, air %.1f, fit %.1f, trim %.1f\n",
                 g[0], g[1], g[2], g[3], getParam (*p, "fit"), g[4]);
    std::printf ("  [dropin] LEARN heard: vocal %.2f dBFS, beat %.2f dBFS\n",
                 p->getLearnVocalDb(), p->getLearnBeatDb());

    // The processed beat: full learned setting (bands + trim), and
    // the EQ-only variant (trim zeroed) so the carve and the level
    // move can be told apart.
    auto renderProcessed = [&] (bool withTrim)
    {
        auto q = makeProc (sr, BLK, 2, 2);
        setParam (*q, "low", g[0]); setParam (*q, "lowmid", g[1]);
        setParam (*q, "presence", g[2]); setParam (*q, "air", g[3]);
        setParam (*q, "trim", withTrim ? g[4] : 0.0f);
        setParam (*q, "fit", getParam (*p, "fit"));
        return renderDual (*q, beat, silentSource (sr, 30.0), 30.0, sr, BLK).out;
    };
    auto beatFitTotal = renderProcessed (true);
    auto beatFitEq = renderProcessed (false);
    check (countNonFinite (beatFitTotal) == 0, "processed beat renders finite");

    std::printf ("  [dropin] band-by-band (dBFS, section 2-28 s):\n");
    std::printf ("    band      beat     vocal    FIT(EQ)  FIT(total)  VBR dry  VBR fit  improvement\n");
    double improvement[4];
    for (int band = 0; band < 4; ++band)
    {
        const double fitEq = bandDbOf (beatFitEq, band, 2.0, 28.0, sr);
        const double fitTot = bandDbOf (beatFitTotal, band, 2.0, 28.0, sr);
        const double vbrDry = vocalBand[band] - beatBand[band];
        const double vbrFit = vocalBand[band] - fitTot;
        improvement[band] = vbrFit - vbrDry;
        std::printf ("    %-9s %7.2f  %7.2f  %7.2f  %7.2f    %+6.2f   %+6.2f   %+6.2f\n",
                     bandLabel[band], beatBand[band], vocalBand[band],
                     fitEq, fitTot, vbrDry, vbrFit, improvement[band]);
    }
    const double fitBroad = broadDbOf (beatFitTotal, 2.0, 28.0, sr);
    const double broadImprovement = (vocalBroad - fitBroad) - (vocalBroad - beatBroad);
    std::printf ("  [dropin] broadband vocal-to-beat: dry %+0.2f dB -> FIT %+0.2f dB (improvement %+0.2f dB)\n",
                 vocalBroad - beatBroad, vocalBroad - fitBroad, broadImprovement);
    std::printf ("  [dropin] beat alone after FIT: broadband %.2f -> %.2f dBFS, peak %.2f -> %.2f dBFS\n",
                 beatBroad, fitBroad, peakDbOf (beat), peakDbOf (beatFitTotal));

    const double keyBest = juce::jmax (improvement[1], improvement[2]);
    const double keyWorst = juce::jmin (improvement[1], improvement[2]);
    std::printf ("  [dropin] key bands (lowmid/presence): best improvement %+0.2f dB, worst %+0.2f dB\n",
                 keyBest, keyWorst);
    check (keyBest >= 1.5, "drop-in: at least one key band clears by >= 1.5 dB");
    check (keyWorst >= -0.3, "drop-in: no key band gets buried deeper");
}

//==============================================================================
static void testSoak()
{
    std::printf ("=== 11. SOAK (600 s, LEARN every 60 s - runs once) ===\n");
    auto beat = makeSynthBeat (SR, 10.0);
    auto vocal = makeCluster (SR, 10.0, 2800.0, 0.7, -20.0, 909, 1);
    auto p = makeProc();
    long bad = 0;
    float firstPres = 0.0f;
    bool steady = true;
    for (int minute = 0; minute < 10; ++minute)
    {
        setBool (*p, "learn", true);
        auto r1 = renderDual (*p, beat, vocal, 6.0, SR, BLK, false);
        setBool (*p, "learn", false);
        auto r2 = renderDual (*p, beat, vocal, 54.0, SR, BLK, false);
        bad += r1.nonFinite + r2.nonFinite;
        const float pres = getParam (*p, "presence");
        if (minute == 0) firstPres = pres;
        if (std::abs (pres - firstPres) > 0.75f) steady = false;
        std::printf ("  [soak] minute %d: presence %.2f\n", minute, pres);
    }
    check (bad == 0, "soak: no NaN/Inf in 600 s");
    check (steady, "soak: 10 LEARN presses, no stacking, no drift");
}

//==============================================================================
//==============================================================================
// FIX ROUND 2 — Gutta's LUNA findings (2026-12-07). The bench had
// passed 173/173 and these still shipped, so each test below is
// built to REPRODUCE the LUNA symptom against the pre-fix code:
//  - LEARN lands somewhere different every press on real,
//    non-stationary programme (his three presses: three answers);
//  - LEARN leaves the FIT knob sitting at 100 (it never set it);
//  - the VOCAL readout drops to "--" in the gaps of a take whose
//    sidechain is routed and playing;
//  - the graph draws the beat/vocal as 4-point straight diagonals
//    and the EQ as a near-flat line (the standard now: Pocket /
//    Phil Speiser - smooth filled curves);
//  - A-B state must survive an editor reopen with the button
//    telling the truth on first paint.
static juce::AudioBuffer<float> makeMusicBeat (double sr, double seconds)
{
    // Non-stationary on purpose: sections alternate every 4 s -
    // A is the full synth beat, B is 5 dB down with the presence
    // cluster pulled out (a thinner section), like verse/hook.
    auto full = makeSynthBeat (sr, seconds);
    auto pres = makeCluster (sr, seconds, 2800.0, 0.7, -18.0, 303);
    auto out = full;
    const int secLen = (int) (4.0 * sr);
    for (int ch = 0; ch < out.getNumChannels(); ++ch)
        for (int i = 0; i < out.getNumSamples(); ++i)
        {
            if (((i / secLen) % 2) == 1)
            {
                float v = out.getSample (ch, i) - pres.getSample (ch, i);
                v += pres.getSample (ch, i) * 0.18f;
                out.setSample (ch, i, v * 0.56f);
            }
        }
    return out;
}

static juce::AudioBuffer<float> makePhraseVocal (double sr, double seconds)
{
    // A take with phrases: presence + low-mid sine clusters gated
    // 0.9 s on / 0.5 s off - the gaps of a real rap take.
    auto pres = makeSineCluster (sr, seconds, 2800.0, -20.0, 1);
    auto lowm = makeSineCluster (sr, seconds, 400.0, -23.0, 1);
    auto out = mixSources ({ pres, lowm });
    const int on = (int) (0.9 * sr), off = (int) (0.5 * sr);
    const int fade = (int) (0.03 * sr);
    for (int ch = 0; ch < out.getNumChannels(); ++ch)
        for (int i = 0; i < out.getNumSamples(); ++i)
        {
            const int ph = i % (on + off);
            float env = 1.0f;
            if (ph >= on) env = 0.0f;
            else if (ph > on - fade) env = (float) (on - ph) / (float) fade;
            else if (ph < fade) env = (float) ph / (float) fade;
            out.setSample (ch, i, out.getSample (ch, i) * env);
        }
    return out;
}

static juce::AudioBuffer<float> rotated (const juce::AudioBuffer<float>& src, double offsetSec, double sr)
{
    juce::AudioBuffer<float> out (src.getNumChannels(), src.getNumSamples());
    const int off = (int) (offsetSec * sr) % juce::jmax (1, src.getNumSamples());
    for (int ch = 0; ch < src.getNumChannels(); ++ch)
        for (int i = 0; i < src.getNumSamples(); ++i)
            out.setSample (ch, i, src.getSample (ch, (i + off) % src.getNumSamples()));
    return out;
}

// Render like renderDual but sample the vocal display readouts
// after every block.
static void traceVocalDisplay (FitProcessor& p, const juce::AudioBuffer<float>& beat,
                               const juce::AudioBuffer<float>& vocal, double seconds,
                               double sr, int blk,
                               std::vector<float>& dispOut, std::vector<float>& bandOut)
{
    const int mainCh = p.getMainBusNumInputChannels();
    const int scCh = p.getTotalNumInputChannels() - mainCh;
    const int totalCh = juce::jmax (p.getTotalNumInputChannels(), mainCh);
    const int total = (int) (sr * seconds);
    juce::AudioBuffer<float> buf (totalCh, blk);
    juce::MidiBuffer midi;
    int pos = 0;
    while (pos < total)
    {
        const int len = juce::jmin (blk, total - pos);
        buf.clear();
        for (int i = 0; i < len; ++i)
        {
            const int bp = (pos + i) % juce::jmax (1, beat.getNumSamples());
            for (int ch = 0; ch < mainCh; ++ch)
                buf.setSample (ch, i, beat.getSample (juce::jmin (ch, beat.getNumChannels() - 1), bp));
            if (scCh > 0 && vocal.getNumSamples() > 0)
            {
                const int vp = (pos + i) % vocal.getNumSamples();
                for (int ch = 0; ch < scCh; ++ch)
                    buf.setSample (mainCh + ch, i,
                                   vocal.getSample (juce::jmin (ch, vocal.getNumChannels() - 1), vp));
            }
        }
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), totalCh, 0, len);
        p.processBlock (view, midi);
        dispOut.push_back (p.getVocalLevelDb());
        bandOut.push_back (p.getVocalBandDb (2));
        pos += len;
    }
}

static void testFixRound2()
{
    std::printf ("=== 12. FIX ROUND 2: LEARN CONSISTENCY, FIT CAP, VOCAL DISPLAY, GRAPH, A-B ===\n");

    // 12a. LEARN consistency: 5 presses on the SAME non-stationary
    // programme, each press starting at a different phase of the
    // loop (the LUNA situation: same track, press it again a few
    // seconds later). Landings must agree within a tight spread.
    {
        auto beat = makeMusicBeat (SR, 16.0);
        auto vocal = makePhraseVocal (SR, 16.0);
        auto p = makeProc();
        const double phases[5] = { 0.0, 1.37, 2.91, 0.53, 4.13 };
        const char* names[6] = { "low", "lowmid", "presence", "air", "fit", "trim" };
        float land[5][6] {};
        bool applied = true;
        for (int k = 0; k < 5; ++k)
        {
            auto b = rotated (beat, phases[k], SR);
            auto v = rotated (vocal, phases[k], SR);
            // 10 s per press: the phrase take's gaps mean the
            // 4.5 s co-present window needs ~7 s of wall clock.
            pressLearn (*p, b, v, 10.0);
            if (p->getLearnStatus() != 2) applied = false;
            for (int i = 0; i < 6; ++i) land[k][i] = getParam (*p, names[i]);
            std::printf ("  [fr2] press %d (phase %.2f s): low %.2f, lowmid %.2f, presence %.2f, air %.2f, fit %.1f, trim %.2f\n",
                         k + 1, phases[k], land[k][0], land[k][1], land[k][2],
                         land[k][3], land[k][4], land[k][5]);
        }
        check (applied, "consistency: every press applied (status LEARNED)");
        for (int i = 0; i < 6; ++i)
        {
            float lo = 1.0e9f, hi = -1.0e9f;
            for (int k = 0; k < 5; ++k)
            {
                lo = juce::jmin (lo, land[k][i]);
                hi = juce::jmax (hi, land[k][i]);
            }
            const float tol = (i == 4) ? 4.0f : 0.75f;
            std::printf ("  [fr2] spread %s: %.2f (tolerance %.2f)\n", names[i], hi - lo, tol);
            check (hi - lo <= tol,
                   (juce::String ("LEARN consistency: ") + names[i] + " spread is tight across 5 presses").toRawUTF8());
        }
    }

    // 12b. The FIT landing cap: LEARN must set the FIT knob, and
    // never pin it at 100 - while the carve it computed still
    // lands at full intent (effective = param x FIT).
    {
        auto beat = makeSynthBeat (SR, 8.0);
        auto vocal = makeSineCluster (SR, 8.0, 2800.0, -20.0, 1);
        auto p = makeProc();
        pressLearn (*p, beat, vocal);
        const float fit = getParam (*p, "fit");
        const float effPres = getParam (*p, "presence") * fit / 100.0f;
        std::printf ("  [fr2] FIT landing: fit %.1f, presence param %.2f, effective %.2f\n",
                     fit, getParam (*p, "presence"), effPres);
        check (p->getLearnStatus() == 2, "FIT cap: LEARN applied");
        check (fit <= 85.5f && fit >= 40.0f, "FIT cap: LEARN lands FIT at 85 or under (never pinned at 100)");
        check (effPres <= -2.5f, "FIT cap: the effective carve still lands at full intent");
    }

    // 12c. VOCAL display: a routed, playing sidechain must not
    // read "--" in the gaps between phrases; genuine silence
    // still falls to "--", just not instantly.
    {
        auto beat = makeSynthBeat (SR, 8.0);
        auto vocal = makePhraseVocal (SR, 8.0);
        auto sil = silentSource (SR, 8.0);
        auto p = makeProc();
        std::vector<float> disp, band;
        traceVocalDisplay (*p, beat, vocal, 6.0, SR, BLK, disp, band);
        const size_t fromBlk = (size_t) (1.0 * SR / BLK);
        int dashes = 0, bandDashes = 0;
        float minDisp = 0.0f;
        for (size_t i = fromBlk; i < disp.size(); ++i)
        {
            if (disp[i] <= -89.0f) ++dashes;
            if (band[i] <= -89.0f) ++bandDashes;
            minDisp = juce::jmin (minDisp, disp[i]);
        }
        std::printf ("  [fr2] vocal display during phrases: %d '--' blocks of %zu (min %.1f dB), band '--' blocks %d\n",
                     dashes, disp.size() - fromBlk, minDisp, bandDashes);
        check (dashes == 0, "VOCAL readout never drops to '--' in the gaps of a playing take");
        check (bandDashes == 0, "VOCAL band readout never drops to '--' in the gaps either");

        std::vector<float> disp2, band2;
        traceVocalDisplay (*p, beat, sil, 4.0, SR, BLK, disp2, band2);
        const float atHalfSec = disp2[(size_t) (0.5 * SR / BLK)];
        std::printf ("  [fr2] vocal display in true silence: at 0.5 s %.1f dB, final %.1f dB\n",
                     atHalfSec, disp2.back());
        check (atHalfSec > -89.0f, "VOCAL readout holds briefly when the take ends (no instant '--')");
        check (disp2.back() <= -89.0f, "VOCAL readout does fall to '--' when the sidechain is truly silent");
    }

    // 12d. The graph: smooth filled curves (Pocket / Speiser
    // standard), not 4-point diagonals; the learned EQ carve
    // clearly visible. Measured on the painted pixels.
    {
        auto beat = makeSynthBeat (SR, 8.0);
        auto vocal = makeSineCluster (SR, 8.0, 2800.0, -20.0, 1);
        auto p = makeProc();
        pressLearn (*p, beat, vocal);
        renderDual (*p, beat, vocal, 1.0, SR, BLK, false); // spectra live
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        check (ed != nullptr, "graph test: editor created");
        if (ed != nullptr)
        {
            ed->setSize (960, 600);
            juce::Image img (juce::Image::RGB, 960, 600, true);
            juce::Graphics g (img);
            ed->paintEntireComponent (g, true);
            auto pngFile = juce::File::getCurrentWorkingDirectory()
                               .getChildFile ("render_graph_fr2.png");
            pngFile.deleteFile();
            juce::FileOutputStream stream (pngFile);
            if (stream.openedOk())
            {
                juce::PNGImageFormat png;
                png.writeImageToStream (img, stream);
            }
            // The spectrum window seat (design coords at 960x600).
            const juce::Rectangle<int> win (173, 168, 595, 222);
            // Vocal curve: the bright red core stroke. Track its
            // topmost pixel per column and count curvature events -
            // a 4-point polyline has ~zero curvature except at its
            // two joints; a real spectrum curves everywhere.
            int cols = 0, curvatureEvents = 0, prevY = -1, prevDir = 0;
            std::vector<int> ys;
            for (int x = win.getX() + 40; x < win.getRight() - 40; ++x)
            {
                int yFound = -1;
                for (int y = win.getY() + 16; y < win.getBottom() - 34; ++y)
                {
                    const auto c = img.getPixelAt (x, y);
                    if (c.getRed() > 200 && c.getGreen() < 110 && c.getBlue() < 110)
                    {
                        yFound = y;
                        break;
                    }
                }
                ys.push_back (yFound);
                if (yFound >= 0) ++cols;
            }
            for (size_t i = 2; i < ys.size(); ++i)
            {
                if (ys[i] < 0 || ys[i - 1] < 0 || ys[i - 2] < 0) continue;
                const int d2 = ys[i] - 2 * ys[i - 1] + ys[i - 2];
                if (std::abs (d2) >= 2) ++curvatureEvents;
                juce::ignoreUnused (prevY, prevDir);
            }
            // Filled mass: rose/red spectrum fill pixels in the
            // window (a filled shape covers thousands; bare 2 px
            // strokes cover ~1-2k).
            long fillPx = 0;
            for (int x = win.getX() + 36; x < win.getRight() - 36; ++x)
                for (int y = win.getY() + 16; y < win.getBottom() - 34; ++y)
                {
                    const auto c = img.getPixelAt (x, y);
                    if (c.getRed() > 90 && (int) c.getRed() > (int) c.getGreen() + 25
                        && (int) c.getRed() > (int) c.getBlue() + 10)
                        ++fillPx;
                }
            std::printf ("  [fr2] graph: vocal curve columns %d, curvature events %d, red/rose fill pixels %ld\n",
                         cols, curvatureEvents, fillPx);
            check (cols > 300, "graph: the vocal curve spans the window");
            check (curvatureEvents >= 12, "graph: the vocal curve is a real curve, not straight segments");
            check (fillPx >= 8000, "graph: the spectra are filled shapes, not bare thin lines");

            // The EQ carve: gold pixels' vertical dip at the
            // presence centre vs the low end.
            auto goldY = [&img, &win] (int x)
            {
                std::vector<int> hits;
                for (int y = win.getY() + 16; y < win.getBottom() - 34; ++y)
                {
                    const auto c = img.getPixelAt (x, y);
                    if (c.getRed() > 180 && c.getGreen() > 130 && c.getBlue() < 120
                        && (int) c.getRed() > (int) c.getBlue() + 60)
                        hits.push_back (y);
                }
                if (hits.empty()) return -1;
                return hits[hits.size() / 2];
            };
            // Plot geometry mirrors the editor: window reduced
            // (34, 14) trimmed 16 bottom; x log 20..20000.
            const float plotX = 173.0f + 34.0f, plotW = 595.0f - 68.0f;
            auto xFor = [&] (double f)
            {
                const double t = (std::log10 (f) - std::log10 (20.0))
                               / (std::log10 (20000.0) - std::log10 (20.0));
                return (int) (plotX + (float) (t * (double) plotW));
            };
            const int yLow = goldY (xFor (100.0));
            const int yPres = goldY (xFor (2800.0));
            std::printf ("  [fr2] graph: EQ gold y at 100 Hz = %d, at 2.8 kHz = %d (dip %d px)\n",
                         yLow, yPres, yLow >= 0 && yPres >= 0 ? yPres - yLow : -1);
            check (yLow >= 0 && yPres >= 0 && (yPres - yLow) >= 15,
                   "graph: the learned EQ carve draws as a clear visible dip");
        }
    }

    // 12e. A-B: mid-stream toggles through the processor route
    // land on the right snapshot every time, and a restored
    // session's editor tells the truth on first paint.
    {
        auto beat = makeSynthBeat (SR, 8.0);
        auto sil = silentSource (SR, 8.0);
        auto p = makeProc();
        setParam (*p, "low", -3.0f); setParam (*p, "presence", -4.0f);
        setParam (*p, "fit", 80.0f); setParam (*p, "trim", -1.0f);
        p->toggleAB(); // to B (seeded from A)
        setParam (*p, "presence", 4.0f); // the user's B tweak
        bool flipsOk = true, finite = true;
        for (int k = 0; k < 8; ++k)
        {
            auto r = renderDual (*p, beat, sil, 0.25, SR, BLK);
            if (r.nonFinite > 0) finite = false;
            p->toggleAB();
            const bool expectB = (k % 2 == 1); // pre-loop state is B; first toggle lands on A
            const float expectPres = expectB ? 4.0f : -4.0f;
            if (p->isShowingB() != expectB
                || std::abs (getParam (*p, "presence") - expectPres) > 0.11f)
                flipsOk = false;
        }
        check (flipsOk, "A-B: 8 mid-stream toggles land on the right snapshot every time");
        check (finite, "A-B: audio stays finite across mid-stream toggles");

        // Now showing B. Save, restore into a fresh processor,
        // open the editor: the button must read B on first paint.
        juce::MemoryBlock st;
        p->getStateInformation (st);
        auto q = makeProc();
        q->setStateInformation (st.getData(), (int) st.getSize());
        check (q->isShowingB() && std::abs (getParam (*q, "presence") - 4.0f) < 0.11f,
               "A-B: state survives save/restore (showing B, B's values)");
        std::unique_ptr<juce::AudioProcessorEditor> edB (q->createEditor());
        auto a = makeProc(); // fresh, showing A
        std::unique_ptr<juce::AudioProcessorEditor> edA (a->createEditor());
        if (edB != nullptr && edA != nullptr)
        {
            edB->setSize (960, 600);
            edA->setSize (960, 600);
            juce::Image imgB (juce::Image::RGB, 960, 600, true);
            juce::Image imgA (juce::Image::RGB, 960, 600, true);
            juce::Graphics gB (imgB), gA (imgA);
            edB->paintEntireComponent (gB, true);
            edA->paintEntireComponent (gA, true);
            long diff = 0;
            for (int x = 637; x < 780; ++x)
                for (int y = 527; y < 572; ++y)
                    if (imgB.getPixelAt (x, y) != imgA.getPixelAt (x, y))
                        ++diff;
            std::printf ("  [fr2] A-B button region: restored-B vs fresh-A differ in %ld px\n", diff);
            check (diff > 40, "A-B: reopened editor's button tells the truth on first paint (B)");
        }
    }
}

//==============================================================================
// THE GAUNTLET (fix round 3, Gutta's method change 2026-12-08:
// "try different stuff cause this isn't working"). Permanent
// checks, run on every full suite:
//  A. RESTORED-STATE editor: mid-settings dialled through the
//     APVTS route, LEARN pressed, state saved, restored into a
//     fresh processor, LEARN pressed AGAIN - and the edge-audit
//     renders come from THAT editor, because LUNA opens restored
//     sessions, not fresh ones.
//  B. PIXEL OCCLUSION / CLIPPING checks on those renders at
//     960x600 and 640x400: every label and readout must be whole,
//     inside its surface, and clear of the frame - the class of
//     defect the bench kept missing and Gutta's eye kept finding
//     (preset glow past its plate, hint text crowding the frame,
//     JUCE's corner grip striped over the poster's corner).
//  C. Edge/corner zoom crops of the restored renders, saved to
//     gauntlet-crops/ and logged on every run for the human eye.
//  D. A SECOND REAL VOICE (newB.wav, a different take) against
//     the real Pull Up Pop Out two-track, LEARN through the APVTS
//     route - the drop-in test's one voice is not every voice.
static void testGauntlet()
{
    std::printf ("=== 13. THE GAUNTLET (restored state, pixel occlusion, 2nd real voice) ===\n");
    const auto cwd = juce::File::getCurrentWorkingDirectory();

    //==================================================================
    // A. Restored state.
    auto beat = makeSynthBeat (SR, 10.0);
    auto vocal = makeSineCluster (SR, 10.0, 2800.0, -20.0, 1);
    auto p = makeProc();
    setParam (*p, "low", -3.0f); setParam (*p, "lowmid", -2.0f);
    setParam (*p, "presence", -4.0f); setParam (*p, "air", 1.0f);
    setParam (*p, "fit", 70.0f); setParam (*p, "trim", -2.0f);
    p->toggleAB(); // showing B, as a saved session might
    pressLearn (*p, beat, vocal, 8.0);
    check (p->getLearnStatus() == 2, "gauntlet: LEARN applied pre-save");
    juce::MemoryBlock st;
    p->getStateInformation (st);
    auto q = makeProc();
    q->setStateInformation (st.getData(), (int) st.getSize());
    check (std::abs (getParam (*q, "presence") - getParam (*p, "presence")) < 0.11f
               && std::abs (getParam (*q, "fit") - getParam (*p, "fit")) < 0.11f,
           "gauntlet: learned settings survive save/restore");
    check (q->isShowingB() == p->isShowingB(),
           "gauntlet: A-B side survives save/restore");
    pressLearn (*q, beat, vocal, 8.0);
    check (q->getLearnStatus() == 2, "gauntlet: LEARN applies again from restored state");

    //==================================================================
    // B + C. Pixel checks and crops on the RESTORED editor.
    juce::Image face = juce::ImageFileFormat::loadFrom (
        juce::File ("/home/hatch/workspace/fit-plugin/Artwork/face.jpg"));
    check (face.isValid(), "gauntlet: face artwork loads for pixel reference");
    std::unique_ptr<juce::AudioProcessorEditor> ed (q->createEditor());
    check (ed != nullptr, "gauntlet: restored editor created");
    if (ed != nullptr && face.isValid())
    {
        ed->setSize (960, 600);
        // Let the 20 Hz timer run so the status label picks up the
        // learned text exactly as it does on screen in the DAW.
        juce::MessageManager::getInstance()->runDispatchLoopUntil (400);

        auto cropDir = cwd.getChildFile ("gauntlet-crops");
        cropDir.createDirectory();
        auto savePng = [] (const juce::Image& im, juce::File f)
        {
            f.deleteFile();
            juce::FileOutputStream stream (f);
            if (stream.openedOk())
            {
                juce::PNGImageFormat png;
                png.writeImageToStream (im, stream);
            }
        };
        auto greyish = [] (juce::Colour c)
        {
            const int mx = juce::jmax ((int) c.getRed(), (int) c.getGreen(), (int) c.getBlue());
            const int mn = juce::jmin ((int) c.getRed(), (int) c.getGreen(), (int) c.getBlue());
            return mx >= 80 && mx <= 220 && (mx - mn) < 32;
        };
        auto goldish = [] (juce::Colour c)
        {
            return (int) c.getRed() > 140 && (int) c.getGreen() > 100
                && (int) c.getBlue() < 120 && (int) c.getRed() > (int) c.getBlue() + 40;
        };
        auto reddish = [] (juce::Colour c)
        {
            return (int) c.getRed() > 70 && (int) c.getGreen() < 60 && (int) c.getBlue() < 60;
        };
        auto diffBig = [] (juce::Colour a, juce::Colour b)
        {
            return juce::jmax (std::abs ((int) a.getRed() - (int) b.getRed()),
                               std::abs ((int) a.getGreen() - (int) b.getGreen()),
                               std::abs ((int) a.getBlue() - (int) b.getBlue())) > 45;
        };

        const int sizes[2][2] = { { 960, 600 }, { 640, 400 } };
        for (auto& sz : sizes)
        {
            const int W = sz[0], H = sz[1];
            const double s = (double) W / 960.0;
            auto D = [s] (double designPx) { return (int) std::lround (designPx * s); };
            ed->setSize (W, H);
            juce::Image img (juce::Image::RGB, W, H, true);
            {
                juce::Graphics g (img);
                ed->paintEntireComponent (g, true);
            }
            const auto tag = juce::String (W) + "x" + juce::String (H);
            savePng (img, cwd.getChildFile ("render_restored_" + tag + ".png"));
            juce::Image faceS = face.rescaled (W, H);

            //-- B1. Hint text: whole, and clear of the frame edge.
            {
                int maxX = -1, count = 0;
                for (int y = D (50); y < D (76); ++y)
                    for (int x = D (545); x < D (816); ++x)
                        if (diffBig (img.getPixelAt (x, y), faceS.getPixelAt (x, y))
                            && greyish (img.getPixelAt (x, y)))
                        {
                            maxX = juce::jmax (maxX, x);
                            ++count;
                        }
                // Where the artwork's corner ornament itself starts
                // at the label's rows - the text must keep a real
                // gap from it, not just miss it.
                int ornX = W;
                for (int y = D (54); y < D (70) && ornX == W; ++y)
                    for (int x = D (810); x < W; ++x)
                    {
                        const auto c = faceS.getPixelAt (x, y);
                        if ((int) c.getRed() + (int) c.getGreen() + (int) c.getBlue() > 150)
                        {
                            ornX = x;
                            break;
                        }
                    }
                std::printf ("  [gauntlet] %s hint text: %d glyph px, right edge %d, ornament at %d (gap %d)\n",
                             tag.toRawUTF8(), count, maxX, ornX, ornX - maxX);
                check (count > 40 && maxX > 0 && maxX <= D (802)
                           && maxX <= ornX - D (10),
                       "gauntlet: hint text whole and clear of the right frame edge");
            }
            //-- B2. Status text (learned): whole, stops before the crown.
            {
                int maxX = -1, count = 0;
                for (int y = D (50); y < D (76); ++y)
                    for (int x = D (140); x < D (397); ++x)
                        if (diffBig (img.getPixelAt (x, y), faceS.getPixelAt (x, y))
                            && goldish (img.getPixelAt (x, y)))
                        {
                            maxX = juce::jmax (maxX, x);
                            ++count;
                        }
                std::printf ("  [gauntlet] %s status text: %d glyph px, right edge %d (fence %d)\n",
                             tag.toRawUTF8(), count, maxX, D (392));
                check (count > 100 && maxX > 0 && maxX <= D (392),
                       "gauntlet: learned status text whole, not running into the crown");
            }
            //-- B3. Graph axis labels: present and not clipped by
            //       the glass's left edge (edge found from the fill).
            {
                int glassX = -1;
                for (int x = 0; x < W && glassX < 0; ++x)
                {
                    const auto c = img.getPixelAt (x, D (280));
                    if (std::abs ((int) c.getRed() - 0x12) <= 3
                        && std::abs ((int) c.getGreen() - 0x04) <= 3
                        && std::abs ((int) c.getBlue() - 0x0a) <= 3)
                        glassX = x;
                }
                int minPlus = W, cntPlus = 0, minMinus = W, cntMinus = 0;
                for (int y = D (176); y < D (198); ++y)
                    for (int x = glassX; x < glassX + D (36); ++x)
                        if (greyish (img.getPixelAt (x, y)))
                        {
                            minPlus = juce::jmin (minPlus, x);
                            ++cntPlus;
                        }
                for (int y = D (336); y < D (362); ++y)
                    for (int x = glassX; x < glassX + D (36); ++x)
                        if (greyish (img.getPixelAt (x, y)))
                        {
                            minMinus = juce::jmin (minMinus, x);
                            ++cntMinus;
                        }
                std::printf ("  [gauntlet] %s axis labels: glass x %d, +6 starts %d (%d px), -12 starts %d (%d px)\n",
                             tag.toRawUTF8(), glassX, minPlus, cntPlus, minMinus, cntMinus);
                check (glassX > 0 && cntPlus > 8 && minPlus >= glassX + 2
                           && cntMinus > 8 && minMinus >= glassX + 2,
                       "gauntlet: graph axis labels whole inside the glass edge");
            }
            //-- B4. Preset box: the live paint's red extent must
            //       not run past the PRINTED plate's own red
            //       extent (measured on the artwork at this size)
            //       by more than 2 px on any side.
            {
                auto redExtent = [&] (const juce::Image& im, int& mnY, int& mxY,
                                      int& mnX, int& mxX)
                {
                    mnY = H; mxY = -1; mnX = W; mxX = -1;
                    for (int y = D (505); y < D (592); ++y)
                        for (int x = D (398); x < D (542); ++x)
                            if (reddish (im.getPixelAt (x, y)))
                            {
                                mxY = juce::jmax (mxY, y);
                                mnY = juce::jmin (mnY, y);
                            }
                    for (int y = D (528); y < D (562); ++y)
                        for (int x = D (338); x < D (600); ++x)
                            if (reddish (im.getPixelAt (x, y)))
                            {
                                mnX = juce::jmin (mnX, x);
                                mxX = juce::jmax (mxX, x);
                            }
                };
                int mnY, mxY, mnX, mxX, fmnY, fmxY, fmnX, fmxX;
                redExtent (img, mnY, mxY, mnX, mxX);
                redExtent (faceS, fmnY, fmxY, fmnX, fmxX);
                std::printf ("  [gauntlet] %s preset red extent: render y %d..%d x %d..%d | artwork y %d..%d x %d..%d\n",
                             tag.toRawUTF8(), mnY, mxY, mnX, mxX, fmnY, fmxY, fmnX, fmxX);
                check (mxY > 0 && fmxY > 0 && mxY <= fmxY + 2 && mnY >= fmnY - 2
                           && mnX >= fmnX - 2 && mxX <= fmxX + 2,
                       "gauntlet: preset glow/border stays on the printed plate");
            }
            //-- B5. Preset name text stays on the plate.
            {
                int minx = W, maxx = -1, miny = H, maxy = -1, count = 0;
                for (int y = D (512); y < D (590); ++y)
                    for (int x = D (345); x < D (595); ++x)
                        if (goldish (img.getPixelAt (x, y)))
                        {
                            minx = juce::jmin (minx, x); maxx = juce::jmax (maxx, x);
                            miny = juce::jmin (miny, y); maxy = juce::jmax (maxy, y);
                            ++count;
                        }
                check (count > 100 && minx >= D (351) && maxx <= D (590)
                           && miny >= D (516) && maxy <= D (579),
                       "gauntlet: preset name text whole on the plate");
            }
            //-- B6. Bottom-right corner: no grip stripes (or any
            //       overlay) over the poster's corner.
            {
                int diffs = 0;
                for (int y = H - 12; y < H; ++y)
                    for (int x = W - 12; x < W; ++x)
                        if (diffBig (img.getPixelAt (x, y), faceS.getPixelAt (x, y)))
                            ++diffs;
                std::printf ("  [gauntlet] %s corner grip zone: %d/144 px differ from the artwork\n",
                             tag.toRawUTF8(), diffs);
                check (diffs <= 10, "gauntlet: bottom-right corner clean (no grip stripes)");
            }
            //-- C. Edge/corner crops, saved + logged every run.
            {
                auto crop = [&] (juce::Rectangle<int> r, const char* name)
                {
                    auto c = img.getClippedImage (r);
                    auto big = c.rescaled (r.getWidth() * 2, r.getHeight() * 2,
                                           juce::Graphics::ResamplingQuality::lowResamplingQuality);
                    savePng (big, cropDir.getChildFile (tag + "_" + name + ".png"));
                    std::printf ("  [gauntlet] crop saved: gauntlet-crops/%s_%s.png\n",
                                 tag.toRawUTF8(), name);
                };
                const int cw = D (340), chh = D (240);
                crop ({ 0, 0, cw, chh }, "corner_TL");
                crop ({ W - cw, 0, cw, chh }, "corner_TR");
                crop ({ 0, H - chh, cw, chh }, "corner_BL");
                crop ({ W - cw, H - chh, cw, chh }, "corner_BR");
                crop ({ D (300), 0, D (360), D (175) }, "edge_top_crown");
                crop ({ D (300), D (495), D (360), D (105) }, "edge_bottom_preset");
            }
        }
    }

    //==================================================================
    // D. Second real voice (real programme, APVTS route).
    {
        juce::AudioBuffer<float> beatFile, vocalFile;
        double beatSr = 0.0, vocalSr = 0.0;
        const juce::String beatPath = "/home/hatch/workspace/mastering/Pull_Up_Pop_Out_MASTER.wav";
        const juce::String vocalPath = "/home/hatch/workspace/made-for-this/newB.wav";
        if (! loadWav (beatPath, beatFile, beatSr) || ! loadWav (vocalPath, vocalFile, vocalSr))
        {
            check (false, "gauntlet 2nd voice: assets load (master + newB take)");
        }
        else
        {
            check (true, "gauntlet 2nd voice: assets load (master + newB take)");
            const double sr = beatSr;
            auto beat2 = windowOf (beatFile, 20.0, 50.0, sr);
            auto vocal2 = resample (vocalFile, vocalSr, sr);
            auto lp = makeProc();
            auto lr = pressLearn (*lp, beat2, vocal2, 12.0, sr, BLK);
            check (lr.nonFinite == 0, "gauntlet 2nd voice: LEARN render clean");
            check (lp->getLearnStatus() == 2, "gauntlet 2nd voice: LEARN applied (APVTS route)");
            float g[5];
            readFit (*lp, g);
            const float fitLanded = getParam (*lp, "fit");
            std::printf ("  [gauntlet] 2nd voice LEARN chose: low %.1f, lowmid %.1f, presence %.1f, air %.1f, fit %.1f, trim %.1f\n",
                         g[0], g[1], g[2], g[3], fitLanded, g[4]);
            check (fitLanded <= 85.01f, "gauntlet 2nd voice: FIT at or under the 85 cap");

            auto sil = silentSource (sr, 30.0);
            auto renderWith = [&] (float trim)
            {
                auto w = makeProc();
                setParam (*w, "low", g[0]); setParam (*w, "lowmid", g[1]);
                setParam (*w, "presence", g[2]); setParam (*w, "air", g[3]);
                setParam (*w, "fit", fitLanded); setParam (*w, "trim", trim);
                return renderDual (*w, beat2, sil, 12.0, sr, BLK).out;
            };
            auto wet = renderWith (g[4]);
            check (countNonFinite (wet) == 0, "gauntlet 2nd voice: processed beat finite");

            // The checks below test LEARN's own written laws on
            // this voice - NOT the drop-in voice's expectations.
            // (First gauntlet run imported the drop-in criteria -
            // "a key band must clear" - and failed a take LEARN
            // had answered correctly by its own law: newB is a hot,
            // low-heavy vocal, louder than the beat where it lives,
            // so LEARN carved nothing at home and spent its move
            // on trim. The laws, from PluginProcessor's
            // finalizeLearn:)
            //  TRIM: land the beat 2 dB under the vocal, effective
            //        trim capped at +3 - so after FIT the beat must
            //        sit CLOSER to (vocal - 2) than it did dry.
            //  CARVE: any band LEARN chose to cut must really lose
            //        energy in the audio (measured trim-zeroed, so
            //        the level move cannot masquerade as a carve),
            //        and the EQ alone must not bury any band.
            //  BURIED (fix round 4, the quick-fix law): this
            //        voice's presence is genuine but buried -
            //        selective -25.6 rel its own peak, the beat
            //        +9.5 over it - so LEARN must now OPEN
            //        presence for it too, not answer with level
            //        alone. Section 14 carries the full
            //        before/after proof; the assertion here is
            //        the permanent fence.
            auto broadDb = [] (const juce::AudioBuffer<float>& buf,
                               double fromSec, double toSec, double s)
            {
                const int from = (int) (fromSec * s);
                const int to = juce::jmin (buf.getNumSamples(), (int) (toSec * s));
                if (to <= from) return -120.0;
                double sum = 0.0;
                long count = 0;
                for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                    for (int i = from; i < to; ++i)
                    {
                        const double v = buf.getSample (ch, i);
                        sum += v * v;
                        ++count;
                    }
                return 10.0 * std::log10 (juce::jmax (1.0e-12, sum / (double) count));
            };
            const double vBroad = broadDb (vocal2, 1.0, 9.0, sr);
            const double bDry = broadDb (beat2, 1.0, 9.0, sr);
            const double bFit = broadDb (wet, 1.0, 9.0, sr);
            const double target = vBroad - 2.0;
            std::printf ("  [gauntlet] 2nd voice broadband: vocal %.2f, beat dry %.2f, beat fit %.2f (trim law target %.2f)\n",
                         vBroad, bDry, bFit, target);
            check (std::abs (bFit - target) <= std::abs (bDry - target) + 0.35,
                   "gauntlet 2nd voice: trim moves the beat toward 2 dB under the vocal");

            auto wet0 = renderWith (0.0f);
            bool carveReal = true;
            double worstEq = 100.0;
            double presEqEffect = 0.0;
            for (int band = 0; band < 4; ++band)
            {
                const double dB = bandDbOf (beat2, band, 1.0, 9.0, sr);
                const double wB = bandDbOf (wet0, band, 1.0, 9.0, sr);
                const double eqEffect = dB - wB;
                std::printf ("  [gauntlet] 2nd voice %s: EQ-only effect %+.2f dB (param %.1f)\n",
                             bandLabel[band], eqEffect, g[band]);
                if (g[band] <= -1.0f && eqEffect < 0.5) carveReal = false;
                if (band == 2) presEqEffect = eqEffect;
                worstEq = juce::jmin (worstEq, eqEffect);
            }
            check (carveReal, "gauntlet 2nd voice: every band LEARN cut really loses energy");
            check (worstEq >= -2.0, "gauntlet 2nd voice: the EQ alone buries no band");
            check (g[2] <= -2.5f && presEqEffect >= 1.5,
                   "gauntlet 2nd voice: LEARN opens PRESENCE for the buried voice (fix round 4)");
        }
    }
}

//==============================================================================
// EDGE PROBE (fix round 3 audit): render the editor in the LEARNED
// state - LEARN pressed through the APVTS route on synthetic
// programme, then the editor's own 20 Hz timer allowed to run so
// the status label and crown glow paint exactly as they do in the
// DAW. The plain "render" mode only ever shows the fresh READY
// state, which is not the state Gutta judges in LUNA.
static void testEdgeProbe()
{
    std::printf ("=== EDGE PROBE (learned-state editor renders) ===\n");
    auto beat = makeSynthBeat (SR, 10.0);
    auto vocal = makeSineCluster (SR, 10.0, 2800.0, -20.0, 1);
    auto p = makeProc();
    pressLearn (*p, beat, vocal, 8.0);
    std::printf ("  [edgeprobe] learn status = %d (2 = learned)\n", p->getLearnStatus());
    check (p->getLearnStatus() == 2, "edge probe: LEARN applied");
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    check (ed != nullptr, "edge probe: editor created");
    if (ed == nullptr) return;
    ed->setSize (960, 600);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
    const int sizes[2][2] = { { 960, 600 }, { 640, 400 } };
    for (auto& s : sizes)
    {
        ed->setSize (s[0], s[1]);
        juce::Image img (juce::Image::RGB, s[0], s[1], true);
        juce::Graphics g (img);
        ed->paintEntireComponent (g, true);
        auto f = juce::File::getCurrentWorkingDirectory()
                     .getChildFile ("render_learned_" + juce::String (s[0]) + "x"
                                    + juce::String (s[1]) + ".png");
        f.deleteFile();
        juce::FileOutputStream stream (f);
        if (stream.openedOk())
        {
            juce::PNGImageFormat png;
            png.writeImageToStream (img, stream);
        }
        std::printf ("  [edgeprobe] wrote %s\n", f.getFileName().toRawUTF8());
    }
}

//==============================================================================
// FIX ROUND 4 — THE QUICK-FIX LAW (Gutta, 2026-12-08: every
// plugin is a one-press quick fix for people who don't know
// music; LEARN must make the WHOLE right decision for ANY
// voice). Round 3's gauntlet flagged the gap: the second real
// voice (newB, hot and low-heavy) got level help and NO presence
// opening, because the carve law only carved where a voice is
// strong. The buried branch in finalizeLearn closes it: a
// PRESENCE/AIR band with genuine content that the beat sits on
// top of gets the same carve, through the same caps. Proof, in
// the drop-in test's own measurement style:
//  A. newB re-run - presence must be HELPED (before/after in
//     dB), and the EQ alone must bury no band. (The total column
//     also carries the trim law's broadband level move, which
//     round 3 already verified as its own written law.)
//  B. The original drop-in voice is re-proven by section 10
//     itself (the test unchanged) in the same suite run - its
//     headline holds or improves under the extended law.
//  C. A bright/thin voice that is ALREADY on top in presence
//     and air must NOT be carved there - the law helps voices
//     that need it, not all voices equally.
//  D. LEARN from a restored state and from all-knobs-down must
//     land the same buried-voice answer.
static void testFixRound4()
{
    std::printf ("=== 14. FIX ROUND 4: THE QUICK-FIX LAW (any voice, whole decision) ===\n");
    juce::AudioBuffer<float> beatFile;
    double beatSr = 0.0;
    if (! loadWav ("/home/hatch/workspace/mastering/Pull_Up_Pop_Out_MASTER.wav", beatFile, beatSr))
    {
        check (false, "round 4: real 2-track loads");
        return;
    }
    check (true, "round 4: real 2-track loads");
    const double sr = beatSr;
    auto beat = windowOf (beatFile, 20.0, 50.0, sr);

    // The drop-in measurement, shared by the voices below:
    // LEARN on the pair, then the beat re-rendered with the
    // learned setting (total) and with trim zeroed (EQ only),
    // band by band against the dry beat.
    struct VoiceResult
    {
        float g[5] {};        // low, lowmid, presence, air, trim (params)
        float fit = 0.0f;
        double impEq[4] {};   // vocal-to-beat improvement, EQ only
        double impTot[4] {};  // ... and with trim (the full fit)
        double vbrDryPres = 0.0, vbrFitPres = 0.0;
        bool applied = false;
    };
    auto runVoice = [&] (const juce::AudioBuffer<float>& vocal)
    {
        VoiceResult r;
        auto p = makeProc (sr, BLK, 2, 2);
        setBool (*p, "learn", true);
        auto lr = renderDual (*p, beat, vocal, 12.0, sr, BLK);
        setBool (*p, "learn", false);
        r.applied = p->getLearnStatus() == 2 && lr.nonFinite == 0;
        readFit (*p, r.g);
        r.fit = getParam (*p, "fit");
        auto renderProcessed = [&] (bool withTrim)
        {
            auto q = makeProc (sr, BLK, 2, 2);
            setParam (*q, "low", r.g[0]); setParam (*q, "lowmid", r.g[1]);
            setParam (*q, "presence", r.g[2]); setParam (*q, "air", r.g[3]);
            setParam (*q, "trim", withTrim ? r.g[4] : 0.0f);
            setParam (*q, "fit", r.fit);
            return renderDual (*q, beat, silentSource (sr, 30.0), 30.0, sr, BLK).out;
        };
        auto beatFitEq = renderProcessed (false);
        auto beatFitTot = renderProcessed (true);
        for (int band = 0; band < 4; ++band)
        {
            const double dry = bandDbOf (beat, band, 2.0, 28.0, sr);
            const double vB = bandDbOf (vocal, band, 2.0, 24.0, sr);
            const double eq = bandDbOf (beatFitEq, band, 2.0, 28.0, sr);
            const double tot = bandDbOf (beatFitTot, band, 2.0, 28.0, sr);
            r.impEq[band] = (vB - eq) - (vB - dry);
            r.impTot[band] = (vB - tot) - (vB - dry);
            if (band == 2) { r.vbrDryPres = vB - dry; r.vbrFitPres = vB - tot; }
        }
        return r;
    };
    auto printTable = [&] (const char* label, const VoiceResult& r)
    {
        std::printf ("  [round4] %s: LEARN chose low %.1f, lowmid %.1f, presence %.1f, air %.1f, fit %.1f, trim %.1f\n",
                     label, r.g[0], r.g[1], r.g[2], r.g[3], r.fit, r.g[4]);
        for (int band = 0; band < 4; ++band)
            std::printf ("    %-9s improvement: EQ-only %+0.2f dB, total %+0.2f dB\n",
                         bandLabel[band], r.impEq[band], r.impTot[band]);
        std::printf ("  [round4] %s PRESENCE vocal-to-beat: dry %+0.2f dB -> FIT %+0.2f dB\n",
                     label, r.vbrDryPres, r.vbrFitPres);
    };

    //==================================================================
    // A. newB - the buried voice.
    {
        juce::AudioBuffer<float> vf;
        double vsr = 0.0;
        if (! loadWav ("/home/hatch/workspace/made-for-this/newB.wav", vf, vsr))
        {
            check (false, "round 4: newB take loads");
        }
        else
        {
            auto vocal = resample (vf, vsr, sr);
            auto r = runVoice (vocal);
            printTable ("newB (buried voice)", r);
            check (r.applied, "round 4 newB: LEARN applied on the real pair");
            check (r.g[2] <= -2.5f, "round 4 newB: LEARN now chooses a real PRESENCE carve");
            check (r.impEq[2] >= 2.5, "round 4 newB: PRESENCE opens up (EQ-only improvement >= 2.5 dB)");
            check (r.impTot[2] >= 0.5, "round 4 newB: PRESENCE still better off after trim (total improvement >= 0.5 dB)");
            double worstEq = 100.0;
            for (int band = 0; band < 4; ++band) worstEq = juce::jmin (worstEq, r.impEq[band]);
            check (worstEq >= -0.3, "round 4 newB: the EQ buries no band deeper (round-2 guard)");
            check (r.fit <= 85.01f, "round 4 newB: FIT at or under the 85 cap");
        }
    }

    //==================================================================
    // C. The bright/thin voice - already on top where it lives.
    {
        auto bright = mixSources ({
            makeCluster (SR, 30.0, 90.0, 0.7, -28.0, 501),
            makeCluster (SR, 30.0, 400.0, 0.7, -24.0, 502),
            makeCluster (SR, 30.0, 2800.0, 0.7, -14.0, 503),
            makeCluster (SR, 30.0, 10000.0, 0.7, -18.0, 504) });
        const double vPres = bandDbOf (bright, 2, 2.0, 24.0, SR);
        const double bPres = bandDbOf (beat, 2, 2.0, 28.0, sr);
        std::printf ("  [round4] bright voice premise: vocal presence %.2f vs beat presence %.2f (vocal %+0.2f on top)\n",
                     vPres, bPres, vPres - bPres);
        check (vPres > bPres + 3.0, "round 4 bright: premise holds (voice already on top in presence)");
        auto r = runVoice (bright);
        printTable ("bright voice", r);
        check (r.applied, "round 4 bright: LEARN applied");
        check (r.g[2] >= -0.6f && r.g[3] >= -0.6f,
               "round 4 bright: LEARN does NOT carve PRESENCE or AIR (voice already on top there)");
        check (std::abs (r.impEq[2]) <= 0.75 && std::abs (r.impEq[3]) <= 0.75,
               "round 4 bright: the beat's top bands are not shaved (EQ-only effect ~0)");
        // The no-bury guard reads the EQ-only column, as in
        // case A: the total column also carries the trim law's
        // broadband level move (here +3 effective - this voice
        // is loud, so the beat is raised toward 2 dB under it),
        // which is a separate written law, not a carve.
        double worstEq = 100.0;
        for (int band = 0; band < 4; ++band) worstEq = juce::jmin (worstEq, r.impEq[band]);
        check (worstEq >= -0.3, "round 4 bright: the EQ buries no band deeper (round-2 guard)");
    }

    //==================================================================
    // D. Restored state + all-knobs-down, same buried voice.
    {
        juce::AudioBuffer<float> vf;
        double vsr = 0.0;
        if (! loadWav ("/home/hatch/workspace/made-for-this/newB.wav", vf, vsr))
        {
            check (false, "round 4 state runs: newB take loads");
        }
        else
        {
            auto vocal = resample (vf, vsr, sr);
            // Direct landing (the reference).
            auto p = makeProc (sr, BLK, 2, 2);
            pressLearn (*p, beat, vocal, 12.0, sr, BLK);
            float ref[6];
            const char* ids[6] = { "low", "lowmid", "presence", "air", "fit", "trim" };
            for (int i = 0; i < 6; ++i) ref[i] = getParam (*p, ids[i]);
            check (p->getLearnStatus() == 2, "round 4 state: direct LEARN applied");

            // All knobs down: bands floored, FIT at 0, trim floored.
            auto d = makeProc (sr, BLK, 2, 2);
            setParam (*d, "low", -15.0f); setParam (*d, "lowmid", -15.0f);
            setParam (*d, "presence", -15.0f); setParam (*d, "air", -15.0f);
            setParam (*d, "fit", 0.0f); setParam (*d, "trim", -12.0f);
            pressLearn (*d, beat, vocal, 12.0, sr, BLK);
            std::printf ("  [round4] all-down LEARN chose: presence %.1f, fit %.1f, trim %.1f\n",
                         getParam (*d, "presence"), getParam (*d, "fit"), getParam (*d, "trim"));
            check (d->getLearnStatus() == 2, "round 4 state: LEARN applies from all-knobs-down");
            check (getParam (*d, "presence") <= -2.5f,
                   "round 4 state: the buried-voice PRESENCE opening survives an all-down start");
            check (getParam (*d, "fit") <= 85.01f, "round 4 state: FIT cap holds from all-knobs-down");

            // Restored: save the direct landing, restore into a
            // fresh processor, press LEARN again - same answer.
            juce::MemoryBlock st;
            p->getStateInformation (st);
            auto q = makeProc (sr, BLK, 2, 2);
            q->setStateInformation (st.getData(), (int) st.getSize());
            pressLearn (*q, beat, vocal, 12.0, sr, BLK);
            bool same = q->getLearnStatus() == 2;
            for (int i = 0; i < 6; ++i)
                if (std::abs (getParam (*q, ids[i]) - ref[i]) > 0.75f) same = false;
            check (same, "round 4 state: restored LEARN lands the same buried-voice answer");
        }
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const bool renderOnly = argc > 1 && std::strcmp (argv[1], "render") == 0;
    const bool edgeOnly = argc > 1 && std::strcmp (argv[1], "edgeprobe") == 0;
    const bool gauntletOnly = argc > 1 && std::strcmp (argv[1], "gauntlet") == 0;
    const bool dropinOnly = argc > 1 && std::strcmp (argv[1], "dropin") == 0;
    const bool reproOnly = argc > 1 && std::strcmp (argv[1], "repro") == 0;
    const bool round4Only = argc > 1 && std::strcmp (argv[1], "round4") == 0;
    if (round4Only)
    {
        testFixRound4();
        std::printf ("\n%s (%d failures)\n", failures == 0 ? "ALL PASS" : "FAILURES PRESENT", failures);
        return failures == 0 ? 0 : 1;
    }
    if (renderOnly)
    {
        testEditor();
    }
    else if (edgeOnly)
    {
        testEdgeProbe();
    }
    else if (gauntletOnly)
    {
        testGauntlet();
    }
    else if (dropinOnly)
    {
        testDropIn();
    }
    else if (reproOnly)
    {
        testFixRound2();
    }
    else
    {
        // The core suite runs THREE full passes - one green run is
        // not proof. The real-music drop-in and the soak run once
        // and say so.
        for (int pass = 1; pass <= 3; ++pass)
        {
            std::printf ("\n######## SUITE PASS %d of 3 ########\n", pass);
            testCarve();
            testFitScaling();
            testControls();
            testLearnRefusals();
            testLearnRepeat();
            testStateSafety();
            testBypassFlat();
            testEverywhere();
            testEditor();
            std::printf ("######## PASS %d complete: %d cumulative failures ########\n",
                         pass, failures);
        }
        testFixRound2();
        testGauntlet();
        testDropIn();
        testFixRound4();
        testSoak();
    }
    std::printf ("\n%s (%d failures)\n", failures == 0 ? "ALL PASS" : "FAILURES PRESENT", failures);
    return failures == 0 ? 0 : 1;
}
