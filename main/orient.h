#pragma once
// Measurement directions from gravity. ISO 10816 / 20816 name the directions on a bearing:
// vertical (V), horizontal (H) and axial along the shaft (A); a vertical machine has two
// horizontal radial ones (H, H2) and its axial one is vertical.
// Gravity tells which sensor axis is vertical however the device lies; which of the other two
// runs along the shaft gravity cannot tell: the user says it (a button), the default is the long
// side of the device (sensor X on the stick, the Cardputer and the external sensor's mark).
#include <cstdint>

namespace orient {

enum Role : int8_t { NONE = -1, V = 0, H = 1, A = 2, H2 = 3 };
constexpr int SHAFT_AUTO = 3;     // settings: 0..2 a sensor axis, 3 automatic

struct Axes {
    bool known = false;     // gravity seen (|g| near 1 g): roles below are valid
    int8_t role[3] = {NONE, NONE, NONE};
    int8_t up = -1;         // sensor axis nearest the vertical
    int8_t shaft = -1;      // sensor axis taken as the shaft
    bool vertical = false;  // the shaft is vertical (vertical pump or the user's choice)
    float tilt = 0;         // degrees between the "up" axis and the vertical
};

// g: mean acceleration per sensor axis, g; shaft_set: settings value; vertical_pump: from the pump passport.
Axes solve(const float g[3], int shaft_set, bool vertical_pump);
// Radial (not axial) role: these are the ones the ISO zone is judged by.
inline bool radial(int8_t r) { return r == V || r == H || r == H2; }
// The next shaft choice after `current` (a sensor axis): X -> Y -> Z -> X.
inline int next_shaft(int current) { return current < 0 ? 0 : (current + 1) % 3; }
const char *letter(int8_t role, bool en);   // В Г О Г2 / V H A H2, "" for NONE
}  // namespace orient
