/**
 * @file ui_model.h
 * @brief 圆屏 UI 的视图模型：只放纯数据，不引用 targets/cli/attack。
 *
 * ui.c 每帧（或每 250ms）从 targets/attack/wifi_ctrl 拷一份快照进来，
 * ui_pages.c 只读它。这样页面绘制与主机渲染测试都不依赖 ESP-IDF。
 */
#ifndef UI_MODEL_H
#define UI_MODEL_H

#include <stdbool.h>
#include <stdint.h>

#define UI_AP_MAX 64
#define UI_SSID_LEN 33

/** 一个 AP 在列表里的展示数据。 */
typedef struct {
    char ssid[UI_SSID_LEN];
    uint8_t channel;
    int8_t rssi;
    bool band5;
    bool selected;
} ui_ap_t;

/** UI 每帧读取的一帧快照。 */
typedef struct {
    /* 攻击状态 */
    bool running;
    uint32_t elapsed_s;
    uint32_t pkts;
    uint32_t pps;
    uint32_t rate_pps;  /**< 本轮目标 pps 上限（0=不限） */
    uint32_t pkts_24;   /**< 本轮 2.4G 帧数 */
    uint32_t pkts_5;    /**< 本轮 5G 帧数 */
    uint32_t pkts_bl;   /**< 本轮黑名单直打帧数 */
    int targets;
    const char *mode;   /**< "broadcast" ... / "mixed" / "nuke" */
    const char *version;/**< 固件版本（esp_app_get_description()->version） */
    const char *idf;    /**< IDF 版本（esp_get_idf_version()） */
    char mac[18];       /**< 芯片 MAC（AA:BB:CC:DD:EE:FF） */

    /* 扫描 / 选择 */
    bool scan_busy;
    bool wifi_on;
    int ap_count;
    int sel_count;
    const ui_ap_t *aps; /**< 指向 ui_ap_t[ap_count]，只读 */

    /* 设置（UI 侧时长） */
    int dur_s;          /**< 0=不限时 */
    bool auto_resume;   /**< 断电恢复 + 开机自启动（写 NVS） */
    bool low_power;     /**< 低功耗：空闲 10s 息屏，双击唤醒 */

    /* 统计/信息页 */
    int wl_count;
    int bl_count;
    uint32_t heap_free; /**< 空闲堆（字节） */
    uint32_t uptime_s;  /**< 开机秒数 */

    /* 网络页临时提示：0=无，1=请点勾选框，2=再点一次确认重新扫描 */
    int hint;

    /* 控制通道页 */
    uint8_t ctl_mask;

    /* 时长编辑器（模态） */
    bool editor_open;
    bool dur_custom;    /**< 时长来自小键盘（而非预设） */
    int dur_custom_s;   /**< 自定义秒数；0=INF */
    int edit_value;     /**< 编辑器当前输入 */
    int edit_digits;    /**< 已输入位数（0=空） */

    /* 一次性反馈：拒绝开始/扫描时的原因（显示 2s）+ 按钮抖动 */
    const char *toast;
    bool shake;
} ui_model_t;

#endif /* UI_MODEL_H */