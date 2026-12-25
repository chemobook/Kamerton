#pragma once
// One interface for every vibration sensor. The acquisition task only sees
// this, so adding a sensor (LIS3DSH now, IIS3DWB later) means one new file.
#include <cstdint>
#include <memory>
#include <string>

#include "settings.h"

namespace sensor {

struct Info {
    const char *name = "";
    float rate_hz = 0;        // nominal output rate
    float bandwidth_hz = 0;   // usable band (anti-alias filter)
    int range_g = 0;          // actual full scale
    float lsb_mg = 0;         // resolution, mg per digit
    uint32_t poll_ms = 10;    // how often the FIFO must be read
};

class Driver {
public:
    virtual ~Driver() = default;
    // Configure for the highest rate and the requested range. false = sensor
    // not found or not answering; err says why (shown in the UI).
    virtual bool begin(const Config &c, std::string &err) = 0;
    // Read everything that is waiting in the FIFO, at most max_frames.
    // xyz: interleaved x,y,z in g. Returns frames read, -1 on bus error.
    // overflow is set when the FIFO overflowed since the last call.
    virtual int read(float *xyz, int max_frames, bool &overflow) = 0;
    virtual void end() {}
    // For an exact sample rate: the host clock (s) at the moment the FIFO was looked at and the number of frames the sensor had
    // produced by then. A fresh pair comes from every read() that could take one (true); a read that saw an overflow or a bus error
    // gives none (false), and the caller starts its window again. Sensors without such a clock always say false.
    virtual bool clock(double & /*seconds*/, uint64_t & /*frames*/) { return false; }
    virtual Info info() const = 0;
};

std::unique_ptr<Driver> make_bmi270();    // internal, on the I2C bus
std::unique_ptr<Driver> make_lis3dsh();   // external, SPI on the Hat2 header

}  // namespace sensor
