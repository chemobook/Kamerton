#pragma once
// Vibroscope for M5StickS3 - build-time constants in one place.
#include <cstdint>

#define VIBRO_VERSION     "0.2.7"
#define DEVICE_NAME       "Vibroscope"
#define DEFAULT_HOSTNAME  "vibro"            // http://vibro.local
#define SETUP_AP_SSID     "VIBROMETER"       // own network, http://192.168.4.1
#define DEFAULT_AP_PASS   "12345678"         // its password until the user sets another (WPA2: 8+ chars)
#define DEFAULT_TZ        "<+04>-4"          // Tbilisi
#define TG_BOT            "vibrometer_bot"   // Telegram bot that takes reports: t.me/vibrometer_bot
#ifndef BOARD_MODEL
#define BOARD_MODEL       "M5StickS3"
#endif

namespace cfg {

// ---------- Screen ----------
constexpr int SCREEN_W = 240;
constexpr int SCREEN_H = 135;

// ---------- Acquisition ----------
// Ring buffer of raw samples (3 axes, g) in PSRAM. 32 s at 1600 Hz = 614 KB.
// A "recording" is a copy of its last N seconds, so it is instant.
constexpr int RING_SECONDS     = 32;
constexpr int MAX_RATE_HZ      = 1600;
constexpr int RING_FRAMES      = RING_SECONDS * MAX_RATE_HZ;
constexpr int MAX_CAPTURE_S    = 30;
constexpr uint32_t BMI_POLL_MS = 10;    // BMI270 FIFO (2 KB) holds ~210 ms
constexpr uint32_t LIS_POLL_MS = 4;     // LIS3DSH FIFO (32 samples) holds 20 ms

// ---------- Analysis ----------
constexpr int MIN_FFT = 512;
constexpr int MAX_FFT = 8192;
constexpr float G = 9.80665f;            // m/s^2 per g

// ---------- Hat2 header pins for an external SPI sensor (LIS3DSH) ----------
// Hat2-Bus on the StickS3: G5 G4 G6 G1 G7 G8 G43 G44 G2 G3 (+3V3_L2, GND).
// Defaults, changeable in the web panel (Настройки > Внешний датчик).
constexpr int LIS_SCK  = 6;
constexpr int LIS_MOSI = 7;   // SDA/SDI on most boards
constexpr int LIS_MISO = 8;   // SDO
constexpr int LIS_CS   = 5;
constexpr int LIS_SPI_HZ = 8000000;

// ---------- Buttons ----------
constexpr uint32_t HOLD_MS = 600;

// ---------- Reliability ----------
constexpr uint32_t BOOT_OK_AFTER_MS  = 60000;  // then an update counts as good
constexpr int      SAFE_MODE_CRASHES = 3;      // quick crashes in a row

}  // namespace cfg
