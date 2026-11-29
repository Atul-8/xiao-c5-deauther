#include "transport_ap.h"

#include <string.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"

#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_wifi.h"
#include "lwip/sockets.h"

#include "cli.h"
#include "io.h"
#include "targets.h"

#define AP_SSID "XIAO-C5-CFG"
#define AP_PORT 2323          /* legacy raw-TCP CLI, kept for compatibility */
#define HTTP_PORT 80
#define WS_MAX_CLIENTS 4

static const char *TAG = "ap";
static esp_netif_t *s_ap_netif;
static int s_listen = -1;
static volatile int s_client = -1;
static volatile bool s_up;
static bool s_tcp_sink_registered;

static httpd_handle_t s_httpd;
static bool s_ws_sink_registered;
static SemaphoreHandle_t s_ws_lock;
static int s_ws_fds[WS_MAX_CLIENTS];
static QueueHandle_t s_ws_q;
static QueueHandle_t s_ws_cmd_q;

typedef struct {
    uint16_t len;
    uint8_t  data[256];
} ws_msg_t;

/* Embedded by CMake: EMBED_TXTFILES "web/index.html" */
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");

static void ap_sink(const char *buf, size_t len, void *ctx)
{
    (void)ctx;
    int fd = s_client;
    if (fd < 0 || buf == NULL || len == 0) {
        return;
    }
    send(fd, buf, len, MSG_DONTWAIT);
}

/* ------------------------------------------------------------------ */
/* WebSocket bridge: browser <-> same cli_exec() as serial/TCP/BLE      */
/* ------------------------------------------------------------------ */
static void ws_add_fd(int fd)
{
    if (s_ws_lock == NULL) {
        return;
    }
    xSemaphoreTake(s_ws_lock, portMAX_DELAY);
    for (int i = 0; i < WS_MAX_CLIENTS; i++) {
        if (s_ws_fds[i] == fd) {
            xSemaphoreGive(s_ws_lock);
            return;   /* already registered */
        }
    }
    for (int i = 0; i < WS_MAX_CLIENTS; i++) {
        if (s_ws_fds[i] < 0) {
            s_ws_fds[i] = fd;
            break;
        }
    }
    xSemaphoreGive(s_ws_lock);
}

static void ws_del_fd(int fd)
{
    if (s_ws_lock == NULL) {
        return;
    }
    xSemaphoreTake(s_ws_lock, portMAX_DELAY);
    for (int i = 0; i < WS_MAX_CLIENTS; i++) {
        if (s_ws_fds[i] == fd) {
            s_ws_fds[i] = -1;
        }
    }
    xSemaphoreGive(s_ws_lock);
}

static void ws_sink(const char *buf, size_t len, void *ctx)
{
    (void)ctx;
    if (s_ws_q == NULL || buf == NULL || len == 0) {
        return;
    }
    /* The esp_log hook also feeds driver chatter (I (123) wifi:..., <ba-add>).
     * The web console only needs CLI/AP messages, not 802.11 debug. */
    if ((len >= 3 && (buf[0] == 'I' || buf[0] == 'W' || buf[0] == 'E') &&
         buf[1] == ' ' && buf[2] == '(') || buf[0] == '<') {
        return;
    }
    /* Copy into the queue: the CLI buffer is stack memory and must not be
     * handed to httpd_ws_send_frame_async() directly. */
    while (len > 0) {
        ws_msg_t msg;
        size_t n = len > sizeof(msg.data) ? sizeof(msg.data) : len;
        msg.len = (uint16_t)n;
        memcpy(msg.data, buf, n);
        if (xQueueSend(s_ws_q, &msg, 0) != pdTRUE) {
            break;   /* slow client / queue full: drop rather than block CLI */
        }
        buf += n;
        len -= n;
    }
}

/* A dedicated task does the WebSocket writes. Sending from the HTTP handler's
 * own task (where cli_exec() runs) deadlocks/never flushes on the same socket. */
static void ws_sender_task(void *arg)
{
    (void)arg;
    ws_msg_t msg;
    while (1) {
        if (xQueueReceive(s_ws_q, &msg, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (s_httpd == NULL || s_ws_lock == NULL) {
            continue;
        }
        if (xSemaphoreTake(s_ws_lock, pdMS_TO_TICKS(50)) != pdTRUE) {
            continue;
        }
        httpd_ws_frame_t frame = {
            .final = true,
            .type = HTTPD_WS_TYPE_TEXT,
            .payload = msg.data,
            .len = msg.len,
        };
        for (int i = 0; i < WS_MAX_CLIENTS; i++) {
            if (s_ws_fds[i] < 0) {
                continue;
            }
            if (httpd_ws_send_frame_async(s_httpd, s_ws_fds[i], &frame) != ESP_OK) {
                s_ws_fds[i] = -1;
            }
        }
        xSemaphoreGive(s_ws_lock);
    }
}

/* CLI runs in its own task: `scan` blocks ~20 s and must not block the HTTP
 * server (that is why scan output never reached the browser before). */
static void ws_cmd_task(void *arg)
{
    (void)arg;
    char line[160];
    while (1) {
        if (xQueueReceive(s_ws_cmd_q, line, portMAX_DELAY) == pdTRUE) {
            cli_exec(line);
        }
    }
}

static esp_err_t ws_handler(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    if (req->method == HTTP_GET) {
        ws_add_fd(fd);
        ESP_LOGI(TAG, "ws client %d connected", fd);
        /* Push the current AP list immediately; do not depend on the client
         * issuing `ls` after every reconnect (e.g. after a scan reboot). */
        targets_list_aps();
        return ESP_OK;
    }

    httpd_ws_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = HTTPD_WS_TYPE_TEXT;
    /* Some IDF versions do not invoke the GET branch for is_websocket URIs;
     * register the data socket here as well (idempotent). */
    ws_add_fd(fd);
    esp_err_t ret = httpd_ws_recv_frame(req, &frame, 0);
    if (ret != ESP_OK) {
        ws_del_fd(fd);
        return ret;
    }
    if (frame.type == HTTPD_WS_TYPE_CLOSE) {
        ws_del_fd(fd);
        return ESP_OK;
    }
    if (frame.len == 0) {
        return ESP_OK;
    }
    if (frame.len > 256) {
        frame.len = 256;   /* commands are short; ignore the tail */
    }
    uint8_t *data = calloc(1, frame.len + 1);
    if (data == NULL) {
        return ESP_ERR_NO_MEM;
    }
    frame.payload = data;
    ret = httpd_ws_recv_frame(req, &frame, frame.len);
    if (ret == ESP_OK) {
        data[frame.len] = '\0';
        /* A browser may send several newline-separated commands in one frame. */
        char line[160];
        size_t n = 0;
        for (size_t i = 0; i <= frame.len; i++) {
            char c = data[i];
            if (c == '\r' || c == '\n' || c == '\0') {
                if (n > 0) {
                    line[n] = '\0';
                    if (s_ws_cmd_q != NULL) {
                        xQueueSend(s_ws_cmd_q, line, 0);
                    }
                    n = 0;
                }
                if (c == '\0') {
                    break;
                }
            } else if (n + 1 < sizeof(line)) {
                line[n++] = c;
            }
        }
    } else {
        ws_del_fd(fd);
    }
    free(data);
    return ret;
}

static esp_err_t index_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *)index_html_start,
                           (ssize_t)(index_html_end - index_html_start));
}

static bool start_httpd(void)
{
    if (s_httpd != NULL) {
        return true;
    }
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = HTTP_PORT;
    cfg.ctrl_port = 32768;
    cfg.max_open_sockets = 5;
    cfg.lru_purge_enable = true;
    cfg.recv_wait_timeout = 10;
    cfg.send_wait_timeout = 30;   /* coex TDM can delay TX; don't drop body */
    cfg.stack_size = 8192;

    esp_err_t herr = ESP_FAIL;
    for (int attempt = 0; attempt < 6; attempt++) {
        herr = httpd_start(&s_httpd, &cfg);
        if (herr == ESP_OK) {
            break;
        }
        ESP_LOGW(TAG, "httpd start failed: %d (attempt %d)", (int)herr, attempt + 1);
        s_httpd = NULL;
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    if (herr != ESP_OK) {
        return false;
    }

    httpd_uri_t root = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = index_get,
        .user_ctx = NULL,
    };
    httpd_uri_t ws = {
        .uri = "/ws",
        .method = HTTP_GET,
        .handler = ws_handler,
        .user_ctx = NULL,
        .is_websocket = true,
        .handle_ws_control_frames = true,
    };
    httpd_register_uri_handler(s_httpd, &root);
    httpd_register_uri_handler(s_httpd, &ws);
    ESP_LOGI(TAG, "web UI on http://<ap-ip>/  ws://<ap-ip>/ws");
    return true;
}

static void stop_httpd(void)
{
    if (s_httpd != NULL) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
    if (s_ws_lock != NULL) {
        xSemaphoreTake(s_ws_lock, portMAX_DELAY);
        for (int i = 0; i < WS_MAX_CLIENTS; i++) {
            s_ws_fds[i] = -1;
        }
        xSemaphoreGive(s_ws_lock);
    }
}

void transport_ap_init(void)
{
    if (!s_tcp_sink_registered) {
        io_register_sink(ap_sink, NULL);
        s_tcp_sink_registered = true;
    }
    if (!s_ws_sink_registered) {
        io_register_sink(ws_sink, NULL);
        s_ws_sink_registered = true;
    }
    if (s_ws_lock == NULL) {
        s_ws_lock = xSemaphoreCreateMutex();
        for (int i = 0; i < WS_MAX_CLIENTS; i++) {
            s_ws_fds[i] = -1;
        }
    }
    if (s_ws_q == NULL) {
        s_ws_q = xQueueCreate(64, sizeof(ws_msg_t));
        if (s_ws_q != NULL) {
            xTaskCreate(ws_sender_task, "ws_tx", 4096, NULL, 4, NULL);
        }
    }
    if (s_ws_cmd_q == NULL) {
        s_ws_cmd_q = xQueueCreate(8, 160);
        if (s_ws_cmd_q != NULL) {
            xTaskCreate(ws_cmd_task, "ws_cmd", 6144, NULL, 4, NULL);
        }
    }
}

static void ap_task(void *arg)
{
    (void)arg;
    char buf[96];
    char line[128];
    size_t n = 0;

    while (s_up) {
        int fd = accept(s_listen, NULL, NULL);
        if (fd < 0) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        s_client = fd;
        io_log("ap: client connected\r\n");
        n = 0;
        for (;;) {
            int r = recv(fd, buf, sizeof(buf), 0);
            if (r <= 0) {
                break;
            }
            for (int i = 0; i < r; i++) {
                char c = buf[i];
                if (c == '\r' || c == '\n') {
                    if (n > 0) {
                        line[n] = '\0';
                        cli_exec(line);
                        n = 0;
                    }
                } else if (n + 1 < sizeof(line)) {
                    line[n++] = c;
                }
            }
        }
        s_client = -1;
        close(fd);
        io_log("ap: client disconnected\r\n");
    }
    s_up = false;
    vTaskDelete(NULL);
}

bool transport_ap_preinit(void)
{
    if (s_ap_netif == NULL) {
        s_ap_netif = esp_netif_create_default_wifi_ap();
        if (s_ap_netif == NULL) {
            ESP_LOGE(TAG, "AP netif create failed");
            return false;
        }
    }
    wifi_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    strncpy((char *)cfg.ap.ssid, AP_SSID, sizeof(cfg.ap.ssid) - 1);
    cfg.ap.ssid_len = (uint8_t)strlen(AP_SSID);
    cfg.ap.channel = 6;    /* 2.4G AP: BLE disabled, phone compatibility first */
    cfg.ap.max_connection = 4;
    cfg.ap.authmode = WIFI_AUTH_OPEN;
    esp_err_t err = esp_wifi_set_config(WIFI_IF_AP, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "AP config failed: %d", (int)err);
        return false;
    }
    return true;
}

bool transport_ap_start(void)
{
    io_log("ap: service start enter\r\n");
    if (s_up) {
        return true;
    }
    if (s_ap_netif == NULL && !transport_ap_preinit()) {
        return false;
    }

    s_listen = socket(AF_INET, SOCK_STREAM, 0);
    if (s_listen < 0) {
        ESP_LOGE(TAG, "socket failed");
        return false;
    }
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(AP_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s_listen, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(s_listen, 1) != 0) {
        ESP_LOGE(TAG, "bind/listen failed");
        close(s_listen);
        s_listen = -1;
        return false;
    }

    s_up = true;
    xTaskCreate(ap_task, "ap_cli", 4096, NULL, 3, NULL);
    start_httpd();

    esp_netif_ip_info_t ip;
    memset(&ip, 0, sizeof(ip));
    esp_netif_get_ip_info(s_ap_netif, &ip);
    io_log("ap: netif_up=%d ip=" IPSTR " default=%p ap=%p\r\n",
           (int)esp_netif_is_netif_up(s_ap_netif), IP2STR(&ip.ip),
           (void *)esp_netif_get_default_netif(), (void *)s_ap_netif);
    if (ip.ip.addr != 0) {
        io_log("ap: '%s' up, web http://" IPSTR "/, TCP %d, ws /ws\r\n",
               AP_SSID, IP2STR(&ip.ip), AP_PORT);
    } else {
        io_log("ap: '%s' up, web http://192.168.4.1/, TCP %d, ws /ws\r\n",
               AP_SSID, AP_PORT);
    }
    return true;
}

void transport_ap_stop(void)
{
    if (!s_up && s_listen < 0 && s_httpd == NULL) {
        return;
    }
    s_up = false;
    stop_httpd();
    if (s_client >= 0) {
        close(s_client);
        s_client = -1;
    }
    if (s_listen >= 0) {
        close(s_listen);
        s_listen = -1;
    }
    io_log("ap: config AP service stopped\r\n");
}

void transport_ap_restart_services(void)
{
    io_log("ap: restart begin\r\n");
    bool was_up = s_up;
    transport_ap_stop();
    io_log("ap: restart stopped\r\n");
    if (was_up) {
        /* Let lwIP release the listener/control sockets before rebinding. */
        vTaskDelay(pdMS_TO_TICKS(500));
        bool ok = transport_ap_start();
        io_log("ap: restart start=%d\r\n", (int)ok);
    }
}

void transport_ap_suspend_softap(void)
{
    /* Dropping the HTTP/TCP service alone leaves the SoftAP beaconing, so
     * clients stay associated and "the device did not disconnect". Switch the
     * radio to STA-only: clients are disassociated for real. */
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    io_log("ap: softap suspended (%d)\r\n", (int)err);
}

void transport_ap_resume_softap(void)
{
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err == ESP_OK) {
        err = transport_ap_preinit();
    }
    io_log("ap: softap resumed (%d)\r\n", (int)err);
}

bool transport_ap_is_up(void)
{
    return s_up;
}
