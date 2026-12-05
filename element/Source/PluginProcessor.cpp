#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <array>
#include <atomic>
#include <cmath>

//==============================================================================
// Allocation-free coefficient updates (house pattern, harness-proven on
// the family chassis): JUCE's Coefficients do NOT store the raw factory
// array - assignImpl() normalises by a0 and DROPS a0, so the stored raw
// array for a biquad is the FIVE values { b0, b1, b2, a1, a2 } (all
// divided by a0). The ArrayCoefficients factories return the SIX
// unnormalised values { b0, b1, b2, a0, a1, a2 }. Copying all six
// straight in shifts a0 into the a1 slot and a1 into the a2 slot: every
// stage gets garbage feedback coefficients, blows up to NaN within a
// block or two, and the plugin outputs pure NaN - which hosts render
// as SILENCE, and which downstream plugins can latch onto. That was
// the family's worst bug; it must never come back. This function
// performs exactly assignImpl()'s normalisation, by hand, into the
// existing object - the same numbers JUCE would store, still zero
// allocation, never a raw unnormalised write.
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
// Live spectrum: an 8-band IIR analysis bank (bandpass filters at the
// editor's band centres) run over a copy of the input. Per-block band
// RMS is converted to a dBFS-ish level, smoothed fast-attack /
// slow-release, and published for the editor. Analysis only - no
// latency, no audio change, per instance (no shared state).
void ElementProcessor::feedSpectrum (const juce::AudioBuffer<float>& buffer,
                                     int numChannels, int numSamples)
{
    if (numSamples <= 0 || numSamples > scratchBuffer.getNumSamples())
        return;

    for (int b = 0; b < 8; ++b)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            scratchBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

        juce::dsp::AudioBlock<float> analysisBlock (scratchBuffer);
        auto subBlock = analysisBlock.getSubBlock (0, (size_t) numSamples)
                            .getSubsetChannelBlock (0, (size_t) numChannels);
        juce::dsp::ProcessContextReplacing<float> ctx (subBlock);
        spectrumFilters[b].process (ctx);

        double sum = 0.0;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* data = scratchBuffer.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
                sum += (double) data[i] * (double) data[i];
        }
        const double ms = sum / (double) (numSamples * numChannels);
        // Sanitise BEFORE the jlimit: jlimit passes NaN straight
        // through (every comparison is false), and one NaN would
        // poison spectrumSmooth forever - the editor would then
        // stroke NaN trace points, which renderers draw as wild
        // lines that never decay (the "lines everywhere, even at
        // pause" failure). A non-finite band reads as silence.
        float db = (float) (10.0 * std::log10 (ms + 1.0e-12)) + 10.0f;
        if (! std::isfinite (db))
            db = -70.0f;
        db = juce::jlimit (-70.0f, 0.0f, db);

        const float prev = spectrumSmooth[b];
        const float coeff = db > prev ? 0.65f : 0.08f;
        spectrumSmooth[b] = prev + coeff * (db - prev);
        spectrumBandDb[b].store (spectrumSmooth[b], std::memory_order_relaxed);
    }
}

// Editor bridge: band level in dBFS, -70..0, for this instance.
float ElementProcessor::getSpectrumBandDb (int band) const noexcept
{
    if (band < 0 || band >= 8) return -70.0f;
    return spectrumBandDb[band].load (std::memory_order_relaxed);
}

//==============================================================================
ElementProcessor::ElementProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    elementParam = apvts.getRawParameterValue ("element");
    lowParam = apvts.getRawParameterValue ("low");
    midParam = apvts.getRawParameterValue ("mid");
    highParam = apvts.getRawParameterValue ("high");
    presetParam = apvts.getRawParameterValue ("preset");
    learnParam = apvts.getRawParameterValue ("learn");
    bypassParam = apvts.getRawParameterValue ("bypass");
}

juce::AudioProcessorValueTreeState::ParameterLayout
ElementProcessor::createParameterLayout()
{
    using Range = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // All knobs are 0..100 points, matching the blueprint's gold-number
    // readouts; each stage's mapping is documented in processBlock.
    auto knob = [&params] (const char* id, const char* name, float def)
    {
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), name,
            Range (0.0f, 100.0f, 0.1f), def,
            juce::AudioParameterFloatAttributes().withLabel ("%")));
    };

    knob ("element", "Element", 50.0f);
    knob ("low", "Low", 50.0f);
    knob ("mid", "Mid", 50.0f);
    knob ("high", "High", 50.0f);

    // Element's OWN preset set (his order 2026-12-03: outer-space
    // names, GUTTA in front, NOT the Magic Mic family names -
    // ELEMENT-BLUEPRINT S6). Exact names, exact order, in the
    // GOLDEN ELEMENT box at the bottom.
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("preset", 1), "Preset",
        juce::StringArray { "GUTTA Big Bang", "GUTTA Supernova",
                            "GUTTA Zero Gravity", "GUTTA Meteor",
                            "GUTTA Orbit" }, 0));

    // A-B compare: A = mine (the user's current sound), B = pro (the
    // learned / preset sound). Default A.
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("ab", 1), "A-B",
        juce::StringArray { "A (Mine)", "B (Pro)" }, 0));

    // Learn (the UFO saucer): press it, play the programme, it sets itself.
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("learn", 1), "Learn", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false));

    return { params.begin(), params.end() };
}

//==============================================================================
// GUTTA family presets. Distinct ELEMENT / LOW / MID / HIGH snapshots;
// the preset choice and the knob values are plain APVTS state, so a
// preset survives reload. LEARN still works afterwards: a later
// finalizeLearn writes its learned values over the preset.
void ElementProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, 4, index);
    cancelLearnGlide();

    auto setParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };

    // Order: element, low, mid, high.
    if (index == 1)       // GUTTA Supernova - heavy low, hard push
    {
        setParam ("element", 70.0f); setParam ("low", 65.0f);
        setParam ("mid", 45.0f);     setParam ("high", 60.0f);
    }
    else if (index == 2)  // GUTTA Zero Gravity - smooth, gentle, slick
    {
        setParam ("element", 40.0f); setParam ("low", 50.0f);
        setParam ("mid", 55.0f);     setParam ("high", 45.0f);
    }
    else if (index == 3)  // GUTTA Meteor - bold, loud, front-and-centre
    {
        setParam ("element", 75.0f); setParam ("low", 60.0f);
        setParam ("mid", 55.0f);     setParam ("high", 65.0f);
    }
    else if (index == 4)  // GUTTA Orbit - present, confident
    {
        setParam ("element", 55.0f); setParam ("low", 52.0f);
        setParam ("mid", 52.0f);     setParam ("high", 58.0f);
    }
    else                  // GUTTA Big Bang (default, all-round)
    {
        setParam ("element", 50.0f); setParam ("low", 55.0f);
        setParam ("mid", 50.0f);     setParam ("high", 55.0f);
    }
}

//==============================================================================
// A-B compare (house pattern). B is the pro sound, A is the user's own
// sound. Switching to B snapshots ALL current knob values first, so
// switching back to A restores them exactly - neither set is ever lost
// while switching in-session. The snapshot itself is runtime-only; the
// stored LEARN values DO persist, so B still recalls the learned sound
// after a reload.
void ElementProcessor::applyAB (int index)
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

    if (index == 1)   // B (Pro): the learned / preset pro sound
    {
        // Snapshot the user's sound as the A side - UNLESS the knobs
        // are already sitting exactly on the learned values (the
        // flow from Gutta's LUNA test, 2026-12-03: LEARN lands, he
        // touches nothing, he presses B). Snapshotting then would
        // make A identical to B and COMPARE would switch between
        // two copies of the same sound - "A-B doesn't work". In
        // that case the A side stays the snapshot updateLearn took
        // at the LEARN rising edge: his sound BEFORE the pass.
        const bool onLearned = hasLearnedValues
            && std::abs (getParam ("element") - learnedValues.element) < 0.11f
            && std::abs (getParam ("low")     - learnedValues.low)     < 0.11f
            && std::abs (getParam ("mid")     - learnedValues.mid)     < 0.11f
            && std::abs (getParam ("high")    - learnedValues.high)    < 0.11f;
        if (! onLearned || ! abSnapshot.valid)
        {
            abSnapshot.element = getParam ("element");
            abSnapshot.low = getParam ("low");
            abSnapshot.mid = getParam ("mid");
            abSnapshot.high = getParam ("high");
            abSnapshot.valid = true;
        }

        if (learnStatus.load (std::memory_order_relaxed) == 2 && hasLearnedValues)
        {
            setParam ("element", learnedValues.element);
            setParam ("low", learnedValues.low);
            setParam ("mid", learnedValues.mid);
            setParam ("high", learnedValues.high);
        }
        else
        {
            // No LEARN pass on record: B is the current preset's values.
            applyPreset ((int) std::round (getParam ("preset")));
        }
    }
    else              // A (Mine): the user's own settings, restored exactly
    {
        if (! abSnapshot.valid)
            return; // No snapshot taken this session: leave knobs as-is.
                    // (reconcileABOnOpen seeds one at editor open, so a
                    // restored session can no longer reach this branch
                    // with an invalid snapshot through the editor.)
        setParam ("element", abSnapshot.element);
        setParam ("low", abSnapshot.low);
        setParam ("mid", abSnapshot.mid);
        setParam ("high", abSnapshot.high);
    }
}

//==============================================================================
// Round-2 fix: seed-and-reconcile on editor open (see the header
// note). Seeding copies the CURRENT knob values into the A snapshot;
// if B is the selected side, applyAB (1) then makes B true - it
// keeps the seeded snapshot (its own snapshot logic writes the same
// current values, or preserves the seed when the knobs already sit
// on the learned values) and moves the knobs onto the learned /
// preset sound. From then on A and B are two real, different sounds
// and the first click on either side switches audibly.
void ElementProcessor::reconcileABOnOpen()
{
    if (abSnapshot.valid)
        return;

    auto getParam = [this] (const char* id)
    {
        if (auto* p = apvts.getRawParameterValue (id))
            return p->load (std::memory_order_relaxed);
        return 0.0f;
    };

    abSnapshot.element = getParam ("element");
    abSnapshot.low = getParam ("low");
    abSnapshot.mid = getParam ("mid");
    abSnapshot.high = getParam ("high");
    abSnapshot.valid = true;

    if ((int) std::round (getParam ("ab")) == 1)
        applyAB (1);
}

//==============================================================================
// 3-band EQ. Each band's gain = its ELEMENT character lift (what the
// big knob does to that band at full turn) + its trim:
//   LOW:  +3.0 dB * e lift, trim (low-50)  * 0.14 dB - low warmth
//   MID:  +1.5 dB * e lift, trim (mid-50)  * 0.14 dB - mid focus
//   HIGH: +2.5 dB * e lift, trim (high-50) * 0.14 dB - high sparkle
// At ELEMENT = 0 with trims centred every gain is exactly 0 dB - and
// processBlock skips the wet chain entirely in that state, so the dry
// signal is bit-identical.
void ElementProcessor::updateBandEq (float elementPoints, float lowPoints,
                                     float midPoints, float highPoints)
{
    const float e = elementPoints / 100.0f;

    setFilterCoeffs (*lowShelfFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (
            currentSampleRate, 150.0, 0.7,
            juce::Decibels::decibelsToGain (3.0f * e + (lowPoints - 50.0f) * 0.14f)));

    setFilterCoeffs (*midPeakFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 1000.0, 0.9,
            juce::Decibels::decibelsToGain (1.5f * e + (midPoints - 50.0f) * 0.14f)));

    setFilterCoeffs (*highShelfFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 8000.0, 0.7,
            juce::Decibels::decibelsToGain (2.5f * e + (highPoints - 50.0f) * 0.14f)));
}

//==============================================================================
// Learn (house chassis machinery, Element bands).
//
// While armed, every block of the input is integrated into a whole-pass
// measurement: average loudness (energy average over signal blocks -
// silence below -60 dBFS RMS is skipped entirely, so gaps do not drag
// the number; the -0.691 LU offset is the family's documented
// approximation) and the long-term low / mid / high balance from the
// analysis bank.
//
// The pass ends on its own: 3.0 s of signal auto-finishes it while the
// programme keeps playing, the host transport stopping finishes it,
// 3 s of silence after signal finishes it, and 10 s of dead air with
// nothing heard reports TOO SHORT - LEARN can never hang forever.
void ElementProcessor::resetLearnAccumulators()
{
    for (auto& sum : learnBandSum)
        sum = 0.0;
    learnOverallSum = 0.0;
    learnSignalSamples = 0.0;
    learnElapsedSeconds.store (0.0f, std::memory_order_relaxed);
}

void ElementProcessor::updateLearn (double overallBlockMs,
                                    const double bandBlockMs[3], int numSamples)
{
    const bool armedParam = learnParam->load (std::memory_order_relaxed) > 0.5f;

    // Transport state. Defaults to "playing" when the host offers no
    // playhead (e.g. the standalone app), so Learn never self-stops there.
    bool playing = true;
    if (auto* ph = getPlayHead())
        if (auto position = ph->getPosition())
            playing = position->getIsPlaying();

    // Rising edge of the toggle: start a fresh pass. The previous result
    // (already sitting in the knobs) stays applied while the new pass
    // measures the input, so it never contaminates what is being learned.
    if (armedParam && ! learnPrevParam)
    {
        // The user's sound BEFORE this pass becomes the A side of
        // COMPARE (see applyAB): after the pass lands, A must recall
        // what he had, B what LEARN set - even if he never touches
        // a knob in between.
        abSnapshot.element = elementParam->load (std::memory_order_relaxed);
        abSnapshot.low = lowParam->load (std::memory_order_relaxed);
        abSnapshot.mid = midParam->load (std::memory_order_relaxed);
        abSnapshot.high = highParam->load (std::memory_order_relaxed);
        abSnapshot.valid = true;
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
            // Saucer pressed again: finish, or discard a too-short pass.
            finalizeLearn (elapsed >= 3.0);
            learnArmed = false;
        }
        else if (learnWasPlaying && ! playing && elapsed >= 3.0)
        {
            // Transport stopped after a real pass: finish on its own.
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

            // Auto-finish while the transport is still playing: 3.0 s of
            // signal is a complete pass.
            if (learnSignalSamples / currentSampleRate >= 3.0)
            {
                finalizeLearn (true);
                learnArmed = false;
                learnAutoFinalized.store (true, std::memory_order_relaxed);
            }
        }
        else
        {
            // Silence fallback: some hosts keep processing after the
            // transport stops without ever reporting "not playing".
            learnSilenceSeconds += (double) numSamples / currentSampleRate;

            if (learnSilenceSeconds >= 3.0 && learnSignalSamples > 0.0)
            {
                finalizeLearn (true);
                learnArmed = false;
                learnAutoFinalized.store (true, std::memory_order_relaxed);
            }

            // Armed but nothing ever played: 10 s no-signal timeout.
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

void ElementProcessor::turnLearnToggleOff()
{
    if (auto* learnParameter = apvts.getParameter ("learn"))
        if (learnParameter->getValue() > 0.5f)
            learnParameter->setValueNotifyingHost (0.0f);
}

void ElementProcessor::startLearnGlide (const char* id, float to01)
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

void ElementProcessor::stepLearnGlide()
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
        // User grabbed the knob mid-glide: their move wins, stop gliding it.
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

void ElementProcessor::cancelLearnGlide()
{
    learnGlideCount = 0;
    learnGlideStepsLeft = 0;
}

void ElementProcessor::finalizeLearn (bool applyResults)
{
    if (! applyResults || learnSignalSamples <= 0.0)
    {
        // Too short, or nothing above the gate: keep the current knobs
        // and just report that this pass did not land.
        learnStatus.store (3, std::memory_order_relaxed);
        turnLearnToggleOff();
        return;
    }

    const double overallAvg = learnOverallSum / learnSignalSamples;
    const float measured = (float) (10.0 * std::log10 (juce::jmax (overallAvg, 1.0e-12)) - 0.691);
    learnMeasuredLufs.store (measured, std::memory_order_relaxed);

    // Band balance relative to the overall level (dB).
    auto relDb = [this, overallAvg] (int b)
    {
        const double bandAvg = learnBandSum[b] / learnSignalSamples;
        return (float) (10.0 * std::log10 (juce::jmax (bandAvg, 1.0e-12))
                      - 10.0 * std::log10 (juce::jmax (overallAvg, 1.0e-12)));
    };
    const float lowRel = relDb (0);    // ~120 Hz
    const float midRel = relDb (1);    // ~800 Hz
    const float highRel = relDb (2);   // ~6 kHz

    auto cur = [this] (const char* id)
    {
        return apvts.getRawParameterValue (id)->load (std::memory_order_relaxed);
    };
    // Every LEARN move is capped at +/-20 points from the current knob
    // (blueprint loudness/knob caps) before it lands.
    auto cap20 = [] (float current, float target)
    {
        return juce::jlimit (0.0f, 100.0f,
            juce::jlimit (current - 20.0f, current + 20.0f, target));
    };

    // ELEMENT follows the loudness gap: a quiet programme gets more of
    // the chain (2 points per dB short of the -14 target), a loud one
    // eases off. The absolute landing zone is 15..90.
    const float newElement = cap20 (cur ("element"),
        juce::jlimit (15.0f, 90.0f,
            cur ("element") + (learnTargetLufs - measured) * 2.0f));

    // Band trims nudge each band toward the house balance for a
    // finished master: low -11 dB rel, mid -13 dB rel, high -17 dB rel.
    const float newLow = cap20 (cur ("low"),
        cur ("low") + juce::jlimit (-20.0f, 20.0f, (-11.0f - lowRel) * 2.0f));
    const float newMid = cap20 (cur ("mid"),
        cur ("mid") + juce::jlimit (-20.0f, 20.0f, (-13.0f - midRel) * 2.0f));
    const float newHigh = cap20 (cur ("high"),
        cur ("high") + juce::jlimit (-20.0f, 20.0f, (-17.0f - highRel) * 2.0f));

    // Store the signature (persisted by getStateInformation), so the
    // A-B B-side recalls the learned sound even after a reload.
    learnedValues.element = newElement;
    learnedValues.low = newLow;
    learnedValues.mid = newMid;
    learnedValues.high = newHigh;
    learnedValues.passes += 1;
    hasLearnedValues = true;

    // Glide the knobs to the learned values - the numbers count to the
    // new values in front of the user.
    auto glideParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            startLearnGlide (id, p->convertTo0to1 (value));
    };
    glideParam ("element", newElement);
    glideParam ("low", newLow);
    glideParam ("mid", newMid);
    glideParam ("high", newHigh);

    learnGlideStepsLeft = kLearnGlideSteps;
    learnStatus.store (2, std::memory_order_relaxed);
    turnLearnToggleOff();
}

//==============================================================================
void ElementProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    cancelLearnGlide();

    // This chain reports ZERO latency, honestly: every stage is IIR or
    // per-sample (no lookahead, no FFT in the audio path - the spectrum
    // and LEARN analysis run on copies and never delay the signal).
    // Reporting anything else would pull the mix out of time in the
    // host (blueprint: report the TRUE latency).
    setLatencySamples (0);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels = static_cast<juce::uint32> (getTotalNumOutputChannels());

    for (auto* chain : { &lowShelfFilter, &midPeakFilter, &highShelfFilter,
                         &splitLowLP, &splitRestHP, &splitHighHP, &exciterHP })
    {
        chain->prepare (spec);
        chain->reset();
    }

    // Crossover + exciter taps: fixed at prepare, set by object
    // assignment (JUCE's own normalising path - never raw writes).
    *splitLowLP.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass (
        sampleRate, 250.0, 0.7071);
    *splitRestHP.state = *juce::dsp::IIR::Coefficients<float>::makeHighPass (
        sampleRate, 250.0, 0.7071);
    *splitHighHP.state = *juce::dsp::IIR::Coefficients<float>::makeHighPass (
        sampleRate, 2500.0, 0.7071);
    *exciterHP.state = *juce::dsp::IIR::Coefficients<float>::makeHighPass (
        sampleRate, 6000.0, 0.7071);

    // Learn analysis bank: bandpass splits for low (~120 Hz),
    // mid (~800 Hz), high (~6 kHz), run over an input copy.
    *learnFilters[0].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 120.0, 0.6);
    *learnFilters[1].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 800.0, 0.5);
    *learnFilters[2].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 6000.0, 0.5);

    for (auto& chain : learnFilters)
    {
        chain.prepare (spec);
        chain.reset();
    }

    // Spectrum analysis bank: 8 bandpass filters at the editor's band
    // centres.
    static constexpr float bandCentreHz[8] = { 65.0f, 135.0f, 265.0f, 525.0f,
                                               1050.0f, 2100.0f, 4200.0f, 12000.0f };
    for (int b = 0; b < 8; ++b)
    {
        // Clamp the centre under Nyquist: at a 22.05 kHz session the
        // 12 kHz band is above Nyquist and makeBandPass returns
        // coefficients that blow the band to NaN (proven in the
        // harness nanprobe, route 3).
        *spectrumFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, juce::jmin (bandCentreHz[b], (float) (sampleRate * 0.45)), 1.0);
        spectrumFilters[b].prepare (spec);
        spectrumFilters[b].reset();
        spectrumSmooth[b] = -70.0f;
        spectrumBandDb[b].store (-70.0f, std::memory_order_relaxed);
    }

    // Scratch buffers sized generously (8192 samples), not exactly to
    // the prepare block size (house lesson: a host can hand a bigger
    // block when the chain changes). Band processing chunks through
    // these, so any block size is covered.
    const int numCh = getTotalNumOutputChannels();
    scratchBuffer.setSize (numCh, scratchSize);
    scratchBuffer.clear();
    bandLowBuffer.setSize (numCh, scratchSize);
    bandLowBuffer.clear();
    bandRestBuffer.setSize (numCh, scratchSize);
    bandRestBuffer.clear();
    bandMidBuffer.setSize (numCh, scratchSize);
    bandMidBuffer.clear();
    bandHighBuffer.setSize (numCh, scratchSize);
    bandHighBuffer.clear();
    exciterBuffer.setSize (numCh, scratchSize);
    exciterBuffer.clear();

    for (int b = 0; b < 3; ++b)
    {
        bandEnv[b] = 0.0f;
        bandGain[b] = 1.0f;
    }
    gainReductionDb.store (0.0f, std::memory_order_relaxed);

    limiterEnvelope = 0.0f;
    limiterGain = 1.0f;

    // Park the adaptive loudness gain at unity with its follower on target.
    loudGainSmooth.reset (sampleRate, 0.10);
    loudGainSmooth.setCurrentAndTargetValue (1.0f);
    loudLevelDb = loudTargetDb;

    // Force coefficient updates on the first block.
    lastElement = -999.0f;
    lastLow = -999.0f;
    lastMid = -999.0f;
    lastHigh = -999.0f;

    wasBypassed = false;

    // Any pass in progress is dropped; a landed result lives in the
    // parameter values themselves, so nothing else needs restoring.
    // LEARN survives re-prepare: learnedValues is a member and is NOT
    // reset here.
    resetLearnAccumulators();
    learnArmed = false;
    learnPrevParam = learnParam->load (std::memory_order_relaxed) > 0.5f;
    learnWasPlaying = true;
    if (learnStatus.load (std::memory_order_relaxed) == 1)
        learnStatus.store (0, std::memory_order_relaxed);

    prepared = true;
}

void ElementProcessor::releaseResources() {}

bool ElementProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Stereo bus only, by design - same proven layout as the family.
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================
void ElementProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                     juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const auto numChannels = juce::jmin (2, buffer.getNumChannels());
    const auto numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    // Never process before prepareToPlay: the scratch/band buffers
    // are sized there, and processing on empty buffers segfaults
    // (proven in the harness nanprobe, route 1 - a host flush or
    // scan call before prepare must be a safe no-op).
    if (! prepared)
        return;

    stepLearnGlide();

    const float elementPoints = elementParam->load (std::memory_order_relaxed);
    const float lowPoints = lowParam->load (std::memory_order_relaxed);
    const float midPoints = midParam->load (std::memory_order_relaxed);
    const float highPoints = highParam->load (std::memory_order_relaxed);
    const bool bypassed = bypassParam->load (std::memory_order_relaxed) > 0.5f;

    // The wet chain only runs when it can change the sound: ELEMENT
    // above zero, or a band trim off centre, and not bypassed. In
    // every other state the output is the input BIT FOR BIT (the house
    // dry standard) - no filter arithmetic, no limiter, nothing that
    // can round a sample.
    const bool wetActive = ! bypassed
        && (elementPoints > 0.01f
            || std::abs (lowPoints - 50.0f) > 0.01f
            || std::abs (midPoints - 50.0f) > 0.01f
            || std::abs (highPoints - 50.0f) > 0.01f);

    if (bypassed && ! wasBypassed)
    {
        // Flush the wet state once, on bypass entry (house pattern), so
        // the chain comes back clean.
        for (int b = 0; b < 3; ++b)
        {
            bandEnv[b] = 0.0f;
            bandGain[b] = 1.0f;
        }
        limiterEnvelope = 0.0f;
        limiterGain = 1.0f;
        loudLevelDb = loudTargetDb;
        loudGainSmooth.setCurrentAndTargetValue (1.0f);
        gainReductionDb.store (0.0f, std::memory_order_relaxed);
        wasBypassed = true;
    }
    if (! bypassed)
        wasBypassed = false;

    // Input meters + analysis always run on the raw input (also while
    // bypassed / dry, so LEARN and the spectrum never go blind).
    for (int ch = 0; ch < numChannels; ++ch)
        inputLevel[ch].store (buffer.getMagnitude (ch, 0, numSamples),
                              std::memory_order_relaxed);

    feedSpectrum (buffer, numChannels, numSamples);

    // Learn analysis: run the 3-band bank over a copy of the input (the
    // chain has not touched it yet, so the measurement is never
    // contaminated by the processing - or by a previous learn).
    if (numSamples <= scratchBuffer.getNumSamples())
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
                scratchBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

            juce::dsp::AudioBlock<float> analysisBlock (scratchBuffer);
            auto subBlock = analysisBlock.getSubBlock (0, (size_t) numSamples)
                                .getSubsetChannelBlock (0, (size_t) numChannels);
            juce::dsp::ProcessContextReplacing<float> ctx (subBlock);
            learnFilters[b].process (ctx);

            bandBlock[b] = meanSquareOf (scratchBuffer);
        }

        updateLearn (overallBlock, bandBlock, numSamples);
    }

    if (! wetActive)
    {
        // True dry: output meters mirror the input, nothing else moves.
        for (int ch = 0; ch < numChannels; ++ch)
            outputLevel[ch].store (buffer.getMagnitude (ch, 0, numSamples),
                                   std::memory_order_relaxed);
        return;
    }

    const float e = elementPoints / 100.0f;
    const float sr = (float) currentSampleRate;

    juce::dsp::AudioBlock<float> block (buffer);
    juce::dsp::ProcessContextReplacing<float> context (block);

    //--------------------------------------------------------------------------
    // 1. 3-band EQ (LOW warmth / MID focus / HIGH sparkle). Coefficients
    //    update only when a knob actually moved.
    if (std::abs (elementPoints - lastElement) > 0.01f
        || std::abs (lowPoints - lastLow) > 0.01f
        || std::abs (midPoints - lastMid) > 0.01f
        || std::abs (highPoints - lastHigh) > 0.01f)
    {
        updateBandEq (elementPoints, lowPoints, midPoints, highPoints);
        lastElement = elementPoints;
        lastLow = lowPoints;
        lastMid = midPoints;
        lastHigh = highPoints;
    }
    lowShelfFilter.process (context);
    midPeakFilter.process (context);
    highShelfFilter.process (context);

    //--------------------------------------------------------------------------
    // 2-5. Multiband compression -> saturation/exciter -> width ->
    //      adaptive loudness, processed in chunks through the prepared
    //      scratch buffers - no allocation, any block size.
    {
        // Compressor constants for this block (ratio/depth from ELEMENT).
        const float ratio = 1.0f + 3.0f * e;                 // up to 4:1
        const float slope = ratio > 1.0f ? (1.0f - 1.0f / ratio) : 0.0f;
        const float thresholdDb = -24.0f;
        const float maxGrDb = 12.0f * e;
        const float envAttack = std::exp (-1.0f / (0.005f * sr));   // 5 ms
        const float envRelease = std::exp (-1.0f / (0.120f * sr));  // 120 ms
        const float gainSmooth = std::exp (-1.0f / (0.010f * sr));  // 10 ms

        // Saturation: tanh blend, identity at ELEMENT = 0.
        const float satK = 0.5f * e;
        const float satDrive = 1.0f + 3.0f * satK;
        // Exciter: tanh'd high-band added back, scaled by ELEMENT.
        const float exciterAmt = 0.25f * e;
        // Width: side gain 1.0 .. 1.9 with ELEMENT.
        const float sideGain = 1.0f + 0.9f * e;

        float blockMaxGrDb = 0.0f;

        for (int chunkStart = 0; chunkStart < numSamples; chunkStart += scratchSize)
        {
            const int chunkLen = juce::jmin (scratchSize, numSamples - chunkStart);

            // --- Band split -------------------------------------------------
            // low = LP250(x); rest = x - low; high = HP2500(rest);
            // mid = rest - high. (Complementary splits: the three bands
            // sum back to x when every band gain is unity.)
            for (int ch = 0; ch < numChannels; ++ch)
            {
                bandLowBuffer.copyFrom (ch, 0, buffer, ch, chunkStart, chunkLen);
                bandRestBuffer.copyFrom (ch, 0, buffer, ch, chunkStart, chunkLen);
            }
            {
                juce::dsp::AudioBlock<float> b (bandLowBuffer);
                auto sub = b.getSubBlock (0, (size_t) chunkLen)
                             .getSubsetChannelBlock (0, (size_t) numChannels);
                juce::dsp::ProcessContextReplacing<float> ctx (sub);
                splitLowLP.process (ctx);
            }
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* rest = bandRestBuffer.getWritePointer (ch);
                const auto* low = bandLowBuffer.getReadPointer (ch);
                for (int i = 0; i < chunkLen; ++i)
                    rest[i] -= low[i];
                bandHighBuffer.copyFrom (ch, 0, bandRestBuffer, ch, 0, chunkLen);
            }
            {
                juce::dsp::AudioBlock<float> b (bandHighBuffer);
                auto sub = b.getSubBlock (0, (size_t) chunkLen)
                             .getSubsetChannelBlock (0, (size_t) numChannels);
                juce::dsp::ProcessContextReplacing<float> ctx (sub);
                splitHighHP.process (ctx);
            }
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* mid = bandMidBuffer.getWritePointer (ch);
                const auto* rest = bandRestBuffer.getReadPointer (ch);
                const auto* high = bandHighBuffer.getReadPointer (ch);
                for (int i = 0; i < chunkLen; ++i)
                    mid[i] = rest[i] - high[i];
            }

            // Exciter tap: highpassed copy of the EQ'd (pre-comp) signal.
            if (exciterAmt > 0.001f)
            {
                for (int ch = 0; ch < numChannels; ++ch)
                    exciterBuffer.copyFrom (ch, 0, buffer, ch, chunkStart, chunkLen);
                juce::dsp::AudioBlock<float> b (exciterBuffer);
                auto sub = b.getSubBlock (0, (size_t) chunkLen)
                             .getSubsetChannelBlock (0, (size_t) numChannels);
                juce::dsp::ProcessContextReplacing<float> ctx (sub);
                exciterHP.process (ctx);
            }

            // --- Per-sample: compress each band, sum, saturate, widen -------
            auto* out0 = buffer.getWritePointer (0);
            auto* out1 = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;
            float* bandData[3][2] = {
                { bandLowBuffer.getWritePointer (0),
                  numChannels > 1 ? bandLowBuffer.getWritePointer (1) : nullptr },
                { bandMidBuffer.getWritePointer (0),
                  numChannels > 1 ? bandMidBuffer.getWritePointer (1) : nullptr },
                { bandHighBuffer.getWritePointer (0),
                  numChannels > 1 ? bandHighBuffer.getWritePointer (1) : nullptr }
            };
            const auto* exc0 = exciterBuffer.getReadPointer (0);
            const auto* exc1 = numChannels > 1 ? exciterBuffer.getReadPointer (1) : nullptr;

            for (int i = 0; i < chunkLen; ++i)
            {
                float acc0 = 0.0f, acc1 = 0.0f;

                for (int band = 0; band < 3; ++band)
                {
                    float s0 = bandData[band][0][i];
                    float s1 = bandData[band][1] != nullptr ? bandData[band][1][i] : s0;
                    if (! std::isfinite (s0)) s0 = 0.0f;
                    if (! std::isfinite (s1)) s1 = 0.0f;

                    // Linked envelope follower on the band's peak.
                    const float peak = juce::jmax (std::abs (s0), std::abs (s1));
                    float& env = bandEnv[band];
                    if (peak > env)
                        env = peak + envAttack * (env - peak);
                    else
                        env = peak + envRelease * (env - peak);

                    // Gain reduction from the envelope.
                    const float envDb = juce::Decibels::gainToDecibels (env, -100.0f);
                    float grDb = 0.0f;
                    if (envDb > thresholdDb && maxGrDb > 0.0f)
                        grDb = juce::jmin ((envDb - thresholdDb) * slope, maxGrDb);
                    if (grDb > blockMaxGrDb)
                        blockMaxGrDb = grDb;

                    const float targetGain = juce::Decibels::decibelsToGain (-grDb);
                    float& g = bandGain[band];
                    g = targetGain + gainSmooth * (g - targetGain);

                    acc0 += s0 * g;
                    acc1 += s1 * g;
                }

                // Saturation (tanh blend; exactly the input at k = 0).
                if (satK > 0.001f)
                {
                    acc0 = acc0 + satK * (std::tanh (satDrive * acc0) / satDrive - acc0);
                    acc1 = acc1 + satK * (std::tanh (satDrive * acc1) / satDrive - acc1);
                }

                // Exciter: harmonics from the high tap.
                if (exciterAmt > 0.001f)
                {
                    acc0 += exciterAmt * std::tanh (2.0f * exc0[i]);
                    acc1 += exciterAmt * std::tanh (2.0f * (exc1 != nullptr ? exc1[i] : exc0[i]));
                }

                // Stereo width (M/S side gain; mono-safe).
                if (out1 != nullptr && sideGain != 1.0f)
                {
                    const float midS = 0.5f * (acc0 + acc1);
                    const float sideS = 0.5f * (acc0 - acc1) * sideGain;
                    acc0 = midS + sideS;
                    acc1 = midS - sideS;
                }

                out0[chunkStart + i] = acc0;
                if (out1 != nullptr)
                    out1[chunkStart + i] = acc1;
            }
        }

        gainReductionDb.store (blockMaxGrDb, std::memory_order_relaxed);
    }

    //--------------------------------------------------------------------------
    // 6. Adaptive loudness: slow envelope follower toward the -14 LUFS
    //    house target, correction clamped +/-4 dB and scaled by ELEMENT
    //    (blueprint loudness caps), smoothed so it can never pump.
    //    Silence below -60 dBFS never moves the follower.
    {
        float loudTargetGain = 1.0f;

        if (e > 0.005f)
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
                const float blockSeconds = (float) numSamples / sr;
                const float attackCoef = 1.0f - std::exp (-blockSeconds / 0.300f);
                const float releaseCoef = 1.0f - std::exp (-blockSeconds / 0.800f);
                const float coef = rmsDb > loudLevelDb ? attackCoef : releaseCoef;
                loudLevelDb += coef * (rmsDb - loudLevelDb);
            }

            const float correctionDb = juce::jlimit (-4.0f, 4.0f,
                loudTargetDb - loudLevelDb) * e;
            loudTargetGain = juce::Decibels::decibelsToGain (correctionDb);
        }

        const float loudStart = loudGainSmooth.getCurrentValue();
        loudGainSmooth.setTargetValue (loudTargetGain);
        const float loudEnd = loudGainSmooth.skip (numSamples);
        if (loudStart != 1.0f || loudEnd != 1.0f)
            buffer.applyGainRamp (0, numSamples, loudStart, loudEnd);
    }

    //--------------------------------------------------------------------------
    // 7. Limiter (house per-sample envelope limiter, ceiling -1.0 dBFS),
    //    then the final hard clamp at -1 dBFS so the ceiling holds
    //    sample-exact no matter what the earlier stages did.
    {
        const float ceiling = juce::Decibels::decibelsToGain (ceilingDb);

        // NaN firewall (house lesson): if any upstream state ever goes
        // non-finite, reset the limiter instead of latching NaN forever,
        // and never let a non-finite sample reach the host - hosts
        // render NaN as silence, which is how a single bad stage used
        // to kill a whole chain.
        if (! std::isfinite (limiterEnvelope) || ! std::isfinite (limiterGain))
        {
            limiterEnvelope = 0.0f;
            limiterGain = 1.0f;
        }
        const float envAttack = std::exp (-1.0f / (0.0001f * sr));   // ~0.1 ms
        const float envRelease = std::exp (-1.0f / (0.100f * sr));   // ~100 ms
        const float gainAttack = std::exp (-1.0f / (0.0002f * sr));  // ~0.2 ms
        const float gainRelease = std::exp (-1.0f / (0.060f * sr));  // ~60 ms

        auto* channelData0 = buffer.getWritePointer (0);
        auto* channelData1 = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

        for (int i = 0; i < numSamples; ++i)
        {
            float wL = channelData0[i];
            float wR = channelData1 != nullptr ? channelData1[i] : wL;

            // Sanitize BEFORE the envelope: a non-finite sample that
            // reaches the peak computation poisons limiterEnvelope with
            // NaN for the rest of the block (every comparison against
            // NaN is false, so the limiter disengages until the next
            // block's firewall reset). Zeroing here means the envelope
            // can never be poisoned at all.
            if (! std::isfinite (wL)) wL = 0.0f;
            if (! std::isfinite (wR)) wR = 0.0f;

            const float peak = juce::jmax (std::abs (wL), std::abs (wR));
            if (peak > limiterEnvelope)
                limiterEnvelope = peak + envAttack * (limiterEnvelope - peak);
            else
                limiterEnvelope = peak + envRelease * (limiterEnvelope - peak);

            const float targetGain = limiterEnvelope > ceiling ? ceiling / limiterEnvelope : 1.0f;
            if (targetGain < limiterGain)
                limiterGain = targetGain + gainAttack * (limiterGain - targetGain);
            else
                limiterGain = targetGain + gainRelease * (limiterGain - targetGain);

            wL = juce::jlimit (-ceiling, ceiling, wL * limiterGain);
            wR = juce::jlimit (-ceiling, ceiling, wR * limiterGain);

            channelData0[i] = wL;
            if (channelData1 != nullptr)
                channelData1[i] = wR;
        }
    }

    for (int ch = 0; ch < numChannels; ++ch)
        outputLevel[ch].store (buffer.getMagnitude (ch, 0, numSamples),
                               std::memory_order_relaxed);
}

//==============================================================================
float ElementProcessor::getInputLevel (int channel) const noexcept
{
    return inputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

float ElementProcessor::getOutputLevel (int channel) const noexcept
{
    return outputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* ElementProcessor::createEditor()
{
    return new ElementEditor (*this);
}

void ElementProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
    {
        // Persist the saucer, not just the knobs (house pattern): a
        // landed LEARN pass lives in the knobs, but learnStatus is
        // runtime-only, so on reload the saucer started gold again.
        // This child records "a pass landed"; setStateInformation
        // restores status 2 from it, so the saucer stays RED AND BLACK.
        // Not a parameter - cannot shift automation.
        if (learnStatus.load (std::memory_order_relaxed) == 2)
        {
            auto* applied = new juce::XmlElement ("LearnApplied");
            applied->setAttribute ("value", 1);
            xml->addChildElement (applied);
        }
        // Persist the learned values: the knobs are the user's to
        // change afterwards - and the A-B B-side must recall the
        // LEARNED sound, not whatever the knobs happen to hold now.
        if (hasLearnedValues)
        {
            auto* memory = new juce::XmlElement ("LearnedValues");
            memory->setAttribute ("element", (double) learnedValues.element);
            memory->setAttribute ("low", (double) learnedValues.low);
            memory->setAttribute ("mid", (double) learnedValues.mid);
            memory->setAttribute ("high", (double) learnedValues.high);
            memory->setAttribute ("passes", learnedValues.passes);
            xml->addChildElement (memory);
        }
        copyXmlToBinary (*xml, destData);
    }
}

void ElementProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            // Restore the saucer from the LearnApplied child.
            if (auto* applied = xml->getChildByName ("LearnApplied"))
                if (applied->getIntAttribute ("value", 0) != 0)
                    learnStatus.store (2, std::memory_order_relaxed);
            // Restore the learned values, so the A-B B-side still
            // recalls the learned sound after a reload. Missing
            // attributes fall back to the defaults, so an older session
            // (no LearnedValues child) loads exactly as before.
            if (auto* memory = xml->getChildByName ("LearnedValues"))
            {
                learnedValues.element = (float) memory->getDoubleAttribute ("element", 50.0);
                learnedValues.low = (float) memory->getDoubleAttribute ("low", 50.0);
                learnedValues.mid = (float) memory->getDoubleAttribute ("mid", 50.0);
                learnedValues.high = (float) memory->getDoubleAttribute ("high", 50.0);
                learnedValues.passes = memory->getIntAttribute ("passes", 1);
                hasLearnedValues = true;
            }
        }
    }
}

//==============================================================================
// Standard JUCE plugin entry point.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ElementProcessor();
}
