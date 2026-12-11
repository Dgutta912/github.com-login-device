// GUTTA V-CROWN command brain: bounded phrase book, honest readback.
// Pure C++ (no JUCE) so the bench tests it directly. Operates on a
// snapshot map paramId -> value; caller applies + owns undo stack.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace vcrown
{
using Snapshot = std::map<std::string, double>;

struct ParamInfo { const char* id; const char* label; double lo, hi, def; const char* unit; int decimals; };
inline const std::vector<ParamInfo>& paramInfos()
{
    static const std::vector<ParamInfo> v = {
        {"input","INPUT",-24,24,0," dB",1},{"output","OUTPUT",-24,12,0," dB",1},
        {"bypass","BYPASS",0,1,0,"",0},
        {"tracking","TRACK",0,1,0,"",0}, // 1 = TRACK (record live), 0 = MIX (after)
        {"tuneOn","TUNE",0,1,1,"",0},{"tuneAmount","TUNE AMOUNT",0,100,70,"%",0},
        {"retune","RETUNE",0,100,50,"",0},{"humanize","HUMANIZE",0,100,30,"",0},
        {"key","KEY",0,11,0,"",0},{"scale","SCALE",0,2,0,"",0},
        {"cleanupOn","CLEANUP",0,1,1,"",0},{"rumble","RUMBLE",20,200,55," Hz",0},
        {"gate","GATE",-70,-10,-60," dB",0},{"deess","DE-ESS",0,100,25,"%",0},
        {"debox","DE-BOX",0,100,5,"%",0},
        {"toneOn","TONE",0,1,1,"",0},{"low","LOW",-15,15,0," dB",1},
        {"mid","MID",-15,15,0," dB",1},{"high","HIGH",-15,15,0," dB",1},
        {"grit","GRIT",0,10,0,"",1},{"air","AIR",0,10,2,"",1},
        {"dynOn","DYNAMICS",0,1,1,"",0},{"comp","COMP",0,100,8,"%",0},
        {"ride","RIDE",0,100,0,"%",0},{"punch","PUNCH",0,100,0,"%",0},
        {"spaceOn","SPACE",0,1,1,"",0},{"reverb","REVERB",0,100,12,"%",0},
        {"delay","DELAY",0,100,8,"%",0},{"width","WIDTH",0,100,50,"%",0},
    };
    return v;
}
inline const ParamInfo* findParam (const std::string& id)
{ for (auto& p : paramInfos()) if (id == p.id) return &p; return nullptr; }
inline Snapshot defaultSnapshot()
{ Snapshot s; for (auto& p : paramInfos()) s[p.id] = p.def; return s; }
inline std::string fmtVal (const ParamInfo& p, double v)
{
    char buf[64];
    if (p.id == std::string ("key")) { static const char* n[12]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"}; return n[((int)std::lround(v)%12+12)%12]; }
    if (p.id == std::string ("scale")) { static const char* n[3]={"Chromatic","Major","Minor"}; return n[std::max(0,std::min(2,(int)std::lround(v)))]; }
    if (p.hi == 1 && p.lo == 0) return v > 0.5 ? "ON" : "OFF";
    std::snprintf (buf, sizeof buf, p.lo < 0 ? "%+.*f%s" : "%.*f%s", p.decimals, v, p.unit);
    std::string s = buf;
    if (s.rfind ("+-0", 0) == 0) s.erase (1, 1); // never "+-0.0"
    return s;
}

enum class Special { none, learn, undo, redo, compare };
struct CommandResult {
    bool understood = false; bool changed = false;
    Special special = Special::none;
    std::string readback;
};

inline std::string normalize (std::string s)
{
    for (auto& c : s) c = (char) std::tolower ((unsigned char) c);
    std::string out; bool space = true;
    for (char c : s) {
        if (std::isalnum ((unsigned char) c) || c == '#') { out += c; space = false; }
        else if (!space) { out += ' '; space = true; }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    // strip filler
    for (const char* f : {"please ","make it ","make me ","give me ","i want ","can you ","turn the "})
        if (out.rfind (f, 0) == 0) out.erase (0, std::string (f).size());
    return out;
}

struct Brain {
    // Apply one normalized phrase. scale = modifier step multiplier.
    static bool applyOne (const std::string& raw, Snapshot& s, CommandResult& r)
    {
        std::string t = normalize (raw);
        double mul = 1.0;
        auto strip = [&](const char* p, double m){ std::string pre=p;
            if (t.rfind(pre,0)==0){ t.erase(0,pre.size()); mul=m; return true;} return false; };
        strip ("a little ", .5); strip ("slightly ", .5); strip ("a lot ", 2);
        strip ("way ", 2); strip ("super ", 2); strip ("much ", 1.6);
        if (t.size()>9 && t.substr(t.size()-9)==" a little"){ t.erase(t.size()-9); mul=.5; }
        if (t.size()>6 && t.substr(t.size()-6)==" a lot"){ t.erase(t.size()-6); mul=2; }

        std::vector<std::string> notes;
        auto set = [&](const char* id, double v){
            auto* p = findParam (id); double nv = std::max (p->lo, std::min (p->hi, v));
            double ov = s[id];
            if (std::abs (nv-ov) > 1e-9) { s[id]=nv; r.changed=true;
                notes.push_back (std::string(p->label)+" -> "+fmtVal(*p,nv)); (void)ov; }
        };
        auto add = [&](const char* id, double d){ set (id, s[id] + d*mul); };
        auto is = [&](std::initializer_list<const char*> xs){ for(auto x:xs) if(t==x) return true; return false; };

        // explicit number: "tune 80", "reverb 30", "comp 40"...
        {
            auto sp = t.rfind (' ');
            if (sp != std::string::npos) {
                std::string word = t.substr (0, sp), num = t.substr (sp+1);
                bool digits = !num.empty() && std::all_of(num.begin(),num.end(),[](char c){return std::isdigit((unsigned char)c);});
                static const std::map<std::string,const char*> numMap = {
                    {"tune","tuneAmount"},{"reverb","reverb"},{"echo","delay"},{"delay","delay"},
                    {"comp","comp"},{"gate","gate"},{"grit","grit"},{"air","air"},{"ride","ride"},
                    {"punch","punch"},{"width","width"},{"deess","deess"},{"humanize","humanize"}};
                auto it = numMap.find (word);
                if (digits && it != numMap.end()) { set (it->second, std::stod (num)); r.understood=true; }
            }
        }
        if (r.understood) { join (r, notes); return true; }

        if (is({"set me up","learn","do your thing","fix my vocal","make me sound right"})) { r.special=Special::learn; r.understood=true; r.readback=""; return true; }
        if (is({"undo"})) { r.special=Special::undo; r.understood=true; return true; }
        if (is({"redo"})) { r.special=Special::redo; r.understood=true; return true; }
        if (is({"compare","a b","flip it"})) { r.special=Special::compare; r.understood=true; return true; }
        if (is({"bypass","turn it off"})) set ("bypass", s["bypass"]>0.5?0:1);
        else if (is({"track mode","tracking mode","record mode","tracking"})) set ("tracking", 1);
        else if (is({"mix mode","mixing mode"})) set ("tracking", 0);
        else if (is({"reset","start clean","start over"})) { auto d=defaultSnapshot(); for(auto&p:paramInfos()) set(p.id,d[p.id]); }
        else if (is({"trap vocal","trap"})) { set("tuneOn",1);set("tuneAmount",100);set("retune",90);set("humanize",0);set("comp",55);set("high",3);set("air",5);set("reverb",18);set("delay",14);set("deess",35); }
        else if (is({"smooth vocal","smooth","rnb vocal"})) { set("tuneOn",1);set("tuneAmount",60);set("retune",25);set("humanize",55);set("comp",40);set("mid",1.5);set("high",1.5);set("grit",0);set("reverb",22);set("delay",10); }
        else if (is({"big stage","stadium","huge"})) { set("reverb",45);set("delay",30);set("width",85);set("comp",45);set("air",6); }
        else if (is({"bedroom","small room","dry vocal"})) { set("reverb",6);set("delay",4);set("width",30);set("gate",-48);set("debox",35); }
        else if (is({"more tune","tune more","autotune more"})) { set("tuneOn",1); add("tuneAmount",20); }
        else if (is({"less tune","tune less"})) add ("tuneAmount",-20);
        else if (is({"hard tune","robot","t pain","full autotune"})) { set("tuneOn",1);set("tuneAmount",100);set("retune",95);set("humanize",0); }
        else if (is({"natural tune","gentle tune"})) { set("tuneOn",1);set("tuneAmount",55);set("retune",20);set("humanize",60); }
        else if (is({"tune off","autotune off","no tune"})) set ("tuneOn",0);
        else if (is({"tune on","autotune on"})) set ("tuneOn",1);
        else if (is({"chromatic"})) set ("scale",0);
        else if (is({"major"})) set ("scale",1);
        else if (is({"minor"})) set ("scale",2);
        else if (is({"clean it up","cleanup","clean up"})) { set("cleanupOn",1);add("deess",15);add("debox",15);add("rumble",20); }
        else if (is({"less noise","kill the noise","quiet room"})) { set("cleanupOn",1);add("gate",8); }
        else if (is({"more gate"})) add ("gate",8);
        else if (is({"less gate","open the gate"})) add ("gate",-8);
        else if (is({"tame the s","less s","deess more","harsh s"})) add ("deess",20);
        else if (is({"less boxy","boxy"})) add ("debox",20);
        else if (is({"cut the rumble","less rumble","rumble"})) add ("rumble",30);
        else if (is({"brighter","bright","more bright","sparkle"})) { add("high",2.5); add("air",1.5); }
        else if (is({"darker","dark","less bright"})) { add("high",-2.5); add("air",-1.5); }
        else if (is({"more bass","more low","fatter"})) add ("low",2.5);
        else if (is({"less bass","less low","thinner"})) add ("low",-2.5);
        else if (is({"more body","fuller"})) { add("low",1.5); add("mid",1.5); }
        else if (is({"more grit","grittier","dirty","more dirt"})) add ("grit",2);
        else if (is({"cleaner tone","less grit","clean tone"})) add ("grit",-2);
        else if (is({"more air","airy"})) add ("air",2);
        else if (is({"less air"})) add ("air",-2);
        else if (is({"more comp","squeeze it","compress more"})) add ("comp",20);
        else if (is({"less comp","open it up"})) add ("comp",-20);
        else if (is({"even it out","level me","ride it"})) add ("ride",25);
        else if (is({"more punch","punchier"})) add ("punch",25);
        else if (is({"softer","gentler"})) { add("punch",-25); add("comp",-10); }
        else if (is({"more reverb","more verb","wetter"})) add ("reverb",15);
        else if (is({"less reverb","less verb","drier"})) { add("reverb",-15); add("delay",-8); }
        else if (is({"more echo","more delay"})) add ("delay",15);
        else if (is({"less echo","less delay"})) add ("delay",-15);
        else if (is({"wider","more width"})) add ("width",20);
        else if (is({"narrower"})) add ("width",-20);
        else if (is({"louder","turn me up","up"})) add ("output",2);
        else if (is({"quieter","turn me down","down"})) add ("output",-2);
        else if (is({"delay","echo"})) add ("delay",15);
        else if (is({"reverb","verb"})) add ("reverb",15);
        else if (t.rfind ("key of ",0)==0 || t.rfind ("key ",0)==0) {
            std::string k = t.substr (t.find ("key ")+4);
            if (k.rfind("of ",0)==0) k.erase(0,3);
            int scale = -1;
            if (k.size()>6 && k.substr(k.size()-6)==" minor"){ scale=2; k.erase(k.size()-6); }
            if (k.size()>6 && k.substr(k.size()-6)==" major"){ scale=1; k.erase(k.size()-6); }
            static const std::map<std::string,int> keys={{"c",0},{"c#",1},{"db",1},{"d",2},{"d#",3},{"eb",3},{"e",4},{"f",5},{"f#",6},{"gb",6},{"g",7},{"g#",8},{"ab",8},{"a",9},{"a#",10},{"bb",10},{"b",11}};
            auto it=keys.find(k);
            if (it==keys.end()) return false;
            set("key",it->second); if(scale>=0) set("scale",scale); else if(s["scale"]==0) set("scale",2);
        }
        else
        {
            // Natural-phrase fallback (his LUNA video 2026-12-10:
            // "large vox man voice with delay" got silence). Keyword
            // scan composes moves; no keywords = honest refusal.
            auto has = [&](const char* w){
                return (" " + t + " ").find (std::string (" ") + w + " ") != std::string::npos; };
            bool vox = has ("vox") || has ("vocal") || has ("vocals") || has ("voice");
            bool any = false;
            if ((has ("large") || has ("big") || has ("huge") || has ("massive")) && vox)
            { add ("comp",15); add ("low",1.5); add ("mid",1.0); any = true; }
            if (has ("man") || has ("male") || has ("deep"))
            { add ("low",2.0); add ("high",-1.0); any = true; }
            if (has ("delay") || has ("echo")) { add ("delay",15); any = true; }
            if (has ("reverb") || has ("verb")) { add ("reverb",15); any = true; }
            if (has ("bright")) { add ("high",2.5); add ("air",1.5); any = true; }
            if (has ("dark")) { add ("high",-2.5); add ("air",-1.5); any = true; }
            if (has ("tune") || has ("autotune")) { set ("tuneOn",1); add ("tuneAmount",20); any = true; }
            if (! any) return false;
        }
        r.understood = true;
        join (r, notes);
        if (notes.empty()) r.readback = "--";
        return true;
    }
    static void join (CommandResult& r, const std::vector<std::string>& notes)
    {
        for (size_t i=0;i<notes.size();++i){ if(i) r.readback += "  |  "; r.readback += notes[i]; }
    }
    // Full line: split on " and ", partial success stays honest.
    static CommandResult execute (const std::string& line, Snapshot& s)
    {
        CommandResult total; std::vector<std::string> parts; std::string cur=line;
        size_t pos;
        while (true) { size_t a = cur.find (" and "), w = cur.find (" with ");
                       size_t cut = std::min (a, w);
                       if (cut == std::string::npos) break;
                       parts.push_back (cur.substr (0, cut)); cur.erase (0, cut + (cut == a ? 5 : 6)); }
        parts.push_back (cur);
        std::vector<std::string> unknown;
        for (auto& part : parts) {
            CommandResult r;
            if (applyOne (part, s, r)) {
                total.understood = true; total.changed |= r.changed;
                if (r.special != Special::none) total.special = r.special;
                if (!r.readback.empty()) { if(!total.readback.empty()) total.readback += "  |  "; total.readback += r.readback; }
            } else unknown.push_back (normalize (part));
        }
        if (!unknown.empty()) {
            std::string u = "don't know '";
            for (size_t i=0;i<unknown.size();++i){ if(i)u+=", "; u+=unknown[i]; }
            u += "'";
            total.readback = total.readback.empty() ? u : total.readback + "  |  " + u;
        }
        return total;
    }
};
} // namespace vcrown
