#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

const char* GuttaPreciseCutProcessor::bandName (int b)
{ static const char* n[] = {"MUD","BOXY","HARSH","WARMTH","PUNCH","PRESENCE","AIR"}; return n[b]; }
const char* GuttaPreciseCutProcessor::bandId (int b)
{ static const char* n[] = {"mud","boxy","harsh","warmth","punch","presence","air"}; return n[b]; }
float GuttaPreciseCutProcessor::bandFreq (int b)
{ static const float f[] = {300.0f,600.0f,6500.0f,180.0f,90.0f,3000.0f,12000.0f}; return f[b]; }
const char* GuttaPreciseCutProcessor::presetName (int i)
{ static const char* n[] = {"AUTO","GUTTA RAP","GUTTA R&B","GUTTA ALL GENRES"}; return n[juce::jlimit(0,3,i)]; }

juce::AudioProcessorValueTreeState::ParameterLayout GuttaPreciseCutProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto knob = [&l] (const char* id, const char* name, float def)
    { l.add (std::make_unique<AudioParameterFloat> (ParameterID{id,1}, name,
        NormalisableRange<float> (-6.0f, 6.0f, 0.1f), def)); };
    // LEARN order on the face too: cuts first, then seasoning.
    knob ("mud","MUD",-1.5f); knob ("boxy","BOXY",-1.0f); knob ("harsh","HARSH",-0.8f);
    knob ("warmth","WARMTH",0.8f); knob ("punch","PUNCH",1.0f);
    knob ("presence","PRESENCE",0.8f); knob ("air","AIR",0.7f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID{"breathe",1},"BREATHE",
        NormalisableRange<float> (0.0f,10.0f,0.1f), 5.0f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID{"output",1},"OUTPUT",
        NormalisableRange<float> (-12.0f,6.0f,0.1f), 0.0f));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID{"preset",1},"PRESET",
        StringArray {"AUTO","GUTTA RAP","GUTTA R&B","GUTTA ALL GENRES"}, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"ab",1},"A/B (B=carved)", true));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"learn",1},"LEARN", false));
    return l;
}

GuttaPreciseCutProcessor::GuttaPreciseCutProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
        .withInput  ("VOCAL SIDECHAIN", juce::AudioChannelSet::stereo(), false)
        .withInput  ("KICK SIDECHAIN",  juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "GUTTA_PRECISE_CUT", createLayout())
{
    for (int b = 0; b < NumBands; ++b) { bandLevelDb[b] = -60.0f; dynCutDb[b] = 0.0f; }
    learnParam = apvts.getRawParameterValue ("learn");
}

bool GuttaPreciseCutProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto mainIn = layouts.getMainInputChannelSet();
    auto mainOut = layouts.getMainOutputChannelSet();
    if (mainIn != mainOut) return false;
    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo()) return false;
    for (int i = 1; i < layouts.inputBuses.size(); ++i)
    {
        auto sc = layouts.inputBuses[i];
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void GuttaPreciseCutProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    for (auto& ch : eq) for (auto& f : ch) f.reset();
    for (int b = 0; b < NumBands; ++b)
    { ears[b].reset(); setBandpass (ears[b], bandFreq (b), 0.9f); earEnv[b] = 0; dynSmooth[b] = 0; lastGain[b] = 999; }
    sc1Env = sc2Env = 0;
    setLatencySamples (0);
}

void GuttaPreciseCutProcessor::setPeak (Biquad& f, float freq, float q, float gainDb)
{
    float A = std::pow (10.0f, gainDb / 40.0f);
    float w = 2.0f * juce::MathConstants<float>::pi * freq / (float) sr;
    float alpha = std::sin (w) / (2.0f * q), cw = std::cos (w);
    float a0 = 1.0f + alpha / A;
    f.b0 = (1.0f + alpha * A) / a0; f.b1 = -2.0f * cw / a0; f.b2 = (1.0f - alpha * A) / a0;
    f.a1 = -2.0f * cw / a0;         f.a2 = (1.0f - alpha / A) / a0;
}
void GuttaPreciseCutProcessor::setShelf (Biquad& f, float freq, float gainDb, bool high)
{
    float A = std::pow (10.0f, gainDb / 40.0f);
    float w = 2.0f * juce::MathConstants<float>::pi * freq / (float) sr;
    float alpha = std::sin (w) / 2.0f * std::sqrt (2.0f), cw = std::cos (w);
    float sq = 2.0f * std::sqrt (A) * alpha, a0, s = high ? 1.0f : -1.0f;
    a0 = (A + 1.0f) + s * (A - 1.0f) * cw + sq;
    f.b0 = A * ((A + 1.0f) - s * (A - 1.0f) * cw + sq) / a0;
    f.b1 = s * 2.0f * A * ((A - 1.0f) - s * (A + 1.0f) * cw) / a0;
    f.b2 = A * ((A + 1.0f) - s * (A - 1.0f) * cw - sq) / a0;
    f.a1 = -s * 2.0f * ((A - 1.0f) + s * (A + 1.0f) * cw) / a0;
    f.a2 = ((A + 1.0f) + s * (A - 1.0f) * cw - sq) / a0;
}
void GuttaPreciseCutProcessor::setBandpass (Biquad& f, float freq, float q)
{
    float w = 2.0f * juce::MathConstants<float>::pi * freq / (float) sr;
    float alpha = std::sin (w) / (2.0f * q), cw = std::cos (w), a0 = 1.0f + alpha;
    f.b0 = alpha / a0; f.b1 = 0; f.b2 = -alpha / a0;
    f.a1 = -2.0f * cw / a0; f.a2 = (1.0f - alpha) / a0;
}

void GuttaPreciseCutProcessor::applyPreset (int index)
{
    // mud boxy harsh warmth punch presence air breathe
    static const float p[4][8] = {
        {-1.5f,-1.0f,-0.8f, 0.8f,1.0f,0.8f,0.7f,5.0f},   // AUTO (smart ears; LEARN decides)
        {-2.0f,-1.2f,-1.0f, 0.6f,1.4f,1.0f,0.8f,6.0f},   // GUTTA RAP (punch + words up)
        {-1.2f,-0.8f,-1.6f, 1.6f,0.7f,0.5f,0.6f,4.0f},   // GUTTA R&B (warm, harsh tamed)
        {-1.5f,-1.0f,-0.8f, 0.8f,1.0f,0.8f,0.7f,5.0f}};  // GUTTA ALL GENRES (notices everything)
    index = juce::jlimit (0, 3, index);
    for (int b = 0; b < NumBands; ++b)
        if (auto* par = apvts.getParameter (bandId (b))) par->setValueNotifyingHost (par->convertTo0to1 (p[index][b]));
    if (auto* par = apvts.getParameter ("breathe")) par->setValueNotifyingHost (par->convertTo0to1 (p[index][7]));
    if (auto* par = apvts.getParameter ("preset")) par->setValueNotifyingHost (par->convertTo0to1 ((float) index));
    const juce::ScopedLock sl (teacherLock);
    teacher = juce::String ("PRODUCER IN THE ROOM: ") + presetName (index) + " - cuts first, then seasoning.";
}

void GuttaPreciseCutProcessor::startLearn()
{
    learnSignalSamples = learnTotalSamples = 0;
    for (int b = 0; b < NumBands; ++b) learnEnergy[b] = 0;
    learnProgress = 0.0f;
    learnState = (int) LearnState::Learning;
    const juce::ScopedLock sl (teacherLock);
    teacher = "LEARNING... play the beat, I'm listening in order.";
}

void GuttaPreciseCutProcessor::finishLearn()
{
    // Band energy dB, relative to the middle band. Cut before boost:
    // 1 MUD 2 BOXY 3 HARSH cuts, then WARMTH PUNCH PRESENCE AIR.
    float db[NumBands], sorted[NumBands];
    for (int b = 0; b < NumBands; ++b)
    {
        double mean = learnEnergy[b] / juce::jmax (1.0, learnSignalSamples);
        db[b] = (float) (10.0 * std::log10 (mean + 1e-12));
        sorted[b] = db[b];
    }
    std::sort (sorted, sorted + NumBands);
    float mid = sorted[NumBands / 2];
    float set[NumBands];
    auto excess = [&] (int b) { return db[b] - mid; };
    set[Mud]   = juce::jlimit (-4.5f, 0.5f, -0.55f * juce::jmax (0.0f, excess (Mud))   - 0.8f);
    set[Boxy]  = juce::jlimit (-4.0f, 0.5f, -0.55f * juce::jmax (0.0f, excess (Boxy))  - 0.5f);
    set[Harsh] = juce::jlimit (-4.0f, 0.5f, -0.55f * juce::jmax (0.0f, excess (Harsh)) - 0.4f);
    set[Warmth]   = juce::jlimit (-1.5f, 2.5f, -0.30f * excess (Warmth)   + 0.6f);
    set[Punch]    = juce::jlimit (-1.5f, 2.5f, -0.30f * excess (Punch)    + 0.8f);
    set[Presence] = juce::jlimit (-1.5f, 2.5f, -0.30f * excess (Presence) + 0.6f);
    set[Air]      = juce::jlimit (-1.5f, 2.5f, -0.30f * excess (Air)      + 0.5f);
    // Smart ears read the genre/vibe through the dynamics.
    {
        float lowHit = excess (Punch) + excess (Mud), smooth = excess (Warmth) - excess (Harsh);
        int g = (lowHit > 3.0f && excess (Presence) > -2.0f) ? 1
              : (smooth > 2.0f && excess (Harsh) < 1.0f) ? 2 : 3;
        detectedGenre = g;
        if ((int) apvts.getRawParameterValue ("preset")->load() == 0)
            if (auto* par = apvts.getParameter ("preset")) par->setValueNotifyingHost (par->convertTo0to1 ((float) g));
    }
    juce::String line = "CUT FIRST: ";
    for (int b = 0; b < NumBands; ++b)
    {
        set[b] = std::round (set[b] * 10.0f) / 10.0f;
        if (auto* par = apvts.getParameter (bandId (b)))
            par->setValueNotifyingHost (par->convertTo0to1 (set[b]));
        line += juce::String (bandName (b)) + " " + (set[b] >= 0 ? "+" : "") + juce::String (set[b], 1)
              + (b < NumBands - 1 ? "  " : " - delicious.");
    }
    // Six EQ rules, taught every time he opens the box. Numbers above are
    // the real knob values, in LEARN order - truthful, never dressed up.
    line += " | 6 RULES: 1 cut before boost 2 cut narrow, boost wide "
            "3 small moves win 4 fix mud/boxy/harsh first "
            "5 season last, taste it 6 A/B it, trust your ear.";
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    learnWasOn = false;
    learnProgress = 1.0f;
    learnState = (int) LearnState::Learned;
    const juce::ScopedLock sl (teacherLock);
    teacher = line;
}

juce::String GuttaPreciseCutProcessor::teacherLine()
{
    const juce::ScopedLock sl (teacherLock);
    return teacher;
}

void GuttaPreciseCutProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    auto mainBus = getBusBuffer (buffer, true, 0);
    const int n = mainBus.getNumSamples();
    const int chs = juce::jmin (2, mainBus.getNumChannels());
    if (n == 0 || chs == 0) return;

    bool learnOn = learnParam != nullptr && learnParam->load() > 0.5f;
    if (learnOn && ! learnWasOn) startLearn();
    learnWasOn = learnOn;
    bool learning = learnState.load() == (int) LearnState::Learning;

    // Sidechain ears (bus inside the EQ). Disabled = internal ears only.
    float sc1Peak = 0, sc2Peak = 0;
    for (int bus = 1; bus <= 2; ++bus)
    {
        if (getBusCount (true) > bus && getBus (true, bus)->isEnabled())
        {
            auto sc = getBusBuffer (buffer, true, bus);
            float pk = 0;
            for (int c = 0; c < sc.getNumChannels(); ++c)
                pk = juce::jmax (pk, sc.getMagnitude (c, 0, n));
            if (bus == 1) sc1Peak = pk; else sc2Peak = pk;
        }
    }
    float atk = 1.0f - std::exp (-(float) n / (0.010f * (float) sr));
    float rel = 1.0f - std::exp (-(float) n / (0.180f * (float) sr));
    sc1Env += (sc1Peak > sc1Env ? atk : rel) * (sc1Peak - sc1Env);
    sc2Env += (sc2Peak > sc2Env ? atk : rel) * (sc2Peak - sc2Env);
    sc1LevelDb = juce::Decibels::gainToDecibels (sc1Env, -60.0f);
    sc2LevelDb = juce::Decibels::gainToDecibels (sc2Env, -60.0f);

    // Internal ears on mono sum + LEARN energy.
    double blockEnergy[NumBands] {};
    float blockPeak = 0;
    for (int i = 0; i < n; ++i)
    {
        float mono = 0;
        for (int c = 0; c < chs; ++c) mono += mainBus.getSample (c, i);
        mono /= (float) chs;
        blockPeak = juce::jmax (blockPeak, std::abs (mono));
        for (int b = 0; b < NumBands; ++b)
        {
            float y = ears[b].process (mono);
            blockEnergy[b] += (double) y * y;
        }
    }
    for (int b = 0; b < NumBands; ++b)
    {
        float rms = std::sqrt ((float) (blockEnergy[b] / n));
        earEnv[b] += (rms > earEnv[b] ? atk : rel) * (rms - earEnv[b]);
        bandLevelDb[b] = juce::Decibels::gainToDecibels (earEnv[b], -60.0f);
    }
    if (learning)
    {
        learnTotalSamples += n;
        if (blockPeak > 0.003f)
        {
            learnSignalSamples += n;
            for (int b = 0; b < NumBands; ++b) learnEnergy[b] += blockEnergy[b];
        }
        learnProgress = (float) juce::jlimit (0.0, 1.0, learnSignalSamples / (3.0 * sr));
        if (learnSignalSamples >= 3.0 * sr) finishLearn();
        else if (learnTotalSamples >= 10.0 * sr)
        {
            learnState = (int) LearnState::NoSignal;
            if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
            learnWasOn = false;
            const juce::ScopedLock sl (teacherLock);
            teacher = "NO SIGNAL - play the beat, then LEARN again.";
        }
    }

    inEnv += (blockPeak > inEnv ? atk : rel) * (blockPeak - inEnv);
    inLevelDb = juce::Decibels::gainToDecibels (inEnv, -60.0f);
    bool carved = apvts.getRawParameterValue ("ab")->load() > 0.5f;
    if (! carved) { outLevelDb = inLevelDb.load(); return; } // A = original, untouched

    float breathe = apvts.getRawParameterValue ("breathe")->load() / 10.0f;
    // Dynamics breathes: hot problem bands cut deeper only when they
    // poke out; vocal SC carves presence/boxy, kick SC ducks mud/punch.
    float dyn[NumBands] {};
    auto hot = [&] (int b) { return juce::jlimit (0.0f, 1.0f, (bandLevelDb[b].load() + 34.0f) / 22.0f); };
    dyn[Mud]   = -2.2f * breathe * hot (Mud);
    dyn[Boxy]  = -2.0f * breathe * hot (Boxy);
    dyn[Harsh] = -2.4f * breathe * hot (Harsh);
    float vocal = juce::jlimit (0.0f, 1.0f, (sc1LevelDb.load() + 36.0f) / 24.0f);
    float kick  = juce::jlimit (0.0f, 1.0f, (sc2LevelDb.load() + 36.0f) / 24.0f);
    dyn[Presence] += -2.6f * breathe * vocal;
    dyn[Boxy]     += -1.4f * breathe * vocal;
    dyn[Mud]      += -1.8f * breathe * kick;
    dyn[Punch]    += -1.2f * breathe * kick;
    for (int b = 0; b < NumBands; ++b)
    {
        dynSmooth[b] += (1.0f - std::exp (-(float) n / (0.050f * (float) sr))) * (dyn[b] - dynSmooth[b]);
        dynCutDb[b] = dynSmooth[b];
        float gain = apvts.getRawParameterValue (bandId (b))->load() + dynSmooth[b];
        if (std::abs (gain - lastGain[b]) > 0.02f)
        {
            lastGain[b] = gain;
            for (int c = 0; c < 2; ++c)
            {
                if (b == Warmth)      setShelf (eq[c][b], bandFreq (b), gain, false);
                else if (b == Air)    setShelf (eq[c][b], bandFreq (b), gain, true);
                else                  setPeak  (eq[c][b], bandFreq (b), b == Punch ? 0.8f : 1.1f, gain);
            }
        }
    }
    float outGain = juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("output")->load() - 0.3f);
    const float ceil = juce::Decibels::decibelsToGain (-1.0f);
    for (int c = 0; c < chs; ++c)
    {
        auto* d = mainBus.getWritePointer (c);
        for (int i = 0; i < n; ++i)
        {
            float x = d[i];
            for (int b = 0; b < NumBands; ++b) x = eq[c][b].process (x);
            x *= outGain;
            d[i] = juce::jlimit (-ceil, ceil, x); // ceiling -1, never busts
        }
    }
    float outPeak = 0;
    for (int c = 0; c < chs; ++c) outPeak = juce::jmax (outPeak, mainBus.getMagnitude (c, 0, n));
    outEnv += (outPeak > outEnv ? atk : rel) * (outPeak - outEnv);
    outLevelDb = juce::Decibels::gainToDecibels (outEnv, -60.0f);
}

void GuttaPreciseCutProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("learnState", learnState.load(), nullptr);
    state.setProperty ("teacher", teacherLine(), nullptr);
    state.setProperty ("detectedGenre", detectedGenre.load(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}
void GuttaPreciseCutProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        if (state.isValid())
        {
            apvts.replaceState (state);
            learnState = (int) state.getProperty ("learnState", (int) LearnState::Idle);
            detectedGenre = (int) state.getProperty ("detectedGenre", 1);
            const juce::ScopedLock sl (teacherLock);
            teacher = state.getProperty ("teacher", teacher).toString();
        }
    }
}
juce::AudioProcessorEditor* GuttaPreciseCutProcessor::createEditor()
{ return new GuttaPreciseCutEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{ return new GuttaPreciseCutProcessor(); }
