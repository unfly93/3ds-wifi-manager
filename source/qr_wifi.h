#ifndef QR_WIFI_H
#define QR_WIFI_H

#include "profiles.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Supports QR Versions 1..10 (up to 57x57 modules; up to 271 UTF-8 bytes @ ECC-L) */
#define QR_MAX_VERSION 10
#define QR_MAX_SIZE    (17 + 4 * QR_MAX_VERSION) /* 57 */

typedef struct {
    int     version;
    int     size;
    uint8_t modules[QR_MAX_SIZE * QR_MAX_SIZE]; /* 1 = dark, 0 = light */
} QrMatrix;

/* Encode arbitrary UTF-8 byte payload into a standard ISO/IEC 18004 QR Code (ECC-M, auto-fallback ECC-L). */
bool qr_encode_utf8(const char *text, QrMatrix *out);

/* Query module color at (x, y); out-of-bounds returns false (light quiet zone). */
static inline bool qr_get_module(const QrMatrix *qr, int x, int y) {
    if (!qr || x < 0 || y < 0 || x >= qr->size || y >= qr->size) return false;
    return qr->modules[y * qr->size + x] != 0;
}

/* Parse standard ZXing Wi-Fi QR payload ("WIFI:T:WPA;S:...;P:...;;") into WifiProfile. */
bool qr_wifi_parse(const char *payload, WifiProfile *out_profile);

/* Format WifiProfile as standard ZXing Wi-Fi QR string ("WIFI:T:...;S:...;P:...;;").
 * Returns false if WPA/WPA2 profile has no plaintext password (e.g. WPS-only PMK). */
bool qr_wifi_format(const WifiProfile *profile, char *out, size_t out_sz);

#endif /* QR_WIFI_H */
