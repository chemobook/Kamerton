#pragma once
// The maker of a network device by the first 3 bytes of its MAC address, from the IEEE list
// (main/oui.bin, made by tools/oui.py; only in the Cardputer's firmware).
#include <cstddef>
#include <cstdint>
#include <string>

namespace oui {
// "" = not in the list, or a random address (phones).
std::string maker(const uint8_t *table, size_t size, const uint8_t mac[6]);
}
