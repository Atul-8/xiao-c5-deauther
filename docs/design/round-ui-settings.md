# 圆屏 SETTINGS 重构：2×2 瓦片 + 断电恢复

> 状态：设计定稿（RESEARCH-002）→ 实现中。
> 输入：用户的三条基础想法 ——
> 1) AP / 信道两种打法要**互斥**（选信道就清掉已存 AP，反之亦然）；
> 2) SETTINGS 应只放**实用功能**：定时、是否写 Flash（断电恢复/开机自启）、一键清空；
> 3) 页面布局要**结构清晰**，不要为了塞功能而挤成表格。

---

## 1. 需求拆解

| # | 原始想法 | 推导出的需求 | 落点 |
|---|---|---|---|
| R1 | 启用 AP 就是 AP 干扰，启用信道就是通道攻击，互斥 | 目标模式由**当前目标页**决定；选一边自动清另一边 | AP LIST / CHANNEL 互斥 + `clear` / `ch off` |
| R2 | SETTINGS 冗余（MODE 多余） | 去掉帧类型 MODE 的屏幕入口，CLI 保留 `mode` | SETTINGS 不再有 MODE |
| R3 | SETTINGS 应是定时 | 保留 DURATION | 瓦片 1 |
| R4 | 是否写 Flash，断电恢复后继续、开机自启 | 一个“AUTO RESUME”开关：写 NVS + 恢复 + 自动开打 | 瓦片 3 + NVS |
| R5 | 一键清空之前的选择 | CLEAR ALL：停攻击、清选择/信道、关自动恢复、擦 NVS | 瓦片 4 |
| R6 | 页面要优雅、结构清晰 | 4 件事用 2×2 大瓦片，而不是 4 行表格 | 见 §3 |

## 2. 调研与取舍

- **Wear OS 7 的 Wear Widgets** 明确支持 **2×1 / 2×2** 小卡片，替代整屏 Tiles（[iPhone in Canada 报道](https://www.iphoneincanada.ca/2026/06/16/google-rewrites-smartwatch-design-rules-with-wear-os-7/)）；小圆屏上"一屏四块"比"四行表格"更符合手腕/圆屏的扫读习惯。→ 采用 2×2。
- **断电恢复**在嵌入式里是成熟模式：上电恢复上次界面/状态并继续（见 [US20120284551](https://patentimages.storage.googleapis.com/60/42/e4/9d3cc1e0c41736/US20120284551A1.pdf#3#3#3) 的 deep-standby 恢复描述）。→ AUTO RESUME = 显式开关 + NVS + 恢复后扫描再开打。
- **图标语义**：Material/Streamline 的 radar 图标是"同心圆环 + 斜扫臂"（[Material Pro Line radar](https://www.streamlinehq.com/icons/download/radar--32229)）；但那是"探测雷达"，不是"干扰发射"。→ 不采用同心环，改用**横向 RF 包络表**（探针 + 半正弦行波），见 [round-ui-rail-icon.md](round-ui-rail-icon.md)。
- 版式安全线沿用 [round-ui-grid.md](round-ui-grid.md)：文字/控件角点 ≤R114，满宽 176 只到 y=192。

## 3. SETTINGS 版式：2×2 大瓦片

```
y=24  [SETTINGS]                    12×24 居中
y=50  ────── 96×1 ──────
y=56  ┌────────────┬────────────┐
      │ DURATION   │ WIFI       │   84×64，间距 8
      │   30S      │    ON      │
y=128 ├────────────┼────────────┤
      │ AUTO       │ CLEAR ALL  │
      │ RESUME ON  │    TAP     │
y=192 └────────────┴────────────┘
```

| 瓦片 | 位置 | 标签（6×12） | 值（12×24） | 颜色 |
|---|---|---|---|---|
| DURATION | (32,56,84,64) | `DURATION` | `INF`/`5S`/`15S`/`30S`/`60S` | `PRIMARY` |
| WIFI | (124,56,84,64) | `WIFI` | `ON` / `OFF` | `PRIMARY` / `DANGER` |
| AUTO RESUME | (32,128,84,64) | `AUTO RESUME` | `ON` / `OFF` | `ACCENT` / `DIM` |
| CLEAR ALL | (124,128,84,64) | `CLEAR ALL` | `TAP` | `DIM` |

- 瓦片 84×64、间距 8：四角 rmax ≤ 113.7（(32,192) 最差），在 R114 内；
- 标签 6×12 贴瓦片左上（x+8,y+6），值 12×24 在瓦片内水平居中、y+22；
- 点击区域 = 整个 84×64 瓦片（比现行 176×32 行更好按）；
- 选中/开启只靠**值的颜色**，不加绿框绿底（沿用 terminal 规范的"两个信号"原则）；
- 关闭态 `AUTO RESUME` 用 `DIM`，开启 `ACCENT`——全屏唯一青色文字就是它。

## 4. 功能语义（写进代码的契约）

### 4.1 互斥

| 动作 | 结果 |
|---|---|
| CHANNEL 里选中具体信道 `ch` | `clear`（清空已选 AP）→ `band <对应频段>` → `ch <n>` |
| CHANNEL 里选 `ANY` | `ch off` + `band all`（不清 AP） |
| AP LIST 里勾选一个 AP | `ch off` + `band all`（清掉信道过滤） |
| 页面切换 | 停在 AP LIST = `SEL` 模式；停在 CHANNEL = `ALL CH` 模式（target_all） |

### 4.2 SETTINGS 四项

| 项 | 行为 | 生效 | CLI 等价 |
|---|---|---|---|
| DURATION | 下次 START 的时长；`INF`=打到 STOP | 下次 START | `start <d>` / `nuke <d>` |
| WIFI | 射频开关；OFF 会先 `attack_stop()` | 立即 | `wifi on/off` |
| AUTO RESUME | ON：写 NVS 并在每次状态变化时更新；下次上电恢复配置并**自动按保存目标开打**（没有可用目标则只恢复设置） | 下次上电 | — |
| CLEAR ALL | 停攻击 + `clear` + `ch off` + `band all` + 关 AUTO + 擦 NVS | 立即 | — |

### 4.3 持久化（NVS）

- namespace `deauther`，key `ui`，blob 含：magic/ver、wifi、band、ch、target_all、dur、auto_resume、was_running、已选 AP 的 BSSID（≤16）。
- 只在**离散动作**写：开关 AUTO、改时长/WIFI、选 AP/信道、模式页切换、开始/停止。
- 上电：读 blob → 恢复 band/ch/dur/target_all/wifi；若 `auto_resume && wifi_on` → 发起扫描；扫描结束后按 `target_all` 走 `nuke` 或先按 BSSID 重选再 `start`（没有目标就只恢复设置）。
- `AUTO RESUME OFF` 或 `CLEAR ALL` → 擦除 key；不写 Flash。

### 4.4 安全与默认值

- AUTO RESUME **默认 OFF**；开启时 toast `AUTO RESUME ON`，关闭/清空时 `AUTO RESUME OFF` / `CLEARED`。
- 断电恢复只恢复"上次正在打"的状态；没在打就只恢复设置，不自动开打。
- 帧类型 MODE 从屏幕移除，CLI `mode` 仍可改（默认 `mixed`）。

## 5. 图标与边轨（采用 ui-logo-redesign 的定稿）

- RF 图标：横向包络表，盒 (182,52,26,22)，探针 2×6 + 6 枚 2×2 波点 + 上下 1px 表框；RUNNING ±4 行波（`DANGER`）、IDLE ±2 驻波（`DIM`↔`TEXT`）、OFF 压平无线（`WARN`）。
- 边轨：r=104，8 枚 2×2，θ 204.5°..155.5°（7° 步进）；右轨 `x_m = 238 − x`；RUNNING 左右反向环流（4×4 `ACCENT` + 尾迹），IDLE 暗色慢流，OFF 两端 `WARN`。

## 6. 实现清单

1. `ui_theme.h`：`UI_SET_TILE_*`（84×64、gap 8、2×2）。
2. `ui_pages.c`：`draw_settings` 改 2×2 瓦片；命中测试按瓦片；`draw_attack/about` 换新 RF 图标；`side_rails` 换弧轨。
3. `ui.c`：行号映射改为 0=DURATION 1=WIFI 2=AUTO 3=CLEAR；保留 NVS 逻辑；互斥动作。
4. 文档：手册 §7 重写；能力/README 同步。