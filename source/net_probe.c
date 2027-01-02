#include "net_probe.h"
#include "app_i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __3DS__
#include <3ds.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#define PROBE_CONNECT_TIMEOUT_MS 2500
#define PROBE_READ_TIMEOUT_MS    2000

static NetProbeStatus tcp_connect_timed(const char *host, uint16_t port, int *out_fd, u32 *out_ms) {
    if (out_fd) *out_fd = -1;
    if (out_ms) *out_ms = 0;

    u64 t0 = osGetTime();
    struct sockaddr_in sa_direct;
    memset(&sa_direct, 0, sizeof(sa_direct));
    struct sockaddr *target_addr = NULL;
    socklen_t target_len = 0;
    struct addrinfo *res = NULL;

    /* Fast-path numeric IPv4 (e.g. LAN proxy 192.168.1.2) to avoid unnecessary DNS lookup */
    struct in_addr direct_ip;
    if (inet_aton(host, &direct_ip) != 0) {
        sa_direct.sin_family = AF_INET;
        sa_direct.sin_port   = htons(port);
        sa_direct.sin_addr   = direct_ip;
        target_addr = (struct sockaddr *)&sa_direct;
        target_len  = sizeof(sa_direct);
    } else {
        struct addrinfo hints;
        memset(&hints, 0, sizeof(hints));
        hints.ai_family   = AF_INET;
        hints.ai_socktype = SOCK_STREAM;

        char port_str[16];
        snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);

        if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res) {
            return NET_PROBE_DNS_FAIL;
        }
        target_addr = res->ai_addr;
        target_len  = res->ai_addrlen;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        if (res) freeaddrinfo(res);
        return NET_PROBE_REFUSED;
    }

    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }

    int rc = connect(fd, target_addr, target_len);
    if (res) freeaddrinfo(res);

    if (rc < 0 && errno != EINPROGRESS) {
        close(fd);
        return NET_PROBE_REFUSED;
    }

    if (rc < 0) {
        struct pollfd pfd;
        pfd.fd      = fd;
        pfd.events  = POLLOUT;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, PROBE_CONNECT_TIMEOUT_MS);
        if (pr == 0) {
            close(fd);
            return NET_PROBE_TIMEOUT;
        }
        if (pr < 0 || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            close(fd);
            return NET_PROBE_REFUSED;
        }
        int so_err = 0;
        socklen_t slen = sizeof(so_err);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &slen) < 0 || so_err != 0) {
            close(fd);
            return NET_PROBE_REFUSED;
        }
    }

    u64 dt = osGetTime() - t0;
    if (out_ms) *out_ms = (u32)dt;
    if (out_fd) *out_fd = fd;
    else close(fd);
    return NET_PROBE_OK;
}

void net_probe_run(const WifiProfile *profile, NetProbeResult *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));

    /* If proxy is enabled on this profile, test TCP reachability to the proxy server itself */
    if (profile && profile->proxy_enable && profile->proxy_host[0] != '\0') {
        out->via_proxy = true;
        uint16_t port = profile->proxy_port ? profile->proxy_port : WIFI_DEFAULT_PORT;
        u32 ms = 0;
        NetProbeStatus st = tcp_connect_timed(profile->proxy_host, port, NULL, &ms);
        out->latency_ms = ms;
        out->status     = (st == NET_PROBE_OK) ? NET_PROBE_PROXY_OK : st;
        return;
    }

    /* Direct mode: probe Nintendo's standard connectivity test endpoint */
    out->via_proxy = false;
    int fd = -1;
    u32 ms = 0;
    u64 t0 = osGetTime();
    NetProbeStatus st = tcp_connect_timed("conntest.nintendowifi.net", 80, &fd, &ms);
    if (st != NET_PROBE_OK || fd < 0) {
        out->status     = st;
        out->latency_ms = ms;
        return;
    }

    static const char k_req[] =
        "GET / HTTP/1.1\r\n"
        "Host: conntest.nintendowifi.net\r\n"
        "User-Agent: 3DS-WiFi-Manager/4.0\r\n"
        "Connection: close\r\n\r\n";

    size_t req_len = sizeof(k_req) - 1;
    size_t sent_total = 0;
    u64 send_deadline = osGetTime() + PROBE_READ_TIMEOUT_MS;
    while (sent_total < req_len && osGetTime() < send_deadline) {
        ssize_t n = send(fd, k_req + sent_total, req_len - sent_total, 0);
        if (n > 0) {
            sent_total += (size_t)n;
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            struct pollfd wpfd = { .fd = fd, .events = POLLOUT, .revents = 0 };
            if (poll(&wpfd, 1, 200) <= 0) break;
            continue;
        }
        break;
    }
    if (sent_total < req_len) {
        close(fd);
        out->status     = (osGetTime() >= send_deadline) ? NET_PROBE_TIMEOUT : NET_PROBE_REFUSED;
        out->latency_ms = (u32)(osGetTime() - t0);
        return;
    }

    struct pollfd pfd;
    pfd.fd      = fd;
    pfd.events  = POLLIN;
    pfd.revents = 0;
    int pr = poll(&pfd, 1, PROBE_READ_TIMEOUT_MS);
    if (pr <= 0) {
        close(fd);
        out->status     = (pr == 0) ? NET_PROBE_TIMEOUT : NET_PROBE_REFUSED;
        out->latency_ms = (u32)(osGetTime() - t0);
        return;
    }

    char resp[192];
    ssize_t n = recv(fd, resp, sizeof(resp) - 1, 0);
    close(fd);
    out->latency_ms = (u32)(osGetTime() - t0);

    if (n <= 0) {
        out->status = NET_PROBE_REFUSED;
        return;
    }
    resp[n] = '\0';

    int code = 0;
    if (strncmp(resp, "HTTP/", 5) == 0) {
        const char *sp = strchr(resp, ' ');
        if (sp) code = atoi(sp + 1);
    }
    out->http_status = code;
    if (code >= 200 && code < 300) {
        out->status = NET_PROBE_OK;
    } else if (code >= 300) {
        out->status = NET_PROBE_PORTAL;
    } else {
        out->status = NET_PROBE_OK;
    }
}
#endif /* __3DS__ */

const char *net_explain_error(Result res, u32 last_error, u32 detail_error) {
    (void)detail_error;

    /* Normalize Nintendo 003-XXXX support codes (either 3XXXX or raw XXXX) */
    u32 code = last_error;
    if (code >= 30000U && code < 40000U) {
        code -= 30000U;
    }

    if (code == 1099U || code == 1101U) {
        return TR(STR_ERR_HINT_AP_NOT_FOUND);
    }
    if (code == 1100U || code == 1001U || code == 1002U) {
        return TR(STR_ERR_HINT_WIFI_SWITCH);
    }
    if (code == 1102U || code == 1103U || code == 1104U || code == 1105U) {
        return TR(STR_ERR_HINT_WRONG_PASS);
    }
    if (code >= 2001U && code <= 2099U) {
        return TR(STR_ERR_HINT_DHCP_FAIL);
    }
    if (code >= 2101U && code <= 2199U) {
        return TR(STR_ERR_HINT_DNS_FAIL);
    }
    if (code >= 3101U && code <= 3199U) {
        return TR(STR_ERR_HINT_PROXY_FAIL);
    }

    /* Check raw libctru AC/NWM Result codes */
    u32 ur = (u32)res;
    if (ur == 0xD8A0A7FCU || ur == 0xE0A09D2EU || ur == 0xD8A0A7F9U) {
        return TR(STR_ERR_HINT_WIFI_SWITCH);
    }
    if (res == -11) {
        return TR(STR_ERR_HINT_TIMEOUT);
    }
    return NULL;
}
