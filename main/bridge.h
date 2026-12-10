#pragma once
// «Мостик» (bridge): the ship's motion from the built-in accelerometer.
// The device lies flat and firm on deck, screen up, its top edge towards the bow
// (or as set on the web page). From gravity: heel and trim; from their swing:
// roll and pitch period and amplitude, vertical acceleration, slamming; from the
// ship's beam: a rough GM; from roll vs encounter period: the parametric
// resonance warning. Hull vibration from the main engine and the propeller comes
// from the vibration spectrum (see ui / web).
#include <cstdint>
#include <string>
#include <vector>

namespace bridge {
struct Ship {
    float beam = 0, length = 0, draught = 0;   // m (0 = not given)
    float speed = 0;                           // knots
    float height = 0;                          // device above the waterline, m
    float to_bow = 0, to_stern = 0;            // device to bow / stern, m
    int mount = 0;                             // the front (stick: IR end, Cardputer: top of the screen) to: 0 bow, 1 starboard, 2 stern, 3 port
    float cal_r = 0, cal_p = 0;                // the sensor's own tilt in the device frame (factory or 180° turn), degrees
    float zero_heel = 0, zero_trim = 0;        // installation: the surface under the device vs the ship, degrees
    bool here = false;                         // zero_heel/zero_trim: the position where zero_here() was called
    bool tied = false;                         // zero_heel/zero_trim come from the ship's clinometer / draughts
};

struct State {
    bool ready = false;            // enough data for heel and trim
    float heel = 0, trim = 0;      // degrees, mean over ~1 min; heel + = starboard down, trim + = by the stern
    float roll_now = 0, pitch_now = 0;   // degrees, this moment
    float roll_t = 0, roll_amp = 0;      // period s (0 = not found), amplitude deg (half the swing)
    float pitch_t = 0, pitch_amp = 0;
    float heave_t = 0;                   // vertical motion period, s (encounter period proxy)
    float az_rms = 0, az_max = 0;        // vertical acceleration without g: RMS and max, g (last 2 min)
    int slams_h = 0;                     // slams counted in the last hour
    float gm = 0;                        // rough GM, m (0 = no beam or no roll period)
    float a_bow = 0;                     // vertical acceleration at the bow from pitch, g (0 = not given)
    int resonance = 0;                   // 0 none, 1 parametric (Troll ~ 2 Te), 2 synchronous (Troll ~ Te)
    float zeroing = 0;                   // s left of refining the zero on a rolling ship (0 = done)
    float seconds = 0;                   // history length behind the periods
};


void start();                      // after analysis::start (Cardputer memory)
State state();
Ship ship();
// Two separate corrections, both from the mean of the last 30 s, saved with the ship data:
// 1. The sensor's own tilt, once per device: on a surface known to be level (cal_level), or by
//    the 180° turn on any steady surface (cal_turn(1), turn the device half round on the same spot,
//    cal_turn(2)): the mean of the two is the sensor, the half difference is the surface.
// 2. The installation on this ship: the ship's heel and trim are now heel_now and trim_now (the
//    ship's clinometer, the draught marks). Without it the figures are relative to the surface
//    the device stands on.
void cal_level();
int cal_turn(int step);            // returns the step done (1, 2), or 0 if step 2 came without step 1
void enable(bool on);              // Cardputer: only while the bridge screens are open (the stick: always)
void zero(float heel_now, float trim_now);
void unzero();
// The position now becomes 0. At rest it takes 5 s; on a rolling ship the zero is refined for a
// minute to the middle of the swing. The history (periods, slams) starts anew.
void zero_here();
}  // namespace bridge
