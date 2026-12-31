// The colour scale of the stick's sound graphs (main/snd_scale.h): follows a loud room, leaves a quiet one cool.
#include "snd_scale.h"
#include "test.h"
using namespace snd_scale;

static Hist fill(float base, float spread, float peak, int n = 58) {
    Hist h;
    for (int i = 0; i < n; ++i) h.add(base + spread * i / (n - 1));
    if (peak > 0) h.add(peak);
    return h;
}
TEST("Sound scale: a quiet room keeps the old range, never red") {
    Range r = range(fill(24, 16, 0));   // 24..40 dB
    CHECK(r.hi >= FLOOR_HI);
    CHECK(pos(40, r) < .5f);
}
TEST("Sound scale: a vacuum cleaner (62..75, one band at 89) is not red over the whole picture") {
    Range r = range(fill(62, 13, 89));
    CHECK(r.lo >= 60.f && r.lo <= 64.f);
    CHECK(r.hi >= 89.f && r.hi <= 95.f);
    CHECK(pos(70, r) < .5f);     // the general noise is cool
    CHECK(pos(89, r) > .8f);     // the band that stands out is warm
}
TEST("Sound scale: a machine at 105 dB follows it up") {
    Range r = range(fill(92, 13, 110));
    CHECK(r.lo >= 90.f);
    CHECK(pos(97, r) < .5f);
    CHECK(pos(110, r) > .6f);
}
TEST("Sound scale: no data gives the floor range; the span is never below the minimum") {
    Hist e; Range r = range(e);
    CHECK(r.lo == LO_MIN && r.hi == FLOOR_HI);
    Range f = range(fill(100, 1, 0));
    CHECK(f.hi - f.lo >= MIN_SPAN);
}
TEST("Sound scale: follows slowly, takes the first value at once") {
    Range a = follow({0, 0}, {60, 90});
    CHECK(a.lo == 60 && a.hi == 90);
    Range b = follow(a, {30, 70});
    CHECK(b.lo > 30 && b.lo < 60 && b.hi < 90 && b.hi > 70);
}
TEST("Sound scale: bars keep 20..80 for ordinary levels and slide up for loud ones") {
    CHECK(bar_top(70) == 80 && bar_bottom(bar_top(70)) == 20);
    CHECK(bar_top(105) == 110 && bar_bottom(110) == 50);
    CHECK(bar_top(89) == 100);
}
