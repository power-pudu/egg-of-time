/* 2D graphics engines, VRAM banking and frame output. */
#pragma once

#include <stdint.h>

#define SCREEN_W 256
#define SCREEN_H 192
/* Widescreen: the top screen's engine can draw up to VIDEO_MARGIN_MAX columns beyond each side (21:9 at 192
 * rows: 448 = 256 + 2 * 96, plus the hidden columns camera smoothing slides into, VIDEO_SLIDE_MAX a side). */
#define VIDEO_SLIDE_MAX 8
/* And the hidden rows above and below it, for the vertical slide (part of Engine.rows, so within VIDEO_ROWS_MAX). */
#define VIDEO_SLIDE_ROWS 4
/* Camera smoothing glides each camera step over the frames since the previous step, up to this many. */
#define VIDEO_GLIDE_FRAMES 8
/* Zoom out draws wider still: the BG maps are 64 tile columns (512) wide, and a picture at a fine scroll shows one
 * tile column more than its columns / 8, so 504 is the most that does not show a tile column at both its edges. */
#define VIDEO_MARGIN_MAX ((504 - SCREEN_W) / 2)
#define VIDEO_LINE_MAX (SCREEN_W + 2 * VIDEO_MARGIN_MAX)
/* Zoom out's rows: the BG maps are 32 tile rows (256) tall, and a picture at a fine scroll shows one tile row more
 * than its rows / 8, so 248 is the most that does not show a tile row at both its edges. */
#define VIDEO_ROWS_MAX 248

/* The HD sources' palettes: palette RAM's 1024 colours, then 16 rows of 16 for letters the runtime draws (ss_letter). */
#define VIDEO_HD_OWN 0x40
#define VIDEO_HD_PALETTE (1024 + 256)

/* HD graphics mods: where a pixel's colour came from (video.c), to draw it again from HD art (display.c). */
typedef struct VideoHd {
    uint32_t tile;     /* gfxmod tile << 8 | texel x << 5 | texel y << 2 | hflip << 1 | vflip; 0: none (the colour stays) */
    uint8_t pal;       /* palette row | engine B << 4 | sprite palette << 5; or VIDEO_HD_OWN | a row of the lists' letters */
    uint8_t weight;    /* the texel's share of the colour, 0-16 */
    uint16_t added;    /* BGR555 added to it (blending, brightness) */
    uint16_t below;    /* BGR555 under it: shown where the HD art is transparent */
} VideoHd;
/* The shown screens' sources (as video_copy_frame's buffers) and the palette RAM of the frame. */
typedef struct VideoHdFrame { VideoHd *top, *bottom, *main, *party, *still, *ui; uint16_t *palette; int on; } VideoHdFrame;

/* VRAM as seen by the CPU (0x06000000-0x06FFFFFF); NULL where no bank is mapped. */
uint8_t *video_vram_ptr(uint32_t addr);
void video_vramcnt_written(void);
void video_affine_ref_written(int engine, int bg); /* BGxX/BGxY written: reload the internal reference */

void video_reset(void);
void video_render_line(int line); /* visible lines 0..191 */
int video_lines_drawn(void); /* game thread: since the start, skipped frames' not counted */
void video_end_frame(void);       /* start of VBlank: publish the finished frame */

/* Columns to draw beyond each side of the top screen from the next frame on (0 = none; any thread). */
void video_set_wide_margin(int margin);
/* Zoom out, in the field and the world map: rows to draw above and below the top screen and the columns each side
 * to draw then (rows 0: none; any thread). */
void video_set_zoom(int rows, int margin);
/* The most rows of the zoomed out picture the room on screen allows (0: no limit; any thread). */
void video_set_zoom_cap(int rows);
int video_zoom_cap(void);
/* Widescreen: in the field, the margins show the room's map repeated beyond a room narrower than the view
 * (1), or black (0, the default; any thread). */
void video_set_fill_sides(int on);
/* Frame skip (display.c's SET_FRAMESKIP): 0 off, 1 auto, 2-4 skip 1-3 of every 2-4 frames. */
void video_set_frameskip(int mode);
/* Widescreen: the Steam release's room edges beside the rooms that have them (steam_edges.c), as far as they go. */
void video_set_steam_edges(int on);
/* Game thread: the top screen's first line of the field's text box in the frame just drawn (SCREEN_H: no box). */
int video_box_top(void);
/* The bottom screen's map panel (SS_MAP_X.., single_screen.h) in the screen's coordinates: at each pixel what is on
 * top, its layer (0-3 BG, 4 OBJ, 5 backdrop) and colour (BGR555, before brightness), with the finished pixel (ABGR8888),
 * the BG palette and BG3's scroll, as the frame being shown by video_copy_frame had them. While buttons cover the panel,
 * the pixels are those of the map (BG1 and BG3) with the player's marker as it last was. Drawn while video_set_map is
 * on, in the field and on the world map (any thread), without the bottom screen. Host thread. */
typedef struct VideoBottomTop {
    uint16_t color[SCREEN_H][SCREEN_W];
    uint8_t layer[SCREEN_H][SCREEN_W];
    /* Under a sprite (the player's marker, a place's dot): the layer below it and its colour; elsewhere as above. */
    uint16_t under_color[SCREEN_H][SCREEN_W];
    uint8_t under_layer[SCREEN_H][SCREEN_W];
    uint32_t rgba[SCREEN_H][SCREEN_W];
    uint16_t palette[256];
    int bg3_hofs, bg3_vofs;
    uint32_t serial, map_serial; /* another when any of it changes; when what is under the sprites does (but for the brightness) */
} VideoBottomTop;
void video_set_map(int on);
/* Whether a window shows the bottom screen as it is (on until told): while not, the renderer draws only the rows of
 * it that the main screen reads (any thread). */
void video_set_bottom_shown(int on);
const VideoBottomTop *video_bottom_top(void);
/* The same panel's finished pixels as this frame drew them (NULL: it did not). Game thread. */
const uint32_t *video_map_drawn(void);
int video_touch_page(void); /* the copied frame has the modern bottom screen (mm_touch.h): of the DS one only the map is drawn. Host thread. */
/* Latest finished frame (ABGR8888): top screen, bottom screen (256x192 each), and the main screen of single
 * screen mode (single_screen.c; the top screen when that is off), *main_h rows (192, more when zoomed out) of the
 * returned width (up to VIDEO_LINE_MAX). Copies under a lock. */
/* ui (when *ui_on: zoomed out): the text box and the sprites in screen coordinates, 192 rows of the same width,
 * transparent (0) elsewhere, to show over main's middle rows (the screen's own) without camera smoothing's slide. */
/* party (when *party_on): the main screen's party layer, same size, transparent (0) where the party is not:
 * the sprites the camera follows, left out of main so camera smoothing slides only the scenery. */
/* still (when *still_on): the main screen's still layer, same size, transparent (0) elsewhere: the pixels of BGs
 * that hold still on screen while the room slides (the prison bridge's sky) and of the backdrop, left out of main
 * (transparent there) so camera smoothing slides only the room over them. */
/* hd (NULL: not wanted): the pixels' sources for HD graphics mods, when the frame has them (hd->on). */
/* Display thread: a tap at (x, y) of a one-screen main screen as last composed (single_screen.c), as SS_TAP_*: TOUCH
 * the bottom screen at *bx, *by (a pixel taken from it, traced back), MENU System Settings, or NONE (a pixel of the
 * top screen, or the field's wide picture). */
int video_main_tap(int x, int y, int *bx, int *by);
/* still_at: how the still layer is drawn: under the slid picture, not slid; or (over) over it, slid with it and
 * moved (x, y) pixels more (the world map's clouds between their whole pixels), its alpha the clouds' share. */
typedef struct VideoStill {
    int over; /* 2: under it, slid and moved so (Zeal's clouds) */
    float x, y;
    int pan; /* the attract mode's flight over Zeal: the picture's own slide and speeds (ws_world_pan), not the camera's steps */
    float pan_at, pan_speed, sea_speed;
} VideoStill;
int video_copy_frame(uint32_t *top, uint32_t *bottom, uint32_t *main, int *main_h, uint32_t *party, int *party_on, uint32_t *still,
                     int *still_on, VideoStill *still_at, uint32_t *ui, int *ui_on, VideoHdFrame *hd);
/* Zoomed out text Smaller: the UI layer is the zoomed picture's height, its boxes at its top and bottom (else the
 * DS screen's 192 rows; any thread). */
void video_set_ui_edges(int on);
/* Camera smoothing on: the field's camera-following sprites get the party layer (any thread). */
void video_set_camera_smoothing(int on);
/* Serial of the latest frame; also how far the field camera moved since the previous frame (pixels; 0 outside
 * the field, after a jump beyond VIDEO_SLIDE_MAX, or when the previous frame was not the field: then *cut is 1),
 * and when the frame was published (SDL_GetTicksNS). */
uint64_t video_frame_serial(int *camera_dx, int *camera_dy, int *cut, uint64_t *time_ns);
/* Sleeps until a frame newer than serial is published, or until the host time until_ns (SDL_GetTicksNS; up to a
 * millisecond after it). From the display thread. */
void video_wait_frame(uint64_t serial, uint64_t until_ns);
