#pragma once

#include <stdint.h>
#include <stdbool.h>

void attack_init(void);

/* Targeted attack — uses the sel list; duration_seconds=0 runs until stop.
 * pps caps the average TX rate (0 = use the default set by `rate`; both 0 =
 * unlimited). */
bool attack_start(uint32_t duration_seconds, uint32_t pps);

/* Nuke — deauths every AP in the scan list with mixed mode. */
bool attack_nuke_start(uint32_t duration_seconds, uint32_t pps);

/* Quantified control: default pps cap used when start/nuke omit the argument.
 * 0 = unlimited; values above 5000 are clamped. */
void attack_set_rate(uint32_t pps);
uint32_t attack_get_rate(void);

/* NOTE (2026-11-28): the CH-energy "force" blind-jam mode was removed after
 * a controlled experiment measured +6.1 ms RTT but 0% loss / 0 disconnects
 * at 20 dBm; it failed the project's effectiveness gate. The measurement
 * method and data are in docs/channel-jam-test-2026-11-28.md. */

/* 污染/能量帧（pollute/force）与 ROOT -> JAM MODE 已整体移除；
 * 原因与评估见 docs/channel-jam-test-2026-11-28.md。 */

void attack_stop(void);

bool attack_is_running(void);
void attack_print_status(void);

/* Structured snapshot for the on-device UI (no logging side effects). */
typedef struct {
    bool        running;
    bool        nuke;
    const char *mode_name;   /* "nuke" or the configured attack mode */
    uint32_t    elapsed_s;
    uint32_t    total_pkts;
    float       pps;
    uint32_t    rate_pps;    /* requested cap for this run (0 = unlimited) */
    int         targets;     /* selected APs (attack) / scanned APs (nuke) */
    uint32_t    pkts_24;     /* 本轮已发到 2.4G 的帧数 */
    uint32_t    pkts_5;      /* 本轮已发到 5G 的帧数 */
    uint32_t    pkts_bl;     /* 本轮黑名单直打的帧数 */
} attack_stats_t;

void attack_get_stats(attack_stats_t *out);
