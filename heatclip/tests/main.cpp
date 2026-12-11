// GUTTA HEAT CLIP - workshop test harness.
// Sections:
//  [1] Ceiling holds across the full knob sweep (real + synthetic programme)
//  [2] Transfer honesty: measured DC gain vs transferSampleDbDb()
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
// [11] Fire reads THREE ways (RIGHT / TOO HOT / TERRIBLE + IDLE):
//      zone transitions vs measured bend, hysteresis, bypass
// [12] NO PRESETS: panel blank, preset parameter inert, session
//      restore keeps knob values, ceiling at former landings
// [13] Anti-smudge plate texture (former callout zones)
// [14] NUMBERS AUDIT: every number on the face vs measured reality
//      (tags, KNEE %, TRIM line, scope curve, ceiling promise)
// [15] BEHAVIOUR (Chili model, 2026-12-10): no jump on insert,
//      level-matched drive, gentle diagonal transfer, fire zones
//      vs measured distortion (programme + sine THD)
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
    std::printf ("[2] TRANSFER HONESTY (DC settle vs transferSampleDb)\n");
    const float settings[][3] = { { 6, -1, 0 }, { 12, -3, 4 }, { 24, -6, 12 }, { 0, -1, 12 }, { 18, -12, -6 } };
    for (auto& s : settings)
    {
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
            const float expected = GuttaHeatClipProcessor::transferSampleDb (level, s[0], s[1], s[2]);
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
    const int knobCx[3] = { 342, 480, 618 }; // printed knobs' centres (knob fix round)
    const int knobCy = 586;

    auto p = makeProc();
    setParam (*p, "drive", 6.0f); setParam (*p, "ceiling", -1.0f); setParam (*p, "output", 0.0f);
    auto img = renderEditor (*p, FW, FH);
    savePng (img, dir + "editor-983x720.png");
    auto imgSmall = renderEditor (*p, 620, 454);
    savePng (imgSmall, dir + "editor-620x454.png");

    // Crops for the record
    savePng (img.getClippedImage (juce::Rectangle<int> (180, 504, 640, 216)), dir + "crop-knobs-tags.png");
    savePng (img.getClippedImage (juce::Rectangle<int> (590, 194, 393, 360)), dir + "crop-scope.png");
    savePng (img.getClippedImage (juce::Rectangle<int> (0, 214, 330, 290)), dir + "crop-mascot.png");
    savePng (img.getClippedImage (juce::Rectangle<int> (280, 440, 420, 110)), dir + "crop-panel.png");
    savePng (img.getClippedImage (juce::Rectangle<int> (820, 34, 163, 80)), dir + "crop-bypass.png");

    // Face actually drawn: the mascot window's red frame is strongly
    // red; the top-left shell is dark translucent red-black.
    {
        juce::Rectangle<int> frame (10, 284, 14, 150);
        const int redFrame = countPixels (img, frame, [] (juce::Colour c)
            { return c.getRed() > 75 && (int) c.getRed() > (int) c.getBlue() + 35; });
        check (redFrame > frame.getWidth() * frame.getHeight() / 2, "face artwork drawn (window frame red)");
        check (img.getPixelAt (3, 3).getBrightness() < 0.35f, "corner shows shell edge on dark backdrop");
    }

    // Default face: a fresh processor opens at DRIVE 6 / CEILING -1 /
    // OUTPUT 0 (presets killed 2026-12-10 - the face teaches), the
    // chrome HANDLE is on top of the radio (Gutta caught it missing
    // in LUNA), and the mid panel is blank artwork - no printed
    // preset buttons, no ghost lettering.
    {
        auto fresh = makeProc();
        check (std::abs (getParam (*fresh, "drive") - 6.0f) < 0.06f
               && std::abs (getParam (*fresh, "ceiling") + 1.0f) < 0.06f
               && std::abs (getParam (*fresh, "output")) < 0.06f,
               "factory opening is DRIVE 6 / CEILING -1 / OUTPUT 0");
        auto imgDef = renderEditor (*fresh, FW, FH);
        savePng (imgDef, dir + "editor-983x720-default.png");
        savePng (imgDef.getClippedImage (juce::Rectangle<int> (0, 0, 983, 200)), dir + "crop-handle.png");

        auto chrome = [] (juce::Colour c)
            { return c.getRed() > 80 && c.getGreen() > 80 && c.getBlue() > 80
                  && std::abs ((int) c.getRed() - (int) c.getBlue()) < 45; };
        const int railPx = countPixels (imgDef, juce::Rectangle<int> (320, 16, 320, 16), chrome);
        const int postLPx = countPixels (imgDef, juce::Rectangle<int> (290, 34, 22, 86), chrome);
        const int postRPx = countPixels (imgDef, juce::Rectangle<int> (646, 34, 22, 86), chrome);
        std::printf ("    handle chrome px: grip rail %d, left post %d, right post %d\n",
                     railPx, postLPx, postRPx);
        check (railPx > 600, "HANDLE: chrome grip rail present on top of the radio");
        check (postLPx > 300 && postRPx > 300, "HANDLE: both chrome posts present");
        const int gripDark = countPixels (imgDef, juce::Rectangle<int> (340, 32, 280, 28),
            [] (juce::Colour c) { return c.getBrightness() < 0.35f; });
        check (gripDark > 280 * 28 / 2, "HANDLE: black ribbed grip between the posts");

        // The handle is HIS artwork: render vs the design picture
        // itself (plate offset 95,78), leader-line column excluded.
        juce::Image design = juce::ImageFileFormat::loadFrom (
            juce::File ("/home/hatch/workspace/heat-clip-plugin/DESIGN-V3-redblack-boombox-FINAL-2026-12-10.jpg"));
        check (design.isValid(), "design artwork loaded for handle match");
        if (design.isValid())
        {
            auto designCrop = design.getClippedImage (juce::Rectangle<int> (95, 78, 983, 720));
            const double dL = meanAbsDiff (imgDef, designCrop, juce::Rectangle<int> (285, 10, 185, 120));
            const double dR = meanAbsDiff (imgDef, designCrop, juce::Rectangle<int> (492, 10, 185, 120));
            std::printf ("    handle vs design artwork meanAbsDiff: left %.2f right %.2f\n", dL, dR);
            check (dL < 7.0 && dR < 7.0, "HANDLE: pixels match Gutta's design artwork");
        }

        // Blank panel: no cream preset lettering, no lit-button red.
        juce::Rectangle<int> panel (340, 458, 282, 57);
        const int creamPx = countPixels (imgDef, panel, [] (juce::Colour c)
            { return c.getRed() > 200 && c.getGreen() > 170 && c.getBlue() > 130; });
        const int redPx = countPixels (imgDef, panel, [] (juce::Colour c)
            { return c.getRed() > 150 && (int) c.getRed() > (int) c.getGreen() + 60; });
        std::printf ("    blank panel: cream lettering px %d, bright red px %d\n", creamPx, redPx);
        check (creamPx == 0, "NO PRESETS: no ghost lettering on the panel");
        check (redPx == 0, "NO PRESETS: no printed button bodies on the panel");
    }

    // Mascot window: matte is near-black, and the IDLE cassette (red)
    // is sitting in it before any audio runs.
    {
        juce::Rectangle<int> seat (34, 246, 254, 208);
        const int cassetteRed = countPixels (img, seat, [] (juce::Colour c)
            { return c.getRed() > 120 && (int) c.getRed() > (int) c.getGreen() + 60 && c.getBlue() < 110; });
        std::printf ("    mascot seat: %d cassette-red px (IDLE state)\n", cassetteRed);
        check (cassetteRed > 1500, "mascot cassette visible in the window (IDLE)");
        juce::Rectangle<int> corner (38, 250, 12, 12);
        const int dark = countPixels (img, corner, [] (juce::Colour c) { return c.getBrightness() < 0.12f; });
        check (dark > corner.getWidth() * corner.getHeight() * 3 / 4, "mascot window matte is the sheet's near-black");
    }

    // Value tags (on the knob caps' lower arcs): cream pill with dark
    // text pixels inside.
    const int tagW = 47, tagH = 17, tagDy = 34;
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

    // PEPPER BLUEPRINT name pills: INPUT GAIN / THRESHOLD / POST
    // drawn as cream pills over the printed DRIVE/CEILING/OUTPUT.
    // Cream pill present, dark name ink present, wider than print.
    for (int k = 0; k < 3; ++k)
    {
        juce::Rectangle<int> pill (knobCx[k] - 61, 646, 122, 36);
        const int area = pill.getWidth() * pill.getHeight();
        const int cream = countPixels (img, pill, [] (juce::Colour c)
            { return c.getRed() > 225 && c.getGreen() > 195 && c.getBlue() > 155; });
        const int ink = countPixels (img, pill, [] (juce::Colour c)
            { return c.getBrightness() < 0.35f; });
        check (cream > area / 3, "pepper name pill " + juce::String (k) + " is a cream pill");
        check (ink > 150, "pepper name pill " + juce::String (k) + " shows name ink (" + juce::String (ink) + ")");
    }

    // Bypass pill: drawn over the artwork (differs from the raw face)
    // and changes state visibly. It sits on the free top-right
    // backdrop strip and covers no artwork.
    juce::Image faceImg = juce::ImageFileFormat::loadFrom (
        juce::File ("/home/hatch/workspace/heat-clip-plugin/artwork/face.jpg"));
    juce::Rectangle<int> byp (855, 48, 120, 32);
    check (faceImg.isValid() && meanAbsDiff (img, faceImg, byp) > 2.0, "bypass pill drawn over artwork");
    setParam (*p, "bypass", 1.0f);
    auto imgByp = renderEditor (*p, FW, FH);
    savePng (imgByp, dir + "editor-983x720-bypassed.png");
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
    juce::Rectangle<int> plot (666, 260, 250, 226);
    auto amberCore = [] (juce::Colour c)
        { return c.getRed() > 200 && c.getGreen() > 130 && c.getBlue() < 170 && c.getBrightness() > 0.45f; };
    check (countPixels (imgD24, plot, amberCore) > 120, "scope shows the live curve");
    int plotDiff = 0;
    for (int y = plot.getY(); y < plot.getBottom(); ++y)
        for (int x = plot.getX(); x < plot.getRight(); ++x)
            if (imgD0.getPixelAt (x, y) != imgD24.getPixelAt (x, y)) ++plotDiff;
    check (plotDiff > 400, "scope curve redraws when DRIVE changes");

    // Small size: tags still cream with text, curve still present.
    const int sTagY = (int) ((knobCy + tagDy) / (double) FH * 454), sTagH = juce::jmax (4, (int) (17.0 / FH * 454));
    juce::Rectangle<int> sTag ((int) (knobCx[0] / (double) FW * 620) - (int) (tagW / (double) FW * 620) / 2, sTagY,
                               (int) (tagW / (double) FW * 620), sTagH);
    const int sArea = sTag.getWidth() * sTag.getHeight();
    const int sCream = countPixels (imgSmall, sTag, [] (juce::Colour c)
        { return c.getRed() > 225 && c.getGreen() > 195 && c.getBlue() > 155; });
    check (sCream > sArea / 5, "small size: value tag still a readable cream pill");

    //==========================================================================
    std::printf ("[10] POINTER LINEWORK + SMALL TICKS WITH SPACE + NO GHOST KNOBS (Gutta: \"drunk tattoo artist\" / \"them lines\")\n");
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
        savePng (pimg, dir + "editor-" + juce::String (pc.name) + "-983x720.png");
        if (pc.pos == 0.5f) midImg = pimg;
        // JUCE 8's real rotary sweep: start 1.2 pi, end 2.8 pi (288
        // degrees) - verified against the JUCE source on disk and
        // against five measured positions (all within ~1.4 degrees).
        const double theta = (1.2 + 1.6 * (double) pc.pos) * juce::MathConstants<double>::pi;
        const double expX = std::sin (theta), expY = -std::cos (theta);
        int counts[3] = { 0, 0, 0 };
        double maxRs[3] = { 0, 0, 0 };
        double widths[3] = { 0, 0, 0 };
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
                    if (x >= cx - 25 && x < cx + 25 && y >= cy + 32 && y < cy + 53) continue;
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
                        if (x >= cx - 25 && x < cx + 25 && y >= cy + 32 && y < cy + 53) continue;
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
                // Pointer width from the PCA minor axis (rectangle:
                // variance across the width = w^2/12).
                const double tr = sxx + syy;
                const double disc = std::sqrt (juce::jmax (0.0, (sxx - syy) * (sxx - syy) + 4.0 * sxy * sxy));
                widths[k] = std::sqrt (12.0 * juce::jmax (0.0, (tr - disc) * 0.5) / (double) nA);
                std::printf ("    %s knob %d: pointer px %d, extent %.1f, width %.2f, angle err %.2f deg\n",
                             pc.name, k, n, maxR, widths[k], errDeg);
            }
            // Pointer extent r38 by design: short enough that its
            // lowest reach never crosses the value tag at +34.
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
        const double wMin = juce::jmin (widths[0], juce::jmin (widths[1], widths[2]));
        const double wMax = juce::jmax (widths[0], juce::jmax (widths[1], widths[2]));
        check (wMin > 2.5 && wMax < 6.5 && wMax - wMin < 1.2,
               juce::String (pc.name) + ": pointer width identical across knobs ("
               + juce::String (wMin, 2) + ".." + juce::String (wMax, 2) + " px)");
    }
    setParam (*p, "drive", 6.0f); setParam (*p, "ceiling", -1.0f); setParam (*p, "output", 0.0f);

    // Tick rings + ghost knobs (knob fix round, Gutta: "Look at
    // that pic and those knobs"). Standing spec: tick lines SMALL
    // with SPACE from the circle. Drawn ring: 25 ticks, inner
    // r = cap(46) + 7 gap, minors 6 / majors 9 long, outer r62 <
    // half the 138 px spacing so rings never overlap. The printed
    // knobs/tick rings are erased from the plate (annulus r44-73),
    // so the plate annulus must carry ZERO bright-red printed-tick
    // pixels, and the render beyond the drawn ring (r65-72) too.
    {
        juce::Image faceRef = juce::ImageFileFormat::loadFrom (
            juce::File ("/home/hatch/workspace/heat-clip-plugin/artwork/face.jpg"));
        check (faceRef.isValid(), "reference artwork loaded for tick/ghost check");
        auto tickColour = [] (juce::Colour c)
            { return c.getRed() > 110 && (int) c.getRed() > (int) c.getGreen() + 35
                  && (int) c.getRed() > (int) c.getBlue() + 25; };
        constexpr double capR = 46.0;             // drawn cap radius at native size
        if (faceRef.isValid() && midImg.isValid())
        {
            double medians[3] = { 0, 0, 0 }, medLens[3] = { 0, 0, 0 };
            for (int k = 0; k < 3; ++k)
            {
                const int cx = knobCx[k], cy = knobCy;
                std::vector<double> inners, lengths;
                int tickPx = 0, ghostPlate = 0, ghostRender = 0;
                for (int i = 0; i <= 24; ++i)
                {
                    if (i >= 11 && i <= 13) continue; // the pointer's own tick (mid = straight up)
                    const double a = (1.2 + 1.6 * (i / 24.0)) * juce::MathConstants<double>::pi;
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
                for (int y = cy - 74; y <= cy + 56; ++y)
                    for (int x = cx - 74; x <= cx + 74; ++x)
                    {
                        const double dx = x - cx, dy = y - cy;
                        const double r = std::sqrt (dx * dx + dy * dy);
                        if (r >= capR + 2 && r <= capR + 20 && tickColour (midImg.getPixelAt (x, y))) ++tickPx;
                        if (r >= 50 && r <= 72 && tickColour (faceRef.getPixelAt (x, y))) ++ghostPlate;
                        if (r >= 65 && r <= 72 && tickColour (midImg.getPixelAt (x, y))) ++ghostRender;
                    }
                auto median = [] (std::vector<double> v)
                {
                    std::sort (v.begin(), v.end());
                    return v.empty() ? 0.0 : v[v.size() / 2];
                };
                const double medIn = median (inners), medLen = median (lengths);
                medians[k] = medIn; medLens[k] = medLen;
                std::printf ("    knob %d: %d tick rays, inner r %.1f (gap %.1f), tick length %.1f, ring px %d, ghost plate/render %d/%d\n",
                             k, (int) inners.size(), medIn, medIn - capR, medLen, tickPx, ghostPlate, ghostRender);
                check (inners.size() > 18, "tick ring " + juce::String (k) + ": ticks found all around the sweep");
                check (medIn - capR > 5.5 && medIn - capR < 8.5,
                       "tick ring " + juce::String (k) + " SMALL with SPACE from the circle (gap "
                       + juce::String (medIn - capR, 1) + " px)");
                check (medLen >= 5.0 && medLen <= 9.5,
                       "tick ring " + juce::String (k) + " ticks small ("
                       + juce::String (medLen, 1) + " px long)");
                check (medIn + medLen < 69.0,
                       "tick ring " + juce::String (k) + " never overlaps its neighbour (outer r "
                       + juce::String (medIn + medLen, 1) + " < 69 half-spacing)");
                check (tickPx > 180, "tick ring " + juce::String (k) + " reads as a full ring ("
                       + juce::String (tickPx) + " px)");
                check (ghostPlate == 0,
                       "NO GHOST KNOB " + juce::String (k) + ": printed tick ring erased from plate ("
                       + juce::String (ghostPlate) + " bright-red annulus px)");
                check (ghostRender < 20,
                       "NO GHOST KNOB " + juce::String (k) + ": nothing printed beyond the drawn ring ("
                       + juce::String (ghostRender) + " px at r65-72)");
                juce::Rectangle<int> annulusBox (cx - 72, cy - 72, 144, 144);
                check (meanAbsDiff (midImg, faceRef, annulusBox) > 1.0,
                       "tick ring " + juce::String (k) + " is drawn live (annulus differs from the bare print)");
            }
            const double mn = juce::jmin (medians[0], juce::jmin (medians[1], medians[2]));
            const double mx = juce::jmax (medians[0], juce::jmax (medians[1], medians[2]));
            check (mx - mn < 2.5, "tick seating identical across knobs");
            const double lmn = juce::jmin (medLens[0], juce::jmin (medLens[1], medLens[2]));
            const double lmx = juce::jmax (medLens[0], juce::jmax (medLens[1], medLens[2]));
            check (lmx - lmn < 2.5, "tick length identical across knobs");
        }
    }

    // Pointer never crosses the value tag, at the extremes where it
    // points down-left / down-right: no pointer-colour pixels inside
    // the tag rect (inset past its border) in min/max renders.
    {
        setParam (*p, "drive", 0.0f); setParam (*p, "ceiling", -24.0f); setParam (*p, "output", -24.0f);
        auto imgMin = renderEditor (*p, FW, FH);
        setParam (*p, "drive", 24.0f); setParam (*p, "ceiling", 0.0f); setParam (*p, "output", 12.0f);
        auto imgMax = renderEditor (*p, FW, FH);
        for (int k = 0; k < 3; ++k)
        {
            juce::Rectangle<int> tagIn (knobCx[k] - tagW / 2 + 6, knobCy + tagDy + 4, tagW - 12, tagH - 8); // inset past the tag border
            const int crossMin = countPixels (imgMin, tagIn, pointerColour);
            const int crossMax = countPixels (imgMax, tagIn, pointerColour);
            check (crossMin == 0 && crossMax == 0,
                   "pointer " + juce::String (k) + " never crosses the value tag (min "
                   + juce::String (crossMin) + " / max " + juce::String (crossMax) + " px inside tag)");
        }
        setParam (*p, "drive", 6.0f); setParam (*p, "ceiling", -1.0f); setParam (*p, "output", 0.0f);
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
    std::printf ("[11] FIRE = THREE READINGS (RIGHT / TOO HOT / TERRIBLE)\n");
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

    // Zone sweep: settled fire zone + bend envelope vs DRIVE on a
    // -1 dBFS sine (ceiling -1, output 0). The face must read RIGHT
    // at gentle drive, TERRIBLE slammed, and climb monotonically.
    const float sweepDrives[] = { 0, 3, 6, 9, 12, 15, 18, 21, 24 };
    int zones[9]; float acts[9];
    for (int i = 0; i < 9; ++i)
    {
        settledState (sweepDrives[i], sine, 1.5);
        zones[i] = p->getFireZone(); acts[i] = p->getClipActivity();
        std::printf ("    drive %4.0f -> zone %d sprite %d activity %.3f\n",
                     (double) sweepDrives[i], zones[i], p->getMascotState(), (double) acts[i]);
    }
    bool mono = true;
    for (int i = 1; i < 9; ++i) mono = mono && zones[i] >= zones[i - 1];
    check (mono, "fire zone climbs monotonically with drive");
    check (zones[0] == 1, "fire: drive 0 reads RIGHT");
    // A constant -1 dBFS sine is hotter than any programme: at the
    // opening drive 6 its measured THD is ~7.7%, so TOO HOT there is
    // the honest read. On Gutta's actual masters the opening reads
    // RIGHT (proven in [15]); the sine gate is "never TERRIBLE".
    check (zones[1] == 1, "fire: drive 3 on hot sine reads RIGHT");
    check (zones[2] <= 2, "fire: drive 6 (opening) on hot sine never TERRIBLE");
    check (zones[8] == 3, "fire: drive 24 reads TERRIBLE");
    check (zones[4] >= 2, "fire: drive 12 reads TOO HOT or worse");
    // One face per zone: sprites are exactly WARM / HOT / SLAMMED.
    settledState (0.0f, sine, 1.5);
    check (p->getMascotState() == 2, "fire: RIGHT wears the WARM cassette");
    settledState (24.0f, sine, 1.5);
    check (p->getMascotState() == 7, "fire: TERRIBLE wears the SLAMMED cassette");

    // No flicker: hold drive 24 for 3 more seconds; the state may
    // not jump around once settled.
    {
        const int before = p->getFireZone();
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
            lo = juce::jmin (lo, p->getFireZone());
            hi = juce::jmax (hi, p->getFireZone());
        }
        std::printf ("    hold at drive 24: state range %d..%d over 3 s\n", lo, hi);
        check (hi == lo, "fire: settled zone does not flicker (hysteresis holds)");
    }

    // Bypass: no bend happens, so the face falls back toward CLEAN,
    // and with the signal gone it lands on IDLE.
    setParam (*p, "bypass", 1.0f);
    const int sByp = settledState (24.0f, sine, 2.0);
    std::printf ("    bypassed at drive 24 -> zone %d sprite %d\n", p->getFireZone(), sByp);
    check (p->getFireZone() == 0 && sByp == 0, "fire: OFF when bypassed (pepper blueprint)");
    setParam (*p, "bypass", 0.0f);
    const int idle1 = settledState (24.0f, silence, 1.0);
    check (idle1 == 0, "mascot: silence after bypass returns to IDLE");

    // Editor renders in two states: SLAMMED (flames everywhere) vs
    // CLEAN (cassette present, barely any flame).
    auto flamePred = [] (juce::Colour c)
        { return c.getRed() > 180 && c.getGreen() > 80 && c.getGreen() < 175 && c.getBlue() < 80; };
    auto redPred = [] (juce::Colour c)
        { return c.getRed() > 120 && (int) c.getRed() > (int) c.getGreen() + 60 && c.getBlue() < 110; };
    juce::Rectangle<int> seat (34, 246, 254, 208);

    auto pHot = makeProc();
    setParam (*pHot, "drive", 24.0f); setParam (*pHot, "ceiling", -1.0f); setParam (*pHot, "output", 0.0f);
    renderInto (*pHot, sine, 512);
    check (pHot->getMascotState() == 7, "mascot render setup: hot processor at SLAMMED");
    auto imgHot = renderEditor (*pHot, 983, 720);
    savePng (imgHot, dir + "editor-mascot-slammed.png");
    savePng (imgHot.getClippedImage (juce::Rectangle<int> (0, 214, 330, 290)), dir + "crop-mascot-slammed.png");

    auto pClean = makeProc();
    setParam (*pClean, "drive", 0.0f); setParam (*pClean, "ceiling", -1.0f); setParam (*pClean, "output", 0.0f);
    renderInto (*pClean, sine, 512);
    auto imgClean = renderEditor (*pClean, 983, 720);
    savePng (imgClean, dir + "editor-mascot-clean.png");
    savePng (imgClean.getClippedImage (juce::Rectangle<int> (0, 214, 330, 290)), dir + "crop-mascot-clean.png");

    const int flamesHot = countPixels (imgHot, seat, flamePred);
    const int flamesClean = countPixels (imgClean, seat, flamePred);
    std::printf ("    flame px: SLAMMED %d vs CLEAN %d; cassette red: %d vs %d\n",
                 flamesHot, flamesClean, countPixels (imgHot, seat, redPred), countPixels (imgClean, seat, redPred));
    check (flamesHot > 150, "mascot render: SLAMMED state shows the fire");
    check (flamesClean < flamesHot / 3, "mascot render: RIGHT state is not on fire");
    check (countPixels (imgClean, seat, redPred) > 1500, "mascot render: RIGHT cassette present");
}

//==============================================================================
static void testNoPresets()
{
    std::printf ("[12] NO PRESETS (panel blank / parameter inert / restore / ceiling)\n");
    const juce::String dir = "/home/hatch/workspace/heat-clip-plugin/test-results/";

    auto p = makeProc();
    // Factory opening, no preset lit because there are no presets.
    check (std::abs (getParam (*p, "drive") - 6.0f) < 0.06f
           && std::abs (getParam (*p, "ceiling") + 1.0f) < 0.06f
           && std::abs (getParam (*p, "output")) < 0.06f,
           "factory opening DRIVE 6 / CEILING -1 / OUTPUT 0");
    check ((int) getParam (*p, "preset") == 0, "factory preset parameter = 0 (inert)");

    // The PRESET parameter is host-compatibility only: writing any
    // old preset value must not move a knob or change the sound.
    juce::AudioBuffer<float> prog;
    genHotProgramme (prog, 48000.0, 1.0);
    setParam (*p, "drive", 11.0f); setParam (*p, "ceiling", -2.0f); setParam (*p, "output", 1.0f);
    auto outA = renderInto (*p, prog, 512);
    for (int idx = 1; idx <= 4; ++idx)
    {
        setParam (*p, "preset", (float) idx);
        check (std::abs (getParam (*p, "drive") - 11.0f) < 0.06f
               && std::abs (getParam (*p, "ceiling") + 2.0f) < 0.06f
               && std::abs (getParam (*p, "output") - 1.0f) < 0.06f,
               "preset parameter " + juce::String (idx) + " moves no knob (inert)");
    }
    auto pB = makeProc();
    setParam (*pB, "drive", 11.0f); setParam (*pB, "ceiling", -2.0f); setParam (*pB, "output", 1.0f);
    setParam (*pB, "preset", 3.0f);
    auto outB = renderInto (*pB, prog, 512);
    bool same = outA.getNumSamples() == outB.getNumSamples();
    for (int ch = 0; ch < 2 && same; ++ch)
        same = std::memcmp (outA.getReadPointer (ch), outB.getReadPointer (ch),
                            sizeof (float) * (size_t) outA.getNumSamples()) == 0;
    check (same, "preset parameter does not change the sound (bit-identical)");

    // Session restore: knob values saved by any build come back.
    juce::MemoryBlock state;
    p->getStateInformation (state);
    auto p2 = std::make_unique<GuttaHeatClipProcessor>();
    p2->setPlayConfigDetails (2, 2, 48000.0, 512);
    p2->setStateInformation (state.getData(), (int) state.getSize());
    p2->prepareToPlay (48000.0, 512);
    check (std::abs (getParam (*p2, "drive") - 11.0f) < 0.06f
           && std::abs (getParam (*p2, "ceiling") + 2.0f) < 0.06f
           && std::abs (getParam (*p2, "output") - 1.0f) < 0.06f,
           "restored session keeps DRIVE/CEILING/OUTPUT values");

    // Rendered panel is blank artwork (no buttons drawn by editor).
    auto img = renderEditor (*p, 983, 720);
    savePng (img, dir + "editor-nopresets.png");
    juce::Rectangle<int> panel (340, 458, 282, 57);
    const int creamPx = countPixels (img, panel, [] (juce::Colour c)
        { return c.getRed() > 200 && c.getGreen() > 170 && c.getBlue() > 130; });
    const int redPx = countPixels (img, panel, [] (juce::Colour c)
        { return c.getRed() > 150 && (int) c.getRed() > (int) c.getGreen() + 60; });
    check (creamPx == 0 && redPx == 0, "rendered panel blank: no buttons, no ghost lettering");

    // Welded ceiling re-proven at the four former preset landings
    // (the settings still exist as knob positions; the wall holds).
    const float landings[4][3] = { { 18, -1, 2 }, { 7, -1, 0 }, { 13, -1, 1 }, { 4, -1, 0 } };
    juce::AudioBuffer<float> hot;
    genHotProgramme (hot, 48000.0, 4.0);
    juce::AudioBuffer<float> longProg (2, 48000 * 3);
    for (int ch = 0; ch < 2; ++ch)
    {
        int pos = 0;
        while (pos < longProg.getNumSamples())
        {
            const int n = juce::jmin (hot.getNumSamples(), longProg.getNumSamples() - pos);
            longProg.copyFrom (ch, pos, hot, ch, 0, n);
            pos += n;
        }
    }
    for (auto& L : landings)
    {
        auto pp = makeProc();
        setParam (*pp, "drive", L[0]); setParam (*pp, "ceiling", L[1]); setParam (*pp, "output", L[2]);
        auto out = renderInto (*pp, longProg, 512);
        auto meas = excerptOf (out, 48000, 48000 * 2);
        const float sp = toDb (peakOf (meas));
        const float tp = toDb (truePeakOf (meas));
        std::printf ("    former landing D%.0f C%.0f O%+.0f: sample %.2f dB, true %.2f dB\n",
                     (double) L[0], (double) L[1], (double) L[2], (double) sp, (double) tp);
        check (sp <= L[1] + 0.05f && tp <= L[1] + 0.05f,
               "ceiling holds at former landing D" + juce::String (L[0], 0));
    }
}


//==============================================================================
static void testDrawnCurve()
{
    std::printf ("[3] DRAWN CURVE vs MEASURED (pixels off the render)\n");
    auto p = makeProc();
    const float dDb = 14.0f, cDb = -4.0f, oDb = 3.0f;
    setParam (*p, "drive", dDb); setParam (*p, "ceiling", cDb); setParam (*p, "output", oDb);
    auto img = renderEditor (*p, 983, 720);

    const int plotX = 666, plotY = 260;
    const int plotW = 250, plotH = 226;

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
        const float inAmp = (float) (col - 8) / (float) (plotW - 16);
        const float drawnOut = (float) (plotY + plotH - 8 - bestY) / (float) (plotH - 16);
        const float expected = GuttaHeatClipProcessor::transferSampleDb (inAmp, dDb, cDb, oDb);
        const float err = std::abs (drawnOut - juce::jlimit (0.0f, 1.0f, expected));
        worstErr = juce::jmax (worstErr, err);
        ++sampled;
        if (err < 0.035f) ++worstOk;
    }
    std::printf ("    drawn-curve columns sampled: %d, within 0.035: %d, worst err %.4f\n",
                 sampled, worstOk, worstErr);
    check (sampled > 20, "drawn curve found across the plot");
    check (worstOk >= sampled - 2, "drawn curve matches transferSampleDb within tolerance");

    // Containment (Gutta 2026-12-10 ~21:15 AKST: "all kinds of
    // line pop up boxes messed up"): no curve-amber pixel may
    // appear OUTSIDE the scope screen rect.
    {
        int outside = 0;
        for (int y = 220; y < 540; ++y)
            for (int x = 620; x < 960; ++x)
            {
                // 4px frame margin: printed screen-edge glow lives there
                if (x >= plotX - 4 && x < plotX + plotW + 4 && y >= plotY - 4 && y < plotY + plotH + 4) continue;
                auto px = img.getPixelAt (x, y);
                if (px.getRed() > 200 && px.getGreen() > 120 && px.getBlue() < 170) ++outside;
            }
        std::printf ("    curve-amber px outside scope screen: %d\n", outside);
        check (outside == 0, "scope lines contained inside the screen box");
    }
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
    const Zone zones[] = { { "TRIM",    810, 164, 975, 279 },
                           { "CENTRE",  460, 374, 675, 452 },
                           { "KNEE",    740, 554, 975, 664 } };
    for (auto [w, h] : { std::pair<int,int> { 983, 720 }, { 620, 454 } })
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
        const double sx = w / 983.0, sy = h / 720.0;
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

//==============================================================================
// [14] NUMBERS AUDIT (Gutta: "make sure them numbers right" / "If
// they lying to me then they're not working"). Every number the face
// shows, checked against measured reality:
//  - value tags: format sweep over the full stepped ranges + live
//    tags in a real editor vs the APVTS values
//  - KNEE %: displayed % vs the knee fitted from measured DC bend
//  - TRIM line: drawn row vs the ceiling it claims
//  - scope curve: drawn columns vs transferSampleDb at 4 settings
//    ([2] already proves transferSampleDb vs the audio path)
//  - ceiling promise: measured true peak vs the CEILING tag number
static void testNumbersAudit()
{
    std::printf ("[14] NUMBERS AUDIT (every number on the face vs measured reality)\n");

    // --- value-tag format sweep (full stepped ranges) ---
    struct Range { const char* name; float lo, hi; bool plus; };
    const Range ranges[3] = { { "DRIVE", 0.0f, 24.0f, false },
                              { "CEILING", -24.0f, 0.0f, false },
                              { "OUTPUT", -24.0f, 12.0f, true } };
    for (auto& r : ranges)
    {
        float worst = 0.0f; int bad = 0;
        for (float v = r.lo; v <= r.hi + 0.001f; v += 0.1f)
        {
            const juce::String txt = GuttaHeatClipEditor::formatDb (v, r.plus);
            const float parsed = txt.getFloatValue();
            worst = juce::jmax (worst, std::abs (parsed - v));
            if (! txt.endsWith (" dB") || txt.contains ("-0.0")
                || (r.plus && v >= 0.0f && ! txt.startsWithChar ('+'))
                || (! r.plus && txt.startsWithChar ('+')))
                ++bad;
        }
        std::printf ("    %s tag sweep %.0f..%+.0f: worst |shown-actual| %.4f dB, format faults %d\n",
                     r.name, (double) r.lo, (double) r.hi, (double) worst, bad);
        check (worst < 0.051f, juce::String (r.name) + " tag never lies by more than rounding");
        check (bad == 0, juce::String (r.name) + " tag format clean (sign, units, no -0.0)");
    }
    check (GuttaHeatClipEditor::formatDb (-0.0f, true) == "+0.0 dB",
           "OUTPUT tag at zero reads +0.0 dB, never +-0.0");

    // --- live tags in a real editor vs APVTS truth ---
    {
        auto p = makeProc();
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setSize (983, 720);
        auto* hed = dynamic_cast<GuttaHeatClipEditor*> (ed.get());
        check (hed != nullptr, "numbers audit: editor created");
        const float cases[4][3] = { { 6.0f, -1.0f, 0.0f }, { 0.0f, -24.0f, -24.0f },
                                    { 24.0f, 0.0f, 12.0f }, { 13.7f, -3.2f, 4.9f } };
        for (auto& c : cases)
        {
            setParam (*p, "drive", c[0]); setParam (*p, "ceiling", c[1]); setParam (*p, "output", c[2]);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (120); // timer refreshes tags
            const bool ok = hed->getTagText (0) == GuttaHeatClipEditor::formatDb (getParam (*p, "drive"), false)
                         && hed->getTagText (1) == GuttaHeatClipEditor::formatDb (getParam (*p, "ceiling"), false)
                         && hed->getTagText (2) == GuttaHeatClipEditor::formatDb (getParam (*p, "output"), true);
            std::printf ("    live tags D%s C%s O%s\n", hed->getTagText (0).toRawUTF8(),
                         hed->getTagText (1).toRawUTF8(), hed->getTagText (2).toRawUTF8());
            check (ok, "live tags match the actual parameter values");
        }
    }

    // --- KNEE % vs measured bend ---
    // At driven = 1 (input = ceiling/effectiveDrive) the shaper law
    // gives out = ceiling * (1 - knee * (1 - tanh(1))) before the
    // compensation + OUTPUT gain. With CEILING -12 / OUTPUT -12 the
    // safety stages stay linear, so the settled DC output fits the
    // knee the audio really used.
    for (float driveDb : { 0.0f, 6.0f, 12.0f, 18.0f, 24.0f })
    {
        const float ceilDb = -12.0f, outDb = -12.0f;
        const float cLin = juce::Decibels::decibelsToGain (ceilDb);
        const float oLin = juce::Decibels::decibelsToGain (outDb - GuttaHeatClipProcessor::compensationDb (driveDb));
        const float dLin = juce::Decibels::decibelsToGain (GuttaHeatClipProcessor::effectiveDriveDb (driveDb));
        const float x = cLin / dLin; // driven == 1
        auto p = makeProc();
        setParam (*p, "drive", driveDb); setParam (*p, "ceiling", ceilDb); setParam (*p, "output", outDb);
        juce::AudioBuffer<float> dc (2, 48000);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < dc.getNumSamples(); ++i) dc.setSample (ch, i, x);
        auto out = renderInto (*p, dc, 512);
        double mean = 0.0;
        for (int i = out.getNumSamples() - 1000; i < out.getNumSamples(); ++i)
            mean += out.getSample (0, i);
        mean /= 1000.0;
        const double kneeMeas = (1.0 - mean / ((double) cLin * oLin)) / (1.0 - std::tanh (1.0));
        const int shown = GuttaHeatClipEditor::kneePercent (driveDb);
        std::printf ("    KNEE drive %4.0f: face shows %d%%, measured bend fits %.1f%%\n",
                     (double) driveDb, shown, kneeMeas * 100.0);
        check (std::abs (shown - kneeMeas * 100.0) < 2.0,
               "KNEE % at drive " + juce::String (driveDb, 0) + " matches the measured bend");
    }

    // --- TRIM line row vs the ceiling it claims ---
    {
        const int plotX = 666, plotY = 260, plotW = 250, plotH = 226;
        for (float ceilDb : { -1.0f, -6.0f, -12.0f, -18.0f })
        {
            auto p = makeProc();
            setParam (*p, "drive", 6.0f); setParam (*p, "ceiling", ceilDb); setParam (*p, "output", 0.0f);
            auto img = renderEditor (*p, 983, 720);
            savePng (img.getClippedImage (juce::Rectangle<int> (630, 220, 330, 300)),
                     "/home/hatch/workspace/heat-clip-plugin/test-results/crop-scope-trim" + juce::String ((int) -ceilDb) + ".png");
            // Dashed TRIM line: dash-contrast score (pixels in the
            // 5-on segments minus the 5-off gaps) so the solid curve
            // top, which shares the colour family, cannot fake it.
            // The audit asks: is the dash row AT the claimed ceiling
            // row (local max within +-6 px, strong score)?
            auto dashScore = [&] (int y)
            {
                int on = 0, gap = 0;
                for (int x = plotX + 6; x < plotX + plotW - 90; ++x) // left of TRIM/KNEE labels
                {
                    auto px = img.getPixelAt (x, y);
                    if (px.getRed() > 110 && px.getGreen() > 70 && px.getGreen() < 170
                        && px.getBlue() < 110 && (int) px.getRed() > (int) px.getGreen() + 25)
                        ((x - plotX) % 10 < 5 ? on : gap)++;
                }
                return on - gap;
            };
            const float cLin0 = juce::Decibels::decibelsToGain (ceilDb);
            const int expRow = (int) std::lround (plotY + plotH - 8
                               - juce::jlimit (0.0f, 1.0f, cLin0) * (plotH - 16));
            int bestRow = expRow, bestScore = -100000;
            for (int y = expRow - 6; y <= expRow + 6; ++y)
            {
                const int sc = dashScore (y);
                if (sc > bestScore) { bestScore = sc; bestRow = y; }
            }
            std::printf ("    TRIM dash score at claimed row: %d\n", bestScore);
            check (bestScore > 25, "TRIM dashes actually drawn at the claimed row");
            const float cLin = juce::Decibels::decibelsToGain (ceilDb);
            const float expectedY = plotY + plotH - 8 - juce::jlimit (0.0f, 1.0f, cLin) * (plotH - 16);
            std::printf ("    TRIM ceiling %5.1f dB: line row %d, expected %.1f (err %.1f px)\n",
                         (double) ceilDb, bestRow, (double) expectedY,
                         std::abs ((float) bestRow - expectedY));
            check (bestRow > 0 && std::abs ((float) bestRow - expectedY) < 3.0f,
                   "TRIM line sits at the ceiling it claims (" + juce::String (ceilDb, 0) + " dB)");
        }
    }

    // --- scope curve vs transferSampleDb at four settings ---
    {
        const int plotX = 666, plotY = 260, plotW = 250, plotH = 226;
        const float settings[4][3] = { { 6, -1, 0 }, { 18, -1, 2 }, { 24, -6, 12 }, { 0, -12, -6 } };
        for (auto& st : settings)
        {
            auto p = makeProc();
            setParam (*p, "drive", st[0]); setParam (*p, "ceiling", st[1]); setParam (*p, "output", st[2]);
            auto img = renderEditor (*p, 983, 720);
            int sampled = 0, okCols = 0; float worst = 0.0f;
            for (int col = 8; col < plotW - 8; col += 9)
            {
                int bestY = -1; float bestScore = 0.0f;
                for (int y = plotY; y < plotY + plotH; ++y)
                {
                    auto px = img.getPixelAt (plotX + col, y);
                    if (px.getRed() > 200 && px.getBlue() < 170 && px.getBrightness() > bestScore)
                    { bestScore = px.getBrightness(); bestY = y; }
                }
                if (bestY < 0 || bestScore < 0.5f) continue;
                const float inAmp = (float) (col - 8) / (float) (plotW - 16);
                const float drawn = (float) (plotY + plotH - 8 - bestY) / (float) (plotH - 16);
                const float expected = GuttaHeatClipProcessor::transferSampleDb (inAmp, st[0], st[1], st[2]);
                const float err = std::abs (drawn - juce::jlimit (0.0f, 1.0f, expected));
                worst = juce::jmax (worst, err);
                ++sampled; if (err < 0.035f) ++okCols;
            }
            std::printf ("    curve D%.0f C%.0f O%+.0f: %d/%d cols true, worst err %.4f\n",
                         (double) st[0], (double) st[1], (double) st[2], okCols, sampled, (double) worst);
            check (sampled > 20 && okCols >= sampled - 2,
                   "scope curve true at D" + juce::String (st[0], 0));
        }
    }
}

//==============================================================================
// BS.1770 integrated loudness (K-weighting + absolute/relative gates),
// implemented in the harness so loudness claims are measured, not vibes.
static double integratedLufs (const juce::AudioBuffer<float>& b, double sr)
{
    struct Biquad { double b0,b1,b2,a1,a2; double x1=0,x2=0,y1=0,y2=0;
        double run (double x) { double y=b0*x+b1*x1+b2*x2-a1*y1-a2*y2; x2=x1;x1=x;y2=y1;y1=y; return y; } };
    auto shelf = [&] { const double f0=1681.974450955533,G=3.999843853973347,Q=0.7071752369554196;
        const double K=std::tan(juce::MathConstants<double>::pi*f0/sr), Vh=std::pow(10.0,G/20.0), Vb=std::pow(Vh,0.4996667741545416);
        const double a0=1+K/Q+K*K;
        return Biquad{(Vh+Vb*K/Q+K*K)/a0, 2*(K*K-Vh)/a0, (Vh-Vb*K/Q+K*K)/a0, 2*(K*K-1)/a0, (1-K/Q+K*K)/a0}; };
    auto hp = [&] { const double f0=38.13547087602444,Q=0.5003270373238773;
        const double K=std::tan(juce::MathConstants<double>::pi*f0/sr), a0=1+K/Q+K*K;
        return Biquad{1/a0,-2/a0,1/a0, 2*(K*K-1)/a0, (1-K/Q+K*K)/a0}; };
    const int n=b.getNumSamples(), chs=b.getNumChannels();
    std::vector<double> kw ((size_t) n * 2, 0.0);
    for (int ch=0; ch<2; ++ch) { auto s1=shelf(); auto s2=hp();
        for (int i=0;i<n;++i) kw[(size_t)i*2+ch]=s2.run(s1.run(b.getSample(juce::jmin(ch,chs-1),i))); }
    const int blk=(int)(0.4*sr), hop=(int)(0.1*sr);
    std::vector<double> zs;
    for (int start=0; start+blk<=n; start+=hop) { double acc=0;
        for (int i=start;i<start+blk;++i) acc+=kw[(size_t)i*2]*kw[(size_t)i*2]+kw[(size_t)i*2+1]*kw[(size_t)i*2+1];
        zs.push_back(acc/blk); }
    auto gated=[&](double thresh){ double acc=0; int cnt=0;
        for (double z:zs) if (-0.691+10*std::log10(z+1e-12)>thresh){acc+=z;++cnt;}
        return cnt? -0.691+10*std::log10(acc/cnt) : -70.0; };
    const double absG=gated(-70.0);
    return gated(absG-10.0);
}

// THD of a rendered sine via Goertzel at harmonics 2..19 vs fundamental.
static double thdPercent (const juce::AudioBuffer<float>& b, double sr, double freq)
{
    const int n=b.getNumSamples();
    auto mag=[&](double f){ double re=0,im=0;
        for (int i=0;i<n;++i){ const double w=0.5-0.5*std::cos(2*juce::MathConstants<double>::pi*i/(n-1));
            const double ph=2*juce::MathConstants<double>::pi*f*i/sr;
            re+=b.getSample(0,i)*w*std::cos(ph); im-=b.getSample(0,i)*w*std::sin(ph); }
        return std::sqrt(re*re+im*im); };
    const double fund=mag(freq); double harm2=0;
    for (int k=2;k<20;++k){ const double m=mag(freq*k); harm2+=m*m; }
    return 100.0*std::sqrt(harm2)/fund;
}

static void testBehaviour()
{
    std::printf ("[15] BEHAVIOUR - CHILI MODEL (no jump / level-matched / diagonal / honest fire)\n");
    struct Track { const char* name; const char* path; int startSec; };
    const Track tracks[2] = {
        { "PullUpPopOut", "/home/hatch/workspace/mastering/Pull_Up_Pop_Out_MASTER.wav", 30 },
        { "MadeForThis",  "/home/hatch/workspace/user/files/made_for_this.by_dgutta912_-_MAIN__1__2026-09-13_12_00_6_tphj.wav", 20 } };

    for (auto& tr : tracks)
    {
        juce::AudioBuffer<float> track; double sr=0;
        if (! loadWav (tr.path, track, sr)) { check (false, juce::String (tr.name)+" failed to load"); continue; }
        auto prog = excerptOf (track, 48000*tr.startSec, 48000*10);
        const double inLufs = integratedLufs (prog, 48000.0);
        std::printf ("    %s in: %.2f LUFS, peak %.2f dB\n", tr.name, inLufs, (double) toDb (peakOf (prog)));

        // 1+2. No jump on insert (factory default) + level-matched drive.
        const float drives[] = { 0,3,6,9,12,18,24 };
        double prevDelta = -100.0;
        for (float d : drives)
        {
            auto p = makeProc();
            setParam (*p, "drive", d); setParam (*p, "ceiling", -1.0f); setParam (*p, "output", 0.0f);
            auto out = renderInto (*p, prog, 512);
            auto meas = excerptOf (out, 48000, 48000*9);
            const double delta = integratedLufs (meas, 48000.0) - inLufs;
            std::printf ("    %s drive %4.0f: loudness delta %+.2f LU, activity %.3f zone %d\n",
                         tr.name, (double) d, delta, (double) p->getClipActivity(), p->getFireZone());
            if (d == 6.0f)
                check (std::abs (delta) <= 0.5, juce::String (tr.name)+": NO JUMP at factory default (|delta|<=0.5 LU)");
            check (delta <= 3.0, juce::String (tr.name)+": drive "+juce::String(d,0)+" loudness leap bounded (+3 LU max)");
            check (delta >= -1.0, juce::String (tr.name)+": drive "+juce::String(d,0)+" does not fall away (-1 LU min)");
            if (prevDelta > -50.0)
                check (delta - prevDelta <= 1.6, juce::String (tr.name)+": no loudness leap between drive steps");
            prevDelta = delta;
            if (d == 6.0f)  check (p->getFireZone() == 1, juce::String (tr.name)+": factory default reads RIGHT");
            if (d == 12.0f) check (p->getFireZone() == 2, juce::String (tr.name)+": drive 12 reads TOO HOT");
            if (d == 24.0f) check (p->getFireZone() == 3, juce::String (tr.name)+": drive 24 reads TERRIBLE");
        }

        // Gutta's photo settings: knobs where the Chili's were.
        {
            auto p = makeProc();
            setParam (*p, "drive", 11.9f); setParam (*p, "ceiling", -5.9f); setParam (*p, "output", -4.9f);
            auto out = renderInto (*p, prog, 512);
            auto meas = excerptOf (out, 48000, 48000*9);
            const double delta = integratedLufs (meas, 48000.0) - inLufs;
            std::printf ("    %s PHOTO settings: loudness delta %+.2f LU, peak %.2f dB, activity %.3f zone %d\n",
                         tr.name, delta, (double) toDb (peakOf (meas)),
                         (double) p->getClipActivity(), p->getFireZone());
            check (p->getFireZone() != 3, juce::String (tr.name)+": photo settings NOT full-blaze");
            check (delta < 0.5, juce::String (tr.name)+": photo settings not louder than the mix he fed it");
        }
    }

    // 3. Gentle diagonal transfer (static curve, dB in -> dB out).
    for (auto& st : { std::array<float,3>{6,-1,0}, std::array<float,3>{11.9f,-5.9f,-4.9f} })
    {
        float outs[5]; const float ins[5] = { -20,-12,-6,-3,0 };
        for (int i=0;i<5;++i)
            outs[i] = toDb (std::abs (GuttaHeatClipProcessor::transferSampleDb (
                juce::Decibels::decibelsToGain (ins[i]), st[0], st[1], st[2])));
        std::printf ("    transfer D%.1f C%.1f O%+.1f: -20->%.2f -12->%.2f -6->%.2f -3->%.2f 0->%.2f\n",
                     (double) st[0], (double) st[1], (double) st[2],
                     (double) outs[0], (double) outs[1], (double) outs[2], (double) outs[3], (double) outs[4]);
        check (outs[1] - outs[0] >= 4.0f, "transfer diagonal: -20..-12 in still climbs (not brick)");
        check (outs[2] - outs[1] >= 1.0f, "transfer diagonal: -12..-6 in still climbs (not brick)");
        check (outs[4] <= st[1] + 0.05f, "transfer top under ceiling");
    }

    // 4. Fire vs measured distortion: sine THD at the zone boundaries.
    {
        juce::AudioBuffer<float> sine (2, 48000*2);
        for (int i=0;i<sine.getNumSamples();++i)
        { const float v=(float)(0.89*std::sin(2*juce::MathConstants<double>::pi*220.0*i/48000.0));
          sine.setSample(0,i,v); sine.setSample(1,i,v); }
        for (float d : { 0.0f, 6.0f, 12.0f, 18.0f, 24.0f })
        {
            auto p = makeProc();
            setParam (*p, "drive", d); setParam (*p, "ceiling", -1.0f); setParam (*p, "output", 0.0f);
            auto out = renderInto (*p, sine, 512);
            auto meas = excerptOf (out, 48000, 48000);
            std::printf ("    sine -1dBFS drive %4.0f: THD %.2f%%, activity %.3f zone %d\n",
                         (double) d, thdPercent (meas, 48000.0, 220.0),
                         (double) p->getClipActivity(), p->getFireZone());
        }
        // Zone truth gates on the sine (constant hot signal = worst case):
        auto zoneAt = [&] (float d, float c, float o) {
            auto p = makeProc(); setParam (*p,"drive",d); setParam (*p,"ceiling",c); setParam (*p,"output",o);
            renderInto (*p, sine, 512); return p->getFireZone(); };
        check (zoneAt (0.0f,-1.0f,0.0f) == 1, "fire truth: sine drive 0 RIGHT");
        check (zoneAt (24.0f,-1.0f,0.0f) == 3, "fire truth: sine drive 24 TERRIBLE");
        // Photo settings on a constant -1 dBFS sine ARE heavily
        // distorted (ceiling -5.9 under a full-scale tone) - the
        // not-full-blaze gate is on programme, proven above. Here
        // the honest gate is only that it reads hot, not cool.
        check (zoneAt (11.9f,-5.9f,-4.9f) >= 2, "fire truth: photo settings on hot sine read hot");
    }
}


// [16] GUTTA'S 22:20 HEAD-TO-HEAD PHOTO SETTINGS (2026-12-10):
// DRIVE 0.0 / CEILING -4.1 / OUTPUT -2.0, KNEE read 12% and preset
// buttons + a ghost knob were on his face. Current build: KNEE
// floor is 30% (12% is impossible), panel blank, one knob per
// control. This section renders HIS exact settings and proves the
// transfer reads diagonal, not squashed, at them.
static void testGuttaPhotoSettings()
{
    std::printf ("[16] GUTTA PHOTO SETTINGS 0/-4.1/-2 (diagonal + render)\n");
    const juce::String dir = "/home/hatch/workspace/heat-clip-plugin/test-results/";
    auto p = makeProc();
    setParam (*p, "drive", 0.0f); setParam (*p, "ceiling", -4.1f); setParam (*p, "output", -2.0f);
    auto img = renderEditor (*p, GuttaHeatClipEditor::faceW, GuttaHeatClipEditor::faceH);
    savePng (img, dir + "editor-gutta-photo-settings.png");
    savePng (img.getClippedImage (juce::Rectangle<int> (590, 194, 393, 360)), dir + "crop-scope-gutta-photo.png");
    savePng (img.getClippedImage (juce::Rectangle<int> (180, 440, 640, 280)), dir + "crop-knobs-gutta-photo.png");

    check (GuttaHeatClipEditor::kneePercent (0.0f) == 30,
           "KNEE floor is 30% at DRIVE 0 (photo's 12% = stale build)");
    check (GuttaHeatClipEditor::kneePercent (24.0f) == 75, "KNEE ceiling 75% at DRIVE 24");

    // Transfer at his settings: diagonal through the working range.
    auto outDb = [] (float inDb) {
        const float x = juce::Decibels::decibelsToGain (inDb);
        const float y = GuttaHeatClipProcessor::transferSampleDb (x, 0.0f, -4.1f, -2.0f);
        return juce::Decibels::gainToDecibels (juce::jmax (y, 1.0e-6f));
    };
    const float ins[5] = { -20.0f, -12.0f, -6.0f, -3.0f, 0.0f };
    float outs[5];
    for (int i = 0; i < 5; ++i) { outs[i] = outDb (ins[i]);
        std::printf ("    photo transfer %5.1f -> %6.2f dB\n", (double) ins[i], (double) outs[i]); }
    bool mono = true;
    for (int i = 1; i < 5; ++i) mono = mono && outs[i] > outs[i-1];
    check (mono, "photo-settings transfer strictly rising (not a flat wall)");
    const float slopeLow = (outs[2] - outs[0]) / 14.0f;   // -20..-6
    std::printf ("    photo transfer slope -20..-6: %.2f dB/dB\n", (double) slopeLow);
    check (slopeLow > 0.65f, "photo-settings curve diagonal in working range (slope > 0.65)");
    check (outs[4] <= -4.1f - 2.0f + 0.5f, "photo-settings top respects ceiling+output");
}


//==============================================================================
// [17] PEPPER BLUEPRINT (2026-12-10, Gutta pasted the Chili Clipper
// page: "I just gave you a blueprint. Your way hasn't worked.").
// Three knobs INPUT GAIN / THRESHOLD / POST, real-time graph,
// transient shave 1.5-2 dB before a limiter, opens level-matched.
static void genDrumProgramme (juce::AudioBuffer<float>& buf, double sr, double seconds)
{
    const int n = (int) (sr * seconds);
    buf.setSize (2, n); buf.clear();
    juce::Random rng (777);
    const double beat = 60.0 / 120.0; // 120 BPM
    auto addKick = [&] (double t0, double amp) {
        const int s0 = (int) (t0 * sr);
        double phase = 0.0;
        for (int i = 0; i < (int) (0.35 * sr) && s0 + i < n; ++i)
        {
            const double t = i / sr;
            const double f = 45.0 + 95.0 * std::exp (-t * 55.0);
            phase += juce::MathConstants<double>::twoPi * f / sr;
            const double v = amp * std::sin (phase) * std::exp (-t * 11.0);
            buf.addSample (0, s0 + i, (float) v);
            buf.addSample (1, s0 + i, (float) v);
        }
    };
    auto add808 = [&] (double t0, double amp) {
        const int s0 = (int) (t0 * sr);
        for (int i = 0; i < (int) (0.9 * sr) && s0 + i < n; ++i)
        {
            const double t = i / sr;
            const double v = amp * std::sin (juce::MathConstants<double>::twoPi * 55.0 * t)
                             * std::exp (-t * 3.2);
            buf.addSample (0, s0 + i, (float) v);
            buf.addSample (1, s0 + i, (float) v);
        }
    };
    auto addSnare = [&] (double t0, double amp) {
        const int s0 = (int) (t0 * sr);
        double lp = 0.0;
        for (int i = 0; i < (int) (0.22 * sr) && s0 + i < n; ++i)
        {
            const double t = i / sr;
            const double noise = rng.nextDouble() * 2.0 - 1.0;
            lp += 0.35 * (noise - lp);
            const double v = amp * (0.75 * (noise - lp) + 0.45 * std::sin (juce::MathConstants<double>::twoPi * 190.0 * t))
                             * std::exp (-t * 26.0);
            buf.addSample (0, s0 + i, (float) v);
            buf.addSample (1, s0 + i, (float) (v * 0.96));
        }
    };
    for (double bar = 0.0; bar + 4 * beat < seconds; bar += 4 * beat)
    {
        addKick (bar, 0.92); add808 (bar, 0.55);
        addSnare (bar + beat, 0.80);
        addKick (bar + 2 * beat, 0.92); add808 (bar + 2 * beat, 0.50);
        addSnare (bar + 3 * beat, 0.80);
        addKick (bar + 3.5 * beat, 0.70);
    }
    const float pk = peakOf (buf);
    buf.applyGain (juce::Decibels::decibelsToGain (-0.3f) / pk); // peaks -0.3 dBFS
}

static double rmsDb (const juce::AudioBuffer<float>& b)
{
    double s2 = 0.0; long cnt = 0;
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int i = 0; i < b.getNumSamples(); ++i)
        { const double v = b.getSample (ch, i); s2 += v * v; ++cnt; }
    return 10.0 * std::log10 (juce::jmax (s2 / (double) cnt, 1.0e-12));
}

static void testPepperBlueprint()
{
    std::printf ("[17] PEPPER BLUEPRINT (3 knobs, graph, drum shave)\n");
    const juce::String dir = "/home/hatch/workspace/heat-clip-plugin/test-results/";

    // Parameter names are the pepper's; IDs unchanged for sessions.
    {
        auto p = makeProc();
        check (p->apvts.getParameter ("drive")->getName (64) == "INPUT GAIN", "knob 1 named INPUT GAIN");
        check (p->apvts.getParameter ("ceiling")->getName (64) == "THRESHOLD", "knob 2 named THRESHOLD");
        check (p->apvts.getParameter ("output")->getName (64) == "POST", "knob 3 named POST");
        // Auto-size: default editor fits 1280x800 with chrome/dock.
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        std::printf ("    default editor size %dx%d\n", ed->getWidth(), ed->getHeight());
        check (ed->getWidth() <= 900 && ed->getHeight() <= 640,
               "auto-size on open: whole face fits 1280x800");
    }

    // Drum-bus transient shave (the page's pro tip): find the
    // INPUT GAIN that shaves 1.5-2 dB of peak at THRESHOLD -1,
    // POST 0; loudness must stay, true peak under threshold.
    juce::AudioBuffer<float> drums;
    genDrumProgramme (drums, 48000.0, 8.0);
    const float inPeakDb = toDb (peakOf (drums));
    const double inRms = rmsDb (drums);
    std::printf ("    drums in: peak %.2f dBFS rms %.2f dB crest %.2f dB\n",
                 (double) inPeakDb, inRms, (double) inPeakDb - inRms);
    float bestDrive = -1.0f, bestShave = 0.0f; double bestRmsDelta = 0.0;
    float bestTp = 0.0f;
    for (float d = 0.0f; d <= 18.01f; d += 1.5f)
    {
        auto p = makeProc();
        setParam (*p, "drive", d); setParam (*p, "ceiling", -1.0f); setParam (*p, "output", 0.0f);
        auto out = renderInto (*p, drums, 512);
        const float shave = inPeakDb - toDb (peakOf (out));
        const double rd = rmsDb (out) - inRms;
        std::printf ("    INPUT GAIN %4.1f: peak shave %5.2f dB, rms delta %+5.2f dB\n",
                     (double) d, (double) shave, rd);
        if (bestDrive < 0.0f || std::abs (shave - 1.75f) < std::abs (bestShave - 1.75f))
        { bestDrive = d; bestShave = shave; bestRmsDelta = rd; bestTp = toDb (truePeakOf (out)); }
    }
    std::printf ("    shave point: INPUT GAIN %.1f shaves %.2f dB, rms %+.2f dB, TP %.2f\n",
                 (double) bestDrive, (double) bestShave, bestRmsDelta, (double) bestTp);
    check (bestShave >= 1.3f && bestShave <= 2.3f, "drum shave lands 1.5-2 dB class");
    check (std::abs (bestRmsDelta) <= 0.8, "shave preserves loudness (rms within 0.8 dB)");
    check (bestTp <= -0.9f, "shave true peak under THRESHOLD -1");

    // Opens level-matched on drums too (factory 6/-1/0).
    {
        auto p = makeProc();
        auto out = renderInto (*p, drums, 512);
        const double rd = rmsDb (out) - inRms;
        std::printf ("    factory open on drums: rms delta %+.2f dB, peak %.2f dBFS\n",
                     rd, (double) toDb (peakOf (out)));
        check (std::abs (rd) <= 0.6, "opens level-matched on drum programme (no jump)");
    }

    // Live graph levels publish + fire off in bypass.
    {
        auto p = makeProc();
        setParam (*p, "drive", 24.0f);
        juce::AudioBuffer<float> loud (2, 512); juce::MidiBuffer m2;
        for (int ch = 0; ch < 2; ++ch) loud.copyFrom (ch, 0, drums, ch, 1000, 512);
        p->processBlock (loud, m2);
        check (p->getInLevel() > 0.01f && p->getOutLevel() > 0.01f,
               "live graph in/out levels publish");
        setParam (*p, "bypass", 1.0f);
        juce::AudioBuffer<float> block (2, 512); juce::MidiBuffer midi;
        for (int ch = 0; ch < 2; ++ch) block.copyFrom (ch, 0, drums, ch, 0, 512);
        p->processBlock (block, midi);
        check (p->getFireZone() == 0 && p->getMascotState() == 0
               && p->getClipActivity() == 0.0f, "fire OFF the instant bypass engages");
    }

    // Renders: default size + native, blueprint face.
    {
        auto p = makeProc();
        auto img = renderEditor (*p, 820, 601);
        savePng (img, dir + "editor-blueprint-820x601.png");
        auto imgN = renderEditor (*p, GuttaHeatClipEditor::faceW, GuttaHeatClipEditor::faceH);
        savePng (imgN, dir + "editor-blueprint-983x720.png");
        savePng (imgN.getClippedImage (juce::Rectangle<int> (180, 440, 640, 280)),
                 dir + "crop-knobs-blueprint.png");
        savePng (imgN.getClippedImage (juce::Rectangle<int> (590, 194, 393, 360)),
                 dir + "crop-scope-blueprint.png");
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
        testNumbersAudit();
        testBehaviour();
        testGuttaPhotoSettings();
        testPepperBlueprint();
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
        testNoPresets();
        testAntiSmudge();
        testNumbersAudit();
        testBehaviour();
        testGuttaPhotoSettings();
        testPepperBlueprint();
    }

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
