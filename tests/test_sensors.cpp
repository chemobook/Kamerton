// The sensor drivers (main/sensor_bmi270.cpp, main/sensor_lis3dsh.cpp) against register-level fakes.
#include "test.h"
#include "sensor.h"
using namespace fake;

static void bmi_frame(int16_t x, int16_t y, int16_t z) {
    for (int16_t v : {x, y, z}) { bmi.fifo.push_back(uint8_t(v & 0xFF)); bmi.fifo.push_back(uint8_t(uint16_t(v) >> 8)); }
}

TEST("BMI270: set to 1600 Hz, performance filter, accelerometer only, FIFO stream") {
    auto d = sensor::make_bmi270();
    Config c; std::string err;
    CHECK(d->begin(c, err));
    CHECK(bmi.regs[0x40] == 0xAC);      // ACC_CONF: 1600 Hz, normal filter, performance
    CHECK(bmi.regs[0x7C] == 0x00);      // power save off
    CHECK(bmi.regs[0x7D] == 0x04);      // gyro off
    CHECK(bmi.regs[0x49] == 0x40);      // FIFO: accelerometer, no headers
    CHECK(d->info().rate_hz == 1600 && d->info().bandwidth_hz == 740);
}
TEST("BMI270: found at the second address too") {
    bmi.addr = 0x69;
    Config c; std::string err;
    CHECK(sensor::make_bmi270()->begin(c, err));
}
TEST("BMI270: no answer, a wrong chip and a refused setting are reported") {
    Config c; std::string err;
    bmi.dead = true;
    CHECK(!sensor::make_bmi270()->begin(c, err) && !err.empty());
    bmi = {}; bmi.id = 0x43; err.clear();
    CHECK(!sensor::make_bmi270()->begin(c, err) && !err.empty());
    bmi = {}; bmi.regs[0x02] = 0x04; err.clear();
    CHECK(!sensor::make_bmi270()->begin(c, err) && !err.empty());
}
TEST("BMI270: every range reads 1 g as 1 g") {
    for (auto [set, real] : {std::pair<int, int>{2, 2}, {4, 4}, {6, 4}, {8, 8}, {16, 16}}) {
        bmi = {};
        auto d = sensor::make_bmi270();
        Config c; std::string err; c.range_g = uint8_t(set);
        CHECK(d->begin(c, err));
        CHECK(d->info().range_g == real);
        bmi_frame(0, 0, int16_t(32768 / real));
        float v[3]; bool over;
        CHECK(d->read(v, 1, over) == 1);
        NEAR(v[0], 0, 1e-6); NEAR(v[2], 1, 1e-4);
    }
}
TEST("BMI270: negative values, axes in order, the empty-FIFO filler skipped") {
    auto d = sensor::make_bmi270();
    Config c; std::string err; c.range_g = 2;
    d->begin(c, err);
    bmi_frame(-16384, 8192, 1);
    bmi_frame(-32768, -32768, -32768);
    bmi_frame(16384, 0, 0);
    float v[30]; bool over;
    CHECK(d->read(v, 10, over) == 2);
    NEAR(v[0], -1, 1e-6); NEAR(v[1], 0.5, 1e-6); NEAR(v[2], 2.0 / 32768, 1e-7); NEAR(v[3], 1, 1e-6);
    CHECK(!over);
}
TEST("BMI270: a long FIFO is read whole, in order, across bursts; the rest waits") {
    auto d = sensor::make_bmi270();
    Config c; std::string err;
    d->begin(c, err);
    for (int i = 0; i < 200; ++i) bmi_frame(int16_t(i), 0, 0);
    std::vector<float> v(150 * 3); bool over;
    CHECK(d->read(v.data(), 150, over) == 150);
    bool order = true;
    for (int i = 0; i < 150; ++i) order &= std::lround(v[size_t(i) * 3] / (4.0 / 32768)) == i;
    CHECK(order);
    CHECK(d->read(v.data(), 150, over) == 50);
    CHECK(d->read(v.data(), 150, over) == 0);
}
TEST("BMI270: overflow and bus errors are noticed") {
    auto d = sensor::make_bmi270();
    Config c; std::string err;
    d->begin(c, err);
    for (int i = 0; i < 341; ++i) bmi_frame(1, 1, 1);
    std::vector<float> v(400 * 3); bool over;
    d->read(v.data(), 400, over);
    CHECK(over);
    for (int i = 0; i < 100; ++i) bmi_frame(1, 1, 1);
    bmi.fail_fifo_reads = 1;                            // dies in the second burst: the first one is kept
    CHECK(d->read(v.data(), 400, over) == 42);
    bmi.dead = true;
    CHECK(d->read(v.data(), 400, over) == -1);
}
TEST("BMI270: the sensor's own clock gives frames and seconds; the 24 bit counter wraps; an overflow gives nothing") {
    auto d = sensor::make_bmi270();
    Config c; std::string err;
    d->begin(c, err);
    auto set_ticks = [](uint32_t t) { bmi.regs[0x18] = uint8_t(t), bmi.regs[0x19] = uint8_t(t >> 8), bmi.regs[0x1A] = uint8_t(t >> 16); };
    std::vector<float> v(400 * 3); bool over;
    double s0, s1; uint64_t f0, f1;
    CHECK(!d->clock(s0, f0));                                    // nothing read yet
    set_ticks(0xFFFF00);                                         // just before the wrap
    for (int i = 0; i < 100; ++i) bmi_frame(1, 1, 1);
    CHECK(d->read(v.data(), 400, over) == 100);
    CHECK(d->clock(s0, f0) && f0 == 100);                        // given out 0 + 100 waiting
    set_ticks((0xFFFF00 + 16 * 300) & 0xFFFFFF);                 // 300 samples at 1600 Hz later, across the wrap
    for (int i = 0; i < 300; ++i) bmi_frame(1, 1, 1);
    CHECK(d->read(v.data(), 400, over) == 300);
    CHECK(d->clock(s1, f1) && f1 == 400);                        // 100 given + 300 waiting
    NEAR((f1 - f0) / (s1 - s0), 1600.0, 0.01);
    set_ticks(0x000100);
    for (int i = 0; i < 341; ++i) bmi_frame(1, 1, 1);
    d->read(v.data(), 400, over);
    CHECK(over && !d->clock(s1, f1));                            // frames were lost: no stamp
}
TEST("BMI270: switched off when not needed") {
    auto d = sensor::make_bmi270();
    Config c; std::string err;
    d->begin(c, err);
    d->end();
    CHECK(bmi.regs[0x7D] == 0x00 && bmi.regs[0x49] == 0x00);
}

TEST("LIS3DSH: 1600 Hz, 400 Hz filter, FIFO stream, SPI mode 3 on the chosen pin") {
    auto d = sensor::make_lis3dsh();
    Config c; std::string err; c.pin_cs = 4;
    CHECK(d->begin(c, err));
    CHECK(lis.regs[0x20] == 0x97);
    CHECK((lis.regs[0x24] >> 6) == 2);
    CHECK(lis.regs[0x25] == 0x50 && lis.regs[0x2E] == 0x40);
    CHECK(lis.mode == 3 && lis.cs == 4);
    CHECK(d->info().bandwidth_hz == 400);
}
TEST("LIS3DSH: not wired, a wrong chip and a dead bus are told apart, nothing stays open") {
    Config c; std::string wires, chip, bus;
    { lis.id = 0xFF; auto d = sensor::make_lis3dsh(); CHECK(!d->begin(c, wires)); }
    CHECK(lis.devices == 0 && lis.buses == 0);
    { lis = {}; lis.id = 0x32; auto d = sensor::make_lis3dsh(); CHECK(!d->begin(c, chip)); }
    CHECK(lis.devices == 0 && lis.buses == 0);
    { lis = {}; lis.bus = ESP_FAIL; auto d = sensor::make_lis3dsh(); CHECK(!d->begin(c, bus)); }
    CHECK(!wires.empty() && !chip.empty() && !bus.empty() && wires != chip && chip != bus);
    { lis = {}; lis.add = ESP_FAIL; auto d = sensor::make_lis3dsh(); CHECK(!d->begin(c, bus)); }
    CHECK(lis.buses == 0);
}
TEST("LIS3DSH: a bus shared with the memory card is left alone") {
    lis.bus = ESP_ERR_INVALID_STATE;       // the card has set it up already
    lis.buses = 1;
    { auto d = sensor::make_lis3dsh(); Config c; std::string err; CHECK(d->begin(c, err)); }
    CHECK(lis.devices == 0 && lis.buses == 1);
}
TEST("LIS3DSH: every range reads 1 g as 1 g") {
    for (auto [g, mg] : {std::pair<int, float>{2, .06f}, {4, .12f}, {6, .18f}, {8, .24f}, {16, .73f}}) {
        lis = {};
        auto d = sensor::make_lis3dsh();
        Config c; std::string err; c.range_g = uint8_t(g);
        CHECK(d->begin(c, err));
        CHECK(d->info().range_g == g);
        int16_t one = int16_t(std::lround(1000 / mg));
        lis.fifo = {0, int16_t(-one), one};
        float v[3]; bool over;
        CHECK(d->read(v, 1, over) == 1);
        NEAR(v[0], 0, 1e-6); NEAR(v[1], -1, 1e-3); NEAR(v[2], 1, 1e-3);
    }
}
TEST("LIS3DSH: empty FIFO, overrun, no more frames than asked") {
    auto d = sensor::make_lis3dsh();
    Config c; std::string err;
    d->begin(c, err);
    float v[96]; bool over;
    CHECK(d->read(v, 32, over) == 0 && !over);
    lis.fifo.assign(32 * 3, 100);
    lis.overrun = true;
    CHECK(d->read(v, 32, over) == 32 && over);
    lis.overrun = false;
    lis.fifo.assign(20 * 3, 100);
    CHECK(d->read(v, 5, over) == 5);
}
