/**
 * @file ui_pages.c
 * @brief 5 个平级页面绘制与命中测试（4px 栅格 + 圆弦安全区）。
 *
 * 版式骨架来自 docs/design/round-ui-grid.md：
 *   标题 24..48 · 眉线 y=50（96×1）· 值带 52..76 · 主体 80..192/200
 * 视觉语言来自 docs/design/round-ui-terminal.md：
 *   亮度阶梯 LINE<DIM<TEXT<PRIMARY；青=位置/进行中、绿=已选、琥珀=等待、红=发射。
 *
 * 顶部刻度弧 + 页码弧是全局 chrome（ui_page_chrome / ui_page_dots），
 * 不随页面滑动；ATTACK 的进度直接点亮顶部刻度（不新增矩形）。
 */
#include "ui_pages.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "ui_theme.h"

/* ------------------------------------------------------------------ */
/* 信道分组（下标 0 = ANY）                                            */
/* ------------------------------------------------------------------ */
/* NOTE (2026-11-29): the CHANNEL page and its band/channel group tables were
 * removed; targeting is done only through the AP LIST. */

/* ------------------------------------------------------------------ */
/* 小工具                                                              */
/* ------------------------------------------------------------------ */
static void r(const ui_canvas_t *c, int x, int y, int w, int h, uint16_t col)
{
    gfx_band_rect(c->b, x + c->ox, y, w, h, col);
}

static void t(const ui_canvas_t *c, int x, int y, const char *s, uint16_t fg,
              gfx_font_t font)
{
    gfx_band_text_trans(c->b, x + c->ox, y, s, fg, font);
}

static void t_bg(const ui_canvas_t *c, int x, int y, const char *s,
                 uint16_t fg, uint16_t bg, gfx_font_t font)
{
    gfx_band_text(c->b, x + c->ox, y, s, fg, bg, font);
}

static void t_c(const ui_canvas_t *c, int y, const char *s, uint16_t fg, gfx_font_t font)
{
    int w = gfx_text_width(s, font);
    t(c, (GFX_SCREEN_W - w) / 2, y, s, fg, font);
}


static void border(const ui_canvas_t *c, int x, int y, int w, int h, uint16_t col)
{
    r(c, x, y, w, 1, col);
    r(c, x, y + h - 1, w, 1, col);
    r(c, x, y, 1, h, col);
    r(c, x + w - 1, y, 1, h, col);
}

/* 背景：近黑 + 网格点（只画圆内的点） */
static void bg_grid(const ui_canvas_t *c)
{
    gfx_band_fill(c->b, UI_C_BG);
    for (int gy = 12; gy < GFX_SCREEN_H; gy += 24) {
        for (int gx = 12; gx < GFX_SCREEN_W; gx += 24) {
            int dx = gx - 120;
            int dy = gy - 120;
            if (dx * dx + dy * dy <= UI_SAFE_R * UI_SAFE_R) {
                r(c, gx, gy, 2, 2, UI_C_BG_LIFT);
            }
        }
    }
}

/* 页名 + 眉线 */
static void title_rule(const ui_canvas_t *c, const char *title)
{
    t_c(c, UI_TITLE_Y, title, UI_C_PRIMARY, UI_F_TITLE);
    r(c, UI_RULE_X, UI_RULE_Y, UI_RULE_W, 1, UI_C_LINE);
}

/* Wi-Fi 5 级信号条：3px 宽、间距 2、高度 5..17，RUNNING 逐格递进循环 */
static void rf_icon(const ui_canvas_t *c, int x, int y, int state, uint32_t now_ms, int taps)
{
    int level = taps > 0 ? taps : (int)((now_ms / 250u) % 5u) + 1;
    for (int i = 0; i < 5; i++) {
        int h = 5 + 3 * i;
        int bx = x + i * 5;
        int by = y + 18 - h;
        uint16_t col;
        if (taps > 0) {
            col = (i < taps) ? UI_C_DANGER : UI_C_LINE;
        } else if (state == 1) {
            col = UI_C_WARN;
        } else if (i < level) {
            col = (state == 2) ? UI_C_DANGER : UI_C_ACCENT;
        } else {
            col = UI_C_LINE;
        }
        r(c, bx, by, 3, h, col);
    }
}
/* 标题右侧的“当前打法”小钉 */
static void mode_pin(const ui_canvas_t *c, const char *title, bool active)
{
    if (!active) {
        return;
    }
    int w = gfx_text_width(title, UI_F_TITLE);
    int x = 120 + w / 2 + 8;
    r(c, x, UI_TITLE_Y + 16, 6, 6, UI_C_ACCENT);
}

static void scroll_bar(const ui_canvas_t *c, int scroll, int view, int max)
{
    if (max <= 0) {
        return;
    }
    r(c, UI_SB_X, UI_SB_Y, UI_SB_W, UI_SB_H, UI_C_LINE);
    int tw = UI_SB_W * view / (view + max);
    if (tw < 14) {
        tw = 14;
    }
    if (tw > UI_SB_W) {
        tw = UI_SB_W;
    }
    int tx = UI_SB_X + (UI_SB_W - tw) * scroll / max;
    r(c, tx, UI_SB_Y, tw, UI_SB_H, UI_C_PRIMARY);
}

/* ------------------------------------------------------------------ */
/* 全局 chrome：顶部刻度弧                                              */
/* ------------------------------------------------------------------ */
typedef struct {
    int x, y, w, h;
} tick_t;

/* 左→右 12 枚（r=115, θ240..300），第 6 枚是破格活点，第 7 枚是中轴长钉 */
static const tick_t s_ticks[UI_TICK_TOP_COUNT] = {
    {62, 20, 1, 4}, {71, 16, 1, 3}, {81, 12, 1, 3}, {90, 9, 1, 3},
    {100, 7, 1, 3}, {109, 4, 2, 2}, {119, 5, 2, 6},
    {139, 7, 1, 3}, {149, 9, 1, 3}, {158, 12, 1, 3}, {168, 16, 1, 3}, {177, 20, 1, 4},
};

/* 弧形边轨：r=104，8 枚 2×2，左右反向环流（右轨 x_m = 238 − x） */
static void side_rails(const ui_canvas_t *c, const ui_model_t *m, uint32_t now_ms)
{
    static const int lx[8] = {25, 20, 17, 16, 16, 17, 20, 25};
    static const int ly[8] = {76, 88, 101, 113, 126, 138, 151, 163};

    for (int i = 0; i < 8; i++) {
        bool end = (i == 0 || i == 7);
        uint16_t col = (!m->wifi_on && end) ? UI_C_WARN : UI_C_LINE;
        r(c, lx[i], ly[i], 2, 2, col);
        r(c, 238 - lx[i], ly[i], 2, 2, col);
    }

    int S = (int)((now_ms / 250u) % 8u);
    int R = 7 - S;
    if (m->running) {
        r(c, lx[S] - 1, ly[S] - 1, 4, 4, UI_C_ACCENT);
        r(c, lx[(S + 7) % 8], ly[(S + 7) % 8], 2, 2, UI_C_DIM);
        r(c, 238 - lx[R] - 1, ly[R] - 1, 4, 4, UI_C_ACCENT);
        r(c, 238 - lx[(R + 1) % 8], ly[(R + 1) % 8], 2, 2, UI_C_DIM);
    } else if (m->wifi_on) {
        /* 待机：暗色慢流，保持“活着” */
        r(c, lx[S], ly[S], 2, 2, UI_C_DIM);
        r(c, 238 - lx[R], ly[R], 2, 2, UI_C_DIM);
    }
}
void ui_page_chrome(const ui_canvas_t *c, const ui_model_t *m, int page, uint32_t now_ms)
{
    side_rails(c, m, now_ms);

    int lit = 0;
    if (m->running && m->dur_s > 0) {
        lit = (int)((unsigned long)m->elapsed_s * UI_TICK_TOP_COUNT / (unsigned long)m->dur_s);
        if (lit > UI_TICK_TOP_COUNT) {
            lit = UI_TICK_TOP_COUNT;
        }
    }
    bool blink = ((now_ms / 500u) & 1u) == 0u;

    for (int i = 0; i < UI_TICK_TOP_COUNT; i++) {
        uint16_t col = UI_C_LINE;
        if (i == 5) {
            /* 破格活点：全局状态灯 */
            if (!m->wifi_on) {
                col = UI_C_WARN;
            } else if (m->running) {
                col = (m->dur_s == 0) ? (blink ? UI_C_DANGER : UI_C_LINE)
                                      : (lit > 5 ? UI_C_ACCENT : UI_C_DIM);
            } else {
                col = UI_C_DIM;
            }
        } else if (!m->wifi_on) {
            col = (i == 0 || i == UI_TICK_TOP_COUNT - 1) ? UI_C_WARN : UI_C_LINE;
        } else if (m->running) {
            if (m->dur_s == 0) {
                col = (i == 6) ? (blink ? UI_C_DANGER : UI_C_LINE) : UI_C_LINE;
            } else if (i < lit) {
                col = (i == 6) ? UI_C_ACCENT : UI_C_PRIMARY;
            }
        }
        const tick_t *tk = &s_ticks[i];
        r(c, tk->x, tk->y, tk->w, tk->h, col);
    }
}

void ui_page_dots(const ui_canvas_t *c, int active)
{
    /* 页码弧：r=93，4 个位置（左→右 = 第 1 页 → 第 4 页），当前页 6×6，其余 4×4 */
    static const int cx[4] = {88, 109, 131, 152};
    static const int cy[4] = {207, 213, 213, 207};
    for (int i = 0; i < 4; i++) {
        bool on = (i == active);
        int d = on ? 6 : 4;
        uint16_t col = on ? UI_C_PRIMARY : UI_C_LINE;
        r(c, cx[i] - d / 2, cy[i] - d / 2, d, d, col);
    }
}

/* ------------------------------------------------------------------ */
/* ATTACK                                                              */
/* ------------------------------------------------------------------ */
static void draw_attack(const ui_canvas_t *c, const ui_model_t *m, uint32_t now)
{
    bg_grid(c);
    title_rule(c, "[RF ATTACK]");

    const char *state;
    uint16_t state_col;
    if (!m->wifi_on) {
        state = "RF OFF";
        state_col = UI_C_WARN;
    } else if (m->running) {
        state = "JAMMING";
        state_col = UI_C_DANGER;
    } else {
        state = "ESP-C5";
        state_col = UI_C_PRIMARY;
    }
    t_c(c, UI_AK_STATE_Y, state, state_col, UI_F_TITLE);
    rf_icon(c, 182, 52, !m->wifi_on ? 1 : (m->running ? 2 : 0), now, 0);

    /* 光标：周期 = 2× 帧间隔（空闲 1000ms / 运行 500ms），每帧翻转 */
    uint32_t period = m->running ? 500u : 1000u;
    if (((now / period) & 1u) == 0u) {
        int w = gfx_text_width(state, UI_F_TITLE);
        r(c, (GFX_SCREEN_W + w) / 2 + UI_AK_CURSOR_GAP, UI_AK_STATE_Y + 3,
          UI_AK_CURSOR_W, UI_AK_CURSOR_H, state_col);
    }

    /* 目标胶囊：运行中同时显示目标速率，点一下去对应目标页 */
    char tgt[24];
    uint16_t tgt_col = UI_C_PRIMARY;
    if (m->running && m->rate_pps > 0) {
        tgt_col = UI_C_ACCENT;
        snprintf(tgt, sizeof(tgt), "AP%d %uPPS", m->sel_count,
                 (unsigned)m->rate_pps);
    } else if (m->sel_count > 0) {
        snprintf(tgt, sizeof(tgt), "AP %d SEL", m->sel_count);
    } else {
        tgt_col = UI_C_ACCENT;
        snprintf(tgt, sizeof(tgt), "SELECT AP");
    }
    r(c, UI_AK_TARGET_X, UI_AK_TARGET_Y, UI_AK_TARGET_W, UI_AK_TARGET_H, UI_C_PANEL);
    border(c, UI_AK_TARGET_X, UI_AK_TARGET_Y, UI_AK_TARGET_W, UI_AK_TARGET_H, UI_C_LINE);
    t_c(c, UI_AK_TARGET_Y + 4, tgt, tgt_col, UI_F_BODY);

    /* 主按钮（拒绝时 120ms 抖动） */
    int bx = UI_AK_BTN_X;
    if (m->shake) {
        bx += ((now / 40u) & 1u) ? 2 : -2;
    }
    uint16_t btn_col = m->running ? UI_C_DANGER : UI_C_PRIMARY;
    const char *btn = m->running ? "[ STOP ]" : "[START]";
    r(c, bx, UI_AK_BTN_Y, UI_AK_BTN_W, UI_AK_BTN_H, btn_col);
    t_bg(c, bx + (UI_AK_BTN_W - gfx_text_width(btn, UI_F_BIG)) / 2,
         UI_AK_BTN_Y + 8, btn, UI_C_ON_DARK, btn_col, UI_F_BIG);

    char l1[40];
    if (m->running) {
        snprintf(l1, sizeof(l1), "T+%04luS %05luPPS",
                 (unsigned long)m->elapsed_s, (unsigned long)m->pps);
    } else {
        snprintf(l1, sizeof(l1), "%s", m->scan_busy ? "SCANNING..." : "2.4G + 5G");
    }
    t_c(c, UI_AK_STAT1_Y, l1, m->running ? UI_C_TEXT : UI_C_DIM, UI_F_BODY);

    char l2[48];
    uint16_t l2_col = UI_C_DIM;
    if (m->toast != NULL) {
        snprintf(l2, sizeof(l2), "%s", m->toast);
        l2_col = UI_C_WARN;
    } else if (m->running) {
        snprintf(l2, sizeof(l2), "2.4G %lu 5G %lu BL %lu",
                 (unsigned long)m->pkts_24, (unsigned long)m->pkts_5,
                 (unsigned long)m->pkts_bl);
    } else {
        snprintf(l2, sizeof(l2), "%s", "TAP START TO RUN");
    }
    if (gfx_text_width(l2, UI_F_BODY) <= UI_INNER_W) {
        t_c(c, UI_AK_STAT2_Y, l2, l2_col, UI_F_BODY);
    } else {
        t_c(c, UI_AK_STAT2_Y + 2, l2, l2_col, UI_F_META);
    }

    /* 攻击进度条：有时长按比例，不限时则一个来回扫描的色块。 */
    if (m->running) {
        const int px = 40, py = 201, pw = 160, ph = 2;
        r(c, px, py, pw, ph, UI_C_LINE);
        int fill = 0;
        if (m->dur_s > 0) {
            if (m->elapsed_s >= (uint32_t)m->dur_s) {
                fill = pw;
            } else {
                fill = (int)((uint64_t)pw * m->elapsed_s / (uint32_t)m->dur_s);
            }
        } else {
            int pos = (int)((now / 20u) % (uint32_t)(pw + 40)) - 20;
            fill = pos < 0 ? 0 : (pos > pw ? pw : pos);
            r(c, px, py, fill, ph, UI_C_DANGER);
            fill = -1;  /* only draw the moving head */
            int head = pos < 0 ? 0 : (pos > pw - 30 ? pw - 30 : pos);
            r(c, px + head, py, 30, ph, UI_C_DANGER);
        }
        if (fill > 0) {
            r(c, px, py, fill, ph, UI_C_DANGER);
        }
    }
}

/* ------------------------------------------------------------------ */
/* AP LIST                                                             */
/* ------------------------------------------------------------------ */
static void draw_ap_row(const ui_canvas_t *c, const ui_model_t *m, int idx, int y,
                        bool pressed)
{
    const ui_ap_t *ap = &m->aps[idx];
    bool sel = ap->selected;
    r(c, UI_AP_ROW_X, y, UI_AP_ROW_W, UI_AP_ROW_H, sel ? UI_C_PANEL_HI : UI_C_PANEL);
    border(c, UI_AP_ROW_X, y, UI_AP_ROW_W, UI_AP_ROW_H, pressed ? UI_C_ACCENT : UI_C_LINE);
    if (sel) {
        r(c, UI_AP_ROW_X, y, 3, UI_AP_ROW_H, UI_C_PRIMARY);
    }

    char ssid[20];
    snprintf(ssid, sizeof(ssid), "%.15s", ap->ssid[0] ? ap->ssid : "-");
    t(c, 40, y + 2, ssid, UI_C_TEXT, UI_F_BODY);

    char meta[32];
    if (ap->rssi <= -100) {
        snprintf(meta, sizeof(meta), "#%02d C%u %s %d",
                 idx, (unsigned)ap->channel, ap->band5 ? "5G" : "2G", (int)ap->rssi);
    } else {
        snprintf(meta, sizeof(meta), "#%02d CH%u %s %d",
                 idx, (unsigned)ap->channel, ap->band5 ? "5G" : "2G", (int)ap->rssi);
    }
    t(c, 40, y + 18, meta, UI_C_DIM, UI_F_BODY);

    int bx = UI_AP_BOX_X;
    int by = y + UI_AP_BOX_Y_OFF;
    if (sel) {
        r(c, bx, by, UI_AP_BOX_W, UI_AP_BOX_H, UI_C_PRIMARY);
        t(c, bx + 4, by + 8, "[X]", UI_C_ON_DARK, UI_F_BODY);
    } else {
        border(c, bx, by, UI_AP_BOX_W, UI_AP_BOX_H, pressed ? UI_C_ACCENT : UI_C_LINE);
        t(c, bx + 4, by + 8, "[ ]", UI_C_DIM, UI_F_BODY);
    }
}

static void draw_ap_page(const ui_canvas_t *c, const ui_model_t *m, int scroll, int pressed)
{
    bg_grid(c);

    for (int i = 0; i < m->ap_count; i++) {
        int y = UI_AP_LIST_TOP - scroll + i * UI_AP_ROW_H;
        if (y < UI_AP_LIST_TOP || y + UI_AP_ROW_H > UI_AP_VIEW_BOTTOM) {
            continue;
        }
        draw_ap_row(c, m, i, y, pressed == i);
    }

    title_rule(c, "[AP LIST]");
    mode_pin(c, "[AP LIST]", true);

    char sub[32];
    uint16_t sub_col = UI_C_DIM;
    if (m->hint == 2) {
        snprintf(sub, sizeof(sub), "CLEAR %d SEL?", m->sel_count);
        sub_col = UI_C_WARN;
    } else if (m->hint == 1) {
        snprintf(sub, sizeof(sub), "[ ] TO SELECT");
    } else if (!m->wifi_on) {
        snprintf(sub, sizeof(sub), "WIFI OFF");
        sub_col = UI_C_WARN;
    } else {
        snprintf(sub, sizeof(sub), "%d AP %d SEL", m->ap_count, m->sel_count);
    }
    t(c, UI_AP_SUB_X, UI_AP_SUB_Y, sub, sub_col, UI_F_BODY);

    uint16_t scan_col = m->scan_busy ? UI_C_WARN : UI_C_PRIMARY;
    r(c, UI_AP_SCAN_X, UI_AP_SCAN_Y, UI_AP_SCAN_W, UI_AP_SCAN_H, UI_C_PANEL);
    border(c, UI_AP_SCAN_X, UI_AP_SCAN_Y, UI_AP_SCAN_W, UI_AP_SCAN_H,
           m->scan_busy ? UI_C_WARN : UI_C_LINE);
    const char *scan = m->scan_busy ? "WAIT" : "SCAN";
    t(c, UI_AP_SCAN_X + (UI_AP_SCAN_W - gfx_text_width(scan, UI_F_BODY)) / 2,
      UI_AP_SCAN_Y + 4, scan, scan_col, UI_F_BODY);

    if (m->ap_count == 0) {
        const char *msg = !m->wifi_on ? "WIFI OFF"
                        : (m->scan_busy ? "SCANNING..." : "NO AP YET");
        uint16_t col = (m->wifi_on && !m->scan_busy) ? UI_C_DIM : UI_C_WARN;
        t_c(c, 128, msg, col, UI_F_BODY);
        t_c(c, 152, "TAP SCAN ABOVE", UI_C_DIM, UI_F_BODY);
    }

    scroll_bar(c, scroll, ui_page_view_h(UI_PAGE_AP, m), ui_page_max_scroll(UI_PAGE_AP, m));
}

/* NOTE (2026-11-29): CHANNEL page removed (band/channel filter is gone). */
/* ------------------------------------------------------------------ */
/* SETTINGS                                                            */
/* ------------------------------------------------------------------ */
static void draw_settings(const ui_canvas_t *c, const ui_model_t *m)
{
    bg_grid(c);
    title_rule(c, "[SETTINGS]");

    char dur[16];
    if (m->dur_s > 0) {
        snprintf(dur, sizeof(dur), "%ds", m->dur_s);
    } else {
        snprintf(dur, sizeof(dur), "INF");
    }

    /* 2×2 瓦片：DURATION / WIFI / AUTO RESUME / CLEAR ALL */
    const char *labels[4] = {"DURATION", "LOW POWER", "AUTO RESUME", "CLEAR ALL"};
    const char *vals[4] = {dur, m->low_power ? "ON" : "OFF",
                           m->auto_resume ? "ON" : "OFF", "TAP"};
    uint16_t cols[4] = {UI_C_PRIMARY,
                        m->low_power ? UI_C_ACCENT : UI_C_DIM,
                        m->auto_resume ? UI_C_ACCENT : UI_C_DIM,
                        UI_C_DIM};

    for (int i = 0; i < 4; i++) {
        int col = i % 2;
        int row = i / 2;
        int x = UI_SET_X0 + col * (UI_SET_TILE_W + UI_SET_GAP);
        int y = UI_SET_Y0 + row * (UI_SET_TILE_H + UI_SET_GAP);
        r(c, x, y, UI_SET_TILE_W, UI_SET_TILE_H, UI_C_PANEL);
        border(c, x, y, UI_SET_TILE_W, UI_SET_TILE_H, UI_C_LINE);
        t(c, x + 8, y + 7, labels[i], UI_C_DIM, UI_F_META);
        int vw = gfx_text_width(vals[i], UI_F_TITLE);
        t(c, x + (UI_SET_TILE_W - vw) / 2, y + 26, vals[i], cols[i], UI_F_TITLE);
    }
}
/* ------------------------------------------------------------------ */
/* CONTROL：四通道开关 + 底部 MAC（单页，无二级菜单）                  */
/* ------------------------------------------------------------------ */
static void draw_control_page(const ui_canvas_t *c, const ui_model_t *m)
{
    bg_grid(c);
    title_rule(c, "[CONTROL]");
    const char *labels[4] = {"SERIAL", "BLE", "WIFI AP", "SCREEN"};
    for (int i = 0; i < 4; i++) {
        int col = i % 2;
        int row = i / 2;
        int x = UI_CFG_X0 + col * (UI_CFG_TILE_W + UI_CFG_GAP);
        int y = UI_CFG_Y0 + row * (UI_CFG_TILE_H + UI_CFG_GAP);
        bool on = (m->ctl_mask & (1u << i)) != 0;
        r(c, x, y, UI_CFG_TILE_W, UI_CFG_TILE_H, UI_C_PANEL);
        border(c, x, y, UI_CFG_TILE_W, UI_CFG_TILE_H, UI_C_LINE);
        t(c, x + 8, y + 6, labels[i], UI_C_DIM, UI_F_META);
        const char *val = on ? "ON" : "OFF";
        uint16_t vcol = on ? UI_C_PRIMARY : UI_C_DIM;
        int vw = gfx_text_width(val, UI_F_TITLE);
        t(c, x + (UI_CFG_TILE_W - vw) / 2, y + 20, val, vcol, UI_F_TITLE);
    }

    char mac[24];
    snprintf(mac, sizeof(mac), "MAC %.17s", m->mac[0] ? m->mac : "--");
    t_c(c, 196, mac, UI_C_DIM, UI_F_META);
}
/* ------------------------------------------------------------------ */
/* 时长编辑器（模态小键盘）                                            */
/* ------------------------------------------------------------------ */
static const char *const s_ed_keys[12] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "DEL", "OK",
};

void ui_page_draw_editor(const ui_canvas_t *c, const ui_model_t *m)
{
    bg_grid(c);

    t_c(c, UI_TITLE_Y, "[DURATION]", UI_C_PRIMARY, UI_F_TITLE);

    r(c, UI_ED_ESC_X, UI_ED_ESC_Y, UI_ED_ESC_W, UI_ED_ESC_H, UI_C_PANEL);
    border(c, UI_ED_ESC_X, UI_ED_ESC_Y, UI_ED_ESC_W, UI_ED_ESC_H, UI_C_LINE);
    t(c, UI_ED_ESC_X + (UI_ED_ESC_W - gfx_text_width("ESC", UI_F_BODY)) / 2,
      UI_ED_ESC_Y + 4, "ESC", UI_C_DIM, UI_F_BODY);

    char val[16];
    if (m->edit_digits == 0) {
        snprintf(val, sizeof(val), "0s");
    } else {
        snprintf(val, sizeof(val), "%ds", m->edit_value);
    }
    t_c(c, UI_ED_VALUE_Y, val, UI_C_PRIMARY, UI_F_BIG);

    for (int i = 0; i < 12; i++) {
        int col = i % UI_ED_COLS;
        int row = i / UI_ED_COLS;
        int x = UI_ED_KEY_X0 + col * (UI_ED_KEY_W + UI_ED_KEY_GX);
        int y = UI_ED_KEY_Y0 + row * (UI_ED_KEY_H + UI_ED_KEY_GY);
        bool ok = (i == 11);
        r(c, x, y, UI_ED_KEY_W, UI_ED_KEY_H, UI_C_PANEL);
        border(c, x, y, UI_ED_KEY_W, UI_ED_KEY_H, ok ? UI_C_PRIMARY : UI_C_LINE);
        uint16_t fg = ok ? UI_C_PRIMARY : UI_C_TEXT;
        if (i == 10) {
            fg = UI_C_DIM;
        }
        t(c, x + (UI_ED_KEY_W - gfx_text_width(s_ed_keys[i], UI_F_BODY)) / 2,
          y + 4, s_ed_keys[i], fg, UI_F_BODY);
    }
}

ui_hit_t ui_page_hit_editor(int x, int y)
{
    ui_hit_t hit = {UI_HIT_NONE, -1};
    if (x >= UI_ED_ESC_X && x < UI_ED_ESC_X + UI_ED_ESC_W &&
        y >= UI_ED_ESC_Y && y < UI_ED_ESC_Y + UI_ED_ESC_H) {
        hit.kind = UI_HIT_EDIT_ESC;
        return hit;
    }
    for (int i = 0; i < 12; i++) {
        int col = i % UI_ED_COLS;
        int row = i / UI_ED_COLS;
        int kx = UI_ED_KEY_X0 + col * (UI_ED_KEY_W + UI_ED_KEY_GX);
        int ky = UI_ED_KEY_Y0 + row * (UI_ED_KEY_H + UI_ED_KEY_GY);
        if (x >= kx && x < kx + UI_ED_KEY_W && y >= ky && y < ky + UI_ED_KEY_H) {
            hit.kind = UI_HIT_EDIT_KEY;
            hit.index = i;
            return hit;
        }
    }
    return hit;
}
/* ------------------------------------------------------------------ */
/* 公共 API                                                            */
/* ------------------------------------------------------------------ */
void ui_page_draw(int page, const ui_canvas_t *c, const ui_model_t *m,
                  int scroll, int focus, int pressed, uint32_t now_ms)
{
    if (c == NULL || c->b == NULL || m == NULL) {
        return;
    }
    switch (page) {
        case UI_PAGE_AP:
            draw_ap_page(c, m, scroll, pressed);
            break;
        case UI_PAGE_SETTINGS:
            draw_settings(c, m);
            break;
        case UI_PAGE_CONTROL:
            draw_control_page(c, m);
            break;
        default:
            draw_attack(c, m, now_ms);
            break;
    }
    (void)focus;
}

int ui_page_view_h(int page, const ui_model_t *m)
{
    switch (page) {
        case UI_PAGE_AP:
            return UI_AP_VIEW_BOTTOM - UI_AP_LIST_TOP;
        default:
            return GFX_SCREEN_H;
    }
}

int ui_page_content_h(int page, const ui_model_t *m)
{
    if (page == UI_PAGE_AP) {
        int n = m != NULL ? m->ap_count : 0;
        return n * UI_AP_ROW_H + 8;
    }
    return 0;
}

int ui_page_max_scroll(int page, const ui_model_t *m)
{
    int content = ui_page_content_h(page, m);
    int view = ui_page_view_h(page, m);
    int max = content - view;
    return max > 0 ? max : 0;
}

bool ui_page_scrollable(int page, const ui_model_t *m)
{
    return ui_page_max_scroll(page, m) > 0;
}

ui_hit_t ui_page_hit(int page, const ui_model_t *m, int scroll, int x, int y)
{
    ui_hit_t hit = {UI_HIT_NONE, -1};

    if (page == UI_PAGE_ATTACK) {
        if (x >= UI_AK_BTN_X && x < UI_AK_BTN_X + UI_AK_BTN_W &&
            y >= UI_AK_BTN_Y && y < UI_AK_BTN_Y + UI_AK_BTN_H) {
            hit.kind = UI_HIT_START_STOP;
        } else if (x >= UI_AK_TARGET_X && x < UI_AK_TARGET_X + UI_AK_TARGET_W &&
                   y >= UI_AK_TARGET_Y && y < UI_AK_TARGET_Y + UI_AK_TARGET_H) {
            hit.kind = UI_HIT_TARGET_CHIP;
        }
        return hit;
    }

    if (page == UI_PAGE_AP) {
        if (x >= UI_AP_SCAN_X && x < UI_AP_SCAN_X + UI_AP_SCAN_W &&
            y >= UI_AP_SCAN_Y && y < UI_AP_SCAN_Y + UI_AP_SCAN_H) {
            hit.kind = UI_HIT_SCAN;
            return hit;
        }
        if (y >= UI_AP_LIST_TOP) {
            int ly = y - UI_AP_LIST_TOP + scroll;
            int idx = ly / UI_AP_ROW_H;
            if (m != NULL && idx >= 0 && idx < m->ap_count) {
                int row_top = UI_AP_LIST_TOP - scroll + idx * UI_AP_ROW_H;
                /* Whole row is the select hit area; the checkbox is only the
                 * visual indicator, so the target is easy to hit. */
                bool in_row = (x >= UI_AP_ROW_X && x < UI_AP_ROW_X + UI_AP_ROW_W &&
                               y >= row_top && y < row_top + UI_AP_ROW_H);
                hit.kind = in_row ? UI_HIT_AP : UI_HIT_AP_BODY;
                hit.index = idx;
            }
        }
        return hit;
    }

    if (page == UI_PAGE_SETTINGS) {
        int col = -1;
        int row = -1;
        if (x >= UI_SET_X0 && x < UI_SET_X0 + UI_SET_TILE_W) {
            col = 0;
        } else if (x >= UI_SET_X0 + UI_SET_TILE_W + UI_SET_GAP &&
                   x < UI_SET_X0 + 2 * UI_SET_TILE_W + UI_SET_GAP) {
            col = 1;
        }
        if (y >= UI_SET_Y0 && y < UI_SET_Y0 + UI_SET_TILE_H) {
            row = 0;
        } else if (y >= UI_SET_Y0 + UI_SET_TILE_H + UI_SET_GAP &&
                   y < UI_SET_Y0 + 2 * UI_SET_TILE_H + UI_SET_GAP) {
            row = 1;
        }
        if (col >= 0 && row >= 0) {
            hit.kind = UI_HIT_SET_ROW;
            hit.index = row * 2 + col;
        }
        return hit;
    }

    if (page == UI_PAGE_CONTROL) {
        for (int i = 0; i < 4; i++) {
            int col = i % 2;
            int row = i / 2;
            int tx = UI_CFG_X0 + col * (UI_CFG_TILE_W + UI_CFG_GAP);
            int ty = UI_CFG_Y0 + row * (UI_CFG_TILE_H + UI_CFG_GAP);
            if (x >= tx && x < tx + UI_CFG_TILE_W &&
                y >= ty && y < ty + UI_CFG_TILE_H) {
                hit.kind = UI_HIT_CFG_ROW;
                hit.index = i;
                return hit;
            }
        }
        return hit;
    }

    return hit;
}