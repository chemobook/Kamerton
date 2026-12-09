// LIS3DSH (ST), external, 4-wire SPI on the Hat2 header (pins in settings,
// defaults: SCK G6, MOSI/SDA G7, MISO/SDO G8, CS G5, power 3V3 + GND).
// 1600 Hz, anti-alias filter 400 Hz, FIFO 32 samples in stream mode
// (= 20 ms), so it is read every 4 ms.
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>

#include <algorithm>
#include <cstring>

#include "config.h"
#include "sensor.h"

namespace sensor {
namespace {
const char *TAG = "lis3dsh";

constexpr uint8_t REG_WHO_AM_I = 0x0F, REG_CTRL4 = 0x20, REG_CTRL5 = 0x24, REG_CTRL6 = 0x25, REG_OUT_X_L = 0x28,
                  REG_FIFO_CTRL = 0x2E, REG_FIFO_SRC = 0x2F;
constexpr spi_host_device_t HOST = SPI2_HOST;   // SPI3 drives the display (M5GFX, StickS3)

class Lis3dsh : public Driver {
public:
    bool begin(const Config &c, std::string &err) override {
        spi_bus_config_t bc = {};
        bc.mosi_io_num = c.pin_mosi;
        bc.miso_io_num = c.pin_miso;
        bc.sclk_io_num = c.pin_sck;
        bc.quadwp_io_num = -1;
        bc.quadhd_io_num = -1;
        bc.max_transfer_sz = 64;
        esp_err_t e = spi_bus_initialize(HOST, &bc, SPI_DMA_DISABLED);
        if (e == ESP_ERR_INVALID_STATE) e = ESP_OK, shared_ = true;   // set up by the SD card (Cardputer)
        if (e != ESP_OK) {
            err = "LIS3DSH: SPI не запустился";
            ESP_LOGE(TAG, "spi_bus_initialize: %s", esp_err_to_name(e));
            return false;
        }
        bus_ = !shared_;
        spi_device_interface_config_t dc = {};
        dc.address_bits = 8;
        dc.mode = 3;                      // CPOL=1, CPHA=1
        dc.clock_speed_hz = cfg::LIS_SPI_HZ;
        dc.spics_io_num = c.pin_cs;
        dc.queue_size = 1;
        if (spi_bus_add_device(HOST, &dc, &dev_) != ESP_OK) {
            err = "LIS3DSH: SPI не запустился";
            return false;
        }
        uint8_t id = rd8(REG_WHO_AM_I);
        if (id != 0x3F) {
            ESP_LOGE(TAG, "WHO_AM_I 0x%02x (expected 0x3F). Check wiring: SCK G%d, MOSI G%d, MISO G%d, CS G%d", id,
                     c.pin_sck, c.pin_mosi, c.pin_miso, c.pin_cs);
            err = id == 0x00 || id == 0xFF ? "LIS3DSH не найден: проверьте провода" : "LIS3DSH: чужой ID";
            return false;
        }
        wr(REG_CTRL6, 0x80);              // reboot memory content
        vTaskDelay(pdMS_TO_TICKS(10));
        int fs;
        switch (c.range_g) {
        case 2: fs = 0; range_g_ = 2; lsb_mg_ = 0.06f; break;
        case 4: fs = 1; range_g_ = 4; lsb_mg_ = 0.12f; break;
        case 6: fs = 2; range_g_ = 6; lsb_mg_ = 0.18f; break;
        case 8: fs = 3; range_g_ = 8; lsb_mg_ = 0.24f; break;
        default: fs = 4; range_g_ = 16; lsb_mg_ = 0.73f; break;
        }
        wr(REG_CTRL4, 0x97);              // ODR 1600 Hz, X Y Z on, BDU off (FIFO)
        // Anti-alias filter 400 Hz (BW = 10). At 800 Hz it sat right at the Nyquist
        // frequency of the 1600 Hz ODR: bearing noise above 800 Hz folded back into
        // the spectrum as false lines. With 400 Hz the band in use ends below 400 Hz
        // and what folds back from above 1200 Hz is well damped.
        wr(REG_CTRL5, uint8_t((2 << 6) | (fs << 3)));
        wr(REG_CTRL6, 0x50);              // FIFO on, address auto-increment
        wr(REG_FIFO_CTRL, 0x00);          // bypass: clears the FIFO
        wr(REG_FIFO_CTRL, 0x40);          // stream mode
        if (rd8(REG_CTRL4) != 0x97) {
            err = "LIS3DSH: ошибка настройки";
            return false;
        }
        ESP_LOGI(TAG, "1600 Hz, +-%d g, FIFO stream", range_g_);
        return true;
    }

    int read(float *xyz, int max_frames, bool &overflow) override {
        uint8_t src = rd8(REG_FIFO_SRC);
        overflow = src & 0x40;
        if (src & 0x20) return 0;         // empty
        int n = (src & 0x1F) + (overflow ? 1 : 0);
        n = std::min(n, max_frames);
        float k = lsb_mg_ / 1000.0f;
        for (int i = 0; i < n; ++i) {
            uint8_t b[6];
            if (!rd(REG_OUT_X_L, b, 6)) return i ? i : -1;
            xyz[i * 3 + 0] = int16_t(b[0] | (b[1] << 8)) * k;
            xyz[i * 3 + 1] = int16_t(b[2] | (b[3] << 8)) * k;
            xyz[i * 3 + 2] = int16_t(b[4] | (b[5] << 8)) * k;
        }
        return n;
    }

    void end() override {
        if (dev_) {
            wr(REG_CTRL4, 0x00);          // power down
            spi_bus_remove_device(dev_);
            dev_ = nullptr;
        }
        if (bus_) {
            spi_bus_free(HOST);
            bus_ = false;
        }
    }

    ~Lis3dsh() override { end(); }

    Info info() const override {
        Info i;
        i.name = "LIS3DSH (внешний)";
        i.rate_hz = 1600;
        i.bandwidth_hz = 400;   // anti-alias filter, see begin()
        i.range_g = range_g_;
        i.lsb_mg = lsb_mg_;
        i.poll_ms = cfg::LIS_POLL_MS;
        return i;
    }

private:
    bool rd(uint8_t reg, uint8_t *out, size_t n) {
        spi_transaction_t t = {};
        t.addr = 0x80 | reg;              // bit 7 = read
        t.length = n * 8;
        t.rxlength = n * 8;
        t.rx_buffer = out;
        return spi_device_polling_transmit(dev_, &t) == ESP_OK;
    }
    uint8_t rd8(uint8_t reg) {
        uint8_t v = 0;
        rd(reg, &v, 1);
        return v;
    }
    void wr(uint8_t reg, uint8_t v) {
        spi_transaction_t t = {};
        t.addr = reg;
        t.length = 8;
        t.tx_buffer = &v;
        spi_device_polling_transmit(dev_, &t);
    }

    spi_device_handle_t dev_ = nullptr;
    bool bus_ = false;
    bool shared_ = false;   // bus set up by someone else (SD card): never freed here
    int range_g_ = 4;
    float lsb_mg_ = 0.12f;
};
}  // namespace

std::unique_ptr<Driver> make_lis3dsh() { return std::make_unique<Lis3dsh>(); }
}  // namespace sensor
