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
#define COL_TEAL_BG     RGB8(15, 118, 110)
#define COL_TEAL_BD     RGB8(94, 234, 212)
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
    font12_draw_line(GFX_TOP, 8, 6, 126, RGB8(255, 255, 255), "3DS Wi-Fi Manager");

    const char *svc = (st && st->cfg_svc) ? st->cfg_svc : "none";
    bool aci_ok = (st && st->aci_ready);
    bool svc_ok = (aci_ok || strcmp(svc, "none") != 0);
    const char *badge_txt = aci_ok ? "ac:i" : (svc_ok ? svc : "无权");
    draw_badge(GFX_TOP, 134, 4, 38, 16,
               aci_ok ? RGB8(22, 101, 52) : (svc_ok ? COL_AMBER_BG : COL_RED_BG),
               aci_ok ? COL_GREEN_BD : (svc_ok ? COL_AMBER_BD : COL_RED_BD),
               RGB8(255, 255, 255), badge_txt);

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
            font12_draw_line(GFX_TOP, x + 6, y + 50, w - 12, RGB8(100, 116, 139), "按 X 新建或换入");
        }
    }
}

/* ============================================================================
 * Main Screen Top Lower Card (y=112..234, h=122): Selected Row Detail + Log
 * ============================================================================ */
static void draw_main_top(const UiMainState *st) {
    int slot = st ? st->target_slot : WIFI_DEFAULT_SLOT_IDX;
    draw_top_header_and_slots(st, slot);

    fb_draw_card(GFX_TOP, 10, 112, 380, 122, COL_CARD_BG, COL_CARD_BD);

    int sel_row = st ? st->selected_row : 0;
    const WifiProfile *p = NULL;
    bool is_builtin_row = (sel_row >= 0 && sel_row < WIFI_SLOT_COUNT);
    bool slot_occupied  = false;

    if (is_builtin_row) {
        if (st && st->slots && st->slots[sel_row].occupied) {
            p = &st->slots[sel_row].profile;
            slot_occupied = true;
        }
    } else if (st && st->profiles) {
        int sd_idx = sel_row - WIFI_SLOT_COUNT;
        if (sd_idx >= 0 && sd_idx < (int)st->profiles->count) {
            p = &st->profiles->items[sd_idx];
        }
    }

    if (p) {
        bool is_utf8 = profiles_has_non_ascii(p->ssid, p->ssid_len);

        /* Row 1: Source badge ([槽位 N] or [备选 #N]) + SSID + flags */
        char src_lbl[20];
        if (is_builtin_row) {
            snprintf(src_lbl, sizeof(src_lbl), "槽位%d", sel_row + 1);
            draw_badge(GFX_TOP, 18, 116, 42, 16, COL_GREEN_BG, COL_GREEN_BD,
                       RGB8(255, 255, 255), src_lbl);
        } else {
            snprintf(src_lbl, sizeof(src_lbl), "备#%d", sel_row + 1);
            draw_badge(GFX_TOP, 18, 116, 42, 16, RGB8(45, 58, 84), COL_BLUE_BD,
                       RGB8(255, 255, 255), src_lbl);
        }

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

        font12_draw_line(GFX_TOP, 66, 118, rx - 72, COL_TEXT_MAIN, (const char *)p->ssid);

        /* Row 2: Plaintext Password + Security */
        char pline[112];
        if (p->security == WIFI_SEC_OPEN) {
            snprintf(pline, sizeof(pline), "加密: %s    密码: <开放无密码>",
                     wifi_security_to_string(p->security));
            font12_draw_line(GFX_TOP, 18, 137, 364, COL_TEXT_INFO, pline);
        } else {
            snprintf(pline, sizeof(pline), "加密: %s    密码: %s",
                     wifi_security_short_name(p->security),
                     p->password[0] ? p->password : "<空>");
            font12_draw_line(GFX_TOP, 18, 137, 364, COL_TEXT_WARN, pline);
        }

        /* Row 3: IP + DNS + Proxy + MTU */
        char d1[16], ip[16];
        profiles_format_ipv4(p->dns1, d1);
        profiles_format_ipv4(p->ip, ip);
        char nline[144];
        if (p->proxy_enable) {
            snprintf(nline, sizeof(nline), "IP:%s | DNS:%s | 代理:%s:%u | MTU:%u",
                     p->dhcp ? "DHCP" : ip,
                     p->auto_dns ? "自动" : d1,
                     p->proxy_host, (unsigned)p->proxy_port,
                     (unsigned)p->mtu);
        } else {
            snprintf(nline, sizeof(nline), "IP:%s | DNS:%s | 代理:关 | MTU:%u",
                     p->dhcp ? "DHCP" : ip,
                     p->auto_dns ? "自动" : d1,
                     (unsigned)p->mtu);
        }
        font12_draw_line(GFX_TOP, 18, 155, 364, COL_TEXT_SUB, nline);

        /* Row 4: Live Connect Progress Bar OR Action Preview Bar */
        if (st && st->busy_banner && st->busy_banner[0] != '\0') {
            fb_draw_card(GFX_TOP, 16, 174, 368, 26, RGB8(24, 36, 56), COL_BLUE_BD);
            font12_draw_line(GFX_TOP, 22, 180, 222, COL_TEXT_WARN, st->busy_banner);
            fb_draw_progress(GFX_TOP, 248, 181, 130, 12, st->busy_progress,
                             RGB8(56, 189, 248), RGB8(34, 40, 52), RGB8(70, 82, 105));
        } else if (is_builtin_row) {
            fb_draw_card(GFX_TOP, 16, 174, 368, 26, RGB8(15, 52, 42), COL_GREEN_BD);
            char prev[128];
            snprintf(prev, sizeof(prev), "按 A: 直接连接 槽位 %d  ·  X: 编辑  ·  L/R: 上下调序",
                     sel_row + 1);
            font12_draw_line(GFX_TOP, 24, 181, 352, COL_TEXT_OK, prev);
        } else {
            bool target_occ   = (st->slots && st->slots[slot].occupied);
            bool need_confirm = (slot != WIFI_DEFAULT_SLOT_IDX && target_occ);
            fb_draw_card(GFX_TOP, 16, 174, 368, 26,
                         need_confirm ? RGB8(66, 38, 14) : RGB8(15, 52, 42),
                         need_confirm ? COL_AMBER_BD : COL_GREEN_BD);
            char prev[128];
            if (need_confirm) {
                snprintf(prev, sizeof(prev), "按 A: 换入槽位 %d (弹窗确认，原槽自动归档至末尾)",
                         slot + 1);
                font12_draw_line(GFX_TOP, 24, 181, 352, COL_TEXT_WARN, prev);
            } else if (target_occ) {
                snprintf(prev, sizeof(prev), "按 A: 换入槽位 %d 并连接 (原槽自动归档至末尾)",
                         slot + 1);
                font12_draw_line(GFX_TOP, 24, 181, 352, COL_TEXT_OK, prev);
            } else {
                snprintf(prev, sizeof(prev), "按 A: 写入空槽位 %d 并立即连接", slot + 1);
                font12_draw_line(GFX_TOP, 24, 181, 352, COL_TEXT_OK, prev);
            }
        }
    } else if (is_builtin_row && !slot_occupied) {
        char src_lbl[20];
        snprintf(src_lbl, sizeof(src_lbl), "槽位%d", sel_row + 1);
        draw_badge(GFX_TOP, 18, 116, 42, 16, RGB8(45, 55, 75), COL_BTN_BD,
                   COL_TEXT_MUTED, src_lbl);
        font12_draw_line(GFX_TOP, 66, 118, 310, COL_TEXT_MUTED, "<当前内置槽位为空>");

        if (st && st->busy_banner && st->busy_banner[0] != '\0') {
            fb_draw_card(GFX_TOP, 16, 174, 368, 26, RGB8(24, 36, 56), COL_BLUE_BD);
            font12_draw_line(GFX_TOP, 22, 180, 222, COL_TEXT_WARN, st->busy_banner);
            fb_draw_progress(GFX_TOP, 248, 181, 130, 12, st->busy_progress,
                             RGB8(56, 189, 248), RGB8(34, 40, 52), RGB8(70, 82, 105));
        } else {
            font12_draw_text(GFX_TOP, 18, 140, 364, COL_TEXT_SUB,
                             "按 [X] 可直接在此槽位新建 Wi-Fi，\n"
                             "或选中下方 [备选] Wi-Fi 按 [A] 换入，或点 [备份/恢复] 还原。");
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
                         "左/右切目标槽位 · L/R调整顺序 · A连接/换槽 · Y直连目标槽");
    }
}

/* ============================================================================
 * Main Screen Bottom (320 x 240):
 *   Unified Priority List (Rows 1..3 = NAND Slots, Rows 4+ = SD Backup List)
 *   + 3 Dedicated Touch Buttons + 1-Line Key Legend
 * ============================================================================ */
static void draw_main_bottom(const UiMainState *st) {
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);

    /* 1. Unified Priority List Card (x=8, y=8, w=304, h=172 -> 7 rows) */
    fb_draw_card(GFX_BOTTOM, 8, 8, 304, 172, COL_CARD_BG, COL_CARD_BD);

    const WifiProfileList *sd_list = st ? st->profiles : NULL;
    int sd_count   = sd_list ? (int)sd_list->count : 0;
    int total_rows = WIFI_SLOT_COUNT + sd_count;
    int sel        = st ? st->selected_row : 0;
    int tgt_slot   = st ? st->target_slot : WIFI_DEFAULT_SLOT_IDX;
    if (sel < 0) sel = 0;
    if (sel >= total_rows) sel = total_rows - 1;

    int start = calc_scroll_start(sel, total_rows, MAIN_LIST_ROWS);
    bool has_scroll = (total_rows > MAIN_LIST_ROWS);
    int row_w = has_scroll ? 290 : 296;

    for (int row = 0; row < MAIN_LIST_ROWS; row++) {
        int idx = start + row;
        if (idx >= total_rows) break;
        int y = 13 + row * 23;
        bool is_sel = (idx == sel);

        if (is_sel) {
            fb_fill_rect(GFX_BOTTOM, 12, y, row_w, 22, COL_BLUE_BG);
            fb_fill_rect(GFX_BOTTOM, 12, y, 3, 22, COL_BLUE_BD);
        } else if (row & 1) {
            fb_fill_rect(GFX_BOTTOM, 12, y, row_w, 22, COL_CARD_ALT);
        }

        /* Subtle separator line between NAND Slots (0..2) and SD Overflow (3+) */
        if (idx == WIFI_SLOT_COUNT && row > 0) {
            fb_fill_rect(GFX_BOTTOM, 12, y - 1, row_w, 1, COL_BLUE_BD);
        }

        const WifiProfile *p = NULL;
        bool is_slot = (idx < WIFI_SLOT_COUNT);
        char tag[24];

        if (is_slot) {
            bool occ = (st && st->slots && st->slots[idx].occupied);
            bool is_tgt = (idx == tgt_slot);
            if (occ) p = &st->slots[idx].profile;
            snprintf(tag, sizeof(tag), "槽%d", idx + 1);
            draw_badge(GFX_BOTTOM, 17, y + 3, 30, 16,
                       is_tgt ? COL_GREEN_BG : (occ ? RGB8(30, 64, 120) : RGB8(36, 44, 62)),
                       is_tgt ? COL_GREEN_BD : (occ ? COL_BLUE_BD : COL_BTN_BD),
                       occ ? RGB8(255, 255, 255) : COL_TEXT_MUTED, tag);
        } else {
            p = &sd_list->items[idx - WIFI_SLOT_COUNT];
            snprintf(tag, sizeof(tag), "备%d", idx + 1);
            draw_badge(GFX_BOTTOM, 17, y + 3, 30, 16,
                       RGB8(42, 48, 66), RGB8(82, 96, 124),
                       COL_TEXT_SUB, tag);
        }

        int right_edge = 12 + row_w - 4;
        if (p) {
            int sec_w = 52;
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

            font12_draw_line(GFX_BOTTOM, 52, y + 5, tx_limit - 52,
                             is_sel ? RGB8(255, 255, 255) : COL_TEXT_MAIN,
                             (const char *)p->ssid);
        } else {
            font12_draw_line(GFX_BOTTOM, 52, y + 5, right_edge - 52,
                             is_sel ? COL_TEXT_SUB : COL_TEXT_MUTED, "<空槽位>");
        }
    }

    if (has_scroll) {
        int track_x = 305, track_y = 13, track_h = 160;
        fb_fill_rect(GFX_BOTTOM, track_x, track_y, 3, track_h, RGB8(36, 44, 62));
        int thumb_h = (track_h * MAIN_LIST_ROWS) / total_rows;
        if (thumb_h < 16) thumb_h = 16;
        int thumb_y = track_y + ((track_h - thumb_h) * start) / (total_rows - MAIN_LIST_ROWS);
        fb_fill_rect(GFX_BOTTOM, track_x, thumb_y, 3, thumb_h, COL_BLUE_BD);
    }

    /* 2. Three Dedicated Touch Buttons (y=186..214, zero physical-key duplication) */
    fb_draw_card(GFX_BOTTOM, 8, 186, 98, 28, COL_BLUE_BG, COL_BLUE_BD);
    font12_draw_centered(GFX_BOTTOM, 8, 186, 98, 28, RGB8(255, 255, 255), "+ 新建 Wi-Fi");

    fb_draw_card(GFX_BOTTOM, 111, 186, 98, 28, COL_TEAL_BG, COL_TEAL_BD);
    font12_draw_centered(GFX_BOTTOM, 111, 186, 98, 28, RGB8(255, 255, 255), "修改 DNS");

    fb_draw_card(GFX_BOTTOM, 214, 186, 98, 28, COL_PURPLE_BG, COL_PURPLE_BD);
    font12_draw_centered(GFX_BOTTOM, 214, 186, 98, 28, RGB8(255, 255, 255), "备份 / 恢复");

    /* 3. Single Clean Physical Key Legend */
    font12_draw_centered(GFX_BOTTOM, 2, 220, 316, 16, COL_TEXT_MUTED,
                         "A:连接/换槽 X:编辑 Y:连目标槽 L/R:排序 SEL:删除");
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

UiTouchAction ui_hit_test_main(int tx, int ty, int total_rows, int selected_row, int *out_row_idx) {
    if (out_row_idx) *out_row_idx = -1;

    /* Unified list rows (y=13 .. 13 + 7*23) */
    if (total_rows > 0 && tx >= 12 && tx <= 304 && ty >= 13 && ty < 13 + MAIN_LIST_ROWS * 23) {
        int start = calc_scroll_start(selected_row, total_rows, MAIN_LIST_ROWS);
        int idx = start + (ty - 13) / 23;
        if (idx >= 0 && idx < total_rows) {
            if (out_row_idx) *out_row_idx = idx;
            return UI_ACT_ROW;
        }
    }

    /* Three dedicated touch buttons (y=186..214) */
    if (ty >= 186 && ty <= 214) {
        if (tx >= 8   && tx <= 106) return UI_ACT_NEW;
        if (tx >= 111 && tx <= 209) return UI_ACT_DNS;
        if (tx >= 214 && tx <= 312) return UI_ACT_BACKUP;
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
 * Dedicated Quick DNS Switcher Screen (opened from [修改 DNS] button)
 * ============================================================================ */
#define DNS_SCREEN_VISIBLE 6

static void draw_dns_screens(const UiMainState *st,
                             int dns_scope,
                             int dns_cursor,
                             const DnsPresetList *dns_presets) {
    draw_top_header_and_slots(st, dns_scope);

    fb_draw_card(GFX_TOP, 10, 112, 380, 122, COL_CARD_BG, COL_CARD_BD);
    font12_draw_line(GFX_TOP, 18, 120, 364, COL_TEXT_INFO,
                     "修改 DNS (就地修改 NAND 与系统缓存，保留 SSID / 密码 / IP / 代理)");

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

    if (s_log_count > 0) {
        const UiLogEntry *last = &s_logs[s_log_count - 1];
        u32 lc = log_level_color(last->level);
        fb_fill_rect(GFX_TOP, 18, 215, 5, 5, lc);
        font12_draw_line(GFX_TOP, 28, 211, 354, lc, last->text);
    }

    /* Bottom screen */
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);

    fb_draw_card(GFX_BOTTOM, 8, 8, 304, 24, RGB8(24, 52, 62), COL_TEAL_BD);
    char scope_lbl[64];
    if (dns_scope == 3) {
        snprintf(scope_lbl, sizeof(scope_lbl), "目标: < 全部已配置槽位 (1+2+3) >");
    } else {
        snprintf(scope_lbl, sizeof(scope_lbl), "目标: < 仅 槽位 %d >  (左/右或点击切换)", dns_scope + 1);
    }
    font12_draw_centered(GFX_BOTTOM, 8, 8, 304, 24, RGB8(255, 255, 255), scope_lbl);

    fb_draw_card(GFX_BOTTOM, 8, 36, 304, 142, COL_CARD_BG, COL_CARD_BD);
    int total = dns_presets ? (int)dns_presets->count : 0;
    int start = calc_scroll_start(dns_cursor, total, DNS_SCREEN_VISIBLE);
    for (int r = 0; r < DNS_SCREEN_VISIBLE; r++) {
        int idx = start + r;
        if (idx >= total) break;
        int y = 41 + r * 22;
        bool sel = (idx == dns_cursor);
        const DnsPreset *dp = &dns_presets->items[idx];

        if (sel) {
            fb_fill_rect(GFX_BOTTOM, 12, y, 296, 20, COL_BLUE_BG);
            fb_fill_rect(GFX_BOTTOM, 12, y, 3, 20, COL_BLUE_BD);
        } else if (r & 1) {
            fb_fill_rect(GFX_BOTTOM, 12, y, 296, 20, COL_CARD_ALT);
        }

        font12_draw_line(GFX_BOTTOM, 18, y + 4, 158,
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
    font12_draw_centered(GFX_BOTTOM, 164, 184, 148, 28, COL_TEXT_MAIN, "返回主界面 (B)");

    font12_draw_centered(GFX_BOTTOM, 4, 220, 312, 16, COL_TEXT_MUTED,
                         "A:应用DNS  左/右:切范围  SEL:删除  B:返回");

    gfxFlushBuffers();
    gfxSwapBuffers();
}

void ui_run_dns_screen(UiMainState *st,
                       DnsPresetList *dns_presets,
                       int initial_slot,
                       UiDnsDispatchFn dispatch,
                       void *user_ctx) {
    int dns_scope  = (initial_slot >= 0 && initial_slot < WIFI_SLOT_COUNT) ? initial_slot : WIFI_DEFAULT_SLOT_IDX;
    int dns_cursor = 0;
    int dirty      = 2;

    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);

    while (aptMainLoop()) {
        if (dns_presets && dns_cursor >= (int)dns_presets->count && dns_presets->count > 0) {
            dns_cursor = (int)dns_presets->count - 1;
        }

        if (dirty > 0) {
            dirty--;
            draw_dns_screens(st, dns_scope, dns_cursor, dns_presets);
        }

        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.py >= 8 && tp.py <= 32) {
                kDown |= KEY_RIGHT;
            } else if (tp.py >= 41 && tp.py < 41 + DNS_SCREEN_VISIBLE * 22 &&
                       dns_presets && dns_presets->count > 0) {
                int start = calc_scroll_start(dns_cursor, (int)dns_presets->count, DNS_SCREEN_VISIBLE);
                int tapped = start + (tp.py - 41) / 22;
                if (tapped >= 0 && tapped < (int)dns_presets->count) {
                    if (tapped == dns_cursor) kDown |= KEY_A;
                    else { dns_cursor = tapped; dirty = 2; }
                }
            } else if (tp.py >= 184 && tp.py <= 212) {
                if (tp.px >= 8 && tp.px <= 156)        kDown |= KEY_X;
                else if (tp.px >= 164 && tp.px <= 312) kDown |= KEY_B;
            }
        }

        if (kDown & KEY_B) break;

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
                dispatch(UI_DNS_APPLY, dns_scope, dns_cursor, user_ctx);
                dirty = 2;
            } else if (kDown & KEY_X) {
                dispatch(UI_DNS_ADD, dns_scope, dns_cursor, user_ctx);
                if (dns_presets && dns_presets->count > 0) dns_cursor = (int)dns_presets->count - 1;
                dirty = 2;
            } else if ((kDown & KEY_SELECT) && dns_presets && dns_presets->count > 0) {
                dispatch(UI_DNS_DEL, dns_scope, dns_cursor, user_ctx);
                dirty = 2;
            }
        }

        gspWaitForVBlank();
    }
}

/* ============================================================================
 * Dedicated Backup / Restore Modal (opened from [备份 / 恢复] button)
 * ============================================================================ */
static void draw_backup_modal(const UiMainState *st, int slot_idx, int cursor) {
    draw_top_header_and_slots(st, slot_idx);

    fb_draw_card(GFX_TOP, 10, 112, 380, 122, COL_CARD_BG, COL_CARD_BD);
    char h[80];
    snprintf(h, sizeof(h), "槽位 %d 原始数据备份与恢复 (Block 0x%08lX)",
             slot_idx + 1, (unsigned long)wifi_slot_blk_id(slot_idx));
    font12_draw_line(GFX_TOP, 18, 120, 364, COL_TEXT_INFO, h);

    const WifiSlotSummary *s = (st && st->slots) ? &st->slots[slot_idx] : NULL;
    char l1[96], l2[96];
    if (s && s->occupied) {
        snprintf(l1, sizeof(l1), "当前 NAND 内容: %s (%s)",
                 (const char *)s->profile.ssid, wifi_security_short_name(s->profile.security));
    } else {
        snprintf(l1, sizeof(l1), "当前 NAND 内容: <空槽位>");
    }
    font12_draw_line(GFX_TOP, 18, 142, 364, COL_TEXT_MAIN, l1);

    snprintf(l2, sizeof(l2), "SD 备份文件: slot%d_backup.bin (%s)",
             slot_idx + 1, (s && s->backup_exists) ? "已就绪 · 3072B" : "尚未备份");
    font12_draw_line(GFX_TOP, 18, 162, 364,
                     (s && s->backup_exists) ? COL_TEXT_OK : COL_TEXT_WARN, l2);

    font12_draw_line(GFX_TOP, 18, 184, 364, COL_TEXT_MUTED,
                     "恢复备份会完整还原原始 3072 字节并立即同步系统缓存。");

    if (s_log_count > 0) {
        const UiLogEntry *last = &s_logs[s_log_count - 1];
        u32 lc = log_level_color(last->level);
        fb_fill_rect(GFX_TOP, 18, 215, 5, 5, lc);
        font12_draw_line(GFX_TOP, 28, 211, 354, lc, last->text);
    }

    /* Bottom screen modal */
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);
    fb_draw_card(GFX_BOTTOM, 12, 12, 296, 206, COL_CARD_BG, COL_PURPLE_BD);
    fb_fill_rect(GFX_BOTTOM, 13, 13, 294, 24, COL_PURPLE_BG);
    font12_draw_centered(GFX_BOTTOM, 13, 13, 294, 24, RGB8(255, 255, 255), "槽位备份 / 恢复");

    fb_draw_card(GFX_BOTTOM, 24, 46, 272, 24, RGB8(38, 28, 62), COL_PURPLE_BD);
    char slbl[64];
    snprintf(slbl, sizeof(slbl), "< 当前槽位: 槽位 %d >  (左/右或点击切换)", slot_idx + 1);
    font12_draw_centered(GFX_BOTTOM, 24, 46, 272, 24, RGB8(255, 255, 255), slbl);

    bool has_bkp = (s && s->backup_exists);

    char b1[48], b2[48];
    snprintf(b1, sizeof(b1), "备份槽位 %d 到 SD 卡", slot_idx + 1);
    snprintf(b2, sizeof(b2), has_bkp ? "从 SD 备份恢复槽位 %d" : "恢复槽位 %d (无备份文件)", slot_idx + 1);

    fb_draw_card(GFX_BOTTOM, 24, 84, 272, 34,
                 cursor == 0 ? COL_BLUE_BG : COL_BTN_BG,
                 cursor == 0 ? COL_BLUE_BD : COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 24, 84, 272, 34, RGB8(255, 255, 255), b1);

    fb_draw_card(GFX_BOTTOM, 24, 126, 272, 34,
                 cursor == 1 ? (has_bkp ? COL_AMBER_BG : COL_BTN_BG) : COL_BTN_BG,
                 cursor == 1 ? (has_bkp ? COL_AMBER_BD : COL_BTN_BD) : COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 24, 126, 272, 34,
                         has_bkp ? RGB8(255, 255, 255) : COL_TEXT_MUTED, b2);

    fb_draw_card(GFX_BOTTOM, 24, 170, 272, 34,
                 cursor == 2 ? COL_BLUE_BG : COL_BTN_BG,
                 cursor == 2 ? COL_BLUE_BD : COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 24, 170, 272, 34, COL_TEXT_MAIN, "返回主界面 (B)");

    font12_draw_centered(GFX_BOTTOM, 4, 222, 312, 16, COL_TEXT_MUTED,
                         "左/右:切槽位  上/下:选择  A:执行  B:返回");

    gfxFlushBuffers();
    gfxSwapBuffers();
}

void ui_run_backup_modal(UiMainState *st,
                         int *in_out_target_slot,
                         UiBackupDispatchFn dispatch,
                         void *user_ctx) {
    int slot = (in_out_target_slot && *in_out_target_slot >= 0 && *in_out_target_slot < WIFI_SLOT_COUNT)
                   ? *in_out_target_slot
                   : WIFI_DEFAULT_SLOT_IDX;
    int cursor = 0;
    int dirty  = 2;

    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);

    while (aptMainLoop()) {
        if (st) st->target_slot = slot;
        if (dirty > 0) {
            dirty--;
            draw_backup_modal(st, slot, cursor);
        }

        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.px >= 24 && tp.px <= 296) {
                if (tp.py >= 46 && tp.py <= 70)        kDown |= KEY_RIGHT;
                else if (tp.py >= 84 && tp.py <= 118)  { cursor = 0; kDown |= KEY_A; }
                else if (tp.py >= 126 && tp.py <= 160) { cursor = 1; kDown |= KEY_A; }
                else if (tp.py >= 170 && tp.py <= 204) { kDown |= KEY_B; }
            }
        }

        if (kDown & KEY_B) break;

        if (kDown & KEY_LEFT) {
            slot = (slot + WIFI_SLOT_COUNT - 1) % WIFI_SLOT_COUNT;
            if (in_out_target_slot) *in_out_target_slot = slot;
            dirty = 2;
        } else if (kDown & KEY_RIGHT) {
            slot = (slot + 1) % WIFI_SLOT_COUNT;
            if (in_out_target_slot) *in_out_target_slot = slot;
            dirty = 2;
        } else if (kDown & KEY_UP) {
            cursor = (cursor + 2) % 3;
            dirty = 2;
        } else if (kDown & KEY_DOWN) {
            cursor = (cursor + 1) % 3;
            dirty = 2;
        } else if (kDown & KEY_A) {
            if (cursor == 2) break;
            if (dispatch) {
                dispatch((cursor == 0) ? UI_BKP_BACKUP : UI_BKP_RESTORE, slot, user_ctx);
            }
            dirty = 2;
        }

        gspWaitForVBlank();
    }
}

/* ============================================================================
 * 3-Tab Detailed Profile Editor (Basic / IP&DNS / Proxy&MTU)
 * No remark field (SSID is the sole name); password always shown in plaintext.
 * ============================================================================ */
#define ED_TAB_BASIC 0
#define ED_TAB_NET   1
#define ED_TAB_PROXY 2

#define ED_BASIC_CNT 3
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
                                : (is_edit ? "编辑 Wi-Fi 配置" : "新建 Wi-Fi 配置");
    font12_draw_line(GFX_TOP, 10, 6, 286, RGB8(255, 255, 255), hdr_title);
    fb_draw_topbar_status(s_mcu_ready);

    fb_draw_card(GFX_TOP, 10, 30, 380, 134, COL_CARD_BG, COL_CARD_BD);

    char line[144];
    snprintf(line, sizeof(line), "SSID: %s  (%u/32B)",
             p->ssid_len > 0 ? (const char *)p->ssid : "<必填 UTF-8>", (unsigned)p->ssid_len);
    font12_draw_line(GFX_TOP, 18, 37, 254, p->ssid_len > 0 ? COL_TEXT_MAIN : COL_TEXT_WARN, line);

    char meta[48];
    snprintf(meta, sizeof(meta), "服务:%s  目标:槽%d", cfg_svc ? cfg_svc : "-", target_slot + 1);
    font12_draw_line(GFX_TOP, 274, 37, 110, COL_TEXT_MUTED, meta);

    snprintf(line, sizeof(line), "加密: %s    密码: %s",
             wifi_security_short_name(p->security),
             p->security == WIFI_SEC_OPEN ? "<开放无密码>" : (p->password[0] ? p->password : "<空>"));
    font12_draw_line(GFX_TOP, 18, 56, 364, COL_TEXT_WARN, line);

    if (p->ssid_len > 0 && profiles_has_non_ascii(p->ssid, p->ssid_len)) {
        char hex[96];
        format_hex_preview(p->ssid, p->ssid_len, hex, sizeof(hex));
        snprintf(line, sizeof(line), "UTF-8 原始字节: %s", hex);
        font12_draw_line(GFX_TOP, 18, 74, 364, RGB8(103, 232, 249), line);
    } else {
        font12_draw_line(GFX_TOP, 18, 74, 364, COL_TEXT_MUTED,
                         "编码: 纯 ASCII (支持中文 UTF-8 SSID，最长 32 字节)");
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
    font12_draw_line(GFX_TOP, 18, 92, 364, COL_TEXT_INFO, line);

    if (!p->dhcp) {
        snprintf(line, sizeof(line), "DNS: %s%s%s",
                 p->auto_dns ? "自动" : d1_s,
                 p->auto_dns ? "" : " / ",
                 p->auto_dns ? "" : d2_s);
        font12_draw_line(GFX_TOP, 18, 109, 364, COL_TEXT_SUB, line);
    }

    if (p->proxy_enable) {
        snprintf(line, sizeof(line), "代理: %s:%u  认证:%s  MTU:%u",
                 p->proxy_host[0] ? p->proxy_host : "<未填>",
                 (unsigned)p->proxy_port,
                 p->proxy_auth ? (p->proxy_user[0] ? p->proxy_user : "开") : "关",
                 (unsigned)p->mtu);
        font12_draw_line(GFX_TOP, 18, p->dhcp ? 111 : 126, 364, COL_TEXT_WARN, line);
    } else {
        snprintf(line, sizeof(line), "代理: 关闭    MTU: %u (标准 1400)", (unsigned)p->mtu);
        font12_draw_line(GFX_TOP, 18, p->dhcp ? 111 : 126, 364, COL_TEXT_MUTED, line);
    }

    font12_draw_line(GFX_TOP, 18, 144, 364, COL_TEXT_OK,
                     "按 [START] 或点击 [保存配置] 保存 · 按 [B] 取消返回");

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
                    lbl = "Wi-Fi SSID";
                    snprintf(val, sizeof(val), "%s", p->ssid_len ? (const char *)p->ssid : "<必填 UTF-8>");
                    break;
                case 1:
                    lbl = "加密方式";
                    snprintf(val, sizeof(val), "< %s >", wifi_security_short_name(p->security));
                    break;
                case 2:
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
    int cursor    = 0;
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
            if (tab == ED_TAB_BASIC && cursor == 1) {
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
            if (profiles_validate(&draft, err_msg, sizeof(err_msg))) {
                *profile = draft;
                return true;
            }
            dirty = 2;
        } else if (kDown & KEY_A) {
            err_msg[0] = '\0';
            if (tab == ED_TAB_BASIC) {
                if (cursor == 0) {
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
                        }
                    }
                } else if (cursor == 1) {
                    draft.security = wifi_security_next_ui(draft.security);
                } else if (cursor == 2 && draft.security != WIFI_SEC_OPEN) {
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
