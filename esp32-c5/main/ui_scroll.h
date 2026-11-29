/**
 * @file ui_scroll.h
 * @brief 列表滚动/惯性/回弹的纯逻辑（不依赖 ESP-IDF，可在主机单测）。
 *
 * 位置用「内容偏移」表示：offset=0 表示列表顶部对齐视口顶部；offset 增大表示
 * 内容向上滚（看后面的条目）。手指拖动时 offset 跟手；越过两端不做硬钳位，
 * 而是按 1/3 系数做橡皮筋位移（越界原始量最多 90px，视觉最多 30px），松手后
 * 自动回弹。松手速度经衰减后产生惯性滚动，撞到边界立即停下。
 */
#ifndef UI_SCROLL_H
#define UI_SCROLL_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int offset;      /**< 当前内容偏移（px，拖动中允许越界）。 */
    int max;         /**< 最大偏移 = 内容高度 - 视口高度（<0 按 0 处理）。 */
    int vel;         /**< 惯性速度（px/s，正=内容继续上滚）。 */
    bool dragging;   /**< 是否正在被手指拖动。 */
    int drag_y;      /**< 本次按下的屏幕 y。 */
    int drag_off;    /**< 本次按下时的基准 offset。 */
} ui_scroll_t;

/** @brief 初始化（offset=0）。 */
void ui_scroll_init(ui_scroll_t *s, int max);

/** @brief 更新最大偏移（内容变化时调用）；当前偏移会被钳到新范围。 */
void ui_scroll_set_max(ui_scroll_t *s, int max);

/** @brief 按下：锁定基准，接管并停止惯性。 */
void ui_scroll_drag_begin(ui_scroll_t *s, int y);

/** @brief 拖动到某个屏幕 y（每帧/每次采样调用）。 */
void ui_scroll_drag_to(ui_scroll_t *s, int y);

/** @brief 松手：vel 为手指速度（px/s，向上为负 -> 内容继续上滚取反后传入视口）。 */
void ui_scroll_drag_end(ui_scroll_t *s, int vel);

/** @brief 推进一帧：惯性衰减 + 越界回弹。dt_ms 一般为 20~40ms。 */
void ui_scroll_tick(ui_scroll_t *s, int dt_ms);

/** @brief 是否还在运动（拖动中 / 有速度 / 越界待回弹）。 */
bool ui_scroll_active(const ui_scroll_t *s);

/** @brief 立即停止（切页、清空列表时用）。 */
void ui_scroll_stop(ui_scroll_t *s);

#ifdef __cplusplus
}
#endif

#endif /* UI_SCROLL_H */