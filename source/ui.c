#include "ui.h"
#include "font12.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Palette (3DSDrop dark slate & ocean blue visual language)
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

#define MAIN_LIST_ROWS  5
#define LOG_CAP         8

typedef struct {
    UiLogLevel level;
    char       text[112];
} UiLogEntry;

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

static int calc_scroll_start(int selected, int total, int visible) {
    if (total <= visible) return 0;
    int start = selected - (visible / 2);
    if (start < 0) start = 0;
    if (start + visible > total) start = total - visible;
    return start;
}

/* ============================================================================
 * Shared Top Header + Live Connection Bar + 3 NAND Slot Cards (400 x 124)
 * ============================================================================ */
static void draw_top_header_and_slots(const UiMainState *st, int highlight_slot) {
    fb_fill_rect(GFX_TOP, 0, 0, 400, 240, COL_TOP_BG);
    fb_fill_rect(GFX_TOP, 0, 0, 400, 24, COL_HEADER_BG);
    font12_draw_line(GFX_TOP, 10, 6, 136, RGB8(255, 255, 255), "3DS Wi-Fi Manager");

    const char *svc = (st && st->cfg_svc) ? st->cfg_svc : "none";
    bool svc_ok = (strcmp(svc, "none") != 0);
    draw_badge(GFX_TOP, 148, 4, 42, 16,
               svc_ok ? RGB8(22, 101, 52) : COL_RED_BG,
               svc_ok ? COL_GREEN_BD : COL_RED_BD,
               RGB8(255, 255, 255), svc_ok ? svc : "无权限");

    draw_badge(GFX_TOP, 194, 4, 52, 16,
               RGB8(30, 64, 175), COL_BLUE_BD, RGB8(255, 255, 255), "v2.0");

    fb_draw_topbar_status(s_mcu_ready);

    /* Compact Live Connection Bar (x=10, y=28, w=380, h=22) */
    fb_draw_card(GFX_TOP, 10, 28, 380, 22, COL_CARD_BG, COL_CARD_BD);
    if (st && st->busy_banner && st->busy_banner[0] != '\0') {
        font12_draw_line(GFX_TOP, 16, 33, 232, COL_TEXT_WARN, st->busy_banner);
        fb_draw_progress(GFX_TOP, 252, 34, 130, 10, st->busy_progress,
                         RGB8(56, 189, 248), RGB8(34, 40, 52), RGB8(70, 82, 105));
    } else {
        const WifiConnectReport *net = st ? st->net : NULL;
        bool online = (net != NULL && net->connected);
        fb_draw_wifi_bars(GFX_TOP, 16, 33, net ? net->wifi_strength : 0, online);
        draw_badge(GFX_TOP, 34, 31, 34, 16,
                   online ? RGB8(20, 83, 45) : RGB8(113, 63, 18),
                   online ? COL_GREEN_BD : COL_AMBER_BD,
                   online ? COL_TEXT_OK : COL_TEXT_WARN,
                   online ? "在线" : "离线");
        if (online) {
            char sline[96];
            snprintf(sline, sizeof(sline), "当前: %s",
                     net->active_ssid[0] ? net->active_ssid : "已连接");
            font12_draw_line(GFX_TOP, 74, 33, 196, COL_TEXT_MAIN, sline);

            char iline[32];
            snprintf(iline, sizeof(iline), "IP: %s", net->ip_str);
            font12_draw_line(GFX_TOP, 274, 33, 112, COL_TEXT_OK, iline);
        } else if (net && net->last_error != 0) {
            char eline[96];
            snprintf(eline, sizeof(eline), "未连接 · 上次错误 0x%08lX (0x%08lX)",
                     (unsigned long)net->last_error, (unsigned long)net->detail_error);
            font12_draw_line(GFX_TOP, 74, 33, 310, COL_TEXT_ERR, eline);
        } else {
            font12_draw_line(GFX_TOP, 74, 33, 310, COL_TEXT_MUTED,
                             "当前未连接 · 支持三槽位自由覆写 / 快捷 DNS / 完整代理设置");
        }
    }

    /* 3 Horizontal NAND Slot Cards (y=55, h=68, x=10 / 139 / 268, w=122) */
    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        int x = 10 + i * 129;
        int y = 55;
        int w = 122;
        int h = 68;
        bool is_target = (highlight_slot == i || highlight_slot == 3);
        const WifiSlotSummary *s = (st && st->slots) ? &st->slots[i] : NULL;

        fb_draw_card(GFX_TOP, x, y, w, h,
                     is_target ? RGB8(26, 36, 56) : COL_CARD_BG,
                     is_target ? COL_BLUE_BD : COL_CARD_BD);

        fb_fill_rect(GFX_TOP, x + 1, y + 1, w - 2, 18,
                     is_target ? COL_BLUE_BG : RGB8(30, 38, 54));

        char hdr[32];
        if (highlight_slot == i) {
            snprintf(hdr, sizeof(hdr), "槽位 %d [目标]", i + 1);
        } else if (highlight_slot == 3) {
            snprintf(hdr, sizeof(hdr), "槽位 %d [全选]", i + 1);
        } else {
            snprintf(hdr, sizeof(hdr), "槽位 %d", i + 1);
        }
        font12_draw_line(GFX_TOP, x + 5, y + 4, w - 24, RGB8(255, 255, 255), hdr);

        if (s && s->backup_exists) {
            font12_draw_line(GFX_TOP, x + w - 16, y + 4, 14, COL_TEXT_OK, "备");
        }

        if (s && s->occupied) {
            const WifiProfile *sp = &s->profile;
            font12_draw_line(GFX_TOP, x + 5, y + 23, w - 10, COL_TEXT_MAIN, (const char *)sp->ssid);

            char meta[48];
            snprintf(meta, sizeof(meta), "%s · %s",
                     wifi_security_short_name(sp->security),
                     sp->dhcp ? "DHCP" : "静态");
            font12_draw_line(GFX_TOP, x + 5, y + 38, w - 10, COL_TEXT_SUB, meta);

            char sub[80];
            if (!sp->auto_dns) {
                char d1[16];
                profiles_format_ipv4(sp->dns1, d1);
                snprintf(sub, sizeof(sub), "DNS:%s%s", d1, sp->proxy_enable ? " 代" : "");
                font12_draw_line(GFX_TOP, x + 5, y + 53, w - 10, RGB8(103, 232, 249), sub);
            } else if (sp->proxy_enable) {
                snprintf(sub, sizeof(sub), "代理:%s:%u", sp->proxy_host, (unsigned)sp->proxy_port);
                font12_draw_line(GFX_TOP, x + 5, y + 53, w - 10, COL_TEXT_WARN, sub);
            } else {
                snprintf(sub, sizeof(sub), "DNS:自动  MTU:%u", (unsigned)sp->mtu);
                font12_draw_line(GFX_TOP, x + 5, y + 53, w - 10, COL_TEXT_MUTED, sub);
            }
        } else {
            font12_draw_line(GFX_TOP, x + 5, y + 26, w - 10, COL_TEXT_MUTED, "<空槽位>");
            font12_draw_line(GFX_TOP, x + 5, y + 44, w - 10, RGB8(100, 116, 139), "可直接写入配置");
        }
    }
}

/* ============================================================================
 * Main Screen Top Lower Card: Selected Profile Detail + Overwrite Preview + Log
 * ============================================================================ */
static void draw_main_top(const UiMainState *st) {
    int slot = st ? st->target_slot : WIFI_DEFAULT_SLOT_IDX;
    draw_top_header_and_slots(st, slot);

    fb_draw_card(GFX_TOP, 10, 128, 380, 106, COL_CARD_BG, COL_CARD_BD);

    const WifiProfileList *list = st ? st->profiles : NULL;
    int sel = st ? st->selected_profile : 0;
    if (list && list->count > 0 && sel >= 0 && sel < (int)list->count) {
        const WifiProfile *p = &list->items[sel];
        bool is_utf8 = profiles_has_non_ascii(p->ssid, p->ssid_len);

        /* Row 1: Name + badges + SSID byte len */
        font12_draw_line(GFX_TOP, 18, 133, 224, COL_TEXT_MAIN, p->name);

        int rx = 382;
        char blen[16];
        snprintf(blen, sizeof(blen), "%u/32B", (unsigned)p->ssid_len);
        int bw = font12_measure_text(blen);
        rx -= bw;
        font12_draw_line(GFX_TOP, rx, 133, bw + 2, COL_TEXT_MUTED, blen);

        if (p->proxy_enable) {
            rx -= 36;
            draw_badge(GFX_TOP, rx, 131, 32, 15, COL_AMBER_BG, COL_AMBER_BD, RGB8(255, 255, 255), "代理");
        }
        rx -= 44;
        draw_badge(GFX_TOP, rx, 131, 40, 15,
                   is_utf8 ? RGB8(14, 116, 144) : RGB8(30, 41, 59),
                   is_utf8 ? RGB8(103, 232, 249) : RGB8(71, 85, 105),
                   RGB8(255, 255, 255), is_utf8 ? "UTF-8" : "ASCII");

        /* Row 2: SSID + Password (with SELECT reveal toggle) */
        char sline[96];
        snprintf(sline, sizeof(sline), "SSID: %s", (const char *)p->ssid);
        font12_draw_line(GFX_TOP, 18, 149, 198, COL_TEXT_INFO, sline);

        char pline[96];
        if (p->security == WIFI_SEC_OPEN) {
            snprintf(pline, sizeof(pline), "密码: <无密码>");
            font12_draw_line(GFX_TOP, 220, 149, 162, COL_TEXT_MUTED, pline);
        } else if (st && st->show_password) {
            snprintf(pline, sizeof(pline), "密码: %s", p->password);
            font12_draw_line(GFX_TOP, 220, 149, 162, COL_TEXT_WARN, pline);
        } else {
            snprintf(pline, sizeof(pline), "密码: ******** (%uB)", (unsigned)strlen(p->password));
            font12_draw_line(GFX_TOP, 220, 149, 162, COL_TEXT_SUB, pline);
        }

        /* Row 3: Security + IP + DNS + Proxy/MTU */
        char d1[16], ip[16];
        profiles_format_ipv4(p->dns1, d1);
        profiles_format_ipv4(p->ip, ip);
        char nline[128];
        if (p->proxy_enable) {
            snprintf(nline, sizeof(nline), "%s | %s | DNS:%s | 代理:%s:%u",
                     wifi_security_short_name(p->security),
                     p->dhcp ? "DHCP" : ip,
                     p->auto_dns ? "自动" : d1,
                     p->proxy_host, (unsigned)p->proxy_port);
        } else {
            snprintf(nline, sizeof(nline), "%s | IP:%s | DNS:%s | MTU:%u",
                     wifi_security_short_name(p->security),
                     p->dhcp ? "DHCP" : ip,
                     p->auto_dns ? "自动" : d1,
                     (unsigned)p->mtu);
        }
        font12_draw_line(GFX_TOP, 18, 165, 364, COL_TEXT_SUB, nline);

        /* Row 4: Action Overwrite Preview Bar */
        bool need_confirm = (slot != WIFI_DEFAULT_SLOT_IDX && st->slots && st->slots[slot].occupied);
        fb_draw_card(GFX_TOP, 16, 183, 368, 22,
                     need_confirm ? RGB8(66, 38, 14) : RGB8(15, 52, 42),
                     need_confirm ? COL_AMBER_BD : COL_GREEN_BD);
        char prev[128];
        if (need_confirm) {
            snprintf(prev, sizeof(prev), "按 A: [%s] -> 覆写 槽位 %d (非空·将弹窗确认)",
                     (const char *)p->ssid, slot + 1);
            font12_draw_line(GFX_TOP, 22, 188, 356, COL_TEXT_WARN, prev);
        } else {
            snprintf(prev, sizeof(prev), "按 A: [%s] -> 写入 槽位 %d 并立即重连",
                     (const char *)p->ssid, slot + 1);
            font12_draw_line(GFX_TOP, 22, 188, 356, COL_TEXT_OK, prev);
        }
    } else {
        font12_draw_text(GFX_TOP, 22, 148, 356, COL_TEXT_MUTED,
                         "SD 卡配置库为空。\n请按下屏 [+ 新建] 或 [X] 添加 Wi-Fi，\n或按 [Y] 打开槽位管理从主机槽位导入。");
    }

    /* Row 5: Latest activity log line */
    if (s_log_count > 0) {
        const UiLogEntry *last = &s_logs[s_log_count - 1];
        u32 lc = log_level_color(last->level);
        fb_fill_rect(GFX_TOP, 18, 217, 5, 5, lc);
        font12_draw_line(GFX_TOP, 28, 213, 354, lc, last->text);
    } else {
        font12_draw_line(GFX_TOP, 18, 213, 364, COL_TEXT_MUTED, "就绪 · 选好配置与槽位后按 A 即可一键生效");
    }
}

/* ============================================================================
 * Main Screen Bottom (320 x 240 · Full Touch Workspace)
 * ============================================================================ */
static void draw_main_bottom(const UiMainState *st) {
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);

    int slot = st ? st->target_slot : WIFI_DEFAULT_SLOT_IDX;

    /* 1. Target Slot Switcher Bar (y=6..32, 3 touchable tabs) */
    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        int x = 8 + i * 103;
        bool active = (i == slot);
        fb_draw_card(GFX_BOTTOM, x, 6, 98, 26,
                     active ? COL_BLUE_BG : COL_BTN_BG,
                     active ? COL_BLUE_BD : COL_BTN_BD);
        char lbl[24];
        snprintf(lbl, sizeof(lbl), (i == WIFI_DEFAULT_SLOT_IDX) ? "槽位 %d ★" : "槽位 %d", i + 1);
        font12_draw_centered(GFX_BOTTOM, x, 6, 98, 26,
                             active ? RGB8(255, 255, 255) : COL_TEXT_SUB, lbl);
    }

    /* 2. SD Card Profile List Card (x=8, y=38, w=304, h=138) */
    fb_draw_card(GFX_BOTTOM, 8, 38, 304, 138, COL_CARD_BG, COL_CARD_BD);
    fb_fill_rect(GFX_BOTTOM, 9, 39, 302, 20, RGB8(30, 38, 54));
    fb_fill_rect(GFX_BOTTOM, 9, 59, 302, 1, COL_CARD_BD);

    const WifiProfileList *list = st ? st->profiles : NULL;
    int total = list ? (int)list->count : 0;
    int sel   = st ? st->selected_profile : 0;
    if (sel < 0) sel = 0;
    if (total > 0 && sel >= total) sel = total - 1;

    char lhdr[48];
    snprintf(lhdr, sizeof(lhdr), "SD 配置库 (%d条)", total);
    font12_draw_line(GFX_BOTTOM, 14, 43, 180, COL_TEXT_INFO, lhdr);

    /* Touchable [+ 新建] button in card header */
    draw_badge(GFX_BOTTOM, 248, 41, 58, 16, COL_BLUE_BG, COL_BLUE_BD, RGB8(255, 255, 255), "+ 新建");

    if (total == 0) {
        font12_draw_centered(GFX_BOTTOM, 12, 74, 296, 80, COL_TEXT_MUTED,
                             "暂无配置 · 点击右上角 [+ 新建] 或按 [X]");
    } else {
        int start = calc_scroll_start(sel, total, MAIN_LIST_ROWS);
        bool has_scroll = (total > MAIN_LIST_ROWS);
        int row_w = has_scroll ? 290 : 296;

        for (int row = 0; row < MAIN_LIST_ROWS; row++) {
            int idx = start + row;
            if (idx >= total) break;
            int y = 63 + row * 22;
            bool is_sel = (idx == sel);
            const WifiProfile *p = &list->items[idx];

            if (is_sel) {
                fb_fill_rect(GFX_BOTTOM, 12, y, row_w, 21, COL_BLUE_BG);
                fb_fill_rect(GFX_BOTTOM, 12, y, 3, 21, COL_BLUE_BD);
            } else if (row & 1) {
                fb_fill_rect(GFX_BOTTOM, 12, y, row_w, 21, COL_CARD_ALT);
            }

            int right_edge = 12 + row_w - 4;
            int sec_w = 54;
            int sec_x = right_edge - sec_w;
            draw_badge(GFX_BOTTOM, sec_x, y + 3, sec_w, 15,
                       is_sel ? RGB8(29, 78, 216) : RGB8(30, 41, 59),
                       is_sel ? COL_BLUE_BD : RGB8(71, 85, 105),
                       RGB8(255, 255, 255), wifi_security_short_name(p->security));

            int tx_limit = sec_x - 4;
            if (profiles_has_non_ascii(p->ssid, p->ssid_len)) {
                int u_w = 32;
                int u_x = tx_limit - u_w;
                draw_badge(GFX_BOTTOM, u_x, y + 3, u_w, 15,
                           RGB8(14, 116, 144), RGB8(103, 232, 249),
                           RGB8(255, 255, 255), "UTF8");
                tx_limit = u_x - 4;
            }
            if (p->proxy_enable) {
                int p_w = 18;
                int p_x = tx_limit - p_w;
                draw_badge(GFX_BOTTOM, p_x, y + 3, p_w, 15,
                           COL_AMBER_BG, COL_AMBER_BD, RGB8(255, 255, 255), "代");
                tx_limit = p_x - 4;
            }

            char rtxt[80];
            snprintf(rtxt, sizeof(rtxt), "%02d. %s", idx + 1, p->name);
            font12_draw_line(GFX_BOTTOM, 19, y + 4, tx_limit - 19,
                             is_sel ? RGB8(255, 255, 255) : COL_TEXT_MAIN, rtxt);
        }

        if (has_scroll) {
            int track_x = 305, track_y = 63, track_h = 109;
            fb_fill_rect(GFX_BOTTOM, track_x, track_y, 3, track_h, RGB8(36, 44, 62));
            int thumb_h = (track_h * MAIN_LIST_ROWS) / total;
            if (thumb_h < 14) thumb_h = 14;
            int thumb_y = track_y + ((track_h - thumb_h) * start) / (total - MAIN_LIST_ROWS);
            fb_fill_rect(GFX_BOTTOM, track_x, thumb_y, 3, thumb_h, COL_BLUE_BD);
        }
    }

    /* 3. Primary Action Buttons Bar (y=182..212) */
    char apply_lbl[48];
    snprintf(apply_lbl, sizeof(apply_lbl), "[A] 覆写槽%d并连接", slot + 1);
    fb_draw_card(GFX_BOTTOM, 8, 182, 134, 30, COL_GREEN_BG, COL_GREEN_BD);
    font12_draw_centered(GFX_BOTTOM, 8, 182, 134, 30, RGB8(255, 255, 255), apply_lbl);

    fb_draw_card(GFX_BOTTOM, 148, 182, 76, 30, COL_PURPLE_BG, COL_PURPLE_BD);
    font12_draw_centered(GFX_BOTTOM, 148, 182, 76, 30, RGB8(255, 255, 255), "[B] 编辑");

    fb_draw_card(GFX_BOTTOM, 230, 182, 82, 30, COL_AMBER_BG, COL_AMBER_BD);
    font12_draw_centered(GFX_BOTTOM, 230, 182, 82, 30, RGB8(255, 255, 255), "[Y] 槽位/DNS");

    /* 4. Footer Hint */
    font12_draw_centered(GFX_BOTTOM, 4, 218, 312, 18, COL_TEXT_MUTED,
                         "[上/下]选配置 [左/右]切槽 [SEL]显密码 [START]退出");
}

void ui_render_main(const UiMainState *st) {
    draw_main_top(st);
    draw_main_bottom(st);
    gfxFlushBuffers();
    gfxSwapBuffers();
}

void ui_render_main_sync(const UiMainState *st) {
    for (int i = 0; i < 2; i++) {
        ui_render_main(st);
        gspWaitForVBlank();
    }
}

UiTouchAction ui_hit_test_main(int tx, int ty, int total_profiles, int selected, int *out_row_idx) {
    if (out_row_idx) *out_row_idx = -1;

    /* Target slot switcher tabs */
    if (ty >= 6 && ty <= 32) {
        for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
            int x = 8 + i * 103;
            if (tx >= x && tx <= x + 98) {
                return (UiTouchAction)(UI_ACT_SLOT1 + i);
            }
        }
    }

    /* [+ 新建] button in list header */
    if (tx >= 244 && tx <= 310 && ty >= 38 && ty <= 60) {
        return UI_ACT_NEW;
    }

    /* Profile list rows */
    if (total_profiles > 0 && tx >= 12 && tx <= 304 && ty >= 63 && ty < 63 + MAIN_LIST_ROWS * 22) {
        int start = calc_scroll_start(selected, total_profiles, MAIN_LIST_ROWS);
        int idx = start + (ty - 63) / 22;
        if (idx >= 0 && idx < total_profiles) {
            if (out_row_idx) *out_row_idx = idx;
            return UI_ACT_ROW;
        }
    }

    /* Bottom action buttons */
    if (ty >= 182 && ty <= 212) {
        if (tx >= 8 && tx <= 142)   return UI_ACT_APPLY;
        if (tx >= 148 && tx <= 224) return UI_ACT_EDIT;
        if (tx >= 230 && tx <= 312) return UI_ACT_HUB;
    }

    return UI_ACT_NONE;
}

/* ============================================================================
 * Modal Confirmation Dialog (Flicker-free double-buffered)
 * ============================================================================ */
bool ui_confirm(const UiMainState *st,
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
            draw_main_top(st);

            fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);
            fb_draw_card(GFX_BOTTOM, 16, 36, 288, 166, COL_CARD_BG,
                         danger ? COL_RED_BD : COL_AMBER_BD);
            fb_fill_rect(GFX_BOTTOM, 17, 37, 286, 26,
                         danger ? COL_RED_BG : COL_AMBER_BG);
            font12_draw_centered(GFX_BOTTOM, 17, 37, 286, 26,
                                 RGB8(255, 255, 255), title ? title : "请确认操作");

            if (line1) font12_draw_line(GFX_BOTTOM, 26, 78, 268, COL_TEXT_MAIN, line1);
            if (line2) font12_draw_line(GFX_BOTTOM, 26, 100, 268, COL_TEXT_SUB, line2);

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
 * 3DS Software Keyboard (swkbd) — Full UTF-8 Preserved + Anti-Flicker Restore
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

    /* Restore double buffering immediately after returning from swkbd applet. */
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
        if (err_msg && err_sz > 0) err_msg[0] = '\0';
    } else if (err_msg && err_sz > 0) {
        snprintf(err_msg, err_sz, "IPv4 地址格式无效 (示例: 192.168.1.50)");
    }
}

bool ui_prompt_new_dns_preset(const UiMainState *st, DnsPreset *out_preset) {
    if (!out_preset) return false;
    memset(out_preset, 0, sizeof(*out_preset));

    char name[DNS_MAX_NAME_LEN + 1] = {0};
    if (!prompt_swkbd_utf8("输入 DNS 预设名称 (如 Pretendo / 自建DNS)", "",
                           name, sizeof(name), DNS_MAX_NAME_LEN, false, false) || name[0] == '\0') {
        return false;
    }

    char d1_str[32] = {0};
    if (!prompt_swkbd_utf8("输入首选 DNS (如 1.1.1.1)", "",
                           d1_str, sizeof(d1_str), 15, false, true)) {
        return false;
    }
    if (!profiles_parse_ipv4(d1_str, out_preset->dns1) || profiles_ipv4_is_zero(out_preset->dns1)) {
        ui_log(UI_LOG_ERR, "首选 DNS 格式无效");
        return false;
    }

    char d2_str[32] = {0};
    if (prompt_swkbd_utf8("输入备用 DNS (留空默认 1.1.1.1)", "1.1.1.1",
                          d2_str, sizeof(d2_str), 15, false, true) && d2_str[0] != '\0') {
        if (!profiles_parse_ipv4(d2_str, out_preset->dns2)) {
            profiles_parse_ipv4("1.1.1.1", out_preset->dns2);
        }
    } else {
        profiles_parse_ipv4("1.1.1.1", out_preset->dns2);
    }

    snprintf(out_preset->name, sizeof(out_preset->name), "%s", name);
    out_preset->auto_dns = false;
    (void)st;
    return true;
}

/* ============================================================================
 * 2-Tab Slot & Quick DNS Hub (Integrates 3DS-DNS-Switcher + WifiManager Tools)
 * ============================================================================ */
#define HUB_DNS_VISIBLE 5
#define HUB_SLOT_OPS    6

static void draw_hub_screens(const UiMainState *st,
                             int tab,
                             int dns_scope,
                             int dns_cursor,
                             const DnsPresetList *dns_presets,
                             int slot_cursor,
                             int target_slot) {
    /* Top screen keeps live 3 NAND Slot Cards visible so changes reflect immediately! */
    draw_top_header_and_slots(st, (tab == 0) ? dns_scope : target_slot);

    fb_draw_card(GFX_TOP, 10, 128, 380, 106, COL_CARD_BG, COL_CARD_BD);
    if (tab == 0) {
        font12_draw_line(GFX_TOP, 18, 134, 364, COL_TEXT_INFO,
                         "快捷 DNS 切换 (就地修改 NAND DNS，保留 SSID / 密码 / IP / 代理)");
        if (dns_presets && dns_presets->count > 0 && dns_cursor >= 0 && dns_cursor < (int)dns_presets->count) {
            const DnsPreset *dp = &dns_presets->items[dns_cursor];
            char l1[96], l2[96];
            snprintf(l1, sizeof(l1), "选中预设: %s", dp->name);
            font12_draw_line(GFX_TOP, 18, 152, 364, COL_TEXT_MAIN, l1);
            if (dp->auto_dns) {
                snprintf(l2, sizeof(l2), "DNS 详情: 自动获取 (清空手动 DNS)");
            } else {
                char b1[16], b2[16];
                profiles_format_ipv4(dp->dns1, b1);
                profiles_format_ipv4(dp->dns2, b2);
                snprintf(l2, sizeof(l2), "首选 DNS: %s     备用 DNS: %s", b1, b2);
            }
            font12_draw_line(GFX_TOP, 18, 170, 364, COL_TEXT_OK, l2);

            char scope_txt[80];
            if (dns_scope == 3) {
                snprintf(scope_txt, sizeof(scope_txt), "作用范围: 全部已配置槽位 (槽位 1 + 2 + 3)");
            } else {
                snprintf(scope_txt, sizeof(scope_txt), "作用范围: 仅修改 槽位 %d (0x%08lX)",
                         dns_scope + 1, (unsigned long)wifi_slot_blk_id(dns_scope));
            }
            font12_draw_line(GFX_TOP, 18, 188, 364, COL_TEXT_WARN, scope_txt);
        }
    } else {
        char h[80];
        snprintf(h, sizeof(h), "槽位 %d 管理 (Block 0x%08lX)",
                 target_slot + 1, (unsigned long)wifi_slot_blk_id(target_slot));
        font12_draw_line(GFX_TOP, 18, 134, 364, COL_TEXT_INFO, h);

        const WifiSlotSummary *s = (st && st->slots) ? &st->slots[target_slot] : NULL;
        if (s && s->occupied) {
            const WifiProfile *p = &s->profile;
            char l1[96], l2[128];
            snprintf(l1, sizeof(l1), "SSID: %s (%uB)   加密: %s",
                     (const char *)p->ssid, (unsigned)p->ssid_len, wifi_security_short_name(p->security));
            font12_draw_line(GFX_TOP, 18, 154, 364, COL_TEXT_MAIN, l1);

            char d1[16];
            profiles_format_ipv4(p->dns1, d1);
            snprintf(l2, sizeof(l2), "IP:%s  DNS:%s  代理:%s  MTU:%u  备份:%s",
                     p->dhcp ? "DHCP" : "静态",
                     p->auto_dns ? "自动" : d1,
                     p->proxy_enable ? "开" : "关",
                     (unsigned)p->mtu,
                     s->backup_exists ? "有" : "无");
            font12_draw_line(GFX_TOP, 18, 172, 364, COL_TEXT_SUB, l2);
        } else {
            font12_draw_line(GFX_TOP, 18, 156, 364, COL_TEXT_MUTED,
                             "当前槽位为空。可从主界面写入配置，或从 SD 备份恢复。");
        }
    }

    if (s_log_count > 0) {
        const UiLogEntry *last = &s_logs[s_log_count - 1];
        u32 lc = log_level_color(last->level);
        fb_fill_rect(GFX_TOP, 18, 217, 5, 5, lc);
        font12_draw_line(GFX_TOP, 28, 213, 354, lc, last->text);
    }

    /* Bottom screen: 2 tabs + content */
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);

    fb_draw_card(GFX_BOTTOM, 8, 6, 148, 24,
                 tab == 0 ? COL_BLUE_BG : COL_BTN_BG,
                 tab == 0 ? COL_BLUE_BD : COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 8, 6, 148, 24, RGB8(255, 255, 255), "快捷 DNS 切换 (L)");

    fb_draw_card(GFX_BOTTOM, 164, 6, 148, 24,
                 tab == 1 ? COL_PURPLE_BG : COL_BTN_BG,
                 tab == 1 ? COL_PURPLE_BD : COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 164, 6, 148, 24, RGB8(255, 255, 255), "槽位管理 (R)");

    if (tab == 0) {
        /* Target scope selector bar (y=34..56) */
        fb_draw_card(GFX_BOTTOM, 8, 34, 304, 22, RGB8(28, 40, 62), COL_BLUE_BD);
        char scope_lbl[64];
        if (dns_scope == 3) {
            snprintf(scope_lbl, sizeof(scope_lbl), "目标: < 全部已配置槽位 (1+2+3) >");
        } else {
            snprintf(scope_lbl, sizeof(scope_lbl), "目标: < 仅 槽位 %d >  (左/右切换)", dns_scope + 1);
        }
        font12_draw_centered(GFX_BOTTOM, 8, 34, 304, 22, COL_TEXT_WARN, scope_lbl);

        /* DNS presets list (y=60..176) */
        fb_draw_card(GFX_BOTTOM, 8, 60, 304, 116, COL_CARD_BG, COL_CARD_BD);
        int total = dns_presets ? (int)dns_presets->count : 0;
        int start = calc_scroll_start(dns_cursor, total, HUB_DNS_VISIBLE);
        for (int r = 0; r < HUB_DNS_VISIBLE; r++) {
            int idx = start + r;
            if (idx >= total) break;
            int y = 64 + r * 22;
            bool sel = (idx == dns_cursor);
            const DnsPreset *dp = &dns_presets->items[idx];

            if (sel) {
                fb_fill_rect(GFX_BOTTOM, 12, y, 296, 20, COL_BLUE_BG);
                fb_fill_rect(GFX_BOTTOM, 12, y, 3, 20, COL_BLUE_BD);
            } else if (r & 1) {
                fb_fill_rect(GFX_BOTTOM, 12, y, 296, 20, COL_CARD_ALT);
            }

            font12_draw_line(GFX_BOTTOM, 18, y + 4, 152,
                             sel ? RGB8(255, 255, 255) : COL_TEXT_MAIN, dp->name);

            char ipinfo[36];
            if (dp->auto_dns) {
                snprintf(ipinfo, sizeof(ipinfo), "Auto");
            } else {
                char d1[16];
                profiles_format_ipv4(dp->dns1, d1);
                snprintf(ipinfo, sizeof(ipinfo), "%s", d1);
            }
            int iw = font12_measure_text(ipinfo);
            font12_draw_line(GFX_BOTTOM, 302 - iw, y + 4, iw + 2,
                             sel ? RGB8(255, 255, 255) : COL_TEXT_OK, ipinfo);
        }

        /* Bottom buttons */
        fb_draw_card(GFX_BOTTOM, 8, 182, 118, 30, COL_GREEN_BG, COL_GREEN_BD);
        font12_draw_centered(GFX_BOTTOM, 8, 182, 118, 30, RGB8(255, 255, 255), "[A] 应用 DNS");

        fb_draw_card(GFX_BOTTOM, 132, 182, 74, 30, COL_BLUE_BG, COL_BLUE_BD);
        font12_draw_centered(GFX_BOTTOM, 132, 182, 74, 30, RGB8(255, 255, 255), "[X] 新增");

        fb_draw_card(GFX_BOTTOM, 212, 182, 46, 30, COL_RED_BG, COL_RED_BD);
        font12_draw_centered(GFX_BOTTOM, 212, 182, 46, 30, RGB8(255, 255, 255), "删除");

        fb_draw_card(GFX_BOTTOM, 264, 182, 48, 30, COL_BTN_BG, COL_BTN_BD);
        font12_draw_centered(GFX_BOTTOM, 264, 182, 48, 30, COL_TEXT_MAIN, "[B] 返");

        font12_draw_centered(GFX_BOTTOM, 4, 218, 312, 16, COL_TEXT_MUTED,
                             "[左/右]切目标槽  [上/下]选DNS  [SELECT]删预设");
    } else {
        /* Slot selector bar (y=34..56) */
        fb_draw_card(GFX_BOTTOM, 8, 34, 304, 22, RGB8(38, 28, 62), COL_PURPLE_BD);
        char slbl[64];
        snprintf(slbl, sizeof(slbl), "当前管理: < 槽位 %d >  (左/右切换)", target_slot + 1);
        font12_draw_centered(GFX_BOTTOM, 8, 34, 304, 22, RGB8(255, 255, 255), slbl);

        static const char *const k_ops[HUB_SLOT_OPS] = {
            "1. 仅测试连接当前槽位 (不覆写 NAND)",
            "2. 从当前槽位导入完整配置到 SD 库",
            "3. 备份当前槽位 (slotN_backup.bin)",
            "4. 从 SD 备份恢复当前槽位到 NAND",
            "5. 清空当前 NAND 槽位 (保留备份)",
            "6. 删除主界面当前选中的 SD 配置"
        };

        fb_draw_card(GFX_BOTTOM, 8, 60, 304, 122, COL_CARD_BG, COL_CARD_BD);
        for (int i = 0; i < HUB_SLOT_OPS; i++) {
            int y = 63 + i * 19;
            bool sel = (i == slot_cursor);
            if (sel) {
                fb_fill_rect(GFX_BOTTOM, 12, y, 296, 18, (i >= 4) ? COL_RED_BG : COL_BLUE_BG);
                fb_fill_rect(GFX_BOTTOM, 12, y, 3, 18, (i >= 4) ? COL_RED_BD : COL_BLUE_BD);
            } else if (i & 1) {
                fb_fill_rect(GFX_BOTTOM, 12, y, 296, 18, COL_CARD_ALT);
            }
            font12_draw_line(GFX_BOTTOM, 18, y + 3, 286,
                             sel ? RGB8(255, 255, 255) : (i >= 4 ? COL_TEXT_WARN : COL_TEXT_MAIN),
                             k_ops[i]);
        }

        fb_draw_card(GFX_BOTTOM, 8, 188, 148, 28, COL_GREEN_BG, COL_GREEN_BD);
        font12_draw_centered(GFX_BOTTOM, 8, 188, 148, 28, RGB8(255, 255, 255), "[A] 执行所选操作");

        fb_draw_card(GFX_BOTTOM, 164, 188, 148, 28, COL_BTN_BG, COL_BTN_BD);
        font12_draw_centered(GFX_BOTTOM, 164, 188, 148, 28, COL_TEXT_MAIN, "[B] 返回主界面");

        font12_draw_centered(GFX_BOTTOM, 4, 220, 312, 16, COL_TEXT_MUTED,
                             "[L/R]切换页签   [左/右]切槽位   [上/下]选操作");
    }

    gfxFlushBuffers();
    gfxSwapBuffers();
}

void ui_run_slot_dns_hub(UiMainState *st,
                         DnsPresetList *dns_presets,
                         int *in_out_target_slot,
                         UiHubDispatchFn dispatch,
                         void *user_ctx) {
    int tab         = 0; /* 0 = Quick DNS Switcher, 1 = Slot Management */
    int target_slot = (in_out_target_slot && *in_out_target_slot >= 0 && *in_out_target_slot < WIFI_SLOT_COUNT)
                          ? *in_out_target_slot
                          : WIFI_DEFAULT_SLOT_IDX;
    int dns_scope   = target_slot; /* 0..2 = Slot 1..3, 3 = All configured slots */
    int dns_cursor  = 0;
    int slot_cursor = 0;
    int dirty       = 2;

    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);

    while (aptMainLoop()) {
        if (dns_presets && dns_cursor >= (int)dns_presets->count && dns_presets->count > 0) {
            dns_cursor = (int)dns_presets->count - 1;
        }
        if (st) st->target_slot = target_slot;

        if (dirty > 0) {
            dirty--;
            draw_hub_screens(st, tab, dns_scope, dns_cursor, dns_presets, slot_cursor, target_slot);
        }

        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.py >= 6 && tp.py <= 30) {
                if (tp.px >= 8 && tp.px <= 156) { tab = 0; dirty = 2; }
                else if (tp.px >= 164 && tp.px <= 312) { tab = 1; dirty = 2; }
            } else if (tp.py >= 34 && tp.py <= 56) {
                kDown |= KEY_RIGHT;
            } else if (tab == 0) {
                if (tp.py >= 64 && tp.py < 64 + HUB_DNS_VISIBLE * 22 && dns_presets && dns_presets->count > 0) {
                    int start = calc_scroll_start(dns_cursor, (int)dns_presets->count, HUB_DNS_VISIBLE);
                    int tapped = start + (tp.py - 64) / 22;
                    if (tapped >= 0 && tapped < (int)dns_presets->count) {
                        dns_cursor = tapped;
                        dirty = 2;
                    }
                } else if (tp.py >= 182 && tp.py <= 212) {
                    if (tp.px >= 8 && tp.px <= 126)        kDown |= KEY_A;
                    else if (tp.px >= 132 && tp.px <= 206) kDown |= KEY_X;
                    else if (tp.px >= 212 && tp.px <= 258) kDown |= KEY_SELECT;
                    else if (tp.px >= 264 && tp.px <= 312) kDown |= KEY_B;
                }
            } else {
                if (tp.py >= 63 && tp.py < 63 + HUB_SLOT_OPS * 19) {
                    int tapped = (tp.py - 63) / 19;
                    if (tapped >= 0 && tapped < HUB_SLOT_OPS) {
                        if (tapped == slot_cursor) kDown |= KEY_A;
                        else { slot_cursor = tapped; dirty = 2; }
                    }
                } else if (tp.py >= 188 && tp.py <= 216) {
                    if (tp.px >= 8 && tp.px <= 156)        kDown |= KEY_A;
                    else if (tp.px >= 164 && tp.px <= 312) kDown |= KEY_B;
                }
            }
        }

        if (kDown & (KEY_B | KEY_Y)) {
            break;
        }
        if (kDown & (KEY_L | KEY_R)) {
            tab = 1 - tab;
            dirty = 2;
        }

        if (tab == 0) {
            if (kDown & KEY_LEFT) {
                dns_scope = (dns_scope + 3) % 4;
                dirty = 2;
            } else if (kDown & KEY_RIGHT) {
                dns_scope = (dns_scope + 1) % 4;
                dirty = 2;
            } else if (dns_presets && dns_presets->count > 0) {
                if (kDown & KEY_UP) {
                    dns_cursor = (dns_cursor + (int)dns_presets->count - 1) % (int)dns_presets->count;
                    dirty = 2;
                } else if (kDown & KEY_DOWN) {
                    dns_cursor = (dns_cursor + 1) % (int)dns_presets->count;
                    dirty = 2;
                }
            }

            if (dispatch) {
                if ((kDown & KEY_A) && dns_presets && dns_presets->count > 0) {
                    if (dispatch(UI_HUB_APPLY_DNS, dns_scope, dns_cursor, user_ctx)) break;
                    dirty = 2;
                } else if (kDown & KEY_X) {
                    if (dispatch(UI_HUB_ADD_DNS, dns_scope, dns_cursor, user_ctx)) break;
                    if (dns_presets && dns_presets->count > 0) dns_cursor = (int)dns_presets->count - 1;
                    dirty = 2;
                } else if ((kDown & KEY_SELECT) && dns_presets && dns_presets->count > 0) {
                    if (dispatch(UI_HUB_DEL_DNS, dns_scope, dns_cursor, user_ctx)) break;
                    dirty = 2;
                }
            }
        } else {
            if (kDown & KEY_LEFT) {
                target_slot = (target_slot + WIFI_SLOT_COUNT - 1) % WIFI_SLOT_COUNT;
                if (in_out_target_slot) *in_out_target_slot = target_slot;
                dirty = 2;
            } else if (kDown & KEY_RIGHT) {
                target_slot = (target_slot + 1) % WIFI_SLOT_COUNT;
                if (in_out_target_slot) *in_out_target_slot = target_slot;
                dirty = 2;
            } else if (kDown & KEY_UP) {
                slot_cursor = (slot_cursor + HUB_SLOT_OPS - 1) % HUB_SLOT_OPS;
                dirty = 2;
            } else if (kDown & KEY_DOWN) {
                slot_cursor = (slot_cursor + 1) % HUB_SLOT_OPS;
                dirty = 2;
            } else if ((kDown & KEY_A) && dispatch) {
                static const UiHubOp k_map[HUB_SLOT_OPS] = {
                    UI_HUB_CONNECT_SLOT,
                    UI_HUB_IMPORT_SLOT,
                    UI_HUB_BACKUP_SLOT,
                    UI_HUB_RESTORE_SLOT,
                    UI_HUB_CLEAR_SLOT,
                    UI_HUB_DEL_PROFILE
                };
                if (dispatch(k_map[slot_cursor], target_slot, 0, user_ctx)) break;
                gfxSetDoubleBuffering(GFX_TOP, true);
                gfxSetDoubleBuffering(GFX_BOTTOM, true);
                dirty = 2;
            }
        }

        gspWaitForVBlank();
    }
}

/* ============================================================================
 * 3-Tab Detailed Profile Editor (Basic / IP&DNS / Proxy&MTU)
 * Completely replaces 3DS System Settings Wi-Fi configuration!
 * ============================================================================ */
#define ED_TAB_BASIC 0
#define ED_TAB_NET   1
#define ED_TAB_PROXY 2

#define ED_BASIC_CNT 4
#define ED_NET_CNT   8
#define ED_PROXY_CNT 7
#define ED_VIS_ROWS  6

static const uint16_t k_mtu_presets[] = { 1400, 1500, 1492, 1280, 576 };

static int ed_tab_count(int tab) {
    if (tab == ED_TAB_BASIC) return ED_BASIC_CNT;
    if (tab == ED_TAB_NET)   return ED_NET_CNT;
    return ED_PROXY_CNT;
}

static void draw_editor_screens(const WifiProfile *p,
                                int tab,
                                int cursor,
                                int dns_pick,
                                const DnsPresetList *dns_presets,
                                bool show_pass,
                                bool is_edit,
                                const char *cfg_svc,
                                int target_slot,
                                const char *err_msg) {
    /* Top screen: Complete live preview across all 3 tabs */
    fb_fill_rect(GFX_TOP, 0, 0, 400, 240, COL_TOP_BG);
    fb_fill_rect(GFX_TOP, 0, 0, 400, 24, COL_HEADER_BG);
    font12_draw_line(GFX_TOP, 10, 6, 286, RGB8(255, 255, 255),
                     is_edit ? "详细编辑 Wi-Fi (全参数支持)" : "新建 Wi-Fi 配置 (全参数支持)");
    fb_draw_topbar_status(s_mcu_ready);

    fb_draw_card(GFX_TOP, 10, 30, 380, 134, COL_CARD_BG, COL_CARD_BD);

    char line[144];
    snprintf(line, sizeof(line), "备注: %s", p->name[0] ? p->name : "<未填写>");
    font12_draw_line(GFX_TOP, 18, 36, 250, COL_TEXT_MAIN, line);

    char meta[48];
    snprintf(meta, sizeof(meta), "服务:%s  目标:槽%d", cfg_svc ? cfg_svc : "-", target_slot + 1);
    font12_draw_line(GFX_TOP, 272, 36, 112, COL_TEXT_MUTED, meta);

    snprintf(line, sizeof(line), "SSID: %s  (%u/32 字节)",
             p->ssid_len > 0 ? (const char *)p->ssid : "<必填>", (unsigned)p->ssid_len);
    font12_draw_line(GFX_TOP, 18, 53, 364, p->ssid_len > 0 ? COL_TEXT_OK : COL_TEXT_WARN, line);

    if (p->ssid_len > 0 && profiles_has_non_ascii(p->ssid, p->ssid_len)) {
        char hex[96];
        format_hex_preview(p->ssid, p->ssid_len, hex, sizeof(hex));
        snprintf(line, sizeof(line), "UTF-8 字节: %s", hex);
        font12_draw_line(GFX_TOP, 18, 70, 364, RGB8(103, 232, 249), line);
    } else {
        snprintf(line, sizeof(line), "加密: %s   密码: %s",
                 wifi_security_to_string(p->security),
                 p->security == WIFI_SEC_OPEN ? "<无>" :
                 (show_pass ? (p->password[0] ? p->password : "<空>") :
                              (p->password[0] ? "********" : "<空>")));
        font12_draw_line(GFX_TOP, 18, 70, 364, COL_TEXT_SUB, line);
    }

    char ip_s[16], sub_s[16], gw_s[16], d1_s[16], d2_s[16];
    profiles_format_ipv4(p->ip, ip_s);
    profiles_format_ipv4(p->subnet, sub_s);
    profiles_format_ipv4(p->gateway, gw_s);
    profiles_format_ipv4(p->dns1, d1_s);
    profiles_format_ipv4(p->dns2, d2_s);

    if (p->dhcp) {
        snprintf(line, sizeof(line), "IP: DHCP 自动获取    DNS: %s%s%s",
                 p->auto_dns ? "自动" : d1_s,
                 p->auto_dns ? "" : " / ",
                 p->auto_dns ? "" : d2_s);
    } else {
        snprintf(line, sizeof(line), "IP: %s  掩码: %s  网关: %s", ip_s, sub_s, gw_s);
    }
    font12_draw_line(GFX_TOP, 18, 88, 364, COL_TEXT_INFO, line);

    if (!p->dhcp) {
        snprintf(line, sizeof(line), "DNS: %s%s%s   加密: %s",
                 p->auto_dns ? "自动" : d1_s,
                 p->auto_dns ? "" : " / ",
                 p->auto_dns ? "" : d2_s,
                 wifi_security_short_name(p->security));
    } else {
        snprintf(line, sizeof(line), "加密: %s   密码(%uB): %s",
                 wifi_security_short_name(p->security),
                 (unsigned)strlen(p->password),
                 p->security == WIFI_SEC_OPEN ? "<无>" :
                 (show_pass ? p->password : "********"));
    }
    font12_draw_line(GFX_TOP, 18, 105, 364, COL_TEXT_SUB, line);

    if (p->proxy_enable) {
        snprintf(line, sizeof(line), "代理: %s:%u  验证:%s  MTU:%u",
                 p->proxy_host[0] ? p->proxy_host : "<未填>",
                 (unsigned)p->proxy_port,
                 p->proxy_auth ? (p->proxy_user[0] ? p->proxy_user : "开") : "关",
                 (unsigned)p->mtu);
        font12_draw_line(GFX_TOP, 18, 123, 364, COL_TEXT_WARN, line);
    } else {
        snprintf(line, sizeof(line), "代理: 关闭    MTU: %u (标准 1400)", (unsigned)p->mtu);
        font12_draw_line(GFX_TOP, 18, 123, 364, COL_TEXT_MUTED, line);
    }

    snprintf(line, sizeof(line), "按 [SELECT] 切换密码显隐 · 按 [L/R] 切换 3 个设置分页");
    font12_draw_line(GFX_TOP, 18, 143, 364, COL_TEXT_MUTED, line);

    /* Validation / Help Card */
    fb_draw_card(GFX_TOP, 10, 170, 380, 62, COL_CARD_BG,
                 (err_msg && err_msg[0]) ? COL_RED_BD : COL_CARD_BD);
    if (err_msg && err_msg[0] != '\0') {
        font12_draw_line(GFX_TOP, 18, 177, 364, COL_TEXT_ERR, "保存前校验未通过:");
        font12_draw_text(GFX_TOP, 18, 195, 364, COL_TEXT_WARN, err_msg);
    } else {
        font12_draw_text(GFX_TOP, 18, 177, 364, COL_TEXT_SUB,
                         "全功能替代 3DS 系统网络设置: 支持中文 UTF-8 SSID、8 种加密、\n"
                         "静态 IP、自定义/预设 DNS、HTTP 代理与基础认证、自定义 MTU。\n"
                         "完成后按 [Y] 或点击下屏 [保存配置] 即可写入 profiles.json。");
    }

    /* Bottom screen: 3 tabs + scrollable items + Save/Cancel */
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);

    static const char *const k_tabs[3] = { "1.基础", "2.IP/DNS", "3.代理/MTU" };
    for (int t = 0; t < 3; t++) {
        int tx = 8 + t * 103;
        bool act = (t == tab);
        fb_draw_card(GFX_BOTTOM, tx, 6, 98, 22,
                     act ? COL_BLUE_BG : COL_BTN_BG,
                     act ? COL_BLUE_BD : COL_BTN_BD);
        font12_draw_centered(GFX_BOTTOM, tx, 6, 98, 22,
                             act ? RGB8(255, 255, 255) : COL_TEXT_SUB, k_tabs[t]);
    }

    fb_draw_card(GFX_BOTTOM, 8, 32, 304, 150, COL_CARD_BG, COL_CARD_BD);

    int cnt = ed_tab_count(tab);
    int start = calc_scroll_start(cursor, cnt, ED_VIS_ROWS);

    for (int r = 0; r < ED_VIS_ROWS; r++) {
        int idx = start + r;
        if (idx >= cnt) break;
        int y = 37 + r * 23;
        bool is_cur = (idx == cursor);

        if (is_cur) {
            fb_fill_rect(GFX_BOTTOM, 12, y, 296, 21, COL_BLUE_BG);
            fb_fill_rect(GFX_BOTTOM, 12, y, 3, 21, COL_BLUE_BD);
        } else if (r & 1) {
            fb_fill_rect(GFX_BOTTOM, 12, y, 296, 21, COL_CARD_ALT);
        }

        const char *lbl = "";
        char val[96] = {0};
        bool dimmed = false;

        if (tab == ED_TAB_BASIC) {
            switch (idx) {
                case 0:
                    lbl = "备注名称";
                    snprintf(val, sizeof(val), "%s", p->name[0] ? p->name : "<点击输入>");
                    break;
                case 1:
                    lbl = "Wi-Fi SSID";
                    snprintf(val, sizeof(val), "%s", p->ssid_len ? (const char *)p->ssid : "<必填 UTF-8>");
                    break;
                case 2:
                    lbl = "加密方式";
                    snprintf(val, sizeof(val), "< %s >", wifi_security_short_name(p->security));
                    break;
                case 3:
                    lbl = "Wi-Fi 密码";
                    if (p->security == WIFI_SEC_OPEN) {
                        snprintf(val, sizeof(val), "<开放网络无需密码>");
                        dimmed = true;
                    } else if (!p->password[0]) {
                        snprintf(val, sizeof(val), "<点击输入密码>");
                    } else if (show_pass) {
                        snprintf(val, sizeof(val), "%s", p->password);
                    } else {
                        snprintf(val, sizeof(val), "******** (%uB)", (unsigned)strlen(p->password));
                    }
                    break;
            }
        } else if (tab == ED_TAB_NET) {
            switch (idx) {
                case 0: lbl = "IP 获取";  snprintf(val, sizeof(val), "< %s >", p->dhcp ? "DHCP 自动" : "手动静态 IP"); break;
                case 1: lbl = "静态 IP";  snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP>" : ip_s); dimmed = p->dhcp; break;
                case 2: lbl = "子网掩码"; snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP>" : sub_s); dimmed = p->dhcp; break;
                case 3: lbl = "默认网关"; snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP>" : gw_s); dimmed = p->dhcp; break;
                case 4: lbl = "DNS 方式"; snprintf(val, sizeof(val), "< %s >", p->auto_dns ? "自动获取" : "手动指定"); break;
                case 5: lbl = "首选 DNS"; snprintf(val, sizeof(val), "%s", p->auto_dns ? "<自动>" : d1_s); dimmed = p->auto_dns; break;
                case 6: lbl = "备用 DNS"; snprintf(val, sizeof(val), "%s", p->auto_dns ? "<自动>" : d2_s); dimmed = p->auto_dns; break;
                case 7:
                    lbl = "套用 DNS";
                    if (dns_presets && dns_presets->count > 0) {
                        int di = dns_pick % (int)dns_presets->count;
                        snprintf(val, sizeof(val), "< %s > [A]", dns_presets->items[di].name);
                    } else {
                        snprintf(val, sizeof(val), "<无预设>");
                        dimmed = true;
                    }
                    break;
            }
        } else {
            switch (idx) {
                case 0: lbl = "启用代理"; snprintf(val, sizeof(val), "< %s >", p->proxy_enable ? "开启" : "关闭"); break;
                case 1: lbl = "代理地址"; snprintf(val, sizeof(val), "%s", !p->proxy_enable ? "<未启用>" : (p->proxy_host[0] ? p->proxy_host : "<点击输入>")); dimmed = !p->proxy_enable; break;
                case 2: lbl = "代理端口"; snprintf(val, sizeof(val), "%u", (unsigned)p->proxy_port); dimmed = !p->proxy_enable; break;
                case 3: lbl = "代理认证"; snprintf(val, sizeof(val), "< %s >", p->proxy_auth ? "需要账密" : "无需验证"); dimmed = !p->proxy_enable; break;
                case 4: lbl = "代理用户"; snprintf(val, sizeof(val), "%s", (!p->proxy_enable || !p->proxy_auth) ? "<无>" : (p->proxy_user[0] ? p->proxy_user : "<输入>")); dimmed = (!p->proxy_enable || !p->proxy_auth); break;
                case 5: lbl = "代理密码"; snprintf(val, sizeof(val), "%s", (!p->proxy_enable || !p->proxy_auth) ? "<无>" : (p->proxy_pass[0] ? (show_pass ? p->proxy_pass : "********") : "<输入>")); dimmed = (!p->proxy_enable || !p->proxy_auth); break;
                case 6: lbl = "MTU 大小"; snprintf(val, sizeof(val), "< %u > (A自定义)", (unsigned)p->mtu); break;
            }
        }

        font12_draw_line(GFX_BOTTOM, 18, y + 4, 78,
                         is_cur ? RGB8(255, 255, 255) : COL_TEXT_SUB, lbl);
        font12_draw_line(GFX_BOTTOM, 100, y + 4, 202,
                         is_cur ? RGB8(255, 255, 255) : (dimmed ? COL_TEXT_MUTED : COL_TEXT_OK), val);
    }

    fb_draw_card(GFX_BOTTOM, 8, 188, 148, 28, COL_GREEN_BG, COL_GREEN_BD);
    font12_draw_centered(GFX_BOTTOM, 8, 188, 148, 28, RGB8(255, 255, 255), "[Y] 保存配置");

    fb_draw_card(GFX_BOTTOM, 164, 188, 148, 28, COL_BTN_BG, COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 164, 188, 148, 28, COL_TEXT_MAIN, "[B] 取消返回");

    font12_draw_centered(GFX_BOTTOM, 4, 220, 312, 16, COL_TEXT_MUTED,
                         "[L/R]切页签  [A]输入  [左/右]调项  [SEL]显密码");

    gfxFlushBuffers();
    gfxSwapBuffers();
}

static void cycle_mtu(WifiProfile *p, int dir) {
    int n = (int)(sizeof(k_mtu_presets) / sizeof(k_mtu_presets[0]));
    int cur_i = 0;
    for (int i = 0; i < n; i++) {
        if (k_mtu_presets[i] == p->mtu) { cur_i = i; break; }
    }
    p->mtu = k_mtu_presets[(cur_i + dir + n) % n];
}

bool ui_run_profile_editor(WifiProfile *profile,
                           bool is_edit,
                           const DnsPresetList *dns_presets,
                           const char *cfg_svc,
                           int target_slot) {
    if (!profile) return false;

    WifiProfile draft;
    if (is_edit) draft = *profile;
    else profiles_init_default(&draft);

    int tab       = ED_TAB_BASIC;
    int cursor    = is_edit ? 0 : 1;
    int dns_pick  = (dns_presets && dns_presets->count > 1) ? 1 : 0;
    bool show_pw  = false;
    char err_msg[96] = {0};
    int dirty     = 2;

    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);

    while (aptMainLoop()) {
        int cnt = ed_tab_count(tab);
        if (cursor >= cnt) cursor = cnt - 1;

        if (dirty > 0) {
            dirty--;
            draw_editor_screens(&draft, tab, cursor, dns_pick, dns_presets,
                                show_pw, is_edit, cfg_svc, target_slot, err_msg);
        }

        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.py >= 6 && tp.py <= 28) {
                for (int t = 0; t < 3; t++) {
                    int tx = 8 + t * 103;
                    if (tp.px >= tx && tp.px <= tx + 98) {
                        tab = t; cursor = 0; dirty = 2;
                    }
                }
            } else if (tp.py >= 188 && tp.py <= 216) {
                if (tp.px >= 8 && tp.px <= 156)        kDown |= KEY_Y;
                else if (tp.px >= 164 && tp.px <= 312) kDown |= KEY_B;
            } else if (tp.px >= 12 && tp.px <= 308 && tp.py >= 37 && tp.py < 37 + ED_VIS_ROWS * 23) {
                int start = calc_scroll_start(cursor, cnt, ED_VIS_ROWS);
                int tapped = start + (tp.py - 37) / 23;
                if (tapped >= 0 && tapped < cnt) {
                    if (tapped == cursor) kDown |= KEY_A;
                    else { cursor = tapped; dirty = 2; }
                }
            }
        }

        if (kDown & KEY_L) { tab = (tab + 2) % 3; cursor = 0; dirty = 2; continue; }
        if (kDown & KEY_R) { tab = (tab + 1) % 3; cursor = 0; dirty = 2; continue; }
        if (kDown & KEY_SELECT) { show_pw = !show_pw; dirty = 2; continue; }
        if (kDown & KEY_B) return false;

        if (kDown & KEY_UP) {
            cursor = (cursor + cnt - 1) % cnt;
            dirty = 2;
        } else if (kDown & KEY_DOWN) {
            cursor = (cursor + 1) % cnt;
            dirty = 2;
        } else if (kDown & (KEY_LEFT | KEY_RIGHT)) {
            int dir = (kDown & KEY_RIGHT) ? 1 : -1;
            if (tab == ED_TAB_BASIC && cursor == 2) {
                draft.security = (dir > 0) ? wifi_security_next_ui(draft.security)
                                           : wifi_security_prev_ui(draft.security);
                dirty = 2;
            } else if (tab == ED_TAB_NET) {
                if (cursor == 0) {
                    draft.dhcp = !draft.dhcp;
                    if (!draft.dhcp && profiles_ipv4_is_zero(draft.subnet)) {
                        profiles_parse_ipv4("255.255.255.0", draft.subnet);
                    }
                    dirty = 2;
                } else if (cursor == 4) {
                    draft.auto_dns = !draft.auto_dns;
                    dirty = 2;
                } else if (cursor == 7 && dns_presets && dns_presets->count > 0) {
                    int n = (int)dns_presets->count;
                    dns_pick = (dns_pick + dir + n) % n;
                    dirty = 2;
                }
            } else if (tab == ED_TAB_PROXY) {
                if (cursor == 0) { draft.proxy_enable = !draft.proxy_enable; dirty = 2; }
                else if (cursor == 3 && draft.proxy_enable) { draft.proxy_auth = !draft.proxy_auth; dirty = 2; }
                else if (cursor == 6) { cycle_mtu(&draft, dir); dirty = 2; }
            }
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
            if (tab == ED_TAB_BASIC) {
                if (cursor == 0) {
                    char tmp[WIFI_MAX_NAME_LEN + 1] = {0};
                    if (prompt_swkbd_utf8("输入配置备注名 (UTF-8)", draft.name,
                                          tmp, sizeof(tmp), WIFI_MAX_NAME_LEN, false, false)) {
                        snprintf(draft.name, sizeof(draft.name), "%s", tmp);
                    }
                } else if (cursor == 1) {
                    char tmp[128] = {0};
                    if (prompt_swkbd_utf8("输入 Wi-Fi SSID (UTF-8 最长 32 字节)",
                                          (const char *)draft.ssid,
                                          tmp, sizeof(tmp), 32, false, false)) {
                        size_t len = strlen(tmp);
                        if (len == 0 || len > WIFI_MAX_SSID_LEN) {
                            snprintf(err_msg, sizeof(err_msg),
                                     "SSID 长度为 %u 字节，超过 32 字节上限", (unsigned)len);
                        } else {
                            memcpy(draft.ssid, tmp, len + 1);
                            draft.ssid_len = (uint8_t)len;
                            if (draft.name[0] == '\0') {
                                snprintf(draft.name, sizeof(draft.name), "%s", tmp);
                            }
                        }
                    }
                } else if (cursor == 2) {
                    draft.security = wifi_security_next_ui(draft.security);
                } else if (cursor == 3 && draft.security != WIFI_SEC_OPEN) {
                    char tmp[128] = {0};
                    if (prompt_swkbd_utf8("输入 Wi-Fi 密码 (8~64 字节)", draft.password,
                                          tmp, sizeof(tmp), WIFI_MAX_PASS_LEN, !show_pw, false)) {
                        size_t len = strlen(tmp);
                        if (len > WIFI_MAX_PASS_LEN) {
                            snprintf(err_msg, sizeof(err_msg), "密码超过 64 字节上限");
                        } else {
                            memcpy(draft.password, tmp, len + 1);
                            if (wifi_security_is_wep(draft.security)) {
                                draft.security = wifi_security_from_string("WEP", len);
                            }
                        }
                    }
                }
            } else if (tab == ED_TAB_NET) {
                if (cursor == 0) {
                    draft.dhcp = !draft.dhcp;
                    if (!draft.dhcp && profiles_ipv4_is_zero(draft.subnet)) {
                        profiles_parse_ipv4("255.255.255.0", draft.subnet);
                    }
                } else if (cursor == 1 && !draft.dhcp) {
                    edit_ipv4_field("静态 IP (如 192.168.1.50)", draft.ip, err_msg, sizeof(err_msg));
                } else if (cursor == 2 && !draft.dhcp) {
                    edit_ipv4_field("子网掩码 (如 255.255.255.0)", draft.subnet, err_msg, sizeof(err_msg));
                } else if (cursor == 3 && !draft.dhcp) {
                    edit_ipv4_field("默认网关 (如 192.168.1.1)", draft.gateway, err_msg, sizeof(err_msg));
                } else if (cursor == 4) {
                    draft.auto_dns = !draft.auto_dns;
                } else if (cursor == 5 && !draft.auto_dns) {
                    edit_ipv4_field("首选 DNS (如 1.1.1.1)", draft.dns1, err_msg, sizeof(err_msg));
                } else if (cursor == 6 && !draft.auto_dns) {
                    edit_ipv4_field("备用 DNS (如 8.8.8.8)", draft.dns2, err_msg, sizeof(err_msg));
                } else if (cursor == 7 && dns_presets && dns_presets->count > 0) {
                    const DnsPreset *dp = &dns_presets->items[dns_pick % (int)dns_presets->count];
                    draft.auto_dns = dp->auto_dns;
                    memcpy(draft.dns1, dp->dns1, 4);
                    memcpy(draft.dns2, dp->dns2, 4);
                }
            } else {
                if (cursor == 0) {
                    draft.proxy_enable = !draft.proxy_enable;
                } else if (cursor == 1 && draft.proxy_enable) {
                    char tmp[64] = {0};
                    if (prompt_swkbd_utf8("输入代理服务器地址 (最长 47 字符)", draft.proxy_host,
                                          tmp, sizeof(tmp), WIFI_MAX_PROXY_HOST, false, false)) {
                        snprintf(draft.proxy_host, sizeof(draft.proxy_host), "%s", tmp);
                    }
                } else if (cursor == 2 && draft.proxy_enable) {
                    char cur[16], tmp[16] = {0};
                    snprintf(cur, sizeof(cur), "%u", (unsigned)draft.proxy_port);
                    if (prompt_swkbd_utf8("输入代理端口 (1~65535)", cur,
                                          tmp, sizeof(tmp), 5, false, true)) {
                        long v = strtol(tmp, NULL, 10);
                        if (v >= 1 && v <= 65535) draft.proxy_port = (uint16_t)v;
                        else snprintf(err_msg, sizeof(err_msg), "代理端口必须在 1~65535 之间");
                    }
                } else if (cursor == 3 && draft.proxy_enable) {
                    draft.proxy_auth = !draft.proxy_auth;
                } else if (cursor == 4 && draft.proxy_enable && draft.proxy_auth) {
                    char tmp[48] = {0};
                    if (prompt_swkbd_utf8("输入代理用户名 (最长 31 字符)", draft.proxy_user,
                                          tmp, sizeof(tmp), WIFI_MAX_PROXY_USER, false, false)) {
                        snprintf(draft.proxy_user, sizeof(draft.proxy_user), "%s", tmp);
                    }
                } else if (cursor == 5 && draft.proxy_enable && draft.proxy_auth) {
                    char tmp[48] = {0};
                    if (prompt_swkbd_utf8("输入代理密码 (最长 31 字符)", draft.proxy_pass,
                                          tmp, sizeof(tmp), WIFI_MAX_PROXY_PASS, !show_pw, false)) {
                        snprintf(draft.proxy_pass, sizeof(draft.proxy_pass), "%s", tmp);
                    }
                } else if (cursor == 6) {
                    char cur[16], tmp[16] = {0};
                    snprintf(cur, sizeof(cur), "%u", (unsigned)draft.mtu);
                    if (prompt_swkbd_utf8("输入 MTU 数值 (576~1500, 默认 1400)", cur,
                                          tmp, sizeof(tmp), 4, false, true)) {
                        long v = strtol(tmp, NULL, 10);
                        if (v >= 576 && v <= 1500) draft.mtu = (uint16_t)v;
                        else snprintf(err_msg, sizeof(err_msg), "MTU 必须在 576~1500 之间");
                    }
                }
            }
            dirty = 2;
        }

        gspWaitForVBlank();
    }

    return false;
}
