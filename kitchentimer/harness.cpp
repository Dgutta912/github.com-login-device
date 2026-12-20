// GUTTA KITCHEN TIMER v1.0.7 live-face bench (bench only, LUNA is
// the gate). Every pictured control: click / drag / wheel /
// double-tap at native 1280x800 art coordinates, pressed light,
// repaint-on-change, no-showing-gate paint, before/after renders
// (timer-live-before.png / timer-live-after.png in the cwd).
// Build: cmake -DTIMER_HARNESS=ON (option in CMakeLists.txt).
#include "Source/PluginProcessor.h"
#include "Source/PluginEditor.h"
#include <cmath>
#include <cstdio>
static int passed = 0, failed = 0;
static void check (bool ok, const char* name)
{ std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", name);
  if (ok) ++passed; else ++failed; }
static void pump (int ms)
{ juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
static juce::MouseEvent ev (juce::Component* c, juce::Point<int> p,
                            int clicks = 1, bool shift = false)
{ return { juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(),
           shift ? juce::ModifierKeys (juce::ModifierKeys::shiftModifier)
                 : juce::ModifierKeys(),
           0.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c,
           juce::Time::getCurrentTime(), p.toFloat(),
           juce::Time::getCurrentTime(), clicks, false }; }
static void click (GuttaKitchenTimerEditor& ed, juce::Point<int> p)
{ ed.mouseDown (ev (&ed, p)); ed.mouseUp (ev (&ed, p)); }
static void wheel (GuttaKitchenTimerEditor& ed, juce::Point<int> p, float dy)
{ juce::MouseWheelDetails w; w.deltaY = dy; ed.mouseWheelMove (ev (&ed, p), w); }
static float raw (GuttaKitchenTimerProcessor& p, const char* id)
{ return p.apvts.getRawParameterValue (id)->load(); }
static void savePng (juce::Image& img, const char* name)
{ auto out = juce::File::getCurrentWorkingDirectory().getChildFile (name);
  out.deleteFile(); juce::FileOutputStream os (out);
  juce::PNGImageFormat png; png.writeImageToStream (img, os);
  std::printf ("INFO  render %s\n", out.getFullPathName().toRawUTF8()); }
static long countPx (juce::Image& img, juce::Rectangle<int> r, int mode)
{ long n = 0;
  for (int y = r.getY(); y < r.getBottom(); ++y)
    for (int x = r.getX(); x < r.getRight(); ++x)
    { auto c = img.getPixelAt (x, y);
      bool hit = mode == 0 ? (c.getRed() > 150 && c.getGreen() < 90 && c.getBlue() < 110)
               : mode == 1 ? (c.getGreen() > 140 && c.getRed() < 110)
                           : (c.getRed() > 200 && c.getGreen() > 170 && c.getBlue() < 90);
      if (hit) ++n; }
  return n; }

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    GuttaKitchenTimerProcessor proc;
    proc.prepareToPlay (44100.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> edp (proc.createEditor());
    auto& ed = dynamic_cast<GuttaKitchenTimerEditor&> (*edp);
    ed.setSize (1280, 800); // native art size: design px == editor px

    // AU truth: editor exists, isShowing() false headless, yet the
    // timer runs and paint is live (no wasShowing gate).
    check (! ed.isShowing(), "bench: editor not showing (AU-like)");
    check (ed.timerRunningForTest(), "live: timer starts in constructor, no showing gate");
    auto before = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f);
    savePng (before, "timer-live-before.png");
    check (countPx (before, { 0, 0, 1280, 800 }, 0) > 5000,
           "live: paint draws face+overlays while not showing");
    check (raw (proc, "space") == 0 && raw (proc, "ab") == 0,
           "fresh: zero/A pictured defaults");

    // Repaint-on-change: still face = no repaint requests.
    pump (350);
    const long long still0 = ed.repaintReqCountForTest();
    pump (400);
    check (ed.repaintReqCountForTest() == still0,
           "cpu: still face requests zero repaints (repaint-on-change)");

    // Every slider: drag (relative, +85px = +0.5 norm), wheel,
    // double-tap holds the value.
    const juce::Point<int> sliderC[5] = { {157,630},{403,630},{644,630},
                                          {889,630},{1122,630} };
    const char* ids[5] = { "space", "time", "echo", "wet", "output" };
    for (int i = 0; i < 5; ++i)
    {
        proc.applyPreset (0);
        ed.mouseDown (ev (&ed, sliderC[i]));
        check (ed.pressedForTest() == 20 + i, "pressed: slider lights under finger");
        ed.mouseDrag (ev (&ed, sliderC[i] + juce::Point<int> (85, 0)));
        ed.mouseUp (ev (&ed, sliderC[i] + juce::Point<int> (85, 0)));
        check (ed.pressedForTest() == -1, "pressed: clears on release");
        const float expect = i == 0 ? 50 : i == 1 ? 2 : i == 2 ? 35
                           : i == 3 ? 30 : 6.0f; // output 0dB norm .667 + .5 clamps +6
        char buf[96];
        std::snprintf (buf, sizeof buf, "drag slider %s -> %.1f (got %.1f)",
                       ids[i], expect, raw (proc, ids[i]));
        check (std::abs (raw (proc, ids[i]) - expect) < 1.01f, buf);
        const float held = raw (proc, ids[i]);
        ed.mouseDown (ev (&ed, sliderC[i], 2));
        ed.mouseDoubleClick (ev (&ed, sliderC[i], 2));
        ed.mouseUp (ev (&ed, sliderC[i], 2));
        std::snprintf (buf, sizeof buf, "double-tap slider %s holds value", ids[i]);
        check (std::abs (raw (proc, ids[i]) - held) < 0.001f, buf);
        wheel (ed, sliderC[i], i == 4 ? -1.0f : 1.0f); // output at +6 clamp: wheel down
        const float wd = i == 1 ? 1.0f : i == 4 ? -0.5f : 2.0f;
        std::snprintf (buf, sizeof buf, "wheel slider %s +%g", ids[i], wd);
        check (std::abs (raw (proc, ids[i]) - (held + wd)) < 0.11f, buf);
        wheel (ed, sliderC[i], i == 4 ? 1.0f : -1.0f);
        check (std::abs (raw (proc, ids[i]) - held) < 0.11f, "wheel back");
    }
    // Pictured panels drag SPACE / TIME / ECHO (vertical, up=more).
    const juce::Point<int> panelC[3] = { {207,325},{550,325},{860,325} };
    for (int i = 0; i < 3; ++i)
    {
        proc.applyPreset (0);
        ed.mouseDown (ev (&ed, panelC[i]));
        ed.mouseDrag (ev (&ed, panelC[i] + juce::Point<int> (0, -90)));
        ed.mouseUp (ev (&ed, panelC[i] + juce::Point<int> (0, -90)));
        char buf[96];
        std::snprintf (buf, sizeof buf, "drag panel %d moves %s (got %.1f)",
                       i, ids[i], raw (proc, ids[i]));
        check (raw (proc, ids[i]) > 0.0f, buf);
        wheel (ed, panelC[i], 1.0f);
        std::snprintf (buf, sizeof buf, "wheel panel %d moves %s", i, ids[i]);
        check (raw (proc, ids[i]) > (i == 1 ? 2.0f : 30.0f), buf);
    }
    // Solo names toggle on/off (and flip to B, processor law).
    for (int i = 0; i < 5; ++i)
    {
        const int cx[5] = { 157, 403, 644, 889, 1122 };
        click (ed, { cx[i], 540 });
        char buf[96];
        std::snprintf (buf, sizeof buf, "tap name %s = SOLO on", ids[i]);
        check (proc.soloMode() == i + 1 && raw (proc, "ab") > 0.5f, buf);
        click (ed, { cx[i], 540 });
        std::snprintf (buf, sizeof buf, "tap name %s again = SOLO off", ids[i]);
        check (proc.soloMode() == 0, buf);
    }
    // Preset click + wheel, A/B, LEARN.
    proc.applyPreset (0);
    click (ed, { 200, 116 });
    check ((int) raw (proc, "preset") == 1, "click preset box cycles AUTO->VOCAL");
    wheel (ed, { 200, 116 }, 1.0f);
    check ((int) raw (proc, "preset") == 2, "wheel preset box cycles forward");
    wheel (ed, { 200, 116 }, -1.0f);
    check ((int) raw (proc, "preset") == 1, "wheel preset box cycles back");
    click (ed, { 549, 114 });
    check (raw (proc, "ab") > 0.5f, "click B = timed side");
    click (ed, { 494, 114 });
    check (raw (proc, "ab") < 0.5f, "click A = dry side");
    click (ed, { 1122, 112 });
    check (proc.learnState.load()
               == (int) GuttaKitchenTimerProcessor::LearnState::Learning,
           "click LEARN starts LEARN");
    // OPEN lesson: toggle + tap box walks all 7 WHY steps + wraps.
    click (ed, { 1169, 716 });
    check (ed.lessonOpenForTest() && ed.lessonStepForTest() == 0,
           "click OPEN opens producer lesson");
    for (int step = 1; step <= 7; ++step)
    {
        click (ed, { 400, 730 });
        char buf[64];
        std::snprintf (buf, sizeof buf, "tap lesson box -> step %d", step % 7);
        check (ed.lessonStepForTest() == step % 7, buf);
    }
    click (ed, { 1169, 716 });
    check (! ed.lessonOpenForTest(), "click CLOSE closes lesson");

    // Showcase render: live numbers/thumbs/meters/solo/lesson differ
    // from the frozen picture in the pictured spots.
    proc.applyPreset (0);
    auto set = [&] (const char* id, float v)
    { auto* par = proc.apvts.getParameter (id);
      par->setValueNotifyingHost (par->convertTo0to1 (v)); };
    set ("space", 55); set ("time", 2); set ("echo", 35);
    set ("wet", 25); set ("output", 2.0f); set ("ab", 1);
    proc.setSolo (3);
    proc.inLevelDb = -6.0f; proc.outLevelDb = -3.0f;
    proc.learnState = (int) GuttaKitchenTimerProcessor::LearnState::Learned;
    proc.bpm = 114.0f; proc.detectedSource = 2;
    click (ed, { 1169, 716 }); click (ed, { 400, 730 }); click (ed, { 400, 730 });
    pump (150);
    auto after = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f);
    savePng (after, "timer-live-after.png");
    check (countPx (after, { 1041, 214, 48, 242 }, 1) > 200,
           "meters: IN column lights green at -6dB");
    check (countPx (after, { 1135, 214, 48, 242 }, 1) > 200,
           "meters: OUT column lights green at -3dB");
    check (countPx (after, { 82, 586, 150, 28 }, 0)
               > countPx (before, { 82, 586, 150, 28 }, 0) + 100,
           "slider: SPACE fill/thumb moved right of pictured 0%");
    long diff = 0;
    for (int y = 0; y < 800; ++y)
        for (int x = 0; x < 1280; ++x)
            if (before.getPixelAt (x, y) != after.getPixelAt (x, y)) ++diff;
    std::printf ("INFO  before/after diff pixels=%ld of %d\n", diff, 1280 * 800);
    check (diff > 20000 && diff < 400000,
           "render: live overlay moves pictured spots, art stays the face");
    std::printf ("\n%d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
