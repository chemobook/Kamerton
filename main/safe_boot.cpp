#include "safe_boot.h"

#include <esp_attr.h>
#include <esp_core_dump.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>

#include <cstdio>

#include "config.h"

namespace safe_boot {
namespace {
const char *TAG = "safe_boot";
constexpr uint32_t MAGIC = 0x51B0C0DE;

// Survives software resets and panics, not power loss.
RTC_NOINIT_ATTR uint32_t s_magic;
RTC_NOINIT_ATTR uint32_t s_quick_crashes;

bool s_safe = false;
bool s_confirmed = false;
esp_reset_reason_t s_reason = ESP_RST_UNKNOWN;
std::string s_crash;

bool is_crash(esp_reset_reason_t r) {
    return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT ||
           r == ESP_RST_BROWNOUT;
}

void read_core_dump() {
    if (esp_core_dump_image_check() != ESP_OK) return;
    esp_core_dump_summary_t summary;
    if (esp_core_dump_get_summary(&summary) != ESP_OK) return;
    char reason[96] = "";
    esp_core_dump_get_panic_reason(reason, sizeof(reason));
    char buf[360];
    int n = snprintf(buf, sizeof(buf), "%s [%s, cause %lu, vaddr 0x%08lx] @0x%08lx", summary.exc_task, reason,
                     (unsigned long)summary.ex_info.exc_cause, (unsigned long)summary.ex_info.exc_vaddr,
                     (unsigned long)summary.exc_pc);
    for (uint32_t i = 0; i < summary.exc_bt_info.depth && i < 6 && n < int(sizeof(buf)) - 12; ++i)
        n += snprintf(buf + n, sizeof(buf) - n, " 0x%08lx", (unsigned long)summary.exc_bt_info.bt[i]);
    // Which build crashed (to match an ELF file) and whether the stack could be walked.
    if (summary.exc_bt_info.corrupted) n += snprintf(buf + n, sizeof(buf) - n, " stack?");
    snprintf(buf + n, sizeof(buf) - n, " build %.8s", (const char *)summary.app_elf_sha256);
    s_crash = buf;
    ESP_LOGW(TAG, "Last crash: %s", buf);
    esp_core_dump_image_erase();   // report each crash once
}
}  // namespace

bool begin() {
    s_reason = esp_reset_reason();
    if (s_magic != MAGIC) {
        s_magic = MAGIC;
        s_quick_crashes = 0;
    }
    if (s_reason == ESP_RST_BROWNOUT) {
        // A weak battery, not a software fault: power.cpp handles it; safe mode would not help.
    } else if (is_crash(s_reason)) {
        ++s_quick_crashes;
    } else if (s_reason == ESP_RST_POWERON || s_reason == ESP_RST_SW) {
        s_quick_crashes = 0;
    }
    s_safe = s_quick_crashes >= uint32_t(cfg::SAFE_MODE_CRASHES);
    read_core_dump();
    ESP_LOGI(TAG, "Reset: %s, quick crashes %lu%s", last_reset().c_str(), (unsigned long)s_quick_crashes,
             s_safe ? " -> SAFE MODE" : "");
    return s_safe;
}

bool safe_mode() { return s_safe; }

void tick() {
    if (s_confirmed || esp_timer_get_time() < int64_t(cfg::BOOT_OK_AFTER_MS) * 1000) return;
    s_confirmed = true;
    s_quick_crashes = 0;
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "New firmware confirmed");
    }
}

std::string last_reset() {
    switch (s_reason) {
    case ESP_RST_POWERON: return "включение";
    case ESP_RST_SW: return "перезагрузка";
    case ESP_RST_PANIC: return "сбой программы";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "зависание (watchdog)";
    case ESP_RST_BROWNOUT: return "просадка питания";
    case ESP_RST_DEEPSLEEP: return "пробуждение";
    case ESP_RST_EXT: return "кнопка сброса";
    default: return "неизвестно";
    }
}

std::string crash_info() { return s_crash; }
}  // namespace safe_boot
