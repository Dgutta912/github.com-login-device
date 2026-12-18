#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <algorithm>

static const char* kIds[]   = { "rate","repeats","mix","length","decay","output" };
static const char* kNames[] = { "RATE","REPEATS","MIX","LENGTH","DECAY","OUTPUT" };
static const char* kSubs[]  = { "chop speed","how many","how much","word size","fade out","trim" };
static const char* kRanges[]= { "1/32-1/2","1-16","0-100%","25-1000ms","0-100%","-12..+6dB" };
const char* GuttaSlicerProcessor::knobId (int k) { return kIds[juce::jlimit(0,5,k)]; }
const char* GuttaSlicerProcessor::knobName (int k) { return kNames[juce::jlimit(0,5,k)]; }
const char* GuttaSlicerProcessor::knobSub (int k) { return kSubs[juce::jlimit(0,5,k)]; }
const char* GuttaSlicerProcessor::knobRangeText (int k) { return kRanges[juce::jlimit(0,5,k)]; }
const char* GuttaSlicerProcessor::rateName (int i)
{ static const char* n[] = {"1/32","1/16","1/8","1/4","1/2"}; return n[juce::jlimit(0,4,i)]; }
double GuttaSlicerProcessor::rateBeats (int i)
{ static const double b[] = {0.125,0.25,0.5,1.0,2.0}; return b[juce::jlimit(0,4,i)]; }

// rate, repeats, mix, lengthMs, decay, reverb, watery
struct PresetDef { const char* name; const char* cat; const char* why;
                   float rate, repeats, mix, length, decay, reverb, watery; };
static const PresetDef kPresets[GuttaSlicerProcessor::numPresets] = {
  {"AUTO VOCAL","VOCAL","reads your vocal and picks a safe chop",        2,4,65,250,15,20,0},
  {"HOOK STUTTER","VOCAL","the hook word bounces on the beat",           2,6,70,220,20,15,0},
  {"WORD BOUNCE","VOCAL","short word, quick repeats, dry and upfront",  1,8,60,140,25,10,0},
  {"SLOW DRAG","VOCAL","wide repeats that drag behind the line",        3,3,55,420,10,30,0},
  {"WHISPER CHOP","VOCAL","soft chop under the lead, never in the way", 2,4,40,260,35,35,10},
  {"ADLIB ECHO","VOCAL","adlib answers itself in the gaps",             3,4,50,300,30,40,0},
  {"MACHINE GUN","VOCAL","fast-fire repeats for the turn-up part",       0,12,75,90,20,5,0},
  {"REVERSE HOOK","VOCAL","pair with REVERSE for a backwards hook",      2,4,65,280,15,25,15},
  {"WATERY RISE","VOCAL","the word swims and rises into the hook",       2,6,60,240,15,30,65},
  {"BIG ROOM WORD","VOCAL","one word, big room tail behind it",          4,2,60,500,5,60,0},
  {"AUTO BEAT","BEAT","reads the beat and chops on the grid",            2,4,60,250,15,15,0},
  {"KICK STUTTER","BEAT","kick drum repeats like a roll",                1,8,70,120,20,5,0},
  {"SNARE ROLL","BEAT","snare builds into the drop",                     0,16,80,80,30,5,0},
  {"HAT CHOP","BEAT","hats slice tight and fast",                        1,12,55,70,35,10,20},
  {"BASS BOUNCE","BEAT","low end bounces, still on beat",                3,4,65,350,10,10,0},
  {"LOOP FLIP","BEAT","flip the loop feel without moving the grid",      3,2,70,600,5,20,25},
  {"WATERY BEAT","BEAT","the whole beat swims and rises",                2,6,55,260,15,25,70},
  {"DUB THROW","BEAT","dub-style throw with a long tail",                4,3,60,450,25,55,10},
  {"GLITCH GRID","BEAT","glitch repeats locked to tempo",                1,10,75,100,40,15,35},
  {"DROP BUILD","BEAT","repeats build and fall into the drop",           2,8,70,200,45,20,40},
};
const char* GuttaSlicerProcessor::presetName (int i) { return kPresets[juce::jlimit(0,numPresets-1,i)].name; }
const char* GuttaSlicerProcessor::presetCategory (int i) { return kPresets[juce::jlimit(0,numPresets-1,i)].cat; }
const char* GuttaSlicerProcessor::presetWhy (int i) { return kPresets[juce::jlimit(0,numPresets-1,i)].why; }
int GuttaSlicerProcessor::currentPreset() const
{ return juce::jlimit (0, numPresets-1, (int) std::round (pPreset->load())); }

juce::AudioProcessorValueTreeState::ParameterLayout GuttaSlicerProcessor::createLayout()
{
    using P = juce::AudioParameterFloat; using A = juce::AudioParameterBool;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> v;
    // Fresh insert: knobs ZERO (min), A dry, LEARN red waiting.
    v.push_back (std::make_unique<P> (juce::ParameterID{"rate",1},   "RATE",    juce::NormalisableRange<float>(0,4,1), 0));
    v.push_back (std::make_unique<P> (juce::ParameterID{"repeats",1},"REPEATS", juce::NormalisableRange<float>(1,16,1), 1));
    v.push_back (std::make_unique<P> (juce::ParameterID{"mix",1},    "MIX",     juce::NormalisableRange<float>(0,100,1), 0));
    v.push_back (std::make_unique<P> (juce::ParameterID{"length",1}, "LENGTH",  juce::NormalisableRange<float>(25,1000,1), 25));
    v.push_back (std::make_unique<P> (juce::ParameterID{"decay",1},  "DECAY",   juce::NormalisableRange<float>(0,100,1), 0));
    v.push_back (std::make_unique<P> (juce::ParameterID{"output",1}, "OUTPUT",  juce::NormalisableRange<float>(-12,6,0.1f), 0));
    v.push_back (std::make_unique<P> (juce::ParameterID{"start",1},  "START",   juce::NormalisableRange<float>(0,1,0.00001f), 0.5f));
    v.push_back (std::make_unique<P> (juce::ParameterID{"auto",1},   "AUTO",    juce::NormalisableRange<float>(0,2,1), 0));
    v.push_back (std::make_unique<P> (juce::ParameterID{"reverb",1}, "REVERB",  juce::NormalisableRange<float>(0,100,1), 0));
    v.push_back (std::make_unique<P> (juce::ParameterID{"watery",1}, "WATERY",  juce::NormalisableRange<float>(0,100,1), 0));
    v.push_back (std::make_unique<P> (juce::ParameterID{"textsize",1},"TEXT SIZE",juce::NormalisableRange<float>(80,140,5), 100));
    juce::StringArray names;
    for (auto& pr : kPresets) names.add (juce::String (pr.cat) + " - " + pr.name);
    v.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID{"preset",1}, "PRESET", names, 0));
    v.push_back (std::make_unique<A> (juce::ParameterID{"ab",1},     "AB", false));
    v.push_back (std::make_unique<A> (juce::ParameterID{"learn",1},  "LEARN", false));
    v.push_back (std::make_unique<A> (juce::ParameterID{"reverse",1},"REVERSE", false));
    v.push_back (std::make_unique<A> (juce::ParameterID{"solo",1},   "SOLO CHOP", false));
    v.push_back (std::make_unique<A> (juce::ParameterID{"snap",1},   "BEAT SNAP", true));
    v.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID{"mode",1}, "SMART EAR MODE",
        juce::StringArray {"FREESTYLE","SMART EAR SONG","SMART EAR WORDS"}, 0));
    return { v.begin(), v.end() };
}

GuttaSlicerProcessor::GuttaSlicerProcessor()
    : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Out", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SLICER", createLayout())
{
    pRate=apvts.getRawParameterValue("rate"); pRepeats=apvts.getRawParameterValue("repeats");
    pMix=apvts.getRawParameterValue("mix"); pLength=apvts.getRawParameterValue("length");
    pDecay=apvts.getRawParameterValue("decay"); pOutput=apvts.getRawParameterValue("output");
    pAb=apvts.getRawParameterValue("ab"); pLearn=apvts.getRawParameterValue("learn");
    pStart=apvts.getRawParameterValue("start"); pAuto=apvts.getRawParameterValue("auto");
    pReverse=apvts.getRawParameterValue("reverse"); pSolo=apvts.getRawParameterValue("solo");
    pReverb=apvts.getRawParameterValue("reverb"); pWatery=apvts.getRawParameterValue("watery");
    pPreset=apvts.getRawParameterValue("preset"); pTextSize=apvts.getRawParameterValue("textsize");
    pSnap=apvts.getRawParameterValue("snap"); pMode=apvts.getRawParameterValue("mode");
    for (auto& b : bins) b.store (0.0f);
    producer = "Pick a preset, hit LEARN. Why: I clock your song 25 seconds, then set the chop.";
    startTimerHz (10);
}
GuttaSlicerProcessor::~GuttaSlicerProcessor() { stopTimer(); }
void GuttaSlicerProcessor::setParam (const char* id, float v)
{ if (auto* par = apvts.getParameter (id)) par->setValueNotifyingHost (par->convertTo0to1 (v)); }
void GuttaSlicerProcessor::setProducer (const juce::String& s)
{ const juce::ScopedLock sl (producerLock); producer = s; }
juce::String GuttaSlicerProcessor::producerLine() const
{ const juce::ScopedLock sl (producerLock); return producer; }
bool GuttaSlicerProcessor::soloChopOn() const { return pSolo->load() > 0.5f; }
void GuttaSlicerProcessor::setSoloChop (bool on) { setParam ("solo", on ? 1.0f : 0.0f); }
bool GuttaSlicerProcessor::reverseOn() const { return pReverse->load() > 0.5f; }
void GuttaSlicerProcessor::setReverse (bool on)
{
    setParam ("reverse", on ? 1.0f : 0.0f);
    setProducer (on ? "REVERSE ON: the frozen word plays backwards. Why: new hook from the same take, no re-record."
                    : "REVERSE OFF: the frozen word plays forward. Why: back to the take as sung.");
}

bool GuttaSlicerProcessor::snapOn() const { return pSnap->load() > 0.5f; }
void GuttaSlicerProcessor::setSnap (bool on)
{
    setParam ("snap", on ? 1.0f : 0.0f);
    setProducer (on ? "BEAT SNAP ON: drag the word and it lands on the exact beat grid. Why: chop sits in the pocket, never off-grid."
                    : "BEAT SNAP OFF: free drag, exact samples. Why: your hand, no grid.");
}
double GuttaSlicerProcessor::gridMs() const
{
    double beatMs = 60000.0 / juce::jmax (40.0f, bpm.load());
    return rateBeats ((int) std::round (pRate->load())) * beatMs;
}
const char* GuttaSlicerProcessor::modeName (int m)
{ static const char* n[] = {"SMART EAR: FREE","SMART EAR: SONG","SMART EAR: WORDS"};
  return n[juce::jlimit(0,2,m)]; }
const char* GuttaSlicerProcessor::modeWhy (int m)
{ static const char* n[] = {
    "you drive manual, best presets up top, ADD proves it on your locked word",
    "play the song, Smart Ear counts what it hears and suggests from that",
    "lock one exact word, Smart Ear reads only that word and suggests for it"};
  return n[juce::jlimit(0,2,m)]; }
int GuttaSlicerProcessor::currentMode() const
{ return juce::jlimit (0, 2, (int) std::round (pMode->load())); }
void GuttaSlicerProcessor::setMode (int mode)
{
    mode = juce::jlimit (0, 2, mode);
    setParam ("mode", (float) mode);
    if (mode == SmartSong) { songSignal = 0; songTransients = 0; songPeak = 0; songArmed = true; }
    setProducer (smartEarStatus() + ". Why: " + modeWhy (mode) + ".");
}
GuttaSlicerProcessor::ChopState GuttaSlicerProcessor::captureChopState() const
{
    ChopState s;
    s.rate=pRate->load(); s.repeats=pRepeats->load(); s.mix=pMix->load();
    s.length=pLength->load(); s.decay=pDecay->load(); s.output=pOutput->load();
    s.reverb=pReverb->load(); s.watery=pWatery->load(); s.start=pStart->load();
    s.preset=pPreset->load(); s.reverse=reverseOn(); s.solo=soloChopOn();
    s.ab=pAb->load()>0.5f; s.frozen=frozen.load(); s.wordLocked=wordLocked.load();
    s.lastRepeats=lastRepeats.load(); s.lastReversed=lastReversed.load();
    s.sliceLenMs=sliceLenMs;
    const juce::ScopedLock sl (sliceLock);
    s.slice[0]=slice[0]; s.slice[1]=slice[1];
    s.frozenBuf[0]=frozenBuf[0]; s.frozenBuf[1]=frozenBuf[1];
    for (int i=0;i<numBins;++i) s.frozenBin[i]=frozenBins[i].load();
    return s;
}
void GuttaSlicerProcessor::restoreChopState (const ChopState& s)
{
    setParam ("rate",s.rate); setParam ("repeats",s.repeats); setParam ("mix",s.mix);
    setParam ("length",s.length); setParam ("decay",s.decay); setParam ("output",s.output);
    setParam ("reverb",s.reverb); setParam ("watery",s.watery); setParam ("start",s.start);
    setParam ("preset",s.preset); setParam ("reverse",s.reverse?1.0f:0.0f);
    setParam ("solo",s.solo?1.0f:0.0f); setParam ("ab",s.ab?1.0f:0.0f);
    { const juce::ScopedLock sl (sliceLock); slice[0]=s.slice[0]; slice[1]=s.slice[1];
      frozenBuf[0]=s.frozenBuf[0]; frozenBuf[1]=s.frozenBuf[1]; }
    for (int i=0;i<numBins;++i) frozenBins[i].store (s.frozenBin[i]);
    sliceLenMs=s.sliceLenMs; frozen.store (s.frozen); wordLocked.store (s.wordLocked);
    lockedStartFrac.store (s.start); lockedLengthMs.store (s.sliceLenMs);
    lastRepeats.store (s.lastRepeats); lastReversed.store (s.lastReversed);
    clearChopAndTails();
}
bool GuttaSlicerProcessor::undoLastChop()
{
    if (chopHistory.empty())
    { setProducer ("UNDO: no chop yet to undo. Why: push CHOP first, then UNDO brings the last one back.");
      return false; }
    if (chopHistory.size() == 1)
    {
        chopHistory.clear(); clearChopAndTails(); wordLocked.store (false); frozen.store (false);
        setParam ("rate",0); setParam ("repeats",1); setParam ("mix",0);
        setParam ("length",25); setParam ("decay",0); setParam ("reverb",0);
        setParam ("watery",0); setParam ("ab",0); setParam ("reverse",0);
        setParam ("solo",0); lastRepeats.store (0); lastReversed.store (false);
        setProducer ("UNDO: last chop gone, back to zero/A/red. Why: clean slate, nothing half-on.");
        return true;
    }
    chopHistory.pop_back(); // drop current chop
    restoreChopState (chopHistory.back()); // prior chop, exactly
    setProducer ("UNDO: prior chop restored exactly - word, settings, reverse. Why: compare takes without losing the good one.");
    return true;
}
bool GuttaSlicerProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo()) && in == out;
}
void GuttaSlicerProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate > 0 ? sampleRate : 44100.0;
    ringSize = (int) (captureSeconds * sr);
    for (int c = 0; c < 2; ++c) ring[c].assign ((size_t) ringSize, 0.0f);
    writePos = 0;
    static const int combLen[4] = {1557,1617,1491,1422};
    static const int apLen[2] = {225,556};
    double scale = sr / 44100.0;
    for (int c = 0; c < 2; ++c)
    {
        for (int i = 0; i < 4; ++i)
        { combs[c][i].buf.assign ((size_t) juce::jmax (16, (int) (combLen[i] * scale) + c * 23), 0.0f);
          combs[c][i].idx = 0; combs[c][i].lp = 0; }
        for (int i = 0; i < 2; ++i)
        { allpasses[c][i].buf.assign ((size_t) juce::jmax (8, (int) (apLen[i] * scale) + c * 17), 0.0f);
          allpasses[c][i].idx = 0; }
        wateryBuf[c].assign ((size_t) juce::jmax (1024, (int) (0.05 * sr)), 0.0f);
    }
    wateryPos = 0;
    clearChopAndTails();
    wasTransportPlaying = false;
}
void GuttaSlicerProcessor::releaseResources() { clearChopAndTails(); }

void GuttaSlicerProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, numPresets - 1, index);
    // Mash ANY preset: knobs ZERO, A dry, LEARN red waiting.
    // Only LEARN sets them. OUTPUT / REVERSE / TEXT SIZE untouched.
    setParam ("preset", (float) index);
    setParam ("rate", 0); setParam ("repeats", 1); setParam ("mix", 0);
    setParam ("length", 25); setParam ("decay", 0);
    setParam ("reverb", 0); setParam ("watery", 0);
    setParam ("ab", 0); setParam ("learn", 0); setParam ("solo", 0);
    hasLearned = false;
    for (int k = 0; k < NumKnobs; ++k) takenOver[k] = false;
    clearChopAndTails();
    learnState.store ((int) LearnState::Idle); learnProgress.store (0);
    setProducer (juce::String (presetCategory (index)) + " - " + presetName (index)
        + " waiting zero/A/red. Why: " + presetWhy (index)
        + ". Hit LEARN, I clock a full 25 seconds.");
}

void GuttaSlicerProcessor::clearChopAndTails()
{
    playing.store (false);
    playPos = 0; playTotal = 0; chunkLen = 0; playWordLen = 0; repeatCount = 0;
    autoCounter = 0; mixSmooth = 0;
    for (int c = 0; c < 2; ++c)
    {
        for (auto& cb : combs[c])
        { std::fill (cb.buf.begin(), cb.buf.end(), 0.0f); cb.idx = 0; cb.lp = 0; }
        for (auto& ap : allpasses[c])
        { std::fill (ap.buf.begin(), ap.buf.end(), 0.0f); ap.idx = 0; }
        std::fill (wateryBuf[c].begin(), wateryBuf[c].end(), 0.0f);
    }
    wateryPos = 0;
}
void GuttaSlicerProcessor::captureFrozen()
{
    if (ringSize <= 0) return;
    const juce::ScopedLock sl (sliceLock);
    for (int c = 0; c < 2; ++c)
    {
        frozenBuf[c].resize ((size_t) ringSize);
        for (int i = 0; i < ringSize; ++i)
            frozenBuf[c][(size_t) i] = ring[c][(size_t) ((writePos + i) % ringSize)];
    }
    for (int i = 0; i < numBins; ++i)
    {
        int a = (int) ((long long) i * ringSize / numBins);
        int b = juce::jmax (a + 1, (int) ((long long) (i + 1) * ringSize / numBins));
        float peak = 0;
        for (int j = a; j < b && j < ringSize; ++j)
            peak = juce::jmax (peak, std::abs (frozenBuf[0][(size_t) j]));
        frozenBins[i].store (peak);
    }
    frozen.store (true);
}
void GuttaSlicerProcessor::selectFromFrozen (float startFrac, float lengthMs)
{
    if (ringSize <= 0) return;
    if (snapOn())
    {
        double grid = gridMs();
        double startMs = startFrac * captureSeconds * 1000.0;
        startMs = std::round (startMs / grid) * grid;
        startFrac = (float) juce::jlimit (0.0, 0.999, startMs / (captureSeconds * 1000.0));
        lengthMs = (float) juce::jlimit (25.0, 1000.0,
                        std::round (lengthMs / grid) * grid);
        if (lengthMs < 25.0f) lengthMs = (float) juce::jmin (1000.0, grid);
    }
    lengthMs = juce::jlimit (25.0f, 1000.0f, lengthMs);
    startFrac = juce::jlimit (0.0f, 0.999f, startFrac);
    // Never run past the highlighted end of the capture.
    float maxLenMs = (1.0f - startFrac) * (float) captureSeconds * 1000.0f;
    lengthMs = juce::jmin (lengthMs, juce::jmax (1.0f, maxLenMs));
    int start = juce::jlimit (0, ringSize - 1, (int) (startFrac * (float) ringSize));
    int len = juce::jlimit (1, ringSize - start, (int) std::round (lengthMs * 0.001 * sr));
    {
        const juce::ScopedLock sl (sliceLock);
        if ((int) frozenBuf[0].size() != ringSize) return;
        for (int c = 0; c < 2; ++c)
            slice[c].assign (frozenBuf[c].begin() + start, frozenBuf[c].begin() + start + len);
    }
    sliceLenMs = (float) (len * 1000.0 / sr);
    lockedStartFrac.store (startFrac);
    lockedLengthMs.store (sliceLenMs);
    wordLocked.store (true);
    frozen.store (true);
    setParam ("start", startFrac);
    setParam ("length", sliceLenMs);
}
void GuttaSlicerProcessor::freezeAndSelect (float startFrac, float lengthMs)
{
    captureFrozen();
    selectFromFrozen (startFrac, lengthMs);
    selectingWord = false;
    setProducer ("WORD LOCKED: " + juce::String ((int) std::round (sliceLenMs))
        + "ms exact word. Why: waveform and word stay put while the song moves; CHOP does just this word.");
}
void GuttaSlicerProcessor::beginWordSelect (float startFrac, float lengthMs)
{
    captureFrozen();              // one capture only, at mouse-down
    selectingWord = true;
    selectFromFrozen (startFrac, lengthMs);
}
void GuttaSlicerProcessor::updateWordSelect (float startFrac, float lengthMs)
{
    if (! selectingWord) return;
    selectFromFrozen (startFrac, lengthMs); // same frozen capture, no recapture
}
void GuttaSlicerProcessor::endWordSelect()
{
    if (! selectingWord) return;
    selectingWord = false;
    setProducer ("WORD LOCKED: " + juce::String ((int) std::round (sliceLenMs))
        + "ms exact word. Why: highlight, waveform, and CHOP all stay on this one word.");
}
void GuttaSlicerProcessor::unfreeze()
{
    frozen.store (false); wordLocked.store (false); selectingWord = false;
    clearChopAndTails();
    setProducer ("WORD UNLOCKED. Why: drag the waveform to lock a new exact word.");
}
juce::String GuttaSlicerProcessor::wordReadout() const
{
    if (! wordLocked.load()) return "no word locked - drag the exact word";
    float peak = 0; long crossings = 0; size_t n = 0;
    { const juce::ScopedLock sl (sliceLock);
      n = slice[0].size();
      for (size_t i = 0; i < n; ++i)
      { peak = juce::jmax (peak, std::abs (slice[0][i]));
        if (i > 0 && ((slice[0][i-1] < 0) != (slice[0][i] < 0))) ++crossings; } }
    double durMs = n > 0 ? n * 1000.0 / sr : lockedLengthMs.load();
    double bright = durMs > 0 ? crossings / (durMs / 1000.0) : 0;
    return "locked word " + juce::String ((int) std::round (durMs)) + "ms, "
         + (bright > 900 ? "bright" : bright > 400 ? "mid" : "dark")
         + ", peak " + juce::String (peak, 2);
}

void GuttaSlicerProcessor::triggerChop (int repeatMultiplier)
{
    if (ringSize <= 0) return;
    if (transportStopped())
    { clearChopAndTails();
      setProducer ("TRANSPORT STOPPED: chop and tails cleared. Why: no tap-tap after the song stops; press play, then CHOP.");
      return; }
    const juce::ScopedLock sl (sliceLock);
    if (slice[0].empty())
    {   // nothing picked yet: chop the last LENGTH ms live
        int len = juce::jlimit (1, ringSize, (int) (pLength->load() * 0.001 * sr));
        for (int c = 0; c < 2; ++c)
        {
            slice[c].resize ((size_t) len);
            for (int i = 0; i < len; ++i)
                slice[c][(size_t) i] = ring[c][(size_t) ((writePos - len + i + ringSize) % ringSize)];
        }
        sliceLenMs = pLength->load();
    }
    bool rev = reverseOn();
    for (int c = 0; c < 2; ++c)
    {
        playBuf[c] = slice[c];
        if (rev) std::reverse (playBuf[c].begin(), playBuf[c].end()); // frozen word backwards
    }
    { // anti-click fades on the frozen word's own edges (reverse
      // turns an abrupt word-end into an abrupt start otherwise)
        int fadeLen = juce::jmin ((int) (0.003 * sr), (int) playBuf[0].size() / 2);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < fadeLen; ++i)
            { float f = (float) i / (float) juce::jmax (1, fadeLen);
              playBuf[c][(size_t) i] *= f;
              playBuf[c][playBuf[c].size() - 1 - (size_t) i] *= f; }
    }
    lastReversed.store (rev);
    double beats = rateBeats ((int) std::round (pRate->load()));
    playWordLen = (int) playBuf[0].size();
    int rateLen = juce::jmax (64, (int) (beats * 60.0 / juce::jmax (40.0f, bpm.load()) * sr));
    // Exact word once per repeat: RATE spaces repeats, never wraps
    // the word inside a longer chunk and never cuts it short.
    chunkLen = juce::jmax (rateLen, playWordLen);
    repeatCount = juce::jlimit (1, 16, (int) std::round (pRepeats->load())
                                     * juce::jmax (1, repeatMultiplier));
    lastRepeats.store (repeatCount);
    playTotal = (long long) chunkLen * repeatCount;
    playPos = 0;
    playMix = (soloChopOn() || wordLocked.load()) ? 1.0f : pMix->load() * 0.01f; // locked word alone
    playDecay = 1.0f - pDecay->load() * 0.01f * 0.9f;
    playWatery = pWatery->load() * 0.01f;
    playing.store (true);
    setParam ("ab", 1.0f); // B = chopped; A stays dry exact, never reversed
    chopHistory.push_back (captureChopState());
    if (chopHistory.size() > 16) chopHistory.erase (chopHistory.begin());
}
void GuttaSlicerProcessor::triggerDoubleChop()
{
    triggerChop (2); // REPEATS knob itself is NOT changed
    setProducer ("DOUBLE CHOP: repeats x2 (cap 16), knob untouched. Why: instant build, your setting stays yours.");
}
float GuttaSlicerProcessor::chopProgress() const
{ return playTotal > 0 ? (float) playPos / (float) playTotal : 0.0f; }

juce::String GuttaSlicerProcessor::applyAutoReverbTrick()
{
    int rate = (int) std::round (pRate->load());
    float amt = juce::jlimit (15.0f, 60.0f, 50.0f - rate * 7.0f
                              + (currentPreset() >= 10 ? 0.0f : 5.0f));
    setParam ("reverb", amt);
    juce::String name = amt >= 45 ? "BIG KITCHEN" : amt >= 30 ? "TAIL THROW" : "SLAP ROOM";
    setProducer ("REVERB TRICK " + name + " " + juce::String ((int) amt)
        + "%. Why: faster chop, less room, so repeats stay clear and melt back into the song.");
    return name;
}
juce::String GuttaSlicerProcessor::applyWateryTrick()
{
    bool on = pWatery->load() < 5.0f;
    setParam ("watery", on ? 65.0f : 0.0f);
    setProducer (on ? "WATERY RISE ON 65%: the word swims and rises each repeat. Why: hook lifts without a new take, vocal or beat."
                    : "WATERY OFF. Why: back to the clean chop.");
    return on ? "WATERY ON" : "WATERY OFF";
}
std::vector<GuttaSlicerProcessor::Suggestion> GuttaSlicerProcessor::suggestions() const
{
    std::vector<Suggestion> s;
    bool beat = currentPreset() >= 10;
    int mode = currentMode();
    if (mode == SmartSong)
    {
        double secs = songSignal / sr;
        double density = secs > 0.5 ? songTransients / secs : 0.0;
        juce::String heard = secs > 2.0
            ? "Smart Ear heard " + juce::String ((int) secs) + "s of song, "
              + juce::String (density, 1) + " hits/sec"
            : "Smart Ear listening: play the song, heard 0s so far";
        if (density > 3.0)
            s.push_back ({ "DOUBLE CHOP the busy parts", heard + " - busy song, double builds without mud", AddDouble });
        else
            s.push_back ({ "REVERSE a hook word", heard + " - room in the song for a backwards hook", AddReverse });
        if (pReverb->load() < 20.0f)
            s.push_back ({ "REVERB trick for the song", heard + " - tail glues chops into the whole record", AddReverb });
        else
            s.push_back ({ "WATERY rise into the hook", heard + " - lift the section the song is building to", AddWatery });
        if (pWatery->load() < 20.0f)
            s.push_back ({ "WATERY rise into the hook", heard + " - swim up where the song opens", AddWatery });
        else
            s.push_back ({ "DOUBLE CHOP the drop", heard + " - watery is on, build the drop", AddDouble });
        return s;
    }
    if (mode == SmartWords)
    {
        if (! wordLocked.load())
            return { { "LOCK THE EXACT WORD", "Smart Ear Words: drag one word first, then I read only that word", AddLockWord },
                     { "LOCK THE EXACT WORD", "no word locked yet, so no fake suggestion", AddLockWord },
                     { "LOCK THE EXACT WORD", "highlight stays put once you let go", AddLockWord } };
        // Read the exact frozen word: length, peak, brightness.
        double durMs = sliceLenMs; float peak = 0; long crossings = 0;
        { const juce::ScopedLock sl (sliceLock);
          if (! slice[0].empty())
          { durMs = slice[0].size() * 1000.0 / sr;
            for (size_t i = 0; i < slice[0].size(); ++i)
            { peak = juce::jmax (peak, std::abs (slice[0][i]));
              if (i > 0 && ((slice[0][i-1] < 0) != (slice[0][i] < 0))) ++crossings; } } }
        double bright = durMs > 0 ? crossings / (durMs / 1000.0) : 0; // crossings/sec
        juce::String word = "Smart Ear read " + wordReadout();
        if (durMs > 0 && durMs < 180)
            s.push_back ({ "DOUBLE CHOP this word", word + " - short word doubles clean", AddDouble });
        else if (! reverseOn())
            s.push_back ({ "REVERSE this word", word + " - long enough to flip and still read", AddReverse });
        else
            s.push_back ({ "DOUBLE CHOP this word", word + " - reversed already, build it", AddDouble });
        if (bright > 900 && pWatery->load() < 20.0f)
            s.push_back ({ "WATERY this word", word + " - bright word swims and rises pretty", AddWatery });
        else if (pReverb->load() < 20.0f)
            s.push_back ({ "REVERB tail on this word", word + " - tail lets this word ring into the next line", AddReverb });
        else
            s.push_back ({ "DOUBLE CHOP this word", word + " - room set, build the repeats", AddDouble });
        if (pWatery->load() < 20.0f)
            s.push_back ({ "WATERY this word", word + " - make this exact word lift", AddWatery });
        else
            s.push_back ({ "REVERB tail on this word", word + " - watery on, add the room", AddReverb });
        return s;
    }
    // FREESTYLE: manual, best presets up top, Producer still suggests.
    if (! reverseOn())
        s.push_back ({ "REVERSE the word", "Smart Ear Freestyle: new hook from the same take, no re-record", AddReverse });
    else
        s.push_back ({ "DOUBLE CHOP it", "Smart Ear Freestyle: instant build, repeats knob stays yours", AddDouble });
    if (pReverb->load() < 20.0f)
        s.push_back ({ "REVERB trick", beat ? "Smart Ear Freestyle: beat throw melts into the drop" : "Smart Ear Freestyle: chop tail melts back into the song", AddReverb });
    else
        s.push_back ({ "DOUBLE CHOP it", "Smart Ear Freestyle: room is set, now build the repeats", AddDouble });
    if (pWatery->load() < 20.0f)
        s.push_back ({ "WATERY rise", beat ? "Smart Ear Freestyle: the beat swims and rises" : "Smart Ear Freestyle: the word swims and rises into the hook", AddWatery });
    else
        s.push_back ({ "DOUBLE CHOP it", "Smart Ear Freestyle: watery is on, double the build", AddDouble });
    return s;
}
juce::String GuttaSlicerProcessor::smartEarStatus() const
{
    int mode = currentMode();
    juce::String st;
    if (mode == SmartSong)
    {
        double secs = songSignal / sr;
        double density = secs > 0.5 ? songTransients / secs : 0.0;
        st = secs > 2.0
            ? "SMART EAR SONG: heard " + juce::String ((int) secs) + "s, "
              + juce::String (density, 1) + " hits/sec - suggestions ready, ADD plays proof"
            : "SMART EAR SONG: listening - heard " + juce::String ((int) secs)
              + "s, play the song through me";
    }
    else if (mode == SmartWords)
        st = wordLocked.load()
            ? "SMART EAR WORDS: " + wordReadout() + " - ADD plays proof on this word"
            : "SMART EAR WORDS: drag and lock one exact word first";
    else
        st = wordLocked.load()
            ? "SMART EAR FREESTYLE: you drive, " + wordReadout() + " - ADD plays proof"
            : "SMART EAR FREESTYLE: you drive - lock a word, ADD plays proof";
    juce::String last = lastSmartEarAction();
    if (last.isNotEmpty()) st += " | ADDED: " + last;
    return st;
}
juce::String GuttaSlicerProcessor::lastSmartEarAction() const
{ const juce::ScopedLock sl (smartLock); return smartLastAction; }
juce::String GuttaSlicerProcessor::applySuggestion (int index)
{
    auto s = suggestions();
    if (index < 0 || index >= (int) s.size()) return {};
    auto sug = s[(size_t) index];
    if (sug.action == AddLockWord || ! wordLocked.load())
    {
        setProducer ("SMART EAR: lock the exact word first. Why: ADD must play proof on your word, not guess.");
        return {};
    }
    // ADD is audible proof, not a silent setting: B on, enough mix,
    // effect applied, exact locked word chopped right now.
    setParam ("ab", 1.0f);
    if (pMix->load() < 65.0f) setParam ("mix", 65.0f);
    switch (sug.action)
    {
        case AddReverse: setReverse (true); triggerChop(); break;
        case AddDouble:  triggerDoubleChop(); break;
        case AddReverb:  applyAutoReverbTrick(); triggerChop(); break;
        case AddWatery:  setParam ("watery", 65.0f); triggerChop(); break;
        case AddLockWord: break;
    }
    { const juce::ScopedLock sl (smartLock); smartLastAction = sug.title; }
    smartActionCount.fetch_add (1);
    setProducer ("SMART EAR ADDED: " + sug.title + ". Why: " + sug.why
        + ". Hear it now on your " + wordReadout() + ".");
    return sug.title;
}

bool GuttaSlicerProcessor::knobLocked (int knob) const
{ return hasLearned && knob >= 0 && knob < NumKnobs && knob != Output
         && ! takenOver[knob]; }
void GuttaSlicerProcessor::takeOverKnob (int knob)
{
    if (knob < 0 || knob >= NumKnobs) return;
    takenOver[knob] = true;
    setProducer (juce::String (knobName (knob))
        + " is yours now (double-tap takeover). Why: learned spot held until you claimed it, now it sticks where you put it.");
}
void GuttaSlicerProcessor::zeroAll()
{
    // ZERO law: A/red/all zero, learned + selection cleared, stays
    // zero. Preset/mode/text-size/snap are choices, not knobs: kept.
    clearChopAndTails();
    frozen.store (false); wordLocked.store (false); selectingWord = false;
    { const juce::ScopedLock sl (sliceLock);
      slice[0].clear(); slice[1].clear();
      playBuf[0].clear(); playBuf[1].clear();
      frozenBuf[0].clear(); frozenBuf[1].clear(); }
    for (auto& b : frozenBins) b.store (0.0f);
    lockedStartFrac.store (0.5f); lockedLengthMs.store (0.0f);
    { const juce::ScopedLock sl (smartLock); smartLastAction.clear(); }
    smartActionCount.store (0);
    sliceLenMs = 0; chopHistory.clear();
    lastRepeats.store (0); lastReversed.store (false);
    hasLearned = false;
    for (int k = 0; k < NumKnobs; ++k) takenOver[k] = false;
    learnState.store ((int) LearnState::Idle); learnProgress.store (0);
    learnSignal = 0; learnSumSq = 0; learnPeak = 0; learnTransients = 0;
    abFade = 0; mixSmooth = 0; dryEnv = wetEnv = 0; matchGain = 1.0;
    matchDb.store (0.0f);
    for (int c = 0; c < 2; ++c)
    {
        for (auto& cb : combs[c]) { std::fill (cb.buf.begin(), cb.buf.end(), 0.0f); cb.lp = 0; }
        for (auto& ap : allpasses[c]) std::fill (ap.buf.begin(), ap.buf.end(), 0.0f);
        std::fill (wateryBuf[c].begin(), wateryBuf[c].end(), 0.0f);
    }
    setParam ("rate",0); setParam ("repeats",1); setParam ("mix",0);
    setParam ("length",25); setParam ("decay",0); setParam ("output",0);
    setParam ("reverb",0); setParam ("watery",0); setParam ("auto",0);
    setParam ("ab",0); setParam ("learn",0); setParam ("reverse",0);
    setParam ("solo",0); setParam ("start",0.5f);
    setProducer ("ZERO: A dry, LEARN red, every knob zero, word cleared. Why: clean slate - LEARN from here is fresh, no old numbers jump back.");
}
void GuttaSlicerProcessor::startLearn()
{
    learnSignal = 0; learnSumSq = 0; learnPeak = 0; learnTransients = 0;
    learnArmed = true;
    learnState.store ((int) LearnState::Learning); learnProgress.store (0);
    setParam ("learn", 1.0f);
    setProducer ("LEARNING: play it a full 25 seconds, turtle pace. Why: I set the chop from YOUR song, not a guess.");
}
void GuttaSlicerProcessor::completeLearnForTest (double hitsPerSec)
{
    learnSignal = 26.0 * sr;
    learnTransients = (long) (hitsPerSec * 26.0);
    learnState.store ((int) LearnState::Learning);
    finishLearn();
}
void GuttaSlicerProcessor::finishLearn()
{
    if (learnSignal < sr * 2.0)
    { learnState.store ((int) LearnState::NoSignal);
      setProducer ("LEARN heard no signal. Why: play the vocal or beat, then hit LEARN again.");
      return; }
    double secs = learnSignal / sr;
    double density = learnTransients / juce::jmax (1.0, secs);
    const auto& pr = kPresets[currentPreset()];
    float mix = pr.mix + (density > 3.0 ? -5.0f : density < 1.0 ? 5.0f : 0.0f);
    setParam ("rate", pr.rate); setParam ("repeats", pr.repeats);
    setParam ("mix", juce::jlimit (0.0f, 100.0f, mix));
    // LEARN never moves/recuts a locked exact word.
    setParam ("length", wordLocked.load() ? lockedLengthMs.load() : pr.length);
    if (wordLocked.load()) setParam ("start", lockedStartFrac.load());
    setParam ("decay", pr.decay);
    setParam ("reverb", pr.reverb); setParam ("watery", pr.watery);
    setParam ("ab", 1.0f);
    // LEARN-lock: learned knobs hold these spots until double-tap
    // takeover. OUTPUT is always the user's hand, never locked.
    learnedVals[Rate] = pr.rate; learnedVals[Repeats] = pr.repeats;
    learnedVals[Mix] = juce::jlimit (0.0f, 100.0f, mix);
    learnedVals[Length] = wordLocked.load() ? lockedLengthMs.load() : pr.length; learnedVals[Decay] = pr.decay;
    learnedVals[Output] = pOutput->load();
    hasLearned = true;
    for (int k = 0; k < NumKnobs; ++k) takenOver[k] = false;
    // LEARN never touches REVERSE, OUTPUT, TEXT SIZE, SOLO, AUTO.
    learnState.store ((int) LearnState::Learned); learnProgress.store (1);
    setProducer (juce::String (presetCategory (currentPreset())) + " - " + presetName (currentPreset())
        + " set from your song (" + juce::String (density, 1) + " hits/sec). Why: "
        + presetWhy (currentPreset()) + ". Pick the exact word, push CHOP.");
}
juce::StringArray GuttaSlicerProcessor::whySteps() const
{
    juce::StringArray s;
    s.add ("1. GAIN STAGE " + juce::String (stageDb.load(), 1) + " dB to about -12. Why: headroom first, the chop never clips.");
    s.add ("2. PICK the exact word, LENGTH " + juce::String ((int) pLength->load()) + "ms word size. Why: you choose the chop, not a guess.");
    s.add ("3. RATE " + juce::String (rateName ((int) std::round (pRate->load()))) + " at " + juce::String (bpm.load(), 0)
           + " BPM. Why: repeats land on the beat.");
    s.add ("4. REPEATS " + juce::String ((int) pRepeats->load()) + ", DECAY " + juce::String ((int) pDecay->load())
           + "%, DOUBLE CHOP x2 cap 16. Why: stutter builds, then falls back into the song.");
    s.add ("5. MIX " + juce::String ((int) pMix->load()) + "%" + (soloChopOn() ? ", SOLO CHOP on" : "")
           + ". Why: chop sits on the vocal, dry still speaks.");
    s.add (juce::String ("6. REVERSE ") + (reverseOn() ? "ON" : "OFF")
           + ". Why: REVERSE plays that word backwards, new hook from the same take, no re-record.");
    s.add ("7. REVERB " + juce::String ((int) pReverb->load()) + "%, WATERY " + juce::String ((int) pWatery->load())
           + "%. Why: room tail melts the chop back in, watery makes it swim and rise.");
    s.add ("8. OUTPUT " + juce::String (pOutput->load(), 1) + " dB, ceiling -1, A dry / B chopped loudness-matched ("
           + juce::String (matchDb.load(), 1) + " dB), ZERO clears to A/red/all-zero. Why: compare the chop, not a volume jump; your hand, never red.");
    s.add (juce::String ("9. BEAT SNAP ") + (snapOn() ? "ON" : "OFF") + " grid "
           + juce::String ((int) gridMs()) + "ms, UNDO brings the prior chop back. Why: drag lands on the exact beat grid, and a good chop is never lost.");
    s.add (juce::String ("10. MODE ") + modeName (currentMode()) + ". Why: " + modeWhy (currentMode()) + ".");
    return s;
}
void GuttaSlicerProcessor::timerCallback()
{
    // LEARN-lock enforcement: a locked knob dragged by hand or host
    // snaps back to its learned spot; double-tap takeover frees it.
    if (hasLearned)
        for (int k = 0; k < NumKnobs; ++k)
            if (knobLocked (k))
            {
                auto* raw = apvts.getRawParameterValue (knobId (k));
                if (raw != nullptr && std::abs (raw->load() - learnedVals[k]) > 0.001f)
                    setParam (knobId (k), learnedVals[k]);
            }
    if (learnState.load() == (int) LearnState::Learning)
    {
        learnProgress.store ((float) juce::jlimit (0.0, 1.0, learnSignal / (25.0 * sr)));
        if (learnSignal >= 25.0 * sr) finishLearn();
    }
    // A locked exact word is never recut by LENGTH/LEARN/timer.
    // Dragging the waveform is the only way to pick a new word.
}
void GuttaSlicerProcessor::resetAllForTest()
{
    learnState.store (0); learnProgress.store (0); clearChopAndTails();
    frozen.store (false); wordLocked.store (false); selectingWord = false;
    lastRepeats.store (0); lastReversed.store (false);
    { const juce::ScopedLock sl (sliceLock); slice[0].clear(); slice[1].clear();
      playBuf[0].clear(); playBuf[1].clear(); frozenBuf[0].clear(); frozenBuf[1].clear(); }
    for (auto& b : frozenBins) b.store (0.0f);
    { const juce::ScopedLock sl (smartLock); smartLastAction.clear(); }
    smartActionCount.store (0);
    sliceLenMs = 0; chopHistory.clear();
    songSignal = 0; songTransients = 0; songPeak = 0;
    for (int c = 0; c < 2; ++c)
    {
        for (auto& cb : combs[c]) { std::fill (cb.buf.begin(), cb.buf.end(), 0.0f); cb.lp = 0; }
        for (auto& ap : allpasses[c]) std::fill (ap.buf.begin(), ap.buf.end(), 0.0f);
        std::fill (wateryBuf[c].begin(), wateryBuf[c].end(), 0.0f);
    }
    stageSmoothDb = 0; peakHoldDb = -60; abFade = 0; mixSmooth = 0;
    hasLearned = false; dryEnv = wetEnv = 0; matchGain = 1.0; matchDb.store (0.0f);
    for (int k = 0; k < NumKnobs; ++k) takenOver[k] = false;
    for (auto& b : bins) b.store (0.0f);
}

void GuttaSlicerProcessor::processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    int n = buf.getNumSamples(), ch = juce::jmin (2, buf.getNumChannels());
    if (ringSize <= 0 || ch <= 0) return;
    bool knownTransport = false, playingTransport = false;
    if (transportOverride.load() >= 0)
    { knownTransport = true; playingTransport = transportOverride.load() > 0; }
    else if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        { if (pos->getBpm()) bpm.store ((float) *pos->getBpm());
          knownTransport = true; playingTransport = pos->getIsPlaying(); }
    transportKnown.store (knownTransport);
    transportPlaying.store (playingTransport);
    if (knownTransport && ! playingTransport)
    {
        // Song stopped: kill chop, AUTO, reverb/watery tails now.
        // No tap-tap over silence; dry input only, nothing captured.
        if (wasTransportPlaying || playing.load()) clearChopAndTails();
        wasTransportPlaying = false;
        float inPeak = 0, outPeak = 0;
        for (int c = 0; c < ch; ++c)
            for (int i = 0; i < n; ++i)
            { float dry = buf.getSample (c, i);
              if (! std::isfinite (dry)) dry = 0;
              buf.setSample (c, i, dry);
              inPeak = juce::jmax (inPeak, std::abs (dry));
              outPeak = juce::jmax (outPeak, std::abs (dry)); }
        inEnv = juce::jmax (inPeak, inEnv * 0.9f);
        outEnv = juce::jmax (outPeak, outEnv * 0.9f);
        inLevelDb.store (juce::Decibels::gainToDecibels (inEnv, -60.0f));
        outLevelDb.store (juce::Decibels::gainToDecibels (outEnv, -60.0f));
        return;
    }
    wasTransportPlaying = true;

    float blockPeak = 0;
    for (int c = 0; c < ch; ++c)
        for (int i = 0; i < n; ++i)
        { float v = buf.getSample (c, i); if (std::isfinite (v)) blockPeak = juce::jmax (blockPeak, std::abs (v)); }
    float peakDb = juce::Decibels::gainToDecibels (blockPeak, -60.0f);
    if (peakDb > -40.0f)
    {
        peakHoldDb = juce::jmax ((double) peakDb, peakHoldDb - (double) (n / sr) * 3.0);
        double target = juce::jlimit (-18.0, 6.0, -12.0 - peakHoldDb);
        stageSmoothDb += (target - stageSmoothDb) * juce::jmin (1.0, n / (sr * 0.25));
    }
    stageDb.store ((float) stageSmoothDb);
    float stageGain = juce::Decibels::decibelsToGain ((float) stageSmoothDb);
    float makeup = juce::Decibels::decibelsToGain ((float) -stageSmoothDb);
    float outGain = juce::Decibels::decibelsToGain (pOutput->load());
    float reverbAmt = pReverb->load() * 0.01f;
    float wateryAmt = pWatery->load() * 0.01f;
    bool isB = pAb->load() > 0.5f;
    float abTarget = isB ? 1.0f : 0.0f;

    int autoMode = (int) std::round (pAuto->load());
    if (autoMode > 0 && isB)
    {
        long long bar = (long long) (4.0 * 60.0 / juce::jmax (40.0f, bpm.load()) * sr) * autoMode;
        autoCounter += n;
        if (autoCounter >= bar) { autoCounter = 0; triggerChop(); } // reverse applies here too
    }

    const juce::ScopedTryLock tryLock (sliceLock);
    bool canPlay = tryLock.isLocked() && playing.load() && ! playBuf[0].empty();
    float inPeak = 0, outPeak = 0;
    for (int i = 0; i < n; ++i)
    {
        abFade += (abTarget - abFade) * 0.002f;
        float chopS[2] = {0, 0};
        if (canPlay && playPos < playTotal)
        {
            int rep = (int) (playPos / chunkLen);
            int inChunk = (int) (playPos % chunkLen);
            float g = std::pow (playDecay, (float) rep);
            float fade = juce::jmin (1.0f, juce::jmin ((float) inChunk,
                                           (float) juce::jmax (0, playWordLen - inChunk))
                                           / (0.003f * (float) sr)); // anti-click word ends
            float rise = 1.0f + 0.5f * playWatery
                       * (repeatCount > 1 ? (float) rep / (float) (repeatCount - 1) : 0.0f);
            for (int c = 0; c < 2; ++c)
            {
                int idx = (int) (inChunk * rise);
                if (inChunk < playWordLen && idx < (int) playBuf[c].size())
                    chopS[c] = playBuf[c][(size_t) idx] * g * juce::jlimit (0.0f, 1.0f, fade);
                else
                    chopS[c] = 0.0f; // gap after exact word, no wrap/keep-going
            }
            ++playPos;
            if (playPos >= playTotal) playing.store (false);
        }
        float mixTarget = (canPlay && playPos <= playTotal) ? playMix : 0.0f;
        mixSmooth += (mixTarget - mixSmooth) * 0.002f; // dry returns after chop, no jump
        lfoPhase += 2.0 * juce::MathConstants<double>::pi * 0.7 / sr;
        for (int c = 0; c < ch; ++c)
        {
            float dry = buf.getSample (c, i);
            if (! std::isfinite (dry)) dry = 0;
            float staged = dry * stageGain;
            ring[c][(size_t) writePos] = staged;
            if (c == 0)
            {
                int bin = (int) ((long long) writePos * numBins / juce::jmax (1, ringSize));
                float old = bins[(size_t) bin].load();
                bins[(size_t) bin].store (juce::jmax (std::abs (staged), old * 0.999f));
            }
            float wetDry = staged * (1.0f - mixSmooth) + chopS[c] * mixSmooth;
            // Watery: modulated delay swim on the wet path.
            float wet = wetDry;
            if (! wateryBuf[c].empty())
            {
                int wlen = (int) wateryBuf[c].size();
                wateryBuf[c][(size_t) wateryPos] = wetDry;
                double delayMs = 10.0 + 6.0 * std::sin (lfoPhase + c * 1.7);
                int d = juce::jlimit (1, wlen - 1, (int) (delayMs * 0.001 * sr));
                float swim = wateryBuf[c][(size_t) ((wateryPos - d + wlen) % wlen)];
                wet = wetDry * (1.0f - 0.45f * wateryAmt) + swim * 0.45f * wateryAmt;
            }
            // Reverb room fed by the wet path; tail rings after chop.
            float rev = 0;
            if (reverbAmt > 0.001f)
            {
                float acc = 0;
                for (auto& cb : combs[c])
                {
                    if (cb.buf.empty()) continue;
                    float y = cb.buf[(size_t) cb.idx];
                    cb.lp += 0.25f * (y - cb.lp);
                    cb.buf[(size_t) cb.idx] = wetDry + cb.lp * 0.84f;
                    cb.idx = (cb.idx + 1) % (int) cb.buf.size();
                    acc += y;
                }
                rev = acc * 0.25f;
                for (auto& ap : allpasses[c])
                {
                    if (ap.buf.empty()) continue;
                    float y = ap.buf[(size_t) ap.idx];
                    float out = -0.5f * rev + y;
                    ap.buf[(size_t) ap.idx] = rev + 0.5f * y;
                    ap.idx = (ap.idx + 1) % (int) ap.buf.size();
                    rev = out;
                }
            }
            float wetPre = std::tanh ((wet + rev * reverbAmt * 1.2f) * makeup * 1.12f)
                           / 1.12f; // soft ceiling ~-1, before match/trim
            if (c == 0)
            {   // A/B loudness match: B rides to A's level so the
                // compare is the chop, not a volume jump. Holds its
                // last gain over silence so chops still ring out.
                double coef = 1.0 / (0.35 * sr);
                dryEnv += ((double) dry * dry - dryEnv) * coef;
                wetEnv += ((double) wetPre * wetPre - wetEnv) * coef;
                if (dryEnv > 1.0e-4 && wetEnv > 1.0e-6)
                {
                    double target = juce::jlimit (0.25, 4.0,
                                                  std::sqrt (dryEnv / wetEnv));
                    matchGain += (target - matchGain) * coef * 2.0;
                    matchDb.store ((float) juce::Decibels::gainToDecibels (
                                       (float) matchGain, -24.0f));
                }
            }
            float wetOut = std::tanh (wetPre * (float) matchGain * outGain * 1.12f)
                           / 1.12f; // ceiling holds after match + trim
            float out = dry * (1.0f - abFade) + wetOut * abFade; // A exact dry
            buf.setSample (c, i, out);
            inPeak = juce::jmax (inPeak, std::abs (dry));
            outPeak = juce::jmax (outPeak, std::abs (out));
        }
        if (ch == 1) ring[1][(size_t) writePos] = ring[0][(size_t) writePos];
        if (! wateryBuf[0].empty()) wateryPos = (wateryPos + 1) % (int) wateryBuf[0].size();
        writePos = (writePos + 1) % juce::jmax (1, ringSize);
        if (learnState.load() == (int) LearnState::Learning)
        {
            learnSignal += 1; learnSumSq += (double) blockPeak * blockPeak;
            learnPeak = juce::jmax (learnPeak, (double) blockPeak);
            if (learnArmed && blockPeak > 0.18f && prevEnv <= 0.18f) { ++learnTransients; learnArmed = false; }
            if (blockPeak < 0.08f) learnArmed = true;
            prevEnv = blockPeak;
        }
        if (currentMode() == SmartSong && blockPeak > 0.001f)
        {
            songSignal += 1;
            songPeak = juce::jmax (songPeak, blockPeak);
            if (songArmed && blockPeak > 0.18f) { ++songTransients; songArmed = false; }
            if (blockPeak < 0.08f) songArmed = true;
        }
    }
    inEnv = juce::jmax (inPeak, inEnv * 0.9f); outEnv = juce::jmax (outPeak, outEnv * 0.9f);
    inLevelDb.store (juce::Decibels::gainToDecibels (inEnv, -60.0f));
    outLevelDb.store (juce::Decibels::gainToDecibels (outEnv, -60.0f));
}
void GuttaSlicerProcessor::getStateInformation (juce::MemoryBlock& d)
{ if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, d); }
void GuttaSlicerProcessor::setStateInformation (const void* data, int size)
{ if (auto xml = getXmlFromBinary (data, size)) apvts.replaceState (juce::ValueTree::fromXml (*xml)); }
juce::AudioProcessorEditor* GuttaSlicerProcessor::createEditor() { return new GuttaSlicerEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GuttaSlicerProcessor(); }
