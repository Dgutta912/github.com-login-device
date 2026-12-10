#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cmath>

//==============================================================================
// RBJ biquad coefficient makers (FIT's recipes, computed in double).
void GoldenEarsProcessor::Biquad::lowShelf (Biquad& b, double sr, double fc, double slope, double gainDb)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * juce::jmin (fc, sr * 0.45) / sr;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double alpha = sw / 2.0 * std::sqrt ((A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0);
    const double sq = 2.0 * std::sqrt (A) * alpha;
    const double b0 = A * ((A + 1.0) - (A - 1.0) * cw + sq);
    const double b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw);
    const double b2 = A * ((A + 1.0) - (A - 1.0) * cw - sq);
    const double a0 = (A + 1.0) + (A - 1.0) * cw + sq;
    const double a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw);
    const double a2 = (A + 1.0) + (A - 1.0) * cw - sq;
    b.b0 = (float) (b0 / a0); b.b1 = (float) (b1 / a0); b.b2 = (float) (b2 / a0);
    b.a1 = (float) (a1 / a0); b.a2 = (float) (a2 / a0);
}

void GoldenEarsProcessor::Biquad::highShelf (Biquad& b, double sr, double fc, double slope, double gainDb)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * juce::jmin (fc, sr * 0.45) / sr;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double alpha = sw / 2.0 * std::sqrt ((A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0);
    const double sq = 2.0 * std::sqrt (A) * alpha;
    const double b0 = A * ((A + 1.0) + (A - 1.0) * cw + sq);
    const double b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw);
    const double b2 = A * ((A + 1.0) + (A - 1.0) * cw - sq);
    const double a0 = (A + 1.0) - (A - 1.0) * cw + sq;
    const double a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw);
    const double a2 = (A + 1.0) - (A - 1.0) * cw - sq;
    b.b0 = (float) (b0 / a0); b.b1 = (float) (b1 / a0); b.b2 = (float) (b2 / a0);
    b.a1 = (float) (a1 / a0); b.a2 = (float) (a2 / a0);
}

void GoldenEarsProcessor::Biquad::peaking (Biquad& b, double sr, double fc, double q, double gainDb)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * juce::jmin (fc, sr * 0.45) / sr;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double alpha = sw / (2.0 * q);
    const double b0 = 1.0 + alpha * A, b1 = -2.0 * cw, b2 = 1.0 - alpha * A;
    const double a0 = 1.0 + alpha / A, a1 = -2.0 * cw, a2 = 1.0 - alpha / A;
    b.b0 = (float) (b0 / a0); b.b1 = (float) (b1 / a0); b.b2 = (float) (b2 / a0);
    b.a1 = (float) (a1 / a0); b.a2 = (float) (a2 / a0);
}

void GoldenEarsProcessor::Biquad::bandpass (Biquad& b, double sr, double fc, double q)
{
    const double w0 = 2.0 * juce::MathConstants<double>::pi * juce::jmin (fc, sr * 0.45) / sr;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double alpha = sw / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b.b0 = (float) (alpha / a0); b.b1 = 0.0f; b.b2 = (float) (-alpha / a0);
    b.a1 = (float) (-2.0 * cw / a0); b.a2 = (float) ((1.0 - alpha) / a0);
}

float GoldenEarsProcessor::Biquad::magnitudeDb (const Biquad& b, double sr, double freqHz) noexcept
{
    const double w = 2.0 * juce::MathConstants<double>::pi * freqHz / sr;
    const double cw = std::cos (w), cw2 = std::cos (2.0 * w);
    const double sw = std::sin (w), sw2 = std::sin (2.0 * w);
    const double nr = b.b0 + b.b1 * cw + b.b2 * cw2;
    const double ni = -(b.b1 * sw + b.b2 * sw2);
    const double dr = 1.0 + b.a1 * cw + b.a2 * cw2;
    const double di = -(b.a1 * sw + b.a2 * sw2);
    const double mag2 = (nr * nr + ni * ni) / juce::jmax (dr * dr + di * di, 1.0e-12);
    return (float) (10.0 * std::log10 (juce::jmax (mag2, 1.0e-12)));
}

float GoldenEarsProcessor::eqResponseDb (float eqlow, float eqmid, float eqhigh, float air,
                                         double sampleRate, double freqHz) noexcept
{
    Biquad b;
    float total = 0.0f;
    if (eqlow != 0.0f)  { Biquad::lowShelf  (b, sampleRate, 150.0, 0.9, eqlow);   total += Biquad::magnitudeDb (b, sampleRate, freqHz); }
    if (eqmid != 0.0f)  { Biquad::peaking   (b, sampleRate, 900.0, 0.9, eqmid);   total += Biquad::magnitudeDb (b, sampleRate, freqHz); }
    if (eqhigh != 0.0f) { Biquad::peaking   (b, sampleRate, 3200.0, 0.9, eqhigh); total += Biquad::magnitudeDb (b, sampleRate, freqHz); }
    if (air != 0.0f)    { Biquad::highShelf (b, sampleRate, 10000.0, 0.9, air);   total += Biquad::magnitudeDb (b, sampleRate, freqHz); }
    return total;
}

//==============================================================================
void GoldenEarsProcessor::KWeight::prepare (double sr)
{
    const double pi = juce::MathConstants<double>::pi;
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554193;
        const double K = std::tan (pi * f0 / sr), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        b0s = (float) ((Vh + Vb * K / Q + K * K) / a0);
        b1s = (float) (2.0 * (K * K - Vh) / a0);
        b2s = (float) ((Vh - Vb * K / Q + K * K) / a0);
        a1s = (float) (2.0 * (K * K - 1.0) / a0);
        a2s = (float) ((1.0 - K / Q + K * K) / a0);
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (pi * f0 / sr), d = 1.0 + K / Q + K * K;
        b0h = 1.0f; b1h = -2.0f; b2h = 1.0f;
        a1h = (float) (2.0 * (K * K - 1.0) / d);
        a2h = (float) ((1.0 - K / Q + K * K) / d);
    }
    reset();
}

void GoldenEarsProcessor::KWeight::reset()
{
    for (int ch = 0; ch < 2; ++ch)
        x1[ch] = x2[ch] = y1a[ch] = y2a[ch] = y1b[ch] = y2b[ch] = y1c[ch] = y2c[ch] = 0.0f;
}

//==============================================================================
void GoldenEarsProcessor::StripDSP::prepare (double sr)
{
    sampleRate = sr;
    reset();
    coefValid = false;
    rebuildCoefTargets();
    lastBuiltGains[0] = target.eqlow; lastBuiltGains[1] = target.eqmid;
    lastBuiltGains[2] = target.eqhigh; lastBuiltGains[3] = target.air;
    // Start exactly on the targets (no glide at prepare).
    for (int band = 0; band < 4; ++band)
        for (int i = 0; i < 5; ++i)
            eqCoefCur[band][i] = eqCoefTgt[band][i];
    cur = target;
    outGainCur = juce::Decibels::decibelsToGain (cur.output);
}

void GoldenEarsProcessor::StripDSP::reset()
{
    for (int band = 0; band < 4; ++band)
        for (int ch = 0; ch < 2; ++ch)
            eq[band][ch].reset();
    for (int ch = 0; ch < 2; ++ch) { detEnv[ch] = 0.0f; grEnv[ch] = 0.0f; }
    grAvg = 0.0f;
    grDbNow = 0.0f;
}

void GoldenEarsProcessor::StripDSP::resetToFactory()
{
    reset();
    target = StripSettings {}; // factory: EQ flat, comp 25 FET, sat 10, clip 20, out 0
    cur = target;
    coefValid = false;
    rebuildCoefTargets();
    lastBuiltGains[0] = target.eqlow; lastBuiltGains[1] = target.eqmid;
    lastBuiltGains[2] = target.eqhigh; lastBuiltGains[3] = target.air;
    for (int band = 0; band < 4; ++band)
        for (int i = 0; i < 5; ++i)
            eqCoefCur[band][i] = eqCoefTgt[band][i];
    outGainCur = 1.0f;
}

void GoldenEarsProcessor::StripDSP::setSettings (const StripSettings& s)
{
    target = s;
}

void GoldenEarsProcessor::StripDSP::rebuildCoefTargets()
{
    Biquad b;
    auto store = [this] (int band, const Biquad& q)
    {
        eqCoefTgt[band][0] = q.b0; eqCoefTgt[band][1] = q.b1; eqCoefTgt[band][2] = q.b2;
        eqCoefTgt[band][3] = q.a1; eqCoefTgt[band][4] = q.a2;
    };
    if (target.eqlow == 0.0f)  { b.setIdentity(); store (0, b); }
    else { Biquad::lowShelf (b, sampleRate, 150.0, 0.9, target.eqlow); store (0, b); }
    if (target.eqmid == 0.0f)  { b.setIdentity(); store (1, b); }
    else { Biquad::peaking (b, sampleRate, 900.0, 0.9, target.eqmid); store (1, b); }
    if (target.eqhigh == 0.0f) { b.setIdentity(); store (2, b); }
    else { Biquad::peaking (b, sampleRate, 3200.0, 0.9, target.eqhigh); store (2, b); }
    if (target.air == 0.0f)    { b.setIdentity(); store (3, b); }
    else { Biquad::highShelf (b, sampleRate, 10000.0, 0.9, target.air); store (3, b); }
    eqIdentity[0] = target.eqlow == 0.0f;
    eqIdentity[1] = target.eqmid == 0.0f;
    eqIdentity[2] = target.eqhigh == 0.0f;
    eqIdentity[3] = target.air == 0.0f;
    coefValid = true;
}

// Compressor gain (dB, <= 0 before makeup) for one channel/sample.
// FET: fast detector, fast gain moves, 4:1. OPTO: slow detector,
// slow gain moves, 2.5:1 - the two characters must measure
// differently on the same programme, and they do (suite section 5).
float GoldenEarsProcessor::StripDSP::compGainDb (int ch, float x) noexcept
{
    const float amt = cur.comp;
    if (amt <= 0.0f) return 0.0f;
    const bool opto = cur.compMode == 1;
    const double sr = sampleRate;
    const float in = std::abs (x);
    // Detector envelope.
    const float atkTau = opto ? 0.005f : 0.0002f;
    const float relTau = opto ? 0.200f : 0.050f;
    const float cAtk = (float) (1.0 - std::exp (-1.0 / (atkTau * sr)));
    const float cRel = (float) (1.0 - std::exp (-1.0 / (relTau * sr)));
    float& env = detEnv[ch];
    env += (in > env ? cAtk : cRel) * (in - env);
    const float detDb = juce::Decibels::gainToDecibels (juce::jmax (env, 1.0e-7f));
    const float thr = -amt * 0.30f;
    const float ratio = opto ? 2.5f : 4.0f;
    const float knee = 6.0f;
    const float over = detDb - thr;
    float gr = 0.0f;
    if (over > knee * 0.5f)
        gr = (1.0f - 1.0f / ratio) * (over - knee * 0.5f);
    else if (over > -knee * 0.5f)
    {
        const float t = (over + knee * 0.5f) / knee;
        gr = (1.0f - 1.0f / ratio) * knee * 0.5f * t * t;
    }
    // Gain smoothing: FET moves fast both ways, OPTO is lazy.
    const float gAtkTau = opto ? 0.010f : 0.0001f;
    const float gRelTau = opto ? 0.250f : 0.060f;
    const float gAtk = (float) (1.0 - std::exp (-1.0 / (gAtkTau * sr)));
    const float gRel = (float) (1.0 - std::exp (-1.0 / (gRelTau * sr)));
    float& g = grEnv[ch];
    g += (gr > g ? gAtk : gRel) * (gr - g);
    // Slow average GR drives the auto makeup.
    grAvg += (float) (1.0 - std::exp (-1.0 / (0.5 * sr))) * (g - grAvg);
    const float makeup = juce::jmin (grAvg * 0.7f, 9.0f);
    return -g + makeup;
}

float GoldenEarsProcessor::StripDSP::process (int ch, float x) noexcept
{
    // EQ (coefficients interpolated toward targets each frame by
    // the owner; identity bands are skipped exactly).
    for (int band = 0; band < 4; ++band)
    {
        if (eqIdentity[band]) continue;
        auto& q = eq[band][ch];
        q.b0 = eqCoefCur[band][0]; q.b1 = eqCoefCur[band][1]; q.b2 = eqCoefCur[band][2];
        q.a1 = eqCoefCur[band][3]; q.a2 = eqCoefCur[band][4];
        x = q.process (x);
    }
    // SAT: blended tanh - at 0 the dry term is the whole signal,
    // bit-exact.
    const float s = cur.sat * 0.01f;
    if (s > 0.0f)
    {
        const float drive = 1.0f + 4.0f * s;
        const float wet = std::tanh (drive * x) / std::tanh (drive);
        x = (1.0f - s) * x + s * wet;
    }
    // COMP.
    if (cur.comp > 0.0f)
    {
        const float gdb = compGainDb (ch, x);
        grDbNow = juce::jmax (grDbNow, grEnv[ch]);
        x *= juce::Decibels::decibelsToGain (gdb);
    }
    // CLIP: soft clip toward a 0 dBFS asymptote; identity at 0
    // and identity below the threshold.
    const float c = cur.clip;
    if (c > 0.0f)
    {
        const float t = juce::Decibels::decibelsToGain (-c * 0.18f);
        const float ax = std::abs (x);
        if (ax > t)
        {
            const float soft = t + (1.0f - t) * std::tanh ((ax - t) / (1.0f - t));
            x = (x < 0.0f ? -soft : soft);
        }
    }
    // OUTPUT trim (gain itself is smoothed by the owner).
    x *= outGainCur;
    return x;
}

// Advance the strip's smoothed settings + coefficients by one
// sample frame. Called once per frame (not per channel).
void GoldenEarsProcessor::StripDSP::beginFrame()
{
    auto& dsp = *this;
    const double sr = dsp.sampleRate;
    const float a = (float) (1.0 - std::exp (-1.0 / (0.015 * sr))); // ~15 ms
    auto lerpSnap = [a] (float curV, float tgt) noexcept
    {
        const float v = curV + a * (tgt - curV);
        return std::abs (tgt - v) < 0.001f ? tgt : v;
    };
    auto& cur = dsp.cur;
    auto& tgt = dsp.target;
    cur.eqlow = lerpSnap (cur.eqlow, tgt.eqlow);
    cur.eqmid = lerpSnap (cur.eqmid, tgt.eqmid);
    cur.eqhigh = lerpSnap (cur.eqhigh, tgt.eqhigh);
    cur.air = lerpSnap (cur.air, tgt.air);
    cur.comp = lerpSnap (cur.comp, tgt.comp);
    cur.sat = lerpSnap (cur.sat, tgt.sat);
    cur.clip = lerpSnap (cur.clip, tgt.clip);
    cur.output = lerpSnap (cur.output, tgt.output);
    cur.compMode = tgt.compMode;
    // Rebuild coefficient targets when the smoothed gains have
    // moved enough to matter, then walk the live coefficients.
    const float gains[4] = { cur.eqlow, cur.eqmid, cur.eqhigh, cur.air };
    bool needBuild = ! dsp.coefValid;
    for (int band = 0; band < 4; ++band)
        if (std::abs (gains[band] - dsp.lastBuiltGains[band]) > 0.02f) needBuild = true;
    if (needBuild)
    {
        // Build from the SMOOTHED gains (temporarily park them in
        // target, which rebuildCoefTargets reads).
        auto saved = dsp.target;
        dsp.target.eqlow = gains[0]; dsp.target.eqmid = gains[1];
        dsp.target.eqhigh = gains[2]; dsp.target.air = gains[3];
        dsp.rebuildCoefTargets();
        dsp.target = saved;
        for (int band = 0; band < 4; ++band) dsp.lastBuiltGains[band] = gains[band];
    }
    const float ca = (float) (1.0 - std::exp (-1.0 / (0.008 * sr))); // ~8 ms
    for (int band = 0; band < 4; ++band)
    {
        for (int i = 0; i < 5; ++i)
        {
            float& v = dsp.eqCoefCur[band][i];
            v += ca * (dsp.eqCoefTgt[band][i] - v);
            if (std::abs (dsp.eqCoefTgt[band][i] - v) < 1.0e-6f) v = dsp.eqCoefTgt[band][i];
        }
        dsp.eqIdentity[band] = (gains[band] == 0.0f);
    }
    const float targetGain = juce::Decibels::decibelsToGain (cur.output);
    dsp.outGainCur += a * (targetGain - dsp.outGainCur);
    if (std::abs (targetGain - dsp.outGainCur) < 1.0e-5f) dsp.outGainCur = targetGain;
    dsp.grDbNow = 0.0f;
}

//==============================================================================
void GoldenEarsProcessor::SpecBank::prepare (double sr)
{
    for (int band = 0; band < numSpecBands; ++band)
        for (int ch = 0; ch < 2; ++ch)
        {
            Biquad::bandpass (bp[band][ch], sr, juce::jmin ((double) specCentreHz (band), sr * 0.45), 1.2);
            bp[band][ch].reset();
        }
}

void GoldenEarsProcessor::SpecBank::reset()
{
    for (int band = 0; band < numSpecBands; ++band)
        for (int ch = 0; ch < 2; ++ch)
            bp[band][ch].reset();
}

void GoldenEarsProcessor::BalanceBank::prepare (double sr)
{
    for (int band = 0; band < numBands; ++band)
        for (int ch = 0; ch < 2; ++ch)
            for (int sec = 0; sec < 2; ++sec)
            {
                Biquad::bandpass (bp[band][ch][sec], sr, juce::jmin ((double) centreHz[band], sr * 0.45), 0.7);
                bp[band][ch][sec].reset();
            }
}

void GoldenEarsProcessor::BalanceBank::reset()
{
    for (int band = 0; band < numBands; ++band)
        for (int ch = 0; ch < 2; ++ch)
            for (int sec = 0; sec < 2; ++sec)
                bp[band][ch][sec].reset();
}

//==============================================================================
void GoldenEarsProcessor::Catcher::prepare (double sr, int maxBlockSize)
{
    // Kaiser-windowed sinc kernel, 4 phases, DC-exact per phase
    // (the harness meter's construction - it reads DC and sine
    // references exactly).
    const double beta = 8.0;
    auto besselI0 = [] (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 30; ++k)
        {
            term *= (x * x) / (4.0 * k * k);
            sum += term;
            if (term < 1e-12 * sum) break;
        }
        return sum;
    };
    for (int p = 0; p < 4; ++p)
    {
        double sum = 0.0;
        for (int k = -half; k < half; ++k)
        {
            const double x = k + (double) p / 4.0;
            const double sinc = (std::abs (x) < 1e-9) ? 1.0
                                : std::sin (juce::MathConstants<double>::pi * x)
                                  / (juce::MathConstants<double>::pi * x);
            const double r = x / half;
            const double w = (std::abs (r) >= 1.0) ? 0.0
                             : besselI0 (beta * std::sqrt (1.0 - r * r)) / besselI0 (beta);
            kernel[p][k + half] = sinc * w;
            sum += kernel[p][k + half];
        }
        for (int k = 0; k < 2 * half; ++k) kernel[p][k] /= sum;
    }
    int size = 1024;
    while (size < maxBlockSize + 2 * lookahead + 256) size *= 2;
    for (int ch = 0; ch < 2; ++ch)
    {
        ring[ch].assign ((size_t) size, 0.0f);
    }
    reqGain.assign ((size_t) size, 1.0f);
    ringMask = size - 1;
    atkCoeff = (float) (1.0 - std::exp (-1.0 / (0.0001 * sr)));  // ~0.1 ms
    relCoeff = (float) (1.0 - std::exp (-1.0 / (0.040 * sr)));   // ~40 ms
    reset();
}

void GoldenEarsProcessor::Catcher::reset()
{
    for (int ch = 0; ch < 2; ++ch)
        std::fill (ring[ch].begin(), ring[ch].end(), 0.0f);
    std::fill (reqGain.begin(), reqGain.end(), 1.0f);
    inCount = 0;
    env = 1.0f;
}

float GoldenEarsProcessor::Catcher::peakEstFrame (int ch, long centre) const noexcept
{
    // Sample-domain max first: if the whole kernel neighbourhood
    // is far under the target, the interpolated peak cannot
    // threaten (fast path, and the common case).
    float smax = 0.0f;
    for (long k = -half; k < half; ++k)
    {
        const long idx = centre - k;
        if (idx < 0) continue;
        smax = juce::jmax (smax, std::abs (ring[ch][(size_t) (idx & ringMask)]));
    }
    const float targetLin = juce::Decibels::decibelsToGain (targetDb);
    if (smax < targetLin * 0.5f) return smax;
    float peak = smax;
    for (int p = 1; p < 4; ++p)
    {
        double acc = 0.0;
        for (long k = -half; k < half; ++k)
        {
            const long idx = centre - k;
            if (idx < 0) continue;
            acc += kernel[p][k + half] * ring[ch][(size_t) (idx & ringMask)];
        }
        peak = juce::jmax (peak, (float) std::abs (acc));
    }
    return peak;
}

void GoldenEarsProcessor::Catcher::processFrame (float& ch0, float& ch1, int numChannels) noexcept
{
    ring[0][(size_t) (inCount & ringMask)] = ch0;
    if (numChannels > 1) ring[1][(size_t) (inCount & ringMask)] = ch1;
    // The newest fully-supported estimate position trails the
    // input by `half` (every kernel tap is a real sample).
    const long q = inCount - half;
    if (q >= 0)
    {
        float peak = peakEstFrame (0, q);
        if (numChannels > 1) peak = juce::jmax (peak, peakEstFrame (1, q));
        const float targetLin = juce::Decibels::decibelsToGain (targetDb);
        reqGain[(size_t) (q & ringMask)] = peak > targetLin ? targetLin / peak : 1.0f;
    }
    const long o = inCount - lookahead;
    ++inCount;
    if (o < 0) { ch0 = 0.0f; ch1 = 0.0f; return; }
    // Gain for the departing frame: the minimum requirement over
    // the frames whose reconstruction it touches.
    float gRaw = reqGain[(size_t) (q & ringMask)];
    for (long j = o - half; j <= o + half - 16; ++j)
    {
        if (j < 0) continue;
        gRaw = juce::jmin (gRaw, reqGain[(size_t) (j & ringMask)]);
    }
    if (gRaw < env) env += (gRaw - env) * atkCoeff;
    else            env += (gRaw - env) * relCoeff;
    if (gRaw >= 1.0f && env > 0.9995f) env = 1.0f;
    ch0 = ring[0][(size_t) (o & ringMask)] * env;
    if (numChannels > 1) ch1 = ring[1][(size_t) (o & ringMask)] * env;
}

//==============================================================================
GoldenEarsProcessor::GoldenEarsProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    eqParam       = apvts.getRawParameterValue ("eq");
    eqlowParam    = apvts.getRawParameterValue ("eqlow");
    eqmidParam    = apvts.getRawParameterValue ("eqmid");
    eqhighParam   = apvts.getRawParameterValue ("eqhigh");
    airParam      = apvts.getRawParameterValue ("air");
    compParam     = apvts.getRawParameterValue ("comp");
    compmodeParam = apvts.getRawParameterValue ("compmode");
    satParam      = apvts.getRawParameterValue ("sat");
    clipParam     = apvts.getRawParameterValue ("clip");
    outputParam   = apvts.getRawParameterValue ("output");
    learnParam    = apvts.getRawParameterValue ("learn");
    bypassParam   = apvts.getRawParameterValue ("bypass");
    trainStartParam  = apvts.getRawParameterValue ("trainstart");
    trainAbParam     = apvts.getRawParameterValue ("trainab");
    trainGuessParam  = apvts.getRawParameterValue ("trainguess");
    trainRng.setSeedRandomly();
    setLatencySamples (catcherLatency);
}

juce::AudioProcessorValueTreeState::ParameterLayout GoldenEarsProcessor::createParameterLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> params;
    auto band = [] (const char* id, const char* name)
    {
        return std::make_unique<AudioParameterFloat> (
            ParameterID { id, 1 }, name,
            NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            AudioParameterFloatAttributes().withLabel ("dB"));
    };
    params.push_back (band ("eqlow", "EQ Low"));
    params.push_back (band ("eqmid", "EQ Mid"));
    params.push_back (band ("eqhigh", "EQ High"));
    params.push_back (band ("eq", "EQ")); // the face's single EQ knob: balance scale, -12..+12 as printed on the design
    params.push_back (band ("air", "Air"));
    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "comp", 1 }, "Comp",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 25.0f));
    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "compmode", 1 }, "Comp Mode", StringArray { "FET", "OPTO" }, 0));
    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "sat", 1 }, "Sat",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 10.0f));
    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "clip", 1 }, "Clip",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 20.0f));
    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "output", 1 }, "Output",
        NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("dB")));
    params.push_back (std::make_unique<AudioParameterBool> (
        ParameterID { "learn", 1 }, "Learn", false));
    params.push_back (std::make_unique<AudioParameterBool> (
        ParameterID { "bypass", 1 }, "Bypass", false));
    params.push_back (std::make_unique<AudioParameterBool> (
        ParameterID { "trainstart", 1 }, "Train Start", false));
    params.push_back (std::make_unique<AudioParameterBool> (
        ParameterID { "trainab", 1 }, "Train B", false));
    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "trainguess", 1 }, "Train Guess",
        StringArray { "-", "250", "1k", "4k", "8k" }, 0));
    return { params.begin(), params.end() };
}

//==============================================================================
void GoldenEarsProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    lastBlockSize = samplesPerBlock;
    inK.prepare (sampleRate); outK.prepare (sampleRate);
    learnK.prepare (sampleRate); shadowK.prepare (sampleRate); shadowInK.prepare (sampleRate);
    specBank.prepare (sampleRate);
    balanceBank.prepare (sampleRate);
    catcher.prepare (sampleRate, samplesPerBlock);

    StripSettings s;
    {
        const float f = eqScale (eqParam->load());
        s.eqlow = eqlowParam->load() * f; s.eqmid = eqmidParam->load() * f;
        s.eqhigh = eqhighParam->load() * f;
    }
    s.air = airParam->load();
    s.comp = compParam->load(); s.compMode = (int) compmodeParam->load();
    s.sat = satParam->load(); s.clip = clipParam->load();
    s.output = outputParam->load();
    strip.setSettings (s);
    strip.prepare (sampleRate);
    shadowStrip.setSettings (s);
    shadowStrip.prepare (sampleRate);
    smoothed = s;

    for (int ch = 0; ch < 2; ++ch)
    {
        Biquad::peaking (trainBoost[ch], sampleRate, 1000.0, 1.1, trainBoostDb);
        trainBoost[ch].reset();
    }
    trainBoostMix = 0.0f;
    trainBoostGainDbCur = trainBoostDb;

    dispInMs = 0.0; dispOutMs = 0.0; dispPeakDbF = -70.0f;
    for (int band = 0; band < numSpecBands; ++band) specSmooth[band] = 0.0f;
    prepared = true;
    setLatencySamples (catcherLatency);
}

void GoldenEarsProcessor::releaseResources() {}

bool GoldenEarsProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

//==============================================================================
static float ceilingClampSample (float x) noexcept
{
    // Identity below -4 dBFS (3 dB under the locked ceiling),
    // then a tanh rounding whose asymptote sits at -2 dBFS. The
    // true-peak catcher behind it does the precise work.
    const float t = 0.63095734f; // -4 dBFS
    const float ax = std::abs (x);
    if (ax <= t) return x;
    const float asym = 0.79432823f; // -2 dBFS
    const float y = t + (asym - t) * std::tanh ((ax - t) / (asym - t));
    return x < 0.0f ? -y : y;
}

void GoldenEarsProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numCh = juce::jmin (buffer.getNumChannels(), 2);
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0) return;
    const double sr = currentSampleRate;
    const double blockDur = numSamples / sr;

    const bool bypassed = bypassParam->load() > 0.5f;

    // Input metering taps (always run: the graph and readouts
    // stay alive in bypass, showing the dry signal).
    double inMsSum = 0.0;
    float inPeak = 0.0f;
    {
        float specMs[numSpecBands] {};
        for (int i = 0; i < numSamples; ++i)
        {
            for (int ch = 0; ch < numCh; ++ch)
            {
                const float x = buffer.getSample (ch, i);
                inPeak = juce::jmax (inPeak, std::abs (x));
                const float w = inK.process (ch, x);
                inMsSum += (double) w * w;
                for (int band = 0; band < numSpecBands; ++band)
                {
                    const float bp = specBank.process (band, ch, x);
                    specMs[band] += (double) bp * bp;
                }
            }
        }
        const float rel = (float) (1.0 - std::exp (-blockDur / 0.120));
        for (int band = 0; band < numSpecBands; ++band)
        {
            const float inst = specMs[band] / (float) juce::jmax (numSamples, 1);
            specSmooth[band] += rel * (inst - specSmooth[band]);
            specDb[band].store (juce::Decibels::gainToDecibels (std::sqrt (juce::jmax (specSmooth[band], 1.0e-12f))) - 12.0f,
                                std::memory_order_relaxed);
        }
    }

    // Input peak-hold for the editor's signal gate (fix round
    // C): same 9 dB/s release family as the output peak readout.
    {
        const float inPeakDbNow = juce::Decibels::gainToDecibels (juce::jmax (inPeak, 1.0e-7f));
        dispInPeakDbF = juce::jmax (inPeakDbNow, dispInPeakDbF - (float) (9.0 * blockDur));
        inPeakDb.store (dispInPeakDbF, std::memory_order_relaxed);
    }

    if (bypassed)
    {
        // Trainer commands are momentary: service and EAT
        // them even in bypass (fix round 2, defect Q6). Left
        // unserviced behind this early return, a display
        // press made while bypassed sat at 1 and fired a
        // round the moment bypass lifted - a command from a
        // moment that had already passed.
        eatTrainCommands();
        // Bit-identical: the buffer is the output. Publish the
        // input as the output reading and leave.
        updateDisplayMeters (inMsSum / juce::jmax (numSamples, 1), inMsSum / juce::jmax (numSamples, 1),
                             inPeak, numSamples, blockDur);
        return;
    }

    // LEARN stall settle (fix round C): the editor's wall
    // clock saw the listen freeze (host stopped feeding blocks
    // past the no-signal window) - land in the truthful
    // no-signal end state on this block.
    if (learnAbortRequested.exchange (false, std::memory_order_relaxed) && learnArmed)
    {
        learnArmed = false;
        shadowRunning = false;
        learnStatus.store (3, std::memory_order_relaxed);
        turnLearnToggleOff();
    }

    // LEARN edge + analysis (dry input, before anything touches it).
    const bool learnNow = learnParam->load() > 0.5f;
    if (learnNow && ! learnPrevParam)
    {
        learnArmed = true;
        resetLearnAccumulators();
        learnStatus.store (1, std::memory_order_relaxed);
        cancelLearnGlide();
        clearTrainVerdict(); // a LEARN press wipes a stale verdict (fix round A)
    }
    learnPrevParam = learnNow;
    if (! learnNow && learnArmed)
    {
        // The user toggled LEARN off mid-listen: cancel cleanly,
        // nothing applied (sibling behaviour).
        learnArmed = false;
        shadowRunning = false;
        learnStatus.store (hasLearnedValues ? 2 : 0, std::memory_order_relaxed);
    }
    if (learnArmed)
        updateLearn (buffer, numCh, numSamples);

    // Trainer commands (edges, once per block).
    const bool startNow = trainStartParam->load() > 0.5f;
    if (startNow && ! trainPrevStart && ! trainActive.load (std::memory_order_relaxed))
        startTrainRound();
    else if (startNow)
        consumeTrainStartParam(); // ANY press that does not start a round is
                                  // eaten in the block that sees it: mid-round
                                  // (fix round A) or with its edge already
                                  // spent (fix round 2). The old code left
                                  // the spent-edge case unconsumed - the
                                  // parameter sat at 1 with the edge
                                  // detector tripped, and no later press
                                  // could ever start a round again.
    trainPrevStart = trainStartParam->load() > 0.5f;
    const int guessNow = (int) trainGuessParam->load();
    if (guessNow != trainPrevGuess)
    {
        if (guessNow >= 1 && trainActive.load (std::memory_order_relaxed))
            consumeTrainGuess (guessNow - 1); // resets the value; edge memory rests at 0
        else
        {
            if (guessNow >= 1)
            {
                // A guess with no live round (a stray answer
                // poke, a host automation write) is a spent
                // command: eat the VALUE, not just the edge
                // memory. Parked at band+1 it makes no edge
                // when the user answers the next round with
                // that same band - the round could never be
                // answered (fix round 2, defect Q1).
                if (auto* gp = apvts.getParameter ("trainguess"))
                    gp->setValueNotifyingHost (0.0f);
            }
            trainPrevGuess = 0;
        }
    }

    // Strip target settings from the live parameters. The EQ
    // face knob scales the three balance bands (see header).
    StripSettings target;
    {
        const float f = eqScale (eqParam->load());
        target.eqlow = eqlowParam->load() * f; target.eqmid = eqmidParam->load() * f;
        target.eqhigh = eqhighParam->load() * f;
    }
    target.air = airParam->load();
    target.comp = compParam->load(); target.compMode = (int) compmodeParam->load();
    target.sat = satParam->load(); target.clip = clipParam->load();
    target.output = outputParam->load();
    strip.setSettings (target);

    stepLearnGlide();

    // Trainer boost biquad follows the round's secret band.
    const int band = trainBandAtomic.load (std::memory_order_relaxed);
    if (band != lastBoostBand)
    {
        for (int ch = 0; ch < 2; ++ch)
            Biquad::peaking (trainBoost[ch], sr, trainBandHz[juce::jlimit (0, 3, band)], 1.1, trainBoostDb);
        lastBoostBand = band;
    }
    const float boostTarget = (trainActive.load (std::memory_order_relaxed)
                               && trainAbParam->load() > 0.5f) ? 1.0f : 0.0f;
    const float boostCoeff = (float) (1.0 - std::exp (-1.0 / (0.005 * sr)));

    double outMsSum = 0.0;
    float outPeak = 0.0f;
    float blockGr = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        trainBoostMix += boostCoeff * (boostTarget - trainBoostMix);
        if (std::abs (boostTarget - trainBoostMix) < 1.0e-4f) trainBoostMix = boostTarget;
        strip.beginFrame();
        float frame[2] = { 0.0f, 0.0f };
        for (int ch = 0; ch < numCh; ++ch)
        {
            float x = buffer.getSample (ch, i);
            if (trainBoostMix > 0.0f)
            {
                const float boosted = trainBoost[ch].process (x);
                x += (boosted - x) * trainBoostMix;
            }
            else
            {
                // Keep the boost filter's state warm without
                // letting it touch the signal (contribution is
                // exactly 0.0 when the mix is 0).
                trainBoost[ch].process (x);
            }
            float y = strip.process (ch, x);
            y = ceilingClampSample (y);
            if (! std::isfinite (y)) y = 0.0f; // NaN firewall
            frame[ch] = y;
        }
        blockGr = juce::jmax (blockGr, strip.grDbNow);
        catcher.processFrame (frame[0], frame[1], numCh);
        for (int ch = 0; ch < numCh; ++ch)
        {
            const float y = frame[ch];
            buffer.setSample (ch, i, y);
            outPeak = juce::jmax (outPeak, std::abs (y));
            const float w = outK.process (ch, y);
            outMsSum += (double) w * w;
        }
    }
    grDb.store (blockGr, std::memory_order_relaxed);
    updateDisplayMeters (inMsSum / juce::jmax (numSamples, 1), outMsSum / juce::jmax (numSamples, 1),
                         outPeak, numSamples, blockDur);
}

void GoldenEarsProcessor::updateDisplayMeters (double inBlockMs, double outBlockMs,
                                               float blockPeakLin, int, double blockDurSec)
{
    const double decay = std::exp (-blockDurSec / 1.0); // ~3 s short-term
    dispInMs = dispInMs * decay + inBlockMs * (1.0 - decay);
    dispOutMs = dispOutMs * decay + outBlockMs * (1.0 - decay);
    inLufsDb.store ((float) (-0.691 + 10.0 * std::log10 (juce::jmax (dispInMs, 1.0e-9))),
                    std::memory_order_relaxed);
    outLufsDb.store ((float) (-0.691 + 10.0 * std::log10 (juce::jmax (dispOutMs, 1.0e-9))),
                     std::memory_order_relaxed);
    const float peakDb = juce::Decibels::gainToDecibels (juce::jmax (blockPeakLin, 1.0e-7f));
    dispPeakDbF = juce::jmax (peakDb, dispPeakDbF - (float) (9.0 * blockDurSec));
    outPeakDb.store (dispPeakDbF, std::memory_order_relaxed);
}

//==============================================================================
// LEARN. Analysis runs on the dry input while armed; a shadow
// strip with the running candidate settings runs on the same
// programme (from 0.5 s in, once the balance reading is stable),
// so the OUTPUT solve at finalize is measured, not guessed.
void GoldenEarsProcessor::resetLearnAccumulators()
{
    learnWeightedSum = 0.0; learnSampleCount = 0.0;
    shadowWeightedSum = 0.0; shadowSampleCount = 0.0;
    shadowInputSum = 0.0;
    for (int band = 0; band < BalanceBank::numBands; ++band) learnBandMs[band] = 0.0;
    learnPeakLin = 0.0; learnRmsSum = 0.0;
    learnSignalSeconds = 0.0; learnElapsedTotal = 0.0;
    shadowRunning = false;
    learnK.reset(); shadowK.reset(); shadowInK.reset();
    balanceBank.reset();
    // Every LEARN press starts the shadow from the same factory
    // state, so the landing cannot depend on where the shadow
    // happened to be sitting (absolute landings, press after
    // press - the no-stacking law).
    shadowStrip.resetToFactory();
}

void GoldenEarsProcessor::computeLearnCandidate()
{
    const double count = juce::jmax (learnSampleCount, 1.0);
    // Band balance: each band's level against the mean of the
    // four, corrected part-way (0.6) toward the target profile.
    double bandDb[BalanceBank::numBands];
    double meanDb = 0.0;
    for (int band = 0; band < BalanceBank::numBands; ++band)
    {
        bandDb[band] = 10.0 * std::log10 (juce::jmax (learnBandMs[band] / count, 1.0e-12));
        meanDb += bandDb[band];
    }
    meanDb /= BalanceBank::numBands;
    static constexpr float targetProfile[BalanceBank::numBands] = { 1.5f, 0.5f, 0.0f, -2.0f };
    float gains[BalanceBank::numBands];
    for (int band = 0; band < BalanceBank::numBands; ++band)
    {
        const float rel = (float) (bandDb[band] - meanDb);
        gains[band] = juce::jlimit (-6.0f, 6.0f, 0.6f * (targetProfile[band] - rel));
    }
    learnCandidate.eqlow = gains[0];
    learnCandidate.eqmid = gains[1];
    learnCandidate.eqhigh = gains[2];
    learnCandidate.air = gains[3];

    const float peakDb = juce::Decibels::gainToDecibels ((float) juce::jmax (learnPeakLin, 1.0e-7));
    const float rmsDb = (float) (10.0 * std::log10 (juce::jmax (learnRmsSum / count, 1.0e-12)));
    const float crest = peakDb - rmsDb;
    learnCandidate.comp = juce::jlimit (10.0f, 65.0f, 12.0f + (crest - 10.0f) * 3.5f);
    learnCandidate.sat = crest >= 14.0f ? 18.0f : 8.0f;
    learnCandidate.clip = juce::jlimit (0.0f, 45.0f, (3.0f - peakDb) / 0.18f);
    learnCandidate.compMode = (int) compmodeParam->load(); // LEARN never switches the model
    learnCandidate.output = 0.0f; // solved at finalize from the shadow
}

void GoldenEarsProcessor::updateLearn (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples)
{
    const double blockDur = numSamples / currentSampleRate;
    learnElapsedTotal += blockDur;
    float blockPeak = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float x = buffer.getSample (ch, i);
            blockPeak = juce::jmax (blockPeak, std::abs (x));
            const float w = learnK.process (ch, x);
            learnWeightedSum += (double) w * w;
            learnRmsSum += (double) x * x;
            learnPeakLin = juce::jmax (learnPeakLin, (double) std::abs (x));
            for (int band = 0; band < BalanceBank::numBands; ++band)
            {
                const float bp = balanceBank.process (band, ch, x);
                learnBandMs[band] += (double) bp * bp;
            }
        }
        learnSampleCount += 1.0;
    }
    if (blockPeak > 1.0e-3f) // above -60 dBFS
        learnSignalSeconds += blockDur;

    computeLearnCandidate();

    // Shadow strip: run the candidate (without output trim) on
    // the same dry programme and K-weight what comes out.
    if (learnElapsedTotal > 0.5)
    {
        shadowRunning = true;
        StripSettings ss = learnCandidate;
        ss.output = 0.0f;
        shadowStrip.setSettings (ss);
        for (int i = 0; i < numSamples; ++i)
        {
            shadowStrip.beginFrame();
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float x = buffer.getSample (ch, i);
                const float y = shadowStrip.process (ch, x);
                const float w = shadowK.process (ch, y);
                shadowWeightedSum += (double) w * w;
                const float wi = shadowInK.process (ch, x);
                shadowInputSum += (double) wi * wi;
            }
            shadowSampleCount += 1.0;
        }
    }

    learnMeasuredLufs.store ((float) (-0.691 + 10.0 * std::log10 (
        juce::jmax (learnWeightedSum / juce::jmax (learnSampleCount, 1.0), 1.0e-12))),
        std::memory_order_relaxed);
    learnElapsedSeconds.store ((float) learnElapsedTotal, std::memory_order_relaxed);

    if (learnSignalSeconds >= 3.0)
        finalizeLearn (true);
    else if (learnElapsedTotal >= 10.0)
        finalizeLearn (learnSignalSeconds >= 1.5);
}

void GoldenEarsProcessor::finalizeLearn (bool applyResults)
{
    learnArmed = false;
    shadowRunning = false;
    if (applyResults && shadowSampleCount > 0.0)
    {
        computeLearnCandidate();
        // Chain-gain solve: the shadow measures what the
        // candidate chain DOES (its gain over its own window);
        // the trim then targets the FULL listen window's input
        // loudness plus that measured gain. No solver bias from
        // the shadow's shorter window.
        const double shadowLufs = -0.691 + 10.0 * std::log10 (
            juce::jmax (shadowWeightedSum / shadowSampleCount, 1.0e-12));
        const double shadowInLufs = -0.691 + 10.0 * std::log10 (
            juce::jmax (shadowInputSum / shadowSampleCount, 1.0e-12));
        const double fullInLufs = -0.691 + 10.0 * std::log10 (
            juce::jmax (learnWeightedSum / juce::jmax (learnSampleCount, 1.0), 1.0e-12));
        const double chainGain = shadowLufs - shadowInLufs;
        learnCandidate.output = juce::jlimit (-10.0f, 10.0f, (float) (-14.0 - (fullInLufs + chainGain)));
        // Glide every LEARN knob to the absolute landing. The
        // last landing is the EQ face knob on 0: the candidate
        // balance IS the effective curve (scale exactly 1), so
        // what the shadow measured is what the user hears.
        const float vals[numLearnKnobs] = { learnCandidate.eqlow, learnCandidate.eqmid,
                                            learnCandidate.eqhigh, learnCandidate.air,
                                            learnCandidate.comp, learnCandidate.sat,
                                            learnCandidate.clip, learnCandidate.output,
                                            0.0f };
        for (int k = 0; k < numLearnKnobs; ++k)
        {
            learnedValues[k] = vals[k];
            if (auto* param = apvts.getParameter (learnKnobIds[k]))
                startLearnGlide (learnKnobIds[k], param->convertTo0to1 (vals[k]));
        }
        hasLearnedValues = true;
        // Seed the B slot with the learned sound (A-B law): B
        // starts from the current sound with the LEARN knobs
        // replaced by the learned landing.
        snapshotCurrent (abSlotA);
        for (int s = 0; s < numStripParams; ++s) abSlotB[s] = abSlotA[s];
        for (int k = 0; k < numLearnKnobs; ++k)
        {
            for (int s = 0; s < numStripParams; ++s)
                if (juce::String (stripIds[s]) == juce::String (learnKnobIds[k]))
                    abSlotB[s] = vals[k];
        }
        abInitialised = true;
        learnStatus.store (2, std::memory_order_relaxed);
        learnAutoFinalized.store (true, std::memory_order_relaxed);
    }
    else
    {
        learnStatus.store (3, std::memory_order_relaxed);
    }
    turnLearnToggleOff();
}

void GoldenEarsProcessor::turnLearnToggleOff()
{
    if (auto* p = apvts.getParameter ("learn"))
        if (p->getValue() > 0.5f)
            p->setValueNotifyingHost (0.0f);
}

//==============================================================================
// LEARN glide (sibling recipe): ~0.5 s of programme, smoothstep;
// a user grab mid-glide wins.
void GoldenEarsProcessor::startLearnGlide (const char* id, float to01)
{
    auto* param = apvts.getParameter (id);
    if (param == nullptr) return;
    for (int i = 0; i < learnGlideCount; ++i)
        if (juce::String (learnGlides[i].id) == juce::String (id))
        {
            learnGlides[i].from01 = param->getValue();
            learnGlides[i].to01 = to01;
            learnGlides[i].last01 = learnGlides[i].from01;
            return;
        }
    if (learnGlideCount >= numLearnKnobs) return;
    auto& g = learnGlides[learnGlideCount++];
    g.id = id;
    g.from01 = param->getValue();
    g.to01 = to01;
    g.last01 = g.from01;
    learnGlideStepsTotal = juce::jmax (1, (int) std::round (0.5 * currentSampleRate / juce::jmax (lastBlockSize, 1)));
    learnGlideStepsLeft = learnGlideStepsTotal;
}

void GoldenEarsProcessor::stepLearnGlide()
{
    if (learnGlideCount == 0 || learnGlideStepsLeft <= 0) return;
    const float t = 1.0f - (float) learnGlideStepsLeft / (float) juce::jmax (learnGlideStepsTotal, 1);
    const float smooth = t * t * (3.0f - 2.0f * t);
    for (int i = learnGlideCount - 1; i >= 0; --i)
    {
        auto& g = learnGlides[i];
        auto* param = apvts.getParameter (g.id);
        if (param == nullptr) continue;
        // User grab wins: the value no longer matches what the
        // glide last wrote. The threshold must clear the
        // parameters' own 0.1-unit step snapping (up to ~0.0021
        // normalised on the 24 dB ranges) or the glide cancels
        // itself on its own writes.
        if (std::abs (param->getValue() - g.last01) > 0.01f)
        {
            learnGlides[i] = learnGlides[--learnGlideCount];
            continue;
        }
        const float v = g.from01 + (g.to01 - g.from01) * smooth;
        param->setValueNotifyingHost (v);
        g.last01 = v;
    }
    if (--learnGlideStepsLeft <= 0)
    {
        // Land exactly on the targets.
        for (int i = 0; i < learnGlideCount; ++i)
            if (auto* param = apvts.getParameter (learnGlides[i].id))
                param->setValueNotifyingHost (learnGlides[i].to01);
        learnGlideCount = 0;
    }
}

void GoldenEarsProcessor::cancelLearnGlide()
{
    learnGlideCount = 0;
    learnGlideStepsLeft = 0;
}

//==============================================================================
// EAR TRAINING - Frequency Hunt.
const char* GoldenEarsProcessor::trainBandName (int band) noexcept
{
    static const char* names[numTrainBands] = { "250", "1k", "4k", "8k" };
    return names[juce::jlimit (0, numTrainBands - 1, band)];
}

const char* GoldenEarsProcessor::rankName (int rank) noexcept
{
    static const char* names[numRanks] = { "Assistant Engineer", "Mix Engineer",
                                           "Professional Mix Engineer", "Senior Mix Engineer",
                                           "Chief Audio Engineer" };
    return names[juce::jlimit (0, numRanks - 1, rank)];
}

bool GoldenEarsProcessor::getTrainListeningB() const noexcept
{
    return trainActive.load (std::memory_order_relaxed) && trainAbParam->load() > 0.5f;
}

void GoldenEarsProcessor::clearTrainVerdict()
{
    // Fix round A: a finished round's verdict (the display
    // text and the red/green plaque washes read these) must
    // never outlive the round. Score, XP, rounds answered and
    // rounds correct are history - they stay.
    trainVerdict.store (0, std::memory_order_relaxed);
    trainLastGuess.store (-1, std::memory_order_relaxed);
    trainLastAnswer.store (-1, std::memory_order_relaxed);
}

void GoldenEarsProcessor::requestLearnAbort()
{
    learnAbortRequested.store (true, std::memory_order_relaxed);
}

void GoldenEarsProcessor::consumeTrainStartParam()
{
    // The start command is momentary: eat it wherever it is
    // seen so a press can never sit at 1 and wedge the edge
    // detector (fix round A - the latch that froze the
    // trainer after one mid-round press).
    if (auto* p = apvts.getParameter ("trainstart"))
        if (p->getValue() > 0.5f) p->setValueNotifyingHost (0.0f);
}

void GoldenEarsProcessor::eatTrainCommands()
{
    // The bypass path's trainer service (fix round 2): the
    // momentary commands are consumed WITHOUT starting or
    // answering anything, and the edge memory is left at
    // rest, so a press made while bypassed neither pends
    // (fires late on unbypass) nor poisons the next round.
    consumeTrainStartParam();
    trainPrevStart = false;
    if ((int) trainGuessParam->load() >= 1)
        if (auto* gp = apvts.getParameter ("trainguess"))
            gp->setValueNotifyingHost (0.0f);
    trainPrevGuess = 0;
}

void GoldenEarsProcessor::startTrainRound()
{
    const int band = trainRng.nextInt (numTrainBands);
    trainBandAtomic.store (band, std::memory_order_relaxed);
    trainActive.store (true, std::memory_order_relaxed);
    trainRoundsStarted.store (trainRoundsStarted.load (std::memory_order_relaxed) + 1,
                              std::memory_order_relaxed);
    clearTrainVerdict(); // a new round starts from a clean board (fix round A)
    // Default the user's ear to A (the honest track) first; the
    // user flips to B when ready.
    if (auto* p = apvts.getParameter ("trainab"))
        if (p->getValue() > 0.5f) p->setValueNotifyingHost (0.0f);
    // Consume the start command so the button is momentary.
    consumeTrainStartParam();
    trainPrevStart = false;
}

void GoldenEarsProcessor::consumeTrainGuess (int guessBand)
{
    const int answer = trainBandAtomic.load (std::memory_order_relaxed);
    const bool correct = guessBand == answer;
    trainAnswered.store (trainAnswered.load (std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    if (correct)
    {
        trainCorrect.store (trainCorrect.load (std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        trainXp.store (trainXp.load (std::memory_order_relaxed) + xpPerCorrect, std::memory_order_relaxed);
    }
    trainLastGuess.store (guessBand, std::memory_order_relaxed);
    trainLastAnswer.store (answer, std::memory_order_relaxed);
    trainVerdict.store (correct ? 1 : 2, std::memory_order_relaxed);
    trainActive.store (false, std::memory_order_relaxed);
    // Consume the command: reset the guess choice so the same
    // answer can be picked again next round.
    if (auto* p = apvts.getParameter ("trainguess"))
        p->setValueNotifyingHost (0.0f);
    trainPrevGuess = 0;
}

//==============================================================================
// Presets.
struct GoldenPreset { float eqlow, eqmid, eqhigh, air, comp; int mode; float sat, clip, output; };
static const GoldenPreset goldenPresets[GoldenEarsProcessor::numPresets] =
{
    { 0.0f,  0.0f, 1.0f, 1.0f, 25.0f, 0, 10.0f, 20.0f, 0.0f }, // GUTTA First Lesson
    { 1.0f, -2.0f, 2.0f, 3.0f, 35.0f, 1, 15.0f, 15.0f, 0.0f }, // GUTTA Vocal Polish
    { 2.0f, -1.0f, 3.0f, 4.0f, 50.0f, 0, 25.0f, 35.0f, 1.0f }, // GUTTA Radio Ready
    { 3.0f,  2.0f, 0.0f,-1.0f, 20.0f, 1, 30.0f, 10.0f, 0.0f }, // GUTTA Warm Up
    { 2.0f,  0.0f, 4.0f, 5.0f, 70.0f, 0, 45.0f, 60.0f, 2.0f }, // GUTTA Full Send
};

const char* GoldenEarsProcessor::presetName (int index) noexcept
{
    static const char* names[numPresets] = { "GUTTA First Lesson", "GUTTA Vocal Polish",
                                             "GUTTA Radio Ready", "GUTTA Warm Up",
                                             "GUTTA Full Send" };
    return names[juce::jlimit (0, numPresets - 1, index)];
}

void GoldenEarsProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, numPresets - 1, index);
    cancelLearnGlide();
    const auto& p = goldenPresets[index];
    auto set = [this] (const char* id, float value)
    {
        if (auto* param = apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    };
    set ("eqlow", p.eqlow); set ("eqmid", p.eqmid); set ("eqhigh", p.eqhigh);
    set ("eq", 0.0f); // presets own the balance; the EQ face knob starts at centre (scale exactly 1)
    set ("air", p.air); set ("comp", p.comp); set ("compmode", (float) p.mode);
    set ("sat", p.sat); set ("clip", p.clip); set ("output", p.output);
    currentPreset = index;
    if (abInitialised)
        snapshotCurrent (abShowingB ? abSlotB : abSlotA);
}

//==============================================================================
// A-B snapshots.
void GoldenEarsProcessor::snapshotCurrent (float* dest) const
{
    for (int i = 0; i < numStripParams; ++i)
        dest[i] = apvts.getRawParameterValue (stripIds[i])->load();
}

void GoldenEarsProcessor::applySnapshot (const float* src)
{
    for (int i = 0; i < numStripParams; ++i)
        if (auto* param = apvts.getParameter (stripIds[i]))
            param->setValueNotifyingHost (param->convertTo0to1 (src[i]));
}

bool GoldenEarsProcessor::snapshotSane (const float* v) noexcept
{
    for (int i = 0; i < numStripParams; ++i)
        if (! std::isfinite (v[i])) return false;
    return true;
}

void GoldenEarsProcessor::toggleAB()
{
    if (! abInitialised)
    {
        snapshotCurrent (abSlotA);
        snapshotCurrent (abSlotB);
        abInitialised = true;
    }
    snapshotCurrent (abShowingB ? abSlotB : abSlotA);
    abShowingB = ! abShowingB;
    applySnapshot (abShowingB ? abSlotB : abSlotA);
}

//==============================================================================
void GoldenEarsProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    auto* extra = new juce::ValueTree ("GoldenEarsState");
    extra->setProperty ("preset", currentPreset, nullptr);
    extra->setProperty ("abShowingB", abShowingB, nullptr);
    extra->setProperty ("abInit", abInitialised, nullptr);
    for (int i = 0; i < numStripParams; ++i)
    {
        extra->setProperty ("slotA" + juce::String (i), (double) abSlotA[i], nullptr);
        extra->setProperty ("slotB" + juce::String (i), (double) abSlotB[i], nullptr);
    }
    extra->setProperty ("learnDone", hasLearnedValues, nullptr);
    for (int k = 0; k < numLearnKnobs; ++k)
        extra->setProperty ("learned" + juce::String (k), (double) learnedValues[k], nullptr);
    extra->setProperty ("trainAnswered", trainAnswered.load(), nullptr);
    extra->setProperty ("trainCorrect", trainCorrect.load(), nullptr);
    extra->setProperty ("trainXp", trainXp.load(), nullptr);
    extra->setProperty ("trainRounds", trainRoundsStarted.load(), nullptr);
    extra->setProperty ("trainActive", trainActive.load(), nullptr);
    extra->setProperty ("trainBand", trainBandAtomic.load(), nullptr);
    state.addChild (*extra, -1, nullptr);
    delete extra;
    juce::MemoryOutputStream stream (destData, false);
    state.writeToStream (stream);
}

void GoldenEarsProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto tree = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (! tree.isValid()) return;
    apvts.replaceState (tree);
    // Sanitise the parameters themselves: a poisoned or hand-made
    // state must never leave a NaN sitting in a control (hosts
    // restore whatever was saved, including corrupt saves).
    for (auto* id : { "eq", "eqlow", "eqmid", "eqhigh", "air", "comp", "compmode", "sat",
                      "clip", "output", "learn", "bypass", "trainstart", "trainab", "trainguess" })
    {
        auto* raw = apvts.getRawParameterValue (id);
        if (raw != nullptr && ! std::isfinite (raw->load()))
            if (auto* param = apvts.getParameter (id))
                param->setValueNotifyingHost (param->getDefaultValue());
    }
    cancelLearnGlide();
    learnArmed = false;
    shadowRunning = false;

    auto extra = tree.getChildWithName ("GoldenEarsState");
    currentPreset = 0;
    abShowingB = false;
    abInitialised = false;
    hasLearnedValues = false;
    trainActive.store (false, std::memory_order_relaxed);
    trainVerdict.store (0, std::memory_order_relaxed);
    trainLastGuess.store (-1, std::memory_order_relaxed);
    trainLastAnswer.store (-1, std::memory_order_relaxed);
    if (extra.isValid())
    {
        currentPreset = juce::jlimit (0, numPresets - 1, (int) extra.getProperty ("preset", 0));
        abShowingB = (bool) extra.getProperty ("abShowingB", false);
        abInitialised = (bool) extra.getProperty ("abInit", false);
        for (int i = 0; i < numStripParams; ++i)
        {
            abSlotA[i] = (float) (double) extra.getProperty ("slotA" + juce::String (i), 0.0);
            abSlotB[i] = (float) (double) extra.getProperty ("slotB" + juce::String (i), 0.0);
            if (! std::isfinite (abSlotA[i])) abSlotA[i] = 0.0f;
            if (! std::isfinite (abSlotB[i])) abSlotB[i] = 0.0f;
        }
        if (! snapshotSane (abSlotA) || ! snapshotSane (abSlotB)) abInitialised = false;
        hasLearnedValues = (bool) extra.getProperty ("learnDone", false);
        for (int k = 0; k < numLearnKnobs; ++k)
        {
            learnedValues[k] = (float) (double) extra.getProperty ("learned" + juce::String (k), 0.0);
            if (! std::isfinite (learnedValues[k])) learnedValues[k] = 0.0f;
        }
        auto clampCount = [] (juce::var v)
        {
            return juce::jlimit (0, 1000000, (int) v);
        };
        trainAnswered.store (clampCount (extra.getProperty ("trainAnswered", 0)), std::memory_order_relaxed);
        trainCorrect.store (juce::jmin (clampCount (extra.getProperty ("trainCorrect", 0)),
                                        trainAnswered.load()), std::memory_order_relaxed);
        trainXp.store (clampCount (extra.getProperty ("trainXp", 0)), std::memory_order_relaxed);
        trainRoundsStarted.store (clampCount (extra.getProperty ("trainRounds", 0)), std::memory_order_relaxed);
        trainBandAtomic.store (juce::jlimit (0, numTrainBands - 1,
                                             (int) extra.getProperty ("trainBand", 0)), std::memory_order_relaxed);
        trainActive.store ((bool) extra.getProperty ("trainActive", false), std::memory_order_relaxed);
    }
    learnStatus.store (hasLearnedValues ? 2 : 0, std::memory_order_relaxed);
    // Trainer command parameters start from rest after a restore,
    // so a saved "guess" can never fire a phantom answer.
    resetTrainCommandParams();
    lastBoostBand = -1;
}

void GoldenEarsProcessor::resetTrainCommandParams()
{
    if (auto* p = apvts.getParameter ("trainstart"))
        if (p->getValue() > 0.5f) p->setValueNotifyingHost (0.0f);
    if (auto* p = apvts.getParameter ("trainguess"))
        if (p->getValue() != 0.0f) p->setValueNotifyingHost (0.0f);
    trainPrevStart = false;
    trainPrevGuess = 0;
}
