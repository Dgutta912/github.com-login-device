#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <array>
#include <cmath>

//==============================================================================
void PitchShifter::prepare (double sampleRate, int windowSize)
{
    sr = sampleRate;
    window = windowSize;
    reset();
}

void PitchShifter::reset()
{
    buffer.fill (0.0f);
    writePos = 0;
    phase = 0.0;
}

float PitchShifter::processSample (float input)
{
    buffer[(size_t) writePos] = input;

    phase += (1.0 - (double) ratio) / (double) window;
    phase -= std::floor (phase);

    auto readTap = [this] (double delay) -> float
    {
        double rp = (double) writePos - delay;
        while (rp < 0.0) rp += (double) bufferSize;
        int i0 = (int) rp;
        double frac = rp - (double) i0;
        int i1 = (i0 + 1) & (bufferSize - 1);
        return (float) (buffer[(size_t) i0] * (1.0 - frac) + buffer[(size_t) i1] * frac);
    };

    double d1 = phase * (double) window;
    double p2 = phase + 0.5; if (p2 >= 1.0) p2 -= 1.0;
    double d2 = p2 * (double) window;

    double w1 = 0.5 + 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (phase - 0.5));
    double w2 = 1.0 - w1;

    float out = (float) (w1 * readTap (d1) + w2 * readTap (d2));
    writePos = (writePos + 1) & (bufferSize - 1);
    return out;
}

//==============================================================================
VocalReadyProcessor::VocalReadyProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    cleanupParam = apvts.getRawParameterValue ("cleanup");
    tuneParam    = apvts.getRawParameterValue ("tune");
    keyParam     = apvts.getRawParameterValue ("key");
    scaleParam   = apvts.getRawParameterValue ("scale");
    retuneParam  = apvts.getRawParameterValue ("retune");
    toneParam    = apvts.getRawParameterValue ("tone");
    dynParam     = apvts.getRawParameterValue ("dynamics");
    spaceParam   = apvts.getRawParameterValue ("space");
    autoParam    = apvts.getRawParameterValue ("auto");
    outputParam  = apvts.getRawParameterValue ("output");
    learnParam   = apvts.getRawParameterValue ("learn");
    bypassParam  = apvts.getRawParameterValue ("bypass");
    trimParam    = apvts.getRawParameterValue ("trim");
    rideParam    = apvts.getRawParameterValue ("ride");
    abParam      = apvts.getRawParameterValue ("ab");
    characterParam = apvts.getRawParameterValue ("character");
    abCurrent.store ((int) abParam->load());
    apvts.addParameterListener ("ride", this);
    apvts.addParameterListener ("character", this);
}

juce::AudioProcessorValueTreeState::ParameterLayout VocalReadyProcessor::createParameterLayout()
{
    // Run #29: rewritten in Gutta Element's modern style - every parameter
    // uses juce::ParameterID ("...", 1) + NormalisableRange + attributes.
    // Order, IDs, display names, ranges and defaults are unchanged from
    // Run #27, so existing automation mapping does not shift. "bypass" is
    // appended LAST for the same reason.
    using Range = juce::NormalisableRange<float>;
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> params;

    auto pctRange = [] { return Range (0.0f, 100.0f, 0.1f); };

    params.push_back (std::make_unique<AudioParameterFloat> (
        juce::ParameterID ("cleanup", 1), "Cleanup", pctRange(), 40.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<AudioParameterFloat> (
        juce::ParameterID ("tune", 1), "Tune", pctRange(), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<AudioParameterChoice> (
        juce::ParameterID ("key", 1), "Key",
        StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 9, // A
        juce::AudioParameterChoiceAttributes()));

    params.push_back (std::make_unique<AudioParameterChoice> (
        juce::ParameterID ("scale", 1), "Scale",
        StringArray { "Major", "Minor", "Chromatic" }, 1, // Minor
        juce::AudioParameterChoiceAttributes()));

    params.push_back (std::make_unique<AudioParameterFloat> (
        juce::ParameterID ("retune", 1), "Retune Speed", pctRange(), 70.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<AudioParameterFloat> (
        juce::ParameterID ("tone", 1), "Tone", pctRange(), 50.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<AudioParameterFloat> (
        juce::ParameterID ("dynamics", 1), "Dynamics", pctRange(), 45.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<AudioParameterFloat> (
        juce::ParameterID ("space", 1), "Space", pctRange(), 25.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<AudioParameterBool> (
        juce::ParameterID ("auto", 1), "Auto Mix", true,
        juce::AudioParameterBoolAttributes()));

    params.push_back (std::make_unique<AudioParameterFloat> (
        juce::ParameterID ("output", 1), "Output", Range (-24.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    // Learn (crown standard): press it, sing a few seconds, stop - it
    // dials in a starting point for Cleanup / Tone / Dynamics / Space.
    params.push_back (std::make_unique<AudioParameterBool> (
        juce::ParameterID ("learn", 1), "Learn", false,
        juce::AudioParameterBoolAttributes()));

    // Bypass (Run #29, Element pattern): appended last so the order of
    // every earlier parameter - and its automation - is unchanged.
    params.push_back (std::make_unique<AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false,
        juce::AudioParameterBoolAttributes()));

    // Run #47: GUTTA preset picker - appended LAST, after every existing
    // parameter (including "bypass"), so no existing parameter order,
    // ID or default changes and old sessions/automation keep mapping.
    // Choices, in order: 0 "GUTTA Sweet Spot" (default), 1 "GUTTA Trap
    // King", 2 "GUTTA Pimp Talk", 3 "The King Is Back",
    // 4 "GUTTA I'm Still Here" (Run #48).
    params.push_back (std::make_unique<AudioParameterChoice> (
        juce::ParameterID ("preset", 1), "Preset",
        StringArray { "GUTTA Sweet Spot", "GUTTA Trap King",
                      "GUTTA Pimp Talk", "The King Is Back",
                      "GUTTA I'm Still Here" }, 0,
        juce::AudioParameterChoiceAttributes()));

    // Run #48: family-standard parameters, appended AFTER "preset" in
    // this order - trim, ride, ab, character - so no existing parameter
    // order, ID or default changes and old sessions/automation keep
    // mapping. "trim" is new because Vocal King had no input-gain
    // parameter to reuse; the others are the Run #48 sauce.
    params.push_back (std::make_unique<AudioParameterFloat> (
        juce::ParameterID ("trim", 1), "Input Trim", Range (-24.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<AudioParameterFloat> (
        juce::ParameterID ("ride", 1), "Gain Ride", pctRange(), 25.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<AudioParameterChoice> (
        juce::ParameterID ("ab", 1), "A-B",
        StringArray { "A", "B" }, 0,
        juce::AudioParameterChoiceAttributes()));

    params.push_back (std::make_unique<AudioParameterFloat> (
        juce::ParameterID ("character", 1), "Character", pctRange(), 50.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    return { params.begin(), params.end() };
}

//==============================================================================
// Run #48: GUTTA presets (Run #47's four, plus "GUTTA I'm Still Here"
// as index 4). Values are the preset table in RUN-47-README.md plus
// the Run #48 values in RUN-48-README.md - nothing here is invented.
// The preset choice and the knob values are plain APVTS state, so a
// preset survives reload. Tune stays 0 (OFF) in every preset - no
// robotic sound. Key / Scale here are only defaults (A Minor in every
// preset); LEARN still auto-detects the singer's key, and a later
// finalizeLearn writes its learned values over the preset, exactly as
// before. A preset also writes RIDE 25 / CHARACTER 50 - unless the
// user has explicitly moved them (rideUserSet / characterUserSet,
// tracked by parameterChanged); see the end of this function.
void VocalReadyProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, 4, index);
    cancelLearnGlide();
    internalParamWrite.store (true);

    // Direct setValueNotifyingHost writes (convertTo0to1), the same
    // mechanism finalizeLearn uses - not the LEARN glide, which only
    // holds 6 parameters and a preset touches 10.
    auto setParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };

    // Order: cleanup %, tune %, key index, scale index, retune %,
    // tone %, dynamics %, space %, auto (1 = on), output dB.
    if (index == 1)       // GUTTA Trap King
    {
        setParam ("cleanup", 55.0f);
        setParam ("tune", 0.0f);
        setParam ("key", 9.0f);    // A
        setParam ("scale", 1.0f);  // Minor
        setParam ("retune", 70.0f);
        setParam ("tone", 60.0f);
        setParam ("dynamics", 60.0f);
        setParam ("space", 15.0f);
        setParam ("auto", 1.0f);
        setParam ("output", 0.0f);
    }
    else if (index == 2)  // GUTTA Pimp Talk (smooth, slick)
    {
        setParam ("cleanup", 30.0f);
        setParam ("tune", 0.0f);
        setParam ("key", 9.0f);    // A
        setParam ("scale", 1.0f);  // Minor
        setParam ("retune", 70.0f);
        setParam ("tone", 42.0f);
        setParam ("dynamics", 35.0f);
        setParam ("space", 40.0f);
        setParam ("auto", 1.0f);
        setParam ("output", 0.0f);
    }
    else if (index == 3)  // The King Is Back (bold, loud, front-and-centre)
    {
        setParam ("cleanup", 50.0f);
        setParam ("tune", 0.0f);
        setParam ("key", 9.0f);    // A
        setParam ("scale", 1.0f);  // Minor
        setParam ("retune", 70.0f);
        setParam ("tone", 58.0f);
        setParam ("dynamics", 65.0f);
        setParam ("space", 20.0f);
        setParam ("auto", 1.0f);
        setParam ("output", 0.0f);
    }
    else if (index == 4)  // GUTTA I'm Still Here (comeback, still standing)
    {
        setParam ("cleanup", 45.0f);
        setParam ("tune", 0.0f);
        setParam ("key", 9.0f);    // A
        setParam ("scale", 1.0f);  // Minor
        setParam ("retune", 70.0f);
        setParam ("tone", 55.0f);
        setParam ("dynamics", 55.0f);
        setParam ("space", 20.0f);
        setParam ("auto", 1.0f);
        setParam ("output", 0.0f);
    }
    else                  // GUTTA Sweet Spot (default)
    {
        setParam ("cleanup", 40.0f);
        setParam ("tune", 0.0f);
        setParam ("key", 9.0f);    // A
        setParam ("scale", 1.0f);  // Minor
        setParam ("retune", 70.0f);
        setParam ("tone", 50.0f);
        setParam ("dynamics", 45.0f);
        setParam ("space", 25.0f);
        setParam ("auto", 1.0f);
        setParam ("output", 0.0f);
    }

    // Run #48: presets set RIDE to 25 and CHARACTER to 50 - their
    // defaults - unless the user has explicitly moved them. A value off
    // the default that the user set stays exactly where the user put
    // it, so a preset pick never forces the ride back on or the
    // character back to neutral after a deliberate change.
    if (! rideUserSet.load())
        setParam ("ride", 25.0f);
    if (! characterUserSet.load())
        setParam ("character", 50.0f);
    internalParamWrite.store (false);
}

//==============================================================================
// Run #48: A-B compare + APVTS listener + parameter helpers.
//==============================================================================
VocalReadyProcessor::~VocalReadyProcessor()
{
    apvts.removeParameterListener ("ride", this);
    apvts.removeParameterListener ("character", this);
}

void VocalReadyProcessor::parameterChanged (const juce::String& parameterID, float /*newValue*/)
{
    // System writes (presets, LEARN, A-B restore) set internalParamWrite
    // first, so only a genuine user move - a knob drag, automation, or a
    // host edit - marks RIDE / CHARACTER as explicitly set.
    if (internalParamWrite.load())
        return;
    if (parameterID == "ride")
        rideUserSet.store (true);
    else if (parameterID == "character")
        characterUserSet.store (true);
}

void VocalReadyProcessor::writeParamValue (const char* id, float value)
{
    if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

float VocalReadyProcessor::readParamValue (const char* id)
{
    if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
        return p->convertFrom0to1 (p->getValue());
    return 0.0f;
}

void VocalReadyProcessor::snapshotAB()
{
    abSnapshot.cleanup   = readParamValue ("cleanup");
    abSnapshot.tune      = readParamValue ("tune");
    abSnapshot.key       = readParamValue ("key");
    abSnapshot.scale     = readParamValue ("scale");
    abSnapshot.retune    = readParamValue ("retune");
    abSnapshot.tone      = readParamValue ("tone");
    abSnapshot.dynamics  = readParamValue ("dynamics");
    abSnapshot.space     = readParamValue ("space");
    abSnapshot.autoMix   = readParamValue ("auto");
    abSnapshot.output    = readParamValue ("output");
    abSnapshot.trim      = readParamValue ("trim");
    abSnapshot.ride      = readParamValue ("ride");
    abSnapshot.character = readParamValue ("character");
    abSnapshot.preset    = readParamValue ("preset");
}

void VocalReadyProcessor::restoreABSnapshot()
{
    // A system write, not a user move: guarded so RIDE / CHARACTER are
    // not marked explicitly set by restoring the user's own values.
    internalParamWrite.store (true);
    writeParamValue ("cleanup", abSnapshot.cleanup);
    writeParamValue ("tune", abSnapshot.tune);
    writeParamValue ("key", abSnapshot.key);
    writeParamValue ("scale", abSnapshot.scale);
    writeParamValue ("retune", abSnapshot.retune);
    writeParamValue ("tone", abSnapshot.tone);
    writeParamValue ("dynamics", abSnapshot.dynamics);
    writeParamValue ("space", abSnapshot.space);
    writeParamValue ("auto", abSnapshot.autoMix);
    writeParamValue ("output", abSnapshot.output);
    writeParamValue ("trim", abSnapshot.trim);
    writeParamValue ("ride", abSnapshot.ride);
    writeParamValue ("character", abSnapshot.character);
    writeParamValue ("preset", abSnapshot.preset);
    internalParamWrite.store (false);
}

void VocalReadyProcessor::applyLearnedTarget()
{
    // B side from the last LEARN pass (persisted as voice memory, so it
    // also works after a reload). Guarded as a system write; RIDE /
    // CHARACTER are left exactly as the user had them - the learned
    // target holds no values for them.
    internalParamWrite.store (true);
    writeParamValue ("cleanup", learnedCleanup.load());
    writeParamValue ("tone", learnedTone.load());
    writeParamValue ("dynamics", learnedDyn.load());
    writeParamValue ("space", learnedSpace.load());
    writeParamValue ("output", learnedOutput.load());
    writeParamValue ("key", (float) learnedKey.load());
    writeParamValue ("scale", (float) learnedScale.load());
    internalParamWrite.store (false);
}

void VocalReadyProcessor::setAB (int index)
{
    index = juce::jlimit (0, 1, index);
    if (index == abCurrent.load())
        return;

    if (index == 1) // -> B: snapshot A, then apply the pro sound
    {
        snapshotAB();
        abHasSnapshot = true;
        if (hasLearnedTarget.load())
            applyLearnedTarget();
        else
            applyPreset ((int) readParamValue ("preset"));
    }
    else if (abHasSnapshot) // -> A: restore the snapshot exactly
    {
        restoreABSnapshot();
        abHasSnapshot = false;
    }

    abCurrent.store (index);
    writeParamValue ("ab", (float) index);
}

//==============================================================================
//==============================================================================
// Run #45: allocation-free coefficient updates. JUCE's
// Coefficients::make* factories return a fresh heap object (new
// Coefficients) on every call, so assigning one inside processBlock
// allocates on the audio thread - and the TONE section below did that
// for three filters on EVERY block. The ArrayCoefficients factories
// return the exact same six numbers as a stack std::array instead;
// writing those straight into the existing Coefficients object (via
// its public getRawCoefficients()) changes the sound in no way at all
// and allocates nothing.
static void setFilterCoeffs (juce::dsp::IIR::Coefficients<float>& coeffs,
                             const std::array<float, 6>& values) noexcept
{
    auto* raw = coeffs.getRawCoefficients();
    for (int i = 0; i < 6; ++i)
        raw[i] = values[i];
}

void VocalReadyProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    cancelLearnGlide();
    juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) samplesPerBlock, 2 };

    hpf.prepare (spec);
    hpf.setType (juce::dsp::StateVariableTPTFilterType::highpass);
    hpf.setResonance (0.6f);

    lowShelf.prepare (spec);
    presence.prepare (spec);
    airShelf.prepare (spec);
    deessBand.prepare (spec);
    *lowShelf.state = *juce::dsp::IIR::Coefficients<float>::makeLowShelf (sampleRate, 220.0f, 0.7f, 1.0f);
    *presence.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter (sampleRate, 4200.0f, 0.9f, 1.0f);
    *airShelf.state = *juce::dsp::IIR::Coefficients<float>::makeHighShelf (sampleRate, 11000.0f, 0.7f, 1.0f);
    *deessBand.state = *juce::dsp::IIR::Coefficients<float>::makeHighPass (sampleRate, 6500.0f);

    compressor.prepare (spec);
    compressor.setAttack (8.0f);
    compressor.setRelease (140.0f);

    reverb.prepare (spec);
    slapDelay.prepare (spec);
    slapDelay.setMaximumDelayInSamples ((int) sampleRate);
    slapDelay.setDelay ((float) (0.115 * sampleRate));

    shifterL.prepare (sampleRate);
    shifterR.prepare (sampleRate);

    // Run #45: sized generously (8192 samples), not exactly to the
    // prepare block size. LUNA can hand a block bigger than the one
    // prepareToPlay saw when the chain changes; the old exact sizing
    // made makeCopyOf reallocate on the audio thread (or the analysis
    // silently stop) on every such block.
    scratchA.setSize (2, 8192);
    scratchB.setSize (2, 8192);

    // Run #45: reset the chain-safety state.
    wasBypassed = false;
    spaceWasOn = false;
    tuneLatencyReported = false;
    detectSkip = 0;
    lastDetectedMidi = -1.0f;
    lastTone01 = -1.0f;
    rideGainDb = 0.0f;
    charLpL = 0.0f;
    charLpR = 0.0f;
    abCurrent.store ((int) abParam->load());
    abHasSnapshot = false;

    // Learn: any pass in progress is dropped; a landed result lives in
    // the parameter values themselves, so nothing else needs restoring.
    resetLearnAccumulators();
    learnArmed = false;
    learnPrevParam = learnParam->load() > 0.5f;
    learnWasPlaying = true;
    if (learnStatus.load() == 1)
        learnStatus.store (0);

    detectPos = 0;
    smoothedMidi = -1.0f;
    currentRatio = 1.0f;
    effTone = toneParam->load();
    effDyn = dynParam->load();
    effSpace = spaceParam->load();

    // Run #48: latency, measured (see PitchShifter::getMeanLatencySamples
    // in the header). The old hard-coded 1024 was the shifter's WINDOW,
    // not its delay: the two crossfaded taps sweep 0..1024 samples, so
    // the mean delay is 1024/2 = 512 samples while Tune is active and 0
    // when it is not. processBlock reports that dynamically; nothing is
    // reported from here, and the 1024-point spectrum FFT / 2048-sample
    // pitch detector are analysis-only and add no signal latency.
    // The pitch-shifter DSP itself is unchanged.
}

void VocalReadyProcessor::releaseResources() {}

bool VocalReadyProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Stereo mix / vocal bus only, by design - same proven layout as
    // Gutta Radio Ready and Gutta Element (Run #29: mono support removed).
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================
float VocalReadyProcessor::detectPitch (const float* mono, int numSamples)
{
    // Run #45: one autocorrelation pass, stride 2, throttled to every
    // second fill (~86 ms). The old version ran THREE full O(n^2)
    // passes over the whole 2048-sample window on every fill (best-lag
    // scan plus two more corrAt passes for the parabola) - roughly
    // 4-5 million multiply-adds in a single block, a per-detection CPU
    // spike on the audio thread and the single most likely cause of
    // dropouts when Vocal King sits in a chain. The new version
    // computes the normalized autocorrelation once into a stack array,
    // reads the parabola from that array, and detects on every second
    // sample (voice pitch lives well below 1 kHz, so nothing is lost).
    // Cost drops by more than 10x; the smoothed pitch the shifter and
    // the key votes use is unchanged in character.
    if (++detectSkip < 2)
        return lastDetectedMidi;
    detectSkip = 0;

    const double decimatedRate = (currentSampleRate > 0.0 ? currentSampleRate : 48000.0) * 0.5;
    const int n = numSamples / 2; // decimated window (1024 samples at 48 kHz)
    if (n < 8)
        return lastDetectedMidi;

    const int minLag = juce::jmax (1, (int) std::round (decimatedRate / 420.0));
    const int maxLag = juce::jmin (n - 2, (int) std::round (decimatedRate / 55.0));
    if (maxLag <= minLag)
        return lastDetectedMidi;

    double mean = 0.0;
    for (int i = 0; i < n; ++i)
        mean += mono[2 * i];
    mean /= (double) n;

    double energy = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double d = mono[2 * i] - mean;
        energy += d * d;
    }
    if (energy <= 1.0e-9)
        return lastDetectedMidi;

    // One autocorrelation pass over the decimated window.
    float corr[1024] {};
    for (int lag = minLag; lag <= maxLag; ++lag)
    {
        double s = 0.0;
        for (int i = 0; i + lag < n; ++i)
            s += (mono[2 * i] - mean) * (mono[2 * (i + lag)] - mean);
        corr[lag] = (float) (s / energy);
    }

    float bestCorr = 0.25f;
    int bestLag = -1;
    for (int lag = minLag; lag <= maxLag; ++lag)
    {
        if (corr[lag] > bestCorr)
        {
            bestCorr = corr[lag];
            bestLag = lag;
        }
    }
    if (bestLag < 0)
        return lastDetectedMidi;

    // Parabolic interpolation around the peak, from the same array.
    const double c0 = corr[bestLag - 1], c1 = corr[bestLag], c2 = corr[bestLag + 1];
    const double denom = c0 - 2.0 * c1 + c2;
    double shift = denom != 0.0 ? 0.5 * (c0 - c2) / denom : 0.0;
    shift = juce::jlimit (-0.5, 0.5, shift);
    const double freq = decimatedRate / ((double) bestLag + shift);
    lastDetectedMidi = (float) (69.0 + 12.0 * std::log2 (freq / 440.0));
    return lastDetectedMidi;
}

float VocalReadyProcessor::quantizeToScale (float midiNote, int root, int scaleType)
{
    static const int majorSet[] = { 0, 2, 4, 5, 7, 9, 11 };
    static const int minorSet[] = { 0, 2, 3, 5, 7, 8, 10 };
    if (scaleType == 2) return std::round (midiNote); // chromatic

    const int* set = (scaleType == 0) ? majorSet : minorSet;
    const int setSize = 7;
    auto allowed = [&] (int midi)
    {
        int pc = ((midi % 12) + 12) % 12;
        int rel = ((pc - root) % 12 + 12) % 12;
        for (int i = 0; i < setSize; ++i) if (set[i] == rel) return true;
        return false;
    };

    // Run #42: the old loop could return a note on one side before
    // checking a closer note on the other side. Pick the allowed note
    // nearest the sung pitch, searching outward one semitone at a time.
    const int base = (int) std::round (midiNote);
    for (int d = 0; d <= 12; ++d)
    {
        const bool upOk = allowed (base + d);
        const bool dnOk = allowed (base - d);
        if (upOk && dnOk)
            return (std::abs ((base + d) - midiNote) <= std::abs ((base - d) - midiNote))
                       ? (float) (base + d) : (float) (base - d);
        if (upOk) return (float) (base + d);
        if (dnOk) return (float) (base - d);
    }
    return (float) base;
}

void VocalReadyProcessor::updateAuto (float rms, float highRatio, float crestDb, double blockSeconds)
{
    accRms += rms; accHigh += highRatio; accPeak += crestDb; accCount++;
    analysisTimer += blockSeconds;
    if (analysisTimer < 0.75 || accCount == 0) return;

    float avgRms = accRms / (float) accCount;
    float avgHigh = accHigh / (float) accCount;
    float avgCrest = accPeak / (float) accCount;
    accRms = accHigh = accPeak = 0.0f; accCount = 0; analysisTimer = 0.0;

    float toneOff = (avgHigh < 0.05f) ? 22.0f : (avgHigh > 0.22f ? -12.0f : 4.0f);
    float dynOff = (avgCrest > 14.0f) ? 22.0f : (avgCrest < 7.0f ? -8.0f : 4.0f);
    float spaceOff = (avgRms < 0.015f) ? -6.0f : 5.0f;

    autoTone.store (toneOff);
    autoDyn.store (dynOff);
    autoSpace.store (spaceOff);
    autoActive.store (true);
}

//==============================================================================
// Learn (crown standard), modelled on Gutta Radio Ready's LEARN TRACK.
//
// While armed, the same per-block analysis AUTO MIX runs on (RMS level,
// high-band ratio, crest) is integrated over the whole pass, plus the
// quietest present block as a room-tone estimate. When the pass ends
// (3.0 s of vocal auto-finishes it while the track keeps playing -
// Run #39 - or the crown is pressed again, the host transport stops,
// or 3 s of silence follows signal) the averages become a starting
// point written into the real parameters, using the same thresholds
// AUTO MIX uses:
//
//     dull vocal (little top)     -> more Tone
//     harsh / sibilant vocal      -> less Tone
//     wide-open dynamics (crest)  -> more Dynamics
//     already-squashed vocal      -> less Dynamics
//     noisy room (floor is hot)   -> more Cleanup (gate + de-ess depth)
//
// The result is just the knobs themselves, so it saves with the session;
// AUTO MIX keeps riding on top of it exactly as before.
//==============================================================================
// Live spectrum (Run #42) - see PluginProcessor.h. Analysis only: copies
// the input into a FIFO and runs a 1024-point FFT when it fills. The
// audio itself is never touched, so this adds no latency and no
// distortion; the editor's EQ bars are driven by these real levels.
void VocalReadyProcessor::feedSpectrum (const juce::AudioBuffer<float>& buffer, int numChannels)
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

void VocalReadyProcessor::runSpectrumFft()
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
        const float prev = spectrumBandDb[b].load();
        const float coeff = db > prev ? 0.65f : 0.08f;
        spectrumBandDb[b].store (prev + coeff * (db - prev));
    }
}

void VocalReadyProcessor::resetLearnAccumulators()
{
    learnSignalSeconds = 0.0;
    learnSilenceSeconds = 0.0;
    learnRmsSum = 0.0;
    learnHighSum = 0.0;
    learnCrestSum = 0.0;
    learnBlocks = 0;
    learnFloorRms = 0.0f;
    learnElapsedSeconds.store (0.0f);
    // Run #42: fresh pitch-class votes for this pass. The last
    // detected key stays visible until a new pass finds another one.
    for (int i = 0; i < 12; ++i) learnPitchHist[i] = 0.0f;
    learnPitchVotes = 0;
}

void VocalReadyProcessor::updateLearn (float rms, float highRatio, float crestDb,
                                       double blockSeconds)
{
    const bool armedParam = learnParam->load() > 0.5f;

    // Transport state. Defaults to "playing" when the host offers no
    // playhead (e.g. the standalone app), so Learn never self-stops there.
    bool playing = true;
    if (auto* ph = getPlayHead())
        if (auto position = ph->getPosition())
            playing = position->getIsPlaying();

    // Rising edge of the toggle: start a fresh pass.
    if (armedParam && ! learnPrevParam)
    {
        resetLearnAccumulators();
        learnArmed = true;
        learnAutoFinalized.store (false);
        cancelLearnGlide();
        learnStatus.store (1);
    }

    if (learnArmed)
    {
        if (! armedParam)
        {
            // Crown pressed again: finish, or discard a too-short pass.
            finalizeLearn (learnSignalSeconds >= 3.0);
            learnArmed = false;
        }
        else if (learnWasPlaying && ! playing && learnSignalSeconds >= 3.0)
        {
            // Transport stopped after a real pass: finish on its own and
            // let the editor switch the toggle back off.
            finalizeLearn (true);
            learnArmed = false;
            learnAutoFinalized.store (true);
        }
        else if (rms > 0.0005f)   // actual vocal, not silence
        {
            learnSilenceSeconds = 0.0;
            learnSignalSeconds += blockSeconds;
            learnRmsSum += rms;
            learnHighSum += highRatio;
            learnCrestSum += crestDb;
            ++learnBlocks;

            // Room tone: the quietest block that still has signal in it
            // (between phrases) - digital silence does not count.
            if (rms >= 0.0002f && rms <= 0.01f
                && (learnFloorRms == 0.0f || rms < learnFloorRms))
                learnFloorRms = rms;

            learnElapsedSeconds.store ((float) learnSignalSeconds);

            // Run #39: auto-finish while the transport is still playing.
            // Before this, the pass only ended on a second crown press
            // or a transport stop, so letting a track run left the crown
            // gold forever. 3.0 s of vocal is a complete pass: apply it,
            // flip to status 2 (red/black, LEARNED! FINISHED), and let
            // the editor switch the toggle off.
            if (learnSignalSeconds >= 3.0)
            {
                finalizeLearn (true);
                learnArmed = false;
                learnAutoFinalized.store (true);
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
            learnSilenceSeconds += blockSeconds;

            if (learnSilenceSeconds >= 3.0 && learnSignalSeconds > 0.0)
            {
                finalizeLearn (true);
                learnArmed = false;
                learnAutoFinalized.store (true);
            }

            // Run #42: armed but nothing ever sang - 10 s of dead air
            // with zero signal heard. Report TOO SHORT instead of
            // hanging on gold forever waiting for a vocal that never came.
            if (learnSilenceSeconds >= 10.0 && learnSignalSeconds <= 0.0)
            {
                finalizeLearn (false);
                learnArmed = false;
                learnAutoFinalized.store (true);
            }
        }
    }

    learnPrevParam = armedParam;
    learnWasPlaying = playing;
}

void VocalReadyProcessor::turnLearnToggleOff()
{
    if (auto* learnParameter = apvts.getParameter ("learn"))
        if (learnParameter->getValue() > 0.5f)
            learnParameter->setValueNotifyingHost (0.0f);
}


void VocalReadyProcessor::startLearnGlide (const char* id, float to01)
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

void VocalReadyProcessor::stepLearnGlide()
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

void VocalReadyProcessor::cancelLearnGlide()
{
    learnGlideCount = 0;
    learnGlideStepsLeft = 0;
}

void VocalReadyProcessor::finalizeLearn (bool applyResults)
{
    if (! applyResults || learnBlocks == 0)
    {
        // Too short, or nothing heard: keep the current knobs and just
        // report that this pass did not land.
        learnStatus.store (3);
        turnLearnToggleOff();
        return;
    }

    const float avgRms = (float) (learnRmsSum / (double) learnBlocks);
    const float avgHigh = (float) (learnHighSum / (double) learnBlocks);
    const float avgCrest = (float) (learnCrestSum / (double) learnBlocks);

    // Run #30 (Element pattern): Vocal LEARN now aims at the same -14
    // LUFS house target instead of only setting tone/dynamics starting
    // points. avgRms is the whole-pass RMS, so measured loudness is
    // 20*log10(rms) - 0.691 (the same -0.691 constant Element uses).
    // The output trim closes the gap, bounded to +/-8 dB so a quiet or
    // hot vocal cannot slam the knob. The ceiling stays at -1 dBFS.
    const float measuredLufs = (float) (20.0 * std::log10 (juce::jmax (avgRms, 1.0e-6f)) - 0.691);
    learnMeasuredLufs.store (measuredLufs);
    // Run #33: loudness correction capped at +/-4 dB (was +/-8). A quiet
    // vocal no longer gets slammed up into the ceiling by LEARN.
    const float gainNeeded = juce::jlimit (-4.0f, 4.0f, -14.0f - measuredLufs);

    // Same thresholds as updateAuto, landed as absolute starting points
    // around the factory defaults (Tone 50 / Dynamics 45 / Space 25).
    // Run #33: LEARN is subtle and clean now. It used to land Tone 72 /
    // Dyn 67 / Space 30, then AUTO MIX stacked another +22/+22/+5 on
    // top - effective Tone 94, Dyn 89, Space 35: harsh, squashed and
    // wet ("so much reverb and everything too much"). The pro-vocal
    // target (dry, upfront, clear, tight low end - Kendrick "Not Like
    // Us" vocal) wants moderate, musical values: Tone 62/44/52,
    // Dyn 58/42/48, and Space kept LOW (12/18) so the vocal stays
    // dry and in front, never a reverb wash.
    float tone = avgHigh < 0.05f ? 62.0f : (avgHigh > 0.22f ? 44.0f : 52.0f);
    float dyn = avgCrest > 14.0f ? 58.0f : (avgCrest < 7.0f ? 42.0f : 48.0f);
    float space = avgRms < 0.015f ? 12.0f : 18.0f;

    float cleanup = 45.0f;
    if (learnFloorRms > 0.0f)
    {
        const float floorDb = 20.0f * std::log10 (learnFloorRms);
        cleanup = juce::jlimit (30.0f, 60.0f, juce::jmap (floorDb, -60.0f, -42.0f, 35.0f, 60.0f));
    }

    // Run #48 VOICE MEMORY (BLUEPRINT §3, the stand-out feature): the
    // plugin learns the voice OVER TIME, not just in one session. Each
    // new measurement is blended 50/50 with what the last LEARN pass
    // learned, so the plugin gets closer to THIS voice's signature
    // sound every pass instead of jumping back to factory defaults.
    // Works for ANY voice, any singer/rapper, any mic - the memory is
    // of the voice that sang into it, not of one singer. The stored
    // values survive reload (VoiceMemory in the state XML), so the
    // memory works across sessions, not just inside one.
    float landedOutput = juce::jlimit (-6.0f, 6.0f, outputParam->load() + gainNeeded);
    if (hasLearnedTarget.load())
    {
        cleanup = 0.5f * cleanup + 0.5f * learnedCleanup.load();
        tone    = 0.5f * tone    + 0.5f * learnedTone.load();
        dyn     = 0.5f * dyn     + 0.5f * learnedDyn.load();
        space   = 0.5f * space   + 0.5f * learnedSpace.load();
        landedOutput = 0.5f * landedOutput + 0.5f * learnedOutput.load();
    }

    // BLUEPRINT §9a: LEARN moves capped at +/-20 points per knob (and
    // loudness at +/-4 dB, see gainNeeded above). No single pass can
    // throw a knob across the dial, however the vocal measured.
    {
        auto capMove = [] (float target, float current)
        {
            return juce::jlimit (current - 20.0f, current + 20.0f, target);
        };
        cleanup = juce::jlimit (0.0f, 100.0f, capMove (cleanup, cleanupParam->load()));
        tone    = juce::jlimit (0.0f, 100.0f, capMove (tone, toneParam->load()));
        dyn     = juce::jlimit (0.0f, 100.0f, capMove (dyn, dynParam->load()));
        space   = juce::jlimit (0.0f, 100.0f, capMove (space, spaceParam->load()));
    }

    // Run #46: LEARN writes glide (see startLearnGlide) instead of
    // jumping, so the knobs visibly turn to the learned values.
    auto setParam = [this] (const char* id, float value)
    {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
            startLearnGlide (id, p->convertTo0to1 (value));
    };

    setParam ("cleanup", cleanup);
    setParam ("tone", tone);
    setParam ("dynamics", dyn);
    setParam ("space", space);
    // Loudness target (Run #30): the output trim now also moves, so a
    // quiet vocal comes up and a hot one comes down toward -14 LUFS.
    // Note processBlock adds dyn01 * 5 dB on top of the output trim, so
    // the landed level is approximate, like Element's limiter drive.
    setParam ("output", landedOutput);
    learnGlideStepsLeft = kLearnGlideSteps;

    // Run #42: KEY AUTO-DETECTION, listen-only. The pass voted for a
    // pitch class on every detected note (see processBlock). Pick the
    // root + scale whose notes cover the most votes; a winner needs at
    // least 8 votes and at least half of them in-scale, or the singer
    // was too short / too scattered to call and Key / Scale are left
    // exactly as the user had them. This only INFORMS the key - it
    // never retunes anything by itself (Tune stays off unless the
    // user turns it on). E minor, A minor, any key: the plugin finds
    // the singer's key while it learns.
    if (learnPitchVotes >= 8)
    {
        static const int majorSet[] = { 0, 2, 4, 5, 7, 9, 11 };
        static const int minorSet[] = { 0, 2, 3, 5, 7, 8, 10 };
        int bestRoot = -1, bestScale = 1;
        float bestScore = 0.0f;
        for (int root = 0; root < 12; ++root)
        {
            for (int scale = 0; scale < 2; ++scale)
            {
                const int* set = scale == 0 ? majorSet : minorSet;
                float score = 0.0f;
                for (int i = 0; i < 7; ++i)
                    score += learnPitchHist[((root + set[i]) % 12 + 12) % 12];
                if (score > bestScore) { bestScore = score; bestRoot = root; bestScale = scale; }
            }
        }
        // Run #48 VOICE MEMORY, key: a key is categorical, so it cannot
        // be blended 50/50 like a knob. The remembered key wins unless
        // the new pass disagrees with STRONG evidence (at least 12 votes
        // and at least 3/4 of them in-scale) - one short or scattered
        // pass never overwrites the voice's remembered key.
        const bool keySwitchAllowed = ! hasLearnedTarget.load()
            || bestRoot == learnedKey.load()
            || (learnPitchVotes >= 12 && bestScore >= 0.75f * (float) learnPitchVotes);
        if (bestRoot >= 0 && bestScore >= 0.5f * (float) learnPitchVotes && keySwitchAllowed)
        {
            learnDetectedKey.store (bestRoot);
            learnDetectedScale.store (bestScale);
            if (auto* keyParameter = apvts.getParameter ("key"))
                keyParameter->setValueNotifyingHost (
                    keyParameter->convertTo0to1 ((float) bestRoot));
            if (auto* scaleParameter = apvts.getParameter ("scale"))
                scaleParameter->setValueNotifyingHost (
                    scaleParameter->convertTo0to1 ((float) bestScale));
        }
    }

    // Run #48: keep this pass as A-B's B side and as the voice memory
    // (persisted in the state XML, so it survives reload), and
    // set RIDE to its 25% default - but never force it on if the user
    // turned it off (ride == 0 stays 0). The ride write is a system
    // write (guarded), so it is not read as the user moving the knob.
    hasLearnedTarget.store (true);
    learnedCleanup.store (cleanup);
    learnedTone.store (tone);
    learnedDyn.store (dyn);
    learnedSpace.store (space);
    learnedOutput.store (landedOutput);
    learnedKey.store ((int) keyParam->load());
    learnedScale.store ((int) scaleParam->load());
    learnPassCount.store (learnPassCount.load() + 1);
    if (std::abs (rideParam->load()) > 0.01f)
    {
        internalParamWrite.store (true);
        writeParamValue ("ride", 25.0f);
        internalParamWrite.store (false);
    }

    learnAppliedCleanup.store (cleanup);
    learnAppliedTone.store (tone);
    learnAppliedDyn.store (dyn);
    learnAppliedSpace.store (space);
    learnStatus.store (2);
    turnLearnToggleOff();
}

//==============================================================================
void VocalReadyProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int numCh = juce::jmin (2, buffer.getNumChannels());
    if (numSamples == 0) return;

    stepLearnGlide();

    // Run #42: feed the live spectrum analyzer from the raw input,
    // before any processing - and before the bypass early-return, so
    // the EQ bars stay alive on the input even while bypassed.
    feedSpectrum (buffer, numCh);

    // Bypass (Element pattern): audio passes through untouched, but the
    // editor's peak meter keeps reading the (unprocessed) input peak, so
    // the meter stays alive while bypassed. Vocal King has no separate
    // gain-reduction meter to zero. LEARN/AUTO analysis is skipped while
    // bypassed, exactly as in Element.
    if (bypassParam->load() > 0.5f)
    {
        // Run #45: flush the wet FX once, on bypass entry. The reverb
        // and slap delay were holding old audio while bypassed, so
        // coming back in burst stale sound into the chain; the gate /
        // de-ess envelopes could also duck the first bars back.
        // Resetting here means the chain comes back clean.
        if (! wasBypassed)
        {
            reverb.reset();
            slapDelay.reset();
            shifterL.reset();
            shifterR.reset();
            gateEnv = 0.0f;
            gateGain = 1.0f;
            deessEnv = 0.0f;
            rideGainDb = 0.0f;
            charLpL = 0.0f;
            charLpR = 0.0f;
            wasBypassed = true;
        }

        float blockPeak = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
            blockPeak = juce::jmax (blockPeak, buffer.getMagnitude (ch, 0, numSamples));

        float curPeak = outPeak.load (std::memory_order_relaxed);
        while (blockPeak > curPeak
               && ! outPeak.compare_exchange_weak (curPeak, blockPeak, std::memory_order_relaxed))
        {
        }

        return;
    }

    wasBypassed = false;

    // --- Run #48: INPUT TRIM + soft clip, before the main chain.
    // Hot inputs hit the sweet spot instead of hard distortion: the
    // trim (-24..+12 dB) is applied first, then a gentle tanh soft clip
    // with its knee at -1 dBFS (0.89125 linear) that asymptotes to
    // 1.0 (0 dBFS) instead of chopping the waveform. Below the knee the
    // signal is untouched. Bypassed audio never reaches this stage.
    {
        const float trimGain = juce::Decibels::decibelsToGain (trimParam->load());
        constexpr float softThresh = 0.8912509f; // -1 dBFS
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            for (int i = 0; i < numSamples; ++i)
            {
                float x = d[i] * trimGain;
                const float a = std::abs (x);
                if (a > softThresh)
                    x = std::copysign (softThresh + (1.0f - softThresh)
                        * std::tanh ((a - softThresh) / (1.0f - softThresh)), x);
                d[i] = x;
            }
        }
    }

    const float cleanup01 = cleanupParam->load() / 100.0f;
    const float tune01 = tuneParam->load() / 100.0f;
    const float retune01 = retuneParam->load() / 100.0f;
    const bool autoOn = autoParam->load() > 0.5f;
    const double blockSeconds = numSamples / currentSampleRate;

    // --- effective (possibly auto-adjusted) knob values, smoothed per block
    float toneTarget = toneParam->load() + (autoOn ? autoTone.load() : 0.0f);
    float dynTarget = dynParam->load() + (autoOn ? autoDyn.load() : 0.0f);
    float spaceTarget = spaceParam->load() + (autoOn ? autoSpace.load() : 0.0f);
    // Run #33: after a LEARN pass has landed, AUTO MIX only rides
    // gently (x0.25) and the effective values are capped to the
    // pro-vocal window (Tone <= 65, Dyn <= 60, Space <= 22), so a
    // learned vocal can never drift back into harsh / squashed / wet.
    // Manual knob moves before any LEARN are untouched.
    if (learnStatus.load() == 2)
    {
        toneTarget = juce::jlimit (30.0f, 65.0f,
            toneParam->load() + (autoOn ? autoTone.load() * 0.25f : 0.0f));
        dynTarget = juce::jlimit (25.0f, 60.0f,
            dynParam->load() + (autoOn ? autoDyn.load() * 0.25f : 0.0f));
        spaceTarget = juce::jlimit (0.0f, 22.0f,
            spaceParam->load() + (autoOn ? autoSpace.load() * 0.25f : 0.0f));
    }
    effTone += 0.10f * (juce::jlimit (0.0f, 100.0f, toneTarget) - effTone);
    effDyn += 0.10f * (juce::jlimit (0.0f, 100.0f, dynTarget) - effDyn);
    effSpace += 0.10f * (juce::jlimit (0.0f, 100.0f, spaceTarget) - effSpace);
    const float tone01 = effTone / 100.0f;
    const float dyn01 = effDyn / 100.0f;
    // Run #48: CHARACTER scales the Space amount - 0.5x at 0 (intimate,
    // drier), 1.0x at 50 (neutral), 1.5x at 100 (big stage), clamped to
    // the knob's own 0..1 range. It never writes the SPACE knob: the
    // knob's stored value is untouched, only the effective amount moves.
    const float character01 = characterParam->load() / 100.0f;
    const float space01 = juce::jlimit (0.0f, 1.0f,
        (effSpace / 100.0f) * (0.5f + character01));

    // --- input analysis for AUTO
    {
        double sumSq = 0.0; float peak = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = buffer.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
            {
                sumSq += (double) d[i] * d[i];
                peak = juce::jmax (peak, std::abs (d[i]));
            }
        }
        float rms = (float) std::sqrt (sumSq / juce::jmax (1, numSamples * numCh));
        float crestDb = (rms > 1.0e-5f && peak > 0.0f) ? 20.0f * std::log10 (peak / rms) : 0.0f;
        // high-band ratio filled in after the de-ess band runs (below); store rms/crest via statics of this block
        // We compute highRatio from the scratch band in the de-ess step and call updateAuto there.
        // Keep values in locals through a small lambda-free approach:
        struct Holder { float rms, crest; };
        Holder h { rms, crestDb };
        // stash for the de-ess step
        // (simple approach: recompute updateAuto after band energy is known)
        // Save into member scratch variables:
        // Using accSib as the per-block high energy accumulator input:
        // -- handled below.
        (void) h;
        // Per-block call happens after band pass; see below.
        // Store in thread-local style members:
        // (we reuse accSib to carry block rms and a file-static for crest is not allowed;
        //  instead compute updateAuto inputs inline below.)
        // NOTE: analysis completed in the band step.
        // To keep this simple, we pass rms/crest via lambda capture in the band step.
        // -- The code below performs the band step and then calls updateAuto.
        // We keep rms/crest in these locals:
        // (declared here so the band step can use them)
        // rms & crestDb remain in scope.
        // === BAND STEP (de-ess preparation) ===
        scratchA.makeCopyOf (buffer);
        juce::dsp::AudioBlock<float> bandBlock (scratchA);
        juce::dsp::ProcessContextReplacing<float> bandCtx (bandBlock);
        deessBand.process (bandCtx);

        double hfSq = 0.0;
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = scratchA.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i) hfSq += (double) d[i] * d[i];
        }
        float hfRms = (float) std::sqrt (hfSq / juce::jmax (1, numSamples * numCh));
        float highRatio = hfRms / juce::jmax (rms, 1.0e-5f);
        if (autoOn) updateAuto (rms, highRatio, crestDb, blockSeconds);
        updateLearn (rms, highRatio, crestDb, blockSeconds);
    }

    // --- CLEANUP: high-pass
    hpf.setCutoffFrequency (45.0f + cleanup01 * 85.0f);
    {
        juce::dsp::AudioBlock<float> block (buffer);
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        hpf.process (ctx);
    }

    // --- pitch detection (fills every detectSize samples)
    {
        auto* d0 = buffer.getReadPointer (0);
        for (int i = 0; i < numSamples; ++i)
        {
            detectBuffer[(size_t) detectPos] = d0[i];
            if (++detectPos >= detectSize)
            {
                detectPos = 0;
                float midi = detectPitch (detectBuffer.data(), detectSize);
                if (midi > 0.0f)
                {
                    if (smoothedMidi < 0.0f || std::abs (midi - smoothedMidi) > 3.0f)
                        smoothedMidi = midi;
                    else
                        smoothedMidi += 0.5f * (midi - smoothedMidi);
                }

                // Run #42: key vote for LEARN - one vote per detected
                // note, whether Tune is on or off. LEARN tallies these
                // into a pitch-class histogram and picks the singer's
                // key at the end of the pass.
                if (learnArmed && smoothedMidi > 0.0f)
                {
                    const int pc = ((int) std::lround (smoothedMidi) % 12 + 12) % 12;
                    learnPitchHist[pc] += 1.0f;
                    ++learnPitchVotes;
                }
            }
        }
    }

    // --- desired pitch ratio
    // Run #42: gentle correction only. The old code pulled every note
    // all the way to the (manual, default A minor) scale at 60% Tune
    // with a ~11 ms retune - a hard autotune sound on any vocal not
    // in A minor, including the user's E minor songs. Now: notes
    // already within 0.15 semitones of their target are left alone,
    // the pull is capped at about a semitone, and Tune only applies
    // half its strength, so a vocal stays human.
    float desiredRatio = 1.0f;
    if (smoothedMidi > 0.0f && tune01 > 0.01f)
    {
        int root = (int) keyParam->load();
        int scaleType = (int) scaleParam->load();
        float target = quantizeToScale (smoothedMidi, root, scaleType);
        targetMidi.store (target);
        detectedMidi.store (smoothedMidi);
        const float semisOff = target - smoothedMidi;
        float full = 1.0f;
        if (std::abs (semisOff) >= 0.15f)
            full = juce::jlimit (0.94f, 1.06f, std::pow (2.0f, semisOff / 12.0f));
        desiredRatio = 1.0f + (full - 1.0f) * tune01 * 0.5f;
    }
    else
    {
        detectedMidi.store (smoothedMidi);
    }

    double tau = 0.4 * std::pow (0.005 / 0.4, (double) retune01);
    float alpha = (float) (1.0 - std::exp (-blockSeconds / juce::jmax (tau, 0.001)));
    currentRatio += alpha * (desiredRatio - currentRatio);
    shifterL.setRatio (currentRatio);
    shifterR.setRatio (currentRatio);
    // Run #42: near-unity ratios pass dry - the shifter no longer
    // runs (and colours the vocal) for a sub-half-percent pull.
    const bool tuneActive = tune01 > 0.01f && std::abs (currentRatio - 1.0f) > 0.005f;

    // Run #48: report the shifter's real delay to the host, measured
    // from the delay-line code (PitchShifter::getMeanLatencySamples):
    // the two crossfaded taps sweep 0..1024 samples behind the input,
    // so the mean delay while Tune is active is 1024/2 = 512 samples
    // (~10.7 ms at 48 kHz), and 0 when Tune is off / passing dry.
    // Reporting 0 (as Run #29 did) left LUNA's delay compensation wrong
    // whenever Tune was on - the vocal sat late against the beat and
    // every other plugin in the chain. Tune is OFF by default, so a
    // fresh instance still reports 0 and stays sample-aligned. The
    // hard-coded 1024 latency is gone: no setLatencySamples (1024)
    // remains anywhere in this file.
    if (tuneActive != tuneLatencyReported)
    {
        tuneLatencyReported = tuneActive;
        setLatencySamples (tuneActive ? shifterL.getMeanLatencySamples() : 0);
    }

    // --- per-sample: gate + de-ess + pitch shift
    {
        auto* L = buffer.getWritePointer (0);
        auto* R = numCh > 1 ? buffer.getWritePointer (1) : nullptr;
        auto* hfL = scratchA.getWritePointer (0);
        auto* hfR = numCh > 1 ? scratchA.getWritePointer (1) : nullptr;

        const float gateThresh = (cleanup01 < 0.02f) ? 0.0f
            : std::pow (10.0f, juce::jmap (cleanup01, -55.0f, -32.0f) / 20.0f);
        const float gateFloor = 1.0f - cleanup01 * 0.85f;
        const float deessMax = cleanup01 * 0.75f; // fraction of HF that can be pulled down
        const float sr = (float) currentSampleRate;
        const float gateAtk = std::exp (-1.0f / (0.003f * sr));
        const float gateRel = std::exp (-1.0f / (0.120f * sr));
        const float essAtk = std::exp (-1.0f / (0.001f * sr));
        const float essRel = std::exp (-1.0f / (0.060f * sr));

        for (int i = 0; i < numSamples; ++i)
        {
            float peakIn = std::abs (L[i]);
            if (R) peakIn = juce::jmax (peakIn, std::abs (R[i]));
            float coef = (peakIn > gateEnv) ? gateAtk : gateRel;
            gateEnv = peakIn + coef * (gateEnv - peakIn);
            float gTarget = (gateThresh <= 0.0f || gateEnv > gateThresh) ? 1.0f : gateFloor;
            gateGain += 0.02f * (gTarget - gateGain);

            float hfPeak = std::abs (hfL[i]);
            if (hfR) hfPeak = juce::jmax (hfPeak, std::abs (hfR[i]));
            float ecoef = (hfPeak > deessEnv) ? essAtk : essRel;
            deessEnv = hfPeak + ecoef * (deessEnv - hfPeak);
            float gr = juce::jlimit (0.0f, deessMax, deessEnv * 1.4f);

            float l = L[i] * gateGain - gr * hfL[i];
            L[i] = tuneActive ? shifterL.processSample (l) : l;
            if (R)
            {
                float r = R[i] * gateGain - gr * hfR[i];
                R[i] = tuneActive ? shifterR.processSample (r) : r;
            }
        }
    }

    // --- TONE
    // Run #45: coefficients update only when the effective Tone has
    // actually moved (0.002 step), and through the allocation-free
    // setFilterCoeffs helper. The old code rebuilt all three filters
    // with heap-allocating make* factories on EVERY block - the
    // single most allocation-heavy spot in this plugin.
    if (std::abs (tone01 - lastTone01) > 0.002f)
    {
        float lowDb = (0.5f - tone01) * 8.0f;
        float presDb = (tone01 - 0.5f) * 10.0f;
        float airDb = (tone01 - 0.5f) * 12.0f;
        setFilterCoeffs (*lowShelf.state,
            juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (currentSampleRate, 220.0f, 0.7f, juce::Decibels::decibelsToGain (lowDb)));
        setFilterCoeffs (*presence.state,
            juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (currentSampleRate, 4200.0f, 0.9f, juce::Decibels::decibelsToGain (presDb)));
        setFilterCoeffs (*airShelf.state,
            juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (currentSampleRate, 11000.0f, 0.7f, juce::Decibels::decibelsToGain (airDb)));
        lastTone01 = tone01;
    }
    {
        juce::dsp::AudioBlock<float> block (buffer);
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        lowShelf.process (ctx);
        presence.process (ctx);
        airShelf.process (ctx);
    }

    // --- DYNAMICS
    {
        compressor.setThreshold (juce::jmap (dyn01, -12.0f, -32.0f));
        compressor.setRatio (juce::jmap (dyn01, 1.5f, 6.0f));
        juce::dsp::AudioBlock<float> block (buffer);
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        compressor.process (ctx);
    }

    // --- SPACE (parallel reverb + slap)
    // Run #45: flush the reverb and slap delay once, on the rising
    // edge of Space. At Space 0 the delay line is never pushed or
    // popped, so it holds stale audio; turning Space up used to release
    // that stale audio as a burst. Resetting here clears it.
    if (space01 > 0.005f && ! spaceWasOn)
    {
        reverb.reset();
        slapDelay.reset();
    }
    spaceWasOn = space01 > 0.005f;

    if (space01 > 0.005f)
    {
        juce::dsp::Reverb::Parameters rp;
        // Run #33: drier reverb at every Space setting - smaller room,
        // darker damping, so the vocal stays upfront, never washy.
        rp.roomSize = 0.35f + space01 * 0.25f;
        rp.damping = 0.60f;
        rp.wetLevel = 1.0f;
        rp.dryLevel = 0.0f;
        rp.width = 1.0f;
        reverb.setParameters (rp);
        scratchB.makeCopyOf (buffer);
        juce::dsp::AudioBlock<float> wetBlock (scratchB);
        juce::dsp::ProcessContextReplacing<float> wetCtx (wetBlock);
        reverb.process (wetCtx);

        const float revGain = space01 * 0.32f;
        const float slapGain = space01 * 0.16f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            auto* w = scratchB.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
            {
                float dry = d[i];
                float delayed = slapDelay.popSample (ch);
                slapDelay.pushSample (ch, dry + 0.22f * delayed);
                d[i] = dry + revGain * w[i] + slapGain * delayed;
            }
        }
    }

    // --- Run #48: CHARACTER air tilt - a SEPARATE downstream stage.
    // It never touches the TONE knob or its filters: a one-pole split
    // lifts or cuts only the air band after SPACE. Mapping (exact):
    //   0   -> -2 dB air (warmer, closer, intimate bedroom)
    //   50  ->  0 dB (exactly neutral: hfGain is 1, so y == x)
    //   100 -> +3 dB air (more present, big stage)
    {
        const float tiltDb = character01 < 0.5f
            ? -2.0f * (0.5f - character01) / 0.5f
            : 3.0f * (character01 - 0.5f) / 0.5f;
        const float hfGain = juce::Decibels::decibelsToGain (tiltDb);
        const float lpAlpha = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi
                                               * 800.0f / (float) currentSampleRate);
        auto* dL = buffer.getWritePointer (0);
        auto* dR = numCh > 1 ? buffer.getWritePointer (1) : nullptr;
        for (int i = 0; i < numSamples; ++i)
        {
            charLpL += lpAlpha * (dL[i] - charLpL);
            dL[i] = charLpL + (dL[i] - charLpL) * hfGain;
            if (dR != nullptr)
            {
                charLpR += lpAlpha * (dR[i] - charLpR);
                dR[i] = charLpR + (dR[i] - charLpR) * hfGain;
            }
        }
    }

    // --- Run #48: GAIN RIDE ("the sauce", family standard). After
    // LEARN, a slow envelope follower gently rides the level toward the
    // -14 dBFS RMS vocal target: attack ~300 ms (gain rising), release
    // ~800 ms (gain falling), smoothed every block, correction capped at
    // +/-3 dB and scaled by the RIDE knob (0 = off, 100 = full +/-3 dB).
    // It can never clip (capped, and the -1 dB ceiling still follows)
    // and never pumps (300/800 ms smoothing, no per-sample chasing).
    // Near-silence (RMS below -60 dBFS) holds the last correction
    // instead of boosting room noise. Applied as a smoothed gain after
    // the main chain, before the output trim / ceiling below. LEARN sets
    // ride to 25% (see finalizeLearn) but never forces it on from 0.
    float rideGain = 1.0f;
    {
        double sumSq = 0.0;
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = buffer.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
                sumSq += (double) d[i] * d[i];
        }
        const float rms = (float) std::sqrt (sumSq / juce::jmax (1, numSamples * numCh));
        const float ride01 = rideParam->load() / 100.0f;
        float desiredDb = rideGainDb; // hold (silence, or ride off and settled)
        if (rms > 0.001f) // -60 dBFS: below this, hold instead of riding noise up
            desiredDb = juce::jlimit (-3.0f, 3.0f, -14.0f - 20.0f * std::log10 (rms)) * ride01;
        else if (ride01 <= 0.0f)
            desiredDb = 0.0f;
        const float tau = desiredDb > rideGainDb ? 0.3f : 0.8f;
        const float coeff = 1.0f - std::exp ((float) (-blockSeconds / tau));
        rideGainDb = juce::jlimit (-3.0f, 3.0f, rideGainDb + coeff * (desiredDb - rideGainDb));
        rideGain = juce::Decibels::decibelsToGain (rideGainDb);
    }

    // --- OUTPUT + ceiling (-1 dB soft limit)
    {
        // Run #33: dynamics makeup was +5 dB at full Dyn, on top of the
        // LEARN output trim - another way a learned vocal got loud and
        // harsh. Now +3 dB max.
        float outGain = juce::Decibels::decibelsToGain (outputParam->load() + dyn01 * 3.0f);
        float blockPeak = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            for (int i = 0; i < numSamples; ++i)
            {
                float x = d[i] * rideGain * outGain;
                float a = std::abs (x);
                if (a > 0.75f)
                {
                    float lim = 0.75f + 0.141f * std::tanh ((a - 0.75f) / 0.141f);
                    x = std::copysign (lim, x);
                }
                d[i] = x;
                blockPeak = juce::jmax (blockPeak, std::abs (x));
            }
        }

        // Metering tap for the editor's peak meter (does not touch the audio).
        float curPeak = outPeak.load (std::memory_order_relaxed);
        while (blockPeak > curPeak
               && ! outPeak.compare_exchange_weak (curPeak, blockPeak, std::memory_order_relaxed))
        {
        }
    }
}

//==============================================================================
juce::AudioProcessorEditor* VocalReadyProcessor::createEditor()
{
    return new VocalReadyEditor (*this);
}

void VocalReadyProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto state = apvts.copyState(); state.isValid())
    {
        std::unique_ptr<juce::XmlElement> xml (state.createXml());
        // Run #30: persist the crown (see Element). learnStatus is
        // runtime-only, so without this a reloaded learned session
        // started gold again even though the knobs held the result.
        if (learnStatus.load() == 2)
        {
            auto* applied = new juce::XmlElement ("LearnApplied");
            applied->setAttribute ("value", 1);
            xml->addChildElement (applied);
        }
        // Run #48 VOICE MEMORY (BLUEPRINT §3): persist what LEARN
        // learned about this voice - the blended knob values, the
        // detected key/scale, and how many landed passes they came
        // from - so the next session refines from them instead of
        // starting over. The knob values themselves are already in the
        // APVTS state; this is the remembered LEARN result, which is
        // what finalizeLearn blends the next measurement 50/50 with.
        // The A-B snapshot is deliberately NOT persisted (see setAB).
        if (hasLearnedTarget.load())
        {
            auto* vm = new juce::XmlElement ("VoiceMemory");
            vm->setAttribute ("cleanup", (double) learnedCleanup.load());
            vm->setAttribute ("tone", (double) learnedTone.load());
            vm->setAttribute ("dynamics", (double) learnedDyn.load());
            vm->setAttribute ("space", (double) learnedSpace.load());
            vm->setAttribute ("output", (double) learnedOutput.load());
            vm->setAttribute ("key", learnedKey.load());
            vm->setAttribute ("scale", learnedScale.load());
            vm->setAttribute ("passes", learnPassCount.load());
            xml->addChildElement (vm);
        }
        copyXmlToBinary (*xml, destData);
    }
}

void VocalReadyProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));

    if (xml == nullptr)
        return;

    // Run #48 VOICE MEMORY: read the persisted learned values and
    // detach the child BEFORE replaceState, so it is not stored in the
    // ValueTree itself (and does not duplicate on every save).
    bool hasVoiceMemory = false;
    float vmCleanup = 0.0f, vmTone = 0.0f, vmDyn = 0.0f, vmSpace = 0.0f, vmOutput = 0.0f;
    int vmKey = 9, vmScale = 1, vmPasses = 0;
    if (auto* vm = xml->getChildByName ("VoiceMemory"))
    {
        hasVoiceMemory = true;
        vmCleanup = (float) vm->getDoubleAttribute ("cleanup", 0.0);
        vmTone    = (float) vm->getDoubleAttribute ("tone", 0.0);
        vmDyn     = (float) vm->getDoubleAttribute ("dynamics", 0.0);
        vmSpace   = (float) vm->getDoubleAttribute ("space", 0.0);
        vmOutput  = (float) vm->getDoubleAttribute ("output", 0.0);
        vmKey     = vm->getIntAttribute ("key", 9);
        vmScale   = vm->getIntAttribute ("scale", 1);
        vmPasses  = vm->getIntAttribute ("passes", 0);
        xml->removeChildElement (vm, true);
    }

    if (xml->hasTagName (apvts.state.getType()))
    {
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
        // Run #30: restore the crown from the LearnApplied child
        // written by getStateInformation (see above).
        if (auto* applied = xml->getChildByName ("LearnApplied"))
            if (applied->getIntAttribute ("value", 0) != 0)
                learnStatus.store (2);
    }
    else if (xml->hasTagName ("PARAMS"))
    {
        // Run #29 renamed the state root "PARAMS" -> "PARAMETERS".
        // Presets / sessions saved by earlier builds still load: their
        // values are re-rooted under the new name. (A "bypass" value is
        // not present in old state, so it keeps its default: off.)
        juce::ValueTree oldState = juce::ValueTree::fromXml (*xml);
        juce::ValueTree newState ("PARAMETERS");
        newState.copyPropertiesAndChildrenFrom (oldState, nullptr);
        apvts.replaceState (newState);
    }

    // Run #48: re-sync the session-only state after a state load. The
    // A-B snapshot is NOT persisted (see setAB), so a reload clears it:
    // A has nothing to restore until B is pressed again. The LEARN
    // target IS persisted (voice memory, restored below), so B uses
    // the remembered learned sound after a reload.
    // The ride / character "explicitly set" flags follow the loaded
    // values: a loaded value off the 25 / 50 default counts as set.
    abCurrent.store (juce::jlimit (0, 1, (int) readParamValue ("ab")));
    abHasSnapshot = false;
    hasLearnedTarget.store (false);
    rideUserSet.store (std::abs (readParamValue ("ride") - 25.0f) > 0.01f);
    characterUserSet.store (std::abs (readParamValue ("character") - 50.0f) > 0.01f);

    // Run #48 VOICE MEMORY restore (see the read above): the remembered
    // LEARN result comes back, so the next LEARN pass refines from it
    // 50/50 and A-B's B side is the remembered pro sound, not the
    // preset fallback. The A snapshot itself is still session-only.
    if (hasVoiceMemory)
    {
        hasLearnedTarget.store (true);
        learnedCleanup.store (vmCleanup);
        learnedTone.store (vmTone);
        learnedDyn.store (vmDyn);
        learnedSpace.store (vmSpace);
        learnedOutput.store (vmOutput);
        learnedKey.store (vmKey);
        learnedScale.store (vmScale);
        learnPassCount.store (vmPasses);
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VocalReadyProcessor();
}
