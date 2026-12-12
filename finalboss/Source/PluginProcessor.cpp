#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

static constexpr double kPi = 3.14159265358979323846;
static float dbToLin (float db) { return std::pow (10.0f, db / 20.0f); }
static float linToDb (float x) { return 20.0f * std::log10 (juce::jmax (x, 1.0e-9f)); }

void FinalBossProcessor::Biquad::setLowpass (double s, double f, double q)
{
    double w=2*kPi*f/s, a=std::sin(w)/(2*q), c=std::cos(w), a0=1+a;
    b0=(float)((1-c)/2/a0); b1=(float)((1-c)/a0); b2=b0; a1=(float)(-2*c/a0); a2=(float)((1-a)/a0);
}
void FinalBossProcessor::Biquad::setHighpass (double s, double f, double q)
{
    double w=2*kPi*f/s, a=std::sin(w)/(2*q), c=std::cos(w), a0=1+a;
    b0=(float)((1+c)/2/a0); b1=(float)(-(1+c)/a0); b2=b0; a1=(float)(-2*c/a0); a2=(float)((1-a)/a0);
}
void FinalBossProcessor::Biquad::setBandpass (double s, double f, double q)
{
    double w=2*kPi*f/s, a=std::sin(w)/(2*q), c=std::cos(w), a0=1+a;
    b0=(float)(a/a0); b1=0; b2=-b0; a1=(float)(-2*c/a0); a2=(float)((1-a)/a0);
}
void FinalBossProcessor::Biquad::setLowShelf (double s, double f, double gainDb)
{
    double A=std::pow(10.0,gainDb/40.0), w=2*kPi*f/s, c=std::cos(w), sn=std::sin(w);
    double alpha=sn/2*std::sqrt(2.0), sq=2*std::sqrt(A)*alpha;
    double a0=(A+1)+(A-1)*c+sq;
    b0=(float)(A*((A+1)-(A-1)*c+sq)/a0); b1=(float)(2*A*((A-1)-(A+1)*c)/a0);
    b2=(float)(A*((A+1)-(A-1)*c-sq)/a0); a1=(float)(-2*((A-1)+(A+1)*c)/a0);
    a2=(float)(((A+1)+(A-1)*c-sq)/a0);
}
void FinalBossProcessor::Biquad::setHighShelf (double s, double f, double gainDb)
{
    double A=std::pow(10.0,gainDb/40.0), w=2*kPi*f/s, c=std::cos(w), sn=std::sin(w);
    double alpha=sn/2*std::sqrt(2.0), sq=2*std::sqrt(A)*alpha;
    double a0=(A+1)-(A-1)*c+sq;
    b0=(float)(A*((A+1)+(A-1)*c+sq)/a0); b1=(float)(-2*A*((A-1)+(A+1)*c)/a0);
    b2=(float)(A*((A+1)+(A-1)*c-sq)/a0); a1=(float)(2*((A-1)-(A+1)*c)/a0);
    a2=(float)(((A+1)-(A-1)*c-sq)/a0);
}

juce::AudioProcessorValueTreeState::ParameterLayout FinalBossProcessor::createLayout()
{
    using P = juce::AudioParameterFloat;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> ps;
    auto knob = [&] (const char* id, const char* name, float def) {
        ps.push_back (std::make_unique<P> (juce::ParameterID { id, 1 }, name,
            juce::NormalisableRange<float> (0.0f, 10.0f, 0.01f), def));
    };
    knob ("pocket", "POCKET", 6.2f);
    knob ("punch",  "PUNCH",  6.8f);
    knob ("weight", "WEIGHT", 7.1f);
    knob ("color",  "COLOR",  4.5f);
    knob ("push",   "PUSH",   5.4f);
    ps.push_back (std::make_unique<P> (juce::ParameterID { "ceiling", 1 }, "CEILING",
        juce::NormalisableRange<float> (-2.0f, 0.0f, 0.01f), -1.0f));
    ps.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "loudmatch", 1 }, "LOUDNESS MATCH", false));
    ps.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "monitor", 1 }, "MONITOR",
        juce::StringArray { "MAIN", "MONO", "PHONE", "CAR", "DELTA" }, 0));
    ps.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "stempass", 1 }, "STEM PASS",
        juce::StringArray { "MAIN", "SHOW", "INST" }, 0));
    ps.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "delivery", 1 }, "DELIVERY",
        juce::StringArray { "STREAM", "CLUB" }, 0));
    return { ps.begin(), ps.end() };
}

FinalBossProcessor::FinalBossProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "FINALBOSS", createLayout())
{
    pPocket = apvts.getRawParameterValue ("pocket");
    pPunch = apvts.getRawParameterValue ("punch");
    pWeight = apvts.getRawParameterValue ("weight");
    pColor = apvts.getRawParameterValue ("color");
    pPush = apvts.getRawParameterValue ("push");
    pCeiling = apvts.getRawParameterValue ("ceiling");
    pLoudMatch = apvts.getRawParameterValue ("loudmatch");
    pMonitor = apvts.getRawParameterValue ("monitor");
    pDelivery = apvts.getRawParameterValue ("delivery");
    pStemPass = apvts.getRawParameterValue ("stempass");
}

bool FinalBossProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return (in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono())
        && in == out;
}

void FinalBossProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    for (int ch = 0; ch < 2; ++ch)
    {
        midBand[ch].reset();  midBand[ch].setBandpass (sr, 1200.0, 0.7);
        subBand[ch].reset();  subBand[ch].setLowpass (sr, 110.0, 0.707);
        weightShelf[ch].reset(); weightShelf[ch].setLowShelf (sr, 100.0, 0.0);
        phoneHp[ch].reset();  phoneHp[ch].setHighpass (sr, 300.0, 0.707);
        phoneLp[ch].reset();  phoneLp[ch].setLowpass (sr, 3400.0, 0.707);
        carShelf[ch].reset(); carShelf[ch].setLowShelf (sr, 120.0, 5.0);
        stemMid[ch].reset(); stemMid[ch].setBandpass (sr, 1200.0, 0.7);
    }
    analysisSub.reset();  analysisSub.setLowpass (sr, 110.0, 0.707);
    analysisMid.reset();  analysisMid.setBandpass (sr, 1200.0, 0.7);
    analysisHigh.reset(); analysisHigh.setHighpass (sr, 6000.0, 0.707);
    subEnv = midEnv = highEnv = fastEnv = slowEnv = limitEnv = 0;
    pocketDuckSm = subDuckSm = 0; punchGainSm = 1; loudMatchGain = 1;
    inRmsSm = outRmsSm = 0; outPowSm = outPowSmR = 0; lastWeightDb = 999.0f;
    // 150 ms glide on every knob (LEARN + manual): no snaps, no zipper.
    for (auto* s : { &smPocket, &smPunch, &smWeight, &smColor, &smPush, &smCeiling })
        s->reset (sr, 0.150);
    smPocket.setCurrentAndTargetValue (pPocket->load());
    smPunch.setCurrentAndTargetValue (pPunch->load());
    smWeight.setCurrentAndTargetValue (pWeight->load());
    smColor.setCurrentAndTargetValue (pColor->load());
    smPush.setCurrentAndTargetValue (pPush->load());
    smCeiling.setCurrentAndTargetValue (pCeiling->load());
    setLatencySamples (0);
}

void FinalBossProcessor::startLearn()
{
    learnSumSq = 0; learnSub = 0; learnMid = 0; learnHigh = 0;
    learnPeak = 0; learnFrames = 0;
    learnActive = 0; learnSubActive = 0; learnMidActive = 0; learnHighActive = 0;
    learnConfidence = -1.0f;
    learnPhase = (int) LearnPhase::Listening;
}

FinalBossProcessor::LearnResult FinalBossProcessor::finishLearn()
{
    LearnResult r { false, 6.2f,6.8f,7.1f,4.5f,5.4f,-1, -70,0,0,0,0, 0 };
    auto frames = learnFrames.load();
    if (frames < (long long) (sr * 0.5) || learnPeak.load() < 0.001f)
    {
        learnConfidence = 0.0f;
        learnPhase = (int) LearnPhase::NoSignal;
        return r;
    }
    double rms = std::sqrt (learnSumSq.load() / (double) frames);
    r.rmsDb = linToDb ((float) rms);
    r.crestDb = linToDb (learnPeak.load()) - r.rmsDb;
    double tot = learnSub.load() + learnMid.load() + learnHigh.load() + 1e-12;
    r.subPct = (float) (100.0 * learnSub.load() / tot);
    r.midPct = (float) (100.0 * learnMid.load() / tot);
    r.highPct = (float) (100.0 * learnHigh.load() / tot);
    // Solve: aim programme RMS near -14, capped moves (never stack/mash).
    float needDb = juce::jlimit (-6.0f, 6.0f, -14.0f - r.rmsDb);
    r.push   = juce::jlimit (0.0f, 10.0f, 5.0f + needDb / 1.6f);
    r.pocket = juce::jlimit (2.0f, 8.0f, 3.0f + r.midPct / 12.0f);
    r.weight = juce::jlimit (2.0f, 8.0f, 7.5f - r.subPct / 10.0f);
    r.punch  = juce::jlimit (3.0f, 8.0f, 8.0f - r.crestDb / 4.0f);
    r.color  = juce::jlimit (3.0f, 7.0f, 4.0f + r.highPct / 15.0f);
    r.ceiling = (pDelivery->load() > 0.5f) ? -0.3f : -1.0f;
    // Real confidence from captured frames only: duration captured (4 s
    // target), share of frames with signal, band coverage (sub/mid/air
    // each present in >5% of frames). Never a painted number.
    {
        double dur = (double) frames / sr;
        double activeRatio = (double) learnActive.load() / (double) frames;
        int bands = 0;
        if ((double) learnSubActive.load()  / (double) frames > 0.05) ++bands;
        if ((double) learnMidActive.load()  / (double) frames > 0.05) ++bands;
        if ((double) learnHighActive.load() / (double) frames > 0.05) ++bands;
        r.confidence = (float) juce::jlimit (0.0, 100.0,
            100.0 * (0.40 * juce::jmin (1.0, dur / 4.0)
                   + 0.30 * juce::jlimit (0.0, 1.0, activeRatio)
                   + 0.30 * (bands / 3.0)));
        learnConfidence = r.confidence;
    }
    r.ok = true;
    learnPhase = (int) LearnPhase::Ready;
    return r;
}

void FinalBossProcessor::toggleAB()
{
    const char* ids[6] = { "pocket","punch","weight","color","push","ceiling" };
    std::array<float,6> cur;
    for (int i = 0; i < 6; ++i) cur[(size_t)i] = apvts.getRawParameterValue (ids[i])->load();
    if (! onB) { snapA = cur; if (! snapBValid) { snapB = cur; snapBValid = true; } }
    else snapB = cur;
    onB = ! onB;
    auto& target = onB ? snapB : snapA;
    for (int i = 0; i < 6; ++i)
        if (auto* p = apvts.getParameter (ids[i]))
            p->setValueNotifyingHost (p->convertTo0to1 (target[(size_t)i]));
}

void FinalBossProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int nch = juce::jmin (2, buffer.getNumChannels());
    if (n == 0 || nch == 0) return;
    float* L = buffer.getWritePointer (0);
    float* R = nch > 1 ? buffer.getWritePointer (1) : L;

    smPocket.setTargetValue (pPocket->load());
    smPunch.setTargetValue (pPunch->load());
    smWeight.setTargetValue (pWeight->load());
    smColor.setTargetValue (pColor->load());
    smPush.setTargetValue (pPush->load());
    smCeiling.setTargetValue (pCeiling->load());
    const int monitor = (int) pMonitor->load();
    const bool loudMatch = pLoudMatch->load() > 0.5f;
    const bool learning = learnPhase.load() == (int) LearnPhase::Listening;
    const int stemPass = (int) pStemPass->load();

    const float envAtk = 1.0f - std::exp (-1.0f / (0.005f * (float) sr));
    const float envRel = 1.0f - std::exp (-1.0f / (0.150f * (float) sr));
    const float limRel = std::exp (-1.0f / (0.100f * (float) sr));

    double inSq = 0, outSq = 0;
    float blockPeak = 0, blockGr = 0;
    double lSq=0, lSub=0, lMid=0, lHigh=0; float lPeak=0;
    long long lActive=0, lSubA=0, lMidA=0, lHighA=0;
    double outSqL=0, outSqR=0; float blockPeakL=0, blockPeakR=0;

    for (int i = 0; i < n; ++i)
    {
        const float pocket = smPocket.getNextValue();
        const float punch  = smPunch.getNextValue();
        const float weight = smWeight.getNextValue();
        const float color  = smColor.getNextValue();
        const float push   = smPush.getNextValue();
        const float ceilingDb = smCeiling.getNextValue();

        float dryL = L[i], dryR = R[i];
        float mono = 0.5f * (dryL + dryR);
        inSq += (double) mono * mono;

        // Analysis (measured from the mix itself)
        float aSub = analysisSub.process (mono);
        float aMid = analysisMid.process (mono);
        float aHigh = analysisHigh.process (mono);
        auto follow = [&] (float& env, float x) {
            float a = std::abs (x);
            env += (a > env ? envAtk : envRel) * (a - env);
        };
        follow (subEnv, aSub); follow (midEnv, aMid); follow (highEnv, aHigh);
        follow (fastEnv, mono);
        slowEnv += (1.0f - std::exp (-1.0f / (0.300f * (float) sr))) * (std::abs (mono) - slowEnv);

        if (learning)
        {
            lSq += (double) mono * mono;
            lSub += (double) aSub * aSub; lMid += (double) aMid * aMid; lHigh += (double) aHigh * aHigh;
            lPeak = juce::jmax (lPeak, std::abs (mono));
            if (std::abs (mono)  > 0.005f) ++lActive;
            if (std::abs (aSub)  > 0.005f) ++lSubA;
            if (std::abs (aMid)  > 0.005f) ++lMidA;
            if (std::abs (aHigh) > 0.005f) ++lHighA;
        }

        // Pocket duck: vocal-band presence ducks the mid band (max ~6 dB)
        float midDb = linToDb (midEnv);
        float pocketTarget = (pocket / 10.0f) * 6.0f *
            juce::jlimit (0.0f, 1.0f, (midDb + 30.0f) / 20.0f);
        pocketDuckSm += 0.002f * (pocketTarget - pocketDuckSm);
        // Sub duck: hot sub gets controlled, amount follows WEIGHT (max ~5 dB)
        float subDb = linToDb (subEnv);
        float subTarget = (weight / 10.0f) * 5.0f *
            juce::jlimit (0.0f, 1.0f, (subDb + 26.0f) / 16.0f);
        subDuckSm += 0.002f * (subTarget - subDuckSm);

        // Weight shelf (coeffs only on change)
        float weightDb = (weight - 5.0f) * 0.9f;
        if (std::abs (weightDb - lastWeightDb) > 0.05f)
        {
            lastWeightDb = weightDb;
            for (int ch = 0; ch < 2; ++ch)
            {
                auto st = weightShelf[ch];
                weightShelf[ch].setLowShelf (sr, 100.0, weightDb);
                weightShelf[ch].x1=st.x1; weightShelf[ch].x2=st.x2;
                weightShelf[ch].y1=st.y1; weightShelf[ch].y2=st.y2;
            }
        }

        // Punch: transient emphasis/softening around neutral 5
        float transient = slowEnv > 1e-6f ? juce::jlimit (0.0f, 2.0f, fastEnv / slowEnv - 1.0f) : 0.0f;
        float punchTarget = juce::jlimit (0.85f, 1.30f,
            1.0f + ((punch - 5.0f) / 5.0f) * (transient - 0.45f) * 0.30f);
        punchGainSm += 0.01f * (punchTarget - punchGainSm);

        const float pocketFactor = 1.0f - dbToLin (-pocketDuckSm);
        const float subFactor = 1.0f - dbToLin (-subDuckSm);
        const float colorK = 1.0f + (color / 10.0f) * 1.8f;
        const float colorComp = 0.82f / std::tanh (colorK * 0.8f) * std::tanh (0.8f);
        const float pushGain = dbToLin ((push - 5.0f) * 1.6f - 0.85f); // factory makeup: opens level-matched
        const float ceilLin = dbToLin (ceilingDb);

        float inCh[2] = { dryL, dryR };
        float outCh[2];
        for (int ch = 0; ch < 2; ++ch)
        {
            float x = inCh[ch];
            x -= midBand[ch].process (x) * pocketFactor;
            x -= subBand[ch].process (x) * subFactor;
            x = weightShelf[ch].process (x);
            x *= punchGainSm;
            if (color > 0.05f) x = std::tanh (colorK * x) * colorComp;
            // STEM PASS: band-derived monitor passes (not separated stems).
            // SHOW lifts vocal-band presence, INST ducks it.
            if (stemPass == 1)      x += stemMid[ch].process (x) * 0.5f;
            else if (stemPass == 2) x -= stemMid[ch].process (x) * 0.7f;
            x *= pushGain;
            outCh[ch] = x;
        }

        // Loudness match: slow compensation toward input RMS
        float yL = outCh[0] * (loudMatch ? loudMatchGain : 1.0f);
        float yR = outCh[1] * (loudMatch ? loudMatchGain : 1.0f);

        // Limiter: peak envelope + hard clamp at ceiling
        float pk = juce::jmax (std::abs (yL), std::abs (yR));
        limitEnv = juce::jmax (pk, limitEnv * limRel);
        float limGain = limitEnv > ceilLin ? ceilLin / limitEnv : 1.0f;
        yL = juce::jlimit (-ceilLin, ceilLin, yL * limGain);
        yR = juce::jlimit (-ceilLin, ceilLin, yR * limGain);
        blockGr = juce::jmin (blockGr, linToDb (limGain));

        // Monitor (truthful, default MAIN = untouched processed signal)
        float mL = yL, mR = yR;
        if (monitor == 1) { mL = mR = 0.5f * (yL + yR); }
        else if (monitor == 2) { float m = 0.5f*(yL+yR); m = phoneLp[0].process (phoneHp[0].process (m)); mL = mR = m; }
        else if (monitor == 3) { mL = carShelf[0].process (yL); mR = carShelf[1].process (yR);
                                 mL = mR = 0.5f*(mL+mR)*0.9f + 0.1f*mL; }
        else if (monitor == 4) { mL = yL - dryL; mR = yR - dryR; }

        L[i] = mL; if (nch > 1) R[i] = mR;
        float outMono = 0.5f * (yL + yR);
        outSq += (double) outMono * outMono;
        outSqL += (double) yL * yL; outSqR += (double) yR * yR;
        blockPeakL = juce::jmax (blockPeakL, std::abs (yL));
        blockPeakR = juce::jmax (blockPeakR, std::abs (yR));
        blockPeak = juce::jmax (blockPeak, juce::jmax (std::abs (yL), std::abs (yR)));

        int w = scopeWrite.load (std::memory_order_relaxed);
        scopeRing[(size_t) w] = mono;
        scopeWrite.store ((w + 1) & (fftSize - 1), std::memory_order_relaxed);
    }

    if (learning)
    {
        learnSumSq = learnSumSq.load() + lSq;
        learnSub = learnSub.load() + lSub;
        learnMid = learnMid.load() + lMid;
        learnHigh = learnHigh.load() + lHigh;
        learnPeak = juce::jmax (learnPeak.load(), lPeak);
        learnFrames = learnFrames.load() + n;
        learnActive = learnActive.load() + lActive;
        learnSubActive = learnSubActive.load() + lSubA;
        learnMidActive = learnMidActive.load() + lMidA;
        learnHighActive = learnHighActive.load() + lHighA;
    }

    double inRms = std::sqrt (inSq / n), outRms = std::sqrt (outSq / n);
    inRmsSm += 0.05 * (inRms - inRmsSm);
    outRmsSm += 0.05 * (outRms - outRmsSm);
    if (loudMatch && outRmsSm > 1e-5 && inRmsSm > 1e-5)
    {
        float target = juce::jlimit (0.25f, 4.0f, (float) (inRmsSm / outRmsSm) * loudMatchGain);
        loudMatchGain += 0.02f * (target - loudMatchGain);
    }
    else if (! loudMatch) loudMatchGain += 0.02f * (1.0f - loudMatchGain);

    meterGrDb = blockGr;
    meterPeakDb = linToDb (blockPeakL);
    meterPeakDbR = linToDb (blockPeakR);
    // momentary loudness: ~400 ms power window, RMS approx (not BS.1770)
    double alpha = juce::jlimit (0.001, 1.0, n / (sr * 0.400));
    outPowSm  += alpha * ((outSq  / n) - outPowSm);
    outPowSmR += alpha * ((outSqR / n) - outPowSmR);
    meterLufs  = outPowSm  > 1e-14 ? linToDb ((float) std::sqrt (outPowSm))  - 0.691f : -70.0f;
    meterLufsR = outPowSmR > 1e-14 ? linToDb ((float) std::sqrt (outPowSmR)) - 0.691f : -70.0f;
    meterPocketDb = pocketDuckSm;
    meterSubDb = subDuckSm;
    double eSub=(double)subEnv*subEnv, eMid=(double)midEnv*midEnv, eHigh=(double)highEnv*highEnv;
    double eTot = eSub + eMid + eHigh + 1e-12;
    balSub = (float) (100.0 * eSub / eTot);
    balMid = (float) (100.0 * eMid / eTot);
    balHigh = (float) (100.0 * eHigh / eTot);
}

juce::AudioProcessorEditor* FinalBossProcessor::createEditor()
{
    return new FinalBossEditor (*this);
}

void FinalBossProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("onB", onB, nullptr);
    for (int i = 0; i < 6; ++i)
    {
        state.setProperty ("snapA" + juce::String (i), snapA[(size_t)i], nullptr);
        state.setProperty ("snapB" + juce::String (i), snapB[(size_t)i], nullptr);
    }
    state.setProperty ("snapBValid", snapBValid, nullptr);
    state.setProperty ("learnPhase", learnPhase.load(), nullptr);
    state.setProperty ("learnConfidence", learnConfidence.load(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void FinalBossProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        if (state.isValid())
        {
            apvts.replaceState (state);
            onB = (bool) state.getProperty ("onB", false);
            for (int i = 0; i < 6; ++i)
            {
                snapA[(size_t)i] = (float) state.getProperty ("snapA" + juce::String (i), snapA[(size_t)i]);
                snapB[(size_t)i] = (float) state.getProperty ("snapB" + juce::String (i), snapB[(size_t)i]);
            }
            snapBValid = (bool) state.getProperty ("snapBValid", false);
            int lp = (int) state.getProperty ("learnPhase", 0);
            learnPhase = lp == (int) LearnPhase::Listening ? (int) LearnPhase::Idle : lp;
            learnConfidence = (float) state.getProperty ("learnConfidence", -1.0);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new FinalBossProcessor();
}
