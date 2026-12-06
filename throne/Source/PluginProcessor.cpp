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
// editor's band centres) run over a copy of the main (beat) input.
// Per-block band RMS is converted to a dBFS-ish level, smoothed
// fast-attack / slow-release, and published for the editor's EQ
// analyzer. Analysis only - no latency, no audio change, per
// instance (no shared state).
void ThroneProcessor::feedSpectrum (const juce::AudioBuffer<float>& buffer,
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
        // lines that never decay. A non-finite band reads as silence.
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
float ThroneProcessor::getSpectrumBandDb (int band) const noexcept
{
    if (band < 0 || band >= 8) return -70.0f;
    return spectrumBandDb[band].load (std::memory_order_relaxed);
}

//==============================================================================
// Per-block LEARN measurements: mean-square of the sidechain and the
// main input overall, per analysis band, plus the main bus peak and
// M/S energies. The band banks run over copies in the scratch buffer,
// so the measurement is never contaminated by the processing.
void ThroneProcessor::measureBlock (const juce::AudioBuffer<float>& mainBuf,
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

    // Peak + M/S energies of the beat.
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

    // Main band bank.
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

    // Sidechain overall + band bank (silence when the bus is absent).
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
ThroneProcessor::ThroneProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    pocketParam = apvts.getRawParameterValue ("pocket");
    knockParam = apvts.getRawParameterValue ("knock");
    glueParam = apvts.getRawParameterValue ("glue");
    spaceParam = apvts.getRawParameterValue ("space");
    airParam = apvts.getRawParameterValue ("air");
    rideParam = apvts.getRawParameterValue ("ride");
    presetParam = apvts.getRawParameterValue ("preset");
    learnParam = apvts.getRawParameterValue ("learn");
    bypassParam = apvts.getRawParameterValue ("bypass");
}

juce::AudioProcessorValueTreeState::ParameterLayout
ThroneProcessor::createParameterLayout()
{
    using Range = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // All knobs are 0..100 points, matching the blueprint's gold-number
    // readouts; each stage's mapping is documented in processBlock.
    // Defaults are the GUTTA Coronation preset, so a fresh insert
    // opens on the default sound.
    auto knob = [&params] (const char* id, const char* name, float def)
    {
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), name,
            Range (0.0f, 100.0f, 0.1f), def,
            juce::AudioParameterFloatAttributes().withLabel ("%")));
    };

    knob ("pocket", "Pocket", 55.0f);
    knob ("knock", "Knock", 45.0f);
    knob ("glue", "Glue", 40.0f);
    knob ("space", "Space", 45.0f);
    knob ("air", "Air", 50.0f);
    knob ("ride", "Ride", 40.0f);

    // Throne's OWN preset set (his design, 2026-12-04). Exact names,
    // exact order, in the preset box at the bottom centre.
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("preset", 1), "Preset",
        juce::StringArray { "GUTTA Coronation", "GUTTA Heavy Crown",
                            "GUTTA Velvet Throne", "GUTTA War Ready",
                            "GUTTA Still Reignin'" }, 0));

    // A-B compare: A = mine (the user's current sound), B = pro (the
    // learned / preset sound). Default A.
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("ab", 1), "A-B",
        juce::StringArray { "A (Mine)", "B (Pro)" }, 0));

    // Learn (the crown): press it, play the song, it sets itself.
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("learn", 1), "Learn", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false));

    return { params.begin(), params.end() };
}

//==============================================================================
// GUTTA THRONE presets. Distinct POCKET / KNOCK / GLUE / SPACE / AIR /
// RIDE snapshots; the preset choice and the knob values are plain
// APVTS state, so a preset survives reload. LEARN still works
// afterwards: a later finalizeLearn writes its learned values over
// the preset.
void ThroneProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, 4, index);
    cancelLearnGlide();

    auto setParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    auto setAll = [&setParam] (float pocket, float knock, float glue,
                               float space, float air, float ride)
    {
        setParam ("pocket", pocket); setParam ("knock", knock);
        setParam ("glue", glue);     setParam ("space", space);
        setParam ("air", air);       setParam ("ride", ride);
    };

    // Order: pocket, knock, glue, space, air, ride.
    if (index == 1)       // GUTTA Heavy Crown - deep pocket, big knock
        setAll (80.0f, 75.0f, 50.0f, 35.0f, 45.0f, 50.0f);
    else if (index == 2)  // GUTTA Velvet Throne - smooth, gentle
        setAll (35.0f, 25.0f, 30.0f, 55.0f, 40.0f, 60.0f);
    else if (index == 3)  // GUTTA War Ready - bold, loud, front
        setAll (70.0f, 65.0f, 60.0f, 40.0f, 65.0f, 55.0f);
    else if (index == 4)  // GUTTA Still Reignin' - present, steady
        setAll (50.0f, 40.0f, 35.0f, 50.0f, 60.0f, 70.0f);
    else                  // GUTTA Coronation (default, all-round)
        setAll (55.0f, 45.0f, 40.0f, 45.0f, 50.0f, 40.0f);
}

//==============================================================================
// A-B compare (house pattern). B is the pro sound, A is the user's own
// sound. Switching to B snapshots ALL current knob values first, so
// switching back to A restores them exactly - neither set is ever lost
// while switching in-session. The snapshot itself is runtime-only; the
// stored LEARN values DO persist, so B still recalls the learned sound
// after a reload.
void ThroneProcessor::applyAB (int index)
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
    auto writeSet = [&] (const KnobSet& s)
    {
        for (int i = 0; i < 6; ++i)
            setParam (knobIds[i], s.v[i]);
    };

    if (index == 1)   // B (Pro): the learned / preset pro sound
    {
        // Snapshot the user's sound as the A side - UNLESS the knobs
        // are already sitting exactly on the learned values (LEARN
        // lands, he touches nothing, he presses B). Snapshotting then
        // would make A identical to B and COMPARE would switch between
        // two copies of the same sound. In that case the A side stays
        // the snapshot updateLearn took at the LEARN rising edge: his
        // sound BEFORE the pass.
        bool onLearned = hasLearnedValues;
        if (onLearned)
            for (int i = 0; i < 6; ++i)
                if (std::abs (getParam (knobIds[i]) - learnedValues.v[i]) > 0.11f)
                    onLearned = false;
        if (! onLearned || ! abSnapshot.valid)
        {
            for (int i = 0; i < 6; ++i)
                abSnapshot.v[i] = getParam (knobIds[i]);
            abSnapshot.valid = true;
        }

        if (learnStatus.load (std::memory_order_relaxed) == 2 && hasLearnedValues)
            writeSet (learnedValues);
        else
            // No LEARN pass on record: B is the current preset's values.
            applyPreset ((int) std::round (getParam ("preset")));
    }
    else              // A (Mine): the user's own settings, restored exactly
    {
        if (! abSnapshot.valid)
            return; // No snapshot taken this session: leave knobs as-is.
                    // (reconcileABOnOpen seeds one at editor open, so a
                    // restored session can no longer reach this branch
                    // with an invalid snapshot through the editor.)
        writeSet (abSnapshot);
    }
}

//==============================================================================
// Seed-and-reconcile on editor open (see the header note). Seeding
// copies the CURRENT knob values into the A snapshot; if B is the
// selected side, applyAB (1) then makes B true. From then on A and B
// are two real, different sounds and the first click on either side
// switches audibly.
void ThroneProcessor::reconcileABOnOpen()
{
    if (abSnapshot.valid)
        return;

    auto getParam = [this] (const char* id)
    {
        if (auto* p = apvts.getRawParameterValue (id))
            return p->load (std::memory_order_relaxed);
        return 0.0f;
    };

    for (int i = 0; i < 6; ++i)
        abSnapshot.v[i] = getParam (knobIds[i]);
    abSnapshot.valid = true;

    if ((int) std::round (getParam ("ab")) == 1)
        applyAB (1);
}

//==============================================================================
// AIR: high shelf 8 kHz, 0..+7 dB over the knob's travel. At AIR = 0
// the gain is exactly 0 dB - and processBlock skips the shelf pass
// entirely in that state.
void ThroneProcessor::updateAirShelf (float airPoints)
{
    setFilterCoeffs (*airShelfFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 8000.0, 0.7,
            juce::Decibels::decibelsToGain ((airPoints / 100.0f) * 7.0f)));
}

//==============================================================================
// Learn (house chassis machinery, Throne measurements).
//
// While armed, every block is integrated into a whole-pass
// measurement: the sidechain (vocal) and main (beat) band energies,
// both overall levels, the beat's crest, width and level spread.
//
// The pass ends on its own: 3.0 s of signal auto-finishes it while
// the programme keeps playing, the host transport stopping finishes
// it, 3 s of silence after signal finishes it, and 10 s of dead air
// with nothing heard reports TOO SHORT - LEARN can never hang forever.
void ThroneProcessor::resetLearnAccumulators()
{
    for (int b = 0; b < numBands; ++b)
    {
        learnScBandSum[b] = 0.0;
        learnMainBandSum[b] = 0.0;
    }
    learnScOverallSum = 0.0;
    learnMainOverallSum = 0.0;
    learnMainPeakMax = 0.0;
    learnMainSideSum = 0.0;
    learnMainMidSum = 0.0;
    learnMainRmsMinDb = 1.0e9f;
    learnMainRmsMaxDb = -1.0e9f;
    learnSignalSamples = 0.0;
    for (int b = 0; b < numBands; ++b)
    {
        learnScBandGateSum[b] = 0.0;
        learnMainBandGateSum[b] = 0.0;
    }
    learnGateSamples = 0.0;
    learnSlowLevelMs = 0.0;
    learnSlowPrimed = false;
    learnElapsedSeconds.store (0.0f, std::memory_order_relaxed);
}

void ThroneProcessor::updateLearn (const BlockMeas& meas, int numSamples)
{
    const bool armedParam = learnParam->load (std::memory_order_relaxed) > 0.5f;

    // Transport state. Defaults to "playing" when the host offers no
    // playhead (e.g. the standalone app), so Learn never self-stops there.
    bool playing = true;
    if (auto* ph = getPlayHead())
        if (auto position = ph->getPosition())
            playing = position->getIsPlaying();

    // Rising edge of the toggle: start a fresh pass.
    if (armedParam && ! learnPrevParam)
    {
        // The user's sound BEFORE this pass becomes the A side of
        // COMPARE (see applyAB), and the cap anchor: finalizeLearn
        // may move every knob at most +/-20 points FROM THESE
        // VALUES - absolute caps, so repeated presses can never
        // stack a knob past 20 from where that press started.
        for (int i = 0; i < 6; ++i)
        {
            const float v = apvts.getRawParameterValue (knobIds[i])->load (std::memory_order_relaxed);
            abSnapshot.v[i] = v;
            learnBase[i] = v;
        }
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
        const bool hasSignal = meas.scOverall > 1.0e-6 || meas.mainOverall > 1.0e-6;

        if (! armedParam)
        {
            // Crown pressed again: finish, or discard a too-short pass.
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
        else if (hasSignal)   // signal only (above -60 dBFS RMS on either bus)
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

            // Vocal-active gating (fix round 1): while the vocal is
            // actually present in this block, accumulate the SAME
            // band energies into the gated sums. finalizeLearn reads
            // the presence ratio from these, so the silence between
            // phrases - where the beat plays on alone - can no
            // longer drag the vocal's measured presence down.
            if (10.0 * std::log10 (meas.scOverall + 1.0e-12) > -45.0)
            {
                for (int b = 0; b < numBands; ++b)
                {
                    learnScBandGateSum[b] += meas.scBand[b] * (double) numSamples;
                    learnMainBandGateSum[b] += meas.mainBand[b] * (double) numSamples;
                }
                learnGateSamples += (double) numSamples;
            }

            // Slow level follower (fix round 1): a 300 ms one-pole
            // on the beat's mean-square; its min/max AFTER a 0.75 s
            // warm-up is RIDE's spread - real level wander, not the
            // transient gaps a per-block min/max sees at 128 samples.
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

void ThroneProcessor::turnLearnToggleOff()
{
    if (auto* learnParameter = apvts.getParameter ("learn"))
        if (learnParameter->getValue() > 0.5f)
            learnParameter->setValueNotifyingHost (0.0f);
}

void ThroneProcessor::startLearnGlide (const char* id, float to01)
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

void ThroneProcessor::stepLearnGlide()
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

void ThroneProcessor::cancelLearnGlide()
{
    learnGlideCount = 0;
    learnGlideStepsLeft = 0;
}

void ThroneProcessor::finalizeLearn (bool applyResults)
{
    if (! applyResults || learnSignalSamples <= 0.0)
    {
        // Too short, or nothing above the gate: keep the current knobs
        // and just report that this pass did not land.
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

    const float scOverall = overallDb (learnScOverallSum);
    const float mainOverall = overallDb (learnMainOverallSum);
    // The readout the editor shows: the vocal's measured level
    // (family LU approximation, -0.691 offset).
    learnMeasuredLufs.store (scOverall - 0.691f, std::memory_order_relaxed);

    // POCKET follows how buried the vocal's presence is under the
    // beat's: presence ratio (vocal - beat, dB), measured ONLY
    // while the vocal is actually present (the gated sums - fix
    // round 1: the whole-pass average let phrase gaps drag the
    // vocal down ~2-3 dB and the old 3.5x slope did the rest,
    // pinning POCKET at its 90 clamp on a typical balance; in his
    // LUNA test it landed on exactly 90.0). Retuned gentle: even
    // with the beat -> low 50s; buried 6 dB -> mid 60s; truly
    // buried (12 dB under, sustained while singing) -> high 70s;
    // vocal already on top -> eases into the 30s-40s. The clamp
    // itself is 80 now: LEARN alone can never pin POCKET at 85+.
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
    float targetPocket = juce::jlimit (20.0f, 80.0f, 52.0f - presRatio * 2.2f);

    // KNOCK follows the beat's low end: a low band sitting far under
    // the overall level needs its punch restored. (Slope softened
    // in fix round 1: the old 3.0x drove the target under its floor
    // on any low-strong beat and the cap did the landing.)
    const float lowRel = bandDb (learnMainBandSum, 0) - mainOverall;
    float targetKnock = juce::jlimit (20.0f, 75.0f, 46.0f - (lowRel + 10.0f) * 1.8f);

    // GLUE follows the beat's crest factor: peaky, unglued
    // programmes get more of the glue.
    const float crestDb = juce::Decibels::gainToDecibels ((float) learnMainPeakMax, -100.0f)
                          - mainOverall;
    float targetGlue = juce::jlimit (15.0f, 75.0f, 28.0f + (crestDb - 10.0f) * 2.0f);

    // SPACE follows the beat's own width: a narrow (near-mono) beat
    // gets opened up; a wide one is left mostly alone.
    const double sideMs = learnMainSideSum / learnSignalSamples;
    const double midMs = juce::jmax (learnMainMidSum / learnSignalSamples, 1.0e-12);
    const float widthDb = (float) (10.0 * std::log10 (juce::jmax (sideMs, 1.0e-12) / midMs));
    float targetSpace = juce::jlimit (15.0f, 75.0f, 26.0f - widthDb * 1.4f);

    // AIR follows the beat's top end: a dull beat (air band far
    // under the overall level) gets more presence lift.
    const float airRel = bandDb (learnMainBandSum, 3) - mainOverall;
    float targetAir = juce::jlimit (15.0f, 80.0f, 48.0f - (airRel + 24.0f) * 1.7f);

    // RIDE follows the beat's level spread across the pass: the
    // more the level wanders, the harder the ride works. The
    // spread is the SLOW (300 ms) level's min/max (fix round 1) -
    // the old per-block min/max at 128 samples read transient gaps
    // as 20+ dB of "wander" and capped RIDE on every pass.
    const float spreadDb = learnMainRmsMaxDb > -1.0e8f
                               ? juce::jmax (0.0f, learnMainRmsMaxDb - learnMainRmsMinDb)
                               : 0.0f;
    float targetRide = juce::jlimit (15.0f, 80.0f, 26.0f + spreadDb * 2.2f);

    const float targets[6] = { targetPocket, targetKnock, targetGlue,
                               targetSpace, targetAir, targetRide };

    // ABSOLUTE CAPS (the task's LEARN law): every knob lands within
    // +/-20 points of the value it held when LEARN was pressed -
    // learnBase was snapshotted at the rising edge, so a second,
    // third, fifth press re-anchors at ITS press and can never
    // stack past its own cap.
    for (int i = 0; i < 6; ++i)
    {
        const float capped = juce::jlimit (0.0f, 100.0f,
            juce::jlimit (learnBase[i] - 20.0f, learnBase[i] + 20.0f, targets[i]));
        learnedValues.v[i] = capped;
    }
    learnedValues.valid = true;
    hasLearnedValues = true;

    // Glide the knobs to the learned values - the numbers count to
    // the new values in front of the user.
    for (int i = 0; i < 6; ++i)
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (knobIds[i])))
            startLearnGlide (knobIds[i], p->convertTo0to1 (learnedValues.v[i]));

    learnGlideStepsLeft = kLearnGlideSteps;
    learnStatus.store (2, std::memory_order_relaxed);
    turnLearnToggleOff();
}

//==============================================================================
void ThroneProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    cancelLearnGlide();

    // This chain reports ZERO latency, honestly: every stage is IIR or
    // per-sample (no lookahead, no FFT in the audio path - the
    // spectrum and LEARN analysis run on copies and never delay the
    // signal). Reporting anything else would pull the mix out of
    // time in the host (blueprint: report the TRUE latency).
    setLatencySamples (0);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels = 2;

    for (auto* chain : { &splitLP300, &splitLP1000, &splitLP4000, &airShelfFilter })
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

    // Carve crossovers: fixed at prepare, set by object assignment
    // (JUCE's own normalising path - never raw writes).
    *splitLP300.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass (
        sampleRate, 300.0, 0.7071);
    *splitLP1000.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass (
        sampleRate, 1000.0, 0.7071);
    *splitLP4000.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass (
        sampleRate, 4000.0, 0.7071);

    // Analysis bandpass banks (sidechain carve + LEARN, sidechain and
    // main copies). Centres clamped under Nyquist: at a 22.05 kHz
    // session the 7 kHz band is fine but a higher clamp keeps low
    // sample rates safe (the family nanprobe lesson).
    static constexpr float bandCentreHz[numBands] = { 200.0f, 550.0f, 2500.0f, 7000.0f };
    static constexpr float bandQ[numBands] = { 0.6f, 0.6f, 0.5f, 0.5f };
    for (int b = 0; b < numBands; ++b)
    {
        const double centre = juce::jmin ((double) bandCentreHz[b], sampleRate * 0.42);
        *scFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, centre, bandQ[b]);
        *learnScFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, centre, bandQ[b]);
        *learnMainFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, centre, bandQ[b]);
    }

    // Spectrum analysis bank: 8 bandpass filters at the editor's band
    // centres (on the beat input).
    static constexpr float specCentreHz[8] = { 65.0f, 135.0f, 265.0f, 525.0f,
                                               1050.0f, 2100.0f, 4200.0f, 12000.0f };
    for (int b = 0; b < 8; ++b)
    {
        *spectrumFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, juce::jmin ((double) specCentreHz[b], sampleRate * 0.45), 1.0);
        spectrumFilters[b].prepare (spec);
        spectrumFilters[b].reset();
        spectrumSmooth[b] = -70.0f;
        spectrumBandDb[b].store (-70.0f, std::memory_order_relaxed);
    }

    // Scratch buffers sized generously (8192 samples), not exactly to
    // the prepare block size (house lesson: a host can hand a bigger
    // block when the chain changes). Processing chunks through
    // these, so any block size is covered.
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
    }
    broadGainBuffer.setSize (1, scratchSize);
    broadGainBuffer.clear();
    scBroadEnv = 0.0f;
    carveBroadGain = 1.0f;
    broadDuckSmoothDb = 0.0f;
    broadHold = 0;
    knockFast = 0.0f;
    knockSlow = 0.0f;
    knockGain = 1.0f;
    glueEnv = 0.0f;
    glueGain = 1.0f;
    glueGrSmoothDb = 0.0f;
    carveReductionDb.store (0.0f, std::memory_order_relaxed);
    gainReductionDb.store (0.0f, std::memory_order_relaxed);

    limiterEnvelope = 0.0f;
    limiterGain = 1.0f;

    // Park the ride gain at unity with its follower on target.
    rideGainSmooth.reset (sampleRate, 0.15);
    rideGainSmooth.setCurrentAndTargetValue (1.0f);
    rideLevelDb = rideTargetDb;

    // Force the AIR shelf coefficients on the first block.
    lastAir = -999.0f;

    wasBypassed = false;

    // Any pass in progress is dropped; a landed result lives in the
    // parameter values themselves, so nothing else needs restoring.
    // LEARN survives re-prepare: learnedValues is a member and is
    // NOT reset here.
    resetLearnAccumulators();
    learnArmed = false;
    learnPrevParam = learnParam->load (std::memory_order_relaxed) > 0.5f;
    learnWasPlaying = true;
    if (learnStatus.load (std::memory_order_relaxed) == 1)
        learnStatus.store (0, std::memory_order_relaxed);

    prepared = true;
}

void ThroneProcessor::releaseResources() {}

bool ThroneProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Main bus: stereo in, stereo out (by design). Sidechain: the
    // vocal feed - stereo or mono, and it may be disabled entirely
    // (no vocal routed = no carve, which is a safe, honest state).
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
void ThroneProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                    juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const auto numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    // Never process before prepareToPlay: the scratch/band buffers
    // are sized there, and processing on empty buffers segfaults
    // (proven in the family harness nanprobe - a host flush or scan
    // call before prepare must be a safe no-op).
    if (! prepared)
        return;

    stepLearnGlide();

    auto mainIn = getBusBuffer (buffer, true, 0);
    auto mainOut = getBusBuffer (buffer, false, 0);
    const int numCh = juce::jmin (2, mainOut.getNumChannels());
    if (numCh <= 0)
        return;

    // Some hosts hand separate in/out buffers: make the output hold
    // the input before anything reads it as "the beat".
    if (mainOut.getWritePointer (0) != mainIn.getReadPointer (0))
        for (int ch = 0; ch < numCh; ++ch)
            mainOut.copyFrom (ch, 0, mainIn, ch, 0, numSamples);

    // Sidechain view: absent, disabled or unrouted all read as
    // silence (the carve then carves exactly nothing).
    juce::AudioBuffer<float> scView;
    bool haveSc = false;
    if (auto* scBus = getBus (true, 1))
    {
        if (scBus->isEnabled())
        {
            scView = getBusBuffer (buffer, true, 1);
            haveSc = scView.getNumChannels() > 0;
        }
    }
    const int scCh = haveSc ? juce::jmin (2, scView.getNumChannels()) : 0;

    const float pocketPoints = pocketParam->load (std::memory_order_relaxed);
    const float knockPoints = knockParam->load (std::memory_order_relaxed);
    const float gluePoints = glueParam->load (std::memory_order_relaxed);
    const float spacePoints = spaceParam->load (std::memory_order_relaxed);
    const float airPoints = airParam->load (std::memory_order_relaxed);
    const float ridePoints = rideParam->load (std::memory_order_relaxed);
    const bool bypassed = bypassParam->load (std::memory_order_relaxed) > 0.5f;

    if (bypassed && ! wasBypassed)
    {
        // Flush the wet state once, on bypass entry (house pattern),
        // so the chain comes back clean.
        for (int b = 0; b < numBands; ++b)
        {
            scEnv[b] = 0.0f;
            carveGain[b] = 1.0f;
            duckSmoothDb[b] = 0.0f;
            carveHold[b] = 0;
        }
        scBroadEnv = 0.0f;
        carveBroadGain = 1.0f;
        broadDuckSmoothDb = 0.0f;
        broadHold = 0;
        knockFast = 0.0f;
        knockSlow = 0.0f;
        knockGain = 1.0f;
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

    // Input meters + analysis banks run on the raw input on EVERY
    // block, bypassed or not (shipped behaviour, bug-hunt F3: the
    // analysis always runs so LEARN and the spectrum never go
    // blind). Build v2 deliberately keeps this: the audio DSP is
    // frozen except the F1 state-restore sanitisation, and the
    // F3 bypass-skip the hunt suggested is NOT taken - the cost
    // is bounded (~3% of a core) and changing when LEARN/spectrum
    // update would change shipped behaviour.
    for (int ch = 0; ch < numCh; ++ch)
        inputLevel[ch].store (mainOut.getMagnitude (ch, 0, numSamples),
                              std::memory_order_relaxed);

    feedSpectrum (mainOut, numCh, numSamples);

    // LEARN measurements over the raw inputs (main + sidechain).
    if (numSamples <= scratchBuffer.getNumSamples())
    {
        BlockMeas meas;
        measureBlock (mainOut, haveSc ? &scView : nullptr, numSamples, meas);
        updateLearn (meas, numSamples);
    }

    const float sr = (float) currentSampleRate;
    const float pocket01 = pocketPoints / 100.0f;
    const float knock01 = knockPoints / 100.0f;
    const float glue01 = gluePoints / 100.0f;
    const float space01 = spacePoints / 100.0f;
    const float air01 = airPoints / 100.0f;
    const float ride01 = ridePoints / 100.0f;

    //--------------------------------------------------------------------------
    // RIDE target for this block: slow follower on the beat's own
    // input level (no feedback through the ride gain itself),
    // correction clamped +/-3 dB and scaled by RIDE. Silence below
    // -60 dBFS never moves the follower.
    {
        float rideTargetGain = 1.0f;
        if (ride01 > 0.005f)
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
                rideTargetDb - rideLevelDb) * ride01;
            rideTargetGain = juce::Decibels::decibelsToGain (correctionDb);
        }
        rideGainSmooth.setTargetValue (rideTargetGain);
    }

    //--------------------------------------------------------------------------
    // Sidechain analysis (ALWAYS runs, wet or dry), interleaved per
    // chunk with the wet chain below: the four bandpass copies of
    // the vocal, per-sample envelopes, and the smoothed carve gains,
    // written per sample into the trajectory buffers the wet pass
    // applies. Because it always runs, the carve state stays honest
    // on the dry path too: a silent sidechain decays every envelope
    // to zero and every gain back to exactly 1.0, which is what
    // makes "silent sidechain = no carve" exact.
    //
    // Carve law per band: duck (dB) = POCKET * weight * depth *
    // clamp((envDb + 46) / 26), presence weighted deepest. A small
    // broadband duck rides on top.
    static constexpr float carveWeight[numBands] = { 0.55f, 0.75f, 1.0f, 0.65f };
    static constexpr float carveDepthDb[numBands] = { 7.0f, 9.0f, 12.0f, 8.0f };
    const float envAttack = std::exp (-1.0f / (0.003f * sr));    // 3 ms
    const float envRelease = std::exp (-1.0f / (0.100f * sr));   // 100 ms (round 6: was 180 ms - its slow linear-domain decay was the bottleneck on gap breathing; the dB smoother + hold below still bridge syllable nulls)
    // Fix round 6 detector ballistics (speech-shaped): the duck
    // target is smoothed in dB (attack 12 ms / release 120 ms), then
    // the gain itself attacks at 8 ms and, once the target leaves,
    // HOLDS for 150 ms before releasing at 180 ms. The hold bridges
    // syllable nulls and stop closures (35-100 ms), so the pocket
    // no longer pumps at syllable rate; the release is slow enough
    // to glide, fast enough that a 450 ms gap lets the beat
    // breathe back to roughly a third of the pocket depth.
    // Fix round 8: the dB smoother alone is softened (attack
    // 12 -> 30 ms, release 120 -> 150 ms). Two marginal probe-gate
    // misses at MANUAL settings traced to this one stage: Heavy
    // Crown (POCKET 80) phrase std 0.604 vs the 0.600 gate, and
    // isolated +0.71/+0.69 dB single-bucket deepening steps on the
    // real-track test (0.67-0.90 across spoken voices vs the 0.60
    // step gate). The law, depths, hold and gain stage are
    // untouched, so steady-state depth and LEARN are unmoved; only
    // the target's fastest excursions are rounded off.
    const float duckAttack = std::exp (-1.0f / (0.030f * sr));   // 30 ms (round 8: was 12 ms)
    const float duckRelease = std::exp (-1.0f / (0.150f * sr));  // 150 ms (round 8: was 120 ms)
    const float gainAttack = std::exp (-1.0f / (0.008f * sr));   // 8 ms
    const float gainRelease = std::exp (-1.0f / (0.180f * sr));  // 180 ms
    const int holdSamples = (int) (0.150f * sr);                 // 150 ms

    float blockMinCarveGain = 1.0f;
    float blockMaxCarveDb = 0.0f;
    float blockMaxGrDb = 0.0f;

    // Wet-stage constants (the wet pass runs per chunk, below).
    const float knockAttackF = std::exp (-1.0f / (0.001f * sr));   // 1 ms
    const float knockReleaseF = std::exp (-1.0f / (0.060f * sr));  // 60 ms
    const float knockAttackS = std::exp (-1.0f / (0.020f * sr));   // 20 ms
    const float knockReleaseS = std::exp (-1.0f / (0.300f * sr));  // 300 ms
    const float knockGainSmooth = std::exp (-1.0f / (0.030f * sr));
    const float glueAttack = std::exp (-1.0f / (0.010f * sr));     // 10 ms
    const float glueRelease = std::exp (-1.0f / (0.240f * sr));    // 240 ms
    const float glueGainSmooth = std::exp (-1.0f / (0.008f * sr));
    const float glueGrAtk = std::exp (-1.0f / (0.050f * sr));     // makeup tracking
    const float glueGrRel = std::exp (-1.0f / (0.300f * sr));
    const float glueRatio = 1.0f + glue01 * 1.0f;                  // up to 2:1
    const float glueSlope = glueRatio > 1.0f ? (1.0f - 1.0f / glueRatio) : 0.0f;
    const float sideGain = 1.0f + space01 * 0.9f;

    // AIR shelf coefficients update only when the knob actually moved.
    if (air01 > 0.001f && std::abs (airPoints - lastAir) > 0.01f)
    {
        updateAirShelf (airPoints);
        lastAir = airPoints;
    }

    // Stages other than the carve are parameter-driven: if any of
    // them is on, every chunk runs the wet chain. The carve alone
    // decides per chunk (a chunk whose gains never leave unity
    // stays bit-identical dry - the house dry standard).
    const bool otherStages = knock01 > 0.001f || glue01 > 0.001f
        || space01 > 0.001f || air01 > 0.001f || ride01 > 0.001f;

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
                const float norm = juce::jlimit (0.0f, 1.0f, (envDb + 46.0f) / 26.0f);
                const float duckDb = pocket01 * carveWeight[b] * carveDepthDb[b] * norm;

                // Round 6: smooth the duck in dB, then attack /
                // hold / release the gain (see the constants above).
                float& ds = duckSmoothDb[b];
                ds = duckDb + (duckDb > ds ? duckAttack : duckRelease) * (ds - duckDb);
                if (ds > blockMaxCarveDb) blockMaxCarveDb = ds;
                const float target = juce::Decibels::decibelsToGain (-ds);
                float& g = carveGain[b];
                if (target < g - 1.0e-6f)
                {
                    g = target + gainAttack * (g - target);
                    carveHold[b] = holdSamples;
                }
                else if (carveHold[b] > 0)
                {
                    --carveHold[b];
                }
                else
                {
                    g = target + gainRelease * (g - target);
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
            const float broadNorm = juce::jlimit (0.0f, 1.0f, (broadDb + 44.0f) / 24.0f);
            const float broadDuckDb = pocket01 * 0.35f * broadNorm * 5.0f;
            broadDuckSmoothDb = broadDuckDb + (broadDuckDb > broadDuckSmoothDb ? duckAttack : duckRelease)
                                            * (broadDuckSmoothDb - broadDuckDb);
            const float broadTarget = juce::Decibels::decibelsToGain (-broadDuckSmoothDb);
            if (broadTarget < carveBroadGain - 1.0e-6f)
            {
                carveBroadGain = broadTarget + gainAttack * (carveBroadGain - broadTarget);
                broadHold = holdSamples;
            }
            else if (broadHold > 0)
            {
                --broadHold;
            }
            else
            {
                carveBroadGain = broadTarget + gainRelease * (carveBroadGain - broadTarget);
            }
            if (carveBroadGain < blockMinCarveGain) blockMinCarveGain = carveBroadGain;
            if (carveBroadGain < chunkMinCarveGain) chunkMinCarveGain = carveBroadGain;
            broadTraj[i] = carveBroadGain;
        }

        // --- Wet chain for this chunk ---------------------------------
        // The wet chain only runs when it can change the sound. In
        // every other state - bypass, all knobs at 0, or POCKET alone
        // against a silent sidechain - the chunk is the input BIT FOR
        // BIT (the house dry standard): no filter arithmetic, no
        // limiter, nothing that can round a sample. (Round 6: the
        // decision is per chunk because analysis and wet now run
        // interleaved per chunk so the carve gains can be applied
        // per sample; at any real host block size - his is 128 -
        // chunk == block, exactly as before.)
        const bool chunkWet = ! bypassed
            && (otherStages || (pocket01 > 0.001f && chunkMinCarveGain < 0.9999f));
        if (chunkWet)
        {

        // --- Band split -------------------------------------------------
        // low = LP300(x); rest1 = x - low; lowmid = LP1000(rest1);
        // rest2 = rest1 - lowmid; pres = LP4000(rest2); air = rest2 -
        // pres. (Complementary splits: the four bands sum back to x
        // when every band gain is unity.)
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

        // --- Per-sample: KNOCK on the low band, carve, sum, GLUE, SPACE --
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
            // KNOCK: fast/slow envelopes on the beat's own low band.
            {
                float s = std::abs (bandData[0][0][i]);
                if (bandData[0][1] != nullptr)
                    s = juce::jmax (s, std::abs (bandData[0][1][i]));
                if (! std::isfinite (s)) s = 0.0f;
                if (s > knockFast) knockFast = s + knockAttackF * (knockFast - s);
                else               knockFast = s + knockReleaseF * (knockFast - s);
                if (s > knockSlow) knockSlow = s + knockAttackS * (knockSlow - s);
                else               knockSlow = s + knockReleaseS * (knockSlow - s);
                const float transient = juce::jlimit (0.0f, 1.0f, (knockFast - knockSlow) * 3.0f);
                const float gate = juce::jlimit (0.0f, 1.0f, knockFast * 4.0f);
                const float boostDb = knock01 * 4.5f * gate * (0.3f + 0.7f * transient);
                const float target = juce::Decibels::decibelsToGain (boostDb);
                knockGain = target + knockGainSmooth * (knockGain - target);
            }

            float acc0 = 0.0f, acc1 = 0.0f;
            for (int band = 0; band < numBands; ++band)
            {
                float s0 = bandData[band][0][i];
                float s1 = bandData[band][1] != nullptr ? bandData[band][1][i] : s0;
                if (! std::isfinite (s0)) s0 = 0.0f;
                if (! std::isfinite (s1)) s1 = 0.0f;
                const float g = gainTraj[band][i] * (band == 0 ? knockGain : 1.0f);
                acc0 += s0 * g;
                acc1 += s1 * g;
            }
            acc0 *= broadTraj[i];
            acc1 *= broadTraj[i];

            // GLUE: gentle feed-forward soft-knee compression on the
            // summed signal (linked envelope, ratio at most 2:1).
            if (glue01 > 0.001f)
            {
                const float peak = juce::jmax (std::abs (acc0), std::abs (acc1));
                if (peak > glueEnv) glueEnv = peak + glueAttack * (glueEnv - peak);
                else                glueEnv = peak + glueRelease * (glueEnv - peak);
                const float envDb = juce::Decibels::gainToDecibels (glueEnv, -100.0f);
                // Soft knee (+/-3 dB around the -20 dBFS threshold):
                // quadratic through the knee, linear above it.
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
                // Auto-makeup: half the (slowly tracked) gain
                // reduction comes back as level, so GLUE thickens
                // the beat instead of just turning it down. The
                // downstream limiter still owns the ceiling.
                glueGrSmoothDb = grDb + (grDb > glueGrSmoothDb ? glueGrAtk : glueGrRel)
                                          * (glueGrSmoothDb - grDb);
                const float makeup = juce::Decibels::decibelsToGain (
                    juce::jmin (0.5f * glueGrSmoothDb, 4.0f));
                acc0 *= glueGain * makeup;
                acc1 *= glueGain * makeup;
            }

            // SPACE: mid/side widening - the sides open while the
            // centre (the vocal's home) stays exactly where it was.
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

        // --- AIR: high-shelf presence lift on the sum -------------------
        if (air01 > 0.001f)
        {
            juce::dsp::AudioBlock<float> b (mixBuffer);
            auto sub = b.getSubBlock (0, (size_t) chunkLen)
                         .getSubsetChannelBlock (0, (size_t) numCh);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            airShelfFilter.process (ctx);
        }

        // --- RIDE + limiter + hard clamp, into the output ---------------
        {
            const float ceiling = juce::Decibels::decibelsToGain (ceilingDb);

            // NaN firewall (house lesson): if any upstream state ever
            // goes non-finite, reset the limiter instead of latching
            // NaN forever, and never let a non-finite sample reach
            // the host.
            if (! std::isfinite (limiterEnvelope) || ! std::isfinite (limiterGain))
            {
                limiterEnvelope = 0.0f;
                limiterGain = 1.0f;
            }
            const float envAttack = std::exp (-1.0f / (0.0001f * sr));   // ~0.1 ms
            const float envRelease = std::exp (-1.0f / (0.100f * sr));   // ~100 ms
            const float gainAttack = std::exp (-1.0f / (0.0002f * sr));  // ~0.2 ms
            const float gainRelease = std::exp (-1.0f / (0.060f * sr));  // ~60 ms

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

                out0[chunkStart + i] = wL;
                if (out1 != nullptr)
                    out1[chunkStart + i] = wR;
            }
        }
        } // if (chunkWet)
    } // merged analysis + wet chunk loop
    carveReductionDb.store (blockMaxCarveDb, std::memory_order_relaxed);
    gainReductionDb.store (blockMaxGrDb, std::memory_order_relaxed);

    for (int ch = 0; ch < numCh; ++ch)
        outputLevel[ch].store (mainOut.getMagnitude (ch, 0, numSamples),
                               std::memory_order_relaxed);
}

//==============================================================================
float ThroneProcessor::getInputLevel (int channel) const noexcept
{
    return inputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

float ThroneProcessor::getOutputLevel (int channel) const noexcept
{
    return outputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* ThroneProcessor::createEditor()
{
    return new ThroneEditor (*this);
}

void ThroneProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
    {
        // Bug-hunt F1 (build v2): the copied state tree can still
        // carry a LearnedValues / LearnApplied child restored from
        // an older (or damaged) session - including a poisoned one.
        // Drop any inherited copies before the fresh ones are added
        // below, so a save never contains two copies and the stale
        // (possibly NaN-carrying) one can never shadow the clean
        // values on the next restore (getChildByName reads the
        // first match).
        for (int i = xml->getNumChildElements() - 1; i >= 0; --i)
        {
            auto* child = xml->getChildElement (i);
            if (child->hasTagName ("LearnedValues") || child->hasTagName ("LearnApplied"))
                xml->removeChildElement (child, true);
        }

        // Persist the crown state, not just the knobs (house
        // pattern): a landed LEARN pass lives in the knobs, but
        // learnStatus is runtime-only, so on reload the crown
        // started idle again. This child records "a pass landed";
        // setStateInformation restores status 2 from it. Not a
        // parameter - cannot shift automation.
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
            for (int i = 0; i < 6; ++i)
                memory->setAttribute (knobIds[i], (double) learnedValues.v[i]);
            xml->addChildElement (memory);
        }
        copyXmlToBinary (*xml, destData);
    }
}

void ThroneProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            // Bug-hunt F1, second half (build v2): ValueTree::
            // fromXml keeps the LearnedValues / LearnApplied
            // children INSIDE the APVTS tree, so without this
            // strip the next getStateInformation would emit the
            // stale child alongside the fresh one - and a poisoned
            // child would ride along in every later session
            // forever, even though the restore below sanitises the
            // values it actually loads. The members are the single
            // source of truth; the tree must not carry copies.
            for (auto tag : { "LearnedValues", "LearnApplied" })
                if (auto stale = apvts.state.getChildWithName (tag);
                    stale.isValid())
                    apvts.state.removeChild (stale, nullptr);
            // Restore the crown state from the LearnApplied child.
            if (auto* applied = xml->getChildByName ("LearnApplied"))
                if (applied->getIntAttribute ("value", 0) != 0)
                    learnStatus.store (2, std::memory_order_relaxed);
            // Restore the learned values, so the A-B B-side still
            // recalls the learned sound after a reload. Missing
            // attributes fall back to the defaults, so an older
            // session (no LearnedValues child) loads exactly as
            // before.
            if (auto* memory = xml->getChildByName ("LearnedValues"))
            {
                for (int i = 0; i < 6; ++i)
                {
                    // Bug-hunt F1 (build v2): a damaged or hand-edited
                    // session can carry NaN / Inf / absurd values here,
                    // and applyAB writes this array straight into live
                    // parameters - NaN passes through every jlimit and
                    // would park the knob on NaN and re-save itself
                    // into every later session. Sanitise on restore:
                    // non-finite lands as the value already held (the
                    // default on a fresh instance), finite values are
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
// Standard JUCE plugin entry point.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ThroneProcessor();
}
