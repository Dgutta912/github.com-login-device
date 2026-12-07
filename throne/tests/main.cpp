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
//==============================================================================
// Design <-> snapshot mapping for the render proofs (build v2).
// The editor hosts the 2240 x 1120 content under a uniform scale,
// centred, NO shrink and NO bias (face-v2 spec S1 - the old
// frameShrink / topBias hacks are retired). These helpers mirror
// ThroneEditor::resized exactly.
static juce::AffineTransform designToSnap (int w, int h)
{
    const float s = juce::jmin ((float) w / 2240.0f, (float) h / 1120.0f);
    const float tx = ((float) w - 2240.0f * s) * 0.5f;
    const float ty = ((float) h - 1120.0f * s) * 0.5f;
    return juce::AffineTransform::scale (s).translated (tx, ty);
}

static juce::Point<float> snapToDesign (int w, int h, float px, float py)
{
    return juce::Point<float> (px, py).transformedBy (designToSnap (w, h).inverted());
}

static juce::Point<float> designToEditorPt (juce::Component& ed, float dx, float dy)
{
    return juce::Point<float> (dx, dy).transformedBy (designToSnap (ed.getWidth(), ed.getHeight()));
}
//==============================================================================
static int modeRender()
{
    auto p = makeProc();
    setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    render (*p, {}, 2.0);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setSize (1100, 550);
    ed->setVisible (true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (img, "/home/hatch/workspace/throne-plugin/build-v2-fix/render_his_size.png");

    // The preset words must be ON the face: gold-letter pixels
    // inside the spec preset box (1692,952,440,58).
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    long gold = 0;
    for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        {
            auto d = snapToDesign (1100, 550, (float) x, (float) y);
            if (d.x < 1692 || d.x > 2132 || d.y < 952 || d.y > 1010) continue;
            const auto c = bd.getPixelColour (x, y);
            if (c.getRed() > 150 && c.getGreen() > 100
                && (int) c.getRed() - (int) c.getBlue() > 60)
                ++gold;
        }
    std::printf ("[render] preset box gold-letter px at his size: %ld (need > 300)\n", gold);

    ed->setSize (2240, 1120);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto img2 = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (img2, "/home/hatch/workspace/throne-plugin/build-v2-fix/render_design.png");

    ed->setSize (600, 300);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto img3 = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (img3, "/home/hatch/workspace/throne-plugin/build-v2-fix/render_min.png");
    std::printf ("[render] saved his-size + design-size + min renders\n");
    return gold > 300 ? 0 : 1;
}
//==============================================================================
static int modeSpecdiff()
{
    // Spectrum containment at DESIGN size: hot programme vs
    // silence, same knobs. Every changed pixel must live inside
    // the spec glass (254,914,1378,84) or the POCKET readout
    // (925,322,390,64) - the carve meter moves with the music.
    const int W = 2240, H = 1120;
    auto render1 = [&] (bool hot)
    {
        auto p = makeProc();
        setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
        if (hot) render (*p, {}, 3.0);
        else     render (*p, { 3, 2, 0.0f, 0.0f }, 0.5);
        auto* ed = p->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setSize (W, H);
        ed->setVisible (true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        return ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    };
    auto silent = render1 (false);
    auto hot = render1 (true);
    savePng (hot, "/home/hatch/workspace/throne-plugin/build-v2-fix/specdiff_hot.png");

    juce::Image::BitmapData a (silent, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData b (hot, juce::Image::BitmapData::readOnly);
    long glassDiff = 0, outside = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            const auto ca = a.getPixelColour (x, y);
            const auto cb = b.getPixelColour (x, y);
            const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                      std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                      std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
            if (d <= 24) continue;
            auto dp = snapToDesign (W, H, (float) x, (float) y);
            const bool inGlass = dp.x >= 249 && dp.x <= 1637 && dp.y >= 909 && dp.y <= 1003;
            const bool inReadout = dp.x >= 920 && dp.x <= 1320 && dp.y >= 265 && dp.y <= 391;   // merged stack plate zone (build-v2-fix)
            if (inGlass) ++glassDiff;
            else if (! inReadout) ++outside;
        }
    const bool ok = glassDiff > 5000 && outside == 0;
    std::printf ("[specdiff] design size: %ld px changed inside glass, %ld OUTSIDE glass+readout (allow 0) %s\n",
                 glassDiff, outside, ok ? "OK CONTAINED" : "** ESCAPE **");
    return ok ? 0 : 1;
}
//==============================================================================
static int modeAbfix()
{
    // A-B proof with REAL mouse events through the editor hit-test
    // (the Element round-2 lesson: internal-setter tests can pass
    // while real clicks do nothing), on the v2 face:
    //  (a) LEARN flow - LEARN lands, click B then A through the
    //      A/B circles (design B (2088,658), A (1988,658)): B must
    //      recall the learned knobs, A must restore the user's.
    //  (b) restored session - state saved with ab=1 after a LEARN:
    //      opening the editor must reconcile (both sides real), and
    //      the first click on A must flip the side for real.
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
        setParam (*p, "learn", 1.0f);
        feedAudio (*p, 5.5);
        const int status = p->getLearnStatus();
        float learned[6];
        getKnobs (*p, learned);
        std::printf ("[abf] (a) LEARN status %d | learned %.1f/%.1f/%.1f/%.1f/%.1f/%.1f (user 72/30/50/50/50/50)\n",
                     status, (double) learned[0], (double) learned[1], (double) learned[2],
                     (double) learned[3], (double) learned[4], (double) learned[5]);
        ok = ok && status == 2;

        auto hitB = clickAt (ed, 2088.0f, 658.0f);
        float afterB[6];
        getKnobs (*p, afterB);
        bool bOk = hitB == "abB" && std::abs (getParam (*p, "ab") - 1.0f) < 0.01f;
        for (int i = 0; i < 6; ++i)
            bOk = bOk && std::abs (afterB[i] - learned[i]) < 0.11f;
        std::printf ("[abf] (a) click B -> target %s, ab %.0f, knobs %.1f/%.1f/%.1f/%.1f/%.1f/%.1f %s\n",
                     hitB.toRawUTF8(), (double) getParam (*p, "ab"),
                     (double) afterB[0], (double) afterB[1], (double) afterB[2],
                     (double) afterB[3], (double) afterB[4], (double) afterB[5],
                     bOk ? "OK" : "** B FAIL **");
        ok = ok && bOk;

        auto hitA = clickAt (ed, 1988.0f, 658.0f);
        float afterA[6];
        getKnobs (*p, afterA);
        const float user[6] = { 72.0f, 30.0f, 50.0f, 50.0f, 50.0f, 50.0f };
        bool aOk = hitA == "abA" && std::abs (getParam (*p, "ab")) < 0.01f;
        for (int i = 0; i < 6; ++i)
            aOk = aOk && std::abs (afterA[i] - user[i]) < 0.11f;
        std::printf ("[abf] (a) click A -> target %s, ab %.0f, knobs %.1f/%.1f/%.1f/%.1f/%.1f/%.1f %s\n",
                     hitA.toRawUTF8(), (double) getParam (*p, "ab"),
                     (double) afterA[0], (double) afterA[1], (double) afterA[2],
                     (double) afterA[3], (double) afterA[4], (double) afterA[5],
                     aOk ? "OK" : "** A FAIL **");
        ok = ok && aOk;
    }

    // ---- (b) restored session --------------------------------------
    {
        auto p1 = makeProc (SR, 128);
        setKnobs (*p1, 72.0f, 30.0f, 50.0f, 50.0f, 50.0f, 50.0f);
        render (*p1, { 3, 2, 0.5f, 0.5f, 128 }, 1.0);
        setParam (*p1, "learn", 1.0f);
        render (*p1, { 3, 2, 0.5f, 0.5f, 128 }, 5.5);
        render (*p1, { 3, 2, 0.5f, 0.5f, 128 }, 1.0);
        // Select B exactly the way the editor's selectAB does -
        // the "ab" PARAMETER carries the side (it is what a real
        // session saves), applyAB performs the recall. Calling
        // applyAB alone would leave the parameter at 0 and the
        // saved state would (correctly) say "A".
        setParam (*p1, "ab", 1.0f);
        setParam (*p1, "ab", 1.0f);
        p1->applyAB (1);
        juce::MemoryBlock state;
        p1->getStateInformation (state);

        auto p2 = makeProc (SR, 128);
        p2->setStateInformation (state.getData(), (int) state.getSize());
        auto* ed = p2->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (1800, 900);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        const float abAfterOpen = getParam (*p2, "ab");
        float kOpen[6];
        getKnobs (*p2, kOpen);
        bool finite = true;
        for (int i = 0; i < 6; ++i)
            finite = finite && std::isfinite (kOpen[i]);
        std::printf ("[abf] (b) restored: ab %.0f (want 1), status %d, knobs finite %s\n",
                     (double) abAfterOpen, p2->getLearnStatus(), finite ? "yes" : "NO");
        ok = ok && std::abs (abAfterOpen - 1.0f) < 0.01f && finite;

        auto hitA = clickAt (ed, 1988.0f, 658.0f);
        const bool flipOk = hitA == "abA" && std::abs (getParam (*p2, "ab")) < 0.01f;
        std::printf ("[abf] (b) first click A -> target %s, ab %.0f %s\n",
                     hitA.toRawUTF8(), (double) getParam (*p2, "ab"),
                     flipOk ? "OK FLIPS FOR REAL" : "** DEAD FIRST CLICK **");
        ok = ok && flipOk;
    }

    std::printf ("abfix: %s\n", ok ? "REAL CLICKS SWITCH BOTH WAYS" : "** CHECK **");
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
    // The A/B glow proof: the ACTIVE circle carries a near-half
    // gold fill; the idle one a dark veil. Count gold-fill pixels
    // in each circle's zone at his size, in both states (the flip
    // driven through the "ab" parameter + the editor's own timer
    // sync, the way a host drives it).
    const int W = 1100, H = 550;
    auto p = makeProc (SR, 128);
    setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (W, H);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);

    auto countFill = [&] (juce::Image& img, double cx)
    {
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
        long n = 0;
        for (int y = 0; y < bd.height; ++y)
            for (int x = 0; x < bd.width; ++x)
            {
                auto dp = snapToDesign (W, H, (float) x, (float) y);
                const double dx = dp.x - cx, dy = dp.y - 658.0;
                if (dx * dx + dy * dy > 42.0 * 42.0) continue;
                const auto c = bd.getPixelColour (x, y);
                if (c.getRed() > 90 && c.getGreen() > 45
                    && (int) c.getRed() - (int) c.getBlue() > 50
                    && (int) c.getGreen() - (int) c.getBlue() > 20)
                    ++n;
            }
        return n;
    };

    auto imgA = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (imgA, "/home/hatch/workspace/throne-plugin/build-v2-fix/abglow_A.png");
    const long aOn = countFill (imgA, 1988.0);
    const long bOff = countFill (imgA, 2088.0);

    setParam (*p, "ab", 1.0f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
    auto imgB = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (imgB, "/home/hatch/workspace/throne-plugin/build-v2-fix/abglow_B.png");
    const long aOff = countFill (imgB, 1988.0);
    const long bOn = countFill (imgB, 2088.0);

    const bool ok = aOn > 400 && bOn > 400 && aOn > bOff * 2 && bOn > aOff * 2;
    std::printf ("[abglow] A lit: A %ld vs B %ld | B lit: B %ld vs A %ld %s\n",
                 aOn, bOff, bOn, aOff,
                 ok ? "OK GLOW PINS TO THE ACTIVE SIDE" : "** GLOW WRONG **");
    return ok ? 0 : 1;
}
//==============================================================================
static int modeSpecdiff2()
{
    // Spectrum containment at HIS size (1100 x 550): same method
    // as specdiff - hot vs silent, every changed pixel inside the
    // glass or the readout.
    const int W = 1100, H = 550;
    auto render1 = [&] (bool hot)
    {
        auto p = makeProc();
        setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
        if (hot) render (*p, {}, 3.0);
        else     render (*p, { 3, 2, 0.0f, 0.0f }, 0.5);
        auto* ed = p->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setSize (W, H);
        ed->setVisible (true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        return ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    };
    auto silent = render1 (false);
    auto hot = render1 (true);
    savePng (hot, "/home/hatch/workspace/throne-plugin/build-v2-fix/specdiff2_hot.png");

    juce::Image::BitmapData a (silent, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData b (hot, juce::Image::BitmapData::readOnly);
    long glassDiff = 0, outside = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            const auto ca = a.getPixelColour (x, y);
            const auto cb = b.getPixelColour (x, y);
            const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                      std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                      std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
            if (d <= 24) continue;
            auto dp = snapToDesign (W, H, (float) x, (float) y);
            const bool inGlass = dp.x >= 249 && dp.x <= 1637 && dp.y >= 909 && dp.y <= 1003;
            const bool inReadout = dp.x >= 920 && dp.x <= 1320 && dp.y >= 265 && dp.y <= 391;   // merged stack plate zone (build-v2-fix)
            if (inGlass) ++glassDiff;
            else if (! inReadout) ++outside;
        }
    const bool ok = glassDiff > 800 && outside == 0;
    std::printf ("[specdiff2] his size: %ld px changed inside glass, %ld OUTSIDE glass+readout (allow 0) %s\n",
                 glassDiff, outside, ok ? "OK CONTAINED" : "** ESCAPE **");
    return ok ? 0 : 1;
}
//==============================================================================
static int modeSpecdiff3()
{
    // Spectrum containment across the resize range: at every
    // size, hot-vs-silent changes live inside the glass or the
    // readout only.
    bool allOk = true;
    for (auto sz : { std::pair<int, int> { 1100, 550 }, { 2240, 1120 },
                     { 1024, 512 }, { 1152, 576 }, { 1366, 683 },
                     { 600, 300 }, { 1800, 900 } })
    {
        const int W = sz.first, H = sz.second;
        auto render1 = [&] (bool hot)
        {
            auto p = makeProc();
            setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
            if (hot) render (*p, {}, 2.0);
            else     render (*p, { 3, 2, 0.0f, 0.0f }, 0.5);
            auto* ed = p->createEditor();
            std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
            ed->setSize (W, H);
            ed->setVisible (true);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (250);
            return ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        };
        auto silent = render1 (false);
        auto hot = render1 (true);
        juce::Image::BitmapData a (silent, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData b (hot, juce::Image::BitmapData::readOnly);
        long glassDiff = 0, outside = 0;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                const auto ca = a.getPixelColour (x, y);
                const auto cb = b.getPixelColour (x, y);
                const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                          std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                          std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                if (d <= 24) continue;
                auto dp = snapToDesign (W, H, (float) x, (float) y);
                const bool inGlass = dp.x >= 249 && dp.x <= 1637 && dp.y >= 909 && dp.y <= 1003;
                const bool inReadout = dp.x >= 920 && dp.x <= 1320 && dp.y >= 265 && dp.y <= 391;   // merged stack plate zone (build-v2-fix)
                if (inGlass) ++glassDiff;
                else if (! inReadout) ++outside;
            }
        const bool ok = glassDiff > 250 && outside == 0;
        allOk = allOk && ok;
        std::printf ("[specdiff3] %dx%d: %ld px in glass, %ld outside (allow 0) %s\n",
                     W, H, glassDiff, outside, ok ? "OK" : "** ESCAPE **");
    }
    std::printf ("specdiff3: %s\n", allOk ? "CONTAINED AT ALL SIZES" : "** CHECK **");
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
    g.drawImage (faceImg, juce::Rectangle<float> (0, 0, 2240, 1120),
                 juce::RectanglePlacement::stretchToFit, false);
    return ref;
}

// The v2 STATIC LAYER at snapshot size: the baked face PLUS the
// code-drawn plates/mattes (spec S6 layer 2), rendered by the
// editor itself. Box-conformance checks (aligncheck / pillcheck /
// pocketfit) diff a live snapshot against THIS image - on the v2
// architecture the static layer is the face's "print", and what
// the checks must prove is that the DYNAMIC paint (pills, discs,
// words, traces) sits inside the print's openings. Diffing against
// the raw art instead would charge the sanctioned code mattes
// (spec S9.3) as overlay escapes, and resampling differences
// between two draw paths of the same JPEG as frame-band paint.
juce::Image staticRefAt (juce::AudioProcessorEditor* ed, int W, int H)
{
    juce::Image ref (juce::Image::RGB, W, H, true);
    juce::Graphics g (ref);
    g.fillAll (juce::Colour (0xff0b0906));
    auto* throneEd = dynamic_cast<ThroneEditor*> (ed);
    if (throneEd == nullptr)
        return ref;
    const auto& staticImg = throneEd->getStaticImage();
    if (! staticImg.isValid())
        return ref;
    juce::Graphics::ScopedSaveState ss (g);
    g.addTransform (designToSnap (W, H));
    g.drawImage (staticImg, juce::Rectangle<float> (0, 0, 2240, 1120),
                 juce::RectanglePlacement::stretchToFit, false);
    return ref;
}
} // namespace

// The full alignment battery on one snapshot. tol scales with
// the render (1.0 at design size; at his size one snapshot pixel
// spans ~1.16 design px, so edges blur wider).

// Design-space bbox of GOLD pixels that DIFFER from the face
// reference, inside a radial gate - the live knob assemblies
// (disc + trim ring) measured against the art they cover: the
// minis' art rings are gold too, but they are IN the reference,
// so they cancel; what remains is the live disc's footprint.
DBox goldDiffRadialBox (const juce::Image& img, const juce::Image& ref, int W, int H,
                        double ccx, double ccy, double rMax)
{
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData fd (ref, juce::Image::BitmapData::readOnly);
    const auto inv = designToSnap (W, H).inverted();
    DBox b;
    for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        {
            auto dp = juce::Point<float> ((float) x, (float) y).transformedBy (inv);
            const double dx = (double) dp.x - ccx, dy = (double) dp.y - ccy;
            if (dx * dx + dy * dy > rMax * rMax) continue;
            const auto c = bd.getPixelColour (x, y);
            const auto cf = fd.getPixelColour (x, y);
            const int d = juce::jmax (std::abs ((int) c.getRed() - (int) cf.getRed()),
                                      std::abs ((int) c.getGreen() - (int) cf.getGreen()),
                                      std::abs ((int) c.getBlue() - (int) cf.getBlue()));
            if (d <= 24) continue;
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

//==============================================================================
// BUILD V2 - BOX-MAP CONFORMANCE (face-v2/LAYOUT-SPEC.md S3/S5).
// The v2 standard is not "matches the print" - the print is new
// and the boxes are the spec's. On one snapshot (knobs at 0, so
// the value arcs degenerate and each diff cluster is the live
// element's exact footprint) this battery proves:
//   - every knob assembly's gold bbox: centre + diameter on spec
//   - every number box: live paint inside its spec rect
//   - the label zones under the knobs: ZERO live paint
//   - the readout plate: present inside its spec window
//   - the preset box: live paint (the baked words) inside it
//   - the A circle: lit (gold diff) inside its spec circle
//   - the frame band (outer 44 design px): ZERO live paint -
//     everything sits inside the frame, the v2 face's whole point
static bool boxcheckBattery (const juce::Image& img, const juce::Image& ref,
                             int W, int H, const char* tag, double tol)
{
    bool ok = true;
    auto report = [&ok, tag] (bool pass, const char* what, double a, double b, double c)
    {
        std::printf ("[box %s] %-28s %8.1f %8.1f %8.1f %s\n", tag, what, a, b, c,
                     pass ? "OK" : "** OFF **");
        if (! pass) ok = false;
    };
    const int axes[5] = { 480, 800, 1120, 1440, 1760 };

    // Knob assemblies.
    for (int i = 0; i < 5; ++i)
    {
        auto b = goldDiffRadialBox (img, ref, W, H, axes[i], 724.0, 100.0);
        char name[32];
        std::snprintf (name, sizeof (name), "knob %d disc", i + 1);
        report (! b.empty() && std::abs (b.cx() - axes[i]) <= tol
                    && std::abs (b.cy() - 724.0) <= tol
                    && std::abs ((b.x1 - b.x0) - 190.0) <= 2.0 * tol
                    && std::abs ((b.y1 - b.y0) - 190.0) <= 2.0 * tol,
                name, b.cx(), b.cy(), b.x1 - b.x0);
    }
    {
        auto b = goldDiffRadialBox (img, ref, W, H, 1120.0, 470.0, 84.0);
        report (! b.empty() && std::abs (b.cx() - 1120.0) <= tol
                    && std::abs (b.cy() - 470.0) <= tol
                    && std::abs ((b.x1 - b.x0) - 160.0) <= 2.0 * tol
                    && std::abs ((b.y1 - b.y0) - 160.0) <= 2.0 * tol,
                "POCKET assembly", b.cx(), b.cy(), b.x1 - b.x0);
    }

    // Number boxes: the pill's GOLD border + digits, by gold
    // bbox in a tight zone - it must land on the spec rect.
    // (Tone and raw-diff measures both fail here by design: the
    // pill's face sits within a few levels of the matte that
    // retires the art's taller box, so colour cannot separate
    // them; the gold border is the pill's unambiguous signature.
    // The matte's divider line (R 138) stays under the R > 140
    // gold threshold and cannot stretch the bbox.)
    for (int i = 0; i < 5; ++i)
    {
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
        const auto inv = designToSnap (W, H).inverted();
        DBox b;
        for (int y = 0; y < bd.height; ++y)
            for (int x = 0; x < bd.width; ++x)
            {
                auto dp = juce::Point<float> ((float) x, (float) y).transformedBy (inv);
                if (dp.x < axes[i] - 96.0 || dp.x > axes[i] + 96.0
                    || dp.y < 560.0 || dp.y > 622.0) continue;
                const auto c = bd.getPixelColour (x, y);
                if (c.getRed() > 140 && c.getGreen() > 95 && c.getBlue() < 150
                    && (int) c.getRed() - (int) c.getBlue() > 45)
                {
                    b.x0 = juce::jmin (b.x0, (double) dp.x); b.x1 = juce::jmax (b.x1, (double) dp.x);
                    b.y0 = juce::jmin (b.y0, (double) dp.y); b.y1 = juce::jmax (b.y1, (double) dp.y);
                    ++b.n;
                }
            }
        char name[32];
        std::snprintf (name, sizeof (name), "number box %d", i + 1);
        // At his size the 1.6-design-px border anti-aliases to
        // under a snapshot pixel, so the gold count and the
        // centroid's vertical precision scale down with it.
        const long nMin = (W == 2240) ? 150 : 60;
        const double cyTol = tol + ((W == 2240) ? 0.0 : 6.0);
        report (b.n > nMin && std::abs (b.cx() - axes[i]) <= tol
                    && std::abs (b.cy() - 591.0) <= cyTol
                    && b.x0 >= axes[i] - 93.0 - tol && b.x1 <= axes[i] + 93.0 + tol
                    && b.y0 >= 563.0 - tol && b.y1 <= 619.0 + tol,
                name, (double) b.n, b.cx(), b.cy());
    }

    // Label zones: zero live paint.
    for (int i = 0; i < 5; ++i)
    {
        const long n = diffCount (img, ref, W, H, axes[i] - 110.0, 832.0, axes[i] + 110.0, 874.0);
        char name[32];
        std::snprintf (name, sizeof (name), "label %d untouched", i + 1);
        report (n == 0, name, (double) n, 0.0, 0.0);
    }

    // Merged stack plate present inside its window (build-v2-fix:
    // ONE plate, 941,278,358,100, carries status + readout).
    {
        auto b = toneBox (img, W, H, 920.0, 265.0, 1320.0, 393.0, 13, 9, 6, 6);
        report (b.n > 150 && b.x0 >= 941.0 - tol && b.x1 <= 1299.0 + tol
                    && b.y0 >= 278.0 - tol && b.y1 <= 378.0 + tol,
                "stack plate", (double) b.n, b.x0, b.x1);
    }

    // Preset box: the baked words paint inside the spec box.
    {
        auto b = diffBox (img, ref, W, H, 1700.0, 958.0, 2096.0, 1004.0);
        report (b.n > 250 && b.x0 >= 1692.0 - tol && b.x1 <= 2132.0 + tol
                    && b.y0 >= 952.0 - tol && b.y1 <= 1010.0 + tol,
                "preset box words", (double) b.n, b.x0, b.x1);
    }

    // A circle lit.
    {
        auto b = goldDiffRadialBox (img, ref, W, H, 1988.0, 658.0, 46.0);
        report (b.n > 120, "A circle lit", (double) b.n, b.cx(), b.cy());
    }

    // Frame band: zero live paint in the outer 44 design px.
    // One exclusion, measured and named: the 18x18 editor-px
    // square at the snapshot's bottom-right corner carries the
    // JUCE AudioProcessorEditor resize grip (setResizable's
    // ResizableCornerComponent - host chrome the SHIPPED v1
    // build paints identically; it is not face paint and not a
    // control). Everything else in the band must be untouched.
    {
        long bandDiffs = 0;
        {
            juce::Image::BitmapData a (img, juce::Image::BitmapData::readOnly);
            juce::Image::BitmapData b (ref, juce::Image::BitmapData::readOnly);
            auto inv = designToSnap (W, H).inverted();
            for (int y = 0; y < a.height; ++y)
                for (int x = 0; x < a.width; ++x)
                {
                    if (x >= a.width - 18 && y >= a.height - 18) continue;   // resize grip
                    auto dp = juce::Point<float> ((float) x, (float) y).transformedBy (inv);
                    if (! (dp.x < 44.0 || dp.x >= 2196.0 || dp.y < 44.0 || dp.y >= 1076.0)) continue;
                    const auto ca = a.getPixelColour (x, y);
                    const auto cb = b.getPixelColour (x, y);
                    const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                              std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                              std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                    if (d > 24) ++bandDiffs;
                }
        }
        report (bandDiffs == 0, "frame band untouched",
                (double) bandDiffs, 0.0, 0.0);
    }

    std::printf ("[box %s] %s\n", tag, ok ? "ALL BOXES ON SPEC" : "** CONFORMANCE FAIL **");
    return ok;
}
//==============================================================================
static int modePillcheck()
{
    // Number-box proof at his size: five distinctive values in
    // the five spec number boxes - each box must carry live paint
    // (the digits) and nothing may paint outside the box.
    const int W = 1100, H = 550;
    auto p = makeProc();
    setKnobs (*p, 48.8f, 7.0f, 23.0f, 41.0f, 59.0f, 83.0f);
    render (*p, { 3, 2, 0.0f, 0.0f }, 0.5);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (W, H);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (img, "/home/hatch/workspace/throne-plugin/build-v2-fix/pillcheck.png");
    auto ref = staticRefAt (ed, W, H);

    const int axes[5] = { 480, 800, 1120, 1440, 1760 };
    bool ok = true;
    for (int i = 0; i < 5; ++i)
    {
        // The pill's gold border must land on the spec rect and
        // gold digit ink must be present inside it. (Tone cannot
        // separate the pill face from the matte around it - they
        // sit a few levels apart by design.)
        juce::Image::BitmapData bd0 (img, juce::Image::BitmapData::readOnly);
        const auto inv0 = designToSnap (W, H).inverted();
        DBox b;
        for (int y = 0; y < bd0.height; ++y)
            for (int x = 0; x < bd0.width; ++x)
            {
                auto dp = juce::Point<float> ((float) x, (float) y).transformedBy (inv0);
                if (dp.x < axes[i] - 96.0 || dp.x > axes[i] + 96.0
                    || dp.y < 560.0 || dp.y > 622.0) continue;
                const auto c = bd0.getPixelColour (x, y);
                if (c.getRed() > 140 && c.getGreen() > 95 && c.getBlue() < 150
                    && (int) c.getRed() - (int) c.getBlue() > 45)
                {
                    b.x0 = juce::jmin (b.x0, (double) dp.x); b.x1 = juce::jmax (b.x1, (double) dp.x);
                    b.y0 = juce::jmin (b.y0, (double) dp.y); b.y1 = juce::jmax (b.y1, (double) dp.y);
                    ++b.n;
                }
            }
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
        long digits = 0;
        for (int y = 0; y < bd.height; ++y)
            for (int x = 0; x < bd.width; ++x)
            {
                auto dp = snapToDesign (W, H, (float) x, (float) y);
                if (dp.x < axes[i] - 85 || dp.x > axes[i] + 85 || dp.y < 570 || dp.y > 612) continue;
                const auto c = bd.getPixelColour (x, y);
                if (c.getRed() > 150 && c.getGreen() > 100
                    && (int) c.getRed() - (int) c.getBlue() > 60)
                    ++digits;
            }
        const bool pass = b.n > 120 && digits > 10
                          && b.x0 >= axes[i] - 98.0 && b.x1 <= axes[i] + 98.0
                          && b.y0 >= 558.0 && b.y1 <= 624.0
                          && std::abs (b.cx() - axes[i]) <= 6.0;
        ok = ok && pass;
        std::printf ("[pill] box %d: gold %ld px, digit ink %ld, bbox x %.0f..%.0f y %.0f..%.0f (spec %d..%d, 566..616) %s\n",
                     i + 1, b.n, digits, b.x0, b.x1, b.y0, b.y1,
                     axes[i] - 90, axes[i] + 90, pass ? "OK" : "** OFF **");
    }
    // The stack digits ride along: live paint inside the plate.
    {
        auto b = diffBox (img, ref, W, H, 935.0, 276.0, 1305.0, 380.0);
        const bool pass = b.n > 60;
        ok = ok && pass;
        std::printf ("[pill] stack plate: %ld diff px in window %s\n", b.n, pass ? "OK" : "** OFF **");
    }
    std::printf ("pillcheck: %s\n", ok ? "NUMBERS LIVE IN THEIR BOXES" : "** CHECK **");
    return ok ? 0 : 1;
}
//==============================================================================
static int modeAligncheck()
{
    // Box-map conformance (face-v2/LAYOUT-SPEC.md S3/S5) at BOTH
    // sizes: knobs at 0 (arcs degenerate, footprints exact),
    // silent, A lit - the full battery on each snapshot.
    bool ok = true;
    for (auto sz : { std::pair<int, int> { 2240, 1120 }, { 1100, 550 } })
    {
        const int W = sz.first, H = sz.second;
        auto p = makeProc();
        setKnobs (*p, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        render (*p, { 3, 2, 0.0f, 0.0f }, 0.5);
        auto* ed = p->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (W, H);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        savePng (img, W == 2240
                    ? "/home/hatch/workspace/throne-plugin/build-v2-fix/align_design.png"
                    : "/home/hatch/workspace/throne-plugin/build-v2-fix/align_his.png");
        auto ref = staticRefAt (ed, W, H);
        const double tol = (W == 2240) ? 5.0 : 8.0;
        ok = boxcheckBattery (img, ref, W, H, W == 2240 ? "design" : "his", tol) && ok;
    }
    std::printf ("aligncheck: %s\n", ok ? "BOX MAP HOLDS AT BOTH SIZES" : "** CHECK **");
    return ok ? 0 : 1;
}
//==============================================================================
static int modeSlivercheck()
{
    // Zero-sliver proof, v2 method: the static layer is identical
    // in both renders, so the diff between (a) his settings and
    // (b) everything at rest isolates LIVE paint exactly. Every
    // changed pixel must sit inside a live element's spec home:
    // the six slider bounds, the five number boxes, the readout.
    // Anything else - a pointer tip over a label, a disc over a
    // frame line - is a sliver and fails the gate.
    bool allOk = true;
    for (auto sz : { std::pair<int, int> { 1100, 550 }, { 2240, 1120 } })
    {
        const int W = sz.first, H = sz.second;
        auto render1 = [&] (bool his)
        {
            auto p = makeProc();
            if (his) setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
            else     setKnobs (*p, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
            render (*p, { 3, 2, 0.0f, 0.0f }, 0.5);
            auto* ed = p->createEditor();
            std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
            ed->setVisible (true);
            ed->setSize (W, H);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
            return ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        };
        auto a = render1 (true);
        auto b = render1 (false);
        juce::Image::BitmapData da (a, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData db (b, juce::Image::BitmapData::readOnly);
        auto inAllowed = [] (double x, double y)
        {
            if (x >= 995 && x <= 1245 && y >= 383 && y <= 553) return true;   // POCKET slider
            const int axes[5] = { 480, 800, 1120, 1440, 1760 };
            for (int ax : axes)
            {
                if (x >= ax - 110 && x <= ax + 110 && y >= 617 && y <= 831) return true;  // mini slider
                if (x >= ax - 95 && x <= ax + 95 && y >= 561 && y <= 621) return true;    // number box
            }
            if (x >= 920 && x <= 1320 && y >= 265 && y <= 391) return true;   // merged stack plate (build-v2-fix)
            return false;
        };
        long inside = 0, outside = 0;
        double ox0 = 0, oy0 = 0;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                const auto ca = da.getPixelColour (x, y);
                const auto cb = db.getPixelColour (x, y);
                const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                          std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                          std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                if (d <= 24) continue;
                auto dp = snapToDesign (W, H, (float) x, (float) y);
                if (inAllowed (dp.x, dp.y)) ++inside;
                else { if (outside == 0) { ox0 = dp.x; oy0 = dp.y; } ++outside; }
            }
        const bool ok = inside > 500 && outside == 0;
        allOk = allOk && ok;
        std::printf ("[sliver %dx%d] live paint %ld px inside its boxes, %ld OUTSIDE (allow 0, first at %.0f,%.0f) %s\n",
                     W, H, inside, outside, ox0, oy0, ok ? "OK" : "** SLIVER **");
    }
    std::printf ("slivercheck: %s\n", allOk ? "NO LIVE PAINT OUTSIDE ITS BOX" : "** CHECK **");
    return allOk ? 0 : 1;
}
//==============================================================================
static bool carveCheckAt (int W, int H, const char* tag, const char* savePath)
{
    auto p = makeProc (SR, 512);
    setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (W, H);
    // Programme beat + loud vocal sidechain: the pocket works
    // hard and the carve meter climbs.
    render (*p, { 3, 2, 0.5f, 0.9f, 512 }, 3.0);
    const float carve = p->getCarveReductionDb();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (img, savePath);

    // Caption ink inside the merged stack plate (941,278,358,100):
    // the caption line lives at design y 350..366 (line 3 of the
    // plate; line 1 status 285..309, line 2 digits 314..344).
    // Ink is collected per design row; a row spanning > 320
    // design px would be a plate border row and is dropped (the
    // round-9 lesson - the border matches the ink predicate and
    // runs the full plate width). The plate's side strokes
    // (x 941 / 1299) are excluded +-3 design px.
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    const auto inv = designToSnap (W, H).inverted();
    struct RowInk { long n = 0; double x0 = 1e9, x1 = -1e9; };
    std::map<int, RowInk> rows;
    long spill = 0;
    for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        {
            auto dp = juce::Point<float> (x + 0.5f, y + 0.5f).transformedBy (inv);
            if (dp.y < 348 || dp.y > 370 || dp.x < 933 || dp.x > 1307) continue;
            if ((dp.x >= 938 && dp.x <= 944) || (dp.x >= 1296 && dp.x <= 1302)) continue;
            const auto c = bd.getPixelColour (x, y);
            if (c.getRed() > 100 && c.getGreen() > 50 && c.getGreen() < 200
                && (int) c.getRed() - (int) c.getBlue() > 45)
            {
                if (dp.x < 941 || dp.x > 1299) { ++spill; continue; }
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
        if (kv.second.x1 - kv.second.x0 > 320) { ++borderRows; continue; }
        x0 = juce::jmin (x0, kv.second.x0);
        x1 = juce::jmax (x1, kv.second.x1);
        n += kv.second.n;
    }
    // Digits ink in the plate's value zone (line 2).
    long digitInk = 0;
    for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        {
            auto dp = juce::Point<float> (x + 0.5f, y + 0.5f).transformedBy (inv);
            if (dp.x < 945 || dp.x > 1295 || dp.y < 312 || dp.y > 346) continue;
            const auto c = bd.getPixelColour (x, y);
            if (c.getRed() > 150 && c.getGreen() > 100
                && (int) c.getRed() - (int) c.getBlue() > 60)
                ++digitInk;
        }
    const long need = (W == 2240) ? 60 : 30;
    const bool ok = carve > 1.0f && n > need && spill == 0 && digitInk > 40
                    && x0 >= 949 && x1 <= 1291 && (x1 - x0) >= 60;
    std::printf ("[carvecheck %s] carve %.2f dB | caption ink %ld px (need > %ld, %ld border rows dropped) spanning design x %.0f..%.0f (stack plate 941..1299, ink must sit 949..1291), spill %ld (allow 0), digit ink %ld %s\n",
                 tag, (double) carve, n, need, borderRows, x0, x1, spill, digitInk,
                 ok ? "FITS" : "** CHECK **");
    return ok;
}

static int modeCarvecheck()
{
    bool ok = carveCheckAt (1100, 550, "his   ",
                            "/home/hatch/workspace/throne-plugin/build-v2-fix/carve_readout_his.png");
    ok = carveCheckAt (2240, 1120, "design",
                       "/home/hatch/workspace/throne-plugin/build-v2-fix/carve_readout.png") && ok;
    std::printf ("carvecheck: %s\n", ok ? "FITS (HIS SIZE + DESIGN)" : "** CHECK **");
    return ok ? 0 : 1;
}
//==============================================================================
//==============================================================================
// BUILD V2 / V2-FIX - STACK PLATE MARGIN SCAN. The plate
// discipline is rounds 6/7/9's (scene -> bronze margin -> black
// plate, four bands the eye cannot merge), measured IN SNAPSHOT
// PIXELS at his size first: along the window's centre row and
// column, the distance from the bronze window's edge to the
// first plate pixel, on all four sides. The merged stack window
// is (925,270,390,116) with the black plate at (941,278,358,100):
// margins 16 design px L/R and 8 design px T/B, so the gates are
// L/R >= 6 and T/B >= 3 snapshot px at his size (double at
// design size), and the bronze band's channel sum must clear
// the plate's by >= 60 so the bands can never merge (round 7's
// lesson).
static bool readoutMarginAt (int W, int H, const char* tag, bool isGate)
{
    auto p = makeProc();
    setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    render (*p, { 3, 2, 0.0f, 0.0f }, 0.5);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (W, H);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (img, W == 1100
                ? "/home/hatch/workspace/throne-plugin/build-v2-fix/sizecheck_his.png"
                : "/home/hatch/workspace/throne-plugin/build-v2-fix/sizecheck_design.png");

    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    auto isPlate = [&bd] (int x, int y)
    {
        if (x < 0 || y < 0 || x >= bd.width || y >= bd.height) return false;
        const auto c = bd.getPixelColour (x, y);
        return std::abs ((int) c.getRed() - 13) <= 6
            && std::abs ((int) c.getGreen() - 9) <= 6
            && std::abs ((int) c.getBlue() - 6) <= 6;
    };
    auto isMatte = [&bd] (int x, int y)
    {
        if (x < 0 || y < 0 || x >= bd.width || y >= bd.height) return false;
        const auto c = bd.getPixelColour (x, y);
        return std::abs ((int) c.getRed() - 74) <= 16
            && std::abs ((int) c.getGreen() - 48) <= 12
            && std::abs ((int) c.getBlue() - 24) <= 10;
    };

    // Window + plate corners in snapshot px.
    auto wTL = juce::Point<float> (925.0f, 270.0f).transformedBy (designToSnap (W, H));
    auto wBR = juce::Point<float> (1315.0f, 386.0f).transformedBy (designToSnap (W, H));
    const int cx = (int) ((wTL.x + wBR.x) * 0.5f);
    const int cy = (int) ((wTL.y + wBR.y) * 0.5f);

    int mL = -1, mR = -1, mT = -1, mB = -1;
    for (int x = (int) wTL.x; x <= (int) wBR.x; ++x)
        if (isPlate (x, cy)) { mL = x - (int) wTL.x; break; }
    for (int x = (int) wBR.x; x >= (int) wTL.x; --x)
        if (isPlate (x, cy)) { mR = (int) wBR.x - x; break; }
    for (int y = (int) wTL.y; y <= (int) wBR.y; ++y)
        if (isPlate (cx, y)) { mT = y - (int) wTL.y; break; }
    for (int y = (int) wBR.y; y >= (int) wTL.y; --y)
        if (isPlate (cx, y)) { mB = (int) wBR.y - y; break; }

    // Matte runs flanking the plate along the centre row.
    int runL = 0, runR = 0;
    for (int x = (int) wTL.x; x < (int) wBR.x && ! isPlate (x, cy); ++x)
        if (isMatte (x, cy)) ++runL;
    for (int x = (int) wBR.x; x > (int) wTL.x && ! isPlate (x, cy); --x)
        if (isMatte (x, cy)) ++runR;

    const double scale = (double) W / 1100.0;
    const bool pass = mL >= (int) (6 * scale) && mR >= (int) (6 * scale)
                      && mT >= (int) (3 * scale) && mB >= (int) (3 * scale)
                      && runL >= 2 && runR >= 2;
    std::printf ("[sizecheck %s] stack margins snapshot px: L %d | R %d | T %d | B %d (gates L/R >= %.0f, T/B >= %.0f) | matte runs L %d R %d %s\n",
                 tag, mL, mR, mT, mB, 6 * scale, 3 * scale, runL, runR,
                 pass ? "OK" : (isGate ? "** MARGIN FAIL **" : "(info)"));
    return ! isGate || pass;
}

static int modeSizecheck()
{
    bool ok = readoutMarginAt (1100, 550, "his   ", true);
    ok = readoutMarginAt (2240, 1120, "design", true) && ok;
    std::printf ("sizecheck: %s\n", ok ? "STACK BANDS HOLD AT BOTH SIZES" : "** CHECK **");
    return ok ? 0 : 1;
}
//==============================================================================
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
        savePng (silentImg, "/home/hatch/workspace/throne-plugin/build-v2-fix/realtrack_silent.png");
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
    savePng (img, "/home/hatch/workspace/throne-plugin/build-v2-fix/render_realtrack.png");
    std::printf ("[realtrack] band dB at snapshot: ");
    for (int b = 0; b < 8; ++b)
        std::printf ("%.1f ", (double) p->getSpectrumBandDb (b));
    std::printf ("\n");

    juce::Image::BitmapData da (silentImg, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData db (img, juce::Image::BitmapData::readOnly);
    auto inGlass = [] (int x, int y)
    {
        auto d = snapToDesign (1100, 550, (float) x, (float) y);
        return d.x >= 249 && d.x <= 1637 && d.y >= 909 && d.y <= 1003;
    };
    auto inReadout = [] (int x, int y)
    {
        auto d = snapToDesign (1100, 550, (float) x, (float) y);
        return d.x >= 920 && d.x <= 1320 && d.y >= 265 && d.y <= 391;   // merged stack plate zone (build-v2-fix)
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
    // glass - the only gold in there is the live trace).
    std::vector<double> norms;
    double sumNorm = 0.0, peakNorm = 0.0;
    for (int y = 0; y < db.height; ++y)
        for (int x = 0; x < db.width; ++x)
        {
            auto dp = snapToDesign (1100, 550, (float) x, (float) y);
            if (dp.x < 260 || dp.x > 1626 || dp.y < 920 || dp.y > 992) continue;
            const auto c = db.getPixelColour (x, y);
            if (c.getRed() > 150 && c.getGreen() > 100 && c.getBlue() < 120
                && (int) c.getRed() - (int) c.getBlue() > 70)
            {
                const double norm = 1.0 - ((double) dp.y - 920.0) / 72.0;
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
static int modePointercheck()
{
    // Pointer = value, proven geometrically on the v2 face: for
    // each knob at each value, the dark spoke's centroid bearing
    // (degrees clockwise from straight up) must equal the rotary
    // sweep's bearing -144 + value * 2.88 (JUCE's 288-degree
    // sweep), within 10 degrees. Centres/radii are the spec's:
    // POCKET (1120,470) r 74, minis (axis,724) r 95.
    struct KDef { const char* name; double cx, cy, r; };
    const KDef defs[6] = { { "POCKET", 1120, 470, 74 }, { "KNOCK", 480, 724, 95 },
                           { "GLUE", 800, 724, 95 },     { "SPACE", 1120, 724, 95 },
                           { "AIR", 1440, 724, 95 },     { "RIDE", 1760, 724, 95 } };
    struct VSet { float v[6]; const char* tag; };
    const VSet sets[3] = {
        { { 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f }, "his" },
        { { 100.0f, 0.0f, 25.0f, 50.0f, 75.0f, 100.0f }, "spreadA" },
        { { 0.0f, 100.0f, 75.0f, 25.0f, 0.0f, 50.0f }, "spreadB" },
    };
    bool ok = true;
    for (int W : { 1100, 2240 })
    {
        const int H = W / 2;
        auto p = makeProc (SR, 128);
        auto* ed = p->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (W, H);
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
                const double rS = defs[k].r * ((double) W / 2240.0);
                double sx = 0, sy = 0; long n = 0;
                const int R = (int) std::ceil (rS) + 1;
                for (int y = (int) c.y - R; y <= (int) c.y + R; ++y)
                    for (int x = (int) c.x - R; x <= (int) c.x + R; ++x)
                    {
                        if (x < 0 || y < 0 || x >= W || y >= H) continue;
                        const double dx = x + 0.5 - c.x, dy = y + 0.5 - c.y;
                        const double d = std::hypot (dx, dy);
                        if (d < rS * 0.25 || d > rS * 0.90) continue;
                        const auto col = bd.getPixelColour (x, y);
                        if (col.getRed() < 90 && col.getGreen() < 70 && col.getBlue() < 50)
                        { sx += dx; sy += dy; ++n; }
                    }
                double bearing = 0.0;
                if (n > 0)
                    bearing = std::atan2 (sx / (double) n, -sy / (double) n)
                              * 180.0 / juce::MathConstants<double>::pi;
                const double expected = -144.0 + (double) vs.v[k] * 2.88;
                double diff = std::abs (bearing - expected);
                if (diff > 180.0) diff = 360.0 - diff;
                const bool pass = n > 3 && diff <= 10.0;
                ok = ok && pass;
                std::printf ("[ptr %s %dx%d] %-6s v %5.1f: bearing %7.1f vs expected %7.1f (diff %.1f, %ld px) %s\n",
                             vs.tag, W, H, defs[k].name, (double) vs.v[k], bearing, expected,
                             diff, n, pass ? "OK" : "** POINTER OFF **");
            }
        }
    }
    std::printf ("pointercheck: %s\n", ok ? "POINTER = VALUE ON ALL SIX" : "** CHECK **");
    return ok ? 0 : 1;
}
//==============================================================================
static bool pocketFitAt (int W, int H, const char* tag, float value)
{
    auto p = makeProc();
    setKnobs (*p, value, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    render (*p, { 3, 2, 0.0f, 0.0f }, 0.5);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (W, H);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    auto ref = staticRefAt (ed, W, H);
    auto b = goldDiffRadialBox (img, ref, W, H, 1120.0, 470.0, 84.0);
    // The assembly (trim ring r 80 + disc) must centre on the
    // spec centre (1120,470), span 160 design px, and clear the
    // readout box above it (bottom edge 386) with zero overlap:
    // assembly top = 470 - 80 = 390, a 4 design px gap.
    const double gapAbove = b.y0 - 386.0;
    const bool ok = ! b.empty()
                    && std::abs (b.cx() - 1120.0) <= 5.0
                    && std::abs (b.cy() - 470.0) <= 5.0
                    && std::abs ((b.x1 - b.x0) - 160.0) <= 10.0
                    && gapAbove >= 2.0;
    std::printf ("[pocketfit %s v %.1f] assembly centre (%.0f, %.0f), span %.0f x %.0f, top %.0f -> clearance to readout %.0f design px %s\n",
                 tag, (double) value, b.cx(), b.cy(), b.x1 - b.x0, b.y1 - b.y0, b.y0,
                 gapAbove, ok ? "OK" : "** FIT FAIL **");
    return ok;
}

static int modePocketfit()
{
    bool ok = true;
    for (float v : { 0.0f, 48.8f, 100.0f })
    {
        ok = pocketFitAt (1100, 550, "his", v) && ok;
        ok = pocketFitAt (2240, 1120, "design", v) && ok;
    }
    std::printf ("pocketfit: %s\n", ok ? "ASSEMBLY SEATED, READOUT CLEARED" : "** CHECK **");
    return ok ? 0 : 1;
}
//==============================================================================
static int modeCrowncheck()
{
    // The crown state ring (spec rect (852,96,536,162)) must be
    // VISIBLE at his size: diff the learning and learned
    // snapshots against a silent idle reference inside the ring
    // zone - the breathing gold ring and the steady learned ring
    // both paint thousands of pixels there.
    const int W = 1100, H = 550;
    auto snapOf = [&] (ThroneProcessor& p)
    {
        auto* ed = p.createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (W, H);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        return ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    };
    auto p0 = makeProc (SR, 128);
    setKnobs (*p0, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    render (*p0, { 3, 2, 0.0f, 0.0f, 128 }, 0.5);
    auto idle = snapOf (*p0);

    auto p = makeProc (SR, 128);
    setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    render (*p, { 3, 2, 0.5f, 0.5f, 128 }, 1.0);
    setParam (*p, "learn", 1.0f);
    render (*p, { 3, 2, 0.5f, 0.5f, 128 }, 1.2);
    const int stLearning = p->getLearnStatus();
    auto learning = snapOf (*p);
    render (*p, { 3, 2, 0.5f, 0.5f, 128 }, 3.5);
    render (*p, { 3, 2, 0.5f, 0.5f, 128 }, 1.0);
    const int stLearned = p->getLearnStatus();
    auto learned = snapOf (*p);
    savePng (learning, "/home/hatch/workspace/throne-plugin/build-v2-fix/crown_learning.png");
    savePng (learned, "/home/hatch/workspace/throne-plugin/build-v2-fix/crown_learned.png");

    auto zoneDiff = [&] (juce::Image& img)
    {
        juce::Image::BitmapData a (idle, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData b (img, juce::Image::BitmapData::readOnly);
        long n = 0;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                auto dp = snapToDesign (W, H, (float) x, (float) y);
                if (dp.x < 830 || dp.x > 1410 || dp.y < 80 || dp.y > 280) continue;
                const auto ca = a.getPixelColour (x, y);
                const auto cb = b.getPixelColour (x, y);
                const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                          std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                          std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                if (d > 24) ++n;
            }
        return n;
    };
    const long nLearning = zoneDiff (learning);
    const long nLearned = zoneDiff (learned);
    const bool ok = stLearning == 1 && stLearned == 2 && nLearning > 800 && nLearned > 800;
    std::printf ("[crown] status learning %d / learned %d | ring-zone diff px: learning %ld, learned %ld (need > 800) %s\n",
                 stLearning, stLearned, nLearning, nLearned,
                 ok ? "OK CROWN STATE READS" : "** CROWN FAIL **");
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
            // ROUND 12 GATE RE-SPEC (deliberate, documented in
            // fix-round12/REPORT.md): the old [1.0, 5.0] range was
            // the SHALLOW voicing's depth ceiling. The user ordered
            // the pocket deeper ("Voice it deeper - make the pocket
            // obvious"), and the final build measures 6.51-7.81 dB
            // across all gated conditions and voices; the range is
            // re-specified from those measured values with ~15%
            // headroom. The gate's purpose is unchanged: the pocket
            // must engage on speech at a sane, bounded depth.
            chk (m.phraseMean >= 5.5 && m.phraseMean <= 9.0,
                 "phrase dip depth outside 5.5-9.0 dB on speech (pocket missing or excessive)");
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
                // ROUND 12 GATE RE-SPEC (deliberate, documented in
                // fix-round12/REPORT.md): breathing is now a TARGET,
                // not just a ceiling. The user ordered the pocket to
                // audibly open back up between phrases (recovery
                // 70-85% at ~400 ms gaps), so the remaining dip at
                // +400 ms must land in [12%, 32%]: under 32% proves
                // the pocket breathes; the 12% floor proves it does
                // not collapse early (the hold still bridges
                // syllable nulls - that is what stops the chopping).
                // The pre-round-12 code sat at ~50% remaining here.
                chk (m.gapDip400 >= 12.0 && m.gapDip400 <= 32.0,
                     "carve gap dip at +400 ms outside 12-32% (breathing off-target)");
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
static int modeNanstate()
{
    // Bug-hunt F1 proof (build v2, Part A.1): the hunt's own
    // corrupted-state case. A poisoned session carries APVTS
    // values at 99999 / -50 / 1e300 and a LearnedValues child
    // with pocket 1e300, knock -1e300, glue 999999999, space
    // "NaN", air 1e999 (+Inf), ride -1e999 (-Inf), plus
    // LearnApplied=1. After the fix, setStateInformation must
    // sanitise: non-finite learned values land as the defaults
    // {55,45,40,45,50,40}, finite ones clamp to 0..100 - and
    // applyAB(1) (the path that used to park SPACE on NaN) must
    // leave every live parameter finite and in range, with clean
    // audio afterwards.
    auto buildPoisoned = [] (bool withLearnApplied) -> juce::MemoryBlock
    {
        auto donor = makeProc();
        setKnobs (*donor, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
        juce::MemoryBlock mb;
        donor->getStateInformation (mb);
        auto parsed = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        std::function<void (juce::XmlElement*)> poison = [&] (juce::XmlElement* e)
        {
            for (auto* child : e->getChildIterator())
            {
                if (child->hasAttribute ("id"))
                {
                    auto id = child->getStringAttribute ("id");
                    if (id == "pocket") child->setAttribute ("value", "99999");
                    if (id == "knock")  child->setAttribute ("value", "-50");
                    if (id == "glue")   child->setAttribute ("value", "1e300");
                }
                poison (child);
            }
        };
        poison (parsed.get());
        if (auto* old = parsed->getChildByName ("LearnedValues"))
            parsed->removeChildElement (old, true);
        auto* mem = new juce::XmlElement ("LearnedValues");
        mem->setAttribute ("pocket", "1e300");
        mem->setAttribute ("knock", "-1e300");
        mem->setAttribute ("glue", "999999999");
        mem->setAttribute ("space", "NaN");
        mem->setAttribute ("air", "1e999");
        mem->setAttribute ("ride", "-1e999");
        parsed->addChildElement (mem);
        if (withLearnApplied)
        {
            auto* ap = new juce::XmlElement ("LearnApplied");
            ap->setAttribute ("value", 1);
            parsed->addChildElement (ap);
        }
        juce::MemoryBlock out;
        juce::AudioProcessor::copyXmlToBinary (*parsed, out);
        return out;
    };
    const char* ids[6] = { "pocket", "knock", "glue", "space", "air", "ride" };
    bool ok = true;

    // (1) The poisoned A-B recall: the hunt's failing case.
    {
        auto p = makeProc();
        auto mb = buildPoisoned (true);
        p->setStateInformation (mb.getData(), (int) mb.getSize());
        std::printf ("[nanstate] learnStatus after poisoned load: %d\n", p->getLearnStatus());
        p->applyAB (1);
        const float want[6] = { 100.0f, 0.0f, 100.0f, 45.0f, 50.0f, 40.0f };
        std::printf ("[nanstate] after applyAB(1): ");
        for (int i = 0; i < 6; ++i)
        {
            const float v = getParam (*p, ids[i]);
            std::printf ("%s %.2f (want %.0f) ", ids[i], (double) v, (double) want[i]);
            if (! std::isfinite (v) || std::abs (v - want[i]) > 0.11f) ok = false;
        }
        std::printf ("%s\n", ok ? "" : "** POISON SURVIVED **");
        auto m = render (*p, {}, 2.0);
        const bool audioOk = m.nanCount == 0 && ! m.allZero;
        std::printf ("[nanstate] audio after poisoned A-B: NaN %d allZero %d %s\n",
                     m.nanCount, (int) m.allZero, audioOk ? "OK" : "** AUDIO FAIL **");
        ok = ok && audioOk;
    }

    // (2) The same state re-saved must stay clean: the NaN can
    // no longer re-save itself into later sessions.
    {
        auto p = makeProc();
        auto mb = buildPoisoned (true);
        p->setStateInformation (mb.getData(), (int) mb.getSize());
        p->applyAB (1);
        juce::MemoryBlock out;
        p->getStateInformation (out);
        auto xml = juce::AudioProcessor::getXmlFromBinary (out.getData(), (int) out.getSize());
        bool clean = true;
        int memCount = 0;
        for (auto* child : xml->getChildIterator())
        {
            if (child->getTagName() != "LearnedValues") continue;
            ++memCount;
            for (int i = 0; i < 6; ++i)
            {
                const double v = child->getDoubleAttribute (ids[i], -777.0);
                if (! std::isfinite (v) || v < 0.0 || v > 100.0) clean = false;
            }
        }
        clean = clean && memCount == 1;
        std::printf ("[nanstate] re-saved state carries %d LearnedValues child(ren), all finite + in range: %s\n",
                     memCount, clean ? "yes" : "NO");
        ok = ok && clean;
    }

    std::printf ("nanstate: %s\n", ok ? "POISONED STATE SANITISED" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
static int modeBypasscheck()
{
    // Bypass proof on the SHIPPED behaviour (bug-hunt F3): the
    // analysis banks run on every block, bypassed or not - the
    // hunt's suggested bypass-skip was NOT taken in build v2
    // (the DSP is frozen except the F1 state fix; the analysis
    // cost is bounded and LEARN/spectrum must never go blind).
    // Three claims:
    //  (1) bypass stays BIT-TRANSPARENT (max |out-in| == 0),
    //  (2) the spectrum bands stay LIVE while bypassed - hotter
    //      programme moves them even though the effect is out,
    //  (3) the bands are still live after bypass lifts - and
    //      the engaged audio path is the proven one (the default
    //      suite + pockettest re-prove it end to end).
    bool ok = true;
    {
        auto p = makeProc();
        setKnobs (*p, 55.0f, 45.0f, 40.0f, 45.0f, 50.0f, 40.0f);
        setParam (*p, "bypass", 1.0f);
        int nans = 0;
        const double diff = renderMaxDiff (*p, { 3, 2, 0.5f, 0.5f }, 3.0, nans);
        const bool tOk = diff == 0.0 && nans == 0;
        ok = ok && tOk;
        std::printf ("[bypass] bit-transparency: max |out-in| = %.9f over 3s, NaN %d %s\n",
                     diff, nans, tOk ? "OK BIT-IDENTICAL" : "** BYPASS NOT TRANSPARENT **");
    }
    {
        auto p = makeProc();
        setKnobs (*p, 55.0f, 45.0f, 40.0f, 45.0f, 50.0f, 40.0f);
        render (*p, { 3, 2, 0.5f, 0.5f }, 2.0);   // bands settled on programme A
        float bandsA[8];
        for (int b = 0; b < 8; ++b) bandsA[b] = p->getSpectrumBandDb (b);
        setParam (*p, "bypass", 1.0f);
        render (*p, { 3, 2, 0.9f, 0.9f }, 2.0);   // hotter programme B, bypassed
        float bandsB[8];
        bool liveInBypass = false;
        for (int b = 0; b < 8; ++b)
        {
            bandsB[b] = p->getSpectrumBandDb (b);
            liveInBypass = liveInBypass || std::abs (bandsB[b] - bandsA[b]) > 0.01f;
        }
        std::printf ("[bypass] spectrum live while bypassed: %s (band0 %.2f -> %.2f)\n",
                     liveInBypass ? "yes" : "NO", (double) bandsA[0], (double) bandsB[0]);
        ok = ok && liveInBypass;
        setParam (*p, "bypass", 0.0f);
        render (*p, { 3, 2, 0.0f, 0.0f }, 2.0);   // silence: live bands must FALL
        bool moved = false;
        for (int b = 0; b < 8; ++b)
            moved = moved || p->getSpectrumBandDb (b) < bandsB[b] - 1.0f;
        std::printf ("[bypass] spectrum live after bypass lifts: %s\n",
                     moved ? "yes" : "NO");
        ok = ok && moved;
    }
    std::printf ("bypasscheck: %s\n", ok ? "BYPASS TRANSPARENT, ANALYSIS ALWAYS LIVE" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
static int modeHostbypass()
{
    // THE BYPASS DEFECT (Gutta, LUNA, shipped build): "toggling
    // bypass, the sound does not change." Every route a DAW can
    // take is driven here, mid-stream, at his LUNA block size
    // (128) and his video settings (POCKET 54.9, KNOCK 38,
    // GLUE 25, SPACE 57, AIR 50, RIDE 50):
    //  (1) the APVTS "bypass" parameter via setValueNotifyingHost
    //      (what the face jewel's attachment and host automation
    //      both write) - engaged carves, bypassed is BIT-EXACT,
    //      re-engaged carves again;
    //  (2) processBlockBypassed - the call the JUCE AU/VST3
    //      wrappers substitute for processBlock when the HOST
    //      bypasses the slot (getBypassParameter() is null, so
    //      this IS the host-bypass path);
    //  (3) restored session state, both ways, with the editor
    //      opened on top (reconcile must not disturb it);
    //  (4) a REAL mouse click on the editor's bypass jewel;
    //  (5) the no-sidechain truth table (report numbers): how
    //      much the engaged chain differs from dry when NO vocal
    //      feeds the sidechain - bus silent, and bus absent.
    bool ok = true;
    auto report = [&ok] (bool pass) { if (! pass) ok = false; return pass; };
    const RenderOpts prog { 3, 2, 0.5f, 0.6f, 128 };
    auto setHis = [] (ThroneProcessor& p)
    {
        setKnobs (p, 54.9f, 38.0f, 25.0f, 57.0f, 50.0f, 50.0f);
    };
    auto captureOf = [] (ThroneProcessor& p, const RenderOpts& o, double seconds)
    {
        const int blocks = (int) std::ceil (seconds * o.sr / o.blk);
        juce::AudioBuffer<float> cap (2, blocks * o.blk);
        render (p, o, seconds, &cap);
        return cap;
    };
    auto dipDb = [] (const juce::AudioBuffer<float>& wet,
                     const juce::AudioBuffer<float>& dry, float hz)
    {
        return 20.0 * std::log10 (bandRms (dry, hz, 1.0f, SR)
                                  / juce::jmax (1.0e-9, bandRms (wet, hz, 1.0f, SR)));
    };

    // Dry reference: a twin bypassed from the start (the render
    // generators are seed-fixed, so captures are sample-aligned).
    double dryPres = 0.0;
    juce::AudioBuffer<float> capDry;
    {
        auto p = makeProc (SR, 128);
        setHis (*p);
        setParam (*p, "bypass", 1.0f);
        capDry = captureOf (*p, prog, 3.0);
        dryPres = bandRms (capDry, 2500.0f, 1.0f, SR);
    }

    // (1) APVTS parameter, mid-stream.
    {
        auto p = makeProc (SR, 128);
        setHis (*p);
        auto capE = captureOf (*p, prog, 3.0);
        const double dip1 = dipDb (capE, capDry, 2500.0f);
        setParam (*p, "bypass", 1.0f);   // host-route write, mid-stream
        int nans = 0;
        const double diff = renderMaxDiff (*p, prog, 2.0, nans);
        setParam (*p, "bypass", 0.0f);
        auto capE2 = captureOf (*p, prog, 3.0);
        const double dip2 = dipDb (capE2, capDry, 2500.0f);
        std::printf ("[hb1] APVTS route: engaged dip @2.5k %.2f dB | bypassed max|out-in| %.9f (NaN %d) | re-engaged dip %.2f dB %s\n",
                     dip1, diff, nans, dip2,
                     report (dip1 > 3.0 && diff == 0.0 && nans == 0 && dip2 > 3.0)
                         ? "OK" : "** HOST-PARAM BYPASS BROKEN **");
    }

    // (2) processBlockBypassed - the wrapper's host-bypass call.
    {
        auto p = makeProc (SR, 128);
        setHis (*p);
        render (*p, prog, 1.0);   // engaged first: state is hot
        const int inCh = p->getTotalNumInputChannels();
        juce::AudioBuffer<float> buf (juce::jmax (inCh, 2), 128);
        juce::AudioBuffer<float> inCopy (2, 128);
        juce::MidiBuffer midi;
        double beatPhase = 0, scPhase = 0;
        juce::Random rngB (7), rngS (8);
        double maxDiff = 0.0;
        long sampleIndex = 0;
        const int totalBlocks = (int) (2.0 * SR / 128);
        for (int b = 0; b < totalBlocks; ++b)
        {
            for (int i = 0; i < 128; ++i)
            {
                const double t = (double) (sampleIndex + i) / SR;
                buf.setSample (0, i, genSample (3, t, beatPhase, 220.0, 0.5, rngB, 0, SR));
                buf.setSample (1, i, genSample (3, t, beatPhase, 220.0, 0.485, rngB, 1, SR));
                if (inCh > 2)
                {
                    buf.setSample (2, i, genSample (2, t, scPhase, 220.0, 0.6, rngS, 0, SR));
                    if (inCh > 3)
                        buf.setSample (3, i, genSample (2, t, scPhase, 220.0, 0.582, rngS, 1, SR));
                }
            }
            sampleIndex += 128;
            inCopy.copyFrom (0, 0, buf, 0, 0, 128);
            inCopy.copyFrom (1, 0, buf, 1, 0, 128);
            p->processBlockBypassed (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* out = buf.getReadPointer (ch);
                const float* in = inCopy.getReadPointer (ch);
                for (int i = 0; i < 128; ++i)
                    maxDiff = juce::jmax (maxDiff, (double) std::abs (out[i] - in[i]));
            }
        }
        std::printf ("[hb2] processBlockBypassed route: max|out-in| %.9f over 2s %s\n",
                     maxDiff,
                     report (maxDiff == 0.0) ? "OK" : "** WRAPPER BYPASS BROKEN **");
    }

    // (3) Restored state, both ways + editor opened on top.
    {
        auto p1 = makeProc (SR, 128);
        setHis (*p1);
        setParam (*p1, "bypass", 1.0f);
        juce::MemoryBlock stateOn;
        p1->getStateInformation (stateOn);

        auto p2 = makeProc (SR, 128);
        p2->setStateInformation (stateOn.getData(), (int) stateOn.getSize());
        const float restoredParam = getParam (*p2, "bypass");
        auto* ed = p2->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (1100, 550);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        const float afterOpenParam = getParam (*p2, "bypass");
        int nans = 0;
        const double diff = renderMaxDiff (*p2, prog, 2.0, nans);
        std::printf ("[hb3] restored bypass=ON: param %.0f, after editor open %.0f, max|out-in| %.9f %s\n",
                     (double) restoredParam, (double) afterOpenParam, diff,
                     report (restoredParam == 1.0f && afterOpenParam == 1.0f
                             && diff == 0.0 && nans == 0)
                         ? "OK" : "** RESTORED BYPASS BROKEN **");

        auto p3 = makeProc (SR, 128);
        setHis (*p3);
        juce::MemoryBlock stateOff;
        p3->getStateInformation (stateOff);
        auto p4 = makeProc (SR, 128);
        p4->setStateInformation (stateOff.getData(), (int) stateOff.getSize());
        auto capR = captureOf (*p4, prog, 3.0);
        const double dipR = dipDb (capR, capDry, 2500.0f);
        std::printf ("[hb3] restored bypass=OFF: engaged dip @2.5k %.2f dB %s\n",
                     dipR, report (dipR > 3.0) ? "OK" : "** RESTORED ENGAGED BROKEN **");
    }

    // (4) Real mouse click on the editor's bypass jewel.
    {
        auto p = makeProc (SR, 128);
        setHis (*p);
        render (*p, prog, 1.0);
        auto* ed = p->createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (1800, 900);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        auto clickAt = [] (juce::AudioProcessorEditor* e, float dx, float dy)
        {
            auto pt = designToEditorPt (*e, dx, dy);
            auto* target = e->getComponentAt (pt);
            if (target == nullptr) return juce::String ("<null>");
            auto local = target->getLocalPoint (e, pt);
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
        const float beforeClick = getParam (*p, "bypass");
        auto hit1 = clickAt (ed, 203.0f, 680.0f);   // jewel centre (spec S3)
        const float afterClick = getParam (*p, "bypass");
        int nans = 0;
        const double diff = renderMaxDiff (*p, prog, 2.0, nans);
        auto hit2 = clickAt (ed, 203.0f, 680.0f);
        const float afterClick2 = getParam (*p, "bypass");
        std::printf ("[hb4] jewel click: target %s, param %.0f -> %.0f, bypassed max|out-in| %.9f | click again -> %.0f (target %s) %s\n",
                     hit1.toRawUTF8(), (double) beforeClick, (double) afterClick, diff,
                     (double) afterClick2, hit2.toRawUTF8(),
                     report (hit1 == "bypassJewel" && beforeClick == 0.0f
                             && afterClick == 1.0f && diff == 0.0 && nans == 0
                             && afterClick2 == 0.0f)
                         ? "OK" : "** JEWEL CLICK BROKEN **");
    }

    // (5) No-sidechain truth table at his settings (numbers for
    // the report; the assertion is only that the chain is alive
    // and finite - the DELTAS are the finding).
    {
        auto measure = [&] (const char* tag, int scChannels, float scAmp)
        {
            RenderOpts o { 3, 2, 0.5f, scAmp, 128 };
            auto pw = makeProc (SR, 128, scChannels);
            setHis (*pw);
            auto capW = captureOf (*pw, o, 3.0);
            auto pd = makeProc (SR, 128, scChannels);
            setHis (*pd);
            setParam (*pd, "bypass", 1.0f);
            auto capD = captureOf (*pd, o, 3.0);
            auto rmsOf = [] (const juce::AudioBuffer<float>& c)
            {
                double s = 0; long n = 0;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float* d = c.getReadPointer (ch);
                    for (int i = c.getNumSamples() / 2; i < c.getNumSamples(); ++i)
                    { s += (double) d[i] * d[i]; ++n; }
                }
                return std::sqrt (s / (double) n);
            };
            const double overall = 20.0 * std::log10 (rmsOf (capW) / rmsOf (capD));
            std::printf ("[hb5] %s: overall %+.2f dB | 100Hz %+.2f | 1k %+.2f | 3k %+.2f | 10k %+.2f dB (engaged vs bypassed)\n",
                         tag, overall,
                         -dipDb (capW, capD, 100.0f), -dipDb (capW, capD, 1000.0f),
                         -dipDb (capW, capD, 3000.0f), -dipDb (capW, capD, 10000.0f));
            return std::isfinite (overall);
        };
        const bool finite = measure ("sidechain SILENT (bus routed, no vocal)", 2, 0.0f)
                          & measure ("sidechain ABSENT (bus disabled)        ", 0, 0.0f)
                          & measure ("sidechain FEEDING (vocal present)       ", 2, 0.6f);
        report (finite);
    }

    std::printf ("hostbypass: %s\n", ok ? "EVERY BYPASS ROUTE TRUE" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
static int modeLioncheck()
{
    // BUILD-V2-FIX - LION CLEARANCE. Gutta's verdict on the v2
    // render: "Why you got the press learn box lit up? It's going
    // into the lion's face." He was right on the old geometry:
    // the status bar spanned design x 840..1400, and the lion
    // faces MEASURED ON THE BAKED ART (gold scan of
    // Artwork/face_v2.jpg, lion-only zones that exclude the
    // throne's own gold scrollwork) reach in to:
    //   left lion inner edge:  x 871 (worst band, y 250..400)
    //   right lion inner edge: x 1356
    // so the old bar overlapped the left lion by 31 design px
    // and the right by 44. The merged stack plate spans
    // x 925..1315 - this mode proves on RENDERS at HIS size that
    // (a) the plate's bronze window lands on 925..1315 x
    // 270..386, (b) NOTHING the stack paints in any state (idle
    // vs post-LEARN: status words, digits and caption all
    // change between the two) lands in the lion face zones, and
    // (c) the gaps plate->lion clear 8 px at his size.
    const int W = 1100, H = 550;
    const double lionL = 871.0, lionR = 1356.0;

    auto snapOf = [&] (ThroneProcessor& p)
    {
        auto* ed = p.createEditor();
        std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
        ed->setVisible (true);
        ed->setSize (W, H);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        return ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    };

    // (a) Window bbox: the stack is dynamic paint, so diffing
    // the idle render against the static layer isolates it
    // exactly (a raw bronze-colour scan also matches bronze
    // tones in the art itself). The scan zone stops at y 388 -
    // above the POCKET trim ring's top (390).
    auto p = makeProc (SR, 128);
    setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    render (*p, { 3, 2, 0.0f, 0.0f, 128 }, 0.5);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (W, H);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto idle = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    savePng (idle, "/home/hatch/workspace/throne-plugin/build-v2-fix/lioncheck_idle.png");
    auto ref = staticRefAt (ed, W, H);

    double wx0 = 1e9, wx1 = -1e9, wy0 = 1e9, wy1 = -1e9;
    {
        juce::Image::BitmapData a (idle, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData b (ref, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < a.height; ++y)
            for (int x = 0; x < a.width; ++x)
            {
                auto dp = snapToDesign (W, H, (float) x, (float) y);
                if (dp.x < 880 || dp.x > 1360 || dp.y < 240 || dp.y > 388) continue;
                const auto ca = a.getPixelColour (x, y);
                const auto cb = b.getPixelColour (x, y);
                const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                          std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                          std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                if (d <= 24) continue;
                wx0 = juce::jmin (wx0, (double) dp.x); wx1 = juce::jmax (wx1, (double) dp.x);
                wy0 = juce::jmin (wy0, (double) dp.y); wy1 = juce::jmax (wy1, (double) dp.y);
            }
    }
    const bool boxOk = wx1 > 0 && std::abs (wx0 - 925.0) <= 6 && std::abs (wx1 - 1315.0) <= 6
                       && std::abs (wy0 - 270.0) <= 6 && std::abs (wy1 - 386.0) <= 6;

    // (b) Post-LEARN render: every stack line changes (status
    // words + colour, landed POCKET value, carve caption). Any
    // pixel that moves inside the lion face zones is stack paint
    // where it must never be.
    auto p2 = makeProc (SR, 128);
    setKnobs (*p2, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    render (*p2, { 3, 2, 0.5f, 0.5f, 128 }, 1.0);
    setParam (*p2, "learn", 1.0f);
    render (*p2, { 3, 2, 0.5f, 0.5f, 128 }, 3.5);
    render (*p2, { 3, 2, 0.5f, 0.5f, 128 }, 1.0);
    const int stLearned = p2->getLearnStatus();
    auto learned = snapOf (*p2);
    savePng (learned, "/home/hatch/workspace/throne-plugin/build-v2-fix/lioncheck_learned.png");

    long lionDiffL = 0, lionDiffR = 0, stackDiff = 0;
    {
        juce::Image::BitmapData a (idle, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData b (learned, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                auto dp = snapToDesign (W, H, (float) x, (float) y);
                const bool inL = dp.x >= 690 && dp.x <= lionL - 3 && dp.y >= 262 && dp.y <= 394;
                const bool inR = dp.x >= lionR + 3 && dp.x <= 1550 && dp.y >= 262 && dp.y <= 394;
                const bool inStack = dp.x >= 920 && dp.x <= 1320 && dp.y >= 265 && dp.y <= 391;
                if (! inL && ! inR && ! inStack) continue;
                const auto ca = a.getPixelColour (x, y);
                const auto cb = b.getPixelColour (x, y);
                const int d = juce::jmax (std::abs ((int) ca.getRed() - (int) cb.getRed()),
                                          std::abs ((int) ca.getGreen() - (int) cb.getGreen()),
                                          std::abs ((int) ca.getBlue() - (int) cb.getBlue()));
                if (d <= 24) continue;
                if (inL) ++lionDiffL;
                else if (inR) ++lionDiffR;
                else ++stackDiff;
            }
    }

    // (c) Gaps, from the painted window edges to the measured
    // lion faces, converted to his-size px (x1100/2240).
    const double gapLhis = (wx0 - lionL) * (1100.0 / 2240.0);
    const double gapRhis = (lionR - wx1) * (1100.0 / 2240.0);
    const bool ok = boxOk && stLearned == 2 && stackDiff > 200
                    && lionDiffL == 0 && lionDiffR == 0
                    && gapLhis >= 8.0 && gapRhis >= 8.0;
    std::printf ("[lion] window on render: design x %.0f..%.0f, y %.0f..%.0f (spec 925..1315, 270..386) %s\n",
                 wx0, wx1, wy0, wy1, boxOk ? "OK" : "** OFF **");
    std::printf ("[lion] state-change paint: %ld px inside the stack, %ld in the LEFT lion face zone, %ld in the RIGHT (allow 0 / 0), learned status %d\n",
                 stackDiff, lionDiffL, lionDiffR, stLearned);
    std::printf ("[lion] gaps at HIS size: LEFT %.1f px | RIGHT %.1f px (gate >= 8) - old bar overlapped by 31 / 44 design px\n",
                 gapLhis, gapRhis);
    std::printf ("lioncheck: %s\n", ok ? "STACK CLEAR OF BOTH LIONS" : "** CHECK **");
    return ok ? 0 : 1;
}

//==============================================================================
static int modePaintcost()
{
    // Bug-hunt F2 proof (build v2, Part A.2): per-paint cost at
    // HIS size (1100 x 550), measured the hunt's way (component
    // snapshots under the software renderer).
    //  (a) FULL face snapshot - the old build's per-tick cost
    //      (hunt baseline: 11.75 ms, ~35% of a core at 30 Hz).
    //  (b) DYNAMIC TICK: the sum of region snapshots for every
    //      zone the new timer can dirty in one tick - glass,
    //      stack plate, crown zone, A/B status, bypass
    //      line, five number boxes, and (worst case) all six
    //      slider bounds repainting too. This is the new build's
    //      worst-case per-tick paint cost; the typical tick
    //      dirties only the glass, and an idle tick dirties
    //      nothing at all.
    const int W = 1100, H = 550;
    auto p = makeProc (SR, 128);
    setKnobs (*p, 48.8f, 39.0f, 60.0f, 58.0f, 60.0f, 60.0f);
    render (*p, { 3, 2, 0.5f, 0.5f, 128 }, 2.0);
    auto* ed = p->createEditor();
    std::unique_ptr<juce::AudioProcessorEditor> holder (ed);
    ed->setVisible (true);
    ed->setSize (W, H);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);

    auto timeSnap = [&] (juce::Rectangle<int> area, int iters)
    {
        double best = 1e9;
        for (int i = 0; i < iters; ++i)
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            auto img = ed->createComponentSnapshot (area, false, 1.0f);
            const double dt = juce::Time::getMillisecondCounterHiRes() - t0;
            best = juce::jmin (best, dt);
            if (img.getWidth() == 0) return -1.0;
        }
        return best;
    };
    auto zoneRect = [&] (double x0, double y0, double x1, double y1)
    {
        auto a = juce::Point<float> ((float) x0, (float) y0).transformedBy (designToSnap (W, H));
        auto b = juce::Point<float> ((float) x1, (float) y1).transformedBy (designToSnap (W, H));
        return juce::Rectangle<float> (a, b).getSmallestIntegerContainer();
    };

    const double full = timeSnap (ed->getLocalBounds(), 15);
    double tick = 0.0;
    auto zone = [&] (const char* name, juce::Rectangle<int> r)
    {
        const double ms = timeSnap (r, 15);
        tick += ms;
        std::printf ("[paintcost]   %-14s %6.2f ms\n", name, ms);
    };
    zone ("glass", zoneRect (254, 914, 1632, 998));
    zone ("stack plate", zoneRect (925, 270, 1315, 386));
    zone ("crown zone", zoneRect (838, 82, 1402, 272));
    zone ("A/B status", zoneRect (1938, 756, 2136, 828));
    zone ("bypass line", zoneRect (108, 758, 298, 794));
    zone ("POCKET slider", zoneRect (1000, 388, 1240, 548));
    for (int ax : { 480, 800, 1120, 1440, 1760 })
    {
        zone ("number box", zoneRect (ax - 90, 566, ax + 90, 616));
        zone ("mini slider", zoneRect (ax - 105, 622, ax + 105, 826));
    }
    const double pct = full > 0 ? 100.0 * tick / full : 0.0;
    const bool ok = full > 0 && tick < full * 0.40;
    std::printf ("[paintcost] his size 1100x550: full-face paint %.2f ms (hunt baseline 11.75) | worst-case dynamic tick %.2f ms = %.0f%% of full %s\n",
                 full, tick, pct, ok ? "OK" : "** STILL HEAVY **");
    std::printf ("[paintcost] at 30 Hz: old %.0f%% of a core -> new worst case %.0f%%, typical (glass only) far less, idle 0%%\n",
                 full * 30.0 / 10.0, tick * 30.0 / 10.0);
    return ok ? 0 : 1;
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
    if (argc > 1 && std::string (argv[1]) == "nanstate")    return modeNanstate();
    if (argc > 1 && std::string (argv[1]) == "bypasscheck") return modeBypasscheck();
    if (argc > 1 && std::string (argv[1]) == "hostbypass")  return modeHostbypass();
    if (argc > 1 && std::string (argv[1]) == "paintcost")   return modePaintcost();
    if (argc > 1 && std::string (argv[1]) == "lioncheck")   return modeLioncheck();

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