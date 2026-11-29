# XIAO C5 Deauther — 圆屏 + AP Web 控制台

[English](README.md) | **简体中文**

**这是一个 Wi-Fi 断连（deauth）测试工具。** 它会扫描你周围所有 2.4 GHz / 5 GHz
热点，然后对你选中的热点持续发送断连帧——连在上面的手机、电脑、IoT 设备会被
强制掉线，你一停止它们就能立刻重连。用来测试自己的网络和客户端在同类攻击下的
表现。

能做什么：

- **扫描**——范围内全部 2.4 GHz / 5 GHz 热点（最多 64 个），带 SSID、信道、
  频段、信号强度
- **定点干扰**——勾选 1~16 个热点；五种帧类型
  （broadcast / unicast / disassoc / authflood / mixed）
- **全部干扰**——一条命令打扫描列表里所有热点
- **白名单 / 黑名单**——自己的设备绝不误伤；黑名单始终打击；掉电保存
- **可控输出**——设定时长（或打到手动停止）、帧率上限；实时帧数和 pps
- **三种控制方式**——自带热点上的网页控制台（手机/电脑）、板载 240×240
  圆屏（触摸）、USB 串口命令行

<p align="center">
  <img src="screenshots/esp32c5-deauther-hero.png" width="320" alt="XIAO ESP32-C5 deauther: round display UI, jamming the target router while other devices stay online">
</p>

一根射频要干三件事（热点、扫描、干扰），所以扫描和干扰时热点会短暂断开，
结束后自动恢复。BLE 协议栈代码和 Flutter/Garmin 上位机都完整保留，与上游一致
——只是 `main.c` 去掉了 `transport_ble_init()` 调用，运行时蓝牙不会启动；
BLE 功能本身与上游一致，重新启用即可使用。蓝牙和 Wi-Fi 抢同一根天线，
同时开会不稳定，所以推荐直接用 AP 网页控制：手机/电脑打开浏览器就能用，
不用装任何 App。

> **文档结构参考**
> [Atul-8/esp32c5-rf-gadget](https://github.com/Atul-8/esp32c5-rf-gadget)
> 的英文 README + `README.zh-CN.md` 组织方式：Notice → Features →
> Architecture / Layout → Requirements → Getting started → Acknowledgements
> → License。只借鉴文档结构与架构思想，**未复制其 GPL-3.0 源码**。

---

## 修改说明

本仓库是 [x1watt/esp32-c5-deauth](https://github.com/x1watt/esp32-c5-deauth)
的 fork（Apache-2.0，Max Brito and contributors）。上游本身又是
[AnvilBrain/esp32-c5-dualband-deauther](https://github.com/AnvilBrain/esp32-c5-dualband-deauther)
（MIT）的重构，ESP32-C5 5 GHz 伪造源地址管理帧与 `libnet80211.a`
一字节补丁来自该项目。

本 fork 的改动：

- 适配 **ESP-IDF v6.1**，重新定位 `libnet80211.a` 补丁
- 原生圆屏 UI（GC9A01 + CHSC6X）：**ATTACK / AP LIST / SETTINGS / CONTROL**
- AP Web 控制台：四页响应式页面、WebSocket `/ws`、中英文
- **AP + STA** 模式；2.4 GHz 热点 `XIAO-C5-CFG`；**蓝牙不启动**
- **TDM 扫描**：停 AP → 双频扫描 → 写 NVS → 重启 → 恢复 AP
- 干扰结束恢复 SoftAP 信道和 AP 服务
- Windows 构建/烧录/串口工具、主机侧测试和文档

当前版本一览：

| 项目 | 值 |
|---|---|
| 射频模式 | AP + STA |
| 热点 | `XIAO-C5-CFG`，开放，2.4 GHz ch6 |
| 网页 | `http://192.168.4.1/` |
| 串口 | USB-Serial-JTAG CLI |
| 蓝牙 | 与上游保持一致，本版本默认不启动。控制建议直接用 AP 网页，无需安装 App |
| 扫描 | TDM + NVS + 重启（AP 离线约 8–10 秒） |
| 干扰 | AP 服务暂停；停止/倒计时结束后自动恢复 |

## 功能

### 板载

- 2.4 GHz + 5 GHz 扫描，最多 64 个 AP，结果写入 NVS
- 多 AP 选择（`sel`）和“全部干扰”（nuke）
- 攻击模式：`broadcast`、`unicast`、`disassoc`、`authflood`、`mixed`
  （CLI）；圆屏和 Web 默认 `broadcast`
- 白名单（硬否决）/ 黑名单（始终打击），NVS 持久化
- 圆屏 UI：
  - **ATTACK** — 状态、目标数、pps、进度、START/STOP
  - **AP LIST** — 扫描、AP 列表、选择
  - **SETTINGS** — 时长、低功耗、自动恢复、清除全部
  - **CONTROL** — 串口 / BLE / AP / 屏幕开关 + MAC
- 触摸手势 + BOOT 键兜底；四页横向切换，圆形安全区排版

### Web

连接热点后打开 `http://192.168.4.1/`，四个 Tab 与圆屏对应：

| 页面 | 功能 |
|---|---|
| ATTACK | 状态、时长、开始/停止；未选 AP 时“开始”= 全部干扰 |
| AP LIST | 扫描、AP 列表；点 `JAM` 选中并立即干扰，`STOP` 停止/取消 |
| SETTINGS | 低功耗、自动恢复、清除全部 |
| CONTROL | 串口/BLE/AP/屏幕开关、日志和命令行 |

页面与串口调用同一个 `cli_exec()`，每 2 秒轮询一次 `state` JSON。

### 上位机（可选）

- `flutter/` — Android/Linux BLE 控制器（需固件启用 BLE）
- `garmin/` — Garmin Fenix 手表端（Connect IQ SDK）
- 两者都不是必需；不接上位机也能完整使用

## 架构

```
可选上位机: Flutter（BLE）/ Garmin（Connect IQ）
        │ BLE / AP / 串口
传输层: 串口 / AP（HTTP + WS + TCP）/ BLE
        │ 同一套 cli_exec()
控制层: CLI / 圆屏 UI / 通道开关
        │
核心层: wifi_ctrl / attack / frames / targets / acl / sniffer
        │
平台层: GC9A01 / CHSC6X / canvas / fonts / io
```

设计约束：

- **离线自主**：不接电脑也能扫描、选择、攻击、看状态
- **单射频仲裁**：AP、STA 扫描、攻击共用一根射频，必须显式让出/恢复
- **统一命令总线**：圆屏、串口、Web、BLE 都走同一套 CLI，不各写业务
- **单一状态源**：`attack` / `targets` / `ctl_mode` / `ui_model` 持有状态，
  `state` JSON 是快照
- **失败可恢复**：扫描结果写 NVS，重启恢复 AP 列表和干净热点

详细架构说明：[`docs/architecture.zh.md`](docs/architecture.zh.md)；能力清单与限制：[`docs/project-capabilities.zh.md`](docs/project-capabilities.zh.md)。

## 目录结构

```
xiao-c5-deauther/
├── esp32-c5/                  ESP-IDF 固件
│   ├── main/                  CLI、扫描、攻击、ACL、圆屏 UI、Web 服务
│   │   └── web/index.html     四页 Web 控制台（嵌入固件）
│   ├── patched_libnet/        libnet80211 补丁库
│   └── tools/                 串口工具、主机测试
├── tools/                     构建/烧录/补丁脚本
├── docs/                      架构、UI 手册、测试计划、许可证
├── flutter/                   可选 Android/Linux BLE 控制器
├── garmin/                    可选 Garmin Connect IQ 应用
├── idf/                       本地 ESP-IDF 参考/工具链
├── inspirations/              上游参考实现（保留许可证）
├── refs/                      硬件/驱动参考（GPL-3.0，不参与构建）
├── screenshots/               演示/截图素材
├── LICENSE                    Apache-2.0
├── NOTICE                     第三方归属
├── README.md                  英文
└── README.zh-CN.md            本文件
```

## 依赖与要求

**固件**

- Seeed XIAO ESP32-C5（ESP32-C5，Wi-Fi 6 双频 + BLE 5）
- Seeed Round Display for XIAO（GC9A01 240×240 + CHSC6X 触摸）；不接圆屏仍可用
  串口/网页
- ESP-IDF **v6.1**（已验证）和支持数据的 USB-C 线
- 不使用 ESP Component Registry 托管组件（无 `managed_components/`）

**上位机（可选）**

- Python 3.10+ 与 `pyserial`（Windows 串口工具）
- Flutter 3.x + Android SDK（`flutter/`）
- Garmin Connect IQ SDK（`garmin/`）

## 快速开始

```powershell
# 构建 + 烧录 COM4（Windows）
powershell -ExecutionPolicy Bypass -File tools\build_flash.ps1

# 只构建 / 指定串口 / 连 bootloader+分区表
powershell -ExecutionPolicy Bypass -File tools\build_flash.ps1 -NoFlash
powershell -ExecutionPolicy Bypass -File tools\build_flash.ps1 -Port COM7 -Full
```

手动 ESP-IDF：

```bash
cd esp32-c5
idf.py set-target esp32c5
idf.py build
idf.py -p COM4 flash
```

构建脚本会临时换入 `patched_libnet/libnet80211_v61.a`，构建/烧录后恢复官方库，
不影响 IDF 其他工程。

### 连接与使用

1. 上电，等待圆屏启动；
2. 手机/电脑连接 `XIAO-C5-CFG`（开放网络）；
3. 浏览器打开 `http://192.168.4.1/`；
4. 使用 ATTACK / AP LIST / SETTINGS / CONTROL 四页。

### 串口

```powershell
python esp32-c5\tools\serial_console_win.py --port COM4
python esp32-c5\tools\serial_probe.py --port COM4 --cmd "help" --cmd "status" --wait 1.5
```

### 扫描 / 干扰行为

- **扫描**：AP 停止 → 双频扫描 → 结果写 NVS → 设备重启。网页/手机断约
  8–10 秒；重新连接 Wi-Fi、重新打开页面，AP 列表会自动恢复。
- **干扰**：AP 服务暂停；停止或倒计时结束后恢复信道和 AP 服务。需要重新连接 Wi-Fi。

### 常用 CLI

```text
scan / ls / sel <idx> / mode <...> / start <sec> [pps] / stop / status / state
dur <sec> / lp on|off / auto on|off / clear all
nuke [sec] [pps] / rate [pps]
wifi on|off / ctl serial|ble|ap|screen on|off
wl / bl ...        # 白名单 / 黑名单
help
```

还有更多命令（高级，主要在串口用）：

```text
sniff <ap_idx> <sec>     # 抓取某个 AP 下的客户端
dev scan [sec] / dev ls  # 被动扫描设备
t24 <idx> / t5 <idx> / sta <idx>  # 旧版单目标选择
txpower <dBm>            # 设置/读取最大发射功率
backlight on|off         # 屏幕背光
reset                    # 软重启设备
```

`state` 示例：

```json
{"run":0,"elapsed":0,"pkts":0,"pps":0,"mode":"broadcast","aps":11,"sel":0,
 "wifi":1,"ctl":13,"dur":30,"lp":0,"auto":0}
```

## 致谢

完整归属和许可证原文见 [`NOTICE`](NOTICE) 与
[`docs/third-party.zh.md`](docs/third-party.zh.md)。

| 项目 | 许可证 | 关系 |
|---|---|---|
| [x1watt/esp32-c5-deauth](https://github.com/x1watt/esp32-c5-deauth) | Apache-2.0 | 直接上游 fork（Max Brito and contributors） |
| [AnvilBrain/esp32-c5-dualband-deauther](https://github.com/AnvilBrain/esp32-c5-dualband-deauther) | MIT + Ethical-Use 附加限制 | 技术上游；5 GHz 管理帧补丁 |
| [Atul-8/esp32c5-rf-gadget](https://github.com/Atul-8/esp32c5-rf-gadget) | GPL-3.0 | 硬件/架构/文档结构参考；未复制源码 |
| [ESP-IDF](https://github.com/espressif/esp-idf) | Apache-2.0 | 构建框架、Wi-Fi/BLE/lwIP |
| [Spleen](https://github.com/fcambus/spleen) | BSD-2-Clause | 圆屏 ASCII 字库 |
| [Flutter](https://flutter.dev) + pub 包 | 各自许可证 | 可选 BLE 上位机 |
| Garmin Connect IQ SDK | 专有 | 可选手表端，不随仓库分发 |

## 许可证

本仓库采用 **Apache License 2.0**，见 [`LICENSE`](LICENSE) 与
[`NOTICE`](NOTICE)。第三方组件保留各自许可证；发布固件二进制时请随附
`NOTICE`（或等效 release notes），保留 Spleen/上游声明。

## 安全

这是 Wi-Fi 安全测试工具，不是通用干扰器。

- 只测试你拥有或获得书面授权的网络；
- 不要用于拒止服务、绕过付费 Wi-Fi 或骚扰他人；
- 热点是开放网络，注意同网段设备与数据安全；
- 遵守当地法律，后果由使用者承担。
