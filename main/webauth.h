#pragma once
// Who may change things over the network.
//
// A phone in the device's own network has shown that it knows the password (WPA2). A phone that comes through
// another Wi-Fi (the ship's, the home one) sees the measurements, but to change anything, to load firmware or to
// read what is secret it has to log in with the same password, which is on the device's screen. The password
// itself never travels: the page proves that it knows it (HMAC of a one-time number) and gets a cookie.
#include <esp_http_server.h>

namespace webauth {
bool trusted(httpd_req_t *r);                     // own network, or logged in
// Before a handler runs. false = refused, the answer is sent, `out` is the handler's result.
bool allowed(httpd_req_t *r, bool secret, esp_err_t &out);
esp_err_t h_auth(httpd_req_t *r);                 // GET  /api/auth: {"ok":trusted,"nonce":"..","wait":seconds}
esp_err_t h_login(httpd_req_t *r);                // POST /api/login {"mac":".."}
}  // namespace webauth
