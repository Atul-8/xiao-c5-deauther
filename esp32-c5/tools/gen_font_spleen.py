#!/usr/bin/env python3
"""把 Spleen BDF 字库转成固件用的 C 位图表（只保留 ASCII 32..126）。

为什么用 Spleen：BSD-2-Clause 许可、原生点阵（6x12 / 8x16 / 12x24 / 16x32），
不需要把 5x7 拉伸放大，字形边缘干净，风格接近老 IBM 终端/VGA 字体。

用法（先下载 BDF，见下）：
    python esp32-c5/tools/gen_font_spleen.py --bdf-dir <dir>
输出：
    esp32-c5/main/gfx_fonts.c
    esp32-c5/main/gfx_fonts.h

BDF 下载（fcambus/spleen，BSD-2-Clause）：
    https://raw.githubusercontent.com/fcambus/spleen/master/spleen-6x12.bdf
    https://raw.githubusercontent.com/fcambus/spleen/master/spleen-8x16.bdf
    https://raw.githubusercontent.com/fcambus/spleen/master/spleen-12x24.bdf
    https://raw.githubusercontent.com/fcambus/spleen/master/spleen-16x32.bdf
"""
from __future__ import annotations

import argparse
import os
import sys

FONTS = [
    ("6x12", "GFX_FONT_6X12", 6, 12),
    ("8x16", "GFX_FONT_8X16", 8, 16),
    ("12x24", "GFX_FONT_12X24", 12, 24),
    ("16x32", "GFX_FONT_16X32", 16, 32),
]

FIRST = 0x20
LAST = 0x7E


def parse_bdf(path: str) -> dict[int, list[int]]:
    """Return {codepoint: [row masks...]} with rows MSB-aligned to whole bytes."""
    glyphs: dict[int, list[int]] = {}
    enc = None
    rows: list[str] = []
    in_bitmap = False
    with open(path, "r", encoding="latin-1") as f:
        for raw in f:
            line = raw.strip()
            if line.startswith("ENCODING "):
                enc = int(line.split()[1])
                rows = []
            elif line == "BITMAP":
                in_bitmap = True
                rows = []
            elif line == "ENDCHAR":
                if enc is not None:
                    glyphs[enc] = [int(r, 16) for r in rows]
                enc = None
                in_bitmap = False
            elif in_bitmap:
                rows.append(line)
    return glyphs


def font_rows(glyphs: dict[int, list[int]], w: int, h: int, name: str) -> list[int]:
    row_bytes = (w + 7) // 8
    out: list[int] = []
    for cp in range(FIRST, LAST + 1):
        rows = glyphs.get(cp)
        if rows is None:
            # 缺字用空格
            rows = [0] * h
        if len(rows) != h:
            raise SystemExit(f"{name}: U+{cp:04X} has {len(rows)} rows, expected {h}")
        for r in rows:
            digits = row_bytes * 2
            text = format(r, "X")
            if len(text) > digits:
                raise SystemExit(f"{name}: U+{cp:04X} row too wide ({len(text)} digits)")
            out.append(int(text.rjust(digits, "0"), 16))
    return out


def emit_c(path: str, tables: list[tuple[str, str, int, int, list[int]]]) -> None:
    lines = []
    lines.append("/*")
    lines.append(" * @file gfx_fonts.c")
    lines.append(" * @brief ASCII 32..126 点阵字库（Spleen，BSD-2-Clause）。")
    lines.append(" *")
    lines.append(" * 由 esp32-c5/tools/gen_font_spleen.py 从 Spleen BDF 生成，勿手改。")
    lines.append(" * 每个字形按行存放、每行高位对齐到整字节；字宽 6/8/12/16，行高 12/16/24/32。")
    lines.append(" */")
    lines.append('#include "gfx_fonts.h"')
    lines.append("")
    for name, enum, w, h, data in tables:
        rb = (w + 7) // 8
        # 每行值按 row_bytes 拆成字节（高位在前），否则 >8bit 的字宽会被截断
        flat: list[int] = []
        for v in data:
            for k in range(rb):
                flat.append((v >> (8 * (rb - 1 - k))) & 0xFF)
        lines.append(f"/* {name}: {w}x{h}, {len(flat)} bytes */")
        lines.append(f"static const uint8_t s_font_{name.replace('x', '_')}[{len(flat)}] = {{")
        per = 16
        for i in range(0, len(flat), per):
            chunk = ", ".join("0x%02X" % b for b in flat[i:i + per])
            lines.append("    " + chunk + ",")
        lines.append("};")
        lines.append("")
    lines.append("const gfx_font_info_t gfx_fonts[GFX_FONT_COUNT] = {")
    for name, enum, w, h, data in tables:
        rb = (w + 7) // 8
        lines.append(
            f"    [{enum}] = {{.w = {w}, .h = {h}, .row_bytes = {rb}, "
            f".bitmap = s_font_{name.replace('x', '_')}}},")
    lines.append("};")
    lines.append("")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))


HEADER = """/**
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
"""


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--bdf-dir", required=True, help="directory containing spleen-<WxH>.bdf")
    ap.add_argument("--out-dir", default=os.path.join(os.path.dirname(__file__), "..", "main"))
    args = ap.parse_args()

    tables = []
    for name, enum, w, h in FONTS:
        path = os.path.join(args.bdf_dir, f"spleen-{name}.bdf")
        if not os.path.exists(path):
            raise SystemExit(f"missing {path}")
        glyphs = parse_bdf(path)
        data = font_rows(glyphs, w, h, name)
        tables.append((name, enum, w, h, data))
        print(f"{name}: {len(data)} bytes")

    out_c = os.path.abspath(os.path.join(args.out_dir, "gfx_fonts.c"))
    out_h = os.path.abspath(os.path.join(args.out_dir, "gfx_fonts.h"))
    emit_c(out_c, tables)
    with open(out_h, "w", encoding="utf-8", newline="\n") as f:
        f.write(HEADER)
    print("wrote", out_c)
    print("wrote", out_h)
    return 0


if __name__ == "__main__":
    sys.exit(main())