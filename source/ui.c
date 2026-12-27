#include "ui.h"
#include "font12.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* ============================================================================
 * Palette (Aligned with 3DSDrop dark slate & ocean blue visual language)
 * ============================================================================ */
#define COL_TOP_BG      RGB8(16, 20, 28)
#define COL_BOT_BG      RGB8(20, 24, 34)
#define COL_HEADER_BG   RGB8(36, 78, 130)
#define COL_CARD_BG     RGB8(24, 30, 42)
#define COL_CARD_ALT    RGB8(28, 35, 49)
#define COL_CARD_BD     RGB8(45, 55, 75)
#define COL_BTN_BG      RGB8(32, 39, 54)
#define COL_BTN_BD      RGB8(62, 74, 98)

#define COL_BLUE_BG     RGB8(37, 99, 235)
#define COL_BLUE_BD     RGB8(147, 197, 253)
#define COL_GREEN_BG    RGB8(16, 135, 100)
#define COL_GREEN_BD    RGB8(110, 231, 183)
#define COL_PURPLE_BG   RGB8(124, 58, 237)
#define COL_PURPLE_BD   RGB8(196, 181, 253)
#define COL_AMBER_BG    RGB8(154, 72, 12)
#define COL_AMBER_BD    RGB8(253, 186, 116)
#define COL_RED_BG      RGB8(185, 28, 28)
#define COL_RED_BD      RGB8(252, 165, 165)

#define COL_TEXT_MAIN   RGB8(240, 245, 252)
#define COL_TEXT_SUB    RGB8(205, 215, 230)
#define COL_TEXT_MUTED  RGB8(148, 163, 184)
#define COL_TEXT_OK     RGB8(110, 231, 183)
#define COL_TEXT_INFO   RGB8(147, 197, 253)
#define COL_TEXT_WARN   RGB8(251, 191, 36)
#define COL_TEXT_ERR    RGB8(248, 113, 113)

#define LIST_VISIBLE_ROWS 6
#define LOG_CAP           6
#define LOG_SHOW_LINES    3

typedef struct {
    UiLogLevel level;
    char       text[96];
} UiLogEntry;

typedef struct {
    int           x, y, w, h;
    UiTouchAction act;
} TouchRect;

static const TouchRect s_main_buttons[] = {
    { 10,  88, 148, 30, UI_ACT_APPLY   },
    { 164, 88,  72, 30, UI_ACT_NEW     },
    { 242, 88,  68, 30, UI_ACT_EDIT    },
    { 10, 124,  96, 28, UI_ACT_IMPORT  },
    { 112, 124, 96, 28, UI_ACT_BACKUP  },
    { 214, 124, 96, 28, UI_ACT_RESTORE }
};

static UiLogEntry s_logs[LOG_CAP];
static int        s_log_count = 0;
static bool       s_mcu_ready = false;

void ui_init(bool mcu_ready) {
    s_mcu_ready = mcu_ready;
    s_log_count = 0;
    memset(s_logs, 0, sizeof(s_logs));
}

void ui_log(UiLogLevel level, const char *fmt, ...) {
    UiLogEntry *slot;
    if (s_log_count < LOG_CAP) {
        slot = &s_logs[s_log_count++];
    } else {
        memmove(&s_logs[0], &s_logs[1], sizeof(UiLogEntry) * (LOG_CAP - 1));
        slot = &s_logs[LOG_CAP - 1];
    }
    slot->level = level;

    va_list ap;
    va_start(ap, fmt);
    vsnprintf(slot->text, sizeof(slot->text), fmt, ap);
    va_end(ap);
}

static u32 log_level_color(UiLogLevel lvl) {
    switch (lvl) {
        case UI_LOG_OK:   return COL_TEXT_OK;
        case UI_LOG_WARN: return COL_TEXT_WARN;
        case UI_LOG_ERR:  return COL_TEXT_ERR;
        default:          return COL_TEXT_INFO;
    }
}

static void draw_badge(gfxScreen_t scr, int x, int y, int w, int h,
                       u32 bg, u32 bd, u32 fg, const char *label) {
    fb_draw_card(scr, x, y, w, h, bg, bd);
    font12_draw_centered(scr, x, y, w, h, fg, label);
}

static void format_hex_preview(const uint8_t *data, size_t len, char *out, size_t out_sz) {
    size_t pos = 0;
    for (size_t i = 0; i < len && pos + 4 < out_sz; i++) {
        int n = snprintf(out + pos, out_sz - pos, "%s%02X", (i > 0) ? " " : "", data[i]);
        if (n <= 0) break;
        pos += (size_t)n;
    }
    if (pos < out_sz) out[pos] = '\0';
}

/* ============================================================================
 * Top Screen Renderer (400 x 240)
 * ============================================================================ */
static void draw_top_screen(const WifiProfileList *list,
                            int selected,
                            const WifiConnectReport *net,
                            const char *cfg_svc,
                            bool backup_exists,
                            const char *busy_banner,
                            float busy_progress) {
    /* Background + top header bar */
    fb_fill_rect(GFX_TOP, 0, 0, 400, 240, COL_TOP_BG);
    fb_fill_rect(GFX_TOP, 0, 0, 400, 24, COL_HEADER_BG);
    font12_draw_line(GFX_TOP, 10, 6, 140, RGB8(255, 255, 255), "3DS Wi-Fi Manager");

    /* Service & backup status tags in header */
    char svc_tag[24];
    snprintf(svc_tag, sizeof(svc_tag), "%s", (cfg_svc && cfg_svc[0]) ? cfg_svc : "无权限");
    draw_badge(GFX_TOP, 152, 4, 44, 16,
               (cfg_svc && strcmp(cfg_svc, "none") != 0) ? RGB8(22, 101, 52) : COL_RED_BG,
               (cfg_svc && strcmp(cfg_svc, "none") != 0) ? COL_GREEN_BD : COL_RED_BD,
               RGB8(255, 255, 255), svc_tag);

    draw_badge(GFX_TOP, 200, 4, 48, 16,
               backup_exists ? RGB8(30, 64, 175) : RGB8(71, 85, 105),
               backup_exists ? COL_BLUE_BD : RGB8(100, 116, 139),
               RGB8(255, 255, 255), backup_exists ? "已备份" : "未备份");

    fb_draw_topbar_status(s_mcu_ready);

    /* Card 1: Live Wi-Fi status & busy progress (x=10, y=30, w=380, h=46) */
    fb_draw_card(GFX_TOP, 10, 30, 380, 46, COL_CARD_BG, COL_CARD_BD);

    bool online = (net != NULL && net->connected);
    fb_draw_wifi_bars(GFX_TOP, 18, 37, net ? net->wifi_strength : 0, online);

    draw_badge(GFX_TOP, 38, 35, 40, 16,
               online ? RGB8(20, 83, 45) : RGB8(113, 63, 18),
               online ? COL_GREEN_BD : COL_AMBER_BD,
               online ? COL_TEXT_OK : COL_TEXT_WARN,
               online ? "在线" : "离线");

    char net_line[128];
    if (online) {
        const char *ssid = (net->active_ssid[0] != '\0') ? net->active_ssid : "已连接";
        snprintf(net_line, sizeof(net_line), "网络: %s", ssid);
        font12_draw_line(GFX_TOP, 84, 37, 196, COL_TEXT_MAIN, net_line);

        char ip_line[32];
        snprintf(ip_line, sizeof(ip_line), "IP: %s", net->ip_str);
        font12_draw_line(GFX_TOP, 282, 37, 102, COL_TEXT_OK, ip_line);
    } else {
        font12_draw_line(GFX_TOP, 84, 37, 196, COL_TEXT_WARN, "当前未连接到 Wi-Fi");
        char st_line[32];
        snprintf(st_line, sizeof(st_line), "AC状态: %lu",
                 net ? (unsigned long)net->ac_status : 0UL);
        font12_draw_line(GFX_TOP, 290, 37, 94, COL_TEXT_MUTED, st_line);
    }

    /* Second line of status card: busy bar OR error OR slot 3 summary */
    if (busy_banner && busy_banner[0] != '\0') {
        font12_draw_line(GFX_TOP, 18, 56, 232, COL_TEXT_WARN, busy_banner);
        fb_draw_progress(GFX_TOP, 254, 57, 128, 12, busy_progress,
                         RGB8(56, 189, 248), RGB8(34, 40, 52), RGB8(70, 82, 105));
    } else if (net && !online && net->last_error != 0) {
        char err_line[96];
        snprintf(err_line, sizeof(err_line), "上次连接错误: 0x%08lX (详情 0x%08lX)",
                 (unsigned long)net->last_error, (unsigned long)net->detail_error);
        font12_draw_line(GFX_TOP, 18, 56, 364, COL_TEXT_ERR, err_line);
    } else {
        font12_draw_line(GFX_TOP, 18, 56, 364, COL_TEXT_MUTED,
                         "目标槽位: 槽位 3 (0x00080002) · UTF-8 中文直写 · 免重启热切换");
    }

    /* Card 2: Wi-Fi Profile List (x=10, y=82, w=380, h=150) */
    fb_draw_card(GFX_TOP, 10, 82, 380, 150, COL_CARD_BG, COL_CARD_BD);
    fb_fill_rect(GFX_TOP, 11, 83, 378, 18, RGB8(30, 38, 54));
    fb_fill_rect(GFX_TOP, 11, 101, 378, 1, COL_CARD_BD);

    char list_hdr[64];
    snprintf(list_hdr, sizeof(list_hdr), "SD 卡配置列表 (共 %u 条)",
             list ? (unsigned)list->count : 0U);
    font12_draw_line(GFX_TOP, 18, 86, 240, COL_TEXT_INFO, list_hdr);

    if (list && list->count > 0) {
        char pos_hdr[48];
        snprintf(pos_hdr, sizeof(pos_hdr), "第 %d / %u 项", selected + 1, (unsigned)list->count);
        int pw = font12_measure_text(pos_hdr);
        font12_draw_line(GFX_TOP, 382 - pw, 86, pw + 4, COL_TEXT_MUTED, pos_hdr);
    }

    if (!list || list->count == 0) {
        font12_draw_text(GFX_TOP, 26, 126, 348, COL_TEXT_MUTED,
                         "暂无 Wi-Fi 配置。\n按 [X] 使用软件键盘新建配置（支持中文 SSID），\n或按 [Y] 从当前 NAND 槽位 3 直接导入。");
        return;
    }

    int total = (int)list->count;
    if (selected < 0) selected = 0;
    if (selected >= total) selected = total - 1;

    int start = 0;
    if (total > LIST_VISIBLE_ROWS) {
        start = selected - (LIST_VISIBLE_ROWS / 2);
        if (start < 0) start = 0;
        if (start + LIST_VISIBLE_ROWS > total) start = total - LIST_VISIBLE_ROWS;
    }
    int end = start + LIST_VISIBLE_ROWS;
    if (end > total) end = total;

    bool has_scroll = (total > LIST_VISIBLE_ROWS);
    int row_w = has_scroll ? 366 : 372;

    for (int i = start; i < end; i++) {
        int slot_idx = i - start;
        int y = 105 + slot_idx * 20;
        bool is_sel = (i == selected);
        const WifiProfile *p = &list->items[i];

        if (is_sel) {
            fb_fill_rect(GFX_TOP, 14, y, row_w, 19, COL_BLUE_BG);
            fb_fill_rect(GFX_TOP, 14, y, 3, 19, COL_BLUE_BD);
        } else if (slot_idx & 1) {
            fb_fill_rect(GFX_TOP, 14, y, row_w, 19, COL_CARD_ALT);
        }

        char row_label[96];
        snprintf(row_label, sizeof(row_label), "%02d. %s", i + 1, p->name);
        bool is_utf8 = profiles_has_non_ascii(p->ssid, p->ssid_len);

        int right_edge = 14 + row_w - 4;
        /* IP mode tag */
        int ip_w = 34;
        int ip_x = right_edge - ip_w;
        draw_badge(GFX_TOP, ip_x, y + 2, ip_w, 15,
                   p->dhcp ? RGB8(30, 41, 59) : RGB8(113, 63, 18),
                   p->dhcp ? RGB8(71, 85, 105) : COL_AMBER_BD,
                   p->dhcp ? COL_TEXT_SUB : COL_TEXT_WARN,
                   p->dhcp ? "DHCP" : "静态");

        /* Security tag */
        int sec_w = 64;
        int sec_x = ip_x - sec_w - 4;
        draw_badge(GFX_TOP, sec_x, y + 2, sec_w, 15,
                   is_sel ? RGB8(29, 78, 216) : RGB8(30, 41, 59),
                   is_sel ? COL_BLUE_BD : RGB8(71, 85, 105),
                   RGB8(255, 255, 255),
                   wifi_security_short_name(p->security));

        int text_right = sec_x - 6;
        if (is_utf8) {
            int u8_w = 34;
            int u8_x = sec_x - u8_w - 4;
            draw_badge(GFX_TOP, u8_x, y + 2, u8_w, 15,
                       RGB8(14, 116, 144), RGB8(103, 232, 249),
                       RGB8(255, 255, 255), "UTF8");
            text_right = u8_x - 6;
        }

        font12_draw_line(GFX_TOP, 22, y + 3, text_right - 22,
                         is_sel ? RGB8(255, 255, 255) : COL_TEXT_MAIN,
                         row_label);
    }

    /* Scrollbar track & thumb */
    if (has_scroll) {
        int track_x = 383, track_y = 105, track_h = 120;
        fb_fill_rect(GFX_TOP, track_x, track_y, 3, track_h, RGB8(36, 44, 62));
        int thumb_h = (track_h * LIST_VISIBLE_ROWS) / total;
        if (thumb_h < 14) thumb_h = 14;
        int max_start = total - LIST_VISIBLE_ROWS;
        int thumb_y = track_y + ((track_h - thumb_h) * start) / max_start;
        fb_fill_rect(GFX_TOP, track_x, thumb_y, 3, thumb_h, COL_BLUE_BD);
    }
}

/* ============================================================================
 * Bottom Screen Renderer (320 x 240)
 * ============================================================================ */
static void draw_bottom_screen(const WifiProfileList *list, int selected, bool backup_exists) {
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);

    /* Card 1: Selected Profile Detail Card (x=10, y=8, w=300, h=74) */
    fb_draw_card(GFX_BOTTOM, 10, 8, 300, 74, COL_CARD_BG, COL_CARD_BD);

    if (list && list->count > 0 && selected >= 0 && selected < (int)list->count) {
        const WifiProfile *p = &list->items[selected];
        bool is_utf8 = profiles_has_non_ascii(p->ssid, p->ssid_len);

        font12_draw_line(GFX_BOTTOM, 18, 13, 232, COL_TEXT_MAIN, p->name);
        draw_badge(GFX_BOTTOM, 254, 11, 48, 16,
                   is_utf8 ? RGB8(14, 116, 144) : RGB8(30, 41, 59),
                   is_utf8 ? RGB8(103, 232, 249) : RGB8(71, 85, 105),
                   RGB8(255, 255, 255),
                   is_utf8 ? "UTF-8" : "ASCII");

        char ssid_line[80];
        snprintf(ssid_line, sizeof(ssid_line), "SSID: %s", (const char *)p->ssid);
        font12_draw_line(GFX_BOTTOM, 18, 30, 224, COL_TEXT_INFO, ssid_line);

        char len_str[20];
        snprintf(len_str, sizeof(len_str), "%u/32B", (unsigned)p->ssid_len);
        int lw = font12_measure_text(len_str);
        font12_draw_line(GFX_BOTTOM, 302 - lw, 30, lw + 2, COL_TEXT_MUTED, len_str);

        char sec_line[96];
        size_t plen = strlen(p->password);
        if (p->security == WIFI_SEC_OPEN) {
            snprintf(sec_line, sizeof(sec_line), "加密: OPEN (无密码)    MTU: %u", (unsigned)p->mtu);
        } else {
            snprintf(sec_line, sizeof(sec_line), "加密: %s   密码: ******** (%uB)",
                     wifi_security_short_name(p->security), (unsigned)plen);
        }
        font12_draw_line(GFX_BOTTOM, 18, 47, 284, COL_TEXT_SUB, sec_line);

        char net_line[96];
        if (p->dhcp) {
            if (p->auto_dns) {
                snprintf(net_line, sizeof(net_line), "网络: DHCP 自动获取 IP 与 DNS");
            } else {
                char d1[16], d2[16];
                profiles_format_ipv4(p->dns1, d1);
                profiles_format_ipv4(p->dns2, d2);
                snprintf(net_line, sizeof(net_line), "DHCP  DNS: %s / %s", d1, d2);
            }
        } else {
            char ip[16], gw[16], d1[16];
            profiles_format_ipv4(p->ip, ip);
            profiles_format_ipv4(p->gateway, gw);
            profiles_format_ipv4(p->dns1, d1);
            snprintf(net_line, sizeof(net_line), "IP:%s 网关:%s DNS:%s", ip, gw, p->auto_dns ? "自动" : d1);
        }
        font12_draw_line(GFX_BOTTOM, 18, 63, 284, COL_TEXT_MUTED, net_line);
    } else {
        font12_draw_centered(GFX_BOTTOM, 10, 8, 300, 74, COL_TEXT_MUTED, "未选中任何配置 (请按 X 新建或 Y 导入)");
    }

    /* Action Buttons Row 1 (y=88, h=30) */
    fb_draw_card(GFX_BOTTOM, 10, 88, 148, 30, COL_GREEN_BG, COL_GREEN_BD);
    font12_draw_centered(GFX_BOTTOM, 10, 88, 148, 30, RGB8(255, 255, 255), "[A] 写入槽3并连接");

    fb_draw_card(GFX_BOTTOM, 164, 88, 72, 30, COL_BLUE_BG, COL_BLUE_BD);
    font12_draw_centered(GFX_BOTTOM, 164, 88, 72, 30, RGB8(255, 255, 255), "[X] 新建");

    fb_draw_card(GFX_BOTTOM, 242, 88, 68, 30, COL_PURPLE_BG, COL_PURPLE_BD);
    font12_draw_centered(GFX_BOTTOM, 242, 88, 68, 30, RGB8(255, 255, 255), "[B] 编辑");

    /* Action Buttons Row 2 (y=124, h=28) */
    fb_draw_card(GFX_BOTTOM, 10, 124, 96, 28, COL_BTN_BG, COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 10, 124, 96, 28, COL_TEXT_MAIN, "[Y] 导入槽3");

    fb_draw_card(GFX_BOTTOM, 112, 124, 96, 28, COL_BTN_BG, COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 112, 124, 96, 28, COL_TEXT_MAIN, "[L] 备份槽3");

    fb_draw_card(GFX_BOTTOM, 214, 124, 96, 28,
                 backup_exists ? COL_AMBER_BG : COL_BTN_BG,
                 backup_exists ? COL_AMBER_BD : RGB8(52, 62, 82));
    font12_draw_centered(GFX_BOTTOM, 214, 124, 96, 28,
                         backup_exists ? RGB8(255, 255, 255) : COL_TEXT_MUTED,
                         "[R] 恢复备份");

    /* Activity Log Card (x=10, y=158, w=300, h=58) */
    fb_draw_card(GFX_BOTTOM, 10, 158, 300, 58, COL_CARD_BG, COL_CARD_BD);
    int first = (s_log_count > LOG_SHOW_LINES) ? (s_log_count - LOG_SHOW_LINES) : 0;
    for (int i = first; i < s_log_count; i++) {
        int row = i - first;
        int ly = 164 + row * 16;
        u32 col = log_level_color(s_logs[i].level);
        fb_fill_rect(GFX_BOTTOM, 17, ly + 4, 4, 4, col);
        font12_draw_line(GFX_BOTTOM, 26, ly, 276, col, s_logs[i].text);
    }
    if (s_log_count == 0) {
        font12_draw_line(GFX_BOTTOM, 18, 180, 284, COL_TEXT_MUTED, "就绪，请选择配置后按 A 写入并测试连接");
    }

    /* Footer hint */
    font12_draw_centered(GFX_BOTTOM, 8, 220, 304, 16, COL_TEXT_MUTED,
                         "[上/下] 选择   [SELECT] 删除   [START] 退出");
}

void ui_render(const WifiProfileList *list,
               int selected,
               const WifiConnectReport *net,
               const char *cfg_svc,
               bool backup_exists,
               const char *busy_banner,
               float busy_progress) {
    /* Anti-flicker rule (from 3DSDrop): ALWAYS draw BOTH top and bottom
     * framebuffers before calling gfxFlushBuffers() + gfxSwapBuffers(). */
    draw_top_screen(list, selected, net, cfg_svc, backup_exists, busy_banner, busy_progress);
    draw_bottom_screen(list, selected, backup_exists);
    gfxFlushBuffers();
    gfxSwapBuffers();
}

void ui_render_sync(const WifiProfileList *list,
                    int selected,
                    const WifiConnectReport *net,
                    const char *cfg_svc,
                    bool backup_exists,
                    const char *busy_banner,
                    float busy_progress) {
    /* Push identical frame into BOTH front and back double-buffers. */
    for (int i = 0; i < 2; i++) {
        ui_render(list, selected, net, cfg_svc, backup_exists, busy_banner, busy_progress);
        gspWaitForVBlank();
    }
}

UiTouchAction ui_hit_test_main(int tx, int ty) {
    size_t n = sizeof(s_main_buttons) / sizeof(s_main_buttons[0]);
    for (size_t i = 0; i < n; i++) {
        const TouchRect *r = &s_main_buttons[i];
        if (tx >= r->x && tx <= r->x + r->w && ty >= r->y && ty <= r->y + r->h) {
            return r->act;
        }
    }
    return UI_ACT_NONE;
}

/* ============================================================================
 * Modal Confirmation Dialog (Flicker-free double-buffered)
 * ============================================================================ */
bool ui_confirm(const WifiProfileList *list,
                int selected,
                const WifiConnectReport *net,
                const char *cfg_svc,
                bool backup_exists,
                const char *title,
                const char *line1,
                const char *line2,
                bool danger) {
    int dirty = 2;

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.py >= 148 && tp.py <= 182) {
                if (tp.px >= 28 && tp.px <= 152) return true;
                if (tp.px >= 168 && tp.px <= 292) return false;
            }
        }
        if (kDown & KEY_A) return true;
        if (kDown & (KEY_B | KEY_START)) return false;

        if (dirty > 0) {
            dirty--;
            draw_top_screen(list, selected, net, cfg_svc, backup_exists, NULL, 0.0f);

            fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);
            fb_draw_card(GFX_BOTTOM, 16, 36, 288, 166, COL_CARD_BG,
                         danger ? COL_RED_BD : COL_AMBER_BD);
            fb_fill_rect(GFX_BOTTOM, 17, 37, 286, 26,
                         danger ? COL_RED_BG : COL_AMBER_BG);
            font12_draw_centered(GFX_BOTTOM, 17, 37, 286, 26,
                                 RGB8(255, 255, 255), title ? title : "请确认操作");

            if (line1) font12_draw_line(GFX_BOTTOM, 28, 78, 264, COL_TEXT_MAIN, line1);
            if (line2) font12_draw_line(GFX_BOTTOM, 28, 100, 264, COL_TEXT_SUB, line2);

            fb_draw_card(GFX_BOTTOM, 28, 148, 124, 34,
                         danger ? COL_RED_BG : COL_GREEN_BG,
                         danger ? COL_RED_BD : COL_GREEN_BD);
            font12_draw_centered(GFX_BOTTOM, 28, 148, 124, 34, RGB8(255, 255, 255), "[A] 确认");

            fb_draw_card(GFX_BOTTOM, 168, 148, 124, 34, COL_BTN_BG, COL_BTN_BD);
            font12_draw_centered(GFX_BOTTOM, 168, 148, 124, 34, COL_TEXT_MAIN, "[B] 取消");

            gfxFlushBuffers();
            gfxSwapBuffers();
        }
        gspWaitForVBlank();
    }
    return false;
}

/* ============================================================================
 * 3DS Software Keyboard (swkbd) — Full UTF-8 Preserved (No ASCII Filter)
 * Restores double-buffering immediately after returning from swkbd applet.
 * ============================================================================ */
static bool prompt_swkbd_utf8(const char *hint,
                              const char *initial,
                              char *out_buf,
                              size_t out_buf_size,
                              int max_input_chars,
                              bool is_password,
                              bool is_numpad) {
    SwkbdState swkbd;
    swkbdInit(&swkbd,
              is_numpad ? SWKBD_TYPE_NUMPAD : SWKBD_TYPE_NORMAL,
              2,
              max_input_chars);

    swkbdSetHintText(&swkbd, hint ? hint : "");
    if (initial && initial[0] != '\0') {
        swkbdSetInitialText(&swkbd, initial);
    }
    if (is_password) {
        swkbdSetPasswordMode(&swkbd, SWKBD_PASSWORD_HIDE_DELAY);
    }
    if (is_numpad) {
        swkbdSetNumpadKeys(&swkbd, '.', 0);
    }
    swkbdSetValidation(&swkbd, SWKBD_ANYTHING, 0, 0);
    swkbdSetFeatures(&swkbd, SWKBD_ALLOW_HOME | SWKBD_ALLOW_RESET);

    char raw_utf8[256];
    memset(raw_utf8, 0, sizeof(raw_utf8));

    SwkbdButton btn = swkbdInputText(&swkbd, raw_utf8, sizeof(raw_utf8));

    /* Restore double buffering immediately after applet resumes (prevents post-swkbd flicker). */
    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);

    if (btn != SWKBD_BUTTON_CONFIRM) {
        return false;
    }

    size_t len = strlen(raw_utf8);
    if (len >= out_buf_size) {
        return false;
    }
    memcpy(out_buf, raw_utf8, len + 1);
    return true;
}

enum {
    ED_NAME = 0,
    ED_SSID,
    ED_SECURITY,
    ED_PASSWORD,
    ED_DHCP,
    ED_IP,
    ED_SUBNET,
    ED_GATEWAY,
    ED_AUTO_DNS,
    ED_DNS1,
    ED_DNS2,
    ED_COUNT
};

#define ED_VISIBLE_ROWS 8

static void draw_editor_screens(const WifiProfile *p,
                                int cursor,
                                bool is_edit,
                                const char *cfg_svc,
                                bool backup_exists,
                                const char *err_msg) {
    /* Top screen: Live draft preview & UTF-8 byte inspection */
    fb_fill_rect(GFX_TOP, 0, 0, 400, 240, COL_TOP_BG);
    fb_fill_rect(GFX_TOP, 0, 0, 400, 24, COL_HEADER_BG);
    font12_draw_line(GFX_TOP, 10, 6, 280, RGB8(255, 255, 255),
                     is_edit ? "编辑 Wi-Fi 配置 (支持 UTF-8 中文)" : "新建 Wi-Fi 配置 (支持 UTF-8 中文)");
    fb_draw_topbar_status(s_mcu_ready);

    fb_draw_card(GFX_TOP, 12, 34, 376, 114, COL_CARD_BG, COL_CARD_BD);
    font12_draw_line(GFX_TOP, 22, 42, 356, COL_TEXT_INFO, "配置实时预览:");

    char line[128];
    snprintf(line, sizeof(line), "备注名称: %s", p->name[0] ? p->name : "<未填写>");
    font12_draw_line(GFX_TOP, 22, 60, 356, COL_TEXT_MAIN, line);

    snprintf(line, sizeof(line), "Wi-Fi SSID: %s  (%u/32 字节)",
             p->ssid_len > 0 ? (const char *)p->ssid : "<未填写>", (unsigned)p->ssid_len);
    font12_draw_line(GFX_TOP, 22, 78, 356,
                     p->ssid_len > 0 ? COL_TEXT_OK : COL_TEXT_WARN, line);

    if (p->ssid_len > 0 && profiles_has_non_ascii(p->ssid, p->ssid_len)) {
        char hex[96];
        format_hex_preview(p->ssid, p->ssid_len, hex, sizeof(hex));
        snprintf(line, sizeof(line), "UTF-8 原始字节: %s", hex);
        font12_draw_line(GFX_TOP, 22, 96, 356, RGB8(103, 232, 249), line);
    } else {
        snprintf(line, sizeof(line), "加密方式: %s   密码长度: %u 字节",
                 wifi_security_to_string(p->security), (unsigned)strlen(p->password));
        font12_draw_line(GFX_TOP, 22, 96, 356, COL_TEXT_SUB, line);
    }

    char ip_s[16], gw_s[16], d1_s[16];
    profiles_format_ipv4(p->ip, ip_s);
    profiles_format_ipv4(p->gateway, gw_s);
    profiles_format_ipv4(p->dns1, d1_s);
    if (p->dhcp) {
        snprintf(line, sizeof(line), "网络参数: DHCP 自动 IP · DNS: %s",
                 p->auto_dns ? "自动" : d1_s);
    } else {
        snprintf(line, sizeof(line), "静态 IP: %s  网关: %s  DNS: %s",
                 ip_s, gw_s, p->auto_dns ? "自动" : d1_s);
    }
    font12_draw_line(GFX_TOP, 22, 114, 356, COL_TEXT_MUTED, line);

    snprintf(line, sizeof(line), "当前服务: %s   槽位 3 备份: %s",
             cfg_svc ? cfg_svc : "none", backup_exists ? "已存在" : "首次写入自动备份");
    font12_draw_line(GFX_TOP, 22, 130, 356, COL_TEXT_MUTED, line);

    /* Bottom info card on top screen */
    fb_draw_card(GFX_TOP, 12, 156, 376, 72, COL_CARD_BG, COL_CARD_BD);
    if (err_msg && err_msg[0] != '\0') {
        font12_draw_line(GFX_TOP, 22, 166, 356, COL_TEXT_ERR, "校验错误:");
        font12_draw_text(GFX_TOP, 22, 184, 356, COL_TEXT_WARN, err_msg);
    } else {
        font12_draw_text(GFX_TOP, 22, 164, 356, COL_TEXT_SUB,
                         "提示: 调用 swkbd 输入时会完整保留 UTF-8 字节，\n"
                         "可直接配合中文输入法补丁输入中文 SSID（最长 32 字节，约 10 个汉字）。\n"
                         "WPA/WPA2 将自动使用 PBKDF2-HMAC-SHA1 (4096次) 生成 PMK。");
    }

    /* Bottom screen: Scrollable editor list + sticky Save/Cancel buttons */
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);
    fb_draw_card(GFX_BOTTOM, 8, 8, 304, 174, COL_CARD_BG, COL_CARD_BD);

    int start = 0;
    if (cursor >= ED_VISIBLE_ROWS) {
        start = cursor - ED_VISIBLE_ROWS + 1;
    }
    if (start + ED_VISIBLE_ROWS > ED_COUNT) {
        start = ED_COUNT - ED_VISIBLE_ROWS;
    }
    if (start < 0) start = 0;

    char sub_s[16], d2_s[16];
    profiles_format_ipv4(p->subnet, sub_s);
    profiles_format_ipv4(p->dns2, d2_s);

    static const char *const k_labels[ED_COUNT] = {
        "备注名称", "Wi-Fi SSID", "加密方式", "Wi-Fi 密码",
        "IP 获取", "静态 IP", "子网掩码", "默认网关",
        "DNS 方式", "首选 DNS", "备用 DNS"
    };

    for (int row = 0; row < ED_VISIBLE_ROWS; row++) {
        int idx = start + row;
        if (idx >= ED_COUNT) break;
        int y = 12 + row * 21;
        bool is_cur = (idx == cursor);

        if (is_cur) {
            fb_fill_rect(GFX_BOTTOM, 12, y, 296, 19, COL_BLUE_BG);
            fb_fill_rect(GFX_BOTTOM, 12, y, 3, 19, COL_BLUE_BD);
        } else if (row & 1) {
            fb_fill_rect(GFX_BOTTOM, 12, y, 296, 19, COL_CARD_ALT);
        }

        font12_draw_line(GFX_BOTTOM, 18, y + 3, 76,
                         is_cur ? RGB8(255, 255, 255) : COL_TEXT_SUB, k_labels[idx]);

        char val[96];
        bool dimmed = false;
        switch (idx) {
            case ED_NAME:
                snprintf(val, sizeof(val), "%s", p->name[0] ? p->name : "<点击输入>");
                break;
            case ED_SSID:
                snprintf(val, sizeof(val), "%s", p->ssid_len ? (const char *)p->ssid : "<必填 UTF-8>");
                break;
            case ED_SECURITY:
                snprintf(val, sizeof(val), "< %s >", wifi_security_short_name(p->security));
                break;
            case ED_PASSWORD:
                if (p->security == WIFI_SEC_OPEN) {
                    snprintf(val, sizeof(val), "<开放网络无需密码>");
                    dimmed = true;
                } else if (p->password[0]) {
                    snprintf(val, sizeof(val), "******** (%uB)", (unsigned)strlen(p->password));
                } else {
                    snprintf(val, sizeof(val), "<点击输入密码>");
                }
                break;
            case ED_DHCP:
                snprintf(val, sizeof(val), "< %s >", p->dhcp ? "DHCP 自动" : "手动静态 IP");
                break;
            case ED_IP:
                snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP 自动>" : ip_s);
                dimmed = p->dhcp;
                break;
            case ED_SUBNET:
                snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP 自动>" : sub_s);
                dimmed = p->dhcp;
                break;
            case ED_GATEWAY:
                snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP 自动>" : gw_s);
                dimmed = p->dhcp;
                break;
            case ED_AUTO_DNS:
                snprintf(val, sizeof(val), "< %s >", p->auto_dns ? "自动获取" : "手动指定");
                break;
            case ED_DNS1:
                snprintf(val, sizeof(val), "%s", p->auto_dns ? "<自动>" : d1_s);
                dimmed = p->auto_dns;
                break;
            case ED_DNS2:
                snprintf(val, sizeof(val), "%s", p->auto_dns ? "<自动>" : d2_s);
                dimmed = p->auto_dns;
                break;
            default:
                val[0] = '\0';
                break;
        }

        u32 vcol = is_cur ? RGB8(255, 255, 255) : (dimmed ? COL_TEXT_MUTED : COL_TEXT_OK);
        font12_draw_line(GFX_BOTTOM, 98, y + 3, 204, vcol, val);
    }

    /* Sticky bottom buttons: Save (Y / touch) & Cancel (B / touch) */
    fb_draw_card(GFX_BOTTOM, 10, 188, 146, 30, COL_GREEN_BG, COL_GREEN_BD);
    font12_draw_centered(GFX_BOTTOM, 10, 188, 146, 30, RGB8(255, 255, 255), "[Y] 保存配置");

    fb_draw_card(GFX_BOTTOM, 164, 188, 146, 30, COL_BTN_BG, COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 164, 188, 146, 30, COL_TEXT_MAIN, "[B] 取消返回");

    font12_draw_centered(GFX_BOTTOM, 8, 222, 304, 14, COL_TEXT_MUTED,
                         "[A] 编辑输入   [左/右] 切换选项   [上/下] 移动");

    gfxFlushBuffers();
    gfxSwapBuffers();
}

static void edit_ipv4_field(const char *hint, uint8_t ip[4], char *err_msg, size_t err_sz) {
    char cur[16];
    profiles_format_ipv4(ip, cur);
    char input[32] = {0};
    if (!prompt_swkbd_utf8(hint, profiles_ipv4_is_zero(ip) ? "" : cur,
                           input, sizeof(input), 15, false, true)) {
        return;
    }
    uint8_t parsed[4];
    if (profiles_parse_ipv4(input, parsed)) {
        memcpy(ip, parsed, 4);
        err_msg[0] = '\0';
    } else {
        snprintf(err_msg, err_sz, "IPv4 地址格式无效 (示例: 192.168.1.50)");
    }
}

bool ui_run_profile_editor(WifiProfile *profile,
                           bool is_edit,
                           const char *cfg_svc,
                           bool backup_exists) {
    if (!profile) return false;

    WifiProfile draft;
    if (is_edit) {
        draft = *profile;
    } else {
        profiles_init_default(&draft);
    }

    int cursor = is_edit ? ED_NAME : ED_SSID;
    char err_msg[96] = {0};
    int dirty = 2;

    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);

    while (aptMainLoop()) {
        if (dirty > 0) {
            dirty--;
            draw_editor_screens(&draft, cursor, is_edit, cfg_svc, backup_exists, err_msg);
        }

        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.py >= 188 && tp.py <= 218) {
                if (tp.px >= 10 && tp.px <= 156) {
                    kDown |= KEY_Y;
                } else if (tp.px >= 164 && tp.px <= 310) {
                    kDown |= KEY_B;
                }
            } else if (tp.px >= 12 && tp.px <= 308 && tp.py >= 12 && tp.py < 12 + ED_VISIBLE_ROWS * 21) {
                int start = 0;
                if (cursor >= ED_VISIBLE_ROWS) start = cursor - ED_VISIBLE_ROWS + 1;
                if (start + ED_VISIBLE_ROWS > ED_COUNT) start = ED_COUNT - ED_VISIBLE_ROWS;
                if (start < 0) start = 0;
                int tapped = start + (tp.py - 12) / 21;
                if (tapped >= 0 && tapped < ED_COUNT) {
                    if (tapped == cursor) {
                        kDown |= KEY_A;
                    } else {
                        cursor = tapped;
                        dirty = 2;
                    }
                }
            }
        }

        if (kDown & KEY_UP) {
            cursor = (cursor + ED_COUNT - 1) % ED_COUNT;
            dirty = 2;
        } else if (kDown & KEY_DOWN) {
            cursor = (cursor + 1) % ED_COUNT;
            dirty = 2;
        } else if (kDown & (KEY_LEFT | KEY_RIGHT)) {
            if (cursor == ED_SECURITY) {
                draft.security = wifi_security_next_ui(draft.security);
                dirty = 2;
            } else if (cursor == ED_DHCP) {
                draft.dhcp = !draft.dhcp;
                if (!draft.dhcp && profiles_ipv4_is_zero(draft.subnet)) {
                    profiles_parse_ipv4("255.255.255.0", draft.subnet);
                }
                dirty = 2;
            } else if (cursor == ED_AUTO_DNS) {
                draft.auto_dns = !draft.auto_dns;
                dirty = 2;
            }
        } else if (kDown & KEY_B) {
            return false;
        } else if (kDown & KEY_Y) {
            if (draft.name[0] == '\0' && draft.ssid_len > 0) {
                snprintf(draft.name, sizeof(draft.name), "%s", (const char *)draft.ssid);
            }
            if (profiles_validate(&draft, err_msg, sizeof(err_msg))) {
                *profile = draft;
                return true;
            }
            dirty = 2;
        } else if (kDown & KEY_A) {
            err_msg[0] = '\0';
            switch (cursor) {
                case ED_NAME: {
                    char tmp[WIFI_MAX_NAME_LEN + 1] = {0};
                    if (prompt_swkbd_utf8("输入配置备注名 (支持中文 UTF-8)", draft.name,
                                          tmp, sizeof(tmp), WIFI_MAX_NAME_LEN, false, false)) {
                        snprintf(draft.name, sizeof(draft.name), "%s", tmp);
                    }
                    break;
                }
                case ED_SSID: {
                    char tmp[128] = {0};
                    if (prompt_swkbd_utf8("输入 Wi-Fi SSID (UTF-8 最长 32 字节)",
                                          (const char *)draft.ssid,
                                          tmp, sizeof(tmp), 32, false, false)) {
                        size_t len = strlen(tmp);
                        if (len == 0 || len > WIFI_MAX_SSID_LEN) {
                            snprintf(err_msg, sizeof(err_msg),
                                     "SSID 长度为 %u 字节，超过 32 字节限制", (unsigned)len);
                        } else {
                            memcpy(draft.ssid, tmp, len + 1);
                            draft.ssid_len = (uint8_t)len;
                            if (draft.name[0] == '\0') {
                                snprintf(draft.name, sizeof(draft.name), "%s", tmp);
                            }
                        }
                    }
                    break;
                }
                case ED_SECURITY:
                    draft.security = wifi_security_next_ui(draft.security);
                    break;
                case ED_PASSWORD:
                    if (draft.security != WIFI_SEC_OPEN) {
                        char tmp[128] = {0};
                        if (prompt_swkbd_utf8("输入 Wi-Fi 密码 (8~64 字节)", draft.password,
                                              tmp, sizeof(tmp), WIFI_MAX_PASS_LEN, true, false)) {
                            size_t len = strlen(tmp);
                            if (len > WIFI_MAX_PASS_LEN) {
                                snprintf(err_msg, sizeof(err_msg), "密码超过 64 字节限制");
                            } else {
                                memcpy(draft.password, tmp, len + 1);
                                if (wifi_security_is_wep(draft.security)) {
                                    draft.security = wifi_security_from_string("WEP", len);
                                }
                            }
                        }
                    }
                    break;
                case ED_DHCP:
                    draft.dhcp = !draft.dhcp;
                    if (!draft.dhcp && profiles_ipv4_is_zero(draft.subnet)) {
                        profiles_parse_ipv4("255.255.255.0", draft.subnet);
                    }
                    break;
                case ED_IP:
                    if (!draft.dhcp) edit_ipv4_field("静态 IP (如 192.168.1.50)", draft.ip, err_msg, sizeof(err_msg));
                    break;
                case ED_SUBNET:
                    if (!draft.dhcp) edit_ipv4_field("子网掩码 (如 255.255.255.0)", draft.subnet, err_msg, sizeof(err_msg));
                    break;
                case ED_GATEWAY:
                    if (!draft.dhcp) edit_ipv4_field("默认网关 (如 192.168.1.1)", draft.gateway, err_msg, sizeof(err_msg));
                    break;
                case ED_AUTO_DNS:
                    draft.auto_dns = !draft.auto_dns;
                    break;
                case ED_DNS1:
                    if (!draft.auto_dns) edit_ipv4_field("首选 DNS (如 1.1.1.1)", draft.dns1, err_msg, sizeof(err_msg));
                    break;
                case ED_DNS2:
                    if (!draft.auto_dns) edit_ipv4_field("备用 DNS (如 8.8.8.8)", draft.dns2, err_msg, sizeof(err_msg));
                    break;
                default:
                    break;
            }
            dirty = 2;
        }

        gspWaitForVBlank();
    }

    return false;
}
