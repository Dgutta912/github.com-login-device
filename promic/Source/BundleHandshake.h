#pragma once
// HANDSHAKE v2 (2026-12-19, smart P0): one connected body.
// Owner namespaces only: rescue/precise/pressure/boss/timer/tempo,
// each {ts, fp{low,high,mud,side,crest}, ...own fields}. Nobody
// writes another owner's group or top-level genre/origRel. Precise
// is sole genre publisher. Atomic locked publish (InterProcessLock
// + temp+rename), per-group ts (seconds), freshness 3600s, finite
// sanity, fingerprint present+match mandatory (absent = solo).
// ZERO/preset/new LEARN retracts own group. Byte-identical in every
// plugin that uses it. Local temp file only, no audio leaves machine.
#include <juce_audio_processors/juce_audio_processors.h>
#include "SmartEarTempoKey.h"
#include <cmath>

namespace gutta_hs {

inline juce::File file()
{
    return juce::File::getSpecialLocation(juce::File::tempDirectory)
               .getChildFile("gutta-bundle-handshake.json");
}
inline double nowSec() { return juce::Time::currentTimeMillis() / 1000.0; }
inline bool fresh(double ts, double now = -1)
{
    if (now < 0) now = nowSec();
    return ts > 0 && now - ts <= 3600.0 && now - ts >= -60.0;
}
inline bool finiteNum(double x) { return std::isfinite(x); }

// Song fingerprint: canonical-capture ratios. All fields must be
// present+finite; match tolerances tight (same song start/middle/
// gain, wrong song rejected). crest in dB, others ratios 0..1-ish.
struct Fingerprint { double low=-1, high=-1, mud=-1, side=-1, crest=0; bool present=false; };
inline juce::var fpVar(const Fingerprint& f)
{
    auto* o = new juce::DynamicObject();
    o->setProperty("low", f.low); o->setProperty("high", f.high);
    o->setProperty("mud", f.mud); o->setProperty("side", f.side);
    o->setProperty("crest", f.crest);
    return juce::var(o);
}
inline Fingerprint fpFrom(const juce::var& group)
{
    Fingerprint f;
    if (!group.isObject()) return f;
    auto fp = group.getProperty("fp", {});
    if (!fp.isObject()) return f;
    f.low = (double)fp.getProperty("low", -1.0);
    f.high = (double)fp.getProperty("high", -1.0);
    f.mud = (double)fp.getProperty("mud", -1.0);
    f.side = (double)fp.getProperty("side", -1.0);
    f.crest = (double)fp.getProperty("crest", 0.0);
    f.present = finiteNum(f.low) && finiteNum(f.high) && finiteNum(f.mud)
             && finiteNum(f.side) && finiteNum(f.crest)
             && f.low >= 0 && f.high >= 0 && f.mud >= 0 && f.side >= 0;
    return f;
}
inline bool fpMatch(const Fingerprint& a, const Fingerprint& b)
{
    if (!a.present || !b.present) return false;
    return std::abs(a.low - b.low) <= 0.06 && std::abs(a.high - b.high) <= 0.06
        && std::abs(a.mud - b.mud) <= 0.06 && std::abs(a.side - b.side) <= 0.08
        && std::abs(a.crest - b.crest) <= 2.5;
}

namespace detail {
inline juce::InterProcessLock& lock()
{
    static juce::InterProcessLock l("gutta-bundle-handshake-v2");
    return l;
}
struct Guard {
    bool ok = false;
    Guard() { ok = lock().enter(2000); }
    ~Guard() { if (ok) lock().exit(); }
};
inline juce::var loadRoot()
{
    juce::var v;
    auto f = file();
    if (f.existsAsFile()) v = juce::JSON::parse(f.loadFileAsString());
    if (!v.isObject() || (int)v.getProperty("v", 0) != 2)
        v = juce::var(new juce::DynamicObject());
    v.getDynamicObject()->setProperty("v", 2);
    return v;
}
inline void saveRoot(const juce::var& v)
{
    auto f = file();
    auto tmp = f.getSiblingFile("gutta-bundle-handshake."
        + juce::String(juce::Random::getSystemRandom().nextInt64()) + ".tmp");
    if (tmp.replaceWithText(juce::JSON::toString(v)))
        tmp.moveFileTo(f);
    tmp.deleteFile();
}
} // namespace detail

// Publish own group atomically. fields: DynamicObject of own fields
// (fp included via fpVar). ts stamped here. Other groups preserved.
inline void publishGroup(const char* owner, juce::DynamicObject* fields)
{
    if (fields == nullptr) return;
    fields->setProperty("ts", nowSec());
    detail::Guard g; if (!g.ok) return;
    auto root = detail::loadRoot();
    root.getDynamicObject()->setProperty(owner, juce::var(fields));
    detail::saveRoot(root);
}
// ZERO/preset/new-LEARN: tombstone own group so brothers go solo.
inline void retractGroup(const char* owner)
{
    auto* o = new juce::DynamicObject();
    o->setProperty("ts", nowSec());
    o->setProperty("retracted", true);
    detail::Guard g; if (!g.ok) return;
    auto root = detail::loadRoot();
    root.getDynamicObject()->setProperty(owner, juce::var(o));
    detail::saveRoot(root);
}
// Read a group; returns void var unless present, fresh, not retracted.
inline juce::var readGroup(const char* owner)
{
    auto f = file();
    if (!f.existsAsFile()) return {};
    auto v = juce::JSON::parse(f.loadFileAsString());
    if (!v.isObject() || (int)v.getProperty("v", 0) != 2) return {};
    auto g = v.getProperty(owner, {});
    if (!g.isObject()) return {};
    if ((bool)g.getProperty("retracted", false)) return {};
    if (!fresh((double)g.getProperty("ts", 0.0))) return {};
    return g;
}

// Tempo: sole "tempo" namespace, final reads only, with confidence+fp.
inline void setTempo(const gutta::TempoKey& tk, const char* src,
                     const Fingerprint& fp = {})
{
    if (!tk.valid) return; // never publish provisional/unsure-invalid
    auto* o = new juce::DynamicObject();
    o->setProperty("bpm", (double)tk.bpm);
    o->setProperty("displayBpm", tk.displayBpm);
    o->setProperty("altBpm", (double)tk.altBpm);
    juce::Array<juce::var> fam;
    for (int i = 0; i < tk.familyN && i < 6; ++i) fam.add((double)tk.family[i]);
    o->setProperty("family", fam);
    o->setProperty("bpmUnsure", tk.bpmUnsure);
    o->setProperty("memberUnsure", tk.memberUnsure);
    o->setProperty("bpmConf01", (double)tk.bpmConf01);
    o->setProperty("memberConf01", (double)tk.memberConf01);
    o->setProperty("keyRoot", tk.keyRoot);
    o->setProperty("keyMinor", tk.minor);
    o->setProperty("altRoot", tk.altRoot);
    o->setProperty("altMinor", tk.altMinor);
    o->setProperty("keyUnsure", tk.keyUnsure);
    o->setProperty("keyConf01", (double)tk.keyConf01);
    o->setProperty("captureSec", (double)tk.captureSec);
    o->setProperty("detectorVersion", 3);
    o->setProperty("src", src);
    if (fp.present) o->setProperty("fp", fpVar(fp));
    o->setProperty("bpmWords", juce::String(tk.words()));
    publishGroup("tempo", o);
}
inline gutta::TempoKeyHandshake readTempo(bool fingerprintOk)
{
    gutta::TempoKeyHandshake hs;
    auto g = readGroup("tempo");
    if (!g.isObject()) return hs;
    if ((int)g.getProperty("detectorVersion", 0) != 3) return hs;
    hs.present = true;
    hs.fingerprintOk = fingerprintOk;
    hs.ts = (double)g.getProperty("ts", 0.0);
    hs.src = g.getProperty("src", "").toString().toStdString();
    auto& r = hs.read;
    r.bpm = (float)(double)g.getProperty("bpm", 0.0);
    r.displayBpm = (int)g.getProperty("displayBpm", 0);
    r.altBpm = (float)(double)g.getProperty("altBpm", 0.0);
    if (auto* fam = g.getProperty("family", {}).getArray())
        for (int i = 0; i < fam->size() && i < 6; ++i)
            r.family[r.familyN++] = (float)(double)(*fam)[i];
    r.bpmUnsure = (bool)g.getProperty("bpmUnsure", true);
    r.memberUnsure = (bool)g.getProperty("memberUnsure", true);
    r.bpmConf01 = (float)(double)g.getProperty("bpmConf01", 0.0);
    r.memberConf01 = (float)(double)g.getProperty("memberConf01", 0.0);
    r.keyRoot = (int)g.getProperty("keyRoot", -1);
    r.minor = (bool)g.getProperty("keyMinor", true);
    r.altRoot = (int)g.getProperty("altRoot", -1);
    r.altMinor = (bool)g.getProperty("altMinor", true);
    r.keyUnsure = (bool)g.getProperty("keyUnsure", true);
    r.keyConf01 = (float)(double)g.getProperty("keyConf01", 0.0);
    r.captureSec = (float)(double)g.getProperty("captureSec", 0.0);
    r.detectorVersion = 3;
    r.valid = finiteNum(r.bpm) && r.bpm > 20.0f && r.displayBpm > 0;
    if (!r.valid) hs.present = false;
    return hs;
}

} // namespace gutta_hs
