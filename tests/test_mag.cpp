// Magnetometer maths (main/mag_calc.h): zero point, field, DC or AC, mains frequency, the solenoid verdict.
#include <cmath>
#include <random>

#include "mag_calc.h"
#include "test.h"

namespace {
constexpr double FS = 200.0;

// Feeds `secs` of a field: earth (0.1, -0.53, 0.12 G) + a coil's DC (dc) + its AC (amp at hz, along Y) + noise.
magcalc::Result run(magcalc::Analyzer &an, double t0, double secs, double dc, double amp, double hz, double rate = FS, double noise = 0.004) {
    std::mt19937 rng(7);
    std::normal_distribution<double> n(0, noise);
    int N = int(secs * rate);
    for (int i = 0; i < N; ++i) {
        double t = t0 + i / rate;
        float v[3] = {float(0.10 + dc + n(rng)), float(-0.53 + amp * std::sin(2 * M_PI * hz * t) + n(rng)), float(0.12 + n(rng))};
        an.push(v, int64_t(t * 1e6));
    }
    return an.result();
}
}  // namespace

TEST("mag: the zero point is taken in the first second, then the earth's field is gone") {
    magcalc::Analyzer an;
    an.reset();
    magcalc::Result r = run(an, 0, 0.5, 0, 0, 0);
    CHECK(an.zeroing());
    CHECK(!r.valid || r.field == 0);
    r = run(an, 0.5, 2.0, 0, 0, 0);
    CHECK(!an.zeroing());
    CHECK(r.valid);
    CHECK(r.field < 0.02);                        // earth removed: only noise left
    CHECK(r.field < cfg::MAG_NO_FIELD_GS);
}

TEST("mag: a DC field of 2.1 G reads 2.1 G, type constant, no frequency") {
    magcalc::Analyzer an;
    an.reset();
    run(an, 0, 1.2, 0, 0, 0);
    magcalc::Result r = run(an, 1.2, 1.5, 2.1, 0, 0);
    NEAR(r.field, 2.1, 0.05);
    NEAR(r.x, 2.1, 0.05);
    CHECK(!r.ac_type);
    CHECK(r.hz == 0);
}

TEST("mag: 50 Hz and 60 Hz AC fields are found, with the right size (RMS)") {
    for (double hz : {50.0, 60.0}) {
        magcalc::Analyzer an;
        an.reset();
        run(an, 0, 1.2, 0, 0, 0);
        magcalc::Result r = run(an, 1.2, 2.0, 0, 3.0, hz);
        CHECK(r.ac_type);
        NEAR(r.hz, hz, 1.0);
        NEAR(r.field, 3.0 / std::sqrt(2.0), 0.15);   // RMS of a sine of 3 G amplitude
    }
}

TEST("mag: a slow drift or 120 Hz-ish noise is not mains") {
    magcalc::Analyzer an;
    an.reset();
    run(an, 0, 1.2, 0, 0, 0);
    magcalc::Result r = run(an, 1.2, 2.0, 0, 2.0, 12.0);   // 12 Hz
    CHECK(!r.ac_type);
    CHECK(r.hz == 0);
    NEAR(r.field, 2.0 / std::sqrt(2.0), 0.15);
}

TEST("mag: a small ripple on a strong DC field stays constant (under 20 % of the field)") {
    magcalc::Analyzer an;
    an.reset();
    run(an, 0, 1.2, 0, 0, 0);
    magcalc::Result r = run(an, 1.2, 2.0, 4.0, 0.2, 50.0);   // 0.14 G RMS on 4 G
    CHECK(!r.ac_type);
    NEAR(r.field, 4.0, 0.1);
}

TEST("mag: the sample rate is measured from the time stamps and a mains tone is still found at 180 Hz") {
    magcalc::Analyzer an;
    an.reset();
    run(an, 0, 1.2, 0, 0, 0, 180);
    magcalc::Result r = run(an, 1.2, 2.0, 0, 3.0, 50.0, 180);
    NEAR(r.rate, 180, 3);
    CHECK(r.ac_type);
    NEAR(r.hz, 50.0, 1.0);
}

TEST("mag: zero() takes the zero point again") {
    magcalc::Analyzer an;
    an.reset();
    run(an, 0, 1.2, 0, 0, 0);
    magcalc::Result r = run(an, 1.2, 1.0, 1.0, 0, 0);
    NEAR(r.field, 1.0, 0.05);
    an.zero();
    CHECK(an.zeroing());
    r = run(an, 2.2, 2.0, 1.0, 0, 0);               // the same field is now the zero
    CHECK(!an.zeroing());
    CHECK(r.field < 0.03);
}

TEST("mag: the verdict: none under 0.05 G, weak 20 % under the reference, else a field") {
    using namespace magcalc;
    CHECK(judge(0.02f, 0).v == V_NONE);
    CHECK(judge(0.049f, 2.1f).v == V_NONE);
    CHECK(judge(2.10f, 0).v == V_OK);               // no reference: a field is a field
    CHECK(judge(2.10f, 2.10f).v == V_OK);
    CHECK(judge(1.70f, 2.10f).v == V_OK);           // 19 % under
    Judgement j = judge(1.20f, 2.10f);
    CHECK(j.v == V_WEAK);
    CHECK(j.weaker_pct == 43);
    CHECK(judge(2.5f, 2.10f).v == V_OK);            // stronger is fine
}
