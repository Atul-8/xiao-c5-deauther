#pragma once

#include <stdbool.h>
#include <stdint.h>

/* 控制通道位掩码：串口 / BLE / WiFi AP / 屏幕。
 * 铁律：SERIAL 与 SCREEN 至少保留一个，任何模式组合都不能把两个都关掉，
 * 否则设备将失去所有输入通道（屏幕看得到但点不动、串口也进不来）。 */
typedef enum {
    CTL_SERIAL = 0,
    CTL_BLE,
    CTL_AP,
    CTL_SCREEN,
    CTL_COUNT,
} ctl_t;

#define CTL_BIT(t) (1u << (t))

void ctl_init(void);              /* 读 NVS；默认 SERIAL|SCREEN */
uint8_t ctl_mask(void);
bool ctl_on(ctl_t t);
bool ctl_set(ctl_t t, bool on);   /* 返回 false = 被互锁拒绝 */
void ctl_persist(void);