/* DS 2D graphics: VRAM bank mapping (VRAMCNT_A..I) and per-scanline rendering of engines A and B.
 * Reference: GBATEK "DS Video". The 3D layer (engine A BG0 in 3D mode) comes from gx.c: its pixels at BG0's
 * priority, translucent ones (alpha under 31) blended with a second target under them. */
#include <SDL3/SDL.h>

#include "dispatch.h"
#include "gfx_mod.h"
#include "gx.h"
#include "rt.h"
#include "single_screen.h"
#include "steam_edges.h"
#include "strips.h"
#include "video.h"
#ifdef __aarch64__
#include <arm_neon.h>
#define EGG_NEON 1
#endif
#include "widescreen.h"

#define PAGE 0x4000u
#define PAGE_SHIFT 14

/* ---- VRAM banks ---- */

/* A shape's rise to the screen's top (rise_track): its top line on the frame before, the lines it rises a frame and the
 * rows above the screen shown, x256. */
typedef struct { int top, fx, rows; } Rise;
enum { ROWS_ALL = 1 << 20 };

typedef struct Bank { uint32_t off, size; uint16_t cnt_reg; } Bank;
static const Bank banks[9] = {
    {0x00000, 0x20000, 0x240}, {0x20000, 0x20000, 0x241}, {0x40000, 0x20000, 0x242}, {0x60000, 0x20000, 0x243},
    {0x80000, 0x10000, 0x244}, {0x90000, 0x4000, 0x245},  {0x94000, 0x4000, 0x246},  {0x98000, 0x8000, 0x248},
    {0xA0000, 0x4000, 0x249},
};
enum { BANK_A, BANK_B, BANK_C, BANK_D, BANK_E, BANK_F, BANK_G, BANK_H, BANK_I };

static uint8_t *abg[32], *bbg[8], *aobj[16], *bobj[8], *lcdc[41];
static uint8_t *abg_ext[4], *bbg_ext[4], *aobj_ext, *bobj_ext;

static void map(uint8_t **table, unsigned table_pages, uint32_t region_off, int bank) {
    for (uint32_t k = 0; k < banks[bank].size / PAGE; k++) {
        uint32_t page = region_off / PAGE + k;
        if (page < table_pages) table[page] = &rt_vram[banks[bank].off + k * PAGE];
    }
}

void video_vramcnt_written(void) {
    memset(abg, 0, sizeof abg); memset(bbg, 0, sizeof bbg); memset(aobj, 0, sizeof aobj);
    memset(bobj, 0, sizeof bobj); memset(lcdc, 0, sizeof lcdc);
    memset(abg_ext, 0, sizeof abg_ext); memset(bbg_ext, 0, sizeof bbg_ext);
    aobj_ext = bobj_ext = NULL;
    for (int b = 0; b < 9; b++) {
        uint8_t cnt = rt_io[banks[b].cnt_reg];
        if (!(cnt & 0x80)) continue;
        int mst = cnt & 7, ofs = (cnt >> 3) & 3;
        uint8_t *mem = &rt_vram[banks[b].off];
        if (mst == 0) { map(lcdc, 41, banks[b].off, b); continue; }
        switch (b) {
        case BANK_A: case BANK_B: case BANK_C: case BANK_D:
            if (mst == 1) map(abg, 32, 0x20000u * ofs, b);
            else if (mst == 2 && b <= BANK_B) map(aobj, 16, 0x20000u * (ofs & 1), b);
            else if (mst == 4 && b == BANK_C) map(bbg, 8, 0, b);
            else if (mst == 4 && b == BANK_D) map(bobj, 8, 0, b);
            /* mst 3: texture slot (3D, later); C/D mst 2: ARM7 WRAM */
            break;
        case BANK_E:
            if (mst == 1) map(abg, 32, 0, b);
            else if (mst == 2) map(aobj, 16, 0, b);
            else if (mst == 4) for (int i = 0; i < 4; i++) abg_ext[i] = mem + 0x2000 * i;
            break;
        case BANK_F: case BANK_G: {
            uint32_t off = 0x4000u * (ofs & 1) + 0x10000u * (ofs >> 1);
            if (mst == 1) map(abg, 32, off, b);
            else if (mst == 2) map(aobj, 16, off, b);
            else if (mst == 4) { abg_ext[(ofs & 1) * 2] = mem; abg_ext[(ofs & 1) * 2 + 1] = mem + 0x2000; }
            else if (mst == 5) aobj_ext = mem;
            break;
        }
        case BANK_H:
            if (mst == 1) map(bbg, 8, 0, b);
            else if (mst == 2) for (int i = 0; i < 4; i++) bbg_ext[i] = mem + 0x2000 * i;
            break;
        case BANK_I:
            if (mst == 1) map(bbg, 8, 0x8000, b);
            else if (mst == 2) map(bobj, 8, 0, b);
            else if (mst == 3) bobj_ext = mem;
            break;
        }
    }
}

uint8_t *video_vram_ptr(uint32_t addr) {
    uint8_t *p = NULL;
    switch ((addr >> 21) & 7) {
    case 0: p = abg[(addr & 0x7FFFF) >> PAGE_SHIFT]; break;
    case 1: p = bbg[(addr & 0x1FFFF) >> PAGE_SHIFT]; break;
    case 2: p = aobj[(addr & 0x3FFFF) >> PAGE_SHIFT]; break;
    case 3: p = bobj[(addr & 0x1FFFF) >> PAGE_SHIFT]; break;
    default:
        if ((addr & 0xFFFFF) < RT_VRAM_SIZE) p = lcdc[(addr & 0xFFFFF) >> PAGE_SHIFT];
        break;
    }
    return p ? p + (addr & (PAGE - 1)) : NULL;
}

/* ---- engine state ---- */

typedef struct RingShape { float cx, cy, a, width; int keep; } RingShape;

typedef struct Engine {
    int id;             /* 0 = A, 1 = B */
    uint32_t io;        /* register base offset in rt_io */
    uint32_t pal;       /* palette base offset in rt_palette */
    uint32_t oam;       /* OAM base offset in rt_oam */
    uint8_t **bg, **obj;
    uint32_t bg_mask, obj_mask;
    uint8_t **bg_ext, **obj_ext;
    int32_t ref_x[2], ref_y[2]; /* internal affine reference points of BG2/BG3 */
    int ref_reload[2];
    int margin;     /* columns drawn beyond each side of the screen (widescreen), fixed for a frame */
    int rows;       /* zoom out: rows drawn above and below the screen, fixed for a frame; those above with line 0's
                     * registers, those below with line 191's (but see effect_rows). Rows are numbered from the screen's
                     * top (-rows..), and the buffers hold them from their first (FROW). The text box and the sprites
                     * drawn in screen coordinates go to ui_frame (192 rows) to be shown at the original scale. */
    int band_top, band_rows; /* effect_rows: the lines a battle effect is on, stretched over the picture's rows, */
    int ring;                /* or (a ring) drawn from its circles beyond them, its tables repeating every */
    int band_period;         /* band_period lines (0: the nearest line's) */
    int line_period;         /* no band: the HDMA's BG scroll repeats every line_period lines over the screen (0: it does not) */
    uint8_t box_line[SCREEN_H]; /* with hdma_bgs: the lines a text box takes BG0/BG1 on (box_waves_find) */
    uint8_t box_waves;       /* BG0/BG1 (bit per BG) with the room's wave carried on through those lines: */
    uint16_t box_scroll[2][SCREEN_H][2]; /* their HOFS, VOFS there */
    int lines_top[2], lines_bottom[2]; /* effect_rows: the lines the effect was on this frame and the last */
    int hang;                /* effect_rows: frames running the effect's own top has been the battle menu's edge */
    int rays;                /* effect_rows: the windows (bit per window) drawn as rays beyond the band; RAYS_KEPT: the
                              * band not stretched, the effect having had rays */
    int rays_seen;           /* the effect running has had rays */
    Rise rays_rise;          /* effect_rows: the band's rise to the screen's top (rise_track), rows above it shown */
    int rays_up, rays_down;  /* the rays go on beyond the band's top, its bottom (the lines a menu or the text box
                              * blanks); else the effect ends there */
    float ring_cx, ring_cy, ring_outer, ring_inner; /* the ring's circles (ring_inner 0: a disc) */
    float ring_a;            /* their shape: (x - cx)^2 + ring_a (y - cy)^2 = radius^2 (1: circles) */
    float ring_width;        /* the ring's width when both its circles last showed (0: none yet) */
    int ring_keep;           /* the frames its centre still counts for, the ring having shown */
    RingShape ring_alt;      /* the other ring of an effect that shows two in turn, while the effect lasts (keep: one
                              * is kept; see fit_ring) */
    int ring_union;          /* the windows are two discs about the ring's centre at once (the wider span on each
                              * line), union_a and union_r their shapes and radii, in place of the ring's circles */
    float union_a[2], union_r[2];
    uint8_t ring_fits;       /* by frame, the last first: the windows fit a ring */
    uint8_t ring_wins;       /* the windows the ring stands for (bit per window): both, or WIN0 alone where WIN1 shows
                              * other layers (Magus's portal: WIN0 the disc, WIN1 a frame with rounded corners) */
    uint8_t hdma_bgs;        /* widescreen, this frame: BGs scrolled line by line by the HDMA (ws_hdma_bgs) */
    int obj_rows;   /* sprite Y counts from this many rows above the screen (the widened view, widescreen.c) */
    int room_y0, room_y1; /* with room_clip: its rows */
    int obj_origin; /* sprite X counts from this many columns left of the screen (widescreen.c) */
    int edge_bgs;    /* BGs whose screen's side columns go on across the margins (the Epoch's dashboard, single_screen.c) */
    int obj_stretch; /* the sprites' screen columns are stretched across the margins (the warp, single_screen.c) */
    int obj_spread;  /* the sprites' places are spread from the screen's middle across the margins, at their own size
                      * (Lavos's fall, single_screen.c) */
    int repeat_256; /* 256-wide text BGs repeat into the margins (the race's sky, single_screen.c) */
    int view_x, view_y, view_bgs; /* the view's shift from the camera at the room's ends, the BGs it moves (ws_view_shift) */
    int bg_dx[4], bg_dy[4];       /* each of those BGs' share of it (ws_bg_shift) */
    int drift_dy[4];              /* a BG drifting on its own: drawn this many rows further (ws_drift_dy) */
    uint8_t drift_bgs;            /* the BGs drifting on their own (ws_drift_bgs) */
    int obj_dx, obj_dy;           /* the world's sprites are that much off it (ws_sprite_lag) */
    int short_rows; /* with room_clip: the room has fewer rows than the view, black beyond room_y0..y1-1 */
    int room_clip, room_x0, room_x1; /* Fill screen sides off: black beyond the room's columns room_x0..x1-1 */
    uint8_t wide_bgs; /* BGs drawn as they are beyond the screen's sides, not repeated (ws_wide_picture_bgs: Lavos's ripples) */
    uint8_t held_bgs; /* BGs held still on the screen while the camera moves: no BG past the screen's rows */
    uint8_t clip_bgs; /* BGs clipped to the 256x192 DS screen (e.g. Lavos's blended silhouette during form changes) */
    int row_period[4]; /* by BG: the lines after which its picture is the same again, above and below the screen too */
    int repeat_bgs; /* BGs whose screen columns repeat into the margins, the others empty beyond the room
                     * (ws_repeat_bgs: a one-screen room's layer scrolling on its own, the clouds of the Epoch's flight),
                     * only those seen at the screen's sides the frame before (shown_bgs), which the margins go on
                     * from: a layer the room covers stays hidden (location 0x71: bubbles drifting on BG0, priority 3,
                     * under the opaque room, seen only through the time gate's hole in the middle) */
    uint8_t shown_bgs, shown_now; /* BGs seen in the screen's SIDE_COLS side columns (on top, or blended under the
                                   * top) in the last frame and in this one so far, text box lines left out */
    /* Beyond the room the void is black, or the one colour the screen's own SIDE_COLS side columns showed in the
     * last frame (sprites left out): the Blackbird's halls are one screen wide, their map dark grey around them
     * within the room's bounds, and the margins beside the screen were black. void_now: bit 0 a side pixel seen,
     * bit 1 one of another colour than void_now_col. */
    uint8_t void_now;
    uint32_t void_col, void_now_col;
    int party;      /* camera smoothing: this frame has sprites that move with the camera (party layer) */
    int sliding;    /* camera smoothing: the display may slide this frame (the camera moved within VIDEO_GLIDE_FRAMES) */
    int box_top;    /* the first line of the field's text box this frame (see box_bg; SCREEN_H: no box) */
    int track_top;  /* this frame's top layers go to bottom_top (the bottom screen, video_set_track_bottom) */
    int draw_y0, draw_y1; /* the rows drawn this frame: all, the zoom out's beyond the screen included, but on the
                           * bottom screen while no one sees all of it (bottom_rows); the others keep the last frame's
                           * pixels */
    int draw_x0, draw_x1; /* the screen columns its text BGs are fetched and its layers mixed in on those rows, x1 past
                           * the last: all, margins included, but the map panel's (bottom_rows) */
    int panel_ui;   /* this frame's bottom_top leaves out what covers the map panel (panel_has_ui) */
    int still_bgs;  /* camera smoothing: BGs that hold still on screen while the room slides (ws_picture_bgs, the
                     * prison bridge's sky): their pixels, and the backdrop's, go to the still layer when on top */
    int clouds;     /* camera smoothing on the world map: its drifting clouds (BG0, ws_world_clouds) go to the still
                     * layer, drawn over the picture where they are between their whole pixels (clouds_x, clouds_y) */
    float clouds_x, clouds_y;
    int sel_shift, sel_rows; /* single screen's age selector: a second picture with the sprites starting above
                              * row sel_rows drawn sel_shift columns left (ss_bottom_shift, shifted_frame), with
                              * the widescreen margins */
    uint8_t follows[128]; /* by OAM slot: the sprite moves with the camera */
    uint16_t frame_bg[4][3]; /* widescreen: BGxCNT, HOFS, VOFS as the frame started, and its blending: */
    uint16_t frame_win[7];   /* DISPCNT's window and BG bits, WININ, WINOUT, WIN0H, WIN1H, WIN0V, WIN1V (see margin_bg) */
    uint16_t frame_bld[2];   /* BLDCNT, BLDALPHA (see margin_bg) */
    uint8_t ring_bgs;        /* of mirror_bg, those reflected at the sides alone, their rows going on in their map (ws_ring_bgs) */
    uint8_t mirror_bg;       /* widescreen: text BGs whose margins show the screen reflected (see picture_256) */
    uint8_t zoom_bgs;        /* widescreen: text BGs whose screen picture is scaled to cover the view (bg_zoomed) */
    uint32_t room_map[4];    /* widescreen: each BG's map (base, content) while no battle effect set the windows */
    uint8_t free_bgs;        /* widescreen: BGs on a map of their own (ws_free_bgs), shown beside the room behind the edges */
    uint8_t stream_bgs;      /* widescreen: BGs whose ring rows past the screen are old (ws_streamed_bgs): the rows
                              * below it repeat its last whole tile row */
    uint8_t overlay_bgs;     /* widescreen: pictures fixed to the screen blended over the room (a haze, a light): their
                              * margins go on as their edge columns and rows. Reflected, the haze over the snowy cliffs
                              * (location 0x189, BG0 with a clear hole around the party's ledge) showed the hole again
                              * beside the screen, the room dark there; its map holds nothing beyond the screen. */
    int16_t overlay_last[4]; /* those standing in one tile (overlay_end): the last row of the picture; 0: not such a one */
    uint8_t bar_lines[SCREEN_H]; /* by the game's line: a bar of a grate on BG1, gone on in the margins (grate_find) */
    uint8_t bars;            /* any of them */
    uint8_t radial_bgs;      /* widescreen: text BGs of a radial picture stretched to the view's edges (see bg_radial) */
    WsRadial radial;         /* and its room, in this frame's view */
    uint8_t radial_built;    /* bit per BG: its picture is in radial_pic this frame */
    uint8_t radial_screen;   /* those of radial_bgs laid out as another (same_layout): the screen's rows of the room alone */
    uint8_t screen_bgs;      /* widescreen: text BGs drawn as the DS screen shows them, scaled to the view (ws_screen_bgs, bg_screen) */
    uint8_t screen_built;    /* bit per BG: its screen is in screen_pic this frame */
    int screen_ax, screen_art, screen_reach, screen_top; /* their pin: its column on the DS screen, farthest at reach; their art's columns; its row at the screen's top (ws_screen_bgs) */
    const uint16_t *screen_map; /* and its map */
    uint8_t tile_rows[4];    /* by BG, this frame: the tile rows after which the rows its map shows repeat (map_period) */
    uint8_t omen;            /* widescreen: the Black Omen appearing over the Earth (ws_omen_scene), its pictures widened (bg_omen) */
    uint8_t radial_kept;     /* the room's other layers (512 x 256 maps), drawn as the DS screen shows them (bg_radial_kept) */
    uint8_t solid_bgs;       /* widescreen, this line: text BGs one opaque tile throughout (see solid_256) */
    uint8_t fill_bgs, fill_now; /* widescreen: text BGs the windows alone show that covered a whole screen line last
                                 * frame (fill_now: this frame so far), an effect's fill (see fill_bg) */
    uint64_t solid_key[4];   /* solid_256's last answer by BG this frame, and the registers it was for */
    uint8_t solid_val[4];
    uint8_t frame_solid;     /* widescreen: BG0/BG1 one-tile overlays (solid_256) as the frame started */
    uint16_t open_backdrop;  /* widescreen: the backdrop as it last was while no window showed it alone (see mix) */
    uint8_t half_rows[4];    /* zoom out, this line: by BG, its 512x512 map's 256-row halves drawn 256 wide (half_256) */
    uint64_t half_key[4];    /* half_256's last answer by BG this frame, and the registers it was for */
    uint8_t half_val[4];
} Engine;

static Engine engines[2];
static SDL_AtomicInt track_bottom; /* video_set_track_bottom */
static SDL_AtomicInt bottom_hidden; /* video_set_bottom_shown(0) */
static VideoBottomTop bottom_top, present_bottom_top, shown_bottom_top; /* being drawn, finished, copied by the host */
static int present_bottom_top_on;
static uint16_t marker_now[SCREEN_H][SCREEN_W], marker_held[SCREEN_H][SCREEN_W]; /* the map panel's sprites (OPAQUE set where there is one) */
static uint16_t marker_left[SCREEN_H][SCREEN_W]; /* marker_held as the previous map left it */
static int marker_seen, marker_gap; /* the map panel had a sprite this frame; frames since it had any */
static uint32_t marker_map; /* the map marker_held was seen on (panel_map) */
#define SIDE_COLS 8 /* the screen columns at each side whose layers may repeat into the margins (repeat_bgs) */
static SDL_AtomicInt wide_margin; /* requested by the display (video_set_wide_margin) */
static SDL_AtomicInt zoom_margin, zoom_rows; /* video_set_zoom */
static SDL_AtomicInt zoom_cap; /* video_set_zoom_cap */
static uint32_t frame[2][VIDEO_LINE_MAX * VIDEO_ROWS_MAX]; /* by engine, VIDEO_LINE_MAX apart */
static uint32_t present[2][SCREEN_W * SCREEN_H];      /* top, bottom */
static uint32_t present_wide[VIDEO_LINE_MAX * VIDEO_ROWS_MAX], present_main[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];
static uint32_t shifted_frame[VIDEO_LINE_MAX * SCREEN_H], present_shifted[VIDEO_LINE_MAX * SCREEN_H]; /* see Engine.sel_shift */
static uint8_t shifted_sprite[VIDEO_LINE_MAX * SCREEN_H], present_shifted_sprite[VIDEO_LINE_MAX * SCREEN_H]; /* its sprite pixels */
static int present_shifted_on;
static int present_main_w, present_main_h;
static uint32_t ui_frame[VIDEO_LINE_MAX * SCREEN_H], present_ui[VIDEO_LINE_MAX * VIDEO_ROWS_MAX]; /* see Engine.rows */
static uint8_t ui_stays[VIDEO_LINE_MAX * SCREEN_H]; /* the UI pixel is a number placed at an actor (WS_OAM_PLACED) */
/* Those numbers' pixels where something covers them in the UI layer: a battle's numbers, placed at the actor and moved
 * with the view's shift at a room's end, can fall onto the bottom menu's rows. With the boxes taken to the view's
 * edges (ui_to_edges) the menu leaves those rows, so the numbers are laid over it there. */
static uint32_t ui_placed[VIDEO_LINE_MAX * SCREEN_H];
static int present_ui_on, present_ui_h;
static SDL_AtomicInt ui_edges; /* video_set_ui_edges */
static SDL_Mutex *present_lock;
static SDL_Condition *present_cond; /* signalled with each frame published (video_wait_frame) */
static uint64_t present_serial, present_time;
static int present_dx, present_dy, present_cut; /* camera motion into the published frame; a cut (no motion known) */
static int camera_known, camera_x, camera_y; /* the field camera at the last frame */
/* The camera read at the last frame: the game moves its camera (0x020760f8) a frame before the BG scroll and OAM
 * that show it (written at the next VBlank), so the camera a frame shows is the one read a frame earlier. */
static int read_known, read_x, read_y;
static int frame_dx, frame_dy, frame_cut; /* camera motion into the frame being drawn; a cut */
static int frames_since_step = VIDEO_GLIDE_FRAMES; /* frames since the camera last moved (display gliding before that) */
static SDL_AtomicInt party_wanted;  /* camera smoothing is on (video_set_camera_smoothing) */
static SDL_AtomicInt fill_sides; /* video_set_fill_sides */
static SDL_AtomicInt steam_edges; /* video_set_steam_edges */
static uint8_t prev_oam[0x400];     /* the top screen's sprites in the previous frame */
static uint32_t party_frame[VIDEO_LINE_MAX * VIDEO_ROWS_MAX]; /* party layer of the top screen (alpha 0: none) */
static uint32_t present_party[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];
static int present_party_on;
static uint32_t still_frame[VIDEO_LINE_MAX * VIDEO_ROWS_MAX]; /* still layer of the top screen (alpha 0: none) */
static uint32_t present_still[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];
static int present_still_on, present_still_over;
static float present_still_x, present_still_y;

/* HD graphics mods (gfx_mod.c): while HD tiles are loaded, each pixel also records where its colour came from
 * (VideoHd), so the display can draw it again from the HD art. A layer pixel's source is its tile (looked up by
 * the tile's bytes, cached per frame by VRAM address), its texel and flips, and its palette; the composed pixel
 * keeps the top layer's, with the blending and brightness applied to it as a weight and an added colour (the
 * colour = weight / 16 * texel + added), and the colour under it, shown where the HD art is transparent. Affine
 * layers and sprites, bitmaps, extended palettes and the margins' copies of the frame's first layers have none. */
typedef struct HdLine { uint32_t src[VIDEO_LINE_MAX]; uint8_t pal[VIDEO_LINE_MAX]; } HdLine;
typedef struct HdCache { uint32_t *stamp, *val; } HdCache;
static int hd_on;                 /* this frame records sources */
static uint32_t hd_stamp = 1;     /* the frame, for hd_cache */
static HdCache hd_cache[STRIPS_THREADS_MAX][2][2][2]; /* by worker (strips.h), engine, sprite, 8 bits per pixel: VRAM address / 32 -> gfxmod tile */
static VideoHd hd_frame[2][VIDEO_LINE_MAX * VIDEO_ROWS_MAX], hd_party[VIDEO_LINE_MAX * VIDEO_ROWS_MAX], hd_still[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];
static VideoHd hd_ui[VIDEO_LINE_MAX * SCREEN_H]; /* the UI layer's (ui_frame) */
static VideoHd present_hd[2][SCREEN_W * SCREEN_H], present_hd_wide[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];
static uint32_t present_under[SCREEN_W * SCREEN_H]; /* and the colours its moved letters were put over */
static int present_from;    /* the picture the main screen is a straight copy of (SS_FROM_*) */
static SsTaps present_taps; /* the taps the runtime answers itself (ss_compose) */
static int32_t present_origin[SCREEN_W * SCREEN_H]; /* a main screen put together from both: its pixels' origins (ss_compose) */
static VideoHd present_hd_main[VIDEO_LINE_MAX * VIDEO_ROWS_MAX], present_hd_party[VIDEO_LINE_MAX * VIDEO_ROWS_MAX],
    present_hd_still[VIDEO_LINE_MAX * VIDEO_ROWS_MAX], present_hd_ui[VIDEO_LINE_MAX * VIDEO_ROWS_MAX];
static uint16_t present_palette[RT_PALETTE_SIZE / 2];
static int present_hd_on;

/* EGG_RENDER_CHECK=1: every line drawn twice and compared (draw_engine_line); EGG_RENDER_PROFILE=1: the time spent in
 * the renderer's parts, logged every 60 frames. Read at video_reset. */
static int render_check, render_profile;
static int engines_apart; /* the engines draw this frame's lines at once (video_render_line) */
enum { PROF_BG, PROF_OBJS, PROF_MIX, PROF_LINE_A, PROF_LINE_B, PROF_FRAME_START, PROF_COUNT };
static uint64_t prof_by[2][PROF_COUNT]; /* by thread: the game's, the side thread's (strips_side) */
static _Thread_local int prof_lane;
#define prof prof_by[prof_lane]
#define PROF(i, stmt)                                                                                             \
    do {                                                                                                          \
        if (render_profile) {                                                                                     \
            uint64_t prof_t_ = SDL_GetPerformanceCounter();                                                       \
            stmt;                                                                                                 \
            prof[i] += SDL_GetPerformanceCounter() - prof_t_;                                                     \
        } else {                                                                                                  \
            stmt;                                                                                                 \
        }                                                                                                         \
    } while (0)

static inline uint8_t vr8(uint8_t **t, uint32_t mask, uint32_t off) {
    off &= mask;
    uint8_t *p = t[off >> PAGE_SHIFT];
    return p ? p[off & (PAGE - 1)] : 0;
}
static inline uint16_t vr16(uint8_t **t, uint32_t mask, uint32_t off) {
    off &= mask;
    uint8_t *p = t[off >> PAGE_SHIFT];
    if (!p) return 0;
    uint16_t v;
    memcpy(&v, p + (off & (PAGE - 1)), 2);
    return v;
}
static inline uint16_t pal16(uint32_t off) { uint16_t v; memcpy(&v, &rt_palette[off & 0x7FE], 2); return v; }
static inline uint16_t ext16(uint8_t *slot, uint32_t idx) {
    if (!slot) return 0;
    uint16_t v;
    memcpy(&v, slot + ((idx * 2) & 0x1FFE), 2);
    return v;
}
static inline uint16_t reg16(const Engine *e, uint32_t off) { return io_get16(e->io + off); }
static inline uint32_t reg32(const Engine *e, uint32_t off) { return io_get32(e->io + off); }

void video_affine_ref_written(int engine, int bg) { engines[engine].ref_reload[bg] = 1; }

/* The gfxmod tile for the tile at `addr` in the engine's BG or sprite VRAM (0: none). Each worker (strips.h) has its
 * own memo, so threads never write one slot. */
static uint32_t hd_tile(const Engine *e, int obj, uint32_t addr, int bpp8, int worker) {
    uint8_t **t = obj ? e->obj : e->bg;
    uint32_t mask = obj ? e->obj_mask : e->bg_mask;
    addr &= mask & ~31u;
    HdCache *c = &hd_cache[worker][e->id][obj][bpp8 != 0];
    if (!c->stamp) {
        c->stamp = SDL_calloc((mask + 1) >> 5, sizeof *c->stamp);
        c->val = SDL_calloc((mask + 1) >> 5, sizeof *c->val);
        if (!c->stamp || !c->val) return 0;
    }
    uint32_t i = addr >> 5;
    if (c->stamp[i] != hd_stamp) {
        uint8_t *p = t[addr >> PAGE_SHIFT];
        uint32_t in = addr & (PAGE - 1);
        c->val[i] = p && in + (bpp8 ? 64 : 32) <= PAGE ? gfxmod_find(p + in, bpp8 != 0) : 0;
        c->stamp[i] = hd_stamp;
    }
    return c->val[i];
}

/* A layer pixel's source: gfxmod tile, texel (in the tile, flips applied) and flips. */
static inline uint32_t hd_src(uint32_t tile, uint32_t px, uint32_t py, int hflip, int vflip) {
    return tile ? tile << 8 | px << 5 | py << 2 | (hflip != 0) << 1 | (vflip != 0) : 0;
}

static void reload_ref(Engine *e, int i) {
    uint32_t base = 0x28 + 0x10 * i;
    e->ref_x[i] = (int32_t)(reg32(e, base) << 4) >> 4; /* 28-bit signed, 8 fractional bits */
    e->ref_y[i] = (int32_t)(reg32(e, base + 4) << 4) >> 4;
    e->ref_reload[i] = 0;
}

void video_reset(void) {
    strips_init();
    for (int i = 0; i < 2; i++) {
        Engine *e = &engines[i];
        memset(e, 0, sizeof *e);
        e->id = i;
        e->io = i ? 0x1000 : 0;
        e->pal = i ? 0x400 : 0;
        e->oam = i ? 0x400 : 0;
        e->bg = i ? bbg : abg;
        e->obj = i ? bobj : aobj;
        e->bg_mask = i ? 0x1FFFF : 0x7FFFF;
        e->obj_mask = i ? 0x1FFFF : 0x3FFFF;
        e->bg_ext = i ? bbg_ext : abg_ext;
        e->obj_ext = i ? &bobj_ext : &aobj_ext;
    }
    if (!present_lock) present_lock = SDL_CreateMutex();
    if (!present_cond) present_cond = SDL_CreateCondition();
    render_check = SDL_getenv("EGG_RENDER_CHECK") != NULL, render_profile = SDL_getenv("EGG_RENDER_PROFILE") != NULL;
    video_vramcnt_written();
}

/* ---- backgrounds ---- */

#define OPAQUE 0x8000u /* in layer buffers: pixel present */

/* Layer buffers hold a line from column -margin, so out[x + m] is screen column x. */
/* Widescreen: a map one screen wide would only repeat itself in the margins. The field's text box is one: for
 * its lines the game switches BG0/BG1 from the field's 512-wide layers to 256-wide box maps, or from a one-tile
 * overlay (frame_solid: the Mammon Machine's glow, BG0 over its hall) to another map. Such a map is drawn
 * in the screen's columns alone, and the margins keep the layer as the frame started (its map, scroll, priority
 * and blending), so the room goes on beside the box. In the race (repeat_256) the sky, mountains and skyline are
 * 256-wide maps that tile seamlessly, so they repeat into the margins as they would on a wider screen. */
static int box_bg_own(const Engine *e, int bg) {
    uint16_t cnt = reg16(e, 0x08 + 2 * bg), frame_cnt = e->frame_bg[bg][0];
    return !(cnt & 0x4000) && ((frame_cnt & 0x4000) || (cnt != frame_cnt && (e->frame_solid >> bg & 1)));
}

/* The box switches BG0 and BG1 together: one switched on the other's box lines to another 256-wide map is the box's
 * too, though the room's map was 256 wide (Death Peak's summit: BG0 256x512, BG1 512 wide; the box's
 * text, BG0, stayed in the zoomed picture, a second copy above the box). */
static int box_bg(const Engine *e, int bg) {
    if (box_bg_own(e, bg)) return 1;
    if (bg > 1) return 0;
    uint16_t cnt = reg16(e, 0x08 + 2 * bg);
    return !(cnt & 0x4000) && cnt != e->frame_bg[bg][0] && box_bg_own(e, bg ^ 1);
}

static int margin_bg(const Engine *e, int bg) { return e->margin && box_bg(e, bg); }

/* The room's scroll of BG0/BG1 on row y, a text box's: as the frame started, or in the layer's wave (box_waves). */
static const uint16_t *room_scroll(const Engine *e, int bg, int y) {
    return (e->box_waves >> bg & 1) && y >= 0 && y < SCREEN_H ? e->box_scroll[bg][y] : &e->frame_bg[bg][1];
}

/* Whether that layer was shown as the frame started: a room may leave BG0 off, the box's lines turning it on for the
 * box (the Dimensional Vortex's lab, caught by its guards), its room map unused, the font's tiles where it points;
 * drawn beside the box and in the zoom out's rows below it, they showed as garbage in the room's void. */
static int frame_shown(const Engine *e, int bg) { return e->frame_win[0] >> (8 + bg) & 1; }

/* The buffers' row of row y, and its offset in them. */
#define FROW(e, y) (((y) + (e)->rows) * VIDEO_LINE_MAX)

/* Columns x0..x1-1 of a text BG line, with these register values. */
/* Reference for EGG_RENDER_CHECK (removed once the speed-up is done). */
static void bg_text_cols_ref(const Engine *e, int bg, int y, uint32_t dispcnt, uint16_t cnt, uint32_t hofs, uint32_t vofs,
                         int x0, int x1, uint16_t *out, HdLine *hd) {
    int m = e->margin;
    if ((cnt & 0x4000) && (e->view_bgs >> bg & 1)) hofs += (uint32_t)e->bg_dx[bg], vofs += (uint32_t)e->bg_dy[bg]; /* not a box's map */
    if (cnt & 0x4000) vofs += (uint32_t)e->drift_dy[bg];
    hofs &= 0x1FF, vofs &= 0x1FF;
    uint32_t w = (cnt & 0x4000) ? 512 : 256, h = (cnt & 0x8000) ? 512 : 256;
    uint32_t chr = ((cnt >> 2) & 0xF) * 0x4000u, scr = ((cnt >> 8) & 0x1F) * 0x800u;
    if (e->id == 0) {
        chr += ((dispcnt >> 24) & 7) * 0x10000u;
        scr += ((dispcnt >> 27) & 7) * 0x10000u;
    }
    int bpp8 = cnt & 0x80;
    int ext = bpp8 && (dispcnt & (1u << 30));
    uint8_t *slot = e->bg_ext[(bg < 2 && (cnt & 0x2000)) ? bg + 2 : bg];
    uint32_t yy = (uint32_t)(y + (int)vofs) & (h - 1);
    uint32_t wrap = e->half_rows[bg] >> (yy >> 8) & 1 ? 255 : w - 1; /* see half_256 */
    for (int x = x0; x < x1; x++) {
        uint32_t xx = (uint32_t)(x + (int)hofs) & wrap;
        uint32_t block = (xx >> 8) + (yy >> 8) * (w >> 8);
        uint16_t ent = vr16(e->bg, e->bg_mask, scr + block * 0x800 + ((yy & 255) >> 3) * 64 + ((xx & 255) >> 3) * 2);
        uint32_t tile = ent & 0x3FF, px = (xx & 7) ^ ((ent & 0x400) ? 7 : 0), py = (yy & 7) ^ ((ent & 0x800) ? 7 : 0);
        uint32_t pal = ent >> 12;
        uint32_t idx;
        if (bpp8) {
            idx = vr8(e->bg, e->bg_mask, chr + tile * 64 + py * 8 + px);
            if (idx) out[x + m] = (ext ? ext16(slot, pal * 256 + idx) : pal16(e->pal + idx * 2)) | OPAQUE;
        } else {
            uint32_t b = vr8(e->bg, e->bg_mask, chr + tile * 32 + py * 4 + px / 2);
            idx = (px & 1) ? b >> 4 : b & 0xF;
            if (idx) out[x + m] = pal16(e->pal + pal * 32 + idx * 2) | OPAQUE;
        }
        if (hd && idx) {
            hd->src[x + m] = ext ? 0 : hd_src(hd_tile(e, 0, chr + tile * (bpp8 ? 64 : 32), bpp8, strips_worker()), px, py, ent & 0x400, ent & 0x800);
            hd->pal[x + m] = (uint8_t)((bpp8 ? 0 : pal) | e->id << 4);
        }
    }
}

/* The pixels first..first+run-1 of a 16-colour tile's row (4 bytes, two pixels each, the left one low) into out, where
 * they are not transparent (0); flipped: the row's pixels from its right. */
static inline void tile_row16(uint16_t *out, const uint8_t *bytes, const uint16_t *colors, uint32_t first, int run, int flipped) {
#ifdef EGG_NEON
    if (run == 8) {
        uint32_t four;
        memcpy(&four, bytes, 4);
        uint8x8_t b = vreinterpret_u8_u32(vdup_n_u32(four));
        uint8x8_t idx = vzip1_u8(vand_u8(b, vdup_n_u8(15)), vshr_n_u8(b, 4));
        if (flipped) idx = vrev64_u8(idx);
        uint8x16x2_t table = vld1q_u8_x2((const uint8_t *)colors);
        uint8x8_t at = vshl_n_u8(idx, 1);
        uint8x16_t bytes_at = vcombine_u8(vzip1_u8(at, vorr_u8(at, vdup_n_u8(1))), vzip2_u8(at, vorr_u8(at, vdup_n_u8(1))));
        uint16x8_t color = vorrq_u16(vreinterpretq_u16_u8(vqtbl2q_u8(table, bytes_at)), vdupq_n_u16(OPAQUE));
        uint16x8_t clear = vceqq_u16(vmovl_u8(idx), vdupq_n_u16(0));
        vst1q_u16(out, vbslq_u16(clear, vld1q_u16(out), color));
        return;
    }
#endif
    for (int i = 0; i < run; i++) {
        uint32_t px = (first + (uint32_t)i) ^ (flipped ? 7u : 0u), idx = (bytes[px / 2] >> (px & 1) * 4) & 15u;
        if (idx) out[i] = colors[idx] | OPAQUE;
    }
}

static void bg_cols(const Engine *e, int bg, int y, uint32_t dispcnt, uint16_t cnt, uint32_t hofs, uint32_t vofs,
                    int x0, int x1, uint16_t *out, HdLine *hd, int worker) {
    int m = e->margin;
    if ((cnt & 0x4000) && (e->view_bgs >> bg & 1)) hofs += (uint32_t)e->bg_dx[bg], vofs += (uint32_t)e->bg_dy[bg]; /* not a box's map */
    if (cnt & 0x4000) vofs += (uint32_t)e->drift_dy[bg];
    hofs &= 0x1FF, vofs &= 0x1FF;
    uint32_t w = (cnt & 0x4000) ? 512 : 256, h = (cnt & 0x8000) ? 512 : 256;
    uint32_t chr = ((cnt >> 2) & 0xF) * 0x4000u, scr = ((cnt >> 8) & 0x1F) * 0x800u;
    if (e->id == 0) {
        chr += ((dispcnt >> 24) & 7) * 0x10000u;
        scr += ((dispcnt >> 27) & 7) * 0x10000u;
    }
    int bpp8 = cnt & 0x80;
    int ext = bpp8 && (dispcnt & (1u << 30));
    uint8_t *slot = e->bg_ext[(bg < 2 && (cnt & 0x2000)) ? bg + 2 : bg];
    uint32_t yy = (uint32_t)(y + (int)vofs) & (h - 1);
    uint32_t wrap = e->half_rows[bg] >> (yy >> 8) & 1 ? 255 : w - 1; /* see half_256 */
    /* A tile at a time: its map entry, and its row's 4 (8 bits per pixel: 8) bytes, are read once for its columns. A
     * tile row never crosses a VRAM page (pages are 16 KB, tile rows 4 or 8 aligned bytes). */
    uint32_t unit = bpp8 ? 64 : 32, map_row = scr + (yy >> 8) * (w >> 8) * 0x800 + ((yy & 255) >> 3) * 64;
    static const uint8_t zero_row[8];
    for (int x = x0; x < x1;) {
        uint32_t xx = (uint32_t)(x + (int)hofs) & wrap;
        int run = SDL_min(8 - (int)(xx & 7), x1 - x);
        uint16_t ent = vr16(e->bg, e->bg_mask, map_row + (xx >> 8) * 0x800 + ((xx & 255) >> 3) * 2);
        uint32_t tile = ent & 0x3FF, hflip = (ent & 0x400) ? 7 : 0, py = (yy & 7) ^ ((ent & 0x800) ? 7 : 0);
        uint32_t pal = ent >> 12, addr = (chr + tile * unit + py * (bpp8 ? 8 : 4)) & e->bg_mask;
        const uint8_t *page = e->bg[addr >> PAGE_SHIFT], *bytes = page ? page + (addr & (PAGE - 1)) : zero_row;
        uint32_t row_a, row_b = 0;
        memcpy(&row_a, bytes, 4);
        if (bpp8) memcpy(&row_b, bytes + 4, 4);
        if (!(row_a | row_b)) { /* nothing on this tile row (most of the upper layers'): nothing to write */
            x += run;
            continue;
        }
        if (!hd && !bpp8) { /* 16 colours: its palette read once, whole tiles without a branch */
            uint16_t colors[16];
            memcpy(colors, &rt_palette[(e->pal + pal * 32) & 0x7E0], sizeof colors);
            tile_row16(out + x + m, bytes, colors, (xx & 7), run, hflip != 0);
            x += run;
            continue;
        }
        uint32_t hd_t = 0;
        int hd_known = 0;
        for (int i = 0; i < run; i++, x++) {
            uint32_t px = ((xx + (uint32_t)i) & 7) ^ hflip, idx;
            if (bpp8) {
                idx = bytes[px];
                if (idx) out[x + m] = (ext ? ext16(slot, pal * 256 + idx) : pal16(e->pal + idx * 2)) | OPAQUE;
            } else {
                uint32_t b = bytes[px / 2];
                idx = (px & 1) ? b >> 4 : b & 0xF;
                if (idx) out[x + m] = pal16(e->pal + pal * 32 + idx * 2) | OPAQUE;
            }
            if (hd && idx) {
                if (!ext && !hd_known) hd_t = hd_tile(e, 0, chr + tile * unit, bpp8, worker), hd_known = 1;
                hd->src[x + m] = ext ? 0 : hd_src(hd_t, px, py, ent & 0x400, ent & 0x800);
                hd->pal[x + m] = (uint8_t)((bpp8 ? 0 : pal) | e->id << 4);
            }
        }
    }
}

/* One bg_text_cols call, for its columns in chunks. */
typedef struct BgColsJob {
    const Engine *e;
    int bg, y;
    uint32_t dispcnt, hofs, vofs;
    uint16_t cnt;
    uint16_t *out;
    HdLine *hd;
} BgColsJob;

static void bg_cols_strip(void *ctx, int worker, int chunk, int x0, int x1) {
    (void)chunk;
    const BgColsJob *j = ctx;
    bg_cols(j->e, j->bg, j->y, j->dispcnt, j->cnt, j->hofs, j->vofs, x0, x1, j->out, j->hd, worker);
}

/* A line's text BG columns, fetched together: while bg_batch_on, bg_text_cols queues its call here, and
 * bg_batch_run fetches them all in one strips_run (one hand-off a line, not one a call). Calls write different
 * buffers or different columns of one, so the order they run in does not matter. */
#define BG_BATCH_MAX 16
typedef struct BgBatch { /* by engine: the two draw their lines at once (video_render_line) */
    BgColsJob job[BG_BATCH_MAX];
    int x0[BG_BATCH_MAX], x1[BG_BATCH_MAX], n, on;
} BgBatch;
static BgBatch bg_batches[2];

static void bg_batch_strip(void *ctx, int worker, int chunk, int x0, int x1) {
    const BgBatch *q = ctx;
    (void)chunk;
    for (int i = 0; i < q->n; i++) { /* the chunk's buffer columns x0..x1-1 of each call */
        const BgColsJob *j = &q->job[i];
        int m = j->e->margin, a = SDL_max(q->x0[i], x0 - m), b = SDL_min(q->x1[i], x1 - m);
        if (a < b) bg_cols(j->e, j->bg, j->y, j->dispcnt, j->cnt, j->hofs, j->vofs, a, b, j->out, j->hd, worker);
    }
}

static void bg_batch_run(const Engine *e) {
    BgBatch *q = &bg_batches[e->id];
    q->on = 0;
    /* Without HD art the caller fetches them itself: whole tiles at a time, it is done before a helper would be. */
    if (q->n && !hd_on) bg_batch_strip(q, strips_worker(), 0, 0, SCREEN_W + 2 * e->margin);
    else if (q->n) strips_run(e->id, bg_batch_strip, q, 0, SCREEN_W + 2 * e->margin);
    q->n = 0;
}

/* Text BG bg's line y in columns x0..x1-1 (screen columns; out and hd by buffer column), in chunks (strips.h). */
static void bg_text_cols(const Engine *e, int bg, int y, uint32_t dispcnt, uint16_t cnt, uint32_t hofs, uint32_t vofs,
                         int x0, int x1, uint16_t *out, HdLine *hd) {
    x0 = SDL_max(x0, e->draw_x0), x1 = SDL_min(x1, e->draw_x1);
    if (x0 >= x1) return;
    BgColsJob j = {e, bg, y, dispcnt, hofs, vofs, cnt, out, hd};
    BgBatch *q = &bg_batches[e->id];
    if (q->on && q->n < BG_BATCH_MAX) {
        q->x0[q->n] = x0, q->x1[q->n] = x1, q->job[q->n++] = j;
        return;
    }
    strips_run(e->id, bg_cols_strip, &j, x0, x1);
}

/* Widescreen: a 512-wide map holding a picture in its left 256 columns only, the rest one entry throughout, shown
 * unscrolled: a SNES screen drawn by the game (the lightning bolts of Lightning II, drawn into tiles). Its margins
 * would be empty, so they show the screen reflected at its sides, and what reaches a side goes on. Checked while a
 * battle effect sets the windows line by line (ws_window_lines), so menus and other layers are left alone.
 * Unscrolled both ways: the ice of Ice II is one picture on such a map that the scroll slides onto the enemy, and
 * landed (scroll 0, 464) it was reflected, standing beside itself on both sides. */
static uint32_t map_key(const Engine *e, int bg, uint32_t dispcnt) {
    uint16_t cnt = reg16(e, 0x08 + 2 * bg);
    uint32_t scr = ((cnt >> 8) & 0x1F) * 0x800u + (e->id ? 0 : ((dispcnt >> 27) & 7) * 0x10000u), h = 2166136261u ^ scr;
    for (uint32_t i = 0; i < 0x800; i += 2) h = (h ^ vr16(e->bg, e->bg_mask, scr + i)) * 16777619u;
    return h;
}
/* A map shown as it was before the effect set the windows is the room's (a battle room as small as the DS screen, on
 * such a map), moved by the view like the rest of it: reflected and unmoved, the room's middle stood apart from its
 * sides as an attack began, zoomed out (room_map). */
static int picture_256(const Engine *e, int bg, uint32_t dispcnt) {
    uint16_t cnt = reg16(e, 0x08 + 2 * bg);
    if ((cnt & 0x4000) == 0 || (reg16(e, 0x10 + 4 * bg) & 0x1FF) || (reg16(e, 0x12 + 4 * bg) & 0x1FF)) return 0;
    if (map_key(e, bg, dispcnt) == e->room_map[bg]) return 0;
    uint32_t scr = ((cnt >> 8) & 0x1F) * 0x800u + (e->id ? 0 : ((dispcnt >> 27) & 7) * 0x10000u);
    int blocks = (cnt & 0x8000) ? 2 : 1, drawn = 0;
    uint16_t blank = vr16(e->bg, e->bg_mask, scr + 0x800);
    for (int b = 0; b < blocks; b++) {
        for (uint32_t i = 0; i < 0x800; i += 2) {
            if (vr16(e->bg, e->bg_mask, scr + (2u * b + 1) * 0x800 + i) != blank) return 0;
            drawn |= vr16(e->bg, e->bg_mask, scr + 2u * b * 0x800 + i) != blank;
        }
    }
    return drawn;
}

/* Widescreen: a 256x256 map showing one tile, fully opaque, all over the screen: a flash of colour over the picture
 * (the field's red flash when the party takes damage: BG0 on such a map, blended over the rest). Like the screen,
 * the margins and the rows beyond it show that tile throughout. Kept by frame for the registers it was found with.
 * A 512x256 map counts by the columns the screen shows: the falling floating islands' sky (location 0x1ee) starts as
 * BG0's tile on the screen's half of one, the other half empty, and the margins showed black beside the screen. */
static int solid_256(Engine *e, int bg, uint32_t dispcnt) {
    uint16_t cnt = reg16(e, 0x08 + 2 * bg), hofs = reg16(e, 0x10 + 4 * bg) & 0x1FF, vofs = reg16(e, 0x12 + 4 * bg) & 0x1FF;
    if (cnt & 0x8000) return 0;
    uint64_t key = (uint64_t)cnt << 32 | (uint32_t)hofs << 16 | vofs;
    if (e->solid_key[bg] == key) return e->solid_val[bg];
    e->solid_key[bg] = key, e->solid_val[bg] = 0;
    uint32_t chr = ((cnt >> 2) & 0xF) * 0x4000u, scr = ((cnt >> 8) & 0x1F) * 0x800u;
    if (e->id == 0) {
        chr += ((dispcnt >> 24) & 7) * 0x10000u;
        scr += ((dispcnt >> 27) & 7) * 0x10000u;
    }
    uint32_t wide = cnt & 0x4000 ? 511 : 255; /* a 512-wide map's columns: those the screen shows */
    uint16_t ent = 0;
    for (int y = 0; y < SCREEN_H + 8; y += 8) { /* the map rows the screen shows (one more when scrolled by part of one) */
        uint32_t row = scr + (((uint32_t)SDL_min(y, SCREEN_H - 1) + vofs) & 255) / 8 * 64;
        for (int x = 0; x < SCREEN_W + 8; x += 8) {
            uint32_t c = (((uint32_t)SDL_min(x, SCREEN_W - 1) + hofs) & wide) >> 3;
            uint16_t at = vr16(e->bg, e->bg_mask, row + (c >> 5) * 0x800 + (c & 31) * 2);
            if (!y && !x) ent = at;
            else if (at != ent) return 0;
        }
    }
    int bytes = (cnt & 0x80) ? 64 : 32;
    uint32_t tile = chr + (ent & 0x3FF) * (uint32_t)bytes;
    for (int i = 0; i < bytes; i++) {
        uint8_t b = vr8(e->bg, e->bg_mask, tile + (uint32_t)i);
        if ((cnt & 0x80) ? !b : !(b & 0xF) || !(b >> 4)) return 0;
    }
    return e->solid_val[bg] = 1;
}

/* Whether tile `tile` of a BG draws nothing: every pixel transparent. */
static int tile_blank(const Engine *e, uint32_t chr, uint32_t tile, int bpp8) {
    uint32_t bytes = bpp8 ? 64 : 32;
    for (uint32_t k = 0; k < bytes; k++) if (vr8(e->bg, e->bg_mask, chr + tile * bytes + k)) return 0;
    return 1;
}

/* A 256x256 block of a map: 0 when it draws nothing, 2 when each of its rows of tiles draws in every tile or in none
 * (a fill, not a figure), else 1. */
static int block_drawn(const Engine *e, uint32_t base, uint32_t chr, int bpp8) {
    int8_t blank[1024];
    memset(blank, -1, sizeof blank);
    int drawn = 0, fill = 1;
    for (uint32_t row = 0; row < 32; row++) {
        int n = 0;
        for (uint32_t col = 0; col < 32; col++) {
            uint16_t tile = vr16(e->bg, e->bg_mask, base + row * 64 + col * 2) & 0x3FF;
            if (blank[tile] < 0) blank[tile] = (int8_t)tile_blank(e, chr, tile, bpp8);
            n += !blank[tile];
        }
        drawn |= n > 0, fill &= n == 0 || n == 32;
    }
    return drawn ? 1 + fill : 0;
}

/* Zoom out: a battle effect on a 512x512 map that holds its picture 256 wide in one 256-row half (its right 256
 * columns drawing nothing there) and 512 wide in the other: a SNES layer 256 wide and 512 tall, the rows the screen
 * shows widened for their scroll. Lavos's flames: the rows above the screen are the map's last ones, and the margins
 * there and on the screen's top 16 lines, in the empty right half, were black beside the yellow over the screen's
 * columns, which had black notches too where a line's scroll reached that half. In that half the columns wrap at 256
 * (bg_text_cols), going on with the picture's own columns. A half whose left block is a fill and whose right one
 * draws nothing is drawn so too, whatever the other half holds: the yellow wall that rises as the flames begin, the
 * map's right half not drawn yet (a figure there, Frog Squash's frog alone in its block, stays one). The halves drawn
 * so (bit by half, top first), kept by frame for the registers they were found with. */
static int half_256(Engine *e, int bg, uint32_t dispcnt) {
    uint16_t cnt = reg16(e, 0x08 + 2 * bg);
    if ((cnt & 0xC000) != 0xC000) return 0;
    uint32_t chr = ((cnt >> 2) & 0xF) * 0x4000u, scr = ((cnt >> 8) & 0x1F) * 0x800u;
    if (e->id == 0) {
        chr += ((dispcnt >> 24) & 7) * 0x10000u;
        scr += ((dispcnt >> 27) & 7) * 0x10000u;
    }
    uint64_t key = (uint64_t)cnt << 48 | (uint64_t)chr << 24 | scr;
    if (e->half_key[bg] == key) return e->half_val[bg];
    int bpp8 = cnt & 0x80, drawn[4], val = 0;
    for (int b = 0; b < 4; b++) drawn[b] = block_drawn(e, scr + (uint32_t)b * 0x800, chr, bpp8);
    for (int r = 0; r < 2; r++) /* blocks: top-left, top-right, bottom-left, bottom-right */
        if (!drawn[2 * r + 1] && drawn[2 * r] && (drawn[2 * (1 - r) + 1] || drawn[2 * r] == 2)) val |= 1 << r;
    e->half_key[bg] = key, e->half_val[bg] = (uint8_t)val;
    return val;
}

/* Column `from` of a line copied to column `to`, with its source. */
static inline void copy_col(uint16_t *out, HdLine *hd, int to, int from) {
    out[to] = out[from];
    if (hd) hd->src[to] = hd->src[from], hd->pal[to] = hd->pal[from];
}

/* Layer (0-3 BG, 4 OBJ, 5 backdrop) holds still on screen while camera smoothing slides the room (Engine.still_bgs). */
static int still_layer(const Engine *e, int layer) { return layer == 5 || (layer < 4 && (e->still_bgs >> layer & 1)); }

/* The still layer holds something this frame: still BGs, or the world map's clouds. */
static int still_used(const Engine *e) { return e->still_bgs || e->clouds; }

/* Text BG bg's map entry under screen pixel (x, y), as bg_text_cols reads it. */
static uint16_t bg_entry(const Engine *e, int bg, uint32_t dispcnt, int x, int y) {
    uint16_t cnt = reg16(e, 0x08 + 2 * bg);
    uint32_t hofs = reg16(e, 0x10 + 4 * bg), vofs = reg16(e, 0x12 + 4 * bg);
    if ((cnt & 0x4000) && (e->view_bgs >> bg & 1)) hofs += (uint32_t)e->bg_dx[bg], vofs += (uint32_t)e->bg_dy[bg];
    if (cnt & 0x4000) vofs += (uint32_t)e->drift_dy[bg];
    uint32_t w = (cnt & 0x4000) ? 512 : 256, h = (cnt & 0x8000) ? 512 : 256, scr = ((cnt >> 8) & 0x1F) * 0x800u;
    if (e->id == 0) scr += ((dispcnt >> 27) & 7) * 0x10000u;
    uint32_t xx = (uint32_t)(x + (int)hofs) & (w - 1), yy = (uint32_t)(y + (int)vofs) & (h - 1);
    uint32_t block = (xx >> 8) + (yy >> 8) * (w >> 8);
    return vr16(e->bg, e->bg_mask, scr + block * 0x800 + ((yy & 255) >> 3) * 64 + ((xx & 255) >> 3) * 2);
}

/* Whether text BG bg shows the same rows again every period lines over the screen's lines: the game writes its ring
 * for those only, and the zoom out's rows above and below the screen read the rest of it (ws_bg_row_period). */
static int bg_rows_repeat(const Engine *e, int bg, uint32_t dispcnt, int period) {
    if (period <= 0 || period > SCREEN_H - 4 * 8) return 0;
    for (int y = 0; y + period < SCREEN_H; y += 8)
        for (int x = 0; x < SCREEN_W; x += 8)
            if (bg_entry(e, bg, dispcnt, x, y) != bg_entry(e, bg, dispcnt, x, y + period)) return 0;
    return 1;
}

/* Whether text BG bg's map lays its tiles out as one of the BGs in bgs does over the screen: where that BG has a tile
 * (on half the screen's cells at least), 7/8 of them flipped the same way and a quarter a tile number the same
 * distance from its. Lavos's core lights its rays by a brighter copy on BG3, their own tiles in BG2's layout (the
 * same cells flipped, 704 of 768, half of them tiles 32 apart); its forest and the pictures of its past forms there
 * matched on 86 to 212. BG1, its rays' few priority tiles, is no layout to go by. */
static int same_layout(const Engine *e, int bg, int bgs, uint32_t dispcnt) {
    enum { CELLS = (SCREEN_W / 8) * (SCREEN_H / 8) };
    static uint16_t dist[1024];
    for (int b = 0; b < 4; b++) {
        if (b == bg || !(bgs >> b & 1)) continue;
        int n = 0, flips = 0, best = 0;
        memset(dist, 0, sizeof dist);
        for (int y = 0; y < SCREEN_H; y += 8)
            for (int x = 0; x < SCREEN_W; x += 8) {
                uint16_t a = bg_entry(e, b, dispcnt, x, y), c = bg_entry(e, bg, dispcnt, x, y);
                if (!(a & 0x3FF)) continue;
                n++, flips += (a & 0xC00) == (c & 0xC00);
                int d = ++dist[(c - a) & 0x3FF];
                if (d > best) best = d;
            }
        if (n * 2 >= CELLS && flips * 8 >= n * 7 && best * 4 >= n) return 1;
    }
    return 0;
}

/* Widescreen: a radial picture centred in a one-screen room (ws_radial: the rays around the battle in Lavos's core),
 * stretched about the room's middle so that the room's edges reach the view's: each side by its own share, the
 * middle staying in place. A scale about the middle takes rays to rays, so the picture stays a burst from it, and
 * its animation (the game cycling its colours) is its own throughout. Carried on beyond the room instead, each ray
 * from the colour at the room's edge on along its cycle, the picture is not like itself further out (its colours at
 * twice the distance no more alike than any two), and the margins showed blocks. The room's pixels are drawn once
 * a frame into radial_pic (the BG's registers as the frame's first line has them: the room's are still). */
static uint16_t radial_pic[3][VIDEO_ROWS_MAX * VIDEO_LINE_MAX];
static uint32_t radial_src[3][VIDEO_ROWS_MAX * VIDEO_LINE_MAX];
static uint8_t radial_pal[3][VIDEO_ROWS_MAX * VIDEO_LINE_MAX];

/* The room's rows of a radial picture on BG bg (-1: the room's own) drawn this frame: those beyond the screen too,
 * but for a copy laid out as another BG's (radial_screen), the game's over the screen alone (the rows above it held
 * other tiles, a strip stretched over the top of the view). */
static void radial_rows(const Engine *e, int bg, int *y0, int *y1) {
    int screen = bg >= 0 && (e->radial_screen >> bg & 1);
    int top = screen ? 0 : -e->rows, bottom = screen ? SCREEN_H : SCREEN_H + e->rows;
    *y0 = SDL_max(e->radial.y0, top), *y1 = SDL_min(e->radial.y1, bottom);
}

/* The room's pixel a radial picture on BG bg stretched to the view shows at (x, y): each side scaled by the view's
 * edge to the middle over the room's edge to it (1 where the room reaches it), clamped into its rows (radial_rows). */
static void radial_point(const Engine *e, int bg, int x, int y, int *sx, int *sy) {
    const WsRadial *rd = &e->radial;
    int m = e->margin, y0, y1;
    int x0 = SDL_max(rd->x0, -m), x1 = SDL_min(rd->x1, SCREEN_W + m);
    radial_rows(e, bg, &y0, &y1);
    float cx = (rd->x0 + rd->x1) * 0.5f, cy = (rd->y0 + rd->y1) * 0.5f, fx = x + 0.5f, fy = y + 0.5f;
    float sl = SDL_max((cx + m) / (cx - x0), 1.0f), sr = SDL_max((SCREEN_W + m - cx) / (x1 - cx), 1.0f);
    float st = SDL_max((cy + e->rows) / (cy - y0), 1.0f), sb = SDL_max((SCREEN_H + e->rows - cy) / (y1 - cy), 1.0f);
    *sx = SDL_clamp((int)SDL_floorf(cx + (fx - cx) / (fx < cx ? sl : sr)), x0, x1 - 1);
    *sy = SDL_clamp((int)SDL_floorf(cy + (fy - cy) / (fy < cy ? st : sb)), y0, y1 - 1);
}

static void bg_radial(Engine *e, int bg, int y, uint32_t dispcnt, uint16_t cnt, uint16_t hofs, uint16_t vofs, uint16_t *out,
                      HdLine *hd) {
    int m = e->margin, k = bg - 1; /* BG1-3 */
    const WsRadial *rd = &e->radial;
    int x0 = SDL_max(rd->x0, -m), x1 = SDL_min(rd->x1, SCREEN_W + m), y0, y1;
    radial_rows(e, bg, &y0, &y1);
    if (x0 >= x1 || y0 >= y1) return;
    if (!(e->radial_built >> bg & 1)) {
        static HdLine row_hd;
        e->radial_built |= (uint8_t)(1u << bg);
        for (int r = y0; r < y1; r++) {
            uint16_t *row = &radial_pic[k][FROW(e, r)];
            memset(row, 0, VIDEO_LINE_MAX * sizeof *row);
            bg_text_cols(e, bg, r, dispcnt, cnt, hofs, vofs, x0, x1, row, hd ? &row_hd : NULL);
            if (hd) {
                memcpy(&radial_src[k][FROW(e, r)], row_hd.src, sizeof row_hd.src);
                memcpy(&radial_pal[k][FROW(e, r)], row_hd.pal, sizeof row_hd.pal);
            }
        }
    }
    for (int x = -m; x < SCREEN_W + m; x++) {
        int sx, sy;
        radial_point(e, bg, x, y, &sx, &sy);
        int at = FROW(e, sy) + sx + m;
        if (!(radial_pic[k][at] & OPAQUE)) continue;
        out[x + m] = radial_pic[k][at];
        if (hd) hd->src[x + m] = radial_src[k][at], hd->pal[x + m] = radial_pal[k][at];
    }
}

/* Widescreen: a BG pinned to a place of the room (ws_screen_bgs): left of it, its art with its right side at the pin,
 * at one size, just enough for the art to reach the view's left side with the pin at its farthest; right of it the BG
 * as drawn. Beside the stairs of Magus's castle the sky's art (the moon's left half and clouds) ends behind the tower,
 * which the zoomed out view makes narrower: its cut at the tower's left side, no view shows past the art, its cut ends,
 * black bands and the moon again below. Read from the map, not the BG's ring: beside the screen the ring holds the
 * fill's other cuts of it. The picture is drawn once a frame into screen_pic, the screen's rows. */
enum { SCREEN_PIC_W = 512, SCREEN_PIC_PAD = 128 }; /* and its map's rows above and below the screen's */
static uint16_t screen_pic[SCREEN_H + 2 * SCREEN_PIC_PAD][SCREEN_PIC_W];

static void bg_screen(Engine *e, int bg, int y, uint32_t dispcnt, uint16_t cnt, uint16_t *out, HdLine *hd) {
    int m = e->margin;
    int ax = e->screen_ax, av = ax - e->view_x; /* the pin: on the DS screen, and in the view */
    int w = SCREEN_PIC_W, x0 = ax - w; /* the picture's columns up to the pin: past its map's left side, its right side's */
    if (av <= -m) return;
    if (!(e->screen_built >> bg & 1)) {
        e->screen_built |= (uint8_t)(1u << bg);
        uint32_t chr = ((cnt >> 2) & 0xF) * 0x4000u + (e->id ? 0 : ((dispcnt >> 24) & 7) * 0x10000u);
        for (int r = -SCREEN_PIC_PAD; r < SCREEN_H + SCREEN_PIC_PAD; r++) {
            int ly = e->screen_top + r, row = (ly >> 3) & 63;
            for (int i = 0; i < w; i++) {
                int lx = e->screen_art - w + i, c = lx >> 3; /* the art's right side at the pin */
                uint32_t ent = e->screen_map[row * 64 + (c & 63)], tile = ent & 0x3FF, pal = ent >> 12;
                int px = lx & 7, py = ly & 7;
                if (ent & 0x400) px ^= 7;
                if (ent & 0x800) py ^= 7;
                uint32_t b = vr8(e->bg, e->bg_mask, chr + tile * 32 + (uint32_t)(py * 4 + px / 2));
                uint32_t idx = (px & 1) ? b >> 4 : b & 0xF;
                screen_pic[r + SCREEN_PIC_PAD][i] = idx ? pal16(e->pal + pal * 32 + idx * 2) | OPAQUE : 0;
            }
        }
    }
    /* One size throughout: scaled by how far the pin is from the view's side, the sky grew as the party went left; at
     * the DS screen's size the moon stood too big; scaled up to cover the view's rows from the screen's alone, it grew
     * near the stairs' top, where the view shifts down. The rows beyond the screen's come from the map. */
    float cy = SCREEN_H / 2.0f, vy = cy - (float)e->view_y;
    float sc = (float)(e->screen_reach + m) / (float)e->screen_art; /* the art just reaches the view's side with the pin at its farthest */
    int sy = SDL_clamp((int)SDL_floorf(cy + (y + 0.5f - vy) / sc), -SCREEN_PIC_PAD, SCREEN_H + SCREEN_PIC_PAD - 1) + SCREEN_PIC_PAD;
    for (int x = -m; x < av && x < SCREEN_W + m; x++) {
        int sx = (int)SDL_floorf(ax + (x + 0.5f - av) / sc) - x0;
        sx = SDL_clamp(sx, 0, w - 1);
        out[x + m] = screen_pic[sy][sx];
        if (hd) hd->src[x + m] = 0;
    }
}

/* Reference for EGG_RENDER_CHECK (removed once the speed-up is done). */
static void bg_radial_ref(Engine *e, int bg, int y, uint32_t dispcnt, uint16_t cnt, uint16_t hofs, uint16_t vofs, uint16_t *out,
                      HdLine *hd) {
    int m = e->margin, k = bg - 1; /* BG1-3 */
    const WsRadial *rd = &e->radial;
    int x0 = SDL_max(rd->x0, -m), x1 = SDL_min(rd->x1, SCREEN_W + m), y0, y1;
    radial_rows(e, bg, &y0, &y1);
    if (x0 >= x1 || y0 >= y1) return;
    if (!(e->radial_built >> bg & 1)) {
        static HdLine row_hd;
        e->radial_built |= (uint8_t)(1u << bg);
        for (int r = y0; r < y1; r++) {
            uint16_t *row = &radial_pic[k][FROW(e, r)];
            memset(row, 0, VIDEO_LINE_MAX * sizeof *row);
            bg_text_cols_ref(e, bg, r, dispcnt, cnt, hofs, vofs, x0, x1, row, hd ? &row_hd : NULL);
            if (hd) {
                memcpy(&radial_src[k][FROW(e, r)], row_hd.src, sizeof row_hd.src);
                memcpy(&radial_pal[k][FROW(e, r)], row_hd.pal, sizeof row_hd.pal);
            }
        }
    }
    for (int x = -m; x < SCREEN_W + m; x++) {
        int sx, sy;
        radial_point(e, bg, x, y, &sx, &sy);
        int at = FROW(e, sy) + sx + m;
        if (!(radial_pic[k][at] & OPAQUE)) continue;
        out[x + m] = radial_pic[k][at];
        if (hd) hd->src[x + m] = radial_src[k][at], hd->pal[x + m] = radial_pal[k][at];
    }
}

/* Widescreen: the other layers of a radial picture's room (radial_kept: the background under Lavos's core's rays, a
 * forest in its last form), drawn line for line as the DS screen shows them, each line with its own scroll: the game
 * waves the forest by HDMA, its lines' HOFS a few pixels either way of the room's (BG2's). Only the room's columns of
 * the picture show, wherever a line's scroll takes them, so its sides wave as its lines do; beyond, the layer's map
 * holds other tiles (a red line past the forest's right side, which the DS screen showed at its right edge where a
 * line waved that far). Not stretched to the view as the rays are: drawn once a frame with one line's scroll for
 * all, the forest lost its waves; zoomed, its lines repeated and its top and bottom waved out of step. */
static void bg_radial_kept(Engine *e, int bg, int y, uint32_t dispcnt, uint16_t cnt, uint16_t hofs, uint16_t vofs, uint16_t *out,
                           HdLine *hd) {
    int m = e->margin;
    const WsRadial *rd = &e->radial;
    if (y < rd->y0 || y >= rd->y1) return;
    int wave = (int)(((hofs - reg16(e, 0x18) + 256) & 511) - 256); /* the line's scroll against the room's */
    int x0 = SDL_max(rd->x0 - wave, -m), x1 = SDL_min(rd->x1 - wave, SCREEN_W + m); /* the room's columns on this line */
    if (x0 < x1) bg_text_cols(e, bg, y, dispcnt, cnt, hofs, vofs, x0, x1, out, hd);
}

/* Widescreen: the Black Omen appearing over the Earth (location 0x1f6), three pictures 256 wide: BG1 the moon and the
 * horizon, BG2 the Omen, BG3 the Earth. Beside them the Steam release's edges show the rest of the Omen (steam_line);
 * without a Steam copy, the Omen and the Earth are reflected at their sides and the horizon goes on as its edge columns.
 * The sides are the picture's, not the screen's: as the Omen comes in, each line of BG2 sways a few pixels. The Omen's
 * first 8 columns hold other tiles, which the game hides with WIN0: its last 8 reflected, as the ship is the same on both
 * sides. */
static int omen_sway(uint16_t hofs) { return ((hofs + 256) & 511) - 256; }

/* The screen's picture of one dimension (n pixels), scaled by k about its middle and reflected past its ends: the
 * picture's pixel at view position v (screen coordinates). */
static int zoomed_at(int v, int n, float k) {
    int s = (int)SDL_floorf((float)n / 2 + ((float)v - (float)n / 2) / k);
    s = ((s % (2 * n)) + 2 * n) % (2 * n);
    return s < n ? s : 2 * n - 1 - s;
}

/* A picture one screen big (ws_zoom_bgs: Death Peak's summit's sky, the sun as the egg rises), scaled about the
 * screen's middle and reflected past its sides. Reflected as it is, a wide view showed suns beside the sun; scaled to
 * cover the view, the sun grew and its top was cut. The scale is the least that keeps the sun's flat top above the
 * view and the reflections' suns beyond its sides (the nearer side's). */
static float zoomed_k(const Engine *e) {
    int x0, x1; /* the sun and its glow, those columns of the screen from its top row (ws_zoom_sun) */
    ws_zoom_sun(&x0, &x1);
    float side = SDL_min((float)SCREEN_W / 2 + x0, (float)SCREEN_W * 3 / 2 - x1);
    return SDL_max((float)(SCREEN_H / 2 + e->rows) / (SCREEN_H / 2), (float)(SCREEN_W / 2 + e->margin) / side);
}

static void bg_zoomed(Engine *e, int bg, int y, uint32_t dispcnt, uint16_t cnt, uint16_t hofs, uint16_t vofs, uint16_t *out, HdLine *hd) {
    static uint16_t line_by[2][VIDEO_LINE_MAX];
    static HdLine hd_by[2];
    int m = e->margin, width = SCREEN_W + 2 * m;
    uint16_t *line = line_by[e->id];
    HdLine *lhd = hd ? &hd_by[e->id] : NULL;
    float k = zoomed_k(e);
    memset(line, 0, (size_t)width * sizeof *line);
    if (lhd) memset(lhd->src, 0, (size_t)width * sizeof *lhd->src), memset(lhd->pal, 0, (size_t)width);
    bg_text_cols(e, bg, zoomed_at(y, SCREEN_H, k), dispcnt, cnt, hofs, vofs, 0, SCREEN_W, line, lhd);
    for (int x = -m; x < SCREEN_W + m; x++) {
        int sx = zoomed_at(x, SCREEN_W, k);
        out[m + x] = line[m + sx];
        if (hd) hd->src[m + x] = lhd->src[m + sx], hd->pal[m + x] = lhd->pal[m + sx];
    }
}

static void bg_omen(Engine *e, int bg, int y, uint32_t dispcnt, uint16_t cnt, uint16_t hofs, uint16_t vofs, uint16_t *out, HdLine *hd) {
    static uint16_t row_by[2][VIDEO_LINE_MAX];
    static HdLine row_hd_by[2];
    uint16_t *row = row_by[e->id];
    HdLine *row_hd = hd ? &row_hd_by[e->id] : NULL;
    int m = e->margin, sway = omen_sway(hofs);
    memset(row, 0, (size_t)(SCREEN_W + 2 * m) * sizeof *row);
    if (row_hd) memset(row_hd->src, 0, (size_t)(SCREEN_W + 2 * m) * sizeof *row_hd->src), memset(row_hd->pal, 0, (size_t)(SCREEN_W + 2 * m));
    bg_text_cols(e, bg, y, dispcnt, cnt, 0, vofs, 0, SCREEN_W, row, row_hd);
    int ox, oy, edges = ws_steam_bg(2, &ox, &oy); /* the rest of the Omen: steam_line has what each column shows */
    for (int x = 0; bg == 2 && !edges && x < 8; x++) copy_col(row, row_hd, m + x, m + SCREEN_W - 1 - x);
    for (int x = -m; x < SCREEN_W + m; x++) {
        int c = x + sway;
        if (bg == 1) c = SDL_clamp(c, 0, SCREEN_W - 1);
        else c &= 2 * SCREEN_W - 1, c = c < SCREEN_W ? c : 2 * SCREEN_W - 1 - c;
        out[m + x] = row[m + c];
        if (hd) hd->src[m + x] = row_hd->src[m + c], hd->pal[m + x] = row_hd->pal[m + c];
    }
}

/* Reference for EGG_RENDER_CHECK (removed once the speed-up is done). */
static void bg_radial_kept_ref(Engine *e, int bg, int y, uint32_t dispcnt, uint16_t cnt, uint16_t hofs, uint16_t vofs, uint16_t *out,
                           HdLine *hd) {
    int m = e->margin;
    const WsRadial *rd = &e->radial;
    if (y < rd->y0 || y >= rd->y1) return;
    int wave = (int)(((hofs - reg16(e, 0x18) + 256) & 511) - 256); /* the line's scroll against the room's */
    int x0 = SDL_max(rd->x0 - wave, -m), x1 = SDL_min(rd->x1 - wave, SCREEN_W + m); /* the room's columns on this line */
    if (x0 < x1) bg_text_cols_ref(e, bg, y, dispcnt, cnt, hofs, vofs, x0, x1, out, hd);
}

/* The last row (screen lines) of an overlay that stands in one tile, the same down both sides of the screen, or 0 for
 * another. Such a picture is a SNES screen, 224 lines tall: its map holds 32 lines past the DS's last one, its own as
 * long as the tile is at their sides too. The light through the Blackbird's grates (BG0: a clear disc in the dark) is
 * cut by the DS screen 13 lines before it closes, and gone on as its edge rows, it hung below the disc as a column, a
 * keyhole. Past its rows, above and below, is the tile alone. */
static int overlay_end(const Engine *e, int bg, uint32_t dispcnt) {
    enum { PICTURE_H = 224 };
    if ((reg16(e, 0x10 + 4 * bg) | reg16(e, 0x12 + 4 * bg)) & 0x1F8) return 0; /* scrolled: not the map's top left */
    uint16_t around = bg_entry(e, bg, dispcnt, 0, 0);
    if (!(around & 0x3FF)) return 0;
    int y = 0, end = PICTURE_H - (reg16(e, 0x12 + 4 * bg) & 7);
    while (y < end && bg_entry(e, bg, dispcnt, 0, y) == around && bg_entry(e, bg, dispcnt, SCREEN_W - 1, y) == around) y++;
    return y < SCREEN_H ? 0 : y - 1;
}

/* The row of overlay bg drawn on row y: past the screen its own (overlay_end), else the screen's nearest. */
static int overlay_row(const Engine *e, int bg, int y) {
    return SDL_clamp(y, 0, SDL_max(e->overlay_last[bg], SCREEN_H - 1));
}

/* Row y is past an overlay that stands in one tile: that tile alone, all along it. */
static int overlay_past(const Engine *e, int bg, int y) {
    return (e->overlay_bgs >> bg & 1) && e->overlay_last[bg] && (y < 0 || y > e->overlay_last[bg]);
}

/* The bars of a grate looked down through (the Blackbird's, under its light: BG0, overlay_last). The game writes them in
 * the room's own BG1 map, over its 256 columns alone, so in the wide view they ended at the DS screen's sides, over the
 * room going on beside them. A bar is a row of one tile all along those columns with the same tile upside down all
 * along the next: no row of the room's on BG1 is (its dark is one tile, the same way up in each row), and the rest of
 * the layer goes on as the room. */
static void grate_find(Engine *e, uint32_t dispcnt) {
    uint16_t cnt = reg16(e, 0x0A), hofs = reg16(e, 0x14), vofs = reg16(e, 0x16), tile[SCREEN_H / 8 + 1];
    e->bars = 0;
    memset(e->bar_lines, 0, sizeof e->bar_lines);
    if (!e->margin || !((e->overlay_bgs & 1) && e->overlay_last[0]) || !(dispcnt & 0x200) || (cnt & 0xC000) != 0x4000) return;
    uint32_t scr = ((cnt >> 8) & 0x1F) * 0x800u + (e->id ? 0 : ((dispcnt >> 27) & 7) * 0x10000u);
    int fine = vofs & 7;
    for (int r = 0; r <= SCREEN_H / 8; r++) { /* the game's rows, without the view's shift; 0: not one tile */
        for (int x = 0; x < SCREEN_W; x += 8) {
            uint32_t xx = (uint32_t)(x + hofs) & 511, yy = (uint32_t)(r * 8 + vofs) & 255;
            uint16_t ent = vr16(e->bg, e->bg_mask, scr + (xx >> 8) * 0x800 + (yy >> 3) * 64 + ((xx & 255) >> 3) * 2);
            if (!x) tile[r] = ent & 0x3FF ? ent : 0;
            else if (ent != tile[r]) tile[r] = 0;
        }
    }
    for (int r = 0; r < SCREEN_H / 8; r++) {
        if (!tile[r] || tile[r + 1] != (tile[r] ^ 0x800)) continue;
        for (int y = SDL_max(r * 8 - fine, 0); y < SDL_min(r * 8 - fine + 16, SCREEN_H); y++) e->bar_lines[y] = e->bars = 1;
    }
}

/* Row y of BG1: a bar's line goes on past the game's columns to the view's sides, as its tile repeated. */
static void grate_line(const Engine *e, int y, uint16_t *out, HdLine *hd) {
    int shift = e->view_bgs >> 1 & 1, m = e->margin, line = y + (shift ? e->bg_dy[1] : 0);
    if (!e->bars || line < 0 || line >= SCREEN_H || !e->bar_lines[line]) return;
    int dx = shift ? ((e->bg_dx[1] + 256) & 511) - 256 : 0, mid = SCREEN_W / 2 - dx; /* the game's middle column, on the view */
    if (mid < -m || mid + 8 > SCREEN_W + m) return;
    for (int x = -m; x < SCREEN_W + m; x++)
        if (x + dx < 0 || x + dx >= SCREEN_W) copy_col(out, hd, m + x, m + mid + ((x + dx) & 7));
}

/* The margins of a picture fixed to the screen: the screen reflected (mirror_bg), or its edge columns (overlay_bgs). */
static void picture_sides(const Engine *e, int bg, uint16_t hofs, uint16_t *out, HdLine *hd) {
    int m = e->margin, h = hofs & 7; /* at the picture's own sides, which a shaking screen moves by a few columns */
    if (hofs & 0x1F8) return;
    if (e->mirror_bg >> bg & 1) {
        for (int x = -m; x < -h; x++) copy_col(out, hd, m + x, m + (-1 - x - 2 * h));
        for (int x = SCREEN_W - h; x < SCREEN_W + m; x++) copy_col(out, hd, m + x, m + (2 * SCREEN_W - 1 - x - 2 * h));
    }
    if (e->overlay_bgs >> bg & 1) {
        for (int x = -m; x < -h; x++) copy_col(out, hd, m + x, m - h);
        for (int x = SCREEN_W - h; x < SCREEN_W + m; x++) copy_col(out, hd, m + x, m + SCREEN_W - 1 - h);
    }
}

/* On a text box's lines, the margins of a picture fixed to the screen: the picture's own there too (as the frame
 * started, the box in its BG on the screen's columns). Its map past the screen holds what the game never shows: in the
 * Blackbird's cell (location 0x173) the dimming blended over the room has opaque black there, dark boxes beside the
 * text box. 0: not such a picture. */
static int box_picture_sides(const Engine *e, int bg, int y, uint32_t dispcnt, uint16_t *out, HdLine *hd) {
    static uint16_t line_by[2][VIDEO_LINE_MAX];
    static HdLine hd_by[2];
    uint16_t *line = line_by[e->id];
    HdLine *lhd = hd ? &hd_by[e->id] : NULL;
    const uint16_t *f = e->frame_bg[bg];
    int m = e->margin, right = m + SCREEN_W;
    if (!((e->mirror_bg | e->overlay_bgs) >> bg & 1) || (e->frame_solid >> bg & 1)) return 0;
    memset(line, 0, (size_t)(right + m) * sizeof *line);
    if (lhd) memset(lhd->src, 0, (size_t)(right + m) * sizeof *lhd->src), memset(lhd->pal, 0, (size_t)(right + m));
    bg_text_cols(e, bg, y, dispcnt, f[0], f[1], f[2], -m, SCREEN_W + m, line, lhd);
    picture_sides(e, bg, f[1], line, lhd);
    memcpy(out, line, (size_t)m * sizeof *out), memcpy(out + right, line + right, (size_t)m * sizeof *out);
    if (lhd) {
        memcpy(hd->src, lhd->src, (size_t)m * sizeof *hd->src), memcpy(hd->src + right, lhd->src + right, (size_t)m * sizeof *hd->src);
        memcpy(hd->pal, lhd->pal, (size_t)m), memcpy(hd->pal + right, lhd->pal + right, (size_t)m);
    }
    return 1;
}

/* Text BG bg's line y, in two steps: BG_COLS fetches its columns (bg_text_cols: queued while bg_batch_on), BG_REST
 * does what reads them (copies into the margins) and the radial pictures, whole. Run as BG_COLS for each BG, then
 * bg_batch_run, then BG_REST, the line's columns are fetched in one hand-off; the choices made are the same in both
 * steps (registers and Engine fields the steps do not write). */
enum { BG_COLS = 1, BG_REST = 2, BG_UNPINNED = 4 };
static void bg_text_steps(Engine *e, int bg, int y, uint32_t dispcnt, uint16_t *out, HdLine *hd, int steps) {
    int m = e->margin, cols = steps & BG_COLS, rest = steps & BG_REST;
    uint16_t cnt = reg16(e, 0x08 + 2 * bg), hofs = reg16(e, 0x10 + 4 * bg), vofs = reg16(e, 0x12 + 4 * bg);
    if (m && e->omen && bg && (cnt & 0xC000) == 0x4000) {
        if (rest) bg_omen(e, bg, y, dispcnt, cnt, hofs, vofs, out, hd);
        return;
    }
    if (m && (e->zoom_bgs >> bg & 1) && !box_bg(e, bg)) { /* not a text box's BG0 */
        if (rest) bg_zoomed(e, bg, y, dispcnt, cnt, hofs, vofs, out, hd);
        return;
    }
    if (m && (e->screen_bgs >> bg & 1) && bg && (cnt & 0xC000) == 0x4000 && !(steps & BG_UNPINNED)) {
        bg_text_steps(e, bg, y, dispcnt, out, hd, steps | BG_UNPINNED);
        if (rest) bg_screen(e, bg, y, dispcnt, cnt, out, hd);
        return;
    }
    if (m && (e->radial_bgs >> bg & 1) && bg && (cnt & 0xC000) == 0x4000) { /* the room's 512 x 256 maps */
        if (rest) bg_radial(e, bg, y, dispcnt, cnt, hofs, vofs, out, hd);
        return;
    }
    if (m && (e->radial_kept >> bg & 1) && (cnt & 0xC000) == 0x4000) {
        if (rest) bg_radial_kept(e, bg, y, dispcnt, cnt, hofs, vofs, out, hd);
        return;
    }
    /* The room's pictures (mirrored, overlays, clipped) are the layers as the frame started: on a text box's lines the game
     * switched the BG to the box's map (box_bg), drawn as it is. Location 0x1db clips its BG0, and the box's text,
     * BG0 there, was read that many rows lower under zoom out: drawn above the box, or off the screen. */
    int pics = m && !box_bg(e, bg) ? e->mirror_bg | e->overlay_bgs | e->clip_bgs : 0;
    /* A picture reflected at the screen's sides is at its top and bottom too; an overlay goes on as its edge rows. */
    if ((pics & e->mirror_bg & ~e->ring_bgs) >> bg & 1) y = y < 0 ? -1 - y : y >= SCREEN_H ? 2 * SCREEN_H - 1 - y : y;
    int past = ((pics & e->overlay_bgs) >> bg & 1) && overlay_past(e, bg, y);
    if ((pics & e->overlay_bgs) >> bg & 1) y = overlay_row(e, bg, y);
    /* A BG of a room that repeats down its rows, showing them so on the screen, repeats them beyond it: a layer the
     * fill does not write (one scrolling on its own) has only the screen's rows written (Future's corridor walls, BG3,
     * ended on the screen's lines in black). */
    if ((pics & e->clip_bgs) >> bg & 1) {
        y += e->rows;
        if (y < 0 || y >= SCREEN_H) return;
    }
    if (m && e->held_bgs && (y < 0 || y >= SCREEN_H)) return; /* see Engine.held_bgs */
    int period = m ? e->row_period[bg] : 0;
    if (period && (y < 0 || y >= SCREEN_H)) y = y < 0 ? y + (-y + period - 1) / period * period : y - (y - SCREEN_H + period) / period * period;
    if (m && (e->stream_bgs >> bg & 1) && y >= SCREEN_H) { /* below the screen: its last whole tile row */
        int dv = cnt & 0x4000 ? e->drift_dy[bg] + ((e->view_bgs >> bg & 1) ? e->bg_dy[bg] : 0) : 0;
        int g = SCREEN_H - 8 - ((SCREEN_H + vofs + dv) & 7);
        y = g + (y - g) % 8;
    }
    int solid = m && (e->solid_bgs >> bg & 1);
    if (solid && (y < 0 || y >= SCREEN_H)) y &= 7; /* a screen line with the same row of the tile */
    if (!m || (cnt & 0x4000) || e->repeat_256 || solid) {
        if (cols) bg_text_cols(e, bg, y, dispcnt, cnt, hofs, vofs, ((pics & e->clip_bgs) >> bg & 1) ? 0 : -m, ((pics & e->clip_bgs) >> bg & 1) ? SCREEN_W : SCREEN_W + m, out, hd);
        if (!rest) return;
        if (solid && (cnt & 0x4000)) { /* one tile on the screen's columns of a 512-wide map: the margins repeat it */
            for (int k = 0; k < m; k++)
                copy_col(out, hd, k, m + ((k - m) & 7)), copy_col(out, hd, m + SCREEN_W + k, m + ((SCREEN_W + k) & 7));
            return;
        }
        if (m) picture_sides(e, bg, hofs, out, hd);
        for (int x = 0; past && x < SCREEN_W; x++) copy_col(out, hd, m + x, m);
        if (m && ((e->repeat_bgs & ~e->wide_bgs) >> bg & 1)) {
            for (int k = 0; k < m; k++) copy_col(out, hd, k, k + SCREEN_W), copy_col(out, hd, m + SCREEN_W + k, m + k);
        }
        return;
    }
    if (cols) bg_text_cols(e, bg, y, dispcnt, cnt, hofs, vofs, 0, SCREEN_W, out, hd);
    if (e->edge_bgs >> bg & 1) {
        if (!rest) return;
        /* The Epoch's cockpit over the lava: its dashboard, a 256-wide picture, goes on as its side columns. Beneath it
         * the game zeroes the perspective of the lava (pa 0: one colour a line), which the margins showed beside it. */
        for (int k = 0; k < m; k++) copy_col(out, hd, k, m), copy_col(out, hd, m + SCREEN_W + k, m + SCREEN_W - 1);
        return;
    }
    if (margin_bg(e, bg) && frame_shown(e, bg)) {
        if (rest && box_picture_sides(e, bg, y, dispcnt, out, hd)) return; /* over the map's columns, drawn by now */
        if (!cols) return;
        const uint16_t *f = e->frame_bg[bg], *scroll = room_scroll(e, bg, y);
        int fy = (e->frame_solid >> bg & 1) && (y < 0 || y >= SCREEN_H) ? y & 7 : y; /* a one-tile overlay: its tile's row */
        bg_text_cols(e, bg, fy, dispcnt, f[0], scroll[0], scroll[1], -m, 0, out, hd);
        bg_text_cols(e, bg, fy, dispcnt, f[0], scroll[0], scroll[1], SCREEN_W, SCREEN_W + m, out, hd);
    }
}

static void bg_text(Engine *e, int bg, int y, uint32_t dispcnt, uint16_t *out, HdLine *hd) {
    bg_text_steps(e, bg, y, dispcnt, out, hd, BG_COLS | BG_REST);
}

/* Reference for EGG_RENDER_CHECK (removed once the speed-up is done). */
static void bg_text_ref(Engine *e, int bg, int y, uint32_t dispcnt, uint16_t *out, HdLine *hd) {
    int m = e->margin;
    uint16_t cnt = reg16(e, 0x08 + 2 * bg), hofs = reg16(e, 0x10 + 4 * bg), vofs = reg16(e, 0x12 + 4 * bg);
    if (m && e->omen && bg && (cnt & 0xC000) == 0x4000) {
        bg_omen(e, bg, y, dispcnt, cnt, hofs, vofs, out, hd);
        return;
    }
    if (m && (e->zoom_bgs >> bg & 1) && !box_bg(e, bg)) {
        bg_zoomed(e, bg, y, dispcnt, cnt, hofs, vofs, out, hd);
        return;
    }
    if (m && (e->radial_bgs >> bg & 1) && bg && (cnt & 0xC000) == 0x4000) { /* the room's 512 x 256 maps */
        bg_radial_ref(e, bg, y, dispcnt, cnt, hofs, vofs, out, hd);
        return;
    }
    if (m && (e->radial_kept >> bg & 1) && (cnt & 0xC000) == 0x4000) {
        bg_radial_kept_ref(e, bg, y, dispcnt, cnt, hofs, vofs, out, hd);
        return;
    }
    /* The room's pictures (mirrored, overlays, clipped) are the layers as the frame started: on a text box's lines the game
     * switched the BG to the box's map (box_bg), drawn as it is. Location 0x1db clips its BG0, and the box's text,
     * BG0 there, was read that many rows lower under zoom out: drawn above the box, or off the screen. */
    int pics = m && !box_bg(e, bg) ? e->mirror_bg | e->overlay_bgs | e->clip_bgs : 0;
    /* A picture reflected at the screen's sides is at its top and bottom too; an overlay goes on as its edge rows. */
    if ((pics & e->mirror_bg & ~e->ring_bgs) >> bg & 1) y = y < 0 ? -1 - y : y >= SCREEN_H ? 2 * SCREEN_H - 1 - y : y;
    int past = ((pics & e->overlay_bgs) >> bg & 1) && overlay_past(e, bg, y);
    if ((pics & e->overlay_bgs) >> bg & 1) y = overlay_row(e, bg, y);
    /* A BG of a room that repeats down its rows, showing them so on the screen, repeats them beyond it: a layer the
     * fill does not write (one scrolling on its own) has only the screen's rows written (Future's corridor walls, BG3,
     * ended on the screen's lines in black). */
    if ((pics & e->clip_bgs) >> bg & 1) {
        y += e->rows;
        if (y < 0 || y >= SCREEN_H) return;
    }
    if (m && e->held_bgs && (y < 0 || y >= SCREEN_H)) return; /* see Engine.held_bgs */
    int period = m ? e->row_period[bg] : 0;
    if (period && (y < 0 || y >= SCREEN_H)) y = y < 0 ? y + (-y + period - 1) / period * period : y - (y - SCREEN_H + period) / period * period;
    if (m && (e->stream_bgs >> bg & 1) && y >= SCREEN_H) { /* below the screen: its last whole tile row */
        int dv = cnt & 0x4000 ? e->drift_dy[bg] + ((e->view_bgs >> bg & 1) ? e->bg_dy[bg] : 0) : 0;
        int g = SCREEN_H - 8 - ((SCREEN_H + vofs + dv) & 7);
        y = g + (y - g) % 8;
    }
    int solid = m && (e->solid_bgs >> bg & 1);
    if (solid && (y < 0 || y >= SCREEN_H)) y &= 7; /* a screen line with the same row of the tile */
    if (!m || (cnt & 0x4000) || e->repeat_256 || solid) {
        bg_text_cols_ref(e, bg, y, dispcnt, cnt, hofs, vofs, ((pics & e->clip_bgs) >> bg & 1) ? 0 : -m, ((pics & e->clip_bgs) >> bg & 1) ? SCREEN_W : SCREEN_W + m, out, hd);
        if (m) picture_sides(e, bg, hofs, out, hd);
        for (int x = 0; past && x < SCREEN_W; x++) copy_col(out, hd, m + x, m);
        if (m && ((e->repeat_bgs & ~e->wide_bgs) >> bg & 1)) {
            for (int k = 0; k < m; k++) copy_col(out, hd, k, k + SCREEN_W), copy_col(out, hd, m + SCREEN_W + k, m + k);
        }
        return;
    }
    bg_text_cols_ref(e, bg, y, dispcnt, cnt, hofs, vofs, 0, SCREEN_W, out, hd);
    if (e->edge_bgs >> bg & 1) {
        /* The Epoch's cockpit over the lava: its dashboard, a 256-wide picture, goes on as its side columns. Beneath it
         * the game zeroes the perspective of the lava (pa 0: one colour a line), which the margins showed beside it. */
        for (int k = 0; k < m; k++) copy_col(out, hd, k, m), copy_col(out, hd, m + SCREEN_W + k, m + SCREEN_W - 1);
        return;
    }
    if (margin_bg(e, bg) && frame_shown(e, bg)) {
        if (box_picture_sides(e, bg, y, dispcnt, out, hd)) return;
        const uint16_t *f = e->frame_bg[bg], *scroll = room_scroll(e, bg, y);
        int fy = (e->frame_solid >> bg & 1) && (y < 0 || y >= SCREEN_H) ? y & 7 : y; /* a one-tile overlay: its tile's row */
        bg_text_cols_ref(e, bg, fy, dispcnt, f[0], scroll[0], scroll[1], -m, 0, out, hd);
        bg_text_cols_ref(e, bg, fy, dispcnt, f[0], scroll[0], scroll[1], SCREEN_W, SCREEN_W + m, out, hd);
    }
}

/* Affine-family BGs (affine, extended, large bitmap). kind: 0 affine (8-bit map), 1 extended. */
static void bg_affine(Engine *e, int bg, uint32_t dispcnt, int large, uint16_t *out) {
    int i = bg - 2;
    uint16_t cnt = reg16(e, 0x08 + 2 * bg);
    uint32_t pbase = 0x20 + 0x10 * i;
    int32_t pa = (int16_t)reg16(e, pbase), pc = (int16_t)reg16(e, pbase + 4);
    int m = e->margin;
    int32_t x0 = e->ref_x[i] - m * pa, y0 = e->ref_y[i] - m * pc;
    int wrap = cnt & 0x2000;
    uint32_t sz = cnt >> 14;
    uint32_t mode = dispcnt & 7;
    int extended = !large && ((mode == 3 && bg == 3) || (mode == 4 && bg == 3) || (mode == 5));
    uint32_t chr = ((cnt >> 2) & 0xF) * 0x4000u, scr = ((cnt >> 8) & 0x1F) * 0x800u;
    if (e->id == 0) {
        chr += ((dispcnt >> 24) & 7) * 0x10000u;
        scr += ((dispcnt >> 27) & 7) * 0x10000u;
    }

    int bitmap = large || (extended && (cnt & 0x80));
    int direct = extended && (cnt & 0x80) && (cnt & 0x04);
    uint32_t w, h;
    if (large) { w = sz & 1 ? 1024 : 512; h = sz & 1 ? 512 : 1024; }
    else if (bitmap) {
        static const uint32_t bw[4] = {128, 256, 512, 512}, bh[4] = {128, 256, 256, 512};
        w = bw[sz]; h = bh[sz];
    } else {
        w = h = 128u << sz;
    }
    uint32_t bmp = large ? 0 : ((cnt >> 8) & 0x1F) * 0x4000u;
    int ext = (dispcnt & (1u << 30)) != 0;

    for (int x = 0; x < SCREEN_W + 2 * m; x++, x0 += pa, y0 += pc) { /* x: buffer column */
        int32_t tx = x0 >> 8, ty = y0 >> 8;
        if (wrap) { tx &= (int32_t)w - 1; ty &= (int32_t)h - 1; }
        else if (tx < 0 || ty < 0 || tx >= (int32_t)w || ty >= (int32_t)h) continue;
        if (direct) {
            uint16_t c = vr16(e->bg, e->bg_mask, bmp + ((uint32_t)ty * w + (uint32_t)tx) * 2);
            if (c & 0x8000) out[x] = c;
        } else if (bitmap) {
            uint32_t idx = vr8(e->bg, e->bg_mask, bmp + (uint32_t)ty * w + (uint32_t)tx);
            if (idx) out[x] = pal16(e->pal + idx * 2) | OPAQUE;
        } else if (extended) {
            uint16_t ent = vr16(e->bg, e->bg_mask, scr + (((uint32_t)ty >> 3) * (w >> 3) + ((uint32_t)tx >> 3)) * 2);
            uint32_t px = (tx & 7) ^ ((ent & 0x400) ? 7 : 0), py = (ty & 7) ^ ((ent & 0x800) ? 7 : 0);
            uint32_t idx = vr8(e->bg, e->bg_mask, chr + (ent & 0x3FF) * 64 + py * 8 + px);
            if (idx) out[x] = (ext ? ext16(e->bg_ext[bg], (ent >> 12) * 256 + idx) : pal16(e->pal + idx * 2)) | OPAQUE;
        } else {
            uint32_t tile = vr8(e->bg, e->bg_mask, scr + ((uint32_t)ty >> 3) * (w >> 3) + ((uint32_t)tx >> 3));
            uint32_t idx = vr8(e->bg, e->bg_mask, chr + tile * 64 + (ty & 7) * 8 + (tx & 7));
            if (idx) out[x] = pal16(e->pal + idx * 2) | OPAQUE;
        }
    }
}

/* ---- sprites ---- */

typedef struct ObjLine { /* from column -margin, like the layer buffers */
    uint16_t color[VIDEO_LINE_MAX]; /* OPAQUE set when a sprite pixel is present */
    uint8_t prio[VIDEO_LINE_MAX];
    uint8_t alpha[VIDEO_LINE_MAX];  /* 0xFF: normal; 0xFE: semi-transparent; 0..16: bitmap alpha */
    uint8_t win[VIDEO_LINE_MAX];    /* OBJ window mask */
    uint8_t party[VIDEO_LINE_MAX];  /* the pixel's sprite moves with the camera */
    uint8_t ui[VIDEO_LINE_MAX];     /* the pixel's sprite is in screen coordinates (ws_tag_oam); 2: placed at an actor */
    uint16_t placed[VIDEO_LINE_MAX]; /* the first sprite placed at an actor here, whatever covers it (OPAQUE set) */
    uint16_t under[VIDEO_LINE_MAX];  /* the sprite pixel the top one covers (OPAQUE set; HD art's transparent texels) */
    uint8_t under_prio[VIDEO_LINE_MAX];
    HdLine hd;                      /* while hd_on */
} ObjLine;

static const uint8_t obj_w[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
static const uint8_t obj_h[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};

static inline uint16_t oam16(const Engine *e, uint32_t off) {
    uint16_t v;
    memcpy(&v, &rt_oam[e->oam + (off & 0x3FE)], 2);
    return v;
}

/* The map the panel shows: BG3's entries under it (the room's or era's picture), the same through a fade. */
static uint32_t panel_map(const Engine *e, uint32_t dispcnt) {
    uint16_t cnt = reg16(e, 0x0E);
    uint32_t hofs = reg16(e, 0x1C) & 0x1FF, vofs = reg16(e, 0x1E) & 0x1FF, h = 0x811C9DC5u ^ cnt;
    uint32_t w = (cnt & 0x4000) ? 512 : 256, ht = (cnt & 0x8000) ? 512 : 256;
    uint32_t scr = ((cnt >> 8) & 0x1F) * 0x800u + (e->id ? 0 : ((dispcnt >> 27) & 7) * 0x10000u);
    for (int y = SS_MAP_Y; y < SS_MAP_Y + SS_MAP_H; y += 8) {
        for (int x = SS_MAP_X; x < SS_MAP_X + SS_MAP_W; x += 8) {
            uint32_t xx = ((uint32_t)x + hofs) & (w - 1), yy = ((uint32_t)y + vofs) & (ht - 1);
            uint32_t block = (xx >> 8) + (yy >> 8) * (w >> 8);
            h = (h ^ vr16(e->bg, e->bg_mask, scr + block * 0x800 + ((yy & 255) >> 3) * 64 + ((xx & 255) >> 3) * 2)) * 0x01000193u;
        }
    }
    return h;
}

/* Whether bottom_top leaves out what covers the bottom screen's map panel. Buttons cover it (a choice in the text
 * box): sprites bigger than any marker on the map, within the panel, in pieces, so the whole frame's sprites go. The
 * icons beside the panel are as big and their boxes reach into it, with nothing drawn there. The game takes the
 * player's marker away meanwhile, a few frames longer than the buttons are there. */
static int panel_has_ui(const Engine *e) {
    enum { MARKER_GAP = 8 }; /* frames; longer without a sprite, the map has no marker */
    int sprite = 0;
    for (int i = 0; i < 128; i++) {
        uint16_t a0 = oam16(e, i * 8), a1 = oam16(e, i * 8 + 2);
        int shape = a0 >> 14, size = a1 >> 14;
        if ((!(a0 & 0x100) && (a0 & 0x200)) || shape == 3) continue;
        int w = obj_w[shape][size], h = obj_h[shape][size], oy = a0 & 0xFF, ox = a1 & 0x1FF;
        if (oy >= SCREEN_H) oy -= 256;
        if (ox >= 256) ox -= 512;
        if (ox >= SS_MAP_X + SS_MAP_W || ox + w <= SS_MAP_X || oy >= SS_MAP_Y + SS_MAP_H || oy + h <= SS_MAP_Y) continue;
        if (w > 16 || h > 16) {
            if (ox < SS_MAP_X || ox + w > SS_MAP_X + SS_MAP_W || oy < SS_MAP_Y || oy + h > SS_MAP_Y + SS_MAP_H) continue;
            marker_gap = 0;
            return 1;
        }
        sprite = 1;
    }
    marker_gap = sprite ? 0 : SDL_min(marker_gap + 1, MARKER_GAP + 1);
    return !sprite && marker_gap <= MARKER_GAP;
}

/* skip_party: leave out the sprites that move with the camera (the scenery picture of camera smoothing).
 * shift: draw the sprites starting above row e->sel_rows that many columns left (Engine.sel_shift). */
/* The sprites' pixels in buffer columns cx0..cx1-1 (each column's own: a range gives what the whole line does). */
static void render_objs_cols(const Engine *e, int y, uint32_t dispcnt, ObjLine *ol, int skip_party, int shift, int skip_ui,
                             int cx0, int cx1, int worker) {
    int m = e->margin;
    if (m && e->held_bgs && (y < 0 || y >= SCREEN_H)) return; /* nor sprites (Engine.held_bgs): the character sank on below the cab */
    for (int i = 0; i < 128; i++) {
        uint16_t a0 = oam16(e, i * 8), a1 = oam16(e, i * 8 + 2), a2 = oam16(e, i * 8 + 4);
        int winsp = ((a0 >> 10) & 3) == 2; /* an OBJ window sprite: see below */
        if (skip_party && e->follows[i] && !winsp) continue;
        int affine = a0 & 0x100;
        if (!affine && (a0 & 0x200)) continue;
        int shape = a0 >> 14, size = a1 >> 14;
        if (shape == 3) continue;
        int w = obj_w[shape][size], h = obj_h[shape][size];
        int bw = w, bh = h;
        if (affine && (a0 & 0x200)) { bw *= 2; bh *= 2; }
        int ui = e->rows && !affine && (a1 & WS_OAM_UI) ? (a1 & WS_OAM_PLACED ? 2 : 1) : 0;
        /* A number placed at an actor above the screen (damage on a turret at the room's top: its Y on the DS screen
         * -23 and rising) goes with the world there: the UI layer has the screen's lines alone, and it showed only
         * the number's few rows on them, then nothing. */
        int above = ui == 2 && (a0 & 0xFF) >= SCREEN_H;
        if (above) ui = 0;
        /* An OBJ window sprite draws nothing: it shapes the windows of the world's layers, also when placed in screen
         * coordinates (taken for UI) or moving with the camera (the party layer's, while the camera slides). The snowy
         * cliffs' (location 0x189) mask, where the drifting clouds (BG3) are added over the room, was left out of the
         * world's pass, the clouds never shown, and once that was fixed, still gone while the party walked. */
        if (ui && skip_ui && !winsp) continue;
        int ly = (y - (a0 & 0xFF)) & 0xFF;
        if (above) {
            ly = y - ((a0 & 0xFF) - 256);
            if (ly < 0) continue;
        } else if (e->rows && !ui) { /* Y 8 bits: from the view's top; the rows left over are above it, or tagged so */
            int oy = a0 & 0xFF, limit = e->obj_rows ? SCREEN_H + e->rows + e->obj_rows : ws_world_sprite_limit(e->rows);
            if (!e->obj_rows) { /* the world map: from the view's place, shifted at the map's ends (obj_dy) */
                int lo = limit - e->obj_dy - 256;
                oy = ((oy - lo) & 255) + lo;
            } else if (oy >= limit || (!affine && (a1 & WS_OAM_ABOVE))) oy -= 256;
            ly = y + e->obj_rows - oy - e->obj_dy;
            if (ly < 0) continue;
        }
        if (ly >= bh) continue;
        int ox = a1 & 0x1FF;
        if (ox >= 256) ox -= 512;
        /* Lavos's fall: its stars are 8x8 sprites flying out from the screen's middle, each dropped at the DS screen's
         * edge, so beside the screen there were none. Their places are spread over the widened view, the stars kept
         * at their size. Larger sprites are pieces of one picture (the planet, 16x16 tiles from the screen's
         * bottom-left corner): spread, they came apart in strips; they go whole with their side of the screen. */
        if (e->obj_spread && bw == 8 && bh == 8) ox = (ox + 4 - SCREEN_W / 2) * (SCREEN_W + 2 * m) / SCREEN_W + SCREEN_W / 2 - 4;
        else if (e->obj_spread) ox += ox + bw / 2 < SCREEN_W / 2 ? -m : m;
        ox += m - e->obj_origin;        /* buffer column */
        if (!ui) ox += e->obj_dx;
        if (ox + bw <= 0) ox += 512;   /* X wraps at 512: beyond the left edge is the right one */
        if (shift && ((a0 & 0xFF) < e->sel_rows || (a0 & 0xFF) >= SCREEN_H)) ox -= shift;
        int mode = (a0 >> 10) & 3, prio = (a2 >> 10) & 3;
        int bpp8 = a0 & 0x2000;
        uint32_t tile = a2 & 0x3FF, pal = a2 >> 12;
        int32_t pa = 256, pb = 0, pc = 0, pd = 256;
        if (affine) {
            uint32_t g = ((a1 >> 9) & 0x1F) * 32;
            pa = (int16_t)oam16(e, g + 6); pb = (int16_t)oam16(e, g + 14);
            pc = (int16_t)oam16(e, g + 22); pd = (int16_t)oam16(e, g + 30);
        }
        for (int lx = SDL_max(0, cx0 - ox), lx1 = SDL_min(bw, cx1 - ox); lx < lx1; lx++) {
            int sx = ox + lx;
            int tx, ty;
            if (affine) {
                int dx = lx - bw / 2, dy = ly - bh / 2;
                tx = ((pa * dx + pb * dy) >> 8) + w / 2;
                ty = ((pc * dx + pd * dy) >> 8) + h / 2;
                if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
            } else {
                tx = (a1 & 0x1000) ? w - 1 - lx : lx;
                ty = (a1 & 0x2000) ? h - 1 - ly : ly;
            }
            uint16_t color;
            uint8_t alpha = mode == 1 ? 0xFE : 0xFF;
            uint32_t src = 0;
            uint8_t spal = (uint8_t)(e->id << 4 | 0x20);
            if (mode == 3) { /* bitmap sprite */
                uint32_t addr;
                if (dispcnt & 0x40) addr = tile * (128u << ((dispcnt >> 22) & 1)) + ((uint32_t)ty * w + tx) * 2;
                else if (dispcnt & 0x20) addr = (tile & 0x1F) * 0x10 + (tile & 0x3E0) * 0x80 + ((uint32_t)ty * 256 + tx) * 2;
                else addr = (tile & 0xF) * 0x10 + (tile & 0x3F0) * 0x80 + ((uint32_t)ty * 128 + tx) * 2;
                uint16_t c = vr16(e->obj, e->obj_mask, addr);
                if (!(c & 0x8000) || pal == 0) continue;
                color = c;
                alpha = (uint8_t)(pal + 1);
            } else {
                uint32_t unit = bpp8 ? 64 : 32, idx;
                uint32_t addr;
                if (dispcnt & 0x10) /* 1D mapping */
                    addr = tile * (32u << ((dispcnt >> 20) & 3)) + ((uint32_t)(ty >> 3) * (w >> 3) + (tx >> 3)) * unit;
                else
                    addr = tile * 32 + (uint32_t)(ty >> 3) * 1024 + (uint32_t)(tx >> 3) * unit;
                if (bpp8) {
                    idx = vr8(e->obj, e->obj_mask, addr + (ty & 7) * 8 + (tx & 7));
                } else {
                    uint32_t b = vr8(e->obj, e->obj_mask, addr + (ty & 7) * 4 + (tx & 7) / 2);
                    idx = (tx & 1) ? b >> 4 : b & 0xF;
                }
                if (!idx) continue;
                if (mode == 2) { ol->win[sx] = 1; continue; }
                if (bpp8) color = (dispcnt & (1u << 31)) ? ext16(*e->obj_ext, pal * 256 + idx) : pal16(e->pal + 0x200 + idx * 2);
                else color = pal16(e->pal + 0x200 + pal * 32 + idx * 2);
                if (hd_on && !affine && !(bpp8 && (dispcnt & (1u << 31)))) {
                    src = hd_src(hd_tile(e, 1, addr, bpp8, worker), tx & 7, ty & 7, a1 & 0x1000, a1 & 0x2000);
                    spal |= (uint8_t)(bpp8 ? 0 : pal);
                }
            }
            if (ui == 2 && !(ol->placed[sx] & OPAQUE)) ol->placed[sx] = color | OPAQUE;
            if ((ol->color[sx] & OPAQUE) && prio < ol->prio[sx]) { /* the top one goes under this one */
                ol->under[sx] = ol->color[sx], ol->under_prio[sx] = ol->prio[sx];
            } else if ((ol->color[sx] & OPAQUE) && (!(ol->under[sx] & OPAQUE) || prio < ol->under_prio[sx])) {
                ol->under[sx] = color | OPAQUE, ol->under_prio[sx] = (uint8_t)prio;
            }
            if (!(ol->color[sx] & OPAQUE) || prio < ol->prio[sx]) {
                ol->color[sx] = color | OPAQUE;
                ol->prio[sx] = (uint8_t)prio;
                ol->alpha[sx] = alpha;
                ol->party[sx] = e->follows[i];
                ol->ui[sx] = (uint8_t)ui;
                ol->hd.src[sx] = src;
                ol->hd.pal[sx] = spal;
            }
        }
    }
}

/* The line's sprites, in one go: in chunks, each walking all 128, they cost more than they saved (the J7: 47.6 to
 * 40.8 fps). */
static void render_objs(const Engine *e, int y, uint32_t dispcnt, ObjLine *ol, int skip_party, int shift, int skip_ui) {
    render_objs_cols(e, y, dispcnt, ol, skip_party, shift, skip_ui, 0, SCREEN_W + 2 * e->margin, strips_worker());
}

/* Widescreen in the warp: its star is 16 sprites covering the DS screen exactly, so the screen's sprite columns
 * are stretched across the margins too (nearest column). */
static void stretch_objs(const Engine *e, ObjLine *ol) {
    static ObjLine src;
    int m = e->margin, width = SCREEN_W + 2 * m;
    src = *ol;
    for (int x = 0; x < width; x++) {
        int s = m + x * SCREEN_W / width;
        ol->color[x] = src.color[s];
        ol->prio[x] = src.prio[s];
        ol->alpha[x] = src.alpha[s];
        ol->win[x] = src.win[s];
        ol->party[x] = src.party[s];
        ol->ui[x] = src.ui[s];
        ol->placed[x] = src.placed[s];
        ol->under[x] = src.under[s];
        ol->under_prio[x] = src.under_prio[s];
        ol->hd.src[x] = src.hd.src[s];
        ol->hd.pal[x] = src.hd.pal[s];
    }
}

/* ---- camera smoothing: the party layer ----
 * Between game frames the display slides the field picture with the camera (display.c). Sprites the camera
 * follows (the party) hardly move on screen, so sliding them would shake them: they are drawn on a separate layer
 * that does not slide. A sprite counts as following when, against its match in the previous frame, it moved on
 * screen less than the camera did (a sprite fixed in the world moves by the camera's step, reversed). Matches:
 * the previous frame's sprite with the same tile, palette, shape and size, the nearest; OAM slots follow depth
 * order and change between frames, while a character's parts keep their tiles. */

static int wrap_delta(int p, int c, int bits) {
    int span = 1 << bits, d = (c - p) & (span - 1);
    return d >= span / 2 ? d - span : d;
}

static int sprite_hidden(uint16_t a0) { return !(a0 & 0x100) && (a0 & 0x200); }

/* gliding: the camera did not move into this frame, but the display still glides toward its last step; a sprite
 * then follows if its match followed in the previous frame. */
static void find_party(Engine *e, int dx, int dy, int gliding) {
    static uint8_t prev_follows[128];
    static int prev_ox, prev_oy; /* the previous frame's Engine.obj_dx, obj_dy: part of a sprite's move on screen */
    int ox = e->obj_dx - prev_ox, oy = e->obj_dy - prev_oy;
    prev_ox = e->obj_dx, prev_oy = e->obj_dy;
    const uint8_t *c = &rt_oam[e->oam];
    e->party = 0;
    memset(e->follows, 0, sizeof e->follows);
    for (int i = 0; (dx || dy || gliding) && i < 128; i++) {
        uint16_t c0, c1, c2;
        memcpy(&c0, c + i * 8, 2), memcpy(&c1, c + i * 8 + 2, 2), memcpy(&c2, c + i * 8 + 4, 2);
        if (sprite_hidden(c0)) continue;
        int best = -1, bx = 0, by = 0;
        for (int j = 0; j < 128; j++) {
            uint16_t p0, p1, p2;
            memcpy(&p0, prev_oam + j * 8, 2), memcpy(&p1, prev_oam + j * 8 + 2, 2), memcpy(&p2, prev_oam + j * 8 + 4, 2);
            if (p2 != c2 || (p0 & 0xC300) != (c0 & 0xC300) || (p1 & 0xC000) != (c1 & 0xC000) || sprite_hidden(p0)) continue;
            int mx = wrap_delta(p1 & 0x1FF, c1 & 0x1FF, 9), my = wrap_delta(p0 & 0xFF, c0 & 0xFF, 8);
            if (best < 0 || SDL_abs(mx) + SDL_abs(my) < SDL_abs(bx) + SDL_abs(by)) best = j, bx = mx, by = my;
        }
        if (best < 0) continue;
        bx += ox, by += oy;
        if (dx || dy ? SDL_abs(bx) + SDL_abs(by) < SDL_abs(bx + dx) + SDL_abs(by + dy) : prev_follows[best]) {
            e->follows[i] = 1, e->party = 1;
        }
    }
    memcpy(prev_oam, c, sizeof prev_oam);
    memcpy(prev_follows, e->follows, sizeof prev_follows);
}

void video_set_camera_smoothing(int on) { SDL_SetAtomicInt(&party_wanted, on); }
void video_set_ui_edges(int on) { SDL_SetAtomicInt(&ui_edges, on); }

/* ---- composition ---- */

static inline int in_range(int v, int a, int b) { return a <= b ? (v >= a && v < b) : (v >= a || v < b); }
/* Line y in a window's lines v (Y1 << 8 | Y2). One ending at line 191 goes on to the screen's bottom: on the DS that
 * leaves the screen's last line out, at its edge; zoomed out, the rows below go on with the window (window_beyond),
 * and the line was a gap a line high across it (Lavos's beams rising from below the floating islands, Y2 0xBF). */
static inline int in_win_v(int y, uint16_t v) {
    int a = v >> 8, b = v & 0xFF;
    return in_range(y, a, a < b && b == SCREEN_H - 1 ? SCREEN_H : b);
}

static uint16_t blend(uint16_t a, uint16_t b, int eva, int evb) {
    uint16_t r = 0;
    for (int s = 0; s < 15; s += 5) {
        int c = (((a >> s) & 31) * eva + ((b >> s) & 31) * evb) >> 4;
        r |= (uint16_t)((c > 31 ? 31 : c) << s);
    }
    return r;
}

static uint16_t brighten(uint16_t a, int evy, int up) {
    uint16_t r = 0;
    for (int s = 0; s < 15; s += 5) {
        int c = (a >> s) & 31;
        c = up ? c + (((31 - c) * evy) >> 4) : c - ((c * evy) >> 4);
        r |= (uint16_t)(c << s);
    }
    return r;
}

static inline uint32_t to_rgba(uint16_t c) {
    uint32_t r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
    return 0xFF000000u | b << 16 | g << 8 | r;
}

/* Widescreen: a window that reaches a screen side is cut there (its 8-bit positions stop at 0 and 255). When the
 * game sets the windows line by line from a table (ws_window_lines), the frame's lines are known before it is
 * drawn, so such an edge is carried into the margin along its slope on the lines next to where it left the screen
 * (the rays of Lightning II), also on the lines next to them where the shape is off the screen altogether; the
 * other side's estimate too where the shape comes back, the nearer edge of the two (convex). A cut edge with no
 * line beside it that has that side on screen (a window as wide as the screen) covers the margin; one beside lines
 * that do not lean out (the steps the game leaves under the battle menu) stops at the screen side. */
enum { EDGE_RUN = 8 }; /* lines the slope is measured over */
static uint32_t win_lines[SCREEN_H]; /* WIN0H | WIN1H << 16 by line, as the frame started */
static uint8_t win_under_menu[SCREEN_H]; /* lines the game blanked under the battle menu, set back (ws_window_lines) */
static int lasers_room; /* Lavos's battle is shown (ws_lavos_lasers), found as the frame starts */
static int16_t win_ext[SCREEN_H][2][2]; /* by line, window: first column in it, first after it (screen columns) */
static int win_ext_on;
/* Lines before win_top are left out: in battles the game blanks the table's lines under the menu (2-45) but leaves
 * its first lines with leftovers, which the menu hides on the 4:3 screen. */
enum { WIN_LEFTOVERS_MAX = 4 };
static int win_top;

/* Window w's columns on line y (1), or 0 when it is empty, -1 when it wraps; a cut side as -1 / SCREEN_W. */
static int win_span(int y, int w, int *x1, int *x2) {
    if (y < win_top) return 0;
    uint32_t h = win_lines[y] >> (16 * w);
    *x1 = (h >> 8) & 0xFF, *x2 = h & 0xFF;
    if (*x2 == 0xFF || (*x2 == 0 && *x1 > 0)) *x2 = SCREEN_W;
    if (*x1 > *x2) return -1;
    if (*x1 == *x2) return 0;
    if (*x1 == 0) *x1 = -1;
    return 1;
}

/* Side s of window w at line y, along its slope on up to EDGE_RUN lines from line `from` on in direction dir where
 * the window has that side on screen: 1, or 0 when there are not two or the side does not move toward side
 * `toward` (0 left, 1 right) going to y, -1 when there are none. */
static int edge_at(int y, int from, int w, int s, int dir, int toward, int *at) {
    int x[2], n = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    for (int i = from; i >= 0 && i < SCREEN_H && n < EDGE_RUN && win_span(i, w, &x[0], &x[1]) > 0 && x[s] >= 0 && x[s] < SCREEN_W;
         i += dir, n++) {
        if (!n) x0 = x[s], y0 = i;
        x1 = x[s], y1 = i;
    }
    if (!n) return -1;
    if (n < 2 || (toward ? x0 - x1 : x1 - x0) <= 0) return 0;
    *at = x0 + (x0 - x1) * (y - y0) / (y0 - y1);
    return 1;
}

/* The first line from y on in direction dir where window w is not cut at side s (or SCREEN_H / -1). */
static int past_cut(int y, int w, int s, int dir) {
    int x[2];
    while (y >= 0 && y < SCREEN_H && win_span(y, w, &x[0], &x[1]) > 0 && (x[s] < 0 || x[s] >= SCREEN_W)) y += dir;
    return y;
}

/* Ray shapes: a window drawn from two straight edges A and B (through the rays' centre) shows, on each line, the
 * part between them, or the part left or right of both (the game picks one a line: a DS window has one span).
 * Such a window is drawn in the margins from the edges, each line as its own part, so a ray keeps its form beyond
 * the screen, also on the lines behind the battle menu when it reaches the menu (they take the part of the first
 * line below it, the first line either window is on) and on
 * lines where it is off the screen altogether (the part of the nearest line on the same side of the centre, when
 * it is wholly in the margins).
 * The edges are found among the window's on-screen edge points (RANSAC: the line through two points that most
 * others lie on, then refined by least squares); one edge alone is A = B. A window whose lines mostly fit no part
 * keeps the estimates above. */
enum { FIT_MIN_POINTS = 12, FIT_TOLERANCE = 2 };
typedef struct EdgeLine { float x0, dx; } EdgeLine; /* x = x0 + dx * y */

static int fit_edge(const int *py, const int *px, int n, const uint8_t *taken, EdgeLine *l, uint8_t *mark) {
    int best = 0, step = SDL_max(1, n / 32);
    EdgeLine bl = {0, 0};
    for (int i = 0; i < n; i += step) {
        if (taken[i]) continue;
        for (int j = i + 1; j < n; j += step) {
            if (taken[j] || SDL_abs(py[j] - py[i]) < 8) continue;
            float dx = (float)(px[j] - px[i]) / (float)(py[j] - py[i]), x0 = (float)px[i] - dx * (float)py[i];
            int c = 0;
            for (int k = 0; k < n; k++) c += !taken[k] && SDL_fabsf(x0 + dx * (float)py[k] - (float)px[k]) <= 1.5f;
            if (c > best) best = c, bl = (EdgeLine){x0, dx};
        }
    }
    if (best < FIT_MIN_POINTS) return 0;
    double sy = 0, sx = 0, syy = 0, sxy = 0;
    int c = 0;
    for (int k = 0; k < n; k++) {
        mark[k] = !taken[k] && SDL_fabsf(bl.x0 + bl.dx * (float)py[k] - (float)px[k]) <= 1.5f;
        if (!mark[k]) continue;
        sy += py[k], sx += px[k], syy += (double)py[k] * py[k], sxy += (double)py[k] * px[k], c++;
    }
    double d = c * syy - sy * sy;
    if (d > 0) bl.dx = (float)((c * sxy - sy * sx) / d), bl.x0 = (float)((sx - bl.dx * sy) / c);
    *l = bl;
    return 1;
}

/* Part k of line y (0 between the edges, 1 left of both, 2 right of both), unbounded. */
static void ray_span(const EdgeLine *a, const EdgeLine *b, int k, int y, float *lo, float *hi) {
    float xa = a->x0 + a->dx * (float)y, xb = b->x0 + b->dx * (float)y;
    float mn = SDL_min(xa, xb), mx = SDL_max(xa, xb);
    *lo = k == 1 ? -1e6f : k == 2 ? mx : mn;
    *hi = k == 1 ? mn : k == 2 ? 1e6f : mx;
}

/* Part k of line y as the screen shows it: 0 when that is nothing. */
static int ray_on_screen(const EdgeLine *a, const EdgeLine *b, int k, int y, float *e1, float *e2) {
    float lo, hi;
    ray_span(a, b, k, y, &lo, &hi);
    *e1 = SDL_max(lo, 0.0f), *e2 = SDL_min(hi, (float)SCREEN_W);
    return *e2 - *e1 >= 1.0f;
}

/* By window, this frame: its rays fit (fit_rays), their edges, and the parts of the first and last lines they are on
 * (what the rows beyond those lines take, effect_rows). */
static int ray_fit[2], ray_first_part[2], ray_last_part[2];
enum { RAYS_KEPT = 4 };
static EdgeLine ray_a[2], ray_b[2];

/* Rays kept (effect_rows), a window without rays of its own on the rows beyond its band (where the game blanks it):
 * its sides carried on along their slopes on its last EDGE_RUN lines at that end, until they meet, so a shape that
 * closes there closes and a pillar goes on (Luminaire's orb, cut by the battle menu at the bottom: its line 145 was
 * repeated down to the picture's bottom, a column under it). A side cut by a screen side keeps its margin. */
static int tail_y[2][2];                 /* by window, end (top, bottom): the line it goes on from (-1: none) */
static float tail_x[2][2][2], tail_dx[2][2][2]; /* and by side: the column there (screen), its change per line */
/* An effect whose end is half an upright oval (Luminaire's orb, an egg cut by the battle menu at the top: carried on
 * along its sides, its top came to a point) goes on as that oval instead, its outer sides those of the windows
 * together: the orb opens from the top, Lavos's head showing through, its two horns then WIN0 and WIN1, whose sides
 * at the opening are carried on. By end (top, bottom): the oval's centre column and its half width squared along the
 * lines, a + b y + c y^2 (oval_on: it fits); by window, end and side: that side is on the oval. */
static int oval_on[2], tail_oval[2][2][2];
static double oval_cx[2], oval_q[2][3];

enum { OVAL_LINES = 16 }; /* the fewest lines with both sides on screen an oval is fitted from */

/* The windows' outer columns on line y (the first column in either, the first after both), or 0 if neither is on it. */
static int outer_span(int y, int x[2]) {
    int n = 0, xw[2];
    for (int w = 0; w < 2; w++) {
        if (win_span(y, w, &xw[0], &xw[1]) <= 0) continue;
        if (!n++ || xw[0] < x[0]) x[0] = xw[0];
        if (n == 1 || xw[1] > x[1]) x[1] = xw[1];
    }
    return n;
}

/* The windows' outer spans from the effect's end `end` to its widest line, with both sides on screen, fit half an
 * oval, its axes upright and horizontal: least squares of the half width squared by line, then every line within a
 * pixel and a half of it, and of the centre column. The two halves are fitted apart: the orb is an egg, its top half's
 * oval not its bottom's. A few lines off it (an eighth at most) are left out and the rest fitted again. */
static void fit_oval(int end) {
    int x[2], first = -1, last = -1, widest = -1, most = -1;
    oval_on[end] = 0;
    for (int y = win_top; y < SCREEN_H; y++) {
        if (!outer_span(y, x)) continue;
        if (first < 0) first = y;
        last = y;
        if (x[1] - x[0] > most) most = x[1] - x[0], widest = y;
    }
    if (widest < 0) return;
    int y0 = end ? widest : first, y1 = end ? last : widest;
    uint8_t off[SCREEN_H] = {0}; /* the lines left out */
    for (int pass = 0; pass < 2; pass++) {
        double s[5] = {0}, t[3] = {0}, sc = 0;
        int n = 0;
        for (int y = y0; y <= y1; y++) {
            if (off[y] || !outer_span(y, x) || x[0] < 0 || x[1] >= SCREEN_W) continue;
            double h = (x[1] - x[0]) / 2.0, h2 = h * h, p = 1;
            for (int k = 0; k < 5; k++) s[k] += p, p *= y;
            t[0] += h2, t[1] += h2 * y, t[2] += h2 * y * y;
            sc += (x[0] + x[1]) / 2.0, n++;
        }
        if (n < OVAL_LINES) return;
        /* The normal equations of h^2 = a + b y + c y^2, solved by Cramer's rule. */
        double m[3][3] = {{s[0], s[1], s[2]}, {s[1], s[2], s[3]}, {s[2], s[3], s[4]}}, q[3];
#define DET3(a) ((a)[0][0] * ((a)[1][1] * (a)[2][2] - (a)[1][2] * (a)[2][1]) - (a)[0][1] * ((a)[1][0] * (a)[2][2] - (a)[1][2] * (a)[2][0]) + (a)[0][2] * ((a)[1][0] * (a)[2][1] - (a)[1][1] * (a)[2][0]))
        double d = DET3(m);
        if (SDL_fabs(d) < 1e-9) return;
        for (int k = 0; k < 3; k++) {
            double mk[3][3];
            SDL_memcpy(mk, m, sizeof mk);
            for (int r = 0; r < 3; r++) mk[r][k] = t[r];
            q[k] = DET3(mk) / d;
        }
#undef DET3
        if (q[2] >= 0) return; /* not closing: no oval */
        double cx = sc / n;
        int bad = 0;
        for (int y = y0; y <= y1; y++) {
            if (off[y] || !outer_span(y, x) || x[0] < 0 || x[1] >= SCREEN_W) continue;
            double h2 = q[0] + q[1] * y + q[2] * y * y, h = h2 > 0 ? SDL_sqrt(h2) : 0;
            if (SDL_fabs((x[1] - x[0]) / 2.0 - h) > 1.5 || SDL_fabs((x[0] + x[1]) / 2.0 - cx) > 1.5) off[y] = 1, bad++;
        }
        if (!bad) {
            oval_on[end] = 1, oval_cx[end] = cx;
            for (int k = 0; k < 3; k++) oval_q[end][k] = q[k];
            return;
        }
        if (pass || bad * 8 > n) return;
    }
}

static void window_tail(int w, int end, int from, int dir) {
    int x[2], y = from, k = 0, xo[2];
    tail_y[w][end] = -1;
    while (y >= win_top && y < SCREEN_H && win_span(y, w, &x[0], &x[1]) <= 0 && k++ < EDGE_RUN) y += dir;
    if (y < win_top || y >= SCREEN_H || win_span(y, w, &x[0], &x[1]) <= 0) return;
    tail_y[w][end] = y;
    outer_span(y, xo);
    for (int s = 0; s < 2; s++) {
        tail_x[w][end][s] = win_ext[y][w][s], tail_dx[w][end][s] = 0;
        tail_oval[w][end][s] = oval_on[end] && SDL_abs(x[s] - xo[s]) <= 1;
        if (x[s] < 0 || x[s] >= SCREEN_W) continue;
        tail_x[w][end][s] = (float)x[s];
        int far = y, xf[2];
        for (int i = y + dir, n = 1; n < EDGE_RUN && i >= win_top && i < SCREEN_H && win_span(i, w, &xf[0], &xf[1]) > 0 &&
                                    xf[s] >= 0 && xf[s] < SCREEN_W; i += dir, n++)
            far = i;
        if (far != y) win_span(far, w, &xf[0], &xf[1]), tail_dx[w][end][s] = (float)(x[s] - xf[s]) / (float)(y - far);
    }
    /* Found inward of the end line (the band has the frame before's lines too): a shape whose sides meet before that
     * line ends on its own lines. Carried on from its tip, a triple tech's pyramid, a face narrowing to a point above
     * line 145, showed a strip of it under the line, apart from it. */
    float d = (float)(from - y);
    if (y != from && !tail_oval[w][end][0] && !tail_oval[w][end][1] &&
        tail_x[w][end][0] + tail_dx[w][end][0] * d >= tail_x[w][end][1] + tail_dx[w][end][1] * d)
        tail_y[w][end] = -1;
}

/* Column x of row y (beyond the band's end `end`) in window w's carried sides, or its oval. */
static int in_tail(int w, int end, int y, int x) {
    if (tail_y[w][end] < 0) return 0;
    float d = (float)(y - tail_y[w][end]), lo = tail_x[w][end][0] + tail_dx[w][end][0] * d,
          hi = tail_x[w][end][1] + tail_dx[w][end][1] * d;
    if (tail_oval[w][end][0] || tail_oval[w][end][1]) {
        const double *q = oval_q[end];
        double h2 = q[0] + q[1] * y + q[2] * (double)y * y;
        if (h2 <= 0) return 0;
        double h = SDL_sqrt(h2);
        if (tail_oval[w][end][0]) lo = (float)(oval_cx[end] - h);
        if (tail_oval[w][end][1]) hi = (float)(oval_cx[end] + h);
    }
    return x >= lo && x < hi;
}

static int fit_rays(int w, int below_menu) {
    int py[2 * SCREEN_H], px[2 * SCREEN_H], n = 0, x[2], first = -1;
    ray_fit[w] = 0;
    uint8_t taken[2 * SCREEN_H] = {0}, mark[2 * SCREEN_H];
    for (int y = win_top; y < SCREEN_H; y++) {
        if (win_span(y, w, &x[0], &x[1]) <= 0) continue;
        if (first < 0) first = y;
        if (x[0] >= 0) py[n] = y, px[n++] = x[0];
        if (x[1] < SCREEN_W) py[n] = y, px[n++] = x[1];
    }
    EdgeLine a, b;
    if (n < FIT_MIN_POINTS || !fit_edge(py, px, n, taken, &a, mark)) return 0;
    for (int k = 0; k < n; k++) taken[k] = mark[k];
    if (!fit_edge(py, px, n, taken, &b, mark)) b = a;
    /* Two parallel sides are a column, no rays from a centre: the Skyway's pillar of light (the world map, WIN0 from
     * line 0 down on every other frame, WIN1 on the others) fitted on WIN0's frames alone, and its rows above the
     * screen, carried from the fitted edges, were a pixel wider than WIN1's frames had them: a step at the screen's
     * top that jittered. */
    else if (SDL_fabsf(a.dx - b.dx) < 1e-3f) return 0;
    /* The part of each line with the window on it (-1: none fits, -2: empty). */
    int8_t part[SCREEN_H];
    int lines = 0, fitted = 0;
    for (int y = 0; y < SCREEN_H; y++) {
        int span = y < win_top ? 0 : win_span(y, w, &x[0], &x[1]);
        part[y] = span ? -1 : -2;
        if (span <= 0) continue;
        lines++;
        for (int k = 0; k < 3 && part[y] == -1; k++) {
            float e1, e2;
            if (ray_on_screen(&a, &b, k, y, &e1, &e2) && SDL_fabsf((float)SDL_max(x[0], 0) - e1) <= FIT_TOLERANCE &&
                SDL_fabsf((float)x[1] - e2) <= FIT_TOLERANCE)
                part[y] = (int8_t)k;
        }
        fitted += part[y] >= 0;
    }
    if (!lines || fitted * 10 < lines * 9) return 0;
    ray_fit[w] = 1, ray_a[w] = a, ray_b[w] = b, ray_first_part[w] = ray_last_part[w] = -1;
    for (int y = 0; y < SCREEN_H; y++) {
        if (part[y] < 0) continue;
        if (ray_first_part[w] < 0) ray_first_part[w] = part[y];
        ray_last_part[w] = part[y];
    }
    float cross = a.dx != b.dx ? (b.x0 - a.x0) / (a.dx - b.dx) : 1e6f; /* where the edges meet: the rays' centre */
    for (int y = 0; y < SCREEN_H; y++) {
        int k = part[y];
        if (k == -1) continue; /* keeps its estimate */
        if (k == -2) {
            win_ext[y][w][0] = win_ext[y][w][1] = 0;
            int near = -1;
            for (int d = 1; d < SCREEN_H && near < 0; d++) {
                if (y + d < SCREEN_H && part[y + d] >= 0) near = y + d;
                else if (y - d >= 0 && part[y - d] >= 0) near = y - d;
            }
            if (near < 0 || ((float)y < cross) != ((float)near < cross)) continue; /* another ray */
            float e1, e2;
            int behind_menu = y < first && near == first && first == below_menu;
            if (!behind_menu && ray_on_screen(&a, &b, part[near], y, &e1, &e2)) continue; /* it would show here */
            k = part[near];
        }
        float lo, hi;
        ray_span(&a, &b, k, y, &lo, &hi);
        win_ext[y][w][0] = (int16_t)SDL_clamp(SDL_lroundf(lo), -0x7FFF, 0x7FFF);
        win_ext[y][w][1] = (int16_t)SDL_clamp(SDL_lroundf(hi), -0x7FFF, 0x7FFF);
    }
    return 1;
}

static void window_margins(void) {
    int x[2];
    win_top = 0;
    for (int y = 0; y < WIN_LEFTOVERS_MAX; y++) {
        if (!win_span(y, 0, &x[0], &x[1]) && !win_span(y, 1, &x[0], &x[1])) {
            win_top = y;
            break;
        }
    }
    for (int y = 0; y < SCREEN_H; y++) {
        for (int w = 0; w < 2; w++) {
            int16_t *ext = win_ext[y][w];
            if (y < win_top) { /* as the registers have it on the screen, nothing in the margins */
                uint32_t h = win_lines[y] >> (16 * w);
                int x1 = (h >> 8) & 0xFF, x2 = h & 0xFF;
                if (x2 == 0 && x1 > 0) x2 = SCREEN_W;
                ext[0] = (int16_t)x1, ext[1] = (int16_t)SDL_max(x1, x2);
                continue;
            }
            int span = win_span(y, w, &x[0], &x[1]);
            ext[0] = ext[1] = 0;
            if (span < 0) {
                ext[0] = 1; /* wraps: as the registers have it */
                continue;
            }
            if (span) {
                for (int s = 0; s < 2; s++) {
                    int out = x[s], a, b, ha, hb;
                    if (x[s] < 0 || x[s] >= SCREEN_W) {
                        ha = edge_at(y, past_cut(y, w, s, -1), w, s, -1, s, &a);
                        hb = edge_at(y, past_cut(y, w, s, 1), w, s, 1, s, &b);
                        out = ha < 0 && hb < 0 ? (s ? 0x7FFF : -0x7FFF) : s ? SCREEN_W : 0;
                        if (ha > 0 && hb > 0) out = s ? SDL_min(a, b) : SDL_max(a, b);
                        else if (ha > 0 || hb > 0) out = ha > 0 ? a : b;
                        out = s ? SDL_max(out, SCREEN_W) : SDL_min(out, 0);
                    }
                    ext[s] = (int16_t)out;
                }
                continue;
            }
            /* Empty on screen: the part of a shape that left the screen past a side on a nearby line (the far edge
             * of a ray), the other side carried on along its slope while it is still within the margins. */
            for (int dir = -1; dir <= 1; dir += 2) {
                int b = y + dir;
                while (b >= 0 && b < SCREEN_H && !win_span(b, w, &x[0], &x[1])) b += dir;
                if (b < 0 || b >= SCREEN_H || win_span(b, w, &x[0], &x[1]) < 0) continue;
                for (int s = 0; s < 2; s++) {
                    int o = !s, at;
                    if ((x[s] >= 0 && x[s] < SCREEN_W) || x[o] < 0 || x[o] >= SCREEN_W) continue;
                    if (edge_at(y, b, w, o, dir, s, &at) <= 0) continue;
                    if (s ? at >= SCREEN_W + VIDEO_MARGIN_MAX : at < -VIDEO_MARGIN_MAX) continue;
                    ext[o] = (int16_t)(s ? SDL_max(at, SCREEN_W) : SDL_min(at, 0));
                    ext[s] = (int16_t)(s ? 0x7FFF : -0x7FFF);
                }
            }
        }
    }
    int below_menu = win_top;
    while (below_menu < SCREEN_H && !win_span(below_menu, 0, &x[0], &x[1]) && !win_span(below_menu, 1, &x[0], &x[1])) below_menu++;
    ray_fit[0] = ray_fit[1] = 0;
    fit_rays(0, below_menu);
    fit_rays(1, below_menu);
}

/* Zoom out while a battle effect sets the windows line by line: the game blanks the effect on the lines under the
 * menu at the top and the text box at the bottom (its table empty there, but for a few leftover lines at the
 * screen's edges), and the rows above and below the screen, drawn as lines 0 and 191, showed none of it (an enemy's
 * Rainbow Storm: the starry BG3 coloured line by line through palette entries, under BG0's black bubbles, scrolled
 * line by line, stopped at the 4:3 picture's top and bottom). The effect is made for its lines alone (its tables,
 * its map's rows), and repeated beyond them it looked wrong, so the band is stretched over all the picture's rows,
 * the screen's included: each row is drawn as the band's line at the same height (its windows, the rows of the BGs
 * not the room's, render_engine_line) with what the game's software HDMA writes for that line (ws_hdma_line,
 * video_render_line); sprites and the room's BGs (the stars too, coloured by the line's palette) keep their rows. */
/* Fire 2's ring is an ellipse twice as wide as tall (a = 3.9); Rainbow Beam's a circle. */
#define RING_SHAPE_MIN 0.2
#define RING_SHAPE_MAX 8.0
/* An upright ellipse through points, (x - cx)^2 + a (y - cy)^2 = r^2 (least squares on x^2 + A y^2 + Dx + Ey + F = 0):
 * 1 with its centre, shape a and radius (its half width), else 0. A circle has a = 1. With rings 2, two concentric
 * ellipses of one shape, through the points use marks 1 and 2 (an F each), their radii in r[0] and r[1]. */
static int fit_conics(const float *px, const float *py, const uint8_t *use, int n, int rings, float *cx, float *cy, float *a, float *r) {
    enum { N = 5 };
    int u = 3 + rings;
    double m[N][N + 1] = {{0}};
    for (int i = 0; i < n; i++) {
        int k = use ? use[i] : 1;
        if (k < 1 || k > rings) continue;
        double x = px[i], y = py[i], v[N] = {y * y, x, y, 0, 0}, b = -x * x;
        v[2 + k] = 1;
        for (int j = 0; j < u; j++) {
            for (int l = 0; l < u; l++) m[j][l] += v[j] * v[l];
            m[j][N] += v[j] * b;
        }
    }
    for (int c = 0; c < u; c++) { /* Gauss-Jordan */
        int piv = c;
        for (int r2 = c + 1; r2 < u; r2++) if (SDL_fabs(m[r2][c]) > SDL_fabs(m[piv][c])) piv = r2;
        if (SDL_fabs(m[piv][c]) < 1e-9) return 0;
        for (int j = 0; j <= N; j++) { double t = m[c][j]; m[c][j] = m[piv][j], m[piv][j] = t; }
        for (int r2 = 0; r2 < u; r2++) {
            if (r2 == c) continue;
            double f = m[r2][c] / m[c][c];
            for (int j = c; j <= N; j++) m[r2][j] -= f * m[c][j];
        }
    }
    double A = m[0][N] / m[0][0], D = m[1][N] / m[1][1], E = m[2][N] / m[2][2];
    if (A < RING_SHAPE_MIN || A > RING_SHAPE_MAX) return 0;
    double x0 = -D / 2, y0 = -E / (2 * A);
    for (int k = 0; k < rings; k++) {
        double r2 = x0 * x0 + A * y0 * y0 - m[3 + k][N] / m[3 + k][3 + k];
        if (r2 <= 0) return 0;
        r[k] = (float)SDL_sqrt(r2);
    }
    *cx = (float)x0, *cy = (float)y0, *a = (float)A;
    return 1;
}
static int fit_conic(const float *px, const float *py, const uint8_t *use, int n, float *cx, float *cy, float *a, float *r) {
    return fit_conics(px, py, use, n, 1, cx, cy, a, r);
}

/* The circle most of the points not yet taken lie on (RANSAC over triples, then refined): their count, marking
 * them in mark. */
enum { RING_POINTS_MAX = 4 * SCREEN_H, RING_MIN = 12, RING_RADIUS_MAX = 320 };
#define RING_TOLERANCE 1.5f /* pixels off the ring a window's edge may lie */
static float ring_dist(float x, float y, float cx, float cy, float a) { return SDL_sqrtf((x - cx) * (x - cx) + a * (y - cy) * (y - cy)); }
static int on_circle(float x, float y, float cx, float cy, float a, float r) {
    return SDL_fabsf(ring_dist(x, y, cx, cy, a) - r) <= RING_TOLERANCE;
}
static int ring_circle(const float *px, const float *py, const uint8_t *taken, int n, uint8_t *mark, float *cx, float *cy, float *a, float *r) {
    uint32_t seed = 0x2545F491u;
    int best = 0;
    float bx = 0, by = 0, ba = 1, br = 0;
    for (int it = 0; it < 400; it++) {
        int t[4];
        for (int k = 0; k < 4; k++) {
            seed = seed * 1664525u + 1013904223u;
            t[k] = (int)((seed >> 8) % (uint32_t)n);
        }
        int bad = 0;
        for (int k = 0; k < 4; k++) {
            bad |= taken[t[k]];
            for (int j = 0; j < k; j++) bad |= t[j] == t[k];
        }
        if (bad) continue;
        float qx[4] = {px[t[0]], px[t[1]], px[t[2]], px[t[3]]}, qy[4] = {py[t[0]], py[t[1]], py[t[2]], py[t[3]]}, x0, y0, a0, r0;
        if (!fit_conic(qx, qy, NULL, 4, &x0, &y0, &a0, &r0) || r0 > RING_RADIUS_MAX) continue;
        int c = 0;
        for (int i = 0; i < n; i++) c += !taken[i] && on_circle(px[i], py[i], x0, y0, a0, r0);
        if (c > best) best = c, bx = x0, by = y0, ba = a0, br = r0;
    }
    if (best < RING_MIN) return 0;
    for (int i = 0; i < n; i++) mark[i] = !taken[i] && on_circle(px[i], py[i], bx, by, ba, br);
    if (!fit_conic(px, py, mark, n, cx, cy, a, r) || *r > RING_RADIUS_MAX) return 0;
    return best;
}

/* The ring's spans on row y (effect_rows), in screen columns from x0 to before x1: their count, 0-2. */
static int ring_spans(const Engine *e, int y, int sp[2][2]) {
    float dy = ((float)y - e->ring_cy) * SDL_sqrtf(e->ring_a), ro = e->ring_outer, ri = e->ring_inner;
    float h = SDL_fabsf(dy) < ro ? SDL_sqrtf(ro * ro - dy * dy) : -1;
    if (e->ring_union) { /* two discs: the wider */
        h = -1, ri = 0;
        for (int k = 0; k < 2; k++) {
            float d = ((float)y - e->ring_cy) * SDL_sqrtf(e->union_a[k]);
            if (SDL_fabsf(d) < e->union_r[k]) h = SDL_max(h, SDL_sqrtf(e->union_r[k] * e->union_r[k] - d * d));
        }
    }
    if (h < 0) return 0;
    int a = (int)SDL_lroundf(e->ring_cx - h), b = (int)SDL_lroundf(e->ring_cx + h);
    if (SDL_fabsf(dy) >= ri) {
        sp[0][0] = a, sp[0][1] = b;
        return 1;
    }
    float hi = SDL_sqrtf(ri * ri - dy * dy);
    sp[0][0] = a, sp[0][1] = (int)SDL_lroundf(e->ring_cx - hi);
    sp[1][0] = (int)SDL_lroundf(e->ring_cx + hi), sp[1][1] = b;
    return 2;
}

/* The battle menu at the bottom covers the screen's last MENU_LINES lines, where the game blanks the windows: an
 * effect's shape goes on from line 145 instead, down the rows the zoom out shows there (Luminaire's orb, a dome cut
 * flat at line 145, above the menu drawn lower in the picture; with the menu at the top it showed whole). */
enum { MENU_LINES = 46 };
/* The ring's windows as the game draws them on the band's lines: 1 if they are the circles' on nearly all of them,
 * but for pixels at an edge (not a shape that only has some of its edges on them). A pixel counts off only if it is
 * further than a pixel or two from both circles: near an ellipse's top a line's span changes by tens of pixels
 * with its radius (Fire 2's, past the screen's sides, its top arcs alone left on it). The menu's lines the game
 * left blank are not the ring's: its bottom tip showing on the screen's last lines, below them, took them in, the
 * ring fitted no more and was stretched with the band, a tall oval for a few frames. */
enum { RING_MISS = 8 };
static int ring_matches(const Engine *e, int top, int bottom) {
    int bad = 0, x[2], sp[2][2];
    for (int y = top; y <= bottom; y++) {
        uint8_t row[SCREEN_W] = {0};
        int shown = 0;
        for (int w = 0; w < 2; w++) {
            if (!(e->ring_wins >> w & 1)) continue;
            int k = win_span(y, w, &x[0], &x[1]);
            if (k < 0) return 0;
            shown |= k;
            for (int c = SDL_max(x[0], 0); k && c < x[1]; c++) row[c] |= 1;
        }
        if (!shown && y >= SCREEN_H - MENU_LINES) continue;
        int n = ring_spans(e, y, sp);
        for (int k = 0; k < n; k++) for (int c = SDL_max(sp[k][0], 0); c < SDL_min(sp[k][1], SCREEN_W); c++) row[c] |= 2;
        int miss = 0;
        for (int c = 0; c < SCREEN_W; c++) {
            if (row[c] != 1 && row[c] != 2) continue;
            float d = ring_dist((float)c + 0.5f, (float)y, e->ring_cx, e->ring_cy, e->ring_a);
            miss += SDL_fabsf(d - e->ring_outer) > RING_TOLERANCE + 1 && SDL_fabsf(d - e->ring_inner) > RING_TOLERANCE + 1;
        }
        bad += miss > RING_MISS;
    }
    /* A ring has its hole: the game's window leaves its centre out on the line through it. A capsule fitted as one
     * (the rounded head of Lavos's beam rising from below the floating islands, 8 columns wide, a ring 8.5 and 6.3 about
     * a centre it covers) went on below the screen as the ring's lower arc, a chevron under the head. */
    int cl = (int)SDL_lroundf(e->ring_cy), cc = (int)SDL_lroundf(e->ring_cx);
    if (e->ring_inner > 0 && cl >= top && cl <= bottom && cc >= 0 && cc < SCREEN_W)
        for (int w = 0; w < 2; w++)
            if ((e->ring_wins >> w & 1) && win_span(cl, w, &x[0], &x[1]) > 0 && cc >= x[0] && cc < x[1]) return 0;
    /* Nor past the shape's ends where the game leaves the screen's lines empty: there is no more of it. Lavos's beam
     * over the floating islands comes down with a rounded head, a capsule 25 lines tall, fitted as an ellipse taller
     * than it: its arc went on below the head on the empty lines, a chevron under a gap a line high. */
    for (int k = 1; k <= 3; k++) {
        for (int end = 0; end < 2; end++) {
            int y = end ? bottom + k : top - k;
            if (y < win_top || y >= SCREEN_H - MENU_LINES || win_span(y, 0, &x[0], &x[1]) || win_span(y, 1, &x[0], &x[1])) continue;
            int n = ring_spans(e, y, sp);
            for (int i = 0; i < n; i++) if (SDL_min(sp[i][1], SCREEN_W) - SDL_max(sp[i][0], 0) > 2) return 0;
        }
    }
    return bad * 20 <= bottom - top + 1;
}

/* The radius most of the points not yet marked lie at from (cx, cy): their count (at least 2), marking them k. */
enum { RING_KEEP = 4 };
static int ring_radius(const float *px, const float *py, int n, float cx, float cy, float ra, uint8_t k, uint8_t *mark, float *r) {
    static float d[RING_POINTS_MAX];
    if (k == 1) memset(mark, 0, (size_t)n);
    for (int i = 0; i < n; i++) d[i] = ring_dist(px[i], py[i], cx, cy, ra);
    int best = 0;
    float at = 0;
    for (int i = 0; i < n; i++) {
        if (mark[i]) continue;
        int c = 0;
        for (int j = 0; j < n; j++) c += !mark[j] && SDL_fabsf(d[j] - d[i]) <= RING_TOLERANCE;
        if (c > best) best = c, at = d[i];
    }
    if (best < 2) return 0;
    double sum = 0;
    int c = 0;
    for (int i = 0; i < n; i++) if (!mark[i] && SDL_fabsf(d[i] - at) <= RING_TOLERANCE) sum += d[i], c++;
    *r = (float)(sum / c);
    best = 0;
    for (int i = 0; i < n; i++) if (!mark[i] && SDL_fabsf(d[i] - *r) <= RING_TOLERANCE) mark[i] = k, best++;
    return best;
}

/* A ring (the Rainbow Beam of an enemy: an expanding circle, its arcs left and right of the hole in WIN0 and WIN1)
 * or a disc: the window edges on the band's lines that do not stop at a screen side lie on one circle or two
 * concentric ones. Its spans beyond the screen's columns and on the lines the game blanks are then drawn from the
 * circles, as a wider and taller screen would show it, instead of carrying its edges on (straight up and down). */
/* The columns both windows span on line y, from the first in either to the last (a shape split between them: the
 * orb's halves either side of its hole), or -1 with neither. */
static int shape_width(int y) {
    int x[2], lo = SCREEN_W, hi = -1;
    for (int w = 0; w < 2; w++) if (win_span(y, w, &x[0], &x[1]) > 0) lo = SDL_min(lo, x[0]), hi = SDL_max(hi, x[1]);
    return hi < 0 ? -1 : hi - lo;
}

/* The lines from the top a box covered on the frame before (BG0/BG1 on a box's map, box_bg; 0: none), and on this
 * one so far. */
static int top_box_rows, top_box_now;
enum { EDGE_TOP = 8, EDGE_WIDE = 16 }; /* a cut top: at least EDGE_WIDE columns, over half as wide as EDGE_TOP lines down */
/* A box at the top (a tech's name, the menu there) has the game blank the windows on its lines: a shape that
 * starts below them more than half as wide as EDGE_TOP lines down (both windows together) was cut there. A rounded
 * top's first line is narrower: its width squared grows with the lines below it, by a ninth of the 9 lines' or less
 * on the first. */
static int top_cut(int y) {
    int wy = shape_width(y);
    /* Only under a box there: in Lucca's house a pink cone, wide at its top and closing down on the machine, grows
     * from the bottom; taken as cut, it went on above its first line as wide as the picture. */
    return top_box_rows && y >= top_box_rows - 1 && y > win_top && y < MENU_LINES && wy >= EDGE_WIDE && wy * 2 > shape_width(y + EDGE_TOP);
}

/* The upright ellipse about (cx, cy) the points lie on, nearly all of them: its shape (a) and radius r. Least
 * squares of dx^2 = r^2 - a dy^2, a line in dy^2. */
static int ring_reshape(const float *px, const float *py, int n, float cx, float cy, float *a, float *r, int least) {
    if (n < least) return 0;
    double mg = 0, mf = 0, sgg = 0, sgf = 0;
    for (int i = 0; i < n; i++) mg += (py[i] - cy) * (py[i] - cy), mf += (px[i] - cx) * (px[i] - cx);
    mg /= n, mf /= n;
    for (int i = 0; i < n; i++) {
        double g = (py[i] - cy) * (py[i] - cy) - mg, f = (px[i] - cx) * (px[i] - cx) - mf;
        sgg += g * g, sgf += g * f;
    }
    if (sgg <= 0) return 0;
    double na = -sgf / sgg, rr = mf + na * mg;
    if (na < 0.1 || na > 10 || rr <= 0) return 0;
    float nr = (float)SDL_sqrt(rr);
    int on = 0;
    for (int i = 0; i < n; i++) on += on_circle(px[i], py[i], cx, cy, (float)na, nr);
    if (on * 100 < n * 90) return 0;
    *a = (float)na, *r = nr;
    return 1;
}

/* The ring's windows' edges on lines top to bottom that the screen's sides do not cut: their count (right: a span's
 * left edge, going away from the centre on the right). */
static int ring_points(const Engine *e, int top, int bottom, float *px, float *py, uint8_t *right) {
    int n = 0, x[2];
    for (int y = top; y <= bottom; y++) {
        for (int w = 0; w < 2; w++) {
            if (!(e->ring_wins >> w & 1) || win_span(y, w, &x[0], &x[1]) <= 0) continue;
            for (int s = 0; s < 2; s++) if (x[s] > 0 && x[s] < SCREEN_W) px[n] = (float)x[s], py[n] = (float)y, right[n] = !s, n++;
        }
    }
    return n;
}

static int fit_ring_one(Engine *e, int top, int bottom, int keep_only) {
    static float px[RING_POINTS_MAX], py[RING_POINTS_MAX];
    static uint8_t taken[RING_POINTS_MAX], mark[RING_POINTS_MAX], right[RING_POINTS_MAX];
    int n = ring_points(e, top, bottom, px, py, right);
    float cx = e->ring_cx, cy = e->ring_cy, ra = e->ring_a, r = 0, r2 = 0;
    int a = 0, b = 0, fresh = 0;
    if (e->ring_keep) {
        /* A ring just shown keeps its centre as it grows: only its radii from its edges, however few show (as it
         * leaves the screen, a few lines in a corner), or none (its arcs past both sides): it stays as it was. */
        if (!n) {
            e->ring = 1, e->ring_keep = RING_KEEP;
            return 1;
        }
        a = ring_radius(px, py, n, cx, cy, ra, 1, mark, &r);
        if (a) b = ring_radius(px, py, n, cx, cy, ra, 2, mark, &r2);
        if (b < 3) b = 0;
        /* Its shape may be off where the frames before showed little of it: Explosion's wide oval, fitted from its top
         * arcs as a circle, showed last as its bottom tips alone, which lay on no circle about its centre; dropped,
         * they went on below the screen along their slopes, a wedge out to the picture's corner. Its edges, all on one
         * ellipse about the centre kept, are that shape. */
        if ((a + b) * 100 < n * 90 && ring_reshape(px, py, n, cx, cy, &ra, &r, RING_MIN)) {
            memset(mark, 1, (size_t)n);
            a = n, b = 0;
        }
        if ((a + b) * 100 < n * 90) a = b = 0;
    }
    if (!a) {
        if (keep_only) return 0;
        fresh = 1;
        if (n < RING_MIN) return 0;
        float cx2, cy2, ra2;
        memset(taken, 0, (size_t)n);
        a = ring_circle(px, py, taken, n, mark, &cx, &cy, &ra, &r);
        if (!a) return 0;
        for (int i = 0; i < n; i++) taken[i] |= mark[i];
        b = ring_circle(px, py, taken, n, taken, &cx2, &cy2, &ra2, &r2); /* taken: marks circle 1's as 1 too */
        if (b && (SDL_fabsf(cx2 - cx) + SDL_fabsf(cy2 - cy) > 4 || SDL_fabsf(ra2 - ra) > 0.25f * ra)) b = 0; /* not concentric: no ring */
        if ((a + b) * 100 < n * 90) return 0; /* the edges are not all on them */
        /* Centred off the screen: a shape's flat edge (Rainbow Storm's clouds' oval past the screen's sides). */
        if (cx < 0 || cx >= SCREEN_W || cy < 0 || cy >= SCREEN_H) return 0;
    }
    {
        /* The circles' shape and centre from all their edges, while they show above and below the centre (their
         * top arcs alone fit many: the ring then keeps the shape it had). A disc too: a ring's first frames, a small
         * blocky disc (a rainbow ring's start, 12 columns by 16 lines, taken for an ellipse half as tall again), kept that
         * shape as it grew round, fitted no more, and was stretched with the band between the menu and the text box,
         * a tall oval. */
        float ymin = 1e9f, ymax = -1e9f, h = SDL_max(r, r2) / SDL_sqrtf(ra), cx2, cy2, ra2, rr[2];
        for (int i = 0; i < n; i++) {
            if (fresh) mark[i] = mark[i] == 1 ? 1 : b && taken[i] ? 2 : 0; /* a fresh fit: circle 2's taken */
            if (mark[i]) ymin = SDL_min(ymin, py[i]), ymax = SDL_max(ymax, py[i]);
        }
        if (ymin < cy - h / 4 && ymax > cy + h / 4 && fit_conics(px, py, mark, n, b ? 2 : 1, &cx2, &cy2, &ra2, rr)
            && SDL_fabsf(cx2 - cx) + SDL_fabsf(cy2 - cy) <= 4)
            cx = cx2, cy = cy2, ra = fresh ? ra2 : (ra + ra2) / 2, r = rr[0], r2 = b ? rr[1] : r2; /* its shape steadied */
    }
    Engine ring = *e; /* the fit, checked before it is taken */
    ring.ring_cx = cx, ring.ring_cy = cy, ring.ring_a = ra;
    if (b) {
        ring.ring_outer = SDL_max(r, r2), ring.ring_inner = SDL_min(r, r2);
        if (!ring_matches(&ring, top, bottom)) {
            /* A few edges at a second radius: a disc's steps, no ring, if its circle has nearly all of them. */
            if (a * 100 < n * 90) return 0;
            b = 0;
        }
    }
    if (b) {
        e->ring = 1, e->ring_keep = RING_KEEP, e->ring_cx = cx, e->ring_cy = cy, e->ring_a = ra;
        e->ring_outer = ring.ring_outer, e->ring_inner = ring.ring_inner;
        e->ring_width = e->ring_outer - e->ring_inner;
        return 1;
    }
    /* One circle: a disc's edge, its window inside it, or a ring's hole's (as the ring grows past the screen's
     * sides), its window outside it: the ring then as wide as it last showed. */
    int out = 0;
    for (int i = 0; i < n; i++) if (mark[i] == 1) out += right[i] == (px[i] > cx) ? 1 : -1; /* a span going away from the centre */
    if (out <= 0) ring.ring_outer = r, ring.ring_inner = 0;
    else ring.ring_inner = r, ring.ring_outer = e->ring_width ? r + e->ring_width : 4 * RING_RADIUS_MAX;
    if (!ring_matches(&ring, top, bottom)) return 0;
    e->ring = 1, e->ring_keep = RING_KEEP, e->ring_cx = cx, e->ring_cy = cy, e->ring_a = ra;
    e->ring_outer = ring.ring_outer, e->ring_inner = ring.ring_inner;
    return 1;
}

/* Some effects show two rings in turn, a frame each (Flare: its growing disc and an oval): each keeps its centre and
 * shape as it grows, the other's kept beside it (ring_alt), and a frame's windows are fitted with either before
 * they are fitted anew, while the effect lasts (Flare's oval shows again after dozens of frames). Fitted anew each
 * frame, Flare's oval, cut by the tech's name box and the menu, took another centre each time. */
static RingShape ring_shape(const Engine *e) { return (RingShape){e->ring_cx, e->ring_cy, e->ring_a, e->ring_width, e->ring_keep}; }
static void set_ring_shape(Engine *e, RingShape r) { e->ring_cx = r.cx, e->ring_cy = r.cy, e->ring_a = r.a, e->ring_width = r.width, e->ring_keep = r.keep; }
/* Two discs about the ring's centre shown at once, each line the wider of their spans: Explosion shows a circle, an
 * upright oval and a wide one in turn, and on some frames the two ovals together, a cross. Fitting no one ring, the
 * cross went on beyond the screen along the slopes of its last lines, its ends pointed. The lines nearer the centre
 * than some distance are then the wide disc's, the rest the tall one's, each group's edges on one ellipse. */
enum { UNION_MIN = 6 }; /* edges for each disc */
static int fit_ring_union(Engine *e, int top, int bottom) {
    static float px[RING_POINTS_MAX], py[RING_POINTS_MAX], qx[2][RING_POINTS_MAX], qy[2][RING_POINTS_MAX];
    static uint8_t right[RING_POINTS_MAX];
    if (!e->ring_keep || e->ring_width) return 0;
    int n = ring_points(e, top, bottom, px, py, right);
    if (n < RING_MIN) return 0;
    float cx = e->ring_cx, cy = e->ring_cy, far = 0;
    for (int i = 0; i < n; i++) far = SDL_max(far, SDL_fabsf(py[i] - cy));
    for (int d = 1; d < (int)far; d++) {
        int m[2] = {0, 0};
        for (int i = 0; i < n; i++) {
            int k = SDL_fabsf(py[i] - cy) >= (float)d;
            qx[k][m[k]] = px[i], qy[k][m[k]] = py[i], m[k]++;
        }
        float a[2], r[2];
        if (m[0] < UNION_MIN || m[1] < UNION_MIN) continue;
        if (!ring_reshape(qx[0], qy[0], m[0], cx, cy, &a[0], &r[0], UNION_MIN) || !ring_reshape(qx[1], qy[1], m[1], cx, cy, &a[1], &r[1], UNION_MIN)) continue;
        /* A cross: the inner lines' disc the wider, the outer lines' the taller. */
        if (r[0] <= r[1] + RING_TOLERANCE || r[1] / SDL_sqrtf(a[1]) <= r[0] / SDL_sqrtf(a[0]) + RING_TOLERANCE) continue;
        Engine ring = *e;
        ring.ring = ring.ring_union = 1;
        for (int k = 0; k < 2; k++) ring.union_a[k] = a[k], ring.union_r[k] = r[k];
        if (!ring_matches(&ring, top, bottom)) continue;
        e->ring = e->ring_union = 1, e->ring_keep = RING_KEEP;
        for (int k = 0; k < 2; k++) e->union_a[k] = a[k], e->union_r[k] = r[k];
        return 1;
    }
    return 0;
}

static int fit_ring(Engine *e, int top, int bottom) {
    RingShape old = ring_shape(e);
    if (fit_ring_one(e, top, bottom, 1)) return 1;
    if (e->ring_alt.keep) {
        set_ring_shape(e, e->ring_alt);
        if (fit_ring_one(e, top, bottom, 1)) return e->ring_alt = old, 1;
        set_ring_shape(e, old);
    }
    if (fit_ring_union(e, top, bottom)) return 1;
    if (!fit_ring_one(e, top, bottom, 0)) return 0;
    if (old.keep && (SDL_fabsf(e->ring_cx - old.cx) + SDL_fabsf(e->ring_cy - old.cy) > 4 || SDL_fabsf(e->ring_a - old.a) > 0.25f * old.a))
        e->ring_alt = old;
    return 1;
}

/* Beyond the screen (the zoom out's rows above and below it), a window the game shapes line by line goes on as its
 * shape would: the game has no lines there (its table, the SNES one, holds nothing past the DS's 192 lines but blanks),
 * and drawn as the screen's first or last line, an effect reaching the edge went on as a straight column (an enemy's
 * red orb, growing past the top, rose as a flat-topped box). A rounded shape is fitted half by half, split at its
 * widest line, each half as an upright ellipse about the shape's middle column when its sides lie on one (the orb is
 * a dome, round above and squashed below: one circle for all of it came out smaller than its top). A half that fits is that ellipse beyond the screen
 * (empty past its end) and where the screen's left or right side cuts it, in the margins (carried along its last
 * slope there, the orb's left side spread far into the margin as it faded). Another shape goes on along each side's
 * slope on its EDGE_FIT lines nearest the end, until the sides meet; a side the screen's sides cut stays where its
 * last line has it. Rings, rays and stretched bands draw these rows their own way. */
/* EDGE_ROWS: all the rows beyond the screen (or the menu's edge), the view shifted at a room's end showing more of
 * them on one side. */
enum { EDGE_ROWS = VIDEO_ROWS_MAX - SCREEN_H + MENU_LINES, EDGE_FIT = 16, SHAPE_POINTS = 2 * SCREEN_H };
static int16_t beyond[2][EDGE_ROWS][2][2]; /* by end (above, below), row from the screen out, window: span x0..x1-1 */
static uint8_t beyond_on[2];                /* by end: the windows (bit per window) that go on there */
static int beyond_last = SCREEN_H - 1;      /* the last line the game draws them on: the rows below go on from it */
static int beyond_first = 0;                /* and the first: the rows above go on from it */

typedef struct Ellipse { float cx, cy, a, r; } Ellipse; /* (x - cx)^2 + a (y - cy)^2 = r */

/* Half width of the ellipse on row y, or -1 past its top or bottom. */
static float ellipse_half(const Ellipse *el, float y) {
    float d = el->r - el->a * (y - el->cy) * (y - el->cy);
    return d > 0 ? SDL_sqrtf(d) : -1;
}

/* Window w's upright ellipse about column cx through the sides of its lines y0..y1, those the screen's sides cut left
 * out: 1 when every point lies on it. The centre comes from the lines with both sides on screen (a symmetric shape's
 * midpoints), so a half the screen's side cuts on one side is still fitted from the other (the orb's top, its left
 * side off the screen: fitted from both sides alone, it was given up and went on as a box). */
static int window_ellipse(int w, int y0, int y1, float cx, Ellipse *el) {
    static float px[SHAPE_POINTS], py[SHAPE_POINTS];
    int n = 0, x[2];
    double m[3][4] = {{0}};
    for (int y = y0; y <= y1; y++) {
        if (win_span(y, w, &x[0], &x[1]) <= 0) continue;
        for (int sd = 0; sd < 2; sd++) {
            if (x[sd] < 0 || x[sd] >= SCREEN_W) continue; /* cut by the screen's side */
            px[n] = (float)(sd ? x[1] - 1 : x[0]), py[n] = (float)y, n++;
        }
    }
    if (n < 6) return 0;
    for (int i = 0; i < n; i++) { /* (x - cx)^2 = P y^2 + Q y + K, least squares */
        double a[3] = {(double)py[i] * py[i], py[i], 1}, b = ((double)px[i] - cx) * ((double)px[i] - cx);
        for (int j = 0; j < 3; j++) {
            for (int k = 0; k < 3; k++) m[j][k] += a[j] * a[k];
            m[j][3] += a[j] * b;
        }
    }
    for (int c = 0; c < 3; c++) { /* Gauss-Jordan */
        int piv = c;
        for (int j = c + 1; j < 3; j++) if (SDL_fabs(m[j][c]) > SDL_fabs(m[piv][c])) piv = j;
        if (SDL_fabs(m[piv][c]) < 1e-9) return 0;
        for (int k = 0; k < 4; k++) { double t = m[c][k]; m[c][k] = m[piv][k], m[piv][k] = t; }
        for (int j = 0; j < 3; j++) {
            if (j == c) continue;
            double f = m[j][c] / m[c][c];
            for (int k = c; k < 4; k++) m[j][k] -= f * m[c][k];
        }
    }
    double P = m[0][3] / m[0][0], Q = m[1][3] / m[1][1], K = m[2][3] / m[2][2];
    if (-P <= 0.01 || -P > 100) return 0; /* no ellipse, or a straight edge */
    el->cx = cx, el->a = (float)-P, el->cy = (float)(-Q / (2 * P));
    el->r = (float)(K - Q * Q / (4 * P));
    if (el->r <= 4) return 0;
    for (int i = 0; i < n; i++) {
        float h = ellipse_half(el, py[i]);
        if (h < 0 || SDL_fabsf(SDL_fabsf(px[i] - el->cx) - h) > 2.5f) return 0;
    }
    return 1;
}

/* The fewest tile rows (up to 12) after which the rows a text BG's map shows on the screen repeat, every column of
 * them the same tiles: a pattern tiled down the map (a triple tech's pillars on BG0), going on past the screen as it
 * repeats. 0 for a picture (Luminaire's orb, a smaller disc in the rows above it) or an affine BG. */
static int map_period(const Engine *e, int bg, uint32_t dispcnt) {
    uint32_t mode = dispcnt & 7;
    if ((bg == 3 && mode >= 1 && mode <= 5) || (bg == 2 && mode >= 2 && mode <= 5)) return 0;
    uint16_t cnt = reg16(e, 0x08 + 2 * bg), hofs = reg16(e, 0x10 + 4 * bg) & 0x1FF, vofs = reg16(e, 0x12 + 4 * bg) & 0x1FF;
    uint32_t w = (cnt & 0x4000) ? 512 : 256, h = (cnt & 0x8000) ? 512 : 256, scr = ((cnt >> 8) & 0x1F) * 0x800u;
    if (e->id == 0) scr += ((dispcnt >> 27) & 7) * 0x10000u;
    enum { ROWS = SCREEN_H / 8 + 1, COLS = SCREEN_W / 8 + 1 };
    static uint16_t ent[ROWS][COLS];
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++) {
            uint32_t xx = (hofs + 8u * (uint32_t)c) & (w - 1), yy = (vofs + 8u * (uint32_t)r) & (h - 1);
            uint32_t block = (xx >> 8) + (yy >> 8) * (w >> 8);
            ent[r][c] = vr16(e->bg, e->bg_mask, scr + block * 0x800 + ((yy & 255) >> 3) * 64 + ((xx & 255) >> 3) * 2);
        }
    /* Only the rows on the lines the effect is drawn on (window_beyond): under the line it ends on, the game leaves
     * the map empty (a triple tech's pyramid, cut at line 145 by the battle panel, was taken for a picture and its
     * texture ended flat there, under its window carried on). */
    int r0 = (beyond_first + 7) / 8, r1 = SDL_min(ROWS, (beyond_last + 1) / 8);
    for (int p = 1; p <= 12 && r1 - r0 >= 2 * p; p++) { /* the pattern seen twice at least */
        int same = 1;
        for (int r = r0; same && r + p < r1; r++) same = !memcmp(ent[r], ent[r + p], sizeof ent[r]);
        if (same) return p;
    }
    return 0;
}

/* A shape rising to the screen's top edge (ws_lucca_beam, the Sun Stone's beam): above the edge it goes on rising
 * as it did, the rows there shown as far as it would have got. Without, it rose a line every frame or two and, at
 * the edge, filled the rows above to the picture's top at once. */
static void rise_track(Rise *r, int top, int edge) {
    if (top > edge) {
        int by = r->top > top ? r->top - top : 0;
        r->fx = r->top < 0 ? 0 : r->fx + ((by << 8) - r->fx) / 8; /* averaged over the frames before */
        r->rows = 0;
    } else if (r->fx <= 0) r->rows = ROWS_ALL;
    else if (r->rows < ROWS_ALL) r->rows += r->fx;
    r->top = top;
}

static float sym_mid[2];  /* by window: its shape's centre column, seen symmetric on the frames before */
static uint8_t sym_seen;   /* the windows (bit per window) whose centre stands */
/* By window and end: the half ellipse it went on as on the frame before, from that end line. A side of an end that
 * is still on it goes on so while the shape cannot be fitted, in either window: Luminaire's orb, as it ends, is
 * eaten from its top by a hole into a crescent, its bottom still, then the hole reaches the end, WIN0 the crescent's
 * left horn there and WIN1 its right one; fitted from neither half, its bottom went on along its slopes, a point, a
 * side spreading far or a diagonal stripe, for a few frames each time. The hole's sides there go on along their
 * slopes, inside the ellipse. */
static Ellipse kept_half[2][2];
static int kept_y[2][2] = {{-1, -1}, {-1, -1}};
static Rise rise[2] = {{-1, 0, ROWS_ALL}, {-1, 0, ROWS_ALL}}; /* by window (ws_lucca_beam) */
static void window_beyond(void) {
    beyond_on[0] = beyond_on[1] = 0;
    int x[2], blank = 1;
    /* Its last lines may hold leftovers too, as the table's first do (win_top): Flare's dome, cut at line 145, had
     * its top's lines repeated on lines 190 and 191, was taken as not cut by the menu and ended flat there. */
    for (int y = SCREEN_H - MENU_LINES; y < SCREEN_H - WIN_LEFTOVERS_MAX && blank; y++)
        for (int w = 0; w < 2; w++) blank &= win_span(y, w, &x[0], &x[1]) <= 0;
    int edge = SCREEN_H - MENU_LINES - 1;
    beyond_last = blank && (win_span(edge, 0, &x[0], &x[1]) > 0 || win_span(edge, 1, &x[0], &x[1]) > 0) ? edge : SCREEN_H - 1;
    /* A shape cut by a box at the top (top_cut) goes on above from its first line (Flare's oval, flat at line 26
     * under the tech's name). */
    beyond_first = 0;
    for (int y = win_top; y < MENU_LINES && !beyond_first; y++) if (shape_width(y) >= 0) beyond_first = top_cut(y) ? y : MENU_LINES;
    if (beyond_first == MENU_LINES) beyond_first = 0;
    uint8_t sym_now = 0;
    for (int w = 0; w < 2; w++) {
        int top = -1, bottom = -1, widest = -1, width = -1, cut0 = -1, cut1 = -1;
        for (int y = win_top; y < SCREEN_H; y++) { /* the window's first run of lines from the top */
            if (win_span(y, w, &x[0], &x[1]) <= 0) {
                if (top >= 0) break;
                continue;
            }
            if (top < 0) top = y;
            bottom = y;
            if (x[0] < 0 || x[1] >= SCREEN_W) {
                if (cut0 < 0) cut0 = y;
                cut1 = y;
            } else if (x[1] - x[0] > width) width = x[1] - x[0], widest = y;
        }
        if (top < 0) {
            kept_y[w][0] = kept_y[w][1] = -1;
            rise[w].top = -1;
            continue;
        }
        /* A shape rising to the screen's top (ws_lucca_beam): the rows above show as far as it would have risen. */
        rise_track(&rise[w], top, beyond_first ? beyond_first : win_top);
        /* Split at the widest line, among those the screen's sides cut when there are any (the middle of them). */
        int split = cut0 >= 0 ? (cut0 + cut1) / 2 : widest;
        if (split < 0) split = (top + bottom) / 2;
        /* The centre: the uncut lines' midpoints, all within a pixel of each other. Only the lines it has alone, when
         * it has some: where the other window shares a line, the two may be one shape's halves (Luminaire's orb, a
         * hole opening at its top, WIN0 its left and WIN1 its right there), each off the centre. */
        float mid = 0, lo = 1e9f, hi = -1e9f;
        int mids = 0, xo[2];
        for (int alone = 1; alone >= 0 && mids < 3; alone--) {
            mid = 0, lo = 1e9f, hi = -1e9f, mids = 0;
            for (int y = top; y <= bottom; y++) {
                if (win_span(y, w, &x[0], &x[1]) <= 0 || x[0] < 0 || x[1] >= SCREEN_W) continue;
                if (alone && win_span(y, !w, &xo[0], &xo[1]) > 0) continue;
                float c = (float)(x[0] + x[1] - 1) / 2;
                mid += c, mids++, lo = SDL_min(lo, c), hi = SDL_max(hi, c);
            }
        }
        /* The centre seen on earlier frames stands while the shape lasts and the lines left uncut agree with it:
         * growing past the screen's side, an explosion's orb soon had too few of them (two, then none), and its cut
         * side, carried along the slope of its last lines, spread hundreds of columns into the margin. */
        if (mids && hi - lo <= 2) mid /= (float)mids;
        int known = mids >= 3 && hi - lo <= 2;
        if (!known && (sym_seen >> w & 1) && (!mids || (hi - lo <= 2 && SDL_fabsf(mid - sym_mid[w]) <= 2)))
            known = 1, mid = sym_mid[w];
        sym_now |= (uint8_t)(known << w), sym_mid[w] = known ? mid : sym_mid[w];
        Ellipse half[2];
        int fits[2] = {0, 0};
        if (known) fits[0] = window_ellipse(w, top, split, mid, &half[0]), fits[1] = window_ellipse(w, split, bottom, mid, &half[1]);
        /* The screen's sides cutting it: those sides from its half's ellipse in the margins, else the other side
         * mirrored about the centre. */
        for (int y = top; y <= bottom && known; y++) {
            int h = y > split;
            if (win_span(y, w, &x[0], &x[1]) <= 0) continue;
            if ((x[0] < 0) == (x[1] >= SCREEN_W)) continue; /* uncut, or cut on both sides */
            float hw = fits[h] ? ellipse_half(&half[h], (float)y) : x[0] < 0 ? (float)(x[1] - 1) - mid : mid - (float)x[0];
            if (hw < 0) continue;
            if (x[0] < 0) win_ext[y][w][0] = (int16_t)SDL_min(SDL_lroundf(mid - hw), 0);
            else win_ext[y][w][1] = (int16_t)SDL_max(SDL_lroundf(mid + hw) + 1, SCREEN_W);
        }
        for (int end = 0; end < 2; end++) {
            int y0 = end ? beyond_last : beyond_first ? beyond_first : win_top, dir = end ? -1 : 1; /* the end line, and inward */
            if (win_span(y0, w, &x[0], &x[1]) <= 0) continue;
            if (win_ext[y0][w][0] > win_ext[y0][w][1]) continue; /* wraps */
            const Ellipse *el = fits[end] && (end ? y0 > split : y0 <= split) ? &half[end] : NULL, *side_el[2] = {el, el};
            for (int sd = 0; sd < 2 && !el; sd++) { /* else a side on the one kept, this window's or the other's */
                for (int k = 0; k < 2 && !side_el[sd]; k++) {
                    const Ellipse *c = &kept_half[k ? !w : w][end];
                    float hw = kept_y[k ? !w : w][end] == y0 ? ellipse_half(c, (float)y0) : -1;
                    if (hw >= 0 && SDL_fabsf((sd ? (float)(x[1] - 1) - c->cx : c->cx - (float)x[0]) - hw) <= 1.5f) side_el[sd] = c;
                }
            }
            if (side_el[0] && side_el[0] == side_el[1]) el = side_el[0];
            /* Else the one kept, grown to this end line: a half the screen's sides cut on all but its last lines has
             * too few points to fit (Flare's oval, cut from line 80 to 143 as it grew, went on along the slope of its
             * two last lines, straight down). Its other lines the screen's sides cut must lie beyond them on it. */
            Ellipse grown;
            if (!el && !side_el[0] && !side_el[1] && kept_y[w][end] >= 0 && x[0] >= 0 && x[1] < SCREEN_W) {
                grown = kept_half[w][end];
                float hw = (float)(x[1] - 1 - x[0]) / 2, d = (float)y0 - grown.cy;
                int ok = SDL_fabsf((float)(x[0] + x[1] - 1) / 2 - grown.cx) <= 1.5f && (end ? d > 0 : d < 0);
                grown.r = hw * hw + grown.a * d * d;
                for (int y = y0, x2[2]; ok && y >= 0 && y < SCREEN_H && win_span(y, w, &x2[0], &x2[1]) > 0; y += dir) {
                    float h = ellipse_half(&grown, (float)y);
                    if (x2[0] < 0 && h >= 0 && grown.cx - h > 0.5f) ok = 0;
                    if (x2[1] >= SCREEN_W && h >= 0 && grown.cx + h < (float)SCREEN_W - 1.5f) ok = 0;
                }
                if (ok) el = side_el[0] = side_el[1] = &grown;
            }
            if (el) kept_half[w][end] = *el, kept_y[w][end] = y0;
            else if (side_el[0] != &kept_half[w][end] && side_el[1] != &kept_half[w][end]) kept_y[w][end] = -1;
            float last[2] = {(float)win_ext[y0][w][0], (float)win_ext[y0][w][1] - 1};
            /* Else each side's slope on the lines nearest the end (none: it stays). */
            float slope[2] = {0, 0};
            int n[2] = {0, 0};
            if (!el) {
                float px[2][EDGE_FIT], py[2][EDGE_FIT];
                for (int i = 0, y = y0; i < EDGE_FIT && y >= 0 && y < SCREEN_H; i++, y += dir) {
                    if (win_span(y, w, &x[0], &x[1]) <= 0) break;
                    for (int sd = 0; sd < 2; sd++) {
                        if (x[sd] < 0 || x[sd] >= SCREEN_W) continue;
                        px[sd][n[sd]] = (float)(sd ? x[1] - 1 : x[0]), py[sd][n[sd]] = (float)y, n[sd]++;
                    }
                }
                if (!n[0] && !n[1] && !side_el[0] && !side_el[1]) continue; /* as wide as the screen: as its last line has it */
                for (int sd = 0; sd < 2; sd++) {
                    if (n[sd] < 2) continue;
                    float my = 0, mx = 0, syy = 0, sxy = 0;
                    for (int i = 0; i < n[sd]; i++) my += py[sd][i], mx += px[sd][i];
                    my /= (float)n[sd], mx /= (float)n[sd];
                    for (int i = 0; i < n[sd]; i++) syy += (py[sd][i] - my) * (py[sd][i] - my), sxy += (py[sd][i] - my) * (px[sd][i] - mx);
                    if (syy > 0) slope[sd] = sxy / syy;
                }
            }
            int gone = 0;
            for (int i = 0; i < EDGE_ROWS; i++) {
                float y = (float)(end ? beyond_last + 1 + i : beyond_first - 1 - i);
                int16_t *sp = beyond[end][i][w];
                float a = last[0], b = last[1];
                if (n[0]) a += slope[0] * (y - (float)y0);
                if (n[1]) b += slope[1] * (y - (float)y0);
                for (int sd = 0; sd < 2; sd++) {
                    if (!side_el[sd]) continue;
                    float hw = ellipse_half(side_el[sd], y);
                    if (hw < 0) { gone = 1; break; }
                    float e0 = side_el[sd]->cx - hw, e1 = side_el[sd]->cx + hw;
                    if (sd) b = e1, a = SDL_max(a, e0);
                    else a = e0, b = SDL_min(b, e1);
                }
                if (a > b) gone = 1;
                if (!end && i << 8 >= rise[w].rows && ws_lucca_beam()) gone = 1;
                if (gone) { sp[0] = sp[1] = 0; continue; }
                sp[0] = (int16_t)SDL_clamp(SDL_lroundf(a), -0x7FFF, 0x7FFF);
                sp[1] = (int16_t)SDL_clamp(SDL_lroundf(b) + 1, -0x7FFF, 0x7FFF);
            }
            beyond_on[end] |= (uint8_t)(1 << w);
        }
    }
    sym_seen = sym_now;
}

/* In the field, a window as wide as the screen on some line frames the whole scene, no shape of an effect: its inside
 * goes over every margin, on its lines and on the rows beyond the screen it reaches. Lavos's warp after Magus's fight
 * (location 0xac) shows BG2, the hall, only inside WIN1, a disc just past the screen's corners; carried on as that
 * disc, the pillars beside the screen were black. */
static void window_frame(void) {
    if (!ss_in_field() || rt_overlay_resident(3)) return;
    int x[2];
    for (int w = 0; w < 2; w++) {
        int full = 0, first = -1, last = -1;
        for (int y = win_top; y < SCREEN_H; y++) {
            if (win_span(y, w, &x[0], &x[1]) <= 0) continue;
            if (first < 0) first = y;
            last = y;
            full |= x[0] < 0 && x[1] >= SCREEN_W;
        }
        if (!full) continue;
        for (int y = first; y <= last; y++)
            if (win_span(y, w, &x[0], &x[1]) > 0) win_ext[y][w][0] = -0x7FFF, win_ext[y][w][1] = 0x7FFF;
        for (int end = 0; end < 2; end++) {
            if (end ? last < beyond_last : first > (beyond_first ? beyond_first : win_top)) continue;
            for (int i = 0; i < EDGE_ROWS; i++) beyond[end][i][w][0] = -0x7FFF, beyond[end][i][w][1] = 0x7FFF;
            beyond_on[end] |= (uint8_t)(1 << w);
        }
    }
}

enum { BAND_MIN = 48, BATTLE_TOP = 46, BATTLE_BOTTOM = 166 }; /* the lines between the battle menu and the text box */
enum { BEAM_LINES = 4 }; /* an effect this many lines tall or less is a beam, drawn on its own lines */
enum { BEAM_WIDTH = 8 }; /* an effect this many columns wide or less on every line is a beam too (a laser's line) */
enum { HANG_FRAMES = 3 }; /* frames an effect's top stays on the battle menu's edge to hang from it */
static void effect_rows(Engine *e) {
    int x[2], top = win_top, bottom = SCREEN_H - 1;
#define WIN_EMPTY(y) (!win_span(y, 0, &x[0], &x[1]) && !win_span(y, 1, &x[0], &x[1]))
    /* The table's last lines may hold leftovers below an empty one (Flare's oval's top lines on lines 190 and 191,
     * taken as its bottom: fitted as an ellipse half as tall again, it went on flat and spiked into the margins). */
    for (int y = SCREEN_H - WIN_LEFTOVERS_MAX; y < SCREEN_H; y++) {
        if (WIN_EMPTY(y)) {
            bottom = y;
            break;
        }
    }
    /* Unless they lie on the ring kept from the frames before: Fire 2's ring, leaving the screen at its bottom, shows
     * last as its arcs' tips on lines 190 and 191 alone; taken as leftovers, the ring was dropped and those tips went
     * on below the screen along their slopes, two red wedges out to the picture's corners. */
    int all_top = top, all_bottom = SCREEN_H - 1;
    while (all_top < SCREEN_H && WIN_EMPTY(all_top)) all_top++;
    while (all_bottom >= all_top && WIN_EMPTY(all_bottom)) all_bottom--;
    while (top < SCREEN_H && WIN_EMPTY(top)) top++;
    while (bottom >= top && WIN_EMPTY(bottom)) bottom--;
#undef WIN_EMPTY
    uint8_t wins = (reg16(e, 0x48) & 0x3F) == (reg16(e, 0x48) >> 8 & 0x3F) ? 3 : 1;
    if (all_bottom > bottom && (e->ring_fits & 2) && e->ring_keep && wins == e->ring_wins && fit_ring_one(e, all_top, all_bottom, 1)) {
        e->ring_fits |= 1;
        e->band_top = all_top, e->band_rows = all_bottom - all_top + 1;
        e->band_period = ws_hdma_period(all_top, all_bottom, NULL);
        return;
    }
    if (top > bottom) { e->hang = 0; return; }
    /* A ring fits two frames running: Rainbow Storm's clouds' oval fits one now and then. Or every other frame,
     * steadily: Flare shows its growing disc and an oval in turn, and its disc, fitted on every other frame alone,
     * was drawn as the game cut it, flat at the battle menu. */
    /* The ring is both windows where they show the same layers (an enemy's Rainbow Beam), else WIN0 alone. */
    if (wins != e->ring_wins) e->ring_keep = e->ring_alt.keep = 0, e->ring_width = 0;
    e->ring_wins = wins;
    if (fit_ring(e, top, bottom) && (e->ring_fits |= 1, e->ring_fits & 2 || (e->ring_fits & 0x15) == 0x15 || (e->ring = 0))) {
        e->band_top = top, e->band_rows = bottom - top + 1;
        e->band_period = ws_hdma_period(top, bottom, NULL);
        return;
    }
    /* The band takes the lines of the frame before too: Lightning II's rays alternate frame by frame between two
     * sets, one of them clear of the top lines, and stretched from each in turn the bolts jumped up and down. */
    e->lines_top[0] = top, e->lines_bottom[0] = bottom;
    e->hang = top == BATTLE_TOP ? e->hang + 1 : 0;
    if (e->lines_top[1] < top) top = e->lines_top[1];
    if (e->lines_bottom[1] > bottom) bottom = e->lines_bottom[1];
    /* Rays are not stretched either (their centre, on the target, would move with the stretch: Lightning II's met
     * below Crono): the rows beyond their lines are drawn from their edges, carried on, and the effect's BGs keep their
     * own rows (the bolts' SNES picture has more of them above and below the DS's 192). */
    /* Lightning II's fit on some frames only (a ray cut by the screen's sides into too few points), so once they have,
     * the band stays unstretched while the effect lasts, a window that fits none drawn from its nearest line there. */
    int rays = 0;
    for (int w = 0; w < 2; w++) rays |= ray_fit[w] << w;
    if (rays) e->rays_seen = 1;
    /* So is an effect hanging from the battle menu, or rising from the text box, that ends short of the other: it
     * has a place on screen (Azala's red pillar, down to just below Marle, before its rounded end fits as rays),
     * stretched from those lines its end went lower until the rays took over and it went back. */
    /* Not a beam a few lines thin: an enemy's laser, WIN0 on lines 46-47 alone growing to the right, carried up from
     * line 46 over the rows the battle menu covers on the DS, showed as a square. */
    /* Nor a shape passing line 46 as it grows: Fire 2's ring, its top on that line for the 2 frames the game keeps a
     * size, was drawn as rays from then on and went on beyond the screen as flat streaks. A shape hanging from the
     * menu stays there (HANG_FRAMES). */
    if (top >= BATTLE_TOP && bottom < BATTLE_BOTTOM && (top == BATTLE_TOP) != (bottom == BATTLE_BOTTOM - 1) &&
        bottom - top + 1 > BEAM_LINES && (top != BATTLE_TOP || e->hang >= HANG_FRAMES))
        e->rays_seen = 1;
    if (e->rays_seen) {
        e->rays = rays | RAYS_KEPT, e->band_top = top, e->band_rows = bottom - top + 1;
        fit_oval(0), fit_oval(1);
        for (int w = 0; w < 2; w++) window_tail(w, 0, top, 1), window_tail(w, 1, bottom, -1);
        /* They go on only where the game blanks them, under a menu or the text box, or past the screen's edge;
         * elsewhere the effect ends on its own lines (Azala's red pillar, a WIN0 column from under the top menu down
         * to just below Marle, went on to the bottom of the picture; growing, it passed line 145, the bottom menu's
         * edge when the menu is at the bottom, and went on for those frames). */
        /* A thin beam (an enemy's laser, a line 2 to 5 columns wide from a turret at the room's top) starts at its
         * shooter: carried up from line 46, where the game blanks it, it went on past the turret to the top of the
         * picture, the lines above 46 on view in One Screen Mode (no menu there). */
        int beam = 1;
        for (int y = top; y <= bottom && beam; y++)
            for (int w = 0; w < 2; w++)
                if (win_span(y, w, &x[0], &x[1]) && (x[0] < 0 || x[1] >= SCREEN_W || x[1] - x[0] > BEAM_WIDTH)) beam = 0;
        e->rays_up = top <= 0 || (top == BATTLE_TOP && !beam);
        rise_track(&e->rays_rise, e->lines_top[0], 0);
        /* Line 145 is the menu's edge only with the menu at the bottom: a triple tech's pyramid, lines 56-145, was taken
         * for a shape ending there (its top under line 46 the only sign of the menu's place) and ended flat. */
        e->rays_down = bottom >= SCREEN_H - 1 || bottom == BATTLE_BOTTOM - 1 ||
                       (bottom == SCREEN_H - BATTLE_TOP - 1 && ws_battle_menu_bottom());
        return;
    }
    /* A shape the windows cut out of the room alone (the HDMA sets nothing else line by line) is not stretched: it
     * stays its size, the rows beyond its lines without it (Luminaire's orb, a WIN0 oval growing from the middle,
     * was drawn taller than it is and shrank when it reached the battle menu and was carried on from there). */
    if (!ws_hdma_effect()) return;
    /* An effect between the battle menu and the text box is stretched from those lines, whatever it fills of them:
     * stretched from its own, it slid as it grew (Rainbow Storm's clouds open as an oval from the middle) and
     * jumped when the text box closed (its lines then taken too, those under the box left out). */
    if (top >= BATTLE_TOP) {
        e->band_top = BATTLE_TOP, e->band_rows = BATTLE_BOTTOM - BATTLE_TOP;
        return;
    }
    /* A band of a few lines (as the effect starts) stretched would streak the rows: the picture stays as it is. */
    if (bottom - top + 1 < BAND_MIN) return;
    e->band_top = top, e->band_rows = bottom - top + 1;
}

/* The screen's line nearest to row y whole periods p of a wave away, not a text box's; -1: none. */
static int wave_line(const Engine *e, int y, int p) {
    for (int d = 0; d < 2 * SCREEN_H; d += p) {
        if (y + d >= 0 && y + d < SCREEN_H && !e->box_line[y + d]) return y + d;
        if (y - d >= 0 && y - d < SCREEN_H && !e->box_line[y - d]) return y - d;
    }
    return -1;
}

/* A text box's lines have BG0 and BG1 on its own maps and scroll, through the HDMA, which writes nothing of the room's
 * there. A room's layer swaying in a wave (Death Peak's snow) goes on through them, beside the box, with the scroll of
 * the room's line whole periods away: with the one the frame started with, they all took line 0's sway, and the snow
 * there shook (#116). Returns the wave's period (0: none), found from the room's lines alone. */
static int box_waves_find(Engine *e) {
    static uint16_t scroll[SCREEN_H][2][2];
    int boxed = 0;
    for (int y = 0; y < SCREEN_H; y++) {
        static WsHdmaSaved saved;
        ws_hdma_line(y, &saved);
        e->box_line[y] = (uint8_t)(box_bg(e, 0) | box_bg(e, 1) << 1);
        for (int bg = 0; bg < 2; bg++) scroll[y][bg][0] = reg16(e, 0x10 + 4 * bg), scroll[y][bg][1] = reg16(e, 0x12 + 4 * bg);
        ws_hdma_restore(&saved);
        boxed |= e->box_line[y];
    }
    int p = ws_hdma_period(0, SCREEN_H - 1, e->box_line);
    if (!p || !(boxed & e->hdma_bgs)) return p;
    e->box_waves = (uint8_t)(boxed & e->hdma_bgs);
    for (int y = 0; y < SCREEN_H; y++) {
        int from = wave_line(e, y, p);
        for (int bg = 0; bg < 2; bg++)
            for (int k = 0; k < 2; k++) e->box_scroll[bg][y][k] = from < 0 ? e->frame_bg[bg][1 + k] : scroll[from][bg][k];
    }
    return p;
}

/* The line row y is drawn as: the effect's band's line at the same height in the picture (effect_rows), else
 * itself, or the screen's nearest line beyond it. */
static int row_line(const Engine *e, int y) {
    if (!e->band_rows) {
        int p = e->line_period;
        int wave = p && (y < 0 || y >= SCREEN_H) ? wave_line(e, y, p) : -1;
        return wave >= 0 ? wave : SDL_clamp(y, 0, SCREEN_H - 1);
    }
    int top = e->band_top, n = e->band_rows, p = e->band_period;
    /* Beyond the screen, a wave's rows go on with it (line_period); the windows there are the rays' or ring's own
     * (ray_span, ring_spans). A ring with a period of its own (band_period) keeps that. */
    if ((e->rays || (e->ring && !p)) && e->line_period && (y < 0 || y >= SCREEN_H)) {
        int wave = wave_line(e, y, e->line_period);
        return wave >= 0 ? wave : SDL_clamp(y, 0, SCREEN_H - 1);
    }
    /* A ring's rows on the screen are their own lines, as the game draws them: taken as the band's nearest, the rows
     * above a ring rising from the bottom took line 171's scroll, and the clouds' wave over the floating islands
     * jumped for a frame. */
    if (e->ring && y >= 0 && y < SCREEN_H) return y;
    if (e->ring) return y >= top && y < top + n ? y : p ? top + ((y - top) % p + p) % p : SDL_clamp(y, top, top + n - 1);
    /* Rays go on beyond their band only where the game blanks them; elsewhere a row is its own line, with what the
     * HDMA writes for it (Lavos's room, location 0x1a7: Schala's light, WIN0 from line 97 down, did not reach the
     * text box above; drawn as line 97, the box's lines took its BG0 scroll, the text out of the box, and BG0's glow
     * lit a band under it). */
    if (e->rays) return (y < top ? !e->rays_up : y >= top + n && !e->rays_down) ? SDL_clamp(y, 0, SCREEN_H - 1) : SDL_clamp(y, top, top + n - 1);
    return top + (y + e->rows) * n / (SCREEN_H + 2 * e->rows);
}

/* Screen column sx (wx: it clamped to the screen) in a window with positions h (ext: its span carried into the
 * margins, or NULL). With ext, a window cut at the right side also takes the screen's last column. */
static inline int in_window(int sx, int wx, uint16_t h, const int16_t *ext) {
    if (sx == wx) return in_range(wx, h >> 8, ext && (h & 0xFF) == 0xFF ? SCREEN_W : h & 0xFF);
    return ext && ext[0] <= ext[1] ? sx >= ext[0] && sx < ext[1] : in_range(wx, h >> 8, h & 0xFF);
}

/* The windows as the frame started (frame_win) at screen column vx (vwx: it clamped to the screen) of line wy: the
 * room's own, as its layers, priorities and blending are kept in the margins beside a text box (margin_bg). objwin:
 * the sprite window's pixel there. */
static uint32_t frame_win_ctl(const Engine *e, int wy, int vx, int vwx, int objwin) {
    const uint16_t *fw = e->frame_win;
    int w0 = fw[0] & 0x2000, w1 = fw[0] & 0x4000, wo = fw[0] & 0x8000;
    if (!(w0 || w1 || wo)) return 0x3F;
    uint16_t h0 = fw[3], h1 = fw[4];
    const int16_t *x0 = NULL, *x1 = NULL;
    if (win_ext_on && wy >= 0 && wy < SCREEN_H) h0 = (uint16_t)win_lines[wy], h1 = (uint16_t)(win_lines[wy] >> 16), x0 = win_ext[wy][0], x1 = win_ext[wy][1];
    if (w0 && in_win_v(wy, fw[5]) && in_window(vx, vwx, h0, x0)) return fw[1] & 0x3F;
    if (w1 && in_win_v(wy, fw[6]) && in_window(vx, vwx, h1, x1)) return (fw[1] >> 8) & 0x3F;
    return wo && objwin ? (fw[2] >> 8) & 0x3F : fw[2] & 0x3F;
}

static inline uint32_t master_bright(uint32_t p, int f, int mmode) {
    uint32_t r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;
    if (mmode == 1) { r += ((255 - r) * f) >> 4; g += ((255 - g) * f) >> 4; b += ((255 - b) * f) >> 4; }
    else { r -= (r * f) >> 4; g -= (g * f) >> 4; b -= (b * f) >> 4; }
    return (p & 0xFF000000u) | b << 16 | g << 8 | r; /* its alpha kept: the world map's clouds are translucent */
}

/* The bottom screen's rows read this frame, where no window shows it (video_set_bottom_shown) and the main screen
 * is the top one's (the scenes ss_compose copies the wide top screen for): the map panel's, which ss_compose looks
 * at and the minimap shows (one screen, on the field and the world map, out of battle), else none; of those rows,
 * the panel's columns (map_panel_shown's points above and below it are within them). Drawn whole: the age
 * selector's second picture of it (sel_shift). Skipping the rest, a phone draws the field 9% faster, a battle 28%
 * (the J7); the panel's columns alone, the field 6% more. A scene changing within a frame shows the rows it starts
 * reading a frame late. */
static void bottom_rows(const Engine *e, int *y0, int *y1, int *x0, int *x1) {
    static int odd; /* the battle UI's frames, alternating */
    if (!SDL_GetAtomicInt(&bottom_hidden) || e->sel_shift) return;
    if (ss_battle_ui_wanted()) { /* the battle UI reads it: every other frame (its menu at 30 fps), the J7 at 40+ */
        if ((odd ^= 1)) *y0 = SCREEN_H, *y1 = -1;
        return;
    }
    if (!ss_in_field() && !ss_in_warp() && !ss_in_overworld() && !ss_in_race() && !ss_in_epoch_ride() && !ss_in_lavos_fall()) return;
    if (ss_enabled() && (ss_in_field() || ss_in_overworld()) && !rt_overlay_resident(3) /* a battle */)
        *y0 = SS_MAP_Y - 1, *y1 = SS_MAP_Y + SS_MAP_H, /* map_panel_shown's rows above and below it */
        *x0 = SS_MAP_X, *x1 = SS_MAP_X + SS_MAP_W;
    else
        *y0 = SCREEN_H, *y1 = -1;
}

/* What holds for a whole frame, before its first row. */
static void engine_frame_start(Engine *e) {
    uint32_t dispcnt = reg32(e, 0);
    {
        reload_ref(e, 0);
        reload_ref(e, 1);
        int a_top = (io_get16(0x304) >> 15) & 1; /* POWCNT1 bit 15: engine A on the top screen */
        e->sel_shift = e->id == !a_top ? 0 : ss_bottom_shift(&e->sel_rows);
        /* Widescreen: the top screen, and the bottom one when the age selector's picture is the main screen. */
        e->margin = e->id == !a_top || e->sel_shift ? SDL_GetAtomicInt(&wide_margin) : 0;
        /* Zoom out: the field and the world map, on the top screen. */
        e->rows = e->id == !a_top && (ss_in_field() || ss_in_overworld()) ? SDL_GetAtomicInt(&zoom_rows) : 0;
        if (e->rows) e->margin = SDL_GetAtomicInt(&zoom_margin);
        /* The Black Omen's scene has pictures of OMEN_ROWS rows above and below the screen: zoomed out further (77%, no
         * guard rows), the maps came round into 4 rows at the view's top and bottom, a strip of the Earth over the moon
         * (#120). Those rows at most, in the same shape. */
        enum { OMEN_ROWS = 24 };
        if (e->rows > OMEN_ROWS && ws_omen_scene() && !SDL_GetAtomicInt(&party_wanted)) {
            e->margin = ((SCREEN_W + 2 * e->margin) * (SCREEN_H + 2 * OMEN_ROWS) / (SCREEN_H + 2 * e->rows) - SCREEN_W) / 2;
            e->rows = OMEN_ROWS;
        }
        for (int i = 0; i < 2; i++) { /* the rows above the screen come before its first */
            e->ref_x[i] -= e->rows * (int16_t)reg16(e, 0x22 + 0x10 * i);
            e->ref_y[i] -= e->rows * (int16_t)reg16(e, 0x26 + 0x10 * i);
        }
        if (e->rows) memset(ui_frame, 0, sizeof ui_frame), memset(ui_stays, 0, sizeof ui_stays), memset(ui_placed, 0, sizeof ui_placed);
        if (e->rows && hd_on) memset(hd_ui, 0, sizeof hd_ui);
        e->band_rows = e->ring = e->rays = e->ring_union = 0;
        e->lines_top[1] = e->lines_top[0], e->lines_bottom[1] = e->lines_bottom[0];
        e->lines_top[0] = SCREEN_H, e->lines_bottom[0] = -1; /* none yet */
        if (e->lines_top[1] == SCREEN_H) e->rays_seen = 0, e->ring_alt.keep = 0; /* no effect last frame */
        if (e->ring_keep) e->ring_keep--;
        e->ring_fits <<= 1;
        e->party = e->sliding = e->still_bgs = e->clouds = 0;
        e->view_x = e->view_y = e->view_bgs = e->obj_dx = e->obj_dy = 0;
        SDL_memset(e->bg_dx, 0, sizeof e->bg_dx), SDL_memset(e->bg_dy, 0, sizeof e->bg_dy), SDL_memset(e->drift_dy, 0, sizeof e->drift_dy);
        e->box_top = SCREEN_H;
        e->track_top = e->id == a_top && SDL_GetAtomicInt(&track_bottom);
        e->panel_ui = e->track_top && panel_has_ui(e);
        e->draw_y0 = -e->rows, e->draw_y1 = SCREEN_H - 1 + e->rows; /* the zoom out's rows above and below too */
        e->draw_x0 = -e->margin, e->draw_x1 = SCREEN_W + e->margin;
        if (e->id == a_top) bottom_rows(e, &e->draw_y0, &e->draw_y1, &e->draw_x0, &e->draw_x1);
        if (e->track_top) marker_seen = 0;
        int remapped = 0; /* the BGs on another map or tiles than the last frame's (priority aside) */
        for (int bg = 0; bg < 4; bg++) {
            if ((e->frame_bg[bg][0] ^ reg16(e, 0x08 + 2 * bg)) & ~3) remapped |= 1 << bg;
            e->frame_bg[bg][0] = reg16(e, 0x08 + 2 * bg);
            e->frame_bg[bg][1] = reg16(e, 0x10 + 4 * bg);
            e->frame_bg[bg][2] = reg16(e, 0x12 + 4 * bg);
        }
        e->frame_bld[0] = reg16(e, 0x50), e->frame_bld[1] = reg16(e, 0x52);
        e->frame_win[0] = (uint16_t)(dispcnt & 0xEF00);
        for (int k = 0; k < 6; k++) e->frame_win[1 + k] = reg16(e, k < 2 ? 0x48 + 2 * k : 0x40 + 2 * (k - 2));
        memset(e->solid_key, 0xFF, sizeof e->solid_key);
        memset(e->half_key, 0xFF, sizeof e->half_key);
        e->frame_solid = 0;
        { /* a window showing none of the BGs shown outside it shows the backdrop there, an effect's colour (Fire 2's
           * red ring, its window OBJ alone). Not one leaving out a BG or two: as the naming screen opens, WIN0 leaves
           * out BG0 and the backdrop turns black, and the margins kept Game Settings' teal for those frames. In
           * Lavos's battle (ws_lavos_lasers) only while no window is on: his lasers turn the backdrop yellow with the
           * windows still showing every layer, then show it in WIN0 beside BG0's text, and the yellow went on as a
           * band below the room's picture. */
            uint16_t in = reg16(e, 0x48), out = reg16(e, 0x4A);
            int bgs = out & (int)(dispcnt >> 8) & 0xF, reveal = 0;
            const int wins[3] = {in & 0x3F, in >> 8 & 0x3F, out >> 8 & 0x3F}; /* WIN0, WIN1, the OBJ window */
            for (int k = 0; k < 3; k++) reveal |= (dispcnt >> (13 + k) & 1) && bgs && !(wins[k] & bgs);
            lasers_room = ws_lavos_lasers();
            if (lasers_room && (dispcnt & 0xE000)) reveal = 1;
            if (!reveal) e->open_backdrop = pal16(e->pal);
        }
        for (int bg = 0; bg < 2 && e->margin; bg++) e->frame_solid |= (uint8_t)(solid_256(e, bg, dispcnt) << bg);
        if (e->id == !a_top) {
            /* The view stops at the room's ends, as far as it is shown (not the guard columns and rows); with Fill screen
             * sides, at those with nothing to fill beyond them. */
            int shown_margin = e->margin - (SDL_GetAtomicInt(&party_wanted) ? VIDEO_SLIDE_MAX : 0);
            int shown_rows = SDL_max(e->rows - (SDL_GetAtomicInt(&party_wanted) ? VIDEO_SLIDE_ROWS : 0), 0);
            int fill = SDL_GetAtomicInt(&fill_sides);
            ws_fill_margins(e->margin, e->rows, SDL_max(shown_margin, 0), shown_rows, fill, SDL_GetAtomicInt(&steam_edges));
            ws_view_shift(&e->view_x, &e->view_y, &e->view_bgs);
            for (int bg = 0; bg < 4; bg++) ws_bg_shift(bg, &e->bg_dx[bg], &e->bg_dy[bg]), e->drift_dy[bg] = ws_drift_dy(bg);
            /* Only a layer blended over the room (Death Peak's snow): the Fair portal's lights drift too, behind the
             * trees, and kept over the Steam edges they showed through the gaps in their trees (as #50, beside them). */
            uint16_t bld = reg16(e, 0x50);
            e->drift_bgs = (uint8_t)(((bld >> 6) & 3) == 1 ? ws_drift_bgs() & bld : 0);
            ws_sprite_lag(&e->obj_dx, &e->obj_dy);
            win_ext_on = e->margin && ws_window_lines(win_lines, win_under_menu);
            if (win_ext_on) window_margins();
            if (win_ext_on && e->rows) effect_rows(e);
            top_box_rows = top_box_now, top_box_now = 0;
            if (win_ext_on && !e->band_rows) window_beyond();
            else beyond_on[0] = beyond_on[1] = sym_seen = 0, beyond_last = SCREEN_H - 1, beyond_first = 0;
            if (win_ext_on) window_frame();
            e->hdma_bgs = e->margin ? (uint8_t)ws_hdma_bgs() : 0;
            /* A BG swaying line by line in a wave (Death Peak's snow, BG0's HOFS a 16-line wave that moves each frame): the
             * rows beyond the screen go on with the wave, drawn as the screen's line whole periods away. Drawn as its
             * first or last line, they took that one line's sway, which jumped by the wave's height from frame to frame,
             * and the snow there shook against the screen's. */
            /* Rays and rings keep it: their rows are the screen's own lines (row_line), and the clouds under Lavos's beams over the
             * floating islands (BG2, a 128-line wave) stopped waving beyond the screen whenever a beam showed. */
            e->box_waves = 0;
            int wave = e->hdma_bgs ? box_waves_find(e) : 0;
            e->line_period = e->rows && (!e->band_rows || e->rays || e->ring) ? wave : 0;
            e->mirror_bg = 0;
            for (int bg = 0; bg < 4 && win_ext_on; bg++) e->mirror_bg |= (uint8_t)(picture_256(e, bg, dispcnt) << bg);
            for (int bg = 0; bg < 4 && e->margin && !win_ext_on; bg++) e->room_map[bg] = map_key(e, bg, dispcnt);
            if (e->margin) e->mirror_bg |= (uint8_t)ws_picture_bgs();
            e->ring_bgs = e->margin ? (uint8_t)ws_ring_bgs() : 0;
            /* Of the room's pictures, those blended over it (first targets of alpha blending) are overlays. */
            uint16_t bldcnt = reg16(e, 0x50);
            e->overlay_bgs = e->margin && ((bldcnt >> 6) & 3) == 1 ? (uint8_t)(ws_picture_bgs() & bldcnt & 0xF & ~ws_seen_pictures() & ~e->ring_bgs) : 0;
            e->free_bgs = e->margin ? (uint8_t)ws_free_bgs() : 0;
            e->stream_bgs = e->margin ? (uint8_t)ws_streamed_bgs() : 0;
            e->clip_bgs = 0;
            /* A blended picture whose top row has both empty and drawn tiles is a silhouette/figure (Lavos's green
             * shell during form changes), not a uniform screen haze: stretching its edge pixels creates barcode streaks
             * in the margins. Clip it to the 256x192 DS screen instead. */
            uint8_t pics = e->overlay_bgs | e->mirror_bg;
            /* Not one the HDMA sways line by line (hdma_bgs): its scroll register is the wave's last line. The Dimensional
             * Vortex's fog (BG0) read 0, 0 there now and then as it swayed, was clipped to the DS screen, and the sides
             * went black for that frame. */
            /* Nor the room's own layer 2 at its ring origin: entering a prehistoric village from the world map its tree
             * shadows, BG0 blended over the room at 0, 0 until the camera moved, were clipped to the DS screen. Nor the
             * world map's BG0, its clouds: held at 0, 0 while the party arrives through a time gate, and clipped they
             * showed in a square the DS screen's size until the gate closed. */
            if (e->margin && !ss_in_overworld() && (dispcnt & 0x100) && ((bldcnt >> 6) & 3) == 1 && (bldcnt & 1) && !(reg16(e, 0x10) | reg16(e, 0x12)) &&
                !(e->hdma_bgs & 1) && !(ws_filled_bgs() & 1))
                pics |= 1;
            for (int bg = 0; bg < 4; bg++) {
                if (!(pics >> bg & 1)) continue;
                int empty = 0, drawn = 0; /* its first rows with tiles: it may come in lower (Lavos turning into the next form) */
                for (int y = 0; y < SCREEN_H && (!drawn || y < 24); y += 8) {
                    int row_empty = 0, row_drawn = 0;
                    for (int x = 0; x < SCREEN_W; x += 8) {
                        if (bg_entry(e, bg, dispcnt, x, y) & 0x3FF) row_drawn = 1;
                        else row_empty = 1;
                    }
                    if (row_drawn) drawn = 1, empty |= row_empty;
                }
                if (empty && drawn) e->overlay_bgs &= (uint8_t)~(1u << bg), e->clip_bgs |= (uint8_t)(1u << bg);
            }
            for (int bg = 0; bg < 4; bg++)
                e->overlay_last[bg] = (int16_t)(e->margin && (e->overlay_bgs >> bg & 1) ? overlay_end(e, bg, dispcnt) : 0);
            e->mirror_bg &= (uint8_t)~(e->overlay_bgs | e->clip_bgs);
            e->zoom_bgs = e->margin ? (uint8_t)ws_zoom_bgs() : 0; /* scaled whatever else (widescreen.c) */
            e->mirror_bg &= (uint8_t)~e->zoom_bgs, e->overlay_bgs &= (uint8_t)~e->zoom_bgs, e->clip_bgs &= (uint8_t)~e->zoom_bgs;
            e->repeat_bgs &= (uint8_t)~e->clip_bgs;
            /* A clipped silhouette is fixed to the DS screen: the view's shift at a room's end (Prison Towers bridge,
             * aligned to the left border) moved it by that much, and its map showed wrapped until the game dropped it. */
            e->view_bgs &= ~(e->mirror_bg | e->clip_bgs);
            grate_find(e, dispcnt);
            e->obj_origin = ws_sprite_origin(); /* sprites placed from the left margin (widened view) */
            e->obj_rows = ws_sprite_rows();
            e->obj_stretch = e->margin && ss_in_warp();
            e->obj_spread = e->margin && ss_in_lavos_fall();
            e->edge_bgs = e->margin && ss_in_epoch_ride() ? 1 : 0; /* BG0: the cockpit */
            e->repeat_256 = e->margin && ss_in_race();
            /* What the sides showed of a layer the game has since put on another map is no more: as the pendant's
             * flash ends at Trann Dome's time gate (#139), BG0 goes from the blue flash, seen at the sides, to the
             * portal's map; taken for the layer the sides showed, the portal's circles repeated alone in the zoom
             * out's rows above the room for a frame, or those rows kept the flash's blue as the void. */
            int stale = e->shown_now & remapped;
            e->shown_bgs = e->shown_now & ~remapped, e->shown_now = 0;
            e->fill_bgs = e->fill_now, e->fill_now = 0;
            e->void_col = e->void_now == 1 && !stale ? e->void_now_col : 0xFF000000u, e->void_now = 0;
            for (int bg = 0; bg < 4; bg++) e->tile_rows[bg] = (uint8_t)(e->margin && (dispcnt & (0x100u << bg)) ? map_period(e, bg, dispcnt) : 0);
            e->omen = e->margin && ws_omen_scene();
            e->radial_bgs = e->margin ? (uint8_t)ws_radial(&e->radial) : 0;
            e->radial_built = 0;
            e->screen_bgs = e->margin ? (uint8_t)ws_screen_bgs(&e->screen_ax, &e->screen_art, &e->screen_reach, &e->screen_top, &e->screen_map) : 0, e->screen_built = 0;
            /* Beside a radial picture stretched to the view's edges, the room's other layers stay in the room at their
             * own size, as the DS screen shows them: none repeats, nor is drawn beyond as it is (an HDMA layer: Lavos's
             * core's BG3 wavering line by line). Stretched with the rays, its forest lost its waves (one line's scroll
             * for all of them); repeated, the red at the screen's right side showed at both sides of the 4:3 picture;
             * drawn as it is, the red line its map holds beyond that side. They are drawn line for line as the DS
             * screen shows them, each with its wave (bg_radial_kept): the core's last form shows its forest in the middle,
             * wavering, the rays stretched over it and beyond, as the game's Steam release shows it. */
            e->radial_kept = 0;
            for (int bg = 0; e->radial_bgs && bg < 4; bg++)
                if (!(e->radial_bgs >> bg & 1) && (reg16(e, 0x08 + 2 * bg) & 0xC000) == 0x4000 && (dispcnt & (0x100u << bg)))
                    e->radial_kept |= (uint8_t)(1u << bg);
            e->radial_screen = 0;
            for (int bg = 1; bg < 4; bg++)
                if ((e->radial_kept >> bg & 1) && same_layout(e, bg, e->radial_bgs, dispcnt))
                    e->radial_kept &= (uint8_t)~(1u << bg), e->radial_bgs |= (uint8_t)(1u << bg), e->radial_screen |= (uint8_t)(1u << bg);
            e->repeat_bgs = e->margin && !(e->radial_bgs | e->radial_kept) ? ws_repeat_bgs() & e->shown_bgs : 0;
            for (int bg = 0; bg < 4; bg++)
                e->row_period[bg] = e->margin && bg_rows_repeat(e, bg, dispcnt, ws_bg_row_period(bg)) ? ws_bg_row_period(bg) : 0;
            e->wide_bgs = e->margin ? (uint8_t)ws_wide_picture_bgs() : 0;
            e->room_clip = e->margin && (!SDL_GetAtomicInt(&fill_sides) || e->repeat_bgs || e->radial_bgs || e->radial_kept) &&
                           ws_view_span(&e->room_x0, &e->room_x1);
            int rx = 0, ry = 0, rk = ws_camera(&rx, &ry); /* camera motion into this frame (camera smoothing) */
            int lead_x, lead_y; /* the camera the BGs show, past the one the view's shift was found for (ws_view_lead) */
            ws_view_lead(&lead_x, &lead_y);
            int cx = read_x + lead_x, cy = read_y + lead_y, known = read_known;
            /* The view's place: the world map's camera has its shift in it already (ws_camera). */
            int vx = ss_in_overworld() ? 0 : e->view_x, vy = ss_in_overworld() ? 0 : e->view_y;
            read_known = rk, read_x = rx, read_y = ry;
            /* The world map: the camera is this frame's own layer 3 scroll (the land; layers 1-2 may be drifting clouds),
             * with the view's shift. The world object in RAM is not always a frame ahead of the picture: in the intro's
             * pan it already matches it, and the delta from the last read landed a frame late, so every step showed the
             * map a pixel on, then back, then gliding on. */
            int wrap = 0;
            if (ss_in_overworld() && rk) {
                cx = reg16(e, 0x10 + 4 * 3) & 0x1FF, cy = reg16(e, 0x12 + 4 * 3) & 0x1FF, known = 1;
                vx = e->view_x, vy = e->view_y, wrap = 0x200;
            }
            frame_dx = frame_dy = 0, frame_cut = 1;
            if (known && camera_known) {
                frame_dx = cx + vx - camera_x, frame_dy = cy + vy - camera_y, frame_cut = 0; /* the view, shifted */
                if (wrap) frame_dx = ((frame_dx + wrap / 2) & (wrap - 1)) - wrap / 2, frame_dy = ((frame_dy + wrap / 2) & (wrap - 1)) - wrap / 2;
                if (SDL_abs(frame_dx) > VIDEO_SLIDE_MAX || SDL_abs(frame_dy) > VIDEO_SLIDE_MAX) frame_dx = frame_dy = 0, frame_cut = 1;
            }
            camera_known = known, camera_x = cx + vx, camera_y = cy + vy;
            /* BGs the game holds still on the screen while its camera moves (the elevator ride, location 0x1a2: the cab
             * on BG1 and BG3 at VOFS 480 while the shaft, BG2, scrolls) make a scene fixed to the DS screen, and no BG
             * has rows past it then: the game never shows them. The platform sinking below the cab was drawn there in
             * pieces (BG1, BG2), and the cab's rows came round its 256-row map into the rows above the screen. Seen
             * once the camera moves and they do not; kept while it is still. Not a picture reflected or repeated at
             * the sides. */
            static int held_cy, held_known;
            static uint16_t held_vofs[4];
            /* The elevator's room alone (ws_elevator): elsewhere layers off the camera (the world map's after a
             * flight, a room's walking down) were taken as held, the rows past the screen lost to the backdrop. */
            if (!known || !e->margin || !ws_elevator()) e->held_bgs = 0;
            else if (held_known && cy != held_cy) {
                e->held_bgs = 0;
                int follows = 0;
                for (int bg = 0; bg < 4; bg++) {
                    uint16_t cnt = reg16(e, 0x08 + 2 * bg), vofs = reg16(e, 0x12 + 4 * bg);
                    if (!(dispcnt & (0x100u << bg)) || (cnt >> 14) != 1) continue; /* the room's 512x256 rings only */
                    follows |= ((vofs - held_vofs[bg]) & 0x1FF) == ((uint32_t)(cy - held_cy) & 0x1FF);
                    if (vofs == held_vofs[bg] && !((e->mirror_bg | e->repeat_bgs | e->solid_bgs | e->wide_bgs) >> bg & 1))
                        e->held_bgs |= (uint8_t)(1u << bg);
                }
                if (!follows) e->held_bgs = 0; /* the camera's move shown by a BG going with it */
            }
            held_known = known, held_cy = cy;
            if (e->id == !a_top) {
                /* Found after ws_view_shift and ws_bg_shift: a BG held from this frame on keeps all of the shift now, not
                 * a frame on (the cab's inner wall went by its measured share, none, 16 rows down for the ride's first
                 * frame). */
                ws_hold_scene(e->held_bgs);
                e->view_bgs |= e->held_bgs;
                for (int bg = 0; bg < 4; bg++) if (e->held_bgs >> bg & 1) ws_bg_shift(bg, &e->bg_dx[bg], &e->bg_dy[bg]);
            }
            for (int bg = 0; bg < 4; bg++) held_vofs[bg] = reg16(e, 0x12 + 4 * bg);
            /* ws_view_span goes by the camera in RAM, already the next frame's: the room's edge goes with this one's scroll. */
            if (e->room_clip) {
                int to = (known && rk && SDL_abs(rx - cx) <= VIDEO_SLIDE_MAX ? rx - cx : 0) - e->view_x;
                e->room_x0 += to, e->room_x1 += to;
            }
            /* ws_radial goes by the camera in RAM too; its rays are drawn in the view, which the room's end moves. */
            if (e->radial_bgs) {
                int tx = (known && rk && SDL_abs(rx - cx) <= VIDEO_SLIDE_MAX ? rx - cx : 0) - e->view_x;
                int ty = (known && rk && SDL_abs(ry - cy) <= VIDEO_SLIDE_MAX ? ry - cy : 0) - e->view_y;
                e->radial.x0 += tx, e->radial.x1 += tx, e->radial.y0 += ty, e->radial.y1 += ty;
            }
            if (e->omen) e->room_x0 = -e->margin, e->room_x1 = SCREEN_W + e->margin;
            e->room_y0 = -e->rows, e->room_y1 = SCREEN_H + e->rows;
            e->short_rows = e->room_clip && shown_rows && ws_short_room() && !e->radial_bgs; /* its rays fill the rows beyond */
            if (e->room_clip && shown_rows && ws_room_rows(&e->room_y0, &e->room_y1)) {
                int to = (known && rk && SDL_abs(ry - cy) <= VIDEO_SLIDE_MAX ? ry - cy : 0) - e->view_y;
                e->room_y0 += to, e->room_y1 += to;
            }
            frames_since_step = frame_dx || frame_dy ? 0 : frame_cut ? VIDEO_GLIDE_FRAMES : SDL_min(frames_since_step + 1, VIDEO_GLIDE_FRAMES);
            int gliding = frames_since_step < VIDEO_GLIDE_FRAMES && !e->held_bgs;
            if (SDL_GetAtomicInt(&party_wanted)) find_party(e, frame_dx, frame_dy, gliding), e->sliding = gliding;
            e->still_bgs = e->sliding && e->margin ? ws_picture_bgs() : 0;
            /* The world map's clouds, between their whole pixels: BG0 as the game's own drift counter and camera place
             * it (ws_world_clouds). */
            if (e->margin && SDL_GetAtomicInt(&party_wanted) && ss_in_overworld() && !e->still_bgs &&
                ws_world_clouds(reg16(e, 0x10), reg16(e, 0x12), &e->clouds_x, &e->clouds_y))
                e->clouds = 1;
            /* So is the field's drifting fog (BG0 over the room: Arris Dome's lower floors), by the room's own drift
             * counter (ws_field_fog): a pixel every 8 frames, it went in steps. */
            else if (e->margin && SDL_GetAtomicInt(&party_wanted) && ss_in_field() && !e->still_bgs && (dispcnt & 0x100) &&
                     !(e->hdma_bgs & 1) && (reg16(e, 0x08) & 3) <= (reg16(e, 0x0c) & 3) &&
                     ws_field_fog(reg16(e, 0x10), reg16(e, 0x12), &e->clouds_x, &e->clouds_y))
                e->clouds = 1;
            if (still_used(e)) {
                memset(still_frame, 0, sizeof still_frame);
                if (hd_on) memset(hd_still, 0, sizeof hd_still);
            }
        }
    }
}

/* Row y of the frame: a line of the screen (0..191), or one the zoom out draws beyond it. */
/* Widescreen: a BG the windows alone show (WINOUT leaves it out), opaque across the whole screen on some line, is
 * an effect's fill, its tiles laid only where the game's screen shows them (Flare's red, BG0 in an oval WIN0: the
 * oval went on into the margins and past its lines, the red stopped at the screen's sides and flat at its top and
 * bottom lines). Where it has no pixel in the margins, a column a whole number of tiles in shows; on a line it has
 * none of, the nearest line a whole number of tiles nearer the screen's middle that has some. Not in
 * the Black Omen's scene (Engine.omen): BG1's moon and horizon, shown in WIN0 alone, were taken for a fill, a tile row
 * of them repeated down over the Earth and the Omen (#114). Nor in the Extras' pages (ss_in_extras): their title
 * bar (BG2, under a WIN0 left over the whole screen) is opaque on its own lines alone, and its rows were repeated down the screen below it (#121). */
enum { FILL_TILES = 32 };
static void fill_bg(Engine *e, int bg, int y, int row, uint32_t dispcnt, uint16_t *line) {
    int m = e->margin, x0 = m, x1 = m + SCREEN_W;
    uint32_t win = dispcnt & 0x6000, in = (uint32_t)reg16(e, 0x48) | reg16(e, 0x48) >> 8;
    if (e->omen || !win || ss_in_extras() || (reg16(e, 0x4A) >> bg & 1) || !(in >> bg & 1)) return;
    /* Nor a picture scaled to the view (bg_zoomed): a line of it with nothing on it is empty. The eclipse's moon (BG0)
     * was filled there from its rows beside it, a black strip across the sun (#131). */
    if (e->zoom_bgs >> bg & 1) return;
    if ((dispcnt & 7) >= (bg == 3 ? 1u : bg == 2 ? 2u : 6u)) return; /* text BGs only */
    int all = y >= 0 && y < SCREEN_H, any = 0;
    for (int x = x0; x < x1; x++) all &= (line[x] & OPAQUE) != 0, any |= (line[x] & OPAQUE) != 0;
    if (all) e->fill_now |= (uint8_t)(1u << bg);
    if (!(e->fill_bgs >> bg & 1)) return;
    if (!any) {
        static uint16_t near[VIDEO_LINE_MAX];
        int step = row < SCREEN_H / 2 ? 8 : -8;
        for (int k = 1; k <= FILL_TILES && !any; k++) {
            memset(near, 0, sizeof near);
            bg_text(e, bg, row + k * step, dispcnt, near, NULL);
            for (int x = x0; x < x1 && !any; x++) any = (near[x] & OPAQUE) != 0;
        }
        if (!any) return;
        memcpy(line, near, (size_t)(x1 + m) * sizeof *line);
    }
    for (int x = 0; x < x0; x++) if (!(line[x] & OPAQUE)) line[x] = line[x + (x0 - x + 7) / 8 * 8];
    for (int x = x1; x < x1 + m; x++) if (!(line[x] & OPAQUE)) line[x] = line[x - (x - x1 + 8) / 8 * 8];
}

/* By engine: BLDCNT, BLDALPHA of the room's lines last drawn outside the text box, its blending under the box. */
static uint16_t room_bld[2][2];
static int room_bld_seen[2];

/* Widescreen: beside the room, the Steam release's edges on the BGs that hold the room's layers (ws_steam_bg), where
 * it has them (se_at): a map entry from the BG's own tiles (animated, HD art), or its own picture in the BG palette.
 * Where they are is beyond the room for the BGs they are not drawn on: such a BG shows there only what it would show
 * beyond the room (kept: an effect's own map, a layer repeating into the margins), and a repeating layer behind all of
 * theirs not even that. The Telepod's room (0x8) has its warp swirl drifting on BG0 under the room; its ring beside
 * the screen, never written by the game, showed through the holes of the Steam release's trees, single pixels
 * moving every 16 rows. A layer repeating in front of them (a fog drifting over a room) goes on. */
static uint8_t steam_edge[VIDEO_LINE_MAX]; /* this line's columns that are the edges' (steam_line) */

/* Each run of the edges' columns mirrors the room's adjacent columns (ping-ponging if the run is wider than the room),
 * so dappled blended layers like tree shadows keep their texture instead of smearing 1-px gaps into horizontal seams;
 * a run with no room column beside it is cleared. Only what reaches the room's side goes on: past a gap of EDGE_GAP
 * empty columns the layer holds something of the room's own, which the mirror showed again beside it. The Truce Inn's
 * lamps and windows (location 0xc) have their glow on BG0, a few columns in from the room's side: mirrored, each
 * glow stood again in the margin as a light with no lamp (#121). The room's columns are layer 0's room's on this
 * line (room_x0..room_x1 - 1): past the Steam map's own end there are no edges either, and at Denadoro Mountain's left
 * exit, the view shifted to the room's end, the left run started a few columns in, and mirrored those, the ring's
 * leftovers beyond the map, for the room's: the tree shadows (BG0) went lit there, then dark again as the view left
 * the room's end. */
#define EDGE_GAP 4
static void extend_into_edges(uint16_t *line, HdLine *hd, const uint8_t *edge, int width, int room_x0, int room_x1) {
    for (int x = 0; x < width;) {
        if (!edge[x]) { x++; continue; }
        int end = x;
        while (end < width && edge[end]) end++;
        int r0 = 0, r1 = 0; /* the adjacent room span [r0, r1) */
        int left = x > 0 && x - 1 >= room_x0 && x - 1 < room_x1; /* the room on the run's left */
        if (left) {
            r1 = x;
            r0 = r1;
            while (r0 > room_x0 && !edge[r0 - 1]) r0--;
        } else if (end < width && end >= room_x0 && end < room_x1) {
            r0 = end;
            r1 = r0;
            while (r1 < room_x1 && !edge[r1]) r1++;
        }
        /* The room's columns reached from its side, [reach0, reach1): up to the first EDGE_GAP empty ones in a row. */
        int reach0 = r0, reach1 = r1, gap = 0;
        if (left) {
            int k = r1 - 1;
            for (; k >= r0 && gap < EDGE_GAP; k--) gap = line[k] ? 0 : gap + 1;
            if (gap == EDGE_GAP) reach0 = k + 1 + EDGE_GAP;
        } else {
            int k = r0;
            for (; k < r1 && gap < EDGE_GAP; k++) gap = line[k] ? 0 : gap + 1;
            if (gap == EDGE_GAP) reach1 = k - EDGE_GAP;
        }
        int rlen = r1 - r0;
        for (int i = x; i < end; i++) {
            int src = -1;
            if (rlen == 1) src = r0;
            else if (rlen > 1) {
                int d = left ? i - x : end - 1 - i;
                int p = d % (2 * rlen);
                if (p >= rlen) p = 2 * rlen - 1 - p;
                src = left ? r1 - 1 - p : r0 + p;
            }
            if (src < reach0 || src >= reach1) src = -1;
            line[i] = src >= 0 ? line[src] : 0;
            if (hd) hd->src[i] = src >= 0 ? hd->src[src] : 0, hd->pal[i] = src >= 0 ? hd->pal[src] : 0;
        }
        x = end;
    }
}

/* The line's columns of layer 0's room (BG2 at the Steam edges' place), *x0..*x1 - 1; all of them without its edges. */
static void room_line_columns(int m, int width, int *x0, int *x1) {
    int ox, oy, room0, room1;
    *x0 = 0, *x1 = width;
    if (!ws_steam_bg(2, &ox, &oy)) return;
    se_room_columns(&room0, &room1);
    *x0 = SDL_max(0, room0 - ox + m), *x1 = SDL_min(width, room1 - ox + m);
}

/* Pictures fixed to the screen behind every BG the edges are drawn on: they go on past the room's sides, where the edges
 * have nothing, as behind the room. Death Peak's ridge (location 0x107) has the far mountains on BG3, which the Steam
 * release's map of the edges leaves out: hidden there, the backdrop's green showed in their place (#117). */
static int pictures_behind(const Engine *e) {
    int behind = e->mirror_bg;
    for (int s = 1, ox, oy; s < 4; s++) {
        if (!ws_steam_bg(s, &ox, &oy)) continue;
        int q = e->frame_bg[s][0] & 3;
        for (int bg = 0; bg < 4; bg++) {
            int p = e->frame_bg[bg][0] & 3;
            if (p < q || (p == q && bg <= s)) behind &= ~(1 << bg);
        }
    }
    return behind;
}

/* Reference for EGG_RENDER_CHECK (removed once the speed-up is done). */
static void steam_line_ref(Engine *e, int y, uint32_t dispcnt, uint16_t bgline[4][VIDEO_LINE_MAX], HdLine *bghd, const int *enabled, int kept,
                           uint16_t (*under)[VIDEO_LINE_MAX], int under_bgs) {
    int m = e->margin, width = SCREEN_W + 2 * m;
    uint8_t *edge = steam_edge;
    int drawn = 0;                       /* the BGs they are drawn on */
    memset(edge, 0, (size_t)width);
    for (int bg = 1; bg < 4; bg++) {
        int ox, oy, box = margin_bg(e, bg); /* a text box's lines: the margins keep the layer as the frame started */
        uint16_t cnt = box ? e->frame_bg[bg][0] : reg16(e, 0x08 + 2 * bg);
        if (!enabled[bg] || (cnt & 0xC080) != 0x4000 || !ws_steam_bg(bg, &ox, &oy)) continue; /* 512x256, 4 bits */
        uint32_t chr = ((cnt >> 2) & 0xF) * 0x4000u + (e->id ? 0 : ((dispcnt >> 24) & 7) * 0x10000u);
        int wy = oy + y;
        for (int x = 0; x < width; x++) {
            if (box && x >= m && x < m + SCREEN_W && !(under_bgs >> bg & 1)) x = m + SCREEN_W;
            if (x >= width) break;
            int wx = ox + x - m;
            int32_t code = se_at(bg, wx, wy);
            if (code == SE_OUT) continue;
            edge[x] = 1, drawn |= 1 << bg;
            /* On a text box's lines the screen's columns of the box's BG show the room's layer as the frame started
             * (under): the edges go there, the box's own line kept. */
            int to_under = box && x >= m && x < m + SCREEN_W;
            uint16_t *line = to_under ? under[bg] : bgline[bg];
            HdLine *lhd = to_under || !hd_on ? NULL : &bghd[bg];
            line[x] = 0;
            if (lhd) lhd->src[x] = 0;
            if (!code) continue;
            int px = wx & 7, py = wy & 7;
            if (code & SE_PICTURE) {
                uint8_t idx = se_picture(code)[py * 8 + px];
                if (idx) line[x] = pal16(e->pal + idx * 2u) | OPAQUE;
                const SeSource *hs = idx && lhd ? se_picture_hd(code) : NULL; /* the HD art of the tile it came from */
                if (hs && hs[py * 8 + px].tile) {
                    hs += py * 8 + px;
                    lhd->src[x] = hd_src(hs->tile, hs->x, hs->y, hs->flips & 1, hs->flips & 2);
                    lhd->pal[x] = (uint8_t)(hs->pal | e->id << 4);
                }
                continue;
            }
            uint32_t ent = (uint32_t)code & 0xFFFF, tile = ent & 0x3FF, pal = ent >> 12;
            if (ent & 0x400) px ^= 7;
            if (ent & 0x800) py ^= 7;
            uint32_t b = vr8(e->bg, e->bg_mask, chr + tile * 32 + (uint32_t)(py * 4 + px / 2));
            uint32_t idx = (px & 1) ? b >> 4 : b & 0xF;
            if (!idx) continue;
            line[x] = pal16(e->pal + pal * 32 + idx * 2) | OPAQUE;
            if (lhd) {
                lhd->src[x] = hd_src(hd_tile(e, 0, chr + tile * 32, 0, strips_worker()), (uint32_t)px, (uint32_t)py, ent & 0x400, ent & 0x800);
                lhd->pal[x] = (uint8_t)(pal | e->id << 4);
            }
        }
    }
    int rx0, rx1; /* layer 0's room on this line (extend_into_edges) */
    room_line_columns(m, width, &rx0, &rx1);
    for (int bg = 0; bg < 4 && drawn; bg++) {
        if (drawn >> bg & 1) continue;
        int box = margin_bg(e, bg);
        int p = (box ? e->frame_bg[bg][0] : reg16(e, 0x08 + 2 * bg)) & 3, hide = !(kept >> bg & 1);
        if (!hide && (e->repeat_bgs >> bg & 1)) {
            hide = 1;
            for (int s = 1; s < 4; s++) { /* in front of s: a lower priority, or the same and a lower number */
                int q = reg16(e, 0x08 + 2 * s) & 3;
                if ((drawn >> s & 1) && (p < q || (p == q && bg < s))) hide = 0;
            }
        }
        uint16_t bld = box ? e->frame_bld[0] : reg16(e, 0x50); /* as steam_line */
        if (hide && (!box || (under_bgs >> bg & 1)) && (e->view_bgs >> bg & 1) && ((bld >> 6) & 3) == 1 && ((bld | bld >> 8) >> bg & 1)) {
            if (box) {
                /* The room's line: its screen columns as the frame started (under), its margins the room's own map
                 * there (bgline, bg_text_steps). Mirrored from the screen's columns alone, the margin's columns before
                 * the edges lost the room's layer: the Millennial Fair's shade (BG0) left them brighter beside the
                 * text box. */
                memcpy(under[bg], bgline[bg], (size_t)m * sizeof *under[bg]);
                memcpy(under[bg] + m + SCREEN_W, bgline[bg] + m + SCREEN_W, (size_t)m * sizeof *under[bg]);
                extend_into_edges(under[bg], NULL, edge, width, rx0, rx1);
                memcpy(bgline[bg], under[bg], (size_t)m * sizeof *bgline[bg]);
                memcpy(bgline[bg] + m + SCREEN_W, under[bg] + m + SCREEN_W, (size_t)m * sizeof *bgline[bg]);
            } else {
                extend_into_edges(bgline[bg], hd_on ? &bghd[bg] : NULL, edge, width, rx0, rx1);
            }
            continue;
        }
        for (int x = 0; x < width && hide; x++) { /* a box's BG keeps the box: its room layer (under) is hidden there */
            if (!edge[x] || (box && x >= m && x < m + SCREEN_W && !(under_bgs >> bg & 1))) continue;
            ((under_bgs >> bg & 1) && x >= m && x < m + SCREEN_W ? under[bg] : bgline[bg])[x] = 0;
        }
    }
}

static void steam_line(Engine *e, int y, uint32_t dispcnt, uint16_t bgline[4][VIDEO_LINE_MAX], HdLine *bghd, const int *enabled, int kept,
                       uint16_t (*under)[VIDEO_LINE_MAX], int under_bgs) {
    int m = e->margin, width = SCREEN_W + 2 * m;
    uint8_t *edge = steam_edge;
    int drawn = 0;                       /* the BGs they are drawn on */
    memset(edge, 0, (size_t)width);
    int apart = ws_layers_apart(), l1_fixed = ws_layer1_fixed();
    for (int bg = 1; bg < 4; bg++) {
        int ox, oy, box = margin_bg(e, bg); /* a text box's lines: the margins keep the layer as the frame started */
        uint16_t cnt = box ? e->frame_bg[bg][0] : reg16(e, 0x08 + 2 * bg);
        if (!enabled[bg] || (cnt & 0xC080) != 0x4000 || !ws_steam_bg(bg, &ox, &oy)) continue; /* 512x256, 4 bits */
        if (e->omen && bg == 2) ox = omen_sway(reg16(e, 0x18)); /* the Omen's line sways whole (bg_omen) */
        uint32_t chr = ((cnt >> 2) & 0xF) * 0x4000u + (e->id ? 0 : ((dispcnt >> 24) & 7) * 0x10000u);
        int wy = oy + y, room0, room1; /* world columns of the room itself, which has no edges (se_at: SE_OUT) */
        int sky_y = ws_steam_y(bg, wy); /* the row read (a sky's filler: its picture's) */
        se_room_columns(&room0, &room1);
        for (int x = 0; x < width; x++) {
            if (box && x >= m && x < m + SCREEN_W && !(under_bgs >> bg & 1)) x = m + SCREEN_W; /* a span: the room's skip can pass m */
            if (x >= width) break;
            if ((e->screen_bgs >> bg & 1) && x < e->screen_ax - e->view_x + m) continue; /* pinned (bg_screen) */
            int wx = ox + x - m;
            if (wx >= room0 && wx < room1) {
                if (!e->omen || bg != 2) {
                    x += room1 - wx - 1;
                    continue;
                }
                /* The Omen's wave shows columns past its picture's sides in the screen too: the game, its other side's. */
                if (ws_omen_kept(wx)) continue;
            }
            /* A map the scene zooms (ws_map_zoom) goes on zooming beside the screen. */
            int zx = wx, zy = wy;
            uint16_t zent;
            int zoomed = ws_map_zoom(bg, x - m + ((e->view_bgs >> bg & 1) ? e->bg_dx[bg] : 0), y + ((e->view_bgs >> bg & 1) ? e->bg_dy[bg] : 0), &zx, &zy, &zent);
            int32_t code = zoomed == 1 ? (int32_t)zent : se_at(ws_map_source(bg), zoomed ? zx : wx, zoomed ? zy : sky_y);
            /* Layer 1 apart from layer 0: its priority tiles with it, not at BG1's place (layer 0's), where they slid by
             * as Dalton's ship left its hangar (location 0x16f). */
            if (l1_fixed && bg == 3 && !code) code = se_layer1_hi(wx, sky_y);
            else if (l1_fixed && bg == 1 && code > 0 && se_layer1_hi(wx, sky_y) > 0) code = 0;
            if (zoomed == 2 && code == SE_OUT) code = zent; /* the room itself, off the screen: as the map wraps */
            /* Layer 0 moved off layer 1 by the scene (Frog's opening of the Magic Mountain, location 0xa3: BG2 10
             * columns off the mountain's BG3): the edges' BG2 is empty beside the room where their BG3 has the
             * mountain, and cleared the cliffs of the room map's own layer 0 there to black boxes. */
            if (code == SE_OUT || (!code && apart)) continue;
            edge[x] = 1, drawn |= 1 << bg;
            /* On a text box's lines the screen's columns of the box's BG show the room's layer as the frame started
             * (under): the edges go there, the box's own line kept. */
            int to_under = box && x >= m && x < m + SCREEN_W;
            uint16_t *line = to_under ? under[bg] : bgline[bg];
            HdLine *lhd = to_under || !hd_on ? NULL : &bghd[bg];
            line[x] = 0;
            if (lhd) lhd->src[x] = 0;
            if (!code) continue;
            int px = zx & 7, py = (zoomed ? zy : sky_y) & 7;
            if (code & SE_PICTURE) {
                uint8_t idx = se_picture(code)[py * 8 + px];
                if (idx) line[x] = pal16(e->pal + idx * 2u) | OPAQUE;
                const SeSource *hs = idx && lhd ? se_picture_hd(code) : NULL; /* the HD art of the tile it came from */
                if (hs && hs[py * 8 + px].tile) {
                    hs += py * 8 + px;
                    lhd->src[x] = hd_src(hs->tile, hs->x, hs->y, hs->flips & 1, hs->flips & 2);
                    lhd->pal[x] = (uint8_t)(hs->pal | e->id << 4);
                }
                continue;
            }
            uint32_t ent = (uint32_t)code & 0xFFFF, tile = ent & 0x3FF, pal = ent >> 12;
            if (ent & 0x400) px ^= 7;
            if (ent & 0x800) py ^= 7;
            uint32_t b = vr8(e->bg, e->bg_mask, chr + tile * 32 + (uint32_t)(py * 4 + px / 2));
            uint32_t idx = (px & 1) ? b >> 4 : b & 0xF;
            if (!idx) continue;
            line[x] = pal16(e->pal + pal * 32 + idx * 2) | OPAQUE;
            if (lhd) {
                lhd->src[x] = hd_src(hd_tile(e, 0, chr + tile * 32, 0, strips_worker()), (uint32_t)px, (uint32_t)py, ent & 0x400, ent & 0x800);
                lhd->pal[x] = (uint8_t)(pal | e->id << 4);
            }
        }
    }
    int rx0, rx1; /* layer 0's room on this line (extend_into_edges) */
    room_line_columns(m, width, &rx0, &rx1);
    for (int bg = 0; bg < 4 && drawn; bg++) {
        if (drawn >> bg & 1) continue;
        int box = margin_bg(e, bg);
        int p = (box ? e->frame_bg[bg][0] : reg16(e, 0x08 + 2 * bg)) & 3, hide = !(kept >> bg & 1);
        if (!hide && (e->repeat_bgs >> bg & 1)) {
            hide = 1;
            for (int s = 1; s < 4; s++) { /* in front of s: a lower priority, or the same and a lower number */
                int q = reg16(e, 0x08 + 2 * s) & 3;
                if ((drawn >> s & 1) && (p < q || (p == q && bg < s))) hide = 0;
            }
        }
        /* A layer blended with the room that the edges have none of (layer 2's tree shadows: the Steam release keeps
         * no map of it past the room) goes on beside the room as the room's nearest column shows it on this line,
         * instead of ending in a straight cut at the room's side. Only a layer of the room (view_bgs): an effect's own
         * layer blended over it (Lavos's warp after Magus's fight, BG3) has no room column to go on from. Nor one on a
         * map of its own (free_bgs), which goes on there by itself: the sea under the falling Blackbird (location
         * 0x1e1, BG3 under BG0's clouds) was mirrored past the room's last column. */
        uint16_t bld = box ? e->frame_bld[0] : reg16(e, 0x50);
        if (hide && !(e->free_bgs >> bg & 1) && (!box || (under_bgs >> bg & 1)) && (e->view_bgs >> bg & 1) && ((bld >> 6) & 3) == 1 && ((bld | bld >> 8) >> bg & 1)) {
            if (box) {
                /* The room's line: its screen columns as the frame started (under), its margins the room's own map
                 * there (bgline, bg_text_steps). Mirrored from the screen's columns alone, the margin's columns before
                 * the edges lost the room's layer: the Millennial Fair's shade (BG0) left them brighter beside the
                 * text box. */
                memcpy(under[bg], bgline[bg], (size_t)m * sizeof *under[bg]);
                memcpy(under[bg] + m + SCREEN_W, bgline[bg] + m + SCREEN_W, (size_t)m * sizeof *under[bg]);
                extend_into_edges(under[bg], NULL, edge, width, rx0, rx1);
                memcpy(bgline[bg], under[bg], (size_t)m * sizeof *bgline[bg]);
                memcpy(bgline[bg] + m + SCREEN_W, under[bg] + m + SCREEN_W, (size_t)m * sizeof *bgline[bg]);
            } else {
                extend_into_edges(bgline[bg], hd_on ? &bghd[bg] : NULL, edge, width, rx0, rx1);
            }
            continue;
        }
        /* A repeating layer the edges hold a layer of goes on where theirs has a tile: the Blackbird's clouds
         * (location 0x16a) drift on BG3 behind the plane, and beside it, where the Steam release has them too, the
         * margins went black. And past the columns where the Steam release has anything: beside the left wing (location
         * 0x16d) it has the plane on the right and six empty columns on the left, a black band in the clouds (#98).
         * One on a map of its own (free_bgs) goes on everywhere: the room's place says nothing of where it has tiles. The
         * clouds over the deck (location 0x16b) were black at the plane's head, where the Steam release's layer 1 is empty. */
        int rox, roy, own = hide && ((e->repeat_bgs | e->free_bgs) >> bg & 1) && ws_steam_repeat(bg, &rox, &roy);
        for (int x = 0; x < width && hide; x++) { /* a box's BG keeps the box: its room layer (under) is hidden there */
            if (!edge[x] || (box && x >= m && x < m + SCREEN_W && !(under_bgs >> bg & 1))) continue;
            if (own) {
                if (e->free_bgs >> bg & 1) continue;
                int32_t code = se_at(ws_map_source(bg), rox + x - m, roy + y);
                if ((code && code != SE_OUT) || se_past_edges(rox + x - m)) continue;
            }
            ((under_bgs >> bg & 1) && x >= m && x < m + SCREEN_W ? under[bg] : bgline[bg])[x] = 0;
        }
    }
}

/* Clears the line's columns of a sprite line (the rest is never read). */
static void objline_clear(ObjLine *ol, int width) {
    size_t w = (size_t)width;
    memset(ol->color, 0, w * sizeof *ol->color), memset(ol->prio, 0, w), memset(ol->alpha, 0, w), memset(ol->win, 0, w);
    memset(ol->party, 0, w), memset(ol->ui, 0, w), memset(ol->placed, 0, w * sizeof *ol->placed);
    memset(ol->under, 0, w * sizeof *ol->under), memset(ol->under_prio, 0, w);
    memset(ol->hd.src, 0, w * sizeof *ol->hd.src), memset(ol->hd.pal, 0, w);
}

/* Column x is one of the screen's SIDE_COLS side columns. Looked for at the view's columns and at the game's own, which
 * the view's shift at a room's end moves: on the Blackbird's deck (location 0x16c), looked at from its left end, the
 * plane covers the view's left side and the room ends before its right one, so at 95% and 100% the clouds never
 * counted as shown and the view was black beyond the room. */
static int side_col(int x) { return (x >= 0 && x < SIDE_COLS) || (x >= SCREEN_W - SIDE_COLS && x < SCREEN_W); }

/* A column of the edges with nothing on any layer, over a black backdrop: it shows the void's colour as beyond the
 * room. The Steam release leaves the top and bottom rows beside the Blackbird's cell (location 0x173) empty, black
 * bars in the dark green the room's own map has around it. So do the rows above and below the screen while the
 * elevator's BGs are held off them (held_bgs, that room alone): black bands in its dark green as it rode (#154). */
static int edge_gap(const Engine *e, const uint8_t *edge, int x, int y, int top, uint16_t color) {
    if (top != 5 || (color & 0x7FFF)) return 0;
    return (edge && edge[x] && !e->repeat_bgs) || (e->margin && e->held_bgs && (y < 0 || y >= SCREEN_H));
}

/* A line's pass, for mixing its columns in strips (mix_strip): what the pixel loop reads that is the line's, and
 * where each chunk keeps what it adds up across columns, merged after in column order (render_engine_line). */
typedef struct MixAcc {
    uint8_t shown;      /* Engine.shown_now's bits */
    uint8_t void_now;   /* Engine.void_now's bits, as from the strip's first side pixel */
    uint32_t void_col;  /* that pixel's colour */
    int marker_seen;
} MixAcc;

typedef struct MixCtx {
    Engine *e;
    int m;
    int y;
    int pass;
    int line_side;
    int still_box;
    int box;
    int ui_own;
    int win0;
    int win1;
    int winobj;
    int ring_row;
    int ring_n;
    int ray_row;
    int vy;
    int in_w0y;
    int in_w1y;
    int objs;
    int is3d;
    int evy;
    int margin_kept;
    int wy;
    int own_bgs;
    const uint8_t *edge; /* steam_edge, NULL without margins */
    uint16_t w0v;
    uint16_t w1v;
    uint16_t winin;
    uint16_t winout;
    uint16_t w0h;
    uint16_t w1h;
    uint32_t ui_h;
    uint16_t backdrop;
    const ObjLine *o;
    const int16_t *ext0;
    const int16_t *ext1;
    VideoHd *hd;
    const uint8_t *a3d;
    uint32_t *dst;
    const int *enabled;
    const int *evas;
    const int *evbs;
    const int *effects;
    const int (*prio)[4];
    const uint16_t (*bld)[2];
    const uint8_t (*order)[2][4];
    const uint8_t (*order_prio)[2][4];
    const uint8_t (*orders)[2];
    const int (*ring_sp)[2];
    const float (*ray_sp)[2];
    const uint16_t *const *src;
    uint16_t (*bgline)[VIDEO_LINE_MAX];
    uint16_t (*under)[VIDEO_LINE_MAX];
    HdLine *bghd;
    MixAcc *acc; /* by chunk */
} MixCtx;

static void mix_strip(void *ctx, int worker, int chunk, int x0, int x1) {
    (void)worker;
    const MixCtx *c = ctx;
    MixAcc *acc = &c->acc[chunk];
    Engine *e = c->e;
    int m = c->m;
    int y = c->y;
    int pass = c->pass;
    int line_side = c->line_side;
    int still_box = c->still_box;
    int box = c->box;
    int ui_own = c->ui_own;
    int win0 = c->win0;
    int win1 = c->win1;
    int winobj = c->winobj;
    int ring_row = c->ring_row;
    int ring_n = c->ring_n;
    int ray_row = c->ray_row;
    int vy = c->vy;
    int in_w0y = c->in_w0y;
    int in_w1y = c->in_w1y;
    int objs = c->objs;
    int is3d = c->is3d;
    int evy = c->evy;
    int margin_kept = c->margin_kept;
    int wy = c->wy;
    int own_bgs = c->own_bgs;
    const uint8_t *edge = c->edge;
    uint16_t w0v = c->w0v;
    uint16_t w1v = c->w1v;
    uint16_t winin = c->winin;
    uint16_t winout = c->winout;
    uint16_t w0h = c->w0h;
    uint16_t w1h = c->w1h;
    uint32_t ui_h = c->ui_h;
    uint16_t backdrop = c->backdrop;
    const ObjLine *o = c->o;
    const int16_t *ext0 = c->ext0;
    const int16_t *ext1 = c->ext1;
    VideoHd *hd = c->hd;
    const uint8_t *a3d = c->a3d;
    uint32_t *dst = c->dst;
    const int *enabled = c->enabled;
    const int *evas = c->evas;
    const int *evbs = c->evbs;
    const int *effects = c->effects;
    const int (*prio)[4] = c->prio;
    const uint16_t (*bld)[2] = c->bld;
    const uint8_t (*order)[2][4] = c->order;
    const uint8_t (*order_prio)[2][4] = c->order_prio;
    const uint8_t (*orders)[2] = c->orders;
    const int (*ring_sp)[2] = c->ring_sp;
    const float (*ray_sp)[2] = c->ray_sp;
    const uint16_t *const *src = c->src;
    uint16_t (*bgline)[VIDEO_LINE_MAX] = c->bgline;
    uint16_t (*under)[VIDEO_LINE_MAX] = c->under;
    HdLine *bghd = c->bghd;
    for (int x = x0; x < x1; x++) { /* buffer column; windows extend their edge columns into the margins */
        uint32_t ctl = 0x3F;
        int wx = SDL_clamp(x - m, 0, SCREEN_W - 1), side = x - m != wx || line_side;
        /* a text box pixel (the party layer keeps it) */
        int still = still_box && x - m == wx && (((still_box & 1) && (bgline[0][x] & OPAQUE)) || ((still_box & 2) && (bgline[1][x] & OPAQUE)));
        int beyond = pass != 2 && e->room_clip && (x - m < e->room_x0 || x - m >= e->room_x1 || (e->rows && (y < e->room_y0 || y >= e->room_y1)));
        const int *pr = prio[side];
        uint16_t bldcnt = bld[side][0];
        int eva = evas[side], evb = evbs[side], effect = effects[side];
        /* The game's screen column the windows are tested at: the view's shift at a room's end moves the picture,
         * and the windows the game placed on it with it (Frog's Water falls in WIN0, on the enemy). */
        int vx = x - m + e->view_x, vwx = SDL_clamp(vx, 0, SCREEN_W - 1);
        /* The UI layer (a menu, the text box) is not moved by the view's shift at a room's end, nor drawn as
         * another line: its windows are its own line's and column's, as the game's HDMA table has them
         * (ui_own). With the windows of the line the shift puts there, Lavos's lasers cut the battle panel's
         * top rows (his room's view 16 rows down, its line 146 took line 130's rays). */
        if (ui_own) {
            int uy0 = win0 && in_range(y, w0v >> 8, w0v & 0xFF), uy1 = win1 && in_range(y, w1v >> 8, w1v & 0xFF);
            if (uy0 && in_range(wx, (uint16_t)ui_h >> 8, ui_h & 0xFF)) ctl = winin & 0x3F;
            else if (uy1 && in_range(wx, ui_h >> 24, (ui_h >> 16) & 0xFF)) ctl = (winin >> 8) & 0x3F;
            else if (winobj && o->win[x]) ctl = (winout >> 8) & 0x3F;
            else if (win0 || win1 || winobj) ctl = winout & 0x3F;
        } else if (e->ring && (ring_row || vx != vwx)) {
            int in = 0;
            for (int k = 0; k < ring_n; k++) in |= vx >= ring_sp[k][0] && vx < ring_sp[k][1];
            ctl = in ? winin & 0x3F
                     : e->ring_wins == 1 && in_w1y && in_window(vx, vwx, w1h, ext1) ? (winin >> 8) & 0x3F
                     : winobj && o->win[x] ? (winout >> 8) & 0x3F
                                           : winout & 0x3F;
        } else if (ray_row && (win0 || win1 || winobj) && !(vy < e->band_top ? e->rays_up && (!ws_lucca_beam() || (e->band_top - vy) << 8 <= e->rays_rise.rows) : e->rays_down)) {
            ctl = winobj && o->win[x] ? (winout >> 8) & 0x3F : winout & 0x3F; /* the effect ended above, below */
        } else if (ray_row && (win0 || win1 || winobj)) {
            int end = vy >= e->band_top;
            int in0 = win0 && (e->rays & 1 ? vx >= ray_sp[0][0] && vx < ray_sp[0][1] : in_w0y && in_tail(0, end, vy, vx));
            int in1 = win1 && (e->rays & 2 ? vx >= ray_sp[1][0] && vx < ray_sp[1][1] : in_w1y && in_tail(1, end, vy, vx));
            ctl = in0 ? winin & 0x3F : in1 ? (winin >> 8) & 0x3F : winobj && o->win[x] ? (winout >> 8) & 0x3F : winout & 0x3F;
        } else if (win0 || win1 || winobj) {
            if (in_w0y && in_window(vx, vwx, w0h, ext0)) ctl = winin & 0x3F;
            else if (in_w1y && in_window(vx, vwx, w1h, ext1)) ctl = (winin >> 8) & 0x3F;
            else if (winobj && o->win[x]) ctl = (winout >> 8) & 0x3F;
            else ctl = winout & 0x3F;
        }
        /* A radial picture stretched to the view (bg_radial) shows the windows the game set on it stretched with
         * it: tested at the room's pixel it shows there, on that line. Lavos's core opens and closes its rays by
         * WIN0 (BG2 left out inside it): an octagon from the middle out to the whole screen, a diamond in to it.
         * Tested where they are drawn, the window carried on beyond the screen as its own shape, a ring cutting
         * across the stretched rays. */
        /* Beside a text box with no room layer under it (zoom out off, the camera still), the margins show the room's
         * layers as the frame started (margin_bg), and its windows with them. With the box's lines', Mountain of Woe's
         * BG3, which the room's windows leave out, showed beside the box under the fog (BG0), drawn solid, its blending's
         * second layer not there (#87). */
        if (!ui_own && !box && pass != 2 && margin_kept && x - m != wx) ctl = frame_win_ctl(e, wy, vx, vwx, o->win[x]);
        if (!ui_own && !box && e->radial_bgs && win_ext_on && (win0 || win1)) {
            int rx, ry;
            radial_point(e, -1, x - m, y, &rx, &ry);
            int wl = SDL_clamp(ry, 0, SCREEN_H - 1), rwx = SDL_clamp(rx, 0, SCREEN_W - 1);
            uint16_t rh0 = (uint16_t)win_lines[wl], rh1 = (uint16_t)(win_lines[wl] >> 16);
            uint32_t rc = win0 && in_range(wl, w0v >> 8, w0v & 0xFF) && in_window(rwx, rwx, rh0, win_ext[wl][0]) ? winin & 0x3F
                          : win1 && in_range(wl, w1v >> 8, w1v & 0xFF) && in_window(rwx, rwx, rh1, win_ext[wl][1]) ? (winin >> 8) & 0x3F
                          : winobj && o->win[x] ? (winout >> 8) & 0x3F
                                                : winout & 0x3F;
            ctl = (ctl & ~(uint32_t)e->radial_bgs) | (rc & e->radial_bgs);
        }
        /* So does a picture scaled to the view (bg_zoomed): the eclipse's moon (BG0) shows only inside the sun's disc,
         * the windows the HDMA shapes line by line, tested at the pixel shown there; tested where drawn, the scaled moon
         * showed outside the sun, its edge a black arc under it (#131). */
        if (!ui_own && (!box || pass == 0) && e->zoom_bgs && (win0 || win1)) {
            float k = zoomed_k(e);
            int zx = zoomed_at(x - m, SCREEN_W, k), zy = zoomed_at(y, SCREEN_H, k);
            uint16_t zh0 = win_ext_on ? (uint16_t)win_lines[zy] : w0h, zh1 = win_ext_on ? (uint16_t)(win_lines[zy] >> 16) : w1h;
            const int16_t *z0 = win_ext_on ? win_ext[zy][0] : NULL, *z1 = win_ext_on ? win_ext[zy][1] : NULL;
            uint32_t zc = win0 && in_range(zy, w0v >> 8, w0v & 0xFF) && in_window(zx, zx, zh0, z0) ? winin & 0x3F
                          : win1 && in_range(zy, w1v >> 8, w1v & 0xFF) && in_window(zx, zx, zh1, z1) ? (winin >> 8) & 0x3F
                          : winobj && o->win[x] ? (winout >> 8) & 0x3F
                                                : winout & 0x3F;
            ctl = (ctl & ~(uint32_t)(e->zoom_bgs | 0x20)) | (zc & (e->zoom_bgs | 0x20)); /* with the blending there (the sun's ring under the moon was tinted, #131) */
        }
        /* The world map's clouds (BG0), a layer of their own: taken whole, whatever sprite, window or blend is over them
         * (a place name's window cut them along its box), and the picture, party and UI layers drawn without them. */
        /* Not on a text box's lines, where BG0 is the box's text: over the fog of the 2300 A.D. domes it went with the
         * fog, and the box stood empty (#118). The fog is not drawn over the box either (still). */
        int text = e->clouds && y >= 0 && y < SCREEN_H && box_bg(e, 0) && x - m == wx && (pass || !box);
        int cloud = e->clouds && !pass && !text && !still && (src[0][x] & OPAQUE);
        /* A sprite in front of them (a place name): in the top layer, drawn over them (the clouds slide between whole pixels:
         * drawn in the picture, under them, its edges took their colour). */
        int front = e->clouds && objs && (ctl & 0x10) && (o->color[x] & OPAQUE) && o->prio[x] <= pr[0];
        if (e->clouds && !text) ctl &= ~1u;
        /* Top two layers: 0-3 BG, 4 OBJ, 5 backdrop; with HD sources, the third too (under the second). */
        int layer[3] = {5, 5, 5};
        uint16_t col[3] = {backdrop, backdrop, backdrop};
        int found = 0, want = hd ? 3 : 2;
        const uint8_t *ord = order[side][beyond], *ord_p = order_prio[side][beyond];
        int n_ord = orders[side][beyond], obj_p = objs && (ctl & 0x10) && (o->color[x] & OPAQUE) && !(front && pass != 2) ? o->prio[x] : 4;
        for (int k = 0; k < n_ord && found < want; k++) {
            if (obj_p <= ord_p[k]) {
                layer[found] = 4; col[found] = o->color[x] & 0x7FFF; found++;
                obj_p = 4;
                if (found == want) break;
            }
            int bg = ord[k];
            if ((ctl >> bg & 1) && (src[bg][x] & OPAQUE)) {
                layer[found] = bg; col[found] = src[bg][x] & 0x7FFF; found++;
            }
        }
        if (obj_p < 4 && found < want) {
            layer[found] = 4; col[found] = o->color[x] & 0x7FFF; found++;
        }
        /* Off the screen, outside the windows, a gap in the layers shows the backdrop as it was before windows showed
         * it alone: there the game's layers would cover it, as they do the screen. Fire 2 turns the backdrop red, its
         * ring that colour seen through the window; the rows above the screen, where the battle's dark layer has a
         * gap in its map, showed a red square at the top of the picture. */
        if ((x - m != wx || y < 0 || y >= SCREEN_H) && ctl == (winout & 0x3F) && backdrop != e->open_backdrop)
            for (int k = 0; k < 3; k++) if (layer[k] == 5) col[k] = e->open_backdrop;
        int gap = edge_gap(e, edge, x, y, layer[0], col[0]);
        uint16_t c = col[0];
        if (e->track_top && !pass && x - m == wx) {
            int top = layer[0], on_panel = wx >= SS_MAP_X && wx < SS_MAP_X + SS_MAP_W && y >= SS_MAP_Y && y < SS_MAP_Y + SS_MAP_H;
            uint16_t top_col = col[0];
            int under_l = top == 4 ? layer[1] : top;
            uint16_t under_c = top == 4 ? col[1] : top_col;
            if (e->panel_ui) { /* the map's layers under the buttons, with the marker as it last was */
                top = 5, top_col = backdrop;
                for (int p = 0; p < 4 && top == 5; p++) {
                    for (int bg = 1; bg < 4 && top == 5; bg += 2) {
                        if (enabled[bg] && pr[bg] == p && (ctl & (1u << bg)) && (src[bg][x] & OPAQUE)) top = bg, top_col = src[bg][x];
                    }
                }
                under_l = top, under_c = top_col;
                if (on_panel && (marker_held[y][wx] & OPAQUE)) top = 4, top_col = marker_held[y][wx];
            } else if (on_panel) {
                marker_now[y][wx] = top == 4 ? top_col | OPAQUE : 0;
                acc->marker_seen |= top == 4;
            }
            bottom_top.color[y][wx] = top_col & 0x7FFF;
            bottom_top.layer[y][wx] = (uint8_t)top;
            bottom_top.under_color[y][wx] = under_c & 0x7FFF;
            bottom_top.under_layer[y][wx] = (uint8_t)under_l;
        }
        int first = (bldcnt >> layer[0]) & 1, second = (bldcnt >> (8 + layer[1])) & 1;
        int sprite_shows = layer[0] == 4; /* the sprite on top, or seen through a translucent layer on top */
        int weight = 16;    /* the top layer's share, and the colour added (HD sources) */
        uint16_t added = 0;
        int blended = 0;    /* the second layer shows through the top one */
        if (layer[0] == 0 && is3d && a3d[x] < 31 && second) { /* the 3D layer's own translucency */
            blended = 1;
            int ea = (a3d[x] + 1) / 2;
            c = blend(col[0], col[1], ea, 16 - ea), sprite_shows |= layer[1] == 4;
            weight = ea, added = blend(col[1], 0, 16 - ea, 0);
        } else if (layer[0] == 4 && o->alpha[x] != 0xFF && second) {
            blended = 1;
            int ea = o->alpha[x] == 0xFE ? eva : o->alpha[x], eb = o->alpha[x] == 0xFE ? evb : 16 - o->alpha[x];
            c = blend(col[0], col[1], ea, eb);
            weight = ea, added = blend(col[1], 0, eb, 0);
        } else if ((ctl & 0x20) && first) {
            /* Beyond the room a layer blended over the room's has nothing under it but the void: blended over that
             * (black), as the fog drawn as a layer of its own is. At 60 fps Trann Dome's fog (BG0, over BG1-BG3)
             * repeated into the margins unblended, bright beside the dim room (#139). */
            if (effect == 1 && beyond && layer[1] == 5 && (bldcnt >> 8 & 0xF)) second = 1, col[1] = 0;
            if (effect == 1 && second) {
                blended = 1;
                c = blend(col[0], col[1], eva, evb), sprite_shows |= layer[1] == 4;
                weight = eva, added = blend(col[1], 0, evb, 0);
            } else if (effect == 2) {
                c = brighten(c, evy, 1);
                weight = 16 - evy, added = blend(0x7FFF, 0, evy, 0);
            } else if (effect == 3) {
                c = brighten(c, evy, 0);
                weight = 16 - evy;
            }
        }
        dst[x] = pass && !e->sel_shift && !(sprite_shows && (pass == 2 ? o->ui[x] || front : o->party[x])) && !still ? 0 : to_rgba(c);
        /* With the world map's clouds a layer of their own, a UI sprite (a place name) is over them, as itself. */
        int ui_top = pass == 2 && e->clouds && sprite_shows && dst[x] && (o->ui[x] || front) && (o->color[x] & OPAQUE);
        if (ui_top) dst[x] = to_rgba(o->color[x] & 0x7FFF);
        if (pass == 2) ui_stays[y * VIDEO_LINE_MAX + x] = dst[x] && !still && (o->ui[x] == 2 || front);
        if (pass == 2 && (o->placed[x] & OPAQUE) && (ctl & 0x10) && !ui_stays[y * VIDEO_LINE_MAX + x]) /* covered */
            ui_placed[y * VIDEO_LINE_MAX + x] = to_rgba(o->placed[x] & 0x7FFF);
        if (!pass && !side && !margin_kept && (side_col(wx) || side_col(vx))) { /* what the screen shows of each BG (repeat_bgs) */
            /* A layer shown through a window alone is an effect's shape, not the room's picture (#135: the tech
             * tutorial's yellow line, BG0 inside WIN0, at the sides took the room's one colour away and the void beside
             * the screen went black; and seen there, the void was stale for a frame as the game put BG0 back on its map). */
            int window_only = layer[0] < 4 && (win0 || win1 || winobj) && !(winout >> layer[0] & 1);
            if (layer[0] < 4 && !window_only) acc->shown |= (uint8_t)(1 << layer[0]);
            if (layer[1] < 4 && blended) acc->shown |= (uint8_t)(1 << layer[1]);
            if (side_col(wx) && !beyond && !gap && layer[0] != 4 && !window_only) {
                if (!acc->void_now) acc->void_col = dst[x];
                acc->void_now |= (uint8_t)(1 | (dst[x] != acc->void_col) << 1);
            }
        }
        if (pass && e->sel_shift) shifted_sprite[y * VIDEO_LINE_MAX + x] = (uint8_t)sprite_shows;
        /* Beyond the room with no layer repeating, the void (void_col) but where a BG of its own is on top. A
         * one-tile overlay blended over the room (the Mammon Machine's glow over its hall) tints the room alone,
         * the margins black; on a text box's lines the margins show it as the frame started (under). */
        int solid = layer[0] < 4 && ((layer[0] < 2 && src[layer[0]] == under[layer[0]] ? e->frame_solid : e->solid_bgs) >> layer[0] & 1);
        int tint = solid && (ctl & 0x20) && first && effect == 1;
        int cut = beyond && !e->repeat_bgs && !(layer[0] < 4 && ((own_bgs | e->radial_bgs) >> layer[0] & 1) && !tint);
        if (cut) dst[x] = pass ? 0 : e->void_col;
        else if (gap && !pass) dst[x] = e->void_col;
        /* The still layer: a pixel of a still BG or the backdrop on top, not blended with a layer that slides. */
        int to_still = !pass && e->still_bgs && !cut && still_layer(e, layer[0]) &&
                       (!blended || still_layer(e, layer[1]));
        if (to_still) still_frame[FROW(e, y) + x] = dst[x], dst[x] = 0;
        if (cloud && !cut) /* the cloud with its share as alpha */
            still_frame[FROW(e, y) + x] = (to_rgba(src[0][x] & 0x7FFF) & 0xFFFFFFu) |
                                          (uint32_t)((bldcnt & 1) && effect == 1 ? eva * 255 / 16 : 255) << 24;
        if (hd) {
            const HdLine *h = layer[0] == 4 ? &o->hd : layer[0] < 4 && src[layer[0]] == bgline[layer[0]] ? &bghd[layer[0]] : NULL;
            uint32_t s = h && (dst[x] || to_still) && !cut ? h->src[x] : 0;
            uint16_t below = found > 1 ? col[1] : backdrop;
            /* What shows there without the top layer: the second blended with the third as the screen blends
             * them (a translucent cloud over the world map, under a place name: its letters' clear texels showed
             * the cloud's own colour, a box round each letter as the cloud went by). */
            if (found > 1 && layer[1] < 4 && (ctl & 0x20) && effect == 1 && (bldcnt >> layer[1] & 1) &&
                (bldcnt >> (8 + layer[2]) & 1))
                below = blend(col[1], col[2], eva, evb);
            /* Under a sprite: the sprite it covers, when that one is in front of the layer below (a text sprite
             * on a panel sprite). */
            if (layer[0] == 4 && (o->under[x] & OPAQUE) && (layer[1] > 3 || o->under_prio[x] <= pr[layer[1]]))
                below = o->under[x] & 0x7FFF;
            VideoHd r = s ? (VideoHd){s, h->pal[x], (uint8_t)weight, added, below} : (VideoHd){0};
            if (ui_top) hd[x] = o->hd.src[x] ? (VideoHd){o->hd.src[x], o->hd.pal[x], 16, 0, 0} : (VideoHd){0};
            else if (to_still) hd_still[FROW(e, y) + x] = r, hd[x] = (VideoHd){0};
            else hd[x] = r;
            if (cloud && !cut) {
                uint32_t cs = src[0] == bgline[0] ? bghd[0].src[x] : 0;
                hd_still[FROW(e, y) + x] = cs ? (VideoHd){cs, bghd[0].pal[x], 16, 0, 0} : (VideoHd){0};
            }
        }
    }
}

/* ---- mixing a line's plain columns ----
 * mix_strip decides everything a pixel at a time (some 350 instructions each), which most lines do not need: no HD art,
 * no effect carried beyond the screen, no layer of its own. mix_plain does those a layer at a time from the back over
 * whole runs of columns, without a branch, so the compiler makes it vector code (NEON: 8 pixels at once). It draws just
 * what mix_strip does (EGG_RENDER_CHECK compares both with the reference). */
/* The buffer columns *x0..*x1-1 of those asked for that mix_plain may draw; 0: none. The screen's side columns, whose
 * layers are noted for the margins (MixAcc), stay with mix_strip, as do the margins. */
static int mix_plain_range(const MixCtx *c, int *x0, int *x1) {
    const Engine *e = c->e;
    if (c->pass || c->hd || c->is3d || c->y < 0 || c->y >= SCREEN_H || e->ring || c->ray_row || e->clouds || e->still_bgs || e->view_x) return 0;
    if ((c->win0 || c->win1) && ((e->radial_bgs && win_ext_on) || e->zoom_bgs)) return 0;
    if (e->track_top && e->panel_ui) return 0;
    int wide = SDL_GetAtomicInt(&wide_margin) || SDL_GetAtomicInt(&zoom_rows) || render_check; /* else no margins to come either */
    int side = c->line_side || c->margin_kept || !wide ? 0 : SIDE_COLS;
    int a = c->m + side, b = c->m + SCREEN_W - side;
    if (e->room_clip) {
        if (e->rows && (c->y < e->room_y0 || c->y >= e->room_y1)) return 0;
        a = SDL_max(a, e->room_x0 + c->m), b = SDL_min(b, e->room_x1 + c->m);
    }
    *x0 = SDL_max(*x0, a), *x1 = SDL_min(*x1, b);
    return *x1 - *x0 >= 16;
}

/* Fills ctl[0..n-1] (screen columns from first) where column x is in the window with positions h (in_window). */
static void plain_window(uint8_t *ctl, int first, int n, uint16_t h, const int16_t *ext, uint8_t v) {
    int a = h >> 8, b = ext && (h & 0xFF) == 0xFF ? SCREEN_W : h & 0xFF;
    if (a <= b) {
        int from = SDL_max(a, first), to = SDL_min(b, first + n);
        if (from < to) memset(ctl + from - first, v, (size_t)(to - from));
        return;
    }
    if (b > first) memset(ctl, v, (size_t)SDL_min(b - first, n));
    if (a < first + n) {
        int from = SDL_max(a, first);
        memset(ctl + from - first, v, (size_t)(first + n - from));
    }
}

/* a * ea + b * eb in sixteenths by channel, as blend(), over n pixels where on is all ones. */
static inline void plain_blend(uint16_t *restrict res, const uint16_t *restrict a, const uint16_t *restrict b, const uint16_t *restrict ea,
                               const uint16_t *restrict eb, const uint16_t *restrict on, int n) {
    for (int i = 0; i < n; i++) {
        uint16_t r = (uint16_t)(((a[i] & 31) * ea[i] + (b[i] & 31) * eb[i]) >> 4);
        uint16_t g = (uint16_t)((((a[i] >> 5) & 31) * ea[i] + ((b[i] >> 5) & 31) * eb[i]) >> 4);
        uint16_t l = (uint16_t)((((a[i] >> 10) & 31) * ea[i] + ((b[i] >> 10) & 31) * eb[i]) >> 4);
        r = r > 31 ? 31 : r, g = g > 31 ? 31 : g, l = l > 31 ? 31 : l;
        uint16_t v = (uint16_t)(r | g << 5 | l << 10);
        res[i] = (uint16_t)((v & on[i]) | (res[i] & (uint16_t)~on[i]));
    }
}

static void mix_plain(const MixCtx *c, MixAcc *acc, int x0, int x1) {
    enum { N = SCREEN_W };
    Engine *e = c->e;
    const ObjLine *o = c->o;
    int n = x1 - x0, first = x0 - c->m, side = c->line_side, y = c->y;
    uint16_t top[N], sec[N], top_l[N], sec_l[N], ctl[N], res[N]; /* the top two layers' colours, and each as a bit */
    for (int i = 0; i < n; i++) top[i] = sec[i] = c->backdrop, top_l[i] = sec_l[i] = 1u << 5;
    int windows = c->win0 || c->win1 || c->winobj;
    if (windows) {
        uint8_t w[N];
        memset(w, c->winout & 0x3F, (size_t)n);
        if (c->winobj) {
            const uint8_t *in = o->win + x0;
            uint8_t v = (uint8_t)((c->winout >> 8) & 0x3F);
            for (int i = 0; i < n; i++) {
                uint8_t on = (uint8_t)(0 - (in[i] & 1));
                w[i] = (uint8_t)((v & on) | (w[i] & (uint8_t)~on));
            }
        }
        if (c->in_w1y) plain_window(w, first, n, c->w1h, c->ext1, (uint8_t)((c->winin >> 8) & 0x3F));
        if (c->in_w0y) plain_window(w, first, n, c->w0h, c->ext0, (uint8_t)(c->winin & 0x3F));
        for (int i = 0; i < n; i++) ctl[i] = w[i];
    } else {
        for (int i = 0; i < n; i++) ctl[i] = 0x3F;
    }
    const uint16_t *restrict oc = o->color + x0;
    const uint8_t *restrict op = o->prio + x0, *restrict oa = o->alpha + x0;
    int obj_prios = 0, semi = 0; /* the priorities of the line's sprite pixels; one of them translucent */
    if (c->objs) {
        uint8_t in = 0, translucent = 0;
        for (int i = 0; i < n; i++) {
            uint8_t there = (uint8_t)(0 - (oc[i] >> 15));
            in |= there & (uint8_t)(1u << (op[i] & 3)), translucent |= there & (uint8_t)~oa[i];
        }
        obj_prios = in, semi = translucent != 0;
    }
    const uint8_t *ord = c->order[side][0], *ord_p = c->order_prio[side][0];
    for (int p = 3, k = c->orders[side][0] - 1; p >= 0; p--) { /* from the back: a priority's BGs, the last first, then its sprites */
        for (; k >= 0 && ord_p[k] == p; k--) {
            const uint16_t *restrict in = c->src[ord[k]] + x0;
            uint16_t bit = (uint16_t)(1u << ord[k]);
            for (int i = 0; i < n; i++) {
                uint16_t on = (uint16_t)(0 - ((in[i] >> 15) & (uint16_t)((ctl[i] & bit) != 0))), off = (uint16_t)~on;
                sec[i] = (uint16_t)((top[i] & on) | (sec[i] & off)), sec_l[i] = (uint16_t)((top_l[i] & on) | (sec_l[i] & off));
                top[i] = (uint16_t)((in[i] & 0x7FFF & on) | (top[i] & off)), top_l[i] = (uint16_t)((bit & on) | (top_l[i] & off));
            }
        }
        if (!(obj_prios >> p & 1)) continue;
        for (int i = 0; i < n; i++) {
            uint16_t on = (uint16_t)(0 - ((oc[i] >> 15) & (uint16_t)(op[i] == p) & ((ctl[i] >> 4) & 1))), off = (uint16_t)~on;
            sec[i] = (uint16_t)((top[i] & on) | (sec[i] & off)), sec_l[i] = (uint16_t)((top_l[i] & on) | (sec_l[i] & off));
            top[i] = (uint16_t)((oc[i] & 0x7FFF & on) | (top[i] & off)), top_l[i] = (uint16_t)((16u & on) | (top_l[i] & off));
        }
    }
    memcpy(res, top, (size_t)n * sizeof *res);
    uint16_t bldcnt = c->bld[side][0], firsts = bldcnt & 0x3F, seconds = (bldcnt >> 8) & 0x3F;
    int effect = c->effects[side], eva = c->evas[side], evb = c->evbs[side], evy = c->evy;
    if ((effect && firsts) || (semi && seconds)) {
        uint16_t on[N], ea[N], eb[N];
        if (effect == 1) {
            for (int i = 0; i < n; i++) {
                ea[i] = (uint16_t)eva, eb[i] = (uint16_t)evb;
                on[i] = (uint16_t)(0 - (uint16_t)(((ctl[i] & 0x20) != 0) & ((top_l[i] & firsts) != 0) & ((sec_l[i] & seconds) != 0)));
            }
        } else {
            memset(on, 0, sizeof on), memset(ea, 0, sizeof ea), memset(eb, 0, sizeof eb);
            for (int i = 0; effect && i < n; i++) {
                uint16_t lit = (uint16_t)(0 - (uint16_t)(((ctl[i] & 0x20) != 0) & ((top_l[i] & firsts) != 0))), v = top[i];
                uint16_t r = v & 31, g = (v >> 5) & 31, l = (v >> 10) & 31, to = effect == 2 ? 31 : 0;
                r = effect == 2 ? (uint16_t)(r + (((to - r) * evy) >> 4)) : (uint16_t)(r - ((r * evy) >> 4));
                g = effect == 2 ? (uint16_t)(g + (((to - g) * evy) >> 4)) : (uint16_t)(g - ((g * evy) >> 4));
                l = effect == 2 ? (uint16_t)(l + (((to - l) * evy) >> 4)) : (uint16_t)(l - ((l * evy) >> 4));
                res[i] = (uint16_t)(((r | g << 5 | l << 10) & lit) | (v & (uint16_t)~lit));
            }
        }
        if (semi) { /* translucent sprites blend with a second target whatever the effect */
            for (int i = 0; i < n; i++) {
                uint16_t t = (uint16_t)(0 - (uint16_t)((top_l[i] == 16) & (oa[i] != 0xFF) & ((sec_l[i] & seconds) != 0))), keep = (uint16_t)~t;
                uint16_t own = oa[i], a = own == 0xFE ? (uint16_t)eva : own, b = own == 0xFE ? (uint16_t)evb : (uint16_t)(16 - own);
                on[i] |= t, ea[i] = (uint16_t)((a & t) | (ea[i] & keep)), eb[i] = (uint16_t)((b & t) | (eb[i] & keep));
            }
        }
        if (effect == 1 || semi) plain_blend(res, top, sec, ea, eb, on, n);
    }
    uint32_t *restrict dst = c->dst + x0;
    for (int i = 0; i < n; i++) dst[i] = to_rgba(res[i]);
    if (c->edge && !e->repeat_bgs) /* the edges' columns with nothing on them, over a black backdrop (edge_gap) */
        for (int i = 0; i < n; i++) if (c->edge[x0 + i] && top_l[i] == 32 && !(top[i] & 0x7FFF)) dst[i] = e->void_col;
    if (e->track_top) {
        uint16_t layer[N], under[N]; /* the layers' numbers, from their bits */
        uint16_t *restrict color = &bottom_top.color[y][first], *restrict under_color = &bottom_top.under_color[y][first];
        uint8_t *restrict layer_out = &bottom_top.layer[y][first], *restrict under_out = &bottom_top.under_layer[y][first];
        for (int i = 0; i < n; i++) {
            uint16_t sprite = (uint16_t)(0 - ((top_l[i] >> 4) & 1)), other = (uint16_t)~sprite; /* a sprite: what is under it */
            under[i] = (uint16_t)((sec_l[i] & sprite) | (top_l[i] & other));
            color[i] = top[i] & 0x7FFF, under_color[i] = (uint16_t)(((sec[i] & sprite) | (top[i] & other)) & 0x7FFF);
        }
        for (int i = 0; i < n; i++) {
            uint16_t t = top_l[i], u = under[i];
            layer[i] = (uint16_t)((t >> 1 & 1) + (t >> 2 & 1) * 2 + (t >> 3 & 1) * 3 + (t >> 4 & 1) * 4 + (t >> 5 & 1) * 5);
            under[i] = (uint16_t)((u >> 1 & 1) + (u >> 2 & 1) * 2 + (u >> 3 & 1) * 3 + (u >> 4 & 1) * 4 + (u >> 5 & 1) * 5);
        }
        for (int i = 0; i < n; i++) layer_out[i] = (uint8_t)layer[i], under_out[i] = (uint8_t)under[i];
        int from = SDL_max(first, SS_MAP_X), to = SDL_min(first + n, SS_MAP_X + SS_MAP_W);
        if (y >= SS_MAP_Y && y < SS_MAP_Y + SS_MAP_H) {
            int seen = 0;
            for (int x = from; x < to; x++) {
                int sprite = top_l[x - first] == 16;
                marker_now[y][x] = sprite ? (uint16_t)(top[x - first] | OPAQUE) : 0;
                seen |= sprite;
            }
            acc->marker_seen |= seen;
        }
    }
}

static void render_engine_line(Engine *e, int y, uint32_t *out) {
    uint32_t dispcnt = reg32(e, 0);
    int m = e->margin, width = SCREEN_W + 2 * m;
    int on_screen = y >= 0 && y < SCREEN_H, ly = row_line(e, y); /* the line it is drawn as (its registers) */
    int by = e->band_rows && !e->ring && !e->rays ? ly : y; /* and whose BG rows, for the BGs not the room's (own_bgs: the effect's map) */
    /* Where a window goes on beyond the screen (window_beyond), the effect's map goes on as its nearest line: its own
     * rows there hold less of it (the orb's red, a smaller disc above line 0, showed a narrower cap inside the dome). */
    int beyond_end = e->band_rows ? -1 : y < beyond_first && beyond_on[0] ? 0 : y > beyond_last && beyond_on[1] ? 1 : -1;
    if (beyond_end >= 0) by = ly;
    /* The line whose windows it has: the view's shift at a room's end moves the picture, and the windows the game
     * placed on it with it, as for the columns (vx below). Shifted, the row's registers are another line's: its
     * window spans are then the HDMA table's for that line (the portal a monster of the Arena of the Ages comes back
     * through: a WIN0 disc showing only its swirl's sprites, 24 rows over them at the room's top end). */
    int vy = y + e->view_y, wy = e->view_y ? row_line(e, vy) : ly;
    /* A BG's HDMA period (line_period) is its scroll's, not the windows': a row beyond the screen has the windows of
     * the screen's nearest line. Lavos's beams over the floating islands (BG1 shown in WIN0, BG2's HDMA period 128
     * lines): the rows above the screen, taken as lines 100-127, fell outside a beam ending at line 120, a gap over the
     * screen's top, and inside one coming down from line 10, a piece of it at the view's top, cut off from it. */
    if (e->line_period) wy = SDL_clamp(vy, 0, SCREEN_H - 1);
    int shifted = wy != ly && win_ext_on;
    if (e->track_top && y == SS_MAP_Y) {
        /* The marker as it last was belongs to its map: entering a house, the world map's pins and marker are gone
         * from the room's map, which the game shows a few frames without sprites. Read at the panel's first line,
         * the map as this frame shows it (the game writes it during VBlank, after the frame's start). For a frame or
         * two the new map still has the old one's sprites (the pins, on the room's map, black): those are not held. */
        uint32_t map = panel_map(e, dispcnt);
        if (map != marker_map) {
            memcpy(marker_left, marker_held, sizeof marker_left);
            memset(marker_held, 0, sizeof marker_held);
            marker_map = map;
        }
    }
    if (on_screen) for (int i = 0; i < 2; i++) if (e->ref_reload[i]) reload_ref(e, i);
    VideoHd *hd_row = hd_on ? &hd_frame[e->id][FROW(e, y)] : NULL;
    if (hd_row) memset(hd_row, 0, (size_t)width * sizeof *hd_row);

    int disp_mode = (dispcnt >> 16) & (e->id ? 1 : 3);
    if (disp_mode == 0 || (dispcnt & 0x80)) {
        for (int x = 0; x < width; x++) out[x] = 0xFFFFFFFFu;
        goto advance;
    }
    if (disp_mode == 2) { /* VRAM display: LCDC bank as a 15-bit bitmap */
        uint8_t **bank = &lcdc[((dispcnt >> 18) & 3) * 8];
        for (int x = 0; x < width; x++) {
            int sx = x - m;
            out[x] = sx < 0 || sx >= SCREEN_W ? 0xFF000000u : to_rgba(vr16(bank, 0x1FFFF, ((uint32_t)ly * 256 + sx) * 2));
        }
        goto advance;
    }
    if (disp_mode == 3) {
        for (int x = 0; x < width; x++) out[x] = 0xFF000000u; /* main memory display: not emulated */
        goto advance;
    }

    {
        /* By engine: the two draw their lines at once (video_render_line). */
        static uint16_t bgline_by[2][4][VIDEO_LINE_MAX];
        static HdLine bghd_by[2][4];
        static ObjLine ol_by[2][3];
        uint16_t (*bgline)[VIDEO_LINE_MAX] = bgline_by[e->id];
        HdLine *bghd = bghd_by[e->id];
        ObjLine *ol = &ol_by[e->id][0], *ol_all = &ol_by[e->id][1]; /* ol_all: with the party, for the party layer (or the shifted picture) */
        ObjLine *ol_ui = &ol_by[e->id][2];                          /* with the sprites in screen coordinates (zoom out) */
        for (int bg = 0; bg < 4; bg++) {
            memset(bgline[bg], 0, (size_t)width * sizeof *bgline[bg]);
            if (hd_on) memset(bghd[bg].src, 0, (size_t)width * sizeof *bghd[bg].src), memset(bghd[bg].pal, 0, (size_t)width);
        }
        objline_clear(ol, width);
        uint32_t mode = dispcnt & 7;
        int enabled[4] = {0};
        /* The 3D layer (engine A BG0 in 3D mode): its line in the buffer's columns, scrolled by BG0HOFS, and each
         * pixel's alpha; for the age selector's shifted picture (sel_shift), also drawn with its ring. */
        static uint16_t line3d_by[2][2][VIDEO_LINE_MAX];
        static uint8_t alpha3d_by[2][2][VIDEO_LINE_MAX];
        uint16_t (*line3d)[VIDEO_LINE_MAX] = line3d_by[e->id];
        uint8_t (*alpha3d)[VIDEO_LINE_MAX] = alpha3d_by[e->id];
        int is3d = e->id == 0 && (dispcnt & 0x108) == 0x108 && mode != 6;
        if (is3d) {
            const uint32_t *g = gx_line(ly);
            int hofs = reg16(e, 0x10) & 0x1FF;
            for (int k = 0; k < 1 + (e->sel_shift != 0); k++) {
                for (int x = 0; x < width; x++) {
                    int sx = (x - m + hofs + (k ? e->sel_shift : 0)) & 0x1FF;
                    uint32_t p = g && sx < SCREEN_W ? g[sx] : 0;
                    line3d[k][x] = p ? (uint16_t)((p & 0x7FFF) | OPAQUE) : 0;
                    alpha3d[k][x] = (uint8_t)((p >> 16) & 31);
                }
            }
        }
        /* Widescreen, beyond the room (room_clip): BGs that are not the room's (its rings are 512x256 text maps, a
         * box's 256 wide), such as a battle effect on a 512x512 map (BG0's bubbles in an enemy's Rainbow Storm over
         * the starry one-screen room), or one the HDMA scrolls line by line (hdma_bgs: the rippling BG0 in Magus's
         * portal), go on as drawn. */
        int own_bgs = 0, row[4] = {y, y, y, y}; /* by BG, the row it is drawn from */
        int texted = 0; /* the text BGs drawn by bg_text_steps (columns now, the rest after bg_batch_run) */
        for (int bg = 0; bg < 4; bg++) {
            if (!(dispcnt & (0x100u << bg))) continue;
            if (bg == 0 && e->id == 0 && (dispcnt & 8)) continue; /* 3D layer: not rendered yet */
            enabled[bg] = 1;
            int affine = (bg == 3 && mode >= 1 && mode <= 5) || (bg == 2 && (mode == 2 || mode == 4 || mode == 5));
            if (affine || (reg16(e, 0x08 + 2 * bg) & 0xC000) == 0xC000 || (e->hdma_bgs >> bg & 1) || (e->wide_bgs >> bg & 1))
                own_bgs |= 1 << bg;
            e->solid_bgs = (uint8_t)(e->solid_bgs & ~(1u << bg));
            e->half_rows[bg] = (uint8_t)(e->rows && !affine ? half_256(e, bg, dispcnt) : 0);
            /* A 512-wide map's tile is the room's (its sky): the room's ends clip it, as the rest of the room. */
            if (m && !affine && solid_256(e, bg, dispcnt)) {
                e->solid_bgs |= (uint8_t)(1u << bg);
                if (!(reg16(e, 0x08 + 2 * bg) & 0x4000)) own_bgs |= 1 << bg;
            }
            row[bg] = (own_bgs >> bg & 1) ? by : y;
            /* A map whose rows repeat (a pattern tiled down it: the pillars of a triple tech) goes on there as its
             * pattern does, from the line the window goes on from: repeating that line, the pillars' tops were
             * streaks. */
            /* Shifted with the view at a room's end, the map's row is the game's line the row shows (gy), as for the
             * windows: tested at the screen's row, a triple tech's pyramid, the view 16 rows down in Lavos's room,
             * showed its map's empty rows under its last line (145) down to line 161, cut flat above the panel. */
            int p = e->tile_rows[bg] * 8, dy = (reg16(e, 0x08 + 2 * bg) & 0x4000) && (e->view_bgs >> bg & 1) ? e->bg_dy[bg] : 0, gy = y + dy;
            int bend = e->band_rows ? -1 : gy < beyond_first && beyond_on[0] ? 0 : gy > beyond_last && beyond_on[1] ? 1 : -1;
            if (bend >= 0 && (own_bgs >> bg & 1) && p)
                row[bg] = bend ? y - (gy - beyond_last + p - 1) / p * p : y + (beyond_first - gy + p - 1) / p * p;
            if (mode == 6 && e->id == 0) {
                if (bg == 2) bg_affine(e, 2, dispcnt, 1, bgline[2]);
                else if (bg != 0) enabled[bg] = 0;
                continue;
            }
            if (affine) PROF(PROF_BG, bg_affine(e, bg, dispcnt, 0, bgline[bg]));
            else {
                bg_batches[e->id].on = 1;
                PROF(PROF_BG, bg_text_steps(e, bg, row[bg], dispcnt, bgline[bg], hd_on ? &bghd[bg] : NULL, BG_COLS));
                bg_batches[e->id].on = 0;
                texted |= 1 << bg;
            }
        }
        PROF(PROF_BG, bg_batch_run(e)); /* the text BGs' columns, in one hand-off; then what reads them */
        for (int bg = 0; bg < 4; bg++)
            if (texted >> bg & 1) PROF(PROF_BG, bg_text_steps(e, bg, row[bg], dispcnt, bgline[bg], hd_on ? &bghd[bg] : NULL, BG_REST));
        for (int bg = 0; bg < 4; bg++) if (enabled[bg] && m) fill_bg(e, bg, y, row[bg], dispcnt, bgline[bg]);
        /* Camera smoothing: the text box stays still while the field slides. On its lines (BG0/BG1 switched to
         * one-screen maps, margin_bg) the box's pixels go to the party layer, and the slid picture shows the room
         * under the box (the layers as the frame started, as in the margins). */
        static uint16_t under_by[2][2][VIDEO_LINE_MAX];
        uint16_t (*under)[VIDEO_LINE_MAX] = under_by[e->id];
        int box = 0;
        if (on_screen && y < e->box_top && ((enabled[0] && box_bg(e, 0)) || (enabled[1] && box_bg(e, 1)))) e->box_top = y;
        if (on_screen && e->margin && !e->sel_shift && y == top_box_now && ((enabled[0] && box_bg(e, 0)) || (enabled[1] && box_bg(e, 1)))) top_box_now = y + 1;
        for (int bg = 0; bg < 2; bg++) {
            if (!(e->sliding || e->rows) || !enabled[bg] || !margin_bg(e, bg)) continue;
            const uint16_t *f = e->frame_bg[bg], *scroll = room_scroll(e, bg, y);
            memset(under[bg], 0, (size_t)width * sizeof *under[bg]);
            int uy = (e->frame_solid >> bg & 1) && !on_screen ? y & 7 : y; /* a one-tile overlay: as bg_text has it */
            /* A picture scaled to the view (bg_zoomed) scaled there too: drawn as the DS has it, the eclipse's moon (BG0)
             * hung below the text box after Crono's return (#131). */
            if (frame_shown(e, bg) && (e->zoom_bgs >> bg & 1)) bg_zoomed(e, bg, y, dispcnt, f[0], scroll[0], scroll[1], under[bg], NULL);
            else if (frame_shown(e, bg)) bg_text_cols(e, bg, uy, dispcnt, f[0], scroll[0], scroll[1], 0, SCREEN_W, under[bg], NULL);
            box |= 1 << bg;
        }
        /* The room's edges, beside the room on the screen's columns too where the box's BGs show the room (under). */
        /* A box's BG kept as the frame started is a one-tile overlay there (frame_solid: the blue of the pendant's glow
         * over the Zeal palace's Mammon Machine room, BG0) as on the room's lines: not hidden beside the room. */
        int margin_bgs = (margin_bg(e, 0) ? 1 : 0) | (margin_bg(e, 1) ? 2 : 0);
        if (m) steam_line(e, y, dispcnt, bgline, bghd, enabled, e->repeat_bgs | e->drift_bgs | own_bgs | e->solid_bgs | e->radial_bgs | e->radial_kept | e->overlay_bgs | e->zoom_bgs | pictures_behind(e) | (margin_bgs & e->frame_solid), under, box);
        if (enabled[1]) grate_line(e, y, bgline[1], hd_on ? &bghd[1] : NULL);
        for (int bg = 0; bg < 2; bg++) { /* the margins: the layer's own line there, the frame's layer with the room's edges on it */
            if (!(box >> bg & 1)) continue;
            memcpy(under[bg], bgline[bg], (size_t)m * sizeof *under[bg]);
            memcpy(under[bg] + m + SCREEN_W, bgline[bg] + m + SCREEN_W, (size_t)m * sizeof *under[bg]);
        }
        if (box && !e->party && !e->rows) { /* the party layer starts here: the lines above have nothing on it */
            memset(party_frame, 0, (size_t)y * VIDEO_LINE_MAX * sizeof *party_frame);
            if (hd_on) memset(hd_party, 0, (size_t)y * VIDEO_LINE_MAX * sizeof *hd_party);
            e->party = 1;
        }
        int objs = (dispcnt & 0x1000) != 0;
        if (objs || (dispcnt & 0x8000)) PROF(PROF_OBJS, render_objs(e, y, dispcnt, ol, e->party, 0, 1));
        if (e->obj_stretch) stretch_objs(e, ol);
        if (e->party) {
            objline_clear(ol_all, width);
            if (objs || (dispcnt & 0x8000)) PROF(PROF_OBJS, render_objs(e, y, dispcnt, ol_all, 0, 0, 1));
        }
        if (e->sel_shift) {
            objline_clear(ol_all, width);
            if (objs || (dispcnt & 0x8000)) PROF(PROF_OBJS, render_objs(e, y, dispcnt, ol_all, 0, e->sel_shift, 1));
        }
        /* Zoom out: this line has the text box or a sprite in screen coordinates, for the UI layer. */
        int ui_line = 0;
        if (e->rows && on_screen) {
            objline_clear(ol_ui, width);
            if (objs || (dispcnt & 0x8000)) PROF(PROF_OBJS, render_objs(e, y, dispcnt, ol_ui, 0, 0, 0));
            ui_line = box || memchr(ol_ui->ui, 1, (size_t)width) || memchr(ol_ui->ui, 2, (size_t)width);
            if (e->clouds) /* a sprite in front of the world map's clouds (a place name): drawn over them, in the UI layer */
                for (int x = 0; x < width && !ui_line; x++)
                    ui_line = (ol_ui->color[x] & OPAQUE) && ol_ui->prio[x] <= (reg16(e, 0x08) & 3);
        }

        /* [0]: the screen's columns, [1]: the margins (as the frame started for layers margin_bg keeps). */
        int prio[2][4], margin_kept = 0;
        for (int bg = 0; bg < 4; bg++) {
            prio[0][bg] = prio[1][bg] = reg16(e, 0x08 + 2 * bg) & 3;
            if (margin_bg(e, bg)) prio[1][bg] = e->frame_bg[bg][0] & 3, margin_kept = 1;
        }
        uint16_t bld[2][2] = {{reg16(e, 0x50), reg16(e, 0x52)}, {reg16(e, 0x50), reg16(e, 0x52)}};
        /* The room's blending as this frame's first line has it, not as the frame was set up in VBlank: the Sun
         * Shrine's flash (BLDCNT brighten) is set or cleared at line 126, two lines above the box, then line 0 has
         * the new one; beside the box the margins took the old one, white under the room's normal lines or the other
         * way round. */
        if (y <= 0 && !margin_kept) e->frame_bld[0] = bld[0][0], e->frame_bld[1] = bld[0][1];
        if (ws_sun_shrine() && !margin_kept) for (int k = 0; k < 2; k++) bld[k][0] = e->frame_bld[0], bld[k][1] = e->frame_bld[1]; /* its lines 126 and 127 too (ws_sun_shrine) */
        if (margin_kept) bld[1][0] = e->frame_bld[0], bld[1][1] = e->frame_bld[1];
        uint16_t line_bld[2][2]; /* the line's own, for the passes after the picture's (the room's under the box) */
        memcpy(line_bld, bld, sizeof bld);
        int evy = reg16(e, 0x54) & 31;
        if (evy > 16) evy = 16;
        uint16_t backdrop = pal16(e->pal);
        int win0 = dispcnt & 0x2000, win1 = dispcnt & 0x4000, winobj = dispcnt & 0x8000;
        uint16_t winin = reg16(e, 0x48), winout = reg16(e, 0x4A);
        uint16_t w0h = reg16(e, 0x40), w1h = reg16(e, 0x42), w0v = reg16(e, 0x44), w1v = reg16(e, 0x46);
        if (shifted || (win_ext_on && wy >= 0 && wy < SCREEN_H && win_under_menu[wy])) w0h = (uint16_t)win_lines[wy], w1h = (uint16_t)(win_lines[wy] >> 16);
        int in_w0y = win0 && in_win_v(wy, w0v), in_w1y = win1 && in_win_v(wy, w1v);
        int ext = m && win_ext_on && win_lines[wy] == ((uint32_t)w1h << 16 | w0h); /* the line as the table has it */
        const int16_t *ext0 = ext ? win_ext[wy][0] : NULL, *ext1 = ext ? win_ext[wy][1] : NULL;
        /* Beyond the screen: the windows' shapes carried on (window_beyond), by the line the row has its windows from
         * (vy: shifted with the view at a room's end, the orb's 8 rows above the screen were its lines 0-7, and taken
         * from beyond, its top was dented). */
        int bend = vy < beyond_first ? 0 : vy > beyond_last ? 1 : -1, brow = bend ? vy - beyond_last - 1 : beyond_first - 1 - vy;
        if (bend >= 0 && beyond_on[bend] && brow < EDGE_ROWS && !e->band_rows) {
            for (int w = 0; w < 2; w++) {
                if (!(beyond_on[bend] >> w & 1)) continue;
                const int16_t *sp = beyond[bend][brow][w];
                uint16_t h = sp[0] >= sp[1] ? 0 : (uint16_t)(SDL_clamp(sp[0], 0, SCREEN_W - 1) << 8 | (sp[1] >= SCREEN_W ? 0xFF : SDL_clamp(sp[1], 0, SCREEN_W - 1)));
                if (w) w1h = h, ext1 = sp; else w0h = h, ext0 = sp;
            }
            if (!ext0) ext0 = win_ext[wy][0];
            if (!ext1) ext1 = win_ext[wy][1];
            ext = 1;
        }
        /* The Black Omen's scene: WIN0, columns 8 to 247 there, hides the picture's swaying sides, which go on here. */
        static const int16_t omen_ext[2] = {-VIDEO_MARGIN_MAX, SCREEN_W + VIDEO_MARGIN_MAX};
        if (e->omen) w0h = 0x00FF, ext0 = omen_ext;
        /* A ring (effect_rows): its windows from its circles in the margins and on the rows beyond its band. */
        int ring_sp[2][2], ring_n = e->ring ? ring_spans(e, vy, ring_sp) : 0;
        int ring_row = e->ring && (vy < e->band_top || vy >= e->band_top + e->band_rows);
        float ray_sp[2][2] = {{0, 0}, {0, 0}}; /* rays: the windows' spans on a row beyond their lines */
        int ray_row = e->rays && (vy < e->band_top || vy >= e->band_top + e->band_rows);
        for (int w = 0; w < 2 && ray_row; w++) {
            if (!(e->rays >> w & 1)) continue;
            int part = vy < e->band_top ? ray_first_part[w] : ray_last_part[w];
            ray_span(&ray_a[w], &ray_b[w], part, vy, &ray_sp[w][0], &ray_sp[w][1]);
            /* Between the edges, past where they meet, the game drawing the window on the band's side of that point
             * alone: the wedge closed there (a triple tech's pyramid, a face narrowing to its point above line 145,
             * opened again under it as a second wedge, apart from it). Rays crossing at their centre go on. */
            float ddx = ray_a[w].dx - ray_b[w].dx;
            if (!part && SDL_fabsf(ddx) > 1e-4f) {
                int yc = (int)SDL_floorf(-(ray_a[w].x0 - ray_b[w].x0) / ddx), dir = vy > yc ? 1 : -1, near = 0, far = 0, xs[2];
                for (int i = 1; i <= 4; i++) {
                    int yn = yc - dir * i, yf = yc + dir * i;
                    near |= yn >= 0 && yn < SCREEN_H && win_span(yn, w, &xs[0], &xs[1]) > 0;
                    far |= yf >= 0 && yf < SCREEN_H && win_span(yf, w, &xs[0], &xs[1]) > 0;
                }
                if (yc > -SCREEN_H && yc < 2 * SCREEN_H && (vy - yc) * (vy < e->band_top ? -1 : 1) > 0 && near && !far)
                    ray_sp[w][0] = ray_sp[w][1] = 0;
            }
        }

        /* Pass 0: the picture (without the party when it has its own layer); pass 1: the shifted picture of the
         * age selector (sel_shift), or the party layer, the party's
         * pixels where a party sprite ends up on top or blended under a translucent layer on top (the darkness
         * overlay of dark rooms, BG0 at priority 0), else transparent (scenery in front of it still covers it);
         * pass 2: the UI layer of the zoom out, the text box and the sprites in screen coordinates. */
        uint64_t mix_t = render_profile ? SDL_GetPerformanceCounter() : 0;
        for (int pass = 0; pass < 3; pass++) {
        if (pass == 1 && !e->party && !e->sel_shift) continue;
        if (pass == 2 && !ui_line) continue;
        /* Under the text box, the room's windows as the frame started too: Lavos's room (location 0x1a7) hides BG0's
         * glow outside an empty WIN0, which the box's lines turn off; shown and blended there, it lit a band over
         * Lavos's top. */
        if (!pass && box) {
            const uint16_t *fw = e->frame_win;
            win0 = fw[0] & 0x2000, win1 = fw[0] & 0x4000, winobj = fw[0] & 0x8000;
            winin = fw[1], winout = fw[2], w0h = fw[3], w1h = fw[4], w0v = fw[5], w1v = fw[6];
            /* The room's own on its lines under the box: the windows the game sets line by line (ws_window_lines),
             * the blending of its lines last drawn outside the box (the box's lines set their own). MOTHER's light,
             * WIN0 from the monitors down to her blended over the room, was cut at the box's last line. */
            if (win_ext_on) w0h = (uint16_t)win_lines[wy], w1h = (uint16_t)(win_lines[wy] >> 16);
            if (ws_sun_shrine()) for (int k = 0; k < 2; k++) bld[k][0] = e->frame_bld[0], bld[k][1] = e->frame_bld[1];
            else if (room_bld_seen[e->id]) for (int k = 0; k < 2; k++) bld[k][0] = room_bld[e->id][0], bld[k][1] = room_bld[e->id][1];
            in_w0y = win0 && in_win_v(wy, w0v), in_w1y = win1 && in_win_v(wy, w1v);
            ext = m && win_ext_on && win_lines[wy] == ((uint32_t)w1h << 16 | w0h);
            ext0 = ext ? win_ext[wy][0] : NULL, ext1 = ext ? win_ext[wy][1] : NULL;
        } else if (pass && box) {
            memcpy(bld, line_bld, sizeof bld); /* the box's own blending: given the room's, the box showed faded */
            win0 = dispcnt & 0x2000, win1 = dispcnt & 0x4000, winobj = dispcnt & 0x8000;
            winin = reg16(e, 0x48), winout = reg16(e, 0x4A);
            w0h = reg16(e, 0x40), w1h = reg16(e, 0x42), w0v = reg16(e, 0x44), w1v = reg16(e, 0x46);
            if (shifted || (win_ext_on && wy >= 0 && wy < SCREEN_H && win_under_menu[wy])) w0h = (uint16_t)win_lines[wy], w1h = (uint16_t)(win_lines[wy] >> 16);
            in_w0y = win0 && in_win_v(wy, w0v), in_w1y = win1 && in_win_v(wy, w1v);
            ext = m && win_ext_on && win_lines[wy] == ((uint32_t)w1h << 16 | w0h);
            ext0 = ext ? win_ext[wy][0] : NULL, ext1 = ext ? win_ext[wy][1] : NULL;
        }
        if (!pass && !box && on_screen && m) room_bld[e->id][0] = bld[0][0], room_bld[e->id][1] = bld[0][1], room_bld_seen[e->id] = 1;
        int ui_own = pass == 2 && on_screen; /* the UI layer: its own line's windows (see ctl below) */
        /* In Lavos's battle (ws_lavos_lasers), not a line set back under the battle menu (win_under_menu): the game
         * blanked it there, and the panel's layer is drawn with the windows the game set. Given back, his lasers cut
         * holes in the panel. */
        uint32_t ui_h = !win_ext_on ? (uint32_t)w1h << 16 | w0h : win_under_menu[y] && lasers_room ? 0 : win_lines[y];
        const ObjLine *o = pass == 2 ? ol_ui : pass ? ol_all : ol;
        uint32_t *dst = pass == 2 ? &ui_frame[y * VIDEO_LINE_MAX] : !pass ? out : e->sel_shift ? &shifted_frame[y * VIDEO_LINE_MAX] : &party_frame[FROW(e, y)];
        VideoHd *hd = !hd_on ? NULL : pass == 2 ? &hd_ui[y * VIDEO_LINE_MAX] : !pass ? hd_row : e->sel_shift ? NULL : &hd_party[FROW(e, y)];
        const uint16_t *src[4] = {bgline[0], bgline[1], bgline[2], bgline[3]};
        const uint8_t *a3d = alpha3d[pass == 1 && e->sel_shift];
        if (is3d) src[0] = line3d[pass == 1 && e->sel_shift];
        for (int bg = 0; bg < 2; bg++) if (!pass && (box >> bg & 1)) src[bg] = under[bg];
        /* What depends only on the side (the screen's columns or the margins) and on whether the column is beyond the
         * room: the blending, and the BGs that can show there in the order the layers are searched (by priority, then
         * BG number; a sprite goes before the BGs of its priority). */
        int evas[2], evbs[2], effects[2];
        uint8_t order[2][2][4], order_prio[2][2][4], orders[2][2];
        int beyond_bgs = e->repeat_bgs | own_bgs | e->radial_bgs | e->radial_kept;
        for (int sd = 0; sd < 2; sd++) {
            evas[sd] = SDL_min(bld[sd][1] & 31, 16), evbs[sd] = SDL_min((bld[sd][1] >> 8) & 31, 16), effects[sd] = (bld[sd][0] >> 6) & 3;
            for (int bd = 0; bd < 2; bd++) {
                int shown = bd ? beyond_bgs : 0xF, n = 0;
                for (int p = 0; p < 4; p++)
                    for (int bg = 0; bg < 4; bg++)
                        if ((enabled[bg] || (!bg && is3d)) && (shown >> bg & 1) && prio[sd][bg] == p)
                            order[sd][bd][n] = (uint8_t)bg, order_prio[sd][bd][n] = (uint8_t)p, n++;
                orders[sd][bd] = (uint8_t)n;
            }
        }
        int line_side = (!pass && box) || !on_screen;
        int still_box = pass == 2 || !e->rows ? box : 0; /* the box's BGs whose pixels are still (see still below) */
        MixAcc acc[STRIPS_CHUNKS_MAX] = {{0}};
        MixCtx mc = {.edge = m ? steam_edge : NULL, .e = e, .m = m, .y = y, .pass = pass, .line_side = line_side, .still_box = still_box, .box = box, .ui_own = ui_own, .win0 = win0, .win1 = win1, .winobj = winobj, .ring_row = ring_row, .ring_n = ring_n, .ray_row = ray_row, .vy = vy, .in_w0y = in_w0y, .in_w1y = in_w1y, .objs = objs, .is3d = is3d, .evy = evy, .margin_kept = margin_kept, .wy = wy, .own_bgs = own_bgs, .w0v = w0v, .w1v = w1v, .winin = winin, .winout = winout, .w0h = w0h, .w1h = w1h, .ui_h = ui_h, .backdrop = backdrop, .o = o, .ext0 = ext0, .ext1 = ext1, .hd = hd, .a3d = a3d, .dst = dst, .enabled = enabled, .evas = evas, .evbs = evbs, .effects = effects, .prio = prio, .bld = bld, .order = order, .order_prio = order_prio, .orders = orders, .ring_sp = ring_sp, .ray_sp = ray_sp, .src = src, .bgline = bgline, .under = under, .bghd = bghd, .acc = acc};
        int mx0 = e->draw_x0 + m, mx1 = e->draw_x1 + m;
        /* The party layer is transparent but where a party sprite shows (with no text box's still pixels on it): the
         * columns from the line's first party pixel to its last are mixed, the rest cleared. Mixed whole, the glide
         * (camera smoothing) mixed every line twice: flying the Epoch diagonally, the game dropped to 55 fps. */
        if (pass == 1 && !e->sel_shift && !still_box) {
            int p0 = mx1, p1 = mx0;
            for (int x = mx0; x < mx1; x++) if (o->party[x]) p0 = x < p0 ? x : p0, p1 = x + 1;
            for (int x = mx0; x < mx1; x++) if (x < p0 || x >= p1) dst[x] = 0;
            if (hd) for (int x = mx0; x < mx1; x++) if (x < p0 || x >= p1) hd[x] = (VideoHd){0};
            mx0 = p0, mx1 = p1;
        }
        int px0 = mx0, px1 = mx1;
        if (mx0 < mx1 && mix_plain_range(&mc, &px0, &px1)) { /* its few other columns here too, in column order */
            if (mx0 < px0) mix_strip(&mc, strips_worker(), 0, mx0, px0);
            mix_plain(&mc, &acc[0], px0, px1);
            if (px1 < mx1) mix_strip(&mc, strips_worker(), 0, px1, mx1);
        } else if (mx0 < mx1) {
            strips_run(e->id, mix_strip, &mc, mx0, mx1);
        }
        for (int k = 0; k < STRIPS_CHUNKS_MAX; k++) { /* in column order, as one thread adds them up */
            e->shown_now |= acc[k].shown;
            if (acc[k].marker_seen) marker_seen = 1; /* written only so: the other engine may be drawing (video_render_line) */
            if (!acc[k].void_now) continue;
            if (!e->void_now) e->void_now_col = acc[k].void_col;
            e->void_now |= (uint8_t)(1 | (acc[k].void_col != e->void_now_col) << 1 | (acc[k].void_now & 2));
        }
        }
        if (render_profile) prof[PROF_MIX] += SDL_GetPerformanceCounter() - mix_t;
    }
    if (e->short_rows && (y < e->room_y0 || y >= e->room_y1)) { /* a band beyond a room shorter than the view */
        for (int x = 0; x < width; x++) out[x] = 0xFF000000u;
        if (e->party) memset(&party_frame[FROW(e, y)], 0, (size_t)width * sizeof *party_frame);
        if (still_used(e)) memset(&still_frame[FROW(e, y)], 0, (size_t)width * sizeof *still_frame);
        if (hd_row) memset(hd_row, 0, (size_t)width * sizeof *hd_row);
        if (hd_on && e->party) memset(&hd_party[FROW(e, y)], 0, (size_t)width * sizeof *hd_party);
        if (hd_on && still_used(e)) memset(&hd_still[FROW(e, y)], 0, (size_t)width * sizeof *hd_still);
    }

advance:
    for (int i = 0; i < 2; i++) {
        e->ref_x[i] += (int16_t)reg16(e, 0x22 + 0x10 * i);
        e->ref_y[i] += (int16_t)reg16(e, 0x26 + 0x10 * i);
    }
    /* Master brightness. */
    uint16_t mb = reg16(e, 0x6C);
    int f = mb & 31, mmode = mb >> 14;
    if (f > 16) f = 16;
    if (f && (mmode == 1 || mmode == 2)) {
        int layers = e->party || e->sel_shift ? 2 : 1;
        for (int pass = 0; pass < layers + still_used(e); pass++) {
            int still = pass == layers; /* the still layer, after the others */
            uint32_t *line = still ? &still_frame[FROW(e, y)] : !pass ? out : e->sel_shift ? &shifted_frame[y * VIDEO_LINE_MAX] : &party_frame[FROW(e, y)];
            VideoHd *hd = !hd_on ? NULL : still ? &hd_still[FROW(e, y)] : !pass ? hd_row : e->sel_shift ? NULL : &hd_party[FROW(e, y)];
            for (int x = 0; hd && x < width; x++) {
                VideoHd *r = &hd[x];
                if (!r->tile) continue;
                r->weight = (uint8_t)(r->weight * (16 - f) >> 4);
                r->added = (uint16_t)(blend(r->added, mmode == 1 ? 0x7FFF : 0, 16 - f, f));
                r->below = brighten(r->below, f, mmode == 1);
            }
            for (int x = 0; x < width; x++) {
                uint32_t p = line[x];
                if (!p) continue; /* transparent (party and still layers, main where the still layer shows) */
                line[x] = master_bright(p, f, mmode);
            }
        }
        for (int x = 0; e->rows && on_screen && x < width; x++) { /* the UI layer */
            VideoHd *r = &hd_ui[y * VIDEO_LINE_MAX + x];
            if (hd_on && r->tile) {
                r->weight = (uint8_t)(r->weight * (16 - f) >> 4);
                r->added = (uint16_t)(blend(r->added, mmode == 1 ? 0x7FFF : 0, 16 - f, f));
                r->below = brighten(r->below, f, mmode == 1);
            }
            uint32_t p = ui_frame[y * VIDEO_LINE_MAX + x];
            if (p) ui_frame[y * VIDEO_LINE_MAX + x] = master_bright(p, f, mmode);
            p = ui_placed[y * VIDEO_LINE_MAX + x];
            if (p) ui_placed[y * VIDEO_LINE_MAX + x] = master_bright(p, f, mmode);
        }
    }
    if (e->track_top) {
        for (int x = 0; x < SCREEN_W; x++) {
            uint32_t p = out[x + m];
            if (e->panel_ui) {
                p = to_rgba(bottom_top.color[y][x]);
                if (f && (mmode == 1 || mmode == 2)) p = master_bright(p, f, mmode);
            }
            bottom_top.rgba[y][x] = p;
        }
    }
}

/* Reference for EGG_RENDER_CHECK (removed once the speed-up is done). */
static void render_engine_line_ref(Engine *e, int y, uint32_t *out) {
    uint32_t dispcnt = reg32(e, 0);
    int m = e->margin, width = SCREEN_W + 2 * m;
    int on_screen = y >= 0 && y < SCREEN_H, ly = row_line(e, y); /* the line it is drawn as (its registers) */
    int by = e->band_rows && !e->ring && !e->rays ? ly : y; /* and whose BG rows, for the BGs not the room's (own_bgs: the effect's map) */
    /* Where a window goes on beyond the screen (window_beyond), the effect's map goes on as its nearest line: its own
     * rows there hold less of it (the orb's red, a smaller disc above line 0, showed a narrower cap inside the dome). */
    int beyond_end = e->band_rows ? -1 : y < beyond_first && beyond_on[0] ? 0 : y > beyond_last && beyond_on[1] ? 1 : -1;
    if (beyond_end >= 0) by = ly;
    /* The line whose windows it has: the view's shift at a room's end moves the picture, and the windows the game
     * placed on it with it, as for the columns (vx below). Shifted, the row's registers are another line's: its
     * window spans are then the HDMA table's for that line (the portal a monster of the Arena of the Ages comes back
     * through: a WIN0 disc showing only its swirl's sprites, 24 rows over them at the room's top end). */
    int vy = y + e->view_y, wy = e->view_y ? row_line(e, vy) : ly;
    /* A BG's HDMA period (line_period) is its scroll's, not the windows': a row beyond the screen has the windows of
     * the screen's nearest line. Lavos's beams over the floating islands (BG1 shown in WIN0, BG2's HDMA period 128
     * lines): the rows above the screen, taken as lines 100-127, fell outside a beam ending at line 120, a gap over the
     * screen's top, and inside one coming down from line 10, a piece of it at the view's top, cut off from it. */
    if (e->line_period) wy = SDL_clamp(vy, 0, SCREEN_H - 1);
    int shifted = wy != ly && win_ext_on;
    if (e->track_top && y == SS_MAP_Y) {
        /* The marker as it last was belongs to its map: entering a house, the world map's pins and marker are gone
         * from the room's map, which the game shows a few frames without sprites. Read at the panel's first line,
         * the map as this frame shows it (the game writes it during VBlank, after the frame's start). For a frame or
         * two the new map still has the old one's sprites (the pins, on the room's map, black): those are not held. */
        uint32_t map = panel_map(e, dispcnt);
        if (map != marker_map) {
            memcpy(marker_left, marker_held, sizeof marker_left);
            memset(marker_held, 0, sizeof marker_held);
            marker_map = map;
        }
    }
    if (on_screen) for (int i = 0; i < 2; i++) if (e->ref_reload[i]) reload_ref(e, i);
    VideoHd *hd_row = hd_on ? &hd_frame[e->id][FROW(e, y)] : NULL;
    if (hd_row) memset(hd_row, 0, (size_t)width * sizeof *hd_row);

    int disp_mode = (dispcnt >> 16) & (e->id ? 1 : 3);
    if (disp_mode == 0 || (dispcnt & 0x80)) {
        for (int x = 0; x < width; x++) out[x] = 0xFFFFFFFFu;
        goto advance;
    }
    if (disp_mode == 2) { /* VRAM display: LCDC bank as a 15-bit bitmap */
        uint8_t **bank = &lcdc[((dispcnt >> 18) & 3) * 8];
        for (int x = 0; x < width; x++) {
            int sx = x - m;
            out[x] = sx < 0 || sx >= SCREEN_W ? 0xFF000000u : to_rgba(vr16(bank, 0x1FFFF, ((uint32_t)ly * 256 + sx) * 2));
        }
        goto advance;
    }
    if (disp_mode == 3) {
        for (int x = 0; x < width; x++) out[x] = 0xFF000000u; /* main memory display: not emulated */
        goto advance;
    }

    {
        static uint16_t bgline_by[2][4][VIDEO_LINE_MAX]; /* by engine (see render_engine_line) */
        static HdLine bghd_by[2][4];
        static ObjLine ol_by[2][3];
        uint16_t (*bgline)[VIDEO_LINE_MAX] = bgline_by[e->id];
        HdLine *bghd = bghd_by[e->id];
        ObjLine *ol = &ol_by[e->id][0], *ol_all = &ol_by[e->id][1], *ol_ui = &ol_by[e->id][2];
        memset(bgline, 0, sizeof bgline_by[0]);
        if (hd_on) memset(bghd, 0, sizeof bghd_by[0]);
        memset(ol, 0, sizeof *ol);
        uint32_t mode = dispcnt & 7;
        int enabled[4] = {0};
        /* The 3D layer (engine A BG0 in 3D mode): its line in the buffer's columns, scrolled by BG0HOFS, and each
         * pixel's alpha; for the age selector's shifted picture (sel_shift), also drawn with its ring. */
        static uint16_t line3d_by[2][2][VIDEO_LINE_MAX];
        static uint8_t alpha3d_by[2][2][VIDEO_LINE_MAX];
        uint16_t (*line3d)[VIDEO_LINE_MAX] = line3d_by[e->id];
        uint8_t (*alpha3d)[VIDEO_LINE_MAX] = alpha3d_by[e->id];
        int is3d = e->id == 0 && (dispcnt & 0x108) == 0x108 && mode != 6;
        if (is3d) {
            const uint32_t *g = gx_line(ly);
            int hofs = reg16(e, 0x10) & 0x1FF;
            for (int k = 0; k < 1 + (e->sel_shift != 0); k++) {
                for (int x = 0; x < width; x++) {
                    int sx = (x - m + hofs + (k ? e->sel_shift : 0)) & 0x1FF;
                    uint32_t p = g && sx < SCREEN_W ? g[sx] : 0;
                    line3d[k][x] = p ? (uint16_t)((p & 0x7FFF) | OPAQUE) : 0;
                    alpha3d[k][x] = (uint8_t)((p >> 16) & 31);
                }
            }
        }
        /* Widescreen, beyond the room (room_clip): BGs that are not the room's (its rings are 512x256 text maps, a
         * box's 256 wide), such as a battle effect on a 512x512 map (BG0's bubbles in an enemy's Rainbow Storm over
         * the starry one-screen room), or one the HDMA scrolls line by line (hdma_bgs: the rippling BG0 in Magus's
         * portal), go on as drawn. */
        int own_bgs = 0, row[4] = {y, y, y, y}; /* by BG, the row it is drawn from */
        for (int bg = 0; bg < 4; bg++) {
            if (!(dispcnt & (0x100u << bg))) continue;
            if (bg == 0 && e->id == 0 && (dispcnt & 8)) continue; /* 3D layer: not rendered yet */
            enabled[bg] = 1;
            int affine = (bg == 3 && mode >= 1 && mode <= 5) || (bg == 2 && (mode == 2 || mode == 4 || mode == 5));
            if (affine || (reg16(e, 0x08 + 2 * bg) & 0xC000) == 0xC000 || (e->hdma_bgs >> bg & 1) || (e->wide_bgs >> bg & 1))
                own_bgs |= 1 << bg;
            e->solid_bgs = (uint8_t)(e->solid_bgs & ~(1u << bg));
            e->half_rows[bg] = (uint8_t)(e->rows && !affine ? half_256(e, bg, dispcnt) : 0);
            /* A 512-wide map's tile is the room's (its sky): the room's ends clip it, as the rest of the room. */
            if (m && !affine && solid_256(e, bg, dispcnt)) {
                e->solid_bgs |= (uint8_t)(1u << bg);
                if (!(reg16(e, 0x08 + 2 * bg) & 0x4000)) own_bgs |= 1 << bg;
            }
            row[bg] = (own_bgs >> bg & 1) ? by : y;
            /* A map whose rows repeat (a pattern tiled down it: the pillars of a triple tech) goes on there as its
             * pattern does, from the line the window goes on from: repeating that line, the pillars' tops were
             * streaks. */
            /* Shifted with the view at a room's end, the map's row is the game's line the row shows (gy), as for the
             * windows: tested at the screen's row, a triple tech's pyramid, the view 16 rows down in Lavos's room,
             * showed its map's empty rows under its last line (145) down to line 161, cut flat above the panel. */
            int p = e->tile_rows[bg] * 8, dy = (reg16(e, 0x08 + 2 * bg) & 0x4000) && (e->view_bgs >> bg & 1) ? e->bg_dy[bg] : 0, gy = y + dy;
            int bend = e->band_rows ? -1 : gy < beyond_first && beyond_on[0] ? 0 : gy > beyond_last && beyond_on[1] ? 1 : -1;
            if (bend >= 0 && (own_bgs >> bg & 1) && p)
                row[bg] = bend ? y - (gy - beyond_last + p - 1) / p * p : y + (beyond_first - gy + p - 1) / p * p;
            if (mode == 6 && e->id == 0) {
                if (bg == 2) bg_affine(e, 2, dispcnt, 1, bgline[2]);
                else if (bg != 0) enabled[bg] = 0;
                continue;
            }
            if (affine) bg_affine(e, bg, dispcnt, 0, bgline[bg]);
            else bg_text_ref(e, bg, row[bg], dispcnt, bgline[bg], hd_on ? &bghd[bg] : NULL);
        }
        for (int bg = 0; bg < 4; bg++) if (enabled[bg] && m) fill_bg(e, bg, y, row[bg], dispcnt, bgline[bg]);
        /* Camera smoothing: the text box stays still while the field slides. On its lines (BG0/BG1 switched to
         * one-screen maps, margin_bg) the box's pixels go to the party layer, and the slid picture shows the room
         * under the box (the layers as the frame started, as in the margins). */
        static uint16_t under_by[2][2][VIDEO_LINE_MAX];
        uint16_t (*under)[VIDEO_LINE_MAX] = under_by[e->id];
        int box = 0;
        if (on_screen && y < e->box_top && ((enabled[0] && box_bg(e, 0)) || (enabled[1] && box_bg(e, 1)))) e->box_top = y;
        if (on_screen && e->margin && !e->sel_shift && y == top_box_now && ((enabled[0] && box_bg(e, 0)) || (enabled[1] && box_bg(e, 1)))) top_box_now = y + 1;
        for (int bg = 0; bg < 2; bg++) {
            if (!(e->sliding || e->rows) || !enabled[bg] || !margin_bg(e, bg)) continue;
            const uint16_t *f = e->frame_bg[bg], *scroll = room_scroll(e, bg, y);
            memset(under[bg], 0, sizeof under[bg]);
            int uy = (e->frame_solid >> bg & 1) && !on_screen ? y & 7 : y; /* a one-tile overlay: as bg_text has it */
            /* A picture scaled to the view (bg_zoomed) scaled there too: drawn as the DS has it, the eclipse's moon (BG0)
             * hung below the text box after Crono's return (#131). */
            if (frame_shown(e, bg) && (e->zoom_bgs >> bg & 1)) bg_zoomed(e, bg, y, dispcnt, f[0], scroll[0], scroll[1], under[bg], NULL);
            else if (frame_shown(e, bg)) bg_text_cols_ref(e, bg, uy, dispcnt, f[0], scroll[0], scroll[1], 0, SCREEN_W, under[bg], NULL);
            box |= 1 << bg;
        }
        /* The room's edges, beside the room on the screen's columns too where the box's BGs show the room (under). */
        /* A box's BG kept as the frame started is a one-tile overlay there (frame_solid: the blue of the pendant's glow
         * over the Zeal palace's Mammon Machine room, BG0) as on the room's lines: not hidden beside the room. */
        int margin_bgs = (margin_bg(e, 0) ? 1 : 0) | (margin_bg(e, 1) ? 2 : 0);
        if (m) steam_line_ref(e, y, dispcnt, bgline, bghd, enabled, e->repeat_bgs | e->drift_bgs | own_bgs | e->solid_bgs | e->radial_bgs | e->radial_kept | e->overlay_bgs | e->zoom_bgs | pictures_behind(e) | (margin_bgs & e->frame_solid), under, box);
        if (enabled[1]) grate_line(e, y, bgline[1], hd_on ? &bghd[1] : NULL);
        for (int bg = 0; bg < 2; bg++) { /* the margins: the layer's own line there, the frame's layer with the room's edges on it */
            if (!(box >> bg & 1)) continue;
            memcpy(under[bg], bgline[bg], (size_t)m * sizeof *under[bg]);
            memcpy(under[bg] + m + SCREEN_W, bgline[bg] + m + SCREEN_W, (size_t)m * sizeof *under[bg]);
        }
        if (box && !e->party && !e->rows) { /* the party layer starts here: the lines above have nothing on it */
            memset(party_frame, 0, (size_t)y * VIDEO_LINE_MAX * sizeof *party_frame);
            if (hd_on) memset(hd_party, 0, (size_t)y * VIDEO_LINE_MAX * sizeof *hd_party);
            e->party = 1;
        }
        int objs = (dispcnt & 0x1000) != 0;
        if (objs || (dispcnt & 0x8000)) render_objs(e, y, dispcnt, ol, e->party, 0, 1);
        if (e->obj_stretch) stretch_objs(e, ol);
        if (e->party) {
            memset(ol_all, 0, sizeof *ol_all);
            if (objs || (dispcnt & 0x8000)) render_objs(e, y, dispcnt, ol_all, 0, 0, 1);
        }
        if (e->sel_shift) {
            memset(ol_all, 0, sizeof *ol_all);
            if (objs || (dispcnt & 0x8000)) render_objs(e, y, dispcnt, ol_all, 0, e->sel_shift, 1);
        }
        /* Zoom out: this line has the text box or a sprite in screen coordinates, for the UI layer. */
        int ui_line = 0;
        if (e->rows && on_screen) {
            memset(ol_ui, 0, sizeof *ol_ui);
            if (objs || (dispcnt & 0x8000)) render_objs(e, y, dispcnt, ol_ui, 0, 0, 0);
            ui_line = box || memchr(ol_ui->ui, 1, (size_t)width) || memchr(ol_ui->ui, 2, (size_t)width);
            if (e->clouds) /* a sprite in front of the world map's clouds (a place name): drawn over them, in the UI layer */
                for (int x = 0; x < width && !ui_line; x++)
                    ui_line = (ol_ui->color[x] & OPAQUE) && ol_ui->prio[x] <= (reg16(e, 0x08) & 3);
        }

        /* [0]: the screen's columns, [1]: the margins (as the frame started for layers margin_bg keeps). */
        int prio[2][4], margin_kept = 0;
        for (int bg = 0; bg < 4; bg++) {
            prio[0][bg] = prio[1][bg] = reg16(e, 0x08 + 2 * bg) & 3;
            if (margin_bg(e, bg)) prio[1][bg] = e->frame_bg[bg][0] & 3, margin_kept = 1;
        }
        uint16_t bld[2][2] = {{reg16(e, 0x50), reg16(e, 0x52)}, {reg16(e, 0x50), reg16(e, 0x52)}};
        /* The room's blending as this frame's first line has it, not as the frame was set up in VBlank: the Sun
         * Shrine's flash (BLDCNT brighten) is set or cleared at line 126, two lines above the box, then line 0 has
         * the new one; beside the box the margins took the old one, white under the room's normal lines or the other
         * way round. */
        if (y <= 0 && !margin_kept) e->frame_bld[0] = bld[0][0], e->frame_bld[1] = bld[0][1];
        if (ws_sun_shrine() && !margin_kept) for (int k = 0; k < 2; k++) bld[k][0] = e->frame_bld[0], bld[k][1] = e->frame_bld[1]; /* its lines 126 and 127 too (ws_sun_shrine) */
        if (margin_kept) bld[1][0] = e->frame_bld[0], bld[1][1] = e->frame_bld[1];
        uint16_t line_bld[2][2]; /* the line's own, for the passes after the picture's (the room's under the box) */
        memcpy(line_bld, bld, sizeof bld);
        int evy = reg16(e, 0x54) & 31;
        if (evy > 16) evy = 16;
        uint16_t backdrop = pal16(e->pal);
        int win0 = dispcnt & 0x2000, win1 = dispcnt & 0x4000, winobj = dispcnt & 0x8000;
        uint16_t winin = reg16(e, 0x48), winout = reg16(e, 0x4A);
        uint16_t w0h = reg16(e, 0x40), w1h = reg16(e, 0x42), w0v = reg16(e, 0x44), w1v = reg16(e, 0x46);
        if (shifted || (win_ext_on && wy >= 0 && wy < SCREEN_H && win_under_menu[wy])) w0h = (uint16_t)win_lines[wy], w1h = (uint16_t)(win_lines[wy] >> 16);
        int in_w0y = win0 && in_win_v(wy, w0v), in_w1y = win1 && in_win_v(wy, w1v);
        int ext = m && win_ext_on && win_lines[wy] == ((uint32_t)w1h << 16 | w0h); /* the line as the table has it */
        const int16_t *ext0 = ext ? win_ext[wy][0] : NULL, *ext1 = ext ? win_ext[wy][1] : NULL;
        /* Beyond the screen: the windows' shapes carried on (window_beyond), by the line the row has its windows from
         * (vy: shifted with the view at a room's end, the orb's 8 rows above the screen were its lines 0-7, and taken
         * from beyond, its top was dented). */
        int bend = vy < beyond_first ? 0 : vy > beyond_last ? 1 : -1, brow = bend ? vy - beyond_last - 1 : beyond_first - 1 - vy;
        if (bend >= 0 && beyond_on[bend] && brow < EDGE_ROWS && !e->band_rows) {
            for (int w = 0; w < 2; w++) {
                if (!(beyond_on[bend] >> w & 1)) continue;
                const int16_t *sp = beyond[bend][brow][w];
                uint16_t h = sp[0] >= sp[1] ? 0 : (uint16_t)(SDL_clamp(sp[0], 0, SCREEN_W - 1) << 8 | (sp[1] >= SCREEN_W ? 0xFF : SDL_clamp(sp[1], 0, SCREEN_W - 1)));
                if (w) w1h = h, ext1 = sp; else w0h = h, ext0 = sp;
            }
            if (!ext0) ext0 = win_ext[wy][0];
            if (!ext1) ext1 = win_ext[wy][1];
            ext = 1;
        }
        /* The Black Omen's scene: WIN0, columns 8 to 247 there, hides the picture's swaying sides, which go on here. */
        static const int16_t omen_ext[2] = {-VIDEO_MARGIN_MAX, SCREEN_W + VIDEO_MARGIN_MAX};
        if (e->omen) w0h = 0x00FF, ext0 = omen_ext;
        /* A ring (effect_rows): its windows from its circles in the margins and on the rows beyond its band. */
        int ring_sp[2][2], ring_n = e->ring ? ring_spans(e, vy, ring_sp) : 0;
        int ring_row = e->ring && (vy < e->band_top || vy >= e->band_top + e->band_rows);
        float ray_sp[2][2] = {{0, 0}, {0, 0}}; /* rays: the windows' spans on a row beyond their lines */
        int ray_row = e->rays && (vy < e->band_top || vy >= e->band_top + e->band_rows);
        for (int w = 0; w < 2 && ray_row; w++) {
            if (!(e->rays >> w & 1)) continue;
            int part = vy < e->band_top ? ray_first_part[w] : ray_last_part[w];
            ray_span(&ray_a[w], &ray_b[w], part, vy, &ray_sp[w][0], &ray_sp[w][1]);
            /* Between the edges, past where they meet, the game drawing the window on the band's side of that point
             * alone: the wedge closed there (a triple tech's pyramid, a face narrowing to its point above line 145,
             * opened again under it as a second wedge, apart from it). Rays crossing at their centre go on. */
            float ddx = ray_a[w].dx - ray_b[w].dx;
            if (!part && SDL_fabsf(ddx) > 1e-4f) {
                int yc = (int)SDL_floorf(-(ray_a[w].x0 - ray_b[w].x0) / ddx), dir = vy > yc ? 1 : -1, near = 0, far = 0, xs[2];
                for (int i = 1; i <= 4; i++) {
                    int yn = yc - dir * i, yf = yc + dir * i;
                    near |= yn >= 0 && yn < SCREEN_H && win_span(yn, w, &xs[0], &xs[1]) > 0;
                    far |= yf >= 0 && yf < SCREEN_H && win_span(yf, w, &xs[0], &xs[1]) > 0;
                }
                if (yc > -SCREEN_H && yc < 2 * SCREEN_H && (vy - yc) * (vy < e->band_top ? -1 : 1) > 0 && near && !far)
                    ray_sp[w][0] = ray_sp[w][1] = 0;
            }
        }

        /* Pass 0: the picture (without the party when it has its own layer); pass 1: the shifted picture of the
         * age selector (sel_shift), or the party layer, the party's
         * pixels where a party sprite ends up on top or blended under a translucent layer on top (the darkness
         * overlay of dark rooms, BG0 at priority 0), else transparent (scenery in front of it still covers it);
         * pass 2: the UI layer of the zoom out, the text box and the sprites in screen coordinates. */
        for (int pass = 0; pass < 3; pass++) {
        if (pass == 1 && !e->party && !e->sel_shift) continue;
        if (pass == 2 && !ui_line) continue;
        /* Under the text box, the room's windows as the frame started too: Lavos's room (location 0x1a7) hides BG0's
         * glow outside an empty WIN0, which the box's lines turn off; shown and blended there, it lit a band over
         * Lavos's top. */
        if (!pass && box) {
            const uint16_t *fw = e->frame_win;
            win0 = fw[0] & 0x2000, win1 = fw[0] & 0x4000, winobj = fw[0] & 0x8000;
            winin = fw[1], winout = fw[2], w0h = fw[3], w1h = fw[4], w0v = fw[5], w1v = fw[6];
            /* The room's own on its lines under the box: the windows the game sets line by line (ws_window_lines),
             * the blending of its lines last drawn outside the box (the box's lines set their own). MOTHER's light,
             * WIN0 from the monitors down to her blended over the room, was cut at the box's last line. */
            if (win_ext_on) w0h = (uint16_t)win_lines[wy], w1h = (uint16_t)(win_lines[wy] >> 16);
            if (ws_sun_shrine()) for (int k = 0; k < 2; k++) bld[k][0] = e->frame_bld[0], bld[k][1] = e->frame_bld[1];
            else if (room_bld_seen[e->id]) for (int k = 0; k < 2; k++) bld[k][0] = room_bld[e->id][0], bld[k][1] = room_bld[e->id][1];
            in_w0y = win0 && in_win_v(wy, w0v), in_w1y = win1 && in_win_v(wy, w1v);
            ext = m && win_ext_on && win_lines[wy] == ((uint32_t)w1h << 16 | w0h);
            ext0 = ext ? win_ext[wy][0] : NULL, ext1 = ext ? win_ext[wy][1] : NULL;
        } else if (pass && box) {
            memcpy(bld, line_bld, sizeof bld); /* the box's own blending: given the room's, the box showed faded */
            win0 = dispcnt & 0x2000, win1 = dispcnt & 0x4000, winobj = dispcnt & 0x8000;
            winin = reg16(e, 0x48), winout = reg16(e, 0x4A);
            w0h = reg16(e, 0x40), w1h = reg16(e, 0x42), w0v = reg16(e, 0x44), w1v = reg16(e, 0x46);
            if (shifted || (win_ext_on && wy >= 0 && wy < SCREEN_H && win_under_menu[wy])) w0h = (uint16_t)win_lines[wy], w1h = (uint16_t)(win_lines[wy] >> 16);
            in_w0y = win0 && in_win_v(wy, w0v), in_w1y = win1 && in_win_v(wy, w1v);
            ext = m && win_ext_on && win_lines[wy] == ((uint32_t)w1h << 16 | w0h);
            ext0 = ext ? win_ext[wy][0] : NULL, ext1 = ext ? win_ext[wy][1] : NULL;
        }
        if (!pass && !box && on_screen && m) room_bld[e->id][0] = bld[0][0], room_bld[e->id][1] = bld[0][1], room_bld_seen[e->id] = 1;
        int ui_own = pass == 2 && on_screen; /* the UI layer: its own line's windows (see ctl below) */
        /* In Lavos's battle (ws_lavos_lasers), not a line set back under the battle menu (win_under_menu): the game
         * blanked it there, and the panel's layer is drawn with the windows the game set. Given back, his lasers cut
         * holes in the panel. */
        uint32_t ui_h = !win_ext_on ? (uint32_t)w1h << 16 | w0h : win_under_menu[y] && lasers_room ? 0 : win_lines[y];
        const ObjLine *o = pass == 2 ? ol_ui : pass ? ol_all : ol;
        uint32_t *dst = pass == 2 ? &ui_frame[y * VIDEO_LINE_MAX] : !pass ? out : e->sel_shift ? &shifted_frame[y * VIDEO_LINE_MAX] : &party_frame[FROW(e, y)];
        VideoHd *hd = !hd_on ? NULL : pass == 2 ? &hd_ui[y * VIDEO_LINE_MAX] : !pass ? hd_row : e->sel_shift ? NULL : &hd_party[FROW(e, y)];
        const uint16_t *src[4] = {bgline[0], bgline[1], bgline[2], bgline[3]};
        const uint8_t *a3d = alpha3d[pass == 1 && e->sel_shift];
        if (is3d) src[0] = line3d[pass == 1 && e->sel_shift];
        for (int bg = 0; bg < 2; bg++) if (!pass && (box >> bg & 1)) src[bg] = under[bg];
        for (int x = 0; x < width; x++) { /* buffer column; windows extend their edge columns into the margins */
            uint32_t ctl = 0x3F;
            int wx = SDL_clamp(x - m, 0, SCREEN_W - 1), side = x - m != wx || (!pass && box) || !on_screen;
            int still = 0; /* a text box pixel (the party layer keeps it) */
            int beyond = pass != 2 && e->room_clip && (x - m < e->room_x0 || x - m >= e->room_x1 || (e->rows && (y < e->room_y0 || y >= e->room_y1)));
            int bgs = beyond ? e->repeat_bgs | own_bgs | e->radial_bgs | e->radial_kept : 0xF; /* the BGs shown in this column */
            for (int bg = 0; bg < 2; bg++) still |= (pass == 2 || !e->rows) && (box >> bg & 1) && x - m == wx && (bgline[bg][x] & OPAQUE);
            const int *pr = prio[side];
            uint16_t bldcnt = bld[side][0], bldalpha = bld[side][1];
            int eva = SDL_min(bldalpha & 31, 16), evb = SDL_min((bldalpha >> 8) & 31, 16), effect = (bldcnt >> 6) & 3;
            /* The game's screen column the windows are tested at: the view's shift at a room's end moves the picture,
             * and the windows the game placed on it with it (Frog's Water falls in WIN0, on the enemy). */
            int vx = x - m + e->view_x, vwx = SDL_clamp(vx, 0, SCREEN_W - 1);
            /* The UI layer (a menu, the text box) is not moved by the view's shift at a room's end, nor drawn as
             * another line: its windows are its own line's and column's, as the game's HDMA table has them
             * (ui_own). With the windows of the line the shift puts there, Lavos's lasers cut the battle panel's
             * top rows (his room's view 16 rows down, its line 146 took line 130's rays). */
            if (ui_own) {
                int uy0 = win0 && in_range(y, w0v >> 8, w0v & 0xFF), uy1 = win1 && in_range(y, w1v >> 8, w1v & 0xFF);
                if (uy0 && in_range(wx, (uint16_t)ui_h >> 8, ui_h & 0xFF)) ctl = winin & 0x3F;
                else if (uy1 && in_range(wx, ui_h >> 24, (ui_h >> 16) & 0xFF)) ctl = (winin >> 8) & 0x3F;
                else if (winobj && o->win[x]) ctl = (winout >> 8) & 0x3F;
                else if (win0 || win1 || winobj) ctl = winout & 0x3F;
            } else if (e->ring && (ring_row || vx != vwx)) {
                int in = 0;
                for (int k = 0; k < ring_n; k++) in |= vx >= ring_sp[k][0] && vx < ring_sp[k][1];
                ctl = in ? winin & 0x3F
                         : e->ring_wins == 1 && in_w1y && in_window(vx, vwx, w1h, ext1) ? (winin >> 8) & 0x3F
                         : winobj && o->win[x] ? (winout >> 8) & 0x3F
                                               : winout & 0x3F;
            } else if (ray_row && (win0 || win1 || winobj) && !(vy < e->band_top ? e->rays_up && (!ws_lucca_beam() || (e->band_top - vy) << 8 <= e->rays_rise.rows) : e->rays_down)) {
                ctl = winobj && o->win[x] ? (winout >> 8) & 0x3F : winout & 0x3F; /* the effect ended above, below */
            } else if (ray_row && (win0 || win1 || winobj)) {
                int end = vy >= e->band_top;
                int in0 = win0 && (e->rays & 1 ? vx >= ray_sp[0][0] && vx < ray_sp[0][1] : in_w0y && in_tail(0, end, vy, vx));
                int in1 = win1 && (e->rays & 2 ? vx >= ray_sp[1][0] && vx < ray_sp[1][1] : in_w1y && in_tail(1, end, vy, vx));
                ctl = in0 ? winin & 0x3F : in1 ? (winin >> 8) & 0x3F : winobj && o->win[x] ? (winout >> 8) & 0x3F : winout & 0x3F;
            } else if (win0 || win1 || winobj) {
                if (in_w0y && in_window(vx, vwx, w0h, ext0)) ctl = winin & 0x3F;
                else if (in_w1y && in_window(vx, vwx, w1h, ext1)) ctl = (winin >> 8) & 0x3F;
                else if (winobj && o->win[x]) ctl = (winout >> 8) & 0x3F;
                else ctl = winout & 0x3F;
            }
            /* A radial picture stretched to the view (bg_radial) shows the windows the game set on it stretched with
             * it: tested at the room's pixel it shows there, on that line. Lavos's core opens and closes its rays by
             * WIN0 (BG2 left out inside it): an octagon from the middle out to the whole screen, a diamond in to it.
             * Tested where they are drawn, the window carried on beyond the screen as its own shape, a ring cutting
             * across the stretched rays. */
            /* Beside a text box with no room layer under it (zoom out off, the camera still), the margins show the room's
         * layers as the frame started (margin_bg), and its windows with them. With the box's lines', Mountain of Woe's
         * BG3, which the room's windows leave out, showed beside the box under the fog (BG0), drawn solid, its blending's
         * second layer not there (#87). */
        if (!ui_own && !box && pass != 2 && margin_kept && x - m != wx) ctl = frame_win_ctl(e, wy, vx, vwx, o->win[x]);
        if (!ui_own && !box && e->radial_bgs && win_ext_on && (win0 || win1)) {
                int rx, ry;
                radial_point(e, -1, x - m, y, &rx, &ry);
                int wl = SDL_clamp(ry, 0, SCREEN_H - 1), rwx = SDL_clamp(rx, 0, SCREEN_W - 1);
                uint16_t rh0 = (uint16_t)win_lines[wl], rh1 = (uint16_t)(win_lines[wl] >> 16);
                uint32_t rc = win0 && in_range(wl, w0v >> 8, w0v & 0xFF) && in_window(rwx, rwx, rh0, win_ext[wl][0]) ? winin & 0x3F
                              : win1 && in_range(wl, w1v >> 8, w1v & 0xFF) && in_window(rwx, rwx, rh1, win_ext[wl][1]) ? (winin >> 8) & 0x3F
                              : winobj && o->win[x] ? (winout >> 8) & 0x3F
                                                    : winout & 0x3F;
                ctl = (ctl & ~(uint32_t)e->radial_bgs) | (rc & e->radial_bgs);
            }
            /* So does a picture scaled to the view (bg_zoomed): the eclipse's moon (BG0) shows only inside the sun's disc,
             * the windows the HDMA shapes line by line, tested at the pixel shown there; tested where drawn, the scaled moon
             * showed outside the sun, its edge a black arc under it (#131). */
            if (!ui_own && (!box || pass == 0) && e->zoom_bgs && (win0 || win1)) {
                float k = zoomed_k(e);
                int zx = zoomed_at(x - m, SCREEN_W, k), zy = zoomed_at(y, SCREEN_H, k);
                uint16_t zh0 = win_ext_on ? (uint16_t)win_lines[zy] : w0h, zh1 = win_ext_on ? (uint16_t)(win_lines[zy] >> 16) : w1h;
                const int16_t *z0 = win_ext_on ? win_ext[zy][0] : NULL, *z1 = win_ext_on ? win_ext[zy][1] : NULL;
                uint32_t zc = win0 && in_range(zy, w0v >> 8, w0v & 0xFF) && in_window(zx, zx, zh0, z0) ? winin & 0x3F
                              : win1 && in_range(zy, w1v >> 8, w1v & 0xFF) && in_window(zx, zx, zh1, z1) ? (winin >> 8) & 0x3F
                              : winobj && o->win[x] ? (winout >> 8) & 0x3F
                                                    : winout & 0x3F;
                ctl = (ctl & ~(uint32_t)(e->zoom_bgs | 0x20)) | (zc & (e->zoom_bgs | 0x20)); /* with the blending there (the sun's ring under the moon was tinted, #131) */
            }
            /* The world map's clouds (BG0), a layer of their own: taken whole, whatever sprite, window or blend is over them
             * (a place name's window cut them along its box), and the picture, party and UI layers drawn without them. */
            /* Not on a text box's lines, where BG0 is the box's text: over the fog of the 2300 A.D. domes it went with the
             * fog, and the box stood empty (#118). The fog is not drawn over the box either (still). */
            int text = e->clouds && y >= 0 && y < SCREEN_H && box_bg(e, 0) && x - m == wx && (pass || !box);
            int cloud = e->clouds && !pass && !text && !still && (src[0][x] & OPAQUE);
            /* A sprite in front of them (a place name): in the top layer, drawn over them (the clouds slide between whole pixels:
             * drawn in the picture, under them, its edges took their colour). */
            int front = e->clouds && objs && (ctl & 0x10) && (o->color[x] & OPAQUE) && o->prio[x] <= pr[0];
            if (e->clouds && !text) ctl &= ~1u;
            /* Top two layers: 0-3 BG, 4 OBJ, 5 backdrop; with HD sources, the third too (under the second). */
            int layer[3] = {5, 5, 5};
            uint16_t col[3] = {backdrop, backdrop, backdrop};
            int found = 0, want = hd ? 3 : 2;
            for (int p = 0; p < 4 && found < want; p++) {
                if (objs && (ctl & 0x10) && (o->color[x] & OPAQUE) && !(front && pass != 2) && o->prio[x] == p) {
                    layer[found] = 4; col[found] = o->color[x] & 0x7FFF; found++;
                }
                for (int bg = 0; bg < 4 && found < want; bg++) {
                    if ((enabled[bg] || (!bg && is3d)) && (bgs >> bg & 1) && pr[bg] == p && (ctl & (1u << bg)) && (src[bg][x] & OPAQUE)) {
                        layer[found] = bg; col[found] = src[bg][x] & 0x7FFF; found++;
                    }
                }
            }
            /* Off the screen, outside the windows, a gap in the layers shows the backdrop as it was before windows showed
             * it alone: there the game's layers would cover it, as they do the screen. Fire 2 turns the backdrop red, its
             * ring that colour seen through the window; the rows above the screen, where the battle's dark layer has a
             * gap in its map, showed a red square at the top of the picture. */
            if ((x - m != wx || y < 0 || y >= SCREEN_H) && ctl == (winout & 0x3F) && backdrop != e->open_backdrop)
                for (int k = 0; k < 3; k++) if (layer[k] == 5) col[k] = e->open_backdrop;
            int gap = edge_gap(e, m ? steam_edge : NULL, x, y, layer[0], col[0]);
            uint16_t c = col[0];
            if (e->track_top && !pass && x - m == wx) {
                int top = layer[0], on_panel = wx >= SS_MAP_X && wx < SS_MAP_X + SS_MAP_W && y >= SS_MAP_Y && y < SS_MAP_Y + SS_MAP_H;
                uint16_t top_col = col[0];
                int under_l = top == 4 ? layer[1] : top;
                uint16_t under_c = top == 4 ? col[1] : top_col;
                if (e->panel_ui) { /* the map's layers under the buttons, with the marker as it last was */
                    top = 5, top_col = backdrop;
                    for (int p = 0; p < 4 && top == 5; p++) {
                        for (int bg = 1; bg < 4 && top == 5; bg += 2) {
                            if (enabled[bg] && pr[bg] == p && (ctl & (1u << bg)) && (src[bg][x] & OPAQUE)) top = bg, top_col = src[bg][x];
                        }
                    }
                    under_l = top, under_c = top_col;
                    if (on_panel && (marker_held[y][wx] & OPAQUE)) top = 4, top_col = marker_held[y][wx];
                } else if (on_panel) {
                    marker_now[y][wx] = top == 4 ? top_col | OPAQUE : 0;
                    marker_seen |= top == 4;
                }
                bottom_top.color[y][wx] = top_col & 0x7FFF;
                bottom_top.layer[y][wx] = (uint8_t)top;
                bottom_top.under_color[y][wx] = under_c & 0x7FFF;
                bottom_top.under_layer[y][wx] = (uint8_t)under_l;
            }
            int first = (bldcnt >> layer[0]) & 1, second = (bldcnt >> (8 + layer[1])) & 1;
            int sprite_shows = layer[0] == 4; /* the sprite on top, or seen through a translucent layer on top */
            int weight = 16;    /* the top layer's share, and the colour added (HD sources) */
            uint16_t added = 0;
            int blended = 0;    /* the second layer shows through the top one */
            if (layer[0] == 0 && is3d && a3d[x] < 31 && second) { /* the 3D layer's own translucency */
                blended = 1;
                int ea = (a3d[x] + 1) / 2;
                c = blend(col[0], col[1], ea, 16 - ea), sprite_shows |= layer[1] == 4;
                weight = ea, added = blend(col[1], 0, 16 - ea, 0);
            } else if (layer[0] == 4 && o->alpha[x] != 0xFF && second) {
                blended = 1;
                int ea = o->alpha[x] == 0xFE ? eva : o->alpha[x], eb = o->alpha[x] == 0xFE ? evb : 16 - o->alpha[x];
                c = blend(col[0], col[1], ea, eb);
                weight = ea, added = blend(col[1], 0, eb, 0);
            } else if ((ctl & 0x20) && first) {
                if (effect == 1 && second) {
                    blended = 1;
                    c = blend(col[0], col[1], eva, evb), sprite_shows |= layer[1] == 4;
                    weight = eva, added = blend(col[1], 0, evb, 0);
                } else if (effect == 2) {
                    c = brighten(c, evy, 1);
                    weight = 16 - evy, added = blend(0x7FFF, 0, evy, 0);
                } else if (effect == 3) {
                    c = brighten(c, evy, 0);
                    weight = 16 - evy;
                }
            }
            dst[x] = pass && !e->sel_shift && !(sprite_shows && (pass == 2 ? o->ui[x] || front : o->party[x])) && !still ? 0 : to_rgba(c);
            /* With the world map's clouds a layer of their own, a UI sprite (a place name) is over them, as itself. */
            int ui_top = pass == 2 && e->clouds && sprite_shows && dst[x] && (o->ui[x] || front) && (o->color[x] & OPAQUE);
            if (ui_top) dst[x] = to_rgba(o->color[x] & 0x7FFF);
            if (pass == 2) ui_stays[y * VIDEO_LINE_MAX + x] = dst[x] && !still && (o->ui[x] == 2 || front);
            if (pass == 2 && (o->placed[x] & OPAQUE) && (ctl & 0x10) && !ui_stays[y * VIDEO_LINE_MAX + x]) /* covered */
                ui_placed[y * VIDEO_LINE_MAX + x] = to_rgba(o->placed[x] & 0x7FFF);
            if (!pass && !side && !margin_kept && (side_col(wx) || side_col(vx))) { /* what the screen shows of each BG (repeat_bgs) */
                /* A layer shown through a window alone is an effect's shape, not the room's picture (#135: the tech
                 * tutorial's yellow line, BG0 inside WIN0, at the sides took the room's one colour away and the void beside
                 * the screen went black; and seen there, the void was stale for a frame as the game put BG0 back on its map). */
                int window_only = layer[0] < 4 && (win0 || win1 || winobj) && !(winout >> layer[0] & 1);
                if (layer[0] < 4 && !window_only) e->shown_now |= (uint8_t)(1 << layer[0]);
                if (layer[1] < 4 && blended) e->shown_now |= (uint8_t)(1 << layer[1]);
                if (side_col(wx) && !beyond && !gap && layer[0] != 4 && !window_only) {
                    if (!e->void_now) e->void_now_col = dst[x];
                    e->void_now |= (uint8_t)(1 | (dst[x] != e->void_now_col) << 1);
                }
            }
            if (pass && e->sel_shift) shifted_sprite[y * VIDEO_LINE_MAX + x] = (uint8_t)sprite_shows;
            /* Beyond the room with no layer repeating, the void (void_col) but where a BG of its own is on top. A
             * one-tile overlay blended over the room (the Mammon Machine's glow over its hall) tints the room alone,
             * the margins black; on a text box's lines the margins show it as the frame started (under). */
            int solid = layer[0] < 4 && ((layer[0] < 2 && src[layer[0]] == under[layer[0]] ? e->frame_solid : e->solid_bgs) >> layer[0] & 1);
            int tint = solid && (ctl & 0x20) && first && effect == 1;
            int cut = beyond && !e->repeat_bgs && !(layer[0] < 4 && ((own_bgs | e->radial_bgs) >> layer[0] & 1) && !tint);
            if (cut) dst[x] = pass ? 0 : e->void_col;
            else if (gap && !pass) dst[x] = e->void_col;
            /* The still layer: a pixel of a still BG or the backdrop on top, not blended with a layer that slides. */
            int to_still = !pass && e->still_bgs && !cut && still_layer(e, layer[0]) &&
                           (!blended || still_layer(e, layer[1]));
            if (to_still) still_frame[FROW(e, y) + x] = dst[x], dst[x] = 0;
            if (cloud && !cut) /* the cloud with its share as alpha */
                still_frame[FROW(e, y) + x] = (to_rgba(src[0][x] & 0x7FFF) & 0xFFFFFFu) |
                                              (uint32_t)((bldcnt & 1) && effect == 1 ? eva * 255 / 16 : 255) << 24;
            if (hd) {
                const HdLine *h = layer[0] == 4 ? &o->hd : layer[0] < 4 && src[layer[0]] == bgline[layer[0]] ? &bghd[layer[0]] : NULL;
                uint32_t s = h && (dst[x] || to_still) && !cut ? h->src[x] : 0;
                uint16_t below = found > 1 ? col[1] : backdrop;
                /* What shows there without the top layer: the second blended with the third as the screen blends
                 * them (a translucent cloud over the world map, under a place name: its letters' clear texels showed
                 * the cloud's own colour, a box round each letter as the cloud went by). */
                if (found > 1 && layer[1] < 4 && (ctl & 0x20) && effect == 1 && (bldcnt >> layer[1] & 1) &&
                    (bldcnt >> (8 + layer[2]) & 1))
                    below = blend(col[1], col[2], eva, evb);
                /* Under a sprite: the sprite it covers, when that one is in front of the layer below (a text sprite
                 * on a panel sprite). */
                if (layer[0] == 4 && (o->under[x] & OPAQUE) && (layer[1] > 3 || o->under_prio[x] <= pr[layer[1]]))
                    below = o->under[x] & 0x7FFF;
                VideoHd r = s ? (VideoHd){s, h->pal[x], (uint8_t)weight, added, below} : (VideoHd){0};
                if (ui_top) hd[x] = o->hd.src[x] ? (VideoHd){o->hd.src[x], o->hd.pal[x], 16, 0, 0} : (VideoHd){0};
                else if (to_still) hd_still[FROW(e, y) + x] = r, hd[x] = (VideoHd){0};
                else hd[x] = r;
                if (cloud && !cut) {
                    uint32_t cs = src[0] == bgline[0] ? bghd[0].src[x] : 0;
                    hd_still[FROW(e, y) + x] = cs ? (VideoHd){cs, bghd[0].pal[x], 16, 0, 0} : (VideoHd){0};
                }
            }
        }
        }
    }
    if (e->short_rows && (y < e->room_y0 || y >= e->room_y1)) { /* a band beyond a room shorter than the view */
        for (int x = 0; x < width; x++) out[x] = 0xFF000000u;
        if (e->party) memset(&party_frame[FROW(e, y)], 0, (size_t)width * sizeof *party_frame);
        if (still_used(e)) memset(&still_frame[FROW(e, y)], 0, (size_t)width * sizeof *still_frame);
        if (hd_row) memset(hd_row, 0, (size_t)width * sizeof *hd_row);
        if (hd_on && e->party) memset(&hd_party[FROW(e, y)], 0, (size_t)width * sizeof *hd_party);
        if (hd_on && still_used(e)) memset(&hd_still[FROW(e, y)], 0, (size_t)width * sizeof *hd_still);
    }

advance:
    for (int i = 0; i < 2; i++) {
        e->ref_x[i] += (int16_t)reg16(e, 0x22 + 0x10 * i);
        e->ref_y[i] += (int16_t)reg16(e, 0x26 + 0x10 * i);
    }
    /* Master brightness. */
    uint16_t mb = reg16(e, 0x6C);
    int f = mb & 31, mmode = mb >> 14;
    if (f > 16) f = 16;
    if (f && (mmode == 1 || mmode == 2)) {
        int layers = e->party || e->sel_shift ? 2 : 1;
        for (int pass = 0; pass < layers + still_used(e); pass++) {
            int still = pass == layers; /* the still layer, after the others */
            uint32_t *line = still ? &still_frame[FROW(e, y)] : !pass ? out : e->sel_shift ? &shifted_frame[y * VIDEO_LINE_MAX] : &party_frame[FROW(e, y)];
            VideoHd *hd = !hd_on ? NULL : still ? &hd_still[FROW(e, y)] : !pass ? hd_row : e->sel_shift ? NULL : &hd_party[FROW(e, y)];
            for (int x = 0; hd && x < width; x++) {
                VideoHd *r = &hd[x];
                if (!r->tile) continue;
                r->weight = (uint8_t)(r->weight * (16 - f) >> 4);
                r->added = (uint16_t)(blend(r->added, mmode == 1 ? 0x7FFF : 0, 16 - f, f));
                r->below = brighten(r->below, f, mmode == 1);
            }
            for (int x = 0; x < width; x++) {
                uint32_t p = line[x];
                if (!p) continue; /* transparent (party and still layers, main where the still layer shows) */
                line[x] = master_bright(p, f, mmode);
            }
        }
        for (int x = 0; e->rows && on_screen && x < width; x++) { /* the UI layer */
            VideoHd *r = &hd_ui[y * VIDEO_LINE_MAX + x];
            if (hd_on && r->tile) {
                r->weight = (uint8_t)(r->weight * (16 - f) >> 4);
                r->added = (uint16_t)(blend(r->added, mmode == 1 ? 0x7FFF : 0, 16 - f, f));
                r->below = brighten(r->below, f, mmode == 1);
            }
            uint32_t p = ui_frame[y * VIDEO_LINE_MAX + x];
            if (p) ui_frame[y * VIDEO_LINE_MAX + x] = master_bright(p, f, mmode);
            p = ui_placed[y * VIDEO_LINE_MAX + x];
            if (p) ui_placed[y * VIDEO_LINE_MAX + x] = master_bright(p, f, mmode);
        }
    }
    if (e->track_top) {
        for (int x = 0; x < SCREEN_W; x++) {
            uint32_t p = out[x + m];
            if (e->panel_ui) {
                p = to_rgba(bottom_top.color[y][x]);
                if (f && (mmode == 1 || mmode == 2)) p = master_bright(p, f, mmode);
            }
            bottom_top.rgba[y][x] = p;
        }
    }
}

/* EGG_RENDER_CHECK=1: each line is drawn by render_engine_line_ref (the renderer before the speed-up) and by
 * render_engine_line from the same state, and what they wrote is compared. What a line writes beyond its locals:
 * both Engine structs; its rows (FROW) of frame, party_frame, still_frame, hd_frame, hd_party, hd_still; its row
 * (y * VIDEO_LINE_MAX, screen lines only) of shifted_frame, shifted_sprite, ui_frame, ui_stays, ui_placed, hd_ui;
 * bottom_top's row y; marker_now, marker_held, marker_left, marker_map, marker_seen (the bottom screen's tracked
 * map panel); top_box_now; room_bld, room_bld_seen; and, the line the party layer starts on, party_frame and
 * hd_party above it. hd_cache and radial_pic only memoize what the line reads. */
typedef struct RenderSnap {
    Engine eng;
    uint32_t frame[VIDEO_LINE_MAX], party[VIDEO_LINE_MAX], still[VIDEO_LINE_MAX];
    VideoHd hd_frame[VIDEO_LINE_MAX], hd_party[VIDEO_LINE_MAX], hd_still[VIDEO_LINE_MAX];
    uint32_t shifted[VIDEO_LINE_MAX], ui[VIDEO_LINE_MAX], ui_placed[VIDEO_LINE_MAX];
    uint8_t shifted_sprite[VIDEO_LINE_MAX], ui_stays[VIDEO_LINE_MAX];
    VideoHd hd_ui[VIDEO_LINE_MAX];
    uint16_t bt_color[SCREEN_W];
    uint8_t bt_layer[SCREEN_W];
    uint16_t bt_under_color[SCREEN_W];
    uint8_t bt_under_layer[SCREEN_W];
    uint32_t bt_rgba[SCREEN_W];
    int top_box_now, room_bld_seen[2], marker_seen;
    uint16_t room_bld[2][2];
    uint32_t marker_map;
    int whole_party; /* the party layer may start on this line: party_all, hd_party_all hold the whole layers */
    uint32_t *party_all;
    VideoHd *hd_party_all;
    uint16_t marker_row[SCREEN_W]; /* marker_now's row y (e->track_top) */
    int markers; /* the panel's first line (e->track_top): marker_all holds marker_now, marker_held, marker_left */
    uint16_t (*marker_all)[SCREEN_H][SCREEN_W];
    /* The engines draw at once (engines_apart): only what this engine owns is saved, put back and compared; the
     * other engine is writing the rest. */
    int own, has_party, has_still, has_ui, has_shifted, has_top;
} RenderSnap;

static void snap_alloc(RenderSnap *s) {
    if (s->party_all) return;
    s->party_all = SDL_malloc(sizeof party_frame);
    s->hd_party_all = SDL_malloc(sizeof hd_party);
    s->marker_all = SDL_malloc(3 * sizeof marker_now);
}

static void snap_save(RenderSnap *s, const Engine *e, int y) {
    int w = SCREEN_W + 2 * e->margin, r = FROW(e, y), on = y >= 0 && y < SCREEN_H, l = y * VIDEO_LINE_MAX;
    snap_alloc(s);
    s->eng = *e;
    s->own = engines_apart;
    s->has_party = !s->own || e->party || (e->sliding && !e->rows), s->has_still = !s->own || still_used(e);
    s->has_ui = !s->own || e->rows, s->has_shifted = !s->own || e->sel_shift, s->has_top = !s->own || e->margin;
    memcpy(s->frame, &frame[e->id][r], w * sizeof *frame[0]);
    memcpy(s->hd_frame, &hd_frame[e->id][r], w * sizeof *hd_frame[0]);
    if (s->has_party) memcpy(s->party, &party_frame[r], w * sizeof *party_frame), memcpy(s->hd_party, &hd_party[r], w * sizeof *hd_party);
    if (s->has_still) memcpy(s->still, &still_frame[r], w * sizeof *still_frame), memcpy(s->hd_still, &hd_still[r], w * sizeof *hd_still);
    if (on) {
        if (s->has_shifted) memcpy(s->shifted, &shifted_frame[l], w * sizeof *shifted_frame), memcpy(s->shifted_sprite, &shifted_sprite[l], w);
        if (s->has_ui) {
            memcpy(s->ui, &ui_frame[l], w * sizeof *ui_frame);
            memcpy(s->ui_placed, &ui_placed[l], w * sizeof *ui_placed);
            memcpy(s->ui_stays, &ui_stays[l], w);
            memcpy(s->hd_ui, &hd_ui[l], w * sizeof *hd_ui);
        }
        if (!s->own || e->track_top) {
            memcpy(s->bt_color, bottom_top.color[y], sizeof s->bt_color);
            memcpy(s->bt_layer, bottom_top.layer[y], sizeof s->bt_layer);
            memcpy(s->bt_under_color, bottom_top.under_color[y], sizeof s->bt_under_color);
            memcpy(s->bt_under_layer, bottom_top.under_layer[y], sizeof s->bt_under_layer);
            memcpy(s->bt_rgba, bottom_top.rgba[y], sizeof s->bt_rgba);
        }
    }
    if (s->has_top) s->top_box_now = top_box_now;
    if (!s->own || e->track_top) s->marker_seen = marker_seen, s->marker_map = marker_map;
    memcpy(s->room_bld, room_bld, sizeof room_bld);
    memcpy(s->room_bld_seen, room_bld_seen, sizeof room_bld_seen);
    s->whole_party = s->has_party && !e->party && e->sliding && !e->rows; /* the condition under which the line may start it */
    if (s->whole_party) memcpy(s->party_all, party_frame, sizeof party_frame), memcpy(s->hd_party_all, hd_party, sizeof hd_party);
    s->markers = e->track_top && y == SS_MAP_Y;
    if (on && e->track_top) memcpy(s->marker_row, marker_now[y], sizeof s->marker_row);
    if (s->markers) {
        memcpy(s->marker_all[0], marker_now, sizeof marker_now);
        memcpy(s->marker_all[1], marker_held, sizeof marker_held);
        memcpy(s->marker_all[2], marker_left, sizeof marker_left);
    }
}

static void snap_restore(const RenderSnap *s, Engine *e, int y) {
    int w = SCREEN_W + 2 * s->eng.margin, r = FROW(&s->eng, y), on = y >= 0 && y < SCREEN_H, l = y * VIDEO_LINE_MAX;
    *e = s->eng;
    if (s->whole_party) memcpy(party_frame, s->party_all, sizeof party_frame), memcpy(hd_party, s->hd_party_all, sizeof hd_party);
    if (s->markers) {
        memcpy(marker_now, s->marker_all[0], sizeof marker_now);
        memcpy(marker_held, s->marker_all[1], sizeof marker_held);
        memcpy(marker_left, s->marker_all[2], sizeof marker_left);
    }
    if (on && s->eng.track_top) memcpy(marker_now[y], s->marker_row, sizeof s->marker_row);
    memcpy(&frame[e->id][r], s->frame, w * sizeof *frame[0]);
    memcpy(&hd_frame[e->id][r], s->hd_frame, w * sizeof *hd_frame[0]);
    if (s->has_party) memcpy(&party_frame[r], s->party, w * sizeof *party_frame), memcpy(&hd_party[r], s->hd_party, w * sizeof *hd_party);
    if (s->has_still) memcpy(&still_frame[r], s->still, w * sizeof *still_frame), memcpy(&hd_still[r], s->hd_still, w * sizeof *hd_still);
    int track = !s->own || s->eng.track_top;
    if (on) {
        if (s->has_shifted) memcpy(&shifted_frame[l], s->shifted, w * sizeof *shifted_frame), memcpy(&shifted_sprite[l], s->shifted_sprite, w);
        if (s->has_ui) {
            memcpy(&ui_frame[l], s->ui, w * sizeof *ui_frame);
            memcpy(&ui_placed[l], s->ui_placed, w * sizeof *ui_placed);
            memcpy(&ui_stays[l], s->ui_stays, w);
            memcpy(&hd_ui[l], s->hd_ui, w * sizeof *hd_ui);
        }
        if (track) {
            memcpy(bottom_top.color[y], s->bt_color, sizeof s->bt_color);
            memcpy(bottom_top.layer[y], s->bt_layer, sizeof s->bt_layer);
            memcpy(bottom_top.under_color[y], s->bt_under_color, sizeof s->bt_under_color);
            memcpy(bottom_top.under_layer[y], s->bt_under_layer, sizeof s->bt_under_layer);
            memcpy(bottom_top.rgba[y], s->bt_rgba, sizeof s->bt_rgba);
        }
    }
    if (s->has_top) top_box_now = s->top_box_now;
    if (track) marker_seen = s->marker_seen, marker_map = s->marker_map;
    /* the engine's own (indexed by engine): the other's, being drawn, is left alone */
    for (int k = 0; k < 2; k++) {
        if (s->own && k != e->id) continue;
        room_bld[k][0] = s->room_bld[k][0], room_bld[k][1] = s->room_bld[k][1], room_bld_seen[k] = s->room_bld_seen[k];
    }
}

static int hd_differs(const VideoHd *a, const VideoHd *b) {
    return a->tile != b->tile || a->pal != b->pal || a->weight != b->weight || a->added != b->added || a->below != b->below;
}

/* 1 when what the line wrote differs from ref (taken after the reference drew it); what: the first difference. */
static int snap_diff(const RenderSnap *ref, const Engine *e, int y, char *what, size_t n) {
    static RenderSnap now_by[2]; /* by engine: the two may be checked at once */
    RenderSnap *nowp = &now_by[e->id];
#define now (*nowp)
    snap_save(&now, e, y);
    int w = SCREEN_W + 2 * e->margin, on = y >= 0 && y < SCREEN_H;
#define DIFF_ROW(name, arr, fmt)                                                                                  \
    for (int x = 0; x < w; x++)                                                                                   \
        if (now.arr[x] != ref->arr[x]) {                                                                          \
            SDL_snprintf(what, n, name " col %d: ref " fmt " new " fmt, x, ref->arr[x], now.arr[x]);             \
            return 1;                                                                                             \
        }
    DIFF_ROW("frame", frame, "%08x")
    if (ref->has_party) DIFF_ROW("party", party, "%08x")
    if (ref->has_still) DIFF_ROW("still", still, "%08x")
    for (int x = 0; x < w; x++) {
        const char *b = hd_differs(&now.hd_frame[x], &ref->hd_frame[x])                ? "hd_frame"
                        : ref->has_party && hd_differs(&now.hd_party[x], &ref->hd_party[x]) ? "hd_party"
                        : ref->has_still && hd_differs(&now.hd_still[x], &ref->hd_still[x]) ? "hd_still"
                        : on && ref->has_ui && hd_differs(&now.hd_ui[x], &ref->hd_ui[x])    ? "hd_ui"
                                                                                       : NULL;
        if (b) {
            SDL_snprintf(what, n, "%s col %d", b, x);
            return 1;
        }
    }
    if (on) {
        if (ref->has_shifted) DIFF_ROW("shifted", shifted, "%08x")
        if (ref->has_ui) DIFF_ROW("ui", ui, "%08x")
        if (ref->has_ui) DIFF_ROW("ui_placed", ui_placed, "%08x")
        if (ref->has_shifted) DIFF_ROW("shifted_sprite", shifted_sprite, "%02x")
        if (ref->has_ui) DIFF_ROW("ui_stays", ui_stays, "%02x")
        if (e->track_top && memcmp(now.marker_row, ref->marker_row, sizeof now.marker_row)) {
            SDL_snprintf(what, n, "marker_now row");
            return 1;
        }
        if ((!ref->own || e->track_top) &&
            (memcmp(now.bt_color, ref->bt_color, sizeof now.bt_color) || memcmp(now.bt_layer, ref->bt_layer, sizeof now.bt_layer) ||
             memcmp(now.bt_under_color, ref->bt_under_color, sizeof now.bt_under_color) ||
             memcmp(now.bt_under_layer, ref->bt_under_layer, sizeof now.bt_under_layer) ||
             memcmp(now.bt_rgba, ref->bt_rgba, sizeof now.bt_rgba))) {
            SDL_snprintf(what, n, "bottom_top row");
            return 1;
        }
    }
#undef DIFF_ROW
    if (memcmp(&now.eng, &ref->eng, sizeof now.eng)) {
        const uint8_t *a = (const uint8_t *)&ref->eng, *b = (const uint8_t *)&now.eng;
        size_t k = 0;
        while (a[k] == b[k]) k++;
        SDL_snprintf(what, n, "Engine byte %u: ref %02x new %02x", (unsigned)k, a[k], b[k]);
        return 1;
    }
    int track = !ref->own || e->track_top, k = e->id;
    if ((ref->has_top && now.top_box_now != ref->top_box_now) || (track && (now.marker_seen != ref->marker_seen || now.marker_map != ref->marker_map)) ||
        (!ref->own ? memcmp(now.room_bld, ref->room_bld, sizeof now.room_bld) || memcmp(now.room_bld_seen, ref->room_bld_seen, sizeof now.room_bld_seen)
                   : memcmp(now.room_bld[k], ref->room_bld[k], sizeof now.room_bld[k]) || now.room_bld_seen[k] != ref->room_bld_seen[k])) {
        SDL_snprintf(what, n, "line statics (top_box_now, marker_seen, marker_map, room_bld)");
        return 1;
    }
    if (ref->whole_party) {
        int bad = memcmp(party_frame, ref->party_all, sizeof party_frame) != 0;
        for (size_t k = 0; !bad && k < SDL_arraysize(hd_party); k++) bad = hd_differs(&hd_party[k], &ref->hd_party_all[k]);
        if (bad) {
            SDL_snprintf(what, n, "party layer above the line");
            return 1;
        }
    }
    if (ref->markers && (memcmp(marker_now, ref->marker_all[0], sizeof marker_now) || memcmp(marker_held, ref->marker_all[1], sizeof marker_held) ||
                         memcmp(marker_left, ref->marker_all[2], sizeof marker_left))) {
        SDL_snprintf(what, n, "marker arrays");
        return 1;
    }
    return 0;
#undef now
}

void sampler_start(void); /* sampler.c: EGG_SAMPLE (renderer speed-up work, removed with the check) */
static int check_lines_by[2], check_bad_by[2]; /* by engine: the two may be checked at once */
static SDL_AtomicInt check_logged;
static uint64_t check_ref_by[2], check_new_by[2]; /* time in each renderer, same lines */

/* Draws one engine line, checked against the reference when EGG_RENDER_CHECK is set. */
static void draw_engine_line(Engine *e, int y, uint32_t *out) {
    if (!render_check) {
        render_engine_line(e, y, out);
        return;
    }
    static RenderSnap before_by[2], ref_after_by[2]; /* by engine: the two may be checked at once */
    RenderSnap *bp = &before_by[e->id], *ap = &ref_after_by[e->id];
#define before (*bp)
#define ref_after (*ap)
    snap_save(&before, e, y);
    uint64_t t0 = SDL_GetPerformanceCounter();
    render_engine_line_ref(e, y, out);
    check_ref_by[e->id] += SDL_GetPerformanceCounter() - t0;
    snap_save(&ref_after, e, y);
    if (before.whole_party && !ref_after.whole_party) { /* the reference started the party layer on this line */
        ref_after.whole_party = 1;
        memcpy(ref_after.party_all, party_frame, sizeof party_frame), memcpy(ref_after.hd_party_all, hd_party, sizeof hd_party);
    }
    snap_restore(&before, e, y);
    t0 = SDL_GetPerformanceCounter();
    render_engine_line(e, y, out);
    check_new_by[e->id] += SDL_GetPerformanceCounter() - t0;
    char what[160];
    check_lines_by[e->id]++;
    if (snap_diff(&ref_after, e, y, what, sizeof what)) {
        check_bad_by[e->id]++;
        if (SDL_AddAtomicInt(&check_logged, 1) < 20) rt_log("render check: engine %d line %d: %s", e->id, y, what);
    }
#undef before
#undef ref_after
}


/* Draws engine e's rows of line (the rows above and below the screen at its first and last lines). */
static void draw_engine_rows(Engine *e, int line) {
    int y0 = line ? line : -e->rows, y1 = line + (line == SCREEN_H - 1 ? e->rows : 0);
    for (int y = y0; y <= y1; y++) {
        if (y < e->draw_y0 || y > e->draw_y1) { /* not read (bottom_rows): its affine BGs move on as drawn */
            for (int i = 0; i < 2; i++)
                e->ref_x[i] += (int16_t)reg16(e, 0x22 + 0x10 * i), e->ref_y[i] += (int16_t)reg16(e, 0x26 + 0x10 * i);
            continue;
        }
        /* A row drawn as another line (effect_rows): with what the game's HDMA writes for that line. So is line 0:
         * its entry is written at line 262's HBlank, and the game's frame may write the register after it (the 600 AD
         * world map's fog, BG0's scroll set line by line: line 0 at the frame's own scroll, out of its wave).
         * A text box's line is always its own: the box is the game's, not the effect's (Magus's flashback in Lavos's
         * room, location 0x1a7: the water's ripple stretched as a band over the rows, the box's lines took the ripple's
         * BG0 scroll from the band's lines, its text squashed and sliding out of the box). */
        int own = y >= 0 && y < SCREEN_H && ((reg16(e, 0x08) != e->frame_bg[0][0] && box_bg(e, 0)) || (reg16(e, 0x0A) != e->frame_bg[1][0] && box_bg(e, 1)));
        int as = own ? y : row_line(e, y), hdma = as != line || as == 0;
        static WsHdmaSaved saved;
        if (hdma) ws_hdma_line(as, &saved);
        PROF(e->id ? PROF_LINE_B : PROF_LINE_A, draw_engine_line(e, y, &frame[e->id][FROW(e, y)]));
        if (hdma) ws_hdma_restore(&saved);
    }
}

/* The two engines draw a line at once, the bottom screen's on the side thread (strips_side), when they write
 * nothing in common: each owns its Engine, its frame rows, its line buffers and strip pool; the outputs one engine
 * alone writes on a frame (the margins' and the party, still, UI and shifted layers, the tracked top layer) are
 * that engine's while the other has none of them (EGG_RENDER_CHECK then saves and compares each engine's alone).
 * Not on a line with rows drawn as another line (ws_hdma_line writes the registers both read). */

static int frame_apart(void) {
    const Engine *a = &engines[0], *b = &engines[1];
#define BOTH(f) (a->f && b->f)
    return !BOTH(margin) && !BOTH(rows) && !BOTH(party) && !BOTH(still_bgs) && !BOTH(clouds) && !BOTH(sel_shift) &&
           !BOTH(track_top) && !BOTH(band_rows);
#undef BOTH
}

/* The line has engine e's own row alone, drawn with its own registers. */
static int own_rows(const Engine *e, int line) {
    if (line == SCREEN_H - 1 && e->rows) return 0;
    return row_line(e, line) == line;
}

/* Frame skip: a skipped frame runs the game (its lines' events, its interrupts) but draws nothing and presents
 * nothing; the window keeps the last picture, the camera's step to the next drawn frame spans both. Auto skips a
 * frame begun SKIP_LAG lines or more behind the host clock (a phone that cannot draw 60 frames a second: drawn, the
 * game ran slower than the clock, its time dropped), up to SKIP_RUN in a row; a fixed count, n of every n + 1. */
enum { SKIP_LAG = 96, SKIP_RUN = 3 };
static SDL_AtomicInt frameskip_mode;
static int skip_frame, skip_run; /* this frame is skipped; frames skipped in a row */

void video_set_frameskip(int mode) { SDL_SetAtomicInt(&frameskip_mode, mode); }

/* The Epoch's time travel screen opening in fast forward: the scene loads behind a black screen (master brightness),
 * the game busy every frame, and at 2x drawing left it almost no time: black 0.8 s instead of 0.07 s (#141). Nothing
 * shows in those frames, so they are not drawn, after the first black one and up to SKIP_RUN in a row. This scene's
 * alone: skipping frames through all of fast forward made it choppy (#127). */
static int ages_loading(void) {
    static int was_black;
    int black = sched_speed() > 1 && (io_get16(0x6C) & 0xC01F) == 0x8010 && (io_get16(0x106C) & 0xC01F) == 0x8010 && ss_in_ages();
    int loading = black && was_black && skip_run < SKIP_RUN;
    was_black = black;
    return loading;
}

static int frame_skipped(void) {
    int mode = SDL_GetAtomicInt(&frameskip_mode);
    int skip = mode == 1 ? skip_run < SKIP_RUN && sched_video_lag() >= SKIP_LAG : mode >= 2 && skip_run < mode - 1;
    if (ages_loading()) skip = 1;
    skip_run = skip ? skip_run + 1 : 0;
    return skip;
}

static void side_line(void *ctx) { /* on the side thread, or on the game's where that one did not begin (strips.c) */
    int lane = prof_lane;
    prof_lane = 1;
    draw_engine_rows(&engines[1], *(const int *)ctx);
    prof_lane = lane;
}

void video_render_line(int line) {
    if (line == 0) gx_frame_start(), skip_frame = frame_skipped();
    if (skip_frame) return;
    if (line == 0) sampler_start();
    if (line == 0) hd_on = gfxmod_hd_scale() > 0;
    if (line && engines_apart && own_rows(&engines[0], line) && own_rows(&engines[1], line) && strips_side(side_line, &line)) {
        draw_engine_rows(&engines[0], line);
        strips_side_wait();
        return;
    }
    for (int i = 0; i < 2; i++) {
        Engine *e = &engines[i];
        if (line == 0) PROF(PROF_FRAME_START, engine_frame_start(e));
        draw_engine_rows(e, line);
    }
    if (line == 0) engines_apart = frame_apart();
}

void video_set_fill_sides(int on) { SDL_SetAtomicInt(&fill_sides, on); }
void video_set_steam_edges(int on) { SDL_SetAtomicInt(&steam_edges, on); }

void video_set_track_bottom(int on) { SDL_SetAtomicInt(&track_bottom, on); }
void video_set_bottom_shown(int on) { SDL_SetAtomicInt(&bottom_hidden, !on); }

const VideoBottomTop *video_bottom_top(void) { return &shown_bottom_top; }

int video_box_top(void) { return engines[(io_get16(0x304) >> 15) & 1 ? 0 : 1].box_top; }

void video_set_wide_margin(int margin) { SDL_SetAtomicInt(&wide_margin, SDL_clamp(margin, 0, VIDEO_MARGIN_MAX)); }

void video_set_zoom_cap(int rows) { SDL_SetAtomicInt(&zoom_cap, rows); }
int video_zoom_cap(void) { return SDL_GetAtomicInt(&zoom_cap); }

void video_set_zoom(int rows, int margin) {
    SDL_SetAtomicInt(&zoom_margin, SDL_clamp(margin, 0, VIDEO_MARGIN_MAX));
    SDL_SetAtomicInt(&zoom_rows, SDL_clamp(rows, 0, (VIDEO_ROWS_MAX - SCREEN_H) / 2));
}

/* Zoomed out with the smaller text, the UI layer as tall as the picture: the DS screen's 192 rows in its middle, but
 * a box in the screen's upper half (its rows together with the sprites on them, such as the battle's panels and the
 * hand of a box's choices) at the top of the view and one in the lower half at its bottom, where the DS screen has
 * them; a box across the middle stays. Left in the middle, the boxes covered the room around the party, the view's
 * edges empty. The numbers placed at an actor ("Miss!", damage) stay over it. shown: the view's rows above and below
 * the screen (rows less the guard rows of camera smoothing). */
static void ui_to_edges(int w, int rows, int shown) {
    static uint8_t moves[SCREEN_H];
    for (int y = 0; y < SCREEN_H; y++) {
        moves[y] = 0;
        for (int x = 0; x < w && !moves[y]; x++) moves[y] = ui_frame[y * VIDEO_LINE_MAX + x] && !ui_stays[y * VIDEO_LINE_MAX + x];
    }
    memset(present_ui, 0, (size_t)w * (SCREEN_H + 2 * rows) * 4);
    if (hd_on) memset(present_hd_ui, 0, (size_t)w * (SCREEN_H + 2 * rows) * sizeof *present_hd_ui);
    for (int y0 = 0, y1; y0 < SCREEN_H; y0 = y1) {
        for (y1 = y0 + 1; y1 < SCREEN_H && moves[y1] == moves[y0]; y1++) {}
        int dy = !moves[y0] ? 0 : y1 <= SCREEN_H / 2 ? -shown : y0 >= SCREEN_H / 2 ? shown : 0; /* the band y0..y1-1 */
        for (int y = y0; y < y1; y++) {
            const uint32_t *src = &ui_frame[y * VIDEO_LINE_MAX];
            const uint8_t *stays = &ui_stays[y * VIDEO_LINE_MAX];
            uint32_t *to = &present_ui[(y + rows + dy) * w], *at = &present_ui[(y + rows) * w];
            const VideoHd *hd = &hd_ui[y * VIDEO_LINE_MAX];
            VideoHd *hd_to = &present_hd_ui[(y + rows + dy) * w], *hd_at = &present_hd_ui[(y + rows) * w];
            for (int x = 0; x < w; x++) {
                if (!src[x]) continue;
                (stays[x] ? at : to)[x] = src[x];
                if (hd_on) (stays[x] ? hd_at : hd_to)[x] = hd[x];
            }
        }
    }
    for (int y = 0; y < SCREEN_H; y++) {
        const uint32_t *placed = &ui_placed[y * VIDEO_LINE_MAX];
        uint32_t *at = &present_ui[(y + rows) * w];
        for (int x = 0; x < w; x++) {
            if (!placed[x]) continue;
            at[x] = placed[x];
            if (hd_on) present_hd_ui[(y + rows) * w + x] = (VideoHd){0};
        }
    }
}

void video_end_frame(void) {
    if (skip_frame) return; /* frame skip: nothing drawn, nothing new shown */
    static int log_frames;
    if ((render_check || render_profile) && ++log_frames == 60) {
        log_frames = 0;
        if (render_check) {
            uint64_t ref_t = check_ref_by[0] + check_ref_by[1], new_t = check_new_by[0] + check_new_by[1];
            rt_log("render check: %d lines, %d mismatching, new/ref time %.3f (engines at once: %s)", check_lines_by[0] + check_lines_by[1],
                   check_bad_by[0] + check_bad_by[1], ref_t ? (double)new_t / (double)ref_t : 0.0, engines_apart ? "yes" : "no");
            check_lines_by[0] = check_lines_by[1] = check_bad_by[0] = check_bad_by[1] = 0;
            check_ref_by[0] = check_ref_by[1] = check_new_by[0] = check_new_by[1] = 0;
        }
        if (render_profile) {
            double us = 1e6 / (double)SDL_GetPerformanceFrequency();
            for (int k = 0; k < PROF_COUNT; k++) prof_by[0][k] += prof_by[1][k]; /* both threads' time */
            rt_log("render profile: us/s bg %d objs %d mix %d lineA %d lineB %d framestart %d", (int)(prof[PROF_BG] * us),
                   (int)(prof[PROF_OBJS] * us), (int)(prof[PROF_MIX] * us), (int)(prof[PROF_LINE_A] * us),
                   (int)(prof[PROF_LINE_B] * us), (int)(prof[PROF_FRAME_START] * us));
            SDL_memset(prof_by, 0, sizeof prof_by);
        }
    }
    /* POWCNT1 bit 15: engine A on the top screen. */
    int a_top = (io_get16(0x304) >> 15) & 1;
    const uint32_t *ft = frame[a_top ? 0 : 1], *fb = frame[a_top ? 1 : 0];
    const Engine *eb = &engines[a_top ? 1 : 0];
    const Engine *et = &engines[a_top ? 0 : 1];
    int m = et->margin, mb = eb->margin, w = SCREEN_W + 2 * m;
    int rows = et->rows, h = SCREEN_H + 2 * rows; /* the top screen's picture, with the zoom out's rows */
    SDL_LockMutex(present_lock);
    for (int y = 0; y < SCREEN_H; y++) {
        memcpy(&present[0][y * SCREEN_W], &ft[(y + rows) * VIDEO_LINE_MAX + m], SCREEN_W * 4);
        memcpy(&present[1][y * SCREEN_W], &fb[y * VIDEO_LINE_MAX + mb], SCREEN_W * 4);
    }
    for (int y = 0; y < h; y++) memcpy(&present_wide[y * w], &ft[y * VIDEO_LINE_MAX], (size_t)w * 4);
    present_shifted_on = eb->sel_shift && mb == m; /* as wide as the top screen's (the margin read for each) */
    for (int y = 0; present_shifted_on && y < SCREEN_H; y++) {
        memcpy(&present_shifted[y * w], &shifted_frame[y * VIDEO_LINE_MAX], (size_t)w * 4);
        memcpy(&present_shifted_sprite[y * w], &shifted_sprite[y * VIDEO_LINE_MAX], (size_t)w);
    }
    int main_from;
    present_main_w = ss_compose(present_main, present[0], present[1], present_wide, w, h, present_shifted_on ? present_shifted : NULL,
                                present_shifted_sprite, &main_from, present_origin, present_under, &present_taps);
    present_from = main_from;
    present_main_h = main_from == SS_FROM_WIDE ? h : SCREEN_H;
    present_party_on = et->party && present_main_w == w; /* the field: main is the wide picture */
    for (int y = 0; present_party_on && y < h; y++) {
        memcpy(&present_party[y * w], &party_frame[y * VIDEO_LINE_MAX], (size_t)w * 4);
    }
    present_still_on = still_used(et) && present_main_w == w;
    present_still_over = et->clouds, present_still_x = et->clouds_x, present_still_y = et->clouds_y;
    for (int y = 0; present_still_on && y < h; y++) {
        memcpy(&present_still[y * w], &still_frame[y * VIDEO_LINE_MAX], (size_t)w * 4);
    }
    present_ui_on = rows && present_main_h == h;
    present_ui_h = present_ui_on && SDL_GetAtomicInt(&ui_edges) ? h : SCREEN_H;
    if (present_ui_h == SCREEN_H) {
        for (int y = 0; present_ui_on && y < SCREEN_H; y++) {
            memcpy(&present_ui[y * w], &ui_frame[y * VIDEO_LINE_MAX], (size_t)w * 4);
            if (hd_on) memcpy(&present_hd_ui[y * w], &hd_ui[y * VIDEO_LINE_MAX], (size_t)w * sizeof *hd_ui);
        }
    } else {
        ui_to_edges(w, rows, SDL_max(rows - (SDL_GetAtomicInt(&party_wanted) ? VIDEO_SLIDE_ROWS : 0), 0));
    }
    present_hd_on = hd_on;
    if (hd_on) {
        const VideoHd *ht = hd_frame[a_top ? 0 : 1], *hb = hd_frame[a_top ? 1 : 0];
        for (int y = 0; y < SCREEN_H; y++) {
            memcpy(&present_hd[0][y * SCREEN_W], &ht[(y + rows) * VIDEO_LINE_MAX + m], SCREEN_W * sizeof *ht);
            memcpy(&present_hd[1][y * SCREEN_W], &hb[y * VIDEO_LINE_MAX + mb], SCREEN_W * sizeof *hb);
            for (int x = 0; x < SCREEN_W; x++) { /* no sources under the runtime's texts (ss_compose) */
                if (present[1][y * SCREEN_W + x] != fb[y * VIDEO_LINE_MAX + mb + x]) present_hd[1][y * SCREEN_W + x] = (VideoHd){0};
                if (present[0][y * SCREEN_W + x] != ft[(y + rows) * VIDEO_LINE_MAX + m + x]) present_hd[0][y * SCREEN_W + x] = (VideoHd){0};
            }
        }
        for (int y = 0; y < h; y++) {
            memcpy(&present_hd_wide[y * w], &ht[y * VIDEO_LINE_MAX], (size_t)w * sizeof *ht);
            if (present_party_on) memcpy(&present_hd_party[y * w], &hd_party[y * VIDEO_LINE_MAX], (size_t)w * sizeof *hd_party);
            if (present_still_on) memcpy(&present_hd_still[y * w], &hd_still[y * VIDEO_LINE_MAX], (size_t)w * sizeof *hd_still);
        }
        /* The main screen: a straight copy of one of them (ss_compose), its pixels' sources where they are as there
         * (not under the runtime's texts). */
        const uint32_t *from = main_from == SS_FROM_WIDE ? present_wide : main_from == SS_FROM_TOP ? present[0]
                               : main_from == SS_FROM_BOTTOM ? present[1] : NULL;
        const VideoHd *from_hd = main_from == SS_FROM_WIDE ? present_hd_wide : main_from == SS_FROM_TOP ? present_hd[0] : present_hd[1];
        for (int i = 0; i < present_main_w * present_main_h; i++) {
            present_hd_main[i] = from && present_main[i] == from[i] ? from_hd[i] : (VideoHd){0};
        }
        /* Put together from both (the one-screen menus): each pixel's sources where it was taken from, while it is
         * still that colour. */
        if (!from && present_main_w == SCREEN_W && present_main_h == SCREEN_H) {
            enum { N = SCREEN_W * SCREEN_H };
            for (int i = 0; i < N; i++) {
                int32_t o = present_origin[i];
                if (o < 0) continue;
                const uint32_t *px = o < N ? present[0] : present[1];
                const VideoHd *src = o < N ? present_hd[0] : present_hd[1];
                if (present_main[i] != px[o % N]) continue;
                present_hd_main[i] = src[o % N];
                uint32_t u = present_under[i]; /* ABGR8888 to BGR555 */
                if (u) present_hd_main[i].below = (uint16_t)((u >> 3 & 31) | (u >> 11 & 31) << 5 | (u >> 19 & 31) << 10);
            }
        }
        memcpy(present_palette, rt_palette, sizeof present_palette);
        hd_stamp++;
    }
    present_bottom_top_on = eb->track_top;
    if (eb->track_top) {
        for (int i = 0; i < 256; i++) bottom_top.palette[i] = pal16(eb->pal + (uint32_t)i * 2) & 0x7FFF;
        bottom_top.bg3_hofs = reg16(eb, 0x1C) & 0x1FF, bottom_top.bg3_vofs = reg16(eb, 0x1E) & 0x1FF;
        present_bottom_top = bottom_top;
        if (marker_seen && !eb->panel_ui && memcmp(marker_now, marker_left, sizeof marker_now) != 0) {
            memcpy(marker_held, marker_now, sizeof marker_held);
        }
    }
    present_dx = frame_dx, present_dy = frame_dy, present_cut = frame_cut;
    present_time = SDL_GetTicksNS();
    present_serial++;
    SDL_BroadcastCondition(present_cond);
    SDL_UnlockMutex(present_lock);
}

int video_copy_frame(uint32_t *top, uint32_t *bottom, uint32_t *main, int *main_h, uint32_t *party, int *party_on, uint32_t *still,
                     int *still_on, VideoStill *still_at, uint32_t *ui, int *ui_on, VideoHdFrame *hd) {
    SDL_LockMutex(present_lock);
    memcpy(top, present[0], sizeof present[0]);
    memcpy(bottom, present[1], sizeof present[1]);
    int w = present_main_w, h = *main_h = present_main_h;
    memcpy(main, present_main, (size_t)w * h * 4);
    *ui_on = present_ui_on;
    if (present_ui_on) memcpy(ui, present_ui, (size_t)w * present_ui_h * 4);
    if (present_bottom_top_on) shown_bottom_top = present_bottom_top;
    *party_on = present_party_on;
    if (present_party_on) memcpy(party, present_party, (size_t)w * h * 4);
    *still_on = present_still_on;
    *still_at = (VideoStill){present_still_over, present_still_x, present_still_y};
    if (present_still_on) memcpy(still, present_still, (size_t)w * h * 4);
    if (hd && (hd->on = present_hd_on)) {
        memcpy(hd->top, present_hd[0], sizeof present_hd[0]);
        memcpy(hd->bottom, present_hd[1], sizeof present_hd[1]);
        memcpy(hd->main, present_hd_main, (size_t)w * h * sizeof *present_hd_main);
        if (present_party_on) memcpy(hd->party, present_hd_party, (size_t)w * h * sizeof *present_hd_party);
        if (present_still_on) memcpy(hd->still, present_hd_still, (size_t)w * h * sizeof *present_hd_still);
        if (present_ui_on) memcpy(hd->ui, present_hd_ui, (size_t)w * present_ui_h * sizeof *present_hd_ui);
        memcpy(hd->palette, present_palette, sizeof present_palette);
    }
    SDL_UnlockMutex(present_lock);
    return w;
}

void video_wait_frame(uint64_t serial, uint64_t until_ns) {
    SDL_LockMutex(present_lock);
    for (Uint64 t; present_serial == serial && (t = SDL_GetTicksNS()) < until_ns;) {
        Sint32 ms = (Sint32)SDL_min((until_ns - t + SDL_NS_PER_MS - 1) / SDL_NS_PER_MS, 1000);
        if (!present_cond) SDL_UnlockMutex(present_lock), SDL_Delay((Uint32)ms), SDL_LockMutex(present_lock);
        else SDL_WaitConditionTimeout(present_cond, present_lock, ms);
    }
    SDL_UnlockMutex(present_lock);
}

uint64_t video_frame_serial(int *camera_dx, int *camera_dy, int *cut, uint64_t *time_ns) {
    SDL_LockMutex(present_lock);
    uint64_t s = present_serial;
    *camera_dx = present_dx, *camera_dy = present_dy, *cut = present_cut, *time_ns = present_time;
    SDL_UnlockMutex(present_lock);
    return s;
}

void video_state(RtStateIO *s) {
    for (int i = 0; i < 2; i++) {
        RT_STATE(s, engines[i].ref_x);
        RT_STATE(s, engines[i].ref_y);
        RT_STATE(s, engines[i].ref_reload);
    }
    if (rt_state_loading(s)) {
        video_vramcnt_written(); /* VRAM bank mapping follows the restored VRAMCNT */
        camera_known = read_known = 0; /* no camera motion across the load */
    }
}

int video_main_tap(int x, int y, int *bx, int *by) {
    enum { N = SCREEN_W * SCREEN_H, REACH = 10 };
    int got = SS_TAP_NONE;
    if (!present_lock || x < 0 || y < 0 || x >= SCREEN_W || y >= SCREEN_H) return got;
    SDL_LockMutex(present_lock);
    for (int i = 0; i < present_taps.n; i++) {
        const SsTap *t = &present_taps.tap[i];
        if (x >= t->x0 && x < t->x1 && y >= t->y0 && y < t->y1) {
            got = t->action, *bx = t->bx, *by = t->by;
            if (got == SS_TAP_DRAG) *bx = x, *by = y;
            if (got == SS_TAP_LIST) *bx = x, *by = y + t->by;
            break;
        }
    }
    if (got == SS_TAP_NONE && present_main_w == SCREEN_W && present_main_h == SCREEN_H) {
        if (present_from == SS_FROM_BOTTOM) {
            got = SS_TAP_TOUCH, *bx = x, *by = y;
        } else if (present_from == SS_FROM_TOP && !ss_pad_wanted()) {
            /* Nothing of the bottom screen shown, and no pad: the game waits on a touch anywhere ("Touch the Touch
             * Screen or press the A Button", whose last page takes no A): the tap touches the bottom screen's centre. */
            got = SS_TAP_TOUCH, *bx = SCREEN_W / 2, *by = SCREEN_H / 2;
        } else if (present_from == SS_FROM_NONE) {
            /* The nearest pixel taken from the bottom screen, still that colour (not drawn over), within reach: the
             * tap moved as that pixel was (a finger on a label's letters, or between them, touches the button). */
            int best = REACH * REACH + 1;
            for (int dy = -REACH; dy <= REACH; dy++) {
                int yy = y + dy;
                if (yy < 0 || yy >= SCREEN_H) continue;
                for (int dx = -REACH; dx <= REACH; dx++) {
                    int xx = x + dx, d = dx * dx + dy * dy;
                    if (xx < 0 || xx >= SCREEN_W || d >= best) continue;
                    int32_t o = present_origin[yy * SCREEN_W + xx];
                    if (o < N || present_main[yy * SCREEN_W + xx] != present[1][o - N]) continue;
                    best = d;
                    *bx = SDL_clamp((o - N) % SCREEN_W - dx, 0, SCREEN_W - 1);
                    *by = SDL_clamp((o - N) / SCREEN_W - dy, 0, SCREEN_H - 1);
                    got = SS_TAP_TOUCH;
                }
            }
        }
    }
    SDL_UnlockMutex(present_lock);
    return got;
}

