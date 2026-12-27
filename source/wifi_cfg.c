#include "wifi_cfg.h"
#include "pbkdf2.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef __3DS__
#include <arpa/inet.h>
#include <malloc.h>
#include <netinet/in.h>
#include <unistd.h>
#endif

u32 wifi_slot_blk_id(int slot_idx) {
    if (slot_idx < 0 || slot_idx >= WIFI_SLOT_COUNT) slot_idx = WIFI_DEFAULT_SLOT_IDX;
    return WIFI_SLOT1_BLK_ID + (u32)slot_idx;
}

void wifi_slot_backup_path(int slot_idx, char *out, size_t out_sz) {
    if (slot_idx < 0 || slot_idx >= WIFI_SLOT_COUNT) slot_idx = WIFI_DEFAULT_SLOT_IDX;
    snprintf(out, out_sz, "%s/slot%d_backup.bin", WIFI_MANAGER_DIR, slot_idx + 1);
}

/* ============================================================================
 * CRC-16 Calculations (Polynomial 0xA001 reflected = reversed 0x8005)
 * Covers 0x0410 bytes starting at offset 0x0004 (0x0004 .. 0x0413).
 * ============================================================================ */
static u16 crc16_ibm_calc(const u8 *data, size_t len, u16 init) {
    u16 crc = init;
    for (size_t i = 0; i < len; i++) {
        crc ^= (u16)data[i];
        for (int b = 0; b < 8; b++) {
            if (crc & 0x0001U) {
                crc = (u16)((crc >> 1) ^ 0xA001U);
            } else {
                crc = (u16)(crc >> 1);
            }
        }
    }
    return crc;
}

u16 wifi_crc16_arc(const u8 *data, size_t len) {
    return crc16_ibm_calc(data, len, 0x0000U);
}

u16 wifi_crc16_modbus(const u8 *data, size_t len) {
    return crc16_ibm_calc(data, len, 0xFFFFU);
}

static void slot_recompute_crc(WifiSlotBlock *slot, WifiCrcMode crc_mode) {
    const u8 *crc_region = ((const u8 *)slot) + WIFI_SLOT_CRC_OFFSET;
    slot->crc16 = (crc_mode == WIFI_CRC_MODBUS)
                      ? wifi_crc16_modbus(crc_region, WIFI_SLOT_CRC_LEN)
                      : wifi_crc16_arc(crc_region, WIFI_SLOT_CRC_LEN);
}

WifiCrcMode wifi_slot_detect_crc_mode(const WifiSlotBlock *slot) {
    if (!slot) return WIFI_CRC_ARC;
    const u8 *payload = ((const u8 *)slot) + WIFI_SLOT_CRC_OFFSET;
    u16 calc_arc    = wifi_crc16_arc(payload, WIFI_SLOT_CRC_LEN);
    u16 calc_modbus = wifi_crc16_modbus(payload, WIFI_SLOT_CRC_LEN);

    if (slot->primary.is_set && slot->crc16 == calc_modbus && slot->crc16 != calc_arc) {
        return WIFI_CRC_MODBUS;
    }
    return WIFI_CRC_ARC;
}

bool wifi_slot_apply_profile(WifiSlotBlock *slot, const WifiProfile *profile, WifiCrcMode crc_mode) {
    if (!slot || !profile) return false;
    if (profile->ssid_len == 0 || profile->ssid_len > WIFI_MAX_SSID_LEN) return false;

    size_t pass_len = strlen(profile->password);
    if (pass_len > WIFI_MAX_PASS_LEN) return false;

    /* Preserve unknown header/reserved/tail regions from the NAND template. */
    memset(&slot->primary, 0, sizeof(slot->primary));
    memset(&slot->secondary, 0, sizeof(slot->secondary));

    /* Primary network structure (offset 0x0004) */
    slot->primary.is_set       = 1;
    slot->primary.is_enabled   = 1;
    slot->primary.struct_index = 0;
    slot->primary.pad0         = 0;

    /* Copy RAW UTF-8 SSID bytes directly without ASCII filtering */
    memcpy(slot->primary.ssid, profile->ssid, profile->ssid_len);
    slot->primary.ssid_len      = profile->ssid_len;
    slot->primary.security_type = (u8)profile->security;

    /* Copy plaintext password / WEP key */
    if (profile->security != WIFI_SEC_OPEN && pass_len > 0) {
        memcpy(slot->primary.passphrase, profile->password, pass_len);
    }

    /* Derive 32-byte WPA/WPA2 PMK via PBKDF2-HMAC-SHA1 (4096 iterations, raw UTF-8 SSID salt) */
    if (wifi_security_is_wpa(profile->security)) {
        if (!wifi_derive_pmk((const uint8_t *)profile->password, pass_len,
                             profile->ssid, profile->ssid_len,
                             slot->primary.pmk)) {
            return false;
        }
    } else {
        memset(slot->primary.pmk, 0, sizeof(slot->primary.pmk));
    }

    /* Keep secondary (WPS) structure disabled so AC always picks primary */
    slot->secondary.is_set       = 0;
    slot->secondary.is_enabled   = 0;
    slot->secondary.struct_index = 1;

    /* IP & DNS settings (offset 0x0340) */
    slot->auto_ip   = profile->dhcp ? 1 : 0;
    slot->auto_dns  = profile->auto_dns ? 1 : 0;
    slot->pad_ip[0] = 0;
    slot->pad_ip[1] = 0;

    if (profile->dhcp) {
        memset(slot->ip_addr, 0, 4);
        memset(slot->gateway, 0, 4);
        memset(slot->subnet_mask, 0, 4);
    } else {
        memcpy(slot->ip_addr, profile->ip, 4);
        memcpy(slot->gateway, profile->gateway, 4);
        memcpy(slot->subnet_mask, profile->subnet, 4);
    }

    if (profile->auto_dns) {
        memset(slot->dns_primary, 0, 4);
        memset(slot->dns_secondary, 0, 4);
    } else {
        memcpy(slot->dns_primary, profile->dns1, 4);
        memcpy(slot->dns_secondary, profile->dns2, 4);
    }

    /* Clear cached session state (AP MAC / channel / IP) so AC does a clean scan */
    slot->recent_status = 0;
    memset(slot->recent_local_ip, 0, 4);
    memset(slot->recent_ap_mac, 0, 6);
    slot->recent_channel = 0;
    slot->pad_recent     = 0;

    /* Proxy settings (offset 0x0368 .. 0x040F) */
    memset(slot->proxy_host, 0, sizeof(slot->proxy_host));
    memset(slot->proxy_user, 0, sizeof(slot->proxy_user));
    memset(slot->proxy_pass, 0, sizeof(slot->proxy_pass));
    if (profile->proxy_enable && profile->proxy_host[0] != '\0') {
        slot->proxy_enable = 1;
        slot->proxy_port   = profile->proxy_port ? profile->proxy_port : WIFI_DEFAULT_PORT;
        snprintf(slot->proxy_host, sizeof(slot->proxy_host), "%s", profile->proxy_host);
        if (profile->proxy_auth) {
            slot->proxy_auth = 1;
            snprintf(slot->proxy_user, sizeof(slot->proxy_user), "%s", profile->proxy_user);
            snprintf(slot->proxy_pass, sizeof(slot->proxy_pass), "%s", profile->proxy_pass);
        } else {
            slot->proxy_auth = 0;
        }
    } else {
        slot->proxy_enable = 0;
        slot->proxy_auth   = 0;
        slot->proxy_port   = 1; /* 3DS default when proxy disabled */
    }

    /* MTU (offset 0x0412) */
    if (profile->mtu >= 576 && profile->mtu <= 1500) {
        slot->mtu = profile->mtu;
    } else if (slot->mtu < 576 || slot->mtu > 1500) {
        slot->mtu = WIFI_DEFAULT_MTU;
    }

    slot_recompute_crc(slot, crc_mode);
    return true;
}

bool wifi_slot_apply_dns_only(WifiSlotBlock *slot, const DnsPreset *dns, WifiCrcMode crc_mode) {
    if (!slot || !dns) return false;
    bool has_primary   = (slot->primary.is_set && slot->primary.ssid_len > 0);
    bool has_secondary = (slot->secondary.is_set && slot->secondary.ssid_len > 0);
    if (!has_primary && !has_secondary) return false;

    slot->auto_dns = dns->auto_dns ? 1 : 0;
    if (dns->auto_dns) {
        memset(slot->dns_primary, 0, 4);
        memset(slot->dns_secondary, 0, 4);
    } else {
        memcpy(slot->dns_primary, dns->dns1, 4);
        memcpy(slot->dns_secondary, dns->dns2, 4);
    }

    slot_recompute_crc(slot, crc_mode);
    return true;
}

void wifi_slot_clear_block(WifiSlotBlock *slot, WifiCrcMode crc_mode) {
    if (!slot) return;
    memset(&slot->primary, 0, sizeof(slot->primary));
    memset(&slot->secondary, 0, sizeof(slot->secondary));
    slot->primary.struct_index   = 0;
    slot->secondary.struct_index = 1;
    slot->auto_ip   = 1;
    slot->auto_dns  = 1;
    memset(slot->ip_addr, 0, 4);
    memset(slot->gateway, 0, 4);
    memset(slot->subnet_mask, 0, 4);
    memset(slot->dns_primary, 0, 4);
    memset(slot->dns_secondary, 0, 4);
    slot->recent_status = 0;
    memset(slot->recent_local_ip, 0, 4);
    memset(slot->recent_ap_mac, 0, 6);
    slot->recent_channel = 0;
    slot->proxy_enable   = 0;
    slot->proxy_auth     = 0;
    slot->proxy_port     = 1;
    memset(slot->proxy_host, 0, sizeof(slot->proxy_host));
    memset(slot->proxy_user, 0, sizeof(slot->proxy_user));
    memset(slot->proxy_pass, 0, sizeof(slot->proxy_pass));
    slot->mtu = WIFI_DEFAULT_MTU;
    slot_recompute_crc(slot, crc_mode);
}

bool wifi_slot_extract_profile(const WifiSlotBlock *slot, int slot_idx, WifiProfile *out_profile) {
    if (!slot || !out_profile) return false;
    profiles_init_default(out_profile);

    const WifiNetworkStruct *net = &slot->primary;
    if ((!net->is_set || net->ssid_len == 0) &&
        slot->secondary.is_set && slot->secondary.ssid_len > 0) {
        net = &slot->secondary;
    }

    if (!net->is_set || net->ssid_len == 0 || net->ssid_len > WIFI_MAX_SSID_LEN) {
        return false;
    }

    memcpy(out_profile->ssid, net->ssid, net->ssid_len);
    out_profile->ssid[net->ssid_len] = '\0';
    out_profile->ssid_len            = net->ssid_len;

    snprintf(out_profile->name, sizeof(out_profile->name), "槽位%d: %s",
             (slot_idx >= 0 && slot_idx < WIFI_SLOT_COUNT) ? (slot_idx + 1) : 3,
             (const char *)out_profile->ssid);

    if (net->security_type <= WIFI_SEC_WPA2_PSK_AES) {
        out_profile->security = (WifiSecurity)net->security_type;
    } else {
        out_profile->security = WIFI_SEC_WPA2_PSK_AES;
    }

    size_t plen = 0;
    while (plen < WIFI_MAX_PASS_LEN && net->passphrase[plen] != '\0') {
        plen++;
    }
    memcpy(out_profile->password, net->passphrase, plen);
    out_profile->password[plen] = '\0';

    out_profile->dhcp     = (slot->auto_ip != 0);
    out_profile->auto_dns = (slot->auto_dns != 0);

    memcpy(out_profile->ip, slot->ip_addr, 4);
    memcpy(out_profile->gateway, slot->gateway, 4);
    memcpy(out_profile->subnet, slot->subnet_mask, 4);
    memcpy(out_profile->dns1, slot->dns_primary, 4);
    memcpy(out_profile->dns2, slot->dns_secondary, 4);

    out_profile->proxy_enable = (slot->proxy_enable != 0);
    out_profile->proxy_auth   = (slot->proxy_auth != 0);
    out_profile->proxy_port   = (slot->proxy_port >= 1) ? slot->proxy_port : WIFI_DEFAULT_PORT;
    snprintf(out_profile->proxy_host, sizeof(out_profile->proxy_host), "%.*s",
             (int)WIFI_MAX_PROXY_HOST, slot->proxy_host);
    snprintf(out_profile->proxy_user, sizeof(out_profile->proxy_user), "%.*s",
             (int)WIFI_MAX_PROXY_USER, slot->proxy_user);
    snprintf(out_profile->proxy_pass, sizeof(out_profile->proxy_pass), "%.*s",
             (int)WIFI_MAX_PROXY_PASS, slot->proxy_pass);

    out_profile->mtu = (slot->mtu >= 576 && slot->mtu <= 1500) ? slot->mtu : WIFI_DEFAULT_MTU;
    return true;
}

#ifdef __3DS__

/* ============================================================================
 * 3DS CFG Service Session (cfg:i with automatic fallback to cfg:s)
 * ============================================================================ */
typedef enum {
    CFG_SVC_NONE = 0,
    CFG_SVC_I    = 1,
    CFG_SVC_S    = 2
} CfgSvcType;

static Handle     s_cfg_handle  = 0;
static CfgSvcType s_cfg_type    = CFG_SVC_NONE;
static bool       s_ac_ready    = false;
static bool       s_soc_ready   = false;
static u32       *s_soc_buf     = NULL;
static bool       s_ptm_ready   = false;

#define SOC_BUFFER_ALIGN 0x1000
#define SOC_BUFFER_SIZE  0x10000

Result wifi_cfg_init(void) {
    if (s_cfg_handle != 0) return 0;

    Result res = srvGetServiceHandle(&s_cfg_handle, "cfg:i");
    if (R_SUCCEEDED(res)) {
        s_cfg_type = CFG_SVC_I;
        return 0;
    }

    res = srvGetServiceHandle(&s_cfg_handle, "cfg:s");
    if (R_SUCCEEDED(res)) {
        s_cfg_type = CFG_SVC_S;
        return 0;
    }

    s_cfg_handle = 0;
    s_cfg_type   = CFG_SVC_NONE;
    return res;
}

void wifi_cfg_exit(void) {
    if (s_cfg_handle != 0) {
        svcCloseHandle(s_cfg_handle);
        s_cfg_handle = 0;
    }
    s_cfg_type = CFG_SVC_NONE;
}

const char *wifi_cfg_service_name(void) {
    switch (s_cfg_type) {
        case CFG_SVC_I: return "cfg:i";
        case CFG_SVC_S: return "cfg:s";
        default:        return "none";
    }
}

bool wifi_cfg_is_ready(void) {
    return s_cfg_handle != 0;
}

Result wifi_cfgi_get_blk8(u32 size, u32 blk_id, void *out_data) {
    if (s_cfg_handle == 0 || !out_data || size == 0) return -1;

    u16 cmd_id = (s_cfg_type == CFG_SVC_I) ? 0x0801 : 0x0401;
    u32 *cmdbuf = getThreadCommandBuffer();
    cmdbuf[0] = IPC_MakeHeader(cmd_id, 2, 2);
    cmdbuf[1] = size;
    cmdbuf[2] = blk_id;
    cmdbuf[3] = IPC_Desc_Buffer(size, IPC_BUFFER_W);
    cmdbuf[4] = (u32)out_data;

    Result ret = svcSendSyncRequest(s_cfg_handle);
    if (R_FAILED(ret)) return ret;
    return (Result)cmdbuf[1];
}

Result wifi_cfgi_set_blk8(u32 size, u32 blk_id, const void *in_data) {
    if (s_cfg_handle == 0 || !in_data || size == 0) return -1;

    u16 cmd_id = (s_cfg_type == CFG_SVC_I) ? 0x0802 : 0x0402;
    u32 *cmdbuf = getThreadCommandBuffer();
    cmdbuf[0] = IPC_MakeHeader(cmd_id, 2, 2);
    cmdbuf[1] = blk_id;
    cmdbuf[2] = size;
    cmdbuf[3] = IPC_Desc_Buffer(size, IPC_BUFFER_R);
    cmdbuf[4] = (u32)in_data;

    Result ret = svcSendSyncRequest(s_cfg_handle);
    if (R_FAILED(ret)) return ret;
    return (Result)cmdbuf[1];
}

Result wifi_cfgi_update_savegame(void) {
    if (s_cfg_handle == 0) return -1;

    u16 cmd_id = (s_cfg_type == CFG_SVC_I) ? 0x0803 : 0x0403;
    u32 *cmdbuf = getThreadCommandBuffer();
    cmdbuf[0] = IPC_MakeHeader(cmd_id, 0, 0);

    Result ret = svcSendSyncRequest(s_cfg_handle);
    if (R_FAILED(ret)) return ret;
    return (Result)cmdbuf[1];
}

Result wifi_slot_read(int slot_idx, WifiSlotBlock *out_slot) {
    if (!out_slot) return -1;
    memset(out_slot, 0, sizeof(*out_slot));
    return wifi_cfgi_get_blk8(WIFI_SLOT_BLK_SIZE, wifi_slot_blk_id(slot_idx), out_slot);
}

Result wifi_slot_write_raw(int slot_idx, const WifiSlotBlock *slot) {
    if (!slot) return -1;
    Result res = wifi_cfgi_set_blk8(WIFI_SLOT_BLK_SIZE, wifi_slot_blk_id(slot_idx), slot);
    if (R_FAILED(res)) return res;
    return wifi_cfgi_update_savegame();
}

bool wifi_slot_backup_exists(int slot_idx) {
    char path[128];
    wifi_slot_backup_path(slot_idx, path, sizeof(path));
    struct stat st;
    return (stat(path, &st) == 0 && st.st_size == WIFI_SLOT_BLK_SIZE);
}

Result wifi_slot_backup(int slot_idx, bool overwrite, bool *out_created) {
    if (out_created) *out_created = false;
    if (!overwrite && wifi_slot_backup_exists(slot_idx)) {
        return 0;
    }

    WifiSlotBlock slot;
    Result res = wifi_slot_read(slot_idx, &slot);
    if (R_FAILED(res)) return res;

    profiles_ensure_dir(WIFI_MANAGER_DIR);

    char path[128], tmp_path[144];
    wifi_slot_backup_path(slot_idx, path, sizeof(path));
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);

    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) return -2;

    size_t written = fwrite(&slot, 1, sizeof(slot), fp);
    int flush_ok = (fflush(fp) == 0);
    fclose(fp);

    if (written != sizeof(slot) || !flush_ok) {
        remove(tmp_path);
        return -3;
    }

    remove(path);
    if (rename(tmp_path, path) != 0) {
        remove(tmp_path);
        return -4;
    }

    if (out_created) *out_created = true;
    return 0;
}

Result wifi_slot_restore(int slot_idx) {
    char path[128];
    wifi_slot_backup_path(slot_idx, path, sizeof(path));

    FILE *fp = fopen(path, "rb");
    if (!fp) return -2;

    WifiSlotBlock slot;
    size_t nread = fread(&slot, 1, sizeof(slot), fp);
    fclose(fp);
    if (nread != sizeof(slot)) return -3;

    return wifi_slot_write_raw(slot_idx, &slot);
}

Result wifi_slot_apply_and_commit(int slot_idx, const WifiProfile *profile) {
    if (!profile) return -1;

    if (!wifi_slot_backup_exists(slot_idx)) {
        Result bres = wifi_slot_backup(slot_idx, false, NULL);
        if (R_FAILED(bres)) return bres;
    }

    WifiSlotBlock slot;
    Result res = wifi_slot_read(slot_idx, &slot);
    if (R_FAILED(res)) return res;

    WifiCrcMode crc_mode = wifi_slot_detect_crc_mode(&slot);
    if (!wifi_slot_apply_profile(&slot, profile, crc_mode)) {
        return -5;
    }
    return wifi_slot_write_raw(slot_idx, &slot);
}

Result wifi_slot_apply_dns_commit(int slot_idx, const DnsPreset *dns) {
    if (!dns) return -1;

    if (!wifi_slot_backup_exists(slot_idx)) {
        Result bres = wifi_slot_backup(slot_idx, false, NULL);
        if (R_FAILED(bres)) return bres;
    }

    WifiSlotBlock slot;
    Result res = wifi_slot_read(slot_idx, &slot);
    if (R_FAILED(res)) return res;

    WifiCrcMode crc_mode = wifi_slot_detect_crc_mode(&slot);
    if (!wifi_slot_apply_dns_only(&slot, dns, crc_mode)) {
        return -6; /* Slot is empty */
    }
    return wifi_slot_write_raw(slot_idx, &slot);
}

Result wifi_slots_apply_dns_all(const DnsPreset *dns, int *out_updated) {
    if (out_updated) *out_updated = 0;
    if (!dns) return -1;

    int updated = 0;
    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        WifiSlotBlock slot;
        if (R_FAILED(wifi_slot_read(i, &slot))) continue;
        WifiCrcMode crc_mode = wifi_slot_detect_crc_mode(&slot);
        if (!wifi_slot_apply_dns_only(&slot, dns, crc_mode)) continue;

        if (!wifi_slot_backup_exists(i)) {
            wifi_slot_backup(i, false, NULL);
        }
        Result wres = wifi_cfgi_set_blk8(WIFI_SLOT_BLK_SIZE, wifi_slot_blk_id(i), &slot);
        if (R_FAILED(wres)) return wres;
        updated++;
    }

    if (out_updated) *out_updated = updated;
    if (updated == 0) return -6;
    return wifi_cfgi_update_savegame();
}

Result wifi_slot_clear_commit(int slot_idx) {
    if (!wifi_slot_backup_exists(slot_idx)) {
        Result bres = wifi_slot_backup(slot_idx, false, NULL);
        if (R_FAILED(bres)) return bres;
    }

    WifiSlotBlock slot;
    Result res = wifi_slot_read(slot_idx, &slot);
    if (R_FAILED(res)) return res;

    WifiCrcMode crc_mode = wifi_slot_detect_crc_mode(&slot);
    wifi_slot_clear_block(&slot, crc_mode);
    return wifi_slot_write_raw(slot_idx, &slot);
}

Result wifi_slot_import_profile(int slot_idx, WifiProfile *out_profile) {
    if (!out_profile) return -1;

    WifiSlotBlock slot;
    Result res = wifi_slot_read(slot_idx, &slot);
    if (R_FAILED(res)) return res;

    if (!wifi_slot_extract_profile(&slot, slot_idx, out_profile)) {
        return -6;
    }
    return 0;
}

void wifi_slots_load_all(WifiSlotSummary slots[WIFI_SLOT_COUNT]) {
    if (!slots) return;
    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        memset(&slots[i], 0, sizeof(slots[i]));
        slots[i].backup_exists = wifi_slot_backup_exists(i);
        if (!wifi_cfg_is_ready()) continue;

        WifiSlotBlock blk;
        if (R_SUCCEEDED(wifi_slot_read(i, &blk))) {
            slots[i].occupied = wifi_slot_extract_profile(&blk, i, &slots[i].profile);
        }
    }
}

/* ============================================================================
 * AC:U & SOC Networking Helpers (No-Reboot Immediate Reconnect to Any Slot)
 * ============================================================================ */
static Result acu_close_async_ipc(Handle close_event) {
    Handle *ac_handle = acGetSessionHandle();
    if (!ac_handle || *ac_handle == 0) return -1;

    u32 *cmdbuf = getThreadCommandBuffer();
    cmdbuf[0] = IPC_MakeHeader(0x0008, 0, 4); /* ACU:CloseAsync */
    cmdbuf[1] = IPC_Desc_CurProcessId();
    cmdbuf[2] = 0;
    cmdbuf[3] = IPC_Desc_SharedHandles(1);
    cmdbuf[4] = (u32)close_event;

    Result ret = svcSendSyncRequest(*ac_handle);
    if (R_FAILED(ret)) return ret;
    return (Result)cmdbuf[1];
}

static Result acu_cancel_connect_async_ipc(void) {
    Handle *ac_handle = acGetSessionHandle();
    if (!ac_handle || *ac_handle == 0) return -1;

    u32 *cmdbuf = getThreadCommandBuffer();
    cmdbuf[0] = IPC_MakeHeader(0x0007, 0, 2); /* ACU:CancelConnectAsync */
    cmdbuf[1] = IPC_Desc_CurProcessId();
    cmdbuf[2] = 0;

    Result ret = svcSendSyncRequest(*ac_handle);
    if (R_FAILED(ret)) return ret;
    return (Result)cmdbuf[1];
}

Result wifi_net_init(void) {
    if (!s_ptm_ready && R_SUCCEEDED(ptmuInit())) {
        s_ptm_ready = true;
    }

    if (!s_ac_ready) {
        Result res = acInit();
        if (R_FAILED(res)) return res;
        s_ac_ready = true;
    }

    if (!s_soc_ready) {
        s_soc_buf = (u32 *)memalign(SOC_BUFFER_ALIGN, SOC_BUFFER_SIZE);
        if (s_soc_buf) {
            if (R_SUCCEEDED(socInit(s_soc_buf, SOC_BUFFER_SIZE))) {
                s_soc_ready = true;
            } else {
                free(s_soc_buf);
                s_soc_buf = NULL;
            }
        }
    }
    return 0;
}

void wifi_net_exit(void) {
    if (s_soc_ready) {
        socExit();
        s_soc_ready = false;
    }
    if (s_soc_buf) {
        free(s_soc_buf);
        s_soc_buf = NULL;
    }
    if (s_ac_ready) {
        acExit();
        s_ac_ready = false;
    }
    if (s_ptm_ready) {
        ptmuExit();
        s_ptm_ready = false;
    }
}

void wifi_net_query_status(WifiConnectReport *report) {
    if (!report) return;
    memset(report, 0, sizeof(*report));
    snprintf(report->ip_str, sizeof(report->ip_str), "0.0.0.0");

    if (!s_ac_ready) return;

    u32 status = 0;
    u32 wifi   = 0;
    if (R_SUCCEEDED(ACU_GetStatus(&status))) {
        report->ac_status = status;
    }
    if (R_SUCCEEDED(ACU_GetWifiStatus(&wifi))) {
        report->wifi_strength = wifi;
    }

    report->connected = (report->ac_status == 3 || report->wifi_strength != 0);

    if (report->connected) {
        if (s_soc_ready) {
            u32 ip = (u32)gethostid();
            if (ip != 0 && ip != htonl(INADDR_LOOPBACK)) {
                struct in_addr ia;
                ia.s_addr = ip;
                snprintf(report->ip_str, sizeof(report->ip_str), "%s", inet_ntoa(ia));
            }
        }

        char raw_ssid[WIFI_MAX_SSID_LEN + 1];
        memset(raw_ssid, 0, sizeof(raw_ssid));
        u32 ssid_len = 0;
        if (R_SUCCEEDED(ACU_GetSSIDLength(&ssid_len)) && ssid_len > 0 && ssid_len <= WIFI_MAX_SSID_LEN) {
            if (R_SUCCEEDED(ACU_GetSSID(raw_ssid))) {
                memcpy(report->active_ssid, raw_ssid, ssid_len);
                report->active_ssid[ssid_len] = '\0';
                report->active_ssid_len       = ssid_len;
            }
        } else if (R_SUCCEEDED(ACU_GetSSID(raw_ssid)) && raw_ssid[0] != '\0') {
            raw_ssid[WIFI_MAX_SSID_LEN] = '\0';
            snprintf(report->active_ssid, sizeof(report->active_ssid), "%s", raw_ssid);
            report->active_ssid_len = (u32)strlen(report->active_ssid);
        }
    }
}

static u32 ap_type_for_slot(int slot_idx) {
    switch (slot_idx) {
        case 0:  return AC_AP_TYPE_SLOT1;
        case 1:  return AC_AP_TYPE_SLOT2;
        default: return AC_AP_TYPE_SLOT3;
    }
}

Result wifi_net_reconnect_slot(int slot_idx,
                               WifiConnectReport *report,
                               WifiConnectProgressFn progress_cb,
                               void *user_ctx) {
    if (!report) return -1;
    memset(report, 0, sizeof(*report));
    snprintf(report->ip_str, sizeof(report->ip_str), "0.0.0.0");

    if (!s_ac_ready) {
        report->result = -1;
        return report->result;
    }

    u32 cur_status = 0;
    ACU_GetStatus(&cur_status);
    if (cur_status == 2 || cur_status == 3) {
        if (progress_cb) progress_cb("正在断开旧连接...", 0, cur_status, user_ctx);

        Handle close_ev = 0;
        if (R_SUCCEEDED(svcCreateEvent(&close_ev, RESET_ONESHOT))) {
            if (cur_status == 2) {
                acu_cancel_connect_async_ipc();
            }
            if (R_SUCCEEDED(acu_close_async_ipc(close_ev))) {
                svcWaitSynchronization(close_ev, 3000000000LL);
            }
            svcCloseHandle(close_ev);
        }
        svcSleepThread(300000000LL);
    }

    acuConfig cfg;
    memset(&cfg, 0, sizeof(cfg));

    Result res = ACU_CreateDefaultConfig(&cfg);
    if (R_FAILED(res)) {
        report->result = res;
        return res;
    }
    ACU_SetNetworkArea(&cfg, 2);
    ACU_SetAllowApType(&cfg, ap_type_for_slot(slot_idx));
    ACU_SetRequestEulaVersion(&cfg);

    Handle conn_ev = 0;
    res = svcCreateEvent(&conn_ev, RESET_ONESHOT);
    if (R_FAILED(res)) {
        report->result = res;
        return res;
    }

    u64 start_ms = osGetTime();
    res = ACU_ConnectAsync(&cfg, conn_ev);
    if (R_FAILED(res)) {
        svcCloseHandle(conn_ev);
        ACU_GetLastErrorCode(&report->last_error);
        ACU_GetLastDetailErrorCode(&report->detail_error);
        report->result = res;
        return res;
    }

    const u64 timeout_ms = 25000ULL;
    bool completed = false;

    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_B) {
            acu_cancel_connect_async_ipc();
            report->cancelled = true;
            break;
        }

        u64 elapsed = osGetTime() - start_ms;
        u32 st = 0;
        ACU_GetStatus(&st);
        report->ac_status = st;

        if (progress_cb) {
            progress_cb("正在连接...", (u32)elapsed, st, user_ctx);
        }

        Result wait_res = svcWaitSynchronization(conn_ev, 0);
        if (R_SUCCEEDED(wait_res)) {
            completed = true;
            break;
        }

        if (elapsed >= timeout_ms) {
            acu_cancel_connect_async_ipc();
            break;
        }

        gspWaitForVBlank();
    }

    svcCloseHandle(conn_ev);

    if (report->cancelled) {
        report->result = -10;
        return report->result;
    }

    if (completed) {
        for (int i = 0; i < 30; i++) {
            u32 st = 0, wifi = 0;
            ACU_GetStatus(&st);
            ACU_GetWifiStatus(&wifi);
            if (st == 3 && wifi != 0) {
                if (!s_soc_ready || gethostid() != 0) break;
            }
            svcSleepThread(100000000LL);
        }
    }

    wifi_net_query_status(report);
    if (!report->connected) {
        ACU_GetLastErrorCode(&report->last_error);
        ACU_GetLastDetailErrorCode(&report->detail_error);
        report->result = -11;
    } else {
        report->result = 0;
    }

    return report->result;
}

#endif /* __3DS__ */
