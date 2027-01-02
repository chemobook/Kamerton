#pragma once
// Serial port monitor (Cardputer ADV only): listens to an RS-232 line through a MAX3232 module on a
// UART pin and shows what arrives, as text or as hex. Receive only: nothing is ever sent.
//   Speed, data bits, parity and stop bits are set on the device (or on the web page) and kept.
//   "Auto" tries the usual speeds one by one and keeps the one that gives readable text.
// The UART runs only while the screen (or the web page) is open; the last 4 KB stay until cleared.
#include <cstddef>
#include <cstdint>
#include <string>

#include "board.h"

namespace serialmon {
constexpr bool AVAILABLE = board::CARDPUTER;

constexpr uint32_t BAUDS[] = {300, 600, 1200, 2400, 4800, 9600, 14400, 19200, 28800, 38400, 57600, 115200, 230400};
constexpr int NBAUD = sizeof(BAUDS) / sizeof(BAUDS[0]);
constexpr int8_t PINS[] = {1, 2, 15};   // Grove white G1, Grove yellow G2, EXT UART_RX G15
constexpr int NPINS = sizeof(PINS) / sizeof(PINS[0]);

void start();                  // the worker task (Cardputer only)
void keep();                   // the screen or the page is open: run the UART (it stops a few seconds after the last call)
void clear();
void autodetect();             // try the speeds, keep the best (8 data bits, the parity and stop bits as set)

struct State {
    bool running = false;
    bool detecting = false;
    uint32_t detect_baud = 0;  // the speed being tried
    uint32_t total = 0;        // bytes received since the start or the last clear
    uint32_t errors = 0;       // framing and parity errors: a sign of wrong settings or a wrong line
    uint32_t lost = 0;         // the UART or the buffer overflowed
    uint32_t head = 0;         // position after the last byte, for read_from()
    uint32_t epoch = 0;        // changes when the data is cleared: a reader starts again from 0
    int detect_result = 0;     // 0 not run yet, 1 found (the speed is saved), 2 nothing readable
};
State state();

// Bytes from absolute position `pos` on (pos moves forward); a reader too slow loses the oldest.
size_t read_from(uint32_t &pos, uint8_t *out, size_t max);

// "9600 8N1".
std::string format_name(uint32_t baud, int bits, int parity, int stop);
}  // namespace serialmon
