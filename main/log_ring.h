#pragma once
// Keeps the last ~24 KB of log output in RAM. When the USB port works as a
// host for the speaker there is no serial console, so the web panel shows
// this buffer instead (/api/log).
#include <string>

namespace log_ring {
void init();                       // hooks esp_log, keeps the console
void set_console(bool enabled);    // false once the USB port becomes a host
std::string dump();                // whole buffer, oldest first
}
