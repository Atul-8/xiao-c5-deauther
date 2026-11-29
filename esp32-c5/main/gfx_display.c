/**
 * @file gfx_display.c
 * @brief GC9A01（240x240 RGB565 圆屏）驱动实现：SPI2 + esp_lcd panel_io，条带渲染。
 *
 * 硬件：Seeed XIAO ESP32-C5 + Seeed Round Display for XIAO（GC9A01）。
 *
 * 踩坑点（全部在实机验证过，改代码前先读）：
 *  1. 屏**没有独立 RST 引脚**（模块上 RST 接 XIAO 的复位，驱动侧 RST=-1）。
 *     所以不能用 GPIO 硬复位，只能发 SWRESET(0x01) 软复位；软复位后必须等
 *     150ms，否则控制器还在复位态，后面的初始化命令会被吞掉 → 只剩背光白屏。
 *  2. 参数类命令（COLMOD/MADCTL/...）必须在 SLPOUT(0x11) 之后、且等 120ms。
 *     控制器在 sleep 态会丢弃参数命令，COLMOD 没生效 → RGB565 数据格式错。
 *  3. 这块屏是 IPS 面板，初始化最后必须 INVON(0x21)；Seeed 官方 Arduino_GC9A01
 *     也是 ips=true。不开 INVON 颜色会整体反相。
 *  4. MADCTL 必须是 RGB 顺序（本文件写 0x00）。GC9A01 的 MADCTL.BGR(0x08)
 *     会让 R/B 互换：填 0xF800（红）显示成蓝色。
 *  5. ESP32-C5 的 SPI-DMA **从 PSRAM 取数会静默失败**（DMA 正常结束、不报错、
 *     屏上是白/花屏）。所以像素缓冲必须 MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL；
 *     本驱动直接用内部 DMA RAM，绝不回退到 PSRAM。
 *  6. v6.x 的 esp_lcd 不再提供总线初始化助手：先 spi_bus_initialize(SPI2_HOST)，
 *     再 esp_lcd_new_panel_io_spi()。命令/参数用 tx_param（polling），像素用
 *     tx_color（异步 DMA，完成回调里给信号量收口）。
 *  7. DC = GPIO7 是 ESP32-C5 的 strapping 脚（JTAG 信号源选择）且**没有内部
 *     上下拉**。默认 eFuse 下该 strapping 被忽略，但上电瞬间 DC 网络由屏模块
 *     决定电平；若出现偶发启动异常，可在 DC 上加 100kΩ 下拉到 GND（DC 空闲
 *     低电平 = 命令态，对显示无害）。
 *  8. 面板吃的是 RGB565 **大端**字节流（高字节先出），而 ESP32 内存里 uint16_t
 *     是小端。所以提交 DMA 前统一做一次字节交换，否则红蓝全错。
 */

#include "gfx_display.h"

#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "gfx_display";

/* ------------------------------------------------------------------ */
/* 引脚（XIAO ESP32-C5 排针直插 Round Display）                        */
/* ------------------------------------------------------------------ */
#define GFX_PIN_CS 0     /* D1 */
#define GFX_PIN_DC 7     /* D3，strapping 脚，见文件头第 7 条 */
#define GFX_PIN_BL 11    /* D6，高电平点亮 */
#define GFX_PIN_SCK 8    /* D8 */
#define GFX_PIN_MOSI 10  /* D10 */
#define GFX_PIN_MISO 9   /* D9：屏只写不读，可以不接；接上也只作总线配置 */

/* SPI 时钟：GC9A01 支持到 80MHz，40MHz 是保守值（XIAO 排针走线 + 杜邦线）。 */
#define GFX_SPI_PCLK_HZ (40 * 1000 * 1000)

/* ------------------------------------------------------------------ */
/* GC9A01 命令                                                         */
/* ------------------------------------------------------------------ */
#define GC9A01_SWRESET 0x01
#define GC9A01_SLPOUT 0x11
#define GC9A01_INVON 0x21
#define GC9A01_DISPON 0x29
#define GC9A01_DISPOFF 0x28
#define GC9A01_SLPIN  0x10
#define GC9A01_CASET 0x2A
#define GC9A01_RASET 0x2B
#define GC9A01_RAMWR 0x2C
#define GC9A01_MADCTL 0x36

/* ------------------------------------------------------------------ */
/* 驱动状态                                                            */
/* ------------------------------------------------------------------ */
static esp_lcd_panel_io_handle_t s_io;      /* esp_lcd panel_io 句柄 */
static uint8_t *s_buf[2];                   /* ping-pong 两块条带 DMA 缓冲 */
static SemaphoreHandle_t s_done;            /* tx_color 完成信号（DMA 收口） */
static bool s_pending;                      /* 最近一次 tx_color 是否还在飞 */
static bool s_ready;                        /* 初始化成功且可安全刷新 */
static bool s_bus_inited;                   /* spi_bus_initialize 是否成功 */
static bool s_bl_configured;                /* 背光 GPIO 是否已配置 */

/* ------------------------------------------------------------------ */
/* 小工具                                                              */
/* ------------------------------------------------------------------ */
static void delay_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

static void store_be16(uint8_t *p, int v)
{
    p[0] = (uint8_t)((v >> 8) & 0xFF);
    p[1] = (uint8_t)(v & 0xFF);
}

/* 面板要高字节先出；uint16_t 在内存里是小端，所以按像素交换高低字节 */
static void swap_pixel_bytes(uint16_t *px, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        uint16_t v = px[i];
        px[i] = (uint16_t)((v >> 8) | (v << 8));
    }
}

/*
 * DMA 完成回调（在 SPI ISR 里跑）。
 * 注意：main 的 sdkconfig 打开了 CONFIG_SPI_MASTER_ISR_IN_IRAM，回调加到 IRAM
 * 里更稳（离线和 flash 操作时也不会踩到 cache 缺失）。
 */
static IRAM_ATTR bool on_color_done(esp_lcd_panel_io_handle_t io,
                                    esp_lcd_panel_io_event_data_t *edata,
                                    void *user_ctx)
{
    (void)io;
    (void)edata;
    (void)user_ctx;
    BaseType_t hp_woken = pdFALSE;
    if (s_done != NULL) {
        xSemaphoreGiveFromISR(s_done, &hp_woken);
    }
    return hp_woken == pdTRUE;
}

/* 等上一条 tx_color 的 DMA 真正结束（缓冲才能复用）。1s 超时后标记不可用。 */
static bool wait_dma(void)
{
    if (!s_pending) {
        return true;
    }
    if (xSemaphoreTake(s_done, pdMS_TO_TICKS(1000)) != pdTRUE) {
        ESP_LOGE(TAG, "等待 SPI DMA 完成超时，停止刷新（建议重启）");
        s_ready = false;
        return false;
    }
    s_pending = false;
    return true;
}

static esp_err_t write_cmd(uint8_t cmd, const uint8_t *data, size_t len)
{
    return esp_lcd_panel_io_tx_param(s_io, cmd, data, len);
}

/*
 * GC9A01 厂商初始化脚本（标准 GC9A01 应用笔记的寄存器值）。
 * 编码：[cmd][len][param0..paramN] 重复；len=0 表示无参数。
 * 用字节流而不是结构体表，少一层指针/长度核对，改的时候只动数字。
 */
static const uint8_t s_gc9a01_init[] = {
    0xEF, 0,
    0xEB, 1, 0x14,
    0xFE, 0,
    0xEF, 0,
    0xEB, 1, 0x14,
    0x84, 1, 0x40,
    0x85, 1, 0xFF,
    0x86, 1, 0xFF,
    0x87, 1, 0xFF,
    0x88, 1, 0x0A,
    0x89, 1, 0x21,
    0x8A, 1, 0x00,
    0x8B, 1, 0x80,
    0x8C, 1, 0x01,
    0x8D, 1, 0x01,
    0x8E, 1, 0xFF,
    0x8F, 1, 0xFF,
    0xB6, 2, 0x00, 0x20,
    0x3A, 1, 0x05,           /* COLMOD = RGB565（16bit） */
    0x90, 4, 0x08, 0x08, 0x08, 0x08,
    0xBD, 1, 0x06,
    0xBC, 1, 0x00,
    0xFF, 3, 0x60, 0x01, 0x04,
    0xC3, 1, 0x13,
    0xC4, 1, 0x13,
    0xC9, 1, 0x22,
    0xBE, 1, 0x11,
    0xE1, 2, 0x10, 0x0E,
    0xDF, 3, 0x21, 0x0C, 0x02,
    0xF0, 6, 0x45, 0x09, 0x08, 0x08, 0x26, 0x2A,
    0xF1, 6, 0x43, 0x70, 0x72, 0x36, 0x37, 0x6F,
    0xF2, 6, 0x45, 0x09, 0x08, 0x08, 0x26, 0x2A,
    0xF3, 6, 0x43, 0x70, 0x72, 0x36, 0x37, 0x6F,
    0xED, 2, 0x1B, 0x0B,
    0xAE, 1, 0x77,
    0xCD, 1, 0x63,
    0x70, 9, 0x07, 0x07, 0x04, 0x0E, 0x0F, 0x09, 0x07, 0x08, 0x03,
    0xE8, 1, 0x34,
    0x62, 12,
    0x18, 0x0D, 0x71, 0xED, 0x70, 0x70,
    0x18, 0x0F, 0x71, 0xEF, 0x70, 0x70,
    0x63, 12,
    0x18, 0x11, 0x71, 0xF1, 0x70, 0x70,
    0x18, 0x13, 0x71, 0xF3, 0x70, 0x70,
    0x64, 7, 0x28, 0x29, 0xF1, 0x01, 0xF1, 0x00, 0x07,
    0x66, 10, 0x3C, 0x00, 0xCD, 0x67, 0x45, 0x45, 0x10, 0x00, 0x00, 0x00,
    0x67, 10, 0x00, 0x3C, 0x00, 0x00, 0x00, 0x01, 0x54, 0x10, 0x32, 0x98,
    0x74, 7, 0x10, 0x85, 0x80, 0x00, 0x00, 0x4E, 0x00,
    0x98, 2, 0x3E, 0x07,
    0x35, 0,                 /* TEON：开 tearing effect 输出（不影响刷屏） */
};

static esp_err_t run_init_script(void)
{
    size_t i = 0;
    const size_t total = sizeof(s_gc9a01_init);
    while (i + 1 < total) {
        uint8_t cmd = s_gc9a01_init[i++];
        uint8_t len = s_gc9a01_init[i++];
        if (i + len > total) {
            ESP_LOGE(TAG, "初始化脚本截断：cmd 0x%02X len %u", cmd, (unsigned)len);
            return ESP_ERR_INVALID_STATE;
        }
        esp_err_t err = write_cmd(cmd, len ? &s_gc9a01_init[i] : NULL, len);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "初始化命令 0x%02X 失败: %s", cmd, esp_err_to_name(err));
            return err;
        }
        i += len;
    }
    return ESP_OK;
}

/* 设置绘图窗口（整宽，y0..y0+rows-1）。必须在无在飞 tx_color 时调用。 */
static esp_err_t set_window(int y0, int rows)
{
    uint8_t caset[4];
    uint8_t raset[4];
    store_be16(&caset[0], 0);
    store_be16(&caset[2], GFX_SCREEN_W - 1);
    store_be16(&raset[0], y0);
    store_be16(&raset[2], y0 + rows - 1);

    esp_err_t err = write_cmd(GC9A01_CASET, caset, sizeof(caset));
    if (err != ESP_OK) {
        return err;
    }
    return write_cmd(GC9A01_RASET, raset, sizeof(raset));
}

/* 把 y0 起始的条带缓冲（s_buf[(y0/ROWS)&1]）提交给屏幕。 */
static esp_err_t submit_band(int y0, int rows)
{
    size_t n_px = (size_t)rows * GFX_SCREEN_W;
    uint16_t *px = (uint16_t *)s_buf[(y0 / GFX_BAND_ROWS) & 1];

    swap_pixel_bytes(px, n_px);      /* 见文件头第 8 条 */

    esp_err_t err = set_window(y0, rows);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_lcd_panel_io_tx_color(s_io, GC9A01_RAMWR, px, n_px * 2);
    if (err == ESP_OK) {
        s_pending = true;
    }
    return err;
}

/* 整屏填充（初始化清屏用；不经过用户回调）。 */
static esp_err_t clear_screen(uint16_t color)
{
    for (int i = 0; i < GFX_BAND_COUNT; i++) {
        uint16_t *px = (uint16_t *)s_buf[i & 1];
        size_t n = GFX_BAND_PIXELS;
        for (size_t k = 0; k < n; k++) {
            px[k] = color;
        }
        if (!wait_dma()) {
            return ESP_ERR_TIMEOUT;
        }
        esp_err_t err = submit_band(i * GFX_BAND_ROWS, GFX_BAND_ROWS);
        if (err != ESP_OK) {
            return err;
        }
    }
    return wait_dma() ? ESP_OK : ESP_ERR_TIMEOUT;
}

static void display_release(void)
{
    /* 只在没有在飞 DMA 时调用：panel_io 删除会等队列清空 */
    if (s_io != NULL) {
        esp_lcd_panel_io_del(s_io);
        s_io = NULL;
    }
    for (int i = 0; i < 2; i++) {
        if (s_buf[i] != NULL) {
            heap_caps_free(s_buf[i]);
            s_buf[i] = NULL;
        }
    }
    if (s_done != NULL) {
        vSemaphoreDelete(s_done);
        s_done = NULL;
    }
    if (s_bus_inited) {
        spi_bus_free(SPI2_HOST);
        s_bus_inited = false;
    }
    s_pending = false;
}

/* ------------------------------------------------------------------ */
/* 公共 API                                                            */
/* ------------------------------------------------------------------ */
esp_err_t gfx_display_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }
    if (s_io != NULL || s_bus_inited) {
        /* 上一次初始化在 DMA 未收口时失败、资源被故意保留：再初始化会重复占用
         * SPI2，直接拒绝并提示重启，比悄悄泄漏一半资源好排查。 */
        ESP_LOGE(TAG, "上次初始化残留 SPI 资源（DMA 未收口），请重启后再试");
        return ESP_ERR_INVALID_STATE;
    }

    /* 背光先配置成灭：初始化失败时黑屏比白屏更容易判断（白屏=只剩背光） */
    gpio_config_t bl_cfg = {
        .pin_bit_mask = 1ULL << GFX_PIN_BL,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&bl_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "背光 GPIO%d 配置失败: %s", GFX_PIN_BL, esp_err_to_name(err));
        return err;
    }
    s_bl_configured = true;
    gpio_set_level((gpio_num_t)GFX_PIN_BL, 0);

    /* v6.x：esp_lcd 不再提供总线初始化助手，先手工建 SPI 总线 */
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = GFX_PIN_MOSI,
        .miso_io_num = GFX_PIN_MISO,
        .sclk_io_num = GFX_PIN_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        /* 必须 >= 一次 tx_color 的字节数，否则 esp_lcd 会分块并每次申请临时
         * DMA 缓冲（19200B 的条带每帧 6 次，既慢又占内存）。 */
        .max_transfer_sz = GFX_BAND_BYTES,
    };
    err = spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SPI2 总线初始化失败: %s", esp_err_to_name(err));
        return err;
    }
    s_bus_inited = true;

    esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = (gpio_num_t)GFX_PIN_CS,
        .dc_gpio_num = (gpio_num_t)GFX_PIN_DC,
        .spi_mode = 0,
        .pclk_hz = GFX_SPI_PCLK_HZ,
        .trans_queue_depth = 4,
        .on_color_trans_done = on_color_done,
        .user_ctx = NULL,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    err = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &s_io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "panel_io 创建失败: %s", esp_err_to_name(err));
        goto fail;
    }

    s_done = xSemaphoreCreateBinary();
    if (s_done == NULL) {
        ESP_LOGE(TAG, "DMA 信号量创建失败");
        err = ESP_ERR_NO_MEM;
        goto fail;
    }

    /*
     * 像素缓冲：必须是内部 DMA RAM。
     * C5 的 SPI-DMA 从 PSRAM 取颜色数据会静默失败（见文件头第 5 条），所以这里
     * 只申请 MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL，失败就是真失败，不回退 PSRAM。
     * 两块 19,200B 交替使用：渲染下一条带时上一条的 DMA 可以同时在跑。
     */
    for (int i = 0; i < 2; i++) {
        s_buf[i] = (uint8_t *)heap_caps_aligned_alloc(64, GFX_BAND_BYTES,
                                                      MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        if (s_buf[i] == NULL) {
            ESP_LOGE(TAG, "条带 DMA 缓冲[%d] 申请失败（%d B，需内部 RAM）",
                     i, (int)GFX_BAND_BYTES);
            err = ESP_ERR_NO_MEM;
            goto fail;
        }
    }

    /* ---------- GC9A01 初始化 ---------- */

    /* RST=-1：屏没有独立复位脚，不做 GPIO 硬复位；靠 SWRESET 软复位。 */
    err = write_cmd(GC9A01_SWRESET, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SWRESET 失败: %s", esp_err_to_name(err));
        goto fail;
    }
    delay_ms(150);                       /* 软复位后 150ms，见文件头第 1 条 */

    err = write_cmd(GC9A01_SLPOUT, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SLPOUT 失败: %s", esp_err_to_name(err));
        goto fail;
    }
    delay_ms(120);                       /* 退出 sleep 后 120ms，见第 2 条 */

    err = run_init_script();
    if (err != ESP_OK) {
        goto fail;
    }
    delay_ms(120);

    err = write_cmd(GC9A01_DISPON, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "DISPON 失败: %s", esp_err_to_name(err));
        goto fail;
    }
    delay_ms(20);

    /* RGB 顺序（不要 0x08=BGR，会让红蓝互换）；IPS 屏要 INVON。 */
    const uint8_t madctl = 0x00;
    err = write_cmd(GC9A01_MADCTL, &madctl, 1);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "MADCTL 失败: %s", esp_err_to_name(err));
        goto fail;
    }
    err = write_cmd(GC9A01_INVON, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "INVON 失败: %s", esp_err_to_name(err));
        goto fail;
    }
    delay_ms(10);

    /* 清屏：面板上电后 GRAM 内容随机，先刷黑（同时验证 DMA 通路） */
    err = clear_screen(GFX_COLOR_BLACK);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "清屏失败: %s", esp_err_to_name(err));
        goto fail;
    }

    gpio_set_level((gpio_num_t)GFX_PIN_BL, 1);
    s_ready = true;
    ESP_LOGI(TAG, "GC9A01 就绪: SPI2 %d MHz, band %dx%d, 2x%d B 内部 DMA, rgb565",
             GFX_SPI_PCLK_HZ / 1000000, GFX_SCREEN_W, GFX_BAND_ROWS, (int)GFX_BAND_BYTES);
    return ESP_OK;

fail:
    if (!s_pending) {
        display_release();
    } else {
        /* DMA 还在飞：此时释放缓冲会 use-after-free，宁可泄漏并提示重启 */
        ESP_LOGE(TAG, "初始化失败且 DMA 未收口，保留已申请资源（建议重启）");
    }
    return err;
}

bool gfx_display_ready(void)
{
    return s_ready;
}

void gfx_display_render(gfx_render_fn fn, void *ctx)
{
    if (!s_ready || fn == NULL) {
        return;
    }

    for (int i = 0; i < GFX_BAND_COUNT; i++) {
        int y0 = i * GFX_BAND_ROWS;
        gfx_band_t band = {
            .y0 = y0,
            .rows = GFX_BAND_ROWS,
            .pixels = (uint16_t *)s_buf[i & 1],
        };

        /* 用户回调只写 CPU 内存；此时上一条带的 DMA 可以同时在跑 */
        fn(ctx, &band);

        /* 提交前先等上一条 DMA：缓冲要复用，且 tx_param(窗口) 不能和在飞事务并发 */
        if (!wait_dma()) {
            return;
        }
        esp_err_t err = submit_band(y0, GFX_BAND_ROWS);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "条带 y=%d 提交失败: %s", y0, esp_err_to_name(err));
            s_ready = false;
            return;
        }
    }

    /* 返回前收口最后一条带：调用方可以立刻画下一帧/切换背光，状态确定 */
    (void)wait_dma();
}

void gfx_display_backlight(bool on)
{
    if (!s_bl_configured) {
        return;
    }
    gpio_set_level((gpio_num_t)GFX_PIN_BL, on ? 1 : 0);
    ESP_LOGI(TAG, "backlight %d (GPIO%d=%d)", (int)on, GFX_PIN_BL,
             gpio_get_level((gpio_num_t)GFX_PIN_BL));
}

bool gfx_display_backlight_state(void)
{
    return s_bl_configured && (gpio_get_level((gpio_num_t)GFX_PIN_BL) != 0);
}

void gfx_display_sleep(bool on)
{
    if (!s_ready) {
        return;
    }
    if (on) {
        write_cmd(GC9A01_DISPOFF, NULL, 0);
        delay_ms(20);
        write_cmd(GC9A01_SLPIN, NULL, 0);
        gfx_display_backlight(false);
        ESP_LOGI(TAG, "panel sleep");
    } else {
        write_cmd(GC9A01_SLPOUT, NULL, 0);
        delay_ms(120);
        write_cmd(GC9A01_DISPON, NULL, 0);
        gfx_display_backlight(true);
        ESP_LOGI(TAG, "panel wake");
    }
}

