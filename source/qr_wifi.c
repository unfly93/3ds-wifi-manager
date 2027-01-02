#include "qr_wifi.h"
#include <stdio.h>
#include <string.h>

/* ============================================================================
 * Compact Self-Contained ISO/IEC 18004 QR Code Encoder (Versions 1..10, Byte Mode)
 * Uses ECC-M when payload fits (<= 213 bytes), otherwise falls back to ECC-L (<= 271 bytes).
 * ============================================================================ */

typedef struct {
    uint16_t total_codewords;
    uint16_t ec_per_block;
    uint8_t  g1_blocks;
    uint8_t  g1_data;
    uint8_t  g2_blocks;
    uint8_t  g2_data;
} QrSpec;

/* Format indicator bits for ECC levels: L = 01 (1), M = 00 (0) */
static const QrSpec k_spec_m[QR_MAX_VERSION] = {
    /* V1  */ {  26, 10, 1, 16, 0,  0 },
    /* V2  */ {  44, 16, 1, 28, 0,  0 },
    /* V3  */ {  70, 26, 1, 44, 0,  0 },
    /* V4  */ { 100, 18, 2, 32, 0,  0 },
    /* V5  */ { 134, 24, 2, 43, 0,  0 },
    /* V6  */ { 172, 16, 4, 27, 0,  0 },
    /* V7  */ { 196, 18, 4, 31, 0,  0 },
    /* V8  */ { 242, 22, 2, 38, 2, 39 },
    /* V9  */ { 292, 22, 3, 36, 2, 37 },
    /* V10 */ { 346, 26, 4, 43, 1, 44 }
};

static const QrSpec k_spec_l[QR_MAX_VERSION] = {
    /* V1  */ {  26,  7, 1, 19, 0,  0 },
    /* V2  */ {  44, 10, 1, 34, 0,  0 },
    /* V3  */ {  70, 15, 1, 55, 0,  0 },
    /* V4  */ { 100, 20, 1, 80, 0,  0 },
    /* V5  */ { 134, 26, 1,108, 0,  0 },
    /* V6  */ { 172, 18, 2, 68, 0,  0 },
    /* V7  */ { 196, 20, 2, 78, 0,  0 },
    /* V8  */ { 242, 24, 2, 97, 0,  0 },
    /* V9  */ { 292, 30, 2,116, 0,  0 },
    /* V10 */ { 346, 18, 2, 68, 2, 69 }
};

/* Alignment pattern center coordinates for Versions 1..10 (0 = terminator) */
static const uint8_t k_align[QR_MAX_VERSION][3] = {
    { 0,  0,  0 }, /* V1 */
    { 6, 18,  0 }, /* V2 */
    { 6, 22,  0 }, /* V3 */
    { 6, 26,  0 }, /* V4 */
    { 6, 30,  0 }, /* V5 */
    { 6, 34,  0 }, /* V6 */
    { 6, 22, 38 }, /* V7 */
    { 6, 24, 42 }, /* V8 */
    { 6, 26, 46 }, /* V9 */
    { 6, 28, 50 }  /* V10 */
};

/* GF(256) multiplication with primitive polynomial 0x11D */
static uint8_t gf_mul(uint8_t a, uint8_t b) {
    uint8_t p = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1U) p ^= a;
        bool hi = (a & 0x80U) != 0;
        a = (uint8_t)(a << 1);
        if (hi) a ^= 0x1DU;
        b >>= 1;
    }
    return p;
}

static void rs_compute_divisor(int degree, uint8_t *div) {
    memset(div, 0, (size_t)degree);
    div[degree - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; i++) {
        for (int j = 0; j < degree; j++) {
            div[j] = gf_mul(div[j], root);
            if (j + 1 < degree) {
                div[j] ^= div[j + 1];
            }
        }
        root = gf_mul(root, 0x02);
    }
}

static void rs_compute_remainder(const uint8_t *data, int data_len,
                                 const uint8_t *div, int degree,
                                 uint8_t *rem) {
    memset(rem, 0, (size_t)degree);
    for (int i = 0; i < data_len; i++) {
        uint8_t factor = (uint8_t)(data[i] ^ rem[0]);
        memmove(rem, rem + 1, (size_t)(degree - 1));
        rem[degree - 1] = 0;
        for (int j = 0; j < degree; j++) {
            rem[j] ^= gf_mul(div[j], factor);
        }
    }
}

static void append_bits(uint8_t *buf, int *bit_len, uint32_t val, int nbits) {
    for (int i = nbits - 1; i >= 0; i--) {
        int pos = (*bit_len)++;
        if ((val >> i) & 1U) {
            buf[pos >> 3] |= (uint8_t)(1U << (7 - (pos & 7)));
        }
    }
}

static void set_func(uint8_t *mod, uint8_t *is_func, int sz, int x, int y, bool dark) {
    if (x < 0 || y < 0 || x >= sz || y >= sz) return;
    mod[y * sz + x]     = dark ? 1 : 0;
    is_func[y * sz + x] = 1;
}

static void draw_finder(uint8_t *mod, uint8_t *is_func, int sz, int cx, int cy) {
    for (int dy = -4; dy <= 4; dy++) {
        for (int dx = -4; dx <= 4; dx++) {
            int adx = dx < 0 ? -dx : dx;
            int ady = dy < 0 ? -dy : dy;
            int dist = adx > ady ? adx : ady;
            bool dark = (dist != 2 && dist != 4);
            set_func(mod, is_func, sz, cx + dx, cy + dy, dark);
        }
    }
}

static void draw_alignment(uint8_t *mod, uint8_t *is_func, int sz, int cx, int cy) {
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            int adx = dx < 0 ? -dx : dx;
            int ady = dy < 0 ? -dy : dy;
            int dist = adx > ady ? adx : ady;
            set_func(mod, is_func, sz, cx + dx, cy + dy, dist != 1);
        }
    }
}

static void draw_format_bits(uint8_t *mod, uint8_t *is_func, int sz, int ecc_fmt_bits, int mask) {
    uint32_t data = (uint32_t)((ecc_fmt_bits << 3) | (mask & 7));
    uint32_t rem  = data;
    for (int i = 0; i < 10; i++) {
        rem = (rem << 1) ^ ((rem >> 9) * 0x537U);
    }
    uint32_t bits = ((data << 10) | rem) ^ 0x5412U;

    /* Copy 1 around top-left finder */
    for (int i = 0; i <= 5; i++) set_func(mod, is_func, sz, 8, i, ((bits >> i) & 1U) != 0);
    set_func(mod, is_func, sz, 8, 7, ((bits >> 6) & 1U) != 0);
    set_func(mod, is_func, sz, 8, 8, ((bits >> 7) & 1U) != 0);
    set_func(mod, is_func, sz, 7, 8, ((bits >> 8) & 1U) != 0);
    for (int i = 9; i < 15; i++) set_func(mod, is_func, sz, 14 - i, 8, ((bits >> i) & 1U) != 0);

    /* Copy 2 around bottom-left and top-right finders */
    for (int i = 0; i < 8; i++) set_func(mod, is_func, sz, sz - 1 - i, 8, ((bits >> i) & 1U) != 0);
    for (int i = 8; i < 15; i++) set_func(mod, is_func, sz, 8, sz - 15 + i, ((bits >> i) & 1U) != 0);
    set_func(mod, is_func, sz, 8, sz - 8, true); /* Always-dark module */
}

static void draw_version_bits(uint8_t *mod, uint8_t *is_func, int sz, int version) {
    if (version < 7) return;
    uint32_t rem = (uint32_t)version;
    for (int i = 0; i < 12; i++) {
        rem = (rem << 1) ^ ((rem >> 11) * 0x1F25U);
    }
    uint32_t bits = ((uint32_t)version << 12) | rem;
    for (int i = 0; i < 18; i++) {
        bool dark = ((bits >> i) & 1U) != 0;
        int a = sz - 11 + (i % 3);
        int b = i / 3;
        set_func(mod, is_func, sz, a, b, dark);
        set_func(mod, is_func, sz, b, a, dark);
    }
}

static void draw_function_patterns(uint8_t *mod, uint8_t *is_func, int version, int sz) {
    memset(mod, 0, (size_t)(sz * sz));
    memset(is_func, 0, (size_t)(sz * sz));

    /* Timing patterns */
    for (int i = 0; i < sz; i++) {
        set_func(mod, is_func, sz, 6, i, (i % 2) == 0);
        set_func(mod, is_func, sz, i, 6, (i % 2) == 0);
    }

    /* Three finder patterns */
    draw_finder(mod, is_func, sz, 3, 3);
    draw_finder(mod, is_func, sz, sz - 4, 3);
    draw_finder(mod, is_func, sz, 3, sz - 4);

    /* Alignment patterns */
    const uint8_t *ap = k_align[version - 1];
    int n_ap = 0;
    while (n_ap < 3 && ap[n_ap] != 0) n_ap++;
    for (int i = 0; i < n_ap; i++) {
        for (int j = 0; j < n_ap; j++) {
            if ((i == 0 && j == 0) ||
                (i == 0 && j == n_ap - 1) ||
                (i == n_ap - 1 && j == 0)) {
                continue;
            }
            draw_alignment(mod, is_func, sz, ap[i], ap[j]);
        }
    }

    /* Reserve format & version areas */
    draw_format_bits(mod, is_func, sz, 0, 0);
    draw_version_bits(mod, is_func, sz, version);
}

static void place_codewords(uint8_t *mod, const uint8_t *is_func, int sz,
                            const uint8_t *cw, int cw_len) {
    int bit_idx = 0;
    int total_bits = cw_len * 8;
    for (int right = sz - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        bool upward = (((right + 1) & 2) == 0);
        for (int vert = 0; vert < sz; vert++) {
            int y = upward ? (sz - 1 - vert) : vert;
            for (int j = 0; j < 2; j++) {
                int x = right - j;
                if (!is_func[y * sz + x]) {
                    bool dark = false;
                    if (bit_idx < total_bits) {
                        dark = ((cw[bit_idx >> 3] >> (7 - (bit_idx & 7))) & 1U) != 0;
                    }
                    mod[y * sz + x] = dark ? 1 : 0;
                    bit_idx++;
                }
            }
        }
    }
}

static bool mask_bit(int mask, int x, int y) {
    switch (mask) {
        case 0: return ((x + y) % 2) == 0;
        case 1: return (y % 2) == 0;
        case 2: return (x % 3) == 0;
        case 3: return ((x + y) % 3) == 0;
        case 4: return (((y / 2) + (x / 3)) % 2) == 0;
        case 5: return ((x * y) % 2 + (x * y) % 3) == 0;
        case 6: return ((((x * y) % 2) + ((x * y) % 3)) % 2) == 0;
        case 7: return ((((x + y) % 2) + ((x * y) % 3)) % 2) == 0;
        default: return false;
    }
}

static void apply_mask(uint8_t *mod, const uint8_t *is_func, int sz, int mask) {
    for (int y = 0; y < sz; y++) {
        for (int x = 0; x < sz; x++) {
            if (!is_func[y * sz + x] && mask_bit(mask, x, y)) {
                mod[y * sz + x] ^= 1;
            }
        }
    }
}

static int calc_penalty(const uint8_t *mod, int sz) {
    int pen = 0;

    /* Rule 1: adjacent modules in row/col in same color */
    for (int y = 0; y < sz; y++) {
        int run = 1;
        for (int x = 1; x < sz; x++) {
            if (mod[y * sz + x] == mod[y * sz + x - 1]) {
                run++;
                if (run == 5) pen += 3;
                else if (run > 5) pen += 1;
            } else {
                run = 1;
            }
        }
    }
    for (int x = 0; x < sz; x++) {
        int run = 1;
        for (int y = 1; y < sz; y++) {
            if (mod[y * sz + x] == mod[(y - 1) * sz + x]) {
                run++;
                if (run == 5) pen += 3;
                else if (run > 5) pen += 1;
            } else {
                run = 1;
            }
        }
    }

    /* Rule 2: 2x2 blocks of same color */
    for (int y = 0; y + 1 < sz; y++) {
        for (int x = 0; x + 1 < sz; x++) {
            uint8_t c = mod[y * sz + x];
            if (c == mod[y * sz + x + 1] &&
                c == mod[(y + 1) * sz + x] &&
                c == mod[(y + 1) * sz + x + 1]) {
                pen += 3;
            }
        }
    }

    /* Rule 3: finder-like 1:1:3:1:1 patterns */
    static const uint8_t p1[11] = { 1,0,1,1,1,0,1,0,0,0,0 };
    static const uint8_t p2[11] = { 0,0,0,0,1,0,1,1,1,0,1 };
    for (int y = 0; y < sz; y++) {
        for (int x = 0; x + 10 < sz; x++) {
            if (memcmp(&mod[y * sz + x], p1, 11) == 0 ||
                memcmp(&mod[y * sz + x], p2, 11) == 0) {
                pen += 40;
            }
        }
    }
    for (int x = 0; x < sz; x++) {
        for (int y = 0; y + 10 < sz; y++) {
            bool m1 = true, m2 = true;
            for (int k = 0; k < 11; k++) {
                uint8_t v = mod[(y + k) * sz + x];
                if (v != p1[k]) m1 = false;
                if (v != p2[k]) m2 = false;
            }
            if (m1 || m2) pen += 40;
        }
    }

    /* Rule 4: dark module balance */
    int dark = 0;
    int total = sz * sz;
    for (int i = 0; i < total; i++) dark += mod[i];
    int k = (dark * 20 - total * 10);
    if (k < 0) k = -k;
    pen += (k / total) * 10;
    return pen;
}

bool qr_encode_utf8(const char *text, QrMatrix *out) {
    if (!text || !out) return false;
    size_t len = strlen(text);
    if (len == 0) return false;

    /* Choose smallest version in ECC-M; fall back to ECC-L if payload > V10-M capacity */
    int version = 0;
    int ecc_fmt_bits = 0; /* 0 = M, 1 = L */
    const QrSpec *spec = NULL;

    for (int pass = 0; pass < 2 && version == 0; pass++) {
        const QrSpec *tbl = (pass == 0) ? k_spec_m : k_spec_l;
        for (int v = 1; v <= QR_MAX_VERSION; v++) {
            const QrSpec *s = &tbl[v - 1];
            int data_cap = (int)s->g1_blocks * (int)s->g1_data + (int)s->g2_blocks * (int)s->g2_data;
            int cc_bits  = (v <= 9) ? 8 : 16;
            int need_bits = 4 + cc_bits + (int)len * 8;
            if (need_bits <= data_cap * 8) {
                version      = v;
                ecc_fmt_bits = pass; /* 0=M, 1=L */
                spec         = s;
                break;
            }
        }
    }
    if (version == 0 || !spec) return false;

    int data_cap = (int)spec->g1_blocks * (int)spec->g1_data + (int)spec->g2_blocks * (int)spec->g2_data;
    uint8_t data_cw[352];
    memset(data_cw, 0, sizeof(data_cw));

    int bit_len = 0;
    append_bits(data_cw, &bit_len, 0x4U, 4); /* Byte mode */
    append_bits(data_cw, &bit_len, (uint32_t)len, (version <= 9) ? 8 : 16);
    for (size_t i = 0; i < len; i++) {
        append_bits(data_cw, &bit_len, (uint8_t)text[i], 8);
    }

    int rem_bits = data_cap * 8 - bit_len;
    int term = rem_bits < 4 ? rem_bits : 4;
    append_bits(data_cw, &bit_len, 0, term);
    if ((bit_len & 7) != 0) {
        append_bits(data_cw, &bit_len, 0, 8 - (bit_len & 7));
    }
    int byte_pos = bit_len >> 3;
    uint8_t pad = 0xEC;
    while (byte_pos < data_cap) {
        data_cw[byte_pos++] = pad;
        pad = (pad == 0xEC) ? 0x11 : 0xEC;
    }

    /* Split into RS blocks, compute ECC, and interleave */
    int num_blocks = (int)spec->g1_blocks + (int)spec->g2_blocks;
    int ec_len     = (int)spec->ec_per_block;
    uint8_t rs_div[32];
    rs_compute_divisor(ec_len, rs_div);

    const uint8_t *blk_data[8];
    int blk_len[8];
    uint8_t blk_ecc[8][32];
    int off = 0;
    for (int b = 0; b < num_blocks; b++) {
        int bl = (b < (int)spec->g1_blocks) ? (int)spec->g1_data : (int)spec->g2_data;
        blk_data[b] = data_cw + off;
        blk_len[b]  = bl;
        rs_compute_remainder(blk_data[b], bl, rs_div, ec_len, blk_ecc[b]);
        off += bl;
    }

    uint8_t final_cw[360];
    int fpos = 0;
    int max_bl = (spec->g2_blocks > 0) ? (int)spec->g2_data : (int)spec->g1_data;
    for (int i = 0; i < max_bl; i++) {
        for (int b = 0; b < num_blocks; b++) {
            if (i < blk_len[b]) final_cw[fpos++] = blk_data[b][i];
        }
    }
    for (int i = 0; i < ec_len; i++) {
        for (int b = 0; b < num_blocks; b++) {
            final_cw[fpos++] = blk_ecc[b][i];
        }
    }

    int sz = 17 + 4 * version;
    /* Keep large scratch matrices off the stack for 32 KB System Applet (Pocklet) safety */
    static uint8_t base_mod[QR_MAX_SIZE * QR_MAX_SIZE];
    static uint8_t is_func[QR_MAX_SIZE * QR_MAX_SIZE];
    draw_function_patterns(base_mod, is_func, version, sz);
    place_codewords(base_mod, is_func, sz, final_cw, fpos);

    int best_mask = 0;
    int best_pen  = 0x7FFFFFFF;
    static uint8_t best_mod[QR_MAX_SIZE * QR_MAX_SIZE];
    static uint8_t cand_mod[QR_MAX_SIZE * QR_MAX_SIZE];

    for (int m = 0; m < 8; m++) {
        memcpy(cand_mod, base_mod, (size_t)(sz * sz));
        apply_mask(cand_mod, is_func, sz, m);
        draw_format_bits(cand_mod, is_func, sz, ecc_fmt_bits, m);
        int pen = calc_penalty(cand_mod, sz);
        if (pen < best_pen) {
            best_pen  = pen;
            best_mask = m;
            memcpy(best_mod, cand_mod, (size_t)(sz * sz));
        }
    }
    (void)best_mask;

    out->version = version;
    out->size    = sz;
    memcpy(out->modules, best_mod, (size_t)(sz * sz));
    return true;
}

/* ============================================================================
 * ZXing Standard Wi-Fi QR Code Format Parser & Formatter
 *   Format: WIFI:T:<WPA|WEP|nopass>;S:<ssid>;P:<pass>;H:<true|false>;;
 *   Escaped special characters: \ ; , " :
 * ============================================================================ */

static char to_upper_ascii(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

static bool has_wifi_prefix(const char *s) {
    if (!s) return false;
    return to_upper_ascii(s[0]) == 'W' &&
           to_upper_ascii(s[1]) == 'I' &&
           to_upper_ascii(s[2]) == 'F' &&
           to_upper_ascii(s[3]) == 'I' &&
           s[4] == ':';
}

static bool streq_ci_ascii(const char *a, const char *b) {
    while (*a && *b) {
        if (to_upper_ascii(*a) != to_upper_ascii(*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

bool qr_wifi_parse(const char *payload, WifiProfile *out_profile) {
    if (!payload || !out_profile) return false;
    while (*payload == ' ' || *payload == '\r' || *payload == '\n' || *payload == '\t') {
        payload++;
    }
    if (!has_wifi_prefix(payload)) return false;

    WifiProfile p;
    profiles_init_default(&p);

    char sec_str[32] = {0};
    char ssid_raw[128] = {0};
    char pass_raw[128] = {0};
    bool has_sec  = false;
    bool has_ssid = false;

    const char *cur = payload + 5;
    while (*cur) {
        if (*cur == ';') {
            cur++;
            continue;
        }
        /* Read key up to ':' */
        const char *kstart = cur;
        while (*cur && *cur != ':' && *cur != ';') cur++;
        if (*cur != ':') {
            if (*cur == ';') cur++;
            continue;
        }
        size_t klen = (size_t)(cur - kstart);
        cur++; /* skip ':' */

        /* Read value up to unescaped ';' */
        char val[128];
        size_t vpos = 0;
        while (*cur && *cur != ';') {
            if (*cur == '\\' && cur[1] != '\0') {
                cur++;
            }
            if (vpos + 1 < sizeof(val)) {
                val[vpos++] = *cur;
            }
            cur++;
        }
        val[vpos] = '\0';
        if (*cur == ';') cur++;

        if (klen == 1) {
            char key = to_upper_ascii(kstart[0]);
            if (key == 'S') {
                memcpy(ssid_raw, val, sizeof(ssid_raw));
                has_ssid = (val[0] != '\0');
            } else if (key == 'P') {
                memcpy(pass_raw, val, sizeof(pass_raw));
            } else if (key == 'T') {
                snprintf(sec_str, sizeof(sec_str), "%.31s", val);
                has_sec = true;
            }
        }
    }

    if (!has_ssid) return false;
    size_t slen = strlen(ssid_raw);
    if (slen == 0 || slen > WIFI_MAX_SSID_LEN) return false;

    memcpy(p.ssid, ssid_raw, slen);
    p.ssid[slen] = '\0';
    p.ssid_len   = (uint8_t)slen;

    size_t plen = strlen(pass_raw);
    if (plen > WIFI_MAX_PASS_LEN) return false;
    memcpy(p.password, pass_raw, plen + 1);

    if (!has_sec || sec_str[0] == '\0' || streq_ci_ascii(sec_str, "nopass") ||
        streq_ci_ascii(sec_str, "none") || streq_ci_ascii(sec_str, "open")) {
        p.security = (plen == 0) ? WIFI_SEC_OPEN : WIFI_SEC_WPA2_PSK_AES;
        if (p.security == WIFI_SEC_OPEN) p.password[0] = '\0';
    } else if (streq_ci_ascii(sec_str, "WEP")) {
        p.security = wifi_security_from_string("WEP", plen);
    } else if (streq_ci_ascii(sec_str, "WPA") || streq_ci_ascii(sec_str, "WPA2") ||
               streq_ci_ascii(sec_str, "WPA/WPA2") || streq_ci_ascii(sec_str, "WPA2-EAP") ||
               streq_ci_ascii(sec_str, "WPA3") || streq_ci_ascii(sec_str, "SAE")) {
        p.security = WIFI_SEC_WPA2_PSK_AES;
    } else {
        p.security = wifi_security_from_string(sec_str, plen);
    }

    /* Validate WPA/WEP lengths so bad QR payloads fail cleanly */
    if (wifi_security_is_wpa(p.security) && plen < 8) return false;

    *out_profile = p;
    return true;
}

static bool append_escaped(char *out, size_t out_sz, size_t *pos, const char *src) {
    for (; *src; src++) {
        char c = *src;
        bool need_esc = (c == '\\' || c == ';' || c == ',' || c == '"' || c == ':');
        if (need_esc) {
            if (*pos + 2 >= out_sz) return false;
            out[(*pos)++] = '\\';
        } else {
            if (*pos + 1 >= out_sz) return false;
        }
        out[(*pos)++] = c;
    }
    out[*pos] = '\0';
    return true;
}

static bool append_raw(char *out, size_t out_sz, size_t *pos, const char *src) {
    size_t n = strlen(src);
    if (*pos + n >= out_sz) return false;
    memcpy(out + *pos, src, n);
    *pos += n;
    out[*pos] = '\0';
    return true;
}

bool qr_wifi_format(const WifiProfile *profile, char *out, size_t out_sz) {
    if (!profile || !out || out_sz < 16 || profile->ssid_len == 0) return false;

    const char *t_str = "nopass";
    if (wifi_security_is_wpa(profile->security)) {
        if (strlen(profile->password) < 8) return false; /* WPS PMK-only cannot be exported as QR */
        t_str = "WPA";
    } else if (wifi_security_is_wep(profile->security)) {
        if (profile->password[0] == '\0') return false;
        t_str = "WEP";
    }

    size_t pos = 0;
    out[0] = '\0';
    if (!append_raw(out, out_sz, &pos, "WIFI:T:")) return false;
    if (!append_raw(out, out_sz, &pos, t_str)) return false;
    if (!append_raw(out, out_sz, &pos, ";S:")) return false;
    if (!append_escaped(out, out_sz, &pos, (const char *)profile->ssid)) return false;
    if (profile->security != WIFI_SEC_OPEN) {
        if (!append_raw(out, out_sz, &pos, ";P:")) return false;
        if (!append_escaped(out, out_sz, &pos, profile->password)) return false;
    }
    if (!append_raw(out, out_sz, &pos, ";;")) return false;
    return true;
}
