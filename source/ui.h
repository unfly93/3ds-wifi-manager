#ifndef UI_H
#define UI_H

#include "net_probe.h"
#include "profiles.h"
#include "wifi_cfg.h"
#include <stdbool.h>
#include <stddef.h>

#ifdef __3DS__
#include <3ds.h>
#endif

typedef enum {
    UI_LOG_INFO = 0,
    UI_LOG_OK   = 1,
    UI_LOG_WARN = 2,
    UI_LOG_ERR  = 3
} UiLogLevel;

typedef enum {
    UI_ACT_NONE     = 0,
    UI_ACT_NEW      = 1, /* [+ New] */
    UI_ACT_COPY     = 2, /* [Copy] header pill */
    UI_ACT_DNS      = 3, /* [DNS/Proxy] */
    UI_ACT_ROW      = 4, /* Tapped a row in the unified list; *out_row_idx holds its index */
    UI_ACT_SETTINGS = 5, /* [Settings] button */
    UI_ACT_THEME    = 6, /* Dark / Light theme pill in bottom list header */
    UI_ACT_SCAN     = 7, /* [Scan QR] button */
    UI_ACT_SHARE_QR = 8  /* [QR] share pill in bottom list header */
} UiTouchAction;

/* Actions dispatched from the dedicated Quick DNS / Proxy screen */
typedef enum {
    UI_DNS_APPLY   = 1, /* scope: 0..2 = Slot 1..3, 3 = All configured slots */
    UI_DNS_ADD     = 2,
    UI_DNS_DEL     = 3,
    UI_PROXY_APPLY = 4,
    UI_PROXY_ADD   = 5,
    UI_PROXY_DEL   = 6
} UiDnsOp;

/* Actions dispatched from the dedicated Settings screen */
typedef enum {
    UI_SET_LANG         = 1, /* arg_str = language code ("auto" / "en" / "zh-CN" / ...) */
    UI_SET_THEME        = 2, /* arg_int = 0 dark / 1 light */
    UI_SET_RELOAD_FONT  = 3,
    UI_SET_BACKUP_SLOT  = 4, /* arg_int = 0..2 */
    UI_SET_RESTORE_SLOT = 5, /* arg_int = 0..2 */
    UI_SET_AUTO_PROBE   = 6, /* arg_int = 0 off / 1 on */
    UI_SET_WEB_CFG      = 7  /* Launch temporary LAN batch web config server */
} UiSettingsOp;

/* One row of the unified, always-compact Wi-Fi list. */
typedef struct {
    WifiProfile profile;
    int         slot; /* 0..2 = currently stored in that NAND slot, -1 = SD-only (备选) */
} UiEntry;

typedef struct {
    const UiEntry           *entries;
    int                      count;
    int                      selected;
    bool                     moving;            /* "grabbed" item is being repositioned (preview only) */
    const WifiProfile       *cards[WIFI_SLOT_COUNT];        /* top-screen slot cards (NULL = empty) */
    bool                     card_changed[WIFI_SLOT_COUNT]; /* preview differs from real NAND */
    int                      highlight_slot;    /* -1 none, 0..2 single slot, 3 = all */
    const WifiConnectReport *net;
    const NetProbeResult    *probe;
    const char              *cfg_svc;
    bool                     aci_ready;
    const char              *busy_banner;
    float                    busy_progress;
} UiMainState;

#define WIFI_DEBUG_LOG_PATH "sdmc:/3ds/wifi-manager/debug.log"

typedef void (*UiDnsDispatchFn)(UiDnsOp op, int scope, int preset_idx, void *user_ctx);
typedef void (*UiSettingsDispatchFn)(UiSettingsOp op, int arg_int, const char *arg_str,
                                     UiMainState *st, void *user_ctx);

void        ui_init(bool mcu_ready);
bool        ui_is_mcu_ready(void);
void        ui_exit(void);
void        ui_reload_font(void);
const char *ui_font_source_label(void);
void        ui_set_theme(int theme_id);
int         ui_get_theme(void);
void        ui_log_init_file(void);
void        ui_log(UiLogLevel level, const char *fmt, ...);
void        ui_log_file(UiLogLevel level, const char *fmt, ...);

/* Render one hardware-accelerated citro2d frame to top & bottom targets. */
void ui_render_main(const UiMainState *st);

/* Render immediately before a blocking op (citro2d presents atomically). */
void ui_render_main_sync(const UiMainState *st);

/* Number of list rows visible on the bottom screen (used for L/R paging). */
int ui_main_page_rows(void);

/* Hit-test bottom screen touch coordinates on the main unified-list screen. */
UiTouchAction ui_hit_test_main(int tx, int ty, int count, int selected, int *out_row_idx);

/* Modal confirmation dialog (message is drawn on the top screen too, so no flicker back to main). */
bool ui_confirm(const UiMainState *st,
                const char *title,
                const char *line1,
                const char *line2,
                bool danger);

/* Interactive 3-tab detailed Wi-Fi profile editor (Basic / IP&DNS / Proxy&MTU).
 * custom_title may be NULL for default new/edit title. */
bool ui_run_profile_editor(WifiProfile *profile,
                           bool is_edit,
                           const char *custom_title,
                           const DnsPresetList *dns_presets,
                           const char *cfg_svc);

/* Dedicated 2-tab Quick DNS & Proxy Switcher screen (opened from [DNS/Proxy] button).
 * initial_scope: 0..2 = single slot, 3 = all configured slots. */
void ui_run_net_tools_screen(UiMainState *st,
                             DnsPresetList *dns_presets,
                             ProxyPresetList *proxy_presets,
                             int initial_scope,
                             UiDnsDispatchFn dispatch,
                             void *user_ctx);

/* Dedicated Settings screen (Language / Theme / Auto Probe / Font / Slot Backups). */
void ui_run_settings_screen(UiMainState *st,
                            UiSettingsDispatchFn dispatch,
                            void *user_ctx);

/* Prompt user to create a new custom DNS or Proxy preset via swkbd. */
bool ui_prompt_new_dns_preset(const UiMainState *st, DnsPreset *out_preset);
bool ui_prompt_new_proxy_preset(const UiMainState *st, ProxyPreset *out_preset);

#endif /* UI_H */
