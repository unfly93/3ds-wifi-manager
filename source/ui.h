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
    UI_ACT_NONE    = 0,
    UI_ACT_APPLY   = 1,
    UI_ACT_NEW     = 2,
    UI_ACT_EDIT    = 3,
    UI_ACT_IMPORT  = 4,
    UI_ACT_BACKUP  = 5,
    UI_ACT_RESTORE = 6
} UiTouchAction;

void ui_init(bool mcu_ready);
void ui_log(UiLogLevel level, const char *fmt, ...);

/* Draw one frame to BOTH top & bottom backbuffers and swap (call on dirty > 0). */
void ui_render(const WifiProfileList *list,
               int selected,
               const WifiConnectReport *net,
               const char *cfg_svc,
               bool backup_exists,
               const char *busy_banner,
               float busy_progress);

/* Draw to BOTH front and back buffers (2 frames) before a blocking operation. */
void ui_render_sync(const WifiProfileList *list,
                    int selected,
                    const WifiConnectReport *net,
                    const char *cfg_svc,
                    bool backup_exists,
                    const char *busy_banner,
                    float busy_progress);

/* Hit-test bottom screen touch coordinates against main screen buttons. */
UiTouchAction ui_hit_test_main(int tx, int ty);

/* Modal confirmation dialog (keeps top screen rendered to prevent flicker). */
bool ui_confirm(const WifiProfileList *list,
                int selected,
                const WifiConnectReport *net,
                const char *cfg_svc,
                bool backup_exists,
                const char *title,
                const char *line1,
                const char *line2,
                bool danger);

/* Interactive UTF-8 swkbd profile editor (keeps both screens synced & flicker-free). */
bool ui_run_profile_editor(WifiProfile *profile,
                           bool is_edit,
                           const char *cfg_svc,
                           bool backup_exists);

#endif /* UI_H */
