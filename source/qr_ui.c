#include "qr_ui.h"
#include "app_i18n.h"
#include "quirc.h"
#include "ui_c2d.h"
#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAM_W      400
#define CAM_H      240
#define CAM_TEX_W  512
#define CAM_TEX_H  256

void ui_c2d_draw_qr_matrix(const QrMatrix *qr, float x, float y, float box_size) {
    if (!qr || qr->size <= 0 || box_size < 32.0f) return;

    const u32 white = C2D_Color32(255, 255, 255, 255);
    const u32 black = C2D_Color32(15, 23, 42, 255);

    /* Crisp white quiet-zone card */
    ui_c2d_fill_rect(x, y, box_size, box_size, white);

    int quiet = 3;
    int total_mods = qr->size + quiet * 2;
    int mod_px = (int)(box_size / (float)total_mods);
    if (mod_px < 1) mod_px = 1;

    float qr_px = (float)(qr->size * mod_px);
    float ox = x + (float)((int)((box_size - qr_px) * 0.5f));
    float oy = y + (float)((int)((box_size - qr_px) * 0.5f));
    float mp = (float)mod_px;

    for (int my = 0; my < qr->size; my++) {
        int mx = 0;
        while (mx < qr->size) {
            if (!qr_get_module(qr, mx, my)) {
                mx++;
                continue;
            }
            /* Merge horizontal dark runs to minimize C2D rect objects */
            int start = mx;
            while (mx < qr->size && qr_get_module(qr, mx, my)) mx++;
            ui_c2d_fill_rect(ox + (float)start * mp, oy + (float)my * mp,
                             (float)(mx - start) * mp, mp, black);
        }
    }
}

void ui_run_qr_share_screen(const UiMainState *st, const WifiProfile *profile) {
    if (!profile) return;

    char payload[256] = {0};
    QrMatrix qr;
    bool ok = qr_wifi_format(profile, payload, sizeof(payload)) && qr_encode_utf8(payload, &qr);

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
        if (kDown & (KEY_B | KEY_A | KEY_START)) break;

        const UiTheme *th = ui_c2d_theme();
        ui_c2d_frame_begin();

        /* Top screen: Header + QR Card on left + Info on right */
        ui_c2d_scene_top(th->top_bg);
        ui_c2d_fill_rect(0, 0, 400, 24, th->header_bg);
        ui_c2d_draw_line(10, 5, 290, UI_FONT_SM, th->header_text, TR(STR_QR_SHARE_TITLE));
        ui_c2d_draw_topbar_status(ui_is_mcu_ready());

        if (ok) {
            ui_c2d_draw_card(18, 34, 196, 196, C2D_Color32(255, 255, 255, 255), th->blue_bd);
            ui_c2d_draw_qr_matrix(&qr, 20, 36, 192);

            ui_c2d_draw_card(224, 34, 166, 196, th->card_bg, th->card_bd);
            ui_c2d_draw_line(232, 44, 150, UI_FONT_MD, th->text_main, (const char *)profile->ssid);

            char sec_line[48];
            snprintf(sec_line, sizeof(sec_line), "%s", wifi_security_short_name(profile->security));
            ui_c2d_draw_badge(232, 66, 68, 16, th->blue_bg, th->blue_bd, th->badge_text, sec_line);

            ui_c2d_draw_line(232, 92, 150, UI_FONT_XS, th->text_muted, TR(STR_ED_LBL_PASS));
            const char *pw = (profile->security == WIFI_SEC_OPEN) ? TR(STR_VAL_OPEN_NO_PASS) : profile->password;
            ui_c2d_draw_text_wrapped(232, 108, 150, UI_FONT_SM, 16.0f, th->text_warn, pw);

            char ver_line[48];
            snprintf(ver_line, sizeof(ver_line), "QR V%d (%dx%d)", qr.version, qr.size, qr.size);
            ui_c2d_draw_line(232, 206, 150, UI_FONT_XS, th->text_muted, ver_line);
        } else {
            ui_c2d_draw_card(20, 54, 360, 120, th->card_bg, th->red_bd);
            ui_c2d_draw_centered(24, 72, 352, 80, UI_FONT_SM, th->text_warn, TR(STR_QR_SHARE_UNAVAIL));
        }

        /* Bottom screen: Friendly instructions + Back button */
        ui_c2d_scene_bottom(th->bot_bg);
        ui_c2d_draw_card(12, 14, 296, 158, th->card_bg, th->card_bd);
        ui_c2d_fill_rect(13, 15, 294, 22, th->card_hdr_bg);
        ui_c2d_draw_line(20, 19, 280, UI_FONT_SM, th->text_info, TR(STR_QR_SHARE_TITLE));
        ui_c2d_draw_text_wrapped(20, 48, 280, UI_FONT_SM, 18.0f, th->text_sub, TR(STR_QR_SHARE_DESC));

        if (ok) {
            ui_c2d_draw_line(20, 134, 280, UI_FONT_XS, th->text_muted, payload);
        }

        ui_c2d_draw_card(60, 184, 200, 30, th->btn_bg, th->btn_bd);
        ui_c2d_draw_centered(60, 184, 200, 30, UI_FONT_SM, th->btn_text, TR(STR_BTN_BACK_MAIN));
        ui_c2d_draw_centered(4, 219, 312, 17, UI_FONT_XS, th->text_muted, TR(STR_QR_SHARE_LEGEND));

        ui_c2d_frame_end();
    }
    (void)st;
}

/* ============================================================================
 * On-Demand Camera QR Scanner (cam:u + C3D_Tex preview + quirc decode)
 * ============================================================================ */
typedef struct {
    bool         active;
    bool         use_inner;
    u16         *cam_buf;       /* 400x240 RGB565 linear RAM */
    u16         *tex_src;       /* 512x256 RGB565 linear RAM staging */
    C3D_Tex      cam_tex;       /* 512x256 GPU_RGB565 tiled texture */
    Handle       ev_recv;
    Handle       ev_err;
    u32          transfer_unit;
    struct quirc *qr;
} QrCamCtx;

static void qr_cam_stop_stream(QrCamCtx *c) {
    if (!c->active) return;
    CAMU_StopCapture(PORT_CAM1);
    bool busy = false;
    int guard = 0;
    while (R_SUCCEEDED(CAMU_IsBusy(&busy, PORT_CAM1)) && busy && guard++ < 200) {
        svcSleepThread(1000000LL);
    }
    CAMU_ClearBuffer(PORT_CAM1);
    CAMU_Activate(SELECT_NONE);
    if (c->ev_recv) { svcCloseHandle(c->ev_recv); c->ev_recv = 0; }
    if (c->ev_err)  { svcCloseHandle(c->ev_err);  c->ev_err  = 0; }
    c->active = false;
}

static Result qr_cam_start_stream(QrCamCtx *c, bool inner) {
    qr_cam_stop_stream(c);
    c->use_inner = inner;
    u32 cam = inner ? SELECT_IN1 : SELECT_OUT1;

    Result res = CAMU_SetSize(cam, SIZE_CTR_TOP_LCD, CONTEXT_A);
    if (R_FAILED(res)) return res;
    if (R_FAILED(res = CAMU_SetOutputFormat(cam, OUTPUT_RGB_565, CONTEXT_A))) return res;
    if (R_FAILED(res = CAMU_SetFrameRate(cam, FRAME_RATE_15))) return res;
    (void)CAMU_SetNoiseFilter(cam, true);
    (void)CAMU_SetAutoExposure(cam, true);
    (void)CAMU_SetAutoWhiteBalance(cam, true);
    if (R_FAILED(res = CAMU_Activate(cam))) return res;

    if (R_FAILED(res = CAMU_GetBufferErrorInterruptEvent(&c->ev_err, PORT_CAM1))) goto fail;
    if (R_FAILED(res = CAMU_SetTrimming(PORT_CAM1, true))) goto fail;
    if (R_FAILED(res = CAMU_SetTrimmingParamsCenter(PORT_CAM1, CAM_W, CAM_H, CAM_W, CAM_H))) goto fail;
    if (R_FAILED(res = CAMU_GetMaxBytes(&c->transfer_unit, CAM_W, CAM_H))) goto fail;
    if (R_FAILED(res = CAMU_SetTransferBytes(PORT_CAM1, c->transfer_unit, CAM_W, CAM_H))) goto fail;
    if (R_FAILED(res = CAMU_ClearBuffer(PORT_CAM1))) goto fail;
    if (R_FAILED(res = CAMU_SetReceiving(&c->ev_recv, c->cam_buf, PORT_CAM1,
                                         CAM_W * CAM_H * sizeof(u16), (s16)c->transfer_unit))) goto fail;
    if (R_FAILED(res = CAMU_StartCapture(PORT_CAM1))) goto fail;

    c->active = true;
    return 0;

fail:
    if (c->ev_recv) { svcCloseHandle(c->ev_recv); c->ev_recv = 0; }
    if (c->ev_err)  { svcCloseHandle(c->ev_err);  c->ev_err  = 0; }
    CAMU_Activate(SELECT_NONE);
    return res;
}

static void qr_cam_upload_preview(QrCamCtx *c) {
    /* Copy 400x240 RGB565 frame into 512x256 linear buffer and hardware-tile into C3D_Tex */
    for (int y = 0; y < CAM_H; y++) {
        memcpy(c->tex_src + y * CAM_TEX_W, c->cam_buf + y * CAM_W, CAM_W * sizeof(u16));
    }
    GSPGPU_FlushDataCache(c->tex_src, CAM_TEX_W * CAM_TEX_H * sizeof(u16));
    C3D_SyncDisplayTransfer(
        (u32 *)c->tex_src, GX_BUFFER_DIM(CAM_TEX_W, CAM_TEX_H),
        (u32 *)c->cam_tex.data, GX_BUFFER_DIM(CAM_TEX_W, CAM_TEX_H),
        GX_TRANSFER_FLIP_VERT(1) | GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) |
        GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB565) |
        GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB565) |
        GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
}

static bool qr_cam_try_decode(QrCamCtx *c, WifiProfile *out_profile, char *status_msg, size_t status_sz) {
    int w = 0, h = 0;
    uint8_t *gray = quirc_begin(c->qr, &w, &h);
    if (!gray || w != CAM_W || h != CAM_H) return false;

    const u16 *src = c->cam_buf;
    int total = CAM_W * CAM_H;
    for (int i = 0; i < total; i++) {
        u16 px = src[i];
        u32 r = (px >> 11) & 0x1FU;
        u32 g = (px >> 5)  & 0x3FU;
        u32 b = px         & 0x1FU;
        gray[i] = (uint8_t)(((r << 3) * 77U + (g << 2) * 150U + (b << 3) * 29U) >> 8);
    }
    quirc_end(c->qr);

    int n = quirc_count(c->qr);
    for (int i = 0; i < n; i++) {
        /* Keep ~12 KB quirc scratch structs off the stack for 32 KB Pocklet stack safety */
        static struct quirc_code code;
        static struct quirc_data data;
        quirc_extract(c->qr, i, &code);
        quirc_decode_error_t err = quirc_decode(&code, &data);
        if (err != QUIRC_SUCCESS) {
            quirc_flip(&code);
            err = quirc_decode(&code, &data);
        }
        if (err == QUIRC_SUCCESS && data.payload_len > 0) {
            char text[256];
            size_t len = (size_t)data.payload_len;
            if (len >= sizeof(text)) len = sizeof(text) - 1;
            memcpy(text, data.payload, len);
            text[len] = '\0';

            if (qr_wifi_parse(text, out_profile)) {
                return true;
            }
            if (status_msg && status_sz > 0) {
                snprintf(status_msg, status_sz, TR(STR_QR_SCAN_NOT_WIFI), text);
            }
        }
    }
    return false;
}

bool ui_run_qr_scan_screen(const UiMainState *st, WifiProfile *out_profile) {
    if (!out_profile) return false;

    QrCamCtx c;
    memset(&c, 0, sizeof(c));

    Result cam_res = camInit();
    if (R_FAILED(cam_res)) {
        ui_log(UI_LOG_ERR, TR(STR_QR_CAM_INIT_FAIL), (unsigned long)cam_res);
        return false;
    }

    bool alloc_ok = true;
    c.cam_buf = (u16 *)linearAlloc(CAM_W * CAM_H * sizeof(u16));
    c.tex_src = (u16 *)linearAlloc(CAM_TEX_W * CAM_TEX_H * sizeof(u16));
    c.qr      = quirc_new();
    if (!c.cam_buf || !c.tex_src || !c.qr || quirc_resize(c.qr, CAM_W, CAM_H) != 0 ||
        !C3D_TexInit(&c.cam_tex, CAM_TEX_W, CAM_TEX_H, GPU_RGB565)) {
        alloc_ok = false;
    }

    if (!alloc_ok) {
        if (c.cam_tex.data) C3D_TexDelete(&c.cam_tex);
        if (c.qr) quirc_destroy(c.qr);
        if (c.tex_src) linearFree(c.tex_src);
        if (c.cam_buf) linearFree(c.cam_buf);
        camExit();
        ui_log(UI_LOG_ERR, "%s", TR(STR_LOG_OOM));
        return false;
    }

    memset(c.cam_buf, 0, CAM_W * CAM_H * sizeof(u16));
    memset(c.tex_src, 0, CAM_TEX_W * CAM_TEX_H * sizeof(u16));
    C3D_TexSetFilter(&c.cam_tex, GPU_LINEAR, GPU_LINEAR);

    static const Tex3DS_SubTexture k_cam_subtex = {
        .width  = CAM_W,
        .height = CAM_H,
        .left   = 0.0f,
        .top    = 1.0f,
        .right  = (float)CAM_W / (float)CAM_TEX_W,
        .bottom = 1.0f - ((float)CAM_H / (float)CAM_TEX_H)
    };
    C2D_Image cam_img = { .tex = &c.cam_tex, .subtex = &k_cam_subtex };

    Result start_res = qr_cam_start_stream(&c, false);
    if (R_FAILED(start_res)) {
        ui_log(UI_LOG_ERR, TR(STR_QR_CAM_INIT_FAIL), (unsigned long)start_res);
    }

    bool found = false;
    bool has_frame = false;
    int frame_cnt = 0;
    char status_msg[128] = {0};

    while (aptMainLoop() && c.active) {
        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.py >= 186 && tp.py <= 214) {
                if (tp.px >= 8 && tp.px <= 156)        kDown |= KEY_X;
                else if (tp.px >= 164 && tp.px <= 312) kDown |= KEY_B;
            }
        }
        if (kDown & (KEY_B | KEY_START)) break;

        if (kDown & KEY_X) {
            Result sw = qr_cam_start_stream(&c, !c.use_inner);
            if (R_FAILED(sw)) {
                ui_log(UI_LOG_ERR, TR(STR_QR_CAM_INIT_FAIL), (unsigned long)sw);
                break;
            }
            has_frame = false;
        }

        /* Non-blocking check for incoming camera frame or buffer error */
        Handle evs[2] = { c.ev_recv, c.ev_err };
        s32 idx = -1;
        if (c.ev_recv && R_SUCCEEDED(svcWaitSynchronizationN(&idx, evs, 2, false, 0))) {
            if (idx == 0) {
                svcCloseHandle(c.ev_recv);
                c.ev_recv = 0;
                has_frame = true;
                frame_cnt++;

                qr_cam_upload_preview(&c);

                if ((frame_cnt % 3) == 0) {
                    if (qr_cam_try_decode(&c, out_profile, status_msg, sizeof(status_msg))) {
                        found = true;
                        break;
                    }
                }
                Result r_next = CAMU_SetReceiving(&c.ev_recv, c.cam_buf, PORT_CAM1,
                                                  CAM_W * CAM_H * sizeof(u16), (s16)c.transfer_unit);
                if (R_FAILED(r_next)) {
                    CAMU_ClearBuffer(PORT_CAM1);
                    if (R_SUCCEEDED(CAMU_SetReceiving(&c.ev_recv, c.cam_buf, PORT_CAM1,
                                                      CAM_W * CAM_H * sizeof(u16), (s16)c.transfer_unit))) {
                        (void)CAMU_StartCapture(PORT_CAM1);
                    }
                }
            } else if (idx == 1) {
                if (c.ev_recv) { svcCloseHandle(c.ev_recv); c.ev_recv = 0; }
                CAMU_ClearBuffer(PORT_CAM1);
                (void)CAMU_SetReceiving(&c.ev_recv, c.cam_buf, PORT_CAM1,
                                        CAM_W * CAM_H * sizeof(u16), (s16)c.transfer_unit);
                (void)CAMU_StartCapture(PORT_CAM1);
            }
        }

        const UiTheme *th = ui_c2d_theme();
        ui_c2d_frame_begin();

        /* Top screen: Live 400x240 camera preview + corner guide */
        ui_c2d_scene_top(C2D_Color32(10, 12, 16, 255));
        if (has_frame) {
            C2D_DrawImageAt(cam_img, 0.0f, 0.0f, 0.4f, NULL, 1.0f, 1.0f);
        } else {
            ui_c2d_draw_centered(0, 0, 400, 240, UI_FONT_MD, th->text_muted, TR(STR_QR_SCAN_STARTING));
        }

        const float bx = 120.0f, by = 40.0f, bs = 160.0f, arm = 22.0f, tk = 3.0f;
        const u32 guide = C2D_Color32(56, 189, 248, 220);
        ui_c2d_fill_rect(bx, by, arm, tk, guide);
        ui_c2d_fill_rect(bx, by, tk, arm, guide);
        ui_c2d_fill_rect(bx + bs - arm, by, arm, tk, guide);
        ui_c2d_fill_rect(bx + bs - tk, by, tk, arm, guide);
        ui_c2d_fill_rect(bx, by + bs - tk, arm, tk, guide);
        ui_c2d_fill_rect(bx, by + bs - arm, tk, arm, guide);
        ui_c2d_fill_rect(bx + bs - arm, by + bs - tk, arm, tk, guide);
        ui_c2d_fill_rect(bx + bs - tk, by + bs - arm, tk, arm, guide);

        ui_c2d_fill_rect(0, 0, 400, 22, C2D_Color32(10, 16, 28, 190));
        ui_c2d_draw_line(10, 4, 290, UI_FONT_SM, C2D_Color32(255, 255, 255, 255), TR(STR_QR_SCAN_TITLE));
        ui_c2d_draw_badge(318, 3, 74, 16, th->blue_bg, th->blue_bd, th->badge_text,
                          c.use_inner ? TR(STR_QR_CAM_INNER) : TR(STR_QR_CAM_OUTER));

        /* Bottom screen: Scan instructions + status + Switch Cam / Cancel */
        ui_c2d_scene_bottom(th->bot_bg);
        ui_c2d_draw_card(10, 12, 300, 162, th->card_bg, th->card_bd);
        ui_c2d_fill_rect(11, 13, 298, 22, th->card_hdr_bg);
        ui_c2d_draw_line(18, 17, 284, UI_FONT_SM, th->text_info, TR(STR_QR_SCAN_TITLE));
        ui_c2d_draw_text_wrapped(18, 44, 284, UI_FONT_SM, 18.0f, th->text_sub, TR(STR_QR_SCAN_HINT));

        if (status_msg[0] != '\0') {
            ui_c2d_draw_card(18, 126, 284, 38, th->move_banner_bg, th->amber_bd);
            ui_c2d_draw_line(24, 138, 272, UI_FONT_XS, th->text_warn, status_msg);
        }

        ui_c2d_draw_card(8, 186, 148, 28, th->blue_bg, th->blue_bd);
        ui_c2d_draw_centered(8, 186, 148, 28, UI_FONT_SM, th->badge_text, TR(STR_QR_SWITCH_CAM));

        ui_c2d_draw_card(164, 186, 148, 28, th->btn_bg, th->btn_bd);
        ui_c2d_draw_centered(164, 186, 148, 28, UI_FONT_SM, th->btn_text, TR(STR_BTN_CANCEL_BACK));

        ui_c2d_draw_centered(4, 219, 312, 17, UI_FONT_XS, th->text_muted, TR(STR_QR_SCAN_LEGEND));

        ui_c2d_frame_end();
    }

    qr_cam_stop_stream(&c);
    C3D_TexDelete(&c.cam_tex);
    quirc_destroy(c.qr);
    linearFree(c.tex_src);
    linearFree(c.cam_buf);
    camExit();
    (void)st;
    return found;
}
