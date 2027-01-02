#include "ui_c2d.h"
#include "app_i18n.h"
#include "ctr_i18n_c2d.h"
#include "ctr_xfont.h"
#ifdef POCKLET_APPLET
#include "pocklet/fs.h"
#include "pocklet/xfont.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define UI_C2D_TEXTBUF_GLYPHS 4096
#define UI_RGBA(r, g, b, a) \
    ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | ((u32)(a) << 24))

#ifndef POCKLET_APPLET
static const char *const k_fallback_fonts[] = {
    "sdmc:/3ds/wifi-manager/fonts/ui.bcfnt",
    "romfs:/fonts/ui.bcfnt"
};
#endif

static const UiTheme k_theme_dark = {
    .top_bg             = UI_RGBA(16, 20, 28, 255),
    .bot_bg             = UI_RGBA(20, 24, 34, 255),
    .header_bg          = UI_RGBA(36, 78, 130, 255),
    .header_text        = UI_RGBA(255, 255, 255, 255),

    .card_bg            = UI_RGBA(24, 30, 42, 255),
    .card_alt           = UI_RGBA(28, 35, 49, 255),
    .card_bd            = UI_RGBA(45, 55, 75, 255),
    .card_hdr_bg        = UI_RGBA(30, 38, 54, 255),
    .card_target_bg     = UI_RGBA(26, 37, 58, 255),

    .btn_bg             = UI_RGBA(32, 39, 54, 255),
    .btn_bd             = UI_RGBA(62, 74, 98, 255),
    .btn_text           = UI_RGBA(240, 245, 252, 255),
    .dim_bg             = UI_RGBA(30, 34, 46, 255),
    .dim_bd             = UI_RGBA(52, 60, 78, 255),

    .blue_bg            = UI_RGBA(37, 99, 235, 255),
    .blue_bd            = UI_RGBA(147, 197, 253, 255),
    .green_bg           = UI_RGBA(16, 135, 100, 255),
    .green_bd           = UI_RGBA(110, 231, 183, 255),
    .purple_bg          = UI_RGBA(124, 58, 237, 255),
    .purple_bd          = UI_RGBA(196, 181, 253, 255),
    .amber_bg           = UI_RGBA(154, 72, 12, 255),
    .amber_bd           = UI_RGBA(253, 186, 116, 255),
    .teal_bg            = UI_RGBA(15, 118, 110, 255),
    .teal_bd            = UI_RGBA(94, 234, 212, 255),
    .red_bg             = UI_RGBA(185, 28, 28, 255),
    .red_bd             = UI_RGBA(252, 165, 165, 255),

    .svc_ok_bg          = UI_RGBA(22, 101, 52, 255),
    .badge_sd_bg        = UI_RGBA(42, 48, 66, 255),
    .badge_sd_bd        = UI_RGBA(82, 96, 124, 255),
    .badge_sd_text      = UI_RGBA(205, 215, 230, 255),
    .badge_slot_idle_bg = UI_RGBA(30, 64, 120, 255),
    .badge_utf8_bg      = UI_RGBA(14, 116, 144, 255),
    .badge_utf8_bd      = UI_RGBA(103, 232, 249, 255),
    .badge_ascii_bg     = UI_RGBA(30, 41, 59, 255),
    .badge_ascii_bd     = UI_RGBA(71, 85, 105, 255),
    .badge_sec_sel_bg   = UI_RGBA(29, 78, 216, 255),
    .badge_sec_idle_bg  = UI_RGBA(30, 41, 59, 255),
    .badge_sec_idle_bd  = UI_RGBA(71, 85, 105, 255),
    .badge_text         = UI_RGBA(255, 255, 255, 255),
    .row_sel_text       = UI_RGBA(255, 255, 255, 255),

    .text_main          = UI_RGBA(240, 245, 252, 255),
    .text_sub           = UI_RGBA(205, 215, 230, 255),
    .text_muted         = UI_RGBA(148, 163, 184, 255),
    .text_ok            = UI_RGBA(110, 231, 183, 255),
    .text_info          = UI_RGBA(147, 197, 253, 255),
    .text_warn          = UI_RGBA(251, 191, 36, 255),
    .text_err           = UI_RGBA(248, 113, 113, 255),
    .text_cyan          = UI_RGBA(103, 232, 249, 255),

    .banner_bg          = UI_RGBA(24, 36, 56, 255),
    .move_banner_bg     = UI_RGBA(66, 38, 14, 255),
    .prog_fg            = UI_RGBA(56, 189, 248, 255),
    .prog_bg            = UI_RGBA(34, 40, 52, 255),
    .prog_bd            = UI_RGBA(70, 82, 105, 255),

    .scroll_track       = UI_RGBA(36, 44, 62, 255),
    .scroll_thumb       = UI_RGBA(147, 197, 253, 255),
    .wifi_on            = UI_RGBA(52, 211, 153, 255),
    .wifi_off           = UI_RGBA(71, 85, 105, 255),
    .wifi_dim           = UI_RGBA(51, 65, 85, 255),
    .topbar_norm        = UI_RGBA(230, 240, 255, 255),
    .topbar_chg         = UI_RGBA(134, 239, 172, 255)
};

/* Nintendo 3DS System Settings inspired crisp light theme */
static const UiTheme k_theme_light = {
    .top_bg             = UI_RGBA(238, 242, 248, 255),
    .bot_bg             = UI_RGBA(232, 237, 245, 255),
    .header_bg          = UI_RGBA(29, 99, 214, 255),
    .header_text        = UI_RGBA(255, 255, 255, 255),

    .card_bg            = UI_RGBA(255, 255, 255, 255),
    .card_alt           = UI_RGBA(246, 249, 253, 255),
    .card_bd            = UI_RGBA(198, 209, 224, 255),
    .card_hdr_bg        = UI_RGBA(233, 240, 250, 255),
    .card_target_bg     = UI_RGBA(235, 244, 255, 255),

    .btn_bg             = UI_RGBA(244, 247, 252, 255),
    .btn_bd             = UI_RGBA(174, 189, 212, 255),
    .btn_text           = UI_RGBA(30, 41, 59, 255),
    .dim_bg             = UI_RGBA(226, 232, 240, 255),
    .dim_bd             = UI_RGBA(203, 213, 225, 255),

    .blue_bg            = UI_RGBA(37, 99, 235, 255),
    .blue_bd            = UI_RGBA(29, 78, 216, 255),
    .green_bg           = UI_RGBA(16, 135, 96, 255),
    .green_bd           = UI_RGBA(13, 108, 78, 255),
    .purple_bg          = UI_RGBA(124, 58, 237, 255),
    .purple_bd          = UI_RGBA(109, 40, 217, 255),
    .amber_bg           = UI_RGBA(217, 119, 6, 255),
    .amber_bd           = UI_RGBA(180, 83, 9, 255),
    .teal_bg            = UI_RGBA(13, 148, 136, 255),
    .teal_bd            = UI_RGBA(15, 118, 110, 255),
    .red_bg             = UI_RGBA(220, 38, 38, 255),
    .red_bd             = UI_RGBA(185, 28, 28, 255),

    .svc_ok_bg          = UI_RGBA(21, 128, 61, 255),
    .badge_sd_bg        = UI_RGBA(226, 232, 240, 255),
    .badge_sd_bd        = UI_RGBA(148, 163, 184, 255),
    .badge_sd_text      = UI_RGBA(51, 65, 85, 255),
    .badge_slot_idle_bg = UI_RGBA(37, 99, 235, 255),
    .badge_utf8_bg      = UI_RGBA(8, 145, 178, 255),
    .badge_utf8_bd      = UI_RGBA(14, 116, 144, 255),
    .badge_ascii_bg     = UI_RGBA(100, 116, 139, 255),
    .badge_ascii_bd     = UI_RGBA(71, 85, 105, 255),
    .badge_sec_sel_bg   = UI_RGBA(30, 64, 175, 255),
    .badge_sec_idle_bg  = UI_RGBA(100, 116, 139, 255),
    .badge_sec_idle_bd  = UI_RGBA(71, 85, 105, 255),
    .badge_text         = UI_RGBA(255, 255, 255, 255),
    .row_sel_text       = UI_RGBA(255, 255, 255, 255),

    .text_main          = UI_RGBA(15, 23, 42, 255),
    .text_sub           = UI_RGBA(51, 65, 85, 255),
    .text_muted         = UI_RGBA(100, 116, 139, 255),
    .text_ok            = UI_RGBA(21, 128, 61, 255),
    .text_info          = UI_RGBA(29, 78, 216, 255),
    .text_warn          = UI_RGBA(180, 83, 9, 255),
    .text_err           = UI_RGBA(185, 28, 28, 255),
    .text_cyan          = UI_RGBA(14, 116, 144, 255),

    .banner_bg          = UI_RGBA(219, 234, 254, 255),
    .move_banner_bg     = UI_RGBA(254, 243, 199, 255),
    .prog_fg            = UI_RGBA(37, 99, 235, 255),
    .prog_bg            = UI_RGBA(226, 232, 240, 255),
    .prog_bd            = UI_RGBA(148, 163, 184, 255),

    .scroll_track       = UI_RGBA(216, 224, 236, 255),
    .scroll_thumb       = UI_RGBA(37, 99, 235, 255),
    .wifi_on            = UI_RGBA(134, 239, 172, 255),
    .wifi_off           = UI_RGBA(147, 197, 253, 255),
    .wifi_dim           = UI_RGBA(96, 165, 250, 255),
    .topbar_norm        = UI_RGBA(240, 247, 255, 255),
    .topbar_chg         = UI_RGBA(134, 239, 172, 255)
};

static bool              s_ready       = false;
static bool              s_xfont_ready = false;
static C3D_RenderTarget *s_top         = NULL;
static C3D_RenderTarget *s_bot         = NULL;
static C2D_TextBuf       s_tbuf        = NULL;
static C2D_Font          s_font        = NULL;
static int               s_font_fb_idx = -1;
static float             s_line_feed   = 30.0f;
static UiThemeId         s_theme_id    = UI_THEME_DARK;

static float font_scale_for_px(float target_px) {
    if (s_line_feed <= 1.0f) return target_px / 30.0f;
    return target_px / s_line_feed;
}

static u32 next_utf8_cp(const char **p) {
    const u8 *s = (const u8 *)(*p);
    if (!*s) return 0;
    u32 c = *s++;
    if (c < 0x80U) {
        *p = (const char *)s;
        return c;
    }
    if ((c & 0xE0U) == 0xC0U && (s[0] & 0xC0U) == 0x80U) {
        *p = (const char *)(s + 1);
        return ((c & 0x1FU) << 6) | (s[0] & 0x3FU);
    }
    if ((c & 0xF0U) == 0xE0U && (s[0] & 0xC0U) == 0x80U && (s[1] & 0xC0U) == 0x80U) {
        *p = (const char *)(s + 2);
        return ((c & 0x0FU) << 12) | ((s[0] & 0x3FU) << 6) | (s[1] & 0x3FU);
    }
    if ((c & 0xF8U) == 0xF0U &&
        (s[0] & 0xC0U) == 0x80U && (s[1] & 0xC0U) == 0x80U && (s[2] & 0xC0U) == 0x80U) {
        u32 cp = ((c & 0x07U) << 18) | ((s[0] & 0x3FU) << 12) | ((s[1] & 0x3FU) << 6) | (s[2] & 0x3FU);
        *p = (const char *)(s + 3);
        return cp;
    }
    *p = (const char *)s;
    return 0xFFFD;
}

static bool font_has_cp(u32 cp) {
    if (!s_font || cp > 0xFFFFU) return false;
    FINF_s *finf = C2D_FontGetInfo(s_font);
    if (!finf) return false;
    int idx = C2D_FontGlyphIndexFromCodePoint(s_font, cp);
    return (idx >= 0 && idx != 0xFFFF && idx != (int)finf->alterCharIndex);
}

static bool xfont_find_cp(u32 cp, CtrXfontId *out_f, int *out_g) {
    if (!s_xfont_ready || cp > 0xFFFFU) return false;
    CtrXfontId order[CTR_XFONT_COUNT];
    ctr_xfont_order_for_lang(ctr_i18n_active_code(), order);
    for (int i = 0; i < CTR_XFONT_COUNT; i++) {
        int g = ctr_xfont_glyph(order[i], cp);
        if (g >= 0) {
            if (out_f) *out_f = order[i];
            if (out_g) *out_g = g;
            return true;
        }
    }
    return false;
}

static float xfont_scale_for_px(CtrXfontId f, float target_px) {
    FINF_s *xf_finf = ctr_xfont_info(f);
    float lf = (xf_finf && xf_finf->lineFeed > 0) ? (float)xf_finf->lineFeed : 30.0f;
    return target_px / lf;
}

static float font_baseline_px(float scale) {
    if (s_font) {
        FINF_s *finf = C2D_FontGetInfo(s_font);
        if (finf && finf->tglp && finf->tglp->baselinePos > 0) {
            return (float)finf->tglp->baselinePos * scale;
        }
    }
    return 20.0f * scale;
}

static float glyph_advance(u32 cp, float target_px, float scale) {
    if (font_has_cp(cp)) {
        int idx = C2D_FontGlyphIndexFromCodePoint(s_font, cp);
        charWidthInfo_s *cw = C2D_FontGetCharWidthInfo(s_font, idx);
        if (cw) {
            return (float)cw->charWidth * scale;
        }
    }
    CtrXfontId xf = CTR_XFONT_STD;
    int xg = -1;
    if (xfont_find_cp(cp, &xf, &xg)) {
        float xf_scale = xfont_scale_for_px(xf, target_px);
        return ctr_xfont_draw_glyph(xf, xg, 0.0f, 0.0f, 0.5f, xf_scale, xf_scale, 0.0f, 0U, true);
    }
    if (s_font) {
        int idx = C2D_FontGlyphIndexFromCodePoint(s_font, cp);
        charWidthInfo_s *cw = C2D_FontGetCharWidthInfo(s_font, idx);
        if (cw) {
            return (float)cw->charWidth * scale;
        }
        FINF_s *finf = C2D_FontGetInfo(s_font);
        if (finf && finf->defaultWidth.charWidth > 0) {
            return (float)finf->defaultWidth.charWidth * scale;
        }
    }
    return 7.0f;
}

void ui_c2d_reload_font(void) {
    /* Strict ctr-i18n citro2d safe hot-reload order:
     * 1. Clear C2D_TextBuf before freeing old font (prevents dangling glyph texture pointers).
     * 2. Free old C2D_Font.
     * 3. Load best font for active locale via ctr-i18n Layer 3 chain. */
    if (s_tbuf) {
        C2D_TextBufClear(s_tbuf);
    }
    if (s_font) {
        C2D_FontFree(s_font);
        s_font = NULL;
    }

    s_font_fb_idx = -1;
#ifdef POCKLET_APPLET
    char pocklet_font[POCKLET_PATH_MAX];
    const char *pocklet_fallbacks[2];
    size_t fb_count = 0u;
    pocklet_fallbacks[fb_count++] = "sdmc:/3ds/wifi-manager/fonts/ui.bcfnt";
    if (pocklet_fs_data_path(pocklet_font, sizeof(pocklet_font),
                             "com.unfly.3ds-wifi-manager", "fonts/ui.bcfnt")) {
        pocklet_fallbacks[fb_count++] = pocklet_font;
    }
    s_font = ctr_i18n_c2d_load_font_chain_ex(
        ctr_i18n_active_code(),
        pocklet_fallbacks,
        fb_count,
        &s_font_fb_idx);
#else
    s_font = ctr_i18n_c2d_load_font_chain_ex(
        ctr_i18n_active_code(),
        k_fallback_fonts,
        sizeof(k_fallback_fonts) / sizeof(k_fallback_fonts[0]),
        &s_font_fb_idx);
#endif

    s_line_feed = 30.0f;
    if (s_font) {
        C2D_FontSetFilter(s_font, GPU_LINEAR, GPU_LINEAR);
        FINF_s *finf = C2D_FontGetInfo(s_font);
        if (finf && finf->lineFeed > 0) {
            s_line_feed = (float)finf->lineFeed;
        }
    }
}

bool ui_c2d_init(void) {
    if (s_ready) return true;

    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();

    s_top  = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    s_bot  = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    s_tbuf = C2D_TextBufNew(UI_C2D_TEXTBUF_GLYPHS);

    s_ready = (s_top != NULL && s_bot != NULL && s_tbuf != NULL);
    if (s_ready) {
#ifdef POCKLET_APPLET
        /* Read-only shared cache mode: zero NAND mount permissions, safe for 1.5 MiB linear heap. */
        s_xfont_ready = pocklet_xfont_init_applet();
#else
        CtrXfontConfig xf_cfg;
        ctr_xfont_config_default(&xf_cfg);
        s_xfont_ready = ctr_xfont_init(&xf_cfg);
#endif
        ui_c2d_reload_font();
    }
    return s_ready;
}

void ui_c2d_exit(void) {
    if (s_xfont_ready) {
#ifdef POCKLET_APPLET
        pocklet_xfont_exit();
#else
        ctr_xfont_exit();
#endif
        s_xfont_ready = false;
    }
    if (s_tbuf) {
        C2D_TextBufClear(s_tbuf);
    }
    if (s_font) {
        C2D_FontFree(s_font);
        s_font = NULL;
    }
    if (s_tbuf) {
        C2D_TextBufDelete(s_tbuf);
        s_tbuf = NULL;
    }
    s_top   = NULL;
    s_bot   = NULL;
    if (s_ready) {
        C2D_Fini();
        C3D_Fini();
        s_ready = false;
    }
}

int ui_c2d_font_source(void) {
    return s_font_fb_idx;
}

const char *ui_c2d_font_source_label(void) {
    if (s_font_fb_idx == 0) return TR(STR_FONT_SRC_SD);
    if (s_font_fb_idx == 1) return TR(STR_FONT_SRC_ROM);
    return TR(STR_FONT_SRC_SYS);
}

bool ui_c2d_font_supports_active(void) {
    return (s_font_fb_idx >= 0) ||
           ctr_i18n_c2d_font_supports_lang(s_font, ctr_i18n_active_code());
}

void ui_c2d_set_theme(UiThemeId id) {
    s_theme_id = (id == UI_THEME_LIGHT) ? UI_THEME_LIGHT : UI_THEME_DARK;
}

UiThemeId ui_c2d_get_theme(void) {
    return s_theme_id;
}

const UiTheme *ui_c2d_theme(void) {
    return (s_theme_id == UI_THEME_LIGHT) ? &k_theme_light : &k_theme_dark;
}

void ui_c2d_frame_begin(void) {
    if (!s_ready) return;
    if (s_xfont_ready) {
#ifdef POCKLET_APPLET
        pocklet_xfont_frame();
#else
        ctr_xfont_frame();
#endif
    }
    C2D_TextBufClear(s_tbuf);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
}

void ui_c2d_scene_top(u32 clear_color) {
    if (!s_ready) return;
    C2D_TargetClear(s_top, clear_color);
    C2D_SceneBegin(s_top);
}

void ui_c2d_scene_bottom(u32 clear_color) {
    if (!s_ready) return;
    C2D_TargetClear(s_bot, clear_color);
    C2D_SceneBegin(s_bot);
}

void ui_c2d_frame_end(void) {
    if (!s_ready) return;
    C3D_FrameEnd(0);
}

void ui_c2d_fill_rect(float x, float y, float w, float h, u32 color) {
    if (w <= 0.0f || h <= 0.0f) return;
    C2D_DrawRectSolid(x, y, 0.5f, w, h, color);
}

void ui_c2d_draw_rect_outline(float x, float y, float w, float h, u32 color) {
    if (w <= 0.0f || h <= 0.0f) return;
    C2D_DrawRectSolid(x, y, 0.5f, w, 1.0f, color);
    C2D_DrawRectSolid(x, y + h - 1.0f, 0.5f, w, 1.0f, color);
    C2D_DrawRectSolid(x, y, 0.5f, 1.0f, h, color);
    C2D_DrawRectSolid(x + w - 1.0f, y, 0.5f, 1.0f, h, color);
}

void ui_c2d_draw_card(float x, float y, float w, float h, u32 bg, u32 border) {
    ui_c2d_fill_rect(x, y, w, h, bg);
    ui_c2d_draw_rect_outline(x, y, w, h, border);
}

void ui_c2d_draw_badge(float x, float y, float w, float h,
                       u32 bg, u32 border, u32 fg, const char *label) {
    ui_c2d_draw_card(x, y, w, h, bg, border);
    ui_c2d_draw_centered(x, y, w, h, UI_FONT_XS, fg, label);
}

void ui_c2d_draw_progress(float x, float y, float w, float h,
                          float prog, u32 fg, u32 bg, u32 bd) {
    if (prog < 0.0f) prog = 0.0f;
    if (prog > 1.0f) prog = 1.0f;
    ui_c2d_fill_rect(x, y, w, h, bg);
    ui_c2d_draw_rect_outline(x, y, w, h, bd);
    if (w > 4.0f && h > 4.0f) {
        ui_c2d_fill_rect(x + 2.0f, y + 2.0f, (w - 4.0f) * prog, h - 4.0f, fg);
    }
}

void ui_c2d_draw_wifi_bars(float x, float y, u32 strength, bool online) {
    const UiTheme *th = ui_c2d_theme();
    u32 active = online ? th->wifi_on : th->wifi_off;
    u32 dim    = th->wifi_dim;
    static const float heights[3] = { 4.0f, 8.0f, 12.0f };
    for (int i = 0; i < 3; i++) {
        bool lit = online && (strength >= (u32)(i + 1) || (strength == 0 && i == 0));
        float bh = heights[i];
        ui_c2d_fill_rect(x + i * 5.0f, y + (12.0f - bh), 3.0f, bh, lit ? active : dim);
    }
}

float ui_c2d_measure_text(const char *utf8, float target_px) {
    if (!utf8 || !utf8[0]) return 0.0f;
    float scale = font_scale_for_px(target_px);
    float w = 0.0f;
    const char *p = utf8;
    while (*p) {
        u32 cp = next_utf8_cp(&p);
        if (!cp || cp == '\n') break;
        if (cp == '\r') continue;
        w += glyph_advance(cp, target_px, scale);
    }
    return w;
}

static void draw_c2d_slice(float x, float y, float scale, u32 color, const char *s, size_t len) {
    if (!s || len == 0U || !s_tbuf) return;
    char stack_buf[128];
    char *tmp = (len < sizeof(stack_buf)) ? stack_buf : (char *)malloc(len + 1U);
    if (!tmp) return;
    memcpy(tmp, s, len);
    tmp[len] = '\0';

    C2D_Text txt;
    if (s_font) {
        C2D_TextFontParse(&txt, s_font, s_tbuf, tmp);
    } else {
        C2D_TextParse(&txt, s_tbuf, tmp);
    }
    C2D_TextOptimize(&txt);
    C2D_DrawText(&txt, C2D_WithColor, x, y, 0.5f, scale, scale, color);
    if (tmp != stack_buf) free(tmp);
}

static void draw_parsed_str(float x, float y, float target_px, float scale, u32 color, const char *s) {
    if (!s || !s[0] || !s_tbuf) return;

    /* Fast path: when xfont is inactive or all glyphs exist in s_font, draw in one C2D run */
    bool needs_xfont = false;
    if (s_xfont_ready) {
        const char *scan = s;
        while (*scan) {
            u32 cp = next_utf8_cp(&scan);
            if (!cp) break;
            if (!font_has_cp(cp) && xfont_find_cp(cp, NULL, NULL)) {
                needs_xfont = true;
                break;
            }
        }
    }

    if (!needs_xfont) {
        C2D_Text txt;
        if (s_font) {
            C2D_TextFontParse(&txt, s_font, s_tbuf, s);
        } else {
            C2D_TextParse(&txt, s_tbuf, s);
        }
        C2D_TextOptimize(&txt);
        C2D_DrawText(&txt, C2D_WithColor, x, y, 0.5f, scale, scale, color);
        return;
    }

    /* Mixed-script path: batch s_font runs and stream missing CJK/KR glyphs via ctr-xfont */
    float cur_x    = x;
    float base_px  = font_baseline_px(scale);
    const char *p  = s;
    const char *run_start = p;
    float run_w    = 0.0f;

    while (*p) {
        const char *prev = p;
        u32 cp = next_utf8_cp(&p);
        if (!cp) break;

        if (!font_has_cp(cp)) {
            CtrXfontId xf = CTR_XFONT_STD;
            int xg = -1;
            if (xfont_find_cp(cp, &xf, &xg)) {
                if (prev > run_start) {
                    draw_c2d_slice(cur_x, y, scale, color, run_start, (size_t)(prev - run_start));
                    cur_x += run_w;
                }
                float xf_scale = xfont_scale_for_px(xf, target_px);
                cur_x += ctr_xfont_draw_glyph(xf, xg, cur_x, y, 0.5f, xf_scale, xf_scale,
                                              base_px, color, false);
                run_start = p;
                run_w = 0.0f;
                continue;
            }
        }

        run_w += glyph_advance(cp, target_px, scale);
    }

    if (p > run_start) {
        draw_c2d_slice(cur_x, y, scale, color, run_start, (size_t)(p - run_start));
    }
}

void ui_c2d_draw_line(float x, float y, float max_w, float target_px, u32 color, const char *utf8) {
    if (!utf8 || !utf8[0] || max_w <= 0.0f) return;
    float scale = font_scale_for_px(target_px);

    /* Fast path: check whether string fits without newline or clipping */
    float total_w = 0.0f;
    bool has_nl = false;
    const char *p = utf8;
    while (*p) {
        u32 cp = next_utf8_cp(&p);
        if (cp == '\n' || cp == '\r') {
            has_nl = true;
            break;
        }
        total_w += glyph_advance(cp, target_px, scale);
    }

    if (!has_nl && total_w <= max_w) {
        draw_parsed_str(x, y, target_px, scale, color, utf8);
        return;
    }

    /* Truncate cleanly at UTF-8 codepoint boundary with ".." ellipsis */
    float ell_w = glyph_advance('.', target_px, scale) * 2.0f;
    bool clip   = (total_w > max_w);
    float limit = clip ? (max_w - ell_w) : max_w;
    if (limit < 0.0f) limit = 0.0f;

    char buf[256];
    size_t pos = 0;
    float cur_w = 0.0f;
    p = utf8;
    while (*p) {
        const char *before = p;
        u32 cp = next_utf8_cp(&p);
        if (!cp || cp == '\n') break;
        if (cp == '\r') continue;
        float adv = glyph_advance(cp, target_px, scale);
        if (cur_w + adv > limit) {
            break;
        }
        size_t bytes = (size_t)(p - before);
        if (pos + bytes + 4 >= sizeof(buf)) break;
        memcpy(buf + pos, before, bytes);
        pos += bytes;
        cur_w += adv;
    }
    if (clip && pos + 3 < sizeof(buf)) {
        buf[pos++] = '.';
        buf[pos++] = '.';
    }
    buf[pos] = '\0';
    draw_parsed_str(x, y, target_px, scale, color, buf);
}

void ui_c2d_draw_centered(float x, float y, float w, float h, float target_px, u32 color, const char *utf8) {
    if (!utf8 || !utf8[0]) return;
    float max_w = w - 6.0f;
    if (max_w < 4.0f) max_w = w;
    float tw = ui_c2d_measure_text(utf8, target_px);
    float draw_w = (tw > max_w) ? max_w : tw;
    float tx = x + (w - draw_w) * 0.5f;
    float ty = y + (h - target_px) * 0.5f;
    ui_c2d_draw_line(tx, ty, max_w, target_px, color, utf8);
}

float ui_c2d_draw_text_wrapped(float x, float y, float max_w, float target_px, float line_step, u32 color, const char *utf8) {
    if (!utf8 || !utf8[0] || max_w <= 0.0f) return y;
    float scale = font_scale_for_px(target_px);
    float cy = y;
    const char *p = utf8;

    while (*p && cy + target_px <= 240.0f) {
        char line[256];
        size_t pos = 0;
        float cur_w = 0.0f;

        while (*p) {
            const char *before = p;
            u32 cp = next_utf8_cp(&p);
            if (cp == '\r') continue;
            if (cp == '\n') break;
            float adv = glyph_advance(cp, target_px, scale);
            if (pos > 0 && cur_w + adv > max_w) {
                p = before;
                break;
            }
            size_t bytes = (size_t)(p - before);
            if (pos + bytes + 1 >= sizeof(line)) {
                p = before;
                break;
            }
            memcpy(line + pos, before, bytes);
            pos += bytes;
            cur_w += adv;
        }
        line[pos] = '\0';
        if (pos > 0) {
            draw_parsed_str(x, cy, target_px, scale, color, line);
        }
        cy += line_step;
    }
    return cy;
}

void ui_c2d_draw_topbar_status(bool mcu_ready) {
    const UiTheme *th = ui_c2d_theme();
    u8 bat = 0;
    u8 chg = 0;
    if (mcu_ready) {
        MCUHWC_GetBatteryLevel(&bat);
    }
    PTMU_GetBatteryChargeState(&chg);
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char rt[32];
    if (mcu_ready) {
        snprintf(rt, sizeof(rt), "%02d:%02d %u%%%s",
                 tm ? tm->tm_hour : 0, tm ? tm->tm_min : 0, (unsigned)bat, chg ? "+" : "");
    } else {
        snprintf(rt, sizeof(rt), "%02d:%02d%s",
                 tm ? tm->tm_hour : 0, tm ? tm->tm_min : 0, chg ? "+" : "");
    }
    float tw = ui_c2d_measure_text(rt, UI_FONT_SM);
    float tx = 392.0f - tw;
    if (tx < 306.0f) tx = 306.0f;
    ui_c2d_draw_line(tx, 5.0f, 396.0f - tx, UI_FONT_SM,
                     chg ? th->topbar_chg : th->topbar_norm, rt);
}
