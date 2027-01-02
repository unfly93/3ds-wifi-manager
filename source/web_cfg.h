#ifndef WEB_CFG_H
#define WEB_CFG_H

#include "profiles.h"
#include "ui.h"
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    /* Return a heap-allocated JSON snapshot string (caller frees) of current Wi-Fi/DNS/Proxy state. */
    char *(*build_state_json)(void *user_ctx);
    bool  (*add_wifi)(const WifiProfile *profile, char *err_buf, size_t err_sz, void *user_ctx);
    bool  (*delete_wifi)(int index, char *err_buf, size_t err_sz, void *user_ctx);
    bool  (*add_dns)(const DnsPreset *preset, char *err_buf, size_t err_sz, void *user_ctx);
    bool  (*add_proxy)(const ProxyPreset *preset, char *err_buf, size_t err_sz, void *user_ctx);
} WebCfgCallbacks;

/* On-demand temporary LAN batch configuration server (default OFF; stops cleanly on exit).
 * Top screen shows scannable URL QR code; bottom screen shows live status & request counter. */
void ui_run_web_cfg_screen(const UiMainState *st,
                           const WebCfgCallbacks *cb,
                           void *user_ctx);

#endif /* WEB_CFG_H */
