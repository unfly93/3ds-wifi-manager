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

void ui_init(void);
void ui_log(UiLogLevel level, const char *fmt, ...);

/* Render top screen (profile list + live status) and bottom screen (details + keys + log). */
void ui_render(const WifiProfileList *list,
               int selected,
               const WifiConnectReport *net,
               const char *cfg_svc,
               bool backup_exists,
               const char *busy_banner);

/* Interactive confirmation dialog on bottom screen (A = confirm, B = cancel). */
bool ui_confirm(const char *title, const char *line1, const char *line2);

/* Interactive profile creation/editing wizard using 3DS swkbd (full UTF-8 preserved).
 * If is_edit is false, initializes defaults first. Returns true if user confirmed Save. */
bool ui_run_profile_editor(WifiProfile *profile, bool is_edit);

/* Safe ASCII-console display formatting for UTF-8 strings (never alters underlying bytes). */
void ui_format_console_utf8(const uint8_t *utf8, size_t len, char *out, size_t out_sz);

#endif /* UI_H */
