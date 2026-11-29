#ifndef GFX_TOUCH_H
#define GFX_TOUCH_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file gfx_touch.h
 * @brief 圆屏触摸（CHSC6X 0x2E / 兼容 CST816S 0x15）+ BOOT 按键驱动。
 *
 * 触摸：I2C（SDA=GPIO23，SCL=GPIO24）上电 probe 0x2E；无应答再试 0x15
 * （CST816S，读法按 5 字节格式**尚未在实物上核实**）。两者都没有也不报错：
 * 返回 ready=false，UI 只用 BOOT 键即可。INT（GPIO12，低有效）只用来做
 * "没触摸就不读 I2C" 的快路径，可以不用。
 *
 * BOOT 键：GPIO28，低有效，内部上拉。
 *
 * 轮询模型：驱动内部**不起任务、不命中中断**，由调用方按 20~30ms 的节奏调
 * gfx_touch_poll() / gfx_boot_button_pressed()。两者都带 20ms 去抖：原始电平
 * 变化后必须稳定 20ms 才被接受（一次按下最坏多 20ms 延迟），能滤掉接触/按键
 * 抖动。
 *
 * 坐标：CHSC6X 单字节 x/y（官方资料写 0..239），驱动只做 0..239 的防御性
 * clamp，不做缩放。若实测恒为 0..255，需要 UI 侧或驱动改成 x*240/255。
 */

/** @brief 初始化 I2C 总线并探测触摸芯片；同时配置 BOOT 键。可重复调用。 */
esp_err_t gfx_touch_init(void);

/** @brief 是否探测到可用的触摸控制器（BOOT 键不受此影响）。 */
bool gfx_touch_ready(void);

/**
 * @brief 轮询一次触摸（建议调用间隔 20~30ms）。
 *
 * @param[out] x 按下时的 x 坐标（0..239）；未按下写 0。可为 NULL。
 * @param[out] y 按下时的 y 坐标（0..239）；未按下写 0。可为 NULL。
 * @return true = 当前（去抖后）处于按下状态。
 */
bool gfx_touch_poll(uint16_t *x, uint16_t *y);

/**
 * @brief BOOT 键是否按下（GPIO28 低有效，20ms 去抖）。
 *
 * 无阻塞、纯电平采样，可在 UI 循环里每次调用。
 */
bool gfx_boot_button_pressed(void);

#ifdef __cplusplus
}
#endif

#endif /* GFX_TOUCH_H */
