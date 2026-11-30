#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <array>
#include <atomic>
#include <cmath>

//==============================================================================
// Allocation-free coefficient updates (Element Run #45 pattern): JUCE's
// Coefficients::make* factories heap-allocate on every call, so the
// ArrayCoefficients factories write the same six numbers straight into
// the existing Coefficients object instead. No audio-thread allocation.
static void setFilterCoeffs (juce::dsp::IIR::Coefficients<float>& coeffs,
                             const std::array<float, 6>& values) noexcept
{
    auto* raw = coeffs.getRawCoefficients();
    for (int i = 0; i < 6; ++i)
        raw[i] = values[i];
}

// Input soft clip (Element Run #48 pattern): tanh, threshold ~-1 dBFS,
// identity below the threshold, bends toward 1.0 asymptotically above
// it, so a hot input eases into the sweet spot and can never hard-clip.
static float softClipInput (float x) noexcept
{
    static constexpr float threshold = 0.8912509f; // -1 dBFS
    const float ax = std::abs (x);
    if (ax <= threshold)
        return x;
    return std::copysign (threshold + (1.0f - threshold)
                          * std::tanh ((ax - threshold) / (1.0f - threshold)), x);
}

//==============================================================================
CrownMeProcessor::CrownMeProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    inputParam     = apvts.getRawParameterValue ("input");
    cleanParam     = apvts.getRawParameterValue ("clean");
    pocketParam    = apvts.getRawParameterValue ("pocket");
    vocalParam     = apvts.getRawParameterValue ("vocal");
    elementParam   = apvts.getRawParameterValue ("element");
    glueParam      = apvts.getRawParameterValue ("glue");
    airParam       = apvts.getRawParameterValue ("air");
    widthParam     = apvts.getRawParameterValue ("width");
    characterParam = apvts.getRawParameterValue ("character");
    rideParam      = apvts.getRawParameterValue ("ride");
    limitParam     = apvts.getRawParameterValue ("limit");
    outputParam    = apvts.getRawParameterValue ("output");
    learnParam     = apvts.getRawParameterValue ("learn");
    bypassParam    = apvts.getRawParameterValue ("bypass");
}

juce::AudioProcessorValueTreeState::ParameterLayout
CrownMeProcessor::createParameterLayout()
{
    using Range = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // All 12 knobs are floats 0..100 (blueprint knob standard).
    auto knob = [&params] (const char* id, const char* name, float def)
    {
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), name,
            Range (0.0f, 100.0f, 0.1f), def,
            juce::AudioParameterFloatAttributes().withLabel ("%")));
    };

    knob ("input",     "Input",     50.0f);
    knob ("clean",     "Clean",     40.0f);
    knob ("pocket",    "Pocket",    45.0f);
    knob ("vocal",     "Vocal",     50.0f);
    knob ("element",   "Element",   65.0f);
    knob ("glue",      "Glue",      40.0f);
    knob ("air",       "Air",       50.0f);
    knob ("width",     "Width",     45.0f);
    knob ("character", "Character", 50.0f);
    knob ("ride",      "Gain Ride", 25.0f);
    knob ("limit",     "Limit",     45.0f);
    knob ("output",    "Output",    50.0f);

    // GUTTA preset picker (blueprint section 4, exact names).
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("preset", 1), "Preset",
        juce::StringArray { "GUTTA Sweet Spot", "GUTTA Trap King",
                            "GUTTA Pimp Talk", "The King Is Back",
                            "GUTTA I'm Still Here" }, 0));

    // A-B compare: A = mine, B = pro (learned / preset).
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("ab", 1), "A-B",
        juce::StringArray { "A (Mine)", "B (Pro)" }, 0));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("learn", 1), "Learn", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false));

    return { params.begin(), params.end() };
}

//==============================================================================
// GUTTA presets: 5 distinct knob sets for all 12 knobs, written straight
// into the APVTS (Element applyPreset pattern), so the knobs visibly
// move, the choice saves with the session, and LEARN can override after.
void CrownMeProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, 4, index);
    cancelLearnGlide();

    auto setParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };

    // Order: input, clean, pocket, vocal, element, glue, air, width,
    // character, ride, limit, output.
    KnobSet k;
    if (index == 1)       // GUTTA Trap King - hard, punchy, loud front
    {
        k = { 52.0f, 55.0f, 65.0f, 68.0f, 80.0f, 62.0f, 58.0f, 40.0f,
              58.0f, 35.0f, 62.0f, 52.0f };
    }
    else if (index == 2)  // GUTTA Pimp Talk - smooth, slick, warm
    {
        k = { 48.0f, 35.0f, 35.0f, 55.0f, 55.0f, 30.0f, 38.0f, 55.0f,
              38.0f, 30.0f, 35.0f, 48.0f };
    }
    else if (index == 3)  // The King Is Back - bold, big stage, bright
    {
        k = { 54.0f, 50.0f, 55.0f, 72.0f, 88.0f, 55.0f, 66.0f, 62.0f,
              74.0f, 40.0f, 68.0f, 54.0f };
    }
    else if (index == 4)  // GUTTA I'm Still Here - present, confident
    {
        k = { 51.0f, 45.0f, 52.0f, 62.0f, 74.0f, 48.0f, 54.0f, 50.0f,
              56.0f, 32.0f, 55.0f, 51.0f };
    }
    else                  // GUTTA Sweet Spot - the factory defaults
    {
        k = { 50.0f, 40.0f, 45.0f, 50.0f, 65.0f, 40.0f, 50.0f, 45.0f,
              50.0f, 25.0f, 45.0f, 50.0f };
    }

    setParam ("input", k.input);
    setParam ("clean", k.clean);
    setParam ("pocket", k.pocket);
    setParam ("vocal", k.vocal);
    setParam ("element", k.element);
    setParam ("glue", k.glue);
    setParam ("air", k.air);
    setParam ("width", k.width);
    setParam ("character", k.character);
    setParam ("ride", k.ride);
    setParam ("limit", k.limit);
    setParam ("output", k.output);
}

//==============================================================================
// A-B compare (Element applyAB pattern): B snapshots ALL current knob
// values first, then applies the pro sound - the stored LEARN values
// (voice memory) if a pass has landed, else the current preset. A
// restores the snapshot exactly.
void CrownMeProcessor::applyAB (int index)
{
    index = juce::jlimit (0, 1, index);
    cancelLearnGlide();

    auto setParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    auto getParam = [this] (const char* id)
    {
        if (auto* p = apvts.getRawParameterValue (id))
            return p->load (std::memory_order_relaxed);
        return 0.0f;
    };

    if (index == 1)   // B: the learned / preset pro sound
    {
        abSnapshot.input = getParam ("input");
        abSnapshot.clean = getParam ("clean");
        abSnapshot.pocket = getParam ("pocket");
        abSnapshot.vocal = getParam ("vocal");
        abSnapshot.element = getParam ("element");
        abSnapshot.glue = getParam ("glue");
        abSnapshot.air = getParam ("air");
        abSnapshot.width = getParam ("width");
        abSnapshot.character = getParam ("character");
        abSnapshot.ride = getParam ("ride");
        abSnapshot.limit = getParam ("limit");
        abSnapshot.output = getParam ("output");
        abSnapshotValid = true;

        if (learnStatus.load (std::memory_order_relaxed) == 2 && hasLearnedValues)
        {
            setParam ("element", learnedValues.element);
            setParam ("clean", learnedValues.clean);
            setParam ("air", learnedValues.air);
            setParam ("limit", learnedValues.limit);
            setParam ("output", learnedValues.output);
            setParam ("pocket", learnedValues.pocket);
            setParam ("vocal", learnedValues.vocal);
        }
        else
        {
            applyPreset ((int) getParam ("preset"));
        }
    }
    else              // A: the user's own settings, restored exactly
    {
        if (! abSnapshotValid)
            return;
        setParam ("input", abSnapshot.input);
        setParam ("clean", abSnapshot.clean);
        setParam ("pocket", abSnapshot.pocket);
        setParam ("vocal", abSnapshot.vocal);
        setParam ("element", abSnapshot.element);
        setParam ("glue", abSnapshot.glue);
        setParam ("air", abSnapshot.air);
        setParam ("width", abSnapshot.width);
        setParam ("character", abSnapshot.character);
        setParam ("ride", abSnapshot.ride);
        setParam ("limit", abSnapshot.limit);
        setParam ("output", abSnapshot.output);
    }
}

//==============================================================================
// Filter coefficient updates - called only when a cached value changed
// (Run #45 rule: no per-block coefficient churn, no allocation).
void CrownMeProcessor::updateCleanFilters (float clean)
{
    const float depth = juce::jlimit (0.0f, 1.0f, clean / 100.0f);

    // 35 Hz highpass is always in (rumble has no musical use on a master
    // bus); the 300 Hz mud cut deepens with the clean knob: 0 dB at
    // clean 0, -4 dB at clean 100.
    setFilterCoeffs (*cleanHighPass.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass (
            currentSampleRate, 35.0, 0.707));

    setFilterCoeffs (*cleanMudPeak.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 300.0, 0.9,
            juce::Decibels::decibelsToGain (-4.0f * depth)));
}

void CrownMeProcessor::updatePocketFilters (float dipDb, float liftDb)
{
    setFilterCoeffs (*pocketDip.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 350.0, 0.8,
            juce::Decibels::decibelsToGain (dipDb)));

    setFilterCoeffs (*pocketLift.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 3000.0, 0.8,
            juce::Decibels::decibelsToGain (liftDb)));
}

void CrownMeProcessor::updateStaticFilters (float vocal, float element,
                                            float air, float character)
{
    // VOCAL presence: 3.5 kHz peak, (vocal-50)*0.1 dB = -5..+5 dB.
    setFilterCoeffs (*vocalPeak.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 3500.0, 0.7,
            juce::Decibels::decibelsToGain ((vocal - 50.0f) * 0.1f)));

    // ELEMENT character curve (Element's fixed broad curve): low shelf
    // +2.2, mid peak +4.0, gentle top -1.2, scaled by the element knob
    // 0..1.5 (element 65 default = 0.975, essentially the designed 1.0).
    const float amount = juce::jlimit (0.0f, 1.5f, element / 100.0f * 1.5f);
    setFilterCoeffs (*charLowFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (
            currentSampleRate, 100.0, 0.7,
            juce::Decibels::decibelsToGain (2.2f * amount)));
    setFilterCoeffs (*charMidFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 650.0, 0.55,
            juce::Decibels::decibelsToGain (4.0f * amount)));
    setFilterCoeffs (*charHighFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 13000.0, 0.7,
            juce::Decibels::decibelsToGain (-1.2f * amount)));

    // AIR: 10 kHz high shelf, (air-50)*0.14 dB = -7..+7 dB.
    setFilterCoeffs (*airShelf.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 10000.0, 0.7,
            juce::Decibels::decibelsToGain ((air - 50.0f) * 0.14f)));

    // CHARACTER tilt (Element pattern): t = -1 at 0, 0 at 50 (exactly
    // flat), +1 at 100. Low shelf 200 Hz -2t dB, high shelf 6 kHz +2t dB.
    const float t = juce::jlimit (-1.0f, 1.0f, (character - 50.0f) / 50.0f);
    setFilterCoeffs (*charTiltLowFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (
            currentSampleRate, 200.0, 0.7,
            juce::Decibels::decibelsToGain (-2.0f * t)));
    setFilterCoeffs (*charTiltHighFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 6000.0, 0.7,
            juce::Decibels::decibelsToGain (2.0f * t)));
}

//==============================================================================
// 8-band analysis bank for the editor spectrum: 8 bandpass filters run
// over a copy of the (trimmed) input; per-block RMS per band is smoothed
// and published as dBFS atomics. Analysis only - no latency, no audio
// change, per instance (Run #45 chain-safety rule).
void CrownMeProcessor::feedAnalysis (const juce::AudioBuffer<float>& buffer,
                                     int numChannels, int numSamples)
{
    if (numSamples > analysisBuffer.getNumSamples())
        return;

    for (int b = 0; b < 8; ++b)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            analysisBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

        juce::dsp::AudioBlock<float> analysisBlock (analysisBuffer);
        auto subBlock = analysisBlock.getSubBlock (0, (size_t) numSamples)
                            .getSubsetChannelBlock (0, (size_t) numChannels);
        juce::dsp::ProcessContextReplacing<float> ctx (subBlock);
        analysisFilters[b].process (ctx);

        double sum = 0.0;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* data = analysisBuffer.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
                sum += (double) data[i] * (double) data[i];
        }
        const float rms = (float) std::sqrt (sum / (double) (numSamples * numChannels) + 1.0e-12);
        const float db = juce::jlimit (-70.0f, 0.0f,
            juce::Decibels::gainToDecibels (rms, -70.0f));
        const float prev = spectrumBandDb[b].load (std::memory_order_relaxed);
        const float coeff = db > prev ? 0.65f : 0.08f;
        spectrumBandDb[b].store (prev + coeff * (db - prev), std::memory_order_relaxed);
    }
}

float CrownMeProcessor::getSpectrumBandDb (int band) const noexcept
{
    if (band < 0 || band >= 8) return -70.0f;
    return spectrumBandDb[band].load (std::memory_order_relaxed);
}

//==============================================================================
// Learn (Element machinery): a 3-band + overall analysis of the trimmed
// input accumulates while armed (signal blocks only). Auto-finish at
// 3.0 s of signal; 10 s no-signal timeout; transport-stop finalize.
void CrownMeProcessor::resetLearnAccumulators()
{
    for (auto& sum : learnBandSum)
        sum = 0.0;
    learnOverallSum = 0.0;
    learnSignalSamples = 0.0;
    learnElapsedSeconds.store (0.0f, std::memory_order_relaxed);
}

void CrownMeProcessor::updateLearn (double overallBlockMs,
                                    const double bandBlockMs[3], int numSamples)
{
    const bool armedParam = learnParam->load (std::memory_order_relaxed) > 0.5f;

    bool playing = true;
    if (auto* ph = getPlayHead())
        if (auto position = ph->getPosition())
            playing = position->getIsPlaying();

    if (armedParam && ! learnPrevParam)
    {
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
        else if (overallBlockMs > 1.0e-6)   // signal only (above -60 dBFS RMS)
        {
            learnSilenceSeconds = 0.0;
            learnSignalSamples += (double) numSamples;
            learnOverallSum += overallBlockMs * (double) numSamples;
            for (int b = 0; b < 3; ++b)
                learnBandSum[b] += bandBlockMs[b] * (double) numSamples;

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

void CrownMeProcessor::turnLearnToggleOff()
{
    if (auto* learnParameter = apvts.getParameter ("learn"))
        if (learnParameter->getValue() > 0.5f)
            learnParameter->setValueNotifyingHost (0.0f);
}

//==============================================================================
// LEARN glide (Element Run #46): learned values glide from the old knob
// position to the new one over 24 blocks (~0.5 s, smoothstepped) so the
// jeweled knobs turn and the gold numbers count. User grabbing a knob
// mid-glide wins for that knob.
void CrownMeProcessor::startLearnGlide (const char* id, float to01)
{
    if (learnGlideCount >= 8)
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

void CrownMeProcessor::stepLearnGlide()
{
    if (learnGlideStepsLeft <= 0 || learnGlideCount == 0)
        return;
    const float t = 1.0f - (float) (learnGlideStepsLeft - 1) / (float) kLearnGlideSteps;
    const float eased = t * t * (3.0f - 2.0f * t);
    for (int i = 0; i < learnGlideCount; ++i)
    {
        auto& gl = learnGlides[i];
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (gl.id));
        if (p == nullptr)
            continue;
        if (std::abs (p->getValue() - gl.last01) > 0.03f)
        {
            gl.to01 = gl.last01;   // user grabbed it: their move wins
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

void CrownMeProcessor::cancelLearnGlide()
{
    learnGlideCount = 0;
    learnGlideStepsLeft = 0;
}

//==============================================================================
// finalizeLearn (Element pattern, Crown Me targets): writes
// element/clean/air/limit/output, capped +/-20 points from the current
// (or stored) values; the loudness move is capped +/-4.5 dB toward
// -14 LUFS; pocket/vocal get small nudges from the measured band
// balance (also capped +/-20, in practice far smaller). Fresh values
// blend 50/50 with the persisted voice memory when one exists.
void CrownMeProcessor::finalizeLearn (bool applyResults)
{
    if (! applyResults || learnSignalSamples <= 0.0)
    {
        learnStatus.store (3, std::memory_order_relaxed);
        turnLearnToggleOff();
        return;
    }

    const double overallAvg = learnOverallSum / learnSignalSamples;
    const float measured = (float) (10.0 * std::log10 (juce::jmax (overallAvg, 1.0e-12)) - 0.691);
    learnMeasuredLufs.store (measured, std::memory_order_relaxed);

    auto setParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            startLearnGlide (id, p->convertTo0to1 (value));
    };
    auto current = [this] (std::atomic<float>* p)
    {
        return p->load (std::memory_order_relaxed);
    };
    // Cap a knob move at +/-20 points from its base (blueprint rule).
    auto capped = [] (float base, float target)
    {
        return juce::jlimit (0.0f, 100.0f,
                             base + juce::jlimit (-20.0f, 20.0f, target - base));
    };

    // Loudness: capped +/-4.5 dB toward the -14 LUFS target. The limit
    // knob does most of the work (its drive is ~0.24 dB per point: the
    // processBlock mapping is (limit-50)*0.24 dB around unity drive, see
    // there), output trims the rest; element follows gently.
    const float gainNeeded = juce::jlimit (-4.5f, 4.5f, learnTargetLufs - measured);

    const float baseElement = hasLearnedValues ? learnedValues.element : current (elementParam);
    const float baseClean   = hasLearnedValues ? learnedValues.clean   : current (cleanParam);
    const float baseAir     = hasLearnedValues ? learnedValues.air     : current (airParam);
    const float baseLimit   = hasLearnedValues ? learnedValues.limit   : current (limitParam);
    const float baseOutput  = hasLearnedValues ? learnedValues.output  : current (outputParam);
    const float basePocket  = hasLearnedValues ? learnedValues.pocket  : current (pocketParam);
    const float baseVocal   = hasLearnedValues ? learnedValues.vocal   : current (vocalParam);

    // Band balance relative to overall (dB): low / mid / high.
    float relDb[3];
    for (int b = 0; b < 3; ++b)
    {
        const double bandAvg = learnBandSum[b] / learnSignalSamples;
        relDb[b] = (float) (10.0 * std::log10 (juce::jmax (bandAvg, 1.0e-12))
                          - 10.0 * std::log10 (juce::jmax (overallAvg, 1.0e-12)));
    }
    // House references (Element): low -9, mid -8, high -16.
    const float lowCorr  = juce::jlimit (-3.0f, 3.0f, (-9.0f  - relDb[0]) * 0.5f);
    const float midCorr  = juce::jlimit (-3.0f, 3.0f, (-8.0f  - relDb[1]) * 0.5f);
    const float highCorr = juce::jlimit (-3.0f, 3.0f, (-16.0f - relDb[2]) * 0.5f);

    // Fresh targets from the bases:
    //  element: loudness need gently (2 points per dB) + mid balance.
    //  clean:   a muddy low band (lowCorr negative = lows hot) asks for
    //           more clean; a thin low band asks for less.
    //  air:     high-band balance, 2 points per dB of correction.
    //  limit:   loudness, ~4 points per dB (drive mapping headroom).
    //  output:  the remaining loudness, ~2.8 points per dB (0.36 dB/pt).
    //  pocket:  a strong mid/vocal band can sit in a deeper pocket.
    //  vocal:   a weak mid band wants the vocal pushed forward.
    const float freshElement = capped (baseElement, baseElement + gainNeeded * 2.0f + midCorr * 2.0f);
    const float freshClean   = capped (baseClean,   baseClean   - lowCorr * 4.0f);
    const float freshAir     = capped (baseAir,     baseAir     + highCorr * 2.0f);
    const float freshLimit   = capped (baseLimit,   baseLimit   + gainNeeded * 4.0f);
    const float freshOutput  = capped (baseOutput,  baseOutput  + gainNeeded * 1.5f);
    const float freshPocket  = capped (basePocket,  basePocket  + midCorr * -2.0f);
    const float freshVocal   = capped (baseVocal,   baseVocal   - midCorr * 3.0f);

    // Voice memory: blend 50/50 with the stored signature when one
    // exists (Element Run #48 pattern); first pass writes fresh.
    auto blend = [this] (float fresh, float stored)
    {
        return hasLearnedValues ? 0.5f * (fresh + stored) : fresh;
    };

    learnedValues.element = blend (freshElement, learnedValues.element);
    learnedValues.clean   = blend (freshClean,   learnedValues.clean);
    learnedValues.air     = blend (freshAir,     learnedValues.air);
    learnedValues.limit   = blend (freshLimit,   learnedValues.limit);
    learnedValues.output  = blend (freshOutput,  learnedValues.output);
    learnedValues.pocket  = blend (freshPocket,  learnedValues.pocket);
    learnedValues.vocal   = blend (freshVocal,   learnedValues.vocal);
    hasLearnedValues = true;

    setParam ("element", learnedValues.element);
    setParam ("clean",   learnedValues.clean);
    setParam ("air",     learnedValues.air);
    setParam ("limit",   learnedValues.limit);
    setParam ("output",  learnedValues.output);
    setParam ("pocket",  learnedValues.pocket);
    setParam ("vocal",   learnedValues.vocal);

    learnGlideStepsLeft = kLearnGlideSteps;
    learnStatus.store (2, std::memory_order_relaxed);
    turnLearnToggleOff();
}

//==============================================================================
void CrownMeProcessor::GlueCompressor::prepare (double sampleRate,
                                                float attackMs, float releaseMs,
                                                float gainAttackMs, float gainReleaseMs)
{
    auto coef = [sampleRate] (float ms)
    {
        return (float) std::exp (-1.0 / (0.001 * (double) ms * sampleRate));
    };

    attackCoef = coef (attackMs);
    releaseCoef = coef (releaseMs);
    gainAttackCoef = coef (gainAttackMs);
    gainReleaseCoef = coef (gainReleaseMs);
    reset();
}

void CrownMeProcessor::GlueCompressor::reset()
{
    envelope = 0.0f;
    gain = 1.0f;
}

float CrownMeProcessor::GlueCompressor::process (float& left, float& right)
{
    const float detector = juce::jmax (std::abs (left), std::abs (right));

    if (detector > envelope)
        envelope = detector + attackCoef * (envelope - detector);
    else
        envelope = detector + releaseCoef * (envelope - detector);

    float targetGain = 1.0f;
    const float envDb = juce::Decibels::gainToDecibels (envelope, -60.0f);
    const float overDb = envDb - thresholdDb;

    if (overDb > 0.0f && ratio > 1.0f)
        targetGain = juce::Decibels::decibelsToGain (-overDb * (1.0f - 1.0f / ratio));

    if (targetGain < gain)
        gain = targetGain + gainAttackCoef * (gain - targetGain);
    else
        gain = targetGain + gainReleaseCoef * (gain - targetGain);

    left *= gain;
    right *= gain;

    return gain < 1.0f ? juce::Decibels::gainToDecibels (1.0f / gain) : 0.0f;
}

//==============================================================================
void CrownMeProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    cancelLearnGlide();

    // Zero-latency chain: no lookahead, no FFT in the audio path (the
    // analysis banks run on copies and never delay the signal), no
    // pitch shifting. Report 0 explicitly so the host never compensates
    // for latency that is not there (BLUEPRINT section 3: report the
    // TRUE latency - the task spec for Crown Me confirms 0).
    setLatencySamples (0);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels = static_cast<juce::uint32> (getTotalNumOutputChannels());

    for (auto* chain : { &cleanHighPass, &cleanMudPeak, &pocketDip, &pocketLift,
                         &vocalPeak, &charLowFilter, &charMidFilter, &charHighFilter,
                         &airShelf, &charTiltLowFilter, &charTiltHighFilter,
                         &pocketDetectFilter })
    {
        chain->prepare (spec);
        chain->reset();
    }

    juce::dsp::ProcessSpec monoSpec = spec;
    monoSpec.numChannels = 1;

    for (int ch = 0; ch < 2; ++ch)
    {
        widthHighPass[ch].setType (juce::dsp::LinkwitzRileyFilterType::highpass);
        widthHighPass[ch].setCutoffFrequency (10000.0f);
        widthHighPass[ch].prepare (monoSpec);
        widthHighPass[ch].reset();
    }

    // GLUE: one wideband feed-forward compressor, mid-speed glue timing.
    glueComp.prepare (sampleRate, 10.0f, 160.0f, 2.0f, 55.0f);

    inputGainSmooth.reset (sampleRate, 0.02);
    outputGainSmooth.reset (sampleRate, 0.02);
    limiterDriveSmooth.reset (sampleRate, 0.05);
    inputGainSmooth.setCurrentAndTargetValue (1.0f);
    outputGainSmooth.setCurrentAndTargetValue (1.0f);
    limiterDriveSmooth.setCurrentAndTargetValue (1.0f);
    widthSmooth = 1.0f;

    limiterEnvelope = 0.0f;
    limiterGain = 1.0f;
    limiterGrSmooth = 0.0f;
    glueGrSmooth = 0.0f;
    pocketEnvelope = 0.0f;
    pocketDipSmoothDb = 0.0f;
    pocketLiftSmoothDb = 0.0f;

    lastClean = -1.0f;   // force coefficient updates on first block
    lastPocketDipDb = 999.0f;
    lastPocketLiftDb = 999.0f;
    lastVocal = -1.0f;
    lastElement = -1.0f;
    lastAir = -1.0f;
    lastCharacter = -1.0f;

    rideGainSmooth.reset (sampleRate, 0.10);
    rideGainSmooth.setCurrentAndTargetValue (1.0f);
    rideLevelDb = rideTargetDb;

    // POCKET detector band: vocal band ~1-4 kHz (wide bandpass at 2 kHz).
    *pocketDetectFilter.state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 2000.0, 0.45);

    // Learn analysis bank: low / mid / high splits (Element: 500 Hz
    // lowpass, 2.5 kHz bandpass, 10 kHz highpass).
    *learnFilters[0].state = *juce::dsp::IIR::Coefficients<float>::makeLowPass (
        sampleRate, 500.0, 0.707);
    *learnFilters[1].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 2500.0, 0.4);
    *learnFilters[2].state = *juce::dsp::IIR::Coefficients<float>::makeHighPass (
        sampleRate, 10000.0, 0.707);

    for (auto& chain : learnFilters)
    {
        chain.prepare (spec);
        chain.reset();
    }

    // 8-band analysis bank for the editor spectrum: log-spaced bandpass
    // centres 65 Hz - 12 kHz (the editor's band centres).
    static constexpr float bandCentres[8] = { 65.0f, 135.0f, 265.0f, 525.0f,
                                              1050.0f, 2100.0f, 4200.0f, 12000.0f };
    for (int b = 0; b < 8; ++b)
    {
        *analysisFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, (double) bandCentres[b], 0.7);
        analysisFilters[b].prepare (spec);
        analysisFilters[b].reset();
        spectrumBandDb[b].store (-70.0f, std::memory_order_relaxed);
    }

    // Scratch buffers sized generously (8192), not exactly to the
    // prepare block size (Element Run #45 lesson: hosts can hand over
    // bigger blocks mid-session).
    learnBuffer.setSize (getTotalNumOutputChannels(), 8192);
    learnBuffer.clear();
    pocketBuffer.setSize (getTotalNumOutputChannels(), 8192);
    pocketBuffer.clear();
    analysisBuffer.setSize (getTotalNumOutputChannels(), 8192);
    analysisBuffer.clear();

    learnSilenceSeconds = 0.0;
    wasBypassed = false;

    resetLearnAccumulators();
    learnArmed = false;
    learnPrevParam = learnParam->load (std::memory_order_relaxed) > 0.5f;
    learnWasPlaying = true;
    if (learnStatus.load (std::memory_order_relaxed) == 1)
        learnStatus.store (0, std::memory_order_relaxed);
}

void CrownMeProcessor::releaseResources() {}

bool CrownMeProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Stereo master bus only, by design.
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================
void CrownMeProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                     juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const auto numChannels = juce::jmin (2, buffer.getNumChannels());
    const auto numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    stepLearnGlide();

    // Analysis bank on a copy of the RAW input, before the bypass
    // early-return, so the spectrum stays alive while bypassed.
    feedAnalysis (buffer, numChannels, numSamples);

    const bool bypassed = bypassParam->load (std::memory_order_relaxed) > 0.5f;

    if (bypassed)
    {
        if (! wasBypassed)
        {
            glueComp.reset();
            limiterEnvelope = 0.0f;
            limiterGain = 1.0f;
            rideLevelDb = rideTargetDb;
            rideGainSmooth.setCurrentAndTargetValue (1.0f);
            wasBypassed = true;
        }

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto peak = buffer.getMagnitude (ch, 0, numSamples);
            inputLevel[ch].store (peak, std::memory_order_relaxed);
            outputLevel[ch].store (peak, std::memory_order_relaxed);
        }
        limiterGrDb.store (0.0f, std::memory_order_relaxed);
        glueGrDb.store (0.0f, std::memory_order_relaxed);
        return;
    }

    wasBypassed = false;

    const float inputKnob     = inputParam->load (std::memory_order_relaxed);
    const float cleanKnob     = cleanParam->load (std::memory_order_relaxed);
    const float pocketKnob    = pocketParam->load (std::memory_order_relaxed);
    const float vocalKnob     = vocalParam->load (std::memory_order_relaxed);
    const float elementKnob   = elementParam->load (std::memory_order_relaxed);
    const float glueKnob      = glueParam->load (std::memory_order_relaxed);
    const float airKnob       = airParam->load (std::memory_order_relaxed);
    const float widthKnob     = widthParam->load (std::memory_order_relaxed);
    const float characterKnob = characterParam->load (std::memory_order_relaxed);
    const float rideKnob      = rideParam->load (std::memory_order_relaxed);
    const float limitKnob     = limitParam->load (std::memory_order_relaxed);
    const float outputKnob    = outputParam->load (std::memory_order_relaxed);

    //--------------------------------------------------------------------------
    // 1. Input trim ((input-50)*0.48 dB = -24..+24 dB), smoothed ramp.
    {
        const auto target = juce::Decibels::decibelsToGain ((inputKnob - 50.0f) * 0.48f);
        const auto start = inputGainSmooth.getCurrentValue();
        inputGainSmooth.setTargetValue (target);
        const auto end = inputGainSmooth.skip (numSamples);
        buffer.applyGainRamp (0, numSamples, start, end);
    }

    // 2. tanh soft clip (Element pattern) - hot inputs ease in.
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* data = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
            data[i] = softClipInput (data[i]);
    }

    for (int ch = 0; ch < numChannels; ++ch)
        inputLevel[ch].store (buffer.getMagnitude (ch, 0, numSamples),
                              std::memory_order_relaxed);

    //--------------------------------------------------------------------------
    // Learn analysis: 3-band bank over a copy of the trimmed input (the
    // chain has not touched it yet, so a pass never measures itself).
    if (numSamples <= learnBuffer.getNumSamples())
    {
        auto meanSquareOf = [&] (const juce::AudioBuffer<float>& b)
        {
            double sum = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto* data = b.getReadPointer (ch);
                for (int i = 0; i < numSamples; ++i)
                    sum += (double) data[i] * (double) data[i];
            }
            return sum / (double) (numSamples * numChannels);
        };

        const double overallBlock = meanSquareOf (buffer);
        double bandBlock[3] = { 0.0, 0.0, 0.0 };

        for (int b = 0; b < 3; ++b)
        {
            for (int ch = 0; ch < numChannels; ++ch)
                learnBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

            juce::dsp::AudioBlock<float> analysisBlock (learnBuffer);
            auto subBlock = analysisBlock.getSubBlock (0, (size_t) numSamples)
                                .getSubsetChannelBlock (0, (size_t) numChannels);
            juce::dsp::ProcessContextReplacing<float> ctx (subBlock);
            learnFilters[b].process (ctx);

            bandBlock[b] = meanSquareOf (learnBuffer);
        }

        updateLearn (overallBlock, bandBlock, numSamples);
    }

    juce::dsp::AudioBlock<float> block (buffer);
    juce::dsp::ProcessContextReplacing<float> context (block);

    //--------------------------------------------------------------------------
    // 3. CLEAN: 35 Hz highpass + 300 Hz mud cut (depths from clean knob).
    if (std::abs (cleanKnob - lastClean) > 0.01f)
    {
        updateCleanFilters (cleanKnob);
        lastClean = cleanKnob;
    }
    cleanHighPass.process (context);
    cleanMudPeak.process (context);

    //--------------------------------------------------------------------------
    // 4. POCKET (Radio Ready job): vocal-band activity detector on a
    //    copy of the cleaned signal. The envelope release is timed from
    //    the host BPM via getPlayHead (one beat at the session tempo,
    //    clamped 80-600 ms; 120 BPM default when the host offers none),
    //    so the pocket breathes with the track. The detector drives a
    //    350 Hz dip (-2.5 dB max) and a 3 kHz lift (+1.5 dB max), both
    //    scaled by the pocket knob and smoothed so the coefficient
    //    updates only happen on a real change (> 0.05 dB).
    {
        float targetDipDb = 0.0f, targetLiftDb = 0.0f;

        if (pocketKnob > 0.5f && numSamples <= pocketBuffer.getNumSamples())
        {
            for (int ch = 0; ch < numChannels; ++ch)
                pocketBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

            juce::dsp::AudioBlock<float> detectBlock (pocketBuffer);
            auto subBlock = detectBlock.getSubBlock (0, (size_t) numSamples)
                                .getSubsetChannelBlock (0, (size_t) numChannels);
            juce::dsp::ProcessContextReplacing<float> detectCtx (subBlock);
            pocketDetectFilter.process (detectCtx);

            double sum = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto* data = pocketBuffer.getReadPointer (ch);
                for (int i = 0; i < numSamples; ++i)
                    sum += (double) data[i] * (double) data[i];
            }
            const float bandRms = (float) std::sqrt (sum / (double) (numSamples * numChannels) + 1.0e-12);

            // Release timed from host BPM (Radio Ready pattern).
            double bpm = 120.0;
            if (auto* ph = getPlayHead())
                if (auto position = ph->getPosition())
                    if (auto tempo = position->getBpm())
                        if (*tempo > 20.0 && *tempo < 400.0)
                            bpm = *tempo;
            const double beatMs = juce::jlimit (80.0, 600.0, 60000.0 / bpm);
            const float releaseCoef = (float) std::exp (-(double) numSamples
                / (0.001 * beatMs * currentSampleRate));

            if (bandRms > pocketEnvelope)
                pocketEnvelope = bandRms;   // fast attack: vocal is here now
            else
                pocketEnvelope = bandRms + releaseCoef * (pocketEnvelope - bandRms);

            // Activity 0..1: vocal band RMS mapped -36..-12 dBFS.
            const float bandDb = juce::Decibels::gainToDecibels (pocketEnvelope, -60.0f);
            const float activity = juce::jlimit (0.0f, 1.0f, (bandDb + 36.0f) / 24.0f);
            const float scale = pocketKnob / 100.0f;
            targetDipDb = -2.5f * activity * scale;
            targetLiftDb = 1.5f * activity * scale;
        }

        // Smooth the gains (block-rate one-pole) so the filters never zipper.
        const float smooth = 0.25f;
        pocketDipSmoothDb += smooth * (targetDipDb - pocketDipSmoothDb);
        pocketLiftSmoothDb += smooth * (targetLiftDb - pocketLiftSmoothDb);

        if (std::abs (pocketDipSmoothDb - lastPocketDipDb) > 0.05f
            || std::abs (pocketLiftSmoothDb - lastPocketLiftDb) > 0.05f)
        {
            updatePocketFilters (pocketDipSmoothDb, pocketLiftSmoothDb);
            lastPocketDipDb = pocketDipSmoothDb;
            lastPocketLiftDb = pocketLiftSmoothDb;
        }
        pocketDip.process (context);
        pocketLift.process (context);
    }

    //--------------------------------------------------------------------------
    // 5-6. VOCAL presence + ELEMENT character curve: cached coefficient
    //      update for the four static knobs (air/character coefficients
    //      are refreshed here too; their filters run after GLUE/WIDTH,
    //      in chain order, below).
    if (std::abs (vocalKnob - lastVocal) > 0.01f
        || std::abs (elementKnob - lastElement) > 0.01f
        || std::abs (airKnob - lastAir) > 0.01f
        || std::abs (characterKnob - lastCharacter) > 0.01f)
    {
        updateStaticFilters (vocalKnob, elementKnob, airKnob, characterKnob);
        lastVocal = vocalKnob;
        lastElement = elementKnob;
        lastAir = airKnob;
        lastCharacter = characterKnob;
    }
    vocalPeak.process (context);
    charLowFilter.process (context);
    charMidFilter.process (context);
    charHighFilter.process (context);

    //--------------------------------------------------------------------------
    // Per-sample section constants.
    const float ceiling = juce::Decibels::decibelsToGain (ceilingDb);

    // GLUE: threshold/ratio from the glue knob (0 = off, 40 default =
    // gentle glue, 100 = tight). Element BandCompressor mapping style.
    glueComp.thresholdDb = -12.0f - 12.0f * (glueKnob / 100.0f);
    glueComp.ratio = 1.0f + 3.0f * (glueKnob / 100.0f);

    // WIDTH: high-band mid/side, width target from the width knob
    // (45 default = a gentle 1.18x side lift on the top band only).
    const float widthTarget = 0.6f + 1.3f * (widthKnob / 100.0f);
    const float widthCoef = 1.0f - std::exp (-1.0f / (0.05f * (float) currentSampleRate));

    auto* channelData0 = buffer.getWritePointer (0);
    auto* channelData1 = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    float blockGlueGr = 0.0f;

    //--------------------------------------------------------------------------
    // 7. GLUE compressor (stereo-linked, wideband) + 8. WIDTH: only the
    //    >10 kHz band is widened (mid/side on the extracted high band,
    //    Element pattern); lows/mids stay centred.
    for (int i = 0; i < numSamples; ++i)
    {
        float sL = channelData0[i];
        float sR = channelData1 != nullptr ? channelData1[i] : sL;

        if (glueKnob > 0.5f)
            blockGlueGr = juce::jmax (blockGlueGr, glueComp.process (sL, sR));

        float hL = widthHighPass[0].processSample (0, sL);
        float hR = widthHighPass[1].processSample (0, sR);

        widthSmooth += widthCoef * (widthTarget - widthSmooth);
        const float midSide = 0.5f * (hL + hR);
        const float sideSide = 0.5f * (hL - hR) * widthSmooth;

        channelData0[i] = (sL - hL) + (midSide + sideSide);
        if (channelData1 != nullptr)
            channelData1[i] = (sR - hR) + (midSide - sideSide);
    }

    //--------------------------------------------------------------------------
    // 9. AIR shelf + 10. CHARACTER tilt (coefficients updated with the
    //    static group above), in chain order after GLUE/WIDTH.
    airShelf.process (context);
    charTiltLowFilter.process (context);
    charTiltHighFilter.process (context);

    //--------------------------------------------------------------------------
    // 11. GAIN RIDE (Element Run #48 pattern): slow follower toward
    //    -14 LUFS approx (RMS proxy), correction clamped +/-3 dB and
    //    scaled by the ride knob; silence never winds the gain up.
    {
        const float srRide = (float) currentSampleRate;
        float rideTargetGain = 1.0f;

        if (rideKnob > 0.5f)
        {
            double sumSq = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto* data = buffer.getReadPointer (ch);
                for (int i = 0; i < numSamples; ++i)
                    sumSq += (double) data[i] * (double) data[i];
            }
            const float rmsDb = (float) (10.0 * std::log10 (
                sumSq / (double) (numSamples * numChannels) + 1.0e-12));

            if (rmsDb > -60.0f)
            {
                const float attackCoef = 1.0f - std::exp (-1.0f / (0.300f * srRide));
                const float releaseCoef = 1.0f - std::exp (-1.0f / (0.800f * srRide));
                const float coef = rmsDb > rideLevelDb ? attackCoef : releaseCoef;
                rideLevelDb += coef * (rmsDb - rideLevelDb);
            }

            const float correctionDb = juce::jlimit (-3.0f, 3.0f,
                rideTargetDb - rideLevelDb) * (rideKnob / 100.0f);
            rideTargetGain = juce::Decibels::decibelsToGain (correctionDb);
        }

        const float rideStart = rideGainSmooth.getCurrentValue();
        rideGainSmooth.setTargetValue (rideTargetGain);
        const float rideEnd = rideGainSmooth.skip (numSamples);
        if (rideStart != 1.0f || rideEnd != 1.0f)
            buffer.applyGainRamp (0, numSamples, rideStart, rideEnd);
    }

    //--------------------------------------------------------------------------
    // 12. LIMITER: smoothed drive into a stereo-linked per-sample
    //     envelope limiter, ceiling -1.0 dBFS (Element pattern). Drive
    //     from the limit knob: (limit-50)*0.24 dB = -12..+12 dB around
    //     unity (45 default = a gentle -1.2 dB, near-unity drive).
    limiterDriveSmooth.setTargetValue (
        juce::Decibels::decibelsToGain ((limitKnob - 50.0f) * 0.24f));

    const float sr = (float) currentSampleRate;
    const float envAttack = std::exp (-1.0f / (0.0001f * sr));   // ~0.1 ms
    const float envRelease = std::exp (-1.0f / (0.100f * sr));   // ~100 ms
    const float gainAttack = std::exp (-1.0f / (0.0002f * sr));  // ~0.2 ms
    const float gainRelease = std::exp (-1.0f / (0.060f * sr));  // ~60 ms

    float blockLimiterGr = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        float sL = channelData0[i];
        float sR = channelData1 != nullptr ? channelData1[i] : sL;

        const float makeup = limiterDriveSmooth.getNextValue();
        sL *= makeup;
        sR *= makeup;

        const float peak = juce::jmax (std::abs (sL), std::abs (sR));
        if (peak > limiterEnvelope)
            limiterEnvelope = peak + envAttack * (limiterEnvelope - peak);
        else
            limiterEnvelope = peak + envRelease * (limiterEnvelope - peak);

        const float targetGain = limiterEnvelope > ceiling ? ceiling / limiterEnvelope : 1.0f;
        if (targetGain < limiterGain)
            limiterGain = targetGain + gainAttack * (limiterGain - targetGain);
        else
            limiterGain = targetGain + gainRelease * (limiterGain - targetGain);

        sL *= limiterGain;
        sR *= limiterGain;

        if (limiterGain < 1.0f)
            blockLimiterGr = juce::jmax (blockLimiterGr,
                                         juce::Decibels::gainToDecibels (1.0f / limiterGain));

        channelData0[i] = sL;
        if (channelData1 != nullptr)
            channelData1[i] = sR;
    }

    //--------------------------------------------------------------------------
    // 13. OUTPUT trim ((output-50)*0.36 dB = -18..+18 dB), smoothed ramp,
    //     then the final hard clamp at -1 dBFS (task spec: hard clamp;
    //     the limiter above holds the ceiling in normal use, this is the
    //     last-resort safety if the output trim is pushed hot).
    {
        const auto target = juce::Decibels::decibelsToGain ((outputKnob - 50.0f) * 0.36f);
        const auto start = outputGainSmooth.getCurrentValue();
        outputGainSmooth.setTargetValue (target);
        const auto end = outputGainSmooth.skip (numSamples);
        buffer.applyGainRamp (0, numSamples, start, end);
    }

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* data = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
            data[i] = juce::jlimit (-ceiling, ceiling, data[i]);

        outputLevel[ch].store (buffer.getMagnitude (ch, 0, numSamples),
                               std::memory_order_relaxed);
    }

    glueGrSmooth = blockGlueGr > glueGrSmooth ? blockGlueGr : glueGrSmooth * 0.9f;
    glueGrDb.store (glueGrSmooth, std::memory_order_relaxed);
    limiterGrSmooth = blockLimiterGr > limiterGrSmooth ? blockLimiterGr : limiterGrSmooth * 0.9f;
    limiterGrDb.store (limiterGrSmooth, std::memory_order_relaxed);
}

//==============================================================================
float CrownMeProcessor::getInputLevel (int channel) const noexcept
{
    return inputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

float CrownMeProcessor::getOutputLevel (int channel) const noexcept
{
    return outputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* CrownMeProcessor::createEditor()
{
    return new CrownMeEditor (*this);
}

void CrownMeProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
    {
        // Persist the crown (Element Run #30 pattern): a landed LEARN
        // pass restores status 2 on reload, so the crown stays
        // black-and-red and READY - LEARNED! FINISHED stays up.
        if (learnStatus.load (std::memory_order_relaxed) == 2)
        {
            auto* applied = new juce::XmlElement ("LearnApplied");
            applied->setAttribute ("value", 1);
            xml->addChildElement (applied);
        }
        // Persist the voice memory (Element Run #48 pattern).
        if (hasLearnedValues)
        {
            auto* memory = new juce::XmlElement ("LearnedValues");
            memory->setAttribute ("element", (double) learnedValues.element);
            memory->setAttribute ("clean", (double) learnedValues.clean);
            memory->setAttribute ("air", (double) learnedValues.air);
            memory->setAttribute ("limit", (double) learnedValues.limit);
            memory->setAttribute ("output", (double) learnedValues.output);
            memory->setAttribute ("pocket", (double) learnedValues.pocket);
            memory->setAttribute ("vocal", (double) learnedValues.vocal);
            xml->addChildElement (memory);
        }
        copyXmlToBinary (*xml, destData);
    }
}

void CrownMeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            if (auto* applied = xml->getChildByName ("LearnApplied"))
                if (applied->getIntAttribute ("value", 0) != 0)
                    learnStatus.store (2, std::memory_order_relaxed);
            if (auto* memory = xml->getChildByName ("LearnedValues"))
            {
                learnedValues.element = (float) memory->getDoubleAttribute ("element", 65.0);
                learnedValues.clean = (float) memory->getDoubleAttribute ("clean", 40.0);
                learnedValues.air = (float) memory->getDoubleAttribute ("air", 50.0);
                learnedValues.limit = (float) memory->getDoubleAttribute ("limit", 45.0);
                learnedValues.output = (float) memory->getDoubleAttribute ("output", 50.0);
                learnedValues.pocket = (float) memory->getDoubleAttribute ("pocket", 45.0);
                learnedValues.vocal = (float) memory->getDoubleAttribute ("vocal", 50.0);
                hasLearnedValues = true;
            }
        }
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CrownMeProcessor();
}
