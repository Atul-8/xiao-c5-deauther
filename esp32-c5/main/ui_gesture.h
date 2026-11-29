/**
 * @file ui_gesture.h
 * @brief 触摸手势识别（点击 / 纵向拖拽 / 横向拖拽 / 长按）纯逻辑。
 *
 * 输入是「采样」：调用方每 20~30ms 把触摸驱动的 down/x/y 和时间戳喂进来，
 * 输出是事件。识别规则：
 *   - 按下后位移 < 10px 且 600ms 内抬起 -> 点击（tap=true）；
 *   - 位移 >= 10px 锁定轴向（先超过阈值的轴生效，之后不再改判，避免滚动中
 *     误触发返回）；
 *   - 按住 >= 800ms 且没产点击 -> long_press=true；
 *   - 速度用相邻采样差分做 1/3 平滑，供惯性滚动和「快甩返回」判定。
 *
 * 本模块不判断权限（例如"左边缘能不能返回"），由调用方按页面栈决定。
 */
#ifndef UI_GESTURE_H
#define UI_GESTURE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 锁定拖拽轴的位移阈值（px）。 */
#define UI_GESTURE_SLOP_PX 8
/** 点击最长按压时间（ms）。 */
#define UI_GESTURE_TAP_MAX_MS 600
/** 长按判定时间（ms）。 */
#define UI_GESTURE_LONG_MS 800

typedef enum {
    UI_GES_IDLE = 0,
    UI_GES_DOWN,     /**< 已按下，位移未超阈值。 */
    UI_GES_DRAG_V,   /**< 纵向拖拽（滚动）。 */
    UI_GES_DRAG_H,   /**< 横向拖拽（翻页/返回）。 */
} ui_ges_state_t;

typedef enum {
    UI_GEV_NONE = 0,
    UI_GEV_DOWN,     /**< 新的一次按下，调用方此时做命中测试。 */
    UI_GEV_DRAG_V,
    UI_GEV_DRAG_H,
    UI_GEV_UP,       /**< 抬起；读 tap/long_press/duration_ms/速度。 */
} ui_gev_t;

typedef struct {
    ui_ges_state_t state;
    int x0, y0;        /**< 按下点。 */
    int x, y;          /**< 最近一次采样点。 */
    int vx, vy;        /**< 平滑速度（px/s，向右/向下为正）。 */
    int64_t t0_us;     /**< 按下时刻。 */
    int64_t t_us;      /**< 上次速度采样时刻。 */
    int duration_ms;   /**< 本次按压时长（UP 时有效）。 */
    bool tap;          /**< UP 时有效：是否判定为点击。 */
    bool long_press;   /**< UP 时有效：是否判定为长按。 */
} ui_gesture_t;

/** @brief 复位状态机。 */
void ui_gesture_init(ui_gesture_t *g);

/**
 * @brief 喂一次采样。
 * @param down 触摸是否按下（已去抖）
 * @param x,y  当前坐标（down=false 时忽略）
 * @param now_us 单调时钟（us）
 * @return 本次产生的事件
 */
ui_gev_t ui_gesture_update(ui_gesture_t *g, bool down, int x, int y, int64_t now_us);

/** @brief 当前是横向还是纵向拖拽（IDLE/DOWN 时返回 IDLE）。 */
ui_ges_state_t ui_gesture_axis(const ui_gesture_t *g);

/** @brief 当前按压已持续多少 ms（用于长按动画等）。 */
int ui_gesture_held_ms(const ui_gesture_t *g, int64_t now_us);

#ifdef __cplusplus
}
#endif

#endif /* UI_GESTURE_H */