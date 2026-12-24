// BMI270 inside the StickS3 (I2C 0x68 on the internal bus G47/G48).
// M5Unified has already uploaded the BMI270 config blob in M5.begin(); here we
// only switch the accelerometer to 1600 Hz, performance filter, the chosen
// range, gyro off, and stream it through the 2 KB FIFO (headerless, 6 bytes
// per frame). The FIFO holds ~210 ms, read every 10 ms.
#include <M5Unified.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>

#include <algorithm>
#include <cstring>

#include "bus.h"
#include "sensor.h"

namespace sensor {
namespace {
const char *TAG = "bmi270";

constexpr uint8_t REG_CHIP_ID = 0x00, REG_ERR = 0x02, REG_STATUS = 0x03, REG_SENSORTIME0 = 0x18, REG_FIFO_LEN0 = 0x24,
                  REG_FIFO_DATA = 0x26, REG_ACC_CONF = 0x40, REG_ACC_RANGE = 0x41, REG_FIFO_DOWNS = 0x45,
                  REG_FIFO_CONFIG0 = 0x48, REG_FIFO_CONFIG1 = 0x49, REG_PWR_CONF = 0x7C, REG_PWR_CTRL = 0x7D,
                  REG_CMD = 0x7E;
constexpr uint8_t CMD_FIFO_FLUSH = 0xB0;
constexpr uint32_t I2C_HZ = 400000;
constexpr int FIFO_BYTES = 2048;
constexpr int FRAME = 6;
constexpr double TICK_S = 39.0625e-6;   // SENSORTIME: 24 bit, 39.0625 us a step (1600 Hz = exactly 16 steps a sample)
constexpr int CHUNK = 42 * FRAME;   // bytes per I2C burst (keeps transactions short)

class Bmi270 : public Driver {
public:
    bool begin(const Config &c, std::string &err) override {
        std::lock_guard<std::recursive_mutex> l(bus::i2c);
        addr_ = 0;
        for (uint8_t a : {uint8_t(0x68), uint8_t(0x69)}) {
            if (M5.In_I2C.readRegister8(a, REG_CHIP_ID, I2C_HZ) == 0x24) { addr_ = a; break; }
        }
        if (!addr_) {
            err = "BMI270 не отвечает";
            return false;
        }
        int r = c.range_g >= 16 ? 3 : c.range_g >= 8 ? 2 : c.range_g >= 4 ? 1 : 0;
        range_g_ = 2 << r;
        scale_ = float(range_g_) / 32768.0f;
        bool ok = true;
        ok &= wr(REG_PWR_CONF, 0x00);                    // advanced power save off (needed for 1600 Hz)
        vTaskDelay(pdMS_TO_TICKS(2));
        ok &= wr(REG_PWR_CTRL, 0x04);                    // accel on, gyro/aux/temp off
        // ACC_CONF: filter_perf=1, bwp=normal(2), odr=1600 Hz (0x0C)
        ok &= wr(REG_ACC_CONF, uint8_t(0x80 | (2 << 4) | 0x0C));
        ok &= wr(REG_ACC_RANGE, uint8_t(r));
        ok &= wr(REG_FIFO_DOWNS, 0x80);                  // filtered data, no downsampling
        ok &= wr(REG_FIFO_CONFIG0, 0x00);                // stream mode (keep newest)
        ok &= wr(REG_FIFO_CONFIG1, 0x40);                // accel only, headerless
        ok &= wr(REG_CMD, CMD_FIFO_FLUSH);
        vTaskDelay(pdMS_TO_TICKS(5));
        uint8_t conf = M5.In_I2C.readRegister8(addr_, REG_ACC_CONF, I2C_HZ);
        uint8_t e = M5.In_I2C.readRegister8(addr_, REG_ERR, I2C_HZ);
        if (!ok || conf != uint8_t(0x80 | (2 << 4) | 0x0C) || (e & 0x1F)) {
            ESP_LOGE(TAG, "config failed: ok %d ACC_CONF 0x%02x ERR 0x%02x", ok, conf, e);
            err = "BMI270: ошибка настройки";
            return false;
        }
        ESP_LOGI(TAG, "at 0x%02x: 1600 Hz, +-%d g, FIFO stream", addr_, range_g_);
        return true;
    }

    int read(float *xyz, int max_frames, bool &overflow) override {
        overflow = false;
        have_clock_ = false;
        uint8_t buf[CHUNK];
        int total = 0;
        std::lock_guard<std::recursive_mutex> l(bus::i2c);
        uint8_t len_raw[2];
        if (!M5.In_I2C.readRegister(addr_, REG_FIFO_LEN0, len_raw, 2, I2C_HZ)) return -1;
        int avail = (len_raw[0] | (len_raw[1] << 8)) & 0x3FFF;
        if (avail >= FIFO_BYTES - 2 * FRAME) overflow = true;   // stream mode dropped old data
        // The sensor's clock right after the FIFO length: frames produced = those already given out + those waiting now.
        // (A second or two of this gives the true sample rate; the host's clock only sees it through the polling jitter.)
        uint8_t tb[3];
        if (M5.In_I2C.readRegister(addr_, REG_SENSORTIME0, tb, 3, I2C_HZ)) {
            uint32_t t = tb[0] | (tb[1] << 8) | (tb[2] << 16);
            if (have_tick_) ticks_ += (t - last_tick_) & 0xFFFFFF;   // unwraps the 24 bit counter (every 655 s)
            last_tick_ = t, have_tick_ = true;
            if (!overflow) {
                clock_s_ = double(ticks_) * TICK_S;
                clock_frames_ = given_ + uint64_t(avail / FRAME);
                have_clock_ = true;
            }
        }
        int want = std::min(avail / FRAME, max_frames) * FRAME;
        while (want > 0) {
            int n = std::min(want, CHUNK);
            if (!M5.In_I2C.readRegister(addr_, REG_FIFO_DATA, buf, n, I2C_HZ)) {
                given_ += uint64_t(total);
                have_clock_ = false;
                return total ? total : -1;
            }
            for (int i = 0; i < n; i += FRAME) {
                int16_t x = int16_t(buf[i] | (buf[i + 1] << 8));
                int16_t y = int16_t(buf[i + 2] | (buf[i + 3] << 8));
                int16_t z = int16_t(buf[i + 4] | (buf[i + 5] << 8));
                if (x == -32768 && y == -32768 && z == -32768) continue;   // empty-FIFO filler
                xyz[total * 3 + 0] = x * scale_;
                xyz[total * 3 + 1] = y * scale_;
                xyz[total * 3 + 2] = z * scale_;
                ++total;
            }
            want -= n;
        }
        given_ += uint64_t(total);
        return total;
    }

    bool clock(double &seconds, uint64_t &frames) override {
        if (!have_clock_) return false;
        seconds = clock_s_, frames = clock_frames_;
        return true;
    }

    void end() override {
        std::lock_guard<std::recursive_mutex> l(bus::i2c);
        if (addr_) {
            wr(REG_FIFO_CONFIG1, 0x00);
            wr(REG_PWR_CTRL, 0x00);
        }
    }

    Info info() const override {
        Info i;
        i.name = "BMI270 (встроенный)";
        i.rate_hz = 1600;
        i.bandwidth_hz = 740;   // -3 dB, performance mode, normal filter
        i.range_g = range_g_;
        i.lsb_mg = range_g_ * 1000.0f / 32768.0f;
        i.poll_ms = 10;
        return i;
    }

private:
    bool wr(uint8_t reg, uint8_t v) {
        bool ok = M5.In_I2C.writeRegister8(addr_, reg, v, I2C_HZ);
        esp_rom_delay_us(500);   // BMI270 needs >450 us between writes in low power
        return ok;
    }

    uint8_t addr_ = 0;
    uint64_t given_ = 0, ticks_ = 0, clock_frames_ = 0;   // frames handed out; sensor steps since the first read
    double clock_s_ = 0;
    uint32_t last_tick_ = 0;
    bool have_tick_ = false, have_clock_ = false;
    int range_g_ = 4;
    float scale_ = 4.0f / 32768.0f;
};
}  // namespace

std::unique_ptr<Driver> make_bmi270() { return std::make_unique<Bmi270>(); }
}  // namespace sensor
