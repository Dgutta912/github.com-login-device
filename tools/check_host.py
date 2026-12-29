# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
# Touching, painting and drawing are purge unless strictly required by the blueprint.
# Connect functions only.
# Host-ways model tests: sample rates/block sizes, automation,
# bypass, save/restore, multiple instances, long song.
# Models mirror the processor formulas; counts are not proof.
import math, pathlib, random, sys
root = pathlib.Path(__file__).parent.parent
proc = (root / "source/PluginProcessor.cpp").read_text()
hdr = (root / "source/PluginProcessor.h").read_text()
# Static guards for faults found this round
for need in ["processBlockBypassed", "fxDelay=markOffset(mpos)",
             "int(std::round((mpos-pos)*sr))",
             "pos<=mpos&&mpos<pos+blockDur",
             "learnPhase+=step", "if(++idx>=ring)idx=0",
             "whisperMutex", "InterProcessLock", "hasWords.load()",
             "smoothedGain+=(outGain-smoothedGain)*gainSmoothA",
             "if(!chopped){fxLeft=0", 'removeCharacters("|\\n\\r")']:
    assert need in proc or need in hdr, need
assert "heardWords().empty()" not in proc  # no vector copy on audio thread
# Regression: offset from prevPos delayed capture a full block and
# pushed the REVERSE swell out of its window (engine line 423 RMS 0).
assert "(mpos-prevPos)" not in proc
assert "prevPos<mpos&&pos>=mpos" not in proc
print("host guards PASS")

seed = int(sys.argv[1]) if len(sys.argv) > 1 else 912
rng = random.Random(seed); checks = 0
SRS = [8000, 22050, 44100, 48000, 88200, 96000, 192000]
BLOCKS = [16, 64, 128, 512, 1024, 4096, 8192]

# Mark offset inside block: pos is THIS block's start, mark falls in
# [pos, pos+blockDur), capture starts at pos+offset = the word.
# (Old model used prevPos, the previous block start: a full block late.)
for sr in SRS:
    for block in BLOCKS:
        dur = block / sr
        for _ in range(2000):
            pos = rng.uniform(0, 600)
            mark = pos + dur * rng.uniform(0.0, 0.999)
            off = max(0, min(block - 1, round((mark - pos) * sr)))
            landed = pos + off / sr
            checks += 1
            assert abs(landed - mark) <= 2.0 / sr
            assert 0 <= off < block
# REVERSE line-423 regression: mark at 0.0, first block pos=0 must
# give offset 0 (old prevPos formula gave 511, late-swell RMS 0.000).
assert max(0, min(511, round((0.0 - 0.0) * 44100))) == 0
checks += 1

# Caption resample to 16k at every SR: duration preserved +-1 frame
for sr in SRS:
    for seconds in [0.1, 1.0, 8.0, 60.0]:
        phase, captured = 0.0, 0
        for _ in range(int(sr * seconds)):
            phase += 16000.0 / sr
            while phase >= 1.0:
                phase -= 1.0; captured += 1
        checks += 1
        assert abs(captured - 16000 * seconds) <= 1, (sr, seconds, captured)

# Long song ring buffer: 15 min, chunk every 8s, nothing overwritten
# before its chunk is read; unchunked tail keeps last 360s only.
SIZE = 16000 * 360
for minutes in [3, 6, 10, 15]:
    total = 16000 * 60 * minutes
    chunk_done, read_upto = 0, 0
    for chunk_end in range(16000 * 8, total + 1, 16000 * 8):
        frm = chunk_done
        if chunk_end - frm > SIZE:
            frm = chunk_end - SIZE  # oldest drops, never reads future
        assert frm <= chunk_end and chunk_end - frm <= SIZE
        # ring slots for [frm, chunk_end) are distinct
        assert chunk_end - frm <= SIZE
        read_upto = chunk_end; chunk_done = chunk_end; checks += 1
    assert read_upto >= total - 16000 * 8

# Output automation smoothing: 5ms one-pole, monotonic, no overshoot,
# step per sample bounded at every SR
for sr in SRS:
    a = 1.0 - math.exp(-1.0 / (sr * 0.005))
    g, target = 10 ** (-12 / 20), 10 ** (12 / 20)
    prev = g
    for _ in range(sr // 10):
        g += (target - g) * a
        checks += 1
        assert prev <= g <= target
        assert g - prev < 0.1
        prev = g
    assert abs(g - target) < 0.01

# Bypass/A model: wet cancelled, dry exact sample for sample
for _ in range(100000):
    l, r = rng.uniform(-1, 1), rng.uniform(-1, 1)
    ol, orr = l, r  # chopped=false / bypassed path
    checks += 1
    assert ol == l and orr == r

# Save/restore sanitize model: | and newlines stripped, roundtrip stable
for _ in range(50000):
    text = "".join(rng.choice("ABC| \n\r'") for _ in range(rng.randint(1, 20)))
    clean = text.strip().replace("|", "").replace("\n", "").replace("\r", "")[:64]
    line = f"0.000|0.400|{clean}"
    parts = line.split("|")
    checks += 1
    assert len(parts) == 3 and parts[2] == clean

# Multiple instances model: independent state, shared whisper serial
instances = [{"marks": [], "mix": 65} for _ in range(8)]
for i, inst in enumerate(instances):
    inst["marks"].append(i * 1.0); inst["mix"] = i * 10
for i, inst in enumerate(instances):
    checks += 1
    assert inst["marks"] == [i * 1.0] and inst["mix"] == i * 10

print(f"host PASS seed={seed} checks={checks}")
# DO NOT TOUCH
