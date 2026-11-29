/**
 * @file gfx_canvas.h
 * @brief 平台无关的条带绘图原语（矩形/点阵文本/裁剪）。
 *
 * 本文件不依赖 ESP-IDF，可被主机 gcc 直接编译，用于：
 *   - 固件：gfx_display.c 在其上做 SPI/DMA 提交；
 *   - 主机测试：test/host 里把一帧画到 240x240 缓冲区并导出 PNG 做视觉验证。
 *
 * 坐标约定：所有绘图 API 都用**全局屏幕坐标**（0..239）。驱动把一帧切成若干
 * 条带（band），回调里对每个条带调用一次同样的绘制代码，本模块按 band.y0/rows
 * 裁切，因此跨条带的文字/矩形会被自动分段。
 *
 * 字体：Spleen 原生点阵（6x12 / 8x16 / 12x24 / 16x32，BSD-2-Clause），
 * 不做缩放，字形边缘干净；见 gfx_fonts.h。
 *
 * 裁剪：gfx_clip_set() 设一个全局裁剪框（单任务串行使用），任何绘制都不会越过
 * 它。页面切换动画用它把屏幕切成左右两半，分别画旧页/新页。
 */
#ifndef GFX_CANVAS_H
#define GFX_CANVAS_H

#include <stdbool.h>
#include <stdint.h>

#include "gfx_fonts.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 屏幕宽（像素）。 */
#define GFX_SCREEN_W 240
/** 屏幕高（像素）。 */
#define GFX_SCREEN_H 240
/** 单个渲染条带的行数（240 / 40 = 6 个条带）。 */
#define GFX_BAND_ROWS 40
/** 条带数量。 */
#define GFX_BAND_COUNT (GFX_SCREEN_H / GFX_BAND_ROWS)
/** 单条带像素数。 */
#define GFX_BAND_PIXELS (GFX_SCREEN_W * GFX_BAND_ROWS)
/** 单条带字节数（RGB565）。 */
#define GFX_BAND_BYTES (GFX_BAND_PIXELS * 2)

/** 常用颜色（RGB565）。 */
#define GFX_COLOR_BLACK 0x0000
#define GFX_COLOR_WHITE 0xFFFF
#define GFX_COLOR_RED 0xF800
#define GFX_COLOR_GREEN 0x07E0
#define GFX_COLOR_BLUE 0x001F
#define GFX_COLOR_GREY 0x8410

/**
 * @brief 一个待渲染的水平条带。
 *
 * pixels 指向驱动内部 DMA 缓冲（240 * rows 个 uint16_t），回调里直接写。
 * 缓冲是 ping-pong 复用的，回调必须把整条带填满（通常第一句就是
 * gfx_band_fill()），否则没写到的像素会保留上一帧的残影。
 */
typedef struct {
    int y0;             /**< 条带首行的全局 y 坐标（0, 40, 80, ...）。 */
    int rows;           /**< 条带行数（固定 GFX_BAND_ROWS）。 */
    uint16_t *pixels;   /**< 条带像素缓冲，行优先，每行 GFX_SCREEN_W 个像素。 */
} gfx_band_t;

/** @brief 8-8-8 转 RGB565（不做字节交换）。 */
uint16_t gfx_rgb(uint8_t r, uint8_t g, uint8_t b);

/** @brief 用 color 填满条带（受裁剪框限制）。 */
void gfx_band_fill(const gfx_band_t *b, uint16_t color);

/** @brief 在条带内画实心矩形（全局坐标，自动裁到屏幕/条带/裁剪框）。 */
void gfx_band_rect(const gfx_band_t *b, int x, int y, int w, int h, uint16_t color);

/**
 * @brief 画一行文本（Spleen 点阵，等宽，无缩放）。
 *
 * bg 会先铺满整行字符格；要透明底用 gfx_band_text_trans()。
 * 非 ASCII（>=0x80）和不可打印字符统一画 '?'。
 */
void gfx_band_text(const gfx_band_t *b, int x, int y, const char *s,
                   uint16_t fg, uint16_t bg, gfx_font_t font);

/** @brief 同 gfx_band_text，但不填背景。 */
void gfx_band_text_trans(const gfx_band_t *b, int x, int y, const char *s,
                         uint16_t fg, gfx_font_t font);

/** @brief 文本像素宽度（等宽：字符数 * 字宽）。 */
int gfx_text_width(const char *s, gfx_font_t font);

/** @brief 文本行高（字高）。 */
int gfx_text_height(gfx_font_t font);

/**
 * @brief 设置全局裁剪框（全局坐标，右/下开区间）。
 *
 * 传 x1<=x0 或 y1<=y0 表示不画任何东西（比"不裁剪"更安全，避免误画）。
 */
void gfx_clip_set(int x0, int y0, int x1, int y1);

/** @brief 取消裁剪（恢复整屏）。 */
void gfx_clip_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* GFX_CANVAS_H */