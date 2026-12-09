#include "keyboard.h"

#include "config.h"

#if defined(BOARD_CARDPUTER)
#include <M5Unified.h>
#include <esp_log.h>

namespace keyboard {
namespace {
const char *TAG = "kbd";
constexpr uint8_t ADDR = 0x34;
constexpr uint32_t HZ = 400000;
constexpr uint8_t REG_CFG = 0x01, REG_INT_STAT = 0x02, REG_KEY_LCK_EC = 0x03, REG_KEY_EVENT_A = 0x04;
constexpr uint8_t REG_KP_GPIO_1 = 0x1D, REG_KP_GPIO_2 = 0x1E, REG_KP_GPIO_3 = 0x1F;

// The printed layout, 4 rows x 14 keys: plain and with Fn (Shift only matters when typing text).
struct K { int plain, shifted, fn; };
const K MAP[4][14] = {
    {{'`', '~', ESC}, {'1', '!', '1'}, {'2', '@', '2'}, {'3', '#', '3'}, {'4', '$', '4'}, {'5', '%', '5'}, {'6', '^', '6'},
     {'7', '&', '7'}, {'8', '*', '8'}, {'9', '(', '9'}, {'0', ')', '0'}, {'-', '_', '-'}, {'=', '+', '='}, {BACKSPACE, BACKSPACE, DEL}},
    {{TAB, TAB, TAB}, {'q', 'Q', 'q'}, {'w', 'W', 'w'}, {'e', 'E', 'e'}, {'r', 'R', 'r'}, {'t', 'T', 't'}, {'y', 'Y', 'y'},
     {'u', 'U', 'u'}, {'i', 'I', 'i'}, {'o', 'O', 'o'}, {'p', 'P', 'p'}, {'[', '{', '['}, {']', '}', ']'}, {'\\', '|', '\\'}},
    {{FN, FN, FN}, {SHIFT, SHIFT, SHIFT}, {'a', 'A', 'a'}, {'s', 'S', 's'}, {'d', 'D', 'd'}, {'f', 'F', 'f'}, {'g', 'G', 'g'},
     {'h', 'H', 'h'}, {'j', 'J', 'j'}, {'k', 'K', 'k'}, {'l', 'L', 'l'}, {';', ':', UP}, {'\'', '"', '\''}, {ENTER, ENTER, ENTER}},
    {{CTRL, CTRL, CTRL}, {OPT, OPT, OPT}, {ALT, ALT, ALT}, {'z', 'Z', 'z'}, {'x', 'X', 'x'}, {'c', 'C', 'c'}, {'v', 'V', 'v'},
     {'b', 'B', 'b'}, {'n', 'N', 'n'}, {'m', 'M', 'm'}, {',', '<', LEFT}, {'.', '>', DOWN}, {'/', '?', RIGHT}, {' ', ' ', ' '}},
};
bool s_ok = false, s_fn = false, s_shift = false;

bool wr(uint8_t reg, uint8_t v) { return M5.In_I2C.writeRegister8(ADDR, reg, v, HZ); }
uint8_t rd(uint8_t reg) { return M5.In_I2C.readRegister8(ADDR, reg, HZ); }
}  // namespace

bool begin() {
    // 7 rows x 8 columns of the scanner are the keypad (as M5Stack's own library sets it)
    s_ok = wr(REG_KP_GPIO_1, 0x7F) && wr(REG_KP_GPIO_2, 0xFF) && wr(REG_KP_GPIO_3, 0x00);
    if (s_ok) {
        for (int i = 0; i < 16 && rd(REG_KEY_EVENT_A); ++i) {}
        wr(REG_INT_STAT, 0x03);
        wr(REG_CFG, rd(REG_CFG) | 0x01);   // key events on
    }
    ESP_LOGI(TAG, "TCA8418 keyboard %s", s_ok ? "ready" : "not answering");
    return s_ok;
}

bool next(Event &e) {
    if (!s_ok || (rd(REG_KEY_LCK_EC) & 0x0F) == 0) return false;
    uint8_t raw = rd(REG_KEY_EVENT_A);
    if (!raw) return false;
    if ((rd(REG_KEY_LCK_EC) & 0x0F) == 0) wr(REG_INT_STAT, 0x01);
    // scanner (row, col) -> printed (row, col), the same remap as M5Stack's library
    int code = (raw & 0x7F) - 1, r = code / 10, c = code % 10;
    int col = r * 2 + (c > 3 ? 1 : 0), row = (c + 4) % 4;
    if (row > 3 || col > 13) return false;
    e.down = raw & 0x80;
    const K &k = MAP[row][col];
    if (k.plain == FN) s_fn = e.down;
    if (k.plain == SHIFT) s_shift = e.down;
    e.key = s_fn ? k.fn : s_shift ? k.shifted : k.plain;
    return true;
}
}  // namespace keyboard

#else
namespace keyboard {
bool begin() { return false; }
bool next(Event &) { return false; }
}  // namespace keyboard
#endif
