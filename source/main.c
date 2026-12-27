#include "font12.h"
#include "profiles.h"
#include "ui.h"
#include "wifi_cfg.h"
#include <3ds.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    WifiProfileList   profiles;     /* SD overflow/backup profiles (unified rows 3+) */
    DnsPresetList     dns_presets;
    WifiSlotSummary   slots[WIFI_SLOT_COUNT];
    WifiConnectReport net;
    int               selected_row; /* 0..2 = NAND Slots 1..3, 3+ = SD profiles */
    int               target_slot;  /* 0..2, defaults to 2 (Slot 3) */
    u64               last_draw_ms;
    int               connecting_slot;
} AppCtx;

static int total_unified_rows(const AppCtx *ctx) {
    return WIFI_SLOT_COUNT + (int)ctx->profiles.count;
}

static void clamp_selected_row(AppCtx *ctx) {
    int tot = total_unified_rows(ctx);
    if (ctx->selected_row < 0) ctx->selected_row = 0;
    if (ctx->selected_row >= tot) ctx->selected_row = tot - 1;
}

static UiMainState make_ui_state(const AppCtx *ctx, const char *busy_banner, float busy_prog) {
    UiMainState st;
    st.profiles      = &ctx->profiles;
    st.selected_row  = ctx->selected_row;
    st.target_slot   = ctx->target_slot;
    st.slots         = ctx->slots;
    st.net           = &ctx->net;
    st.cfg_svc       = wifi_cfg_service_name();
    st.aci_ready     = wifi_aci_is_ready();
    st.busy_banner   = busy_banner;
    st.busy_progress = busy_prog;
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

static void save_profiles_with_log(const WifiProfileList *list, bool quiet_ok) {
    char err[64] = {0};
    if (profiles_save_file(list, WIFI_PROFILES_PATH, err, sizeof(err))) {
        if (!quiet_ok) {
            ui_log(UI_LOG_OK, "已保存 %u 条备选配置到 SD 卡", (unsigned)list->count);
        }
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
    if (slot_idx < 0 || slot_idx >= WIFI_SLOT_COUNT) return;
    if (!ctx->slots[slot_idx].occupied) {
        ui_log(UI_LOG_WARN, "槽位 %d 为空，无法连接", slot_idx + 1);
        return;
    }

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

/* [A] on unified list:
 *   Rows 0..2 -> Connect directly to that NAND slot
 *   Rows 3+   -> Swap/promote into target_slot (auto-archiving displaced slot to END of SD list) & connect */
static void action_activate_row(AppCtx *ctx) {
    if (ctx->selected_row < WIFI_SLOT_COUNT) {
        if (!ctx->slots[ctx->selected_row].occupied) {
            ui_log(UI_LOG_WARN, "槽位 %d 为空，请按 X 新建或选下方备选按 A 换入",
                   ctx->selected_row + 1);
            return;
        }
        run_connect_slot(ctx, ctx->selected_row);
        return;
    }

    int sd_idx = ctx->selected_row - WIFI_SLOT_COUNT;
    if (sd_idx < 0 || sd_idx >= (int)ctx->profiles.count) return;

    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG 服务不可用 (需要 cfg:i 或 cfg:s)");
        return;
    }

    int slot = ctx->target_slot;
    WifiProfile promoted = ctx->profiles.items[sd_idx];
    char err[64] = {0};
    if (!profiles_validate(&promoted, err, sizeof(err))) {
        ui_log(UI_LOG_ERR, "校验失败: %s", err);
        return;
    }

    bool had_old = ctx->slots[slot].occupied;
    WifiProfile old_slot_prof;
    if (had_old) {
        old_slot_prof = ctx->slots[slot].profile;
    }

    /* Safety guard: confirm before overwriting non-empty Slot 1 or Slot 2.
     * Slot 3 stays 1-step instant hot-swap! */
    if (slot != WIFI_DEFAULT_SLOT_IDX && had_old) {
        char line1[96], line2[96];
        snprintf(line1, sizeof(line1), "槽位 %d 当前已有: %s",
                 slot + 1, (const char *)old_slot_prof.ssid);
        snprintf(line2, sizeof(line2), "换入 \"%s\"？原配置将自动归档至末尾。",
                 (const char *)promoted.ssid);
        UiMainState st = make_ui_state(ctx, NULL, 0.0f);
        if (!ui_confirm(&st, "确认换入非空槽位", line1, line2, false)) {
            ui_log(UI_LOG_INFO, "已取消换入槽位 %d", slot + 1);
            return;
        }
    }

    char busy[80];
    snprintf(busy, sizeof(busy), "正在写入槽位 %d 并刷新系统缓存...", slot + 1);
    UiMainState st = make_ui_state(ctx, busy, 0.25f);
    ui_render_main_sync(&st);

    Result res = wifi_slot_apply_and_commit(slot, &promoted);
    wifi_slots_load_all(ctx->slots);

    if (R_FAILED(res)) {
        ui_log(UI_LOG_ERR, "写入槽位 %d 失败: 0x%08lX", slot + 1, (unsigned long)res);
        return;
    }

    /* Remove promoted profile from SD bench, then auto-archive displaced slot to END if not duplicate */
    profiles_list_remove(&ctx->profiles, (size_t)sd_idx);
    bool archived = false;
    if (had_old) {
        bool same_ssid = (old_slot_prof.ssid_len == promoted.ssid_len &&
                          memcmp(old_slot_prof.ssid, promoted.ssid, promoted.ssid_len) == 0);
        if (!same_ssid &&
            profiles_list_find_by_ssid(&ctx->profiles, old_slot_prof.ssid, old_slot_prof.ssid_len) < 0) {
            if (profiles_list_add(&ctx->profiles, &old_slot_prof)) {
                archived = true;
            }
        }
    }
    save_profiles_with_log(&ctx->profiles, true);

    ctx->selected_row = slot;
    if (archived) {
        ui_log(UI_LOG_OK, "已换入槽位 %d (原 [%s] 已归档至末尾)，开始连接...",
               slot + 1, (const char *)old_slot_prof.ssid);
    } else {
        ui_log(UI_LOG_OK, "已写入槽位 %d 并同步缓存，开始连接...", slot + 1);
    }

    run_connect_slot(ctx, slot);
}

/* [L / R] WYSIWYG Unified List Reordering (Strategy A):
 *   dir = -1 (L, move up) or +1 (R, move down). */
static void action_move_row(AppCtx *ctx, int dir) {
    int tot = total_unified_rows(ctx);
    int cur = ctx->selected_row;

    /* Special case: pushing occupied Slot 3 down when SD list is empty archives it to SD #4 */
    if (dir > 0 && cur == WIFI_SLOT_COUNT - 1 && ctx->profiles.count == 0) {
        if (!ctx->slots[2].occupied) return;
        if (!wifi_cfg_is_ready()) {
            ui_log(UI_LOG_ERR, "CFG 服务不可用");
            return;
        }
        WifiProfile moved = ctx->slots[2].profile;
        if (!profiles_list_add(&ctx->profiles, &moved)) {
            ui_log(UI_LOG_ERR, "内存不足，无法移入备选列表");
            return;
        }
        Result r = wifi_slot_clear_commit(2);
        wifi_slots_load_all(ctx->slots);
        if (R_FAILED(r)) {
            profiles_list_remove(&ctx->profiles, ctx->profiles.count - 1);
            ui_log(UI_LOG_ERR, "移出槽位 3 失败: 0x%08lX", (unsigned long)r);
            return;
        }
        save_profiles_with_log(&ctx->profiles, true);
        ctx->selected_row = WIFI_SLOT_COUNT;
        ui_log(UI_LOG_OK, "已将 [%s] 移至备选 #4", (const char *)moved.ssid);
        return;
    }

    int dst = cur + dir;
    if (dst < 0 || dst >= tot) return;

    int a = (cur < dst) ? cur : dst;
    int b = (cur < dst) ? dst : cur;

    /* Case 1: Swap two NAND slots (0..2) */
    if (a < WIFI_SLOT_COUNT && b < WIFI_SLOT_COUNT) {
        if (!wifi_cfg_is_ready()) {
            ui_log(UI_LOG_ERR, "CFG 服务不可用");
            return;
        }
        Result r = wifi_slot_swap_nand(a, b);
        wifi_slots_load_all(ctx->slots);
        if (R_SUCCEEDED(r)) {
            ctx->selected_row = dst;
            ui_log(UI_LOG_OK, "已交换 槽位 %d 与 槽位 %d", a + 1, b + 1);
        } else {
            ui_log(UI_LOG_ERR, "交换槽位失败: 0x%08lX", (unsigned long)r);
        }
        return;
    }

    /* Case 2: Swap across Slot 3 (row 2) <-> SD #4 (row 3) */
    if (a == WIFI_SLOT_COUNT - 1 && b == WIFI_SLOT_COUNT) {
        if (!wifi_cfg_is_ready()) {
            ui_log(UI_LOG_ERR, "CFG 服务不可用");
            return;
        }
        if (ctx->profiles.count == 0) return;

        WifiProfile sd0 = ctx->profiles.items[0];
        bool slot3_occ  = ctx->slots[2].occupied;
        WifiProfile old_slot3;
        if (slot3_occ) old_slot3 = ctx->slots[2].profile;

        Result r = wifi_slot_apply_and_commit(2, &sd0);
        wifi_slots_load_all(ctx->slots);
        if (R_FAILED(r)) {
            ui_log(UI_LOG_ERR, "写入槽位 3 失败: 0x%08lX", (unsigned long)r);
            return;
        }

        if (slot3_occ) {
            /* Put displaced Slot 3 at SD index 0 (unless already duplicated elsewhere in SD) */
            profiles_list_remove(&ctx->profiles, 0);
            if (profiles_list_find_by_ssid(&ctx->profiles, old_slot3.ssid, old_slot3.ssid_len) < 0) {
                profiles_list_insert(&ctx->profiles, 0, &old_slot3);
            }
        } else {
            /* Slot 3 was empty: move SD #4 into Slot 3 cleanly */
            profiles_list_remove(&ctx->profiles, 0);
        }

        save_profiles_with_log(&ctx->profiles, true);
        ctx->selected_row = dst;
        clamp_selected_row(ctx);
        ui_log(UI_LOG_OK, "已将 [%s] 移入槽位 3", (const char *)sd0.ssid);
        return;
    }

    /* Case 3: Reorder inside SD overflow list (3+) — zero NAND writes! */
    if (a >= WIFI_SLOT_COUNT && b >= WIFI_SLOT_COUNT) {
        size_t sa = (size_t)(a - WIFI_SLOT_COUNT);
        size_t sb = (size_t)(b - WIFI_SLOT_COUNT);
        if (profiles_list_swap(&ctx->profiles, sa, sb)) {
            ctx->selected_row = dst;
            save_profiles_with_log(&ctx->profiles, true);
            ui_log(UI_LOG_INFO, "已调整备选排序 (#%d <-> #%d)", a + 1, b + 1);
        }
    }
}

/* Touch [+ 新建 Wi-Fi]: always adds a new profile to the SD overflow list (#4+) */
static void action_new_profile(AppCtx *ctx) {
    WifiProfile p;
    if (!ui_run_profile_editor(&p, false, NULL, &ctx->dns_presets,
                               wifi_cfg_service_name(), ctx->target_slot)) {
        ui_log(UI_LOG_INFO, "已取消新建 Wi-Fi");
        return;
    }
    if (!profiles_list_add(&ctx->profiles, &p)) {
        ui_log(UI_LOG_ERR, "内存不足，无法新增配置");
        return;
    }
    ctx->selected_row = WIFI_SLOT_COUNT + (int)ctx->profiles.count - 1;
    save_profiles_with_log(&ctx->profiles, false);
}

/* [X] Edit selected row (Rows 0..2 edit NAND directly; Rows 3+ edit SD profile) */
static void action_edit_row(AppCtx *ctx) {
    if (ctx->selected_row < WIFI_SLOT_COUNT) {
        if (!wifi_cfg_is_ready()) {
            ui_log(UI_LOG_ERR, "CFG 服务不可用，无法编辑内置槽位");
            return;
        }
        int slot = ctx->selected_row;
        WifiProfile draft;
        bool had_data = ctx->slots[slot].occupied;
        if (had_data) {
            draft = ctx->slots[slot].profile;
        } else {
            profiles_init_default(&draft);
        }

        char title[64];
        snprintf(title, sizeof(title), had_data ? "编辑内置 槽位 %d" : "在内置 槽位 %d 新建 Wi-Fi",
                 slot + 1);
        if (!ui_run_profile_editor(&draft, had_data, title, &ctx->dns_presets,
                                   wifi_cfg_service_name(), slot)) {
            ui_log(UI_LOG_INFO, "已取消编辑槽位 %d", slot + 1);
            return;
        }

        Result r = wifi_slot_apply_and_commit(slot, &draft);
        wifi_slots_load_all(ctx->slots);
        if (R_SUCCEEDED(r)) {
            ui_log(UI_LOG_OK, "槽位 %d 已保存并同步系统缓存!", slot + 1);
        } else {
            ui_log(UI_LOG_ERR, "写回槽位 %d 失败: 0x%08lX", slot + 1, (unsigned long)r);
        }
        return;
    }

    int sd_idx = ctx->selected_row - WIFI_SLOT_COUNT;
    if (sd_idx < 0 || sd_idx >= (int)ctx->profiles.count) return;

    WifiProfile p = ctx->profiles.items[sd_idx];
    if (!ui_run_profile_editor(&p, true, NULL, &ctx->dns_presets,
                               wifi_cfg_service_name(), ctx->target_slot)) {
        ui_log(UI_LOG_INFO, "已取消编辑");
        return;
    }
    ctx->profiles.items[sd_idx] = p;
    save_profiles_with_log(&ctx->profiles, false);
}

/* [SELECT] Delete / Clear selected row with confirmation */
static void action_delete_row(AppCtx *ctx) {
    if (ctx->selected_row < WIFI_SLOT_COUNT) {
        int slot = ctx->selected_row;
        if (!ctx->slots[slot].occupied) {
            ui_log(UI_LOG_INFO, "槽位 %d 已经是空的", slot + 1);
            return;
        }
        if (!wifi_cfg_is_ready()) {
            ui_log(UI_LOG_ERR, "CFG 服务不可用");
            return;
        }
        char l1[96];
        snprintf(l1, sizeof(l1), "是否清空内置 槽位 %d (%s)？",
                 slot + 1, (const char *)ctx->slots[slot].profile.ssid);
        UiMainState st = make_ui_state(ctx, NULL, 0.0f);
        if (!ui_confirm(&st, "确认清空内置槽位", l1,
                        "清空后该槽位变为空槽位 (SD 原始备份会保留)。", true)) {
            ui_log(UI_LOG_INFO, "已取消清空槽位 %d", slot + 1);
            return;
        }
        Result r = wifi_slot_clear_commit(slot);
        wifi_slots_load_all(ctx->slots);
        if (R_SUCCEEDED(r)) {
            ui_log(UI_LOG_OK, "已清空槽位 %d 并刷新缓存", slot + 1);
        } else {
            ui_log(UI_LOG_ERR, "清空槽位 %d 失败: 0x%08lX", slot + 1, (unsigned long)r);
        }
        return;
    }

    int sd_idx = ctx->selected_row - WIFI_SLOT_COUNT;
    if (sd_idx < 0 || sd_idx >= (int)ctx->profiles.count) return;

    const WifiProfile *p = &ctx->profiles.items[sd_idx];
    char line1[96];
    snprintf(line1, sizeof(line1), "是否删除备选配置 \"%s\"？", (const char *)p->ssid);
    UiMainState st = make_ui_state(ctx, NULL, 0.0f);
    if (!ui_confirm(&st, "确认删除备选 Wi-Fi", line1,
                    "删除后将立即更新 SD 卡上的 profiles.json。", true)) {
        ui_log(UI_LOG_INFO, "已取消删除");
        return;
    }
    profiles_list_remove(&ctx->profiles, (size_t)sd_idx);
    clamp_selected_row(ctx);
    ui_log(UI_LOG_OK, "已删除选中的备选 Wi-Fi");
    save_profiles_with_log(&ctx->profiles, true);
}

/* Dispatch handler for dedicated Quick DNS screen */
static void on_dns_dispatch(UiDnsOp op, int scope, int preset_idx, void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx) return;

    switch (op) {
        case UI_DNS_APPLY: {
            if (!wifi_cfg_is_ready()) {
                ui_log(UI_LOG_ERR, "CFG 服务不可用，无法修改 DNS");
                return;
            }
            if (preset_idx < 0 || preset_idx >= (int)ctx->dns_presets.count) return;
            const DnsPreset *dp = &ctx->dns_presets.items[preset_idx];

            if (scope == 3) {
                int cnt = 0;
                Result r = wifi_slots_apply_dns_all(dp, &cnt);
                wifi_slots_load_all(ctx->slots);
                if (R_SUCCEEDED(r)) {
                    ui_log(UI_LOG_OK, "已将 [%s] 应用到全部 %d 个有效槽位", dp->name, cnt);
                } else {
                    ui_log(UI_LOG_ERR, "应用到全部槽位失败: 0x%08lX", (unsigned long)r);
                }
            } else {
                Result r = wifi_slot_apply_dns_commit(scope, dp);
                wifi_slots_load_all(ctx->slots);
                if (R_SUCCEEDED(r)) {
                    ui_log(UI_LOG_OK, "槽位 %d DNS 已切换为 [%s]", scope + 1, dp->name);
                } else if (r == -6) {
                    ui_log(UI_LOG_WARN, "槽位 %d 为空，无法单独修改 DNS", scope + 1);
                } else {
                    ui_log(UI_LOG_ERR, "槽位 %d 修改 DNS 失败: 0x%08lX", scope + 1, (unsigned long)r);
                }
            }
            break;
        }

        case UI_DNS_ADD: {
            DnsPreset np;
            UiMainState st = make_ui_state(ctx, NULL, 0.0f);
            if (ui_prompt_new_dns_preset(&st, &np)) {
                if (dns_list_add(&ctx->dns_presets, &np)) {
                    save_dns_with_log(&ctx->dns_presets);
                }
            }
            break;
        }

        case UI_DNS_DEL: {
            if (preset_idx < 0 || preset_idx >= (int)ctx->dns_presets.count) return;
            if (ctx->dns_presets.count <= 1) {
                ui_log(UI_LOG_WARN, "至少需保留 1 条 DNS 预设");
                return;
            }
            char line1[96];
            snprintf(line1, sizeof(line1), "是否删除 DNS 预设 \"%s\"？",
                     ctx->dns_presets.items[preset_idx].name);
            UiMainState st = make_ui_state(ctx, NULL, 0.0f);
            if (ui_confirm(&st, "确认删除 DNS 预设", line1, "将同步更新 dns_presets.json。", true)) {
                dns_list_remove(&ctx->dns_presets, (size_t)preset_idx);
                save_dns_with_log(&ctx->dns_presets);
            }
            break;
        }
    }
}

/* Dispatch handler for Backup / Restore modal (both with confirmation) */
static void on_backup_dispatch(UiBackupOp op, int slot_idx, void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx) return;

    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG 服务不可用");
        return;
    }

    if (op == UI_BKP_BACKUP) {
        char l1[96];
        snprintf(l1, sizeof(l1),
                 ctx->slots[slot_idx].backup_exists
                     ? "slot%d_backup.bin 已存在，确定覆盖备份吗？"
                     : "将槽位 %d 当前 NAND 数据备份到 SD 卡？",
                 slot_idx + 1);
        UiMainState st = make_ui_state(ctx, NULL, 0.0f);
        if (!ui_confirm(&st, "确认备份槽位", l1,
                        "备份文件保存于 /3ds/wifi-manager/ 目录。", false)) {
            return;
        }
        Result r = wifi_slot_backup(slot_idx, true, NULL);
        wifi_slots_load_all(ctx->slots);
        if (R_SUCCEEDED(r)) {
            ui_log(UI_LOG_OK, "已备份槽位 %d (3072B) 到 SD 卡", slot_idx + 1);
        } else {
            ui_log(UI_LOG_ERR, "备份槽位 %d 失败: 0x%08lX", slot_idx + 1, (unsigned long)r);
        }
    } else if (op == UI_BKP_RESTORE) {
        if (!ctx->slots[slot_idx].backup_exists) {
            ui_log(UI_LOG_WARN, "未找到 slot%d_backup.bin 备份", slot_idx + 1);
            return;
        }
        char l1[96];
        snprintf(l1, sizeof(l1), "将把 slot%d_backup.bin 写回 NAND 槽位 %d。",
                 slot_idx + 1, slot_idx + 1);
        UiMainState st = make_ui_state(ctx, NULL, 0.0f);
        if (!ui_confirm(&st, "确认恢复原始槽位备份", l1,
                        "确定覆盖当前槽位并立即同步缓存吗？", true)) {
            return;
        }
        Result r = wifi_slot_restore(slot_idx);
        wifi_slots_load_all(ctx->slots);
        if (R_SUCCEEDED(r)) {
            ui_log(UI_LOG_OK, "已恢复槽位 %d 备份并同步缓存", slot_idx + 1);
        } else {
            ui_log(UI_LOG_ERR, "恢复槽位 %d 失败: 0x%08lX", slot_idx + 1, (unsigned long)r);
        }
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
    ctx.target_slot  = WIFI_DEFAULT_SLOT_IDX; /* Default target: Slot 3 */
    ctx.selected_row = 0;

    /* 1. Initialize CFG service (cfg:i with automatic fallback to cfg:s) */
    Result cfg_res = wifi_cfg_init();
    if (R_FAILED(cfg_res)) {
        ui_log(UI_LOG_ERR, "cfg:i/s 初始化失败: 0x%08lX", (unsigned long)cfg_res);
    }

    /* 2. Initialize AC:I / AC:U / PTM:U / SOC:U networking services */
    Result net_res = wifi_net_init();
    if (R_SUCCEEDED(net_res)) {
        wifi_net_query_status(&ctx.net);
        if (wifi_aci_is_ready()) {
            ui_log(UI_LOG_OK, "服务就绪 (%s + ac:i 实时同步)", wifi_cfg_service_name());
        } else {
            ui_log(UI_LOG_WARN, "服务就绪 (%s + ac:u，Luma 名称需重启刷新)", wifi_cfg_service_name());
        }
    } else {
        ui_log(UI_LOG_WARN, "AC 网络服务初始化失败: 0x%08lX", (unsigned long)net_res);
    }

    /* 3. Auto-backup all 3 original NAND slots on first launch & load live summaries */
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

    /* 4. Load SD overflow profiles (NO fake sample templates!) */
    char err[64] = {0};
    if (!profiles_file_exists(WIFI_PROFILES_PATH)) {
        profiles_save_file(&ctx.profiles, WIFI_PROFILES_PATH, err, sizeof(err));
    } else if (!profiles_load_file(&ctx.profiles, WIFI_PROFILES_PATH, err, sizeof(err))) {
        ui_log(UI_LOG_ERR, "加载备选配置失败: %s", err);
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
            int tot = total_unified_rows(&ctx);
            UiTouchAction act = ui_hit_test_main(tp.px, tp.py, tot, ctx.selected_row, &tapped_row);
            switch (act) {
                case UI_ACT_NEW:
                    action_new_profile(&ctx);
                    gfxSetDoubleBuffering(GFX_TOP, true);
                    gfxSetDoubleBuffering(GFX_BOTTOM, true);
                    dirty = 2;
                    break;
                case UI_ACT_DNS: {
                    UiMainState st = make_ui_state(&ctx, NULL, 0.0f);
                    ui_run_dns_screen(&st, &ctx.dns_presets, ctx.target_slot, on_dns_dispatch, &ctx);
                    wifi_slots_load_all(ctx.slots);
                    gfxSetDoubleBuffering(GFX_TOP, true);
                    gfxSetDoubleBuffering(GFX_BOTTOM, true);
                    dirty = 2;
                    break;
                }
                case UI_ACT_BACKUP: {
                    UiMainState st = make_ui_state(&ctx, NULL, 0.0f);
                    ui_run_backup_modal(&st, &ctx.target_slot, on_backup_dispatch, &ctx);
                    wifi_slots_load_all(ctx.slots);
                    gfxSetDoubleBuffering(GFX_TOP, true);
                    gfxSetDoubleBuffering(GFX_BOTTOM, true);
                    dirty = 2;
                    break;
                }
                case UI_ACT_ROW:
                    if (tapped_row >= 0 && tapped_row < tot) {
                        ctx.selected_row = tapped_row;
                        dirty = 2;
                    }
                    break;
                default:
                    break;
            }
        }

        int tot = total_unified_rows(&ctx);
        if (tot > 0) {
            if (kDown & KEY_UP) {
                ctx.selected_row = (ctx.selected_row + tot - 1) % tot;
                dirty = 2;
            } else if (kDown & KEY_DOWN) {
                ctx.selected_row = (ctx.selected_row + 1) % tot;
                dirty = 2;
            }
        }

        /* Left / Right switches top-screen target NAND slot (1 -> 2 -> 3) */
        if (kDown & KEY_LEFT) {
            ctx.target_slot = (ctx.target_slot + WIFI_SLOT_COUNT - 1) % WIFI_SLOT_COUNT;
            dirty = 2;
        } else if (kDown & KEY_RIGHT) {
            ctx.target_slot = (ctx.target_slot + 1) % WIFI_SLOT_COUNT;
            dirty = 2;
        }

        /* L / R reorders selected item up/down in the unified priority list */
        if (kDown & KEY_L) {
            action_move_row(&ctx, -1);
            dirty = 2;
        } else if (kDown & KEY_R) {
            action_move_row(&ctx, +1);
            dirty = 2;
        }

        if (kDown & KEY_A) {
            action_activate_row(&ctx);
            gfxSetDoubleBuffering(GFX_TOP, true);
            gfxSetDoubleBuffering(GFX_BOTTOM, true);
            dirty = 2;
        } else if (kDown & KEY_X) {
            action_edit_row(&ctx);
            gfxSetDoubleBuffering(GFX_TOP, true);
            gfxSetDoubleBuffering(GFX_BOTTOM, true);
            dirty = 2;
        } else if (kDown & KEY_Y) {
            run_connect_slot(&ctx, ctx.target_slot);
            gfxSetDoubleBuffering(GFX_TOP, true);
            gfxSetDoubleBuffering(GFX_BOTTOM, true);
            dirty = 2;
        } else if (kDown & KEY_SELECT) {
            action_delete_row(&ctx);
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
