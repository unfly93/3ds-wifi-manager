#ifndef UI_H
#define UI_H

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
    UI_ACT_NONE = 0,
    UI_ACT_NEW  = 1, /* Dedicated [+ 新建 Wi-Fi 配置] touch button */
    UI_ACT_HUB  = 2, /* Dedicated [快捷 DNS / 槽位管理] touch button */
    UI_ACT_ROW  = 3  /* Tapped a profile row; *out_row_idx holds absolute index */
} UiTouchAction;

/* Actions dispatched from the Slot & Quick DNS Hub back to main.c */
typedef enum {
    UI_HUB_APPLY_DNS    = 1, /* scope: 0..2 = Slot 1..3, 3 = All configured slots */
    UI_HUB_ADD_DNS      = 2,
    UI_HUB_DEL_DNS      = 3,
    UI_HUB_EDIT_SLOT    = 4, /* Edit built-in NAND slot directly & commit back */
    UI_HUB_CONNECT_SLOT = 5,
    UI_HUB_IMPORT_SLOT  = 6,
    UI_HUB_BACKUP_SLOT  = 7,
    UI_HUB_RESTORE_SLOT = 8,
    UI_HUB_CLEAR_SLOT   = 9
} UiHubOp;

typedef struct {
    const WifiProfileList   *profiles;
    int                      selected_profile;
    int                      target_slot;      /* 0..2 (default 2 = Slot 3) */
    const WifiSlotSummary   *slots;            /* array of WIFI_SLOT_COUNT (3) */
    const WifiConnectReport *net;
    const char              *cfg_svc;
    const char              *busy_banner;
    float                    busy_progress;
} UiMainState;

/* Callback invoked by Slot & Quick DNS Hub; returns true if hub should close immediately. */
typedef bool (*UiHubDispatchFn)(UiHubOp op, int scope_or_slot, int preset_idx, void *user_ctx);

void ui_init(bool mcu_ready);
void ui_log(UiLogLevel level, const char *fmt, ...);

/* Render one frame to BOTH top & bottom backbuffers and swap. */
void ui_render_main(const UiMainState *st);

/* Push identical frame into BOTH front & back buffers before a blocking op. */
void ui_render_main_sync(const UiMainState *st);

/* Hit-test bottom screen touch coordinates on the main screen. */
UiTouchAction ui_hit_test_main(int tx, int ty, int total_profiles, int selected, int *out_row_idx);

/* Modal confirmation dialog (keeps top screen drawn cleanly to prevent flicker). */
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
                           const char *cfg_svc,
                           int target_slot);

/* Interactive 2-tab Slot & Quick DNS Hub (3DS-DNS-Switcher + Built-in Slot Tools). */
void ui_run_slot_dns_hub(UiMainState *st,
                         DnsPresetList *dns_presets,
                         int *in_out_target_slot,
                         UiHubDispatchFn dispatch,
                         void *user_ctx);

/* Prompt user to create a new custom DNS preset via swkbd. */
bool ui_prompt_new_dns_preset(const UiMainState *st, DnsPreset *out_preset);

#endif /* UI_H */
