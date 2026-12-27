#include "font12.h"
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
    if (now - ctx->last_draw_ms < 200ULL && elapsed_ms > 0) {
        return;
    }
    ctx->last_draw_ms = now;
    ctx->net.ac_status = ac_status;

    char banner[80];
    snprintf(banner, sizeof(banner), "正在连接槽位 3 (%lus) · 按 B 取消",
             (unsigned long)(elapsed_ms / 1000U));
    (void)stage;

    float prog = (float)elapsed_ms / 25000.0f;
    if (prog < 0.08f) prog = 0.08f;
    if (prog > 0.96f) prog = 0.96f;

    ui_render(ctx->profiles, ctx->selected, &ctx->net,
              wifi_cfg_service_name(), ctx->backup_exists, banner, prog);
}

static void save_profiles_with_log(const WifiProfileList *list) {
    char err[64] = {0};
    if (profiles_save_file(list, WIFI_PROFILES_PATH, err, sizeof(err))) {
        ui_log(UI_LOG_OK, "已保存 %u 条配置到 SD 卡", (unsigned)list->count);
    } else {
        ui_log(UI_LOG_ERR, "保存配置失败: %s", err);
    }
}

static void action_apply_and_connect(AppCtx *ctx) {
    if (!ctx->profiles || ctx->profiles->count == 0) {
        ui_log(UI_LOG_WARN, "当前没有可选中的 Wi-Fi 配置");
        return;
    }
    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG 服务不可用 (需要 cfg:i 或 cfg:s)");
        return;
    }

    const WifiProfile *p = &ctx->profiles->items[ctx->selected];
    char err[64] = {0};
    if (!profiles_validate(p, err, sizeof(err))) {
        ui_log(UI_LOG_ERR, "配置校验失败: %s", err);
        return;
    }

    ui_log(UI_LOG_INFO, "正在计算 PMK 并写入槽位 3...");
    ui_render_sync(ctx->profiles, ctx->selected, &ctx->net,
                   wifi_cfg_service_name(), ctx->backup_exists,
                   "正在计算 PBKDF2-SHA1 并刷入 NAND...", 0.25f);

    Result res = wifi_slot3_apply_and_commit(p);
    ctx->backup_exists = wifi_slot3_backup_exists(WIFI_BACKUP_PATH);

    if (R_FAILED(res)) {
        ui_log(UI_LOG_ERR, "写入槽位 3 失败: 0x%08lX", (unsigned long)res);
        return;
    }

    ui_log(UI_LOG_OK, "槽位 3 已写入并刷入 NAND，开始重连...");

    ctx->last_draw_ms = 0;
    Result conn_res = wifi_net_reconnect_slot3(&ctx->net, on_connect_progress, ctx);
    if (ctx->net.cancelled) {
        ui_log(UI_LOG_WARN, "已取消连接测试");
    } else if (R_SUCCEEDED(conn_res) && ctx->net.connected) {
        ui_log(UI_LOG_OK, "连接成功! IP: %s", ctx->net.ip_str);
    } else {
        ui_log(UI_LOG_ERR, "连接失败 (错误: 0x%08lX)", (unsigned long)ctx->net.last_error);
        if (ctx->net.detail_error != 0) {
            ui_log(UI_LOG_ERR, "详细错误码: 0x%08lX", (unsigned long)ctx->net.detail_error);
        }
    }
}

static void action_new_profile(AppCtx *ctx) {
    WifiProfile p;
    if (!ui_run_profile_editor(&p, false, wifi_cfg_service_name(), ctx->backup_exists)) {
        ui_log(UI_LOG_INFO, "已取消新建配置");
        return;
    }
    if (!profiles_list_add(ctx->profiles, &p)) {
        ui_log(UI_LOG_ERR, "内存不足，无法新增配置");
        return;
    }
    ctx->selected = (int)ctx->profiles->count - 1;
    save_profiles_with_log(ctx->profiles);
}

static void action_edit_profile(AppCtx *ctx) {
    if (!ctx->profiles || ctx->profiles->count == 0) return;
    WifiProfile p = ctx->profiles->items[ctx->selected];
    if (!ui_run_profile_editor(&p, true, wifi_cfg_service_name(), ctx->backup_exists)) {
        ui_log(UI_LOG_INFO, "已取消编辑");
        return;
    }
    ctx->profiles->items[ctx->selected] = p;
    save_profiles_with_log(ctx->profiles);
}

static void action_import_slot3(AppCtx *ctx) {
    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG 服务不可用，无法读取槽位 3");
        return;
    }
    WifiProfile imported;
    Result res = wifi_slot3_import_profile(&imported);
    if (R_FAILED(res)) {
        ui_log(UI_LOG_ERR, "槽位 3 为空或读取失败: 0x%08lX", (unsigned long)res);
        return;
    }
    if (!profiles_list_add(ctx->profiles, &imported)) {
        ui_log(UI_LOG_ERR, "内存不足，无法导入槽位 3");
        return;
    }
    ctx->selected = (int)ctx->profiles->count - 1;
    ui_log(UI_LOG_OK, "已导入槽位 3: %s (%uB)", (const char *)imported.ssid, (unsigned)imported.ssid_len);
    save_profiles_with_log(ctx->profiles);
}

static void action_delete_profile(AppCtx *ctx) {
    if (!ctx->profiles || ctx->profiles->count == 0) return;
    const WifiProfile *p = &ctx->profiles->items[ctx->selected];

    char line1[96];
    snprintf(line1, sizeof(line1), "确定删除配置 \"%s\" 吗？", p->name);
    if (!ui_confirm(ctx->profiles, ctx->selected, &ctx->net,
                    wifi_cfg_service_name(), ctx->backup_exists,
                    "删除 Wi-Fi 配置", line1,
                    "此操作会立即更新 SD 卡上的 profiles.json。", true)) {
        ui_log(UI_LOG_INFO, "已取消删除");
        return;
    }
    profiles_list_remove(ctx->profiles, (size_t)ctx->selected);
    if (ctx->selected >= (int)ctx->profiles->count && ctx->selected > 0) {
        ctx->selected--;
    }
    ui_log(UI_LOG_OK, "已删除选中的配置");
    save_profiles_with_log(ctx->profiles);
}

static void action_backup_slot3(AppCtx *ctx) {
    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG 服务不可用，无法备份");
        return;
    }
    if (ctx->backup_exists) {
        if (!ui_confirm(ctx->profiles, ctx->selected, &ctx->net,
                        wifi_cfg_service_name(), ctx->backup_exists,
                        "覆盖已有槽位 3 备份？",
                        "SD 卡上已存在 slot3_backup.bin。",
                        "确定用当前 NAND 槽位 3 数据覆盖吗？", false)) {
            ui_log(UI_LOG_INFO, "已取消覆盖备份");
            return;
        }
    }
    bool created = false;
    Result res = wifi_slot3_backup(WIFI_BACKUP_PATH, true, &created);
    ctx->backup_exists = wifi_slot3_backup_exists(WIFI_BACKUP_PATH);
    if (R_SUCCEEDED(res)) {
        ui_log(UI_LOG_OK, "已备份槽位 3 (3072B) 到 SD 卡");
    } else {
        ui_log(UI_LOG_ERR, "备份槽位 3 失败: 0x%08lX", (unsigned long)res);
    }
}

static void action_restore_slot3(AppCtx *ctx) {
    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG 服务不可用，无法恢复");
        return;
    }
    if (!ctx->backup_exists) {
        ui_log(UI_LOG_WARN, "未找到备份文件 slot3_backup.bin");
        return;
    }
    if (!ui_confirm(ctx->profiles, ctx->selected, &ctx->net,
                    wifi_cfg_service_name(), ctx->backup_exists,
                    "恢复槽位 3 原始备份？",
                    "将把 slot3_backup.bin (3072B) 写回 NAND。",
                    "确认恢复原始槽位 3 配置吗？", false)) {
        ui_log(UI_LOG_INFO, "已取消恢复备份");
        return;
    }

    Result res = wifi_slot3_restore(WIFI_BACKUP_PATH);
    if (R_SUCCEEDED(res)) {
        ui_log(UI_LOG_OK, "已恢复原始槽位 3 并刷入 NAND");
    } else {
        ui_log(UI_LOG_ERR, "恢复备份失败: 0x%08lX", (unsigned long)res);
    }
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    gfxInitDefault();
    /* Enable double buffering on BOTH screens (3DSDrop anti-flicker standard). */
    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);
    osSetSpeedupEnable(true);

    bool romfs_ok = R_SUCCEEDED(romfsInit());
    if (romfs_ok) {
        font12_init("romfs:/font12.bin");
    }
    bool mcu_ok = R_SUCCEEDED(mcuHwcInit());
    ui_init(mcu_ok);

    WifiProfileList profiles;
    profiles_list_init(&profiles);

    AppCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.profiles = &profiles;

    /* 1. Initialize CFG service (cfg:i with automatic fallback to cfg:s) */
    Result cfg_res = wifi_cfg_init();
    if (R_SUCCEEDED(cfg_res)) {
        ui_log(UI_LOG_OK, "CFG 服务已就绪 (%s)", wifi_cfg_service_name());
    } else {
        ui_log(UI_LOG_ERR, "cfg:i/s 初始化失败: 0x%08lX", (unsigned long)cfg_res);
    }

    /* 2. Initialize AC:U / PTM:U / SOC:U networking services */
    Result net_res = wifi_net_init();
    if (R_SUCCEEDED(net_res)) {
        wifi_net_query_status(&ctx.net);
    } else {
        ui_log(UI_LOG_WARN, "AC 网络服务初始化失败: 0x%08lX", (unsigned long)net_res);
    }

    /* 3. Ensure SD directory & auto-backup original Slot 3 on first launch */
    profiles_ensure_dir(WIFI_MANAGER_DIR);
    if (wifi_cfg_is_ready()) {
        bool created = false;
        Result bres = wifi_slot3_backup(WIFI_BACKUP_PATH, false, &created);
        if (R_SUCCEEDED(bres) && created) {
            ui_log(UI_LOG_OK, "首次运行已自动备份原始槽位 3");
        } else if (R_FAILED(bres)) {
            ui_log(UI_LOG_WARN, "自动备份失败: 0x%08lX", (unsigned long)bres);
        }
    }
    ctx.backup_exists = wifi_slot3_backup_exists(WIFI_BACKUP_PATH);

    /* 4. Load profiles.json (auto-creates sample file if missing) */
    char load_msg[64] = {0};
    if (profiles_load_file(&profiles, WIFI_PROFILES_PATH, true, load_msg, sizeof(load_msg))) {
        ui_log(UI_LOG_OK, "已加载 %u 条 Wi-Fi 配置", (unsigned)profiles.count);
    } else {
        ui_log(UI_LOG_ERR, "加载配置失败: %s", load_msg);
    }

    /* dirty = 2 syncs BOTH front & back double-buffers on every state change. */
    int dirty = 2;
    u64 last_status_poll = osGetTime();

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_START) {
            break;
        }

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            switch (ui_hit_test_main(tp.px, tp.py)) {
                case UI_ACT_APPLY:   kDown |= KEY_A; break;
                case UI_ACT_NEW:     kDown |= KEY_X; break;
                case UI_ACT_EDIT:    kDown |= KEY_B; break;
                case UI_ACT_IMPORT:  kDown |= KEY_Y; break;
                case UI_ACT_BACKUP:  kDown |= KEY_L; break;
                case UI_ACT_RESTORE: kDown |= KEY_R; break;
                default: break;
            }
        }

        if (profiles.count > 0) {
            if (kDown & KEY_UP) {
                ctx.selected = (ctx.selected + (int)profiles.count - 1) % (int)profiles.count;
                dirty = 2;
            } else if (kDown & KEY_DOWN) {
                ctx.selected = (ctx.selected + 1) % (int)profiles.count;
                dirty = 2;
            }
        }

        if (kDown & KEY_A) {
            action_apply_and_connect(&ctx);
            gfxSetDoubleBuffering(GFX_TOP, true);
            gfxSetDoubleBuffering(GFX_BOTTOM, true);
            dirty = 2;
        } else if (kDown & KEY_X) {
            action_new_profile(&ctx);
            gfxSetDoubleBuffering(GFX_TOP, true);
            gfxSetDoubleBuffering(GFX_BOTTOM, true);
            dirty = 2;
        } else if (kDown & KEY_B) {
            action_edit_profile(&ctx);
            gfxSetDoubleBuffering(GFX_TOP, true);
            gfxSetDoubleBuffering(GFX_BOTTOM, true);
            dirty = 2;
        } else if (kDown & KEY_Y) {
            action_import_slot3(&ctx);
            dirty = 2;
        } else if (kDown & KEY_SELECT) {
            action_delete_profile(&ctx);
            dirty = 2;
        } else if (kDown & KEY_L) {
            action_backup_slot3(&ctx);
            dirty = 2;
        } else if (kDown & KEY_R) {
            action_restore_slot3(&ctx);
            dirty = 2;
        }

        /* Periodically refresh live Wi-Fi & clock/battery every 3 seconds */
        u64 now = osGetTime();
        if (now - last_status_poll >= 3000ULL) {
            last_status_poll = now;
            wifi_net_query_status(&ctx.net);
            dirty = 2;
        }

        if (dirty > 0) {
            dirty--;
            ui_render(&profiles, ctx.selected, &ctx.net,
                      wifi_cfg_service_name(), ctx.backup_exists, NULL, 0.0f);
        }

        gspWaitForVBlank();
    }

    profiles_list_free(&profiles);
    wifi_net_exit();
    wifi_cfg_exit();
    if (mcu_ok) mcuHwcExit();
    font12_exit();
    if (romfs_ok) romfsExit();
    gfxExit();
    return 0;
}
