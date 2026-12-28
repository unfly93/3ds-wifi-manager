#include "font12.h"
#include "profiles.h"
#include "ui.h"
#include "wifi_cfg.h"
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Compact unified Wi-Fi list
 *   Position 1..3  -> NAND slots 1..3 (after any layout commit)
 *   Position 4+    -> SD backups stored in profiles.json
 * Entries carry their *actual* NAND slot (or -1). After startup the list may contain
 * "holes" (e.g. slot 1 + slot 3 configured); the first move / delete / new / copy compacts it.
 * ============================================================================ */
typedef struct {
    UiEntry *items;
    int      count;
    int      cap;
} EntryVec;

typedef struct {
    EntryVec          ev;
    EntryVec          snap;          /* snapshot taken when entering move mode */
    int               snap_selected;
    bool              moving;
    DnsPresetList     dns_presets;
    WifiSlotSummary   slots[WIFI_SLOT_COUNT]; /* real NAND snapshot */
    WifiConnectReport net;
    int               selected;
    u64               last_draw_ms;
    int               connecting_slot;
} AppCtx;

static void ev_init(EntryVec *v) {
    v->items = NULL;
    v->count = 0;
    v->cap   = 0;
}

static void ev_free(EntryVec *v) {
    free(v->items);
    ev_init(v);
}

static bool ev_reserve(EntryVec *v, int need) {
    if (need <= v->cap) return true;
    int new_cap = v->cap ? v->cap * 2 : 16;
    while (new_cap < need) new_cap *= 2;
    UiEntry *ni = (UiEntry *)realloc(v->items, (size_t)new_cap * sizeof(UiEntry));
    if (!ni) return false;
    v->items = ni;
    v->cap   = new_cap;
    return true;
}

static bool ev_push(EntryVec *v, const WifiProfile *p, int slot) {
    if (!ev_reserve(v, v->count + 1)) return false;
    v->items[v->count].profile = *p;
    v->items[v->count].slot    = slot;
    v->count++;
    return true;
}

static void ev_remove(EntryVec *v, int idx) {
    if (idx < 0 || idx >= v->count) return;
    if (idx + 1 < v->count) {
        memmove(&v->items[idx], &v->items[idx + 1], (size_t)(v->count - idx - 1) * sizeof(UiEntry));
    }
    v->count--;
}

/* Replace dst contents with a copy of src. */
static bool ev_copy(EntryVec *dst, const EntryVec *src) {
    if (!ev_reserve(dst, src->count > 0 ? src->count : 1)) return false;
    if (src->count > 0) memcpy(dst->items, src->items, (size_t)src->count * sizeof(UiEntry));
    dst->count = src->count;
    return true;
}

/* Cyclic move of one entry up (dir<0) or down (dir>0); returns the entry's new index. */
static int ev_move_cyclic(EntryVec *v, int idx, int dir) {
    if (v->count < 2 || idx < 0 || idx >= v->count) return idx;
    UiEntry tmp = v->items[idx];
    if (dir > 0) {
        if (idx == v->count - 1) {
            memmove(&v->items[1], &v->items[0], (size_t)(v->count - 1) * sizeof(UiEntry));
            v->items[0] = tmp;
            return 0;
        }
        v->items[idx]     = v->items[idx + 1];
        v->items[idx + 1] = tmp;
        return idx + 1;
    }
    if (idx == 0) {
        memmove(&v->items[0], &v->items[1], (size_t)(v->count - 1) * sizeof(UiEntry));
        v->items[v->count - 1] = tmp;
        return v->count - 1;
    }
    v->items[idx]     = v->items[idx - 1];
    v->items[idx - 1] = tmp;
    return idx - 1;
}

/* Semantic equality of the fields that are actually stored in a NAND slot. */
static bool profile_equal(const WifiProfile *a, const WifiProfile *b) {
    if (a->ssid_len != b->ssid_len || memcmp(a->ssid, b->ssid, a->ssid_len) != 0) return false;
    if (a->security != b->security) return false;
    if (a->security != WIFI_SEC_OPEN && strcmp(a->password, b->password) != 0) return false;
    if (a->dhcp != b->dhcp) return false;
    if (!a->dhcp && (memcmp(a->ip, b->ip, 4) != 0 ||
                     memcmp(a->subnet, b->subnet, 4) != 0 ||
                     memcmp(a->gateway, b->gateway, 4) != 0)) return false;
    if (a->auto_dns != b->auto_dns) return false;
    if (!a->auto_dns && (memcmp(a->dns1, b->dns1, 4) != 0 ||
                         memcmp(a->dns2, b->dns2, 4) != 0)) return false;
    if (a->proxy_enable != b->proxy_enable) return false;
    if (a->proxy_enable) {
        if (strcmp(a->proxy_host, b->proxy_host) != 0 || a->proxy_port != b->proxy_port) return false;
        if (a->proxy_auth != b->proxy_auth) return false;
        if (a->proxy_auth && (strcmp(a->proxy_user, b->proxy_user) != 0 ||
                              strcmp(a->proxy_pass, b->proxy_pass) != 0)) return false;
    }
    return a->mtu == b->mtu;
}

static bool slot_differs(const AppCtx *ctx, int slot, const WifiProfile *want) {
    if (!want) return ctx->slots[slot].occupied;
    if (!ctx->slots[slot].occupied) return true;
    return !profile_equal(want, &ctx->slots[slot].profile);
}

/* ---------------------------------------------------------------------------- */

static UiMainState make_ui_state(const AppCtx *ctx, const char *busy_banner, float busy_prog) {
    UiMainState st;
    memset(&st, 0, sizeof(st));
    st.entries  = ctx->ev.items;
    st.count    = ctx->ev.count;
    st.selected = ctx->selected;
    st.moving   = ctx->moving;

    st.highlight_slot = -1;
    if (ctx->moving) {
        for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
            const WifiProfile *want = (i < ctx->ev.count) ? &ctx->ev.items[i].profile : NULL;
            st.cards[i]        = want;
            st.card_changed[i] = slot_differs(ctx, i, want);
        }
        if (ctx->selected >= 0 && ctx->selected < WIFI_SLOT_COUNT) st.highlight_slot = ctx->selected;
    } else {
        for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
            st.cards[i]        = ctx->slots[i].occupied ? &ctx->slots[i].profile : NULL;
            st.card_changed[i] = false;
        }
        if (ctx->selected >= 0 && ctx->selected < ctx->ev.count) {
            st.highlight_slot = ctx->ev.items[ctx->selected].slot;
        }
    }

    st.net           = &ctx->net;
    st.cfg_svc       = wifi_cfg_service_name();
    st.aci_ready     = wifi_aci_is_ready();
    st.busy_banner   = busy_banner;
    st.busy_progress = busy_prog;
    return st;
}

static void clamp_selected(AppCtx *ctx) {
    if (ctx->selected >= ctx->ev.count) ctx->selected = ctx->ev.count - 1;
    if (ctx->selected < 0) ctx->selected = 0;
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

/* ---------------------------------------------------------------------------- */
/* Persistence                                                                  */
/* ---------------------------------------------------------------------------- */

static void save_sd_entries(const AppCtx *ctx, bool log_ok) {
    WifiProfileList list;
    profiles_list_init(&list);
    for (int i = 0; i < ctx->ev.count; i++) {
        if (ctx->ev.items[i].slot < 0) {
            profiles_list_add(&list, &ctx->ev.items[i].profile);
        }
    }
    char err[64] = {0};
    if (profiles_save_file(&list, WIFI_PROFILES_PATH, err, sizeof(err))) {
        if (log_ok) ui_log(UI_LOG_OK, "已保存 %u 条备选配置到 SD 卡", (unsigned)list.count);
    } else {
        ui_log(UI_LOG_ERR, "保存配置失败: %s", err);
    }
    profiles_list_free(&list);
}

static void save_dns_with_log(const DnsPresetList *list) {
    char err[64] = {0};
    if (dns_presets_save_file(list, WIFI_DNS_PATH, err, sizeof(err))) {
        ui_log(UI_LOG_OK, "已保存 %u 条 DNS 预设", (unsigned)list->count);
    } else {
        ui_log(UI_LOG_ERR, "保存 DNS 预设失败: %s", err);
    }
}

/* NAND entries mirror the real slot contents (used after DNS edits etc.). */
static void sync_entries_from_slots(AppCtx *ctx) {
    for (int i = 0; i < ctx->ev.count; i++) {
        int s = ctx->ev.items[i].slot;
        if (s >= 0 && s < WIFI_SLOT_COUNT && ctx->slots[s].occupied) {
            ctx->ev.items[i].profile = ctx->slots[s].profile;
        }
    }
}

/* Re-derive each entry's real NAND slot by comparing with the live NAND contents. */
static void reconcile_entries(AppCtx *ctx) {
    wifi_slots_load_all(ctx->slots);
    for (int i = 0; i < ctx->ev.count; i++) ctx->ev.items[i].slot = -2; /* unassigned */
    for (int s = 0; s < WIFI_SLOT_COUNT; s++) {
        if (!ctx->slots[s].occupied) continue;
        for (int i = 0; i < ctx->ev.count; i++) {
            if (ctx->ev.items[i].slot == -2 &&
                profile_equal(&ctx->ev.items[i].profile, &ctx->slots[s].profile)) {
                ctx->ev.items[i].slot = s;
                break;
            }
        }
    }
    for (int i = 0; i < ctx->ev.count; i++) {
        if (ctx->ev.items[i].slot == -2) ctx->ev.items[i].slot = -1;
    }
}

/* Make NAND slots 1..3 mirror list positions 1..3 (compacting any holes) and keep the rest on SD.
 * Only slots whose content actually changes are written. Nothing is written if a pre-check fails. */
static bool commit_layout(AppCtx *ctx, int *out_written) {
    if (out_written) *out_written = 0;
    int n = ctx->ev.count;

    if (!wifi_cfg_is_ready()) {
        ui_log(UI_LOG_ERR, "CFG 服务不可用，无法写入槽位");
        return false;
    }

    /* Pre-check: a WPA entry without a usable plaintext password (e.g. WPS-provisioned slot)
     * cannot be re-derived into a PMK, so refuse to move it instead of corrupting it. */
    for (int i = 0; i < WIFI_SLOT_COUNT && i < n; i++) {
        const WifiProfile *p = &ctx->ev.items[i].profile;
        if (slot_differs(ctx, i, p) && wifi_security_is_wpa(p->security) && strlen(p->password) < 8) {
            ui_log(UI_LOG_ERR, "[%s] 无明文密码(可能为 WPS 配置)，无法移动", (const char *)p->ssid);
            return false;
        }
    }

    int written = 0;
    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        if (i < n) {
            const WifiProfile *p = &ctx->ev.items[i].profile;
            if (!slot_differs(ctx, i, p)) continue;
            Result r = wifi_slot_apply_and_commit(i, p);
            if (R_FAILED(r)) {
                ui_log(UI_LOG_ERR, "写入槽位 %d 失败: 0x%08lX", i + 1, (unsigned long)r);
                return false;
            }
            written++;
        } else if (ctx->slots[i].occupied) {
            Result r = wifi_slot_clear_commit(i);
            if (R_FAILED(r)) {
                ui_log(UI_LOG_ERR, "清空槽位 %d 失败: 0x%08lX", i + 1, (unsigned long)r);
                return false;
            }
            written++;
        }
    }

    wifi_slots_load_all(ctx->slots);
    for (int i = 0; i < n; i++) {
        ctx->ev.items[i].slot = (i < WIFI_SLOT_COUNT) ? i : -1;
    }
    if (out_written) *out_written = written;
    return true;
}

/* Commit the current list; on failure restore `backup` and re-derive real slot ownership. */
static bool commit_or_revert(AppCtx *ctx, const EntryVec *backup, int backup_selected, int *out_written) {
    if (commit_layout(ctx, out_written)) {
        save_sd_entries(ctx, false);
        return true;
    }
    if (backup) {
        ev_copy(&ctx->ev, backup);
        ctx->selected = backup_selected;
        reconcile_entries(ctx);
        save_sd_entries(ctx, false);
        clamp_selected(ctx);
    }
    return false;
}

/* ---------------------------------------------------------------------------- */
/* Actions                                                                      */
/* ---------------------------------------------------------------------------- */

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
        ui_log(UI_LOG_WARN, "已取消槽位 %d 连接", slot_idx + 1);
    } else if (R_SUCCEEDED(conn_res) && ctx->net.connected) {
        ui_log(UI_LOG_OK, "槽位 %d 连接成功! IP: %s", slot_idx + 1, ctx->net.ip_str);
    } else {
        ui_log(UI_LOG_ERR, "槽位 %d 连接失败 res=%08lX err=%lu/%lu",
               slot_idx + 1, (unsigned long)conn_res,
               (unsigned long)ctx->net.last_error,
               (unsigned long)ctx->net.detail_error);
    }
}

/* [Y] connect the highlighted entry if it lives in a NAND slot */
static void action_connect(AppCtx *ctx) {
    if (ctx->selected < 0 || ctx->selected >= ctx->ev.count) {
        ui_log(UI_LOG_WARN, "列表为空，请先新建 Wi-Fi");
        return;
    }
    int slot = ctx->ev.items[ctx->selected].slot;
    if (slot < 0) {
        ui_log(UI_LOG_WARN, "请先按 X 将其移入槽位 1~3 后再连接");
        return;
    }
    run_connect_slot(ctx, slot);
}

/* [A] edit the highlighted entry (NAND slot -> write back + ac:i; SD backup -> profiles.json) */
static void action_edit(AppCtx *ctx) {
    if (ctx->selected < 0 || ctx->selected >= ctx->ev.count) {
        ui_log(UI_LOG_WARN, "暂无 Wi-Fi 可编辑，请点击 [+ 新建 Wi-Fi]");
        return;
    }
    UiEntry *e = &ctx->ev.items[ctx->selected];
    WifiProfile draft = e->profile;

    char title[48];
    if (e->slot >= 0) snprintf(title, sizeof(title), "编辑 槽位 %d", e->slot + 1);
    else              snprintf(title, sizeof(title), "编辑 备选 Wi-Fi");

    if (!ui_run_profile_editor(&draft, true, title, &ctx->dns_presets, wifi_cfg_service_name())) {
        ui_log(UI_LOG_INFO, "已取消编辑");
        return;
    }

    if (e->slot >= 0) {
        if (!wifi_cfg_is_ready()) {
            ui_log(UI_LOG_ERR, "CFG 服务不可用，无法写回槽位");
            return;
        }
        Result r = wifi_slot_apply_and_commit(e->slot, &draft);
        wifi_slots_load_all(ctx->slots);
        if (R_FAILED(r)) {
            ui_log(UI_LOG_ERR, "写回槽位 %d 失败: 0x%08lX", e->slot + 1, (unsigned long)r);
            return;
        }
        e->profile = draft;
        ui_log(UI_LOG_OK, "槽位 %d 已保存", e->slot + 1);
    } else {
        e->profile = draft;
        save_sd_entries(ctx, true);
    }
}

/* Touch [+ 新建 Wi-Fi] */
static void action_new(AppCtx *ctx) {
    WifiProfile p;
    if (!ui_run_profile_editor(&p, false, NULL, &ctx->dns_presets, wifi_cfg_service_name())) {
        ui_log(UI_LOG_INFO, "已取消新建 Wi-Fi");
        return;
    }

    EntryVec backup;
    ev_init(&backup);
    int backup_sel = ctx->selected;
    if (!ev_copy(&backup, &ctx->ev) || !ev_push(&ctx->ev, &p, -1)) {
        ev_free(&backup);
        ui_log(UI_LOG_ERR, "内存不足，无法新增配置");
        return;
    }
    ctx->selected = ctx->ev.count - 1;

    UiMainState st = make_ui_state(ctx, ctx->ev.count <= WIFI_SLOT_COUNT ? "正在写入槽位并刷新系统缓存..." : NULL, 0.3f);
    if (ctx->ev.count <= WIFI_SLOT_COUNT) ui_render_main_sync(&st);

    if (commit_or_revert(ctx, &backup, backup_sel, NULL)) {
        if (ctx->ev.items[ctx->selected].slot >= 0) {
            ui_log(UI_LOG_OK, "已新建并写入槽位 %d", ctx->ev.items[ctx->selected].slot + 1);
        } else {
            ui_log(UI_LOG_OK, "已新建备选 Wi-Fi (共 %d 条)", ctx->ev.count);
        }
    }
    ev_free(&backup);
}

/* Touch [复制副本]: clone the highlighted entry to the end of the list */
static void action_copy(AppCtx *ctx) {
    if (ctx->selected < 0 || ctx->selected >= ctx->ev.count) {
        ui_log(UI_LOG_WARN, "没有可复制的 Wi-Fi");
        return;
    }
    WifiProfile copy = ctx->ev.items[ctx->selected].profile;

    EntryVec backup;
    ev_init(&backup);
    int backup_sel = ctx->selected;
    if (!ev_copy(&backup, &ctx->ev) || !ev_push(&ctx->ev, &copy, -1)) {
        ev_free(&backup);
        ui_log(UI_LOG_ERR, "内存不足，无法复制");
        return;
    }
    ctx->selected = ctx->ev.count - 1;

    if (commit_or_revert(ctx, &backup, backup_sel, NULL)) {
        ui_log(UI_LOG_OK, "已复制 [%s] 到列表末尾 (第 %d 项)", (const char *)copy.ssid, ctx->ev.count);
    }
    ev_free(&backup);
}

/* [SELECT] delete the highlighted entry; later entries move up to fill the gap */
static void action_delete(AppCtx *ctx) {
    if (ctx->selected < 0 || ctx->selected >= ctx->ev.count) {
        ui_log(UI_LOG_WARN, "暂无 Wi-Fi 可删除");
        return;
    }
    const UiEntry *e = &ctx->ev.items[ctx->selected];

    char l1[112], l2[112];
    if (e->slot >= 0) {
        snprintf(l1, sizeof(l1), "是否删除 槽位 %d: %s ？", e->slot + 1, (const char *)e->profile.ssid);
        snprintf(l2, sizeof(l2), "后续项将自动前移补位 (SD 原始备份仍保留)。");
    } else {
        snprintf(l1, sizeof(l1), "是否删除备选 %s ？", (const char *)e->profile.ssid);
        snprintf(l2, sizeof(l2), "删除后将立即更新 SD 卡上的 profiles.json。");
    }
    UiMainState st = make_ui_state(ctx, NULL, 0.0f);
    if (!ui_confirm(&st, "确认删除 Wi-Fi", l1, l2, true)) {
        ui_log(UI_LOG_INFO, "已取消删除");
        return;
    }

    EntryVec backup;
    ev_init(&backup);
    int backup_sel = ctx->selected;
    if (!ev_copy(&backup, &ctx->ev)) {
        ev_free(&backup);
        ui_log(UI_LOG_ERR, "内存不足");
        return;
    }
    char name[WIFI_MAX_SSID_LEN + 1];
    snprintf(name, sizeof(name), "%s", (const char *)e->profile.ssid);

    ev_remove(&ctx->ev, ctx->selected);
    clamp_selected(ctx);

    if (commit_or_revert(ctx, &backup, backup_sel, NULL)) {
        ui_log(UI_LOG_OK, "已删除 [%s]", name);
    }
    ev_free(&backup);
}

/* [X] grab the highlighted entry (preview only; nothing is written until A) */
static void action_begin_move(AppCtx *ctx) {
    if (ctx->selected < 0 || ctx->selected >= ctx->ev.count) {
        ui_log(UI_LOG_WARN, "暂无 Wi-Fi 可移动");
        return;
    }
    if (ctx->ev.count < 2) {
        ui_log(UI_LOG_INFO, "至少需要 2 个 Wi-Fi 才能排序");
        return;
    }
    if (!ev_copy(&ctx->snap, &ctx->ev)) {
        ui_log(UI_LOG_ERR, "内存不足，无法进入移动模式");
        return;
    }
    ctx->snap_selected = ctx->selected;
    ctx->moving        = true;
    ui_log(UI_LOG_INFO, "移动中: 上/下 移动, A 确认写入, B 取消");
}

static void action_cancel_move(AppCtx *ctx) {
    ev_copy(&ctx->ev, &ctx->snap);
    ctx->selected = ctx->snap_selected;
    ctx->moving   = false;
    ui_log(UI_LOG_INFO, "已取消移动，恢复原顺序");
}

static void action_confirm_move(AppCtx *ctx) {
    bool same = (ctx->ev.count == ctx->snap.count);
    for (int i = 0; same && i < ctx->ev.count; i++) {
        same = profile_equal(&ctx->ev.items[i].profile, &ctx->snap.items[i].profile) &&
               ctx->ev.items[i].slot == ctx->snap.items[i].slot;
    }
    ctx->moving = false;
    if (same) {
        ui_log(UI_LOG_INFO, "顺序未变化，无需写入");
        return;
    }

    UiMainState st = make_ui_state(ctx, "正在写入 NAND 并刷新系统缓存...", 0.3f);
    ui_render_main_sync(&st);

    int written = 0;
    if (commit_or_revert(ctx, &ctx->snap, ctx->snap_selected, &written)) {
        ui_log(UI_LOG_OK, "已确认新顺序，更新 %d 个槽位", written);
    } else {
        ui_log(UI_LOG_WARN, "写入失败，已还原原顺序");
    }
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
                sync_entries_from_slots(ctx);
                if (R_SUCCEEDED(r)) {
                    ui_log(UI_LOG_OK, "已将 [%s] 应用到全部 %d 个有效槽位", dp->name, cnt);
                } else {
                    ui_log(UI_LOG_ERR, "应用到全部槽位失败: 0x%08lX", (unsigned long)r);
                }
            } else {
                Result r = wifi_slot_apply_dns_commit(scope, dp);
                wifi_slots_load_all(ctx->slots);
                sync_entries_from_slots(ctx);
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

static void reset_double_buffering(void) {
    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);
}

static void on_wifi_diag_log(int level, bool file_only, const char *msg) {
    UiLogLevel lvl = (level >= 0 && level <= 3) ? (UiLogLevel)level : UI_LOG_INFO;
    if (file_only) ui_log_file(lvl, "%s", msg);
    else           ui_log(lvl, "%s", msg);
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    gfxInitDefault();
    reset_double_buffering();
    osSetSpeedupEnable(true);

    bool romfs_ok = R_SUCCEEDED(romfsInit());
    if (romfs_ok) {
        font12_init("romfs:/font12.bin");
    }
    bool mcu_ok = R_SUCCEEDED(mcuHwcInit());
    ui_init(mcu_ok);

    /* Enable SD debug.log and diagnostic callbacks BEFORE service init so every IPC code is captured */
    profiles_ensure_dir(WIFI_MANAGER_DIR);
    ui_log_init_file();
    wifi_cfg_set_logger(on_wifi_diag_log);

    AppCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ev_init(&ctx.ev);
    ev_init(&ctx.snap);
    dns_list_init(&ctx.dns_presets);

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

    /* 4. Build the unified list: occupied NAND slots first (NAND is NOT modified at startup),
     *    then SD backups from profiles.json (no fake sample templates). */
    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        if (ctx.slots[i].occupied) ev_push(&ctx.ev, &ctx.slots[i].profile, i);
    }

    char err[64] = {0};
    WifiProfileList sd_list;
    profiles_list_init(&sd_list);
    if (!profiles_file_exists(WIFI_PROFILES_PATH)) {
        profiles_save_file(&sd_list, WIFI_PROFILES_PATH, err, sizeof(err));
    } else if (!profiles_load_file(&sd_list, WIFI_PROFILES_PATH, err, sizeof(err))) {
        ui_log(UI_LOG_ERR, "加载备选配置失败: %s", err);
    }
    for (size_t i = 0; i < sd_list.count; i++) {
        ev_push(&ctx.ev, &sd_list.items[i], -1);
    }
    profiles_list_free(&sd_list);

    dns_presets_load_file(&ctx.dns_presets, WIFI_DNS_PATH, true, err, sizeof(err));
    ctx.selected = 0;

    int dirty = 2;
    u64 last_status_poll = osGetTime();

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();
        int count = ctx.ev.count;

        if (ctx.moving) {
            /* ---------------- Move mode: preview only, A commits, B reverts ---------------- */
            if (kDown & KEY_UP) {
                ctx.selected = ev_move_cyclic(&ctx.ev, ctx.selected, -1);
                dirty = 2;
            } else if (kDown & KEY_DOWN) {
                ctx.selected = ev_move_cyclic(&ctx.ev, ctx.selected, +1);
                dirty = 2;
            } else if (kDown & KEY_A) {
                action_confirm_move(&ctx);
                reset_double_buffering();
                dirty = 2;
            } else if (kDown & KEY_B) {
                action_cancel_move(&ctx);
                dirty = 2;
            }
        } else {
            /* ---------------- Browse mode ---------------- */
            if (kDown & KEY_START) break;

            if (kDown & KEY_TOUCH) {
                touchPosition tp;
                hidTouchRead(&tp);
                int tapped_row = -1;
                UiTouchAction act = ui_hit_test_main(tp.px, tp.py, count, ctx.selected, &tapped_row);
                switch (act) {
                    case UI_ACT_NEW:
                        action_new(&ctx);
                        reset_double_buffering();
                        dirty = 2;
                        break;
                    case UI_ACT_COPY:
                        action_copy(&ctx);
                        dirty = 2;
                        break;
                    case UI_ACT_DNS: {
                        UiMainState st = make_ui_state(&ctx, NULL, 0.0f);
                        int scope = (ctx.selected >= 0 && ctx.selected < ctx.ev.count &&
                                     ctx.ev.items[ctx.selected].slot >= 0)
                                        ? ctx.ev.items[ctx.selected].slot : 3;
                        ui_run_dns_screen(&st, &ctx.dns_presets, scope, on_dns_dispatch, &ctx);
                        wifi_slots_load_all(ctx.slots);
                        sync_entries_from_slots(&ctx);
                        reset_double_buffering();
                        dirty = 2;
                        break;
                    }
                    case UI_ACT_ROW:
                        if (tapped_row >= 0 && tapped_row < count) {
                            ctx.selected = tapped_row;
                            dirty = 2;
                        }
                        break;
                    default:
                        break;
                }
                count = ctx.ev.count;
            }

            if (count > 0) {
                if (kDown & KEY_UP) {
                    ctx.selected = (ctx.selected + count - 1) % count;
                    dirty = 2;
                } else if (kDown & KEY_DOWN) {
                    ctx.selected = (ctx.selected + 1) % count;
                    dirty = 2;
                } else if (kDown & KEY_L) {
                    ctx.selected -= ui_main_page_rows();
                    if (ctx.selected < 0) ctx.selected = 0;
                    dirty = 2;
                } else if (kDown & KEY_R) {
                    ctx.selected += ui_main_page_rows();
                    if (ctx.selected > count - 1) ctx.selected = count - 1;
                    dirty = 2;
                }
            }

            if (kDown & KEY_A) {
                action_edit(&ctx);
                reset_double_buffering();
                dirty = 2;
            } else if (kDown & KEY_X) {
                action_begin_move(&ctx);
                dirty = 2;
            } else if (kDown & KEY_Y) {
                action_connect(&ctx);
                reset_double_buffering();
                dirty = 2;
            } else if (kDown & KEY_SELECT) {
                action_delete(&ctx);
                dirty = 2;
            }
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

    ev_free(&ctx.ev);
    ev_free(&ctx.snap);
    dns_list_free(&ctx.dns_presets);
    wifi_net_exit();
    wifi_cfg_exit();
    if (mcu_ok) mcuHwcExit();
    font12_exit();
    if (romfs_ok) romfsExit();
    gfxExit();
    return 0;
}
