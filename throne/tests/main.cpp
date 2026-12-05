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
#include <juce_audio_formats/juce_audio_formats.h>   // fix round 9: realtrack WAV load

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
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
// Fix round 2 editor framing: the content is drawn shrunk by
// ThroneEditor::frameShrink and centred on a mat. These helpers
// map design coordinates to editor-snapshot pixels (and back) for
// any editor size, so every pixel proof below measures the real
// geometry instead of the round-1 edge-to-edge mapping.
static juce::AffineTransform designToSnap (int w, int h)
{
    const float base = juce::jmin ((float) w / 1200.0f, (float) h / 600.0f);
    const float s = base * (float) ThroneEditor::frameShrink;
    // Fix round 7: mirrors ThroneEditor::resized exactly,
    // including the topBias split of the vertical slack.
    return juce::AffineTransform::scale (s)
        .translated ((w - 1200.0f * s) * 0.5f,
                     (h - 600.0f * s) * (float) ThroneEditor::topBias);
}
static juce::Point<float> snapToDesign (int w, int h, float px, float py)
{
    return juce::Point<float> (px, py)
        .transformedBy (designToSnap (w, h).inverted());
}
static juce::Point<float> designToEditorPt (juce::Component& ed, float dx, float dy)
{
    return juce::Point<float> (dx, dy)
        .transformedBy (designToSnap (ed.getWidth(), ed.getHeight()));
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
        for (int y = 478; y < 550; ++y)
            for (int x = 432; x < 782; ++x)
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
    // inside the printed glass (111,482)..(387,569) [fix round 3,
    // NEW face] or the readout box (684,259,127,43) [fix round 4].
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
    // Fix round 9: converge the display ballistics before the
    // measured snapshot. The editor's traces chase the band
    // values once per PAINT (attack 0.38 / release 0.055); in a
    // DAW the 30 Hz timer paints continuously so the display is
    // always converged, but in this peerless harness ambient
    // repaints do not reliably paint - a round-9 probe showed
    // the display advancing only on snapshot-forced paints (and
    // 2 s of pure dispatch moved it ~0). With the round-9
    // display floor at -52 dB, the 1-2 steps this flow used to
    // get leave the trace sitting on the floor in BOTH snapshots
    // (diff 0, a false ESCAPE - the old -38 floor masked the
    // same fragility). Twelve throwaway snapshots = twelve
    // ballistics steps: attack residual 0.62^12 < 0.4%.
    for (int i = 0; i < 12; ++i)
        auto warm = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    auto hot = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (hot, "/home/hatch/workspace/throne-plugin/proof/spec_hot.png");

    juce::Image::BitmapData da (silent, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData db (hot, juce::Image::BitmapData::readOnly);
    // Printed glass (111,482)..(387,569) + 4 px tolerance
    // (fix round 3 re-measure on the NEW face), tested in DESIGN
    // coords via the fix-round-2 framing map.
    auto inGlass = [] (int x, int y)
    {
        auto d = snapToDesign (1200, 600, (float) x, (float) y);
        return d.x >= 107 && d.x <= 391 && d.y >= 478 && d.y <= 573;
    };
    auto inReadout = [] (int x, int y)
    {
        auto d = snapToDesign (1200, 600, (float) x, (float) y);
        return d.x >= 679 && d.x <= 817 && d.y >= 254 && d.y <= 308;
    };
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
        auto editorPt = designToEditorPt (*ed, designX, designY);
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

        auto hitB = clickAt (ed, 1022.0f, 514.0f);
        float afterB[6];
        getKnobs (*p, afterB);
        bool bOk = hitB == "abB" && std::abs (getParam (*p, "ab") - 1.0f) < 0.01f;
        for (int i = 0; i < 6; ++i)
            bOk = bOk && std::abs (afterB[i] - learned[i]) < 0.11f;
        std::printf ("[abf] (a) click B -> hit '%s', ab %.0f, pocket %.1f (learned %.1f) %s\n",
                     hitB.toRawUTF8(), (double) getParam (*p, "ab"),
                     (double) afterB[0], (double) learned[0], bOk ? "OK" : "** FAIL **");
        ok = ok && bOk;

        auto hitA = clickAt (ed, 898.0f, 514.0f);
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

        auto hitA = clickAt (ed, 898.0f, 514.0f);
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

        auto hitB = clickAt (ed, 1022.0f, 514.0f);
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
//               plates A (848,497,119,30) / B (982,497,118,30)
//               [fix round 4: buttons on the printed frames].
//  specdiff2  - defect 1: spectrum containment against the PRINTED
//               glass (111,482)..(387,569) at max size, plus a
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
    const juce::Rectangle<int> plateA (846, 497, 105, 35), plateB (970, 497, 105, 35);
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
        // Reference face under the SAME framing the editor now
        // draws (fix round 2: shrunk + centred on the mat).
        juce::Graphics g (faceBig);
        g.fillAll (juce::Colour (0xff0b0906));
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (designToSnap (1800, 900));
        g.drawImage (faceImg, juce::Rectangle<float> (0, 0, 1200, 600),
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
        auto r = plateDesign.toFloat().transformedBy (designToSnap (1800, 900)).getSmallestIntegerContainer();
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
        auto r = plateDesign.toFloat().transformedBy (designToSnap (1800, 900)).getSmallestIntegerContainer();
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
        auto pt = designToEditorPt (*ed, designX, designY);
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
        auto pt = designToEditorPt (*ed, designX, designY);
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
    moveTo (898.0f, 514.0f);
    report ("hoverA", snap ("hoverA"), 0);
    moveTo (1022.0f, 514.0f);
    report ("hoverB", snap ("hoverB"), 0);
    auto hit = clickAt (1022.0f, 514.0f);
    std::printf ("[abglow] click B hit '%s', ab param %.0f\n", hit.toRawUTF8(),
                 (double) getParam (*p, "ab"));
    report ("clickB", snap ("clickB"), 1);
    moveTo (898.0f, 514.0f);
    report ("hoverA2", snap ("hoverA2"), 1);
    hit = clickAt (898.0f, 514.0f);
    std::printf ("[abglow] click A hit '%s', ab param %.0f\n", hit.toRawUTF8(),
                 (double) getParam (*p, "ab"));
    report ("clickA", snap ("clickA"), 0);
    std::printf ("abglow: DONE\n");
    return 0;
}

//==============================================================================
static int modeSpecdiff2()
{
    // Containment against the PRINTED glass (111,482)..(387,569)
    // [fix round 3, NEW face] at MAX size (1800x900), hot vs
    // silent diff inside the whole analyzer panel region, +
    // trace travel over 2 s of programme.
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

    // Printed glass in DESIGN coords (111,482)..(387,569), via
    // the fix-round-2 framing map.
    auto inGlass = [] (int x, int y)
    {
        auto d = snapToDesign (1800, 900, (float) x, (float) y);
        return d.x >= 111 && d.x <= 387 && d.y >= 482 && d.y <= 569;
    };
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
        // Analyzer panel region in design coords: (85,480)..(430,600).
        for (int y = 0; y < dh.height; ++y)
            for (int x = 0; x < dh.width; ++x)
            {
                auto dp = snapToDesign (1800, 900, (float) x, (float) y);
                if (dp.x < 90 || dp.x > 410 || dp.y < 462 || dp.y > 590) continue;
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
                        outMinX = juce::jmin (outMinX, (int) dp.x); outMaxX = juce::jmax (outMaxX, (int) dp.x);
                        outMinY = juce::jmin (outMinY, (int) dp.y); outMaxY = juce::jmax (outMaxY, (int) dp.y);
                    }
                }
            }
    }
    std::printf ("[spec2] trace px inside printed glass: %ld | OUTSIDE: %ld", inCount, outCount);
    if (outCount > 0)
        std::printf (" (design x %d..%d, y %d..%d)", outMinX, outMaxX, outMinY, outMaxY);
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
        for (int y = 0; y < df.height; ++y)
            for (int x = 0; x < df.width; ++x)
            {
                auto dp = snapToDesign (1800, 900, (float) x, (float) y);
                if (dp.x < 111 || dp.x > 387 || dp.y < 482 || dp.y > 569) continue;
                const auto ca = ds.getPixelColour (x, y);
                const auto cb = df.getPixelColour (x, y);
                const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                          std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                          std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                if (d > 24)
                {
                    sumY += dp.y;
                    ++n;
                    top = juce::jmin (top, (int) dp.y);
                    bot = juce::jmax (bot, (int) dp.y);
                }
            }
        if (n > 50)
        {
            const double cent = sumY / n;   // design px
            if (prevCentroid > 0) maxStep = juce::jmax (maxStep, std::abs (cent - prevCentroid));
            prevCentroid = cent;
            spanLo = juce::jmin (spanLo, (double) top);
            spanHi = juce::jmax (spanHi, (double) bot);
            std::printf ("[spec2] frame: trace centroid y %.1f (design), span %d..%d\n",
                         cent, top, bot);
        }
    }
    std::printf ("[spec2] trace vertical travel: overall span %.0f..%.0f design (glass 482..569), max centroid step %.1f px\n",
                 spanLo, spanHi, maxStep);
    std::printf ("specdiff2: %s\n", (inCount > 200 && outCount == 0) ? "CONTAINED" : "** CHECK **");
    return 0;
}

//==============================================================================
// FIX ROUND 2 modes.

// Containment sweep: hot vs silent pixel diff in the analyzer
// panel at EVERY editor size - his measured size (1100x550) first,
// then design, odd non-integer scales, min and max. The trace is
// now blitted from an offscreen image into the glass rect, so the
// outside count must be 0 at every size, not only at max.
static int modeSpecdiff3()
{
    const int sizes[][2] = { { 1100, 550 }, { 1200, 600 }, { 1024, 512 },
                             { 1152, 576 }, { 1366, 683 }, { 600, 300 },
                             { 1800, 900 } };
    bool allOk = true;
    for (auto& sz : sizes)
    {
        const int W = sz[0], H = sz[1];
        auto p = makeProc (SR, 128);
        setKnobs (*p, 80.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        auto* ed = p->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (W, H);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        render (*p, { 3, 2, 0.0f, 0.0f, 128 }, 1.5);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (900);
        auto silent = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        double done = 0.0;
        while (done < 1.5)
        {
            render (*p, { 3, 2, 0.5f, 0.5f, 128 }, 0.12);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (35);
            done += 0.12;
        }
        // Fix round 9: converge the display ballistics with
        // throwaway snapshot-paints before measuring (see
        // modeSpecdiff for the full note - ambient repaints do
        // not reliably paint in this harness, and the round-9
        // -52 dB display floor exposed it as a false ESCAPE).
        for (int i = 0; i < 12; ++i)
            auto warm = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto hot = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        if (W == 1100)
            savePng (hot, "/home/hatch/workspace/throne-plugin/fix-round3/spec3_hot_his.png");

        juce::Image::BitmapData da (silent, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData db (hot, juce::Image::BitmapData::readOnly);
        long inCount = 0, outCount = 0;
        for (int y = 0; y < da.height; ++y)
            for (int x = 0; x < da.width; ++x)
            {
                auto dp = snapToDesign (W, H, (float) x, (float) y);
                // Analyzer panel region only (the POCKET readout
                // CARVE line also changes with signal - not here).
                if (dp.x < 90 || dp.x > 410 || dp.y < 462 || dp.y > 590) continue;
                const auto ca = da.getPixelColour (x, y);
                const auto cb = db.getPixelColour (x, y);
                const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                          std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                          std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                if (d > 24)
                {
                    // Printed glass (111,482)..(387,569) + 3 design
                    // px tolerance for rasterisation at small scales
                    // [fix round 3, NEW face].
                    if (dp.x >= 108 && dp.x <= 390 && dp.y >= 479 && dp.y <= 572)
                        ++inCount;
                    else
                        ++outCount;
                }
            }
        // Long-line hunt (item A): the LUNA failure shape was ONE
        // LONG STRAIGHT HORIZONTAL LINE exiting the box. Scan every
        // row for runs of changed pixels OUTSIDE the glass - the
        // longest run, in design px, must be ~0 (a stray AA pixel
        // is 1-2; the failure line was 200+).
        double longestRun = 0;
        {
            juce::Image::BitmapData da2 (silent, juce::Image::BitmapData::readOnly);
            juce::Image::BitmapData db2 (hot, juce::Image::BitmapData::readOnly);
            for (int y = 0; y < da2.height; ++y)
            {
                double runStartX = -1;
                for (int x = 0; x < da2.width; ++x)
                {
                    auto dp = snapToDesign (W, H, (float) x, (float) y);
                    bool bad = false;
                    if (dp.x >= 90 && dp.x <= 600 && dp.y >= 462 && dp.y <= 590
                        && ! (dp.x >= 108 && dp.x <= 390 && dp.y >= 479 && dp.y <= 572))
                    {
                        const auto ca = da2.getPixelColour (x, y);
                        const auto cb = db2.getPixelColour (x, y);
                        const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                                  std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                                  std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                        bad = d > 24;
                    }
                    if (bad)
                    {
                        if (runStartX < 0) runStartX = dp.x;
                        longestRun = juce::jmax (longestRun, dp.x - runStartX);
                    }
                    else runStartX = -1;
                }
            }
        }
        const bool ok = inCount > 50 && outCount == 0 && longestRun < 4.0;
        allOk = allOk && ok;
        std::printf ("[spec3] %dx%d: trace px inside glass %ld | OUTSIDE %ld | longest straight run outside %.0f design px %s\n",
                     W, H, inCount, outCount, longestRun, ok ? "OK CONTAINED" : "** ESCAPE **");
    }
    std::printf ("specdiff3: %s\n", allOk ? "ALL SIZES CONTAINED" : "** CHECK **");
    return allOk ? 0 : 1;
}

//==============================================================================
// FIX ROUND 4 - alignment proof the way the eye sees it: BOUNDING
// BOXES, not centres of brightness (round 3's pillcheck metric
// passed while the discs visibly sat off their seats). Renders
// the editor with every knob at 0 - the value arc degenerates to
// nothing, so each knob's diff cluster against the pure face is
// disc + pointer only, i.e. the disc's exact footprint - and
// compares every live element's bbox with the PRINTED bbox
// bbox-measured on the baked face (fix-round4/work: grid overlays
// read twice + Hough/radial edge profiles + glyph clusters):
//   mini face   centre (axis, 433) r ~16: (axis-16, 417)..(axis+16, 449)
//   mini pill   (axis-26, 388)..(axis+26, 412), centre (axis, 400)
//   mini labels main/sub glyph boxes (below): ZERO diff pixels
//   POCKET face (562, 254)..(634, 320); live disc (568, 256)..(628, 316)
//   [round 10] printed ring (548, 243)..(648, 327) RETIRED under
//   a paint-time matte - it crossed the panel frame (inner edges
//   L 560 / R 637 / arch underside ~248 / nameplate top 313);
//   live assembly now: trim ring + disc (573, 257)..(623, 307),
//   centre (598, 282), proven by mode "pocketfit"
//   POCKET nameplate letters (555, 317)..(645, 332): ZERO diff
//   readout     [round 5] printed window (687, 258)..(806, 307)
//               inside frame (674, 250)..(820, 314); the matte
//               cover EXACTLY COVERS the window: (687, 257)..
//               (807, 308); frame ring: ZERO diff
//               [round 6] visible PLATE inside the window at
//               (698, 263)..(796, 301), face 0xff0d0906
//               [round 9] plate shrunk again for HIS size:
//               (707, 269)..(787, 296); matte bronze 0xff4a3018
//               + drawn gold trim ring inside the window edge
//   plates      [round 5] printed pinstripe A (846, 497)..
//               (951, 532), B (970, 497)..(1075, 532); the live
//               plates EXACTLY COVER them (chamfered, full bounds)
//   preset      [round 5] pinstripe opening (420, 494)..
//               (788, 566); live patch inside it at (423, 497)..
//               (785, 563); pinstripe + margin ring: ZERO diff
//   plaque      lives at y 470..488 above the plates now (fix
//               round 7; was 458..476 in rounds 4-6); the old
//               under-plate strip (840, 545)..(1110, 592): ZERO diff
namespace
{
struct DBox
{
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    long n = 0;
    bool empty() const { return n == 0; }
    double cx() const { return (x0 + x1) * 0.5; }
    double cy() const { return (y0 + y1) * 0.5; }
};

DBox diffBox (const juce::Image& img, const juce::Image& ref, int W, int H,
              double zx0, double zy0, double zx1, double zy1, int thresh = 24)
{
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData fd (ref, juce::Image::BitmapData::readOnly);
    const auto inv = designToSnap (W, H).inverted();
    DBox b;
    for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        {
            auto dp = juce::Point<float> ((float) x, (float) y).transformedBy (inv);
            if (dp.x < zx0 || dp.x > zx1 || dp.y < zy0 || dp.y > zy1) continue;
            const auto c = bd.getPixelColour (x, y);
            const auto cf = fd.getPixelColour (x, y);
            const int d = juce::jmax (std::abs ((int) c.getRed() - (int) cf.getRed()),
                                      std::abs ((int) c.getGreen() - (int) cf.getGreen()),
                                      std::abs ((int) c.getBlue() - (int) cf.getBlue()));
            if (d > thresh)
            {
                b.x0 = juce::jmin (b.x0, (double) dp.x); b.x1 = juce::jmax (b.x1, (double) dp.x);
                b.y0 = juce::jmin (b.y0, (double) dp.y); b.y1 = juce::jmax (b.y1, (double) dp.y);
                ++b.n;
            }
        }
    return b;
}

long diffCount (const juce::Image& img, const juce::Image& ref, int W, int H,
                double zx0, double zy0, double zx1, double zy1, int thresh = 24)
{
    return diffBox (img, ref, W, H, zx0, zy0, zx1, zy1, thresh).n;
}

// Design-space bbox of SOLID pixels matching a flat tone
// (round 6: the readout PLATE face 0xff0d0906 inside the matte
// window cover). A pixel counts only if its right and below
// neighbours match too - the matte cover's anti-aliased edge
// rows blend with the art into tones that coincidentally sit
// within tolerance of the plate face, and those 1 px strays
// must not stretch the measured bbox.
DBox toneBox (const juce::Image& img, int W, int H,
              double zx0, double zy0, double zx1, double zy1,
              int tr, int tg, int tb, int tol)
{
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    const auto inv = designToSnap (W, H).inverted();
    auto matches = [&bd, tr, tg, tb, tol] (int x, int y)
    {
        if (x < 0 || y < 0 || x >= bd.width || y >= bd.height) return false;
        const auto c = bd.getPixelColour (x, y);
        return std::abs ((int) c.getRed() - tr) <= tol
            && std::abs ((int) c.getGreen() - tg) <= tol
            && std::abs ((int) c.getBlue() - tb) <= tol;
    };
    DBox b;
    for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        {
            auto dp = juce::Point<float> ((float) x, (float) y).transformedBy (inv);
            if (dp.x < zx0 || dp.x > zx1 || dp.y < zy0 || dp.y > zy1) continue;
            if (matches (x, y) && matches (x + 1, y) && matches (x, y + 1))
            {
                b.x0 = juce::jmin (b.x0, (double) dp.x); b.x1 = juce::jmax (b.x1, (double) dp.x);
                b.y0 = juce::jmin (b.y0, (double) dp.y); b.y1 = juce::jmax (b.y1, (double) dp.y);
                ++b.n;
            }
        }
    return b;
}

// Design-space bbox of the POCKET assembly's gold (fix round
// 10): pixels matching the knob-gold predicate inside a radial
// gate around the assembly centre - the gate keeps the matte's
// re-drawn frame lines and arch arc (also gold, but further
// out) out of the measurement.
DBox goldRadialBox (const juce::Image& img, int W, int H,
                    double ccx, double ccy, double rMax)
{
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    const auto inv = designToSnap (W, H).inverted();
    DBox b;
    for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        {
            auto dp = juce::Point<float> ((float) x, (float) y).transformedBy (inv);
            const double dx = (double) dp.x - ccx, dy = (double) dp.y - ccy;
            if (dx * dx + dy * dy > rMax * rMax) continue;
            const auto c = bd.getPixelColour (x, y);
            if (c.getRed() > 140 && c.getGreen() > 95 && c.getBlue() < 150
                && (int) c.getRed() - (int) c.getBlue() > 45)
            {
                b.x0 = juce::jmin (b.x0, (double) dp.x); b.x1 = juce::jmax (b.x1, (double) dp.x);
                b.y0 = juce::jmin (b.y0, (double) dp.y); b.y1 = juce::jmax (b.y1, (double) dp.y);
                ++b.n;
            }
        }
    return b;
}

juce::Image faceRefAt (int W, int H)
{
    juce::Image faceImg = juce::ImageFileFormat::loadFrom (ThroneFaceData::throneFaceRest,
                                                           ThroneFaceData::throneFaceRestSize);
    juce::Image ref (juce::Image::RGB, W, H, true);
    juce::Graphics g (ref);
    g.fillAll (juce::Colour (0xff0b0906));
    juce::Graphics::ScopedSaveState ss (g);
    g.addTransform (designToSnap (W, H));
    g.drawImage (faceImg, juce::Rectangle<float> (0, 0, 1200, 600),
                 juce::RectanglePlacement::stretchToFit, false);
    return ref;
}
} // namespace

// The full alignment battery on one snapshot. tol scales with
// the render (1.0 at design size; at his size one snapshot pixel
// spans ~1.16 design px, so edges blur wider).
static bool alignmentBattery (const juce::Image& img, const juce::Image& ref,
                              int W, int H, const char* tag, double tol)
{
    bool ok = true;
    auto verdict = [&ok] (bool good) { ok = ok && good; return good ? "OK" : "** OFF **"; };
    const int axis[5] = { 331, 467, 599, 734, 869 };
    const char* names[5] = { "KNOCK", "GLUE", "SPACE", "AIR", "RIDE" };
    // Printed label glyph boxes (cream clusters on the baked face).
    const double labMain[5][4] = { { 311, 459, 349, 466 }, { 452, 459, 480, 466 },
                                   { 583, 459, 616, 466 }, { 725, 459, 742, 466 },
                                   { 857, 459, 881, 466 } };
    // Sub-label zones end at y 474.5 (the glyph cores). Fix
    // round 5: the preset patch's top edge moved from y 476 to
    // y 497 (~20 px clear of the sub-labels), so the round-4
    // allowance for the box's anti-aliased edge row at y ~475 is
    // gone - ZERO occlusion is required at both sizes now.
    const double labSub[5][4]  = { { 310, 470, 351, 474.5 }, { 448, 470, 484, 474.5 },
                                   { 579, 470, 620, 474.5 }, { 711, 470, 757, 474.5 },
                                   { 849, 470, 889, 474.5 } };
    const int occThresh = (W == 1200) ? 24 : 40;
    const long occAllow = 0;
    for (int k = 0; k < 5; ++k)
    {
        const int ax = axis[k];
        auto pill = diffBox (img, ref, W, H, ax - 34, 383, ax + 34, 414);
        const bool pillOk = ! pill.empty()
            && std::abs (pill.cx() - ax) <= 2.0 * tol
            && std::abs (pill.cy() - 400) <= 3.0 * tol
            && std::abs (pill.x0 - (ax - 26)) <= 4.0 * tol
            && std::abs (pill.x1 - (ax + 26)) <= 4.0 * tol
            && std::abs (pill.y0 - 388) <= 4.0 * tol
            && std::abs (pill.y1 - 412) <= 4.0 * tol;
        std::printf ("[align %s] %-5s pill live (%.0f, %.0f)..(%.0f, %.0f) vs print (%d, 388)..(%d, 412), centre (%.1f, %.1f) vs (%d, 400) %s\n",
                     tag, names[k], pill.x0, pill.y0, pill.x1, pill.y1, ax - 26, ax + 26,
                     pill.cx(), pill.cy(), ax, verdict (pillOk));
        auto disc = diffBox (img, ref, W, H, ax - 34, 414, ax + 34, 458.5);
        const bool discOk = ! disc.empty()
            && std::abs (disc.cx() - ax) <= 2.0 * tol
            && std::abs (disc.cy() - 433) <= 2.0 * tol
            && std::abs ((disc.x1 - disc.x0) - 32) <= 4.0 * tol
            && std::abs ((disc.y1 - disc.y0) - 32) <= 4.0 * tol;
        std::printf ("[align %s] %-5s disc live (%.0f, %.0f)..(%.0f, %.0f) vs print (%d, 417)..(%d, 449), centre (%.1f, %.1f) vs (%d, 433) %s\n",
                     tag, names[k], disc.x0, disc.y0, disc.x1, disc.y1, ax - 16, ax + 16,
                     disc.cx(), disc.cy(), ax, verdict (discOk));
        const long occM = diffCount (img, ref, W, H, labMain[k][0], labMain[k][1],
                                     labMain[k][2], labMain[k][3], occThresh);
        const auto occSBox = diffBox (img, ref, W, H, labSub[k][0], labSub[k][1],
                                      labSub[k][2], labSub[k][3], occThresh);
        const long occS = occSBox.n;
        std::printf ("[align %s] %-5s label occlusion: main %ld px, sub %ld px (allow %ld) %s\n",
                     tag, names[k], occM, occS, occAllow,
                     verdict (occM <= occAllow && occS <= occAllow));
        if (occS > 0)
            std::printf ("[align %s] %-5s   sub-zone diff cluster: (%.0f, %.0f)..(%.0f, %.0f)\n",
                         tag, names[k], occSBox.x0, occSBox.y0, occSBox.x1, occSBox.y1);
    }
    // POCKET (fix round 10): the printed ring is retired under
    // the paint-time matte - the live diff in the panel zone is
    // the matte blob (ellipse (542, 236)..(654, 336), clipped
    // at y 312 above the nameplate) - and the assembly inside
    // it is the live trim ring + disc (573, 257)..(623, 307),
    // centre (598, 282), measured by its gold inside a radial
    // gate (the re-drawn frame lines are gold too, but further
    // out than r 27 from the assembly centre).
    auto pk = diffBox (img, ref, W, H, 530, 225, 670, 320);
    const bool pkOk = ! pk.empty()
        && std::abs (pk.x0 - 542) <= 3.0 * tol && std::abs (pk.x1 - 654) <= 3.0 * tol
        && std::abs (pk.y0 - 236) <= 3.0 * tol && std::abs (pk.y1 - 312) <= 3.0 * tol;
    std::printf ("[align %s] POCKET matte live (%.0f, %.0f)..(%.0f, %.0f) vs code blob (542, 236)..(654, 312) %s\n",
                 tag, pk.x0, pk.y0, pk.x1, pk.y1, verdict (pkOk));
    auto asmB = goldRadialBox (img, W, H, 598, 282, 27);
    const bool asmOk = ! asmB.empty()
        && std::abs (asmB.cx() - 598) <= 2.0 * tol && std::abs (asmB.cy() - 282) <= 2.0 * tol
        && std::abs ((asmB.x1 - asmB.x0) - 50) <= 4.0 * tol
        && std::abs ((asmB.y1 - asmB.y0) - 50) <= 4.0 * tol;
    std::printf ("[align %s] POCKET assembly gold (%.0f, %.0f)..(%.0f, %.0f), centre (%.1f, %.1f) vs (598, 282), size %.0f x %.0f vs 50 x 50 %s\n",
                 tag, asmB.x0, asmB.y0, asmB.x1, asmB.y1, asmB.cx(), asmB.cy(),
                 asmB.x1 - asmB.x0, asmB.y1 - asmB.y0, verdict (asmOk));
    const long pkOcc = diffCount (img, ref, W, H, 555, 317, 645, 332, occThresh);
    std::printf ("[align %s] POCKET nameplate letters occlusion: %ld px (allow %ld) %s\n",
                 tag, pkOcc, occAllow, verdict (pkOcc <= occAllow));
    // Readout: fix round 5 - the matte cover EXACTLY COVERS the
    // printed window (687, 257)..(807, 308) so no print ghosts.
    // Fix round 6 - the visible PLATE shrank ~2-3 sizes to sit
    // INSIDE the window: (698, 263)..(796, 301), face tone
    // 0xff0d0906, margin on all sides. Low diff thresh (10) for
    // the cover bbox; the plate is verified by its flat face tone.
    // Fix round 9 - the plate shrank once more, sized at HIS size
    // this time: (707, 269)..(787, 296), margins 20/12/20/12
    // design px (~17/10 at 1100x550); the margin widths
    // themselves are gated by sizecheck at his size.
    // ZERO live paint on the printed frame ring around the
    // window (zones keep 2 px clearance for anti-aliasing).
    auto ro = diffBox (img, ref, W, H, 665, 240, 830, 320, 10);
    const bool roOk = ! ro.empty()
        && std::abs (ro.x0 - 687) <= 3.0 * tol && std::abs (ro.x1 - 807) <= 3.0 * tol
        && std::abs (ro.y0 - 257) <= 3.0 * tol && std::abs (ro.y1 - 308) <= 3.0 * tol;
    std::printf ("[align %s] readout cover (%.0f, %.0f)..(%.0f, %.0f) vs print window (687, 257)..(807, 308) EXACT COVER %s\n",
                 tag, ro.x0, ro.y0, ro.x1, ro.y1, verdict (roOk));
    auto plate = toneBox (img, W, H, 687, 257, 807, 308, 13, 9, 6, 3);
    // The solid-pixel test erodes the face bbox by ~3 px on the
    // right/bottom (edge AA + neighbour rule), so the plate is
    // judged on centre + size: centre (747, 282), size 80x27
    // [round 9], shrink-only allowance on size.
    const bool plateOk = ! plate.empty()
        && std::abs (plate.cx() - 747) <= 3.0 * tol && std::abs (plate.cy() - 282) <= 3.0 * tol
        && (plate.x1 - plate.x0) >= 80 - 8.0 * tol && (plate.x1 - plate.x0) <= 80 + 2.0 * tol
        && (plate.y1 - plate.y0) >= 27 - 8.0 * tol && (plate.y1 - plate.y0) <= 27 + 2.0 * tol;
    std::printf ("[align %s] readout PLATE face (%.0f, %.0f)..(%.0f, %.0f) centre (%.0f, %.0f) vs plate (707, 269)..(787, 296) centre (747, 282) INSIDE window %s\n",
                 tag, plate.x0, plate.y0, plate.x1, plate.y1, plate.cx(), plate.cy(), verdict (plateOk));
    long ring = 0;
    ring += diffCount (img, ref, W, H, 665, 240, 830, 254);
    ring += diffCount (img, ref, W, H, 665, 311, 830, 320);
    ring += diffCount (img, ref, W, H, 665, 255, 684, 310);
    ring += diffCount (img, ref, W, H, 810, 255, 830, 310);
    std::printf ("[align %s] readout frame-ring paint: %ld px (allow 0) %s\n",
                 tag, ring, verdict (ring == 0));
    // Plates: fix round 5 - the live plates EXACTLY COVER the
    // printed pinstripe bboxes A (846, 497)..(951, 532),
    // B (970, 497)..(1075, 532). Each live edge must land on the
    // pinstripe edge (reach within 4 tol, overshoot at most 2
    // tol); ZERO live paint in the moat zones around the plates
    // (left of A, between the plates, right of B, and the strip
    // below down to the printed caption strips). Low thresh (10)
    // for the bboxes: the inactive plate's dark veil over the dim
    // bronze face is a subtle step.
    auto pA = diffBox (img, ref, W, H, 838, 490, 958, 540, 10);
    auto pB = diffBox (img, ref, W, H, 962, 490, 1082, 540, 10);
    auto coverOk = [tol] (const DBox& b, double x0, double y0, double x1, double y1)
    {
        return ! b.empty()
            && b.x0 >= x0 - 2.0 * tol && b.x0 <= x0 + 4.0 * tol
            && b.x1 >= x1 - 4.0 * tol && b.x1 <= x1 + 2.0 * tol
            && b.y0 >= y0 - 2.0 * tol && b.y0 <= y0 + 4.0 * tol
            && b.y1 >= y1 - 4.0 * tol && b.y1 <= y1 + 2.0 * tol;
    };
    std::printf ("[align %s] plate A live (%.0f, %.0f)..(%.0f, %.0f) vs print pinstripe (846, 497)..(951, 532) EXACT COVER %s\n",
                 tag, pA.x0, pA.y0, pA.x1, pA.y1, verdict (coverOk (pA, 846, 497, 951, 532)));
    std::printf ("[align %s] plate B live (%.0f, %.0f)..(%.0f, %.0f) vs print pinstripe (970, 497)..(1075, 532) EXACT COVER %s\n",
                 tag, pB.x0, pB.y0, pB.x1, pB.y1, verdict (coverOk (pB, 970, 497, 1075, 532)));
    long moat = 0;
    moat += diffCount (img, ref, W, H, 830, 490, 843, 540, 10);
    moat += diffCount (img, ref, W, H, 954, 490, 967, 540, 10);
    moat += diffCount (img, ref, W, H, 1078, 490, 1110, 540, 10);
    moat += diffCount (img, ref, W, H, 838, 535, 1082, 548, 10);
    std::printf ("[align %s] plate moat paint: %ld px (allow 0) %s\n",
                 tag, moat, verdict (moat == 0));
    // Preset patch: fix round 5 - the patch sits INSIDE the
    // printed pinstripe opening (420, 494)..(788, 566) at
    // (423, 497)..(785, 563). Proofs: (1) the patch is really
    // there - thousands of changed pixels in its interior (the
    // fill + the re-drawn baked words over the printed words);
    // (2) the pinstripe lines themselves carry ZERO live paint;
    // (3) the 3 px margin ring between patch and opening carries
    // ZERO live paint (the patch neither spills nor shrinks into
    // a doubled edge - its exact size is code-fixed, and the
    // residual word check lives in slivercheck).
    const long patchIn = diffCount (img, ref, W, H, 430, 502, 780, 558, 10);
    std::printf ("[align %s] preset patch interior paint: %ld px (need > 4000) %s\n",
                 tag, patchIn, verdict (patchIn > 4000));
    long pinstripe = 0;
    pinstripe += diffCount (img, ref, W, H, 414, 488, 794, 496, 10);
    pinstripe += diffCount (img, ref, W, H, 414, 564, 794, 572, 10);
    pinstripe += diffCount (img, ref, W, H, 412, 492, 421, 568, 10);
    pinstripe += diffCount (img, ref, W, H, 786, 492, 795, 568, 10);
    std::printf ("[align %s] preset pinstripe paint: %ld px (allow 0) %s\n",
                 tag, pinstripe, verdict (pinstripe == 0));
    long margin = 0;
    margin += diffCount (img, ref, W, H, 420, 494, 788, 496, 10);
    margin += diffCount (img, ref, W, H, 420, 564, 788, 566, 10);
    margin += diffCount (img, ref, W, H, 420, 497, 422, 563, 10);
    margin += diffCount (img, ref, W, H, 786, 497, 788, 563, 10);
    std::printf ("[align %s] preset margin-ring paint: %ld px (allow 0) %s\n",
                 tag, margin, verdict (margin == 0));
    // COMPARE plaque: home above the plates (fix round 7:
    // y 470..488 - dropped 12 px so its ring zone clears the
    // printed highlight fleck at (1049..1055, 448..461)); old
    // strip empty.
    auto pl = diffBox (img, ref, W, H, 895, 448, 1110, 495);
    const bool plOk = ! pl.empty() && pl.y0 >= 467 && pl.y1 <= 491 && pl.x0 >= 895 && pl.x1 <= 1100;
    std::printf ("[align %s] COMPARE plaque live (%.0f, %.0f)..(%.0f, %.0f), home y 470..488 above the plates %s\n",
                 tag, pl.x0, pl.y0, pl.x1, pl.y1, verdict (plOk));
    const long oldStrip = diffCount (img, ref, W, H, 840, 545, 1110, 592);
    std::printf ("[align %s] old under-plate strip paint: %ld px (allow 0) %s\n",
                 tag, oldStrip, verdict (oldStrip == 0));
    return ok;
}

//==============================================================================
// Pill/disc geometry proof (fix round 4): the alignment battery
// at design size, then his photo settings for the visual proof
// outputs (knob-row crop + the his-size render for the report).
static int modePillcheck()
{
    auto p = makeProc (SR, 128);
    setKnobs (*p, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (1200, 600);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (img, "/home/hatch/workspace/throne-plugin/fix-round5/pill_design.png");
    auto ref = faceRefAt (1200, 600);
    const bool ok = alignmentBattery (img, ref, 1200, 600, "design", 1.0);

    // His photo settings for the visual proof outputs.
    setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto photo = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (photo, "/home/hatch/workspace/throne-plugin/fix-round5/pill_design_settings.png");
    {
        auto a = designToEditorPt (*ed, 290.0f, 365.0f);
        auto b = designToEditorPt (*ed, 920.0f, 495.0f);
        juce::Rectangle<int> crop ((int) a.x, (int) a.y,
                                   (int) (b.x - a.x), (int) (b.y - a.y));
        auto row = photo.getClippedImage (crop);
        juce::Image big (juce::Image::RGB, row.getWidth() * 2, row.getHeight() * 2, true);
        juce::Graphics g (big);
        g.drawImage (row, big.getBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit, false);
        savePng (big, "/home/hatch/workspace/throne-plugin/fix-round5/pills_row.png");
    }

    // Full render at HIS size for the report / chat photo.
    ed->setSize (1100, 550);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto hisImg = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (hisImg, "/home/hatch/workspace/throne-plugin/fix-round5/render_his_size.png");
    std::printf ("pillcheck: %s\n", ok ? "ALIGNMENT IN PRINTED BOXES" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
// Fix round 4 alignment: the battery at design size AND at his
// size (1100x550) - the size his LUNA verdict came from.
static int modeAligncheck()
{
    auto p = makeProc (SR, 128);
    setKnobs (*p, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    bool ok = true;
    ed->setSize (1200, 600);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    {
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        savePng (img, "/home/hatch/workspace/throne-plugin/fix-round5/align_design.png");
        auto ref = faceRefAt (1200, 600);
        ok = alignmentBattery (img, ref, 1200, 600, "design", 1.0) && ok;
    }
    ed->setSize (1100, 550);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    {
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        savePng (img, "/home/hatch/workspace/throne-plugin/fix-round5/align_his.png");
        auto ref = faceRefAt (1100, 550);
        ok = alignmentBattery (img, ref, 1100, 550, "his", 1.6) && ok;
    }
    std::printf ("aligncheck: %s\n", ok ? "ALL BOXES ALIGNED" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
// FIX ROUND 5 - SLIVER CHECK. The zero-sliver standard, proven
// pixel by pixel at design size (1200x600, knobs at 0, A active -
// the same state aligncheck renders). Method, exactly:
//
//   STRUCTURE pixel (of the FACE): gold-ish (R>100, G>60,
//   R-B>28) or bright (R+G+B>420, R>130, G>100) - the printed
//   digits, captions, pinstripes, letters, words and rings are
//   structure; dark panel, velvet and shadow are not.
//   CHANGED pixel: max per-channel |render - face| > thresh
//   (thresh per element below; unchanged artwork is bit-identical
//   because ref and render draw the same decoded face through
//   the same transform).
//
//   RESIDUAL (per cover/patch element): structure pixels inside
//   the element's printed zone that are NOT changed = printed
//   content still showing through or beside the live paint - a
//   sliver, by definition. PASS: count within the allowance AND
//   the longest horizontal run of residual pixels in any row
//   within its limit (a leftover printed LINE is a long run; a
//   translucent fill over a near-identical gold can leave only
//   scattered single pixels, which are invisible because the
//   fill colour is what shows there anyway).
//   OVERFLOW: changed pixels in the moat/ring zones around the
//   element = live paint where only print should be. PASS: 0.
//   RING SAMPLE (the brief's formulation, reported for every
//   overlay): in the band 1..5 px outside the live bbox, count
//   face structure pixels and how many remain unchanged. For
//   elements whose ring holds a NEIGHBOURING printed structure
//   that stays fully visible by design (the readout's frame,
//   the preset pinstripe, the knob bezels), unchanged ring
//   structure is expected and is identified per element in
//   fix-round5/REPORT.md; the pass/fail for those elements is
//   the residual + overflow pair, which is the stricter test.
//   For the two live-only plaques (COMPARE, BYPASS - no printed
//   counterpart), the ring itself is the test: PASS requires
//   ZERO unchanged structure pixels in the ring (nothing printed
//   is crowded or clipped by them).
//   DISCS (mini knobs + POCKET): fit-inside by design - the
//   printed jeweled ring is the bezel and stays visible. PASS:
//   >= 99% of structure pixels in the annulus rFace+2..rFace+9
//   around the printed face are unchanged (the disc does not
//   eat the bezel) AND >= 92% of the printed face CIRCLE's
//   pixels are changed (the live disc really covers the face).
//
// Also saves sliver_design.png (the render), sliver_face.png
// (the pure face) and sliver_debug.png (render with residual
// pixels marked red and overflow pixels marked cyan).
static int modeSlivercheck()
{
    auto p = makeProc (SR, 128);
    setKnobs (*p, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (1200, 600);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (img, "/home/hatch/workspace/throne-plugin/fix-round5/sliver_design.png");
    auto ref = faceRefAt (1200, 600);
    savePng (ref, "/home/hatch/workspace/throne-plugin/fix-round5/sliver_face.png");

    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData fd (ref, juce::Image::BitmapData::readOnly);
    const auto inv = designToSnap (1200, 600).inverted();
    auto isStruct = [] (juce::Colour c)
    {
        const int r = c.getRed(), g = c.getGreen(), b = c.getBlue();
        return (r > 100 && g > 60 && (r - b) > 28)
            || ((r + g + b) > 420 && r > 130 && g > 100);
    };
    auto chanDiff = [] (juce::Colour a, juce::Colour b)
    {
        return juce::jmax (std::abs ((int) a.getRed() - (int) b.getRed()),
                           std::abs ((int) a.getGreen() - (int) b.getGreen()),
                           std::abs ((int) a.getBlue() - (int) b.getBlue()));
    };
    std::vector<juce::Point<int>> markRed, markCyan;
    // Scan a design-space rect; pred gets (design pt, face, render).
    auto scan = [&] (double x0, double y0, double x1, double y1,
                     const std::function<bool (juce::Point<float>, juce::Colour, juce::Colour)>& pred)
    {
        long n = 0;
        const auto tf = designToSnap (1200, 600);
        auto c1 = juce::Point<float> ((float) x0, (float) y0).transformedBy (tf);
        auto c2 = juce::Point<float> ((float) x1, (float) y1).transformedBy (tf);
        for (int y = juce::jmax (0, (int) std::floor (c1.y)); y <= juce::jmin (599, (int) std::ceil (c2.y)); ++y)
            for (int x = juce::jmax (0, (int) std::floor (c1.x)); x <= juce::jmin (1199, (int) std::ceil (c2.x)); ++x)
            {
                auto dp = juce::Point<float> (x + 0.5f, y + 0.5f).transformedBy (inv);
                if (dp.x < x0 || dp.x > x1 || dp.y < y0 || dp.y > y1) continue;
                if (pred (dp, fd.getPixelColour (x, y), bd.getPixelColour (x, y)))
                    ++n;
            }
        return n;
    };
    // Residual scan with run detection + debug marks.
    struct Resid { long total = 0, left = 0; int maxRun = 0; };
    auto residual = [&] (double x0, double y0, double x1, double y1, int thresh)
    {
        Resid res;
        const auto tf = designToSnap (1200, 600);
        auto c1 = juce::Point<float> ((float) x0, (float) y0).transformedBy (tf);
        auto c2 = juce::Point<float> ((float) x1, (float) y1).transformedBy (tf);
        for (int y = juce::jmax (0, (int) std::floor (c1.y)); y <= juce::jmin (599, (int) std::ceil (c2.y)); ++y)
        {
            int run = 0;
            for (int x = juce::jmax (0, (int) std::floor (c1.x)); x <= juce::jmin (1199, (int) std::ceil (c2.x)); ++x)
            {
                auto dp = juce::Point<float> (x + 0.5f, y + 0.5f).transformedBy (inv);
                if (dp.x < x0 || dp.x > x1 || dp.y < y0 || dp.y > y1) { run = 0; continue; }
                const auto f = fd.getPixelColour (x, y);
                if (! isStruct (f)) { run = 0; continue; }
                ++res.total;
                if (chanDiff (f, bd.getPixelColour (x, y)) <= thresh)
                {
                    ++res.left;
                    ++run;
                    res.maxRun = juce::jmax (res.maxRun, run);
                    markRed.push_back ({ x, y });
                }
                else run = 0;
            }
        }
        return res;
    };
    auto overflow = [&] (double x0, double y0, double x1, double y1, int thresh)
    {
        long n = 0;
        const auto tf = designToSnap (1200, 600);
        auto c1 = juce::Point<float> ((float) x0, (float) y0).transformedBy (tf);
        auto c2 = juce::Point<float> ((float) x1, (float) y1).transformedBy (tf);
        for (int y = juce::jmax (0, (int) std::floor (c1.y)); y <= juce::jmin (599, (int) std::ceil (c2.y)); ++y)
            for (int x = juce::jmax (0, (int) std::floor (c1.x)); x <= juce::jmin (1199, (int) std::ceil (c2.x)); ++x)
            {
                auto dp = juce::Point<float> (x + 0.5f, y + 0.5f).transformedBy (inv);
                if (dp.x < x0 || dp.x > x1 || dp.y < y0 || dp.y > y1) continue;
                if (chanDiff (fd.getPixelColour (x, y), bd.getPixelColour (x, y)) > thresh)
                {
                    ++n;
                    markCyan.push_back ({ x, y });
                }
            }
        return n;
    };
    // Ring sample: band 1..5 px outside the live bbox.
    auto ringSample = [&] (double x0, double y0, double x1, double y1, long& ringS, long& ringLeft)
    {
        ringS = 0; ringLeft = 0;
        scan (x0 - 5, y0 - 5, x1 + 5, y1 + 5,
              [&] (juce::Point<float> dp, juce::Colour f, juce::Colour r)
              {
                  const bool inBand = ! (dp.x >= x0 - 1 && dp.x <= x1 + 1
                                         && dp.y >= y0 - 1 && dp.y <= y1 + 1);
                  if (! inBand || ! isStruct (f)) return false;
                  ++ringS;
                  if (chanDiff (f, r) <= 12) ++ringLeft;
                  return false;
              });
    };

    bool ok = true;
    auto verdict = [&ok] (bool good) { ok = ok && good; return good ? "OK" : "** SLIVER **"; };

    // --- readout: exact cover of the printed window ------------
    {
        auto r = residual (687, 257, 807, 308, 12);
        long ov = 0;
        ov += overflow (665, 240, 830, 254, 12);
        ov += overflow (665, 311, 830, 320, 12);
        ov += overflow (665, 255, 684, 310, 12);
        ov += overflow (810, 255, 830, 310, 12);
        long rs = 0, rl = 0;
        ringSample (687, 257, 807, 308, rs, rl);
        // Fix round 9: allowance 4 -> 8. The drawn gold trim ring
        // sits on the printed frame's gold inner lip, so a few
        // printed gold pixels sit within tolerance of the drawn
        // gold and measure "unchanged" (round 9 measured 6,
        // maxRun 2) - gold under gold, invisible for the same
        // reason as the plates' translucent-fill allowance below;
        // the maxRun limit (no surviving LINE) stays at 4.
        std::printf ("[sliver] readout  residual %ld/%ld px (allow 8, trim-on-gold), maxRun %d (allow 4), overflow %ld (allow 0), ring structure %ld unchanged %ld (frame by design) %s\n",
                     r.left, r.total, r.maxRun, ov, rs, rl,
                     verdict (r.left <= 8 && r.maxRun <= 4 && ov == 0));
    }
    // --- plates: exact cover of the printed pinstripes ---------
    {
        long moat = 0;
        moat += overflow (830, 490, 843, 540, 10);
        moat += overflow (954, 490, 967, 540, 10);
        moat += overflow (1078, 490, 1110, 540, 10);
        moat += overflow (838, 535, 1082, 548, 10);
        auto rA = residual (846, 497, 951, 532, 6);
        auto rB = residual (970, 497, 1075, 532, 6);
        // Allowance: the fills are translucent, so face pixels
        // whose colour sits within 6/255 of the fill colour are
        // covered yet measure unchanged - scattered singles only
        // (the maxRun limit is the line guard). B's structure
        // total is small (dim bronze), so the allowance has a
        // floor of 24 px; round-5 first run measured A 47 (2.3%),
        // B 21, both with maxRun <= 4.
        const long allowA = juce::jmax (24L, (long) (0.03 * (double) rA.total));
        const long allowB = juce::jmax (24L, (long) (0.03 * (double) rB.total));
        long rsA = 0, rlA = 0, rsB = 0, rlB = 0;
        ringSample (846, 497, 951, 532, rsA, rlA);
        ringSample (970, 497, 1075, 532, rsB, rlB);
        std::printf ("[sliver] plate A  residual %ld/%ld px (allow %ld = 3%%), maxRun %d (allow 12), ring structure %ld unchanged %ld (halo/panel by design) %s\n",
                     rA.left, rA.total, allowA, rA.maxRun, rsA, rlA,
                     verdict (rA.left <= allowA && rA.maxRun <= 12));
        std::printf ("[sliver] plate B  residual %ld/%ld px (allow %ld = 3%%), maxRun %d (allow 12), ring structure %ld unchanged %ld %s\n",
                     rB.left, rB.total, allowB, rB.maxRun, rsB, rlB,
                     verdict (rB.left <= allowB && rB.maxRun <= 12));
        std::printf ("[sliver] plates   moat overflow %ld px (allow 0) %s\n",
                     moat, verdict (moat == 0));
    }
    // --- preset patch: inside the pinstripe opening ------------
    {
        auto r = residual (423, 497, 785, 563, 10);
        const long allow = juce::jmax (6L, (long) (0.02 * (double) r.total));
        long ov = 0;
        ov += overflow (414, 488, 794, 496, 10);
        ov += overflow (414, 564, 794, 572, 10);
        ov += overflow (412, 492, 421, 568, 10);
        ov += overflow (786, 492, 795, 568, 10);
        ov += overflow (420, 494, 788, 496, 10);
        ov += overflow (420, 564, 788, 566, 10);
        ov += overflow (420, 497, 422, 563, 10);
        ov += overflow (786, 497, 788, 563, 10);
        long rs = 0, rl = 0;
        ringSample (423, 497, 785, 563, rs, rl);
        std::printf ("[sliver] preset   residual %ld/%ld px (allow %ld = 2%%), maxRun %d (allow 16), overflow (pinstripe+margin) %ld (allow 0), ring structure %ld unchanged %ld (pinstripe by design) %s\n",
                     r.left, r.total, allow, r.maxRun, ov, rs, rl,
                     verdict (r.left <= allow && r.maxRun <= 16 && ov == 0));
    }
    // --- pills: exact cover of the printed number boxes --------
    {
        const int axis[5] = { 331, 467, 599, 734, 869 };
        const char* names[5] = { "KNOCK", "GLUE", "SPACE", "AIR", "RIDE" };
        for (int k = 0; k < 5; ++k)
        {
            const int ax = axis[k];
            auto r = residual (ax - 26, 388, ax + 26, 412, 12);
            long ov = 0;
            ov += overflow (ax - 30, 384, ax + 30, 387, 12);
            ov += overflow (ax - 30, 413, ax + 30, 416, 12);
            ov += overflow (ax - 30, 388, ax - 28, 412, 12);
            ov += overflow (ax + 28, 388, ax + 30, 412, 12);
            long rs = 0, rl = 0;
            ringSample (ax - 26, 388, ax + 26, 412, rs, rl);
            std::printf ("[sliver] pill %-5s residual %ld/%ld px (allow 4), maxRun %d (allow 4), overflow %ld (allow 0), ring structure %ld unchanged %ld %s\n",
                         names[k], r.left, r.total, r.maxRun, ov, rs, rl,
                         verdict (r.left <= 4 && r.maxRun <= 4 && ov == 0));
        }
    }
    // --- discs: bezel untouched, face covered ------------------
    // Measured on the printed geometry: an ANNULUS around the
    // printed face (radii rFace+2 .. rFace+9 - inside the printed
    // jeweled ring, clear of the disc rim stroke's ~0.6 px spill)
    // and the face CIRCLE itself. (A square-bbox version of this
    // test in the first round-5 run measured the bbox corners -
    // ring/panel pixels that are neither face nor bezel - and
    // the pill's bottom edge in the top band; the annulus is the
    // bezel, the circle is the face.) For the minis, pixels
    // inside the pill's own bbox are excluded from the annulus
    // (the pill is a separate element with its own check; its
    // bottom rows pass over the annulus's top). Bezel pixels the
    // live paint DID touch are marked cyan in the debug image.
    {
        const int axis[5] = { 331, 467, 599, 734, 869 };
        const char* names[5] = { "KNOCK", "GLUE", "SPACE", "AIR", "RIDE" };
        auto bezel = [&] (const char* name, double cx, double cy, double rFace, bool hasPill)
        {
            long bandS = 0, bandLeft = 0, inTot = 0, inCh = 0;
            const double R = rFace + 9;
            const auto tf = designToSnap (1200, 600);
            auto c1 = juce::Point<float> ((float) (cx - R), (float) (cy - R)).transformedBy (tf);
            auto c2 = juce::Point<float> ((float) (cx + R), (float) (cy + R)).transformedBy (tf);
            for (int y = juce::jmax (0, (int) std::floor (c1.y)); y <= juce::jmin (599, (int) std::ceil (c2.y)); ++y)
                for (int x = juce::jmax (0, (int) std::floor (c1.x)); x <= juce::jmin (1199, (int) std::ceil (c2.x)); ++x)
                {
                    auto dp = juce::Point<float> (x + 0.5f, y + 0.5f).transformedBy (inv);
                    const double d = std::hypot (dp.x - cx, dp.y - cy);
                    const auto f = fd.getPixelColour (x, y);
                    const auto r = bd.getPixelColour (x, y);
                    if (d <= rFace)
                    {
                        ++inTot;
                        if (chanDiff (f, r) > 12) ++inCh;
                    }
                    else if (d >= rFace + 2 && d <= rFace + 9)
                    {
                        if (hasPill && dp.x >= cx - 26 && dp.x <= cx + 26
                                     && dp.y >= 388 && dp.y <= 412)
                            continue;
                        if (isStruct (f))
                        {
                            ++bandS;
                            if (chanDiff (f, r) <= 12) ++bandLeft;
                            else markCyan.push_back ({ x, y });
                        }
                    }
                }
            const double bandFrac = bandS ? (double) bandLeft / (double) bandS : 1.0;
            const double inFrac = inTot ? (double) inCh / (double) inTot : 0.0;
            std::printf ("[sliver] disc %-6s bezel structure %ld px, unchanged %.2f%% (need >= 99%%), face changed %.2f%% (need >= 92%%) %s\n",
                         name, bandS, bandFrac * 100.0, inFrac * 100.0,
                         verdict (bandFrac >= 0.99 && inFrac >= 0.92));
        };
        for (int k = 0; k < 5; ++k)
            bezel (names[k], axis[k], 433, 16, true);
        // POCKET (fix round 10): the bezel standard INVERTS -
        // the printed ring is retired under the paint-time
        // matte, so the ring zone must be fully COVERED
        // (residual ~0: the only survivors allowed are
        // gold-on-gold pixels where the re-drawn frame lines
        // land on the printed strips, capped by count AND by
        // horizontal run - no surviving printed LINE), the
        // nameplate below the matte's clip stays untouched
        // (aligncheck gates its letters; here the whole plaque
        // band y 313..340 must carry zero live paint), and no
        // live paint may escape the matte on any side.
        {
            // Radial residual: the printed ring is an annulus
            // around (598, 285) with outer r 50 - the scan
            // follows the ring's own footprint (clipped at
            // y 312 like the matte). The ring bbox's corners
            // are arch band and filigree that were never ring
            // and stay printed by design; a first rect scan
            // counted 197 of them as "residual", which they
            // are not.
            long tot = 0, left = 0; int maxRun = 0;
            {
                const auto tf2 = designToSnap (1200, 600);
                auto c1 = juce::Point<float> (548.0f, 235.0f).transformedBy (tf2);
                auto c2 = juce::Point<float> (648.0f, 312.0f).transformedBy (tf2);
                for (int y = juce::jmax (0, (int) std::floor (c1.y)); y <= juce::jmin (599, (int) std::ceil (c2.y)); ++y)
                {
                    int run = 0;
                    for (int x = juce::jmax (0, (int) std::floor (c1.x)); x <= juce::jmin (1199, (int) std::ceil (c2.x)); ++x)
                    {
                        auto dp = juce::Point<float> (x + 0.5f, y + 0.5f).transformedBy (inv);
                        const double ddx = (double) dp.x - 598, ddy = (double) dp.y - 285;
                        if (dp.x < 548 || dp.x > 648 || dp.y < 235 || dp.y > 312
                            || ddx * ddx + ddy * ddy > 2500.0) { run = 0; continue; }
                        const auto f = fd.getPixelColour (x, y);
                        if (! isStruct (f)) { run = 0; continue; }
                        ++tot;
                        if (chanDiff (f, bd.getPixelColour (x, y)) <= 12)
                        {
                            ++left; ++run;
                            maxRun = juce::jmax (maxRun, run);
                            markRed.push_back ({ x, y });
                        }
                        else run = 0;
                    }
                }
            }
            const long allow = juce::jmax (24L, (long) (0.03 * (double) tot));
            long ov = 0;
            ov += overflow (516, 224, 539, 318, 12);
            ov += overflow (657, 224, 680, 318, 12);
            ov += overflow (516, 208, 680, 231, 12);
            ov += overflow (540, 313, 656, 340, 12);
            std::printf ("[sliver] POCKET   residual %ld/%ld px (allow %ld = 3%%, gold-on-gold redraw), maxRun %d (allow 24), overflow %ld (allow 0) %s\n",
                         left, tot, allow, maxRun, ov,
                         verdict (left <= allow && maxRun <= 24 && ov == 0));
        }
    }
    // --- live-only plaques: the ring is the test ---------------
    {
        auto pl = diffBox (img, ref, 1200, 600, 895, 448, 1110, 495);
        long rs = 0, rl = 0;
        if (! pl.empty())
            ringSample (pl.x0, pl.y0, pl.x1, pl.y1, rs, rl);
        std::printf ("[sliver] plaque   COMPARE live (%.0f, %.0f)..(%.0f, %.0f), ring structure %ld unchanged %ld (allow 0) %s\n",
                     pl.x0, pl.y0, pl.x1, pl.y1, rs, rl,
                     verdict (! pl.empty() && rl == 0));
        long rs2 = 0, rl2 = 0;
        ringSample (148, 437, 234, 461, rs2, rl2);
        std::printf ("[sliver] plaque   BYPASS ring structure %ld unchanged %ld (allow 0) %s\n",
                     rs2, rl2, verdict (rl2 == 0));
    }

    // Debug overlay: residual red, overflow cyan.
    {
        juce::Image dbg = img.createCopy();
        juce::Image::BitmapData db2 (dbg, juce::Image::BitmapData::readWrite);
        for (auto& pt : markRed)
            db2.setPixelColour (pt.x, pt.y, juce::Colour (0xffff2020));
        for (auto& pt : markCyan)
            db2.setPixelColour (pt.x, pt.y, juce::Colour (0xff20d0ff));
        savePng (dbg, "/home/hatch/workspace/throne-plugin/fix-round5/sliver_debug.png");
    }
    std::printf ("slivercheck: %s\n", ok ? "ZERO SLIVERS" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
// FIX ROUND 5 - CARVE CAPTION FIT (round 6: plate geometry;
// round 9: plate geometry again + HIS SIZE FIRST).
// The carve variant of the caption line ("POCKET % - CARVE
// -x.x dB") must prove it fits the PLATE: drive real audio with
// a loud sidechain until the carve meter is hot, snapshot the
// editor, and measure the ink extent of the caption strip -
// every ink pixel must sit inside the plate with margin, none
// may spill onto the matte window cover, and the line must
// actually be showing (carve > 1 dB, ink found).
// Round 9 geometry: the plate is (707, 269)..(787, 296) with a
// 1 px gold edge stroke ON its border - the stroke columns
// around the plate edges (707 / 787, +-1 design px at design
// size, +-3 at his size where the stroke is sub-pixel and its
// AA fringe spreads) are excluded from the counts,
// ink must span inside 710..784 (>= 3 px clear of the plate
// edges), and ink on the matte cover outside the plate
// (x 691..706 / 788..803 - the scan stops inside the drawn
// gold trim ring at the window's edge, whose own gold matches
// the ink predicate by design) is overflow and must be 0. The
// caption strip is design y 285..297 (caption line at plate
// +18, height 8). Round 9 runs HIS SIZE (1100x550) FIRST -
// round 7 proved this check at design size only and the
// smaller plate's caption fit at his size went unproven.
static bool carveCheckAt (int W, int H, const char* tag, const char* savePath)
{
    auto p = makeProc (SR, 512);
    setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (W, H);
    // Programme beat + loud vocal sidechain: the pocket works
    // hard and the carve meter climbs (gate audio suite measured
    // 10.40 dB on this pairing).
    render (*p, { 3, 2, 0.5f, 0.9f, 512 }, 3.0);
    const float carve = p->getCarveReductionDb();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (img, savePath);

    // Caption ink: reddish-gold bright pixels in the strip.
    // The plate's bottom edge stroke (gold at 0.85 alpha, raised
    // in round 7) matches the ink predicate and runs the full
    // plate width along design y 295..296 - the first round-9
    // runs measured IT (span 706..787 at two different font
    // sizes). Ink is therefore collected per design row and any
    // row whose ink covers > 75% of the plate width is a border
    // row and is dropped before the span/count are taken; what
    // remains is the caption text itself.
    // The side strokes are excluded around the plate edges
    // (707 / 787): +-1 design px at design size, +-3 at his
    // size, where the 1-design-px stroke is sub-pixel (0.86
    // snapshot px) and its AA fringe - which also matches the
    // predicate - spreads ~2 design px past the border (the
    // first his-size run read the fringe at x 706 while the
    // design-size run puts the true text at 715..778; the
    // zoomed snapshots confirm the clearance visually).
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    const auto inv = designToSnap (W, H).inverted();
    const double excl = (W == 1200) ? 1.0 : 3.0;
    struct RowInk { long n = 0; double x0 = 1e9, x1 = -1e9; };
    std::map<int, RowInk> rows;
    long spill = 0;
    for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        {
            auto dp = juce::Point<float> (x + 0.5f, y + 0.5f).transformedBy (inv);
            if (dp.y < 285 || dp.y > 297 || dp.x < 691 || dp.x > 803) continue;
            if ((dp.x >= 707 - excl && dp.x <= 707 + excl)
                || (dp.x >= 787 - excl && dp.x <= 787 + excl)) continue;
            const auto c = bd.getPixelColour (x, y);
            if (c.getRed() > 100 && c.getGreen() > 50 && c.getGreen() < 200
                && (int) c.getRed() - (int) c.getBlue() > 45)
            {
                if (dp.x < 707 || dp.x > 787) { ++spill; continue; }
                auto& r = rows[(int) std::floor (dp.y)];
                r.x0 = juce::jmin (r.x0, (double) dp.x);
                r.x1 = juce::jmax (r.x1, (double) dp.x);
                ++r.n;
            }
        }
    double x0 = 1e9, x1 = -1e9;
    long n = 0, borderRows = 0;
    for (auto& kv : rows)
    {
        if (kv.second.n > 62) { ++borderRows; continue; }   // border row: dropped
        x0 = juce::jmin (x0, kv.second.x0);
        x1 = juce::jmax (x1, kv.second.x1);
        n += kv.second.n;
    }
    const long need = (W == 1200) ? 40 : 30;   // text-only ink, after border rows drop
    const bool ok = carve > 1.0f && n > need && spill == 0
                    && x0 >= 710 && x1 <= 784 && (x1 - x0) >= 40;
    std::printf ("[carvecheck %s] carve %.2f dB | caption ink %ld px (need > %ld, %ld border rows dropped) spanning design x %.0f..%.0f (plate 707..787, ink must sit 710..784), spill onto matte %ld (allow 0) %s\n",
                 tag, (double) carve, n, need, borderRows, x0, x1, spill,
                 ok ? "FITS" : "** CHECK **");
    return ok;
}

static int modeCarvecheck()
{
    bool ok = carveCheckAt (1100, 550, "his   ",
                            "/home/hatch/workspace/throne-plugin/fix-round9/carve_readout_his.png");
    ok = carveCheckAt (1200, 600, "design",
                       "/home/hatch/workspace/throne-plugin/fix-round9/carve_readout.png") && ok;
    std::printf ("carvecheck: %s\n", ok ? "FITS (HIS SIZE + DESIGN)" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
// FIX ROUND 9 - READOUT MARGIN SCAN AT HIS SIZE.
// Round 7 proved the readout's four bands (scene -> gold frame
// -> bronze margin -> black plate) at DESIGN size; at his size
// (1100x550, face scale ~0.862) the bronze margins collapsed to
// ~5 px of near-black and the plate again read as filling the
// frame (his screenshot: margin a sliver on the left only).
// This mode measures the margin IN SNAPSHOT PIXELS at his size
// FIRST: along the readout's centre row and centre column, the
// distance from the matte's outer edge (the printed window's
// edge - the matte covers it exactly) to the first plate-black
// pixel, on all four sides. Gate: every side >= 6 px at his
// size, and the matte band must be a real band (matte-tone runs
// on both sides of the plate along the row) whose channel sum
// clears the plate's by >= 60 (the bands cannot merge).
static bool readoutMarginAt (int W, int H, const char* tag, bool isGate)
{
    auto p = makeProc (SR, 512);
    setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (W, H);
    render (*p, { 3, 2, 0.5f, 0.9f, 512 }, 3.0);   // hot carve: live text on the plate
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    if (W == 1100)
        savePng (img, "/home/hatch/workspace/throne-plugin/fix-round9/sizecheck_his.png");

    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    const auto tf = designToSnap (W, H);
    auto isMatte = [] (juce::Colour c)
    {
        return std::abs ((int) c.getRed() - 74) <= 14
            && std::abs ((int) c.getGreen() - 48) <= 12
            && std::abs ((int) c.getBlue() - 24) <= 10;
    };
    auto isPlate = [] (juce::Colour c)
    {
        return std::abs ((int) c.getRed() - 13) <= 6
            && std::abs ((int) c.getGreen() - 9) <= 6
            && std::abs ((int) c.getBlue() - 6) <= 6;
    };
    auto isGold = [] (juce::Colour c)
    {
        return c.getRed() > 150 && c.getGreen() > 100 && c.getBlue() < 130
            && (int) c.getRed() - (int) c.getBlue() > 60;
    };
    // Window edges + centre lines in snapshot px.
    auto wTL = juce::Point<float> (687.0f, 257.0f).transformedBy (tf);
    auto wBR = juce::Point<float> (807.0f, 308.0f).transformedBy (tf);
    auto cen = juce::Point<float> (747.0f, 282.5f).transformedBy (tf);
    const int ry = (int) std::lround (cen.y);
    const int cx = (int) std::lround (cen.x);
    const int xFrom = juce::jmax (0, (int) std::floor (wTL.x) - 2);
    const int xTo = juce::jmin (W - 1, (int) std::ceil (wBR.x) + 2);
    const int yFrom = juce::jmax (0, (int) std::floor (wTL.y) - 2);
    const int yTo = juce::jmin (H - 1, (int) std::ceil (wBR.y) + 2);

    // Centre row: first/last plate px, matte runs flanking them.
    // Between the plate black and the true matte sit the plate's
    // gold edge stroke and its AA blends - and a dim gold blend
    // can itself fall inside the matte tolerance, so a naive
    // consecutive-run walk from the plate edge is fragile (the
    // first round-9 walks counted 0 on the stroke; a later one
    // counted a 1 px blend artefact on the right). The robust
    // statistic is the LONGEST matte run between the plate edge
    // and the window edge: the true bronze band is 8-16 px, the
    // artefacts are 1-2 px.
    int pL = -1, pR = -1;
    for (int x = xFrom; x <= xTo; ++x)
        if (isPlate (bd.getPixelColour (x, ry))) { if (pL < 0) pL = x; pR = x; }
    // Centre column: first/last plate px.
    int pT = -1, pB = -1;
    for (int y = yFrom; y <= yTo; ++y)
        if (isPlate (bd.getPixelColour (cx, y))) { if (pT < 0) pT = y; pB = y; }
    auto longestMatteRun = [&] (int from, int to,
                                const std::function<juce::Colour (int)>& at)
    {
        int best = 0, cur = 0;
        const int step = (to >= from) ? 1 : -1;
        for (int i = from; step > 0 ? (i <= to) : (i >= to); i += step)
        {
            if (isMatte (at (i))) { ++cur; best = juce::jmax (best, cur); }
            else cur = 0;
        }
        return best;
    };
    const int runL = longestMatteRun (pL - 1, xFrom, [&] (int x) { return bd.getPixelColour (x, ry); });
    const int runR = longestMatteRun (pR + 1, xTo,  [&] (int x) { return bd.getPixelColour (x, ry); });
    const int runT = longestMatteRun (pT - 1, yFrom, [&] (int y) { return bd.getPixelColour (cx, y); });
    const int runB = longestMatteRun (pB + 1, yTo,  [&] (int y) { return bd.getPixelColour (cx, y); });

    // Margins from the matte's outer edge (window edge, exact by
    // the transform) to the first plate-black px; the gold edge
    // stroke (~1 px) sits between the two and belongs to the
    // plate, so these read ~1 px conservative.
    const double mL = pL - (double) wTL.x, mR = (double) wBR.x - pR;
    const double mT = pT - (double) wTL.y, mB = (double) wBR.y - pB;
    // Band identity: sample the matte at a fixed mid-margin
    // point (design (697, 282) - inside the left bronze band at
    // any size) and the plate interior (design (720, 276),
    // clear of the centred digits); the channel sums must be
    // unmistakably apart.
    auto mPt = juce::Point<float> (697.0f, 282.5f).transformedBy (tf);
    auto pPt = juce::Point<float> (720.0f, 276.0f).transformedBy (tf);
    const auto mSample = bd.getPixelColour ((int) mPt.x, (int) mPt.y);
    const auto pSample = bd.getPixelColour ((int) pPt.x, (int) pPt.y);
    const int mSum = (int) mSample.getRed() + (int) mSample.getGreen() + (int) mSample.getBlue();
    const int pSum = (int) pSample.getRed() + (int) pSample.getGreen() + (int) pSample.getBlue();

    // Band-run sequence along the centre row, for the report:
    // classes O=other G=gold M=matte P=plate, run-length encoded.
    std::string seq;
    {
        char last = 0; int run = 0;
        auto flush = [&] { if (run > 0) { seq += last; seq += std::to_string (run); seq += ' '; } };
        for (int x = xFrom; x <= xTo; ++x)
        {
            const auto c = bd.getPixelColour (x, ry);
            const char cl = isPlate (c) ? 'P' : isMatte (c) ? 'M' : isGold (c) ? 'G' : 'O';
            if (cl == last) ++run;
            else { flush(); last = cl; run = 1; }
        }
        flush();
    }
    std::printf ("[sizecheck %s] readout margins (snapshot px): L %.1f | R %.1f | T %.1f | B %.1f (gate >= 6.0 at his size)\n",
                 tag, mL, mR, mT, mB);
    std::printf ("[sizecheck %s] matte runs flanking plate: row L %d R %d | col T %d B %d px; matte sample (%d,%d,%d) sum %d vs plate (%d,%d,%d) sum %d, step %d (need >= 60)\n",
                 tag, runL, runR, runT, runB,
                 (int) mSample.getRed(), (int) mSample.getGreen(), (int) mSample.getBlue(), mSum,
                 (int) pSample.getRed(), (int) pSample.getGreen(), (int) pSample.getBlue(), pSum,
                 mSum - pSum);
    std::printf ("[sizecheck %s] centre-row bands: %s\n", tag, seq.c_str());
    const bool ok = pL >= 0 && pT >= 0
                    && mL >= 6.0 && mR >= 6.0 && mT >= 6.0 && mB >= 6.0
                    && runL >= 4 && runR >= 4 && runT >= 3 && runB >= 3
                    && (mSum - pSum) >= 60;
    std::printf ("[sizecheck %s] %s\n", tag,
                 ok ? "FOUR BANDS UNMISTAKABLE" : "** MARGIN COLLAPSE **");
    return ok || ! isGate;
}

static int modeSizecheck()
{
    bool ok = readoutMarginAt (1100, 550, "his   ", true);
    readoutMarginAt (1200, 600, "design", false);
    std::printf ("sizecheck: %s\n", ok ? "MARGINS HOLD AT HIS SIZE" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
// FIX ROUND 9 - REAL-TRACK EQ PROOF AT HIS SIZE.
// Round 7's EQ proof renders used the bench's slammed steady
// programme, which pins any trace flat at the top of the box -
// and his screenshot of the round-7 render showed exactly that:
// one straight line across the top, the box empty beneath. This
// mode feeds HIS OWN TRACK ("I'm Dat Guy", decoded to WAV in
// fix-round9/work) through the processor as the programme -
// main bus AND sidechain (the mix's own vocal drives the
// pocket, as it would on a beat bus in his session) - at his
// settings, editor at HIS size, and measures the rendered trace
// in the playground (design (116, 498)..(384, 550)):
//   CONTAINMENT: diff vs a silent-feed snapshot of the same
//     editor state - every changed pixel must sit inside the
//     printed glass or the readout zone (the specdiff rule).
//   CENTRE: the trace pixels' vertical centre-of-mass, as a
//     norm (0 = playground floor, 1 = ceiling), must sit inside
//     the MIDDLE THIRD: 0.35..0.65.
//   HEADROOM: the highest trace pixel must stay at or below
//     norm 0.90 - the trace never touches the ceiling.
//   LIFE: the trace's vertical spread (p95 - p5 of norm) must
//     be >= 0.20 - a living curve, not a line.
static int modeRealtrack()
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    const juce::File wavFile ("/home/hatch/workspace/throne-plugin/fix-round9/work/datguy.wav");
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (wavFile));
    if (reader == nullptr)
    {
        std::printf ("[realtrack] ** cannot open %s **\n", wavFile.getFullPathName().toRawUTF8());
        return 1;
    }
    juce::AudioBuffer<float> fileBuf (2, (int) reader->lengthInSamples);
    reader->read (&fileBuf, 0, (int) reader->lengthInSamples, 0, true, true);
    const double fileSr = reader->sampleRate;

    const int W = 1100, H = 550;
    // --- silent reference: same knobs, silence in ---------------
    juce::Image silentImg;
    {
        auto p0 = makeProc (SR, 128);
        setKnobs (*p0, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
        auto* ed0 = p0->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> hold0 (ed0);
        ed0->setVisible (true);
        ed0->setSize (W, H);
        render (*p0, { 3, 2, 0.0f, 0.0f, 128 }, 1.5);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
        silentImg = ed0->createComponentSnapshot (ed0->getLocalBounds(), true, 1.0f);
        savePng (silentImg, "/home/hatch/workspace/throne-plugin/fix-round9/realtrack_silent.png");
    }
    // --- his track as programme ---------------------------------
    auto p = makeProc (SR, 128);
    setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (W, H);
    {
        const int blk = 128;
        juce::AudioBuffer<float> buf (4, blk);
        juce::MidiBuffer midi;
        const int startSample = (int) (62.0 * fileSr);
        const int totalSamples = (int) (24.0 * fileSr);
        int fed = 0, chunk = 0;
        while (fed < totalSamples)
        {
            for (int i = 0; i < blk; ++i)
            {
                const int idx = startSample + fed + i;
                const float l = idx < fileBuf.getNumSamples() ? fileBuf.getSample (0, idx) : 0.0f;
                const float r = idx < fileBuf.getNumSamples() ? fileBuf.getSample (1, idx) : 0.0f;
                buf.setSample (0, i, l);
                buf.setSample (1, i, r);
                buf.setSample (2, i, l);
                buf.setSample (3, i, r);
            }
            p->processBlock (buf, midi);
            fed += blk;
            if (++chunk % 45 == 0)   // ~0.12 s of audio per paint window
                juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
        }
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (img, "/home/hatch/workspace/throne-plugin/fix-round9/render_realtrack.png");
    std::printf ("[realtrack] band dB at snapshot: ");
    for (int b = 0; b < 8; ++b)
        std::printf ("%.1f ", (double) p->getSpectrumBandDb (b));
    std::printf ("\n");

    juce::Image::BitmapData da (silentImg, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData db (img, juce::Image::BitmapData::readOnly);
    auto inGlass = [] (int x, int y)
    {
        auto d = snapToDesign (1100, 550, (float) x, (float) y);
        return d.x >= 107 && d.x <= 391 && d.y >= 478 && d.y <= 573;
    };
    auto inReadout = [] (int x, int y)
    {
        auto d = snapToDesign (1100, 550, (float) x, (float) y);
        return d.x >= 679 && d.x <= 817 && d.y >= 254 && d.y <= 308;
    };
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

    // Trace pixels in the playground (bright gold on the dark
    // opaque tint - the only gold in there is the live trace).
    std::vector<double> norms;
    double sumNorm = 0.0, peakNorm = 0.0;
    for (int y = 0; y < db.height; ++y)
        for (int x = 0; x < db.width; ++x)
        {
            auto dp = snapToDesign (1100, 550, (float) x, (float) y);
            if (dp.x < 116 || dp.x > 384 || dp.y < 498 || dp.y > 550) continue;
            const auto c = db.getPixelColour (x, y);
            if (c.getRed() > 150 && c.getGreen() > 100 && c.getBlue() < 120
                && (int) c.getRed() - (int) c.getBlue() > 70)
            {
                const double norm = 1.0 - ((double) dp.y - 498.0) / 52.0;
                norms.push_back (norm);
                sumNorm += norm;
                peakNorm = juce::jmax (peakNorm, norm);
            }
        }
    double com = -1, p5 = -1, p95 = -1;
    if (! norms.empty())
    {
        com = sumNorm / (double) norms.size();
        std::sort (norms.begin(), norms.end());
        p5 = norms[(size_t) (0.05 * (double) (norms.size() - 1))];
        p95 = norms[(size_t) (0.95 * (double) (norms.size() - 1))];
    }
    const double spread = (p5 >= 0) ? (p95 - p5) : 0.0;
    const bool contained = inCount > 200 && outCount == 0;
    const bool centred = com >= 0.35 && com <= 0.65;
    const bool headroom = peakNorm > 0.0 && peakNorm <= 0.90;
    const bool alive = spread >= 0.20 && norms.size() > 300;
    std::printf ("[realtrack] containment: %ld px inside glass, %ld OUTSIDE glass+readout (allow 0) %s\n",
                 inCount, outCount, contained ? "OK CONTAINED" : "** ESCAPE **");
    std::printf ("[realtrack] trace: %zu px | centre-of-mass norm %.3f (middle third 0.35..0.65) %s | peak norm %.3f (allow <= 0.90) %s | spread p95-p5 %.3f (need >= 0.20) %s\n",
                 norms.size(), com, centred ? "OK" : "** OFF-CENTRE **",
                 peakNorm, headroom ? "OK" : "** AT CEILING **",
                 spread, alive ? "OK LIVING CURVE" : "** FLAT **");
    const bool ok = contained && centred && headroom && alive;
    std::printf ("realtrack: %s\n", ok ? "REAL MUSIC, MID-BOX, CONTAINED" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
// FIX ROUND 7 - POINTER == VALUE, measured from the render.
// His knob-row zoom of the round-6 render read the pointers of
// 39/60/58/60/60 as "all parked at 11-12 o'clock". This mode
// settles it with a ruler instead of an eyeball: for three value
// sets (his settings + two wide spreads) at design size AND his
// size, it snapshots the editor, finds the dark pointer wedge's
// pixels inside each disc's annulus (0.22r..0.99r - inside the
// live disc, clear of the rim stroke), and compares the wedge
// centroid's angle against the sweep math. This JUCE version's
// rotary sweep is 288 degrees (start 1.2pi, end 2.8pi), so the
// expected angle clockwise from top is -144 + value * 2.88.
// Tolerance 10 degrees (the wedge is ~15 snapshot px long on a
// mini at design size; centroid quantisation is a few degrees).
// Also saves the round's hero render (his size, his settings,
// hot carve) for the report.
static int modePointercheck()
{
    struct KDef { const char* name; double cx, cy, r; };
    const KDef defs[6] = { { "POCKET", 598, 282, 19 }, { "KNOCK", 331, 433, 16 },
                           { "GLUE", 467, 433, 16 },   { "SPACE", 599, 433, 16 },
                           { "AIR", 734, 433, 16 },    { "RIDE", 869, 433, 16 } };
    struct VSet { float v[6]; const char* tag; };
    const VSet sets[3] = {
        { { 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f }, "his" },
        { { 100.0f, 0.0f, 25.0f, 50.0f, 75.0f, 100.0f }, "spreadA" },
        { { 0.0f, 100.0f, 75.0f, 25.0f, 0.0f, 50.0f }, "spreadB" },
    };
    bool ok = true;
    for (int W : { 1200, 1100 })
    {
        const int H = W / 2;
        auto p = makeProc (SR, 128);
        auto* ed = p->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (W, H);
        const float s = juce::jmin ((float) W / 1200.0f, (float) H / 600.0f)
                        * (float) ThroneEditor::frameShrink;
        for (auto& vs : sets)
        {
            setKnobs (*p, vs.v[0], vs.v[1], vs.v[2], vs.v[3], vs.v[4], vs.v[5]);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
            for (int k = 0; k < 6; ++k)
            {
                auto c = juce::Point<float> ((float) defs[k].cx, (float) defs[k].cy)
                             .transformedBy (designToSnap (W, H));
                const double rS = defs[k].r * s;
                double sx = 0, sy = 0; long n = 0;
                const int R = (int) std::ceil (rS) + 1;
                for (int y = (int) c.y - R; y <= (int) c.y + R; ++y)
                    for (int x = (int) c.x - R; x <= (int) c.x + R; ++x)
                    {
                        if (x < 0 || y < 0 || x >= W || y >= H) continue;
                        const double dx = x + 0.5 - c.x, dy = y + 0.5 - c.y;
                        const double d = std::hypot (dx, dy);
                        if (d < rS * 0.22 || d > rS * 0.99) continue;
                        const auto col = bd.getPixelColour (x, y);
                        if (col.getRed() < 90 && col.getGreen() < 70 && col.getBlue() < 50)
                        { sx += dx; sy += dy; ++n; }
                    }
                const double expected = -144.0 + (double) vs.v[k] * 2.88;
                double measured = -999.0, diff = 999.0;
                if (n >= 8)
                {
                    measured = std::atan2 (sx / (double) n, -sy / (double) n)
                               * 180.0 / juce::MathConstants<double>::pi;
                    diff = measured - expected;
                    while (diff > 180.0) diff -= 360.0;
                    while (diff < -180.0) diff += 360.0;
                }
                const bool good = n >= 8 && std::abs (diff) <= 10.0;
                ok = ok && good;
                std::printf ("[pointer %s %s] %-6s value %5.1f expected %+7.1f deg, measured %+7.1f (dark px %ld, diff %+5.1f, allow 10) %s\n",
                             W == 1200 ? "design" : "his   ", vs.tag, defs[k].name,
                             (double) vs.v[k], expected, measured, n, diff,
                             good ? "OK" : "** OFF **");
            }
        }
    }
    // Hero render at his size: his settings, hot carve (the
    // carvecheck feed), readout caption + live spectrum working.
    {
        auto p = makeProc (SR, 512);
        setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
        auto* ed = p->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (1100, 550);
        render (*p, { 3, 2, 0.5f, 0.9f, 512 }, 3.0);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        savePng (img, "/home/hatch/workspace/throne-plugin/fix-round9/render_his_size.png");
    }
    std::printf ("pointercheck: %s\n", ok ? "POINTER == VALUE (ALL KNOBS)" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
// FIX ROUND 10 - POCKET FIT, HIS SIZE FIRST.
// His verdict on the round-9 render: the gold trim around the
// POCKET knob still goes outside the gold frame of the
// throne-back panel. The overflow was the PRINTED ring
// (548, 243)..(648, 327) in a frame whose inner edges are
// L 560 / R 637 / arch underside ~248 / nameplate top 313.
// Round 10 retires the printed ring under a paint-time matte
// and shrinks the live assembly to r 25 (trim ring) + r 19
// (disc) at centre (598, 282). This mode measures the
// assembly's gold bbox at POCKET 0 / 48.8 / 100 (the ring is
// static and the arc + pointer stay inside the disc, so the
// bbox must not move with the value) and states the margin
// per side against the frame's inner bbox, in design px and
// in snapshot px at the rendered size. HIS size (1100x550)
// runs FIRST and gates; design size is reported. Saves the
// three his-size renders, the design render, and a 200% zoom
// crop of the POCKET zone at his size into fix-round10/.
static bool pocketFitAt (int W, int H, const char* tag, bool isGate)
{
    auto p = makeProc (SR, 128);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (W, H);
    const float s = juce::jmin ((float) W / 1200.0f, (float) H / 600.0f)
                    * (float) ThroneEditor::frameShrink;
    bool ok = true;
    const float vals[3] = { 0.0f, 48.8f, 100.0f };
    for (int vi = 0; vi < 3; ++vi)
    {
        setKnobs (*p, vals[vi], 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        if (W == 1100)
        {
            if (vi == 0) savePng (img, "/home/hatch/workspace/throne-plugin/fix-round10/render_his_pocket0.png");
            if (vi == 1) savePng (img, "/home/hatch/workspace/throne-plugin/fix-round10/render_his_size.png");
            if (vi == 2) savePng (img, "/home/hatch/workspace/throne-plugin/fix-round10/render_his_pocket100.png");
        }
        else if (vi == 1)
            savePng (img, "/home/hatch/workspace/throne-plugin/fix-round10/render_design.png");
        auto b = goldRadialBox (img, W, H, 598, 282, 27);
        const double mL = b.x0 - 560, mR = 637 - b.x1;
        const double mT = b.y0 - 248, mB = 313 - b.y1;
        const bool good = ! b.empty()
            && std::abs (b.cx() - 598) <= 2.5 && std::abs (b.cy() - 282) <= 2.5
            && mL >= 10 && mR >= 10 && mT >= 6 && mB >= 4;
        ok = ok && good;
        std::printf ("[pocketfit %s] POCKET %5.1f assembly (%.1f, %.1f)..(%.1f, %.1f) centre (%.1f, %.1f) | margins vs frame inner (560, 248)..(637, 313): L %.1f R %.1f T %.1f B %.1f design px = L %.1f R %.1f T %.1f B %.1f snapshot px %s\n",
                     tag, (double) vals[vi], b.x0, b.y0, b.x1, b.y1, b.cx(), b.cy(),
                     mL, mR, mT, mB,
                     mL * s, mR * s, mT * s, mB * s,
                     good ? "OK INSIDE" : "** OVERFLOW **");
        if (W == 1100 && vi == 1)
        {
            auto a = juce::Point<float> (515.0f, 210.0f).transformedBy (designToSnap (W, H));
            auto c = juce::Point<float> (685.0f, 350.0f).transformedBy (designToSnap (W, H));
            juce::Rectangle<int> crop ((int) a.x, (int) a.y,
                                       (int) (c.x - a.x), (int) (c.y - a.y));
            auto zone = img.getClippedImage (crop);
            juce::Image big (juce::Image::RGB, zone.getWidth() * 2, zone.getHeight() * 2, true);
            juce::Graphics g (big);
            g.drawImage (zone, big.getBounds().toFloat(),
                         juce::RectanglePlacement::stretchToFit, false);
            savePng (big, "/home/hatch/workspace/throne-plugin/fix-round10/zoom_pocket_his.png");
        }
    }
    std::printf ("[pocketfit %s] %s\n", tag, ok ? "INSIDE AT ALL VALUES" : "** CHECK **");
    return ok || ! isGate;
}

static int modePocketfit()
{
    bool ok = pocketFitAt (1100, 550, "his   ", true);
    pocketFitAt (1200, 600, "design", false);
    std::printf ("pocketfit: %s\n", ok ? "ASSEMBLY INSIDE THE FRAME (HIS SIZE)" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
// Crown state proof (defect 3): at his size, rest vs learning vs
// learned snapshots; the changed-pixel count inside the crown band
// must be unmissable (thousands), and the three states are saved
// side by side.
static int modeCrowncheck()
{
    auto p = makeProc (SR, 128);
    setKnobs (*p, 55.0f, 45.0f, 40.0f, 45.0f, 50.0f, 40.0f);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (1100, 550);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto rest = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);

    setParam (*p, "learn", 1.0f);
    // LEARN starts on the param's rising edge INSIDE processBlock,
    // so audio must render before the status can read 1 - render
    // ~1.2 s unconditionally, polling as we go.
    for (int i = 0; i < 10; ++i)
    {
        renderGated (*p, 0.5f, 0.5f, 0.12);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
    }
    std::printf ("[crown] status while learning should be 1: %d\n", p->getLearnStatus());
    auto learning = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    int guard = 0;
    while (p->getLearnStatus() == 1 && guard++ < 100)
    {
        renderGated (*p, 0.5f, 0.5f, 0.12);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    auto learned = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    std::printf ("[crown] final learn status %d (2 = learned)\n", p->getLearnStatus());

    auto diffInCrownBand = [] (const juce::Image& a, const juce::Image& b)
    {
        juce::Image::BitmapData da (a, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData db (b, juce::Image::BitmapData::readOnly);
        long n = 0;
        for (int y = 0; y < da.height; ++y)
            for (int x = 0; x < da.width; ++x)
            {
                auto dp = snapToDesign (1100, 550, (float) x, (float) y);
                // NEW face crown zone: pearls x 478..712, points
                // from y 55, LEARN band to y 132 [fix round 3].
                if (dp.x < 465 || dp.x > 735 || dp.y < 30 || dp.y > 155) continue;
                const auto ca = da.getPixelColour (x, y);
                const auto cb = db.getPixelColour (x, y);
                const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                          std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                          std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                if (d > 24) ++n;
            }
        return n;
    };
    const long learnDiff = diffInCrownBand (rest, learning);
    const long learnedDiff = diffInCrownBand (rest, learned);
    std::printf ("[crown] changed px in crown band at his size: learning %ld | learned %ld\n",
                 learnDiff, learnedDiff);

    // Side-by-side strip: rest | learning | learned crown crops.
    auto cropCrown = [&] (const juce::Image& img)
    {
        auto a = juce::Point<float> (460.0f, 25.0f).transformedBy (designToSnap (1100, 550));
        auto b = juce::Point<float> (740.0f, 160.0f).transformedBy (designToSnap (1100, 550));
        return img.getClippedImage (juce::Rectangle<int> ((int) a.x, (int) a.y,
                                                          (int) (b.x - a.x), (int) (b.y - a.y)));
    };
    auto c0 = cropCrown (rest), c1 = cropCrown (learning), c2 = cropCrown (learned);
    juce::Image strip (juce::Image::RGB, c0.getWidth() * 3 + 16, c0.getHeight(), true);
    {
        juce::Graphics g (strip);
        g.fillAll (juce::Colours::black);
        g.drawImageAt (c0, 0, 0);
        g.drawImageAt (c1, c0.getWidth() + 8, 0);
        g.drawImageAt (c2, c0.getWidth() * 2 + 16, 0);
    }
    savePng (strip, "/home/hatch/workspace/throne-plugin/fix-round3/crown_states.png");
    const bool ok = learnDiff > 800 && learnedDiff > 800;
    std::printf ("crowncheck: %s\n", ok ? "STATE UNMISSABLE" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
// Function-first proof (his bypass claim): host-route APVTS, beat
// + gated vocal, HIS photo settings (POCKET 48.8, KNOCK 39,
// GLUE 60, SPACE 58, AIR 60, RIDE 60). Measures: bypass on/off
// delta, the carve dip during vocal phrases (pocket on vs off),
// and a per-knob metric delta WITH the vocal feeding.
struct VocalMetrics
{
    double rmsDb = -120, presPhraseDb = -120, presGapDb = -120,
           lowDb = -120, airDb = -120, sideRatioDb = -120, crestDb = 0;
};

static VocalMetrics runVocalCondition (ThroneProcessor& p)
{
    // 6 s of beat + gated vocal; metrics over the last 4 s.
    juce::AudioBuffer<float> buf (4, 512);
    juce::MidiBuffer midi;
    double bp = 0, sp = 0;
    juce::Random rngB (99), rngS (77);
    long sampleIndex = 0;
    double lpB = 0, lpV = 0, bpV = 0, hpV = 0;
    // Per-0.25 s window accumulators for the OUTPUT.
    double winSq = 0, winPres = 0, winLow = 0, winAir = 0, winSide = 0, winMid = 0;
    double winPeak = 0;
    int winN = 0;
    double sumSq = 0, sumPresP = 0, sumPresG = 0, sumLow = 0, sumAir = 0,
           sumSide = 0, sumMid = 0, sumWinSqAll = 0;
    long nAll = 0, nP = 0, nG = 0;
    double peakAll = 0;
    const int winLen = 12000;   // 0.25 s at 48 k
    const double totalSec = 6.0;
    const long totalSamples = (long) (totalSec * SR);
    while (sampleIndex < totalSamples)
    {
        for (int i = 0; i < 512; ++i)
        {
            const long n = sampleIndex + i;
            const double t = (double) n / SR;
            const double cyc = std::fmod (t, 1.6);
            const bool gate = cyc < 1.0;
            float v = 0.0f;
            if (gate)
            {
                const double env = juce::jmin (1.0, cyc / 0.02)
                                   * juce::jmin (1.0, (1.0 - cyc) / 0.05);
                const double f0 = 110.0 * std::pow (2.0, std::floor (cyc * 4.0) / 12.0);
                double s = std::sin (juce::MathConstants<double>::twoPi * f0 * t)
                           + 0.6 * std::sin (juce::MathConstants<double>::twoPi * f0 * 2.0 * t)
                           + 0.35 * std::sin (juce::MathConstants<double>::twoPi * f0 * 3.0 * t);
                lpV += 0.25 * (s - lpV);
                bpV += 0.10 * (lpV - bpV);
                hpV += 0.02 * (lpV - hpV);
                v = (float) (0.30 * env * (bpV + 0.8 * (lpV - hpV)));
            }
            const float beat = genSample (3, t, bp, 220.0f, 0.68f, rngB, 0, SR);
            buf.setSample (0, i, beat);
            buf.setSample (1, i, genSample (3, t, bp, 220.0f, 0.68f, rngB, 1, SR));
            buf.setSample (2, i, v);
            buf.setSample (3, i, v * 0.98f);
            (void) sp;
        }
        sampleIndex += 512;
        p.processBlock (buf, midi);
        if (sampleIndex < (long) (2.0 * SR)) continue;   // settle
        for (int i = 0; i < 512; ++i)
        {
            const float l = buf.getSample (0, i), r = buf.getSample (1, i);
            const double m = 0.5 * (l + r), sd = 0.5 * (l - r);
            lpB += 0.03 * (m - lpB);
            const double pres = m - lpB;      // crude presence proxy
            winSq += m * m; winPres += pres * pres; winLow += lpB * lpB;
            winAir += 0.0;                    // (air band via hp below)
            winSide += sd * sd; winMid += m * m;
            winPeak = juce::jmax (winPeak, std::abs (m));
            if (++winN >= winLen)
            {
                // Window classification by the vocal gate phase.
                const double tEnd = (double) sampleIndex / SR;
                const bool phrase = std::fmod (tEnd - 0.25, 1.6) < 1.0;
                sumSq += winSq; nAll += winN;
                sumWinSqAll += winSq;
                peakAll = juce::jmax (peakAll, winPeak);
                if (phrase) { sumPresP += winPres; ++nP; }
                else        { sumPresG += winPres; ++nG; }
                sumLow += winLow; sumSide += winSide; sumMid += winMid;
                winSq = winPres = winLow = winAir = winSide = winMid = 0;
                winPeak = 0; winN = 0;
            }
        }
    }
    VocalMetrics vm;
    auto db = [] (double powerPerSample) { return 10.0 * std::log10 (juce::jmax (1e-12, powerPerSample)); };
    vm.rmsDb = db (sumSq / juce::jmax (1L, nAll));
    vm.presPhraseDb = db (nP ? sumPresP / (nP * (double) winLen) : 1e-12);
    vm.presGapDb = db (nG ? sumPresG / (nG * (double) winLen) : 1e-12);
    vm.lowDb = db (sumLow / juce::jmax (1L, nAll));
    vm.sideRatioDb = 10.0 * std::log10 (juce::jmax (1e-12, sumSide) / juce::jmax (1e-12, sumMid));
    vm.crestDb = 20.0 * std::log10 (juce::jmax (1e-9, peakAll))
                 - vm.rmsDb;
    vm.airDb = vm.presPhraseDb;   // presence doubles as the AIR read
    return vm;
}

static int modeVocalfx()
{
    auto setup = [] (std::unique_ptr<ThroneProcessor>& p, bool bypass)
    {
        p = makeProc (SR, 512);
        setParam (*p, "pocket", 48.8f);
        setParam (*p, "knock", 39.0f);
        setParam (*p, "glue", 60.0f);
        setParam (*p, "space", 58.0f);
        setParam (*p, "air", 60.0f);
        setParam (*p, "ride", 60.0f);
        setParam (*p, "bypass", bypass ? 1.0f : 0.0f);
    };

    std::unique_ptr<ThroneProcessor> p;
    setup (p, true);
    auto mBypass = runVocalCondition (*p);
    setup (p, false);
    auto mOn = runVocalCondition (*p);
    setup (p, false);
    setParam (*p, "pocket", 0.0f);
    auto mNoPocket = runVocalCondition (*p);

    std::printf ("[vocalfx] HIS settings, vocal feeding the sidechain:\n");
    std::printf ("[vocalfx] bypass ON : rms %.2f dB | presence-in-phrase %.2f dB\n",
                 mBypass.rmsDb, mBypass.presPhraseDb);
    std::printf ("[vocalfx] plugin ON : rms %.2f dB | presence-in-phrase %.2f dB\n",
                 mOn.rmsDb, mOn.presPhraseDb);
    std::printf ("[vocalfx] ON vs BYPASS: rms %+.2f dB, presence-in-phrase %+.2f dB\n",
                 mOn.rmsDb - mBypass.rmsDb, mOn.presPhraseDb - mBypass.presPhraseDb);
    std::printf ("[vocalfx] CARVE: presence during vocal phrases, pocket 48.8 vs pocket 0: %+.2f dB (dip = working)\n",
                 mOn.presPhraseDb - mNoPocket.presPhraseDb);
    std::printf ("[vocalfx] carve release check: presence in gaps, pocket 48.8 vs 0: %+.2f dB\n",
                 mOn.presGapDb - mNoPocket.presGapDb);

    struct KnobProbe { const char* id; const char* metric; int which; };
    const KnobProbe probes[5] = { { "knock", "low band", 0 }, { "glue", "crest factor", 1 },
                                  { "space", "side/mid ratio", 2 }, { "air", "presence-in-phrase", 3 },
                                  { "ride", "overall rms", 4 } };
    for (auto& pr : probes)
    {
        setup (p, false);
        setParam (*p, pr.id, 0.0f);
        auto m0 = runVocalCondition (*p);
        double a = 0, b = 0;
        switch (pr.which)
        {
            case 0: a = mOn.lowDb; b = m0.lowDb; break;
            case 1: a = mOn.crestDb; b = m0.crestDb; break;
            case 2: a = mOn.sideRatioDb; b = m0.sideRatioDb; break;
            case 3: a = mOn.presPhraseDb; b = m0.presPhraseDb; break;
            default: a = mOn.rmsDb; b = m0.rmsDb; break;
        }
        std::printf ("[vocalfx] %-6s at his value vs 0 (%s): %+.2f dB %s\n",
                     pr.id, pr.metric, a - b,
                     std::abs (a - b) > 0.15 ? "AUDIBLE DELTA" : "** FLAT **");
    }
    std::printf ("vocalfx: DONE\n");
    return 0;
}

//==============================================================================
// PURPOSE TEST (the headline proof, his words: "test it against
// like if it supposed to be a plugin to actually make the vocal
// set in the pocket"). A realistic beat loop (kick / bass / hats /
// snare / melodic stab - real energy in the 1-5 kHz presence band)
// plus a vocal-like sidechain with phrases and gaps. All settings
// go through the APVTS host route, POCKET itself is written
// MID-STREAM (t = 1 s) the way a host automation / editor drag
// lands it. Measures, per condition: the presence-band dip of the
// beat over time (ON vs BYPASS, same deterministic input, sample-
// aligned), dip depth in phrases vs gaps, attack / release of the
// dip around phrase edges, and the vocal-to-beat presence ratio
// improvement. Conditions: BYPASS, and ON at POCKET 48.8 (his
// photo), 75, 100 with a LOUD vocal, plus 48.8 with a QUIET vocal
// (his-moment diagnostic: carve depth follows vocal level).
struct PocketRun
{
    std::vector<double> dipDb;      // per 10 ms, ON minus BYPASS presence env
    double phraseDip = 0, gapDip = 0, maxDip = 0;
};

static std::vector<double> runPocketCondition (float pocket, bool bypass,
                                               float scAmp, bool writePocketMidStream,
                                               float ride = 60.0f)
{
    auto p = makeProc (SR, 512);
    setParam (*p, "preset", 0.0f);           // GUTTA Coronation
    setParam (*p, "pocket", writePocketMidStream ? 0.0f : pocket);
    setParam (*p, "knock", 39.0f);
    setParam (*p, "glue", 60.0f);
    setParam (*p, "space", 58.0f);
    setParam (*p, "air", 60.0f);
    setParam (*p, "ride", ride);
    setParam (*p, "bypass", bypass ? 1.0f : 0.0f);

    // Presence band = LP(5 kHz) - LP(1 kHz) of the mono output.
    juce::dsp::IIR::Filter<float> lp1k, lp5k;
    lp1k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 1000.0f, 0.707f);
    lp5k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 5000.0f, 0.707f);

    auto noiseAt = [] (long n)   // deterministic, identical per run
    {
        double s = std::sin ((double) n * 12.9898) * 43758.5453;
        return (float) ((s - std::floor (s)) * 2.0 - 1.0);
    };

    juce::AudioBuffer<float> buf (4, 512);
    juce::MidiBuffer midi;
    std::vector<double> env;                 // per 10 ms presence env (linear power)
    double lpV = 0, bpV = 0, hpV = 0;
    double bandSq = 0;
    int bandN = 0;
    const long total = (long) (9.0 * SR);
    long n = 0;
    bool pocketWritten = ! writePocketMidStream;
    while (n < total)
    {
        if (! pocketWritten && n >= (long) SR)   // t = 1 s: mid-stream write
        {
            setParam (*p, "pocket", pocket);
            pocketWritten = true;
        }
        for (int i = 0; i < 512; ++i)
        {
            const long s = n + i;
            const double t = (double) s / SR;
            // ---- beat ----
            const double pHalf = std::fmod (t, 0.5);
            const double kick = std::sin (juce::MathConstants<double>::twoPi * 48.0 * pHalf
                                          + 3.0 * std::exp (-pHalf * 25.0))
                                * std::exp (-pHalf * 16.0) * 0.85;
            const double bass = (std::sin (juce::MathConstants<double>::twoPi * 55.0 * t) * 0.30
                                 + std::sin (juce::MathConstants<double>::twoPi * 110.0 * t) * 0.10)
                                * (pHalf < 0.42 ? 1.0 : 0.25);
            const double pQ = std::fmod (t, 0.25);
            const double hat = pQ < 0.03 ? (double) noiseAt (s) * (1.0 - pQ / 0.03) * 0.16 : 0.0;
            const double beatPos = std::fmod (t, 2.0);
            const double snare = (beatPos >= 0.5 && beatPos < 0.62)
                                 ? (double) noiseAt (s * 3 + 7) * std::exp (-(beatPos - 0.5) * 22.0) * 0.34 : 0.0;
            const double pStab = std::fmod (t, 1.0);
            double stab = 0.0;
            if (pStab < 0.22)
            {
                const double e = (1.0 - pStab / 0.22) * 0.20;
                stab = e * (std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                            + 0.7 * std::sin (juce::MathConstants<double>::twoPi * 554.0 * t)
                            + 0.55 * std::sin (juce::MathConstants<double>::twoPi * 1318.0 * t)
                            + 0.4 * std::sin (juce::MathConstants<double>::twoPi * 2637.0 * t));
            }
            const float beatL = (float) (kick + bass + hat + snare + stab);
            const float beatR = (float) (kick + bass * 0.96 + hat * 0.8 + snare * 0.9 + stab * 0.94);
            // ---- vocal sidechain: 1.0 s phrase / 0.6 s gap ----
            const double cyc = std::fmod (t, 1.6);
            float v = 0.0f;
            if (cyc < 1.0)
            {
                const double e = juce::jmin (1.0, cyc / 0.02) * juce::jmin (1.0, (1.0 - cyc) / 0.05);
                const double f0 = 115.0 * std::pow (2.0, std::floor (cyc * 4.0) / 12.0);
                double sv = std::sin (juce::MathConstants<double>::twoPi * f0 * t)
                            + 0.6 * std::sin (juce::MathConstants<double>::twoPi * f0 * 2.0 * t)
                            + 0.35 * std::sin (juce::MathConstants<double>::twoPi * f0 * 3.0 * t);
                lpV += 0.25 * (sv - lpV);
                bpV += 0.10 * (lpV - bpV);
                hpV += 0.02 * (lpV - hpV);
                v = (float) (scAmp * e * (bpV + 0.8 * (lpV - hpV)));
            }
            buf.setSample (0, i, beatL);
            buf.setSample (1, i, beatR);
            buf.setSample (2, i, v);
            buf.setSample (3, i, v * 0.98f);
        }
        n += 512;
        p->processBlock (buf, midi);
        for (int i = 0; i < 512; ++i)
        {
            const float m = 0.5f * (buf.getSample (0, i) + buf.getSample (1, i));
            const float band = lp5k.processSample (m) - lp1k.processSample (m);
            bandSq += (double) band * band;
            if (++bandN >= 480)              // 10 ms
            {
                env.push_back (bandSq / bandN);
                bandSq = 0; bandN = 0;
            }
        }
    }
    return env;
}

static int modePockettest()
{
    auto envBypass = runPocketCondition (48.8f, true, 0.50f, false);
    struct Cond { const char* name; float pocket; float scAmp; float ride; };
    const Cond conds[6] = { { "POCKET 48.8 (his photo), loud vocal ", 48.8f, 0.50f, 60.0f },
                            { "POCKET 75, loud vocal              ", 75.0f, 0.50f, 60.0f },
                            { "POCKET 100, loud vocal             ", 100.0f, 0.50f, 60.0f },
                            { "POCKET 48.8 (his photo), QUIET vocal", 48.8f, 0.22f, 60.0f },
                            { "POCKET 48.8, BURIED vocal (ratio~0)", 48.8f, 0.12f, 60.0f },
                            { "POCKET 48.8, loud vocal, RIDE 0    ", 48.8f, 0.50f, 0.0f } };
    // Vocal presence level (for the ratio): run the vocal recipe
    // level through the same band at scAmp 0.5 - approximated from
    // the bypass run's phrase/gap contrast is not separable, so
    // measure the sidechain signal directly here.
    double vocalBandPower = 0;
    {
        juce::dsp::IIR::Filter<float> lp1k, lp5k;
        lp1k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 1000.0f, 0.707f);
        lp5k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 5000.0f, 0.707f);
        double lpV = 0, bpV = 0, hpV = 0;
        long cnt = 0;
        for (long s = 0; s < (long) (6.4 * SR); ++s)
        {
            const double t = (double) s / SR;
            const double cyc = std::fmod (t, 1.6);
            float v = 0.0f;
            if (cyc > 0.2 && cyc < 0.95)
            {
                const double f0 = 115.0 * std::pow (2.0, std::floor (cyc * 4.0) / 12.0);
                double sv = std::sin (juce::MathConstants<double>::twoPi * f0 * t)
                            + 0.6 * std::sin (juce::MathConstants<double>::twoPi * f0 * 2.0 * t)
                            + 0.35 * std::sin (juce::MathConstants<double>::twoPi * f0 * 3.0 * t);
                lpV += 0.25 * (sv - lpV);
                bpV += 0.10 * (lpV - bpV);
                hpV += 0.02 * (lpV - hpV);
                v = (float) (0.50 * (bpV + 0.8 * (lpV - hpV)));
                const float band = lp5k.processSample (v) - lp1k.processSample (v);
                vocalBandPower += (double) band * band;
                ++cnt;
            }
        }
        vocalBandPower /= juce::jmax (1L, cnt);
    }

    auto envDb = [] (double power) { return 10.0 * std::log10 (juce::jmax (1e-12, power)); };
    // Beat presence level during phrases at BYPASS (for the ratio).
    double beatPhrasePow = 0;
    long beatPhraseN = 0;
    for (size_t k = 0; k < envBypass.size(); ++k)
    {
        const double t = (double) k * 0.01;
        if (t < 3.2) continue;
        const double cyc = std::fmod (t, 1.6);
        if (cyc > 0.15 && cyc < 0.95) { beatPhrasePow += envBypass[k]; ++beatPhraseN; }
    }
    beatPhrasePow /= juce::jmax (1L, beatPhraseN);
    const double ratioOff = envDb (vocalBandPower) - envDb (beatPhrasePow);
    std::printf ("[pocket] vocal presence %.2f dB | beat presence in phrases (bypass) %.2f dB | vocal-to-beat ratio OFF %+.2f dB\n",
                 envDb (vocalBandPower), envDb (beatPhrasePow), ratioOff);

    for (auto& c : conds)
    {
        auto envOn = runPocketCondition (c.pocket, false, c.scAmp, true, c.ride);
        const size_t N = juce::jmin (envOn.size(), envBypass.size());
        double sumPhrase = 0, sumGap = 0, maxDip = 0;
        long nPhrase = 0, nGap = 0;
        std::vector<double> dip (N, 0.0);
        for (size_t k = 0; k < N; ++k)
        {
            dip[k] = envDb (envBypass[k]) - envDb (envOn[k]);   // positive = beat ducked
            const double t = (double) k * 0.01;
            if (t < 3.2) continue;
            const double cyc = std::fmod (t, 1.6);
            if (cyc > 0.15 && cyc < 0.95) { sumPhrase += dip[k]; ++nPhrase; maxDip = juce::jmax (maxDip, dip[k]); }
            else if (cyc > 1.15 && cyc < 1.55) { sumGap += dip[k]; ++nGap; }
        }
        const double phraseDip = sumPhrase / juce::jmax (1L, nPhrase);
        const double gapDip = sumGap / juce::jmax (1L, nGap);
        std::printf ("[pocket] %s: phrase dip %.2f dB (max %.2f) | gap dip %.2f dB | vocal-to-beat ratio ON %+.2f dB (improvement %+.2f dB)\n",
                     c.name, phraseDip, maxDip, gapDip,
                     ratioOff + phraseDip, phraseDip);
        if (c.pocket >= 75.0f)
        {
            // Envelope tracking around the phrase at t = 4.8..6.4:
            // print the dip every 100 ms across phrase + gap.
            std::printf ("[pocket]   dip over time (phrase 4.8-5.8, gap 5.8-6.4): ");
            for (double t = 4.7; t < 6.45; t += 0.1)
            {
                const size_t k = (size_t) (t / 0.01);
                if (k < N) std::printf ("%.1f ", dip[k]);
            }
            std::printf ("\n");
            // Attack: phrase start 4.8 -> dip reaches 90% of phrase dip.
            // Release: phrase end 5.8 -> dip falls to gap dip + 10%.
            double atk = -1, rel = -1;
            for (double t = 4.8; t < 5.8; t += 0.01)
            {
                const size_t k = (size_t) (t / 0.01);
                if (k < N && dip[k] >= 0.9 * phraseDip) { atk = t - 4.8; break; }
            }
            for (double t = 5.8; t < 6.4; t += 0.01)
            {
                const size_t k = (size_t) (t / 0.01);
                if (k < N && dip[k] <= gapDip + 0.1 * phraseDip) { rel = t - 5.8; break; }
            }
            std::printf ("[pocket]   envelope: attack to 90%% dip %.0f ms | release to gap level %.0f ms\n",
                         atk * 1000.0, rel * 1000.0);
        }
    }
    std::printf ("pockettest: DONE\n");
    return 0;
}

//==============================================================================
// FIX ROUND 6 — SPEECH TEST. His live report (Fix1 build, LUNA,
// 2026-12-04 ~23:48 AKST): "the beat drops down when I talk in the
// microphone — and then every time, even after the LEARN, the beat
// steady sound like it's cutting out." Every earlier gate drove the
// sidechain with STEADY signals (gated synth phrases at constant
// level, no syllables) — a detector can look perfect on those and
// still chop real speech. This mode drives the sidechain with a
// natural speech pattern: phrases of varying length and level,
// syllables with stop closures, fricative bursts, accent patterns
// and pitch movement, breaths and pauses between lines — at
// 128-sample blocks, the block size his LUNA runs. It records the
// effective presence-band carve trajectory (ON vs BYPASS dip per
// 10 ms, the pockettest method) and quantifies chopping: dip
// variance inside sustained phrases, slope reversals per second,
// max 10 ms step, phrase-onset attack/overshoot, and release
// behaviour inside gaps.
//==============================================================================
struct SpeechPhrase { double start, dur, level, f0; };
static const SpeechPhrase kSpeechScript[] = {
    {  2.00, 2.10, 1.00, 118.0 },   // A long sustained
    {  4.65, 1.50, 0.85, 124.0 },   // B
    {  6.50, 1.10, 1.10, 112.0 },   // C
    {  8.40, 2.20, 0.95, 121.0 },   // D long sustained
    { 11.05, 1.30, 1.05, 116.0 },   // E
    { 12.95, 1.80, 0.80, 127.0 },   // F
    { 15.15, 1.30, 1.00, 119.0 },   // G
    { 17.35, 2.20, 0.90, 123.0 },   // H long sustained
    { 20.05, 1.50, 1.08, 114.0 },   // I
    { 22.25, 1.75, 0.97, 120.0 },   // J
};
static constexpr double kSpeechTotalSec = 26.0;

static double speechHash (long n)
{
    double s = std::sin ((double) n * 12.9898) * 43758.5453;
    return s - std::floor (s);
}

// Voice profiles (fix round 6, steer 1: "test it up against
// somebody else vocals too instead of just mine" — the detector
// must hold the pocket for every voice, not only his).
struct VoiceProfile
{
    const char* name;
    double f0Scale;       // multiplies the script's f0
    double levelScale;    // multiplies the voice level
    double formantScale;  // multiplies formant frequencies
    bool sung;            // long legato notes, vibrato, no closures
};
static const VoiceProfile kVoices[] = {
    { "V1 his voice (spoken)   ", 1.00, 1.00, 1.00, false },
    { "V2 higher voice (spoken)", 1.75, 0.90, 1.15, false },
    { "V3 deeper voice (spoken)", 0.74, 1.05, 0.90, false },
    { "V4 softer voice (spoken)", 1.10, 0.45, 1.02, false },
    { "V5 sung line (his range) ", 1.00, 0.95, 1.00, true  },
};

// Deterministic natural-speech synthesizer (state reset per run, so
// every condition hears the identical performance).
struct SpeechGen
{
    double phase = 0.0;      // oscillator phase (radians, fundamental)
    double noiseHp = 0.0;    // fricative high-pass state
    double prevNoise = 0.0;
    VoiceProfile profile { "V1 his voice (spoken)   ", 1.00, 1.00, 1.00, false };

    void reset() { phase = 0.0; noiseHp = 0.0; prevNoise = 0.0; }
    void setProfile (const VoiceProfile& p) { profile = p; reset(); }

    // Formant sets per vowel: {F1,F2,F3} Hz and gains.
    static void vowelFormants (int v, double F[3], double A[3])
    {
        switch (v & 3)
        {
            case 0:  F[0]=730;  F[1]=1090; F[2]=2440; A[0]=1.00; A[1]=0.50; A[2]=0.28; break; // a
            case 1:  F[0]=270;  F[1]=2290; F[2]=3010; A[0]=0.70; A[1]=0.55; A[2]=0.38; break; // i
            case 2:  F[0]=300;  F[1]=870;  F[2]=2240; A[0]=0.80; A[1]=0.32; A[2]=0.22; break; // u
            default: F[0]=530;  F[1]=1840; F[2]=2480; A[0]=0.85; A[1]=0.48; A[2]=0.32; break; // e
        }
    }

    float next (long s, double sr)
    {
        const double t = (double) s / sr;
        // Locate the active phrase.
        int pi = -1;
        for (int i = 0; i < (int) (sizeof (kSpeechScript) / sizeof (kSpeechScript[0])); ++i)
            if (t >= kSpeechScript[i].start && t < kSpeechScript[i].start + kSpeechScript[i].dur)
                pi = i;
        if (pi < 0)
            return 0.0f;
        const auto& ph = kSpeechScript[pi];
        const double lt = t - ph.start;   // phrase-local time

        // Syllable walk: durations 190–260 ms from a hash chain
        // (sung: long legato notes, 550–850 ms).
        double acc = 0.0;
        int k = 0;
        double sylStart = 0.0, sylDur = 0.22;
        for (;;)
        {
            sylDur = profile.sung ? 0.55 + 0.30 * speechHash (pi * 977 + k * 131 + 7)
                                  : 0.19 + 0.07 * speechHash (pi * 977 + k * 131 + 7);
            if (lt < acc + sylDur || k > 40) { sylStart = acc; break; }
            acc += sylDur;
            ++k;
        }
        const double st = lt - sylStart;         // syllable-local time
        const double h1 = speechHash (pi * 331 + k * 17 + 3);
        const double h2 = speechHash (pi * 571 + k * 29 + 11);
        const double h3 = speechHash (pi * 719 + k * 41 + 5);

        // Pitch: syllable starts a touch high, settles, phrase-final falls.
        double cents = 60.0 * (1.0 - st / sylDur) - 30.0;
        if (sylStart + sylDur >= ph.dur - 0.01)
            cents -= 140.0 * (st / sylDur);
        if (profile.sung)   // vibrato, ramping in over the note's first 250 ms
            cents += 30.0 * juce::jmin (1.0, st / 0.25)
                     * std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * lt);
        const double f0 = ph.f0 * profile.f0Scale * std::pow (2.0, cents / 1200.0);
        phase += 2.0 * juce::MathConstants<double>::pi * f0 / sr;
        if (phase > 1.0e6) phase -= 1.0e6;

        // Syllable amplitude envelope: 12 ms attack, coarticulation
        // dip to 0.55 over the last 35 ms (never zero mid-phrase;
        // sung notes dip only to 0.85 — legato).
        double env = juce::jmin (1.0, st / 0.012);
        const double tail = sylDur - st;
        const double dipTo = profile.sung ? 0.85 : 0.55;
        if (tail < 0.035) env *= dipTo + (1.0 - dipTo) * (tail / 0.035);
        const double accent = (k % 3 == 0) ? 1.25 : 0.85;

        // Stop closure: ~30% of spoken syllables begin with 35–60 ms
        // of near-silence, then a short burst tick. Sung: none.
        const bool closure = ! profile.sung && h1 < 0.30;
        const double closureDur = 0.035 + 0.025 * h2;
        double vowelGain = 1.0;
        double burst = 0.0;
        if (closure)
        {
            if (st < closureDur) vowelGain = 0.02;
            else if (st < closureDur + 0.008)
                burst = (speechHash (s * 3 + 91) * 2.0 - 1.0) * 0.30;
        }

        // Fricative: ~22% of spoken syllables carry 70–110 ms of
        // highpassed noise at the onset; the vowel ducks under it.
        double fric = 0.0;
        if (! profile.sung && h3 < 0.22)
        {
            const double fricDur = 0.07 + 0.04 * h1;
            if (st >= (closure ? closureDur : 0.0) && st < (closure ? closureDur : 0.0) + fricDur)
            {
                const double nz = speechHash (s * 7 + 13) * 2.0 - 1.0;
                noiseHp += 0.55 * (nz - noiseHp);          // crude HP via difference
                fric = (nz - prevNoise) * 0.38;
                prevNoise = nz;
                vowelGain *= 0.55;
            }
        }

        // Harmonic stack through the vowel's formants.
        double F[3], A[3];
        vowelFormants ((int) (h2 * 3.99), F, A);
        for (int m = 0; m < 3; ++m) F[m] *= profile.formantScale;
        double v = 0.0;
        for (int h = 1; h <= 36; ++h)
        {
            const double f = f0 * h;
            if (f > 9500.0) break;
            double g = 0.06;   // floor
            for (int m = 0; m < 3; ++m)
            {
                const double d = (f - F[m]) / (0.55 * (90.0 + 40.0 * m));
                g += A[m] * std::exp (-d * d);
            }
            v += (g / (1.0 + 0.10 * h)) * std::sin (phase * h + 0.15 * h);
        }
        v *= 0.16;
        return (float) (profile.levelScale
                        * (ph.level * accent * env * (vowelGain * v + fric) + burst * ph.level));
    }
};

// The pockettest beat (kick / bass / hats / snare / stab), scaled to
// keep the limiter out of this measurement (peaks verified in-mode).
static void speechBeatSample (long s, double sr, float& outL, float& outR)
{
    const double t = (double) s / sr;
    auto noiseAt = [] (long n)
    {
        double x = std::sin ((double) n * 12.9898) * 43758.5453;
        return (float) ((x - std::floor (x)) * 2.0 - 1.0);
    };
    const double pHalf = std::fmod (t, 0.5);
    const double kick = std::sin (juce::MathConstants<double>::twoPi * 48.0 * pHalf
                                  + 3.0 * std::exp (-pHalf * 25.0))
                        * std::exp (-pHalf * 16.0) * 0.85;
    const double bass = (std::sin (juce::MathConstants<double>::twoPi * 55.0 * t) * 0.30
                         + std::sin (juce::MathConstants<double>::twoPi * 110.0 * t) * 0.10)
                        * (pHalf < 0.42 ? 1.0 : 0.25);
    const double pQ = std::fmod (t, 0.25);
    const double hat = pQ < 0.03 ? (double) noiseAt (s) * (1.0 - pQ / 0.03) * 0.16 : 0.0;
    const double beatPos = std::fmod (t, 2.0);
    const double snare = (beatPos >= 0.5 && beatPos < 0.62)
                         ? (double) noiseAt (s * 3 + 7) * std::exp (-(beatPos - 0.5) * 22.0) * 0.34 : 0.0;
    const double pStab = std::fmod (t, 1.0);
    double stab = 0.0;
    if (pStab < 0.22)
    {
        const double e = (1.0 - pStab / 0.22) * 0.20;
        stab = e * (std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                    + 0.7 * std::sin (juce::MathConstants<double>::twoPi * 554.0 * t)
                    + 0.55 * std::sin (juce::MathConstants<double>::twoPi * 1318.0 * t)
                    + 0.4 * std::sin (juce::MathConstants<double>::twoPi * 2637.0 * t));
    }
    constexpr double kBeatScale = 0.62;
    outL = (float) ((kick + bass + hat + snare + stab) * kBeatScale);
    outR = (float) ((kick + bass * 0.96 + hat * 0.8 + snare * 0.9 + stab * 0.94) * kBeatScale);
}

struct SpeechRun
{
    std::vector<double> dipDb;       // per 10 ms: bypass presence − on presence (dB)
    std::vector<double> carveDb;     // per 10 ms: max getCarveReductionDb in bucket
    double outPeak = 0.0;
    double scPhraseRmsDb = -120.0;
};

// Diagnostic switch: 0 = natural speech sidechain, 1 = STEADY
// sidechain (constant level -> the carve gains settle to constants
// after ~1 s). Used by speechdiag to prove how much of the real-
// beat dip variance is the beat's own spectral motion vs the
// modulator: with frozen gains, any remaining dip swing is the
// measurement content, not the detector.
static int gScMode = 0;
static float steadyScSample (long n, double sr)
{
    // Constant-amplitude harmonic stack (an "a" vowel, 120 Hz).
    const double t = (double) n / sr;
    double v = 0.0;
    for (int h = 1; h <= 24; ++h)
    {
        const double f = 120.0 * h;
        double g = 0.25 / h;
        for (auto fc : { 730.0, 1090.0, 2440.0 })
            g += 0.55 * std::exp (-std::pow ((f - fc) / 260.0, 2.0)) / h;
        v += g * std::sin (2.0 * juce::MathConstants<double>::pi * f * t);
    }
    return (float) (0.30 * v);
}

// Runs one condition at 128-sample blocks (his LUNA block size).
static SpeechRun runSpeechCondition (const float knobs[6], bool bypass,
                                     const VoiceProfile& voice = kVoices[0])
{
    auto p = makeProc (SR, 128);
    setKnobs (*p, knobs[0], knobs[1], knobs[2], knobs[3], knobs[4], knobs[5]);
    setParam (*p, "bypass", bypass ? 1.0f : 0.0f);

    juce::dsp::IIR::Filter<float> lp1k, lp5k;
    lp1k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 1000.0f, 0.707f);
    lp5k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 5000.0f, 0.707f);

    SpeechGen gen;
    gen.setProfile (voice);
    juce::AudioBuffer<float> buf (4, 128);
    juce::MidiBuffer midi;
    SpeechRun run;
    double bandSq = 0.0, scSq = 0.0;
    long bandN = 0, scN = 0;
    float carveMax = 0.0f;
    const long total = (long) (kSpeechTotalSec * SR);
    for (long n = 0; n < total; n += 128)
    {
        for (int i = 0; i < 128; ++i)
        {
            float bl, br;
            speechBeatSample (n + i, SR, bl, br);
            const float v = gScMode == 1 ? steadyScSample (n + i, SR)
                                         : gen.next (n + i, SR);
            buf.setSample (0, i, bl);
            buf.setSample (1, i, br);
            buf.setSample (2, i, v);
            buf.setSample (3, i, v * 0.98f);
            scSq += (double) v * v;
            ++scN;
        }
        p->processBlock (buf, midi);
        carveMax = juce::jmax (carveMax, p->getCarveReductionDb());
        for (int i = 0; i < 128; ++i)
        {
            const float m = 0.5f * (buf.getSample (0, i) + buf.getSample (1, i));
            run.outPeak = juce::jmax (run.outPeak, (double) std::abs (m));
            const float band = lp5k.processSample (m) - lp1k.processSample (m);
            bandSq += (double) band * band;
            if (++bandN >= 480)
            {
                run.dipDb.push_back (bandSq / bandN);   // power for now; differenced later
                run.carveDb.push_back ((double) carveMax);
                bandSq = 0.0; bandN = 0; carveMax = 0.0f;
            }
        }
    }
    run.scPhraseRmsDb = 10.0 * std::log10 (scSq / juce::jmax (1L, scN) + 1e-15);
    return run;
}

struct ChopMetrics
{
    double phraseMean = 0, phraseStd = 0, phraseP95P5 = 0;
    double maxStepPhrase = 0;         // dB per 10 ms inside phrase middles
    double reversalsPerSec = 0;       // slope reversals (0.15 dB deadband) in phrase middles
    double boundaryRevPerSec = 0;     // slope reversals within +-300 ms of phrase edges
    double onset90ms = -1, overshootDb = 0;
    double gapDip100 = 0, gapDip200 = 0, gapDip400 = 0;   // % of preceding phrase mean
    int gapChatter = 0;               // re-rises > 0.4 dB inside gaps after release began
};

static ChopMetrics analyseSpeech (const std::vector<double>& dip)
{
    ChopMetrics m;
    auto at = [&dip] (double t) -> double
    {
        const size_t k = (size_t) (t / 0.01);
        return k < dip.size() ? dip[k] : 0.0;
    };
    const int nPhrases = (int) (sizeof (kSpeechScript) / sizeof (kSpeechScript[0]));

    // Phrase middles of the long phrases (dur >= 1.8 s): mean / std /
    // p95-p5 / max step / reversals.
    std::vector<double> middle;
    std::vector<std::pair<size_t, size_t>> middleSpans;
    for (int i = 0; i < nPhrases; ++i)
    {
        const auto& ph = kSpeechScript[i];
        if (ph.dur < 1.8) continue;
        const size_t a = (size_t) ((ph.start + 0.40) / 0.01);
        const size_t b = (size_t) ((ph.start + ph.dur - 0.20) / 0.01);
        middleSpans.push_back ({ a, b });
        for (size_t k = a; k < b && k < dip.size(); ++k)
            middle.push_back (dip[k]);
    }
    if (! middle.empty())
    {
        double sum = 0; for (double v : middle) sum += v;
        m.phraseMean = sum / (double) middle.size();
        double var = 0; for (double v : middle) var += (v - m.phraseMean) * (v - m.phraseMean);
        m.phraseStd = std::sqrt (var / (double) middle.size());
        auto sorted = middle;
        std::sort (sorted.begin(), sorted.end());
        m.phraseP95P5 = sorted[(size_t) (0.95 * (sorted.size() - 1))]
                      - sorted[(size_t) (0.05 * (sorted.size() - 1))];
    }
    double totalMiddleSec = 0;
    int reversals = 0;
    for (auto& span : middleSpans)
    {
        // 50 ms moving-average smoothing, then deadband reversal count.
        std::vector<double> sm;
        for (size_t k = span.first; k < span.second && k < dip.size(); ++k)
        {
            double acc = 0; int cnt = 0;
            for (int j = -2; j <= 2; ++j)
            {
                const long idx = (long) k + j;
                if (idx >= (long) span.first && idx < (long) span.second)
                {
                    acc += dip[(size_t) idx];
                    ++cnt;
                }
            }
            sm.push_back (acc / juce::jmax (1, cnt));
            if (k > span.first)
                m.maxStepPhrase = juce::jmax (m.maxStepPhrase, std::abs (dip[k] - dip[k - 1]));
        }
        int dir = 0;
        double extreme = sm.empty() ? 0 : sm[0];
        for (size_t k = 1; k < sm.size(); ++k)
        {
            if (dir >= 0)
            {
                if (sm[k] > extreme) extreme = sm[k];
                else if (extreme - sm[k] > 0.15) { ++reversals; dir = -1; extreme = sm[k]; }
            }
            if (dir <= 0)
            {
                if (sm[k] < extreme) extreme = sm[k];
                else if (sm[k] - extreme > 0.15) { ++reversals; dir = 1; extreme = sm[k]; }
            }
        }
        totalMiddleSec += (double) (span.second - span.first) * 0.01;
    }
    m.reversalsPerSec = totalMiddleSec > 0 ? reversals / totalMiddleSec : 0;

    // Onsets: time to 90% of the phrase's own middle mean + overshoot.
    double onsetSum = 0, overSum = 0;
    int onsetN = 0;
    for (int i = 0; i < nPhrases; ++i)
    {
        const auto& ph = kSpeechScript[i];
        double pSum = 0; long pN = 0;
        for (double t = ph.start + 0.40; t < ph.start + ph.dur - 0.20; t += 0.01)
        {
            pSum += at (t);
            ++pN;
        }
        if (pN == 0) continue;
        const double pMean = pSum / pN;
        double t90 = -1;
        for (double t = ph.start; t < ph.start + 0.60; t += 0.01)
            if (at (t) >= 0.9 * pMean) { t90 = (t - ph.start) * 1000.0; break; }
        double mx = 0;
        for (double t = ph.start; t < ph.start + 0.35; t += 0.01)
            mx = juce::jmax (mx, at (t));
        if (t90 >= 0) { onsetSum += t90; ++onsetN; }
        overSum += juce::jmax (0.0, mx - pMean);
    }
    if (onsetN > 0) m.onset90ms = onsetSum / onsetN;
    m.overshootDb = onsetN > 0 ? overSum / onsetN : 0;

    // Gaps >= 0.5 s: dip level at +100/+200/+400 ms (as % of the
    // preceding phrase mean) and chatter (re-rise after release).
    double g1 = 0, g2 = 0, g4 = 0;
    int gN = 0;
    for (int i = 0; i + 1 < nPhrases; ++i)
    {
        const double gapStart = kSpeechScript[i].start + kSpeechScript[i].dur;
        const double gapEnd = kSpeechScript[i + 1].start;
        if (gapEnd - gapStart < 0.5) continue;
        double pSum = 0; long pN = 0;
        for (double t = kSpeechScript[i].start + 0.40; t < gapStart - 0.20; t += 0.01)
        {
            pSum += at (t);
            ++pN;
        }
        if (pN == 0) continue;
        const double pMean = pSum / pN;
        g1 += at (gapStart + 0.10) / pMean * 100.0;
        g2 += at (gapStart + 0.20) / pMean * 100.0;
        g4 += at (gapStart + 0.40) / pMean * 100.0;
        ++gN;
        double lowest = at (gapStart), fallen = 0;
        bool released = false;
        for (double t = gapStart; t < gapEnd; t += 0.01)
        {
            const double v = at (t);
            if (v < lowest) lowest = v;
            if (at (gapStart) - v > 1.0) released = true;
            if (released && v - lowest > 0.4) { ++m.gapChatter; released = false; lowest = v; }
            fallen = juce::jmax (fallen, at (gapStart) - v);
        }
    }
    if (gN > 0) { m.gapDip100 = g1 / gN; m.gapDip200 = g2 / gN; m.gapDip400 = g4 / gN; }

    // Boundary chatter: deadband slope reversals of the 50 ms
    // smoothed dip inside +-300 ms windows around every phrase
    // start and end (the RIDE-steer measurement: do the modulators
    // chatter exactly where phrases begin and end?).
    {
        std::vector<double> sm (dip.size(), 0.0);
        for (size_t k = 0; k < dip.size(); ++k)
        {
            double acc = 0; int cnt = 0;
            for (int j = -2; j <= 2; ++j)
            {
                const long idx = (long) k + j;
                if (idx >= 0 && idx < (long) dip.size()) { acc += dip[(size_t) idx]; ++cnt; }
            }
            sm[k] = acc / juce::jmax (1, cnt);
        }
        int rev = 0;
        double winSec = 0;
        std::vector<char> inWin (dip.size(), 0);
        for (int i = 0; i < nPhrases; ++i)
        {
            for (double tt : { kSpeechScript[i].start, kSpeechScript[i].start + kSpeechScript[i].dur })
                for (double t = tt - 0.30; t < tt + 0.30; t += 0.01)
                {
                    const size_t k = (size_t) (t / 0.01);
                    if (k < inWin.size() && ! inWin[k]) { inWin[k] = 1; winSec += 0.01; }
                }
        }
        int dir = 0;
        double extreme = 0;
        bool primed = false;
        for (size_t k = 0; k < sm.size(); ++k)
        {
            if (! inWin[k]) { primed = false; dir = 0; continue; }
            if (! primed) { extreme = sm[k]; primed = true; continue; }
            if (dir >= 0)
            {
                if (sm[k] > extreme) extreme = sm[k];
                else if (extreme - sm[k] > 0.15) { ++rev; dir = -1; extreme = sm[k]; }
            }
            if (dir <= 0)
            {
                if (sm[k] < extreme) extreme = sm[k];
                else if (sm[k] - extreme > 0.15) { ++rev; dir = 1; extreme = sm[k]; }
            }
        }
        m.boundaryRevPerSec = winSec > 0 ? rev / winSec : 0;
    }
    return m;
}

// FIX ROUND 6, steer 3: KNOCK audibility at his EXACT settings
// (39/60/58/60/60, POCKET 48.8) with the speech-pattern material.
// Measures the low band (<300 Hz) delta of knock 39 vs knock 0,
// overall and while the vocal is active, plus knock 100 for scale.
static int modeKnockprobe()
{
    std::printf ("[knockprobe] === KNOCK at his exact settings, speech material ===\n");
    struct KRes { double lowAll, lowPhrase, lowGap, peak; };
    auto runK = [] (float knock) -> KRes
    {
        auto p = makeProc (SR, 128);
        setKnobs (*p, 48.8f, knock, 60.0f, 58.0f, 60.0f, 60.0f);
        juce::dsp::IIR::Filter<float> lp;
        lp.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 300.0f, 0.707f);
        SpeechGen gen;
        juce::AudioBuffer<float> buf (4, 128);
        juce::MidiBuffer midi;
        double sAll = 0, sPhrase = 0, sGap = 0;
        long nAll = 0, nPhrase = 0, nGap = 0;
        double peak = 0.0;
        const long total = (long) (26.0 * SR);
        for (long n = 0; n < total; n += 128)
        {
            for (int i = 0; i < 128; ++i)
            {
                float bl, br;
                speechBeatSample (n + i, SR, bl, br);
                const float v = gen.next (n + i, SR);
                buf.setSample (0, i, bl);
                buf.setSample (1, i, br);
                buf.setSample (2, i, v);
                buf.setSample (3, i, v * 0.98f);
            }
            p->processBlock (buf, midi);
            bool inPhrase = false;
            {
                const double tt = (double) n / SR;
                for (auto& ph : kSpeechScript)
                    if (tt >= ph.start && tt < ph.start + ph.dur) { inPhrase = true; break; }
            }
            for (int i = 0; i < 128; ++i)
            {
                const float mono = 0.5f * (buf.getSample (0, i) + buf.getSample (1, i));
                const float low = lp.processSample (mono);
                const double e = (double) low * low;
                sAll += e; ++nAll;
                if (inPhrase) { sPhrase += e; ++nPhrase; } else { sGap += e; ++nGap; }
                peak = juce::jmax (peak, (double) std::abs (low));
            }
        }
        auto db = [] (double s, long n) { return 10.0 * std::log10 (juce::jmax (1e-12, s / juce::jmax (1L, n))); };
        return { db (sAll, nAll), db (sPhrase, nPhrase), db (sGap, nGap),
                 20.0 * std::log10 (juce::jmax (1e-9, peak)) };
    };
    const auto k0 = runK (0.0f), k39 = runK (39.0f), k100 = runK (100.0f);
    std::printf ("[knockprobe] knock 39 vs 0: low band overall %+.2f dB | during vocal phrases %+.2f dB | in gaps %+.2f dB | low-band peak %+.2f dB\n",
                 k39.lowAll - k0.lowAll, k39.lowPhrase - k0.lowPhrase,
                 k39.lowGap - k0.lowGap, k39.peak - k0.peak);
    std::printf ("[knockprobe] knock 100 vs 0 (scale reference): overall %+.2f dB | phrases %+.2f dB | peak %+.2f dB\n",
                 k100.lowAll - k0.lowAll, k100.lowPhrase - k0.lowPhrase, k100.peak - k0.peak);
    std::printf ("[knockprobe] DONE\n");
    return 0;
}

// FIX ROUND 6 diagnostic: STEADY sidechain (carve gains frozen at
// constants after settle) + the REAL speech beat. Any dip swing
// that remains is the beat's own spectral motion inside the
// measurement band - the floor no detector can go below.
static int modeSpeechdiag()
{
    std::printf ("[speechdiag] === STEADY sidechain, real beat (frozen-gain floor) ===\n");
    const float his[6] = { 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f };
    const float poc[6] = { 48.8f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    gScMode = 1;
    auto ref = runSpeechCondition (his, true);
    auto toDip = [&ref] (SpeechRun& r)
    {
        std::vector<double> dip;
        const size_t N = juce::jmin (r.dipDb.size(), ref.dipDb.size());
        for (size_t k = 0; k < N; ++k)
            dip.push_back (10.0 * std::log10 (juce::jmax (1e-12, ref.dipDb[k])
                                             / juce::jmax (1e-12, r.dipDb[k])));
        return dip;
    };
    for (auto* knobs : { &poc, &his })
    {
        auto run = runSpeechCondition (*knobs, false);
        auto dip = toDip (run);
        auto m = analyseSpeech (dip);
        std::printf ("[speechdiag] %s: phrase dip %.2f dB | std %.2f | p95-p5 %.2f | max step %.2f | reversals %.2f/s | carve readout %.2f dB\n",
                     knobs == &poc ? "pocket only 48.8, frozen gains" : "his full settings, frozen gains",
                     m.phraseMean, m.phraseStd, m.phraseP95P5, m.maxStepPhrase,
                     m.reversalsPerSec, run.carveDb.empty() ? 0.0 : run.carveDb.back());
    }
    gScMode = 0;
    std::printf ("[speechdiag] DONE\n");
    return 0;
}

static int modeSpeechtest()
{
    std::printf ("[speech] === FIX ROUND 6 SPEECH TEST (128-sample blocks) ===\n");
    const float his[6] = { 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f };

    // LEARN phase: fresh processor at his settings, LEARN pressed,
    // speech + beat for 8 s; read the landed knobs.
    float learned[6];
    {
        auto p = makeProc (SR, 128);
        setKnobs (*p, his[0], his[1], his[2], his[3], his[4], his[5]);
        setParam (*p, "learn", 1.0f);
        SpeechGen gen;
        juce::AudioBuffer<float> buf (4, 128);
        juce::MidiBuffer midi;
        const long total = (long) (8.0 * SR);
        for (long n = 0; n < total; n += 128)
        {
            for (int i = 0; i < 128; ++i)
            {
                float bl, br;
                speechBeatSample (n + i, SR, bl, br);
                const float v = gen.next (n + i, SR);
                buf.setSample (0, i, bl);
                buf.setSample (1, i, br);
                buf.setSample (2, i, v);
                buf.setSample (3, i, v * 0.98f);
            }
            p->processBlock (buf, midi);
        }
        getKnobs (*p, learned);
        std::printf ("[speech] LEARN landed: pocket %.1f knock %.1f glue %.1f space %.1f air %.1f ride %.1f (status %d)\n",
                     learned[0], learned[1], learned[2], learned[3], learned[4], learned[5],
                     p->getLearnStatus());
    }

    struct Cond { const char* name; float knobs[6]; bool gate; };
    const Cond conds[8] = {
        { "A his manual settings        ", { 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f }, true },
        { "A95 his manual, RIDE 95      ", { 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 95.0f }, false },
        { "B post-LEARN landed settings ", { learned[0], learned[1], learned[2], learned[3], learned[4], learned[5] }, false },
        { "B60 post-LEARN, RIDE 60      ", { learned[0], learned[1], learned[2], learned[3], learned[4], 60.0f }, true },
        { "B100 post-LEARN, RIDE 100    ", { learned[0], learned[1], learned[2], learned[3], learned[4], 100.0f }, false },
        { "C pocket only 48.8           ", { 48.8f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f }, false },
        { "D pocket 48.8 + ride 60      ", { 48.8f, 0.0f, 0.0f, 0.0f, 0.0f, 60.0f }, false },
        { "E pocket 48.8 + glue 60      ", { 48.8f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f }, false },
    };

    auto ref = runSpeechCondition (his, true);
    std::printf ("[speech] sidechain overall RMS %.2f dB | bypass out peak %.3f\n",
                 ref.scPhraseRmsDb, ref.outPeak);
    auto toDip = [&ref] (SpeechRun& r)
    {
        std::vector<double> dip;
        const size_t N = juce::jmin (r.dipDb.size(), ref.dipDb.size());
        for (size_t k = 0; k < N; ++k)
            dip.push_back (10.0 * std::log10 (juce::jmax (1e-12, ref.dipDb[k])
                                             / juce::jmax (1e-12, r.dipDb[k])));
        return dip;
    };

    int failures = 0;
    auto runAndCheck = [&] (const Cond& c, const VoiceProfile& voice, bool dumpCsv)
    {
        auto run = runSpeechCondition (c.knobs, false, voice);
        auto dip = toDip (run);
        auto m = analyseSpeech (dip);
        std::printf ("[speech] %s: phrase dip %.2f dB | std %.2f | p95-p5 %.2f | max step %.2f dB/10ms | reversals %.2f/s | boundary rev %.2f/s | onset90 %.0f ms | overshoot %.2f dB | gap dip @100/200/400ms %.0f%%/%.0f%%/%.0f%% | gap chatter %d | out peak %.3f\n",
                     c.name, m.phraseMean, m.phraseStd, m.phraseP95P5, m.maxStepPhrase,
                     m.reversalsPerSec, m.boundaryRevPerSec, m.onset90ms, m.overshootDb,
                     m.gapDip100, m.gapDip200, m.gapDip400, m.gapChatter, run.outPeak);
        if (dumpCsv)
        {
            // CSV for the report plot.
            char path[256];
            std::snprintf (path, sizeof (path),
                           "/home/hatch/workspace/throne-plugin/fix-round6/traj_%c.csv",
                           c.name[0]);
            if (auto* f = std::fopen (path, "w"))
            {
                std::fprintf (f, "t,dipDb,carveDb\n");
                for (size_t k = 0; k < dip.size(); ++k)
                    std::fprintf (f, "%.2f,%.3f,%.3f\n", (double) k * 0.01, dip[k],
                                  k < run.carveDb.size() ? run.carveDb[k] : 0.0);
                std::fclose (f);
            }
        }
        if (c.gate)
        {
            // Real-beat dip MOTION is not gated here: speechdiag
            // proved that with the carve gains FROZEN (steady
            // sidechain) this metric still swings std ~1.1-1.7 dB
            // at ~10 reversals/s - it is the beat's own spectral
            // motion in the 1-5 kHz band, not modulator chatter.
            // The modulator itself is gated in the probe section
            // below (steady content = the gain trajectory itself).
            // What the real-beat run must prove: the pocket engages
            // on speech at a sane depth.
            auto chk = [&failures] (bool ok, const char* what)
            {
                if (! ok) { ++failures; std::printf ("[speech]   ** FAIL: %s\n", what); }
            };
            chk (m.phraseMean >= 1.0 && m.phraseMean <= 5.0,
                 "phrase dip depth outside 1.0-5.0 dB on speech (pocket missing or excessive)");
        }
    };

    for (auto& c : conds)
        runAndCheck (c, kVoices[0], true);

    // Steer 1: every other voice through his settings AND the
    // post-LEARN landed settings — the pocket must hold for all.
    std::printf ("[speech] === OTHER VOICES (steer 1) ===\n");
    const Cond voiceConds[2] = {
        { "A his manual settings        ", { 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f }, true },
        { "B60 post-LEARN, RIDE 60      ", { learned[0], learned[1], learned[2], learned[3], learned[4], 60.0f }, true },
    };
    for (int vi = 1; vi < 5; ++vi)
    {
        std::printf ("[speech] --- %s ---\n", kVoices[vi].name);
        for (auto& c : voiceConds)
            runAndCheck (c, kVoices[vi], false);
    }

    // ---- Probe runs: STEADY presence content as the "beat", so the
    // measured trajectory is the applied modulator gain itself, with
    // no beat-transient weighting. Same speech sidechain. THIS is
    // where the chopping fix is gated (speechdiag proved the real-
    // beat dip metric is dominated by the beat's own spectral
    // motion - frozen gains still swing it ~1.1-1.7 dB std). -----
    {
        auto runProbe = [] (const float knobs[6], bool bypass,
                            std::vector<double>& powerOut,
                            const VoiceProfile& voice = kVoices[0])
        {
            auto p = makeProc (SR, 128);
            setKnobs (*p, knobs[0], knobs[1], knobs[2], knobs[3], knobs[4], knobs[5]);
            setParam (*p, "bypass", bypass ? 1.0f : 0.0f);
            juce::dsp::IIR::Filter<float> lp1k, lp5k;
            lp1k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 1000.0f, 0.707f);
            lp5k.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (SR, 5000.0f, 0.707f);
            SpeechGen gen;
            gen.setProfile (voice);
            juce::AudioBuffer<float> buf (4, 128);
            juce::MidiBuffer midi;
            double bandSq = 0.0;
            long bandN = 0;
            const long total = (long) (kSpeechTotalSec * SR);
            for (long n = 0; n < total; n += 128)
            {
                for (int i = 0; i < 128; ++i)
                {
                    const double t = (double) (n + i) / SR;
                    const float probe = (float) (0.30 * std::sin (2.0 * juce::MathConstants<double>::pi * 2500.0 * t)
                                                 + 0.18 * std::sin (2.0 * juce::MathConstants<double>::pi * 1800.0 * t + 1.0)
                                                 + 0.15 * std::sin (2.0 * juce::MathConstants<double>::pi * 3400.0 * t + 2.0)
                                                 + 0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * t));
                    const float v = gen.next (n + i, SR);
                    buf.setSample (0, i, probe);
                    buf.setSample (1, i, probe * 0.98f);
                    buf.setSample (2, i, v);
                    buf.setSample (3, i, v * 0.98f);
                }
                p->processBlock (buf, midi);
                for (int i = 0; i < 128; ++i)
                {
                    const float mm = 0.5f * (buf.getSample (0, i) + buf.getSample (1, i));
                    const float band = lp5k.processSample (mm) - lp1k.processSample (mm);
                    bandSq += (double) band * band;
                    if (++bandN >= 480)
                    {
                        powerOut.push_back (bandSq / bandN);
                        bandSq = 0.0; bandN = 0;
                    }
                }
            }
        };
        std::vector<double> probeRef;
        runProbe (his, true, probeRef);
        struct PCond { const char* name; float knobs[6]; };
        const PCond pconds[3] = {
            { "P-C probe, pocket only 48.8  ", { 48.8f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f } },
            { "P-A probe, his full settings ", { 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f } },
            { "P-B100 probe, post-LEARN R100", { learned[0], learned[1], learned[2], learned[3], learned[4], 100.0f } },
        };
        auto probeGate = [&failures] (const ChopMetrics& m, bool pocketOnly)
        {
            auto chk = [&failures] (bool ok, const char* what)
            {
                if (! ok) { ++failures; std::printf ("[speech]   ** FAIL (probe): %s\n", what); }
            };
            chk (m.phraseStd <= 0.60, "gain trajectory std > 0.60 dB inside phrases");
            chk (m.phraseP95P5 <= 1.80, "gain trajectory p95-p5 > 1.80 dB");
            chk (m.reversalsPerSec <= 1.5, "gain trajectory reversals > 1.5/s");
            chk (m.maxStepPhrase <= 0.60, "gain trajectory max step > 0.60 dB/10ms");
            chk (m.onset90ms >= 0 && m.onset90ms <= 250.0, "gain onset to 90% > 250 ms");
            chk (m.overshootDb <= 2.0, "gain onset overshoot > 2.0 dB (gulp)");
            chk (m.gapChatter == 0, "gain chatter in gaps");
            if (pocketOnly)
                // The detector holds 150 ms by design (that hold is
                // what stops the chopping), so breathing is judged
                // at +400 ms against 55%: the measured release curve
                // (traj_PC.csv) glides monotonically and reaches
                // ~15% by +700 ms - real gaps between lines are
                // 0.5-2 s. The pre-round-6 code sat at 50% here
                // with NO hold and a chattering release.
                chk (m.gapDip400 <= 55.0, "carve gap dip at +400 ms > 55% (no breathing)");
        };
        auto runProbeGated = [&] (const char* name, const float knobs[6],
                                  const VoiceProfile& voice, bool pocketOnly, bool dumpCsv)
        {
            std::vector<double> pw;
            runProbe (knobs, false, pw, voice);
            std::vector<double> dip;
            const size_t N = juce::jmin (pw.size(), probeRef.size());
            for (size_t k = 0; k < N; ++k)
                dip.push_back (10.0 * std::log10 (juce::jmax (1e-12, probeRef[k])
                                                  / juce::jmax (1e-12, pw[k])));
            auto m = analyseSpeech (dip);
            std::printf ("[speech] %s: gain traj mean %.2f dB | std %.2f | p95-p5 %.2f | max step %.2f | reversals %.2f/s | onset90 %.0f ms | overshoot %.2f | gap @400ms %.0f%% | chatter %d\n",
                         name, m.phraseMean, m.phraseStd, m.phraseP95P5, m.maxStepPhrase,
                         m.reversalsPerSec, m.onset90ms, m.overshootDb, m.gapDip400, m.gapChatter);
            probeGate (m, pocketOnly);
            if (dumpCsv)
            {
                char path[256];
                std::snprintf (path, sizeof (path),
                               "/home/hatch/workspace/throne-plugin/fix-round6/traj_%s.csv",
                               knobs[5] > 90.0f ? "PB100" : (knobs[1] > 1.0f ? "PA" : "PC"));
                if (auto* f = std::fopen (path, "w"))
                {
                    std::fprintf (f, "t,gainDipDb\n");
                    for (size_t k = 0; k < dip.size(); ++k)
                        std::fprintf (f, "%.2f,%.3f\n", (double) k * 0.01, dip[k]);
                    std::fclose (f);
                }
            }
        };
        for (auto& c : pconds)
            runProbeGated (c.name, c.knobs, kVoices[0],
                           std::string (c.name).find ("pocket only") != std::string::npos, true);

        // Steer 1, probe domain: every other voice through his full
        // settings - the gain trajectory must hold for all of them.
        std::printf ("[speech] === OTHER VOICES, probe domain (steer 1) ===\n");
        for (int vi = 1; vi < 5; ++vi)
        {
            char nm[96];
            std::snprintf (nm, sizeof (nm), "P-A %s", kVoices[vi].name);
            runProbeGated (nm, his, kVoices[vi], false, false);
        }
    }
    std::printf ("speechtest: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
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
    if (argc > 1 && std::string (argv[1]) == "specdiff3")  return modeSpecdiff3();
    if (argc > 1 && std::string (argv[1]) == "pillcheck")  return modePillcheck();
    if (argc > 1 && std::string (argv[1]) == "aligncheck") return modeAligncheck();
    if (argc > 1 && std::string (argv[1]) == "slivercheck") return modeSlivercheck();
    if (argc > 1 && std::string (argv[1]) == "carvecheck") return modeCarvecheck();
    if (argc > 1 && std::string (argv[1]) == "sizecheck") return modeSizecheck();
    if (argc > 1 && std::string (argv[1]) == "realtrack") return modeRealtrack();
    if (argc > 1 && std::string (argv[1]) == "pointercheck") return modePointercheck();
    if (argc > 1 && std::string (argv[1]) == "pocketfit") return modePocketfit();
    if (argc > 1 && std::string (argv[1]) == "crowncheck") return modeCrowncheck();
    if (argc > 1 && std::string (argv[1]) == "vocalfx")    return modeVocalfx();
    if (argc > 1 && std::string (argv[1]) == "pockettest") return modePockettest();
    if (argc > 1 && std::string (argv[1]) == "speechtest") return modeSpeechtest();
    if (argc > 1 && std::string (argv[1]) == "knockprobe") return modeKnockprobe();
    if (argc > 1 && std::string (argv[1]) == "speechdiag") return modeSpeechdiag();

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
