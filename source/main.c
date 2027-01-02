#include "app_i18n.h"
#include "cJSON.h"
#include "net_probe.h"
#include "profiles.h"
#include "qr_ui.h"
#include "ui.h"
#include "web_cfg.h"
#include "wifi_cfg.h"
#include <3ds.h>
#ifdef POCKLET_APPLET
#include "pocklet/slot_header.h"
/* Embed desired heap budgets directly in PockletSlotHeader so both bind_slot.py
 * and on-console Pocklet Manager honor 3072 KB app / 2048 KB linear budgets. */
const PockletSlotHeader __attribute__((used, aligned(4))) g_pocklet_slot_header = {
    { 'P', 'C', 'K', 'L', 'E', 'T', '0', '1' },
    (uint16_t)POCKLET_SLOT_HEADER_VERSION,
    (uint16_t)POCKLET_FLAG_WATCHDOG,
    (uint32_t)0x00000117u,
    (uint64_t)0x000400300000BC02ULL,
    2048u,
    3072u
};
const char* const g_pocklet_applet_id = "wifi_manager";
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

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
    ProxyPresetList   proxy_presets;
    WifiSlotSummary   slots[WIFI_SLOT_COUNT]; /* real NAND snapshot */
    WifiConnectReport net;
    NetProbeResult    probe;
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
    if (a->security != WIFI_SEC_OPEN) {
        if (strcmp(a->password, b->password) != 0) return false;
        if (wifi_security_is_wpa(a->security) && strlen(a->password) < 8) {
            if (a->has_pmk != b->has_pmk) return false;
            if (a->has_pmk && memcmp(a->pmk, b->pmk, sizeof(a->pmk)) != 0) return false;
        }
    }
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
    st.probe         = &ctx->probe;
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
    snprintf(banner, sizeof(banner), TR(STR_BANNER_CONNECTING),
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
        if (log_ok) ui_log(UI_LOG_OK, TR(STR_LOG_SAVED_SD), (unsigned)list.count);
    } else {
        ui_log(UI_LOG_ERR, TR(STR_LOG_SAVE_FAIL), err);
    }
    profiles_list_free(&list);
}

static void save_dns_with_log(const DnsPresetList *list) {
    char err[64] = {0};
    if (dns_presets_save_file(list, WIFI_DNS_PATH, err, sizeof(err))) {
        ui_log(UI_LOG_OK, TR(STR_LOG_SAVED_DNS), (unsigned)list->count);
    } else {
        ui_log(UI_LOG_ERR, TR(STR_LOG_SAVE_DNS_FAIL), err);
    }
}

static void save_proxy_with_log(const ProxyPresetList *list) {
    char err[64] = {0};
    if (proxy_presets_save_file(list, WIFI_PROXY_PATH, err, sizeof(err))) {
        ui_log(UI_LOG_OK, TR(STR_LOG_SAVED_PROXY), (unsigned)list->count);
    } else {
        ui_log(UI_LOG_ERR, TR(STR_LOG_SAVE_PROXY_FAIL), err);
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
        ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_CFG_UNAVAIL_WRITE));
        return false;
    }

    /* Pre-check: a WPA entry without either a plaintext password or a preserved raw PMK
     * cannot be written to NAND safely, so refuse to move it instead of corrupting it. */
    for (int i = 0; i < WIFI_SLOT_COUNT && i < n; i++) {
        const WifiProfile *p = &ctx->ev.items[i].profile;
        if (slot_differs(ctx, i, p) && wifi_security_is_wpa(p->security) &&
            strlen(p->password) < 8 && !(p->has_pmk && !profiles_pmk_is_zero(p->pmk))) {
            ui_log(UI_LOG_ERR, TR(STR_LOG_WPS_NO_PASS), (const char *)p->ssid);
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
                ui_log(UI_LOG_ERR, TR(STR_LOG_WRITE_SLOT_FAIL), i + 1, (unsigned long)r);
                return false;
            }
            written++;
        } else if (ctx->slots[i].occupied) {
            Result r = wifi_slot_clear_commit(i);
            if (R_FAILED(r)) {
                ui_log(UI_LOG_ERR, TR(STR_LOG_CLEAR_SLOT_FAIL), i + 1, (unsigned long)r);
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

static void run_net_probe_and_log(AppCtx *ctx, int slot_idx) {
    memset(&ctx->probe, 0, sizeof(ctx->probe));
    if (!app_settings_get_auto_probe()) return;
    if (slot_idx < 0 || slot_idx >= WIFI_SLOT_COUNT || !ctx->slots[slot_idx].occupied) return;

    UiMainState st = make_ui_state(ctx, TR(STR_BANNER_PROBING), 0.72f);
    ui_render_main_sync(&st);

    net_probe_run(&ctx->slots[slot_idx].profile, &ctx->probe);
    switch (ctx->probe.status) {
        case NET_PROBE_OK:
            ui_log(UI_LOG_OK, TR(STR_LOG_PROBE_OK), (unsigned long)ctx->probe.latency_ms);
            break;
        case NET_PROBE_PROXY_OK:
            ui_log(UI_LOG_OK, TR(STR_LOG_PROBE_PROXY_OK), (unsigned long)ctx->probe.latency_ms);
            break;
        case NET_PROBE_DNS_FAIL:
            ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_PROBE_DNS_FAIL));
            break;
        case NET_PROBE_TIMEOUT:
            ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_PROBE_TIMEOUT));
            break;
        case NET_PROBE_REFUSED:
            ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_PROBE_REFUSED));
            break;
        case NET_PROBE_PORTAL:
            ui_log(UI_LOG_WARN, TR(STR_LOG_PROBE_PORTAL), ctx->probe.http_status);
            break;
        default:
            break;
    }
}

static void run_connect_slot(AppCtx *ctx, int slot_idx) {
    if (slot_idx < 0 || slot_idx >= WIFI_SLOT_COUNT) return;
    if (!ctx->slots[slot_idx].occupied) {
        ui_log(UI_LOG_WARN, TR(STR_LOG_SLOT_EMPTY_CONN), slot_idx + 1);
        return;
    }

    memset(&ctx->probe, 0, sizeof(ctx->probe));
    ctx->connecting_slot = slot_idx;
    ctx->last_draw_ms    = 0;
    Result conn_res = wifi_net_reconnect_slot(slot_idx, &ctx->net, on_connect_progress, ctx);
    if (ctx->net.cancelled) {
        ui_log(UI_LOG_WARN, TR(STR_LOG_CONN_CANCELLED), slot_idx + 1);
    } else if (R_SUCCEEDED(conn_res) && ctx->net.connected) {
        ui_log(UI_LOG_OK, TR(STR_LOG_CONN_OK), slot_idx + 1, ctx->net.ip_str);
        run_net_probe_and_log(ctx, slot_idx);
    } else {
        ui_log(UI_LOG_ERR, TR(STR_LOG_CONN_FAIL),
               slot_idx + 1, (unsigned long)conn_res,
               (unsigned long)ctx->net.last_error,
               (unsigned long)ctx->net.detail_error);
        const char *hint = net_explain_error(conn_res, ctx->net.last_error, ctx->net.detail_error);
        if (hint && hint[0]) {
            ui_log(UI_LOG_WARN, "%s", hint);
        }
    }
}

/* [Y] connect the highlighted NAND slot, or disconnect if already connected to it */
static void action_connect(AppCtx *ctx) {
    if (ctx->selected < 0 || ctx->selected >= ctx->ev.count) {
        ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_LIST_EMPTY_ADD));
        return;
    }
    const UiEntry *e = &ctx->ev.items[ctx->selected];
    int slot = e->slot;
    if (slot < 0) {
        ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_MOVE_TO_SLOT_FIRST));
        return;
    }
    if (ctx->net.connected && e->profile.ssid_len > 0 &&
        ctx->net.active_ssid_len == e->profile.ssid_len &&
        memcmp(ctx->net.active_ssid, e->profile.ssid, e->profile.ssid_len) == 0) {
        Result r = wifi_net_disconnect(&ctx->net);
        memset(&ctx->probe, 0, sizeof(ctx->probe));
        if (R_SUCCEEDED(r)) {
            ui_log(UI_LOG_INFO, "%s", TR(STR_LOG_DISCONNECTED));
        } else {
            ui_log(UI_LOG_ERR, TR(STR_LOG_DISCONNECT_FAIL), (unsigned long)r);
        }
        return;
    }
    run_connect_slot(ctx, slot);
}

/* [A] edit the highlighted entry (NAND slot -> write back + ac:i; SD backup -> profiles.json) */
static void action_edit(AppCtx *ctx) {
    if (ctx->selected < 0 || ctx->selected >= ctx->ev.count) {
        ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_NO_WIFI_EDIT));
        return;
    }
    UiEntry *e = &ctx->ev.items[ctx->selected];
    WifiProfile draft = e->profile;

    char title[48];
    if (e->slot >= 0) snprintf(title, sizeof(title), TR(STR_ED_TITLE_EDIT_SLOT), e->slot + 1);
    else              snprintf(title, sizeof(title), "%s", TR(STR_ED_TITLE_EDIT_BACKUP));

    if (!ui_run_profile_editor(&draft, true, title, &ctx->dns_presets, wifi_cfg_service_name())) {
        ui_log(UI_LOG_INFO, "%s", TR(STR_LOG_EDIT_CANCELLED));
        return;
    }

    if (e->slot >= 0) {
        if (!wifi_cfg_is_ready()) {
            ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_CFG_UNAVAIL_SAVE));
            return;
        }
        int saved_slot = e->slot;
        Result r = wifi_slot_apply_and_commit(saved_slot, &draft);
        wifi_slots_load_all(ctx->slots);
        if (R_FAILED(r)) {
            ui_log(UI_LOG_ERR, TR(STR_LOG_WRITEBACK_FAIL), saved_slot + 1, (unsigned long)r);
            return;
        }
        e->profile = draft;
        ui_log(UI_LOG_OK, TR(STR_LOG_SLOT_SAVED), saved_slot + 1);

        char l1[112];
        snprintf(l1, sizeof(l1), TR(STR_CONFIRM_RECONN_L1), saved_slot + 1, (const char *)draft.ssid);
        UiMainState st = make_ui_state(ctx, NULL, 0.0f);
        if (ui_confirm(&st, TR(STR_CONFIRM_RECONN_TITLE), l1, TR(STR_CONFIRM_RECONN_L2), false)) {
            run_connect_slot(ctx, saved_slot);
        }
    } else {
        e->profile = draft;
        save_sd_entries(ctx, true);
    }
}

/* Touch [+ New] */
static void action_new(AppCtx *ctx) {
    WifiProfile p;
    if (!ui_run_profile_editor(&p, false, NULL, &ctx->dns_presets, wifi_cfg_service_name())) {
        ui_log(UI_LOG_INFO, "%s", TR(STR_LOG_NEW_CANCELLED));
        return;
    }

    EntryVec backup;
    ev_init(&backup);
    int backup_sel = ctx->selected;
    if (!ev_copy(&backup, &ctx->ev) || !ev_push(&ctx->ev, &p, -1)) {
        ev_free(&backup);
        ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_OOM_ADD));
        return;
    }
    ctx->selected = ctx->ev.count - 1;

    UiMainState st = make_ui_state(ctx, ctx->ev.count <= WIFI_SLOT_COUNT ? TR(STR_BANNER_WRITING_SLOT) : NULL, 0.3f);
    if (ctx->ev.count <= WIFI_SLOT_COUNT) ui_render_main_sync(&st);

    if (commit_or_revert(ctx, &backup, backup_sel, NULL)) {
        if (ctx->ev.items[ctx->selected].slot >= 0) {
            ui_log(UI_LOG_OK, TR(STR_LOG_NEW_IN_SLOT), ctx->ev.items[ctx->selected].slot + 1);
        } else {
            ui_log(UI_LOG_OK, TR(STR_LOG_NEW_IN_SD), ctx->ev.count);
        }
    }
    ev_free(&backup);
}

/* Touch [Copy]: clone the highlighted entry to the end of the list */
static void action_copy(AppCtx *ctx) {
    if (ctx->selected < 0 || ctx->selected >= ctx->ev.count) {
        ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_NO_WIFI_COPY));
        return;
    }
    WifiProfile copy = ctx->ev.items[ctx->selected].profile;

    EntryVec backup;
    ev_init(&backup);
    int backup_sel = ctx->selected;
    if (!ev_copy(&backup, &ctx->ev) || !ev_push(&ctx->ev, &copy, -1)) {
        ev_free(&backup);
        ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_OOM_COPY));
        return;
    }
    ctx->selected = ctx->ev.count - 1;

    if (commit_or_revert(ctx, &backup, backup_sel, NULL)) {
        ui_log(UI_LOG_OK, TR(STR_LOG_COPIED_WIFI), (const char *)copy.ssid, ctx->ev.count);
    }
    ev_free(&backup);
}

/* [SELECT] delete the highlighted entry; later entries move up to fill the gap */
static void action_delete(AppCtx *ctx) {
    if (ctx->selected < 0 || ctx->selected >= ctx->ev.count) {
        ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_NO_WIFI_DEL));
        return;
    }
    const UiEntry *e = &ctx->ev.items[ctx->selected];

    char l1[112], l2[112];
    if (e->slot >= 0) {
        snprintf(l1, sizeof(l1), TR(STR_CONFIRM_DEL_SLOT_L1), e->slot + 1, (const char *)e->profile.ssid);
        snprintf(l2, sizeof(l2), "%s", TR(STR_CONFIRM_DEL_SLOT_L2));
    } else {
        snprintf(l1, sizeof(l1), TR(STR_CONFIRM_DEL_SD_L1), (const char *)e->profile.ssid);
        snprintf(l2, sizeof(l2), "%s", TR(STR_CONFIRM_DEL_SD_L2));
    }
    UiMainState st = make_ui_state(ctx, NULL, 0.0f);
    if (!ui_confirm(&st, TR(STR_CONFIRM_DEL_WIFI_TITLE), l1, l2, true)) {
        ui_log(UI_LOG_INFO, "%s", TR(STR_LOG_DEL_CANCELLED));
        return;
    }

    EntryVec backup;
    ev_init(&backup);
    int backup_sel = ctx->selected;
    if (!ev_copy(&backup, &ctx->ev)) {
        ev_free(&backup);
        ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_OOM));
        return;
    }
    char name[WIFI_MAX_SSID_LEN + 1];
    snprintf(name, sizeof(name), "%s", (const char *)e->profile.ssid);

    ev_remove(&ctx->ev, ctx->selected);
    clamp_selected(ctx);

    if (commit_or_revert(ctx, &backup, backup_sel, NULL)) {
        ui_log(UI_LOG_OK, TR(STR_LOG_DELETED_WIFI), name);
    }
    ev_free(&backup);
}

/* [X] grab the highlighted entry (preview only; nothing is written until A) */
static void action_begin_move(AppCtx *ctx) {
    if (ctx->selected < 0 || ctx->selected >= ctx->ev.count) {
        ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_NO_WIFI_MOVE));
        return;
    }
    if (ctx->ev.count < 2) {
        ui_log(UI_LOG_INFO, "%s", TR(STR_LOG_NEED_TWO_MOVE));
        return;
    }
    if (!ev_copy(&ctx->snap, &ctx->ev)) {
        ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_OOM_MOVE));
        return;
    }
    ctx->snap_selected = ctx->selected;
    ctx->moving        = true;
    ui_log(UI_LOG_INFO, "%s", TR(STR_LOG_MOVING_START));
}

static void action_cancel_move(AppCtx *ctx) {
    ev_copy(&ctx->ev, &ctx->snap);
    ctx->selected = ctx->snap_selected;
    ctx->moving   = false;
    ui_log(UI_LOG_INFO, "%s", TR(STR_LOG_MOVE_CANCELLED));
}

static void action_confirm_move(AppCtx *ctx) {
    bool same = (ctx->ev.count == ctx->snap.count);
    for (int i = 0; same && i < ctx->ev.count; i++) {
        same = profile_equal(&ctx->ev.items[i].profile, &ctx->snap.items[i].profile) &&
               ctx->ev.items[i].slot == ctx->snap.items[i].slot;
    }
    ctx->moving = false;
    if (same) {
        ui_log(UI_LOG_INFO, "%s", TR(STR_LOG_MOVE_UNCHANGED));
        return;
    }

    UiMainState st = make_ui_state(ctx, TR(STR_BANNER_WRITING_NAND), 0.3f);
    ui_render_main_sync(&st);

    int written = 0;
    if (commit_or_revert(ctx, &ctx->snap, ctx->snap_selected, &written)) {
        ui_log(UI_LOG_OK, TR(STR_LOG_MOVE_CONFIRMED), written);
    } else {
        ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_MOVE_FAILED_REVERT));
    }
}

static void rebuild_nand_entries_in_vec(AppCtx *ctx) {
    wifi_slots_load_all(ctx->slots);

    EntryVec next;
    ev_init(&next);
    for (int s = 0; s < WIFI_SLOT_COUNT; s++) {
        if (ctx->slots[s].occupied) {
            ev_push(&next, &ctx->slots[s].profile, s);
        }
    }
    for (int i = 0; i < ctx->ev.count; i++) {
        if (ctx->ev.items[i].slot < 0) {
            ev_push(&next, &ctx->ev.items[i].profile, -1);
        }
    }
    ev_free(&ctx->ev);
    ctx->ev = next;
    clamp_selected(ctx);
}

static void refresh_state_cards(const AppCtx *ctx, UiMainState *st) {
    if (!ctx || !st) return;
    st->entries  = ctx->ev.items;
    st->count    = ctx->ev.count;
    st->selected = ctx->selected;
    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        st->cards[i]        = ctx->slots[i].occupied ? &ctx->slots[i].profile : NULL;
        st->card_changed[i] = false;
    }
}

static void action_toggle_theme(void) {
    AppThemeId next = app_settings_toggle_theme();
    ui_set_theme((int)next);
    ui_log(UI_LOG_OK, TR(STR_LOG_THEME_CHANGED),
           TR(next == APP_THEME_LIGHT ? STR_THEME_LIGHT : STR_THEME_DARK));
}

static void action_share_qr(AppCtx *ctx) {
    if (ctx->selected < 0 || ctx->selected >= ctx->ev.count) {
        ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_QR_NO_WIFI_SHARE));
        return;
    }
    UiMainState st = make_ui_state(ctx, NULL, 0.0f);
    ui_run_qr_share_screen(&st, &ctx->ev.items[ctx->selected].profile);
}

static void action_scan_qr(AppCtx *ctx) {
    UiMainState st = make_ui_state(ctx, NULL, 0.0f);
    WifiProfile p;
    if (!ui_run_qr_scan_screen(&st, &p)) {
        ui_log(UI_LOG_INFO, "%s", TR(STR_LOG_QR_SCAN_CANCELLED));
        return;
    }

    EntryVec backup;
    ev_init(&backup);
    int backup_sel = ctx->selected;
    if (!ev_copy(&backup, &ctx->ev) || !ev_push(&ctx->ev, &p, -1)) {
        ev_free(&backup);
        ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_OOM_ADD));
        return;
    }
    ctx->selected = ctx->ev.count - 1;

    UiMainState st2 = make_ui_state(ctx, ctx->ev.count <= WIFI_SLOT_COUNT ? TR(STR_BANNER_WRITING_SLOT) : NULL, 0.3f);
    if (ctx->ev.count <= WIFI_SLOT_COUNT) ui_render_main_sync(&st2);

    if (commit_or_revert(ctx, &backup, backup_sel, NULL)) {
        int slot = ctx->ev.items[ctx->selected].slot;
        if (slot >= 0) {
            ui_log(UI_LOG_OK, TR(STR_LOG_QR_IMPORTED_SLOT), (const char *)p.ssid, slot + 1);
            char l1[112];
            snprintf(l1, sizeof(l1), TR(STR_CONFIRM_RECONN_L1), slot + 1, (const char *)p.ssid);
            UiMainState st3 = make_ui_state(ctx, NULL, 0.0f);
            if (ui_confirm(&st3, TR(STR_CONFIRM_RECONN_TITLE), l1, TR(STR_CONFIRM_RECONN_L2), false)) {
                run_connect_slot(ctx, slot);
            }
        } else {
            ui_log(UI_LOG_OK, TR(STR_LOG_QR_IMPORTED_SD), (const char *)p.ssid, ctx->ev.count);
        }
    }
    ev_free(&backup);
}

/* ---------------- On-Demand LAN Batch Web Config Callbacks ---------------- */
static char *web_build_state_json(void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx) return NULL;

    cJSON *root = cJSON_CreateObject();
    cJSON *arr  = cJSON_CreateArray();
    if (!root || !arr) {
        cJSON_Delete(root);
        cJSON_Delete(arr);
        return NULL;
    }
    cJSON_AddItemToObject(root, "entries", arr);
    for (int i = 0; i < ctx->ev.count; i++) {
        const UiEntry *e = &ctx->ev.items[i];
        cJSON *o = cJSON_CreateObject();
        if (!o) continue;
        cJSON_AddNumberToObject(o, "slot", e->slot);
        cJSON_AddStringToObject(o, "ssid", (const char *)e->profile.ssid);
        cJSON_AddStringToObject(o, "security", wifi_security_to_string(e->profile.security));
        cJSON_AddStringToObject(o, "password", e->profile.password);
        cJSON_AddBoolToObject(o, "dhcp", e->profile.dhcp);
        cJSON_AddBoolToObject(o, "auto_dns", e->profile.auto_dns);
        if (!e->profile.auto_dns) {
            char b[16];
            profiles_format_ipv4(e->profile.dns1, b);
            cJSON_AddStringToObject(o, "dns1", b);
            profiles_format_ipv4(e->profile.dns2, b);
            cJSON_AddStringToObject(o, "dns2", b);
        }
        if (e->profile.proxy_enable) {
            cJSON_AddStringToObject(o, "proxy_host", e->profile.proxy_host);
            cJSON_AddNumberToObject(o, "proxy_port", e->profile.proxy_port);
        }
        cJSON_AddItemToArray(arr, o);
    }

    char *text = cJSON_Print(root);
    cJSON_Delete(root);
    return text;
}

static bool web_add_wifi(const WifiProfile *p, char *err_buf, size_t err_sz, void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx || !p) return false;

    EntryVec backup;
    ev_init(&backup);
    int backup_sel = ctx->selected;
    if (!ev_copy(&backup, &ctx->ev) || !ev_push(&ctx->ev, p, -1)) {
        ev_free(&backup);
        if (err_buf && err_sz > 0) snprintf(err_buf, err_sz, "Out of memory");
        return false;
    }
    ctx->selected = ctx->ev.count - 1;
    bool ok = commit_or_revert(ctx, &backup, backup_sel, NULL);
    ev_free(&backup);
    if (!ok && err_buf && err_sz > 0) {
        snprintf(err_buf, err_sz, "Commit to NAND/SD failed");
    }
    return ok;
}

static bool web_delete_wifi(int index, char *err_buf, size_t err_sz, void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx || index < 0 || index >= ctx->ev.count) {
        if (err_buf && err_sz > 0) snprintf(err_buf, err_sz, "Index out of range");
        return false;
    }
    EntryVec backup;
    ev_init(&backup);
    int backup_sel = ctx->selected;
    if (!ev_copy(&backup, &ctx->ev)) {
        ev_free(&backup);
        if (err_buf && err_sz > 0) snprintf(err_buf, err_sz, "Out of memory");
        return false;
    }
    ev_remove(&ctx->ev, index);
    clamp_selected(ctx);
    bool ok = commit_or_revert(ctx, &backup, backup_sel, NULL);
    ev_free(&backup);
    if (!ok && err_buf && err_sz > 0) {
        snprintf(err_buf, err_sz, "Commit after delete failed");
    }
    return ok;
}

static bool web_add_dns(const DnsPreset *dp, char *err_buf, size_t err_sz, void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx || !dp) return false;
    if (!dns_list_add(&ctx->dns_presets, dp)) {
        if (err_buf && err_sz > 0) snprintf(err_buf, err_sz, "Out of memory");
        return false;
    }
    return dns_presets_save_file(&ctx->dns_presets, WIFI_DNS_PATH, err_buf, err_sz);
}

static bool web_add_proxy(const ProxyPreset *pp, char *err_buf, size_t err_sz, void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx || !pp) return false;
    if (!proxy_list_add(&ctx->proxy_presets, pp)) {
        if (err_buf && err_sz > 0) snprintf(err_buf, err_sz, "Out of memory");
        return false;
    }
    return proxy_presets_save_file(&ctx->proxy_presets, WIFI_PROXY_PATH, err_buf, err_sz);
}

static void on_settings_dispatch(UiSettingsOp op, int arg_int, const char *arg_str,
                                 UiMainState *st, void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx) return;

    switch (op) {
        case UI_SET_LANG: {
            if (!arg_str || !arg_str[0]) return;
            app_i18n_set_pref(arg_str);
            ui_reload_font();
            char label_buf[CTR_I18N_CODE_MAX];
            const char *pref = app_i18n_current_pref();
            if (strcasecmp(pref, "auto") == 0) {
                const char *active_lbl = app_i18n_option_label(ctr_i18n_active_code(), label_buf, sizeof(label_buf));
                ui_log(UI_LOG_OK, TR(STR_LOG_LANG_CHANGED_AUTO), active_lbl);
            } else {
                const char *lbl = app_i18n_option_label(pref, label_buf, sizeof(label_buf));
                ui_log(UI_LOG_OK, TR(STR_LOG_LANG_CHANGED), lbl);
            }
            ui_log(UI_LOG_INFO, TR(STR_LOG_FONT_LOADED), ui_font_source_label(), ctr_i18n_active_code());
            break;
        }

        case UI_SET_THEME: {
            AppThemeId th = (arg_int == 1) ? APP_THEME_LIGHT : APP_THEME_DARK;
            app_settings_set_theme(th);
            ui_set_theme((int)th);
            ui_log(UI_LOG_OK, TR(STR_LOG_THEME_CHANGED),
                   TR(th == APP_THEME_LIGHT ? STR_THEME_LIGHT : STR_THEME_DARK));
            break;
        }

        case UI_SET_RELOAD_FONT:
            ui_reload_font();
            ui_log(UI_LOG_INFO, TR(STR_LOG_FONT_LOADED), ui_font_source_label(), ctr_i18n_active_code());
            break;

        case UI_SET_AUTO_PROBE: {
            bool en = (arg_int != 0);
            app_settings_set_auto_probe(en);
            ui_log(UI_LOG_OK, TR(STR_LOG_PROBE_SETTING), en ? TR(STR_VAL_ENABLED) : TR(STR_VAL_DISABLED));
            break;
        }

        case UI_SET_WEB_CFG: {
            wifi_net_query_status(&ctx->net);
            static const WebCfgCallbacks k_web_cb = {
                .build_state_json = web_build_state_json,
                .add_wifi         = web_add_wifi,
                .delete_wifi      = web_delete_wifi,
                .add_dns          = web_add_dns,
                .add_proxy        = web_add_proxy
            };
            ui_run_web_cfg_screen(st, &k_web_cb, ctx);
            refresh_state_cards(ctx, st);
            break;
        }

        case UI_SET_RESTORE_SLOT: {
            int slot = arg_int;
            if (slot < 0 || slot >= WIFI_SLOT_COUNT) return;
            if (!wifi_cfg_is_ready()) {
                ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_CFG_UNAVAIL_WRITE));
                return;
            }
            bool bak_occ = false;
            char bak_ssid[WIFI_MAX_SSID_LEN + 1] = {0};
            if (!wifi_slot_peek_backup(slot, &bak_occ, bak_ssid, sizeof(bak_ssid))) {
                ui_log(UI_LOG_WARN, TR(STR_LOG_RESTORE_NO_FILE), slot + 1);
                return;
            }
            char l1[112], l2[112];
            snprintf(l1, sizeof(l1), TR(STR_CONFIRM_RESTORE_L1),
                     slot + 1, bak_occ ? bak_ssid : TR(STR_SET_BAK_EMPTY));
            snprintf(l2, sizeof(l2), TR(STR_CONFIRM_RESTORE_L2), slot + 1);
            if (!ui_confirm(st, TR(STR_CONFIRM_RESTORE_TITLE), l1, l2, true)) {
                return;
            }
            Result r = wifi_slot_restore(slot);
            if (R_SUCCEEDED(r)) {
                rebuild_nand_entries_in_vec(ctx);
                refresh_state_cards(ctx, st);
                ui_log(UI_LOG_OK, TR(STR_LOG_RESTORE_OK), slot + 1);
            } else {
                ui_log(UI_LOG_ERR, TR(STR_LOG_RESTORE_FAIL), slot + 1, (unsigned long)r);
            }
            break;
        }

        case UI_SET_BACKUP_SLOT: {
            int slot = arg_int;
            if (slot < 0 || slot >= WIFI_SLOT_COUNT) return;
            if (!wifi_cfg_is_ready()) {
                ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_CFG_UNAVAIL_WRITE));
                return;
            }
            const char *cur_ssid = ctx->slots[slot].occupied
                                       ? (const char *)ctx->slots[slot].profile.ssid
                                       : TR(STR_SET_BAK_EMPTY);
            char l1[112], l2[112];
            snprintf(l1, sizeof(l1), TR(STR_CONFIRM_BACKUP_L1), slot + 1);
            snprintf(l2, sizeof(l2), TR(STR_CONFIRM_BACKUP_L2), slot + 1, cur_ssid);
            if (!ui_confirm(st, TR(STR_CONFIRM_BACKUP_TITLE), l1, l2, false)) {
                return;
            }
            Result r = wifi_slot_backup(slot, true, NULL);
            if (R_SUCCEEDED(r)) {
                wifi_slots_load_all(ctx->slots);
                refresh_state_cards(ctx, st);
                ui_log(UI_LOG_OK, TR(STR_LOG_BACKUP_UPDATED), slot + 1);
            } else {
                ui_log(UI_LOG_ERR, TR(STR_LOG_BACKUP_FAIL), slot + 1, (unsigned long)r);
            }
            break;
        }
    }
}

/* Dispatch handler for dedicated Quick DNS screen */
static void on_dns_dispatch(UiDnsOp op, int scope, int preset_idx, void *user_ctx) {
    AppCtx *ctx = (AppCtx *)user_ctx;
    if (!ctx) return;

    switch (op) {
        case UI_DNS_APPLY: {
            if (!wifi_cfg_is_ready()) {
                ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_CFG_UNAVAIL_DNS));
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
                    ui_log(UI_LOG_OK, TR(STR_LOG_DNS_APPLIED_ALL), dp->name, cnt);
                } else {
                    ui_log(UI_LOG_ERR, TR(STR_LOG_DNS_ALL_FAIL), (unsigned long)r);
                }
            } else {
                Result r = wifi_slot_apply_dns_commit(scope, dp);
                wifi_slots_load_all(ctx->slots);
                sync_entries_from_slots(ctx);
                if (R_SUCCEEDED(r)) {
                    ui_log(UI_LOG_OK, TR(STR_LOG_DNS_APPLIED_ONE), scope + 1, dp->name);
                } else if (r == -6) {
                    ui_log(UI_LOG_WARN, TR(STR_LOG_DNS_SLOT_EMPTY), scope + 1);
                } else {
                    ui_log(UI_LOG_ERR, TR(STR_LOG_DNS_ONE_FAIL), scope + 1, (unsigned long)r);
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
                ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_DNS_KEEP_ONE));
                return;
            }
            char line1[96];
            snprintf(line1, sizeof(line1), TR(STR_CONFIRM_DEL_DNS_L1),
                     ctx->dns_presets.items[preset_idx].name);
            UiMainState st = make_ui_state(ctx, NULL, 0.0f);
            if (ui_confirm(&st, TR(STR_CONFIRM_DEL_DNS_TITLE), line1, TR(STR_CONFIRM_DEL_DNS_L2), true)) {
                dns_list_remove(&ctx->dns_presets, (size_t)preset_idx);
                save_dns_with_log(&ctx->dns_presets);
            }
            break;
        }

        case UI_PROXY_APPLY: {
            if (!wifi_cfg_is_ready()) {
                ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_CFG_UNAVAIL_PROXY));
                return;
            }
            if (preset_idx < 0 || preset_idx >= (int)ctx->proxy_presets.count) return;
            const ProxyPreset *pp = &ctx->proxy_presets.items[preset_idx];

            if (scope == 3) {
                int cnt = 0;
                Result r = wifi_slots_apply_proxy_all(pp, &cnt);
                wifi_slots_load_all(ctx->slots);
                sync_entries_from_slots(ctx);
                if (R_SUCCEEDED(r)) {
                    ui_log(UI_LOG_OK, TR(STR_LOG_PROXY_APPLIED_ALL), pp->name, cnt);
                } else {
                    ui_log(UI_LOG_ERR, TR(STR_LOG_PROXY_ALL_FAIL), (unsigned long)r);
                }
            } else {
                Result r = wifi_slot_apply_proxy_commit(scope, pp);
                wifi_slots_load_all(ctx->slots);
                sync_entries_from_slots(ctx);
                if (R_SUCCEEDED(r)) {
                    ui_log(UI_LOG_OK, TR(STR_LOG_PROXY_APPLIED_ONE), scope + 1, pp->name);
                } else if (r == -6) {
                    ui_log(UI_LOG_WARN, TR(STR_LOG_PROXY_SLOT_EMPTY), scope + 1);
                } else {
                    ui_log(UI_LOG_ERR, TR(STR_LOG_PROXY_ONE_FAIL), scope + 1, (unsigned long)r);
                }
            }
            break;
        }

        case UI_PROXY_ADD: {
            ProxyPreset np;
            UiMainState st = make_ui_state(ctx, NULL, 0.0f);
            if (ui_prompt_new_proxy_preset(&st, &np)) {
                if (proxy_list_add(&ctx->proxy_presets, &np)) {
                    save_proxy_with_log(&ctx->proxy_presets);
                }
            }
            break;
        }

        case UI_PROXY_DEL: {
            if (preset_idx < 0 || preset_idx >= (int)ctx->proxy_presets.count) return;
            if (ctx->proxy_presets.count <= 1) {
                ui_log(UI_LOG_WARN, "%s", TR(STR_LOG_PROXY_KEEP_ONE));
                return;
            }
            char line1[96];
            snprintf(line1, sizeof(line1), TR(STR_CONFIRM_DEL_PROXY_L1),
                     ctx->proxy_presets.items[preset_idx].name);
            UiMainState st = make_ui_state(ctx, NULL, 0.0f);
            if (ui_confirm(&st, TR(STR_CONFIRM_DEL_PROXY_TITLE), line1, TR(STR_CONFIRM_DEL_PROXY_L2), true)) {
                proxy_list_remove(&ctx->proxy_presets, (size_t)preset_idx);
                save_proxy_with_log(&ctx->proxy_presets);
            }
            break;
        }
    }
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
#ifdef POCKLET_APPLET
    /* System Applet mode (Pocklet): NotUseRomFS=1, no ptm:sysm; mcu:hwc is granted in manifest */
    bool romfs_ok = false;
    bool mcu_ok   = R_SUCCEEDED(mcuHwcInit());
#else
    osSetSpeedupEnable(true);
    bool romfs_ok = R_SUCCEEDED(romfsInit());
    bool mcu_ok   = R_SUCCEEDED(mcuHwcInit());
#endif

    /* Load persisted language & theme BEFORE citro2d font init so Layer 3 probes the active locale */
    profiles_ensure_dir(WIFI_MANAGER_DIR);
    app_i18n_init();

    ui_set_theme((int)app_settings_get_theme());
    ui_init(mcu_ok);
    ui_log_init_file();
    wifi_cfg_set_logger(on_wifi_diag_log);
    ui_log(UI_LOG_INFO, TR(STR_LOG_FONT_LOADED), ui_font_source_label(), ctr_i18n_active_code());

    AppCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ev_init(&ctx.ev);
    ev_init(&ctx.snap);
    dns_list_init(&ctx.dns_presets);
    proxy_list_init(&ctx.proxy_presets);

    /* 1. Initialize CFG service (cfg:i with automatic fallback to cfg:s) */
    Result cfg_res = wifi_cfg_init();
    if (R_FAILED(cfg_res)) {
        ui_log(UI_LOG_ERR, TR(STR_LOG_CFG_INIT_FAIL), (unsigned long)cfg_res);
    }

    /* 2. Initialize AC:I / AC:U / PTM:U / SOC:U networking services */
    Result net_res = wifi_net_init();
    if (R_SUCCEEDED(net_res)) {
        wifi_net_query_status(&ctx.net);
        if (wifi_aci_is_ready()) {
            ui_log(UI_LOG_OK, TR(STR_LOG_SVC_READY_ACI), wifi_cfg_service_name());
        } else {
            ui_log(UI_LOG_WARN, TR(STR_LOG_SVC_READY_ACU), wifi_cfg_service_name());
        }
    } else {
        ui_log(UI_LOG_WARN, TR(STR_LOG_AC_INIT_FAIL), (unsigned long)net_res);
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
            ui_log(UI_LOG_OK, TR(STR_LOG_AUTO_BACKUP), backed);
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
        ui_log(UI_LOG_ERR, TR(STR_LOG_LOAD_SD_FAIL), err);
    }
    for (size_t i = 0; i < sd_list.count; i++) {
        ev_push(&ctx.ev, &sd_list.items[i], -1);
    }
    profiles_list_free(&sd_list);

    dns_presets_load_file(&ctx.dns_presets, WIFI_DNS_PATH, true, err, sizeof(err));
    proxy_presets_load_file(&ctx.proxy_presets, WIFI_PROXY_PATH, true, err, sizeof(err));
    ctx.selected = 0;

    u64 last_status_poll = osGetTime();

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();
        int count = ctx.ev.count;

        if (ctx.moving) {
            /* ---------------- Move mode: preview only, A commits, B reverts ---------------- */
            if (kDown & KEY_UP) {
                ctx.selected = ev_move_cyclic(&ctx.ev, ctx.selected, -1);
            } else if (kDown & KEY_DOWN) {
                ctx.selected = ev_move_cyclic(&ctx.ev, ctx.selected, +1);
            } else if (kDown & KEY_A) {
                action_confirm_move(&ctx);
            } else if (kDown & KEY_B) {
                action_cancel_move(&ctx);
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
                        break;
                    case UI_ACT_SCAN:
                        action_scan_qr(&ctx);
                        break;
                    case UI_ACT_COPY:
                        action_copy(&ctx);
                        break;
                    case UI_ACT_SHARE_QR:
                        action_share_qr(&ctx);
                        break;
                    case UI_ACT_DNS: {
                        UiMainState st = make_ui_state(&ctx, NULL, 0.0f);
                        int scope = (ctx.selected >= 0 && ctx.selected < ctx.ev.count &&
                                     ctx.ev.items[ctx.selected].slot >= 0)
                                        ? ctx.ev.items[ctx.selected].slot : 3;
                        ui_run_net_tools_screen(&st, &ctx.dns_presets, &ctx.proxy_presets,
                                                scope, on_dns_dispatch, &ctx);
                        wifi_slots_load_all(ctx.slots);
                        sync_entries_from_slots(&ctx);
                        break;
                    }
                    case UI_ACT_SETTINGS: {
                        UiMainState st = make_ui_state(&ctx, NULL, 0.0f);
                        ui_run_settings_screen(&st, on_settings_dispatch, &ctx);
                        break;
                    }
                    case UI_ACT_THEME:
                        action_toggle_theme();
                        break;
                    case UI_ACT_ROW:
                        if (tapped_row >= 0 && tapped_row < count) {
                            ctx.selected = tapped_row;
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
                } else if (kDown & KEY_DOWN) {
                    ctx.selected = (ctx.selected + 1) % count;
                } else if (kDown & KEY_L) {
                    ctx.selected -= ui_main_page_rows();
                    if (ctx.selected < 0) ctx.selected = 0;
                } else if (kDown & KEY_R) {
                    ctx.selected += ui_main_page_rows();
                    if (ctx.selected > count - 1) ctx.selected = count - 1;
                }
            }

            if (kDown & KEY_A) {
                action_edit(&ctx);
            } else if (kDown & KEY_X) {
                action_begin_move(&ctx);
            } else if (kDown & KEY_Y) {
                action_connect(&ctx);
            } else if (kDown & KEY_SELECT) {
                action_delete(&ctx);
            }
        }

        u64 now = osGetTime();
        if (now - last_status_poll >= 3000ULL) {
            last_status_poll = now;
            wifi_net_query_status(&ctx.net);
            if (!ctx.net.connected) {
                memset(&ctx.probe, 0, sizeof(ctx.probe));
            }
        }

        UiMainState st = make_ui_state(&ctx, NULL, 0.0f);
        ui_render_main(&st);
    }

    ev_free(&ctx.ev);
    ev_free(&ctx.snap);
    dns_list_free(&ctx.dns_presets);
    proxy_list_free(&ctx.proxy_presets);
    wifi_net_exit();
    wifi_cfg_exit();
    ui_exit();
    if (mcu_ok) mcuHwcExit();
    if (romfs_ok) romfsExit();
    gfxExit();
    return 0;
}
