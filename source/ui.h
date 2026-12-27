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
    UI_ACT_NONE   = 0,
    UI_ACT_NEW    = 1, /* Dedicated [+ 新建 Wi-Fi] touch button */
    UI_ACT_DNS    = 2, /* Dedicated [修改 DNS] touch button */
    UI_ACT_BACKUP = 3, /* Dedicated [备份 / 恢复] touch button */
    UI_ACT_ROW    = 4  /* Tapped a row in the unified list (0..2 = Slots 1..3, 3+ = SD) */
} UiTouchAction;

/* Actions dispatched from the dedicated Quick DNS screen */
typedef enum {
    UI_DNS_APPLY = 1, /* scope: 0..2 = Slot 1..3, 3 = All configured slots */
    UI_DNS_ADD   = 2,
    UI_DNS_DEL   = 3
} UiDnsOp;

/* Actions dispatched from the Backup / Restore modal */
typedef enum {
    UI_BKP_BACKUP  = 1,
    UI_BKP_RESTORE = 2
} UiBackupOp;

typedef struct {
    const WifiProfileList   *profiles;     /* SD overflow profiles (rows 3+) */
    int                      selected_row; /* Unified row index: 0..2 = Slots 1..3, 3+ = SD */
    int                      target_slot;  /* 0..2 (default 2 = Slot 3) */
    const WifiSlotSummary   *slots;        /* array of WIFI_SLOT_COUNT (3) */
    const WifiConnectReport *net;
    const char              *cfg_svc;
    bool                     aci_ready;
    const char              *busy_banner;
    float                    busy_progress;
} UiMainState;

typedef void (*UiDnsDispatchFn)(UiDnsOp op, int scope, int preset_idx, void *user_ctx);
typedef void (*UiBackupDispatchFn)(UiBackupOp op, int slot_idx, void *user_ctx);

void ui_init(bool mcu_ready);
void ui_log(UiLogLevel level, const char *fmt, ...);

/* Render one frame to BOTH top & bottom backbuffers and swap. */
void ui_render_main(const UiMainState *st);

/* Push identical frame into BOTH front & back buffers before a blocking op. */
void ui_render_main_sync(const UiMainState *st);

/* Hit-test bottom screen touch coordinates on the main unified-list screen. */
UiTouchAction ui_hit_test_main(int tx, int ty, int total_rows, int selected_row, int *out_row_idx);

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

/* Dedicated Quick DNS Switcher screen (opened from [修改 DNS] button). */
void ui_run_dns_screen(UiMainState *st,
                       DnsPresetList *dns_presets,
                       int initial_slot,
                       UiDnsDispatchFn dispatch,
                       void *user_ctx);

/* Dedicated Backup / Restore modal (opened from [备份 / 恢复] button). */
void ui_run_backup_modal(UiMainState *st,
                         int *in_out_target_slot,
                         UiBackupDispatchFn dispatch,
                         void *user_ctx);

/* Prompt user to create a new custom DNS preset via swkbd. */
bool ui_prompt_new_dns_preset(const UiMainState *st, DnsPreset *out_preset);

#endif /* UI_H */
