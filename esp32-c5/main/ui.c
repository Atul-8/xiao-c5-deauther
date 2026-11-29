/**
 * @file ui.c
 * @brief 閸﹀棗鐫?UI 娑撹鎯婇悳顖ょ窗5 娑擃亜閽╃痪褔銆夐棃銏∶崥鎴炵拨閸斻劌鍨忛幑顫礄閻滎垰鑸伴敍宀勵浕鐏忓墽娴夐幒銉礆閵?
 *
 * 妞ょ敻娼伴敍娆癟TACK / AP LIST / CHANNEL / SETTINGS / ABOUT閿涘牐顫?ui_pages.h閿涘鈧?
 *   - 瀹革箑褰稿鎴濆З閿涙岸銆夐棃銏ｇ闂呭繑澧滈幐鍥风礉閺夌偓澧滈崥鎼佹閸掔増娓舵潻鎴滅妞ょ绱辨＃鏍х啲閻╁憡甯撮敍鍫熸付閸氬簼绔存い鐢垫埛缂侇厼涔忓?
 *     閸ョ偛鍩岀粭顑跨妞ょ绱濈粭顑跨妞ら潧褰稿鎴濆煂閺堚偓閸氬簼绔存い纰夌礆閿涘本娼敮锔跨秴缂冾喗瀵?N*240 閸欐牗膩閿?
 *   - 娑撳﹣绗呭鎴濆З閿涙氨缍夌紒?鐠佸墽鐤嗘い鐢垫畱閸掓銆冨姘З閿涘牊鍎婚幀?+ 濮楋紕姣婄粵瀣剁礆閿涘苯鍙剧€瑰啴銆夎箛鐣屾殣閿?
 *   - 閻愯瀵滈敍姘躲€夐棃銏犲敶閻ㄥ嫭瀵滈柦?閸曢箖鈧顢?鐠佸墽鐤嗙悰宀嬬幢
 *   - 鎼存洟鍎存い鐢电垳閻愯瀵氱粈鍝勭秼閸撳秳缍呯純顕嗙幢閻樿埖鈧線銆夐惃鍕⒈瀵姴宕遍悧鍥у讲閻╁瓨甯寸捄鍐插煂缂冩垹绮?鐠佸墽鐤嗘い纰夌幢
 *   - 鐟欙附鎳滄稉宥呭讲閻劍妞?BOOT 閻厽瀵滈崚鍥у煂娑撳绔存い鐐光偓渚€鏆遍幐澶婄磻婵?閸嬫粍顒涢弨璇插毊閿涘牏缍夌紒婊堛€夋稉鐑樺閹诲骏绱氶妴?
 *
 * 缁捐法鈻煎Ο鈥崇€烽敍姘涧閺堝绔存稉?ui_task 绾?SPI/I2C閿涘牅绱崗鍫㈤獓 2閿涘奔缍嗘禍搴㈡暰閸戣鎹㈤崝?3 娑撳簼瑕嗛崣?8閿涘绱? * 鐏炲繐绠烽崚閿嬫煀閹稿娓剁憴锕€褰傞敍鍫濆З閻?~25fps閿涘瞼鈹栭梻?2Hz閿涘本鏁鹃崙璁宠厬 4Hz閿涘鈧?
 */
#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "acl.h"
#include "attack.h"
#include "cli.h"
#include "gfx_canvas.h"
#include "gfx_display.h"
#include "gfx_touch.h"
#include "targets.h"
#include "ui_gesture.h"
#include "esp_app_desc.h"
#include "esp_idf_version.h"
#include "esp_mac.h"
#include "nvs.h"
#include "ctl_mode.h"
#include "ui_model.h"
#include "ui_pages.h"
#include "ui_scroll.h"
#include "ui_theme.h"
#include "wifi_ctrl.h"

static const char *TAG = "ui";

/* ------------------------------------------------------------------ */
/* 閸欏倹鏆?                                                                */
/* ------------------------------------------------------------------ */
#define UI_TICK_MS 20          /* 鐟欙附鎳滈柌鍥ㄧ壉 + 閸斻劎鏁惧銉╂毐 */
#define UI_PAGE_MS 200         /* 缂堝銆夐崥鎼佹閸斻劎鏁鹃弮鍫曟毐閿涘潒ase-out閿?*/
#define UI_BOOT_LONG_MS 700    /* BOOT 闂€鎸庡瘻閸掋倕鐣?*/
#define UI_AP_COPY_MAX UI_AP_MAX
#define UI_PAGE_W GFX_SCREEN_W
#define UI_TOTAL_W (UI_PAGE_COUNT * UI_PAGE_W)
/* Page swipe sensitivity: 1/6 screen (~40px) or 150 px/s fling. */
#define UI_PAGE_SWIPE_FRAC 6
#define UI_PAGE_FLING_VX   150

/* 鐟欙附鎳滈崸鎰垼閺勭姴鐨犻敍鍫濈杽濞村鏌熼崥鎴犳祲閸欏秵妞傞弨纭呯箹闁插矉绱?39 - v閿?*/
#define UI_TOUCH_X(v) ((int)(v))
#define UI_TOUCH_Y(v) ((int)(v))

/* 閺€璇插毊閺冨爼鏆遍柅澶愩€嶉敍鍫㈩潡閿? = 娑撳秹妾洪弮璁圭礆 */
#define UI_DUR_COUNT 5
static const int s_dur_list[UI_DUR_COUNT] = {0, 5, 15, 30, 60};

/* ------------------------------------------------------------------ */
/* 閻樿埖鈧?                                                                */
/* ------------------------------------------------------------------ */
static struct {
    int page;                 /* 瀹告彃鎯涢梽鍕畱妞ょ敻娼伴敍鍦睮_PAGE_*閿?*/
    int pos;                  /* 閻滎垰鑸伴弶鈥崇敨娴ｅ秶鐤?0..N*240-1 */
    bool animating;           /* 缂堝銆夐崥鎼佹閸斻劎鏁炬稉?*/
    int anim_from;
    int anim_to;
    int anim_elapsed;
    bool page_drag;           /* 濮濓絽婀Ο顏勬倻閹锋牠銆?*/
    int drag_x0;
    int drag_pos0;

    ui_scroll_t net_scroll;
    ui_gesture_t ges;
    ui_model_t model;
    ui_ap_t aps[UI_AP_COPY_MAX];
    int dur_idx;
    volatile bool scanning;
    bool disp_ok;

    ui_hit_t press;           /* 閺堫剚顐奸幐澶夌瑓閸涙垝鑵戦惃鍕窗閺?*/
    bool press_stop_only;     /* 閹稿绗呴弮璺哄灙鐞涖劏绻曢崷銊﹀劵閹勭泊閸旑煉绱版潻娆庣娑撳褰ч悽銊ょ艾閸掔婧?*/
    bool dragging;            /* 缁鹃潧鎮滃姘З閹锋牗瀚挎稉?*/
    bool dirty;
    int64_t model_ms;

    int hint;                 /* 缂冩垹绮舵い鍏稿閺冭埖褰佺粈鐚寸窗0=閺?1=閻愮懓瀣€闁顢?2=绾喛顓婚柌宥嗗 */
    int64_t hint_until;
    int64_t scan_arm_until;
    int drag_scroll0;         /* 瀵偓婵鐝崥鎴炲珛閸斻劍妞傞惃鍕泊閸斻劌浜哥粔浼欑礄閹靛濞嶆潻鏂挎礀閻㈩煉绱?*/

    char toast[24];           /* 娑撯偓濞嗏剝鈧勫珕缂佹繂甯崶鐙呯礄2s閿?*/
    int64_t toast_until;
    int64_t shake_until;      /* START 閹稿鎸抽幎鏍уЗ閿?20ms閿?*/

    /* 娴ｅ骸濮涢懓?*/
    bool low_power;
    bool asleep;
    int64_t last_activity_ms;
    int64_t wake_tap_ms;

    /* 时长编辑器 */
    bool editor_open;
    int edit_value;
    int edit_digits;
    bool dur_custom;
    int dur_custom_s;
    int64_t press_ms;         /* 閹稿绗呴弮璺哄煝閿涘牓鏆遍幐澶婂灲鐎规熬绱?*/

    /* 閺傤厾鏁搁幁銏狀槻 / 瀵偓閺堥缚鍤滈崥顖氬З */
    bool auto_resume;
    bool pending_auto;
    bool prev_running;
    bool prev_scan;
    uint8_t cfg_sel_count;
    uint8_t cfg_sel[TARGETS_MAX_SEL][6];
} s;

/* ------------------------------------------------------------------ */
/* 鐏忓繐浼愰崗?                                                             */
/* ------------------------------------------------------------------ */
static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static int mod_int(int v, int m)
{
    int r = v % m;
    return r < 0 ? r + m : r;
}

/* 瑜版挸澧犻弶鈥崇敨閸嬪繒些閿涘牆濮╅悽璁宠厬閸欐牗褰冮崐纭风礉閻滎垳濮搁崣鏍侀敍?*/
static int cur_off(void)
{
    if (!s.animating) {
        return s.pos;
    }
    /* 200ms ease-out閿?-(1-t)^2 */
    float t = (float)s.anim_elapsed / (float)UI_PAGE_MS;
    if (t > 1.0f) {
        t = 1.0f;
    }
    float e = 1.0f - (1.0f - t) * (1.0f - t);
    int p = s.anim_from + (int)((float)(s.anim_to - s.anim_from) * e);
    return mod_int(p, UI_TOTAL_W);
}

static int off_page(int off)
{
    return mod_int((off + UI_PAGE_W / 2) / UI_PAGE_W, UI_PAGE_COUNT);
}

static int scroll_of(int page)
{
    if (page == UI_PAGE_AP) {
        return s.net_scroll.offset;
    }
    return 0;
}

static ui_scroll_t *scroll_obj(void)
{
    if (s.page == UI_PAGE_AP) {
        return &s.net_scroll;
    }
    return NULL;
}

static bool page_scrollable(void)
{
    return scroll_obj() != NULL;
}

/* ------------------------------------------------------------------ */
/* 閺佺増宓佽箛顐ゅ弾                                                            */
/* ------------------------------------------------------------------ */
static void model_refresh(void)
{
    attack_stats_t st;
    attack_get_stats(&st);
    s.model.running = st.running;
    s.model.elapsed_s = st.elapsed_s;
    s.model.pkts = st.total_pkts;
    s.model.pps = (uint32_t)st.pps;
    s.model.rate_pps = st.rate_pps;
    s.model.pkts_24 = st.pkts_24;
    s.model.pkts_5 = st.pkts_5;
    s.model.pkts_bl = st.pkts_bl;
    s.model.targets = st.targets;
    s.model.mode = (st.mode_name != NULL) ? st.mode_name : "mixed";

    int n = targets_ap_count();
    if (n > UI_AP_COPY_MAX) {
        n = UI_AP_COPY_MAX;
    }
    for (int i = 0; i < n; i++) {
        target_ap_t ap;
        if (targets_get_ap((uint16_t)i, &ap) == 0) {
            strncpy(s.aps[i].ssid, ap.ssid, UI_SSID_LEN - 1);
            s.aps[i].ssid[UI_SSID_LEN - 1] = '\0';
            s.aps[i].channel = ap.channel;
            s.aps[i].rssi = ap.rssi;
            s.aps[i].band5 = ap.band_5ghz;
            s.aps[i].selected = targets_sel_contains((uint16_t)i);
        } else {
            s.aps[i].ssid[0] = '\0';
            s.aps[i].channel = 0;
            s.aps[i].rssi = -100;
            s.aps[i].band5 = false;
            s.aps[i].selected = false;
        }
    }
    s.model.ap_count = n;
    s.model.aps = s.aps;
    s.model.sel_count = targets_sel_count();
    s.model.scan_busy = s.scanning;
    s.model.wifi_on = wifi_ctrl_radio_is_on();
    s.model.dur_s = s.dur_custom ? s.dur_custom_s : s_dur_list[s.dur_idx];
    s.model.dur_custom = s.dur_custom;
    s.model.dur_custom_s = s.dur_custom_s;
    s.model.ctl_mask = ctl_mask();
    s.model.editor_open = s.editor_open;
    s.model.edit_value = s.edit_value;
    s.model.edit_digits = s.edit_digits;
    s.model.auto_resume = s.auto_resume;
    s.model.low_power = s.low_power;
    s.model.wl_count = acl_wl_count();
    s.model.bl_count = acl_bl_count();
    s.model.heap_free = (uint32_t)esp_get_free_heap_size();
    s.model.uptime_s = (uint32_t)(esp_timer_get_time() / 1000000);
    s.model.hint = (now_ms() < s.hint_until) ? s.hint : 0;
    s.model.version = esp_app_get_description()->version;
    s.model.idf = esp_get_idf_version();
    uint8_t mac[6];
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
        snprintf(s.model.mac, sizeof(s.model.mac),
                 "%02X:%02X:%02X:%02X:%02X:%02X",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    }
    s.model.toast = (now_ms() < s.toast_until) ? s.toast : NULL;
    s.model.shake = (now_ms() < s.shake_until);

    ui_scroll_set_max(&s.net_scroll, ui_page_max_scroll(UI_PAGE_AP, &s.model));
}

/* ------------------------------------------------------------------ */
/* 閸斻劋缍旈敍鍫滅瀵板铔?cli_exec閿涘奔绻氶幐浣疯閸?BLE/鐏炲繐绠烽崥灞肩婵傛鎳℃禒銈忕礆                 */
/* ------------------------------------------------------------------ */
static void request_scan(void);   /* 鐎规矮绠熼崷銊ユ倵闂堫澁绱欓幍顐ｅ伎 + 娴滃本顐肩涵顔款吇閿?*/

/* ---------------- 閺傤厾鏁搁幁銏狀槻 / 瀵偓閺堥缚鍤滈崥顖氬З閿涘湤VS閿?---------------- */
#define UI_CFG_MAGIC 0x55494346u   /* "UICF" */

typedef struct {
    uint32_t magic;
    uint16_t ver;
    uint8_t wifi_on, auto_resume, was_running;
    uint16_t dur_s;
    uint8_t sel_count;
    uint8_t sel_mac[TARGETS_MAX_SEL][6];
} ui_cfg_t;

static void ui_cfg_save(void)
{
    if (!s.auto_resume) {
        return;
    }
    ui_cfg_t c;
    memset(&c, 0, sizeof(c));
    c.magic = UI_CFG_MAGIC;
    c.ver = 1;
    c.wifi_on = s.model.wifi_on ? 1 : 0;
    c.auto_resume = 1;
    c.was_running = s.model.running ? 1 : 0;
    c.dur_s = (uint16_t)(s.dur_custom ? s.dur_custom_s : s_dur_list[s.dur_idx]);
    int n = targets_sel_count();
    if (n > TARGETS_MAX_SEL) {
        n = TARGETS_MAX_SEL;
    }
    c.sel_count = (uint8_t)n;
    for (int i = 0; i < n; i++) {
        target_ap_t ap;
        if (targets_get_sel_ap(i, &ap) == 0) {
            memcpy(c.sel_mac[i], ap.bssid, 6);
        }
    }
    nvs_handle_t h;
    if (nvs_open("deauther", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, "ui", &c, sizeof(c));
        nvs_commit(h);
        nvs_close(h);
    }
}

static void ui_cfg_erase(void)
{
    nvs_handle_t h;
    if (nvs_open("deauther", NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_key(h, "ui");
        nvs_commit(h);
        nvs_close(h);
    }
}

static void ui_cfg_save_lp(bool on)
{
    nvs_handle_t h;
    if (nvs_open("deauther", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "lp", on ? 1 : 0);
        nvs_commit(h);
        nvs_close(h);
    }
}

static bool ui_cfg_load_lp(void)
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open("deauther", NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    esp_err_t err = nvs_get_u8(h, "lp", &v);
    nvs_close(h);
    return (err == ESP_OK) && (v != 0);
}

static void ui_cfg_save_dur(uint32_t sec)
{
    nvs_handle_t h;
    if (nvs_open("deauther", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u32(h, "dur", sec);
        nvs_commit(h);
        nvs_close(h);
    }
}

static bool ui_cfg_load_dur(uint32_t *out)
{
    nvs_handle_t h;
    uint32_t v = 0;
    if (nvs_open("deauther", NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    esp_err_t err = nvs_get_u32(h, "dur", &v);
    nvs_close(h);
    if (err != ESP_OK) {
        return false;
    }
    *out = v;
    return true;
}

static void ui_cfg_reselect(void)
{
    targets_sel_clear();
    int total = targets_ap_count();
    for (int i = 0; i < s.cfg_sel_count; i++) {
        for (int j = 0; j < total; j++) {
            target_ap_t ap;
            if (targets_get_ap((uint16_t)j, &ap) == 0 &&
                memcmp(ap.bssid, s.cfg_sel[i], 6) == 0) {
                targets_sel_toggle((uint16_t)j);
                break;
            }
        }
    }
}

static void ui_cfg_load(void)
{
    ui_cfg_t c;
    size_t len = sizeof(c);
    nvs_handle_t h;
    if (nvs_open("deauther", NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    esp_err_t err = nvs_get_blob(h, "ui", &c, &len);
    nvs_close(h);
    if (err != ESP_OK || len != sizeof(c) || c.magic != UI_CFG_MAGIC) {
        return;
    }

    s.auto_resume = c.auto_resume != 0;
    s.dur_custom = true;
    s.dur_custom_s = (int)c.dur_s;
    for (int i = 0; i < (int)(sizeof(s_dur_list) / sizeof(s_dur_list[0])); i++) {
        if (s_dur_list[i] == (int)c.dur_s) {
            s.dur_idx = i;
            s.dur_custom = false;
        }
    }
    cli_exec(c.wifi_on ? "wifi on" : "wifi off");

    s.cfg_sel_count = c.sel_count;
    if (s.cfg_sel_count > TARGETS_MAX_SEL) {
        s.cfg_sel_count = TARGETS_MAX_SEL;
    }
    memcpy(s.cfg_sel, c.sel_mac, sizeof(s.cfg_sel));

    /* AUTO RESUME = 瀵偓閺堥缚鍤滈崝銊﹀瘻娣囨繂鐡ㄩ惃鍕窗閺嶅洤绱戦幍鎿勭礄濞屸剝婀侀崣顖滄暏閻╊喗鐖ｉ弮璺哄涧閹垹顦茬拋鍓х枂閿?*/
    if (c.auto_resume && c.wifi_on) {
        s.pending_auto = true;
        request_scan();
    }
    ESP_LOGI(TAG, "cfg loaded: auto=%d run=%d dur=%u",
             (int)s.auto_resume, (int)c.was_running, (unsigned)c.dur_s);
}

static void reject_toast(const char *msg)
{
    snprintf(s.toast, sizeof(s.toast), "%s", msg);
    s.toast_until = now_ms() + 2000;
    s.shake_until = now_ms() + 120;
    s.dirty = true;
}

static void config_row(int i)
{
    ctl_t t = (i == 0) ? CTL_SERIAL : (i == 1) ? CTL_BLE
              : (i == 2) ? CTL_AP : CTL_SCREEN;
    bool on = ctl_on(t);
    if (!ctl_set(t, !on)) {
        reject_toast((t == CTL_SERIAL || t == CTL_SCREEN) ? "KEEP 1 LOCAL"
                                                          : "STOP FIRST");
    }
    s.dirty = true;
}

static void editor_open(void)
{
    /* 閹垫挸绱戦弮鑸电缁岀尨绱濋悽銊﹀煕閹稿绮堟稊鍫濇皑閺勵垯绮堟稊鍫礄闁灝鍘ら垾婊堫暕閸忓牆锝炴禍鍡樻＋閸婄厧鍟€鏉╄棄濮為垾婵堟畱闁挎瑤璐￠敍?*/
    s.edit_value = 0;
    s.edit_digits = 0;
    s.editor_open = true;
    s.dirty = true;
}

static void editor_key(int idx)
{
    if (idx <= 9) {
        /* 閺堚偓婢?4 娴ｅ稄绱?999s閿涘绱濇穱婵婄槈 16鑴?2 閺佹澘鐡?+ 閸楁洑缍呮稉宥呭竾閸?ESC */
        if (s.edit_digits < 4) {
            int v = s.edit_value * 10 + idx;
            if (v > 9999) {
                v = 9999;
            }
            s.edit_value = v;
            s.edit_digits++;
        }
    } else if (idx == 10) {
        if (s.edit_digits > 0) {
            s.edit_value /= 10;
            s.edit_digits--;
        }
    } else {
        if (s.edit_digits == 0 || s.edit_value <= 0) {
            reject_toast("MIN 1S");
            return;
        }
        s.dur_custom = true;
        s.dur_custom_s = s.edit_value;
        s.editor_open = false;
        ui_cfg_save_dur((uint32_t)s.edit_value);
        reject_toast("SAVED");
    }
    s.dirty = true;
}

static void act_start_stop(void)
{
    if (!s.model.wifi_on) {
        ESP_LOGW(TAG, "attack ignored: radio off");
        reject_toast("RF OFF");
        return;
    }
    if (s.model.running) {
        cli_exec("stop");
        return;
    }
    int d = s_dur_list[s.dur_idx];
    char cmd[32];
    /* JAM MODE/force/pollute 瀹歌尙些闂勩倧绱伴崣顏呮箒閸曢箖鈧绨?AP 閹靛秵澧?start閿?
     * CH 妞ょ數娈?ALL CH 濡€崇础閹?nuke閿涘牊瀵?band/ch 鏉╁洦鎶ら敍澶涚幢閸氾箑鍨幓鎰仛闁瀚ㄩ妴?*/
    if (s.model.sel_count > 0) {
        snprintf(cmd, sizeof(cmd), "start %d", d);
    } else {
        reject_toast("SELECT AP");
        return;
    }
    ESP_LOGI(TAG, "cmd: %s", cmd);
    cli_exec(cmd);
}

static void scan_task(void *arg)
{
    (void)arg;
    cli_exec("scan");
    s.scanning = false;
    vTaskDelete(NULL);
}

static void act_scan(void)
{
    if (s.scanning || s.model.running) {
        return;
    }
    if (!s.model.wifi_on) {
        ESP_LOGW(TAG, "scan ignored: wifi radio is off");
        return;
    }
    s.scanning = true;
    s.dirty = true;
    xTaskCreate(scan_task, "ui_scan", 4096, NULL, 2, NULL);
}

/* 閹殿偅寮挎导姘缁屽搫鍑￠柅?AP閿涙艾鍑￠張澶愨偓澶嬪閺冭泛绻€妞よ绨╁▎锛勨€樼拋銈忕礉闁灝鍘ょ拠顖澬曢幎濠団偓澶嬪閸忋劑鍎村〒鍛竴 */
static void request_scan(void)
{
    int64_t t = now_ms();
    if (s.scanning || s.model.running) {
        return;
    }
    if (!s.model.wifi_on) {
        ESP_LOGW(TAG, "scan ignored: wifi radio is off");
        return;
    }
    if (s.model.sel_count > 0 && t >= s.scan_arm_until) {
        s.scan_arm_until = t + 2500;
        s.hint = 2;
        s.hint_until = t + 2500;
        s.dirty = true;
        ESP_LOGI(TAG, "scan needs confirm (%d selected)", s.model.sel_count);
        return;
    }
    s.scan_arm_until = 0;
    s.hint = 0;
    s.hint_until = 0;
    act_scan();
}

static void act_select(int idx)
{
    if (idx < 0 || idx >= s.model.ap_count) {
        return;
    }
    char cmd[24];
    snprintf(cmd, sizeof(cmd), "sel %d", idx);
    ESP_LOGI(TAG, "cmd: %s", cmd);
    cli_exec(cmd);
    s.aps[idx].selected = !s.aps[idx].selected;  /* 缁斿宓嗛崣宥夘洯閿涘奔绗呮稉鈧敮褌浜?targets 娑撳搫鍣?*/
        ui_cfg_save();
    s.dirty = true;
}



bool ui_get_low_power(void)
{
    return s.low_power;
}

bool ui_get_auto_resume(void)
{
    return s.auto_resume;
}

void ui_set_auto_resume(bool on)
{
    s.auto_resume = on;
    if (on) {
        ui_cfg_save();
    } else {
        s.pending_auto = false;
        ui_cfg_erase();
    }
    s.dirty = true;
    ESP_LOGI(TAG, "auto resume -> %d", (int)on);
}

static void cycle_duration(void)
{
    s.dur_idx = (s.dur_idx + 1) % UI_DUR_COUNT;
}


static void act_set_row(int row)
{
    switch (row) {
        case 0:
            cycle_duration();
            s.dur_custom = false;
            ui_cfg_save();
            break;
        case 1:
            s.low_power = !s.low_power;
            if (s.low_power) {
                if (ctl_on(CTL_BLE)) {
                    ctl_set(CTL_BLE, false);
                }
                if (ctl_on(CTL_AP)) {
                    ctl_set(CTL_AP, false);
                }
                s.last_activity_ms = now_ms();
                reject_toast("LOW POWER ON");
            } else {
                s.asleep = false;
                gfx_display_sleep(false);
                reject_toast("LOW POWER OFF");
            }
            ui_cfg_save_lp(s.low_power);
            break;
        case 2:
            s.auto_resume = !s.auto_resume;
            if (s.auto_resume) {
                ui_cfg_save();
                reject_toast("AUTO RESUME ON");
            } else {
                s.pending_auto = false;
                ui_cfg_erase();
                reject_toast("AUTO RESUME OFF");
            }
            break;
        default:
            /* CLEAR ALL閿涙艾浠犻弨璇插毊 + 濞撳懘鈧瀚?娣囷繝浜?+ 閸忓疇鍤滈崝銊︿划婢?*/
            cli_exec("stop");
            cli_exec("clear");
            s.auto_resume = false;
            s.pending_auto = false;
            ui_cfg_erase();
            reject_toast("CLEARED");
            break;
    }
    s.dirty = true;
}

/* ------------------------------------------------------------------ */
/* 妞ょ敻娼伴崚鍥ㄥ床                                                            */
/* ------------------------------------------------------------------ */
/**
 * 鐠哄啿鍩岄幐鍥х暰妞ょ绱濋幐澶嬫付閻厽鏌熼崥鎴濆З閻紮绱? 妞ゅ灚妞傛禒搴ｅЦ閹線銆夐崚?INFO 娴兼艾寮介崥鎴ｈ泲娑撯偓妞ょ绱氶妴?
 * 閸斻劎鏁炬担宥囩枂娑撳秴褰囧Ο鈽呯礉缂佹挻娼崥搴″晙瑜版帊绔撮崠鏍у煂 [0, N*240)閵?
 */
static void go_page(int page)
{
    if (page < 0 || page >= UI_PAGE_COUNT) {
        return;
    }
    int cur = s.pos / UI_PAGE_W;
    int delta = mod_int(page - cur, UI_PAGE_COUNT);
    if (delta == 0) {
        return;
    }
    if (delta > UI_PAGE_COUNT / 2) {
        delta -= UI_PAGE_COUNT;
    }
    s.anim_from = s.pos;
    s.anim_to = s.pos + delta * UI_PAGE_W;
    s.anim_elapsed = 0;
    s.animating = true;
    s.page = page;   /* 妞ょ數鐖滈悙閫涚矤閸斻劎鏁炬稉鈧鈧慨瀣皑閸掑洤鍩岄惄顔界垼妞?*/
    s.hint = 0;
    s.hint_until = 0;
    s.scan_arm_until = 0;
    s.dirty = true;
    ESP_LOGI(TAG, "page -> %d", page);
}

/* ------------------------------------------------------------------ */
/* 濞撳弶鐓?                                                               */
/* ------------------------------------------------------------------ */
static void draw_page_at(int page, const gfx_band_t *b, int ox, bool settled)
{
    ui_canvas_t c = {.b = b, .ox = ox};
    int pressed = -1;
    if (settled && s.ges.state == UI_GES_DOWN &&
        (s.press.kind == UI_HIT_AP || s.press.kind == UI_HIT_AP_BODY)) {
        pressed = s.press.index;
    }
    ui_page_draw(page, &c, &s.model, scroll_of(page), -1, pressed,
                 (uint32_t)now_ms());
}

static void render_frame(void *ctx, const gfx_band_t *b)
{
    if (s.editor_open) {
        gfx_clip_reset();
        ui_canvas_t dc = {.b = b, .ox = 0};
        ui_page_draw_editor(&dc, &s.model);
        return;
    }
    (void)ctx;
    const int W = UI_PAGE_W;
    const int H = GFX_SCREEN_H;
    int off = cur_off();
    int idx = off / W;
    int frac = off - idx * W;
    int p0 = mod_int(idx, UI_PAGE_COUNT);
    int p1 = mod_int(idx + 1, UI_PAGE_COUNT);

    if (frac == 0) {
        draw_page_at(p0, b, 0, true);
    } else {
        gfx_clip_set(0, 0, W - frac, H);
        draw_page_at(p0, b, -frac, false);
        gfx_clip_set(W - frac, 0, W, H);
        draw_page_at(p1, b, W - frac, false);
        gfx_clip_reset();
    }

    /* 閸ュ搫鐣?chrome閿涙岸銆婇柈銊ュ煝鎼达箑濮?+ 妞ょ數鐖滃褝绱欐稉宥夋妞ょ敻娼板鎴濆З閿?*/
    ui_canvas_t dc = {.b = b, .ox = 0};
    ui_page_chrome(&dc, &s.model, off_page(off), (uint32_t)now_ms());
    ui_page_dots(&dc, off_page(off));
}

/* ------------------------------------------------------------------ */
/* 鏉堟挸鍙?                                                               */
/* ------------------------------------------------------------------ */
static bool page_settled(void)
{
    return !s.animating && !s.page_drag && (s.pos % UI_PAGE_W) == 0;
}

static void handle_tap(const ui_hit_t *hit)
{
    if (!page_settled()) {
        return;
    }
    ESP_LOGI(TAG, "tap page=%d hit=%d idx=%d", s.page, hit->kind, hit->index);

    switch (s.page) {
        case UI_PAGE_ATTACK:
            if (hit->kind == UI_HIT_START_STOP) {
                act_start_stop();
            } else if (hit->kind == UI_HIT_TARGET_CHIP) {
                go_page(UI_PAGE_AP);
            }
            break;
        case UI_PAGE_AP:
            if (hit->kind == UI_HIT_SCAN) {
                request_scan();
            } else if (hit->kind == UI_HIT_AP) {
                act_select(hit->index);
            } else if (hit->kind == UI_HIT_AP_BODY) {
                /* 閻愮顢戞稉璁崇秼娑撳秵鏁奸悩鑸碘偓渚婄礉閸欘亝褰佺粈鍝勫箵閻愮懓瀣€闁顢?*/
                s.hint = 1;
                s.hint_until = now_ms() + 2000;
            }
            break;
        case UI_PAGE_SETTINGS:
            if (hit->kind == UI_HIT_SET_ROW) {
                act_set_row(hit->index);
            }
            break;
        case UI_PAGE_CONTROL:
            if (hit->kind == UI_HIT_CFG_ROW) {
                config_row(hit->index);
            }
            break;
        default:
            break;
    }
    s.dirty = true;
}

static void page_release(void)
{
    int base = s.pos / UI_PAGE_W;
    int frac = s.pos - base * UI_PAGE_W;
    int dir;
    if (s.ges.vx <= -UI_PAGE_FLING_VX) {
        dir = 1;
    } else if (s.ges.vx >= UI_PAGE_FLING_VX) {
        dir = -1;
    } else if (frac > UI_PAGE_W / UI_PAGE_SWIPE_FRAC) {   /* 1/6 screen */
        dir = 1;
    } else if (frac > 0) {
        dir = -1;
    } else {
        dir = 0;
    }

    int to = s.pos;
    if (dir > 0) {
        to = s.pos + (UI_PAGE_W - frac);
    } else if (dir < 0) {
        to = s.pos - (frac > 0 ? frac : UI_PAGE_W);
    }
    s.anim_from = s.pos;
    s.anim_to = to;
    s.anim_elapsed = 0;
    s.animating = (to != s.pos);
    if (to != s.pos) {
        s.page = mod_int(to, UI_TOTAL_W) / UI_PAGE_W;   /* 妞ょ數鐖滈悙瑙勫絹閸撳秴鍨忛幑?*/
    }
    s.dirty = true;
}

static void input_handle(ui_gev_t ev)
{
    switch (ev) {
        case UI_GEV_DOWN:
            if (!ctl_on(CTL_SCREEN)) {
                break;   /* 鐏炲繐绠烽幒褍鍩楅崗鎶芥４閿涙艾鎷烽悾銉ㄐ曢幗?*/
            }
            s.last_activity_ms = now_ms();
            if (s.asleep) {
                /* 閹垰鐫嗛敍姘蓟閸戣鏁滈柋鎺炵礄600ms 閸愬懍琚卞▎鈩冨瘻娑撳绱?*/
                int64_t tnow = now_ms();
                if (s.wake_tap_ms > 0 && tnow - s.wake_tap_ms <= 600) {
                    s.wake_tap_ms = 0;
                    s.asleep = false;
                    gfx_display_sleep(false);
                    ESP_LOGI(TAG, "low power: screen on (double tap)");
                    s.dirty = true;
                } else {
                    s.wake_tap_ms = tnow;
                }
                break;
            }
            s.wake_tap_ms = 0;
            s.press.kind = UI_HIT_NONE;
            s.press.index = -1;
            s.press_stop_only = false;
            s.dragging = false;
            s.page_drag = false;
            s.press_ms = now_ms();
            if (s.editor_open) {
                s.press = ui_page_hit_editor(s.ges.x0, s.ges.y0);
                break;
            }
            if (page_settled()) {
                s.press = ui_page_hit(s.page, &s.model, scroll_of(s.page),
                                      s.ges.x0, s.ges.y0);
                if (page_scrollable() && ui_scroll_active(scroll_obj())) {
                    /* 閹靛婧€娑旂姵鍎婚敍姘灙鐞涖劏绻曢崷銊﹀劵閹勭泊閸斻劍妞傞敍宀€顑囨稉鈧稉瀣仯閹稿褰ч悽銊︽降閸掔婧?*/
                    ui_scroll_stop(scroll_obj());
                    s.press_stop_only = true;
                    s.dirty = true;
                }
            }
            break;

        case UI_GEV_DRAG_V:
            if (s.editor_open || s.page_drag || s.animating) {
                break;
            }
            /* 闂堢偞绮撮崝銊┿€夋稊鐔峰帒鐠佸摜鐝崥鎴炲珛閸旑煉绱濋悽銊︽降鐠囧棗鍩嗛垾婊€绗呴幏澶庣箲閸ョ偐鈧繃澧滈崝?*/
            bool can_scroll = page_scrollable();
            if (!can_scroll) {
                break;
            }
            if (!s.dragging) {
                s.drag_scroll0 = can_scroll ? scroll_of(s.page) : 0;
                ui_scroll_drag_begin(scroll_obj(), s.ges.y0);
                s.dragging = true;
            }
            ui_scroll_drag_to(scroll_obj(), s.ges.y);
            s.dirty = true;
            break;

        case UI_GEV_DRAG_H: {
            if (s.editor_open) {
                break;
            }
            if (!s.page_drag) {
                if (s.animating) {
                    /* 閹舵挷缍囧锝呮躬閸氭悂妾惃鍕€夐棃顫窗娴犲骸缍嬮崜宥嗗絻閸婇棿缍呯純顔炬埛缂侇厽瀚?*/
                    s.pos = cur_off();
                    s.animating = false;
                }
                s.page_drag = true;
                s.drag_x0 = s.ges.x0;
                s.drag_pos0 = s.pos;
            }
            int raw = s.drag_pos0 - (s.ges.x - s.drag_x0);
            s.pos = mod_int(raw, UI_TOTAL_W);
            s.dirty = true;
            break;
        }

        case UI_GEV_UP: {
            if (s.editor_open) {
                if (s.ges.tap) {
                    if (s.press.kind == UI_HIT_EDIT_ESC) {
                        s.editor_open = false;
                        s.dirty = true;
                    } else if (s.press.kind == UI_HIT_EDIT_KEY) {
                        editor_key(s.press.index);
                    }
                }
                break;
            }
                        if (s.dragging) {
                ui_scroll_drag_end(scroll_obj(), -s.ges.vy);
                s.dragging = false;
                break;
            }
            if (s.page_drag) {
                s.page_drag = false;
                page_release();
                break;
            }
            /* 5 击 ABOUT 的隐藏入口已移除：控制通道是普通页面 */

            /* DURATION 閻★妇澧栭梹鎸庡瘻閿涙碍澧﹀鈧亸蹇涙暛閻?*/
            if (s.press.kind == UI_HIT_SET_ROW && s.press.index == 0 &&
                s.page == UI_PAGE_SETTINGS && now_ms() - s.press_ms >= 700) {
                editor_open();
                break;
            }
            if (s.ges.tap && !s.press_stop_only && page_settled()) {
                handle_tap(&s.press);
            }
            break;
        }

        default:
            break;
    }
}

/* ------------------------------------------------------------------ */
/* BOOT 闁款喖鍘规惔?                                                        */
/* ------------------------------------------------------------------ */
static void boot_short(void)
{
    if (s.asleep) {
        s.asleep = false;
        gfx_display_backlight(true);
        s.last_activity_ms = now_ms();
        s.dirty = true;
        return;
    }
    if (!page_settled()) {
        return;
    }
    int next = (s.page + 1) % UI_PAGE_COUNT;
    go_page(next);
    ESP_LOGI(TAG, "boot short -> page %d", next);
}

static void boot_long(void)
{
    if (s.asleep) {
        s.asleep = false;
        gfx_display_backlight(true);
        s.last_activity_ms = now_ms();
        s.dirty = true;
        return;
    }
    ESP_LOGI(TAG, "boot long");
    if (s.page == UI_PAGE_AP) {
        request_scan();
    } else {
        act_start_stop();
    }
}

/* ------------------------------------------------------------------ */
/* 娴犺濮?                                                               */
/* ------------------------------------------------------------------ */
static void ui_task(void *arg)
{
    (void)arg;
    bool boot_prev = false;
    int64_t boot_down_ms = 0;
    int64_t next_render = 0;
    int64_t last_ms = now_ms();

    for (;;) {
        int64_t now = now_ms();
        int64_t now_us = esp_timer_get_time();

        /* 閻喎鐤勭敮褔妫块梾鏃撶礄濞撳弶鐓嬮張顒冮煩閼版妞?30~40ms閿涘瞼鏁ら崶鍝勭暰濮濄儵鏆辨导姘愁唨閸斻劎鏁鹃崣妯诲弮閿?*/
        int dt_ms = (int)(now - last_ms);
        if (dt_ms < 5) {
            dt_ms = 5;
        }
        if (dt_ms > 60) {
            dt_ms = 60;
        }
        last_ms = now;

        /* 閺佺増宓佽箛顐ゅ弾閿?0Hz 鐡掑啿顧?*/
        if (now - s.model_ms >= 100) {
            model_refresh();
            s.model_ms = now;
        }

        /* 鐟欙附鎳?*/
        uint16_t tx = 0;
        uint16_t ty = 0;
        bool down = gfx_touch_poll(&tx, &ty);
        int x = down ? UI_TOUCH_X((int)tx) : 0;
        int y = down ? UI_TOUCH_Y((int)ty) : 0;
        ui_gev_t ev = ui_gesture_update(&s.ges, down, x, y, now_us);
        if (ev != UI_GEV_NONE) {
            input_handle(ev);
        }

        /* BOOT 闁?*/
        bool boot = gfx_boot_button_pressed();
        if (boot && !boot_prev) {
            boot_down_ms = now;
        }
        if (!boot && boot_prev) {
            if (now - boot_down_ms >= UI_BOOT_LONG_MS) {
                boot_long();
            } else {
                boot_short();
            }
        }
        boot_prev = boot;

        /* 缂堝銆夐崥鎼佹閸斻劎鏁鹃敍姘卞殠閹勫絻閸?+ 缂佹挻娼弮璺哄絿濡€崇秺娴ｅ稄绱欓悳顖氳埌閿?*/
        if (s.animating) {
            s.anim_elapsed += dt_ms;
            if (s.anim_elapsed >= UI_PAGE_MS) {
                s.pos = mod_int(s.anim_to, UI_TOTAL_W);
                s.animating = false;
                s.page = s.pos / UI_PAGE_W;
            }
            s.dirty = true;
        }
        /* 閹锋牗瀚垮锝呫偨閸嬫粌婀い浣冪珶閻ｅ矉绱欓柅鐔峰閸欏牆绶㈢亸蹇ョ礆閺冩湹绡冪憰浣告倱濮濄儱缍嬮崜宥夈€夐敍灞芥儊閸掓瑥鎳℃稉顓熺ゴ鐠囨洑绱伴悽銊︽＋妞ょ绱?         * 閸氬本妞傞幐澶嗏偓婊冪秼閸撳秴浠犻崷銊ユ憿娑撯偓妞ょ鈧繂鍨忛幑銏℃暰閸戣崵娲伴弽鍥佸蹇ョ窗AP 妞?SEL閿涘瓔H 妞?ALL CH閿涘奔琚遍懓鍛鞍閺傘儯鈧?*/
        /* 閺傤厾鏁搁幁銏狀槻閿涙碍澹傞幓蹇曠波閺夌喎鎮楅幐澶婄摠娑撳娼甸惃鍕窗閺嶅洩鍤滈崝銊ョ磻閹?*/
        if (s.pending_auto && s.prev_scan && !s.model.scan_busy) {
            s.pending_auto = false;
            ui_cfg_reselect();
            bool safe = true;
            for (int i = 0; i < targets_sel_count(); i++) {
                target_ap_t ap;
                if (targets_get_sel_ap(i, &ap) == 0 && ap.band_5ghz) {
                    safe = false;
                    break;
                }
            }
            if (!safe) {
                ESP_LOGW(TAG, "auto resume skipped: 5G target (manual START required)");
            } else if (targets_sel_count() > 0) {
                int d = s_dur_list[s.dur_idx];
                char cmd[32];
                snprintf(cmd, sizeof(cmd), "start %d", d);
                ESP_LOGI(TAG, "auto resume: %s", cmd);
                cli_exec(cmd);
            }
        }
        s.prev_scan = s.model.scan_busy;

        if (s.auto_resume && s.model.running != s.prev_running) {
            s.prev_running = s.model.running;
            ui_cfg_save();
        }

        if (!s.animating && !s.page_drag && (s.pos % UI_PAGE_W) == 0) {
            int p = s.pos / UI_PAGE_W;
                    }

        /* 閸掓銆冮幆顖涒偓?*/
        bool moving = false;
        if (ui_scroll_active(&s.net_scroll)) {
            ui_scroll_tick(&s.net_scroll, dt_ms);
            moving = true;
        }
                bool animating = s.animating || s.page_drag || moving || s.dragging;
        if (s.low_power && !s.asleep && now - s.last_activity_ms >= 10000) {
            s.asleep = true;
            gfx_display_sleep(true);
            ESP_LOGI(TAG, "low power: screen off (10s idle)");
        }

        bool periodic = s.model.running || s.scanning;
        if (!s.asleep && s.disp_ok && (animating || s.dirty || now >= next_render)) {
            gfx_display_render(render_frame, NULL);
            s.dirty = false;
            next_render = now + (animating ? 40 : 250);
        }

        vTaskDelay(pdMS_TO_TICKS(UI_TICK_MS));
    }
}

int ui_get_duration(void)
{
    return s.dur_custom ? s.dur_custom_s : s_dur_list[s.dur_idx];
}

void ui_set_duration(int seconds)
{
    if (seconds < 1) seconds = 1;
    if (seconds > 9999) seconds = 9999;
    for (int i = 0; i < (int)(sizeof(s_dur_list) / sizeof(s_dur_list[0])); i++) {
        if (s_dur_list[i] == seconds) {
            s.dur_idx = i;
            s.dur_custom = false;
            s.dirty = true;
            return;
        }
    }
    s.dur_custom = true;
    s.dur_custom_s = (uint16_t)seconds;
    s.dur_idx = UI_DUR_COUNT - 1;
    ui_cfg_save_dur((uint32_t)seconds);
    s.dirty = true;
}
void ui_set_low_power(bool on)
{
    s.low_power = on;
    s.last_activity_ms = now_ms();
    if (!on) {
        s.asleep = false;
        gfx_display_backlight(true);
    }
    ui_cfg_save_lp(on);
    s.dirty = true;
    ESP_LOGI(TAG, "low power -> %d", (int)on);
}

void ui_start(void)
{
    memset(&s, 0, sizeof(s));
    s.page = UI_PAGE_ATTACK;
    s.pos = 0;
    s.animating = false;
    s.dur_idx = 3;   /* 姒涙顓?30s */
    ui_scroll_init(&s.net_scroll, 0);
    ui_gesture_init(&s.ges);

    s.disp_ok = (gfx_display_init() == ESP_OK);
    if (!s.disp_ok) {
        ESP_LOGE(TAG, "display init failed 閳?UI disabled (serial CLI still works)");
        return;
    }

    esp_err_t terr = gfx_touch_init();
    ESP_LOGI(TAG, "display ready, touch=%s (err=%s)",
             gfx_touch_ready() ? "yes" : "no", esp_err_to_name(terr));

    ui_cfg_load();          /* 閺傤厾鏁搁幁銏狀槻閿涙碍浠径宥夘暥濞?娣囷繝浜?閺冨爼鏆?閼奉亜濮╅柌宥呮儙 */
    uint32_t dur0;
    if (ui_cfg_load_dur(&dur0)) {   /* 鐏忓繘鏁惄妯尖€樼拋銈堢箖閻ㄥ嫯鍤滅€规矮绠熼弮鍫曟毐 */
        s.dur_custom = true;
        s.dur_custom_s = (int)dur0;
    }
    s.low_power = ui_cfg_load_lp();
    s.last_activity_ms = now_ms();
    gfx_display_backlight(true);
    model_refresh();
    s.model_ms = now_ms();
    s.prev_running = s.model.running;
    s.prev_scan = s.model.scan_busy;
    xTaskCreate(ui_task, "ui", 6144, NULL, 2, NULL);
}

