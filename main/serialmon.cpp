#include "serialmon.h"

#include "config.h"

#if defined(BOARD_CARDPUTER)
#include <driver/gpio.h>
#include <driver/uart.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "settings.h"

namespace serialmon {
namespace {
const char *TAG = "serialmon";
constexpr uart_port_t PORT = UART_NUM_1;       // 0 is the console
constexpr size_t RING = 4096;
constexpr int64_t KEEP_US = 3000000;            // the UART stays on this long after the last keep()

uint8_t s_ring[RING];
std::mutex s_mu;                                // the ring
std::atomic<uint32_t> s_head{0}, s_total{0}, s_err{0}, s_lost{0}, s_epoch{1};
std::atomic<int64_t> s_want_until{0};
std::atomic<bool> s_running{false}, s_detect_req{false}, s_detecting{false}, s_clear_req{false};
std::atomic<uint32_t> s_detect_baud{0};
std::atomic<int> s_detect_result{0};
QueueHandle_t s_q = nullptr;

struct Applied {
    uint32_t baud = 0;
    int bits = 0, par = 0, stop = 0, pin = -1;
};

uart_word_length_t word_len(int bits) {
    return bits <= 5 ? UART_DATA_5_BITS : bits == 6 ? UART_DATA_6_BITS : bits == 7 ? UART_DATA_7_BITS : UART_DATA_8_BITS;
}
uart_parity_t parity_of(int p) { return p == 1 ? UART_PARITY_EVEN : p == 2 ? UART_PARITY_ODD : UART_PARITY_DISABLE; }

void push(const uint8_t *d, size_t n) {
    std::lock_guard<std::mutex> l(s_mu);
    uint32_t h = s_head.load();
    for (size_t i = 0; i < n; ++i) s_ring[(h + i) % RING] = d[i];
    s_head = h + uint32_t(n);
    s_total += uint32_t(n);
}

bool install(const Config &c, Applied &ap) {
    uart_config_t uc = {};
    uc.baud_rate = int(c.ser_baud);
    uc.data_bits = word_len(c.ser_bits);
    uc.parity = parity_of(c.ser_par);
    uc.stop_bits = c.ser_stop == 2 ? UART_STOP_BITS_2 : UART_STOP_BITS_1;
    uc.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    uc.source_clk = UART_SCLK_DEFAULT;
    if (uart_driver_install(PORT, 2048, 0, 20, &s_q, 0) != ESP_OK) {
        ESP_LOGE(TAG, "No memory for the UART driver");
        s_q = nullptr;
        return false;
    }
    uart_param_config(PORT, &uc);
    uart_set_pin(PORT, UART_PIN_NO_CHANGE, c.ser_pin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    gpio_set_pull_mode(gpio_num_t(c.ser_pin), GPIO_PULLUP_ONLY);   // a loose wire reads as an idle line, not as noise
    ap = {c.ser_baud, c.ser_bits, c.ser_par, c.ser_stop, c.ser_pin};
    s_running = true;
    ESP_LOGI(TAG, "UART on G%d, %s", c.ser_pin, format_name(c.ser_baud, c.ser_bits, c.ser_par, c.ser_stop).c_str());
    return true;
}

void uninstall() {
    uart_driver_delete(PORT);
    s_q = nullptr;
    s_running = false;
}

void apply(const Config &c, Applied &ap) {
    if (c.ser_baud != ap.baud) uart_set_baudrate(PORT, c.ser_baud);
    if (c.ser_bits != ap.bits) uart_set_word_length(PORT, word_len(c.ser_bits));
    if (c.ser_par != ap.par) uart_set_parity(PORT, parity_of(c.ser_par));
    if (c.ser_stop != ap.stop) uart_set_stop_bits(PORT, c.ser_stop == 2 ? UART_STOP_BITS_2 : UART_STOP_BITS_1);
    if (c.ser_pin != ap.pin) {
        gpio_reset_pin(gpio_num_t(ap.pin));
        uart_set_pin(PORT, UART_PIN_NO_CHANGE, c.ser_pin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        gpio_set_pull_mode(gpio_num_t(c.ser_pin), GPIO_PULLUP_ONLY);
    }
    ap = {c.ser_baud, c.ser_bits, c.ser_par, c.ser_stop, c.ser_pin};
    uart_flush_input(PORT);
    xQueueReset(s_q);
}

// Reads what the event announced; `sink` gets the bytes.
template <typename F> void drain(size_t size, F &&sink) {
    uint8_t buf[128];
    while (size > 0) {
        int n = uart_read_bytes(PORT, buf, std::min(size, sizeof(buf)), 0);
        if (n <= 0) break;
        sink(buf, size_t(n));
        size -= size_t(n);
    }
}

bool printable(uint8_t b) { return (b >= 32 && b < 127) || b == '\r' || b == '\n' || b == '\t'; }

void detect(Applied &ap) {
    static const uint32_t ORDER[] = {9600, 115200, 4800, 19200, 38400, 57600, 2400, 1200, 230400, 14400, 28800, 600, 300};
    Config c = settings::get();
    uint32_t best = 0;
    int best_score = 0;
    s_detecting = true;
    s_detect_result = 0;
    for (uint32_t baud : ORDER) {
        if (esp_timer_get_time() >= s_want_until.load()) break;   // the screen was left
        s_detect_baud = baud;
        uart_set_baudrate(PORT, baud);
        uart_flush_input(PORT);
        xQueueReset(s_q);
        int good = 0, bad = 0, errs = 0;
        int64_t until = esp_timer_get_time() + 1300000;
        while (esp_timer_get_time() < until) {
            uart_event_t ev;
            if (xQueueReceive(s_q, &ev, pdMS_TO_TICKS(40)) != pdTRUE) continue;
            if (ev.type == UART_DATA) drain(ev.size, [&](const uint8_t *d, size_t n) {
                for (size_t i = 0; i < n; ++i) (printable(d[i]) ? good : bad)++;
            });
            else if (ev.type == UART_FRAME_ERR || ev.type == UART_PARITY_ERR) ++errs;
            else if (ev.type == UART_FIFO_OVF || ev.type == UART_BUFFER_FULL) { uart_flush_input(PORT); xQueueReset(s_q); }
        }
        int score = good - 3 * bad - 10 * errs;
        ESP_LOGI(TAG, "auto %u: good %d bad %d err %d", unsigned(baud), good, bad, errs);
        if (good + bad >= 6 && errs <= 1 && good * 10 >= (good + bad) * 9 && score > best_score) best = baud, best_score = score;
    }
    uart_set_baudrate(PORT, best ? best : c.ser_baud);
    uart_flush_input(PORT);
    xQueueReset(s_q);
    if (best) {
        settings::update([best](Config &x) { x.ser_baud = best; });
        ap.baud = best;
    } else {
        ap.baud = c.ser_baud;
    }
    s_detect_result = best ? 1 : 2;
    s_detecting = false;
}

void task(void *) {
    Applied ap;
    uint32_t rev = 0;
    bool on = false;
    while (true) {
        bool wanted = esp_timer_get_time() < s_want_until.load();
        if (wanted && !on) {
            on = install(settings::get(), ap);
            rev = settings::revision();
            if (!on) vTaskDelay(pdMS_TO_TICKS(1000));
        } else if (!wanted && on) {
            uninstall();
            on = false;
        }
        if (s_clear_req.exchange(false)) {
            std::lock_guard<std::mutex> l(s_mu);
            s_head = 0, s_total = 0, s_err = 0, s_lost = 0;
            ++s_epoch;
        }
        if (!on) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (uint32_t r = settings::revision(); r != rev) {
            rev = r;
            apply(settings::get(), ap);
        }
        if (s_detect_req.exchange(false)) detect(ap);
        uart_event_t ev;
        if (xQueueReceive(s_q, &ev, pdMS_TO_TICKS(50)) != pdTRUE) continue;
        switch (ev.type) {
        case UART_DATA: drain(ev.size, push); break;
        case UART_FRAME_ERR:
        case UART_PARITY_ERR: ++s_err; break;
        case UART_FIFO_OVF:
        case UART_BUFFER_FULL:
            ++s_lost;
            uart_flush_input(PORT);
            xQueueReset(s_q);
            break;
        default: break;
        }
    }
}
}  // namespace

void start() {
    if (xTaskCreatePinnedToCore(task, "serialmon", 4096, nullptr, 3, nullptr, 0) != pdPASS) ESP_LOGE(TAG, "No memory for the serial monitor");
}
void keep() { s_want_until = esp_timer_get_time() + KEEP_US; }
void clear() { s_clear_req = true; }
void autodetect() { keep(); if (!s_detecting) s_detect_req = true; }

State state() {
    State s;
    s.running = s_running;
    s.detecting = s_detecting || s_detect_req;
    s.detect_baud = s_detect_baud;
    s.total = s_total, s.errors = s_err, s.lost = s_lost, s.head = s_head;
    s.epoch = s_epoch;
    s.detect_result = s_detect_result;
    return s;
}

size_t read_from(uint32_t &pos, uint8_t *out, size_t max) {
    std::lock_guard<std::mutex> l(s_mu);
    uint32_t h = s_head;
    if (pos > h) pos = h;
    if (h - pos > RING) pos = h - uint32_t(RING);
    size_t len = std::min<size_t>(max, h - pos);
    for (size_t i = 0; i < len; ++i) out[i] = s_ring[(pos + i) % RING];
    pos += uint32_t(len);
    return len;
}
}  // namespace serialmon
#else
namespace serialmon {
void start() {}
void keep() {}
void clear() {}
void autodetect() {}
State state() { return {}; }
size_t read_from(uint32_t &, uint8_t *, size_t) { return 0; }
}  // namespace serialmon
#endif

namespace serialmon {
std::string format_name(uint32_t baud, int bits, int parity, int stop) {
    char b[24];
    snprintf(b, sizeof(b), "%u %d%c%d", unsigned(baud), bits, parity == 1 ? 'E' : parity == 2 ? 'O' : 'N', stop);
    return b;
}
}  // namespace serialmon
