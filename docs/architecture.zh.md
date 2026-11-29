# 架构说明

> 参考 [Atul-8/esp32c5-rf-gadget](https://github.com/Atul-8/esp32c5-rf-gadget)
> 的 README 架构组织方式：**设备端离线自主、上位机可选、驱动/核心/协议/宿主分层**。
> 本仓库只借鉴架构思想与文档结构，**未复制其 GPL-3.0 源码**。
>
> English version: [`architecture.md`](architecture.md)。

## 1. 设计原则

1. **设备离线自主**：不接电脑也能完成扫描、选择、攻击、看状态；
   Web / Flutter / Garmin 只是可选控制面。
2. **单一射频状态机**：AP、STA 扫描、攻击共用一颗射频，必须显式仲裁，
   不允许“各模块各自 start/stop”。
3. **控制与传输解耦**：圆屏、串口、WebSocket、BLE 都调用同一套 CLI/状态，
   不各自实现业务逻辑。
4. **状态单一事实源**：`attack` / `targets` / `ctl_mode` / `ui_model` 持有状态，
   `state` JSON 是机器可读快照。
5. **平台代码与业务代码分离**：显示/触摸驱动、无线控制、攻击调度、命令层分文件；
   测试/工具不进入固件。
6. **可回退的失败路径**：扫描前保存结果，失败也能重启恢复 AP 列表。

## 2. 分层与模块

```
┌─────────────────────────────────────────────────────────────┐
│ 可选上位机: flutter/ (BLE)   garmin/ (Connect IQ)           │
└───────────────────────────┬─────────────────────────────────┘
                            │ BLE / AP / 串口
┌───────────────────────────▼─────────────────────────────────┐
│ 传输层 transport_*                                          │
│   transport_serial  USB-Serial-JTAG CLI                     │
│   transport_ap      HTTP :80 + WebSocket /ws + TCP 2323     │
│   transport_ble     NimBLE NUS（当前默认关闭）               │
└───────────────────────────┬─────────────────────────────────┘
                            │ 字节流 → cli_exec()
┌───────────────────────────▼─────────────────────────────────┐
│ 控制层 cli.c / ctl_mode.c / ui*.c                           │
│   命令解析、state JSON、四页圆屏、通道开关                    │
└───────────────────────────┬─────────────────────────────────┘
                            │ 调用核心 API / targets
┌───────────────────────────▼─────────────────────────────────┐
│ 核心层                                                       │
│   wifi_ctrl.c  APSTA/扫描/信道/TX 功率/射频开关              │
│   attack.c     deauth 调度、模式、限速、结束后恢复 AP        │
│   frames.c     802.11 管理帧构造 + esp_wifi_80211_tx         │
│   targets.c    AP/STA 列表、多选、NVS 恢复                   │
│   acl.c        白名单/黑名单（NVS）                          │
│   sniffer.c    混杂模式 STA 发现                             │
└───────────────────────────┬─────────────────────────────────┘
                            │
┌───────────────────────────▼─────────────────────────────────┐
│ 平台/驱动层                                                  │
│   gfx_display  GC9A01 SPI 条带渲染 + 背光                    │
│   gfx_touch    CHSC6X / CST816S                              │
│   gfx_canvas   裁剪、文字、圆弦安全区                        │
│   gfx_fonts    Spleen ASCII 字库                             │
│   io.c         sink 广播（串口/AP/BLE/日志）                 │
└─────────────────────────────────────────────────────────────┘
```

## 3. 目录对应

| 目录 | 角色 | 说明 |
|---|---|---|
| `esp32-c5/main/` | 固件主体 | 平台驱动 + 核心 + 控制 + 传输 |
| `esp32-c5/main/web/` | Web 前端 | 四页控制台，构建时嵌入固件 |
| `esp32-c5/patched_libnet/` | 平台补丁 | ESP32-C5 Wi-Fi blob 1 字节补丁 |
| `esp32-c5/test/` | 测试 | 主机侧测试/可视化产物 |
| `tools/` | 构建工具 | Windows 构建/烧录/补丁脚本 |
| `docs/` | 文档 | 架构、UI 手册、测试报告、许可证 |
| `flutter/` | 可选宿主 | Android/Linux BLE 控制 |
| `garmin/` | 可选宿主 | Fenix 手表控制 |
| `idf/` | 工具链参考 | 本地 ESP-IDF |
| `refs/`, `inspirations/` | 参考 | 保留各自许可证，不进入固件构建 |

## 4. 单射频仲裁（关键）

```
IDLE (APSTA, AP 2.4G ch6)
  │
  ├─ scan ──► AP service stop ──► WiFi STA-only ──► dual-band scan
  │                               └─ result → NVS → reboot
  │                                                   │
  │                                                   ▼
  │                                           AP 恢复（启动时）
  │
  └─ attack ─► AP service stop ─► 切目标信道 ─► deauth 循环
                               └─ stop/timeout → 恢复 ch6 + AP service
```

- **扫描**：AP 必须让出射频；扫完无法可靠恢复 AP TCP，因此重启，NVS 恢复列表。
- **攻击**：开始前关闭 AP 服务；结束恢复 ch6/AP，手机可重新连接。
- 网页/手机在扫描或攻击中断开是**设计行为**，页面会提示。

## 5. 状态与命令总线

- 所有控制面（圆屏/串口/Web/BLE）只调用 `cli_exec()`，业务状态集中在核心模块。
- `state` 输出 JSON 快照，Web/BLE/上位机轮询即可同步：

```json
{"run":0,"elapsed":0,"pkts":0,"pps":0,"mode":"broadcast",
 "aps":11,"sel":0,"wifi":1,"ctl":13,"dur":30,"lp":0,"auto":0}
```

- 圆屏 `ui_model` 每次刷新从 `attack_stats` / `targets` / `ctl_mask` 读取，
  不维护第二份“屏幕专用状态”。

## 6. 测试与可验证性

- 主机侧测试/可视化：`esp32-c5/test/host/`、`docs/test-plan.md`
- 构建脚本：`tools/build_flash.ps1`（Windows）
- 真实链路验证：串口 `status`/`state`、AP WebSocket `state`/`ls`、手机 HTTP
- 文档中的能力/限制必须对应可复现命令，见 `docs/project-capabilities.zh.md`

## 7. 与参考仓库的关系

- 参考仓库是 **SDR 频谱扫描 gadget**（GPL-3.0），本仓库是 **Wi-Fi deauth 测试器**，
  功能不同；借鉴的是“设备自主 + 可选 host + 分层组件 + 文档/测试”的组织方式。
- 未复制其代码；`refs/rf-gadget/` 仅作硬件/架构参考，保留 GPL-3.0 LICENSE。
- 本仓库自身为 Apache-2.0；第三方归属见 `NOTICE` 与 `docs/third-party.zh.md`。
