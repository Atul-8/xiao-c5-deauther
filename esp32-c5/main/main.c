#include "nvs_flash.h"
#include "esp_err.h"
#include "io.h"
#include "cli.h"
#include "transport_serial.h"
#include "transport_ble.h"
#include "wifi_ctrl.h"
#include "targets.h"
#include "acl.h"
#include "attack.h"
#include "led.h"
#include "ui.h"
#include "ctl_mode.h"
#include "transport_ap.h"
#include "esp_coexist.h"
void app_main(void)
{
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    io_init();
    targets_init();
    acl_init();
    attack_init();
    transport_serial_init();
    io_log("main: serial up\r\n");
    wifi_ctrl_init();
    io_log("main: wifi APSTA up\r\n");
    transport_ap_init();
    io_log("main: AP+STA only (BLE disabled)\r\n");
    /* Single RF: Wi-Fi (STA+SoftAP) and BLE share it via the IDF software
     * coexistence TDM arbiter. Balanced preference keeps the web console,
     * BLE control and STA scan all usable at the same time. */
    esp_err_t coex_err = esp_coex_preference_set(ESP_COEX_PREFER_WIFI);
    io_log("main: coex balance (%d)\r\n", (int)coex_err);
    led_init();
    cli_init();
    ctl_init();
    ui_start();
}

