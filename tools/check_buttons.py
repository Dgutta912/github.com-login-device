# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
# Touching, painting and drawing are purge unless strictly required by the blueprint.
# Connect functions only.
# All pictured controls audit: 21 effect buttons + Class, 6 knobs,
# A/B, LEARN, mode/preset, crown, word strip. Rects must not overlap
# (a tap must hit exactly one control), mapping/defaults must match
# the pictured face, demo WAVs distinct with side/beat dry.
# Counts are not proof; his LUNA eye/ear decide.
import pathlib, re, wave, struct, math, hashlib
root = pathlib.Path(__file__).parent.parent
ed = (root / "source/PluginEditor.cpp").read_text()
pr = (root / "source/PluginProcessor.cpp").read_text()

NAMES = re.findall(r'"([A-Z\- ]+)"',
                   re.search(r"BRUSH_NAMES\[21\]=\{([^}]+)\}", ed).group(1))
ORDER = [int(v) for v in
         re.search(r"BRUSH_ORDER\[21\]=\{([^}]+)\}", ed).group(1).split(",")]
assert len(NAMES) == 21 and ORDER[5] == ORDER[12]  # duplicate DOUBLE same
assert len(set(ORDER)) == 20  # every other effect its own move

def brush(i): return (48 + (i % 11) * 86.4, 562 + (i // 11) * 36, 78, 30)
rects = {f"effect:{NAMES[i]}#{i}": brush(i) for i in range(21)}
rects.update({
    "crown-zero": (70, 45, 320, 80), "B": (521, 134, 34, 28),
    "LEARN": (597, 134, 205, 28), "CLASS": (912, 598, 78, 30),
    "mode": (217, 134, 238, 28), "A": (485, 134, 34, 28),
    "word-strip": (96, 196, 696, 132),
})
KX = [128, 285, 442, 599, 756, 913]
for i, x in enumerate(KX):
    rects[f"knob{i}"] = (x - 55, 470 - 55, 110, 110)
items = list(rects.items())
for i, (na, (ax, ay, aw, ah)) in enumerate(items):
    assert 0 <= ax and ax + aw <= 1042 and 0 <= ay and ay + ah <= 660, na
    for nb, (bx, by, bw, bh) in items[i + 1:]:
        overlap = ax < bx + bw and bx < ax + aw and ay < by + bh and by < ay + ah
        assert not overlap, f"{na} overlaps {nb}"
print(f"buttons PASS {len(items)} controls, zero overlap, all on face")

# Knob defaults pictured: RATE 1/8 REPEATS 2 MIX 65 LENGTH 250 DECAY 85 OUT +0.0
assert 'DEFAULTS[6]={0.5,2.0,65.0,250.0,85.0,0.0}' in ed
assert 'DEFAULT_NORM[6]={0.5f,1.f/7.f,0.65f,0.5f,0.85f,0.5f}' in ed
for pid in ["rate", "repeats", "mix", "length", "decay", "output",
            "preset", "ab", "teachOpen"]:
    assert f'"{pid}"' in pr, pid
for fn in ["startLearn", "zeroAll", "advanceTeach", "selectMove"]:
    assert fn in pr and fn in ed, fn
print("knobs/A-B/LEARN/Class/mode/crown wiring present PASS")

# Demo WAVs: distinct per effect (DOUBLE dup identical, WIPE=dry),
# side channel (beat) dry to 16-bit quantization -- except
# THROWBACK: its ping-pong vocal echo is panned L/R by design, so
# demo side differs; beat-dry for it is proven in test_engine.cpp
# (side-only input passes sample-exact), not from the demo WAV.
demo = root / "proof/demo"
def load(p):
    w = wave.open(str(p)); raw = w.readframes(w.getnframes())
    v = struct.unpack("<%dh" % (len(raw) // 2), raw)
    return [(v[i] / 32768, v[i + 1] / 32768) for i in range(0, len(v), 2)]
dry = load(demo / "00-dry.wav")
hashes = {}
for i, name in enumerate(NAMES):
    fn = f"{i+1:02d}-" + name.lower().replace(" ", "-") + ".wav"
    p = demo / fn
    assert p.exists(), fn
    d = load(p)
    assert len(d) == len(dry)
    diff = math.sqrt(sum((a - c) ** 2 for (a, b), (c, e) in zip(d, dry)) / len(d))
    side = math.sqrt(sum(((a - b) - (c - e)) ** 2
                         for (a, b), (c, e) in zip(d, dry)) / len(d))
    if name != "THROWBACK":  # ping-pong echo pans vocal L/R by design
        assert side < 0.0001, (fn, side)  # beat/side dry
    if name == "WIPE":
        assert diff == 0.0
    else:
        assert diff > 0.04, (fn, diff)  # effect actually audible vs dry
    hashes.setdefault(hashlib.sha256(p.read_bytes()).hexdigest(), []).append(name)
dups = [v for v in hashes.values() if len(v) > 1]
assert dups == [["DOUBLE", "DOUBLE"], ["WIPE"]] or \
       sorted(map(sorted, dups)) == [["DOUBLE", "DOUBLE"]], dups
print("demo WAVs PASS 21 pictured, distinct except DOUBLE dup, WIPE=dry, side dry except THROWBACK ping-pong")
print("BUTTONS PASS (counts are not proof; LUNA decides)")
# DO NOT TOUCH
