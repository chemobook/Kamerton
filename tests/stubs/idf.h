#pragma once
// Stand-ins for the parts of ESP-IDF and M5Unified that the tested sources use, so that the firmware's own
// files compile and run on a computer. The fakes (fakes.cpp) behave like the hardware; the tests steer them
// through the structures at the end.
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

// ---------- errors, log, memory, time, tasks ----------
typedef int esp_err_t;
enum { ESP_OK = 0, ESP_FAIL = -1, ESP_ERR_INVALID_STATE = 0x103, ESP_ERR_OTA_VALIDATE_FAILED = 0x1503 };
inline const char *esp_err_to_name(esp_err_t) { return "?"; }
__attribute__((format(printf, 2, 3))) inline void fake_log(const char *, const char *, ...) {}
#define ESP_LOGE(t, ...) fake_log(t, __VA_ARGS__)
#define ESP_LOGW(t, ...) fake_log(t, __VA_ARGS__)
#define ESP_LOGI(t, ...) fake_log(t, __VA_ARGS__)

enum { MALLOC_CAP_INTERNAL = 1, MALLOC_CAP_8BIT = 2, MALLOC_CAP_SPIRAM = 4 };
inline void *heap_caps_malloc(size_t n, uint32_t) { return malloc(n); }
inline size_t heap_caps_get_free_size(uint32_t) { return 100000; }
inline size_t heap_caps_get_minimum_free_size(uint32_t) { return 50000; }
inline size_t heap_caps_get_largest_free_block(uint32_t) { return 50000; }

int64_t esp_timer_get_time();
typedef struct fake_timer *esp_timer_handle_t;
struct esp_timer_create_args_t { void (*callback)(void *); void *arg; const char *name; };
esp_err_t esp_timer_create(const esp_timer_create_args_t *, esp_timer_handle_t *);
esp_err_t esp_timer_start_once(esp_timer_handle_t, uint64_t us);
void esp_restart();
inline void esp_rom_delay_us(uint32_t) {}

typedef void *TaskHandle_t;
enum { pdPASS = 1 };
#define pdMS_TO_TICKS(x) (x)
void vTaskDelay(uint32_t ms);
inline void vTaskDelete(TaskHandle_t) {}
int xTaskCreate(void (*fn)(void *), const char *name, uint32_t, void *arg, int, TaskHandle_t *);
int xTaskCreatePinnedToCore(void (*fn)(void *), const char *name, uint32_t, void *arg, int, TaskHandle_t *, int);
inline TaskHandle_t xTaskGetHandle(const char *) { return nullptr; }
inline unsigned uxTaskGetStackHighWaterMark(TaskHandle_t) { return 0; }

// ---------- chip ----------
inline esp_err_t esp_efuse_mac_get_default(uint8_t *m) { memcpy(m, "\xaa\xbb\xcc\x01\x02\x03", 6); return ESP_OK; }
void esp_fill_random(void *p, size_t n);
uint32_t esp_random();
enum mbedtls_md_type_t { MBEDTLS_MD_SHA256 };
struct mbedtls_md_info_t {};
inline const mbedtls_md_info_t *mbedtls_md_info_from_type(mbedtls_md_type_t) { static mbedtls_md_info_t i; return &i; }
int mbedtls_md_hmac(const mbedtls_md_info_t *, const uint8_t *key, size_t kn, const uint8_t *in, size_t n, uint8_t *out);
int esp_app_get_elf_sha256(char *dst, size_t size);
inline void bootloader_random_enable() {}
inline void bootloader_random_disable() {}
enum { WIFI_PS_NONE, WIFI_PS_MIN_MODEM };
esp_err_t esp_wifi_set_ps(int);

// ---------- NVS ----------
typedef int nvs_handle_t;
enum { NVS_READONLY, NVS_READWRITE };
esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *h);
esp_err_t nvs_get_str(nvs_handle_t, const char *key, char *out, size_t *len);
esp_err_t nvs_set_str(nvs_handle_t, const char *key, const char *v);
inline esp_err_t nvs_commit(nvs_handle_t) { return ESP_OK; }
inline void nvs_close(nvs_handle_t) {}

// ---------- OTA ----------
struct esp_partition_t { const char *label; size_t size; };
struct esp_app_desc_t { char version[32]; };
typedef int esp_ota_handle_t;
enum esp_ota_img_states_t { ESP_OTA_IMG_VALID, ESP_OTA_IMG_PENDING_VERIFY };
#define OTA_WITH_SEQUENTIAL_WRITES 0xfffffffe
const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *);
const esp_partition_t *esp_ota_get_running_partition();
const esp_partition_t *esp_ota_get_last_invalid_partition();
esp_err_t esp_ota_get_partition_description(const esp_partition_t *, esp_app_desc_t *);
esp_err_t esp_ota_get_state_partition(const esp_partition_t *, esp_ota_img_states_t *);
esp_err_t esp_ota_mark_app_valid_cancel_rollback();
esp_err_t esp_ota_begin(const esp_partition_t *, size_t, esp_ota_handle_t *);
esp_err_t esp_ota_write(esp_ota_handle_t, const void *, size_t);
esp_err_t esp_ota_end(esp_ota_handle_t);
esp_err_t esp_ota_abort(esp_ota_handle_t);
esp_err_t esp_ota_set_boot_partition(const esp_partition_t *);

// ---------- web server ----------
typedef void *httpd_handle_t;
enum httpd_method_t { HTTP_GET = 1, HTTP_POST = 3 };
enum httpd_err_code_t { HTTPD_400_BAD_REQUEST = 400, HTTPD_401_UNAUTHORIZED = 401, HTTPD_403_FORBIDDEN = 403, HTTPD_404_NOT_FOUND = 404 };
enum { HTTPD_SOCK_ERR_TIMEOUT = -3 };
enum httpd_ws_type_t { HTTPD_WS_TYPE_TEXT = 1, HTTPD_WS_TYPE_BINARY = 2, HTTPD_WS_TYPE_CLOSE = 8 };
enum { HTTPD_WS_CLIENT_WEBSOCKET = 2 };
struct httpd_ws_frame_t { bool final, fragmented; httpd_ws_type_t type; uint8_t *payload; size_t len; };
struct httpd_req_t { httpd_handle_t handle; int method; char uri[513]; size_t content_len; void *user_ctx; };
struct httpd_config_t {
    int stack_size, max_uri_handlers, max_open_sockets, recv_wait_timeout, send_wait_timeout, core_id;
    bool lru_purge_enable;
};
struct httpd_uri_t {
    const char *uri; httpd_method_t method; esp_err_t (*handler)(httpd_req_t *); void *user_ctx; bool is_websocket;
};
inline httpd_config_t HTTPD_DEFAULT_CONFIG() { return {}; }
#define CONFIG_LWIP_MAX_SOCKETS 16
#define CONFIG_HEAP_POISONING_COMPREHENSIVE 0
esp_err_t httpd_start(httpd_handle_t *, const httpd_config_t *);
esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t *);
esp_err_t httpd_register_err_handler(httpd_handle_t, httpd_err_code_t, esp_err_t (*)(httpd_req_t *, httpd_err_code_t));
int httpd_req_recv(httpd_req_t *, char *, size_t);
int httpd_req_to_sockfd(httpd_req_t *);
size_t httpd_req_get_hdr_value_len(httpd_req_t *, const char *);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *, const char *, char *, size_t);
esp_err_t httpd_req_get_url_query_str(httpd_req_t *, char *, size_t);
esp_err_t httpd_query_key_value(const char *, const char *, char *, size_t);
esp_err_t httpd_resp_set_type(httpd_req_t *, const char *);
esp_err_t httpd_resp_set_hdr(httpd_req_t *, const char *, const char *);
esp_err_t httpd_resp_set_status(httpd_req_t *, const char *);
esp_err_t httpd_resp_send(httpd_req_t *, const char *, ssize_t);
esp_err_t httpd_resp_send_chunk(httpd_req_t *, const char *, ssize_t);
esp_err_t httpd_resp_sendstr(httpd_req_t *, const char *);
esp_err_t httpd_resp_send_err(httpd_req_t *, httpd_err_code_t, const char *);
esp_err_t httpd_req_async_handler_begin(httpd_req_t *, httpd_req_t **);
esp_err_t httpd_req_async_handler_complete(httpd_req_t *);
esp_err_t httpd_sess_trigger_close(httpd_handle_t, int);
esp_err_t httpd_sess_update_lru_counter(httpd_handle_t, int);
esp_err_t httpd_queue_work(httpd_handle_t, void (*)(void *), void *);
int httpd_ws_get_fd_info(httpd_handle_t, int);
esp_err_t httpd_ws_send_frame_async(httpd_handle_t, int, httpd_ws_frame_t *);
esp_err_t httpd_ws_recv_frame(httpd_req_t *, httpd_ws_frame_t *, size_t);
int fake_sockname(int, sockaddr *, socklen_t *);
int fake_peername(int, sockaddr *, socklen_t *);
#define getsockname fake_sockname
#define getpeername fake_peername

// ---------- sensors' buses ----------
struct FakeI2C {
    uint8_t readRegister8(uint8_t addr, uint8_t reg, uint32_t hz);
    bool readRegister(uint8_t addr, uint8_t reg, uint8_t *out, size_t n, uint32_t hz);
    bool writeRegister8(uint8_t addr, uint8_t reg, uint8_t v, uint32_t hz);
};
struct FakeM5 { FakeI2C In_I2C; };
extern FakeM5 M5;

typedef struct fake_spi *spi_device_handle_t;
enum spi_host_device_t { SPI1_HOST, SPI2_HOST, SPI3_HOST };
enum { SPI_DMA_DISABLED = 0 };
struct spi_bus_config_t { int mosi_io_num, miso_io_num, sclk_io_num, quadwp_io_num, quadhd_io_num, max_transfer_sz; };
struct spi_device_interface_config_t { int address_bits, mode, clock_speed_hz, spics_io_num, queue_size; };
struct spi_transaction_t { uint64_t addr; size_t length, rxlength; const void *tx_buffer; void *rx_buffer; };
esp_err_t spi_bus_initialize(spi_host_device_t, const spi_bus_config_t *, int);
esp_err_t spi_bus_add_device(spi_host_device_t, const spi_device_interface_config_t *, spi_device_handle_t *);
esp_err_t spi_bus_remove_device(spi_device_handle_t);
esp_err_t spi_bus_free(spi_host_device_t);
esp_err_t spi_device_polling_transmit(spi_device_handle_t, spi_transaction_t *);

// ---------- what the tests steer and look at ----------
void *fake_alloc(size_t n);
namespace fake {
struct Bmi {                       // BMI270 on I2C
    uint8_t addr = 0x68, id = 0x24;
    bool dead = false;             // no answer on the bus
    std::map<int, uint8_t> regs;
    std::vector<uint8_t> fifo;     // bytes waiting
    int fail_fifo_reads = -1;      // >= 0: that many FIFO reads work, then errors
};
struct Lis {                       // LIS3DSH on SPI
    uint8_t id = 0x3F;
    std::map<int, uint8_t> regs;
    std::vector<int16_t> fifo;     // x y z x y z ...
    bool overrun = false;
    esp_err_t bus = ESP_OK, add = ESP_OK;
    int devices = 0, buses = 0;    // still open
    int mode = -1, cs = -1;
};
struct Ota {                       // the spare flash slot
    std::vector<uint8_t> flash;
    bool begun = false, ended = false, aborted = false, boot_switched = false, marked_valid = false, pending = false;
    size_t begin_size = 0;
    esp_err_t begin = ESP_OK, write = ESP_OK, end = ESP_OK;
    size_t slot = 0x3E0000;
    std::string refused;           // version the bootloader rolled back from
};
struct Http {                      // one request and its answer
    std::string body;              // what the client sends...
    size_t cut = SIZE_MAX;         // ...but the link dies after that many bytes
    int cut_code = 0;              // 0 = closed, HTTPD_SOCK_ERR_TIMEOUT = silence
    int timeouts = 0;              // that many pauses first
    std::map<std::string, std::string> headers{{"Host", "192.168.4.1"}, {"X-Kamerton", "1"}};
    std::string local = "192.168.4.1", peer = "192.168.4.2";
    int fd = 50;
    size_t pos = 0;
    int silent = 0;
    // answer
    int status = 0;
    std::string type, out;
    std::map<std::string, std::string> out_headers;
};
extern Bmi bmi;
extern Lis lis;
extern Ota ota;
extern Http http;
extern std::map<std::string, std::string> nvs;       // "ns/key" -> value
extern std::vector<httpd_uri_t> routes;
extern esp_err_t (*not_found)(httpd_req_t *, httpd_err_code_t);
extern int64_t now_us;
extern bool restart_asked;
extern int wifi_ps;
extern int alloc_fail;             // n: the n-th allocation from now fails (then -1)
extern std::vector<std::string> ws_sent;
extern std::string ws_in;
extern unsigned random_seed;
extern std::string firmware;       // SHA of the running one
}  // namespace fake
