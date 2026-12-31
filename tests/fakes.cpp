// Fakes of the hardware and of ESP-IDF (see stubs/idf.h) and the test runner.
#include "test.h"
#include <arpa/inet.h>
#include <new>

FakeM5 M5;
namespace fake {
Bmi bmi; Lis lis; Ota ota; Http http;
std::map<std::string, std::string> nvs;
std::vector<httpd_uri_t> routes;
esp_err_t (*not_found)(httpd_req_t *, httpd_err_code_t);
int64_t now_us = 1000000;
bool restart_asked = false;
int wifi_ps = -1, alloc_fail = 0;
std::vector<std::string> ws_sent;
std::string ws_in;
unsigned random_seed = 1;
std::string firmware = "aaaa11112";
}  // namespace fake
using namespace fake;

// ---------- memory that can run out ----------
void *fake_alloc(size_t n) {
    if (alloc_fail > 0 && --alloc_fail == 0) { alloc_fail = -1; return nullptr; }   // just this one
    return malloc(n ? n : 1);
}
void *operator new(size_t n) {
    if (void *p = fake_alloc(n)) return p;
    throw std::bad_alloc();
}
void operator delete(void *p) noexcept { free(p); }
void operator delete(void *p, size_t) noexcept { free(p); }

// ---------- time, tasks ----------
int64_t esp_timer_get_time() { return now_us; }
esp_err_t esp_timer_create(const esp_timer_create_args_t *a, esp_timer_handle_t *h) {
    *h = reinterpret_cast<esp_timer_handle_t>(a->callback);
    return ESP_OK;
}
esp_err_t esp_timer_start_once(esp_timer_handle_t h, uint64_t) { reinterpret_cast<void (*)(void *)>(h)(nullptr); return ESP_OK; }
void esp_restart() { restart_asked = true; }
void vTaskDelay(uint32_t ms) { now_us += int64_t(ms) * 1000; }
int xTaskCreate(void (*fn)(void *), const char *name, uint32_t, void *arg, int, TaskHandle_t *) {
    if (!strcmp(name, "csv")) fn(arg);   // the one that ends by itself
    return pdPASS;
}
int xTaskCreatePinnedToCore(void (*)(void *), const char *, uint32_t, void *, int, TaskHandle_t *, int) { return pdPASS; }
uint32_t esp_random() { return random_seed = random_seed * 1664525u + 1013904223u; }
void esp_fill_random(void *p, size_t n) { for (size_t i = 0; i < n; ++i) static_cast<uint8_t *>(p)[i] = uint8_t(esp_random() >> 16); }
esp_err_t esp_wifi_set_ps(int v) { wifi_ps = v; return ESP_OK; }

int esp_app_get_elf_sha256(char *dst, size_t n) { return snprintf(dst, n, "%s", firmware.c_str()); }
static std::string sha256(std::string m) {
    uint32_t k[64], h[8];
    for (int n = 2, c = 0; c < 64; ++n) {
        bool prime = true;
        for (int q = 2; q * q <= n; ++q) prime &= n % q != 0;
        if (!prime) continue;
        auto root = [n](int p) {
            unsigned __int128 want = (unsigned __int128)(n) << (32 * p), lo = 0, hi = (unsigned __int128)(1) << 37;
            while (hi - lo > 1) {
                unsigned __int128 x = (lo + hi) / 2, y = x * x * (p == 3 ? x : 1);
                (y <= want ? lo : hi) = x;
            }
            return uint32_t(lo);
        };
        if (c < 8) h[c] = root(2);
        k[c++] = root(3);
    }
    uint64_t bits = m.size() * 8;
    m += char(0x80);
    while (m.size() % 64 != 56) m += char(0);
    for (int i = 7; i >= 0; --i) m += char(bits >> (i * 8));
    auto rr = [](uint32_t x, int n) { return x >> n | x << (32 - n); };
    for (size_t o = 0; o < m.size(); o += 64) {
        uint32_t w[64], v[8];
        for (int i = 0; i < 16; ++i) {
            w[i] = 0;
            for (int b = 0; b < 4; ++b) w[i] = w[i] << 8 | uint8_t(m[o + size_t(i * 4 + b)]);
        }
        for (int i = 16; i < 64; ++i)
            w[i] = (rr(w[i - 2], 17) ^ rr(w[i - 2], 19) ^ w[i - 2] >> 10) + w[i - 7] + (rr(w[i - 15], 7) ^ rr(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 16];
        memcpy(v, h, sizeof v);
        for (int i = 0; i < 64; ++i) {
            uint32_t t = v[7] + (rr(v[4], 6) ^ rr(v[4], 11) ^ rr(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
            uint32_t u = (rr(v[0], 2) ^ rr(v[0], 13) ^ rr(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            memmove(v + 1, v, 7 * sizeof *v);
            v[4] += t;
            v[0] = t + u;
        }
        for (int i = 0; i < 8; ++i) h[i] += v[i];
    }
    std::string out;
    for (uint32_t x : h) for (int s = 24; s >= 0; s -= 8) out += char(x >> s);
    return out;
}
int mbedtls_md_hmac(const mbedtls_md_info_t *, const uint8_t *key, size_t kn, const uint8_t *in, size_t n, uint8_t *out) {
    std::string k(reinterpret_cast<const char *>(key), kn), a, b;
    if (k.size() > 64) k = sha256(k);
    k.resize(64, 0);
    for (char c : k) { a += char(c ^ 0x36); b += char(c ^ 0x5c); }
    std::string r = sha256(b + sha256(a + std::string(reinterpret_cast<const char *>(in), n)));
    memcpy(out, r.data(), 32);
    return 0;
}

// ---------- NVS ----------
static std::string nvs_ns[2] = {"", ""};
esp_err_t nvs_open(const char *ns, int, nvs_handle_t *h) { nvs_ns[0] = ns; *h = 1; return ESP_OK; }
esp_err_t nvs_get_str(nvs_handle_t, const char *k, char *out, size_t *len) {
    auto it = nvs.find(nvs_ns[0] + "/" + k);
    if (it == nvs.end()) return ESP_FAIL;
    if (out) memcpy(out, it->second.c_str(), it->second.size() + 1);
    *len = it->second.size() + 1;
    return ESP_OK;
}
esp_err_t nvs_set_str(nvs_handle_t, const char *k, const char *v) { nvs[nvs_ns[0] + "/" + k] = v; return ESP_OK; }

// ---------- OTA ----------
static esp_partition_t slot{"ota_1", 0}, run{"ota_0", 0}, bad_slot{"ota_1", 0};
const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *) { slot.size = ota.slot; return &slot; }
const esp_partition_t *esp_ota_get_running_partition() { return &run; }
const esp_partition_t *esp_ota_get_last_invalid_partition() { return ota.refused.empty() ? nullptr : &bad_slot; }
esp_err_t esp_ota_get_partition_description(const esp_partition_t *, esp_app_desc_t *d) {
    snprintf(d->version, sizeof d->version, "%s", ota.refused.c_str());
    return ESP_OK;
}
esp_err_t esp_ota_get_state_partition(const esp_partition_t *, esp_ota_img_states_t *s) {
    *s = ota.pending ? ESP_OTA_IMG_PENDING_VERIFY : ESP_OTA_IMG_VALID;
    return ESP_OK;
}
esp_err_t esp_ota_mark_app_valid_cancel_rollback() { ota.marked_valid = true; return ESP_OK; }
esp_err_t esp_ota_begin(const esp_partition_t *, size_t n, esp_ota_handle_t *h) { *h = 7; ota.begin_size = n; ota.begun = ota.begin == ESP_OK; return ota.begin; }
esp_err_t esp_ota_write(esp_ota_handle_t, const void *p, size_t n) {
    if (ota.write != ESP_OK) return ota.write;
    ota.flash.insert(ota.flash.end(), static_cast<const uint8_t *>(p), static_cast<const uint8_t *>(p) + n);
    return ESP_OK;
}
esp_err_t esp_ota_end(esp_ota_handle_t) { ota.ended = true; return ota.end; }
esp_err_t esp_ota_abort(esp_ota_handle_t) { ota.aborted = true; return ESP_OK; }
esp_err_t esp_ota_set_boot_partition(const esp_partition_t *) { ota.boot_switched = true; return ESP_OK; }

// ---------- web server ----------
esp_err_t httpd_start(httpd_handle_t *h, const httpd_config_t *) { *h = &routes; return ESP_OK; }
esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t *u) { routes.push_back(*u); return ESP_OK; }
esp_err_t httpd_register_err_handler(httpd_handle_t, httpd_err_code_t, esp_err_t (*f)(httpd_req_t *, httpd_err_code_t)) { not_found = f; return ESP_OK; }
int httpd_req_recv(httpd_req_t *, char *out, size_t n) {
    if (http.timeouts > 0) { --http.timeouts; return HTTPD_SOCK_ERR_TIMEOUT; }
    if (http.pos >= http.cut) {
        if (++http.silent > 1000) { printf("    FAIL the handler waits for ever for a lost client\n"); exit(1); }
        return http.cut_code;
    }
    n = std::min({n, http.body.size() - http.pos, http.cut - http.pos, size_t(1436)});   // at most one packet
    memcpy(out, http.body.data() + http.pos, n);
    http.pos += n;
    return int(n);
}
int httpd_req_to_sockfd(httpd_req_t *) { return http.fd; }
size_t httpd_req_get_hdr_value_len(httpd_req_t *, const char *k) { return http.headers.count(k) ? http.headers[k].size() : 0; }
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *, const char *k, char *out, size_t n) {
    if (!http.headers.count(k) || http.headers[k].size() >= n) return ESP_FAIL;
    strcpy(out, http.headers[k].c_str());
    return ESP_OK;
}
esp_err_t httpd_req_get_url_query_str(httpd_req_t *r, char *out, size_t n) {
    const char *q = strchr(r->uri, '?');
    if (!q || strlen(q + 1) >= n) return ESP_FAIL;
    strcpy(out, q + 1);
    return ESP_OK;
}
esp_err_t httpd_query_key_value(const char *q, const char *k, char *out, size_t n) {
    std::string s = std::string("&") + q, key = std::string("&") + k + "=";
    size_t at = s.find(key);
    if (at == std::string::npos) return ESP_FAIL;
    std::string v = s.substr(at + key.size());
    v = v.substr(0, v.find('&'));
    if (v.size() >= n) return ESP_FAIL;
    strcpy(out, v.c_str());
    return ESP_OK;
}
static void done(int code) { if (!http.status) http.status = code; }
esp_err_t httpd_resp_set_type(httpd_req_t *, const char *t) { http.type = t; return ESP_OK; }
esp_err_t httpd_resp_set_hdr(httpd_req_t *, const char *k, const char *v) { http.out_headers[k] = v; return ESP_OK; }
esp_err_t httpd_resp_set_status(httpd_req_t *, const char *s) { http.status = atoi(s); return ESP_OK; }
esp_err_t httpd_resp_send(httpd_req_t *, const char *p, ssize_t n) { done(200); if (p) http.out.append(p, size_t(n)); return ESP_OK; }
esp_err_t httpd_resp_send_chunk(httpd_req_t *r, const char *p, ssize_t n) { return httpd_resp_send(r, p, n); }
esp_err_t httpd_resp_sendstr(httpd_req_t *r, const char *s) { return httpd_resp_send(r, s, ssize_t(strlen(s))); }
esp_err_t httpd_resp_send_err(httpd_req_t *, httpd_err_code_t c, const char *m) { http.status = c; http.out = m ? m : ""; return ESP_OK; }
esp_err_t httpd_req_async_handler_begin(httpd_req_t *r, httpd_req_t **o) { *o = r; return ESP_OK; }
esp_err_t httpd_req_async_handler_complete(httpd_req_t *) { return ESP_OK; }
esp_err_t httpd_sess_trigger_close(httpd_handle_t, int) { return ESP_OK; }
esp_err_t httpd_sess_update_lru_counter(httpd_handle_t, int) { return ESP_OK; }
esp_err_t httpd_queue_work(httpd_handle_t, void (*f)(void *), void *a) { f(a); return ESP_OK; }
int httpd_ws_get_fd_info(httpd_handle_t, int) { return HTTPD_WS_CLIENT_WEBSOCKET; }
esp_err_t httpd_ws_send_frame_async(httpd_handle_t, int, httpd_ws_frame_t *f) { ws_sent.emplace_back(reinterpret_cast<char *>(f->payload), f->len); return ESP_OK; }
esp_err_t httpd_ws_recv_frame(httpd_req_t *, httpd_ws_frame_t *f, size_t max) {
    f->type = HTTPD_WS_TYPE_TEXT;
    f->len = ws_in.size();
    if (max) memcpy(f->payload, ws_in.data(), ws_in.size());
    return ESP_OK;
}
static int addr_of(const std::string &s, sockaddr *a, socklen_t *l) {
    sockaddr_in in = {};
    in.sin_family = AF_INET;
    inet_pton(AF_INET, s.c_str(), &in.sin_addr);
    memcpy(a, &in, sizeof in);
    *l = sizeof in;
    return 0;
}
int fake_sockname(int, sockaddr *a, socklen_t *l) { return addr_of(http.local, a, l); }
int fake_peername(int, sockaddr *a, socklen_t *l) { return addr_of(http.peer, a, l); }

// ---------- BMI270 ----------
uint8_t FakeI2C::readRegister8(uint8_t a, uint8_t reg, uint32_t) {
    if (bmi.dead || a != bmi.addr) return 0;
    return reg == 0x00 ? bmi.id : bmi.regs[reg];
}
bool FakeI2C::writeRegister8(uint8_t a, uint8_t reg, uint8_t v, uint32_t) {
    if (bmi.dead || a != bmi.addr) return false;
    bmi.regs[reg] = v;
    if (reg == 0x7E && v == 0xB0) bmi.fifo.clear();
    return true;
}
bool FakeI2C::readRegister(uint8_t a, uint8_t reg, uint8_t *out, size_t n, uint32_t) {
    if (bmi.dead || a != bmi.addr) return false;
    if (reg == 0x24) {
        size_t len = std::min<size_t>(bmi.fifo.size(), 2048);
        out[0] = uint8_t(len);
        out[1] = uint8_t(0xC0 | (len >> 8));   // the top two bits mean nothing: the driver must mask them
        return true;
    }
    if (reg == 0x26) {
        if (bmi.fail_fifo_reads >= 0 && bmi.fail_fifo_reads-- == 0) return false;
        for (size_t i = 0; i < n; ++i) out[i] = i < bmi.fifo.size() ? bmi.fifo[i] : (i & 1 ? 0x80 : 0x00);
        bmi.fifo.erase(bmi.fifo.begin(), bmi.fifo.begin() + long(std::min(n, bmi.fifo.size())));
        return true;
    }
    for (size_t i = 0; i < n; ++i) out[i] = bmi.regs[int(reg + i)];
    return true;
}

// ---------- LIS3DSH ----------
esp_err_t spi_bus_initialize(spi_host_device_t, const spi_bus_config_t *, int) { if (lis.bus == ESP_OK) ++lis.buses; return lis.bus; }
esp_err_t spi_bus_add_device(spi_host_device_t, const spi_device_interface_config_t *c, spi_device_handle_t *h) {
    if (lis.add != ESP_OK) return lis.add;
    ++lis.devices;
    lis.mode = c->mode;
    lis.cs = c->spics_io_num;
    *h = reinterpret_cast<spi_device_handle_t>(&lis);
    return ESP_OK;
}
esp_err_t spi_bus_remove_device(spi_device_handle_t) { --lis.devices; return ESP_OK; }
esp_err_t spi_bus_free(spi_host_device_t) { --lis.buses; return ESP_OK; }
esp_err_t spi_device_polling_transmit(spi_device_handle_t, spi_transaction_t *t) {
    int reg = int(t->addr & 0x7F);
    if (!(t->addr & 0x80)) { lis.regs[reg] = *static_cast<const uint8_t *>(t->tx_buffer); return ESP_OK; }
    uint8_t *o = static_cast<uint8_t *>(t->rx_buffer);
    size_t n = t->rxlength / 8;
    if (reg == 0x0F) o[0] = lis.id;
    else if (reg == 0x2F) {
        size_t f = lis.fifo.size() / 3;
        o[0] = uint8_t(lis.overrun ? 0x40 | 31 : f ? f & 31 : 0x20);
    } else if (reg == 0x28 && n == 6) {
        for (int k = 0; k < 3; ++k) {
            int16_t v = lis.fifo.empty() ? int16_t(0) : lis.fifo.front();
            if (!lis.fifo.empty()) lis.fifo.erase(lis.fifo.begin());
            memcpy(o + k * 2, &v, 2);
        }
    } else for (size_t i = 0; i < n; ++i) o[i] = lis.regs[int(reg + i)];
    return ESP_OK;
}

// ---------- runner ----------
int g_fails = 0, g_checks = 0;
std::vector<TestCase> &tests() { static std::vector<TestCase> t; return t; }
void fresh() {
    bmi = {}; lis = {}; ota = {}; http = {};
    nvs.clear();
    ws_sent.clear();
    restart_asked = false;
    wifi_ps = -1;
    firmware = "aaaa11112";
    alloc_fail = 0;
}
int main() {
    int bad = 0;
    for (auto &t : tests()) {
        fresh();
        int before = g_fails;
        t.fn();
        alloc_fail = 0;
        bool ok = g_fails == before;
        bad += !ok;
        printf("%s %s\n", ok ? "ok  " : "FAIL", t.name);
    }
    printf("\n%zu tests, %d checks, %d failed\n", tests().size(), g_checks, bad);
    return bad ? 1 : 0;
}
