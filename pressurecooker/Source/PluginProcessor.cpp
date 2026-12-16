#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

const char* GuttaPressureCookerProcessor::knobId (int k)
{ static const char* n[] = {"input","threshold","ratio","attack","release","knee","makeup","mix","taste"}; return n[k]; }
const char* GuttaPressureCookerProcessor::knobName (int k)
{ static const char* n[] = {"INPUT","THRESHOLD","RATIO","ATTACK","RELEASE","KNEE","MAKEUP","MIX","TASTE"}; return n[k]; }
const char* GuttaPressureCookerProcessor::presetName (int i)
{ static const char* n[] = {"AUTO","VOCAL","BEAT","BASS","MIX BUS"}; return n[juce::jlimit(0,4,i)]; }

juce::AudioProcessorValueTreeState::ParameterLayout GuttaPressureCookerProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto add = [&l] (const char* id, const char* name, NormalisableRange<float> r, float def)
    { l.add (std::make_unique<AudioParameterFloat> (ParameterID{id,1}, name, r, def)); };
    add ("input",     "INPUT",     { -12.0f, 12.0f, 0.1f }, -2.0f);
    add ("threshold", "THRESHOLD", { -40.0f, 0.0f, 0.1f }, -18.0f);
    auto ratioRange = NormalisableRange<float> (1.0f, 20.0f, 0.1f);
    ratioRange.setSkewForCentre (4.0f);
    add ("ratio", "RATIO", ratioRange, 3.0f);
    auto atkRange = NormalisableRange<float> (0.1f, 100.0f, 0.1f);
    atkRange.setSkewForCentre (10.0f);
    add ("attack", "ATTACK", atkRange, 10.0f);
    auto relRange = NormalisableRange<float> (10.0f, 1000.0f, 1.0f);
    relRange.setSkewForCentre (120.0f);
    add ("release", "RELEASE", relRange, 120.0f);
    add ("knee",   "KNEE",   { 0.0f, 24.0f, 0.1f }, 12.0f);
    add ("makeup", "MAKEUP", { -6.0f, 18.0f, 0.1f }, 3.2f);
    add ("mix",    "MIX",    { 0.0f, 100.0f, 1.0f }, 100.0f);
    add ("taste",  "TASTE",  { 0.0f, 10.0f, 0.1f }, 0.0f); // starts zero, LEARN never touches it
    l.add (std::make_unique<AudioParameterChoice> (ParameterID{"preset",1}, "PRESET",
        StringArray {"AUTO","VOCAL","BEAT","BASS","MIX BUS"}, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"ab",1}, "A/B (B=cooked)", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"learn",1}, "LEARN", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"gainmatch",1}, "GAIN MATCH", true));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"delta",1}, "HEAR SQUEEZE", false));
    return l;
}

GuttaPressureCookerProcessor::GuttaPressureCookerProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
        .withInput  ("SIDECHAIN", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "GUTTA_DA_PRESSURE_COOKER", createLayout())
{
    learnParam = apvts.getRawParameterValue ("learn");
}

bool GuttaPressureCookerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto mainIn = layouts.getMainInputChannelSet();
    auto mainOut = layouts.getMainOutputChannelSet();
    if (mainIn != mainOut) return false;
    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo()) return false;
    if (layouts.inputBuses.size() > 1)
    {
        auto sc = layouts.inputBuses[1];
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void GuttaPressureCookerProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    grSmoothDb = 0; inEnv = outEnv = grEnv = 0;
    rmsIn = rmsOut = 0; matchCompDb = 0; lowState = 0;
    setLatencySamples (0);
}

void GuttaPressureCookerProcessor::applyPreset (int index)
{
    // input threshold ratio attack release knee makeup mix
    static const float p[5][8] = {
        {-2,-18,3,10,120,12,3.2f,100},   // AUTO (smart ears; LEARN decides)
        {-2,-18,3,10,120,12,3.2f,100},   // VOCAL smooth squeeze
        {-3,-16,4,30,180, 6,2.5f, 85},   // BEAT punch through, parallel
        {-2,-20,4,25,220, 9,2.0f,100},   // BASS hold it steady
        {-4,-14,2,30,200,18,1.5f, 70}};  // MIX BUS glue, gentle
    index = juce::jlimit (0, 4, index);
    for (int k = 0; k < NumKnobs - 1; ++k) // TASTE is his hand only, presets never touch it
        if (auto* par = apvts.getParameter (knobId (k)))
            par->setValueNotifyingHost (par->convertTo0to1 (p[index][k]));
    if (auto* par = apvts.getParameter ("preset"))
        par->setValueNotifyingHost (par->convertTo0to1 ((float) index));
    const juce::ScopedLock sl (teacherLock);
    teacher = juce::String ("PRODUCER IN THE ROOM: ") + presetName (index)
            + " - trim in first, squeeze only what needs it.";
}

void GuttaPressureCookerProcessor::startLearn()
{
    learnSignal = learnTotal = learnSumSq = learnLowSq = 0;
    learnPeak = 0; prevEnv = 0; prevSample = 0;
    learnTransients = 0; learnZeroCross = 0;
    learnProgress = 0.0f;
    learnState = (int) LearnState::Learning;
    const juce::ScopedLock sl (teacherLock);
    teacher = "LEARNING... play it, I'm reading the pressure.";
}

void GuttaPressureCookerProcessor::finishLearn()
{
    double n = juce::jmax (1.0, learnSignal);
    float rmsDb  = (float) (10.0 * std::log10 (learnSumSq / n + 1e-12));
    float peakDb = juce::Decibels::gainToDecibels (learnPeak, -60.0f);
    float crest  = peakDb - rmsDb;
    float lowRatio = (float) (learnLowSq / juce::jmax (1e-12, learnSumSq));
    float transPerSec = (float) (learnTransients / juce::jmax (0.1, n / sr));

    // Smart ears: what is this?
    int src = 1; // VOCAL
    if (lowRatio > 0.45f) src = 3;                              // BASS
    else if (crest > 15.0f || transPerSec > 6.0f) src = 2;      // BEAT
    else if (rmsDb > -15.0f && crest < 10.0f) src = 4;          // MIX BUS
    detectedSource = src;
    // preset stays AUTO; pill shows AUTO - detected source

    // 1 trim in first: peak lands near -6 so the squeeze has headroom.
    float input = juce::jlimit (-9.0f, 6.0f, -6.0f - peakDb);
    // 2 threshold where it grabs: just under the body of the sound.
    float thr = juce::jlimit (-36.0f, -6.0f, rmsDb + input - 1.0f);
    // 3 ratio how hard, by how wild the peaks are.
    float ratio = src == 4 ? 2.0f : (crest > 14.0f || src == 3) ? 4.0f : 3.0f;
    // 4/5 attack lets punch through, release in time with the song.
    float attack  = src == 2 ? 30.0f : src == 3 ? 25.0f : src == 4 ? 30.0f : 10.0f;
    float release = src == 3 ? 220.0f : src == 4 ? 200.0f
                  : juce::jlimit (60.0f, 300.0f, 240.0f - transPerSec * 18.0f);
    float knee = src == 2 ? 6.0f : src == 3 ? 9.0f : src == 4 ? 18.0f : 12.0f;
    // 7 makeup brings back about what the squeeze took (2-4 dB cooking).
    float estGr = juce::jlimit (0.0f, 8.0f,
        (peakDb + input - thr) * (1.0f - 1.0f / ratio) * 0.55f);
    float makeup = std::round (estGr * 10.0f) / 10.0f;
    float mix = src == 2 ? 85.0f : src == 4 ? 70.0f : 100.0f;

    float set[NumKnobs - 1] = { input, thr, ratio, attack, release, knee, makeup, mix }; // TASTE untouched by LEARN
    for (int k = 0; k < NumKnobs - 1; ++k)
    {
        set[k] = std::round (set[k] * 10.0f) / 10.0f;
        if (auto* par = apvts.getParameter (knobId (k)))
            par->setValueNotifyingHost (par->convertTo0to1 (set[k]));
    }
    auto fmt = [] (float v, int dec = 1)
    { return (v >= 0 ? "+" : "") + juce::String (v, dec); };
    juce::String line =
        "I HEARD " + juce::String (presetName (src)) + ": INPUT " + fmt (set[0])
        + " THRESHOLD " + juce::String (set[1], 0) + " RATIO " + juce::String (set[2], 0) + ":1"
        + " ATTACK " + juce::String (set[3], 0) + "ms RELEASE " + juce::String (set[4], 0) + "ms"
        + " KNEE " + juce::String (set[5] >= 10 ? "SOFT" : set[5] >= 3 ? "MED" : "HARD")
        + " MAKEUP " + fmt (set[6]) + " MIX " + juce::String (set[7], 0) + "%"
        + " - squeeze about " + juce::String (estGr, 1) + "dB. "
        "RULES: 1 trim in first 2 threshold = where it grabs 3 ratio = how hard "
        "4 attack lets the punch through 5 release in time with the song, no pumping "
        "6 knee soft = smooth, hard = obvious 7 makeup brings it back "
        "8 mix = parallel squeeze 9 gain-match A/B same loudness, louder ain't better "
        "10 2-4dB of squeeze is cooking, way more is overcooked. "
        "TASTE starts at zero and stays yours - LEARN never touches it. "
        "Double-click any knob to take control.";
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    learnWasOn = false;
    learnProgress = 1.0f;
    learnState = (int) LearnState::Learned;
    const juce::ScopedLock sl (teacherLock);
    teacher = line;
}

juce::String GuttaPressureCookerProcessor::teacherLine()
{
    const juce::ScopedLock sl (teacherLock);
    return teacher;
}

void GuttaPressureCookerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    auto mainBus = getBusBuffer (buffer, true, 0);
    const int n = mainBus.getNumSamples();
    const int chs = juce::jmin (2, mainBus.getNumChannels());
    if (n == 0 || chs == 0) return;

    // Bounce freeze: offline render never flips LEARN mid-bounce.
    bool learnOn = learnParam != nullptr && learnParam->load() > 0.5f && ! isNonRealtime();
    if (learnOn && ! learnWasOn) startLearn();
    learnWasOn = learnOn;
    bool learning = learnState.load() == (int) LearnState::Learning;

    // Detector source: sidechain ear if hooked up, else the track itself.
    const float* scData[2] = { nullptr, nullptr };
    int scChs = 0;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled())
    {
        auto sc = getBusBuffer (buffer, true, 1);
        scChs = juce::jmin (2, sc.getNumChannels());
        for (int c = 0; c < scChs; ++c) scData[c] = sc.getReadPointer (c);
    }

    const float inputDb = param ("input"), thr = param ("threshold");
    const float ratio = juce::jmax (1.0f, param ("ratio"));
    const float attackMs = param ("attack"), releaseMs = param ("release");
    const float knee = param ("knee"), makeupDb = param ("makeup");
    const float mixAmt = param ("mix") / 100.0f;
    const float taste = param ("taste") / 10.0f; // 0 = clean, his hand only
    const bool cooked = param ("ab") > 0.5f;
    const bool gainMatch = param ("gainmatch") > 0.5f;
    const bool delta = param ("delta") > 0.5f;
    const float inGain = juce::Decibels::decibelsToGain (inputDb);
    const float ceil = juce::Decibels::decibelsToGain (-1.0f);

    const float atkCoef = 1.0f - std::exp (-1.0f / (0.001f * attackMs * (float) sr));
    float blockPeakIn = 0, blockPeakOut = 0;
    double sumIn = 0, sumOut = 0;

    for (int i = 0; i < n; ++i)
    {
        float dry[2], det = 0;
        for (int c = 0; c < chs; ++c)
        {
            dry[c] = mainBus.getSample (c, i) * inGain;
            float d = scChs > 0 ? scData[juce::jmin (c, scChs - 1)][i] * inGain : dry[c];
            det = juce::jmax (det, std::abs (d)); // stereo-linked
        }
        float mono = dry[0];
        blockPeakIn = juce::jmax (blockPeakIn, std::abs (mainBus.getSample (0, i)));

        if (learning)
        {
            float raw = mainBus.getSample (0, i);
            if (std::abs (raw) > 0.003f || learnSignal > 0)
            {
                learnSignal += 1;
                learnSumSq += (double) raw * raw;
                float a = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * 200.0f / (float) sr);
                lowState += a * (raw - lowState);
                learnLowSq += (double) lowState * lowState;
                learnPeak = juce::jmax (learnPeak, std::abs (raw));
                float env = std::abs (raw);
                if (env > prevEnv * 2.2f && env > 0.08f) ++learnTransients;
                prevEnv += 0.002f * (env - prevEnv);
                if ((raw >= 0) != (prevSample >= 0)) ++learnZeroCross;
                prevSample = raw;
            }
        }

        // Static curve with soft knee -> target gain reduction (dB, positive).
        float detDb = juce::Decibels::gainToDecibels (det, -80.0f);
        float over = detDb - thr;
        float targetGr;
        if (knee > 0.1f && over > -knee * 0.5f && over < knee * 0.5f)
        {
            float t = over + knee * 0.5f;
            targetGr = (1.0f - 1.0f / ratio) * (t * t) / (2.0f * knee);
        }
        else
            targetGr = over > 0.0f ? over * (1.0f - 1.0f / ratio) : 0.0f;
        targetGr = juce::jlimit (0.0f, 30.0f, targetGr);

        // Program-dependent release: deep squeeze lets go a little quicker,
        // light squeeze breathes slower. Release knob is still the boss.
        float relMs = releaseMs * (0.7f + 0.6f * std::exp (-grSmoothDb / 6.0f));
        float relCoef = 1.0f - std::exp (-1.0f / (0.001f * relMs * (float) sr));
        grSmoothDb += (targetGr > grSmoothDb ? atkCoef : relCoef) * (targetGr - grSmoothDb);
        if (! std::isfinite (grSmoothDb)) grSmoothDb = 0;

        float compGain = juce::Decibels::decibelsToGain (-grSmoothDb + makeupDb);
        float matchGain = juce::Decibels::decibelsToGain (matchCompDb);
        for (int c = 0; c < chs; ++c)
        {
            float wet = dry[c] * compGain;
            if (taste > 0.001f) // warm seasoning, gentle saturation
                wet = std::tanh (wet * (1.0f + taste * 1.6f)) / (1.0f + taste * 0.55f);
            float out = dry[c] * (1.0f - mixAmt) + wet * mixAmt;
            if (delta) out = dry[c] - wet;      // hear only what's squeezed
            out *= matchGain;
            // Ceiling -1, soft shoulder, never busts.
            float a = std::abs (out);
            if (a > 0.7f)
                out = std::copysign (0.7f + (ceil - 0.7f) * std::tanh ((a - 0.7f) / (ceil - 0.7f)), out);
            if (! cooked) out = mainBus.getSample (c, i); // A = original, untouched
            mainBus.setSample (c, i, juce::jlimit (-ceil, ceil, out));
            blockPeakOut = juce::jmax (blockPeakOut, std::abs (mainBus.getSample (c, i)));
        }
        sumIn += (double) mono * mono;
        float o0 = mainBus.getSample (0, i);
        sumOut += (double) o0 * o0;
    }

    if (learning)
    {
        learnTotal += n;
        learnProgress = (float) juce::jlimit (0.0, 1.0, learnSignal / (3.0 * sr));
        if (learnSignal >= 3.0 * sr) finishLearn();
        else if (learnTotal >= 10.0 * sr)
        {
            learnState = (int) LearnState::NoSignal;
            if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
            learnWasOn = false;
            const juce::ScopedLock sl (teacherLock);
            teacher = "NO SIGNAL - play the track, then LEARN again.";
        }
    }

    // Gain-match servo: B rides at A's loudness so the ear judges squeeze,
    // not volume. Slow and gentle, off means it eases back to zero.
    {
        float blockRmsIn = std::sqrt ((float) (sumIn / n));
        float blockRmsOut = std::sqrt ((float) (sumOut / n));
        float c = 1.0f - std::exp (-(float) n / (0.4f * (float) sr));
        rmsIn += c * (blockRmsIn - rmsIn);
        rmsOut += c * (blockRmsOut - rmsOut);
        float target = 0.0f;
        if (gainMatch && cooked && ! delta && rmsIn > 0.003f && rmsOut > 0.003f)
            target = juce::jlimit (-9.0f, 9.0f,
                juce::Decibels::gainToDecibels (rmsIn, -60.0f)
              - juce::Decibels::gainToDecibels (rmsOut, -60.0f) + matchCompDb);
        matchCompDb += c * 0.5f * (target - matchCompDb);
    }

    float atk = 1.0f - std::exp (-(float) n / (0.010f * (float) sr));
    float rel = 1.0f - std::exp (-(float) n / (0.180f * (float) sr));
    inEnv += (blockPeakIn > inEnv ? atk : rel) * (blockPeakIn - inEnv);
    outEnv += (blockPeakOut > outEnv ? atk : rel) * (blockPeakOut - outEnv);
    grEnv += (grSmoothDb > grEnv ? atk : rel) * (grSmoothDb - grEnv);
    inLevelDb = juce::Decibels::gainToDecibels (inEnv, -60.0f);
    outLevelDb = juce::Decibels::gainToDecibels (outEnv, -60.0f);
    grDb = -grEnv;
}

void GuttaPressureCookerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("learnState", learnState.load(), nullptr);
    state.setProperty ("teacher", teacherLine(), nullptr);
    state.setProperty ("detectedSource", detectedSource.load(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}
void GuttaPressureCookerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        if (state.isValid())
        {
            apvts.replaceState (state);
            learnState = (int) state.getProperty ("learnState", (int) LearnState::Idle);
            detectedSource = (int) state.getProperty ("detectedSource", 1);
            const juce::ScopedLock sl (teacherLock);
            teacher = state.getProperty ("teacher", teacher).toString();
        }
    }
}
juce::AudioProcessorEditor* GuttaPressureCookerProcessor::createEditor()
{ return new GuttaPressureCookerEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{ return new GuttaPressureCookerProcessor(); }
