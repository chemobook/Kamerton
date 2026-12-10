// A sensor that hits its range or stops changing (main/sigcheck.h).
#include <vector>
#include "test.h"
#include "sigcheck.h"
using namespace sigcheck;

static std::vector<float> wave(float pk, float z = 1, float limit = 4) {
    std::vector<float> b(4096 * 3);
    for (int i = 0; i < 4096; ++i) {
        float n = (i * 7919 % 11) * 0.000122f, x = pk * sinf(i * 0.3f) + n;
        b[i * 3] = std::max(-limit, std::min(limit, x));
        b[i * 3 + 1] = n;
        b[i * 3 + 2] = z + n;
    }
    return b;
}
TEST("Sensor check: over the range is noticed, below it is not") {
    float lv = clip_level(4, 0.1221f);
    CHECK(!overloaded(wave(3.9f).data(), 4096, lv));
    CHECK(overloaded(wave(6).data(), 4096, lv));
    CHECK(!overloaded(wave(6, 1, 8).data(), 4096, clip_level(8, 0.2441f)));
    auto z = wave(0.1f);                                    // the axis with gravity: 3 g of vibration are enough
    for (int i = 0; i < 4096; ++i) z[i * 3 + 2] = std::min(4.f, 1 + 3.5f * sinf(i * 0.3f));
    CHECK(overloaded(z.data(), 4096, lv));
    auto one = wave(0.1f);
    one[300] = 4;                                           // a lone spike is not an overload
    CHECK(!overloaded(one.data(), 4096, lv));
    NEAR(clip_level(4, 0.12f), 3.853, 0.01);                // LIS3DSH: 16 bits end before the range does
    NEAR(clip_level(16, 0.73f), 15.68, 0.01);
    CHECK(!overloaded(wave(6).data(), 4096, clip_level(0, 0)));
}
TEST("Sensor check: a signal that stands still is not a measurement") {
    CHECK(!constant(wave(0).data(), 4096));                 // at rest: the noise
    std::vector<float> zero(4096 * 3, 0.0f);
    CHECK(constant(zero.data(), 4096));
    auto axis = wave(1);
    for (int i = 0; i < 4096; ++i) axis[i * 3 + 1] = 0.5f;  // one dead axis
    CHECK(constant(axis.data(), 4096));
}
TEST("Sensor check: the watch on the stream: alive at once, stuck after 2 s, no data counts too") {
    Watch w;
    int64_t t = 5000000;
    auto s = wave(0.1f);
    w.start(t);
    CHECK(!w.alive() && !w.stuck(t));
    for (int k = 0; k < 100; ++k) w.feed(&s[k * 48], 16, t += 10000);
    CHECK(w.alive() && !w.stuck(t));
    std::vector<float> still(48, 0.25f);
    for (int k = 0; k < 195; ++k) w.feed(still.data(), 16, t += 10000);
    CHECK(!w.stuck(t));
    for (int k = 0; k < 10; ++k) w.feed(still.data(), 16, t += 10000);
    CHECK(w.stuck(t));
    w.start(t);                                             // restarted, but still the same number
    for (int k = 0; k < 210; ++k) w.feed(still.data(), 16, t += 10000);
    CHECK(!w.alive() && w.stuck(t));
    w.start(t);
    CHECK(w.stuck(t + 2100000));                            // silence
}
