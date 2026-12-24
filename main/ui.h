#pragma once
// Screens on the 240x135 display (8-bit canvas, pushed when something changes):
//   Обзор   velocity RMS with the ISO zone, peak line, kurtosis, HF energy
//   Спектр  velocity spectrum of the headline axis
//   Сигнал  live waveform of the three axes
//   Сеть    address for the phone, Wi-Fi, clients, version
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ui {
void start();
// Full-screen battery message (boot check, shutdown); the normal screens stop.
void power_screen(const std::string &title, const std::string &line1, const std::string &line2, int level,
                  uint8_t brightness);
// Functions (Виброметр, Тахометр, Шумомер, Связь) and the pages inside the current one.
void func_step(int dir);
void show_func(int f, bool from_web = false);          // 0 vibration, 1 tachometer, 2 sound, 3 link; from_web: the stick's Bridge screens too (the Bridge tab of the page)
int func();
int pages_in_func();
void page_step(int dir);        // next/previous page inside the current function
void toast(const std::string &text);
// Long press of the big button on a Magnetometer page (stick): zero / save the reference / start or stop the recording.
void mag_hold();
// Stick: the big button held on the first page of an instrument (vibration, tachometer, sound level, magnetometer) takes a measurement
// that is kept on the stick (records.h). false: not on such a page (or not the stick): the caller does what it did before.
bool manual_measure();
// The magnetometer's first page: a click waits there for a second one (two clicks zero, one goes on to the next page).
bool mag_first_page();
void mag_zero_now();
// Long press of the big button on a graph page (stick): the next time scale. false = this is not a graph page.
bool graph_hold();
// The blue button / a long press of it on the measurement screens (page 18); click: false = go on to the next page of the function.
bool guide_click();
void guide_hold();
// Copy of the screen (240x135, RGB332), for /api/screen.bmp.
void snapshot(std::vector<uint8_t> &out, int &w, int &h);
// The same, one row at a time (RGB332), with the screen held; stop by returning false.
void snapshot_rows(const std::function<bool(const uint8_t *row, int w, int h, int y)> &fn);
// Shows screen `page`: 0 overview, 1 spectrum, 2 waveform, 3 network, 4 Telegram, 5 IR tachometer (stick), 6 sound.
void show_page(int page);
void bridge_mode(bool on);      // the Bridge mode: the Bridge screens on (the browser asked) or back to where the stick was
int page();
// Network mode (Cardputer): a key on its screen. PASSWORD = ask for the password of `ssid`, then net_join().
enum class NetKey { NO, USED, PASSWORD };
NetKey net_key(int key, std::string &ssid);
void net_join(const std::string &ssid, const std::string &pass);
bool boot_link();          // after a start: the phone address shows, nobody has changed the page yet
bool intro_key();
void show_func_key(int n);   // n-th available function (Cardputer keys 1..)               // a key on the boot title / key hint: moves on; true = the key is used up
// Keyboard text entry (Cardputer): a title, the value typed so far, a hint; until entry_end().
void entry(const std::string &title, const std::string &value, const std::string &hint);
void entry_end();
}
