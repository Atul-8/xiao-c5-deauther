# 第三方代码、依赖与许可证

本文件列出 `xiao-c5-deauther` 仓库使用/参考的第三方项目、许可证和归属。
**以各上游仓库的 LICENSE 原文为准**；本文件若与上游冲突，以上游为准。

English version: [`third-party.md`](third-party.md).

本仓库整体：**Apache License 2.0**，见根目录 [`LICENSE`](../LICENSE) 与
[`NOTICE`](../NOTICE)。

---

## 1. 直接上游 / 技术上游

| 项目 | 作者/组织 | 许可证 | 与本仓库关系 |
|---|---|---|---|
| [x1watt/esp32-c5-deauth](https://github.com/x1watt/esp32-c5-deauth) | Max Brito and contributors | **Apache-2.0** | 直接 fork 来源；保留其 `LICENSE`/`NOTICE` |
| [AnvilBrain/esp32-c5-dualband-deauther](https://github.com/AnvilBrain/esp32-c5-dualband-deauther) | AnvilBrain | **MIT + Ethical-Use 附加限制** | 技术上游；ESP32-C5 5 GHz 管理帧伪造/`libnet80211.a` 补丁思路与原始实现 |
| [Atul-8/esp32c5-rf-gadget](https://github.com/Atul-8/esp32c5-rf-gadget) | Atul | **GPL-3.0** | 仅参考圆屏引脚与硬件踩坑结论；**未复制源码** |

MIT 许可证允许在保留版权与许可声明的前提下使用、修改、再分发；
但 AnvilBrain 的许可证额外规定：只能用于合法、教育、授权测试用途，
不得用于未授权网络干扰。完整原文见 `inspirations/.../LICENSE` 与 `NOTICE`。

> `refs/rf-gadget/` 若包含 GPL-3.0 源码，仅作为硬件参考，不进入固件构建；
> 分发本仓库时请保留其 `LICENSE`，不要把它当作可闭源复用的代码。

## 2. 固件依赖

| 依赖 | 许可证 | 说明 |
|---|---|---|
| [ESP-IDF](https://github.com/espressif/esp-idf) v6.1 | **Apache-2.0** | 构建系统、Wi-Fi、TCP/IP、HTTP server 等 |
| ESP-IDF 内置 lwIP | **BSD-3-Clause** | TCP/IP 协议栈（随 IDF，按其组件 LICENSE） |
| ESP-IDF 内置 NimBLE | **Apache-2.0** | BLE 协议栈（随 IDF，按其组件 LICENSE；当前固件默认不启动） |
| `libnet80211.a`（ESP32-C5 Wi-Fi 预编译库） | **Apache-2.0**（ESP-IDF `components/esp_wifi/lib/LICENSE`） | 本仓库只做 1 字节补丁；修改说明见 `esp32-c5/patched_libnet/README.md`，分发时保留许可证与修改声明 |
| [esptool](https://github.com/espressif/esptool) | **GPL-2.0** | 烧录工具（随 IDF 使用，不修改） |
| [pyserial](https://github.com/pyserial/pyserial) | **BSD-3-Clause** | Windows 串口脚本 |

> 固件构建不会下载 ESP Component Registry 的托管组件；圆屏 GC9A01/CHSC6X
> 驱动为本仓库自研 IDF 代码，不使用 LVGL / Arduino。

## 3. 圆屏字库

| 项目 | 许可证 | 使用方式 |
|---|---|---|
| [Spleen](https://github.com/fcambus/spleen) | **BSD-2-Clause** | 6×12 / 8×16 / 12×24 / 16×32 ASCII 子集，由 `esp32-c5/tools/gen_font_spleen.py` 生成 `gfx_fonts.c` |

Spleen 完整许可原文已保留在根目录 [`NOTICE`](../NOTICE)。
二进制发布时需在随附文档或 release notes 中复制同样的版权与许可声明。

## 4. 可选上位机

### Flutter（`flutter/`）

| 依赖 | 说明 |
|---|---|
| [Flutter](https://flutter.dev) | UI 框架，BSD-3-Clause |
| [flutter_blue_plus](https://pub.dev/packages/flutter_blue_plus) | BLE 通信；许可证见 pub.dev 包页面 |
| [provider](https://pub.dev/packages/provider) | 状态管理；许可证见 pub.dev |
| [permission_handler](https://pub.dev/packages/permission_handler) | Android 权限；许可证见 pub.dev |
| [cupertino_icons](https://pub.dev/packages/cupertino_icons) | 图标；许可证见 pub.dev |

Flutter 依赖由 `pub` 在构建时拉取，**源码不在本仓库内**；分发 APK 时请按各包
LICENSE 在应用内/关于页保留归属。

### Garmin（`garmin/`）

- 使用 **Garmin Connect IQ SDK** 构建；SDK 为 Garmin 专有软件，需用户自行安装并
  遵守 Garmin SDK 许可。
- 本仓库只包含 `DeautherApp` 等应用源码，不包含 SDK。

## 5. 工具与测试依赖（可选）

| 工具 | 用途 | 许可 |
|---|---|---|
| Python `matplotlib` | `tools/jam_effect_viz.py` 可视化 | 按其上游 LICENSE（PSF/BSD 风格） |
| Python `Pillow` | 截图/图像处理脚本（如有） | HPND/PIL 许可 |
| `pytest`（如有） | 单测 | MIT |

这些工具不进入固件；仅开发/测试环境需要。

## 6. 归属与发布检查清单

发布源码或固件二进制前：

- [ ] 保留根目录 `LICENSE`（Apache-2.0）
- [ ] 保留根目录 `NOTICE`（上游、Spleen、第三方归属）
- [ ] 保留 `refs/rf-gadget/LICENSE`（GPL-3.0，若随仓库分发）
- [ ] 保留 `inspirations/.../LICENSE`（MIT + Ethical-Use 限制原文）
- [ ] 二进制发布随附 `NOTICE` 或 release notes 中的 Spleen/上游声明
- [ ] Flutter APK 在“关于/致谢”中列出 pub 包
- [ ] 不把 Garmin SDK 文件打进仓库
- [ ] 补丁库保留 Apache-2.0 许可证与 `patched_libnet/README.md` 修改声明

## 7. 安全与合规

本仓库是 Wi-Fi 安全测试工具，**不是通用干扰器**。使用 deauth/disassoc 前必须
获得网络所有者的明确授权；禁止用于拒止服务、绕过付费网络、骚扰他人等场景。
使用者的行为与后果由使用者自行承担。
