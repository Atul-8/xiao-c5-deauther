#pragma once

/* 圆屏 UI：主页（状态 + START/STOP + 入口）、网络列表、设置。
 *
 * 交互：点按进入、上下滑动滚动（带惯性）、左右边缘向内滑返回；
 * BOOT 键兜底（短按移动焦点，长按激活/返回）。
 *
 * 运行在自己的低优先级任务里，所有动作仍然通过 cli_exec() 走 CLI，串口/BLE
 * 与屏幕共享同一套命令与状态。 */
void ui_start(void);

/* 低功耗模式（供 CLI 调试）：true=10s 空闲息屏 */
void ui_set_low_power(bool on);
bool ui_get_low_power(void);

/* 自动恢复攻击（SETTINGS 同一状态） */
void ui_set_auto_resume(bool on);
bool ui_get_auto_resume(void);

/* 时长（秒）：CLI/测试用，与 SETTINGS 同一 NVS `dur` */
int  ui_get_duration(void);
void ui_set_duration(int seconds);