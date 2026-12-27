#include "font12.h"
#include "profiles.h"
#include "ui.h"
#include "wifi_cfg.h"
#include <3ds.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    WifiProfileList   profiles;
    DnsPresetList     dns_presets;
    WifiSlotSummary   slots[WIFI_SLOT_COUNT];
    WifiConnectReport net;
    int               selected_profile;
    int               target_slot; /* 0..2, defaults to 2 (Slot 3) */
    u64               last_draw_ms;
    int               connecting_slot;
} AppCtx;

static UiMainState make_ui_state(const AppCtx *ctx, const char *busy_banner, float busy_prog) {
    UiMainState st;
    st.profiles         = &ctx->profiles;
    st.selected_profile = ctx->selected_profile;
    st.target_slot      = ctx->target_slot;
    st.slots            = ctx->slots;
    st.net              = &ctx->net;
    st.cfg_svc          = wifi_cfg_service_name();
    st.busy_banner      = busy_banner;
    st.busy_progress    = busy_prog;
    return st;
}

static void on_connect_progress(const char *stage, u32 elapsed_ms, u32 ac_status, void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx) return;

    u64 now = osGetTime();
    if (now - ctx->last_draw_ms < 200ULL && elapsed_ms > 0) {
        return;
    }
    ctx->last_draw_ms  = now;
    ctx->net.ac_status = ac_status;

    char banner[80];
    snprintf(banner, sizeof(banner), "正在连接槽位 %d (%lus) · 按 B 取消",
             ctx->connecting_slot + 1, (unsigned long)(elapsed_ms / 1000U));
    (void)stage;

    float prog = (float)elapsed_ms / 25000.0f;
    if (prog < 0.08f) prog = 0.08f;
    if (prog > 0.96f) prog = 0.96f;

    UiMainState st = make_ui_state(ctx, banner, prog);
    ui_render_main(&st);
}

static void save_profiles_with_log(const WifiProfileList *list) {
    char err[64] = {0};
    if (profiles_save_file(list, WIFI_PROFILES_PATH, err, sizeof(err))) {
        ui_log(UI_LOG_OK, "已保存 %u 条配置到 SD 卡", (unsigned)list->count);
    } else {
        ui_log(UI_LOG_ERR, "保存配置失败: %s", err);
    }
}

static void save_dns_with_log(const DnsPresetList *list) {
    char err[64] = {0};
    if (dns_presets_save_file(list, WIFI_DNS_PATH, err, sizeof(err))) {
        ui_log(UI_LOG_OK, "已保存 %u 条 DNS 预设", (unsigned)list->count);
    } else {
        ui_log(UI_LOG_ERR, "保存 DNS 预设失败: %s", err);
    }
}

static void run_connect_slot(AppCtx *ctx, int slot_idx) {
    ctx->connecting_slot = slot_idx;
    ctx->last_draw_ms    = 0;
    Result conn_res = wifi_net_reconnect_slot(slot_idx, &ctx->net, on_connect_progress, ctx);
    if (ctx->net.cancelled) {
        ui_log(UI_LOG_WARN, "已取消槽位 %d 连接测试", slot_idx + 1);
    } else if (R_SUCCEEDED(conn_res) && ctx->net.connected) {
        ui_log(UI_LOG_OK, "槽位 %d 连接成功! IP: %s", slot_idx + 1, ctx->net.ip_str);
    } else {
        ui_log(UI_LOG_ERR, "槽位 %d 连接失败 (0x%08lX)", slot_idx + 1, (unsigned long)ctx->net.last_error);
    }
}

static void action_apply_and_connect(AppCtx *ctx) {
    if (ctx->profiles.count == 0) {
        ui_log(UI_LOG_WARN, "没有可写入的 Wi-Fi 配置");
        return;
    }
    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG 服务不可用 (需要 cfg:i 或 cfg:s)");
        return;
    }

    int slot = ctx->target_slot;
    const WifiProfile *p = &ctx->profiles.items[ctx->selected_profile];
    char err[64] = {0};
    if (!profiles_validate(p, err, sizeof(err))) {
        ui_log(UI_LOG_ERR, "校验失败: %s", err);
        return;
    }

    /* Safety guard: confirm before overwriting non-empty Slot 1 or Slot 2.
     * Slot 3 stays 1-step instant hot-swap! */
    if (slot != WIFI_DEFAULT_SLOT_IDX && ctx->slots[slot].occupied) {
        char line1[96], line2[96];
        snprintf(line1, sizeof(line1), "槽位 %d 当前已有: %s",
                 slot + 1, (const char *)ctx->slots[slot].profile.ssid);
        snprintf(line2, sizeof(line2), "确定覆写为 \"%s\" 并立即重连吗？", (const char *)p->ssid);
        UiMainState st = make_ui_state(ctx, NULL, 0.0f);
        if (!ui_confirm(&st, "确认覆写非空槽位", line1, line2, false)) {
            ui_log(UI_LOG_INFO, "已取消覆写槽位 %d", slot + 1);
            return;
        }
    }

    char busy[80];
    snprintf(busy, sizeof(busy), "正在计算 PMK 并写入槽位 %d...", slot + 1);
    UiMainState st = make_ui_state(ctx, busy, 0.25f);
    ui_render_main_sync(&st);

    Result res = wifi_slot_apply_and_commit(slot, p);
    wifi_slots_load_all(ctx->slots);

    if (R_FAILED(res)) {
        ui_log(UI_LOG_ERR, "写入槽位 %d 失败: 0x%08lX", slot + 1, (unsigned long)res);
        return;
    }

    ui_log(UI_LOG_OK, "槽位 %d 已写入并刷入 NAND，开始重连...", slot + 1);
    run_connect_slot(ctx, slot);
}

static void action_new_profile(AppCtx *ctx) {
    WifiProfile p;
    if (!ui_run_profile_editor(&p, false, NULL, &ctx->dns_presets,
                               wifi_cfg_service_name(), ctx->target_slot)) {
        ui_log(UI_LOG_INFO, "已取消新建配置");
        return;
    }
    if (!profiles_list_add(&ctx->profiles, &p)) {
        ui_log(UI_LOG_ERR, "内存不足，无法新增配置");
        return;
    }
    ctx->selected_profile = (int)ctx->profiles.count - 1;
    save_profiles_with_log(&ctx->profiles);
}

static void action_edit_profile(AppCtx *ctx) {
    if (ctx->profiles.count == 0) {
        ui_log(UI_LOG_WARN, "暂无配置可编辑");
        return;
    }
    WifiProfile p = ctx->profiles.items[ctx->selected_profile];
    if (!ui_run_profile_editor(&p, true, NULL, &ctx->dns_presets,
                               wifi_cfg_service_name(), ctx->target_slot)) {
        ui_log(UI_LOG_INFO, "已取消编辑");
        return;
    }
    ctx->profiles.items[ctx->selected_profile] = p;
    save_profiles_with_log(&ctx->profiles);
}

static void action_delete_profile(AppCtx *ctx) {
    if (ctx->profiles.count == 0) {
        ui_log(UI_LOG_WARN, "暂无配置可删除");
        return;
    }
    const WifiProfile *p = &ctx->profiles.items[ctx->selected_profile];
    char line1[96];
    snprintf(line1, sizeof(line1), "是否删除配置 \"%s\"？", p->name);
    UiMainState st = make_ui_state(ctx, NULL, 0.0f);
    if (!ui_confirm(&st, "确认删除 Wi-Fi 配置", line1,
                    "删除后将立即更新 SD 卡上的 profiles.json。", true)) {
        ui_log(UI_LOG_INFO, "已取消删除");
        return;
    }
    profiles_list_remove(&ctx->profiles, (size_t)ctx->selected_profile);
    if (ctx->selected_profile >= (int)ctx->profiles.count && ctx->selected_profile > 0) {
        ctx->selected_profile--;
    }
    ui_log(UI_LOG_OK, "已删除选中的 Wi-Fi 配置");
    save_profiles_with_log(&ctx->profiles);
}

/* Dispatch handler for the 2-tab Slot & Quick DNS Hub */
static bool on_hub_dispatch(UiHubOp op, int scope_or_slot, int preset_idx, void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx) return false;

    switch (op) {
        case UI_HUB_APPLY_DNS: {
            if (!wifi_cfg_is_ready()) {
                ui_log(UI_LOG_ERR, "CFG 服务不可用，无法修改 DNS");
                return false;
            }
            if (preset_idx < 0 || preset_idx >= (int)ctx->dns_presets.count) return false;
            const DnsPreset *dp = &ctx->dns_presets.items[preset_idx];

            if (scope_or_slot == 3) {
                int cnt = 0;
                Result r = wifi_slots_apply_dns_all(dp, &cnt);
                wifi_slots_load_all(ctx->slots);
                if (R_SUCCEEDED(r)) {
                    ui_log(UI_LOG_OK, "已将 [%s] 应用到全部 %d 个有效槽位", dp->name, cnt);
                } else {
                    ui_log(UI_LOG_ERR, "应用到全部槽位失败: 0x%08lX", (unsigned long)r);
                }
            } else {
                Result r = wifi_slot_apply_dns_commit(scope_or_slot, dp);
                wifi_slots_load_all(ctx->slots);
                if (R_SUCCEEDED(r)) {
                    ui_log(UI_LOG_OK, "槽位 %d DNS 已切换为 [%s]", scope_or_slot + 1, dp->name);
                } else if (r == -6) {
                    ui_log(UI_LOG_WARN, "槽位 %d 为空，无法单独修改 DNS", scope_or_slot + 1);
                } else {
                    ui_log(UI_LOG_ERR, "槽位 %d 修改 DNS 失败: 0x%08lX", scope_or_slot + 1, (unsigned long)r);
                }
            }
            return false;
        }

        case UI_HUB_ADD_DNS: {
            DnsPreset np;
            UiMainState st = make_ui_state(ctx, NULL, 0.0f);
            if (ui_prompt_new_dns_preset(&st, &np)) {
                if (dns_list_add(&ctx->dns_presets, &np)) {
                    save_dns_with_log(&ctx->dns_presets);
                }
            }
            return false;
        }

        case UI_HUB_DEL_DNS: {
            if (preset_idx < 0 || preset_idx >= (int)ctx->dns_presets.count) return false;
            if (ctx->dns_presets.count <= 1) {
                ui_log(UI_LOG_WARN, "至少需保留 1 条 DNS 预设");
                return false;
            }
            char line1[96];
            snprintf(line1, sizeof(line1), "是否删除 DNS 预设 \"%s\"？",
                     ctx->dns_presets.items[preset_idx].name);
            UiMainState st = make_ui_state(ctx, NULL, 0.0f);
            if (ui_confirm(&st, "确认删除 DNS 预设", line1, "将同步更新 dns_presets.json。", true)) {
                dns_list_remove(&ctx->dns_presets, (size_t)preset_idx);
                save_dns_with_log(&ctx->dns_presets);
            }
            return false;
        }

        case UI_HUB_EDIT_SLOT: {
            if (!wifi_cfg_is_ready()) {
                ui_log(UI_LOG_ERR, "CFG 服务不可用，无法编辑自带槽位");
                return false;
            }
            WifiProfile draft;
            bool had_data = ctx->slots[scope_or_slot].occupied;
            if (had_data) {
                draft = ctx->slots[scope_or_slot].profile;
            } else {
                profiles_init_default(&draft);
            }

            char title[64];
            snprintf(title, sizeof(title), "直接编辑主机内置 槽位 %d", scope_or_slot + 1);
            if (!ui_run_profile_editor(&draft, had_data, title, &ctx->dns_presets,
                                       wifi_cfg_service_name(), scope_or_slot)) {
                ui_log(UI_LOG_INFO, "已取消编辑槽位 %d", scope_or_slot + 1);
                return false;
            }

            Result r = wifi_slot_apply_and_commit(scope_or_slot, &draft);
            wifi_slots_load_all(ctx->slots);
            if (R_SUCCEEDED(r)) {
                ui_log(UI_LOG_OK, "已将修改直接写入 NAND 槽位 %d!", scope_or_slot + 1);
            } else {
                ui_log(UI_LOG_ERR, "写回槽位 %d 失败: 0x%08lX", scope_or_slot + 1, (unsigned long)r);
            }
            return false;
        }

        case UI_HUB_CONNECT_SLOT: {
            if (!ctx->slots[scope_or_slot].occupied) {
                ui_log(UI_LOG_WARN, "槽位 %d 为空，无法连接测试", scope_or_slot + 1);
                return false;
            }
            run_connect_slot(ctx, scope_or_slot);
            return true;
        }

        case UI_HUB_IMPORT_SLOT: {
            if (!wifi_cfg_is_ready()) {
                ui_log(UI_LOG_ERR, "CFG 服务不可用");
                return false;
            }
            WifiProfile imported;
            Result r = wifi_slot_import_profile(scope_or_slot, &imported);
            if (R_FAILED(r)) {
                ui_log(UI_LOG_WARN, "槽位 %d 为空或读取失败 (0x%08lX)", scope_or_slot + 1, (unsigned long)r);
                return false;
            }
            if (profiles_list_add(&ctx->profiles, &imported)) {
                ctx->selected_profile = (int)ctx->profiles.count - 1;
                ui_log(UI_LOG_OK, "已从槽位 %d 导入: %s", scope_or_slot + 1, (const char *)imported.ssid);
                save_profiles_with_log(&ctx->profiles);
            }
            return false;
        }

        case UI_HUB_BACKUP_SLOT: {
            if (!wifi_cfg_is_ready()) {
                ui_log(UI_LOG_ERR, "CFG 服务不可用");
                return false;
            }
            if (ctx->slots[scope_or_slot].backup_exists) {
                char l1[96];
                snprintf(l1, sizeof(l1), "slot%d_backup.bin 已存在。", scope_or_slot + 1);
                UiMainState st = make_ui_state(ctx, NULL, 0.0f);
                if (!ui_confirm(&st, "覆盖已有槽位备份？", l1,
                                "确定用当前 NAND 槽位数据覆盖备份吗？", false)) {
                    return false;
                }
            }
            Result r = wifi_slot_backup(scope_or_slot, true, NULL);
            wifi_slots_load_all(ctx->slots);
            if (R_SUCCEEDED(r)) {
                ui_log(UI_LOG_OK, "已备份槽位 %d (3072B) 到 SD 卡", scope_or_slot + 1);
            } else {
                ui_log(UI_LOG_ERR, "备份槽位 %d 失败: 0x%08lX", scope_or_slot + 1, (unsigned long)r);
            }
            return false;
        }

        case UI_HUB_RESTORE_SLOT: {
            if (!wifi_cfg_is_ready()) {
                ui_log(UI_LOG_ERR, "CFG 服务不可用");
                return false;
            }
            if (!ctx->slots[scope_or_slot].backup_exists) {
                ui_log(UI_LOG_WARN, "未找到 slot%d_backup.bin 备份", scope_or_slot + 1);
                return false;
            }
            char l1[96];
            snprintf(l1, sizeof(l1), "将把 slot%d_backup.bin 写回 NAND 槽位 %d。",
                     scope_or_slot + 1, scope_or_slot + 1);
            UiMainState st = make_ui_state(ctx, NULL, 0.0f);
            if (!ui_confirm(&st, "恢复原始槽位备份", l1, "确定恢复吗？", false)) {
                return false;
            }
            Result r = wifi_slot_restore(scope_or_slot);
            wifi_slots_load_all(ctx->slots);
            if (R_SUCCEEDED(r)) {
                ui_log(UI_LOG_OK, "已恢复槽位 %d 备份并刷入 NAND", scope_or_slot + 1);
            } else {
                ui_log(UI_LOG_ERR, "恢复槽位 %d 失败: 0x%08lX", scope_or_slot + 1, (unsigned long)r);
            }
            return false;
        }

        case UI_HUB_CLEAR_SLOT: {
            if (!wifi_cfg_is_ready()) {
                ui_log(UI_LOG_ERR, "CFG 服务不可用");
                return false;
            }
            char l1[96];
            snprintf(l1, sizeof(l1), "是否清空 NAND 槽位 %d？(SD 备份会保留)", scope_or_slot + 1);
            UiMainState st = make_ui_state(ctx, NULL, 0.0f);
            if (!ui_confirm(&st, "清空 NAND Wi-Fi 槽位", l1, "清空后该槽位将变为空槽位。", true)) {
                return false;
            }
            Result r = wifi_slot_clear_commit(scope_or_slot);
            wifi_slots_load_all(ctx->slots);
            if (R_SUCCEEDED(r)) {
                ui_log(UI_LOG_OK, "已清空 NAND 槽位 %d", scope_or_slot + 1);
            } else {
                ui_log(UI_LOG_ERR, "清空槽位 %d 失败: 0x%08lX", scope_or_slot + 1, (unsigned long)r);
            }
            return false;
        }

        default:
            return false;
    }
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    gfxInitDefault();
    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);
    osSetSpeedupEnable(true);

    bool romfs_ok = R_SUCCEEDED(romfsInit());
    if (romfs_ok) {
        font12_init("romfs:/font12.bin");
    }
    bool mcu_ok = R_SUCCEEDED(mcuHwcInit());
    ui_init(mcu_ok);

    AppCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    profiles_list_init(&ctx.profiles);
    dns_list_init(&ctx.dns_presets);
    ctx.target_slot = WIFI_DEFAULT_SLOT_IDX; /* Default target: Slot 3 */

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

    /* 3. Auto-backup all 3 original NAND slots on first launch & load their live summaries */
    profiles_ensure_dir(WIFI_MANAGER_DIR);
    if (wifi_cfg_is_ready()) {
        int backed = 0;
        for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
            bool created = false;
            if (R_SUCCEEDED(wifi_slot_backup(i, false, &created)) && created) {
                backed++;
            }
        }
        if (backed > 0) {
            ui_log(UI_LOG_OK, "首次运行已自动备份 %d 个原始槽位", backed);
        }
    }
    wifi_slots_load_all(ctx.slots);

    /* 4. Load profiles.json; if missing (first run), auto-copy 3DS built-in Slot 1~3 as initial entries! */
    char err[64] = {0};
    if (!profiles_file_exists(WIFI_PROFILES_PATH)) {
        int copied = 0;
        for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
            if (ctx.slots[i].occupied) {
                profiles_list_add(&ctx.profiles, &ctx.slots[i].profile);
                copied++;
            }
        }
        profiles_save_file(&ctx.profiles, WIFI_PROFILES_PATH, err, sizeof(err));
        if (copied > 0) {
            ui_log(UI_LOG_OK, "首次启动已自动复制内置 %d 个 Wi-Fi 到配置库", copied);
        } else {
            ui_log(UI_LOG_INFO, "内置三槽位均为空，请点击 [+ 新建 Wi-Fi 配置]");
        }
    } else if (profiles_load_file(&ctx.profiles, WIFI_PROFILES_PATH, err, sizeof(err))) {
        ui_log(UI_LOG_OK, "已加载 %u 条 Wi-Fi 配置 (默认目标: 槽位 3)", (unsigned)ctx.profiles.count);
    } else {
        ui_log(UI_LOG_ERR, "加载配置失败: %s", err);
    }

    dns_presets_load_file(&ctx.dns_presets, WIFI_DNS_PATH, true, err, sizeof(err));

    int dirty = 2;
    u64 last_status_poll = osGetTime();

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_START) break;

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            int tapped_row = -1;
            UiTouchAction act = ui_hit_test_main(tp.px, tp.py,
                                                 (int)ctx.profiles.count,
                                                 ctx.selected_profile,
                                                 &tapped_row);
            switch (act) {
                case UI_ACT_NEW:
                    action_new_profile(&ctx);
                    gfxSetDoubleBuffering(GFX_TOP, true);
                    gfxSetDoubleBuffering(GFX_BOTTOM, true);
                    dirty = 2;
                    break;
                case UI_ACT_HUB:
                    kDown |= KEY_Y;
                    break;
                case UI_ACT_ROW:
                    if (tapped_row >= 0 && tapped_row < (int)ctx.profiles.count) {
                        ctx.selected_profile = tapped_row;
                        dirty = 2;
                    }
                    break;
                default:
                    break;
            }
        }

        if (ctx.profiles.count > 0) {
            if (kDown & KEY_UP) {
                ctx.selected_profile = (ctx.selected_profile + (int)ctx.profiles.count - 1) % (int)ctx.profiles.count;
                dirty = 2;
            } else if (kDown & KEY_DOWN) {
                ctx.selected_profile = (ctx.selected_profile + 1) % (int)ctx.profiles.count;
                dirty = 2;
            }
        }

        /* Left/Right or L/R switches target NAND slot (1 -> 2 -> 3) */
        if (kDown & (KEY_LEFT | KEY_L)) {
            ctx.target_slot = (ctx.target_slot + WIFI_SLOT_COUNT - 1) % WIFI_SLOT_COUNT;
            dirty = 2;
        } else if (kDown & (KEY_RIGHT | KEY_R)) {
            ctx.target_slot = (ctx.target_slot + 1) % WIFI_SLOT_COUNT;
            dirty = 2;
        }

        if (kDown & KEY_A) {
            action_apply_and_connect(&ctx);
            gfxSetDoubleBuffering(GFX_TOP, true);
            gfxSetDoubleBuffering(GFX_BOTTOM, true);
            dirty = 2;
        } else if (kDown & KEY_X) {
            action_edit_profile(&ctx);
            gfxSetDoubleBuffering(GFX_TOP, true);
            gfxSetDoubleBuffering(GFX_BOTTOM, true);
            dirty = 2;
        } else if (kDown & KEY_Y) {
            UiMainState st = make_ui_state(&ctx, NULL, 0.0f);
            ui_run_slot_dns_hub(&st, &ctx.dns_presets, &ctx.target_slot, on_hub_dispatch, &ctx);
            wifi_slots_load_all(ctx.slots);
            gfxSetDoubleBuffering(GFX_TOP, true);
            gfxSetDoubleBuffering(GFX_BOTTOM, true);
            dirty = 2;
        } else if (kDown & KEY_SELECT) {
            action_delete_profile(&ctx);
            dirty = 2;
        }

        u64 now = osGetTime();
        if (now - last_status_poll >= 3000ULL) {
            last_status_poll = now;
            wifi_net_query_status(&ctx.net);
            dirty = 2;
        }

        if (dirty > 0) {
            dirty--;
            UiMainState st = make_ui_state(&ctx, NULL, 0.0f);
            ui_render_main(&st);
        }

        gspWaitForVBlank();
    }

    profiles_list_free(&ctx.profiles);
    dns_list_free(&ctx.dns_presets);
    wifi_net_exit();
    wifi_cfg_exit();
    if (mcu_ok) mcuHwcExit();
    font12_exit();
    if (romfs_ok) romfsExit();
    gfxExit();
    return 0;
}
