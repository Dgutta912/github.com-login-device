#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

using namespace juce;
static float dbToGain (double db) { return (float) std::pow (10.0, db / 20.0); }
static float gainToDb (float g) { return 20.0f * std::log10 (std::max (1.0e-9f, g)); }

VCrownProcessor::VCrownProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                                        .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VCROWN", createLayout())
{
    slotA = slotB = snapshot(); slotsSeeded = true;
    setLatencySamples (kLatency);
}

AudioProcessorValueTreeState::ParameterLayout VCrownProcessor::createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    for (auto& p : vcrown::paramInfos())
    {
        if (p.lo == 0 && p.hi == 1)
            layout.add (std::make_unique<AudioParameterBool> (ParameterID { p.id, 1 }, p.label, p.def > 0.5));
        else if (std::string (p.id) == "key" || std::string (p.id) == "scale")
            layout.add (std::make_unique<AudioParameterInt> (ParameterID { p.id, 1 }, p.label, (int) p.lo, (int) p.hi, (int) p.def));
        else
            layout.add (std::make_unique<AudioParameterFloat> (ParameterID { p.id, 1 }, p.label,
                        NormalisableRange<float> ((float) p.lo, (float) p.hi), (float) p.def));
    }
    return layout;
}

bool VCrownProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return (in == AudioChannelSet::mono() || in == AudioChannelSet::stereo()) && out == AudioChannelSet::stereo();
}

vcrown::Snapshot VCrownProcessor::snapshot() const
{
    vcrown::Snapshot s;
    for (auto& p : vcrown::paramInfos()) s[p.id] = pv (p.id);
    return s;
}
void VCrownProcessor::applySnapshot (const vcrown::Snapshot& s)
{
    for (auto& p : vcrown::paramInfos())
    {
        auto it = s.find (p.id); if (it == s.end()) continue;
        if (auto* par = apvts.getParameter (p.id))
            par->setValueNotifyingHost (par->convertTo0to1 ((float) it->second));
    }
}
void VCrownProcessor::pushUndo()
{
    undoStack.push_back (snapshot());
    if (undoStack.size() > 50) undoStack.erase (undoStack.begin());
    redoStack.clear();
}
bool VCrownProcessor::undo()
{
    if (undoStack.empty()) { readback = "UNDO 0"; return false; }
    redoStack.push_back (snapshot());
    applySnapshot (undoStack.back()); undoStack.pop_back();
    readback = "UNDO"; return true;
}
bool VCrownProcessor::redo()
{
    if (redoStack.empty()) { readback = "REDO 0"; return false; }
    undoStack.push_back (snapshot());
    applySnapshot (redoStack.back()); redoStack.pop_back();
    readback = "REDO"; return true;
}
void VCrownProcessor::toggleCompare()
{
    if (! slotsSeeded) { slotA = slotB = snapshot(); slotsSeeded = true; }
    if (activeSide == 0) { slotA = snapshot(); applySnapshot (slotB); activeSide = 1; }
    else { slotB = snapshot(); applySnapshot (slotA); activeSide = 0; }
    readback = activeSide == 0 ? "A" : "B";
}

String VCrownProcessor::executeCommand (const String& line)
{
    auto norm = vcrown::normalize (line.toStdString());
    if (manualMode) { readback = "MANUAL"; return readback; }
    if (norm == "use that key" && suggestion.valid)
    {
        pushUndo(); auto s = snapshot();
        s["key"] = suggestion.keyPc; s["scale"] = suggestion.scale; applySnapshot (s);
        readback = "KEY " + String (vcrown::fmtVal (*vcrown::findParam ("key"), suggestion.keyPc))
                 + " " + (suggestion.scale == 1 ? "MAJOR" : "MINOR");
        return readback;
    }
    auto s = snapshot(); auto before = s;
    auto r = vcrown::Brain::execute (line.toStdString(), s);
    if (r.special == vcrown::Special::undo) { undo(); return readback; }
    if (r.special == vcrown::Special::redo) { redo(); return readback; }
    if (r.special == vcrown::Special::compare) { toggleCompare(); return readback; }
    if (r.special == vcrown::Special::learn) { startLearn(); readback = ""; return readback; }
    if (r.changed) { undoStack.push_back (before); if (undoStack.size() > 50) undoStack.erase (undoStack.begin()); redoStack.clear(); applySnapshot (s); }
    readback = String (r.readback);
    return readback;
}

void VCrownProcessor::startLearn()
{
    learnSamples = 0; learnSumSq = learnPeak = learnLowSq = learnHighSq = 0; learnLp = 0;
    for (auto& h : learnHist) h = 0;
    learnReady = false; learnArmed = true; learned = false;
}

bool VCrownProcessor::servicePending()
{
    if (! learnReady.load()) return false;
    learnReady = false;
    if (learnNote.isNotEmpty()) { readback = learnNote; learnNote.clear(); return true; }
    pushUndo(); applySnapshot (learnLanding); learned = true;
    readback = "LEARNED";
    if (suggestion.valid)
        readback += "  |  KEY " + String (vcrown::fmtVal (*vcrown::findParam ("key"), suggestion.keyPc))
                  + (suggestion.scale == 1 ? " MAJOR" : " MINOR");
    return true;
}

// ---- biquad makers (RBJ) ----
void VCrownProcessor::makeHP (Biquad& b, double sr_, double f, double q)
{ double w=2*vcrown::kPi*f/sr_, a=std::sin(w)/(2*q), c=std::cos(w), a0=1+a;
  b.set(((1+c)/2)/a0, -(1+c)/a0, ((1+c)/2)/a0, -2*c/a0, (1-a)/a0); }
void VCrownProcessor::makeShelf (Biquad& b, double sr_, double f, double db, bool high)
{ double A=std::pow(10,db/40), w=2*vcrown::kPi*f/sr_, c=std::cos(w), s=std::sin(w);
  double al=s/2*std::sqrt(2.0), sq=2*std::sqrt(A)*al;
  if (high) { double a0=(A+1)-(A-1)*c+sq; b.set(A*((A+1)+(A-1)*c+sq)/a0, -2*A*((A-1)+(A+1)*c)/a0, A*((A+1)+(A-1)*c-sq)/a0, 2*((A-1)-(A+1)*c)/a0, ((A+1)-(A-1)*c-sq)/a0); }
  else { double a0=(A+1)+(A-1)*c+sq; b.set(A*((A+1)-(A-1)*c+sq)/a0, 2*A*((A-1)-(A+1)*c)/a0, A*((A+1)-(A-1)*c-sq)/a0, -2*((A-1)+(A+1)*c)/a0, ((A+1)+(A-1)*c-sq)/a0); } }
void VCrownProcessor::makeBell (Biquad& b, double sr_, double f, double db, double q)
{ double A=std::pow(10,db/40), w=2*vcrown::kPi*f/sr_, c=std::cos(w), al=std::sin(w)/(2*q), a0=1+al/A;
  b.set((1+al*A)/a0, -2*c/a0, (1-al*A)/a0, -2*c/a0, (1-al/A)/a0); }
void VCrownProcessor::makeBP (Biquad& b, double sr_, double f, double q)
{ double w=2*vcrown::kPi*f/sr_, c=std::cos(w), al=std::sin(w)/(2*q), a0=1+al;
  b.set(al/a0, 0, -al/a0, -2*c/a0, (1-al)/a0); }

void VCrownProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    detector.prepare (sr); shifter.prepare (sr);
    shifterTrack.prepare (sr, vcrown::PitchShifter::kTrackWindow,
                          vcrown::PitchShifter::kTrackCentre, true);
    monoBuf.assign ((size_t) jmax (8192, samplesPerBlock), 0.0f);
    trackBufL.assign ((size_t) jmax (8192, samplesPerBlock), 0.0f);
    trackBufR.assign ((size_t) jmax (8192, samplesPerBlock), 0.0f);
    fadeGainMix.assign ((size_t) jmax (8192, samplesPerBlock), 1.0f);
    fadeGainTrack.assign ((size_t) jmax (8192, samplesPerBlock), 0.0f);
    for (auto* b : {&hpL,&hpR,&deboxL,&deboxR,&lowL,&lowR,&midL,&midR,&highL,&highR,&airL,&airR,&dessBpL,&dessBpR}) b->reset();
    lastRumble=lastDebox=-1; lastLow=lastMid=lastHigh=lastAir=99;
    makeBP (dessBpL, sr, 7000, 0.9); makeBP (dessBpR, sr, 7000, 0.9);
    const int combLens[4] = {1116,1188,1277,1356};
    for (int i=0;i<4;++i){ combsL[i].buf.assign((size_t)(combLens[i]*sr/44100),0); combsR[i].buf.assign((size_t)((combLens[i]+23)*sr/44100),0); combsL[i].pos=combsR[i].pos=0; combsL[i].lp=combsR[i].lp=0; }
    apsL[0].buf.assign((size_t)(556*sr/44100),0); apsR[0].buf.assign((size_t)(579*sr/44100),0);
    apsL[1].buf.assign((size_t)(441*sr/44100),0); apsR[1].buf.assign((size_t)(464*sr/44100),0);
    delayL.assign ((size_t) sr * 2, 0); delayR.assign ((size_t) sr * 2, 0); delayPos = 0;
    limMix.prepare (128); limTrack.prepare (32);
    gateEnv=compEnv=rideEnv=fastEnv=slowEnv=dessEnv=0; gateGain=rideGain=1; wetLpL=wetLpR=0;
    // mode from restored state: snap fade, report that mode's latency
    fadeTarget = trackingMode() ? 1 : 0;
    fadePos = (double) fadeTarget; fadeInit = true;
    setLatencySamples (fadeTarget ? kTrackLatency : kLatency);
}

void VCrownProcessor::processLimiter (Limiter& lim, float inL, float inR, float ceiling,
                                      float atk, float rel, float& outL, float& outR)
{
    outL = lim.bufL[(size_t) lim.pos]; outR = lim.bufR[(size_t) lim.pos];
    lim.bufL[(size_t) lim.pos] = inL; lim.bufR[(size_t) lim.pos] = inR;
    lim.pos = (lim.pos + 1) % lim.lookahead;
    // inter-sample peak of the newest interval, once per sample;
    // sliding-window maximum over the lookahead
    auto cubicPeak = [] (float p0, float p1, float p2, float p3) {
        float peak = std::max (std::abs (p1), std::abs (p2));
        for (float t : { 0.25f, 0.5f, 0.75f })
        {
            float v = p1 + 0.5f * t * (p2 - p0 + t * (2*p0 - 5*p1 + 4*p2 - p3
                      + t * (3*(p1 - p2) + p3 - p0)));
            peak = std::max (peak, std::abs (v));
        }
        return peak;
    };
    float pk = jmax (cubicPeak (lim.histL[0], lim.histL[1], lim.histL[2], inL),
                     cubicPeak (lim.histR[0], lim.histR[1], lim.histR[2], inR)) * 1.20f;
    lim.histL[0] = lim.histL[1]; lim.histL[1] = lim.histL[2]; lim.histL[2] = inL;
    lim.histR[0] = lim.histR[1]; lim.histR[1] = lim.histR[2]; lim.histR[2] = inR;
    while (! lim.deque.empty() && lim.deque.back().second <= pk) lim.deque.pop_back();
    lim.deque.push_back ({ lim.count, pk });
    while (! lim.deque.empty() && lim.deque.front().first <= lim.count - lim.lookahead) lim.deque.pop_front();
    ++lim.count;
    float futurePeak = lim.deque.empty() ? 0.0f : lim.deque.front().second;
    float want = futurePeak > ceiling ? ceiling / futurePeak : 1.0f;
    // attack smoothed across the lookahead (instant gain steps ring
    // inter-sample peaks past the ceiling - bench suite 2)
    float coeff = want < lim.gain ? atk : rel;
    lim.gain += (want - lim.gain) * coeff;
    if (want < lim.gain && lim.gain - want > 0.002f) lim.gain = want + 0.002f; // never lag far
    outL *= lim.gain; outR *= lim.gain;
}

void VCrownProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    // TRACK/MIX switch: report new latency immediately so the host
    // realigns (wrappers marshal the notification to the message
    // thread); audio crossfades 10 ms below - no click
    {
        int target = trackingMode() ? 1 : 0;
        if (! fadeInit) { fadeTarget = target; fadePos = (double) target; fadeInit = true;
                          setLatencySamples (target ? kTrackLatency : kLatency); }
        else if (target != fadeTarget)
        {
            fadeTarget = target;
            setLatencySamples (target ? kTrackLatency : kLatency);
        }
    }
    if (pv ("bypass") > 0.5f) { fadePos = (double) fadeTarget; return; } // bit-identical, both modes
    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : L;
    if ((int) monoBuf.size() < n) monoBuf.assign ((size_t) n, 0.0f);

    const float inGain = dbToGain (pv ("input")), outGain = dbToGain (pv ("output"));
    // LEARN measures the RAW input, before trim/cleanup, so the landing
    // is the same from any starting knob state and repeat presses
    // converge instead of stacking (bench-proven failure, fixed).
    if (learnArmed.load())
    {
        for (int i = 0; i < n; ++i)
        {
            float m = 0.5f * (L[i] + R[i]);
            learnSumSq += (double) m * m; learnPeak = jmax (learnPeak, (double) std::abs (m));
            learnLp += 0.04f * (m - learnLp);
            learnLowSq += (double) learnLp * learnLp;
            float hi = m - learnLp; learnHighSq += (double) hi * hi;
        }
        learnSamples += n;
    }
    // coefficient refresh on change
    if (pv ("rumble") != lastRumble) { lastRumble = pv ("rumble"); makeHP (hpL, sr, lastRumble); makeHP (hpR, sr, lastRumble); }
    if (pv ("debox") != lastDebox) { lastDebox = pv ("debox"); double db = -9.0 * lastDebox / 100.0; makeBell (deboxL, sr, 350, db, 0.9); makeBell (deboxR, sr, 350, db, 0.9); }
    if (pv ("low") != lastLow) { lastLow = pv ("low"); makeShelf (lowL, sr, 150, lastLow, false); makeShelf (lowR, sr, 150, lastLow, false); }
    if (pv ("mid") != lastMid) { lastMid = pv ("mid"); makeBell (midL, sr, 1000, lastMid, 0.8); makeBell (midR, sr, 1000, lastMid, 0.8); }
    if (pv ("high") != lastHigh) { lastHigh = pv ("high"); makeShelf (highL, sr, 8000, lastHigh, true); makeShelf (highR, sr, 8000, lastHigh, true); }
    if (pv ("air") != lastAir) { lastAir = pv ("air"); makeShelf (airL, sr, 11000, lastAir * 0.8, true); makeShelf (airR, sr, 11000, lastAir * 0.8, true); }

    const bool cleanupOn = pv ("cleanupOn") > 0.5f, tuneOn = pv ("tuneOn") > 0.5f,
               toneOn = pv ("toneOn") > 0.5f, dynOn = pv ("dynOn") > 0.5f, spaceOn = pv ("spaceOn") > 0.5f;
    const float gateThresh = dbToGain (pv ("gate")), deessAmt = pv ("deess") / 100.0f;
    const float grit = pv ("grit"), compAmt = pv ("comp") / 100.0f;
    const float compThreshDb = -6.0f - 30.0f * compAmt, compRatio = 1.0f + 5.0f * compAmt;
    const float compMakeup = dbToGain (compAmt * 5.0);
    const float rideAmt = pv ("ride") / 100.0f, punchAmt = pv ("punch") / 100.0f;
    double bpm = 140.0;
    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) if (pos->getBpm()) bpm = *pos->getBpm();
    const int delaySamples = (int) std::min ((double) delayL.size() - 1, sr * 60.0 / bpm * 0.75); // dotted 1/8
    const float revMix = spaceOn ? pv ("reverb") / 100.0f * 0.6f : 0.0f;
    const float delMix = spaceOn ? pv ("delay") / 100.0f * 0.5f : 0.0f;
    const float width = pv ("width") / 100.0f;
    const float ceiling = dbToGain (-2.0); // sample weld; TP measured <= -0.95 in bench
    float blockInPeak = 0, blockOutPeak = 0, blockGr = 0, blockDessGr = 0;
    float blockDessGainMin = 1.0f;
    // envelope coefficients hoisted out of the sample loops: these were
    // exp()/log10() PER SAMPLE (gate x3, comp, ride x2, limiter) - a
    // real CPU tax on his 2017 Air, identical values, computed once
    const float gateDecay = (float) std::exp (-1.0 / (0.08 * sr));
    const float gateAtk = (float) (1.0 - std::exp (-1.0 / (0.003 * sr)));
    const float gateRel = (float) (1.0 - std::exp (-1.0 / (0.08 * sr)));
    const float compDecay = (float) std::exp (-1.0 / (0.12 * sr));
    const float compAvgCoeff = (float) (1.0 - std::exp (-1.0 / (0.6 * sr)));
    const float rideEnvCoeff = (float) (1.0 - std::exp (-1.0 / (0.4 * sr)));
    const float rideGainCoeff = (float) (1.0 - std::exp (-1.0 / (0.25 * sr)));
    const float fastDecay = (float) std::exp (-1.0 / (0.005 * sr));
    const float slowDecay = (float) std::exp (-1.0 / (0.08 * sr));
    const float limAtk = (float) (1.0 - std::exp (-1.0 / (0.0012 * sr)));
    const float limRel = (float) (1.0 - std::exp (-1.0 / (0.08 * sr)));

    // INPUT + CLEANUP (per sample), build mono for detector/learn
    for (int i = 0; i < n; ++i)
    {
        float l = L[i] * inGain, r = R[i] * inGain;
        // soft clip only when hot: transparent at normal levels
        auto soft = [] (float x) { float a = std::abs (x); return a <= 0.92f ? x : std::copysign (0.92f + 0.08f * std::tanh ((a - 0.92f) / 0.08f), x); };
        l = soft (l); r = soft (r);
        blockInPeak = jmax (blockInPeak, jmax (std::abs (l), std::abs (r)));
        if (cleanupOn)
        {
            l = deboxL.process (hpL.process (l)); r = deboxR.process (hpR.process (r));
            float mono = 0.5f * (l + r);
            float bp = 0.5f * (dessBpL.process (l) + dessBpR.process (r));
            dessEnv = jmax (std::abs (bp), dessEnv * 0.999f);
            float dessGain = 1.0f;
            if (dessEnv > 0.05f) dessGain = 1.0f - deessAmt * 0.7f * std::min (1.0f, (dessEnv - 0.05f) * 4.0f);
            blockDessGainMin = jmin (blockDessGainMin, dessGain); // dB once per block, not log10/sample
            // subtract the reduced sibilance band only - broadband duck
            // was eating ~1 LU at default (bench suite 2, Chili standard)
            l -= dessBpL.y1 * (1.0f - dessGain);
            r -= dessBpR.y1 * (1.0f - dessGain);
            gateEnv = jmax (std::abs (mono), gateEnv * gateDecay);
            float target = gateEnv > gateThresh ? 1.0f : 0.65f;
            float coeff = target > gateGain ? gateAtk : gateRel;
            gateGain += (target - gateGain) * coeff;
            l *= gateGain; r *= gateGain;
        }
        L[i] = l; R[i] = r; monoBuf[(size_t) i] = 0.5f * (l + r);
    }
    gateOpen01 = gateGain;

    // LEARN landing (stats accumulated on raw input above)
    if (learnArmed.load())
    {
        if (learnSamples >= (long) (3.0 * sr))
        {
            learnArmed = false;
            double rms = std::sqrt (learnSumSq / jmax (1L, learnSamples));
            if (rms < 0.002) { learnNote = "NO VOCAL"; }
            else
            {
                auto s = vcrown::defaultSnapshot(); // absolute landing, never stacks
                double rmsDb = 20 * std::log10 (rms);
                s["input"] = std::max (-12.0, std::min (12.0, -18.0 - rmsDb));
                double lowRatio = learnLowSq / jmax (1e-12, learnSumSq);
                s["debox"] = std::max (0.0, std::min (70.0, (lowRatio - 0.25) * 160.0));
                s["rumble"] = 70; s["gate"] = std::max (-60.0, std::min (-35.0, rmsDb - 22));
                s["deess"] = 30;
                double crest = 20 * std::log10 (learnPeak / jmax (1e-9, rms));
                s["comp"] = std::max (15.0, std::min (70.0, (crest - 8.0) * 6.0));
                s["ride"] = 35;
                double hiRatio = learnHighSq / jmax (1e-12, learnSumSq);
                s["high"] = hiRatio < 0.02 ? 3.0 : (hiRatio > 0.10 ? -1.5 : 1.0);
                s["air"] = hiRatio < 0.02 ? 5.0 : 2.0;
                s["tuneOn"] = 1; s["tuneAmount"] = 70; s["retune"] = 50; s["humanize"] = 30;
                s["reverb"] = 14; s["delay"] = 10; s["output"] = 0;
                s["tracking"] = pv ("tracking"); // LEARN never flips TRACK/MIX under him
                suggestion = vcrown::suggestKey (learnHist);
                learnLanding = s;
            }
            learnReady = true;
        }
    }

    // TUNE: detect, decide, shift (always through the delay line so
    // latency is constant and reported exactly)
    {
        const bool tracking = fadeTarget == 1;
        // MIX hop 512 (94 Hz updates, CPU); TRACK hop 256 - while
        // recording the correction must answer twice as fast
        bool fresh = detector.push (monoBuf.data(), n, tracking ? 256 : 512);
        double targetRatio = 1.0; double detMidi = -1, corrMidi = -1;
        if (detector.voiced())
        {
            detMidi = vcrown::hzToMidi (detector.hz());
            double tgt = vcrown::targetNote (detMidi, (int) pv ("key"), (int) pv ("scale"));
            double errCents = (tgt - detMidi) * 100.0;
            double dead = pv ("humanize") / 100.0 * 20.0; // cents left alone
            double applied = 0;
            if (std::abs (errCents) > dead)
                applied = (errCents - std::copysign (dead, errCents)) * pv ("tuneAmount") / 100.0;
            applied = std::max (-600.0, std::min (600.0, applied)); // +-6 st clamp
            if (tuneOn) targetRatio = std::pow (2.0, applied / 1200.0);
            corrMidi = detMidi + (tuneOn ? applied / 100.0 : 0.0);
            targetMidi = (float) tgt;
            if (learnArmed.load()) learnHist[((int) std::lround (detMidi) % 12 + 12) % 12] += 1.0;
        }
        else targetMidi = -1;
        double retuneMs = 300.0 * std::pow (5.0 / 300.0, pv ("retune") / 100.0);
        shifter.setRetuneMs (retuneMs);
        shifter.setTargetRatio (targetRatio);
        // TRACK retunes twice as fast (disclosed in manual): monitoring
        // through a lazy correction feels broken even when it is not
        shifterTrack.setRetuneMs (retuneMs * 0.5);
        shifterTrack.setTargetRatio (targetRatio);
        if (detector.voiced())
        {
            double p = sr / detector.hz();
            periodSmooth = periodSmooth > 0 ? periodSmooth + (p - periodSmooth) * 0.08 : p;
            shifterTrack.setPeriodSamples (periodSmooth);
            shifter.setPeriodSamples (periodSmooth);
        }
        // both tune paths run always; crossfade 10 ms on mode switch
        if ((int) trackBufL.size() < n) { trackBufL.assign ((size_t) n, 0.0f); trackBufR.assign ((size_t) n, 0.0f);
                                          fadeGainMix.assign ((size_t) n, 1.0f); fadeGainTrack.assign ((size_t) n, 0.0f); }
        std::copy (L, L + n, trackBufL.data());
        std::copy (R, R + n, trackBufR.data());
        shifter.process (L, R, n);
        shifterTrack.process (trackBufL.data(), trackBufR.data(), n);
        const double fadeStep = 1.0 / (0.010 * sr); // 10 ms
        for (int i = 0; i < n; ++i)
        {
            if (fadePos < fadeTarget) fadePos = std::min ((double) fadeTarget, fadePos + fadeStep);
            else if (fadePos > fadeTarget) fadePos = std::max ((double) fadeTarget, fadePos - fadeStep);
            float gT = (float) std::sin (fadePos * vcrown::kPi / 2.0);
            float gM = (float) std::cos (fadePos * vcrown::kPi / 2.0);
            fadeGainMix[(size_t) i] = gM; fadeGainTrack[(size_t) i] = gT;
            if (fadePos == 0.0) { /* MIX only, L/R already MIX */ }
            else if (fadePos == 1.0) { L[i] = trackBufL[(size_t) i]; R[i] = trackBufR[(size_t) i]; }
            else { L[i] = gM * L[i] + gT * trackBufL[(size_t) i];
                   R[i] = gM * R[i] + gT * trackBufR[(size_t) i]; }
        }
        detHz = (float) detector.hz(); detConf = detector.confidence();
        if (fresh || n >= 512)
        {
            PitchFrame f; f.detMidi = (float) detMidi; f.corrMidi = (float) corrMidi;
            f.conf = detector.confidence(); f.rms = detector.rms();
            if (! detector.voiced()) { f.detMidi = -1; f.corrMidi = -1; }
            int w = traceWrite.load(); trace[(size_t) w] = f; traceWrite = (w + 1) % kTraceSize;
        }
    }

    // TONE -> DYNAMICS -> SPACE -> OUTPUT ceiling
    for (int i = 0; i < n; ++i)
    {
        float l = L[i], r = R[i];
        if (toneOn)
        {
            l = airL.process (highL.process (midL.process (lowL.process (l))));
            r = airR.process (highR.process (midR.process (lowR.process (r))));
            if (grit > 0.01f)
            {
                float drive = 1.0f + grit * 0.9f;
                float mk = 1.0f / std::sqrt (drive);
                l = std::tanh (l * drive) * mk * 1.20f;
                r = std::tanh (r * drive) * mk * 1.20f;
            }
        }
        if (dynOn)
        {
            float mono = 0.5f * (l + r);
            float a = std::abs (mono);
            compEnv = jmax (a, compEnv * compDecay);
            float envDb = gainToDb (compEnv);
            float grDb = envDb > compThreshDb ? -(envDb - compThreshDb) * (1.0f - 1.0f / compRatio) : 0.0f;
            blockGr = jmin (blockGr, grDb);
            // auto makeup tracks average GR so the comp evens the vocal
            // without dropping its loudness (Chili standard: no jump
            // either way on insert)
            compGrAvgDb += (-grDb - compGrAvgDb) * compAvgCoeff;
            float makeupDb = std::min (9.0f, compGrAvgDb * 1.30f);
            float g = dbToGain (grDb + makeupDb);
            rideEnv += (a - rideEnv) * rideEnvCoeff;
            if (rideAmt > 0.01f && rideEnv > 0.003f)
            {
                float want = std::pow (10.0f, std::max (-9.0f, std::min (9.0f, -18.0f - gainToDb (rideEnv))) / 20.0f);
                float target = 1.0f + (want - 1.0f) * rideAmt;
                rideGain += (target - rideGain) * rideGainCoeff;
            }
            fastEnv = jmax (a, fastEnv * fastDecay);
            slowEnv = jmax (a, slowEnv * slowDecay);
            float punchGain = 1.0f + punchAmt * 0.5f * std::max (0.0f, fastEnv - slowEnv) * 4.0f;
            l *= g * rideGain * punchGain; r *= g * rideGain * punchGain;
        }
        if (spaceOn && (revMix > 0.001f || delMix > 0.001f))
        {
            float mono = 0.5f * (l + r);
            float revL = 0, revR = 0;
            for (int c = 0; c < 4; ++c) { revL += combsL[c].process (mono * 0.25f, 0.72f, 0.25f); revR += combsR[c].process (mono * 0.25f, 0.72f, 0.25f); }
            revL = apsL[1].process (apsL[0].process (revL * 0.25f));
            revR = apsR[1].process (apsR[0].process (revR * 0.25f));
            int readPos = delayPos - delaySamples; if (readPos < 0) readPos += (int) delayL.size();
            float dL = delayL[(size_t) readPos], dR = delayR[(size_t) readPos];
            wetLpL += 0.35f * (dL - wetLpL); wetLpR += 0.35f * (dR - wetLpR);
            delayL[(size_t) delayPos] = l + wetLpL * 0.25f;
            delayR[(size_t) delayPos] = r + wetLpR * 0.25f;
            delayPos = (delayPos + 1) % (int) delayL.size();
            float wetL = revL * revMix + dL * delMix;
            float wetR = revR * revMix + dR * delMix;
            float mid = 0.5f * (wetL + wetR), side = 0.5f * (wetL - wetR) * (0.4f + width * 1.2f);
            l += mid + side; r += mid - side;
        }
        l *= outGain; r *= outGain;
        // lookahead limiter, ceiling weld -2.0: MIX 128 / TRACK 32
        // lookahead, both fed always, outputs crossfade on switch
        float mixL, mixR, trkL, trkR;
        processLimiter (limMix, l, r, ceiling, limAtk, limRel, mixL, mixR);
        processLimiter (limTrack, l, r, ceiling, limAtk, limRel, trkL, trkR);
        float gM = fadeGainMix[(size_t) i], gT = fadeGainTrack[(size_t) i];
        float outL = gM * mixL + gT * trkL;
        float outR = gM * mixR + gT * trkR;
        // final weld: soft asymptote at ceiling (hard clamp rings
        // inter-sample peaks past it under abuse settings)
        auto weld = [&] (float x) {
            float ax = std::abs (x);
            if (ax <= ceiling) return x;
            float over = ax - ceiling;
            float y = ceiling + 0.06f * ceiling * (1.0f - std::exp (-over / (0.06f * ceiling)));
            return std::copysign (y, x);
        };
        outL = weld (outL); outR = weld (outR);
        L[i] = outL; R[i] = outR;
        blockOutPeak = jmax (blockOutPeak, jmax (std::abs (outL), std::abs (outR)));
    }
    inPeak = jmax (blockInPeak, inPeak * 0.92f); outPeak = jmax (blockOutPeak, outPeak * 0.92f);
    inPeakDb = gainToDb (inPeak); outPeakDb = gainToDb (outPeak);
    compGrDb = blockGr; deessGrDb = gainToDb (blockDessGainMin); (void) blockDessGr;
}

static String snapToString (const vcrown::Snapshot& s)
{ String out; for (auto& kv : s) out += String (kv.first) + "=" + String (kv.second, 6) + ";"; return out; }
static vcrown::Snapshot snapFromString (const String& str)
{ vcrown::Snapshot s = vcrown::defaultSnapshot();
  for (auto part : StringArray::fromTokens (str, ";", "")) { auto kv = StringArray::fromTokens (part, "=", ""); if (kv.size()==2) s[kv[0].toStdString()] = kv[1].getDoubleValue(); }
  return s; }

void VCrownProcessor::getStateInformation (MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("learned", learned, nullptr);
    state.setProperty ("tab", currentTab, nullptr);
    state.setProperty ("manual", manualMode, nullptr);
    state.setProperty ("side", activeSide, nullptr);
    state.setProperty ("slotA", snapToString (slotA), nullptr);
    state.setProperty ("slotB", snapToString (slotB), nullptr);
    String undoStr, redoStr;
    for (auto& s : undoStack) undoStr += snapToString (s) + "\n";
    for (auto& s : redoStack) redoStr += snapToString (s) + "\n";
    state.setProperty ("undo", undoStr, nullptr);
    state.setProperty ("redo", redoStr, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}
void VCrownProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        auto state = ValueTree::fromXml (*xml);
        if (state.isValid())
        {
            apvts.replaceState (state);
            learned = state.getProperty ("learned", false);
            currentTab = state.getProperty ("tab", 2);
            manualMode = state.getProperty ("manual", false);
            activeSide = state.getProperty ("side", 0);
            slotA = snapFromString (state.getProperty ("slotA", "").toString());
            slotB = snapFromString (state.getProperty ("slotB", "").toString());
            slotsSeeded = true;
            undoStack.clear(); redoStack.clear();
            for (auto line : StringArray::fromLines (state.getProperty ("undo", "").toString())) if (line.isNotEmpty()) undoStack.push_back (snapFromString (line));
            for (auto line : StringArray::fromLines (state.getProperty ("redo", "").toString())) if (line.isNotEmpty()) redoStack.push_back (snapFromString (line));
        }
    }
}

AudioProcessorEditor* VCrownProcessor::createEditor() { return new VCrownEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VCrownProcessor(); }
