/* Widescreen for the field: fills the background map columns the widened view shows beyond the DS screen.
 *
 * The field keeps each background in a 512x256 map used as a ring (64 x 32 tiles, scrolled with BGxHOFS /
 * BGxVOFS), and the game only keeps the 34 columns around the 4:3 view current: when the camera moves one tile,
 * the scroll handler (ov004 0x0213bcb0 and its counterparts) generates the entering column from the room map into
 * a staging buffer (per layer: ov004 0x02137144, 0x02137734, 0x02137c4c) and the frame's upload copies it into the
 * ring. The other columns still hold whatever was there before. So before each frame the runtime writes the
 * columns of the margins itself, from the same data, the way the game would:
 *   - field scroll state *(0x020708e0): +4 camera column, +8 camera row (world tiles; the view is 32 x 24), map
 *     masks per layer at +0x1a (column, row: metatiles), ring origin per layer at +0x8e (column, row): the ring
 *     slot of the camera's tile;
 *   - room map *(0x0207b518): metatile ids, rows 0x100 apart, layer L at +0x1000 + 0x40 * L (64 per row), a 9th
 *     id bit at +0x10c0 (layer 0: bit 0, layer 1: bit 1);
 *   - metatiles *(*(0x020708d4) + 0xc) (layers 0-1) or + 0x10 (layer 2): 2x2 tiles of 3 bytes: tile number (byte 0
 *     and bits 0-1 of byte 1), flips (byte 1 bits 2-3), palette (byte 1 high nibble), priority (byte 2);
 *   - targets (checked against the game's own columns in the Millennial Fair, every cell): layer 2 -> BG0 with its
 *     palette remapped through the table at 0x02058714; layer 0 -> BG2 and layer 1 -> BG3 with the palette as it is;
 *     priority tiles of either go to BG1 instead, layer 1's only where layer 0 has none or an empty one (main
 *     0x02036444, 0x02036520); a target without a tile gets entry 0.
 * A layer is filled only when its BG scroll is within a tile of its ring origin (a layer scrolling on its own, or a
 * map that is not 512x256, is left alone).
 * Battles (ov003 in the slot of the field's ov004) keep the room on screen but reuse its map for their own data,
 * and the field puts it back a moment after the battle ends, so the margins are filled from a copy of the room
 * map taken while the field ran: during the battle and after it, until the map matches the copy again (or the
 * game draws a change to it or moves the camera, the room changes, or 10 s pass: rt_ws_room_loaded). Save states
 * keep the copy.
 *
 * The world map (ov002) streams its own way (ov002 0x0211ac64 and the per-direction writers it calls, e.g.
 * 0x0211af10): layers 1-3 go to BG1-3, 512x256 rings of 32 x 16 metatiles (16 px), and the game keeps the 17
 * metatile columns from the view's left one current. Its world object, *(0x0207088c) + 0xddc0, holds per layer L:
 *   - +0x22a4 + 2L, +0x22ac + 2L: the view's top-left in the world, in pixels (x wraps at 0x600, y at 0x400; the BG
 *     scroll is that modulo the ring); layer 0 (the sea, BG0) keeps its own scroll there, times 16;
 *   - +0x22b4 + 4L: the world map, 96 x 64 metatile ids (bytes, rows 0x60 apart);
 *   - +0x2a4 + 0x800L: the metatile sheet, 32 x 32 map entries: id i is the 2x2 at column (i & 15) * 2, row
 *     (i >> 4) * 2.
 * So the margins' columns are written from the same data each frame, for each layer whose BG scroll agrees.
 * Its sprites (the boat, the Epoch...) come from the game's SNES-style sprite code (ov005 0x0212bcdc): a piece is
 * kept while its screen X + 15 is below 0x10f (X -15..255), as a 9-bit X in a SNES OAM table that ov002 0x0211cb44
 * turns into DS sprites (0x0211cbb4: X 256-511 read as -256..-1). Objects also keep an on-screen flag (ov002
 * 0x0210cd24: X - camera + 16, wrapped at 0x600, below 0x120; the birds go away once it clears). In widescreen both
 * tests are widened by the margins (rt_ws_snes_cmp) and a converted X below -128 (never kept by the game) is the
 * right margin's (rt_ws_world_sprite). Their Y has tests of the same kind, a piece's Y + 15 below 0xef (Y -15..223) and
 * an object's Y - camera + 16, wrapped at 0x400, below 0x110; zoomed out, those are widened by the rows. The SNES table
 * keeps Y in 8 bits, read as -32..223, which 248 rows and a piece above them do not fit: ws_world_sprite_limit.
 *
 * Zoom out draws rows above and below the view as well: the same fills reach them, and so does the sprite view, with
 * what sprites' 8-bit Y can no longer say kept in their attributes (rt_ws_draw_cell, rt_ws_enter_oam).
 *
 * With Fill screen sides off, the view stops at the room's ends: the game keeps its camera (it clamps it for 256 x 192
 * only), and the picture is shown shifted from it by what the wider view would pass the room by. A room smaller than
 * the view stays centred in it. The room's BGs (their scroll), the sprite view and the room's clip all move by that
 * shift; the text box, the UI and the battle effects' windows are in screen coordinates and stay. */
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "attract.h"
#include "dispatch.h"
#include "mm_battle.h"
#include "mm_dialog.h"
#include "rt.h"
#include "single_screen.h"
#include "steam_edges.h"
#include "video.h"
#include "widescreen.h"

#define SCROLL GAME_ADDR(0x020708e0u, 0x02070900u)
#define TILESETS GAME_ADDR(0x020708d4u, 0x020708f4u)
#define ROOM GAME_ADDR(0x0207b518u, 0x0207b538u)
#define PAL_REMAP GAME_ADDR(0x02058714u, 0x02058744u)

static int ram_ptr(uint32_t p) { return p >> 24 == 0x02; }

static int field_rows; /* this frame's rows above and below the screen in the field (zoom out), 0 elsewhere */
static int short_room;  /* the room's rows are fewer than the zoomed view's: it is centred, black beyond (ws_room_rows) */
static int view_x, view_y; /* the view's shift from the camera (the room's ends) for this frame's scroll */
static int next_x, next_y; /* and for the next frame's, from the camera in RAM */
/* By axis: the shift follows the camera (a room's end, or a room shorter than the view kept in place), the camera it
 * was found for, and how far the camera the BGs show is past that one (ws_view_lead). */
static int next_track[2], next_cam[2], view_lead[2];
static int objects_placed; /* the game placed its sprites since the last frame */
static int oam_x, oam_y;   /* the one this frame's sprites were placed with (ws_sprite_lag) */
static int omen_epoch_gone = -1; /* frames since the game hid the Epoch (omen_epoch_keep); 0: not hidden, -1: not seen flying yet */
static int view_loaded;    /* a state was loaded: its sprite view says the shift */
static int room_loaded;    /* and its room is no room just entered (fill_field_margins) */
static int view_bgs;       /* the BGs it moves */
static int world_dx, world_dy; /* the world map's: the view's shift from the camera at the map's ends (0 normally) */
static int world_drift;    /* the world map's layers 1 and 2 are clouds drifting sideways over its land (world_shift) */
static int sea_known;      /* and a step of theirs was seen (sea_step) */
static int drift;          /* the room's layers 1 (bit 0, BG3) and 2 (bit 1, BG0) drifting on their own (fill_field_margins) */
static int on_l1; /* BG3 on layer 1's ring origin every frame since the room came */
enum { STREAM_ABOVE = 6 }; /* ring rows above the screen of a streamed BG3: 32 less the screen's 25, and one spare */
static int drift_smooth[2]; /* by drifting layer: rows its scroll is drawn further than the game sets it (ws_drift_dy) */
/* The Steam release's room edges (steam_edges.c), this frame: they are ready for the room (and Import extended maps is on),
 * the BGs that show them (the filled layers' BGs but BG0), and by BG the world pixel at the screen's top-left. */
static int steam_ready, steam_bgs, steam_ox[4], steam_oy[4];
static int l1_moved, l1_ox, l1_oy; /* layer 1 on its own camera, off layer 0's place, and BG3's place in the world then */
static int steam_repeat; /* the BGs that hold a layer of the edges but repeat into the margins on their own */
static int free_bgs;   /* the BGs on a map of their own, off the room's layers for good (fill_field_margins) */

/* The room map's metatile rows (room + 0x1000: 0x100 a row) as the field last had them. */
static struct {
    uint8_t rows[0x100 * 0x100];
    uint32_t of;       /* the room map they were copied from (0: none) */
    uint8_t masks[6];  /* and its map masks (the room) */
    int32_t after;     /* frames since a battle whose room map was not seen put back (0: it was, or no battle) */
} room_copy;

static int map_loaded;     /* the game loaded the room's map since the last battle (rt_ws_room_loaded) */
static uint32_t loaded_at; /* with the camera there */
static uint32_t room_camera(uint32_t scroll) { return rt_r16(scroll + 4) | (uint32_t)rt_r16(scroll + 8) << 16; }

static void copy_room_rows(uint32_t scroll, uint32_t room) {
    uint8_t masks[6];
    int rows = 0;
    for (int i = 0; i < 6; i++) masks[i] = (uint8_t)rt_r8(scroll + 0x1a + i);
    for (int L = 0; L < 3; L++) rows = masks[2 * L + 1] + 1 > rows ? masks[2 * L + 1] + 1 : rows;
    uint32_t n = (uint32_t)rows * 0x100;
    if (room_copy.of == room && !memcmp(room_copy.masks, masks, 6)) {
        if (rt_overlay_resident(3)) { /* a battle: keep the field's */
            room_copy.after = 1, map_loaded = 0;
            return;
        }
        if (map_loaded && room_camera(scroll) != loaded_at) room_copy.after = 0;
        if (room_copy.after) {
            uint32_t i = 0;
            while (i < n && room_copy.rows[i] == rt_r8(room + 0x1000 + i)) i++;
            if (i < n && room_copy.after++ < 600) return; /* not put back yet */
            room_copy.after = 0;
        }
    }
    for (uint32_t i = 0; i < n; i++) room_copy.rows[i] = (uint8_t)rt_r8(room + 0x1000 + i);
    room_copy.of = room;
    memcpy(room_copy.masks, masks, 6);
    room_copy.after = 0;
}

/* The room's data loaded (ov004 0x0212fcac), entering it or after a battle: its map is the room's again. A scene may
 * change it at once, so that it never matches the copy: the bridge as the Sun Temple's boss dies (location 0xfb) stood
 * cut at the DS screen's edge for the 10 s above (#132). The screen shows the change only once the game draws it, 0.6 s
 * later there, so the copy goes on until then, or until the camera moves (the game draws what enters from the map). */
void rt_ws_room_loaded(CPU *cpu) {
    rt_call_wrapped(cpu, "ov004", 0x0212fcacu); /* the original */
    uint32_t scroll = rt_r32(SCROLL);
    map_loaded = ram_ptr(scroll), loaded_at = map_loaded ? room_camera(scroll) : 0;
}

/* A script's change to the room map (ov004 0x02131834): the field's loop (ov000 0x021012be) also draws it. */
void rt_ws_room_change(CPU *cpu) {
    int drawn = cpu->r[14] == GAME_ADDR(0x021012c3u, 0x021012e3u);
    rt_call_wrapped(cpu, "ov004", 0x02131834u); /* the original */
    if (drawn && map_loaded) room_copy.after = 0;
}

static void tent_reset(void);
void ws_reset(void) { room_copy.of = 0, tent_reset(); }

void ws_state(RtStateIO *s) {
    if (!rt_state_optional(s, "ws_room_copy", &room_copy, sizeof room_copy) && rt_state_loading(s)) room_copy.of = 0;
    if (rt_state_loading(s)) view_loaded = room_loaded = 1, map_loaded = 0, omen_epoch_gone = -1, world_drift = sea_known = 0;
}

/* Layer L's camera: its top-left tile column and row in the room map, layer 0's (+4, +8). Layer 1 has its own
 * (+0xc, +0x10) where it scrolls slower: the moonlit sky beside the castle stairs, at about half the speed. Elsewhere
 * those read 0 (a castle hall whose layer 1 goes with layer 0), so layer 1 takes its own only while layer 0's does not
 * give what the game drew and its own does (own_l1, decided each frame in fill_field_margins). Otherwise layers 1
 * and 2 go with layer 0, offset by how far their ring origins went from its (layer_offsets). */
static int own_l1;
/* Layers 1 and 2 off layer 0 (columns, rows): a scene may scroll layer 0 alone (at location 0x18d the ground slides
 * down under a still sky, layer 0's camera and ring origin moving, the others' not). Taken at layer 0's camera, the
 * sky's cells were looked up rows away from those drawn, it was taken for a picture of its own, and the margins went
 * black. Each frame the layer's ring origin steps against layer 0's add to it (layer_offsets). A frame where layer 0's
 * origin moves other than its camera is the rings laid out anew, no scroll: at Fiendlord's Keep's door (location 0xa5)
 * layers 0 and 1 went to row 0 with the camera still, layer 2 (the trees, BG0) stayed; counted, the trees were looked
 * up 8 rows off, taken for a picture, and slid out of place walking down. */
static int layer_dc[3], layer_dr[3];
static int bg1_dx, bg1_dy; /* BG1's scroll off BG2's since the room's start (pixels): the priority tiles held still */
static int layer_col(uint32_t scroll, int L) { return L == 1 && own_l1 ? rt_r16(scroll + 0xc) : rt_r16(scroll + 4) + layer_dc[L]; }
static int layer_row(uint32_t scroll, int L) { return L == 1 && own_l1 ? rt_r16(scroll + 0x10) : rt_r16(scroll + 8) + layer_dr[L]; }

static void layer_offsets(uint32_t scroll, uint32_t room) {
    static uint32_t last_room;
    static uint8_t last[3][2];
    uint8_t now[3][2];
    for (int L = 0; L < 3; L++) now[L][0] = rt_r8(scroll + 0x8e + 2 * L), now[L][1] = rt_r8(scroll + 0x8f + 2 * L);
    static int last_h[2], last_v[2], last_cam[2];
    int cam[2] = {rt_r16(scroll + 4), rt_r16(scroll + 8)};
    int h[2] = {io_get16(0x14) & 511, io_get16(0x18) & 511}, v[2] = {io_get16(0x16) & 511, io_get16(0x1a) & 511};
    if (room != last_room) {
        memset(layer_dc, 0, sizeof layer_dc), memset(layer_dr, 0, sizeof layer_dr);
        /* A loaded state's room: its layers are where their ring origins put them against layer 0's, their steps
         * not seen. Loaded after Frog's opening of the Magic Mountain (location 0xa3) had moved layer 0 80 px off
         * the mountain's layer 1, layer 1 was looked up at layer 0's place, taken for a picture, and the margins
         * showed its ring's streaks. */
        for (int L = 1; L < 3 && room_loaded; L++)
            layer_dc[L] = ((now[L][0] - now[0][0] + 32) & 63) - 32, layer_dr[L] = ((now[L][1] - now[0][1] + 16) & 31) - 16;
        bg1_dx = bg1_dy = 0;
    } else {
        bg1_dx += (((h[0] - last_h[0] + 256) & 511) - 256) - (((h[1] - last_h[1] + 256) & 511) - 256);
        bg1_dy += (((v[0] - last_v[0] + 256) & 511) - 256) - (((v[1] - last_v[1] + 256) & 511) - 256);
        int c0 = ((now[0][0] - last[0][0] + 32) & 63) - 32, r0 = ((now[0][1] - last[0][1] + 16) & 31) - 16;
        int relaid = ((c0 - (cam[0] - last_cam[0])) & 63) || ((r0 - (cam[1] - last_cam[1])) & 31);
        for (int L = 1; L < 3 && !relaid; L++) {
            layer_dc[L] += (((now[L][0] - last[L][0] + 32) & 63) - 32) - c0;
            layer_dr[L] += (((now[L][1] - last[L][1] + 16) & 31) - 16) - r0;
        }
    }
    last_room = room;
    memcpy(last, now, sizeof now);
    memcpy(last_h, h, sizeof h), memcpy(last_v, v, sizeof v), memcpy(last_cam, cam, sizeof cam);
}

/* Packed tile (b0 | b1 << 8 | b2 << 16) of layer L at world tile (c, r). */
static uint32_t room_tile(uint32_t scroll, uint32_t tilesets, int L, int c, int r) {
    uint32_t i = ((uint32_t)(c >> 1) & rt_r8(scroll + 0x1a + 2 * L)) + (((uint32_t)(r >> 1) & rt_r8(scroll + 0x1b + 2 * L)) << 8);
    uint32_t id = room_copy.rows[0x40 * L + i];
    if (L < 2) id += ((room_copy.rows[0xc0 + i] >> L) & 1) << 8;
    uint32_t t = rt_r32(tilesets + (L < 2 ? 0xc : 0x10)) + (id * 4 + (c & 1) + 2 * (r & 1)) * 3;
    return rt_r8(t) | rt_r8(t + 1) << 8 | rt_r8(t + 2) << 16;
}

/* Layer L's tile row r, kept on its map when the game's own rows (from own, the view's 24) are: the zoomed-out view
 * shows rows beyond the map's top or bottom that the camera never reaches, and there the map would wrap round (the
 * canyon and sky behind Azala's tower, layer 1 on its own camera 16 rows from its map's top: the rocks at its bottom
 * stood above the sky). Its first or last row goes on instead. A layer whose own rows cross its map's end wraps. */
static int map_row(uint32_t scroll, int L, int r, int own) {
    int n = (rt_r8(scroll + 0x1b + 2 * L) + 1) * 2;
    if (own < 0 || own + SCREEN_H / 8 >= n) return r;
    return r < 0 ? 0 : r >= n ? n - 1 : r;
}

/* A room whose layers repeat down its rows goes on repeating beyond its bounds, past where the game's camera stops:
 * Future's corridors (the battle in a hall 14 metatile rows tall, its walls 8 rows each) stood in black above and
 * below in the zoomed-out view, the bounds clipped. Each layer's period is the fewest metatile rows after which every
 * row of the bounds is the same again, seen on REPEAT_SEEN rows at least and on half a period (a room that does not
 * repeat matches only on its last few rows, where its top and bottom happen to agree). Layer 1 on its own camera is
 * another picture (a sky): no room repeats then. Nor does one with a layer whose map ends above the bounds' bottom:
 * its rows past its end are its first ones again, the map wrapped round, and matched themselves (Lavos's room,
 * location 0x1a7: layer 1, Lavos, 16 metatile rows in bounds of 32, the water under it repeating; Lavos stood again
 * under the zoomed-out view). */
enum { REPEAT_SEEN = 4 };
static int row_period[3]; /* by layer, in metatile rows; all 0: the room does not repeat */
static void find_row_periods(uint32_t scroll, uint32_t tilesets) {
    int left = rt_r8(scroll + 0x16), right = rt_r8(scroll + 0x17), top = rt_r8(scroll + 0x18), bottom = rt_r8(scroll + 0x19);
    int n = bottom - top + 1, all = n > REPEAT_SEEN && right >= left && !own_l1;
    for (int L = 0; L < 3; L++) {
        row_period[L] = 0;
        all = all && bottom < (int)rt_r8(scroll + 0x1b + 2 * L) + 1;
        for (int p = 1; all && p <= n - REPEAT_SEEN && 2 * (n - p) >= p && !row_period[L]; p++) {
            int same = 1;
            for (int r = top * 2; r + 2 * p <= bottom * 2 + 1 && same; r++)
                for (int c = left * 2; c <= right * 2 + 1 && same; c++) same = room_tile(scroll, tilesets, L, c, r) == room_tile(scroll, tilesets, L, c, r + 2 * p);
            if (same) row_period[L] = p;
        }
        all = all && row_period[L];
    }
    if (!all) row_period[0] = row_period[1] = row_period[2] = 0;
}

/* Layer L's tile row r, in a room that repeats, brought within its bounds by whole periods. */
static int repeat_row(uint32_t scroll, int L, int r) {
    int p = 2 * row_period[L], lo = rt_r8(scroll + 0x18) * 2, hi = rt_r8(scroll + 0x19) * 2 + 1;
    if (!p) return r;
    if (r < lo) r += (lo - r + p - 1) / p * p;
    else if (r > hi) r -= (r - hi + p - 1) / p * p;
    return r;
}

/* Layer 1 on its own camera (a sky at its own speed): its picture can lie between rows of one tile all across,
 * filler the game never shows (the sky over Magus's castle, location 0xa5: 4 rows of it above the clouds), which the
 * zoomed out view showed as a flat band at its top, and the Steam release's edges black there. Such a row shows the
 * picture wrapped round (its 32 rows there fill the BG's 256-line ring, as the game made it); the nearest row of it
 * repeated showed the clouds' ends twice: sky_row, by layer 1's tile row (sky_rows: rows known). */
static int16_t sky_row[256];
static int sky_rows, sky_top; /* sky_top: the picture's first tile row (-1: none, it goes on round the ring) */

/* The attract mode shows this room: its own fixes, for what the same room never shows in the game. */
static int room_location(void);
static int attract_room(int location) { return attract_running() && room_location() == location; }

static uint32_t room_print(uint32_t scroll);
static void find_sky_rows(uint32_t scroll, uint32_t tilesets) {
    static uint32_t seen_print;
    static int seen_own = -1;
    int n = (rt_r8(scroll + 0x1d) + 1) * 2, w = (rt_r8(scroll + 0x1c) + 1) * 2, own = rt_r16(scroll + 0x10);
    uint32_t print = room_print(scroll);
    if (!own_l1) { sky_rows = 0, seen_own = -1; return; }
    if (sky_rows && print == seen_print && own == seen_own) return; /* the same room and camera row: as found */
    seen_print = print, seen_own = own, sky_rows = 0;
    if (n > 256 || own < 0 || own >= n) return;
    uint8_t flat[256];
    for (int r = 0; r < n; r++) {
        uint32_t t = room_tile(scroll, tilesets, 1, 0, r);
        int f = 1;
        for (int c = 1; c < w && f; c++) f = room_tile(scroll, tilesets, 1, c, r) == t;
        flat[r] = (uint8_t)f;
    }
    int a = own, b = own; /* the picture: the rows round the camera's up to the filler */
    while (a > 0 && !flat[a - 1]) a--;
    while (b < n - 1 && !flat[b + 1]) b++;
    /* A picture reaching the map's first row whose last row is no filler goes on above it round the ring, as the game
     * draws it: it has no top for the view to keep below. Taken for one at row 0, the view went 3 rows down and showed
     * layer 0's rows below the screen that the game never shows (Lavos's room, location 0x1a7: BG3's water held at
     * row 0 as the scene fades in, a piece of Lavos at the view's bottom). */
    sky_top = a == 0 && !flat[n - 1] ? -1 : a;
    for (int r = 0; r < n; r++) sky_row[r] = (int16_t)(flat[r] ? a + ((r - a) % (b - a + 1) + (b - a + 1)) % (b - a + 1) : r);
    /* The attract mode's climb up Magus's castle shows that sky whole: its map's rows as they are, dark under the clouds.
     * A row of one tile in it (row 32 of its rows 4-35) was taken for its end, and the clouds came again there. */
    if (attract_room(0xa5)) for (int r = 0; r < n; r++) sky_row[r] = (int16_t)r;
    sky_rows = n;
}

static int pan_above; /* fill_field_margins: a scene's pan above the bounds, the rows above taking the pan's top */
static int pan_was; /* and the frame before */
static const int *pan_top_shown; /* by BG, the highest world row on the screen's top in the pan */

static int l1_fixed; /* fill_field_margins: layer 1 a picture fixed to the screen, its edges with it */
int ws_layer1_fixed(void) { return l1_fixed; }
static int l1_rows; /* layer 1 on its own camera: its map's tile rows, the first and last going on past it (map_row); else 0 */

int ws_steam_y(int bg, int y) {
    if (bg == 3 && l1_fixed) { /* past the screen's rows as the picture goes on there (video.c mirror_bg) */
        int sy = y - steam_oy[3];
        return (sy < 0 ? -1 - sy : sy >= SCREEN_H ? 2 * SCREEN_H - 1 - sy : sy) + steam_oy[3];
    }
    if (pan_above && y < pan_top_shown[bg]) y = pan_top_shown[bg] + ((y - pan_top_shown[bg]) & 7); /* the edges' too */
    int r = y >> 3;
    /* Beyond layer 1's map its first or last row goes on, as the room's fill has it. The view stops at layer 0's ends,
     * not its: landed in the snow (location 0x1d8), the Epoch is on layer 0 16 lines down, the snow on layer 1 at its
     * map's top, and zoomed out, the rows above it were black beside the screen. */
    if (bg == 3 && l1_rows && (r < 0 || r >= l1_rows)) return (r < 0 ? 0 : l1_rows - 1) * 8 + (y & 7);
    return bg == 3 && r >= 0 && r < sky_rows ? sky_row[r] * 8 + (y & 7) : y;
}

/* Layer L's tile at tile column c, row r: layer 1's dc1, dr1 off layer 0's place. */
static uint32_t fill_tile(uint32_t scroll, uint32_t tilesets, int L, int c, int r, int camr, int dc1, int dr1) {
    int dc = L == 1 ? dc1 : 0, dr = L == 1 ? dr1 : 0;
    return room_tile(scroll, tilesets, L, c + dc, map_row(scroll, L, repeat_row(scroll, L, r + dr), camr + dr));
}

/* The row layer L's fill takes for tile column c, row r above the room's bounds. A row there that the layer draws only
 * in part ends in a straight cut where the camera never went: Frog's opening of the Magic Mountain (location 0xa3)
 * raises the camera 4 rows above the bounds with layer 0 moved 10 columns off the mountain's layer 1, and zoomed out,
 * the rows above showed black boxes beside the cliffs, which neither the DS map nor the Steam release fills. Such a
 * cell takes the nearest row below it that the column fills. A row the layer leaves empty all across (a room's void
 * above) stays empty. */
static int cut_row(uint32_t scroll, uint32_t tilesets, int L, int c, int r, int left, int right, int camr, int dc1, int dr1) {
    if (L == 1 && own_l1) {
        int y = r + dr1;
        return y >= 0 && y < sky_rows ? sky_row[y] - dr1 : r;
    }
    int top = rt_r8(scroll + 0x18) * 2;
    if (r >= top || fill_tile(scroll, tilesets, L, c, r, camr, dc1, dr1) & 0x3FF) return r;
    int any = 0;
    for (int x = left; x <= right && !any; x++) any = fill_tile(scroll, tilesets, L, x, r, camr, dc1, dr1) & 0x3FF;
    if (!any) return r;
    for (int y = r + 1; y <= top; y++) if (fill_tile(scroll, tilesets, L, c, y, camr, dc1, dr1) & 0x3FF) return y;
    return r;
}

/* Of a cell's tiles t0, t1 (layers 0, 1), layer 1's is the one on BG1: a priority tile, and layer 0's is none or empty. */
static int pri1_shows(uint32_t t0, uint32_t t1) {
    return (t1 >> 16) & 0xFF && !((t0 >> 16) & 0xFF && t0 & 0x3FF);
}

static uint16_t map_entry(int L, uint32_t t) {
    uint32_t b0 = t & 0xFF, b1 = (t >> 8) & 0xFF, pal = b1 >> 4;
    if (L == 2) pal = rt_r8(PAL_REMAP + pal);
    return (uint16_t)(b0 | (b1 & 3) << 8 | ((b1 >> 2) & 1) << 10 | ((b1 >> 3) & 1) << 11 | pal << 12);
}

static uint8_t *cell(int bg, int slot, int row) {
    uint32_t dispcnt = io_get32(0), cnt = io_get16(0x08 + 2 * bg);
    uint32_t a = 0x06000000u + ((dispcnt >> 27) & 7) * 0x10000u + ((cnt >> 8) & 0x1F) * 0x800u + (uint32_t)(slot >> 5) * 0x800u +
                 (uint32_t)row * 64 + (uint32_t)(slot & 31) * 2;
    return video_vram_ptr(a);
}

static void put(int bg, int slot, int row, uint16_t v) {
    uint8_t *p = cell(bg, slot, row);
    if (p) memcpy(p, &v, 2);
}

static uint16_t get(int bg, int slot, int row) {
    uint8_t *p = cell(bg, slot, row);
    uint16_t v = 0;
    if (p) memcpy(&v, p, 2);
    return v;
}

/* Layers 1 and 2 are filled before it is known whether they drift: the cells they had are kept, and given back as
 * soon as the layer turns out to drift or to be a picture, or is not filled while the room settles. A drifting
 * layer's map is the game's own, never redrawn (the Blackbird's clouds seen from above: the room's rows stayed as
 * streaks; Lavos's ripples, location 0x1d3, BG3 a 16-row picture down a 256-row map at a row every 4 frames, taken for
 * drifting only after the room had settled: the rows above the room, map row 0 throughout, stayed in the loop). Not
 * filled at all, the view's shift at a room's end showed those layers' ring rows unwritten (location 0x19f, entered at
 * its bottom end, 24 rows up: tile 0 in BG3, and BG0's blue, blended away over BG3 only, came through). */
static struct {
    uint16_t had[4][64 * 32], wrote[4][64 * 32];
    uint8_t kept[4][64 * 32];
    int bgs; /* those with cells kept */
} tent;
static int tent_back; /* the BGs whose kept cells go back this frame */
static void tent_reset(void) { memset(&tent, 0, sizeof tent); }

static void fill_put(int bg, int slot, int row, uint16_t v) {
    int i = (slot & 63) * 32 + (row & 31);
    if (!tent.kept[bg][i]) tent.kept[bg][i] = 1, tent.had[bg][i] = get(bg, slot, row), tent.bgs |= 1 << bg;
    tent.wrote[bg][i] = v;
    put(bg, slot, row, v);
}

/* The kept cells of these BGs given back, where the game has not written them since. */
/* The location whose room's layer 0 BG2 held in the last fill (fill_field_margins), or -1; the location the Steam
 * room edges are of (ws_fill_margins): the room BG2 shows. */
static int shown_held = -1, shown_loc = -1;

/* A BG on BG2's own map and tiles: it shows the room's layer 0, no layer of its own. */
static int on_bg2_map(int bg) {
    return ((io_get16(0x08 + 2 * bg) ^ io_get16(0x0c)) & 0x1F3C) == 0;
}

/* A BG the game streams (ws_streamed_bgs) has old cells where they were kept beyond the screen: they are dropped, not
 * put back. Put back, the tidal wave's first frame of moving (location 0x1ed) showed old rows of the room in the sky. */
static int ws_streamed_now(void);
static void give_back(int bgs) {
    int streamed = ws_streamed_now();
    for (int bg = 0; bg < 4; bg++) {
        if (!(tent.bgs >> bg & 1) || !(bgs >> bg & 1)) continue;
        for (int i = 0; i < 64 * 32; i++) {
            if (!tent.kept[bg][i]) continue;
            if (!(streamed >> bg & 1) && get(bg, i >> 5, i & 31) == tent.wrote[bg][i]) put(bg, i >> 5, i & 31, tent.had[bg][i]);
            tent.kept[bg][i] = 0;
        }
        tent.bgs &= ~(1 << bg);
    }
}

/* The BG holds what the room map gives for layer L: the cells the game itself drew in the 4:3 view (the ring's
 * columns 1-30 from the origin, the screen's rows), priority tiles left out (BG1 holds those), agree with the model
 * (9 in 10, so a few cells the game changed on its own do not stop it). Not so on the prison bridge:
 * BG3 holds a fixed 256-wide sky (tiles 0x199.. in order) and BG0 is mostly empty, both at scroll 0, 0 and
 * so on their (unmoving) ring origins; filled from the room map, the margins showed that map scrolling with the
 * camera beside a still sky. A view of priority tiles alone (location 0x178, its lights in the dark: layer 0 all on
 * BG1) has nothing else to go by: then those cells must be empty, as the fill leaves them. Not filled, the zoom out's
 * rows above the view showed lights from the BGs' old rows, gone as the camera brought them into the 4:3 view. */
static int bg_holds_layer(int bg, uint32_t scroll, uint32_t tilesets, int L) {
    int camc = layer_col(scroll, L), camr = layer_row(scroll, L), oc = rt_r8(scroll + 0x8e + 2 * L), orow = rt_r8(scroll + 0x8f + 2 * L);
    uint32_t dispcnt = io_get32(0), cnt = io_get16(0x08 + 2 * bg);
    uint32_t base = 0x06000000u + ((dispcnt >> 27) & 7) * 0x10000u + ((cnt >> 8) & 0x1F) * 0x800u;
    int cells = 0, same = 0, pri_cells = 0, pri_empty = 0;
    /* Only the rows within the room's bounds (+0x18, +0x19: metatiles): beyond them the game's ring need not show the
     * map. Frog's opening of the Magic Mountain (location 0xa3) pans the BGs 2 metatiles above the bounds' top; layer
     * 1's rows there are not the map's on BG3, it was taken for a picture, and the margins showed its ring's streaks. */
    int top = rt_r8(scroll + 0x18) * 2, bottom = rt_r8(scroll + 0x19) * 2 + 1;
    if (camr + SCREEN_H / 8 <= top || camr > bottom) top = INT_MIN, bottom = INT_MAX; /* a view all beyond them: every row */
    for (int k = 1; k < 31; k++) {
        int slot = (oc + k) & 63;
        for (int r = 0; r < SCREEN_H / 8; r++) {
            if (camr + r < top || camr + r > bottom) continue;
            uint32_t t = room_tile(scroll, tilesets, L, camc + k, camr + r);
            const uint8_t *p = video_vram_ptr(base + (uint32_t)(slot >> 5) * 0x800u + (uint32_t)((orow + r) & 31) * 64 + (uint32_t)(slot & 31) * 2);
            uint16_t v = 0;
            if (p) memcpy(&v, p, 2);
            if (L < 2 && (t >> 16) & 0xFF) pri_cells++, pri_empty += v == 0;
            else cells++, same += v == map_entry(L, t);
        }
    }
    if (!cells) cells = pri_cells, same = pri_empty;
    return cells && same * 10 >= cells * 9;
}

/* BG1 holds the priority tiles of layers 0 and 1 as the fill would write them, layer 1's included: the cells the game
 * drew in the 4:3 view agree (9 in 10) where layer 1's priority tile shows. Layer 1 then goes into BG1 beyond the
 * screen even while BG3 is not filled (drifting): Future's corridor, its walls' priority tiles the dark strips at the
 * screen's sides, had BG1 written without them above and below the screen, the strips cut there. */
static int bg1_holds_pri1(uint32_t scroll, uint32_t tilesets) {
    if (own_l1) return 0;
    int camc = layer_col(scroll, 0), camr = layer_row(scroll, 0), oc = rt_r8(scroll + 0x8e), orow = rt_r8(scroll + 0x8f);
    uint32_t dispcnt = io_get32(0), cnt = io_get16(0x0a);
    uint32_t base = 0x06000000u + ((dispcnt >> 27) & 7) * 0x10000u + ((cnt >> 8) & 0x1F) * 0x800u;
    int cells = 0, same = 0;
    for (int k = 1; k < 31; k++) {
        int slot = (oc + k) & 63;
        for (int r = 0; r < SCREEN_H / 8; r++) {
            uint32_t t1 = room_tile(scroll, tilesets, 1, camc + k, camr + r);
            if (!pri1_shows(room_tile(scroll, tilesets, 0, camc + k, camr + r), t1)) continue;
            const uint8_t *p = video_vram_ptr(base + (uint32_t)(slot >> 5) * 0x800u + (uint32_t)((orow + r) & 31) * 64 + (uint32_t)(slot & 31) * 2);
            uint16_t v = 0;
            if (p) memcpy(&v, p, 2);
            cells++, same += v == map_entry(1, t1);
        }
    }
    return cells && same * 10 >= cells * 9;
}

/* The BG agrees with layer L's ring origin and is a 512x256 text map. */
static int bg_follows(int bg, uint32_t scroll, int L) {
    uint16_t cnt = io_get16(0x08 + 2 * bg);
    return (cnt >> 14) == 1 && ((io_get16(0x10 + 4 * bg) >> 3) & 63) == rt_r8(scroll + 0x8e + 2 * L) &&
           ((io_get16(0x12 + 4 * bg) >> 3) & 31) == rt_r8(scroll + 0x8f + 2 * L);
}

/* The sprite renderer's view (NitroSDK G2D surface of the top screen, 0x02058070: top-left x, y, then width,
 * height, 20.12 fixed point; normally 0, -1, 256, 192). Sprites outside it are culled, and inside it they are
 * placed relative to its top-left. In the field it is widened to the margins, so characters beyond the 4:3 view
 * are drawn; their OAM X then counts from the left margin (ws_sprite_origin). Its top-left also moves with the
 * view's shift at the room's ends, so only its size tells how far it is widened. */
#define G2D_VIEW GAME_ADDR(0x02058070u, 0x020580a0u)
#define FX(v) ((uint32_t)((v) * 4096))

/* The field camera's top-left in the room, in pixels (0x020760f8: x, y; BG scroll moves with it). */
#define CAMERA GAME_ADDR(0x020760f8u, 0x02076118u)

#define CURRENT_SCENE GAME_ADDR(0x0207088cu, 0x020708acu)

static int room_view(int axis);

int ws_camera(int *x, int *y) {
    /* The world map: the view's place in the world, layer 3's (x wraps at 0x600, y at 0x400). Layers 1-3 share it,
     * but where a layer scrolls on its own its place does too: Zeal's layers 1 and 2 are clouds drifting a pixel every
     * few frames over its still land on layer 3, and the smoothing glided the picture after them and back. */
    if (ss_in_overworld()) {
        uint32_t base = rt_r32(CURRENT_SCENE);
        if (!ram_ptr(base)) return 0;
        int x0 = rt_r16(base + 0xddc0u + 0x22a4 + 2 * 3), y0 = rt_r16(base + 0xddc0u + 0x22ac + 2 * 3); /* the world object (WORLD) */
        /* With the view's shift at a map's ends (world_shift), which goes with this camera: the camera smoothing reads
         * it a frame before the picture it slides, and paired with the next frame's shift, the shake of the dome
         * island's explosion (the camera a pixel either way every few frames) slid a column past the map's end in. */
        *x = x0 + world_dx, *y = y0 + world_dy;
        return x0 < 0x600 && y0 < 0x400;
    }
    if (!ss_in_field()) return 0;
    /* The view the room is drawn from: a scene that scrolls the BGs with the camera held (Frog's opening of the Magic
     * Mountain, location 0xa3: up to the cave) moves it as a camera would, and the smoothing that took the held camera
     * left that pan in steps of the game's frames. */
    *x = room_view(0);
    *y = room_view(1);
    return 1;
}

/* The current location (the game's location id, as the SNES game numbers them: 0x1d0 the End of Time). */
#define LOCATION GAME_ADDR(0x020720a0u, 0x020720c0u)

/* The Epoch parked (Take off / Get off): its bounds hold more than the room, its map's right half a second Epoch. The
 * right bound (metatile column) the room really ends at. See parked_epoch. */
#define PARKED_EPOCH 0x1d9
#define PARKED_EPOCH_RIGHT 15
#define TOWER_SKY 0x1be /* Magus's castle, the stairs beside the moon */
#define TOWER_SKY_X 144 /* its tower's left side (layer 0, pixels) */
#define TOWER_SKY_ART 112 /* the sky's art: its columns, the left half of the moon cut behind the tower, and clouds */
#define TOWER_SKY_WALL 72 /* the room's camera at its left end (layer 0, pixels) */

/* Rooms whose map has art only in some of its rows (pixels, world y0..y1-1): the rest, within the bounds but never
 * on screen, is filler the zoom out's rows would show. Giga Gaia's summit (Mt. Woe, location 0x18d), the camera held
 * at 32 for the whole scene (CAMERA's rows): its bottom rows streaks of the ground's edge, its top the moon's tiles in black corners. */
static const struct { uint16_t location; int16_t y0, y1; } art_rows_rooms[] = {
    {0x18d, 32, 224},
};

/* Rooms whose view starts at a picture's top below their map's top (ws_fill_margins), y in the room's pixels. */
static const struct { uint16_t location; int16_t y; } top_rooms[] = {
    {0x15b, 16}, /* Prison Towers bridge (Dragon Tank): the tower from tile row 2 */
};

/* Rooms looked at from one end (-1 left, 1 right): the view stops there alone, the scene at that border of the view. */
static const struct { uint16_t location; int8_t end; } end_rooms[] = {
    {0x15b, -1}, /* Prison Towers bridge (Dragon Tank): the castle tower sits at the view's left border */
    {0x16c, -1}, /* the Blackbird's right wing: the party out of its door, on the plane's side, looks out over the clouds */
    {0x16d, 1},  /* its left wing, the same the other way round: centred, clouds stood past the plane too (#98) */
};

/* The room's fingerprint: its bounds and its map's first metatile row. A narrow room stays narrow while it
 * holds: taking off, the location already reads the destination for a few frames before the scene changes. */
/* The room's bounds (+0x16..0x19: left, right, top, bottom metatiles) as one word; rt_r32(scroll + 0x16) reads
 * +0x14..0x17 (aligned), without the top and bottom: the Blackbird's wing and the hall past its door share their
 * left and right, and the hall was taken for the wing. */
static uint32_t room_bounds(uint32_t scroll) { return rt_r16(scroll + 0x16) | rt_r16(scroll + 0x18) << 16; }

static uint32_t room_print(uint32_t scroll) {
    uint32_t room = rt_r32(ROOM), h = rt_r32(scroll + 0x16);
    if (!ram_ptr(room)) return h;
    for (uint32_t i = 0; i < 0x40; i += 4) h = h * 31 + rt_r32(room + 0x1000 + i);
    return h;
}

/* The room's place on screen, along axis (0 x, 1 y), in pixels: the camera's (CAMERA), unless a scene pans every
 * layer of the room with it held. Frog's opening of the Magic Mountain (location 0xa3) moves layer 0's camera (+4,
 * +8: its top-left tile) and every BG 32 px up with CAMERA still at 0, 48: taken at CAMERA, the view's shift kept
 * the view where it was, and the rows above the room's bounds the game showed were cut black. Its move 80 px right
 * before is layer 0's alone (BG2), the mountain on layer 1 (BG3) still: no pan, the view stays (followed, the
 * mountain slid left under the party, which the DS keeps centred). A pan is layer 0's camera leaving CAMERA's tile
 * after agreeing with it in this room (room_print), layer 1 going along (layer_dc, layer_dr as they were then): at
 * Giga Gaia's summit (0x18d) they never agree, CAMERA held apart while the ground slides under the sky. The place
 * is then BG2's, from layer 0's camera and BG2's scroll against its ring origin (+0x8e, +0x8f; a tile ahead in RAM
 * for a frame at each tile). */
static int room_view(int axis) {
    static uint32_t agreed[2];
    static int apart[2]; /* layer 1 off layer 0 then */
    int cam = (int16_t)rt_r16(CAMERA + 2 * axis);
    uint32_t scroll = rt_r32(SCROLL);
    if (!ram_ptr(scroll)) return cam;
    int tile = rt_r16(scroll + 4 + 4 * axis), ofs = io_get16(0x18 + 2 * axis) & 511, ring = axis ? 31 : 63;
    int l1 = axis ? layer_dr[1] : layer_dc[1];
    uint32_t print = room_print(scroll);
    /* A scene drawn where CAMERA is not, still from the room's first frame with every layer together: the Dragon Tank
     * at the Prison Towers bridge (location 0x15b) has CAMERA at 48 px down and the room drawn from its top row. Taken
     * at CAMERA, the view saw 48 px of room above the screen that the game does not draw there, and the rows above it
     * showed the sky's ring over a cut tower. Giga Gaia's summit (0x18d) never agrees either, but its ground slides
     * with layer 1 apart: CAMERA's. Nor does the falling Blackbird (location 0x1e1), CAMERA at 0, 0 as the scene pans the
     * plane on layer 0 over the sea, layer 1 on a map of its own whose ring the game never scrolls (+0x37 bit 1) and
     * which so tells nothing of the room's place: layer 0's. Taken at CAMERA, the view moved right as at a room's left
     * end, past the map's right one, a second wing tip there. */
    int own1 = rt_r8(scroll + 0x37) & 2;
    static uint32_t still_print[2];
    static int still_tile[2], still[2];
    if (still_print[axis] != print) still_print[axis] = print, still_tile[axis] = tile, still[axis] = !l1;
    else if (tile != still_tile[axis] || l1) still[axis] = 0;
    if (tile == cam >> 3) agreed[axis] = print, apart[axis] = l1;
    int d = (((ofs >> 3) - rt_r8(scroll + 0x8e + axis) + 1) & ring) - 1; /* BG2 on its ring origin, or a tile off it */
    int on_ring = (io_get16(0x0c) >> 14) == 1 && d <= 1;
    /* Most of the attract mode's rooms never set CAMERA: it stays an earlier scene's, by chance near them or not. Taken
     * at it, the view was off by up to 24 rows: windows of Magus's castle under the climb's start, another room's tiles
     * over the factory. A room that comes up away from CAMERA, or moves without it, is layer 0's for as long as it is
     * there. Not the Guardian's, where layer 0 is the machine falling. */
    static uint32_t lost_print[2];
    static int lost[2], lost_cam[2], lost_at[2];
    int dark = io_get16(0x6C), at = on_ring ? (tile + d) * 8 + (ofs & 7) : tile * 8;
    if (lost_print[axis] != print || (dark >> 14 == 2 && (dark & 31) >= 16))
        lost_print[axis] = print, lost_cam[axis] = cam, lost_at[axis] = at, lost[axis] = abs(tile - (cam >> 3)) > 1;
    else if (on_ring && at != lost_at[axis] && cam == lost_cam[axis] && !attract_room(0xdb)) lost[axis] = 1;
    if (lost[axis] && attract_running()) return at;
    if (agreed[axis] != print) return (still[axis] || own1) && on_ring ? (tile + d) * 8 + (ofs & 7) : cam;
    if (tile == cam >> 3 || l1 != apart[axis] || !on_ring) return cam;
    return (tile + d) * 8 + (ofs & 7);
}

/* The attract mode: the room's place on screen as this frame's BG2 shows it. The camera in RAM is the next frame's or
 * this one's there, by how the scenes before went, and taken for the next one's always, the camera smoothing slid the
 * picture a frame late: the pan in Robo's factory went a pixel on and back, its characters shaking. Not the Guardian's
 * room, where BG2 is the machine falling into it. */
static int room_location(void);
int ws_shown_place(int *x, int *y) {
    uint32_t scroll = rt_r32(SCROLL);
    if (!attract_running() || !ss_in_field() || !ram_ptr(scroll) || (io_get16(0x0c) >> 14) != 1 || room_location() == 0xdb) return 0;
    int at[2];
    for (int a = 0; a < 2; a++) {
        int ofs = io_get16(0x18 + 2 * a) & 511, d = (((ofs >> 3) - rt_r8(scroll + 0x8e + a) + 1) & (a ? 31 : 63)) - 1;
        if (d > 1) return 0;
        at[a] = (rt_r16(scroll + 4 + 4 * a) + d) * 8 + (ofs & 7);
    }
    *x = at[0], *y = at[1];
    return 1;
}

/* The location of the room on screen, for the tables keyed by location: the game sets the next scene's location
 * before its room. Leaving the End of Time for the parked Epoch (0x1d9), the location read 0x1d9 for 17 frames of the
 * fade while the End of Time still showed: as a narrow room its view jumped 488 px and its BGs repeated into the
 * margins, the map scrambled. A new location counts once the room (room_print) differs from the one the location
 * shown was taken in (the room may change before or after the location), or after LOCATION_WAIT frames (a location
 * in the same room); the first one seen (a state loaded) at once. The print compared with is the room's as it last
 * held for ROOM_HOLD frames in that location, not as the location was taken: a room loaded over two frames, or whose
 * bounds or first map row a scene changed since, differed from it for the whole visit, so the next location counted
 * at once on leaving and the room jumped sideways as it faded, laid out as the next one (#67). A room changed before
 * its location is newer than that. */
#define LOCATION_WAIT 60 /* frames */
#define ROOM_HOLD 30
static uint32_t ws_frame;
static int room_location(void) {
    static int last, shown;
    static uint32_t shown_print, changed_at, held_print, held_since;
    uint32_t scroll = rt_r32(SCROLL);
    int loc = rt_r16(LOCATION);
    uint32_t print = ram_ptr(scroll) ? room_print(scroll) : 0;
    if (!last) last = shown = loc, shown_print = print;
    if (loc != last) last = loc, changed_at = ws_frame;
    if (print != held_print) held_print = print, held_since = ws_frame;
    if (shown == loc && ws_frame - held_since >= ROOM_HOLD) shown_print = print;
    /* The attract mode knows when it leaves a room: its fight on Zenan Bridge changes the print just before. */
    if (shown != loc && !attract_leaving() && (print != shown_print || ws_frame - changed_at >= LOCATION_WAIT)) shown = loc, shown_print = print;
    return shown;
}

/* The elevator's room in 2300 A.D. (location 0x7f): the cab held on the screen as the ride starts (video.c held_bgs)
 * and the frame-before readings below are for it alone. */
int ws_elevator(void) { return room_location() == 0x7f; }

/* Lavos's room as Crono is saved there, back in time (#131). The Ocean Palace's scenes and Magus's flashback are the
 * same location, 0x1a7, but earlier in the story: its counter (the first byte of the SNES game's bank 7F, as in
 * local_achievements.c) is 0xC9 and 0xD2 in them, 0xD4 from Death Peak to the rescue. */
static int crono_rescue(void) {
    uint32_t bank = rt_r32(GAME_ADDR(0x02072088u, 0x020720a8u));
    return room_location() == 0x1a7 && ram_ptr(bank) && rt_r8(bank) >= 0xD4;
}

/* Lucca's house (location 0x004), where the Sun Stone's beam rises to the screen's top: above it, it goes on rising
 * as it did (video.c window_beyond), kept to this room as other effects' shapes carried on above are whole. */
int ws_lucca_beam(void) { return room_location() == 0x004; }

/* The Sun Shrine (2300 A.D., location 0xff), where the charged Moonstone's flash (BLDCNT brighten) changes at line 126,
 * two lines above the text box: those two lines and the room under the box keep its first line's blending (video.c),
 * kept to this room as MOTHER's light in Lavos's room needs its last line's. */
int ws_sun_shrine(void) { return room_location() == 0xff; }

/* Lavos's battle (location 0x1db), where his lasers get their own window fixes (video.c): kept to this room, as other
 * effect fixes kept breaking them. */
int ws_lavos_lasers(void) { return room_location() == 0x1db; }

/* BGs not zoomed out: the DS screen's picture of them scaled to the view (video.c bg_screen). Beside the stairs of
 * Magus's castle (location 0x1be) the moonlit sky (BG3, layer 1 on its own camera at half the room's speed) is art
 * 15 columns wide, the moon and clouds left of the tower: zoomed out, the view showed past its cut ends, black bands, the
 * moon again below, and at the stairs' ends the moon lines off the DS screen's place (#74). */
/* Layer 1's place in its map at the DS screen's top-left on its own camera, and its map's entries (BG3's) by tile row and
 * column, all 64: taken each frame (fill_field_margins). */
enum { SKY_MAP_COLS = 64, SKY_MAP_ROWS = 64 };
static int sky_left = INT_MIN, sky_top;
static uint16_t sky_map[SKY_MAP_ROWS * SKY_MAP_COLS];
int ws_screen_bgs(int *x, int *art, int *reach, int *top, const uint16_t **map) {
    if (!ss_in_field() || room_location() != TOWER_SKY || sky_left == INT_MIN) return 0;
    /* The tower's left side on the DS screen, by layer 0's scroll as drawn (BG2 on its ring): CAMERA runs a step ahead
     * of it while the party walks, and the sky stood 2 px off the tower, a gap or an overlap, till the party stopped. */
    uint32_t scroll = rt_r32(SCROLL);
    int h2 = io_get16(0x18);
    *x = TOWER_SKY_X - ((rt_r16(scroll + 4) + ((((h2 >> 3) - rt_r8(scroll + 0x8e) + 1) & 63) - 1)) * 8 + (h2 & 7));
    *art = TOWER_SKY_ART, *reach = TOWER_SKY_X - TOWER_SKY_WALL, *top = sky_top, *map = sky_map;
    return 8;
}

/* The Black Omen appearing over the Earth: as the Epoch is boarded (location 0x1f6), and in the attract mode. */
int ws_omen_scene(void) { return ss_in_field() && (room_location() == 0x1f6 || attract_omen()); }

/* The end the room is looked at from (end_rooms), or 0. It stays so while it holds (room_print): leaving the
 * Blackbird's wing, the location reads the next scene's (0x16e) for a few frames, and the view went back to the
 * middle. Nor before it is on screen (room_location): climbing out of the Blackbird's cell (0x173), the location reads
 * the wing's for the 14 frames of the fade, and the cell jumped 37 px to the left (#67). */
static int room_end(void) {
    static int held; /* the end */
    static uint32_t held_print;
    uint32_t scroll = rt_r32(SCROLL);
    if (!ram_ptr(scroll)) return held = 0;
    uint32_t print = room_print(scroll);
    for (size_t i = 0; i < sizeof end_rooms / sizeof *end_rooms; i++)
        if (room_location() == end_rooms[i].location) return held_print = print, held = end_rooms[i].end;
    return held = print == held_print ? held : 0;
}

/* The 4:3 view has stayed outside the room's bounds (OUTSIDE_FRAMES): they are not the view's. The Blackbird seen
 * from above (0x16e) is a cutscene the game pans by scrolling the BGs, its camera held below the bounds; their ends
 * shifted the view 85 and 232 pixels off and cut the plane at them. A room loading has the camera outside the new
 * bounds for a few frames only (after the Lab 32 race), within the map; a camera beyond the map (the Blackbird's,
 * at row 528 of a 512-row map) counts at once, or the scene started wrong for those frames. Counted by
 * ws_fill_margins, once a frame. */
#define OUTSIDE_FRAMES 8
static int outside_frames;

static int view_outside(uint32_t scroll) {
    int x = (int16_t)rt_r16(CAMERA), y = (int16_t)rt_r16(CAMERA + 2);
    /* The attract mode's CAMERA can be an earlier scene's (room_view): from the Guardian on, no room had ends, the
     * Black Omen's moon came round above its picture, and Zenan Bridge's other end showed beside the first. */
    if (attract_running()) x = room_view(0), y = room_view(1);
    int left = rt_r8(scroll + 0x16) * 16, right = (rt_r8(scroll + 0x17) + 1) * 16;
    int top = rt_r8(scroll + 0x18) * 16, bottom = (rt_r8(scroll + 0x19) + 1) * 16;
    if (!(x + SCREEN_W <= left || x >= right || y + SCREEN_H <= top || y >= bottom)) return 0;
    int map_w = (rt_r8(scroll + 0x1a) + 1) * 16, map_h = (rt_r8(scroll + 0x1b) + 1) * 16; /* layer 0's map */
    return x < 0 || y < 0 || x >= map_w || y >= map_h ? OUTSIDE_FRAMES : 1;
}

/* The parked Epoch is the room on screen. Everything that keeps the second Epoch's wing out of the view goes by this
 * alone, not by what the room's layers are found doing: the wing came back each time that changed for another room
 * (#119). By the room itself (room_print) once seen: taking off, the location reads the destination (0x1f7) for a few
 * frames before the scene changes, and again as the age selector gives the room back. */
static int parked_epoch(uint32_t scroll) {
    static int seen;
    static uint32_t seen_print;
    uint32_t print = room_print(scroll);
    if (room_location() == PARKED_EPOCH) seen = 1, seen_print = print;
    return seen && print == seen_print;
}

/* The room's columns, left..right in metatiles (16 px), inclusive: its bounds in the map, left +0x16, right +0x17
 * (top +0x18, bottom +0x19); the camera stays within them. The map can hold more than the room (neighbouring rooms
 * beside a house's), and wraps at its masks. 0 when there is none. */
static int room_columns(uint32_t scroll, int *l, int *r) {
    int left = rt_r8(scroll + 0x16), right = rt_r8(scroll + 0x17);
    if (parked_epoch(scroll) && right > PARKED_EPOCH_RIGHT) right = PARKED_EPOCH_RIGHT;
    *l = left, *r = right;
    return right >= left;
}

int ws_room_span(int *x0, int *x1) {
    if (!ss_in_field() || outside_frames >= OUTSIDE_FRAMES) return 0;
    uint32_t scroll = rt_r32(SCROLL);
    int left, right;
    if (!ram_ptr(scroll) || !room_columns(scroll, &left, &right)) return 0;
    /* The view's left in the map: the camera's (BG0's scroll can move on its own, an animated layer). */
    int view = room_view(0);
    *x0 = left * 16 - view;
    *x1 = (right + 1) * 16 - view;
    return 1;
}

int ws_view_span(int *x0, int *x1) {
    if (crono_rescue()) return 0; /* reflected at the sides instead (see picture_bgs) */
    if (!ws_room_span(x0, x1)) return 0;
    if (steam_ready) { /* the room and its edges */
        int a, b, view = room_view(0);
        se_span(&a, &b);
        int end = room_end();
        if (end >= 0) *x0 = a - view < *x0 ? a - view : *x0;
        if (end <= 0) *x1 = b - view > *x1 ? b - view : *x1;
    }
    return 1;
}

/* Layer 1 moved off layer 0 sideways by the scene, where it has edges. Moved only up or down, the columns beside the
 * room show its map past the room's sides, never the room: the falling floating islands (location 0x1ee) move layer 0
 * 16 lines down off layer 1, and kept, BG2's map past the room showed a copy of the falling part beside the screen.
 * A layer 1 repeating into the margins (the Blackbird's
 * clouds, location 0x16a) has none, and its drift is no move of the room's. Taken for one, the cells the edges leave
 * empty beside the plane kept BG2's ring: the plane's insides and half a fin beside the screen, where the Steam
 * release has the clouds. */
int ws_layers_apart(void) { return steam_ready && !own_l1 && (steam_bgs & 8) && layer_dc[1] && room_location() != 0x18d; }

int ws_steam_repeat(int bg, int *x, int *y) {
    bg = ws_map_source(bg);
    if (!steam_ready || !(steam_repeat >> bg & 1)) return 0;
    if (bg == 3 && l1_moved) *x = l1_ox, *y = l1_oy; /* layer 1 moving on its own camera: where it is */
    else *x = steam_ox[2], *y = steam_oy[2]; /* its own scroll is its drift: the room's place is layer 0's */
    return 1;
}

int ws_steam_bg(int bg, int *x, int *y) {
    bg = ws_map_source(bg);
    if (!steam_ready || !(steam_bgs >> bg & 1)) return 0;
    *x = steam_ox[bg], *y = steam_oy[bg];
    return 1;
}

/* The tile (packed, room_tile) shows nothing but black on BG2, which holds layer 0. */
static int tile_black(uint32_t t) {
    uint16_t e = map_entry(0, t), cnt = io_get16(0x0c);
    if (cnt & 0x80) return 0;
    uint32_t chr = 0x06000000u + ((io_get32(0) >> 24) & 7) * 0x10000u + ((cnt >> 2) & 15) * 0x4000u + (e & 0x3FFu) * 32;
    for (int i = 0; i < 32; i++) {
        const uint8_t *p = video_vram_ptr(chr + (uint32_t)i);
        if (!p) return 0;
        for (int n = 0; n < 2; n++) {
            uint32_t ix = (*p >> (4 * n)) & 15, color = 0;
            if (ix) memcpy(&color, &rt_palette[(e >> 12) * 32 + ix * 2], 2);
            if (color & 0x7FFF) return 0;
        }
    }
    return 1;
}

/* A metatile row of the void between rooms: across the bounds, one black metatile on layer 0, nothing on the others.
 * Beyond the bounds (the row above their top, below their bottom), layer 2 may hold stray tiles on fewer than half
 * of the row's (the Millennial Fair's south end: specks under the black, which the camera never shows). A layer
 * drifting on its own and blended over the others is an overlay, no part of the room: the fog inside Arris Dome
 * (2300 A.D.), layer 2 over every row of the map, kept the rows below the bounds from being the void, and the zoom out
 * showed them at the room's bottom end, a band of the map the game never draws. (Drifting under the room, a layer
 * is the sky beyond it: the clouds under the Blackbird's wing.) Blended onto the room's layer 0 (BG2, or BG1 for its
 * priority tiles), that is: as Dalton calls the Golem Boss over the Epoch, the game has every layer a first target with
 * no second one for a second, and the clouds, taken for an overlay, left the rows above and below the Epoch as void. */
/* Or not yet found drifting, with tiles in every row of its map, as the overlay has: Trann Dome's clouds (location
 * 0xd2, layer 2) drift a row every few frames and were found so ~20 frames in, the rows below the bounds turning into
 * the void then; the view went from centred in the room to its bottom end, a snap as the scene faded in (#139). */
static int covers_map(uint32_t scroll, uint32_t tilesets, int L) {
    int rows = (rt_r8(scroll + 0x1b + 2 * L) + 1) * 2;
    for (int r = 0; r < rows; r++)
        if (!(room_tile(scroll, tilesets, L, 0, r) & 0x3FF)) return 0;
    return 1;
}

static int overlays(uint32_t scroll, uint32_t tilesets) { /* bit 0 layer 1 (BG3), bit 1 layer 2 (BG0) */
    uint16_t bld = io_get16(0x50);
    if (((bld >> 6) & 3) != 1 || !(bld >> 8 & 6)) return 0;
    int blended = (bld >> 3 & 1) | (bld & 1) << 1, over = drift & blended;
    for (int L = 1; L < 3; L++)
        if ((blended & ~over) >> (L - 1) & 1 && covers_map(scroll, tilesets, L)) over |= 1 << (L - 1);
    return over;
}

static int void_row(uint32_t scroll, uint32_t tilesets, int left, int right, int r, int beyond) {
    uint32_t first[4];
    int stray = 0, over = overlays(scroll, tilesets);
    for (int i = 0; i < 4; i++) {
        first[i] = room_tile(scroll, tilesets, 0, left * 2 + (i & 1), r * 2 + (i >> 1));
        if (!tile_black(first[i])) return 0;
    }
    for (int m = left; m <= right; m++) {
        for (int i = 0; i < 4; i++) {
            int c = m * 2 + (i & 1), row = r * 2 + (i >> 1);
            if (room_tile(scroll, tilesets, 0, c, row) != first[i]) return 0;
            if (!(over & 1) && room_tile(scroll, tilesets, 1, c, row) & 0x3FF) return 0;
            if (!(over & 2) && room_tile(scroll, tilesets, 2, c, row) & 0x3FF && (!beyond || ++stray * 2 >= (right - left + 1) * 4)) return 0;
        }
    }
    return 1;
}

/* A metatile column of the void, as void_row, over rows top..bottom. */
static int void_column(uint32_t scroll, uint32_t tilesets, int top, int bottom, int m) {
    uint32_t first[4];
    int over = overlays(scroll, tilesets);
    for (int i = 0; i < 4; i++) {
        first[i] = room_tile(scroll, tilesets, 0, m * 2 + (i & 1), top * 2 + (i >> 1));
        if (!tile_black(first[i])) return 0;
    }
    for (int r = top; r <= bottom; r++) {
        for (int i = 0; i < 4; i++) {
            int c = m * 2 + (i & 1), row = r * 2 + (i >> 1);
            if (room_tile(scroll, tilesets, 0, c, row) != first[i]) return 0;
            if ((!(over & 1) && room_tile(scroll, tilesets, 1, c, row) & 0x3FF) || (!(over & 2) && room_tile(scroll, tilesets, 2, c, row) & 0x3FF)) return 0;
        }
    }
    return 1;
}

/* The map beyond the room's left and right ends is the void, over the rows the view shows: Fill screen sides has
 * nothing to show there (a forest's west end: tile 0 on every layer, the map's other end wrapped round). */
static void void_beyond_ends(int *left_void, int *right_void) {
    *left_void = *right_void = 0;
    uint32_t scroll = rt_r32(SCROLL), tilesets = rt_r32(TILESETS);
    if (!ram_ptr(scroll) || !ram_ptr(tilesets) || room_copy.of != rt_r32(ROOM)) return;
    int left = rt_r8(scroll + 0x16), right = rt_r8(scroll + 0x17), top = rt_r8(scroll + 0x18), bottom = rt_r8(scroll + 0x19);
    int view = room_view(1);
    int from = (view - field_rows) >> 4, to = (view + SCREEN_H - 1 + field_rows) >> 4;
    from = from < top ? top : from, to = to > bottom ? bottom : to;
    if (right < left || to < from) return;
    *left_void = void_column(scroll, tilesets, from, to, left - 1);
    *right_void = void_column(scroll, tilesets, from, to, right + 1);
}

/* The bounds can hold several rooms one above the other (the prison's towers), with the void between them; the
 * camera never shows the next one on the DS. So the rows end at the void on either side of the view's middle, though
 * never inside the 192 rows the game draws for itself. The whole bounds are looked through, not only the rows the view
 * reaches: a void row coming into reach as the camera moved cut the rows there at once, and the view, centred on a
 * room smaller than it, jumped by half of it (the camera wiggled walking down a hall, location 0x1e8). *top_void, *bottom_void (when not NULL): beyond that end of
 * the rows is the void (between rooms, or the map beyond the bounds). */
/* Rooms with art only in some rows (art_rows_rooms): the rows y0..y1 (from the view's top) keep within it, though
 * never inside the 192 rows the game draws. The art's rows are the camera's: as Giga Gaia's battle starts the ground
 * slides 256 px down layer 0's map with the camera held at 32, and taken from the view (layer 0's place) the rows above
 * the screen showed the ground's top again over the sky. The ground goes on below the screen there, where the view
 * then goes. */
static void art_rows(int view, int *y0, int *y1) {
    for (size_t i = 0; i < sizeof art_rows_rooms / sizeof *art_rows_rooms; i++)
        if (room_location() == art_rows_rooms[i].location) {
            int cam = (int16_t)rt_r16(CAMERA + 2);
            int a0 = art_rows_rooms[i].y0 - cam, a1 = view != cam ? SCREEN_H + 2 * field_rows : art_rows_rooms[i].y1 - cam;
            if (a0 > 0) a0 = 0;
            if (a1 < SCREEN_H) a1 = SCREEN_H;
            *y0 = *y0 > a0 ? *y0 : a0;
            *y1 = view != cam ? a1 : *y1 < a1 ? *y1 : a1;
        }
}

static int from_top;  /* room_rows: the view starts at the screen's top, whatever the rows below (Lavos's spikes) */
static int above_top; /* room_rows: the view is above the bounds' top, where a scene panned it */
static int room_rows(int *y0, int *y1, int *top_void, int *bottom_void) {
    above_top = 0, from_top = 0;
    if (!ss_in_field() || outside_frames >= OUTSIDE_FRAMES) return 0;
    uint32_t scroll = rt_r32(SCROLL), tilesets = rt_r32(TILESETS);
    if (!ram_ptr(scroll) || !ram_ptr(tilesets) || room_copy.of != rt_r32(ROOM)) return 0;
    int left = rt_r8(scroll + 0x16), right = rt_r8(scroll + 0x17), top = rt_r8(scroll + 0x18), bottom = rt_r8(scroll + 0x19);
    if (bottom < top || right < left) return 0;
    int view = room_view(1), middle = (view + SCREEN_H / 2) >> 4;
    /* Lavos's room in Magus's flashback (location 0x1a7): the game parks Lavos in layer 0's map below layers 1 and 2's
     * ends (tile row 32 on) until it moves him into place, within the bounds. The view stops where they end, so the
     * parked tiles never show under the screen as the scene fades in. */
    if (room_location() == 0x1a7)
        for (int L = 1; L < 3; L++) bottom = bottom < (int)rt_r8(scroll + 0x1b + 2 * L) ? bottom : (int)rt_r8(scroll + 0x1b + 2 * L);
    /* The falling floating islands (location 0x1ee): the bounds go 32 rows down, the map sky below row 12 but for
     * the part that falls into row 13, and the Steam release's edges end at row 13. Shown, the rows below the screen
     * had the sky under the island in the middle, land beside it. The view ends at row 12, the screen's bottom. */
    if (room_location() == 0x1ee && bottom > 12) bottom = 12;
    int from = top, to = bottom;
    if (middle >= top && middle <= bottom && !void_row(scroll, tilesets, left, right, middle, 0)) {
        for (int r = middle - 1; r >= top; r--) {
            if (void_row(scroll, tilesets, left, right, r, 0)) { from = r + 1; break; }
        }
        for (int r = middle + 1; r <= bottom; r++) {
            if (void_row(scroll, tilesets, left, right, r, 0)) { to = r - 1; break; }
        }
    }
    /* The rows the game draws above the bounds' top are the room's: Frog's opening of the Magic Mountain (location
     * 0xa3) pans the BGs 2 metatiles above it, and the rows beyond the screen there were cut black. The view's shift
     * stays as it was there (above_top): recomputed on rows cut at the view's metatile row, it took up the pan within
     * each row and moved by 8 px at once at each step (with camera smoothing, the pan went in jumps). */
    above_top = from == top && view < top * 16;
    if (above_top) from = view < 0 ? 0 : view >> 4;
    *y0 = from * 16 - view;
    *y1 = (to + 1) * 16 - view;
    /* The game's own rows are never beyond: a void row inside the view, or the camera past the bounds of a room taller
     * than the screen (the elevator ride, location 0x1a2: down to 162 px past its bottom). Its rows cut there and the
     * view moved up by as much, the fill's rows above it spanned more than the 32-row ring and overwrote the platform
     * the game draws, its top gone. */
    int tall = (bottom - top + 1) * 16 >= SCREEN_H;
    if (*y0 > 0 && (from > top || tall)) *y0 = 0;
    if (*y1 < SCREEN_H && (to < bottom || tall)) *y1 = SCREEN_H;
    /* The bounds at the map's own top or bottom: nothing of the map lies beyond (row -1 is the wrapped last one, and
     * the fill repeats the edge row there), so the view stops (a Zeal building whose roof is the map's first row). */
    int last = rt_r8(scroll + 0x1b); /* layer 0's map rows - 1 (metatiles) */
    if (top_void) *top_void = from > top || top == 0 || void_row(scroll, tilesets, left, right, top - 1, 1);
    if (bottom_void) *bottom_void = to < bottom || bottom >= last || void_row(scroll, tilesets, left, right, bottom + 1, 1);
    art_rows(view, y0, y1);
    /* Lavos in Magus's flashback (location 0x1a7) and over his ripples after the fight (0x1d3): his top spikes end at
     * the DS screen's sides, and no map holds them beyond (the Steam release's, 56 columns wide, has only the water
     * beside him). Shown above the screen, their corners stopped in a straight cut beside the water (#129). The view
     * starts at the screen's top, shifted down by all the rows shown above it, wherever the camera is: the bounds end
     * 16 lines under the screen, and centred in them the view kept 8 lines of water over him; as the camera pans down
     * after Magus's talk, the bounds' top came into the screen, the view went back to centring, and his cut top
     * showed again. */
    from_top = room_location() == 0x1a7 || room_location() == 0x1d3;
    /* The rows above stay drawn: the view glides a frame behind the camera as it pans, and with Lavos clipped at the
     * screen's top, a line or two of water showed over him. */
    if (from_top && top_void) *top_void = 1;
    return 1;
}

/* The rows the room's clip keeps (video.c room_clip). Beyond the bounds the map can go on with the room's scenery,
 * which the game draws when its view reaches there: Lavos's room (location 0x1a7) has the camera at its bounds' top,
 * and Lavos's top spikes in the map rows above, cut by the screen's edge on the DS; clipped at the bounds, the rows
 * above the screen showed the water where Lavos's top goes on. So the clip goes on over rows that are not the void
 * (void_row), within the rows shown, the view still stopping at the bounds. The rows shown are the view's, shifted at
 * the room's ends: counted from the camera, at Arris Dome's bottom end (2300 A.D.) the view's top rows, 14 above it,
 * were cut black, the fog over them gone, while at its top end the same rows showed. A room with fewer rows than the
 * view is clipped at its bounds: it is centred, and the map past both ends is shown, which the game never draws. Below
 * Death Peak (location 0x106, 224 rows against 240 or 226 at 80% and 85%) the cliffs' ground ended on a straight line
 * 8 rows above the view's bottom, the valley showing under it. */
int ws_short_room(void) { return short_room && !row_period[0]; }

int ws_room_rows(int *y0, int *y1) {
    int top_void, bottom_void;
    if (row_period[0] || !room_rows(y0, y1, &top_void, &bottom_void)) return 0; /* repeating: not clipped */
    if (short_room) return 1;
    uint32_t scroll = rt_r32(SCROLL), tilesets = rt_r32(TILESETS);
    int left = rt_r8(scroll + 0x16), right = rt_r8(scroll + 0x17), bottom = rt_r8(scroll + 0x19);
    int view = room_view(1), last = rt_r8(scroll + 0x1b), shown = view + view_y;
    for (int r = (*y0 + view) / 16 - 1; !top_void && r >= 0 && r * 16 + 16 > shown - field_rows && *y0 == (r + 1) * 16 - view; r--) {
        if (void_row(scroll, tilesets, left, right, r, 1)) break;
        *y0 = r * 16 - view;
    }
    for (int r = bottom + 1; !bottom_void && r <= last && r * 16 < shown + SCREEN_H + field_rows && *y1 == r * 16 - view; r++) {
        if (void_row(scroll, tilesets, left, right, r, 1)) break;
        *y1 = (r + 1) * 16 - view;
    }
    art_rows(view, y0, y1);
    /* The falling floating islands (location 0x1ee): the camera is 7 lines below the map's top, and as the islands
     * fall the game rewrites layer 1's first tile row with bits of their cliff tops, which only the screen's top line
     * shows. Shown above the screen, they stood as a broken edge over the second island. The view starts at the
     * screen's top, as it ends at its bottom (room_rows). */
    if (room_location() == 0x1ee && *y0 < 0) *y0 = 0;
    return 1;
}

int ws_sprite_origin(void) { /* the view as widened here, recognised by its shape (also after a state load) */
    uint32_t w = rt_r32(G2D_VIEW + 8);
    return w > FX(SCREEN_W) && w <= FX(SCREEN_W + 2 * VIDEO_MARGIN_MAX) ? (int)((w - FX(SCREEN_W)) / 8192) : 0;
}

int ws_sprite_rows(void) { return ws_sprite_origin() ? (int)((rt_r32(G2D_VIEW + 12) - FX(SCREEN_H)) / 8192) : 0; }

/* Widens the view to margin columns a side and rows above and below, moved by (dx, dy); 0 puts back a view widened
 * here (and leaves any other alone). */
static void set_sprite_view(int margin, int rows, int dx, int dy) {
    if (!margin && !ws_sprite_origin()) return;
    rt_w32(G2D_VIEW, FX(dx - margin));
    rt_w32(G2D_VIEW + 4, FX(dy - 1 - rows));
    rt_w32(G2D_VIEW + 8, FX(SCREEN_W + 2 * margin));
    rt_w32(G2D_VIEW + 12, FX(SCREEN_H + 2 * rows));
}

/* The field scene's renderer surface (scene secondary base *(0x0207088c) + 0xd748, view rect first). Its own
 * view is screen space: 0, 0, 1024 wide (no culling); the scene's draw (main 0x02041940) saves it, switches to
 * the G2D view above for world sprites (characters, gauges, damage numbers) and puts it back for the UI drawn in
 * screen coordinates (battle menus and their text, the command cursor). In the field that view starts at the
 * left margin, so the UI keeps its 4:3 place, centred. */
#define SCENE_SURFACE 0xd748u

static void set_screen_view(int margin) {
    uint32_t base = rt_r32(CURRENT_SCENE);
    if (!ram_ptr(base)) return;
    uint32_t s = base + SCENE_SURFACE;
    int32_t x = (int32_t)rt_r32(s);
    if (rt_r32(s + 4) || rt_r32(s + 8) != FX(1024) || x > 0 || x < -VIDEO_MARGIN_MAX * 4096) return; /* not its own view */
    rt_w32(s, FX(-margin));
}

/* A room one screen wide with a layer scrolling on its own (the clouds under the Epoch in flight: BG3 of a
 * 16-metatile room, its scroll moving down while the camera stays; the water around the parked Epoch: BG0, moving
 * both ways): that layer is a picture 256 wide, so its margins repeat it; beyond the room the other layers stay
 * empty (their map holds other rooms there, e.g. a sea of fire). The room's own layer (BG2) must agree with its
 * ring origin (a shaking screen moves every layer). Once seen off its ring origin, a layer keeps repeating while
 * it stays in the room: in passing, its scroll agrees with the origin for a frame (the clouds at VOFS 0 and 256),
 * which would blank the margins. So do BG2's own steps: walking, the origin in RAM is a tile ahead of the frame's
 * scroll for one frame at each tile (VOFS 198 with row 25), so what already repeats carries on through a BG2 a
 * tile off, and nothing starts repeating there. A layer blended onto a repeated one repeats with it (the parked Epoch's water
 * is BG0 with a grey BG3 added onto it, BLDCNT 0x014a: without it the sides were dimmer), and keeps repeating
 * while the room stays: as the Epoch warps, the game brightens instead (BLDCNT 0x00bf), and the opaque BG3 then
 * covers the water, as it must beside the screen too. */
#define ROOM_SETTLE 8 /* frames */
#define DRIFT_STEP 8  /* rows: the most a drifting layer moves in a frame */
#define DRIFT_STEPS 2
static int repeat_bgs;
static uint32_t repeat_room; /* the room map and location the layers were seen moving in */

int ws_repeat_bgs(void) { return repeat_bgs; }
int ws_free_bgs(void) { return free_bgs; }


/* The rows after which BG bg's picture is the same again, in a room that repeats down its rows (0: it does not). */
int ws_bg_row_period(int bg) {
    static const int layer_of_bg[4] = {2, 0, 0, 1};
    return row_period[0] ? 16 * row_period[layer_of_bg[bg]] : 0;
}

/* Rooms with a layer scrolling on its own whose 512-wide map holds a picture wider than the screen: shown as drawn
 * beyond the screen's sides (and the room's ends) instead of repeating its columns, from the room's first frame.
 * Lavos's room (0x1d3): the ripples around him on BG3, whose map goes on with the rings on both sides. Repeated, its
 * 256 columns showed seams at the 4:3 picture's sides, and in the room's first frames (the fade to him), before the
 * layer was seen scrolling on its own, the margins were black: a box. */
/* Rooms with a layer scrolling on its own from their first frame (BGs by location): fill_field_margins. The parked
 * Epoch (0x1d9): BG0's water, with BG3 added onto it (BLDCNT 0x014a), starts at its ring origin as the Epoch lands
 * from the time gate; for the ~60 frames until it was seen off it, the gate's white light showed in the 4:3 view
 * only. */
static const struct { uint16_t location; uint8_t bgs; } repeat_rooms[] = {{0x1b0, 1 << 3}, {0x1c1, 1 << 3}, {0x1d9, 1 | 1 << 3}};

static const struct { uint16_t location; uint8_t bgs; } wide_picture_rooms[] = {{0x1d3, 1 << 3 | 1}};

/* So is a layer scrolling on its own seen scrolling sideways while the room's held still (measure_rates): it shows
 * every column of its map on the DS screen in turn, so its 512 columns are one seamless picture. Repeated, the fog of
 * Arris Dome's lower floors (BG0, drifting both ways) broke off beside the screen, the screen's columns again. */
static int sideways_bgs;

int ws_wide_picture_bgs(void) {
    if (!ss_in_field()) return 0;
    for (size_t i = 0; i < sizeof wide_picture_rooms / sizeof *wide_picture_rooms; i++)
        if (room_location() == wide_picture_rooms[i].location) return wide_picture_rooms[i].bgs;
    return sideways_bgs & repeat_bgs;
}

/* One-screen rooms whose BGs hold a radial picture centred in the room (BGs by location): video.c stretches it
 * about the room's middle to the view's edges. Lavos's core (0x1df): the green rays around the battle on BG2 (BG1
 * its priority tiles). Its map and tiles never change: the game cycles colours 1-14 of palettes 5-7 (one step every
 * 2 frames), and along each ray a pixel's colour number goes up by one every ~5% further out, so the colours flow
 * along the rays. The room map beyond its 16 columns holds dark bands of other tiles, and beyond the room the margins
 * were black: a 4:3 box. The rays are added onto BG3, the core's background picture (near black at first, a forest in
 * its last form), its lines wavering by HDMA (HOFS -2..2 against the room's, a wave 28 lines long): not stretched to
 * the view, it is drawn as the DS screen shows it, in the room's middle (video.c radial_kept). */
static const struct { uint16_t location; uint8_t bgs; } radial_rooms[] = {{0x1df, 1 << 1 | 1 << 2}};

int ws_radial(WsRadial *r) {
    if (!ss_in_field() || !ws_room_span(&r->x0, &r->x1) || r->x1 - r->x0 != SCREEN_W) return 0;
    uint32_t scroll = rt_r32(SCROLL);
    if (!ram_ptr(scroll) || rt_r8(scroll + 0x19) < rt_r8(scroll + 0x18)) return 0;
    for (size_t i = 0; i < sizeof radial_rooms / sizeof *radial_rooms; i++) {
        if (room_location() != radial_rooms[i].location) continue;
        int view = room_view(1); /* the room's rows (+0x18, +0x19: top, bottom metatiles, inclusive) */
        r->y0 = rt_r8(scroll + 0x18) * 16 - view, r->y1 = (rt_r8(scroll + 0x19) + 1) * 16 - view;
        return radial_rooms[i].bgs;
    }
    return 0;
}

static int picture_bgs;
int ws_picture_bgs(void) { return picture_bgs; }
/* Lavos's room (location 0x1a7): the water, BG3 and BG0, scrolls down maps whose rows go on round with no seam.
 * Reflected at the view's top and bottom, its waves turned back there and ran the other way; blended over the room from
 * a loaded state's start, they were an overlay, its edge rows stretched into streaks. */
int ws_ring_bgs(void) { return room_location() == 0x1a7 ? 1 << 3 | 1 : 0; }
static int zoom_bgs; /* BGs scaled to cover the view whatever else they are (Death Peak's summit's sky, video.c bg_zoomed) */
/* Pictures seen in this room not blended over it: reflected at the sides, so they stay reflected once blended (not an
 * overlay, its edges stretched). Lavos's room (location 0x1a7): its water, BG3, loads reflected and is blended over
 * the room once the party shows; stretched, the rows below the screen were streaks (#131). */
static int seen_room = -1, seen_pictures;
int ws_seen_pictures(void) { return seen_pictures; }
int ws_zoom_bgs(void) { return zoom_bgs; }
/* The scaled sky's sun and glow (zoom_bgs): its columns on the screen, from the screen's top row. */
void ws_zoom_sun(int *x0, int *x1) {
    int after = room_location() == 0x1ad; /* the eclipse after Crono's return */
    *x0 = after ? 53 : 50, *x1 = after ? 185 : 181;
}

/* The BG is within a tile of the ring origin (column, row), both ways. */
static int bg_near_at(int bg, int col, int row) {
    int dc = (io_get16(0x10 + 4 * bg) >> 3) - col, dr = (io_get16(0x12 + 4 * bg) >> 3) - row;
    return ((dc + 1) & 63) <= 2 && ((dr + 1) & 31) <= 2;
}

/* The BG is within a tile of layer L's ring origin, both ways. */
static int bg_near(int bg, uint32_t scroll, int L) {
    return bg_near_at(bg, rt_r8(scroll + 0x8e + 2 * L), rt_r8(scroll + 0x8f + 2 * L));
}

/* The BG is a 512x256 text map within a tile of layer L's ring origin. */
static int bg_on_layer(int bg, uint32_t scroll, int L) {
    return (io_get16(0x08 + 2 * bg) >> 14) == 1 && bg_near(bg, scroll, L);
}

/* 0: not a 512x256 text BG; 1: one on layer L's ring origin, or a tile off it (the origin in RAM is a tile ahead
 * for a frame at each tile); 2: one further off. Counted as off at those steps, the elevator ride's shaft walls
 * (location 0x1a2: BG3 on its own camera, a tile every 4 frames) repeated into the margins for a frame or three
 * at each, the margins blinking between walls and void. */
static int scrolls_alone(int bg, uint32_t scroll, int L) {
    if ((io_get16(0x08 + 2 * bg) >> 14) != 1) return 0;
    return bg_follows(bg, scroll, L) || bg_near(bg, scroll, L) ? 1 : 2;
}

static int field_margin; /* this frame's margin columns in the field, 0 elsewhere */

/* Field object visibility (ov004 0x02130dbc, r0 = object): true while the object's tile lies within the view
 * columns *(SCROLL)+4 - 4 .. *(SCROLL)+6 + 4 (clamped to the room) and the matching rows. Those two fields are
 * the camera's own (map streaming uses them too), so they are widened to the shown view only for the call: the
 * margins, moved by the view's shift at a room's end (the sprite view's, set_sprite_view). Widened by the shift on
 * both sides, the objects passed spanned more than the 512 px rt_ws_draw_cell tells apart. */
/* The game keeps an object whose place lies up to 2 tiles above the view's top: enough at the DS screen's edge, but an
 * object's art can hang well below its place. The table settings in the dining hall beside the castle's kitchen are
 * one object placed 74 px above its plates: zoomed out, the plates came into the rows above the DS screen while the
 * object was still culled, and showed suddenly once its place reached the view. Zoomed out, the view's top reaches
 * this much further up. */
#define ART_BELOW 80 /* px */
/* The Black Omen's entrance (location 0x1c1): the Epoch flies past from below, again and again. The game stops it 17 px
 * past the DS screen's right edge and hides it there (its object's byte +0x31 cleared) for 5 s before the next pass: in
 * the margins it vanished in mid air (#148). Here it stays shown for that time and is drawn going on as it flew, until
 * it is out of the view: the drawing only, the game's place for it stays. The field's objects are 0x58 bytes each, the
 * scene's actors (0x158 each, their sprite instance at +0x5ae8) in order from the second on. */
#define OMEN_ENTRANCE 0x1c1
#define OMEN_EPOCH 16
#define OMEN_EPOCH_END 0x11 /* the metatile column it stops in */
#define OMEN_EPOCH_OBJECT (GAME_ADDR(0x020745dcu, 0x020745fcu) + (OMEN_EPOCH + 1) * 0x58u)
/* A whole pass: the pixels it moves, in how many frames. */
#define OMEN_EPOCH_DX 105
#define OMEN_EPOCH_DY -161
#define OMEN_EPOCH_FRAMES 457

static int omen_epoch_keep(uint32_t object) { /* once a frame: it is hidden, and to be shown all the same */
    if (rt_r16(LOCATION) != OMEN_ENTRANCE) omen_epoch_gone = -1;
    else if (object == OMEN_EPOCH_OBJECT) {
        if (rt_r8(object + 0x31)) omen_epoch_gone = 0;
        else if (rt_r8(object + 0x27) != OMEN_EPOCH_END) omen_epoch_gone = -1;
        else if (omen_epoch_gone >= 0) return ++omen_epoch_gone;
    }
    return 0;
}

static void game_object_visible(CPU *cpu) { rt_call_wrapped(cpu, "ov004", 0x02130dbcu); } /* the original */
void rt_ws_object_visible(CPU *cpu) {
    if (!cpu->resume_pc) attract_object(R[0]), objects_placed = 1;
    uint32_t scroll = rt_r32(SCROLL);
    int dl = (next_x - field_margin) >> 3, dr = (next_x + field_margin + 7) >> 3; /* tiles, floor and ceiling */
    int dt = (next_y - field_rows - (field_rows ? ART_BELOW : 0)) >> 3, db = (next_y + field_rows + 7) >> 3;
    if ((!field_margin && !field_rows && !next_x && !next_y) || !ram_ptr(scroll) || cpu->resume_pc) {
        game_object_visible(cpu);
        return;
    }
    uint32_t kept = omen_epoch_keep(R[0]) ? R[0] + 0x31 : 0;
    if (kept) db -= OMEN_EPOCH_DY / 8; /* it is drawn above its place: in the view with its place below it */
    int left = rt_r16(scroll + 4), right = rt_r16(scroll + 6), top = rt_r16(scroll + 8), bottom = rt_r16(scroll + 0xa);
    rt_w16(scroll + 4, (uint16_t)(left + dl > 0 ? left + dl : 0));
    rt_w16(scroll + 6, (uint16_t)(right + dr > 0 ? right + dr : 0));
    rt_w16(scroll + 8, (uint16_t)(top + dt > 0 ? top + dt : 0));
    rt_w16(scroll + 0xa, (uint16_t)(bottom + db > 0 ? bottom + db : 0));
    if (kept) rt_w8(kept, 1);
    game_object_visible(cpu);
    if (kept) rt_w8(kept, 0);
    rt_w16(scroll + 4, (uint16_t)left);
    rt_w16(scroll + 6, (uint16_t)right);
    rt_w16(scroll + 8, (uint16_t)top);
    rt_w16(scroll + 0xa, (uint16_t)bottom);
}

/* Zoom out: a sprite's Y in OAM has 8 bits, which told the DS's 192 rows and the sprites above them apart but not
 * the 248 rows here, and the text box's and menus' sprites must stay out of the zoomed picture. Both are known only
 * while the sprite is drawn, so they are kept in bits of attribute 1 that sprites without rotation leave unused
 * (WS_OAM_ABOVE, WS_OAM_UI; video.c reads them):
 *   - main 0x02019fd4 (r0 = the renderer surface, view rect first) draws a cell from the place at +0x10 of the current
 *     matrix (*(*(0x0201a3d4)) + 0x2c, or the default *(0x0201a3d8)) less the view's top-left, and its sprites lie
 *     within 8 bits of that: so it says which of the two a sprite's Y is;
 *   - the surface's own view is 1024 wide (screen coordinates: set_screen_view); world sprites use the G2D view;
 *   - in a battle, the scene's draw also uses the G2D view for its first list of sprites (main 0x02041940, the call
 *     returning to 0x02041a34), the HUD beside the menus: gauges, HP / MP, the menu's hand, one sprite each on the rows
 *     of the panel, at the top of the screen or the bottom. They become UI too, put back where the screen's own view
 *     would have them: the shift of the view at a room's ends is not theirs, with or without zoom out. The same list's
 *     other cells stay in the world: the target's bracket (4 sprites) and the hand over a target, the cell after it;
 *   - in the field, the scene's draw (main 0x0204171c) does the same for its list of 41 widgets before the characters
 *     (the call returning to 0x02041800): the hand of a text box's choices (the elevator's Up / Down / Cancel), placed
 *     in screen coordinates beside the box. They are UI, put back the same way;
 *   - in a battle, the numbers over the actors ("Miss!", damage) are UI objects drawn with the surface's own view (the
 *     scene's layer-1 objects, main 0x0203ce98: slots of 0x18 bytes at +0xb70 of the list at *(0x02041bd0), each with
 *     entries of 0x9c bytes, each entry drawn by main 0x020345dc), placed by main 0x0203cf4c (r1 = the slot) at the
 *     actor's place in screen coordinates (ov003 0x0214a2a2, from the SNES battle's screen X and Y). They go with the
 *     world: the view's shift at a room's ends is theirs (`world_slots`; they stood off their actor by it);
 *   - main 0x02048098 (r0 = the sprite's attributes) enters each sprite. While the byte at 0x020fd614 is set, it also
 *     chooses the sprite's priority by comparing its Y with the threshold at 0x020fd618, in the DS screen's rows, so
 *     for the call that threshold is put where the comparison comes out as it would have there. */
#define CELL_MATRIX_PTR 0x0201a3d4u
#define CELL_DEFAULT_MATRIX 0x0201a3d8u
#define OAM_PRIORITY_ON GAME_ADDR(0x020fd614u, 0x020fd634u)
#define OAM_PRIORITY_Y GAME_ADDR(0x020fd618u, 0x020fd638u)

#define BATTLE_HUD_LIST GAME_ADDR(0x02041a34u, 0x02041a64u)
#define BATTLE_HUD_TOP 132 /* the DS screen's row */
#define FIELD_UI_LIST GAME_ADDR(0x02041800u, 0x02041830u)

static int cell_y, cell_ui, cell_hud, cell_known;
static int cell_world; /* a UI object placed at an actor's place (world_slots) */

/* The scene's layer-1 objects placed at an actor's place, by slot; the entry being drawn is one of theirs. */
#define UI_OBJECTS GAME_ADDR(0x02041bd0u, 0x02041c00u) /* the list (a pointer to it) */
#define UI_PLACED_AT_ACTOR 0x0214a2a6u                  /* ov003, return address of the placing call */
static uint8_t world_slots[0x80];
static int drawing_world;

static uint32_t ui_slot(uint32_t list, uint32_t slot) { return list + 0xb70 + slot * 0x18; }

void rt_ws_place_ui(CPU *cpu) { /* main 0x0203cf4c (r0 = the list, r1 = the slot, r2 = x, r3 = y) */
    if (R[1] < sizeof world_slots) world_slots[R[1]] = rt_overlay_resident(3) && (R[14] & ~1u) == UI_PLACED_AT_ACTOR;
    rt_call_wrapped(cpu, "main", GAME_ADDR(0x0203cf4cu, 0x0203cf7cu));
}

/* The entry (r0) lies in a slot placed at an actor's place: its entries as main 0x0203ce98 counts them. */
static int entry_in_world_slot(uint32_t entry) {
    uint32_t list = rt_r32(UI_OBJECTS);
    if (!ram_ptr(list)) return 0;
    for (uint32_t i = 0; i < sizeof world_slots; i++) {
        if (!world_slots[i]) continue;
        uint32_t s = ui_slot(list, i), w = rt_r8(s + 0x14), base = rt_r32(s + 8);
        if (!rt_r8(s) || !w) continue;
        uint32_t n = ((rt_r16(s + 0xc) + w - 1) / w) * ((rt_r16(s + 0xe) + 7u) / 8);
        if (entry >= base && entry < base + n * 0x9c) return 1;
    }
    return 0;
}

void rt_ws_draw_ui_entry(CPU *cpu) { /* main 0x020345dc (r0 = the entry) */
    int was = drawing_world;
    /* Zoomed out too: not one of theirs, a number was moved with the UI's rows to the view's top or bottom
     * (ui_to_edges) by the band it touched, jumping as it bounced. */
    drawing_world = (next_x || next_y || field_rows) && entry_in_world_slot(R[0]);
    rt_call_wrapped(cpu, "main", GAME_ADDR(0x020345dcu, 0x020345e8u));
    drawing_world = was;
}

/* In the current call chain, within the scene's draw: the return address into it. */
static int called_from(const CPU *cpu, uint32_t ret) {
    for (uint32_t i = cpu->ret_depth, n = 0; i > 0 && n < 12; i--, n++) {
        if (cpu->ret_stack[i - 1] == ret) return 1;
    }
    return 0;
}

/* A cell of the HUD's list (cell: its entry in the 8-byte table, sprite count first) at this row on the DS screen. */
static int battle_hud_cell(const CPU *cpu, uint32_t cell, int row) {
    return rt_overlay_resident(3) && rt_r16(cell) == 1 && rt_r16(cell - 8) != 4 &&
           (row < SCREEN_H - BATTLE_HUD_TOP || row >= BATTLE_HUD_TOP) && called_from(cpu, BATTLE_HUD_LIST);
}

/* Actors that leave the DS screen and stop there: the game parks an actor just past its edge when it is done with it
 * (the dactyls flying off with the party, 16 rows above the screen until the fade), out of sight on the DS but in the
 * margins or the zoom out's rows here, where they hung at the view's edge. Such an actor is drawn going on at the
 * speed it had, until it is out of the view too: the drawing only, the game's place for it stays. Told by its sprite
 * instance (main 0x02019fd4's r1, the same every frame) when drawn as an actor (the call returning to 0x020482d4).
 * Its speed is that over its last DRIFT_SPAN moves (actors move and are drawn every other frame or so); not moved for
 * DRIFT_STILL frames it has stopped, and goes on from its last place while all its sprites are off the DS screen
 * there, having left it in those moves (one pacing beyond the screen stays put). Moved again, it is drawn where it is.
 * Its moves are in the room (its place from the camera, plus the camera), so the camera scrolling is none of them. Only
 * in drift_rooms: elsewhere actors stopped off the DS screen stay where the game has them (a woman in the castle, left
 * beyond the screen as the camera stopped at the room's left end, flew off to the right). In a room the party also
 * walks in, the party alone (party_cell): the view goes with it, so it stops off the screen in a scene only. Parked
 * there, a character takes its standing pose at once: drawn going on, it slid up at the view's edge on its feet. So it
 * is out of the view as soon as its pose (cell_pose) is not the one it moved in. */
#define ACTOR_CELL GAME_ADDR(0x020482d4u, 0x02048304u)
static const struct { uint16_t location; uint8_t party; } drift_rooms[] = {
    {0x127, 0}, /* the dactyls flying off with the party */
    {0x1a8, 1}, /* the Last Village: Dalton blows the party down off the screen, where it stands up until the fade */
};
#define DRIFT_SLOTS 32
#define DRIFT_SPAN 8
#define DRIFT_STILL 6
#define DRIFT_GAP 4 /* frames an instance may go undrawn and still be the same */
typedef struct Drift {
    uint32_t cell, seen;           /* the sprite instance, the frame it was last drawn */
    int32_t x[DRIFT_SPAN + 1], y[DRIFT_SPAN + 1]; /* its places (fixed point), the last first */
    uint32_t at[DRIFT_SPAN + 1];   /* the frames it moved to them */
    int moves;                     /* places kept (up to DRIFT_SPAN + 1) */
    int off, l, t, r, b;           /* its sprites were all off the DS screen; their extent there this frame */
    int on;                        /* it was on the DS screen since these moves began */
    uint32_t pose;                 /* its pose at its last move (cell_pose) */
} Drift;
static Drift drifts[DRIFT_SLOTS], *drawn_drift;
static int drift_dx, drift_dy; /* the drawn instance's drift (pixels) */
static uint32_t ws_frame; /* counts ws_fill_margins calls: the game's frames */

static Drift *drift_of(uint32_t cell) {
    Drift *free = NULL;
    for (int i = 0; i < DRIFT_SLOTS; i++) {
        Drift *d = &drifts[i];
        if (d->cell == cell && ws_frame - d->seen <= DRIFT_GAP) return d;
        if (!free || ws_frame - d->seen > ws_frame - free->seen) free = d;
    }
    memset(free, 0, sizeof *free);
    free->cell = cell, free->seen = ws_frame - DRIFT_GAP - 1; /* new */
    return free;
}

/* An instance's pose: its first sprite's place, shape and size (attributes 0 and 1), rewritten for each pose. */
static uint32_t cell_pose(uint32_t cell) {
    uint32_t sprites = rt_r32(cell + 4);
    return ram_ptr(sprites) ? rt_r16(sprites) | (uint32_t)rt_r16(sprites + 2) << 16 : 0;
}

/* How far to draw the actor's instance from its place (fixed point): its drift this frame. party: only the party goes on here. */
static void drift_by(uint32_t cell, int party, int32_t x, int32_t y, int32_t *dx, int32_t *dy) {
    Drift *d = drift_of(cell);
    drawn_drift = d;
    if (d->seen != ws_frame) { /* its first draw this frame */
        int fresh = ws_frame - d->seen > DRIFT_GAP;
        int drawn = d->r > d->l;
        if (drawn) d->off = d->r <= 0 || d->l >= SCREEN_W || d->b <= 0 || d->t >= SCREEN_H; /* last frame's (none: culled, gone on) */
        d->l = d->t = INT32_MAX, d->r = d->b = INT32_MIN;
        d->seen = ws_frame;
        if (fresh || x != d->x[0] || y != d->y[0]) { /* new, or moving (again after a stop: its speed anew) */
            if (fresh || ws_frame - d->at[0] >= DRIFT_STILL) d->moves = 0, d->on = 0;
            memmove(d->x + 1, d->x, DRIFT_SPAN * sizeof *d->x), memmove(d->y + 1, d->y, DRIFT_SPAN * sizeof *d->y);
            memmove(d->at + 1, d->at, DRIFT_SPAN * sizeof *d->at);
            d->x[0] = x, d->y[0] = y, d->at[0] = ws_frame, d->pose = cell_pose(cell);
            if (d->moves <= DRIFT_SPAN) d->moves++;
        }
        if (drawn && !d->off) d->on = 1; /* not one pacing beyond the screen */
    }
    *dx = *dy = 0;
    uint32_t still = ws_frame - d->at[0], span = d->at[0] - d->at[DRIFT_SPAN];
    int parked = party && still && cell_pose(cell) != d->pose;
    if (d->moves > DRIFT_SPAN && (still >= DRIFT_STILL || parked) && d->off && d->on && span) {
        int64_t t = still < 1024 && !parked ? still : 1024; /* 1024 frames: far beyond any view */
        *dx = (int32_t)((int64_t)(d->x[0] - d->x[DRIFT_SPAN]) * t / span);
        *dy = (int32_t)((int64_t)(d->y[0] - d->y[DRIFT_SPAN]) * t / span);
    }
}

/* The sprite instance is a party character's: the scene's actors are 0x158 bytes each, their instance at +0x5ae8 from
 * the scene, the 7 characters first (Crono, Marle, Lucca, Robo, Frog, Ayla, Magus), as the event scripts count them. */
static int party_cell(uint32_t cell) {
    uint32_t base = rt_r32(CURRENT_SCENE);
    if (!ram_ptr(base)) return 0;
    for (uint32_t i = 0; i < 7; i++)
        if (rt_r32(base + 0x5ae8u + i * 0x158u) == cell) return 1;
    return 0;
}

/* The actor's instance goes on off the DS screen in this room (drift_rooms): 1, or 2 where only the party does. */
static int drifts_here(uint32_t cell) {
    for (size_t i = 0; i < sizeof drift_rooms / sizeof *drift_rooms; i++)
        if (rt_r16(LOCATION) == drift_rooms[i].location) return !drift_rooms[i].party ? 1 : party_cell(cell) ? 2 : 0;
    return 0;
}

static int omen_epoch_cell(uint32_t cell) {
    uint32_t base = rt_r32(CURRENT_SCENE);
    return ram_ptr(base) && rt_r32(base + 0x5ae8u + OMEN_EPOCH * 0x158u) == cell;
}

static void game_draw_cell(CPU *cpu) { rt_call_wrapped(cpu, "main", 0x02019fd4u); } /* the original */
void rt_ws_draw_cell(CPU *cpu) {
    int gone = omen_epoch_gone > 0 && rt_r16(LOCATION) == OMEN_ENTRANCE && omen_epoch_cell(R[1]) ? omen_epoch_gone : 0;
    if ((!field_rows && !next_x && !next_y && !gone) || cpu->resume_pc) {
        game_draw_cell(cpu);
        return;
    }
    uint32_t surface = R[0], core = rt_r32(rt_r32(CELL_MATRIX_PTR)), matrix = ram_ptr(core) ? rt_r32(core + 0x2c) : 0;
    if (!matrix) matrix = rt_r32(CELL_DEFAULT_MATRIX);
    cell_y = (int32_t)(rt_r32(matrix + 0x14) - rt_r32(surface + 4)) / 4096;
    cell_ui = rt_r32(surface + 8) == FX(1024);
    /* Another surface (the bottom screen's) is none of this. */
    cell_known = cell_ui || (rt_r32(surface) == rt_r32(G2D_VIEW) && rt_r32(surface + 8) == rt_r32(G2D_VIEW + 8));
    cell_hud = !cell_ui && (battle_hud_cell(cpu, R[1], cell_y - field_rows + next_y) || called_from(cpu, FIELD_UI_LIST));
    cell_world = cell_ui && drawing_world;
    /* The game places an object's cell at its X from the camera in 9 bits, -128..383 (the DS screen's middle +-256):
     * at a room's left end the view's shift and the right margin reach past 383 (85 + 93 px beyond the 256), and the
     * creatures there showed at the left, culled, until the camera came closer. Of X and X +- 512, the one nearest
     * the view's middle (the objects drawn lie within 512 px around it, rt_ws_object_visible). */
    uint32_t place = rt_r32(matrix + 0x10);
    if (!cell_ui && cell_known && field_margin) {
        int64_t x = (int32_t)place, middle = (int64_t)(int32_t)rt_r32(surface) + (int32_t)rt_r32(surface + 8) / 2;
        int64_t best = x;
        for (int k = -1; k <= 1; k += 2) {
            int64_t c = x + (int64_t)k * FX(512);
            if (llabs(c - middle) < llabs(best - middle)) best = c;
        }
        if (best != x) rt_w32(matrix + 0x10, (uint32_t)(int32_t)best);
    }
    uint32_t height = rt_r32(matrix + 0x14);
    drawn_drift = NULL;
    int drifts = !cell_ui && cell_known && called_from(cpu, ACTOR_CELL) ? drifts_here(R[1]) : 0;
    if (drifts) {
        int32_t dx, dy, room_x = (int32_t)rt_r32(matrix + 0x10) + FX((int16_t)rt_r16(CAMERA));
        drift_by(R[1], drifts == 2, room_x, (int32_t)height + FX((int16_t)rt_r16(CAMERA + 2)), &dx, &dy);
        if (dx || dy) {
            rt_w32(matrix + 0x10, rt_r32(matrix + 0x10) + (uint32_t)dx), rt_w32(matrix + 0x14, height + (uint32_t)dy);
            cell_y += dy / 4096;
        }
        drift_dy = dy / 4096, drift_dx = dx / 4096;
    }
    if (gone) {
        int32_t dx = OMEN_EPOCH_DX * 4096 / OMEN_EPOCH_FRAMES * gone, dy = OMEN_EPOCH_DY * 4096 / OMEN_EPOCH_FRAMES * gone;
        rt_w32(matrix + 0x10, rt_r32(matrix + 0x10) + (uint32_t)dx);
        rt_w32(matrix + 0x14, height + (uint32_t)dy);
        cell_y += dy / 4096;
    }
    /* Above or below the view: not drawn, as its 8-bit Y would come back in at the other end. */
    if (!gone || (cell_y > -32 && cell_y < SCREEN_H + 2 * field_rows + 32)) game_draw_cell(cpu);
    rt_w32(matrix + 0x10, place);
    rt_w32(matrix + 0x14, height);
    drawn_drift = NULL;
    cell_known = cell_world = 0;
}

/* A battle effect's sprite object placed each frame (ov000 0x0210efe4, r0 = the effect: its screen Y at +0x1ca4, which
 * the call then moves on) is shown only while its Y is within -63..191, the DS screen and the 64 rows above it;
 * elsewhere it is hidden. The view drawn here reaches further (zoom out's rows, the view's shift at a room's ends):
 * Frog Squash's eyes went at the top of each bounce, leaving holes in the frog shown above the screen, whose BG had
 * stopped rising there (its VOFS held at 66, the eyes going on 20 rows higher, hidden). An object leaving the range
 * from where it was shown, within the view's reach, stays shown at the range's edge: the call goes as with its Y
 * there. One coming from beyond (the frog dropping in from above) is left hidden. */
void rt_ws_effect_sprite(CPU *cpu) {
    static uint32_t held; /* the effect whose object was shown last frame, at its Y or the edge */
    uint32_t effect = R[0], at = effect + 0x1ca4;
    int y = (int16_t)rt_r16(at), up = field_rows - next_y, down = field_rows + next_y;
    int edge = y <= -64 && y > -64 - up ? -63 : y >= 192 && y < 192 + down ? 191 : 0;
    if (!edge || held != effect || cpu->resume_pc) {
        held = !edge && y > -64 && y < 192 ? effect : 0;
        rt_call_wrapped(cpu, "ov000", GAME_ADDR(0x0210efe4u, 0x0210f004u));
        return;
    }
    rt_w16(at, (uint16_t)edge);
    rt_call_wrapped(cpu, "ov000", GAME_ADDR(0x0210efe4u, 0x0210f004u));
    rt_w16(at, (uint16_t)(y + (int16_t)rt_r16(at) - edge)); /* with the move the call made */
}

static void game_enter_oam(CPU *cpu) { rt_call_wrapped(cpu, "main", GAME_ADDR(0x02048098u, 0x020480c8u)); } /* the original */
void rt_ws_enter_oam(CPU *cpu) {
    uint32_t e0 = rt_r16(R[0]), e1 = rt_r16(R[0] + 2);
    if (drawn_drift && !cpu->resume_pc && !(e0 & 0x100)) { /* its place on the DS screen, without the drift */
        static const uint8_t w[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
        static const uint8_t h[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};
        int shape = (e0 >> 14) % 3, size = e1 >> 14, y = e0 & 0xFF, x = e1 & 0x1FF;
        int row = cell_y + (int8_t)(y - cell_y) - field_rows + next_y - drift_dy;
        int col = (x >= 384 ? x - 512 : x) - field_margin + next_x - drift_dx;
        Drift *d = drawn_drift;
        if (col < d->l) d->l = col;
        if (col + w[shape][size] > d->r) d->r = col + w[shape][size];
        if (row < d->t) d->t = row;
        if (row + h[shape][size] > d->b) d->b = row + h[shape][size];
    }    if ((!field_rows && !cell_hud && !cell_world) || !cell_known || cpu->resume_pc) {
        game_enter_oam(cpu);
        return;
    }
    uint32_t a = R[0];
    uint32_t a0 = rt_r16(a), a1 = rt_r16(a + 2) & ~(WS_OAM_UI | WS_OAM_ABOVE | WS_OAM_PLACED);
    int y = a0 & 0xFF, real = cell_y + (int8_t)(y - cell_y); /* in the view, from its top */
    int affine = a0 & 0x100, shown = cell_ui ? y : real - field_rows + next_y; /* its row on the DS screen */
    if (!affine) {
        if (cell_hud) { /* back to where the screen's own view would have put it */
            a0 = (a0 & ~0xFFu) | ((uint32_t)shown & 0xFF);
            a1 = (a1 & ~0x1FFu) | ((a1 + (uint32_t)next_x) & 0x1FF);
        }
        if (cell_world) { /* moved with the world's view instead (still in screen coordinates) */
            shown -= next_y;
            a0 = (a0 & ~0xFFu) | ((uint32_t)shown & 0xFF);
            a1 = (a1 & ~0x1FFu) | ((a1 - (uint32_t)next_x) & 0x1FF);
        }
        if (cell_ui || cell_hud) a1 |= WS_OAM_UI | (cell_world ? WS_OAM_PLACED : 0);
        else if (real < 0) a1 |= WS_OAM_ABOVE;
        else if (real >= SCREEN_H + 2 * field_rows) a0 |= 0x200; /* beyond the view: hidden */
        rt_w16(a, (uint16_t)a0);
        rt_w16(a + 2, (uint16_t)a1);
    }
    uint32_t threshold = rt_r32(OAM_PRIORITY_Y);
    int choose = rt_r8(OAM_PRIORITY_ON), read = y >= 0xC0 ? y - 256 : y;
    if (choose) rt_w32(OAM_PRIORITY_Y, (uint32_t)(shown > (int32_t)threshold ? read - 1 : read));
    game_enter_oam(cpu);
    if (choose) rt_w32(OAM_PRIORITY_Y, threshold);
}

#define WORLD 0xddc0u

static int world_margin; /* this frame's margin columns in the world map, 0 elsewhere */
static int world_rows;   /* and its rows above and below the screen (zoom out) */

/* A piece's row must be told from 8 bits, and a piece (16 rows) above the view can show as well as one below. Zoomed
 * out the view and a piece above it are more than 256 rows: by default the two ends take what does not fit evenly, a
 * few of a piece's rows at the view's edge. The 256 rows told apart (limit - 256..limit - 1, from the DS screen's top)
 * follow the pieces instead, as the frame before had them: as many as they can, so a big sprite passing an
 * edge stays whole (the Black Omen, 9 pieces tall, went piece by piece at the view's top, then all of it, its shadow
 * left). The pieces' tests, their placing and the drawing all read the frame's limit. */
static int even_limit(int rows) {
    int end = SCREEN_H + rows, over = end + rows + 15 - 256;
    return over > 0 ? end - over / 2 : end;
}
static int piece_limit;           /* this frame's, while the pieces are tested and placed (0: not chosen) */
static int placed_limit;          /* the one the last pieces were placed with */
static int shown_limit;           /* and the pieces in OAM (rt_ws_world_oam) */
enum { PIECES_MAX = 128 };
static int16_t piece_rows[PIECES_MAX]; /* the rows of the pieces tested this frame within the view */
static int piece_n;

/* The frame's limit, from the pieces the last frame had: the one keeping the most of their rows in the view, the
 * even split if it keeps as many (with pieces at both ends beyond 256 rows, a piece at the view's bottom, the Omen's shadow, was
 * dropped for the even split while one was at the top). */
enum { PIECE_AHEAD = 8 }; /* rows beyond the view's edges counted as in it: pieces about to come in (a few rows a
                            * frame), known before they show (the Omen's shadow, coming in at the bottom as the
                            * camera went down, was cut a frame for a piece leaving at the top) */
static int piece_shown(int y) { /* a piece's rows in the view, with those about to be */
    int end = SCREEN_H + world_rows + PIECE_AHEAD, start = -world_rows - PIECE_AHEAD;
    int bottom = y + 16 < end ? y + 16 : end, top = y > start ? y : start;
    return bottom - top;
}
static int choose_limit(void) {
    int even = even_limit(world_rows), best = even, kept = 0;
    for (int i = 0; i < piece_n; i++) kept += piece_rows[i] >= even - 256 && piece_rows[i] < even ? piece_shown(piece_rows[i]) : 0;
    for (int j = 0; j < 2 * piece_n; j++) { /* windows starting at a piece, or ending at one */
        int limit = j < piece_n ? piece_rows[j] + 256 : piece_rows[j - piece_n] + 16, n = 0;
        for (int i = 0; i < piece_n; i++) n += piece_rows[i] >= limit - 256 && piece_rows[i] < limit ? piece_shown(piece_rows[i]) : 0;
        if (n > kept || (n == kept && best != even && abs(limit - even) < abs(best - even))) best = limit, kept = n;
    }
    if (!piece_n) return even;
    /* Those pieces kept with room both ways, as they move on, the even split's too (against the last frame's
     * bottom piece, the next frame's was left out as it came down). */
    int top = INT32_MAX, bottom = INT32_MIN;
    for (int i = 0; i < piece_n; i++) {
        if (piece_rows[i] < best - 256 || piece_rows[i] >= best) continue;
        if (piece_rows[i] < top) top = piece_rows[i];
        if (piece_rows[i] > bottom) bottom = piece_rows[i];
    }
    return top > bottom ? even : (bottom + 1 + top + 256 + 1) / 2;
}

/* A piece tested (its row from the DS screen's top): kept for the next frame's choice while within the view or about
 * to be. */
static void piece_seen(int y) {
    if (!piece_limit) piece_limit = even_limit(world_rows);
    if (y + 16 <= -world_rows - PIECE_AHEAD || y >= SCREEN_H + world_rows + PIECE_AHEAD || piece_n == PIECES_MAX) return;
    piece_rows[piece_n++] = (int16_t)y;
}

int ws_world_sprite_limit(int rows) {
    return rows == world_rows && shown_limit ? shown_limit : even_limit(rows);
}

/* The SNES-style code's 16-bit compare (main 0x020305ac, r0 = the accumulator's address, r1 = the operand): sets
 * the emulated flags (0x0207b43c: carry bit 0, zero bit 1, negative bit 7) from A - M. Its calls in the world map's
 * X tests (by return address: the sprite pieces' X + 15 against 0x10f, ov005; the objects' X - camera + 16 against
 * 0x120, ov002, negative values wrapped at 0x600) compare A + margin against M + 2 * margin instead, a value just
 * below zero (the left margin) taken as negative. */
#define SNES_FLAGS GAME_ADDR(0x0207b43cu, 0x0207b45cu)
#define SPRITE_X_TEST 0x0212c0e4u
#define OBJECT_X_TEST GAME_ADDR(0x0210ce50u, 0x0210ce70u)
#define SPRITE_Y_TEST 0x0212c178u
#define OBJECT_Y_TEST GAME_ADDR(0x0210ce80u, 0x0210cea0u)

void rt_ws_snes_cmp(CPU *cpu) {
    uint32_t a = rt_r16(R[0]), m = R[1] & 0xFFFF, wrap = 0, w = 0, by = 0;
    if (world_margin && R[14] == SPRITE_X_TEST && rt_overlay_resident(5)) wrap = 0x10000, w = (uint32_t)world_margin, by = (uint32_t)world_dx;
    if (world_margin && R[14] == OBJECT_X_TEST) wrap = 0x600, w = (uint32_t)world_margin, by = (uint32_t)world_dx;
    if (world_rows && R[14] == OBJECT_Y_TEST) wrap = 0x400, w = (uint32_t)world_rows, by = (uint32_t)world_dy;
    if (wrap) {
        a = (a - by + wrap) % wrap; /* from the shifted view's place (the map's ends) */
        a = (a >= wrap - w ? a - wrap : a) + w; /* the left margin's values (just below zero) wrapped back */
        a &= 0xFFFF;
        m = (m + 2 * w) & 0xFFFF;
    }
    if (world_rows && R[14] == SPRITE_Y_TEST && rt_overlay_resident(5)) { /* within what 8 bits can tell */
        int y = (int16_t)(a - (uint32_t)world_dy - 15);
        piece_seen(y);
        a = (uint32_t)(y + 256 - piece_limit) & 0xFFFF;
        m = 256;
    }
    uint32_t d = a + (~m & 0xFFFF) + 1;
    rt_w8(SNES_FLAGS, (rt_r8(SNES_FLAGS) & 0x7c) | ((d >> 16) & 1) | ((d & 0xFFFF) == 0) << 1 | ((d & 0x8000) >> 8));
}

/* World map sprite piece to DS (ov002 0x0211cc20, r2 = X, signed 16-bit). Of X and X + 512 (and Y and Y - 256), the
 * one within the view, shifted at the map's ends. */
static void game_world_sprite(CPU *cpu) { rt_call_wrapped(cpu, "ov002", GAME_ADDR(0x0211cc20u, 0x0211cc40u)); } /* the original */

void rt_ws_world_sprite(CPU *cpu) {
    if (world_margin && !cpu->resume_pc && (int16_t)R[2] < world_dx - 128) R[2] = (uint32_t)((int16_t)R[2] + 512) & 0xFFFF;
    if (world_rows && !cpu->resume_pc) {
        int limit = piece_limit ? piece_limit : even_limit(world_rows);
        placed_limit = limit;
        if ((int16_t)R[3] >= limit + world_dy) R[3] = (uint32_t)((int16_t)R[3] - 256) & 0xFFFF;
    }
    game_world_sprite(cpu);
}

/* The world map's sprites to OAM (ov002 0x0211c9f0: the pieces made DS sprites, then copied to OAM, main 0x02034f40):
 * the OAM then has the pieces placed with placed_limit, which the drawing reads from here on. Taken at the start of
 * the frame drawn instead, a frame's pieces were drawn with the next frame's limit when it moved, and pieces below
 * the view showed at its top (the Black Omen's wings and shadow, as it came up from below). */
/* The trees by the Black Omen (ov002 0x0211b8b4, each frame, r0 = the world map, its era's case at +0): while the
 * Epoch (+0x22a8 X, +0x22b0 Y) is in a box by the Omen, X 0x198..0x2c0 and Y 0x108..0x1f0 (0x1f8 in cases 1 and 2),
 * the trees' map tiles lose their priority bit and the Omen's shadow is put behind them; out of it, the tiles get it
 * back. The tiles change at once, the sprites the frame after: leaving the box, the trees came over the shadow for a
 * frame, a square of trees in it, below the 4:3 screen but in the view zoomed out. Leaving it, the tiles are left
 * to the next frame, when the shadow shows in front. */
static void game_world_prio(CPU *cpu) { rt_call_wrapped(cpu, "ov002", GAME_ADDR(0x0211b8b4u, 0x0211b8d4u)); } /* the original */
void rt_ws_world_prio(CPU *cpu) {
    static int was_in;
    uint32_t map = R[0], era = rt_r32(map);
    if (!cpu->resume_pc && era <= 2) {
        int x = rt_r16(map + 0x22a8), y = rt_r16(map + 0x22b0);
        int in = x >= 0x198 && x <= 0x2c0 && y >= 0x108 && y <= (era ? 0x1f8 : 0x1f0), left = was_in && !in;
        was_in = in;
        if (left) return; /* r0 and the flags are the caller's to drop (void, called for its effects) */
    }
    game_world_prio(cpu);
}

static void game_world_oam(CPU *cpu) { rt_call_wrapped(cpu, "ov002", GAME_ADDR(0x0211c9f0u, 0x0211ca10u)); } /* the original */
void rt_ws_world_oam(CPU *cpu) {
    int fresh = !cpu->resume_pc;
    game_world_oam(cpu);
    if (!fresh) return;
    shown_limit = world_rows ? placed_limit : 0;
    /* The next frame's limit, from this frame's pieces (by the game's frames: one may take two VBlanks, and chosen at
     * each VBlank from the pieces since, the limit came from half a frame's pieces, the Omen's shadow at the view's
     * bottom left out). */
    piece_limit = world_rows ? choose_limit() : 0, piece_n = 0;
}

/* World map clouds (ov002 0x0210b85c, each frame while the clouds drift: bit 1 of the flags byte its literal at +0x1ac
 * points to). Its object, *(literal at +0x1a8), holds BG0's scroll at +0x24 (X) and +0x2a (Y), copied to the BG
 * registers as they are; the routine reads a counter, the halfword at +0x22 + the index at +0x4e (the caller's), and
 * steps X down where the counter is a multiple of 4, Y up where it is one of 8. So between steps the clouds are
 * (counter & 3) / 4 pixel right and (counter & 7) / 8 pixel up of where their whole pixels show them. The camera's
 * moves reach them through +0x1bf1 (X) and +0x1bf3 (Y), steps added up since the routine last added them to the
 * scroll (and cleared them): those left at the frame's end are where the clouds are, the scroll not there yet (by a
 * frame or none, as the camera moved before or after the routine; else at each start, turn and stop of the camera
 * the clouds went a step the wrong way). Kept for the last two frames, matched to the scroll the frame is drawn
 * with: the one before the latest, as a rule (the frame drawn was the game's previous one). */
typedef struct CloudStep { uint16_t hofs, vofs; uint8_t kx, ky; int16_t lag_x, lag_y; } CloudStep;
static CloudStep cloud_steps[2];
static int cloud_age; /* frames ws_world_clouds may still use them */
static void game_world_clouds(CPU *cpu) { rt_call_wrapped(cpu, "ov002", GAME_ADDR(0x0210b85cu, 0x0210b87cu)); } /* the original */
void rt_ws_world_clouds(CPU *cpu) {
    uint32_t entry = GAME_ADDR(0x0210b85cu, 0x0210b87cu), obj = rt_r32(rt_r32(entry + 0x1a8)), flags = rt_r32(entry + 0x1ac);
    uint32_t at = obj + 0x22 + (rt_r8(obj + 0x4e) | rt_r8(obj + 0x4f) << 8); /* before the routine: the caller's index */
    int fresh = !cpu->resume_pc;
    if (fresh) /* the camera's steps since the last frame's routine: that frame's lag */
        cloud_steps[0].lag_x = (int16_t)(rt_r8(obj + 0x1bf1) | rt_r8(obj + 0x1bf2) << 8),
        cloud_steps[0].lag_y = (int16_t)(rt_r8(obj + 0x1bf3) | rt_r8(obj + 0x1bf4) << 8);
    game_world_clouds(cpu);
    if (!fresh || !(rt_r8(flags) & 2)) return;
    unsigned c = rt_r8(at);
    cloud_steps[1] = cloud_steps[0];
    cloud_steps[0] = (CloudStep){(uint16_t)(rt_r8(obj + 0x24) | rt_r8(obj + 0x25) << 8),
                                 (uint16_t)(rt_r8(obj + 0x2a) | rt_r8(obj + 0x2b) << 8), (uint8_t)(c & 3), (uint8_t)(c & 7), 0, 0};
    cloud_age = 3;
}

/* The 600 AD world map's fog (BG0) waves line by line: ov002 0x0210bc7c fills its scroll table for the HDMA, a line
 * at a time, from a wave of 128 halfwords at the room's +0x8925, starting part way into it and going round. It goes
 * round one read late (0x0210c15c: cmp, movhi where movhs was meant), reading the halfword past the wave's end (0)
 * for one line, and every line after it a line late: a line of the fog out of place across the screen, where the
 * fog is cut (line 96 at most starts; on the DS too). The table is built again as meant, if it is exactly what the
 * late wrap gave. */
enum { WAVE_N = 128, WAVE_LINES = 192 };
static void game_world_frame(CPU *cpu) { rt_call_wrapped(cpu, "ov002", GAME_ADDR(0x0210bc7cu, 0x0210bc9cu)); } /* the original */
void rt_ws_world_frame(CPU *cpu) {
    int fresh = !cpu->resume_pc;
    game_world_frame(cpu);
    if (!fresh || RT_JAPAN) return; /* the Japanese addresses are not known */
    uint32_t room = rt_r32(ROOM);
    if (!ram_ptr(room)) return;
    /* The world map's scene (0x0211ea74: the current scene, 0x0207b60c, as the world map's): its HDMA tables at
     * +0x1dfb6, 0x380 bytes apart, the fog's the second. */
    uint32_t table = rt_r32(0x0207b60cu) + 0x1dfb6u + 0x380u, wave = room + 0x8925u;
    if (!ram_ptr(table) || !ram_ptr(table + 2 * WAVE_LINES) || !ram_ptr(wave + 2 * WAVE_N + 1)) return;
    uint16_t w[WAVE_N + 1], t[WAVE_LINES];
    for (int i = 0; i <= WAVE_N; i++) w[i] = (uint16_t)(rt_r8(wave + 2u * (uint32_t)i) | rt_r8(wave + 2u * (uint32_t)i + 1) << 8);
    for (int i = 0; i < WAVE_LINES; i++) t[i] = (uint16_t)rt_r16(table + 2u * (uint32_t)i);
    for (int start = 0; start <= WAVE_N; start++) { /* the start the late wrap built this table from */
        int ok = 1;
        for (int i = 0, k = start; ok && i < WAVE_LINES; i++, k = k == WAVE_N ? 0 : k + 1) ok = t[i] == w[k];
        if (!ok) continue;
        if (start + WAVE_LINES <= WAVE_N) return; /* it never went round */
        for (int i = 0; i < WAVE_LINES; i++) rt_w16(table + 2u * (uint32_t)i, w[(start + i) % WAVE_N]);
        return;
    }
}

/* Diagonal walking on the world map. Its walk (ov005, a script compiled to code) reads the keys once a step: it
 * tests Up, Down, Left and Right in that order, takes the first held, sets that axis's step (+/-1) and clears the
 * other's. 0x02124008 then turns both steps into the point ahead the move is tested at (0x02123cb4 reads the map
 * there, 0x02123c44 sets the blocked flag), and blocked, the party stands. Before it: the step on the other axis
 * too, when that axis's key is held as well, so the party walks both ways at once as on the field maps; a
 * diagonal blocked is tested again along each axis alone (the other first, as the field maps slide along a wall).
 * One open with both cells beside it blocked is blocked too: the party slipped between two walls that meet at a
 * corner, into places the game keeps shut (#115).
 * The party's variables: from the world's object (the literal at 0x02124008 + 0x18c), at its index (+0x4e): X step
 * +0x1c, Y step +0x20, the point ahead +0x2a, +0x2c (copied to the object's +8, +0xa to be tested). */
#define WALK_STEPS 0x02124008u
static int walk_diagonal; /* this step's diagonal: 1 its X step added, 2 its Y step */
static int walk_again;    /* testing a step again: the routines as they are */
static uint16_t walk_lead; /* the leader's block in the world's object (its index as the walk runs) */

static uint16_t var16(uint32_t at) { return (uint16_t)(rt_r8(at) | rt_r8(at + 1) << 8); }
static void set_var16(uint32_t at, uint16_t v) { rt_w8(at, (uint8_t)v), rt_w8(at + 1, (uint8_t)(v >> 8)); }
static uint32_t walk_object(void) { return rt_r32(rt_r32(WALK_STEPS + 0x18c)); }

void rt_ws_world_walk(CPU *cpu) {
    if (!cpu->resume_pc && !walk_again) {
        uint32_t obj = walk_object(), at = obj + var16(obj + 0x4e), keys = ss_game_keys(rt_keys);
        walk_lead = var16(obj + 0x4e);
        int sx = (keys & 0x10 ? 1 : 0) - (keys & 0x20 ? 1 : 0), sy = (keys & 0x80 ? 1 : 0) - (keys & 0x40 ? 1 : 0);
        uint16_t dx = var16(at + 0x1c), dy = var16(at + 0x20);
        walk_diagonal = 0;
        int speed = abs((int16_t)(dx | dy)); /* the game's own step: 1 on foot, 2 in the Epoch */
        if (dy && !dx && sx) set_var16(at + 0x1c, (uint16_t)(sx * speed)), walk_diagonal = 1;
        else if (dx && !dy && sy) set_var16(at + 0x20, (uint16_t)(sy * speed)), walk_diagonal = 2;
    }
    rt_call_wrapped(cpu, "ov005", WALK_STEPS);
}

/* The walk's own test of a step, (dx, dy), leaving what it leaves: the point ahead, what the map has there, the flag. */
static void walk_test(CPU *cpu, uint32_t obj, uint32_t at, uint16_t dx, uint16_t dy) {
    uint32_t r4 = R[4], r5 = R[5];
    set_var16(at + 0x1c, dx), set_var16(at + 0x20, dy);
    rt_call_game(cpu, WALK_STEPS, 0, 0, 0);
    rt_call_game(cpu, 0x0212419cu, 0, 0, 0);
    set_var16(obj + 8, var16(at + 0x2a)), set_var16(obj + 0xa, var16(at + 0x2c));
    rt_call_game(cpu, 0x02123cb4u, 0, 0, 0);
    rt_call_game(cpu, 0x02123c44u, 0, 0, 0);
    R[4] = r4, R[5] = r5;
}

void rt_ws_world_blocked(CPU *cpu) {
    rt_call_wrapped(cpu, "ov005", 0x02123c44u);
    int added = walk_diagonal;
    if (walk_again || cpu->resume_pc || !added) return;
    walk_diagonal = 0;
    uint32_t flag = rt_r32(0x02122570u + 8 + 0x43c); /* the walk's literal: the flag it tests after this */
    uint32_t obj = walk_object(), at = obj + var16(obj + 0x4e);
    uint16_t dx = var16(at + 0x1c), dy = var16(at + 0x20);
    int open = !(rt_r8(flag) & 1), side_open = 0;
    walk_again = 1;
    for (int k = 0; k < 2 && !side_open; k++) {
        int keep_x = (added == 1) == !k; /* first the axis added, then the game's own */
        walk_test(cpu, obj, at, keep_x ? dx : 0, keep_x ? 0 : dy);
        side_open = !(rt_r8(flag) & 1);
    }
    if (open && side_open) walk_test(cpu, obj, at, dx, dy); /* the diagonal it is, no corner in the way */
    walk_again = 0;
}

/* A field layer 2 drifting on its own (the fog of Arris Dome's lower floors, BG0): the room's scroll struct holds its
 * whole pixels (+0x84 X, +0x86 Y) and, by axis, a signed byte of 1/16 pixel on from them (+0x41 X, +0x42 Y): the
 * layer is at whole + byte / 16. The byte goes on by the drift each frame (2: a pixel every 8 frames), the whole
 * pixels taking its carries and the camera's moves: walking up, the byte ran -10..-2, 0, -14 as the whole pixels
 * went down by 2 and by 1 (taken as 0..15, the fog bobbed a pixel at each turn). BG0 shows the frame before's.
 * Taken while the byte moves, not once the layer is seen drifting: loaded as the party walked, that took seconds.
 * Kept for the last frames, matched to the scroll the frame is drawn with, as the world map's clouds are. */
typedef struct FogStep { uint16_t hofs, vofs; int8_t fx, fy; } FogStep;
static FogStep fog_steps[3];
static int fog_age, fog_known;
static int32_t fog_own[2]; /* BG0's move on this frame's screen less its drift, by axis (1/256 pixel; measure_rates) */
static int fog_at(const FogStep *s, int a) { return (a ? s->vofs : s->hofs) * 16 + (a ? s->fy : s->fx); } /* 1/16 */
/* Whether a scroll is a step's, or in fast forward, where the game ran two frames to each one drawn, between the last
 * two steps: walking, BG0 showed the frame between them, never taken. */
static int fog_between(int a, int b, int at) {
    int d = ((a - b + 256) & 0x1FF) - 256, e = ((at - b + 256) & 0x1FF) - 256;
    return d >= 0 ? e >= 0 && e <= d : e <= 0 && e >= d;
}
static int fog_shows(uint16_t h, uint16_t v) {
    for (int i = 1; i >= 0; i--) if (h == fog_steps[i].hofs && v == fog_steps[i].vofs) return i ? 1 : sched_speed() > 1;
    return sched_speed() > 1 && fog_between(fog_steps[0].hofs, fog_steps[1].hofs, h) && fog_between(fog_steps[0].vofs, fog_steps[1].vofs, v);
}
static void field_fog_step(uint32_t scroll, uint32_t here) {
    static int idle = 17;
    static uint32_t fog_room;
    FogStep now = {(uint16_t)(rt_r16(scroll + 0x84) & 0x1FF), (uint16_t)(rt_r16(scroll + 0x86) & 0x1FF),
                   (int8_t)rt_r8(scroll + 0x41), (int8_t)rt_r8(scroll + 0x42)};
    /* A new room's byte is no step from the last room's: entering a prehistoric village from the world map, the two
     * differed once, and its tree shadows (BG0, blended at 0, 0) went as a fog for the 16 frames of the fade in,
     * not filled from the room's layer 2, so clipped to the DS screen in the middle of the view. */
    if (here != fog_room) fog_room = here, fog_steps[0] = fog_steps[1] = now, idle = 17;
    int counting = now.fx != fog_steps[0].fx || now.fy != fog_steps[0].fy;
    idle = counting ? 0 : idle + 1;
    fog_steps[2] = fog_steps[1], fog_steps[1] = fog_steps[0], fog_steps[0] = now;
    /* BG0 showing layer 2 (its scroll the frame before's), blended over the room, shown outside the windows: a fog.
     * The room past Arris Dome's fog counts on with BG0 its portal's lights, shown through a window only: taken for
     * the fog, they were drawn whole over the room. The smoke over Laruba Ruins (location 0x124) is shown outside the
     * OBJ window the room has on: taken for no fog, its drift was seen only after its first whole steps, and its
     * margins held the room map's cells, bare of smoke, for about a second. */
    uint16_t bld = io_get16(0x50);
    /* In fast forward the step is taken every other frame of the game's, and BG0 can show the latest one or the frame
     * between the two (fog_shows): taken for no fog, it lost its own layer, and Trann Dome's margins flickered with it
     * unblended (#139). */
    uint16_t h = io_get16(0x10) & 0x1FF, v = io_get16(0x12) & 0x1FF;
    int shown = fog_shows(h, v) &&
                ((bld >> 6) & 3) == 1 && (bld & 1) && (!(io_get32(0) & 0xE000) || (io_get16(0x4a) & 1));
    if (idle > 16 || !shown) { /* no count going on: no drifting layer 2 */
        fog_age = fog_known = 0;
        return;
    }
    /* The screen shows the frame before's: its move is the one between the two before the latest, less the count's
     * own step (its drift, which wraps at 16). */
    for (int a = 0; a < 2; a++) {
        int moved = ((fog_at(&fog_steps[1], a) - fog_at(&fog_steps[2], a) + 256 * 16) & (512 * 16 - 1)) - 256 * 16;
        int f1 = a ? fog_steps[1].fy : fog_steps[1].fx, f2 = a ? fog_steps[2].fy : fog_steps[2].fx;
        int drift = ((f1 - f2 + 8) & 15) - 8;
        fog_own[a] = (moved - drift) * 16;
    }
    fog_known = 1, fog_age = 3;
}

int ws_field_fog(uint16_t hofs, uint16_t vofs, float *dx, float *dy) {
    if (fog_age <= 0) return 0;
    fog_age--;
    for (int i = 1; i >= 0; i--) { /* the frame drawn shows the scroll of the frame before the latest */
        const FogStep *s = &fog_steps[i];
        if (((s->hofs ^ hofs) & 0x1FF) || ((s->vofs ^ vofs) & 0x1FF)) continue;
        *dx = -s->fx / 16.0f, *dy = -s->fy / 16.0f;
        return 1;
    }
    if (fog_shows(hofs & 0x1FF, vofs & 0x1FF)) { /* fast forward: the frame between the last two steps */
        *dx = -fog_steps[0].fx / 16.0f, *dy = -fog_steps[0].fy / 16.0f;
        return 1;
    }
    return 0;
}

/* The party following on the world map: each member goes after a point of the leader's trail (its block +0x2a,
 * +0x2c; the leader's block +0x40 and +0x80 theirs, X +0x14, Y +0x18), moved by ov005 0x02130e70 once a frame each
 * and drawn just after. On foot a pixel a frame on one axis, the other once that one is reached; on the Dactyls homing
 * in on it at a set pace however it lies. Walking diagonally (rt_ws_world_walk) the leader goes its pace on both axes
 * at once, and a member was left behind: on foot it walked an L at half the leader's pace, on the Dactyls its pace was
 * shared between the axes. While the leader moves on both axes, a member goes toward its point on each by as much as
 * the leader did on it, no more and no less (the Dactyls' own pace, 3, 1, 2 pixels a frame, wobbled against the
 * leader's). Right as the game moves it, before it is drawn: corrected later in the frame, it was drawn where the game
 * had put it and showed its place a frame late, jumping by a pixel. */
static int toward(int from, int moved, int to, int step) {
    /* A point far off is across the map's wrap (the leader went past its end and came out at the other): the game
     * takes the member the short way, through the wrap; taken toward it, it crossed the whole map and was lost. */
    if (abs(to - from) > 64) return from + moved;
    return to > from ? from + (to - from < step ? to - from : step) : from - (from - to < step ? from - to : step);
}

static void world_follow(CPU *cpu, uint32_t routine) {
    static uint64_t frame;
    static uint32_t last_obj;
    static int16_t last_lead[2];
    static int sx, sy, on; /* the leader's step this frame, and whether it was diagonal */
    uint32_t obj = walk_object(), b = obj + var16(obj + 0x4e); /* before the routine: the caller's index */
    int fresh = !cpu->resume_pc, x0 = (int16_t)var16(b + 0x14), y0 = (int16_t)var16(b + 0x18);
    rt_call_wrapped(cpu, "ov005", routine);
    if (!fresh || !walk_lead || obj >> 24 != 0x02) return;
    uint32_t lead = obj + walk_lead, k = (b - lead) / 0x40u;
    if (b < lead || (b - lead) % 0x40u || k < 1 || k > 2) return;
    if (frame != rt_frame_count) {
        frame = rt_frame_count;
        int lx = (int16_t)var16(lead + 0x14), ly = (int16_t)var16(lead + 0x18);
        sx = abs(lx - last_lead[0]), sy = abs(ly - last_lead[1]);
        on = last_obj == obj && sx && sy && sx <= 16 && sy <= 16;
        last_lead[0] = (int16_t)lx, last_lead[1] = (int16_t)ly, last_obj = obj;
    }
    int x = (int16_t)var16(b + 0x14), y = (int16_t)var16(b + 0x18), mx = x - x0, my = y - y0;
    if (!on || !(mx || my) || abs(mx) > 16 || abs(my) > 16) return;
    int nx = toward(x0, mx, (int16_t)var16(b + 0x2a), sx), ny = toward(y0, my, (int16_t)var16(b + 0x2c), sy);
    if (nx != x) set_var16(b + 0x14, (uint16_t)nx);
    if (ny != y) set_var16(b + 0x18, (uint16_t)ny);
}
void rt_ws_world_follow_walk(CPU *cpu) { world_follow(cpu, 0x0212ca5cu); } /* on foot (the Japanese routines the same) */
void rt_ws_world_follow_fly(CPU *cpu) { world_follow(cpu, 0x02130e70u); }  /* on the Dactyls */

int ws_world_clouds(uint16_t hofs, uint16_t vofs, float *dx, float *dy) {
    if (cloud_age <= 0) return 0;
    cloud_age--;
    for (int i = 1; i >= 0; i--) { /* the frame drawn shows the scroll of the frame before the latest */
        const CloudStep *s = &cloud_steps[i];
        if (((s->hofs ^ hofs) & 0x1FF) || ((s->vofs ^ vofs) & 0x1FF)) continue;
        int lagged = abs(s->lag_x) <= 16 && abs(s->lag_y) <= 16; /* a camera step, not a jump */
        *dx = s->kx / 4.0f - (lagged ? s->lag_x : 0), *dy = -s->ky / 8.0f - (lagged ? s->lag_y : 0);
        return 1;
    }
    return 0;
}

/* The world map's extent, in metatiles: columns ext[0]..ext[1], rows ext[2]..ext[3], inclusive, where layer 3 (the
 * land) has a metatile other than 0. The world maps fill their 96 x 64; a cutscene's can be smaller (the Epoch over
 * the dome island in 2300 A.D.: columns 0-50, rows 0-37), id 0 beyond it showing a flat green in the margins. */
static int world_extent(uint32_t map, int ext[4]) {
    ext[0] = ext[2] = 0x60, ext[1] = ext[3] = -1;
    for (int r = 0; r < 64; r++) {
        for (int c = 0; c < 0x60; c += 4) {
            uint32_t v = rt_r32(map + (uint32_t)(r * 0x60 + c));
            if (!v) continue;
            int first = c, last = c + 3;
            while (!(v & 0xFF)) v >>= 8, first++;
            while (!(rt_r8(map + (uint32_t)(r * 0x60 + last)))) last--;
            ext[0] = first < ext[0] ? first : ext[0], ext[1] = last > ext[1] ? last : ext[1];
            ext[2] = r < ext[2] ? r : ext[2], ext[3] = r;
        }
    }
    return ext[1] >= 0;
}

static int view_shift(int lo, int hi, int size, int pad, int at_lo, int at_hi);

/* The view's shift (world_dx, world_dy) at the ends of a map smaller than the world's 96 x 64: the view stops at them,
 * as at a room's in the field (only the shown margins: limit, limit_rows). Shown beyond, the map past its end. */
static int mid3(int a, int b, int c) { return a < b ? (b < c ? b : a < c ? c : a) : (a < c ? a : b < c ? c : b); }

/* Zeal's clouds (layer 2, BG2, a full picture behind the land) go a pixel to the side every SEA_FRAMES frames: so many
 * frames after a step they are that share of the next pixel on. By the frames since the step, less the land's moves:
 * walking, both layers go with the camera too. Held (a menu), they stay where they were. */
enum { SEA_FRAMES = 4 };
typedef struct SeaStep { uint16_t hofs; float x; } SeaStep;
static SeaStep sea_steps[2]; /* this frame's and the last one's, matched to the scroll the frame is drawn with */

static void sea_step(int clouds, int land) {
    static int last;
    static uint64_t stepped;
    int at = (clouds - land + 0x600) % 0x600, step = (at - last + 0x600) % 0x600; /* the map wraps */
    last = at;
    if (!world_drift) return;
    if (step == 1) sea_known = 1, stepped = rt_frame_count;
    else if (step) sea_known = 0; /* a jump: until the next step */
    uint64_t since = rt_frame_count - stepped;
    sea_steps[1] = sea_steps[0];
    sea_steps[0] = (SeaStep){(uint16_t)(clouds & 0x1FF), sea_known ? (float)(since < SEA_FRAMES ? since : SEA_FRAMES - 1) / SEA_FRAMES : 0};
}

int ws_world_sea(uint16_t hofs, float *dx) {
    if (!world_margin || !sea_known) return 0;
    for (int i = 0; i < 2; i++) {
        if ((sea_steps[i].hofs ^ hofs) & 0x1FF) continue;
        *dx = -sea_steps[i].x;
        return 1;
    }
    return 0;
}

/* The attract mode's flight over Zeal: how far on from its whole pixels the view is, and its speed (pixels a frame). */
static float pan_at, pan_speed;
int ws_world_pan(float *at, float *speed, float *sea) {
    *at = pan_at, *speed = pan_speed, *sea = 1.0f / SEA_FRAMES;
    return pan_speed != 0;
}

static void world_shift(int limit, int limit_rows) {
    pan_speed = 0;
    world_dx = world_dy = 0;
    uint32_t base = rt_r32(CURRENT_SCENE), w = base + WORLD;
    if (!ram_ptr(base)) return;
    uint32_t map = rt_r32(w + 0x22b4 + 4 * 3);
    /* The camera most layers share: the middle of layers 1-3's. Lavos's beams over the floating islands shake layer 3
     * alone (the island hit) by up to 4 lines a frame; the view, stopped at the map's top with layer 3's camera, took
     * the shake back off it, and the clouds and the other islands shook in its place, as they do not on the DS. */
    int cx[3], cy[3];
    for (int L = 1; L < 4; L++) cx[L - 1] = rt_r16(w + 0x22a4 + 2 * L), cy[L - 1] = rt_r16(w + 0x22ac + 2 * L);
    int x = mid3(cx[0], cx[1], cx[2]), y = mid3(cy[0], cy[1], cy[2]), ext[4];
    /* Walking in Zeal, layers 1 and 2 are clouds drifting sideways together over the land, layer 3: the middle was
     * theirs, and the view, stopped at the map's side, went with them, the islands sliding off it (#155). A shake moves
     * layer 3 with the others held; once those step with layer 3 held they drift, and the land has the camera. */
    static int last_x, last_land;
    if (x != last_x && cx[2] == last_land) world_drift = 1;
    last_x = x, last_land = cx[2];
    int pan = attract_running() && rt_r16(LOCATION) == 0x1f5; /* the demo's flight over Zeal: the land never holds still there */
    if (pan) world_drift = 1;
    if (world_drift) x = cx[2];
    sea_step(cx[1], cx[2]);
    if (!ram_ptr(map) || x >= 0x600 || y >= 0x400 || !world_extent(map, ext)) return;
    if (ext[0] > 0 || ext[1] < 0x5f) world_dx = view_shift(ext[0] * 16 - x, (ext[1] + 1) * 16 - x, SCREEN_W, limit, 1, 1);
    /* In that flight the camera crosses a part of the map 30 metatiles wide, and a wide view stopped at its side, went on at full
     * speed, then stopped at the other. It crosses what it can at one speed instead, from the scene's first light to its
     * last (PAN_FROM, PAN_TO: the camera then). */
    if (pan) {
        enum { PAN_FROM = 752, PAN_TO = 540 };
        int lo = SDL_max(ext[0] * 16 + limit, PAN_TO), hi = SDL_min((ext[1] + 1) * 16 - SCREEN_W - limit, PAN_FROM);
        float at = (float)lo + (float)((hi - lo) * (SDL_clamp(x, PAN_TO, PAN_FROM) - PAN_TO)) / (PAN_FROM - PAN_TO);
        /* A slow view's whole pixels go with the clouds' own, or the clouds shook a pixel back and forth between the two. */
        static int view;
        if (2 * (hi - lo) > PAN_FROM - PAN_TO || sea_steps[0].x == 0 || SDL_fabsf(at - (float)view) > 2) view = (int)at;
        if (hi > lo) world_dx = view - x, pan_at = at - (float)view, pan_speed = x > PAN_TO && x < PAN_FROM ? (float)(lo - hi) / (PAN_FROM - PAN_TO) : 0;
    }
    /* Zeal sinking as the Ocean Palace rises (location 0x1f5): the view stops at the map's top, and zoomed out its
     * picture reaches a line past its rows; in layer 3's ring that line holds the island's underside filled below
     * the screen, strips of it at the view's top. Camera smoothing keeps VIDEO_SLIDE_ROWS rows hidden there; without
     * it (60 fps) they are kept too (#125). This room only. */
    if (room_location() == 0x1f5 && limit_rows > world_rows - VIDEO_SLIDE_ROWS) limit_rows = world_rows > VIDEO_SLIDE_ROWS ? world_rows - VIDEO_SLIDE_ROWS : 0;
    if (limit_rows && (ext[2] > 0 || ext[3] < 63))
        world_dy = view_shift(ext[2] * 16 - y, (ext[3] + 1) * 16 - y, SCREEN_H, limit_rows, 1, 1);
}

static void fill_world_margins(int margin, int rows) {
    uint32_t base = rt_r32(CURRENT_SCENE);
    if (!ram_ptr(base)) return;
    uint32_t w = base + WORLD;
    for (int L = 1; L < 4; L++) {
        int x = rt_r16(w + 0x22a4 + 2 * L), y = rt_r16(w + 0x22ac + 2 * L);
        uint32_t map = rt_r32(w + 0x22b4 + 4 * L), sheet = w + 0x2a4 + 0x800u * (uint32_t)L;
        if (!ram_ptr(map) || x >= 0x600 || y >= 0x400 || (io_get16(0x08 + 2 * L) >> 14) != 1 ||
            (io_get16(0x10 + 4 * L) & 511) != (x & 511) || (io_get16(0x12 + 4 * L) & 255) != (y & 255))
            continue;
        int own = x >> 4, left = (x + world_dx - margin) >> 3, right = (x + world_dx + SCREEN_W - 1 + margin) >> 3;
        /* The game's own rows by tile row: a metatile row the screen shows in part has its other half from the ring,
         * where the game writes the rows below the screen. Zeal's floating island, its layer lowered by the scene as
         * the Ocean Palace rises (layer 3 off the others' camera): the half row over the screen showed the island's
         * underside in strips at the view's top. */
        int own_top = y >> 3, own_bottom = (y + SCREEN_H - 1) >> 3;
        /* By tile column and row: zoomed out, a metatile may show at both edges of the ring, a tile of it at each. */
        for (int s = left; s <= right; s++) {
            int c = s >> 1, wc = (c % 0x60 + 0x60) % 0x60;
            for (int t = (y + world_dy - rows) >> 3; t <= (y + world_dy + SCREEN_H - 1 + rows) >> 3; t++) {
                int r = t >> 1;
                if (c >= own && c <= own + 16 && t >= own_top && t <= own_bottom) continue; /* the game's own */
                uint32_t id = rt_r8(map + (uint32_t)(r & 63) * 0x60 + (uint32_t)wc);
                uint32_t e = sheet + ((id >> 4) * 2) * 64 + (id & 15) * 4 + (uint32_t)(t & 1) * 64 + (uint32_t)(s & 1) * 2;
                put(L, s & 63, t & 31, (uint16_t)rt_r16(e));
            }
        }
    }
}

/* The view's shift at a room's end moves each BG by its own share of it: a layer on its own camera scrolls at its
 * rate to the room's (the sky behind Azala's tower at half), so it moves as the camera would have moved it. Moved by
 * the whole shift, the sky crept the wrong way while the view held still at the room's bottom end, then turned. The
 * rate is measured by axis, in 1/256: how far each BG's scroll moved while BG2's (the room) did, since the room was
 * entered, the frames where a BG holds another map (a text box) or jumps left out. Before the room has moved much,
 * layer 1 on its own camera starts from its place against the room's (its tile row and column over layer 0's). A layer
 * drifting or scrolling on its own (free) has no such start: a fog may be fixed to the screen or go with the room, so it moves only
 * by the rate seen. Its drift, as seen while the room holds still, is no part of that: taken for the camera's, it put
 * the rate of a fog going with the room at half (Arris Dome's lower floors, zoomed out). Not knowing its place against
 * the room, it is moved by its share of each change of the view's shift, at the rate known then (acc): taken from the
 * whole shift, the fog jumped by all of it as the camera first moved and the rate went from none to the room's. */
#define RATE_PRIOR 16 /* the pixels of the room's motion that start is worth */
static struct {
    uint32_t room;           /* the room measured (room map and location, bounds) */
    uint16_t last[4][2];     /* scroll by BG, axis, the frame before */
    uint16_t cnt[4];         /* BGxCNT the frame before */
    int32_t moved[4][2];     /* each BG's motion along the room's, less its drift (1/256 pixel) */
    int32_t still[4][2];     /* each BG's motion while the room's held still (pixels) */
    int32_t still_n[2];      /* and those frames */
    int32_t size[4][2];      /* and the room's over the same frames */
    int rate[4][2];
    int prior[2];            /* BG3's start, from the frame before (see measure_rates) */
    int free;                /* the BGs drifting or scrolling on their own */
    int32_t acc[4][2];       /* a free BG's shift (1/256 pixel) */
    int last_v[4][2];        /* and the view's shift it was summed to */
    int summed;              /* the free BGs whose acc is going */
    int shown[4][2];         /* each BG's shift as last given */
} rates;

static void measure_rates(uint32_t scroll, uint32_t room, int free) {
    uint32_t here = room ^ room_bounds(scroll);
    int fresh = here != rates.room;
    if (fresh) memset(&rates, 0, sizeof rates), rates.room = here, sideways_bgs = 0;
    rates.free = free;
    static int last_cam[2];
    int cam_moved[2];
    for (int a = 0; a < 2; a++) {
        int c = (int16_t)rt_r16(CAMERA + 2 * a);
        cam_moved[a] = c != last_cam[a], last_cam[a] = c;
    }
    for (int a = 0; a < 2; a++) {
        int d[4], ok[4];
        for (int bg = 0; bg < 4; bg++) {
            uint16_t cur = io_get16(0x10 + 4 * bg + 2 * a) & 511, cnt = io_get16(0x08 + 2 * bg);
            d[bg] = ((cur - rates.last[bg][a] + 256) & 511) - 256;
            ok[bg] = !fresh && cnt == rates.cnt[bg] && (cnt & 0x4000) && abs(d[bg]) <= 16;
            rates.last[bg][a] = cur;
        }
        if (ok[2] && !d[2]) {
            for (int bg = 0; bg < 4; bg++) rates.still[bg][a] += ok[bg] ? d[bg] : 0;
            /* Blended over the room only: the Fair's portal lights (BG0 behind the trees, cut by a window) drift
             * sideways too, and drawn whole beside the screen they showed through the Steam edges' gaps in the trees. */
            uint16_t bld = io_get16(0x50);
            for (int bg = 0; bg < 4 && !a; bg++)
                sideways_bgs |= (ok[bg] && d[bg] && (io_get16(0x08 + 2 * bg) & 0xC000) == 0x4000 && ((bld >> 6) & 3) == 1 && (bld >> bg & 1)) << bg;
            rates.still_n[a]++;
        }
        /* Only while the camera moves: a scene panning layer 0 with the camera held is no camera's motion. Frog's
         * opening of the Magic Mountain (location 0xa3) scrolls BG2 80 px with the mountain's BG3 still; learnt as a
         * layer far behind, BG3 kept none of the view's shift while the party went by all of it, 70 px off the cave. */
        if (ok[2] && d[2] && cam_moved[a]) {
            for (int bg = 0; bg < 4; bg++) {
                if (!ok[bg]) continue;
                /* BG0's drift known from the room's counter (field_fog_step): its step taken out as it is, from the
                 * first frame, not as the average seen while the room held still (none, loaded as the party
                 * walked: the rate was learnt from the drift's steps, the fog bobbing a row up and down). */
                int32_t own = bg == 0 && fog_known ? fog_own[a]
                                                   : d[bg] * 256 - (rates.still_n[a] ? rates.still[bg][a] * 256 / rates.still_n[a] : 0);
                rates.moved[bg][a] += d[2] > 0 ? own : -own, rates.size[bg][a] += abs(d[2]);
            }
        }
        int pos0 = a ? layer_row(scroll, 0) : layer_col(scroll, 0), pos1 = a ? layer_row(scroll, 1) : layer_col(scroll, 1);
        for (int bg = 0; bg < 4; bg++) {
            int prior = 256;
            if (bg == 3) {
                /* The frame before's: the layers' place in RAM is the next frame's, the BGs' scroll this one's. The
                 * elevator ride put layer 1 at 0 a frame before the cab's BG3 showed it, and that frame the cab's
                 * inner wall went by a share of the view's shift near none, 5 rows down. */
                int now = own_l1 && pos0 >= 8 && pos1 >= 0 && pos1 <= 2 * pos0 ? pos1 * 256 / pos0 : 256;
                /* A layer the room never scrolls (+0x37 bit 1), held at its map's origin, stands still however near the
                 * room's own origin the camera is. Taken to go with the room there, the sky at the Dragon Tank's bridge
                 * (location 0x1c, the camera at tile row 4) had its rate fall from the room's to none over the scene's
                 * tremors, and the view, going down by the sky's rows over that rate to its top (ws_fill_margins),
                 * left the bridge, the party and the tank above the screen, zoomed out (#145). */
                if (own_l1 && !pos1 && (rt_r8(scroll + 0x37) & 2)) now = 0;
                prior = fresh || !ws_elevator() ? now : rates.prior[a];
                rates.prior[a] = now;
            }
            if (free >> bg & 1) rates.rate[bg][a] = rates.size[bg][a] ? rates.moved[bg][a] / rates.size[bg][a] : 0;
            else rates.rate[bg][a] = bg == 2 ? 256 : (prior * RATE_PRIOR + rates.moved[bg][a]) / (RATE_PRIOR + rates.size[bg][a]);
        }
    }
    for (int bg = 0; bg < 4; bg++) rates.cnt[bg] = io_get16(0x08 + 2 * bg);
}

/* The share of the view's shift v that BG bg moves by along axis a. A battle effect on a 512x512 map (view_bgs) moves
 * by all of it, with its target: Frog Squash's frog, its scroll bouncing while the room's shook, was measured at a
 * rate near 0, and at Lavos's room's end it stood up to 16 rows off its eyes (sprites), the room showing through
 * their holes. */
/* BGs the game holds still on the screen while its camera moves (video.c Engine.held_bgs, last frame's): a scene
 * fixed to the DS screen, such as the elevator ride's cab. The view's shift stays as it was while it lasts, and they
 * keep all of it: the cab's BG3 dropped out of the shift as the ride began and BG1 some frames on, each jumping 16
 * rows off the other, while the shift, still centring the room on a rising camera, carried the party 8 rows down
 * through the cab's floor. */
static int held_bgs;
void ws_hold_scene(int bgs) { held_bgs = bgs; }

static int in_parked_epoch; /* the field's room, or the last it had, is the parked Epoch */
static int bg_shift(int bg, int a, int v) {
    /* The age selector opened from the parked Epoch: its BGs are no layers of the room, whose shifts wait for it to come
     * back. The selector's BG3 was taken for an effect on a 512x512 map and its shift, -933
     * for a frame, for the room's. Back in the Epoch, BG3 kept it: a dark strip in the white fade (#119). */
    if (in_parked_epoch && !field_margin) return v;
    int effect = (io_get16(0x08 + 2 * bg) >> 14) == 3;
    int own = rates.room && !world_margin && !effect && !(held_bgs >> bg & 1);
    if (bg == 3 && attract_room(0xa5)) own = 0; /* the sky held to the tower (ws_fill_margins) */
    int r = own ? rates.rate[bg][a] : 256, p = v * r; /* the world map's: all of it */
    if (own && (rates.free >> bg & 1)) {
        /* From the shift it had: turned free with the view shifted (the fog's count first seen), it dropped all of
         * it for a frame and went from none, 14 rows off the room. */
        if (!(rates.summed >> (2 * bg + a) & 1)) rates.acc[bg][a] = rates.shown[bg][a] * 256, rates.last_v[bg][a] = v, rates.summed |= 1 << (2 * bg + a);
        rates.acc[bg][a] += (v - rates.last_v[bg][a]) * r, rates.last_v[bg][a] = v;
        p = rates.acc[bg][a];
    } else rates.summed &= ~(1 << (2 * bg + a));
    return rates.shown[bg][a] = (p + (p >= 0 ? 128 : -128)) / 256;
}

int ws_drift_bgs(void) { return field_margin ? (drift & 1) << 3 | (drift >> 1 & 1) : 0; }

/* A drifting BG3 that has kept to layer 1's ring origin: the game streams the rows it shows into the ring as it
 * moves and leaves the rest, so the ring rows beyond the screen are old ones. The tidal wave (location 0x1ed) rolls
 * in on such a layer; given back to the game, the rows above the screen showed old rows of the room in the sky
 * (water, or the village's fence). */
int ws_streamed_bgs(void) { return field_margin && (drift & 1) && on_l1 ? 8 : 0; }
static int ws_streamed_now(void) { return (drift & 1) && on_l1 ? 8 : 0; }

int ws_drift_dy(int bg) {
    if (!field_margin) return 0;
    return bg == 3 && (drift & 1) ? drift_smooth[0] : bg == 0 && (drift & 2) ? drift_smooth[1] : 0;
}

void ws_bg_shift(int bg, int *x, int *y) {
    *x = bg_shift(bg, 0, view_x - view_lead[0]), *y = bg_shift(bg, 1, view_y - view_lead[1]);
}

static int filled_bgs; /* the BGs filled beyond the screen from the room's layers (BG2, BG3, BG0); none out of the field */
int ws_filled_bgs(void) { return filled_bgs; }

/* The attract mode's Black Omen: its BGs are pictures of its own, no room's layers (ws_omen_rows has the Earth whole).
 * Filled as one's, the Earth and the moon had pieces of each other, by the frame the fill began at. */
static void omen_layers(void) {
    filled_bgs = picture_bgs = view_bgs = steam_bgs = steam_repeat = free_bgs = l1_fixed = l1_rows = 0;
    shown_held = -1, repeat_bgs = 8;
}

static void fill_field_margins(int margin, int rows, int shown_rows) {
    int seen = repeat_bgs, pictured = picture_bgs, was_fixed = l1_fixed, was_rows = l1_rows, was_filled = filled_bgs;
    filled_bgs = 0;
    shown_held = -1;
    repeat_bgs = picture_bgs = view_bgs = steam_bgs = steam_repeat = free_bgs = l1_fixed = l1_rows = 0;
    pan_was = pan_above, pan_above = 0;
    row_period[0] = row_period[1] = row_period[2] = 0;
    if (!field_margin) return;
    uint32_t scroll = rt_r32(SCROLL), room = rt_r32(ROOM), tilesets = rt_r32(TILESETS);
    if (!ram_ptr(scroll) || !ram_ptr(room) || !ram_ptr(tilesets)) return;
    layer_offsets(scroll, room ^ room_bounds(scroll) ^ (uint32_t)room_location() << 20);
    /* A BG on its layer's ring origin, or a tile off it for a frame at each step, shows the room. So does one on the
     * origin the layer had last frame, in the same room: the game lays its rings out anew (a door opening in a castle,
     * location 0x1a: every origin to row 0 with the camera still), the origins in RAM a frame ahead of
     * the BGs' scroll. Taken for layers off the room for that frame, BG1-3 lost the view's shift at the room's end
     * and the whole map jumped 40 px to the left and back. */
    static uint16_t last_origin[3];
    static uint32_t last_origin_room;
    uint16_t origin[3];
    for (int L = 0; L < 3; L++) origin[L] = (uint16_t)(rt_r8(scroll + 0x8e + 2 * L) | rt_r8(scroll + 0x8f + 2 * L) << 8);
    uint32_t this_room = room ^ room_bounds(scroll);
    int same_room = last_origin_room == this_room;
    static const int layer_of_bg[4] = {2, 0, 0, 1};
    for (int bg = 0; bg < 4; bg++) {
        int L = layer_of_bg[bg];
        int was = same_room && bg_near_at(bg, last_origin[L] & 0xFF, last_origin[L] >> 8);
        view_bgs |= (bg_near_at(bg, origin[L] & 0xFF, origin[L] >> 8) || was) << bg;
    }
    /* Not a BG the HDMA sways line by line: its scroll register is the wave's last line, not where it is. Entering the
     * Dimensional Vortex or leaving its menu, the fog (BG0, scrolling on its own from 0) read 1, 7, 510, 1 as it swayed:
     * on its ring's origin one frame and off it the next, it went with the view's shift every other frame and flickered
     * beside the screen until it passed 8. (Drifting, it still goes with the camera below.) */
    view_bgs &= ~ws_hdma_bgs();
    /* The edges likewise: on that frame no BG is on its layer's new origin, and the margins showed the rings as they
     * were (Giga Gaia's summit, 0x18d, laid out anew for the battle: the room repeated beside the screen for a frame).
     * They stay as last frame's while the BG that had them is on its last origin. */
    static int kept_ox[4], kept_oy[4], kept_bgs;
    static uint16_t kept_cnt[4]; /* the BGs' maps and tiles then */
    int keep_edges = same_room && kept_bgs && bg_near_at(2, last_origin[0] & 0xFF, last_origin[0] >> 8) &&
                     !bg_near_at(2, origin[0] & 0xFF, origin[0] >> 8);
    memcpy(last_origin, origin, sizeof origin);
    last_origin_room = this_room;
    /* So does a battle effect on a 512x512 map (the room's are 512x256 rings), drawn where the game's screen has its
     * target: Frog's Water at a room's end fell beside the enemy, on the party. */
    for (int bg = 0; bg < 4; bg++) view_bgs |= ((io_get16(0x08 + 2 * bg) >> 14) == 3) << bg;
    int cl, cr;
    /* One screen wide, wherever the camera is: a shaking screen moves it a pixel or two (Lavos's room, location 0x1d3,
     * the party defeated: at x 1 the room spanned -1..255, what repeated was forgotten for that frame and, BG3's
     * scroll passing its ring origin, not taken up again; the margins went black and back, the view narrowing). Also
     * with the camera outside the bounds for good: the tidal wave (location 0x1ed) shows the map below a room one
     * screen wide, its wave on BG3 scrolling on its own, and its map's other half, old rows of the room, stood beside
     * the screen. */
    int one_screen = room_columns(scroll, &cl, &cr) && (cr - cl + 1) * 16 == SCREEN_W;
    /* A room's first frames: the game sets the layers' scroll a few frames after the bounds (entering the
     * Blackbird's hall from its wing, BG3 kept the wing's VOFS 403 for 3 frames, then went to 0 with the camera
     * still). Taken for a layer scrolling on its own (repeat_bgs, drift below), BG3 was neither filled nor moved
     * with the view for as long as the room held: the floor slid up over the walls as the camera went down, and
     * the zoom out's rows above the room showed black blocks. Nothing starts repeating then, and layers 1 and 2 are
     * filled with their cells kept before it is known whether they drift (filled, the Blackbird's clouds seen from
     * above, BG0 and BG3 moving on their own, took the room's rows for those frames, kept in VRAM as streaks: the
     * game never redraws them): fill_put, give_back. */
    static uint32_t settle_room, settle_place;
    static int settle;
    /* The room map is one buffer for every room: rooms with the same bounds (one screen, 0..15) were taken for one,
     * and the Epoch's flight (location 0x1b0) handed its repeating, drifting clouds to the cave it lands at (0x1da),
     * the room map repeated into the margins, scrambled. The location tells them apart (room_location: the room's own). */
    uint32_t place = room ^ (uint32_t)room_location() << 20;
    uint32_t here = place ^ room_bounds(scroll);
    /* A loaded state's room has its layers' scroll in place: settling, it showed no repeating layer for 8 frames. */
    /* New bounds in the same map keep it settled: after Lavos's fight (location 0x1a7) the scene narrows them round
     * the screen, and settling anew, BG0 and BG3's water stopped repeating for ~50 frames, the margins black. */
    if (here != settle_room && (place != settle_place || room_loaded)) settle = room_loaded ? ROOM_SETTLE : 0;
    else if (settle < ROOM_SETTLE) settle++;
    settle_room = here, settle_place = place;
    room_loaded = 0;
    int settled = settle >= ROOM_SETTLE;
    /* Layers 1 and 2 drifting: BG3's or BG0's scroll moves against BG2's while the camera holds still (the sky behind
     * Azala's tower moves only with the camera; a shaking screen moves BG2 alike; seen from above, the Blackbird's
     * scene pans every BG, the clouds faster than BG2). Their own maps loop seamlessly: the
     * clouds past the Blackbird's wing, a 256-row loop the game scrolls through BG3's map; seen from above, BG0's
     * clouds 4 rows a frame over BG3's. Filled only while that scroll passed near the layer's place in the room, the
     * rows beyond the screen jumped for those frames (from the map's last row on). Left to the game while the room
     * holds. Drifting is a few rows a frame, seen twice (DRIFT_STEPS), also while the room settles: entering the
     * Blackbird's hall, BG3 went from the wing's VOFS 403 to 0 in one step, no drift. A layer whose own scroll holds
     * does not drift: below Death Peak (location 0x106) BG3 is fixed to the screen, and as the camera stopped, BG2's
     * last steps came a frame after the camera in RAM, so BG3 seemed to move against it and was left to the game.
     * So the camera holds two frames running: the first still frame in RAM is the BGs' last step. Before Fiendlord's
     * Keep (location 0xa5) layer 1 scrolls at half the camera's speed; at each stop its last step went against BG2's,
     * two stops made it drifting, its edges were dropped and the sides went black and scrambled. */
    static uint32_t drift_room;
    static int steps[2], last_cam, prev_cam, last_vofs[2], last_room_vofs, drift_dir[2], own_dir[2], turned[2];
    int cam = (int16_t)rt_r16(CAMERA + 2), room_vofs = io_get16(0x1a) & 511;
    int vofs[2] = {io_get16(0x1e) & 511, io_get16(0x12) & 511};
    if (here != drift_room) {
        drift = steps[0] = steps[1] = 0, drift_room = here;
        drift_dir[0] = drift_dir[1] = drift_smooth[0] = drift_smooth[1] = own_dir[0] = own_dir[1] = turned[0] = turned[1] = 0;
    } else if (cam == last_cam && last_cam == prev_cam) {
        for (int i = 0; i < 2; i++) {
            /* A battle effect's 512x512 map is no room layer (theirs are 512x256 rings): Ice II's first block fell
             * 8 rows a frame on BG0, taken for drift, and the second's start, a jump back up, was undone, so it
             * slid in below the screen. */
            if ((io_get16(i ? 0x08 : 0x0e) >> 14) == 3) {
                drift &= ~(1 << i), steps[i] = drift_dir[i] = drift_smooth[i] = 0;
                continue;
            }
            int d = (vofs[i] - last_vofs[i] - room_vofs + last_room_vofs) & 511, step = d <= DRIFT_STEP ? d : d - 512;
            int moved = ((vofs[i] - last_vofs[i] + 256) & 511) - 256; /* the layer's own change */
            int small = d && vofs[i] != last_vofs[i] && (d <= DRIFT_STEP || d >= 512 - DRIFT_STEP);
            /* A drifting layer goes on drifting where the game breaks its scroll: at location 0x1c1's door the clouds'
             * (BG3) jumped from 335 to 0 with the room's re-placed layers, then went 0, 511, 510, 509 and back to 0 over
             * and over, a cloud picture of its own that snapped back every 3 rows. Its change is undone there (drawn
             * drift_smooth further), so it moves only by its steps in the way it drifts. */
            /* Unless it turned, stepping the other way DRIFT_STEPS frames running: the Epoch's flight from the End of
             * Time starts its tunnel on BG0 with VOFS falling a row a frame, then rising, faster and faster; taken
             * for drifting the first way, its every later step was undone, and the tunnel shook in place. */
            int against = (drift >> i & 1) && small && moved && (step > 0) != (drift_dir[i] > 0);
            turned[i] = against ? turned[i] + 1 : moved ? 0 : turned[i];
            if (turned[i] >= DRIFT_STEPS) drift_dir[i] = step, turned[i] = 0;
            if ((drift >> i & 1) && moved && !(small && (step > 0) == (drift_dir[i] > 0))) drift_smooth[i] -= moved;
            /* A step is the layer's own, the way its last went: a shaking screen moves every BG a pixel back and forth,
             * and while a scene scrolled the room's layer 0 alone (location 0x18d: BG2 down, the camera in RAM still),
             * the still sky on BG0 and BG3 seemed to step against it, was taken for drifting and repeated into the
             * margins, the room's beside the screen gone. */
            if (moved && own_dir[i] && (moved > 0) != (own_dir[i] > 0)) steps[i] = 0;
            if (moved) own_dir[i] = moved;
            small = small && moved;
            if (small && !(drift >> i & 1)) drift_dir[i] = step;
            if (small && ++steps[i] >= DRIFT_STEPS) drift |= 1 << i;
        }
    }
    prev_cam = last_cam, last_cam = cam, last_vofs[0] = vofs[0], last_vofs[1] = vofs[1], last_room_vofs = room_vofs;
    if (one_screen) {
        /* New bounds in the same map are no new room for what repeats: in Lavos's room (location 0x1a7) the scene
         * narrows the bounds to rows 3..14 while BG3's ripples go on, and settling anew, the margins went black for
         * 8 frames. A layer that repeated goes on repeating while it stays off its ring origin; back on it, it does so
         * only once the room has settled (the Blackbird's hall: BG3 kept the wing's scroll for 3 frames, then went
         * to its origin). */
        if (place != repeat_room) seen = 0, repeat_room = place;
        if (!bg_follows(2, scroll, 0) && bg_near(2, scroll, 0)) repeat_bgs = seen;
    }
    if (one_screen && bg_follows(2, scroll, 0)) {
        static const int layer_of[4] = {2, -1, -1, 1}; /* BG1: priority tiles; BG2: the room itself */
        static int off[4]; /* frames each BG has been off its ring origin */
        for (int bg = 0; bg < 4; bg++) {
            /* A BG on BG2's own map and tiles shows the room's layer 0, no layer of its own: after Magus's fight
             * (location 0xac) the scene's wave leaves BG3 on BG2's map, off layer 1's ring origin; taken for a layer
             * scrolling on its own, it repeated, and the Steam room edges went black for the rest of the scene. */
            if (bg != 2 && on_bg2_map(bg)) {
                off[bg] = 0;
                continue;
            }
            int s = layer_of[bg] < 0 ? 0 : scrolls_alone(bg, scroll, layer_of[bg]);
            /* Off its origin two frames running (DRIFT_STEPS): Dalton's beam (location 0x19e) moves BG0 to its effect
             * map, scroll and ring origin a frame apart; taken for a layer moving on its own, it repeated, BG3 blended
             * onto it with it, and the margins showed BG3's map beside the room until the room was left. */
            off[bg] = s == 2 ? off[bg] + (off[bg] < DRIFT_STEPS) : 0;
            /* Or seen drifting (above): the marble behind location 0x1c1's walkway,
             * BG3 a row every 4 frames, was off its ring origin by two steps only after a second; till then the
             * margins showed nothing beside the 4:3 view. Drifting is no scroll left from the last room, which jumps
             * into place once, so it does not wait for the room to settle: climbing out to the Blackbird's deck
             * (location 0x16c), the clouds were black beyond the 4:3 view for the first 6 frames of the fade in. */
            int dr = bg == 3 ? drift & 1 : bg == 0 ? drift >> 1 & 1 : 0;
            if ((off[bg] >= DRIFT_STEPS && settled) || dr || ((s == 2 || settled) && s && (seen >> bg & 1))) repeat_bgs |= 1 << bg;
        }
        uint16_t bld = io_get16(0x50);
        if (((bld >> 6) & 3) == 1 && (bld >> 8 & repeat_bgs)) repeat_bgs |= bld & 9; /* BG0, BG3 blended onto them */
    }
    /* Rooms whose layer scrolls on its own from the start: it repeats from the room's first frame, not once seen off
     * its ring origin after the room settles (the Epoch's flight, 0x1b0: BG3's clouds start at VOFS 0, their origin,
     * and for 6 frames of the fade-in the margins were black around the 4:3 picture). */
    if (one_screen)
        for (size_t i = 0; i < sizeof repeat_rooms / sizeof *repeat_rooms; i++)
            if (room_location() == repeat_rooms[i].location) repeat_bgs |= repeat_rooms[i].bgs;
    /* A layer scrolling on its own is no room layer, even while its scroll passes its ring origin (the stars of a
     * one-screen battle room, every 256 frames for 12): moved by the view's shift then, it jumped up and back. */
    view_bgs &= ~repeat_bgs;
    /* Walking, the origins in RAM are a tile ahead of the frame's scroll for one frame at each tile: that frame shows
     * a column or row the fill must have written too, so a BG a tile off is filled, by its own scroll. */
    int ok0 = bg_on_layer(2, scroll, 0), ok1 = bg_on_layer(3, scroll, 1), ok2 = bg_on_layer(0, scroll, 2);
    /* BG3 kept on layer 1's ring origin since the room came, every frame: drifting so, it is the game moving layer 1's
     * own camera, streaming the rows it shows (ws_streamed_bgs). Not in a room whose layer 1 ring the game leaves alone
     * (+0x37 bit 1, see still2): the clouds at the Blackbird's deck (location 0x16c) start on the ring origin and
     * drift off it, and for those 8 frames of the fade in the screen's last row of them repeated below it. */
    static uint32_t on_l1_room;
    if (here != on_l1_room) on_l1_room = here, on_l1 = 1;
    on_l1 = on_l1 && ok1 && !(rt_r8(scroll + 0x37) & 2);
    if (drift & 1) ok1 = 0;
    /* Layer 1 whose ring the game leaves alone (+0x37 bit 1), seen off its origin: BG3 scrolls over a map of its own,
     * whole all round, whether or not it is seen drifting (only while the camera holds). Each time the clouds over the
     * Blackbird's deck (location 0x16b, a room wider than the screen) passed the origin as the party walked, they were
     * taken for the room's layer 1: filled with its rows, left in their map as streaks, and moved by the view's shift. */
    static uint32_t free1_room;
    if (settled && (rt_r8(scroll + 0x37) & 2) && (io_get16(0x0e) >> 14) == 1 && !bg_near(3, scroll, 1) && !on_bg2_map(3)) free1_room = here;
    free_bgs = free1_room == here ? 8 : 0;
    /* Not the Prison Towers bridge (location 0x1c), its sky a picture fixed to the screen: the last room's scroll can
     * stay in the registers past the settling, and on those visits the sky repeated, a cut in its clouds (#153). */
    if (room_location() == 0x1c) free_bgs = 0;
    /* The attract mode's Epoch comes with its clouds on that origin: black beside them at the bottom till they were off it. */
    if (attract_room(0x1b0)) free_bgs = 8;
    if (free_bgs) ok1 = 0;
    /* Layer 2 drifting is known as soon as its count goes on (fog_known): the smoke over Laruba Ruins (location 0x124,
     * BG0) moves a pixel every few frames, and until its whole steps were seen its margins held the room map's layer 2
     * cells, the sides bare of smoke for about a second. */
    if ((drift & 2) || fog_known) ok2 = 0;
    /* A picture of its own wider than the screen (Lavos's ripples): never the room's. Filled while the room settled,
     * its margins showed the room map's tiles for those frames, darker than the picture in the fade to him. */
    int wide = ws_wide_picture_bgs();
    if ((wide | repeat_bgs) >> 3 & 1) ok1 = 0;
    if ((wide | repeat_bgs) & 1) ok2 = 0;
    /* Nor a BG on BG2's own map: the room's layer 0 (after Magus's fight, location 0xac, the wave moves BG3 there
     * for good). Still taken for layer 1 for its two held frames (held_room below), its margins were filled with
     * layer 1's cells into BG2's map, and the room's rows above and below flashed blue for a frame. */
    if (on_bg2_map(3)) ok1 = 0;
    if (on_bg2_map(0)) ok2 = 0;
    /* A BG0 shown only inside WIN0/WIN1 (Dalton's pillar of light) is a windowed effect, not the room's layer 2:
     * filling its zoom-out rows with empty room tiles overwrote its scrolling ring and cut gaps through the beam. */
    uint32_t wdisp = io_get32(0);
    if (wdisp & 0x6000) {
        uint16_t winin = io_get16(0x48), winout = io_get16(0x4a);
        if (!(winout & 1) && (((wdisp & 0x2000) && (winin & 1)) || ((wdisp & 0x4000) && (winin & 0x100)))) ok2 = 0;
    }
    tent_back = free_bgs | (drift & 1) << 3 | (drift & 2) >> 1 | fog_known | (!settled ? !ok1 << 3 | !ok2 : 0); /* BG3 layer 1, BG0 layer 2 */
    /* A layer found not to be the room's (a picture, repeating, or BG2's map) gets its kept cells back even once the
     * room has settled: after Lavos's cutscene (location 0x1a7) BG3's water was filled while the room settled and found
     * repeating only after, and the ring rows past the screen kept the fill: a band of one row in the loop. */
    tent_back |= (((wide | repeat_bgs) >> 3 & 1) | on_bg2_map(3)) << 3 | ((wide | repeat_bgs) & 1) | on_bg2_map(0);
    /* Or with the location ahead of the room BG2 shows: the edges are the shown room's, on its BGs (Lavos's warp after
     * Magus's fight: BG3 is the warp's, and drawn on it with its origin, the hall's edges were bars of other tiles). */
    int ahead = shown_loc >= 0 && shown_loc != room_location();
    /* Unless BG2 holds the location's own room by now: entering Laruba Ruins (location 0x124) from 0x1f3, the edges
     * stayed 0x1f3's, never taken over (shown_held is found below this), and the sides stayed black. */
    if (ahead && ok0) {
        copy_room_rows(scroll, room);
        if (bg_holds_layer(2, scroll, tilesets, 0)) ahead = 0;
    }
    if (keep_edges || ahead) {
        memcpy(steam_ox, kept_ox, sizeof kept_ox), memcpy(steam_oy, kept_oy, sizeof kept_oy), steam_bgs = kept_bgs;
        l1_fixed = was_fixed, l1_rows = was_rows, filled_bgs = was_filled; /* how those edges are read */
        /* A BG gone to another map or tiles since is no layer of the shown room (the warp's BG3, blended over BG2):
         * taken for one, its nearest column was stretched over the edges in bars. */
        if (ahead)
            for (int bg = 0; bg < 4; bg++)
                if ((io_get16(0x08 + 2 * bg) ^ kept_cnt[bg]) & 0x1F3C) view_bgs &= ~(1 << bg);
        /* With the rings laid out anew, a picture fixed to the screen is still one, on the map it had: pressing the
         * button of a conveyor in the Blackbird's hall (location 0x170), BG0, blank on the screen, was none for a frame,
         * and the margins showed the rest of its map, the light through the grates left there. */
        if (keep_edges)
            for (int bg = 0; bg < 4; bg++)
                if ((pictured >> bg & 1) && io_get16(0x08 + 2 * bg) == kept_cnt[bg] &&
                    !((io_get16(0x10 + 4 * bg) | io_get16(0x12 + 4 * bg)) & 0x1F8))
                    picture_bgs |= 1 << bg, view_bgs &= ~(1 << bg);
        return;
    }
    kept_bgs = 0;
    if (!ok0 && !ok1 && !ok2) return;
    copy_room_rows(scroll, room);
    /* Layer 0 seen held in this room stays held for two frames it is not, as layers 1 and 2 below: as the black
     * tyranno dies (location 0x12d) the game writes its cells out of the room map a frame apart from BG2's, and for
     * those two frames the edges were left off BG1 and BG2, the tower's ring repeated beside the screen. */
    static uint32_t held0_room;
    static int unheld0;
    int held0 = ok0 && bg_holds_layer(2, scroll, tilesets, 0);
    if (held0) held0_room = here, unheld0 = 0;
    else if (ok0 && held0_room == here && ++unheld0 < 3) held0 = 1;
    else held0_room = 0;
    ok0 = held0;
    shown_held = ok0 ? room_location() : -1;
    own_l1 = 0;
    int held1 = ok1 && bg_holds_layer(3, scroll, tilesets, 1);
    if (ok1 && !held1 && (rt_r16(scroll + 0xc) != rt_r16(scroll + 4) || rt_r16(scroll + 0x10) != rt_r16(scroll + 8))) {
        own_l1 = 1;
        held1 = bg_holds_layer(3, scroll, tilesets, 1);
        own_l1 = held1;
    }
    /* A layer seen held in this room stays held for two frames it is not: the game lays a tile animation into the room
     * a frame or two apart from the BG (the curtains Crono's mother opens, location 0x1: BG3 off its room for two
     * frames, taken for a picture, lost the view's shift and the room fell 16 rows for a frame). */
    static uint32_t held_room[2];
    static int unheld[2];
    int held2 = ok2 && bg_holds_layer(0, scroll, tilesets, 2);
    int *helds[2] = {&held1, &held2};
    for (int i = 0; i < 2; i++) {
        if (*helds[i]) held_room[i] = here, unheld[i] = 0;
        else if (held_room[i] == here && (i ? ok2 : ok1) && ++unheld[i] < 3) *helds[i] = 1;
        else held_room[i] = 0;
    }
    int drifting = free_bgs | (drift & 1) << 3 | (drift & 2) >> 1; /* BG3 layer 1, BG0 layer 2 */
    field_fog_step(scroll, here);
    measure_rates(scroll, place, drifting | repeat_bgs | fog_known); /* layer 1's own camera known; BG0 by its count */
    /* Layer 1 on its own camera held at the map's origin while the room's is well away from it is a picture fixed to
     * the screen: the misty valley below Death Peak (location 0x106), BG3 at 0, 0 however the party walks. Its room map
     * holds 256 columns of it and other rooms' tiles beyond, so filled, the margins showed a flat green around a 4:3
     * box. As a picture its margins show it reflected. (A sky at half the room's speed is only at 0 near the room's
     * top-left, where the room's camera is too.) Once seen so, it stays a picture in that room while it holds there:
     * walking to the room's left end, the camera's column went below 8 and the box came back. */
    static uint32_t fixed_room;
    int fixed1 = held1 && own_l1 && !layer_col(scroll, 1) && !layer_row(scroll, 1);
    /* The attract mode's Dragon Tank has the room's camera at column 2, row 4: its sky is fixed all the same. */
    if (fixed1 && (layer_col(scroll, 0) >= 8 || layer_row(scroll, 0) >= 8 || attract_room(0x1c))) fixed_room = here;
    fixed1 = fixed1 && fixed_room == here;
    /* A layer the room never scrolls (+0x37: bit 1 layer 1, bit 2 layer 2; the scroll handler, ov004 0x0213b65c and
     * its counterparts, then leaves its ring alone) is a picture fixed to the screen from the room's first frame: the
     * haze over the snowy cliffs (location 0x189), BG0 held at 0, 0 and added over the room, its 512-wide map one
     * screen of it. Its ring origin stays at 0, 0, so loaded with the camera on a column of 32, its scroll agreed with
     * the room's and it was taken for the room's layer 2, moved with the view and its margins filled with room tiles;
     * the first step down made it a picture, the haze jumping by the view's shift. */
    int still2 = rt_r8(scroll + 0x37) & 4;
    int pic1 = ok1 && (!held1 || fixed1), pic2 = ok2 && (still2 || !held2);
    /* A picture once seen so the frame before too: the scroll in RAM is the next frame's, the BGs' this one's. The
     * elevator ride set layer 1's origin to 0 a frame before the cab's BG3 showed it held, and for those frames the
     * inner wall went as a picture, without the view's shift: 16 rows down. */
    static int last_pic1, last_pic2;
    int seen1 = pic1, seen2 = pic2;
    if (ws_elevator()) pic1 = pic1 && last_pic1, pic2 = pic2 && last_pic2;
    last_pic1 = seen1, last_pic2 = seen2;
    ok1 = ok1 && !pic1, ok2 = ok2 && !pic2;
    filled_bgs = ok0 << 2 | ok1 << 3 | ok2;
    tent_back |= pic1 << 3 | pic2;
    /* At scroll 0, or a few pixels off it while the screen shakes (the Dragon Tank's charge), both ways: the shaft
     * walls of the elevator ride (location 0x1a2, BG3 at HOFS 0 scrolling down its own ring against the camera) are
     * no picture, and held still they were gone from the screen. */
    picture_bgs = (pic1 && !((io_get16(0x1c) | io_get16(0x1e)) & 0x1F8)) << 3 | (pic2 && !((io_get16(0x10) | io_get16(0x12)) & 0x1F8));
    /* Nor a layer the HDMA sways line by line: its scroll register is not where it is drawn. Leaving the menu in the
     * Dimensional Vortex, the fog's (BG0, a 16-line wave, scrolling on its own) starts again from 0: taken for a
     * picture until it passed 8, its rows beyond the screen showed it reflected, zigzags the screen never shows. */
    picture_bgs &= ~ws_hdma_bgs();
    /* Death Peak's summit (location 0x109): BG3, the sky, is a 256x512 map one screen wide, the night's dark red and,
     * as the egg rises and under the eclipse, the sun's picture in its lower half. Nothing drew it beside the screen,
     * the margins black beside the red. Scaled to cover the view (reflected, a wide view showed suns beside the sun),
     * the sky goes on, though it is blended and has empty tiles
     * (an overlay, or a silhouette clipped to the screen, video.c) (#131). */
    /* Lavos's room as Crono is saved (location 0x1a7): a room as wide as the screen, with nothing beside it in the DS or
     * the Steam maps. Every layer is reflected at the sides there, the room unclipped, so the view has no black
     * borders (#131). */
    if (crono_rescue())
        for (int bg = 0; bg < 4; bg++)
            if ((io_get16(0x00) >> (8 + bg) & 1) && !(io_get16(0x10 + 4 * bg) & 0x1F8)) picture_bgs |= 1 << bg;
    /* The attract mode's world maps: BG0 is their clouds or snow, always scrolling. Taken for a picture as it passed
     * 0, 0, the snow of 2300 AD went on above the screen as lines. */
    if (attract_map()) picture_bgs &= ~1;
    if (room_location() != seen_room) seen_room = room_location(), seen_pictures = 0;
    if (room_location() != 0x1a7 || crono_rescue()) {
        uint16_t bld = io_get16(0x50);
        seen_pictures |= picture_bgs & ~(((bld >> 6) & 3) == 1 ? bld & 0xF : 0);
    }
    /* After Crono's return (location 0x1ad) the summit's sky is the eclipse, its moon (BG0) at priority 3: scaled the
     * same, its top was cut and its bottom ended in the map's dark rows, the sun beside it in the margins. */
    int sky = room_location() == 0x109 || room_location() == 0x1ad;
    zoom_bgs = sky && (io_get16(0x0e) >> 14) == 2 && !(io_get16(0x1c) & 0x1F8) ? 8 : 0;
    /* The eclipse's moon is BG0 over it, a 256x512 map (at priority 0 as the egg rises) whose scroll moves the moon:
     * scaled with the sky, or it stayed the DS size, small and low over the bigger sun. */
    if (zoom_bgs && (io_get16(0x08) >> 14) == 2 && (room_location() == 0x1ad || !(io_get16(0x08) & 3))) zoom_bgs |= 1;
    view_bgs &= ~(pic1 << 3 | pic2);
    /* A layer drifting on its own may still go with the camera: the fog inside Arris Dome (2300 A.D.), BG0
     * following the room's scroll and a row every 8 frames off it. Left out of the shift for being off its
     * ring origin, at the room's bottom end the fog slid up over the room, its last rows bare. It moves by its share,
     * repeating or not: the fog of Arris Dome's lower floors, repeating, slid by all of the view's shift as the view
     * reached a room's end, zoomed out; and before its drift was seen (loaded as the party walked) it slid as a layer
     * scrolling on its own. A layer that does not go with the camera (a battle room's stars) is seen at none of it. */
    for (int bg = 0; bg < 4; bg++) if ((drifting | repeat_bgs | fog_known) >> bg & 1 && (io_get16(0x08 + 2 * bg) >> 14) == 1) view_bgs |= 1 << bg;
    find_row_periods(scroll, tilesets);
    find_sky_rows(scroll, tilesets);
    int okhi = ok0 && bg_on_layer(1, scroll, 0); /* BG1: the priority tiles of the filled layers 0 and 1 */
    int hi1 = okhi && (ok1 || bg1_holds_pri1(scroll, tilesets)); /* and layer 1's in it */
    int camc = layer_col(scroll, 0), camr = layer_row(scroll, 0);
    int dc1 = layer_col(scroll, 1) - camc, dr1 = layer_row(scroll, 1) - camr; /* layer 1's tiles, from its own camera */
    /* The tiles the filled layers show: they agree on the tile, not always on the pixel (Zenan Bridge: BG0 still
     * at 0, 0, BG2 and BG3 6 rows down, so they show a 25th row). */
    int left = camc + 1, right = camc - 1, top = camr, bottom = camr;
    /* The camera's last way up or down (the guard rows below show when it went up). */
    static int last_view, cam_up;
    int view_now = room_view(1);
    if (view_now != last_view) cam_up = view_now < last_view, last_view = view_now;
    int shown_top = camr, shown_bottom = camr; /* the rows shown, without camera smoothing's guard rows */
    for (int bg = 0; bg < 4; bg++) {
        if (!(bg == 2 ? ok0 : bg == 3 ? ok1 : bg == 0 ? ok2 : okhi)) continue;
        int hofs = io_get16(0x10 + 4 * bg), vofs = io_get16(0x12 + 4 * bg), L = bg == 2 || bg == 1 ? 0 : bg == 3 ? 1 : 2;
        int fine = hofs & 7, vfine = vofs & 7;
        int c0 = camc + ((((hofs >> 3) - rt_r8(scroll + 0x8e + 2 * L) + 1) & 63) - 1); /* the column and row it starts at */
        int r0 = camr + ((((vofs >> 3) - rt_r8(scroll + 0x8f + 2 * L) + 1) & 31) - 1);
        int vx = bg_shift(bg, 0, view_x), vy = bg_shift(bg, 1, view_y);
        int l = c0 + ((fine - margin + vx) >> 3), r = c0 + ((fine + SCREEN_W - 1 + margin + vx) >> 3);
        int t = r0 + ((vfine - rows + vy) >> 3), b = r0 + ((vfine + SCREEN_H - 1 + rows + vy) >> 3);
        left = l < left ? l : left, right = r > right ? r : right, bottom = b > bottom ? b : bottom, top = t < top ? t : top;
        int st = r0 + ((vfine - shown_rows + vy) >> 3), sb = r0 + ((vfine + SCREEN_H - 1 + shown_rows + vy) >> 3);
        shown_top = st < shown_top ? st : shown_top, shown_bottom = sb > shown_bottom ? sb : shown_bottom;
        /* The screen's top-left in the world, on this BG's layer (layer 1 on its own camera: dc1, dr1). */
        steam_ox[bg] = (c0 + (L == 1 ? dc1 : 0)) * 8 + fine + vx, steam_oy[bg] = (r0 + (L == 1 ? dr1 : 0)) * 8 + vfine + vy;
        if (bg) steam_bgs |= 1 << bg; /* BG0 (layer 2) has none */
    }
    sky_left = INT_MIN;
    /* From layer 1's own camera (+0xc, +0x10) and BG3's scroll on its ring, whether or not own_l1 is decided yet: the
     * first frames of a loaded state go by layer 0's, and the sky beside the tower showed the margins of old. */
    if (room_location() == TOWER_SKY) {
        int h3 = io_get16(0x1c), v3 = io_get16(0x1e);
        sky_left = (rt_r16(scroll + 0xc) + ((((h3 >> 3) - rt_r8(scroll + 0x90) + 1) & 63) - 1)) * 8 + (h3 & 7);
        sky_top = (rt_r16(scroll + 0x10) + ((((v3 >> 3) - rt_r8(scroll + 0x91) + 1) & 31) - 1)) * 8 + (v3 & 7);
        for (int r = 0; r < SKY_MAP_ROWS; r++)
            for (int c = 0; c < SKY_MAP_COLS; c++) sky_map[r * SKY_MAP_COLS + c] = map_entry(1, room_tile(scroll, tilesets, 1, c, r));
    }
    if (own_l1 && map_row(scroll, 1, -1, camr + dr1) == 0) l1_rows = (rt_r8(scroll + 0x1d) + 1) * 2;
    /* Layer 1 held at the map's origin as a picture fixed to the screen (fixed1) has its edges there too, not at the
     * camera's place: Dalton's hangar (location 0x16f) is layer 1's rows 0-11, behind the ship on layer 0, rows 19-30.
     * Left out, its walls beside the screen, all on layer 1, were cleared for the empty edges of layer 0: black
     * sides. In a room one screen wide, whose sides are the picture's: wider (below Death Peak, location 0x106), the
     * edges start beside the room, not beside the picture. */
    if (fixed1 && (picture_bgs & 8) && one_screen && !cl) {
        l1_fixed = 1, steam_bgs |= 8;
        steam_ox[3] = io_get16(0x1c) & 7, steam_oy[3] = io_get16(0x1e) & 7;
    }
    /* Layer 1 on BG3 moving down its map on its own (its ring origin streamed off layer 0's: the tidal wave, location
     * 0x1ed, rolling in as BG3 scrolls down the room map's wave) is where its edges are: repeating into the margins,
     * the Steam release's layer 1 beside it went by layer 0's place, and its sky there cut boxes out of the wave.
     * So from its first pixel (ws_streamed_bgs), before its origin is a tile off: looked up at layer 0's place till
     * then, the wave's top beside the screen held still for 8 rows as the rest of it rose. */
    int h3 = io_get16(0x1c), v3 = io_get16(0x1e);
    l1_moved = dc1 || dr1 || ws_streamed_bgs();
    l1_ox = (camc + ((((h3 >> 3) - rt_r8(scroll + 0x90) + 1) & 63) - 1) + dc1) * 8 + (h3 & 7) + bg_shift(3, 0, view_x);
    l1_oy = (camr + ((((v3 >> 3) - rt_r8(scroll + 0x91) + 1) & 31) - 1) + dr1) * 8 + (v3 & 7) + bg_shift(3, 1, view_y);
    /* BG3 streamed by the game (ws_streamed_bgs): the rows above the screen are layer 1's map there, written into the
     * ring rows the game leaves (it streams the rows coming in at the bottom, and those below the screen repeat the
     * screen's last row, video.c). Left to the game, they showed old rows of the room in the sky. */
    if (ws_streamed_bgs())
        for (int c = left; c <= right; c++)
            for (int r = camr - STREAM_ABOVE; r < camr; r++) {
                int slot = (rt_r8(scroll + 0x90) + c - camc) & 63, row = (rt_r8(scroll + 0x91) + r - camr) & 31;
                uint32_t t1 = fill_tile(scroll, tilesets, 1, c, r, camr, dc1, dr1);
                put(3, slot, row, (t1 >> 16) & 0xFF ? 0 : map_entry(1, t1));
            }
    /* BG1 held still while the scene scrolls layer 0 alone (location 0x18d): off layer 0's ring origin, it is not
     * filled, but its edges (the Steam release's ground beside the room is mostly priority tiles) go where it shows
     * the world, BG2's place as far off as BG1's scroll went from BG2's. Without them the ground beside the screen
     * went black. */
    int held_bg1 = ok0 && !okhi && (bg1_dx || bg1_dy) && (io_get16(0x0a) >> 14) == 1;
    if (held_bg1 && (steam_bgs & 4)) steam_ox[1] = steam_ox[2] + bg1_dx, steam_oy[1] = steam_oy[2] + bg1_dy, steam_bgs |= 2;
    /* Mt. Woe summit (location 0x18d): while Giga Gaia rises on BG2, BG2 scrolls away from BG1/BG3 (leaving its
     * Steam edges off the summit and exposing Giga Gaia's wrapped shoulders in the margins); and in battle BG3 can
     * leave layer 1's ring origin and drop out of steam_bgs. Keep BG2 and BG3's Steam edges anchored to the summit. */
    if (room_location() == 0x18d && (steam_bgs & 4) && (steam_bgs & 8)) steam_oy[2] = steam_oy[3];
    if (room_location() == 0x18d && !(steam_bgs & 8) && (steam_bgs & 4) && (io_get16(0x0e) >> 14) == 1)
        steam_ox[3] = steam_ox[2], steam_oy[3] = steam_oy[2], steam_bgs |= 8;
    /* Layer 1's ring origin in RAM is the next frame's, BG3's scroll this one's: as the black tyranno dies (location
     * 0x12d) the game moves the origin 16 rows a frame before BG3, and for that frame BG3 was no layer 1, its edges
     * gone and the tower's ring repeated beside the screen. A BG3 still on last frame's origin in the same room keeps
     * last frame's edges, moved as its scroll moved. */
    static int l1_col = -1, l1_row, l1_hofs, l1_vofs;
    static uint32_t l1_room;
    int hofs3 = io_get16(0x1c), vofs3 = io_get16(0x1e);
    if (!(steam_bgs & 8) && l1_col >= 0 && l1_room == here && (io_get16(0x0e) >> 14) == 1 && bg_near_at(3, l1_col, l1_row))
        steam_ox[3] = kept_ox[3] + (((hofs3 - l1_hofs) + 256 & 511) - 256), steam_oy[3] = kept_oy[3] + (((vofs3 - l1_vofs) + 128 & 255) - 128), steam_bgs |= 8;
    else if (ok1) l1_col = rt_r8(scroll + 0x90), l1_row = rt_r8(scroll + 0x91), l1_room = here;
    else l1_col = -1;
    l1_hofs = hofs3, l1_vofs = vofs3;
    memcpy(kept_ox, steam_ox, sizeof kept_ox), memcpy(kept_oy, steam_oy, sizeof kept_oy), kept_bgs = steam_bgs;
    for (int bg = 0; bg < 4; bg++) kept_cnt[bg] = io_get16(0x08 + 2 * bg);
    /* A scene panning the camera above the bounds' top, outside them for good (outside_frames), shows a shot of its
     * own: the map rows above it are other scenery the game never draws there. Over the sky at the Tyrano Lair's
     * cliffs (location 0x105, the camera at 0, 160 against bounds from 768, 304) they were cliffs above the sky, black
     * beyond the map's left edge; the rows above the view take the highest row the pan has shown, the sky going on.
     * Not the view's own top row: as the camera pans down, the sky's dithered lower rows repeated up in stripes. */
    static int pan_top_row, pan_top_y[4];
    pan_above = outside_frames >= OUTSIDE_FRAMES && room_view(1) < (int)rt_r8(scroll + 0x18) * 16;
    if (pan_above && !pan_was) pan_top_row = camr, memcpy(pan_top_y, steam_oy, sizeof pan_top_y);
    if (pan_above) {
        pan_top_row = camr < pan_top_row ? camr : pan_top_row;
        for (int bg = 0; bg < 4; bg++) pan_top_y[bg] = steam_oy[bg] < pan_top_y[bg] ? steam_oy[bg] : pan_top_y[bg];
    }
    pan_top_shown = pan_top_y;
    /* The guillotine room (location 0x1e): the map rows under its bounds hold the guillotine's pieces, which the scene
     * copies in, and zoomed out they stood in the view's corner (#152). The bounds' last row, filler, goes on there
     * instead. This room only. */
    int end_row = room_location() == 0x1e ? (int)rt_r8(scroll + 0x19) : -1;
    if (camr + SCREEN_H / 8 > end_row * 2 + 2) end_row = -1; /* the game's own rows are past the bounds */
    for (int c = left; c <= right; c++) {
        for (int r = top; r <= bottom; r++) {
            /* The game's own: its columns, the rows of the 4:3 view and the 25th that a fine scroll shows. Told by their
             * place in the ring: while a room loads, the camera can be outside the new room's bounds for a few frames
             * (0, 16 after the Lab 32 race), and the view's shift to the room's ends then takes the range around the
             * ring, onto the game's own cells. */
            int past_end = end_row >= 0 && r > end_row * 2 + 1; /* the game's spare row under the screen can be one */
            if (!past_end && ((c - camc) & 63) < 32 && ((r - camr) & 31) <= SCREEN_H / 8) continue;
            /* Zoomed out with camera smoothing, the rows (the shown ones and 4 guard rows each side, 256 lines) span 33
             * tile rows with a fine scroll, one more than the ring: a guard row shares its ring row with the shown
             * row 32 away, and written last, the bottom guard row stood in the top row (location 0x178: lights
             * at the view's top, gone as the camera brought those rows into the 4:3 view). The shown row keeps it.
             * Two guard rows sharing one go by the camera's way: the smoothing slides the picture back toward where
             * it was, into the guard rows on the side it came from. Skipped both, the row kept stale tiles, and moving
             * up and down they slid in at the view's edge (location 0xa5, outside Magus's castle). */
            if ((r < shown_top && r + 32 <= bottom && (r + 32 <= shown_bottom || cam_up)) ||
                (r > shown_bottom && r - 32 >= top && (r - 32 >= shown_top || !cam_up)))
                continue;
            int fr = pan_above && r < pan_top_row ? pan_top_row : past_end ? end_row * 2 + (r & 1) : r;
            uint32_t t0 = fill_tile(scroll, tilesets, 0, c, cut_row(scroll, tilesets, 0, c, fr, left, right, camr, dc1, dr1), camr, dc1, dr1);
            uint32_t t1 = fill_tile(scroll, tilesets, 1, c, cut_row(scroll, tilesets, 1, c, fr, left, right, camr, dc1, dr1), camr, dc1, dr1);
            int pri0 = (t0 >> 16) & 0xFF, pri1 = (t1 >> 16) & 0xFF;
            for (int L = 0; L < 3; L++) {
                static const int bg_of[3] = {2, 3, 0};
                int ok = L == 0 ? ok0 : L == 1 ? ok1 : ok2;
                if (!ok) continue;
                int slot = (rt_r8(scroll + 0x8e + 2 * L) + c - camc) & 63, row = (rt_r8(scroll + 0x8f + 2 * L) + r - camr) & 31;
                uint32_t t = L == 0 ? t0 : L == 1 ? t1 : room_tile(scroll, tilesets, 2, c, map_row(scroll, 2, repeat_row(scroll, 2, fr), camr));
                (L ? fill_put : put)(bg_of[L], slot, row, L == 0 && pri0 ? 0 : L == 1 && pri1 ? 0 : map_entry(L, t));
                /* Layer 1 off its place (drifting: BG3 not filled), BG1 beyond the screen keeps what the game drew in
                 * the screen's nearest row where layer 0 has no priority tile: on the Epoch's flight (location 0xf3)
                 * BG3 runs through the time tunnel in a loop while the camera holds, and the map's layer 1 above and
                 * below the screen, parts the game never shows there, stood in grey blocks over the tunnel. Future's
                 * corridor walls, the same down the rows, go on as before. */
                int sr = r < camr ? camr : r > camr + SCREEN_H / 8 - 1 ? camr + SCREEN_H / 8 - 1 : r;
                if (L == 0 && okhi && !ok1 && hi1 && !pri0 && sr != r) {
                    const uint8_t *p = cell(1, slot, (rt_r8(scroll + 0x8f) + sr - camr) & 31);
                    uint16_t v = 0;
                    if (p) memcpy(&v, p, 2);
                    put(1, slot, row, v);
                } else if (L == 0 && okhi) put(1, slot, row, hi1 && pri1_shows(t0, t1) && (t1 & 0x3FF) ? map_entry(1, t1) : pri0 ? map_entry(0, t0) : 0);
            }
        }
    }
    /* BG1 held still: the game streams layer 0's rows for its moving camera into BG1's ring too, beside the 4:3 view,
     * where the zoom out's rows show BG1: the ground at the bottom repeated and black blocks above the screen
     * (location 0x18d). Held, it shows what it held: its ring as the hold began, beyond the 4:3 view. */
    static uint16_t held_cells[64 * 32];
    static int held_kept;
    if (!held_bg1) held_kept = 0;
    else if (!held_kept) {
        for (int i = 0; i < 64 * 32; i++) held_cells[i] = get(1, i >> 5, i & 31);
        held_kept = 1;
    } else {
        int c0 = (io_get16(0x14) & 511) >> 3, r0 = (io_get16(0x16) & 255) >> 3;
        for (int i = 0; i < 64 * 32; i++) {
            int slot = i >> 5, row = i & 31;
            if (((slot - c0) & 63) <= SCREEN_W / 8 && ((row - r0) & 31) <= SCREEN_H / 8) continue; /* the game's own */
            put(1, slot, row, held_cells[i]);
        }
    }
}

/* How far a view of size + 2 * pad, around a camera's 0..size-1, moves to stay within the room's lo..hi-1, at the
 * ends it stops at (at_lo, at_hi); a room smaller than the view, stopping at both, is centred in it. */
/* The camera's offset from its rest while it shakes, by axis: once it has stepped back against its last step within
 * VIDEO_GLIDE_FRAMES frames, and as long as it stays within SHAKE_MAX of the place it rested at (still 4 frames, or
 * where it went past that). Walking, it never steps back: 0. A step long after the last is no step back: entering the
 * Blackbird's left wing (location 0x16d) the camera goes down to it, and walking up from there, the first steps were
 * taken off as a shake's, then given back at once: the plane's top came into the view for a frame. */
enum { SHAKE_MAX = 4 };
static int shake_off(int axis) {
    static int last[2], rest[2], still[2], dir[2], since[2] = {99, 99};
    static uint32_t frame[2];
    int cam = room_view(axis), d = cam - last[axis];
    if (frame[axis] == ws_frame) return since[axis] < 8 ? cam - rest[axis] : 0; /* once a frame */
    frame[axis] = ws_frame, last[axis] = cam;
    since[axis] = d && dir[axis] && still[axis] < VIDEO_GLIDE_FRAMES && (d > 0) != (dir[axis] > 0) ? 0 : (since[axis] < 99 ? since[axis] + 1 : 99);
    if (d) dir[axis] = d;
    still[axis] = d ? 0 : still[axis] + 1;
    if (still[axis] >= 4 || abs(cam - rest[axis]) > SHAKE_MAX) rest[axis] = cam, since[axis] = 99;
    return since[axis] < 8 ? cam - rest[axis] : 0;
}

static int view_shift(int lo, int hi, int size, int pad, int at_lo, int at_hi) {
    if (at_lo && at_hi && hi - lo <= size + 2 * pad) return (lo + hi - size) >> 1;
    return at_lo && lo + pad > 0 ? lo + pad : at_hi && hi - size - pad < 0 ? hi - size - pad : 0;
}

/* view_shift follows the camera there (centred or at an end), also where that comes to 0. */
static int shift_tracks(int lo, int hi, int size, int pad, int at_lo, int at_hi) {
    return (at_lo && at_hi && hi - lo <= size + 2 * pad) || (at_lo && lo + pad > 0) || (at_hi && hi - size - pad < 0);
}

static void zoom_find(void);
static void wave_find(void);

/* The camera the BGs show against the one the shift was found for, from BG2's scroll as it steps (it holds layer 0).
 * The BGs show the camera in RAM a frame late, the shift is found from RAM a frame ahead of its use, and the two
 * meet. But a frame the game catches up on (two of its steps between two drawn: fast forward, where Trann Dome's
 * walk goes 4 px a frame) has the BGs half a step past that camera: in a room shorter than the view, kept in place by
 * a shift following the camera, the room went 2 px off while walking, and back as it stopped (#139). Taken in step
 * whenever both hold still; a jump (a new room, a scene's cut) is no step. */
static void find_view_lead(void) {
    static int reg_cam[2], last_ofs[2], last_cam[2], known;
    for (int a = 0; a < 2; a++) {
        int ofs = io_get16(0x18 + 2 * a) & 511, step = ((ofs - last_ofs[a] + 256) & 511) - 256;
        last_ofs[a] = ofs;
        if (!known || !ss_in_field() || abs(step) > 16 || (!step && next_cam[a] == last_cam[a])) reg_cam[a] = next_cam[a];
        else reg_cam[a] += step;
        last_cam[a] = next_cam[a];
        int lead = reg_cam[a] - next_cam[a];
        if (abs(lead) > 8) reg_cam[a] = next_cam[a], lead = 0;
        /* The attract mode's Guardian falls on BG2 into a room that holds still: no camera's step. The view went 7 lines
         * down every other frame, the robot's head at its bottom. */
        view_lead[a] = next_track[a] && !attract_room(0xdb) ? lead : 0;
    }
    known = 1;
}

void ws_view_lead(int *x, int *y) { *x = view_lead[0], *y = view_lead[1]; }

void ws_fill_margins(int margin, int rows, int limit, int limit_rows, int fill, int steam) {
    ws_frame++;
    zoom_find();
    wave_find();
    world_margin = margin > 0 && ss_in_overworld() ? margin : 0;
    world_rows = world_margin ? rows : 0;
    world_dx = world_dy = 0;
    if (world_margin) world_shift(limit, limit_rows), fill_world_margins(margin, rows);
    if (ss_in_field()) world_drift = sea_known = 0;
    int field = margin > 0 && ss_in_field();
    uint32_t scroll = rt_r32(SCROLL);
    int outside = field && ram_ptr(scroll) ? view_outside(scroll) : 0;
    outside_frames = outside ? (outside_frames + outside < OUTSIDE_FRAMES ? outside_frames + outside : OUTSIDE_FRAMES) : 0;
    field_margin = field ? margin : 0;
    field_rows = field ? rows : 0;
    if (view_loaded) {
        int origin = ws_sprite_origin();
        view_x = next_x = origin ? (int32_t)rt_r32(G2D_VIEW) / 4096 + origin : 0;
        view_y = next_y = origin ? (int32_t)rt_r32(G2D_VIEW + 4) / 4096 + 1 + ws_sprite_rows() : 0;
        view_loaded = 0;
    }
    /* The attract mode: a frame the game skipped has the one after show the last sprites again, with their view. One
     * frame at most: battles place theirs another way. */
    static int placed; /* bit n: they were, n frames ago */
    placed = (placed << 1 | objects_placed) & 7, objects_placed = 0;
    /* Its game standing still, they stay as they are, and the ones it had placed come up as it goes on. */
    static int stood, stood_x, stood_y;
    int stands = attract_held();
    if (stands && !stood) stood_x = next_x, stood_y = next_y;
    if (!stands && stood) oam_x = stood_x, oam_y = stood_y;
    else if (!stands && ((placed & 6) != 4 || !attract_running())) oam_x = view_x, oam_y = view_y;
    stood = stands;
    view_x = next_x, view_y = next_y;
    find_view_lead();
    if (!world_rows) shown_limit = 0;
    if (ss_in_field()) set_screen_view(field_margin);
    tent_back = 0;
    /* The Steam release's edges of the room on screen (steam_edges.c). Not beside a radial picture, or where a layer
     * they are drawn on (BG1-3) repeats into the margins, which go on to the view's edges their own way (the clouds
     * of the Epoch's flight, BG3). A layer they leave alone may repeat: the Telepod's room (0x8) has its warp swirl
     * drifting on BG0 under the room, and its edges showed for 3 frames, then went black as it was found drifting. */
    steam_ready = 0;
    uint32_t tilesets = rt_r32(TILESETS);
    if (field && steam && !attract_entering() && ram_ptr(scroll) && ram_ptr(tilesets) && ram_ptr(rt_r32(tilesets + 0xc))) {
        uint32_t chr = 0x06000000u + ((io_get32(0) >> 24) & 7) * 0x10000u + ((io_get16(0x0c) >> 2) & 15) * 0x4000u; /* BG2's */
        /* The location BG2 shows: one whose room BG2 does not hold, with the room's bounds and tiles as they were, is a
         * scene's next location set ahead of its room. Lavos's warp after Magus's fight (0xac) sets the prehistoric
         * mountain's (0x10f) with its map for the whole effect, BG2 still showing the castle's hall: the edges went
         * to 0x10f's map, which Steam lays out otherwise, and the pillars beside the screen were gone. */
        static uint32_t shown_key;
        int loc = room_location(), left = rt_r8(scroll + 0x16), right = rt_r8(scroll + 0x17);
        uint32_t key = (uint32_t)left ^ (uint32_t)right << 8 ^ rt_r32(tilesets + 0xc) ^ chr;
        if (shown_held == loc || key != shown_key || shown_loc < 0) shown_loc = loc, shown_key = key;
        steam_ready = se_room(shown_loc, left, right, rt_r8(scroll + 0x18), rt_r8(scroll + 0x19), rt_r32(tilesets + 0xc), chr, shown_loc == loc);
    }
    /* Not before the room the attract mode goes to is loaded: cells kept empty then came back as holes in its map. */
    if (attract_omen()) omen_layers();
    else if (!attract_entering()) fill_field_margins(margin, rows, limit_rows);
    give_back(tent_back);
    /* The attract mode's Guardian, on BG1, has a tile of steps beside its head, above the DS screen: empty on the SNES. */
    if (field && attract_room(0xdb))
        for (int i = 0; i < 32 * 32; i++) if ((get(1, i & 31, i >> 5) & 0x3FF) == 0x1B0) put(1, i & 31, i >> 5, 0);
    WsRadial radial;
    /* A layer they are drawn on that repeats into the margins goes on its own way: it is left out of the edges, the
     * others keep theirs. The Blackbird's wing (location 0x16a) has its clouds drifting on BG3 under the plane: with
     * every edge turned off, the plane ended at the DS screen's sides, clouds beside it. */
    steam_repeat = steam_bgs & 4 ? (repeat_bgs | free_bgs) & 0xE : 0;
    if (room_location() == 0x253) steam_ready = 0;
    steam_bgs &= ~(repeat_bgs & ~(room_location() == 0x18d ? 8 : 0));
    if (!(steam_bgs & 0xE) || ws_radial(&radial)) steam_ready = 0;
    /* The parked Epoch has no edges, whatever the above finds: they lie past the second Epoch, and the view's span
     * widened to them showed its wing (#119). */
    in_parked_epoch = field && ram_ptr(scroll) ? parked_epoch(scroll) : in_parked_epoch;
    if (in_parked_epoch) steam_ready = 0;
    /* The attract mode's fight with Flea: the stars drift to the view's sides, where the Steam room is black. */
    if (attract_room(0xad)) steam_ready = 0;
    /* Death Peak's snowy faces (locations 0xf4-0xf7 and 0x104, the Steam release's tileset 8): a room 14 rows tall
     * (0xf7, rows 49..62) between other parts of the mountain, which the Steam release's map leaves bare beside it
     * (0xf7: row 48 has no left side, the map ends at row 62). Zoomed out past its 224 rows, the top corners showed
     * the backdrop and row 62 went on below the room. With the Steam edges the picture is 224 rows at most, the Steam
     * release's own screen (#130). The valley below Death Peak (location 0x106) too: its room is 224 rows, and past
     * them the view showed its rows cut or repeated. These rooms only. */
    int peak = room_location();
    int cap = steam_ready && ((peak >= 0xf4 && peak <= 0xf7) || peak == 0x104 || peak == 0x106) ? 224 : 0;
    /* The Prison Towers bridge (location 0x1c): its towers' art starts 16 rows above the DS screen, crossing it and in
     * the Dragon Tank's fight alike. Zoomed out further, with the Steam edges or without, they ended in a straight cut
     * under the sky (#153). */
    if (field && peak == 0x1c) cap = SCREEN_H + 2 * 16;
    /* The attract mode's climb up Magus's castle: at the full zoom out the view crosses 33 tile rows of the BGs' 32 as
     * it moves, a line of its bottom at its top. */
    if (attract_room(0xa5)) cap = SCREEN_H + 2 * 24;
    /* Its Guardian: over those rows its brow is there again. */
    if (attract_room(0xdb)) cap = SCREEN_H + 2 * 24;
    /* Its fight on Zenan Bridge: 16 lines of sky above the DS screen, as the SNES shows; over them, another room's. */
    if (attract_room(0x87)) cap = SCREEN_H + 2 * 16;

    video_set_zoom_cap(cap);
    next_x = next_y = 0;
    next_track[0] = next_track[1] = 0;
    int lo, hi;
    short_room = 0;
    if (field && limit) {
        int at_lo = 1, at_hi = 1;
        /* Fill screen sides: only where it has nothing to show. A layer repeating into the margins (the clouds of
         * the Epoch's flight) has the rest black beyond the room all the same (video.c room_clip): there as without. */
        int fills = fill && !repeat_bgs;
        if (fills) void_beyond_ends(&at_lo, &at_hi);
        int end = room_end();
        if (end) at_lo = end < 0, at_hi = end > 0;
        /* A shake moves the view with the camera, the shift kept as at the camera's rest: taken from the camera, the
         * shift took the shake back off it at a room's end. The Ocean Palace (location 0x182) shakes the camera by a
         * pixel either way at the room's right end, which the DS screen shows; zoomed out, the view held still. */
        int sx = shake_off(0), sy = shake_off(1);
        if (ws_view_span(&lo, &hi)) next_x = view_shift(lo + sx, hi + sx, SCREEN_W, limit, at_lo, at_hi), next_track[0] = shift_tracks(lo + sx, hi + sx, SCREEN_W, limit, at_lo, at_hi);
        if (limit_rows && room_rows(&lo, &hi, &at_lo, &at_hi)) {
            /* Short only with nothing past both ends: in a cutscene the game can close the bounds round the screen
             * (Lavos's room after his fight, location 0x1a7: rows 3-14 of 0-17), the room going on past them. */
            int ends_void = at_lo && at_hi, shorter = hi - lo < SCREEN_H + 2 * limit_rows;
            /* Shorter than the view with nothing past its bottom alone: the view stops there, the rows it lacks shown
             * above, where the map goes on. Centred, Death Peak's ridge (location 0x107, 224 rows ending at the map's
             * bottom) had a strip of the green backdrop under it (#117). Not the other way round: a room from the map's
             * top has leftover tiles in the rows under its bounds (locations 0x8, 0x71), and stays centred. */
            int at_bottom = !fills && shorter && at_hi && !at_lo;
            if (!fills) at_lo = at_hi = 1;
            next_y = from_top ? sy + limit_rows : at_bottom ? hi + sy - SCREEN_H - limit_rows : view_shift(lo + sy, hi + sy, SCREEN_H, limit_rows, at_lo, at_hi);
            short_room = ends_void && shorter;
            next_track[1] = !from_top && (at_bottom || shift_tracks(lo + sy, hi + sy, SCREEN_H, limit_rows, at_lo, at_hi));
            /* A sky on its own camera whose picture starts above the DS screen by less than the rows shown above it
             * (over Magus's castle, location 0xa5: 12 lines of filler above the clouds at the scene's start): the view
             * goes down so far as the sky's top, while the room has rows below for it. Filled, the filler showed the
             * clouds repeated. */
            /* The camera's row from the frame before: the scroll in RAM is the next frame's, BG3's fine pixels this one's.
             * Walking up to Azala (location 0x12d), at the row's change they were 8 lines apart, and the view jumped 16
             * rows down for a frame. */
            static int sky_cam_row = -1, sky_cam_loc = -1, sky_need = -1, sky_room_v;
            if (sky_cam_loc != room_location()) sky_cam_row = sky_need = -1, sky_cam_loc = room_location();
            int cam_row = ram_ptr(rt_r32(SCROLL)) ? rt_r16(rt_r32(SCROLL) + 0x10) : -1, drawn_row = sky_cam_row >= 0 ? sky_cam_row : cam_row;
            sky_cam_row = cam_row;
            /* The attract mode's climb up Magus's castle ends 2 lines under the sky's top: the view that much lower for
             * all of it, tower and sky alike (bg_shift). Lowered as the top came, by the sky's half speed, the tower
             * shook and ended off the moon. */
            if (attract_room(0xa5)) {
                int down = limit_rows - 2, room = hi - SCREEN_H - limit_rows;
                next_y = down < room ? down : room, next_track[1] = next_y == room;
            } else if (sky_rows && sky_top >= 0 && ss_in_field() && cam_row >= 0) {
                int above = drawn_row * 8 + (io_get16(0x1e) & 7) - sky_top * 8; /* sky over the screen */
                int rate = rates.room ? rates.rate[3][1] : 256;
                if (above >= 0 && above < limit_rows && rate > 0) {
                    int need = ((limit_rows - above) * 256 + rate - 1) / rate, room = hi - SCREEN_H - limit_rows;
                    /* The sky's whole pixels move a pixel each two of the room's at half its rate: the view went in steps
                     * of 2 lines every other frame against the room's line a frame, and the tower shook by 2 as the view
                     * reached Azala. It goes on by the room's move while that keeps within the sky's step. */
                    int room_v = io_get16(0x1a) & 0x1FF, step = (256 + rate - 1) / rate;
                    int on = sky_need + ((sky_room_v - room_v + 256) & 511) - 256;
                    if (sky_need >= 0 && on - need <= step && need - on <= step) need = on;
                    if (need > room) need = room;
                    sky_need = need, sky_room_v = room_v;
                    if (need > next_y) next_y = need, next_track[1] = 1;
                } else sky_need = -1;
            } else sky_need = -1;
        }
    }
    /* Rooms whose picture starts below their map's top, the Steam release's view starting there: the Prison Towers
     * bridge (location 0x15b) has its tower from tile row 2, rows 0-1 empty but for the sky, and the DS screen shows
     * them on its first 16 lines. Shown, the tower ended in a straight cut under a strip of sky. The view starts at
     * the picture's top (with the rows shown above the screen, zoomed out), the DS screen's first lines above it. */
    if (field)
        for (size_t i = 0; i < sizeof top_rooms / sizeof *top_rooms; i++)
            if (room_location() == top_rooms[i].location && top_rooms[i].y + limit_rows - room_view(1) > next_y)
                next_y = top_rooms[i].y + limit_rows - room_view(1), next_track[1] = 1;
    if (held_bgs && field) next_y = view_y, next_track[1] = 0; /* a held scene: the shift stays */
    if (above_top && field && limit && limit_rows) next_y = view_y, next_track[1] = 0; /* a scene's pan above the room: the view goes with it */
    for (int a = 0; a < 2; a++) next_cam[a] = field ? room_view(a) : 0;
    set_sprite_view(field_margin, field_rows, next_x, next_y);
    /* The world map's shift is this frame's: its BGs' scroll is the camera's above. Its sprites are in the 4:3 screen's
     * coordinates, moved by all of it. */
    if (world_margin) view_x = world_dx, view_y = world_dy, view_bgs = 0xF, oam_x = oam_y = 0;
}

void ws_view_shift(int *x, int *y, int *bgs) {
    *x = view_x - view_lead[0], *y = view_y - view_lead[1], *bgs = view_bgs | held_bgs; /* the BGs' camera's */
}

/* The game moves its camera after the sprite view is set here, then places the sprites with that camera and this
 * view; they are on screen the frame after, with the BGs of that camera. So a frame's sprites have the view of two
 * frames' starts ago, the BGs that of the last one. While the shift changes (the view reaching a room's end) the
 * sprites are that much off. */
void ws_sprite_lag(int *x, int *y) {
    /* Fast forward: the game runs two of its frames to each one drawn, and the sprites are placed in the second, after
     * the view was set for this one. They have this frame's view, and the camera in RAM where the BGs show half a step
     * behind (ws_view_lead). Taken as two frames' starts ago, the room's people slid 2 px against the room while
     * walking in Trann Dome, and jumped as the walk started and stopped (#139). The field's alone: the world map's
     * sprites are moved by all its shift (oam_x 0), and taken as the field's, Lavos rising there lost it in fast
     * forward, back at the DS screen's place. */
    if (sched_speed() > 1 && !world_margin) *x = view_lead[0], *y = view_lead[1];
    else *x = oam_x - view_x, *y = oam_y - view_y;
    /* The attract mode's camera in RAM is at times this frame's: the sprites go with the BGs, not a pixel off them
     * every other frame of a pan (Robo's factory). */
    if (attract_running() && !world_margin) *x += view_lead[0], *y += view_lead[1];
}

/* The game's software HDMA (the HBlank handler, ITCM 0x01ff8580): channels of 0x28 bytes from 0x027e0068 up to
 * *(0x02057944): +0 flags (bit 0 on, bit 1 words, bit 3 no source step per line), +4 source, +8 destination,
 * +0x14 source step per line, +0x1c units, +0x20 / +0x24 first / last line. Before each line it copies the line's
 * entry to the destination. Battle effects drawn with the windows (the rays of Lightning II...) use one with
 * WIN0H/WIN1H as one word a line; the portal Magus opens in his castle one halfword channel each (WIN0H: the
 * growing disc, WIN1H: a frame with rounded corners), with BG0's scroll set line by line (the disc's ripples). */
#define HDMA_CHANNELS 0x027e0068u
#define HDMA_END GAME_ADDR(0x02057944u, 0x02057974u)

/* The table a battle effect's windows are set from (ov000 0x0210da58, r0 = the effects, the table at +0x1c90: WIN0H |
 * WIN1H << 16 by line) as built, before the game blanks its lines under the battle menu (44 from the menu's first
 * line) and under a box. Kept for the two tables the game takes turns with, so the lines under the menu at the
 * bottom are the effect's own beyond the DS screen: carried on from line 145 instead, a triple tech's pyramid had
 * its corners there thrown to the end of the view. */
static uint32_t built_at[2], built[2][SCREEN_H];
static int built_next;
/* A field scene's map zoomed (Lavos's warp after Magus's fight, location 0xac: the hall pulsing about the screen's
 * middle): each frame the game samples a 32x32 map of the room on screen into a BG's map, cell by cell along steps of
 * 8.8 fixed point, wrapping round that map. Beside the screen the Steam room edges stayed still, the hall pulsing in
 * the DS screen's columns only. The steps are kept with the map sampled and the cells written, and the margins take
 * the cell the same steps reach there: in the map where it holds it, else the room's edges at that place. */
typedef struct {
    int32_t x, y, dxc, dyc, dxr, dyr; /* the first cell's place less a step each way, the steps (x: 1/512, y: 1/256) */
    int rows;
    uint16_t src[32 * 32], out[32 * 32];
} MapZoom;
static MapZoom zoom_made[2]; /* the last two frames' */
static int zoom_next;
static uint32_t zoom_frame[2];
static MapZoom zoom_shown;   /* the one a BG shows (ws_fill_margins) */
static int zoom_bg = -1;

static uint16_t snes16(uint32_t a) { return (uint16_t)(rt_r8(a) | rt_r8(a + 1) << 8); } /* SNES-style RAM: any byte */

void rt_ws_map_zoom(CPU *cpu) {
    rt_call_wrapped(cpu, "ov011", 0x0213d5e4u);
    uint32_t base = rt_r32(0x0207b520u), out = rt_r32(0x0207b518u) + ((base + 0x1400u) & 0xFFFFu);
    int rows = rt_r16(0x021483c8u + 8);
    if (!ram_ptr(base) || !ram_ptr(base + 0xc00u + 0x7FF) || !ram_ptr(out) || rows <= 0 || rows > 32) return;
    MapZoom *z = &zoom_made[zoom_next];
    zoom_frame[zoom_next] = ws_frame, zoom_next ^= 1;
    z->dxc = (int16_t)(snes16(base + 0x1f) << 1), z->dxr = (int16_t)(snes16(base + 0x21) << 1);
    z->dyc = (int16_t)snes16(base + 0x23), z->dyr = (int16_t)snes16(base + 0x25);
    z->x = snes16(base + 0x31), z->y = snes16(base + 0x2f), z->rows = rows;
    /* The place round the map whose middle cell lies within it: the cells beyond go on from there. */
    int32_t mx = z->x + 14 * z->dxr + 17 * z->dxc, my = z->y + 14 * z->dyr + 17 * z->dyc;
    z->x -= (mx >> 14) << 14, z->y -= (my >> 13) << 13;
    for (int i = 0; i < 32 * 32; i++) z->src[i] = rt_r16(base + 0xc00u + 2u * (uint32_t)i);
    for (int i = 0; i < rows * 32; i++) z->out[i] = rt_r16(out + 2u * (uint32_t)i);
}

/* Which BG shows a zoomed map made in the last frames (its screen's cells are the ones written), and which show the
 * map it was sampled from, still (the hall blended over its zoom on BG3, on tiles of the same base). */
static int zoom_still;

static int map_holds(int bg, const uint16_t *cells, int n) {
    int same = 0;
    for (int i = 0; i < n; i++) same += get(bg, i & 31, i >> 5) == cells[i];
    return same * 8 >= n * 7;
}

static void zoom_find(void) {
    zoom_bg = -1, zoom_still = 0;
    for (int k = 0; k < 2 && zoom_bg < 0; k++) {
        if (ws_frame - zoom_frame[k] > 2 || !zoom_made[k].rows) continue;
        for (int bg = 0; bg < 4 && zoom_bg < 0; bg++)
            if ((io_get32(0) >> (8 + bg) & 1) && map_holds(bg, zoom_made[k].out, zoom_made[k].rows * 32)) zoom_bg = bg, zoom_shown = zoom_made[k];
    }
    for (int bg = 0; bg < 4 && zoom_bg >= 0; bg++)
        if (bg != zoom_bg && (io_get32(0) >> (8 + bg) & 1) && !((io_get16(0x08 + 2 * bg) ^ io_get16(0x08 + 2 * zoom_bg)) & 0x3C) &&
            map_holds(bg, zoom_shown.src, zoom_shown.rows * 32))
            zoom_still |= 1 << bg;
}

/* The Black Omen coming in (ws_omen_scene): each frame the game draws its 32 x 32 map (base + 0x1400) into BG2's column
 * by column (ov011 0x02122afc), each taken some columns off by an offset table (base + 0x43, pixels, 10 bits signed) and
 * a scroll (base + 0x3d): the SNES's offset per tile, a wave across the screen, 32 columns long. Beside the screen the
 * Omen's ends stood still (#120). The wave goes on there: the shift of each of BG2's columns is kept, from the last
 * tables seen, the one BG2's map holds (a frame or more behind the table in RAM); none, as it stands. Where
 * the game's columns come round, it takes column 32 for 0, the next row's first cell: the picture's first column is
 * drawn from its own map instead. */
#define WAVE_ROW 8 /* the first row the game draws */
typedef struct { int8_t shift[32]; } Wave; /* by BG2's column */
static Wave wave_seen[3], wave_shown;
static int wave_on;
static uint16_t wave_map[32 * 32];

static int wave_holds(const Wave *w) {
    for (int c = 0; c < 32; c++) {
        int s = (c + w->shift[c]) & 31, same = 1, next = !s; /* next: column 32, taken for 0 */
        for (int r = WAVE_ROW; r < 28; r++) {
            uint16_t cell = get(2, c, r);
            same &= cell == wave_map[r * 32 + s], next &= cell == wave_map[(r + 1) * 32];
        }
        if (!same && !next) return 0;
    }
    return 1;
}

static void wave_find(void) {
    uint32_t base = ss_in_field() ? rt_r32(GAME_ADDR(0x0207b520u, 0x0207b540u)) : 0;
    if (!ws_omen_scene() || !ram_ptr(base) || !ram_ptr(base + 0x1400u + sizeof wave_map - 1)) {
        wave_on = 0;
        return;
    }
    for (int i = 0; i < 32 * 32; i++) wave_map[i] = rt_r16(base + 0x1400u + 2u * (uint32_t)i);
    Wave now;
    int scroll = rt_r8(base + 0x3d), held = 1;
    for (int i = 0; i < 32; i++) {
        int v = snes16(base + 0x43 + 2u * (uint32_t)i) & 0x3FF;
        if (v & 0x200) v -= 0x400;
        int shift = (v + scroll) / 8 - scroll / 8;
        if (shift < -32 || shift > 32) shift = 0, held = 0; /* not a table yet */
        now.shift[(i + scroll / 8) & 31] = (int8_t)shift;
    }
    if (held && memcmp(&now, &wave_seen[0], sizeof now)) wave_seen[2] = wave_seen[1], wave_seen[1] = wave_seen[0], wave_seen[0] = now;
    if (wave_on && wave_holds(&wave_shown)) return;
    wave_on = 1;
    for (int k = 0; k < 3; k++) if (wave_holds(&wave_seen[k])) {
        wave_shown = wave_seen[k];
        return;
    }
    memset(&wave_shown, 0, sizeof wave_shown);
}

/* The attract mode's Black Omen: the Earth is room 0x6B's own map, whose rows under the DS screen come into view. The game
 * draws none of them and the demo leaves the room at once, often before fill_field_margins has: a black band. */
void ws_omen_rows(void) {
    uint32_t scroll = rt_r32(SCROLL), room = rt_r32(ROOM), tilesets = rt_r32(TILESETS);
    if (!ram_ptr(scroll) || !ram_ptr(room) || !ram_ptr(tilesets)) return;
    copy_room_rows(scroll, room);
    tent_reset(); /* nothing is given back over it */
    int c0 = rt_r16(scroll + 4), r0 = rt_r16(scroll + 8), slot = rt_r8(scroll + 0x90), row = rt_r8(scroll + 0x91);
    for (int c = 0; c < 32; c++)
        for (int r = SCREEN_H / 8; r < 32; r++) {
            int s = (slot + c) & 63, at = (row + r) & 31;
            put(3, s, at, map_entry(1, room_tile(scroll, tilesets, 1, c0 + c, r0 + r)));
        }
}

static int wave_x(int x) { return x + wave_shown.shift[(x >> 3) & 31] * 8; }

int ws_omen_kept(int x) { return !wave_on || (wave_x(x) >= 8 && wave_x(x) < SCREEN_W); }

int ws_map_source(int bg) { return zoom_still >> bg & 1 ? zoom_bg : bg; }

int ws_map_zoom(int bg, int sx, int sy, int *wx, int *wy, uint16_t *entry) {
    if (bg == 2 && wave_on) {
        *wx = wave_x(*wx);
        int c = *wx >> 3, in = c >= 0 && c < 32;
        *entry = in ? wave_map[((sy >> 3) & 31) * 32 + c] : 0; /* BG2 is at VOFS 0: the screen's row, not the edges' */
        return in ? 1 : 2;
    }
    if (bg != zoom_bg) return 0;
    const MapZoom *z = &zoom_shown;
    int c = sx >> 3, r = sy >> 3;
    int32_t x = z->x + (r + 1) * z->dxr + (c + 1) * z->dxc, y = z->y + (r + 1) * z->dyr + (c + 1) * z->dyc;
    int mc = x >> 9, mr = y >> 8; /* the map's cell reached, unwrapped */
    *wx += (mc - c) * 8, *wy += (mr - r) * 8;
    *entry = z->src[(mr & 31) * 32 + (mc & 31)];
    return mc >= 0 && mc < 32 && mr >= 0 && mr < 32 ? 1 : 2;
}

void rt_ws_window_blank(CPU *cpu) {
    uint32_t table = rt_r32(R[0] + 0x1c90);
    if (!cpu->resume_pc && ram_ptr(table) && ram_ptr(table + 4u * (SCREEN_H - 1))) {
        int k = table == built_at[0] ? 0 : table == built_at[1] ? 1 : (built_next ^= 1);
        built_at[k] = table;
        for (int y = 0; y < SCREEN_H; y++) built[k][y] = rt_r32(table + 4u * (uint32_t)y);
    }
    if (mm_battle_modern()) RT_RETURN(R[14]); /* those are seen through */
    else mm_message_unseen(cpu, "ov000", GAME_ADDR(0x0210da58u, 0x0210da78u));
}

/* The lines of table src (as ws_window_lines read them into h) blanked under the battle menu at the bottom: set
 * back as built, marked in under (1). Only while the rest of the table is as it was built. */
static void window_unblank(uint32_t src, uint32_t h[SCREEN_H], uint8_t under[SCREEN_H]) {
    enum { MENU_FIRST = SCREEN_H - 46 };
    int k = src == built_at[0] ? 0 : src == built_at[1] ? 1 : -1;
    if (k < 0 || !ws_battle_menu_bottom()) return;
    for (int y = 0; y < MENU_FIRST; y++) if (h[y] != built[k][y]) return;
    for (int y = MENU_FIRST; y < SCREEN_H; y++) if (!h[y] && built[k][y]) h[y] = built[k][y], under[y] = 1;
}

int ws_window_lines(uint32_t h[SCREEN_H], uint8_t under[SCREEN_H]) {
    memset(under, 0, SCREEN_H);
    uint32_t end = rt_r32(HDMA_END);
    if (end < HDMA_CHANNELS || end > HDMA_CHANNELS + 0x28 * 32) return 0;
    int found = 0; /* bit per window set by a halfword channel */
    for (uint32_t c = HDMA_CHANNELS; c < end; c += 0x28) {
        uint32_t flags = rt_r32(c), src = rt_r32(c + 4), dst = rt_r32(c + 8);
        if (!(flags & 1) || (flags & 8) || rt_r32(c + 0x1c) != 1 || rt_r32(c + 0x20) != 0 || rt_r32(c + 0x24) < SCREEN_H - 1 ||
            !ram_ptr(src))
            continue;
        if ((flags & 2) && dst == 0x04000040u && rt_r32(c + 0x14) == 4) {
            for (int y = 0; y < SCREEN_H; y++) h[y] = rt_r32(src + 4u * (uint32_t)y);
            window_unblank(src, h, under);
            return 1;
        }
        if (!(flags & 2) && (dst == 0x04000040u || dst == 0x04000042u) && rt_r32(c + 0x14) == 2) {
            int w = dst == 0x04000042u;
            if (!found) for (int y = 0; y < SCREEN_H; y++) h[y] = io_get16(0x40) | (uint32_t)io_get16(0x42) << 16;
            for (int y = 0; y < SCREEN_H; y++) h[y] = (h[y] & (0xFFFF0000u >> 16 * w)) | rt_r16(src + 2u * (uint32_t)y) << 16 * w;
            found |= 1 << w;
        }
    }
    return found != 0;
}

static uint32_t hdma_entry(uint32_t c, int line, uint32_t *halves);

/* BG bg's BGxCNT as the HDMA writes it for line `line`, else 0x10000 (it keeps the register). */
static uint32_t hdma_cnt(uint32_t end, int bg, int line) {
    for (uint32_t c = HDMA_CHANNELS; c < end; c += 0x28) {
        uint32_t halves, from = hdma_entry(c, line, &halves), dst = rt_r32(c + 8);
        for (uint32_t i = 0; from && i < halves; i++) {
            if (dst + 2 * i == 0x04000008u + 2u * (uint32_t)bg) return rt_r16(from + 2 * i);
        }
    }
    return 0x10000;
}

/* The BGs (bit per BG) whose scroll the HDMA changes line by line: an effect's picture (the ripples in Magus's
 * portal), not a room layer. Battles set BG1-BG3's scroll through the HDMA too, the same on every line: taken for an
 * effect's, the room's layers were stretched with its band and the battle seemed to zoom in (Frog's Water). Only
 * lines on the same map count: a text box's lines switch BG0/BG1 to the box's maps, with their own scroll, through
 * the HDMA (the Blackbird's cell), and the room's BG0 beyond its ends was taken for an effect's and shown. */
int ws_hdma_bgs(void) {
    uint32_t end = rt_r32(HDMA_END);
    if (end < HDMA_CHANNELS || end > HDMA_CHANNELS + 0x28 * 32) return 0;
    int bgs = 0;
    for (uint32_t c = HDMA_CHANNELS; c < end; c += 0x28) {
        uint32_t flags = rt_r32(c), dst = rt_r32(c + 8), src = rt_r32(c + 4), step = rt_r32(c + 0x14);
        if ((flags & 9) != 1 || !step || dst < 0x04000010u || dst >= 0x04000020u || !ram_ptr(src)) continue;
        uint32_t first = rt_r32(c + 0x20), last = rt_r32(c + 0x24), v = rt_r32(src);
        int bg = (int)((dst - 0x04000010u) >> 2);
        uint32_t map = hdma_cnt(end, bg, (int)first);
        for (uint32_t y = first + 1; y <= last && y < SCREEN_H; y++) {
            if (hdma_cnt(end, bg, (int)y) != map) continue;
            if (rt_r32(src + step * (y - first)) != v) {
                bgs |= 1 << bg;
                break;
            }
        }
    }
    return bgs;
}

/* ov003's flag for its menu's place: 1 at the bottom, 0 at the top (found by toggling it with Y, the menu's sprites
 * moving from line 146 to line 2 with it). */
#define BATTLE_MENU_BOTTOM 0x021de0ecu
int ws_battle_menu_bottom(void) { return rt_overlay_resident(3) && rt_r8(BATTLE_MENU_BOTTOM) == 1; }

/* 1 when the game's software HDMA draws something of its own line by line besides the windows: a BG's scroll
 * (ws_hdma_bgs), or another register or palette entry that changes from line to line (Rainbow Storm's stars,
 * coloured line by line). Luminaire's orb is WIN0 alone over the room, the BGs' scroll the same on every line. */
int ws_hdma_effect(void) {
    uint32_t end = rt_r32(HDMA_END);
    if (end < HDMA_CHANNELS || end > HDMA_CHANNELS + 0x28 * 32) return 0;
    for (uint32_t c = HDMA_CHANNELS; c < end; c += 0x28) {
        uint32_t flags = rt_r32(c), dst = rt_r32(c + 8), src = rt_r32(c + 4), step = rt_r32(c + 0x14);
        uint32_t halves = rt_r32(c + 0x1c) * (flags & 2 ? 2 : 1);
        if ((flags & 9) != 1 || !step || !ram_ptr(src) || !halves || halves > WS_HDMA_UNITS) continue;
        /* Nor a switch of BGs' maps (BGxCNT) alone: the text box's lines, its BG0/BG1 on the box's maps (MOTHER's room:
         * her light, WIN0 from the monitors down to her, stretched over the picture as an effect
         * once the box opened at the top, came down from her to the bottom). */
        if ((dst >= 0x04000010u && dst < 0x04000020u) || (dst >= 0x04000040u && dst + 2 * halves <= 0x04000044u) ||
            (dst >= 0x04000008u && dst + 2 * halves <= 0x04000010u)) continue;
        uint32_t first = rt_r32(c + 0x20), last = rt_r32(c + 0x24);
        for (uint32_t y = first + 1; y <= last && y < SCREEN_H; y++) {
            for (uint32_t k = 0; k < halves; k++) {
            }
        }
    }
    return 0;
}

/* Channel c's entry for line `line`, when it writes one (halves: its halfwords): its address, else 0. */
static uint32_t hdma_entry(uint32_t c, int line, uint32_t *halves) {
    uint32_t flags = rt_r32(c), src = rt_r32(c + 4), dst = rt_r32(c + 8), first = rt_r32(c + 0x20);
    *halves = rt_r32(c + 0x1c) * (flags & 2 ? 2 : 1);
    if (!(flags & 1) || !ram_ptr(src) || dst >> 24 < 4 || dst >> 24 > 5 || !*halves || *halves > WS_HDMA_UNITS ||
        (uint32_t)line < first || (uint32_t)line > rt_r32(c + 0x24))
        return 0;
    return flags & 8 ? src : src + rt_r32(c + 0x14) * ((uint32_t)line - first);
}

int ws_hdma_period(int top, int bottom, const uint8_t *skip) {
    uint32_t end = rt_r32(HDMA_END);
    if (end < HDMA_CHANNELS || end > HDMA_CHANNELS + 0x28 * WS_HDMA_MAX) return 0;
    for (int p = 1; bottom - top + 1 - p >= WS_PERIOD_LINES; p++) {
        int ok = 1, lines = 0;
        for (int y = top; y + p <= bottom; y++) lines += !skip || !(skip[y] | skip[y + p]);
        if (lines < WS_PERIOD_LINES) continue;
        for (uint32_t c = HDMA_CHANNELS; c < end && ok; c += 0x28) {
            uint32_t halves, halves2;
            if ((rt_r32(c + 8) & ~2u) == 0x04000040u || !hdma_entry(c, top, &halves) || !hdma_entry(c, bottom, &halves2)) continue;
            for (int y = top; ok && y + p <= bottom; y++) {
                if (skip && (skip[y] | skip[y + p])) continue;
                uint32_t a = hdma_entry(c, y, &halves), b = hdma_entry(c, y + p, &halves);
                for (uint32_t i = 0; ok && i < halves; i++) ok = rt_r16(a + 2 * i) == rt_r16(b + 2 * i);
            }
        }
        if (ok) return p;
    }
    return 0;
}

void ws_hdma_line(int line, WsHdmaSaved *saved) {
    saved->n = 0;
    uint32_t end = rt_r32(HDMA_END);
    if (end < HDMA_CHANNELS || end > HDMA_CHANNELS + 0x28 * WS_HDMA_MAX) return;
    for (uint32_t c = HDMA_CHANNELS; c < end; c += 0x28) {
        uint32_t halves, from = hdma_entry(c, line, &halves), dst = rt_r32(c + 8);
        if (!from) continue;
        WsHdmaWrite *w = &saved->w[saved->n++];
        w->dst = dst, w->halves = (int)halves;
        for (uint32_t i = 0; i < halves; i++) {
            w->old[i] = (uint16_t)rt_r16(dst + 2 * i);
            rt_w16(dst + 2 * i, rt_r16(from + 2 * i));
        }
    }
}

void ws_hdma_restore(const WsHdmaSaved *saved) {
    for (int k = saved->n - 1; k >= 0; k--) {
        const WsHdmaWrite *w = &saved->w[k];
        for (int i = 0; i < w->halves; i++) rt_w16(w->dst + 2 * (uint32_t)i, w->old[i]);
    }
}
