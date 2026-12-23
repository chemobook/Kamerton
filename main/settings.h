#pragma once
#include "config.h"
// Settings in NVS, namespace "vibro"; data of other firmware is not changed. On
// the first start a Wi-Fi list saved by an earlier firmware is copied (read-only),
// so the stick joins the same networks right away.
#include <sdkconfig.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct WifiNet {
    std::string ssid;
    std::string pass;
};

enum SensorKind : uint8_t { SENSOR_BMI270 = 0, SENSOR_LIS3DSH = 1, SENSOR_BOTH = 2 };

struct Config {
    // Sensor
    uint8_t sensor = SENSOR_BMI270;   // internal, external, both (external + internal as reference)
    uint8_t range_g = 4;          // 2, 4, 8, 16 (LIS3DSH also 6)
    // Analysis
    uint16_t fft_n = cfg::DEFAULT_FFT;   // 512..MAX_FFT, power of two
    uint8_t averages = 4;         // spectra averaged per result (1..32)
    uint8_t axis = 3;             // 0 X, 1 Y, 2 Z, 3 auto: the worst radial (V/H) when gravity is seen, else the worst of three
    uint8_t shaft = 3;            // sensor axis along the shaft: 0 X, 1 Y, 2 Z, 3 auto (see orient.h)
    float f_lo = 10.0f;           // velocity band, Hz (ISO 10816: 10..1000)
    float f_hi = 1000.0f;         // clipped to what the sensor can see
    float hf_lo = 300.0f;         // "HF energy" band start (bearing indicator)
    // ISO 10816 zone limits, mm/s RMS (A/B, B/C, C/D). Default: group 2, rigid.
    float zone_ab = 1.4f, zone_bc = 2.8f, zone_cd = 4.5f;
    // External sensor pins on the Hat2 header
    int8_t pin_sck = cfg::LIS_SCK, pin_mosi = cfg::LIS_MOSI, pin_miso = cfg::LIS_MISO, pin_cs = cfg::LIS_CS;
    // Device
    uint8_t brightness = 3;       // 1..5
    uint8_t idle_min = 3;         // standby after this many minutes without use (stick): 0 off, 3, 5
    bool idle_deep = true;        // after 3 more minutes of standby with nobody connected: radio and screen off
    bool idle_tips = true, idle_clock = true, idle_ver = true;   // what the standby screen shows
    bool flip = false;            // screen rotated 180 degrees
    std::string hostname = "";    // empty = "kamerton"
    std::string ap_pass = "";     // own network password, empty = the random one
    // Own network KAMERTON is always on (ships have no Wi-Fi). Optionally
    // also join a known network (home, port office) for updates and the clock.
#ifdef CONFIG_VIBRO_STA_DEFAULT
    bool sta = true;
#else
    bool sta = false;
#endif
    std::string tz = "";
    // Network mode (Cardputer): the network whose link is watched (also after a restart), the satellite
    // terminal to ping besides the gateway (empty: Starlink's 192.168.100.1 if it answers), Internet check every, s.
    std::string net_watch = "", net_sat = "";
    uint16_t net_every = 60;
    bool en = false;              // stick screen in English (else Russian); set by the page
};

namespace settings {
void load();                                   // once at boot, after nvs_flash_init
Config get();                                  // copy
void update(const std::function<void(Config &)> &change);
uint32_t revision();                           // bumps on every change

std::vector<WifiNet> wifi();
void set_wifi(const std::vector<WifiNet> &list);

// Pump profiles (name, rpm, bearing geometry...) are kept as an opaque JSON
// array written by the web page, so the page can grow without firmware changes.
std::string profiles();
bool set_profiles(const std::string &json);
// The ship (main engine, diesel generators, shaft, propeller, mains): one
// JSON object for the whole device, also written by the web page.
std::string vessel();
bool set_vessel(const std::string &json);
uint32_t machine_revision();                   // bumps when profiles or the ship change

std::string hostname();
std::string ap_pass();                         // never empty: random until the user sets one
bool sta();
bool en();                                     // stick screen language: English
std::string tz();
// Factory MAC (12 hex digits) and a random key made on first use and kept in NVS.
// Together they let the analysis server and the Telegram bot tell this stick from others.
std::string device_id();
std::string device_key();

void tick();                                   // saves pending changes when due
void save_now();
std::string config_json(bool secrets);   // for the web panel; secrets: with the network password
bool apply_json(const std::string &json);      // partial update from the web panel
}  // namespace settings
