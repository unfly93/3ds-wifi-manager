#include "profiles.h"
#include "app_i18n.h"
#include "cJSON.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void set_err(char *buf, size_t sz, const char *msg) {
    if (buf && sz > 0) {
        snprintf(buf, sz, "%s", msg ? msg : "");
    }
}

void profiles_list_init(WifiProfileList *list) {
    if (!list) return;
    list->items    = NULL;
    list->count    = 0;
    list->capacity = 0;
}

void profiles_list_free(WifiProfileList *list) {
    if (!list) return;
    free(list->items);
    list->items    = NULL;
    list->count    = 0;
    list->capacity = 0;
}

static bool profiles_list_grow(WifiProfileList *list) {
    if (list->count < list->capacity) return true;
    size_t new_cap = list->capacity ? list->capacity * 2 : 16;
    WifiProfile *ni = (WifiProfile *)realloc(list->items, new_cap * sizeof(WifiProfile));
    if (!ni) return false;
    list->items    = ni;
    list->capacity = new_cap;
    return true;
}

bool profiles_list_add(WifiProfileList *list, const WifiProfile *profile) {
    if (!list || !profile) return false;
    if (!profiles_list_grow(list)) return false;
    list->items[list->count++] = *profile;
    return true;
}

bool profiles_list_insert(WifiProfileList *list, size_t index, const WifiProfile *profile) {
    if (!list || !profile) return false;
    if (index > list->count) index = list->count;
    if (!profiles_list_grow(list)) return false;
    if (index < list->count) {
        memmove(&list->items[index + 1], &list->items[index],
                (list->count - index) * sizeof(WifiProfile));
    }
    list->items[index] = *profile;
    list->count++;
    return true;
}

bool profiles_list_remove(WifiProfileList *list, size_t index) {
    if (!list || index >= list->count) return false;
    if (index + 1 < list->count) {
        memmove(&list->items[index], &list->items[index + 1],
                (list->count - index - 1) * sizeof(WifiProfile));
    }
    list->count--;
    return true;
}

bool profiles_list_swap(WifiProfileList *list, size_t a, size_t b) {
    if (!list || a >= list->count || b >= list->count) return false;
    if (a == b) return true;
    WifiProfile tmp = list->items[a];
    list->items[a]  = list->items[b];
    list->items[b]  = tmp;
    return true;
}

int profiles_list_find_by_ssid(const WifiProfileList *list, const uint8_t *ssid, uint8_t ssid_len) {
    if (!list || !ssid || ssid_len == 0) return -1;
    for (size_t i = 0; i < list->count; i++) {
        if (list->items[i].ssid_len == ssid_len &&
            memcmp(list->items[i].ssid, ssid, ssid_len) == 0) {
            return (int)i;
        }
    }
    return -1;
}

void profiles_init_default(WifiProfile *p) {
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->security     = WIFI_SEC_WPA2_PSK_AES;
    p->dhcp         = true;
    p->auto_dns     = true;
    p->proxy_enable = false;
    p->proxy_auth   = false;
    p->proxy_port   = WIFI_DEFAULT_PORT;
    p->mtu          = WIFI_DEFAULT_MTU;
}

void dns_list_init(DnsPresetList *list) {
    if (!list) return;
    list->items    = NULL;
    list->count    = 0;
    list->capacity = 0;
}

void dns_list_free(DnsPresetList *list) {
    if (!list) return;
    free(list->items);
    list->items    = NULL;
    list->count    = 0;
    list->capacity = 0;
}

bool dns_list_add(DnsPresetList *list, const DnsPreset *preset) {
    if (!list || !preset) return false;
    if (list->count == list->capacity) {
        size_t new_cap = list->capacity ? list->capacity * 2 : 12;
        DnsPreset *ni = (DnsPreset *)realloc(list->items, new_cap * sizeof(DnsPreset));
        if (!ni) return false;
        list->items    = ni;
        list->capacity = new_cap;
    }
    list->items[list->count++] = *preset;
    return true;
}

bool dns_list_remove(DnsPresetList *list, size_t index) {
    if (!list || index >= list->count) return false;
    if (index + 1 < list->count) {
        memmove(&list->items[index], &list->items[index + 1],
                (list->count - index - 1) * sizeof(DnsPreset));
    }
    list->count--;
    return true;
}

const char *wifi_security_to_string(WifiSecurity sec) {
    switch (sec) {
        case WIFI_SEC_OPEN:          return "OPEN";
        case WIFI_SEC_WEP_64:        return "WEP64";
        case WIFI_SEC_WEP_128:       return "WEP128";
        case WIFI_SEC_WEP_152:       return "WEP152";
        case WIFI_SEC_WPA_PSK_TKIP:  return "WPA_PSK_TKIP";
        case WIFI_SEC_WPA2_PSK_TKIP: return "WPA2_PSK_TKIP";
        case WIFI_SEC_WPA_PSK_AES:   return "WPA_PSK_AES";
        case WIFI_SEC_WPA2_PSK_AES:  return "WPA2_PSK_AES";
        default:                     return "WPA2_PSK_AES";
    }
}

const char *wifi_security_short_name(WifiSecurity sec) {
    switch (sec) {
        case WIFI_SEC_OPEN:          return "OPEN";
        case WIFI_SEC_WEP_64:        return "WEP-64";
        case WIFI_SEC_WEP_128:       return "WEP-128";
        case WIFI_SEC_WEP_152:       return "WEP-152";
        case WIFI_SEC_WPA_PSK_TKIP:  return "WPA-TKIP";
        case WIFI_SEC_WPA2_PSK_TKIP: return "WPA2-TKIP";
        case WIFI_SEC_WPA_PSK_AES:   return "WPA-AES";
        case WIFI_SEC_WPA2_PSK_AES:  return "WPA2-AES";
        default:                     return "UNKNOWN";
    }
}

static WifiSecurity infer_wep_type(size_t pass_len) {
    if (pass_len == 13 || pass_len == 26) return WIFI_SEC_WEP_128;
    if (pass_len == 16 || pass_len == 32) return WIFI_SEC_WEP_152;
    return WIFI_SEC_WEP_64;
}

WifiSecurity wifi_security_from_string(const char *str, size_t pass_len) {
    if (!str) return WIFI_SEC_WPA2_PSK_AES;
    if (strcmp(str, "OPEN") == 0 || strcmp(str, "NONE") == 0) return WIFI_SEC_OPEN;
    if (strcmp(str, "WEP") == 0)     return infer_wep_type(pass_len);
    if (strcmp(str, "WEP64") == 0 || strcmp(str, "WEP40") == 0)   return WIFI_SEC_WEP_64;
    if (strcmp(str, "WEP128") == 0 || strcmp(str, "WEP104") == 0) return WIFI_SEC_WEP_128;
    if (strcmp(str, "WEP152") == 0)  return WIFI_SEC_WEP_152;
    if (strcmp(str, "WPA_PSK_TKIP") == 0)  return WIFI_SEC_WPA_PSK_TKIP;
    if (strcmp(str, "WPA2_PSK_TKIP") == 0) return WIFI_SEC_WPA2_PSK_TKIP;
    if (strcmp(str, "WPA_PSK_AES") == 0)   return WIFI_SEC_WPA_PSK_AES;
    if (strcmp(str, "WPA2_PSK_AES") == 0)  return WIFI_SEC_WPA2_PSK_AES;
    return WIFI_SEC_WPA2_PSK_AES;
}

bool wifi_security_is_wpa(WifiSecurity sec) {
    return sec == WIFI_SEC_WPA_PSK_TKIP  ||
           sec == WIFI_SEC_WPA2_PSK_TKIP ||
           sec == WIFI_SEC_WPA_PSK_AES   ||
           sec == WIFI_SEC_WPA2_PSK_AES;
}

bool wifi_security_is_wep(WifiSecurity sec) {
    return sec == WIFI_SEC_WEP_64  ||
           sec == WIFI_SEC_WEP_128 ||
           sec == WIFI_SEC_WEP_152;
}

static const WifiSecurity k_sec_order[] = {
    WIFI_SEC_WPA2_PSK_AES,
    WIFI_SEC_WPA2_PSK_TKIP,
    WIFI_SEC_WPA_PSK_AES,
    WIFI_SEC_WPA_PSK_TKIP,
    WIFI_SEC_WEP_64,
    WIFI_SEC_WEP_128,
    WIFI_SEC_WEP_152,
    WIFI_SEC_OPEN
};

WifiSecurity wifi_security_next_ui(WifiSecurity sec) {
    size_t n = sizeof(k_sec_order) / sizeof(k_sec_order[0]);
    for (size_t i = 0; i < n; i++) {
        if (k_sec_order[i] == sec) return k_sec_order[(i + 1) % n];
    }
    return WIFI_SEC_WPA2_PSK_AES;
}

WifiSecurity wifi_security_prev_ui(WifiSecurity sec) {
    size_t n = sizeof(k_sec_order) / sizeof(k_sec_order[0]);
    for (size_t i = 0; i < n; i++) {
        if (k_sec_order[i] == sec) return k_sec_order[(i + n - 1) % n];
    }
    return WIFI_SEC_WPA2_PSK_AES;
}

bool profiles_parse_ipv4(const char *str, uint8_t out[4]) {
    if (!str || !out || str[0] == '\0') return false;
    unsigned int a = 0, b = 0, c = 0, d = 0;
    char trailing = 0;
    if (sscanf(str, "%u.%u.%u.%u%c", &a, &b, &c, &d, &trailing) != 4) {
        return false;
    }
    if (a > 255 || b > 255 || c > 255 || d > 255) return false;
    out[0] = (uint8_t)a;
    out[1] = (uint8_t)b;
    out[2] = (uint8_t)c;
    out[3] = (uint8_t)d;
    return true;
}

void profiles_format_ipv4(const uint8_t ip[4], char out[16]) {
    snprintf(out, 16, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

bool profiles_ipv4_is_zero(const uint8_t ip[4]) {
    return ip[0] == 0 && ip[1] == 0 && ip[2] == 0 && ip[3] == 0;
}

bool profiles_has_non_ascii(const uint8_t *buf, size_t len) {
    if (!buf) return false;
    for (size_t i = 0; i < len; i++) {
        if (buf[i] >= 0x80U) return true;
    }
    return false;
}

static char ascii_lower(uint8_t c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : (char)c;
}

static bool is_alnum_ascii(uint8_t c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool profiles_ssid_looks_5ghz(const uint8_t *ssid, size_t len) {
    if (!ssid || len < 2) return false;
    for (size_t i = 0; i + 1 < len; i++) {
        if (ssid[i] == '5' && ascii_lower(ssid[i + 1]) == 'g') {
            bool left_sep = (i == 0) || !is_alnum_ascii(ssid[i - 1]);
            bool is_5ghz  = (i + 3 < len && ascii_lower(ssid[i + 2]) == 'h' && ascii_lower(ssid[i + 3]) == 'z');
            bool right_ok = is_5ghz
                                ? (i + 4 == len || !is_alnum_ascii(ssid[i + 4]))
                                : (i + 2 == len || !is_alnum_ascii(ssid[i + 2]));
            if (is_5ghz || (left_sep && right_ok)) {
                return true;
            }
        }
    }
    return false;
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool profiles_parse_pmk_hex(const char *hex, uint8_t out[32]) {
    if (!hex || !out || strlen(hex) != 64) return false;
    uint8_t tmp[32];
    for (size_t i = 0; i < 32; i++) {
        int hi = hex_nibble(hex[i * 2]);
        int lo = hex_nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        tmp[i] = (uint8_t)((hi << 4) | lo);
    }
    memcpy(out, tmp, 32);
    return true;
}

void profiles_format_pmk_hex(const uint8_t pmk[32], char out[65]) {
    static const char k_hex[] = "0123456789abcdef";
    for (size_t i = 0; i < 32; i++) {
        out[i * 2]     = k_hex[(pmk[i] >> 4) & 0x0FU];
        out[i * 2 + 1] = k_hex[pmk[i] & 0x0FU];
    }
    out[64] = '\0';
}

bool profiles_pmk_is_zero(const uint8_t pmk[32]) {
    if (!pmk) return true;
    for (size_t i = 0; i < 32; i++) {
        if (pmk[i] != 0) return false;
    }
    return true;
}

bool profiles_validate(const WifiProfile *p, char *err_buf, size_t err_sz) {
    if (!p) {
        set_err(err_buf, err_sz, TR(STR_ERR_PROFILE_NULL));
        return false;
    }
    if (p->ssid_len == 0 || p->ssid_len > WIFI_MAX_SSID_LEN) {
        set_err(err_buf, err_sz, TR(STR_ERR_SSID_LEN));
        return false;
    }
    size_t pass_len = strlen(p->password);
    if (pass_len > WIFI_MAX_PASS_LEN) {
        set_err(err_buf, err_sz, TR(STR_ERR_PASS_LEN));
        return false;
    }
    if (wifi_security_is_wpa(p->security)) {
        if (pass_len < 8 && !(p->has_pmk && !profiles_pmk_is_zero(p->pmk))) {
            set_err(err_buf, err_sz, TR(STR_ERR_WPA_MIN_LEN));
            return false;
        }
    } else if (wifi_security_is_wep(p->security)) {
        bool wep_ok = false;
        const char *wep_msg = TR(STR_ERR_WEP_INVALID);
        if (p->security == WIFI_SEC_WEP_64) {
            wep_ok  = (pass_len == 5 || pass_len == 10);
            wep_msg = TR(STR_ERR_WEP64_LEN);
        } else if (p->security == WIFI_SEC_WEP_128) {
            wep_ok  = (pass_len == 13 || pass_len == 26);
            wep_msg = TR(STR_ERR_WEP128_LEN);
        } else {
            wep_ok  = (pass_len == 16 || pass_len == 32);
            wep_msg = TR(STR_ERR_WEP152_LEN);
        }
        if (!wep_ok) {
            set_err(err_buf, err_sz, wep_msg);
            return false;
        }
    }
    if (!p->dhcp) {
        if (profiles_ipv4_is_zero(p->ip) ||
            profiles_ipv4_is_zero(p->subnet) ||
            profiles_ipv4_is_zero(p->gateway)) {
            set_err(err_buf, err_sz, TR(STR_ERR_STATIC_IP_REQ));
            return false;
        }
    }
    if (!p->auto_dns && profiles_ipv4_is_zero(p->dns1)) {
        set_err(err_buf, err_sz, TR(STR_ERR_MANUAL_DNS_REQ));
        return false;
    }
    if (p->proxy_enable) {
        if (p->proxy_host[0] == '\0') {
            set_err(err_buf, err_sz, TR(STR_ERR_PROXY_HOST_REQ));
            return false;
        }
        if (p->proxy_port == 0) {
            set_err(err_buf, err_sz, TR(STR_ERR_PROXY_PORT_RANGE));
            return false;
        }
    }
    if (p->mtu < 576 || p->mtu > 1500) {
        set_err(err_buf, err_sz, TR(STR_ERR_MTU_RANGE));
        return false;
    }
    return true;
}

bool profiles_ensure_dir(const char *path) {
    if (!path || path[0] == '\0') return false;
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s", path);

    size_t len = strlen(tmp);
    while (len > 1 && tmp[len - 1] == '/') {
        tmp[--len] = '\0';
    }

    char *p = tmp;
    char *colon = strchr(p, ':');
    if (colon && colon[1] == '/') {
        p = colon + 2;
    } else if (*p == '/') {
        p++;
    }

    for (; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0777) != 0 && errno != EEXIST) {
                /* Keep descending; final stat verifies directory exists. */
            }
            *p = '/';
        }
    }
    if (mkdir(tmp, 0777) != 0 && errno != EEXIST) {
        struct stat st;
        if (stat(tmp, &st) != 0 || !S_ISDIR(st.st_mode)) {
            return false;
        }
    }
    return true;
}

bool profiles_file_exists(const char *path) {
    if (!path) return false;
    struct stat st;
    return stat(path, &st) == 0;
}

static bool write_text_direct(const char *path, const char *text, size_t len,
                              char *err_buf, size_t err_sz) {
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        if (err_buf && err_sz > 0) {
            snprintf(err_buf, err_sz, TR(STR_ERR_OPEN_WRITE_FAIL), errno);
        }
        return false;
    }
    size_t written = fwrite(text, 1, len, fp);
    int flush_ok = (fflush(fp) == 0);
    int close_ok = (fclose(fp) == 0);
    if (written != len || !flush_ok || !close_ok) {
        set_err(err_buf, err_sz, TR(STR_ERR_SD_WRITE_INCOMPLETE));
        return false;
    }
    return true;
}

static bool write_text_atomic(const char *path, const char *text, char *err_buf, size_t err_sz) {
    const char *slash = strrchr(path, '/');
    if (slash && slash > path) {
        char dir[256];
        size_t dlen = (size_t)(slash - path);
        if (dlen >= sizeof(dir)) dlen = sizeof(dir) - 1;
        memcpy(dir, path, dlen);
        dir[dlen] = '\0';
        profiles_ensure_dir(dir);
    }

    size_t len = strlen(text);
    char tmp_path[280];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);

    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) {
        return write_text_direct(path, text, len, err_buf, err_sz);
    }
    size_t written = fwrite(text, 1, len, fp);
    int flush_ok = (fflush(fp) == 0);
    int close_ok = (fclose(fp) == 0);

    if (written != len || !flush_ok || !close_ok) {
        remove(tmp_path);
        return write_text_direct(path, text, len, err_buf, err_sz);
    }

    remove(path);
    if (rename(tmp_path, path) != 0) {
        remove(tmp_path);
        return write_text_direct(path, text, len, err_buf, err_sz);
    }
    return true;
}

static char *read_entire_file(const char *path, char *err_buf, size_t err_sz) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        /* Recover from interrupted .tmp save if present. */
        char tmp_path[280];
        snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
        if (rename(tmp_path, path) == 0) {
            fp = fopen(path, "rb");
        }
        if (!fp) return NULL;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        set_err(err_buf, err_sz, TR(STR_ERR_READ_SIZE_FAIL));
        return NULL;
    }
    long fsize = ftell(fp);
    if (fsize < 0 || fsize > 4L * 1024L * 1024L) {
        fclose(fp);
        set_err(err_buf, err_sz, TR(STR_ERR_JSON_TOO_LARGE));
        return NULL;
    }
    rewind(fp);

    char *buf = (char *)malloc((size_t)fsize + 1);
    if (!buf) {
        fclose(fp);
        set_err(err_buf, err_sz, TR(STR_ERR_JSON_READ_OOM));
        return NULL;
    }
    size_t nread = fread(buf, 1, (size_t)fsize, fp);
    fclose(fp);
    buf[nread] = '\0';
    return buf;
}

static bool parse_profile_object(const cJSON *obj, WifiProfile *out) {
    if (!cJSON_IsObject(obj) || !out) return false;
    profiles_init_default(out);

    const cJSON *j_ssid = cJSON_GetObjectItem(obj, "ssid");
    if (!cJSON_IsString(j_ssid)) return false;

    size_t slen = strlen(j_ssid->valuestring);
    if (slen == 0 || slen > WIFI_MAX_SSID_LEN) return false;
    memcpy(out->ssid, j_ssid->valuestring, slen);
    out->ssid[slen] = '\0';
    out->ssid_len   = (uint8_t)slen;

    const cJSON *j_pass = cJSON_GetObjectItem(obj, "password");
    if (cJSON_IsString(j_pass)) {
        size_t plen = strlen(j_pass->valuestring);
        if (plen > WIFI_MAX_PASS_LEN) plen = WIFI_MAX_PASS_LEN;
        memcpy(out->password, j_pass->valuestring, plen);
        out->password[plen] = '\0';
    }

    const cJSON *j_sec = cJSON_GetObjectItem(obj, "security");
    if (cJSON_IsString(j_sec)) {
        out->security = wifi_security_from_string(j_sec->valuestring, strlen(out->password));
    } else {
        out->security = (out->password[0] == '\0') ? WIFI_SEC_OPEN : WIFI_SEC_WPA2_PSK_AES;
    }

    const cJSON *j_pmk = cJSON_GetObjectItem(obj, "pmk_hex");
    if (cJSON_IsString(j_pmk) && profiles_parse_pmk_hex(j_pmk->valuestring, out->pmk) &&
        !profiles_pmk_is_zero(out->pmk)) {
        out->has_pmk = true;
    }

    const cJSON *j_dhcp = cJSON_GetObjectItem(obj, "dhcp");
    out->dhcp = cJSON_IsBool(j_dhcp) ? cJSON_IsTrue(j_dhcp) : true;

    const cJSON *j_ip   = cJSON_GetObjectItem(obj, "ip");
    const cJSON *j_sub  = cJSON_GetObjectItem(obj, "subnet");
    const cJSON *j_gw   = cJSON_GetObjectItem(obj, "gateway");
    const cJSON *j_dns1 = cJSON_GetObjectItem(obj, "dns1");
    const cJSON *j_dns2 = cJSON_GetObjectItem(obj, "dns2");

    if (cJSON_IsString(j_ip))   profiles_parse_ipv4(j_ip->valuestring, out->ip);
    if (cJSON_IsString(j_sub))  profiles_parse_ipv4(j_sub->valuestring, out->subnet);
    if (cJSON_IsString(j_gw))   profiles_parse_ipv4(j_gw->valuestring, out->gateway);
    if (cJSON_IsString(j_dns1)) profiles_parse_ipv4(j_dns1->valuestring, out->dns1);
    if (cJSON_IsString(j_dns2)) profiles_parse_ipv4(j_dns2->valuestring, out->dns2);

    const cJSON *j_autodns = cJSON_GetObjectItem(obj, "auto_dns");
    if (cJSON_IsBool(j_autodns)) {
        out->auto_dns = cJSON_IsTrue(j_autodns);
    } else {
        out->auto_dns = out->dhcp && profiles_ipv4_is_zero(out->dns1);
    }

    const cJSON *j_pe = cJSON_GetObjectItem(obj, "proxy_enable");
    const cJSON *j_pa = cJSON_GetObjectItem(obj, "proxy_auth");
    const cJSON *j_pp = cJSON_GetObjectItem(obj, "proxy_port");
    const cJSON *j_ph = cJSON_GetObjectItem(obj, "proxy_host");
    const cJSON *j_pu = cJSON_GetObjectItem(obj, "proxy_user");
    const cJSON *j_pw = cJSON_GetObjectItem(obj, "proxy_pass");

    if (cJSON_IsBool(j_pe))   out->proxy_enable = cJSON_IsTrue(j_pe);
    if (cJSON_IsBool(j_pa))   out->proxy_auth   = cJSON_IsTrue(j_pa);
    if (cJSON_IsNumber(j_pp) && j_pp->valueint >= 1 && j_pp->valueint <= 65535) {
        out->proxy_port = (uint16_t)j_pp->valueint;
    }
    if (cJSON_IsString(j_ph)) snprintf(out->proxy_host, sizeof(out->proxy_host), "%s", j_ph->valuestring);
    if (cJSON_IsString(j_pu)) snprintf(out->proxy_user, sizeof(out->proxy_user), "%s", j_pu->valuestring);
    if (cJSON_IsString(j_pw)) snprintf(out->proxy_pass, sizeof(out->proxy_pass), "%s", j_pw->valuestring);

    const cJSON *j_mtu = cJSON_GetObjectItem(obj, "mtu");
    if (cJSON_IsNumber(j_mtu) && j_mtu->valueint >= 576 && j_mtu->valueint <= 1500) {
        out->mtu = (uint16_t)j_mtu->valueint;
    } else {
        out->mtu = WIFI_DEFAULT_MTU;
    }

    return true;
}

bool profiles_save_file(const WifiProfileList *list, const char *path,
                        char *err_buf, size_t err_sz) {
    if (!list || !path) {
        set_err(err_buf, err_sz, TR(STR_ERR_SAVE_PARAM_INVALID));
        return false;
    }

    cJSON *root = cJSON_CreateObject();
    cJSON *arr  = cJSON_CreateArray();
    if (!root || !arr) {
        cJSON_Delete(root);
        cJSON_Delete(arr);
        set_err(err_buf, err_sz, TR(STR_ERR_JSON_BUILD_OOM));
        return false;
    }
    cJSON_AddNumberToObject(root, "version", 4);
    cJSON_AddItemToObject(root, "profiles", arr);

    for (size_t i = 0; i < list->count; i++) {
        const WifiProfile *p = &list->items[i];
        cJSON *obj = cJSON_CreateObject();
        if (!obj) {
            cJSON_Delete(root);
            set_err(err_buf, err_sz, TR(STR_LOG_OOM));
            return false;
        }
        cJSON_AddStringToObject(obj, "ssid", (const char *)p->ssid);
        cJSON_AddStringToObject(obj, "security", wifi_security_to_string(p->security));
        cJSON_AddStringToObject(obj, "password", p->password);
        if (wifi_security_is_wpa(p->security) && p->has_pmk && !profiles_pmk_is_zero(p->pmk) &&
            strlen(p->password) < 8) {
            char pmk_hex[65];
            profiles_format_pmk_hex(p->pmk, pmk_hex);
            cJSON_AddStringToObject(obj, "pmk_hex", pmk_hex);
        }
        cJSON_AddBoolToObject(obj, "dhcp", p->dhcp);
        cJSON_AddBoolToObject(obj, "auto_dns", p->auto_dns);

        if (!p->dhcp) {
            char ipbuf[16];
            profiles_format_ipv4(p->ip, ipbuf);
            cJSON_AddStringToObject(obj, "ip", ipbuf);
            profiles_format_ipv4(p->subnet, ipbuf);
            cJSON_AddStringToObject(obj, "subnet", ipbuf);
            profiles_format_ipv4(p->gateway, ipbuf);
            cJSON_AddStringToObject(obj, "gateway", ipbuf);
        }
        if (!p->auto_dns || !profiles_ipv4_is_zero(p->dns1)) {
            char dnsbuf[16];
            profiles_format_ipv4(p->dns1, dnsbuf);
            cJSON_AddStringToObject(obj, "dns1", dnsbuf);
            profiles_format_ipv4(p->dns2, dnsbuf);
            cJSON_AddStringToObject(obj, "dns2", dnsbuf);
        }
        if (p->proxy_enable || p->proxy_host[0] != '\0') {
            cJSON_AddBoolToObject(obj, "proxy_enable", p->proxy_enable);
            cJSON_AddBoolToObject(obj, "proxy_auth", p->proxy_auth);
            cJSON_AddNumberToObject(obj, "proxy_port", p->proxy_port ? p->proxy_port : WIFI_DEFAULT_PORT);
            cJSON_AddStringToObject(obj, "proxy_host", p->proxy_host);
            if (p->proxy_auth || p->proxy_user[0] != '\0') {
                cJSON_AddStringToObject(obj, "proxy_user", p->proxy_user);
                cJSON_AddStringToObject(obj, "proxy_pass", p->proxy_pass);
            }
        }
        if (p->mtu >= 576 && p->mtu <= 1500 && p->mtu != WIFI_DEFAULT_MTU) {
            cJSON_AddNumberToObject(obj, "mtu", p->mtu);
        }
        cJSON_AddItemToArray(arr, obj);
    }

    char *text = cJSON_Print(root);
    cJSON_Delete(root);
    if (!text) {
        set_err(err_buf, err_sz, TR(STR_ERR_JSON_SERIALIZE_FAIL));
        return false;
    }

    bool ok = write_text_atomic(path, text, err_buf, err_sz);
    free(text);
    return ok;
}

bool profiles_load_file(WifiProfileList *list, const char *path,
                        char *err_buf, size_t err_sz) {
    if (!list || !path) {
        set_err(err_buf, err_sz, TR(STR_ERR_LOAD_PARAM_INVALID));
        return false;
    }
    profiles_list_free(list);
    profiles_list_init(list);

    char *buf = read_entire_file(path, err_buf, err_sz);
    if (!buf) {
        set_err(err_buf, err_sz, TR(STR_ERR_PROFILES_NOT_FOUND));
        return false;
    }

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) {
        set_err(err_buf, err_sz, TR(STR_ERR_PROFILES_SYNTAX));
        return false;
    }

    const cJSON *arr = cJSON_IsArray(root) ? root : cJSON_GetObjectItem(root, "profiles");
    if (!cJSON_IsArray(arr)) {
        cJSON_Delete(root);
        set_err(err_buf, err_sz, TR(STR_ERR_PROFILES_NO_ARRAY));
        return false;
    }

    cJSON_ArrayForEach(elem, arr) {
        WifiProfile p;
        if (parse_profile_object(elem, &p)) {
            profiles_list_add(list, &p);
        }
    }

    cJSON_Delete(root);
    return true;
}

/* ============================================================================
 * DNS Presets Persistence (sdmc:/3ds/wifi-manager/dns_presets.json)
 * ============================================================================ */
static void add_builtin_dns(DnsPresetList *list, const char *name,
                            bool auto_dns, const char *d1, const char *d2) {
    DnsPreset dp;
    memset(&dp, 0, sizeof(dp));
    snprintf(dp.name, sizeof(dp.name), "%s", name);
    dp.auto_dns = auto_dns;
    if (!auto_dns) {
        if (d1) profiles_parse_ipv4(d1, dp.dns1);
        if (d2) profiles_parse_ipv4(d2, dp.dns2);
    }
    dns_list_add(list, &dp);
}

static void populate_default_dns_presets(DnsPresetList *list) {
    add_builtin_dns(list, TR(STR_DNS_PRESET_AUTO), true, NULL, NULL);
    add_builtin_dns(list, "Cloudflare DNS", false, "1.1.1.1", "1.0.0.1");
    add_builtin_dns(list, "Google Public DNS", false, "8.8.8.8", "8.8.4.4");
    add_builtin_dns(list, TR(STR_DNS_PRESET_ALIYUN), false, "223.5.5.5", "223.6.6.6");
    add_builtin_dns(list, TR(STR_DNS_PRESET_DNSPOD), false, "119.29.29.29", "182.254.116.116");
    add_builtin_dns(list, "Quad9 DNS", false, "9.9.9.9", "149.112.112.112");
}

bool dns_presets_save_file(const DnsPresetList *list, const char *path,
                           char *err_buf, size_t err_sz) {
    if (!list || !path) {
        set_err(err_buf, err_sz, TR(STR_ERR_DNS_SAVE_INVALID));
        return false;
    }

    cJSON *root = cJSON_CreateObject();
    cJSON *arr  = cJSON_CreateArray();
    if (!root || !arr) {
        cJSON_Delete(root);
        cJSON_Delete(arr);
        return false;
    }
    cJSON_AddNumberToObject(root, "version", 1);
    cJSON_AddItemToObject(root, "presets", arr);

    for (size_t i = 0; i < list->count; i++) {
        const DnsPreset *dp = &list->items[i];
        cJSON *obj = cJSON_CreateObject();
        if (!obj) {
            cJSON_Delete(root);
            return false;
        }
        cJSON_AddStringToObject(obj, "name", dp->name);
        cJSON_AddBoolToObject(obj, "auto_dns", dp->auto_dns);
        if (!dp->auto_dns) {
            char b1[16], b2[16];
            profiles_format_ipv4(dp->dns1, b1);
            profiles_format_ipv4(dp->dns2, b2);
            cJSON_AddStringToObject(obj, "dns1", b1);
            cJSON_AddStringToObject(obj, "dns2", b2);
        }
        cJSON_AddItemToArray(arr, obj);
    }

    char *text = cJSON_Print(root);
    cJSON_Delete(root);
    if (!text) return false;

    bool ok = write_text_atomic(path, text, err_buf, err_sz);
    free(text);
    return ok;
}

bool dns_presets_load_file(DnsPresetList *list, const char *path, bool create_defaults_if_missing,
                           char *err_buf, size_t err_sz) {
    if (!list || !path) return false;
    dns_list_free(list);
    dns_list_init(list);

    char *buf = read_entire_file(path, err_buf, err_sz);
    if (!buf) {
        if (create_defaults_if_missing) {
            populate_default_dns_presets(list);
            return dns_presets_save_file(list, path, err_buf, err_sz);
        }
        return false;
    }

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) {
        set_err(err_buf, err_sz, TR(STR_ERR_DNS_SYNTAX));
        return false;
    }

    const cJSON *arr = cJSON_IsArray(root) ? root : cJSON_GetObjectItem(root, "presets");
    if (!cJSON_IsArray(arr)) {
        cJSON_Delete(root);
        return false;
    }

    cJSON_ArrayForEach(elem, arr) {
        if (!cJSON_IsObject(elem)) continue;
        const cJSON *jn = cJSON_GetObjectItem(elem, "name");
        if (!cJSON_IsString(jn) || jn->valuestring[0] == '\0') continue;

        DnsPreset dp;
        memset(&dp, 0, sizeof(dp));
        snprintf(dp.name, sizeof(dp.name), "%s", jn->valuestring);

        const cJSON *ja = cJSON_GetObjectItem(elem, "auto_dns");
        dp.auto_dns = cJSON_IsBool(ja) ? cJSON_IsTrue(ja) : false;

        if (!dp.auto_dns) {
            const cJSON *j1 = cJSON_GetObjectItem(elem, "dns1");
            const cJSON *j2 = cJSON_GetObjectItem(elem, "dns2");
            if (cJSON_IsString(j1)) profiles_parse_ipv4(j1->valuestring, dp.dns1);
            if (cJSON_IsString(j2)) profiles_parse_ipv4(j2->valuestring, dp.dns2);
            if (profiles_ipv4_is_zero(dp.dns1)) continue;
        }
        dns_list_add(list, &dp);
    }

    cJSON_Delete(root);
    if (list->count == 0 && create_defaults_if_missing) {
        populate_default_dns_presets(list);
        dns_presets_save_file(list, path, err_buf, err_sz);
    }
    return true;
}

/* ============================================================================
 * Proxy Presets Persistence (sdmc:/3ds/wifi-manager/proxy_presets.json)
 * ============================================================================ */
void proxy_list_init(ProxyPresetList *list) {
    if (!list) return;
    list->items    = NULL;
    list->count    = 0;
    list->capacity = 0;
}

void proxy_list_free(ProxyPresetList *list) {
    if (!list) return;
    free(list->items);
    list->items    = NULL;
    list->count    = 0;
    list->capacity = 0;
}

bool proxy_list_add(ProxyPresetList *list, const ProxyPreset *preset) {
    if (!list || !preset) return false;
    if (list->count == list->capacity) {
        size_t new_cap = list->capacity ? list->capacity * 2 : 8;
        ProxyPreset *ni = (ProxyPreset *)realloc(list->items, new_cap * sizeof(ProxyPreset));
        if (!ni) return false;
        list->items    = ni;
        list->capacity = new_cap;
    }
    list->items[list->count++] = *preset;
    return true;
}

bool proxy_list_remove(ProxyPresetList *list, size_t index) {
    if (!list || index >= list->count) return false;
    if (index + 1 < list->count) {
        memmove(&list->items[index], &list->items[index + 1],
                (list->count - index - 1) * sizeof(ProxyPreset));
    }
    list->count--;
    return true;
}

static void populate_default_proxy_presets(ProxyPresetList *list) {
    ProxyPreset direct;
    memset(&direct, 0, sizeof(direct));
    snprintf(direct.name, sizeof(direct.name), "%s", TR(STR_PROXY_PRESET_DIRECT));
    direct.proxy_enable = false;
    direct.proxy_port   = 1;
    proxy_list_add(list, &direct);

    ProxyPreset local;
    memset(&local, 0, sizeof(local));
    snprintf(local.name, sizeof(local.name), "%s", TR(STR_PROXY_PRESET_LOCAL));
    local.proxy_enable = true;
    local.proxy_auth   = false;
    local.proxy_port   = 7890;
    snprintf(local.proxy_host, sizeof(local.proxy_host), "192.168.1.2");
    proxy_list_add(list, &local);
}

bool proxy_presets_save_file(const ProxyPresetList *list, const char *path,
                             char *err_buf, size_t err_sz) {
    if (!list || !path) {
        set_err(err_buf, err_sz, TR(STR_ERR_PROXY_SAVE_INVALID));
        return false;
    }

    cJSON *root = cJSON_CreateObject();
    cJSON *arr  = cJSON_CreateArray();
    if (!root || !arr) {
        cJSON_Delete(root);
        cJSON_Delete(arr);
        return false;
    }
    cJSON_AddNumberToObject(root, "version", 1);
    cJSON_AddItemToObject(root, "presets", arr);

    for (size_t i = 0; i < list->count; i++) {
        const ProxyPreset *pp = &list->items[i];
        cJSON *obj = cJSON_CreateObject();
        if (!obj) {
            cJSON_Delete(root);
            return false;
        }
        cJSON_AddStringToObject(obj, "name", pp->name);
        cJSON_AddBoolToObject(obj, "proxy_enable", pp->proxy_enable);
        if (pp->proxy_enable) {
            cJSON_AddStringToObject(obj, "proxy_host", pp->proxy_host);
            cJSON_AddNumberToObject(obj, "proxy_port", pp->proxy_port ? pp->proxy_port : WIFI_DEFAULT_PORT);
            cJSON_AddBoolToObject(obj, "proxy_auth", pp->proxy_auth);
            if (pp->proxy_auth) {
                cJSON_AddStringToObject(obj, "proxy_user", pp->proxy_user);
                cJSON_AddStringToObject(obj, "proxy_pass", pp->proxy_pass);
            }
        }
        cJSON_AddItemToArray(arr, obj);
    }

    char *text = cJSON_Print(root);
    cJSON_Delete(root);
    if (!text) return false;

    bool ok = write_text_atomic(path, text, err_buf, err_sz);
    free(text);
    return ok;
}

bool proxy_presets_load_file(ProxyPresetList *list, const char *path, bool create_defaults_if_missing,
                             char *err_buf, size_t err_sz) {
    if (!list || !path) return false;
    proxy_list_free(list);
    proxy_list_init(list);

    char *buf = read_entire_file(path, err_buf, err_sz);
    if (!buf) {
        if (create_defaults_if_missing) {
            populate_default_proxy_presets(list);
            return proxy_presets_save_file(list, path, err_buf, err_sz);
        }
        return false;
    }

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) {
        set_err(err_buf, err_sz, TR(STR_ERR_PROXY_SYNTAX));
        return false;
    }

    const cJSON *arr = cJSON_IsArray(root) ? root : cJSON_GetObjectItem(root, "presets");
    if (!cJSON_IsArray(arr)) {
        cJSON_Delete(root);
        return false;
    }

    cJSON_ArrayForEach(elem, arr) {
        if (!cJSON_IsObject(elem)) continue;
        const cJSON *jn = cJSON_GetObjectItem(elem, "name");
        if (!cJSON_IsString(jn) || jn->valuestring[0] == '\0') continue;

        ProxyPreset pp;
        memset(&pp, 0, sizeof(pp));
        snprintf(pp.name, sizeof(pp.name), "%s", jn->valuestring);

        const cJSON *je = cJSON_GetObjectItem(elem, "proxy_enable");
        pp.proxy_enable = cJSON_IsBool(je) ? cJSON_IsTrue(je) : false;

        if (pp.proxy_enable) {
            const cJSON *jh = cJSON_GetObjectItem(elem, "proxy_host");
            const cJSON *jp = cJSON_GetObjectItem(elem, "proxy_port");
            const cJSON *ja = cJSON_GetObjectItem(elem, "proxy_auth");
            const cJSON *ju = cJSON_GetObjectItem(elem, "proxy_user");
            const cJSON *jw = cJSON_GetObjectItem(elem, "proxy_pass");
            if (!cJSON_IsString(jh) || jh->valuestring[0] == '\0') continue;
            snprintf(pp.proxy_host, sizeof(pp.proxy_host), "%s", jh->valuestring);
            pp.proxy_port = (cJSON_IsNumber(jp) && jp->valueint >= 1 && jp->valueint <= 65535)
                                ? (uint16_t)jp->valueint : WIFI_DEFAULT_PORT;
            pp.proxy_auth = cJSON_IsBool(ja) ? cJSON_IsTrue(ja) : false;
            if (cJSON_IsString(ju)) snprintf(pp.proxy_user, sizeof(pp.proxy_user), "%s", ju->valuestring);
            if (cJSON_IsString(jw)) snprintf(pp.proxy_pass, sizeof(pp.proxy_pass), "%s", jw->valuestring);
        } else {
            pp.proxy_port = 1;
        }
        proxy_list_add(list, &pp);
    }

    cJSON_Delete(root);
    if (list->count == 0 && create_defaults_if_missing) {
        populate_default_proxy_presets(list);
        proxy_presets_save_file(list, path, err_buf, err_sz);
    }
    return true;
}
