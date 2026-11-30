#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <array>
#include <atomic>
#include <cmath>

//==============================================================================
// Run #45: live spectrum, now per instance. Until Run #44 the FFT, the
// FIFO and the band levels lived as file-scope statics in this .cpp
// (the header was not in the upload set), so two Element instances in
// one session - a chain, or two tracks - shared one analyzer and
// corrupted each other's EQ bars. The state now lives in
// PluginProcessor.h (which is in the Run #45 upload set) and the
// editor reads it through getSpectrumBandDb(). Analysis only: a
// 1024-point FFT of the input, no latency, no audio change.
void GuttaElementProcessor::runSpectrumFft()
{
    // Hann window into the FFT work buffer (first half time domain,
    // second half zero - performFrequencyOnlyForwardTransform needs
    // a 2*N buffer and returns magnitudes in the first N/2 bins).
    const float twoPi = juce::MathConstants<float>::twoPi;
    for (int i = 0; i < 1024; ++i)
    {
        const float w = 0.5f * (1.0f - std::cos (twoPi * (float) i / 1023.0f));
        spectrumFftData[i] = spectrumFifo[i] * w;
        spectrumFftData[1024 + i] = 0.0f;
    }

    spectrumFft.performFrequencyOnlyForwardTransform (spectrumFftData);

    // 8 log-spaced bands, 40 Hz - 20 kHz. Bin k sits at k*sr/N.
    static constexpr float bandEdges[9] = { 40.0f, 90.0f, 180.0f, 350.0f, 700.0f,
                                            1400.0f, 2800.0f, 5600.0f, 20000.0f };
    const double binHz = currentSampleRate / 1024.0;

    for (int b = 0; b < 8; ++b)
    {
        const int lo = juce::jmax (1, (int) (bandEdges[b] / binHz));
        const int hi = juce::jmin (511, (int) (bandEdges[b + 1] / binHz));
        double sum = 0.0;
        int count = 0;
        for (int k = lo; k <= hi; ++k)
        {
            sum += (double) spectrumFftData[k];
            ++count;
        }
        // FFT magnitude for a sine of amplitude A is ~A*N/4 with a
        // Hann window, so divide back out to a dBFS-ish level.
        const float level = count > 0 ? (float) (sum / (double) count * 4.0 / 1024.0) : 0.0f;
        const float db = juce::jlimit (-70.0f, 0.0f,
            juce::Decibels::gainToDecibels (level, -70.0f));

        // Fast attack, slow release - bars jump with the music and
        // fall back smoothly instead of flickering.
        const float prev = spectrumBandDb[b].load (std::memory_order_relaxed);
        const float coeff = db > prev ? 0.65f : 0.08f;
        spectrumBandDb[b].store (prev + coeff * (db - prev),
                                 std::memory_order_relaxed);
    }
}

void GuttaElementProcessor::feedSpectrum (const juce::AudioBuffer<float>& buffer,
                                          int numChannels)
{
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    const auto* left = buffer.getReadPointer (0);
    const auto* right = numChannels > 1 ? buffer.getReadPointer (1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        const float mono = right != nullptr ? 0.5f * (left[i] + right[i]) : left[i];
        spectrumFifo[spectrumFifoPos++] = mono;

        if (spectrumFifoPos >= 1024)
        {
            spectrumFifoPos = 0;
            runSpectrumFft();
        }
    }
}

// Editor bridge: band level in dBFS, -70..0, for this instance.
float GuttaElementProcessor::getSpectrumBandDb (int band) const noexcept
{
    if (band < 0 || band >= 8) return -70.0f;
    return spectrumBandDb[band].load (std::memory_order_relaxed);
}

//==============================================================================
// Run #45: allocation-free coefficient updates. JUCE's
// Coefficients::make* factories return a fresh heap object (new
// Coefficients) on every call, so assigning one inside processBlock
// allocates on the audio thread. The ArrayCoefficients factories
// return the exact same six numbers as a stack std::array instead;
// writing those straight into the existing Coefficients object (via
// its public getRawCoefficients()) changes the sound in no way at all
// and allocates nothing. updateEqFilters below goes through this now.
static void setFilterCoeffs (juce::dsp::IIR::Coefficients<float>& coeffs,
                             const std::array<float, 6>& values) noexcept
{
    auto* raw = coeffs.getRawCoefficients();
    for (int i = 0; i < 6; ++i)
        raw[i] = values[i];
}

// Run #45: soft safety clamp, same as Radio Ready (see there for the
// note) - the old hard jlimit clipped limiter overshoot on transients
// when the chain ran hot, which reads as distortion.
static float softClipToCeiling (float x, float ceiling) noexcept
{
    const float ax = std::abs (x);
    const float knee = 0.95f * ceiling;
    if (ax <= knee)
        return x;
    const float t = (ax - knee) / (0.05f * ceiling);
    return std::copysign (knee + 0.05f * ceiling * (1.0f - std::exp (-t)), x);
}

// Run #48: input soft clip (tanh, threshold ~-1 dBFS). Sits immediately
// after the input trim, before the main chain: a hot input is eased
// into the sweet spot instead of slamming the EQ / multiband stages
// square. Below the threshold it is exactly the identity (x passes
// through untouched); above it, it bends toward 1.0 asymptotically, so
// it can never hard-clip. No parameter - the INPUT trim knob itself is
// the control. (BLUEPRINT §3: input trim with soft clip.)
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
GuttaElementProcessor::GuttaElementProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    inputGainParam = apvts.getRawParameterValue ("inputGain");
    elementParam = apvts.getRawParameterValue ("element");
    lowEqParam = apvts.getRawParameterValue ("lowEq");
    midEqParam = apvts.getRawParameterValue ("midEq");
    highEqParam = apvts.getRawParameterValue ("highEq");
    limiterParam = apvts.getRawParameterValue ("limiter");
    dynamicsParam = apvts.getRawParameterValue ("dynamics");
    outputGainParam = apvts.getRawParameterValue ("outputGain");
    bypassParam = apvts.getRawParameterValue ("bypass");
    learnParam = apvts.getRawParameterValue ("learn");
    rideParam = apvts.getRawParameterValue ("ride");
    characterParam = apvts.getRawParameterValue ("character");
}

juce::AudioProcessorValueTreeState::ParameterLayout
GuttaElementProcessor::createParameterLayout()
{
    using Range = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("inputGain", 1), "Input",
        Range (-24.0f, 24.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    // The big one: ELEMENT macro, 0-200%, 100% = the designed sound.
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("element", 1), "Element",
        Range (0.0f, 200.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    // 3-band pre-EQ, +/-6 dB per band (measured range of the reference).
    auto eqRange = [] { return Range (-6.0f, 6.0f, 0.1f); };

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("lowEq", 1), "Low EQ", eqRange(), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("midEq", 1), "Mid EQ", eqRange(), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("highEq", 1), "High EQ", eqRange(), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    // Limiter drive. Default +5 dB mirrors the reference design's default
    // push; the ceiling it pushes against is -1.0 dBFS, not 0 dB.
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("limiter", 1), "Limiter",
        Range (0.0f, 24.0f, 0.1f), 5.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("dynamics", 1), "Dynamics", true));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("outputGain", 1), "Output",
        Range (-24.0f, 24.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false));

    // Learn (crown standard): press it, play the track, stop - it sets
    // ELEMENT, the 3-band EQ and the limiter drive to the house standard.
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("learn", 1), "Learn", false));

    // Run #47: GUTTA preset picker - appended after every parameter
    // that existed then (after "learn"), so no existing parameter order,
    // ID or default changes and old sessions/automation keep mapping.
    // Choices, in order: 0 "GUTTA Sweet Spot" (default), 1 "GUTTA Trap
    // King", 2 "GUTTA Pimp Talk", 3 "The King Is Back",
    // 4 "GUTTA I'm Still Here".
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("preset", 1), "Preset",
        juce::StringArray { "GUTTA Sweet Spot", "GUTTA Trap King",
                            "GUTTA Pimp Talk", "The King Is Back",
                            "GUTTA I'm Still Here" }, 0));

    // Run #48: "the sauce" - BLUEPRINT §3 family-standard features,
    // appended AFTER "preset" so nothing before them shifts.
    // Order: ride, ab, character.
    // Gain Ride: 0-100%, default 25% (subtle). 0 = off. Slow envelope
    // follower riding level toward -14 dBFS, max +/-3 dB correction.
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("ride", 1), "Gain Ride",
        Range (0.0f, 100.0f, 0.1f), 25.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    // A-B compare: A = the user's current settings, B = the learned /
    // preset pro sound (see applyAB). Default A.
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("ab", 1), "A-B",
        juce::StringArray { "A", "B" }, 0));

    // Character: 0-100%, default 50 (neutral). One-touch tilt EQ -
    // 0 = intimate bedroom (warm, close), 100 = big stage (bright,
    // open). A separate downstream stage; it never changes another
    // knob's value.
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("character", 1), "Character",
        Range (0.0f, 100.0f, 0.1f), 50.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    return { params.begin(), params.end() };
}

//==============================================================================
// Run #47: GUTTA presets. Values are the preset table in
// RUN-47-README.md - nothing here is invented. The preset choice and
// the knob values are plain APVTS state, so a preset survives reload.
// LEARN still works afterwards: a later finalizeLearn writes its
// learned values over the preset, exactly as before.
void GuttaElementProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, 4, index);
    cancelLearnGlide();

    // Direct setValueNotifyingHost writes (convertTo0to1), the same
    // mechanism finalizeLearn uses - not the LEARN glide, which only
    // holds 6 parameters and a preset touches 8.
    auto setParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };

    // Order: inputGain dB, element %, lowEq dB, midEq dB, highEq dB,
    // limiter dB, dynamics (1 = on), outputGain dB.
    if (index == 1)       // GUTTA Trap King
    {
        setParam ("inputGain", 0.0f);
        setParam ("element", 125.0f);
        setParam ("lowEq", 1.0f);
        setParam ("midEq", 0.0f);
        setParam ("highEq", 1.5f);
        setParam ("limiter", 8.0f);
        setParam ("dynamics", 1.0f);
        setParam ("outputGain", 0.0f);
    }
    else if (index == 2)  // GUTTA Pimp Talk (smooth, slick)
    {
        setParam ("inputGain", 0.0f);
        setParam ("element", 85.0f);
        setParam ("lowEq", 1.0f);
        setParam ("midEq", 1.0f);
        setParam ("highEq", -1.0f);
        setParam ("limiter", 4.0f);
        setParam ("dynamics", 1.0f);
        setParam ("outputGain", 0.0f);
    }
    else if (index == 3)  // The King Is Back (bold, loud, front-and-centre)
    {
        setParam ("inputGain", 0.0f);
        setParam ("element", 140.0f);
        setParam ("lowEq", 1.5f);
        setParam ("midEq", 0.5f);
        setParam ("highEq", 2.0f);
        setParam ("limiter", 10.0f);
        setParam ("dynamics", 1.0f);
        setParam ("outputGain", 0.0f);
    }
    else if (index == 4)  // GUTTA I'm Still Here (present, confident)
    {
        setParam ("inputGain", 0.0f);
        setParam ("element", 115.0f);
        setParam ("lowEq", 0.5f);
        setParam ("midEq", 0.0f);
        setParam ("highEq", 1.0f);
        setParam ("limiter", 7.0f);
        setParam ("dynamics", 1.0f);
        setParam ("outputGain", 0.0f);
    }
    else                  // GUTTA Sweet Spot (default)
    {
        setParam ("inputGain", 0.0f);
        setParam ("element", 100.0f);
        setParam ("lowEq", 0.0f);
        setParam ("midEq", 0.0f);
        setParam ("highEq", 0.0f);
        setParam ("limiter", 5.0f);
        setParam ("dynamics", 1.0f);
        setParam ("outputGain", 0.0f);
    }

    // Run #48: presets also set the two "sauce" knobs to their defaults
    // - ride 25% (subtle), character 50 (neutral) - UNLESS the user has
    // explicitly set them (dragged the knob in the editor, which sets
    // rideUserSet / characterUserSet). A preset never overrides a knob
    // the user has deliberately placed.
    if (! rideUserSet.load (std::memory_order_relaxed))
        setParam ("ride", 25.0f);
    if (! characterUserSet.load (std::memory_order_relaxed))
        setParam ("character", 50.0f);
}

//==============================================================================
// Run #48: A-B compare (BLUEPRINT §3). B is the pro sound, A is the
// user's own sound. Switching to B snapshots ALL current knob values
// first (10 values: the 8 preset knobs + ride + character), so
// switching back to A restores them exactly - neither set is ever lost
// while switching in-session. The snapshot itself is runtime-only and
// does not persist across reload (documented); the stored LEARN values
// DO persist (voice memory, see getStateInformation), so B still
// recalls the learned sound after a reload.
void GuttaElementProcessor::applyAB (int index)
{
    index = juce::jlimit (0, 1, index);
    cancelLearnGlide();

    // Direct setValueNotifyingHost writes (convertTo0to1), the same
    // mechanism applyPreset uses - not the LEARN glide, so a restore is
    // exact and immediate and cannot be overwritten mid-flight.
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
        // Snapshot ALL current knob values first.
        abSnapshot.inputGain = getParam ("inputGain");
        abSnapshot.element = getParam ("element");
        abSnapshot.lowEq = getParam ("lowEq");
        abSnapshot.midEq = getParam ("midEq");
        abSnapshot.highEq = getParam ("highEq");
        abSnapshot.limiter = getParam ("limiter");
        abSnapshot.dynamics = getParam ("dynamics") > 0.5f;
        abSnapshot.outputGain = getParam ("outputGain");
        abSnapshot.ride = getParam ("ride");
        abSnapshot.character = getParam ("character");
        abSnapshot.valid = true;

        if (learnStatus.load (std::memory_order_relaxed) == 2 && hasLearnedValues)
        {
            // A pass has landed: B is the stored LEARN target values
            // (voice memory - the knobs as LEARN set them, even if the
            // user has tweaked them since), plus the ride/character
            // defaults. Input / output / dynamics stay as the user has
            // them - LEARN never touches those.
            setParam ("element", learnedValues.element);
            setParam ("lowEq", learnedValues.lowEq);
            setParam ("midEq", learnedValues.midEq);
            setParam ("highEq", learnedValues.highEq);
            setParam ("limiter", learnedValues.limiter);
            setParam ("character", 50.0f);
            // Never force the ride on: if the user set it to 0 (off),
            // B keeps it off.
            if (abSnapshot.ride > 0.5f)
                setParam ("ride", 25.0f);
        }
        else
        {
            // No LEARN pass on record (including after a reload where
            // no pass has landed yet): B is the current preset's values,
            // via applyPreset - which also writes the ride/character
            // defaults unless the user set them.
            applyPreset ((int) getParam ("preset"));
        }
    }
    else              // A: the user's own settings, restored exactly
    {
        if (! abSnapshot.valid)
            return; // No snapshot taken this session (e.g. ab was already
                    // B when the session reloaded): nothing to restore,
                    // leave the knobs exactly as they are.
        setParam ("inputGain", abSnapshot.inputGain);
        setParam ("element", abSnapshot.element);
        setParam ("lowEq", abSnapshot.lowEq);
        setParam ("midEq", abSnapshot.midEq);
        setParam ("highEq", abSnapshot.highEq);
        setParam ("limiter", abSnapshot.limiter);
        setParam ("dynamics", abSnapshot.dynamics ? 1.0f : 0.0f);
        setParam ("outputGain", abSnapshot.outputGain);
        setParam ("ride", abSnapshot.ride);
        setParam ("character", abSnapshot.character);
    }
}

//==============================================================================
// Run #48: CHARACTER tilt EQ (BLUEPRINT §3: one-touch Character knob).
// Exact mapping - t = -1 at 0, 0 at 50, +1 at 100:
//   0   (intimate bedroom): +2 dB low shelf @ 200 Hz, -2 dB high shelf
//       @ 6 kHz - warmer, closer, less bright (drier in feel: less top
//       air, more body). No reverb or wet path exists in Element, so
//       "drier / closer" is expressed purely as this warm tilt.
//   50  (neutral): both shelves exactly 0 dB - the stage is bit-for-bit
//       flat and cannot colour a mix the user has not asked it to.
//   100 (big stage): -2 dB low, +2 dB high - brighter, more open, more
//       present. Linear in between. A SEPARATE downstream stage: it
//       never writes any other knob's value.
void GuttaElementProcessor::updateCharacterTilt (float character)
{
    const float t = juce::jlimit (-1.0f, 1.0f, (character - 50.0f) / 50.0f);
    const float lowDb = -2.0f * t;   // 0 -> +2 dB warm body; 100 -> -2 dB
    const float highDb = 2.0f * t;   // 0 -> -2 dB softer top; 100 -> +2 dB air

    setFilterCoeffs (*charTiltLowFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (
            currentSampleRate, 200.0, 0.7, juce::Decibels::decibelsToGain (lowDb)));

    setFilterCoeffs (*charTiltHighFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 6000.0, 0.7, juce::Decibels::decibelsToGain (highDb)));
}

//==============================================================================
void GuttaElementProcessor::updateEqFilters (float lowDb, float midDb,
                                             float highDb, float amount01)
{
    const float a = juce::jlimit (0.0f, 2.0f, amount01);

    // --- User pre-EQ (not scaled by ELEMENT) -------------------------------
    // Run #45: allocation-free updates through setFilterCoeffs (see the
    // note above) - the old code heap-allocated six Coefficients
    // objects here on every EQ/amount change, on the audio thread.
    setFilterCoeffs (*lowShelfFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (
            currentSampleRate, 120.0, 0.7, juce::Decibels::decibelsToGain (lowDb)));

    setFilterCoeffs (*midPeakFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 800.0, 0.9, juce::Decibels::decibelsToGain (midDb)));

    setFilterCoeffs (*highShelfFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 8000.0, 0.7, juce::Decibels::decibelsToGain (highDb)));

    // --- Fixed character curve (scaled by ELEMENT) --------------------------
    // Shape follows the published measurements of the reference chain at
    // 100%: a low-end lift of roughly +2 dB and a broad mid rise of about
    // +4 dB centred across 200 Hz - 2 kHz. The top roll-off is deliberately
    // gentler than the reference (-1.2 dB at 13 kHz instead of a heavy
    // shelf down) so Gutta's top end stays open and clear.
    setFilterCoeffs (*charLowFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (
            currentSampleRate, 100.0, 0.7, juce::Decibels::decibelsToGain (2.2f * a)));

    setFilterCoeffs (*charMidFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (
            currentSampleRate, 650.0, 0.55, juce::Decibels::decibelsToGain (4.0f * a)));

    setFilterCoeffs (*charHighFilter.state,
        juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
            currentSampleRate, 13000.0, 0.7, juce::Decibels::decibelsToGain (-1.2f * a)));
}

//==============================================================================
// Learn.
//
// Modelled on Gutta Radio Ready's LEARN TRACK. While armed, every block
// of the (trimmed) input is integrated into a whole-pass measurement:
// average loudness (energy average over signal blocks - silence below
// -60 dBFS is skipped entirely, so gaps between songs do not drag the
// number; the -0.691 LU offset is the same documented approximation
// Radio Ready uses) and the long-term low / mid / high balance from the
// analysis bank.
//
// When the pass ends (3.0 s of signal auto-finishes it while the track
// keeps playing - Run #39 - or the crown is pressed again, the host
// transport stops, or 3 s of silence follows signal) the measurement is
// written into the real parameters: the limiter drive takes the loudness
// the rest of
// the way to the -14 LUFS house target (ceiling stays locked at -1),
// ELEMENT follows the loudness need gently, and LOW / MID / HIGH are
// nudged toward the house balance. Because the result lives in the
// parameters themselves, it saves with the session like any knob move.
void GuttaElementProcessor::resetLearnAccumulators()
{
    for (auto& sum : learnBandSum)
        sum = 0.0;
    learnOverallSum = 0.0;
    learnSignalSamples = 0.0;
    learnElapsedSeconds.store (0.0f, std::memory_order_relaxed);
}

void GuttaElementProcessor::updateLearn (double overallBlockMs,
                                         const double bandBlockMs[3], int numSamples)
{
    // Run #45: silence timer is now the per-instance member
    // learnSilenceSeconds (declared in PluginProcessor.h). It used to
    // be a function-local static here, shared by every Element
    // instance in the session, so two instances raced each other's
    // LEARN timing. It is reset on every rising edge and on every
    // signal block.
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
            // Transport stopped after a real pass: finish on its own and
            // let the editor switch the toggle back off.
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

            // Run #39: auto-finish while the transport is still playing.
            // Before this, the pass only ended on a second crown press
            // or a transport stop, so letting a track run left the crown
            // gold forever. 3.0 s of signal is a complete pass: apply
            // it, flip to status 2 (red/black, LEARNED! FINISHED), and
            // let the editor switch the toggle off.
            if (learnSignalSamples / currentSampleRate >= 3.0)
            {
                finalizeLearn (true);
                learnArmed = false;
                learnAutoFinalized.store (true, std::memory_order_relaxed);
            }
        }
        else
        {
            // Run #39: silence fallback, same as Radio Ready's. Some
            // hosts keep processing after the transport stops - or roll
            // past the end of the song into digital silence - without
            // ever reporting "not playing", so the stop transition
            // above never fires. 3 s of dead air after signal ends the
            // pass the same way, so LEARN can never hang forever.
            learnSilenceSeconds += (double) numSamples / currentSampleRate;

            if (learnSilenceSeconds >= 3.0 && learnSignalSamples > 0.0)
            {
                finalizeLearn (true);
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

void GuttaElementProcessor::turnLearnToggleOff()
{
    if (auto* learnParameter = apvts.getParameter ("learn"))
        if (learnParameter->getValue() > 0.5f)
            learnParameter->setValueNotifyingHost (0.0f);
}


void GuttaElementProcessor::startLearnGlide (const char* id, float to01)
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

void GuttaElementProcessor::stepLearnGlide()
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

void GuttaElementProcessor::cancelLearnGlide()
{
    learnGlideCount = 0;
    learnGlideStepsLeft = 0;
}

void GuttaElementProcessor::finalizeLearn (bool applyResults)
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

    // Run #46: LEARN writes glide (see startLearnGlide) instead of
    // jumping, so the knobs visibly turn to the learned values.
    auto setParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            startLearnGlide (id, p->convertTo0to1 (value));
    };

    // Loudness: the limiter drive does the work of closing the gap to
    // the -14 LUFS target (bounded to +/-8 dB); the ceiling stays at -1.
    // Run #33: loudness correction capped at +/-5 dB (was +/-8), so a
    // quiet track no longer gets its limiter driven hard by one pass.
    // Run #48 - VOICE MEMORY (BLUEPRINT §3): a LEARN pass never starts
    // from scratch. If a previous pass landed (learnedValues holds this
    // voice's signature - restored from the session state after a
    // reload, see setStateInformation), the fresh measurement is
    // computed from the STORED values and then blended 50/50 with them:
    // new = 0.5 * fresh + 0.5 * stored. Each pass therefore refines the
    // signature instead of resetting it, and the sound gets closer to
    // that voice every time LEARN runs - even if the user picked a
    // preset in between (a preset must never wipe the voice's memory).
    // First pass (no stored values): exactly as before, from the
    // current knob values.
    const float gainNeeded = juce::jlimit (-5.0f, 5.0f, learnTargetLufs - measured);

    const float baseLimiter = hasLearnedValues ? learnedValues.limiter
        : limiterParam->load (std::memory_order_relaxed);
    const float baseElement = hasLearnedValues ? learnedValues.element
        : elementParam->load (std::memory_order_relaxed);
    const float freshLimiter = juce::jlimit (0.0f, 24.0f, baseLimiter + gainNeeded);
    const float freshElement = juce::jlimit (40.0f, 160.0f, baseElement + gainNeeded * 2.0f);
    const float newLimiter = hasLearnedValues ? 0.5f * (freshLimiter + learnedValues.limiter)
                                              : freshLimiter;
    const float newElement = hasLearnedValues ? 0.5f * (freshElement + learnedValues.element)
                                              : freshElement;
    learnedValues.limiter = newLimiter;
    learnedValues.element = newElement;

    // ELEMENT amount follows the loudness need gently: a quiet track
    // wants more of the chain, an already-hot one wants less.
    setParam ("limiter", newLimiter);
    setParam ("element", newElement);

    // Balance: nudge each band's EQ halfway toward the house reference
    // (band level relative to the overall level, dB), bounded to +/-3 dB
    // so Learn sets a starting point and the ear finishes it.
    static constexpr float bandTargetRel[3] = { -9.0f, -8.0f, -16.0f };
    static const char* bandParamId[3] = { "lowEq", "midEq", "highEq" };
    std::atomic<float>* bandParam[3] = { lowEqParam, midEqParam, highEqParam };

    for (int b = 0; b < 3; ++b)
    {
        const double bandAvg = learnBandSum[b] / learnSignalSamples;
        const float relDb = (float) (10.0 * std::log10 (juce::jmax (bandAvg, 1.0e-12))
                                   - 10.0 * std::log10 (juce::jmax (overallAvg, 1.0e-12)));
        const float correction = juce::jlimit (-3.0f, 3.0f, (bandTargetRel[b] - relDb) * 0.5f);
        // Run #48 voice memory: same 50/50 refine as limiter/element
        // above - fresh value from the stored band value, blended back.
        float* learnedBand[3] = { &learnedValues.lowEq, &learnedValues.midEq,
                                  &learnedValues.highEq };
        const float baseBand = hasLearnedValues ? *learnedBand[b]
            : bandParam[b]->load (std::memory_order_relaxed);
        const float freshBand = juce::jlimit (-6.0f, 6.0f, baseBand + correction);
        const float newBand = hasLearnedValues ? 0.5f * (freshBand + *learnedBand[b])
                                               : freshBand;
        *learnedBand[b] = newBand;
        setParam (bandParamId[b], newBand);
    }

    // The signature is stored now, so the next pass - this session or
    // after a reload - refines from it.
    hasLearnedValues = true;

    // Run #48: LEARN puts the Gain Ride at its 25% default - but never
    // forces it on: if the user set ride to 0 (off), it stays off.
    // (6th and last slot of the LEARN glide: limiter, element, low,
    // mid, high, ride.)
    if (rideParam->load (std::memory_order_relaxed) > 0.5f)
        setParam ("ride", 25.0f);

    learnGlideStepsLeft = kLearnGlideSteps;
    learnStatus.store (2, std::memory_order_relaxed);
    turnLearnToggleOff();
}

//==============================================================================
void GuttaElementProcessor::BandCompressor::prepare (double sampleRate,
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

void GuttaElementProcessor::BandCompressor::reset()
{
    envelope = 0.0f;
    gain = 1.0f;
}

float GuttaElementProcessor::BandCompressor::process (float& left, float& right)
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
void GuttaElementProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    cancelLearnGlide();

    // Run #48: this chain is zero-latency - no lookahead, no FFT in the
    // audio path (the spectrum FFT is analysis-only, on a copy of the
    // input, and never delays the signal), no pitch shifting. Report 0
    // explicitly so the host never compensates for latency that is not
    // there (BLUEPRINT §3: automatic latency compensation = report the
    // TRUE latency; inventing a non-zero value would pull the track out
    // of time in LUNA).
    setLatencySamples (0);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels = static_cast<juce::uint32> (getTotalNumOutputChannels());

    for (auto* chain : { &lowShelfFilter, &midPeakFilter, &highShelfFilter,
                         &charLowFilter, &charMidFilter, &charHighFilter,
                         &charTiltLowFilter, &charTiltHighFilter })
    {
        chain->prepare (spec);
        chain->reset();
    }

    // Crossovers + widening extractor are single-channel filters.
    juce::dsp::ProcessSpec monoSpec = spec;
    monoSpec.numChannels = 1;

    for (int ch = 0; ch < 2; ++ch)
    {
        crossSplitLow[ch].setCutoffFrequency (crossoverLowHz);
        crossSplitLow[ch].prepare (monoSpec);
        crossSplitLow[ch].reset();

        crossSplitHigh[ch].setCutoffFrequency (crossoverHighHz);
        crossSplitHigh[ch].prepare (monoSpec);
        crossSplitHigh[ch].reset();

        widthHighPass[ch].setType (juce::dsp::LinkwitzRileyFilterType::highpass);
        widthHighPass[ch].setCutoffFrequency (crossoverHighHz);
        widthHighPass[ch].prepare (monoSpec);
        widthHighPass[ch].reset();
    }

    // Band characters: lows slow and heavy, highs fast and light.
    bandComp[0].prepare (sampleRate, 12.0f, 180.0f, 2.0f, 60.0f);
    bandComp[1].prepare (sampleRate, 8.0f, 140.0f, 2.0f, 50.0f);
    bandComp[2].prepare (sampleRate, 3.0f, 90.0f, 1.0f, 40.0f);

    inputGainSmooth.reset (sampleRate, 0.02);
    outputGainSmooth.reset (sampleRate, 0.02);
    limiterDriveSmooth.reset (sampleRate, 0.05);
    inputGainSmooth.setCurrentAndTargetValue (1.0f);
    outputGainSmooth.setCurrentAndTargetValue (1.0f);
    limiterDriveSmooth.setCurrentAndTargetValue (
        juce::Decibels::decibelsToGain (limiterParam->load (std::memory_order_relaxed)));
    saturationDriveSmooth = 1.0f;
    widthSmooth = 1.0f;

    limiterEnvelope = 0.0f;
    limiterGain = 1.0f;

    for (auto& gr : bandGrSmooth)
        gr = 0.0f;
    limiterGrSmooth = 0.0f;

    lastLowDb = 999.0f; // force coefficient update on first block
    lastMidDb = 999.0f;
    lastHighDb = 999.0f;
    lastAmount01 = -1.0f;
    lastCharacter = -1.0f; // Run #48: force tilt update on first block

    // Run #48: park the Gain Ride at unity with its follower on target,
    // so the first block is not ridden by a stale level estimate.
    rideGainSmooth.reset (sampleRate, 0.10);
    rideGainSmooth.setCurrentAndTargetValue (1.0f);
    rideLevelDb = rideTargetDb;

    // Learn analysis bank: low / mid / high splits matching the
    // multiband crossovers (500 Hz / 10 kHz), run over an input copy.
    *learnFilters[0].state = *juce::dsp::IIR::Coefficients<float>::makeLowPass (
        sampleRate, crossoverLowHz, 0.707);
    *learnFilters[1].state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (
        sampleRate, 2500.0, 0.4);
    *learnFilters[2].state = *juce::dsp::IIR::Coefficients<float>::makeHighPass (
        sampleRate, crossoverHighHz, 0.707);

    for (auto& chain : learnFilters)
    {
        chain.prepare (spec);
        chain.reset();
    }

    // Run #45: sized generously (8192 samples), not exactly to the
    // prepare block size. LUNA can hand a block bigger than the one
    // prepareToPlay saw when the chain changes; the old exact sizing
    // made the LEARN analysis silently skip every such block, so LEARN
    // stopped hearing the input mid-chain.
    learnBuffer.setSize (getTotalNumOutputChannels(), 8192);
    learnBuffer.clear();

    // Run #45: reset the per-instance chain-safety state.
    spectrumFifoPos = 0;
    learnSilenceSeconds = 0.0;
    wasBypassed = false;
    dynamicsWasOn = false;

    // Any pass in progress is dropped; a landed result lives in the
    // parameter values themselves, so nothing else needs restoring.
    resetLearnAccumulators();
    learnArmed = false;
    learnPrevParam = learnParam->load (std::memory_order_relaxed) > 0.5f;
    learnWasPlaying = true;
    if (learnStatus.load (std::memory_order_relaxed) == 1)
        learnStatus.store (0, std::memory_order_relaxed);
}

void GuttaElementProcessor::releaseResources() {}

bool GuttaElementProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Stereo mix / master bus only, by design - same proven layout as
    // Gutta Radio Ready (no extra sidechain bus; see SPEC.md).
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================
void GuttaElementProcessor::processBlock (juce::AudioBuffer<float>& buffer,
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
    // Run #45: per-instance feed (was the shared guttaElementFeedSpectrum).
    feedSpectrum (buffer, numChannels);

    const bool bypassed = bypassParam->load (std::memory_order_relaxed) > 0.5f;

    if (bypassed)
    {
        // Run #45: flush the wet state once, on bypass entry. The band
        // compressors and the limiter were holding envelopes and gain
        // from before the bypass, so the first bars back in could duck
        // or burst. Resetting here means the chain comes back clean.
        if (! wasBypassed)
        {
            for (auto& comp : bandComp)
                comp.reset();
            limiterEnvelope = 0.0f;
            limiterGain = 1.0f;
            // Run #48: park the Gain Ride at unity with its follower on
            // target, so the first bars back in are not ridden by a
            // stale level estimate.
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
        for (int b = 0; b < 3; ++b)
            bandGrDb[b].store (0.0f, std::memory_order_relaxed);
        limiterGrDb.store (0.0f, std::memory_order_relaxed);
        return;
    }

    wasBypassed = false;

    const float amountPercent = elementParam->load (std::memory_order_relaxed);
    const float amount01 = amountPercent / 100.0f;                    // 0..2
    const float depth = juce::jlimit (0.0f, 1.0f, amount01);          // 0..1 macro depth
    const float extra = juce::jmax (0.0f, amount01 - 1.0f);           // push past 100%
    const bool dynamicsOn = dynamicsParam->load (std::memory_order_relaxed) > 0.5f;

    // Run #45: flush the band compressors once, on the Dynamics rising
    // edge. With Dynamics off the comps are not run, so their envelopes
    // hold stale values; switching Dynamics on used to release that
    // stale gain as a burst.
    if (dynamicsOn && ! dynamicsWasOn)
        for (auto& comp : bandComp)
            comp.reset();
    dynamicsWasOn = dynamicsOn;

    //--------------------------------------------------------------------------
    // 1. Input trim (smoothed ramp), then input metering.
    {
        const auto target = juce::Decibels::decibelsToGain (
            inputGainParam->load (std::memory_order_relaxed));
        const auto start = inputGainSmooth.getCurrentValue();
        inputGainSmooth.setTargetValue (target);
        const auto end = inputGainSmooth.skip (numSamples);
        buffer.applyGainRamp (0, numSamples, start, end);
    }

    // Run #48: soft clip immediately after the input trim (tanh,
    // threshold ~-1 dBFS - see softClipInput above). Hot inputs ease
    // into the sweet spot instead of hitting the chain square. The
    // LEARN analysis below measures this soft-clipped signal, i.e.
    // exactly what the chain hears.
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
    // Learn analysis: run the 3-band bank over a copy of the trimmed
    // input (the chain has not touched it yet, so the measurement is
    // never contaminated by the processing - or by a previous learn).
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
    // 2 + 3. Pre-EQ, then the ELEMENT-scaled character curve.
    const float lowDb = lowEqParam->load (std::memory_order_relaxed);
    const float midDb = midEqParam->load (std::memory_order_relaxed);
    const float highDb = highEqParam->load (std::memory_order_relaxed);

    if (std::abs (lowDb - lastLowDb) > 0.01f || std::abs (midDb - lastMidDb) > 0.01f
        || std::abs (highDb - lastHighDb) > 0.01f
        || std::abs (amount01 - lastAmount01) > 0.002f)
    {
        updateEqFilters (lowDb, midDb, highDb, amount01);
        lastLowDb = lowDb;
        lastMidDb = midDb;
        lastHighDb = highDb;
        lastAmount01 = amount01;
    }

    lowShelfFilter.process (context);
    midPeakFilter.process (context);
    highShelfFilter.process (context);
    charLowFilter.process (context);
    charMidFilter.process (context);
    charHighFilter.process (context);

    //--------------------------------------------------------------------------
    // Multiband setup for this block. Depth scales threshold and ratio
    // together, so ELEMENT 0 = no dynamics at all and 100% = the
    // designed glue; past 100% the thresholds drop up to 6 dB further.
    static constexpr float baseThreshold[3] = { -16.0f, -18.0f, -20.0f };
    static constexpr float baseRatio[3] = { 2.5f, 3.0f, 2.0f };

    for (int b = 0; b < 3; ++b)
    {
        bandComp[b].thresholdDb = baseThreshold[b] * depth - 6.0f * extra;
        bandComp[b].ratio = 1.0f + (baseRatio[b] - 1.0f) * depth;
    }

    //--------------------------------------------------------------------------
    // Limiter / saturation / widening constants for this block.
    const float ceiling = juce::Decibels::decibelsToGain (ceilingDb);
    limiterDriveSmooth.setTargetValue (juce::Decibels::decibelsToGain (
        limiterParam->load (std::memory_order_relaxed)));

    const float satDriveTarget = 1.0f + 1.0f * juce::jlimit (0.0f, 1.5f, amount01);
    const float satSmoothCoef = 1.0f - std::exp (-1.0f / (0.03f * (float) currentSampleRate));
    const float widthTarget = 1.0f + 0.40f * juce::jlimit (0.0f, 1.5f, amount01);
    const float widthCoef = 1.0f - std::exp (-1.0f / (0.05f * (float) currentSampleRate));
    const float exciteAmount = 0.10f * juce::jlimit (0.0f, 1.5f, amount01);

    const float sr = (float) currentSampleRate;
    const float envAttack = std::exp (-1.0f / (0.0001f * sr));   // ~0.1 ms
    const float envRelease = std::exp (-1.0f / (0.100f * sr));   // ~100 ms
    const float gainAttack = std::exp (-1.0f / (0.0002f * sr));  // ~0.2 ms
    const float gainRelease = std::exp (-1.0f / (0.060f * sr));  // ~60 ms

    auto* channelData0 = buffer.getWritePointer (0);
    auto* channelData1 = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    float blockBandGr[3] = { 0.0f, 0.0f, 0.0f };
    float blockLimiterGr = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        float inL = channelData0[i];
        float inR = channelData1 != nullptr ? channelData1[i] : inL;

        //----------------------------------------------------------------------
        // 4. Multiband split (Linkwitz-Riley, 500 Hz / 10 kHz) + compression.
        float bandL[3], bandR[3];

        float restL = 0.0f, restR = 0.0f;
        crossSplitLow[0].processSample (0, inL, bandL[0], restL);
        crossSplitLow[1].processSample (0, inR, bandR[0], restR);
        crossSplitHigh[0].processSample (0, restL, bandL[1], bandL[2]);
        crossSplitHigh[1].processSample (0, restR, bandR[1], bandR[2]);

        if (dynamicsOn)
        {
            for (int b = 0; b < 3; ++b)
                blockBandGr[b] = juce::jmax (blockBandGr[b],
                                             bandComp[b].process (bandL[b], bandR[b]));
        }

        float sL = bandL[0] + bandL[1] + bandL[2];
        float sR = bandR[0] + bandR[1] + bandR[2];

        //----------------------------------------------------------------------
        // 5. Harmonic saturation (tanh, drive grows with ELEMENT; at
        //    ELEMENT 0 the blend is fully dry, so processing is out).
        saturationDriveSmooth += satSmoothCoef * (satDriveTarget - saturationDriveSmooth);
        const float drive = saturationDriveSmooth;

        const float satL = std::tanh (drive * sL) / drive;
        const float satR = std::tanh (drive * sR) / drive;
        sL += depth * (satL - sL);
        sR += depth * (satR - sR);

        //----------------------------------------------------------------------
        // 6. High-band excitation + widening. Only the >10 kHz band is
        //    widened (mid/side on the extracted high band); lows and mids
        //    stay centred. The extractor is a Linkwitz-Riley high-pass -
        //    it does NOT band-limit the output: the full-range signal is
        //    kept and only the side content of the top band is scaled, so
        //    there is no 21-22 kHz brick wall at any sample rate.
        float hL = widthHighPass[0].processSample (0, sL);
        float hR = widthHighPass[1].processSample (0, sR);

        hL += std::tanh (2.5f * hL) * exciteAmount;
        hR += std::tanh (2.5f * hR) * exciteAmount;

        widthSmooth += widthCoef * (widthTarget - widthSmooth);
        const float midSide = 0.5f * (hL + hR);
        const float sideSide = 0.5f * (hL - hR) * widthSmooth;

        float wL = (sL - hL) + (midSide + sideSide);
        float wR = (sR - hR) + (midSide - sideSide);

        //----------------------------------------------------------------------
        // 7. Adaptive limiter: smoothed drive into a stereo-linked peak
        //    limiter, ceiling -1.0 dBFS.
        const float makeup = limiterDriveSmooth.getNextValue();
        wL *= makeup;
        wR *= makeup;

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

        wL *= limiterGain;
        wR *= limiterGain;

        if (limiterGain < 1.0f)
            blockLimiterGr = juce::jmax (blockLimiterGr,
                                         juce::Decibels::gainToDecibels (1.0f / limiterGain));

        channelData0[i] = wL;
        if (channelData1 != nullptr)
            channelData1[i] = wR;
    }

    //--------------------------------------------------------------------------
    // Run #48: CHARACTER tilt - a separate downstream stage (low shelf
    // 200 Hz / high shelf 6 kHz, see updateCharacterTilt), applied after
    // the limiter and before the output trim. It never writes any other
    // knob's value: at 50 both shelves are exactly 0 dB. Coefficients
    // update only on change (lastCharacter cache), same Run #45 rule as
    // the EQ - no allocation, no per-block coefficient churn.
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

    //--------------------------------------------------------------------------
    // Run #48: Gain Ride - intelligent gain riding (BLUEPRINT §3, "the
    // sauce"). A slow envelope follower tracks the post-limiter RMS
    // level (attack ~300 ms, release ~800 ms) and gently rides the level
    // toward the -14 dBFS house target, scaled by the RIDE knob: at the
    // 25% default the correction is at most +/-0.75 dB (subtle), at 100%
    // at most +/-3 dB. Silence below -60 dBFS never moves the follower,
    // so a gap cannot wind the gain up. The correction gain itself is
    // smoothed (0.1 s) so it can never pump or zipper, and the -1 dBFS
    // ceiling stage below still holds, so the ride can never clip.
    // 0% = off (gain parked at unity). Applied after the main chain,
    // before the output trim / ceiling.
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
                const float attackCoef = 1.0f - std::exp (-1.0f / (0.300f * sr));
                const float releaseCoef = 1.0f - std::exp (-1.0f / (0.800f * sr));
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
    // 8. Output trim (smoothed ramp), then a final soft safety clamp so
    //    the -1.0 dBFS ceiling holds even if the output trim is pushed up.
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
    // Publish gain-reduction meters (instant attack, gentle fall-off).
    for (int b = 0; b < 3; ++b)
    {
        bandGrSmooth[b] = blockBandGr[b] > bandGrSmooth[b]
                              ? blockBandGr[b]
                              : bandGrSmooth[b] * 0.9f;
        bandGrDb[b].store (bandGrSmooth[b], std::memory_order_relaxed);
    }

    limiterGrSmooth = blockLimiterGr > limiterGrSmooth
                          ? blockLimiterGr
                          : limiterGrSmooth * 0.9f;
    limiterGrDb.store (limiterGrSmooth, std::memory_order_relaxed);
}

//==============================================================================
float GuttaElementProcessor::getInputLevel (int channel) const noexcept
{
    return inputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

float GuttaElementProcessor::getOutputLevel (int channel) const noexcept
{
    return outputLevel[juce::jlimit (0, 1, channel)].load (std::memory_order_relaxed);
}

float GuttaElementProcessor::getBandGainReductionDb (int band) const noexcept
{
    return bandGrDb[juce::jlimit (0, 2, band)].load (std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* GuttaElementProcessor::createEditor()
{
    return new GuttaElementEditor (*this);
}

void GuttaElementProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
    {
        // Run #30: persist the crown, not just the knobs. A landed
        // LEARN pass lives in the knobs, but learnStatus is runtime-only,
        // so on reload the crown started gold again. This child records
        // "a pass landed"; setStateInformation restores status 2 from it.
        // It is not a parameter, so it cannot shift automation.
        if (learnStatus.load (std::memory_order_relaxed) == 2)
        {
            auto* applied = new juce::XmlElement ("LearnApplied");
            applied->setAttribute ("value", 1);
            xml->addChildElement (applied);
        }
        // Run #48: persist the voice memory (BLUEPRINT §3). The landed
        // LEARN values live in the knobs, but the knobs are the user's
        // to change afterwards (a preset pick, a tweak) - and the next
        // LEARN pass must refine from the VOICE's signature, not from
        // whatever the knobs happen to hold now. So the signature is
        // stored separately, as plain attributes, and restored in
        // setStateInformation. It is not a parameter, so it cannot
        // shift automation. Values are what was MEASURED - never a
        // baked-in voice, key or mic.
        if (hasLearnedValues)
        {
            auto* memory = new juce::XmlElement ("LearnedValues");
            memory->setAttribute ("element", (double) learnedValues.element);
            memory->setAttribute ("lowEq", (double) learnedValues.lowEq);
            memory->setAttribute ("midEq", (double) learnedValues.midEq);
            memory->setAttribute ("highEq", (double) learnedValues.highEq);
            memory->setAttribute ("limiter", (double) learnedValues.limiter);
            xml->addChildElement (memory);
        }
        copyXmlToBinary (*xml, destData);
    }
}

void GuttaElementProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            // Run #30: restore the crown from the LearnApplied child
            // written by getStateInformation (see above).
            if (auto* applied = xml->getChildByName ("LearnApplied"))
                if (applied->getIntAttribute ("value", 0) != 0)
                    learnStatus.store (2, std::memory_order_relaxed);
            // Run #48: restore the voice memory (see getStateInformation
            // above), so the next LEARN pass refines from this voice's
            // signature even after a reload, and the A-B B-side still
            // recalls the learned sound. Missing attributes fall back to
            // the defaults, so an older session (no LearnedValues child)
            // loads exactly as before.
            if (auto* memory = xml->getChildByName ("LearnedValues"))
            {
                learnedValues.element = (float) memory->getDoubleAttribute ("element", 100.0);
                learnedValues.lowEq = (float) memory->getDoubleAttribute ("lowEq", 0.0);
                learnedValues.midEq = (float) memory->getDoubleAttribute ("midEq", 0.0);
                learnedValues.highEq = (float) memory->getDoubleAttribute ("highEq", 0.0);
                learnedValues.limiter = (float) memory->getDoubleAttribute ("limiter", 5.0);
                hasLearnedValues = true;
            }
        }
    }
}

//==============================================================================
// Standard JUCE plugin entry point.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GuttaElementProcessor();
}
