#include "profiles.h"
#include "ui.h"
#include "wifi_cfg.h"
#include <3ds.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    WifiProfileList  *profiles;
    int               selected;
    WifiConnectReport net;
    bool              backup_exists;
    u64               last_draw_ms;
} AppCtx;

static void on_connect_progress(const char *stage, u32 elapsed_ms, u32 ac_status, void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx) return;

    u64 now = osGetTime();
    if (now - ctx->last_draw_ms < 250ULL && elapsed_ms > 0) {
        return;
    }
    ctx->last_draw_ms = now;
    ctx->net.ac_status = ac_status;

    char banner[64];
    snprintf(banner, sizeof(banner), "%s (%lus)", stage, (unsigned long)(elapsed_ms / 1000U));
    ui_render(ctx->profiles, ctx->selected, &ctx->net,
              wifi_cfg_service_name(), ctx->backup_exists, banner);
}

static void save_profiles_with_log(const WifiProfileList *list) {
    char err[64] = {0};
    if (profiles_save_file(list, WIFI_PROFILES_PATH, err, sizeof(err))) {
        ui_log(UI_LOG_OK, "Saved %u profile(s) to SD", (unsigned)list->count);
    } else {
        ui_log(UI_LOG_ERR, "Save fail: %s", err);
    }
}

static void action_apply_and_connect(AppCtx *ctx) {
    if (!ctx->profiles || ctx->profiles->count == 0) {
        ui_log(UI_LOG_WARN, "No profile selected");
        return;
    }
    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG service unavailable (need cfg:i/s)");
        return;
    }

    const WifiProfile *p = &ctx->profiles->items[ctx->selected];
    char err[64] = {0};
    if (!profiles_validate(p, err, sizeof(err))) {
        ui_log(UI_LOG_ERR, "Invalid: %s", err);
        return;
    }

    ui_log(UI_LOG_INFO, "Deriving PMK & writing Slot 3...");
    ui_render(ctx->profiles, ctx->selected, &ctx->net,
              wifi_cfg_service_name(), ctx->backup_exists,
              "Computing PBKDF2-SHA1 & writing NAND...");

    Result res = wifi_slot3_apply_and_commit(p);
    ctx->backup_exists = wifi_slot3_backup_exists(WIFI_BACKUP_PATH);

    if (R_FAILED(res)) {
        ui_log(UI_LOG_ERR, "Slot3 write failed: 0x%08lX", (unsigned long)res);
        return;
    }

    ui_log(UI_LOG_OK, "Slot 3 updated & flushed to NAND!");

    ctx->last_draw_ms = 0;
    Result conn_res = wifi_net_reconnect_slot3(&ctx->net, on_connect_progress, ctx);
    if (ctx->net.cancelled) {
        ui_log(UI_LOG_WARN, "Connection cancelled by user");
    } else if (R_SUCCEEDED(conn_res) && ctx->net.connected) {
        ui_log(UI_LOG_OK, "Connected! IP: %s", ctx->net.ip_str);
    } else {
        ui_log(UI_LOG_ERR, "Connect failed (err=0x%08lX)", (unsigned long)ctx->net.last_error);
        if (ctx->net.detail_error != 0) {
            ui_log(UI_LOG_ERR, "Detail code: 0x%08lX", (unsigned long)ctx->net.detail_error);
        }
    }
}

static void action_new_profile(AppCtx *ctx) {
    WifiProfile p;
    if (!ui_run_profile_editor(&p, false)) {
        ui_log(UI_LOG_INFO, "New profile cancelled");
        return;
    }
    if (!profiles_list_add(ctx->profiles, &p)) {
        ui_log(UI_LOG_ERR, "Out of memory adding profile");
        return;
    }
    ctx->selected = (int)ctx->profiles->count - 1;
    save_profiles_with_log(ctx->profiles);
}

static void action_edit_profile(AppCtx *ctx) {
    if (!ctx->profiles || ctx->profiles->count == 0) return;
    WifiProfile p = ctx->profiles->items[ctx->selected];
    if (!ui_run_profile_editor(&p, true)) {
        ui_log(UI_LOG_INFO, "Edit cancelled");
        return;
    }
    ctx->profiles->items[ctx->selected] = p;
    save_profiles_with_log(ctx->profiles);
}

static void action_import_slot3(AppCtx *ctx) {
    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG service unavailable");
        return;
    }
    WifiProfile imported;
    Result res = wifi_slot3_import_profile(&imported);
    if (R_FAILED(res)) {
        ui_log(UI_LOG_ERR, "Slot 3 empty/read err: 0x%08lX", (unsigned long)res);
        return;
    }
    if (!profiles_list_add(ctx->profiles, &imported)) {
        ui_log(UI_LOG_ERR, "Out of memory importing Slot 3");
        return;
    }
    ctx->selected = (int)ctx->profiles->count - 1;
    ui_log(UI_LOG_OK, "Imported Slot 3 (%uB SSID)", (unsigned)imported.ssid_len);
    save_profiles_with_log(ctx->profiles);
}

static void action_delete_profile(AppCtx *ctx) {
    if (!ctx->profiles || ctx->profiles->count == 0) return;
    char disp[32];
    const WifiProfile *p = &ctx->profiles->items[ctx->selected];
    ui_format_console_utf8((const uint8_t *)p->name, strlen(p->name), disp, sizeof(disp));

    char line1[64];
    snprintf(line1, sizeof(line1), "Delete '%s'?", disp);
    if (!ui_confirm("Delete Wi-Fi Profile", line1, "This updates profiles.json on SD.")) {
        ui_log(UI_LOG_INFO, "Delete cancelled");
        return;
    }
    profiles_list_remove(ctx->profiles, (size_t)ctx->selected);
    if (ctx->selected >= (int)ctx->profiles->count && ctx->selected > 0) {
        ctx->selected--;
    }
    ui_log(UI_LOG_OK, "Profile deleted");
    save_profiles_with_log(ctx->profiles);
}

static void action_backup_slot3(AppCtx *ctx) {
    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG service unavailable");
        return;
    }
    if (ctx->backup_exists) {
        if (!ui_confirm("Overwrite Slot 3 Backup?",
                        "slot3_backup.bin already exists.",
                        "Overwrite with current NAND Slot 3?")) {
            ui_log(UI_LOG_INFO, "Backup cancelled");
            return;
        }
    }
    bool created = false;
    Result res = wifi_slot3_backup(WIFI_BACKUP_PATH, true, &created);
    ctx->backup_exists = wifi_slot3_backup_exists(WIFI_BACKUP_PATH);
    if (R_SUCCEEDED(res)) {
        ui_log(UI_LOG_OK, "Backed up Slot 3 (3072B) to SD");
    } else {
        ui_log(UI_LOG_ERR, "Backup failed: 0x%08lX", (unsigned long)res);
    }
}

static void action_restore_slot3(AppCtx *ctx) {
    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG service unavailable");
        return;
    }
    if (!ctx->backup_exists) {
        ui_log(UI_LOG_WARN, "No backup found on SD");
        return;
    }
    if (!ui_confirm("Restore Slot 3 Backup?",
                    "Write slot3_backup.bin to NAND?",
                    "This restores your original Slot 3.")) {
        ui_log(UI_LOG_INFO, "Restore cancelled");
        return;
    }

    Result res = wifi_slot3_restore(WIFI_BACKUP_PATH);
    if (R_SUCCEEDED(res)) {
        ui_log(UI_LOG_OK, "Restored Slot 3 & flushed to NAND!");
    } else {
        ui_log(UI_LOG_ERR, "Restore failed: 0x%08lX", (unsigned long)res);
    }
}

int main(int argc, char **argv) {
    gfxInitDefault();
    ui_init();

    WifiProfileList profiles;
    profiles_list_init(&profiles);

    AppCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.profiles = &profiles;

    /* 1. Initialize CFG service (cfg:i with automatic fallback to cfg:s) */
    Result cfg_res = wifi_cfg_init();
    if (R_SUCCEEDED(cfg_res)) {
        ui_log(UI_LOG_OK, "CFG ready via %s", wifi_cfg_service_name());
    } else {
        ui_log(UI_LOG_ERR, "cfg:i/s init err: 0x%08lX", (unsigned long)cfg_res);
    }

    /* 2. Initialize AC:U / PTM:U / SOC:U networking services */
    Result net_res = wifi_net_init();
    if (R_SUCCEEDED(net_res)) {
        wifi_net_query_status(&ctx.net);
    } else {
        ui_log(UI_LOG_WARN, "AC init err: 0x%08lX", (unsigned long)net_res);
    }

    /* 3. Ensure SD directory & auto-backup original Slot 3 on first launch */
    profiles_ensure_dir(WIFI_MANAGER_DIR);
    if (wifi_cfg_is_ready()) {
        bool created = false;
        Result bres = wifi_slot3_backup(WIFI_BACKUP_PATH, false, &created);
        if (R_SUCCEEDED(bres) && created) {
            ui_log(UI_LOG_OK, "Auto-backed up original Slot 3!");
        } else if (R_FAILED(bres)) {
            ui_log(UI_LOG_WARN, "Auto-backup err: 0x%08lX", (unsigned long)bres);
        }
    }
    ctx.backup_exists = wifi_slot3_backup_exists(WIFI_BACKUP_PATH);

    /* 4. Load profiles.json (auto-creates sample file if missing) */
    char load_msg[64] = {0};
    if (profiles_load_file(&profiles, WIFI_PROFILES_PATH, true, load_msg, sizeof(load_msg))) {
        if (load_msg[0] != '\0') {
            ui_log(UI_LOG_INFO, "%s", load_msg);
        }
        ui_log(UI_LOG_OK, "Loaded %u profile(s)", (unsigned)profiles.count);
    } else {
        ui_log(UI_LOG_ERR, "Load fail: %s", load_msg);
    }

    bool dirty = true;
    u64 last_status_poll = osGetTime();

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_START) {
            break;
        }

        if (profiles.count > 0) {
            if (kDown & KEY_UP) {
                ctx.selected = (ctx.selected + (int)profiles.count - 1) % (int)profiles.count;
                dirty = true;
            } else if (kDown & KEY_DOWN) {
                ctx.selected = (ctx.selected + 1) % (int)profiles.count;
                dirty = true;
            }
        }

        if (kDown & KEY_A) {
            action_apply_and_connect(&ctx);
            dirty = true;
        } else if (kDown & KEY_X) {
            action_new_profile(&ctx);
            dirty = true;
        } else if (kDown & KEY_B) {
            action_edit_profile(&ctx);
            dirty = true;
        } else if (kDown & KEY_Y) {
            action_import_slot3(&ctx);
            dirty = true;
        } else if (kDown & KEY_SELECT) {
            action_delete_profile(&ctx);
            dirty = true;
        } else if (kDown & KEY_L) {
            action_backup_slot3(&ctx);
            dirty = true;
        } else if (kDown & KEY_R) {
            action_restore_slot3(&ctx);
            dirty = true;
        }

        /* Periodically refresh live Wi-Fi status every 2 seconds */
        u64 now = osGetTime();
        if (now - last_status_poll >= 2000ULL) {
            last_status_poll = now;
            WifiConnectReport prev = ctx.net;
            wifi_net_query_status(&ctx.net);
            if (ctx.net.connected != prev.connected ||
                ctx.net.wifi_strength != prev.wifi_strength ||
                strcmp(ctx.net.ip_str, prev.ip_str) != 0) {
                dirty = true;
            }
        }

        if (dirty) {
            ui_render(&profiles, ctx.selected, &ctx.net,
                      wifi_cfg_service_name(), ctx.backup_exists, NULL);
            dirty = false;
        }

        gspWaitForVBlank();
    }

    profiles_list_free(&profiles);
    wifi_net_exit();
    wifi_cfg_exit();
    gfxExit();
    return 0;
}
