/**
 * @file gfx_touch.c
 * @brief CHSC6X（0x2E）/ CST816S（0x15）触摸 + BOOT 键实现。
 *
 * 踩坑点：
 *  1. CHSC6X 不是寄存器式设备：直接 I2C 读 5 字节，buf[0]==0x01 表示按下，
 *     buf[2]=x、buf[4]=y（单字节坐标）。写寄存器再读的老做法拿不到数据。
 *  2. INT 低有效，但**可以不用**：INT 高时直接返回"未按下"，省掉一次 I2C 读。
 *     官方库在 INT 高时会先等 1ms 再复查；这里省掉那 1ms 忙等（20ms 稳定去抖
 *     已经能吃掉 INT 毛刺）。若某些批次 INT 行为异常，把 GFX_TOUCH_USE_INT
 *     改成 0 即变成纯轮询。
 *  3. CHSC6X 上电后不一定立刻应答（实测同一固件两次启动有一次不在线），所以
 *     gfx_touch_init() 可以之后重复调用做重试；找不到设备时释放总线并返回
 *     ESP_OK（不是错误），UI 用 gfx_touch_ready() 判断。
 *  4. 0x15 的 CST816S 走的是寄存器协议（读 0x02 起触摸点数/坐标），和我们这里
 *     的 5 字节裸读**不一致**。这里按任务要求先沿用同一解析方式，只作兜底，
 *     需要在实物上核实；若实测 0x15 时 buf[0] 恒不为 0x01，就说明要改成
 *     CST816S 的寄存器读法。
 *  5. 触摸和 BOOT 键都做 20ms 稳定去抖，调用方 20~30ms 轮询一次即可，驱动内部
 *     不起任务（不占用射频侧的 CPU 时间片）。
 */

#include "gfx_touch.h"

#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "gfx_touch";

/* ---- 引脚（XIAO ESP32-C5 + Round Display 排针直插） ---- */
#define GFX_TOUCH_SDA 23 /* D4 */
#define GFX_TOUCH_SCL 24 /* D5 */
#define GFX_TOUCH_INT 12 /* D7，低有效；可不用 */
#define GFX_BOOT_GPIO 28 /* BOOT 键，低有效 */

/* ---- 触摸控制器 ---- */
#define GFX_TOUCH_ADDR_CHSC6X 0x2E  /* Seeed 官方 CHSC6X */
#define GFX_TOUCH_ADDR_CST816S 0x15 /* 部分批次的 CST816S（未核实） */
#define GFX_TOUCH_READ_LEN 5
#define GFX_TOUCH_I2C_HZ 100000
#define GFX_TOUCH_I2C_TIMEOUT_MS 30

/* INT 快路径开关：1 = 用 INT 门控 I2C 读；0 = 每次轮询都读 I2C */
#define GFX_TOUCH_USE_INT 1

/* 20ms 去抖 */
#define GFX_DEBOUNCE_US (20 * 1000)

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_dev;
static bool s_ready;
static uint8_t s_addr;

typedef struct {
    bool stable;      /* 去抖后的稳定状态 */
    int64_t change_us;/* 原始值开始与稳定值不同的时刻；0 = 没有待定变化 */
} debounce_t;

static debounce_t s_touch_db;
static debounce_t s_boot_db;
static uint16_t s_x;
static uint16_t s_y;

/* 原始电平持续 20ms 才接受，抖动期间保持上一次稳定值 */
static bool debounce_update(debounce_t *d, bool raw, int64_t now_us)
{
    if (raw == d->stable) {
        d->change_us = 0;
        return d->stable;
    }
    if (d->change_us == 0) {
        d->change_us = now_us;
        return d->stable;
    }
    if (now_us - d->change_us >= GFX_DEBOUNCE_US) {
        d->stable = raw;
        d->change_us = 0;
    }
    return d->stable;
}

static uint16_t clamp_coord(uint8_t v)
{
    return (v > 239) ? 239 : (uint16_t)v;
}

/*
 * 读一次触摸控制器。
 * @return 1 = 按下，0 = 未按下，-1 = I2C 通信失败（调用方保持上次状态）
 */
static int read_touch_raw(uint16_t *x, uint16_t *y)
{
    if (s_dev == NULL) {
        return 0;
    }

    /* INT 高 = 未触摸，直接跳过 I2C。这里不做官方库的"1ms 后复查"：
     * 20ms 稳定去抖已经能吃掉 INT 毛刺，省掉每次轮询 1ms 忙等。 */
#if GFX_TOUCH_USE_INT
    if (gpio_get_level((gpio_num_t)GFX_TOUCH_INT) != 0) {
        return 0;
    }
#endif

    uint8_t buf[GFX_TOUCH_READ_LEN] = {0};
    esp_err_t err = i2c_master_receive(s_dev, buf, sizeof(buf), GFX_TOUCH_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        /* 每次轮询都失败会刷屏，用 debug 级别；上层靠稳定态兜住 */
        ESP_LOGD(TAG, "读取触摸 0x%02X 失败: %s", s_addr, esp_err_to_name(err));
        return -1;
    }

    /* CHSC6X：buf[0]==0x01 表示按下，x=buf[2]，y=buf[4] */
    if (buf[0] != 0x01) {
        return 0;
    }
    *x = clamp_coord(buf[2]);
    *y = clamp_coord(buf[4]);
    return 1;
}

static esp_err_t add_touch_device(i2c_master_bus_handle_t bus, uint8_t addr)
{    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = GFX_TOUCH_I2C_HZ,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "添加 I2C 设备 0x%02X 失败: %s", addr, esp_err_to_name(err));
        return err;
    }
    s_addr = addr;
    return ESP_OK;
}

static void config_button_gpio(void)
{
    /* BOOT 键：GPIO28，低有效，内部上拉。它同时是 C5 的 strapping 脚，
     * 开上拉是安全的（BOOT 键本来就是上拉+按下接地）。 */
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << GFX_BOOT_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "BOOT 键 GPIO%d 配置失败: %s", GFX_BOOT_GPIO, esp_err_to_name(err));
    }
}

static void config_touch_int_gpio(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << GFX_TOUCH_INT,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE, /* 官方库 INPUT_PULLUP；模块内也有上拉，双保险 */
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "触摸 INT GPIO%d 配置失败: %s", GFX_TOUCH_INT, esp_err_to_name(err));
    }
}

static void log_i2c_scan(i2c_master_bus_handle_t bus)
{
    int found = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        if (i2c_master_probe(bus, addr, 5) == ESP_OK) {
            ESP_LOGI(TAG, "i2c scan: device 0x%02X", addr);
            found++;
        }
    }
    if (found == 0) {
        ESP_LOGW(TAG, "i2c scan: no device on SDA=%d SCL=%d (check Round Display seating)",
                 GFX_TOUCH_SDA, GFX_TOUCH_SCL);
    } else {
        ESP_LOGI(TAG, "i2c scan: %d device(s) found", found);
    }
}

esp_err_t gfx_touch_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    /* BOOT 键独立于触摸：即使触摸芯片不在，也要能用 */
    config_button_gpio();
    config_touch_int_gpio();

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = -1, /* 自动选一个空闲 I2C 端口 */
        .sda_io_num = (gpio_num_t)GFX_TOUCH_SDA,
        .scl_io_num = (gpio_num_t)GFX_TOUCH_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&bus_cfg, &s_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C 总线初始化失败: %s", esp_err_to_name(err));
        s_bus = NULL;
        return err;
    }

    /* 优先 0x2E（Seeed 官方 CHSC6X），无应答再试 0x15（CST816S 兜底）。
     * CHSC6X 上电后可能晚 100~300ms 才应答，这里重试 3 次。 */
    log_i2c_scan(s_bus);
    const uint8_t candidates[] = {GFX_TOUCH_ADDR_CHSC6X, GFX_TOUCH_ADDR_CST816S};
    bool found = false;
    for (int attempt = 0; attempt < 3 && !found; attempt++) {
        for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
            uint8_t addr = candidates[i];
            if (i2c_master_probe(s_bus, addr, 50) != ESP_OK) {
                continue;
            }
            if (add_touch_device(s_bus, addr) != ESP_OK) {
                continue;
            }
            found = true;
            if (addr == GFX_TOUCH_ADDR_CHSC6X) {
                ESP_LOGI(TAG, "触摸控制器 CHSC6X @0x%02X (SDA=%d SCL=%d)",
                         addr, GFX_TOUCH_SDA, GFX_TOUCH_SCL);
            } else {
                /* 注意：0x15 的 5 字节裸读格式未核实，见文件头第 4 条 */
                ESP_LOGW(TAG, "0x2E 无应答，按 CST816S @0x15 兜底（5 字节格式未核实）");
            }
            break;
        }
        if (!found) {
            vTaskDelay(pdMS_TO_TICKS(150));
        }
    }

    if (!found) {
        /* 不是错误：没触摸也能跑，只是 ready=false。释放总线便于以后重试。 */
        ESP_LOGW(TAG, "I2C 未找到触摸控制器（0x2E/0x15），仅 BOOT 键可用");
        i2c_del_master_bus(s_bus);
        s_bus = NULL;
        s_dev = NULL;
        s_ready = false;
        return ESP_OK;
    }

    memset(&s_touch_db, 0, sizeof(s_touch_db));
    memset(&s_boot_db, 0, sizeof(s_boot_db));
    s_x = 0;
    s_y = 0;
    s_ready = true;
    return ESP_OK;
}

bool gfx_touch_ready(void)
{
    return s_ready;
}

bool gfx_touch_poll(uint16_t *x, uint16_t *y)
{
    bool down = false;

    if (s_ready && s_dev != NULL) {
        int64_t now = esp_timer_get_time();
        uint16_t rx = 0;
        uint16_t ry = 0;
        int raw = read_touch_raw(&rx, &ry);
        if (raw < 0) {
            /* I2C 出错：不要当成"松手"，保持上一次稳定状态 */
            down = s_touch_db.stable;
        } else {
            down = debounce_update(&s_touch_db, raw == 1, now);
            if (raw == 1 && down) {
                s_x = rx;
                s_y = ry;
            }
        }
    }

    if (x != NULL) {
        *x = down ? s_x : 0;
    }
    if (y != NULL) {
        *y = down ? s_y : 0;
    }
    return down;
}

bool gfx_boot_button_pressed(void)
{
    bool raw = (gpio_get_level((gpio_num_t)GFX_BOOT_GPIO) == 0);
    return debounce_update(&s_boot_db, raw, esp_timer_get_time());
}
