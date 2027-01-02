// The serial port monitor on a computer: the web server's handlers only need these to link.
#include "serialmon.h"

namespace serialmon {
void start() {}
void keep() {}
void clear() {}
void autodetect() {}
State state() { return {}; }
size_t read_from(uint32_t &pos, uint8_t *, size_t) { return pos = 0; }
std::string format_name(uint32_t baud, int bits, int, int stop) { return std::to_string(baud) + " " + std::to_string(bits) + "N" + std::to_string(stop); }
}  // namespace serialmon
