#pragma once

#include <stdbool.h>

/* WiFi AP config channel:
 *   SSID XIAO-C5-CFG (open), HTTP web console http://192.168.4.1/
 *   (responsive, bilingual, WebSocket /ws bridged to the same CLI),
 *   plus the legacy raw TCP CLI on port 2323.
 * Only startable while not attacking; stopping returns WiFi to STA mode. */
void transport_ap_init(void);
/* Create the AP netif and apply the open AP config. Must be called after
 * esp_wifi_init() and WIFI_MODE_APSTA but before the single esp_wifi_start(). */
bool transport_ap_preinit(void);
bool transport_ap_start(void);
void transport_ap_stop(void);
void transport_ap_restart_services(void);
/* Radio-level SoftAP pause/resume: disconnects associated clients. */
void transport_ap_suspend_softap(void);
void transport_ap_resume_softap(void);
bool transport_ap_is_up(void);
