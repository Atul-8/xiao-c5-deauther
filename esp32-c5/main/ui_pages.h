/**
 * @file ui_pages.h
 * @brief 4 个平级页面绘制与命中测试（攻击 / AP 列表 / 设置 / 控制通道）。
 *
 * 目标选择只有 AP LIST（勾选 AP，`sel`+`start`）；CHANNEL 页与频段/信道
 * 过滤已移除（2026-11-29）。ATTACK 页的目标胶囊只显示已选 AP 数。
 *
 * 只依赖 gfx_canvas / ui_theme / ui_model，可在主机渲染 PNG 做视觉回归。
 * 版式按圆形安全区：内容矩形 x=32..208、y=52..202。
 */
#ifndef UI_PAGES_H
#define UI_PAGES_H

#include <stdint.h>

#include "gfx_canvas.h"
#include "ui_model.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_PAGE_ATTACK   0   /**< 攻击控制台（空闲大字 ESP-C5） */
#define UI_PAGE_AP       1   /**< 按 AP：扫描 + 勾选列表 */
#define UI_PAGE_SETTINGS 2   /**< MODE / DURATION / WIFI / CLEAR SEL */
#define UI_PAGE_CONTROL  3   /**< 控制通道页：四通道 + 底部 MAC */
#define UI_PAGE_COUNT    4

typedef struct {
    const gfx_band_t *b;
    int ox;
} ui_canvas_t;

typedef enum {
    UI_HIT_NONE = 0,
    UI_HIT_START_STOP,   /**< 攻击页大按钮 */
    UI_HIT_TARGET_CHIP,  /**< 攻击页目标摘要（跳到对应目标页） */
    UI_HIT_SCAN,         /**< AP 页 SCAN */
    UI_HIT_AP,           /**< AP 行勾选框，index = AP 下标 */
    UI_HIT_AP_BODY,      /**< AP 行主体（只提示，不改状态） */
    UI_HIT_SET_ROW,      /**< 设置页瓦片 0=DURATION 1=WIFI 2=AUTO 3=CLEAR */
    UI_HIT_EDIT_KEY,     /**< 时长小键盘 0..9=数字 10=DEL 11=OK */
    UI_HIT_EDIT_ESC,     /**< 时长编辑器 ESC */
    UI_HIT_CFG_ROW,      /**< 控制通道瓦片 0=SERIAL 1=BLE 2=AP 3=SCREEN */
} ui_hit_kind_t;

typedef struct {
    int kind;
    int index;
} ui_hit_t;

void ui_page_draw(int page, const ui_canvas_t *c, const ui_model_t *m,
                  int scroll, int focus, int pressed, uint32_t now_ms);

void ui_page_dots(const ui_canvas_t *c, int active);

/** @brief 时长编辑器（模态，覆盖整屏，不随页面滑动）。 */
void ui_page_draw_editor(const ui_canvas_t *c, const ui_model_t *m);
ui_hit_t ui_page_hit_editor(int x, int y);

/** @brief 全局 chrome：顶部刻度弧（固定，不随页面滑动）；ATTACK 进度也在这里。 */
void ui_page_chrome(const ui_canvas_t *c, const ui_model_t *m, int page, uint32_t now_ms);

ui_hit_t ui_page_hit(int page, const ui_model_t *m, int scroll, int x, int y);

int ui_page_view_h(int page, const ui_model_t *m);
int ui_page_content_h(int page, const ui_model_t *m);
int ui_page_max_scroll(int page, const ui_model_t *m);
bool ui_page_scrollable(int page, const ui_model_t *m);


#ifdef __cplusplus
}
#endif

#endif /* UI_PAGES_H */