/**
 * @file gfx_canvas.c
 * @brief 条带绘图原语实现：矩形、点阵文本、全局裁剪。无 ESP-IDF 依赖。
 */
#include "gfx_canvas.h"

#include <stddef.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* 全局裁剪框（单任务串行；见 gfx_canvas.h）                            */
/* ------------------------------------------------------------------ */
static int s_clip_x0 = 0;
static int s_clip_y0 = 0;
static int s_clip_x1 = GFX_SCREEN_W;
static int s_clip_y1 = GFX_SCREEN_H;

void gfx_clip_set(int x0, int y0, int x1, int y1)
{
    s_clip_x0 = x0;
    s_clip_y0 = y0;
    s_clip_x1 = x1;
    s_clip_y1 = y1;
}

void gfx_clip_reset(void)
{
    s_clip_x0 = 0;
    s_clip_y0 = 0;
    s_clip_x1 = GFX_SCREEN_W;
    s_clip_y1 = GFX_SCREEN_H;
}

uint16_t gfx_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((uint16_t)(r & 0xF8) << 8) |
                      ((uint16_t)(g & 0xFC) << 3) |
                      ((uint16_t)b >> 3));
}

void gfx_band_fill(const gfx_band_t *b, uint16_t color)
{
    if (b == NULL || b->pixels == NULL || b->rows <= 0) {
        return;
    }
    int x0 = s_clip_x0 < 0 ? 0 : (s_clip_x0 > GFX_SCREEN_W ? GFX_SCREEN_W : s_clip_x0);
    int x1 = s_clip_x1 < 0 ? 0 : (s_clip_x1 > GFX_SCREEN_W ? GFX_SCREEN_W : s_clip_x1);
    int y0 = b->y0 < s_clip_y0 ? s_clip_y0 : b->y0;
    int y1 = (b->y0 + b->rows) > s_clip_y1 ? s_clip_y1 : (b->y0 + b->rows);
    if (y0 >= y1 || x0 >= x1) {
        return;
    }
    for (int row = y0; row < y1; row++) {
        uint16_t *line = b->pixels + (size_t)(row - b->y0) * GFX_SCREEN_W + x0;
        for (int i = x0; i < x1; i++) {
            *line++ = color;
        }
    }
}

void gfx_band_rect(const gfx_band_t *b, int x, int y, int w, int h, uint16_t color)
{
    if (b == NULL || b->pixels == NULL || w <= 0 || h <= 0) {
        return;
    }

    /* 裁剪框 */
    if (x < s_clip_x0) {
        w -= s_clip_x0 - x;
        x = s_clip_x0;
    }
    if (y < s_clip_y0) {
        h -= s_clip_y0 - y;
        y = s_clip_y0;
    }
    if (x + w > s_clip_x1) {
        w = s_clip_x1 - x;
    }
    if (y + h > s_clip_y1) {
        h = s_clip_y1 - y;
    }

    /* 裁到屏幕 */
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x >= GFX_SCREEN_W || y >= GFX_SCREEN_H || w <= 0 || h <= 0) {
        return;
    }
    if (x + w > GFX_SCREEN_W) {
        w = GFX_SCREEN_W - x;
    }
    if (y + h > GFX_SCREEN_H) {
        h = GFX_SCREEN_H - y;
    }

    /* 裁到本 band */
    int band_top = b->y0;
    int band_bottom = b->y0 + b->rows;
    int y_from = y < band_top ? band_top : y;
    int y_to = (y + h) > band_bottom ? band_bottom : (y + h);
    if (y_from >= y_to || w <= 0) {
        return;
    }

    for (int row = y_from; row < y_to; row++) {
        uint16_t *line = b->pixels + (size_t)(row - band_top) * GFX_SCREEN_W + x;
        for (int i = 0; i < w; i++) {
            line[i] = color;
        }
    }
}

/* ------------------------------------------------------------------ */
/* 文本：Spleen 点阵，等宽，无缩放                                       */
/* ------------------------------------------------------------------ */
static const gfx_font_info_t *font_info(gfx_font_t font)
{
    if (font < 0 || font >= GFX_FONT_COUNT) {
        font = GFX_FONT_8X16;
    }
    return &gfx_fonts[font];
}

/* 逐行按「连续亮点」合并成矩形，比逐像素快，视觉完全一致 */
static void draw_text_run(const gfx_band_t *b, int x, int y, const char *s,
                          uint16_t fg, gfx_font_t font)
{
    const gfx_font_info_t *fi = font_info(font);
    const int w = fi->w;
    const int h = fi->h;
    int cx = x;

    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; p++) {
        int ch = *p;
        if (ch < GFX_FIRST_CHAR || ch > GFX_LAST_CHAR) {
            ch = '?';
        }
        const uint8_t *glyph = fi->bitmap +
                               (size_t)(ch - GFX_FIRST_CHAR) * h * fi->row_bytes;

        /* 整个字形在本条带之外：只推进游标 */
        if (y + h <= b->y0 || y >= b->y0 + b->rows) {
            cx += w;
            continue;
        }
        for (int row = 0; row < h; row++) {
            const uint8_t *rowp = glyph + (size_t)row * fi->row_bytes;
            int col = 0;
            while (col < w) {
                if ((rowp[col >> 3] & (uint8_t)(0x80 >> (col & 7))) == 0) {
                    col++;
                    continue;
                }
                int start = col;
                while (col < w && (rowp[col >> 3] & (uint8_t)(0x80 >> (col & 7))) != 0) {
                    col++;
                }
                gfx_band_rect(b, cx + start, y + row, col - start, 1, fg);
            }
        }
        cx += w;
    }
}

void gfx_band_text(const gfx_band_t *b, int x, int y, const char *s,
                   uint16_t fg, uint16_t bg, gfx_font_t font)
{
    if (b == NULL || b->pixels == NULL || s == NULL || *s == '\0') {
        return;
    }
    const gfx_font_info_t *fi = font_info(font);

    /* 背景一次铺满整行字符格 */
    if (bg != fg) {
        gfx_band_rect(b, x, y, (int)strlen(s) * fi->w, fi->h, bg);
    }
    draw_text_run(b, x, y, s, fg, font);
}

void gfx_band_text_trans(const gfx_band_t *b, int x, int y, const char *s,
                         uint16_t fg, gfx_font_t font)
{
    if (b == NULL || b->pixels == NULL || s == NULL || *s == '\0') {
        return;
    }
    draw_text_run(b, x, y, s, fg, font);
}

int gfx_text_width(const char *s, gfx_font_t font)
{
    if (s == NULL || *s == '\0') {
        return 0;
    }
    return (int)strlen(s) * font_info(font)->w;
}

int gfx_text_height(gfx_font_t font)
{
    return font_info(font)->h;
}