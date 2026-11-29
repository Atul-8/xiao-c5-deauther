# 能力清单与限制（当前固件）

> 对应固件：`esp32-c5/`（AP+STA，2.4 GHz AP，**蓝牙关闭**）。
> 总览见 [中文 README](../README.zh-CN.md) / [English README](../README.md)。

## 1. 能做什么

| 能力 | 说明 | 入口 |
|---|---|---|
| 双频扫描 | 2.4 GHz + 5 GHz 全信道，列出 SSID/BSSID/信道/频段/RSSI，最多 64 个 | 圆屏 AP LIST、Web、串口 `scan`/`ls` |
| 定向干扰 | 对选中 AP 发 deauth/disassoc/auth-flood；支持 broadcast/unicast/disassoc/authflood/mixed | 圆屏 ATTACK、Web、串口 `start` |
| 全部干扰 | 对扫描列表全部 AP 执行 mixed（无选中 AP 时 Web“开始”默认走这里） | 串口 `nuke`、Web 无选中时开始 |
| 多目标选择 | 最多 16 个 AP，索引与 `sel N` 对应 | 圆屏 AP LIST 勾选、Web JAM、串口 `sel` |
| 白/黑名单 | 白名单硬否决（任何帧都不发）；黑名单始终打击；NVS 持久化 | 串口 `wl`/`bl`；上位机 |
| 圆屏 UI | ATTACK / AP LIST / SETTINGS / CONTROL 四页；触摸 + BOOT 键 | 板载圆屏 |
| Web 控制台 | 四页响应式页面，WebSocket 实时同步，中英文 | `http://192.168.4.1/` |
| 串口 CLI | USB-Serial-JTAG，全功能命令 | `serial_console_win.py` / 任意串口工具 |
| 状态查询 | `status` 文本；`state` JSON（供 Web/BLE/上位机同步） | 串口/Web |
| 扫描结果持久化 | 扫描后写 NVS，重启恢复上一次 AP 列表 | 自动 |

## 2. 扫描/攻击时的行为（重要）

单射频 C5 不能一边扫描/攻击一边保持 AP 在线：

- **扫描**：先关闭 AP → STA-only 扫 2.4G/5G → 结果写 NVS → **整机重启** →
  AP 恢复。网页会断约 8–10 秒。
- **攻击**：开始前关闭 AP 服务、切到目标信道；停止/倒计时结束后恢复
  ch6 和 AP 服务。
- 因此扫描/攻击时网页不可访问是预期行为，不是卡死；页面会提前提示。

## 3. 当前不启用 / 有限制

| 项 | 状态 |
|---|---|
| BLE 控制 | **当前版本未启动**。BLE 协议栈代码完整保留（`transport_ble.c`，与上游一致），Flutter/Garmin 上位机也在仓库里；只是 `main.c` 不再调用 `transport_ble_init()`，所以运行时没有蓝牙。恢复方法：在 `wifi_ctrl_init()` 之后加回 `transport_ble_init()` 即可，但要先解决与 Wi-Fi 的共存问题 |
| Web 射频开关 | Web 不提供；CLI 仍有 `wifi on/off` |
| Web pps cap | Web 不提供；CLI 仍有 `start <sec> [pps]` / `rate` |
| 频段/信道过滤 | 已移除（CHANNEL 页/`band`/`ch` 不再提供） |
| 5 GHz AP | 当前固定 2.4 GHz ch6，优先手机兼容性 |
| AP 安全 | 开放网络，仅限授权测试环境 |

## 4. 三种控制方式的关系

圆屏、Web、串口、BLE 共用同一套 CLI 命令和共享状态：

- 圆屏点 START = 执行 `start`
- Web 点开始 = 执行 `start`/`nuke`
- 串口命令修改的选中 AP、模式、时长、控制通道，圆屏/网页在下一次刷新同步
- `state` JSON 是 Web/BLE 轮询同步的机器可读状态

## 5. 适用场景

- 自己搭建的实验室 Wi-Fi / 测试 AP
- 教学演示：deauth 对客户端连接的影响
- 配合 `jam-client` 受害者板做链路质量/断线观测

禁止用于未授权网络、拒止服务、绕过付费网络或骚扰他人。
