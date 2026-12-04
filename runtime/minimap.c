/* The Minimap setting without its background: which pixels of the bottom screen's map panel are the map.
 *
 * The bottom screen's map has the parchment baked in: BG3 is the room's or era's picture (menu/bg/minimap_NNN_*,
 * minimap_W-*), parchment included, under BG1, the plain parchment (minimap_000) with holes where the map has been
 * explored, under the sprites (the player's marker). So the parchment is whatever BG1 shows, and whatever BG3 shows
 * in the plain parchment's colour at that place. Those are the map's own colours for the rooms, whose palette is
 * minimap_001's; the world maps' pictures were quantized to their own palette (minimap_W, in another row), so each
 * colour of the plain parchment is matched to the nearest one of the row BG3 is drawn with.
 *
 * A land's colour matches the parchment here and there, which would leave holes in it and specks around it. So only
 * parchment reached from the panel's edge goes, and small pieces of map on their own go too. */
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "gfx_rom.h"
#include "minimap.h"
#include "rt.h"
#include "single_screen.h"

#define PLAIN_NSC "menu/bg/minimap_000_nsc.bin"
#define PLAIN_NCG "menu/bg/minimap_000_ncg.bin"
#define PLAIN_NCL "menu/bg/minimap_001_ncl.bin"
#define COLORS 16
#define MIN_PIECE 8 /* smaller pieces of map, in pixels, are specks */
#define SHADE_NEAR 12 /* parchment shaded a step off its plain colour is still parchment */
enum { LAYER_BG1 = 1, LAYER_BG3 = 3, LAYER_OBJ = 4, LAYER_BACKDROP = 5 };

static uint8_t plain[SCREEN_H][SCREEN_W]; /* the plain parchment, as palette indexes */
static uint16_t plain_colors[COLORS];
static int plain_state; /* 0: not loaded yet, 1: loaded, -1: failed */

static int load_plain(void) {
    if (!gfx_find(PLAIN_NSC)) gfx_list_files(); /* not listed yet: no graphics mods */
    const GfxFile *fs = gfx_find(PLAIN_NSC), *fg = gfx_find(PLAIN_NCG), *fp = gfx_find(PLAIN_NCL);
    uint32_t at, count;
    if (!fs || !fg || !fp || !gfx_palette_colors(fp, &at, &count) || count < COLORS) return 0;
    for (int i = 0; i < COLORS; i++) plain_colors[i] = (uint16_t)(gfx_le16(rt_rom.data + at + (uint32_t)i * 2) & 0x7FFF);
    GfxBlob bs = gfx_open(fs), bg = gfx_open(fg);
    GfxTiles t;
    GfxLayout l = {0};
    int ok = gfx_read_tiles(&bg, &t) && gfx_screen_layout(&bs, t.bpp8, &l) && l.w == SCREEN_W && l.h == SCREEN_H;
    if (ok) gfx_draw(&l, &t, &plain[0][0]);
    free(l.tiles);
    gfx_close(&bs);
    gfx_close(&bg);
    return ok;
}

static int color_distance(uint16_t a, uint16_t b) {
    int dr = (a & 31) - (b & 31), dg = (a >> 5 & 31) - (b >> 5 & 31), db = (a >> 10 & 31) - (b >> 10 & 31);
    return dr * dr + dg * dg + db * db;
}

/* Flood of the pixels equal to `from` through 8 neighbours from (x0, y0), set to `to`; returns how many. sides: through
 * the 4 at the sides only (the parchment from the edge: a map drawn as 1-pixel outlines, a room's, steps diagonally,
 * and through 8 it slipped between the steps into the map's inside, the same parchment colour). */
static int flood(uint8_t *px, int x0, int y0, uint8_t from, uint8_t to, int16_t *stack, int sides) {
    int n = 0, count = 0;
    px[y0 * SS_MAP_W + x0] = to;
    stack[n++] = (int16_t)x0, stack[n++] = (int16_t)y0;
    while (n) {
        int y = stack[--n], x = stack[--n];
        count++;
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                int nx = x + dx, ny = y + dy;
                if (sides && dx && dy) continue;
                if (nx < 0 || ny < 0 || nx >= SS_MAP_W || ny >= SS_MAP_H || px[ny * SS_MAP_W + nx] != from) continue;
                px[ny * SS_MAP_W + nx] = to;
                stack[n++] = (int16_t)nx, stack[n++] = (int16_t)ny;
            }
        }
    }
    return count;
}

/* The palette row BG3 is drawn with: the one holding most of a sample of its pixels. */
static const uint16_t *bg3_row(const VideoBottomTop *top) {
    enum { STEP = 12 };
    int best_row = 0, best = -1;
    for (int r = 0; r < 256 / COLORS; r++) {
        const uint16_t *row = &top->palette[r * COLORS];
        int found = 0;
        for (int y = SS_MAP_Y; y < SS_MAP_Y + SS_MAP_H; y += STEP) {
            for (int x = SS_MAP_X; x < SS_MAP_X + SS_MAP_W; x += STEP) {
                if (top->layer[y][x] != LAYER_BG3) continue;
                for (int k = 1; k < COLORS; k++) {
                    if (row[k] == top->color[y][x]) {
                        found++;
                        break;
                    }
                }
            }
        }
        if (found > best) best = found, best_row = r;
    }
    return &top->palette[best_row * COLORS];
}

/* A map drawn as outlines, a room's: its paths are the parchment the outline walls in, and what lies outside them,
 * shaded or not, can't be walked to. The outline is open where the paths leave the room, so each loose end is joined
 * to the nearest other one first. Returns 0, keep[] untouched, when the outline walls in mostly map, not parchment:
 * a world map's coasts. */
static int outline_cutout(const VideoBottomTop *top, uint16_t line_color, uint8_t *keep, int16_t *stack) {
    enum { OPEN, WALL, OUT, MAX_ENDS = 64, GAP_MAX = 40, MIN_INSIDE = 200 };
    static uint8_t grid[SS_MAP_W * SS_MAP_H];
    int16_t ends[MAX_ENDS][2];
    int n_ends = 0;
    for (int y = 0; y < SS_MAP_H; y++)
        for (int x = 0; x < SS_MAP_W; x++)
            grid[y * SS_MAP_W + x] = top->under_color[SS_MAP_Y + y][SS_MAP_X + x] == line_color ? WALL : OPEN;
    for (int y = 0; y < SS_MAP_H; y++) {
        for (int x = 0; x < SS_MAP_W; x++) {
            if (grid[y * SS_MAP_W + x] != WALL) continue;
            int around = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx, ny = y + dy;
                    around += (dx || dy) && nx >= 0 && ny >= 0 && nx < SS_MAP_W && ny < SS_MAP_H &&
                              grid[ny * SS_MAP_W + nx] == WALL;
                }
            if (around <= 1 && n_ends < MAX_ENDS) ends[n_ends][0] = (int16_t)x, ends[n_ends++][1] = (int16_t)y;
        }
    }
    for (int i = 0; i < n_ends; i++) {
        int best = GAP_MAX * GAP_MAX + 1, to = -1;
        for (int j = 0; j < n_ends; j++) {
            int dx = ends[j][0] - ends[i][0], dy = ends[j][1] - ends[i][1];
            if (j != i && dx * dx + dy * dy < best) best = dx * dx + dy * dy, to = j;
        }
        if (to < 0) continue;
        int x0 = ends[i][0], y0 = ends[i][1], dx = ends[to][0] - x0, dy = ends[to][1] - y0;
        int steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
        for (int t = 0; t <= steps; t++) /* steps of one pixel, sides or diagonal: the sides-only flood can't cross */
            grid[(y0 + (int)floorf((float)dy * t / steps + 0.5f)) * SS_MAP_W + x0 + (int)floorf((float)dx * t / steps + 0.5f)] =
                WALL;
    }
    for (int x = 0; x < SS_MAP_W; x++) {
        if (grid[x] == OPEN) flood(grid, x, 0, OPEN, OUT, stack, 1);
        if (grid[(SS_MAP_H - 1) * SS_MAP_W + x] == OPEN) flood(grid, x, SS_MAP_H - 1, OPEN, OUT, stack, 1);
    }
    for (int y = 0; y < SS_MAP_H; y++) {
        if (grid[y * SS_MAP_W] == OPEN) flood(grid, 0, y, OPEN, OUT, stack, 1);
        if (grid[y * SS_MAP_W + SS_MAP_W - 1] == OPEN) flood(grid, SS_MAP_W - 1, y, OPEN, OUT, stack, 1);
    }
    int inside = 0, parchment = 0;
    for (int i = 0; i < SS_MAP_W * SS_MAP_H; i++)
        if (grid[i] == OPEN) inside++, parchment += keep[i] == 0; /* keep[] still holds parchment (0) or map */
    if (inside < MIN_INSIDE || parchment * 2 < inside) return 0;
    for (int i = 0; i < SS_MAP_W * SS_MAP_H; i++)
        keep[i] = grid[i] != OUT || top->layer[SS_MAP_Y + i / SS_MAP_W][SS_MAP_X + i % SS_MAP_W] == LAYER_OBJ;
    return 1;
}

int minimap_cutout(const VideoBottomTop *top, uint8_t *keep) {
    enum { PARCHMENT, MAP, OUTSIDE, MAP_SEEN };
    static int16_t stack[SS_MAP_W * SS_MAP_H * 2];
    if (!plain_state) plain_state = load_plain() ? 1 : -1;
    if (plain_state < 0) return 0;
    uint16_t shown[COLORS]; /* each colour of the plain parchment in the palette in use */
    const uint16_t *row = bg3_row(top);
    for (int i = 0; i < COLORS; i++) {
        int best = INT_MAX;
        for (int k = 1; k < COLORS; k++) {
            int d = color_distance(plain_colors[i], row[k]);
            if (d < best) best = d, shown[i] = row[k];
        }
    }
    for (int y = 0; y < SS_MAP_H; y++) {
        for (int x = 0; x < SS_MAP_W; x++) {
            /* A sprite (the player's marker, a place's dot) by what is under it: on the coast it would cut the
             * parchment it covers off the edge, or join parchment walled in to it, as it passed. */
            int sx = SS_MAP_X + x, sy = SS_MAP_Y + y, layer = top->under_layer[sy][sx], is_map = layer != LAYER_BG1 && layer != LAYER_BACKDROP;
            if (layer == LAYER_BG3) { /* BG3's maps are one screen each, a room's second one at row 256 of the BG */
                int py = (sy + top->bg3_vofs) & 511, px = (sx + top->bg3_hofs) & 255;
                py = py >= 256 ? py - 256 : py;
                int parchment = py < SCREEN_H && plain[py][px] &&
                    color_distance(top->under_color[sy][sx], shown[plain[py][px] & 15]) <= SHADE_NEAR;
                is_map = !parchment;
            }
            keep[y * SS_MAP_W + x] = is_map ? MAP : PARCHMENT;
        }
    }
    uint16_t line_color = row[1]; /* the outline: the parchment palette's lightest colour */
    for (int k = 2; k < COLORS; k++)
        if ((row[k] & 31) + (row[k] >> 5 & 31) + (row[k] >> 10 & 31) >
            (line_color & 31) + (line_color >> 5 & 31) + (line_color >> 10 & 31))
            line_color = row[k];
    if (outline_cutout(top, line_color, keep, stack)) return 1;
    for (int x = 0; x < SS_MAP_W; x++) {
        if (keep[x] == PARCHMENT) flood(keep, x, 0, PARCHMENT, OUTSIDE, stack, 1);
        if (keep[(SS_MAP_H - 1) * SS_MAP_W + x] == PARCHMENT) flood(keep, x, SS_MAP_H - 1, PARCHMENT, OUTSIDE, stack, 1);
    }
    for (int y = 0; y < SS_MAP_H; y++) {
        if (keep[y * SS_MAP_W] == PARCHMENT) flood(keep, 0, y, PARCHMENT, OUTSIDE, stack, 1);
        if (keep[y * SS_MAP_W + SS_MAP_W - 1] == PARCHMENT) flood(keep, SS_MAP_W - 1, y, PARCHMENT, OUTSIDE, stack, 1);
    }
    /* What is left of the parchment is enclosed by the map: it counts as map, for the pieces too. */
    for (int i = 0; i < SS_MAP_W * SS_MAP_H; i++) keep[i] = keep[i] == PARCHMENT ? MAP : keep[i];
    for (int y = 0; y < SS_MAP_H; y++) {
        for (int x = 0; x < SS_MAP_W; x++) {
            if (keep[y * SS_MAP_W + x] != MAP) continue;
            if (flood(keep, x, y, MAP, MAP_SEEN, stack, 0) < MIN_PIECE) flood(keep, x, y, MAP_SEEN, OUTSIDE, stack, 0);
            else flood(keep, x, y, MAP_SEEN, OUTSIDE + 2, stack, 0); /* a kept piece, done with */
        }
    }
    for (int i = 0; i < SS_MAP_W * SS_MAP_H; i++)
        keep[i] = keep[i] != OUTSIDE || top->layer[SS_MAP_Y + i / SS_MAP_W][SS_MAP_X + i % SS_MAP_W] == LAYER_OBJ;
    return 1;
}
