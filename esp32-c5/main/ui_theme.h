/**
 * @file ui_theme.h
 * @brief 圆屏 UI 的调色板 / 字体 / 版式常量（4px 栅格 + 弦长安全区）。
 *
 * 版式骨架（5 页共用，来自 docs/design/round-ui-grid.md）：
 *   B1 标题 24..48 · 眉线 y=50（96×1）· B3 值带 52..76 · B4 主体 80..200 · 页码弧 y≈202..216
 *   水平轴：L0 32 · L1 40 · LV 116 · C 120 · RK 132 · R1 200 · R0 208
 *   安全线：文字/控件角点 R114，纯装饰 R118；满宽 176 只到 y=192，底行 >192 收成 160。
 *
 * 配色（docs/design/round-ui-terminal.md）：亮度阶梯 LINE < DIM < TEXT < PRIMARY；
 * 青=位置/进行中，绿=已选，琥珀=等待，红=发射/能力缺失。
 */
#ifndef UI_THEME_H
#define UI_THEME_H

#include "gfx_canvas.h"

/* ---------------- 调色板 ---------------- */
#define UI_C_BG        gfx_rgb(2, 6, 8)
#define UI_C_BG_LIFT   gfx_rgb(6, 16, 13)
#define UI_C_PANEL     gfx_rgb(7, 22, 17)
#define UI_C_PANEL_HI  gfx_rgb(10, 40, 29)
#define UI_C_LINE      gfx_rgb(26, 78, 58)    /* L*29, 1px 结构线可见 */
#define UI_C_PRIMARY   gfx_rgb(64, 255, 168)  /* L*90，全屏最亮 */
#define UI_C_ACCENT    gfx_rgb(40, 214, 240)
#define UI_C_TEXT      gfx_rgb(146, 208, 172) /* L*79，低于 PRIMARY */
#define UI_C_DIM       gfx_rgb(116, 170, 146) /* L*65 */
#define UI_C_WARN      gfx_rgb(255, 196, 72)
#define UI_C_DANGER    gfx_rgb(255, 74, 104)
#define UI_C_ON_DARK   gfx_rgb(2, 12, 8)

/* ---------------- 字体 ---------------- */
#define UI_F_META  GFX_FONT_6X12
#define UI_F_BODY  GFX_FONT_8X16
#define UI_F_TITLE GFX_FONT_12X24
#define UI_F_BIG   GFX_FONT_16X32

/* ---------------- 版式骨架 ---------------- */
#define UI_SAFE_R          118
#define UI_SAFE_DESIGN_R   114
#define UI_TITLE_Y         24
#define UI_TITLE_H         24
#define UI_RULE_Y          50
#define UI_RULE_X          72
#define UI_RULE_W          96
#define UI_VALUE_Y         52
#define UI_VALUE_H         24
#define UI_BODY_Y          80
#define UI_BODY_H          120
#define UI_BODY_BOTTOM     200
#define UI_FULL_W          176   /* x=32..208 */
#define UI_INNER_W         160   /* x=40..200 */

#define UI_AXIS_L0 32
#define UI_AXIS_L1 40
#define UI_AXIS_LV 116
#define UI_AXIS_C  120
#define UI_AXIS_RK 132
#define UI_AXIS_R1 200
#define UI_AXIS_R0 208

/* 滚动条：96×2，固定 y=196 */
#define UI_SB_X 72
#define UI_SB_W 96
#define UI_SB_Y 196
#define UI_SB_H 2

/* ---------------- ATTACK 页 ---------------- */
#define UI_AK_TITLE_Y      24
#define UI_AK_STATE_Y      52
#define UI_AK_TARGET_X     64
#define UI_AK_TARGET_Y     80
#define UI_AK_TARGET_W     112
#define UI_AK_TARGET_H     24
#define UI_AK_BTN_X        32
#define UI_AK_BTN_Y        112
#define UI_AK_BTN_W        176
#define UI_AK_BTN_H        48
#define UI_AK_STAT1_Y      164
#define UI_AK_STAT2_Y      184
#define UI_AK_CURSOR_W     6
#define UI_AK_CURSOR_H     18
#define UI_AK_CURSOR_GAP   8

/* ---------------- AP LIST 页 ---------------- */
#define UI_AP_TITLE_Y      24
#define UI_AP_SUB_X        32
#define UI_AP_SUB_Y        56
#define UI_AP_SCAN_X       136
#define UI_AP_SCAN_Y       52
#define UI_AP_SCAN_W       72
#define UI_AP_SCAN_H       24
#define UI_AP_LIST_TOP     80
#define UI_AP_ROW_H        36
#define UI_AP_ROW_X        32
#define UI_AP_ROW_W        176
#define UI_AP_VIEW_BOTTOM  188
#define UI_AP_BOX_X        164
#define UI_AP_BOX_W        36
#define UI_AP_BOX_H        36
#define UI_AP_BOX_Y_OFF    0

/* ---------------- CHANNEL 页（3 级：根 → 5G 子带 → 信道网格） ---------------- */
#define UI_CH_TITLE_Y      24
/* level 0：4 个大按钮（ALL / 2.4G / 5G-UNII / 5G-ALL），34px 高，12×24 标签 */
#define UI_CH_ROOT_Y       52
#define UI_CH_ROOT_H       34
#define UI_CH_ROOT_GAP     3
#define UI_CH_ROOT_ROWS    4
/* level 1/2：整宽 BACK 条 176×32 + 大行/大格 */
#define UI_CH_BACK_X       32
#define UI_CH_BACK_Y       52
#define UI_CH_BACK_W       176
#define UI_CH_BACK_H       32
#define UI_CH_SUB_X0       32
#define UI_CH_SUB_Y        88
#define UI_CH_SUB_W        84
#define UI_CH_SUB_H        48
#define UI_CH_SUB_GAP      8
#define UI_CH_SUB_ROWS     4
/* level 2：4 列 × 44px 单元格，12×24 数字 */
#define UI_CH_GRID_X       32
#define UI_CH_GRID_Y       88
#define UI_CH_CELL_W       44
#define UI_CH_CELL_H       34
#define UI_CH_COLS         4
#define UI_CH_GRID_BOTTOM  190

/* ---------------- SETTINGS 页（2×2 大瓦片） ---------------- */
#define UI_SET_TITLE_Y     24
#define UI_SET_X0          32
#define UI_SET_Y0          56
#define UI_SET_TILE_W      84
#define UI_SET_TILE_H      64
#define UI_SET_GAP         8
#define UI_SET_ROWS        4

/* ---------------- INFO 页 ---------------- */
#define UI_INFO_TITLE_Y    24
#define UI_INFO_HINT_Y0    80
#define UI_INFO_HINT_H     12
#define UI_INFO_HINT_N     4
#define UI_INFO_RULE_Y     132
#define UI_INFO_DATA_Y     136
#define UI_INFO_DATA_H     16

/* ---------------- 顶部刻度弧（r=115，θ 240..300） ---------------- */
#define UI_TICK_TOP_COUNT  12

/* ---------------- 页码弧（r=93，5 个位置） ---------------- */
#define UI_DOT_R 93

/* ---------------- 控制通道配置（5 击 ABOUT 进入） ---------------- */
#define UI_CFG_BACK_X  32
#define UI_CFG_BACK_Y  52
#define UI_CFG_BACK_W  176
#define UI_CFG_BACK_H  24
#define UI_CFG_X0      32
#define UI_CFG_Y0      80
#define UI_CFG_TILE_W  84
#define UI_CFG_TILE_H  52
#define UI_CFG_GAP     8

/* ROOT 菜单（两个入口子页 + BACK） */
#define UI_ROOT_X0     32
#define UI_ROOT_Y0     56
#define UI_ROOT_TILE_W 84
#define UI_ROOT_TILE_H 56
#define UI_ROOT_GAP    8
#define UI_ROOT_BACK_Y 120
#define UI_ROOT_BACK_H 28
#define UI_ROOT_STATUS_Y 156

/* ---------------- 时长编辑器（小键盘） ---------------- */
#define UI_ED_ESC_X    32
#define UI_ED_ESC_Y    58
#define UI_ED_ESC_W    36
#define UI_ED_ESC_H    24
#define UI_ED_VALUE_Y  52
#define UI_ED_KEY_X0   31
#define UI_ED_KEY_Y0   88
#define UI_ED_KEY_W    42
#define UI_ED_KEY_H    32
#define UI_ED_KEY_GX   3
#define UI_ED_KEY_GY   3
#define UI_ED_COLS     4

#endif /* UI_THEME_H */