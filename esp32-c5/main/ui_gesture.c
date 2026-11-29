/**
 * @file ui_gesture.c
 * @brief 手势识别实现（整数、无依赖）。
 */
#include "ui_gesture.h"

#include <stddef.h>

/* 速度差分的有效采样间隔：太近的两次采样（抖动）忽略，避免速度爆表。 */
#define UI_GESTURE_VEL_MIN_DT_US 8000

/* 新样本权重 1/3，平滑掉触摸坐标的单步噪声。 */
#define UI_GESTURE_VEL_BLEND 3

static int abs_int(int v)
{
    return v < 0 ? -v : v;
}

void ui_gesture_init(ui_gesture_t *g)
{
    if (g == NULL) {
        return;
    }
    g->state = UI_GES_IDLE;
    g->x0 = g->y0 = 0;
    g->x = g->y = 0;
    g->vx = g->vy = 0;
    g->t0_us = 0;
    g->t_us = 0;
    g->duration_ms = 0;
    g->tap = false;
    g->long_press = false;
}

ui_gev_t ui_gesture_update(ui_gesture_t *g, bool down, int x, int y, int64_t now_us)
{
    if (g == NULL) {
        return UI_GEV_NONE;
    }

    if (!down) {
        if (g->state == UI_GES_IDLE) {
            return UI_GEV_NONE;
        }
        int64_t held_us = now_us - g->t0_us;
        g->duration_ms = held_us > 0 ? (int)(held_us / 1000) : 0;
        g->long_press = g->duration_ms >= UI_GESTURE_LONG_MS;
        g->tap = (g->state == UI_GES_DOWN) && !g->long_press;
        g->state = UI_GES_IDLE;
        return UI_GEV_UP;
    }

    if (g->state == UI_GES_IDLE) {
        g->state = UI_GES_DOWN;
        g->x0 = x;
        g->y0 = y;
        g->x = x;
        g->y = y;
        g->vx = 0;
        g->vy = 0;
        g->t0_us = now_us;
        g->t_us = now_us;
        g->duration_ms = 0;
        g->tap = false;
        g->long_press = false;
        return UI_GEV_DOWN;
    }

    /* 速度：本次位移 / 本次间隔，再做指数平滑 */
    int dx = x - g->x;
    int dy = y - g->y;
    int64_t dt_us = now_us - g->t_us;
    if (dt_us >= UI_GESTURE_VEL_MIN_DT_US) {
        int ivx = (int)((int64_t)dx * 1000000 / dt_us);
        int ivy = (int)((int64_t)dy * 1000000 / dt_us);
        g->vx = (g->vx * (UI_GESTURE_VEL_BLEND - 1) + ivx) / UI_GESTURE_VEL_BLEND;
        g->vy = (g->vy * (UI_GESTURE_VEL_BLEND - 1) + ivy) / UI_GESTURE_VEL_BLEND;
        g->t_us = now_us;
    }
    g->x = x;
    g->y = y;

    if (g->state == UI_GES_DOWN) {
        int adx = abs_int(x - g->x0);
        int ady = abs_int(y - g->y0);
        if (adx < UI_GESTURE_SLOP_PX && ady < UI_GESTURE_SLOP_PX) {
            return UI_GEV_NONE;
        }
        g->state = (adx >= ady) ? UI_GES_DRAG_H : UI_GES_DRAG_V;
    }

    return (g->state == UI_GES_DRAG_H) ? UI_GEV_DRAG_H : UI_GEV_DRAG_V;
}

ui_ges_state_t ui_gesture_axis(const ui_gesture_t *g)
{
    if (g == NULL) {
        return UI_GES_IDLE;
    }
    return g->state;
}

int ui_gesture_held_ms(const ui_gesture_t *g, int64_t now_us)
{
    if (g == NULL || g->state == UI_GES_IDLE) {
        return 0;
    }
    int64_t held = now_us - g->t0_us;
    return held > 0 ? (int)(held / 1000) : 0;
}