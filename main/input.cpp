#include "input.h"

#include <M5Unified.h>
#include <esp_log.h>
#include <esp_timer.h>

#include <algorithm>
#include <string>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "analysis.h"
#include "bridge.h"
#include "bridge_mode.h"
#include "bus.h"
#include "config.h"
#include "keyboard.h"
#include "net.h"
#include "guide.h"
#include "idle.h"
#include "orient.h"
#include "power.h"
#include "settings.h"
#include "sdcard.h"
#include "soundmeter.h"
#include "soundtest.h"
#include "tacho.h"
#include "ui.h"

namespace input {
namespace {
const char *TAG = "input";

// Keyboard (Cardputer ADV). Functions: , and / (left/right arrows) or Tab; 1-4 jump to one.
// Pages inside a function: ; and . (up/down arrows). Enter/Space: pause; resuming starts a new reading.
// Network mode: arrows up/down, Enter, Esc or Backspace = back. R: reset averaging. W: add a Wi-Fi network (name, then password, Enter after each; Esc cancels).
struct Typing {
    int step = 0;              // 0 none, 1 network name, 2 password
    std::string ssid, pass;
};
Typing s_typing;

void typing_show() {
    bool en = settings::en();
    if (s_typing.step == 1)
        ui::entry(en ? "Wi-Fi: network name" : "Wi-Fi: имя сети", s_typing.ssid,
                  en ? "Enter: next, Esc (Fn+`): cancel" : "Enter: дальше, Esc (Fn+`): отмена");
    else
        // Only the last letter shows: enough to see the key was right, not enough to read the password.
        ui::entry(en ? "Wi-Fi: password" : "Wi-Fi: пароль",
                  s_typing.pass.empty() ? "" : std::string(s_typing.pass.size() - 1, '*') + s_typing.pass.back(),
                  (en ? "for " : "для ") + s_typing.ssid + (en ? ". Enter: connect, Esc (Fn+`): cancel" : ". Enter: подключиться, Esc (Fn+`): отмена"));
}

// Long press of the front button (Enter on the Cardputer): the figures stand still; again: they go on, averaged from scratch.
void pause_toggle() {
    bool en = settings::en();
    if (!analysis::frozen()) {
        analysis::freeze(true);
        ui::toast(en ? "Readings frozen" : "Показания заморожены");
    } else {
        analysis::freeze(false);
        analysis::restart();
        tacho::reset();
        ui::toast(en ? "Readings live" : "Показания идут");
    }
}

// The shaft to the next sensor axis (the Axes page of the vibration meter, key A on the Cardputer).
void shaft_step() {
    bool en = settings::en();
    analysis::Result r = analysis::latest(false);
    if (!r.ori.known) {
        ui::toast(en ? "Axes unknown: hold the device still" : "Оси не определены: прибор неподвижно");
        return;
    }
    int s = orient::next_shaft(r.ori.shaft);
    settings::update([s](Config &c) { c.shaft = uint8_t(s); });
    static const char *const RU[] = {"Вал вдоль прибора", "Вал поперёк прибора", "Вал сквозь экран"};
    static const char *const EN[] = {"Shaft along the device", "Shaft across the device", "Shaft through the screen"};
    ui::toast(s == r.ori.up ? (en ? "Shaft vertical" : "Вал вертикальный") : (en ? EN[s] : RU[s]));
}
// The Network screen's keys; false: not one of them.
bool net_key(int k) {
    std::string ssid;
    ui::NetKey r = ui::net_key(k, ssid);
    if (r == ui::NetKey::PASSWORD) {
        s_typing = Typing();
        s_typing.step = 2;
        s_typing.ssid = ssid;
        typing_show();
    }
    return r != ui::NetKey::NO;
}

// Short press of the front button (down arrow on the Cardputer): the next page of the function.
void front_click() {
    if (bridge::mode()) {   // the Bridge mode: only the next Bridge screen
        if (bridge::key_in_mode(true, false) == bridge::Key::NEXT_PAGE) ui::page_step(1);
        return;
    }
    if (ui::page() == 18 && ui::guide_click()) ui::show_page(18);   // the step-by-step measurement: the next choice
    else ui::page_step(1);
}

// Long press (Enter on the Cardputer): pause, or a new reading; on the sound level meter it records the
// background instead (or forgets it), on the Bridge it takes the position now for 0.
void front_hold() {
    if (ui::manual_measure()) return;   // the stick: held on the first page of an instrument = a measurement, kept on the stick
    if (bridge::mode()) {   // a long press of the big button leaves the Bridge mode
        if (bridge::key_in_mode(true, true) == bridge::Key::EXIT) {
            ui::bridge_mode(false);
            ui::toast(settings::en() ? "Inclinometer mode off" : "Режим «Инклинометр» выключен");
        }
        return;
    }
    if (ui::graph_hold()) return;   // a graph page: the next time scale
    if (ui::func() == 5) {    // Network (Cardputer)
        net_key(keyboard::ENTER);
        return;
    }
    if (ui::func() == 6) {    // Magnetometer: the action of the page (zero, reference, recording)
        ui::mag_hold();
        return;
    }
    if (ui::page() == 18) {   // the step-by-step measurement: take the choice
        ui::guide_hold();
        ui::show_page(18);
        return;
    }
    if (ui::page() == 16) {   // the Axes page
        shaft_step();
        return;
    }
    if (ui::page() == 12 || ui::page() == 13) {
        bridge::zero_here();
        ui::toast(settings::en() ? "This position is 0" : "Принято за 0");
        return;
    }
    if (ui::page() == 6) {
        bool en = settings::en();
        if (!soundmeter::background_toggle()) ui::toast(en ? "Background off" : "Фон сброшен");   // the start shows on the page
        return;
    }
    if (ui::func() == 4) {   // Settings: nothing to pause. Enter steps through the address and the QR codes; on the
        if (board::KEYBOARD) ui::page_step(1);   // stick a short press does, and a long one does nothing.
        return;
    }
    if (ui::func() == 2) return;   // sound level meter test: nothing to pause
    if (ui::func() == 1) {         // tachometer: the vibration analysis is not shown here, so only a new reading
        tacho::reset();
        ui::toast(settings::en() ? "New reading" : "Новый замер");
        return;
    }
    if (board::HAS_VIBRO) pause_toggle();
}

void on_key(int k) {
    bool en = settings::en();
    if (s_typing.step) {
        std::string &v = s_typing.step == 1 ? s_typing.ssid : s_typing.pass;
        if (k == keyboard::ESC) {
            s_typing = Typing();
            ui::entry_end();
            return;
        }
        if (k == keyboard::BACKSPACE || k == keyboard::DEL) {
            if (!v.empty()) v.pop_back();
        } else if (k == keyboard::ENTER) {
            if (s_typing.step == 1 && !s_typing.ssid.empty()) {
                s_typing.step = 2;
            } else if (s_typing.step == 2) {
                if (!s_typing.pass.empty() && s_typing.pass.size() < 8) {
                    ui::entry(en ? "8 characters at least" : "Не короче 8 знаков", std::string(s_typing.pass.size(), '*'),
                              (en ? "for " : "для ") + s_typing.ssid);
                    return;
                }
                ui::net_join(s_typing.ssid, s_typing.pass);
                s_typing = Typing();
                ui::entry_end();
                return;
            }
        } else if (k >= 32 && k < 127 && v.size() < 63) {
            v += char(k);
        }
        typing_show();
        return;
    }
    if (ui::intro_key()) return;   // boot title / key hint: any key moves on
    if (ui::func() == 5 && net_key(k)) return;
    switch (k) {
    case ',': case keyboard::LEFT: ui::func_step(-1); break;
    case '/': case keyboard::RIGHT: case keyboard::TAB: ui::func_step(1); break;
    case ';': case keyboard::UP: ui::page_step(-1); break;
    case '.': case keyboard::DOWN: front_click(); break;
    case ' ': case keyboard::ENTER: front_hold(); break;
    case 's': case 'S':
        if (!board::HAS_VIBRO) break;
        if (sdcard::recording()) {
            sdcard::rec_stop();
            ui::toast(settings::en() ? "Recording saved" : "Запись сохранена");
        } else {
            std::string err;
            if (sdcard::rec_start(err, settings::en())) ui::toast(settings::en() ? "Recording to SD" : "Запись на SD");
            else ui::toast(err);
        }
        break;
    case 'a': case 'A':
        if (ui::func() == 0) shaft_step();
        break;
    case 'w': case 'W':
        s_typing = Typing();
        s_typing.step = 1;
        typing_show();
        break;
    case '1': case '2': case '3': case '4': case '5': ui::show_func_key(k - '1'); break;
    default: break;
    }
}

void task(void *) {
    int64_t batt_at = 0;
    M5.BtnA.setHoldThresh(cfg::HOLD_MS);
    M5.BtnB.setHoldThresh(cfg::HOLD_MS);
    if (board::KEYBOARD) {
        std::lock_guard<std::recursive_mutex> l(bus::i2c);
        keyboard::begin();
    }
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(10));
        bool a_click, a_hold, a_down, b_click, b_hold;
        int keys[8], nk = 0;
        {
            std::lock_guard<std::recursive_mutex> l(bus::i2c);
            M5.update();
            int64_t now = esp_timer_get_time();
            if (now - batt_at > 5000000) {   // the only place the power chip is polled
                batt_at = now;
                power::poll();
            }
            a_click = M5.BtnA.wasClicked();
            a_hold = M5.BtnA.wasHold();
            a_down = M5.BtnA.isPressed();
            b_click = M5.BtnB.wasClicked();
            b_hold = M5.BtnB.wasHold();
            keyboard::Event e;
            while (nk < 8 && keyboard::next(e))
                if (e.down) keys[nk++] = e.key;
        }
        // Standby: the first press only wakes the stick, and is used up with the rest of that press.
        static bool s_swallow = false;
        bool any_down = a_down || M5.BtnB.isPressed();
        bool any = a_click || a_hold || a_down || b_click || b_hold || any_down || nk > 0;
        if (idle::active()) {
            // Standby: the big button wakes the stick (that press is used up); the side one turns the tips: it moves the
            // switch-off, but does not wake. With the screen off (the stub on USB) both wake it.
            if (idle::deep() ? any : (a_click || a_hold || a_down)) { idle::touch(); s_swallow = true; }
            else if (b_click) { idle::next_tip(); idle::activity(); }
            continue;
        }
        if (s_swallow) { if (!any_down) s_swallow = false; continue; }
        if (any) idle::touch();
        for (int i = 0; i < nk; ++i) on_key(keys[i]);
        // Front button: pages, hold to pause. Side button: functions, hold to go back.
        if ((a_click || a_hold || b_click || b_hold) && ui::intro_key()) continue;
        // The magnetometer's first page: two clicks zero, one goes on to the next page once no second click came (only here the page waits).
        static int64_t s_click_at = 0;
        const int64_t tnow = esp_timer_get_time();
        if (a_click) {
            if (ui::mag_first_page()) {
                if (s_click_at && tnow - s_click_at < 450000) s_click_at = 0, ui::mag_zero_now();
                else s_click_at = tnow;
            } else {
                s_click_at = 0;
                front_click();
            }
        }
        if (s_click_at && tnow - s_click_at >= 450000) {
            s_click_at = 0;
            if (ui::mag_first_page()) front_click();
        }
        if (a_hold) front_hold();
        if (a_down) soundmeter::background_hold();
        if (b_click && bridge::key_in_mode(false, false) == bridge::Key::NONE && !bridge::mode()) ui::func_step(1);
        if (b_hold && bridge::key_in_mode(false, true) == bridge::Key::NONE && !bridge::mode()) ui::func_step(-1);
    }
}
}  // namespace

void start() {
    if (xTaskCreatePinnedToCore(task, "input", 4096, nullptr, 5, nullptr, 1) != pdPASS)
        ESP_LOGE(TAG, "No memory for input");
}
}  // namespace input
