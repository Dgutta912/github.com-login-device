#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

using namespace juce;

static std::unique_ptr<AudioParameterFloat> pf (const char* id, const char* name,
    float lo, float hi, float def, float skew = 1.0f)
{
    NormalisableRange<float> r (lo, hi);
    if (skew != 1.0f) r.setSkewForCentre (def);
    return std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
        AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { return String (v, 1); }));
}

AudioProcessorValueTreeState::ParameterLayout MasterAIProcessor::createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (pf ("inputGain","Input Gain dB",-12,12,0));
    layout.add (pf ("outputGain","Output Gain dB",-12,12,0));
    layout.add (pf ("aiMatch","AI Match %",0,100,85));
    layout.add (pf ("intensity","Intensity %",0,100,68));
    layout.add (std::make_unique<AudioParameterChoice>(ParameterID{"profile",1},"Profile",StringArray{"Commercial Master","Modern Pop","Dynamic","Warm Tape"},0));
    layout.add (std::make_unique<AudioParameterChoice>(ParameterID{"preset",1},"Preset",StringArray{"AI MASTER - Modern Master","AI MASTER - Loud","AI MASTER - Warm","AI MASTER - Clean"},0));
    // EQ
    layout.add (pf ("lowCut",    "Low Cut Hz",        20.0f,   300.0f, 32.0f));
    layout.add (pf ("air",       "Air Shelf dB",       0.0f,     6.0f,  0.0f));
    layout.add (pf ("hiCut",     "Hi Cut Hz",       8000.0f, 20000.0f, 16200.0f));
    layout.add (pf ("bass","Bass dB",-12,12,1.2f));
    layout.add (pf ("mid","Mid dB",-12,12,-0.8f));
    // Compressor
    layout.add (pf ("threshold", "Comp Threshold dB",-40.0f,     0.0f, -16.2f));
    layout.add (pf ("ratio",     "Comp Ratio",         1.0f,    10.0f,   2.1f));
    layout.add (pf ("attack",    "Comp Attack ms",     1.0f,   100.0f,  25.0f));
    layout.add (pf ("release",   "Comp Release ms",   10.0f,   500.0f, 180.0f));
    layout.add (pf ("makeup",    "Comp Makeup dB",     0.0f,    12.0f,   0.0f));
    // Drive
    layout.add (pf ("driveAmt",  "Drive Amount %",     0.0f,   100.0f,  24.0f));
    layout.add (pf ("driveMix",  "Drive Mix %",        0.0f,   100.0f,  40.0f));
    // Width
    layout.add (pf ("width",     "Width",     0.0f,   88.0f, 44.0f));
    layout.add (pf ("monoXover", "Mono Crossover Hz", 20.0f,   300.0f, 128.0f));
    // Limiter
    layout.add (pf ("limThr",    "Limiter Threshold dB", -20.0f, 0.0f,  -4.2f));
    layout.add (pf ("ceiling",   "Limiter Ceiling dB",    -3.0f, 0.0f,  -1.0f));
    layout.add (pf ("limRelease","Limiter Release ms",    10.0f, 500.0f, 120.0f));
    layout.add (pf ("softClip","Soft Clip %",0,100,18));
    layout.add (pf ("balance","Mid/Side Balance",-100,100,0));
    layout.add (std::make_unique<AudioParameterBool>(ParameterID{"tubeTape",1},"Tube/Tape",false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));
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
        auto c = dsp::IIR::Coefficients<float>::makeHighShelf (sr, 12000.0f, 0.707f, Decibels::decibelsToGain (airDb));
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
void MasterAIProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int numCh = jmin (2, buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();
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

    updateFilters(pLowCut->load(),pAir->load(),pHiCut->load(),pBass->load(),pMid->load());
    const float inGain=Decibels::decibelsToGain(pInGain->load()), outGain=Decibels::decibelsToGain(pOutGain->load());
    const float aiBlend=pAiMatch->load()/100.0f, inten=pIntensity->load()/100.0f;
    const float profileTilt=(pProfile->load()==3?0.7f:1.0f)*(pPreset->load()==1?1.15f:pPreset->load()==3?0.8f:1.0f);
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
        float grDb=(overDb>0?-(overDb-overDb/ratio):0)*inten*profileTilt; grNow=jmin(grNow,grDb);
        float compGain = Decibels::decibelsToGain (grDb) * makeupLin;
        x[0] *= compGain; x[1] *= compGain;

        // 3) Drive: tanh saturation, amount + parallel mix
        if (driveAmt > 0.0001f && driveMix > 0.0001f)
            for (int ch = 0; ch < 2; ++ch)
            {
                float wet = std::tanh (x[ch] * driveGain) * driveNorm * 0.7f;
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
        float side = 0.5f * (high[0] - high[1]) * width;
        x[0] = monoLow + mid + side;
        x[1] = monoLow + mid - side;

        // 5) Limiter: peak envelope gain reduction to threshold, hard ceiling clamp
        peak = jmax (std::abs (x[0]), std::abs (x[1]));
        limEnv = jmax (peak, limRelCoef * limEnv + (1.0f - limRelCoef) * peak);
        if (peak < limEnv) limEnv = jmax (peak, limEnv * limRelCoef);
        float limGain = (limEnv > limThrLin && limEnv > 1.0e-9f) ? (limThrLin / limEnv) : 1.0f;
        for (int ch = 0; ch < 2; ++ch)
            x[ch] = jlimit (-ceilingLin, ceilingLin, x[ch] * limGain);

        { float sc=pSoftClip->load()/100.0f; if(sc>0.001f) for(int ch=0;ch<2;++ch){float k=1+sc*4; x[ch]=x[ch]*(1-sc*0.7f)+std::tanh(x[ch]*k)/std::tanh(k)*sc*0.7f;} }
        { float bal=pBalance->load()/100.0f; x[0]*=(bal>0?1-bal*0.7f:1.0f); x[1]*=(bal<0?1+bal*0.7f:1.0f); }
        for(int ch=0;ch<2;++ch) x[ch]=(dry[ch]*inGain*(1-aiBlend)+x[ch]*aiBlend)*outGain;
        // re-clamp to ceiling after output gain
        for(int ch=0;ch<2;++ch) x[ch]=jlimit(-ceilingLin,ceilingLin,x[ch]);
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
      if(inPk>0.01) activeSamples+=numSamples; mLearned.store((float)jmin(100.0,activeSamples/sr/20.0*100.0));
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
