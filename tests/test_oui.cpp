// The makers by MAC address (main/oui.cpp) on the table that goes into the firmware.
#include "test.h"
#include "oui.h"
#include <fstream>
#include <iterator>

static std::vector<uint8_t> table() {
    std::ifstream f("main/oui.bin", std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static std::string of(const std::vector<uint8_t> &t, uint32_t p) {
    uint8_t m[6] = {uint8_t(p >> 16), uint8_t(p >> 8), uint8_t(p), 1, 2, 3};
    return oui::maker(t.data(), t.size(), m);
}
TEST("Makers: known prefixes, a random address, an unknown one") {
    auto t = table();
    CHECK(t.size() > 100000);
    CHECK(of(t, 0x0090E8).rfind("Moxa", 0) == 0 || of(t, 0x0090E8).rfind("MOXA", 0) == 0);
    CHECK(of(t, 0x001132) == "Synology" && of(t, 0x240AC4) == "Espressif");
    CHECK(of(t, 0xB827EB).rfind("Raspberry", 0) == 0);
    CHECK(of(t, 0xDAA119).empty() && of(t, 0x010203).empty());
}
TEST("Makers: every prefix can be read, a cut or foreign table does no harm") {
    auto t = table();
    int found = 0;
    for (uint32_t p = 0; p < 0x010000; ++p) found += !of(t, p << 8 | (p & 255)).empty();
    CHECK(found > 100);
    for (size_t cut : {size_t(0), size_t(10), size_t(24), size_t(5000), t.size() / 2, t.size() - 5000}) {
        std::vector<uint8_t> c(t.begin(), t.begin() + cut);
        of(c, 0x001132), of(c, 0xFC0000), of(c, 0x240AC4);
    }
    t[0] = 'X';
    CHECK(of(t, 0x001132).empty());
}
