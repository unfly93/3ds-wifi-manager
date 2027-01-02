#ifndef QR_UI_H
#define QR_UI_H

#include "profiles.h"
#include "qr_wifi.h"
#include "ui.h"
#include <stdbool.h>

/* Draw a crisp QR code with white quiet zone inside the given square region on current C2D scene. */
void ui_c2d_draw_qr_matrix(const QrMatrix *qr, float x, float y, float box_size);

/* Modal QR Share screen: shows standard Wi-Fi QR on top screen and credentials summary on bottom. */
void ui_run_qr_share_screen(const UiMainState *st, const WifiProfile *profile);

/* On-demand camera QR scanner (cam:u + quirc): scans standard WIFI: QR codes into out_profile.
 * Allocates camera/quirc resources only while open and frees them immediately on exit. */
bool ui_run_qr_scan_screen(const UiMainState *st, WifiProfile *out_profile);

#endif /* QR_UI_H */
