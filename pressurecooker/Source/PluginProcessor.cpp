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
    add ("input",     "INPUT",     { -12.0f, 12.0f, 0.1f }, 0.0f); // fresh zero
    add ("threshold", "THRESHOLD", { -40.0f, 0.0f, 0.1f }, 0.0f);
    auto ratioRange = NormalisableRange<float> (1.0f, 20.0f, 0.1f);
    ratioRange.setSkewForCentre (4.0f);
    add ("ratio", "RATIO", ratioRange, 1.0f);
    auto atkRange = NormalisableRange<float> (0.1f, 100.0f, 0.1f);
    atkRange.setSkewForCentre (10.0f);
    add ("attack", "ATTACK", atkRange, 0.1f);
    auto relRange = NormalisableRange<float> (10.0f, 1000.0f, 1.0f);
    relRange.setSkewForCentre (120.0f);
    add ("release", "RELEASE", relRange, 10.0f);
    add ("knee",   "KNEE",   { 0.0f, 24.0f, 0.1f }, 0.0f);
    add ("makeup", "MAKEUP", { -6.0f, 18.0f, 0.1f }, 0.0f);
    add ("mix",    "MIX",    { 0.0f, 100.0f, 1.0f }, 0.0f);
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
    index = juce::jlimit (0, 4, index);
    // Choosing ANY preset (same one mashed too) lines knobs to ZERO,
    // A/red waiting. Only LEARN sets them. TASTE is his, never touched.
    static const float zero[8] = {0,0,1,0.1f,10,0,0,0};
    for (int k = 0; k < NumKnobs - 1; ++k)
        if (auto* par = apvts.getParameter (knobId (k)))
            par->setValueNotifyingHost (par->convertTo0to1 (zero[k]));
    if (auto* par = apvts.getParameter ("preset"))
        par->setValueNotifyingHost (par->convertTo0to1 ((float) index));
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("delta")) par->setValueNotifyingHost (0.0f);
    learnWasOn = false;
    learnState = (int) LearnState::Idle;
    learnProgress = 0.0f;
    const juce::ScopedLock sl (teacherLock);
    teacher = juce::String ("GAIN STAGE first: peak sits about -12 (stage ")
            + juce::String (stageDb.load(), 1) + ") before any squeeze | "
            + presetName (index) + " waiting zero/A/red - hit LEARN.";
}

void GuttaPressureCookerProcessor::startLearn()
{
    learnSignal = learnTotal = learnSumSq = learnLowSq = 0;
    learnPeak = 0; prevEnv = 0; prevSample = 0;
    learnTransients = 0; learnZeroCross = 0; learnArmed = true;
    lowState = 0; // reset ears: leftover state was lying (v1.0.0 wrong)
    learnPresetAtStart = juce::jlimit (0, 4, (int) apvts.getRawParameterValue ("preset")->load());
    learnProgress = 0.0f;
    learnState = (int) LearnState::Learning;
    const juce::ScopedLock sl (teacherLock);
    teacher = "GAIN STAGE first, then LEARNING... play it, I'm reading the pressure.";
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
    if (lowRatio > 0.55f) src = 3;                              // BASS
    else if (crest > 12.0f || transPerSec > 4.0f) src = 2;      // BEAT
    else if (rmsDb > -13.0f && crest < 7.0f) src = 4;          // MIX BUS
    if (learnPresetAtStart != 0) src = learnPresetAtStart; // chosen preset learned for real
    detectedSource = src;
    // Repeat LEARN same song+preset: exact same numbers, no restage.
    {
        auto& s = sigs[learnPresetAtStart];
        if (s.valid && std::abs (crest - s.crest) <= 6.0f
            && std::abs (lowRatio - s.lowRatio) <= 0.30f
            && std::abs (transPerSec - s.transPerSec) <= 8.0f
            && std::abs (peakDb - s.peakDb) <= 6.0f)
        {
            for (int k = 0; k < NumKnobs - 1; ++k)
                if (auto* par = apvts.getParameter (knobId (k)))
                    par->setValueNotifyingHost (par->convertTo0to1 (s.set[k]));
            stageDb = s.stage; learnPeakDb = s.peakDb; detectedSource = s.src;
            if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
            if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
            learnWasOn = false; learnProgress = 1.0f;
            learnState = (int) LearnState::Learned;
            const juce::ScopedLock sl (teacherLock);
            teacher = s.teacher + " | LEARN AGAIN: same song, same numbers held.";
            return;
        }
    }
    // 1 GAIN STAGE first (top lesson): peak to about -12 under the hood.
    float stage = std::round (juce::jlimit (-18.0f, 6.0f, -12.0f - peakDb) * 10.0f) / 10.0f;
    stageDb = stage; learnPeakDb = peakDb;
    float input = 0.0f; // INPUT knob = your trim after staging
    // 2 threshold where it grabs: just under staged body.
    float thr = juce::jlimit (-36.0f, -6.0f, rmsDb + stage - 1.0f);
    // 3 ratio how hard, by how wild the peaks are.
    float ratio = src == 4 ? 2.0f : (crest > 14.0f || src == 3) ? 4.0f : 3.0f;
    // 4/5 attack lets punch through, release in time with the song.
    float attack  = src == 2 ? 30.0f : src == 3 ? 25.0f : src == 4 ? 30.0f : 10.0f;
    float release = src == 3 ? 220.0f : src == 4 ? 200.0f
                  : juce::jlimit (60.0f, 300.0f, 240.0f - transPerSec * 18.0f);
    float knee = src == 2 ? 6.0f : src == 3 ? 9.0f : src == 4 ? 18.0f : 12.0f;
    // 7 makeup brings back about what the squeeze took (2-4 dB cooking).
    float estGr = juce::jlimit (0.0f, 8.0f,
        (peakDb + stage - thr) * (1.0f - 1.0f / ratio) * 0.55f);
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
        "GAIN STAGED: peak " + juce::String (peakDb, 1) + " pulled "
        + fmt (stage) + " to about -12 first | I HEARD "
        + juce::String (presetName (src)) + ": INPUT " + fmt (set[0])
        + " THRESHOLD " + juce::String (set[1], 0) + " RATIO " + juce::String (set[2], 0) + ":1"
        + " ATTACK " + juce::String (set[3], 0) + "ms RELEASE " + juce::String (set[4], 0) + "ms"
        + " KNEE " + juce::String (set[5] >= 10 ? "SOFT" : set[5] >= 3 ? "MED" : "HARD")
        + " MAKEUP " + fmt (set[6]) + " MIX " + juce::String (set[7], 0) + "%"
        + " - squeeze about " + juce::String (estGr, 1) + "dB. "
        "RULES: 1 GAIN STAGE first, peak about -12 2 threshold = where it grabs 3 ratio = how hard "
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
    {
        LearnSig s; s.valid = true; s.peakDb = peakDb; s.stage = stage;
        s.crest = crest; s.lowRatio = lowRatio; s.transPerSec = transPerSec;
        s.src = src; s.teacher = line;
        for (int k = 0; k < NumKnobs - 1; ++k) s.set[k] = set[k];
        sigs[learnPresetAtStart] = s;
        if (learnPresetAtStart == 0) sigs[src] = s;
    }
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
    // AUTO GAIN-STAGE when put in: peak hold -> about -12, B only.
    // After LEARN the learned stage holds exact. A untouched.
    if (learnState.load() != (int) LearnState::Learned)
    {
        float rawPeak = 0;
        for (int c = 0; c < chs; ++c) rawPeak = juce::jmax (rawPeak, mainBus.getMagnitude (c, 0, n));
        if (rawPeak > 0.003f)
        {
            float peakDb = juce::Decibels::gainToDecibels (rawPeak, -60.0f);
            autoPeakHoldDb = juce::jmax (peakDb, autoPeakHoldDb - 0.5f * (float) n / (float) sr);
            stageDb = std::round (juce::jlimit (-18.0f, 6.0f, -12.0f - autoPeakHoldDb) * 10.0f) / 10.0f;
        }
    }
    stageSmoothDb += (1.0f - std::exp (-(float) n / (0.030f * (float) sr)))
                     * (stageDb.load() - stageSmoothDb);
    const float inGain = juce::Decibels::decibelsToGain (inputDb + stageSmoothDb);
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
        float mono = mainBus.getSample (0, i); // gain-match vs A original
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
                // Hysteresis transient count (v1.0.0 read ~700/sec, lying).
                prevEnv += 0.02f * (env - prevEnv);
                if (learnArmed && prevEnv > 0.25f) { ++learnTransients; learnArmed = false; }
                else if (! learnArmed && prevEnv < 0.12f) learnArmed = true;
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
    state.setProperty ("stageDb", stageDb.load(), nullptr);
    state.setProperty ("learnPeakDb", learnPeakDb.load(), nullptr);
    for (int k = 0; k < numPresets; ++k) if (sigs[k].valid)
    {
        juce::String s = juce::String (sigs[k].peakDb,3)+","+juce::String (sigs[k].stage,3)
            +","+juce::String (sigs[k].crest,3)+","+juce::String (sigs[k].lowRatio,3)
            +","+juce::String (sigs[k].transPerSec,3)+","+juce::String (sigs[k].src);
        for (int i = 0; i < 8; ++i) s += "," + juce::String (sigs[k].set[i],3);
        state.setProperty ("sig"+juce::String (k), s + "\n" + sigs[k].teacher, nullptr);
    }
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
            stageDb = (float) state.getProperty ("stageDb", 0.0);
            stageSmoothDb = stageDb.load();
            learnPeakDb = (float) state.getProperty ("learnPeakDb", -60.0);
            for (int k = 0; k < numPresets; ++k)
            {
                auto raw = state.getProperty ("sig"+juce::String (k), "").toString();
                if (raw.isEmpty()) continue;
                auto parts = juce::StringArray::fromTokens (raw.upToFirstOccurrenceOf ("\n",false,false), ",", "");
                if (parts.size() < 14) continue;
                LearnSig s; s.valid=true; s.peakDb=parts[0].getFloatValue();
                s.stage=parts[1].getFloatValue(); s.crest=parts[2].getFloatValue();
                s.lowRatio=parts[3].getFloatValue(); s.transPerSec=parts[4].getFloatValue();
                s.src=parts[5].getIntValue();
                for (int i=0;i<8;++i) s.set[i]=parts[6+i].getFloatValue();
                s.teacher = raw.fromFirstOccurrenceOf ("\n",false,false);
                sigs[k]=s;
            }
            const juce::ScopedLock sl (teacherLock);
            teacher = state.getProperty ("teacher", teacher).toString();
        }
    }
}
juce::AudioProcessorEditor* GuttaPressureCookerProcessor::createEditor()
{ return new GuttaPressureCookerEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{ return new GuttaPressureCookerProcessor(); }
