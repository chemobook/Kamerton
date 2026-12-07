#include "log_ring.h"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>

namespace log_ring {
namespace {
char *s_buf = nullptr;
size_t s_size = 0;
size_t s_head = 0;          // next write position
bool s_wrapped = false;
portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
std::atomic<bool> s_console{true};
vprintf_like_t s_prev = nullptr;

void append(const char *text, size_t n) {
    if (!s_buf) return;
    portENTER_CRITICAL(&s_lock);
    for (size_t i = 0; i < n; ++i) {
        s_buf[s_head++] = text[i];
        if (s_head == s_size) { s_head = 0; s_wrapped = true; }
    }
    portEXIT_CRITICAL(&s_lock);
}

int hook(const char *fmt, va_list args) {
    char line[256];
    va_list copy;
    va_copy(copy, args);
    int n = vsnprintf(line, sizeof(line), fmt, copy);
    va_end(copy);
    if (n > 0) append(line, std::min<size_t>(size_t(n), sizeof(line) - 1));
    if (s_console.load() && s_prev) return s_prev(fmt, args);
    return n;
}
}  // namespace

void init() {
    s_size = 24 * 1024;
    s_buf = static_cast<char *>(heap_caps_malloc(s_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!s_buf) {  // still useful, just shorter
        s_size = 4096;
        s_buf = static_cast<char *>(malloc(s_size));
    }
    s_prev = esp_log_set_vprintf(hook);
}

void set_console(bool enabled) { s_console = enabled; }

std::string dump() {
    std::string out;
    if (!s_buf) return out;
    portENTER_CRITICAL(&s_lock);
    size_t head = s_head;
    bool wrapped = s_wrapped;
    portEXIT_CRITICAL(&s_lock);
    // A concurrent writer can tear one line at the seam; that is acceptable.
    out.reserve(wrapped ? s_size : head);
    if (wrapped) out.append(s_buf + head, s_size - head);
    out.append(s_buf, head);
    return out;
}
}  // namespace log_ring
