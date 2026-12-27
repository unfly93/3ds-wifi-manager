#ifndef FONT12_H
#define FONT12_H

#include <3ds.h>
#include <stdbool.h>
#include <stddef.h>

#define RGB8(r, g, b) (((u32)(r) << 16) | ((u32)(g) << 8) | ((u32)(b)))

bool font12_init(const char *romfs_path);
void font12_exit(void);
bool font12_is_ready(void);

/* Framebuffer drawing primitives (24-bit BGR column-major 3DS layout) */
void fb_fill_rect(gfxScreen_t screen, int x, int y, int w, int h, u32 color);
void fb_draw_rect_outline(gfxScreen_t screen, int x, int y, int w, int h, u32 color);
void fb_draw_card(gfxScreen_t screen, int x, int y, int w, int h, u32 bg, u32 border);
void fb_draw_progress(gfxScreen_t screen, int x, int y, int w, int h,
                      float progress, u32 fg, u32 bg, u32 border);
void fb_draw_wifi_bars(gfxScreen_t screen, int x, int y, u32 strength, bool online);
void fb_draw_topbar_status(bool mcu_ready);

/* UTF-8 text rendering (supports full CJK + ASCII from romfs:/font12.bin) */
int  font12_measure_text(const char *utf8);
int  font12_draw_text(gfxScreen_t screen, int x, int y, int max_w, u32 color, const char *utf8);
void font12_draw_line(gfxScreen_t screen, int x, int y, int max_w, u32 color, const char *utf8);
void font12_draw_centered(gfxScreen_t screen, int x, int y, int w, int h, u32 color, const char *utf8);

#endif /* FONT12_H */
