/*
 * 页面渲染预览：用固件同一套绘制代码把 4 个页面画到 240x240 缓冲区，导出 PPM。
 *
 * 圆屏的直角区被面板遮罩，这里把半径 120 以外的像素涂黑，预览与实物一致。
 * 用法： render_screens.exe <out_dir>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_pages.h"

#define W GFX_SCREEN_W
#define H GFX_SCREEN_H

static uint16_t s_fb[W * H];

static void rgb888(uint16_t c, int *r, int *g, int *b)
{
    *r = (c >> 11) & 0x1F;
    *g = (c >> 5) & 0x3F;
    *b = c & 0x1F;
    *r = (*r * 255 + 15) / 31;
    *g = (*g * 255 + 31) / 63;
    *b = (*b * 255 + 15) / 31;
}

static void write_ppm(const char *dir, const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s\\%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        printf("ERROR: cannot write %s\n", path);
        exit(1);
    }
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            int r, g, b;
            float dx = (float)x - 119.5f;
            float dy = (float)y - 119.5f;
            if (dx * dx + dy * dy > 120.0f * 120.0f) {
                r = g = b = 0;
            } else {
                rgb888(s_fb[y * W + x], &r, &g, &b);
            }
            unsigned char px[3] = {(unsigned char)r, (unsigned char)g, (unsigned char)b};
            fwrite(px, 1, 3, f);
        }
    }
    fclose(f);
    printf("  wrote %s\n", path);
}

static void render(int page, const ui_model_t *m, int scroll, int pressed,
                   uint32_t now, const char *dir, const char *name)
{
    memset(s_fb, 0, sizeof(s_fb));
    gfx_clip_reset();
    gfx_band_t band = {.y0 = 0, .rows = H, .pixels = s_fb};
    ui_canvas_t c = {.b = &band, .ox = 0};
    ui_page_draw(page, &c, m, scroll, -1, pressed, now);
    ui_page_chrome(&c, m, page, now);
    ui_page_dots(&c, page);
    write_ppm(dir, name);
}

static void render_editor(const ui_model_t *m, const char *dir, const char *name)
{
    memset(s_fb, 0, sizeof(s_fb));
    gfx_clip_reset();
    gfx_band_t band = {.y0 = 0, .rows = H, .pixels = s_fb};
    ui_canvas_t c = {.b = &band, .ox = 0};
    ui_page_draw_editor(&c, m);
    write_ppm(dir, name);
}

static ui_ap_t s_aps[8] = {
    {"HomeNet-5G", 36, -48, true, true},
    {"Starbucks_Free", 6, -61, false, false},
    {"XIAO-C5-TEST", 11, -35, false, true},
    {"Neighbor_2.4G", 1, -84, false, false},
    {"Office-5G", 149, -57, true, false},
    {"", 44, -72, true, false},
    {"IoT-Dev", 6, -68, false, false},
    {"ATT-WiFi-9931", 161, -79, true, false},
};

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";

    ui_model_t m;
    memset(&m, 0, sizeof(m));
    m.mode = "mixed";
    m.wifi_on = true;
    m.ap_count = (int)(sizeof(s_aps) / sizeof(s_aps[0]));
    m.sel_count = 2;
    m.aps = s_aps;
    m.dur_s = 30;
    m.wl_count = 3;
    m.bl_count = 1;
    m.heap_free = 218 * 1024;
    m.uptime_s = 45;
    m.version = "1.0";
    m.idf = "6.1.1";
    strcpy(m.mac, "38:44:BE:A5:0C:80");

    render(UI_PAGE_ATTACK, &m, 0, -1, 0, dir, "01-attack-idle");

    m.running = true;
    m.elapsed_s = 12;
    m.pkts = 345;
    m.pps = 99;
    m.pkts_24 = 210;
    m.pkts_5 = 128;
    m.pkts_bl = 7;
    m.targets = 2;
    m.rate_pps = 100;
    render(UI_PAGE_ATTACK, &m, 0, -1, 0, dir, "02-attack-running");

    m.running = false;
    render(UI_PAGE_AP, &m, 0, -1, 900, dir, "03-ap-list");
    render(UI_PAGE_AP, &m, 80, -1, 900, dir, "04-ap-list-scrolled");

    m.auto_resume = true;
    m.low_power = true;
    render(UI_PAGE_SETTINGS, &m, 0, -1, 0, dir, "08-settings");
    m.editor_open = true;
    m.edit_value = 300;
    m.edit_digits = 3;
    render_editor(&m, dir, "10-duration-editor");
    m.editor_open = false;
    m.ctl_mask = 0x09;   /* SERIAL | SCREEN */
    render(UI_PAGE_CONTROL, &m, 0, -1, 0, dir, "09-control");
    printf("render done\n");
    return 0;
}