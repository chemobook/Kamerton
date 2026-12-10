// Directions from gravity (main/orient.cpp): which sensor axis is V, H, A however the device lies.
#include "test.h"
#include "orient.h"
using namespace orient;

TEST("Orient: flat on a horizontal pump, screen up: Z vertical, X along the shaft") {
    float g[3] = {0.02f, -0.01f, 0.99f};
    Axes o = solve(g, SHAFT_AUTO, false);
    CHECK(o.known && o.up == 2 && o.shaft == 0 && !o.vertical);
    CHECK(o.role[2] == V && o.role[0] == A && o.role[1] == H);
    CHECK(o.tilt < 3);
}
TEST("Orient: on its side, the sign of gravity does not matter") {
    float g[3] = {0.0f, -1.0f, 0.05f};
    Axes o = solve(g, SHAFT_AUTO, false);
    CHECK(o.up == 1 && o.role[1] == V && o.role[0] == A && o.role[2] == H);
}
TEST("Orient: standing on its end, the shaft goes to Y") {
    float g[3] = {0.98f, 0.0f, 0.1f};
    Axes o = solve(g, SHAFT_AUTO, false);
    CHECK(o.up == 0 && o.shaft == 1 && o.role[0] == V && o.role[1] == A && o.role[2] == H);
}
TEST("Orient: vertical pump, the shaft is the vertical, two horizontals") {
    float g[3] = {0.0f, 0.0f, -1.0f};
    Axes o = solve(g, SHAFT_AUTO, true);
    CHECK(o.vertical && o.shaft == 2 && o.role[2] == A && o.role[0] == H && o.role[1] == H2);
}
TEST("Orient: the user's shaft wins, also when it is the vertical") {
    float g[3] = {0.0f, 0.0f, 1.0f};
    Axes o = solve(g, 1, false);
    CHECK(o.shaft == 1 && o.role[1] == A && o.role[0] == H && o.role[2] == V);
    o = solve(g, 2, false);
    CHECK(o.vertical && o.role[2] == A);
    CHECK(next_shaft(0) == 1 && next_shaft(2) == 0 && next_shaft(-1) == 0);
}
TEST("Orient: tilt is measured, no gravity means unknown") {
    float g[3] = {0.0f, 0.6f, 0.75f};   // about 39 degrees
    Axes o = solve(g, SHAFT_AUTO, false);
    CHECK(o.known && o.up == 2 && o.tilt > 35 && o.tilt < 42);
    float z[3] = {0.0f, 0.0f, 0.0f};
    CHECK(!solve(z, SHAFT_AUTO, false).known);
    float big[3] = {2.0f, 0.0f, 0.0f};
    CHECK(!solve(big, SHAFT_AUTO, false).known);
}
TEST("Orient: every role once, radial ones marked") {
    for (int up = 0; up < 3; ++up)
        for (int sh = 0; sh < 4; ++sh)
            for (bool vp : {false, true}) {
                float g[3] = {0, 0, 0};
                g[up] = 1;
                Axes o = solve(g, sh, vp);
                int count[4] = {0, 0, 0, 0};
                for (int a = 0; a < 3; ++a) ++count[o.role[a]];
                CHECK(count[A] == 1);
                CHECK(count[V] + count[H] + count[H2] == 2);
                CHECK(!radial(A) && radial(V) && radial(H) && radial(H2));
            }
    CHECK(std::string(letter(V, false)) == "В" && std::string(letter(H2, true)) == "H2");
}
