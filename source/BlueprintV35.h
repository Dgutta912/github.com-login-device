// NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
// Connect functions only. Pictured pixels only. No drawing, no overlays.
//
// MASTER AI — SINGLE SOURCE OF TRUTH.
// Face plate 33079_0_ahur.jpg (1344x756), 6 pictured sections, plate
// prints v3.2. No assistant face or name anywhere on this plate.
// DSP keeps the v3.5 wiring numbers/sections where the 33079 plate has
// a pictured control for them; v3.5-only controls with no pictured
// knob on 33079 (Bass, Transient Attack/Sustain) stay wired underneath
// at their v3.5 defaults, host-automatable, no editor control drawn.
// Registered mismatches (DSP = v3.5 number, plate print unchanged):
// Mid -0.8 vs +1.2 printed, Hi Cut 16.2k vs 18.2k, Air 39 vs 35,
// Mono 128 vs 120 Hz. Makeup +3.2 and Ceiling knob are pictured on
// 33079 and wired. Toggles not pictured on 33079 are removed.
#pragma once
namespace bp {
// Modules: 0 header, 1 AI Calibration, 2 EQ, 3 Dynamics, 4 Drive,
// 5 Width, 6 Limiter, 7 Transient (underneath, no pictured section).
// Width (5) and Limiter (6) never cross-wired.
struct Dial {
    const char* id; const char* name; int module;
    float lo, hi, def;
    float skew;
    float faceValue;
    float cx, cy, r;
    bool horizontal;
    bool pictured;
};
inline constexpr Dial kDials[] = {
 // id          name                 mod  lo      hi     def     skew  face    cx    cy    r   horiz pictured
 {"input",     "Input Gain",         0, -12.f,   12.f,   0.f,    1.f,  0.f,    937, 113, 16, false, true},
 {"output",    "Output Gain",        0, -12.f,   12.f,   0.f,    1.f,  0.f,   1059, 113, 16, false, true},
 {"match",     "AI Match",           1,   0.f,  100.f,  85.f,    1.f, 85.f,    134, 522, 30, false, true},
 {"intensity", "Intensity",          1,   0.f,  100.f,  68.f,    1.f, 68.f,    216, 522, 30, false, true},
 {"lowcut",    "Low Cut",            2,  10.f,  200.f,  32.f,  0.5f, 32.f,    318, 605, 20, false, true},
 {"bass",      "Bass",               2,  -6.f,    6.f,   1.2f,   1.f,  1.2f,     0,   0,  0, false, false},
 {"mid",       "Mid",                2,  -6.f,    6.f,  -0.8f,   1.f,  1.2f,    374, 605, 20, false, true},
 {"hicut",     "Hi Cut",             2, 8000.f,20000.f,16200.f, 0.7f,18200.f,  431, 605, 20, false, true},
 {"threshold", "Threshold",          3, -40.f,    0.f, -16.2f,   1.f,-16.2f,   531, 522, 30, false, true},
 {"ratio",     "Ratio",              3,   1.f,   10.f,   2.1f,  0.6f,  2.1f,    614, 522, 30, false, true},
 {"attack",    "Attack",             3,   0.1f, 200.f,  25.f,  0.4f, 25.f,    515, 605, 20, false, true},
 {"release",   "Release",            3,  10.f, 1000.f, 180.f,  0.5f,180.f,    573, 605, 20, false, true},
 {"makeup",    "Makeup",             3,  -6.f,   12.f,   3.2f,   1.f,  3.2f,    629, 605, 20, false, true},
 {"drive",     "Drive",              4,   0.f,  100.f,  24.f,    1.f, 24.f,    731, 522, 30, false, true},
 {"air",       "Air Excite",         4,   0.f,  100.f,  39.f,    1.f, 35.f,    731, 605, 20, false, true},
 {"mix",       "Mix",                4,   0.f,  100.f,  40.f,    1.f, 40.f,    806, 605, 20, false, true},
 {"width",     "Width",              5,   0.f,   88.f,  44.f,    1.f, 44.f,    965, 527, 12, true,  true},
 {"mono",      "Mono Crossover",     5,  20.f,  500.f, 128.f,  0.5f,120.f,    929, 605, 20, false, true},
 {"balance",   "Mid/Side Balance",   5,-100.f,  100.f,   0.f,    1.f,  0.f,   1011, 605, 20, false, true},
 {"ceiling",   "Ceiling",            6,  -6.f,    0.f,  -1.0f,   1.f, -1.0f,  1144, 522, 34, false, true},
 {"limthr",    "Limiter Threshold",  6, -12.f,    0.f,  -4.2f,   1.f, -4.2f,  1110, 605, 20, false, true},
 {"limrel",    "Limiter Release",    6,  10.f, 1000.f, 120.f,  0.5f,120.f,   1171, 605, 20, false, true},
 {"softclip",  "Soft Clip",          6,   0.f,  100.f,  18.f,    1.f, 18.f,   1226, 605, 20, false, true},
 {"transient", "Transient",          7,   0.f,  100.f,  64.f,    1.f, 64.f,      0,   0,  0, false, false},
 {"tattack",   "Transient Attack",   7,  -6.f,    6.f,   2.2f,   1.f,  2.2f,     0,   0,  0, false, false},
 {"tsustain",  "Transient Sustain",  7,  -6.f,    6.f,  -1.0f,   1.f, -1.0f,     0,   0,  0, false, false},
};
struct Toggle { const char* id; const char* name; int module; bool def;
                float x, y, w, h; bool picturedOn; };
inline constexpr Toggle kToggles[] = {
 {"learning", "Learning Active",     0, true,   355,  98, 150, 28, true },
 {"training", "Training Commercial", 1, true,   100, 633, 155, 26, true },
 {"tape",     "Tube/Tape",           4, false,  788, 508,  52, 26, false},
};
// Pictured readouts on 33079 (static pictured pixels; analysis underneath).
inline constexpr float kLearnedStart   = 0.78f;  // 78% LEARNED pictured
inline constexpr float kCrestDb        = 11.8f;
inline constexpr float kCorrelation    = 0.86f;  // Phase +0.86 pictured
inline constexpr float kSpectralMatch  = 82.f;
inline constexpr float kAnomalies      = 46.f;
inline constexpr float kLufsTarget     = -14.f;
inline constexpr float kLearnSeconds   = 5.f;
// std::strcmp is not constexpr in C++17 (Mac/clang libc++ rejects it in
// a constant expression), so compare by hand.
constexpr bool idEq(const char* a, const char* b) {
    while (*a != '\0' && *a == *b) { ++a; ++b; }
    return *a == *b;
}
constexpr const Dial* find(const char* id) {
    for (auto& d : kDials) if (idEq(d.id, id)) return &d;
    return nullptr;
}
inline constexpr float kMatchNode     = find("match")->def;     // 85
inline constexpr float kIntensityNode = find("intensity")->def; // 68
inline constexpr float kWidthUnity    = find("width")->def;     // 44 of 88
inline constexpr float kCeilingNode   = find("ceiling")->def;   // -1.0 dBTP
} // namespace bp
// DO NOT TOUCH
