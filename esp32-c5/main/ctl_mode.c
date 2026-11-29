#include "ctl_mode.h"

#include <string.h>

#include "esp_log.h"
#include "nvs.h"

#include "transport_ap.h"
#include "transport_ble.h"

static const char *TAG = "ctl";
static uint8_t s_mask = CTL_BIT(CTL_SERIAL) | CTL_BIT(CTL_SCREEN);

static void apply(ctl_t t, bool on)
{
    if (t == CTL_BLE) {
        transport_ble_set_enabled(on);
    } else if (t == CTL_AP) {
        if (on) {
            transport_ap_start();
        } else {
            transport_ap_stop();
        }
    }
}

void ctl_init(void)
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open("deauther", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u8(h, "ctl", &v) == ESP_OK) {
            s_mask = v;
        }
        nvs_close(h);
    }
    /* 不变量：至少一个本地通道（串口/屏幕） */
    if ((s_mask & (CTL_BIT(CTL_SERIAL) | CTL_BIT(CTL_SCREEN))) == 0) {
        s_mask |= CTL_BIT(CTL_SERIAL);
    }
    s_mask &= (uint8_t)(CTL_BIT(CTL_COUNT) - 1);
    apply(CTL_BLE, (s_mask & CTL_BIT(CTL_BLE)) != 0);
    apply(CTL_AP, (s_mask & CTL_BIT(CTL_AP)) != 0);
    ESP_LOGI(TAG, "ctl mask=0x%02x", s_mask);
}

uint8_t ctl_mask(void)
{
    return s_mask;
}

bool ctl_on(ctl_t t)
{
    return (s_mask & CTL_BIT(t)) != 0;
}

bool ctl_set(ctl_t t, bool on)
{
    if (t >= CTL_COUNT) {
        return false;
    }
    if (t == CTL_SERIAL || t == CTL_SCREEN) {
        uint8_t next = on ? (uint8_t)(s_mask | CTL_BIT(t))
                          : (uint8_t)(s_mask & ~CTL_BIT(t));
        if ((next & (CTL_BIT(CTL_SERIAL) | CTL_BIT(CTL_SCREEN))) == 0) {
            return false;   /* 拒绝：不能两个都关 */
        }
        s_mask = next;
    } else {
        if (on) {
            /* AP/BLE can stay on while attacking: Wi-Fi/BT coexistence
             * arbitrates the single RF in TDM (software coexistence). */
            s_mask |= (uint8_t)CTL_BIT(t);
        } else {
            s_mask &= (uint8_t)~CTL_BIT(t);
        }
        apply(t, on);
    }
    ctl_persist();
    ESP_LOGI(TAG, "ctl -> 0x%02x", s_mask);
    return true;
}

void ctl_persist(void)
{
    nvs_handle_t h;
    if (nvs_open("deauther", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "ctl", s_mask);
        nvs_commit(h);
        nvs_close(h);
    }
}