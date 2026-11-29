#include "wifi_ctrl.h"

#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "esp_system.h"

#include "io.h"
#include "targets.h"
#include "transport_ap.h"
#include "transport_ble.h"

static const char *TAG = "wifi";
static bool s_radio_on = false;

static void wifi_apply_radio_cfg(void)
{
    /* C5: 5G 必须显式打开 band mode（默认 2G-only，且要在 esp_wifi_start 之后） */
    esp_err_t e1 = esp_wifi_set_band_mode(WIFI_BAND_MODE_AUTO);
    wifi_country_t cc = {0};
    cc.cc[0] = 'C'; cc.cc[1] = 'N';
    cc.schan = 1;
    cc.nchan = 13;
    cc.max_tx_power = 20;
    cc.policy = WIFI_COUNTRY_POLICY_MANUAL;
    cc.wifi_5g_channel_mask = 0x3e001fe;   /* keep 5G available for STA scan */
    esp_err_t e2 = esp_wifi_set_country(&cc);
    /* AP is 2.4G ch6 now (BLE disabled); do not force the radio to 5G/ch36. */
    wifi_band_mode_t bm = 0;
    esp_wifi_get_band_mode(&bm);
    ESP_LOGI(TAG, "radio: band_mode=%d AP 2.4G/ch6 (set %d/%d)",
             (int)bm, (int)e1, (int)e2);
}
void wifi_ctrl_init(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    /* Official examples/wifi/softap_sta order: mode APSTA, then create the
     * STA and SoftAP netifs/configs, then a single esp_wifi_start(). */
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    /* Official order: AP netif/config first, then STA netif. */
    if (!transport_ap_preinit()) {
        ESP_LOGE(TAG, "AP preinit failed");
    }
    esp_netif_t *sta = esp_netif_create_default_wifi_sta();
    if (sta == NULL) {
        ESP_LOGE(TAG, "STA netif create failed");
    }
    ESP_ERROR_CHECK(esp_wifi_start());
    /* Official softap_sta switches the default netif to STA only after the STA
     * actually connects. We never connect the STA (scan-only), so keep the AP
     * netif as default; forcing STA here sends AP replies out the dead STA. */
    s_radio_on = true;

    esp_wifi_set_max_tx_power(80);   /* 20 dBm，测试工具默认满功率 */
    wifi_apply_radio_cfg();
    ESP_LOGI(TAG, "wifi: APSTA up (max tx %d dBm)", wifi_ctrl_get_tx_power_dbm());
}

void wifi_ctrl_radio_off(void)
{
    if (!s_radio_on) {
        io_log("wifi: already off\r\n");
        return;
    }
    esp_err_t err = esp_wifi_stop();
    if (err != ESP_OK) {
        io_log("wifi: stop failed (%d)\r\n", err);
        return;
    }
    s_radio_on = false;
    io_log("wifi: radio off (serial console stays up)\r\n");
}

void wifi_ctrl_radio_on(void)
{
    if (s_radio_on) {
        io_log("wifi: already on\r\n");
        return;
    }
    esp_err_t err = esp_wifi_start();
    if (err != ESP_OK) {
        io_log("wifi: start failed (%d)\r\n", err);
        return;
    }
    s_radio_on = true;
    wifi_apply_radio_cfg();
    io_log("wifi: radio on (STA mode)\r\n");
}

bool wifi_ctrl_radio_is_on(void)
{
    return s_radio_on;
}

int wifi_ctrl_set_tx_power_dbm(int dbm)
{
    if (dbm < 0) dbm = 0;
    if (dbm > 20) dbm = 20;
    int8_t q = (int8_t)(dbm * 4);
    esp_err_t err = esp_wifi_set_max_tx_power(q);
    if (err != ESP_OK) {
        return -1;
    }
    int8_t got = 0;
    if (esp_wifi_get_max_tx_power(&got) == ESP_OK) {
        return got / 4;
    }
    return dbm;
}

int wifi_ctrl_get_tx_power_dbm(void)
{
    int8_t q = 0;
    if (esp_wifi_get_max_tx_power(&q) != ESP_OK) {
        return -1;
    }
    return q / 4;
}

static int wifi_scan_once(void)
{
    if (!s_radio_on) {
        io_log("scan: wifi radio is off (run `wifi on`)\r\n");
        return -2;
    }
    wifi_scan_config_t cfg = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,           /* all channels, both bands */
        .show_hidden = true,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
        /* min=0 max=0 → ESP-IDF uses coexistence-aware defaults.
         * Custom values here trigger BLE starvation when BT is active. */
        .scan_time.active = { .min = 0, .max = 0 },
    };

    io_log("scan: start (dual-band)\r\n");
    esp_err_t err = esp_wifi_scan_start(&cfg, true);
    if (err != ESP_OK) {
        io_log("scan: failed (err=%d)\r\n", err);
        return -1;
    }

    uint16_t n = 0;
    esp_wifi_scan_get_ap_num(&n);
    if (n == 0) {
        targets_set_aps(NULL, 0);
        io_log("scan: no APs found\r\n");
        return 0;
    }
    if (n > WIFI_SCAN_MAX_APS) n = WIFI_SCAN_MAX_APS;

    wifi_ap_record_t *recs = calloc(n, sizeof(wifi_ap_record_t));
    if (!recs) {
        io_log("scan: oom\r\n");
        return -1;
    }
    esp_wifi_scan_get_ap_records(&n, recs);

    target_ap_t *aps = calloc(n, sizeof(target_ap_t));
    if (!aps) {
        free(recs);
        return -1;
    }
    for (uint16_t i = 0; i < n; i++) {
        memcpy(aps[i].bssid, recs[i].bssid, 6);
        strncpy(aps[i].ssid, (const char *)recs[i].ssid, sizeof(aps[i].ssid) - 1);
        aps[i].ssid[sizeof(aps[i].ssid) - 1] = '\0';
        aps[i].channel = recs[i].primary;
        aps[i].rssi = recs[i].rssi;
        aps[i].band_5ghz = (recs[i].primary > 14);
    }
    targets_set_aps(aps, n);

    free(recs);
    free(aps);

    io_log("scan: %u APs\r\n", (unsigned)n);
    return n;
}

int wifi_ctrl_scan(void)
{
    if (!s_radio_on) {
        io_log("scan: wifi radio is off (run `wifi on`)\r\n");
        return -2;
    }

    /* TDM: the scan owns the radio. SoftAP is stopped first, then a
     * STA-only scan runs. A C5 APSTA scan can leave the AP TCP path wedged,
     * so persist the result and reboot to restore a clean AP. */
    /* Tell the web/BLE clients before the radio goes away, then give the
     * WebSocket sender a moment to flush. */
    io_log("scan: AP/WebSocket will be offline for ~10s, then auto-reconnect\r\n");
    io_log("scan: TDM acquire (AP off)\r\n");
    vTaskDelay(pdMS_TO_TICKS(400));
    transport_ap_stop();
    esp_wifi_stop();
    vTaskDelay(pdMS_TO_TICKS(200));
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) {
        err = esp_wifi_start();
    }
    int ret = -1;
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(200));
        ret = wifi_scan_once();
    } else {
        io_log("scan: STA mode start failed (%d)\r\n", (int)err);
    }

    if (ret >= 0) {
        targets_save_nvs();
    }
    io_log("scan: reboot to restore AP (last=%d)\r\n", ret);
    vTaskDelay(pdMS_TO_TICKS(300));
    esp_restart();
    return ret;
}

void wifi_ctrl_set_channel(uint8_t channel)
{
    esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
}
