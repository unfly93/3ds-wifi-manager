#ifndef WIFI_CFG_H
#define WIFI_CFG_H

#include "profiles.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __3DS__
#include <3ds.h>
#else
/* Host-side type shims so struct layout / CRC / builder tests compile on Linux. */
typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t  Result;
#define R_SUCCEEDED(res) ((res) >= 0)
#define R_FAILED(res)    ((res) < 0)
#endif

/* ============================================================================
 * Nintendo 3DS Config Savegame Wi-Fi Slot Block Constants (3dbrew spec)
 * ============================================================================
 *   Slot 1 (idx 0): Block ID 0x00080000 (size 0xC00)
 *   Slot 2 (idx 1): Block ID 0x00080001 (size 0xC00)
 *   Slot 3 (idx 2): Block ID 0x00080002 (size 0xC00)  <-- Default hot-swap slot
 */
#define WIFI_SLOT_COUNT        3
#define WIFI_DEFAULT_SLOT_IDX  2       /* Slot 3 (0-indexed) */
#define WIFI_SLOT1_BLK_ID      0x00080000U
#define WIFI_SLOT2_BLK_ID      0x00080001U
#define WIFI_SLOT3_BLK_ID      0x00080002U
#define WIFI_SLOT_BLK_SIZE     0x0C00U /* 3072 bytes total */
#define WIFI_SLOT_CRC_OFFSET   0x0004U /* CRC-16 begins right after header+crc */
#define WIFI_SLOT_CRC_LEN      0x0410U /* Covers offsets 0x0004 .. 0x0413 */

/* ============================================================================
 * Inner Network Structure (0x88 bytes)
 * Located at offset 0x0004 (primary/normal) and offset 0x00AC (secondary/WPS)
 * ============================================================================ */
typedef struct __attribute__((packed)) {
    u8  is_set;          /* +0x00 (0x01): 0x00 = unused, 0x01 = configured */
    u8  is_enabled;      /* +0x01 (0x01): 0x00 = disabled, 0x01 = use for connect */
    u8  struct_index;    /* +0x02 (0x01): 0x00 = primary struct, 0x01 = secondary/WPS */
    u8  pad0;            /* +0x03 (0x01): Padding (0x00) */
    u8  ssid[32];        /* +0x04 (0x20): Raw SSID bytes (UTF-8 allowed, 0x00-padded, no NUL required) */
    u8  ssid_len;        /* +0x24 (0x01): Byte length of SSID (1..32, 0 = empty) */
    u8  security_type;   /* +0x25 (0x01): 0=OPEN, 1=WEP64, 2=WEP128, 3=WEP152,
                                         4=WPA-TKIP, 5=WPA2-TKIP, 6=WPA-AES, 7=WPA2-AES */
    u8  pad1[2];         /* +0x26 (0x02): Padding (0x0000) */
    u8  passphrase[64];  /* +0x28 (0x40): Plaintext WPA/WPA2 passphrase or WEP key (0x00-padded) */
    u8  pmk[32];         /* +0x68 (0x20): Precomputed 32-byte WPA/WPA2 PMK (PBKDF2-HMAC-SHA1, 4096 iters) */
} WifiNetworkStruct;

/* ============================================================================
 * Full Wi-Fi Slot Block Structure (0xC00 = 3072 bytes)
 * Block IDs 0x00080000 / 0x00080001 / 0x00080002
 * ============================================================================ */
typedef struct __attribute__((packed)) {
    u16               header_flags;      /* 0x0000 (0x002): Header/flags (usually 0x0000; preserved from template) */
    u16               crc16;             /* 0x0002 (0x002): CRC-16 checksum over 0x0410 bytes [0x0004..0x0413] */

    WifiNetworkStruct primary;           /* 0x0004 (0x088): Primary network structure (normal setup) */
    u8                pad_mid[0x20];     /* 0x008C (0x020): Padding / reserved */
    WifiNetworkStruct secondary;         /* 0x00AC (0x088): Secondary network structure (WPS setup) */
    u8                reserved1[0x20C];  /* 0x0134 (0x20C): Reserved / AOSS / extra area (preserved from template) */

    /* IPv4 & DNS settings */
    u8                auto_ip;           /* 0x0340 (0x001): 1 = DHCP auto-obtain IP, 0 = static IP */
    u8                auto_dns;          /* 0x0341 (0x001): 1 = auto-obtain DNS, 0 = manual DNS */
    u8                pad_ip[2];         /* 0x0342 (0x002): Padding */
    u8                ip_addr[4];        /* 0x0344 (0x004): Static IPv4 address */
    u8                gateway[4];        /* 0x0348 (0x004): Static gateway IPv4 */
    u8                subnet_mask[4];    /* 0x034C (0x004): Static subnet mask IPv4 */
    u8                dns_primary[4];    /* 0x0350 (0x004): Primary DNS IPv4 */
    u8                dns_secondary[4];  /* 0x0354 (0x004): Secondary DNS IPv4 */

    /* Recent session cache (cleared when swapping profile so AC rescans fresh AP/BSSID) */
    u32               recent_status;     /* 0x0358 (0x004): Recent connection status/meta flags */
    u8                recent_local_ip[4];/* 0x035C (0x004): Recent local IPv4 assigned to 3DS */
    u8                recent_ap_mac[6];  /* 0x0360 (0x006): Recent AP BSSID (MAC address) */
    u8                recent_channel;    /* 0x0366 (0x001): Recent Wi-Fi channel (1..14) */
    u8                pad_recent;        /* 0x0367 (0x001): Padding */

    /* Proxy configuration */
    u8                proxy_enable;      /* 0x0368 (0x001): 0 = disabled, 1 = enabled */
    u8                proxy_auth;        /* 0x0369 (0x001): 0 = no auth, 1 = basic auth */
    u16               proxy_port;        /* 0x036A (0x002): Proxy port (1..65535; 1 when disabled) */
    char              proxy_host[0x30];  /* 0x036C (0x030): Proxy hostname (max 47 chars + NUL) */
    u8                pad_proxy[0x34];   /* 0x039C (0x034): Padding */
    char              proxy_user[0x20];  /* 0x03D0 (0x020): Proxy username (max 31 chars + NUL) */
    char              proxy_pass[0x20];  /* 0x03F0 (0x020): Proxy password (max 31 chars + NUL) */

    /* MTU & end of CRC-16 region */
    u8                pad_mtu[2];        /* 0x0410 (0x002): Padding */
    u16               mtu;               /* 0x0412 (0x002): MTU value (576..1500, default 1400) */
    /* --- End of 0x0410-byte CRC-16 coverage (0x0004 + 0x0410 = 0x0414) --- */

    u8                tail_reserved[0x7EC]; /* 0x0414 (0x7EC): Trailing reserved bytes to 0x0C00 */
} WifiSlotBlock;

/* Compile-time verification of critical 3dbrew offsets */
_Static_assert(sizeof(WifiNetworkStruct) == 0x88,   "WifiNetworkStruct must be 0x88 bytes");
_Static_assert(sizeof(WifiSlotBlock)     == 0x0C00, "WifiSlotBlock must be 0xC00 bytes");
_Static_assert(offsetof(WifiSlotBlock, crc16)         == 0x0002, "crc16 offset mismatch");
_Static_assert(offsetof(WifiSlotBlock, primary)       == 0x0004, "primary offset mismatch");
_Static_assert(offsetof(WifiSlotBlock, secondary)     == 0x00AC, "secondary offset mismatch");
_Static_assert(offsetof(WifiSlotBlock, auto_ip)       == 0x0340, "auto_ip offset mismatch");
_Static_assert(offsetof(WifiSlotBlock, ip_addr)       == 0x0344, "ip_addr offset mismatch");
_Static_assert(offsetof(WifiSlotBlock, recent_ap_mac) == 0x0360, "recent_ap_mac offset mismatch");
_Static_assert(offsetof(WifiSlotBlock, proxy_enable)  == 0x0368, "proxy_enable offset mismatch");
_Static_assert(offsetof(WifiSlotBlock, proxy_host)    == 0x036C, "proxy_host offset mismatch");
_Static_assert(offsetof(WifiSlotBlock, proxy_user)    == 0x03D0, "proxy_user offset mismatch");
_Static_assert(offsetof(WifiSlotBlock, proxy_pass)    == 0x03F0, "proxy_pass offset mismatch");
_Static_assert(offsetof(WifiSlotBlock, mtu)           == 0x0412, "mtu offset mismatch");
_Static_assert(offsetof(WifiSlotBlock, tail_reserved) == 0x0414, "tail_reserved offset mismatch");

/* CRC-16 variant selector (auto-detected from existing NAND slot, defaults to ARC) */
typedef enum {
    WIFI_CRC_ARC    = 0, /* Poly 0xA001 reflected, init 0x0000 (3DS/GBATEK standard) */
    WIFI_CRC_MODBUS = 1  /* Poly 0xA001 reflected, init 0xFFFF */
} WifiCrcMode;

typedef struct {
    bool        occupied;      /* true if slot has a configured SSID in NAND */
    bool        backup_exists; /* true if slotN_backup.bin exists on SD */
    WifiProfile profile;       /* decoded snapshot of the NAND slot */
} WifiSlotSummary;

typedef struct {
    bool   connected;
    bool   cancelled;
    u32    ac_status;
    u32    wifi_strength;
    u32    last_error;
    u32    detail_error;
    Result connect_result;
    Result result;
    char   ip_str[16];
    char   active_ssid[WIFI_MAX_SSID_LEN + 1];
    u32    active_ssid_len;
} WifiConnectReport;

/* Pure buffer helpers (portable / testable on host and 3DS) */
u32         wifi_slot_blk_id(int slot_idx);
void        wifi_slot_backup_path(int slot_idx, char *out, size_t out_sz);
u16         wifi_crc16_arc(const u8 *data, size_t len);
u16         wifi_crc16_modbus(const u8 *data, size_t len);
WifiCrcMode wifi_slot_detect_crc_mode(const WifiSlotBlock *slot);
bool        wifi_slot_apply_profile(WifiSlotBlock *slot, const WifiProfile *profile, WifiCrcMode crc_mode);
bool        wifi_slot_apply_dns_only(WifiSlotBlock *slot, const DnsPreset *dns, WifiCrcMode crc_mode);
bool        wifi_slot_apply_proxy_only(WifiSlotBlock *slot, const ProxyPreset *proxy, WifiCrcMode crc_mode);
void        wifi_slot_clear_block(WifiSlotBlock *slot, WifiCrcMode crc_mode);
bool        wifi_slot_extract_profile(const WifiSlotBlock *slot, WifiProfile *out_profile);

#ifdef __3DS__

/* Diagnostic logger callback (level: 0=INFO, 1=OK, 2=WARN, 3=ERR; file_only=true skips UI ring) */
typedef void (*WifiDiagLogFn)(int level, bool file_only, const char *msg);
void wifi_cfg_set_logger(WifiDiagLogFn fn);

/* CFG service (cfg:i with automatic fallback to cfg:s) */
Result      wifi_cfg_init(void);
void        wifi_cfg_exit(void);
const char *wifi_cfg_service_name(void);
bool        wifi_cfg_is_ready(void);

/* Direct CFG block IPC wrappers */
Result wifi_cfgi_get_blk8(u32 size, u32 blk_id, void *out_data);
Result wifi_cfgi_set_blk8(u32 size, u32 blk_id, const void *in_data);
Result wifi_cfgi_update_savegame(void);

/* Multi-slot (0=Slot 1, 1=Slot 2, 2=Slot 3) NAND + ac:i live-cache operations */
Result wifi_slot_read(int slot_idx, WifiSlotBlock *out_slot);
Result wifi_slot_write_raw(int slot_idx, const WifiSlotBlock *slot);
bool   wifi_slot_backup_exists(int slot_idx);
bool   wifi_slot_peek_backup(int slot_idx, bool *out_occupied, char *out_ssid, size_t ssid_sz);
Result wifi_slot_backup(int slot_idx, bool overwrite, bool *out_created);
Result wifi_slot_restore(int slot_idx);
Result wifi_slot_apply_and_commit(int slot_idx, const WifiProfile *profile);
Result wifi_slot_apply_dns_commit(int slot_idx, const DnsPreset *dns);
Result wifi_slots_apply_dns_all(const DnsPreset *dns, int *out_updated);
Result wifi_slot_apply_proxy_commit(int slot_idx, const ProxyPreset *proxy);
Result wifi_slots_apply_proxy_all(const ProxyPreset *proxy, int *out_updated);
Result wifi_slot_clear_commit(int slot_idx);
Result wifi_slot_import_profile(int slot_idx, WifiProfile *out_profile);
void   wifi_slots_load_all(WifiSlotSummary slots[WIFI_SLOT_COUNT]);

/* AC:I / AC:U / SOC status & hot-reconnect */
typedef void (*WifiConnectProgressFn)(const char *stage, u32 elapsed_ms, u32 ac_status, void *user_ctx);

Result wifi_net_init(void);
void   wifi_net_exit(void);
bool   wifi_aci_is_ready(void);
void   wifi_net_query_status(WifiConnectReport *report);
Result wifi_net_disconnect(WifiConnectReport *report);
Result wifi_net_reconnect_slot(int slot_idx,
                               WifiConnectReport *report,
                               WifiConnectProgressFn progress_cb,
                               void *user_ctx);

#endif /* __3DS__ */

#endif /* WIFI_CFG_H */
