#include "ui.h"
#include "app_i18n.h"
#include "ui_c2d.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#define MAIN_LIST_ROWS  6
#define DNS_LIST_ROWS   7
#define LOG_CAP         16
#define LOG_MAIN_LINES  6
#define LOG_FILE_MAX    (128 * 1024)

typedef struct {
    UiLogLevel level;
    char       text[256];
} UiLogEntry;

static UiLogEntry s_logs[LOG_CAP];
static int        s_log_count   = 0;
static bool       s_mcu_ready   = false;
static bool       s_log_file_ok = false;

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
    ui_c2d_init();
}

bool ui_is_mcu_ready(void) {
    return s_mcu_ready;
}

void ui_exit(void) {
    ui_c2d_exit();
}

void ui_reload_font(void) {
    ui_c2d_reload_font();
}

const char *ui_font_source_label(void) {
    return ui_c2d_font_source_label();
}

void ui_set_theme(int theme_id) {
    ui_c2d_set_theme(theme_id == UI_THEME_LIGHT ? UI_THEME_LIGHT : UI_THEME_DARK);
}

int ui_get_theme(void) {
    return (int)ui_c2d_get_theme();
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
    fprintf(fp, "\n=== 3DS Wi-Fi Manager v4.0.0-beta.1 session %04d-%02d-%02d %02d:%02d:%02d ===\n",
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
    const UiTheme *th = ui_c2d_theme();
    switch (lvl) {
        case UI_LOG_OK:   return th->text_ok;
        case UI_LOG_WARN: return th->text_warn;
        case UI_LOG_ERR:  return th->text_err;
        default:          return th->text_info;
    }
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
    const UiTheme *th = ui_c2d_theme();
    ui_c2d_fill_rect(0, 0, 400, 24, th->header_bg);
    ui_c2d_draw_line(8, 5, 126, UI_FONT_SM, th->header_text, "3DS Wi-Fi Manager");

    const char *svc = (st && st->cfg_svc) ? st->cfg_svc : "none";
    bool aci_ok = (st && st->aci_ready);
    bool svc_ok = (aci_ok || strcmp(svc, "none") != 0);
    const char *badge_txt = aci_ok ? "ac:i" : (svc_ok ? svc : TR(STR_BADGE_NO_PERM));
    ui_c2d_draw_badge(134, 4, 38, 16,
                      aci_ok ? th->svc_ok_bg : (svc_ok ? th->amber_bg : th->red_bg),
                      aci_ok ? th->green_bd  : (svc_ok ? th->amber_bd : th->red_bd),
                      th->badge_text, badge_txt);

    /* Live online indicator + IP (+ probed latency ms) integrated into header bar */
    const WifiConnectReport *net = st ? st->net : NULL;
    bool online = (net != NULL && net->connected);
    ui_c2d_draw_wifi_bars(178, 6, net ? net->wifi_strength : 0, online);
    if (online) {
        char ip_hdr[48];
        if (st && st->probe &&
            (st->probe->status == NET_PROBE_OK || st->probe->status == NET_PROBE_PROXY_OK)) {
            snprintf(ip_hdr, sizeof(ip_hdr), "%s %lums",
                     net->ip_str, (unsigned long)st->probe->latency_ms);
            ui_c2d_draw_line(196, 6, 114, UI_FONT_XS, th->topbar_chg, ip_hdr);
        } else {
            snprintf(ip_hdr, sizeof(ip_hdr), "%s", net->ip_str);
            ui_c2d_draw_line(196, 5, 110, UI_FONT_SM, th->topbar_chg, ip_hdr);
        }
    } else {
        ui_c2d_draw_line(196, 5, 110, UI_FONT_SM, C2D_Color32(253, 224, 71, 255), TR(STR_STATUS_OFFLINE));
    }

    ui_c2d_draw_topbar_status(s_mcu_ready);
}

/* ============================================================================
 * Top Header + 3 Spacious Slot Cards (used by DNS screen to visualize scope)
 * highlight_slot: -1 none, 0..2 single slot, 3 = all slots
 * ============================================================================ */
static void draw_top_header_and_slots(const UiMainState *st, int highlight_slot) {
    const UiTheme *th = ui_c2d_theme();
    draw_top_header_bar(st);

    /* 3 Spacious Horizontal NAND Slot Cards (y=30, h=76, x=10 / 139 / 268, w=122) */
    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        float x = 10.0f + i * 129.0f;
        float y = 30.0f;
        float w = 122.0f;
        float h = 76.0f;
        bool is_target = (highlight_slot == i || highlight_slot == 3);
        bool changed   = (st && st->card_changed[i]);
        const WifiProfile *sp = st ? st->cards[i] : NULL;

        u32 bd = changed ? th->amber_bd : (is_target ? th->blue_bd : th->card_bd);
        ui_c2d_draw_card(x, y, w, h,
                         is_target ? th->card_target_bg : th->card_bg, bd);

        u32 hdr_bg = changed ? th->amber_bg : (is_target ? th->blue_bg : th->card_hdr_bg);
        u32 hdr_fg = (changed || is_target) ? th->badge_text : th->text_main;
        ui_c2d_fill_rect(x + 1, y + 1, w - 2, 19, hdr_bg);

        char hdr[32];
        if (changed) {
            snprintf(hdr, sizeof(hdr), TR(STR_SLOT_CARD_CHANGED), i + 1);
        } else if (highlight_slot == 3) {
            snprintf(hdr, sizeof(hdr), TR(STR_SLOT_CARD_ALL), i + 1);
        } else {
            snprintf(hdr, sizeof(hdr), TR(STR_SLOT_CARD_TITLE), i + 1);
        }
        ui_c2d_draw_line(x + 5, y + 3, w - 10, UI_FONT_XS, hdr_fg, hdr);

        if (sp) {
            ui_c2d_draw_line(x + 6, y + 24, w - 12, UI_FONT_SM, th->text_main, (const char *)sp->ssid);

            char meta[48];
            snprintf(meta, sizeof(meta), "%s · %s",
                     wifi_security_short_name(sp->security),
                     sp->dhcp ? "DHCP" : TR(STR_VAL_STATIC));
            ui_c2d_draw_line(x + 6, y + 41, w - 12, UI_FONT_XS, th->text_sub, meta);

            char sub[80];
            if (!sp->auto_dns) {
                char d1[16];
                profiles_format_ipv4(sp->dns1, d1);
                snprintf(sub, sizeof(sub), TR(STR_SLOT_CARD_DNS_LINE),
                         d1, sp->proxy_enable ? TR(STR_SLOT_CARD_PROXY_MARK) : "");
                ui_c2d_draw_line(x + 6, y + 57, w - 12, UI_FONT_XS, th->text_cyan, sub);
            } else if (sp->proxy_enable) {
                snprintf(sub, sizeof(sub), TR(STR_SLOT_CARD_PROXY_LINE),
                         sp->proxy_host, (unsigned)sp->proxy_port);
                ui_c2d_draw_line(x + 6, y + 57, w - 12, UI_FONT_XS, th->text_warn, sub);
            } else {
                snprintf(sub, sizeof(sub), TR(STR_SLOT_CARD_AUTO_MTU), (unsigned)sp->mtu);
                ui_c2d_draw_line(x + 6, y + 57, w - 12, UI_FONT_XS, th->text_muted, sub);
            }
        } else {
            ui_c2d_draw_line(x + 6, y + 30, w - 12, UI_FONT_SM, th->text_muted, TR(STR_SLOT_CARD_EMPTY));
            ui_c2d_draw_line(x + 6, y + 49, w - 12, UI_FONT_XS, th->text_muted, TR(STR_SLOT_CARD_EMPTY_HINT));
        }
    }
}

/* Latest activity log line shared by secondary screens (DNS screen y=211) */
static void draw_top_log_line(void) {
    if (s_log_count > 0) {
        const UiLogEntry *last = &s_logs[s_log_count - 1];
        u32 lc = log_level_color(last->level);
        ui_c2d_fill_rect(18, 215, 5, 5, lc);
        ui_c2d_draw_line(28, 210, 354, UI_FONT_XS, lc, last->text);
    }
}

/* Multi-line scrollable log card (newest line at bottom) */
static void draw_top_log_card(float x, float y, float w, float h, int max_lines) {
    const UiTheme *th = ui_c2d_theme();
    ui_c2d_draw_card(x, y, w, h, th->card_bg, th->card_bd);
    ui_c2d_fill_rect(x + 1, y + 1, w - 2, 16, th->card_hdr_bg);
    ui_c2d_draw_line(x + 8, y + 2, 140, UI_FONT_XS, th->text_info, TR(STR_LOG_CARD_TITLE));

    const char *file_tag = s_log_file_ok ? TR(STR_LOG_TAG_FILE_OK) : TR(STR_LOG_TAG_SCREEN_ONLY);
    float fw = ui_c2d_measure_text(file_tag, UI_FONT_XS);
    ui_c2d_draw_line(x + w - fw - 8, y + 2, fw + 4, UI_FONT_XS,
                     s_log_file_ok ? th->text_muted : th->text_warn, file_tag);

    int show   = (s_log_count < max_lines) ? s_log_count : max_lines;
    int start  = s_log_count - show;
    float row_y0 = y + 19.0f;
    for (int i = 0; i < show; i++) {
        const UiLogEntry *le = &s_logs[start + i];
        u32 lc = log_level_color(le->level);
        float ry = row_y0 + i * 14.0f;
        ui_c2d_fill_rect(x + 8, ry + 5, 4, 4, lc);
        ui_c2d_draw_line(x + 16, ry, w - 24, UI_FONT_XS, lc, le->text);
    }
    if (show == 0) {
        ui_c2d_draw_line(x + 10, row_y0 + 4, w - 20, UI_FONT_XS, th->text_muted, TR(STR_LOG_EMPTY));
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

static bool is_entry_connected(const UiMainState *st, const UiEntry *e) {
    if (!st || !st->net || !st->net->connected || !e || e->slot < 0) return false;
    if (e->profile.ssid_len == 0 || st->net->active_ssid_len != e->profile.ssid_len) return false;
    return memcmp(st->net->active_ssid, e->profile.ssid, e->profile.ssid_len) == 0;
}

static void draw_main_top(const UiMainState *st) {
    const UiTheme *th = ui_c2d_theme();
    draw_top_header_bar(st);

    /* Upper Detail Card (x=10, y=30, w=380, h=94) */
    ui_c2d_draw_card(10, 30, 380, 94, th->card_bg,
                     (st && st->moving) ? th->amber_bd : th->card_bd);

    const UiEntry *e = selected_entry(st);
    if (e) {
        const WifiProfile *p = &e->profile;
        bool is_utf8 = profiles_has_non_ascii(p->ssid, p->ssid_len);

        /* Row 1 (y=35): Source / move-target badge + Live badge + SSID + right badges */
        char src_lbl[24];
        float badge_w = 48.0f;
        bool is_live = (!st->moving && is_entry_connected(st, e));
        if (st->moving) {
            badge_w = 56.0f;
            if (st->selected < WIFI_SLOT_COUNT) {
                snprintf(src_lbl, sizeof(src_lbl), TR(STR_BADGE_MOVE_SLOT), st->selected + 1);
            } else {
                snprintf(src_lbl, sizeof(src_lbl), TR(STR_BADGE_MOVE_SD), st->selected + 1);
            }
            ui_c2d_draw_badge(18, 35, badge_w, 16, th->amber_bg, th->amber_bd, th->badge_text, src_lbl);
        } else if (e->slot >= 0) {
            snprintf(src_lbl, sizeof(src_lbl), TR(STR_BADGE_SLOT_DETAIL), e->slot + 1);
            ui_c2d_draw_badge(18, 35, badge_w, 16, th->green_bg, th->green_bd, th->badge_text, src_lbl);
        } else {
            ui_c2d_draw_badge(18, 35, badge_w, 16, th->badge_sd_bg, th->blue_bd,
                              th->badge_sd_text, TR(STR_BADGE_SD_BACKUP));
        }

        float ssid_x = 18.0f + badge_w + 5.0f;
        if (is_live) {
            float lw = 38.0f;
            ui_c2d_draw_badge(ssid_x, 35, lw, 16, th->svc_ok_bg, th->green_bd,
                              th->badge_text, TR(STR_BADGE_CONNECTED));
            ssid_x += lw + 5.0f;
        }

        float rx = 382.0f;
        char blen[16];
        snprintf(blen, sizeof(blen), "%u/32B", (unsigned)p->ssid_len);
        float bw = ui_c2d_measure_text(blen, UI_FONT_XS);
        rx -= bw;
        ui_c2d_draw_line(rx, 36, bw + 2, UI_FONT_XS, th->text_muted, blen);

        if (profiles_ssid_looks_5ghz(p->ssid, p->ssid_len)) {
            rx -= 34.0f;
            ui_c2d_draw_badge(rx, 35, 30, 15, th->red_bg, th->red_bd, th->badge_text, TR(STR_BADGE_5GHZ_WARN));
        }
        if (p->proxy_enable) {
            rx -= 44.0f;
            ui_c2d_draw_badge(rx, 35, 40, 15, th->amber_bg, th->amber_bd, th->badge_text, TR(STR_BADGE_PROXY));
        }
        rx -= 44.0f;
        ui_c2d_draw_badge(rx, 35, 40, 15,
                          is_utf8 ? th->badge_utf8_bg : th->badge_ascii_bg,
                          is_utf8 ? th->badge_utf8_bd : th->badge_ascii_bd,
                          th->badge_text, is_utf8 ? "UTF-8" : "ASCII");

        ui_c2d_draw_line(ssid_x, 36, rx - ssid_x - 6.0f, UI_FONT_MD, th->text_main, (const char *)p->ssid);

        /* Row 2 (y=55): Security + Plaintext Password / WPS PMK */
        char pline[128];
        if (p->security == WIFI_SEC_OPEN) {
            snprintf(pline, sizeof(pline), TR(STR_DETAIL_SEC_OPEN),
                     wifi_security_to_string(p->security));
            ui_c2d_draw_line(18, 55, 364, UI_FONT_SM, th->text_info, pline);
        } else {
            const char *pw_disp = p->password[0]
                                      ? p->password
                                      : ((wifi_security_is_wpa(p->security) && p->has_pmk)
                                             ? TR(STR_VAL_WPS_PMK) : TR(STR_VAL_EMPTY));
            snprintf(pline, sizeof(pline), TR(STR_DETAIL_SEC_PASS),
                     wifi_security_short_name(p->security), pw_disp);
            ui_c2d_draw_line(18, 55, 364, UI_FONT_SM, th->text_warn, pline);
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
        ui_c2d_draw_line(18, 73, 364, UI_FONT_SM, th->text_sub, nline);

        /* Row 4 (y=91): Progress bar / Move status / Proxy + MTU */
        if (st->busy_banner && st->busy_banner[0] != '\0') {
            ui_c2d_draw_card(16, 90, 368, 26, th->banner_bg, th->blue_bd);
            ui_c2d_draw_line(22, 96, 222, UI_FONT_SM, th->text_warn, st->busy_banner);
            ui_c2d_draw_progress(248, 97, 130, 12, st->busy_progress,
                                 th->prog_fg, th->prog_bg, th->prog_bd);
        } else if (st->moving) {
            ui_c2d_draw_card(16, 90, 368, 26, th->move_banner_bg, th->amber_bd);
            ui_c2d_draw_line(24, 96, 352, UI_FONT_SM, th->text_warn, TR(STR_DETAIL_MOVING_HINT));
        } else {
            char mline[144];
            if (p->proxy_enable) {
                snprintf(mline, sizeof(mline), TR(STR_DETAIL_PROXY_ON),
                         p->proxy_host, (unsigned)p->proxy_port,
                         p->proxy_auth ? TR(STR_DETAIL_PROXY_AUTH_TAG) : "",
                         (unsigned)p->mtu);
                ui_c2d_draw_line(18, 94, 364, UI_FONT_SM, th->text_warn, mline);
            } else if (!p->dhcp) {
                char sub_s[16], gw_s[16];
                profiles_format_ipv4(p->subnet, sub_s);
                profiles_format_ipv4(p->gateway, gw_s);
                snprintf(mline, sizeof(mline), TR(STR_DETAIL_STATIC_NET),
                         sub_s, gw_s, (unsigned)p->mtu);
                ui_c2d_draw_line(18, 94, 364, UI_FONT_SM, th->text_muted, mline);
            } else {
                snprintf(mline, sizeof(mline), TR(STR_DETAIL_PROXY_OFF), (unsigned)p->mtu);
                ui_c2d_draw_line(18, 94, 364, UI_FONT_SM, th->text_muted, mline);
            }
        }
    } else {
        if (st && st->busy_banner && st->busy_banner[0] != '\0') {
            ui_c2d_draw_line(22, 56, 356, UI_FONT_SM, th->text_warn, st->busy_banner);
            ui_c2d_draw_progress(22, 78, 356, 14, st->busy_progress,
                                 th->prog_fg, th->prog_bg, th->prog_bd);
        } else {
            ui_c2d_draw_text_wrapped(22, 52, 356, UI_FONT_SM, 16.0f, th->text_muted, TR(STR_MAIN_EMPTY_TOP));
        }
    }

    /* Lower 6-Line Scrollable Log Card (x=10, y=130, w=380, h=104) */
    draw_top_log_card(10, 130, 380, 104, LOG_MAIN_LINES);
}

/* ============================================================================
 * Main Screen Bottom (320 x 240):
 *   Unified Priority List with Header (Title + Font Source + Dark/Light Pill)
 *   + 4 Dedicated Touch Buttons + 1-Line Key Legend
 * ============================================================================ */
static void draw_main_bottom(const UiMainState *st) {
    const UiTheme *th = ui_c2d_theme();

    int total   = st ? st->count : 0;
    int sel     = st ? st->selected : 0;
    bool moving = st && st->moving;
    if (sel < 0) sel = 0;
    if (total > 0 && sel >= total) sel = total - 1;

    /* 1. Unified Priority List Card (x=8, y=6, w=304, h=174) */
    ui_c2d_draw_card(8, 6, 304, 174, th->card_bg, th->card_bd);
    ui_c2d_fill_rect(9, 7, 302, 19, th->card_hdr_bg);
    ui_c2d_fill_rect(9, 26, 302, 1, th->card_bd);

    char hdr_lbl[48];
    snprintf(hdr_lbl, sizeof(hdr_lbl), TR(STR_LIST_HEADER_TITLE), total);
    ui_c2d_draw_line(14, 9, 160, UI_FONT_XS, th->text_info, hdr_lbl);

    /* Quick Header Pills: [Copy] [QR] [Theme] */
    bool has_sel = (!moving && total > 0);
    ui_c2d_draw_badge(178, 8, 42, 16,
                      has_sel ? th->purple_bg : th->dim_bg,
                      has_sel ? th->purple_bd : th->dim_bd,
                      has_sel ? th->badge_text : th->text_muted, TR(STR_BTN_COPY_SHORT));

    ui_c2d_draw_badge(224, 8, 32, 16,
                      has_sel ? th->green_bg : th->dim_bg,
                      has_sel ? th->green_bd : th->dim_bd,
                      has_sel ? th->badge_text : th->text_muted, TR(STR_BTN_SHARE_QR));

    const char *theme_lbl = TR(ui_c2d_get_theme() == UI_THEME_LIGHT ? STR_THEME_LIGHT : STR_THEME_DARK);
    ui_c2d_draw_badge(260, 8, 48, 16,
                      moving ? th->dim_bg : th->btn_bg,
                      moving ? th->dim_bd : th->blue_bd,
                      moving ? th->text_muted : th->btn_text, theme_lbl);

    if (total == 0) {
        ui_c2d_draw_centered(12, 32, 296, 140, UI_FONT_SM, th->text_muted, TR(STR_MAIN_EMPTY_BOT));
    } else {
        int start = calc_scroll_start(sel, total, MAIN_LIST_ROWS);
        bool has_scroll = (total > MAIN_LIST_ROWS);
        float row_w = has_scroll ? 290.0f : 296.0f;

        for (int row = 0; row < MAIN_LIST_ROWS; row++) {
            int idx = start + row;
            if (idx >= total) break;
            float y = 29.0f + row * 24.0f;
            bool is_sel = (idx == sel);
            const UiEntry *e = &st->entries[idx];
            const WifiProfile *p = &e->profile;

            u32 sel_bg = moving ? th->amber_bg : th->blue_bg;
            u32 sel_bd = moving ? th->amber_bd : th->blue_bd;
            if (is_sel) {
                ui_c2d_fill_rect(12, y, row_w, 23, sel_bg);
                ui_c2d_fill_rect(12, y, 3, 23, sel_bd);
            } else if (row & 1) {
                ui_c2d_fill_rect(12, y, row_w, 23, th->card_alt);
            }

            /* Subtle separator line between slot area (positions 1..3) and SD backups (4+) */
            if (idx == WIFI_SLOT_COUNT && row > 0) {
                ui_c2d_fill_rect(12, y - 1, row_w, 1, th->blue_bd);
            }

            char tag[24];
            if (e->slot >= 0) {
                snprintf(tag, sizeof(tag), TR(STR_BADGE_SLOT_ROW), e->slot + 1);
                ui_c2d_draw_badge(17, y + 3, 32, 16,
                                  is_sel ? th->green_bg : th->badge_slot_idle_bg,
                                  is_sel ? th->green_bd : th->blue_bd,
                                  th->badge_text, tag);
            } else {
                snprintf(tag, sizeof(tag), TR(STR_BADGE_SD_ROW), idx + 1);
                ui_c2d_draw_badge(17, y + 3, 32, 16,
                                  th->badge_sd_bg, th->badge_sd_bd,
                                  th->badge_sd_text, tag);
            }

            float right_edge = 12.0f + row_w - 4.0f;
            float sec_w = 54.0f;
            float sec_x = right_edge - sec_w;
            ui_c2d_draw_badge(sec_x, y + 3, sec_w, 16,
                              is_sel ? th->badge_sec_sel_bg : th->badge_sec_idle_bg,
                              is_sel ? th->blue_bd : th->badge_sec_idle_bd,
                              th->badge_text, wifi_security_short_name(p->security));

            float tx_limit = sec_x - 4.0f;
            if (profiles_has_non_ascii(p->ssid, p->ssid_len)) {
                float u_w = 34.0f;
                float u_x = tx_limit - u_w;
                ui_c2d_draw_badge(u_x, y + 3, u_w, 16,
                                  th->badge_utf8_bg, th->badge_utf8_bd, th->badge_text, "UTF8");
                tx_limit = u_x - 4.0f;
            }
            if (p->proxy_enable) {
                float p_w = 18.0f;
                float p_x = tx_limit - p_w;
                ui_c2d_draw_badge(p_x, y + 3, p_w, 16,
                                  th->amber_bg, th->amber_bd, th->badge_text, TR(STR_BADGE_PROXY_SHORT));
                tx_limit = p_x - 4.0f;
            }

            bool row_live = (!moving && is_entry_connected(st, e));
            float name_x = 54.0f;
            if (row_live) {
                ui_c2d_fill_rect(53, y + 8, 5, 5, th->wifi_on);
                name_x = 61.0f;
            }
            ui_c2d_draw_line(name_x, y + 4, tx_limit - name_x, UI_FONT_SM,
                             is_sel ? th->row_sel_text : th->text_main,
                             (const char *)p->ssid);
        }

        if (has_scroll) {
            float track_x = 305.0f, track_y = 29.0f, track_h = 144.0f;
            ui_c2d_fill_rect(track_x, track_y, 3, track_h, th->scroll_track);
            float thumb_h = (track_h * MAIN_LIST_ROWS) / (float)total;
            if (thumb_h < 18.0f) thumb_h = 18.0f;
            float thumb_y = track_y + ((track_h - thumb_h) * (float)start) / (float)(total - MAIN_LIST_ROWS);
            ui_c2d_fill_rect(track_x, thumb_y, 3, thumb_h, th->scroll_thumb);
        }
    }

    /* 2. Four Dedicated Touch Buttons (y=186..214, dimmed while moving) */
    ui_c2d_draw_card(8, 186, 72, 28,
                     moving ? th->dim_bg : th->blue_bg, moving ? th->dim_bd : th->blue_bd);
    ui_c2d_draw_centered(8, 186, 72, 28, UI_FONT_SM,
                         moving ? th->text_muted : th->badge_text, TR(STR_BTN_NEW_WIFI));

    ui_c2d_draw_card(84, 186, 72, 28,
                     moving ? th->dim_bg : th->purple_bg, moving ? th->dim_bd : th->purple_bd);
    ui_c2d_draw_centered(84, 186, 72, 28, UI_FONT_SM,
                         moving ? th->text_muted : th->badge_text, TR(STR_BTN_SCAN_QR));

    ui_c2d_draw_card(160, 186, 76, 28,
                     moving ? th->dim_bg : th->teal_bg, moving ? th->dim_bd : th->teal_bd);
    ui_c2d_draw_centered(160, 186, 76, 28, UI_FONT_SM,
                         moving ? th->text_muted : th->badge_text, TR(STR_BTN_NET_TOOLS));

    ui_c2d_draw_card(240, 186, 72, 28,
                     moving ? th->dim_bg : th->btn_bg, moving ? th->dim_bd : th->blue_bd);
    ui_c2d_draw_centered(240, 186, 72, 28, UI_FONT_SM,
                         moving ? th->text_muted : th->btn_text, TR(STR_BTN_SETTINGS));

    /* 3. Single Clean Physical Key Legend */
    ui_c2d_draw_centered(2, 219, 316, 17, UI_FONT_XS, moving ? th->text_warn : th->text_muted,
                         moving ? TR(STR_LEGEND_MOVING) : TR(STR_LEGEND_MAIN));
}

void ui_render_main(const UiMainState *st) {
    const UiTheme *th = ui_c2d_theme();
    ui_c2d_frame_begin();
    ui_c2d_scene_top(th->top_bg);
    draw_main_top(st);
    ui_c2d_scene_bottom(th->bot_bg);
    draw_main_bottom(st);
    ui_c2d_frame_end();
}

void ui_render_main_sync(const UiMainState *st) {
    ui_render_main(st);
}

int ui_main_page_rows(void) {
    return MAIN_LIST_ROWS;
}

UiTouchAction ui_hit_test_main(int tx, int ty, int count, int selected, int *out_row_idx) {
    if (out_row_idx) *out_row_idx = -1;

    /* Quick pills in list header (y=6..26): [Copy] [QR] [Theme] */
    if (ty >= 6 && ty <= 26) {
        if (tx >= 176 && tx <= 221) return UI_ACT_COPY;
        if (tx >= 222 && tx <= 257) return UI_ACT_SHARE_QR;
        if (tx >= 258 && tx <= 310) return UI_ACT_THEME;
    }

    /* Unified list rows (y=29 .. 29 + 6*24) */
    if (count > 0 && tx >= 12 && tx <= 304 && ty >= 29 && ty < 29 + MAIN_LIST_ROWS * 24) {
        int start = calc_scroll_start(selected, count, MAIN_LIST_ROWS);
        int idx = start + (ty - 29) / 24;
        if (idx >= 0 && idx < count) {
            if (out_row_idx) *out_row_idx = idx;
            return UI_ACT_ROW;
        }
    }

    /* Four dedicated touch buttons (y=186..214) */
    if (ty >= 186 && ty <= 214) {
        if (tx >= 8   && tx <= 80)  return UI_ACT_NEW;
        if (tx >= 84  && tx <= 156) return UI_ACT_SCAN;
        if (tx >= 160 && tx <= 236) return UI_ACT_DNS;
        if (tx >= 240 && tx <= 312) return UI_ACT_SETTINGS;
    }

    return UI_ACT_NONE;
}

/* ============================================================================
 * Modal Confirmation Dialog (citro2d hardware-accelerated; mirrored on top screen)
 * ============================================================================ */
bool ui_confirm(const UiMainState *st,
                const char *title,
                const char *line1,
                const char *line2,
                bool danger) {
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

        const UiTheme *th = ui_c2d_theme();
        ui_c2d_frame_begin();

        /* Top screen */
        ui_c2d_scene_top(th->top_bg);
        draw_top_header_bar(st);
        ui_c2d_draw_card(10, 32, 380, 110, th->card_bg, danger ? th->red_bd : th->amber_bd);
        ui_c2d_fill_rect(11, 33, 378, 24, danger ? th->red_bg : th->amber_bg);
        ui_c2d_draw_centered(11, 33, 378, 24, UI_FONT_MD, th->badge_text,
                             title ? title : TR(STR_CONFIRM_DEFAULT_TITLE));
        if (line1) ui_c2d_draw_line(20, 72, 360, UI_FONT_SM, th->text_main, line1);
        if (line2) ui_c2d_draw_line(20, 96, 360, UI_FONT_SM, th->text_sub, line2);
        draw_top_log_card(10, 148, 380, 86, 4);

        /* Bottom screen */
        ui_c2d_scene_bottom(th->bot_bg);
        ui_c2d_draw_card(16, 36, 288, 166, th->card_bg, danger ? th->red_bd : th->amber_bd);
        ui_c2d_fill_rect(17, 37, 286, 26, danger ? th->red_bg : th->amber_bg);
        ui_c2d_draw_centered(17, 37, 286, 26, UI_FONT_MD, th->badge_text,
                             title ? title : TR(STR_CONFIRM_DEFAULT_TITLE));

        if (line1) ui_c2d_draw_line(26, 78, 268, UI_FONT_SM, th->text_main, line1);
        if (line2) ui_c2d_draw_line(26, 100, 268, UI_FONT_SM, th->text_sub, line2);

        ui_c2d_draw_card(28, 148, 124, 34,
                         danger ? th->red_bg : th->green_bg,
                         danger ? th->red_bd : th->green_bd);
        ui_c2d_draw_centered(28, 148, 124, 34, UI_FONT_SM, th->badge_text, TR(STR_BTN_CONFIRM_A));

        ui_c2d_draw_card(168, 148, 124, 34, th->btn_bg, th->btn_bd);
        ui_c2d_draw_centered(168, 148, 124, 34, UI_FONT_SM, th->btn_text, TR(STR_BTN_CANCEL_B));

        ui_c2d_frame_end();
    }
    return false;
}

/* ============================================================================
 * 3DS Software Keyboard (swkbd) — Full UTF-8 Plaintext (no double-buffer hacks needed)
 * ============================================================================ */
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

bool ui_prompt_new_proxy_preset(const UiMainState *st, ProxyPreset *out_preset) {
    if (!out_preset) return false;
    memset(out_preset, 0, sizeof(*out_preset));

    char name[PROXY_MAX_NAME_LEN + 1] = {0};
    if (!prompt_swkbd_utf8(TR(STR_KBD_HINT_PROXY_NAME), "",
                           name, sizeof(name), PROXY_MAX_NAME_LEN, false) || name[0] == '\0') {
        flush_kbd_err_to_log();
        return false;
    }

    char host[WIFI_MAX_PROXY_HOST + 1] = {0};
    if (!prompt_swkbd_utf8(TR(STR_KBD_HINT_PROXY_HOST), "",
                           host, sizeof(host), WIFI_MAX_PROXY_HOST, false) || host[0] == '\0') {
        flush_kbd_err_to_log();
        return false;
    }

    char port_str[16] = {0};
    uint16_t port = 7890;
    if (prompt_swkbd_utf8(TR(STR_KBD_HINT_PROXY_PORT), "7890",
                          port_str, sizeof(port_str), 5, true) && port_str[0] != '\0') {
        long v = strtol(port_str, NULL, 10);
        if (v < 1 || v > 65535) {
            ui_log(UI_LOG_ERR, "%s", TR(STR_ERR_PROXY_PORT_RANGE));
            return false;
        }
        port = (uint16_t)v;
    }

    char user[WIFI_MAX_PROXY_USER + 1] = {0};
    char pass[WIFI_MAX_PROXY_PASS + 1] = {0};
    bool has_auth = false;
    if (prompt_swkbd_utf8(TR(STR_KBD_HINT_PROXY_USER_OPT), "",
                          user, sizeof(user), WIFI_MAX_PROXY_USER, false) && user[0] != '\0') {
        has_auth = true;
        (void)prompt_swkbd_utf8(TR(STR_KBD_HINT_PROXY_PASS), "",
                                pass, sizeof(pass), WIFI_MAX_PROXY_PASS, false);
    }

    snprintf(out_preset->name, sizeof(out_preset->name), "%s", name);
    snprintf(out_preset->proxy_host, sizeof(out_preset->proxy_host), "%s", host);
    out_preset->proxy_enable = true;
    out_preset->proxy_port   = port;
    out_preset->proxy_auth   = has_auth;
    if (has_auth) {
        snprintf(out_preset->proxy_user, sizeof(out_preset->proxy_user), "%s", user);
        snprintf(out_preset->proxy_pass, sizeof(out_preset->proxy_pass), "%s", pass);
    }
    (void)st;
    return true;
}

/* ============================================================================
 * Dedicated 2-Tab Quick DNS & Proxy Switcher Screen (opened from [DNS/Proxy])
 * L/R or tab tap switches between DNS & Proxy; Left/Right selects slot scope.
 * ============================================================================ */
#define NT_TAB_DNS   0
#define NT_TAB_PROXY 1
#define NT_LIST_ROWS 6

static void draw_net_tools_screens(const UiMainState *st,
                                   int tab,
                                   int scope,
                                   int cursor,
                                   const DnsPresetList *dns_presets,
                                   const ProxyPresetList *proxy_presets) {
    const UiTheme *th = ui_c2d_theme();
    ui_c2d_frame_begin();

    /* Top screen */
    ui_c2d_scene_top(th->top_bg);
    draw_top_header_and_slots(st, scope);

    ui_c2d_draw_card(10, 112, 380, 122, th->card_bg, th->card_bd);
    ui_c2d_draw_line(18, 119, 364, UI_FONT_XS, th->text_info,
                     tab == NT_TAB_DNS ? TR(STR_DNS_HEADER_NOTE) : TR(STR_PROXY_HEADER_NOTE));

    if (tab == NT_TAB_DNS && dns_presets && dns_presets->count > 0 &&
        cursor >= 0 && cursor < (int)dns_presets->count) {
        const DnsPreset *dp = &dns_presets->items[cursor];
        char l1[96], l2[96];
        snprintf(l1, sizeof(l1), TR(STR_DNS_SELECTED_PRESET), dp->name);
        ui_c2d_draw_line(18, 139, 364, UI_FONT_SM, th->text_main, l1);
        if (dp->auto_dns) {
            snprintf(l2, sizeof(l2), "%s", TR(STR_DNS_DETAIL_AUTO));
        } else {
            char b1[16], b2[16];
            profiles_format_ipv4(dp->dns1, b1);
            profiles_format_ipv4(dp->dns2, b2);
            snprintf(l2, sizeof(l2), TR(STR_DNS_DETAIL_MANUAL), b1, b2);
        }
        ui_c2d_draw_line(18, 157, 364, UI_FONT_SM, th->text_ok, l2);
    } else if (tab == NT_TAB_PROXY && proxy_presets && proxy_presets->count > 0 &&
               cursor >= 0 && cursor < (int)proxy_presets->count) {
        const ProxyPreset *pp = &proxy_presets->items[cursor];
        char l1[96], l2[112];
        snprintf(l1, sizeof(l1), TR(STR_DNS_SELECTED_PRESET), pp->name);
        ui_c2d_draw_line(18, 139, 364, UI_FONT_SM, th->text_main, l1);
        if (!pp->proxy_enable) {
            snprintf(l2, sizeof(l2), "%s", TR(STR_PROXY_DETAIL_DIRECT));
        } else {
            snprintf(l2, sizeof(l2), TR(STR_PROXY_DETAIL_ADDR),
                     pp->proxy_host, (unsigned)pp->proxy_port,
                     pp->proxy_auth ? TR(STR_ED_VAL_PROXY_AUTH_ON) : TR(STR_ED_VAL_PROXY_AUTH_OFF));
        }
        ui_c2d_draw_line(18, 157, 364, UI_FONT_SM, th->text_ok, l2);
    }

    char scope_txt[96];
    if (scope == 3) {
        snprintf(scope_txt, sizeof(scope_txt), "%s", TR(STR_DNS_SCOPE_ALL));
    } else {
        snprintf(scope_txt, sizeof(scope_txt), TR(STR_DNS_SCOPE_ONE), scope + 1);
    }
    ui_c2d_draw_line(18, 177, 364, UI_FONT_SM, th->text_warn, scope_txt);

    draw_top_log_line();

    /* Bottom screen: 2 tabs + 6-row preset list + Add/Back */
    ui_c2d_scene_bottom(th->bot_bg);

    const char *nt_tabs[2] = { TR(STR_NET_TAB_DNS), TR(STR_NET_TAB_PROXY) };
    for (int t = 0; t < 2; t++) {
        float tx = 8.0f + t * 154.0f;
        bool act = (t == tab);
        ui_c2d_draw_card(tx, 6, 150, 22,
                         act ? th->blue_bg : th->btn_bg,
                         act ? th->blue_bd : th->btn_bd);
        ui_c2d_draw_centered(tx, 6, 150, 22, UI_FONT_SM,
                             act ? th->badge_text : th->text_sub, nt_tabs[t]);
    }

    ui_c2d_draw_card(8, 32, 304, 148, th->card_bg, th->card_bd);

    int total = (tab == NT_TAB_DNS)
                    ? (dns_presets ? (int)dns_presets->count : 0)
                    : (proxy_presets ? (int)proxy_presets->count : 0);
    int start = calc_scroll_start(cursor, total, NT_LIST_ROWS);
    for (int r = 0; r < NT_LIST_ROWS; r++) {
        int idx = start + r;
        if (idx >= total) break;
        float y = 36.0f + r * 23.0f;
        bool sel = (idx == cursor);

        if (sel) {
            ui_c2d_fill_rect(12, y, 296, 22, th->blue_bg);
            ui_c2d_fill_rect(12, y, 3, 22, th->blue_bd);
        } else if (r & 1) {
            ui_c2d_fill_rect(12, y, 296, 22, th->card_alt);
        }

        const char *name = "";
        char right_info[64] = {0};
        if (tab == NT_TAB_DNS) {
            const DnsPreset *dp = &dns_presets->items[idx];
            name = dp->name;
            if (dp->auto_dns) {
                snprintf(right_info, sizeof(right_info), "%s", TR(STR_VAL_AUTO));
            } else {
                char d1[16];
                profiles_format_ipv4(dp->dns1, d1);
                snprintf(right_info, sizeof(right_info), "%s", d1);
            }
        } else {
            const ProxyPreset *pp = &proxy_presets->items[idx];
            name = pp->name;
            if (!pp->proxy_enable) {
                snprintf(right_info, sizeof(right_info), "%s", TR(STR_VAL_OFF));
            } else {
                snprintf(right_info, sizeof(right_info), "%s:%u", pp->proxy_host, (unsigned)pp->proxy_port);
            }
        }

        float iw = ui_c2d_measure_text(right_info, UI_FONT_XS);
        if (iw > 120.0f) iw = 120.0f;
        ui_c2d_draw_line(18, y + 4, 296.0f - iw - 14.0f, UI_FONT_SM,
                         sel ? th->row_sel_text : th->text_main, name);
        ui_c2d_draw_line(302.0f - iw, y + 5, iw + 2.0f, UI_FONT_XS,
                         sel ? th->row_sel_text : th->text_ok, right_info);
    }

    ui_c2d_draw_card(8, 186, 148, 28, th->blue_bg, th->blue_bd);
    ui_c2d_draw_centered(8, 186, 148, 28, UI_FONT_SM, th->badge_text,
                         tab == NT_TAB_DNS ? TR(STR_BTN_DNS_ADD) : TR(STR_BTN_PROXY_ADD));

    ui_c2d_draw_card(164, 186, 148, 28, th->btn_bg, th->btn_bd);
    ui_c2d_draw_centered(164, 186, 148, 28, UI_FONT_SM, th->btn_text, TR(STR_BTN_BACK_MAIN));

    ui_c2d_draw_centered(2, 219, 316, 17, UI_FONT_XS, th->text_muted, TR(STR_LEGEND_NET_TOOLS));

    ui_c2d_frame_end();
}

void ui_run_net_tools_screen(UiMainState *st,
                             DnsPresetList *dns_presets,
                             ProxyPresetList *proxy_presets,
                             int initial_scope,
                             UiDnsDispatchFn dispatch,
                             void *user_ctx) {
    int tab   = NT_TAB_DNS;
    int scope = (initial_scope >= 0 && initial_scope <= 3) ? initial_scope : 3;
    int cursors[2] = { 0, 0 };

    while (aptMainLoop()) {
        int count = (tab == NT_TAB_DNS)
                        ? (dns_presets ? (int)dns_presets->count : 0)
                        : (proxy_presets ? (int)proxy_presets->count : 0);
        if (count > 0 && cursors[tab] >= count) cursors[tab] = count - 1;
        if (cursors[tab] < 0) cursors[tab] = 0;

        draw_net_tools_screens(st, tab, scope, cursors[tab], dns_presets, proxy_presets);

        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.py >= 6 && tp.py <= 28) {
                if (tp.px >= 8 && tp.px <= 158)        tab = NT_TAB_DNS;
                else if (tp.px >= 162 && tp.px <= 312) tab = NT_TAB_PROXY;
            } else if (tp.px >= 12 && tp.px <= 308 && tp.py >= 36 && tp.py < 36 + NT_LIST_ROWS * 23 &&
                       count > 0) {
                int start = calc_scroll_start(cursors[tab], count, NT_LIST_ROWS);
                int tapped = start + (tp.py - 36) / 23;
                if (tapped >= 0 && tapped < count) {
                    if (tapped == cursors[tab]) kDown |= KEY_A;
                    else cursors[tab] = tapped;
                }
            } else if (tp.py >= 186 && tp.py <= 214) {
                if (tp.px >= 8 && tp.px <= 156)        kDown |= KEY_X;
                else if (tp.px >= 164 && tp.px <= 312) kDown |= KEY_B;
            }
        }

        if (kDown & KEY_B) break;
        if (kDown & (KEY_L | KEY_R)) {
            tab = (tab == NT_TAB_DNS) ? NT_TAB_PROXY : NT_TAB_DNS;
            continue;
        }

        if (kDown & KEY_LEFT) {
            scope = (scope + 3) % 4;
        } else if (kDown & KEY_RIGHT) {
            scope = (scope + 1) % 4;
        } else if (count > 0) {
            if (kDown & KEY_UP) {
                cursors[tab] = (cursors[tab] + count - 1) % count;
            } else if (kDown & KEY_DOWN) {
                cursors[tab] = (cursors[tab] + 1) % count;
            }
        }

        if (dispatch) {
            if ((kDown & KEY_A) && count > 0) {
                dispatch(tab == NT_TAB_DNS ? UI_DNS_APPLY : UI_PROXY_APPLY, scope, cursors[tab], user_ctx);
            } else if (kDown & KEY_X) {
                dispatch(tab == NT_TAB_DNS ? UI_DNS_ADD : UI_PROXY_ADD, scope, cursors[tab], user_ctx);
                int new_cnt = (tab == NT_TAB_DNS)
                                  ? (dns_presets ? (int)dns_presets->count : 0)
                                  : (proxy_presets ? (int)proxy_presets->count : 0);
                if (new_cnt > 0) cursors[tab] = new_cnt - 1;
            } else if ((kDown & KEY_SELECT) && count > 0) {
                dispatch(tab == NT_TAB_DNS ? UI_DNS_DEL : UI_PROXY_DEL, scope, cursors[tab], user_ctx);
            }
        }
    }
}

/* ============================================================================
 * 3-Tab Detailed Profile Editor (Basic / IP&DNS / Proxy&MTU)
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
    const UiTheme *th = ui_c2d_theme();
    ui_c2d_frame_begin();

    /* Top screen */
    ui_c2d_scene_top(th->top_bg);
    ui_c2d_fill_rect(0, 0, 400, 24, th->header_bg);
    const char *hdr_title = (custom_title && custom_title[0])
                                ? custom_title
                                : (is_edit ? TR(STR_ED_TITLE_EDIT) : TR(STR_ED_TITLE_NEW));
    ui_c2d_draw_line(10, 5, 286, UI_FONT_SM, th->header_text, hdr_title);
    ui_c2d_draw_topbar_status(s_mcu_ready);

    ui_c2d_draw_card(10, 30, 380, 134, th->card_bg, th->card_bd);

    char line[144];
    snprintf(line, sizeof(line), "SSID: %s  (%u/32B)",
             p->ssid_len > 0 ? (const char *)p->ssid : TR(STR_VAL_REQUIRED_UTF8), (unsigned)p->ssid_len);
    ui_c2d_draw_line(18, 36, 254, UI_FONT_SM, p->ssid_len > 0 ? th->text_main : th->text_warn, line);

    char meta[48];
    snprintf(meta, sizeof(meta), TR(STR_ED_TOP_SVC), cfg_svc ? cfg_svc : "-");
    ui_c2d_draw_line(274, 36, 110, UI_FONT_XS, th->text_muted, meta);

    const char *ed_pw_disp = (p->security == WIFI_SEC_OPEN)
                                 ? TR(STR_VAL_OPEN_NO_PASS)
                                 : (p->password[0]
                                        ? p->password
                                        : ((wifi_security_is_wpa(p->security) && p->has_pmk)
                                               ? TR(STR_VAL_WPS_PMK) : TR(STR_VAL_EMPTY)));
    snprintf(line, sizeof(line), TR(STR_DETAIL_SEC_PASS),
             wifi_security_short_name(p->security), ed_pw_disp);
    ui_c2d_draw_line(18, 55, 364, UI_FONT_SM, th->text_warn, line);

    if (p->ssid_len > 0 && profiles_has_non_ascii(p->ssid, p->ssid_len)) {
        char hex[96];
        format_hex_preview(p->ssid, p->ssid_len, hex, sizeof(hex));
        snprintf(line, sizeof(line), TR(STR_ED_TOP_UTF8_HEX), hex);
        ui_c2d_draw_line(18, 73, 364, UI_FONT_XS, th->text_cyan, line);
    } else {
        ui_c2d_draw_line(18, 73, 364, UI_FONT_XS, th->text_muted, TR(STR_ED_TOP_ASCII_HINT));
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
    ui_c2d_draw_line(18, 91, 364, UI_FONT_SM, th->text_info, line);

    if (!p->dhcp) {
        snprintf(line, sizeof(line), "DNS: %s%s%s",
                 p->auto_dns ? TR(STR_VAL_AUTO) : d1_s,
                 p->auto_dns ? "" : " / ",
                 p->auto_dns ? "" : d2_s);
        ui_c2d_draw_line(18, 108, 364, UI_FONT_SM, th->text_sub, line);
    }

    if (p->proxy_enable) {
        snprintf(line, sizeof(line), TR(STR_ED_TOP_PROXY_ON),
                 p->proxy_host[0] ? p->proxy_host : TR(STR_VAL_UNSET),
                 (unsigned)p->proxy_port,
                 p->proxy_auth ? (p->proxy_user[0] ? p->proxy_user : TR(STR_VAL_ON)) : TR(STR_VAL_OFF),
                 (unsigned)p->mtu);
        ui_c2d_draw_line(18, p->dhcp ? 110 : 125, 364, UI_FONT_SM, th->text_warn, line);
    } else {
        snprintf(line, sizeof(line), TR(STR_ED_TOP_PROXY_OFF), (unsigned)p->mtu);
        ui_c2d_draw_line(18, p->dhcp ? 110 : 125, 364, UI_FONT_SM, th->text_muted, line);
    }

    ui_c2d_draw_line(18, 143, 364, UI_FONT_XS, th->text_ok, TR(STR_ED_TOP_SAVE_HINT));

    bool warn_5g = profiles_ssid_looks_5ghz(p->ssid, p->ssid_len);
    ui_c2d_draw_card(10, 170, 380, 62, th->card_bg,
                     (err_msg && err_msg[0]) ? th->red_bd : (warn_5g ? th->amber_bd : th->card_bd));
    if (err_msg && err_msg[0] != '\0') {
        ui_c2d_draw_line(18, 176, 364, UI_FONT_SM, th->text_err, TR(STR_ED_ERR_HEADER));
        ui_c2d_draw_text_wrapped(18, 194, 364, UI_FONT_XS, 15.0f, th->text_warn, err_msg);
    } else if (warn_5g) {
        ui_c2d_draw_line(18, 176, 364, UI_FONT_SM, th->text_warn, TR(STR_ED_WARN_5GHZ));
        ui_c2d_draw_text_wrapped(18, 194, 364, UI_FONT_XS, 15.0f, th->text_sub, TR(STR_ED_HELP_TEXT));
    } else {
        ui_c2d_draw_text_wrapped(18, 176, 364, UI_FONT_XS, 16.0f, th->text_sub, TR(STR_ED_HELP_TEXT));
    }

    /* Bottom screen: 3 tabs + scrollable items + Save/Cancel */
    ui_c2d_scene_bottom(th->bot_bg);

    const char *tabs[3] = { TR(STR_ED_TAB_BASIC), TR(STR_ED_TAB_NET), TR(STR_ED_TAB_PROXY) };
    for (int t = 0; t < 3; t++) {
        float tx = 8.0f + t * 103.0f;
        bool act = (t == tab);
        ui_c2d_draw_card(tx, 6, 98, 22,
                         act ? th->blue_bg : th->btn_bg,
                         act ? th->blue_bd : th->btn_bd);
        ui_c2d_draw_centered(tx, 6, 98, 22, UI_FONT_SM,
                             act ? th->badge_text : th->text_sub, tabs[t]);
    }

    ui_c2d_draw_card(8, 32, 304, 150, th->card_bg, th->card_bd);

    int cnt   = ed_tab_count(tab);
    int start = calc_scroll_start(cursor, cnt, ED_VIS_ROWS);

    for (int r = 0; r < ED_VIS_ROWS; r++) {
        int idx = start + r;
        if (idx >= cnt) break;
        float y = 37.0f + r * 23.0f;
        bool is_cur = (idx == cursor);

        if (is_cur) {
            ui_c2d_fill_rect(12, y, 296, 21, th->blue_bg);
            ui_c2d_fill_rect(12, y, 3, 21, th->blue_bd);
        } else if (r & 1) {
            ui_c2d_fill_rect(12, y, 296, 21, th->card_alt);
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
                    } else if (p->password[0]) {
                        snprintf(val, sizeof(val), "%s", p->password);
                    } else if (wifi_security_is_wpa(p->security) && p->has_pmk) {
                        snprintf(val, sizeof(val), "%s", TR(STR_VAL_WPS_PMK));
                    } else {
                        snprintf(val, sizeof(val), "%s", TR(STR_VAL_TAP_INPUT_PASS));
                    }
                    break;
            }
        } else if (tab == ED_TAB_NET) {
            switch (idx) {
                case 0: lbl = TR(STR_ED_LBL_IP_MODE);   snprintf(val, sizeof(val), "< %s >", p->dhcp ? TR(STR_VAL_DHCP_AUTO) : TR(STR_VAL_STATIC_IP)); break;
                case 1: lbl = TR(STR_ED_LBL_STATIC_IP); snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP>" : ip_s); dimmed = p->dhcp; break;
                case 2: lbl = TR(STR_ED_LBL_SUBNET);    snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP>" : sub_s); dimmed = p->dhcp; break;
                case 3: lbl = TR(STR_ED_LBL_GATEWAY);   snprintf(val, sizeof(val), "%s", p->dhcp ? "<DHCP>" : gw_s); dimmed = p->dhcp; break;
                case 4: lbl = TR(STR_ED_LBL_DNS_MODE);  snprintf(val, sizeof(val), "< %s >", p->auto_dns ? TR(STR_VAL_AUTO_OBTAIN) : TR(STR_VAL_MANUAL_SET)); break;
                case 5: lbl = TR(STR_ED_LBL_DNS1);      snprintf(val, sizeof(val), "%s", p->auto_dns ? TR(STR_VAL_AUTO_BRACKET) : d1_s); dimmed = p->auto_dns; break;
                case 6: lbl = TR(STR_ED_LBL_DNS2);      snprintf(val, sizeof(val), "%s", p->auto_dns ? TR(STR_VAL_AUTO_BRACKET) : d2_s); dimmed = p->auto_dns; break;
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

        ui_c2d_draw_line(18, y + 3, 78, UI_FONT_SM,
                         is_cur ? th->row_sel_text : th->text_sub, lbl);
        ui_c2d_draw_line(100, y + 3, 202, UI_FONT_SM,
                         is_cur ? th->row_sel_text : (dimmed ? th->text_muted : th->text_ok), val);
    }

    ui_c2d_draw_card(8, 188, 148, 28, th->green_bg, th->green_bd);
    ui_c2d_draw_centered(8, 188, 148, 28, UI_FONT_SM, th->badge_text, TR(STR_BTN_SAVE_START));

    ui_c2d_draw_card(164, 188, 148, 28, th->btn_bg, th->btn_bd);
    ui_c2d_draw_centered(164, 188, 148, 28, UI_FONT_SM, th->btn_text, TR(STR_BTN_CANCEL_BACK));

    ui_c2d_draw_centered(4, 219, 312, 17, UI_FONT_XS, th->text_muted, TR(STR_LEGEND_EDITOR));

    ui_c2d_frame_end();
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

    while (aptMainLoop()) {
        int cnt = ed_tab_count(tab);
        if (cursor >= cnt) cursor = cnt - 1;

        draw_editor_screens(&draft, tab, cursor, dns_pick, dns_presets,
                            is_edit, custom_title, cfg_svc, err_msg);

        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.py >= 6 && tp.py <= 28) {
                for (int t = 0; t < 3; t++) {
                    int tx = 8 + t * 103;
                    if (tp.px >= tx && tp.px <= tx + 98) {
                        tab = t; cursor = 0;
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
                    else cursor = tapped;
                }
            }
        }

        if (kDown & KEY_L) { tab = (tab + 2) % 3; cursor = 0; continue; }
        if (kDown & KEY_R) { tab = (tab + 1) % 3; cursor = 0; continue; }
        if (kDown & KEY_B) return false;

        if (kDown & KEY_UP) {
            cursor = (cursor + cnt - 1) % cnt;
        } else if (kDown & KEY_DOWN) {
            cursor = (cursor + 1) % cnt;
        } else if (kDown & (KEY_LEFT | KEY_RIGHT)) {
            int dir = (kDown & KEY_RIGHT) ? 1 : -1;
            if (tab == ED_TAB_BASIC && cursor == 1) {
                draft.security = (dir > 0) ? wifi_security_next_ui(draft.security)
                                           : wifi_security_prev_ui(draft.security);
            } else if (tab == ED_TAB_NET) {
                if (cursor == 0) {
                    draft.dhcp = !draft.dhcp;
                    if (!draft.dhcp && profiles_ipv4_is_zero(draft.subnet)) {
                        profiles_parse_ipv4("255.255.255.0", draft.subnet);
                    }
                } else if (cursor == 4) {
                    draft.auto_dns = !draft.auto_dns;
                } else if (cursor == 7 && dns_presets && dns_presets->count > 0) {
                    int n = (int)dns_presets->count;
                    dns_pick = (dns_pick + dir + n) % n;
                }
            } else if (tab == ED_TAB_PROXY) {
                if (cursor == 0) draft.proxy_enable = !draft.proxy_enable;
                else if (cursor == 3 && draft.proxy_enable) draft.proxy_auth = !draft.proxy_auth;
                else if (cursor == 6) cycle_mtu(&draft, dir);
            }
        } else if (kDown & KEY_START) {
            if (profiles_validate(&draft, err_msg, sizeof(err_msg))) {
                *profile = draft;
                return true;
            }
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
                            if (len > 0) {
                                draft.has_pmk = false;
                                memset(draft.pmk, 0, sizeof(draft.pmk));
                            }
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
        }
    }

    return false;
}

/* ============================================================================
 * Dedicated Settings Screen (Language / Theme / Auto Probe / Font / Web / Backups)
 * Scrollable 6-row viewport so future settings fit comfortably.
 * ============================================================================ */
#define SET_ROW_LANG   0
#define SET_ROW_THEME  1
#define SET_ROW_PROBE  2
#define SET_ROW_FONT   3
#define SET_ROW_WEB    4
#define SET_ROW_BAK0   5
#define SET_ROW_BAK1   6
#define SET_ROW_BAK2   7
#define SET_ROW_COUNT  8
#define SET_VIS_ROWS   6
#define SET_ROW_STEP   24

typedef struct {
    bool exists;
    bool occupied;
    char ssid[WIFI_MAX_SSID_LEN + 1];
} BackupInfo;

static void load_backup_infos(BackupInfo info[WIFI_SLOT_COUNT]) {
    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        memset(&info[i], 0, sizeof(info[i]));
        info[i].exists = wifi_slot_peek_backup(i, &info[i].occupied, info[i].ssid, sizeof(info[i].ssid));
    }
}

static const char *font_source_full_label(void) {
    int src = ui_c2d_font_source();
    if (src == 0) return TR(STR_SET_FONT_SRC_SD_FULL);
    if (src == 1) return TR(STR_SET_FONT_SRC_ROM_FULL);
    return TR(STR_SET_FONT_SRC_SYS_FULL);
}

static void draw_settings_screens(const UiMainState *st,
                                  int cursor,
                                  const char lang_opts[][CTR_I18N_CODE_MAX],
                                  size_t lang_count,
                                  const BackupInfo bak[WIFI_SLOT_COUNT]) {
    const UiTheme *th = ui_c2d_theme();
    ui_c2d_frame_begin();

    /* Top screen: Header + Contextual Diagnostics Card + 4-Line Log Card */
    ui_c2d_scene_top(th->top_bg);
    draw_top_header_bar(st);

    ui_c2d_draw_card(10, 30, 380, 114, th->card_bg, th->card_bd);
    ui_c2d_fill_rect(11, 31, 378, 22, th->card_hdr_bg);
    ui_c2d_draw_line(18, 35, 364, UI_FONT_SM, th->text_info, TR(STR_SET_TITLE));

    char l1[128] = {0}, l2[128] = {0}, l3[128] = {0};
    if (cursor == SET_ROW_LANG) {
        char pref_buf[CTR_I18N_CODE_MAX];
        const char *pref_lbl = app_i18n_option_label(app_i18n_current_pref(), pref_buf, sizeof(pref_buf));
        snprintf(l1, sizeof(l1), TR(STR_SET_INFO_LANG_1), pref_lbl, ctr_i18n_active_code());
        snprintf(l2, sizeof(l2), TR(STR_SET_INFO_LANG_2), (unsigned)(lang_count > 0 ? lang_count - 1 : 0));
        snprintf(l3, sizeof(l3), "%s", TR(STR_SET_INFO_LANG_3));
    } else if (cursor == SET_ROW_THEME) {
        const char *th_lbl = TR(ui_c2d_get_theme() == UI_THEME_LIGHT ? STR_THEME_LIGHT : STR_THEME_DARK);
        snprintf(l1, sizeof(l1), TR(STR_SET_INFO_THEME_1), th_lbl);
        snprintf(l2, sizeof(l2), "%s", TR(STR_SET_INFO_THEME_2));
        snprintf(l3, sizeof(l3), "%s", TR(STR_SET_INFO_THEME_3));
    } else if (cursor == SET_ROW_PROBE) {
        bool ap = app_settings_get_auto_probe();
        snprintf(l1, sizeof(l1), TR(STR_SET_INFO_PROBE_1), ap ? TR(STR_VAL_ENABLED) : TR(STR_VAL_DISABLED));
        snprintf(l2, sizeof(l2), "%s", TR(STR_SET_INFO_PROBE_2));
        snprintf(l3, sizeof(l3), "%s", TR(STR_SET_INFO_PROBE_3));
    } else if (cursor == SET_ROW_FONT) {
        bool ok = ui_c2d_font_supports_active();
        snprintf(l1, sizeof(l1), TR(STR_SET_INFO_FONT_1), font_source_full_label());
        snprintf(l2, sizeof(l2), TR(STR_SET_INFO_FONT_2),
                 ctr_i18n_active_code(), ok ? TR(STR_SET_FONT_OK) : TR(STR_SET_FONT_FALLBACK));
        snprintf(l3, sizeof(l3), "%s", TR(STR_SET_INFO_FONT_3));
    } else if (cursor == SET_ROW_WEB) {
        snprintf(l1, sizeof(l1), "%s", TR(STR_SET_INFO_WEB_1));
        snprintf(l2, sizeof(l2), "%s", TR(STR_SET_INFO_WEB_2));
        snprintf(l3, sizeof(l3), "%s", TR(STR_SET_INFO_WEB_3));
    } else {
        int slot = cursor - SET_ROW_BAK0;
        const WifiProfile *cur = (st && slot >= 0 && slot < WIFI_SLOT_COUNT) ? st->cards[slot] : NULL;
        const char *cur_name = cur ? (const char *)cur->ssid : TR(STR_SET_BAK_EMPTY);
        const char *bak_name = !bak[slot].exists
                                   ? TR(STR_SET_BAK_MISSING)
                                   : (bak[slot].occupied ? bak[slot].ssid : TR(STR_SET_BAK_EMPTY));
        snprintf(l1, sizeof(l1), TR(STR_SET_INFO_BAK_CUR), slot + 1, cur_name);
        snprintf(l2, sizeof(l2), TR(STR_SET_INFO_BAK_FILE), bak_name);
        snprintf(l3, sizeof(l3), "%s", TR(STR_SET_INFO_BAK_HINT));
    }

    ui_c2d_draw_line(18, 60, 364, UI_FONT_SM, th->text_main, l1);
    ui_c2d_draw_line(18, 84, 364, UI_FONT_SM, th->text_ok, l2);
    ui_c2d_draw_line(18, 110, 364, UI_FONT_XS, th->text_muted, l3);

    draw_top_log_card(10, 150, 380, 84, 4);

    /* Bottom screen: Scrollable Settings Card (6 visible rows + scrollbar) */
    ui_c2d_scene_bottom(th->bot_bg);
    ui_c2d_draw_card(8, 6, 304, 174, th->card_bg, th->card_bd);
    ui_c2d_fill_rect(9, 7, 302, 19, th->card_hdr_bg);
    ui_c2d_fill_rect(9, 26, 302, 1, th->card_bd);
    ui_c2d_draw_line(14, 9, 290, UI_FONT_XS, th->text_info, TR(STR_SET_TITLE));

    int start = calc_scroll_start(cursor, SET_ROW_COUNT, SET_VIS_ROWS);
    float row_w = 290.0f;

    for (int vis = 0; vis < SET_VIS_ROWS; vis++) {
        int r = start + vis;
        if (r >= SET_ROW_COUNT) break;
        float y = 29.0f + vis * (float)SET_ROW_STEP;
        bool is_cur = (r == cursor);

        if (is_cur) {
            ui_c2d_fill_rect(12, y, row_w, 23, th->blue_bg);
            ui_c2d_fill_rect(12, y, 3, 23, th->blue_bd);
        } else if (vis & 1) {
            ui_c2d_fill_rect(12, y, row_w, 23, th->card_alt);
        }

        if (r == SET_ROW_BAK0 && vis > 0) {
            ui_c2d_fill_rect(12, y - 1, row_w, 1, th->card_bd);
        }

        char lbl[48] = {0};
        char val[96] = {0};
        bool dimmed  = false;

        if (r == SET_ROW_LANG) {
            snprintf(lbl, sizeof(lbl), "%s", TR(STR_SET_LBL_LANG));
            char lb[CTR_I18N_CODE_MAX];
            const char *opt_lbl = app_i18n_option_label(app_i18n_current_pref(), lb, sizeof(lb));
            snprintf(val, sizeof(val), "< %s >", opt_lbl);
        } else if (r == SET_ROW_THEME) {
            snprintf(lbl, sizeof(lbl), "%s", TR(STR_SET_LBL_THEME));
            snprintf(val, sizeof(val), "< %s >",
                     TR(ui_c2d_get_theme() == UI_THEME_LIGHT ? STR_THEME_LIGHT : STR_THEME_DARK));
        } else if (r == SET_ROW_PROBE) {
            snprintf(lbl, sizeof(lbl), "%s", TR(STR_SET_LBL_AUTO_PROBE));
            snprintf(val, sizeof(val), "< %s >",
                     app_settings_get_auto_probe() ? TR(STR_VAL_ENABLED) : TR(STR_VAL_DISABLED));
        } else if (r == SET_ROW_FONT) {
            snprintf(lbl, sizeof(lbl), "%s", TR(STR_SET_LBL_FONT));
            snprintf(val, sizeof(val), "%s · %s",
                     ui_c2d_font_source_label(),
                     ui_c2d_font_supports_active() ? TR(STR_SET_FONT_OK) : TR(STR_SET_FONT_FALLBACK));
        } else if (r == SET_ROW_WEB) {
            snprintf(lbl, sizeof(lbl), "%s", TR(STR_SET_LBL_WEB_CFG));
            snprintf(val, sizeof(val), "%s", TR(STR_SET_VAL_WEB_START));
        } else {
            int slot = r - SET_ROW_BAK0;
            snprintf(lbl, sizeof(lbl), TR(STR_SET_LBL_BACKUP_SLOT), slot + 1);
            if (!bak[slot].exists) {
                snprintf(val, sizeof(val), "%s", TR(STR_SET_BAK_MISSING));
                dimmed = true;
            } else if (!bak[slot].occupied) {
                snprintf(val, sizeof(val), "%s", TR(STR_SET_BAK_EMPTY));
                dimmed = true;
            } else {
                snprintf(val, sizeof(val), "%s", bak[slot].ssid);
            }
        }

        ui_c2d_draw_line(18, y + 4, 102, UI_FONT_SM,
                         is_cur ? th->row_sel_text : th->text_sub, lbl);
        ui_c2d_draw_line(124, y + 4, 174, UI_FONT_SM,
                         is_cur ? th->row_sel_text : (dimmed ? th->text_muted : th->text_ok), val);
    }

    /* Scrollbar for Settings card */
    {
        float track_x = 305.0f, track_y = 29.0f, track_h = 144.0f;
        ui_c2d_fill_rect(track_x, track_y, 3, track_h, th->scroll_track);
        float thumb_h = (track_h * SET_VIS_ROWS) / (float)SET_ROW_COUNT;
        if (thumb_h < 18.0f) thumb_h = 18.0f;
        float thumb_y = track_y + ((track_h - thumb_h) * (float)start) / (float)(SET_ROW_COUNT - SET_VIS_ROWS);
        ui_c2d_fill_rect(track_x, thumb_y, 3, thumb_h, th->scroll_thumb);
    }

    bool on_bak = (cursor >= SET_ROW_BAK0);
    const char *act_lbl = on_bak
                              ? TR(STR_BTN_SET_RESTORE)
                              : (cursor == SET_ROW_FONT ? TR(STR_BTN_SET_RELOAD)
                                                        : (cursor == SET_ROW_WEB ? TR(STR_BTN_SET_OPEN)
                                                                                 : TR(STR_BTN_SET_SWITCH)));
    u32 act_bg = on_bak ? th->amber_bg : (cursor == SET_ROW_WEB ? th->teal_bg : th->blue_bg);
    u32 act_bd = on_bak ? th->amber_bd : (cursor == SET_ROW_WEB ? th->teal_bd : th->blue_bd);

    ui_c2d_draw_card(8, 186, 148, 28, act_bg, act_bd);
    ui_c2d_draw_centered(8, 186, 148, 28, UI_FONT_SM, th->badge_text, act_lbl);

    ui_c2d_draw_card(164, 186, 148, 28, th->btn_bg, th->btn_bd);
    ui_c2d_draw_centered(164, 186, 148, 28, UI_FONT_SM, th->btn_text, TR(STR_BTN_BACK_MAIN));

    ui_c2d_draw_centered(2, 219, 316, 17, UI_FONT_XS, th->text_muted,
                         on_bak ? TR(STR_LEGEND_SET_BAK) : TR(STR_LEGEND_SET_MAIN));

    (void)lang_opts;
    ui_c2d_frame_end();
}

void ui_run_settings_screen(UiMainState *st,
                            UiSettingsDispatchFn dispatch,
                            void *user_ctx) {
    char lang_opts[APP_I18N_MAX_OPTIONS][CTR_I18N_CODE_MAX];
    size_t lang_count = app_i18n_get_options(lang_opts, APP_I18N_MAX_OPTIONS);
    BackupInfo bak[WIFI_SLOT_COUNT];
    load_backup_infos(bak);

    int cursor = 0;

    while (aptMainLoop()) {
        draw_settings_screens(st, cursor, lang_opts, lang_count, bak);

        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.px >= 12 && tp.px <= 304 && tp.py >= 29 && tp.py < 29 + SET_VIS_ROWS * SET_ROW_STEP) {
                int start = calc_scroll_start(cursor, SET_ROW_COUNT, SET_VIS_ROWS);
                int tapped = start + (tp.py - 29) / SET_ROW_STEP;
                if (tapped >= 0 && tapped < SET_ROW_COUNT) {
                    if (tapped == cursor) kDown |= KEY_A;
                    else cursor = tapped;
                }
            } else if (tp.py >= 186 && tp.py <= 214) {
                if (tp.px >= 8 && tp.px <= 156)        kDown |= KEY_A;
                else if (tp.px >= 164 && tp.px <= 312) kDown |= KEY_B;
            }
        }

        if (kDown & KEY_B) break;

        if (kDown & KEY_UP) {
            cursor = (cursor + SET_ROW_COUNT - 1) % SET_ROW_COUNT;
        } else if (kDown & KEY_DOWN) {
            cursor = (cursor + 1) % SET_ROW_COUNT;
        } else if (dispatch) {
            int dir = (kDown & KEY_LEFT) ? -1 : ((kDown & (KEY_RIGHT | KEY_A)) ? 1 : 0);
            if (cursor == SET_ROW_LANG && dir != 0 && lang_count > 0) {
                size_t cur = 0;
                const char *pref = app_i18n_current_pref();
                for (size_t i = 0; i < lang_count; i++) {
                    if (strcasecmp(lang_opts[i], pref) == 0) { cur = i; break; }
                }
                size_t next = (cur + lang_count + (size_t)(dir > 0 ? 1 : -1)) % lang_count;
                dispatch(UI_SET_LANG, 0, lang_opts[next], st, user_ctx);
                lang_count = app_i18n_get_options(lang_opts, APP_I18N_MAX_OPTIONS);
            } else if (cursor == SET_ROW_THEME && dir != 0) {
                int next_th = (ui_c2d_get_theme() == UI_THEME_DARK) ? 1 : 0;
                dispatch(UI_SET_THEME, next_th, NULL, st, user_ctx);
            } else if (cursor == SET_ROW_PROBE && dir != 0) {
                int next_ap = app_settings_get_auto_probe() ? 0 : 1;
                dispatch(UI_SET_AUTO_PROBE, next_ap, NULL, st, user_ctx);
            } else if (cursor == SET_ROW_FONT && (kDown & KEY_A)) {
                dispatch(UI_SET_RELOAD_FONT, 0, NULL, st, user_ctx);
            } else if (cursor == SET_ROW_WEB && (kDown & KEY_A)) {
                dispatch(UI_SET_WEB_CFG, 0, NULL, st, user_ctx);
                load_backup_infos(bak);
            } else if (cursor >= SET_ROW_BAK0) {
                int slot = cursor - SET_ROW_BAK0;
                if (kDown & KEY_A) {
                    dispatch(UI_SET_RESTORE_SLOT, slot, NULL, st, user_ctx);
                    load_backup_infos(bak);
                } else if (kDown & KEY_X) {
                    dispatch(UI_SET_BACKUP_SLOT, slot, NULL, st, user_ctx);
                    load_backup_infos(bak);
                }
            }
        }
    }
}
