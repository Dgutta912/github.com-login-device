// Gutta Golden Ears - workshop test suite (sibling style).
//
// Modes:
//   (none)     full suite x3 passes + stability gates + editor
//              renders + real programme
//   render     editor renders + zoom crops only
//   gauntlet   the spec-lock trainer checks + stability subset
//
// The spec lock (Gutta, 2026-12-09): the trainer must hit the
// numbers in the design exactly - answers 250/1k/4k/8k, SCORE %
// real, XP +100 per correct / +0 per wrong, rank ladder
// Assistant Engineer -> Mix Engineer -> Professional Mix
// Engineer -> Senior Mix Engineer -> Chief Audio Engineer at
// 0/300/800/1500/2500 XP. Section 12 proves every one of them.

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FaceData.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

//==============================================================================
// Audio-thread allocation counter (stability gate): armed only
// around steady-state processBlock calls.
static std::atomic<long> gAllocCount { 0 };
static std::atomic<bool> gAllocArmed { false };

void* operator new (std::size_t n)
{
    if (gAllocArmed.load (std::memory_order_relaxed))
        gAllocCount.fetch_add (1, std::memory_order_relaxed);
    void* p = std::malloc (n);
    if (p == nullptr) throw std::bad_alloc();
    return p;
}
void* operator new[] (std::size_t n) { return operator new (n); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

//==============================================================================
static int failures = 0;
static int checks = 0;

static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::printf ("  FAIL: %s\n", what.toRawUTF8());
    }
}

static std::unique_ptr<GoldenEarsProcessor> makeProc (double sr = 48000.0, int block = 512)
{
    auto p = std::make_unique<GoldenEarsProcessor>();
    p->setPlayConfigDetails (2, 2, sr, block);
    p->prepareToPlay (sr, block);
    return p;
}

static void setParam (GoldenEarsProcessor& p, const char* id, float value)
{
    auto* param = p.getValueTreeState().getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

static float getParam (GoldenEarsProcessor& p, const char* id)
{
    return p.getValueTreeState().getRawParameterValue (id)->load();
}

static void setBool (GoldenEarsProcessor& p, const char* id, bool on)
{
    setParam (p, id, on ? 1.0f : 0.0f);
}

//==============================================================================
// Deterministic test programme (Twin Clip's recipe): bass pulse +
// harmonic stack + noise bursts + slow dynamics, stereo, roughly
// -20 LUFS, peaks around -3 dBFS.
static bool gNoise = true;
static bool gDyn = true;

static float hashNoise (long idx) noexcept
{
    juce::uint32 h = (juce::uint32) idx * 2654435761u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return (float) (h & 0xffffff) / (float) 0xffffff * 2.0f - 1.0f;
}

static void genProgramme (juce::AudioBuffer<float>& buf, double sr, double seconds)
{
    const int n = (int) (sr * seconds);
    buf.setSize (2, n);
    juce::Random rng (12345);
    (void) rng;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        const double beat = std::fmod (t, 0.5);
        const double pulse = std::exp (-beat * 9.0);
        double bass = std::sin (2.0 * M_PI * 55.0 * t) * pulse * 0.55;
        bass += std::sin (2.0 * M_PI * 110.0 * t) * pulse * 0.20;
        double stack = 0.0;
        stack += std::sin (2.0 * M_PI * 220.0 * t) * 0.16;
        stack += std::sin (2.0 * M_PI * 330.0 * t + 0.4) * 0.11;
        stack += std::sin (2.0 * M_PI * 440.0 * t + 1.1) * 0.09;
        stack += std::sin (2.0 * M_PI * 660.0 * t + 2.0) * 0.06;
        stack += std::sin (2.0 * M_PI * 1500.0 * t + 0.7) * 0.035;
        stack += std::sin (2.0 * M_PI * 5000.0 * t + 1.9) * 0.02;
        const double trem = 0.75 + 0.25 * std::sin (2.0 * M_PI * t / 3.7);
        double noise = 0.0;
        if (gNoise)
        {
            const double burst = (std::fmod (t, 1.7) < 0.09) ? 1.0 : 0.15;
            noise = hashNoise (i) * 0.05 * burst;
        }
        const double dyn = gDyn ? (0.55 + 0.45 * std::sin (2.0 * M_PI * t / 7.3)) : 1.0;
        const float l = (float) ((bass + stack * trem + noise) * dyn);
        const float r = (float) ((bass * 0.94 + stack * trem * 0.92 + noise * 0.8) * dyn);
        buf.setSample (0, i, juce::jlimit (-0.98f, 0.98f, l));
        buf.setSample (1, i, juce::jlimit (-0.98f, 0.98f, r));
    }
}

static juce::AudioBuffer<float> renderInto (GoldenEarsProcessor& p,
                                            const juce::AudioBuffer<float>& src,
                                            int blockSize, int startSample = 0, int numSamples = -1)
{
    if (numSamples < 0) numSamples = src.getNumSamples() - startSample;
    juce::AudioBuffer<float> out (src.getNumChannels(), numSamples);
    juce::MidiBuffer midi;
    int done = 0;
    while (done < numSamples)
    {
        const int chunk = juce::jmin (blockSize, numSamples - done);
        juce::AudioBuffer<float> block (src.getNumChannels(), chunk);
        for (int ch = 0; ch < src.getNumChannels(); ++ch)
            block.copyFrom (ch, 0, src, ch, startSample + done, chunk);
        p.processBlock (block, midi);
        for (int ch = 0; ch < src.getNumChannels(); ++ch)
            out.copyFrom (ch, done, block, ch, 0, chunk);
        done += chunk;
    }
    return out;
}

//==============================================================================
// Independent BS.1770 LUFS meter (harness-owned, FIT/Twin Clip
// recipe) and a 4x polyphase true-peak meter.
struct KFilter
{
    double b0s=1,b1s=0,b2s=0,a1s=0,a2s=0, b0h=1,b1h=0,b2h=0,a1h=0,a2h=0;
    double x1[2]{},x2[2]{},y1a[2]{},y2a[2]{},y1b[2]{},y2b[2]{},y1c[2]{},y2c[2]{};
    void prepare (double sr)
    {
        const double pi = M_PI;
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554193;
        const double K = std::tan (pi * f0 / sr), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        b0s = (Vh + Vb * K / Q + K * K) / a0; b1s = 2.0 * (K * K - Vh) / a0; b2s = (Vh - Vb * K / Q + K * K) / a0;
        a1s = 2.0 * (K * K - 1.0) / a0; a2s = (1.0 - K / Q + K * K) / a0;
        const double f1 = 38.13547087602444, Q1 = 0.5003270373238773;
        const double K1 = std::tan (pi * f1 / sr), d = 1.0 + K1 / Q1 + K1 * K1;
        b0h = 1.0; b1h = -2.0; b2h = 1.0;
        a1h = 2.0 * (K1 * K1 - 1.0) / d; a2h = (1.0 - K1 / Q1 + K1 * K1) / d;
    }
    double process (int ch, double x)
    {
        const double y1 = b0s * x + b1s * x1[ch] + b2s * x2[ch] - a1s * y1a[ch] - a2s * y2a[ch];
        x2[ch] = x1[ch]; x1[ch] = x; y2a[ch] = y1a[ch]; y1a[ch] = y1;
        const double y = b0h * y1 + b1h * y1b[ch] + b2h * y2b[ch] - a1h * y1c[ch] - a2h * y2c[ch];
        y2b[ch] = y1b[ch]; y1b[ch] = y1; y2c[ch] = y1c[ch]; y1c[ch] = y;
        return y;
    }
};

static float measureLufs (const juce::AudioBuffer<float>& buf, double sr)
{
    KFilter k; k.prepare (sr);
    double sum = 0.0; long count = 0;
    for (int i = 0; i < buf.getNumSamples(); ++i)
    {
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            const double w = k.process (ch, buf.getSample (ch, i));
            sum += w * w;
        }
        ++count;
    }
    if (count == 0) return -70.0f;
    return (float) (-0.691 + 10.0 * std::log10 (juce::jmax (sum / count, 1.0e-12)));
}

static float truePeakDb (const juce::AudioBuffer<float>& buf, double sr)
{
    (void) sr;
    static double kern[4][64];
    static bool built = false;
    if (! built)
    {
        built = true;
        auto besselI0 = [] (double x)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 30; ++k) { term *= (x * x) / (4.0 * k * k); sum += term; if (term < 1e-12 * sum) break; }
            return sum;
        };
        for (int p = 0; p < 4; ++p)
        {
            double sum = 0.0;
            for (int k = -32; k < 32; ++k)
            {
                const double x = k + p / 4.0;
                const double sinc = (std::abs (x) < 1e-9) ? 1.0 : std::sin (M_PI * x) / (M_PI * x);
                const double r = x / 32.0;
                const double w = (std::abs (r) >= 1.0) ? 0.0 : besselI0 (8.0 * std::sqrt (1.0 - r * r)) / besselI0 (8.0);
                kern[p][k + 32] = sinc * w; sum += kern[p][k + 32];
            }
            for (int k = 0; k < 64; ++k) kern[p][k] /= sum;
        }
    }
    double peak = 0.0;
    const int n = buf.getNumSamples();
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
    {
        const float* d = buf.getReadPointer (ch);
        for (int i = 0; i < n; ++i)
            peak = juce::jmax (peak, (double) std::abs (d[i]));
        for (int i = 32; i < n - 32; ++i)
            for (int p = 1; p < 4; ++p)
            {
                double acc = 0.0;
                for (int k = -32; k < 32; ++k) acc += kern[p][k + 32] * d[i - k];
                peak = juce::jmax (peak, std::abs (acc));
            }
    }
    return (float) (20.0 * std::log10 (juce::jmax (peak, 1.0e-9)));
}

static float samplePeakDb (const juce::AudioBuffer<float>& buf)
{
    float peak = 0.0f;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        for (int i = 0; i < buf.getNumSamples(); ++i)
            peak = juce::jmax (peak, std::abs (buf.getSample (ch, i)));
    return juce::Decibels::gainToDecibels (peak);
}

static int countNonFinite (const juce::AudioBuffer<float>& buf)
{
    int bad = 0;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        for (int i = 0; i < buf.getNumSamples(); ++i)
            if (! std::isfinite (buf.getSample (ch, i))) ++bad;
    return bad;
}

static float rmsDb (const juce::AudioBuffer<float>& buf, int start = 0, int num = -1)
{
    if (num < 0) num = buf.getNumSamples() - start;
    double sum = 0.0;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        for (int i = start; i < start + num; ++i)
            sum += (double) buf.getSample (ch, i) * buf.getSample (ch, i);
    return (float) (10.0 * std::log10 (juce::jmax (sum / juce::jmax (num * buf.getNumChannels(), 1), 1.0e-12)));
}

// Band energy via two cascaded RBJ bandpasses (independent of the
// processor's own code, same cookbook family).
static float bandRmsDb (const juce::AudioBuffer<float>& buf, double sr, double freq, double q = 1.1)
{
    struct BQ { double b0=1,b1=0,b2=0,a1=0,a2=0, x1=0,x2=0,y1=0,y2=0;
        double process (double x) { const double y = b0*x + b1*x1 + b2*x2 - a1*y1 - a2*y2; x2=x1; x1=x; y2=y1; y1=y; return y; } };
    auto makeBp = [sr, freq, q] (BQ& b)
    {
        const double w0 = 2.0 * M_PI * juce::jmin (freq, sr * 0.45) / sr;
        const double cw = std::cos (w0), sw = std::sin (w0);
        const double alpha = sw / (2.0 * q), a0 = 1.0 + alpha;
        b.b0 = alpha / a0; b.b1 = 0.0; b.b2 = -alpha / a0; b.a1 = -2.0 * cw / a0; b.a2 = (1.0 - alpha) / a0;
    };
    BQ f1[2], f2[2];
    for (int ch = 0; ch < 2; ++ch) { makeBp (f1[ch]); makeBp (f2[ch]); }
    const int n = buf.getNumSamples();
    const int skip = juce::jmin (n / 4, (int) (sr * 0.25));
    double sum = 0.0; long count = 0;
    for (int i = 0; i < n; ++i)
        for (int ch = 0; ch < juce::jmin (buf.getNumChannels(), 2); ++ch)
        {
            const double y = f2[ch].process (f1[ch].process (buf.getSample (ch, i)));
            if (i >= skip) { sum += y * y; ++count; }
        }
    return (float) (10.0 * std::log10 (juce::jmax (sum / juce::jmax (count, 1L), 1.0e-12)));
}

static void makeSine (juce::AudioBuffer<float>& buf, double sr, double freq, float ampDb, double seconds)
{
    const int n = (int) (sr * seconds);
    buf.setSize (2, n);
    const float amp = juce::Decibels::decibelsToGain (ampDb);
    for (int i = 0; i < n; ++i)
    {
        const float v = amp * (float) std::sin (2.0 * M_PI * freq * i / sr);
        buf.setSample (0, i, v); buf.setSample (1, i, v);
    }
}

// Synthetic voice model (Twin Clip's): harmonic stack, syllabic
// envelope, phrase gaps. Labelled synthetic - the real takes are
// covered in the real-programme section.
static void voiceSample (juce::AudioBuffer<float>& buf, double sr, float f0, double seconds, float levelDb = -14.0f)
{
    const int n = (int) (sr * seconds);
    buf.setSize (2, n);
    const float amp = juce::Decibels::decibelsToGain (levelDb);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        const double syll = 0.55 + 0.45 * std::sin (2.0 * M_PI * 4.3 * t);
        const double phrase = (std::fmod (t, 2.6) < 1.9) ? 1.0 : 0.05;
        double v = 0.0;
        for (int h = 1; h <= 9; ++h)
            v += std::sin (2.0 * M_PI * f0 * h * t + h * 0.7) * (0.55 / h) * (h % 2 == 0 ? 0.7 : 1.0);
        v *= amp * syll * phrase * 0.6;
        buf.setSample (0, i, (float) v);
        buf.setSample (1, i, (float) (v * 0.95));
    }
}

static bool loadWav (const juce::String& path, juce::AudioBuffer<float>& out, double& srOut)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::File f (path);
    if (! f.existsAsFile()) return false;
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
    if (reader == nullptr || reader->lengthInSamples <= 0) return false;
    srOut = reader->sampleRate;
    const int srcCh = (int) juce::jmin (reader->numChannels, 2u);
    out.setSize (2, (int) reader->lengthInSamples);
    out.clear();
    reader->read (&out, 0, (int) reader->lengthInSamples, 0, true, srcCh > 1);
    if (srcCh == 1) out.copyFrom (1, 0, out, 0, 0, out.getNumSamples());
    return true;
}

static juce::AudioBuffer<float> windowOf (const juce::AudioBuffer<float>& src, int start, int num)
{
    juce::AudioBuffer<float> out (src.getNumChannels(), num);
    for (int ch = 0; ch < src.getNumChannels(); ++ch)
        out.copyFrom (ch, 0, src, ch, start, num);
    return out;
}

static int loudestWindowStart (const juce::AudioBuffer<float>& buf, double sr, double seconds)
{
    const int win = (int) (sr * seconds);
    int best = 0; float bestRms = -120.0f;
    for (int start = 0; start + win <= buf.getNumSamples(); start += (int) (sr * 2.0))
    {
        const float r = rmsDb (buf, start, win);
        if (r > bestRms) { bestRms = r; best = start; }
    }
    return best;
}

//==============================================================================
static void setAllOff (GoldenEarsProcessor& p)
{
    setParam (p, "eqlow", 0.0f); setParam (p, "eqmid", 0.0f);
    setParam (p, "eqhigh", 0.0f); setParam (p, "air", 0.0f);
    setParam (p, "comp", 0.0f); setParam (p, "sat", 0.0f);
    setParam (p, "clip", 0.0f); setParam (p, "output", 0.0f);
}

static void testCeiling()
{
    std::printf ("[1] Ceiling held: defaults + knob abuse\n");
    juce::AudioBuffer<float> prog;
    genProgramme (prog, 48000.0, 8.0);
    {
        auto p = makeProc();
        auto out = renderInto (*p, prog, 512);
        const float tp = truePeakDb (out, 48000.0);
        std::printf ("    defaults: TP %.2f dBTP\n", tp);
        check (countNonFinite (out) == 0, "ceiling render finite");
        check (tp <= GoldenEarsProcessor::lockedCeilingDb + 0.06f, "defaults TP <= -1 dBTP");
    }
    {
        auto p = makeProc();
        setParam (*p, "eqlow", 12.0f); setParam (*p, "eqmid", 12.0f);
        setParam (*p, "eqhigh", 12.0f); setParam (*p, "air", 12.0f);
        setParam (*p, "comp", 100.0f); setParam (*p, "sat", 100.0f);
        setParam (*p, "clip", 100.0f); setParam (*p, "output", 12.0f);
        auto out = renderInto (*p, prog, 512);
        const float tp = truePeakDb (out, 48000.0);
        std::printf ("    all maxed: TP %.2f dBTP\n", tp);
        check (countNonFinite (out) == 0, "abuse render finite");
        check (tp <= GoldenEarsProcessor::lockedCeilingDb + 0.06f, "all-maxed TP <= -1 dBTP");
    }
    {
        // Hot tonal stack (the intersample worst case family).
        juce::AudioBuffer<float> hot (2, 48000 * 2);
        for (int i = 0; i < hot.getNumSamples(); ++i)
        {
            const double t = i / 48000.0;
            float v = 0.45f * (float) std::sin (2.0 * M_PI * 1000.0 * t)
                    + 0.35f * (float) std::sin (2.0 * M_PI * 3170.0 * t + 0.9)
                    + 0.30f * (float) std::sin (2.0 * M_PI * 6310.0 * t + 2.1);
            hot.setSample (0, i, v); hot.setSample (1, i, v * 0.97f);
        }
        auto p = makeProc();
        setAllOff (*p);
        auto out = renderInto (*p, hot, 512);
        const float tp = truePeakDb (out, 48000.0);
        std::printf ("    hot tonal (all-off): TP %.2f dBTP\n", tp);
        check (tp <= GoldenEarsProcessor::lockedCeilingDb + 0.06f, "hot tonal TP <= -1 dBTP");
    }
}

static void testBitIdentical()
{
    std::printf ("[2] All-off + bypass bit-identity\n");
    juce::AudioBuffer<float> prog;
    genProgramme (prog, 48000.0, 4.0);
    prog.applyGain (0.30f); // peaks ~-13 dBFS: nothing in the safety path may engage
    {
        auto p = makeProc();
        setAllOff (*p);
        p->prepareToPlay (48000.0, 512); // settle: the all-off state is entered before playback
        auto out = renderInto (*p, prog, 512);
        const int lat = GoldenEarsProcessor::catcherLatency;
        bool ok = true;
        for (int i = 0; i < lat; ++i)
            if (out.getSample (0, i) != 0.0f || out.getSample (1, i) != 0.0f) ok = false;
        check (ok, "catcher priming is silence");
        bool same = true;
        for (int ch = 0; ch < 2; ++ch)
            if (std::memcmp (out.getReadPointer (ch) + lat, prog.getReadPointer (ch),
                             (size_t) (prog.getNumSamples() - lat) * sizeof (float)) != 0)
                same = false;
        check (same, "all-off render is the input delayed by exactly the reported latency");
        check (p->getLatencySamples() == lat, "reported latency is the catcher latency");
    }
    {
        auto p = makeProc();
        setParam (*p, "eqlow", 9.0f); setParam (*p, "sat", 80.0f); setParam (*p, "comp", 90.0f);
        setBool (*p, "bypass", true);
        auto out = renderInto (*p, prog, 512);
        bool same = true;
        for (int ch = 0; ch < 2; ++ch)
            if (std::memcmp (out.getReadPointer (ch), prog.getReadPointer (ch),
                             (size_t) prog.getNumSamples() * sizeof (float)) != 0)
                same = false;
        check (same, "bypass is bit-identical, no delay, no processing");
    }
}

static void testEq()
{
    std::printf ("[3] EQ bands measurable + drawn curve is the heard curve\n");
    struct BandCase { const char* id; double freq; float gain; };
    // Shelves are measured on their plateau (at the corner
    // frequency a shelf reads ~half its gain by design).
    const BandCase cases[4] = { { "eqlow", 50.0, 6.0f }, { "eqmid", 900.0, 6.0f },
                                { "eqhigh", 3200.0, -6.0f }, { "air", 16000.0, 6.0f } };
    for (auto& c : cases)
    {
        juce::AudioBuffer<float> sine;
        makeSine (sine, 48000.0, c.freq, -18.0f, 1.5);
        auto p = makeProc();
        setAllOff (*p);
        setParam (*p, c.id, c.gain);
        auto out = renderInto (*p, sine, 512);
        const int tail = 48000 / 2;
        const float diff = rmsDb (out, out.getNumSamples() - tail, tail)
                         - rmsDb (sine, sine.getNumSamples() - tail, tail);
        std::printf ("    %s %+0.1f dB @ %.0f Hz: measured %+0.2f dB\n", c.id, c.gain, c.freq, diff);
        check (std::abs (diff - c.gain) < 1.0f, juce::String (c.id) + " moves its band by the dialled amount");
    }
    // Swept honesty: measured gain vs eqResponseDb at 9 freqs.
    auto p = makeProc();
    setAllOff (*p);
    setParam (*p, "eqlow", 5.0f); setParam (*p, "eqmid", -4.0f);
    setParam (*p, "eqhigh", 3.0f); setParam (*p, "air", 2.0f);
    const double freqs[9] = { 100, 150, 400, 900, 2000, 3200, 6000, 10000, 14000 };
    for (double f : freqs)
    {
        juce::AudioBuffer<float> sine;
        makeSine (sine, 48000.0, f, -18.0f, 1.2);
        // Fresh strip state per freq so biquad tails don't leak.
        p->prepareToPlay (48000.0, 512);
        auto out = renderInto (*p, sine, 512);
        const int tail = 48000 / 2;
        const float measured = rmsDb (out, out.getNumSamples() - tail, tail)
                             - rmsDb (sine, sine.getNumSamples() - tail, tail);
        const float drawn = GoldenEarsProcessor::eqResponseDb (5.0f, -4.0f, 3.0f, 2.0f, 48000.0, f);
        std::printf ("    sweep %.0f Hz: measured %+0.2f, curve %+0.2f\n", f, measured, drawn);
        check (std::abs (measured - drawn) < 1.0f, "drawn EQ curve matches heard response @ " + juce::String (f));
    }
    // EQ MACRO (standards fix): the design's single EQ knob
    // scales the balance - -12 flat, 0 exact, +12 double.
    {
        auto measureLow = [] (float eqVal)
        {
            juce::AudioBuffer<float> sine;
            makeSine (sine, 48000.0, 50.0, -18.0f, 1.5);
            auto pp = makeProc();
            setAllOff (*pp);
            setParam (*pp, "eqlow", 6.0f);
            setParam (*pp, "eq", eqVal);
            auto out = renderInto (*pp, sine, 512);
            const int tail = 48000 / 2;
            return rmsDb (out, out.getNumSamples() - tail, tail)
                 - rmsDb (sine, sine.getNumSamples() - tail, tail);
        };
        const float mFlat = measureLow (-12.0f), mMid = measureLow (0.0f), mFull = measureLow (12.0f);
        std::printf ("    EQ macro on +6 balance: eq -12 -> %+0.2f, eq 0 -> %+0.2f, eq +12 -> %+0.2f dB\n",
                     mFlat, mMid, mFull);
        check (std::abs (mFlat) < 0.4f, "EQ knob at -12 flattens the balance completely");
        check (std::abs (mMid - 6.0f) < 1.0f, "EQ knob at 0 is the balance exactly");
        check (std::abs (mFull - 12.0f) < 1.5f, "EQ knob at +12 doubles the balance");
    }
}

static void testComp()
{
    std::printf ("[4] COMP: truthful GR, FET vs OPTO measurably differ\n");
    juce::AudioBuffer<float> prog;
    genProgramme (prog, 48000.0, 6.0);
    prog.applyGain (1.6f); // hot programme so the comp has work
    auto renderPollGr = [] (GoldenEarsProcessor& p, const juce::AudioBuffer<float>& src, float& grMax)
    {
        grMax = 0.0f;
        juce::AudioBuffer<float> out (src.getNumChannels(), src.getNumSamples());
        juce::MidiBuffer midi;
        int done = 0;
        while (done < src.getNumSamples())
        {
            const int chunk = juce::jmin (512, src.getNumSamples() - done);
            juce::AudioBuffer<float> block (2, chunk);
            for (int ch = 0; ch < 2; ++ch) block.copyFrom (ch, 0, src, ch, done, chunk);
            p.processBlock (block, midi);
            grMax = juce::jmax (grMax, p.getGrDb());
            for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, done, block, ch, 0, chunk);
            done += chunk;
        }
        return out;
    };
    float gr0 = 0.0f, grFet = 0.0f, grOpto = 0.0f;
    juce::AudioBuffer<float> outFet, outOpto;
    {
        auto p = makeProc(); setAllOff (*p); setParam (*p, "comp", 0.0f);
        renderPollGr (*p, prog, gr0); // settle pass (knob smoothing lands)
        renderPollGr (*p, prog, gr0);
        check (gr0 == 0.0f, "comp at 0 shows exactly 0 dB GR on hot programme");
    }
    {
        auto p = makeProc(); setAllOff (*p); setParam (*p, "comp", 80.0f); setParam (*p, "compmode", 0.0f);
        renderPollGr (*p, prog, grFet);
        outFet = renderPollGr (*p, prog, grFet);
    }
    {
        auto p = makeProc(); setAllOff (*p); setParam (*p, "comp", 80.0f); setParam (*p, "compmode", 1.0f);
        renderPollGr (*p, prog, grOpto);
        outOpto = renderPollGr (*p, prog, grOpto);
    }
    std::printf ("    GR max: FET %.2f dB, OPTO %.2f dB\n", grFet, grOpto);
    check (grFet > 3.0f, "FET comp at 80 really reduces gain (>3 dB GR)");
    check (grOpto > 1.5f, "OPTO comp at 80 really reduces gain (>1.5 dB GR)");
    double diffSum = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < outFet.getNumSamples(); ++i)
        {
            const double d = outFet.getSample (ch, i) - outOpto.getSample (ch, i);
            diffSum += d * d;
        }
    const float diffRms = (float) (10.0 * std::log10 (diffSum / (outFet.getNumSamples() * 2) + 1.0e-12));
    std::printf ("    FET-vs-OPTO output difference RMS: %.1f dBFS\n", diffRms);
    check (diffRms > -45.0f, "FET and OPTO produce measurably different audio");
}

static double goertzelMag (const juce::AudioBuffer<float>& buf, double sr, double freq, int start, int num)
{
    double re = 0.0, im = 0.0;
    for (int i = 0; i < num; ++i)
    {
        const double ph = 2.0 * M_PI * freq * i / sr;
        const double v = buf.getSample (0, start + i);
        re += v * std::cos (ph); im -= v * std::sin (ph);
    }
    return std::sqrt (re * re + im * im) / num * 2.0;
}

static void testSat()
{
    std::printf ("[5] SAT: measurable harmonic change\n");
    juce::AudioBuffer<float> sine;
    makeSine (sine, 48000.0, 200.0, -12.0f, 2.0);
    auto thd = [&] (float satAmt)
    {
        auto p = makeProc(); setAllOff (*p); setParam (*p, "sat", satAmt);
        auto out = renderInto (*p, sine, 512);
        const int start = 48000, num = 48000;
        const double h1 = goertzelMag (out, 48000.0, 200.0, start, num);
        double harm = 0.0;
        for (int h = 2; h <= 6; ++h)
        {
            const double m = goertzelMag (out, 48000.0, 200.0 * h, start, num);
            harm += m * m;
        }
        return (float) (std::sqrt (harm) / juce::jmax (h1, 1.0e-9));
    };
    const float thd0 = thd (0.0f), thd80 = thd (80.0f);
    std::printf ("    THD: sat 0 = %.4f%%, sat 80 = %.2f%%\n", thd0 * 100.0f, thd80 * 100.0f);
    check (thd0 < 0.003f, "sat at 0 is clean (<0.3% THD)");
    check (thd80 > 0.02f, "sat at 80 adds real harmonics (>2% THD)");
}

static void testClip()
{
    std::printf ("[6] CLIP: tames peaks, ceiling still held\n");
    juce::AudioBuffer<float> prog;
    genProgramme (prog, 48000.0, 6.0);
    auto render = [&] (float clipAmt)
    {
        auto p = makeProc(); setAllOff (*p); setParam (*p, "clip", clipAmt);
        p->prepareToPlay (48000.0, 512);
        return renderInto (*p, prog, 512);
    };
    auto out0 = render (0.0f);
    auto out80 = render (80.0f);
    const float pk0 = samplePeakDb (out0), pk80 = samplePeakDb (out80);
    const float crest0 = pk0 - rmsDb (out0), crest80 = pk80 - rmsDb (out80);
    std::printf ("    clip 0: peak %.2f crest %.2f | clip 80: peak %.2f crest %.2f\n",
                 pk0, crest0, pk80, crest80);
    check (pk80 < pk0 - 0.3f, "clip at 80 pulls the sample peak down");
    check (crest80 < crest0 - 0.3f, "clip at 80 reduces the crest factor (density up)");
    check (truePeakDb (out80, 48000.0) <= GoldenEarsProcessor::lockedCeilingDb + 0.06f,
           "clipped render still under the ceiling");
}

static void testControls()
{
    std::printf ("[7] Every strip control moves the sound (APVTS route)\n");
    juce::AudioBuffer<float> prog;
    genProgramme (prog, 48000.0, 4.0);
    struct Case { const char* id; float extreme; };
    const Case cases[8] = { { "eqlow", 10.0f }, { "eqmid", -10.0f }, { "eqhigh", 10.0f },
                            { "air", 10.0f }, { "comp", 90.0f }, { "sat", 90.0f },
                            { "clip", 90.0f }, { "output", -8.0f } };
    auto baseRender = [&]
    {
        auto p = makeProc(); setAllOff (*p);
        return renderInto (*p, prog, 512);
    };
    const auto base = baseRender();
    for (auto& c : cases)
    {
        auto p = makeProc(); setAllOff (*p); setParam (*p, c.id, c.extreme);
        // The clipper only touches what crosses its threshold:
        // give its case a hotter programme so the difference is
        // measured where the stage actually works.
        juce::AudioBuffer<float> src = prog;
        juce::AudioBuffer<float> baseRef = base;
        if (juce::String (c.id) == "clip")
        {
            src.applyGain (1.5f);
            auto pb = makeProc(); setAllOff (*pb);
            baseRef = renderInto (*pb, src, 512);
        }
        auto out = renderInto (*p, src, 512);
        double diffSum = 0.0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < out.getNumSamples(); ++i)
            {
                const double d = out.getSample (ch, i) - baseRef.getSample (ch, i);
                diffSum += d * d;
            }
        const float diffRms = (float) (10.0 * std::log10 (diffSum / (out.getNumSamples() * 2) + 1.0e-12));
        std::printf ("    %s -> %.0f: diff RMS %.1f dBFS\n", c.id, c.extreme, diffRms);
        check (diffRms > -50.0f, juce::String (c.id) + " audibly changes the output");
        check (countNonFinite (out) == 0, juce::String (c.id) + " render finite");
    }
    // Output trim exactness.
    juce::AudioBuffer<float> quiet;
    genProgramme (quiet, 48000.0, 3.0);
    quiet.applyGain (0.3f);
    auto r0 = [&] { auto p = makeProc(); setAllOff (*p); return renderInto (*p, quiet, 512); }();
    auto r6 = [&] { auto p = makeProc(); setAllOff (*p); setParam (*p, "output", 6.0f); return renderInto (*p, quiet, 512); }();
    const int lat = GoldenEarsProcessor::catcherLatency;
    const float d = rmsDb (r6, lat + 4800, 48000) - rmsDb (r0, lat + 4800, 48000);
    std::printf ("    output +6 dB measures %+0.2f dB\n", d);
    check (std::abs (d - 6.0f) < 0.3f, "output trim is exact");
}

static void testLearn()
{
    std::printf ("[8] LEARN: absolute landings from any start, no stacking\n");
    juce::AudioBuffer<float> prog;
    genProgramme (prog, 48000.0, 12.0);
    auto runLearn = [&] (GoldenEarsProcessor& p, const juce::AudioBuffer<float>& src)
    {
        setBool (p, "learn", true);
        renderInto (p, src, 512);
    };
    auto landing = [] (GoldenEarsProcessor& p)
    {
        std::array<float, GoldenEarsProcessor::numLearnKnobs> v {};
        for (int k = 0; k < GoldenEarsProcessor::numLearnKnobs; ++k)
            v[(size_t) k] = getParam (p, GoldenEarsProcessor::learnKnobIds[k]);
        return v;
    };
    // Start A: factory defaults.
    auto pA = makeProc();
    runLearn (*pA, prog);
    check (pA->getLearnStatus() == 2, "LEARN from defaults finishes (status 2)");
    const auto landA = landing (*pA);
    // Start B: everything down.
    auto pB = makeProc();
    setParam (*pB, "eqlow", -12.0f); setParam (*pB, "eqmid", -12.0f);
    setParam (*pB, "eqhigh", -12.0f); setParam (*pB, "air", -12.0f);
    setParam (*pB, "comp", 0.0f); setParam (*pB, "sat", 0.0f);
    setParam (*pB, "clip", 0.0f); setParam (*pB, "output", -12.0f);
    setParam (*pB, "eq", -12.0f);
    runLearn (*pB, prog);
    const auto landB = landing (*pB);
    // Start C: everything maxed.
    auto pC = makeProc();
    setParam (*pC, "eqlow", 12.0f); setParam (*pC, "eqmid", 12.0f);
    setParam (*pC, "eqhigh", 12.0f); setParam (*pC, "air", 12.0f);
    setParam (*pC, "comp", 100.0f); setParam (*pC, "sat", 100.0f);
    setParam (*pC, "clip", 100.0f); setParam (*pC, "output", 12.0f);
    setParam (*pC, "eq", 12.0f);
    runLearn (*pC, prog);
    const auto landC = landing (*pC);
    std::printf ("    landings: A [%.1f %.1f %.1f %.1f | %.0f %.0f %.0f | %+.1f | eq %+.1f]  C [%.1f %.1f %.1f %.1f | %.0f %.0f %.0f | %+.1f | eq %+.1f]\n",
                 landA[0], landA[1], landA[2], landA[3], landA[4], landA[5], landA[6], landA[7], landA[8],
                 landC[0], landC[1], landC[2], landC[3], landC[4], landC[5], landC[6], landC[7], landC[8]);
    check (std::abs (landA[8]) < 0.15f, "LEARN lands the EQ face knob on 0 (balance is the effective curve)");
    for (int k = 0; k < GoldenEarsProcessor::numLearnKnobs; ++k)
    {
        check (std::abs (landA[(size_t) k] - landB[(size_t) k]) < 0.15f,
               juce::String (GoldenEarsProcessor::learnKnobIds[k]) + " landing identical from all-down start");
        check (std::abs (landA[(size_t) k] - landC[(size_t) k]) < 0.15f,
               juce::String (GoldenEarsProcessor::learnKnobIds[k]) + " landing identical from all-maxed start");
    }
    // Post-LEARN precision: the window LEARN actually heard,
    // rendered with the learned settings, must sit on -14.
    {
        auto heard = windowOf (prog, 0, 48000 * 3);
        auto outHeard = renderInto (*pA, heard, 512);
        const float lufsHeard = measureLufs (outHeard, 48000.0);
        std::printf ("    post-LEARN heard window: %.2f LUFS\n", lufsHeard);
        check (std::abs (lufsHeard - (-14.0f)) < 1.2f,
               "post-LEARN heard window within 1.2 LU of -14 (the solve is exact on what it heard)");
    }
    // Continuation over the full programme: this generator's
    // window LUFS varies by ~2.8 dB between 3 s and 12 s windows
    // (measured), so the honest gate is the neighbourhood, and
    // the ceiling is absolute.
    {
        auto out = renderInto (*pA, prog, 512);
        const float lufs = measureLufs (out, 48000.0);
        const float tp = truePeakDb (out, 48000.0);
        std::printf ("    post-LEARN full programme: %.2f LUFS, TP %.2f\n", lufs, tp);
        check (std::abs (lufs - (-14.0f)) < 2.6f, "post-LEARN full programme in the -14 neighbourhood");
        check (tp <= GoldenEarsProcessor::lockedCeilingDb + 0.06f, "post-LEARN TP under ceiling");
    }
    // Repeat press: identical landing (no stacking).
    runLearn (*pA, prog);
    const auto landA2 = landing (*pA);
    for (int k = 0; k < GoldenEarsProcessor::numLearnKnobs; ++k)
        check (std::abs (landA[(size_t) k] - landA2[(size_t) k]) < 0.15f,
               juce::String (GoldenEarsProcessor::learnKnobIds[k]) + " second LEARN press lands the same (no stacking)");
    // LEARN never switches the comp model.
    {
        auto p = makeProc();
        setParam (*p, "compmode", 1.0f);
        runLearn (*p, prog);
        check (getParam (*p, "compmode") == 1.0f, "LEARN leaves the comp mode the user picked");
    }
    // Silence: nothing heard, nothing applied.
    {
        auto p = makeProc();
        juce::AudioBuffer<float> silence (2, 48000 * 11);
        silence.clear();
        const float before = getParam (*p, "eqlow");
        setBool (*p, "learn", true);
        renderInto (*p, silence, 512);
        check (p->getLearnStatus() == 3, "LEARN on silence reports nothing-heard");
        check (getParam (*p, "eqlow") == before && getParam (*p, "comp") == 25.0f,
               "LEARN on silence changes nothing");
    }
    // User grab wins mid-glide.
    {
        auto p = makeProc();
        setBool (*p, "learn", true);
        juce::MidiBuffer midi;
        int blocks = 0;
        bool grabbed = false;
        juce::AudioBuffer<float> chunk (2, 512);
        while (blocks < 800)
        {
            for (int ch = 0; ch < 2; ++ch)
                chunk.copyFrom (ch, 0, prog, ch, (blocks * 512) % (prog.getNumSamples() - 512), 512);
            p->processBlock (chunk, midi);
            ++blocks;
            if (! grabbed && p->consumeLearnAutoFinalized())
            {
                setParam (*p, "eqlow", -7.0f);
                grabbed = true;
            }
            if (grabbed && blocks > 500) break;
        }
        check (grabbed, "LEARN finalized during grab test");
        check (std::abs (getParam (*p, "eqlow") - (-7.0f)) < 0.3f,
               "user grab mid-glide wins (eqlow stays where the user put it)");
    }
}

static void testPresets()
{
    std::printf ("[9] Presets: names, table, clean renders\n");
    const char* expected[GoldenEarsProcessor::numPresets] =
        { "GUTTA First Lesson", "GUTTA Vocal Polish", "GUTTA Radio Ready", "GUTTA Warm Up", "GUTTA Full Send" };
    for (int i = 0; i < GoldenEarsProcessor::numPresets; ++i)
        check (juce::String (GoldenEarsProcessor::presetName (i)) == juce::String (expected[i]),
               "preset name " + juce::String (i) + " exact");
    juce::AudioBuffer<float> prog;
    genProgramme (prog, 48000.0, 3.0);
    for (int i = 0; i < GoldenEarsProcessor::numPresets; ++i)
    {
        auto p = makeProc();
        p->applyPreset (i);
        check (p->getCurrentPreset() == i, "current preset index tracks applyPreset");
        auto out = renderInto (*p, prog, 512);
        check (countNonFinite (out) == 0, "preset render finite");
        check (rmsDb (out) > -60.0f, "preset render is not silent");
        check (truePeakDb (out, 48000.0) <= GoldenEarsProcessor::lockedCeilingDb + 0.06f,
               "preset render under ceiling");
    }
    // The default preset restores its exact table values.
    auto p = makeProc();
    setParam (*p, "eqlow", -9.0f);
    setParam (*p, "eq", 8.0f);
    p->applyPreset (0);
    check (getParam (*p, "eqlow") == 0.0f && getParam (*p, "eqhigh") == 1.0f
           && getParam (*p, "comp") == 25.0f && getParam (*p, "clip") == 20.0f,
           "GUTTA First Lesson applies its table exactly");
    check (getParam (*p, "eq") == 0.0f, "preset centres the EQ face knob (balance unscaled)");
}

static void testAB()
{
    std::printf ("[10] A-B compare: round trip is exact\n");
    juce::AudioBuffer<float> prog;
    genProgramme (prog, 48000.0, 3.0);
    auto p = makeProc();
    setParam (*p, "eqlow", 5.0f); setParam (*p, "sat", 60.0f); setParam (*p, "output", -3.0f);
    setParam (*p, "eq", 6.0f);
    p->prepareToPlay (48000.0, 512);
    auto renderA = renderInto (*p, prog, 512);
    p->toggleAB();
    check (p->isShowingB(), "toggle shows B");
    setParam (*p, "eqlow", -4.0f); setParam (*p, "sat", 5.0f); setParam (*p, "output", 2.0f);
    setParam (*p, "eq", -6.0f);
    p->toggleAB();
    check (! p->isShowingB(), "toggle returns to A");
    check (std::abs (getParam (*p, "eqlow") - 5.0f) < 0.001f
           && std::abs (getParam (*p, "sat") - 60.0f) < 0.001f
           && std::abs (getParam (*p, "eq") - 6.0f) < 0.001f
           && std::abs (getParam (*p, "output") - (-3.0f)) < 0.001f,
           "A settings restored exactly after the round trip");
    p->prepareToPlay (48000.0, 512);
    auto renderA2 = renderInto (*p, prog, 512);
    bool same = true;
    for (int ch = 0; ch < 2; ++ch)
        if (std::memcmp (renderA.getReadPointer (ch), renderA2.getReadPointer (ch),
                         (size_t) prog.getNumSamples() * sizeof (float)) != 0)
            same = false;
    check (same, "A render after round trip is bit-identical");
}

//==============================================================================
static void testState()
{
    std::printf ("[11] State: extreme restores, mid-round restore, NaN poison, retention\n");
    juce::AudioBuffer<float> prog;
    genProgramme (prog, 48000.0, 3.0);
    // Build a state worth restoring: preset 2, distinctive
    // settings, 3 correct answers banked, a round live.
    juce::MemoryBlock saved;
    int savedBand = -1;
    {
        auto p = makeProc();
        p->applyPreset (2);
        setParam (*p, "eqlow", 7.0f);
        juce::AudioBuffer<float> tiny (2, 256);
        tiny.clear();
        juce::MidiBuffer midi;
        for (int r = 0; r < 3; ++r)
        {
            setBool (*p, "trainstart", true);
            p->processBlock (tiny, midi);
            setParam (*p, "trainguess", (float) (p->getTrainBand() + 1));
            p->processBlock (tiny, midi);
        }
        setBool (*p, "trainstart", true);
        p->processBlock (tiny, midi);
        savedBand = p->getTrainBand();
        check (p->getTrainActive(), "round live before save");
        p->getStateInformation (saved);
    }
    {
        auto p = makeProc();
        p->setStateInformation (saved.getData(), (int) saved.getSize());
        check (std::abs (getParam (*p, "eqlow") - 7.0f) < 0.01f, "restored eqlow matches");
        check (p->getCurrentPreset() == 2, "restored preset index matches");
        check (p->getTrainXp() == 300 && p->getTrainCorrect() == 3 && p->getTrainAnswered() == 3,
               "restored trainer scoreboard matches (300 XP, 3/3)");
        check (p->getTrainActive() && p->getTrainBand() == savedBand,
               "mid-round state restores (round live, same secret band)");
        auto out = renderInto (*p, prog, 512);
        check (countNonFinite (out) == 0, "restored mid-round render finite");
    }
    // Extreme states.
    for (bool maxed : { true, false })
    {
        auto p = makeProc();
        for (auto* id : { "eqlow", "eqmid", "eqhigh", "air" })
            setParam (*p, id, maxed ? 12.0f : -12.0f);
        setParam (*p, "comp", maxed ? 100.0f : 0.0f);
        setParam (*p, "sat", maxed ? 100.0f : 0.0f);
        setParam (*p, "clip", maxed ? 100.0f : 0.0f);
        setParam (*p, "output", maxed ? 12.0f : -12.0f);
        juce::MemoryBlock block;
        p->getStateInformation (block);
        auto p2 = makeProc();
        p2->setStateInformation (block.getData(), (int) block.getSize());
        auto out = renderInto (*p2, prog, 512);
        check (countNonFinite (out) == 0, maxed ? "all-maxed restore renders finite"
                                                : "all-down restore renders finite");
        check (truePeakDb (out, 48000.0) <= GoldenEarsProcessor::lockedCeilingDb + 0.06f,
               maxed ? "all-maxed restore under ceiling" : "all-down restore under ceiling");
    }
    // NaN poison: raw-store NaN into parameters, save, restore.
    {
        auto p = makeProc();
        for (auto* id : { "eqlow", "comp", "output" })
            p->getValueTreeState().getRawParameterValue (id)->store (
                std::numeric_limits<float>::quiet_NaN());
        juce::MemoryBlock block;
        p->getStateInformation (block);
        auto p2 = makeProc();
        p2->setStateInformation (block.getData(), (int) block.getSize());
        bool finite = true;
        for (auto* id : { "eqlow", "eqmid", "eqhigh", "air", "comp", "sat", "clip", "output" })
            finite = finite && std::isfinite (getParam (*p2, id));
        check (finite, "NaN-poisoned state restores to finite parameters");
        auto out = renderInto (*p2, prog, 512);
        check (countNonFinite (out) == 0, "post-poison render finite");
    }
    // Parameter retention across re-prepare (auval-style).
    {
        auto p = makeProc();
        setParam (*p, "eqlow", 4.5f); setParam (*p, "comp", 63.0f);
        p->prepareToPlay (44100.0, 256);
        check (std::abs (getParam (*p, "eqlow") - 4.5f) < 0.01f
               && std::abs (getParam (*p, "comp") - 63.0f) < 0.01f,
               "parameters retained across re-prepare at a new rate/block");
        auto out = renderInto (*p, prog, 256);
        check (countNonFinite (out) == 0, "re-prepared render finite");
    }
}

//==============================================================================
// SPEC LOCK section (Gutta 2026-12-09): every number in the
// design, proven.
static void playRound (GoldenEarsProcessor& p, bool answerCorrectly)
{
    juce::AudioBuffer<float> tiny (2, 256);
    tiny.clear();
    juce::MidiBuffer midi;
    setBool (p, "trainstart", true);
    p.processBlock (tiny, midi);
    const int band = p.getTrainBand();
    const int guess = answerCorrectly ? band : (band + 1) % 4;
    setParam (p, "trainguess", (float) (guess + 1));
    p.processBlock (tiny, midi);
}

static void testTrainerSpecLock()
{
    std::printf ("[12] SPEC LOCK: Frequency Hunt numbers, exactly as drawn\n");
    // The four answers, exactly 250 / 1k / 4k / 8k.
    {
        const float expected[4] = { 250.0f, 1000.0f, 4000.0f, 8000.0f };
        for (int i = 0; i < 4; ++i)
            check (GoldenEarsProcessor::trainBandHz[i] == expected[i],
                   "answer " + juce::String (i) + " is exactly " + juce::String (expected[i]) + " Hz");
        auto p = makeProc();
        auto* choice = dynamic_cast<juce::AudioParameterChoice*> (
            p->getValueTreeState().getParameter ("trainguess"));
        check (choice != nullptr, "guess control is a choice parameter");
        if (choice != nullptr)
        {
            check (choice->choices.size() == 5 && choice->choices[1] == "250" && choice->choices[2] == "1k"
                   && choice->choices[3] == "4k" && choice->choices[4] == "8k",
                   "answer choices are exactly 250 / 1k / 4k / 8k");
        }
    }
    // Fresh session: SCORE 0%, XP 0, Assistant Engineer.
    {
        auto p = makeProc();
        check (p->getTrainAnswered() == 0 && p->getTrainCorrect() == 0 && p->getTrainXp() == 0,
               "fresh session starts at zero");
        check (p->getScorePercent() == 0, "fresh SCORE is 0%");
        check (p->getRank() == 0 && juce::String (GoldenEarsProcessor::rankName (0)) == "Assistant Engineer",
               "fresh rank is Assistant Engineer");
        check (! p->getTrainActive(), "fresh session has no live round");
    }
    // XP only ever moves +100 (correct) or +0 (wrong); SCORE %
    // is exactly correct/answered; rounds are numbered.
    {
        auto p = makeProc();
        const bool pattern[10] = { true, false, true, true, false, true, false, true, true, false };
        int expectCorrect = 0;
        for (int r = 0; r < 10; ++r)
        {
            const int xpBefore = p->getTrainXp();
            playRound (*p, pattern[r]);
            if (pattern[r]) ++expectCorrect;
            check (p->getTrainRound() == r + 1, "round numbering increments (" + juce::String (r + 1) + ")");
            check (p->getTrainXp() - xpBefore == (pattern[r] ? 100 : 0),
                   "XP moves exactly +100 on correct, +0 on wrong (round " + juce::String (r + 1) + ")");
            check (p->getTrainAnswered() == r + 1, "answered count tracks rounds");
            check (p->getScorePercent() == (expectCorrect * 100) / (r + 1),
                   "SCORE % equals correct/answered exactly (round " + juce::String (r + 1) + ")");
            check (p->getTrainVerdict() == (pattern[r] ? 1 : 2), "instant verdict recorded per round");
            check (! p->getTrainActive(), "round ends on the guess");
        }
        check (p->getTrainXp() == 600 && p->getScorePercent() == 60,
               "scripted 6/10 session lands at 600 XP and 60%");
    }
    // Rank ladder: exact names, exact thresholds.
    {
        const char* names[5] = { "Assistant Engineer", "Mix Engineer", "Professional Mix Engineer",
                                 "Senior Mix Engineer", "Chief Audio Engineer" };
        const int thresholds[5] = { 0, 300, 800, 1500, 2500 };
        for (int i = 0; i < 5; ++i)
        {
            check (juce::String (GoldenEarsProcessor::rankName (i)) == juce::String (names[i]),
                   "rank " + juce::String (i) + " name exact: " + juce::String (names[i]));
            check (GoldenEarsProcessor::rankThresholdXp[i] == thresholds[i],
                   "rank " + juce::String (i) + " threshold exact: " + juce::String (thresholds[i]) + " XP");
        }
        auto p = makeProc();
        for (int n = 1; n <= 25; ++n)
        {
            playRound (*p, true);
            const int xp = 100 * n;
            int expectRank = 0;
            for (int i = 0; i < 5; ++i) if (xp >= thresholds[i]) expectRank = i;
            check (p->getRank() == expectRank,
                   "rank at " + juce::String (xp) + " XP is exactly " + juce::String (names[expectRank]));
            check (p->getScorePercent() == 100, "perfect run holds SCORE at 100%");
        }
    }
    // The boost itself: measured at the secret band on a steady
    // loop programme; A is bit-transparent; after the round the
    // boost is fully gone.
    {
        juce::AudioBuffer<float> loop (2, 48000);
        const double freqs[9] = { 100, 250, 400, 1000, 2000, 4000, 6000, 8000, 12000 };
        for (int i = 0; i < loop.getNumSamples(); ++i)
        {
            double v = 0.0;
            for (double f : freqs) v += std::sin (2.0 * M_PI * f * i / 48000.0) * 0.055;
            loop.setSample (0, i, (float) v);
            loop.setSample (1, i, (float) (v * 0.96));
        }
        bool bandMeasured[4] = { false, false, false, false };
        for (int round = 0; round < 60 && !(bandMeasured[0] && bandMeasured[1] && bandMeasured[2] && bandMeasured[3]); ++round)
        {
            auto p = makeProc();
            setAllOff (*p);
            p->prepareToPlay (48000.0, 512); // settle: strip exactly as set from sample 0
            juce::AudioBuffer<float> tiny (2, 256);
            tiny.clear();
            juce::MidiBuffer midi;
            setBool (*p, "trainstart", true);
            p->processBlock (tiny, midi);
            const int band = p->getTrainBand();
            if (bandMeasured[band]) continue;
            // A: two loops (first settles), keep the second.
            renderInto (*p, loop, 512);
            auto outA = renderInto (*p, loop, 512);
            setBool (*p, "trainab", true);
            renderInto (*p, loop, 512); // crossfade settles
            auto outB = renderInto (*p, loop, 512);
            const float aDb = bandRmsDb (outA, 48000.0, GoldenEarsProcessor::trainBandHz[band]);
            const float bDb = bandRmsDb (outB, 48000.0, GoldenEarsProcessor::trainBandHz[band]);
            std::printf ("    band %s: A %.1f dB, B %.1f dB (boost %+0.2f dB)\n",
                         GoldenEarsProcessor::trainBandName (band), aDb, bDb, bDb - aDb);
            const float boostDb = bDb - aDb;
            check (std::abs (boostDb - GoldenEarsProcessor::trainBoostDb) < 1.5f,
                   "B boosts the secret band by the stated amount");
            for (int other = 0; other < 4; ++other)
            {
                if (other == band) continue;
                const float d = bandRmsDb (outB, 48000.0, GoldenEarsProcessor::trainBandHz[other])
                              - bandRmsDb (outA, 48000.0, GoldenEarsProcessor::trainBandHz[other]);
                // A Q1.1 bell has skirts: neighbours may move a
                // little, but never anywhere near the centre.
                check (d < 3.0f && d < boostDb - 3.0f && d > -3.0f,
                       "other bands stay put while B plays");
            }
            // Answer, then the boost must be fully gone.
            setParam (*p, "trainguess", (float) (band + 1));
            p->processBlock (tiny, midi);
            check (! p->getTrainActive(), "round over after guess");
            renderInto (*p, loop, 512); // crossfade settles back
            auto outPost = renderInto (*p, loop, 512);
            auto pFresh = makeProc();
            setAllOff (*pFresh);
            pFresh->prepareToPlay (48000.0, 512);
            renderInto (*pFresh, loop, 512);
            auto outFresh = renderInto (*pFresh, loop, 512);
            bool same = true;
            for (int ch = 0; ch < 2; ++ch)
                if (std::memcmp (outPost.getReadPointer (ch) + 512, outFresh.getReadPointer (ch) + 512,
                                 (size_t) (loop.getNumSamples() - 512) * sizeof (float)) != 0)
                    same = false;
            check (same, "after the round the strip is bit-identical to never-trained");
            bandMeasured[band] = true;
        }
        for (int b = 0; b < 4; ++b)
            check (bandMeasured[b], "band " + juce::String (GoldenEarsProcessor::trainBandName (b)) + " came up and measured");
    }
    // A-listen transparency: a live round on A must not touch the
    // audio at all (all-off strip).
    {
        juce::AudioBuffer<float> prog;
        genProgramme (prog, 48000.0, 3.0);
        prog.applyGain (0.3f);
        auto pA = makeProc(); setAllOff (*pA); pA->prepareToPlay (48000.0, 512);
        auto pB = makeProc(); setAllOff (*pB); pB->prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> tiny (2, 256);
        tiny.clear();
        juce::MidiBuffer midi;
        setBool (*pB, "trainstart", true);
        pB->processBlock (tiny, midi);
        pA->processBlock (tiny, midi);
        auto outA = renderInto (*pA, prog, 512);
        auto outB = renderInto (*pB, prog, 512);
        bool same = true;
        for (int ch = 0; ch < 2; ++ch)
            if (std::memcmp (outA.getReadPointer (ch), outB.getReadPointer (ch),
                             (size_t) prog.getNumSamples() * sizeof (float)) != 0)
                same = false;
        check (same, "listening to A during a live round is bit-identical to no round");
    }
}

//==============================================================================
static void testStability()
{
    std::printf ("[13] STABILITY GATES (named): matrix, soak, editor cycles, allocations, denormals\n");
    // Block-size / sample-rate matrix.
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (int block : { 64, 512, 4096 })
        {
            juce::AudioBuffer<float> prog;
            genProgramme (prog, sr, 2.0);
            auto p = makeProc (sr, block);
            auto out = renderInto (*p, prog, block);
            check (countNonFinite (out) == 0,
                   "matrix finite @ " + juce::String (sr) + " / " + juce::String (block));
            check (truePeakDb (out, sr) <= GoldenEarsProcessor::lockedCeilingDb + 0.06f,
                   "matrix ceiling @ " + juce::String (sr) + " / " + juce::String (block));
        }
    // Soak: 620 s of programme through the full default chain.
    {
        juce::AudioBuffer<float> prog;
        genProgramme (prog, 48000.0, 30.0);
        auto p = makeProc();
        long nonFinite = 0;
        float lufsFirst = 0.0f, lufsLast = 0.0f;
        const int loops = 21; // 630 s
        for (int l = 0; l < loops; ++l)
        {
            auto out = renderInto (*p, prog, 1024);
            nonFinite += countNonFinite (out);
            if (l == 1) lufsFirst = measureLufs (out, 48000.0);
            if (l == loops - 1) lufsLast = measureLufs (out, 48000.0);
        }
        std::printf ("    soak 630 s: LUFS loop2 %.2f, loop21 %.2f, non-finite %ld\n",
                     lufsFirst, lufsLast, nonFinite);
        check (nonFinite == 0, "soak: no NaN/Inf in 630 s");
        check (std::abs (lufsLast - lufsFirst) < 0.5f, "soak: no drift over 630 s");
    }
    // Editor open/close cycles.
    {
        auto p = makeProc();
        juce::AudioBuffer<float> prog;
        genProgramme (prog, 48000.0, 2.0);
        renderInto (*p, prog, 512);
        for (int cycle = 0; cycle < 50; ++cycle)
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
            ed->setSize (960, 640);
            if (cycle == 25)
            {
                juce::Image img (juce::Image::ARGB, 960, 640, true);
                juce::Graphics g (img);
                ed->paintEntireComponent (g, true);
            }
        }
        check (true, "50 editor open/close cycles completed");
    }
    // Zero audio-thread allocations in steady state.
    {
        auto p = makeProc();
        juce::AudioBuffer<float> prog;
        genProgramme (prog, 48000.0, 2.0);
        renderInto (*p, prog, 512); // warm-up
        juce::AudioBuffer<float> block (2, 512);
        juce::MidiBuffer midi;
        gAllocCount.store (0);
        gAllocArmed.store (true);
        for (int b = 0; b < 200; ++b)
        {
            for (int ch = 0; ch < 2; ++ch)
                block.copyFrom (ch, 0, prog, ch, (b * 512) % (prog.getNumSamples() - 512), 512);
            p->processBlock (block, midi);
        }
        gAllocArmed.store (false);
        std::printf ("    allocations during 200 steady-state blocks: %ld\n", gAllocCount.load());
        check (gAllocCount.load() == 0, "zero allocations in processBlock (steady state)");
    }
    // Denormal hygiene: a long decaying tail must reach exact
    // zero with no subnormal samples left behind.
    {
        juce::AudioBuffer<float> tail (2, 48000 * 14);
        for (int i = 0; i < tail.getNumSamples(); ++i)
        {
            const double t = i / 48000.0;
            const float v = (float) (0.5 * std::exp (-8.0 * t) * std::sin (2.0 * M_PI * 1000.0 * t));
            tail.setSample (0, i, v); tail.setSample (1, i, v);
        }
        auto p = makeProc();
        setAllOff (*p);
        setParam (*p, "comp", 40.0f); setParam (*p, "eqlow", 3.0f);
        auto out = renderInto (*p, tail, 512);
        int subnormals = 0;
        bool tailZero = true;
        const int n = out.getNumSamples();
        for (int ch = 0; ch < 2; ++ch)
            for (int i = n - 48000 * 4; i < n; ++i)
            {
                const float v = out.getSample (ch, i);
                if (std::fpclassify (v) == FP_SUBNORMAL) ++subnormals;
                if (i >= n - 12000 && v != 0.0f) tailZero = false;
            }
        std::printf ("    denormal tail: %d subnormals, final 0.25 s exact zero: %s\n",
                     subnormals, tailZero ? "yes" : "no");
        check (subnormals == 0, "no subnormal samples in the tail");
        check (tailZero, "tail reaches exact zero");
    }
}

//==============================================================================
static int countDistinctColours (const juce::Image& img)
{
    std::set<juce::uint32> seen;
    for (int y = 0; y < img.getHeight(); y += 3)
        for (int x = 0; x < img.getWidth(); x += 3)
            seen.insert (img.getPixelAt (x, y).getARGB() & 0x00f8f8f8);
    return (int) seen.size();
}

static int countGoldPixels (const juce::Image& img, juce::Rectangle<int> r)
{
    int n = 0;
    r = r.getIntersection (img.getBounds());
    for (int y = r.getY(); y < r.getBottom(); ++y)
        for (int x = r.getX(); x < r.getRight(); ++x)
        {
            auto px = img.getPixelAt (x, y);
            if (px.getRed() > 170 && px.getGreen() > 130 && px.getBlue() < 120) ++n;
        }
    return n;
}

// The approved design's gold is antique gold (dimmer, browner
// than the procedural face's bright gold) - its own predicate,
// measured from the artwork's crown and plaques.
static int countDesignGoldPixels (const juce::Image& img, juce::Rectangle<int> r)
{
    int n = 0;
    r = r.getIntersection (img.getBounds());
    for (int y = r.getY(); y < r.getBottom(); ++y)
        for (int x = r.getX(); x < r.getRight(); ++x)
        {
            auto px = img.getPixelAt (x, y);
            if (px.getRed() > 145 && px.getGreen() > 105 && px.getBlue() < 145
                && (int) px.getRed() - (int) px.getBlue() > 35)
                ++n;
        }
    return n;
}

static void saveCrop (const juce::Image& img, juce::Rectangle<int> r, const juce::String& path)
{
    auto crop = img.getClippedImage (r);
    juce::File f (path);
    f.getParentDirectory().createDirectory();
    juce::FileOutputStream stream (f);
    if (stream.openedOk())
    {
        stream.setPosition (0); stream.truncate();
        juce::PNGImageFormat png;
        png.writeImageToStream (crop, stream);
    }
}

static void collectInteractive (juce::Component* c, juce::Array<juce::Component*>& out)
{
    for (auto* child : c->getChildren())
    {
        if (dynamic_cast<juce::Slider*> (child) != nullptr
            || dynamic_cast<juce::ComboBox*> (child) != nullptr
            || dynamic_cast<CrownButton*> (child) != nullptr
            || dynamic_cast<ModePlate*> (child) != nullptr
            || dynamic_cast<ABPlate*> (child) != nullptr
            || dynamic_cast<BypassPlate*> (child) != nullptr
            || dynamic_cast<PlaqueButton*> (child) != nullptr
            || dynamic_cast<AnswerButton*> (child) != nullptr)
            out.add (child);
        collectInteractive (child, out);
    }
}

static void testEditor()
{
    std::printf ("[14] Editor renders at his sizes + zoom crops + no occluded controls\n");
    auto p = makeProc();
    juce::AudioBuffer<float> prog;
    genProgramme (prog, 48000.0, 2.0);
    renderInto (*p, prog, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    check (ed != nullptr, "editor created");
    const juce::String dir = "/home/hatch/workspace/golden-ears-plugin/test-results";
    for (auto size : { std::pair<int, int> { 960, 640 }, std::pair<int, int> { 800, 533 },
                       std::pair<int, int> { 600, 400 } })
    {
        ed->setSize (size.first, size.second);
        juce::Image img (juce::Image::ARGB, size.first, size.second, true);
        juce::Graphics g (img);
        ed->paintEntireComponent (g, true);
        const juce::String tag = juce::String (size.first) + "x" + juce::String (size.second);
        juce::File f (dir + "/editor-" + tag + ".png");
        f.getParentDirectory().createDirectory();
        juce::FileOutputStream stream (f);
        if (stream.openedOk())
        {
            stream.setPosition (0); stream.truncate();
            juce::PNGImageFormat png;
            png.writeImageToStream (img, stream);
        }
        const int colours = countDistinctColours (img);
        std::printf ("    %s: %d distinct colours\n", tag.toRawUTF8(), colours);
        check (colours > 12, "editor render is not blank @ " + tag);
        const float s = size.first / 960.0f;
        auto R = [s] (int x, int y, int w, int h)
        { return juce::Rectangle<int> ((int) (x * s), (int) (y * s), (int) (w * s), (int) (h * s)); };
        saveCrop (img, R (0, 0, 260, 170), dir + "/crop-" + tag + "-tl.png");
        saveCrop (img, R (700, 0, 260, 170), dir + "/crop-" + tag + "-tr.png");
        saveCrop (img, R (0, 470, 260, 170), dir + "/crop-" + tag + "-bl.png");
        saveCrop (img, R (700, 470, 260, 170), dir + "/crop-" + tag + "-br.png");
        saveCrop (img, R (380, 45, 205, 135), dir + "/crop-" + tag + "-crown.png");
        saveCrop (img, R (100, 555, 295, 85), dir + "/crop-" + tag + "-preset.png");
        saveCrop (img, R (400, 545, 180, 95), dir + "/crop-" + tag + "-abplate.png");
        saveCrop (img, R (505, 145, 370, 385), dir + "/crop-" + tag + "-training.png");
        saveCrop (img, R (55, 145, 425, 380), dir + "/crop-" + tag + "-strip.png");
        if (size.first == 960)
        {
            // The face IS the approved design: its crown, title,
            // preset plaque and answer plaques are gold in the
            // artwork itself, and the live controls over them
            // are transparent or gold-dressed.
            // Thresholds measured from the artwork itself:
            // the same rects on the raw design count 2605
            // (crown - its rect includes the dark marble gaps
            // between the spikes) and 3139 (250 plaque). The
            // render must land in the same neighbourhood; a
            // missing or wrong face falls off a cliff.
            check (countDesignGoldPixels (img, { 392, 57, 175, 105 }) > 2000, "the design's crown is the face (gold)");
            check (countGoldPixels (img, { 290, 8, 380, 34 }) > 150, "the design's title is the face (gold)");
            check (countGoldPixels (img, { 100, 576, 272, 40 }) > 2500, "preset ComboBox wears the gold plaque dress");
            check (countDesignGoldPixels (img, { 530, 230, 167, 74 }) > 2400, "the design's 250 answer plaque shows through its control");
        }
        // Label ink fence (gauntlet): for every transparent-
        // background label, no bright-gold glyph pixels may touch
        // the label's own border - touching means clipped text.
        // (Labels with an opaque background - the score bar -
        // fill their bounds by design and are fenced by the seat
        // geometry checks instead.)
        {
            juce::Array<juce::Label*> labels;
            std::function<void (juce::Component*)> walk = [&] (juce::Component* c)
            {
                for (auto* child : c->getChildren())
                {
                    if (auto* l = dynamic_cast<juce::Label*> (child)) labels.add (l);
                    walk (child);
                }
            };
            walk (ed->getChildComponent (0));
            int fenced = 0;
            auto* contentComp = ed->getChildComponent (0);
            for (auto* l : labels)
            {
                if (l->getText().isEmpty()) continue;
                if (l->findColour (juce::Label::backgroundColourId).getAlpha() > 0) continue;
                // The ComboBox's own label sits on the gold
                // plaque dress itself - bright-gold border pixels
                // there are the background, not clipped text, so
                // the fence cannot judge it. (Its name is fenced
                // by eye in the preset crop instead.)
                if (dynamic_cast<juce::ComboBox*> (l->getParentComponent()) != nullptr) continue;
                // Bounds in editor image space (labels may be
                // nested, e.g. the ComboBox's own label).
                auto b = contentComp->getLocalArea (l, l->getLocalBounds());
                if (b.getWidth() < 8 || b.getHeight() < 6) continue;
                int strays = 0;
                auto scanPx = [&] (int px, int py)
                {
                    if (px < 0 || py < 0 || px >= img.getWidth() || py >= img.getHeight()) return;
                    auto c = img.getPixelAt (px, py);
                    if (c.getRed() > 180 && c.getGreen() > 140 && c.getBlue() < 110
                        && (int) c.getRed() - (int) c.getBlue() > 90)
                        ++strays;
                };
                for (int px = b.getX(); px < b.getRight(); ++px) { scanPx (px, b.getY()); scanPx (px, b.getBottom() - 1); }
                for (int py = b.getY(); py < b.getBottom(); ++py) { scanPx (b.getX(), py); scanPx (b.getRight() - 1, py); }
                ++fenced;
                if (strays > 6)
                    std::printf ("    LABEL INK ON BORDER: '%s' strays=%d bounds=%s\n",
                                 l->getText().toRawUTF8(), strays, b.toString().toRawUTF8());
                // Tolerance 6: a clipped glyph lays a long run
                // of ink along the border (the 600x400 IN/OUT
                // overflow measured 18-26); a few isolated
                // pixels are the artwork's own gold veining
                // crossing a border row, and are printed above
                // whenever they occur.
                check (strays <= 6, "label text not clipped: '" + l->getText() + "' @ " + tag);
            }
            std::printf ("    %s: %d transparent labels ink-fenced\n", tag.toRawUTF8(), fenced);
            // 8 transparent live labels (5 knob values, IN, OUT,
            // GR number). The display/score/status labels are
            // opaque by design - they ARE the cover over the
            // design's printed examples - so the fence rightly
            // skips them; their fit is proven by their covering
            // bounds and the crops.
            check (fenced >= 8, "ink fence actually covered the live labels @ " + tag);
        }
    }
    // Geometry: no two interactive controls overlap (the Twin
    // Clip round-3 lesson - a control over a label is a failure
    // even when every DSP check passes).
    ed->setSize (960, 640);
    auto* content = ed->getChildComponent (0);
    juce::Array<juce::Component*> controls;
    collectInteractive (content, controls);
    int sliders = 0, combos = 0;
    for (auto* c : controls)
    {
        if (dynamic_cast<juce::Slider*> (c) != nullptr) ++sliders;
        if (dynamic_cast<juce::ComboBox*> (c) != nullptr) ++combos;
    }
    std::printf ("    interactive controls found: %d (sliders %d, combo %d)\n",
                 controls.size(), sliders, combos);
    check (sliders == 5, "the design's five knobs are real sliders");
    check (combos == 1, "preset box is a real ComboBox control");
    bool overlaps = false;
    for (int i = 0; i < controls.size(); ++i)
        for (int j = i + 1; j < controls.size(); ++j)
        {
            auto a = controls[i]->getBounds();
            auto b = controls[j]->getBounds();
            if (a.intersects (b))
            {
                overlaps = true;
                std::printf ("    OVERLAP: %s vs %s\n",
                             controls[i]->getName().toRawUTF8(), controls[j]->getName().toRawUTF8());
            }
        }
    check (! overlaps, "no interactive controls overlap");
    // Seat geometry (standards fix): every control sits on its
    // own picture in the approved design - knob centres on the
    // printed knobs, answers centred on their plaques, crown /
    // preset / A-B / bypass / mode exactly on their seats.
    {
        auto centreNear = [] (juce::Component* c, int ex, int ey, int tol)
        {
            auto b = c->getBounds();
            return std::abs (b.getCentreX() - ex) <= tol && std::abs (b.getCentreY() - ey) <= tol;
        };
        const int knobCentres[5][2] = { { 102, 214 }, { 184, 214 }, { 264, 214 }, { 345, 214 }, { 425, 214 } };
        int knobsSeated = 0;
        const int plaqueCentres[4][2] = { { 613, 267 }, { 781, 267 }, { 613, 350 }, { 781, 350 } };
        int answersSeated = 0;
        const int plaqueBtnCentres[3][2] = { { 690, 184 }, { 615, 446 }, { 773, 446 } };
        int plaqueBtnsSeated = 0;
        for (auto* c : controls)
        {
            if (dynamic_cast<juce::Slider*> (c) != nullptr)
                for (auto& e : knobCentres) if (centreNear (c, e[0], e[1], 3)) ++knobsSeated;
            if (dynamic_cast<AnswerButton*> (c) != nullptr)
                for (auto& e : plaqueCentres) if (centreNear (c, e[0], e[1], 4)) ++answersSeated;
            if (dynamic_cast<PlaqueButton*> (c) != nullptr)
                for (auto& e : plaqueBtnCentres) if (centreNear (c, e[0], e[1], 6)) ++plaqueBtnsSeated;
            if (auto* cb = dynamic_cast<CrownButton*> (c))
                check (cb->getBounds() == juce::Rectangle<int> (392, 57, 175, 105),
                       "crown hit area sits exactly on the design's crown");
            if (auto* bx = dynamic_cast<juce::ComboBox*> (c))
                check (bx->getBounds() == juce::Rectangle<int> (100, 576, 272, 40),
                       "preset ComboBox sits exactly on the design's preset plaque");
            if (auto* ab = dynamic_cast<ABPlate*> (c))
                check (ab->getBounds() == juce::Rectangle<int> (443, 579, 86, 28),
                       "A-B plate sits exactly on the design's printed switch frame (fix round B)");
            if (auto* bp = dynamic_cast<BypassPlate*> (c))
                check (bp->getBounds() == juce::Rectangle<int> (622, 575, 230, 42),
                       "bypass sits exactly on the design's BYPASS plaque");
            if (auto* mp = dynamic_cast<ModePlate*> (c))
                check (mp->getBounds() == juce::Rectangle<int> (141, 272, 83, 18),
                       "FET/OPTO sits exactly on the design's printed toggle");
        }
        std::printf ("    seated: knobs %d/5, answers %d/4, plaque buttons %d/3\n",
                     knobsSeated, answersSeated, plaqueBtnsSeated);
        check (knobsSeated == 5, "all five knobs centred on the design's printed knobs");
        check (answersSeated == 4, "all four answers centred on the design's gold plaques");
        check (plaqueBtnsSeated == 3, "display-start + COMPARE A/B centred on their design seats");
    }
}

//==============================================================================
// FIX ROUND (LUNA 2026-12-09) - defects Gutta caught on the
// DELIVERED build, from his photos (Vocals bus, Insert 1):
//   A: trainer verdict state never clears (stuck red/green
//      plaques + frozen verdict text); a press on the display
//      during a live round latches the start command and the
//      start button is dead for the rest of the session.
//   B: A-B COMPARE halves spill out of the design's printed
//      switch (measured frame: design 443,579,86,28; segments
//      A 450..471, B 499..528, interior y 582..602) - the old
//      control sat at 415,584,108,32 and painted halves over
//      the middle segment, 7 px below the frame's bottom edge.
//   C: LEARN headline showed the -120.7 LUFS floor artifact
//      while the IN meter read -68.7, and LEARN hung on
//      LISTENING forever when the host stopped feeding blocks
//      (transport stopped) - no visible no-signal end state.
//   D: the editor had no working resize in LUNA - the
//      constructor set a custom constrainer and then called
//      setResizeLimits, which JUCE silently ignores with a
//      custom constrainer attached (the size limits never
//      existed), and setResizable was never called, so the
//      editor carried no corner grip - the in-host resize
//      path. "no size" in his words.
static juce::Array<juce::Label*> collectLabels (juce::Component* root)
{
    juce::Array<juce::Label*> out;
    std::function<void (juce::Component*)> walk = [&] (juce::Component* c)
    {
        for (auto* child : c->getChildren())
        {
            if (auto* l = dynamic_cast<juce::Label*> (child)) out.add (l);
            walk (child);
        }
    };
    walk (root);
    return out;
}

static juce::String findLabelText (juce::AudioProcessorEditor* ed,
                                   std::function<bool (const juce::String&)> pred)
{
    for (auto* l : collectLabels (ed->getChildComponent (0)))
        if (pred (l->getText())) return l->getText();
    return {};
}

static juce::String statusTextOf (juce::AudioProcessorEditor* ed)
{
    return findLabelText (ed, [] (const juce::String& t)
    {
        return t.startsWith ("LISTENING") || t.startsWith ("PRESS LEARN")
            || t.startsWith ("READY -") || t.startsWith ("NOTHING HEARD")
            || t.startsWith ("NO SIGNAL");
    });
}

static juce::String feedbackTextOf (juce::AudioProcessorEditor* ed)
{
    return findLabelText (ed, [] (const juce::String& t)
    {
        return t.startsWith ("CORRECT") || t.startsWith ("NOT QUITE")
            || t.startsWith ("PRESS THE DISPLAY") || t.startsWith ("A IS YOUR TRACK");
    });
}

static float parseLufs (const juce::String& text)
{
    // "... -72.8 LUFS" -> -72.8
    const int i = text.indexOf ("LUFS");
    if (i < 0) return 0.0f;
    auto head = text.substring (0, i).trim();
    const int sp = head.lastIndexOfChar (' ');
    return (float) head.substring (sp + 1).getDoubleValue();
}

static void testFixRoundLuna()
{
    std::printf ("[16] FIX ROUND (LUNA): stuck verdict, A-B seating, LEARN honesty, resize\n");
    juce::AudioBuffer<float> tiny (2, 256);
    tiny.clear();
    juce::MidiBuffer midi;

    // ---- A1: the start latch. A press on the display DURING a
    // live round must not kill the start button: after the round
    // is answered, the next press must start a new round.
    {
        auto p = makeProc();
        setBool (*p, "trainstart", true);
        p->processBlock (tiny, midi);
        check (p->getTrainActive(), "A1: round 1 starts");
        p->processBlock (tiny, midi); // settle the consumed command
        setBool (*p, "trainstart", true); // press DURING the live round
        p->processBlock (tiny, midi);
        check (p->getTrainActive(), "A1: press during a round does not end it");
        setParam (*p, "trainguess", (float) (p->getTrainBand() + 1));
        p->processBlock (tiny, midi);
        check (! p->getTrainActive() && p->getTrainVerdict() == 1, "A1: round 1 answered");
        const int roundsBefore = p->getTrainRound();
        setBool (*p, "trainstart", true); // the next press
        p->processBlock (tiny, midi);
        check (p->getTrainActive() && p->getTrainRound() == roundsBefore + 1,
               "A1: press after a mid-round press still starts a new round (no latch)");
    }
    // ---- A2: a new round fully resets the verdict state -
    // verdict, last guess and last answer all back to rest, so
    // the plaques paint neutral and the display shows the new
    // round prompt, not the old verdict.
    {
        auto p = makeProc();
        playRound (*p, false); // wrong answer: verdict 2, guess/answer set
        check (p->getTrainVerdict() == 2 && p->getTrainLastGuess() >= 0
               && p->getTrainLastAnswer() >= 0, "A2: verdict state recorded after a round");
        setBool (*p, "trainstart", true);
        p->processBlock (tiny, midi);
        check (p->getTrainActive(), "A2: new round is live");
        check (p->getTrainVerdict() == 0 && p->getTrainLastGuess() == -1
               && p->getTrainLastAnswer() == -1,
               "A2: new round resets verdict + last guess + last answer");
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setSize (960, 640);
        check (feedbackTextOf (ed.get()).startsWith ("A IS YOUR TRACK"),
               "A2: display shows the new round prompt, not the old verdict");
    }
    // ---- A3: pressing LEARN clears a stale verdict.
    {
        auto p = makeProc();
        playRound (*p, true);
        check (p->getTrainVerdict() == 1, "A3: verdict showing before LEARN");
        juce::AudioBuffer<float> prog;
        genProgramme (prog, 48000.0, 1.0);
        juce::AudioBuffer<float> chunk (2, 512);
        for (int ch = 0; ch < 2; ++ch) chunk.copyFrom (ch, 0, prog, ch, 0, 512);
        setBool (*p, "learn", true);
        p->processBlock (chunk, midi);
        check (p->getTrainVerdict() == 0 && p->getTrainLastGuess() == -1
               && p->getTrainLastAnswer() == -1,
               "A3: LEARN press resets the verdict state");
    }
    // ---- A4: closing and reopening the editor mid-verdict
    // shows a clean trainer: idle feedback text, and no red /
    // green verdict wash on any answer plaque.
    {
        auto p = makeProc();
        playRound (*p, false); // wrong: one plaque red, the answer green
        check (p->getTrainVerdict() == 2, "A4: verdict live before reopen");
        { std::unique_ptr<juce::AudioProcessorEditor> ed1 (p->createEditor()); ed1->setSize (960, 640); }
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setSize (960, 640);
        check (feedbackTextOf (ed.get()).startsWith ("PRESS THE DISPLAY"),
               "A4: reopened editor shows the idle prompt, not the verdict");
        juce::Image img (juce::Image::ARGB, 960, 640, true);
        juce::Graphics g (img);
        ed->paintEntireComponent (g, true);
        const juce::Rectangle<int> plaques[4] = { { 530, 230, 167, 74 }, { 698, 230, 167, 74 },
                                                  { 530, 313, 167, 74 }, { 698, 313, 167, 74 } };
        auto pFresh = makeProc();
        std::unique_ptr<juce::AudioProcessorEditor> edFresh (pFresh->createEditor());
        edFresh->setSize (960, 640);
        juce::Image imgFresh (juce::Image::ARGB, 960, 640, true);
        juce::Graphics gf (imgFresh);
        edFresh->paintEntireComponent (gf, true);
        auto washCount = [] (const juce::Image& im, juce::Rectangle<int> r, bool red)
        {
            int n = 0;
            for (int y = r.getY() + 6; y < r.getBottom() - 6; ++y)
                for (int x = r.getX() + 8; x < r.getRight() - 8; ++x)
                {
                    auto px = im.getPixelAt (x, y);
                    if (red  && px.getRed() > 120 && (int) px.getRed() - px.getGreen() > 60
                             && (int) px.getRed() - px.getBlue() > 40) ++n;
                    if (! red && px.getGreen() > 100 && (int) px.getGreen() - px.getRed() > 30) ++n;
                }
            return n;
        };
        for (int i = 0; i < 4; ++i)
        {
            const int redWash = washCount (img, plaques[i], true) - washCount (imgFresh, plaques[i], true);
            const int grnWash = washCount (img, plaques[i], false) - washCount (imgFresh, plaques[i], false);
            std::printf ("    A4 plaque %d: verdict wash over fresh baseline: red %+d, green %+d\n",
                         i, redWash, grnWash);
            check (redWash < 200 && grnWash < 200,
                   "A4: plaque " + juce::String (i) + " is neutral after reopen (no verdict wash)");
        }
    }
    // ---- B: A-B seating. The control must sit exactly on the
    // design's printed switch frame (measured from the artwork:
    // frame 443,579,86,28), and toggling A<->B may only change
    // pixels inside that frame.
    {
        auto p = makeProc();
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setSize (960, 640);
        ABPlate* ab = nullptr;
        juce::Array<juce::Component*> controls;
        collectInteractive (ed->getChildComponent (0), controls);
        for (auto* c : controls)
            if (auto* a = dynamic_cast<ABPlate*> (c)) ab = a;
        check (ab != nullptr, "B: A-B control exists");
        if (ab != nullptr)
        {
            std::printf ("    B: A-B bounds %s (printed frame is 443 579 86 28)\n",
                         ab->getBounds().toString().toRawUTF8());
            check (ab->getBounds() == juce::Rectangle<int> (443, 579, 86, 28),
                   "B: A-B control sits exactly on the printed switch frame");
        }
        juce::Image imgA (juce::Image::ARGB, 960, 640, true);
        { juce::Graphics g (imgA); ed->paintEntireComponent (g, true); }
        p->toggleAB();
        juce::Image imgB (juce::Image::ARGB, 960, 640, true);
        { juce::Graphics g (imgB); ed->paintEntireComponent (g, true); }
        p->toggleAB();
        int diffCount = 0;
        juce::Rectangle<int> diffBox;
        for (int y = 0; y < 640; ++y)
            for (int x = 0; x < 960; ++x)
            {
                auto a = imgA.getPixelAt (x, y), b = imgB.getPixelAt (x, y);
                if (std::abs ((int) a.getRed() - b.getRed()) > 8
                    || std::abs ((int) a.getGreen() - b.getGreen()) > 8
                    || std::abs ((int) a.getBlue() - b.getBlue()) > 8)
                {
                    ++diffCount;
                    if (diffBox.isEmpty()) diffBox = { x, y, 1, 1 };
                    else diffBox = diffBox.getUnion ({ x, y, 1, 1 });
                }
            }
        std::printf ("    B: A<->B diff: %d px, bbox %s (frame 443 579 86 28)\n",
                     diffCount, diffBox.toString().toRawUTF8());
        check (diffCount > 200, "B: toggling A-B visibly paints (the lit state is real)");
        check (diffBox.getX() >= 443 && diffBox.getY() >= 579
               && diffBox.getRight() <= 529 && diffBox.getBottom() <= 607,
               "B: A-B paint stays inside the printed switch frame at 960x640");
    }
    // ---- C1: LEARN armed on silence must never headline a
    // floor LUFS artifact. (His photo: "LISTENING... -120.7
    // LUFS" - the 1e-12 clamp of an empty accumulator.)
    {
        auto p = makeProc();
        juce::AudioBuffer<float> silence (2, 48000);
        silence.clear();
        setBool (*p, "learn", true);
        renderInto (*p, silence, 512);
        check (p->getLearnStatus() == 1, "C1: LEARN is listening on silence");
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setSize (960, 640);
        const auto text = statusTextOf (ed.get());
        std::printf ("    C1: headline on silence: '%s' (learn measured %.1f LUFS)\n",
                     text.toRawUTF8(), p->getLearnMeasuredLufs());
        check (text == "LISTENING... NO SIGNAL",
               "C1: headline on silence says NO SIGNAL, not a floor LUFS number");
    }
    // ---- C2: headline and IN meter must agree on quiet
    // programme, even when LEARN was pressed during a silent
    // gap first (his photo: headline -120.7 vs IN -68.7).
    {
        auto p = makeProc();
        juce::AudioBuffer<float> silence (2, 48000 * 2);
        silence.clear();
        juce::AudioBuffer<float> quiet;
        genProgramme (quiet, 48000.0, 2.0);
        quiet.applyGain (0.004f); // ~-68 LUFS region
        setBool (*p, "learn", true);
        renderInto (*p, silence, 512);          // armed into a silent gap
        renderInto (*p, quiet, 512);            // then the quiet vocal arrives
        check (p->getLearnStatus() == 1, "C2: still listening (only ~1 s of signal)");
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setSize (960, 640);
        const auto headline = statusTextOf (ed.get());
        const auto inText = findLabelText (ed.get(), [] (const juce::String& t) { return t.startsWith ("IN "); });
        const float hLufs = parseLufs (headline), iLufs = parseLufs (inText);
        std::printf ("    C2: headline '%s' vs IN '%s'\n", headline.toRawUTF8(), inText.toRawUTF8());
        check (headline.startsWith ("LISTENING") && std::abs (hLufs - iLufs) < 0.5f,
               "C2: headline loudness agrees with the IN meter on quiet programme");
    }
    // ---- C3: the no-signal end state, reached two ways.
    // (a) blocks keep coming (silence): the audio-side 10 s
    // timeout lands on status 3 and the editor speaks the
    // truthful end state.
    {
        auto p = makeProc();
        juce::AudioBuffer<float> silence (2, 48000 * 11);
        silence.clear();
        setBool (*p, "learn", true);
        renderInto (*p, silence, 512);
        check (p->getLearnStatus() == 3, "C3a: silence timeout reaches the no-signal state");
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setSize (960, 640);
        check (statusTextOf (ed.get()) == "NO SIGNAL - PLAY THE TRACK",
               "C3a: editor shows the truthful end state after the timeout");
    }
    // (b) blocks STOP (transport stopped, his LUNA photo): the
    // editor's own clock must notice the stall, show the same
    // end state, and the next block that ever arrives must
    // settle the processor into the no-signal state.
    {
        auto p = makeProc();
        juce::AudioBuffer<float> blip (2, 4800); // 0.1 s of silence
        blip.clear();
        setBool (*p, "learn", true);
        p->processBlock (blip, midi);
        check (p->getLearnStatus() == 1, "C3b: LEARN armed and listening");
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setSize (960, 640);
        // No more blocks. Pump the message loop so the editor's
        // 30 Hz timer runs on wall-clock time past the 10 s
        // no-signal window.
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10600);
        const auto text = statusTextOf (ed.get());
        std::printf ("    C3b: headline after 10.6 s with no blocks: '%s'\n", text.toRawUTF8());
        check (text == "NO SIGNAL - PLAY THE TRACK",
               "C3b: stalled LEARN (host stopped feeding blocks) shows the no-signal end state");
        p->processBlock (blip, midi); // the host wakes up once
        check (p->getLearnStatus() == 3,
               "C3b: the next block after a stall settles LEARN into the no-signal state");
    }
    // ---- D: the editor must be resizable (his screen is
    // 1280x800; the default 960x640 fits it with margin).
    {
        auto p = makeProc();
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        check (ed->isResizable(), "D: editor reports resizable (LUNA can size it)");
        check (ed->getWidth() == 960 && ed->getHeight() == 640,
               "D: default size 960x640 fits a 1280x800 screen with margin");
        // The in-view corner grip is the resize path inside a
        // host window - every sibling carries one. It must
        // exist, and (FIT round-3 law) it must not paint its
        // grey stripes over the artwork's corner.
        juce::ResizableCornerComponent* grip = nullptr;
        for (auto* child : ed->getChildren())
            if (auto* rc = dynamic_cast<juce::ResizableCornerComponent*> (child)) grip = rc;
        check (grip != nullptr, "D: editor carries the corner resize grip (the in-host resize path)");
        juce::Image face = juce::ImageFileFormat::loadFrom (
            GoldenEarsFaceData::goldenEarsFace, (size_t) GoldenEarsFaceData::goldenEarsFaceSize);
        check (face.isValid(), "D: face artwork loads for the corner reference");
        juce::Image ref (juce::Image::ARGB, 960, 640, true);
        { juce::Graphics gr (ref); gr.drawImage (face, ref.getBounds().toFloat(),
                                                 juce::RectanglePlacement::stretchToFit); }
        ed->setSize (960, 640);
        juce::Image got (juce::Image::ARGB, 960, 640, true);
        { juce::Graphics gg (got); ed->paintEntireComponent (gg, true); }
        int cornerDiff = 0;
        for (int y = 640 - 18; y < 640; ++y)
            for (int x = 960 - 18; x < 960; ++x)
            {
                auto a = ref.getPixelAt (x, y), b = got.getPixelAt (x, y);
                if (std::abs ((int) a.getRed() - b.getRed()) > 16
                    || std::abs ((int) a.getGreen() - b.getGreen()) > 16
                    || std::abs ((int) a.getBlue() - b.getBlue()) > 16)
                    ++cornerDiff;
            }
        std::printf ("    D: corner grip region differs from the bare artwork in %d px\n", cornerDiff);
        check (cornerDiff == 0, "D: corner grip paints nothing over the artwork (FIT round-3 law)");
    }
}

//==============================================================================
// FIX ROUND 2 (LUNA) - "it only worked once lol then stop big
// A B don't work": round 1 ran perfectly in LUNA (verdict
// CORRECT 1k, SCORE 100%, XP +100), then no second round would
// start and the trainer COMPARE A / B plaques did nothing.
// Sections [12]/[16] drive the trainer by raw parameter writes
// with no editor alive; a DAW session is the opposite - a real
// editor on screen, its 30 Hz timer running, presses landing
// as mouse events on the real components, LEARN pressed
// between rounds, stray compare/answer pokes in between. This
// section drives THAT route and fences it permanently.
static void pressComponent (juce::Component* c)
{
    if (c == nullptr) return;
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    const auto centre = juce::Point<float> ((float) c->getWidth() / 2.0f, (float) c->getHeight() / 2.0f);
    const juce::MouseEvent e (src, centre, juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                              c, c, juce::Time::getCurrentTime(), centre,
                              juce::Time::getCurrentTime(), 1, false);
    c->mouseDown (e);
}

struct GeControls
{
    juce::Component* start = nullptr;
    juce::Component* listenA = nullptr;
    juce::Component* listenB = nullptr;
    juce::Component* crown = nullptr;
    juce::Component* answers[4] = { nullptr, nullptr, nullptr, nullptr };
};

static GeControls findControls (juce::AudioProcessorEditor* ed)
{
    GeControls out;
    if (ed == nullptr || ed->getChildComponent (0) == nullptr) return out;
    juce::Array<juce::Component*> all;
    collectInteractive (ed->getChildComponent (0), all);
    for (auto* c : all)
    {
        const auto b = c->getBounds();
        if (dynamic_cast<CrownButton*> (c) != nullptr) out.crown = c;
        else if (dynamic_cast<PlaqueButton*> (c) != nullptr)
        {
            if (b == juce::Rectangle<int> (522, 164, 336, 46)) out.start = c;
            else if (b == juce::Rectangle<int> (540, 420, 150, 52)) out.listenA = c;
            else if (b == juce::Rectangle<int> (698, 420, 150, 52)) out.listenB = c;
        }
        else if (dynamic_cast<AnswerButton*> (c) != nullptr)
        {
            if (b.getX() == 530 && b.getY() == 230) out.answers[0] = c;
            else if (b.getX() == 698 && b.getY() == 230) out.answers[1] = c;
            else if (b.getX() == 530 && b.getY() == 313) out.answers[2] = c;
            else if (b.getX() == 698 && b.getY() == 313) out.answers[3] = c;
        }
    }
    return out;
}

struct GeRig
{
    std::unique_ptr<GoldenEarsProcessor> p;
    std::unique_ptr<juce::AudioProcessorEditor> ed;
    juce::AudioBuffer<float> prog;
    juce::MidiBuffer midi;
    int pos = 0;
    GeRig() { p = makeProc(); genProgramme (prog, 48000.0, 3.0); }
    static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
    void openEditor() { ed.reset (p->createEditor()); ed->setSize (960, 640); pump (40); }
    void closeEditor() { ed.reset(); pump (5); }
    GeControls controls() { return findControls (ed.get()); }
    void runBlocks (int n, int blockSize = 512)
    {
        juce::AudioBuffer<float> chunk (2, blockSize);
        for (int b = 0; b < n; ++b)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                int src = pos, dst = 0, remaining = blockSize;
                while (remaining > 0)
                {
                    const int take = juce::jmin (remaining, prog.getNumSamples() - src);
                    chunk.copyFrom (ch, dst, prog, ch, src, take);
                    dst += take; src += take; remaining -= take;
                    if (src >= prog.getNumSamples()) src = 0;
                }
            }
            pos += blockSize;
            if (pos >= prog.getNumSamples()) pos -= prog.getNumSamples();
            p->processBlock (chunk, midi);
            pump (2);
        }
    }
};

static void testFixRound2Luna()
{
    std::printf ("[17] FIX ROUND 2 (LUNA): trainer must run round after round, driven like a DAW drives it\n");
    juce::AudioBuffer<float> tiny (2, 256);
    tiny.clear();
    juce::MidiBuffer midi;

    // ---- R: the exact LUNA sequence, through the real editor.
    // Round 1 (with a mid-round start press mixed in), LEARN
    // between rounds, compare pokes with no round live, then
    // rounds 2 and 3 back-to-back.
    {
        GeRig rig;
        rig.openEditor();
        auto ctl = rig.controls();
        check (ctl.start != nullptr && ctl.listenA != nullptr && ctl.listenB != nullptr
               && ctl.crown != nullptr && ctl.answers[0] != nullptr && ctl.answers[1] != nullptr
               && ctl.answers[2] != nullptr && ctl.answers[3] != nullptr,
               "R: every trainer control is findable on the real editor");
        // Round 1.
        pressComponent (ctl.start);
        rig.runBlocks (6);
        GeRig::pump (60); // let the 30 Hz timer publish the prompt
        check (rig.p->getTrainActive() && rig.p->getTrainRound() == 1,
               "R: display press starts round 1");
        check (feedbackTextOf (rig.ed.get()).startsWith ("A IS YOUR TRACK"),
               "R: display shows the live round prompt");
        pressComponent (ctl.start); // poke the display mid-round
        rig.runBlocks (3);
        check (rig.p->getTrainActive(), "R: mid-round display press does not end the round");
        pressComponent (ctl.listenB);
        rig.runBlocks (2);
        check (rig.p->getTrainListeningB(), "R: COMPARE B press listens to B mid-round");
        pressComponent (ctl.listenA);
        rig.runBlocks (2);
        check (! rig.p->getTrainListeningB(), "R: COMPARE A press listens back to A");
        pressComponent (ctl.answers[rig.p->getTrainBand()]);
        rig.runBlocks (3);
        check (! rig.p->getTrainActive() && rig.p->getTrainVerdict() == 1
               && rig.p->getTrainXp() == 100 && rig.p->getScorePercent() == 100,
               "R: round 1 answered correctly: verdict, +100 XP, SCORE 100%");
        // LEARN between rounds (his photo 2 state).
        pressComponent (ctl.crown);
        for (int i = 0; i < 500 && rig.p->getLearnStatus() != 2; ++i) rig.runBlocks (10);
        check (rig.p->getLearnStatus() == 2, "R: LEARN lands between rounds");
        check (rig.p->getTrainVerdict() == 0, "R: LEARN cleared the round 1 verdict");
        // Compare pokes with NO round live (his "big A B").
        pressComponent (ctl.listenB);
        rig.runBlocks (3);
        check (getParam (*rig.p, "trainab") > 0.5f && ! rig.p->getTrainActive()
               && rig.p->getTrainXp() == 100,
               "R: COMPARE B with no round registers but starts nothing, corrupts nothing");
        pressComponent (ctl.listenA);
        rig.runBlocks (2);
        // Round 2 - the press that died in LUNA.
        pressComponent (ctl.start);
        rig.runBlocks (6);
        check (rig.p->getTrainActive() && rig.p->getTrainRound() == 2,
               "R: display press starts round 2 after LEARN + compare pokes");
        check (! rig.p->getTrainListeningB(),
               "R: round 2 starts on A even though B was poked between rounds");
        pressComponent (ctl.answers[rig.p->getTrainBand()]);
        rig.runBlocks (3);
        check (! rig.p->getTrainActive() && rig.p->getTrainXp() == 200
               && rig.p->getScorePercent() == 100 && rig.p->getTrainAnswered() == 2,
               "R: round 2 answered: XP 200, SCORE still 100%");
        // Round 3, answered wrong on purpose.
        pressComponent (ctl.start);
        rig.runBlocks (6);
        check (rig.p->getTrainActive() && rig.p->getTrainRound() == 3,
               "R: display press starts round 3 back-to-back");
        pressComponent (ctl.answers[(rig.p->getTrainBand() + 1) % 4]);
        rig.runBlocks (3);
        check (! rig.p->getTrainActive() && rig.p->getTrainVerdict() == 2
               && rig.p->getTrainAnswered() == 3 && rig.p->getTrainCorrect() == 2
               && rig.p->getScorePercent() == 66 && rig.p->getTrainXp() == 200,
               "R: round 3 wrong: SCORE 66%, XP stays 200, verdict recorded");
    }
    // ---- C: COMPARE A/B measured on the audio, pressed
    // through the editor mid-round. A is bit-identical to no
    // round at all; B carries the boost at the secret band.
    {
        juce::AudioBuffer<float> loop (2, 48000);
        const double freqs[9] = { 100, 250, 400, 1000, 2000, 4000, 6000, 8000, 12000 };
        for (int i = 0; i < loop.getNumSamples(); ++i)
        {
            double v = 0.0;
            for (double f : freqs) v += std::sin (2.0 * M_PI * f * i / 48000.0) * 0.055;
            loop.setSample (0, i, (float) v);
            loop.setSample (1, i, (float) (v * 0.96));
        }
        GeRig rig;
        rig.openEditor();
        auto ctl = rig.controls();
        pressComponent (ctl.start);
        rig.p->processBlock (tiny, midi); // arm the round
        check (rig.p->getTrainActive(), "C: round live for the compare measurement");
        const int band = rig.p->getTrainBand();
        const double hz = GoldenEarsProcessor::trainBandHz[band];
        renderInto (*rig.p, loop, 512); // settle
        auto outA = renderInto (*rig.p, loop, 512);
        pressComponent (ctl.listenB);
        GeRig::pump (5);
        renderInto (*rig.p, loop, 512); // crossfade settles
        auto outB = renderInto (*rig.p, loop, 512);
        const float aDb = bandRmsDb (outA, 48000.0, hz), bDb = bandRmsDb (outB, 48000.0, hz);
        std::printf ("    C: band %s: A %.1f dB, B %.1f dB (boost %+0.2f dB)\n",
                     GoldenEarsProcessor::trainBandName (band), aDb, bDb, bDb - aDb);
        check (std::abs ((bDb - aDb) - GoldenEarsProcessor::trainBoostDb) < 1.5f,
               "C: COMPARE B (editor press) puts the boost on the audio");
        pressComponent (ctl.listenA);
        GeRig::pump (5);
        renderInto (*rig.p, loop, 512);
        auto outA2 = renderInto (*rig.p, loop, 512);
        check (std::abs (bandRmsDb (outA2, 48000.0, hz) - aDb) < 0.5f,
               "C: COMPARE A (editor press) returns the honest track");
        // A-listen bit-identity, round started via the editor:
        // twin fresh processors, all-off strips, identical
        // histories - the only difference is the live round.
        auto pRound = makeProc();
        setAllOff (*pRound);
        pRound->prepareToPlay (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> edR (pRound->createEditor());
        edR->setSize (960, 640);
        GeRig::pump (40);
        auto ctlR = findControls (edR.get());
        pressComponent (ctlR.start);
        pRound->processBlock (tiny, midi);
        check (pRound->getTrainActive(), "C: editor-started round is live for the identity check");
        pressComponent (ctlR.listenA);
        pRound->processBlock (tiny, midi);
        auto pPlain = makeProc();
        setAllOff (*pPlain);
        pPlain->prepareToPlay (48000.0, 512);
        pPlain->processBlock (tiny, midi);
        pPlain->processBlock (tiny, midi);
        auto outRound = renderInto (*pRound, loop, 512);
        auto outPlain = renderInto (*pPlain, loop, 512);
        bool same = true;
        for (int ch = 0; ch < 2; ++ch)
            if (std::memcmp (outRound.getReadPointer (ch), outPlain.getReadPointer (ch),
                             (size_t) loop.getNumSamples() * sizeof (float)) != 0)
                same = false;
        check (same, "C: listening to A mid-round is bit-identical to no round");
    }
    // ---- Q1: the guess poison. A guess value written while
    // NO round is live (a stray answer poke / host write) must
    // be eaten - if it merely parks in the edge detector, the
    // SAME answer in the next round produces no edge and the
    // round can never be answered.
    {
        int hits = 0;
        for (int attempt = 0; attempt < 40 && hits < 3; ++attempt)
        {
            auto p = makeProc();
            setParam (*p, "trainguess", 3.0f); // stray "4k" with no round live
            p->processBlock (tiny, midi);
            check (getParam (*p, "trainguess") < 0.5f,
                   "Q1: stray guess with no round live is eaten, not parked");
            setBool (*p, "trainstart", true);
            p->processBlock (tiny, midi);
            if (! p->getTrainActive() || p->getTrainBand() != 2) continue;
            ++hits;
            setParam (*p, "trainguess", 3.0f); // answer 4k - the poisoned value
            p->processBlock (tiny, midi);
            check (! p->getTrainActive() && p->getTrainVerdict() == 1,
                   "Q1: answering with the previously-strayed value still ends the round");
        }
        check (hits >= 1, "Q1: the poison case was exercised (the strayed band came up)");
    }
    // ---- Q2: start press and answer landing in the SAME
    // inter-block gap (a fast user, or host writes batched).
    {
        auto p = makeProc();
        setBool (*p, "trainstart", true);
        setParam (*p, "trainguess", 2.0f);
        p->processBlock (tiny, midi);
        check (p->getTrainAnswered() == 1 && ! p->getTrainActive(),
               "Q2: start+answer in one gap still runs and ends the round");
        setBool (*p, "trainstart", true);
        p->processBlock (tiny, midi);
        check (p->getTrainActive() && p->getTrainRound() == 2,
               "Q2: the next start works after a same-gap round");
    }
    // ---- Q3: double display press inside one gap (editor).
    {
        GeRig rig;
        rig.openEditor();
        auto ctl = rig.controls();
        pressComponent (ctl.start);
        pressComponent (ctl.start);
        rig.runBlocks (4);
        check (rig.p->getTrainActive() && rig.p->getTrainRound() == 1,
               "Q3: double press in one gap starts exactly one round");
        pressComponent (ctl.answers[rig.p->getTrainBand()]);
        rig.runBlocks (3);
        pressComponent (ctl.start);
        rig.runBlocks (4);
        check (rig.p->getTrainActive() && rig.p->getTrainRound() == 2,
               "Q3: start still works after the double-pressed round");
    }
    // ---- Q5: editor closed and reopened between rounds.
    {
        GeRig rig;
        rig.openEditor();
        auto ctl = rig.controls();
        pressComponent (ctl.start);
        rig.runBlocks (4);
        pressComponent (ctl.answers[rig.p->getTrainBand()]);
        rig.runBlocks (3);
        check (rig.p->getTrainXp() == 100, "Q5: round 1 done before the reopen");
        rig.closeEditor();
        rig.openEditor();
        auto ctl2 = rig.controls();
        check (rig.p->getTrainVerdict() == 0 && rig.p->getTrainXp() == 100,
               "Q5: reopen shows a clean trainer, history kept");
        pressComponent (ctl2.start);
        rig.runBlocks (4);
        check (rig.p->getTrainActive() && rig.p->getTrainRound() == 2,
               "Q5: round 2 starts from the reopened editor");
        pressComponent (ctl2.answers[rig.p->getTrainBand()]);
        rig.runBlocks (3);
        check (rig.p->getTrainXp() == 200, "Q5: round 2 answers from the reopened editor");
    }
    // ---- Q6: a start press while BYPASSED. Bypass returns
    // before the trainer section, so an uneaten press would
    // sit at 1 and fire late on unbypass. Law: momentary
    // commands made in bypass are eaten, never parked.
    {
        GeRig rig;
        rig.openEditor();
        auto ctl = rig.controls();
        setBool (*rig.p, "bypass", true);
        pressComponent (ctl.start);
        rig.runBlocks (4);
        check (! rig.p->getTrainActive(), "Q6: no round starts while bypassed");
        setBool (*rig.p, "bypass", false);
        rig.runBlocks (4);
        check (! rig.p->getTrainActive(),
               "Q6: the bypassed press does not fire late on unbypass");
        check (getParam (*rig.p, "trainstart") < 0.5f,
               "Q6: the start command was eaten in bypass, not left pending");
        pressComponent (ctl.start);
        rig.runBlocks (4);
        check (rig.p->getTrainActive(), "Q6: a fresh press after unbypass starts a round");
    }
    // ---- Q7: answer plaques poked with no round live (the
    // editor buttons guard themselves; nothing may move).
    {
        GeRig rig;
        rig.openEditor();
        auto ctl = rig.controls();
        for (int i = 0; i < 4; ++i) pressComponent (ctl.answers[i]);
        rig.runBlocks (3);
        check (rig.p->getTrainAnswered() == 0 && ! rig.p->getTrainActive()
               && rig.p->getTrainVerdict() == 0,
               "Q7: answer pokes with no round live change nothing");
        pressComponent (ctl.start);
        rig.runBlocks (4);
        check (rig.p->getTrainActive(), "Q7: a round still starts after idle answer pokes");
    }
    // ---- V: renders in the exact state his round 2 should
    // have been in - round 1 completed, round 2 live - at all
    // three fenced sizes.
    {
        GeRig rig;
        rig.openEditor();
        auto ctl = rig.controls();
        pressComponent (ctl.start);
        rig.runBlocks (4);
        pressComponent (ctl.answers[rig.p->getTrainBand()]);
        rig.runBlocks (3);
        pressComponent (ctl.start);
        rig.runBlocks (4);
        check (rig.p->getTrainActive() && rig.p->getTrainRound() == 2,
               "V: round 2 live for the renders");
        const juce::String dir = "/home/hatch/workspace/golden-ears-plugin/test-results";
        const int sizes[3][2] = { { 960, 640 }, { 800, 533 }, { 600, 400 } };
        for (auto& sz : sizes)
        {
            const int w = sz[0], h = sz[1];
            rig.ed->setSize (w, h);
            GeRig::pump (60);
            const auto tag = juce::String (w) + "x" + juce::String (h);
            juce::Image img (juce::Image::ARGB, w, h, true);
            { juce::Graphics g (img); rig.ed->paintEntireComponent (g, true); }
            juce::File f (dir + "/editor-fr2-" + tag + ".png");
            f.getParentDirectory().createDirectory();
            juce::FileOutputStream stream (f);
            if (stream.openedOk())
            {
                stream.setPosition (0); stream.truncate();
                juce::PNGImageFormat png;
                png.writeImageToStream (img, stream);
            }
            const float s = (float) w / 960.0f;
            auto R = [s] (int x, int y, int rw, int rh)
            {
                return juce::Rectangle<int> (juce::roundToInt (x * s), juce::roundToInt (y * s),
                                             juce::roundToInt (rw * s), juce::roundToInt (rh * s));
            };
            saveCrop (img, R (505, 145, 370, 385), dir + "/crop-fr2-" + tag + "-training.png");
            check (findLabelText (rig.ed.get(), [] (const juce::String& t)
                                  { return t.startsWith ("ROUND 2"); }).startsWith ("ROUND 2"),
                   "V: display reads ROUND 2 at " + tag);
            check (feedbackTextOf (rig.ed.get()).startsWith ("A IS YOUR TRACK"),
                   "V: round 2 prompt is live at " + tag);
        }
    }
}

//==============================================================================
static void testRealProgramme()
{
    std::printf ("[15] Real programme: his tracks + real voice takes\n");
    const char* tracks[3] = {
        "/home/hatch/workspace/mastering/Pull_Up_Pop_Out_MASTER.wav",
        "/home/hatch/workspace/throne-plugin/fix-round9/work/datguy.wav",
        "/home/hatch/workspace/user/files/made_for_this.by_dgutta912_-_MAIN__1__2026-09-13_12_00_6_tphj.wav"
    };
    for (auto* path : tracks)
    {
        juce::AudioBuffer<float> file;
        double sr = 0.0;
        if (! loadWav (path, file, sr))
        {
            check (false, juce::String ("could not load track: ") + path);
            continue;
        }
        const juce::String name = juce::File (path).getFileName();
        const int start = loudestWindowStart (file, sr, 20.0);
        auto loud = windowOf (file, start, (int) (sr * 20.0));
        auto p = makeProc (sr, 512);
        auto out = renderInto (*p, loud, 512);
        check (countNonFinite (out) == 0, name + ": defaults render finite");
        check (truePeakDb (out, sr) <= GoldenEarsProcessor::lockedCeilingDb + 0.06f,
               name + ": defaults under ceiling");
        // LEARN on the loud window, then measure the tail of
        // that same window - the programme LEARN actually heard.
        auto p2 = makeProc (sr, 512);
        setBool (*p2, "learn", true);
        renderInto (*p2, loud, 512);
        check (p2->getLearnStatus() == 2, name + ": LEARN finishes on real programme");
        auto cont = windowOf (loud, (int) (sr * 12.0), (int) (sr * 8.0));
        auto out2 = renderInto (*p2, cont, 512);
        const float lufs = measureLufs (out2, sr);
        std::printf ("    %s: post-LEARN continuation %.2f LUFS, TP %.2f\n",
                     name.toRawUTF8(), lufs, truePeakDb (out2, sr));
        check (std::abs (lufs - (-14.0f)) < 2.0f, name + ": post-LEARN within 2 LU of -14");
        check (truePeakDb (out2, sr) <= GoldenEarsProcessor::lockedCeilingDb + 0.06f,
               name + ": post-LEARN under ceiling");
    }
    const char* voices[3] = {
        "/home/hatch/workspace/made-for-this/newA.wav",
        "/home/hatch/workspace/made-for-this/newB.wav",
        "/home/hatch/workspace/made-for-this/newC.wav"
    };
    for (auto* path : voices)
    {
        juce::AudioBuffer<float> file;
        double sr = 0.0;
        if (! loadWav (path, file, sr))
        {
            check (false, juce::String ("could not load voice take: ") + path);
            continue;
        }
        const juce::String name = juce::File (path).getFileName();
        const int take = juce::jmin (file.getNumSamples(), (int) (sr * 30.0));
        auto slice = windowOf (file, 0, take);
        auto p = makeProc (sr, 512);
        auto out = renderInto (*p, slice, 512);
        check (countNonFinite (out) == 0, name + ": voice render finite");
        check (truePeakDb (out, sr) <= GoldenEarsProcessor::lockedCeilingDb + 0.06f,
               name + ": voice render under ceiling");
        // A full trainer round on the real voice.
        juce::AudioBuffer<float> tiny (2, 256);
        tiny.clear();
        juce::MidiBuffer midi;
        setBool (*p, "trainstart", true);
        p->processBlock (tiny, midi);
        check (p->getTrainActive(), name + ": trainer round starts on a real voice");
        setBool (*p, "trainab", true);
        auto outB = renderInto (*p, slice, 512);
        check (countNonFinite (outB) == 0, name + ": boosted voice render finite");
        setParam (*p, "trainguess", (float) (p->getTrainBand() + 1));
        p->processBlock (tiny, midi);
        check (p->getTrainVerdict() == 1 && p->getTrainXp() == 100,
               name + ": correct answer on a real voice banks exactly 100 XP");
    }
    // Synthetic voices (labelled as such): LEARN must land each
    // voice type without breaking the ceiling.
    for (float f0 : { 95.0f, 150.0f, 230.0f })
    {
        juce::AudioBuffer<float> voice;
        voiceSample (voice, 48000.0, f0, 12.0);
        auto p = makeProc();
        setBool (*p, "learn", true);
        auto out = renderInto (*p, voice, 512);
        check (p->getLearnStatus() == 2, "LEARN finishes on synthetic voice f0=" + juce::String (f0));
        check (countNonFinite (out) == 0, "synthetic voice render finite");
        check (truePeakDb (out, 48000.0) <= GoldenEarsProcessor::lockedCeilingDb + 0.06f,
               "synthetic voice under ceiling");
    }
}

//==============================================================================
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String mode = argc > 1 ? juce::String (argv[1]) : juce::String();
    if (mode == "render")
    {
        testEditor();
    }
    else if (mode == "gauntlet")
    {
        testTrainerSpecLock();
        testFixRoundLuna();
        testFixRound2Luna();
        testStability();
    }
    else
    {
        for (int pass = 1; pass <= 3; ++pass)
        {
            std::printf ("=== PASS %d ===\n", pass);
            testCeiling();
            testBitIdentical();
            testEq();
            testComp();
            testSat();
            testClip();
            testControls();
            testPresets();
            testAB();
            if (pass == 1)
            {
                testLearn();
                testState();
                testTrainerSpecLock();
                testFixRoundLuna();
                testFixRound2Luna();
            }
        }
        testStability();
        testEditor();
        testRealProgramme();
    }
    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
