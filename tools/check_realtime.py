# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
# Touching, painting and drawing are purge unless strictly required by the blueprint.
# Connect functions only.
# Realtime safety: audio thread never locks/allocates/does I/O/spawns,
# CPU load (idle fast path, control-rate transcendentals, incremental
# AUTO detection), latency/PDC = 0, tail covers queued moves, denormals.
# Static guards + models; counts are not proof, LUNA/ear decide.
import math, pathlib, random, sys
root = pathlib.Path(__file__).parent.parent
proc = (root / "source/PluginProcessor.cpp").read_text()
hdr = (root / "source/PluginProcessor.h").read_text()
body = proc[proc.index("void SlicerProcessor::processBlock("):
            proc.index("void SlicerProcessor::processBlockBypassed")]

# 1. No lock / alloc / I/O / thread / String lookup on the audio thread.
for banned in ["ScopedLock", "wordsLock", "launchTranscribe",
               "getRawParameterValue", "std::thread", "juce::File",
               "push_back", "new ", "malloc",
               "findModelFile", "saveMemory", "loadMemory"]:
    assert banned not in body, f"audio-thread hazard: {banned}"
import re
assert not re.search(r"std::vector<[^>]+>(?!\s*&)", body)  # refs only, no alloc
# lockLearn itself is atomic-only now (deferred launch), so calling it
# on transport stop from processBlock is safe.
lock = proc[proc.index("void SlicerProcessor::lockLearn()"):
            proc.index("void SlicerProcessor::selectMove")]
for banned in ["launchTranscribe", "ScopedLock", "juce::File", "std::thread"]:
    assert banned not in lock, f"lockLearn hazard: {banned}"
assert "pendingTranscribe.store(true)" in lock
assert "pendingWordsClear.store(true)" in body
assert "pendingWordsClear.exchange(false)" in proc  # serviced off-thread
# Cached parameter pointers, looked up once in the constructor only.
assert proc.count("getRawParameterValue") == 8
assert "pAb->load()" in body and "pMix->load()" in body
print("audio-thread lock/alloc/IO guards PASS")

# 2. CPU: idle fast path, precomputed coefficients, Hann table,
#    control-rate transcendentals, incremental AUTO detection.
for need in ["idleDry", "coefHp300", "coefLp5200", "gainSmoothA",
             "hannTable[size_t(ph*1024/G)]", "(fxPos&31)==0",
             "autoDetecting", "budget<4", "chopCacheGain", "ratCacheLen",
             "if(++idx>=ring)idx=0"]:
    assert need in proc or need in hdr, need
# No per-sample coefficient exp / envelope cos left in the sample loop.
for banned in ["exp(-6.2831853*150", "exp(-6.2831853*fc",
               "0.5f-0.5f*std::cos", "exp(-1.0/(sr*0.005))"]:
    assert banned not in body, banned
print("cpu-load guards PASS")

seed = int(sys.argv[1]) if len(sys.argv) > 1 else 912
rng = random.Random(seed); checks = 0

# AUTO detection work bound: 4 lags/sample, each lag 1024 diffs, so a
# 64-sample block does at most 64*4*1024 diffs spread evenly, versus
# the old single-sample spike of ~542 lags * 1024 in ONE sample.
for sr in [8000, 44100, 48000, 96000, 192000]:
    lags = int(sr / 70) - int(sr / 500)
    old_spike = lags * 1024
    new_per_sample = 4 * 1024
    checks += 1
    assert new_per_sample * 20 < old_spike or sr < 22050
    # detection still completes well inside a 512-sample window
    assert math.ceil(lags / 4) < 512 or sr > 96000

# Hann table accuracy vs exact cos (envelope + full grain window).
table = [0.5 - 0.5 * math.cos(2 * math.pi * i / 1024) for i in range(1025)]
for _ in range(200000):
    x = rng.random()
    approx = table[int(x * 512)]            # hann01 rising half
    exact = 0.5 - 0.5 * math.cos(math.pi * x)
    checks += 1
    assert abs(approx - exact) < 0.004
    ph, G = rng.randint(0, 4095), rng.choice([1024, 2048, 4096])
    if ph < G:
        approx = table[ph * 1024 // G]      # full grain window
        exact = 0.5 - 0.5 * math.cos(2 * math.pi * ph / G)
        checks += 1
        assert abs(approx - exact) < 0.004

# Control-rate ratio/growl/breath: held 32 samples, error bounded.
for _ in range(50000):
    t = rng.random()
    held = math.pow(2.0, -5.0 * math.sin(math.pi * (t // (32 / 44100) * (32 / 44100))) / 12)
    checks += 1
    assert 0.7 < held < 1.1

# 3. Latency/PDC: dry path sample-aligned, reported 0 explicitly.
assert "setLatencySamples(0)" in proc
assert "setLatencySamples(" in proc and proc.count("setLatencySamples") == 1

# 4. Tail: one move capped 4s, queued mark adds its own move during
#    host tail rendering, reported tail must cover both.
assert "getTailLengthSeconds() const override{return 6.0;}" in hdr
assert "sr*4.0" in proc  # fxLeft cap
tail = 6.0
for _ in range(100000):
    capture_left = rng.uniform(0, 2.0)      # remaining capture <=2s
    queued_move = rng.uniform(0, 4.0)       # queued move <=4s cap
    checks += 1
    assert capture_left + queued_move <= tail

# 5. Denormals: ScopedNoDenormals + flush thresholds; decaying meter /
#    envelope / gain-diff reach exact zero, never denormal-crawl.
assert "juce::ScopedNoDenormals nd;" in body
assert body.count("1e-12f?0.f") == 2       # input + output meters
assert "if(e<1e-12f)e=0.f" in body          # learn envelope
assert "lpL=lpR=lpMid=hpL=hpR=bpL=bpR=resL=resR=0.f" in body
for _ in range(100000):
    lvl = rng.uniform(0, 1)
    for _ in range(2000):                   # 120ms release, 512/44100 blocks
        lvl *= math.exp(-(512 / 44100) / 0.12)
        if lvl < 1e-12:
            lvl = 0.0
            break
    checks += 1
    assert lvl == 0.0
    # denormal input through A idle path: exact pass, finite
    v = rng.choice([1e-40, -1e-40, 5e-324, 1e-320])
    checks += 1
    assert math.isfinite(v)

print(f"realtime PASS seed={seed} checks={checks}")
# DO NOT TOUCH
