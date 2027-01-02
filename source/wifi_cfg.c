#include "wifi_cfg.h"
#include "pbkdf2.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef __3DS__
#include "app_i18n.h"
#include <arpa/inet.h>
#include <malloc.h>
#include <netinet/in.h>
#include <stdarg.h>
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

    /* Derive 32-byte WPA/WPA2 PMK via PBKDF2-HMAC-SHA1, or preserve raw WPS PMK when plaintext is absent */
    if (wifi_security_is_wpa(profile->security)) {
        if (pass_len >= 8) {
            if (!wifi_derive_pmk((const uint8_t *)profile->password, pass_len,
                                 profile->ssid, profile->ssid_len,
                                 slot->primary.pmk)) {
                return false;
            }
        } else if (profile->has_pmk && !profiles_pmk_is_zero(profile->pmk)) {
            memcpy(slot->primary.pmk, profile->pmk, sizeof(slot->primary.pmk));
        } else {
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

bool wifi_slot_apply_proxy_only(WifiSlotBlock *slot, const ProxyPreset *proxy, WifiCrcMode crc_mode) {
    if (!slot || !proxy) return false;
    bool has_primary   = (slot->primary.is_set && slot->primary.ssid_len > 0);
    bool has_secondary = (slot->secondary.is_set && slot->secondary.ssid_len > 0);
    if (!has_primary && !has_secondary) return false;

    memset(slot->proxy_host, 0, sizeof(slot->proxy_host));
    memset(slot->proxy_user, 0, sizeof(slot->proxy_user));
    memset(slot->proxy_pass, 0, sizeof(slot->proxy_pass));
    if (proxy->proxy_enable && proxy->proxy_host[0] != '\0') {
        slot->proxy_enable = 1;
        slot->proxy_port   = proxy->proxy_port ? proxy->proxy_port : WIFI_DEFAULT_PORT;
        snprintf(slot->proxy_host, sizeof(slot->proxy_host), "%s", proxy->proxy_host);
        if (proxy->proxy_auth) {
            slot->proxy_auth = 1;
            snprintf(slot->proxy_user, sizeof(slot->proxy_user), "%s", proxy->proxy_user);
            snprintf(slot->proxy_pass, sizeof(slot->proxy_pass), "%s", proxy->proxy_pass);
        } else {
            slot->proxy_auth = 0;
        }
    } else {
        slot->proxy_enable = 0;
        slot->proxy_auth   = 0;
        slot->proxy_port   = 1;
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

bool wifi_slot_extract_profile(const WifiSlotBlock *slot, WifiProfile *out_profile) {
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

    if (wifi_security_is_wpa(out_profile->security) && !profiles_pmk_is_zero(net->pmk)) {
        memcpy(out_profile->pmk, net->pmk, sizeof(out_profile->pmk));
        out_profile->has_pmk = true;
    } else {
        memset(out_profile->pmk, 0, sizeof(out_profile->pmk));
        out_profile->has_pmk = false;
    }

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

static Handle        s_cfg_handle  = 0;
static CfgSvcType    s_cfg_type    = CFG_SVC_NONE;
static bool          s_ac_ready    = false;
static bool          s_aci_ready   = false;
static bool          s_soc_ready   = false;
static u32          *s_soc_buf     = NULL;
static bool          s_ptm_ready   = false;
static WifiDiagLogFn s_diag_log    = NULL;

void wifi_cfg_set_logger(WifiDiagLogFn fn) {
    s_diag_log = fn;
}

static void diag_log(int level, bool file_only, const char *fmt, ...) {
    if (!s_diag_log) return;
    char buf[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    s_diag_log(level, file_only, buf);
}

#define SOC_BUFFER_ALIGN 0x1000
#define SOC_BUFFER_SIZE  0x10000

/* ============================================================================
 * AC:I Exclusive IPC Wrappers (updates live ac sysmodule RAM cache + NAND)
 * Verified against 3dbrew.org/wiki/AC_Services and libctru ac.c:
 *   acInit() opens "ac:i" first (falling back to "ac:u"), so *acGetSessionHandle()
 *   already holds an ac:i handle whenever app.rsf / HBL grants ac:i access.
 * ============================================================================ */
static Result aci_cmd_void(u16 cmd_id) {
    Handle *h = acGetSessionHandle();
    if (!h || *h == 0) return -1;
    u32 *cmdbuf = getThreadCommandBuffer();
    cmdbuf[0] = IPC_MakeHeader(cmd_id, 0, 0);
    Result ret = svcSendSyncRequest(*h);
    if (R_FAILED(ret)) return ret;
    return (Result)cmdbuf[1];
}

static Result aci_cmd_u32(u16 cmd_id, u32 val) {
    Handle *h = acGetSessionHandle();
    if (!h || *h == 0) return -1;
    u32 *cmdbuf = getThreadCommandBuffer();
    cmdbuf[0] = IPC_MakeHeader(cmd_id, 1, 0);
    cmdbuf[1] = val;
    Result ret = svcSendSyncRequest(*h);
    if (R_FAILED(ret)) return ret;
    return (Result)cmdbuf[1];
}

static Result aci_cmd_set_staticbuf(u16 cmd_id, const void *buf, size_t size) {
    Handle *h = acGetSessionHandle();
    if (!h || *h == 0 || !buf) return -1;
    u32 *cmdbuf = getThreadCommandBuffer();
    cmdbuf[0] = IPC_MakeHeader(cmd_id, 0, 2);
    cmdbuf[1] = IPC_Desc_StaticBuffer(size, 0);
    cmdbuf[2] = (u32)buf;
    Result ret = svcSendSyncRequest(*h);
    if (R_FAILED(ret)) return ret;
    return (Result)cmdbuf[1];
}

static Result aci_update_network_setting(u32 slot)     { return aci_cmd_u32(0x0402, slot); }
static Result aci_remove_network_setting(u32 slot)     { return aci_cmd_u32(0x0403, slot); }
static Result aci_flush_network_setting(void)          { return aci_cmd_void(0x0404); }
static Result aci_initialize_network_setting(u32 slot) { return aci_cmd_u32(0x0406, slot); }

static Result aci_sync_profile_to_slot(int slot_idx, const WifiProfile *profile, const u8 pmk[32]) {
    if (!s_aci_ready || !profile || slot_idx < 0 || slot_idx >= WIFI_SLOT_COUNT) {
        diag_log(2, true, "aci_sync skipped: aci_ready=%d slot=%d", (int)s_aci_ready, slot_idx);
        return -1;
    }

    u32 slot = (u32)slot_idx;
    /* Load existing slot into AC's staging buffer. For an empty slot Load fails, so use
     * ACI:InitializeNetworkSetting whose single parameter is the fixed value 0x1 (3dbrew),
     * NOT the slot number. */
    Result res_load = ACI_LoadNetworkSetting(slot);
    Result res_init = 0;
    if (R_FAILED(res_load)) {
        res_init = aci_initialize_network_setting(1);
        if (R_FAILED(res_init)) {
            diag_log(2, false, TR(STR_DIAG_ACI_LOAD_INIT_FAIL),
                     slot_idx + 1, (unsigned long)res_load, (unsigned long)res_init);
            return res_init;
        }
    }

    u8 ssid_buf[0x20];
    memset(ssid_buf, 0, sizeof(ssid_buf));
    memcpy(ssid_buf, profile->ssid, profile->ssid_len);

    u8 pass_buf[0x40];
    memset(pass_buf, 0, sizeof(pass_buf));
    if (profile->security != WIFI_SEC_OPEN) {
        size_t plen = strlen(profile->password);
        if (plen > sizeof(pass_buf)) plen = sizeof(pass_buf);
        memcpy(pass_buf, profile->password, plen);
    }

    u8 pmk_buf[0x20];
    memset(pmk_buf, 0, sizeof(pmk_buf));
    if (wifi_security_is_wpa(profile->security) && pmk) {
        memcpy(pmk_buf, pmk, sizeof(pmk_buf));
    }

    u8 zero4[4] = {0, 0, 0, 0};

    char proxy_host[0x30];
    char proxy_user[0x20];
    char proxy_pass[0x20];
    memset(proxy_host, 0, sizeof(proxy_host));
    memset(proxy_user, 0, sizeof(proxy_user));
    memset(proxy_pass, 0, sizeof(proxy_pass));
    bool use_proxy = (profile->proxy_enable && profile->proxy_host[0] != '\0');
    if (use_proxy) {
        snprintf(proxy_host, sizeof(proxy_host), "%s", profile->proxy_host);
        if (profile->proxy_auth) {
            snprintf(proxy_user, sizeof(proxy_user), "%s", profile->proxy_user);
            snprintf(proxy_pass, sizeof(proxy_pass), "%s", profile->proxy_pass);
        }
    }

    u16 mtu = (profile->mtu >= 576 && profile->mtu <= 1500) ? profile->mtu : WIFI_DEFAULT_MTU;

    Result res = 0;
    /* ---- Critical fields: any failure aborts so caller falls back to cfg:i raw write ---- */
    if (R_FAILED(res = aci_cmd_set_staticbuf(0x0410, ssid_buf, sizeof(ssid_buf)))) {
        diag_log(2, false, TR(STR_DIAG_ACI_SET_SSID_FAIL), slot_idx + 1, (unsigned long)res);
        return res;
    }
    if (R_FAILED(res = aci_cmd_u32(0x0412, (u32)profile->ssid_len))) {
        diag_log(2, false, TR(STR_DIAG_ACI_SET_LEN_FAIL), slot_idx + 1, (unsigned long)res);
        return res;
    }
    if (R_FAILED(res = aci_cmd_u32(0x0414, (u32)profile->security))) {
        diag_log(2, false, TR(STR_DIAG_ACI_SET_SEC_FAIL), slot_idx + 1, (unsigned long)res);
        return res;
    }
    if (R_FAILED(res = aci_cmd_u32(0x0448, profile->dhcp ? 1U : 0U))) {
        diag_log(2, false, TR(STR_DIAG_ACI_SET_DHCP_FAIL), slot_idx + 1, (unsigned long)res);
        return res;
    }
    if (R_FAILED(res = aci_cmd_u32(0x044A, profile->auto_dns ? 1U : 0U))) {
        diag_log(2, false, TR(STR_DIAG_ACI_SET_AUTODNS_FAIL), slot_idx + 1, (unsigned long)res);
        return res;
    }

    /* ---- Secondary fields: log results to debug.log, readback verification catches mismatches ---- */
    Result r_en   = aci_cmd_u32(0x040C, 1);
    Result r_ed   = aci_cmd_u32(0x040E, 1);
    Result r_pass = aci_cmd_set_staticbuf(0x0416, pass_buf, sizeof(pass_buf));
    Result r_pmk  = aci_cmd_set_staticbuf(0x0418, pmk_buf, sizeof(pmk_buf));
    Result r_ip   = aci_cmd_set_staticbuf(0x044C, profile->dhcp ? zero4 : profile->ip, 4);
    Result r_gw   = aci_cmd_set_staticbuf(0x044E, profile->dhcp ? zero4 : profile->gateway, 4);
    Result r_mask = aci_cmd_set_staticbuf(0x0450, profile->dhcp ? zero4 : profile->subnet, 4);
    Result r_d1   = aci_cmd_set_staticbuf(0x0452, profile->auto_dns ? zero4 : profile->dns1, 4);
    Result r_d2   = aci_cmd_set_staticbuf(0x0454, profile->auto_dns ? zero4 : profile->dns2, 4);
    Result r_scan = aci_cmd_u32(0x0456, 0);

    Result r_pe   = aci_cmd_u32(0x0460, use_proxy ? 1U : 0U);
    Result r_pa   = aci_cmd_u32(0x0462, (use_proxy && profile->proxy_auth) ? 1U : 0U);
    Result r_pp   = aci_cmd_u32(0x0464, use_proxy ? (u32)(profile->proxy_port ? profile->proxy_port : WIFI_DEFAULT_PORT) : 1U);
    Result r_ph   = use_proxy ? aci_cmd_set_staticbuf(0x0466, proxy_host, sizeof(proxy_host)) : 0;
    Result r_pu   = (use_proxy && profile->proxy_auth) ? aci_cmd_set_staticbuf(0x0468, proxy_user, sizeof(proxy_user)) : 0;
    Result r_pw   = (use_proxy && profile->proxy_auth) ? aci_cmd_set_staticbuf(0x046A, proxy_pass, sizeof(proxy_pass)) : 0;
    Result r_mtu  = aci_cmd_u32(0x046E, (u32)mtu);

    diag_log(0, true,
             "aci_sync slot=%d load=%08lX init=%08lX en=%08lX ed=%08lX pass=%08lX pmk=%08lX "
             "ip=%08lX gw=%08lX mask=%08lX d1=%08lX d2=%08lX scan=%08lX",
             slot_idx + 1, (unsigned long)res_load, (unsigned long)res_init,
             (unsigned long)r_en, (unsigned long)r_ed, (unsigned long)r_pass, (unsigned long)r_pmk,
             (unsigned long)r_ip, (unsigned long)r_gw, (unsigned long)r_mask,
             (unsigned long)r_d1, (unsigned long)r_d2, (unsigned long)r_scan);
    diag_log(0, true,
             "aci_sync slot=%d proxy: en=%08lX auth=%08lX port=%08lX host=%08lX u=%08lX p=%08lX mtu=%08lX",
             slot_idx + 1, (unsigned long)r_pe, (unsigned long)r_pa, (unsigned long)r_pp,
             (unsigned long)r_ph, (unsigned long)r_pu, (unsigned long)r_pw, (unsigned long)r_mtu);

    /* Commit to AC's live RAM cache and flush to NAND */
    if (R_FAILED(res = aci_update_network_setting(slot))) {
        diag_log(2, false, TR(STR_DIAG_ACI_UPDATE_FAIL), slot_idx + 1, (unsigned long)res);
        return res;
    }
    if (R_FAILED(res = aci_flush_network_setting())) {
        diag_log(2, false, TR(STR_DIAG_ACI_FLUSH_FAIL), slot_idx + 1, (unsigned long)res);
        return res;
    }

    /* Verify raw UTF-8 SSID bytes survived AC:I without alteration */
    u8 verify_ssid[0x20];
    memset(verify_ssid, 0, sizeof(verify_ssid));
    if (R_FAILED(res = ACI_LoadNetworkSetting(slot))) {
        diag_log(2, false, TR(STR_DIAG_ACI_VERIFY_LOAD_FAIL), slot_idx + 1, (unsigned long)res);
        return -20;
    }
    if (R_FAILED(res = ACI_GetNetworkWirelessEssidSecuritySsid(verify_ssid))) {
        diag_log(2, false, TR(STR_DIAG_ACI_VERIFY_SSID_FAIL), slot_idx + 1, (unsigned long)res);
        return -21;
    }
    if (memcmp(verify_ssid, ssid_buf, sizeof(ssid_buf)) != 0) {
        diag_log(2, false, TR(STR_DIAG_ACI_VERIFY_MISMATCH), slot_idx + 1, (const char *)verify_ssid);
        return -22;
    }

    diag_log(0, true, "aci_sync slot=%d OK (ssid=%.32s)", slot_idx + 1, (const char *)profile->ssid);
    return 0;
}

static Result aci_sync_dns_to_slot(int slot_idx, const DnsPreset *dns) {
    if (!s_aci_ready || !dns || slot_idx < 0 || slot_idx >= WIFI_SLOT_COUNT) return -1;

    u32 slot = (u32)slot_idx;
    Result res = ACI_LoadNetworkSetting(slot);
    if (R_FAILED(res)) return res;

    u8 zero4[4] = {0, 0, 0, 0};
    if (R_FAILED(res = aci_cmd_u32(0x044A, dns->auto_dns ? 1U : 0U))) return res;
    if (R_FAILED(res = aci_cmd_set_staticbuf(0x0452, dns->auto_dns ? zero4 : dns->dns1, 4))) return res;
    if (R_FAILED(res = aci_cmd_set_staticbuf(0x0454, dns->auto_dns ? zero4 : dns->dns2, 4))) return res;
    if (R_FAILED(res = aci_update_network_setting(slot))) return res;
    return aci_flush_network_setting();
}

static Result aci_sync_proxy_to_slot(int slot_idx, const ProxyPreset *proxy) {
    if (!s_aci_ready || !proxy || slot_idx < 0 || slot_idx >= WIFI_SLOT_COUNT) return -1;

    u32 slot = (u32)slot_idx;
    Result res = ACI_LoadNetworkSetting(slot);
    if (R_FAILED(res)) return res;

    bool use_proxy = (proxy->proxy_enable && proxy->proxy_host[0] != '\0');
    char host[0x30], user[0x20], pass[0x20];
    memset(host, 0, sizeof(host));
    memset(user, 0, sizeof(user));
    memset(pass, 0, sizeof(pass));
    if (use_proxy) {
        snprintf(host, sizeof(host), "%s", proxy->proxy_host);
        if (proxy->proxy_auth) {
            snprintf(user, sizeof(user), "%s", proxy->proxy_user);
            snprintf(pass, sizeof(pass), "%s", proxy->proxy_pass);
        }
    }

    if (R_FAILED(res = aci_cmd_u32(0x0460, use_proxy ? 1U : 0U))) return res;
    if (R_FAILED(res = aci_cmd_u32(0x0462, (use_proxy && proxy->proxy_auth) ? 1U : 0U))) return res;
    if (R_FAILED(res = aci_cmd_u32(0x0464, use_proxy ? (u32)(proxy->proxy_port ? proxy->proxy_port : WIFI_DEFAULT_PORT) : 1U))) return res;
    (void)aci_cmd_set_staticbuf(0x0466, host, sizeof(host));
    (void)aci_cmd_set_staticbuf(0x0468, user, sizeof(user));
    (void)aci_cmd_set_staticbuf(0x046A, pass, sizeof(pass));
    if (R_FAILED(res = aci_update_network_setting(slot))) return res;
    return aci_flush_network_setting();
}

static Result aci_clear_slot(int slot_idx) {
    if (!s_aci_ready || slot_idx < 0 || slot_idx >= WIFI_SLOT_COUNT) return -1;
    Result res = aci_remove_network_setting((u32)slot_idx);
    if (R_FAILED(res)) return res;
    return aci_flush_network_setting();
}

/* ============================================================================
 * CFG Service Init / Exit / Direct Block Access
 * ============================================================================ */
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

bool wifi_slot_peek_backup(int slot_idx, bool *out_occupied, char *out_ssid, size_t ssid_sz) {
    if (out_occupied) *out_occupied = false;
    if (out_ssid && ssid_sz > 0) out_ssid[0] = '\0';

    char path[128];
    wifi_slot_backup_path(slot_idx, path, sizeof(path));
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;

    WifiSlotBlock slot;
    size_t nread = fread(&slot, 1, sizeof(slot), fp);
    fclose(fp);
    if (nread != sizeof(slot)) return false;

    WifiProfile p;
    if (wifi_slot_extract_profile(&slot, &p)) {
        if (out_occupied) *out_occupied = true;
        if (out_ssid && ssid_sz > 0) snprintf(out_ssid, ssid_sz, "%s", (const char *)p.ssid);
    }
    return true;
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
        /* Fallback direct write for SDMC rename quirks */
        FILE *dfp = fopen(path, "wb");
        if (!dfp) {
            remove(tmp_path);
            return -4;
        }
        size_t dw = fwrite(&slot, 1, sizeof(slot), dfp);
        int dfl = (fflush(dfp) == 0);
        fclose(dfp);
        remove(tmp_path);
        if (dw != sizeof(slot) || !dfl) return -4;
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

    /* 1. Sync into ac:i RAM cache so Luma/AC reflect restored slot immediately */
    if (s_aci_ready) {
        WifiProfile restored;
        if (wifi_slot_extract_profile(&slot, &restored)) {
            /* Use the same struct extract_profile() used (primary, or secondary/WPS fallback) */
            const WifiNetworkStruct *net = (slot.primary.is_set && slot.primary.ssid_len > 0)
                                               ? &slot.primary : &slot.secondary;
            (void)aci_sync_profile_to_slot(slot_idx, &restored, net->pmk);
        } else {
            (void)aci_clear_slot(slot_idx);
        }
    }

    /* 2. Write exact raw 0xC00 backup block via cfg:i to preserve every reserved byte */
    return wifi_slot_write_raw(slot_idx, &slot);
}

/* Compare what cfg:i reads back from NAND (after ac:i commit) against the block we built. */
static bool slot_readback_matches(const WifiSlotBlock *v, const WifiSlotBlock *want,
                                  const WifiProfile *profile, const char **out_reason) {
    if (!v->primary.is_set) { *out_reason = "is_set=0"; return false; }
    if (v->primary.ssid_len != profile->ssid_len) { *out_reason = "ssid_len"; return false; }
    if (memcmp(v->primary.ssid, profile->ssid, profile->ssid_len) != 0) { *out_reason = "ssid"; return false; }
    if (v->primary.security_type != want->primary.security_type) { *out_reason = "security"; return false; }
    if (memcmp(v->primary.passphrase, want->primary.passphrase, sizeof(v->primary.passphrase)) != 0) {
        *out_reason = "passphrase"; return false;
    }
    if (wifi_security_is_wpa(profile->security) &&
        memcmp(v->primary.pmk, want->primary.pmk, sizeof(v->primary.pmk)) != 0) {
        *out_reason = "pmk"; return false;
    }
    if (v->auto_ip != want->auto_ip || v->auto_dns != want->auto_dns) { *out_reason = "dhcp/autodns"; return false; }
    if (!profile->auto_dns &&
        (memcmp(v->dns_primary, want->dns_primary, 4) != 0 ||
         memcmp(v->dns_secondary, want->dns_secondary, 4) != 0)) {
        *out_reason = "dns"; return false;
    }
    if (!profile->dhcp &&
        (memcmp(v->ip_addr, want->ip_addr, 4) != 0 ||
         memcmp(v->gateway, want->gateway, 4) != 0 ||
         memcmp(v->subnet_mask, want->subnet_mask, 4) != 0)) {
        *out_reason = "static_ip"; return false;
    }
    if (v->proxy_enable != want->proxy_enable) { *out_reason = "proxy"; return false; }
    *out_reason = "ok";
    return true;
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

    /* Primary path: commit via ac:i so AC's RAM cache (and Luma Rosalina!) updates
     * immediately without reboot, while also persisting into Config Savegame. */
    if (s_aci_ready) {
        Result aci_res = aci_sync_profile_to_slot(slot_idx, profile, slot.primary.pmk);
        if (R_SUCCEEDED(aci_res)) {
            /* Double-check NAND raw block preserved exact UTF-8 bytes & credentials */
            WifiSlotBlock verify;
            Result vread = wifi_slot_read(slot_idx, &verify);
            const char *reason = "read_err";
            if (R_SUCCEEDED(vread) && slot_readback_matches(&verify, &slot, profile, &reason)) {
                diag_log(1, false, TR(STR_DIAG_ACI_SYNCED_OK), slot_idx + 1);
                return 0;
            }
            diag_log(2, false, TR(STR_DIAG_ACI_READBACK_FALLBACK), reason);
            diag_log(2, true, "readback mismatch slot=%d vread=%08lX reason=%s is_set=%u len=%u sec=%u",
                     slot_idx + 1, (unsigned long)vread, reason,
                     (unsigned)verify.primary.is_set, (unsigned)verify.primary.ssid_len,
                     (unsigned)verify.primary.security_type);
        } else {
            diag_log(2, false, TR(STR_DIAG_ACI_SYNC_FALLBACK), (unsigned long)aci_res);
        }
    } else {
        diag_log(2, false, "%s", TR(STR_DIAG_NO_ACI_CFG_ONLY));
    }

    /* Fallback / UTF-8 guarantee: write our exact 0xC00 raw block via cfg:i */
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

    if (s_aci_ready && R_SUCCEEDED(aci_sync_dns_to_slot(slot_idx, dns))) {
        return 0;
    }
    return wifi_slot_write_raw(slot_idx, &slot);
}

Result wifi_slots_apply_dns_all(const DnsPreset *dns, int *out_updated) {
    if (out_updated) *out_updated = 0;
    if (!dns) return -1;

    int updated = 0;
    bool need_cfg_flush = false;

    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        WifiSlotBlock slot;
        if (R_FAILED(wifi_slot_read(i, &slot))) continue;
        WifiCrcMode crc_mode = wifi_slot_detect_crc_mode(&slot);
        if (!wifi_slot_apply_dns_only(&slot, dns, crc_mode)) continue;

        if (!wifi_slot_backup_exists(i)) {
            wifi_slot_backup(i, false, NULL);
        }

        if (s_aci_ready && R_SUCCEEDED(aci_sync_dns_to_slot(i, dns))) {
            updated++;
            continue;
        }

        Result wres = wifi_cfgi_set_blk8(WIFI_SLOT_BLK_SIZE, wifi_slot_blk_id(i), &slot);
        if (R_FAILED(wres)) return wres;
        need_cfg_flush = true;
        updated++;
    }

    if (out_updated) *out_updated = updated;
    if (updated == 0) return -6;
    return need_cfg_flush ? wifi_cfgi_update_savegame() : 0;
}

Result wifi_slot_apply_proxy_commit(int slot_idx, const ProxyPreset *proxy) {
    if (!proxy) return -1;

    if (!wifi_slot_backup_exists(slot_idx)) {
        Result bres = wifi_slot_backup(slot_idx, false, NULL);
        if (R_FAILED(bres)) return bres;
    }

    WifiSlotBlock slot;
    Result res = wifi_slot_read(slot_idx, &slot);
    if (R_FAILED(res)) return res;

    WifiCrcMode crc_mode = wifi_slot_detect_crc_mode(&slot);
    if (!wifi_slot_apply_proxy_only(&slot, proxy, crc_mode)) {
        return -6;
    }

    if (s_aci_ready && R_SUCCEEDED(aci_sync_proxy_to_slot(slot_idx, proxy))) {
        return 0;
    }
    return wifi_slot_write_raw(slot_idx, &slot);
}

Result wifi_slots_apply_proxy_all(const ProxyPreset *proxy, int *out_updated) {
    if (out_updated) *out_updated = 0;
    if (!proxy) return -1;

    int updated = 0;
    bool need_cfg_flush = false;

    for (int i = 0; i < WIFI_SLOT_COUNT; i++) {
        WifiSlotBlock slot;
        if (R_FAILED(wifi_slot_read(i, &slot))) continue;
        WifiCrcMode crc_mode = wifi_slot_detect_crc_mode(&slot);
        if (!wifi_slot_apply_proxy_only(&slot, proxy, crc_mode)) continue;

        if (!wifi_slot_backup_exists(i)) {
            wifi_slot_backup(i, false, NULL);
        }

        if (s_aci_ready && R_SUCCEEDED(aci_sync_proxy_to_slot(i, proxy))) {
            updated++;
            continue;
        }

        Result wres = wifi_cfgi_set_blk8(WIFI_SLOT_BLK_SIZE, wifi_slot_blk_id(i), &slot);
        if (R_FAILED(wres)) return wres;
        need_cfg_flush = true;
        updated++;
    }

    if (out_updated) *out_updated = updated;
    if (updated == 0) return -6;
    return need_cfg_flush ? wifi_cfgi_update_savegame() : 0;
}

Result wifi_slot_clear_commit(int slot_idx) {
    if (!wifi_slot_backup_exists(slot_idx)) {
        Result bres = wifi_slot_backup(slot_idx, false, NULL);
        if (R_FAILED(bres)) return bres;
    }

    if (s_aci_ready && R_SUCCEEDED(aci_clear_slot(slot_idx))) {
        WifiSlotBlock verify;
        if (R_SUCCEEDED(wifi_slot_read(slot_idx, &verify)) &&
            !verify.primary.is_set && !verify.secondary.is_set) {
            return 0;
        }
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

    if (!wifi_slot_extract_profile(&slot, out_profile)) {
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
            slots[i].occupied = wifi_slot_extract_profile(&blk, &slots[i].profile);
        }
    }
}

/* ============================================================================
 * AC:I / AC:U & SOC Networking Helpers (No-Reboot Immediate Reconnect)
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

static Result acu_get_connect_result_ipc(void) {
    Handle *ac_handle = acGetSessionHandle();
    if (!ac_handle || *ac_handle == 0) return -1;

    u32 *cmdbuf = getThreadCommandBuffer();
    cmdbuf[0] = IPC_MakeHeader(0x0005, 0, 2); /* ACU:GetConnectResult */
    cmdbuf[1] = IPC_Desc_CurProcessId();
    cmdbuf[2] = 0;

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
        /* Explicitly test whether "ac:i" can be opened BEFORE acInit() grabs it. */
        Handle probe_h = 0;
        Result probe_srv = srvGetServiceHandle(&probe_h, "ac:i");
        if (R_SUCCEEDED(probe_srv)) {
            svcCloseHandle(probe_h);
        }

        Result res = acInit();
        if (R_FAILED(res)) {
            diag_log(3, false, TR(STR_DIAG_AC_INIT_FAIL),
                     (unsigned long)res, (unsigned long)probe_srv);
            return res;
        }
        s_ac_ready  = true;
        s_aci_ready = R_SUCCEEDED(probe_srv);

        diag_log(s_aci_ready ? 0 : 2, true,
                 "acInit OK; srvGetServiceHandle(ac:i)=%08lX -> aci_ready=%d",
                 (unsigned long)probe_srv, (int)s_aci_ready);
        if (!s_aci_ready) {
            diag_log(2, false, TR(STR_DIAG_ACI_OPEN_FAIL), (unsigned long)probe_srv);
        } else {
            /* Snapshot what AC's own RAM cache currently sees for slots 1..3 */
            for (u32 i = 0; i < WIFI_SLOT_COUNT; i++) {
                char sbuf[33];
                memset(sbuf, 0, sizeof(sbuf));
                Result rl = ACI_LoadNetworkSetting(i);
                Result rg = R_SUCCEEDED(rl) ? ACI_GetNetworkWirelessEssidSecuritySsid(sbuf) : -1;
                diag_log(0, true, "ac:i startup slot%lu: Load=%08lX GetSSID=%08lX ssid='%s'",
                         (unsigned long)(i + 1), (unsigned long)rl, (unsigned long)rg, sbuf);
            }
        }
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
        s_ac_ready  = false;
        s_aci_ready = false;
    }
    if (s_ptm_ready) {
        ptmuExit();
        s_ptm_ready = false;
    }
}

bool wifi_aci_is_ready(void) {
    return s_aci_ready;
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

/* Matches Luma3DS Rosalina sysconfig.c: Slot 1 = BIT(0)=1, Slot 2 = BIT(1)=2, Slot 3 = BIT(2)=4. */
static u8 ap_type_for_slot(int slot_idx) {
    if (slot_idx < 0 || slot_idx >= WIFI_SLOT_COUNT) slot_idx = WIFI_DEFAULT_SLOT_IDX;
    return (u8)(1U << slot_idx);
}

Result wifi_net_disconnect(WifiConnectReport *report) {
    if (!s_ac_ready) return -1;

    u32 cur_status = 0;
    ACU_GetStatus(&cur_status);
    if (cur_status == 2) {
        (void)acu_cancel_connect_async_ipc();
    }

    Handle close_ev = 0;
    Result r = svcCreateEvent(&close_ev, RESET_ONESHOT);
    if (R_FAILED(r)) return r;

    r = acu_close_async_ipc(close_ev);
    diag_log(0, true, "wifi_net_disconnect CloseAsync=%08lX", (unsigned long)r);
    if (R_SUCCEEDED(r)) {
        svcWaitSynchronization(close_ev, 2000000000LL);
        svcSleepThread(200000000LL);
    }
    svcCloseHandle(close_ev);

    if (report) {
        wifi_net_query_status(report);
    }
    return r;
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
    Result r_st0 = ACU_GetStatus(&cur_status);
    diag_log(0, true, "reconnect slot=%d start: GetStatus=%08lX cur_status=%lu",
             slot_idx + 1, (unsigned long)r_st0, (unsigned long)cur_status);

    if (cur_status == 2 || cur_status == 3) {
        if (progress_cb) progress_cb("disconnecting", 0, cur_status, user_ctx);

        Handle close_ev = 0;
        Result r_close = -1;
        if (R_SUCCEEDED(svcCreateEvent(&close_ev, RESET_ONESHOT))) {
            if (cur_status == 2) {
                Result r_can = acu_cancel_connect_async_ipc();
                diag_log(0, true, "CancelConnectAsync=%08lX", (unsigned long)r_can);
            }
            r_close = acu_close_async_ipc(close_ev);
            diag_log(0, true, "CloseAsync=%08lX", (unsigned long)r_close);
            if (R_SUCCEEDED(r_close)) {
                svcWaitSynchronization(close_ev, 2000000000LL);
                svcSleepThread(250000000LL);
            }
            svcCloseHandle(close_ev);
        }
    }

    acuConfig cfg;
    memset(&cfg, 0, sizeof(cfg));

    u8 allow_mask = ap_type_for_slot(slot_idx);
    Result res = ACU_CreateDefaultConfig(&cfg);
    if (R_FAILED(res)) {
        diag_log(3, false, TR(STR_DIAG_CREATE_CFG_FAIL), (unsigned long)res);
        report->result = res;
        return res;
    }
    Result r_area = ACU_SetNetworkArea(&cfg, 2);
    Result r_ap   = ACU_SetAllowApType(&cfg, allow_mask);
    Result r_eula = ACU_SetRequestEulaVersion(&cfg);
    diag_log(0, true, "cfg setup: area=%08lX allow(0x%02X)=%08lX eula=%08lX",
             (unsigned long)r_area, (unsigned)allow_mask, (unsigned long)r_ap, (unsigned long)r_eula);

    Handle conn_ev = 0;
    res = svcCreateEvent(&conn_ev, RESET_ONESHOT);
    if (R_FAILED(res)) {
        report->result = res;
        return res;
    }

    u64 start_ms = osGetTime();
    res = ACU_ConnectAsync(&cfg, conn_ev);
    diag_log(0, true, "ACU_ConnectAsync(slot=%d, mask=0x%02X)=%08lX",
             slot_idx + 1, (unsigned)allow_mask, (unsigned long)res);
    if (R_FAILED(res)) {
        svcCloseHandle(conn_ev);
        ACU_GetLastErrorCode(&report->last_error);
        ACU_GetLastDetailErrorCode(&report->detail_error);
        report->result = res;
        diag_log(3, false, TR(STR_DIAG_CONNECT_ASYNC_FAIL),
                 (unsigned long)res, (unsigned long)report->last_error, (unsigned long)report->detail_error);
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
            progress_cb("connecting", (u32)elapsed, st, user_ctx);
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
        report->connect_result = acu_get_connect_result_ipc();
        diag_log(0, true, "conn_ev signaled! GetConnectResult=%08lX", (unsigned long)report->connect_result);
        for (int i = 0; i < 30; i++) {
            u32 st = 0, wifi = 0;
            ACU_GetStatus(&st);
            ACU_GetWifiStatus(&wifi);
            if (st == 3 && wifi != 0) {
                if (!s_soc_ready || gethostid() != 0) break;
            }
            svcSleepThread(100000000LL);
        }
    } else {
        diag_log(2, true, "conn_ev timed out after 25s");
    }

    Result conn_res = report->connect_result;
    wifi_net_query_status(report);
    report->connect_result = conn_res;
    ACU_GetLastErrorCode(&report->last_error);
    ACU_GetLastDetailErrorCode(&report->detail_error);

    diag_log(0, true, "reconnect done: connected=%d ac_st=%lu wifi=%lu ssid='%s' ip=%s conn_res=%08lX err=%lu detail=%lu",
             (int)report->connected, (unsigned long)report->ac_status, (unsigned long)report->wifi_strength,
             report->active_ssid, report->ip_str, (unsigned long)report->connect_result,
             (unsigned long)report->last_error, (unsigned long)report->detail_error);

    if (!report->connected) {
        report->result = R_FAILED(report->connect_result) ? report->connect_result : -11;
    } else {
        report->result = 0;
    }

    return report->result;
}

#endif /* __3DS__ */
