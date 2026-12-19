#pragma once
// MERGED bundle hand-to-hand helpers (own plugins only, local temp
// file, no audio leaves the machine). One JSON object shared by the
// set; every publisher MERGES into the existing object and preserves
// fields it does not own (pressureOrig/origCrest/origRel/genre/
// tempo...), so publish order can never erase a brother's read.
// Freshness/fingerprint guards stay with each consumer.
#include <juce_audio_processors/juce_audio_processors.h>
#include "SmartEarTempoKey.h"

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
    // v1.0.21 (Precise copy): 6hr freshness, fingerprint guards unchanged.
    return ts > 0 && now - ts <= 21600.0 && now - ts >= -60.0;
}
// Load existing object (or a fresh one) for merge-publish.
inline juce::var loadForPublish(juce::DynamicObject*& obj)
{
    juce::var v;
    auto f = file();
    if (f.existsAsFile()) v = juce::JSON::parse(f.loadFileAsString());
    if (!v.isObject()) v = juce::var(new juce::DynamicObject());
    obj = v.getDynamicObject();
    obj->setProperty("v", 1);
    return v;
}
inline void save(const juce::var& v) { file().replaceWithText(juce::JSON::toString(v)); }

// Tempo/key fields (chainfix3 V3 integration list). tempoSrc/tempoTs
// are separate from top-level src/ts: genre/orig publishers must not
// make a stale tempo read look fresh or vice versa.
inline void setTempo(juce::DynamicObject* obj, const gutta::TempoKey& tk,
                     const char* src)
{
    obj->setProperty("bpm", (double)tk.bpm);
    obj->setProperty("displayBpm", tk.displayBpm);
    obj->setProperty("altBpm", (double)tk.altBpm);
    juce::Array<juce::var> fam;
    for (int i = 0; i < tk.familyN && i < 6; ++i) fam.add((double)tk.family[i]);
    obj->setProperty("family", fam);
    obj->setProperty("bpmUnsure", tk.bpmUnsure);
    obj->setProperty("memberUnsure", tk.memberUnsure);
    obj->setProperty("bpmConf01", (double)tk.bpmConf01);
    obj->setProperty("memberConf01", (double)tk.memberConf01);
    obj->setProperty("keyRoot", tk.keyRoot);
    obj->setProperty("keyMinor", tk.minor);
    obj->setProperty("minor", tk.minor);
    obj->setProperty("altRoot", tk.altRoot);
    obj->setProperty("altMinor", tk.altMinor);
    obj->setProperty("keyUnsure", tk.keyUnsure);
    obj->setProperty("keyConf01", (double)tk.keyConf01);
    obj->setProperty("captureSec", (double)tk.captureSec);
    obj->setProperty("detectorVersion", 3);
    obj->setProperty("tempoSrc", src);
    obj->setProperty("tempoTs", nowSec());
    obj->setProperty("bpmWords", juce::String(tk.words()));
}
// Read a publisher tempo read for reconcileTempoKey(). Caller
// supplies fingerprintOk from its own song-identity guard.
inline gutta::TempoKeyHandshake readTempo(bool fingerprintOk)
{
    gutta::TempoKeyHandshake hs;
    auto f = file();
    if (!f.existsAsFile()) return hs;
    auto v = juce::JSON::parse(f.loadFileAsString());
    if (!v.isObject()) return hs;
    if ((int)v.getProperty("detectorVersion", 0) != 3) return hs;
    hs.present = true;
    hs.fingerprintOk = fingerprintOk;
    hs.ts = (double)v.getProperty("tempoTs", 0.0);
    hs.src = v.getProperty("tempoSrc", "").toString().toStdString();
    auto& r = hs.read;
    r.bpm = (float)(double)v.getProperty("bpm", 0.0);
    r.displayBpm = (int)v.getProperty("displayBpm", 0);
    r.altBpm = (float)(double)v.getProperty("altBpm", 0.0);
    if (auto* fam = v.getProperty("family", {}).getArray())
        for (int i = 0; i < fam->size() && i < 6; ++i)
            r.family[r.familyN++] = (float)(double)(*fam)[i];
    r.bpmUnsure = (bool)v.getProperty("bpmUnsure", true);
    r.memberUnsure = (bool)v.getProperty("memberUnsure", true);
    r.bpmConf01 = (float)(double)v.getProperty("bpmConf01", 0.0);
    r.memberConf01 = (float)(double)v.getProperty("memberConf01", 0.0);
    r.keyRoot = (int)v.getProperty("keyRoot", -1);
    r.minor = (bool)v.getProperty("keyMinor", true);
    r.altRoot = (int)v.getProperty("altRoot", -1);
    r.altMinor = (bool)v.getProperty("altMinor", true);
    r.keyUnsure = (bool)v.getProperty("keyUnsure", true);
    r.keyConf01 = (float)(double)v.getProperty("keyConf01", 0.0);
    r.captureSec = (float)(double)v.getProperty("captureSec", 0.0);
    r.detectorVersion = 3;
    r.valid = r.bpm > 20.0f && r.displayBpm > 0;
    return hs;
}

} // namespace gutta_hs
