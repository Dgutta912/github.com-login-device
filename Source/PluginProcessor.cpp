#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <array>
#include <cmath>
#include <limits>

//==============================================================================
RadioReadyProcessor::RadioReadyProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    inputGainParam = apvts.getRawParameterValue ("inputGain");
    cleanParam = apvts.getRawParameterValue ("clean");
    punchParam = apvts.getRawParameterValue ("punch");
    airParam = apvts.getRawParameterValue ("air");
    pocketParam = apvts.getRawParameterValue ("pocket");
    loudParam = apvts.getRawParameterValue ("loud");
    outputGainParam = apvts.getRawParameterValue ("outputGain");
    bypassParam = apvts.getRawParameterValue ("bypass");
    listenParam = apvts.getRawParameterValue ("listen");
    learnTrackParam = apvts.getRawParameterValue ("learnTrack");
    learnTargetParam = apvts.getRawParameterValue ("learnTarget");
    // Run #48: appended after `preset` (see createParameterLayout).
    rideParam = apvts.getRawParameterValue ("ride");
    abParam = apvts.getRawParameterValue ("ab");
    characterParam = apvts.getRawParameterValue ("character");
}

juce::AudioProcessorValueTreeState::ParameterLayout
RadioReadyProcessor::createParameterLayout()
{
    using Range = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    auto percentRange = [] { return Range (0.0f, 100.0f, 0.1f); };
    auto dbRange = [] { return Range (-24.0f, 24.0f, 0.1f); };

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("inputGain", 1), "Input", dbRange(), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("clean", 1), "Clean", percentRange(), 30.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("punch", 1), "Punch", percentRange(), 35.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("air", 1), "Air", percentRange(), 30.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("pocket", 1), "Pocket", percentRange(), 30.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("loud", 1), "Loud", percentRange(), 40.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("outputGain", 1), "Output", dbRange(), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("listen", 1), "Listen", false));

    // Learn Track (added after all existing parameters - nothing above
    // this line has changed, so old sessions and presets keep their
    // parameter mapping).
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("learnTrack", 1), "Learn Track", false));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("learnTarget", 1), "Learn Target",
        juce::StringArray { "-14 LUFS", "-13 LUFS", "-16 LUFS" }, 0));

    // Run #47: GUTTA preset picker - appended LAST, after every existing
    // parameter (including "bypass"), so no existing parameter order,
    // ID or default changes and old sessions/automation keep mapping.
    // Choices, in order: 0 "GUTTA Sweet Spot" (default), 1 "GUTTA Trap
    // King", 2 "GUTTA Pimp Talk", 3 "The King Is Back",
    // 4 "GUTTA I'm Still Here".
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("preset", 1), "Preset",
        juce::StringArray { "GUTTA Sweet Spot", "GUTTA Trap King",
                            "GUTTA Pimp Talk", "The King Is Back",

                            "GUTTA I'm Still Here" }, 0));

    // Run #48: the "sauce", appended AFTER the existing `preset`
    // parameter (never reordered, never renamed - no existing parameter
    // order, ID or default changes, so old sessions/automation keep
    // mapping). Order: ride, ab, character.
    //
    // ride - "Gain Ride", 0-100 %, default 25 (subtle). Intelligent
    // gain riding after LEARN; 0 = off.
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("ride", 1), "Gain Ride", percentRange(), 25.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    // ab - "A-B", ["A", "B"], default 0 (A). A = the user's current
    // settings, B = the learned / preset pro sound (see applyAB).
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("ab", 1), "A-B",
        juce::StringArray { "A", "B" }, 0));

    // character - "Character", 0-100 %, default 50 (neutral). One-touch
    // character: 0 = intimate bedroom, 100 = big stage (see
    // updateCharacterFilters for the exact mapping).
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("character", 1), "Character", percentRange(), 50.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    return { params.begin(), params.end() };
}

//==============================================================================
// Run #47: GUTTA presets. Values are the preset table in
// RUN-47-README.md - nothing here is invented. The preset choice and
// the knob values are plain APVTS state, so a preset survives reload.
// LEARN still works afterwards: a later finalizeLearn writes its
// learned values over the preset, exactly as before.
void RadioReadyProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, 4, index);
    cancelLearnGlide();

    // Direct setValueNotifyingHost writes (convertTo0to1), the same
    // mechanism finalizeLearn uses - not the LEARN glide, which only
    // holds 6 parameters and a preset touches 10.
    auto setParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };

    // Order: inputGain dB, clean %, punch %, air %, pocket %, loud %,
    // outputGain dB, learnTarget index ("-14 LUFS" = 0 in all presets),
    // ride % (= 25 in every preset), character % (= 50 in every preset).
    // Run #48: a preset resets ride and character to their defaults -
    // a preset is a whole sound, sauce included.
    if (index == 1)       // GUTTA Trap King
    {
        setParam ("inputGain", 0.0f);
        setParam ("clean", 45.0f);
        setParam ("punch", 65.0f);
        setParam ("air", 55.0f);
        setParam ("pocket", 45.0f);
        setParam ("loud", 65.0f);
        setParam ("outputGain", 0.0f);
        setParam ("learnTarget", 0.0f);
        setParam ("ride", 25.0f);
        setParam ("character", 50.0f);
    }
    else if (index == 2)  // GUTTA Pimp Talk (smooth, slick)
    {
        setParam ("inputGain", 0.0f);
        setParam ("clean", 25.0f);
        setParam ("punch", 30.0f);
        setParam ("air", 35.0f);
        setParam ("pocket", 50.0f);
        setParam ("loud", 45.0f);
        setParam ("outputGain", 0.0f);
        setParam ("learnTarget", 0.0f);
        setParam ("ride", 25.0f);
        setParam ("character", 50.0f);
    }
    else if (index == 3)  // The King Is Back (bold, loud, front-and-centre)
    {
        setParam ("inputGain", 0.0f);
        setParam ("clean", 50.0f);
        setParam ("punch", 70.0f);
        setParam ("air", 60.0f);
        setParam ("pocket", 55.0f);
        setParam ("loud", 75.0f);
        setParam ("outputGain", 0.0f);
        setParam ("learnTarget", 0.0f);
        setParam ("ride", 25.0f);
        setParam ("character", 50.0f);
    }
    else if (index == 4)  // GUTTA I'm Still Here (present, confident)
    {
        setParam ("inputGain", 0.0f);
        setParam ("clean", 40.0f);
        setParam ("punch", 55.0f);
        setParam ("air", 50.0f);
        setParam ("pocket", 40.0f);
        setParam ("loud", 60.0f);
        setParam ("outputGain", 0.0f);
        setParam ("learnTarget", 0.0f);
        setParam ("ride", 25.0f);
        setParam ("character", 50.0f);
    }
    else                  // GUTTA Sweet Spot (default)
    {
        setParam ("inputGain", 0.0f);
        setParam ("clean", 30.0f);
        setParam ("punch", 35.0f);
        setParam ("air", 30.0f);
        setParam ("pocket", 30.0f);
        setParam ("loud", 40.0f);
        setParam ("outputGain", 0.0f);
        setParam ("learnTarget", 0.0f);
        setParam ("ride", 25.0f);
        setParam ("character", 50.0f);
    }
}

//==============================================================================
// Run #48: A-B. Called by the editor when the A/B button is tapped;
// the `ab` parameter itself is set by the editor first, so this only
// has to move the knobs. Direct setValueNotifyingHost writes (the
// applyPreset / finalizeLearn mechanism), not the LEARN glide.
//
// A -> B (index 1): snapshot ALL current knob values first, then apply
// the B sound. B is the stored learned values when a LEARN pass has
// landed (hasLearnedValues - the voice memory, which also survives
// reload via the <LearnedValues> state child), otherwise the current
// preset's values via applyPreset (which also resets ride/character to
// their defaults). The learned path only moves the four knobs LEARN
// owns (clean / air / loud / punch); input, pocket, output, ride,
// character and the learn target stay exactly as they were on A.
// Calling applyAB (1) while already on B re-applies the B sound
// WITHOUT re-snapshotting, so a second tap can never overwrite the A
// snapshot with the B values.
// B -> A (index 0): restore the snapshot exactly, then drop it, so the
// next A -> B switch takes a fresh snapshot of the (restored) A sound.
// A tap to A with no snapshot in memory does nothing.
void RadioReadyProcessor::applyAB (int index)
{
    index = juce::jlimit (0, 1, index);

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

    if (index == 1)
    {
        if (! abSnapshotValid)
        {
            // Fresh A -> B switch: snapshot everything first.
            abSnapshot.inputGain = getParam ("inputGain");
            abSnapshot.clean = getParam ("clean");
            abSnapshot.punch = getParam ("punch");
            abSnapshot.air = getParam ("air");
            abSnapshot.pocket = getParam ("pocket");
            abSnapshot.loud = getParam ("loud");
            abSnapshot.outputGain = getParam ("outputGain");
            abSnapshot.ride = getParam ("ride");
            abSnapshot.character = getParam ("character");
            abSnapshot.learnTarget = getParam ("learnTarget");
            abSnapshotValid = true;
        }

        if (hasLearnedValues)
        {
            // B = the learned pro sound (voice memory).
            setParam ("clean", learnedClean);
            setParam ("air", learnedAir);
            setParam ("loud", learnedLoud);
            setParam ("punch", learnedPunch);
        }
        else
        {
            // No LEARN pass has ever landed: B = the current preset's
            // pro sound. applyPreset cancels any LEARN glide in flight,
            // which is what we want here too.
            const int presetIndex = juce::jlimit (0, 4, (int) std::lround (getParam ("preset")));
            applyPreset (presetIndex);
        }
    }
    else
    {
        if (! abSnapshotValid)
            return;

        setParam ("inputGain", abSnapshot.inputGain);
        setParam ("clean", abSnapshot.clean);
        setParam ("punch", abSnapshot.punch);
        setParam ("air", abSnapshot.air);
        setParam ("pocket", abSnapshot.pocket);
        setParam ("loud", abSnapshot.loud);
        setParam ("outputGain", abSnapshot.outputGain);
        setParam ("ride", abSnapshot.ride);
        setParam ("character", abSnapshot.character);
        setParam ("learnTarget", abSnapshot.learnTarget);
        abSnapshotValid = false;
    }
}

//==============================================================================
//==============================================================================
// Run #45: allocation-free coefficient updates. JUCE's
// Coefficients::make* factories return a fresh heap object (new
// Coefficients) on every call, so assigning one inside processBlock
// allocates on the audio thread - and with POCKET activity moving
// every block, the pocket filters did that almost every block. The
// ArrayCoefficients factories return the exact same six numbers as a
// stack std::array instead; writing those straight into the existing
// Coefficients object (via its public getRawCoefficients()) changes
// the sound in no way at all and allocates nothing. All three
// update*Filters functions below go through this now.
static void setFilterCoeffs (juce::dsp::IIR::Coefficients<float>& coeffs,
                             const std::array<float, 6>& values) noexcept
{
    auto* raw = coeffs.getRawCoefficients();
    for (int i = 0; i < 6; ++i)
        raw[i] = values[i];
}

// Run #45: soft safety clamp. The old hard jlimit clipped any sample
// that poked past the -1 dBFS ceiling - with three plugins stacked and
// the output trim up, limiter overshoot hit the clamp on transients
// and clipped, which reads as distortion. This knee starts at 95% of
// the ceiling, bends smoothly toward it, and never lets a sample
// through above the ceiling, so the ceiling still holds but there is
// no hard clip edge any more.
static float softClipToCeiling (float x, float ceiling) noexcept
{
    const float ax = std::abs (x);
    const float knee = 0.95f * ceiling;
    if (ax <= knee)
        return x;
    const float t = (ax - knee) / (0.05f * ceiling);
    return std::copysign (knee + 0.05f * ceiling * (1.0f - std::exp (-t)), x);
}

// Run #48: input soft clip. A hot input (anything past ~-1 dBFS, the
// same threshold as the ceiling) is bent with a gentle tanh knee
// instead of hard-clipping: below the threshold the sample passes
// through untouched, above it the excess is compressed toward 1.0
// (full scale) and never exceeds it. Applied once, immediately after
// the input trim and before the main chain, so a hot mic / hot mix
// lands in the sweet spot without hard distortion. No parameter of its
// own - it rides on the existing inputGain trim.
static float softClipInput (float x) noexcept
{
    constexpr float threshold = 0.89125094f; // -1 dBFS in linear gain
    const float ax = std::abs (x);
    if (ax <= threshold)
        return x;
    const float excess = (ax - threshold) / (1.0f - threshold);
    return std::copysign (threshold + (1.0f - threshold) * std::tanh (excess), x);
}

void RadioReadyProcessor::updateCleanFilters (float clean01)
{
    // Always-on subsonic clean-up for a master bus.
    setFilterCoeffs (*highPassFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass (
            currentSampleRate, 35.0, 0.707));

    // Mud cut: 0 dB at Clean = 0, down to -4 dB at Clean = 100.
    const auto mudDb = -4.0f * clean01;
    setFilterCoeffs (*mudFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 300.0, 0.9, juce::Decibels::decibelsToGain (mudDb)));
}

void RadioReadyProcessor::updateAirFilters (float air01)
{
    // Presence: up to +4 dB at 4 kHz.
    setFilterCoeffs (*presenceFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 4000.0, 0.8,
            juce::Decibels::decibelsToGain (4.0f * air01)));

    // Air: up to +6 dB high shelf at 10 kHz.
    setFilterCoeffs (*airShelfFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 10000.0, 0.7,
            juce::Decibels::decibelsToGain (6.0f * air01)));
}

void RadioReadyProcessor::updatePocketFilters (float crowdDb, float liftDb)
{
    // Crowd dip: the low-mid body of the beat (around 350 Hz) makes room.
    setFilterCoeffs (*pocketCrowdFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 350.0, 0.8, juce::Decibels::decibelsToGain (crowdDb)));

    // Vocal lift: a gentle presence push (around 3 kHz) so the vocal
    // sits forward in the space the dip opened up.
    setFilterCoeffs (*pocketLiftFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 3000.0, 0.9, juce::Decibels::decibelsToGain (liftDb)));
}

// Run #48: Character - one-touch character, a SEPARATE downstream
// stage (two shelves + a small width change) that never writes into any
// other knob's stored value. Exact mapping, with t = (character - 50)
// / 50, so t runs -1 (bedroom) .. 0 (neutral) .. +1 (big stage):
//
//     low shelf  @ 200 Hz : gain = -2.0 * t dB
//     high shelf @ 8 kHz  : gain = +2.5 * t dB
//     stereo side gain   : 1.0 + 0.12 * t  (applied in processBlock)
//
//   character  t     low    high   side    reads as
//     0       -1.0  +2.0   -2.5   0.88    intimate bedroom: closer,
//                                                 warmer, drier, narrower
//    50        0.0   0.0    0.0   1.00    NEUTRAL - both shelves are
//                                                 exactly unity (0 dB gain
//                                                 = magnitude 1) and the
//                                                 width pass is identity,
//                                                 so the stage is bit-for-bit
//                                                 transparent at 50
//   100      +1.0  -2.0   +2.5   1.12    big stage: more air and
//                                                 presence, wider, more space
//
// "Space" here is air + width only - Character adds no reverb and no
// wet/dry blend, so the vocal stays dry and upfront at every setting.
// Coefficients use the same allocation-free ArrayCoefficients path as
// the other stages (Run #45 rule), and update only when the knob moves.
void RadioReadyProcessor::updateCharacterFilters (float character01)
{
    const float t = character01 * 2.0f - 1.0f; // 0..1 -> -1..+1
    setFilterCoeffs (*characterLowShelf.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (
            currentSampleRate, 200.0, 0.7,
            juce::Decibels::decibelsToGain (-2.0f * t)));
    setFilterCoeffs (*characterHighShelf.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 8000.0, 0.7,
            juce::Decibels::decibelsToGain (2.5f * t)));
}

//==============================================================================
// Listen (Auto) analysis.
//
// A five-band filter bank (sub / mud / mids / presence / air) runs over a
// copy of the input every block. Band energies and the overall level are
// smoothed over a few seconds, then compared with a fixed radio-balance
// reference. When Listen is on, the differences become gentle corrections
// (in knob points) on top of the user's Clean / Air / Loud settings:
//
//     mud band hot          -> more Clean cut
//     presence / air weak   -> more Air boost
//     mix quiet vs target   -> more Loud drive (less if already hot, and
//                              backed off further if the crest factor says
//                              the mix is already squashed)
//     hot peaks             -> handled sample-by-sample by the limiter
//
// All corrections are bounded, heavily smoothed (about 2 s), and have a
// deadband, so the auto logic itself can never pump.
void RadioReadyProcessor::runAnalysis (const juce::AudioBuffer<float>& buffer,
                                       int numChannels)
{
    const auto numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || analysisBuffer.getNumSamples() < numSamples)
        return;

    const double blockSeconds = (double) numSamples / currentSampleRate;
    const double slowAlpha = 1.0 - std::exp (-blockSeconds / 2.5);  // band energies
    const double fastAlpha = 1.0 - std::exp (-blockSeconds / 0.4);  // loudness feel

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

    // Overall energy + peak (from the untouched input copy).
    const double overallBlock = meanSquareOf (buffer);
    overallMeanSquare += slowAlpha * (overallBlock - overallMeanSquare);
    momentaryMeanSquare += fastAlpha * (overallBlock - momentaryMeanSquare);

    float blockPeak = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
        blockPeak = juce::jmax (blockPeak, buffer.getMagnitude (ch, 0, numSamples));

    const float peakDecay = (float) std::exp (-blockSeconds / 1.0);
    peakEnvelope = juce::jmax (blockPeak, peakEnvelope * peakDecay);

    // Band energies through the filter bank (each pass needs a fresh copy,
    // because the filters process in place).
    for (int b = 0; b < numAnalysisBands; ++b)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            analysisBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

        juce::dsp::AudioBlock<float> analysisBlock (analysisBuffer);
        auto subBlock = analysisBlock.getSubBlock (0, (size_t) numSamples)
                            .getSubsetChannelBlock (0, (size_t) numChannels);
        juce::dsp::ProcessContextReplacing<float> ctx (subBlock);
        analysisFilters[b].process (ctx);

        const double bandBlock = meanSquareOf (analysisBuffer);
        bandMeanSquare[b] += slowAlpha * (bandBlock - bandMeanSquare[b]);
        blockBandMeanSquare[b] = bandBlock;
    }

    // Learn Track accumulation rides on the same per-block energies.
    updateLearn (overallBlock, numSamples);

    //--------------------------------------------------------------------------
    auto rmsDb = [] (double meanSquare)
    {
        return juce::Decibels::gainToDecibels (
            (float) std::sqrt (std::max (meanSquare, 1.0e-10)), -70.0f);
    };

    const float overallDbSlow = rmsDb (overallMeanSquare);
    const float overallDbFast = rmsDb (momentaryMeanSquare);
    const float mudRel = rmsDb (bandMeanSquare[(int) Band::mud]) - overallDbSlow;
    const float presRel = rmsDb (bandMeanSquare[(int) Band::presence]) - overallDbSlow;
    const float airRel = rmsDb (bandMeanSquare[(int) Band::air]) - overallDbSlow;

    //--------------------------------------------------------------------------
    // Map analysis -> correction targets (knob points). Targets are zero
    // whenever Listen is off or the input is effectively silent, so the
    // corrections always relax back to the pure manual sound.
    const bool listening = listenParam->load (std::memory_order_relaxed) > 0.5f;
    listenState.store (listening, std::memory_order_relaxed);

    float targetClean = 0.0f, targetAir = 0.0f, targetLoud = 0.0f;

    if (listening && overallDbSlow > -55.0f)
    {
        // Reference balance (band RMS relative to overall RMS, dB).
        constexpr float mudTargetRel = -13.0f;
        constexpr float presenceTargetRel = -11.0f;
        constexpr float airTargetRel = -15.0f;
        constexpr float deadband = 1.5f;

        const float mudExcess = mudRel - mudTargetRel;
        if (mudExcess > deadband)
            targetClean = juce::jmin (35.0f, (mudExcess - deadband) * 5.0f);

        const float deficit = 0.5f * juce::jmax (0.0f, presenceTargetRel - presRel)
                            + 0.5f * juce::jmax (0.0f, airTargetRel - airRel);
        if (deficit > deadband)
            targetAir = juce::jmin (35.0f, (deficit - deadband) * 5.0f);

        // Loudness: aim the slow RMS near -13 dBFS.
        const float loudDeficit = -13.0f - overallDbSlow;
        if (loudDeficit > 1.0f)
            targetLoud = juce::jmin (30.0f, loudDeficit * 3.0f);
        else if (loudDeficit < -4.0f)
            targetLoud = juce::jmax (-15.0f, (loudDeficit + 4.0f) * 2.5f);

        // Crest safety: an already-squashed mix gets less extra push.
        const float crestDb = juce::Decibels::gainToDecibels (juce::jmax (peakEnvelope, 1.0e-5f))
                            - overallDbFast;
        if (crestDb < 6.0f && targetLoud > 0.0f)
            targetLoud *= 0.5f;
    }

    // Heavy smoothing (~2 s) so corrections drift, never jump.
    const double corrAlpha = 1.0 - std::exp (-blockSeconds / 2.0);
    cleanCorrection += (float) corrAlpha * (targetClean - cleanCorrection);
    airCorrection += (float) corrAlpha * (targetAir - airCorrection);
    loudCorrection += (float) corrAlpha * (targetLoud - loudCorrection);

    //--------------------------------------------------------------------------
    // Pocket (vocal groove) envelope. The vocal lives mostly in the mids /
    // presence bands, so this block's vocal-band energy is compared with
    // the full-band energy: when the vocal is genuinely present the ratio
    // is high and the activity target rises. Attack is fast so the duck
    // catches phrases; release is timed to the host tempo (one eighth
    // note) so the movement breathes with the beat instead of wandering.
    // This runs whether or not Listen is on - Pocket is its own control.
    {
        const double vocalBlockMs = 0.65 * blockBandMeanSquare[(int) Band::presence]
                                  + 0.35 * blockBandMeanSquare[(int) Band::mids];

        float activityTarget = 0.0f;
        if (overallDbFast > -50.0f && overallBlock > 1.0e-10 && vocalBlockMs > 1.0e-12)
        {
            const double ratioDb = 10.0 * std::log10 (vocalBlockMs / overallBlock);
            activityTarget = juce::jlimit (0.0f, 1.0f, (float) ((ratioDb + 18.0) / 8.0));
        }

        const double eighthSeconds = (currentBpm >= 40.0f && currentBpm <= 240.0f)
                                         ? juce::jlimit (0.06, 0.45, 30.0 / (double) currentBpm)
                                         : 0.18;
        const double tau = activityTarget > pocketActivity ? 0.008 : eighthSeconds;
        const double actAlpha = 1.0 - std::exp (-blockSeconds / tau);
        pocketActivity += (float) actAlpha * (activityTarget - pocketActivity);

        pocketActivityLevel.store (pocketActivity, std::memory_order_relaxed);
        hostBpm.store (currentBpm, std::memory_order_relaxed);
    }

    // Publish readouts for the editor.
    detectedLoudnessDb.store (overallDbFast, std::memory_order_relaxed);
    mudRelativeDb.store (mudRel, std::memory_order_relaxed);
    presenceRelativeDb.store (presRel, std::memory_order_relaxed);
    airRelativeDb.store (airRel, std::memory_order_relaxed);
    // Run #29: the AUTO readout is the Listen correction only. A
    // learned result now lives in the real knobs (see finalizeLearn),
    // so it is already reflected in the knob positions themselves.
    autoCleanPoints.store (cleanCorrection, std::memory_order_relaxed);
    autoAirPoints.store (airCorrection, std::memory_order_relaxed);
    autoLoudPoints.store (loudCorrection, std::memory_order_relaxed);
}

//==============================================================================
// Learn Track.
//
// While armed, every block of the (trimmed) input is integrated into a
// whole-pass measurement:
//
//   Loudness - a BS.1770-style approximation. Energy is measured in
//   overlapping 400 ms windows on a 100 ms hop and folded into a 0.1 LU
//   histogram; integration applies the standard two-stage gating
//   (absolute gate -70 LUFS, relative gate -10 LU) with the -0.691 LUFS
//   offset. Approximation, documented honestly: the energy is unweighted
//   (no K-weighting filters) and channel-averaged instead of
//   channel-summed, which tracks true LUFS closely on typical programme
//   material - close enough to aim a master at a loudness target.
//
//   Balance - the analysis filter bank's per-block energies are summed
//   (double precision) over the whole pass and compared with the same
//   fixed radio-balance reference the Listen mode uses.
//
// There is deliberately NO time cap or song-length window: the histogram
// keeps memory constant and the sums are doubles, so one pass can cover
// a single track or a full album played through the master bus, and the
// result is the album as a whole. Silence is skipped entirely, so gaps
// between songs do not drag the measurement.
//
// When the pass ends (4.0 s of signal auto-finishes it while the track
// keeps playing - Run #39 - or the button is pressed again, the host
// transport stops, or the input falls to digital silence for a few
// seconds while the host keeps processing) the measurement is written
// into the REAL knobs
// (Clean / Air / Loud) via setValueNotifyingHost - the Gutta Element
// pattern (Run #29) - so the knobs visibly move, the host sees the
// change, and the result saves with the session as plain APVTS state
// (see getStateInformation), surviving reloads and user presets on
// every song the plugin is used on. Minimum pass: 4.0 s of signal.
void RadioReadyProcessor::resetLearnAccumulators()
{
    std::fill (std::begin (learnHistogram), std::end (learnHistogram), 0.0);
    learnSubSum = 0.0;
    learnSubSamples = 0.0;
    std::fill (std::begin (learnRingSum), std::end (learnRingSum), 0.0);
    std::fill (std::begin (learnRingSamples), std::end (learnRingSamples), 0.0);
    learnRingSlot = 0;
    learnRingCount = 0;
    for (auto& sum : learnBandSum)
        sum = 0.0;
    learnOverallSum = 0.0;
    learnSignalSamples = 0.0;
    learnSilenceSeconds = 0.0;
    learnElapsedSeconds.store (0.0f, std::memory_order_relaxed);
}

//==============================================================================
// Live spectrum (Run #42) - see PluginProcessor.h. Analysis only: copies
// the input into a FIFO and runs a 1024-point FFT when it fills. The
// audio itself is never touched, so this adds no latency and no
// distortion; the editor's EQ bars are driven by these real levels.
void RadioReadyProcessor::feedSpectrum (const juce::AudioBuffer<float>& buffer, int numChannels)
{
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    const auto* left = buffer.getReadPointer (0);
    const auto* right = numChannels > 1 ? buffer.getReadPointer (1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        const float mono = right != nullptr ? 0.5f * (left[i] + right[i]) : left[i];
        spectrumFifo[(size_t) spectrumFifoPos++] = mono;

        if (spectrumFifoPos >= spectrumFftSize)
        {
            spectrumFifoPos = 0;
            runSpectrumFft();
        }
    }
}

void RadioReadyProcessor::runSpectrumFft()
{
    // Hann window into the FFT work buffer (first half time domain,
    // second half zero - performFrequencyOnlyForwardTransform needs a
    // 2*N buffer and returns magnitudes in the first N/2 bins).
    const float twoPi = juce::MathConstants<float>::twoPi;
    for (int i = 0; i < spectrumFftSize; ++i)
    {
        const float w = 0.5f * (1.0f - std::cos (twoPi * (float) i / (float) (spectrumFftSize - 1)));
        spectrumFftData[(size_t) i] = spectrumFifo[(size_t) i] * w;
        spectrumFftData[(size_t) (spectrumFftSize + i)] = 0.0f;
    }

    spectrumFft.performFrequencyOnlyForwardTransform (spectrumFftData.data());

    // 8 log-spaced bands, 40 Hz - 20 kHz. Bin k sits at k*sr/N.
    static constexpr float bandEdges[9] = { 40.0f, 90.0f, 180.0f, 350.0f, 700.0f,
                                            1400.0f, 2800.0f, 5600.0f, 20000.0f };
    const double binHz = currentSampleRate / (double) spectrumFftSize;

    for (int b = 0; b < spectrumNumBands; ++b)
    {
        const int lo = juce::jmax (1, (int) (bandEdges[b] / binHz));
        const int hi = juce::jmin (spectrumFftSize / 2 - 1, (int) (bandEdges[b + 1] / binHz));
        double sum = 0.0;
        int count = 0;
        for (int k = lo; k <= hi; ++k)
        {
            sum += (double) spectrumFftData[(size_t) k];
            ++count;
        }
        // FFT magnitude for a sine of amplitude A is ~A*N/4 with a Hann
        // window, so divide back out to get a dBFS-ish level.
        const float level = count > 0 ? (float) (sum / (double) count * 4.0 / (double) spectrumFftSize) : 0.0f;
        const float db = juce::jlimit (-70.0f, 0.0f,
            juce::Decibels::gainToDecibels (level, -70.0f));

        // Fast attack, slow release - bars jump with the music and
        // fall back smoothly instead of flickering.
        const float prev = spectrumBandDb[b].load (std::memory_order_relaxed);
        const float coeff = db > prev ? 0.65f : 0.08f;
        spectrumBandDb[b].store (prev + coeff * (db - prev), std::memory_order_relaxed);
    }
}

void RadioReadyProcessor::updateLearn (double overallBlockMs, int numSamples)
{
    const bool armedParam = learnTrackParam->load (std::memory_order_relaxed) > 0.5f;

    // Transport state. Defaults to "playing" when the host offers no
    // playhead (e.g. the standalone app), so Learn never self-stops there.
    bool playing = true;
    if (auto* ph = getPlayHead())
        if (auto position = ph->getPosition())
            playing = position->getIsPlaying();

    // Keep the published target in step with the selector.
    {
        const int idx = juce::jlimit (0, 2, (int) std::lround (
            learnTargetParam->load (std::memory_order_relaxed)));
        static constexpr float targets[3] = { -14.0f, -13.0f, -16.0f };
        learnTargetLufs.store (targets[idx], std::memory_order_relaxed);
    }

    // Rising edge of the toggle: start a fresh pass. The previous result
    // (if any) stays applied while the new pass measures - the input
    // measurement is taken before the processing chain, so the applied
    // corrections never contaminate what is being learned.
    if (armedParam && ! learnPrevParam)
    {
        resetLearnAccumulators();
        learnArmed = true;
        learnAutoFinalized.store (false, std::memory_order_relaxed);
        cancelLearnGlide();
        // Run #48 (voice memory): snapshot the knob values this pass
        // starts from. finalizeLearn builds its fresh targets from
        // these start values and blends 50/50 with the stored learned
        // values when one is on record, so every pass refines the
        // voice's signature instead of starting over.
        learnStartClean = cleanParam->load (std::memory_order_relaxed);
        learnStartAir = airParam->load (std::memory_order_relaxed);
        learnStartLoud = loudParam->load (std::memory_order_relaxed);
        learnStartPunch = punchParam->load (std::memory_order_relaxed);
        if (! hasLearnedValues && learnStatus.load (std::memory_order_relaxed) == 2)
        {
            // Learned session from before Run #48 (no <LearnedValues>
            // child in the saved state): the knobs themselves carry the
            // last learned result, so seed the memory from them and the
            // blend still has a base.
            learnedClean = learnStartClean;
            learnedAir = learnStartAir;
            learnedLoud = learnStartLoud;
            learnedPunch = learnStartPunch;
            hasLearnedValues = true;
        }
        learnStartHadLearned = hasLearnedValues;
        learnStatus.store (1, std::memory_order_relaxed);
    }

    if (learnArmed)
    {
        const double elapsed = learnSignalSamples / currentSampleRate;
        const double blockSeconds = (double) numSamples / currentSampleRate;

        if (! armedParam)
        {
            // Button pressed again: finish, or discard a too-short pass.
            finalizeLearn (elapsed >= 4.0);
            learnArmed = false;
        }
        else if (learnWasPlaying && ! playing && learnSignalSamples > 0.0)
        {
            // Transport stopped: end the pass either way - apply it when
            // enough signal was heard, otherwise report it as too short.
            // (A stop with under 4 s of signal used to leave the status
            // stuck on LISTENING forever, because no branch fired.)
            // Run #42: only end the pass on a stop AFTER signal was
            // heard. Before this, arming LEARN while the transport was
            // stopped killed the pass as TOO SHORT on the very next
            // silent block, before the user could press play.
            finalizeLearn (elapsed >= 4.0);
            learnArmed = false;
            learnAutoFinalized.store (true, std::memory_order_relaxed);
        }
        else if (overallBlockMs > 1.0e-12)
        {
            learnSilenceSeconds = 0.0;

            // Accumulate this block (signal only).
            learnSignalSamples += (double) numSamples;
            learnOverallSum += overallBlockMs * (double) numSamples;
            for (int b = 0; b < numAnalysisBands; ++b)
                learnBandSum[b] += blockBandMeanSquare[b] * (double) numSamples;

            // Fold the block into 100 ms sub-buckets; each completed
            // sub-bucket completes an overlapping 400 ms window whose
            // loudness lands in the histogram.
            const double subTarget = juce::jmax (1.0, 0.1 * currentSampleRate);
            double remaining = (double) numSamples;

            while (remaining > 0.0)
            {
                const double take = juce::jmin (remaining, subTarget - learnSubSamples);
                learnSubSum += overallBlockMs * take;
                learnSubSamples += take;
                remaining -= take;

                if (learnSubSamples >= subTarget - 1.0e-9)
                {
                    learnRingSum[learnRingSlot] = learnSubSum;
                    learnRingSamples[learnRingSlot] = learnSubSamples;
                    learnRingSlot = (learnRingSlot + 1) % 4;
                    learnRingCount = juce::jmin (learnRingCount + 1, 4);
                    learnSubSum = 0.0;
                    learnSubSamples = 0.0;

                    if (learnRingCount == 4)
                    {
                        double sum = 0.0, count = 0.0;
                        for (int i = 0; i < 4; ++i)
                        {
                            sum += learnRingSum[i];
                            count += learnRingSamples[i];
                        }

                        const double z = count > 0.0 ? sum / count : 0.0;
                        if (z > 1.0e-12)
                        {
                            const double lufs = -0.691 + 10.0 * std::log10 (z);
                            const int bin = juce::jlimit (0, learnHistBins - 1,
                                (int) std::lround ((lufs - learnHistMin) / learnHistStep));
                            learnHistogram[bin] += 1.0;
                        }
                    }
                }
            }

            learnElapsedSeconds.store ((float) (learnSignalSamples / currentSampleRate),
                                       std::memory_order_relaxed);

            // Run #39: auto-finish while the transport is still playing.
            // Before this, the pass only ended on a second crown press, a
            // transport stop, or 3 s of silence, so letting a track run
            // left the crown gold forever. 4.0 s of signal is a complete
            // pass: apply it, flip to status 2 (red/black, LEARNED!
            // FINISHED), and let the editor switch the toggle off.
            if (learnSignalSamples / currentSampleRate >= 4.0)
            {
                finalizeLearn (true);
                learnArmed = false;
                learnAutoFinalized.store (true, std::memory_order_relaxed);
            }
        }
        else
        {
            // Silence while armed. Some hosts keep the plugin processing
            // after the transport stops - or roll past the end of the
            // song into digital silence - without ever reporting "not
            // playing", so the stop transition above never fires. A few
            // seconds of dead air ends the pass the same way, which
            // means LISTENING can never hang forever. (The gate is the
            // same -120 dBFS as the accumulator's, so real programme -
            // even a quiet breakdown - never trips this.)
            learnSilenceSeconds += blockSeconds;

            if (learnSilenceSeconds >= 3.0 && learnSignalSamples > 0.0)
            {
                finalizeLearn (elapsed >= 4.0);
                learnArmed = false;
                learnAutoFinalized.store (true, std::memory_order_relaxed);
            }

            // Run #42: armed but nothing ever played - 10 s of dead air
            // with zero signal heard. Report TOO SHORT instead of
            // hanging on gold forever waiting for audio that never came.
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

double RadioReadyProcessor::computeLearnIntegratedLoudness() const
{
    // Two-stage gating over the window histogram: absolute gate at
    // -70 LUFS first, then a relative gate 10 LU below that result.
    auto zOf = [] (double lufs) { return std::pow (10.0, (lufs + 0.691) / 10.0); };

    double sumZ = 0.0, count = 0.0;
    for (int b = 0; b < learnHistBins; ++b)
    {
        if (learnHistogram[b] <= 0.0)
            continue;

        const double centre = learnHistMin + ((double) b + 0.5) * learnHistStep;
        if (centre > -70.0)
        {
            sumZ += learnHistogram[b] * zOf (centre);
            count += learnHistogram[b];
        }
    }

    if (count <= 0.0)
        return std::numeric_limits<double>::quiet_NaN();

    const double firstPass = -0.691 + 10.0 * std::log10 (sumZ / count);
    const double relGate = juce::jmax (-70.0, firstPass - 10.0);

    sumZ = 0.0;
    count = 0.0;
    for (int b = 0; b < learnHistBins; ++b)
    {
        if (learnHistogram[b] <= 0.0)
            continue;

        const double centre = learnHistMin + ((double) b + 0.5) * learnHistStep;
        if (centre > relGate)
        {
            sumZ += learnHistogram[b] * zOf (centre);
            count += learnHistogram[b];
        }
    }

    if (count <= 0.0)
        return std::numeric_limits<double>::quiet_NaN();

    return -0.691 + 10.0 * std::log10 (sumZ / count);
}

void RadioReadyProcessor::turnLearnToggleOff()
{
    if (auto* learnParameter = apvts.getParameter ("learnTrack"))
        if (learnParameter->getValue() > 0.5f)
            learnParameter->setValueNotifyingHost (0.0f);
}


void RadioReadyProcessor::startLearnGlide (const char* id, float to01)
{
    if (learnGlideCount >= 6)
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

void RadioReadyProcessor::stepLearnGlide()
{
    if (learnGlideStepsLeft <= 0 || learnGlideCount == 0)
        return;
    const float t = 1.0f - (float) (learnGlideStepsLeft - 1) / (float) kLearnGlideSteps;
    const float eased = t * t * (3.0f - 2.0f * t); // smoothstep: ease onto the value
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

void RadioReadyProcessor::cancelLearnGlide()
{
    learnGlideCount = 0;
    learnGlideStepsLeft = 0;
}

void RadioReadyProcessor::finalizeLearn (bool applyResults)
{
    const double integrated = computeLearnIntegratedLoudness();

    if (! applyResults || ! std::isfinite (integrated) || learnSignalSamples <= 0.0)
    {
        // Too short, or nothing above the absolute gate: leave the
        // knobs exactly as they are (any previous learned result is
        // already in them) and just report that this pass did not land.
        learnStatus.store (3, std::memory_order_relaxed);
        turnLearnToggleOff();
        return;
    }

    const float target = learnTargetLufs.load (std::memory_order_relaxed);
    learnMeasuredLufs.store ((float) integrated, std::memory_order_relaxed);

    //--------------------------------------------------------------------------
    // Tonal balance over the whole pass, against the same radio reference
    // (and the same mapping) the Listen mode uses.
    const double overallAvg = learnOverallSum / learnSignalSamples;
    auto relDb = [&] (Band band)
    {
        const double bandAvg = learnBandSum[(int) band] / learnSignalSamples;
        return (float) (10.0 * std::log10 (juce::jmax (bandAvg, 1.0e-12))
                      - 10.0 * std::log10 (juce::jmax (overallAvg, 1.0e-12)));
    };

    constexpr float mudTargetRel = -13.0f;
    constexpr float presenceTargetRel = -11.0f;
    constexpr float airTargetRel = -15.0f;
    constexpr float deadband = 1.5f;

    // Run #29 (Element pattern): write the result into the REAL knobs
    // via setValueNotifyingHost, so the knobs visibly move and the result
    // saves as plain APVTS state. No hidden learn*Points layer any more.
    // The tonal deltas below are the same correction-point values the
    // old code computed - now added to the knob values instead of to a
    // hidden offset - each clamped to its knob's 0-100 range.
    float cleanDelta = 0.0f;
    const float mudExcess = relDb (Band::mud) - mudTargetRel;
    if (mudExcess > deadband)
        // Run #33: LEARN deltas capped at 20 points (was 35) and gentler
        // (x3, was x5) - a pass nudges the knobs, it never slams them.
        cleanDelta = juce::jmin (20.0f, (mudExcess - deadband) * 3.0f);

    float airDelta = 0.0f;
    const float deficit = 0.5f * juce::jmax (0.0f, presenceTargetRel - relDb (Band::presence))
                        + 0.5f * juce::jmax (0.0f, airTargetRel - relDb (Band::air));
    if (deficit > deadband)
        airDelta = juce::jmin (20.0f, (deficit - deadband) * 3.0f);

    //--------------------------------------------------------------------------
    // Loudness: project the pass onto the radio target. The correction
    // is a plain dB difference (target minus measured integrated),
    // clamped to +/-8 dB, converted into Loud points through the inverse
    // of the maximizer makeup curve (makeup dB = 18 * loud01^2) so the
    // projection holds at any knob position. The existing -1.0 dBFS
    // ceiling / limiter keeps true peak safe while the drive is applied.
    // Run #33: loudness correction capped at +/-5 dB (was +/-8).
    // Run #48 (voice memory): the fresh targets below are built from the
    // knob values at the START of this pass (learnStart*, captured when
    // the pass was armed), not from whatever the knobs hold at finalize
    // time, so the blend that follows has a well-defined base.
    const float gainDb = juce::jlimit (-5.0f, 5.0f, target - (float) integrated);
    const float base01 = juce::jlimit (0.0f, 1.0f,
        (learnStartLoud + loudCorrection) / 100.0f);
    const float desiredMakeup = juce::jlimit (0.0f, 18.0f, 18.0f * base01 * base01 + gainDb);
    const float total01 = std::sqrt (desiredMakeup / 18.0f);
    // total01 is the desired EFFECTIVE Loud (knob + live Listen
    // correction). Subtract the live Listen correction so the knob
    // itself lands on the projected value without double-counting it.
    // Run #33: one LEARN pass may move LOUD by at most 20 points, so
    // the master bus never jumps from gentle to driven in one pass.
    const float freshLoud = juce::jlimit (0.0f, 100.0f,
        juce::jlimit (learnStartLoud - 20.0f,
                      learnStartLoud + 20.0f,
                      total01 * 100.0f - loudCorrection));
    const float freshClean = juce::jlimit (0.0f, 100.0f, learnStartClean + cleanDelta);
    const float freshAir = juce::jlimit (0.0f, 100.0f, learnStartAir + airDelta);
    // Run #46: PUNCH moves with LEARN too (was the one knob that never
    // moved) - it follows the loudness correction, capped at +/-20.
    const float freshPunch = juce::jlimit (0.0f, 100.0f,
        juce::jlimit (learnStartPunch - 20.0f,
                      learnStartPunch + 20.0f,
                      learnStartPunch + gainDb * 2.0f));

    // Run #48: VOICE MEMORY (BLUEPRINT section 3). A LEARN pass no
    // longer starts over from factory defaults: when a learned result is
    // already on record (hasLearnedValues - this session, or restored
    // from the <LearnedValues> state child after reload), the new
    // measurement is blended 50/50 with the stored learned values, so
    // the plugin gets closer to THIS voice's signature sound every time
    // LEARN runs instead of re-learning from scratch. First pass ever:
    // no stored values, so the fresh measurement lands whole. The blend
    // also halves any single-pass jump, on top of the +/-20 caps above.
    // Any voice, any singer/rapper, any mic - the memory is only ever
    // of what was measured, never of one person.
    const float finalClean = learnStartHadLearned ? 0.5f * (freshClean + learnedClean) : freshClean;
    const float finalAir = learnStartHadLearned ? 0.5f * (freshAir + learnedAir) : freshAir;
    const float finalLoud = learnStartHadLearned ? 0.5f * (freshLoud + learnedLoud) : freshLoud;
    const float finalPunch = learnStartHadLearned ? 0.5f * (freshPunch + learnedPunch) : freshPunch;

    // Store the blended result as the new voice memory (and the B side
    // of the A-B button). The knobs themselves carry it too - the glide
    // below writes the same values into the real knobs, so the result
    // survives reload as plain APVTS state plus the LearnApplied flag.
    learnedClean = finalClean;
    learnedAir = finalAir;
    learnedLoud = finalLoud;
    learnedPunch = finalPunch;
    hasLearnedValues = true;

    // Run #48: LEARN sets a sensible ride amount (25) - but never
    // forces it on. If the user turned the ride OFF (0), it stays off.
    if (rideParam != nullptr && rideParam->load (std::memory_order_relaxed) > 0.5f)
        if (auto* rideParameter = apvts.getParameter ("ride"))
            rideParameter->setValueNotifyingHost (rideParameter->convertTo0to1 (25.0f));

    // Run #46: learned values GLIDE to their new spots over ~24 blocks
    // (~0.5 s) instead of jumping, so the jeweled knobs visibly turn
    // and the gold numbers count to the learned values.
    startLearnGlide ("clean", finalClean / 100.0f);

    startLearnGlide ("air", finalAir / 100.0f);

    startLearnGlide ("loud", finalLoud / 100.0f);
    startLearnGlide ("punch", finalPunch / 100.0f);
    learnGlideStepsLeft = kLearnGlideSteps;

    learnStatus.store (2, std::memory_order_relaxed);
    turnLearnToggleOff();
}

//==============================================================================
void RadioReadyProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    cancelLearnGlide();

    // Run #48: TRUE latency, reported to the host. Radio Ready has no
    // lookahead, no FFT in the audio path (the spectrum FFT is analysis
    // only) and no pitch shifting - every stage is a minimum-phase IIR
    // or a per-sample waveshaper, so the chain is zero-latency and the
    // host must be told 0. Reporting any non-zero value here would
    // misalign the master bus against every other track in LUNA.
    // (BLUEPRINT section 3: no hard-coded wrong latency.)
    setLatencySamples (0);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels = static_cast<juce::uint32> (getTotalNumOutputChannels());

    highPassFilter.prepare (spec);
    mudFilter.prepare (spec);
    presenceFilter.prepare (spec);
    airShelfFilter.prepare (spec);
    pocketCrowdFilter.prepare (spec);
    pocketLiftFilter.prepare (spec);
    glueCompressor.prepare (spec);
    // Run #48: Character tilt shelves.
    characterLowShelf.prepare (spec);
    characterHighShelf.prepare (spec);

    highPassFilter.reset();
    mudFilter.reset();
    presenceFilter.reset();
    airShelfFilter.reset();
    pocketCrowdFilter.reset();
    pocketLiftFilter.reset();
    glueCompressor.reset();
    characterLowShelf.reset();
    characterHighShelf.reset();

    updatePocketFilters (0.0f, 0.0f); // transparent until Pocket asks for more

    // Listen analysis filter bank.
    *analysisFilters[(int) Band::sub].state =
        *juce::dsp::IIR::Coefficients<float>::makeLowPass (sampleRate, 120.0, 0.707);
    *analysisFilters[(int) Band::mud].state =
        *juce::dsp::IIR::Coefficients<float>::makeBandPass (sampleRate, 300.0, 1.1);
    *analysisFilters[(int) Band::mids].state =
        *juce::dsp::IIR::Coefficients<float>::makeBandPass (sampleRate, 1000.0, 0.5);
    *analysisFilters[(int) Band::presence].state =
        *juce::dsp::IIR::Coefficients<float>::makeBandPass (sampleRate, 4000.0, 0.8);
    *analysisFilters[(int) Band::air].state =
        *juce::dsp::IIR::Coefficients<float>::makeHighPass (sampleRate, 9000.0, 0.707);

    for (auto& filter : analysisFilters)
    {
        filter.prepare (spec);
        filter.reset();
    }

    // Run #45: sized generously (8192 samples), not exactly to the
    // prepare block size. LUNA can hand a block bigger than the one
    // prepareToPlay saw when the chain changes; the old exact sizing
    // made runAnalysis silently skip every such block, so Listen /
    // LEARN stopped hearing the input mid-chain.
    analysisBuffer.setSize (getTotalNumOutputChannels(), 8192);
    analysisBuffer.clear();

    for (auto& ms : bandMeanSquare)
        ms = 0.0;
    for (auto& ms : blockBandMeanSquare)
        ms = 0.0;
    pocketActivity = 0.0f;
    currentBpm = 0.0f;
    lastPocketCrowdDb = 999.0f;
    lastPocketLiftDb = 999.0f;
    overallMeanSquare = 0.0;
    momentaryMeanSquare = 0.0;
    peakEnvelope = 0.0f;
    cleanCorrection = 0.0f;
    airCorrection = 0.0f;
    loudCorrection = 0.0f;

    // Learn Track: any pass in progress is dropped. A learned result
    // now lives in the real knobs (plain APVTS state), so there is no
    // separate learned-result flag to restore here - like Element, the
    // crown starts gold (status 0) after a reload; the knobs
    // themselves carry the learned values.
    resetLearnAccumulators();
    learnArmed = false;
    learnPrevParam = learnTrackParam->load (std::memory_order_relaxed) > 0.5f;
    learnWasPlaying = true;

    // Run #45: only a pass still in progress is dropped. A landed pass
    // (status 2, red/black crown) must survive re-prepare: LUNA
    // re-prepares the chain whenever a plugin is added, moved or
    // removed, and the old unconditional reset wiped the crown back to
    // gold every time the chain changed.
    if (learnStatus.load (std::memory_order_relaxed) == 1)
        learnStatus.store (0, std::memory_order_relaxed);

    inputGainSmooth.reset (sampleRate, 0.02);
    outputGainSmooth.reset (sampleRate, 0.02);
    loudDriveSmooth.reset (sampleRate, 0.05);
    inputGainSmooth.setCurrentAndTargetValue (1.0f);
    outputGainSmooth.setCurrentAndTargetValue (1.0f);
    loudDriveSmooth.setCurrentAndTargetValue (1.0f);
    saturationDriveSmooth = 1.0f;

    // Run #48: gain ride starts neutral (0 dB correction, envelope at
    // the -14 LUFS target) and the Character stage is forced to refresh
    // its coefficients on the first block.
    rideGainSmooth.reset (sampleRate, 0.10);
    rideGainSmooth.setCurrentAndTargetValue (1.0f);
    rideEnvelopeDb = -14.0;
    rideSumSquares = 0.0;
    lastCharacter = -1.0f; // force coefficient update on first block

    // Run #48: the voice memory (learnedClean/Air/Loud/Punch,
    // hasLearnedValues) is deliberately NOT reset here. LUNA
    // re-prepares the chain whenever a plugin is added, moved or
    // removed, and wiping the memory then would make the plugin forget
    // the voice on every chain change - the same bug Run #45 fixed for
    // the learn status. The memory lives in the APVTS knobs and the
    // <LearnedValues> state child, and only a new landed LEARN pass
    // (or a fresh session) changes it.

    limiterEnvelope = 0.0f;
    limiterGain = 1.0f;
    gainReductionSmooth = 0.0f;

    lastClean = -1.0f; // force coefficient update on first block
    lastAir = -1.0f;
}

void RadioReadyProcessor::releaseResources() {}

bool RadioReadyProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Stereo mix / master bus only, by design.
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================
void RadioReadyProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                        juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const auto numChannels = juce::jmin (2, buffer.getNumChannels());
    const auto numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    stepLearnGlide();

    // Run #42: feed the live spectrum analyzer from the raw input,
    // before any processing - and before the bypass early-return, so
    // the EQ bars stay alive on the input even while bypassed.
    feedSpectrum (buffer, numChannels);

    const bool bypassed = bypassParam->load (std::memory_order_relaxed) > 0.5f;

    if (bypassed)
    {
        // Run #45: flush the wet state once, on bypass entry. The glue
        // compressor and the limiter were holding envelopes and gain
        // from before the bypass, so the first bars back in could duck
        // or burst. Resetting here means the chain comes back clean.
        if (! wasBypassed)
        {
            glueCompressor.reset();
            limiterEnvelope = 0.0f;
            limiterGain = 1.0f;
            // Run #48: the gain ride comes back neutral too, so a
            // bypassed stretch cannot leave a stale correction behind.
            rideGainSmooth.setCurrentAndTargetValue (1.0f);
            rideEnvelopeDb = -14.0;
            rideSumSquares = 0.0;
            wasBypassed = true;
        }

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto peak = buffer.getMagnitude (ch, 0, numSamples);
            inputLevel[ch].store (peak, std::memory_order_relaxed);
            outputLevel[ch].store (peak, std::memory_order_relaxed);
        }
        gainReductionDb.store (0.0f, std::memory_order_relaxed);
        gainReductionSmooth = 0.0f;
        return;
    }

    wasBypassed = false;

    // Effective knob values: the knob settings (a learned result is
    // already written into the knobs by finalizeLearn, Run #29) plus
    // the live Listen corrections (zero when Listen is off, so manual
    // behaviour is exactly as before).
    const auto clean01 = juce::jlimit (0.0f, 1.0f,
        (cleanParam->load (std::memory_order_relaxed) + cleanCorrection) / 100.0f);
    const auto punch01 = juce::jlimit (0.0f, 1.0f, punchParam->load (std::memory_order_relaxed) / 100.0f);
    const auto air01 = juce::jlimit (0.0f, 1.0f,
        (airParam->load (std::memory_order_relaxed) + airCorrection) / 100.0f);
    const auto pocket01 = juce::jlimit (0.0f, 1.0f,
        pocketParam->load (std::memory_order_relaxed) / 100.0f);
    const auto loud01 = juce::jlimit (0.0f, 1.0f,
        (loudParam->load (std::memory_order_relaxed) + loudCorrection) / 100.0f);

    //--------------------------------------------------------------------------
    // 1. Input trim (smoothed ramp)
    {
        const auto target = juce::Decibels::decibelsToGain (
            inputGainParam->load (std::memory_order_relaxed));
        const auto start = inputGainSmooth.getCurrentValue();
        inputGainSmooth.setTargetValue (target);
        const auto end = inputGainSmooth.skip (numSamples);
        buffer.applyGainRamp (0, numSamples, start, end);
    }

    // Run #48: input soft clip (see softClipInput) - immediately after
    // the input trim, before the main chain and before the input meter,
    // so the meter shows what the chain actually receives. A plain
    // per-sample loop: no allocation on the audio thread.
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* data = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
            data[i] = softClipInput (data[i]);
    }

    for (int ch = 0; ch < numChannels; ++ch)
        inputLevel[ch].store (buffer.getMagnitude (ch, 0, numSamples),
                              std::memory_order_relaxed);

    // Host tempo, for the Pocket detector's beat-timed release. When the
    // host reports no tempo, currentBpm stays 0 and Pocket falls back to
    // its fixed release (the editor's Pocket panel says which is live).
    if (auto* ph = getPlayHead())
        if (auto position = ph->getPosition())
            if (auto bpm = position->getBpm())
                currentBpm = (float) *bpm;

    // Listen analysis runs on the trimmed input, before the chain, and
    // refreshes the correction amounts used by the stages below.
    runAnalysis (buffer, numChannels);

    juce::dsp::AudioBlock<float> block (buffer);
    juce::dsp::ProcessContextReplacing<float> context (block);

    //--------------------------------------------------------------------------
    // 2. Clean stage: 35 Hz high-pass + mud cut
    if (std::abs (clean01 - lastClean) > 0.001f)
    {
        updateCleanFilters (clean01);
        lastClean = clean01;
    }
    highPassFilter.process (context);
    mudFilter.process (context);

    //--------------------------------------------------------------------------
    // 3. Glue compressor: Punch blends threshold (-4..-18 dB) and
    //    ratio (2:1 .. 4:1). Slow attack, medium release.
    glueCompressor.setThreshold (-4.0f - 14.0f * punch01);
    glueCompressor.setRatio (2.0f + 2.0f * punch01);
    glueCompressor.setAttack (30.0f);
    glueCompressor.setRelease (150.0f);

    float prePeak = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
        prePeak = juce::jmax (prePeak, buffer.getMagnitude (ch, 0, numSamples));

    glueCompressor.process (context);

    float postPeak = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
        postPeak = juce::jmax (postPeak, buffer.getMagnitude (ch, 0, numSamples));

    float compGrDb = 0.0f;
    if (prePeak > 1.0e-5f && postPeak > 1.0e-5f && postPeak < prePeak)
        compGrDb = juce::jlimit (0.0f, 24.0f,
                                 juce::Decibels::gainToDecibels (prePeak / postPeak));

    //--------------------------------------------------------------------------
    // 4. Presence + Air EQ
    if (std::abs (air01 - lastAir) > 0.001f)
    {
        updateAirFilters (air01);
        lastAir = air01;
    }
    presenceFilter.process (context);
    airShelfFilter.process (context);

    //--------------------------------------------------------------------------
    // 5. Pocket: the vocal-groove stage. The detector envelope
    //    (pocketActivity, refreshed by runAnalysis above - fast ~8 ms
    //    attack, release timed to one eighth note at the host tempo)
    //    drives a dynamic crowd dip at 350 Hz (up to -2.5 dB) and a
    //    voice lift at 3 kHz (up to +1.5 dB), both scaled by the POCKET
    //    knob. Coefficients refresh at block rate only when the target
    //    gains actually move, so a steady groove costs nothing.
    {
        const float crowdDb = -2.5f * pocket01 * pocketActivity;
        const float liftDb = 1.5f * pocket01 * pocketActivity;

        if (std::abs (crowdDb - lastPocketCrowdDb) > 0.02f
            || std::abs (liftDb - lastPocketLiftDb) > 0.02f)
        {
            updatePocketFilters (crowdDb, liftDb);
            lastPocketCrowdDb = crowdDb;
            lastPocketLiftDb = liftDb;
        }

        pocketCrowdFilter.process (context);
        pocketLiftFilter.process (context);
    }

    //--------------------------------------------------------------------------
    // 6 + 7. Saturation (drive tied to Loud) -> maximizer (makeup gain from
    // Loud, stereo-linked peak limiter, -1.0 dBFS ceiling) -> output trim
    // -> final ceiling safety clamp.
    const float ceiling = juce::Decibels::decibelsToGain (ceilingDb);

    // Loud at 0 = no makeup; Loud at 100 = +18 dB push (gentle curve).
    const auto makeupTarget = juce::Decibels::decibelsToGain (18.0f * loud01 * loud01);
    loudDriveSmooth.setTargetValue (makeupTarget);

    // Saturation drive: 1.0 (subtle) rising to ~2.2 as Loud increases.
    const float satDriveTarget = 1.0f + 1.2f * loud01;
    const float satSmoothCoef = 1.0f - std::exp (-1.0f / (0.03f * (float) currentSampleRate));

    // Limiter envelope / gain-smoothing coefficients.
    const float sr = (float) currentSampleRate;
    const float envAttack = std::exp (-1.0f / (0.0001f * sr));   // ~0.1 ms
    const float envRelease = std::exp (-1.0f / (0.100f * sr));   // ~100 ms
    const float gainAttack = std::exp (-1.0f / (0.0002f * sr));  // ~0.2 ms
    const float gainRelease = std::exp (-1.0f / (0.060f * sr));  // ~60 ms

    auto* channelData0 = buffer.getWritePointer (0);
    auto* channelData1 = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    float limiterGrDb = 0.0f;
    // Run #48: fresh ride accumulator for this block (filled inside the
    // limiter loop below from the post-limiter samples - no extra pass).
    rideSumSquares = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        // Saturation (per channel, same drive) with 1/drive level compensation
        saturationDriveSmooth += satSmoothCoef * (satDriveTarget - saturationDriveSmooth);
        const float drive = saturationDriveSmooth;

        float l = std::tanh (drive * channelData0[i]) / drive;
        float r = channelData1 != nullptr ? std::tanh (drive * channelData1[i]) / drive : l;

        // Maximizer makeup gain (smoothed)
        const float makeup = loudDriveSmooth.getNextValue();
        l *= makeup;
        r *= makeup;

        // Stereo-linked peak envelope
        const float peak = juce::jmax (std::abs (l), std::abs (r));
        if (peak > limiterEnvelope)
            limiterEnvelope = peak + envAttack * (limiterEnvelope - peak);
        else
            limiterEnvelope = peak + envRelease * (limiterEnvelope - peak);

        const float targetGain = limiterEnvelope > ceiling ? ceiling / limiterEnvelope : 1.0f;
        if (targetGain < limiterGain)
            limiterGain = targetGain + gainAttack * (limiterGain - targetGain);
        else
            limiterGain = targetGain + gainRelease * (limiterGain - targetGain);

        l *= limiterGain;
        r *= limiterGain;

        // Run #48: feed the gain-ride envelope follower with the
        // post-limiter signal (mono counts once, stereo counts both).
        rideSumSquares += (double) l * (double) l;
        if (channelData1 != nullptr)
            rideSumSquares += (double) r * (double) r;

        if (limiterGain < 1.0f)
            limiterGrDb = juce::jmax (limiterGrDb,
                                      juce::Decibels::gainToDecibels (1.0f / limiterGain));

        channelData0[i] = l;
        if (channelData1 != nullptr)
            channelData1[i] = r;
    }

    //--------------------------------------------------------------------------
    // Run #48: Character stage - a SEPARATE downstream stage (tilt
    // shelves + a small width change; exact mapping in
    // updateCharacterFilters). Coefficients refresh only when the knob
    // moves (Run #45 rule). At character 50 the shelves are exactly
    // unity and the width gain is exactly 1.0, so the stage is
    // transparent there; it never writes into any other knob's value.
    {
        const float character01 = juce::jlimit (0.0f, 1.0f,
            characterParam->load (std::memory_order_relaxed) / 100.0f);
        if (std::abs (character01 - lastCharacter) > 0.001f)
        {
            updateCharacterFilters (character01);
            lastCharacter = character01;
        }
        characterLowShelf.process (context);
        characterHighShelf.process (context);

        // Width: scale the stereo side signal by 1 + 0.12*t, where
        // t = character01*2-1 (-1 bedroom .. +1 big stage). At 50 the
        // gain is exactly 1.0, so this pass is identity.
        if (numChannels > 1)
        {
            const float sideGain = 1.0f + 0.12f * (character01 * 2.0f - 1.0f);
            auto* lData = buffer.getWritePointer (0);
            auto* rData = buffer.getWritePointer (1);
            for (int i = 0; i < numSamples; ++i)
            {
                const float mid = 0.5f * (lData[i] + rData[i]);
                const float side = 0.5f * (lData[i] - rData[i]) * sideGain;
                lData[i] = mid + side;
                rData[i] = mid - side;
            }
        }
    }

    //--------------------------------------------------------------------------
    // Run #48: Gain ride. A slow envelope follower on the post-limiter,
    // post-Character level gently rides the gain toward the -14 LUFS
    // target: attack ~300 ms (level rising), release ~800 ms (level
    // falling), correction clamped to +/-3 dB and scaled by the ride
    // knob (ride 25 rides at most +/-0.75 dB, ride 100 the full +/-3
    // dB). The correction is smoothed (rideGainSmooth, 100 ms ramp) and
    // applied BEFORE the output trim, and the -1 dBFS ceiling clamp
    // still runs after the output trim, so the ride can never clip and
    // never pump. 0 = off (gain pinned at 1.0). Silence below -60 dBFS
    // does not move the envelope, so the ride never boosts noise.
    {
        const float ride01 = juce::jlimit (0.0f, 1.0f,
            rideParam->load (std::memory_order_relaxed) / 100.0f);

        if (ride01 > 0.001f)
        {
            const double meanSquare = rideSumSquares / (double) (numSamples * numChannels);
            const float blockDb = juce::Decibels::gainToDecibels (
                (float) std::sqrt (std::max (meanSquare, 1.0e-12)), -70.0f);

            if (blockDb > -60.0f)
            {
                const double blockSeconds = (double) numSamples / currentSampleRate;
                const double tau = blockDb > rideEnvelopeDb ? 0.300 : 0.800;
                const double alpha = 1.0 - std::exp (-blockSeconds / tau);
                rideEnvelopeDb += alpha * ((double) blockDb - rideEnvelopeDb);
            }

            // Block RMS in dBFS is used as the loudness estimate here -
            // the same approximation LEARN documents - so the ride and
            // LEARN agree on the -14 target.
            const float correctionDb = juce::jlimit (-3.0f, 3.0f,
                (float) (-14.0 - rideEnvelopeDb)) * ride01;
            rideGainSmooth.setTargetValue (
                juce::Decibels::decibelsToGain (correctionDb));
        }
        else
        {
            rideGainSmooth.setTargetValue (1.0f);
        }

        const float rideStart = rideGainSmooth.getCurrentValue();
        const float rideEnd = rideGainSmooth.skip (numSamples);
        buffer.applyGainRamp (0, numSamples, rideStart, rideEnd);
    }

    //--------------------------------------------------------------------------
    // Output trim (smoothed ramp), then a final soft safety clamp so the
    // -1.0 dBFS ceiling holds even if the output trim is pushed up.
    // Run #45: soft knee instead of the old hard jlimit (see
    // softClipToCeiling above) - no hard clip edge on transients.
    {
        const auto target = juce::Decibels::decibelsToGain (
            outputGainParam->load (std::memory_order_relaxed));
        const auto start = outputGainSmooth.getCurrentValue();
        outputGainSmooth.setTargetValue (target);
        const auto end = outputGainSmooth.skip (numSamples);
        buffer.applyGainRamp (0, numSamples, start, end);
    }

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* data = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
            data[i] = softClipToCeiling (data[i], ceiling);

        outputLevel[ch].store (buffer.getMagnitude (ch, 0, numSamples),
                               std::memory_order_relaxed);
    }

    //--------------------------------------------------------------------------
    // Combined gain-reduction meter (compressor + limiter), with fall-off.
    const float totalGr = compGrDb + limiterGrDb;
    gainReductionSmooth = totalGr > gainReductionSmooth
                              ? totalGr
                              : gainReductionSmooth * 0.9f;
    gainReductionDb.store (gainReductionSmooth, std::memory_order_relaxed);
}

//==============================================================================
float RadioReadyProcessor::getInputLevel (int channel) const noexcept
{
    return inputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

float RadioReadyProcessor::getOutputLevel (int channel) const noexcept
{
    return outputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* RadioReadyProcessor::createEditor()
{
    return new RadioReadyEditor (*this);
}

void RadioReadyProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // Run #29: plain APVTS XML only, like Gutta Element. A learned
    // result now lives in the real knobs, so it is already part of the
    // APVTS state - there is no separate Learn element to save any more.
    // (Old sessions saved with the GuttaRadioReadyState wrapper still
    // load - see setStateInformation.)
    if (auto paramsXml = apvts.copyState().createXml())
    {
        // Run #30: persist the crown (see Element). learnStatus is
        // runtime-only, so without this a reloaded learned session
        // started gold again even though the knobs held the result.
        if (learnStatus.load (std::memory_order_relaxed) == 2)
        {
            auto* applied = new juce::XmlElement ("LearnApplied");
            applied->setAttribute ("value", 1);
            paramsXml->addChildElement (applied);
        }
        // Run #48: persist the voice memory (BLUEPRINT section 3).
        // The learned knob values themselves are already plain APVTS
        // state, but the stored learned values are what the NEXT pass
        // blends with and what the A-B button's B side plays - so they
        // are saved as their own child and restored in
        // setStateInformation. Without this, a reload would keep the
        // sound but lose the memory of how it was learned.
        if (hasLearnedValues)
        {
            auto* learned = new juce::XmlElement ("LearnedValues");
            learned->setAttribute ("clean", (double) learnedClean);
            learned->setAttribute ("air", (double) learnedAir);
            learned->setAttribute ("loud", (double) learnedLoud);
            learned->setAttribute ("punch", (double) learnedPunch);
            paramsXml->addChildElement (learned);
        }
        copyXmlToBinary (*paramsXml, destData);
    }
}

void RadioReadyProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // Run #29: plain APVTS XML is the state format (Element pattern).
    // The old GuttaRadioReadyState wrapper is still accepted, so old
    // sessions / presets load: its APVTS child is restored, and its
    // <Learn> clean/air/loud points - which the old code kept as a
    // hidden offset on top of the knobs - are folded into the real
    // knobs with setValueNotifyingHost, so the session sounds exactly
    // as it did (the Listen correction is 0 at load time, so adding the
    // points to the knobs restores the old effective values). The
    // measured/target LUFS and the applied status are restored too,
    // so the crown still shows red/black for an old learned session.
    auto resetLearnDisplay = [this]
    {
        learnArmed = false;
        learnMeasuredLufs.store (0.0f, std::memory_order_relaxed);
        learnStatus.store (0, std::memory_order_relaxed);
    };

    // Run #48: the voice memory is rebuilt by whichever branch below
    // restores the state - a failed / empty load leaves no memory.
    hasLearnedValues = false;

    auto syncTargetFromParam = [this]
    {
        const int idx = juce::jlimit (0, 2, (int) std::lround (
            learnTargetParam->load (std::memory_order_relaxed)));
        static constexpr float targets[3] = { -14.0f, -13.0f, -16.0f };
        learnTargetLufs.store (targets[idx], std::memory_order_relaxed);
    };

    auto applyOldLearnPointsToKnobs = [this] (float cleanPoints, float airPoints, float loudPoints)
    {
        if (auto* cleanParameter = apvts.getParameter ("clean"))
            cleanParameter->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f,
                (cleanParam->load (std::memory_order_relaxed) + cleanPoints) / 100.0f));

        if (auto* airParameter = apvts.getParameter ("air"))
            airParameter->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f,
                (airParam->load (std::memory_order_relaxed) + airPoints) / 100.0f));

        if (auto* loudParameter = apvts.getParameter ("loud"))
            loudParameter->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f,
                (loudParam->load (std::memory_order_relaxed) + loudPoints) / 100.0f));
    };

    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            // Plain APVTS state (current format, and pre-Learn states).
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            resetLearnDisplay();
            syncTargetFromParam();
            // Run #30: restore the crown from the LearnApplied child
            // written by getStateInformation (see above). resetLearnDisplay
            // runs first, so this must come after it.
            if (auto* applied = xml->getChildByName ("LearnApplied"))
                if (applied->getIntAttribute ("value", 0) != 0)
                    learnStatus.store (2, std::memory_order_relaxed);
            // Run #48: restore the voice memory from the <LearnedValues>
            // child (see getStateInformation). No child means no stored
            // memory - a fresh session, or one saved before Run #48.
            // (A pre-Run-48 learned session still recovers its memory
            // from the knobs when the next pass is armed - see
            // updateLearn - because the knobs hold the learned result.)
            if (auto* learned = xml->getChildByName ("LearnedValues"))
            {
                learnedClean = (float) learned->getDoubleAttribute ("clean", 30.0);
                learnedAir = (float) learned->getDoubleAttribute ("air", 30.0);
                learnedLoud = (float) learned->getDoubleAttribute ("loud", 40.0);
                learnedPunch = (float) learned->getDoubleAttribute ("punch", 35.0);
                hasLearnedValues = true;
            }
        }
        else if (xml->hasTagName ("GuttaRadioReadyState"))
        {
            // Old wrapper format: restore the parameters, then fold
            // the stored Learn points into the knobs (see above).
            float oldCleanPoints = 0.0f, oldAirPoints = 0.0f, oldLoudPoints = 0.0f;
            bool oldApplied = false;

            learnMeasuredLufs.store (0.0f, std::memory_order_relaxed);

            for (auto* child : xml->getChildIterator())
            {
                if (child->hasTagName (apvts.state.getType()))
                {
                    apvts.replaceState (juce::ValueTree::fromXml (*child));
                }
                else if (child->hasTagName ("Learn"))
                {
                    oldCleanPoints = (float) child->getDoubleAttribute ("cleanPoints", 0.0);
                    oldAirPoints = (float) child->getDoubleAttribute ("airPoints", 0.0);
                    oldLoudPoints = (float) child->getDoubleAttribute ("loudPoints", 0.0);

                    learnMeasuredLufs.store (
                        (float) child->getDoubleAttribute ("measuredLufs", 0.0),
                        std::memory_order_relaxed);
                    learnTargetLufs.store (
                        (float) child->getDoubleAttribute ("targetLufs", -14.0),
                        std::memory_order_relaxed);

                    oldApplied = child->getIntAttribute ("applied", 0) != 0;
                }
            }

            learnArmed = false;

            if (oldApplied && (oldCleanPoints != 0.0f || oldAirPoints != 0.0f || oldLoudPoints != 0.0f))
                applyOldLearnPointsToKnobs (oldCleanPoints, oldAirPoints, oldLoudPoints);

            learnStatus.store (oldApplied ? 2 : 0, std::memory_order_relaxed);

            // Run #48: seed the voice memory from the folded knobs when
            // the old session had a learned result (the old format kept
            // no punch point, so punch seeds from the knob as it stands).
            if (oldApplied)
            {
                learnedClean = cleanParam->load (std::memory_order_relaxed);
                learnedAir = airParam->load (std::memory_order_relaxed);
                learnedLoud = loudParam->load (std::memory_order_relaxed);
                learnedPunch = punchParam->load (std::memory_order_relaxed);
                hasLearnedValues = true;
            }
        }
    }
}

//==============================================================================
// Standard JUCE plugin entry point.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RadioReadyProcessor();
}
