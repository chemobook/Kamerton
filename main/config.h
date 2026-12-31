#pragma once
// Vibroscope - build-time constants in one place (board differences: board.h).
#include <cstdint>

#include "board.h"

// The FIRST definition is the release version: CMakeLists.txt (esp_app_desc), site/build.py and the release workflow read it.
// Builds that must be told apart from the release override it below; tools/version.cmake gives the image header the
// same version, so a rollback of a candidate is reported as such (tests/run.sh checks that the two agree).
#define VIBRO_VERSION     "0.5.4"
#ifdef KMTN_MAG_BOOT_TEST
#undef VIBRO_VERSION
#define VIBRO_VERSION     "0.5.4-test"   // test build: walks the Magnetometer screens by itself (main/ui.cpp)
#elif defined(KMTN_BUILD_TAG)
#undef VIBRO_VERSION
#define VIBRO_VERSION     "0.5.4" KMTN_BUILD_TAG   // a candidate for a release: idf.py -DKMTN_BUILD_TAG=-c1 ... shows "0.5.0-c1" on the screen and in /api/state
#endif
#define DEVICE_NAME       "Kamerton"
#define DEFAULT_HOSTNAME  "kamerton"         // http://kamerton.local
#define SETUP_AP_SSID     "KAMERTON"       // own network, http://192.168.4.1
#define OLD_AP_PASS       "12345678"         // its password before 0.3.5; now each firmware makes a random one
#define DEFAULT_TZ        "<+04>-4"          // Tbilisi

namespace cfg {

// ---------- Screen ----------
constexpr int SCREEN_W = 240;
constexpr int SCREEN_H = 135;

// ---------- Acquisition ----------
// Ring buffer of raw samples (3 axes) per sensor. A "recording" is a copy of its
// last N seconds, so it is instant.
//   StickS3: floats in PSRAM, 32 s at 1600 Hz = 614 KB.
//   Cardputer: no PSRAM, int16 in internal RAM, 1 s = 10 KB, for the Bridge only (board::HAS_VIBRO;
//   the vibration meter itself needs 3 s).
#if defined(BOARD_CARDPUTER)
constexpr int RING_SECONDS     = board::HAS_VIBRO ? 3 : 1;
constexpr int MAX_CAPTURE_S    = 2;
constexpr int MAX_FFT          = 1024;   // analysis buffers ~55 KB; 2048 did not fit next to Wi-Fi
constexpr int DEFAULT_FFT      = 1024;
using RingSample = int16_t;
constexpr float RING_LSB_G     = 16.0f / 32767.0f;   // +-16 g full scale, 0.49 mg per step
#else
constexpr int RING_SECONDS     = 32;
constexpr int MAX_CAPTURE_S    = 30;
constexpr int MAX_FFT          = 8192;
constexpr int DEFAULT_FFT      = 4096;
using RingSample = float;
constexpr float RING_LSB_G     = 1.0f;
#endif
constexpr int MAX_RATE_HZ      = 1600;
constexpr int RING_FRAMES      = RING_SECONDS * MAX_RATE_HZ;
constexpr uint32_t BMI_POLL_MS = 10;    // BMI270 FIFO (2 KB) holds ~210 ms
constexpr uint32_t LIS_POLL_MS = 4;     // LIS3DSH FIFO (32 samples) holds 20 ms

// ---------- Analysis ----------
constexpr int MIN_FFT = 512;
constexpr float G = 9.80665f;            // m/s^2 per g

// ---------- External SPI sensor (LIS3DSH) ----------
// Defaults, changeable in the web panel (Настройки > Внешний датчик).
#if defined(BOARD_CARDPUTER)
// EXT 14-pin header of the Cardputer ADV: the SPI bus it shares with the microSD slot (SD CS = G12).
constexpr int LIS_SCK  = 40;
constexpr int LIS_MOSI = 14;
constexpr int LIS_MISO = 39;
constexpr int LIS_CS   = 5;
#else
// Hat2-Bus on the StickS3: G5 G4 G6 G1 G7 G8 G43 G44 G2 G3 (+3V3_L2, GND).
constexpr int LIS_SCK  = 6;
constexpr int LIS_MOSI = 7;   // SDA/SDI on most boards
constexpr int LIS_MISO = 8;   // SDO
constexpr int LIS_CS   = 5;
#endif
constexpr int LIS_SPI_HZ = 8000000;

// ---------- Magnetometer (StickS3: GY-271 and the like on the Hat2 header) ----------
constexpr int   MAG_SCL = 1, MAG_SDA = 2;     // G1, G2 (3V3_L2 of the Hat2 is switched on by the hardware)
constexpr uint32_t MAG_I2C_HZ = 400000;
constexpr float MAG_ZERO_S     = 1.0f;        // the zero point: the mean of the first second after the entry or the button
constexpr float MAG_NO_FIELD_GS = 0.05f;      // below this: "no field"
constexpr float MAG_WEAK_FRAC  = 0.20f;       // weaker than the reference by this share: "weak field"
constexpr float MAG_AC_SHARE   = 0.20f;       // varying part RMS / field: from this the field counts as alternating (with a mains frequency)
constexpr float MAG_TONE_SHARE = 0.5f;        // the 50/60 Hz tone must hold this share of the varying part's power
constexpr int   MAG_REC_MAX    = 150000;      // raw samples kept for the CSV (about 9 minutes at the 260 Hz the chip really gives, 1.8 MB of PSRAM)

// ---------- Buttons ----------
constexpr uint32_t HOLD_MS = 600;

// ---------- Reliability ----------
constexpr uint32_t BOOT_OK_AFTER_MS  = 15000;  // then an update counts as good (a switch-off before that goes back)
constexpr int      SAFE_MODE_CRASHES = 3;      // quick crashes in a row

}  // namespace cfg
