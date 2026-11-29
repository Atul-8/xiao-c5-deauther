#pragma once

#include <stdint.h>
#include <stdbool.h>

#include "esp_wifi.h"

#define WIFI_SCAN_MAX_APS 64

void wifi_ctrl_init(void);

/* Triggers a blocking dual-band scan, populates targets_t aps[]. */
int wifi_ctrl_scan(void);

/* Set channel (1-14 for 2.4 GHz, 36+ for 5 GHz). */
void wifi_ctrl_set_channel(uint8_t channel);

/* Radio (RF) power control — the USB serial console keeps working. */
void wifi_ctrl_radio_off(void);
void wifi_ctrl_radio_on(void);
bool wifi_ctrl_radio_is_on(void);

/* 2.4G 发射功率（dBm，0..20）；返回实际生效值，负值=失败。 */
int wifi_ctrl_set_tx_power_dbm(int dbm);
int wifi_ctrl_get_tx_power_dbm(void);
