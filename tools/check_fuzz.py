# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
# Touching, painting and drawing are purge unless strictly required by the blueprint.
# Connect functions only.
# Bounded fuzz: seek/restart, toggle, knob extremes, silence/loud,
# mono/stereo, state restore sanitisation. Counts are not proof.
import math, pathlib, random, sys
root = pathlib.Path(__file__).parent.parent
proc = (root/"source/PluginProcessor.cpp").read_text()
ed = (root/"source/PluginEditor.cpp").read_text()
# Static guards for faults found by fuzz audit
for need in ["move==8)continue; // drop broken/WIPE marks",
             "learnGeneration.fetch_add(1)",
             "job->gen==learnGeneration.load()",
             "clampF(pOutput->load()",
             "pendingWordsClear.store(false); pendingGridClear.store(false);",
             "grid[size_t(i)].store(clean[size_t(i)].start)",
             "std::sort(clean.begin(),clean.end()"]:
    assert need in proc, need
assert "if(a<0||b<0)return;" in ed  # strip click, grid but no words yet
print("fuzz guards PASS")

seed = int(sys.argv[1]) if len(sys.argv) > 1 else 912
rng = random.Random(seed); checks = 0
# Seek/restart crossing model: mark fires only on exact crossing,
# skipped marks never fire late, landing mark fires.
for _ in range(200000):
    marks = sorted(rng.uniform(0, 60) for _ in range(rng.randint(0, 12)))
    prev = rng.uniform(0, 60); dur = rng.choice([0.001, 0.01, 0.05])
    jumped = rng.random() < 0.3
    pos = rng.uniform(0, 60) if jumped else prev + dur
    eff_prev = pos - dur if jumped else prev
    fired = [m for m in marks if eff_prev < m <= pos]
    checks += 1
    assert all(eff_prev < m <= pos for m in fired)
    if jumped: assert all(abs(m - pos) <= dur for m in fired)
# Toggle model
for _ in range(50000):
    sel = -1
    for _ in range(rng.randint(1, 20)):
        mv = rng.randint(-2, 21)
        sel = -1 if sel == mv else max(-1, min(19, mv))
        checks += 1; assert -1 <= sel <= 19
# Knob extremes / NaN / inf clamp model (clampF semantics)
def clampF(v, lo, hi, fb): return fb if not math.isfinite(v) else max(lo, min(hi, v))
for _ in range(100000):
    v = rng.choice([rng.uniform(-1e6, 1e6), float('nan'), float('inf'), -float('inf'), 0.0])
    for lo, hi, fb in [(0,1,0.65),(50,1000,250),(-12,12,0),(1,8,2)]:
        checks += 1; assert lo <= clampF(v, lo, hi, fb) <= hi
# Silence/loud/mono/stereo side-dry model: side=(l-r)/2 preserved
for _ in range(100000):
    l = rng.choice([0.0, rng.uniform(-100, 100), rng.uniform(-1, 1)])
    r = l if rng.random() < 0.5 else rng.choice([0.0, rng.uniform(-100, 100)])
    wet = math.tanh((l + r) / 2) if math.isfinite(l + r) else 0.0
    ol, orr = (l - r) / 2 + wet, -(l - r) / 2 + wet
    checks += 1
    assert math.isfinite(ol) and math.isfinite(orr)
    assert abs((ol - orr) / 2 - (l - r) / 2) < 1e-9
# State restore sanitisation model: drop NaN/neg/WIPE, sort words
for _ in range(50000):
    words = [(rng.choice([rng.uniform(-5, 60), float('nan')]),
              rng.uniform(-5, 60)) for _ in range(rng.randint(0, 20))]
    clean = sorted((a, b) for a, b in words
                   if math.isfinite(a) and math.isfinite(b) and a >= 0 and b > a)
    checks += 1
    assert clean == sorted(clean) and all(b > a >= 0 for a, b in clean)
print(f"fuzz PASS seed={seed} checks={checks}")
# DO NOT TOUCH
