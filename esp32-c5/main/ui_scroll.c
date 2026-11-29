/**
 * @file ui_scroll.c
 * @brief 滚动/惯性/回弹实现。纯整数运算，无浮点、无 libm。
 */
#include "ui_scroll.h"

#include <stddef.h>

/* 橡皮筋：原始越界最多 90px，视觉位移 = 越界/3（最多 30px）。 */
#define UI_SCROLL_OVER_MAX 90
#define UI_SCROLL_RUBBER 3

/* 惯性：速度上限与停止阈值（px/s），衰减时间常数 160ms。 */
#define UI_SCROLL_VEL_MAX 3000
#define UI_SCROLL_VEL_MIN 30
#define UI_SCROLL_DECAY_MS 160

/* 越界回弹：每 60ms 走完剩余距离（20ms 一帧约 1/3）。 */
#define UI_SCROLL_SPRING_MS 60

static int clamp_int(int v, int lo, int hi)
{
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static int abs_int(int v)
{
    return v < 0 ? -v : v;
}

static int rubber(int raw, int max)
{
    if (raw < 0) {
        int over = -raw;
        if (over > UI_SCROLL_OVER_MAX) {
            over = UI_SCROLL_OVER_MAX;
        }
        return -(over / UI_SCROLL_RUBBER);
    }
    if (raw > max) {
        int over = raw - max;
        if (over > UI_SCROLL_OVER_MAX) {
            over = UI_SCROLL_OVER_MAX;
        }
        return max + over / UI_SCROLL_RUBBER;
    }
    return raw;
}

void ui_scroll_init(ui_scroll_t *s, int max)
{
    if (s == NULL) {
        return;
    }
    s->offset = 0;
    s->max = max < 0 ? 0 : max;
    s->vel = 0;
    s->dragging = false;
    s->drag_y = 0;
    s->drag_off = 0;
}

void ui_scroll_set_max(ui_scroll_t *s, int max)
{
    if (s == NULL) {
        return;
    }
    s->max = max < 0 ? 0 : max;
    if (s->offset > s->max) {
        s->offset = s->max;
    }
    if (s->offset < 0) {
        s->offset = 0;
    }
    if (s->drag_off > s->max) {
        s->drag_off = s->max;
    }
}

void ui_scroll_drag_begin(ui_scroll_t *s, int y)
{
    if (s == NULL) {
        return;
    }
    s->dragging = true;
    s->vel = 0;
    s->drag_y = y;
    s->drag_off = clamp_int(s->offset, 0, s->max);
}

void ui_scroll_drag_to(ui_scroll_t *s, int y)
{
    if (s == NULL || !s->dragging) {
        return;
    }
    int raw = s->drag_off - (y - s->drag_y);
    s->offset = rubber(raw, s->max);
}

void ui_scroll_drag_end(ui_scroll_t *s, int vel)
{
    if (s == NULL) {
        return;
    }
    s->dragging = false;
    if (s->offset < 0 || s->offset > s->max) {
        /* 越界时不做惯性，交给回弹 */
        s->vel = 0;
        return;
    }
    if (abs_int(vel) < UI_SCROLL_VEL_MIN) {
        s->vel = 0;
        return;
    }
    s->vel = clamp_int(vel, -UI_SCROLL_VEL_MAX, UI_SCROLL_VEL_MAX);
}

void ui_scroll_tick(ui_scroll_t *s, int dt_ms)
{
    if (s == NULL || s->dragging || dt_ms <= 0) {
        return;
    }

    if (s->offset < 0 || s->offset > s->max) {
        int target = s->offset < 0 ? 0 : s->max;
        int delta = target - s->offset;
        int step = delta * dt_ms / UI_SCROLL_SPRING_MS;
        if (step == 0) {
            step = delta > 0 ? 1 : -1;
        }
        if (abs_int(step) > abs_int(delta)) {
            step = delta;
        }
        s->offset += step;
        s->vel = 0;
        return;
    }

    if (s->vel == 0) {
        return;
    }

    int next = s->offset + s->vel * dt_ms / 1000;
    s->vel -= s->vel * dt_ms / UI_SCROLL_DECAY_MS;
    if (abs_int(s->vel) < UI_SCROLL_VEL_MIN) {
        s->vel = 0;
    }
    if (next < 0 || next > s->max) {
        next = clamp_int(next, 0, s->max);
        s->vel = 0;
    }
    s->offset = next;
}

bool ui_scroll_active(const ui_scroll_t *s)
{
    if (s == NULL) {
        return false;
    }
    return s->dragging || s->vel != 0 || s->offset < 0 || s->offset > s->max;
}

void ui_scroll_stop(ui_scroll_t *s)
{
    if (s == NULL) {
        return;
    }
    s->dragging = false;
    s->vel = 0;
    s->offset = clamp_int(s->offset, 0, s->max);
}