# 权威重构基线（refactor-authoritative）

> 依据 AGENTS.md「禁止凭空捏造，先检索权威资料」硬性约束。
> 分支：`refactor-authoritative`；基线提交：`50ee99e`；M1 提交：`9506567`。
> 本地 IDF：`D:\edit_software\ESP_IDF\.espressif\v6.1\esp-idf`，commit `fff9895c`（v6.1.0）。

## 1. 权威依据（已核对源码）

| 主题 | 来源 | 结论 |
|---|---|---|
| STA+SoftAP 启动顺序 | `examples/wifi/softap_sta/main/softap_sta.c`（本地 IDF；[GitHub](https://github.com/espressif/esp-idf/tree/master/examples/wifi/softap_sta)） | `esp_wifi_init` → `esp_wifi_set_mode(WIFI_MODE_APSTA)` → 建 AP/STA netif+config → **只 `esp_wifi_start()` 一次**；默认 netif = STA |
| AP DHCP 源地址 | esp-idf commit [`2006497`](https://github.com/espressif/esp-idf/commit/20064978ba78300c0fc00158b0eb4f7ff54a47e4) | SoftAP+STA 下 DHCP pcb 必须绑定 SoftAP IP，否则 offer 从 STA 源地址走；官方已修 |
| BLE + Wi-Fi 共存 | `examples/bluetooth/nimble/bleprph_wifi_coex/main/main.c`（[GitHub](https://github.com/espressif/esp-idf/tree/master/examples/bluetooth/nimble/bleprph_wifi_coex)） | WiFi init/start 后再起 NimBLE；软件 coexist 由 `CONFIG_ESP_COEX_SW_COEXIST_ENABLE` 管理 |
| HTTP + WebSocket | `examples/protocols/http_server/ws_echo_server/main/ws_echo_server.c`（[GitHub](https://github.com/espressif/esp-idf/tree/master/examples/protocols/http_server/ws_echo_server)） | `httpd_start` + `.is_websocket=true`；WS 帧 `httpd_ws_recv_frame/send_frame_async` |
| coex API | `components/esp_coex/include/esp_coexist.h` | `esp_coex_preference_set(ESP_COEX_PREFER_BALANCE)` |
| API 签名 | `components/esp_netif/include/esp_netif.h` | `esp_netif_create_default_wifi_ap/sta`、`esp_netif_dhcps_start/stop`、`esp_netif_set_default_netif` |

**未采用的说法**：任何“其他 ESP32 型号经验直接套 C5”“DHCP 拿到 IP 就等于网页可用”“凭记忆猜 API”均不进入实现。

## 2. 当前已确认的缺陷

1. 旧实现先 `WIFI_MODE_STA` + start，运行中再 stop/切 APSTA；违反官方“只 start 一次”。
2. DHCP/HTTP 在错误时机启动；曾用延迟/重复 `esp_netif_dhcps_start` 打补丁。
3. AP 服务与 WiFi mode 绑定，`transport_ap_stop` 会 stop/start 整个 WiFi，破坏 STA 扫描。
4. WebSocket 命令曾在 HTTP handler 内同步 `cli_exec`，`scan` 阻塞 HTTP。
5. 设计把“DHCP 租约”误判为“AP 可用”；实际 ARP/HTTP 未验证。

## 3. 目标架构（模块职责）

| 模块 | 职责 | 不做什么 |
|---|---|---|
| `radio_core` | 唯一 WiFi 生命周期：APSTA 一次初始化、netif、AP DHCP、STA scan、事件 | 不解析业务命令、不建 UI |
| `transport_ap` | HTTP :80 + WS `/ws` + legacy TCP :2323，只管理“服务”开关 | 不 stop/start WiFi |
| `transport_serial/ble` | 字节流 ↔ 命令总线 | 不直接操作 WiFi |
| `cli_bus` | 唯一命令入口 `cli_exec`，输出广播到所有 sink | 不阻塞传输任务（scan 走 worker） |
| `attack` | raw frame 注入（补丁库）、目标列表 | 不决定 UI 路由 |
| `targets/acl` | AP/STA 列表、选择、白/黑名单 | 不感知传输 |
| `ui` | 圆屏页面/输入，调用 cli_bus | 不直接碰 WiFi |
| `config` | NVS 配置（duration/auto/lp/ctl/jam 清理） | 不持久化瞬时状态 |

## 4. 里程碑与验收

### M1 radio/boot（已实现，验收未通过）
- 官方顺序：`esp_wifi_init` → `WIFI_MODE_APSTA` → AP netif/config → STA netif → `esp_wifi_start()` 一次；默认 netif STA。
- `transport_ap_start/stop` 只开/关 HTTP/TCP 服务。
- 代码：`wifi_ctrl.c`、`transport_ap.c`、`main.c`；提交 `9506567`。
- 实测：电脑连接 `XIAO-C5-CFG` 获 `192.168.4.2`；`ping 192.168.4.1` 100% 丢包；HTTP 超时。**未通过**。

### M2 传输层
- HTTP/WS 服务启停、WS 命令 worker、WS 输出队列；验收：`HTTP 200` + `WS status` + `WS scan` 回传。

### M3 CLI/命令总线
- 串口/TCP/BLE/WS 统一到 `cli_exec`；scan 不在传输任务内阻塞。

### M4 attack/targets/ACL
- 保持现有 deauth/nuke/start；无 band/ch（已移除）；白/黑名单语义不变。

### M5 UI/config
- 4 页 UI、ESP-C5/CONTROL 页、NVS 配置；保留圆屏驱动。

## 5. 当前阻塞与下一步

- **阻塞**：APSTA 下 DHCP 有租约，但 AP 不回 ARP/HTTP；纯 AP 模式 ping 曾通、HTTP 仍失败。
- 下一步（按证据）：
  1. 恢复 COM9 受害者板，烧官方 `esp_http_client` 探针（ESP32-C5），确认 AP HTTP 是设备问题还是 PC 网卡/ARP 问题；探针源码与构建命令记录在会话。
  2. 若 ESP 客户端也失败：检查 `esp_netif_is_netif_up`、AP IP、`esp_netif_get_default_netif`，并对照 `softap_sta` 的 IP_EVENT_ASSIGNED_IP_TO_CLIENT 用法。
  3. 若 ESP 客户端成功：转查 Windows 侧 ARP/网卡，不再改设备 AP 启动。
- 在 M1 验收（PC/手机 HTTP 200）通过前，不进入 M2 之后的“完成”声明。

## 6. 约束

- 任何新结论必须附：来源（URL/本地路径+commit/头文件签名）+ 实测命令/输出。
- 无法验证的内容标「待验证」，不得写成“已支持/已修复”。
