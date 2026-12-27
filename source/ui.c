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

#define MAIN_LIST_ROWS  7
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
 * Shared Top Header (with integrated online IP status) + 3 Spacious Slot Cards
 * ============================================================================ */
static void draw_top_header_and_slots(const UiMainState *st, int highlight_slot) {
    fb_fill_rect(GFX_TOP, 0, 0, 400, 240, COL_TOP_BG);
    fb_fill_rect(GFX_TOP, 0, 0, 400, 24, COL_HEADER_BG);
    font12_draw_line(GFX_TOP, 8, 6, 128, RGB8(255, 255, 255), "3DS Wi-Fi Manager");

    const char *svc = (st && st->cfg_svc) ? st->cfg_svc : "none";
    bool svc_ok = (strcmp(svc, "none") != 0);
    draw_badge(GFX_TOP, 134, 4, 38, 16,
               svc_ok ? RGB8(22, 101, 52) : COL_RED_BG,
               svc_ok ? COL_GREEN_BD : COL_RED_BD,
               RGB8(255, 255, 255), svc_ok ? svc : "无权");

    /* Live online indicator + IP integrated directly into header bar */
    const WifiConnectReport *net = st ? st->net : NULL;
    bool online = (net != NULL && net->connected);
    fb_draw_wifi_bars(GFX_TOP, 178, 6, net ? net->wifi_strength : 0, online);
    if (online) {
        char ip_hdr[40];
        snprintf(ip_hdr, sizeof(ip_hdr), "%s", net->ip_str);
        font12_draw_line(GFX_TOP, 196, 6, 114, COL_TEXT_OK, ip_hdr);
    } else {
        font12_draw_line(GFX_TOP, 196, 6, 114, COL_TEXT_WARN, "离线");
    }

    fb_draw_topbar_status(s_mcu_ready);

    /* 3 Spacious Horizontal NAND Slot Cards (y=30, h=76, x=10 / 139 / 268, w=122) */
    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        int x = 10 + i * 129;
        int y = 30;
        int w = 122;
        int h = 76;
        bool is_target = (highlight_slot == i || highlight_slot == 3);
        const WifiSlotSummary *s = (st && st->slots) ? &st->slots[i] : NULL;

        fb_draw_card(GFX_TOP, x, y, w, h,
                     is_target ? RGB8(26, 37, 58) : COL_CARD_BG,
                     is_target ? COL_BLUE_BD : COL_CARD_BD);

        fb_fill_rect(GFX_TOP, x + 1, y + 1, w - 2, 19,
                     is_target ? COL_BLUE_BG : RGB8(30, 38, 54));

        char hdr[32];
        if (highlight_slot == i) {
            snprintf(hdr, sizeof(hdr), "槽位 %d [目标]", i + 1);
        } else if (highlight_slot == 3) {
            snprintf(hdr, sizeof(hdr), "槽位 %d [全选]", i + 1);
        } else {
            snprintf(hdr, sizeof(hdr), "槽位 %d", i + 1);
        }
        font12_draw_line(GFX_TOP, x + 5, y + 4, w - 22, RGB8(255, 255, 255), hdr);

        if (s && s->backup_exists) {
            font12_draw_line(GFX_TOP, x + w - 16, y + 4, 14, COL_TEXT_OK, "备");
        }

        if (s && s->occupied) {
            const WifiProfile *sp = &s->profile;
            font12_draw_line(GFX_TOP, x + 6, y + 25, w - 12, COL_TEXT_MAIN, (const char *)sp->ssid);

            char meta[48];
            snprintf(meta, sizeof(meta), "%s · %s",
                     wifi_security_short_name(sp->security),
                     sp->dhcp ? "DHCP" : "静态");
            font12_draw_line(GFX_TOP, x + 6, y + 42, w - 12, COL_TEXT_SUB, meta);

            char sub[80];
            if (!sp->auto_dns) {
                char d1[16];
                profiles_format_ipv4(sp->dns1, d1);
                snprintf(sub, sizeof(sub), "DNS:%s%s", d1, sp->proxy_enable ? " 代" : "");
                font12_draw_line(GFX_TOP, x + 6, y + 58, w - 12, RGB8(103, 232, 249), sub);
            } else if (sp->proxy_enable) {
                snprintf(sub, sizeof(sub), "代理:%s:%u", sp->proxy_host, (unsigned)sp->proxy_port);
                font12_draw_line(GFX_TOP, x + 6, y + 58, w - 12, COL_TEXT_WARN, sub);
            } else {
                snprintf(sub, sizeof(sub), "DNS:自动  MTU:%u", (unsigned)sp->mtu);
                font12_draw_line(GFX_TOP, x + 6, y + 58, w - 12, COL_TEXT_MUTED, sub);
            }
        } else {
            font12_draw_line(GFX_TOP, x + 6, y + 31, w - 12, COL_TEXT_MUTED, "<空槽位>");
            font12_draw_line(GFX_TOP, x + 6, y + 50, w - 12, RGB8(100, 116, 139), "可直接写入配置");
        }
    }
}

/* ============================================================================
 * Main Screen Top Lower Card (y=112..234, h=122): Detail + Preview + Log
 * ============================================================================ */
static void draw_main_top(const UiMainState *st) {
    int slot = st ? st->target_slot : WIFI_DEFAULT_SLOT_IDX;
    draw_top_header_and_slots(st, slot);

    fb_draw_card(GFX_TOP, 10, 112, 380, 122, COL_CARD_BG, COL_CARD_BD);

    const WifiProfileList *list = st ? st->profiles : NULL;
    int sel = st ? st->selected_profile : 0;
    if (list && list->count > 0 && sel >= 0 && sel < (int)list->count) {
        const WifiProfile *p = &list->items[sel];
        bool is_utf8 = profiles_has_non_ascii(p->ssid, p->ssid_len);

        /* Row 1: Name + badges + SSID byte length */
        font12_draw_line(GFX_TOP, 18, 118, 224, COL_TEXT_MAIN, p->name);

        int rx = 382;
        char blen[16];
        snprintf(blen, sizeof(blen), "%u/32B", (unsigned)p->ssid_len);
        int bw = font12_measure_text(blen);
        rx -= bw;
        font12_draw_line(GFX_TOP, rx, 118, bw + 2, COL_TEXT_MUTED, blen);

        if (p->proxy_enable) {
            rx -= 36;
            draw_badge(GFX_TOP, rx, 116, 32, 15, COL_AMBER_BG, COL_AMBER_BD, RGB8(255, 255, 255), "代理");
        }
        rx -= 44;
        draw_badge(GFX_TOP, rx, 116, 40, 15,
                   is_utf8 ? RGB8(14, 116, 144) : RGB8(30, 41, 59),
                   is_utf8 ? RGB8(103, 232, 249) : RGB8(71, 85, 105),
                   RGB8(255, 255, 255), is_utf8 ? "UTF-8" : "ASCII");

        /* Row 2: SSID + Plaintext Password (always visible!) */
        char sline[96];
        snprintf(sline, sizeof(sline), "SSID: %s", (const char *)p->ssid);
        font12_draw_line(GFX_TOP, 18, 136, 194, COL_TEXT_INFO, sline);

        char pline[96];
        if (p->security == WIFI_SEC_OPEN) {
            snprintf(pline, sizeof(pline), "密码: <开放无密码>");
            font12_draw_line(GFX_TOP, 216, 136, 166, COL_TEXT_MUTED, pline);
        } else {
            snprintf(pline, sizeof(pline), "密码: %s", p->password[0] ? p->password : "<空>");
            font12_draw_line(GFX_TOP, 216, 136, 166, COL_TEXT_WARN, pline);
        }

        /* Row 3: Security + IP + DNS + Proxy/MTU */
        char d1[16], ip[16];
        profiles_format_ipv4(p->dns1, d1);
        profiles_format_ipv4(p->ip, ip);
        char nline[144];
        if (p->proxy_enable) {
            snprintf(nline, sizeof(nline), "%s | %s | DNS:%s | 代理:%s:%u",
                     wifi_security_short_name(p->security),
                     p->dhcp ? "DHCP" : ip,
                     p->auto_dns ? "自动" : d1,
                     p->proxy_host, (unsigned)p->proxy_port);
        } else {
            snprintf(nline, sizeof(nline), "%s | IP:%s | DNS:%s | 代理:关 | MTU:%u",
                     wifi_security_short_name(p->security),
                     p->dhcp ? "DHCP" : ip,
                     p->auto_dns ? "自动" : d1,
                     (unsigned)p->mtu);
        }
        font12_draw_line(GFX_TOP, 18, 154, 364, COL_TEXT_SUB, nline);

        /* Row 4: Live Connect Progress Bar OR Action Overwrite Preview Bar */
        if (st && st->busy_banner && st->busy_banner[0] != '\0') {
            fb_draw_card(GFX_TOP, 16, 174, 368, 26, RGB8(24, 36, 56), COL_BLUE_BD);
            font12_draw_line(GFX_TOP, 22, 180, 222, COL_TEXT_WARN, st->busy_banner);
            fb_draw_progress(GFX_TOP, 248, 181, 130, 12, st->busy_progress,
                             RGB8(56, 189, 248), RGB8(34, 40, 52), RGB8(70, 82, 105));
        } else {
            bool need_confirm = (slot != WIFI_DEFAULT_SLOT_IDX && st->slots && st->slots[slot].occupied);
            fb_draw_card(GFX_TOP, 16, 174, 368, 26,
                         need_confirm ? RGB8(66, 38, 14) : RGB8(15, 52, 42),
                         need_confirm ? COL_AMBER_BD : COL_GREEN_BD);
            char prev[128];
            if (need_confirm) {
                snprintf(prev, sizeof(prev), "按 A: [%s] -> 覆写 槽位 %d (非空, 弹窗确认)",
                         (const char *)p->ssid, slot + 1);
                font12_draw_line(GFX_TOP, 24, 181, 352, COL_TEXT_WARN, prev);
            } else {
                snprintf(prev, sizeof(prev), "按 A: [%s] -> 覆写 槽位 %d 并立即重连",
                         (const char *)p->ssid, slot + 1);
                font12_draw_line(GFX_TOP, 24, 181, 352, COL_TEXT_OK, prev);
            }
        }
    } else {
        if (st && st->busy_banner && st->busy_banner[0] != '\0') {
            font12_draw_line(GFX_TOP, 22, 144, 356, COL_TEXT_WARN, st->busy_banner);
            fb_draw_progress(GFX_TOP, 22, 166, 356, 14, st->busy_progress,
                             RGB8(56, 189, 248), RGB8(34, 40, 52), RGB8(70, 82, 105));
        } else {
            font12_draw_text(GFX_TOP, 22, 136, 356, COL_TEXT_MUTED,
                             "配置库为空。\n请点击下屏 [+ 新建 Wi-Fi 配置] 添加新网络，\n或按 [Y] 打开槽位管理操作主机槽位。");
        }
    }

    /* Row 5: Latest activity log line */
    if (s_log_count > 0) {
        const UiLogEntry *last = &s_logs[s_log_count - 1];
        u32 lc = log_level_color(last->level);
        fb_fill_rect(GFX_TOP, 18, 215, 5, 5, lc);
        font12_draw_line(GFX_TOP, 28, 211, 354, lc, last->text);
    } else {
        font12_draw_line(GFX_TOP, 18, 211, 364, COL_TEXT_MUTED,
                         "左/右 或 L/R 切换目标槽位 · A 写入并连接");
    }
}

/* ============================================================================
 * Main Screen Bottom (320 x 240 · Clean 7-Row List + 2 Touch Buttons + Legend)
 * ============================================================================ */
static void draw_main_bottom(const UiMainState *st) {
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);

    /* 1. Spacious SD Card Profile List Card (x=8, y=8, w=304, h=172 -> 7 rows) */
    fb_draw_card(GFX_BOTTOM, 8, 8, 304, 172, COL_CARD_BG, COL_CARD_BD);

    const WifiProfileList *list = st ? st->profiles : NULL;
    int total = list ? (int)list->count : 0;
    int sel   = st ? st->selected_profile : 0;
    if (sel < 0) sel = 0;
    if (total > 0 && sel >= total) sel = total - 1;

    if (total == 0) {
        font12_draw_centered(GFX_BOTTOM, 12, 20, 296, 148, COL_TEXT_MUTED,
                             "暂无 Wi-Fi 配置 · 请点击下方 [+ 新建 Wi-Fi 配置]");
    } else {
        int start = calc_scroll_start(sel, total, MAIN_LIST_ROWS);
        bool has_scroll = (total > MAIN_LIST_ROWS);
        int row_w = has_scroll ? 290 : 296;

        for (int row = 0; row < MAIN_LIST_ROWS; row++) {
            int idx = start + row;
            if (idx >= total) break;
            int y = 13 + row * 23;
            bool is_sel = (idx == sel);
            const WifiProfile *p = &list->items[idx];

            if (is_sel) {
                fb_fill_rect(GFX_BOTTOM, 12, y, row_w, 22, COL_BLUE_BG);
                fb_fill_rect(GFX_BOTTOM, 12, y, 3, 22, COL_BLUE_BD);
            } else if (row & 1) {
                fb_fill_rect(GFX_BOTTOM, 12, y, row_w, 22, COL_CARD_ALT);
            }

            int right_edge = 12 + row_w - 4;
            int sec_w = 54;
            int sec_x = right_edge - sec_w;
            draw_badge(GFX_BOTTOM, sec_x, y + 3, sec_w, 16,
                       is_sel ? RGB8(29, 78, 216) : RGB8(30, 41, 59),
                       is_sel ? COL_BLUE_BD : RGB8(71, 85, 105),
                       RGB8(255, 255, 255), wifi_security_short_name(p->security));

            int tx_limit = sec_x - 4;
            if (profiles_has_non_ascii(p->ssid, p->ssid_len)) {
                int u_w = 32;
                int u_x = tx_limit - u_w;
                draw_badge(GFX_BOTTOM, u_x, y + 3, u_w, 16,
                           RGB8(14, 116, 144), RGB8(103, 232, 249),
                           RGB8(255, 255, 255), "UTF8");
                tx_limit = u_x - 4;
            }
            if (p->proxy_enable) {
                int p_w = 18;
                int p_x = tx_limit - p_w;
                draw_badge(GFX_BOTTOM, p_x, y + 3, p_w, 16,
                           COL_AMBER_BG, COL_AMBER_BD, RGB8(255, 255, 255), "代");
                tx_limit = p_x - 4;
            }

            char rtxt[80];
            snprintf(rtxt, sizeof(rtxt), "%02d. %s", idx + 1, p->name);
            font12_draw_line(GFX_BOTTOM, 19, y + 5, tx_limit - 19,
                             is_sel ? RGB8(255, 255, 255) : COL_TEXT_MAIN, rtxt);
        }

        if (has_scroll) {
            int track_x = 305, track_y = 13, track_h = 160;
            fb_fill_rect(GFX_BOTTOM, track_x, track_y, 3, track_h, RGB8(36, 44, 62));
            int thumb_h = (track_h * MAIN_LIST_ROWS) / total;
            if (thumb_h < 16) thumb_h = 16;
            int thumb_y = track_y + ((track_h - thumb_h) * start) / (total - MAIN_LIST_ROWS);
            fb_fill_rect(GFX_BOTTOM, track_x, thumb_y, 3, thumb_h, COL_BLUE_BD);
        }
    }

    /* 2. Two Dedicated Spacious Touch Buttons (y=186..214) */
    fb_draw_card(GFX_BOTTOM, 8, 186, 150, 28, COL_BLUE_BG, COL_BLUE_BD);
    font12_draw_centered(GFX_BOTTOM, 8, 186, 150, 28, RGB8(255, 255, 255), "+ 新建 Wi-Fi 配置");

    fb_draw_card(GFX_BOTTOM, 164, 186, 148, 28, COL_AMBER_BG, COL_AMBER_BD);
    font12_draw_centered(GFX_BOTTOM, 164, 186, 148, 28, RGB8(255, 255, 255), "快捷 DNS / 槽位管理");

    /* 3. Single Clean Physical Key Legend */
    font12_draw_centered(GFX_BOTTOM, 4, 220, 312, 16, COL_TEXT_MUTED,
                         "A:覆写连接  X:编辑  Y:DNS/槽位  SEL:删除  START:退出");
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

    /* Profile list rows (y=13 .. 13 + 7*23) */
    if (total_profiles > 0 && tx >= 12 && tx <= 304 && ty >= 13 && ty < 13 + MAIN_LIST_ROWS * 23) {
        int start = calc_scroll_start(selected, total_profiles, MAIN_LIST_ROWS);
        int idx = start + (ty - 13) / 23;
        if (idx >= 0 && idx < total_profiles) {
            if (out_row_idx) *out_row_idx = idx;
            return UI_ACT_ROW;
        }
    }

    /* Two dedicated touch buttons (y=186..214) */
    if (ty >= 186 && ty <= 214) {
        if (tx >= 8 && tx <= 158)   return UI_ACT_NEW;
        if (tx >= 164 && tx <= 312) return UI_ACT_HUB;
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
 * 3DS Software Keyboard (swkbd) — Full UTF-8 Plaintext + Anti-Flicker Restore
 * ============================================================================ */
static bool prompt_swkbd_utf8(const char *hint,
                              const char *initial,
                              char *out_buf,
                              size_t out_buf_size,
                              int max_input_chars,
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
                           input, sizeof(input), 15, true)) {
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
                           name, sizeof(name), DNS_MAX_NAME_LEN, false) || name[0] == '\0') {
        return false;
    }

    char d1_str[32] = {0};
    if (!prompt_swkbd_utf8("输入首选 DNS (如 1.1.1.1)", "",
                           d1_str, sizeof(d1_str), 15, true)) {
        return false;
    }
    if (!profiles_parse_ipv4(d1_str, out_preset->dns1) || profiles_ipv4_is_zero(out_preset->dns1)) {
        ui_log(UI_LOG_ERR, "首选 DNS 格式无效");
        return false;
    }

    char d2_str[32] = {0};
    if (prompt_swkbd_utf8("输入备用 DNS (留空默认 1.1.1.1)", "1.1.1.1",
                          d2_str, sizeof(d2_str), 15, true) && d2_str[0] != '\0') {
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
 * 2-Tab Slot & Quick DNS Hub (Quick DNS Switcher + Direct Built-in Slot Tools)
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
    draw_top_header_and_slots(st, (tab == 0) ? dns_scope : target_slot);

    fb_draw_card(GFX_TOP, 10, 112, 380, 122, COL_CARD_BG, COL_CARD_BD);
    if (tab == 0) {
        font12_draw_line(GFX_TOP, 18, 120, 364, COL_TEXT_INFO,
                         "快捷 DNS 切换 (就地修改 NAND DNS，保留 SSID / 密码 / IP / 代理)");
        if (dns_presets && dns_presets->count > 0 && dns_cursor >= 0 && dns_cursor < (int)dns_presets->count) {
            const DnsPreset *dp = &dns_presets->items[dns_cursor];
            char l1[96], l2[96];
            snprintf(l1, sizeof(l1), "选中预设: %s", dp->name);
            font12_draw_line(GFX_TOP, 18, 140, 364, COL_TEXT_MAIN, l1);
            if (dp->auto_dns) {
                snprintf(l2, sizeof(l2), "DNS 详情: 自动获取 (清空手动 DNS)");
            } else {
                char b1[16], b2[16];
                profiles_format_ipv4(dp->dns1, b1);
                profiles_format_ipv4(dp->dns2, b2);
                snprintf(l2, sizeof(l2), "首选 DNS: %s     备用 DNS: %s", b1, b2);
            }
            font12_draw_line(GFX_TOP, 18, 158, 364, COL_TEXT_OK, l2);

            char scope_txt[80];
            if (dns_scope == 3) {
                snprintf(scope_txt, sizeof(scope_txt), "作用范围: 全部已配置槽位 (槽位 1 + 2 + 3)");
            } else {
                snprintf(scope_txt, sizeof(scope_txt), "作用范围: 仅修改 槽位 %d (0x%08lX)",
                         dns_scope + 1, (unsigned long)wifi_slot_blk_id(dns_scope));
            }
            font12_draw_line(GFX_TOP, 18, 178, 364, COL_TEXT_WARN, scope_txt);
        }
    } else {
        char h[80];
        snprintf(h, sizeof(h), "槽位 %d 管理 (Block 0x%08lX)",
                 target_slot + 1, (unsigned long)wifi_slot_blk_id(target_slot));
        font12_draw_line(GFX_TOP, 18, 120, 364, COL_TEXT_INFO, h);

        const WifiSlotSummary *s = (st && st->slots) ? &st->slots[target_slot] : NULL;
        if (s && s->occupied) {
            const WifiProfile *p = &s->profile;
            char l1[112], l2[112], l3[128];
            snprintf(l1, sizeof(l1), "SSID: %s (%uB)   加密: %s",
                     (const char *)p->ssid, (unsigned)p->ssid_len, wifi_security_short_name(p->security));
            font12_draw_line(GFX_TOP, 18, 140, 364, COL_TEXT_MAIN, l1);

            snprintf(l2, sizeof(l2), "密码: %s",
                     p->security == WIFI_SEC_OPEN ? "<无密码>" : (p->password[0] ? p->password : "<空>"));
            font12_draw_line(GFX_TOP, 18, 158, 364, COL_TEXT_WARN, l2);

            char d1[16];
            profiles_format_ipv4(p->dns1, d1);
            snprintf(l3, sizeof(l3), "IP:%s  DNS:%s  代理:%s  MTU:%u  备份:%s",
                     p->dhcp ? "DHCP" : "静态",
                     p->auto_dns ? "自动" : d1,
                     p->proxy_enable ? "开" : "关",
                     (unsigned)p->mtu,
                     s->backup_exists ? "有" : "无");
            font12_draw_line(GFX_TOP, 18, 176, 364, COL_TEXT_SUB, l3);
        } else {
            font12_draw_line(GFX_TOP, 18, 148, 364, COL_TEXT_MUTED,
                             "当前槽位为空。可直接选第 1 项新建写入该槽位，或从备份恢复。");
        }
    }

    if (s_log_count > 0) {
        const UiLogEntry *last = &s_logs[s_log_count - 1];
        u32 lc = log_level_color(last->level);
        fb_fill_rect(GFX_TOP, 18, 215, 5, 5, lc);
        font12_draw_line(GFX_TOP, 28, 211, 354, lc, last->text);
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
    font12_draw_centered(GFX_BOTTOM, 164, 6, 148, 24, RGB8(255, 255, 255), "自带槽位管理 (R)");

    if (tab == 0) {
        fb_draw_card(GFX_BOTTOM, 8, 34, 304, 22, RGB8(28, 40, 62), COL_BLUE_BD);
        char scope_lbl[64];
        if (dns_scope == 3) {
            snprintf(scope_lbl, sizeof(scope_lbl), "目标: < 全部已配置槽位 (1+2+3) >");
        } else {
            snprintf(scope_lbl, sizeof(scope_lbl), "目标: < 仅 槽位 %d >  (左/右切换)", dns_scope + 1);
        }
        font12_draw_centered(GFX_BOTTOM, 8, 34, 304, 22, COL_TEXT_WARN, scope_lbl);

        fb_draw_card(GFX_BOTTOM, 8, 60, 304, 118, COL_CARD_BG, COL_CARD_BD);
        int total = dns_presets ? (int)dns_presets->count : 0;
        int start = calc_scroll_start(dns_cursor, total, HUB_DNS_VISIBLE);
        for (int r = 0; r < HUB_DNS_VISIBLE; r++) {
            int idx = start + r;
            if (idx >= total) break;
            int y = 65 + r * 22;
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

        fb_draw_card(GFX_BOTTOM, 8, 184, 148, 28, COL_BLUE_BG, COL_BLUE_BD);
        font12_draw_centered(GFX_BOTTOM, 8, 184, 148, 28, RGB8(255, 255, 255), "+ 新增自定义 DNS");

        fb_draw_card(GFX_BOTTOM, 164, 184, 148, 28, COL_BTN_BG, COL_BTN_BD);
        font12_draw_centered(GFX_BOTTOM, 164, 184, 148, 28, COL_TEXT_MAIN, "返回主界面");

        font12_draw_centered(GFX_BOTTOM, 4, 220, 312, 16, COL_TEXT_MUTED,
                             "A:应用DNS  左/右:切范围  SEL:删除  B/Y:返回");
    } else {
        fb_draw_card(GFX_BOTTOM, 8, 34, 304, 22, RGB8(38, 28, 62), COL_PURPLE_BD);
        char slbl[64];
        snprintf(slbl, sizeof(slbl), "当前管理: < 槽位 %d >  (左/右切换)", target_slot + 1);
        font12_draw_centered(GFX_BOTTOM, 8, 34, 304, 22, RGB8(255, 255, 255), slbl);

        static const char *const k_ops[HUB_SLOT_OPS] = {
            "1. 直接编辑当前槽位并写回 NAND",
            "2. 仅测试连接当前槽位 (不覆写)",
            "3. 从当前槽位导入到 SD 配置库",
            "4. 备份当前槽位 (slotN_backup.bin)",
            "5. 从 SD 备份恢复当前槽位到 NAND",
            "6. 清空当前 NAND 槽位 (保留备份)"
        };

        fb_draw_card(GFX_BOTTOM, 8, 60, 304, 126, COL_CARD_BG, COL_CARD_BD);
        for (int i = 0; i < HUB_SLOT_OPS; i++) {
            int y = 64 + i * 20;
            bool sel = (i == slot_cursor);
            if (sel) {
                fb_fill_rect(GFX_BOTTOM, 12, y, 296, 19, (i == 5) ? COL_RED_BG : COL_BLUE_BG);
                fb_fill_rect(GFX_BOTTOM, 12, y, 3, 19, (i == 5) ? COL_RED_BD : COL_BLUE_BD);
            } else if (i & 1) {
                fb_fill_rect(GFX_BOTTOM, 12, y, 296, 19, COL_CARD_ALT);
            }
            font12_draw_line(GFX_BOTTOM, 18, y + 4, 286,
                             sel ? RGB8(255, 255, 255) : (i == 5 ? COL_TEXT_WARN : COL_TEXT_MAIN),
                             k_ops[i]);
        }

        fb_draw_card(GFX_BOTTOM, 8, 190, 304, 24, COL_BTN_BG, COL_BTN_BD);
        font12_draw_centered(GFX_BOTTOM, 8, 190, 304, 24, COL_TEXT_MAIN, "返回主界面");

        font12_draw_centered(GFX_BOTTOM, 4, 220, 312, 16, COL_TEXT_MUTED,
                             "A:执行  L/R:切页签  左/右:切槽位  B/Y:返回");
    }

    gfxFlushBuffers();
    gfxSwapBuffers();
}

void ui_run_slot_dns_hub(UiMainState *st,
                         DnsPresetList *dns_presets,
                         int *in_out_target_slot,
                         UiHubDispatchFn dispatch,
                         void *user_ctx) {
    int tab         = 0;
    int target_slot = (in_out_target_slot && *in_out_target_slot >= 0 && *in_out_target_slot < WIFI_SLOT_COUNT)
                          ? *in_out_target_slot
                          : WIFI_DEFAULT_SLOT_IDX;
    int dns_scope   = target_slot;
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
                if (tp.py >= 65 && tp.py < 65 + HUB_DNS_VISIBLE * 22 && dns_presets && dns_presets->count > 0) {
                    int start = calc_scroll_start(dns_cursor, (int)dns_presets->count, HUB_DNS_VISIBLE);
                    int tapped = start + (tp.py - 65) / 22;
                    if (tapped >= 0 && tapped < (int)dns_presets->count) {
                        dns_cursor = tapped;
                        dirty = 2;
                    }
                } else if (tp.py >= 184 && tp.py <= 212) {
                    if (tp.px >= 8 && tp.px <= 156)        kDown |= KEY_X;
                    else if (tp.px >= 164 && tp.px <= 312) kDown |= KEY_B;
                }
            } else {
                if (tp.py >= 64 && tp.py < 64 + HUB_SLOT_OPS * 20) {
                    int tapped = (tp.py - 64) / 20;
                    if (tapped >= 0 && tapped < HUB_SLOT_OPS) {
                        if (tapped == slot_cursor) kDown |= KEY_A;
                        else { slot_cursor = tapped; dirty = 2; }
                    }
                } else if (tp.py >= 190 && tp.py <= 214) {
                    kDown |= KEY_B;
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
                    UI_HUB_EDIT_SLOT,
                    UI_HUB_CONNECT_SLOT,
                    UI_HUB_IMPORT_SLOT,
                    UI_HUB_BACKUP_SLOT,
                    UI_HUB_RESTORE_SLOT,
                    UI_HUB_CLEAR_SLOT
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
 * Plaintext password always visible; START or touch [保存配置] saves; B cancels.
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
                                bool is_edit,
                                const char *custom_title,
                                const char *cfg_svc,
                                int target_slot,
                                const char *err_msg) {
    fb_fill_rect(GFX_TOP, 0, 0, 400, 240, COL_TOP_BG);
    fb_fill_rect(GFX_TOP, 0, 0, 400, 24, COL_HEADER_BG);
    const char *hdr_title = (custom_title && custom_title[0])
                                ? custom_title
                                : (is_edit ? "详细编辑 Wi-Fi 配置" : "新建 Wi-Fi 配置");
    font12_draw_line(GFX_TOP, 10, 6, 286, RGB8(255, 255, 255), hdr_title);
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
                 p->security == WIFI_SEC_OPEN ? "<无>" : (p->password[0] ? p->password : "<空>"));
        font12_draw_line(GFX_TOP, 18, 70, 364, COL_TEXT_WARN, line);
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
        snprintf(line, sizeof(line), "DNS: %s%s%s   密码: %s",
                 p->auto_dns ? "自动" : d1_s,
                 p->auto_dns ? "" : " / ",
                 p->auto_dns ? "" : d2_s,
                 p->security == WIFI_SEC_OPEN ? "<无>" : (p->password[0] ? p->password : "<空>"));
    } else {
        snprintf(line, sizeof(line), "加密: %s   密码: %s",
                 wifi_security_short_name(p->security),
                 p->security == WIFI_SEC_OPEN ? "<无>" : (p->password[0] ? p->password : "<空>"));
    }
    font12_draw_line(GFX_TOP, 18, 105, 364, COL_TEXT_SUB, line);

    if (p->proxy_enable) {
        snprintf(line, sizeof(line), "代理: %s:%u  认证:%s  MTU:%u",
                 p->proxy_host[0] ? p->proxy_host : "<未填>",
                 (unsigned)p->proxy_port,
                 p->proxy_auth ? (p->proxy_user[0] ? p->proxy_user : "开") : "关",
                 (unsigned)p->mtu);
        font12_draw_line(GFX_TOP, 18, 123, 364, COL_TEXT_WARN, line);
    } else {
        snprintf(line, sizeof(line), "代理: 关闭    MTU: %u (标准 1400)", (unsigned)p->mtu);
        font12_draw_line(GFX_TOP, 18, 123, 364, COL_TEXT_MUTED, line);
    }

    font12_draw_line(GFX_TOP, 18, 143, 364, COL_TEXT_MUTED,
                     "按 [START] 或点击下屏 [保存配置] 保存 · 按 [B] 取消返回");

    fb_draw_card(GFX_TOP, 10, 170, 380, 62, COL_CARD_BG,
                 (err_msg && err_msg[0]) ? COL_RED_BD : COL_CARD_BD);
    if (err_msg && err_msg[0] != '\0') {
        font12_draw_line(GFX_TOP, 18, 177, 364, COL_TEXT_ERR, "保存前校验未通过:");
        font12_draw_text(GFX_TOP, 18, 195, 364, COL_TEXT_WARN, err_msg);
    } else {
        font12_draw_text(GFX_TOP, 18, 177, 364, COL_TEXT_SUB,
                         "全参数替代 3DS 系统网络设置: 支持中文 UTF-8 SSID、8 种加密、\n"
                         "静态 IP、自定义/预设 DNS、HTTP 代理与基础认证、自定义 MTU。\n"
                         "L/R 切页签，左/右调档位，A 打开键盘输入。");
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
                    } else {
                        snprintf(val, sizeof(val), "%s", p->password[0] ? p->password : "<点击输入密码>");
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
                case 5: lbl = "代理密码"; snprintf(val, sizeof(val), "%s", (!p->proxy_enable || !p->proxy_auth) ? "<无>" : (p->proxy_pass[0] ? p->proxy_pass : "<输入>")); dimmed = (!p->proxy_enable || !p->proxy_auth); break;
                case 6: lbl = "MTU 大小"; snprintf(val, sizeof(val), "< %u > (A自定义)", (unsigned)p->mtu); break;
            }
        }

        font12_draw_line(GFX_BOTTOM, 18, y + 4, 78,
                         is_cur ? RGB8(255, 255, 255) : COL_TEXT_SUB, lbl);
        font12_draw_line(GFX_BOTTOM, 100, y + 4, 202,
                         is_cur ? RGB8(255, 255, 255) : (dimmed ? COL_TEXT_MUTED : COL_TEXT_OK), val);
    }

    fb_draw_card(GFX_BOTTOM, 8, 188, 148, 28, COL_GREEN_BG, COL_GREEN_BD);
    font12_draw_centered(GFX_BOTTOM, 8, 188, 148, 28, RGB8(255, 255, 255), "保存配置 (START)");

    fb_draw_card(GFX_BOTTOM, 164, 188, 148, 28, COL_BTN_BG, COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 164, 188, 148, 28, COL_TEXT_MAIN, "取消返回 (B)");

    font12_draw_centered(GFX_BOTTOM, 4, 220, 312, 16, COL_TEXT_MUTED,
                         "L/R:切页签  A:输入  左/右:调项  START:保存  B:取消");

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
                           const char *custom_title,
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
                                is_edit, custom_title, cfg_svc, target_slot, err_msg);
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
                if (tp.px >= 8 && tp.px <= 156)        kDown |= KEY_START;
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
        } else if (kDown & KEY_START) {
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
                                          tmp, sizeof(tmp), WIFI_MAX_NAME_LEN, false)) {
                        snprintf(draft.name, sizeof(draft.name), "%s", tmp);
                    }
                } else if (cursor == 1) {
                    char tmp[128] = {0};
                    if (prompt_swkbd_utf8("输入 Wi-Fi SSID (UTF-8 最长 32 字节)",
                                          (const char *)draft.ssid,
                                          tmp, sizeof(tmp), 32, false)) {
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
                    if (prompt_swkbd_utf8("输入 Wi-Fi 密码 (明文, 8~64 字节)", draft.password,
                                          tmp, sizeof(tmp), WIFI_MAX_PASS_LEN, false)) {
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
                                          tmp, sizeof(tmp), WIFI_MAX_PROXY_HOST, false)) {
                        snprintf(draft.proxy_host, sizeof(draft.proxy_host), "%s", tmp);
                    }
                } else if (cursor == 2 && draft.proxy_enable) {
                    char cur[16], tmp[16] = {0};
                    snprintf(cur, sizeof(cur), "%u", (unsigned)draft.proxy_port);
                    if (prompt_swkbd_utf8("输入代理端口 (1~65535)", cur,
                                          tmp, sizeof(tmp), 5, true)) {
                        long v = strtol(tmp, NULL, 10);
                        if (v >= 1 && v <= 65535) draft.proxy_port = (uint16_t)v;
                        else snprintf(err_msg, sizeof(err_msg), "代理端口必须在 1~65535 之间");
                    }
                } else if (cursor == 3 && draft.proxy_enable) {
                    draft.proxy_auth = !draft.proxy_auth;
                } else if (cursor == 4 && draft.proxy_enable && draft.proxy_auth) {
                    char tmp[48] = {0};
                    if (prompt_swkbd_utf8("输入代理用户名 (最长 31 字符)", draft.proxy_user,
                                          tmp, sizeof(tmp), WIFI_MAX_PROXY_USER, false)) {
                        snprintf(draft.proxy_user, sizeof(draft.proxy_user), "%s", tmp);
                    }
                } else if (cursor == 5 && draft.proxy_enable && draft.proxy_auth) {
                    char tmp[48] = {0};
                    if (prompt_swkbd_utf8("输入代理密码 (明文, 最长 31 字符)", draft.proxy_pass,
                                          tmp, sizeof(tmp), WIFI_MAX_PROXY_PASS, false)) {
                        snprintf(draft.proxy_pass, sizeof(draft.proxy_pass), "%s", tmp);
                    }
                } else if (cursor == 6) {
                    char cur[16], tmp[16] = {0};
                    snprintf(cur, sizeof(cur), "%u", (unsigned)draft.mtu);
                    if (prompt_swkbd_utf8("输入 MTU 数值 (576~1500, 默认 1400)", cur,
                                          tmp, sizeof(tmp), 4, true)) {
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
