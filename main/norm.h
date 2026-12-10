#pragma once
// Vibration norms and zones, plain C++ (no ESP-IDF): tools/test_reference.cpp checks every limit.
#include <cstdint>
#include <string>

#include "machine.h"

namespace norm {

// 0 = A, 1 = B, 2 = C, 3 = D. A value exactly at a limit belongs to the worse zone; so does a NaN.
inline int zone(float v, float ab, float bc, float cd) { return v < ab ? 0 : v < bc ? 1 : v < cd ? 2 : 3; }

// Vibration norm of the active pump (its passport): zone limits, mm/s RMS.
//   p1 / p2   ISO 10816-7 (rotodynamic pumps), category I (critical duty) / II (general),
//             limits by motor power up to and above 200 kW;
//   g1r g1f g2r g2f   ISO 10816-3 (= 20816-3), group 1 (> 300 kW) / 2 (15-300 kW),
//             rigid / flexible support (for gear and screw pumps: 10816-7 does not cover them);
//   auto      centrifugal and other: p2; gear and screw: g1r/g2r by kW;
//   u         a unit (not a pump): ISO 10816-1 by power, classes I / II / III; a rough guide;
//   set       the limits typed in the settings.
struct Norm { const char *name; float ab, bc, cd; };
inline Norm iso_norm(const std::string &code, uint8_t type, float kw) {
    std::string c = code.empty() ? "auto" : code;
    if (c == "auto") {
        bool displacement = type == machine::PUMP_GEAR || type == machine::PUMP_SCREW;
        c = displacement ? (kw > 300 ? "g1r" : "g2r") : "p2";
    }
    if (c == "u" && kw > 0) return kw <= 15 ? Norm{"10816-1 I", 0.71f, 1.8f, 4.5f} : kw <= 75 ? Norm{"10816-1 II", 1.12f, 2.8f, 7.1f} : Norm{"10816-1 III", 1.8f, 4.5f, 11.2f};
    const bool big = kw > 200;
    if (c == "p1") return big ? Norm{"10816-7 I >200kW", 3.5f, 5.0f, 7.6f} : Norm{"10816-7 I", 2.5f, 4.0f, 6.6f};
    if (c == "p2") return big ? Norm{"10816-7 II >200kW", 4.2f, 6.1f, 9.5f} : Norm{"10816-7 II", 3.2f, 5.1f, 8.5f};
    if (c == "g1r") return {"10816-3 G1 rigid", 2.3f, 4.5f, 7.1f};
    if (c == "g1f") return {"10816-3 G1 flexible", 3.5f, 7.1f, 11.0f};
    if (c == "g2r") return {"10816-3 G2 rigid", 1.4f, 2.8f, 4.5f};
    if (c == "g2f") return {"10816-3 G2 flexible", 2.3f, 4.5f, 7.1f};
    return {"", 0, 0, 0};          // "set": the settings
}

}  // namespace norm
