#include "app_i18n.h"
#include "net_probe.h"
#include "pbkdf2.h"
#include "profiles.h"
#include "qr_wifi.h"
#include "quirc.h"
#include "wifi_cfg.h"

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_tests_passed = 0;

#define RUN_TEST(fn)                                    \
    do {                                                \
        fn();                                           \
        s_tests_passed++;                               \
        printf("[PASS] %s\n", #fn);                     \
    } while (0)

static void test_struct_layout_and_crc(void) {
    assert(sizeof(WifiNetworkStruct) == 0x88);
    assert(sizeof(WifiSlotBlock) == 0x0C00);
    assert(offsetof(WifiSlotBlock, crc16) == 0x0002);
    assert(offsetof(WifiSlotBlock, primary) == 0x0004);
    assert(offsetof(WifiSlotBlock, secondary) == 0x00AC);
    assert(offsetof(WifiSlotBlock, auto_ip) == 0x0340);
    assert(offsetof(WifiSlotBlock, ip_addr) == 0x0344);
    assert(offsetof(WifiSlotBlock, dns_primary) == 0x0350);
    assert(offsetof(WifiSlotBlock, proxy_enable) == 0x0368);
    assert(offsetof(WifiSlotBlock, mtu) == 0x0412);

    assert(wifi_slot_blk_id(0) == WIFI_SLOT1_BLK_ID);
    assert(wifi_slot_blk_id(1) == WIFI_SLOT2_BLK_ID);
    assert(wifi_slot_blk_id(2) == WIFI_SLOT3_BLK_ID);

    static const uint8_t check_vec[9] = "123456789";
    assert(wifi_crc16_arc(check_vec, 9) == 0xBB3Du);
    assert(wifi_crc16_modbus(check_vec, 9) == 0x4B37u);
}

static void test_pbkdf2_rfc6070_and_utf8_pmk(void) {
    /* RFC 6070: PBKDF2-HMAC-SHA1("password", "salt", 4096, 20) */
    static const uint8_t expected[20] = {
        0x4b, 0x00, 0x79, 0x01, 0xb7, 0x65, 0x48, 0x9a, 0xbe, 0xad,
        0x49, 0xd9, 0x26, 0xf7, 0x21, 0xd0, 0x65, 0xa4, 0x29, 0xc1
    };
    uint8_t out[20] = {0};
    pbkdf2_hmac_sha1((const uint8_t *)"password", 8,
                     (const uint8_t *)"salt", 4,
                     4096, out, sizeof(out));
    assert(memcmp(out, expected, sizeof(expected)) == 0);

    /* Raw 64-hex PSK pass-through */
    const char *raw_hex = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    uint8_t pmk[32] = {0};
    assert(wifi_derive_pmk((const uint8_t *)raw_hex, 64, (const uint8_t *)"TestSSID", 8, pmk));
    assert(pmk[0] == 0x01 && pmk[1] == 0x23 && pmk[7] == 0xEF && pmk[31] == 0xEF);

    /* UTF-8 Chinese SSID salt derivation must succeed & be deterministic */
    const char *utf8_ssid = "\xE5\xAE\xB6\xE9\x87\x8CWiFi_\xE6\xB5\x8B\xE8\xAF\x95"; /* 家里WiFi_测试 */
    uint8_t pmk1[32] = {0}, pmk2[32] = {0};
    assert(wifi_derive_pmk((const uint8_t *)"mypass1234", 10,
                           (const uint8_t *)utf8_ssid, strlen(utf8_ssid), pmk1));
    assert(wifi_derive_pmk((const uint8_t *)"mypass1234", 10,
                           (const uint8_t *)utf8_ssid, strlen(utf8_ssid), pmk2));
    assert(memcmp(pmk1, pmk2, 32) == 0);
    assert(!profiles_pmk_is_zero(pmk1));
}

static void test_slot_apply_extract_and_wps_pmk(void) {
    WifiProfile p;
    profiles_init_default(&p);
    const char *ssid = "\xE5\xAE\xA2\xE5\x8E\x85_2.4G"; /* 客厅_2.4G */
    memcpy(p.ssid, ssid, strlen(ssid) + 1);
    p.ssid_len = (uint8_t)strlen(ssid);
    p.security = WIFI_SEC_WPA2_PSK_AES;
    snprintf(p.password, sizeof(p.password), "secretpass88");
    p.dhcp     = false;
    p.auto_dns = false;
    assert(profiles_parse_ipv4("192.168.1.50", p.ip));
    assert(profiles_parse_ipv4("255.255.255.0", p.subnet));
    assert(profiles_parse_ipv4("192.168.1.1", p.gateway));
    assert(profiles_parse_ipv4("1.1.1.1", p.dns1));
    assert(profiles_parse_ipv4("8.8.8.8", p.dns2));
    p.proxy_enable = true;
    p.proxy_auth   = true;
    p.proxy_port   = 7890;
    snprintf(p.proxy_host, sizeof(p.proxy_host), "192.168.1.2");
    snprintf(p.proxy_user, sizeof(p.proxy_user), "alice");
    snprintf(p.proxy_pass, sizeof(p.proxy_pass), "wonder");
    p.mtu = 1492;

    char err[64] = {0};
    assert(profiles_validate(&p, err, sizeof(err)));

    WifiSlotBlock blk;
    memset(&blk, 0, sizeof(blk));
    assert(wifi_slot_apply_profile(&blk, &p, WIFI_CRC_ARC));
    assert(wifi_slot_detect_crc_mode(&blk) == WIFI_CRC_ARC);

    WifiProfile out;
    assert(wifi_slot_extract_profile(&blk, &out));
    assert(out.ssid_len == p.ssid_len && memcmp(out.ssid, p.ssid, p.ssid_len) == 0);
    assert(strcmp(out.password, p.password) == 0);
    assert(!out.dhcp && !out.auto_dns);
    assert(memcmp(out.ip, p.ip, 4) == 0);
    assert(memcmp(out.dns1, p.dns1, 4) == 0);
    assert(out.proxy_enable && out.proxy_auth && out.proxy_port == 7890);
    assert(strcmp(out.proxy_host, "192.168.1.2") == 0);
    assert(out.mtu == 1492);
    assert(out.has_pmk && !profiles_pmk_is_zero(out.pmk));

    /* In-place DNS & Proxy override without touching SSID/pass */
    DnsPreset dp;
    memset(&dp, 0, sizeof(dp));
    snprintf(dp.name, sizeof(dp.name), "Aliyun");
    dp.auto_dns = false;
    assert(profiles_parse_ipv4("223.5.5.5", dp.dns1));
    assert(profiles_parse_ipv4("223.6.6.6", dp.dns2));
    assert(wifi_slot_apply_dns_only(&blk, &dp, WIFI_CRC_ARC));

    ProxyPreset pp;
    memset(&pp, 0, sizeof(pp));
    snprintf(pp.name, sizeof(pp.name), "Direct");
    pp.proxy_enable = false;
    assert(wifi_slot_apply_proxy_only(&blk, &pp, WIFI_CRC_ARC));

    assert(wifi_slot_extract_profile(&blk, &out));
    assert(memcmp(out.dns1, dp.dns1, 4) == 0);
    assert(!out.proxy_enable);
    assert(strcmp(out.password, p.password) == 0);

    /* Lossless WPS PMK-only transfer (no plaintext password) */
    WifiProfile wps = out;
    wps.password[0] = '\0';
    assert(wps.has_pmk && !profiles_pmk_is_zero(wps.pmk));
    assert(profiles_validate(&wps, err, sizeof(err)));

    WifiSlotBlock blk2;
    memset(&blk2, 0, sizeof(blk2));
    assert(wifi_slot_apply_profile(&blk2, &wps, WIFI_CRC_MODBUS));
    assert(wifi_slot_detect_crc_mode(&blk2) == WIFI_CRC_MODBUS);
    assert(memcmp(blk2.primary.pmk, wps.pmk, 32) == 0);

    /* Clear slot must leave extract_profile() returning false */
    wifi_slot_clear_block(&blk2, WIFI_CRC_ARC);
    assert(!wifi_slot_extract_profile(&blk2, &out));
}

static void test_profiles_v4_json_and_5ghz(void) {
    assert(profiles_ssid_looks_5ghz((const uint8_t *)"Home_5G", 7));
    assert(profiles_ssid_looks_5ghz((const uint8_t *)"Office-5GHz", 11));
    assert(profiles_ssid_looks_5ghz((const uint8_t *)"5G_Guest", 8));
    assert(!profiles_ssid_looks_5ghz((const uint8_t *)"Room25GHzTest", 13) == false); /* contains 5GHz */
    assert(!profiles_ssid_looks_5ghz((const uint8_t *)"Home_2.4G", 9));
    assert(!profiles_ssid_looks_5ghz((const uint8_t *)"A5G123", 6));

    /* v4 profiles.json round-trip with WPS pmk_hex */
    WifiProfileList list, loaded;
    profiles_list_init(&list);
    profiles_list_init(&loaded);

    WifiProfile wps;
    profiles_init_default(&wps);
    memcpy(wps.ssid, "WPS_Router", 11);
    wps.ssid_len = 10;
    wps.security = WIFI_SEC_WPA2_PSK_AES;
    wps.has_pmk  = true;
    for (int i = 0; i < 32; i++) wps.pmk[i] = (uint8_t)(0xA0 + i);
    assert(profiles_list_add(&list, &wps));

    const char *tmp_path = "/tmp/test_wifi_profiles_v4.json";
    char err[64] = {0};
    assert(profiles_save_file(&list, tmp_path, err, sizeof(err)));
    assert(profiles_load_file(&loaded, tmp_path, err, sizeof(err)));
    assert(loaded.count == 1);
    assert(loaded.items[0].has_pmk);
    assert(memcmp(loaded.items[0].pmk, wps.pmk, 32) == 0);
    remove(tmp_path);

    profiles_list_free(&list);
    profiles_list_free(&loaded);

    /* Proxy presets JSON round-trip */
    ProxyPresetList plist, ploaded;
    proxy_list_init(&plist);
    proxy_list_init(&ploaded);
    const char *tmp_proxy = "/tmp/test_wifi_proxy.json";
    remove(tmp_proxy);
    assert(proxy_presets_load_file(&plist, tmp_proxy, true, err, sizeof(err)));
    assert(plist.count >= 2);
    assert(proxy_presets_load_file(&ploaded, tmp_proxy, false, err, sizeof(err)));
    assert(ploaded.count == plist.count);
    remove(tmp_proxy);

    proxy_list_free(&plist);
    proxy_list_free(&ploaded);
}

static void verify_qr_roundtrip_text(const char *text) {
    QrMatrix qr;
    assert(qr_encode_utf8(text, &qr));
    assert(qr.version >= 1 && qr.version <= QR_MAX_VERSION);

    int scale = 4, quiet = 4;
    int img_sz = (qr.size + quiet * 2) * scale;
    struct quirc *q = quirc_new();
    assert(q != NULL);
    assert(quirc_resize(q, img_sz, img_sz) == 0);

    uint8_t *buf = quirc_begin(q, NULL, NULL);
    memset(buf, 255, (size_t)(img_sz * img_sz));
    for (int y = 0; y < qr.size; y++) {
        for (int x = 0; x < qr.size; x++) {
            if (qr_get_module(&qr, x, y)) {
                for (int dy = 0; dy < scale; dy++) {
                    for (int dx = 0; dx < scale; dx++) {
                        int px = (x + quiet) * scale + dx;
                        int py = (y + quiet) * scale + dy;
                        buf[py * img_sz + px] = 0;
                    }
                }
            }
        }
    }
    quirc_end(q);

    assert(quirc_count(q) == 1);
    struct quirc_code code;
    struct quirc_data data;
    quirc_extract(q, 0, &code);
    assert(quirc_decode(&code, &data) == QUIRC_SUCCESS);
    assert((size_t)data.payload_len == strlen(text));
    assert(memcmp(data.payload, text, (size_t)data.payload_len) == 0);
    quirc_destroy(q);
}

static void test_qr_wifi_encode_decode(void) {
    verify_qr_roundtrip_text("http://192.168.1.50:8080/");
    verify_qr_roundtrip_text("WIFI:T:nopass;S:OpenGuest;;");

    /* Stress V9 & V10 (version info bits & multi-block RS interleaving) */
    char long160[161];
    memset(long160, 'A', 160);
    long160[160] = '\0';
    verify_qr_roundtrip_text(long160);

    char long240[241];
    memset(long240, 'B', 240);
    long240[240] = '\0';
    verify_qr_roundtrip_text(long240);

    /* UTF-8 SSID + ZXing special characters escape/unescape round-trip */
    WifiProfile p, p2;
    profiles_init_default(&p);
    const char *ssid = "\xE5\xAE\xA2\xE5\x8E\x85;Wi:Fi\\1"; /* 客厅;Wi:Fi\1 */
    memcpy(p.ssid, ssid, strlen(ssid) + 1);
    p.ssid_len = (uint8_t)strlen(ssid);
    p.security = WIFI_SEC_WPA2_PSK_AES;
    snprintf(p.password, sizeof(p.password), "p@ss;w:o,r\"d\\99");

    char qr_str[256];
    assert(qr_wifi_format(&p, qr_str, sizeof(qr_str)));
    verify_qr_roundtrip_text(qr_str);
    assert(qr_wifi_parse(qr_str, &p2));
    assert(p2.ssid_len == p.ssid_len && memcmp(p2.ssid, p.ssid, p.ssid_len) == 0);
    assert(strcmp(p2.password, p.password) == 0);
    assert(p2.security == WIFI_SEC_WPA2_PSK_AES);

    /* WPS PMK-only profile cannot be formatted as plaintext Wi-Fi QR */
    WifiProfile wps = p;
    wps.password[0] = '\0';
    wps.has_pmk     = true;
    assert(!qr_wifi_format(&wps, qr_str, sizeof(qr_str)));

    /* Malformed payloads must be rejected cleanly */
    assert(!qr_wifi_parse("https://example.com", &p2));
    assert(!qr_wifi_parse("WIFI:T:WPA;S:NoPass;;", &p2));
}

static void test_i18n_and_error_hints(void) {
    static const char *const k_langs[4] = { "en", "zh-CN", "zh-TW", "ja" };
    for (int i = 0; i < 4; i++) {
        assert(ctr_i18n_set_by_code(k_langs[i]));
        const char *h1 = net_explain_error(-1, 31099U, 0);
        const char *h2 = net_explain_error(-1, 31102U, 0);
        const char *h3 = net_explain_error(-1, 32001U, 0);
        const char *h4 = net_explain_error(-11, 0, 0);
        assert(h1 && h1[0] != '\0');
        assert(h2 && h2[0] != '\0');
        assert(h3 && h3[0] != '\0');
        assert(h4 && h4[0] != '\0');
    }
    assert(net_explain_error(0, 0, 0) == NULL);
}

int main(void) {
    ctr_i18n_init(&g_app_i18n_table, NULL);
    ctr_i18n_set_by_code("en");

    RUN_TEST(test_struct_layout_and_crc);
    RUN_TEST(test_pbkdf2_rfc6070_and_utf8_pmk);
    RUN_TEST(test_slot_apply_extract_and_wps_pmk);
    RUN_TEST(test_profiles_v4_json_and_5ghz);
    RUN_TEST(test_qr_wifi_encode_decode);
    RUN_TEST(test_i18n_and_error_hints);

    printf("[OK] All %d host unit test suites passed!\n", s_tests_passed);
    return 0;
}
