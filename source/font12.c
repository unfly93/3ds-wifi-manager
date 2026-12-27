#include "font12.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct __attribute__((packed)) {
    char magic[8];
    u32  glyph_count;
    u32  reserved;
} Fnt12Header;

typedef struct __attribute__((packed)) {
    u32 codepoint;
    u32 data_offset;
    u8  advance;
    u8  pad[3];
} Fnt12Entry;

static u8               *s_blob    = NULL;
static u32               s_count   = 0;
static const Fnt12Entry *s_entries = NULL;
static const u16        *s_bitmaps = NULL;

bool font12_init(const char *romfs_path) {
    if (!romfs_path) return false;
    FILE *fp = fopen(romfs_path, "rb");
    if (!fp) return false;

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return false;
    }
    long sz = ftell(fp);
    if (sz < (long)sizeof(Fnt12Header)) {
        fclose(fp);
        return false;
    }
    rewind(fp);

    s_blob = (u8 *)malloc((size_t)sz);
    if (!s_blob || fread(s_blob, 1, (size_t)sz, fp) != (size_t)sz) {
        free(s_blob);
        s_blob = NULL;
        fclose(fp);
        return false;
    }
    fclose(fp);

    const Fnt12Header *h = (const Fnt12Header *)s_blob;
    if (memcmp(h->magic, "FNT12", 5) != 0) {
        free(s_blob);
        s_blob = NULL;
        return false;
    }

    s_count   = h->glyph_count;
    s_entries = (const Fnt12Entry *)(s_blob + sizeof(Fnt12Header));
    s_bitmaps = (const u16 *)(s_blob + sizeof(Fnt12Header) + (size_t)s_count * sizeof(Fnt12Entry));
    return true;
}

void font12_exit(void) {
    free(s_blob);
    s_blob    = NULL;
    s_count   = 0;
    s_entries = NULL;
    s_bitmaps = NULL;
}

bool font12_is_ready(void) {
    return s_blob != NULL && s_count > 0;
}

static inline void put_px(u8 *fb, int sw, int x, int y, u8 b, u8 g, u8 r) {
    if ((unsigned)x >= (unsigned)sw || (unsigned)y >= 240U) return;
    u8 *p = fb + ((x * 240 + (239 - y)) * 3);
    p[0] = b;
    p[1] = g;
    p[2] = r;
}

void fb_fill_rect(gfxScreen_t scr, int x, int y, int w, int h, u32 col) {
    if (w <= 0 || h <= 0) return;
    int sw = (scr == GFX_TOP) ? 400 : 320;
    u8 *fb = gfxGetFramebuffer(scr, GFX_LEFT, NULL, NULL);
    if (!fb) return;

    int x0 = (x < 0) ? 0 : x;
    int y0 = (y < 0) ? 0 : y;
    int x1 = (x + w > sw) ? sw : (x + w);
    int y1 = (y + h > 240) ? 240 : (y + h);
    if (x0 >= x1 || y0 >= y1) return;

    u8 r = (u8)((col >> 16) & 0xFF);
    u8 g = (u8)((col >> 8) & 0xFF);
    u8 b = (u8)(col & 0xFF);

    for (int cx = x0; cx < x1; cx++) {
        u8 *p = fb + (cx * 240 + (239 - (y1 - 1))) * 3;
        for (int cy = y1 - 1; cy >= y0; cy--) {
            p[0] = b;
            p[1] = g;
            p[2] = r;
            p += 3;
        }
    }
}

void fb_draw_rect_outline(gfxScreen_t scr, int x, int y, int w, int h, u32 col) {
    if (w <= 0 || h <= 0) return;
    fb_fill_rect(scr, x, y, w, 1, col);
    fb_fill_rect(scr, x, y + h - 1, w, 1, col);
    fb_fill_rect(scr, x, y, 1, h, col);
    fb_fill_rect(scr, x + w - 1, y, 1, h, col);
}

void fb_draw_card(gfxScreen_t screen, int x, int y, int w, int h, u32 bg, u32 border) {
    fb_fill_rect(screen, x, y, w, h, bg);
    fb_draw_rect_outline(screen, x, y, w, h, border);
}

void fb_draw_progress(gfxScreen_t scr, int x, int y, int w, int h,
                      float prog, u32 fg, u32 bg, u32 bd) {
    if (prog < 0.0f) prog = 0.0f;
    if (prog > 1.0f) prog = 1.0f;
    fb_fill_rect(scr, x, y, w, h, bg);
    fb_draw_rect_outline(scr, x, y, w, h, bd);
    if (w > 4 && h > 4) {
        fb_fill_rect(scr, x + 2, y + 2, (int)((w - 4) * prog), h - 4, fg);
    }
}

void fb_draw_wifi_bars(gfxScreen_t screen, int x, int y, u32 strength, bool online) {
    u32 active = online ? RGB8(52, 211, 153) : RGB8(71, 85, 105);
    u32 dim    = RGB8(51, 65, 85);
    int heights[3] = { 4, 8, 12 };
    for (int i = 0; i < 3; i++) {
        bool lit = online && (strength >= (u32)(i + 1) || (strength == 0 && i == 0));
        int bh = heights[i];
        fb_fill_rect(screen, x + i * 5, y + (12 - bh), 3, bh, lit ? active : dim);
    }
}

static const Fnt12Entry *find_glyph(u32 cp) {
    u32 lo = 0, hi = s_count;
    while (lo < hi) {
        u32 mid = lo + ((hi - lo) >> 1);
        if (s_entries[mid].codepoint == cp) return &s_entries[mid];
        if (s_entries[mid].codepoint < cp) lo = mid + 1;
        else hi = mid;
    }
    return NULL;
}

static u32 next_utf8(const char **p) {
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
        *p = (const char *)(s + 3);
        return 0xFFFD;
    }
    *p = (const char *)s;
    return 0xFFFD;
}

static void draw_glyph(u8 *fb, int sw, int cx, int cy, const Fnt12Entry *e, u8 r, u8 g, u8 b) {
    if (!e) return;
    const u16 *rows = s_bitmaps + (e->data_offset / 2);
    for (int ry = 0; ry < 12; ry++) {
        u16 m = rows[ry];
        if (!m) continue;
        for (int rx = 0; rx < e->advance; rx++) {
            if (m & (1U << (15 - rx))) {
                put_px(fb, sw, cx + rx, cy + ry, b, g, r);
            }
        }
    }
}

int font12_measure_text(const char *utf8) {
    if (!utf8 || !s_blob) return 0;
    int width = 0;
    const char *p = utf8;
    while (*p) {
        u32 cp = next_utf8(&p);
        if (!cp || cp == '\n') break;
        if (cp == '\r') continue;
        const Fnt12Entry *e = find_glyph(cp);
        if (!e) e = find_glyph('?');
        width += e ? e->advance : 6;
    }
    return width;
}

int font12_draw_text(gfxScreen_t scr, int x, int y, int max_w, u32 col, const char *utf8) {
    if (!utf8 || !s_blob) return y;
    int sw = (scr == GFX_TOP) ? 400 : 320;
    if (x < 0) x = 0;
    if (max_w <= 0 || x + max_w > sw) max_w = sw - x;
    u8 *fb = gfxGetFramebuffer(scr, GFX_LEFT, NULL, NULL);
    if (!fb) return y;

    u8 r = (u8)((col >> 16) & 0xFF);
    u8 g = (u8)((col >> 8) & 0xFF);
    u8 b = (u8)(col & 0xFF);

    int cx = x, cy = y;
    const char *p = utf8;
    while (*p) {
        u32 cp = next_utf8(&p);
        if (!cp) break;
        if (cp == '\r') continue;
        if (cp == '\n') {
            cx = x;
            cy += 15;
            if (cy + 12 > 240) break;
            continue;
        }
        const Fnt12Entry *e = find_glyph(cp);
        if (!e) e = find_glyph('?');
        int adv = e ? e->advance : 6;
        if (cx - x + adv > max_w) {
            cx = x;
            cy += 15;
            if (cy + 12 > 240) break;
        }
        draw_glyph(fb, sw, cx, cy, e, r, g, b);
        cx += adv;
    }
    return cy + 15;
}

void font12_draw_line(gfxScreen_t scr, int x, int y, int max_w, u32 col, const char *utf8) {
    if (!utf8 || !s_blob || max_w <= 0) return;
    int sw = (scr == GFX_TOP) ? 400 : 320;
    if (x < 0) x = 0;
    if (x + max_w > sw) max_w = sw - x;
    u8 *fb = gfxGetFramebuffer(scr, GFX_LEFT, NULL, NULL);
    if (!fb) return;

    u8 r = (u8)((col >> 16) & 0xFF);
    u8 g = (u8)((col >> 8) & 0xFF);
    u8 b = (u8)(col & 0xFF);

    const Fnt12Entry *dot = find_glyph('.');
    int dot_adv = dot ? dot->advance : 4;
    int ell_w   = dot_adv * 2;

    int total_w = font12_measure_text(utf8);
    bool clip   = (total_w > max_w);
    int limit   = clip ? (max_w - ell_w) : max_w;

    int cx = x;
    const char *p = utf8;
    while (*p) {
        u32 cp = next_utf8(&p);
        if (!cp || cp == '\n') break;
        if (cp == '\r') continue;
        const Fnt12Entry *e = find_glyph(cp);
        if (!e) e = find_glyph('?');
        int adv = e ? e->advance : 6;
        if (cx - x + adv > limit) {
            if (clip && dot) {
                draw_glyph(fb, sw, cx, y, dot, r, g, b);
                draw_glyph(fb, sw, cx + dot_adv, y, dot, r, g, b);
            }
            break;
        }
        draw_glyph(fb, sw, cx, y, e, r, g, b);
        cx += adv;
    }
}

void font12_draw_centered(gfxScreen_t screen, int x, int y, int w, int h, u32 color, const char *utf8) {
    int tw = font12_measure_text(utf8);
    int tx = x + (w - tw) / 2;
    if (tx < x + 4) tx = x + 4;
    int ty = y + (h - 12) / 2;
    font12_draw_line(screen, tx, ty, w - 8, color, utf8);
}

void fb_draw_topbar_status(bool mcu_ready) {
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
    int tw = font12_measure_text(rt);
    int tx = 392 - tw;
    if (tx < 310) tx = 310;
    font12_draw_line(GFX_TOP, tx, 6, 396 - tx,
                     chg ? RGB8(134, 239, 172) : RGB8(230, 240, 255), rt);
}
