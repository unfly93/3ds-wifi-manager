#include "ui.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define TOP_COLS         50
#define BOT_COLS         40
#define LIST_VISIBLE_ROW 18
#define LOG_CAP          8
#define LOG_LINE_LEN     39

typedef struct {
    UiLogLevel level;
    char       text[LOG_LINE_LEN + 1];
} UiLogEntry;

static PrintConsole s_top_console;
static PrintConsole s_bot_console;
static UiLogEntry   s_logs[LOG_CAP];
static int          s_log_count = 0;

/* ANSI color escapes supported by libctru PrintConsole */
#define C_RESET   "\x1b[0m"
#define C_BOLD    "\x1b[1m"
#define C_RED     "\x1b[31m"
#define C_GREEN   "\x1b[32m"
#define C_YELLOW  "\x1b[33m"
#define C_BLUE    "\x1b[34m"
#define C_CYAN    "\x1b[36m"
#define C_WHITE   "\x1b[37m"
#define C_HDR     "\x1b[44;37m"
#define C_SEL     "\x1b[46;30m"

void ui_init(void) {
    consoleInit(GFX_TOP, &s_top_console);
    consoleInit(GFX_BOTTOM, &s_bot_console);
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

void ui_format_console_utf8(const uint8_t *utf8, size_t len, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    if (!utf8 || len == 0) {
        snprintf(out, out_sz, "<empty>");
        return;
    }

    size_t pos = 0;
    bool had_non_ascii = false;
    for (size_t i = 0; i < len && pos + 1 < out_sz; ) {
        uint8_t c = utf8[i];
        if (c >= 0x20U && c < 0x7FU) {
            out[pos++] = (char)c;
            i++;
        } else if (c >= 0x80U) {
            had_non_ascii = true;
            /* Advance over one full UTF-8 codepoint and show a safe placeholder. */
            size_t step = 1;
            if ((c & 0xE0U) == 0xC0U)      step = 2;
            else if ((c & 0xF0U) == 0xE0U) step = 3;
            else if ((c & 0xF8U) == 0xF0U) step = 4;
            i += (i + step <= len) ? step : 1;
            out[pos++] = '*';
        } else {
            out[pos++] = '?';
            i++;
        }
    }
    out[pos] = '\0';

    if (had_non_ascii && pos + 8 < out_sz) {
        snprintf(out + pos, out_sz - pos, " [UTF8]");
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

static void print_hr(int cols) {
    for (int i = 0; i < cols; i++) putchar('-');
}

static const char *log_color(UiLogLevel lvl) {
    switch (lvl) {
        case UI_LOG_OK:   return C_GREEN;
        case UI_LOG_WARN: return C_YELLOW;
        case UI_LOG_ERR:  return C_RED;
        default:          return C_CYAN;
    }
}

static void render_top(const WifiProfileList *list,
                       int selected,
                       const WifiConnectReport *net,
                       const char *cfg_svc,
                       bool backup_exists,
                       const char *busy_banner) {
    consoleSelect(&s_top_console);
    consoleClear();

    /* Row 0: Title bar */
    printf(C_HDR " 3DS Wi-Fi Manager v1.0 | Slot3  %-6s  BK:%-3s " C_RESET,
           cfg_svc ? cfg_svc : "none",
           backup_exists ? "YES" : "NO");

    /* Row 1-2: Live Wi-Fi status */
    if (net && net->connected) {
        char ssid_disp[28];
        ui_format_console_utf8((const uint8_t *)net->active_ssid,
                               net->active_ssid_len,
                               ssid_disp, sizeof(ssid_disp));
        const char *bars = (net->wifi_strength >= 3) ? "|||" :
                           (net->wifi_strength == 2) ? "||." : "|..";
        printf(C_GREEN " [ONLINE %s]" C_RESET " IP:%-15s\n", bars, net->ip_str);
        printf(" Active SSID: %-35.35s\n", ssid_disp);
    } else {
        printf(C_YELLOW " [OFFLINE]" C_RESET " IP:0.0.0.0   AC Status:%lu\n",
               net ? (unsigned long)net->ac_status : 0UL);
        if (net && net->last_error != 0) {
            printf(C_RED " Last Err: 0x%08lX (Detail: 0x%08lX)\n" C_RESET,
                   (unsigned long)net->last_error,
                   (unsigned long)net->detail_error);
        } else {
            printf(" Active SSID: <not connected>\n");
        }
    }

    print_hr(TOP_COLS);

    if (busy_banner && busy_banner[0] != '\0') {
        printf(C_YELLOW " >> %-45.45s\n" C_RESET, busy_banner);
    } else {
        printf(C_CYAN " Profiles on SD (%u) - Unlimited Slot 3 Library\n" C_RESET,
               list ? (unsigned)list->count : 0U);
    }

    if (!list || list->count == 0) {
        printf("\n  No Wi-Fi profiles found.\n");
        printf("  Press [X] to add a new profile (swkbd UTF-8)\n");
        printf("  or [Y] to import current Slot 3 from NAND.\n");
    } else {
        int total = (int)list->count;
        if (selected < 0) selected = 0;
        if (selected >= total) selected = total - 1;

        int start = 0;
        if (total > LIST_VISIBLE_ROW) {
            start = selected - (LIST_VISIBLE_ROW / 2);
            if (start < 0) start = 0;
            if (start + LIST_VISIBLE_ROW > total) start = total - LIST_VISIBLE_ROW;
        }
        int end = start + LIST_VISIBLE_ROW;
        if (end > total) end = total;

        for (int i = start; i < end; i++) {
            const WifiProfile *p = &list->items[i];
            char label[28];
            ui_format_console_utf8((const uint8_t *)p->name, strlen(p->name),
                                   label, sizeof(label));
            const char *utf_tag = profiles_has_non_ascii(p->ssid, p->ssid_len) ? "U8" : "  ";
            const char *ip_tag  = p->dhcp ? "DHCP" : "STAT";

            if (i == selected) {
                printf(C_SEL ">%02d %-24.24s %-9.9s %s %s " C_RESET "\n",
                       i + 1, label, wifi_security_short_name(p->security), utf_tag, ip_tag);
            } else {
                printf(" %02d %-24.24s %-9.9s %s %s\n",
                       i + 1, label, wifi_security_short_name(p->security), utf_tag, ip_tag);
            }
        }
    }

    /* Bottom status line on top screen */
    printf("\x1b[29;1H");
    print_hr(TOP_COLS);
    printf("\x1b[30;1H" C_CYAN " File: %s" C_RESET, WIFI_PROFILES_PATH);
}

static void render_bottom(const WifiProfileList *list, int selected) {
    consoleSelect(&s_bot_console);
    consoleClear();

    printf(C_HDR " Selected Profile Details               " C_RESET);

    if (list && list->count > 0 && selected >= 0 && selected < (int)list->count) {
        const WifiProfile *p = &list->items[selected];
        char name_disp[32];
        char ssid_disp[32];
        ui_format_console_utf8((const uint8_t *)p->name, strlen(p->name),
                               name_disp, sizeof(name_disp));
        ui_format_console_utf8(p->ssid, p->ssid_len, ssid_disp, sizeof(ssid_disp));

        printf(" Name: %-32.32s\n", name_disp);
        printf(" SSID: %-25.25s (%2uB)\n", ssid_disp, (unsigned)p->ssid_len);

        if (profiles_has_non_ascii(p->ssid, p->ssid_len)) {
            char hex_disp[34];
            format_hex_preview(p->ssid, p->ssid_len, hex_disp, sizeof(hex_disp));
            printf(C_CYAN " UTF8: %-32.32s\n" C_RESET, hex_disp);
        } else {
            printf(" Enc : %-16s MTU: %u\n",
                   wifi_security_to_string(p->security), (unsigned)p->mtu);
        }

        if (profiles_has_non_ascii(p->ssid, p->ssid_len)) {
            printf(" Enc : %-16s MTU: %u\n",
                   wifi_security_to_string(p->security), (unsigned)p->mtu);
        }

        size_t plen = strlen(p->password);
        if (p->security == WIFI_SEC_OPEN) {
            printf(" Pass: <Open Network>\n");
        } else {
            printf(" Pass: ******** (%u bytes)\n", (unsigned)plen);
        }

        if (p->dhcp) {
            if (p->auto_dns) {
                printf(" Net : DHCP (Auto IP + Auto DNS)\n");
            } else {
                char d1[16], d2[16];
                profiles_format_ipv4(p->dns1, d1);
                profiles_format_ipv4(p->dns2, d2);
                printf(" Net : DHCP  DNS:%s/%s\n", d1, d2);
            }
        } else {
            char ip[16], gw[16], d1[16];
            profiles_format_ipv4(p->ip, ip);
            profiles_format_ipv4(p->gateway, gw);
            profiles_format_ipv4(p->dns1, d1);
            printf(" IP  : %-15s GW:%s\n", ip, gw);
            printf(" DNS : %-15s (%s)\n", d1, p->auto_dns ? "Auto" : "Manual");
        }
    } else {
        printf("\n (No profile selected)\n\n\n\n\n");
    }

    printf("\x1b[10;1H");
    print_hr(BOT_COLS);
    printf(C_YELLOW " Controls:\n" C_RESET);
    printf(" [Up/Dn] Select   [A] Apply & Connect\n");
    printf(" [X] New (swkbd)  [B] Edit Selected\n");
    printf(" [Y] Import Slot3 [SEL] Delete\n");
    printf(" [L] Backup Slot3 [R] Restore Backup\n");
    printf(" [START] Exit Safely\n");
    print_hr(BOT_COLS);

    printf(C_CYAN " Activity Log:\n" C_RESET);
    for (int i = 0; i < s_log_count; i++) {
        printf("%s %-38.38s" C_RESET "\n",
               log_color(s_logs[i].level), s_logs[i].text);
    }
}

void ui_render(const WifiProfileList *list,
               int selected,
               const WifiConnectReport *net,
               const char *cfg_svc,
               bool backup_exists,
               const char *busy_banner) {
    render_top(list, selected, net, cfg_svc, backup_exists, busy_banner);
    render_bottom(list, selected);
    gfxFlushBuffers();
    gfxSwapBuffers();
}

bool ui_confirm(const char *title, const char *line1, const char *line2) {
    consoleSelect(&s_bot_console);
    consoleClear();

    printf(C_HDR " %-38.38s " C_RESET "\n\n", title ? title : "Confirm");
    if (line1) printf(" %s\n", line1);
    if (line2) printf(" %s\n", line2);
    printf("\n\n");
    printf(C_GREEN "   [A] Confirm\n" C_RESET);
    printf(C_RED   "   [B] Cancel\n" C_RESET);

    gfxFlushBuffers();
    gfxSwapBuffers();

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();
        if (kDown & KEY_A) return true;
        if (kDown & (KEY_B | KEY_START)) return false;
        gspWaitForVBlank();
    }
    return false;
}

/* ============================================================================
 * 3DS Software Keyboard (swkbd) Helper — Full UTF-8 Preserved (No ASCII Filter)
 * Compatible with multilingual-keyboard-3ds Chinese/Japanese/Korean input.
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
    /* Allow empty input only when editing optional/open fields; validation is done by caller. */
    swkbdSetValidation(&swkbd, SWKBD_ANYTHING, 0, 0);
    swkbdSetFeatures(&swkbd, SWKBD_ALLOW_HOME | SWKBD_ALLOW_RESET);

    /* Use a generous temporary buffer so multi-byte UTF-8 characters are not silently
     * cut mid-sequence; caller validates exact UTF-8 byte length afterwards. */
    char raw_utf8[256];
    memset(raw_utf8, 0, sizeof(raw_utf8));

    SwkbdButton btn = swkbdInputText(&swkbd, raw_utf8, sizeof(raw_utf8));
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
    ED_SAVE,
    ED_CANCEL,
    ED_COUNT
};

static void render_editor_screen(const WifiProfile *p, int cursor, bool is_edit, const char *err_msg) {
    consoleSelect(&s_bot_console);
    consoleClear();

    printf(C_HDR " %-38.38s " C_RESET,
           is_edit ? "Edit Wi-Fi Profile (UTF-8 swkbd)" : "New Wi-Fi Profile (UTF-8 swkbd)");

    char name_d[26], ssid_d[26], ip_s[16], sub_s[16], gw_s[16], d1_s[16], d2_s[16];
    ui_format_console_utf8((const uint8_t *)p->name, strlen(p->name), name_d, sizeof(name_d));
    ui_format_console_utf8(p->ssid, p->ssid_len, ssid_d, sizeof(ssid_d));
    profiles_format_ipv4(p->ip, ip_s);
    profiles_format_ipv4(p->subnet, sub_s);
    profiles_format_ipv4(p->gateway, gw_s);
    profiles_format_ipv4(p->dns1, d1_s);
    profiles_format_ipv4(p->dns2, d2_s);

    const char *pass_label = (p->security == WIFI_SEC_OPEN)
                                 ? "<N/A Open>"
                                 : (p->password[0] ? "********" : "<empty>");

    for (int i = 0; i < ED_COUNT; i++) {
        const char *pfx = (i == cursor) ? C_SEL ">" : " ";
        const char *sfx = (i == cursor) ? C_RESET : "";
        switch (i) {
            case ED_NAME:
                printf("%s Name    : %-26.26s%s\n", pfx, name_d, sfx);
                break;
            case ED_SSID:
                printf("%s SSID    : %-20.20s(%2uB)%s\n", pfx, ssid_d, (unsigned)p->ssid_len, sfx);
                break;
            case ED_SECURITY:
                printf("%s Security: %-26.26s%s\n", pfx, wifi_security_to_string(p->security), sfx);
                break;
            case ED_PASSWORD:
                printf("%s Password: %-26.26s%s\n", pfx, pass_label, sfx);
                break;
            case ED_DHCP:
                printf("%s DHCP    : %-26.26s%s\n", pfx, p->dhcp ? "Yes (Auto IP)" : "No (Static IP)", sfx);
                break;
            case ED_IP:
                printf("%s IP Addr : %-26.26s%s\n", pfx, p->dhcp ? "<auto>" : ip_s, sfx);
                break;
            case ED_SUBNET:
                printf("%s Subnet  : %-26.26s%s\n", pfx, p->dhcp ? "<auto>" : sub_s, sfx);
                break;
            case ED_GATEWAY:
                printf("%s Gateway : %-26.26s%s\n", pfx, p->dhcp ? "<auto>" : gw_s, sfx);
                break;
            case ED_AUTO_DNS:
                printf("%s Auto DNS: %-26.26s%s\n", pfx, p->auto_dns ? "Yes" : "No (Manual)", sfx);
                break;
            case ED_DNS1:
                printf("%s DNS 1   : %-26.26s%s\n", pfx, p->auto_dns ? "<auto>" : d1_s, sfx);
                break;
            case ED_DNS2:
                printf("%s DNS 2   : %-26.26s%s\n", pfx, p->auto_dns ? "<auto>" : d2_s, sfx);
                break;
            case ED_SAVE:
                printf("\n%s [ SAVE PROFILE TO SD CARD ]        %s\n", pfx, sfx);
                break;
            case ED_CANCEL:
                printf("%s [ CANCEL ]                         %s\n", pfx, sfx);
                break;
            default:
                break;
        }
    }

    printf("\n");
    print_hr(BOT_COLS);
    if (err_msg && err_msg[0] != '\0') {
        printf(C_RED " Err: %-33.33s\n" C_RESET, err_msg);
    } else {
        printf(C_CYAN " A:Edit/Toggle  L/R:Cycle  B:Cancel\n" C_RESET);
        printf(" UTF-8 Chinese SSID supported (<=32B)\n");
    }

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
        snprintf(err_msg, err_sz, "Invalid IPv4 format (e.g. 192.168.1.50)");
    }
}

bool ui_run_profile_editor(WifiProfile *profile, bool is_edit) {
    if (!profile) return false;

    WifiProfile draft;
    if (is_edit) {
        draft = *profile;
    } else {
        profiles_init_default(&draft);
    }

    int cursor = is_edit ? ED_NAME : ED_SSID;
    char err_msg[64] = {0};
    bool dirty = true;

    while (aptMainLoop()) {
        if (dirty) {
            render_editor_screen(&draft, cursor, is_edit, err_msg);
            dirty = false;
        }

        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_UP) {
            cursor = (cursor + ED_COUNT - 1) % ED_COUNT;
            dirty = true;
        } else if (kDown & KEY_DOWN) {
            cursor = (cursor + 1) % ED_COUNT;
            dirty = true;
        } else if (kDown & (KEY_LEFT | KEY_RIGHT)) {
            if (cursor == ED_SECURITY) {
                draft.security = wifi_security_next_ui(draft.security);
                dirty = true;
            } else if (cursor == ED_DHCP) {
                draft.dhcp = !draft.dhcp;
                if (!draft.dhcp && profiles_ipv4_is_zero(draft.subnet)) {
                    profiles_parse_ipv4("255.255.255.0", draft.subnet);
                }
                dirty = true;
            } else if (cursor == ED_AUTO_DNS) {
                draft.auto_dns = !draft.auto_dns;
                dirty = true;
            }
        } else if (kDown & KEY_B) {
            return false;
        } else if (kDown & KEY_A) {
            err_msg[0] = '\0';
            switch (cursor) {
                case ED_NAME: {
                    char tmp[WIFI_MAX_NAME_LEN + 1] = {0};
                    if (prompt_swkbd_utf8("Profile remark name (UTF-8)", draft.name,
                                          tmp, sizeof(tmp), WIFI_MAX_NAME_LEN, false, false)) {
                        snprintf(draft.name, sizeof(draft.name), "%s", tmp);
                    }
                    break;
                }
                case ED_SSID: {
                    char tmp[128] = {0};
                    if (prompt_swkbd_utf8("Wi-Fi SSID (UTF-8, max 32 bytes)",
                                          (const char *)draft.ssid,
                                          tmp, sizeof(tmp), 32, false, false)) {
                        size_t len = strlen(tmp);
                        if (len == 0 || len > WIFI_MAX_SSID_LEN) {
                            snprintf(err_msg, sizeof(err_msg),
                                     "SSID is %u bytes (max 32 UTF-8 bytes)", (unsigned)len);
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
                        if (prompt_swkbd_utf8("Wi-Fi Password (max 64 bytes)", draft.password,
                                              tmp, sizeof(tmp), WIFI_MAX_PASS_LEN, true, false)) {
                            size_t len = strlen(tmp);
                            if (len > WIFI_MAX_PASS_LEN) {
                                snprintf(err_msg, sizeof(err_msg), "Password exceeds 64 bytes");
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
                    if (!draft.dhcp) edit_ipv4_field("Static IP (e.g. 192.168.1.50)", draft.ip, err_msg, sizeof(err_msg));
                    break;
                case ED_SUBNET:
                    if (!draft.dhcp) edit_ipv4_field("Subnet Mask (e.g. 255.255.255.0)", draft.subnet, err_msg, sizeof(err_msg));
                    break;
                case ED_GATEWAY:
                    if (!draft.dhcp) edit_ipv4_field("Gateway (e.g. 192.168.1.1)", draft.gateway, err_msg, sizeof(err_msg));
                    break;
                case ED_AUTO_DNS:
                    draft.auto_dns = !draft.auto_dns;
                    break;
                case ED_DNS1:
                    if (!draft.auto_dns) edit_ipv4_field("Primary DNS (e.g. 1.1.1.1)", draft.dns1, err_msg, sizeof(err_msg));
                    break;
                case ED_DNS2:
                    if (!draft.auto_dns) edit_ipv4_field("Secondary DNS (e.g. 8.8.8.8)", draft.dns2, err_msg, sizeof(err_msg));
                    break;
                case ED_SAVE:
                    if (draft.name[0] == '\0' && draft.ssid_len > 0) {
                        snprintf(draft.name, sizeof(draft.name), "%s", (const char *)draft.ssid);
                    }
                    if (profiles_validate(&draft, err_msg, sizeof(err_msg))) {
                        *profile = draft;
                        return true;
                    }
                    break;
                case ED_CANCEL:
                    return false;
                default:
                    break;
            }
            dirty = true;
        }

        gspWaitForVBlank();
    }

    return false;
}
