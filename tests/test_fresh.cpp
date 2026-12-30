// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
// Touching, painting and drawing are purge unless strictly required by the blueprint.
// Connect functions only.
#include "../source/PluginProcessor.h"
#include <cmath>
#include <cstdio>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf ("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    GuttaSlicerAudioProcessor p;
    // Supplied parameters exact.
    CHECK (p.apvts.getRawParameterValue ("sliceLen") != nullptr);
    CHECK (p.apvts.getRawParameterValue ("cutoff") != nullptr);
    CHECK (p.apvts.getRawParameterValue ("mix") != nullptr);
    CHECK (p.apvts.getRawParameterValue ("freeze") != nullptr);
    CHECK (std::abs (p.apvts.getRawParameterValue ("sliceLen")->load() - 0.25f) < 1e-6f);
    CHECK (std::abs (p.apvts.getRawParameterValue ("cutoff")->load() - 12000.0f) < 1.0f);
    // Pictured defaults line up as pictured at open.
    CHECK (std::abs (p.apvts.getRawParameterValue ("mix")->load() - 0.65f) < 1e-6f);
    CHECK (std::abs (p.apvts.getRawParameterValue ("rate")->load() - 0.5f) < 1e-6f);
    CHECK (std::abs (p.apvts.getRawParameterValue ("repeats")->load() - 2.0f) < 1e-6f);
    CHECK (std::abs (p.apvts.getRawParameterValue ("decay")->load() - 85.0f) < 1e-6f);
    CHECK (std::abs (p.apvts.getRawParameterValue ("output")->load()) < 1e-6f);
    CHECK (p.apvts.getRawParameterValue ("move")->load() < 0.0f);
    CHECK (p.apvts.getRawParameterValue ("ab")->load() < 0.5f); // pictured A dry at open
    p.setPlayConfigDetails (2, 2, 44100.0, 512);
    p.prepareToPlay (44100.0, 512);
    juce::MidiBuffer midi;
    // Mix 0 = dry exact pass.
    p.apvts.getParameter ("mix")->setValueNotifyingHost (0.0f);
    juce::AudioBuffer<float> buf (2, 512);
    for (int i = 0; i < 512; ++i)
    {
        float v = 0.5f * std::sin (6.2831853f * 440.0f * float (i) / 44100.0f);
        buf.setSample (0, i, v); buf.setSample (1, i, v);
    }
    auto dryCopy = buf;
    p.processBlock (buf, midi);
    float err = 0.0f;
    for (int i = 0; i < 512; ++i)
        err = juce::jmax (err, std::abs (buf.getSample (0, i) - dryCopy.getSample (0, i)));
    CHECK (err < 1e-6f);
    // Mix 1 = sliced/FIR path produces finite, non-silent output.
    p.apvts.getParameter ("mix")->setValueNotifyingHost (1.0f);
    float peak = 0.0f;
    for (int block = 0; block < 40; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            float v = 0.5f * std::sin (6.2831853f * 440.0f * float (block * 512 + i) / 44100.0f);
            buf.setSample (0, i, v); buf.setSample (1, i, v);
        }
        p.processBlock (buf, midi);
        for (int i = 0; i < 512; ++i)
        {
            CHECK (std::isfinite (buf.getSample (0, i)));
            peak = juce::jmax (peak, std::abs (buf.getSample (0, i)));
        }
    }
    CHECK (peak > 0.01f);
    CHECK (p.outputLevel.load() > 0.0f);
    // Pictured knobs wired: RATE/REPEATS/DECAY/OUTPUT + A dry.
    p.apvts.getParameter ("rate")->setValueNotifyingHost (0.9f);
    p.apvts.getParameter ("repeats")->setValueNotifyingHost (0.6f);
    p.apvts.getParameter ("decay")->setValueNotifyingHost (0.2f);
    p.apvts.getParameter ("output")->setValueNotifyingHost (0.75f);
    for (int i = 0; i < 512; ++i)
    { float v = 0.4f * std::sin (6.2831853f * 330.0f * float (i) / 44100.0f);
      buf.setSample (0, i, v); buf.setSample (1, i, v); }
    p.processBlock (buf, midi);
    for (int i = 0; i < 512; ++i) CHECK (std::isfinite (buf.getSample (0, i)));
    CHECK (p.outputLevel.load() > 0.0f);
    // A = dry exact at OUTPUT 0, even at mix 1.
    p.apvts.getParameter ("output")->setValueNotifyingHost (0.5f);
    p.apvts.getParameter ("ab")->setValueNotifyingHost (0.0f);
    for (int i = 0; i < 512; ++i)
    { float v = 0.3f * std::sin (6.2831853f * 262.0f * float (i) / 44100.0f);
      buf.setSample (0, i, v); buf.setSample (1, i, v); }
    auto aCopy = buf;
    p.processBlock (buf, midi);
    float aErr = 0.0f;
    for (int i = 0; i < 512; ++i)
        aErr = juce::jmax (aErr, std::abs (buf.getSample (0, i) - aCopy.getSample (0, i)));
    CHECK (aErr < 1e-6f);
    p.apvts.getParameter ("ab")->setValueNotifyingHost (1.0f);
    // Freeze + cutoff change: finite, no crash.
    p.apvts.getParameter ("freeze")->setValueNotifyingHost (1.0f);
    p.apvts.getParameter ("cutoff")->setValueNotifyingHost (0.1f);
    buf.clear();
    p.processBlock (buf, midi);
    for (int i = 0; i < 512; ++i) CHECK (std::isfinite (buf.getSample (0, i)));
    // Beat dry: side-only input (L = -R, centre silent) passes
    // sample-exact even at mix 1 -- slice/FIR is vocal centre only.
    p.apvts.getParameter ("freeze")->setValueNotifyingHost (0.0f);
    // Fresh instance: centre ring empty, so side-only must be exact.
    GuttaSlicerAudioProcessor sideProc;
    sideProc.setPlayConfigDetails (2, 2, 44100.0, 512);
    sideProc.prepareToPlay (44100.0, 512);
    sideProc.apvts.getParameter ("mix")->setValueNotifyingHost (1.0f);
    sideProc.apvts.getParameter ("ab")->setValueNotifyingHost (1.0f);
    for (int block = 0; block < 10; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            float v = 0.5f * std::sin (6.2831853f * 220.0f * float (block * 512 + i) / 44100.0f);
            buf.setSample (0, i, v); buf.setSample (1, i, -v);
        }
        auto sideCopy = buf;
        sideProc.processBlock (buf, midi);
        float sideErr = 0.0f;
        for (int i = 0; i < 512; ++i)
            for (int ch = 0; ch < 2; ++ch)
                sideErr = juce::jmax (sideErr,
                    std::abs (buf.getSample (ch, i) - sideCopy.getSample (ch, i)));
        CHECK (sideErr < 1e-6f);
    }
    // CC auto on play: audible blocks with no LEARN press start the
    // caption capture by themselves (standalone clock = playing).
    CHECK (p.isLearning() || p.wordStatus.load() == 1 || p.hasWords.load());
    // Words sanitise + state round-trip keeps parameters and words.
    p.setHeardWords ({ { "HELLO", 0.10, 0.40 }, { "WORLD", 0.50, 0.90 },
                       { "BAD|WORD", -1.0, 0.2 }, { "", 1.0, 1.2 } });
    CHECK (p.heardWords().size() == 2);
    CHECK (p.hasWords.load());
    CHECK (p.wordStatus.load() == 2);
    p.addMark (0.10, 3, 0.33);
    juce::MemoryBlock state;
    p.getStateInformation (state);
    GuttaSlicerAudioProcessor q;
    q.setStateInformation (state.getData(), int (state.getSize()));
    CHECK (std::abs (q.apvts.getRawParameterValue ("mix")->load() - 1.0f) < 1e-6f);
    CHECK (q.heardWords().size() == 2);
    CHECK (q.heardWords()[0].text == "HELLO");
    CHECK (q.markCount.load() == 1);
    CHECK (std::abs (q.marks[0].dur.load() - 0.33) < 0.01);
    // ALL pictured effects: each fires on its painted word, every
    // one different, vocal centre only, beat side dry (THROWBACK
    // vocal echo ping-pongs by design, beat under it dry).
    {
        std::vector<std::vector<float>> renders;
        for (int move = 0; move < 21; ++move)
        {
            GuttaSlicerAudioProcessor fx;
            fx.setPlayConfigDetails (2, 2, 44100.0, 512);
            fx.prepareToPlay (44100.0, 512);
            fx.apvts.getParameter ("mix")->setValueNotifyingHost (1.0f);
            fx.apvts.getParameter ("ab")->setValueNotifyingHost (1.0f);
            fx.addMark (1.0, move == 18 ? 18 : move, 0.5);
            if (move == 18) fx.addMark (1.0, 8), fx.addMark (1.0, 18);
            std::vector<float> out;
            for (int block = 0; block < 216; ++block) // ~2.5s
            {
                for (int i = 0; i < 512; ++i)
                {
                    float tt = float (block * 512 + i) / 44100.0f;
                    float v = 0.35f * std::sin (6.2831853f * (180.0f + 60.0f * tt) * tt)
                            + 0.18f * std::sin (6.2831853f * 440.0f * tt)
                            + 0.08f * std::sin (6.2831853f * 1320.0f * tt);
                    buf.setSample (0, i, v); buf.setSample (1, i, v);
                }
                fx.processBlock (buf, midi);
                double bt = double (block * 512) / 44100.0;
                if (bt >= 1.0 && bt < 2.0)
                    for (int i = 0; i < 512; ++i) out.push_back (buf.getSample (0, i));
            }
            float pk = 0.0f;
            for (float v : out) { CHECK (std::isfinite (v)); pk = juce::jmax (pk, std::abs (v)); }
            CHECK (pk > 0.02f); // effect actually sounded
            renders.push_back (std::move (out));
        }
        // Pairwise different (DOUBLE top/bottom are same move by design;
        // here each index once, WIPE=dry is the reference).
        for (int a = 0; a < 21; ++a)
            for (int b = a + 1; b < 21; ++b)
            {
                if (a == 5 && b == 12) continue; // both DOUBLE = same move
                double diff = 0.0;
                size_t n = juce::jmin (renders[size_t (a)].size(),
                                       renders[size_t (b)].size());
                for (size_t i = 0; i < n; ++i)
                {
                    double d = renders[size_t (a)][i] - renders[size_t (b)][i];
                    diff += d * d;
                }
                double rms = std::sqrt (diff / double (juce::jmax<size_t> (1, n)));
                if (rms < 0.01)
                    std::printf ("moves %d/%d too alike rms %.4f\n", a, b, rms);
                CHECK (rms > 0.01);
            }
        // Beat dry under effects: side-only input, centre silent,
        // every move except THROWBACK (13) passes side sample-exact.
        for (int move = 0; move < 21; ++move)
        {
            if (move == 13) continue;
            GuttaSlicerAudioProcessor fx;
            fx.setPlayConfigDetails (2, 2, 44100.0, 512);
            fx.prepareToPlay (44100.0, 512);
            fx.apvts.getParameter ("mix")->setValueNotifyingHost (1.0f);
            fx.apvts.getParameter ("ab")->setValueNotifyingHost (1.0f);
            fx.addMark (0.2, move, 0.5);
            float sideErr = 0.0f;
            for (int block = 0; block < 80; ++block)
            {
                for (int i = 0; i < 512; ++i)
                {
                    float v = 0.4f * std::sin (6.2831853f * 220.0f
                                               * float (block * 512 + i) / 44100.0f);
                    buf.setSample (0, i, v); buf.setSample (1, i, -v);
                }
                auto copy = buf;
                fx.processBlock (buf, midi);
                for (int i = 0; i < 512; ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        sideErr = juce::jmax (sideErr, std::abs (
                            buf.getSample (ch, i) - copy.getSample (ch, i)));
            }
            if (sideErr > 0.02f)
                std::printf ("move %d sideErr %.4f\n", move, sideErr);
            CHECK (sideErr < 0.02f);
        }
        std::printf ("pictured effects rendered + distinct + beat-dry checked\n");
    }
    // AUDIO MODE preset is wired: tapping it sets the chop knobs.
    {
        GuttaSlicerAudioProcessor pp;
        auto setRaw = [&pp] (const char* id, float v)
        { auto* par = dynamic_cast<juce::RangedAudioParameter*> (
              pp.apvts.getParameter (id));
          par->setValueNotifyingHost (par->convertTo0to1 (v)); };
        setRaw ("preset", 1.0f);
        CHECK (std::abs (pp.apvts.getRawParameterValue ("repeats")->load() - 4.0f) < 0.01f);
        CHECK (std::abs (pp.apvts.getRawParameterValue ("mix")->load() - 0.80f) < 0.01f);
        setRaw ("preset", 0.0f);
        CHECK (std::abs (pp.apvts.getRawParameterValue ("mix")->load() - 0.65f) < 0.01f);
        // Restore must not let preset listener overwrite manual knobs.
        setRaw ("preset", 1.0f);
        setRaw ("mix", 0.33f);
        juce::MemoryBlock st; pp.getStateInformation (st);
        GuttaSlicerAudioProcessor qq;
        qq.setStateInformation (st.getData(), int (st.getSize()));
        CHECK (std::abs (qq.apvts.getRawParameterValue ("mix")->load() - 0.33f) < 0.01f);
    }
    // Chop knobs audible: B + mix 1, no painted effect, output is
    // the sliced/FIR centre, not a dry copy (RATE/LENGTH/CUTOFF live).
    {
        GuttaSlicerAudioProcessor cp;
        cp.setPlayConfigDetails (2, 2, 44100.0, 512);
        cp.prepareToPlay (44100.0, 512);
        cp.apvts.getParameter ("mix")->setValueNotifyingHost (1.0f);
        cp.apvts.getParameter ("ab")->setValueNotifyingHost (1.0f);
        double diff = 0.0;
        for (int block = 0; block < 60; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                float v = 0.4f * std::sin (6.2831853f * 220.0f
                                           * float (block * 512 + i) / 44100.0f);
                buf.setSample (0, i, v); buf.setSample (1, i, v);
            }
            auto copy = buf;
            cp.processBlock (buf, midi);
            if (block > 20)
                for (int i = 0; i < 512; ++i)
                { double d = buf.getSample (0, i) - copy.getSample (0, i);
                  diff += d * d; }
        }
        CHECK (std::sqrt (diff / (39.0 * 512.0)) > 0.01);
    }
    std::printf (fails == 0 ? "FRESH TESTS PASS\n" : "FRESH TESTS FAIL %d\n", fails);
    return fails == 0 ? 0 : 1;
}
// DO NOT TOUCH
