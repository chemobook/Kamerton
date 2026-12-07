#pragma once
// What the spectrum means on a ship, plain C++ (no ESP-IDF, tested on a
// computer by tools/test_dsp.cpp):
//   * the pump: its running speed (found in the spectrum or typed in), blade
//     pass, gear mesh with sidebands, bearing defect frequencies - exact from
//     coefficients or as search corridors estimated from kW and rpm;
//   * the mains frequency (50/60 Hz) from the 2x-mains line of the motor;
//   * other machines of the ship (main engine, diesel generators, shaft line,
//     propeller): their lines are labelled and left out of the pump figures.
#include <cstdint>
#include <string>
#include <vector>

namespace machine {

enum PumpType : uint8_t { PUMP_CENTRIFUGAL = 0, PUMP_GEAR = 1, PUMP_SCREW = 2, PUMP_OTHER = 3 };
// How the motor is fed: straight from the mains (asynchronous, just below a
// synchronous speed) or through a frequency converter / inverter (any speed).
enum Drive : uint8_t { DRIVE_AUTO = 0, DRIVE_MAINS = 1, DRIVE_VFD = 2 };

struct Engine {
    float rpm = 0;      // 0 = not given
    int cyl = 0;
    int stroke = 4;     // 2 or 4
};

struct Vessel {
    int mains = 0;          // 50 / 60, 0 = not given
    Engine me;              // main engine
    Engine dg[3];           // diesel generators
    float shaft_rpm = 0;    // shaft line, rpm (or from the main engine and the ratio)
    float shaft_ratio = 0;  // gearbox ratio main engine : shaft (0 = direct or not given)
    int prop_blades = 0;
};

struct Pump {
    bool all_auto = true;   // nothing typed in: everything estimated
    uint8_t type = PUMP_CENTRIFUGAL;
    float kw = 0;
    int mains = 0;          // 50 / 60, 0 = auto (vessel, then spectrum)
    int poles = 0;          // motor poles (2, 4, 6, 8)
    uint8_t drive = DRIVE_AUTO;   // auto: synchronous speeds first, then any speed
    float rpm_nom = 0;      // nameplate rpm: search +-6 % around it
    float rpm_man = 0;      // typed-in rpm: used as is
    int blades = 0;         // impeller vanes (or screw starts)
    int z1 = 0, z2 = 0;     // gear pump: driving and driven gear teeth
    bool bearing_auto = true;                // corridors from kW and rpm
    float bpfo = 0, bpfi = 0, bsf = 0, ftf = 0;   // coefficients (orders), 0 = none
};

enum LineKind : uint8_t { LINE_PUMP = 0, LINE_FOREIGN = 1, LINE_MAINS = 2 };

struct Line {
    float hz = 0;
    uint8_t kind = LINE_PUMP;
    std::string label;
};

struct Corridor {
    std::string name;       // BPFO, BPFI, BSF, FTF
    float lo = 0, hi = 0;   // Hz
    float a_g = 0;          // acceleration RMS inside (other machines left out), g
};

enum RpmSource : uint8_t { RPM_NONE = 0, RPM_AUTO = 1, RPM_MANUAL = 2, RPM_NOMINAL = 3 };

// One spectrum set to interpret.
struct Input {
    const float *e[3] = {};   // energy per bin, g^2 (effective: background/coherence removed)
    int bins = 0;
    float df = 0, f_lo = 10, f_hi = 740, hf_lo = 300, enbw = 1.5f;
    int head = 0;             // headline axis
};

struct Output {
    float mains_hz = 0;       // 0 = unknown
    uint8_t mains_src = 0;    // 0 unknown, 1 found in the spectrum, 2 typed in
    float rpm_hz = 0;         // running speed in use (0 = unknown)
    float rpm_conf = 0;       // 0..1 for the automatic estimate
    RpmSource rpm_src = RPM_NONE;
    bool approx = true;       // estimates, not typed-in values
    std::vector<Line> lines;  // pump + other machines + mains, sorted by frequency
    std::vector<Corridor> corr;
    std::string bearing_note; // "≈ 6309 / 6209, вал ≈ 45 мм"
    std::vector<uint8_t> skip;   // bins within +-2 df of other machines' lines
    float v_pump[3] = {};     // velocity RMS without other machines, mm/s
    float peak_hz = 0, peak_v = 0;   // strongest pump line (other machines left out)
    float o1_v = 0, o2_v = 0, blade_v = 0;   // 1x, 2x, blade pass, mm/s (headline axis)
    // Gear pump
    float gmf_hz = 0, gmf_a = 0, sb_ratio = 0, gmf2_ratio = 0;
    bool gmf_above = false;   // gear mesh above the sensor band
    float me_scale = 1;       // main engine speed correction found in the spectrum
};

// Keeps estimates between results (smoothing, confidence).
class Tracker {
public:
    void reset();
    Output update(const Pump &p, const Vessel &v, const Input &in);

private:
    float rpm_ = 0, conf_ = 0, cand_ = 0;
    int cand_n_ = 0;
    float peak_ = 0, peak_cand_ = 0;   // main peak held against a near-equal rival
    int peak_n_ = 0;
    int mains_vote_ = 0;      // >0 votes for 50 Hz, <0 for 60 Hz
    float mains_exact_ = 0;
    float scale_[5] = {1, 1, 1, 1, 1};   // ME, DG1..3, shaft
};

// Any-speed search (frequency converter, inverter compressor): 1x in this band.
constexpr float WIDE_LO_HZ = 8, WIDE_HI_HZ = 120;

// Helpers, exposed for the tests and the web panel.
float line_v(const Input &in, float hz, int axis, int search_bins);    // velocity line, mm/s
std::vector<Line> other_lines(const Vessel &v, float f_hi, float df, const float scale[5]);
// Bearing corridors (orders) from kW and rpm; note gets the guessed bearings.
void bearing_orders(float kw, float rpm, const char *name, float &lo, float &hi, std::string *note);
}  // namespace machine
