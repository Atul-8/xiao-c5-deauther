#include "cli.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "esp_system.h"

#include "io.h"
#include "wifi_ctrl.h"
#include "transport_ap.h"
#include "sniffer.h"
#include "targets.h"
#include "acl.h"
#include "attack.h"
#include "ui.h"
#include "gfx_display.h"
#include "ctl_mode.h"

#define CLI_LINE_MAX 256

static char s_line[CLI_LINE_MAX];
static size_t s_len = 0;
static SemaphoreHandle_t s_mutex;

static const char *HELP =
    "commands:\r\n"
    "  scan                            dual-band wifi scan\r\n"
    "  ls                              list APs\r\n"
    "  sniff <ap_idx> <sec>            promiscuous capture for that AP\r\n"
    "  stas                            list captured STAs\r\n"
    "  dev scan [sec]                  passive device sweep (default 13s)\r\n"
    "  dev ls                          list found devices\r\n"
    "  t24 <ap_idx>                    select 2.4 GHz target\r\n"
    "  t5  <ap_idx>                    select 5 GHz target\r\n"
    "  sta <sta_idx>                   select unicast STA target\r\n"
    "  clear                           clear selected targets\r\n"
    "  mode <broadcast|unicast|disassoc|authflood|mixed>\r\n"
    "  start <duration_sec> [pps]      start attack (uses `mode`)\r\n"
    "  nuke [duration_sec] [pps]       deauth every scanned AP (mixed)\r\n"
    "  rate [<pps>]                    default TX cap (0=unlimited, 1..5000)\r\n"
    "  stop                            stop attack\r\n"
    "  status                          show status\r\n"
    "  state                           machine-readable state (JSON)\r\n"
    "  dur [seconds]                   attack duration (SETTINGS)\r\n"
    "  lp [on|off]                     low power / screen sleep (SETTINGS)\r\n"
    "  auto [on|off]                   auto resume after reboot (SETTINGS)\r\n"
    "  clear all                       stop + clear selection + auto off\r\n"
    "  wifi [on|off|status]            wifi radio on/off (serial stays up)\r\n"
    "  wl add <mac> [bssid|sta]        whitelist add (never deauth)\r\n"
    "  wl rm  <mac>                    whitelist remove\r\n"
    "  wl ls                           whitelist list\r\n"
    "  wl clear                        whitelist clear\r\n"
    "  bl add <mac> [bssid|sta]        blacklist add (always deauth)\r\n"
    "  bl rm  <mac>                    blacklist remove\r\n"
    "  bl ls                           blacklist list\r\n"
    "  bl clear                        blacklist clear\r\n"
    "  reset                           soft-reset the chip (esp_restart)\r\n"
    "  help                            this help\r\n"
    "  note: `start` hits the selected APs; `nuke` hits every scanned AP.\r\n";

#define MAX_TOK 8

static int tokenize(char *line, char *tok[MAX_TOK])
{
    int n = 0;
    char *p = line;
    while (*p && n < MAX_TOK) {
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) break;
        tok[n++] = p;
        while (*p && !isspace((unsigned char)*p)) p++;
        if (*p) *p++ = '\0';
    }
    return n;
}

static acl_kind_t parse_kind(const char *s)
{
    if (!s) return ACL_KIND_AUTO;
    if (strcasecmp(s, "bssid") == 0) return ACL_KIND_BSSID;
    if (strcasecmp(s, "sta")   == 0) return ACL_KIND_STA;
    return ACL_KIND_AUTO;
}

static void cmd_acl(int argc, char *argv[], bool whitelist)
{
    if (argc < 2) { io_log("usage: %s <add|rm|ls|clear> ...\r\n", argv[0]); return; }
    const char *sub = argv[1];

    if (strcasecmp(sub, "ls") == 0) {
        if (whitelist) acl_wl_list(); else acl_bl_list();
        return;
    }
    if (strcasecmp(sub, "clear") == 0) {
        if (whitelist) acl_wl_clear(); else acl_bl_clear();
        io_log("%s: cleared\r\n", argv[0]);
        return;
    }
    if (strcasecmp(sub, "add") == 0) {
        if (argc < 3) { io_log("usage: %s add <mac> [bssid|sta]\r\n", argv[0]); return; }
        uint8_t mac[6];
        if (acl_parse_mac(argv[2], mac) != 0) { io_log("%s: bad mac\r\n", argv[0]); return; }
        acl_kind_t k = (argc >= 4) ? parse_kind(argv[3]) : ACL_KIND_AUTO;
        int rc = whitelist ? acl_wl_add(mac, k) : acl_bl_add(mac, k);
        if      (rc == 0)  io_log("%s: added\r\n", argv[0]);
        else if (rc == -1) io_log("%s: list full\r\n", argv[0]);
        else if (rc == -2) io_log("%s: already present\r\n", argv[0]);
        return;
    }
    if (strcasecmp(sub, "rm") == 0) {
        if (argc < 3) { io_log("usage: %s rm <mac>\r\n", argv[0]); return; }
        uint8_t mac[6];
        if (acl_parse_mac(argv[2], mac) != 0) { io_log("%s: bad mac\r\n", argv[0]); return; }
        int rc = whitelist ? acl_wl_remove(mac) : acl_bl_remove(mac);
        io_log("%s: %s\r\n", argv[0], (rc == 0) ? "removed" : "not found");
        return;
    }
    io_log("%s: unknown subcommand `%s`\r\n", argv[0], sub);
}

static void drop_remote_channels(void)
{
    if (ctl_on(CTL_BLE) && ctl_set(CTL_BLE, false)) {
        io_log("ctl: BLE off for jamming\r\n");
    }
    if (ctl_on(CTL_AP) && ctl_set(CTL_AP, false)) {
        io_log("ctl: AP off for jamming\r\n");
    }
    /* Radio-level pause: disassociate SoftAP clients, not just close sockets. */
    transport_ap_suspend_softap();
}

static void run_line(char *line)
{
    char *argv[MAX_TOK];
    int argc = tokenize(line, argv);
    if (argc == 0) return;

    const char *cmd = argv[0];

    if (strcasecmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        io_log("%s", HELP);
        return;
    }
    if (strcasecmp(cmd, "scan") == 0) {
        wifi_ctrl_scan();
        return;
    }
    if (strcasecmp(cmd, "ls") == 0) {
        targets_list_aps();
        return;
    }
    if (strcasecmp(cmd, "stas") == 0) {
        targets_list_stas();
        return;
    }
    if (strcasecmp(cmd, "sniff") == 0) {
        if (argc < 3) { io_log("usage: sniff <ap_idx> <sec>\r\n"); return; }
        int idx = atoi(argv[1]);
        int sec = atoi(argv[2]);
        target_ap_t ap;
        if (targets_get_ap((uint16_t)idx, &ap) != 0) { io_log("sniff: bad ap_idx\r\n"); return; }
        sniffer_run(ap.channel, ap.bssid, (uint32_t)sec);
        return;
    }
    if (strcasecmp(cmd, "t24") == 0) {
        if (argc < 2) { io_log("usage: t24 <ap_idx>\r\n"); return; }
        int idx = atoi(argv[1]);
        int rc = targets_select_24((uint16_t)idx);
        if      (rc == 0)  io_log("t24: ok\r\n");
        else if (rc == -1) io_log("t24: that AP is 5 GHz, not 2.4\r\n");
        else               io_log("t24: bad index\r\n");
        return;
    }
    if (strcasecmp(cmd, "t5") == 0) {
        if (argc < 2) { io_log("usage: t5 <ap_idx>\r\n"); return; }
        int idx = atoi(argv[1]);
        int rc = targets_select_5((uint16_t)idx);
        if      (rc == 0)  io_log("t5: ok\r\n");
        else if (rc == -1) io_log("t5: that AP is 2.4 GHz, not 5\r\n");
        else               io_log("t5: bad index\r\n");
        return;
    }
    if (strcasecmp(cmd, "sta") == 0) {
        if (argc < 2) { io_log("usage: sta <sta_idx>\r\n"); return; }
        int idx = atoi(argv[1]);
        int rc = targets_select_sta((uint16_t)idx);
        io_log("sta: %s\r\n", (rc == 0) ? "ok" : "bad index");
        return;
    }
    if (strcasecmp(cmd, "clear") == 0) {
        if (argc >= 2 && strcasecmp(argv[1], "all") == 0) {
            attack_stop();
            targets_clear_selection();
            targets_sel_clear();
            ui_set_auto_resume(false);
            io_log("clear: all\r\n");
            return;
        }
        targets_clear_selection();
        targets_sel_clear();
        io_log("clear: selection reset\r\n");
        return;
    }
    if (strcasecmp(cmd, "sel") == 0) {
        if (argc < 2 || strcasecmp(argv[1], "ls") == 0) {
            targets_list_sel();
            return;
        }
        if (strcasecmp(argv[1], "clear") == 0) {
            targets_sel_clear();
            io_log("sel: cleared\r\n");
            return;
        }
        int idx = atoi(argv[1]);
        if (idx < 0 || idx >= targets_ap_count()) {
            io_log("sel: bad index\r\n");
            return;
        }
        targets_sel_toggle((uint16_t)idx);
        io_log("sel: %d %s\r\n", idx,
               targets_sel_contains((uint16_t)idx) ? "on" : "off");
        return;
    }
    if (strcasecmp(cmd, "mode") == 0) {
        if (argc < 2) {
            io_log("mode: %s\r\n", targets_mode_name(targets_get_mode()));
            return;
        }
        attack_mode_t m;
        if (targets_mode_from_name(argv[1], &m) != 0) {
            io_log("mode: unknown (broadcast|unicast|disassoc|authflood|mixed)\r\n");
            return;
        }
        targets_set_mode(m);
        io_log("mode: %s\r\n", targets_mode_name(m));
        return;
    }
    if (strcasecmp(cmd, "start") == 0) {
        drop_remote_channels();
        /* duration is optional; 0 or omitted means run until stop */
        uint32_t d = (argc >= 2) ? (uint32_t)atoi(argv[1]) : 0;
        uint32_t pps = (argc >= 3) ? (uint32_t)atoi(argv[2]) : 0;
        attack_start(d, pps);
        return;
    }
    if (strcasecmp(cmd, "nuke") == 0) {
        drop_remote_channels();
        uint32_t d = (argc >= 2) ? (uint32_t)atoi(argv[1]) : 30;
        uint32_t pps = (argc >= 3) ? (uint32_t)atoi(argv[2]) : 0;
        attack_nuke_start(d, pps);
        return;
    }
    if (strcasecmp(cmd, "rate") == 0) {
        if (argc >= 2) {
            attack_set_rate((uint32_t)atoi(argv[1]));
        } else {
            uint32_t r = attack_get_rate();
            io_log("rate: default %u pps%s\r\n", (unsigned)r,
                   r == 0 ? " (unlimited)" : "");
        }
        return;
    }
    if (strcasecmp(cmd, "stop") == 0) {
        attack_stop();
        return;
    }
    if (strcasecmp(cmd, "status") == 0) {
        attack_print_status();
        return;
    }
    if (strcasecmp(cmd, "state") == 0) {
        attack_stats_t st;
        attack_get_stats(&st);
        char buf[512];
        snprintf(buf, sizeof(buf),
                 "{\"run\":%d,\"nuke\":%d,\"elapsed\":%u,\"pkts\":%u,"
                 "\"pps\":%.0f,\"rate\":%u,\"mode\":\"%s\","
                 "\"aps\":%d,\"sel\":%d,\"wifi\":%d,\"ctl\":%u,"
                 "\"dur\":%d,\"lp\":%d,\"auto\":%d}\r\n",
                 (int)st.running, (int)st.nuke, (unsigned)st.elapsed_s,
                 (unsigned)st.total_pkts, (double)st.pps, (unsigned)st.rate_pps,
                 st.mode_name ? st.mode_name : "mixed",
                 targets_ap_count(), targets_sel_count(),
                 (int)wifi_ctrl_radio_is_on(), (unsigned)ctl_mask(),
                 ui_get_duration(), (int)ui_get_low_power(),
                 (int)ui_get_auto_resume());
        io_log("%s", buf);
        return;
    }
    if (strcasecmp(cmd, "dur") == 0) {
        if (argc >= 2) {
            ui_set_duration(atoi(argv[1]));
        }
        io_log("dur: %d\r\n", ui_get_duration());
        return;
    }
    if (strcasecmp(cmd, "lp") == 0) {
        bool on = ui_get_low_power();
        if (argc >= 2) {
            on = (strcasecmp(argv[1], "on") == 0);
            ui_set_low_power(on);
        }
        io_log("lp: %d\r\n", (int)on);
        return;
    }
    if (strcasecmp(cmd, "auto") == 0) {
        bool on = ui_get_auto_resume();
        if (argc >= 2) {
            on = (strcasecmp(argv[1], "on") == 0);
            ui_set_auto_resume(on);
        }
        io_log("auto: %d\r\n", (int)on);
        return;
    }
    if (strcasecmp(cmd, "wl") == 0) { cmd_acl(argc, argv, true);  return; }
    if (strcasecmp(cmd, "bl") == 0) { cmd_acl(argc, argv, false); return; }

    if (strcasecmp(cmd, "dev") == 0) {
        if (argc < 2) { io_log("usage: dev scan [sec] | dev ls\r\n"); return; }
        if (strcasecmp(argv[1], "ls") == 0) {
            targets_list_stas_machine();
        } else if (strcasecmp(argv[1], "scan") == 0) {
            uint32_t sec = (argc >= 3) ? (uint32_t)atoi(argv[2]) : 13;
            targets_clear_stas();
            sniffer_sweep(sec);
            targets_list_stas_machine();
        } else {
            io_log("usage: dev scan [sec] | dev ls\r\n");
        }
        return;
    }

    if (strcasecmp(cmd, "ctl") == 0) {
        if (argc < 3) {
            io_log("ctl: mask=0x%02x serial=%d ble=%d ap=%d screen=%d\r\n",
                   ctl_mask(), ctl_on(CTL_SERIAL), ctl_on(CTL_BLE),
                   ctl_on(CTL_AP), ctl_on(CTL_SCREEN));
            return;
        }
        ctl_t t = CTL_SERIAL;
        if      (strcasecmp(argv[1], "serial") == 0) t = CTL_SERIAL;
        else if (strcasecmp(argv[1], "ble") == 0)    t = CTL_BLE;
        else if (strcasecmp(argv[1], "ap") == 0)     t = CTL_AP;
        else if (strcasecmp(argv[1], "screen") == 0) t = CTL_SCREEN;
        else { io_log("usage: ctl [serial|ble|ap|screen] [on|off]\r\n"); return; }
        bool on = (strcasecmp(argv[2], "on") == 0);
        if (!ctl_set(t, on)) {
            io_log("ctl: refused (%s)\r\n",
                   (t == CTL_SERIAL || t == CTL_SCREEN) ? "KEEP 1 LOCAL" : "STOP FIRST");
            return;
        }
        io_log("ctl: %s=%d mask=0x%02x\r\n", argv[1], (int)on, ctl_mask());
        return;
    }
    if (strcasecmp(cmd, "txpower") == 0) {
        if (argc >= 2) {
            int dbm = atoi(argv[1]);
            int got = wifi_ctrl_set_tx_power_dbm(dbm);
            io_log("txpower: %d dBm%s\r\n", got, got < 0 ? " (failed)" : "");
        } else {
            io_log("txpower: %d dBm\r\n", wifi_ctrl_get_tx_power_dbm());
        }
        return;
    }
    if (strcasecmp(cmd, "backlight") == 0) {
        if (argc >= 2 && strcasecmp(argv[1], "off") == 0) {
            gfx_display_backlight(false);
        } else if (argc >= 2 && strcasecmp(argv[1], "on") == 0) {
            gfx_display_backlight(true);
        }
        io_log("backlight: %d\r\n", (int)gfx_display_backlight_state());
        return;
    }
    if (strcasecmp(cmd, "dur") == 0) {
        if (argc < 2) {
            io_log("dur: %ds\r\n", ui_get_duration());
            return;
        }
        char *end = NULL;
        long v = strtol(argv[1], &end, 10);
        if (end == argv[1] || *end != '\0' || v < 1 || v > 9999) {
            io_log("dur: bad (1..9999 seconds)\r\n");
            return;
        }
        ui_set_duration((int)v);
        io_log("dur: %lds\r\n", v);
        return;
    }
    if (strcasecmp(cmd, "lp") == 0) {
        bool on = (argc >= 2) ? (strcasecmp(argv[1], "on") == 0) : false;
        ui_set_low_power(on);
        io_log("lp: %s\r\n", on ? "on" : "off");
        return;
    }
    if (strcasecmp(cmd, "wifi") == 0) {
        if (argc < 2 || strcasecmp(argv[1], "status") == 0) {
            io_log("wifi: %s\r\n", wifi_ctrl_radio_is_on() ? "on" : "off");
            return;
        }
        if (strcasecmp(argv[1], "off") == 0) {
            attack_stop();
            /* Let the attack task leave the TX path before we stop the radio. */
            vTaskDelay(pdMS_TO_TICKS(200));
            wifi_ctrl_radio_off();
            return;
        }
        if (strcasecmp(argv[1], "on") == 0) {
            wifi_ctrl_radio_on();
            return;
        }
        io_log("usage: wifi <on|off|status>\r\n");
        return;
    }
    if (strcasecmp(cmd, "reset") == 0 || strcasecmp(cmd, "reboot") == 0) {
        io_log("reset: restarting chip in 200ms\r\n");
        /* Give the I/O bus time to drain before the chip restarts. */
        vTaskDelay(pdMS_TO_TICKS(200));
        esp_restart();
        return;  /* unreachable */
    }

    io_log("unknown: %s (try `help`)\r\n", cmd);
}

void cli_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
    s_len = 0;
}

void cli_exec(const char *line)
{
    if (!line) return;
    char copy[CLI_LINE_MAX];
    size_t n = strlen(line);
    if (n >= sizeof(copy)) n = sizeof(copy) - 1;
    memcpy(copy, line, n);
    copy[n] = '\0';
    run_line(copy);
}

void cli_feed(const char *bytes, size_t len)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    for (size_t i = 0; i < len; i++) {
        char c = bytes[i];
        if (c == '\r') continue;
        if (c == '\n') {
            s_line[s_len] = '\0';
            char copy[CLI_LINE_MAX];
            memcpy(copy, s_line, s_len + 1);
            s_len = 0;
            xSemaphoreGive(s_mutex);
            run_line(copy);
            xSemaphoreTake(s_mutex, portMAX_DELAY);
            continue;
        }
        if (c == 0x08 || c == 0x7f) {  /* backspace / DEL */
            if (s_len > 0) s_len--;
            continue;
        }
        if (s_len < CLI_LINE_MAX - 1) {
            s_line[s_len++] = c;
        } else {
            /* line too long — drop */
            s_len = 0;
        }
    }
    xSemaphoreGive(s_mutex);
}
