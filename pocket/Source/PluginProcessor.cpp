#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <array>
#include <atomic>
#include <cmath>

//==============================================================================
// Allocation-free coefficient updates (Throne house pattern, harness-
// proven): JUCE's Coefficients do NOT store the raw factory array -
// assignImpl() normalises by a0 and DROPS a0, so the stored raw array
// for a biquad is the FIVE values { b0, b1, b2, a1, a2 } (all divided
// by a0). The ArrayCoefficients factories return the SIX unnormalised
// values { b0, b1, b2, a0, a1, a2 }. Copying all six straight in shifts
// a0 into the a1 slot: garbage feedback coefficients, NaN within a
// block or two, silence at the output. This function performs exactly
// assignImpl()'s normalisation, by hand, into the existing object.
static void setFilterCoeffs (juce::dsp::IIR::Coefficients<float>& coeffs,
                             const std::array<float, 6>& values) noexcept
{
    const float a0 = values[3];
    const float a0Inv = (a0 != 0.0f && std::isfinite (a0)) ? 1.0f / a0 : 0.0f;
    auto* raw = coeffs.getRawCoefficients();
    raw[0] = values[0] * a0Inv;
    raw[1] = values[1] * a0Inv;
    raw[2] = values[2] * a0Inv;
    raw[3] = values[4] * a0Inv;
    raw[4] = values[5] * a0Inv;
}

//==============================================================================
float PocketProcessor::specCentreHz (int band) noexcept
{
    const float t = (float) juce::jlimit (0, numSpecBands - 1, band)
                    / (float) (numSpecBands - 1);
    return 60.0f * std::pow (16000.0f / 60.0f, t);
}

// Live spectrum: 40-band IIR analysis banks (bandpass filters at
// log-spaced centres) run over copies of the beat (main) and the
// vocal (sidechain). Analysis only - no latency, no audio change,
// per instance (no shared state).
void PocketProcessor::feedSpectrum (const juce::AudioBuffer<float>& buffer,
                                    int numChannels, int numSamples, bool isVocal)
{
    if (numSamples <= 0 || numSamples > scratchBuffer.getNumSamples())
        return;

    auto* bank = isVocal ? specScFilters : specBeatFilters;
    auto* smooth = isVocal ? specVocalSmooth : specBeatSmooth;

    for (int b = 0; b < numSpecBands; ++b)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            scratchBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

        juce::dsp::AudioBlock<float> analysisBlock (scratchBuffer);
        auto subBlock = analysisBlock.getSubBlock (0, (size_t) numSamples)
                            .getSubsetChannelBlock (0, (size_t) numChannels);
        juce::dsp::ProcessContextReplacing<float> ctx (subBlock);
        bank[b].process (ctx);

        double sum = 0.0;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* data = scratchBuffer.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
                sum += (double) data[i] * (double) data[i];
        }
        const double ms = sum / (double) (numSamples * numChannels);
        // Sanitise BEFORE the jlimit (Throne lesson): jlimit passes
        // NaN straight through, and one NaN would poison the meter
        // forever. A non-finite band reads as silence.
        float db = (float) (10.0 * std::log10 (ms + 1.0e-12)) + 10.0f;
        if (! std::isfinite (db))
            db = -70.0f;
        db = juce::jlimit (-70.0f, 0.0f, db);

        const float prev = smooth[b];
        const float coeff = db > prev ? 0.65f : 0.08f;
        smooth[b] = prev + coeff * (db - prev);
        if (isVocal) specVocalDb[b].store (smooth[b], std::memory_order_relaxed);
        else         specBeatDb[b].store (smooth[b], std::memory_order_relaxed);
    }
}

float PocketProcessor::getBeatBandDb (int band) const noexcept
{
    if (band < 0 || band >= numSpecBands) return -70.0f;
    return specBeatDb[band].load (std::memory_order_relaxed);
}

float PocketProcessor::getVocalBandDb (int band) const noexcept
{
    if (band < 0 || band >= numSpecBands) return -70.0f;
    return specVocalDb[band].load (std::memory_order_relaxed);
}

//==============================================================================
// Per-block LISTEN measurements (Throne's measureBlock, unchanged in
// method): mean-square of the sidechain and the main input overall,
// per analysis band, plus the main bus peak and M/S energies. The
// band banks run over copies in the scratch buffer, so the
// measurement is never contaminated by the processing.
void PocketProcessor::measureBlock (const juce::AudioBuffer<float>& mainBuf,
                                    const juce::AudioBuffer<float>* scBuf,
                                    int numSamples, BlockMeas& out)
{
    out = BlockMeas {};
    if (numSamples <= 0 || numSamples > scratchBuffer.getNumSamples())
        return;

    const int numCh = juce::jmin (2, mainBuf.getNumChannels());
    if (numCh <= 0)
        return;

    auto meanSquareOf = [&] (const juce::AudioBuffer<float>& b, int channels)
    {
        double sum = 0.0;
        for (int ch = 0; ch < channels; ++ch)
        {
            const auto* data = b.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
                sum += (double) data[i] * (double) data[i];
        }
        return sum / (double) (numSamples * channels);
    };

    out.mainOverall = meanSquareOf (mainBuf, numCh);

    {
        double peak = 0.0, sideSum = 0.0, midSum = 0.0;
        const auto* d0 = mainBuf.getReadPointer (0);
        const auto* d1 = numCh > 1 ? mainBuf.getReadPointer (1) : d0;
        for (int i = 0; i < numSamples; ++i)
        {
            peak = juce::jmax (peak, (double) juce::jmax (std::abs (d0[i]), std::abs (d1[i])));
            const double mid = 0.5 * ((double) d0[i] + (double) d1[i]);
            const double side = 0.5 * ((double) d0[i] - (double) d1[i]);
            midSum += mid * mid;
            sideSum += side * side;
        }
        out.mainPeak = peak;
        out.mainMid = midSum / (double) numSamples;
        out.mainSide = sideSum / (double) numSamples;
    }

    for (int b = 0; b < numBands; ++b)
    {
        for (int ch = 0; ch < numCh; ++ch)
            scratchBuffer.copyFrom (ch, 0, mainBuf, ch, 0, numSamples);
        juce::dsp::AudioBlock<float> blk (scratchBuffer);
        auto sub = blk.getSubBlock (0, (size_t) numSamples)
                      .getSubsetChannelBlock (0, (size_t) numCh);
        juce::dsp::ProcessContextReplacing<float> ctx (sub);
        learnMainFilters[b].process (ctx);
        out.mainBand[b] = meanSquareOf (scratchBuffer, numCh);
    }

    if (scBuf != nullptr && scBuf->getNumChannels() > 0)
    {
        const int scCh = juce::jmin (2, scBuf->getNumChannels());
        out.scOverall = meanSquareOf (*scBuf, scCh);
        for (int b = 0; b < numBands; ++b)
        {
            for (int ch = 0; ch < numCh; ++ch)
                scratchBuffer.copyFrom (ch, 0, *scBuf, juce::jmin (ch, scCh - 1), 0, numSamples);
            juce::dsp::AudioBlock<float> blk (scratchBuffer);
            auto sub = blk.getSubBlock (0, (size_t) numSamples)
                          .getSubsetChannelBlock (0, (size_t) numCh);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            learnScFilters[b].process (ctx);
            out.scBand[b] = meanSquareOf (scratchBuffer, numCh);
        }
    }
}

//==============================================================================
PocketProcessor::PocketProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    pocketParam = apvts.getRawParameterValue ("pocket");
    carveParam = apvts.getRawParameterValue ("carve");
    glueParam = apvts.getRawParameterValue ("glue");
    airParam = apvts.getRawParameterValue ("air");
    demudParam = apvts.getRawParameterValue ("demud");
    spaceParam = apvts.getRawParameterValue ("space");
    focusParam = apvts.getRawParameterValue ("focus");
    sidechainParam = apvts.getRawParameterValue ("sidechain");
    learnParam = apvts.getRawParameterValue ("listen");
    bypassParam = apvts.getRawParameterValue ("bypass");
}

juce::AudioProcessorValueTreeState::ParameterLayout
PocketProcessor::createParameterLayout()
{
    using Range = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // Knobs and sliders are 0..100 points. Defaults are the approved
    // design picture's own values (POCKET 72, CARVE 45, GLUE 60,
    // AIR ~30, DE-MUD centred, SPACE ~70).
    auto knob = [&params] (const char* id, const char* name, float def)
    {
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), name,
            Range (0.0f, 100.0f, 0.1f), def,
            juce::AudioParameterFloatAttributes().withLabel ("%")));
    };

    knob ("pocket", "Pocket", 72.0f);
    knob ("carve", "Carve", 45.0f);
    knob ("glue", "Glue", 60.0f);
    knob ("air", "Air / Presence", 32.0f);
    knob ("demud", "De-Mud / Body", 50.0f);
    knob ("space", "Space / Mix", 70.0f);
    // FOCUS (fix round 2): where the carve sits. The default 32.7
    // points at 620 Hz - the approved design picture's readout -
    // centring the carve in the low-mids instead of the old fixed
    // presence-led ~1.5 kHz. LISTEN never moves it: it is the
    // user's taste control, set by hand only.
    knob ("focus", "Focus", 32.7f);

    // The header's sidechain selector. "Off" mutes the carve feed
    // (the beat passes with no pocket) without touching the routing.
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("sidechain", 1), "Sidechain",
        juce::StringArray { "Beat Bus", "Off" }, 0));

    // LISTEN (the design's name for LEARN): press it, play the
    // track, it sets POCKET / CARVE / GLUE itself.
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("listen", 1), "Listen", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false));

    return { params.begin(), params.end() };
}

//==============================================================================
void PocketProcessor::updateAirShelf (float airPoints)
{
    // Bipolar: centre (50) is flat, left darkens, right brightens.
    setFilterCoeffs (*airShelfFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 8000.0, 0.7,
            juce::Decibels::decibelsToGain ((airPoints - 50.0f) * 0.12f)));
}

void PocketProcessor::updateDemud (float demudPoints)
{
    // Bipolar peaking sculptor at 350 Hz (the mud/body zone):
    // centre flat, left cuts the mud, right adds body.
    setFilterCoeffs (*demudFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 350.0, 0.9,
            juce::Decibels::decibelsToGain ((demudPoints - 50.0f) * 0.12f)));
}

void PocketProcessor::updateFocusWeights (float focusPoints)
{
    // FOCUS law (fix round 2): a floored gaussian bump in
    // log-frequency around the FOCUS centre across the four fixed
    // band centres - wide skirt below the centre, tight above it,
    // never under the floor - peak-normalised so the pointed-at
    // band always gets the full weight, then one depth scale for
    // the whole carve so the total depth budget (sum of weight x
    // depth) is the same wherever the bump points. Plain float
    // math on the audio thread, only when FOCUS moves - no
    // allocation, no locks.
    const float logCentre = std::log2 (focusCentreHz (focusPoints));
    float bump[numBands];
    float peak = 0.0f;
    for (int b = 0; b < numBands; ++b)
    {
        const float oct = std::log2 (carveBandHz[b]) - logCentre;
        const float sigma = oct < 0.0f ? focusSigmaLoOct : focusSigmaHiOct;
        const float t = oct / sigma;
        bump[b] = focusFloor + (1.0f - focusFloor) * std::exp (-0.5f * t * t);
        peak = juce::jmax (peak, bump[b]);
    }
    float budget = 0.0f;
    for (int b = 0; b < numBands; ++b)
    {
        focusWeight[b] = bump[b] / peak;
        budget += focusWeight[b] * carveDepthDb[b];
    }
    focusDepthScale = juce::jlimit (0.5f, 3.0f, focusBudgetDb / budget);
}

//==============================================================================
// LISTEN machinery (Throne's LEARN, mapped to the three knobs).
void PocketProcessor::resetLearnAccumulators()
{
    for (int b = 0; b < numBands; ++b)
    {
        learnScBandSum[b] = 0.0;
        learnMainBandSum[b] = 0.0;
        learnScBandGateSum[b] = 0.0;
        learnMainBandGateSum[b] = 0.0;
    }
    learnScOverallSum = 0.0;
    learnMainOverallSum = 0.0;
    learnMainPeakMax = 0.0;
    learnMainSideSum = 0.0;
    learnMainMidSum = 0.0;
    learnMainRmsMinDb = 1.0e9f;
    learnMainRmsMaxDb = -1.0e9f;
    learnSignalSamples = 0.0;
    learnGateSamples = 0.0;
    learnSlowLevelMs = 0.0;
    learnSlowPrimed = false;
    learnElapsedSeconds.store (0.0f, std::memory_order_relaxed);
}

void PocketProcessor::updateLearn (const BlockMeas& meas, int numSamples)
{
    const bool armedParam = learnParam->load (std::memory_order_relaxed) > 0.5f;

    bool playing = true;
    if (auto* ph = getPlayHead())
        if (auto position = ph->getPosition())
            playing = position->getIsPlaying();

    // Rising edge: start a fresh pass. The values held NOW are the
    // cap anchor - finalizeLearn may move each knob at most +/-20
    // points FROM THESE VALUES (absolute caps; repeated presses can
    // never stack past the cap of their own press).
    if (armedParam && ! learnPrevParam)
    {
        for (int i = 0; i < 3; ++i)
            learnBase[i] = apvts.getRawParameterValue (knobIds[i])->load (std::memory_order_relaxed);
        resetLearnAccumulators();
        learnSilenceSeconds = 0.0;
        learnArmed = true;
        learnAutoFinalized.store (false, std::memory_order_relaxed);
        cancelLearnGlide();
        learnStatus.store (1, std::memory_order_relaxed);
    }

    if (learnArmed)
    {
        const double elapsed = learnSignalSamples / currentSampleRate;
        const bool hasSignal = meas.scOverall > 1.0e-6 || meas.mainOverall > 1.0e-6;

        if (! armedParam)
        {
            finalizeLearn (elapsed >= 3.0);
            learnArmed = false;
        }
        else if (learnWasPlaying && ! playing && elapsed >= 3.0)
        {
            finalizeLearn (true);
            learnArmed = false;
            learnAutoFinalized.store (true, std::memory_order_relaxed);
        }
        else if (hasSignal)
        {
            learnSilenceSeconds = 0.0;
            learnSignalSamples += (double) numSamples;
            learnScOverallSum += meas.scOverall * (double) numSamples;
            learnMainOverallSum += meas.mainOverall * (double) numSamples;
            for (int b = 0; b < numBands; ++b)
            {
                learnScBandSum[b] += meas.scBand[b] * (double) numSamples;
                learnMainBandSum[b] += meas.mainBand[b] * (double) numSamples;
            }
            learnMainPeakMax = juce::jmax (learnMainPeakMax, meas.mainPeak);
            learnMainSideSum += meas.mainSide * (double) numSamples;
            learnMainMidSum += meas.mainMid * (double) numSamples;

            // Vocal-active gating (Throne fix round 1): accumulate
            // the presence ratio only while the vocal is present, so
            // phrase gaps can't drag the vocal's presence down.
            if (10.0 * std::log10 (meas.scOverall + 1.0e-12) > -45.0)
            {
                for (int b = 0; b < numBands; ++b)
                {
                    learnScBandGateSum[b] += meas.scBand[b] * (double) numSamples;
                    learnMainBandGateSum[b] += meas.mainBand[b] * (double) numSamples;
                }
                learnGateSamples += (double) numSamples;
            }

            // Slow (300 ms) level follower: its min/max after a
            // 0.75 s warm-up is the beat's real level wander (the
            // POCKET ride target), not per-block transient gaps.
            {
                const double blockSeconds = (double) numSamples / currentSampleRate;
                const double alpha = 1.0 - std::exp (-blockSeconds / 0.30);
                if (! learnSlowPrimed)
                {
                    learnSlowLevelMs = meas.mainOverall;
                    learnSlowPrimed = true;
                }
                else
                {
                    learnSlowLevelMs += alpha * (meas.mainOverall - learnSlowLevelMs);
                }
                if (elapsed > 0.75)
                {
                    const float slowDb = (float) (10.0 * std::log10 (learnSlowLevelMs + 1.0e-12));
                    if (learnMainRmsMinDb > 1.0e8f)
                    {
                        learnMainRmsMinDb = slowDb;
                        learnMainRmsMaxDb = slowDb;
                    }
                    else
                    {
                        learnMainRmsMinDb = juce::jmin (learnMainRmsMinDb, slowDb);
                        learnMainRmsMaxDb = juce::jmax (learnMainRmsMaxDb, slowDb);
                    }
                }
            }

            learnElapsedSeconds.store ((float) (learnSignalSamples / currentSampleRate),
                                       std::memory_order_relaxed);

            if (learnSignalSamples / currentSampleRate >= 3.0)
            {
                finalizeLearn (true);
                learnArmed = false;
                learnAutoFinalized.store (true, std::memory_order_relaxed);
            }
        }
        else
        {
            learnSilenceSeconds += (double) numSamples / currentSampleRate;

            if (learnSilenceSeconds >= 3.0 && learnSignalSamples > 0.0)
            {
                finalizeLearn (true);
                learnArmed = false;
                learnAutoFinalized.store (true, std::memory_order_relaxed);
            }

            if (learnSilenceSeconds >= 10.0 && learnSignalSamples <= 0.0)
            {
                finalizeLearn (false);
                learnArmed = false;
                learnAutoFinalized.store (true, std::memory_order_relaxed);
            }
        }
    }

    learnPrevParam = armedParam;
    learnWasPlaying = playing;
}

void PocketProcessor::turnLearnToggleOff()
{
    if (auto* learnParameter = apvts.getParameter ("listen"))
        if (learnParameter->getValue() > 0.5f)
            learnParameter->setValueNotifyingHost (0.0f);
}

void PocketProcessor::startLearnGlide (const char* id, float to01)
{
    if (learnGlideCount >= kMaxLearnGlides)
        return;
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id));
    if (p == nullptr)
        return;
    const float from01 = p->getValue();
    const float clampedTo = juce::jlimit (0.0f, 1.0f, to01);
    if (std::abs (clampedTo - from01) < 0.001f)
    {
        p->setValueNotifyingHost (clampedTo);
        return;
    }
    learnGlides[learnGlideCount++] = { id, from01, clampedTo, from01 };
}

void PocketProcessor::stepLearnGlide()
{
    if (learnGlideStepsLeft <= 0 || learnGlideCount == 0)
        return;
    const float t = 1.0f - (float) (learnGlideStepsLeft - 1) / (float) kLearnGlideSteps;
    const float eased = t * t * (3.0f - 2.0f * t); // smoothstep
    for (int i = 0; i < learnGlideCount; ++i)
    {
        auto& gl = learnGlides[i];
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (gl.id));
        if (p == nullptr)
            continue;
        // User grabbed the knob mid-glide: their move wins.
        if (std::abs (p->getValue() - gl.last01) > 0.03f)
        {
            gl.to01 = gl.last01;
            continue;
        }
        const float v = gl.from01 + (gl.to01 - gl.from01) * eased;
        gl.last01 = v;
        p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v));
    }
    if (--learnGlideStepsLeft == 0)
    {
        for (int i = 0; i < learnGlideCount; ++i)
        {
            auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (learnGlides[i].id));
            if (p != nullptr && std::abs (p->getValue() - learnGlides[i].last01) <= 0.03f)
                p->setValueNotifyingHost (learnGlides[i].to01);
        }
        learnGlideCount = 0;
    }
}

void PocketProcessor::cancelLearnGlide()
{
    learnGlideCount = 0;
    learnGlideStepsLeft = 0;
}

void PocketProcessor::finalizeLearn (bool applyResults)
{
    if (! applyResults || learnSignalSamples <= 0.0)
    {
        learnStatus.store (3, std::memory_order_relaxed);
        turnLearnToggleOff();
        return;
    }

    auto bandDb = [this] (const double* sums, int b)
    {
        return (float) (10.0 * std::log10 (juce::jmax (sums[b] / learnSignalSamples, 1.0e-12)));
    };
    auto overallDb = [this] (double sum)
    {
        return (float) (10.0 * std::log10 (juce::jmax (sum / learnSignalSamples, 1.0e-12)));
    };

    const float mainOverall = overallDb (learnMainOverallSum);
    learnMeasuredLufs.store (overallDb (learnScOverallSum) - 0.691f,
                             std::memory_order_relaxed);

    // CARVE follows how buried the vocal's presence is under the
    // beat's, measured ONLY while the vocal is present (gated sums).
    float presRatio;
    if (learnGateSamples > 0.5 * currentSampleRate)
    {
        auto gateDb = [this] (const double* sums, int b)
        {
            return (float) (10.0 * std::log10 (juce::jmax (sums[b] / learnGateSamples, 1.0e-12)));
        };
        presRatio = gateDb (learnScBandGateSum, 2) - gateDb (learnMainBandGateSum, 2);
    }
    else
    {
        presRatio = bandDb (learnScBandSum, 2) - bandDb (learnMainBandSum, 2);
    }
    // Fix round 1: base raised 56 -> 60 so that, under the
    // re-voiced (shallower) depth law, a balanced-material landing
    // still sits mid-range and its steady dip lands in the 5-7 dB
    // musical window instead of falling under it. Fix round 2:
    // 60 -> 62, the same nudge re-based for the FOCUS depth law
    // (the landing read 4.98 dB against the 5-7 window on the
    // bench's balanced material).
    const float targetCarve = juce::jlimit (25.0f, 85.0f, 62.0f - presRatio * 2.4f);

    // POCKET follows the beat's level wander (slow-follower spread)
    // and how far under the beat the vocal sits.
    const float spreadDb = learnMainRmsMaxDb > -1.0e8f
                               ? juce::jmax (0.0f, learnMainRmsMaxDb - learnMainRmsMinDb)
                               : 0.0f;
    const float targetPocket = juce::jlimit (20.0f, 85.0f,
        46.0f + spreadDb * 2.0f - presRatio * 0.8f);

    // GLUE follows the beat's crest factor: peaky programmes get
    // more glue (Throne's law).
    const float crestDb = juce::Decibels::gainToDecibels ((float) learnMainPeakMax, -100.0f)
                          - mainOverall;
    const float targetGlue = juce::jlimit (15.0f, 75.0f, 28.0f + (crestDb - 10.0f) * 2.0f);

    const float targets[3] = { targetPocket, targetCarve, targetGlue };

    // ABSOLUTE CAPS: every knob lands within +/-20 points of the
    // value it held when LISTEN was pressed.
    for (int i = 0; i < 3; ++i)
    {
        const float capped = juce::jlimit (0.0f, 100.0f,
            juce::jlimit (learnBase[i] - 20.0f, learnBase[i] + 20.0f, targets[i]));
        learnedValues.v[i] = capped;
    }
    learnedValues.valid = true;
    hasLearnedValues = true;

    for (int i = 0; i < 3; ++i)
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (knobIds[i])))
            startLearnGlide (knobIds[i], p->convertTo0to1 (learnedValues.v[i]));

    learnGlideStepsLeft = kLearnGlideSteps;
    learnStatus.store (2, std::memory_order_relaxed);
    turnLearnToggleOff();
}

//==============================================================================
void PocketProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    cancelLearnGlide();

    // FOCUS law starts from the held slider value (fix round 2).
    lastFocusPoints = focusParam->load (std::memory_order_relaxed);
    updateFocusWeights (lastFocusPoints);

    // ZERO latency, honestly: every stage is IIR or per-sample.
    setLatencySamples (0);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels = 2;

    for (auto* chain : { &splitLP300, &splitLP1000, &splitLP4000,
                         &airShelfFilter, &demudFilter })
    {
        chain->prepare (spec);
        chain->reset();
    }
    for (int b = 0; b < numBands; ++b)
    {
        scFilters[b].prepare (spec);
        scFilters[b].reset();
        learnScFilters[b].prepare (spec);
        learnScFilters[b].reset();
        learnMainFilters[b].prepare (spec);
        learnMainFilters[b].reset();
    }
    for (int b = 0; b < numSpecBands; ++b)
    {
        specBeatFilters[b].prepare (spec);
        specBeatFilters[b].reset();
        specScFilters[b].prepare (spec);
        specScFilters[b].reset();
        specBeatSmooth[b] = -70.0f;
        specVocalSmooth[b] = -70.0f;
        specBeatDb[b].store (-70.0f, std::memory_order_relaxed);
        specVocalDb[b].store (-70.0f, std::memory_order_relaxed);
    }

    // Carve crossovers (JUCE's own normalising assignment path).
    *splitLP300.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass (
        sampleRate, 300.0, 0.7071);
    *splitLP1000.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass (
        sampleRate, 1000.0, 0.7071);
    *splitLP4000.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass (
        sampleRate, 4000.0, 0.7071);

    // Analysis bandpass banks (carve + LISTEN). Centres clamped
    // under Nyquist for low sample rates.
    static constexpr float bandQ[numBands] = { 0.6f, 0.6f, 0.5f, 0.5f };
    for (int b = 0; b < numBands; ++b)
    {
        const double centre = juce::jmin ((double) carveBandHz[b], sampleRate * 0.42);
        *scFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, centre, bandQ[b]);
        *learnScFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, centre, bandQ[b]);
        *learnMainFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, centre, bandQ[b]);
    }

    // Spectrum banks: 40 log-spaced bandpass filters, Q 1.2.
    for (int b = 0; b < numSpecBands; ++b)
    {
        const double centre = juce::jmin ((double) specCentreHz (b), sampleRate * 0.45);
        *specBeatFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, centre, 1.2);
        *specScFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, centre, 1.2);
    }

    for (auto* buf : { &bandLowBuffer, &bandRest1Buffer, &bandLowMidBuffer,
                       &bandRest2Buffer, &bandPresBuffer, &bandAirBuffer,
                       &mixBuffer, &scratchBuffer })
    {
        buf->setSize (2, scratchSize);
        buf->clear();
    }
    for (int b = 0; b < numBands; ++b)
    {
        scBandBuffer[b].setSize (2, scratchSize);
        scBandBuffer[b].clear();
        carveGainBuffer[b].setSize (1, scratchSize);
        carveGainBuffer[b].clear();
        scEnv[b] = 0.0f;
        carveGain[b] = 1.0f;
        duckSmoothDb[b] = 0.0f;
        carveHold[b] = 0;
        duckFallTime[b] = 0;
        bandDuckDb[b].store (0.0f, std::memory_order_relaxed);
    }
    broadGainBuffer.setSize (1, scratchSize);
    broadGainBuffer.clear();
    scBroadEnv = 0.0f;
    carveBroadGain = 1.0f;
    broadDuckSmoothDb = 0.0f;
    broadHold = 0;
    broadFallTime = 0;
    gapBleedScale = 1.0f;
    gapArmCount = 0;
    gapConfirmedNow = false;
    gapEnvFast = 0.0f;
    broadDuckDb.store (0.0f, std::memory_order_relaxed);
    glueEnv = 0.0f;
    glueGain = 1.0f;
    glueGrSmoothDb = 0.0f;
    carveReductionDb.store (0.0f, std::memory_order_relaxed);
    gainReductionDb.store (0.0f, std::memory_order_relaxed);

    limiterEnvelope = 0.0f;
    limiterGain = 1.0f;

    rideGainSmooth.reset (sampleRate, 0.15);
    rideGainSmooth.setCurrentAndTargetValue (1.0f);
    rideLevelDb = rideTargetDb;

    lastAir = -999.0f;
    lastDemud = -999.0f;
    wasBypassed = false;

    resetLearnAccumulators();
    learnArmed = false;
    learnPrevParam = learnParam->load (std::memory_order_relaxed) > 0.5f;
    learnWasPlaying = true;
    if (learnStatus.load (std::memory_order_relaxed) == 1)
        learnStatus.store (0, std::memory_order_relaxed);

    prepared = true;
}

void PocketProcessor::releaseResources() {}

bool PocketProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainInputChannelSet() != juce::AudioChannelSet::stereo()
        || layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.inputBuses[1];
        if (! sc.isDisabled()
            && sc != juce::AudioChannelSet::stereo()
            && sc != juce::AudioChannelSet::mono())
            return false;
    }
    return true;
}

//==============================================================================
void PocketProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                    juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const auto numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    // Never process before prepareToPlay (host flush/scan safety).
    if (! prepared)
        return;

    stepLearnGlide();

    auto mainIn = getBusBuffer (buffer, true, 0);
    auto mainOut = getBusBuffer (buffer, false, 0);
    const int numCh = juce::jmin (2, mainOut.getNumChannels());
    if (numCh <= 0)
        return;

    if (mainOut.getWritePointer (0) != mainIn.getReadPointer (0))
        for (int ch = 0; ch < numCh; ++ch)
            mainOut.copyFrom (ch, 0, mainIn, ch, 0, numSamples);

    // Sidechain view: absent, disabled, unrouted - or the header
    // selector set to Off - all read as silence (no carve).
    juce::AudioBuffer<float> scView;
    bool haveSc = false;
    if (sidechainParam->load (std::memory_order_relaxed) < 0.5f)
    {
        if (auto* scBus = getBus (true, 1))
        {
            if (scBus->isEnabled())
            {
                scView = getBusBuffer (buffer, true, 1);
                haveSc = scView.getNumChannels() > 0;
            }
        }
    }
    const int scCh = haveSc ? juce::jmin (2, scView.getNumChannels()) : 0;

    const float pocketPoints = pocketParam->load (std::memory_order_relaxed);
    const float carvePoints = carveParam->load (std::memory_order_relaxed);
    const float gluePoints = glueParam->load (std::memory_order_relaxed);
    const float airPoints = airParam->load (std::memory_order_relaxed);
    const float demudPoints = demudParam->load (std::memory_order_relaxed);
    const float spacePoints = spaceParam->load (std::memory_order_relaxed);
    const float focusPoints = focusParam->load (std::memory_order_relaxed);
    const bool bypassed = bypassParam->load (std::memory_order_relaxed) > 0.5f;

    // FOCUS weights recompute only when the slider actually moves
    // (fix round 2): a handful of float ops once per change.
    if (std::abs (focusPoints - lastFocusPoints) > 0.001f)
    {
        updateFocusWeights (focusPoints);
        lastFocusPoints = focusPoints;
    }

    if (bypassed && ! wasBypassed)
    {
        // Flush the wet state once, on bypass entry, so the chain
        // comes back clean.
        for (int b = 0; b < numBands; ++b)
        {
            scEnv[b] = 0.0f;
            carveGain[b] = 1.0f;
            duckSmoothDb[b] = 0.0f;
            carveHold[b] = 0;
            duckFallTime[b] = 0;
        }
        scBroadEnv = 0.0f;
        carveBroadGain = 1.0f;
        broadDuckSmoothDb = 0.0f;
        broadHold = 0;
        broadFallTime = 0;
        gapBleedScale = 1.0f;
        gapArmCount = 0;
        gapConfirmedNow = false;
        gapEnvFast = 0.0f;
        glueEnv = 0.0f;
        glueGain = 1.0f;
        glueGrSmoothDb = 0.0f;
        limiterEnvelope = 0.0f;
        limiterGain = 1.0f;
        rideLevelDb = rideTargetDb;
        rideGainSmooth.setCurrentAndTargetValue (1.0f);
        carveReductionDb.store (0.0f, std::memory_order_relaxed);
        gainReductionDb.store (0.0f, std::memory_order_relaxed);
        wasBypassed = true;
    }
    if (! bypassed)
        wasBypassed = false;

    for (int ch = 0; ch < numCh; ++ch)
        inputLevel[ch].store (mainOut.getMagnitude (ch, 0, numSamples),
                              std::memory_order_relaxed);

    // Spectrum + LISTEN measurements run on the raw inputs on EVERY
    // block, bypassed or not, so the meter and LISTEN never go blind.
    // (Analysis banks are skipped only when bypassed AND idle-cheap:
    // they are bounded at ~3% of a core; behaviour stays identical to
    // Throne build-v2's deliberate choice.)
    if (numSamples <= scratchBuffer.getNumSamples())
    {
        feedSpectrum (mainOut, numCh, numSamples, false);
        if (haveSc)
        {
            feedSpectrum (scView, scCh, numSamples, true);
        }
        else
        {
            for (int b = 0; b < numSpecBands; ++b)
            {
                specVocalSmooth[b] += 0.08f * (-70.0f - specVocalSmooth[b]);
                specVocalDb[b].store (specVocalSmooth[b], std::memory_order_relaxed);
            }
        }

        BlockMeas meas;
        measureBlock (mainOut, haveSc ? &scView : nullptr, numSamples, meas);
        updateLearn (meas, numSamples);
    }

    const float sr = (float) currentSampleRate;
    const float pocket01 = pocketPoints / 100.0f;
    const float carve01 = carvePoints / 100.0f;
    const float glue01 = gluePoints / 100.0f;
    const float space01 = spacePoints / 100.0f;
    const bool airActive = std::abs (airPoints - 50.0f) > 0.5f;
    const bool demudActive = std::abs (demudPoints - 50.0f) > 0.5f;

    //--------------------------------------------------------------------------
    // POCKET ride target for this block (Throne's RIDE law): slow
    // follower on the beat's own input level, correction clamped
    // +/-3 dB and scaled by POCKET. Silence below -60 dBFS never
    // moves the follower.
    {
        float rideTargetGain = 1.0f;
        if (pocket01 > 0.005f)
        {
            double sumSq = 0.0;
            for (int ch = 0; ch < numCh; ++ch)
            {
                const auto* data = mainOut.getReadPointer (ch);
                for (int i = 0; i < numSamples; ++i)
                    sumSq += (double) data[i] * (double) data[i];
            }
            const float rmsDb = (float) (10.0 * std::log10 (
                sumSq / (double) (numSamples * numCh) + 1.0e-12));
            if (rmsDb > -60.0f)
            {
                const float blockSeconds = (float) numSamples / sr;
                const float attackCoef = 1.0f - std::exp (-blockSeconds / 0.400f);
                const float releaseCoef = 1.0f - std::exp (-blockSeconds / 1.200f);
                const float coef = rmsDb > rideLevelDb ? attackCoef : releaseCoef;
                rideLevelDb += coef * (rmsDb - rideLevelDb);
            }
            const float correctionDb = juce::jlimit (-3.0f, 3.0f,
                rideTargetDb - rideLevelDb) * pocket01;
            rideTargetGain = juce::Decibels::decibelsToGain (correctionDb);
        }
        rideGainSmooth.setTargetValue (rideTargetGain);
    }

    //--------------------------------------------------------------------------
    // Sidechain analysis (ALWAYS runs, wet or dry), interleaved per
    // chunk with the wet chain: the four bandpass copies of the
    // vocal, per-sample envelopes, and the smoothed carve gains,
    // written per sample into the trajectory buffers.
    //
    // Carve law per band (Throne fix-round12 ballistics, RE-VOICED
    // in Pocket fix round 1): duck (dB) = CARVEcurve * weight *
    // depth * sqrt(clamp((envDb + 46) / 26)). The v1 deep voicing
    // (depths {13.7, 17.6, 23.5, 15.6}, linear CARVE) measured
    // 10.7 dB at the defaults and drowned the beat in LUNA —
    // "every time the vocal speaks the beat drops too low" — and
    // its sheer depth swamped every other knob's audible delta.
    // Fix round 1: depths scaled to {7.1, 9.2, 12.2, 8.1}
    // (~x0.52 of v1) and CARVE given a ^1.3 taper, so the mid-range
    // is the working range (steady dip 5-7 dB at CARVE 45 +
    // POCKET 72) while the deep end stays reachable (10-12 dB at
    // CARVE 100). Fix round 2: the fixed weight table {0.55, 0.85,
    // 1.0, 0.80} (centre of gravity ~1.5 kHz - Gutta heard it as
    // "carving at like 1000") is replaced by the FOCUS law:
    // focusWeight / focusDepthScale from updateFocusWeights, a
    // floored gaussian bump around the user's centre with a
    // constant total depth budget, sized so the presence-measured
    // depth stays in the round-1 family while the low bands gain
    // real depth (default centre 620 Hz). POCKET
    // drives the broadband duck on the same norm (0.27 * 9.2,
    // sqrt norm on (broadDb + 44) / 24; trimmed from 0.35 in
    // round 1).
    const float carveCurve = std::pow (carve01, 1.3f);
    const float envAttack = std::exp (-1.0f / (0.003f * sr));    // 3 ms
    const float envRelease = std::exp (-1.0f / (0.150f * sr));   // 150 ms
    // Round 6/8/12 ballistics: duck smoothed in dB (attack 65 ms /
    // release 150 ms), gain attacks at 16 ms, HOLDS 150 ms, releases
    // at 160 ms. POCKET BREATHING TUNE (this plugin's own voicing,
    // measured on the probe gate in tests/): Throne round-12's
    // breathing stage (220 ms fall trigger, 55 ms fast release) left
    // ~60-70% of the dip in place at gap+400 ms on the probe - short
    // of the 70-85% recovery target. Pocket shortens the trigger to
    // 120 ms (still above the 35-100 ms syllable nulls and stop
    // closures the hold exists to bridge), quickens the fast duck
    // release to 35 ms, and gives the GAIN stage its own fast
    // release (50 ms) once a gap is confirmed, with the hold waived
    // from that point. In-phrase smoothness is governed by the
    // untouched stages (probe: std 0.28 vs the 0.60 gate).
    const float duckAttack = std::exp (-1.0f / (0.075f * sr));
    const float duckRelease = std::exp (-1.0f / (0.185f * sr));
    const float duckReleaseFast = std::exp (-1.0f / (0.035f * sr));
    const int fallAccelSamples = (int) (0.120f * sr);
    const float gapBleed = std::exp (-1.0f / (0.040f * sr));   // confirmed-gap target bleed, 40 ms
    const int gapArmSamples = (int) (0.090f * sr);             // env must stay low this long to arm the bleed
    const float gapFastRelease = std::exp (-1.0f / (0.030f * sr));   // gap detector follower, 30 ms
    const float gainAttack = std::exp (-1.0f / (0.019f * sr));
    const float gainRelease = std::exp (-1.0f / (0.160f * sr));
    const float gainReleaseFast = std::exp (-1.0f / (0.050f * sr));
    const int holdSamples = (int) (0.150f * sr);

    float blockMinCarveGain = 1.0f;
    float blockMaxCarveDb = 0.0f;
    float blockMaxGrDb = 0.0f;

    const float glueAttack = std::exp (-1.0f / (0.010f * sr));
    const float glueRelease = std::exp (-1.0f / (0.240f * sr));
    const float glueGainSmooth = std::exp (-1.0f / (0.008f * sr));
    const float glueGrAtk = std::exp (-1.0f / (0.050f * sr));
    const float glueGrRel = std::exp (-1.0f / (0.300f * sr));
    const float glueRatio = 1.0f + glue01 * 1.0f;                  // up to 2:1
    const float glueSlope = glueRatio > 1.0f ? (1.0f - 1.0f / glueRatio) : 0.0f;
    const float sideGain = 1.0f + space01 * 0.9f;
    const float satMix = glue01 * 0.30f;
    const float satDrive = 1.0f + 2.5f * satMix;
    const float satNorm = std::tanh (satDrive);

    if (airActive && std::abs (airPoints - lastAir) > 0.01f)
    {
        updateAirShelf (airPoints);
        lastAir = airPoints;
    }
    if (demudActive && std::abs (demudPoints - lastDemud) > 0.01f)
    {
        updateDemud (demudPoints);
        lastDemud = demudPoints;
    }

    const bool otherStages = glue01 > 0.001f || space01 > 0.005f
        || airActive || demudActive || pocket01 > 0.001f;

    for (int chunkStart = 0; chunkStart < numSamples; chunkStart += scratchSize)
    {
        const int chunkLen = juce::jmin (scratchSize, numSamples - chunkStart);

        for (int b = 0; b < numBands; ++b)
        {
            if (haveSc)
            {
                for (int ch = 0; ch < numCh; ++ch)
                    scBandBuffer[b].copyFrom (ch, 0, scView, juce::jmin (ch, scCh - 1),
                                              chunkStart, chunkLen);
                juce::dsp::AudioBlock<float> blk (scBandBuffer[b]);
                auto sub = blk.getSubBlock (0, (size_t) chunkLen)
                              .getSubsetChannelBlock (0, (size_t) numCh);
                juce::dsp::ProcessContextReplacing<float> ctx (sub);
                scFilters[b].process (ctx);
            }
            else
            {
                scBandBuffer[b].clear (0, chunkLen);
            }
        }

        const float* scBandData[numBands][2];
        for (int b = 0; b < numBands; ++b)
        {
            scBandData[b][0] = scBandBuffer[b].getReadPointer (0);
            scBandData[b][1] = numCh > 1 ? scBandBuffer[b].getReadPointer (1) : nullptr;
        }
        const float* scRaw0 = haveSc ? scView.getReadPointer (0) : nullptr;
        const float* scRaw1 = haveSc && scCh > 1 ? scView.getReadPointer (1) : scRaw0;

        float* gainTraj[numBands];
        for (int b = 0; b < numBands; ++b)
            gainTraj[b] = carveGainBuffer[b].getWritePointer (0);
        float* broadTraj = broadGainBuffer.getWritePointer (0);
        float chunkMinCarveGain = 1.0f;

        for (int i = 0; i < chunkLen; ++i)
        {
            for (int b = 0; b < numBands; ++b)
            {
                float s = std::abs (scBandData[b][0][i]);
                if (scBandData[b][1] != nullptr)
                    s = juce::jmax (s, std::abs (scBandData[b][1][i]));
                if (! std::isfinite (s)) s = 0.0f;

                float& env = scEnv[b];
                if (s > env) env = s + envAttack * (env - s);
                else         env = s + envRelease * (env - s);

                const float envDb = juce::Decibels::gainToDecibels (env, -100.0f);
                float norm = std::sqrt (juce::jlimit (0.0f, 1.0f, (envDb + 46.0f) / 26.0f));
                norm = norm * (0.85f + 0.15f * norm);   // softened low-end slope: quiet voices modulate less
                const float duckDb = carveCurve * focusDepthScale * focusWeight[b] * carveDepthDb[b] * norm;

                // Breathing: the global gap state (driven by the
                // vocal's OVERALL level in the broadband section
                // below; one sample of lag is irrelevant) scales
                // every duck target toward zero in a confirmed
                // phrase gap.
                float& ds = duckSmoothDb[b];
                const float effDuck = duckDb * gapBleedScale;

                if (effDuck > ds)
                {
                    ds = effDuck + duckAttack * (ds - effDuck);
                    duckFallTime[b] = 0;
                }
                else
                {
                    if (duckDb < ds - 0.01f && duckFallTime[b] < fallAccelSamples)
                        ++duckFallTime[b];
                    else if (duckDb >= ds - 0.01f)
                        duckFallTime[b] = 0;
                    const float rel = (gapConfirmedNow || duckFallTime[b] >= fallAccelSamples) ? duckReleaseFast : duckRelease;
                    ds = effDuck + rel * (ds - effDuck);
                }
                if (ds > blockMaxCarveDb) blockMaxCarveDb = ds;
                const float target = juce::Decibels::decibelsToGain (-ds);
                float& g = carveGain[b];
                const bool gapConfirmed = gapConfirmedNow || duckFallTime[b] >= fallAccelSamples;
                if (target < g - 1.0e-6f)
                {
                    g = target + gainAttack * (g - target);
                    carveHold[b] = holdSamples;
                }
                else if (carveHold[b] > 0 && ! gapConfirmed)
                {
                    --carveHold[b];
                }
                else
                {
                    const float rel = gapConfirmed ? gainReleaseFast : gainRelease;
                    g = target + rel * (g - target);
                }
                if (g < blockMinCarveGain) blockMinCarveGain = g;
                if (g < chunkMinCarveGain) chunkMinCarveGain = g;
                gainTraj[b][i] = g;
            }

            float sb = 0.0f;
            if (scRaw0 != nullptr)
            {
                sb = juce::jmax (std::abs (scRaw0[chunkStart + i]),
                                 std::abs (scRaw1[chunkStart + i]));
                if (! std::isfinite (sb)) sb = 0.0f;
            }
            if (sb > scBroadEnv) scBroadEnv = sb + envAttack * (scBroadEnv - sb);
            else                 scBroadEnv = sb + envRelease * (scBroadEnv - sb);
            const float broadDb = juce::Decibels::gainToDecibels (scBroadEnv, -100.0f);
            const float broadNormRaw = std::sqrt (juce::jlimit (0.0f, 1.0f, (broadDb + 44.0f) / 24.0f));
            const float broadNorm = broadNormRaw * (0.85f + 0.15f * broadNormRaw);
            const float broadDuckDb = pocket01 * 0.27f * broadNorm * 9.2f;
            // Global breathing state: a DEDICATED fast peak
            // follower on the vocal (30 ms release - the main
            // detector envelope needs ~450 ms to fall to -34 dB,
            // far too slow to see a gap in time). Below -30 dB
            // for 90 ms = a real phrase gap (stop closures last
            // at most ~60 ms and never sustain it; individual
            // band envelopes vanish mid-phrase legitimately, so
            // they must never arm this). While confirmed, every
            // duck target bleeds toward zero at 40 ms and the
            // gain stages waive their holds - the pocket opens
            // back up between phrases. The vocal's return over
            // -26 dB snaps it all off.
            if (sb > gapEnvFast) gapEnvFast = sb;
            else                 gapEnvFast = sb + gapFastRelease * (gapEnvFast - sb);
            const float gapDb = juce::Decibels::gainToDecibels (gapEnvFast, -100.0f);
            if (gapDb > -26.0f)
            {
                gapBleedScale = 1.0f;
                gapArmCount = 0;
                gapConfirmedNow = false;
            }
            else if (gapDb < -30.0f)
            {
                if (gapArmCount < gapArmSamples)
                    ++gapArmCount;
                else
                {
                    gapConfirmedNow = true;
                    gapBleedScale *= gapBleed;
                }
            }
            const float effBroadDuck = broadDuckDb * gapBleedScale;
            if (effBroadDuck > broadDuckSmoothDb)
            {
                broadDuckSmoothDb = effBroadDuck + duckAttack * (broadDuckSmoothDb - effBroadDuck);
                broadFallTime = 0;
            }
            else
            {
                if (broadDuckDb < broadDuckSmoothDb - 0.01f && broadFallTime < fallAccelSamples)
                    ++broadFallTime;
                else if (broadDuckDb >= broadDuckSmoothDb - 0.01f)
                    broadFallTime = 0;
                const float rel = (gapConfirmedNow || broadFallTime >= fallAccelSamples) ? duckReleaseFast : duckRelease;
                broadDuckSmoothDb = effBroadDuck + rel * (broadDuckSmoothDb - effBroadDuck);
            }
            const float broadTarget = juce::Decibels::decibelsToGain (-broadDuckSmoothDb);
            const bool broadGap = gapConfirmedNow || broadFallTime >= fallAccelSamples;
            if (broadTarget < carveBroadGain - 1.0e-6f)
            {
                carveBroadGain = broadTarget + gainAttack * (carveBroadGain - broadTarget);
                broadHold = holdSamples;
            }
            else if (broadHold > 0 && ! broadGap)
            {
                --broadHold;
            }
            else
            {
                const float rel = broadGap ? gainReleaseFast : gainRelease;
                carveBroadGain = broadTarget + rel * (carveBroadGain - broadTarget);
            }
            if (carveBroadGain < blockMinCarveGain) blockMinCarveGain = carveBroadGain;
            if (carveBroadGain < chunkMinCarveGain) chunkMinCarveGain = carveBroadGain;
            broadTraj[i] = carveBroadGain;
        }

        // Wet chain only when it can change the sound; otherwise the
        // chunk is the input BIT FOR BIT (the house dry standard).
        const bool chunkWet = ! bypassed
            && (otherStages || ((carve01 > 0.001f || pocket01 > 0.001f)
                                && chunkMinCarveGain < 0.9999f));
        if (chunkWet)
        {

        // --- Band split (complementary: bands sum back to x) -------
        for (int ch = 0; ch < numCh; ++ch)
        {
            bandLowBuffer.copyFrom (ch, 0, mainOut, ch, chunkStart, chunkLen);
            bandRest1Buffer.copyFrom (ch, 0, mainOut, ch, chunkStart, chunkLen);
        }
        {
            juce::dsp::AudioBlock<float> b (bandLowBuffer);
            auto sub = b.getSubBlock (0, (size_t) chunkLen)
                         .getSubsetChannelBlock (0, (size_t) numCh);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            splitLP300.process (ctx);
        }
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* rest = bandRest1Buffer.getWritePointer (ch);
            const auto* low = bandLowBuffer.getReadPointer (ch);
            for (int i = 0; i < chunkLen; ++i)
                rest[i] -= low[i];
            bandLowMidBuffer.copyFrom (ch, 0, bandRest1Buffer, ch, 0, chunkLen);
        }
        {
            juce::dsp::AudioBlock<float> b (bandLowMidBuffer);
            auto sub = b.getSubBlock (0, (size_t) chunkLen)
                         .getSubsetChannelBlock (0, (size_t) numCh);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            splitLP1000.process (ctx);
        }
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* rest2 = bandRest2Buffer.getWritePointer (ch);
            const auto* rest1 = bandRest1Buffer.getReadPointer (ch);
            const auto* lowmid = bandLowMidBuffer.getReadPointer (ch);
            for (int i = 0; i < chunkLen; ++i)
                rest2[i] = rest1[i] - lowmid[i];
            bandPresBuffer.copyFrom (ch, 0, bandRest2Buffer, ch, 0, chunkLen);
        }
        {
            juce::dsp::AudioBlock<float> b (bandPresBuffer);
            auto sub = b.getSubBlock (0, (size_t) chunkLen)
                         .getSubsetChannelBlock (0, (size_t) numCh);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            splitLP4000.process (ctx);
        }
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* airB = bandAirBuffer.getWritePointer (ch);
            const auto* rest2 = bandRest2Buffer.getReadPointer (ch);
            const auto* pres = bandPresBuffer.getReadPointer (ch);
            for (int i = 0; i < chunkLen; ++i)
                airB[i] = rest2[i] - pres[i];
        }

        // --- Per-sample: carve, sum, GLUE (+sat), SPACE -------------
        float* bandData[numBands][2] = {
            { bandLowBuffer.getWritePointer (0), numCh > 1 ? bandLowBuffer.getWritePointer (1) : nullptr },
            { bandLowMidBuffer.getWritePointer (0), numCh > 1 ? bandLowMidBuffer.getWritePointer (1) : nullptr },
            { bandPresBuffer.getWritePointer (0), numCh > 1 ? bandPresBuffer.getWritePointer (1) : nullptr },
            { bandAirBuffer.getWritePointer (0), numCh > 1 ? bandAirBuffer.getWritePointer (1) : nullptr }
        };
        auto* mix0 = mixBuffer.getWritePointer (0);
        auto* mix1 = numCh > 1 ? mixBuffer.getWritePointer (1) : nullptr;

        for (int i = 0; i < chunkLen; ++i)
        {
            float acc0 = 0.0f, acc1 = 0.0f;
            for (int band = 0; band < numBands; ++band)
            {
                float s0 = bandData[band][0][i];
                float s1 = bandData[band][1] != nullptr ? bandData[band][1][i] : s0;
                if (! std::isfinite (s0)) s0 = 0.0f;
                if (! std::isfinite (s1)) s1 = 0.0f;
                const float g = gainTraj[band][i];
                acc0 += s0 * g;
                acc1 += s1 * g;
            }
            acc0 *= broadTraj[i];
            acc1 *= broadTraj[i];

            // GLUE: gentle feed-forward soft-knee compression
            // (linked envelope, ratio at most 2:1) + makeup.
            if (glue01 > 0.001f)
            {
                const float peak = juce::jmax (std::abs (acc0), std::abs (acc1));
                if (peak > glueEnv) glueEnv = peak + glueAttack * (glueEnv - peak);
                else                glueEnv = peak + glueRelease * (glueEnv - peak);
                const float envDb = juce::Decibels::gainToDecibels (glueEnv, -100.0f);
                const float over = envDb + 20.0f;
                float grDb = 0.0f;
                if (over > 3.0f)
                    grDb = glueSlope * over;
                else if (over > -3.0f)
                    grDb = glueSlope * (over + 3.0f) * (over + 3.0f) / 12.0f;
                grDb = juce::jmin (grDb, 8.0f);
                if (grDb > blockMaxGrDb) blockMaxGrDb = grDb;
                const float target = juce::Decibels::decibelsToGain (-grDb);
                glueGain = target + glueGainSmooth * (glueGain - target);
                glueGrSmoothDb = grDb + (grDb > glueGrSmoothDb ? glueGrAtk : glueGrRel)
                                          * (glueGrSmoothDb - grDb);
                const float makeup = juce::Decibels::decibelsToGain (
                    juce::jmin (0.5f * glueGrSmoothDb, 4.0f));
                acc0 *= glueGain * makeup;
                acc1 *= glueGain * makeup;

                // Analog saturation: a gentle tanh stage whose mix
                // grows with GLUE. Unity-ish at low level, rounds
                // the peaks - thickens without level jumps.
                if (satMix > 0.001f)
                {
                    auto soft = [&] (float x)
                    {
                        const float s = std::tanh (satDrive * x) / satNorm;
                        return x + satMix * (s - x);
                    };
                    acc0 = soft (acc0);
                    acc1 = soft (acc1);
                }
            }

            // SPACE: mid/side widening - sides open, centre stays.
            if (mix1 != nullptr && sideGain != 1.0f)
            {
                const float midS = 0.5f * (acc0 + acc1);
                const float sideS = 0.5f * (acc0 - acc1) * sideGain;
                acc0 = midS + sideS;
                acc1 = midS - sideS;
            }

            mix0[i] = acc0;
            if (mix1 != nullptr)
                mix1[i] = acc1;
        }

        // --- DE-MUD / BODY, then AIR, on the sum --------------------
        if (demudActive)
        {
            juce::dsp::AudioBlock<float> b (mixBuffer);
            auto sub = b.getSubBlock (0, (size_t) chunkLen)
                         .getSubsetChannelBlock (0, (size_t) numCh);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            demudFilter.process (ctx);
        }
        if (airActive)
        {
            juce::dsp::AudioBlock<float> b (mixBuffer);
            auto sub = b.getSubBlock (0, (size_t) chunkLen)
                         .getSubsetChannelBlock (0, (size_t) numCh);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            airShelfFilter.process (ctx);
        }

        // --- POCKET ride + limiter + hard clamp ----------------------
        {
            const float ceiling = juce::Decibels::decibelsToGain (ceilingDb);

            if (! std::isfinite (limiterEnvelope) || ! std::isfinite (limiterGain))
            {
                limiterEnvelope = 0.0f;
                limiterGain = 1.0f;
            }
            const float limEnvAttack = std::exp (-1.0f / (0.0001f * sr));
            const float limEnvRelease = std::exp (-1.0f / (0.100f * sr));
            const float limGainAttack = std::exp (-1.0f / (0.0002f * sr));
            const float limGainRelease = std::exp (-1.0f / (0.060f * sr));

            auto* out0 = mainOut.getWritePointer (0);
            auto* out1 = numCh > 1 ? mainOut.getWritePointer (1) : nullptr;
            const auto* m0 = mixBuffer.getReadPointer (0);
            const auto* m1 = numCh > 1 ? mixBuffer.getReadPointer (1) : nullptr;

            for (int i = 0; i < chunkLen; ++i)
            {
                const float rideGain = rideGainSmooth.getNextValue();
                float wL = m0[i] * rideGain;
                float wR = (m1 != nullptr ? m1[i] : m0[i]) * rideGain;

                if (! std::isfinite (wL)) wL = 0.0f;
                if (! std::isfinite (wR)) wR = 0.0f;

                const float peak = juce::jmax (std::abs (wL), std::abs (wR));
                if (peak > limiterEnvelope)
                    limiterEnvelope = peak + limEnvAttack * (limiterEnvelope - peak);
                else
                    limiterEnvelope = peak + limEnvRelease * (limiterEnvelope - peak);

                const float targetGain = limiterEnvelope > ceiling ? ceiling / limiterEnvelope : 1.0f;
                if (targetGain < limiterGain)
                    limiterGain = targetGain + limGainAttack * (limiterGain - targetGain);
                else
                    limiterGain = targetGain + limGainRelease * (limiterGain - targetGain);

                wL = juce::jlimit (-ceiling, ceiling, wL * limiterGain);
                wR = juce::jlimit (-ceiling, ceiling, wR * limiterGain);

                out0[chunkStart + i] = wL;
                if (out1 != nullptr)
                    out1[chunkStart + i] = wR;
            }
        }
        } // if (chunkWet)
    } // chunk loop

    float maxDuck = broadDuckSmoothDb;
    for (int b = 0; b < numBands; ++b)
    {
        bandDuckDb[b].store (duckSmoothDb[b], std::memory_order_relaxed);
        maxDuck = juce::jmax (maxDuck, duckSmoothDb[b] + broadDuckSmoothDb);
    }
    broadDuckDb.store (broadDuckSmoothDb, std::memory_order_relaxed);
    carveReductionDb.store (maxDuck, std::memory_order_relaxed);
    gainReductionDb.store (blockMaxGrDb, std::memory_order_relaxed);

    for (int ch = 0; ch < numCh; ++ch)
        outputLevel[ch].store (mainOut.getMagnitude (ch, 0, numSamples),
                               std::memory_order_relaxed);
}

//==============================================================================
float PocketProcessor::getInputLevel (int channel) const noexcept
{
    return inputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

float PocketProcessor::getOutputLevel (int channel) const noexcept
{
    return outputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* PocketProcessor::createEditor()
{
    return new PocketEditor (*this);
}

void PocketProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
    {
        // Throne build-v2 F1: drop any inherited LearnedValues /
        // LearnApplied copies before the fresh ones are added, so a
        // save never carries two copies and a stale (possibly
        // NaN-carrying) one can never shadow the clean values.
        for (int i = xml->getNumChildElements() - 1; i >= 0; --i)
        {
            auto* child = xml->getChildElement (i);
            if (child->hasTagName ("LearnedValues") || child->hasTagName ("LearnApplied"))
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
            for (int i = 0; i < 3; ++i)
                memory->setAttribute (knobIds[i], (double) learnedValues.v[i]);
            xml->addChildElement (memory);
        }
        copyXmlToBinary (*xml, destData);
    }
}

void PocketProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            // Strip the persisted children from the live tree (the
            // members are the single source of truth) so poison can
            // never re-save itself into later sessions.
            for (auto tag : { "LearnedValues", "LearnApplied" })
                if (auto stale = apvts.state.getChildWithName (tag);
                    stale.isValid())
                    apvts.state.removeChild (stale, nullptr);

            if (auto* applied = xml->getChildByName ("LearnApplied"))
                if (applied->getIntAttribute ("value", 0) != 0)
                    learnStatus.store (2, std::memory_order_relaxed);

            if (auto* memory = xml->getChildByName ("LearnedValues"))
            {
                for (int i = 0; i < 3; ++i)
                {
                    // Sanitise on restore (F1): non-finite lands as
                    // the value already held; finite values are
                    // clamped to the knob range 0..100.
                    const double raw = memory->getDoubleAttribute (
                        knobIds[i], (double) learnedValues.v[i]);
                    learnedValues.v[i] = std::isfinite (raw)
                        ? (float) juce::jlimit (0.0, 100.0, raw)
                        : learnedValues.v[i];
                }
                learnedValues.valid = true;
                hasLearnedValues = true;
            }
        }
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PocketProcessor();
}
