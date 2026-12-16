/* The runtime's own panels, drawn as the game draws its menus: bevelled panels and frames on a SCREEN_W-wide
 * screen buffer (ABGR), in System Settings' colours (ui_panel.c). */
#ifndef EGG_UI_PANEL_H
#define EGG_UI_PANEL_H

#include <stdint.h>

typedef struct UiRect { int x, y, w, h; } UiRect;
typedef struct UiRgb { int r, g, b; } UiRgb;
/* A bevelled panel as the game draws them: outer edge, bright then dark rim, inner line, and a noisy fill
 * shading from top to bottom (colours measured on Game Settings). */
typedef struct UiStyle { UiRgb edge, rim_lit, rim_shade, inner_lit, inner_shade, fill_top, fill_bottom; int noise; } UiStyle;

extern const UiStyle UI_BAR, UI_BUTTON, UI_BUTTON_LIT; /* a bar; a button; the chosen button */

uint32_t ui_rgb(int r, int g, int b);
void ui_panel(uint32_t *s, UiRect r, const UiStyle *st);
void ui_frame(uint32_t *s, UiRect r, uint32_t color); /* a 2-pixel frame (the game's cursor) */
/* The same on a buffer stride pixels wide. */
void ui_panel_in(uint32_t *s, int stride, UiRect r, const UiStyle *st);
void ui_frame_in(uint32_t *s, int stride, UiRect r, uint32_t color);

/* A slider in r, at value of max: a groove filled in teal up to its knob, whose centre travels r.x + UI_SLIDER_PAD to
 * r.x + r.w - 1 - UI_SLIDER_PAD. lit: the chosen row's. */
#define UI_SLIDER_PAD 4
void ui_slider_in(uint32_t *s, int stride, UiRect r, int value, int max, int lit);

#define UI_WHITE ui_rgb(255, 255, 255)
#define UI_GREY ui_rgb(176, 176, 176)
#define UI_YELLOW ui_rgb(248, 240, 88) /* the game's chosen value */
#define UI_TEAL ui_rgb(24, 198, 173)   /* the game's cursor frame */

#endif
