#ifndef PBKDF2_H
#define PBKDF2_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define SHA1_DIGEST_SIZE 20
#define SHA1_BLOCK_SIZE  64
#define WPA_PMK_SIZE     32
#define WPA_PBKDF2_ITERS 4096

typedef struct {
    uint32_t state[5];
    uint64_t bitcount;
    uint8_t  buffer[SHA1_BLOCK_SIZE];
    size_t   buf_len;
} Sha1Ctx;

void sha1_init(Sha1Ctx *ctx);
void sha1_update(Sha1Ctx *ctx, const uint8_t *data, size_t len);
void sha1_final(Sha1Ctx *ctx, uint8_t digest[SHA1_DIGEST_SIZE]);

void hmac_sha1(const uint8_t *key, size_t key_len,
               const uint8_t *msg, size_t msg_len,
               uint8_t mac[SHA1_DIGEST_SIZE]);

/**
 * Standard RFC 2898 PBKDF2-HMAC-SHA1 key derivation.
 *
 * @param password   Passphrase bytes
 * @param pass_len   Passphrase length in bytes
 * @param salt       Salt bytes (raw UTF-8 SSID bytes for WPA/WPA2)
 * @param salt_len   Salt length in bytes
 * @param iterations Iteration count (4096 for WPA/WPA2-PSK)
 * @param dk         Output derived key buffer
 * @param dk_len     Desired derived key length in bytes (32 for PMK)
 */
void pbkdf2_hmac_sha1(const uint8_t *password, size_t pass_len,
                      const uint8_t *salt, size_t salt_len,
                      uint32_t iterations,
                      uint8_t *dk, size_t dk_len);

/**
 * Derive 32-byte WPA/WPA2 Pairwise Master Key (PMK).
 * - If pass_len == 64 and all characters are valid hex digits, decodes
 *   directly into the 32-byte PMK per IEEE 802.11i raw PSK rules.
 * - Otherwise computes PBKDF2-HMAC-SHA1(passphrase, ssid, 4096, 32).
 *
 * @return true on success, false on invalid arguments.
 */
bool wifi_derive_pmk(const uint8_t *passphrase, size_t pass_len,
                     const uint8_t *ssid, size_t ssid_len,
                     uint8_t out_pmk[WPA_PMK_SIZE]);

#endif /* PBKDF2_H */
