# XIAO 圆形屏（Round Display for XIAO）+ XIAO ESP32-C5 调研与 UI 方案

> 范围：只做调研与设计。**没有改动任何固件 C 代码、没有编译、没有连接串口/COM4、没有烧录。**
> 目标固件：[esp32-c5/](../esp32-c5/)（ESP-IDF v5.5.1，target `esp32c5`）。
> 文中所有"引脚结论"都附来源；查不到的写"未证实"并给验证方法（第 7 节）。

---

## 0. 结论速览（TL;DR）

| # | 结论 | 依据 |
|---|---|---|
| 1 | 屏是 **Seeed Studio Round Display for XIAO，SKU 104030087**，1.28" 圆形 240×240、65K 色、**GC9A01** 驱动、SPI 接口、CST/CHSC 单点电容触摸；板上另有 **PCF8563 RTC**、TF 卡槽、锂电充电+JST1.25、CR927 座 | [产品页](https://www.seeedstudio.com/Seeed-Studio-Round-Display-for-XIAO-p-5638.html)、[Wiki](https://wiki.seeedstudio.com/get_start_round_display/) |
| 2 | 触摸 IC **官方代码是 CHSC6X，I2C 地址 0x2E**；但有 ESP-IDF 第三方组件声称同款屏是 **CST816S（0x15）**。**必须在实物上先做 I2C 扫描确认** | [官方库 lv_xiao_round_screen.h](https://github.com/Seeed-Studio/Seeed_Arduino_RoundDisplay/blob/main/src/lv_xiao_round_screen.h)、[bienxanh1901/xiao_round_display](https://components.espressif.com/components/bienxanh1901/xiao_round_display) |
| 3 | 屏把 **D0/D1/D2/D3/D4/D5/D6/D7/D8/D9/D10 全部占满**（D9 只给 TF 卡）；C5 的 header 引脚只有这 11 个 + JTAG 焊盘（GPIO2/3/4/5） | 第 1.6、2.1 节 |
| 4 | C5 上 **D1=GPIO0、D2=GPIO25、D3=GPIO7**（仓库里 `specs.md` 这三格是空的，且"D1/D2/D3 ADC capable"的说法对 C5 是**错的**） | [XIAO C5 Pin Map](https://wiki.seeedstudio.com/xiao_esp32c5_getting_started/)、[pins_arduino.h 3.3.4](https://github.com/espressif/arduino-esp32/blob/3.3.4/variants/XIAO_ESP32C5/pins_arduino.h) |
| 5 | **可以直插，没有硬冲突**；但 D3(GPIO7)、D2(GPIO25) 恰好是 C5 的 **strapping 引脚**，其中 GPIO7 还是"JTAG 信号源选择"脚且**没有内部上下拉**，需要实测（第 3、7 节） | [ESP-IDF C5 GPIO 文档](https://docs.espressif.com/projects/esp-idf/en/v5.5.1/esp32c5/api-reference/peripherals/gpio.html)、[C5 TRM](https://www.espressif.com/sites/default/files/documentation/esp32-c5_technical_reference_manual_en.pdf) §8.2.5 |
| 6 | 软件栈：`esp_lcd_gc9a01 ^2.0.4` + `esp_lvgl_port ^2.9.0` + `lvgl/lvgl ^9.x`，触摸走 `esp_lcd_touch_cst816s`（若是 CST816S）或自写 100 行 CHSC6X 轮询。三者都"支持全部 target"，C5 的 esp_lcd SPI 面板有官方例程背书 | 第 4.1 节 |
| 7 | **分区/Flash 现状是硬伤**：`sdkconfig.defaults` 写死 2MB flash，factory 只有 0x1F0000（≈1.94MB）。加 LVGL + 中文字库后非常危险，建议改 8MB flash + 4MB app | 第 4.5 节 |
| 8 | **最容易被忽略的产品级陷阱**：`attack_task` 里模式被**硬编码成 MIXED**，`mode` 命令对 `start` **完全无效**；`start` 又只认 `sel` 列表（不认 `t24/t5`）。UI 照 README 做会"看着对但不生效" | [attack.c](../esp32-c5/main/attack.c)、[cli.c](../esp32-c5/main/cli.c) |

---

## 1. 圆形屏硬件事实

### 1.1 型号 / 别名 / 版本

| 项 | 值 | 来源 |
|---|---|---|
| 官方名 | Seeed Studio Round Display for XIAO | [产品页](https://www.seeedstudio.com/Seeed-Studio-Round-Display-for-XIAO-p-5638.html) |
| 常见别名 | XIAO Round Display / Round Display for XIAO / 圆形显示屏扩展板 | Wiki 标题 / 中文 Wiki |
| SKU | **104030087**（见产品页图片文件名 `1-104030087-...jpg` 与认证 PDF 命名） | 同上 |
| 版本 | v1.0（2023-01-29）、**v1.1（2023-04-07，增加 KE 2 位拨码开关，可释放 A0/D6）** | [Wiki 版本表](https://wiki.seeedstudio.com/get_start_round_display/#introduction) |
| 尺寸 | 39mm（v1.0 Wiki）/ 43mm（产品页新版）盘形 | 同上 |
| 适配 | "Highly compatible with all XIAO series"，XIAO 直接对插，无需焊接 | Wiki |

> 说明：市面上还有较新的 "XIAO Display" 类产品（如 1.47" 系列），**不是**本文这块 1.28" 圆屏，引脚完全不同，不要混用资料。

### 1.2 显示部分

| 项 | 值 | 来源 |
|---|---|---|
| 驱动 IC | **GC9A01**（Seeed_GFX 里 `BOARD_SCREEN_COMBO 501` 注释即 `Round Display for Seeed Studio XIAO (GC9A01)`） | [Wiki Demo1](https://wiki.seeedstudio.com/get_start_round_display/#demo-1-arduino-life---how-to-use-seeed_gfx-library-on-round-display)、[AnandTech/Adafruit 报道](https://blog.adafruit.com/?p=579171) |
| 分辨率 | 240 × 240 | 产品页规格 |
| 色深 | 65K（RGB565，16bit） | 产品页规格 |
| 面板 | 1.28" a-Si TFT（模组 datasheet: GJX0128A4-15HY） | Wiki 资源区 |
| 接口 | SPI（4 线：SCK/MOSI/CS/DC，**不用 MISO**，无独立 RST 网络） | 官方库源码 |
| 库用 SPI 时钟 | Arduino_GFX 分支 `SPI_FREQ 20000000`（20MHz 起步） | 官方库源码 |

**官方库里的实际引脚常量**（这是最权威的软件事实，比 Wiki 表格可靠）：

```c
// Seeed_Arduino_RoundDisplay/src/lv_xiao_round_screen.h
#define TOUCH_INT D7
#ifndef XIAO_BL
#define XIAO_BL   D6
#endif
#define XIAO_DC   D3
#define XIAO_CS   D1
...
Arduino_DataBus *bus = new Arduino_ESP32SPI(XIAO_DC, XIAO_CS, SCK, MOSI, MISO, FSPI);
Arduino_GFX *gfx = new Arduino_GC9A01(bus, -1, screen_rotation, true);  // ← RST 传 -1
```

来源：[lv_xiao_round_screen.h](https://github.com/Seeed-Studio/Seeed_Arduino_RoundDisplay/blob/main/src/lv_xiao_round_screen.h)

→ 关键点：**屏没有独立的 RST 引脚**（GC9A01 的 `-1` 表示不使用 RST GPIO，靠板上复位/上电 RC）。这意味着 ESP-IDF 里 `esp_lcd_panel_dev_config_t.reset_gpio_num = -1`，且 `esp_lcd_panel_reset()` 是空操作；若上电后花屏/白屏，需要在 init 序列里补一条软复位命令 `0x01`。

### 1.3 触摸部分（本调研里最大的不确定项）

| 项 | 事实 | 来源 |
|---|---|---|
| 官方驱动用的 IC | **CHSC6X**：`#define CHSC6X_I2C_ID 0x2e`，读 5 字节，`temp[0]==0x01` 表示按下，`x=temp[2]`、`y=temp[4]`（**8 位坐标**） | [官方库源码](https://github.com/Seeed-Studio/Seeed_Arduino_RoundDisplay/blob/main/src/lv_xiao_round_screen.h) |
| 第三方 ESP-IDF 驱动 | 同款屏的第三方组件写 **CST816S**，并说"Add custom cst816s driver for xiao round display" | [bienxanh1901/xiao_round_display v2.0.0](https://components.espressif.com/components/bienxanh1901/xiao_round_display) |
| 社区实证（S3） | 论坛帖子里的 LVGL 触摸初始化写的是 `Touch_CHSC6X_touch_instance`、`cfg.i2c_addr = 0x2e` | [Seeed 论坛](https://forum.seeedstudio.com/t/xiao-round-display-esp32s3/295364/9) |
| ESPHome | `chsc6x` 组件文档明确写"used in the Seeed Studio Round Display for XIAO" | [ESPHome chsc6x](https://esphome.io/components/touchscreen/chsc6x.html) |
| I2C 引脚 | **D4 = SDA，D5 = SCL**（与 RTC 同一条总线） | [Wiki 硬件使用](https://wiki.seeedstudio.com/seeedstudio_round_display_usage/) |
| INT | **D7**，低电平有效，开漏；官方库 `pinMode(TOUCH_INT, INPUT_PULLUP)`，`digitalRead()==LOW` 判定按下 | 官方库源码 |
| RST | **未见独立 TP_RST 网络**（官方库不做触摸复位；Wiki 引脚表也没有）。**未证实**是否接 XIAO 的 RESET | 官方库 + Wiki 表 |

**结论（对实现的影响）**：
- 不能盲写驱动。**先做 I2C 扫描**：0x15 → CST816S 系（用 `espressif/esp_lcd_touch_cst816s`）；0x2E → CHSC6X（自写轮询，官方无组件）。
- CHSC6X 只有 8 位坐标（0–255 映射到 240px），理论精度 ≈1px/单位，够点按钮（按钮最小 40×40），不适合精细绘图。
- 因为 INT 是开漏、依赖上拉：软件必须 `INPUT_PULLUP`（或外部上拉），否则浮空会产生幽灵触摸。

### 1.4 板上其他外设（都会占用/共享引脚）

| 外设 | 型号/规格 | 占用引脚 | 与显示/触摸冲突？ |
|---|---|---|---|
| RTC | **PCF8563(T)** + CR927 电池座 | D4/D5（I2C，与触摸共用总线） | 不冲突（不同地址），但**总线共享**：RTC 挂死会拖住触摸 |
| TF 卡槽 | microSD，≤32GB，FAT32 | **CS=D2**，SCK=D8，MISO=D9，MOSI=D10 | **与 LCD 共用 SPI 总线**（不同 CS），不用卡就不冲突 |
| 电池电压检测 | 分压 + ADC | **D0/A0**（KE 开关 ON 时） | 不冲突，但 D0 被占 |
| 背光 | 由 **D6** 驱动（KE=ON 时） | D6 | 不冲突 |
| 充电 | ETA3410 / 充电 IC，~485mA，JST1.25 3.7V | — | 无 |
| KE 2 位拨码开关（v1.1） | 决定 "A0/D6 给板上用" 还是 "释放给用户" | — | **KE 必须拨到 ON 侧**，否则背光不亮、电池检测不通 |

来源：[Wiki 硬件使用 - 电路设计](https://wiki.seeedstudio.com/seeedstudio_round_display_usage/)、[产品页规格](https://www.seeedstudio.com/Seeed-Studio-Round-Display-for-XIAO-p-5638.html)、[v1.1 原理图 PDF](https://files.seeedstudio.com/wiki/round_display_for_xiao/SeeedStudio_Round_Display_for_XIAO_v1.1_SCH_230407.pdf)

> Wiki 的引脚表把 LCD 的 DC/CS 和触摸的 INT/BL 列在同一张表里（中文表格列有错位），以 1.2/1.3 的库源码为准。

### 1.5 供电与电平

- 逻辑电平 **3.3V**（屏、触摸、RTC、SD 全部 3V3）。XIAO C5 的 `3V3` 引脚是**输出**，给扩展板供电。
- 整板取电：USB Type-C 5V @ ~35mA；或圆屏自带电池 3.7V @ ~37mA（此时圆屏的充电 IC 给电池充电，并经板上开关给 XIAO 供电）。
- 圆屏有反接保护，但官方明确不建议长期反插。
- 背光是 LED + 驱动管，**可以用 LEDC 在 D6 上 PWM 调光**（若驱动级是开关管/BJT，PWM 有效；**未证实**具体器件）。
- **未证实**：XIAO C5 的 3V3 LDO 余量是否够"屏背光全亮 + WiFi 发射峰值"。建议实测 3V3 纹波；保守做法是背光不要 100% 常亮。

### 1.6 圆形屏 → XIAO → C5 GPIO 对照（核心表）

| 功能 | 圆屏网络 | XIAO 脚 | C5 GPIO | C5 特殊属性 | 备注 |
|---|---|---|---|---|---|
| LCD SCLK | SCK | D8 | **GPIO8** | — | SPI2(FSPI)，与 TF 卡共用 |
| LCD MOSI | MOSI | D10 | **GPIO10** | — | 与 TF 卡共用 |
| LCD CS | CS | D1 | **GPIO0** | 非 strapping；ALT `LP_UART_DTRN` | 空闲高=未选中；CMake 里别开 LP_UART |
| LCD DC | DC | D3 | **GPIO7** | **strapping：JTAG 信号源选择；无内部上下拉** | 上电瞬间浮空（见 3.2/6.6） |
| LCD RST | 无 | — | — | — | 官方库传 `-1` |
| LCD 背光 | BL | D6 | **GPIO11** | 默认 `UART0 TX`（本项目控制台在 USB-JTAG，故空闲） | KE=ON 才连；可 PWM |
| TP SDA | SDA | D4 | **GPIO23** | — | 触摸 + RTC 共用 |
| TP SCL | SCL | D5 | **GPIO24** | — | 同上 |
| TP INT | TP_INT | D7 | **GPIO12** | 默认 `UART0 RX`（同上，空闲） | 低有效，需上拉 |
| TP RST | 无 | — | — | — | **未证实** |
| SD CS | CS | D2 | **GPIO25** | **strapping，默认浮空** | 不用卡则悬空 |
| SD MISO | MISO | D9 | **GPIO9** | — | LCD 不用 MISO，只有 SD 用 |
| 电池 ADC | A0 | D0 | **GPIO1** | `ADC1_CH0`、`LP_GPIO1` | KE=ON 时分压进 ADC |

→ 11 个 header GPIO **一个不剩**。想再挂东西只能用 BOOT 键（GPIO28）或背面的 JTAG 焊盘（GPIO2/3/4/5）。

---

## 2. XIAO ESP32-C5 引脚真相

### 2.1 D0 ~ D10 → GPIO（三来源交叉核对）

来源 A：[XIAO ESP32-C5 Wiki Pin Map](https://wiki.seeedstudio.com/xiao_esp32c5_getting_started/)（官方表格）
来源 B：[arduino-esp32 `variants/XIAO_ESP32C5/pins_arduino.h` v3.3.4](https://github.com/espressif/arduino-esp32/blob/3.3.4/variants/XIAO_ESP32C5/pins_arduino.h)
来源 C：[ESP-IDF v5.5.1 C5 GPIO 文档](https://docs.espressif.com/projects/esp-idf/en/v5.5.1/esp32c5/api-reference/peripherals/gpio.html)（29 个 GPIO，标注 strapping/USB-JTAG/SPI0-1）

| XIAO | GPIO | 模拟功能 | 官方"Alternate" | strapping? | pins_arduino.h |
|---|---|---|---|---|---|
| D0 | **1** | ADC1_CH0 / LP_GPIO1 | LP_UART_DSRN | 否 | `D0 = 1` |
| D1 | **0** | — / LP_GPIO0 | LP_UART_DTRN | 否 | `D1 = 0` |
| D2 | **25** | — | — | **是**（默认浮空） | `D2 = 25` |
| D3 | **7** | — | SDIO_DATA1 | **是**（JTAG 源选择） | `D3 = 7` |
| D4 | **23** | — | — | 否 | `D4 = 23` |
| D5 | **24** | — | — | 否 | `D5 = 24` |
| D6 | **11** | — | UART0 TX | 否 | `D6 = 11` |
| D7 | **12** | — | UART0 RX | 否 | `D7 = 12` |
| D8 | **8** | — | SPI SCK | 否 | `D8 = 8` |
| D9 | **9** | — | SPI MISO | 否 | `D9 = 9` |
| D10 | **10** | — | SPI MOSI | 否 | `D10 = 10` |

补充（不在 header 上，但设计时必须知道）：

| 名称 | GPIO | 说明 |
|---|---|---|
| MTMS / MTDI / MTCK / MTDO | **2 / 3 / 4 / 5** | 背面 JTAG 焊盘；GPIO2 也是 strapping |
| ADC_BAT | 6 | XIAO 自己的电池检测 |
| ADC_CRL | 26 | 电池检测使能 |
| USER_LED | 27 | **strapping**（默认上拉=1），`led.c` 已用 |
| BOOT | 28 | **strapping**（默认上拉=1），boot 键 |
| USB D+/D− | 13 / 14 | "USB-JTAG"，**不在 header 上**，圆屏不碰 → 烧写通道安全 |
| Flash/PSRAM | 16–22 | 不是 GPIO 可用 |

**对仓库文档的纠错**（后面建议单独提 PR，本次不改）：[specs.md](../specs.md) 第 55–60 行把 D1/D2/D3 的 GPIO 留空并写"ADC capable"——C5 上 GPIO0/25/7 **都无 ADC**（ADC 只有 GPIO1–GPIO6）。D3 = GPIO7，不是 ADC。

### 2.2 C5 的 strapping 引脚（本次调研的关键）

ESP-IDF 官方列表：**GPIO2、GPIO7、GPIO25、GPIO27、GPIO28** 是 strapping 引脚。[来源](https://docs.espressif.com/projects/esp-idf/en/v5.5.1/esp32c5/api-reference/peripherals/gpio.html)

| GPIO | 用途 | 默认 | 与圆屏的关系 |
|---|---|---|---|
| GPIO27 | 与 GPIO28 共同决定**启动模式**；还参与 ROM 打印控制 | 上拉=1 | USER_LED，不在 header，**无冲突** |
| GPIO28 | 同上（boot 模式） | 上拉=1 | BOOT 键，不在 header，**无冲突** |
| GPIO7 | 启动早期**控制 JTAG 信号源**（配合 `EFUSE_DIS_PAD_JTAG` / `EFUSE_DIS_USB_JTAG` / `EFUSE_JTAG_SEL_ENABLE`）；**该脚没有内部上下拉，strapping 值必须由外部电路给定，不能高阻** | 浮空 | **= D3 = LCD_DC** ← 唯一需要警惕的冲突候选 |
| GPIO25 | 与 MTDI(GPIO3) 一起决定信号采样/驱动时钟边沿（TRM "strapping pins GPIO25 and MTDI…"）；默认浮空 | 浮空 | **= D2 = TF 卡 CS** |
| GPIO2 | strapping（同时是 pad JTAG MTMS） | — | 不在 header，无冲突 |

来源：[C5 TRM](https://www.espressif.com/sites/default/files/documentation/esp32-c5_technical_reference_manual_en.pdf) §8.2.5 "JTAG Signal Source Control"；[ESP32-C5-WROOM-1 数据手册（中文）](https://www.espressif.com.cn/sites/default/files/documentation/esp32-c5-wroom-1_wroom-1u_datasheet_cn.pdf)（"在系统启动早期阶段，GPIO7 可用于控制 JTAG 信号源。该管脚没有内部上下拉电阻，strapping 的值必须由不处于高阻抗状态的外部电路控制"）。

**风险定量**：默认 eFuse 配置下 `JTAG_SEL_ENABLE=0`，GPIO7 的 strapping **被忽略**，JTAG 默认走内置 USB-Serial-JTAG → 本项目"用 OpenOCD 走内置 JTAG 烧写、CDC 留给 CLI"的流程不受影响。只有 eFuse 被烧过（本仓库代码/脚本都没有烧 eFuse）才会让 GPIO7 真正选源。所以这是"需实测 + 可加固"，**不是**阻断项。

---

## 3. 硬件兼容性结论

### 3.1 能不能直插？

**机械**：能。XIAO 系列 14 pin 单排、同一定义，圆屏背面就是为 XIAO 做的母座（注意 Type-C 朝外、别反插）。
**电气**：能。圆屏全部 3V3 逻辑，XIAO C5 的 11 个 header GPIO 全部可用，D0 有 ADC 可读电池。
**引脚**：**11/11 全占用，但没有一个是"不可用"的**——GPIO13/14(USB)、GPIO16–22(Flash/PSRAM)、GPIO27/28(LED/BOOT)、GPIO6/26(电池) 都不在 header 上。

**结论：直插可用，不需要改线。** 但下面三点必须先实测确认，否则可能出现"能亮屏但触摸没反应 / 偶尔下载模式 / 烧写不进"。

### 3.2 三个必须实测的点

1. **D3(GPIO7) 的 strapping 电平**：屏的 DC 网络在 XIAO 上电瞬间是高阻。默认 eFuse 下无害；但要确认这块屏/这块 XIAO 的组合在 **20 次冷启动 + 20 次 OpenOCD 连接**下都稳定。若不稳定 → 加 100kΩ 下拉到 GND（DC 空闲为低=命令态，对显示无害）。
2. **D2(GPIO25) 是否被外部固定**：TF 卡 CS 一般板上有上拉（SD 规范要求），但需实测。不影响启动模式，只影响 SDIO 采样边沿 strapping。
3. **触摸 IC 到底是哪颗**：I2C 扫 0x15 / 0x2E。决定整个触摸软件路线（第 4.4 节）。

### 3.3 万一冲突的改线方案

| 场景 | 现象 | 方案 |
|---|---|---|
| D3 浮空导致 USB-JTAG/启动不稳 | 偶发连不上 OpenOCD、偶发进下载模式 | ① 100kΩ 下拉到 GND（首选，成本最低）；② 把 DC 改飞到背面 JTAG 焊盘 GPIO4/5，软件改 DC 号（代价：永久占用 pad JTAG） |
| D2 浮空影响 SD 或需要装卡 | SD 挂载失败 | 10kΩ 上拉到 3V3；或软件里把 GPIO25 配成输出高 |
| 完全不用 TF 卡 | — | 软件不初始化 SD 即可；实在担心可把 D2 网络贴绝缘胶带（不推荐，难恢复） |
| 需要第二个物理按键 | 只有 BOOT 一个键 | 用 GPIO28（BOOT）做兜底输入；不要动 GPIO6/26（XIAO 电池电路） |
| 触摸是 CHSC6X 而非 CST816S | CST816S 组件初始化失败 | **不改线**，只换软件（自写轮询 / `espp/chsc6x`） |
| 背光要能真正熄灭 | KE 拨到 OFF 时背光常亮/不亮 | v1.1：KE=ON + LEDC 调 0%；v1.0（无 KE）：只能软件 PWM |

---

## 4. ESP-IDF 软件栈建议（IDF v5.5.1 / esp32c5）

### 4.1 组件清单（版本 + 兼容性）

| 组件 | 建议版本 | 声明要求 | C5 支持 | 说明 |
|---|---|---|---|---|
| `espressif/esp_lcd_gc9a01` | `^2.0.4` | `idf >= 5.2`、`cmake_utilities 0.*` | 注册页写 "Supports all targets"；纯 SPI 面板驱动，不依赖芯片专有外设 | [注册页](https://components.espressif.com/components/espressif/esp_lcd_gc9a01)、[idf_component.yml](https://raw.githubusercontent.com/espressif/esp-bsp/master/components/lcd/esp_lcd_gc9a01/idf_component.yml) |
| `espressif/esp_lcd_touch_cst816s` | `^1.1.2` | 自动带 `esp_lcd_touch` | "Supports all targets" | 只在确认是 CST816S 时用；必要时开 `CONFIG_ESP_LCD_TOUCH_CST816S_DISABLE_READ_ID=y`（该芯片"只在触摸事件后应答 I2C"，读 ID 会让初始化挂） |
| `espressif/esp_lcd_touch_chsc6x` | **不存在** | — | — | 官方无此组件，需自写或第三方 |
| `espp/chsc6x` | `1.4.8`（可选） | C++ 组件 | "Supports all targets"，**自带示例就是"用在 Seeed Round Display 上"** | 想省事可直接用；代价是引入 C++/espp 风格依赖 |
| `espressif/esp_lvgl_port` | `^2.9.0` | `idf >= 5.2`、`lvgl >=8,<10` | "Supports all targets" | 管 LVGL 任务/锁/flush/触摸 indev |
| `lvgl/lvgl` | `^9.2`（可用到 9.6） | — | 纯 C | 见 4.2 |

IDF 侧能力已有官方背书：`esp-idf/examples/peripherals/lcd/spi_lcd_touch` 的 Supported Targets **包含 ESP32-C5**，且该例程就是用 GC9A01/ILI9341 + 触摸组件搭起来的（[例程](https://github.com/espressif/esp-idf/tree/v5.5.1/examples/peripherals/lcd/spi_lcd_touch)）。

`esp32-c5/main/idf_component.yml` 建议追加（**现在不改**）：

```yaml
dependencies:
  idf: ">=5.4.0"
  espressif/esp_lcd_gc9a01: "^2.0.4"
  espressif/esp_lcd_touch_cst816s: "^1.1.2"   # 仅当实测为 CST816S
  espressif/esp_lvgl_port: "^2.9.0"
  lvgl/lvgl: "^9.2"
```

拉组件会生成 `managed_components/` 并改写 `dependencies.lock`，需要 `idf.py reconfigure`；首次构建要联网。

### 4.2 架构选择：LVGL 9 + esp_lvgl_port（推荐）还是裸 esp_lcd 自绘

**推荐 LVGL 9 + esp_lvgl_port**，理由：

1. 需要 4 个页面 + 可滚动列表 + 点击/长按/滑动，自绘等于自己写控件、点击命中、滚动惯性、字体渲染——工作量远大于收益。
2. 中文/SSID 显示需要字体引擎，LVGL 有现成的 `lv_font_*` 与 `lv_font_conv` 工作流；裸 esp_lcd 只能手写点阵。
3. 局部刷新（dirty area）由 LVGL 负责，天然满足"脏矩形/局部刷新"，不用自己做。
4. `esp_lvgl_port` 已经把"独立任务 + 互斥锁 + flush 回调 + 触摸 indev + 休眠节能"打包好，接 `esp_lcd` 只需填 `lvgl_port_display_cfg_t`。
5. 社区/官方例子最多（C5 也在 `spi_lcd_touch` 例程目标里），出问题好查。

**备选**：
- B1：`esp_lcd` + 自绘（只画一屏状态：AP 数、攻击中、包数）。适合"最小可用"，代码 ~400 行，但**做不了列表和中文**。如果最终目标是"能看能点"，别选它。
- B2：LVGL 8（`lvgl/lvgl ^8`）。生态兼容 esp_lvgl_port，但没必要，9 的 API 更干净。
- B3：无屏兜底：现有 LED（GPIO27）节奏 + BOOT 键短按/长按做模式机。可作为"屏没点亮前的降级路径"，成本极低，建议**并行实现**。

### 4.3 内存 / 缓冲 / 任务 / 优先级

屏幕 240×240 RGB565：整帧 = 240×240×2 = **115,200 B**。SPI 40MHz 传整帧 ≈ 23ms（≈43fps 上限），80MHz ≈ 11.5ms。

| 方案 | 缓冲 | 占用 | 适用 |
|---|---|---|---|
| A（推荐） | 双 partial buffer 240×40 | 2 × 19,200 = **38.4KB**，Internal + DMA | 内部 SRAM 紧张但够用，flush 走 DMA |
| B | 整帧放 PSRAM + `trans_size` 小块在 SRAM | 115KB PSRAM + ~19KB SRAM | 想开 `full_refresh`/动画 |
| C | 单 buffer 240×20 | 9.6KB | 极省内存，刷新慢、易撕裂 |

关键 sdkconfig（**现在不改，写在这里供后续实施**）：

```ini
# Flash（现状是 2MB，必须改，见 4.5）
CONFIG_ESPTOOLPY_FLASHSIZE_8MB=y
CONFIG_ESPTOOLPY_FLASHMODE_QIO=y
CONFIG_ESPTOOLPY_FLASHFREQ_80M=y

# PSRAM（XIAO C5 板载 8MB；IDF 5.5.1 的 esp32c5 只支持 Quad，40/80MHz）
CONFIG_SPIRAM=y
CONFIG_SPIRAM_MODE_QUAD=y
CONFIG_SPIRAM_SPEED_80M=y
CONFIG_SPIRAM_USE_MALLOC=y
CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=16384
CONFIG_SPIRAM_IGNORE_NOTFOUND=y      # 前期 bring-up 期建议开，PSRAM 不识别也能启动

# LVGL
CONFIG_LV_COLOR_DEPTH_16=y
CONFIG_LV_MEM_SIZE_KILOBYTES=48
CONFIG_LV_FONT_MONTSERRAT_14=y
CONFIG_LV_FONT_MONTSERRAT_16=y
CONFIG_LV_USE_PERF_MONITOR=y         # 调优期开
```

> PSRAM 的 Kconfig 只有在 `main` 的 `PRIV_REQUIRES` 里加了 `esp_psram` 才会出现（[官方文档](https://docs.espressif.com/projects/esp-idf/en/v5.5.1/esp32c5/api-guides/external-ram.html)）。本地 IDF v5.5.1 核对：`components/esp_psram/esp32c5/Kconfig.spiram` 只提供 **Quad 模式**、**40M/80M** 两档速率，默认 `SPIRAM=n`、`SPIRAM_SPEED_40M`。板子是 8MB PSRAM（[Wiki 规格表](https://wiki.seeedstudio.com/xiao_esp32c5_getting_started/)），但 IDF 只保证 Espressif 自家 PSRAM 芯片；**首次开启必须看启动日志确认实际容量**。

任务与优先级（C5 单核，"affinity" 无意义）：

| 任务 | 优先级 | 栈 | 来源/建议 |
|---|---|---|---|
| `ser_rx` / `ser_tx` | **8** | 4096 / 2048 | 现有（[transport_serial.c](../esp32-c5/main/transport_serial.c:83)） |
| `app_main` | 5 | 默认 | 现有 |
| **`ui_worker`（新）** | **4** | 4096 | 跑 scan/sniff 这类阻塞命令，绝不放进 LVGL 任务 |
| `attack` / `nuke` | **3** | 8192 | 现有（[attack.c](../esp32-c5/main/attack.c:296)） |
| **LVGL 任务** | **2**（esp_lvgl_port 默认是 **4**，要改低） | 7168 | 默认 4 会抢在 attack(3) 前面，刷新抖动会打乱发包节奏 |
| `led` | 1 | 2048 | 现有 |

`esp_lvgl_port` 的默认值来自 `ESP_LVGL_PORT_INIT_CONFIG()`：`task_priority=4, task_stack=7168, timer_period_ms=5`（[源码头文件](https://github.com/espressif/esp-bsp/blob/master/components/esp_lvgl_port/include/esp_lvgl_port.h)）——**必须覆盖优先级**。

与扫描/攻击并发的注意点：

- 任何 LVGL API 调用必须 `lvgl_port_lock(0) / lvgl_port_unlock()`，包括从 `ui_worker` 更新列表时。
- **扫描和攻击不能同时做**：`wifi_ctrl_scan()` 是 `esp_wifi_scan_start(&cfg, true)` 阻塞式全信道扫描（[wifi_ctrl.c](../esp32-c5/main/wifi_ctrl.c:45)），会把射频从攻击信道扯走。UI 状态机要禁止这种组合。
- `sniffer_run()` / `sniffer_sweep()` 同样是长时间阻塞（`dev scan` 默认 13s，[cli.c](../esp32-c5/main/cli.c:240)），期间信道在跳，UI 必须显示"忙"且屏蔽其它动作。
- 每次 scan 结束后 `targets_set_aps()` 会**清空 sel 列表**（[targets.c](../esp32-c5/main/targets.c:48)），UI 上"已选 N 个"要跟着归零——这是设计约束，不是 bug。
- PSRAM 与 WiFi 共存没问题（PSRAM 挂在 SPI0/1 上，与射频无关）；唯一硬限制是"关 cache 时不能摸 PSRAM"（flash 写/擦期间），LVGL 缓冲放 PSRAM 时不要在写 flash 的同时刷新。

### 4.4 触摸驱动：三条路

| 路线 | 前提 | 工作量 | 评价 |
|---|---|---|---|
| **A. `esp_lcd_touch_cst816s`** | 实测 0x15 有应答 | 最少（只填 config） | 首选。注意加 `DISABLE_READ_ID`，否则初始化可能挂 |
| **B. 自写 CHSC6X 轮询（推荐给 0x2E）** | 实测 0x2E | ~120 行：`i2c_master_transmit_receive()` 读 5 字节 → `buf[0]==0x01` 判按下，`x=buf[2], y=buf[4]`，写进 `lv_indev_data_t` | 最少依赖、最可控；坐标 8 位要按 `x*240/255` 缩放 |
| **C. `espp/chsc6x` 1.4.8** | 0x2E | 最少代码但引入 C++/espp 依赖 | 想快就用，注意与 `esp_lcd_touch` 的接口是否一致 |

CHSC6X 轮询骨架（伪代码，供后续实现参考）：

```c
static bool tp_read(uint16_t *x, uint16_t *y) {
    uint8_t b[5];
    if (gpio_get_level(PIN_TP_INT) != 0) return false;       // 低有效
    if (i2c_read(PIN_TP_I2C_ADDR, b, 5) != ESP_OK) return false;  // 0x2E
    if (b[0] != 0x01) return false;
    *x = (uint16_t)b[2] * 240 / 255;
    *y = (uint16_t)b[4] * 240 / 255;
    return true;
}
```

INT 必须 `INPUT_PULLUP`；建议用 GPIO ISR 唤醒（`lvgl_port_task_wake(LVGL_PORT_EVENT_TOUCH, NULL)`），这样可以把 `task_max_sleep_ms` 调大省电。

### 4.5 分区表 / Flash：必须改

现状（[partitions.csv](../esp32-c5/partitions.csv)、[sdkconfig.defaults](../esp32-c5/sdkconfig.defaults)）：

```csv
nvs,      data, nvs,     0x9000,   0x6000,
phy_init, data, phy,     0xf000,   0x1000,
factory,  app,  factory, 0x10000,  0x1F0000,     # ≈ 1.94 MB
```

```ini
CONFIG_ESPTOOLPY_FLASHSIZE_2MB=y    # ← 实际芯片是 8MB，这里被限死在 2MB
```

C5 的二级 bootloader 在 **0x2000**（本地 IDF v5.5.1 `components/bootloader/Kconfig.projbuild` 核对），分区表默认 0x8000，所以现在这套偏移是自洽的——**但 2MB 把可扩展空间锁死了**：分区表不能超过配置的 flash 大小。

体积估算（未编译，待实测）：

| 项 | 估算 |
|---|---|
| 现有 app（WiFi + 协议栈 + 业务） | ~0.9–1.1 MB |
| LVGL 9 核心 + Montserrat 14/16 | +250–400 KB |
| esp_lcd / gc9a01 / touch | +30–50 KB |
| `lv_font_simsun_16_cjk`（仅 1000 常用字） | +250–400 KB |
| 合计 | **≈1.5–1.9 MB** → 撞 1.94MB 上限 |

**建议**：改 8MB flash，app 给 4MB，余下 4MB 做 `storage`（字体/图片/日志，SPIFFS/FAT 均可）。

```csv
# Name,   Type, SubType, Offset,   Size, Flags
nvs,      data, nvs,     0x9000,   0x6000,
phy_init, data, phy,     0xF000,   0x1000,
factory,  app,  factory, 0x10000,  0x3F0000,   # 4 MB - 64 KB
storage,  data, spiffs,  0x400000, 0x400000,   # 4 MB
```

配套改动：
1. `CONFIG_ESPTOOLPY_FLASHSIZE_8MB=y`（否则分区表越界，构建期就报错）；
2. **必须 `./flash.sh --full`** 重刷 bootloader + 分区表，只刷 app 会因分区表不匹配而启动失败；
3. 顺手把 `DIO/40M` 改 `QIO/80M`（现在这组参数配 8MB flash + PSRAM 偏保守）；
4. `patched_libnet80211.a` 与本次改动无关，但**每次 IDF 升级/重装后都要重新覆盖**（README 已有说明）。

> 不加 UI 也能先把 flash 改对：这是低风险、可独立验证的一步，建议第一个做。

---

## 5. 简易 UI 方案（产品级草图）

> **落地说明（2026-11）**：实际实现按 [PLAN-001](plans/PLAN-001-抽取平台无关绘图层-gfx_ca.md) 走了
> 「主页 + 网络列表 + 设置」三页 + 手机式手势（上下滑动带惯性、左右边缘内滑返回）路线，
> 与下面这份调研草案（4 屏、点按翻页）不同。现行交互与版式见
> 构建与烧录见根目录 [`README.md`](../README.md)。本节保留为调研记录。

### 5.1 屏幕流

```
      ┌─────────────────────────┐
      │  [1] 主菜单             │  圆屏 240×240，可用区 ≈ 200×200
      │   ○ Scan                │  4 行 × 44px
      │   ○ Targets (N)         │
      │   ○ Attack              │
      │   ○ Status              │
      └───────────┬─────────────┘
                  │ tap
   ┌──────────────┴───────────────┐
   │ [2] 扫描结果（可滚动）        │  标题行: "APs 23  sel 2"
   │  ▸ MyWiFi    -42  ch6  2.4G  │  每行: SSID / RSSI / ch / band
   │  ▸ Cafe5G    -61  ch36  5G   │  tap=切换选中(sel)，长按=详情
   │  ▸ ...                       │  右滑=返回
   └──────────────┬───────────────┘
                  │ tap「Attack」
   ┌──────────────┴───────────────┐
   │ [3] 攻击控制                 │  "已选 2 AP" / "mode: mixed(固定)"
   │  时长: 10s 30s 60s ∞         │  单选按钮组
   │  [ START ]  [ STOP ]         │  STOP 在运行中高亮
   │  [ nuke(全部AP) ]            │  危险操作，需长按确认
   └──────────────┬───────────────┘
                  │ 运行中自动跳转
   ┌──────────────┴───────────────┐
   │ [4] 状态                     │  2Hz 刷新
   │  running  mm:ss              │  elapsed
   │  pkts 12,345   pps 812       │  ← 需要新增 getter
   │  aps 2   ch 6 / 36           │
   └──────────────────────────────┘
```

### 5.2 触摸手势映射

| 手势 | LVGL 事件 | 行为 |
|---|---|---|
| 单击 | `LV_EVENT_CLICKED` | 选中/进入/按下按钮 |
| 长按 ≥600ms | `LV_EVENT_LONG_PRESSED` | 返回上一屏；在 Attack 屏 = 强制 STOP（安全兜底） |
| 上下滑动 | 列表原生 `LV_EVENT_SCROLL` | 列表滚动（不要自己实现） |
| 左右滑动 | `LV_EVENT_GESTURE` + `lv_indev_get_gesture_dir()` | 右滑=返回，左滑=进下一页 |
| 无触摸兜底 | BOOT 键 GPIO28 | 短按=下一个选项，长按=确认/停止 |

注意：CHSC6X 只有单点 + 8 位坐标，**不要设计双指/精细拖动**。按钮最小 44×44 像素（圆屏边缘还要按圆形裁切，`lvgl_port_display_cfg_t.rounder_cb` 可以把四角涂黑）。

### 5.3 每屏 → 现有代码的精确映射

| UI 动作 | 现有 CLI 命令 | cli.c 位置 | 实际调用 | 备注 |
|---|---|---|---|---|
| 扫描 | `scan` | [cli.c:127](../esp32-c5/main/cli.c:127) | `wifi_ctrl_scan()` | **阻塞 3–6s**，必须 worker 任务 |
| 列表 | `ls` | [cli.c:131](../esp32-c5/main/cli.c:131) | `targets_list_aps()`（只打印） | UI **不要用**，改用 `targets_ap_count()` + `targets_get_ap()` |
| 选择 AP | `sel <i>` | [cli.c:179](../esp32-c5/main/cli.c:179) | `targets_sel_toggle()` / `targets_sel_count()` / `targets_sel_contains()` | `start` 只认这个列表 |
| 设 24G/5G 单目标 | `t24` / `t5` | [cli.c:148](../esp32-c5/main/cli.c:148)、[cli.c:157](../esp32-c5/main/cli.c:157) | `targets_select_24/5()` | 只被 `sniff` 用；对 `start` **无影响** |
| 抓 STA | `sniff <i> <sec>` | [cli.c:139](../esp32-c5/main/cli.c:139) | `sniffer_run(ap.channel, ap.bssid, sec)` | 阻塞 `sec` 秒（UI 建议上限 10–15s，可中断设计要自己做） |
| 设备扫描 | `dev scan [sec]` | [cli.c:239](../esp32-c5/main/cli.c:239) | `sniffer_sweep(sec)` + `targets_list_stas_machine()` | 同样阻塞 |
| 模式 | `mode <m>` | [cli.c:199](../esp32-c5/main/cli.c:199) | `targets_set_mode()` | **对攻击无效**，见 6.3 |
| 开始 | `start [sec]` | [cli.c:213](../esp32-c5/main/cli.c:213) | `attack_start(d)`；`d=0` 表示无限 | sel 为空会直接失败 |
| 核弹 | `nuke [sec]` | [cli.c:219](../esp32-c5/main/cli.c:219) | `attack_nuke_start(d)`；时长夹到 [1,3600] | 对**全部**扫描到的 AP |
| 停止 | `stop` | [cli.c:224](../esp32-c5/main/cli.c:224) | `attack_stop()`（只清标志，任务下一轮退出） | UI 要等 `attack_is_running()==false` |
| 状态 | `status` | [cli.c:228](../esp32-c5/main/cli.c:228) | `attack_print_status()`（只打印） | UI 用不了文本 → 需 getter |
| 重置 | `reset` | [cli.c:250](../esp32-c5/main/cli.c:250) | `esp_restart()` | 长按确认 |

### 5.4 需要新增的最小接口

原则：**UI 直接调既有模块函数，不要解析 `io_log` 文本**（文本是给人看的，格式随时会改）。

```c
/* 1) cli.h：把静态 run_line 暴露出来，供 UI 复用命令解析（可选，用于 reset/acl 这类边缘动作） */
void cli_exec_line(const char *line);   /* 内部加锁，防止与 ser_rx 并发跑命令 */

/* 2) attack.h：状态页需要的数字（现在只有 printf） */
typedef struct {
    bool     running;
    bool     nuke;
    uint32_t elapsed_s;
    uint32_t pkts_total;
    uint32_t pps;
    uint16_t aps;
} attack_stats_t;
void attack_get_stats(attack_stats_t *out);

/* 3) 新增 ui/ 组件（与 main 平级或 main 内子目录） */
typedef enum { UI_CMD_SCAN, UI_CMD_SNIFF, UI_CMD_START, UI_CMD_NUKE, UI_CMD_STOP } ui_cmd_t;
void ui_init(void);                  /* 建队列、建 ui_worker、初始化 lcd+touch+lvgl */
void ui_post(ui_cmd_t cmd, int arg); /* 从 LVGL 任务投递，worker 执行阻塞动作 */
```

设计要点：
- `ui_worker`（优先级 4）是唯一执行阻塞 WiFi 调用的地方；LVGL 任务（优先级 2）只做投递。
- worker 完成后用 `lv_async_call()` 或队列回通知 UI 线程（不要跨任务直接摸 LVGL）。
- `attack_stats_t` 的字段直接从 `attack.c` 的静态变量读（`s_started_us`/`s_pkts_*`/`s_running`/`s_is_nuke`），不需要动攻击逻辑。
- **如果想让"模式选择"真的生效**，需要一行改动：`attack.c:176` 的 `attack_burst_for_ap(&ap, ATTACK_MODE_MIXED)` → `attack_burst_for_ap(&ap, targets_get_mode())`（本次不改，写在这里作为后续可选项/风险项）。

### 5.5 刷新策略（避免攻击时卡顿）

1. **脏矩形**：LVGL 自动按失效区域重绘；只要不调用 `lv_obj_invalidate(screen)` 全屏失效，就只会刷变化的那几行。
2. **状态页限频**：`lv_timer` 200ms（5Hz）够看；攻击期间降到 500ms。不要每帧重建 label，用 `lv_label_set_text_fmt()` 原地改。
3. **列表只在数据版本变化时重建**：`targets_ap_count()` + 一个本地 `uint32_t scan_gen`（每次 scan 后 +1）。滚动中**禁止**重建列表（否则手感全毁）。
4. **flush 用 DMA + `on_color_trans_done` 回调**交给 `esp_lvgl_port` 管；不要在主任务里等 SPI 传完。
5. **攻击期间不做全屏重绘**：`attack` 任务每 AP 只 `vTaskDelay(5ms)`，留给 LVGL 的 CPU 时间很碎；一次 ~20ms 的整帧 SPI 传输 + 重绘会明显拉低 pps。状态页只更新数字（两三个小矩形）。
6. 屏保/熄屏：静止 30s 把背光 LEDC 占空比降到 5%，任意触摸恢复。

---

## 6. 风险与坑（按严重度排序）

### 6.1 【高】分区/Flash 配置：2MB 是死路，改完必须 `--full`
`sdkconfig.defaults` 写 `FLASHSIZE_2MB`，`factory` 1.94MB。加 LVGL + 中文字库很可能超，构建期报 "app partition is too small"。改了分区表但只刷 app（`./flash.sh --no-build`）→ 分区表与固件不一致，**开机就 panic/重启循环**。
→ 处置：先单独做"8MB + 4MB app"这一步并 `--full` 验证（不改 UI 也能验证）。

### 6.2 【高】触摸 IC 型号不确定 → 可能白做一版触摸
官方库是 CHSC6X(0x2E)，第三方 ESP-IDF 组件写 CST816S(0x15)，两者寄存器协议、地址都不同。选错 = 完全没触摸。
→ 处置：**上电第一件事 I2C 扫描**（0x08–0x77）。扫到 0x15 走官方组件，0x2E 走自写轮询。

### 6.3 【高】`mode` 对 `start` 无效；`start` 只认 `sel` 列表
`attack_task` 第 176 行硬编码 `ATTACK_MODE_MIXED`，日志也固定打 `mode=mixed`（[attack.c:155](../esp32-c5/main/attack.c:155)）；`targets_get_mode()` 只在 `status`/`mode` 里用到。
同时 `attack_start()` 检查的是 `targets_sel_count()`（[attack.c:287](../esp32-c5/main/attack.c:287)），不是 `t24/t5`。
→ 后果：照 README 做 UI（"选 t24 → 选模式 → start"）会得到"没选 AP"或"模式永远是 mixed"。UI 必须以 `sel` 为主交互，并把模式标注为"固定 mixed"，或接受一行补丁。

### 6.4 【中高】阻塞调用放错任务 → 触摸卡死/看门狗
`scan`(3–6s)、`sniff`(最长 13s+)、`dev scan`(13s) 都是同步阻塞。如果从 LVGL 任务或 indev 回调里调用，界面直接冻住，用户以为死机。
→ 处置：`ui_worker` 专管；UI 上显示 busy + 允许取消（至少允许返回菜单）。

### 6.5 【中高】CPU/射频竞争：LVGL 默认优先级 4 > attack 3
`esp_lvgl_port` 默认 `task_priority=4`，会插在 attack(3) 前面。屏刷新 + 触摸轮询会把发包节奏打散（尤其整帧 flush 时）。
→ 处置：LVGL 任务降到 2；攻击中限帧；状态页只改数字。

### 6.6 【中】D3 = GPIO7 是 C5 strapping 且无内部上下拉
默认 eFuse 下被忽略（不影响 USB-JTAG 烧写），但属"浮空输入"设计，长期可靠性靠运气；若有人烧了 `JTAG_SEL_ENABLE`，会切到 pad JTAG（而 pad JTAG 的 GPIO2–5 **不在 header 上**，等于没有调试口）。
→ 处置：20 次冷启动 + 20 次 OpenOCD 连接压测；不稳就加 100k 下拉。

### 6.7 【中】PSRAM 默认没开，且 IDF 只保证 Espressif 芯片
现在 `CONFIG_SPIRAM` 缺失 → LVGL 缓冲只能吃内部 SRAM（384KB，WiFi 已占一大块）。而开启后若板载 PSRAM 不是 IDF 支持的型号，默认会**启动即 abort**（`CONFIG_SPIRAM_IGNORE_NOTFOUND=n`）。
→ 处置：bring-up 期先开 `IGNORE_NOTFOUND=y`，看日志确认容量后再关。

### 6.8 【中低】触摸精度只有 8 位，且无 RST
CHSC6X 返回 0–255 的 x/y（240px 屏），理论 1px/单位；INT 需要上拉，否则浮空误触；没有 TP_RST，触摸芯片只能靠系统复位。
→ 处置：按钮 ≥44px；`INPUT_PULLUP`；开机时若触摸无响应，先发软复位/延时再重试初始化。

### 6.9 【中低】中文/字体：内置 CJK 只有 1000 常用字
`lv_font_simsun_16_cjk` 只含 **1000 个最常用汉字 + 部首**（[Zephyr Kconfig 描述](https://docs.zephyrproject.org/2.4.0/reference/kconfig/CONFIG_LVGL_FONT_SIMSUN_16_CJK.html)），SSID 里的生僻字/emoji 会变豆腐块；用 `lv_font_conv` 自己裁子集则要几 MB 的取舍。
→ 处置：UI 文案全英文/数字；SSID 做"非 ASCII 字符替换成 `?`"的降级；真要中文就自己生成 2–3 千字子集并放 `storage` 分区（用 `lv_binfont_create` 运行时加载）。

### 6.10 【低但常见】KE 开关、版本差异、供电
- KE 拨到"数字侧"→ 背光不亮（黑屏），新手最常踩。
- v1.0 没有 KE 开关（A0/D6 直接占用），v1.1 才有；实物丝印要确认。
- 屏 + 背光 + WiFi 峰值同时拉 3V3，LDO 余量未实测；背光别长期 100%。

---

## 7. 仍不确定的点 & 验证方法

| # | 不确定项 | 影响 | 怎么验证 |
|---|---|---|---|
| 1 | 触摸 IC 是 CST816S(0x15) 还是 CHSC6X(0x2E) / 是否按批次混用 | 决定触摸驱动整条路线 | 上电后 I2C 扫描 0x08–0x77；读 0x15 的 chip ID 寄存器对比 CST816S datasheet（0xB4/0xB5） |
| 2 | 是否存在 TP_RST / LCD_RST 网络 | 初始化失败时能否软复位恢复 | 看 [v1.1 SCH](https://files.seeedstudio.com/wiki/round_display_for_xiao/SeeedStudio_Round_Display_for_XIAO_v1.1_SCH_230407.pdf) 第 2 页；或万用表量 XIAO RESET 与屏 RST 是否连通 |
| 3 | D3(GPIO7)、D2(GPIO25) 上有没有外部上下拉 | 冷启动/JTAG 稳定性 | 断电测 D3/D2 对 3V3、GND 的电阻；上电用示波器看复位瞬间电平 |
| 4 | C5 GPIO25 strapping 的精确语义（TRM 只写"与 MTDI 一起决定采样/驱动边沿"） | 是否影响 SD/PSRAM 时序 | 查 TRM §10.2 表格原文；实测装/不装 TF 卡的启动差异 |
| 5 | 板载 PSRAM 是否是 IDF 支持的型号、实际容量 | LVGL 大缓冲能不能用 | 开 `CONFIG_SPIRAM` + `IGNORE_NOTFOUND=y`，启动日志 + `esp_psram_get_size()` |
| 6 | 背光驱动级是否支持 PWM 调光 | 能否调亮度/熄屏 | 先试 LEDC 1kHz 扫占空比，看亮度是否线性 |
| 7 | 实物是 v1.0 还是 v1.1（有无 KE 开关） | 黑屏/电池检测行为 | 看板面丝印与拨码开关位置 |
| 8 | CHSC6X 坐标方向/镜像（官方库靠 `screen_rotation` 转） | 点击错位 | 打点测试：四角各点一次，记录原始 x/y |
| 9 | XIAO C5 3V3 供电余量（背光全亮 + WiFi 峰值） | 掉电重启风险 | 示波器看 3V3 纹波/跌落；或改用圆屏电池供电对比 |
| 10 | 加 LVGL 后 app 实际体积 | 4MB 够不够 | 首次 `idf.py size` 实测（本次未编译） |

---

## 8. 参考链接汇总

**硬件**
- 产品页（SKU 104030087、规格）：https://www.seeedstudio.com/Seeed-Studio-Round-Display-for-XIAO-p-5638.html
- 快速上手 Wiki：https://wiki.seeedstudio.com/get_start_round_display/
- 硬件使用 Wiki（引脚表/KE 开关/电池）：https://wiki.seeedstudio.com/seeedstudio_round_display_usage/
- 官方驱动库源码：https://github.com/Seeed-Studio/Seeed_Arduino_RoundDisplay/blob/main/src/lv_xiao_round_screen.h
- v1.1 原理图：https://files.seeedstudio.com/wiki/round_display_for_xiao/SeeedStudio_Round_Display_for_XIAO_v1.1_SCH_230407.pdf
- XIAO C5 Pin Map：https://wiki.seeedstudio.com/xiao_esp32c5_getting_started/
- XIAO C5 复用说明：https://wiki.seeedstudio.com/xiao_esp32c5_pin_multiplexing/
- arduino-esp32 C5 variant：https://github.com/espressif/arduino-esp32/blob/3.3.4/variants/XIAO_ESP32C5/pins_arduino.h
- OSHW 仓库：https://github.com/Seeed-Studio/OSHW-XIAO-Series

**芯片/IDF**
- C5 GPIO 文档（strapping 列表）：https://docs.espressif.com/projects/esp-idf/en/v5.5.1/esp32c5/api-reference/peripherals/gpio.html
- C5 TRM（§8.2.5 JTAG 源选择）：https://www.espressif.com/sites/default/files/documentation/esp32-c5_technical_reference_manual_en.pdf
- ESP32-C5-WROOM-1 数据手册（中文）：https://www.espressif.com.cn/sites/default/files/documentation/esp32-c5-wroom-1_wroom-1u_datasheet_cn.pdf
- 外部 RAM（PSRAM）指南：https://docs.espressif.com/projects/esp-idf/en/v5.5.1/esp32c5/api-guides/external-ram.html
- SPI LCD + 触摸官方例程（支持 C5）：https://github.com/espressif/esp-idf/tree/v5.5.1/examples/peripherals/lcd/spi_lcd_touch

**组件**
- esp_lcd_gc9a01：https://components.espressif.com/components/espressif/esp_lcd_gc9a01
- esp_lcd_touch_cst816s：https://components.espressif.com/components/espressif/esp_lcd_touch_cst816s
- esp_lvgl_port：https://components.espressif.com/components/espressif/esp_lvgl_port
- lvgl：https://components.espressif.com/components/lvgl/lvgl
- espp/chsc6x（第三方，含圆屏示例）：https://components.espressif.com/components/espp/chsc6x
- bienxanh1901/xiao_round_display（第三方，写 CST816S）：https://components.espressif.com/components/bienxanh1901/xiao_round_display
- ESPHome chsc6x 文档：https://esphome.io/components/touchscreen/chsc6x.html

**其它**
- LVGL 内置 CJK 字体说明：https://docs.zephyrproject.org/2.4.0/reference/kconfig/CONFIG_LVGL_FONT_SIMSUN_16_CJK.html
