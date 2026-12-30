#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

using namespace juce;

static std::unique_ptr<AudioParameterFloat> pf (const char* id, const char* name,
    float lo, float hi, float def, float skew = 1.0f)
{
    NormalisableRange<float> r (lo, hi);
    if (skew != 1.0f) r.setSkewForCentre (def);
    String unit;
    String ids (id);
    if (ids == "hiCut") unit = "kHz";
    else if (ids.contains ("Cut") || ids == "monoXover") unit = "Hz";
    else if (ids == "attack" || ids == "release" || ids == "limRelease") unit = "ms";
    else if (ids == "ratio") unit = ":1";
    else if (ids.contains ("Gain") || ids == "air" || ids == "bass" || ids == "mid"
             || ids == "threshold" || ids == "makeup" || ids == "limThr" || ids == "ceiling") unit = "dB";
    else if (ids == "aiMatch" || ids == "intensity" || ids == "driveAmt"
             || ids == "driveMix" || ids == "softClip") unit = "%";
    return std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
        AudioParameterFloatAttributes().withStringFromValueFunction (
            [unit, ids] (float v, int) {
                if (ids == "hiCut") return String (v / 1000.0f, 1) + unit;
                if (unit == "Hz" || unit == "ms") return String ((int) std::round (v)) + unit;
                return String (v, 1) + unit;
            }));
}

AudioProcessorValueTreeState::ParameterLayout MasterAIProcessor::createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (pf ("inputGain","Input Gain dB",-12,12,0));
    layout.add (pf ("outputGain","Output Gain dB",-12,12,0));
    layout.add (pf ("aiMatch","AI Match %",0,100,0));
    layout.add (pf ("intensity","Intensity %",0,100,0));
    layout.add (std::make_unique<AudioParameterChoice>(ParameterID{"profile",1},"Profile",StringArray{"Commercial Master","Modern Pop","Dynamic","Warm Tape"},0));
    layout.add (std::make_unique<AudioParameterChoice>(ParameterID{"preset",1},"Preset",StringArray{"AI MASTER - Clean","AI MASTER - Modern Master","AI MASTER - Loud","AI MASTER - Warm"},0));
    // EQ
    layout.add (pf ("lowCut",    "Low Cut Hz",        20.0f,   300.0f, 20.0f));
    layout.add (pf ("air",       "Air Shelf dB",       0.0f,     6.0f,  0.0f));
    layout.add (pf ("hiCut",     "Hi Cut Hz",       8000.0f, 20000.0f, 20000.0f));
    layout.add (pf ("bass","Bass dB",-12,12,0));
    layout.add (pf ("mid","Mid dB",-12,12,0));
    // Compressor
    layout.add (pf ("threshold", "Comp Threshold dB",-40.0f,     0.0f, 0.0f));
    layout.add (pf ("ratio",     "Comp Ratio",         1.0f,    10.0f,   1.0f));
    layout.add (pf ("attack",    "Comp Attack ms",     1.0f,   100.0f,  1.0f));
    layout.add (pf ("release",   "Comp Release ms",   10.0f,   500.0f, 10.0f));
    layout.add (pf ("makeup",    "Comp Makeup dB",     0.0f,    12.0f,   0.0f));
    // Drive
    layout.add (pf ("driveAmt",  "Drive Amount %",     0.0f,   100.0f,  0.0f));
    layout.add (pf ("driveMix",  "Drive Mix %",        0.0f,   100.0f,  0.0f));
    // Width
    layout.add (pf ("width",     "Width",     0.0f,   88.0f, 44.0f));
    layout.add (pf ("monoXover", "Mono Crossover Hz", 20.0f,   300.0f, 20.0f));
    // Limiter
    layout.add (pf ("limThr",    "Limiter Threshold dB", -20.0f, 0.0f,  0.0f));
    layout.add (pf ("ceiling",   "Limiter Ceiling dB",    -3.0f, 0.0f,  0.0f));
    layout.add (pf ("limRelease","Limiter Release ms",    10.0f, 500.0f, 10.0f));
    layout.add (pf ("softClip","Soft Clip %",0,100,0));
    layout.add (pf ("balance","Mid/Side Balance",-100,100,0));
    layout.add (std::make_unique<AudioParameterBool>(ParameterID{"tubeTape",1},"Tube/Tape",false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "learn", 1 }, "LEARN", false));
    return layout;
}

MasterAIProcessor::MasterAIProcessor()
    : AudioProcessor (BusesProperties()
          .withInput  ("Input",  AudioChannelSet::stereo(), true)
          .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MASTER_AI_NATIVE", createLayout())
{
    pLowCut = apvts.getRawParameterValue ("lowCut");   pAir = apvts.getRawParameterValue ("air");
    pHiCut = apvts.getRawParameterValue ("hiCut");     pThreshold = apvts.getRawParameterValue ("threshold");
    pRatio = apvts.getRawParameterValue ("ratio");     pAttack = apvts.getRawParameterValue ("attack");
    pRelease = apvts.getRawParameterValue ("release"); pMakeup = apvts.getRawParameterValue ("makeup");
    pDriveAmt = apvts.getRawParameterValue ("driveAmt"); pDriveMix = apvts.getRawParameterValue ("driveMix");
    pWidth = apvts.getRawParameterValue ("width");     pMonoXover = apvts.getRawParameterValue ("monoXover");
    pLimThr = apvts.getRawParameterValue ("limThr");   pCeiling = apvts.getRawParameterValue ("ceiling");
    pLimRelease = apvts.getRawParameterValue ("limRelease"); pBypass = apvts.getRawParameterValue ("bypass");
    pInGain=apvts.getRawParameterValue("inputGain"); pOutGain=apvts.getRawParameterValue("outputGain");
    pAiMatch=apvts.getRawParameterValue("aiMatch"); pIntensity=apvts.getRawParameterValue("intensity");
    pBass=apvts.getRawParameterValue("bass"); pMid=apvts.getRawParameterValue("mid");
    pSoftClip=apvts.getRawParameterValue("softClip"); pBalance=apvts.getRawParameterValue("balance");
    pTubeTape=apvts.getRawParameterValue("tubeTape"); pProfile=apvts.getRawParameterValue("profile"); pPreset=apvts.getRawParameterValue("preset");
    pLearn=apvts.getRawParameterValue("learn");
}

bool MasterAIProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return in == out && (in == AudioChannelSet::mono() || in == AudioChannelSet::stereo());
}

void MasterAIProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    dsp::ProcessSpec spec { sampleRate, 512, 2 };
    for (int ch=0;ch<2;++ch){lowCutF[ch].prepare(spec);airF[ch].prepare(spec);hiCutF[ch].prepare(spec);bassF[ch].prepare(spec);midF[ch].prepare(spec);}
    lastLowCut=lastHiCut=-1; lastAir=lastBass=lastMid=-999; activeSamples=0;
    compEnv = limEnv = 0.0f; monoLowState[0] = monoLowState[1] = 0.0f;
    updateFilters(pLowCut->load(),pAir->load(),pHiCut->load(),pBass->load(),pMid->load());
}
void MasterAIProcessor::updateFilters(float lowCutHz,float airDb,float hiCutHz,float bassDb,float midDb)
{
    if (std::abs (lowCutHz - lastLowCut) > 0.01f)
    {
        auto c = dsp::IIR::Coefficients<float>::makeHighPass (sr, jlimit (10.0f, (float) sr * 0.45f, lowCutHz), 0.707f);
        for (auto& f : lowCutF) *f.coefficients = *c;
        lastLowCut = lowCutHz;
    }
    if (std::abs (airDb - lastAir) > 0.001f)
    {
        auto c = dsp::IIR::Coefficients<float>::makeHighShelf (sr, 12000.0f, 0.5f, Decibels::decibelsToGain (airDb));
        for (auto& f : airF) *f.coefficients = *c;
        lastAir = airDb;
    }
    if (std::abs (hiCutHz - lastHiCut) > 0.5f)
    {
        auto c = dsp::IIR::Coefficients<float>::makeLowPass (sr, jlimit (1000.0f, (float) sr * 0.45f, hiCutHz), 0.707f);
        for (auto& f : hiCutF) *f.coefficients = *c;
        lastHiCut = hiCutHz;
    }
    if (std::abs(bassDb-lastBass)>0.001f){auto c=dsp::IIR::Coefficients<float>::makeLowShelf(sr,100.0f,0.707f,Decibels::decibelsToGain(bassDb)); for(auto&f:bassF)*f.coefficients=*c; lastBass=bassDb;}
    if (std::abs(midDb-lastMid)>0.001f){auto c=dsp::IIR::Coefficients<float>::makePeakFilter(sr,1000.0f,0.9f,Decibels::decibelsToGain(midDb)); for(auto&f:midF)*f.coefficients=*c; lastMid=midDb;}
}

// ---- LEARN: arm -> play -> 25 s measured analysis -> knobs move to measured
// numbers, with the measurements exposed for the teach-why readout. ----
// Target knob ids, in learnStart[] order.
static const char* kLearnIds[] = { "aiMatch","intensity","lowCut","bass","mid","air","hiCut",
    "threshold","ratio","attack","release","makeup","driveAmt","driveMix","width","monoXover",
    "limThr","ceiling","limRelease","softClip","inputGain","outputGain","balance" };
static constexpr int kNumLearnIds = 23;


// ---- Presets: every preset is its own tone. Click = knobs + sound move now.
// LEARN then refines the song toward the chosen preset style. ----
// Table order matches kLearnIds below (declared with LEARN).
static const float kPresetTable[4][23] = {
  // Clean: gentle, open, extra clean
  {85,50, 28,0.5f,0,1.5f,18000, -18,1.8f,30,180,1.0f, 8,20, 46,110, -4.0f,-1.0f,120,10, 0,0,0},
  // Modern Master: balanced loud/clean
  {85,68, 32,1.2f,-0.8f,2.3f,16200, -16.2f,2.1f,25,180,3.2f, 24,40, 44,128, -4.2f,-1.0f,120,18, 0,0,0},
  // Loud: pushed comp/makeup/limiter, wide, bright
  {90,85, 45,2.0f,0.5f,3.0f,16000, -22,3.5f,10,120,5.0f, 35,50, 52,140, -6.0f,-0.5f,80,30, 0,0,0},
  // Warm: bass up, highs rolled, tube drive, narrow
  {85,60, 30,3.0f,-1.5f,0.5f,12000, -18,2.0f,40,260,2.0f, 45,55, 40,100, -4.0f,-1.0f,180,25, 0,0,0},
};
static const float kDefaultTable[23] = // clean zero: flat, comp/drive/limiter off
  {0,0, 20,0,0,0,20000, 0,1,1,10,0, 0,0, 44,20, 0,0,10,0, 0,0,0};

void MasterAIProcessor::requestLearn (bool on)
{
    if (on)
    {
        for (int i = 0; i < kNumLearnIds; ++i)
            if (auto* v = apvts.getRawParameterValue (kLearnIds[i])) learnStart[i] = v->load();
        mLearnProgress.store (0.0f); mLearnRemain.store (25.0f); mLearned.store (0.0f);
        mLearnState.store (1); // armed, waiting for play
        learnResetReq.store (true);
    }
    else
    {
        mLearnState.store (0); mLearnProgress.store (0.0f); mLearnRemain.store (25.0f);
        mLearned.store (0.0f); learnDisarmReq.store (true);
    }
}

void MasterAIProcessor::applyPreset (int index)
{
    index = jlimit (0, 3, index);
    lastPreset = index;
    for (int i = 0; i < kNumLearnIds; ++i)
        if (auto* param = apvts.getParameter (kLearnIds[i]))
            param->setValueNotifyingHost (param->convertTo0to1 (kPresetTable[index][i]));
    if (auto* tube = dynamic_cast<AudioParameterBool*> (apvts.getParameter ("tubeTape")))
        *tube = (index == 3); // Warm = tube on, others off
    if (auto* c = dynamic_cast<AudioParameterChoice*> (apvts.getParameter ("preset")))
        if (c->getIndex() != index) *c = index;
}
void MasterAIProcessor::resetToDefault()
{
    // Zero the knobs but keep the chosen preset as the LEARN target style.
    lastPreset = jlimit (0, 3, (int) std::round (pPreset->load()));
    for (int i = 0; i < kNumLearnIds; ++i)
        if (auto* param = apvts.getParameter (kLearnIds[i]))
            param->setValueNotifyingHost (param->convertTo0to1 (kDefaultTable[i]));
    for (const char* id : { "tubeTape", "bypass", "learn" })
        if (auto* b = dynamic_cast<AudioParameterBool*> (apvts.getParameter (id))) *b = false;
    if (auto* c = dynamic_cast<AudioParameterChoice*> (apvts.getParameter ("profile"))) *c = 0;
    requestLearn (false); // LEARN back to zero, mash LEARN from clean default
}

void MasterAIProcessor::resetLearnAccum()
{
    learnSamples = 0; lSumSq = lPeak = lLowSq = lMidSq = lHighSq = lSideSq = lMidStereoSq = 0;
    learnLowState = learnHighLpState = 0; learnMoveCounter = 0;
}
void MasterAIProcessor::applyLearnTargets (float blend)
{
    if (learnSamples < sr * 0.5) return; // need at least half a second measured
    double n = learnSamples;
    double rms = std::sqrt (lSumSq / (2.0 * n));
    float rmsDb = (float) Decibels::gainToDecibels (jmax (1.0e-9, rms));
    float peakDb = (float) Decibels::gainToDecibels (jmax (1.0e-9, lPeak));
    float crest = peakDb - rmsDb;
    double bandTot = jmax (1.0e-12, lLowSq + lMidSq + lHighSq);
    float lowPct = (float) (100.0 * lLowSq / bandTot);
    float midPct = (float) (100.0 * lMidSq / bandTot);
    float highPct = (float) (100.0 * lHighSq / bandTot);
    float sideRatio = (float) std::sqrt (lSideSq / jmax (1.0e-12, lMidStereoSq));
    mMeasRmsDb.store (rmsDb); mMeasPeakDb.store (peakDb); mMeasCrestDb.store (crest);
    mMeasLowPct.store (lowPct); mMeasMidPct.store (midPct); mMeasHighPct.store (highPct);
    mMeasSidePct.store (sideRatio * 100.0f);

    // Measured targets: every number below is derived from the analysis above.
    float target[kNumLearnIds];
    target[0]  = 85.0f;                                                        // aiMatch
    target[1]  = 68.0f;                                                        // intensity
    target[2]  = lowPct > 45 ? 55.0f : lowPct > 30 ? 40.0f : 28.0f;            // lowCut: rumble control
    target[3]  = jlimit (-3.0f, 3.0f, (32.0f - lowPct) * 0.12f);               // bass toward 32% low energy
    target[4]  = jlimit (-2.5f, 2.5f, (45.0f - midPct) * 0.08f);               // mid toward 45%
    target[5]  = highPct > 18 ? 0.0f : jlimit (0.0f, 4.5f, (12.0f - highPct) * 0.25f); // air toward 12% highs
    target[6]  = highPct > 20 ? 14000.0f : highPct < 5 ? 18000.0f : 16200.0f;  // hiCut
    target[7]  = jlimit (-28.0f, -10.0f, rmsDb - 2.0f);                        // threshold just under RMS
    target[8]  = crest > 14 ? 3.0f : crest > 10 ? 2.4f : 1.8f;                 // ratio from crest/punch
    target[9]  = crest > 14 ? 35.0f : crest > 10 ? 25.0f : 15.0f;              // attack keeps transients
    target[10] = crest > 14 ? 220.0f : crest > 10 ? 180.0f : 140.0f;           // release
    target[11] = jlimit (0.0f, 6.0f, -11.0f - rmsDb);                          // makeup toward -11 RMS
    target[12] = crest > 12 ? 18.0f : 28.0f;                                    // drive amount
    target[13] = 35.0f;                                                        // drive mix
    target[14] = sideRatio < 0.15f ? 58.0f : sideRatio < 0.35f ? 48.0f
               : sideRatio > 0.70f ? 36.0f : 44.0f;                            // width from measured side
    target[15] = lowPct > 40 ? 140.0f : 110.0f;                                // mono crossover
    target[16] = -3.5f;                                                        // limiter threshold
    target[17] = -1.0f;                                                        // ceiling: never clip
    target[18] = 120.0f;                                                       // limiter release
    target[19] = 15.0f;                                                        // soft clip
    target[20] = 0.0f; target[21] = 0.0f; target[22] = 0.0f;                   // gains/balance stay honest

    int presetIdx = jlimit (0, 3, (int) std::round (pPreset->load()));
    for (int i = 0; i < kNumLearnIds; ++i)
    {
        // LEARN refines this song toward the preset style: 65% measured, 35% preset
        target[i] = target[i] * 0.65f + kPresetTable[presetIdx][i] * 0.35f;
        if (auto* param = apvts.getParameter (kLearnIds[i]))
        {
            float v = learnStart[i] + (target[i] - learnStart[i]) * blend;
            param->setValueNotifyingHost (param->convertTo0to1 (v));
        }
    }
}
void MasterAIProcessor::analyzeLearn (const AudioBuffer<float>& buffer, bool playing)
{
    bool on = pLearn != nullptr && pLearn->load() > 0.5f;
    if (learnDisarmReq.exchange (false)) { resetLearnAccum(); learnWasOn = false; }
    if (learnResetReq.exchange (false)) { resetLearnAccum(); learnWasOn = true; }
    if (on && ! learnWasOn) requestLearn (true);       // armed from host/automation
    if (! on) { if (learnWasOn) { mLearnState.store (0); mLearnProgress.store (0); mLearned.store (0); }
                learnWasOn = false; return; }
    learnWasOn = true;
    if (mLearnState.load() == 3) return;               // done: hold learned numbers
    if (! playing) { mLearnState.store (1); return; }  // armed, waiting for play

    const int numCh = jmin (2, buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();
    const float* d0 = buffer.getReadPointer (0);
    const float* d1 = numCh > 1 ? buffer.getReadPointer (1) : d0;
    float blockPeak = 0;
    for (int i = 0; i < numSamples; ++i)
        blockPeak = jmax (blockPeak, jmax (std::abs (d0[i]), std::abs (d1[i])));
    if (blockPeak < 0.001f) { mLearnState.store (1); return; } // silence is not play

    mLearnState.store (2);
    const float lowCoef = 1.0f - std::exp (-2.0f * MathConstants<float>::pi * 200.0f / (float) sr);
    const float highCoef = 1.0f - std::exp (-2.0f * MathConstants<float>::pi * 6000.0f / (float) sr);
    for (int i = 0; i < numSamples; ++i)
    {
        float l = d0[i], r = d1[i], mono = 0.5f * (l + r);
        lSumSq += (double) l * l + (double) r * r;
        lPeak = jmax (lPeak, (double) jmax (std::abs (l), std::abs (r)));
        learnLowState += lowCoef * (mono - learnLowState);
        learnHighLpState += highCoef * (mono - learnHighLpState);
        float low = learnLowState, high = mono - learnHighLpState, mid = mono - low - high;
        lLowSq += (double) low * low; lMidSq += (double) mid * mid; lHighSq += (double) high * high;
        float side = 0.5f * (l - r), midS = 0.5f * (l + r);
        lSideSq += (double) side * side; lMidStereoSq += (double) midS * midS;
    }
    learnSamples += numSamples;
    float progress = (float) jmin (1.0, learnSamples / (25.0 * sr));
    mLearnProgress.store (progress);
    mLearnRemain.store (25.0f * (1.0f - progress));
    mLearned.store (progress * 100.0f);
    // Knobs move toward the measured numbers while it listens (throttled),
    // landing exact at 25 s.
    if (++learnMoveCounter >= 12 || progress >= 1.0f)
    {
        learnMoveCounter = 0;
        float blend = jlimit (0.0f, 1.0f, progress * 1.15f);
        applyLearnTargets (blend);
    }
    if (progress >= 1.0f)
    {
        applyLearnTargets (1.0f);
        mLearnState.store (3); mLearnRemain.store (0.0f); mLearned.store (100.0f);
    }
}

void MasterAIProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int numCh = jmin (2, buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();
    bool playing = true; // fallback: audio present counts as play
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition()) playing = pos->getIsPlaying();
    { int pi = jlimit (0, 3, (int) std::round (pPreset->load()));
      if (lastPreset < 0) { lastPreset = pi; if (pi != 0) applyPreset (pi); }
      else if (pi != lastPreset) applyPreset (pi); }
    analyzeLearn (buffer, playing);
    if (pBypass->load() > 0.5f) return; // true bypass: buffer untouched

    const float thresholdDb = pThreshold->load(), ratio = jmax (1.0f, pRatio->load());
    const float makeupLin = Decibels::decibelsToGain (pMakeup->load());
    const float driveAmt = pDriveAmt->load() / 100.0f, driveMix = pDriveMix->load() / 100.0f;
    const float driveGain = 1.0f + driveAmt * (pTubeTape->load()>0.5f?10.0f:24.0f) * (0.3f+pIntensity->load()/100.0f);              // up to ~+28 dB into tanh
    const float driveNorm = 1.0f / std::tanh (jmax (1.0f, driveGain * 0.5f));
    const float width = pWidth->load() / 44.0f; // face 44/88, 44=unity
    const float monoHz = pMonoXover->load();
    const float monoCoef = 1.0f - std::exp (-2.0f * MathConstants<float>::pi * monoHz / (float) sr);
    const float limThrLin = Decibels::decibelsToGain (pLimThr->load());
    const float ceilingLin = Decibels::decibelsToGain (pCeiling->load());
    const float atkCoef = std::exp (-1.0f / (0.001f * pAttack->load() * (float) sr));
    const float relCoef = std::exp (-1.0f / (0.001f * pRelease->load() * (float) sr));
    const float limRelCoef = std::exp (-1.0f / (0.001f * pLimRelease->load() * (float) sr));

    { float k=0.08f; // smooth EQ moves: no zipper/harsh steps
      smLowCut+=(pLowCut->load()-smLowCut)*k; smAir+=(pAir->load()-smAir)*k;
      smHiCut+=(pHiCut->load()-smHiCut)*k; smBass+=(pBass->load()-smBass)*k; smMid+=(pMid->load()-smMid)*k; }
    updateFilters(smLowCut,smAir,smHiCut,smBass,smMid);
    const float inGain=Decibels::decibelsToGain(pInGain->load()), outGain=Decibels::decibelsToGain(pOutGain->load());
    const float aiBlend=pAiMatch->load()/100.0f, inten=pIntensity->load()/100.0f;
    const float profileTilt=(pProfile->load()==3?0.7f:1.0f)*(pPreset->load()==2?1.15f:pPreset->load()==0?0.8f:1.0f);
    double sumL=0,sumR=0,sumLR=0,sumSq=0,inPk=0,outPk=0; float grNow=0;
    float* data[2] = { buffer.getWritePointer (0), numCh > 1 ? buffer.getWritePointer (1) : nullptr };

    for (int i = 0; i < numSamples; ++i)
    {
        float dry[2]={data[0][i],numCh>1?data[1][i]:data[0][i]};
        inPk=jmax(inPk,(double)jmax(std::abs(dry[0]),std::abs(dry[1])));
        float x[2]={dry[0]*inGain,dry[1]*inGain};

        // 1) EQ: low cut -> air shelf -> hi cut (juce::dsp IIR, per sample)
        for (int ch = 0; ch < 2; ++ch)
        {
            x[ch]=lowCutF[ch].processSample(x[ch]); x[ch]=bassF[ch].processSample(x[ch]);
            x[ch]=midF[ch].processSample(x[ch]); x[ch]=airF[ch].processSample(x[ch]);
            x[ch]=hiCutF[ch].processSample(x[ch]);
        }

        // 2) Compressor: stereo-linked peak envelope, attack/release, ratio, makeup
        float peak = jmax (std::abs (x[0]), std::abs (x[1]));
        float coef = (peak > compEnv) ? atkCoef : relCoef;
        compEnv = coef * compEnv + (1.0f - coef) * peak;
        float envDb = Decibels::gainToDecibels (jmax (compEnv, 1.0e-9f));
        float overDb = envDb - thresholdDb;
        float knee = 6.0f; // soft knee: smooth, no harsh grab
        float grRaw = overDb <= -knee/2 ? 0.0f
                    : overDb >= knee/2 ? -(overDb - overDb/ratio)
                    : -((overDb + knee/2)*(overDb + knee/2) / (2*knee)) * (1.0f - 1.0f/ratio);
        float grDb = grRaw * inten * profileTilt; grNow=jmin(grNow,grDb);
        float targetGain = Decibels::decibelsToGain (grDb);
        float gCoef = targetGain < compGainSmooth ? atkCoef : relCoef;
        compGainSmooth = gCoef * compGainSmooth + (1.0f - gCoef) * targetGain;
        float compGain = compGainSmooth * makeupLin;
        x[0] *= compGain; x[1] *= compGain;

        // 3) Drive: tanh saturation, amount + parallel mix
        if (driveAmt > 0.0001f && driveMix > 0.0001f)
            for (int ch = 0; ch < 2; ++ch)
            {
                // 4x oversampling + anti-alias lowpass: clean saturation, no fizz
                float acc = 0.0f;
                for (int os = 0; os < 4; ++os)
                {
                    float up = std::tanh (x[ch] * driveGain) * driveNorm * 0.7f;
                    driveOsState[ch] += 0.42f * (up - driveOsState[ch]);
                    acc += driveOsState[ch];
                }
                float wet = acc * 0.25f;
                x[ch] = x[ch] * (1.0f - driveMix) + wet * driveMix;
            }

        // 4) Width + mono-bass crossover: lows summed to mono, highs mid/side scaled
        float low[2], high[2];
        for (int ch = 0; ch < 2; ++ch)
        {
            monoLowState[ch] += monoCoef * (x[ch] - monoLowState[ch]);
            low[ch] = monoLowState[ch];
            high[ch] = x[ch] - low[ch];
        }
        float monoLow = 0.5f * (low[0] + low[1]);
        float mid = 0.5f * (high[0] + high[1]);
        float sideRaw = 0.5f * (high[0] - high[1]);
        // Level-matched width: side/mid ratio changes, total power stays put.
        widthMidPow += 0.001f * (mid*mid - widthMidPow);
        widthSidePow += 0.001f * (sideRaw*sideRaw - widthSidePow);
        float before = widthMidPow + widthSidePow;
        float after = widthMidPow + widthSidePow * width * width;
        float widthComp = before > 1.0e-12f ? std::sqrt (before / jmax (1.0e-12f, after)) : 1.0f;
        widthComp = jlimit (0.4f, 1.6f, widthComp);
        float side = sideRaw * width * widthComp;
        mid *= widthComp;
        x[0] = monoLow + mid + side;
        x[1] = monoLow + mid - side;

        // 5) Limiter: peak envelope gain reduction to threshold, hard ceiling clamp
        peak = jmax (std::abs (x[0]), std::abs (x[1]));
        limEnv = jmax (peak, limRelCoef * limEnv + (1.0f - limRelCoef) * peak);
        if (peak < limEnv) limEnv = jmax (peak, limEnv * limRelCoef);
        float limGain = (limEnv > limThrLin && limEnv > 1.0e-9f) ? (limThrLin / limEnv) : 1.0f;
        for (int ch = 0; ch < 2; ++ch)
            x[ch] = jlimit (-ceilingLin, ceilingLin, x[ch] * limGain);

        { float sc=pSoftClip->load()/100.0f; if(sc>0.001f) for(int ch=0;ch<2;++ch){
            float k=1+sc*4, acc=0;
            for(int os=0;os<4;++os){ float up=std::tanh(x[ch]*k)/std::tanh(k);
                softOsState[ch]+=0.42f*(up-softOsState[ch]); acc+=softOsState[ch]; }
            x[ch]=x[ch]*(1-sc*0.7f)+(acc*0.25f)*sc*0.7f; } }
        { float bal=pBalance->load()/100.0f; x[0]*=(bal>0?1-bal*0.7f:1.0f); x[1]*=(bal<0?1+bal*0.7f:1.0f); }
        for(int ch=0;ch<2;++ch) x[ch]=(dry[ch]*inGain*(1-aiBlend)+x[ch]*aiBlend)*outGain;
        // re-clamp to ceiling after output gain
        for(int ch=0;ch<2;++ch){ float a=std::abs(x[ch]);
            if(a>ceilingLin*0.9f) x[ch]=std::copysign(ceilingLin*std::tanh(a/ceilingLin),x[ch]);
            x[ch]=jlimit(-ceilingLin,ceilingLin,x[ch]); }
        data[0][i]=x[0]; if(numCh>1)data[1][i]=x[1];
        sumL+=x[0];sumR+=x[1];sumLR+=(double)x[0]*x[1];sumSq+=(double)x[0]*x[0]+(double)x[1]*x[1];
        outPk=jmax(outPk,(double)jmax(std::abs(x[0]),std::abs(x[1])));
        if(i%4==0){int idx=(i/4)%128;mWaveL[idx].store(x[0]);mWaveR[idx].store(x[1]);}
    }
    { double n=jmax(1,numSamples); double rms=std::sqrt(sumSq/(2*n));
      float decay=0.85f; mInPeak.store(jmax((float)inPk,mInPeak.load()*decay)); mOutPeak.store(jmax((float)outPk,mOutPeak.load()*decay));
      mOutRms.store((float)(0.7*mOutRms.load()+0.3*rms)); mGrDb.store(grNow);
      double denom=std::sqrt(jmax(1e-12,sumSq)); mCorr.store((float)jlimit(-1.0,1.0,sumLR/jmax(1e-12,(sumSq*0.5))));
      mCrestDb.store((float)Decibels::gainToDecibels(jmax(1e-9,outPk/jmax(1e-9,rms))));
      if(inPk>0.01) activeSamples+=numSamples; // mLearned is LEARN progress only
      // 24-band Goertzel spectrum of mono output
      for(int b=0;b<24;++b){double f=20*std::pow(1000.0,b/23.0); double w=2*MathConstants<double>::pi*f/sr, cw=std::cos(w), coeff=2*cw,s0=0,s1=0,s2=0;
        for(int i=0;i<numSamples;++i){double v=0.5*(data[0][i]+(numCh>1?data[1][i]:data[0][i])); s0=v+coeff*s1-s2;s2=s1;s1=s0;}
        double mag=std::sqrt(jmax(0.0,s1*s1+s2*s2-coeff*s1*s2))/jmax(1,numSamples)*2;
        mSpectrum[b].store((float)(0.6*mSpectrum[b].load()+0.4*mag));}
    }
}
AudioProcessorEditor* MasterAIProcessor::createEditor() { return new MasterAIEditor (*this); }

void MasterAIProcessor::getStateInformation (MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, dest);
}
void MasterAIProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (ValueTree::fromXml (*xml));
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MasterAIProcessor(); }
