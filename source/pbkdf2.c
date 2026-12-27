#include "pbkdf2.h"
#include <string.h>

static inline uint32_t rol32(uint32_t x, unsigned int n) {
    return (x << n) | (x >> (32U - n));
}

static inline uint32_t load_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |
           ((uint32_t)p[3]);
}

static inline void store_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)(v);
}

static void secure_zero(void *ptr, size_t len) {
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    while (len--) {
        *p++ = 0;
    }
}

static void sha1_transform(uint32_t state[5], const uint8_t block[SHA1_BLOCK_SIZE]) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++) {
        w[i] = load_be32(block + i * 4);
    }
    for (int i = 16; i < 80; i++) {
        w[i] = rol32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }

    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];

    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20) {
            f = (b & c) | ((~b) & d);
            k = 0x5A827999U;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1U;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCU;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6U;
        }

        uint32_t temp = rol32(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rol32(b, 30);
        b = a;
        a = temp;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;

    secure_zero(w, sizeof(w));
}

void sha1_init(Sha1Ctx *ctx) {
    ctx->state[0] = 0x67452301U;
    ctx->state[1] = 0xEFCDAB89U;
    ctx->state[2] = 0x98BADCFEU;
    ctx->state[3] = 0x10325476U;
    ctx->state[4] = 0xC3D2E1F0U;
    ctx->bitcount = 0;
    ctx->buf_len  = 0;
}

void sha1_update(Sha1Ctx *ctx, const uint8_t *data, size_t len) {
    if (!data || len == 0) return;

    ctx->bitcount += (uint64_t)len * 8ULL;

    if (ctx->buf_len > 0) {
        size_t need = SHA1_BLOCK_SIZE - ctx->buf_len;
        if (len < need) {
            memcpy(ctx->buffer + ctx->buf_len, data, len);
            ctx->buf_len += len;
            return;
        }
        memcpy(ctx->buffer + ctx->buf_len, data, need);
        sha1_transform(ctx->state, ctx->buffer);
        data += need;
        len  -= need;
        ctx->buf_len = 0;
    }

    while (len >= SHA1_BLOCK_SIZE) {
        sha1_transform(ctx->state, data);
        data += SHA1_BLOCK_SIZE;
        len  -= SHA1_BLOCK_SIZE;
    }

    if (len > 0) {
        memcpy(ctx->buffer, data, len);
        ctx->buf_len = len;
    }
}

void sha1_final(Sha1Ctx *ctx, uint8_t digest[SHA1_DIGEST_SIZE]) {
    uint64_t total_bits = ctx->bitcount;

    ctx->buffer[ctx->buf_len++] = 0x80U;
    if (ctx->buf_len > 56) {
        memset(ctx->buffer + ctx->buf_len, 0, SHA1_BLOCK_SIZE - ctx->buf_len);
        sha1_transform(ctx->state, ctx->buffer);
        ctx->buf_len = 0;
    }
    memset(ctx->buffer + ctx->buf_len, 0, 56 - ctx->buf_len);

    store_be32(ctx->buffer + 56, (uint32_t)(total_bits >> 32));
    store_be32(ctx->buffer + 60, (uint32_t)(total_bits & 0xFFFFFFFFULL));
    sha1_transform(ctx->state, ctx->buffer);

    for (int i = 0; i < 5; i++) {
        store_be32(digest + i * 4, ctx->state[i]);
    }
    secure_zero(ctx, sizeof(*ctx));
}

typedef struct {
    Sha1Ctx inner_base;
    Sha1Ctx outer_base;
} HmacSha1Precomp;

static void hmac_sha1_precomp(HmacSha1Precomp *pre, const uint8_t *key, size_t key_len) {
    uint8_t key_block[SHA1_BLOCK_SIZE];
    uint8_t pad[SHA1_BLOCK_SIZE];
    memset(key_block, 0, sizeof(key_block));

    if (key_len > SHA1_BLOCK_SIZE) {
        Sha1Ctx kctx;
        sha1_init(&kctx);
        sha1_update(&kctx, key, key_len);
        sha1_final(&kctx, key_block);
    } else if (key_len > 0) {
        memcpy(key_block, key, key_len);
    }

    for (size_t i = 0; i < SHA1_BLOCK_SIZE; i++) {
        pad[i] = (uint8_t)(key_block[i] ^ 0x36U);
    }
    sha1_init(&pre->inner_base);
    sha1_update(&pre->inner_base, pad, SHA1_BLOCK_SIZE);

    for (size_t i = 0; i < SHA1_BLOCK_SIZE; i++) {
        pad[i] = (uint8_t)(key_block[i] ^ 0x5CU);
    }
    sha1_init(&pre->outer_base);
    sha1_update(&pre->outer_base, pad, SHA1_BLOCK_SIZE);

    secure_zero(key_block, sizeof(key_block));
    secure_zero(pad, sizeof(pad));
}

static void hmac_sha1_run_parts(const HmacSha1Precomp *pre,
                                const uint8_t *msg1, size_t len1,
                                const uint8_t *msg2, size_t len2,
                                uint8_t mac[SHA1_DIGEST_SIZE]) {
    uint8_t inner_hash[SHA1_DIGEST_SIZE];
    Sha1Ctx ctx = pre->inner_base;
    if (msg1 && len1 > 0) sha1_update(&ctx, msg1, len1);
    if (msg2 && len2 > 0) sha1_update(&ctx, msg2, len2);
    sha1_final(&ctx, inner_hash);

    ctx = pre->outer_base;
    sha1_update(&ctx, inner_hash, SHA1_DIGEST_SIZE);
    sha1_final(&ctx, mac);

    secure_zero(inner_hash, sizeof(inner_hash));
}

void hmac_sha1(const uint8_t *key, size_t key_len,
               const uint8_t *msg, size_t msg_len,
               uint8_t mac[SHA1_DIGEST_SIZE]) {
    HmacSha1Precomp pre;
    hmac_sha1_precomp(&pre, key, key_len);
    hmac_sha1_run_parts(&pre, msg, msg_len, NULL, 0, mac);
    secure_zero(&pre, sizeof(pre));
}

void pbkdf2_hmac_sha1(const uint8_t *password, size_t pass_len,
                      const uint8_t *salt, size_t salt_len,
                      uint32_t iterations,
                      uint8_t *dk, size_t dk_len) {
    if (!dk || dk_len == 0 || iterations == 0) return;

    /* Precompute inner/outer HMAC key blocks once to keep 4096 iters fast on ARM11. */
    HmacSha1Precomp pre;
    hmac_sha1_precomp(&pre, password, pass_len);

    uint8_t u[SHA1_DIGEST_SIZE];
    uint8_t t[SHA1_DIGEST_SIZE];
    uint8_t block_idx_be[4];

    size_t offset = 0;
    uint32_t block_num = 1;

    while (offset < dk_len) {
        store_be32(block_idx_be, block_num);

        /* U_1 = PRF(Password, Salt || INT_32_BE(i)) */
        hmac_sha1_run_parts(&pre, salt, salt_len, block_idx_be, 4, u);
        memcpy(t, u, SHA1_DIGEST_SIZE);

        /* U_2 .. U_c */
        for (uint32_t iter = 1; iter < iterations; iter++) {
            hmac_sha1_run_parts(&pre, u, SHA1_DIGEST_SIZE, NULL, 0, u);
            for (size_t j = 0; j < SHA1_DIGEST_SIZE; j++) {
                t[j] ^= u[j];
            }
        }

        size_t copy_len = dk_len - offset;
        if (copy_len > SHA1_DIGEST_SIZE) copy_len = SHA1_DIGEST_SIZE;
        memcpy(dk + offset, t, copy_len);

        offset += copy_len;
        block_num++;
    }

    secure_zero(u, sizeof(u));
    secure_zero(t, sizeof(t));
    secure_zero(&pre, sizeof(pre));
}

static int hex_nibble(uint8_t c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool wifi_derive_pmk(const uint8_t *passphrase, size_t pass_len,
                     const uint8_t *ssid, size_t ssid_len,
                     uint8_t out_pmk[WPA_PMK_SIZE]) {
    if (!passphrase || !ssid || !out_pmk) return false;
    if (ssid_len == 0 || ssid_len > 32) return false;
    if (pass_len == 0 || pass_len > 64) return false;

    /* IEEE 802.11i: a 64-char hex string represents a raw 256-bit PSK directly. */
    if (pass_len == 64) {
        bool all_hex = true;
        uint8_t raw[WPA_PMK_SIZE];
        for (size_t i = 0; i < WPA_PMK_SIZE; i++) {
            int hi = hex_nibble(passphrase[i * 2]);
            int lo = hex_nibble(passphrase[i * 2 + 1]);
            if (hi < 0 || lo < 0) {
                all_hex = false;
                break;
            }
            raw[i] = (uint8_t)((hi << 4) | lo);
        }
        if (all_hex) {
            memcpy(out_pmk, raw, WPA_PMK_SIZE);
            secure_zero(raw, sizeof(raw));
            return true;
        }
    }

    pbkdf2_hmac_sha1(passphrase, pass_len, ssid, ssid_len,
                     WPA_PBKDF2_ITERS, out_pmk, WPA_PMK_SIZE);
    return true;
}
