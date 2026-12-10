// The Network mode stands in for the real one (main/netscan.cpp talks to lwIP and the radio).
#include "netscan.h"
namespace netscan {
int g_requests = 0;
bool g_mon = false;
void start() {}
bool request(int) { ++g_requests; return AVAILABLE; }
void monitor(bool on) { g_mon = on; }
bool monitoring() { return g_mon; }
Summary summary() { Summary s; s.mon = g_mon; return s; }
std::vector<std::pair<std::string, std::string>> wifi_lines() { return {}; }
std::vector<std::pair<std::string, std::string>> host_lines() { return {}; }
void json(const std::function<bool(const char *, size_t)> &out) {
    static const char j[] = "{\"busy\":false,\"wifi\":{\"t\":\"\",\"list\":[{\"s\":\"Ship \\\"A\\\"\",\"c\":6,\"r\":-50}]},\"hosts\":null}";
    out(j, sizeof j - 1);
}
}  // namespace netscan
