#ifndef PROFILES_H
#define PROFILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WIFI_MANAGER_DIR     "sdmc:/3ds/wifi-manager"
#define WIFI_PROFILES_PATH   "sdmc:/3ds/wifi-manager/profiles.json"
#define WIFI_DNS_PATH        "sdmc:/3ds/wifi-manager/dns_presets.json"
#define WIFI_PROXY_PATH      "sdmc:/3ds/wifi-manager/proxy_presets.json"

#define WIFI_MAX_SSID_LEN    32
#define WIFI_MAX_PASS_LEN    64
#define WIFI_MAX_PROXY_HOST  47
#define WIFI_MAX_PROXY_USER  31
#define WIFI_MAX_PROXY_PASS  31
#define WIFI_DEFAULT_MTU     1400
#define WIFI_DEFAULT_PORT    8080

#define DNS_MAX_NAME_LEN     48
#define PROXY_MAX_NAME_LEN   48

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
    uint8_t      ssid[WIFI_MAX_SSID_LEN + 1];     /* Raw UTF-8 SSID bytes (NUL-terminated; also display name) */
    uint8_t      ssid_len;                        /* Exact byte length 1..32 */
    WifiSecurity security;                        /* Encryption enum */
    char         password[WIFI_MAX_PASS_LEN + 1]; /* Plaintext key/passphrase (0..64 bytes) */
    bool         has_pmk;                         /* true if raw 32-byte WPA/WPA2 PMK is preserved (e.g. WPS) */
    uint8_t      pmk[32];                         /* Raw 32-byte precomputed WPA/WPA2 PMK */

    /* IPv4 & DNS */
    bool         dhcp;                            /* true = auto IP via DHCP */
    bool         auto_dns;                        /* true = auto DNS */
    uint8_t      ip[4];
    uint8_t      subnet[4];
    uint8_t      gateway[4];
    uint8_t      dns1[4];
    uint8_t      dns2[4];

    /* Proxy settings (maps to 3DS Config Savegame 0x0368..0x040F) */
    bool         proxy_enable;
    bool         proxy_auth;
    uint16_t     proxy_port;
    char         proxy_host[WIFI_MAX_PROXY_HOST + 1];
    char         proxy_user[WIFI_MAX_PROXY_USER + 1];
    char         proxy_pass[WIFI_MAX_PROXY_PASS + 1];

    /* MTU (576..1500, default 1400) */
    uint16_t     mtu;
} WifiProfile;

typedef struct {
    WifiProfile *items;
    size_t       count;
    size_t       capacity;
} WifiProfileList;

typedef struct {
    char    name[DNS_MAX_NAME_LEN + 1];
    bool    auto_dns;
    uint8_t dns1[4];
    uint8_t dns2[4];
} DnsPreset;

typedef struct {
    DnsPreset *items;
    size_t     count;
    size_t     capacity;
} DnsPresetList;

typedef struct {
    char     name[PROXY_MAX_NAME_LEN + 1];
    bool     proxy_enable;
    bool     proxy_auth;
    uint16_t proxy_port;
    char     proxy_host[WIFI_MAX_PROXY_HOST + 1];
    char     proxy_user[WIFI_MAX_PROXY_USER + 1];
    char     proxy_pass[WIFI_MAX_PROXY_PASS + 1];
} ProxyPreset;

typedef struct {
    ProxyPreset *items;
    size_t       count;
    size_t       capacity;
} ProxyPresetList;

/* Wi-Fi profile list operations (SD overflow/backup list, rows 4+) */
void profiles_list_init(WifiProfileList *list);
void profiles_list_free(WifiProfileList *list);
bool profiles_list_add(WifiProfileList *list, const WifiProfile *profile);
bool profiles_list_insert(WifiProfileList *list, size_t index, const WifiProfile *profile);
bool profiles_list_remove(WifiProfileList *list, size_t index);
bool profiles_list_swap(WifiProfileList *list, size_t a, size_t b);
int  profiles_list_find_by_ssid(const WifiProfileList *list, const uint8_t *ssid, uint8_t ssid_len);
void profiles_init_default(WifiProfile *p);

/* DNS preset list operations */
void dns_list_init(DnsPresetList *list);
void dns_list_free(DnsPresetList *list);
bool dns_list_add(DnsPresetList *list, const DnsPreset *preset);
bool dns_list_remove(DnsPresetList *list, size_t index);
bool dns_presets_load_file(DnsPresetList *list, const char *path, bool create_defaults_if_missing,
                           char *err_buf, size_t err_sz);
bool dns_presets_save_file(const DnsPresetList *list, const char *path,
                           char *err_buf, size_t err_sz);

/* Proxy preset list operations */
void proxy_list_init(ProxyPresetList *list);
void proxy_list_free(ProxyPresetList *list);
bool proxy_list_add(ProxyPresetList *list, const ProxyPreset *preset);
bool proxy_list_remove(ProxyPresetList *list, size_t index);
bool proxy_presets_load_file(ProxyPresetList *list, const char *path, bool create_defaults_if_missing,
                             char *err_buf, size_t err_sz);
bool proxy_presets_save_file(const ProxyPresetList *list, const char *path,
                             char *err_buf, size_t err_sz);

/* Directory & JSON file persistence */
bool profiles_ensure_dir(const char *path);
bool profiles_file_exists(const char *path);
bool profiles_load_file(WifiProfileList *list, const char *path,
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
WifiSecurity wifi_security_prev_ui(WifiSecurity sec);

bool profiles_parse_ipv4(const char *str, uint8_t out[4]);
void profiles_format_ipv4(const uint8_t ip[4], char out[16]);
bool profiles_ipv4_is_zero(const uint8_t ip[4]);
bool profiles_has_non_ascii(const uint8_t *buf, size_t len);
bool profiles_ssid_looks_5ghz(const uint8_t *ssid, size_t len);
bool profiles_parse_pmk_hex(const char *hex, uint8_t out[32]);
void profiles_format_pmk_hex(const uint8_t pmk[32], char out[65]);
bool profiles_pmk_is_zero(const uint8_t pmk[32]);

#endif /* PROFILES_H */
