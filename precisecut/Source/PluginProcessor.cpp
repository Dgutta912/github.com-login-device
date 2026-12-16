#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

const char* GuttaPreciseCutProcessor::bandName (int b)
{ static const char* n[] = {"MUD","BOXY","HARSH","WARMTH","PUNCH","PRESENCE","AIR"}; return n[b]; }
const char* GuttaPreciseCutProcessor::bandId (int b)
{ static const char* n[] = {"mud","boxy","harsh","warmth","punch","presence","air"}; return n[b]; }
float GuttaPreciseCutProcessor::bandFreq (int b)
{ static const float f[] = {300.0f,600.0f,6500.0f,180.0f,90.0f,3000.0f,14000.0f}; return f[b]; }
const char* GuttaPreciseCutProcessor::presetName (int i)
{ static const char* n[] = {"AUTO","GUTTA RAP","GUTTA R&B","GUTTA ALL GENRES"}; return n[juce::jlimit(0,3,i)]; }

juce::AudioProcessorValueTreeState::ParameterLayout GuttaPreciseCutProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto knob = [&l] (const char* id, const char* name, float def)
    { l.add (std::make_unique<AudioParameterFloat> (ParameterID{id,1}, name,
        NormalisableRange<float> (-9.0f, 9.0f, 0.1f), def)); }; // BAM travel, clearly audible
    // LEARN order on the face too: cuts first, then seasoning.
    // Fresh insert: every knob at zero, nothing turned before LEARN.
    knob ("mud","MUD",0.0f); knob ("boxy","BOXY",0.0f); knob ("harsh","HARSH",0.0f);
    knob ("warmth","WARMTH",0.0f); knob ("punch","PUNCH",0.0f);
    knob ("presence","PRESENCE",0.0f); knob ("air","AIR",0.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID{"breathe",1},"BREATHE",
        NormalisableRange<float> (-10.0f,10.0f,0.1f), 0.0f)); // bipolar, 0 middle
    l.add (std::make_unique<AudioParameterFloat> (ParameterID{"output",1},"OUTPUT",
        NormalisableRange<float> (-9.0f,9.0f,0.1f), 0.0f)); // bipolar, 0 middle
    l.add (std::make_unique<AudioParameterChoice> (ParameterID{"preset",1},"PRESET",
        StringArray {"AUTO","GUTTA RAP","GUTTA R&B","GUTTA ALL GENRES"}, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"ab",1},"A/B (B=carved)", false)); // fresh = A original
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"learn",1},"LEARN", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"sc1on",1},"SC1 VOCAL ON", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID{"sc2on",1},"SC2 KICK ON", false));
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
    // RBJ shelf, exact. (v1.0.0 high-shelf signs were wrong - AIR was volume.)
    float A = std::pow (10.0f, gainDb / 40.0f);
    float w = 2.0f * juce::MathConstants<float>::pi * freq / (float) sr;
    float alpha = std::sin (w) / 2.0f * std::sqrt (2.0f), cw = std::cos (w);
    float sq = 2.0f * std::sqrt (A) * alpha;
    if (high)
    {
        float a0 = (A + 1.0f) - (A - 1.0f) * cw + sq;
        f.b0 = A * ((A + 1.0f) + (A - 1.0f) * cw + sq) / a0;
        f.b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cw) / a0;
        f.b2 = A * ((A + 1.0f) + (A - 1.0f) * cw - sq) / a0;
        f.a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cw) / a0;
        f.a2 = ((A + 1.0f) - (A - 1.0f) * cw - sq) / a0;
    }
    else
    {
        float a0 = (A + 1.0f) + (A - 1.0f) * cw + sq;
        f.b0 = A * ((A + 1.0f) - (A - 1.0f) * cw + sq) / a0;
        f.b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw) / a0;
        f.b2 = A * ((A + 1.0f) - (A - 1.0f) * cw - sq) / a0;
        f.a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw) / a0;
        f.a2 = ((A + 1.0f) + (A - 1.0f) * cw - sq) / a0;
    }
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
    index = juce::jlimit (0, 3, index);
    // Choosing ANY preset (ALL GENRES included) lines every knob back
    // to ZERO, A/red waiting. LEARN then learns that preset for real.
    for (int b = 0; b < NumBands; ++b)
        if (auto* par = apvts.getParameter (bandId (b))) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
    if (auto* par = apvts.getParameter ("breathe")) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
    if (auto* par = apvts.getParameter ("output")) par->setValueNotifyingHost (par->convertTo0to1 (0.0f));
    if (auto* par = apvts.getParameter ("preset")) par->setValueNotifyingHost (par->convertTo0to1 ((float) index));
    // Choosing a preset waits: back to A, LEARN red, staging cleared.
    // LEARN then learns that preset and flips to B green.
    if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (0.0f);
    if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
    learnWasOn = false;
    learnState = (int) LearnState::Idle;
    learnProgress = 0.0f;
    // Auto gain stage STAYS (never cleared): beat already sits right.
    const juce::ScopedLock sl (teacherLock);
    teacher = juce::String ("GAIN STAGED first: beat sits about -12 under the hood (stage ")
            + juce::String (stageDb.load(), 1) + ") before any EQ move | "
            + presetName (index) + " waiting zero/A/red - hit LEARN, I cut first, then season.";
}

void GuttaPreciseCutProcessor::startLearn()
{
    learnSignalSamples = learnTotalSamples = 0;
    learnPeak = 0.0f;
    learnPresetAtStart = juce::jlimit (0, 3, (int) apvts.getRawParameterValue ("preset")->load());
    // Reset analysis ears every LEARN: no leftover filter state lying.
    for (int b = 0; b < NumBands; ++b)
    { learnEnergy[b] = 0; ears[b].reset(); setBandpass (ears[b], bandFreq (b), 0.9f); earEnv[b] = 0; }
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
    // Song signature = band balance relative to middle + raw peak.
    float rel[NumBands]; for (int b = 0; b < NumBands; ++b) rel[b] = db[b] - mid;
    float peakDbNow = juce::Decibels::gainToDecibels (learnPeak, -60.0f);
    int key = learnPresetAtStart;
    // Repeat LEARN, same song + same preset: EXACT same numbers held.
    // No drift, no restage, no volume cut. Different section of the
    // same song still matches (balance within 4 dB, peak within 6).
    if (sigs[key].valid)
    {
        float maxDiff = 0;
        for (int b = 0; b < NumBands; ++b)
            maxDiff = juce::jmax (maxDiff, std::abs (rel[b] - sigs[key].rel[b]));
        if (maxDiff <= 4.0f && std::abs (peakDbNow - sigs[key].peakDb) <= 6.0f)
        {
            for (int b = 0; b < NumBands; ++b)
                if (auto* par = apvts.getParameter (bandId (b)))
                    par->setValueNotifyingHost (par->convertTo0to1 (sigs[key].set[b]));
            if (auto* par = apvts.getParameter ("breathe"))
                par->setValueNotifyingHost (par->convertTo0to1 (sigs[key].breathe));
            stageDb = sigs[key].stage; learnPeakDb = sigs[key].peakDb;
            detectedGenre = sigs[key].genre;
            if (auto* par = apvts.getParameter ("ab")) par->setValueNotifyingHost (1.0f);
            if (auto* par = apvts.getParameter ("learn")) par->setValueNotifyingHost (0.0f);
            learnWasOn = false; learnProgress = 1.0f;
            learnState = (int) LearnState::Learned;
            const juce::ScopedLock sl (teacherLock);
            teacher = sigs[key].teacher + " | LEARN AGAIN: same song, same numbers held.";
            return;
        }
    }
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
    // Preset really learned: analysis blended toward that preset's
    // target (R&B warm, RAP punchy, ALL balanced), breathe set by it.
    {
        static const float tgt[4][8] = {
            {0,0,0,0,0,0,0,0},
            {-2.0f,-1.2f,-1.0f,0.6f,1.4f,1.0f,0.8f,6.0f},
            {-1.2f,-0.8f,-1.6f,1.6f,0.7f,0.5f,0.6f,4.0f},
            {-1.5f,-1.0f,-0.8f,0.8f,1.0f,0.8f,0.7f,5.0f}};
        int eff = key == 0 ? detectedGenre.load() : key;
        for (int b = 0; b < NumBands; ++b) set[b] = 0.65f * set[b] + 0.35f * tgt[eff][b];
        if (auto* par = apvts.getParameter ("breathe"))
            par->setValueNotifyingHost (par->convertTo0to1 (tgt[eff][7]));
    }
    // Under-hood gain staging first: pull the raw peak to about -12
    // before the EQ works, so LEARN never fights a hot beat. Capped so
    // a quiet beat is never blasted up. Teacher tells the real number.
    float peakDb = juce::Decibels::gainToDecibels (learnPeak, -60.0f);
    float stage = juce::jlimit (-18.0f, 6.0f, -12.0f - peakDb);
    stage = std::round (stage * 10.0f) / 10.0f;
    learnPeakDb = peakDb;
    stageDb = stage;
    juce::String line = "GAIN STAGED: peak " + juce::String (peakDb, 1)
        + " pulled " + (stage >= 0 ? "+" : "") + juce::String (stage, 1)
        + " to about -12 | CUT FIRST: ";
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
    // Save signature under chosen preset; AUTO also under detected
    // genre, so LEARN again on R&B (etc.) returns the same numbers.
    {
        LearnSig s; s.valid = true; s.peakDb = peakDb; s.stage = stage;
        s.genre = detectedGenre.load(); s.teacher = line;
        s.breathe = apvts.getRawParameterValue ("breathe")->load();
        for (int b = 0; b < NumBands; ++b) { s.rel[b] = rel[b]; s.set[b] = set[b]; }
        sigs[key] = s;
        if (key == 0) sigs[juce::jlimit (1, 3, s.genre)] = s;
    }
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
        for (int c = 0; c < chs; ++c)
            learnPeak = juce::jmax (learnPeak, mainBus.getMagnitude (c, 0, n));
        if (blockPeak > 0.003f)
        {
            learnSignalSamples += n;
            for (int b = 0; b < NumBands; ++b) learnEnergy[b] += blockEnergy[b];
        }
        learnProgress = (float) juce::jlimit (0.0, 1.0, learnSignalSamples / (8.0 * sr)); // turtle pace
        if (learnSignalSamples >= 8.0 * sr) finishLearn(); // long enough: words + beat
        else if (learnTotalSamples >= 24.0 * sr)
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
    // AUTO GAIN-STAGE when put in: no manual work owed. Raw peak hold
    // (slow decay, stable, no pumping) -> stage to about -12 BEFORE
    // the EQ, even on A (measured) so B/manual sits right at hot input.
    // After LEARN the learned stage holds exact; preset choice re-arms
    // auto but keeps the current stage as its starting point.
    {
        float rawPeak = 0;
        for (int c = 0; c < chs; ++c) rawPeak = juce::jmax (rawPeak, mainBus.getMagnitude (c, 0, n));
        if (rawPeak > 0.003f && learnState.load() != (int) LearnState::Learned)
        {
            float peakDb = juce::Decibels::gainToDecibels (rawPeak, -60.0f);
            float decay = 0.5f * (float) n / (float) sr; // 0.5 dB/sec
            autoPeakHoldDb = juce::jmax (peakDb, autoPeakHoldDb - decay);
            autoPeakDb = autoPeakHoldDb;
            float target = juce::jlimit (-18.0f, 6.0f, -12.0f - autoPeakHoldDb);
            stageDb = std::round (target * 10.0f) / 10.0f;
        }
    }
    bool carved = apvts.getRawParameterValue ("ab")->load() > 0.5f;
    if (! carved) { outLevelDb = inLevelDb.load(); return; } // A = original, untouched

    float breatheRaw = apvts.getRawParameterValue ("breathe")->load() / 10.0f;
    // Bipolar: + breathes/carves, 0 middle off, - calms/fills back.
    float breathe = (breatheRaw >= 0 ? 1.0f : -1.0f)
                    * std::pow (std::abs (breatheRaw), 0.6f); // audible early, not faint
    // Dynamics breathes: hot problem bands cut deeper only when they
    // poke out; vocal SC carves presence/boxy, kick SC ducks mud/punch.
    float dyn[NumBands] {};
    // Dynamics read the STAGED level: same song hotter must not carve crazy.
    auto hot = [&] (int b) { return juce::jlimit (0.0f, 1.0f, (bandLevelDb[b].load() + stageDb.load() + 34.0f) / 22.0f); };
    dyn[Mud]   = -4.5f * breathe * hot (Mud);
    dyn[Boxy]  = -4.0f * breathe * hot (Boxy);
    dyn[Harsh] = -5.0f * breathe * hot (Harsh);
    // SC buttons: mash SC1/SC2, they light up and WORK even at BREATHE 0.
    // Bus hooked up (LUNA SIDECHAIN ASSIGN) = that signal drives it.
    // No bus signal = internal ears drive it (presence=vocal, punch=kick),
    // so both work in LUNA either way. Off = no carve, pill dim.
    bool sc1On = apvts.getRawParameterValue ("sc1on")->load() > 0.5f;
    bool sc2On = apvts.getRawParameterValue ("sc2on")->load() > 0.5f;
    float vocalDb = sc1LevelDb.load() > -45.0f ? sc1LevelDb.load() : bandLevelDb[Presence].load() + stageDb.load();
    float kickDb  = sc2LevelDb.load() > -45.0f ? sc2LevelDb.load() : bandLevelDb[Punch].load() + stageDb.load();
    float vocal = sc1On ? juce::jlimit (0.0f, 1.0f, (vocalDb + 36.0f) / 24.0f) : 0.0f;
    float kick  = sc2On ? juce::jlimit (0.0f, 1.0f, (kickDb + 36.0f) / 24.0f) : 0.0f;
    float scDepth = 0.75f + 0.25f * std::abs (breathe); // never dead at BREATHE 0
    dyn[Presence] += -4.0f * scDepth * vocal;
    dyn[Boxy]     += -2.4f * scDepth * vocal;
    dyn[Mud]      += -3.2f * scDepth * kick;
    dyn[Punch]    += -2.2f * scDepth * kick;
    for (int b = 0; b < NumBands; ++b)
    {
        dynSmooth[b] += (1.0f - std::exp (-(float) n / (0.050f * (float) sr))) * (dyn[b] - dynSmooth[b]);
        dynCutDb[b] = dynSmooth[b];
        float gain = apvts.getRawParameterValue (bandId (b))->load() + dynSmooth[b];
        if (b == Harsh) gain -= 0.85f * juce::jmax (0.0f, apvts.getRawParameterValue ("air")->load());
        if (b == Air && gain > 0.0f) gain *= 1.5f; // clean shine you can hear
        if (std::abs (gain - lastGain[b]) > 0.02f)
        {
            lastGain[b] = gain;
            for (int c = 0; c < 2; ++c)
            {
                if (b == Warmth)      setShelf (eq[c][b], bandFreq (b), gain, false);
                else if (b == Air)    setShelf (eq[c][b], bandFreq (b), gain, true);
                else                  setPeak  (eq[c][b], bandFreq (b), b == Punch ? 0.8f : b == Harsh ? 2.2f : 1.1f, gain);
            }
        }
    }
    // Gain staging lives under the hood on B only; A stays untouched.
    stageSmoothDb += (1.0f - std::exp (-(float) n / (0.030f * (float) sr)))
                     * (stageDb.load() - stageSmoothDb);
    float stageGain = juce::Decibels::decibelsToGain (stageSmoothDb);
    // Character, loudness-matched (Gutta LUNA: WARMTH/PRESENCE/AIR were
    // just volume). WARMTH = harmonic glow, PRESENCE = up-front transient
    // pop, AIR = clean shine (harsh dip above). Comp pulls level back so
    // the knob changes character, not just loudness.
    float warmthK = juce::jmax (0.0f, apvts.getRawParameterValue ("warmth")->load());
    float presK   = juce::jmax (0.0f, apvts.getRawParameterValue ("presence")->load());
    float airK    = juce::jmax (0.0f, apvts.getRawParameterValue ("air")->load());
    float compDb  = -0.30f * warmthK - 0.25f * presK - 0.25f * airK;
    float outGain = juce::Decibels::decibelsToGain (
        apvts.getRawParameterValue ("output")->load() - 0.3f + compDb);
    const float ceil = juce::Decibels::decibelsToGain (-1.0f);
    for (int c = 0; c < chs; ++c)
    {
        auto* d = mainBus.getWritePointer (c);
        for (int i = 0; i < n; ++i)
        {
            float x = d[i] * stageGain;
            for (int b = 0; b < NumBands; ++b) x = eq[c][b].process (x);
            if (warmthK > 0.01f) // harmonic warmth glow, not volume
            {
                float drive = 1.0f + warmthK * 0.55f;
                float sat = std::tanh (x * drive) / std::tanh (drive * 0.7f) * 0.7f;
                x = x * (1.0f - warmthK * 0.07f) + sat * (warmthK * 0.07f) * 1.6f;
            }
            if (presK > 0.01f) // up-front pop: fast-vs-slow transient lift
            {
                float a = std::abs (x);
                presFast[c] += 0.35f * (a - presFast[c]);
                presSlow[c] += 0.004f * (a - presSlow[c]);
                float pop = juce::jlimit (0.0f, 1.0f, (presFast[c] - presSlow[c]) * 3.0f);
                x *= 1.0f + presK * 0.16f * pop;
            }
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
    state.setProperty ("stageDb", stageDb.load(), nullptr);
    state.setProperty ("learnPeakDb", learnPeakDb.load(), nullptr);
    state.setProperty ("editorCovered", editorCovered.load(), nullptr);
    for (int k = 0; k < numPresets; ++k) if (sigs[k].valid)
    {
        juce::String s = juce::String (sigs[k].peakDb, 3) + "," + juce::String (sigs[k].stage, 3)
            + "," + juce::String (sigs[k].breathe, 3) + "," + juce::String (sigs[k].genre);
        for (int b = 0; b < NumBands; ++b) s += "," + juce::String (sigs[k].rel[b], 3);
        for (int b = 0; b < NumBands; ++b) s += "," + juce::String (sigs[k].set[b], 3);
        state.setProperty ("sig" + juce::String (k), s + "\n" + sigs[k].teacher, nullptr);
    }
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
            stageDb = (float) state.getProperty ("stageDb", 0.0);
            stageSmoothDb = stageDb.load();
            learnPeakDb = (float) state.getProperty ("learnPeakDb", -60.0);
            editorCovered = (int) state.getProperty ("editorCovered", 1);
            for (int k = 0; k < numPresets; ++k)
            {
                auto raw = state.getProperty ("sig" + juce::String (k), "").toString();
                if (raw.isEmpty()) continue;
                auto parts = juce::StringArray::fromTokens (raw.upToFirstOccurrenceOf ("\n", false, false), ",", "");
                if (parts.size() < 4 + 2 * NumBands) continue;
                LearnSig s; s.valid = true;
                s.peakDb = parts[0].getFloatValue(); s.stage = parts[1].getFloatValue();
                s.breathe = parts[2].getFloatValue(); s.genre = parts[3].getIntValue();
                for (int b = 0; b < NumBands; ++b) s.rel[b] = parts[4 + b].getFloatValue();
                for (int b = 0; b < NumBands; ++b) s.set[b] = parts[4 + NumBands + b].getFloatValue();
                s.teacher = raw.fromFirstOccurrenceOf ("\n", false, false);
                sigs[k] = s;
            }
            const juce::ScopedLock sl (teacherLock);
            teacher = state.getProperty ("teacher", teacher).toString();
        }
    }
}
juce::AudioProcessorEditor* GuttaPreciseCutProcessor::createEditor()
{ return new GuttaPreciseCutEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{ return new GuttaPreciseCutProcessor(); }
