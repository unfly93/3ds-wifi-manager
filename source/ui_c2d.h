#ifndef UI_C2D_H
#define UI_C2D_H

#include <3ds.h>
#include <citro2d.h>
#include <stdbool.h>
#include <stddef.h>

/* Standard visual line heights (normalized across system / SD / RomFS fonts) */
#define UI_FONT_XS  12.5f
#define UI_FONT_SM  13.5f
#define UI_FONT_MD  14.5f
#define UI_FONT_LG  15.5f

typedef enum {
    UI_THEME_DARK  = 0,
    UI_THEME_LIGHT = 1
} UiThemeId;

typedef struct {
    u32 top_bg;
    u32 bot_bg;
    u32 header_bg;
    u32 header_text;

    u32 card_bg;
    u32 card_alt;
    u32 card_bd;
    u32 card_hdr_bg;
    u32 card_target_bg;

    u32 btn_bg;
    u32 btn_bd;
    u32 btn_text;
    u32 dim_bg;
    u32 dim_bd;

    u32 blue_bg;
    u32 blue_bd;
    u32 green_bg;
    u32 green_bd;
    u32 purple_bg;
    u32 purple_bd;
    u32 amber_bg;
    u32 amber_bd;
    u32 teal_bg;
    u32 teal_bd;
    u32 red_bg;
    u32 red_bd;

    u32 svc_ok_bg;
    u32 badge_sd_bg;
    u32 badge_sd_bd;
    u32 badge_sd_text;
    u32 badge_slot_idle_bg;
    u32 badge_utf8_bg;
    u32 badge_utf8_bd;
    u32 badge_ascii_bg;
    u32 badge_ascii_bd;
    u32 badge_sec_sel_bg;
    u32 badge_sec_idle_bg;
    u32 badge_sec_idle_bd;
    u32 badge_text;
    u32 row_sel_text;

    u32 text_main;
    u32 text_sub;
    u32 text_muted;
    u32 text_ok;
    u32 text_info;
    u32 text_warn;
    u32 text_err;
    u32 text_cyan;

    u32 banner_bg;
    u32 move_banner_bg;
    u32 prog_fg;
    u32 prog_bg;
    u32 prog_bd;

    u32 scroll_track;
    u32 scroll_thumb;
    u32 wifi_on;
    u32 wifi_off;
    u32 wifi_dim;
    u32 topbar_norm;
    u32 topbar_chg;
} UiTheme;

/* Lifecycle & ctr-i18n Layer 3 smart font loader */
bool           ui_c2d_init(void);
void           ui_c2d_exit(void);
void           ui_c2d_reload_font(void);
int            ui_c2d_font_source(void); /* -1 = system, 0 = SD, 1 = RomFS */
const char    *ui_c2d_font_source_label(void);
bool           ui_c2d_font_supports_active(void);

/* Theme selection */
void           ui_c2d_set_theme(UiThemeId id);
UiThemeId      ui_c2d_get_theme(void);
const UiTheme *ui_c2d_theme(void);

/* Frame control */
void           ui_c2d_frame_begin(void);
void           ui_c2d_scene_top(u32 clear_color);
void           ui_c2d_scene_bottom(u32 clear_color);
void           ui_c2d_frame_end(void);

/* Primitives */
void           ui_c2d_fill_rect(float x, float y, float w, float h, u32 color);
void           ui_c2d_draw_rect_outline(float x, float y, float w, float h, u32 color);
void           ui_c2d_draw_card(float x, float y, float w, float h, u32 bg, u32 border);
void           ui_c2d_draw_badge(float x, float y, float w, float h,
                                 u32 bg, u32 border, u32 fg, const char *label);
void           ui_c2d_draw_progress(float x, float y, float w, float h,
                                    float progress, u32 fg, u32 bg, u32 border);
void           ui_c2d_draw_wifi_bars(float x, float y, u32 strength, bool online);
void           ui_c2d_draw_topbar_status(bool mcu_ready);

/* UTF-8 text rendering (auto-normalized height across system / SD / RomFS fonts) */
float          ui_c2d_measure_text(const char *utf8, float target_px);
void           ui_c2d_draw_line(float x, float y, float max_w, float target_px, u32 color, const char *utf8);
void           ui_c2d_draw_centered(float x, float y, float w, float h, float target_px, u32 color, const char *utf8);
float          ui_c2d_draw_text_wrapped(float x, float y, float max_w, float target_px, float line_step, u32 color, const char *utf8);

#endif /* UI_C2D_H */
