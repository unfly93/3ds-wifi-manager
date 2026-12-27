#ifndef PROFILES_H
#define PROFILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WIFI_MANAGER_DIR    "sdmc:/3ds/wifi-manager"
#define WIFI_PROFILES_PATH  "sdmc:/3ds/wifi-manager/profiles.json"
#define WIFI_BACKUP_PATH    "sdmc:/3ds/wifi-manager/slot3_backup.bin"

#define WIFI_MAX_NAME_LEN   64
#define WIFI_MAX_SSID_LEN   32
#define WIFI_MAX_PASS_LEN   64
#define WIFI_DEFAULT_MTU    1400

/* Matches 3DS Config Savegame AP crypto/security type values (offset +0x25). */
typedef enum {
    WIFI_SEC_OPEN          = 0,
    WIFI_SEC_WEP_64        = 1, /* 40-bit WEP: 5 ASCII or 10 hex */
    WIFI_SEC_WEP_128       = 2, /* 104-bit WEP: 13 ASCII or 26 hex */
    WIFI_SEC_WEP_152       = 3, /* 128-bit WEP: 16 ASCII or 32 hex */
    WIFI_SEC_WPA_PSK_TKIP  = 4,
    WIFI_SEC_WPA2_PSK_TKIP = 5,
    WIFI_SEC_WPA_PSK_AES   = 6,
    WIFI_SEC_WPA2_PSK_AES  = 7
} WifiSecurity;

typedef struct {
    char         name[WIFI_MAX_NAME_LEN + 1];     /* UTF-8 display label */
    uint8_t      ssid[WIFI_MAX_SSID_LEN + 1];     /* Raw UTF-8 SSID bytes (NUL-terminated for convenience) */
    uint8_t      ssid_len;                        /* Exact byte length 1..32 */
    WifiSecurity security;                        /* Encryption enum */
    char         password[WIFI_MAX_PASS_LEN + 1]; /* Plaintext key/passphrase (0..64 bytes) */
    bool         dhcp;                            /* true = auto IP via DHCP */
    bool         auto_dns;                        /* true = auto DNS */
    uint8_t      ip[4];
    uint8_t      subnet[4];
    uint8_t      gateway[4];
    uint8_t      dns1[4];
    uint8_t      dns2[4];
    uint16_t     mtu;
} WifiProfile;

typedef struct {
    WifiProfile *items;
    size_t       count;
    size_t       capacity;
} WifiProfileList;

void profiles_list_init(WifiProfileList *list);
void profiles_list_free(WifiProfileList *list);
bool profiles_list_add(WifiProfileList *list, const WifiProfile *profile);
bool profiles_list_remove(WifiProfileList *list, size_t index);

void profiles_init_default(WifiProfile *p);

/* Directory & JSON file persistence */
bool profiles_ensure_dir(const char *path);
bool profiles_load_file(WifiProfileList *list, const char *path, bool create_sample_if_missing,
                        char *err_buf, size_t err_sz);
bool profiles_save_file(const WifiProfileList *list, const char *path,
                        char *err_buf, size_t err_sz);

/* Validation & helpers */
bool         profiles_validate(const WifiProfile *p, char *err_buf, size_t err_sz);
const char  *wifi_security_to_string(WifiSecurity sec);
const char  *wifi_security_short_name(WifiSecurity sec);
WifiSecurity wifi_security_from_string(const char *str, size_t pass_len);
bool         wifi_security_is_wpa(WifiSecurity sec);
bool         wifi_security_is_wep(WifiSecurity sec);
WifiSecurity wifi_security_next_ui(WifiSecurity sec);

bool profiles_parse_ipv4(const char *str, uint8_t out[4]);
void profiles_format_ipv4(const uint8_t ip[4], char out[16]);
bool profiles_ipv4_is_zero(const uint8_t ip[4]);
bool profiles_has_non_ascii(const uint8_t *buf, size_t len);

#endif /* PROFILES_H */
