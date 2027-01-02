#ifndef APP_I18N_H
#define APP_I18N_H

#include "ctr_i18n.h"
#include "ctr_i18n_3ds.h"
#include "app_i18n_ids.h"
#include <stdbool.h>
#include <stddef.h>

#define APP_I18N_OVERRIDE_DIR  "sdmc:/3ds/wifi-manager/lang"
#define APP_I18N_SETTINGS_PATH "sdmc:/3ds/wifi-manager/settings.json"
#define APP_I18N_MAX_OPTIONS   32u

#define TR(id) ctr_i18n_tr((uint32_t)(id))

typedef enum {
    APP_THEME_DARK  = 0,
    APP_THEME_LIGHT = 1
} AppThemeId;

void        app_i18n_init(void);
void        app_i18n_apply(const char *pref_lang);
void        app_i18n_set_pref(const char *pref_lang);
const char *app_i18n_current_pref(void);
size_t      app_i18n_get_options(char out_codes[][CTR_I18N_CODE_MAX], size_t max_codes);
const char *app_i18n_option_label(const char *code, char *buf, size_t cap);
const char *app_i18n_button_label(char *buf, size_t cap);

/* Cycle to the next available language (auto -> en -> zh-CN -> SD packs -> auto),
 * apply immediately, and persist preference to settings.json. */
bool        app_i18n_cycle_next(void);

/* UI theme & network probe preferences (persisted in settings.json alongside language). */
AppThemeId  app_settings_get_theme(void);
void        app_settings_set_theme(AppThemeId theme);
AppThemeId  app_settings_toggle_theme(void);
bool        app_settings_get_auto_probe(void);
void        app_settings_set_auto_probe(bool enabled);

#endif /* APP_I18N_H */
