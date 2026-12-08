#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cmath>

//==============================================================================
// Preset table: { low, lowmid, presence, air, fit %, trim dB }.
namespace
{
struct PresetDef { float low, lowmid, presence, air, fit, trim; };
constexpr PresetDef presetTable[FitProcessor::numPresets] =
{
    { -1.0f, -2.0f, -3.0f,  1.0f, 100.0f,  0.0f },  // GUTTA Two Track (default)
    { -1.5f, -3.0f, -5.0f,  1.5f, 100.0f, -1.0f },  // GUTTA Vocal First
    {  1.0f, -1.0f, -1.5f,  0.5f,  70.0f,  1.0f },  // GUTTA Beat Heavy
    { -2.0f, -3.5f, -4.5f,  3.0f, 100.0f, -0.5f },  // GUTTA Radio Fit
    { -1.0f, -2.5f, -3.5f,  2.0f,  85.0f,  0.0f },  // GUTTA Still Fittin'
};
constexpr const char* presetNames[FitProcessor::numPresets] =
{
    "GUTTA Two Track", "GUTTA Vocal First", "GUTTA Beat Heavy",
    "GUTTA Radio Fit", "GUTTA Still Fittin'"
};
constexpr const char* bandNames[FitProcessor::numBands] =
{
    "LOW", "LOW MID", "PRESENCE", "AIR"
};
// EQ band definitions: type + centre + Q/slope.
constexpr double eqCentre[FitProcessor::numBands] = { 120.0, 400.0, 3000.0, 9000.0 };
// Analysis bandpass Q per band. Sharp enough (1.4) that a strong
// narrowband vocal does not leak into neighbouring bands' readings
// through the filter skirts - see the carve law's peak gate too.
constexpr double anaQ[FitProcessor::numBands] = { 1.4, 1.4, 1.4, 1.4 };

// Value ranges for the sanitiser, in snapshot order then learn order.
constexpr float snapshotMin[FitProcessor::numSnapshotParams] =
    { -15.0f, -15.0f, -15.0f, -15.0f, 0.0f, -12.0f };
constexpr float snapshotMax[FitProcessor::numSnapshotParams] =
    { 15.0f, 15.0f, 15.0f, 15.0f, 100.0f, 12.0f };
constexpr float learnMin[FitProcessor::numLearnKnobs] =
    { -15.0f, -15.0f, -15.0f, -15.0f, -12.0f };
constexpr float learnMax[FitProcessor::numLearnKnobs] =
    { 15.0f, 15.0f, 15.0f, 15.0f, 12.0f };

float sanitiseTo (double raw, float fallback, float lo, float hi) noexcept
{
    return std::isfinite (raw) ? (float) juce::jlimit ((double) lo, (double) hi, raw)
                               : fallback;
}

double msToDb (double ms) noexcept
{
    return 10.0 * std::log10 (juce::jmax (ms, 1.0e-12));
}
}

//==============================================================================
void FitProcessor::Biquad::lowShelf (Biquad& b, double sr, double fc, double S, double gainDb)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double alpha = sw * 0.5 * std::sqrt ((A + 1.0 / A) * (1.0 / S - 1.0) + 2.0);
    const double sqA = std::sqrt (A);
    const double b0 = A * ((A + 1.0) - (A - 1.0) * cw + 2.0 * sqA * alpha);
    const double b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw);
    const double b2 = A * ((A + 1.0) - (A - 1.0) * cw - 2.0 * sqA * alpha);
    const double a0 = (A + 1.0) + (A - 1.0) * cw + 2.0 * sqA * alpha;
    const double a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw);
    const double a2 = (A + 1.0) + (A - 1.0) * cw - 2.0 * sqA * alpha;
    b.b0 = (float) (b0 / a0); b.b1 = (float) (b1 / a0); b.b2 = (float) (b2 / a0);
    b.a1 = (float) (a1 / a0); b.a2 = (float) (a2 / a0);
}

void FitProcessor::Biquad::highShelf (Biquad& b, double sr, double fc, double S, double gainDb)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double alpha = sw * 0.5 * std::sqrt ((A + 1.0 / A) * (1.0 / S - 1.0) + 2.0);
    const double sqA = std::sqrt (A);
    const double b0 = A * ((A + 1.0) + (A - 1.0) * cw + 2.0 * sqA * alpha);
    const double b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw);
    const double b2 = A * ((A + 1.0) + (A - 1.0) * cw - 2.0 * sqA * alpha);
    const double a0 = (A + 1.0) - (A - 1.0) * cw + 2.0 * sqA * alpha;
    const double a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw);
    const double a2 = (A + 1.0) - (A - 1.0) * cw - 2.0 * sqA * alpha;
    b.b0 = (float) (b0 / a0); b.b1 = (float) (b1 / a0); b.b2 = (float) (b2 / a0);
    b.a1 = (float) (a1 / a0); b.a2 = (float) (a2 / a0);
}

void FitProcessor::Biquad::peaking (Biquad& b, double sr, double fc, double Q, double gainDb)
{
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double alpha = sw / (2.0 * Q);
    const double b0 = 1.0 + alpha * A;
    const double b1 = -2.0 * cw;
    const double b2 = 1.0 - alpha * A;
    const double a0 = 1.0 + alpha / A;
    const double a1 = -2.0 * cw;
    const double a2 = 1.0 - alpha / A;
    b.b0 = (float) (b0 / a0); b.b1 = (float) (b1 / a0); b.b2 = (float) (b2 / a0);
    b.a1 = (float) (a1 / a0); b.a2 = (float) (a2 / a0);
}

void FitProcessor::Biquad::bandpass (Biquad& b, double sr, double fc, double Q)
{
    const double w0 = 2.0 * juce::MathConstants<double>::pi * fc / sr;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double alpha = sw / (2.0 * Q);
    const double a0 = 1.0 + alpha;
    b.b0 = (float) (alpha / a0); b.b1 = 0.0f; b.b2 = (float) (-alpha / a0);
    b.a1 = (float) (-2.0 * cw / a0); b.a2 = (float) ((1.0 - alpha) / a0);
}

void FitProcessor::BandBank::prepare (double sr)
{
    for (int band = 0; band < numBands; ++band)
        for (int ch = 0; ch < 2; ++ch)
            for (int s = 0; s < 2; ++s)
            {
                Biquad::bandpass (bp[band][ch][s], sr, (double) bandCentreHz[band], anaQ[band]);
                bp[band][ch][s].reset();
            }
}

void FitProcessor::BandBank::reset()
{
    for (int band = 0; band < numBands; ++band)
        for (int ch = 0; ch < 2; ++ch)
            for (int s = 0; s < 2; ++s)
                bp[band][ch][s].reset();
}

//==============================================================================
FitProcessor::FitProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    setLatencySamples (0);
    lowParam = apvts.getRawParameterValue ("low");
    lowmidParam = apvts.getRawParameterValue ("lowmid");
    presenceParam = apvts.getRawParameterValue ("presence");
    airParam = apvts.getRawParameterValue ("air");
    fitParam = apvts.getRawParameterValue ("fit");
    trimParam = apvts.getRawParameterValue ("trim");
    learnParam = apvts.getRawParameterValue ("learn");
    bypassParam = apvts.getRawParameterValue ("bypass");
    for (int band = 0; band < numBands; ++band)
    {
        dispBeatBand[band] = -90.0f;
        dispVocalBand[band] = -90.0f;
        beatBandDb[band].store (-90.0f, std::memory_order_relaxed);
        vocalBandDb[band].store (-90.0f, std::memory_order_relaxed);
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout
FitProcessor::createParameterLayout()
{
    using Range = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    auto bandParam = [&params] (const char* id, const char* name)
    {
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), name,
            Range (-15.0f, 15.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB")));
    };
    bandParam ("low", "Low");
    bandParam ("lowmid", "Low Mid");
    bandParam ("presence", "Presence");
    bandParam ("air", "Air");

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("fit", 1), "Fit",
        Range (0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("trim", 1), "Trim",
        Range (-12.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("learn", 1), "Learn", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false));

    return { params.begin(), params.end() };
}

//==============================================================================
const char* FitProcessor::bandName (int index) noexcept
{
    return bandNames[juce::jlimit (0, numBands - 1, index)];
}

const char* FitProcessor::presetName (int index) noexcept
{
    return presetNames[juce::jlimit (0, numPresets - 1, index)];
}

void FitProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, numPresets - 1, index);
    cancelLearnGlide();
    const auto& p = presetTable[index];
    auto set = [this] (const char* id, float value)
    {
        if (auto* param = apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    };
    set ("low", p.low); set ("lowmid", p.lowmid); set ("presence", p.presence);
    set ("air", p.air); set ("fit", p.fit);         set ("trim", p.trim);
    currentPreset = index;
    if (abInitialised)
        snapshotCurrent (abShowingB ? abSlotB : abSlotA);
}

//==============================================================================
void FitProcessor::snapshotCurrent (float* dest) const
{
    for (int i = 0; i < numSnapshotParams; ++i)
        dest[i] = apvts.getRawParameterValue (snapshotIds[i])->load();
}

void FitProcessor::applySnapshot (const float* src)
{
    for (int i = 0; i < numSnapshotParams; ++i)
        if (auto* param = apvts.getParameter (snapshotIds[i]))
            param->setValueNotifyingHost (param->convertTo0to1 (src[i]));
}

bool FitProcessor::snapshotSane (const float* v) noexcept
{
    for (int i = 0; i < numSnapshotParams; ++i)
        if (! std::isfinite (v[i])) return false;
    return true;
}

void FitProcessor::toggleAB()
{
    cancelLearnGlide();
    if (! abInitialised)
    {
        snapshotCurrent (abSlotA);
        snapshotCurrent (abSlotB);
        if (hasLearnedValues)
        {
            // Seed B with the LEARN result (snapshot order:
            // low, lowmid, presence, air, fit, trim).
            for (int i = 0; i < numLearnKnobs; ++i)
            {
                const int snapIdx = (i < 4) ? i : 5; // trim sits at index 5
                abSlotB[snapIdx] = learnedValues[i];
            }
        }
        abInitialised = true;
        applySnapshot (abSlotB);
        abShowingB = true;
        return;
    }
    if (! abShowingB)
    {
        snapshotCurrent (abSlotA);
        applySnapshot (abSlotB);
        abShowingB = true;
    }
    else
    {
        snapshotCurrent (abSlotB);
        applySnapshot (abSlotA);
        abShowingB = false;
    }
}

//==============================================================================
// LEARN machinery.
void FitProcessor::resetLearnAccumulators()
{
    for (int band = 0; band < numBands; ++band)
    {
        learnBandSumMain[band] = 0.0;
        learnBandSumSc[band] = 0.0;
        learnBandWideMain[band] = 0.0;
        learnBandWideSc[band] = 0.0;
    }
    learnBroadMain = 0.0;
    learnBroadSc = 0.0;
    learnSampleCount = 0.0;
    learnElapsed = 0.0;
    learnVocalHeardSec = 0.0;
    learnBeatHeardSec = 0.0;
    learnAbortReason.store (0, std::memory_order_relaxed);
}

void FitProcessor::captureLearnBaselineIfNeeded()
{
    float current[numLearnKnobs];
    for (int i = 0; i < numLearnKnobs; ++i)
        current[i] = apvts.getRawParameterValue (learnKnobIds[i])->load();

    bool keepAnchor = false;
    if (hasLearnedValues && hasLearnBaseline)
    {
        keepAnchor = true;
        for (int i = 0; i < numLearnKnobs; ++i)
            if (std::abs (current[i] - learnedValues[i]) > 0.06f)
                keepAnchor = false;
    }
    if (! keepAnchor)
    {
        for (int i = 0; i < numLearnKnobs; ++i)
            learnBaseline[i] = current[i];
        hasLearnBaseline = true;
    }
    for (int i = 0; i < numLearnKnobs; ++i)
        learnBaseAtPress[i] = learnBaseline[i];
}

void FitProcessor::turnLearnToggleOff()
{
    if (auto* learnParameter = apvts.getParameter ("learn"))
        if (learnParameter->getValue() > 0.5f)
            learnParameter->setValueNotifyingHost (0.0f);
}

void FitProcessor::startLearnGlide (const char* id, float to01)
{
    if (auto* param = apvts.getParameter (id))
    {
        if (learnGlideCount >= numLearnKnobs) return;
        auto& g = learnGlides[learnGlideCount++];
        g.id = id;
        g.from01 = param->getValue();
        g.to01 = to01;
        g.last01 = g.from01;
        learnGlideStepsLeft = kLearnGlideSteps;
    }
}

void FitProcessor::stepLearnGlide()
{
    if (learnGlideCount == 0 || learnGlideStepsLeft <= 0) return;
    --learnGlideStepsLeft;
    const float t = 1.0f - (float) learnGlideStepsLeft / (float) kLearnGlideSteps;
    const float smooth = t * t * (3.0f - 2.0f * t);
    for (int i = learnGlideCount - 1; i >= 0; --i)
    {
        auto& g = learnGlides[i];
        auto* param = apvts.getParameter (g.id);
        if (param == nullptr) { g = learnGlides[--learnGlideCount]; continue; }
        // A user grab mid-glide wins (threshold clears the
        // parameters' own step quantisation - see Twin Clip).
        if (std::abs (param->getValue() - g.last01) > 0.01f)
        {
            g = learnGlides[--learnGlideCount];
            continue;
        }
        const float v = (learnGlideStepsLeft == 0)
            ? g.to01
            : g.from01 + (g.to01 - g.from01) * smooth;
        param->setValueNotifyingHost (v);
        g.last01 = param->getValue();
    }
    if (learnGlideStepsLeft == 0) learnGlideCount = 0;
}

void FitProcessor::cancelLearnGlide()
{
    learnGlideCount = 0;
    learnGlideStepsLeft = 0;
}

void FitProcessor::updateLearnEdges()
{
    const bool learnOn = learnParam->load() > 0.5f;
    if (learnOn && ! learnPrevParam)
    {
        captureLearnBaselineIfNeeded();
        resetLearnAccumulators();
        learnArmed = true;
        learnStatus.store (1, std::memory_order_relaxed);
    }
    else if (! learnOn && learnPrevParam && learnArmed)
    {
        learnArmed = false;
        learnStatus.store (0, std::memory_order_relaxed);
    }
    learnPrevParam = learnOn;
}

void FitProcessor::finalizeLearn (bool applyResults)
{
    learnArmed = false;

    const bool vocalHeard = learnVocalHeardSec >= 1.5;
    const bool beatHeard = learnBeatHeardSec >= 1.5;
    if (! applyResults || ! vocalHeard || ! beatHeard || learnSampleCount <= 0.0)
    {
        // Refuse what it cannot hear: nothing is applied.
        learnAbortReason.store (! vocalHeard ? 1 : 2, std::memory_order_relaxed);
        learnStatus.store (3, std::memory_order_relaxed);
        turnLearnToggleOff();
        return;
    }

    const double mainDenom = learnSampleCount * (double) juce::jmax (1, learnMainCh);
    const double scDenom = learnSampleCount * (double) juce::jmax (1, learnScCh);
    const double vocalBroad = msToDb (learnBroadSc / scDenom);
    const double beatBroad = msToDb (learnBroadMain / mainDenom);
    learnVocalDb.store ((float) vocalBroad, std::memory_order_relaxed);
    learnBeatDb.store ((float) beatBroad, std::memory_order_relaxed);

    const float* base = learnBaseAtPress;
    float target[numLearnKnobs];

    // The carve law: in each band, if the vocal genuinely lives
    // there, cut the beat by however far the beat sits above the
    // vocal, plus a 4 dB margin so the vocal ends up on top -
    // capped at 6 dB. If the vocal is absent and the beat has a
    // hole there, a gentle +1.5 dB fill. Otherwise leave it alone.
    //
    // "Genuinely lives there" is gated against the vocal's OWN
    // peak band, not just an absolute floor: a narrowband vocal
    // leaks through every analysis filter's skirt, and an
    // absolute gate alone carved bands the vocal never touched
    // (suite run 1: a 2.8 kHz vocal cut lowmid and air by the
    // full 6 dB). The gate has two branches - primary and
    // masked - spelled out at the gate itself below.
    //
    // The GATE reads the selective (two-section) band values;
    // the MASK - how far the beat sits above the vocal - reads
    // the wide one-section tap, because a narrow reading
    // penalises whichever source is wider (suite run 4: the
    // cascaded reading shrank the true carve to -1.9 dB).
    double vPeak = -120.0;
    for (int band = 0; band < numBands; ++band)
        vPeak = juce::jmax (vPeak, msToDb (learnBandSumSc[band] / scDenom));

    for (int band = 0; band < numBands; ++band)
    {
        const double vBand = msToDb (learnBandSumSc[band] / scDenom);
        const double vWide = msToDb (learnBandWideSc[band] / scDenom);
        const double bWide = msToDb (learnBandWideMain[band] / mainDenom);
        const double vRel = vBand - vocalBroad;
        // Two ways a band counts as the vocal's home:
        //  primary - the selective reading sits within 12 dB of
        //    the vocal's peak band (where its energy concentrates);
        //  masked - within 20 dB of the peak, the vocal still has
        //    real wide-band energy there (within 18 dB of its own
        //    broadband), AND the beat is at or above the vocal in
        //    that band, so the vocal is genuinely being masked.
        // The masked branch exists for real voices: they tilt
        // low-heavy, so presence reads ~-15 dB selective against
        // the low peak even while the beat buries it (drop-in
        // LEARN window: presence selective -14.6 rel peak, wide
        // mask +7.6 dB). A flat -12 gate left presence uncarved
        // on the real take (suite run 5); a flat -20 gate would
        // re-admit pure filter-skirt leakage, which reads no
        // better than -30 selective on a truly narrowband source.
        const bool primaryHome = vBand >= vPeak - 12.0;
        const bool maskedHome = vBand >= vPeak - 20.0
                             && (bWide - vWide) >= 0.0
                             && (vWide - vocalBroad) > -18.0;
        float gain = 0.0f;
        if (vBand > -58.0 && vRel > -24.0 && (primaryHome || maskedHome))
        {
            const double cut = juce::jlimit (0.0, 6.0, bWide - vWide + 4.0);
            gain = (float) -cut;
        }
        else if ((bWide - beatBroad) < -10.0)
        {
            gain = 1.5f;
        }
        target[band] = juce::jlimit (base[band] - learnCap[band],
                                     base[band] + learnCap[band], gain);
        target[band] = juce::jlimit (learnMin[band], learnMax[band], target[band]);
    }

    // Level trim: land the beat 2 dB under the vocal, capped.
    {
        const double trimWanted = (vocalBroad - 2.0) - beatBroad;
        float trim = (float) juce::jlimit (-6.0, 3.0, trimWanted);
        trim = juce::jlimit (base[4] - learnCap[4], base[4] + learnCap[4], trim);
        target[4] = juce::jlimit (learnMin[4], learnMax[4], trim);
    }

    for (int i = 0; i < numLearnKnobs; ++i)
        learnedValues[i] = target[i];
    hasLearnedValues = true;

    cancelLearnGlide();
    for (int i = 0; i < numLearnKnobs; ++i)
        if (auto* param = apvts.getParameter (learnKnobIds[i]))
            startLearnGlide (learnKnobIds[i], param->convertTo0to1 (target[i]));

    learnAbortReason.store (0, std::memory_order_relaxed);
    learnStatus.store (2, std::memory_order_relaxed);
    learnAutoFinalized.store (true, std::memory_order_relaxed);
    turnLearnToggleOff();
}

//==============================================================================
void FitProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    mainBank.prepare (sampleRate);
    scBank.prepare (sampleRate);
    for (int band = 0; band < numBands; ++band)
        for (int ch = 0; ch < 2; ++ch)
            eqBand[band][ch].reset();
    eqCoeffsValid = false;
    trimGainSmooth.reset (sampleRate, 0.02);
    trimGainSmooth.setCurrentAndTargetValue (
        juce::Decibels::decibelsToGain (trimParam->load() * fitParam->load() * 0.01f));
    cancelLearnGlide();
    prepared = true;
    juce::ignoreUnused (samplesPerBlock);
}

void FitProcessor::releaseResources() {}

bool FitProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    if (in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo())
        return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.inputBuses[1];
        if (! sc.isDisabled()
            && sc != juce::AudioChannelSet::stereo()
            && sc != juce::AudioChannelSet::mono())
            return false;
    }
    return true;
}

//==============================================================================
void FitProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (! prepared) return;

    auto mainIn = getBusBuffer (buffer, true, 0);
    auto mainOut = getBusBuffer (buffer, false, 0);
    const int numCh = juce::jmin (2, mainOut.getNumChannels());
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0) return;

    // Sidechain view: absent, disabled or unrouted reads as silence.
    juce::AudioBuffer<float> scView;
    bool haveSc = false;
    if (auto* scBus = getBus (true, 1))
    {
        if (scBus->isEnabled())
        {
            scView = getBusBuffer (buffer, true, 1);
            haveSc = scView.getNumChannels() > 0;
        }
    }
    const int scCh = haveSc ? juce::jmin (2, scView.getNumChannels()) : 0;

    // Some hosts hand separate in/out buffers: make the output hold
    // the input before anything reads it as "the beat".
    if (mainOut.getWritePointer (0) != mainIn.getReadPointer (0))
        for (int ch = 0; ch < numCh; ++ch)
            mainOut.copyFrom (ch, 0, mainIn, ch, 0, numSamples);

    for (int ch = 0; ch < numCh; ++ch)
        inputLevel[ch].store (mainIn.getMagnitude (ch, 0, numSamples),
                              std::memory_order_relaxed);

    if (bypassParam->load() > 0.5f)
    {
        // Bit-identical passthrough: the (copied) input is the output.
        for (int ch = 0; ch < numCh; ++ch)
            outputLevel[ch].store (inputLevel[ch].load (std::memory_order_relaxed),
                                   std::memory_order_relaxed);
        return;
    }

    updateLearnEdges();
    if (learnArmed)
    {
        learnMainCh = numCh;
        learnScCh = scCh;
    }

    //==================================================================
    // Analysis: raw taps of BOTH buses (pre-EQ), per band + broadband.
    // Feeds the display and, while armed, the LEARN accumulators.
    double blockBandMain[numBands] {}, blockBandSc[numBands] {};
    double blockBroadMain = 0.0, blockBroadSc = 0.0;
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* d = mainIn.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
        {
            float x = d[i];
            if (! std::isfinite (x)) x = 0.0f;
            blockBroadMain += (double) x * (double) x;
            if (learnArmed) learnBroadMain += (double) x * (double) x;
            for (int band = 0; band < numBands; ++band)
            {
                float wide = 0.0f;
                const float y = mainBank.process (band, ch, x, wide);
                blockBandMain[band] += (double) wide * (double) wide;
                if (learnArmed)
                {
                    learnBandSumMain[band] += (double) y * (double) y;
                    learnBandWideMain[band] += (double) wide * (double) wide;
                }
            }
        }
    }
    for (int ch = 0; ch < scCh; ++ch)
    {
        const float* d = scView.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
        {
            float x = d[i];
            if (! std::isfinite (x)) x = 0.0f;
            blockBroadSc += (double) x * (double) x;
            if (learnArmed) learnBroadSc += (double) x * (double) x;
            for (int band = 0; band < numBands; ++band)
            {
                float wide = 0.0f;
                const float y = scBank.process (band, ch, x, wide);
                blockBandSc[band] += (double) wide * (double) wide;
                if (learnArmed)
                {
                    learnBandSumSc[band] += (double) y * (double) y;
                    learnBandWideSc[band] += (double) wide * (double) wide;
                }
            }
        }
    }

    const double blockSec = numSamples / currentSampleRate;
    const double mainDenom = (double) numSamples * (double) numCh;
    const double beatBlockDb = msToDb (blockBroadMain / mainDenom);
    const double vocalBlockDb = scCh > 0
        ? msToDb (blockBroadSc / ((double) numSamples * (double) scCh)) : -120.0;

    // Display smoothing (per block, dB domain).
    auto smoothDisp = [] (float prev, double nowDb)
    {
        const float now = (float) juce::jlimit (-90.0, 6.0, nowDb);
        return prev * 0.65f + now * 0.35f;
    };
    for (int band = 0; band < numBands; ++band)
    {
        dispBeatBand[band] = smoothDisp (dispBeatBand[band],
                                         msToDb (blockBandMain[band] / mainDenom));
        dispVocalBand[band] = scCh > 0
            ? smoothDisp (dispVocalBand[band],
                          msToDb (blockBandSc[band] / ((double) numSamples * (double) scCh)))
            : smoothDisp (dispVocalBand[band], -120.0);
        beatBandDb[band].store (dispBeatBand[band], std::memory_order_relaxed);
        vocalBandDb[band].store (dispVocalBand[band], std::memory_order_relaxed);
    }
    dispBeatBroad = smoothDisp (dispBeatBroad, beatBlockDb);
    dispVocalBroad = smoothDisp (dispVocalBroad, vocalBlockDb);
    beatBroadDb.store (dispBeatBroad, std::memory_order_relaxed);
    vocalBroadDb.store (dispVocalBroad, std::memory_order_relaxed);

    // LEARN timing: ~3 s of programme with both voices present
    // applies; 10 s without them aborts and applies nothing.
    if (learnArmed)
    {
        learnSampleCount += numSamples;
        learnElapsed += blockSec;
        if (beatBlockDb > -60.0) learnBeatHeardSec += blockSec;
        if (vocalBlockDb > -60.0) learnVocalHeardSec += blockSec;
        learnElapsedSeconds.store ((float) learnElapsed, std::memory_order_relaxed);
        if (learnElapsed >= 3.0 && learnVocalHeardSec >= 1.5 && learnBeatHeardSec >= 1.5)
            finalizeLearn (true);
        else if (learnElapsed >= 10.0)
            finalizeLearn (false);
    }

    stepLearnGlide();

    //==================================================================
    // The EQ. Effective gains = knob gains scaled by FIT (the trim
    // too - FIT is "how much of the fit you hear", so FIT 0 is the
    // untouched beat). All-zero effective gains skip the EQ
    // outright: the flat state is bit-transparent, zero latency.
    const float fitFrac = fitParam->load() * 0.01f;
    const float bandParamVal[numBands] = { lowParam->load(), lowmidParam->load(),
                                           presenceParam->load(), airParam->load() };
    float effGain[numBands];
    for (int band = 0; band < numBands; ++band)
        effGain[band] = bandParamVal[band] * fitFrac;
    const float effTrim = trimParam->load() * fitFrac;

    bool flat = std::abs (effTrim) < 1.0e-4f;
    for (int band = 0; band < numBands; ++band)
        if (std::abs (effGain[band]) > 1.0e-4f) flat = false;

    trimGainSmooth.setTargetValue (juce::Decibels::decibelsToGain (effTrim));

    if (! flat)
    {
        // Refresh coefficient targets when the effective gains moved.
        bool needTargets = ! eqCoeffsValid;
        for (int band = 0; band < numBands; ++band)
            if (std::abs (effGain[band] - eqLastGain[band]) > 0.01f) needTargets = true;

        float startC[numBands][5], tgtC[numBands][5];
        for (int band = 0; band < numBands; ++band)
        {
            if (needTargets)
            {
                Biquad t;
                switch (band)
                {
                    case 0: Biquad::lowShelf  (t, currentSampleRate, eqCentre[0], 0.9, (double) effGain[0]); break;
                    case 1: Biquad::peaking   (t, currentSampleRate, eqCentre[1], 0.9, (double) effGain[1]); break;
                    case 2: Biquad::peaking   (t, currentSampleRate, eqCentre[2], 0.9, (double) effGain[2]); break;
                    default: Biquad::highShelf (t, currentSampleRate, eqCentre[3], 0.9, (double) effGain[3]); break;
                }
                tgtC[band][0] = t.b0; tgtC[band][1] = t.b1; tgtC[band][2] = t.b2;
                tgtC[band][3] = t.a1; tgtC[band][4] = t.a2;
                eqLastGain[band] = effGain[band];
            }
            else
            {
                for (int k = 0; k < 5; ++k) tgtC[band][k] = eqCur[band][k];
            }
            if (! eqCoeffsValid)
                for (int k = 0; k < 5; ++k) eqCur[band][k] = tgtC[band][k];
            for (int k = 0; k < 5; ++k) startC[band][k] = eqCur[band][k];
        }
        eqCoeffsValid = true;

        for (int i = 0; i < numSamples; ++i)
        {
            const float trimGain = trimGainSmooth.getNextValue();
            const float frac = (float) (i + 1) / (float) numSamples;
            // Interpolate this sample's coefficients once, use for all channels.
            float c[numBands][5];
            for (int band = 0; band < numBands; ++band)
                for (int k = 0; k < 5; ++k)
                    c[band][k] = startC[band][k] + (tgtC[band][k] - startC[band][k]) * frac;
            for (int ch = 0; ch < numCh; ++ch)
            {
                float* d = mainOut.getWritePointer (ch);
                float x = d[i];
                if (! std::isfinite (x)) x = 0.0f;
                for (int band = 0; band < numBands; ++band)
                {
                    auto& bq = eqBand[band][ch];
                    bq.b0 = c[band][0]; bq.b1 = c[band][1]; bq.b2 = c[band][2];
                    bq.a1 = c[band][3]; bq.a2 = c[band][4];
                    x = bq.process (x);
                }
                x *= trimGain;
                if (! std::isfinite (x)) x = 0.0f; // NaN firewall
                d[i] = x;
            }
        }
        for (int band = 0; band < numBands; ++band)
            for (int k = 0; k < 5; ++k) eqCur[band][k] = tgtC[band][k];
    }
    else
    {
        // Still drain the trim smoother so a later un-flattening
        // does not jump.
        for (int i = 0; i < numSamples; ++i)
            juce::ignoreUnused (trimGainSmooth.getNextValue());
        eqCoeffsValid = false;
    }

    // Output metering.
    {
        double sum = 0.0;
        for (int ch = 0; ch < numCh; ++ch)
        {
            const float* d = mainOut.getReadPointer (ch);
            outputLevel[ch].store (mainOut.getMagnitude (ch, 0, numSamples),
                                   std::memory_order_relaxed);
            for (int i = 0; i < numSamples; ++i)
                sum += (double) d[i] * (double) d[i];
        }
        dispOutBroad = smoothDisp (dispOutBroad, msToDb (sum / mainDenom));
        outBroadDb.store (dispOutBroad, std::memory_order_relaxed);
    }
}

//==============================================================================
float FitProcessor::getInputLevel (int channel) const noexcept
{
    if (channel < 0 || channel >= 2) return 0.0f;
    return inputLevel[channel].load (std::memory_order_relaxed);
}

float FitProcessor::getOutputLevel (int channel) const noexcept
{
    if (channel < 0 || channel >= 2) return 0.0f;
    return outputLevel[channel].load (std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* FitProcessor::createEditor()
{
    return new FitEditor (*this);
}

void FitProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
    {
        for (int i = xml->getNumChildElements() - 1; i >= 0; --i)
        {
            auto* child = xml->getChildElement (i);
            if (child->hasTagName ("LearnedValues") || child->hasTagName ("LearnBaseline")
                || child->hasTagName ("LearnApplied") || child->hasTagName ("ABState")
                || child->hasTagName ("PresetState"))
                xml->removeChildElement (child, true);
        }

        if (learnStatus.load (std::memory_order_relaxed) == 2)
        {
            auto* applied = new juce::XmlElement ("LearnApplied");
            applied->setAttribute ("value", 1);
            xml->addChildElement (applied);
        }
        if (hasLearnedValues)
        {
            auto* memory = new juce::XmlElement ("LearnedValues");
            for (int i = 0; i < numLearnKnobs; ++i)
                memory->setAttribute (learnKnobIds[i], (double) learnedValues[i]);
            xml->addChildElement (memory);
        }
        if (hasLearnBaseline)
        {
            auto* base = new juce::XmlElement ("LearnBaseline");
            for (int i = 0; i < numLearnKnobs; ++i)
                base->setAttribute (learnKnobIds[i], (double) learnBaseline[i]);
            xml->addChildElement (base);
        }
        if (abInitialised)
        {
            auto* ab = new juce::XmlElement ("ABState");
            for (int i = 0; i < numSnapshotParams; ++i)
            {
                ab->setAttribute ("a" + juce::String (i), (double) abSlotA[i]);
                ab->setAttribute ("b" + juce::String (i), (double) abSlotB[i]);
            }
            ab->setAttribute ("showingB", abShowingB ? 1 : 0);
            xml->addChildElement (ab);
        }
        auto* preset = new juce::XmlElement ("PresetState");
        preset->setAttribute ("index", currentPreset);
        xml->addChildElement (preset);

        copyXmlToBinary (*xml, destData);
    }
}

void FitProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            for (auto tag : { "LearnedValues", "LearnBaseline", "LearnApplied",
                              "ABState", "PresetState" })
                if (auto stale = apvts.state.getChildWithName (tag); stale.isValid())
                    apvts.state.removeChild (stale, nullptr);

            for (int i = 0; i < numSnapshotParams; ++i)
            {
                auto* raw = apvts.getRawParameterValue (snapshotIds[i]);
                if (raw != nullptr && ! std::isfinite (raw->load()))
                    if (auto* param = apvts.getParameter (snapshotIds[i]))
                        param->setValueNotifyingHost (param->getDefaultValue());
            }
            // The FIT knob is not in the snapshot set; sanitise it too.
            if (auto* raw = apvts.getRawParameterValue ("fit");
                raw != nullptr && ! std::isfinite (raw->load()))
                if (auto* param = apvts.getParameter ("fit"))
                    param->setValueNotifyingHost (param->getDefaultValue());

            if (auto* applied = xml->getChildByName ("LearnApplied"))
                if (applied->getIntAttribute ("value", 0) != 0)
                    learnStatus.store (2, std::memory_order_relaxed);

            if (auto* memory = xml->getChildByName ("LearnedValues"))
            {
                for (int i = 0; i < numLearnKnobs; ++i)
                    learnedValues[i] = sanitiseTo (
                        memory->getDoubleAttribute (learnKnobIds[i], (double) learnedValues[i]),
                        learnedValues[i], learnMin[i], learnMax[i]);
                hasLearnedValues = true;
            }
            if (auto* base = xml->getChildByName ("LearnBaseline"))
            {
                for (int i = 0; i < numLearnKnobs; ++i)
                    learnBaseline[i] = sanitiseTo (
                        base->getDoubleAttribute (learnKnobIds[i], (double) learnBaseline[i]),
                        learnBaseline[i], learnMin[i], learnMax[i]);
                hasLearnBaseline = true;
            }
            if (auto* ab = xml->getChildByName ("ABState"))
            {
                for (int i = 0; i < numSnapshotParams; ++i)
                {
                    abSlotA[i] = sanitiseTo (
                        ab->getDoubleAttribute ("a" + juce::String (i), (double) abSlotA[i]),
                        abSlotA[i], snapshotMin[i], snapshotMax[i]);
                    abSlotB[i] = sanitiseTo (
                        ab->getDoubleAttribute ("b" + juce::String (i), (double) abSlotB[i]),
                        abSlotB[i], snapshotMin[i], snapshotMax[i]);
                }
                abShowingB = ab->getIntAttribute ("showingB", 0) != 0;
                abInitialised = true;
            }
            if (auto* preset = xml->getChildByName ("PresetState"))
                currentPreset = juce::jlimit (0, numPresets - 1,
                                              preset->getIntAttribute ("index", 0));
        }
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new FitProcessor();
}
