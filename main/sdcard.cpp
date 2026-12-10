#include "sdcard.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdio>
#include <ctime>
#include <mutex>

#include "acq.h"
#include "config.h"
#include "settings.h"

#if defined(BOARD_CARDPUTER)
#include <driver/sdspi_host.h>
#include <driver/spi_common.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>
#include <sys/stat.h>
#endif

namespace sdcard {
namespace {
std::atomic<uint8_t> s_state{NOT_BUILT};
std::atomic<bool> s_rec{false}, s_stop{false};
std::atomic<int64_t> s_rec_t0{0};
std::mutex s_mu;
std::string s_file;
std::atomic<uint32_t> s_free_mb{0};   // as of the last mount
#if defined(BOARD_CARDPUTER)
const char *TAG = "sd";
constexpr const char *MOUNT = "/sd";
constexpr const char *DIR = "/sd/Vibroscope";
sdmmc_card_t *s_card = nullptr;

void rec_task(void *) {
    int ch = acq::main_ch();
    uint32_t sess = acq::session(ch);
    float rate = acq::rate(ch);
    std::string path;
    {
        std::lock_guard<std::mutex> l(s_mu);
        path = s_file;
    }
    constexpr int CH = 100;
    float *buf = static_cast<float *>(malloc(CH * 3 * sizeof(float)));
    char *io = static_cast<char *>(malloc(2048));
    FILE *f = buf && io ? fopen(path.c_str(), "w") : nullptr;
    if (!f) {
        ESP_LOGE(TAG, "open %s failed", path.c_str());
        if (f) fclose(f);
        free(buf), free(io);
        release();
        s_rec = false;
        vTaskDelete(nullptr);
    }
    setvbuf(f, io, _IOFBF, 2048);
    acq::Status st = acq::status(ch);
    fprintf(f, "# Kamerton %s, %s, %.3f Hz, +-%d g\nt_s,x_g,y_g,z_g\n", VIBRO_VERSION, st.info.name, rate, st.info.range_g);
    uint64_t next = acq::head(ch), first = next;
    bool ok = true;
    while (!s_stop && ok) {
        vTaskDelay(pdMS_TO_TICKS(60));
        while (acq::head(ch) >= next + CH && ok) {
            if (acq::session(ch) != sess || !acq::copy(ch, next, CH, buf, sess)) { ok = false; break; }
            for (int i = 0; i < CH; ++i)
                if (fprintf(f, "%.5f,%.5f,%.5f,%.5f\n", double(next - first + i) / rate, buf[i * 3], buf[i * 3 + 1], buf[i * 3 + 2]) < 0) {
                    ok = false;                       // card full or pulled out
                    break;
                }
            next += CH;
        }
    }
    fclose(f);
    free(buf), free(io);
    {
        uint64_t total = 0, fr = 0;
        if (esp_vfs_fat_info(MOUNT, &total, &fr) == ESP_OK) s_free_mb = uint32_t(fr / (1024 * 1024));
    }
    ESP_LOGI(TAG, "recording %s ended (%s), %.1f s", path.c_str(), ok ? "stopped" : "error", double(next - first) / rate);
    release();
    s_rec = false;
    vTaskDelete(nullptr);
}
#endif
}  // namespace

#if defined(BOARD_CARDPUTER)
namespace {
int s_users = 0;              // mounted while someone uses the card: costs ~10 KB of RAM
std::mutex s_mmu;

esp_err_t mount_now() {
    spi_bus_config_t bc = {};
    bc.mosi_io_num = 14;
    bc.miso_io_num = 39;
    bc.sclk_io_num = 40;
    bc.quadwp_io_num = -1;
    bc.quadhd_io_num = -1;
    bc.max_transfer_sz = 1024;
    // The SD slot shares the EXT header SPI pins with the optional LIS3DSH: one bus for both.
    esp_err_t e = spi_bus_initialize(SPI2_HOST, &bc, SPI_DMA_CH_AUTO);
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return e;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    host.max_freq_khz = 20000;
    sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev.gpio_cs = GPIO_NUM_12;
    dev.host_id = SPI2_HOST;
    esp_vfs_fat_mount_config_t mc = {};
    mc.format_if_mount_failed = false;               // never wipe a user's card
    mc.max_files = 1;
    mc.allocation_unit_size = 16 * 1024;
    return esp_vfs_fat_sdspi_mount(MOUNT, &host, &dev, &mc, &s_card);
}
}  // namespace

bool use() {
    std::lock_guard<std::mutex> l(s_mmu);
    if (s_users == 0) {
        esp_err_t e = mount_now();
        if (e != ESP_OK) {
            // ESP_FAIL: no FAT32 on it; timeouts / invalid response: no card in the slot.
            s_state = e == ESP_FAIL ? BAD : NONE;
            ESP_LOGW(TAG, "no card: %s", esp_err_to_name(e));
            return false;
        }
        s_state = OK;
    }
    ++s_users;
    return true;
}

void release() {
    std::lock_guard<std::mutex> l(s_mmu);
    if (s_users > 0 && --s_users == 0) {
        esp_vfs_fat_sdcard_unmount(MOUNT, s_card);
        s_card = nullptr;
    }
}
#else
bool use() { return false; }
void release() {}
#endif

void start() {
#if defined(BOARD_CARDPUTER)
    s_state = NONE;
    if (use()) {
        mkdir(DIR, 0775);
        mkdir("/sd/Vibroscope/rec", 0775);
        uint64_t total = 0, fr = 0;
        esp_vfs_fat_info(MOUNT, &total, &fr);
        s_free_mb = uint32_t(fr / (1024 * 1024));
        ESP_LOGI(TAG, "card %s, %u MB free", s_card->cid.name, unsigned(s_free_mb));
        release();
    }
#endif
}

State state() { return State(s_state.load()); }

uint32_t free_mb() { return s_state == OK ? s_free_mb.load() : 0; }

std::string status_text(bool en) {
    switch (state()) {
    case OK: {
        uint32_t mb = free_mb();
        return "SD " + (mb >= 1024 ? std::to_string(mb / 1024) + (en ? " GB free" : " ГБ свободно") : std::to_string(mb) + (en ? " MB free" : " МБ свободно"));
    }
    case BAD: return en ? "SD: not FAT32 or damaged" : "SD: не FAT32 или повреждена";
    case NONE: return en ? "no SD: long recordings off" : "нет SD: длинных записей нет";
    default: return "";
    }
}

bool rec_start(std::string &err) {
#if defined(BOARD_CARDPUTER)
    if (s_rec) return true;
    if (!board::HAS_VIBRO) { err = settings::en() ? "no vibration meter on this device" : "на этом приборе нет виброметра"; return false; }
    if (!acq::status(acq::main_ch()).running) { err = settings::en() ? "sensor not running" : "датчик не запущен"; return false; }
    if (!use()) { err = status_text(settings::en()); return false; }
    time_t now = time(nullptr);
    tm t;
    localtime_r(&now, &t);
    char name[64];
    if (t.tm_year > 120) strftime(name, sizeof(name), "/sd/Vibroscope/rec/%Y%m%d-%H%M%S.csv", &t);
    else snprintf(name, sizeof(name), "/sd/Vibroscope/rec/boot-%llu.csv", (unsigned long long)(esp_timer_get_time() / 1000000));
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_file = name;
    }
    s_stop = false;
    s_rec = true;
    s_rec_t0 = esp_timer_get_time();
    if (xTaskCreatePinnedToCore(rec_task, "sdrec", 4096, nullptr, 2, nullptr, 0) != pdPASS) {
        release();
        s_rec = false;
        err = settings::en() ? "no memory" : "нет памяти";
        return false;
    }
    return true;
#else
    err = "no SD slot";
    return false;
#endif
}

void rec_stop() { s_stop = true; }
bool recording() { return s_rec; }
int rec_seconds() { return s_rec ? int((esp_timer_get_time() - s_rec_t0) / 1000000) : 0; }
std::string rec_file() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_file;
}
}  // namespace sdcard
