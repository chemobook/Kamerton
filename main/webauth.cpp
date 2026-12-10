#include "webauth.h"

#include <cJSON.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <lwip/sockets.h>
#include <mbedtls/md.h>

#include <cstring>
#include <string>

#include "config.h"
#include "net.h"
#include "settings.h"

namespace webauth {
namespace {
const char *TAG = "webauth";
constexpr int MAX_FAILS = 5;
constexpr int64_t LOCK_US = 30 * 1000000LL;
// Only the server's task comes here: no locks.
std::string s_nonce;
int s_fails = 0;
int64_t s_lock_until = 0;

std::string hex(const uint8_t *p, size_t n) {
    static const char H[] = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) { s += H[p[i] >> 4]; s += H[p[i] & 15]; }
    return s;
}

std::string hmac(const std::string &key, const std::string &text) {
    uint8_t out[32];
    if (mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), reinterpret_cast<const uint8_t *>(key.data()), key.size(),
                        reinterpret_cast<const uint8_t *>(text.data()), text.size(), out) != 0)
        return "";
    return hex(out, sizeof out);
}

// Takes the same time wherever the difference is. An empty one never matches.
bool same(const std::string &a, const std::string &b) {
    if (a.empty() || a.size() != b.size()) return false;
    uint8_t d = 0;
    for (size_t i = 0; i < a.size(); ++i) d |= uint8_t(a[i] ^ b[i]);
    return d == 0;
}

// What the browser keeps after a login. Bound to the password: a new password ends all logins.
std::string cookie() { return hmac(settings::device_key(), "login:" + settings::ap_pass()); }

std::string header(httpd_req_t *r, const char *name) {
    size_t n = httpd_req_get_hdr_value_len(r, name);
    if (!n || n > 512) return "";
    std::string s(n + 1, 0);
    if (httpd_req_get_hdr_value_str(r, name, s.data(), s.size()) != ESP_OK) return "";
    s.resize(n);
    return s;
}

bool ipv4(const sockaddr_storage &sa, uint8_t out[4]) {
    if (sa.ss_family == AF_INET) {
        memcpy(out, &reinterpret_cast<const sockaddr_in *>(&sa)->sin_addr, 4);
        return true;
    }
#if CONFIG_LWIP_IPV6
    if (sa.ss_family == AF_INET6) {
        const uint8_t *a = reinterpret_cast<const uint8_t *>(&reinterpret_cast<const sockaddr_in6 *>(&sa)->sin6_addr);
        static const uint8_t mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
        if (memcmp(a, mapped, 12)) return false;
        memcpy(out, a + 12, 4);
        return true;
    }
#endif
    return false;
}

bool own_network(httpd_req_t *r) {
    if (net::ip() != "192.168.4.1" && net::ip().rfind("192.168.4.", 0) == 0) return false;   // the other Wi-Fi looks the same
    sockaddr_storage me = {}, peer = {};
    socklen_t ml = sizeof me, pl = sizeof peer;
    int fd = httpd_req_to_sockfd(r);
    uint8_t a[4], b[4];
    static const uint8_t AP[4] = {192, 168, 4, 1};
    return getsockname(fd, reinterpret_cast<sockaddr *>(&me), &ml) == 0 && getpeername(fd, reinterpret_cast<sockaddr *>(&peer), &pl) == 0 &&
           ipv4(me, a) && ipv4(peer, b) && !memcmp(a, AP, 4) && !memcmp(b, AP, 3);
}

bool logged_in(httpd_req_t *r) {
    std::string c = "; " + header(r, "Cookie"), want = "; kamerton=";
    size_t at = c.find(want);
    if (at == std::string::npos) return false;
    at += want.size();
    return same(c.substr(at, c.find(';', at) - at), cookie());
}

// The name the browser thinks it talks to. A foreign one = a web site that points its own name at this device
// to get past the browser's rules.
bool host_ok(httpd_req_t *r) {
    std::string h = header(r, "Host");
    h = h.substr(0, h.find(':'));
    for (char &c : h) if (c >= 'A' && c <= 'Z') c = char(c + 32);
    if (!h.empty() && h.find_first_not_of("0123456789.") == std::string::npos) return true;
    std::string n = settings::hostname();
    for (char &c : n) if (c >= 'A' && c <= 'Z') c = char(c + 32);
    for (const char *end : {"", ".local", ".lan", ".home", ".home.arpa"}) if (h == n + end) return true;
    return false;
}

esp_err_t refuse(httpd_req_t *r, const char *status, const char *why) {
    httpd_resp_set_status(r, status);
    httpd_resp_set_type(r, "text/plain");
    httpd_resp_sendstr(r, why);
    // Close, do not swallow the megabytes of a refused firmware; a short request keeps its connection.
    return r->content_len > 4096 ? ESP_FAIL : ESP_OK;
}
}  // namespace

bool trusted(httpd_req_t *r) { return own_network(r) || logged_in(r); }

bool allowed(httpd_req_t *r, bool secret, esp_err_t &out) {
    bool post = r->method == HTTP_POST, api = strncmp(r->uri, "/api/", 5) == 0;
    if (api && !host_ok(r)) {
        out = refuse(r, "403 Forbidden", "wrong host name");
        return false;
    }
    // Other web sites can send a form here, but not with a header of their own.
    if (post && header(r, "X-Kamerton").empty()) {
        out = refuse(r, "403 Forbidden", "X-Kamerton header missing");
        return false;
    }
    if (secret && !trusted(r)) {
        out = refuse(r, "401 Unauthorized", "password required");
        return false;
    }
    return true;
}

esp_err_t h_auth(httpd_req_t *r) {
    int64_t now = esp_timer_get_time();
    if (s_nonce.empty()) {
        uint8_t b[16];
        esp_fill_random(b, sizeof b);
        s_nonce = hex(b, sizeof b);
    }
    std::string s = std::string("{\"ok\":") + (trusted(r) ? "true" : "false") + ",\"nonce\":\"" + s_nonce + "\",\"wait\":" +
                    std::to_string(now < s_lock_until ? int((s_lock_until - now) / 1000000) + 1 : 0) + "}";
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, s.data(), s.size());
}

esp_err_t h_login(httpd_req_t *r) {
    if (esp_timer_get_time() < s_lock_until) return refuse(r, "429 Too Many Requests", "wait");
    char body[200] = "";
    if (r->content_len >= sizeof body) return refuse(r, "400 Bad Request", "too big");
    size_t got = 0;
    while (got < r->content_len) {
        int n = httpd_req_recv(r, body + got, r->content_len - got);
        if (n <= 0) return ESP_FAIL;
        got += size_t(n);
    }
    cJSON *o = cJSON_Parse(body), *m = cJSON_GetObjectItem(o, "mac");
    char mac[65] = "";
    if (cJSON_IsString(m) && strlen(m->valuestring) == 64) strcpy(mac, m->valuestring);
    cJSON_Delete(o);
    std::string nonce;
    nonce.swap(s_nonce);               // good for one try
    if (nonce.empty() || !same(hmac(settings::ap_pass(), "kamerton:" + nonce), mac)) {
        if (++s_fails >= MAX_FAILS) {
            s_fails = 0;
            s_lock_until = esp_timer_get_time() + LOCK_US;
            ESP_LOGW(TAG, "%d wrong passwords: no more for 30 s", MAX_FAILS);
        }
        return refuse(r, "401 Unauthorized", "wrong password");
    }
    s_fails = 0;
    std::string c = "kamerton=" + cookie() + "; Path=/; Max-Age=31536000; HttpOnly; SameSite=Strict";
    httpd_resp_set_hdr(r, "Set-Cookie", c.c_str());
    httpd_resp_set_type(r, "application/json");
    return httpd_resp_sendstr(r, "{\"ok\":true}");
}
}  // namespace webauth
