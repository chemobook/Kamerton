#include "oui.h"

#include <cstring>

namespace oui {
std::string maker(const uint8_t *t, size_t size, const uint8_t mac[6]) {
    auto u32 = [&](size_t at) -> uint32_t {
        uint32_t v = 0;
        if (at + 4 <= size) memcpy(&v, t + at, 4);
        return v;
    };
    if (size < 24 || memcmp(t, "OUI1", 4) || (mac[0] & 3)) return "";   // group or locally set address
    const uint32_t n = u32(4), blocks = u32(8), names = u32(12), nidx = u32(16), ntext = u32(20);
    const uint32_t key = uint32_t(mac[0]) << 16 | uint32_t(mac[1]) << 8 | mac[2];
    uint32_t lo = 0, hi = blocks;     // the last block that starts at or below the key
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (u32(24 + 8 * mid) <= key) lo = mid + 1;
        else hi = mid;
    }
    if (!lo) return "";
    uint32_t k = u32(24 + 8 * (lo - 1)), at = u32(28 + 8 * (lo - 1));
    uint32_t left = lo == blocks ? n - 64 * (blocks - 1) : 64;
    for (; left; --left) {
        uint32_t d = 0;
        for (int s = 0; s < 28; s += 7) {
            if (at >= size) return "";
            uint8_t b = t[at++];
            d |= uint32_t(b & 127) << s;
            if (!(b & 128)) break;
        }
        k += d;
        if (at + 2 > size || k > key) return "";
        uint32_t i = t[at] | t[at + 1] << 8;
        at += 2;
        if (k != key) continue;
        if (i >= names) return "";
        size_t p = ntext + u32(nidx + 4 * (i / 32));
        for (uint32_t skip = i % 32; skip && p < size; ++p)
            if (!t[p]) --skip;
        std::string out;
        while (p < size && t[p] && out.size() < 24) out += char(t[p++]);
        return out;
    }
    return "";
}
}  // namespace oui
