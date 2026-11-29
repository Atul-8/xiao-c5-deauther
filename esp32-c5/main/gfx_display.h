/**
 * @file gfx_display.h
 * @brief GC9A01 240x240 RGB565 圆屏驱动（ESP32-C5 + Seeed Round Display for XIAO）。
 *
 * 只负责传输与面板控制；所有像素绘制原语在 gfx_canvas.h（平台无关，主机可测）。
 *
 * 传输层：SPI2_HOST + esp_lcd panel_io。整屏不分配 framebuffer，而是按「条带
 * (band)」渲染：一次渲染 40 行 × 240 列（19,200 B），驱动把一条内部 DMA 缓冲
 * 交给回调直接填像素，填完立即推给屏幕。
 *
 * 用法（单任务、串行；UI 侧不要多任务并发调用）：
 *
 *     static void paint(void *ctx, const gfx_band_t *b) {
 *         gfx_band_fill(b, GFX_COLOR_BLACK);
 *         gfx_band_rect(b, 40, 60, 160, 40, gfx_rgb(0, 80, 200));
 *         gfx_band_text(b, 30, 100, "hello", GFX_COLOR_WHITE, GFX_COLOR_BLACK, 2);
 *     }
 *     if (gfx_display_ready()) gfx_display_render(paint, NULL);
 *
 * 坐标约定：band 回调里所有绘图 API 都用**全局屏幕坐标**（0..239），驱动内部按
 * band.y0/rows 裁切。同一帧渲染会依次回调 6 个 band（y0 = 0,40,...,200），UI
 * 每次传入同样的坐标即可，跨 band 的文字/矩形自动分段，不会画错行。
 *
 * 像素格式：uint16_t RGB565（gfx_rgb() 生成），主机小端存放；驱动在提交 DMA 前
 * 统一做一次字节交换（面板要求高字节先出），UI 不需要关心字节序。
 */
#ifndef GFX_DISPLAY_H
#define GFX_DISPLAY_H

#include <stdbool.h>

#include "esp_err.h"
#include "gfx_canvas.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 条带渲染回调。
 * @param ctx  调用 gfx_display_render() 时传入的上下文。
 * @param band 待填充的条带；绘图时用全局屏幕坐标。
 */
typedef void (*gfx_render_fn)(void *ctx, const gfx_band_t *band);

/**
 * @brief 初始化 SPI2 + esp_lcd panel_io + GC9A01，并点亮背光。
 *
 * 幂等：已就绪时直接返回 ESP_OK。失败时打 ESP_LOGE 并释放已申请资源（不会
 * abort、不会重启），之后 gfx_display_ready() 返回 false，可以重试。
 */
esp_err_t gfx_display_init(void);

/** @brief 屏幕是否已成功初始化（可以安全调用 gfx_display_render）。 */
bool gfx_display_ready(void);

/**
 * @brief 渲染一整帧：对每个条带调用 fn，然后同步刷到屏幕。
 *
 * fn 必须是纯 CPU 绘制（写 band->pixels）；本函数在 fn 返回后等上一条 DMA
 * 完成再提交当前条带，返回时最后一小段 DMA 也已收口（阻塞式，简单可靠）。
 * 未就绪或 fn 为 NULL 时是空操作，不崩溃。
 */
void gfx_display_render(gfx_render_fn fn, void *ctx);

/** @brief 背光开关（GPIO11，高电平点亮）。 */
void gfx_display_backlight(bool on);
bool gfx_display_backlight_state(void);

/* 面板睡眠：发 DISPOFF+SLPIN 并关背光；唤醒发 SLPOUT+DISPON 并开背光。 */
void gfx_display_sleep(bool on);

#ifdef __cplusplus
}
#endif

#endif /* GFX_DISPLAY_H */