// Headless verification harness for Gutta Throne.
// Instantiates ThroneProcessor with a real sidechain bus layout and
// renders REAL audio through processBlock (beat on the main bus,
// vocal on the sidechain), measuring in/out RMS + peak, band
// energies, NaN/Inf, and bit-exactness where the house standard
// demands it.
// Modes: (no arg) full audio suite | "render" editor snapshots |
// "specdiff" spectrum containment | "abfix" editor-route A-B proof |
// "nanprobe" NaN-poisoning routes.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FaceData.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <tuple>

static constexpr double SR = 48000.0;
static constexpr int BLK = 512;

// scChannels: 2 = stereo sidechain, 1 = mono sidechain, 0 = disabled.
static std::unique_ptr<ThroneProcessor> makeProc (double sr = SR, int blk = BLK, int scChannels = 2)
{
    auto p = std::make_unique<ThroneProcessor>();
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    if (scChannels == 2)      layout.inputBuses.add (juce::AudioChannelSet::stereo());
    else if (scChannels == 1) layout.inputBuses.add (juce::AudioChannelSet::mono());
    else                      layout.inputBuses.add (juce::AudioChannelSet::disabled());
    layout.outputBuses.add (juce::AudioChannelSet::stereo());
    if (! p->setBusesLayout (layout))
        std::printf ("  !! setBusesLayout rejected (scChannels %d)\n", scChannels);
    p->prepareToPlay (sr, blk);
    return p;
}

static std::unique_ptr<ThroneProcessor> makeProcRaw (int scChannels = 2)
{
    auto p = std::make_unique<ThroneProcessor>();
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    if (scChannels == 2)      layout.inputBuses.add (juce::AudioChannelSet::stereo());
    else if (scChannels == 1) layout.inputBuses.add (juce::AudioChannelSet::mono());
    else                      layout.inputBuses.add (juce::AudioChannelSet::disabled());
    layout.outputBuses.add (juce::AudioChannelSet::stereo());
    p->setBusesLayout (layout);
    return p;
}

static void setParam (ThroneProcessor& p, const char* id, float value)
{
    if (auto* param = p.getValueTreeState().getParameter (id))
        param->setValueNotifyingHost (param->convertTo0to1 (value));
}

static float getParam (ThroneProcessor& p, const char* id)
{
    return p.getValueTreeState().getRawParameterValue (id)->load();
}

static void setKnobs (ThroneProcessor& p, float pocket, float knock, float glue,
                      float space, float air, float ride)
{
    setParam (p, "pocket", pocket); setParam (p, "knock", knock);
    setParam (p, "glue", glue);     setParam (p, "space", space);
    setParam (p, "air", air);       setParam (p, "ride", ride);
}

static void getKnobs (ThroneProcessor& p, float v[6])
{
    const char* ids[6] = { "pocket", "knock", "glue", "space", "air", "ride" };
    for (int i = 0; i < 6; ++i)
        v[i] = getParam (p, ids[i]);
}

struct Meas
{
    double rms = 0, peak = 0;
    int nanCount = 0, infCount = 0;
    bool allZero = true;
};

// kind: 0 = sine (freq), 1 = stereo noise bursts, 2 = voice-like stack,
//       3 = programme (low sine + stack + bursts, music-like)
static float genSample (int kind, double t, double& phase, float freq, float amp,
                        juce::Random& rng, int channel, double sr)
{
    if (kind == 0)
    {
        const float s = amp * (float) std::sin (phase);
        if (channel == 0)
            phase += 2.0 * juce::MathConstants<double>::pi * freq / sr;
        return s;
    }
    if (kind == 1)
    {
        const bool on = std::fmod (t, 0.4) < 0.25;
        return on ? amp * (rng.nextFloat() * 2.0f - 1.0f) : 0.0f;
    }
    if (kind == 2)
    {
        const double env = 0.55 + 0.45 * std::sin (2.0 * juce::MathConstants<double>::pi * 3.0 * t);
        double v = 0;
        for (int h = 1; h <= 12; ++h)
            v += (1.0 / h) * std::sin (2.0 * juce::MathConstants<double>::pi * 120.0 * h * t
                                      + 0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.0 * t));
        return (float) (amp * env * v * 0.45);
    }
    // programme: bass pulse + harmonic stack + noise sparkle
    const double bass = 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * t)
                      * (std::fmod (t, 0.5) < 0.3 ? 1.0 : 0.3);
    double stack = 0;
    for (int h = 1; h <= 10; ++h)
        stack += (1.0 / h) * std::sin (2.0 * juce::MathConstants<double>::pi * 130.0 * h * t);
    const bool burst = std::fmod (t, 0.7) < 0.2;
    const float noise = burst ? (rng.nextFloat() * 2.0f - 1.0f) * 0.25f : 0.0f;
    return (float) (amp * (bass * 0.5 + stack * 0.22)) + noise * amp;
}

struct RenderOpts
{
    int beatKind = 3, scKind = 2;
    float beatAmp = 0.5f, scAmp = 0.5f;
    int blk = BLK;
    float freq = 220.0f;
    double sr = SR;
};

// Renders through the processor: beat generator -> main bus, vocal
// generator -> sidechain bus. Measures the MAIN output over the
// second half. If capture != nullptr, the full main output is also
// appended there (2 channels, pre-sized by the caller via setSize
// with the exact sample count).
static Meas render (ThroneProcessor& p, const RenderOpts& o, double seconds,
                    juce::AudioBuffer<float>* capture = nullptr)
{
    const int inCh = p.getTotalNumInputChannels();
    const int bufCh = juce::jmax (inCh, 2);
    juce::AudioBuffer<float> buf (bufCh, o.blk);
    juce::MidiBuffer midi;
    double beatPhase = 0, scPhase = 0;
    juce::Random rngB (42), rngS (43);
    const int totalBlocks = (int) std::ceil (seconds * o.sr / o.blk);
    const int measBlocks = juce::jmax (1, totalBlocks / 2);
    double sumSq = 0;
    long count = 0;
    double peak = 0;
    int nans = 0, infs = 0;
    bool allZero = true;
    long sampleIndex = 0;
    int capturePos = 0;
    for (int b = 0; b < totalBlocks; ++b)
    {
        for (int i = 0; i < o.blk; ++i)
        {
            const double t = (double) (sampleIndex + i) / o.sr;
            const float b0 = genSample (o.beatKind, t, beatPhase, o.freq, o.beatAmp, rngB, 0, o.sr);
            const float b1 = o.beatKind == 0 ? b0 * 0.97f
                                             : genSample (o.beatKind, t, beatPhase, o.freq, o.beatAmp * 0.97f, rngB, 1, o.sr);
            buf.setSample (0, i, b0);
            buf.setSample (1, i, b1);
            if (inCh > 2)
            {
                const float s0 = genSample (o.scKind, t, scPhase, o.freq, o.scAmp, rngS, 0, o.sr);
                buf.setSample (2, i, s0);
                if (inCh > 3)
                {
                    const float s1 = o.scKind == 0 ? s0 * 0.97f
                                                   : genSample (o.scKind, t, scPhase, o.freq, o.scAmp * 0.97f, rngS, 1, o.sr);
                    buf.setSample (3, i, s1);
                }
            }
        }
        sampleIndex += o.blk;
        p.processBlock (buf, midi);
        if (capture != nullptr && capturePos + o.blk <= capture->getNumSamples())
        {
            capture->copyFrom (0, capturePos, buf, 0, 0, o.blk);
            capture->copyFrom (1, capturePos, buf, 1, 0, o.blk);
            capturePos += o.blk;
        }
        if (b >= totalBlocks - measBlocks)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* d = buf.getReadPointer (ch);
                for (int i = 0; i < o.blk; ++i)
                {
                    const float v = d[i];
                    if (std::isnan (v)) { ++nans; continue; }
                    if (std::isinf (v)) { ++infs; continue; }
                    if (v != 0.0f) allZero = false;
                    sumSq += (double) v * v;
                    ++count;
                    peak = juce::jmax (peak, (double) std::abs (v));
                }
            }
        }
    }
    Meas m;
    m.rms = count ? std::sqrt (sumSq / count) : 0.0;
    m.peak = peak;
    m.nanCount = nans;
    m.infCount = infs;
    m.allZero = allZero;
    return m;
}

// Renders and returns the max |out - in| on the MAIN bus over the
// whole render (for bit-exact dry checks). Sidechain gets scAmp of
// scKind (0 amp = silent sidechain).
static double renderMaxDiff (ThroneProcessor& p, const RenderOpts& o, double seconds, int& nanOut)
{
    const int inCh = p.getTotalNumInputChannels();
    const int bufCh = juce::jmax (inCh, 2);
    juce::AudioBuffer<float> buf (bufCh, o.blk);
    juce::AudioBuffer<float> inCopy (2, o.blk);
    juce::MidiBuffer midi;
    double beatPhase = 0, scPhase = 0;
    juce::Random rngB (7), rngS (8);
    double maxDiff = 0.0;
    nanOut = 0;
    long sampleIndex = 0;
    const int totalBlocks = (int) std::ceil (seconds * o.sr / o.blk);
    for (int b = 0; b < totalBlocks; ++b)
    {
        for (int i = 0; i < o.blk; ++i)
        {
            const double t = (double) (sampleIndex + i) / o.sr;
            const float b0 = genSample (o.beatKind, t, beatPhase, o.freq, o.beatAmp, rngB, 0, o.sr);
            const float b1 = o.beatKind == 0 ? b0 * 0.97f
                                             : genSample (o.beatKind, t, beatPhase, o.freq, o.beatAmp * 0.97f, rngB, 1, o.sr);
            buf.setSample (0, i, b0);
            buf.setSample (1, i, b1);
            if (inCh > 2)
            {
                const float s0 = genSample (o.scKind, t, scPhase, o.freq, o.scAmp, rngS, 0, o.sr);
                buf.setSample (2, i, s0);
                if (inCh > 3)
                    buf.setSample (3, i, o.scKind == 0 ? s0 * 0.97f
                                                       : genSample (o.scKind, t, scPhase, o.freq, o.scAmp * 0.97f, rngS, 1, o.sr));
            }
        }
        sampleIndex += o.blk;
        inCopy.copyFrom (0, 0, buf, 0, 0, o.blk);
        inCopy.copyFrom (1, 0, buf, 1, 0, o.blk);
        p.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
        {
            const float* out = buf.getReadPointer (ch);
            const float* in = inCopy.getReadPointer (ch);
            for (int i = 0; i < o.blk; ++i)
            {
                if (std::isnan (out[i])) { ++nanOut; continue; }
                maxDiff = juce::jmax (maxDiff, (double) std::abs (out[i] - in[i]));
            }
        }
    }
    return maxDiff;
}

// RMS of a captured buffer after a bandpass at hz (the carve proof's
// measuring stick), over the second half of the capture.
static double bandRms (const juce::AudioBuffer<float>& capture, float hz, float q, double sr)
{
    juce::AudioBuffer<float> work;
    work.makeCopyOf (capture);
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) capture.getNumSamples(), 2 };
    juce::dsp::IIR::Filter<float> f0, f1;
    auto coeffs = juce::dsp::IIR::Coefficients<float>::makeBandPass (sr, hz, q);
    f0.coefficients = coeffs;
    f1.coefficients = coeffs;
    f0.prepare (spec);
    f1.prepare (spec);
    const int n = capture.getNumSamples();
    auto* d0 = work.getWritePointer (0);
    auto* d1 = work.getWritePointer (1);
    for (int i = 0; i < n; ++i)
    {
        d0[i] = f0.processSample (d0[i]);
        d1[i] = f1.processSample (d1[i]);
    }
    double sum = 0;
    long count = 0;
    for (int ch = 0; ch < 2; ++ch)
    {
        const float* d = work.getReadPointer (ch);
        for (int i = n / 2; i < n; ++i)
        {
            sum += (double) d[i] * (double) d[i];
            ++count;
        }
    }
    return count ? std::sqrt (sum / count) : 0.0;
}

// Side/mid energy ratio (dB) of a captured buffer, second half.
static double sideMidDb (const juce::AudioBuffer<float>& capture)
{
    const int n = capture.getNumSamples();
    const float* d0 = capture.getReadPointer (0);
    const float* d1 = capture.getReadPointer (1);
    double side = 0, mid = 0;
    for (int i = n / 2; i < n; ++i)
    {
        const double m = 0.5 * ((double) d0[i] + (double) d1[i]);
        const double s = 0.5 * ((double) d0[i] - (double) d1[i]);
        mid += m * m;
        side += s * s;
    }
    return 10.0 * std::log10 ((side + 1.0e-12) / (mid + 1.0e-12));
}

static double toDb (double lin) { return lin > 0 ? 20.0 * std::log10 (lin) : -999.0; }

static void savePng (juce::Image& img, const char* path)
{
    juce::File f (path);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, os);
    std::printf ("saved %s (%d x %d)\n", path, img.getWidth(), img.getHeight());
}

//==============================================================================
static int modeRender()
{
    const juce::File outDir ("/home/hatch/workspace/throne-plugin/proof");
    outDir.createDirectory();
    RenderOpts o;
    auto p = makeProc();
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (1200, 600);
    render (*p, o, 1.0);
    render (*p, { 3, 2, 0.0f, 0.0f }, 2.0);   // settle on silence
    juce::MessageManager::getInstance()->runDispatchLoopUntil (1200);
    auto rest = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (rest, "/home/hatch/workspace/throne-plugin/proof/throne_rest.png");

    // Preset box must render its words (baked images): count bright
    // gold pixels inside the box interior - the lettering.
    {
        juce::Image::BitmapData data (rest, juce::Image::BitmapData::readOnly);
        long gold = 0;
        for (int y = 500; y < 580; ++y)
            for (int x = 430; x < 815; ++x)
            {
                const auto c = data.getPixelColour (x, y);
                if (c.getRed() > 150 && c.getGreen() > 100 && c.getBlue() < 120
                    && (int) c.getRed() - (int) c.getBlue() > 70)
                    ++gold;
            }
        std::printf ("[render] preset box gold lettering pixels: %ld %s\n",
                     gold, gold > 1500 ? "OK WORDS RENDER" : "** BOX BLANK? **");
    }

    // Learned state.
    setParam (*p, "learn", 1.0f);
    render (*p, o, 5.0);
    render (*p, { 3, 2, 0.0f, 0.0f }, 1.5);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (800);
    auto learned = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (learned, "/home/hatch/workspace/throne-plugin/proof/throne_learned.png");
    std::printf ("[render] learn status %d\n", p->getLearnStatus());

    // Resize sweep: smallest (50%) and largest (150%).
    for (auto [w, h, name] : { std::tuple { 600, 300, "throne_min.png" },
                               std::tuple { 1800, 900, "throne_max.png" } })
    {
        ed->setSize (w, h);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        savePng (img, (juce::String ("/home/hatch/workspace/throne-plugin/proof/") + name).toRawUTF8());
    }
    return 0;
}

//==============================================================================
static int modeSpecdiff()
{
    // Spectrum containment: same editor, same state - one snapshot
    // with the analyzer bands at the floor (silence), one after hot
    // beat. The pixel diff is EXACTLY the live trace paint (plus the
    // POCKET readout's CARVE line). Every changed pixel must lie
    // inside the printed glass (112,511,299,56) or the readout box
    // (726,201,116,116).
    auto p = makeProc();
    setKnobs (*p, 80.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (1200, 600);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    render (*p, { 3, 2, 0.0f, 0.0f }, 1.5);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (900);
    auto silent = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (silent, "/home/hatch/workspace/throne-plugin/proof/spec_silent.png");

    double done = 0.0;
    while (done < 1.5)
    {
        render (*p, { 3, 2, 0.5f, 0.5f, 128 }, 0.12);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (35);
        done += 0.12;
    }
    auto hot = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (hot, "/home/hatch/workspace/throne-plugin/proof/spec_hot.png");

    juce::Image::BitmapData da (silent, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData db (hot, juce::Image::BitmapData::readOnly);
    // Printed glass (100,503)..(405,568) + 4 px tolerance
    // (fix round 1 re-measure).
    auto inGlass = [] (int x, int y) { return x >= 96 && x <= 409 && y >= 499 && y <= 572; };
    auto inReadout = [] (int x, int y) { return x >= 680 && x <= 830 && y >= 226 && y <= 297; };
    long inCount = 0, outCount = 0;
    for (int y = 0; y < da.height; ++y)
        for (int x = 0; x < da.width; ++x)
        {
            const auto ca = da.getPixelColour (x, y);
            const auto cb = db.getPixelColour (x, y);
            const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                      std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                      std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
            if (d > 24)
            {
                if (inGlass (x, y)) ++inCount;
                else if (! inReadout (x, y)) ++outCount;
            }
        }
    std::printf ("[specdiff] trace pixels inside glass: %ld | changed pixels OUTSIDE glass+readout: %ld %s\n",
                 inCount, outCount,
                 (inCount > 200 && outCount == 0) ? "OK CONTAINED" : "** ESCAPE **");
    std::printf ("[specdiff] bands: ");
    for (int b = 0; b < 8; ++b)
        std::printf ("%.1f ", (double) p->getSpectrumBandDb (b));
    std::printf ("\n");
    return (inCount > 200 && outCount == 0) ? 0 : 1;
}

//==============================================================================
static int modeAbfix()
{
    // A-B proof with REAL mouse events through the editor hit-test,
    // max size, live beat+vocal, in BOTH flows (the Element round-2
    // lesson):
    //  (a) LEARN flow - LEARN lands, click B then A: A must restore
    //      the pre-LEARN sound (knobs + measured audio).
    //  (b) restored session - ab=1 stored, NO A snapshot: opening
    //      the editor must seed A and apply B (reconcileABOnOpen),
    //      so the FIRST click on A switches for real.
    auto feedAudio = [] (ThroneProcessor& p, double seconds)
    {
        double done = 0.0;
        while (done < seconds)
        {
            render (p, { 3, 2, 0.5f, 0.5f, 128 }, 0.12);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (35);
            done += 0.12;
        }
    };
    auto clickAt = [] (juce::AudioProcessorEditor* ed, float designX, float designY)
    {
        const float s = (float) ed->getWidth() / 1200.0f;
        auto editorPt = juce::Point<float> (designX * s, designY * s);
        auto* target = ed->getComponentAt (editorPt);
        if (target == nullptr)
            return juce::String ("<null>");
        auto local = target->getLocalPoint (ed, editorPt);
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        juce::MouseEvent down (src, local, juce::ModifierKeys::leftButtonModifier,
                               1.0f, 0.0f, 0.0f, 0.0f, 0.0f, target, target,
                               juce::Time::getCurrentTime(), local,
                               juce::Time::getCurrentTime(), 1, false);
        juce::MouseEvent up (src, local, juce::ModifierKeys(),
                             0.0f, 0.0f, 0.0f, 0.0f, 0.0f, target, target,
                             juce::Time::getCurrentTime(), local,
                             juce::Time::getCurrentTime(), 1, false);
        target->mouseDown (down);
        target->mouseUp (up);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        return target->getComponentID();
    };
    auto measureRms = [] (ThroneProcessor& p)
    {
        return toDb (render (p, { 3, 2, 0.5f, 0.5f, 128 }, 1.2).rms);
    };
    bool ok = true;

    // ---- (a) LEARN flow -------------------------------------------
    {
        auto p = makeProc (SR, 128);
        setKnobs (*p, 72.0f, 30.0f, 50.0f, 50.0f, 50.0f, 50.0f);
        auto* ed = p->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (1800, 900);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        feedAudio (*p, 1.0);
        const double userDb = measureRms (*p);
        setParam (*p, "learn", 1.0f);
        feedAudio (*p, 5.5);
        const int status = p->getLearnStatus();
        float learned[6];
        getKnobs (*p, learned);
        const double learnedDb = measureRms (*p);
        std::printf ("[abf] (a) LEARN status %d | learned %.1f/%.1f/%.1f/%.1f/%.1f/%.1f @ %.2f dB (user 72/30/50/50/50/50 @ %.2f dB)\n",
                     status, (double) learned[0], (double) learned[1], (double) learned[2],
                     (double) learned[3], (double) learned[4], (double) learned[5],
                     learnedDb, userDb);
        ok = ok && status == 2;

        auto hitB = clickAt (ed, 1035.0f, 521.0f);
        float afterB[6];
        getKnobs (*p, afterB);
        bool bOk = hitB == "abB" && std::abs (getParam (*p, "ab") - 1.0f) < 0.01f;
        for (int i = 0; i < 6; ++i)
            bOk = bOk && std::abs (afterB[i] - learned[i]) < 0.11f;
        std::printf ("[abf] (a) click B -> hit '%s', ab %.0f, pocket %.1f (learned %.1f) %s\n",
                     hitB.toRawUTF8(), (double) getParam (*p, "ab"),
                     (double) afterB[0], (double) learned[0], bOk ? "OK" : "** FAIL **");
        ok = ok && bOk;

        auto hitA = clickAt (ed, 908.0f, 521.0f);
        float afterA[6];
        getKnobs (*p, afterA);
        const double aDb = measureRms (*p);
        const float userVals[6] = { 72.0f, 30.0f, 50.0f, 50.0f, 50.0f, 50.0f };
        bool aOk = hitA == "abA" && std::abs (aDb - userDb) < 0.35;
        for (int i = 0; i < 6; ++i)
            aOk = aOk && std::abs (afterA[i] - userVals[i]) < 0.11f;
        std::printf ("[abf] (a) click A -> hit '%s', ab %.0f, pocket %.1f @ %.2f dB (user %.2f, learned %.2f) %s\n",
                     hitA.toRawUTF8(), (double) getParam (*p, "ab"), (double) afterA[0],
                     aDb, userDb, learnedDb, aOk ? "OK" : "** FAIL **");
        ok = ok && aOk;
    }

    // ---- (b) restored session --------------------------------------
    {
        auto p = makeProc (SR, 128);
        setKnobs (*p, 72.0f, 30.0f, 50.0f, 50.0f, 50.0f, 50.0f);
        setParam (*p, "ab", 1.0f);   // stored state: B selected, no snapshot exists
        auto* ed = p->createEditor();   // reconcile runs in the content constructor
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (1800, 900);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (250);
        float after[6];
        getKnobs (*p, after);
        // B (preset 0, GUTTA Coronation = 55/45/40/45/50/40) must now
        // be the actual sound, with A holding his saved values.
        const float coronation[6] = { 55.0f, 45.0f, 40.0f, 45.0f, 50.0f, 40.0f };
        bool reconOk = std::abs (getParam (*p, "ab") - 1.0f) < 0.01f;
        for (int i = 0; i < 6; ++i)
            reconOk = reconOk && std::abs (after[i] - coronation[i]) < 0.11f;
        std::printf ("[abf] (b) after editor open: ab %.0f, pocket %.1f (B preset 55 expected) %s\n",
                     (double) getParam (*p, "ab"), (double) after[0],
                     reconOk ? "OK" : "** FAIL **");
        ok = ok && reconOk;
        feedAudio (*p, 1.0);
        const double bDb = measureRms (*p);

        auto hitA = clickAt (ed, 908.0f, 521.0f);
        float afterA[6];
        getKnobs (*p, afterA);
        const double aDb = measureRms (*p);
        const float userVals[6] = { 72.0f, 30.0f, 50.0f, 50.0f, 50.0f, 50.0f };
        bool firstOk = hitA == "abA" && std::abs (aDb - bDb) > 0.1;
        for (int i = 0; i < 6; ++i)
            firstOk = firstOk && std::abs (afterA[i] - userVals[i]) < 0.11f;
        std::printf ("[abf] (b) FIRST click A -> hit '%s', ab %.0f, pocket %.1f @ %.2f dB (B was %.2f dB, delta %.2f) %s\n",
                     hitA.toRawUTF8(), (double) getParam (*p, "ab"), (double) afterA[0],
                     aDb, bDb, std::abs (aDb - bDb), firstOk ? "OK" : "** FAIL **");
        ok = ok && firstOk;

        auto hitB = clickAt (ed, 1035.0f, 521.0f);
        float afterB[6];
        getKnobs (*p, afterB);
        bool bOk = hitB == "abB";
        for (int i = 0; i < 6; ++i)
            bOk = bOk && std::abs (afterB[i] - coronation[i]) < 0.11f;
        std::printf ("[abf] (b) click B again -> hit '%s', pocket %.1f %s\n",
                     hitB.toRawUTF8(), (double) afterB[0], bOk ? "OK" : "** FAIL **");
        ok = ok && bOk;
    }

    std::printf ("abfix: %s\n", ok ? "PASS" : "** FAIL **");
    return ok ? 0 : 1;
}

//==============================================================================
static int modeNanprobe()
{
    // NaN-poisoning routes (family lesson): processBlock before
    // prepareToPlay, his 128-sample buffer, extreme sample rates,
    // mono / disabled sidechain, silence after hot programme. Each
    // route: run, then read all 8 spectrum bands and the audio.
    auto bandsFinite = [] (ThroneProcessor& p, const char* tag)
    {
        bool ok = true;
        for (int b = 0; b < 8; ++b)
        {
            const float v = p.getSpectrumBandDb (b);
            if (! std::isfinite (v)) ok = false;
        }
        std::printf ("  => %s: spectrum %s\n", tag, ok ? "FINITE" : "** POISONED **");
        return ok;
    };
    bool allOk = true;
    {   // Route 1: process before prepare (host flush / scan call)
        auto p = makeProcRaw();
        render (*p, { 0, 0, 0.4f, 0.4f, 512, 440.0f }, 0.2);
        p->prepareToPlay (SR, BLK);
        auto m = render (*p, {}, 1.0);
        allOk &= bandsFinite (*p, "pre-prepare-then-prepare");
        allOk &= m.nanCount == 0;
    }
    {   // Route 2: his buffer size, 128 samples
        auto p = makeProc (SR, 128);
        auto m = render (*p, { 3, 2, 0.5f, 0.5f, 128 }, 1.5);
        allOk &= bandsFinite (*p, "block-128");
        allOk &= m.nanCount == 0 && ! m.allZero;
    }
    for (double sr : { 22050.0, 44100.0, 96000.0, 192000.0 })
    {   // Route 3: sample rates
        auto p = makeProc (sr, BLK);
        setKnobs (*p, 70.0f, 60.0f, 50.0f, 50.0f, 60.0f, 50.0f);
        auto m = render (*p, { 3, 2, 0.5f, 0.5f, BLK, 220.0f, sr }, 1.0);
        char tag[32];
        std::snprintf (tag, sizeof tag, "sr-%d", (int) sr);
        allOk &= bandsFinite (*p, tag);
        allOk &= m.nanCount == 0 && ! m.allZero;
    }
    {   // Route 4: mono sidechain
        auto p = makeProc (SR, BLK, 1);
        setKnobs (*p, 80.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        auto m = render (*p, {}, 1.5);
        allOk &= bandsFinite (*p, "mono-sidechain");
        allOk &= m.nanCount == 0 && ! m.allZero;
        std::printf ("  => mono-sidechain carve depth: %.2f dB %s\n",
                     (double) p->getCarveReductionDb(),
                     p->getCarveReductionDb() > 0.5f ? "(carve live)" : "** NO CARVE **");
        allOk &= p->getCarveReductionDb() > 0.5f;
    }
    {   // Route 5: sidechain disabled entirely
        auto p = makeProc (SR, BLK, 0);
        setKnobs (*p, 80.0f, 50.0f, 50.0f, 50.0f, 50.0f, 50.0f);
        auto m = render (*p, {}, 1.5);
        allOk &= bandsFinite (*p, "no-sidechain");
        allOk &= m.nanCount == 0 && ! m.allZero;
    }
    {   // Route 6: silence for a long time after hot programme -
        // bands must FALL to the floor, never hang or go NaN.
        auto p = makeProc();
        render (*p, {}, 2.0);
        render (*p, { 3, 2, 0.0f, 0.0f }, 3.0);
        bool floor = true;
        for (int b = 0; b < 8; ++b)
            if (p->getSpectrumBandDb (b) > -65.0f) floor = false;
        std::printf ("  => paused-after-programme bands at floor: %s\n",
                     floor ? "YES" : "** NO - bands hang **");
        allOk &= bandsFinite (*p, "paused");
        allOk &= floor;
    }
    std::printf ("nanprobe: %s\n", allOk ? "ALL FINITE" : "** FAILURES **");
    return allOk ? 0 : 1;
}

//==============================================================================
// FIX ROUND 1 modes (his LUNA verdict on v1.0.0, 2026-12-04):
//  learnprobe - defect 4: LEARN landings with a realistic gated
//               vocal (phrase gaps) at 128-sample blocks, three
//               vocal/beat balances, plus the no-LEARN stillness
//               sequence and the target-math replication.
//  abglow     - defect 2: A-B glow placement under real mouse
//               move/click events, measured against the PRINTED
//               plates A (854,504,109,34) / B (977,504,116,34).
//  specdiff2  - defect 1: spectrum containment against the PRINTED
//               glass (100,503)..(405,568) at max size, plus a
//               trace-travel metric over 2 s of programme.

// Renders beat (kind 3) + GATED vocal (kind 2 x phrase gate:
// 0.75 s on / 0.45 s off, 25 ms ramps) in 128-sample blocks. When
// sums != nullptr, also accumulates the LEARN-style band energies
// (same BP bank as the processor) over the render, ungated and
// gated on vocal-active blocks (block vocal RMS > -45 dBFS).
struct LearnProbeSums
{
    double scBand[4] {}, mainBand[4] {};
    double scBandG[4] {}, mainBandG[4] {};
    double gateSamples = 0, totalSamples = 0;
};
static void renderGated (ThroneProcessor& p, float beatAmp, float scAmp,
                         double seconds, LearnProbeSums* sums = nullptr)
{
    constexpr int blk = 128;
    juce::AudioBuffer<float> buf (4, blk);
    juce::MidiBuffer midi;
    double bp = 0, sp = 0;
    juce::Random rngB (42), rngS (43);
    long sampleIndex = 0;
    const int totalBlocks = (int) std::ceil (seconds * SR / blk);

    // Analyser bank identical to the processor's LEARN bank.
    static constexpr float centres[4] = { 200.0f, 550.0f, 2500.0f, 7000.0f };
    static constexpr float qs[4] = { 0.6f, 0.6f, 0.5f, 0.5f };
    juce::dsp::IIR::Filter<float> scF[4][2], mnF[4][2];
    if (sums != nullptr)
        for (int b = 0; b < 4; ++b)
            for (int ch = 0; ch < 2; ++ch)
            {
                auto c = juce::dsp::IIR::Coefficients<float>::makeBandPass (SR, centres[b], qs[b]);
                scF[b][ch].coefficients = c;
                mnF[b][ch].coefficients = c;
                scF[b][ch].reset();
                mnF[b][ch].reset();
            }

    auto gateAt = [] (double t)
    {
        const double ph = std::fmod (t, 1.2);
        const double ramp = 0.025;
        if (ph < 0.75 - ramp) return 1.0;
        if (ph < 0.75)        return 0.5 * (1.0 + std::cos (juce::MathConstants<double>::pi * (ph - (0.75 - ramp)) / ramp));
        if (ph < 1.2 - ramp)  return 0.0;
        return 0.5 * (1.0 - std::cos (juce::MathConstants<double>::pi * (ph - (1.2 - ramp)) / ramp));
    };

    for (int b = 0; b < totalBlocks; ++b)
    {
        double scBlockMs = 0.0;
        float beatS[2][128], scS[2][128];
        for (int i = 0; i < blk; ++i)
        {
            const double t = (double) (sampleIndex + i) / SR;
            const float g = (float) gateAt (t);
            beatS[0][i] = genSample (3, t, bp, 220.0f, beatAmp, rngB, 0, SR);
            beatS[1][i] = genSample (3, t, bp, 220.0f, beatAmp * 0.97f, rngB, 1, SR);
            scS[0][i] = genSample (2, t, sp, 220.0f, scAmp, rngS, 0, SR) * g;
            scS[1][i] = genSample (2, t, sp, 220.0f, scAmp * 0.97f, rngS, 1, SR) * g;
            buf.setSample (0, i, beatS[0][i]);
            buf.setSample (1, i, beatS[1][i]);
            buf.setSample (2, i, scS[0][i]);
            buf.setSample (3, i, scS[1][i]);
            scBlockMs += (double) scS[0][i] * scS[0][i] + (double) scS[1][i] * scS[1][i];
        }
        scBlockMs /= (double) (blk * 2);
        if (sums != nullptr)
        {
            const bool active = 10.0 * std::log10 (scBlockMs + 1.0e-12) > -45.0;
            for (int bb = 0; bb < 4; ++bb)
            {
                double sMs = 0.0, mMs = 0.0;
                for (int i = 0; i < blk; ++i)
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float sv = scF[bb][ch].processSample (scS[ch][i]);
                        const float mv = mnF[bb][ch].processSample (beatS[ch][i]);
                        sMs += (double) sv * sv;
                        mMs += (double) mv * mv;
                    }
                sMs /= (double) (blk * 2);
                mMs /= (double) (blk * 2);
                sums->scBand[bb] += sMs * blk;
                sums->mainBand[bb] += mMs * blk;
                if (active)
                {
                    sums->scBandG[bb] += sMs * blk;
                    sums->mainBandG[bb] += mMs * blk;
                }
            }
            if (active) sums->gateSamples += blk;
            sums->totalSamples += blk;
        }
        sampleIndex += blk;
        p.processBlock (buf, midi);
    }
}

static int modeLearnprobe()
{
    std::printf ("=== LEARNPROBE (128-sample blocks, gated vocal, Heavy Crown anchor) ===\n");
    struct Case { const char* name; float beatAmp, scAmp; };
    const Case cases[3] = { { "BALANCED", 0.50f, 0.50f },
                            { "BURIED  ", 0.50f, 0.18f },
                            { "ON-TOP  ", 0.50f, 0.85f } };
    bool ok = true;
    // Two anchors: Heavy Crown (his LUNA setup - hot start, the
    // +/-20 absolute cap visibly at work) and Coronation (the
    // default - landings there ARE the raw targets).
    for (int presetIdx = 1; presetIdx >= 0; --presetIdx)
    {
    std::printf ("--- anchor preset %s ---\n", presetIdx == 1 ? "GUTTA Heavy Crown" : "GUTTA Coronation (default)");
    for (const auto& c : cases)
    {
        auto p = makeProc (SR, 128);
        setParam (*p, "preset", (float) presetIdx);
        p->applyPreset (presetIdx);   // the editor route
        float before[6];
        getKnobs (*p, before);
        LearnProbeSums sums;
        setParam (*p, "learn", 1.0f);
        renderGated (*p, c.beatAmp, c.scAmp, 6.0, &sums);
        const int status = p->getLearnStatus();
        float after[6];
        getKnobs (*p, after);
        auto bandDb = [] (double s, double n) { return 10.0 * std::log10 (juce::jmax (s / n, 1.0e-12)); };
        const double ratioU = bandDb (sums.scBand[2], sums.totalSamples)
                            - bandDb (sums.mainBand[2], sums.totalSamples);
        const double ratioG = sums.gateSamples > 0
            ? bandDb (sums.scBandG[2], sums.gateSamples) - bandDb (sums.mainBandG[2], sums.gateSamples)
            : ratioU;
        const double oldTarget = juce::jlimit (15.0, 90.0, 58.0 - ratioU * 3.5);
        std::printf ("[%s] anchor POCKET %.0f | presRatio ungated %.1f dB (old target %.0f) | gated %.1f dB (gate %.0f%%)\n",
                     c.name, (double) before[0], ratioU, oldTarget, ratioG,
                     100.0 * sums.gateSamples / juce::jmax (1.0, sums.totalSamples));
        std::printf ("[%s] status %d | landed: pocket %.1f knock %.1f glue %.1f space %.1f air %.1f ride %.1f\n",
                     c.name, status, (double) after[0], (double) after[1], (double) after[2],
                     (double) after[3], (double) after[4], (double) after[5]);
        ok = ok && status == 2;
    }
    }

    // No-LEARN stillness: fresh insert, sidechain live, 10 s of
    // programme - NO knob may move without an explicit action.
    {
        auto p = makeProc (SR, 128);
        setParam (*p, "preset", 1.0f);
        p->applyPreset (1);
        float before[6];
        getKnobs (*p, before);
        bool still = true;
        for (int s = 0; s < 10; ++s)
        {
            renderGated (*p, 0.5f, 0.5f, 1.0);
            float now[6];
            getKnobs (*p, now);
            for (int i = 0; i < 6; ++i)
                if (std::abs (now[i] - before[i]) > 0.01f) still = false;
        }
        std::printf ("[stillness] 10 s sidechain-live, no LEARN: knobs %s\n",
                     still ? "UNMOVED OK" : "** MOVED ON THEIR OWN **");
        ok = ok && still;
    }
    std::printf ("learnprobe: %s\n", ok ? "DONE" : "** ISSUES **");
    return ok ? 0 : 1;
}

//==============================================================================
static int modeAbglow()
{
    // A-B glow placement: real mouse moves + clicks through the
    // editor hit-test at max size (1800x900, scale 1.5). For every
    // capture, the live paint is isolated by diffing against the
    // pure face at the same scale; the bright-gold glow must sit
    // exactly on the ACTIVE printed plate and nowhere else.
    const juce::Rectangle<int> plateA (854, 504, 109, 34), plateB (977, 504, 116, 34);
    auto p = makeProc (SR, 128);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (1800, 900);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (250);

    juce::Image faceImg = juce::ImageFileFormat::loadFrom (ThroneFaceData::throneFaceRest,
                                                           ThroneFaceData::throneFaceRestSize);
    juce::Image faceBig (juce::Image::RGB, 1800, 900, true);
    {
        juce::Graphics g (faceBig);
        g.drawImage (faceImg, juce::Rectangle<float> (0, 0, 1800, 900),
                     juce::RectanglePlacement::stretchToFit, false);
    }

    auto snap = [&] (const char* name)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        savePng (img, (juce::String ("/home/hatch/workspace/throne-plugin/fix-round1/abglow_")
                       + name + ".png").toRawUTF8());
        return img;
    };
    // Bright-gold live pixels: render much brighter than the face
    // AND gold-dominant (the active fill + border + bar).
    auto glowStats = [&] (const juce::Image& img, juce::Rectangle<int> plateDesign,
                          long& count, juce::Rectangle<int>& bbox)
    {
        juce::Image::BitmapData da (faceBig, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData db (img, juce::Image::BitmapData::readOnly);
        auto r = plateDesign.toFloat().transformedBy (juce::AffineTransform::scale (1.5f)).getSmallestIntegerContainer();
        count = 0;
        bbox = {};
        bool first = true;
        for (int y = r.getY(); y < r.getBottom(); ++y)
            for (int x = r.getX(); x < r.getRight(); ++x)
            {
                const auto cf = da.getPixelColour (x, y);
                const auto cr = db.getPixelColour (x, y);
                const int lift = (int) cr.getRed() + (int) cr.getGreen()
                               - ((int) cf.getRed() + (int) cf.getGreen());
                const bool goldLive = cr.getRed() > 170 && cr.getGreen() > 120
                                      && (int) cr.getRed() - (int) cr.getBlue() > 70 && lift > 60;
                if (goldLive)
                {
                    ++count;
                    auto pt = juce::Rectangle<int> (x, y, 1, 1);
                    bbox = first ? pt : bbox.getUnion (pt);
                    first = false;
                }
            }
    };
    auto plateMean = [&] (const juce::Image& img, juce::Rectangle<int> plateDesign)
    {
        juce::Image::BitmapData db (img, juce::Image::BitmapData::readOnly);
        auto r = plateDesign.toFloat().transformedBy (juce::AffineTransform::scale (1.5f)).getSmallestIntegerContainer();
        double sum = 0;
        long n = 0;
        for (int y = r.getY() + 4; y < r.getBottom() - 4; ++y)
            for (int x = r.getX() + 4; x < r.getRight() - 4; ++x)
            {
                const auto c = db.getPixelColour (x, y);
                sum += 0.299 * c.getRed() + 0.587 * c.getGreen() + 0.114 * c.getBlue();
                ++n;
            }
        return n ? sum / n : 0.0;
    };
    auto moveTo = [&] (float designX, float designY)
    {
        const float s = (float) ed->getWidth() / 1200.0f;
        auto pt = juce::Point<float> (designX * s, designY * s);
        auto* target = ed->getComponentAt (pt);
        if (target == nullptr) return;
        auto local = target->getLocalPoint (ed, pt);
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        juce::MouseEvent ev (src, local, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                             target, target, juce::Time::getCurrentTime(), local,
                             juce::Time::getCurrentTime(), 0, false);
        target->mouseEnter (ev);
        target->mouseMove (ev);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (80);
    };
    auto clickAt = [&] (float designX, float designY)
    {
        const float s = (float) ed->getWidth() / 1200.0f;
        auto pt = juce::Point<float> (designX * s, designY * s);
        auto* target = ed->getComponentAt (pt);
        if (target == nullptr) return juce::String ("<null>");
        auto local = target->getLocalPoint (ed, pt);
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        juce::MouseEvent down (src, local, juce::ModifierKeys::leftButtonModifier,
                               1.0f, 0.0f, 0.0f, 0.0f, 0.0f, target, target,
                               juce::Time::getCurrentTime(), local,
                               juce::Time::getCurrentTime(), 1, false);
        juce::MouseEvent up (src, local, juce::ModifierKeys(),
                             0.0f, 0.0f, 0.0f, 0.0f, 0.0f, target, target,
                             juce::Time::getCurrentTime(), local,
                             juce::Time::getCurrentTime(), 1, false);
        target->mouseDown (down);
        target->mouseUp (up);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        return target->getComponentID();
    };
    auto report = [&] (const char* tag, const juce::Image& img, int activeSide)
    {
        long cA = 0, cB = 0;
        juce::Rectangle<int> bA, bB;
        glowStats (img, plateA, cA, bA);
        glowStats (img, plateB, cB, bB);
        const double meanA = plateMean (img, plateA), meanB = plateMean (img, plateB);
        std::printf ("[abglow] %-10s active %c | glow px A %ld B %ld | mean lum A %.0f B %.0f | glowA bbox %d,%d %dx%d | glowB bbox %d,%d %dx%d\n",
                     tag, activeSide == 0 ? 'A' : 'B', cA, cB, meanA, meanB,
                     bA.getX(), bA.getY(), bA.getWidth(), bA.getHeight(),
                     bB.getX(), bB.getY(), bB.getWidth(), bB.getHeight());
    };

    report ("initial", snap ("initial"), 0);
    moveTo (908.0f, 521.0f);
    report ("hoverA", snap ("hoverA"), 0);
    moveTo (1035.0f, 521.0f);
    report ("hoverB", snap ("hoverB"), 0);
    auto hit = clickAt (1035.0f, 521.0f);
    std::printf ("[abglow] click B hit '%s', ab param %.0f\n", hit.toRawUTF8(),
                 (double) getParam (*p, "ab"));
    report ("clickB", snap ("clickB"), 1);
    moveTo (908.0f, 521.0f);
    report ("hoverA2", snap ("hoverA2"), 1);
    hit = clickAt (908.0f, 521.0f);
    std::printf ("[abglow] click A hit '%s', ab param %.0f\n", hit.toRawUTF8(),
                 (double) getParam (*p, "ab"));
    report ("clickA", snap ("clickA"), 0);
    std::printf ("abglow: DONE\n");
    return 0;
}

//==============================================================================
static int modeSpecdiff2()
{
    // Containment against the PRINTED glass (100,503)..(405,568)
    // at MAX size (1800x900), hot vs silent diff inside the whole
    // analyzer panel region, + trace travel over 2 s of programme.
    auto p = makeProc (SR, 128);
    setKnobs (*p, 80.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (1800, 900);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    render (*p, { 3, 2, 0.0f, 0.0f, 128 }, 1.5);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (900);
    auto silent = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (silent, "/home/hatch/workspace/throne-plugin/fix-round1/spec2_silent.png");

    // Printed glass at render scale 1.5: (150,754)..(608,852).
    auto inGlass = [] (int x, int y) { return x >= 150 && x <= 608 && y >= 754 && y <= 852; };
    std::vector<juce::Image> frames;
    double done = 0.0;
    while (done < 2.0)
    {
        render (*p, { 3, 2, 0.5f, 0.5f, 128 }, 0.12);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (35);
        done += 0.12;
        if (frames.size() < 8 && done > 0.3 * (double) (frames.size() + 1))
            frames.push_back (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f));
    }
    auto hot = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (hot, "/home/hatch/workspace/throne-plugin/fix-round1/spec2_hot.png");
    frames.push_back (hot);

    juce::Image::BitmapData ds (silent, juce::Image::BitmapData::readOnly);
    long inCount = 0, outCount = 0;
    int outMinX = 1 << 30, outMaxX = -1, outMinY = 1 << 30, outMaxY = -1;
    {
        juce::Image::BitmapData dh (hot, juce::Image::BitmapData::readOnly);
        // Analyzer panel region at render scale: design (85,480)..(430,600).
        for (int y = 720; y < 900; ++y)
            for (int x = 127; x < 645; ++x)
            {
                const auto ca = ds.getPixelColour (x, y);
                const auto cb = dh.getPixelColour (x, y);
                const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                          std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                          std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                if (d > 24)
                {
                    if (inGlass (x, y)) ++inCount;
                    else
                    {
                        ++outCount;
                        outMinX = juce::jmin (outMinX, x); outMaxX = juce::jmax (outMaxX, x);
                        outMinY = juce::jmin (outMinY, y); outMaxY = juce::jmax (outMaxY, y);
                    }
                }
            }
    }
    std::printf ("[spec2] trace px inside printed glass: %ld | OUTSIDE: %ld", inCount, outCount);
    if (outCount > 0)
        std::printf (" (design x %.0f..%.0f, y %.0f..%.0f)", outMinX / 1.5, outMaxX / 1.5, outMinY / 1.5, outMaxY / 1.5);
    std::printf ("\n");

    // Trace travel: vertical centroid + span of the trace pixels
    // inside the glass, per snapshot.
    double prevCentroid = -1;
    double maxStep = 0, spanLo = 1e9, spanHi = -1e9;
    for (auto& fr : frames)
    {
        juce::Image::BitmapData df (fr, juce::Image::BitmapData::readOnly);
        double sumY = 0;
        long n = 0;
        int top = 1 << 30, bot = -1;
        for (int y = 754; y <= 852; ++y)
            for (int x = 150; x <= 608; ++x)
            {
                const auto ca = ds.getPixelColour (x, y);
                const auto cb = df.getPixelColour (x, y);
                const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                          std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                          std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                if (d > 24)
                {
                    sumY += y;
                    ++n;
                    top = juce::jmin (top, y);
                    bot = juce::jmax (bot, y);
                }
            }
        if (n > 50)
        {
            const double cent = sumY / n / 1.5;   // design px
            if (prevCentroid > 0) maxStep = juce::jmax (maxStep, std::abs (cent - prevCentroid));
            prevCentroid = cent;
            spanLo = juce::jmin (spanLo, top / 1.5);
            spanHi = juce::jmax (spanHi, bot / 1.5);
            std::printf ("[spec2] frame: trace centroid y %.1f (design), span %.0f..%.0f\n",
                         cent, top / 1.5, bot / 1.5);
        }
    }
    std::printf ("[spec2] trace vertical travel: overall span %.0f..%.0f design (glass 503..568), max centroid step %.1f px\n",
                 spanLo, spanHi, maxStep);
    std::printf ("specdiff2: %s\n", (inCount > 200 && outCount == 0) ? "CONTAINED" : "** CHECK **");
    return 0;
}

//==============================================================================
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;

    if (argc > 1 && std::string (argv[1]) == "render")   return modeRender();
    if (argc > 1 && std::string (argv[1]) == "specdiff") return modeSpecdiff();
    if (argc > 1 && std::string (argv[1]) == "abfix")    return modeAbfix();
    if (argc > 1 && std::string (argv[1]) == "nanprobe") return modeNanprobe();
    if (argc > 1 && std::string (argv[1]) == "learnprobe") return modeLearnprobe();
    if (argc > 1 && std::string (argv[1]) == "abglow")     return modeAbglow();
    if (argc > 1 && std::string (argv[1]) == "specdiff2")  return modeSpecdiff2();

    std::printf ("=== GUTTA THRONE AUDIO HARNESS (SR 48000, block 512 unless noted) ===\n\n");
    int failures = 0;
    auto report = [&failures] (bool ok) { if (! ok) ++failures; return ok; };

    // (a) 60 s stability on programme + vocal, Coronation settings.
    {
        auto p = makeProc();
        setKnobs (*p, 55.0f, 45.0f, 40.0f, 45.0f, 50.0f, 40.0f);
        juce::AudioBuffer<float> buf (4, BLK);
        juce::MidiBuffer midi;
        double bp = 0, sp = 0;
        juce::Random rngB (99), rngS (98);
        long sampleIndex = 0;
        int nans = 0, infs = 0;
        double sumSq = 0;
        long count = 0;
        const int totalBlocks = (int) (60.0 * SR / BLK);
        const int measFrom = totalBlocks - (int) (5.0 * SR / BLK);
        for (int b = 0; b < totalBlocks; ++b)
        {
            for (int i = 0; i < BLK; ++i)
            {
                const double t = (double) (sampleIndex + i) / SR;
                buf.setSample (0, i, genSample (3, t, bp, 220.0f, 0.6f, rngB, 0, SR));
                buf.setSample (1, i, genSample (3, t, bp, 220.0f, 0.58f, rngB, 1, SR));
                buf.setSample (2, i, genSample (2, t, sp, 220.0f, 0.55f, rngS, 0, SR));
                buf.setSample (3, i, genSample (2, t, sp, 220.0f, 0.53f, rngS, 1, SR));
            }
            sampleIndex += BLK;
            p->processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* d = buf.getReadPointer (ch);
                for (int i = 0; i < BLK; ++i)
                {
                    if (std::isnan (d[i])) ++nans;
                    else if (std::isinf (d[i])) ++infs;
                    else if (b >= measFrom) { sumSq += (double) d[i] * d[i]; ++count; }
                }
            }
        }
        const double rms = count ? std::sqrt (sumSq / count) : 0.0;
        std::printf ("[a] 60s beat+vocal @ Coronation: NaN %d Inf %d | last-5s RMS %.4f (%.1f dB) %s\n",
                     nans, infs, rms, toDb (rms),
                     report (nans == 0 && infs == 0 && rms > 0.01) ? "OK" : "** FAIL **");
    }

    // (b) THE CARVE PROOF: with a vocal on the sidechain, the beat's
    // presence band drops vs a silent sidechain; with a silent
    // sidechain the POCKET stage is bit-exact; the sidechain itself
    // is never heard.
    {
        RenderOpts o;
        o.beatAmp = 0.5f;
        const int capSamples = (int) (4.0 * SR);
        juce::AudioBuffer<float> capSilent (2, capSamples), capVocal (2, capSamples);

        auto pA = makeProc();
        setKnobs (*pA, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        render (*pA, { 3, 2, 0.5f, 0.0f }, 4.0, &capSilent);
        auto pB = makeProc();
        setKnobs (*pB, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        render (*pB, { 3, 2, 0.5f, 0.55f }, 4.0, &capVocal);

        const double presSilent = bandRms (capSilent, 2500.0f, 0.5f, SR);
        const double presVocal = bandRms (capVocal, 2500.0f, 0.5f, SR);
        const double dropDb = toDb (presSilent) - toDb (presVocal);
        std::printf ("[b1] carve: presence RMS silent-sc %.4f (%.2f dB) -> vocal-sc %.4f (%.2f dB) | drop %.2f dB | carve meter %.2f dB %s\n",
                     presSilent, toDb (presSilent), presVocal, toDb (presVocal), dropDb,
                     (double) pB->getCarveReductionDb(),
                     report (dropDb > 1.5 && pB->getCarveReductionDb() > 1.0f) ? "OK" : "** NO CARVE **");

        int nans = 0;
        auto pC = makeProc();
        setKnobs (*pC, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        const double diff = renderMaxDiff (*pC, { 3, 2, 0.5f, 0.0f }, 3.0, nans);
        std::printf ("[b2] POCKET=100, silent sidechain: max |out-in| = %.9f over 3s, NaN %d %s\n",
                     diff, nans,
                     report (diff == 0.0 && nans == 0) ? "OK BIT-IDENTICAL" : "** CARVE LEAKS **");

        auto pD = makeProc();
        setKnobs (*pD, 100.0f, 50.0f, 50.0f, 50.0f, 50.0f, 50.0f);
        auto mD = render (*pD, { 3, 2, 0.0f, 0.8f }, 2.0);
        std::printf ("[b3] beat silent, vocal loud on sidechain: output allZero %d, peak %.6f %s\n",
                     (int) mD.allZero, mD.peak,
                     report (mD.allZero && mD.peak == 0.0) ? "OK SIDECHAIN NEVER HEARD" : "** SIDECHAIN LEAK **");
    }

    // (c) Per-control measurement.
    {
        std::printf ("[c] control sweeps:\n");
        // KNOCK: low-band (150 Hz) energy of the output on programme.
        const int capSamples = (int) (4.0 * SR);
        juce::AudioBuffer<float> capK0 (2, capSamples), capK1 (2, capSamples);
        auto pK0 = makeProc(); setKnobs (*pK0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        render (*pK0, { 3, 2, 0.5f, 0.0f }, 4.0, &capK0);
        auto pK1 = makeProc(); setKnobs (*pK1, 0.0f, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        render (*pK1, { 3, 2, 0.5f, 0.0f }, 4.0, &capK1);
        const double kDelta = toDb (bandRms (capK1, 150.0f, 0.7f, SR))
                            - toDb (bandRms (capK0, 150.0f, 0.7f, SR));
        std::printf ("    KNOCK  0 -> 100: low-band delta %+0.2f dB %s\n", kDelta,
                     report (kDelta > 0.4) ? "OK" : "** NO CHANGE **");

        // GLUE: crest factor (peak - RMS) of the output shrinks.
        // Amp 0.35 keeps the final limiter out of BOTH paths, so the
        // crest change measured is the compressor's own work.
        auto pG0 = makeProc(); setKnobs (*pG0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        auto mG0 = render (*pG0, { 3, 2, 0.35f, 0.0f }, 3.0);
        auto pG1 = makeProc(); setKnobs (*pG1, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, 0.0f);
        auto mG1 = render (*pG1, { 3, 2, 0.35f, 0.0f }, 3.0);
        const double crest0 = toDb (mG0.peak) - toDb (mG0.rms);
        const double crest1 = toDb (mG1.peak) - toDb (mG1.rms);
        std::printf ("    GLUE   0 -> 100: crest %.2f -> %.2f dB | RMS %.2f -> %.2f dB | GR meter %.2f dB %s\n",
                     crest0, crest1, toDb (mG0.rms), toDb (mG1.rms), (double) pG1->getGainReductionDb(),
                     report (crest1 < crest0 - 0.3 && pG1->getGainReductionDb() > 0.1f) ? "OK" : "** NO CHANGE **");

        // SPACE: side/mid ratio of the output grows.
        juce::AudioBuffer<float> capS0 (2, capSamples), capS1 (2, capSamples);
        auto pS0 = makeProc(); setKnobs (*pS0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        render (*pS0, { 3, 2, 0.5f, 0.0f }, 4.0, &capS0);
        auto pS1 = makeProc(); setKnobs (*pS1, 0.0f, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f);
        render (*pS1, { 3, 2, 0.5f, 0.0f }, 4.0, &capS1);
        const double sDelta = sideMidDb (capS1) - sideMidDb (capS0);
        std::printf ("    SPACE  0 -> 100: side/mid delta %+0.2f dB %s\n", sDelta,
                     report (sDelta > 1.0) ? "OK" : "** NO CHANGE **");

        // AIR: air-band (7 kHz) energy of the output grows.
        juce::AudioBuffer<float> capA0 (2, capSamples), capA1 (2, capSamples);
        auto pA0 = makeProc(); setKnobs (*pA0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        render (*pA0, { 3, 2, 0.5f, 0.0f }, 4.0, &capA0);
        auto pA1 = makeProc(); setKnobs (*pA1, 0.0f, 0.0f, 0.0f, 0.0f, 100.0f, 0.0f);
        render (*pA1, { 3, 2, 0.5f, 0.0f }, 4.0, &capA1);
        const double aDelta = toDb (bandRms (capA1, 7000.0f, 0.7f, SR))
                            - toDb (bandRms (capA0, 7000.0f, 0.7f, SR));
        std::printf ("    AIR    0 -> 100: air-band delta %+0.2f dB %s\n", aDelta,
                     report (aDelta > 0.8) ? "OK" : "** NO CHANGE **");

        // RIDE: a beat alternating loud/quiet in 4 s phrases comes
        // out steadier with RIDE up. RIDE is a SLOW rider by design,
        // so the honest measurement is steady-state: the level of
        // the LAST 1 s of each 4 s section (after the follower has
        // settled), spread across the sections from t = 8 s on.
        // Amps straddle the -16 dBFS ride target: loud sections sit
        // above it (pulled down), quiet below it (lifted, cap +3).
        auto rideSpread = [] (float ride)
        {
            auto p = makeProc();
            setKnobs (*p, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, ride);
            juce::AudioBuffer<float> buf (4, BLK);
            juce::MidiBuffer midi;
            double bp = 0, sp = 0;
            juce::Random rngB (3), rngS (4);
            double sectionSq[8] = {};
            long sectionCount[8] = {};
            long sampleIndex = 0;
            const int totalBlocks = (int) (32.0 * SR / BLK);
            for (int b = 0; b < totalBlocks; ++b)
            {
                const double tBlock = (double) sampleIndex / SR;
                const float amp = (std::fmod (tBlock, 8.0) < 4.0) ? 0.85f : 0.22f;
                for (int i = 0; i < BLK; ++i)
                {
                    const double t = (double) (sampleIndex + i) / SR;
                    buf.setSample (0, i, genSample (3, t, bp, 220.0f, amp, rngB, 0, SR));
                    buf.setSample (1, i, genSample (3, t, bp, 220.0f, amp * 0.97f, rngB, 1, SR));
                    buf.setSample (2, i, 0.0f);
                    buf.setSample (3, i, 0.0f);
                }
                sampleIndex += BLK;
                p->processBlock (buf, midi);
                const int section = (int) (tBlock / 4.0);
                const double tInSection = tBlock - (double) section * 4.0;
                if (section >= 2 && section < 8 && tInSection >= 3.0)
                {
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float* d = buf.getReadPointer (ch);
                        for (int i = 0; i < BLK; ++i)
                        {
                            sectionSq[section] += (double) d[i] * (double) d[i];
                            ++sectionCount[section];
                        }
                    }
                }
            }
            double lo = 1.0e9, hi = -1.0e9;
            for (int sIdx = 2; sIdx < 8; ++sIdx)
            {
                if (sectionCount[sIdx] == 0) continue;
                const double db = 10.0 * std::log10 (sectionSq[sIdx] / sectionCount[sIdx] + 1.0e-12);
                lo = juce::jmin (lo, db);
                hi = juce::jmax (hi, db);
            }
            return hi - lo;
        };
        const double spread0 = rideSpread (0.0f);
        const double spread1 = rideSpread (100.0f);
        std::printf ("    RIDE   0 -> 100: steady-state section spread %.2f -> %.2f dB %s\n",
                     spread0, spread1,
                     report (spread1 < spread0 - 1.5) ? "OK" : "** NO CHANGE **");
    }

    // (d) Limiter ceiling with a hot signal and everything maxed.
    {
        auto p = makeProc();
        setKnobs (*p, 100.0f, 100.0f, 100.0f, 100.0f, 100.0f, 100.0f);
        auto m = render (*p, { 0, 2, 1.8f, 0.8f }, 2.0);
        std::printf ("[d] limiter, hot sine amp1.8 + vocal + all maxed: peak %.4f (%.3f dBFS) NaN %d %s\n",
                     m.peak, toDb (m.peak), m.nanCount,
                     report (m.peak <= 0.8913 && m.nanCount == 0) ? "OK <= -1 dBFS" : "** OVER CEILING **");
    }

    // (e) Dry standards: all knobs 0 = bit-identical; BYPASS =
    // bit-identical even with the knobs up.
    {
        auto p = makeProc();
        setKnobs (*p, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        int nans = 0;
        const double diff = renderMaxDiff (*p, { 3, 2, 0.5f, 0.6f }, 3.0, nans);
        std::printf ("[e1] all knobs 0 dry (vocal on sidechain): max |out-in| = %.9f, NaN %d %s\n",
                     diff, nans,
                     report (diff == 0.0 && nans == 0) ? "OK BIT-IDENTICAL" : "** NOT DRY **");

        auto p2 = makeProc();
        setKnobs (*p2, 85.0f, 70.0f, 60.0f, 50.0f, 60.0f, 50.0f);
        setParam (*p2, "bypass", 1.0f);
        int nans2 = 0;
        const double diff2 = renderMaxDiff (*p2, { 3, 2, 0.5f, 0.6f }, 2.0, nans2);
        std::printf ("[e2] BYPASS dry: max |out-in| = %.9f, NaN %d %s\n",
                     diff2, nans2,
                     report (diff2 == 0.0 && nans2 == 0) ? "OK BIT-IDENTICAL" : "** NOT DRY **");
    }

    // (f) Two instances share no state.
    {
        auto pA = makeProc(); setKnobs (*pA, 90.0f, 60.0f, 50.0f, 50.0f, 50.0f, 50.0f);
        auto pB = makeProc(); setKnobs (*pB, 10.0f, 20.0f, 20.0f, 20.0f, 20.0f, 20.0f);
        render (*pA, {}, 1.0);
        render (*pB, {}, 1.0);
        auto mA = render (*pA, {}, 1.5);
        auto mB = render (*pB, {}, 1.5);
        const float bKnockBefore = getParam (*pB, "knock");
        setParam (*pA, "knock", 5.0f);
        const float bKnockAfter = getParam (*pB, "knock");
        std::printf ("[f] two instances: A(pocket90) %.2f dB vs B(pocket10) %.2f dB (diff %.2f) | B.knock %.1f -> %.1f after A.knock moved %s\n",
                     toDb (mA.rms), toDb (mB.rms), std::abs (toDb (mA.rms) - toDb (mB.rms)),
                     (double) bKnockBefore, (double) bKnockAfter,
                     report (std::abs (toDb (mA.rms) - toDb (mB.rms)) > 0.1 && bKnockBefore == bKnockAfter)
                         ? "OK" : "** SHARED STATE? **");
    }

    // (g) LEARN lands, moves the knobs, and respects the ABSOLUTE
    // caps: every knob within +/-20 of its value when LEARN was
    // pressed.
    {
        auto p = makeProc();
        setKnobs (*p, 30.0f, 50.0f, 50.0f, 50.0f, 50.0f, 50.0f);
        float before[6];
        getKnobs (*p, before);
        setParam (*p, "learn", 1.0f);
        render (*p, {}, 6.0);
        const int status = p->getLearnStatus();
        render (*p, {}, 1.0);   // let the glide land
        float after[6];
        getKnobs (*p, after);
        float worst = 0.0f;
        bool moved = false;
        for (int i = 0; i < 6; ++i)
        {
            worst = juce::jmax (worst, std::abs (after[i] - before[i]));
            if (std::abs (after[i] - before[i]) > 0.5f) moved = true;
        }
        std::printf ("[g] LEARN: status %d (want 2) | measured vocal %.2f LUFS | pocket %.1f -> %.1f, knock %.1f -> %.1f | worst move %.1f pts %s\n",
                     status, (double) p->getLearnMeasuredLufs(),
                     (double) before[0], (double) after[0], (double) before[1], (double) after[1],
                     (double) worst,
                     report (status == 2 && moved && worst <= 20.01f) ? "OK" : "** LEARN FAILED **");
    }

    // (g2) LEARN x5 repeated presses: caps are ABSOLUTE from each
    // press - no press may move any knob more than 20 from where it
    // sat when that press started, so stacking is impossible.
    {
        auto p = makeProc();
        setKnobs (*p, 50.0f, 50.0f, 50.0f, 50.0f, 50.0f, 50.0f);
        bool allOk = true;
        for (int press = 0; press < 5; ++press)
        {
            float before[6];
            getKnobs (*p, before);
            setParam (*p, "learn", 1.0f);
            // One short render first so the rising edge lands inside
            // processBlock and the status flips to 1 (learning) -
            // otherwise the poll below can read the PREVIOUS press's
            // stale "finished" status and fake a 0.00 s finish.
            render (*p, {}, 0.25);
            const bool startedOk = p->getLearnStatus() == 1;
            double elapsed = 0.25;
            int status = p->getLearnStatus();
            while (status != 2 && elapsed < 8.0)
            {
                render (*p, {}, 0.25);
                elapsed += 0.25;
                status = p->getLearnStatus();
            }
            render (*p, {}, 1.0);   // glide lands
            float after[6];
            getKnobs (*p, after);
            float worst = 0.0f;
            for (int i = 0; i < 6; ++i)
                worst = juce::jmax (worst, std::abs (after[i] - before[i]));
            const bool pressOk = startedOk && status == 2 && elapsed <= 4.5 && worst <= 20.01f;
            allOk = allOk && pressOk;
            std::printf ("[g2] press %d: finished in %.2fs status %d | pocket %.1f -> %.1f | worst move %.1f pts %s\n",
                         press + 1, elapsed, status, (double) before[0], (double) after[0],
                         (double) worst, pressOk ? "OK" : "** CAP FAIL **");
        }
        std::printf ("[g2] LEARN x5 absolute caps: %s\n", report (allOk) ? "OK" : "** FAIL **");
    }

    // (g3) LEARN with no signal at all: the 10 s no-signal timeout
    // finishes the pass as TOO SHORT (status 3), knobs untouched.
    {
        auto p = makeProc();
        setKnobs (*p, 44.0f, 44.0f, 44.0f, 44.0f, 44.0f, 44.0f);
        setParam (*p, "learn", 1.0f);
        render (*p, { 3, 2, 0.0f, 0.0f }, 11.0);
        const int status = p->getLearnStatus();
        float after[6];
        getKnobs (*p, after);
        std::printf ("[g3] LEARN no-signal timeout: status %d (want 3) | pocket %.1f (want 44) %s\n",
                     status, (double) after[0],
                     report (status == 3 && std::abs (after[0] - 44.0f) < 0.11f) ? "OK" : "** TIMEOUT FAIL **");
    }

    // (h) Presets load and change the sound.
    {
        double rms[5];
        float pockets[5];
        for (int i = 0; i < 5; ++i)
        {
            auto p = makeProc();
            setParam (*p, "preset", (float) i);
            p->applyPreset (i);
            pockets[i] = getParam (*p, "pocket");
            render (*p, {}, 1.0);
            auto m = render (*p, {}, 1.5);
            rms[i] = toDb (m.rms);
        }
        bool distinct = true;
        for (int i = 1; i < 5; ++i)
            if (std::abs (pockets[i] - pockets[0]) < 0.5f && std::abs (rms[i] - rms[0]) < 0.05)
                distinct = false;
        std::printf ("[h] presets RMS dB: Coronation %.2f | Heavy %.2f | Velvet %.2f | War %.2f | Reignin %.2f | pockets %.0f/%.0f/%.0f/%.0f/%.0f %s\n",
                     rms[0], rms[1], rms[2], rms[3], rms[4],
                     (double) pockets[0], (double) pockets[1], (double) pockets[2],
                     (double) pockets[3], (double) pockets[4],
                     report (distinct && std::abs (rms[1] - rms[0]) > 0.1) ? "OK" : "** PRESETS FLAT **");
    }

    // (i) State save/restore round-trips (params + learned crown).
    {
        auto p = makeProc();
        setKnobs (*p, 30.0f, 50.0f, 50.0f, 50.0f, 50.0f, 50.0f);
        setParam (*p, "learn", 1.0f);
        render (*p, {}, 6.0);
        render (*p, {}, 1.0);
        setParam (*p, "knock", 33.0f);
        juce::MemoryBlock state;
        p->getStateInformation (state);

        auto p2 = makeProc();
        p2->setStateInformation (state.getData(), (int) state.getSize());
        float a[6], b[6];
        getKnobs (*p, a);
        getKnobs (*p2, b);
        bool paramsMatch = true;
        for (int i = 0; i < 6; ++i)
            paramsMatch = paramsMatch && std::abs (a[i] - b[i]) < 0.11f;
        const bool statusMatch = p2->getLearnStatus() == 2;
        // Warm both instances up equally before measuring: a DAW
        // restore starts cold, and Throne's slow followers (RIDE's
        // ~1.2 s level follower above all) need a few seconds to
        // reach the same steady state the saved session was in.
        // The claim proven here is "restored = same sound once
        // settled", which is the claim that matters in a session.
        render (*p, {}, 6.0);
        render (*p2, {}, 6.0);
        auto mA = render (*p, {}, 1.5);
        auto mB = render (*p2, {}, 1.5);
        std::printf ("[i] state round-trip: params %s | learned status restored %s (status %d) | RMS %.2f vs %.2f dB %s\n",
                     paramsMatch ? "match" : "MISMATCH",
                     statusMatch ? "yes" : "NO", p2->getLearnStatus(),
                     toDb (mA.rms), toDb (mB.rms),
                     report (paramsMatch && statusMatch && std::abs (toDb (mA.rms) - toDb (mB.rms)) < 0.05)
                         ? "OK" : "** ROUND-TRIP FAIL **");
    }

    // (j) A-B compare at processor level: B recalls the learned
    // sound, A restores the user's.
    {
        auto p = makeProc();
        setKnobs (*p, 30.0f, 50.0f, 50.0f, 50.0f, 50.0f, 50.0f);
        setParam (*p, "learn", 1.0f);
        render (*p, {}, 6.0);
        render (*p, {}, 1.0);
        float learned[6];
        getKnobs (*p, learned);
        setParam (*p, "pocket", 22.0f);   // user tweaks after learning
        p->applyAB (1);                    // B = learned
        float bVals[6];
        getKnobs (*p, bVals);
        p->applyAB (0);                    // A = user's 22
        const float aPocket = getParam (*p, "pocket");
        bool bMatch = true;
        for (int i = 0; i < 6; ++i)
            bMatch = bMatch && std::abs (bVals[i] - learned[i]) < 0.11f;
        std::printf ("[j] A-B: learned pocket %.1f | B recalls %.1f | A restores %.1f %s\n",
                     (double) learned[0], (double) bVals[0], (double) aPocket,
                     report (bMatch && std::abs (aPocket - 22.0f) < 0.11f) ? "OK" : "** A-B FAIL **");
    }

    // (k) Other sample rates / block sizes stay healthy.
    {
        for (double sr : { 44100.0, 96000.0 })
        {
            auto p = makeProc (sr, BLK);
            setKnobs (*p, 60.0f, 50.0f, 50.0f, 50.0f, 50.0f, 50.0f);
            auto m = render (*p, { 3, 2, 0.5f, 0.5f, BLK, 220.0f, sr }, 2.0);
            std::printf ("[k] SR %d: outRMS %.4f peak %.4f allZero %d NaN %d %s\n",
                         (int) sr, m.rms, m.peak, (int) m.allZero, m.nanCount,
                         report (! m.allZero && m.nanCount == 0 && m.peak <= 0.8913) ? "OK" : "** FAIL **");
        }
        for (int bs : { 64, 128, 1024, 4096 })
        {
            auto p = makeProc (SR, bs);
            setKnobs (*p, 60.0f, 50.0f, 50.0f, 50.0f, 50.0f, 50.0f);
            auto m = render (*p, { 3, 2, 0.5f, 0.5f, bs }, 2.0);
            std::printf ("[k] block %5d: outRMS %.4f peak %.4f allZero %d NaN %d %s\n",
                         bs, m.rms, m.peak, (int) m.allZero, m.nanCount,
                         report (! m.allZero && m.nanCount == 0 && m.peak <= 0.8913) ? "OK" : "** FAIL **");
        }
    }

    // (l) Preset swap storm MID-PLAYBACK: cycling all five presets
    // while audio runs must never NaN and never break the ceiling.
    {
        auto p = makeProc();
        juce::AudioBuffer<float> buf (4, BLK);
        juce::MidiBuffer midi;
        double bp = 0, sp = 0;
        juce::Random rngB (5), rngS (6);
        long sampleIndex = 0;
        double peak = 0;
        int nans = 0;
        const int totalBlocks = (int) (6.0 * SR / BLK);
        for (int b = 0; b < totalBlocks; ++b)
        {
            if (b % 47 == 0)
                p->applyPreset ((b / 47) % 5);
            for (int i = 0; i < BLK; ++i)
            {
                const double t = (double) (sampleIndex + i) / SR;
                buf.setSample (0, i, genSample (3, t, bp, 220.0f, 0.7f, rngB, 0, SR));
                buf.setSample (1, i, genSample (3, t, bp, 220.0f, 0.68f, rngB, 1, SR));
                buf.setSample (2, i, genSample (2, t, sp, 220.0f, 0.6f, rngS, 0, SR));
                buf.setSample (3, i, genSample (2, t, sp, 220.0f, 0.58f, rngS, 1, SR));
            }
            sampleIndex += BLK;
            p->processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* d = buf.getReadPointer (ch);
                for (int i = 0; i < BLK; ++i)
                {
                    if (std::isnan (d[i])) ++nans;
                    else peak = juce::jmax (peak, (double) std::abs (d[i]));
                }
            }
        }
        std::printf ("[l] preset swap storm x15 over 6s hot beat+vocal: peak %.4f (%.3f dBFS) NaN %d %s\n",
                     peak, toDb (peak), nans,
                     report (nans == 0 && peak <= 0.8913) ? "OK" : "** SWAP UNSAFE **");
    }

    // (m) Chain survival: 30 s through Throne into a downstream gain
    // stage (x0.9), with a LEARN press, preset swaps, A-B flips and
    // bypass pops fired mid-stream. The downstream stage must never
    // see NaN, never break the ceiling (scaled), and must still be
    // alive in the final 5 s.
    {
        auto p = makeProc();
        setKnobs (*p, 55.0f, 45.0f, 40.0f, 45.0f, 50.0f, 40.0f);
        juce::AudioBuffer<float> buf (4, BLK);
        juce::MidiBuffer midi;
        double bp = 0, sp = 0;
        juce::Random rngB (11), rngS (12);
        long sampleIndex = 0;
        double peak = 0, sumSq = 0;
        long count = 0;
        int nans = 0;
        const int totalBlocks = (int) (30.0 * SR / BLK);
        const int measFrom = totalBlocks - (int) (5.0 * SR / BLK);
        for (int b = 0; b < totalBlocks; ++b)
        {
            if (b == (int) (5.0 * SR / BLK))  setParam (*p, "learn", 1.0f);
            if (b > 0 && b % (int) (4.0 * SR / BLK) == 0)
                p->applyPreset ((b / (int) (4.0 * SR / BLK)) % 5);
            if (b == (int) (12.0 * SR / BLK)) p->applyAB (1);
            if (b == (int) (16.0 * SR / BLK)) p->applyAB (0);
            if (b == (int) (20.0 * SR / BLK)) setParam (*p, "bypass", 1.0f);
            if (b == (int) (22.0 * SR / BLK)) setParam (*p, "bypass", 0.0f);
            for (int i = 0; i < BLK; ++i)
            {
                const double t = (double) (sampleIndex + i) / SR;
                buf.setSample (0, i, genSample (3, t, bp, 220.0f, 0.7f, rngB, 0, SR));
                buf.setSample (1, i, genSample (3, t, bp, 220.0f, 0.68f, rngB, 1, SR));
                buf.setSample (2, i, genSample (2, t, sp, 220.0f, 0.6f, rngS, 0, SR));
                buf.setSample (3, i, genSample (2, t, sp, 220.0f, 0.58f, rngS, 1, SR));
            }
            sampleIndex += BLK;
            p->processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* d = buf.getWritePointer (ch);
                for (int i = 0; i < BLK; ++i)
                {
                    d[i] *= 0.9f;   // the downstream stage
                    if (std::isnan (d[i])) ++nans;
                    else
                    {
                        peak = juce::jmax (peak, (double) std::abs (d[i]));
                        if (b >= measFrom) { sumSq += (double) d[i] * d[i]; ++count; }
                    }
                }
            }
        }
        const double rms = count ? std::sqrt (sumSq / count) : 0.0;
        std::printf ("[m] chain survival 30s (LEARN + swaps + A-B + bypass pops, downstream x0.9): peak %.4f (%.3f dBFS) NaN %d | final-5s downstream RMS %.4f (%.1f dB) %s\n",
                     peak, toDb (peak), nans, rms, toDb (rms),
                     report (nans == 0 && peak <= 0.8913 * 0.9 + 0.001 && rms > 0.01) ? "OK" : "** CHAIN FAIL **");
    }

    std::printf ("\n=== DONE: %d failure(s) ===\n", failures);
    return failures == 0 ? 0 : 1;
}
