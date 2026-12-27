#include "profiles.h"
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

bool profiles_list_add(WifiProfileList *list, const WifiProfile *profile) {
    if (!list || !profile) return false;
    if (list->count == list->capacity) {
        size_t new_cap = list->capacity ? list->capacity * 2 : 16;
        WifiProfile *ni = (WifiProfile *)realloc(list->items, new_cap * sizeof(WifiProfile));
        if (!ni) return false;
        list->items    = ni;
        list->capacity = new_cap;
    }
    list->items[list->count++] = *profile;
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

void profiles_init_default(WifiProfile *p) {
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->security = WIFI_SEC_WPA2_PSK_AES;
    p->dhcp     = true;
    p->auto_dns = true;
    p->mtu      = WIFI_DEFAULT_MTU;
}

const char *wifi_security_to_string(WifiSecurity sec) {
    switch (sec) {
        case WIFI_SEC_OPEN:          return "OPEN";
        case WIFI_SEC_WEP_64:        return "WEP";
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

WifiSecurity wifi_security_next_ui(WifiSecurity sec) {
    switch (sec) {
        case WIFI_SEC_WPA2_PSK_AES:  return WIFI_SEC_WPA2_PSK_TKIP;
        case WIFI_SEC_WPA2_PSK_TKIP: return WIFI_SEC_WPA_PSK_AES;
        case WIFI_SEC_WPA_PSK_AES:   return WIFI_SEC_WPA_PSK_TKIP;
        case WIFI_SEC_WPA_PSK_TKIP:  return WIFI_SEC_WEP_64;
        case WIFI_SEC_WEP_64:
        case WIFI_SEC_WEP_128:
        case WIFI_SEC_WEP_152:       return WIFI_SEC_OPEN;
        case WIFI_SEC_OPEN:
        default:                     return WIFI_SEC_WPA2_PSK_AES;
    }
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

bool profiles_validate(const WifiProfile *p, char *err_buf, size_t err_sz) {
    if (!p) {
        set_err(err_buf, err_sz, "Null profile");
        return false;
    }
    if (p->ssid_len == 0 || p->ssid_len > WIFI_MAX_SSID_LEN) {
        set_err(err_buf, err_sz, "SSID must be 1..32 UTF-8 bytes");
        return false;
    }
    size_t pass_len = strlen(p->password);
    if (pass_len > WIFI_MAX_PASS_LEN) {
        set_err(err_buf, err_sz, "Password exceeds 64 bytes");
        return false;
    }
    if (wifi_security_is_wpa(p->security)) {
        if (pass_len < 8) {
            set_err(err_buf, err_sz, "WPA/WPA2 password must be 8..64 bytes");
            return false;
        }
    } else if (wifi_security_is_wep(p->security)) {
        if (pass_len != 5 && pass_len != 10 &&
            pass_len != 13 && pass_len != 26 &&
            pass_len != 16 && pass_len != 32) {
            set_err(err_buf, err_sz, "WEP key must be 5/10/13/26/16/32 chars");
            return false;
        }
    }
    if (!p->dhcp) {
        if (profiles_ipv4_is_zero(p->ip) ||
            profiles_ipv4_is_zero(p->subnet) ||
            profiles_ipv4_is_zero(p->gateway)) {
            set_err(err_buf, err_sz, "Static IP requires ip, subnet, gateway");
            return false;
        }
    }
    return true;
}

bool profiles_ensure_dir(const char *path) {
    if (!path || path[0] == '\0') return false;
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s", path);

    /* Strip trailing slashes */
    size_t len = strlen(tmp);
    while (len > 1 && tmp[len - 1] == '/') {
        tmp[--len] = '\0';
    }

    char *p = tmp;
    /* Skip drive prefix such as "sdmc:/" */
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
                /* Continue to final check; some FS layers return EACCES on root. */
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

static void populate_sample_profiles(WifiProfileList *list) {
    WifiProfile p;

    profiles_init_default(&p);
    snprintf(p.name, sizeof(p.name), "Home Wi-Fi (Example)");
    const char *ssid1 = "MyHome_2.4G";
    p.ssid_len = (uint8_t)strlen(ssid1);
    memcpy(p.ssid, ssid1, p.ssid_len + 1);
    p.security = WIFI_SEC_WPA2_PSK_AES;
    snprintf(p.password, sizeof(p.password), "12345678");
    profiles_list_add(list, &p);

    /* UTF-8 Chinese SSID example: "\xE5\xAE\xA2\xE5\x8E\x85WiFi" ("客厅WiFi") */
    profiles_init_default(&p);
    snprintf(p.name, sizeof(p.name), "\xE5\xAE\xA2\xE5\x8E\x85 Wi-Fi (\xE4\xB8\xAD\xE6\x96\x87\xE7\xA4\xBA\xE4\xBE\x8B)");
    const char *ssid2 = "\xE5\xAE\xA2\xE5\x8E\x85WiFi";
    p.ssid_len = (uint8_t)strlen(ssid2);
    memcpy(p.ssid, ssid2, p.ssid_len + 1);
    p.security = WIFI_SEC_WPA2_PSK_AES;
    snprintf(p.password, sizeof(p.password), "88888888");
    profiles_list_add(list, &p);

    profiles_init_default(&p);
    snprintf(p.name, sizeof(p.name), "Static IP Lab");
    const char *ssid3 = "LabHotspot";
    p.ssid_len = (uint8_t)strlen(ssid3);
    memcpy(p.ssid, ssid3, p.ssid_len + 1);
    p.security = WIFI_SEC_WPA2_PSK_AES;
    snprintf(p.password, sizeof(p.password), "labpassword");
    p.dhcp     = false;
    p.auto_dns = false;
    profiles_parse_ipv4("192.168.1.50", p.ip);
    profiles_parse_ipv4("255.255.255.0", p.subnet);
    profiles_parse_ipv4("192.168.1.1", p.gateway);
    profiles_parse_ipv4("1.1.1.1", p.dns1);
    profiles_parse_ipv4("8.8.8.8", p.dns2);
    profiles_list_add(list, &p);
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

    const cJSON *j_name = cJSON_GetObjectItem(obj, "name");
    if (cJSON_IsString(j_name) && j_name->valuestring[0] != '\0') {
        snprintf(out->name, sizeof(out->name), "%s", j_name->valuestring);
    } else {
        snprintf(out->name, sizeof(out->name), "%s", (const char *)out->ssid);
    }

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
        /* If user specified a non-zero primary DNS, use manual DNS even with DHCP. */
        out->auto_dns = out->dhcp && profiles_ipv4_is_zero(out->dns1);
    }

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
        set_err(err_buf, err_sz, "Invalid save arguments");
        return false;
    }

    /* Ensure parent directory exists. */
    const char *slash = strrchr(path, '/');
    if (slash && slash > path) {
        char dir[256];
        size_t dlen = (size_t)(slash - path);
        if (dlen >= sizeof(dir)) dlen = sizeof(dir) - 1;
        memcpy(dir, path, dlen);
        dir[dlen] = '\0';
        profiles_ensure_dir(dir);
    }

    cJSON *root = cJSON_CreateObject();
    cJSON *arr  = cJSON_CreateArray();
    if (!root || !arr) {
        cJSON_Delete(root);
        cJSON_Delete(arr);
        set_err(err_buf, err_sz, "Out of memory building JSON");
        return false;
    }
    cJSON_AddNumberToObject(root, "version", 1);
    cJSON_AddItemToObject(root, "profiles", arr);

    for (size_t i = 0; i < list->count; i++) {
        const WifiProfile *p = &list->items[i];
        cJSON *obj = cJSON_CreateObject();
        if (!obj) {
            cJSON_Delete(root);
            set_err(err_buf, err_sz, "Out of memory");
            return false;
        }
        cJSON_AddStringToObject(obj, "name", p->name);
        cJSON_AddStringToObject(obj, "ssid", (const char *)p->ssid);
        cJSON_AddStringToObject(obj, "security", wifi_security_to_string(p->security));
        cJSON_AddStringToObject(obj, "password", p->password);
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
        if (p->mtu >= 576 && p->mtu <= 1500 && p->mtu != WIFI_DEFAULT_MTU) {
            cJSON_AddNumberToObject(obj, "mtu", p->mtu);
        }
        cJSON_AddItemToArray(arr, obj);
    }

    char *text = cJSON_Print(root);
    cJSON_Delete(root);
    if (!text) {
        set_err(err_buf, err_sz, "Failed to serialize JSON");
        return false;
    }

    char tmp_path[280];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);

    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) {
        free(text);
        set_err(err_buf, err_sz, "Cannot open temp file for writing");
        return false;
    }
    size_t len = strlen(text);
    size_t written = fwrite(text, 1, len, fp);
    int flush_ok = (fflush(fp) == 0);
    fclose(fp);
    free(text);

    if (written != len || !flush_ok) {
        remove(tmp_path);
        set_err(err_buf, err_sz, "Short write saving profiles.json");
        return false;
    }

    /* FAT32 / SDMC rename() can fail if target exists; remove target then rename. */
    remove(path);
    if (rename(tmp_path, path) != 0) {
        remove(tmp_path);
        set_err(err_buf, err_sz, "Failed to replace profiles.json");
        return false;
    }
    return true;
}

bool profiles_load_file(WifiProfileList *list, const char *path, bool create_sample_if_missing,
                        char *err_buf, size_t err_sz) {
    if (!list || !path) {
        set_err(err_buf, err_sz, "Invalid load arguments");
        return false;
    }
    profiles_list_free(list);
    profiles_list_init(list);

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        if (create_sample_if_missing) {
            populate_sample_profiles(list);
            if (!profiles_save_file(list, path, err_buf, err_sz)) {
                return false;
            }
            set_err(err_buf, err_sz, "Created sample profiles.json");
            return true;
        }
        set_err(err_buf, err_sz, "profiles.json not found");
        return false;
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        set_err(err_buf, err_sz, "Failed to seek profiles.json");
        return false;
    }
    long fsize = ftell(fp);
    if (fsize < 0 || fsize > 4L * 1024L * 1024L) {
        fclose(fp);
        set_err(err_buf, err_sz, "profiles.json size out of range");
        return false;
    }
    rewind(fp);

    char *buf = (char *)malloc((size_t)fsize + 1);
    if (!buf) {
        fclose(fp);
        set_err(err_buf, err_sz, "Out of memory reading profiles.json");
        return false;
    }
    size_t nread = fread(buf, 1, (size_t)fsize, fp);
    fclose(fp);
    buf[nread] = '\0';

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) {
        set_err(err_buf, err_sz, "JSON syntax error in profiles.json");
        return false;
    }

    /* Accept either {"profiles":[...]} or a top-level [...] array. */
    const cJSON *arr = cJSON_IsArray(root) ? root : cJSON_GetObjectItem(root, "profiles");
    if (!cJSON_IsArray(arr)) {
        cJSON_Delete(root);
        set_err(err_buf, err_sz, "Missing 'profiles' array in JSON");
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
