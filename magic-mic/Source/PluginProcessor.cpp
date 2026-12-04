#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <array>
#include <atomic>
#include <cmath>

//==============================================================================
// Allocation-free coefficient updates (house Run #45 pattern): JUCE's
// Coefficients::make* factories return a fresh heap object on every call,
// so assigning one inside processBlock allocates on the audio thread. The
// ArrayCoefficients factories return the exact same six numbers as a
// stack std::array; writing those straight into the existing Coefficients
// object changes the sound in no way and allocates nothing.
static void setFilterCoeffs (juce::dsp::IIR::Coefficients<float>& coeffs,
                             const std::array<float, 6>& values) noexcept
{
    // CRITICAL (found by the 2026-12-01 LUNA failure + headless harness):
    // JUCE's Coefficients do NOT store the raw factory array. assignImpl()
    // normalises by a0 and DROPS a0, so the stored raw array for a biquad
    // is the FIVE values { b0, b1, b2, a1, a2 } (all divided by a0). The
    // ArrayCoefficients factories return the SIX unnormalised values
    // { b0, b1, b2, a0, a1, a2 }. The old version of this function copied
    // all six straight in, which shifted a0 into the a1 slot and a1 into
    // the a2 slot (and wrote a2 past the stored array): every stage it
    // touched got garbage feedback coefficients, blew up to NaN within a
    // block or two, and the whole plugin output pure NaN - which hosts
    // render as SILENCE (the -48.0 / -48.0 meters in Gutta's LUNA photo).
    // This version performs exactly assignImpl()'s normalisation, by
    // hand, into the existing object - same numbers JUCE would store,
    // still zero allocation.
    const float a0 = values[3];
    const float a0Inv = (a0 != 0.0f && std::isfinite (a0)) ? 1.0f / a0 : 0.0f;
    auto* raw = coeffs.getRawCoefficients();
    raw[0] = values[0] * a0Inv;
    raw[1] = values[1] * a0Inv;
    raw[2] = values[2] * a0Inv;
    raw[3] = values[4] * a0Inv;
    raw[4] = values[5] * a0Inv;
}

// Input soft clip (house Run #48 pattern): tanh, threshold ~-1 dBFS.
// Sits immediately after the input trim: a hot input is eased into the
// sweet spot instead of slamming the chain square. Below the threshold
// it is exactly the identity; above it, it bends toward 1.0
// asymptotically, so it can never hard-clip. (BLUEPRINT section 3:
// input trim with soft clip.)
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
// Live spectrum: an 8-band IIR analysis bank (bandpass filters at the
// editor's band centres) run over a copy of the trimmed input. Per-block
// band RMS is converted to a dBFS-ish level, smoothed fast-attack /
// slow-release, and published for the editor. Analysis only - no
// latency, no audio change, per instance (no shared state).
void MagicMicProcessor::feedSpectrum (const juce::AudioBuffer<float>& buffer,
                                      int numChannels, int numSamples)
{
    if (numSamples <= 0 || numSamples > scratchBuffer.getNumSamples())
        return;

    static constexpr float bandCentreHz[8] = { 65.0f, 135.0f, 265.0f, 525.0f,
                                               1050.0f, 2100.0f, 4200.0f, 12000.0f };
    juce::ignoreUnused (bandCentreHz);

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
        // Bandpass RMS reads low against full-band dBFS; the +10 dB
        // display offset puts a healthy vocal's bands in the same
        // visual range as the house FFT bars.
        const float db = juce::jlimit (-70.0f, 0.0f,
            (float) (10.0 * std::log10 (ms + 1.0e-12)) + 10.0f);

        const float prev = spectrumSmooth[b];
        const float coeff = db > prev ? 0.65f : 0.08f;
        spectrumSmooth[b] = prev + coeff * (db - prev);
        spectrumBandDb[b].store (spectrumSmooth[b], std::memory_order_relaxed);
    }
}

// Editor bridge: band level in dBFS, -70..0, for this instance.
float MagicMicProcessor::getSpectrumBandDb (int band) const noexcept
{
    if (band < 0 || band >= 8) return -70.0f;
    return spectrumBandDb[band].load (std::memory_order_relaxed);
}

//==============================================================================
MagicMicProcessor::MagicMicProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    inputParam = apvts.getRawParameterValue ("input");
    driveParam = apvts.getRawParameterValue ("drive");
    bodyParam = apvts.getRawParameterValue ("body");
    airParam = apvts.getRawParameterValue ("air");
    deessParam = apvts.getRawParameterValue ("deess");
    characterParam = apvts.getRawParameterValue ("character");
    rideParam = apvts.getRawParameterValue ("ride");
    memoryParam = apvts.getRawParameterValue ("memory");
    mixParam = apvts.getRawParameterValue ("mix");
    reverbParam = apvts.getRawParameterValue ("reverb");
    delayParam = apvts.getRawParameterValue ("delay");
    outputParam = apvts.getRawParameterValue ("output");
    modelParam = apvts.getRawParameterValue ("model");
    reverbPresetParam = apvts.getRawParameterValue ("reverbPreset");
    delayPresetParam = apvts.getRawParameterValue ("delayPreset");
    presetParam = apvts.getRawParameterValue ("preset");
    learnParam = apvts.getRawParameterValue ("learn");
    bypassParam = apvts.getRawParameterValue ("bypass");
}

juce::AudioProcessorValueTreeState::ParameterLayout
MagicMicProcessor::createParameterLayout()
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

    knob ("input", "Input", 50.0f);
    knob ("drive", "Drive", 35.0f);
    knob ("body", "Body", 50.0f);
    knob ("air", "Air", 50.0f);
    knob ("deess", "De-Ess", 30.0f);
    knob ("character", "Character", 50.0f);
    knob ("ride", "Gain Ride", 25.0f);
    knob ("memory", "Voice Memory", 50.0f);
    knob ("mix", "FX Mix", 25.0f);
    knob ("reverb", "Reverb", 20.0f);
    knob ("delay", "Delay", 15.0f);
    knob ("output", "Output", 50.0f);

    // Mic model - the USER picks this; LEARN and presets never touch it.
    // Voicings are "in the character of" the named mics (see header).
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("model", 1), "Mic Model",
        juce::StringArray { "GUTTA Character", "GUTTA Crown Forward",
                            "GUTTA Crown Neutral", "GUTTA Crown Gentle" }, 0));

    // Built-in space presets (BLUEPRINT section 4).
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("reverbPreset", 1), "Reverb Preset",
        juce::StringArray { "GUTTA Bedroom", "GUTTA Crown Plate",
                            "GUTTA Velvet Hall", "GUTTA Trap Room" }, 0));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("delayPreset", 1), "Delay Preset",
        juce::StringArray { "GUTTA Trap Slap", "GUTTA Pimp Echo",
                            "GUTTA King Delay", "GUTTA Still Here Echo" }, 0));

    // GUTTA main presets (BLUEPRINT section 4 - exact names, exact order).
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("preset", 1), "Preset",
        juce::StringArray { "GUTTA Sweet Spot", "GUTTA Trap King",
                            "GUTTA Pimp Talk", "The King Is Back",
                            "GUTTA I'm Still Here" }, 0));

    // A-B compare: A = mine (the user's current sound), B = pro (the
    // learned / preset sound). Default A.
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("ab", 1), "A-B",
        juce::StringArray { "A (Mine)", "B (Pro)" }, 0));

    // Learn (crown standard): press it, play the vocal, it sets itself.
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("learn", 1), "Learn", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false));

    return { params.begin(), params.end() };
}

//==============================================================================
// GUTTA presets. Distinct knob sets per preset; the mic MODEL is never
// touched (the user picks the model - LEARN and presets tune around it).
// The preset choice and the knob values are plain APVTS state, so a
// preset survives reload. LEARN still works afterwards: a later
// finalizeLearn writes its learned values over the preset.
void MagicMicProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, 4, index);
    cancelLearnGlide();

    // Direct setValueNotifyingHost writes (convertTo0to1), the same
    // mechanism the earlier house build's applyPreset / finalizeLearn use.
    auto setParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };

    // Order: input, drive, body, air, deess, character, ride,
    // mix, reverb, delay, output. (VOICE MEMORY is the user's own
    // learn-speed preference - presets never touch it.)
    if (index == 1)       // GUTTA Trap King - trap, hard, punchy
    {
        setParam ("input", 55.0f);  setParam ("drive", 55.0f);
        setParam ("body", 60.0f);   setParam ("air", 55.0f);
        setParam ("deess", 35.0f);  setParam ("character", 60.0f);
        setParam ("ride", 40.0f);   setParam ("mix", 30.0f);
        setParam ("reverb", 25.0f); setParam ("delay", 20.0f);
        setParam ("output", 55.0f);
        setParam ("reverbPreset", 3.0f);  // GUTTA Trap Room
        setParam ("delayPreset", 0.0f);   // GUTTA Trap Slap
    }
    else if (index == 2)  // GUTTA Pimp Talk - R&B, smooth, slick
    {
        setParam ("input", 50.0f);  setParam ("drive", 25.0f);
        setParam ("body", 55.0f);   setParam ("air", 40.0f);
        setParam ("deess", 45.0f);  setParam ("character", 35.0f);
        setParam ("ride", 30.0f);   setParam ("mix", 35.0f);
        setParam ("reverb", 35.0f); setParam ("delay", 25.0f);
        setParam ("output", 50.0f);
        setParam ("reverbPreset", 2.0f);  // GUTTA Velvet Hall
        setParam ("delayPreset", 1.0f);   // GUTTA Pimp Echo
    }
    else if (index == 3)  // The King Is Back - bold, loud, front-and-centre
    {
        setParam ("input", 55.0f);  setParam ("drive", 50.0f);
        setParam ("body", 55.0f);   setParam ("air", 60.0f);
        setParam ("deess", 30.0f);  setParam ("character", 70.0f);
        setParam ("ride", 45.0f);   setParam ("mix", 28.0f);
        setParam ("reverb", 22.0f); setParam ("delay", 18.0f);
        setParam ("output", 58.0f);
        setParam ("reverbPreset", 1.0f);  // GUTTA Crown Plate
        setParam ("delayPreset", 2.0f);   // GUTTA King Delay
    }
    else if (index == 4)  // GUTTA I'm Still Here - present, confident
    {
        setParam ("input", 50.0f);  setParam ("drive", 40.0f);
        setParam ("body", 48.0f);   setParam ("air", 52.0f);
        setParam ("deess", 38.0f);  setParam ("character", 55.0f);
        setParam ("ride", 35.0f);   setParam ("mix", 30.0f);
        setParam ("reverb", 28.0f); setParam ("delay", 22.0f);
        setParam ("output", 52.0f);
        setParam ("reverbPreset", 1.0f);  // GUTTA Crown Plate
        setParam ("delayPreset", 3.0f);   // GUTTA Still Here Echo
    }
    else                  // GUTTA Sweet Spot (default factory sweet spot)
    {
        setParam ("input", 50.0f);  setParam ("drive", 35.0f);
        setParam ("body", 50.0f);   setParam ("air", 50.0f);
        setParam ("deess", 30.0f);  setParam ("character", 50.0f);
        setParam ("ride", 25.0f);   setParam ("mix", 25.0f);
        setParam ("reverb", 20.0f); setParam ("delay", 15.0f);
        setParam ("output", 50.0f);
        setParam ("reverbPreset", 0.0f);  // GUTTA Bedroom
        setParam ("delayPreset", 0.0f);   // GUTTA Trap Slap
    }
}

//==============================================================================
// A-B compare (house applyAB pattern). B is the pro sound, A is the
// user's own sound. Switching to B snapshots ALL current knob values
// first, so switching back to A restores them exactly - neither set is
// ever lost while switching in-session. The snapshot itself is
// runtime-only; the stored LEARN values DO persist (voice memory), so
// B still recalls the learned sound after a reload.
void MagicMicProcessor::applyAB (int index)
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
        // Snapshot ALL current knob values first.
        abSnapshot.input = getParam ("input");
        abSnapshot.drive = getParam ("drive");
        abSnapshot.body = getParam ("body");
        abSnapshot.air = getParam ("air");
        abSnapshot.deess = getParam ("deess");
        abSnapshot.character = getParam ("character");
        abSnapshot.ride = getParam ("ride");
        abSnapshot.memory = getParam ("memory");
        abSnapshot.mix = getParam ("mix");
        abSnapshot.reverb = getParam ("reverb");
        abSnapshot.delay = getParam ("delay");
        abSnapshot.output = getParam ("output");
        abSnapshot.reverbPreset = (int) std::round (getParam ("reverbPreset"));
        abSnapshot.delayPreset = (int) std::round (getParam ("delayPreset"));
        abSnapshot.valid = true;

        if (learnStatus.load (std::memory_order_relaxed) == 2 && hasLearnedValues)
        {
            // A pass has landed: B is the stored LEARN values (voice
            // memory - the knobs as LEARN set them, even if the user
            // has tweaked them since). Input / character / ride / model
            // stay as the user has them - LEARN never owned those here.
            setParam ("drive", learnedValues.drive);
            setParam ("body", learnedValues.body);
            setParam ("air", learnedValues.air);
            setParam ("deess", learnedValues.deess);
            setParam ("output", learnedValues.output);
            setParam ("reverb", learnedValues.reverb);
            setParam ("delay", learnedValues.delay);
            setParam ("mix", learnedValues.mix);
            currentBoxiness = learnedValues.boxiness;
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
        setParam ("input", abSnapshot.input);
        setParam ("drive", abSnapshot.drive);
        setParam ("body", abSnapshot.body);
        setParam ("air", abSnapshot.air);
        setParam ("deess", abSnapshot.deess);
        setParam ("character", abSnapshot.character);
        setParam ("ride", abSnapshot.ride);
        setParam ("memory", abSnapshot.memory);
        setParam ("mix", abSnapshot.mix);
        setParam ("reverb", abSnapshot.reverb);
        setParam ("delay", abSnapshot.delay);
        setParam ("output", abSnapshot.output);
        setParam ("reverbPreset", (float) abSnapshot.reverbPreset);
        setParam ("delayPreset", (float) abSnapshot.delayPreset);
    }
}

//==============================================================================
// Model character EQ - original voicings "in the character of" the
// named mics, from their published traits. Never a claim to BE the mic.
//   TLM 103 character: +4 dB high shelf at 5 kHz (its documented
//     presence lift), no low peak - a clean, present condenser voicing.
//   Atlantis (FC-387) character: a low peak around 75 Hz plus a
//     voicing tilt - Forward brighter, Neutral flat-ish, Gentle softer
//     on top (its three documented voicings).
void MagicMicProcessor::updateModelEq (int modelIndex)
{
    float lowPeakDb = 0.0f, highShelfDb = 0.0f;

    switch (juce::jlimit (0, 3, modelIndex))
    {
        case 1:  lowPeakDb = 2.5f; highShelfDb = 2.5f;  break; // Atlantis Forward
        case 2:  lowPeakDb = 2.0f; highShelfDb = 0.5f;  break; // Atlantis Neutral
        case 3:  lowPeakDb = 2.0f; highShelfDb = -2.0f; break; // Atlantis Gentle
        default: lowPeakDb = 0.0f; highShelfDb = 4.0f;  break; // TLM 103 Character
    }

    setFilterCoeffs (*modelLowPeakFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 75.0, 0.8, juce::Decibels::decibelsToGain (lowPeakDb)));

    setFilterCoeffs (*modelHighShelfFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 5000.0, 0.7, juce::Decibels::decibelsToGain (highShelfDb)));
}

// De-box: a peak cut centred ~320 Hz in the 200-500 Hz box band. Depth
// is the learned boxiness (0..1) times 6 dB, also nudged by the BODY
// knob (turning BODY up asks for a touch more de-box so the added
// weight does not turn to mud): +0.04 dB per BODY point over 50,
// clamped so the total cut never exceeds 8 dB.
void MagicMicProcessor::updateDebox (float bodyPoints)
{
    const float depthDb = juce::jlimit (0.0f, 8.0f,
        currentBoxiness * 6.0f + juce::jmax (0.0f, (bodyPoints - 50.0f) * 0.04f));

    setFilterCoeffs (*deboxFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 320.0, 0.9, juce::Decibels::decibelsToGain (-depthDb)));
}

void MagicMicProcessor::updateBodyAir (float bodyPoints, float airPoints)
{
    setFilterCoeffs (*bodyShelfFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (
            currentSampleRate, 150.0, 0.7,
            juce::Decibels::decibelsToGain ((bodyPoints - 50.0f) * 0.12f)));

    setFilterCoeffs (*airShelfFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 10000.0, 0.7,
            juce::Decibels::decibelsToGain ((airPoints - 50.0f) * 0.14f)));
}

//==============================================================================
// CHARACTER tilt EQ (house Run #48 pattern, BLUEPRINT section 3:
// one-touch Character knob). Exact mapping - t = -1 at 0, 0 at 50,
// +1 at 100:
//   0   (intimate): +2 dB low shelf @ 200 Hz, -2 dB high shelf @ 6 kHz
//   50  (neutral): both shelves exactly 0 dB - perfectly flat
//   100 (big stage): -2 dB low, +2 dB high - open and present
// A separate downstream stage; it never writes any other knob's value.
void MagicMicProcessor::updateCharacterTilt (float character)
{
    const float t = juce::jlimit (-1.0f, 1.0f, (character - 50.0f) / 50.0f);
    const float lowDb = -2.0f * t;
    const float highDb = 2.0f * t;

    setFilterCoeffs (*charTiltLowFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (
            currentSampleRate, 200.0, 0.7, juce::Decibels::decibelsToGain (lowDb)));

    setFilterCoeffs (*charTiltHighFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 6000.0, 0.7, juce::Decibels::decibelsToGain (highDb)));
}

//==============================================================================
// Reverb parameters per preset (pro-recipe settings, BLUEPRINT section
// 5: short plate ~1.0 s class, filtered, mix set by the REVERB knob -
// the dsp::Reverb runs fully wet here, dryLevel 0, and the FX bus
// scaling in processBlock applies the knob amounts).
//   GUTTA Bedroom: small room, short and intimate, more damping.
//   GUTTA Crown Plate: medium plate, ~1.0 s class, brighter.
//   GUTTA Velvet Hall: large, smooth, dark-ish hall.
//   GUTTA Trap Room: medium room, tighter, trap-space character.
void MagicMicProcessor::updateReverbParams (int presetIndex)
{
    juce::dsp::Reverb::Parameters p;
    p.freezeMode = 0.0f;
    p.dryLevel = 0.0f;
    p.wetLevel = 1.0f;

    switch (juce::jlimit (0, 3, presetIndex))
    {
        case 1:  p.roomSize = 0.55f; p.damping = 0.40f; p.width = 1.0f; break; // Crown Plate
        case 2:  p.roomSize = 0.85f; p.damping = 0.30f; p.width = 1.0f; break; // Velvet Hall
        case 3:  p.roomSize = 0.45f; p.damping = 0.50f; p.width = 0.9f; break; // Trap Room
        default: p.roomSize = 0.30f; p.damping = 0.60f; p.width = 0.7f; break; // Bedroom
    }
    reverb.setParameters (p);
}

//==============================================================================
// Learn (house chassis machinery, Magic Mic bands).
//
// While armed, every block of the (trimmed, soft-clipped) input is
// integrated into a whole-pass measurement: the long-term body / box /
// presence / sibilance balance from the analysis bank, and - over the
// same signal blocks (silence below -60 dBFS RMS is skipped entirely,
// so gaps do not drag the numbers; the -0.691 LU offset is the family's
// documented approximation) - the loudness and band balance of the
// finished OUTPUT, which is what finalizeLearn steers by.
//
// The pass ends on its own: 3.0 s of signal auto-finishes it while the
// track keeps playing, the host transport stopping finishes it, 3 s of
// silence after signal finishes it, and 10 s of dead air with nothing
// heard reports TOO SHORT - LEARN can never hang on gold forever.
void MagicMicProcessor::resetLearnAccumulators()
{
    for (auto& sum : learnBandSum)
        sum = 0.0;
    learnOverallSum = 0.0;
    learnSignalSamples = 0.0;
    for (auto& sum : learnOutBandSum)
        sum = 0.0;
    learnOutputSum = 0.0;
    learnOutputSamples = 0.0;
    learnElapsedSeconds.store (0.0f, std::memory_order_relaxed);
}

void MagicMicProcessor::updateLearn (double overallBlockMs,
                                     const double bandBlockMs[4], int numSamples)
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
        captureLearnBaselineIfNeeded();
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
        else if (overallBlockMs > 1.0e-6)   // signal only (above -60 dBFS RMS)
        {
            learnSilenceSeconds = 0.0;
            learnSignalSamples += (double) numSamples;
            learnOverallSum += overallBlockMs * (double) numSamples;
            for (int b = 0; b < 4; ++b)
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

//==============================================================================
// LEARN baseline capture (BLUEPRINT section 3, clarified 2026-12-03):
// the caps in finalizeLearn are ABSOLUTE from the values in place
// when LEARN was first pressed. The baseline is captured on the
// rising edge of a press; it re-anchors only when the knobs no
// longer hold the last LEARN result - i.e. the user, a preset or an
// A-B flip has made a new sound since, and that new sound is the
// user's sound the next pass must be capped from. Repeat presses on
// an untouched learned state keep the ORIGINAL baseline, so they
// refine inside the same window and can never stack past it.
MagicMicProcessor::LearnBaseline
MagicMicProcessor::learnBaselineForPreset (int presetIndex)
{
    // The 8 LEARN knobs of each factory preset, mirroring applyPreset
    // exactly (input/character/ride/memory are not LEARN knobs).
    LearnBaseline b;
    switch (juce::jlimit (0, 4, presetIndex))
    {
        case 1:  // GUTTA Trap King
            b.drive = 55.0f; b.body = 60.0f; b.air = 55.0f; b.deess = 35.0f;
            b.output = 55.0f; b.reverb = 25.0f; b.delay = 20.0f; b.mix = 30.0f;
            break;
        case 2:  // GUTTA Pimp Talk
            b.drive = 25.0f; b.body = 55.0f; b.air = 40.0f; b.deess = 45.0f;
            b.output = 50.0f; b.reverb = 35.0f; b.delay = 25.0f; b.mix = 35.0f;
            break;
        case 3:  // The King Is Back
            b.drive = 50.0f; b.body = 55.0f; b.air = 60.0f; b.deess = 30.0f;
            b.output = 58.0f; b.reverb = 22.0f; b.delay = 18.0f; b.mix = 28.0f;
            break;
        case 4:  // GUTTA I'm Still Here
            b.drive = 40.0f; b.body = 48.0f; b.air = 52.0f; b.deess = 38.0f;
            b.output = 52.0f; b.reverb = 28.0f; b.delay = 22.0f; b.mix = 30.0f;
            break;
        default: // GUTTA Sweet Spot
            b.drive = 35.0f; b.body = 50.0f; b.air = 50.0f; b.deess = 30.0f;
            b.output = 50.0f; b.reverb = 20.0f; b.delay = 15.0f; b.mix = 25.0f;
            break;
    }
    b.valid = true;
    return b;
}

void MagicMicProcessor::captureLearnBaselineIfNeeded()
{
    auto cur = [this] (const char* id)
    {
        return apvts.getRawParameterValue (id)->load (std::memory_order_relaxed);
    };

    // Legacy state (learned values restored, no baseline - see
    // setStateInformation): anchor on the preset's factory defaults,
    // never on the restored values themselves, which may be a v4-era
    // stacked mash the caps exist to repair.
    if (! learnBaseline.valid && hasLearnedValues)
    {
        learnBaseline = learnBaselineForPreset (
            (int) std::round (cur ("preset")));
        learnBaselineLegacy = true;
        learnBaselineLegacyPreset = (int) std::round (cur ("preset"));
        return;
    }

    // A synthesised legacy anchor is IMMUNE to the re-anchor rule
    // below until a pass has landed under it: the restored knobs
    // legitimately differ from the stored learned values (a knob
    // touched after learning, in the old build), and re-anchoring
    // here would anchor on the very mash the anchor exists to
    // repair. A preset change re-synthesises for the new preset.
    if (learnBaselineLegacy)
    {
        const int presetNow = (int) std::round (cur ("preset"));
        if (presetNow != learnBaselineLegacyPreset)
        {
            learnBaseline = learnBaselineForPreset (presetNow);
            learnBaselineLegacyPreset = presetNow;
        }
        return;
    }

    bool reanchor = ! learnBaseline.valid;
    if (! reanchor && hasLearnedValues)
    {
        reanchor = std::abs (cur ("drive")  - learnedValues.drive)  > 1.0f
                || std::abs (cur ("body")   - learnedValues.body)   > 1.0f
                || std::abs (cur ("air")    - learnedValues.air)    > 1.0f
                || std::abs (cur ("deess")  - learnedValues.deess)  > 1.0f
                || std::abs (cur ("output") - learnedValues.output) > 1.0f
                || std::abs (cur ("reverb") - learnedValues.reverb) > 1.0f
                || std::abs (cur ("delay")  - learnedValues.delay)  > 1.0f
                || std::abs (cur ("mix")    - learnedValues.mix)    > 1.0f;
    }

    if (reanchor)
    {
        learnBaseline.drive  = cur ("drive");
        learnBaseline.body   = cur ("body");
        learnBaseline.air    = cur ("air");
        learnBaseline.deess  = cur ("deess");
        learnBaseline.output = cur ("output");
        learnBaseline.reverb = cur ("reverb");
        learnBaseline.delay  = cur ("delay");
        learnBaseline.mix    = cur ("mix");
        learnBaseline.valid  = true;
    }
}

void MagicMicProcessor::turnLearnToggleOff()
{
    if (auto* learnParameter = apvts.getParameter ("learn"))
        if (learnParameter->getValue() > 0.5f)
            learnParameter->setValueNotifyingHost (0.0f);
}

void MagicMicProcessor::startLearnGlide (const char* id, float to01)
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

void MagicMicProcessor::stepLearnGlide()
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

void MagicMicProcessor::cancelLearnGlide()
{
    learnGlideCount = 0;
    learnGlideStepsLeft = 0;
}

void MagicMicProcessor::finalizeLearn (bool applyResults)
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

    // ROOT-CAUSE FIX (2026-12-03 host-route triage): every LEARN error
    // term used to be computed from the pre-chain INPUT measurement
    // while the corrections land on the post-chain sound. The input
    // never changes when a knob moves, so each new pass re-applied the
    // full correction on top of the last one - repeated passes walked
    // OUTPUT +7.2 points at a time straight through the -14 target
    // (measured: -16.16 -> -14.04 -> -12.65 LUFS over passes 3-5) and
    // walked BODY the same way. The loudness and band-balance errors
    // are now measured at the chain OUTPUT over the same signal-gated
    // blocks, so a pass sees the result of the previous pass and LEARN
    // converges on the target instead of walking. Boxiness below
    // stays input-referenced on purpose: it is a property of the mic
    // itself, it is ASSIGNED (not nudged), and measuring it at the
    // output would fight the de-box stage's own correction.
    const bool haveOutput = learnOutputSamples > 0.0;
    const double outOverallAvg = haveOutput ? learnOutputSum / learnOutputSamples
                                            : overallAvg;
    const float measured = (float) (10.0 * std::log10 (juce::jmax (outOverallAvg, 1.0e-12)) - 0.691);
    learnMeasuredLufs.store (measured, std::memory_order_relaxed);

    // Band balance relative to the overall level (dB), at the input
    // (boxiness) and at the output (the steering terms).
    auto relDb = [this, overallAvg] (int b)
    {
        const double bandAvg = learnBandSum[b] / learnSignalSamples;
        return (float) (10.0 * std::log10 (juce::jmax (bandAvg, 1.0e-12))
                      - 10.0 * std::log10 (juce::jmax (overallAvg, 1.0e-12)));
    };
    auto outRelDb = [this, outOverallAvg, haveOutput] (int b)
    {
        if (! haveOutput)
            return 0.0f;
        const double bandAvg = learnOutBandSum[b] / learnOutputSamples;
        return (float) (10.0 * std::log10 (juce::jmax (bandAvg, 1.0e-12))
                      - 10.0 * std::log10 (juce::jmax (outOverallAvg, 1.0e-12)));
    };
    const float boxRel = relDb (1);    // 200-500 Hz, at the input
    const float bodyRel = haveOutput ? outRelDb (0) : relDb (0);   // 100-250 Hz
    const float presRel = haveOutput ? outRelDb (2) : relDb (2);   // 5-10 kHz
    const float sibRel  = haveOutput ? outRelDb (3) : relDb (3);   // 6-9 kHz

    // Measured boxiness of THIS input mic: how prominent the 200-500 Hz
    // box band is against the whole voice. A bandpass band at -12 dB
    // relative reads clean (0); at -4 dB relative it reads fully boxy (1).
    const float measuredBoxiness = juce::jlimit (0.0f, 1.0f, (boxRel + 12.0f) / 8.0f);

    auto cur = [this] (const char* id)
    {
        return apvts.getRawParameterValue (id)->load (std::memory_order_relaxed);
    };
    // Per-pass steering cap: one pass never ASKS for more than +/-20
    // points from the current knob. The binding cap is the ABSOLUTE
    // one applied after the voice-memory blend below: +/-20 points
    // (OUTPUT: +/-5 dB) from the pre-LEARN baseline, so repeat
    // presses cannot stack (BLUEPRINT section 3, clarified
    // 2026-12-03 - see captureLearnBaselineIfNeeded).
    auto cap20 = [] (float current, float target)
    {
        return juce::jlimit (0.0f, 100.0f,
            juce::jlimit (current - 20.0f, current + 20.0f, target));
    };

    // --- Fresh measurement targets --------------------------------------
    // Loudness: OUTPUT takes the track the rest of the way to the -14
    // LUFS house target, capped at +/-4.5 dB (OUTPUT is 0.36 dB/point).
    const float gainNeededDb = juce::jlimit (-4.5f, 4.5f, learnTargetLufs - measured);
    const float freshOutput = cap20 (cur ("output"), cur ("output") + gainNeededDb / 0.36f);

    // DRIVE follows the loudness need gently (a quiet take gets a touch
    // more grit to reach the pocket, a hot one eases off).
    const float freshDrive = cap20 (cur ("drive"), cur ("drive") + gainNeededDb * 1.5f);

    // BODY: nudge the 100-250 Hz band toward the house balance (-9 dB rel).
    const float freshBody = cap20 (cur ("body"),
        cur ("body") + juce::jlimit (-20.0f, 20.0f, (-9.0f - bodyRel) * 2.0f));

    // AIR: nudge the 5-10 kHz presence toward the house balance (-14 dB rel).
    const float freshAir = cap20 (cur ("air"),
        cur ("air") + juce::jlimit (-20.0f, 20.0f, (-14.0f - presRel) * 2.0f));

    // DE-ESS: sibilance above the -16 dB rel house line asks for more
    // smoothing; well under it, the de-esser can relax a little.
    const float freshDeess = cap20 (cur ("deess"),
        cur ("deess") + juce::jlimit (-20.0f, 20.0f, (sibRel + 16.0f) * 2.5f));

    // Space knobs nudge halfway toward the sweet spot (20 / 15 / 25).
    const float freshReverb = cur ("reverb") + (20.0f - cur ("reverb")) * 0.5f;
    const float freshDelay = cur ("delay") + (15.0f - cur ("delay")) * 0.5f;
    const float freshMix = cur ("mix") + (25.0f - cur ("mix")) * 0.5f;

    // --- Voice memory blend (BLUEPRINT section 3) -----------------------
    // A LEARN pass never starts from scratch once a signature exists:
    // the fresh measurement is blended with the stored values, weighted
    // by the VOICE MEMORY knob - new-measurement weight =
    // 0.25 + 0.65 * (memory / 100), so a high memory setting trusts the
    // new take more, a low one holds the signature steady. First pass
    // (no stored values): the fresh measurement lands as-is.
    float newDrive = freshDrive, newBody = freshBody, newAir = freshAir,
          newDeess = freshDeess, newOutput = freshOutput,
          newReverb = freshReverb, newDelay = freshDelay, newMix = freshMix;
    float newBoxiness = measuredBoxiness;

    if (hasLearnedValues)
    {
        const float w = 0.25f + 0.65f * (cur ("memory") / 100.0f);
        newDrive = w * freshDrive + (1.0f - w) * learnedValues.drive;
        newBody = w * freshBody + (1.0f - w) * learnedValues.body;
        newAir = w * freshAir + (1.0f - w) * learnedValues.air;
        newDeess = w * freshDeess + (1.0f - w) * learnedValues.deess;
        newOutput = w * freshOutput + (1.0f - w) * learnedValues.output;
        newReverb = w * freshReverb + (1.0f - w) * learnedValues.reverb;
        newDelay = w * freshDelay + (1.0f - w) * learnedValues.delay;
        newMix = w * freshMix + (1.0f - w) * learnedValues.mix;
        newBoxiness = w * measuredBoxiness + (1.0f - w) * learnedValues.boxiness;
    }

    // ABSOLUTE CAPS (BLUEPRINT section 3, clarified 2026-12-03):
    // whatever the steering and the memory blend produced, the
    // landed values - and the stored signature - stay within +/-20
    // points of the pre-LEARN baseline on every knob, and OUTPUT
    // stays within +/-5 dB of its baseline (5 / 0.36 points). This
    // is the fix for the v4 "mashing it" walk: the per-press cap20
    // above let every press re-apply a near-full correction because
    // the band errors barely respond inside one pass (MMCaps harness
    // on v4 code: BODY -42.9, AIR +32.0, DE-ESS -34.8, OUTPUT +14.7
    // points after 3 presses; on Gutta's material BODY hit 91.3 and
    // OUTPUT 93.2, slamming the limiter so the other knobs felt
    // dead). Repeat presses now converge inside one fixed window.
    if (learnBaseline.valid)
    {
        auto capAbs = [] (float base, float v)
        {
            return juce::jlimit (0.0f, 100.0f,
                                 juce::jlimit (base - 20.0f, base + 20.0f, v));
        };
        newDrive  = capAbs (learnBaseline.drive,  newDrive);
        newBody   = capAbs (learnBaseline.body,   newBody);
        newAir    = capAbs (learnBaseline.air,    newAir);
        newDeess  = capAbs (learnBaseline.deess,  newDeess);
        newReverb = capAbs (learnBaseline.reverb, newReverb);
        newDelay  = capAbs (learnBaseline.delay,  newDelay);
        newMix    = capAbs (learnBaseline.mix,    newMix);
        const float outDbCapPoints = 5.0f / 0.36f;   // +/-5 dB in OUTPUT points
        newOutput = juce::jlimit (0.0f, 100.0f,
            juce::jlimit (learnBaseline.output - outDbCapPoints,
                          learnBaseline.output + outDbCapPoints, newOutput));
    }

    // Store the signature (persisted by getStateInformation), so the
    // next pass - this session or after a reload - refines from it.
    learnedValues.drive = newDrive;
    learnedValues.body = newBody;
    learnedValues.air = newAir;
    learnedValues.deess = newDeess;
    learnedValues.output = newOutput;
    learnedValues.reverb = newReverb;
    learnedValues.delay = newDelay;
    learnedValues.mix = newMix;
    learnedValues.boxiness = newBoxiness;
    learnedValues.passes += 1;
    hasLearnedValues = true;
    // A pass has now landed under the (possibly synthesised legacy)
    // anchor, and the landed values are inside its window: normal
    // re-anchor rules resume from here.
    learnBaselineLegacy = false;
    currentBoxiness = newBoxiness;
    lastDeboxBody = -999.0f; // force the de-box coefficients to re-cut

    // Glide the knobs to the learned values (house Run #46 pattern) -
    // the gold numbers count to the new values in front of the user.
    // LEARN NEVER changes the model.
    auto glideParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            startLearnGlide (id, p->convertTo0to1 (value));
    };
    glideParam ("drive", newDrive);
    glideParam ("body", newBody);
    glideParam ("air", newAir);
    glideParam ("deess", newDeess);
    glideParam ("output", newOutput);
    glideParam ("reverb", newReverb);
    glideParam ("delay", newDelay);
    glideParam ("mix", newMix);

    learnGlideStepsLeft = kLearnGlideSteps;
    learnStatus.store (2, std::memory_order_relaxed);
    turnLearnToggleOff();
}

//==============================================================================
void MagicMicProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    cancelLearnGlide();

    // This chain reports ZERO latency, honestly: every stage is IIR or
    // per-sample (no lookahead, no FFT in the audio path - the spectrum
    // and LEARN analysis run on copies and never delay the signal), and
    // the reverb/delay are a PARALLEL FX bus mixed under the dry voice,
    // so the dry path the host must time-align is undelayed. Reporting
    // anything else would pull the vocal out of time in LUNA
    // (BLUEPRINT section 3: report the TRUE latency).
    setLatencySamples (0);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels = static_cast<juce::uint32> (getTotalNumOutputChannels());

    for (auto* chain : { &modelLowPeakFilter, &modelHighShelfFilter,
                         &deboxFilter, &bodyShelfFilter, &deessFilter,
                         &deessBandFilter, &airShelfFilter,
                         &charTiltLowFilter, &charTiltHighFilter })
    {
        chain->prepare (spec);
        chain->reset();
    }

    // De-ess sidechain band: 6.5 kHz bandpass, fixed at prepare.
    *deessBandFilter.state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 6500.0, 0.8);
    deessFilter.reset();
    deessGrDb = 0.0f;
    lastDeessGainDb = 999.0f;

    // Learn analysis bank: bandpass splits for body (100-250 Hz),
    // box (200-500 Hz), presence (5-10 kHz), sibilance (6-9 kHz),
    // run over an input copy.
    *learnFilters[0].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 170.0, 0.6);
    *learnFilters[1].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 320.0, 0.7);
    *learnFilters[2].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 7000.0, 0.45);
    *learnFilters[3].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 7500.0, 1.0);

    for (auto& chain : learnFilters)
    {
        chain.prepare (spec);
        chain.reset();
    }

    // Output analysis bank: identical splits, fed with the finished
    // (post-limiter) signal at the end of processBlock while a pass
    // is armed - see finalizeLearn for why the steering terms are
    // output-referenced.
    *learnOutFilters[0].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 170.0, 0.6);
    *learnOutFilters[1].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 320.0, 0.7);
    *learnOutFilters[2].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 7000.0, 0.45);
    *learnOutFilters[3].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 7500.0, 1.0);

    for (auto& chain : learnOutFilters)
    {
        chain.prepare (spec);
        chain.reset();
    }

    // Spectrum analysis bank: 8 bandpass filters at the editor's band
    // centres (same centres the house EQ panel draws).
    static constexpr float bandCentreHz[8] = { 65.0f, 135.0f, 265.0f, 525.0f,
                                               1050.0f, 2100.0f, 4200.0f, 12000.0f };
    for (int b = 0; b < 8; ++b)
    {
        *spectrumFilters[b].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
            sampleRate, bandCentreHz[b], 1.0);
        spectrumFilters[b].prepare (spec);
        spectrumFilters[b].reset();
        spectrumSmooth[b] = -70.0f;
        spectrumBandDb[b].store (-70.0f, std::memory_order_relaxed);
    }

    // Parallel FX: reverb (fully wet internally; the bus applies the
    // knob amounts) and the feedback delay line (2 s max, stereo).
    reverb.prepare (spec);
    reverb.reset();
    lastReverbPreset = -1; // force parameter push on first block

    const int maxDelaySamples = (int) std::ceil (sampleRate * 2.0) + 4;
    for (int ch = 0; ch < 2; ++ch)
    {
        delayLine[ch].assign ((size_t) maxDelaySamples, 0.0f);
        delayLpState[ch] = 0.0f;
    }
    delayWritePos = 0;
    delaySamplesSmooth = (float) (0.321 * sampleRate); // 321 ms fallback

    // Scratch buffers sized generously (8192 samples), not exactly to
    // the prepare block size (house Run #45 lesson: LUNA can hand a
    // bigger block when the chain changes). FX processing chunks
    // through these, so any block size is covered.
    scratchBuffer.setSize (getTotalNumOutputChannels(), fxChunkSize);
    scratchBuffer.clear();
    fxReverbBuffer.setSize (getTotalNumOutputChannels(), fxChunkSize);
    fxReverbBuffer.clear();
    fxDelayBuffer.setSize (getTotalNumOutputChannels(), fxChunkSize);
    fxDelayBuffer.clear();

    inputGainSmooth.reset (sampleRate, 0.02);
    outputGainSmooth.reset (sampleRate, 0.02);
    inputGainSmooth.setCurrentAndTargetValue (1.0f);
    outputGainSmooth.setCurrentAndTargetValue (1.0f);

    limiterEnvelope = 0.0f;
    limiterGain = 1.0f;

    // Park the Gain Ride at unity with its follower on target.
    rideGainSmooth.reset (sampleRate, 0.10);
    rideGainSmooth.setCurrentAndTargetValue (1.0f);
    rideLevelDb = rideTargetDb;

    // Force coefficient updates on the first block.
    lastModel = -1;
    lastBody = -999.0f;
    lastAir = -999.0f;
    lastCharacter = -1.0f;
    lastDeboxBody = -999.0f;

    learnSilenceSeconds = 0.0;
    wasBypassed = false;

    // Any pass in progress is dropped; a landed result lives in the
    // parameter values themselves, so nothing else needs restoring.
    // LEARN survives re-prepare: learnedValues / currentBoxiness are
    // members and are NOT reset here.
    resetLearnAccumulators();
    learnArmed = false;
    learnPrevParam = learnParam->load (std::memory_order_relaxed) > 0.5f;
    learnWasPlaying = true;
    if (learnStatus.load (std::memory_order_relaxed) == 1)
        learnStatus.store (0, std::memory_order_relaxed);

    prepared = true;
}

void MagicMicProcessor::releaseResources() {}

bool MagicMicProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Stereo vocal bus only, by design - same proven layout as the
    // family (no extra sidechain bus).
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================
void MagicMicProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                      juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const auto numChannels = juce::jmin (2, buffer.getNumChannels());
    const auto numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    // Never process before prepareToPlay: the scratch/FX buffers are
    // sized there (the Element chassis segfaulted on this route -
    // a host flush/scan call before prepare must be a safe no-op).
    if (! prepared)
        return;

    stepLearnGlide();

    const bool bypassed = bypassParam->load (std::memory_order_relaxed) > 0.5f;

    if (bypassed)
    {
        // Flush the wet state once, on bypass entry (house Run #45
        // pattern), so the chain comes back clean: delay line cleared,
        // reverb reset, ride parked, de-ess released.
        if (! wasBypassed)
        {
            for (auto& line : delayLine)
                std::fill (line.begin(), line.end(), 0.0f);
            delayLpState[0] = delayLpState[1] = 0.0f;
            reverb.reset();
            limiterEnvelope = 0.0f;
            limiterGain = 1.0f;
            deessGrDb = 0.0f;
            rideLevelDb = rideTargetDb;
            rideGainSmooth.setCurrentAndTargetValue (1.0f);
            wasBypassed = true;
        }

        // The spectrum stays alive on the raw input while bypassed.
        feedSpectrum (buffer, numChannels, numSamples);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto peak = buffer.getMagnitude (ch, 0, numSamples);
            inputLevel[ch].store (peak, std::memory_order_relaxed);
            outputLevel[ch].store (peak, std::memory_order_relaxed);
        }
        return;
    }

    wasBypassed = false;

    //--------------------------------------------------------------------------
    // 1. Input trim ((input-50) * 0.48 dB, smoothed ramp), then the tanh
    //    soft clip - hot inputs ease into the sweet spot.
    {
        const auto target = juce::Decibels::decibelsToGain (
            (inputParam->load (std::memory_order_relaxed) - 50.0f) * 0.48f);
        const auto start = inputGainSmooth.getCurrentValue();
        inputGainSmooth.setTargetValue (target);
        const auto end = inputGainSmooth.skip (numSamples);
        buffer.applyGainRamp (0, numSamples, start, end);
    }

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* data = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
            data[i] = softClipInput (data[i]);

        inputLevel[ch].store (buffer.getMagnitude (ch, 0, numSamples),
                              std::memory_order_relaxed);
    }

    //--------------------------------------------------------------------------
    // Live spectrum (analysis bank on a copy of the trimmed input).
    feedSpectrum (buffer, numChannels, numSamples);

    //--------------------------------------------------------------------------
    // Learn analysis: run the 4-band bank over a copy of the trimmed
    // input (the chain has not touched it yet, so the measurement is
    // never contaminated by the processing - or by a previous learn).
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
        // Same -60 dBFS RMS gate updateLearn applies: the output
        // accumulation at the end of this block joins the pass only
        // if this block counted as signal.
        learnBlockWasSignal = overallBlock > 1.0e-6;
        double bandBlock[4] = { 0.0, 0.0, 0.0, 0.0 };

        for (int b = 0; b < 4; ++b)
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

    juce::dsp::AudioBlock<float> block (buffer);
    juce::dsp::ProcessContextReplacing<float> context (block);

    const float bodyPoints = bodyParam->load (std::memory_order_relaxed);
    const float airPoints = airParam->load (std::memory_order_relaxed);

    //--------------------------------------------------------------------------
    // 2. Model character EQ (in the character of the chosen mic model).
    {
        const int model = (int) std::round (modelParam->load (std::memory_order_relaxed));
        if (model != lastModel)
        {
            updateModelEq (model);
            lastModel = model;
        }
        modelLowPeakFilter.process (context);
        modelHighShelfFilter.process (context);
    }

    //--------------------------------------------------------------------------
    // 3. De-box peak cut ~320 Hz (depth = learned boxiness * 6 dB,
    //    nudged by BODY - see updateDebox).
    if (std::abs (bodyPoints - lastDeboxBody) > 0.01f)
    {
        updateDebox (bodyPoints);
        lastDeboxBody = bodyPoints;
    }
    deboxFilter.process (context);

    //--------------------------------------------------------------------------
    // 4. BODY low shelf 150 Hz ((body-50) * 0.12 dB). The AIR shelf runs
    //    after the de-esser (step 7) but shares this change check.
    const bool bodyAirChanged = std::abs (bodyPoints - lastBody) > 0.01f
                             || std::abs (airPoints - lastAir) > 0.01f;
    if (bodyAirChanged)
    {
        updateBodyAir (bodyPoints, airPoints);
        lastBody = bodyPoints;
        lastAir = airPoints;
    }
    bodyShelfFilter.process (context);

    //--------------------------------------------------------------------------
    // 5. DRIVE tanh saturation: at 0 the stage is the identity; the
    //    saturation curve deepens with the knob and is blended in.
    {
        const float k = driveParam->load (std::memory_order_relaxed) / 100.0f;
        if (k > 0.001f)
        {
            const float d = 1.0f + 4.0f * k;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* data = buffer.getWritePointer (ch);
                for (int i = 0; i < numSamples; ++i)
                {
                    const float x = data[i];
                    data[i] = x + k * (std::tanh (d * x) / d - x);
                }
            }
        }
    }

    //--------------------------------------------------------------------------
    // 6. DE-ESS: a 6.5 kHz band detector on a copy of the post-drive
    //    signal drives a dynamic 6.5 kHz peak cut. Depth scales with
    //    the DE-ESS knob (0 = off, 100 = up to 12 dB of cut on the
    //    hottest sibilance). Coefficients update only when the target
    //    gain moves more than 0.1 dB (allocation-free writes).
    {
        const float deessPoints = deessParam->load (std::memory_order_relaxed);
        float targetGrDb = 0.0f;

        if (deessPoints > 0.5f && numSamples <= scratchBuffer.getNumSamples())
        {
            for (int ch = 0; ch < numChannels; ++ch)
                scratchBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

            juce::dsp::AudioBlock<float> analysisBlock (scratchBuffer);
            auto subBlock = analysisBlock.getSubBlock (0, (size_t) numSamples)
                                .getSubsetChannelBlock (0, (size_t) numChannels);
            juce::dsp::ProcessContextReplacing<float> ctx (subBlock);
            deessBandFilter.process (ctx);

            double sum = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto* data = scratchBuffer.getReadPointer (ch);
                for (int i = 0; i < numSamples; ++i)
                    sum += (double) data[i] * (double) data[i];
            }
            const float bandDb = (float) (10.0 * std::log10 (
                sum / (double) (numSamples * numChannels) + 1.0e-12));

            // Sibilance poking above -28 dBFS in its band starts the
            // cut; the slope keeps it proportional, never a gate.
            const float over = bandDb - (-28.0f);
            if (over > 0.0f)
                targetGrDb = juce::jmin (over * 0.7f, 12.0f) * (deessPoints / 100.0f);
        }

        // Fast attack, slow release (per-block approximation).
        const float coef = targetGrDb > deessGrDb ? 0.5f : 0.08f;
        deessGrDb += coef * (targetGrDb - deessGrDb);

        const float gainDb = -deessGrDb;
        if (std::abs (gainDb - lastDeessGainDb) > 0.1f)
        {
            setFilterCoeffs (*deessFilter.state,
                juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
                    currentSampleRate, 6500.0, 1.0,
                    juce::Decibels::decibelsToGain (gainDb)));
            lastDeessGainDb = gainDb;
        }
        deessFilter.process (context);
    }

    //--------------------------------------------------------------------------
    // 7. AIR high shelf 10 kHz ((air-50) * 0.14 dB).
    airShelfFilter.process (context);

    //--------------------------------------------------------------------------
    // 8. CHARACTER tilt (intimate <-> big stage; 50 = exactly flat).
    {
        const float character = characterParam->load (std::memory_order_relaxed);
        if (std::abs (character - lastCharacter) > 0.01f)
        {
            updateCharacterTilt (character);
            lastCharacter = character;
        }
        charTiltLowFilter.process (context);
        charTiltHighFilter.process (context);
    }

    const float sr = (float) currentSampleRate;

    //--------------------------------------------------------------------------
    // 9. GAIN RIDE: slow envelope follower toward the -14 LUFS approx
    //    (RMS) target, correction clamped +/-3 dB and scaled by the
    //    RIDE knob (house Run #48 pattern). Silence below -60 dBFS
    //    never moves the follower; the correction gain is smoothed so
    //    it can never pump, and the -1 dBFS ceiling below still holds.
    {
        const float ridePercent = rideParam->load (std::memory_order_relaxed);
        float rideTargetGain = 1.0f;

        if (ridePercent > 0.5f)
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
                // Per-BLOCK follower coefficients (2026-12-01 harness
                // find): these used to be per-SAMPLE constants applied
                // once per block, which made the follower ~500x too
                // slow - its time constant stretched to minutes, so
                // GAIN RIDE measurably did almost nothing. The intended
                // 300 ms attack / 800 ms release are over the block
                // duration, as written here.
                const float blockSeconds = (float) numSamples / sr;
                const float attackCoef = 1.0f - std::exp (-blockSeconds / 0.300f);
                const float releaseCoef = 1.0f - std::exp (-blockSeconds / 0.800f);
                const float coef = rmsDb > rideLevelDb ? attackCoef : releaseCoef;
                rideLevelDb += coef * (rmsDb - rideLevelDb);
            }

            const float correctionDb = juce::jlimit (-3.0f, 3.0f,
                rideTargetDb - rideLevelDb) * (ridePercent / 100.0f);
            rideTargetGain = juce::Decibels::decibelsToGain (correctionDb);
        }

        const float rideStart = rideGainSmooth.getCurrentValue();
        rideGainSmooth.setTargetValue (rideTargetGain);
        const float rideEnd = rideGainSmooth.skip (numSamples);
        if (rideStart != 1.0f || rideEnd != 1.0f)
            buffer.applyGainRamp (0, numSamples, rideStart, rideEnd);
    }

    //--------------------------------------------------------------------------
    // 10. Parallel FX bus: reverb (per reverbPreset) + feedback delay
    //     (host BPM dotted-1/8, fallback 321 ms; feedback per
    //     delayPreset 0.20-0.30; one-pole lowpass in the loop), the
    //     whole bus scaled by the MIX knob and added under the dry
    //     voice. Processed in chunks through the prepared scratch
    //     buffers - no allocation, any block size.
    {
        const float mixScale = mixParam->load (std::memory_order_relaxed) / 100.0f;
        const float reverbWet = reverbParam->load (std::memory_order_relaxed) / 100.0f;
        const float delayWet = delayParam->load (std::memory_order_relaxed) / 100.0f;

        const int reverbPreset = (int) std::round (
            reverbPresetParam->load (std::memory_order_relaxed));
        if (reverbPreset != lastReverbPreset)
        {
            updateReverbParams (reverbPreset);
            lastReverbPreset = reverbPreset;
        }

        const int delayPreset = (int) std::round (
            delayPresetParam->load (std::memory_order_relaxed));
        static constexpr float feedbackForPreset[4] = { 0.22f, 0.26f, 0.30f, 0.24f };
        const float feedback = feedbackForPreset[juce::jlimit (0, 3, delayPreset)];

        // Delay time: dotted-1/8 of the host tempo; 321 ms fallback
        // (the blueprint's 140 BPM reference) when no tempo is offered.
        double delaySeconds = 0.321;
        if (auto* ph = getPlayHead())
            if (auto position = ph->getPosition())
                if (auto bpm = position->getBpm())
                    if (*bpm > 20.0 && *bpm < 400.0)
                        delaySeconds = 0.75 * 60.0 / *bpm;
        const float delayTarget = juce::jlimit (16.0f, sr * 1.9f,
            (float) (delaySeconds * currentSampleRate));
        // Ease the delay time toward the target over ~50 ms of audio so
        // a tempo change never zipper-clicks the repeats.
        const float timeCoef = 1.0f - std::exp (-(float) numSamples / (0.050f * sr));
        delaySamplesSmooth += timeCoef * (delayTarget - delaySamplesSmooth);

        // One-pole lowpass coefficient in the feedback loop (~3.5 kHz):
        // repeats darken like a real echo instead of stacking harsh top.
        const float lpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi
                                              * 3500.0f / sr);

        for (int chunkStart = 0; chunkStart < numSamples; chunkStart += fxChunkSize)
        {
            const int chunkLen = juce::jmin (fxChunkSize, numSamples - chunkStart);

            // Delay wet for this chunk, fed from the dry (post-ride) signal.
            const int lineSize = (int) delayLine[0].size();
            for (int i = 0; i < chunkLen; ++i)
            {
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    auto& line = delayLine[ch];
                    const float readPos = (float) delayWritePos - delaySamplesSmooth;
                    const int idxA = ((int) std::floor (readPos) % lineSize + lineSize) % lineSize;
                    const int idxB = (idxA + 1) % lineSize;
                    const float frac = readPos - std::floor (readPos);
                    const float delayed = line[(size_t) idxA] * (1.0f - frac)
                                        + line[(size_t) idxB] * frac;

                    delayLpState[ch] += lpCoef * (delayed - delayLpState[ch]);
                    const float filtered = delayLpState[ch];

                    line[(size_t) delayWritePos] = buffer.getReadPointer (ch)[chunkStart + i]
                                                 + feedback * filtered;
                    fxDelayBuffer.getWritePointer (ch)[i] = filtered;
                }
                delayWritePos = (delayWritePos + 1) % lineSize;
            }

            // Reverb wet for this chunk (stereo only - the layout is
            // stereo by design; a mono fallback keeps the delay only).
            if (numChannels == 2)
            {
                for (int ch = 0; ch < numChannels; ++ch)
                    fxReverbBuffer.copyFrom (ch, 0, buffer, ch, chunkStart, chunkLen);

                juce::dsp::AudioBlock<float> fxBlock (fxReverbBuffer);
                auto fxSub = fxBlock.getSubBlock (0, (size_t) chunkLen);
                juce::dsp::ProcessContextReplacing<float> fxCtx (fxSub);
                reverb.process (fxCtx);
            }

            // Sum the bus under the dry voice, scaled by MIX.
            if (mixScale > 0.001f)
            {
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    auto* data = buffer.getWritePointer (ch);
                    const auto* revData = fxReverbBuffer.getReadPointer (ch);
                    const auto* delData = fxDelayBuffer.getReadPointer (ch);
                    for (int i = 0; i < chunkLen; ++i)
                    {
                        const float wet = (numChannels == 2 ? revData[i] * reverbWet : 0.0f)
                                        + delData[i] * delayWet;
                        data[chunkStart + i] += wet * mixScale;
                    }
                }
            }
        }
    }

    //--------------------------------------------------------------------------
    // 11. OUTPUT trim ((output-50) * 0.36 dB, smoothed ramp).
    {
        const auto target = juce::Decibels::decibelsToGain (
            (outputParam->load (std::memory_order_relaxed) - 50.0f) * 0.36f);
        const auto start = outputGainSmooth.getCurrentValue();
        outputGainSmooth.setTargetValue (target);
        const auto end = outputGainSmooth.skip (numSamples);
        buffer.applyGainRamp (0, numSamples, start, end);
    }

    //--------------------------------------------------------------------------
    // 12. Limiter (house per-sample envelope limiter, ceiling
    //     -1.0 dBFS), then the final hard clamp at -1 dBFS so the
    //     ceiling holds sample-exact no matter what the trim did.
    {
        const float ceiling = juce::Decibels::decibelsToGain (ceilingDb);

        // NaN firewall (2026-12-01 lesson): if any upstream state ever
        // goes non-finite, reset the limiter instead of latching NaN
        // forever, and never let a non-finite sample reach the host -
        // hosts render NaN as silence, which is how a single bad stage
        // used to kill the whole plugin.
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

            // Sanitize BEFORE the envelope (verification fix, 2026-12-01):
            // a non-finite sample that reaches the peak computation
            // poisons limiterEnvelope with NaN for the rest of the block
            // (every comparison against NaN is false, so the limiter
            // disengages until the next block's firewall reset). Zeroing
            // here means the envelope can never be poisoned at all.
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

    //--------------------------------------------------------------------------
    // Learn output measurement: while a pass is armed, integrate the
    // FINISHED signal (post-limiter - what the user actually hears)
    // over the same signal-gated blocks the input analysis counted,
    // overall and through the output band bank. finalizeLearn steers
    // by these numbers so repeated passes converge (see there).
    if (learnArmed && learnBlockWasSignal && numSamples <= scratchBuffer.getNumSamples())
    {
        double outSum = 0.0;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* data = buffer.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
                outSum += (double) data[i] * (double) data[i];
        }
        learnOutputSum += (outSum / (double) (numSamples * numChannels)) * (double) numSamples;
        learnOutputSamples += (double) numSamples;

        for (int b = 0; b < 4; ++b)
        {
            for (int ch = 0; ch < numChannels; ++ch)
                scratchBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

            juce::dsp::AudioBlock<float> analysisBlock (scratchBuffer);
            auto subBlock = analysisBlock.getSubBlock (0, (size_t) numSamples)
                                .getSubsetChannelBlock (0, (size_t) numChannels);
            juce::dsp::ProcessContextReplacing<float> ctx (subBlock);
            learnOutFilters[b].process (ctx);

            double bandSum = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto* data = scratchBuffer.getReadPointer (ch);
                for (int i = 0; i < numSamples; ++i)
                    bandSum += (double) data[i] * (double) data[i];
            }
            learnOutBandSum[b] += (bandSum / (double) (numSamples * numChannels)) * (double) numSamples;
        }
    }
}

//==============================================================================
float MagicMicProcessor::getInputLevel (int channel) const noexcept
{
    return inputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

float MagicMicProcessor::getOutputLevel (int channel) const noexcept
{
    return outputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* MagicMicProcessor::createEditor()
{
    return new MagicMicEditor (*this);
}

void MagicMicProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
    {
        // Persist the crown, not just the knobs (house Run #30): a
        // landed LEARN pass lives in the knobs, but learnStatus is
        // runtime-only, so on reload the crown started gold again. This
        // child records "a pass landed"; setStateInformation restores
        // status 2 from it. Not a parameter - cannot shift automation.
        if (learnStatus.load (std::memory_order_relaxed) == 2)
        {
            auto* applied = new juce::XmlElement ("LearnApplied");
            applied->setAttribute ("value", 1);
            xml->addChildElement (applied);
        }
        // Persist the voice memory (BLUEPRINT section 3): the landed
        // LEARN values live in the knobs, but the knobs are the user's
        // to change afterwards - and the next LEARN pass must refine
        // from the VOICE's signature, not from whatever the knobs happen
        // to hold now. Stored separately, as plain attributes, including
        // the measured boxiness and the pass count.
        if (hasLearnedValues)
        {
            auto* memory = new juce::XmlElement ("LearnedValues");
            memory->setAttribute ("drive", (double) learnedValues.drive);
            memory->setAttribute ("body", (double) learnedValues.body);
            memory->setAttribute ("air", (double) learnedValues.air);
            memory->setAttribute ("deess", (double) learnedValues.deess);
            memory->setAttribute ("output", (double) learnedValues.output);
            memory->setAttribute ("reverb", (double) learnedValues.reverb);
            memory->setAttribute ("delay", (double) learnedValues.delay);
            memory->setAttribute ("mix", (double) learnedValues.mix);
            memory->setAttribute ("boxiness", (double) learnedValues.boxiness);
            memory->setAttribute ("passes", learnedValues.passes);
            xml->addChildElement (memory);
        }
        // Persist the LEARN baseline (BLUEPRINT section 3 clarified):
        // the absolute cap window is anchored to the values in place
        // when LEARN was first pressed, and a restored session must
        // keep that same anchor - otherwise the first press after a
        // reload would re-anchor on already-learned values and the
        // caps could stack across sessions.
        if (learnBaseline.valid)
        {
            auto* baseline = new juce::XmlElement ("LearnBaseline");
            baseline->setAttribute ("drive", (double) learnBaseline.drive);
            baseline->setAttribute ("body", (double) learnBaseline.body);
            baseline->setAttribute ("air", (double) learnBaseline.air);
            baseline->setAttribute ("deess", (double) learnBaseline.deess);
            baseline->setAttribute ("output", (double) learnBaseline.output);
            baseline->setAttribute ("reverb", (double) learnBaseline.reverb);
            baseline->setAttribute ("delay", (double) learnBaseline.delay);
            baseline->setAttribute ("mix", (double) learnBaseline.mix);
            xml->addChildElement (baseline);
        }
        copyXmlToBinary (*xml, destData);
    }
}

void MagicMicProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            // Restore the crown from the LearnApplied child.
            if (auto* applied = xml->getChildByName ("LearnApplied"))
                if (applied->getIntAttribute ("value", 0) != 0)
                    learnStatus.store (2, std::memory_order_relaxed);
            // Restore the voice memory, so the next LEARN pass refines
            // from this voice's signature even after a reload, the
            // de-box stage keeps cutting the measured boxiness, and the
            // A-B B-side still recalls the learned sound. Missing
            // attributes fall back to the defaults, so an older session
            // (no LearnedValues child) loads exactly as before.
            if (auto* memory = xml->getChildByName ("LearnedValues"))
            {
                learnedValues.drive = (float) memory->getDoubleAttribute ("drive", 35.0);
                learnedValues.body = (float) memory->getDoubleAttribute ("body", 50.0);
                learnedValues.air = (float) memory->getDoubleAttribute ("air", 50.0);
                learnedValues.deess = (float) memory->getDoubleAttribute ("deess", 30.0);
                learnedValues.output = (float) memory->getDoubleAttribute ("output", 50.0);
                learnedValues.reverb = (float) memory->getDoubleAttribute ("reverb", 20.0);
                learnedValues.delay = (float) memory->getDoubleAttribute ("delay", 15.0);
                learnedValues.mix = (float) memory->getDoubleAttribute ("mix", 25.0);
                learnedValues.boxiness = (float) memory->getDoubleAttribute ("boxiness", 0.0);
                learnedValues.passes = memory->getIntAttribute ("passes", 1);
                hasLearnedValues = true;
                currentBoxiness = learnedValues.boxiness;
                lastDeboxBody = -999.0f; // re-cut the de-box on next block
            }
            // Restore the LEARN baseline anchor (see getStateInformation).
            if (auto* baseline = xml->getChildByName ("LearnBaseline"))
            {
                learnBaseline.drive = (float) baseline->getDoubleAttribute ("drive", 35.0);
                learnBaseline.body = (float) baseline->getDoubleAttribute ("body", 50.0);
                learnBaseline.air = (float) baseline->getDoubleAttribute ("air", 50.0);
                learnBaseline.deess = (float) baseline->getDoubleAttribute ("deess", 30.0);
                learnBaseline.output = (float) baseline->getDoubleAttribute ("output", 50.0);
                learnBaseline.reverb = (float) baseline->getDoubleAttribute ("reverb", 20.0);
                learnBaseline.delay = (float) baseline->getDoubleAttribute ("delay", 15.0);
                learnBaseline.mix = (float) baseline->getDoubleAttribute ("mix", 25.0);
                learnBaseline.valid = true;
            }
            else if (hasLearnedValues)
            {
                // LEGACY STATE (2026-12-03 v5 LUNA diagnosis): a session
                // saved by v4 or earlier has learned values but NO
                // baseline - v4's per-press caps let repeat LEARN
                // presses stack the knobs to extremes (his "D and D"
                // session: DRIVE 99.7, BODY 99.9, AIR 0.0, DE-ESS
                // 100.0, OUTPUT 82.8 on Trap King). Anchoring the
                // first v5 press on those restored values would
                // PROTECT the mash inside a +/-20 window around it.
                // Instead the anchor is synthesised from the stored
                // preset's factory defaults - the user's sound before
                // any LEARN - so the first press in the new build
                // pulls every knob back inside the blueprint window
                // around the preset and un-mashes the state.
                learnBaseline = learnBaselineForPreset (
                    (int) std::round (apvts.getRawParameterValue ("preset")->load()));
                learnBaselineLegacy = true;
                learnBaselineLegacyPreset =
                    (int) std::round (apvts.getRawParameterValue ("preset")->load());
            }
        }
    }
}

//==============================================================================
// Standard JUCE plugin entry point.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MagicMicProcessor();
}
