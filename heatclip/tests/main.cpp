// GUTTA HEAT CLIP - workshop test harness.
// Sections:
//  [1] Ceiling holds across the full knob sweep (real + synthetic programme)
//  [2] Transfer honesty: measured DC gain vs transferSample()
//  [3] Drawn curve vs measured curve (from the rendered editor's pixels)
//  [4] Bypass bit-identical + mid-stream toggle keeps the chain alive
//  [5] Sample-rate / block-size matrix, silence, denormal tail
//  [6] State save / restore round-trip
//  [7] Soak: no drift, ceiling holds throughout
//  [8] Zero audio-thread allocations in steady state
//  [9] Editor renders + gauntlet pixel checks (tags, bypass pill,
//      knob pointer, scope curve, label visibility)
// [10] Pointer linework + tick rings that hug the cap (the FINAL
//      artwork's seating: gap ~5 px, ticks ~13 px, measured)
// [11] Mascot state machine: the cassette IS the meter (8 states,
//      monotonic with drive, hysteresis, bypass fallback, IDLE)
// [12] Preset buttons: recall landings, honest light, session
//      restore, welded ceiling re-proven at each landing
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

//==============================================================================
// Audio-thread allocation counter (stability gate).
static std::atomic<long> gAllocCount { 0 };
static std::atomic<bool> gAllocArmed { false };

void* operator new (std::size_t n)
{
    if (gAllocArmed.load (std::memory_order_relaxed))
        gAllocCount.fetch_add (1, std::memory_order_relaxed);
    void* p = std::malloc (n);
    if (p == nullptr) throw std::bad_alloc();
    return p;
}
void* operator new[] (std::size_t n) { return operator new (n); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

//==============================================================================
static int failures = 0;
static int checks = 0;

static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::printf ("  FAIL: %s\n", what.toRawUTF8());
    }
}

static std::unique_ptr<GuttaHeatClipProcessor> makeProc (double sr = 48000.0, int block = 512)
{
    auto p = std::make_unique<GuttaHeatClipProcessor>();
    p->setPlayConfigDetails (2, 2, sr, block);
    p->prepareToPlay (sr, block);
    return p;
}

// Set a parameter through the APVTS / host route, like a DAW does.
static void setParam (GuttaHeatClipProcessor& p, const char* id, float plain)
{
    auto* param = p.apvts.getParameter (id);
    jassert (param != nullptr);
    param->setValueNotifyingHost (param->convertTo0to1 (plain));
}

static float getParam (GuttaHeatClipProcessor& p, const char* id)
{
    return p.apvts.getRawParameterValue (id)->load();
}

//==============================================================================
static bool loadWav (const juce::String& path, juce::AudioBuffer<float>& out, double& srOut)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    juce::File f (path);
    if (! f.existsAsFile()) return false;
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
    if (reader == nullptr || reader->lengthInSamples <= 0) return false;
    srOut = reader->sampleRate;
    const int srcCh = (int) juce::jmin (reader->numChannels, 2u);
    out.setSize (2, (int) reader->lengthInSamples);
    out.clear();
    reader->read (&out, 0, (int) reader->lengthInSamples, 0, true, srcCh > 1);
    if (srcCh == 1) out.copyFrom (1, 0, out, 0, 0, out.getNumSamples());
    return true;
}

static juce::AudioBuffer<float> excerptOf (const juce::AudioBuffer<float>& src, int start, int num)
{
    juce::AudioBuffer<float> out (2, num);
    for (int ch = 0; ch < 2; ++ch)
        out.copyFrom (ch, 0, src, ch, start, num);
    return out;
}

// Nasty synthetic programme: peaks at 0 dBFS, low square + sines + noise.
static void genHotProgramme (juce::AudioBuffer<float>& buf, double sr, double seconds)
{
    const int n = (int) (sr * seconds);
    buf.setSize (2, n);
    juce::Random rng (12345);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        double v = 0.55 * (std::sin (juce::MathConstants<double>::twoPi * 55.0 * t) > 0.0 ? 1.0 : -1.0)
                 + 0.45 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * t)
                 + 0.30 * std::sin (juce::MathConstants<double>::twoPi * 3170.0 * t)
                 + 0.18 * (rng.nextDouble() * 2.0 - 1.0);
        v = juce::jlimit (-1.0, 1.0, v * 1.15);
        buf.setSample (0, i, (float) v);
        buf.setSample (1, i, (float) (v * 0.97));
    }
}

// Process src through the processor in blocks; returns the output.
static juce::AudioBuffer<float> renderInto (GuttaHeatClipProcessor& p, const juce::AudioBuffer<float>& src, int blockSize)
{
    juce::AudioBuffer<float> out (2, src.getNumSamples());
    juce::MidiBuffer midi;
    int pos = 0;
    while (pos < src.getNumSamples())
    {
        const int n = juce::jmin (blockSize, src.getNumSamples() - pos);
        juce::AudioBuffer<float> block (2, blockSize);
        block.clear();
        for (int ch = 0; ch < 2; ++ch)
            block.copyFrom (ch, 0, src, ch, pos, n);
        p.processBlock (block, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, pos, block, ch, 0, n);
        pos += n;
    }
    return out;
}

static float peakOf (const juce::AudioBuffer<float>& b)
{
    float pk = 0.0f;
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        pk = juce::jmax (pk, b.getMagnitude (ch, 0, b.getNumSamples()));
    return pk;
}

static int countNonFinite (const juce::AudioBuffer<float>& b)
{
    int bad = 0;
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (! std::isfinite (b.getSample (ch, i))) ++bad;
    return bad;
}

// True peak via 8x oversampling of the rendered output. The measuring
// oversampler must be the FIR equiripple: an IIR halfband rig rings
// several dB on steep waveforms and reports phantom peaks (measured
// on this very suite - the first run's "true peak" failures were
// largely the rig, not the plugin).
static float truePeakOf (const juce::AudioBuffer<float>& b)
{
    juce::dsp::Oversampling<float> os (2, 3, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple);
    os.initProcessing (4096);
    float pk = 0.0f;
    int pos = 0;
    // Guard interval: the rig's own filters ring at the buffer edges
    // (cold start on a mid-waveform signal, and the zero-flush step at
    // the end). Only count peaks from the middle of the excerpt.
    const long guardOs = 2048L * 8;
    const long totalOs = (long) b.getNumSamples() * 8;
    long osIndex = 0;
    juce::AudioBuffer<float> chunk (2, 4096);
    auto feed = [&] (const juce::AudioBuffer<float>& src, int start, int n, bool zeros)
    {
        chunk.clear();
        if (! zeros)
            for (int ch = 0; ch < 2; ++ch)
                chunk.copyFrom (ch, 0, src, ch, start, n);
        juce::dsp::AudioBlock<float> blk (chunk);
        auto up = os.processSamplesUp (blk);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
        {
            if (osIndex >= guardOs && osIndex < totalOs - guardOs)
                for (size_t ch = 0; ch < up.getNumChannels(); ++ch)
                    pk = juce::jmax (pk, std::abs (up.getChannelPointer (ch)[i]));
            ++osIndex;
        }
        os.processSamplesDown (blk);
    };
    while (pos < b.getNumSamples())
    {
        const int n = juce::jmin (4096, b.getNumSamples() - pos);
        feed (b, pos, n, false);
        pos += n;
    }
    for (int k = 0; k < 4; ++k) feed (b, 0, 4096, true); // flush
    return pk;
}

static float toDb (float lin) { return juce::Decibels::gainToDecibels (lin, -120.0f); }

//==============================================================================
static void testCeilingSweep (const juce::AudioBuffer<float>& prog, const juce::String& name)
{
    const float drives[]   = { 0.0f, 6.0f, 12.0f, 24.0f };
    const float ceilings[] = { -1.0f, -6.0f, -12.0f };
    const float outputs[]  = { 0.0f, 6.0f, 12.0f };
    const int settle = 48000, measure = 48000 * 4;

    juce::AudioBuffer<float> longProg (2, settle + measure);
    for (int ch = 0; ch < 2; ++ch)
    {
        int pos = 0;
        while (pos < longProg.getNumSamples())
        {
            const int n = juce::jmin (prog.getNumSamples(), longProg.getNumSamples() - pos);
            longProg.copyFrom (ch, pos, prog, ch, 0, n);
            pos += n;
        }
    }

    for (float d : drives) for (float c : ceilings) for (float o : outputs)
    {
        auto p = makeProc();
        setParam (*p, "drive", d);
        setParam (*p, "ceiling", c);
        setParam (*p, "output", o);
        auto out = renderInto (*p, longProg, 512);
        auto meas = excerptOf (out, settle, measure);
        const float sp = toDb (peakOf (meas));
        const float tp = toDb (truePeakOf (meas));
        const juce::String cell = name + " D" + juce::String (d, 0) + " C" + juce::String (c, 0)
                                + " O" + juce::String (o, 0);
        check (countNonFinite (meas) == 0, cell + ": finite");
        check (sp <= c + 0.05f, cell + ": sample peak " + juce::String (sp, 2) + " dB <= ceiling+0.05");
        check (tp <= c + 0.05f, cell + ": true peak " + juce::String (tp, 2) + " dB <= ceiling+0.05");
    }
}

static void testCeiling()
{
    std::printf ("[1] CEILING SWEEP (36 cells x programme)\n");
    juce::AudioBuffer<float> hot;
    genHotProgramme (hot, 48000.0, 6.0);
    testCeilingSweep (hot, "synthetic");

    juce::AudioBuffer<float> track; double sr = 0;
    if (loadWav ("/home/hatch/workspace/mastering/Pull_Up_Pop_Out_MASTER.wav", track, sr))
    {
        auto ex = excerptOf (track, 48000 * 30, 48000 * 6);
        testCeilingSweep (ex, "PullUpPopOut");
    }
    else check (false, "Pull Up Pop Out master failed to load");

    if (loadWav ("/home/hatch/workspace/user/files/made_for_this.by_dgutta912_-_MAIN__1__2026-09-13_12_00_6_tphj.wav", track, sr))
    {
        // Spot cells on the second real track (worst corners + defaults)
        auto ex = excerptOf (track, 48000 * 20, 48000 * 6);
        const float cells[][3] = { { 24, -1, 12 }, { 24, -12, 12 }, { 6, -1, 0 }, { 0, -1, 12 } };
        for (auto& cell : cells)
        {
            auto p = makeProc();
            setParam (*p, "drive", cell[0]); setParam (*p, "ceiling", cell[1]); setParam (*p, "output", cell[2]);
            juce::AudioBuffer<float> lp (2, 48000 * 5);
            for (int ch = 0; ch < 2; ++ch) lp.copyFrom (ch, 0, ex, ch, 0, 48000 * 5);
            auto out = renderInto (*p, lp, 512);
            auto meas = excerptOf (out, 48000, 48000 * 4);
            check (toDb (truePeakOf (meas)) <= cell[1] + 0.05f,
                   "MadeForThis spot cell true peak under ceiling");
        }
    }
    else check (false, "Made For This master failed to load");
}

//==============================================================================
static void testTransfer()
{
    std::printf ("[2] TRANSFER HONESTY (DC settle vs transferSample)\n");
    const float settings[][3] = { { 6, -1, 0 }, { 12, -3, 4 }, { 24, -6, 12 }, { 0, -1, 12 }, { 18, -12, -6 } };
    for (auto& s : settings)
    {
        const float dLin = juce::Decibels::decibelsToGain (s[0]);
        const float cLin = juce::Decibels::decibelsToGain (s[1]);
        const float oLin = juce::Decibels::decibelsToGain (s[2]);
        const float knee = GuttaHeatClipProcessor::kneeForDrive (s[0]);
        for (float level = -1.0f; level <= 1.001f; level += 0.1f)
        {
            if (std::abs (level) < 0.001f) continue;
            auto p = makeProc();
            setParam (*p, "drive", s[0]); setParam (*p, "ceiling", s[1]); setParam (*p, "output", s[2]);
            juce::AudioBuffer<float> dc (2, 48000);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < dc.getNumSamples(); ++i)
                    dc.setSample (ch, i, level);
            auto out = renderInto (*p, dc, 512);
            // mean of the last 1000 samples (fully settled)
            double mean = 0.0;
            for (int i = out.getNumSamples() - 1000; i < out.getNumSamples(); ++i)
                mean += out.getSample (0, i);
            mean /= 1000.0;
            const float expected = GuttaHeatClipProcessor::transferSample (level, dLin, cLin, oLin, knee);
            check (std::abs ((float) mean - expected) < 0.02f,
                   "DC " + juce::String (level, 1) + " D" + juce::String (s[0], 0)
                   + ": measured " + juce::String ((float) mean, 4)
                   + " vs transfer " + juce::String (expected, 4));
        }
    }
}

//==============================================================================
static void testBypass()
{
    std::printf ("[4] BYPASS\n");
    juce::AudioBuffer<float> prog;
    genHotProgramme (prog, 48000.0, 2.0);

    auto p = makeProc();
    setParam (*p, "drive", 24.0f); setParam (*p, "output", 12.0f);
    setParam (*p, "bypass", 1.0f);
    auto out = renderInto (*p, prog, 512);
    bool identical = out.getNumSamples() == prog.getNumSamples();
    for (int ch = 0; ch < 2 && identical; ++ch)
        identical = std::memcmp (out.getReadPointer (ch), prog.getReadPointer (ch),
                                 sizeof (float) * (size_t) prog.getNumSamples()) == 0;
    check (identical, "bypass output is bit-identical to input");

    // Mid-stream toggle: off -> on -> off, chain stays alive and honest.
    auto p2 = makeProc();
    setParam (*p2, "drive", 18.0f); setParam (*p2, "ceiling", -3.0f);
    juce::MidiBuffer midi;
    int badToggle = 0;
    for (int block = 0; block < 30; ++block)
    {
        if (block == 10) setParam (*p2, "bypass", 1.0f);
        if (block == 20) setParam (*p2, "bypass", 0.0f);
        juce::AudioBuffer<float> b (2, 512);
        for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, prog, ch, (block * 512) % 48000, 512);
        auto before = b;
        p2->processBlock (b, midi);
        if (countNonFinite (b) > 0) ++badToggle;
        if (block >= 11 && block < 20) // bypassed and settled (param is not smoothed)
            for (int ch = 0; ch < 2; ++ch)
                if (std::memcmp (b.getReadPointer (ch), before.getReadPointer (ch), sizeof (float) * 512) != 0)
                    ++badToggle;
    }
    check (badToggle == 0, "mid-stream bypass toggle: bit-identical while on, alive throughout");
}

//==============================================================================
static void testMatrix()
{
    std::printf ("[5] MATRIX / SILENCE / DENORMAL TAIL\n");
    juce::AudioBuffer<float> prog;
    genHotProgramme (prog, 48000.0, 1.0);
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (int bs : { 64, 512, 4096 })
        {
            auto p = makeProc (sr, bs);
            setParam (*p, "drive", 12.0f);
            juce::AudioBuffer<float> in (2, (int) sr);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < (int) sr; ++i)
                    in.setSample (ch, i, prog.getSample (ch, (int) ((double) i * 48000.0 / sr) % 48000));
            auto out = renderInto (*p, in, bs);
            check (countNonFinite (out) == 0, "matrix finite sr=" + juce::String (sr, 0) + " bs=" + juce::String (bs));
            check (peakOf (out) > 0.01f, "matrix not silent sr=" + juce::String (sr, 0) + " bs=" + juce::String (bs));
        }

    // Silence in -> exact silence out.
    {
        auto p = makeProc();
        juce::AudioBuffer<float> sil (2, 48000);
        sil.clear();
        auto out = renderInto (*p, sil, 512);
        check (peakOf (out) == 0.0f, "silence in, exact silence out");
    }

    // Denormal tail: hot burst then silence; tail must reach exact zero.
    {
        auto p = makeProc();
        setParam (*p, "drive", 24.0f);
        juce::AudioBuffer<float> burst (2, 48000 * 3);
        burst.clear();
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 12000; ++i)
                burst.setSample (ch, i, prog.getSample (ch, i));
        auto out = renderInto (*p, burst, 512);
        float tail = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = out.getNumSamples() - 24000; i < out.getNumSamples(); ++i)
                tail = juce::jmax (tail, std::abs (out.getSample (ch, i)));
        check (tail == 0.0f, "denormal tail reaches exact zero (tail=" + juce::String (tail, 12) + ")");
    }
}

//==============================================================================
static void testState()
{
    std::printf ("[6] STATE ROUND-TRIP\n");
    juce::AudioBuffer<float> prog;
    genHotProgramme (prog, 48000.0, 2.0);

    auto p1 = makeProc();
    setParam (*p1, "drive", 13.5f); setParam (*p1, "ceiling", -7.5f); setParam (*p1, "output", 3.5f);
    juce::MemoryBlock state;
    p1->getStateInformation (state);

    auto p2 = std::make_unique<GuttaHeatClipProcessor>();
    p2->setPlayConfigDetails (2, 2, 48000.0, 512);
    p2->setStateInformation (state.getData(), (int) state.getSize());
    p2->prepareToPlay (48000.0, 512);

    check (std::abs (getParam (*p2, "drive") - 13.5f) < 0.01f, "restored drive");
    check (std::abs (getParam (*p2, "ceiling") + 7.5f) < 0.01f, "restored ceiling");
    check (std::abs (getParam (*p2, "output") - 3.5f) < 0.01f, "restored output");

    // Warm both processors up first: p1's smoothers ramped when its
    // parameters were set after prepare, p2's snapped at prepare.
    // Compare the SECOND renders, once both are in steady state.
    renderInto (*p1, prog, 512);
    renderInto (*p2, prog, 512);
    auto o1 = renderInto (*p1, prog, 512);
    auto o2 = renderInto (*p2, prog, 512);
    bool same = true;
    for (int ch = 0; ch < 2; ++ch)
        same = same && std::memcmp (o1.getReadPointer (ch), o2.getReadPointer (ch),
                                    sizeof (float) * (size_t) prog.getNumSamples()) == 0;
    check (same, "restored processor renders bit-identical output");

    // All-knobs-down and all-knobs-up restored states stay sane.
    for (float v : { 0.0f, 1.0f })
    {
        auto p3 = makeProc();
        setParam (*p3, "drive", v > 0.5f ? 24.0f : 0.0f);
        setParam (*p3, "ceiling", v > 0.5f ? 0.0f : -24.0f);
        setParam (*p3, "output", v > 0.5f ? 12.0f : -24.0f);
        juce::MemoryBlock s3; p3->getStateInformation (s3);
        auto p4 = std::make_unique<GuttaHeatClipProcessor>();
        p4->setPlayConfigDetails (2, 2, 48000.0, 512);
        p4->setStateInformation (s3.getData(), (int) s3.getSize());
        p4->prepareToPlay (48000.0, 512);
        auto out = renderInto (*p4, prog, 512);
        check (countNonFinite (out) == 0, v > 0.5f ? "all-maxed restored state finite" : "all-down restored state finite");
    }
}

//==============================================================================
static void testSoak()
{
    std::printf ("[7] SOAK (30 loops of 4 s, hot settings)\n");
    juce::AudioBuffer<float> prog;
    genHotProgramme (prog, 48000.0, 4.0);
    auto p = makeProc();
    setParam (*p, "drive", 18.0f); setParam (*p, "ceiling", -1.0f); setParam (*p, "output", 6.0f);
    juce::AudioBuffer<float> iter2, iter30;
    bool finiteAll = true, ceilingAll = true;
    for (int it = 0; it < 30; ++it)
    {
        auto out = renderInto (*p, prog, 512);
        if (countNonFinite (out) > 0) finiteAll = false;
        if (peakOf (out) > juce::Decibels::decibelsToGain (-1.0f + 0.05f)) ceilingAll = false;
        if (it == 1) iter2 = out;
        if (it == 29) iter30 = out;
    }
    check (finiteAll, "soak: finite throughout");
    check (ceilingAll, "soak: sample peak never past ceiling+0.05");
    bool same = true;
    for (int ch = 0; ch < 2; ++ch)
        same = same && std::memcmp (iter2.getReadPointer (ch), iter30.getReadPointer (ch),
                                    sizeof (float) * (size_t) prog.getNumSamples()) == 0;
    check (same, "soak: loop 2 and loop 30 bit-identical (no drift)");
}

//==============================================================================
static void testAllocations()
{
    std::printf ("[8] ALLOCATIONS\n");
    juce::AudioBuffer<float> prog;
    genHotProgramme (prog, 48000.0, 2.0);
    auto p = makeProc();
    renderInto (*p, prog, 512); // warm-up
    juce::AudioBuffer<float> block (2, 512);
    juce::MidiBuffer midi;
    gAllocCount.store (0);
    gAllocArmed.store (true);
    for (int b = 0; b < 200; ++b)
    {
        for (int ch = 0; ch < 2; ++ch)
            block.copyFrom (ch, 0, prog, ch, (b * 512) % 48000, 512);
        p->processBlock (block, midi);
    }
    gAllocArmed.store (false);
    std::printf ("    allocations during 200 steady-state blocks: %ld\n", gAllocCount.load());
    check (gAllocCount.load() == 0, "zero allocations in processBlock (steady state)");
}

//==============================================================================
static juce::Image renderEditor (GuttaHeatClipProcessor& p, int w, int h)
{
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (w, h);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
    juce::Image img (juce::Image::ARGB, w, h, true);
    juce::Graphics g (img);
    ed->paintEntireComponent (g, true);
    return img;
}

static void savePng (const juce::Image& img, const juce::String& path)
{
    juce::File f (path);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, os);
}

static int countPixels (const juce::Image& img, juce::Rectangle<int> r,
                        const std::function<bool (juce::Colour)>& pred)
{
    int n = 0;
    r = r.getIntersection (img.getBounds());
    for (int y = r.getY(); y < r.getBottom(); ++y)
        for (int x = r.getX(); x < r.getRight(); ++x)
            if (pred (img.getPixelAt (x, y))) ++n;
    return n;
}

static double meanAbsDiff (const juce::Image& a, const juce::Image& b, juce::Rectangle<int> r)
{
    r = r.getIntersection (a.getBounds()).getIntersection (b.getBounds());
    double sum = 0.0; long n = 0;
    for (int y = r.getY(); y < r.getBottom(); ++y)
        for (int x = r.getX(); x < r.getRight(); ++x)
        {
            auto pa = a.getPixelAt (x, y), pb = b.getPixelAt (x, y);
            sum += std::abs ((int) pa.getRed() - (int) pb.getRed())
                 + std::abs ((int) pa.getGreen() - (int) pb.getGreen())
                 + std::abs ((int) pa.getBlue() - (int) pb.getBlue());
            ++n;
        }
    return n > 0 ? sum / (3.0 * (double) n) : 0.0;
}

static void testEditor()
{
    std::printf ("[9] EDITOR RENDERS + GAUNTLET PIXEL CHECKS\n");
    const juce::String dir = "/home/hatch/workspace/heat-clip-plugin/test-results/";
    constexpr int FW = GuttaHeatClipEditor::faceW, FH = GuttaHeatClipEditor::faceH;
    const int knobCx[3] = { 285, 467, 648 };
    const int knobCy = 552;

    auto p = makeProc();
    setParam (*p, "drive", 6.0f); setParam (*p, "ceiling", -1.0f); setParam (*p, "output", 0.0f);
    auto img = renderEditor (*p, FW, FH);
    savePng (img, dir + "editor-983x686.png");
    auto imgSmall = renderEditor (*p, 620, 433);
    savePng (imgSmall, dir + "editor-620x433.png");

    // Crops for the record
    savePng (img.getClippedImage (juce::Rectangle<int> (180, 470, 640, 216)), dir + "crop-knobs-tags.png");
    savePng (img.getClippedImage (juce::Rectangle<int> (590, 160, 393, 360)), dir + "crop-scope.png");
    savePng (img.getClippedImage (juce::Rectangle<int> (0, 180, 330, 290)), dir + "crop-mascot.png");
    savePng (img.getClippedImage (juce::Rectangle<int> (280, 420, 480, 140)), dir + "crop-presets.png");
    savePng (img.getClippedImage (juce::Rectangle<int> (820, 0, 163, 80)), dir + "crop-bypass.png");

    // Face actually drawn: the mascot window's red frame is strongly
    // red; the top-left shell is dark translucent red-black.
    {
        juce::Rectangle<int> frame (10, 250, 14, 150);
        const int redFrame = countPixels (img, frame, [] (juce::Colour c)
            { return c.getRed() > 75 && (int) c.getRed() > (int) c.getBlue() + 35; });
        check (redFrame > frame.getWidth() * frame.getHeight() / 2, "face artwork drawn (window frame red)");
        check (img.getPixelAt (3, 3).getBrightness() < 0.35f, "corner shows shell edge on dark backdrop");
    }

    // Default face: a fresh processor opens on the TRAP KING landing
    // (the artwork draws that button lit), so button 1 must render
    // lit and the rest dark.
    {
        auto fresh = makeProc();
        auto imgDef = renderEditor (*fresh, FW, FH);
        savePng (imgDef, dir + "editor-983x686-default.png");
        const juce::Rectangle<int> b1 (318, 446, 69, 64), b2 (396, 446, 66, 64);
        auto meanR = [] (const juce::Image& im, juce::Rectangle<int> r)
        {
            double s = 0; long n = 0;
            for (int y = r.getY(); y < r.getBottom(); ++y)
                for (int x = r.getX(); x < r.getRight(); ++x) { s += im.getPixelAt (x, y).getRed(); ++n; }
            return n > 0 ? s / (double) n : 0.0;
        };
        std::printf ("    default preset light: TRAP KING mean R %.1f, PIMP TALK mean R %.1f\n",
                     meanR (imgDef, b1), meanR (imgDef, b2));
        check (meanR (imgDef, b1) > 140.0, "default render: TRAP KING button lit (artwork's opening state)");
        check (meanR (imgDef, b2) < 100.0, "default render: PIMP TALK button dark");
    }

    // Mascot window: matte is near-black, and the IDLE cassette (red)
    // is sitting in it before any audio runs.
    {
        juce::Rectangle<int> seat (28, 198, 274, 242);
        const int cassetteRed = countPixels (img, seat, [] (juce::Colour c)
            { return c.getRed() > 120 && (int) c.getRed() > (int) c.getGreen() + 60 && c.getBlue() < 110; });
        std::printf ("    mascot seat: %d cassette-red px (IDLE state)\n", cassetteRed);
        check (cassetteRed > 1500, "mascot cassette visible in the window (IDLE)");
        juce::Rectangle<int> corner (30, 200, 12, 12);
        const int dark = countPixels (img, corner, [] (juce::Colour c) { return c.getBrightness() < 0.12f; });
        check (dark > corner.getWidth() * corner.getHeight() * 3 / 4, "mascot window matte is the sheet's near-black");
    }

    // Value tags (on the knob caps' lower arcs): cream pill with dark
    // text pixels inside.
    const int tagW = 47, tagH = 17, tagDy = 18;
    for (int k = 0; k < 3; ++k)
    {
        juce::Rectangle<int> tag (knobCx[k] - tagW / 2, knobCy + tagDy, tagW, tagH);
        const int area = tag.getWidth() * tag.getHeight();
        const int cream = countPixels (img, tag, [] (juce::Colour c)
            { return c.getRed() > 225 && c.getGreen() > 195 && c.getBlue() > 155; });
        const int dark = countPixels (img, tag, [] (juce::Colour c)
            { return c.getBrightness() < 0.32f; });
        check (cream > area / 2, "value tag at cx=" + juce::String (knobCx[k]) + " is a cream pill");
        check (dark > area / 40 && dark < area / 2, "value tag at cx=" + juce::String (knobCx[k]) + " shows dark value text");
    }

    // GAUNTLET - name-pill ink survival: the artwork's printed
    // DRIVE / CEILING / OUTPUT pills must read exactly as printed;
    // nothing the editor draws may cover them.
    {
        juce::Image faceRef = juce::ImageFileFormat::loadFrom (
            juce::File ("/home/hatch/workspace/heat-clip-plugin/artwork/face.jpg"));
        check (faceRef.isValid(), "reference artwork loaded for ink check");
        if (faceRef.isValid())
            for (int k = 0; k < 3; ++k)
            {
                juce::Rectangle<int> pill (knobCx[k] - 44, 623, 88, 24);
                auto darkInk = [] (juce::Colour c) { return c.getBrightness() < 0.35f; };
                const int inkArt = countPixels (faceRef, pill, darkInk);
                const int inkRen = countPixels (img, pill, darkInk);
                check (inkArt > 100, "artwork pill " + juce::String (k) + " has name ink to protect");
                check (inkRen > inkArt * 3 / 4, "name pill " + juce::String (k) + " ink survives in the render ("
                       + juce::String (inkRen) + " vs artwork " + juce::String (inkArt) + ")");
                check (meanAbsDiff (img, faceRef, pill) < 2.0, "name pill " + juce::String (k) + " pixels match the artwork");
            }
    }

    // Bypass pill: drawn over the artwork (differs from the raw face)
    // and changes state visibly. It sits on the free top-right
    // backdrop strip and covers no artwork.
    juce::Image faceImg = juce::ImageFileFormat::loadFrom (
        juce::File ("/home/hatch/workspace/heat-clip-plugin/artwork/face.jpg"));
    juce::Rectangle<int> byp (855, 14, 120, 32);
    check (faceImg.isValid() && meanAbsDiff (img, faceImg, byp) > 2.0, "bypass pill drawn over artwork");
    setParam (*p, "bypass", 1.0f);
    auto imgByp = renderEditor (*p, FW, FH);
    savePng (imgByp, dir + "editor-983x686-bypassed.png");
    check (meanAbsDiff (img, imgByp, byp) > 2.0, "bypass pill changes when engaged");
    setParam (*p, "bypass", 0.0f);

    // Knob pointer moves with the value.
    juce::Rectangle<int> driveKnobRect (knobCx[0] - 66, knobCy - 66, 132, 132);
    setParam (*p, "drive", 0.0f);
    auto imgD0 = renderEditor (*p, FW, FH);
    setParam (*p, "drive", 24.0f);
    auto imgD24 = renderEditor (*p, FW, FH);
    int knobDiff = 0;
    for (int y = driveKnobRect.getY(); y < driveKnobRect.getBottom(); ++y)
        for (int x = driveKnobRect.getX(); x < driveKnobRect.getRight(); ++x)
            if (imgD0.getPixelAt (x, y) != imgD24.getPixelAt (x, y)) ++knobDiff;
    check (knobDiff > 150, "DRIVE knob pointer visibly moves 0 -> 24");

    // Scope: curve pixels present, and the curve moves with DRIVE.
    juce::Rectangle<int> plot (652, 212, 271, 251);
    auto amberCore = [] (juce::Colour c)
        { return c.getRed() > 200 && c.getGreen() > 130 && c.getBlue() < 170 && c.getBrightness() > 0.45f; };
    check (countPixels (imgD24, plot, amberCore) > 120, "scope shows the live curve");
    int plotDiff = 0;
    for (int y = plot.getY(); y < plot.getBottom(); ++y)
        for (int x = plot.getX(); x < plot.getRight(); ++x)
            if (imgD0.getPixelAt (x, y) != imgD24.getPixelAt (x, y)) ++plotDiff;
    check (plotDiff > 400, "scope curve redraws when DRIVE changes");

    // Small size: tags still cream with text, curve still present.
    const int sTagY = (int) ((knobCy + tagDy) / (double) FH * 433), sTagH = juce::jmax (4, (int) (17.0 / FH * 433));
    juce::Rectangle<int> sTag ((int) (knobCx[0] / (double) FW * 620) - (int) (tagW / (double) FW * 620) / 2, sTagY,
                               (int) (tagW / (double) FW * 620), sTagH);
    const int sArea = sTag.getWidth() * sTag.getHeight();
    const int sCream = countPixels (imgSmall, sTag, [] (juce::Colour c)
        { return c.getRed() > 225 && c.getGreen() > 195 && c.getBlue() > 155; });
    check (sCream > sArea / 5, "small size: value tag still a readable cream pill");

    //==========================================================================
    std::printf ("[10] POINTER LINEWORK + TICK RINGS THAT HUG (Gutta: \"drunk tattoo artist\" / \"them lines\")\n");
    // One straight RED pointer (the FINAL art's pointers are red) from
    // centre toward the rim, identical on every knob, angle exactly
    // tracking the value. Pointer pixels live inside the cap (r < 46);
    // the tick ring lives outside it (r >= 52) - scanned separately.
    auto pointerColour = [] (juce::Colour c)
        { return c.getRed() > 170 && c.getGreen() < 130 && c.getBlue() < 130
              && (int) c.getRed() > (int) c.getGreen() + 70; };
    struct PosCase { const char* name; float vals[3]; float pos; };
    const PosCase posCases[3] = {
        { "min", { 0.0f, -24.0f, -24.0f }, 0.0f },
        { "mid", { 12.0f, -12.0f, -6.0f }, 0.5f },
        { "max", { 24.0f, 0.0f, 12.0f }, 1.0f },
    };
    juce::Image midImg;
    for (const auto& pc : posCases)
    {
        setParam (*p, "drive", pc.vals[0]); setParam (*p, "ceiling", pc.vals[1]); setParam (*p, "output", pc.vals[2]);
        auto pimg = renderEditor (*p, FW, FH);
        savePng (pimg, dir + "editor-" + juce::String (pc.name) + "-983x686.png");
        if (pc.pos == 0.5f) midImg = pimg;
        // JUCE 8's real rotary sweep: start 1.2 pi, end 2.8 pi (288
        // degrees) - verified against the JUCE source on disk and
        // against five measured positions (all within ~1.4 degrees).
        const double theta = (1.2 + 1.6 * (double) pc.pos) * juce::MathConstants<double>::pi;
        const double expX = std::sin (theta), expY = -std::cos (theta);
        int counts[3] = { 0, 0, 0 };
        double maxRs[3] = { 0, 0, 0 };
        for (int k = 0; k < 3; ++k)
        {
            const int cx = knobCx[k], cy = knobCy;
            double sx = 0, sy = 0; int n = 0, nA = 0; double maxR = 0;
            for (int y = cy - 46; y <= cy + 46; ++y)
                for (int x = cx - 46; x <= cx + 46; ++x)
                {
                    const double dx = x - cx, dy = y - cy;
                    const double r = std::sqrt (dx * dx + dy * dy);
                    if (r < 8 || r > 46) continue;
                    // The value tag's red border matches the pointer
                    // colour - keep the tag's rect out of the scan.
                    if (x >= cx - 25 && x < cx + 25 && y >= cy + 16 && y < cy + 37) continue;
                    if (! pointerColour (pimg.getPixelAt (x, y))) continue;
                    ++n; maxR = juce::jmax (maxR, r);
                    // Angle from ALL visible pointer pixels: they are
                    // collinear (one straight line), so the tag's
                    // occlusion of the middle run cannot bias the
                    // centroid direction - and the long baseline beats
                    // the short inner segment's pixel quantization.
                    sx += dx; sy += dy; ++nA;
                }
            counts[k] = n; maxRs[k] = maxR;
            check (n > 40, juce::String (pc.name) + ": knob " + juce::String (k) + " pointer pixels found (" + juce::String (n) + ")");
            if (nA > 20)
            {
                // Angle by PCA over the visible pointer pixels: at
                // min/max the tag hides the pointer's middle, leaving
                // a short stub whose centroid direction is noisy at
                // the ~1 px level; the principal axis of a straight
                // line is not.
                const double mx = sx / nA, my = sy / nA;
                double sxx = 0, syy = 0, sxy = 0;
                for (int y = cy - 46; y <= cy + 46; ++y)
                    for (int x = cx - 46; x <= cx + 46; ++x)
                    {
                        const double dx = x - cx, dy = y - cy;
                        const double r = std::sqrt (dx * dx + dy * dy);
                        if (r < 8 || r > 46) continue;
                        if (x >= cx - 25 && x < cx + 25 && y >= cy + 16 && y < cy + 37) continue;
                        if (! pointerColour (pimg.getPixelAt (x, y))) continue;
                        const double ex = dx - mx, ey = dy - my;
                        sxx += ex * ex; syy += ey * ey; sxy += ex * ey;
                    }
                const double phi = 0.5 * std::atan2 (2.0 * sxy, sxx - syy);
                double ax = std::cos (phi), ay = std::sin (phi);
                if (ax * expX + ay * expY < 0) { ax = -ax; ay = -ay; }
                const double dot = ax * expX + ay * expY;
                const double errDeg = std::acos (juce::jlimit (-1.0, 1.0, dot)) * 180.0 / juce::MathConstants<double>::pi;
                check (errDeg < 3.0, juce::String (pc.name) + ": knob " + juce::String (k)
                       + " pointer angle tracks the value (err " + juce::String (errDeg, 2) + " deg)");
                std::printf ("    %s knob %d: pointer px %d, extent %.1f, angle err %.2f deg\n", pc.name, k, n, maxR, errDeg);
            }
            // At min/max the pointer dives behind the value tag (the
            // tag's seat on the cap's lower arc), so the visible
            // extent is shorter there; at mid it reaches the rim.
            check (maxR > 34.0 && maxR < 50.0, juce::String (pc.name) + ": knob " + juce::String (k)
                   + " pointer reaches toward the rim (extent " + juce::String (maxR, 1) + ")");
        }
        // Identical geometry across knobs at the same position.
        const int cMin = juce::jmin (counts[0], counts[1], counts[2]);
        const int cMax = juce::jmax (counts[0], counts[1], counts[2]);
        check (cMin > 0 && cMax < cMin * 5 / 4 + 10, juce::String (pc.name) + ": pointer size identical across knobs");
        const double rMin = juce::jmin (maxRs[0], maxRs[1], maxRs[2]);
        const double rMax = juce::jmax (maxRs[0], maxRs[1], maxRs[2]);
        check (rMax - rMin < 4.0, juce::String (pc.name) + ": pointer length identical across knobs");
    }
    setParam (*p, "drive", 6.0f); setParam (*p, "ceiling", -1.0f); setParam (*p, "output", 0.0f);

    // Tick rings: Gutta's catch, verbatim: "Small but them lines stay
    // got space from the circle" - corrected: "Still I meant" - the
    // ticks were too small AND floated with a gap off the cap. The
    // FINAL artwork's printed rings hug: measured off the plate, the
    // printed tick inner radius is ~52 against a 47 cap (gap ~5) and
    // the ticks run ~13 px long. The drawn ring must match that
    // seating: gap within a few px of the cap, length at least 3/4 of
    // the art's, same on every knob. (The drawn ring overlays the
    // printed one at near-identical radii, so the scan reads the
    // combined visible ring - the thing Gutta's eye judges. A separate
    // check proves the DRAWN ring exists: its tick phases differ from
    // the print, so the annulus cannot be pixel-identical to the art.)
    {
        juce::Image faceRef = juce::ImageFileFormat::loadFrom (
            juce::File ("/home/hatch/workspace/heat-clip-plugin/artwork/face.jpg"));
        check (faceRef.isValid(), "reference artwork loaded for tick-hug check");
        auto tickColour = [] (juce::Colour c)
            { return c.getRed() > 110 && (int) c.getRed() > (int) c.getGreen() + 35
                  && (int) c.getRed() > (int) c.getBlue() + 25; };
        constexpr double capR = 48.0;             // drawn cap radius at native size
        constexpr double artGap = 5.0, artLen = 13.0; // measured off the plate
        if (faceRef.isValid() && midImg.isValid())
        {
            double medians[3] = { 0, 0, 0 };
            for (int k = 0; k < 3; ++k)
            {
                const int cx = knobCx[k], cy = knobCy;
                std::vector<double> inners, lengths;
                int tickPx = 0;
                for (int i = 0; i <= 36; ++i)
                {
                    if (i >= 17 && i <= 19) continue; // the pointer's own tick (mid = straight up)
                    const double a = (1.2 + 1.6 * (i / 36.0)) * juce::MathConstants<double>::pi;
                    const double dxu = std::sin (a), dyu = -std::cos (a);
                    double first = -1, last = -1;
                    for (double r = capR - 4.0; r <= capR + 30.0; r += 0.5)
                    {
                        const int px = (int) std::lround (cx + dxu * r);
                        const int py = (int) std::lround (cy + dyu * r);
                        if (tickColour (midImg.getPixelAt (px, py)))
                        {
                            if (first < 0) first = r;
                            last = r;
                        }
                    }
                    if (first > 0 && last > first) { inners.push_back (first); lengths.push_back (last - first); }
                }
                for (int y = cy - 72; y <= cy + 72; ++y)
                    for (int x = cx - 72; x <= cx + 72; ++x)
                    {
                        const double dx = x - cx, dy = y - cy;
                        const double r = std::sqrt (dx * dx + dy * dy);
                        if (r >= capR + 2 && r <= capR + 22 && tickColour (midImg.getPixelAt (x, y))) ++tickPx;
                    }
                auto median = [] (std::vector<double> v)
                {
                    std::sort (v.begin(), v.end());
                    return v.empty() ? 0.0 : v[v.size() / 2];
                };
                const double medIn = median (inners), medLen = median (lengths);
                medians[k] = medIn;
                std::printf ("    knob %d: %d tick rays, inner r %.1f (gap %.1f), tick length %.1f, ring px %d\n",
                             k, (int) inners.size(), medIn, medIn - capR, medLen, tickPx);
                check (inners.size() > 25, "tick ring " + juce::String (k) + ": ticks found all around the sweep");
                check (medIn - capR > 0.5 && medIn - capR < artGap + 4.0,
                       "tick ring " + juce::String (k) + " HUGS the cap (gap " + juce::String (medIn - capR, 1)
                       + " px vs the art's " + juce::String (artGap, 0) + ")");
                check (medLen >= artLen * 0.7, "tick ring " + juce::String (k) + " ticks long enough ("
                       + juce::String (medLen, 1) + " px vs the art's " + juce::String (artLen, 0) + ")");
                check (tickPx > 700, "tick ring " + juce::String (k) + " reads as a full ring (" + juce::String (tickPx) + " px)");
                // The drawn ring exists (not just the print showing through)
                juce::Rectangle<int> annulusBox (cx - 72, cy - 72, 144, 144);
                check (meanAbsDiff (midImg, faceRef, annulusBox) > 1.0,
                       "tick ring " + juce::String (k) + " is drawn live (annulus differs from the bare print)");
            }
            const double mn = juce::jmin (medians[0], juce::jmin (medians[1], medians[2]));
            const double mx = juce::jmax (medians[0], juce::jmax (medians[1], medians[2]));
            check (mx - mn < 2.5, "tick seating identical across knobs");
        }
    }
}

//==============================================================================
static void genSine (juce::AudioBuffer<float>& buf, double sr, double seconds, double freq, float amp)
{
    const int n = (int) (sr * seconds);
    buf.setSize (2, n);
    for (int i = 0; i < n; ++i)
    {
        const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * freq * i / sr);
        buf.setSample (0, i, v);
        buf.setSample (1, i, v * 0.98f);
    }
}

static void testMascot()
{
    std::printf ("[11] MASCOT STATE MACHINE (the cassette IS the meter)\n");
    const juce::String dir = "/home/hatch/workspace/heat-clip-plugin/test-results/";
    juce::AudioBuffer<float> silence (2, 48000), sine;
    silence.clear();
    genSine (sine, 48000.0, 2.0, 220.0, 0.89f);

    auto p = makeProc();
    setParam (*p, "ceiling", -1.0f); setParam (*p, "output", 0.0f);

    auto settledState = [&] (float driveDb, const juce::AudioBuffer<float>& prog, double secs)
    {
        setParam (*p, "drive", driveDb);
        juce::AudioBuffer<float> run;
        const int need = (int) (48000.0 * secs);
        run.setSize (2, need);
        for (int ch = 0; ch < 2; ++ch)
        {
            int pos = 0;
            while (pos < need)
            {
                const int n = juce::jmin (prog.getNumSamples(), need - pos);
                run.copyFrom (ch, pos, prog, ch, 0, n);
                pos += n;
            }
        }
        renderInto (*p, run, 512);
        return p->getMascotState();
    };

    const int idle0 = settledState (6.0f, silence, 1.0);
    std::printf ("    silence -> state %d (activity %.3f)\n", idle0, (double) p->getClipActivity());
    check (idle0 == 0, "mascot: silence settles at IDLE");
    check (p->getClipActivity() < 0.02f, "mascot: activity near zero in silence");

    const int s0 = settledState (0.0f, sine, 1.5);
    const int s3 = settledState (3.0f, sine, 1.5);
    const int s6 = settledState (6.0f, sine, 1.5);
    const int s12 = settledState (12.0f, sine, 1.5);
    const int s24 = settledState (24.0f, sine, 1.5);
    std::printf ("    drive 0 -> %d, 3 -> %d, 6 -> %d, 12 -> %d, 24 -> %d (activity %.3f)\n",
                 s0, s3, s6, s12, s24, (double) p->getClipActivity());
    check (s0 >= 1 && s0 <= 2, "mascot: clean programme reads CLEAN/WARM");
    check (s3 >= 2 && s3 <= 4, "mascot: drive 3 reads WARM..CRUNCH");
    check (s6 >= 3 && s6 <= 5, "mascot: drive 6 reads DRIVE..HOT");
    check (s12 >= 5 && s12 <= 6, "mascot: drive 12 reads HOT/CLIP");
    check (s24 == 7, "mascot: drive 24 reads SLAMMED");
    check (s0 <= s3 && s3 <= s6 && s6 <= s12 && s12 <= s24, "mascot: state advances monotonically with drive");

    // No flicker: hold drive 24 for 3 more seconds; the state may
    // not jump around once settled.
    {
        const int before = p->getMascotState();
        int lo = before, hi = before;
        juce::AudioBuffer<float> block (2, 512);
        juce::MidiBuffer midi;
        int srcPos = 0;
        for (int b = 0; b < 280; ++b)
        {
            for (int ch = 0; ch < 2; ++ch)
                block.copyFrom (ch, 0, sine, ch, srcPos, 512);
            srcPos = (srcPos + 512) % (sine.getNumSamples() - 512);
            p->processBlock (block, midi);
            lo = juce::jmin (lo, p->getMascotState());
            hi = juce::jmax (hi, p->getMascotState());
        }
        std::printf ("    hold at drive 24: state range %d..%d over 3 s\n", lo, hi);
        check (hi - lo <= 1, "mascot: settled state does not flicker (hysteresis holds)");
    }

    // Bypass: no bend happens, so the face falls back toward CLEAN,
    // and with the signal gone it lands on IDLE.
    setParam (*p, "bypass", 1.0f);
    const int sByp = settledState (24.0f, sine, 2.0);
    std::printf ("    bypassed at drive 24 -> state %d\n", sByp);
    check (sByp <= 1, "mascot: bypass falls back to CLEAN/IDLE");
    setParam (*p, "bypass", 0.0f);
    const int idle1 = settledState (24.0f, silence, 1.0);
    check (idle1 == 0, "mascot: silence after bypass returns to IDLE");

    // Editor renders in two states: SLAMMED (flames everywhere) vs
    // CLEAN (cassette present, barely any flame).
    auto flamePred = [] (juce::Colour c)
        { return c.getRed() > 180 && c.getGreen() > 80 && c.getGreen() < 175 && c.getBlue() < 80; };
    auto redPred = [] (juce::Colour c)
        { return c.getRed() > 120 && (int) c.getRed() > (int) c.getGreen() + 60 && c.getBlue() < 110; };
    juce::Rectangle<int> seat (28, 198, 274, 242);

    auto pHot = makeProc();
    setParam (*pHot, "drive", 24.0f); setParam (*pHot, "ceiling", -1.0f); setParam (*pHot, "output", 0.0f);
    renderInto (*pHot, sine, 512);
    check (pHot->getMascotState() == 7, "mascot render setup: hot processor at SLAMMED");
    auto imgHot = renderEditor (*pHot, 983, 686);
    savePng (imgHot, dir + "editor-mascot-slammed.png");
    savePng (imgHot.getClippedImage (juce::Rectangle<int> (0, 180, 330, 290)), dir + "crop-mascot-slammed.png");

    auto pClean = makeProc();
    setParam (*pClean, "drive", 0.0f); setParam (*pClean, "ceiling", -1.0f); setParam (*pClean, "output", 0.0f);
    renderInto (*pClean, sine, 512);
    auto imgClean = renderEditor (*pClean, 983, 686);
    savePng (imgClean, dir + "editor-mascot-clean.png");
    savePng (imgClean.getClippedImage (juce::Rectangle<int> (0, 180, 330, 290)), dir + "crop-mascot-clean.png");

    const int flamesHot = countPixels (imgHot, seat, flamePred);
    const int flamesClean = countPixels (imgClean, seat, flamePred);
    std::printf ("    flame px: SLAMMED %d vs CLEAN %d; cassette red: %d vs %d\n",
                 flamesHot, flamesClean, countPixels (imgHot, seat, redPred), countPixels (imgClean, seat, redPred));
    check (flamesHot > 150, "mascot render: SLAMMED state shows the fire");
    check (flamesClean < flamesHot / 3, "mascot render: CLEAN state is not on fire");
    check (countPixels (imgClean, seat, redPred) > 1500, "mascot render: CLEAN cassette present");
}

//==============================================================================
static void testPresets()
{
    std::printf ("[12] PRESET BUTTONS (recall / honest light / restore / per-preset ceiling)\n");
    const juce::String dir = "/home/hatch/workspace/heat-clip-plugin/test-results/";

    auto p = makeProc();
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    ed->setSize (983, 686);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
    auto* hed = dynamic_cast<GuttaHeatClipEditor*> (ed.get());
    check (hed != nullptr, "editor is the Heat Clip editor");
    if (hed == nullptr) return;

    auto renderNow = [&] ()
    {
        juce::Image img (juce::Image::ARGB, 983, 686, true);
        juce::Graphics g (img);
        ed->paintEntireComponent (g, true);
        return img;
    };
    auto meanR = [] (const juce::Image& im, juce::Rectangle<int> r)
    {
        double s = 0; long n = 0;
        for (int y = r.getY(); y < r.getBottom(); ++y)
            for (int x = r.getX(); x < r.getRight(); ++x) { s += im.getPixelAt (x, y).getRed(); ++n; }
        return n > 0 ? s / (double) n : 0.0;
    };
    const juce::Rectangle<int> brect[4] = {
        { 318, 446, 69, 64 }, { 396, 446, 66, 64 }, { 471, 446, 89, 64 }, { 570, 446, 87, 64 }
    };

    // Factory state: TRAP KING landing + its light on.
    check (std::abs (getParam (*p, "drive") - 18.0f) < 0.06f && std::abs (getParam (*p, "output") - 2.0f) < 0.06f,
           "factory state is the TRAP KING landing");
    check ((int) getParam (*p, "preset") == 1, "factory preset parameter = TRAP KING");
    check (hed->getPresetButton (1).isLit() && ! hed->getPresetButton (2).isLit(),
           "factory light: TRAP KING lit, PIMP TALK dark");

    // Every recall lands exactly and lights exactly one button.
    for (int idx = 1; idx <= 4; ++idx)
    {
        float d, c, o;
        GuttaHeatClipProcessor::presetLanding (idx, d, c, o);
        hed->recallPreset (idx);
        const juce::String nm = GuttaHeatClipProcessor::presetName (idx);
        check (std::abs (getParam (*p, "drive") - d) < 0.06f
               && std::abs (getParam (*p, "ceiling") - c) < 0.06f
               && std::abs (getParam (*p, "output") - o) < 0.06f,
               "recall " + nm + " lands DRIVE/CEILING/OUTPUT");
        check ((int) getParam (*p, "preset") == idx, "recall " + nm + " records the preset");
        bool lightsOk = true;
        for (int j = 1; j <= 4; ++j)
            lightsOk = lightsOk && (hed->getPresetButton (j).isLit() == (j == idx));
        check (lightsOk, "recall " + nm + " lights only its own button");
        check (c == -1.0f, nm + " keeps CEILING at -1.0 (the wall does not move)");
    }
    auto imgPresets = renderNow();
    savePng (imgPresets, dir + "editor-presets-stillhere.png");
    savePng (imgPresets.getClippedImage (juce::Rectangle<int> (280, 420, 480, 140)), dir + "crop-presets-lit.png");
    std::printf ("    button mean R (I'M STILL HERE lit): %.1f %.1f %.1f %.1f\n",
                 meanR (imgPresets, brect[0]), meanR (imgPresets, brect[1]),
                 meanR (imgPresets, brect[2]), meanR (imgPresets, brect[3]));
    check (meanR (imgPresets, brect[3]) > 140.0, "rendered light: I'M STILL HERE button glows");
    check (meanR (imgPresets, brect[0]) < 100.0, "rendered light: TRAP KING dark after switching away");

    // Knobs stay live: turn DRIVE off the landing and the light must
    // go out on its own (honest light), and the stored preset clears.
    hed->recallPreset (2);
    setParam (*p, "drive", 9.0f);
    hed->refreshPresetLights();
    bool anyLit = false;
    for (int j = 1; j <= 4; ++j) anyLit = anyLit || hed->getPresetButton (j).isLit();
    check (! anyLit, "turning a knob off-preset kills the light");
    check ((int) getParam (*p, "preset") == 0, "turning a knob off-preset clears the stored preset");

    // Session restore: recall THE KING IS BACK, save, restore into a
    // fresh processor + editor - landing, parameter and light return.
    hed->recallPreset (3);
    juce::MemoryBlock state;
    p->getStateInformation (state);
    auto p2 = std::make_unique<GuttaHeatClipProcessor>();
    p2->setPlayConfigDetails (2, 2, 48000.0, 512);
    p2->setStateInformation (state.getData(), (int) state.getSize());
    p2->prepareToPlay (48000.0, 512);
    float d3, c3, o3;
    GuttaHeatClipProcessor::presetLanding (3, d3, c3, o3);
    check (std::abs (getParam (*p2, "drive") - d3) < 0.06f && std::abs (getParam (*p2, "output") - o3) < 0.06f,
           "restored session keeps THE KING IS BACK landing");
    check ((int) getParam (*p2, "preset") == 3, "restored session keeps the preset");
    std::unique_ptr<juce::AudioProcessorEditor> ed2 (p2->createEditor());
    ed2->setSize (983, 686);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
    auto* hed2 = dynamic_cast<GuttaHeatClipEditor*> (ed2.get());
    check (hed2 != nullptr && hed2->getPresetButton (3).isLit() && ! hed2->getPresetButton (1).isLit(),
           "restored editor lights THE KING IS BACK");

    // The welded ceiling, re-proven at each preset's exact landing on
    // the hot synthetic (the [1] sweep grid does not contain these
    // exact cells - drive 18 / output +2 etc.).
    juce::AudioBuffer<float> prog;
    genHotProgramme (prog, 48000.0, 4.0);
    juce::AudioBuffer<float> longProg (2, 48000 * 3);
    for (int ch = 0; ch < 2; ++ch)
    {
        int pos = 0;
        while (pos < longProg.getNumSamples())
        {
            const int n = juce::jmin (prog.getNumSamples(), longProg.getNumSamples() - pos);
            longProg.copyFrom (ch, pos, prog, ch, 0, n);
            pos += n;
        }
    }
    for (int idx = 1; idx <= 4; ++idx)
    {
        float d, c, o;
        GuttaHeatClipProcessor::presetLanding (idx, d, c, o);
        auto pp = makeProc();
        setParam (*pp, "drive", d); setParam (*pp, "ceiling", c); setParam (*pp, "output", o);
        auto out = renderInto (*pp, longProg, 512);
        auto meas = excerptOf (out, 48000, 48000 * 2);
        const float sp = toDb (peakOf (meas));
        const float tp = toDb (truePeakOf (meas));
        const juce::String nm = GuttaHeatClipProcessor::presetName (idx);
        std::printf ("    %-16s landing D%.1f C%.1f O%+.1f: sample %.2f dB, true %.2f dB\n",
                     nm.toRawUTF8(), (double) d, (double) c, (double) o, (double) sp, (double) tp);
        check (countNonFinite (meas) == 0, nm + ": finite at its landing");
        check (sp <= c + 0.05f, nm + ": sample peak holds the welded ceiling");
        check (tp <= c + 0.05f, nm + ": true peak holds the welded ceiling");
    }
}


//==============================================================================
static void testDrawnCurve()
{
    std::printf ("[3] DRAWN CURVE vs MEASURED (pixels off the render)\n");
    auto p = makeProc();
    const float dDb = 14.0f, cDb = -4.0f, oDb = 3.0f;
    setParam (*p, "drive", dDb); setParam (*p, "ceiling", cDb); setParam (*p, "output", oDb);
    auto img = renderEditor (*p, 983, 686);

    const int plotX = 652, plotY = 212;
    const int plotW = 271, plotH = 251;
    const float dLin = juce::Decibels::decibelsToGain (dDb);
    const float cLin = juce::Decibels::decibelsToGain (cDb);
    const float oLin = juce::Decibels::decibelsToGain (oDb);
    const float knee = GuttaHeatClipProcessor::kneeForDrive (dDb);

    int sampled = 0, worstOk = 0;
    float worstErr = 0.0f;
    for (int col = 8; col < plotW - 8; col += 9)
    {
        // Brightest amber-core pixel in this column = the drawn curve.
        int bestY = -1; float bestScore = 0.0f;
        for (int y = plotY; y < plotY + plotH; ++y)
        {
            auto px = img.getPixelAt (plotX + col, y);
            if (px.getRed() > 200 && px.getBlue() < 170)
            {
                const float score = px.getBrightness();
                if (score > bestScore) { bestScore = score; bestY = y; }
            }
        }
        if (bestY < 0 || bestScore < 0.5f) continue;
        const float inAmp = (float) col / (float) plotW;
        const float drawnOut = (float) (plotY + plotH - bestY) / (float) plotH;
        const float expected = GuttaHeatClipProcessor::transferSample (inAmp, dLin, cLin, oLin, knee);
        const float err = std::abs (drawnOut - juce::jlimit (0.0f, 1.0f, expected));
        worstErr = juce::jmax (worstErr, err);
        ++sampled;
        if (err < 0.035f) ++worstOk;
    }
    std::printf ("    drawn-curve columns sampled: %d, within 0.035: %d, worst err %.4f\n",
                 sampled, worstOk, worstErr);
    check (sampled > 20, "drawn curve found across the plot");
    check (worstOk >= sampled - 2, "drawn curve matches transferSample within tolerance");
}

//==============================================================================
static void debugRun()
{
    auto probe = [] (const juce::String& label, juce::AudioBuffer<float>& prog,
                     float d, float c, float o)
    {
        auto p = makeProc();
        setParam (*p, "drive", d); setParam (*p, "ceiling", c); setParam (*p, "output", o);
        auto out = renderInto (*p, prog, 512);
        auto tail = excerptOf (out, 48000, prog.getNumSamples() - 48000);
        std::printf ("  %-28s D%.0f C%.0f O%.0f  inPeak %.3f  samplePeak %.3f (%.2f dB)  truePeak %.2f dB\n",
                     label.toRawUTF8(), d, c, o, peakOf (prog), peakOf (tail), toDb (peakOf (tail)),
                     toDb (truePeakOf (tail)));
    };

    juce::AudioBuffer<float> sine (2, 96000), square (2, 96000), hot (2, 96000);
    for (int i = 0; i < 96000; ++i)
    {
        const double t = i / 48000.0;
        const float s = (float) (0.9 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * t));
        const float q = (float) (0.9 * (std::sin (juce::MathConstants<double>::twoPi * 100.0 * t) > 0 ? 1.0 : -1.0));
        for (int ch = 0; ch < 2; ++ch) { sine.setSample (ch, i, s); square.setSample (ch, i, q); }
    }
    juce::AudioBuffer<float> hotFull;
    genHotProgramme (hotFull, 48000.0, 2.0);
    hot.makeCopyOf (hotFull);

    probe ("sine440", sine, 0, -1, 0);
    probe ("sine440", sine, 0, -12, 0);
    probe ("square100", square, 0, -1, 0);
    probe ("square100", square, 0, -12, 0);
    probe ("hot", hot, 0, -1, 0);
    probe ("hot", hot, 0, -12, 0);
    probe ("hot defaults-ish", hot, 6, -1, 0);
    probe ("hot worst", hot, 6, -1, 12);
    probe ("hot worst2", hot, 24, -1, 12);
    probe ("square worst", square, 6, -1, 12);

    // Worst-cell probes on three programmes at the frozen tuning:
    // Pull Up Pop Out (real), a band-limited hot synthetic (fair hot
    // programme: dense harmonics, no aliasing hash), and the hash.
    juce::AudioBuffer<float> track; double srT = 0;
    loadWav ("/home/hatch/workspace/mastering/Pull_Up_Pop_Out_MASTER.wav", track, srT);
    auto pupo = excerptOf (track, 48000 * 30, 48000 * 2);

    juce::AudioBuffer<float> bl (2, 96000);
    {
        double pk = 0.0;
        std::vector<double> mono (96000);
        for (int i = 0; i < 96000; ++i)
        {
            const double t = i / 48000.0;
            double v = 0.0;
            for (int h = 1; h <= 24; ++h)
                v += (0.55 / h) * std::sin (juce::MathConstants<double>::twoPi * 55.0 * h * t + 0.3 * h);
            v += 0.35 * std::sin (juce::MathConstants<double>::twoPi * 1244.0 * t)
               + 0.25 * std::sin (juce::MathConstants<double>::twoPi * 5274.0 * t);
            v *= 0.75 + 0.25 * std::sin (juce::MathConstants<double>::twoPi * 0.5 * t);
            mono[i] = v;
            pk = juce::jmax (pk, std::abs (v));
        }
        for (int i = 0; i < 96000; ++i)
            for (int ch = 0; ch < 2; ++ch)
                bl.setSample (ch, i, (float) (mono[i] / pk * (ch == 0 ? 1.0 : 0.97)));
    }

    std::printf ("  === frozen tuning: finalMargin %.2f dB ===\n", (double) GuttaHeatClipProcessor::finalMarginDb);
    const float cells[][3] = { { 6, -1, 12 }, { 24, -1, 12 }, { 24, -6, 12 }, { 0, -1, 0 }, { 12, -12, 6 } };
    for (auto& cell : cells)
    {
        probe ("PUPO", pupo, cell[0], cell[1], cell[2]);
        probe ("bandlim", bl, cell[0], cell[1], cell[2]);
        probe ("hash", hot, cell[0], cell[1], cell[2]);
    }

    auto lp = makeProc();
    std::printf ("  reported latency: %d samples (%.2f ms at 48 kHz)\n",
                 lp->getLatencySamples(), lp->getLatencySamples() / 48.0);
}

//==============================================================================
// [13] ANTI-SMUDGE (finish round 2026-12-10): the first baked plate masked
// five huge rectangles over the callouts and diffusion-filled them, leaving
// blurry smudge patches where detailed PCB texture belonged. This check
// measures gradient texture inside the former callout zones vs the shell
// ring around them, plus the fraction of dead-smooth 16x16 blocks. It would
// have caught the old plate (ratios 0.06-0.18, dead blocks 0.75-1.00) and
// passes the clean plate (ratios 0.32-1.01, dead blocks 0.00-0.06), at
// native size and at the small editor size.
static void testAntiSmudge()
{
    std::printf ("[13] ANTI-SMUDGE PLATE TEXTURE (former callout zones)\n");
    juce::File f ("/home/hatch/workspace/heat-clip-plugin/artwork/face.jpg");
    auto face = juce::ImageFileFormat::loadFrom (f);
    check (face.isValid(), "anti-smudge: face.jpg loads");
    if (! face.isValid()) return;

    struct Zone { const char* name; int x0, y0, x1, y1; };
    const Zone zones[] = { { "TRIM",    810, 130, 975, 245 },
                           { "PRESETS", 460, 340, 675, 440 },
                           { "KNEE",    740, 520, 975, 630 } };
    for (auto [w, h] : { std::pair<int,int> { 983, 686 }, { 620, 433 } })
    {
        auto img = face.rescaled (w, h, juce::Graphics::highResamplingQuality);
        auto lum = [&] (int x, int y)
        {
            auto c = img.getPixelAt (juce::jlimit (0, w - 1, x), juce::jlimit (0, h - 1, y));
            return ((int) c.getRed() + (int) c.getGreen() + (int) c.getBlue()) / 3.0;
        };
        auto grad = [&] (int x, int y)
        {
            return std::abs (lum (x + 1, y) - lum (x, y)) + std::abs (lum (x, y + 1) - lum (x, y));
        };
        const double sx = w / 983.0, sy = h / 686.0;
        for (auto& z : zones)
        {
            const int x0 = (int) (z.x0 * sx), y0 = (int) (z.y0 * sy);
            const int x1 = (int) (z.x1 * sx), y1 = (int) (z.y1 * sy);
            double inSum = 0.0; long inN = 0;
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) { inSum += grad (x, y); ++inN; }
            const int r = 18;
            double ringSum = 0.0; long ringN = 0;
            for (int y = juce::jmax (0, y0 - r); y < juce::jmin (h, y1 + r); ++y)
                for (int x = juce::jmax (0, x0 - r); x < juce::jmin (w, x1 + r); ++x)
                    if (x < x0 || x >= x1 || y < y0 || y >= y1) { ringSum += grad (x, y); ++ringN; }
            const double ratio = (inSum / inN) / juce::jmax (1e-9, ringSum / ringN);
            int blocks = 0, dead = 0;
            for (int by = y0; by + 16 <= y1; by += 16)
                for (int bx = x0; bx + 16 <= x1; bx += 16)
                {
                    double bs = 0.0;
                    for (int y = by; y < by + 16; ++y)
                        for (int x = bx; x < bx + 16; ++x) bs += grad (x, y);
                    ++blocks;
                    if (bs / 256.0 < 1.5) ++dead;
                }
            const double deadFrac = blocks > 0 ? (double) dead / blocks : 1.0;
            std::printf ("    %s %dx%d: gradRatio %.3f deadBlocks %.2f\n",
                         z.name, w, h, ratio, deadFrac);
            check (ratio > 0.25, juce::String ("anti-smudge ") + z.name + " texture ratio > 0.25 at "
                                 + juce::String (w) + "px");
            check (deadFrac < 0.35, juce::String ("anti-smudge ") + z.name + " dead blocks < 0.35 at "
                                    + juce::String (w) + "px");
        }
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String mode = argc > 1 ? juce::String (argv[1]) : juce::String();

    if (mode == "debug")
    {
        debugRun();
        return 0;
    }
    if (mode == "render")
    {
        testEditor();
        testDrawnCurve();
        testAntiSmudge();
    }
    else
    {
        for (int pass = 1; pass <= 2; ++pass)
        {
            std::printf ("=== PASS %d ===\n", pass);
            testCeiling();
            testTransfer();
            testBypass();
            testMatrix();
            testState();
        }
        testSoak();
        testAllocations();
        testEditor();
        testDrawnCurve();
        testMascot();
        testPresets();
        testAntiSmudge();
    }

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
