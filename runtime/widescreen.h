/* Widescreen support for the field (widescreen.c). Game thread only. */
#pragma once

#include <stdint.h>

/* Before a frame is drawn: in the field, writes the background map columns the top screen's margins show
 * (margin columns each side, and rows above and below when zoomed out) and widens the sprite renderer's view to
 * them; elsewhere (or margin 0) puts the view back to the DS screen. limit: the columns a side actually shown, to
 * keep the view within the room's ends; 0 lets it pass them. limit_rows: the same for the rows above and below.
 * fill (Fill screen sides on): only at the ends beyond which the map is the void, with nothing to fill. steam (Steam room
 * edges on): with the Steam release's edges beside the room, as far as they go (ws_view_span). */
void ws_fill_margins(int margin, int rows, int limit, int limit_rows, int fill, int steam);
/* This frame's shift of the view from the camera at the room's ends (pixels, 0 normally), and the BGs that move by it. */
void ws_view_shift(int *x, int *y, int *bgs);
void ws_view_lead(int *x, int *y); /* the camera the BGs show, past the one the shift was found for */
void ws_hold_scene(int bgs);
int ws_omen_scene(void); /* the Black Omen appearing over the Earth (location 0x1f6) is shown */
void ws_omen_rows(void); /* game thread, before the attract mode's: the Earth's rows past the DS screen */
int ws_omen_kept(int x); /* BG2's column x (0..255) shows the Omen's own picture, not a column past its sides the wave brings in */
int ws_sun_shrine(void); /* the Sun Shrine of 2300 A.D. (location 0xff) is shown */
int ws_lucca_beam(void); /* Lucca's house (location 0x004) is shown */
int ws_elevator(void); /* the elevator's room (2300 A.D., location 0x7f) is shown */
int ws_lavos_lasers(void); /* Lavos's battle (location 0x1db) is shown: his lasers' window fixes */
/* BG bg's share of that shift: a layer scrolling at its own rate to the room's moves by as much of it. */
void ws_bg_shift(int bg, int *x, int *y);
int ws_drift_dy(int bg); /* rows a layer drifting on its own is drawn beyond the game's scroll */
int ws_streamed_bgs(void); /* drifting BGs the game streams rows into: their ring past the screen is old */
int ws_drift_bgs(void);  /* the BGs drifting on their own (bit per BG): no room layers */
/* How far this frame's sprites in the world are to be moved to go with that shift. */
void ws_sprite_lag(int *x, int *y);
/* Columns the game's sprite coordinates are shifted by (the widened view's left margin; 0 normally). */
int ws_sprite_origin(void);
/* Rows they are shifted by (the widened view's rows above the screen; 0 normally). */
int ws_sprite_rows(void);
/* Zoom out on the world map: a sprite's 8-bit Y from this row up means 256 less. */
int ws_world_sprite_limit(int rows);
/* Zoom out: bits of a sprite's attribute 1 (unused without rotation): its Y is 256 too high (it starts above the
 * view); it is in screen coordinates (the UI, not shifted by the rows). */
#define WS_OAM_ABOVE 0x200u
#define WS_OAM_UI 0x400u
/* With WS_OAM_UI: a UI object placed at an actor's place (the battle's "Miss!", damage), not part of a box. */
#define WS_OAM_PLACED 0x800u
/* In the field: the top screen's columns the room covers, x0..x1-1 (beyond them, other rooms or its map
 * repeated); 0 elsewhere. */
int ws_seen_pictures(void); /* pictures seen in this room not blended over it: reflected, never an overlay */
int ws_zoom_bgs(void);
void ws_zoom_sun(int *x0, int *x1); /* the scaled sky's sun: its screen columns */ /* BGs scaled to cover the view whatever else they are */
int ws_room_span(int *x0, int *x1);
/* The columns the view shows of the room: its own, with the Steam release's edges beside them while they are drawn
 * (steam: Import extended maps on, in ws_fill_margins). */
int ws_view_span(int *x0, int *x1);
/* BG bg shows the Steam release's room edges this frame: *x, *y the world pixel at the screen's top-left on it (the
 * view's shift at a room's end in it). */
int ws_steam_bg(int bg, int *x, int *y);
/* A BG holding a layer of the edges that repeats into the margins instead (not drawn with them): the room's world
 * origin (layer 0's), where to look up the edges' tiles of its layer. */
int ws_steam_repeat(int bg, int *x, int *y);
/* A BG's map zoomed by the scene beside the screen: the cell its steps reach for the screen's pixel sx, sy (the BG's
 * world pixel wx, wy moved there): 1 the zoomed map's entry, 2 the room's edges at wx, wy; 0 not zoomed. */
int ws_map_zoom(int bg, int sx, int sy, int *wx, int *wy, uint16_t *entry);
/* The BG whose room layer bg shows: the zoomed BG for a still copy of its map, else bg. */
int ws_map_source(int bg);
/* The scene has moved layer 0 off layer 1 (they share a camera): the Steam release's edges, whose BGs split the
 * room's layers as they stand together, leave the room map's tiles where they have none. */
int ws_layers_apart(void);
/* The row y (world pixels on BG bg) the Steam release's edges are read at: a sky's filler rows take its picture's. */
int ws_steam_y(int bg, int y);
int ws_layer1_fixed(void); /* layer 1 (BG3) is a picture fixed to the screen, its edges at its own place */
/* In the field: the rows the room covers, y0..y1-1 from the top of the DS screen; 0 elsewhere. */
int ws_room_rows(int *y0, int *y1);
/* Zoomed out, the room has fewer rows than the view: the rows beyond it are black bands. */
int ws_short_room(void);
/* In the field: the BGs (bit per BG) whose 256 columns repeat into the margins, in a room one screen wide where
 * they scroll on their own (beyond the room the other BGs are then empty); 0 otherwise. */
int ws_repeat_bgs(void);
int ws_free_bgs(void); /* the BGs on a map of their own, off the room's layers for good */
/* The BGs filled beyond the screen from the room's own layers (bit per BG): the room, never a picture on the screen. */
int ws_filled_bgs(void);
int ws_bg_row_period(int bg);
/* In the field: the BGs whose own map goes on beyond the screen's sides with the picture (Lavos's ripples), drawn as
 * they are there, also beyond the room's ends; 0 otherwise. */
int ws_wide_picture_bgs(void);
/* In the field: the BGs (bit per BG: BG0, BG3) at scroll 0 that hold a picture of their own, not the room map's
 * layer (the prison bridge's sky); their margins show the screen reflected. 0 otherwise. */
int ws_picture_bgs(void);
int ws_ring_bgs(void); /* of those, the ones whose rows go on in their own map past the screen's top and bottom */
/* The world map's clouds (BG0, scrolled to hofs, vofs this frame): where its drift counter places them between
 * whole pixels, in screen pixels (*dx right, *dy down); 0 when they are not drifting. Once per frame. */
int ws_world_clouds(uint16_t hofs, uint16_t vofs, float *dx, float *dy);
/* Zeal's clouds (BG2, behind the islands), scrolled to hofs this frame: how far right of their whole pixels they are;
 * 0 when they do not drift. */
int ws_world_sea(uint16_t hofs, float *dx);
/* The attract mode's flight over Zeal (0: not in it): the view's place on from its whole pixels, its speed and that of
 * the clouds over the land, in pixels a frame. */
int ws_world_pan(float *at, float *speed, float *sea);
/* The field's drifting fog (BG0) between its whole pixels, as ws_world_clouds: 0 when there is none. */
int ws_field_fog(uint16_t hofs, uint16_t vofs, float *dx, float *dy);
/* A one-screen room holding a radial picture centred in it: the room's rectangle in screen coordinates (the camera's,
 * x1 and y1 exclusive). */
typedef struct WsRadial { int x0, y0, x1, y1; } WsRadial;
/* In the field: the BGs of a one-screen room holding such a picture (Lavos's core), with *r; 0 otherwise. */
int ws_radial(WsRadial *r);
/* BGs pinned to a place of the room (*x: its column on the DS screen): left of it their picture, from its map, scaled
 * about it to the view's left side (a bit per BG). *left, *top: the picture's place in its map at the DS screen's
 * top-left (pixels); *map: its entries, 64 columns by 64 rows. */
int ws_screen_bgs(int *x, int *art, int *reach, int *top, const uint16_t **map);
/* The field camera's position in the room, or the world map's view in the world (pixels); 0 elsewhere. */
int ws_camera(int *x, int *y);
/* The same as this frame shows it, in the attract mode; else 0. */
int ws_shown_place(int *x, int *y);
/* The window positions of each line of the coming frame (WIN0H | WIN1H << 16), when the game's software HDMA
 * sets them line by line (battle effects, Magus's portal; a window it leaves alone keeps its register); else 0.
 * under: 1 on the lines the game blanked under the battle menu, given in h as the effect drew them. */
int ws_window_lines(uint32_t h[192], uint8_t under[192]);
/* The BGs (bit per BG) whose scroll the game's software HDMA sets line by line: an effect's own picture. */
int ws_hdma_bgs(void);
/* In a battle, 1 while its menu is at the bottom of the screen (Y moves it to the top and back), else 0. */
int ws_battle_menu_bottom(void);
/* 1 when it sets anything besides the windows line by line: a BG's scroll, another register, palette entries. */
int ws_hdma_effect(void);
/* Writes what the game's software HDMA writes before line `line` (registers, palette entries), keeping what was
 * there in *saved for ws_hdma_restore: to draw rows beyond the screen as that line. */
enum { WS_HDMA_MAX = 32, WS_HDMA_UNITS = 8 };
typedef struct WsHdmaWrite { uint32_t dst; int halves; uint16_t old[WS_HDMA_UNITS]; } WsHdmaWrite;
typedef struct WsHdmaSaved { int n; WsHdmaWrite w[WS_HDMA_MAX]; } WsHdmaSaved;
void ws_hdma_line(int line, WsHdmaSaved *saved);
/* The shortest period, in lines, of what the HDMA writes on lines top..bottom (the windows' channel left out),
 * checked over at least WS_PERIOD_LINES lines; 0 when there is none. skip (may be NULL): by line of the screen, not 0
 * where it is left out (a text box's lines). */
enum { WS_PERIOD_LINES = 16 };
int ws_hdma_period(int top, int bottom, const uint8_t *skip);
void ws_hdma_restore(const WsHdmaSaved *saved);
/* Save states: the copy of the room map battles use (an optional block). */
typedef struct RtStateIO RtStateIO;
void ws_state(RtStateIO *s);
void ws_reset(void); /* power-on (rt_boot) */
