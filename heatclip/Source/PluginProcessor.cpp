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
    // Factory = pepper OUT-OF-BOX spots (Gutta measured live):
    // DRIVE top 0.0 dB, WARMTH -4.0 dB near 3 o'clock (top of
    // the knob reads -11.1), OUT 3 o'clock 0.0 dB. IDs unchanged; ranges
    // remapped 2026-12-11 so old sessions' plain values clamp
    // into the new pepper scale (disclosed in REPORT 17).
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("drive",   "DRIVE",  juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("ceiling", "THRESHOLD", juce::NormalisableRange<float> (-24.0f, 0.0f, 0.1f), -1.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("output",  "OUT",    juce::NormalisableRange<float> (-12.0f, 6.0f, 0.1f, 0.513f), 0.0f));
    // WARMTH = pepper THRESHOLD -60..0 dB, skew taper so straight
    // up reads -11.1 and factory -4.0 sits near 3 o'clock.
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("warmth",  "WARMTH", juce::NormalisableRange<float> (-60.0f, 0.0f, 0.1f, 3.39f), -4.0f));
    p.push_back (std::make_unique<juce::AudioParameterBool>  ("bypass",  "BYPASS",  false));
    // PRESET stays in the layout ONLY so sessions saved by the
    // preset-row build restore without a parameter mismatch. It is
    // inert: no UI, no effect on the sound, never written.
    p.push_back (std::make_unique<juce::AudioParameterInt>   ("preset",  "PRESET",  0, 4, 0));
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
    if (! (sampleRate > 0.0)) sampleRate = 44100.0;
    samplesPerBlock = juce::jmax (1, samplesPerBlock);

    // v1.0.2 RESTART HOLE FIX: a same-rate re-prepare (host stop/start,
    // buffer-size change, bounce prep) must NOT reset the oversamplers
    // or zero-prime the tamer FIFO - that punched a 156-sample silence
    // hole into every restart (40/40 measured). Preserve every piece
    // of DSP state and continue the stream exactly where it left off.
    // Even if the host now announces a bigger block, do NOT grow the
    // buffers here: juce::dsp::Oversampling::initProcessing ends with
    // reset(), which clears the filter state and re-opens the hole
    // (measured 38 samples). processBlock already chunks oversize
    // blocks down to preparedMaxBlock, so nothing needs to grow.
    if (canonSr != sampleRate) // brain tap only; DSP state untouched
    { canonFp.prepare (sampleRate); canonSr = sampleRate;
      fpPresent.store (false); brainAdopted.store (false); brainGenre.store (0); }
    if (preparedSampleRate > 0.0 && sampleRate == preparedSampleRate
        && preparedMaxBlock > 0)
        return; // latency unchanged, state preserved, no hole

    // Fresh insert or sample-rate change: no history exists, so state
    // starts clean and the insert fade (armed below) covers the
    // latency while the FIFO fills - dry first, wet fading in.
    preparedSampleRate = sampleRate;
    preparedMaxBlock = juce::jmax (preparedMaxBlock, samplesPerBlock);
    const int maxBlock = preparedMaxBlock;

    oversampler.reset();
    oversampler.initProcessing (static_cast<size_t> (maxBlock));

    // Smoothers run at the oversampled rate: processBlock advances them
    // once per oversampled sample.
    const double osRate = sampleRate * (double) oversampler.getOversamplingFactor();
    driveSmoothed.reset (osRate, 0.02);
    ceilingSmoothed.reset (osRate, 0.02);
    threshSmoothed.reset (osRate, 0.02);
    outputSmoothed.reset (osRate, 0.02);
    ceilingBaseSmoothed.reset (sampleRate, 0.02);

    driveSmoothed.setCurrentAndTargetValue   (juce::Decibels::decibelsToGain (effectiveDriveDb (apvts.getRawParameterValue ("drive")->load())));
    // Safety ceiling is fixed at 0 dBFS (weld/tamer margins under
    // it); the clip threshold itself is the WARMTH knob. The old
    // hidden "ceiling" parameter stays in the layout for session
    // compatibility but no longer governs the sound.
    ceilingSmoothed.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (
        capDb (apvts.getRawParameterValue ("warmth")->load(),
               apvts.getRawParameterValue ("output")->load())));
    threshSmoothed.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (
        thresholdDb (apvts.getRawParameterValue ("warmth")->load())));
    outputSmoothed.setCurrentAndTargetValue  (juce::Decibels::decibelsToGain (
        effectiveOutputDb (apvts.getRawParameterValue ("output")->load())
        + warmthMakeupDb (apvts.getRawParameterValue ("warmth")->load())
        + floorMakeupDb (apvts.getRawParameterValue ("warmth")->load(),
                         apvts.getRawParameterValue ("output")->load())));
    ceilingBaseSmoothed.setCurrentAndTargetValue (ceilingSmoothed.getCurrentValue());

    // True-peak tamer: detector oversampler + ~1 ms lookahead.
    weldOversampler.reset();
    weldOversampler.initProcessing (static_cast<size_t> (maxBlock));
    detScratch.setSize (2, maxBlock);
    dryScratch.setSize (2, maxBlock);
    tamerLookahead = juce::jmax (8, (int) std::round (sampleRate * 0.001));
    tamerDelay = (int) std::round (weldOversampler.getLatencyInSamples()) + tamerLookahead;
    const int fifoCap = 4 * (maxBlock + tamerDelay + 128);
    dlyL.reset (fifoCap); dlyR.reset (fifoCap); reqGain.reset (fifoCap);
    for (int k = 0; k < tamerDelay; ++k) { dlyL.push (0.0f); dlyR.push (0.0f); reqGain.push (1.0f); }
    tamerGain = 1.0f;

    // Mascot meter starts cold: IDLE, no activity.
    meterErr2 = meterSig2 = meterErr2B = meterSig2B = 0.0;
    meterEnv = 0.0f;
    meterState = 0;
    meterZone = 0;
    meterFace = 1; faceCandidate = 1; faceCandidateSecs = 0.0;
    faceState.store (1);
    fireZone.store (0);
    meterSilenceSecs = 0.0;
    clipActivity.store (0.0f);
    mascotState.store (0);
    signalPresent.store (false);

    const int latency = (int) std::ceil (oversampler.getLatencyInSamples()) + tamerDelay;
    // Arm the insert fade for exactly the latency: dry (clamped to
    // the final ceiling) crossfades to wet while the zero-primed
    // FIFO and oversampler filters fill, so inserting mid-stream
    // has no silence hole and no pop.
    insertFadeTotal = juce::jmax (1, latency);
    insertFadePos = 0;
    setLatencySamples (latency);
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

float GuttaHeatClipProcessor::transferSampleDb (float x, float driveDb, float warmthDb,
                                                float outputDb, float)
{
    // Pepper-true static chain: DRIVE gain -> soft shaper AT the
    // WARMTH threshold -> makeup (audible floor) + OUT gain
    // -> 0 dBFS safety/weld/tamer.
    const float driveLin   = juce::Decibels::decibelsToGain (effectiveDriveDb (driveDb));
    const float threshLin  = juce::Decibels::decibelsToGain (thresholdDb (warmthDb));
    const float postLin    = juce::Decibels::decibelsToGain (effectiveOutputDb (outputDb)
        + warmthMakeupDb (warmthDb) + floorMakeupDb (warmthDb, outputDb));
    const float knee       = kneeForWarmth (warmthDb, driveDb);
    const float capLin = juce::Decibels::decibelsToGain (capDb (warmthDb, outputDb));
    const float safeC  = safetyCeilingLin (capLin);
    const float weldC  = weldCeilingLin (capLin);
    const float finalC = finalCeilingLin (capLin);

    float y = shapeSample (x, driveLin, threshLin, knee);
    y *= postLin;
    y = shapeSample (y, 1.0f, safeC, safetyKnee);
    y = juce::jlimit (-safeC, safeC, y);
    y = shapeSample (y, 1.0f, weldC, weldKnee);
    y = juce::jlimit (-weldC, weldC, y);
    return juce::jlimit (-finalC, finalC, y);
}

//==============================================================================
// Mascot meter. blockActivity is this block's distortion ratio
// (RMS error the shapers introduced / RMS signal): clean programme
// reads near 0, destroyed audio toward 1. The envelope attacks in
// ~10 ms and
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

    if (inputPeak < 1.0e-3f) // under -60 dBFS = idle (noise floor must not dance)
        meterSilenceSecs += dt;
    else
        meterSilenceSecs = 0.0;

    // THREE FIRE READINGS (Gutta, 2026-12-10: "when the fire go too
    // far back it shouldn't be nothing but like three things with
    // the fire. It should be right, too hot or just terrible."):
    // the envelope maps to exactly three zones, each wearing ONE
    // cassette face so a glance reads it - RIGHT (WARM sprite, small
    // hand flame), TOO HOT (HOT sprite, flames up), TERRIBLE
    // (SLAMMED sprite, fully on fire). Silence is IDLE, off the
    // scale. Edges are on the measured distortion ratio; falling
    // past an edge needs 0.02 of hysteresis so boundaries don't
    // flicker. Cool when cool, like the pepper.
    static constexpr float zoneEdge[2] = { fireRightMax, fireHotMax };
    auto zoneOf = [] (float a)
    {
        return a < zoneEdge[0] ? 1 : (a < zoneEdge[1] ? 2 : 3);
    };
    static constexpr int zoneSprite[4] = { 0, 2, 5, 7 }; // IDLE WARM HOT SLAMMED

    if (meterSilenceSecs > 0.35)
    {
        meterZone = 0; // IDLE (no fire reading)
        // IDLE = COOL, always (Gutta LUNA 2026-12-11: dancing
        // even without music playing). Knob position alone
        // must not cycle the face in silence; activity drives
        // heat only when programme is actually present.
        meterFace = 1; faceCandidate = 1; faceCandidateSecs = 0.0;
        meterEnv = 0.0f;
        signalPresent.store (false);
    }
    else
    {
        if (inputPeak >= 1.0e-3f)
            signalPresent.store (true);
        const int want = zoneOf (meterEnv);
        if (meterZone == 0 || want > meterZone)
            meterZone = want;                        // rises at once
        else if (want < meterZone && meterEnv < zoneEdge[meterZone - 2] - 0.02f)
            meterZone = want;                        // falls only past the hysteresis

        // NO DANCING (Gutta videos 2026-12-11 17:41: factory
        // 0.0/-4.0/0.63/+0.0, knobs untouched, mascot flickered
        // cool thumb-up <-> OH hands-up on programme peaks).
        // Cause: activity face (10 ms attack) rose past the OH
        // edge on peaks and fell back between them. Fix: face
        // is KNOB HEAT ONLY - factory heat 4.0 stays COOL no
        // matter how hot the programme; activity drives only
        // the fire-zone meter. OUT never moves the face.
        // Boundary stability: 0.5 dB falling heat hysteresis around
        // each edge + 300 ms sustained hold before any switch
        // (burnt WARMTH-to-end is immediate, his order), so a
        // knob hovering on an edge cannot flicker either.
        const float driveDbF = apvts.getRawParameterValue ("drive")->load();
        const float warmthDbF = apvts.getRawParameterValue ("warmth")->load();
        int wantFace = faceForKnobs (driveDbF, warmthDbF);
        if (wantFace != meterFace && wantFace != 6 && meterFace != 6)
        {
            static constexpr float heatEdge[4] = { 4.3f, 8.0f, 11.5f, 16.0f };
            const float heat = driveDbF - warmthDbF;
            const int edgeIdx = juce::jlimit (0, 3, juce::jmin (wantFace, meterFace) - 1);
            // rising: hold timer alone guards flicker (edge stays true)
            if (wantFace < meterFace && heat > heatEdge[edgeIdx] - 0.5f) wantFace = meterFace;
        }
        if (wantFace == meterFace)
        {
            faceCandidate = meterFace; faceCandidateSecs = 0.0;
        }
        else if (wantFace == 6 || meterFace == 6)
        {
            meterFace = wantFace; faceCandidate = wantFace; faceCandidateSecs = 0.0;
        }
        else
        {
            if (wantFace != faceCandidate) { faceCandidate = wantFace; faceCandidateSecs = 0.0; }
            faceCandidateSecs += dt;
            if (faceCandidateSecs >= 0.30)
            {
                meterFace = wantFace; faceCandidateSecs = 0.0;
            }
        }
    }
    meterState = zoneSprite[meterZone];
    fireZone.store (meterZone);
    faceState.store (meterFace);

    clipActivity.store (meterEnv);
    mascotState.store (meterState);
}

//==============================================================================
void GuttaHeatClipProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // Never crash on an unprepared/oversize call: if a host (or a
    // bounce/buffer-change path) hands us audio before prepare, or a
    // block bigger than the announced maximum, we still process it -
    // chunked internally to the prepared maximum. v1.0.1 segfaulted
    // here (detScratch sized to the announced max, copyFrom ran past
    // it on a 1024 block prepared at 256).
    if (preparedMaxBlock <= 0)
        prepareToPlay (getSampleRate() > 0.0 ? getSampleRate() : 44100.0,
                       juce::jmax (512, buffer.getNumSamples()));

    const int numCh = buffer.getNumChannels();
    const int total = buffer.getNumSamples();
    if (numCh <= 0 || total <= 0)
        return;

    // Input peak for the mascot's IDLE detection (both paths).
    float inputPeak = 0.0f;
    for (int ch = 0; ch < numCh; ++ch)
        inputPeak = juce::jmax (inputPeak, buffer.getMagnitude (ch, 0, total));

    // BRAIN tap: canonical fingerprint off raw input, read-only,
    // stops once the canonical window completes. Long silence =
    // next song: re-measure, drop stale adoption.
    if (inputPeak < 1.0e-4f)
    {
        silenceSamples += total;
        if (canonSr > 0 && silenceSamples > (long long) (8.0 * canonSr)
            && (fpPresent.load() || canonFp.signalSec() > 0.0))
        { canonFp.reset(); fpPresent.store (false);
          brainAdopted.store (false); brainGenre.store (0); }
    }
    else
    {
        silenceSamples = 0;
        if (canonSr > 0 && ! canonFp.isDone())
        {
            canonFp.feed (buffer.getReadPointer (0),
                          numCh > 1 ? buffer.getReadPointer (1) : nullptr,
                          total);
            canonSnapSamples += total;
            if (canonSnapSamples >= (long long) canonSr) // ~1 s
            { canonSnapSamples = 0; snapshotCanonFp(); }
        }
    }

    // Bypass is a true bypass: the buffer leaves exactly as it arrived.
    // The mascot still watches: no bend is happening, so the activity
    // decays and the state falls back toward CLEAN / IDLE on its own.
    if (apvts.getRawParameterValue ("bypass")->load() > 0.5f)
    {
        // Pepper blueprint: fire OFF when bypassed - nothing is
        // clipping, the cassette sits idle, no reading at all.
        meterEnv = 0.0f; meterZone = 0; meterState = 0; meterFace = 1; faceCandidate = 1; faceCandidateSecs = 0.0;
        clipActivity.store (0.0f); fireZone.store (0); mascotState.store (0); faceState.store (1);
        inLevel.store (inputPeak); outLevel.store (inputPeak);
        return;
    }

    // Normal path: one chunk, exactly the v1.0.1 DSP. Oversize or
    // variable blocks are sliced into prepared-max chunks (views on
    // the host buffer, no allocation) so no internal buffer - the
    // oversamplers, detScratch, the tamer FIFOs - can be overrun.
    if (total <= preparedMaxBlock && numCh <= 2)
    {
        processChunk (buffer);
        return;
    }

    const int viewCh = juce::jmin (numCh, 2);
    for (int offset = 0; offset < total;)
    {
        const int n = juce::jmin (preparedMaxBlock, total - offset);
        float* ptrs[2] = { buffer.getWritePointer (0) + offset,
                           viewCh > 1 ? buffer.getWritePointer (1) + offset : nullptr };
        juce::AudioBuffer<float> view (ptrs, viewCh, n);
        processChunk (view);
        offset += n;
    }
}

void GuttaHeatClipProcessor::processChunk (juce::AudioBuffer<float>& buffer)
{
    // Input peak for the mascot's IDLE detection.
    float inputPeak = 0.0f;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        inputPeak = juce::jmax (inputPeak, buffer.getMagnitude (ch, 0, buffer.getNumSamples()));

    // Insert fade: keep the dry signal so the first latency-worth of
    // samples can crossfade dry -> wet instead of starting silent.
    const bool fading = insertFadePos < insertFadeTotal;
    if (fading)
        for (int ch = 0; ch < 2; ++ch)
            dryScratch.copyFrom (ch, 0, buffer,
                                 juce::jmin (ch, buffer.getNumChannels() - 1),
                                 0, buffer.getNumSamples());

    meterErr2 = meterSig2 = meterErr2B = meterSig2B = 0.0;

    const float driveDb   = apvts.getRawParameterValue ("drive")->load();
    const float outputDb  = apvts.getRawParameterValue ("output")->load();
    const float warmthDb  = apvts.getRawParameterValue ("warmth")->load();

    driveSmoothed.setTargetValue   (juce::Decibels::decibelsToGain (effectiveDriveDb (driveDb)));
    const float capLin = juce::Decibels::decibelsToGain (capDb (warmthDb, outputDb));
    ceilingSmoothed.setTargetValue (capLin);
    threshSmoothed.setTargetValue  (juce::Decibels::decibelsToGain (thresholdDb (warmthDb)));
    outputSmoothed.setTargetValue  (juce::Decibels::decibelsToGain (effectiveOutputDb (outputDb)
        + warmthMakeupDb (warmthDb) + floorMakeupDb (warmthDb, outputDb)));

    const float knee = kneeForWarmth (warmthDb, driveDb);

    juce::dsp::AudioBlock<float> block (buffer);
    auto osBlock = oversampler.processSamplesUp (block);

    const auto numCh = osBlock.getNumChannels();
    const auto numSamples = osBlock.getNumSamples();

    for (size_t i = 0; i < numSamples; ++i)
    {
        const float d = driveSmoothed.getNextValue();
        const float c = ceilingSmoothed.getNextValue();
        const float th = threshSmoothed.getNextValue();
        const float o = outputSmoothed.getNextValue();
        const float safeC = safetyCeilingLin (c);

        for (size_t ch = 0; ch < numCh; ++ch)
        {
            auto* data = osBlock.getChannelPointer (ch);
            // Mascot distortion ratio: error the shapers introduce,
            // relative to the signal. Main shaper error is measured
            // with the pre-gain undone (wet vs dry at the same
            // level); safety shaper error against its own input, so
            // slamming OUTPUT into the safety stage also reads hot.
            const float x = data[i];
            float y = shapeSample (x, d, th, knee);
            const double err1 = (double) x - (double) (y / d);
            meterErr2 += err1 * err1;
            meterSig2 += (double) x * (double) x;
            const float z = y * o;
            y = shapeSample (z, 1.0f, safeC, safetyKnee);
            const double err2 = (double) z - (double) y;
            meterErr2B += err2 * err2;
            meterSig2B += (double) z * (double) z;
            data[i] = juce::jlimit (-safeC, safeC, y);
        }
    }

    oversampler.processSamplesDown (block);

    // SAMPLE WELD (baseband): decimation ringing can bounce a bounded
    // oversampled signal back over the line on sharp programme, so the
    // decimated signal passes the soft shaper at the ceiling (weld
    // margin under) + a hard clamp. After this, no SAMPLE can pass.
    ceilingBaseSmoothed.setTargetValue (capLin);
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float weldC = weldCeilingLin (ceilingBaseSmoothed.getNextValue());
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            auto* data = buffer.getWritePointer (ch);
            const float y = shapeSample (data[i], 1.0f, weldC, weldKnee);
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

    // Insert fade blend (fresh insert / rate change only; a same-rate
    // restart preserves state and never fades). Equal-power dry -> wet
    // over the reported latency, dry clamped to the final ceiling so
    // even a hot insert cannot pass 0 dBFS. After the fade the wet
    // path is bit-identical to v1.0.1 steady state.
    if (fading)
    {
        const int n = buffer.getNumSamples();
        const int numCh = buffer.getNumChannels();
        const float finalC = finalCeilingLin (capLin);
        for (int i = 0; i < n; ++i)
        {
            const float t = juce::jmin (1.0f, (float) (insertFadePos + i + 1)
                                              / (float) insertFadeTotal);
            // Equal-power: dry stays near full while the wet FIFO is
            // still filling, and the midpoint dip (dry vs delayed wet
            // partly out of phase) is far shallower than a linear fade.
            const float dryGain = std::cos (t * juce::MathConstants<float>::halfPi);
            const float wetGain = std::sin (t * juce::MathConstants<float>::halfPi);
            for (int ch = 0; ch < numCh; ++ch)
            {
                const float dry = juce::jlimit (-finalC, finalC,
                                                dryScratch.getSample (juce::jmin (ch, 1), i));
                const float wet = buffer.getSample (ch, i);
                buffer.setSample (ch, i, juce::jlimit (-finalC, finalC,
                                                       dry * dryGain + wet * wetGain));
            }
        }
        insertFadePos = juce::jmin (insertFadeTotal, insertFadePos + n);
    }

    // Mascot meter: this block's distortion ratio (main + safety
    // shaper error power over signal power). The tamer is gain
    // riding, not distortion, so it no longer feeds the fire.
    const double ratio2 = (meterSig2  > 1.0e-12 ? meterErr2  / meterSig2  : 0.0)
                        + (meterSig2B > 1.0e-12 ? meterErr2B / meterSig2B : 0.0);
    updateMeter ((float) std::sqrt (ratio2), inputPeak, buffer.getNumSamples());

    // Live graph levels: this block's in/out peaks (editor decays).
    float outPeak = 0.0f;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        outPeak = juce::jmax (outPeak, buffer.getMagnitude (ch, 0, buffer.getNumSamples()));
    inLevel.store (inputPeak);
    outLevel.store (outPeak);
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

// BRAIN: fingerprint snapshot (audio thread, ~1 s cadence) and
// handshake adoption (message thread). Neither writes audio,
// parameters, or another owner's handshake group.
void GuttaHeatClipProcessor::snapshotCanonFp()
{
    auto r = canonFp.read();
    fpLow.store (r.fpLow); fpHigh.store (r.fpHigh);
    fpMud.store (r.fpMud); fpSide.store (r.fpSide);
    fpCrest.store (r.fpCrest);
    fpPresent.store (r.valid && r.signalSec >= 4.0
        && r.fpLow >= 0 && r.fpHigh >= 0 && r.fpMud >= 0 && r.fpSide >= 0
        && std::isfinite (r.fpCrest));
}
void GuttaHeatClipProcessor::checkBrainAdoption()
{
    auto fp = brainFingerprint();
    if (! fp.present) { brainAdopted.store (false); return; }
    bool fpOk = false;
    if (auto tg = gutta_hs::readGroup ("tempo"); tg.isObject())
        fpOk = gutta_hs::fpMatch (gutta_hs::fpFrom (tg), fp);
    auto hs = gutta_hs::readTempo (fpOk);
    gutta::TempoKey local; // no local detector: MIXTAPE adopts or solo
    auto tk = gutta::reconcileTempoKey (local, hs, gutta_hs::nowSec(), "MIXTAPE");
    if (tk.valid && tk.source == 1)
    {
        brainBpm.store (tk.displayBpm); brainKeyRoot.store (tk.keyRoot);
        brainKeyMinor.store (tk.minor);
        brainUnsure.store (tk.bpmUnsure || tk.keyUnsure);
        brainAdopted.store (true);
    }
    else brainAdopted.store (false);
    int genre = 0; // Precise is sole genre publisher; read-only here
    if (auto pg = gutta_hs::readGroup ("precise"); pg.isObject()
        && gutta_hs::fpMatch (gutta_hs::fpFrom (pg), fp))
    {
        auto g = pg.getProperty ("genre", "").toString();
        genre = g == "GUTTA RAP" ? 1 : g == "GUTTA R&B" ? 2
              : g == "ALL GENRES" ? 3 : 0;
    }
    brainGenre.store (genre);
}
