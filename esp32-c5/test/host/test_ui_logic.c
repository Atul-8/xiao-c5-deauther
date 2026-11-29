/*
 * 主机侧单元测试：滚动/惯性（ui_scroll）与手势识别（ui_gesture）。
 *
 * 这两个模块不依赖 ESP-IDF，所以能直接用 Windows 的 w64devkit gcc 编译运行，
 * 在烧录前就能验证拖拽/惯性/边缘返回的判定是否符合预期。
 *
 * 运行： powershell -ExecutionPolicy Bypass -File tools\run_host_tests.ps1
 */
#include <stdio.h>
#include <string.h>

#include "ui_gesture.h"
#include "ui_scroll.h"

static int g_fail;
static int g_pass;

#define CHECK(cond)                                                  \
    do {                                                             \
        if (cond) {                                                  \
            g_pass++;                                                \
        } else {                                                     \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);   \
            g_fail++;                                                \
        }                                                            \
    } while (0)

#define CHECK_RANGE(v, lo, hi)                                              \
    do {                                                                    \
        int _v = (v);                                                       \
        if (_v >= (lo) && _v <= (hi)) {                                     \
            g_pass++;                                                       \
        } else {                                                            \
            printf("FAIL %s:%d  %s = %d, want [%d..%d]\n", __FILE__,        \
                   __LINE__, #v, _v, (int)(lo), (int)(hi));                 \
            g_fail++;                                                       \
        }                                                                   \
    } while (0)

/* ---------------- ui_scroll ---------------- */

static void test_scroll_drag_follows_finger(void)
{
    ui_scroll_t s;
    ui_scroll_init(&s, 400);

    ui_scroll_drag_begin(&s, 200);
    ui_scroll_drag_to(&s, 150);      /* 手指上移 50px -> 内容上滚 50px */
    CHECK(s.offset == 50);

    ui_scroll_drag_to(&s, 120);
    CHECK(s.offset == 80);

    ui_scroll_drag_to(&s, 260);      /* 手指下移越过起点 -> 顶部橡皮筋 */
    CHECK_RANGE(s.offset, -30, -1);
}

static void test_scroll_rubber_band(void)
{
    ui_scroll_t s;
    ui_scroll_init(&s, 400);

    ui_scroll_drag_begin(&s, 200);
    ui_scroll_drag_to(&s, 260);      /* 顶部越界 60px */
    CHECK(s.offset < 0);
    CHECK_RANGE(s.offset, -30, -1);  /* 0.33 系数，最多 30px 视觉位移 */

    ui_scroll_drag_begin(&s, 100);   /* 从顶部继续拉，越界量要封顶 */
    ui_scroll_drag_to(&s, 600);
    CHECK_RANGE(s.offset, -30, -1);
}

static void test_scroll_release_snaps_back(void)
{
    ui_scroll_t s;
    ui_scroll_init(&s, 400);
    ui_scroll_drag_begin(&s, 200);
    ui_scroll_drag_to(&s, 260);      /* 越界 */
    ui_scroll_drag_end(&s, 0);

    for (int i = 0; i < 40 && ui_scroll_active(&s); i++) {
        ui_scroll_tick(&s, 20);
    }
    CHECK(s.offset == 0);
    CHECK(!ui_scroll_active(&s));
}

static void test_scroll_fling_travels_and_settles(void)
{
    ui_scroll_t s;
    ui_scroll_init(&s, 600);
    ui_scroll_drag_begin(&s, 200);
    ui_scroll_drag_to(&s, 120);      /* offset 80 */
    ui_scroll_drag_end(&s, 900);     /* 手指向上甩 -> 继续上滚 */

    int before = s.offset;
    for (int i = 0; i < 120 && ui_scroll_active(&s); i++) {
        ui_scroll_tick(&s, 20);
    }
    CHECK(s.offset > before + 40);   /* 惯性至少再走 40px */
    CHECK(s.offset <= s.max);
    CHECK(s.vel == 0);
    CHECK(!ui_scroll_active(&s));
}

static void test_scroll_fling_stops_at_bottom(void)
{
    ui_scroll_t s;
    ui_scroll_init(&s, 100);
    s.offset = 90;
    ui_scroll_drag_end(&s, 5000);    /* 超速上甩 */

    for (int i = 0; i < 120 && ui_scroll_active(&s); i++) {
        ui_scroll_tick(&s, 20);
    }
    CHECK(s.offset == 100);
    CHECK(!ui_scroll_active(&s));
}

static void test_scroll_set_max_clamps(void)
{
    ui_scroll_t s;
    ui_scroll_init(&s, 400);
    s.offset = 300;
    ui_scroll_set_max(&s, 120);
    CHECK(s.max == 120);
    CHECK(s.offset <= 120);

    ui_scroll_set_max(&s, 0);
    CHECK(s.offset == 0);
}

static void test_scroll_drag_after_fling_stops_momentum(void)
{
    ui_scroll_t s;
    ui_scroll_init(&s, 600);
    s.offset = 100;
    ui_scroll_drag_end(&s, 1200);

    ui_scroll_tick(&s, 20);
    CHECK(s.vel != 0);

    ui_scroll_drag_begin(&s, 150);   /* 再次按下应立刻接管 */
    CHECK(s.vel == 0);
    CHECK(s.dragging);
}

/* ---------------- ui_gesture ---------------- */

static void test_gesture_tap(void)
{
    ui_gesture_t g;
    ui_gesture_init(&g);

    CHECK(ui_gesture_update(&g, true, 100, 100, 0) == UI_GEV_DOWN);
    CHECK(ui_gesture_update(&g, false, 100, 100, 180000) == UI_GEV_UP);
    CHECK(g.tap);
    CHECK(!g.long_press);
    CHECK_RANGE(g.duration_ms, 170, 190);
}

static void test_gesture_small_jitter_is_tap(void)
{
    ui_gesture_t g;
    ui_gesture_init(&g);
    ui_gesture_update(&g, true, 100, 100, 0);
    CHECK(ui_gesture_update(&g, true, 104, 103, 40000) == UI_GEV_NONE);
    CHECK(ui_gesture_update(&g, true, 98, 96, 80000) == UI_GEV_NONE);
    ui_gesture_update(&g, false, 98, 96, 120000);
    CHECK(g.tap);
}

static void test_gesture_vertical_drag(void)
{
    ui_gesture_t g;
    ui_gesture_init(&g);
    ui_gesture_update(&g, true, 100, 150, 0);
    CHECK(ui_gesture_update(&g, true, 101, 136, 20000) == UI_GEV_DRAG_V);
    CHECK(g.state == UI_GES_DRAG_V);
    CHECK(g.vy < 0);                 /* 手指向上 -> 负速度 */

    ui_gesture_update(&g, true, 102, 120, 40000);
    CHECK(ui_gesture_update(&g, false, 102, 120, 60000) == UI_GEV_UP);
    CHECK(!g.tap);
    CHECK(g.vy < 0);
}

static void test_gesture_horizontal_drag_is_back_candidate(void)
{
    ui_gesture_t g;
    ui_gesture_init(&g);
    ui_gesture_update(&g, true, 8, 120, 0);   /* 从左边缘起手 */
    CHECK(ui_gesture_update(&g, true, 30, 122, 20000) == UI_GEV_DRAG_H);
    CHECK(g.vx > 0);                          /* 向右滑 -> 正速度 */
    CHECK(ui_gesture_update(&g, false, 30, 122, 40000) == UI_GEV_UP);
    CHECK(!g.tap);
}

static void test_gesture_long_press_is_not_tap(void)
{
    ui_gesture_t g;
    ui_gesture_init(&g);
    ui_gesture_update(&g, true, 60, 60, 0);
    ui_gesture_update(&g, false, 60, 60, 900000);
    CHECK(!g.tap);
    CHECK(g.long_press);
}

static void test_gesture_velocity_estimate(void)
{
    ui_gesture_t g;
    ui_gesture_init(&g);
    ui_gesture_update(&g, true, 120, 200, 0);
    for (int i = 1; i <= 6; i++) {
        ui_gesture_update(&g, true, 120, 200 - i * 6, i * 20000);  /* 300px/s */
    }
    CHECK_RANGE(g.vy, -420, -180);
    CHECK(g.state == UI_GES_DRAG_V);
}

static void test_gesture_axis_locks(void)
{
    ui_gesture_t g;
    ui_gesture_init(&g);
    ui_gesture_update(&g, true, 120, 120, 0);
    CHECK(ui_gesture_update(&g, true, 118, 100, 20000) == UI_GEV_DRAG_V);
    /* 之后横向移动再多也不能改判为横向（避免滚动中误触发返回） */
    CHECK(ui_gesture_update(&g, true, 180, 99, 40000) == UI_GEV_DRAG_V);
    CHECK(g.state == UI_GES_DRAG_V);
}

int main(void)
{
    printf("== host tests: ui_scroll / ui_gesture ==\n");

    test_scroll_drag_follows_finger();
    test_scroll_rubber_band();
    test_scroll_release_snaps_back();
    test_scroll_fling_travels_and_settles();
    test_scroll_fling_stops_at_bottom();
    test_scroll_set_max_clamps();
    test_scroll_drag_after_fling_stops_momentum();

    test_gesture_tap();
    test_gesture_small_jitter_is_tap();
    test_gesture_vertical_drag();
    test_gesture_horizontal_drag_is_back_candidate();
    test_gesture_long_press_is_not_tap();
    test_gesture_velocity_estimate();
    test_gesture_axis_locks();

    printf("== %d passed, %d failed ==\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}