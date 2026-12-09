#pragma once
// Keyboard of the Cardputer ADV: a TCA8418 matrix scanner at 0x34 on the internal I2C (G8/G9),
// the same bus as the BMI270. Polled from the input task (bus::i2c held by the caller).
// On boards without a keyboard every call does nothing.
#include <cstdint>

namespace keyboard {
// Special keys; printable keys are their ASCII code.
enum : int { NONE = 0, ENTER = '\n', BACKSPACE = 8, TAB = '\t', ESC = 27, FN = 0x100, SHIFT, CTRL, OPT, ALT,
             UP = 0x110, DOWN, LEFT, RIGHT, DEL };
struct Event {
    int key = NONE;      // with Fn: arrows on ; . , /  and Esc on `
    bool down = false;
};
bool begin();
// Next key event, false when there is none.
bool next(Event &e);
}  // namespace keyboard
