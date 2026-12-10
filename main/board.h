#pragma once
// What differs between the devices the firmware is built for. One source tree, one build per board:
//   M5StickS3        (default)  idf.py build
//   M5Cardputer ADV             tools/build_cardputer.command  (adds -DVIBRO_BOARD=cardputer)
// Everything else in the code asks this header instead of testing the board itself.
#include <cstdint>
#include <esp_heap_caps.h>

#if defined(BOARD_CARDPUTER)
#define BOARD_MODEL "M5CardputerADV"
#define BOARD_NAME  "Cardputer ADV"
#else
#define BOARD_MODEL "M5StickS3"
#define BOARD_NAME  "M5StickS3"
#endif

namespace board {
// Written into the image so that an update can tell whose firmware it is (web.cpp, h_ota).
// Keep the format: older firmware looks for it in newer images.
#define BOARD_MARK "KMTN-BOARD=" BOARD_MODEL ";"
#if defined(BOARD_CARDPUTER)
constexpr bool CARDPUTER = true;
constexpr bool HAS_PSRAM = false;   // StampS3A: 8 MB flash, no PSRAM, ~512 KB RAM in all
constexpr bool HAS_PMIC = false;    // battery on an ADC divider, no power chip
constexpr bool HAS_VIBRO = false;   // no vibration meter: hard to fix to a pump; back with a sensor on a wire (and its memory)
constexpr bool KEYBOARD = true;     // TCA8418, 56 keys, on the internal I2C with the BMI270
#else
constexpr bool CARDPUTER = false;
constexpr bool HAS_PSRAM = true;    // 8 MB octal PSRAM
constexpr bool HAS_PMIC = true;     // M5PM1 power chip
constexpr bool HAS_VIBRO = true;
constexpr bool KEYBOARD = false;    // two buttons
#endif

// Memory for big buffers (sample rings, FFT blocks, frame buffer, task stacks).
inline uint32_t big_caps() { return HAS_PSRAM ? MALLOC_CAP_SPIRAM : (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
}  // namespace board
