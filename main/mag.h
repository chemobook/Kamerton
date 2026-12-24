#pragma once
// Magnetometer (StickS3 only): a 3-axis chip of the GY-271 kind on the Hat2 header, SCL = G1, SDA = G2.
// The chip is found by itself: every one in the table below is looked for by its address and its ID
// register, so a board with another chip of the family works too. The bus is taken only while the
// Magnetometer screens (or its web tab) are open; the other functions leave G1 and G2 alone.
// The samples (~200-260 Hz) go through magcalc::Analyzer (mag_calc.h): zero point, field, AC or DC, mains frequency.
#include <cstdint>
#include <string>

#include "board.h"
#include "mag_calc.h"

namespace mag {
constexpr bool AVAILABLE = !board::CARDPUTER;

void enable(bool on);        // the screens turn it on and off
bool enabled();

struct State {
    bool enabled = false;
    bool found = false;       // a chip answers
    const char *chip = "";    // its name
    magcalc::Result r;        // field, X/Y/Z without the zero point, AC part, frequency, type
    bool saturated = false;   // the chip is over its range (the field is too strong for it)
    float range_gs = 0;       // what the chip can show
    float ref = 0;            // the stored reference (gauss), 0 = none
    bool recording = false;
    uint32_t rec_n = 0;       // samples recorded
    bool rec_have = false;    // there is a recording to download
    uint32_t rec_ms = 0;      // its length by the sample times (not by the count: the rate is not exact)
};
State state();

void zero();                  // take the zero point again (the next second)
bool zeroed();                // it was zeroed since the start (a reading is then relative to that point)

// Is a magnetometer on the header? Asked by the tachometer's screens (the sensor covers the IR port): while probe(true) is on
// and the Magnetometer screens are not, the task raises the bus on G1/G2 for a moment every 1.5 s, reads the ID registers of the known
// chips (nothing is written to them) and lets the bus go. No sensor: no answer, the bus is free again at once. Off: plugged() is false.
void probe(bool on);
bool plugged();

// Reference ("a good solenoid"): one value in its own NVS namespace, set from the field now.
float ref();
bool ref_set_now();           // false: no field to take
void ref_clear();

// Raw recording into PSRAM (lost at a restart): the front button, then the page's CSV.
bool rec_toggle();            // true = started
bool rec_running();
std::string rec_csv_head();   // the lines before the data
int rec_csv_rows(std::string &out, uint32_t &next, int max_rows);   // appends rows; returns how many (0 = the end)
#ifdef KMTN_MAG_BOOT_TEST   // test build only
int test_stack_free();        // bytes of the task's stack never used
void test_sim(int n);         // 0 real, 1 AC 50 Hz 2.1 G, 2 DC 2.1 G with reference 2.1, 3 weak 1.2 G with reference 2.1, 4 too strong
#endif
}  // namespace mag
