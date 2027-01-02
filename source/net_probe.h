#ifndef NET_PROBE_H
#define NET_PROBE_H

#include "profiles.h"
#include "wifi_cfg.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    NET_PROBE_NONE     = 0,
    NET_PROBE_OK       = 1, /* Direct internet HTTP 200 OK */
    NET_PROBE_PROXY_OK = 2, /* Configured HTTP proxy TCP handshake OK */
    NET_PROBE_DNS_FAIL = 3, /* DNS resolution failed */
    NET_PROBE_TIMEOUT  = 4, /* TCP connect or response timed out */
    NET_PROBE_REFUSED  = 5, /* Connection refused / host unreachable */
    NET_PROBE_PORTAL   = 6  /* Reached HTTP but non-200 (possible captive portal) */
} NetProbeStatus;

typedef struct {
    NetProbeStatus status;
    u32            latency_ms;
    int            http_status;
    bool           via_proxy;
} NetProbeResult;

#ifdef __3DS__
/* Probe internet reachability (conntest.nintendowifi.net:80) or configured proxy port. */
void net_probe_run(const WifiProfile *profile, NetProbeResult *out);
#endif

/* Map common 3DS AC/NWM error codes to a localized troubleshooting hint (or NULL if unknown). */
const char *net_explain_error(Result res, u32 last_error, u32 detail_error);

#endif /* NET_PROBE_H */
