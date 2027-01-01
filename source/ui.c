#include "ui.h"
#include "app_i18n.h"
#include "font12.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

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
#define LOG_CAP         16
#define LOG_MAIN_LINES  6
#define LOG_FILE_MAX    (128 * 1024)

typedef struct {
    UiLogLevel level;
    char       text[256];
} UiLogEntry;

static UiLogEntry s_logs[LOG_CAP];
static int        s_log_count     = 0;
static bool       s_mcu_ready     = false;
static bool       s_log_file_ok   = false;

static const char *log_level_tag(UiLogLevel lvl) {
    switch (lvl) {
        case UI_LOG_OK:   return "OK";
        case UI_LOG_WARN: return "WARN";
        case UI_LOG_ERR:  return "ERR";
        default:          return "INFO";
    }
}

static void log_append_file(UiLogLevel lvl, const char *msg) {
    if (!s_log_file_ok || !msg) return;
    FILE *fp = fopen(WIFI_DEBUG_LOG_PATH, "a");
    if (!fp) return;
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    fprintf(fp, "[%02d:%02d:%02d][%s] %s\n",
            tm ? tm->tm_hour : 0,
            tm ? tm->tm_min  : 0,
            tm ? tm->tm_sec  : 0,
            log_level_tag(lvl),
            msg);
    fclose(fp);
}

void ui_init(bool mcu_ready) {
    s_mcu_ready   = mcu_ready;
    s_log_count   = 0;
    s_log_file_ok = false;
    memset(s_logs, 0, sizeof(s_logs));
}

void ui_log_init_file(void) {
    profiles_ensure_dir(WIFI_MANAGER_DIR);

    struct stat st;
    const char *mode = "a";
    if (stat(WIFI_DEBUG_LOG_PATH, &st) == 0 && st.st_size > LOG_FILE_MAX) {
        mode = "w"; /* Rotate when exceeding 128 KB */
    }

    FILE *fp = fopen(WIFI_DEBUG_LOG_PATH, mode);
    if (!fp) {
        s_log_file_ok = false;
        return;
    }

    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    fprintf(fp, "\n=== 3DS Wi-Fi Manager v3.3.0-beta.1 session %04d-%02d-%02d %02d:%02d:%02d ===\n",
            tm ? (tm->tm_year + 1900) : 0,
            tm ? (tm->tm_mon + 1)     : 0,
            tm ? tm->tm_mday          : 0,
            tm ? tm->tm_hour          : 0,
            tm ? tm->tm_min           : 0,
            tm ? tm->tm_sec           : 0);
    fclose(fp);
    s_log_file_ok = true;
}

void ui_log_file(UiLogLevel level, const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    log_append_file(level, buf);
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

    char full[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(full, sizeof(full), fmt, ap);
    va_end(ap);

    snprintf(slot->text, sizeof(slot->text), "%s", full);
    log_append_file(level, full);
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
 * Shared Top Header Bar (y=0..24) with integrated online IP status
 * ============================================================================ */
static void draw_top_header_bar(const UiMainState *st) {
    fb_fill_rect(GFX_TOP, 0, 0, 400, 240, COL_TOP_BG);
    fb_fill_rect(GFX_TOP, 0, 0, 400, 24, COL_HEADER_BG);
    font12_draw_line(GFX_TOP, 8, 6, 126, RGB8(255, 255, 255), "3DS Wi-Fi Manager");

    const char *svc = (st && st->cfg_svc) ? st->cfg_svc : "none";
    bool aci_ok = (st && st->aci_ready);
    bool svc_ok = (aci_ok || strcmp(svc, "none") != 0);
    const char *badge_txt = aci_ok ? "ac:i" : (svc_ok ? svc : TR(STR_BADGE_NO_PERM));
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
        font12_draw_line(GFX_TOP, 196, 6, 114, COL_TEXT_WARN, TR(STR_STATUS_OFFLINE));
    }

    fb_draw_topbar_status(s_mcu_ready);
}

/* ============================================================================
 * Top Header + 3 Spacious Slot Cards (used by DNS screen to visualize scope)
 * highlight_slot: -1 none, 0..2 single slot, 3 = all slots
 * ============================================================================ */
static void draw_top_header_and_slots(const UiMainState *st, int highlight_slot) {
    draw_top_header_bar(st);

    /* 3 Spacious Horizontal NAND Slot Cards (y=30, h=76, x=10 / 139 / 268, w=122) */
    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        int x = 10 + i * 129;
        int y = 30;
        int w = 122;
        int h = 76;
        bool is_target = (highlight_slot == i || highlight_slot == 3);
        bool changed   = (st && st->card_changed[i]);
        const WifiProfile *sp = st ? st->cards[i] : NULL;

        u32 bd = changed ? COL_AMBER_BD : (is_target ? COL_BLUE_BD : COL_CARD_BD);
        fb_draw_card(GFX_TOP, x, y, w, h,
                     is_target ? RGB8(26, 37, 58) : COL_CARD_BG, bd);

        fb_fill_rect(GFX_TOP, x + 1, y + 1, w - 2, 19,
                     changed ? COL_AMBER_BG : (is_target ? COL_BLUE_BG : RGB8(30, 38, 54)));

        char hdr[32];
        if (changed) {
            snprintf(hdr, sizeof(hdr), TR(STR_SLOT_CARD_CHANGED), i + 1);
        } else if (highlight_slot == 3) {
            snprintf(hdr, sizeof(hdr), TR(STR_SLOT_CARD_ALL), i + 1);
        } else {
            snprintf(hdr, sizeof(hdr), TR(STR_SLOT_CARD_TITLE), i + 1);
        }
        font12_draw_line(GFX_TOP, x + 5, y + 4, w - 10, RGB8(255, 255, 255), hdr);

        if (sp) {
            font12_draw_line(GFX_TOP, x + 6, y + 25, w - 12, COL_TEXT_MAIN, (const char *)sp->ssid);

            char meta[48];
            snprintf(meta, sizeof(meta), "%s · %s",
                     wifi_security_short_name(sp->security),
                     sp->dhcp ? "DHCP" : TR(STR_VAL_STATIC));
            font12_draw_line(GFX_TOP, x + 6, y + 42, w - 12, COL_TEXT_SUB, meta);

            char sub[80];
            if (!sp->auto_dns) {
                char d1[16];
                profiles_format_ipv4(sp->dns1, d1);
                snprintf(sub, sizeof(sub), TR(STR_SLOT_CARD_DNS_LINE),
                         d1, sp->proxy_enable ? TR(STR_SLOT_CARD_PROXY_MARK) : "");
                font12_draw_line(GFX_TOP, x + 6, y + 58, w - 12, RGB8(103, 232, 249), sub);
            } else if (sp->proxy_enable) {
                snprintf(sub, sizeof(sub), TR(STR_SLOT_CARD_PROXY_LINE),
                         sp->proxy_host, (unsigned)sp->proxy_port);
                font12_draw_line(GFX_TOP, x + 6, y + 58, w - 12, COL_TEXT_WARN, sub);
            } else {
                snprintf(sub, sizeof(sub), TR(STR_SLOT_CARD_AUTO_MTU), (unsigned)sp->mtu);
                font12_draw_line(GFX_TOP, x + 6, y + 58, w - 12, COL_TEXT_MUTED, sub);
            }
        } else {
            font12_draw_line(GFX_TOP, x + 6, y + 31, w - 12, COL_TEXT_MUTED, TR(STR_SLOT_CARD_EMPTY));
            font12_draw_line(GFX_TOP, x + 6, y + 50, w - 12, RGB8(100, 116, 139), TR(STR_SLOT_CARD_EMPTY_HINT));
        }
    }
}

/* Latest activity log line shared by secondary screens (DNS screen y=211) */
static void draw_top_log_line(void) {
    if (s_log_count > 0) {
        const UiLogEntry *last = &s_logs[s_log_count - 1];
        u32 lc = log_level_color(last->level);
        fb_fill_rect(GFX_TOP, 18, 215, 5, 5, lc);
        font12_draw_line(GFX_TOP, 28, 211, 354, lc, last->text);
    }
}

/* Multi-line scrollable log card (newest line at bottom) */
static void draw_top_log_card(int x, int y, int w, int h, int max_lines) {
    fb_draw_card(GFX_TOP, x, y, w, h, COL_CARD_BG, COL_CARD_BD);
    fb_fill_rect(GFX_TOP, x + 1, y + 1, w - 2, 16, RGB8(30, 38, 54));
    font12_draw_line(GFX_TOP, x + 8, y + 3, 140, COL_TEXT_INFO, TR(STR_LOG_CARD_TITLE));

    const char *file_tag = s_log_file_ok ? TR(STR_LOG_TAG_FILE_OK) : TR(STR_LOG_TAG_SCREEN_ONLY);
    int fw = font12_measure_text(file_tag);
    font12_draw_line(GFX_TOP, x + w - fw - 8, y + 3, fw + 4,
                     s_log_file_ok ? COL_TEXT_MUTED : COL_TEXT_WARN, file_tag);

    int show = (s_log_count < max_lines) ? s_log_count : max_lines;
    int start = s_log_count - show;
    int row_y0 = y + 20;
    for (int i = 0; i < show; i++) {
        const UiLogEntry *le = &s_logs[start + i];
        u32 lc = log_level_color(le->level);
        int ry = row_y0 + i * 14;
        fb_fill_rect(GFX_TOP, x + 8, ry + 4, 4, 4, lc);
        font12_draw_line(GFX_TOP, x + 16, ry, w - 24, lc, le->text);
    }
    if (show == 0) {
        font12_draw_line(GFX_TOP, x + 10, row_y0 + 4, w - 20, COL_TEXT_MUTED, TR(STR_LOG_EMPTY));
    }
}

/* ============================================================================
 * Main Screen Top (400 x 240):
 *   Header Bar (y=0..24) + Selected Wi-Fi Detail Card (y=30..124) + 6-Line Log Card (y=130..234)
 * ============================================================================ */
static const UiEntry *selected_entry(const UiMainState *st) {
    if (!st || !st->entries || st->selected < 0 || st->selected >= st->count) return NULL;
    return &st->entries[st->selected];
}

static void draw_main_top(const UiMainState *st) {
    draw_top_header_bar(st);

    /* Upper Detail Card (x=10, y=30, w=380, h=94) */
    fb_draw_card(GFX_TOP, 10, 30, 380, 94, COL_CARD_BG,
                 (st && st->moving) ? COL_AMBER_BD : COL_CARD_BD);

    const UiEntry *e = selected_entry(st);
    if (e) {
        const WifiProfile *p = &e->profile;
        bool is_utf8 = profiles_has_non_ascii(p->ssid, p->ssid_len);

        /* Row 1 (y=36): Source / move-target badge + SSID + right badges */
        char src_lbl[24];
        int badge_w = 48;
        if (st->moving) {
            badge_w = 56;
            if (st->selected < WIFI_SLOT_COUNT) {
                snprintf(src_lbl, sizeof(src_lbl), TR(STR_BADGE_MOVE_SLOT), st->selected + 1);
            } else {
                snprintf(src_lbl, sizeof(src_lbl), TR(STR_BADGE_MOVE_SD), st->selected + 1);
            }
            draw_badge(GFX_TOP, 18, 35, badge_w, 16, COL_AMBER_BG, COL_AMBER_BD,
                       RGB8(255, 255, 255), src_lbl);
        } else if (e->slot >= 0) {
            snprintf(src_lbl, sizeof(src_lbl), TR(STR_BADGE_SLOT_DETAIL), e->slot + 1);
            draw_badge(GFX_TOP, 18, 35, badge_w, 16, COL_GREEN_BG, COL_GREEN_BD,
                       RGB8(255, 255, 255), src_lbl);
        } else {
            draw_badge(GFX_TOP, 18, 35, badge_w, 16, RGB8(45, 58, 84), COL_BLUE_BD,
                       RGB8(255, 255, 255), TR(STR_BADGE_SD_BACKUP));
        }

        int rx = 382;
        char blen[16];
        snprintf(blen, sizeof(blen), "%u/32B", (unsigned)p->ssid_len);
        int bw = font12_measure_text(blen);
        rx -= bw;
        font12_draw_line(GFX_TOP, rx, 37, bw + 2, COL_TEXT_MUTED, blen);

        if (p->proxy_enable) {
            rx -= 44;
            draw_badge(GFX_TOP, rx, 35, 40, 15, COL_AMBER_BG, COL_AMBER_BD,
                       RGB8(255, 255, 255), TR(STR_BADGE_PROXY));
        }
        rx -= 44;
        draw_badge(GFX_TOP, rx, 35, 40, 15,
                   is_utf8 ? RGB8(14, 116, 144) : RGB8(30, 41, 59),
                   is_utf8 ? RGB8(103, 232, 249) : RGB8(71, 85, 105),
                   RGB8(255, 255, 255), is_utf8 ? "UTF-8" : "ASCII");

        int ssid_x = 18 + badge_w + 6;
        font12_draw_line(GFX_TOP, ssid_x, 37, rx - ssid_x - 6, COL_TEXT_MAIN, (const char *)p->ssid);

        /* Row 2 (y=55): Security + Plaintext Password */
        char pline[128];
        if (p->security == WIFI_SEC_OPEN) {
            snprintf(pline, sizeof(pline), TR(STR_DETAIL_SEC_OPEN),
                     wifi_security_to_string(p->security));
            font12_draw_line(GFX_TOP, 18, 55, 364, COL_TEXT_INFO, pline);
        } else {
            snprintf(pline, sizeof(pline), TR(STR_DETAIL_SEC_PASS),
                     wifi_security_short_name(p->security),
                     p->password[0] ? p->password : TR(STR_VAL_EMPTY));
            font12_draw_line(GFX_TOP, 18, 55, 364, COL_TEXT_WARN, pline);
        }

        /* Row 3 (y=73): IP + DNS */
        char ip_s[16], d1_s[16], d2_s[16];
        profiles_format_ipv4(p->ip, ip_s);
        profiles_format_ipv4(p->dns1, d1_s);
        profiles_format_ipv4(p->dns2, d2_s);
        char nline[144];
        if (p->auto_dns) {
            snprintf(nline, sizeof(nline), TR(STR_DETAIL_IP_AUTO_DNS),
                     p->dhcp ? TR(STR_VAL_DHCP_AUTO) : ip_s);
        } else {
            snprintf(nline, sizeof(nline), TR(STR_DETAIL_IP_MANUAL_DNS),
                     p->dhcp ? "DHCP" : ip_s, d1_s, d2_s);
        }
        font12_draw_line(GFX_TOP, 18, 73, 364, COL_TEXT_SUB, nline);

        /* Row 4 (y=91): Progress bar / Move status / Proxy + MTU (no redundant key legend) */
        if (st->busy_banner && st->busy_banner[0] != '\0') {
            fb_draw_card(GFX_TOP, 16, 90, 368, 26, RGB8(24, 36, 56), COL_BLUE_BD);
            font12_draw_line(GFX_TOP, 22, 97, 222, COL_TEXT_WARN, st->busy_banner);
            fb_draw_progress(GFX_TOP, 248, 97, 130, 12, st->busy_progress,
                             RGB8(56, 189, 248), RGB8(34, 40, 52), RGB8(70, 82, 105));
        } else if (st->moving) {
            fb_draw_card(GFX_TOP, 16, 90, 368, 26, RGB8(66, 38, 14), COL_AMBER_BD);
            font12_draw_line(GFX_TOP, 24, 97, 352, COL_TEXT_WARN, TR(STR_DETAIL_MOVING_HINT));
        } else {
            char mline[144];
            if (p->proxy_enable) {
                snprintf(mline, sizeof(mline), TR(STR_DETAIL_PROXY_ON),
                         p->proxy_host, (unsigned)p->proxy_port,
                         p->proxy_auth ? TR(STR_DETAIL_PROXY_AUTH_TAG) : "",
                         (unsigned)p->mtu);
                font12_draw_line(GFX_TOP, 18, 95, 364, COL_TEXT_WARN, mline);
            } else if (!p->dhcp) {
                char sub_s[16], gw_s[16];
                profiles_format_ipv4(p->subnet, sub_s);
                profiles_format_ipv4(p->gateway, gw_s);
                snprintf(mline, sizeof(mline), TR(STR_DETAIL_STATIC_NET),
                         sub_s, gw_s, (unsigned)p->mtu);
                font12_draw_line(GFX_TOP, 18, 95, 364, COL_TEXT_MUTED, mline);
            } else {
                snprintf(mline, sizeof(mline), TR(STR_DETAIL_PROXY_OFF), (unsigned)p->mtu);
                font12_draw_line(GFX_TOP, 18, 95, 364, COL_TEXT_MUTED, mline);
            }
        }
    } else {
        if (st && st->busy_banner && st->busy_banner[0] != '\0') {
            font12_draw_line(GFX_TOP, 22, 56, 356, COL_TEXT_WARN, st->busy_banner);
            fb_draw_progress(GFX_TOP, 22, 78, 356, 14, st->busy_progress,
                             RGB8(56, 189, 248), RGB8(34, 40, 52), RGB8(70, 82, 105));
        } else {
            font12_draw_text(GFX_TOP, 22, 54, 356, COL_TEXT_MUTED, TR(STR_MAIN_EMPTY_TOP));
        }
    }

    /* Lower 6-Line Scrollable Log Card (x=10, y=130, w=380, h=104) */
    draw_top_log_card(10, 130, 380, 104, LOG_MAIN_LINES);
}

/* ============================================================================
 * Main Screen Bottom (320 x 240):
 *   Compact Unified Priority List (positions 1..3 = NAND slots, 4+ = SD backups)
 *   + 3 Dedicated Touch Buttons + 1-Line Key Legend
 * ============================================================================ */
static void draw_main_bottom(const UiMainState *st) {
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);

    /* 1. Unified Priority List Card (x=8, y=8, w=304, h=172 -> 7 rows) */
    fb_draw_card(GFX_BOTTOM, 8, 8, 304, 172, COL_CARD_BG, COL_CARD_BD);

    int total = st ? st->count : 0;
    int sel   = st ? st->selected : 0;
    bool moving = st && st->moving;
    if (sel < 0) sel = 0;
    if (total > 0 && sel >= total) sel = total - 1;

    if (total == 0) {
        font12_draw_centered(GFX_BOTTOM, 12, 20, 296, 148, COL_TEXT_MUTED, TR(STR_MAIN_EMPTY_BOT));
    } else {
        int start = calc_scroll_start(sel, total, MAIN_LIST_ROWS);
        bool has_scroll = (total > MAIN_LIST_ROWS);
        int row_w = has_scroll ? 290 : 296;

        for (int row = 0; row < MAIN_LIST_ROWS; row++) {
            int idx = start + row;
            if (idx >= total) break;
            int y = 13 + row * 23;
            bool is_sel = (idx == sel);
            const UiEntry *e = &st->entries[idx];
            const WifiProfile *p = &e->profile;

            u32 sel_bg = moving ? COL_AMBER_BG : COL_BLUE_BG;
            u32 sel_bd = moving ? COL_AMBER_BD : COL_BLUE_BD;
            if (is_sel) {
                fb_fill_rect(GFX_BOTTOM, 12, y, row_w, 22, sel_bg);
                fb_fill_rect(GFX_BOTTOM, 12, y, 3, 22, sel_bd);
            } else if (row & 1) {
                fb_fill_rect(GFX_BOTTOM, 12, y, row_w, 22, COL_CARD_ALT);
            }

            /* Subtle separator line between slot area (positions 1..3) and SD backups (4+) */
            if (idx == WIFI_SLOT_COUNT && row > 0) {
                fb_fill_rect(GFX_BOTTOM, 12, y - 1, row_w, 1, COL_BLUE_BD);
            }

            char tag[24];
            if (e->slot >= 0) {
                snprintf(tag, sizeof(tag), TR(STR_BADGE_SLOT_ROW), e->slot + 1);
                draw_badge(GFX_BOTTOM, 17, y + 3, 32, 16,
                           is_sel ? COL_GREEN_BG : RGB8(30, 64, 120),
                           is_sel ? COL_GREEN_BD : COL_BLUE_BD,
                           RGB8(255, 255, 255), tag);
            } else {
                snprintf(tag, sizeof(tag), TR(STR_BADGE_SD_ROW), idx + 1);
                draw_badge(GFX_BOTTOM, 17, y + 3, 32, 16,
                           RGB8(42, 48, 66), RGB8(82, 96, 124),
                           COL_TEXT_SUB, tag);
            }

            int right_edge = 12 + row_w - 4;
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
                           COL_AMBER_BG, COL_AMBER_BD, RGB8(255, 255, 255), TR(STR_BADGE_PROXY_SHORT));
                tx_limit = p_x - 4;
            }

            font12_draw_line(GFX_BOTTOM, 54, y + 5, tx_limit - 54,
                             is_sel ? RGB8(255, 255, 255) : COL_TEXT_MAIN,
                             (const char *)p->ssid);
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

    /* 2. Four Dedicated Touch Buttons (y=186..214, dimmed while moving) */
    u32 dim_bg = RGB8(30, 34, 46), dim_bd = RGB8(52, 60, 78);
    fb_draw_card(GFX_BOTTOM, 8, 186, 78, 28,
                 moving ? dim_bg : COL_BLUE_BG, moving ? dim_bd : COL_BLUE_BD);
    font12_draw_centered(GFX_BOTTOM, 8, 186, 78, 28,
                         moving ? COL_TEXT_MUTED : RGB8(255, 255, 255), TR(STR_BTN_NEW_WIFI));

    fb_draw_card(GFX_BOTTOM, 90, 186, 72, 28,
                 moving ? dim_bg : COL_PURPLE_BG, moving ? dim_bd : COL_PURPLE_BD);
    font12_draw_centered(GFX_BOTTOM, 90, 186, 72, 28,
                         moving ? COL_TEXT_MUTED : RGB8(255, 255, 255), TR(STR_BTN_COPY_WIFI));

    fb_draw_card(GFX_BOTTOM, 166, 186, 72, 28,
                 moving ? dim_bg : COL_TEAL_BG, moving ? dim_bd : COL_TEAL_BD);
    font12_draw_centered(GFX_BOTTOM, 166, 186, 72, 28,
                         moving ? COL_TEXT_MUTED : RGB8(255, 255, 255), TR(STR_BTN_EDIT_DNS));

    char lang_buf[CTR_I18N_CODE_MAX];
    const char *lang_lbl = app_i18n_button_label(lang_buf, sizeof(lang_buf));
    fb_draw_card(GFX_BOTTOM, 242, 186, 70, 28,
                 moving ? dim_bg : COL_BTN_BG, moving ? dim_bd : COL_BLUE_BD);
    font12_draw_centered(GFX_BOTTOM, 242, 186, 70, 28,
                         moving ? COL_TEXT_MUTED : COL_TEXT_MAIN, lang_lbl);

    /* 3. Single Clean Physical Key Legend */
    font12_draw_centered(GFX_BOTTOM, 2, 220, 316, 16, moving ? COL_TEXT_WARN : COL_TEXT_MUTED,
                         moving ? TR(STR_LEGEND_MOVING) : TR(STR_LEGEND_MAIN));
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

int ui_main_page_rows(void) {
    return MAIN_LIST_ROWS;
}

UiTouchAction ui_hit_test_main(int tx, int ty, int count, int selected, int *out_row_idx) {
    if (out_row_idx) *out_row_idx = -1;

    /* Unified list rows (y=13 .. 13 + 7*23) */
    if (count > 0 && tx >= 12 && tx <= 304 && ty >= 13 && ty < 13 + MAIN_LIST_ROWS * 23) {
        int start = calc_scroll_start(selected, count, MAIN_LIST_ROWS);
        int idx = start + (ty - 13) / 23;
        if (idx >= 0 && idx < count) {
            if (out_row_idx) *out_row_idx = idx;
            return UI_ACT_ROW;
        }
    }

    /* Four dedicated touch buttons (y=186..214) */
    if (ty >= 186 && ty <= 214) {
        if (tx >= 8   && tx <= 86)  return UI_ACT_NEW;
        if (tx >= 90  && tx <= 162) return UI_ACT_COPY;
        if (tx >= 166 && tx <= 238) return UI_ACT_DNS;
        if (tx >= 242 && tx <= 312) return UI_ACT_LANG;
    }

    return UI_ACT_NONE;
}

/* ============================================================================
 * Modal Confirmation Dialog (Flicker-free double-buffered; message mirrored on top screen)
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

            /* Top: header + dialog card + recent 4 log lines (no stray slot cards) */
            draw_top_header_bar(st);
            fb_draw_card(GFX_TOP, 10, 32, 380, 110, COL_CARD_BG,
                         danger ? COL_RED_BD : COL_AMBER_BD);
            fb_fill_rect(GFX_TOP, 11, 33, 378, 24, danger ? COL_RED_BG : COL_AMBER_BG);
            font12_draw_centered(GFX_TOP, 11, 33, 378, 24, RGB8(255, 255, 255),
                                 title ? title : TR(STR_CONFIRM_DEFAULT_TITLE));
            if (line1) font12_draw_line(GFX_TOP, 20, 72, 360, COL_TEXT_MAIN, line1);
            if (line2) font12_draw_line(GFX_TOP, 20, 96, 360, COL_TEXT_SUB, line2);
            draw_top_log_card(10, 148, 380, 86, 4);

            fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);
            fb_draw_card(GFX_BOTTOM, 16, 36, 288, 166, COL_CARD_BG,
                         danger ? COL_RED_BD : COL_AMBER_BD);
            fb_fill_rect(GFX_BOTTOM, 17, 37, 286, 26,
                         danger ? COL_RED_BG : COL_AMBER_BG);
            font12_draw_centered(GFX_BOTTOM, 17, 37, 286, 26,
                                 RGB8(255, 255, 255), title ? title : TR(STR_CONFIRM_DEFAULT_TITLE));

            if (line1) font12_draw_line(GFX_BOTTOM, 26, 78, 268, COL_TEXT_MAIN, line1);
            if (line2) font12_draw_line(GFX_BOTTOM, 26, 100, 268, COL_TEXT_SUB, line2);

            fb_draw_card(GFX_BOTTOM, 28, 148, 124, 34,
                         danger ? COL_RED_BG : COL_GREEN_BG,
                         danger ? COL_RED_BD : COL_GREEN_BD);
            font12_draw_centered(GFX_BOTTOM, 28, 148, 124, 34, RGB8(255, 255, 255), TR(STR_BTN_CONFIRM_A));

            fb_draw_card(GFX_BOTTOM, 168, 148, 124, 34, COL_BTN_BG, COL_BTN_BD);
            font12_draw_centered(GFX_BOTTOM, 168, 148, 124, 34, COL_TEXT_MAIN, TR(STR_BTN_CANCEL_B));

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
/* Set when a keyboard result is longer than the destination field (instead of silently "cancelling"). */
static char s_kbd_err[96];

static void flush_kbd_err_to_log(void) {
    if (s_kbd_err[0] != '\0') {
        ui_log(UI_LOG_ERR, "%s", s_kbd_err);
        s_kbd_err[0] = '\0';
    }
}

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
        snprintf(s_kbd_err, sizeof(s_kbd_err), TR(STR_KBD_ERR_TOO_LONG),
                 (unsigned)len, (unsigned)(out_buf_size - 1));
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
        snprintf(err_msg, err_sz, "%s", TR(STR_ERR_IPV4_INVALID));
    }
}

bool ui_prompt_new_dns_preset(const UiMainState *st, DnsPreset *out_preset) {
    if (!out_preset) return false;
    memset(out_preset, 0, sizeof(*out_preset));

    char name[DNS_MAX_NAME_LEN + 1] = {0};
    if (!prompt_swkbd_utf8(TR(STR_KBD_HINT_DNS_NAME), "",
                           name, sizeof(name), DNS_MAX_NAME_LEN, false) || name[0] == '\0') {
        flush_kbd_err_to_log();
        return false;
    }

    char d1_str[32] = {0};
    if (!prompt_swkbd_utf8(TR(STR_KBD_HINT_DNS1), "",
                           d1_str, sizeof(d1_str), 15, true)) {
        return false;
    }
    if (!profiles_parse_ipv4(d1_str, out_preset->dns1) || profiles_ipv4_is_zero(out_preset->dns1)) {
        ui_log(UI_LOG_ERR, "%s", TR(STR_ERR_DNS1_INVALID));
        return false;
    }

    char d2_str[32] = {0};
    if (prompt_swkbd_utf8(TR(STR_KBD_HINT_DNS2), "1.1.1.1",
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
 * Dedicated Quick DNS Switcher Screen (opened from [DNS] button)
 * Scope (Slot 1/2/3/All) is chosen with Left/Right and shown on the top-screen slot cards.
 * ============================================================================ */
static void draw_dns_screens(const UiMainState *st,
                             int dns_scope,
                             int dns_cursor,
                             const DnsPresetList *dns_presets) {
    draw_top_header_and_slots(st, dns_scope);

    fb_draw_card(GFX_TOP, 10, 112, 380, 122, COL_CARD_BG, COL_CARD_BD);
    font12_draw_line(GFX_TOP, 18, 120, 364, COL_TEXT_INFO, TR(STR_DNS_HEADER_NOTE));

    if (dns_presets && dns_presets->count > 0 && dns_cursor >= 0 && dns_cursor < (int)dns_presets->count) {
        const DnsPreset *dp = &dns_presets->items[dns_cursor];
        char l1[96], l2[96];
        snprintf(l1, sizeof(l1), TR(STR_DNS_SELECTED_PRESET), dp->name);
        font12_draw_line(GFX_TOP, 18, 140, 364, COL_TEXT_MAIN, l1);
        if (dp->auto_dns) {
            snprintf(l2, sizeof(l2), "%s", TR(STR_DNS_DETAIL_AUTO));
        } else {
            char b1[16], b2[16];
            profiles_format_ipv4(dp->dns1, b1);
            profiles_format_ipv4(dp->dns2, b2);
            snprintf(l2, sizeof(l2), TR(STR_DNS_DETAIL_MANUAL), b1, b2);
        }
        font12_draw_line(GFX_TOP, 18, 158, 364, COL_TEXT_OK, l2);

        char scope_txt[96];
        if (dns_scope == 3) {
            snprintf(scope_txt, sizeof(scope_txt), "%s", TR(STR_DNS_SCOPE_ALL));
        } else {
            snprintf(scope_txt, sizeof(scope_txt), TR(STR_DNS_SCOPE_ONE), dns_scope + 1);
        }
        font12_draw_line(GFX_TOP, 18, 178, 364, COL_TEXT_WARN, scope_txt);
    }

    draw_top_log_line();

    /* Bottom screen: preset list uses the same 7-row geometry as the main list */
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);
    fb_draw_card(GFX_BOTTOM, 8, 8, 304, 172, COL_CARD_BG, COL_CARD_BD);

    int total = dns_presets ? (int)dns_presets->count : 0;
    int start = calc_scroll_start(dns_cursor, total, MAIN_LIST_ROWS);
    for (int r = 0; r < MAIN_LIST_ROWS; r++) {
        int idx = start + r;
        if (idx >= total) break;
        int y = 13 + r * 23;
        bool sel = (idx == dns_cursor);
        const DnsPreset *dp = &dns_presets->items[idx];

        if (sel) {
            fb_fill_rect(GFX_BOTTOM, 12, y, 296, 22, COL_BLUE_BG);
            fb_fill_rect(GFX_BOTTOM, 12, y, 3, 22, COL_BLUE_BD);
        } else if (r & 1) {
            fb_fill_rect(GFX_BOTTOM, 12, y, 296, 22, COL_CARD_ALT);
        }

        font12_draw_line(GFX_BOTTOM, 18, y + 5, 158,
                         sel ? RGB8(255, 255, 255) : COL_TEXT_MAIN, dp->name);

        char ipinfo[36];
        if (dp->auto_dns) {
            snprintf(ipinfo, sizeof(ipinfo), "%s", TR(STR_VAL_AUTO));
        } else {
            char d1[16];
            profiles_format_ipv4(dp->dns1, d1);
            snprintf(ipinfo, sizeof(ipinfo), "%s", d1);
        }
        int iw = font12_measure_text(ipinfo);
        font12_draw_line(GFX_BOTTOM, 302 - iw, y + 5, iw + 2,
                         sel ? RGB8(255, 255, 255) : COL_TEXT_OK, ipinfo);
    }

    fb_draw_card(GFX_BOTTOM, 8, 186, 148, 28, COL_BLUE_BG, COL_BLUE_BD);
    font12_draw_centered(GFX_BOTTOM, 8, 186, 148, 28, RGB8(255, 255, 255), TR(STR_BTN_DNS_ADD));

    fb_draw_card(GFX_BOTTOM, 164, 186, 148, 28, COL_BTN_BG, COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 164, 186, 148, 28, COL_TEXT_MAIN, TR(STR_BTN_BACK_MAIN));

    font12_draw_centered(GFX_BOTTOM, 2, 220, 316, 16, COL_TEXT_MUTED, TR(STR_LEGEND_DNS));

    gfxFlushBuffers();
    gfxSwapBuffers();
}

void ui_run_dns_screen(UiMainState *st,
                       DnsPresetList *dns_presets,
                       int initial_scope,
                       UiDnsDispatchFn dispatch,
                       void *user_ctx) {
    int dns_scope  = (initial_scope >= 0 && initial_scope <= 3) ? initial_scope : 3;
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
            if (tp.px >= 12 && tp.px <= 308 && tp.py >= 13 && tp.py < 13 + MAIN_LIST_ROWS * 23 &&
                dns_presets && dns_presets->count > 0) {
                int start = calc_scroll_start(dns_cursor, (int)dns_presets->count, MAIN_LIST_ROWS);
                int tapped = start + (tp.py - 13) / 23;
                if (tapped >= 0 && tapped < (int)dns_presets->count) {
                    if (tapped == dns_cursor) kDown |= KEY_A;
                    else { dns_cursor = tapped; dirty = 2; }
                }
            } else if (tp.py >= 186 && tp.py <= 214) {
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
                gfxSetDoubleBuffering(GFX_TOP, true);
                gfxSetDoubleBuffering(GFX_BOTTOM, true);
                dirty = 2;
            } else if (kDown & KEY_X) {
                dispatch(UI_DNS_ADD, dns_scope, dns_cursor, user_ctx);
                gfxSetDoubleBuffering(GFX_TOP, true);
                gfxSetDoubleBuffering(GFX_BOTTOM, true);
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
                                const char *err_msg) {
    fb_fill_rect(GFX_TOP, 0, 0, 400, 240, COL_TOP_BG);
    fb_fill_rect(GFX_TOP, 0, 0, 400, 24, COL_HEADER_BG);
    const char *hdr_title = (custom_title && custom_title[0])
                                ? custom_title
                                : (is_edit ? TR(STR_ED_TITLE_EDIT) : TR(STR_ED_TITLE_NEW));
    font12_draw_line(GFX_TOP, 10, 6, 286, RGB8(255, 255, 255), hdr_title);
    fb_draw_topbar_status(s_mcu_ready);

    fb_draw_card(GFX_TOP, 10, 30, 380, 134, COL_CARD_BG, COL_CARD_BD);

    char line[144];
    snprintf(line, sizeof(line), "SSID: %s  (%u/32B)",
             p->ssid_len > 0 ? (const char *)p->ssid : TR(STR_VAL_REQUIRED_UTF8), (unsigned)p->ssid_len);
    font12_draw_line(GFX_TOP, 18, 37, 254, p->ssid_len > 0 ? COL_TEXT_MAIN : COL_TEXT_WARN, line);

    char meta[48];
    snprintf(meta, sizeof(meta), TR(STR_ED_TOP_SVC), cfg_svc ? cfg_svc : "-");
    font12_draw_line(GFX_TOP, 274, 37, 110, COL_TEXT_MUTED, meta);

    snprintf(line, sizeof(line), TR(STR_DETAIL_SEC_PASS),
             wifi_security_short_name(p->security),
             p->security == WIFI_SEC_OPEN ? TR(STR_VAL_OPEN_NO_PASS) : (p->password[0] ? p->password : TR(STR_VAL_EMPTY)));
    font12_draw_line(GFX_TOP, 18, 56, 364, COL_TEXT_WARN, line);

    if (p->ssid_len > 0 && profiles_has_non_ascii(p->ssid, p->ssid_len)) {
        char hex[96];
        format_hex_preview(p->ssid, p->ssid_len, hex, sizeof(hex));
        snprintf(line, sizeof(line), TR(STR_ED_TOP_UTF8_HEX), hex);
        font12_draw_line(GFX_TOP, 18, 74, 364, RGB8(103, 232, 249), line);
    } else {
        font12_draw_line(GFX_TOP, 18, 74, 364, COL_TEXT_MUTED, TR(STR_ED_TOP_ASCII_HINT));
    }

    char ip_s[16], sub_s[16], gw_s[16], d1_s[16], d2_s[16];
    profiles_format_ipv4(p->ip, ip_s);
    profiles_format_ipv4(p->subnet, sub_s);
    profiles_format_ipv4(p->gateway, gw_s);
    profiles_format_ipv4(p->dns1, d1_s);
    profiles_format_ipv4(p->dns2, d2_s);

    if (p->dhcp) {
        snprintf(line, sizeof(line), TR(STR_ED_TOP_DHCP_DNS),
                 p->auto_dns ? TR(STR_VAL_AUTO) : d1_s,
                 p->auto_dns ? "" : " / ",
                 p->auto_dns ? "" : d2_s);
    } else {
        snprintf(line, sizeof(line), TR(STR_ED_TOP_STATIC_IP), ip_s, sub_s, gw_s);
    }
    font12_draw_line(GFX_TOP, 18, 92, 364, COL_TEXT_INFO, line);

    if (!p->dhcp) {
        snprintf(line, sizeof(line), "DNS: %s%s%s",
                 p->auto_dns ? TR(STR_VAL_AUTO) : d1_s,
                 p->auto_dns ? "" : " / ",
                 p->auto_dns ? "" : d2_s);
        font12_draw_line(GFX_TOP, 18, 109, 364, COL_TEXT_SUB, line);
    }

    if (p->proxy_enable) {
        snprintf(line, sizeof(line), TR(STR_ED_TOP_PROXY_ON),
                 p->proxy_host[0] ? p->proxy_host : TR(STR_VAL_UNSET),
                 (unsigned)p->proxy_port,
                 p->proxy_auth ? (p->proxy_user[0] ? p->proxy_user : TR(STR_VAL_ON)) : TR(STR_VAL_OFF),
                 (unsigned)p->mtu);
        font12_draw_line(GFX_TOP, 18, p->dhcp ? 111 : 126, 364, COL_TEXT_WARN, line);
    } else {
        snprintf(line, sizeof(line), TR(STR_ED_TOP_PROXY_OFF), (unsigned)p->mtu);
        font12_draw_line(GFX_TOP, 18, p->dhcp ? 111 : 126, 364, COL_TEXT_MUTED, line);
    }

    font12_draw_line(GFX_TOP, 18, 144, 364, COL_TEXT_OK, TR(STR_ED_TOP_SAVE_HINT));

    fb_draw_card(GFX_TOP, 10, 170, 380, 62, COL_CARD_BG,
                 (err_msg && err_msg[0]) ? COL_RED_BD : COL_CARD_BD);
    if (err_msg && err_msg[0] != '\0') {
        font12_draw_line(GFX_TOP, 18, 177, 364, COL_TEXT_ERR, TR(STR_ED_ERR_HEADER));
        font12_draw_text(GFX_TOP, 18, 195, 364, COL_TEXT_WARN, err_msg);
    } else {
        font12_draw_text(GFX_TOP, 18, 177, 364, COL_TEXT_SUB, TR(STR_ED_HELP_TEXT));
    }

    /* Bottom screen: 3 tabs + scrollable items + Save/Cancel */
    fb_fill_rect(GFX_BOTTOM, 0, 0, 320, 240, COL_BOT_BG);

    const char *tabs[3] = { TR(STR_ED_TAB_BASIC), TR(STR_ED_TAB_NET), TR(STR_ED_TAB_PROXY) };
    for (int t = 0; t < 3; t++) {
        int tx = 8 + t * 103;
        bool act = (t == tab);
        fb_draw_card(GFX_BOTTOM, tx, 6, 98, 22,
                     act ? COL_BLUE_BG : COL_BTN_BG,
                     act ? COL_BLUE_BD : COL_BTN_BD);
        font12_draw_centered(GFX_BOTTOM, tx, 6, 98, 22,
                             act ? RGB8(255, 255, 255) : COL_TEXT_SUB, tabs[t]);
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
                    lbl = TR(STR_ED_LBL_SSID);
                    snprintf(val, sizeof(val), "%s", p->ssid_len ? (const char *)p->ssid : TR(STR_VAL_REQUIRED_UTF8));
                    break;
                case 1:
                    lbl = TR(STR_ED_LBL_SEC);
                    snprintf(val, sizeof(val), "< %s >", wifi_security_short_name(p->security));
                    break;
                case 2:
                    lbl = TR(STR_ED_LBL_PASS);
                    if (p->security == WIFI_SEC_OPEN) {
                        snprintf(val, sizeof(val), "%s", TR(STR_VAL_OPEN_NO_PASS));
                        dimmed = true;
                    } else {
                        snprintf(val, sizeof(val), "%s", p->password[0] ? p->password : TR(STR_VAL_TAP_INPUT_PASS));
                    }
                    break;
            }
        } else if (tab == ED_TAB_NET) {
            switch (idx) {
                case 0: lbl = TR(STR_ED_LBL_IP_MODE);  snprintf(val, sizeof(val), "< %s >", p->dhcp ? TR(STR_VAL_DHCP_AUTO) : TR(STR_VAL_STATIC_IP)); break;
                case 1: lbl = TR(STR_ED_LBL_STATIC_IP); snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP>" : ip_s); dimmed = p->dhcp; break;
                case 2: lbl = TR(STR_ED_LBL_SUBNET);   snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP>" : sub_s); dimmed = p->dhcp; break;
                case 3: lbl = TR(STR_ED_LBL_GATEWAY);  snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP>" : gw_s); dimmed = p->dhcp; break;
                case 4: lbl = TR(STR_ED_LBL_DNS_MODE); snprintf(val, sizeof(val), "< %s >", p->auto_dns ? TR(STR_VAL_AUTO_OBTAIN) : TR(STR_VAL_MANUAL_SET)); break;
                case 5: lbl = TR(STR_ED_LBL_DNS1);     snprintf(val, sizeof(val), "%s", p->auto_dns ? TR(STR_VAL_AUTO_BRACKET) : d1_s); dimmed = p->auto_dns; break;
                case 6: lbl = TR(STR_ED_LBL_DNS2);     snprintf(val, sizeof(val), "%s", p->auto_dns ? TR(STR_VAL_AUTO_BRACKET) : d2_s); dimmed = p->auto_dns; break;
                case 7:
                    lbl = TR(STR_ED_LBL_DNS_PRESET);
                    if (dns_presets && dns_presets->count > 0) {
                        int di = dns_pick % (int)dns_presets->count;
                        snprintf(val, sizeof(val), "< %s > [A]", dns_presets->items[di].name);
                    } else {
                        snprintf(val, sizeof(val), "%s", TR(STR_VAL_NO_PRESET));
                        dimmed = true;
                    }
                    break;
            }
        } else {
            switch (idx) {
                case 0: lbl = TR(STR_ED_LBL_PROXY_EN);   snprintf(val, sizeof(val), "< %s >", p->proxy_enable ? TR(STR_VAL_ENABLED) : TR(STR_VAL_DISABLED)); break;
                case 1: lbl = TR(STR_ED_LBL_PROXY_HOST); snprintf(val, sizeof(val), "%s", !p->proxy_enable ? TR(STR_VAL_NOT_ENABLED) : (p->proxy_host[0] ? p->proxy_host : TR(STR_VAL_TAP_INPUT))); dimmed = !p->proxy_enable; break;
                case 2: lbl = TR(STR_ED_LBL_PROXY_PORT); snprintf(val, sizeof(val), "%u", (unsigned)p->proxy_port); dimmed = !p->proxy_enable; break;
                case 3: lbl = TR(STR_ED_LBL_PROXY_AUTH); snprintf(val, sizeof(val), "< %s >", p->proxy_auth ? TR(STR_ED_VAL_PROXY_AUTH_ON) : TR(STR_ED_VAL_PROXY_AUTH_OFF)); dimmed = !p->proxy_enable; break;
                case 4: lbl = TR(STR_ED_LBL_PROXY_USER); snprintf(val, sizeof(val), "%s", (!p->proxy_enable || !p->proxy_auth) ? TR(STR_VAL_NONE) : (p->proxy_user[0] ? p->proxy_user : TR(STR_VAL_INPUT_SHORT))); dimmed = (!p->proxy_enable || !p->proxy_auth); break;
                case 5: lbl = TR(STR_ED_LBL_PROXY_PASS); snprintf(val, sizeof(val), "%s", (!p->proxy_enable || !p->proxy_auth) ? TR(STR_VAL_NONE) : (p->proxy_pass[0] ? p->proxy_pass : TR(STR_VAL_INPUT_SHORT))); dimmed = (!p->proxy_enable || !p->proxy_auth); break;
                case 6: lbl = TR(STR_ED_LBL_MTU);        snprintf(val, sizeof(val), TR(STR_ED_VAL_MTU_CUSTOM), (unsigned)p->mtu); break;
            }
        }

        font12_draw_line(GFX_BOTTOM, 18, y + 4, 78,
                         is_cur ? RGB8(255, 255, 255) : COL_TEXT_SUB, lbl);
        font12_draw_line(GFX_BOTTOM, 100, y + 4, 202,
                         is_cur ? RGB8(255, 255, 255) : (dimmed ? COL_TEXT_MUTED : COL_TEXT_OK), val);
    }

    fb_draw_card(GFX_BOTTOM, 8, 188, 148, 28, COL_GREEN_BG, COL_GREEN_BD);
    font12_draw_centered(GFX_BOTTOM, 8, 188, 148, 28, RGB8(255, 255, 255), TR(STR_BTN_SAVE_START));

    fb_draw_card(GFX_BOTTOM, 164, 188, 148, 28, COL_BTN_BG, COL_BTN_BD);
    font12_draw_centered(GFX_BOTTOM, 164, 188, 148, 28, COL_TEXT_MAIN, TR(STR_BTN_CANCEL_BACK));

    font12_draw_centered(GFX_BOTTOM, 4, 220, 312, 16, COL_TEXT_MUTED, TR(STR_LEGEND_EDITOR));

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
                           const char *cfg_svc) {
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
                                is_edit, custom_title, cfg_svc, err_msg);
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
                    if (prompt_swkbd_utf8(TR(STR_KBD_HINT_SSID),
                                          (const char *)draft.ssid,
                                          tmp, sizeof(tmp), 32, false)) {
                        size_t len = strlen(tmp);
                        if (len == 0 || len > WIFI_MAX_SSID_LEN) {
                            snprintf(err_msg, sizeof(err_msg),
                                     TR(STR_ERR_SSID_TOO_LONG), (unsigned)len);
                        } else {
                            memcpy(draft.ssid, tmp, len + 1);
                            draft.ssid_len = (uint8_t)len;
                        }
                    }
                } else if (cursor == 1) {
                    draft.security = wifi_security_next_ui(draft.security);
                } else if (cursor == 2 && draft.security != WIFI_SEC_OPEN) {
                    char tmp[128] = {0};
                    if (prompt_swkbd_utf8(TR(STR_KBD_HINT_PASS), draft.password,
                                          tmp, sizeof(tmp), WIFI_MAX_PASS_LEN, false)) {
                        size_t len = strlen(tmp);
                        if (len > WIFI_MAX_PASS_LEN) {
                            snprintf(err_msg, sizeof(err_msg), "%s", TR(STR_ERR_PASS_TOO_LONG));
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
                    edit_ipv4_field(TR(STR_KBD_HINT_STATIC_IP), draft.ip, err_msg, sizeof(err_msg));
                } else if (cursor == 2 && !draft.dhcp) {
                    edit_ipv4_field(TR(STR_KBD_HINT_SUBNET), draft.subnet, err_msg, sizeof(err_msg));
                } else if (cursor == 3 && !draft.dhcp) {
                    edit_ipv4_field(TR(STR_KBD_HINT_GATEWAY), draft.gateway, err_msg, sizeof(err_msg));
                } else if (cursor == 4) {
                    draft.auto_dns = !draft.auto_dns;
                } else if (cursor == 5 && !draft.auto_dns) {
                    edit_ipv4_field(TR(STR_KBD_HINT_DNS1), draft.dns1, err_msg, sizeof(err_msg));
                } else if (cursor == 6 && !draft.auto_dns) {
                    edit_ipv4_field(TR(STR_KBD_HINT_DNS2), draft.dns2, err_msg, sizeof(err_msg));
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
                    if (prompt_swkbd_utf8(TR(STR_KBD_HINT_PROXY_HOST), draft.proxy_host,
                                          tmp, sizeof(tmp), WIFI_MAX_PROXY_HOST, false)) {
                        snprintf(draft.proxy_host, sizeof(draft.proxy_host), "%s", tmp);
                    }
                } else if (cursor == 2 && draft.proxy_enable) {
                    char cur[16], tmp[16] = {0};
                    snprintf(cur, sizeof(cur), "%u", (unsigned)draft.proxy_port);
                    if (prompt_swkbd_utf8(TR(STR_KBD_HINT_PROXY_PORT), cur,
                                          tmp, sizeof(tmp), 5, true)) {
                        long v = strtol(tmp, NULL, 10);
                        if (v >= 1 && v <= 65535) draft.proxy_port = (uint16_t)v;
                        else snprintf(err_msg, sizeof(err_msg), "%s", TR(STR_ERR_PROXY_PORT_RANGE));
                    }
                } else if (cursor == 3 && draft.proxy_enable) {
                    draft.proxy_auth = !draft.proxy_auth;
                } else if (cursor == 4 && draft.proxy_enable && draft.proxy_auth) {
                    char tmp[48] = {0};
                    if (prompt_swkbd_utf8(TR(STR_KBD_HINT_PROXY_USER), draft.proxy_user,
                                          tmp, sizeof(tmp), WIFI_MAX_PROXY_USER, false)) {
                        snprintf(draft.proxy_user, sizeof(draft.proxy_user), "%s", tmp);
                    }
                } else if (cursor == 5 && draft.proxy_enable && draft.proxy_auth) {
                    char tmp[48] = {0};
                    if (prompt_swkbd_utf8(TR(STR_KBD_HINT_PROXY_PASS), draft.proxy_pass,
                                          tmp, sizeof(tmp), WIFI_MAX_PROXY_PASS, false)) {
                        snprintf(draft.proxy_pass, sizeof(draft.proxy_pass), "%s", tmp);
                    }
                } else if (cursor == 6) {
                    char cur[16], tmp[16] = {0};
                    snprintf(cur, sizeof(cur), "%u", (unsigned)draft.mtu);
                    if (prompt_swkbd_utf8(TR(STR_KBD_HINT_MTU), cur,
                                          tmp, sizeof(tmp), 4, true)) {
                        long v = strtol(tmp, NULL, 10);
                        if (v >= 576 && v <= 1500) draft.mtu = (uint16_t)v;
                        else snprintf(err_msg, sizeof(err_msg), "%s", TR(STR_ERR_MTU_RANGE));
                    }
                }
            }
            if (s_kbd_err[0] != '\0') {
                snprintf(err_msg, sizeof(err_msg), "%s", s_kbd_err);
                s_kbd_err[0] = '\0';
            }
            dirty = 2;
        }

        gspWaitForVBlank();
    }

    return false;
}
