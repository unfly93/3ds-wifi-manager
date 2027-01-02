#include "web_cfg.h"
#include "app_i18n.h"
#include "cJSON.h"
#include "qr_ui.h"
#include "qr_wifi.h"
#include "ui_c2d.h"
#include <3ds.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#define WEB_CFG_PORT_PRIMARY  8080
#define WEB_CFG_PORT_FALLBACK 8081
#define WEB_REQ_BUF_SIZE      16384

static const char k_web_html[] =
"<!DOCTYPE html><html lang='en'><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>3DS Wi-Fi Manager</title>"
"<style>"
"*{box-sizing:border-box}body{margin:0;padding:16px;font-family:system-ui,-apple-system,sans-serif;background:#0f172a;color:#f1f5f9}"
".wrap{max-width:760px;margin:0 auto}h1{font-size:20px;margin:0 0 12px;color:#38bdf8}"
".card{background:#1e293b;border:1px solid #334155;border-radius:10px;padding:14px;margin-bottom:14px}"
"h2{font-size:15px;margin:0 0 10px;color:#93c5fd}"
".row{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:8px}"
"input,select,textarea{background:#0f172a;color:#f8fafc;border:1px solid #475569;border-radius:6px;padding:8px;font-size:14px;flex:1;min-width:120px}"
"button{background:#2563eb;color:#fff;border:0;border-radius:6px;padding:8px 14px;font-size:14px;cursor:pointer}"
"button.del{background:#dc2626;padding:4px 10px;font-size:12px}button.sec{background:#0f766e}"
".item{display:flex;justify-content:space-between;align-items:center;padding:8px;border-bottom:1px solid #334155;gap:8px}"
".tag{display:inline-block;padding:2px 6px;border-radius:4px;font-size:11px;background:#334155;margin-right:6px}"
".slot{background:#059669}.msg{padding:8px 10px;border-radius:6px;margin-bottom:10px;display:none;background:#1e3a8a}"
"</style></head><body><div class='wrap'>"
"<h1>3DS Wi-Fi Manager · LAN Batch Config</h1>"
"<div id='msg' class='msg'></div>"
"<div class='card'><h2>Wi-Fi List (Slots 1-3 &amp; SD Backups)</h2><div id='list'>Loading...</div></div>"
"<div class='card'><h2>Add Wi-Fi (UTF-8 SSID Supported)</h2>"
"<div class='row'><input id='ssid' placeholder='SSID (UTF-8, max 32 bytes)' maxlength='32'>"
"<select id='sec'><option value='WPA2_PSK_AES'>WPA2-AES</option><option value='WPA2_PSK_TKIP'>WPA2-TKIP</option>"
"<option value='WPA_PSK_AES'>WPA-AES</option><option value='WPA_PSK_TKIP'>WPA-TKIP</option>"
"<option value='WEP128'>WEP-128</option><option value='OPEN'>OPEN</option></select></div>"
"<div class='row'><input id='pass' placeholder='Password (8-64 bytes)' maxlength='64'>"
"<input id='dns1' placeholder='DNS1 (optional)'><input id='dns2' placeholder='DNS2 (optional)'></div>"
"<div class='row'><input id='phost' placeholder='Proxy Host (optional)'><input id='pport' placeholder='Port' value='7890' style='max-width:90px'>"
"<button onclick='addWifi()'>Add Wi-Fi</button></div></div>"
"<div class='card'><h2>Quick DNS / Proxy Presets</h2>"
"<div class='row'><input id='dname' placeholder='DNS Name'><input id='dd1' placeholder='Primary DNS'><input id='dd2' placeholder='Secondary DNS'><button class='sec' onclick='addDns()'>+ DNS</button></div>"
"<div class='row'><input id='pname' placeholder='Proxy Name'><input id='ph' placeholder='Proxy Host'><input id='pp' placeholder='Port' value='7890' style='max-width:90px'><button class='sec' onclick='addProxy()'>+ Proxy</button></div></div>"
"<div class='card'><h2>Batch Import / Export JSON</h2>"
"<textarea id='batch' rows='4' placeholder='[{\"ssid\":\"MyWiFi\",\"security\":\"WPA2_PSK_AES\",\"password\":\"12345678\"}]'></textarea>"
"<div class='row' style='margin-top:8px'><button onclick='importBatch()'>Batch Import</button><button class='sec' onclick='exportState()'>Export JSON</button></div></div>"
"</div><script>"
"const $=id=>document.getElementById(id);"
"function show(t){const m=$('msg');m.textContent=t;m.style.display='block';setTimeout(()=>m.style.display='none',4000);}"
"async function api(p,b){const r=await fetch(p,b?{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)}:{});return r.json();}"
"async function load(){const d=await api('/api/state');const el=$('list');el.innerHTML='';"
"(d.entries||[]).forEach((e,i)=>{const d2=document.createElement('div');d2.className='item';"
"const tag=e.slot>=0?`<span class='tag slot'>Slot ${e.slot+1}</span>`:`<span class='tag'>SD #${i+1}</span>`;"
"d2.innerHTML=`<div>${tag}<b>${esc(e.ssid)}</b> <small>(${esc(e.security)})</small></div><button class='del' onclick='delWifi(${i})'>Delete</button>`;el.appendChild(d2);});"
"if(!(d.entries||[]).length)el.textContent='No Wi-Fi profiles yet.';}"
"function esc(s){return String(s||'').replace(/[&<>\"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','\"':'&quot;',\"'\":'&#39;'}[c]));}"
"async function addWifi(){const b={ssid:$('ssid').value,security:$('sec').value,password:$('pass').value,dns1:$('dns1').value,dns2:$('dns2').value,proxy_host:$('phost').value,proxy_port:+$('pport').value||7890};"
"const r=await api('/api/wifi/add',b);show(r.ok?'Added!':'Error: '+r.error);if(r.ok){$('ssid').value='';$('pass').value='';load();}}"
"async function delWifi(i){const r=await api('/api/wifi/delete',{index:i});show(r.ok?'Deleted!':'Error: '+r.error);load();}"
"async function addDns(){const r=await api('/api/dns/add',{name:$('dname').value,dns1:$('dd1').value,dns2:$('dd2').value});show(r.ok?'DNS added!':'Error: '+r.error);}"
"async function addProxy(){const r=await api('/api/proxy/add',{name:$('pname').value,proxy_host:$('ph').value,proxy_port:+$('pp').value||7890});show(r.ok?'Proxy added!':'Error: '+r.error);}"
"async function importBatch(){try{const arr=JSON.parse($('batch').value);const r=await api('/api/import',Array.isArray(arr)?{profiles:arr}:arr);show(r.ok?`Imported ${r.added} profile(s)`:'Error: '+r.error);load();}catch(e){show('Invalid JSON: '+e);}}"
"async function exportState(){const d=await api('/api/state');$('batch').value=JSON.stringify(d.entries||[],null,2);show('Exported to box below');}"
"load();</script></body></html>";

static void send_all(int fd, const char *buf, size_t len) {
    size_t sent = 0;
    u64 deadline = osGetTime() + 2000ULL;
    while (sent < len && osGetTime() < deadline) {
        ssize_t n = send(fd, buf + sent, len - sent, 0);
        if (n <= 0) {
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                struct pollfd pfd = { .fd = fd, .events = POLLOUT, .revents = 0 };
                if (poll(&pfd, 1, 100) < 0) break;
                continue;
            }
            break;
        }
        sent += (size_t)n;
    }
}

static size_t parse_content_length_ci(const char *hdr_start, const char *hdr_end) {
    static const char k_key[] = "content-length:";
    const size_t klen = sizeof(k_key) - 1;
    const char *p = hdr_start;
    while (p < hdr_end) {
        if ((size_t)(hdr_end - p) >= klen && strncasecmp(p, k_key, klen) == 0) {
            return (size_t)strtoul(p + klen, NULL, 10);
        }
        const char *nl = (const char *)memchr(p, '\n', (size_t)(hdr_end - p));
        if (!nl) break;
        p = nl + 1;
    }
    return 0;
}

static void send_http_response(int fd, int status, const char *ctype, const char *body, size_t body_len) {
    char hdr[256];
    const char *st_txt = (status == 200) ? "OK" : ((status == 400) ? "Bad Request" : "Not Found");
    int hlen = snprintf(hdr, sizeof(hdr),
                        "HTTP/1.1 %d %s\r\n"
                        "Content-Type: %s; charset=utf-8\r\n"
                        "Content-Length: %u\r\n"
                        "Connection: close\r\n"
                        "Cache-Control: no-store\r\n\r\n",
                        status, st_txt, ctype, (unsigned)body_len);
    if (hlen > 0) send_all(fd, hdr, (size_t)hlen);
    if (body && body_len > 0) send_all(fd, body, body_len);
}

static void send_json_status(int fd, bool ok, const char *err, int added) {
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        send_http_response(fd, 500, "application/json", "{\"ok\":false}", 12);
        return;
    }
    cJSON_AddBoolToObject(root, "ok", ok);
    if (err && err[0]) cJSON_AddStringToObject(root, "error", err);
    if (added >= 0) cJSON_AddNumberToObject(root, "added", added);
    char *s = cJSON_Print(root);
    cJSON_Delete(root);
    if (s) {
        send_http_response(fd, ok ? 200 : 400, "application/json", s, strlen(s));
        free(s);
    } else {
        send_http_response(fd, 500, "application/json", "{\"ok\":false}", 12);
    }
}

static bool parse_wifi_json(const cJSON *obj, WifiProfile *out) {
    if (!cJSON_IsObject(obj) || !out) return false;
    profiles_init_default(out);

    const cJSON *js = cJSON_GetObjectItem(obj, "ssid");
    if (!cJSON_IsString(js)) return false;
    size_t slen = strlen(js->valuestring);
    if (slen == 0 || slen > WIFI_MAX_SSID_LEN) return false;
    memcpy(out->ssid, js->valuestring, slen);
    out->ssid[slen] = '\0';
    out->ssid_len   = (uint8_t)slen;

    const cJSON *jp = cJSON_GetObjectItem(obj, "password");
    if (cJSON_IsString(jp)) {
        size_t plen = strlen(jp->valuestring);
        if (plen > WIFI_MAX_PASS_LEN) plen = WIFI_MAX_PASS_LEN;
        memcpy(out->password, jp->valuestring, plen);
        out->password[plen] = '\0';
    }

    const cJSON *jsec = cJSON_GetObjectItem(obj, "security");
    if (cJSON_IsString(jsec)) {
        out->security = wifi_security_from_string(jsec->valuestring, strlen(out->password));
    } else {
        out->security = (out->password[0] == '\0') ? WIFI_SEC_OPEN : WIFI_SEC_WPA2_PSK_AES;
    }

    const cJSON *jd1 = cJSON_GetObjectItem(obj, "dns1");
    const cJSON *jd2 = cJSON_GetObjectItem(obj, "dns2");
    if (cJSON_IsString(jd1) && profiles_parse_ipv4(jd1->valuestring, out->dns1) &&
        !profiles_ipv4_is_zero(out->dns1)) {
        out->auto_dns = false;
        if (cJSON_IsString(jd2) && profiles_parse_ipv4(jd2->valuestring, out->dns2)) {
            /* parsed dns2 */
        } else {
            memcpy(out->dns2, out->dns1, 4);
        }
    }

    const cJSON *jph = cJSON_GetObjectItem(obj, "proxy_host");
    const cJSON *jpp = cJSON_GetObjectItem(obj, "proxy_port");
    if (cJSON_IsString(jph) && jph->valuestring[0] != '\0') {
        out->proxy_enable = true;
        snprintf(out->proxy_host, sizeof(out->proxy_host), "%s", jph->valuestring);
        out->proxy_port = (cJSON_IsNumber(jpp) && jpp->valueint >= 1 && jpp->valueint <= 65535)
                              ? (uint16_t)jpp->valueint : WIFI_DEFAULT_PORT;
    }

    const cJSON *jmtu = cJSON_GetObjectItem(obj, "mtu");
    if (cJSON_IsNumber(jmtu) && jmtu->valueint >= 576 && jmtu->valueint <= 1500) {
        out->mtu = (uint16_t)jmtu->valueint;
    }
    return true;
}

static void handle_client(int cfd,
                          const WebCfgCallbacks *cb,
                          void *user_ctx,
                          int *req_count,
                          char *last_event,
                          size_t last_sz) {
    char *buf = (char *)malloc(WEB_REQ_BUF_SIZE);
    if (!buf) return;

    size_t used = 0;
    size_t content_len = 0;
    char *body_start = NULL;

    u64 deadline = osGetTime() + 1200ULL;
    while (used + 1 < WEB_REQ_BUF_SIZE && osGetTime() < deadline) {
        struct pollfd pfd = { .fd = cfd, .events = POLLIN, .revents = 0 };
        int pr = poll(&pfd, 1, 80);
        if (pr < 0) break;
        if (pr == 0) {
            if (body_start && (used - (size_t)(body_start - buf)) >= content_len) break;
            continue;
        }
        ssize_t n = recv(cfd, buf + used, WEB_REQ_BUF_SIZE - 1 - used, 0);
        if (n <= 0) break;
        used += (size_t)n;
        buf[used] = '\0';

        if (!body_start) {
            char *sep = strstr(buf, "\r\n\r\n");
            if (sep) {
                body_start  = sep + 4;
                content_len = parse_content_length_ci(buf, sep);
            }
        }
        if (body_start && (used - (size_t)(body_start - buf)) >= content_len) {
            break;
        }
    }

    if (used == 0) {
        free(buf);
        return;
    }

    char method[12] = {0}, path[64] = {0};
    sscanf(buf, "%11s %63s", method, path);
    char *qmark = strchr(path, '?');
    if (qmark) *qmark = '\0';
    if (req_count) (*req_count)++;

    if (strcmp(method, "GET") == 0 && (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0)) {
        send_http_response(cfd, 200, "text/html", k_web_html, sizeof(k_web_html) - 1);
        snprintf(last_event, last_sz, "GET /");
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/state") == 0) {
        char *json = (cb && cb->build_state_json) ? cb->build_state_json(user_ctx) : NULL;
        if (json) {
            send_http_response(cfd, 200, "application/json", json, strlen(json));
            free(json);
        } else {
            send_http_response(cfd, 200, "application/json", "{\"entries\":[]}", 14);
        }
        snprintf(last_event, last_sz, "GET /api/state");
    } else if (strcmp(method, "POST") == 0 && body_start && strcmp(path, "/api/wifi/add") == 0) {
        cJSON *obj = cJSON_Parse(body_start);
        WifiProfile p;
        char err[96] = {0};
        if (!obj || !parse_wifi_json(obj, &p) || !profiles_validate(&p, err, sizeof(err))) {
            send_json_status(cfd, false, err[0] ? err : "Invalid Wi-Fi JSON", -1);
        } else if (cb && cb->add_wifi && cb->add_wifi(&p, err, sizeof(err), user_ctx)) {
            send_json_status(cfd, true, NULL, -1);
            snprintf(last_event, last_sz, "+ Wi-Fi: %s", (const char *)p.ssid);
        } else {
            send_json_status(cfd, false, err[0] ? err : "Add failed", -1);
        }
        cJSON_Delete(obj);
    } else if (strcmp(method, "POST") == 0 && body_start && strcmp(path, "/api/wifi/delete") == 0) {
        cJSON *obj = cJSON_Parse(body_start);
        const cJSON *ji = obj ? cJSON_GetObjectItem(obj, "index") : NULL;
        char err[96] = {0};
        if (!cJSON_IsNumber(ji)) {
            send_json_status(cfd, false, "Missing index", -1);
        } else if (cb && cb->delete_wifi && cb->delete_wifi(ji->valueint, err, sizeof(err), user_ctx)) {
            send_json_status(cfd, true, NULL, -1);
            snprintf(last_event, last_sz, "- Wi-Fi #%d", ji->valueint + 1);
        } else {
            send_json_status(cfd, false, err[0] ? err : "Delete failed", -1);
        }
        cJSON_Delete(obj);
    } else if (strcmp(method, "POST") == 0 && body_start && strcmp(path, "/api/dns/add") == 0) {
        cJSON *obj = cJSON_Parse(body_start);
        DnsPreset dp;
        memset(&dp, 0, sizeof(dp));
        const cJSON *jn = obj ? cJSON_GetObjectItem(obj, "name") : NULL;
        const cJSON *j1 = obj ? cJSON_GetObjectItem(obj, "dns1") : NULL;
        const cJSON *j2 = obj ? cJSON_GetObjectItem(obj, "dns2") : NULL;
        char err[96] = {0};
        if (cJSON_IsString(jn) && jn->valuestring[0] &&
            cJSON_IsString(j1) && profiles_parse_ipv4(j1->valuestring, dp.dns1) &&
            !profiles_ipv4_is_zero(dp.dns1)) {
            snprintf(dp.name, sizeof(dp.name), "%s", jn->valuestring);
            if (!(cJSON_IsString(j2) && profiles_parse_ipv4(j2->valuestring, dp.dns2))) {
                profiles_parse_ipv4("1.1.1.1", dp.dns2);
            }
            if (cb && cb->add_dns && cb->add_dns(&dp, err, sizeof(err), user_ctx)) {
                send_json_status(cfd, true, NULL, -1);
                snprintf(last_event, last_sz, "+ DNS: %s", dp.name);
            } else {
                send_json_status(cfd, false, err[0] ? err : "Save DNS failed", -1);
            }
        } else {
            send_json_status(cfd, false, "Invalid DNS fields", -1);
        }
        cJSON_Delete(obj);
    } else if (strcmp(method, "POST") == 0 && body_start && strcmp(path, "/api/proxy/add") == 0) {
        cJSON *obj = cJSON_Parse(body_start);
        ProxyPreset pp;
        memset(&pp, 0, sizeof(pp));
        const cJSON *jn = obj ? cJSON_GetObjectItem(obj, "name") : NULL;
        const cJSON *jh = obj ? cJSON_GetObjectItem(obj, "proxy_host") : NULL;
        const cJSON *jp = obj ? cJSON_GetObjectItem(obj, "proxy_port") : NULL;
        char err[96] = {0};
        if (cJSON_IsString(jn) && jn->valuestring[0] &&
            cJSON_IsString(jh) && jh->valuestring[0]) {
            snprintf(pp.name, sizeof(pp.name), "%s", jn->valuestring);
            snprintf(pp.proxy_host, sizeof(pp.proxy_host), "%s", jh->valuestring);
            pp.proxy_enable = true;
            pp.proxy_port   = (cJSON_IsNumber(jp) && jp->valueint >= 1 && jp->valueint <= 65535)
                                  ? (uint16_t)jp->valueint : WIFI_DEFAULT_PORT;
            if (cb && cb->add_proxy && cb->add_proxy(&pp, err, sizeof(err), user_ctx)) {
                send_json_status(cfd, true, NULL, -1);
                snprintf(last_event, last_sz, "+ Proxy: %s", pp.name);
            } else {
                send_json_status(cfd, false, err[0] ? err : "Save Proxy failed", -1);
            }
        } else {
            send_json_status(cfd, false, "Invalid Proxy fields", -1);
        }
        cJSON_Delete(obj);
    } else if (strcmp(method, "POST") == 0 && body_start && strcmp(path, "/api/import") == 0) {
        cJSON *obj = cJSON_Parse(body_start);
        const cJSON *arr = obj ? (cJSON_IsArray(obj) ? obj : cJSON_GetObjectItem(obj, "profiles")) : NULL;
        if (!cJSON_IsArray(arr)) {
            send_json_status(cfd, false, "Expected profiles array", -1);
        } else {
            int added = 0;
            cJSON_ArrayForEach(elem, arr) {
                WifiProfile p;
                char err[96] = {0};
                if (parse_wifi_json(elem, &p) && profiles_validate(&p, err, sizeof(err)) &&
                    cb && cb->add_wifi && cb->add_wifi(&p, err, sizeof(err), user_ctx)) {
                    added++;
                }
            }
            send_json_status(cfd, true, NULL, added);
            snprintf(last_event, last_sz, "Imported %d Wi-Fi", added);
        }
        cJSON_Delete(obj);
    } else {
        send_http_response(cfd, 404, "text/plain", "Not Found", 9);
    }

    free(buf);
}

static int start_listen_socket(uint16_t *out_port) {
    static const uint16_t k_ports[2] = { WEB_CFG_PORT_PRIMARY, WEB_CFG_PORT_FALLBACK };
    for (int i = 0; i < 2; i++) {
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) continue;

        int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family      = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port        = htons(k_ports[i]);

        if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0 && listen(fd, 4) == 0) {
            int flags = fcntl(fd, F_GETFL, 0);
            if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
            if (out_port) *out_port = k_ports[i];
            return fd;
        }
        close(fd);
    }
    return -1;
}

void ui_run_web_cfg_screen(const UiMainState *st,
                           const WebCfgCallbacks *cb,
                           void *user_ctx) {
    bool online = (st && st->net && st->net->connected &&
                   strcmp(st->net->ip_str, "0.0.0.0") != 0);
    if (!online) {
        ui_log(UI_LOG_WARN, "%s", TR(STR_WEB_NEED_WIFI));
        return;
    }

    uint16_t port = WEB_CFG_PORT_PRIMARY;
    int srv_fd = start_listen_socket(&port);
    if (srv_fd < 0) {
        ui_log(UI_LOG_ERR, "%s", TR(STR_WEB_START_FAIL));
        return;
    }

    char url[64];
    snprintf(url, sizeof(url), "http://%s:%u/", st->net->ip_str, (unsigned)port);
    QrMatrix qr;
    bool qr_ok = qr_encode_utf8(url, &qr);

    int req_count = 0;
    char last_event[96];
    snprintf(last_event, sizeof(last_event), "%s", TR(STR_WEB_WAITING));
    ui_log(UI_LOG_OK, TR(STR_WEB_STARTED), url);

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.px >= 60 && tp.px <= 260 && tp.py >= 184 && tp.py <= 214) {
                break;
            }
        }
        if (kDown & (KEY_B | KEY_START)) break;

        /* Non-blocking accept */
        struct sockaddr_in cli;
        socklen_t clen = sizeof(cli);
        int cfd = accept(srv_fd, (struct sockaddr *)&cli, &clen);
        if (cfd >= 0) {
            handle_client(cfd, cb, user_ctx, &req_count, last_event, sizeof(last_event));
            close(cfd);
        }

        const UiTheme *th = ui_c2d_theme();
        ui_c2d_frame_begin();

        /* Top screen: Header + URL QR code + Instructions */
        ui_c2d_scene_top(th->top_bg);
        ui_c2d_fill_rect(0, 0, 400, 24, th->header_bg);
        ui_c2d_draw_line(10, 5, 290, UI_FONT_SM, th->header_text, TR(STR_WEB_TITLE));
        ui_c2d_draw_topbar_status(ui_is_mcu_ready());

        if (qr_ok) {
            ui_c2d_draw_card(18, 34, 196, 196, C2D_Color32(255, 255, 255, 255), th->blue_bd);
            ui_c2d_draw_qr_matrix(&qr, 20, 36, 192);
        }

        ui_c2d_draw_card(224, 34, 166, 196, th->card_bg, th->card_bd);
        ui_c2d_draw_badge(232, 44, 68, 16, th->svc_ok_bg, th->green_bd, th->badge_text, TR(STR_WEB_RUNNING));
        ui_c2d_draw_line(232, 70, 150, UI_FONT_SM, th->text_ok, url);
        ui_c2d_draw_text_wrapped(232, 94, 150, UI_FONT_XS, 16.0f, th->text_sub, TR(STR_WEB_DESC));

        /* Bottom screen: Live stats + Stop & Back */
        ui_c2d_scene_bottom(th->bot_bg);
        ui_c2d_draw_card(12, 14, 296, 158, th->card_bg, th->card_bd);
        ui_c2d_fill_rect(13, 15, 294, 22, th->card_hdr_bg);
        ui_c2d_draw_line(20, 19, 280, UI_FONT_SM, th->text_info, TR(STR_WEB_TITLE));

        char st_l1[96], st_l2[120];
        snprintf(st_l1, sizeof(st_l1), TR(STR_WEB_REQ_COUNT), req_count);
        snprintf(st_l2, sizeof(st_l2), TR(STR_WEB_LAST_EVENT), last_event);
        ui_c2d_draw_line(20, 50, 280, UI_FONT_MD, th->text_main, url);
        ui_c2d_draw_line(20, 82, 280, UI_FONT_SM, th->text_ok, st_l1);
        ui_c2d_draw_line(20, 108, 280, UI_FONT_SM, th->text_warn, st_l2);
        ui_c2d_draw_line(20, 140, 280, UI_FONT_XS, th->text_muted, TR(STR_WEB_AUTO_STOP_NOTE));

        ui_c2d_draw_card(60, 184, 200, 30, th->red_bg, th->red_bd);
        ui_c2d_draw_centered(60, 184, 200, 30, UI_FONT_SM, th->badge_text, TR(STR_WEB_STOP_BACK));
        ui_c2d_draw_centered(4, 219, 312, 17, UI_FONT_XS, th->text_muted, TR(STR_WEB_LEGEND));

        ui_c2d_frame_end();
    }

    close(srv_fd);
    ui_log(UI_LOG_INFO, "%s", TR(STR_WEB_STOPPED));
}
