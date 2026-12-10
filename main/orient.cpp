#include "orient.h"

#include <cmath>

namespace orient {

Axes solve(const float g[3], int shaft_set, bool vertical_pump) {
    Axes o;
    float m = std::sqrt(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
    if (!(m > 0.6f && m < 1.4f)) return o;   // no steady gravity (the sensor is shaken or not running)
    int up = 0;
    for (int a = 1; a < 3; ++a)
        if (std::fabs(g[a]) > std::fabs(g[up])) up = a;
    o.known = true;
    o.up = int8_t(up);
    o.tilt = std::acos(std::fmin(1.0f, std::fabs(g[up]) / m)) * 57.29578f;
    int s;
    if (shaft_set >= 0 && shaft_set < 3) s = shaft_set;
    else if (vertical_pump) s = up;
    else s = up == 0 ? 1 : 0;           // the long side, unless it points up
    o.shaft = int8_t(s);
    o.vertical = s == up;
    if (o.vertical) {
        o.role[up] = A;
        bool first = true;
        for (int a = 0; a < 3; ++a)
            if (a != up) { o.role[a] = first ? H : H2; first = false; }
    } else {
        o.role[up] = V;
        o.role[s] = A;
        o.role[3 - up - s] = H;
    }
    return o;
}

const char *letter(int8_t role, bool en) {
    switch (role) {
    case V: return en ? "V" : "В";
    case H: return en ? "H" : "Г";
    case A: return en ? "A" : "О";
    case H2: return en ? "H2" : "Г2";
    default: return "";
    }
}
}  // namespace orient
