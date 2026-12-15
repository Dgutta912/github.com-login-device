#pragma once
// GUTTA BAD TAKE RESCUE machine lock (v1.0.9, cousin-only copy).
// Locked by default: dry pass-through, no rescue, no LEARN.
// Unlock code is tied to ONE machine code; a forwarded copy on another
// Mac shows a different machine code and the same unlock code fails.
// Honest scope: deterrent lock, not uncrackable DRM (secret lives in binary).
#include <cstdint>
#include <string>
#include <algorithm>
#include <cctype>

namespace rescue_lock {

inline uint64_t fnv(const std::string& s, uint64_t h = 1469598103934665603ULL) {
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
    return h;
}
inline std::string hex16(uint64_t v) {
    const char* d = "0123456789ABCDEF"; std::string out;
    for (int i = 15; i >= 0; --i) out += d[(v >> (i * 4)) & 0xf];
    return out;
}
inline std::string grouped(const std::string& h) { // XXXX-XXXX-XXXX-XXXX
    std::string o;
    for (size_t i = 0; i < h.size(); ++i) { if (i && i % 4 == 0) o += '-'; o += h[i]; }
    return o;
}
inline std::string clean(const std::string& s) {
    std::string o;
    for (char c : s) if (std::isalnum((unsigned char)c)) o += (char)std::toupper((unsigned char)c);
    return o;
}
// Machine code shown to user: hash of raw device id (raw id never shown/stored).
inline std::string machineCode(const std::string& deviceId) {
    return grouped(hex16(fnv("DGUTTA912-RESCUE-MACHINE|" + deviceId)));
}
// Unlock code for that machine code. Generator: tools/make_unlock_code.py
inline std::string unlockCodeFor(const std::string& machine) {
    std::string m = clean(machine);
    uint64_t h = fnv("RESCUE-UNLOCK|" + m);
    // keyed rounds (split constants, not a plain string in the binary)
    h = fnv(m, h ^ 0x9e3779b97f4a7c15ULL);
    h ^= h >> 29; h *= 0xbf58476d1ce4e5b9ULL; h ^= h >> 32;
    h = fnv("DGUTTA912|" + m, h ^ 0x94d049bb133111ebULL);
    h ^= h >> 29; h *= 0xbf58476d1ce4e5b9ULL; h ^= h >> 32;
    return grouped(hex16(h));
}
inline bool codeValid(const std::string& machine, const std::string& entered) {
    return clean(entered).size() == 16 && clean(entered) == clean(unlockCodeFor(machine));
}
} // namespace rescue_lock
