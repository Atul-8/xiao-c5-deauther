/**
 * @file gfx_fonts.h
 * @brief 点阵字库表（Spleen，BSD-2-Clause）。由 tools/gen_font_spleen.py 生成。
 */
#ifndef GFX_FONTS_H
#define GFX_FONTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 可用字号（原生点阵，不做缩放）。 */
typedef enum {
    GFX_FONT_6X12 = 0,   /**< 次要信息：信道/信号/提示 */
    GFX_FONT_8X16 = 1,   /**< 正文：列表项、设置项、按钮文字 */
    GFX_FONT_12X24 = 2,  /**< 页面标题、主页状态 */
    GFX_FONT_16X32 = 3,  /**< 主按钮/主数字 */
    GFX_FONT_COUNT
} gfx_font_t;

/** 字库字符范围（ASCII 可打印区）。 */
#define GFX_FIRST_CHAR 0x20
#define GFX_LAST_CHAR 0x7E

typedef struct {
    uint8_t w;        /**< 字符宽（像素，等宽）。 */
    uint8_t h;        /**< 字符高（像素）。 */
    uint8_t row_bytes;/**< 每行占字节数。 */
    const uint8_t *bitmap; /**< 95 个字形，按行优先、高位对齐。 */
} gfx_font_info_t;

extern const gfx_font_info_t gfx_fonts[GFX_FONT_COUNT];

#ifdef __cplusplus
}
#endif

#endif /* GFX_FONTS_H */
