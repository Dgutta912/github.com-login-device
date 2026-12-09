#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cmath>

//==============================================================================
// Preset table: { drive dB, clip1 dB, clip2 dB, mix %, output dB }.
namespace
{
struct PresetDef { float drive, clip1, clip2, mix, output; };
constexpr PresetDef presetTable[TwinClipProcessor::numPresets] =
{
    {  6.0f,  -8.0f, -2.0f, 100.0f,  0.0f },  // GUTTA First Cut (default)
    {  4.0f,  -6.0f, -3.0f,  85.0f,  0.0f },  // GUTTA Velvet Cut
    { 14.0f, -12.0f, -1.5f, 100.0f, -1.0f },  // GUTTA War Cut
    {  9.0f,  -9.0f, -2.0f, 100.0f,  0.0f },  // GUTTA Radio Cut
    { 11.0f, -10.0f, -2.0f,  95.0f,  0.0f },  // GUTTA Still Cuttin'
};
constexpr const char* presetNames[TwinClipProcessor::numPresets] =
{
    "GUTTA First Cut", "GUTTA Velvet Cut", "GUTTA War Cut",
    "GUTTA Radio Cut", "GUTTA Still Cuttin'"
};

// Value ranges for the sanitiser, in snapshot order then learn order.
constexpr float snapshotMin[TwinClipProcessor::numSnapshotParams] =
    { 0.0f, -24.0f, -24.0f, 0.0f, -24.0f };
constexpr float snapshotMax[TwinClipProcessor::numSnapshotParams] =
    { 24.0f, 0.0f, 0.0f, 100.0f, 12.0f };
constexpr float learnMin[TwinClipProcessor::numLearnKnobs] = { 0.0f, -24.0f, -24.0f, 0.0f, -24.0f };
constexpr float learnMax[TwinClipProcessor::numLearnKnobs] = { 24.0f, 0.0f, 0.0f, 100.0f, 12.0f };

float sanitiseTo (double raw, float fallback, float lo, float hi) noexcept
{
    return std::isfinite (raw) ? (float) juce::jlimit ((double) lo, (double) hi, raw)
                               : fallback;
}
}

//==============================================================================
void TwinClipProcessor::KWeight::prepare (double sampleRate)
{
    const double pi = juce::MathConstants<double>::pi;

    // Pre-filter shelf (BS.1770): f0 1681.97 Hz, gain +3.9998 dB,
    // Q 0.7071752369554193.
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554193;
        const double K = std::tan (pi * f0 / sampleRate);
        const double Vh = std::pow (10.0, G / 20.0);
        const double Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        b0s = (float) ((Vh + Vb * K / Q + K * K) / a0);
        b1s = (float) ((2.0 * (K * K - Vh)) / a0);
        b2s = (float) ((Vh - Vb * K / Q + K * K) / a0);
        a1s = (float) ((2.0 * (K * K - 1.0)) / a0);
        a2s = (float) ((1.0 - K / Q + K * K) / a0);
    }
    // RLB high-pass (BS.1770): f0 38.135 Hz, Q 0.5003270373238773,
    // numerator (1, -2, 1).
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (pi * f0 / sampleRate);
        const double denom = 1.0 + K / Q + K * K;
        b0h = 1.0f; b1h = -2.0f; b2h = 1.0f;
        a1h = (float) ((2.0 * (K * K - 1.0)) / denom);
        a2h = (float) ((1.0 - K / Q + K * K) / denom);
    }
    reset();
}

void TwinClipProcessor::KWeight::reset()
{
    for (int i = 0; i < 2; ++i)
        x1[i] = x2[i] = y1a[i] = y2a[i] = y1b[i] = y2b[i] = y1c[i] = y2c[i] = 0.0f;
}

//==============================================================================
TwinClipProcessor::TwinClipProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    setLatencySamples (catcherLookahead);
    buildCatcherKernel();
    driveParam = apvts.getRawParameterValue ("drive");
    clip1Param = apvts.getRawParameterValue ("clip1");
    clip2Param = apvts.getRawParameterValue ("clip2");
    mixParam = apvts.getRawParameterValue ("mix");
    outputParam = apvts.getRawParameterValue ("output");
    learnParam = apvts.getRawParameterValue ("learn");
    bypassParam = apvts.getRawParameterValue ("bypass");
}

juce::AudioProcessorValueTreeState::ParameterLayout
TwinClipProcessor::createParameterLayout()
{
    using Range = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("drive", 1), "Drive",
        Range (0.0f, 24.0f, 0.1f), 6.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("clip1", 1), "Clip 1 Soft",
        Range (-24.0f, 0.0f, 0.1f), -8.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("clip2", 1), "Clip 2 Hard",
        Range (-24.0f, 0.0f, 0.1f), -2.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("mix", 1), "Mix",
        Range (0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("output", 1), "Output",
        Range (-24.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    // NOTE: there is deliberately NO ceiling parameter. The
    // ceiling is the locked constant TwinClipProcessor::
    // lockedCeilingDb; a pinned parameter failed auval (see the
    // header note), and a constant needs no parameter at all.

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("learn", 1), "Learn", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false));

    return { params.begin(), params.end() };
}

//==============================================================================
const char* TwinClipProcessor::presetName (int index) noexcept
{
    return presetNames[juce::jlimit (0, numPresets - 1, index)];
}

void TwinClipProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, numPresets - 1, index);
    cancelLearnGlide();
    const auto& p = presetTable[index];
    auto set = [this] (const char* id, float value)
    {
        if (auto* param = apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    };
    set ("drive", p.drive); set ("clip1", p.clip1); set ("clip2", p.clip2);
    set ("mix", p.mix);     set ("output", p.output);
    currentPreset = index;
    // Keep the shown A-B slot honest: it now holds the preset sound.
    if (abInitialised)
        snapshotCurrent (abShowingB ? abSlotB : abSlotA);
}

//==============================================================================
void TwinClipProcessor::snapshotCurrent (float* dest) const
{
    for (int i = 0; i < numSnapshotParams; ++i)
        dest[i] = apvts.getRawParameterValue (snapshotIds[i])->load();
}

void TwinClipProcessor::applySnapshot (const float* src)
{
    for (int i = 0; i < numSnapshotParams; ++i)
        if (auto* param = apvts.getParameter (snapshotIds[i]))
            param->setValueNotifyingHost (param->convertTo0to1 (src[i]));
}

bool TwinClipProcessor::snapshotSane (const float* v) noexcept
{
    for (int i = 0; i < numSnapshotParams; ++i)
        if (! std::isfinite (v[i])) return false;
    return true;
}

void TwinClipProcessor::toggleAB()
{
    cancelLearnGlide();
    if (! abInitialised)
    {
        snapshotCurrent (abSlotA);
        snapshotCurrent (abSlotB);
        if (hasLearnedValues)
        {
            // Seed B with the LEARN result (learn order maps onto
            // snapshot order drive, clip1, clip2, mix, output).
            abSlotB[0] = learnedValues[0];
            abSlotB[1] = learnedValues[1];
            abSlotB[2] = learnedValues[2];
            abSlotB[4] = learnedValues[3];
        }
        abInitialised = true;
        applySnapshot (abSlotB);
        abShowingB = true;
        return;
    }
    if (! abShowingB)
    {
        snapshotCurrent (abSlotA);
        applySnapshot (abSlotB);
        abShowingB = true;
    }
    else
    {
        snapshotCurrent (abSlotB);
        applySnapshot (abSlotA);
        abShowingB = false;
    }
}

//==============================================================================
// LEARN machinery.
void TwinClipProcessor::resetLearnAccumulators()
{
    learnK.reset();
    learnWeightedSum = 0.0;
    learnSampleCount = 0.0;
    learnPeak = 0.0;
    learnSignalSeconds = 0.0;
    learnElapsedTotal = 0.0;

    // Shadow setup (fix round 3): the reference drive is FIXED at
    // the factory default (6 dB) and the shadow thresholds are the
    // ABSOLUTE park (-2 / -6) finalizeLearn will land on - neither
    // depends on where the knobs happen to sit, so a press
    // measures the same target chain from every starting point.
    learnKShadowA.reset();
    learnKShadowB.reset();
    learnKShadowC.reset();
    learnShadowSumA = 0.0;
    learnShadowSumB = 0.0;
    learnShadowSumC = 0.0;
    shadowDriveRefDb = 6.0f;
    const float t2db = juce::jlimit (learnMin[2], learnMax[2], lockedCeilingDb - 1.0f);
    float t1db = juce::jlimit (learnMin[1], learnMax[1], t2db - 4.0f);
    t1db = juce::jmin (t1db, t2db);
    shadowT1Gain = juce::Decibels::decibelsToGain (t1db);
    shadowT2Gain = juce::Decibels::decibelsToGain (t2db);

    // Blended probes (fix round 3): the wet probes mixed with the
    // dry signal at the MIX the landing will use - the loudness
    // that actually leaves the plugin. Fix round 4 (QUICK-FIX
    // LAW): LEARN sets MIX to 100 as part of the landing, so the
    // probes blend at 100% and predict the post-landing output,
    // not whatever blend a restored session happened to leave.
    learnKShadowMixA.reset();
    learnKShadowMixB.reset();
    learnKShadowMixC.reset();
    learnShadowMixSumA = 0.0;
    learnShadowMixSumB = 0.0;
    learnShadowMixSumC = 0.0;
    shadowMixFrac = 1.0f;
}

void TwinClipProcessor::captureLearnBaselineIfNeeded()
{
    float current[numLearnKnobs];
    for (int i = 0; i < numLearnKnobs; ++i)
        current[i] = apvts.getRawParameterValue (learnKnobIds[i])->load();

    bool keepAnchor = false;
    if (hasLearnedValues && hasLearnBaseline)
    {
        keepAnchor = true;
        for (int i = 0; i < numLearnKnobs; ++i)
            if (std::abs (current[i] - learnedValues[i]) > 0.06f)
                keepAnchor = false;
    }
    if (! keepAnchor)
    {
        for (int i = 0; i < numLearnKnobs; ++i)
            learnBaseline[i] = current[i];
        hasLearnBaseline = true;
    }
    for (int i = 0; i < numLearnKnobs; ++i)
        learnBaseAtPress[i] = learnBaseline[i];
}

void TwinClipProcessor::turnLearnToggleOff()
{
    if (auto* learnParameter = apvts.getParameter ("learn"))
        if (learnParameter->getValue() > 0.5f)
            learnParameter->setValueNotifyingHost (0.0f);
}

void TwinClipProcessor::startLearnGlide (const char* id, float to01)
{
    if (auto* param = apvts.getParameter (id))
    {
        if (learnGlideCount >= numLearnKnobs) return;
        auto& g = learnGlides[learnGlideCount++];
        g.id = id;
        g.from01 = param->getValue();
        g.to01 = to01;
        g.last01 = g.from01;
        learnGlideStepsLeft = kLearnGlideSteps;
    }
}

void TwinClipProcessor::stepLearnGlide()
{
    if (learnGlideCount == 0 || learnGlideStepsLeft <= 0) return;
    --learnGlideStepsLeft;
    const float t = 1.0f - (float) learnGlideStepsLeft / (float) kLearnGlideSteps;
    const float smooth = t * t * (3.0f - 2.0f * t);
    for (int i = learnGlideCount - 1; i >= 0; --i)
    {
        auto& g = learnGlides[i];
        auto* param = apvts.getParameter (g.id);
        if (param == nullptr) { g = learnGlides[--learnGlideCount]; continue; }
        // A user grab mid-glide wins: if the parameter no longer
        // holds the value the glide last wrote, drop this glide.
        // The threshold must clear the parameter's own step
        // quantisation (0.1 dB over a 24 dB range = 0.0042
        // normalised) - the first build's 0.002 read its own
        // snapped writes as grabs and cancelled glides mid-flight,
        // which then re-anchored LEARN's baseline and stacked.
        if (std::abs (param->getValue() - g.last01) > 0.01f)
        {
            g = learnGlides[--learnGlideCount];
            continue;
        }
        const float v = (learnGlideStepsLeft == 0)
            ? g.to01
            : g.from01 + (g.to01 - g.from01) * smooth;
        param->setValueNotifyingHost (v);
        g.last01 = param->getValue(); // read back the snapped value
    }
    if (learnGlideStepsLeft == 0) learnGlideCount = 0;
}

void TwinClipProcessor::cancelLearnGlide()
{
    learnGlideCount = 0;
    learnGlideStepsLeft = 0;
}

void TwinClipProcessor::updateLearn (const juce::AudioBuffer<float>& buffer,
                                     int numChannels, int numSamples)
{
    const bool learnOn = learnParam->load() > 0.5f;
    if (learnOn && ! learnPrevParam)
    {
        // Rising edge: press.
        captureLearnBaselineIfNeeded();
        resetLearnAccumulators();
        learnArmed = true;
        learnStatus.store (1, std::memory_order_relaxed);
    }
    else if (! learnOn && learnPrevParam && learnArmed)
    {
        // User toggled LEARN off mid-listen: cancel cleanly.
        learnArmed = false;
        learnStatus.store (0, std::memory_order_relaxed);
    }
    learnPrevParam = learnOn;

    if (! learnArmed) return;

    double blockPeak = 0.0;
    const float shadowGainA = juce::Decibels::decibelsToGain (shadowDriveRefDb);
    const float shadowGainB = juce::Decibels::decibelsToGain (shadowDriveRefDb + 8.0f);
    const float shadowGainC = juce::Decibels::decibelsToGain (shadowDriveRefDb - 8.0f);
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const float* d = buffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
        {
            const float w = learnK.process (ch, d[i]);
            learnWeightedSum += (double) w * (double) w;
            blockPeak = juce::jmax (blockPeak, (double) std::abs (d[i]));
            // Shadow chains on the same dry sample: what the clip
            // chain itself would do to this programme at the
            // target thresholds, at two drive levels.
            const float yA = shadowChainSample (d[i], shadowGainA, shadowT1Gain, shadowT2Gain);
            const float wA = learnKShadowA.process (ch, yA);
            learnShadowSumA += (double) wA * (double) wA;
            const float yB = shadowChainSample (d[i], shadowGainB, shadowT1Gain, shadowT2Gain);
            const float wB = learnKShadowB.process (ch, yB);
            learnShadowSumB += (double) wB * (double) wB;
            const float yC = shadowChainSample (d[i], shadowGainC, shadowT1Gain, shadowT2Gain);
            const float wC = learnKShadowC.process (ch, yC);
            learnShadowSumC += (double) wC * (double) wC;
            // The same probes blended with the dry sample at the
            // landing MIX, 100% (the live chain's own blend law,
            // and the blend LEARN is about to set) - the output
            // OUTPUT will have to trim in finalizeLearn.
            const float mA = d[i] + (yA - d[i]) * shadowMixFrac;
            const float wMA = learnKShadowMixA.process (ch, mA);
            learnShadowMixSumA += (double) wMA * (double) wMA;
            const float mB = d[i] + (yB - d[i]) * shadowMixFrac;
            const float wMB = learnKShadowMixB.process (ch, mB);
            learnShadowMixSumB += (double) wMB * (double) wMB;
            const float mC = d[i] + (yC - d[i]) * shadowMixFrac;
            const float wMC = learnKShadowMixC.process (ch, mC);
            learnShadowMixSumC += (double) wMC * (double) wMC;
        }
    }
    learnSampleCount += numSamples;
    learnPeak = juce::jmax (learnPeak, blockPeak);
    const double blockSeconds = numSamples / currentSampleRate;
    learnElapsedTotal += blockSeconds;
    if (blockPeak > 0.001) // above -60 dBFS: real signal
        learnSignalSeconds += blockSeconds;
    learnElapsedSeconds.store ((float) learnElapsedTotal, std::memory_order_relaxed);

    if (learnSignalSeconds >= 3.0)
        finalizeLearn (true);
    else if (learnElapsedTotal >= 10.0)
        finalizeLearn (false); // the 10 s no-signal timeout
}

void TwinClipProcessor::finalizeLearn (bool applyResults)
{
    learnArmed = false;
    if (! applyResults || learnSampleCount <= 0.0 || learnSignalSeconds < 0.5)
    {
        learnStatus.store (3, std::memory_order_relaxed);
        turnLearnToggleOff();
        return;
    }

    const double meanSquare = learnWeightedSum / learnSampleCount;
    const float inputLufs = (float) (-0.691 + 10.0 * std::log10 (juce::jmax (meanSquare, 1.0e-12)));
    learnMeasuredLufs.store (inputLufs, std::memory_order_relaxed);

    // Fix round 3: every target is ABSOLUTE - nothing is computed
    // relative to where the knobs happened to sit when LEARN was
    // pressed. (The first builds parked the thresholds inside a
    // +/-20 window anchored on the current knob positions, ran the
    // loudness solve at the baseline drive, and baked the baseline
    // OUTPUT into the target; from all-knobs-down that landed
    // CLIP 1 -8 / CLIP 2 -4 / DRIVE 20 / OUTPUT -19 and missed the
    // -14 target by ~28 LU - his exact LUNA report, reproduced
    // digit-for-digit in the harness.) Absolute targets are also
    // the strongest form of the blueprint's anti-stacking rule: a
    // repeat press measures the same programme and lands on the
    // same values, full stop - so the old 0.3 dB deadband, whose
    // whole job was faking that stability, is gone too.
    float target[numLearnKnobs];

    // The thresholds park relative to the locked ceiling (the
    // constant - there is no ceiling parameter to set): the hard
    // stage 1 dB under it, the soft stage 4 dB below that.
    target[2] = juce::jlimit (learnMin[2], learnMax[2], lockedCeilingDb - 1.0f);
    target[1] = juce::jlimit (learnMin[1], learnMax[1], target[2] - 4.0f);
    target[1] = juce::jmin (target[1], target[2]);

    // DRIVE and OUTPUT come from the SHADOW measurement: the
    // loudness the clip chain itself produces on this programme at
    // the target thresholds. Shadow A ran at the fixed reference
    // drive (6 dB), shadow B 8 dB hotter, shadow C 8 dB under;
    // their differences are the programme's real LUFS-per-dB-of-
    // drive slopes (clipping eats some of every added dB, dense
    // material more than sparse). The first build assumed slope
    // 1.0 from the dry LUFS alone and overshot every landing on
    // music and voices by 4-5 LU.
    const float shadowA = (float) (-0.691 + 10.0 * std::log10 (
        juce::jmax (learnShadowSumA / learnSampleCount, 1.0e-12)));
    const float shadowB = (float) (-0.691 + 10.0 * std::log10 (
        juce::jmax (learnShadowSumB / learnSampleCount, 1.0e-12)));
    const float shadowC = (float) (-0.691 + 10.0 * std::log10 (
        juce::jmax (learnShadowSumC / learnSampleCount, 1.0e-12)));
    // Slope in the direction LEARN is about to move: pushing up
    // into the clippers is eaten by them; backing out of heavy
    // clipping falls faster. Both are measured, not assumed.
    const float slopeUp = juce::jlimit (0.25f, 1.0f, (shadowB - shadowA) / 8.0f);
    const float slopeDown = juce::jlimit (0.25f, 1.0f, (shadowA - shadowC) / 8.0f);

    // Step 1: DRIVE solves the WET path to -14 LUFS from the
    // fixed reference drive, over the parameter's own range -
    // the same answer from every starting point.
    const float wetNeeded = -14.0f - shadowA;
    const float slope = wetNeeded >= 0.0f ? slopeUp : slopeDown;
    target[0] = juce::jlimit (learnMin[0], learnMax[0],
                              shadowDriveRefDb + wetNeeded / slope);

    // MIX (QUICK-FIX LAW, Gutta 2026-12-08 - this REVERSES the
    // fix-round-3 ruling that LEARN never moves MIX): LEARN owns
    // MIX and lands it at 100, full wet. The law: a plugin is a
    // one-press quick fix for people who don't know music - if a
    // knob a beginner could plausibly leave behind (like MIX at
    // 0 in a restored session) can block LEARN's result, LEARN
    // owns that knob. Under the old ruling his own restored
    // all-down session left MIX at 0 and LEARN silently couldn't
    // do its job - the exact failure the law forbids.
    target[3] = 100.0f;

    // Step 2: OUTPUT trims the ACTUAL output at the landing -
    // which, with MIX set to 100, is the wet path itself. The
    // blended probes measured that output (blended at the
    // landing MIX) at the reference drive and +/-8 dB around
    // it; the prediction walks from the reference probe at the
    // blended slope in the direction DRIVE is travelling, and
    // OUTPUT takes the whole remaining distance to -14, over
    // its full range - so a landing from MIX 0 now agrees with
    // a landing from defaults, knob for knob.
    const float blendA = (float) (-0.691 + 10.0 * std::log10 (
        juce::jmax (learnShadowMixSumA / learnSampleCount, 1.0e-12)));
    const float blendB = (float) (-0.691 + 10.0 * std::log10 (
        juce::jmax (learnShadowMixSumB / learnSampleCount, 1.0e-12)));
    const float blendC = (float) (-0.691 + 10.0 * std::log10 (
        juce::jmax (learnShadowMixSumC / learnSampleCount, 1.0e-12)));
    const float blendSlope = target[0] >= shadowDriveRefDb
        ? juce::jlimit (0.0f, 1.0f, (blendB - blendA) / 8.0f)
        : juce::jlimit (0.0f, 1.0f, (blendA - blendC) / 8.0f);
    const float predictedBlend = blendA + blendSlope * (target[0] - shadowDriveRefDb);
    target[4] = juce::jlimit (learnMin[4], learnMax[4], -14.0f - predictedBlend);

    for (int i = 0; i < numLearnKnobs; ++i)
        learnedValues[i] = target[i];
    hasLearnedValues = true;

    cancelLearnGlide();
    for (int i = 0; i < numLearnKnobs; ++i)
        if (auto* param = apvts.getParameter (learnKnobIds[i]))
            startLearnGlide (learnKnobIds[i], param->convertTo0to1 (target[i]));

    learnStatus.store (2, std::memory_order_relaxed);
    learnAutoFinalized.store (true, std::memory_order_relaxed);
    turnLearnToggleOff();
}

//==============================================================================
namespace
{
double besselI0 (double x)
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
}
}

//==============================================================================
float TwinClipProcessor::shadowChainSample (float x, float driveGain, float t1, float t2)
{
    // The static clip chain (soft knee + hard clip), used by
    // LEARN's shadow measurement - the same laws as the live path.
    float y = x * driveGain;
    if (t1 < 0.999f)
    {
        const float ax = std::abs (y);
        if (ax > t1)
        {
            const float head = 1.0f - t1;
            const float c = t1 + head * std::tanh ((ax - t1) / head);
            y = (y < 0.0f ? -c : c);
        }
    }
    return juce::jlimit (-t2, t2, y);
}

void TwinClipProcessor::buildCatcherKernel()
{
    // 4x polyphase Kaiser-windowed sinc, +-16 input samples,
    // DC-normalised per phase (same design the harness meter was
    // validated with).
    for (int f = 0; f < 4; ++f)
    {
        const double frac = f * 0.25;
        double sum = 0.0;
        for (int i = 0; i < 2 * catcherKernelHalf; ++i)
        {
            const double k = (double) (i - catcherKernelHalf); // -16..15
            const double d = k - frac;
            const double sinc = std::abs (d) < 1e-9 ? 1.0
                : std::sin (juce::MathConstants<double>::pi * d)
                      / (juce::MathConstants<double>::pi * d);
            const double u = d / catcherKernelHalf;
            const double win = std::abs (u) < 1.0
                ? besselI0 (9.0 * std::sqrt (1.0 - u * u)) / besselI0 (9.0) : 0.0;
            catcherKernel[f][i] = (float) (sinc * win);
            sum += catcherKernel[f][i];
        }
        for (int i = 0; i < 2 * catcherKernelHalf; ++i)
            catcherKernel[f][i] = (float) (catcherKernel[f][i] / sum);
    }
}

float TwinClipProcessor::catcherRingAt (int ch, long idx) const
{
    if (idx < 0 || catcherRingMask == 0) return 0.0f;
    return catcherRing[(size_t) juce::jlimit (0, catcherMaxCh - 1, ch)]
                      [(size_t) (idx & catcherRingMask)];
}

void TwinClipProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    inK.prepare (sampleRate);
    outK.prepare (sampleRate);
    if (! learnArmed) learnK.prepare (sampleRate);
    learnKShadowA.prepare (sampleRate);
    learnKShadowB.prepare (sampleRate);
    learnKShadowC.prepare (sampleRate);
    learnKShadowMixA.prepare (sampleRate);
    learnKShadowMixB.prepare (sampleRate);
    learnKShadowMixC.prepare (sampleRate);

    // True-peak catcher setup.
    setLatencySamples (catcherLookahead);
    int ringSize = 8192;
    while (ringSize < samplesPerBlock + 256) ringSize *= 2;
    catcherRingMask = ringSize - 1;
    for (int ch = 0; ch < catcherMaxCh; ++ch)
        catcherRing[ch].assign ((size_t) ringSize, 0.0f);
    catcherIntervalGain.assign ((size_t) ringSize, 1.0f);
    catcherInCount = 0;
    catcherBlockStart = 0;
    catcherEnv = 1.0f;
    catcherAttackCoeff = (float) (1.0 - std::exp (-1.0 / (0.00015 * sampleRate)));
    catcherReleaseCoeff = (float) (1.0 - std::exp (-1.0 / (0.006 * sampleRate)));
    driveGainSmooth.reset (sampleRate, 0.02);
    outputGainSmooth.reset (sampleRate, 0.02);
    driveGainSmooth.setCurrentAndTargetValue (
        juce::Decibels::decibelsToGain (driveParam->load()));
    outputGainSmooth.setCurrentAndTargetValue (
        juce::Decibels::decibelsToGain (outputParam->load()));
    cancelLearnGlide();
    // Display ballistics start from silence on every prepare.
    inK.reset();
    outK.reset();
    dispInMs = 0.0;
    dispOutMs = 0.0;
    dispPeakDbF = -70.0f;
    dispClipDbF = 0.0f;
    inLufsDb.store (-70.0f, std::memory_order_relaxed);
    outLufsDb.store (-70.0f, std::memory_order_relaxed);
    outPeakDb.store (-70.0f, std::memory_order_relaxed);
    clipReductionDb.store (0.0f, std::memory_order_relaxed);
    prepared = true;
    juce::ignoreUnused (samplesPerBlock);
}

void TwinClipProcessor::releaseResources() {}

bool TwinClipProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

//==============================================================================
void TwinClipProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numChannels = juce::jmin (getTotalNumOutputChannels(), buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();
    if (numSamples == 0 || numChannels == 0) return;

    for (int ch = 0; ch < numChannels; ++ch)
        inputLevel[ch].store (buffer.getMagnitude (ch, 0, numSamples),
                              std::memory_order_relaxed);

    if (bypassParam->load() > 0.5f)
    {
        // Bit-identical passthrough: the buffer is left untouched.
        for (int ch = 0; ch < numChannels; ++ch)
            outputLevel[ch].store (inputLevel[ch].load (std::memory_order_relaxed),
                                   std::memory_order_relaxed);
        // The meters keep telling the truth in bypass (fix round
        // 2: this path used to skip metering entirely, so the
        // readouts froze at stale values while the dry signal
        // played). Input and output are the same signal here.
        double sum = 0.0;
        float peak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float* d = buffer.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
            {
                const float w = inK.process (ch, d[i]);
                sum += (double) w * (double) w;
                peak = juce::jmax (peak, std::abs (d[i]));
            }
        }
        const double blockMs = sum / numSamples;
        updateDisplayMeters (blockMs, blockMs, peak, 0.0f, numSamples);
        return;
    }

    updateLearn (buffer, numChannels, numSamples);
    stepLearnGlide();

    // Input loudness measurement (K-weighted, per block) - fed to
    // the ballistics at the end of the block, with the output's.
    double inBlockMs = 0.0;
    {
        double sum = 0.0;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float* d = buffer.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
            {
                const float w = inK.process (ch, d[i]);
                sum += (double) w * (double) w;
            }
        }
        inBlockMs = sum / numSamples;
    }

    driveGainSmooth.setTargetValue (juce::Decibels::decibelsToGain (driveParam->load()));
    outputGainSmooth.setTargetValue (juce::Decibels::decibelsToGain (outputParam->load()));

    const float t1 = juce::Decibels::decibelsToGain (clip1Param->load());
    const float t2 = juce::Decibels::decibelsToGain (clip2Param->load());
    const bool softActive = clip1Param->load() < -0.05f; // at max the stage is out
    const bool hardActive = clip2Param->load() < -0.05f;
    const float mixFrac = mixParam->load() * 0.01f;
    // The ceiling finish is a SOFT clamp (see the sample loop),
    // always at the LOCKED ceiling (-1.0 dBFS - AUTO CEILING: it
    // enforces with LEARN never pressed and no matter how the
    // knobs are set; the DSP reads the constant, not the dial).
    // Identity up to 3.0 dB under the ceiling, then a tanh
    // rounding whose asymptote sits 1.0 dB under it. A hard sample
    // clamp was measured first and failed honestly: its corners
    // overshot the ceiling by +0.56..+1.29 dB of true peak on hot
    // programme, and raising a fixed margin just chased the
    // overshoot. The soft clamp's smooth corners reconstruct
    // within a few tenths of a dB.
    static constexpr float ceilingSafetyMarginDb = 1.0f;
    const float ceilLin = juce::Decibels::decibelsToGain (
        lockedCeilingDb - ceilingSafetyMarginDb);
    const float ceilKnee = juce::Decibels::decibelsToGain (
        lockedCeilingDb - ceilingSafetyMarginDb - 3.0f);

    float peakPre = 0.0f, peakPost = 0.0f, outPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float driveGain = driveGainSmooth.getNextValue();
        const float outGain = outputGainSmooth.getNextValue();
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float* d = buffer.getWritePointer (ch);
            const float dry = d[i];
            float y = dry * driveGain;
            peakPre = juce::jmax (peakPre, std::abs (y));
            if (softActive)
            {
                // Soft clip: identity below the threshold, then the
                // excess rounds off through tanh toward 0 dBFS - a
                // clipper's knee, not a saturator's asymptote (the
                // first build's t*tanh(x/t) capped the whole stage
                // AT the threshold and strangled the loudness; the
                // harness caught it).
                const float ax = std::abs (y);
                if (ax > t1)
                {
                    const float head = 1.0f - t1;
                    const float clipped = t1 + head * std::tanh ((ax - t1) / head);
                    y = (y < 0.0f ? -clipped : clipped);
                }
            }
            if (hardActive)
                y = juce::jlimit (-t2, t2, y);
            peakPost = juce::jmax (peakPost, std::abs (y));
            float out = dry + (y - dry) * mixFrac;
            out *= outGain;
            if (! std::isfinite (out)) out = 0.0f; // NaN firewall
            {
                // Soft ceiling clamp: identity below the knee, tanh
                // rounding above it, asymptote at the ceiling - the
                // output can never reach past it, and the smooth
                // corners keep the true peak honest.
                const float ax = std::abs (out);
                if (ax > ceilKnee)
                {
                    const float span = ceilLin - ceilKnee;
                    const float soft = ceilKnee + span * std::tanh ((ax - ceilKnee) / span);
                    out = (out < 0.0f ? -soft : soft);
                }
            }
            d[i] = out;
            outPeak = juce::jmax (outPeak, std::abs (out));
        }
    }

    const float blockClipDb =
        (peakPre > peakPost && peakPost > 0.0f)
            ? juce::Decibels::gainToDecibels (peakPre) - juce::Decibels::gainToDecibels (peakPost)
            : 0.0f;

    //==================================================================
    // TRUE-PEAK CATCHER. Push the finished block into the lookahead
    // rings (one interpolation interval completes per frame), then
    // emit the delayed stream, riding the linked gain so the
    // band-limited peak holds the locked ceiling. Gain 1.0 exactly
    // when nothing threatens: bit-transparent.
    if (catcherRingMask > 0 && numChannels <= catcherMaxCh)
    {
        const float targetLin = juce::Decibels::decibelsToGain (catcherTargetDb);
        const long blockStart = catcherBlockStart;

        for (int i = 0; i < numSamples; ++i)
        {
            const long m = catcherInCount;
            for (int ch = 0; ch < numChannels; ++ch)
                catcherRing[ch][(size_t) (m & catcherRingMask)] = buffer.getSample (ch, i);

            const long s = m - (catcherKernelHalf - 1); // interval [s, s+1) completes
            if (s >= 1)
            {
                float peak = 0.0f;
                for (int ch = 0; ch < numChannels; ++ch)
                    for (int f = 0; f < 4; ++f)
                    {
                        float acc = 0.0f;
                        for (int k = -catcherKernelHalf; k < catcherKernelHalf; ++k)
                            acc += catcherRingAt (ch, s + k) * catcherKernel[f][k + catcherKernelHalf];
                        peak = juce::jmax (peak, std::abs (acc));
                    }
                catcherIntervalGain[(size_t) (s & catcherRingMask)] =
                    peak > targetLin ? targetLin / peak : 1.0f;
            }
            ++catcherInCount;
        }

        for (int i = 0; i < numSamples; ++i)
        {
            const long src = blockStart + i - catcherLookahead;
            if (src < 0)
            {
                for (int ch = 0; ch < numChannels; ++ch)
                    buffer.setSample (ch, i, 0.0f);
                continue;
            }
            // The gain target looks 10 intervals AHEAD of the
            // output sample as well as 1 behind: the dip must be
            // mostly in place before the peak arrives (an earlier
            // +-1 window with a 0.4 ms attack reached only ~15% of
            // the needed dip at the peak and real masters still
            // overshot - measured, then widened).
            float gTarget = 1.0f;
            for (long s = src - 1; s <= src + 14; ++s)
                if (s >= 1)
                    gTarget = juce::jmin (gTarget,
                                          catcherIntervalGain[(size_t) (s & catcherRingMask)]);
            catcherEnv += (gTarget - catcherEnv)
                        * (gTarget < catcherEnv ? catcherAttackCoeff : catcherReleaseCoeff);
            for (int ch = 0; ch < numChannels; ++ch)
                buffer.setSample (ch, i, catcherRingAt (ch, src) * catcherEnv);
        }
        catcherBlockStart += numSamples;
    }

    // Output readouts (post-catcher: what actually leaves),
    // published through the display ballistics.
    {
        double sum = 0.0;
        float finalPeak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float* d = buffer.getReadPointer (ch);
            outputLevel[ch].store (buffer.getMagnitude (ch, 0, numSamples),
                                   std::memory_order_relaxed);
            for (int i = 0; i < numSamples; ++i)
            {
                const float w = outK.process (ch, d[i]);
                sum += (double) w * (double) w;
                finalPeak = juce::jmax (finalPeak, std::abs (d[i]));
            }
        }
        updateDisplayMeters (inBlockMs, sum / numSamples, finalPeak,
                             blockClipDb, numSamples);
        outPeak = finalPeak;
    }
}

//==============================================================================
// Display ballistics (fix round 2): LUFS as a ~3 s short-term
// figure (leaky integrator over block energies, tau 1 s - steady
// programme converges to the true integrated value, transients
// glide instead of jumping), PEAK with instant attack and a
// 9 dB/s release, CLIP as a hold with a 6 dB/s decay. All rates
// are time-based, so the readouts behave the same at any block
// size the host hands over.
void TwinClipProcessor::updateDisplayMeters (double inBlockMs, double outBlockMs,
                                             float blockPeakLin, float blockClipDb,
                                             int numSamples)
{
    const double blockDur = (double) numSamples / currentSampleRate;
    const double kE = 1.0 - std::exp (-blockDur / 1.0);
    dispInMs += (inBlockMs - dispInMs) * kE;
    dispOutMs += (outBlockMs - dispOutMs) * kE;
    inLufsDb.store (dispInMs > 1.0e-9
                        ? (float) (-0.691 + 10.0 * std::log10 (dispInMs))
                        : -70.0f,
                    std::memory_order_relaxed);
    outLufsDb.store (dispOutMs > 1.0e-9
                         ? (float) (-0.691 + 10.0 * std::log10 (dispOutMs))
                         : -70.0f,
                     std::memory_order_relaxed);

    const float blockPeakDb = blockPeakLin > 0.0f
        ? juce::Decibels::gainToDecibels (blockPeakLin) : -70.0f;
    dispPeakDbF = blockPeakDb > dispPeakDbF
        ? blockPeakDb
        : juce::jmax (blockPeakDb, dispPeakDbF - (float) (9.0 * blockDur));
    outPeakDb.store (dispPeakDbF, std::memory_order_relaxed);

    // CLIP: the per-block peak reduction itself jumps around on
    // real programme (each block's loudest sample clips by a
    // different amount), so it is smoothed both ways - attack
    // tau 0.3 s, release tau 1.2 s, the way a hardware
    // gain-reduction meter behaves. A hold/decay alone still let
    // every louder block kick the needle up by 2+ dB (measured).
    const double kClip = 1.0 - std::exp (-blockDur / (blockClipDb > dispClipDbF ? 0.30 : 1.2));
    dispClipDbF += (float) ((double) blockClipDb - (double) dispClipDbF) * (float) kClip;
    if (dispClipDbF < 0.0f) dispClipDbF = 0.0f;
    clipReductionDb.store (dispClipDbF, std::memory_order_relaxed);
}

//==============================================================================
float TwinClipProcessor::getInputLevel (int channel) const noexcept
{
    if (channel < 0 || channel >= 2) return 0.0f;
    return inputLevel[channel].load (std::memory_order_relaxed);
}

float TwinClipProcessor::getOutputLevel (int channel) const noexcept
{
    if (channel < 0 || channel >= 2) return 0.0f;
    return outputLevel[channel].load (std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* TwinClipProcessor::createEditor()
{
    return new TwinClipEditor (*this);
}

void TwinClipProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
    {
        // Drop any inherited copies before the fresh ones are
        // added, so a save never carries two and a stale (possibly
        // NaN-carrying) one can never shadow the clean values.
        for (int i = xml->getNumChildElements() - 1; i >= 0; --i)
        {
            auto* child = xml->getChildElement (i);
            if (child->hasTagName ("LearnedValues") || child->hasTagName ("LearnBaseline")
                || child->hasTagName ("LearnApplied") || child->hasTagName ("ABState")
                || child->hasTagName ("PresetState"))
                xml->removeChildElement (child, true);
        }

        if (learnStatus.load (std::memory_order_relaxed) == 2)
        {
            auto* applied = new juce::XmlElement ("LearnApplied");
            applied->setAttribute ("value", 1);
            xml->addChildElement (applied);
        }
        if (hasLearnedValues)
        {
            auto* memory = new juce::XmlElement ("LearnedValues");
            for (int i = 0; i < numLearnKnobs; ++i)
                memory->setAttribute (learnKnobIds[i], (double) learnedValues[i]);
            xml->addChildElement (memory);
        }
        if (hasLearnBaseline)
        {
            auto* base = new juce::XmlElement ("LearnBaseline");
            for (int i = 0; i < numLearnKnobs; ++i)
                base->setAttribute (learnKnobIds[i], (double) learnBaseline[i]);
            xml->addChildElement (base);
        }
        if (abInitialised)
        {
            auto* ab = new juce::XmlElement ("ABState");
            for (int i = 0; i < numSnapshotParams; ++i)
            {
                ab->setAttribute ("a" + juce::String (i), (double) abSlotA[i]);
                ab->setAttribute ("b" + juce::String (i), (double) abSlotB[i]);
            }
            ab->setAttribute ("showingB", abShowingB ? 1 : 0);
            xml->addChildElement (ab);
        }
        auto* preset = new juce::XmlElement ("PresetState");
        preset->setAttribute ("index", currentPreset);
        xml->addChildElement (preset);

        copyXmlToBinary (*xml, destData);
    }
}

void TwinClipProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            // Strip the persisted children from the live tree (the
            // members are the single source of truth) so poison can
            // never re-save itself into later sessions.
            for (auto tag : { "LearnedValues", "LearnBaseline", "LearnApplied",
                              "ABState", "PresetState" })
                if (auto stale = apvts.state.getChildWithName (tag); stale.isValid())
                    apvts.state.removeChild (stale, nullptr);

            // States saved by the first build (the one auval
            // failed) carry a PARAM child for the old "ceiling"
            // parameter. It binds to nothing now - the ceiling is
            // a constant - so drop it here: ignored gracefully, no
            // crash, no behaviour change, and it cannot ride along
            // into future saves.
            for (int i = apvts.state.getNumChildren() - 1; i >= 0; --i)
            {
                auto child = apvts.state.getChild (i);
                if (child.hasType ("PARAM")
                    && child.getProperty ("id").toString() == "ceiling")
                    apvts.state.removeChild (child, nullptr);
            }

            // Sanitise every continuous parameter: a non-finite
            // restored value goes back to the parameter default.
            for (int i = 0; i < numSnapshotParams; ++i)
            {
                auto* raw = apvts.getRawParameterValue (snapshotIds[i]);
                if (raw != nullptr && ! std::isfinite (raw->load()))
                    if (auto* param = apvts.getParameter (snapshotIds[i]))
                        param->setValueNotifyingHost (param->getDefaultValue());
            }

            if (auto* applied = xml->getChildByName ("LearnApplied"))
                if (applied->getIntAttribute ("value", 0) != 0)
                    learnStatus.store (2, std::memory_order_relaxed);

            if (auto* memory = xml->getChildByName ("LearnedValues"))
            {
                for (int i = 0; i < numLearnKnobs; ++i)
                    learnedValues[i] = sanitiseTo (
                        memory->getDoubleAttribute (learnKnobIds[i], (double) learnedValues[i]),
                        learnedValues[i], learnMin[i], learnMax[i]);
                hasLearnedValues = true;
            }
            if (auto* base = xml->getChildByName ("LearnBaseline"))
            {
                for (int i = 0; i < numLearnKnobs; ++i)
                    learnBaseline[i] = sanitiseTo (
                        base->getDoubleAttribute (learnKnobIds[i], (double) learnBaseline[i]),
                        learnBaseline[i], learnMin[i], learnMax[i]);
                hasLearnBaseline = true;
            }
            if (auto* ab = xml->getChildByName ("ABState"))
            {
                for (int i = 0; i < numSnapshotParams; ++i)
                {
                    abSlotA[i] = sanitiseTo (
                        ab->getDoubleAttribute ("a" + juce::String (i), (double) abSlotA[i]),
                        abSlotA[i], snapshotMin[i], snapshotMax[i]);
                    abSlotB[i] = sanitiseTo (
                        ab->getDoubleAttribute ("b" + juce::String (i), (double) abSlotB[i]),
                        abSlotB[i], snapshotMin[i], snapshotMax[i]);
                }
                abShowingB = ab->getIntAttribute ("showingB", 0) != 0;
                abInitialised = true;
            }
            if (auto* preset = xml->getChildByName ("PresetState"))
                currentPreset = juce::jlimit (0, numPresets - 1,
                                              preset->getIntAttribute ("index", 0));
        }
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TwinClipProcessor();
}
