#pragma once

#include <stdint.h>
#include <stdbool.h>

void transport_ble_init(void);

/* 运行时开关：关闭后 BLE 写入的命令不再进入 CLI（连接可保留）。 */
void transport_ble_set_enabled(bool enabled);

/* Stop/restart BLE radio activity around a full-band Wi-Fi scan. */
void transport_ble_set_radio_suspended(bool suspended);

/* Number of currently active BLE GATT connections (0 if no client paired). */
uint32_t transport_ble_connected_count(void);
