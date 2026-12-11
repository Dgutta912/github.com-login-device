#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

GuttaHeatClipProcessor::GuttaHeatClipProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParams())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout GuttaHeatClipProcessor::createParams()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    // Factory state = the TRAP KING landing: the FINAL artwork draws
    // that button lit, so the plugin must open on it for real.
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("drive",   "DRIVE",   juce::NormalisableRange<float> (0.0f, 24.0f, 0.1f), 18.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("ceiling", "CEILING", juce::NormalisableRange<float> (-24.0f, 0.0f, 0.1f), -1.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("output",  "OUTPUT",  juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 2.0f));
    p.push_back (std::make_unique<juce::AudioParameterBool>  ("bypass",  "BYPASS",  false));
    p.push_back (std::make_unique<juce::AudioParameterInt>   ("preset",  "PRESET",  0, 4, 1));
    return { p.begin(), p.end() };
}

bool GuttaHeatClipProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == mainOut;
}

void GuttaHeatClipProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    oversampler.reset();
    oversampler.initProcessing (static_cast<size_t> (samplesPerBlock));

    // Smoothers run at the oversampled rate: processBlock advances them
    // once per oversampled sample.
    const double osRate = sampleRate * (double) oversampler.getOversamplingFactor();
    driveSmoothed.reset (osRate, 0.02);
    ceilingSmoothed.reset (osRate, 0.02);
    outputSmoothed.reset (osRate, 0.02);
    ceilingBaseSmoothed.reset (sampleRate, 0.02);

    driveSmoothed.setCurrentAndTargetValue   (juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("drive")->load()));
    ceilingSmoothed.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("ceiling")->load()));
    outputSmoothed.setCurrentAndTargetValue  (juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("output")->load()));
    ceilingBaseSmoothed.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("ceiling")->load()));

    // True-peak tamer: detector oversampler + ~1 ms lookahead.
    weldOversampler.reset();
    weldOversampler.initProcessing (static_cast<size_t> (samplesPerBlock));
    detScratch.setSize (2, samplesPerBlock);
    tamerLookahead = juce::jmax (8, (int) std::round (sampleRate * 0.001));
    tamerDelay = (int) std::round (weldOversampler.getLatencyInSamples()) + tamerLookahead;
    const int fifoCap = 4 * (samplesPerBlock + tamerDelay + 128);
    dlyL.reset (fifoCap); dlyR.reset (fifoCap); reqGain.reset (fifoCap);
    for (int k = 0; k < tamerDelay; ++k) { dlyL.push (0.0f); dlyR.push (0.0f); reqGain.push (1.0f); }
    tamerGain = 1.0f;

    // Mascot meter starts cold: IDLE, no activity.
    meterBend = 0.0f;
    meterEnv = 0.0f;
    meterState = 0;
    meterSilenceSecs = 0.0;
    clipActivity.store (0.0f);
    mascotState.store (0);

    setLatencySamples ((int) std::ceil (oversampler.getLatencyInSamples()) + tamerDelay);
}

//==============================================================================
// The pasted design's shaper, verbatim.
float GuttaHeatClipProcessor::shapeSample (float x, float driveLin, float ceilingLin, float knee)
{
    const float c = juce::jmax (0.001f, ceilingLin);
    const float driven = (x * driveLin) / c;
    const float absD = std::abs (driven);

    float shaped = 0.0f;
    if (absD <= 1.0f - knee)
    {
        shaped = driven;
    }
    else
    {
        const float excess = (absD - (1.0f - knee)) / juce::jmax (0.001f, knee);
        const float soft = (1.0f - knee) + knee * std::tanh (excess);
        shaped = std::copysign (juce::jmin (1.0f, soft), driven);
    }
    return shaped * c;
}

float GuttaHeatClipProcessor::transferSample (float x, float driveLin, float ceilingLin,
                                              float outputLin, float knee)
{
    const float safeC  = safetyCeilingLin (ceilingLin);
    const float weldC  = weldCeilingLin (ceilingLin);
    const float finalC = finalCeilingLin (ceilingLin);

    float y = shapeSample (x, driveLin, ceilingLin, knee);
    y *= outputLin;
    y = shapeSample (y, 1.0f, safeC, safetyKnee);
    y = juce::jlimit (-safeC, safeC, y);
    // Baseband sample weld (same stage processBlock runs after
    // decimation; identical at DC / steady state).
    y = shapeSample (y, 1.0f, weldC, weldKnee);
    y = juce::jlimit (-weldC, weldC, y);
    // True-peak tamer at steady state is a plain clamp at finalC: its
    // gain settles to min (1, finalC / |y|) for a constant signal.
    return juce::jlimit (-finalC, finalC, y);
}

//==============================================================================
// Mascot meter. blockActivity is this block's worst normalised bend,
// already mapped through bend/(bend+k): quiet bends read near 0, hard
// clipping saturates toward 1. The envelope attacks in ~10 ms and
// releases in ~250 ms (Twin Clip meter law: no wild jumping). The
// state bands carry 0.05 of downward hysteresis so the cassette
// doesn't flicker between neighbours, and 0.35 s of true silence
// (input under -80 dBFS) drops it to IDLE.
void GuttaHeatClipProcessor::updateMeter (float blockActivity, float inputPeak, int numSamples)
{
    const double sr = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    const double dt = (double) numSamples / sr;

    const float atk = (float) juce::jmin (1.0, dt / 0.010);
    const float rel = (float) juce::jmin (1.0, dt / 0.250);
    meterEnv += (blockActivity - meterEnv) * (blockActivity > meterEnv ? atk : rel);

    if (inputPeak < 1.0e-4f)
        meterSilenceSecs += dt;
    else
        meterSilenceSecs = 0.0;

    // Band edges for states 1..7 (CLEAN..SLAMMED) on the envelope.
    static constexpr float edge[7] = { 0.06f, 0.20f, 0.40f, 0.56f, 0.70f, 0.85f, 2.0f };
    auto bandOf = [] (float a)
    {
        int b = 1;
        while (b < 7 && a >= edge[b - 1])
            ++b;
        return b;
    };

    if (meterSilenceSecs > 0.35)
    {
        meterState = 0; // IDLE
    }
    else
    {
        const int want = bandOf (meterEnv);
        if (meterState == 0 || want > meterState)
            meterState = want;                       // rises at once
        else if (want < meterState && meterEnv < edge[meterState - 2] - 0.05f)
            meterState = want;                       // falls only past the hysteresis
    }

    clipActivity.store (meterEnv);
    mascotState.store (meterState);
}

//==============================================================================
void GuttaHeatClipProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // Input peak for the mascot's IDLE detection (both paths).
    float inputPeak = 0.0f;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        inputPeak = juce::jmax (inputPeak, buffer.getMagnitude (ch, 0, buffer.getNumSamples()));

    // Bypass is a true bypass: the buffer leaves exactly as it arrived.
    // The mascot still watches: no bend is happening, so the activity
    // decays and the state falls back toward CLEAN / IDLE on its own.
    if (apvts.getRawParameterValue ("bypass")->load() > 0.5f)
    {
        updateMeter (0.0f, inputPeak, buffer.getNumSamples());
        return;
    }

    meterBend = 0.0f;

    const float driveDb   = apvts.getRawParameterValue ("drive")->load();
    const float ceilingDb = apvts.getRawParameterValue ("ceiling")->load();
    const float outputDb  = apvts.getRawParameterValue ("output")->load();

    driveSmoothed.setTargetValue   (juce::Decibels::decibelsToGain (driveDb));
    ceilingSmoothed.setTargetValue (juce::Decibels::decibelsToGain (ceilingDb));
    outputSmoothed.setTargetValue  (juce::Decibels::decibelsToGain (outputDb));

    const float knee = kneeForDrive (driveDb);

    juce::dsp::AudioBlock<float> block (buffer);
    auto osBlock = oversampler.processSamplesUp (block);

    const auto numCh = osBlock.getNumChannels();
    const auto numSamples = osBlock.getNumSamples();

    for (size_t i = 0; i < numSamples; ++i)
    {
        const float d = driveSmoothed.getNextValue();
        const float c = ceilingSmoothed.getNextValue();
        const float o = outputSmoothed.getNextValue();
        const float safeC = safetyCeilingLin (c);

        for (size_t ch = 0; ch < numCh; ++ch)
        {
            auto* data = osBlock.getChannelPointer (ch);
            // Mascot bend: how much the shapers actually bent this
            // sample, in ceiling-normalised units (0 = passed clean).
            const float pre1 = (data[i] * d) / c;
            float y = shapeSample (data[i], d, c, knee);
            const float bend1 = std::abs (pre1) - std::abs (y / c);
            const float pre2 = (y * o) / safeC;
            y *= o;
            y = shapeSample (y, 1.0f, safeC, safetyKnee);
            const float bend2 = std::abs (pre2) - std::abs (y / safeC);
            meterBend = juce::jmax (meterBend, juce::jmax (bend1, bend2));
            data[i] = juce::jlimit (-safeC, safeC, y);
        }
    }

    oversampler.processSamplesDown (block);

    // SAMPLE WELD (baseband): decimation ringing can bounce a bounded
    // oversampled signal back over the line on sharp programme, so the
    // decimated signal passes the soft shaper at the ceiling (weld
    // margin under) + a hard clamp. After this, no SAMPLE can pass.
    ceilingBaseSmoothed.setTargetValue (juce::Decibels::decibelsToGain (ceilingDb));
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float weldC = weldCeilingLin (ceilingBaseSmoothed.getNextValue());
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            auto* data = buffer.getWritePointer (ch);
            const float pre = data[i] / weldC;
            const float y = shapeSample (data[i], 1.0f, weldC, weldKnee);
            meterBend = juce::jmax (meterBend, std::abs (pre) - std::abs (y / weldC));
            data[i] = juce::jlimit (-weldC, weldC, y);
        }
    }

    // TRUE-PEAK TAMER (lookahead gain): a per-sample clamp cannot see
    // between samples, and reshaping samples manufactures the very
    // near-Nyquist hash that overshoots there. So the tamer only ever
    // turns the VOLUME down, smoothly. A 4x FIR oversampler (detector
    // only - the audio never leaves baseband) measures each interval's
    // true peak; the required gain is lookahead-min'd over ~1 ms and a
    // one-pole attack/release rides it. The audio is delayed by the
    // detector latency + lookahead, so the gain is already in place
    // when a peak lands. The gain and audio streams are FIFO'd in
    // lockstep, which absorbs the detector latency by construction.
    {
        const int numCh = buffer.getNumChannels();
        const int n = buffer.getNumSamples();
        tamerCeiling = finalCeilingLin (ceilingBaseSmoothed.getCurrentValue());

        const double sr = getSampleRate();
        const float coefA = (float) std::exp (-1.0 / juce::jmax (1.0, tamerLookahead / 4.0));
        const float coefR = (float) std::exp (-1.0 / (0.08 * sr));

        // Detector: oversample a copy of the welded block.
        for (int ch = 0; ch < 2; ++ch)
            detScratch.copyFrom (ch, 0, buffer, juce::jmin (ch, numCh - 1), 0, n);
        juce::dsp::AudioBlock<float> detBlock (detScratch);
        auto osBlock = weldOversampler.processSamplesUp (detBlock.getSubBlock (0, (size_t) n));
        const int osFactor = (int) oversampler.getOversamplingFactor();
        jassert ((int) osBlock.getNumSamples() == n * osFactor);

        for (int i = 0; i < n; ++i)
        {
            const float l = buffer.getSample (0, i);
            const float r = numCh > 1 ? buffer.getSample (1, i) : l;
            dlyL.push (l);
            dlyR.push (r);

            float rMin = 1.0f;
            for (int k = 0; k < osFactor; ++k)
            {
                const size_t idx = (size_t) (i * osFactor + k);
                float pk = 0.0f;
                for (size_t ch = 0; ch < osBlock.getNumChannels(); ++ch)
                    pk = juce::jmax (pk, std::abs (osBlock.getChannelPointer (ch)[idx]));
                if (pk > tamerCeiling)
                    rMin = juce::jmin (rMin, tamerCeiling / pk);
            }
            reqGain.push (rMin);
        }

        for (int i = 0; i < n; ++i)
        {
            float gTarget = 1.0f;
            const int win = juce::jmin (tamerLookahead + 2, reqGain.size());
            for (int j = 0; j < win; ++j)
                gTarget = juce::jmin (gTarget, reqGain.at (j));

            tamerGain = gTarget + (tamerGain - gTarget) * (gTarget < tamerGain ? coefA : coefR);

            buffer.setSample (0, i, dlyL.pop() * tamerGain);
            if (numCh > 1)
                buffer.setSample (1, i, dlyR.pop() * tamerGain);
            else
                dlyR.pop();
            reqGain.pop();
        }
    }

    // Mascot meter: this block's bend + the tamer's contribution.
    // The tamer only works when true peaks reach the final ceiling,
    // so its pull counts as heat too (weighted softer than raw bend).
    const float bendAct = meterBend / (meterBend + 1.2f);
    const float tamerDip = 1.0f - tamerGain;
    const float tamerAct = tamerDip / (tamerDip + 0.5f);
    updateMeter (juce::jmax (bendAct, tamerAct), inputPeak, buffer.getNumSamples());
}

void GuttaHeatClipProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void GuttaHeatClipProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* GuttaHeatClipProcessor::createEditor()
{
    return new GuttaHeatClipEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GuttaHeatClipProcessor();
}
