#pragma once
// Which functions the side (top) button goes through. The numbers are the ones of FUNCS_ALL in ui.cpp (and of the page):
// 0 vibration, 1 tachometer, 2 sound level meter, 3 inclinometer, 4 settings, 5 network (Cardputer), 6 magnetometer, 7 step-by-step vibration test.
// The step-by-step test (7) and, on the stick, the inclinometer (3) are never on the buttons: only the page opens them
// (ui::show_func from the page), so the stick has no menu item for them. tests/test_funcs.cpp keeps it so.
namespace funcs {
constexpr int STEP_TEST = 7;
constexpr bool on_buttons(int f, bool cardputer, bool has_vibro, bool has_tacho, bool has_netscan, bool has_mag) {
    return f == 0 ? has_vibro : f == 1 ? has_tacho : f == 3 ? cardputer : f == 5 ? has_netscan : f == 6 ? has_mag : f == STEP_TEST ? false : true;
}
}  // namespace funcs
