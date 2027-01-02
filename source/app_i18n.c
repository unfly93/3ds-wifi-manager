#include "app_i18n.h"
#include "cJSON.h"
#include "profiles.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static char       s_pref_lang[CTR_I18N_CODE_MAX] = "auto";
static AppThemeId s_theme                        = APP_THEME_DARK;
static bool       s_auto_probe                   = true;

static void load_settings_from_disk(void) {
    snprintf(s_pref_lang, sizeof(s_pref_lang), "auto");
    s_theme      = APP_THEME_DARK;
    s_auto_probe = true;

    FILE *fp = fopen(APP_I18N_SETTINGS_PATH, "rb");
    if (!fp) return;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return;
    }
    long sz = ftell(fp);
    if (sz <= 0 || sz > 65536L) {
        fclose(fp);
        return;
    }
    rewind(fp);

    char *buf = (char *)malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(fp);
        return;
    }
    size_t nread = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[nread] = '\0';

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) return;

    const cJSON *j_lang = cJSON_GetObjectItem(root, "language");
    if (cJSON_IsString(j_lang) && j_lang->valuestring[0] != '\0') {
        if (strcasecmp(j_lang->valuestring, "auto") == 0) {
            snprintf(s_pref_lang, sizeof(s_pref_lang), "auto");
        } else {
            ctr_i18n_normalize_code(j_lang->valuestring, s_pref_lang, sizeof(s_pref_lang));
        }
    }

    const cJSON *j_theme = cJSON_GetObjectItem(root, "theme");
    if (cJSON_IsString(j_theme) && strcasecmp(j_theme->valuestring, "light") == 0) {
        s_theme = APP_THEME_LIGHT;
    } else {
        s_theme = APP_THEME_DARK;
    }
    const cJSON *j_probe = cJSON_GetObjectItem(root, "auto_probe");
    if (cJSON_IsBool(j_probe)) {
        s_auto_probe = cJSON_IsTrue(j_probe);
    }
    cJSON_Delete(root);
}

static bool save_settings_to_disk(void) {
    profiles_ensure_dir(WIFI_MANAGER_DIR);

    cJSON *root = cJSON_CreateObject();
    if (!root) return false;
    cJSON_AddNumberToObject(root, "version", 3);
    cJSON_AddStringToObject(root, "language", s_pref_lang[0] ? s_pref_lang : "auto");
    cJSON_AddStringToObject(root, "theme", (s_theme == APP_THEME_LIGHT) ? "light" : "dark");
    cJSON_AddBoolToObject(root, "auto_probe", s_auto_probe);

    char *text = cJSON_Print(root);
    cJSON_Delete(root);
    if (!text) return false;

    size_t len = strlen(text);
    char tmp_path[128];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", APP_I18N_SETTINGS_PATH);

    bool ok = false;
    FILE *fp = fopen(tmp_path, "wb");
    if (fp) {
        size_t w = fwrite(text, 1, len, fp);
        bool fl = (fflush(fp) == 0);
        bool cl = (fclose(fp) == 0);
        if (w == len && fl && cl) {
            remove(APP_I18N_SETTINGS_PATH);
            if (rename(tmp_path, APP_I18N_SETTINGS_PATH) == 0) {
                ok = true;
            } else {
                remove(tmp_path);
            }
        } else {
            remove(tmp_path);
        }
    }
    if (!ok) {
        FILE *dfp = fopen(APP_I18N_SETTINGS_PATH, "wb");
        if (dfp) {
            size_t w = fwrite(text, 1, len, dfp);
            bool fl = (fflush(dfp) == 0);
            bool cl = (fclose(dfp) == 0);
            ok = (w == len && fl && cl);
        }
    }
    free(text);
    return ok;
}

void app_i18n_init(void) {
    ctr_i18n_init(&g_app_i18n_table, APP_I18N_OVERRIDE_DIR);
    load_settings_from_disk();
    app_i18n_apply(s_pref_lang);
}

void app_i18n_apply(const char *pref_lang) {
    if (!pref_lang || pref_lang[0] == '\0' || strcasecmp(pref_lang, "auto") == 0) {
        snprintf(s_pref_lang, sizeof(s_pref_lang), "auto");
    } else {
        ctr_i18n_normalize_code(pref_lang, s_pref_lang, sizeof(s_pref_lang));
    }

    char resolved[CTR_I18N_CODE_MAX];
    ctr_i18n_3ds_resolve_lang(s_pref_lang, resolved, sizeof(resolved));
    if (!ctr_i18n_set_by_code(resolved)) {
        ctr_i18n_set_by_code("en");
    }
}

void app_i18n_set_pref(const char *pref_lang) {
    app_i18n_apply(pref_lang);
    save_settings_to_disk();
}

const char *app_i18n_current_pref(void) {
    return s_pref_lang;
}

size_t app_i18n_get_options(char out_codes[][CTR_I18N_CODE_MAX], size_t max_codes) {
    if (!out_codes || max_codes == 0u) return 0u;
    snprintf(out_codes[0], CTR_I18N_CODE_MAX, "auto");
    if (max_codes == 1u) return 1u;
    size_t n = ctr_i18n_list_available(out_codes + 1, max_codes - 1u);
    return 1u + n;
}

const char *app_i18n_option_label(const char *code, char *buf, size_t cap) {
    if (!code || !code[0] || strcasecmp(code, "auto") == 0) {
        return TR(STR_LANG_AUTO);
    }

    size_t builtin_n = ctr_i18n_lang_count();
    for (size_t i = 0u; i < builtin_n; ++i) {
        if (strcasecmp(ctr_i18n_lang_code(i), code) == 0) {
            if (g_app_i18n_table.tables && g_app_i18n_table.tables[i]) {
                const char *native = g_app_i18n_table.tables[i][STR_LANG_NATIVE_NAME];
                if (native && native[0]) return native;
            }
            break;
        }
    }

    if (strcasecmp(ctr_i18n_active_code(), code) == 0) {
        const char *active_native = TR(STR_LANG_NATIVE_NAME);
        if (active_native && active_native[0] &&
            (strcasecmp(code, "en") == 0 || strcmp(active_native, "English") != 0)) {
            return active_native;
        }
    }

    if (buf && cap > 0u) {
        snprintf(buf, cap, "%s", code);
        return buf;
    }
    return code;
}

const char *app_i18n_button_label(char *buf, size_t cap) {
    if (strcasecmp(s_pref_lang, "auto") == 0) {
        return TR(STR_BTN_LANG_AUTO);
    }
    return app_i18n_option_label(s_pref_lang, buf, cap);
}

bool app_i18n_cycle_next(void) {
    char options[APP_I18N_MAX_OPTIONS][CTR_I18N_CODE_MAX];
    size_t n = app_i18n_get_options(options, APP_I18N_MAX_OPTIONS);
    if (n == 0u) return false;

    size_t cur = 0u;
    for (size_t i = 0u; i < n; ++i) {
        if (strcasecmp(options[i], s_pref_lang) == 0) {
            cur = i;
            break;
        }
    }
    size_t next = (cur + 1u) % n;
    app_i18n_apply(options[next]);
    save_settings_to_disk();
    return true;
}

AppThemeId app_settings_get_theme(void) {
    return s_theme;
}

void app_settings_set_theme(AppThemeId theme) {
    s_theme = (theme == APP_THEME_LIGHT) ? APP_THEME_LIGHT : APP_THEME_DARK;
    save_settings_to_disk();
}

AppThemeId app_settings_toggle_theme(void) {
    s_theme = (s_theme == APP_THEME_DARK) ? APP_THEME_LIGHT : APP_THEME_DARK;
    save_settings_to_disk();
    return s_theme;
}

bool app_settings_get_auto_probe(void) {
    return s_auto_probe;
}

void app_settings_set_auto_probe(bool enabled) {
    s_auto_probe = enabled;
    save_settings_to_disk();
}
