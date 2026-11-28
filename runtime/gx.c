/* The 3D engine (GBATEK "DS 3D"), as far as the game uses it: geometry commands from the GX FIFO (packed, at
 * 0x04000400) and the command ports (0x04000440-0x040005FF), polygons transformed by the position and projection
 * matrices, rasterized at SWAP_BUFFERS into the 3D layer that engine A shows as BG0 in 3D mode (video.c).
 *
 * The game draws little in 3D: the age selector's needle on the ring of ages, one white translucent triangle a
 * frame through an orthographic projection to screen pixels. Drawn: untextured polygons (triangles, quads and
 * their strips), Gouraud colour (the vertex colour; lighting is not computed), translucency (blended into what the
 * layer already holds; opaque ones first, then the translucent ones in the order sent), depth (less, or equal with
 * the attribute's bit 14), front and back culling, wireframe (alpha 0: the edges). Not drawn: textures (logged
 * once), fog, edge marking, anti-aliasing, toon and highlight shading, shadow polygons.
 *
 * The game thread runs the commands and rasterizes; the layer a SWAP_BUFFERS made is shown from the next frame
 * (gx_frame_start, at line 0). */
#include <SDL3/SDL.h>
#include <string.h>

#include "gx.h"
#include "rt.h"

#define W 256
#define H 192
#define MAX_POLYS 2048
#define MAX_VERTS (MAX_POLYS * 4)

typedef struct Mat { float m[16]; } Mat; /* row-major; a vertex is a row vector: v' = v * M */

typedef struct Vert { float x, y, z, w; uint8_t r, g, b; } Vert; /* clip coordinates and colour (0-31) */
typedef struct Poly { int first, n; uint32_t attr; int translucent; } Poly;

static Mat proj, pos, proj_stack, pos_stack[32];
static int mode, pos_sp;
static Vert verts[MAX_VERTS];
static Poly polys[MAX_POLYS];
static int nverts, npolys;
static int prim = -1, prim_count;     /* BEGIN_VTXS type (-1: none), vertices of it so far */
static uint32_t attr_next, attr_cur, tex_param;
static uint8_t col[3] = {31, 31, 31};
static int16_t last_v[3];
static uint8_t vp[4] = {0, 0, 255, 191}; /* viewport x1, y1, x2, y2 (y from the bottom) */
static int tex_logged;

/* The 3D layer: 0 none, else bit 31 set, colour bits 0-14, alpha (0-31) bits 16-20. The game reads `shown`. */
static uint32_t layers[2][H][W];
static int shown, swap_pending;
static float depth[H][W];

/* The command being assembled: from the packed FIFO or a port. */
static const uint8_t params[256] = {
    [0x10] = 1, [0x12] = 1, [0x13] = 1, [0x14] = 1, [0x16] = 16, [0x17] = 12, [0x18] = 16, [0x19] = 12, [0x1A] = 9,
    [0x1B] = 3, [0x1C] = 3, [0x20] = 1, [0x21] = 1, [0x22] = 1, [0x23] = 2, [0x24] = 1, [0x25] = 1, [0x26] = 1,
    [0x27] = 1, [0x28] = 1, [0x29] = 1, [0x2A] = 1, [0x2B] = 1, [0x30] = 1, [0x31] = 1, [0x32] = 1, [0x33] = 1,
    [0x34] = 32, [0x40] = 1, [0x50] = 1, [0x60] = 1, [0x70] = 3, [0x71] = 2, [0x72] = 1,
};
static uint8_t fifo_cmds[4];
static int fifo_ncmds, fifo_at, fifo_got;
static uint32_t fifo_args[32];
static int port_cmd = -1, port_got;
static uint32_t port_args[32];

static float fx(uint32_t v) { return (float)(int32_t)v / 4096.0f; }

static Mat identity(void) {
    Mat r = {{0}};
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1;
    return r;
}

static Mat mul(const Mat *a, const Mat *b) {
    Mat r;
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a->m[i * 4 + k] * b->m[k * 4 + j];
            r.m[i * 4 + j] = s;
        }
    }
    return r;
}

/* The current matrix (MTX_MODE 0 projection, else position; the vector and texture matrices are not kept) times n:
 * the new matrix goes first (cur = n * cur). */
static void apply(const Mat *n) {
    if (mode == 3) return;
    Mat *c = mode == 0 ? &proj : &pos;
    *c = mul(n, c);
}

static void load(const Mat *n) {
    if (mode == 0) proj = *n;
    else if (mode != 3) pos = *n;
}

static Vert pend[4]; /* the primitive's vertices not yet in a polygon (strips: the last ones) */

static void emit_poly(const Vert *v, int n) {
    if (npolys >= MAX_POLYS || nverts + n > MAX_VERTS) return;
    memcpy(&verts[nverts], v, (size_t)n * sizeof *v);
    int alpha = (attr_cur >> 16) & 31;
    polys[npolys++] = (Poly){nverts, n, attr_cur, alpha > 0 && alpha < 31};
    nverts += n;
}

static void vertex(int16_t x, int16_t y, int16_t z) {
    last_v[0] = x, last_v[1] = y, last_v[2] = z;
    if (prim < 0) return;
    float v[4] = {x / 4096.0f, y / 4096.0f, z / 4096.0f, 1}, p[4], c[4];
    for (int j = 0; j < 4; j++) p[j] = v[0] * pos.m[j] + v[1] * pos.m[4 + j] + v[2] * pos.m[8 + j] + v[3] * pos.m[12 + j];
    for (int j = 0; j < 4; j++) c[j] = p[0] * proj.m[j] + p[1] * proj.m[4 + j] + p[2] * proj.m[8 + j] + p[3] * proj.m[12 + j];
    Vert nv = {c[0], c[1], c[2], c[3], col[0], col[1], col[2]};
    int k = prim_count++;
    switch (prim) {
    case 0: /* triangles */
    case 1: /* quads */
        pend[k % (prim + 3)] = nv;
        if (k % (prim + 3) == prim + 2) emit_poly(pend, prim + 3);
        break;
    case 2: /* triangle strip: v(n), v(n+1), v(n+2), every other one turned round to keep its facing */
        if (k >= 2) {
            Vert t[3] = {pend[(k - 2) & 1 ? 1 : 0], pend[(k - 2) & 1 ? 0 : 1], nv};
            emit_poly(t, 3);
            pend[0] = pend[1];
        }
        pend[k >= 2 ? 1 : k] = nv;
        break;
    case 3: /* quad strip: each new pair makes a quad with the pair before it (v0 v1 v3 v2) */
        pend[k >= 2 ? 2 + (k & 1) : k] = nv;
        if (k >= 3 && (k & 1)) {
            Vert q[4] = {pend[0], pend[1], pend[3], pend[2]};
            emit_poly(q, 4);
            pend[0] = pend[2], pend[1] = pend[3];
        }
        break;
    }
}

static int16_t s10(uint32_t v, int shift) { return (int16_t)((int32_t)(v << (32 - 10 - shift)) >> (32 - 10)); }

static void run(int cmd, const uint32_t *a) {
    Mat n;
    switch (cmd) {
    case 0x10: mode = a[0] & 3; break;
    case 0x11: /* MTX_PUSH */
        if (mode == 0) proj_stack = proj;
        else if (mode != 3) pos_stack[pos_sp & 31] = pos, pos_sp = (pos_sp + 1) & 63;
        break;
    case 0x12: { /* MTX_POP: n (6-bit signed) */
        int k = (int)((int32_t)(a[0] << 26) >> 26);
        if (mode == 0) proj = proj_stack;
        else if (mode != 3) pos_sp = (pos_sp - k) & 63, pos = pos_stack[pos_sp & 31];
        break;
    }
    case 0x13: if (mode == 0) proj_stack = proj; else if (mode != 3) pos_stack[a[0] & 31] = pos; break;
    case 0x14: if (mode == 0) proj = proj_stack; else if (mode != 3) pos = pos_stack[a[0] & 31]; break;
    case 0x15: n = identity(), load(&n); break;
    case 0x16: case 0x18: /* 4x4 */
        for (int i = 0; i < 16; i++) n.m[i] = fx(a[i]);
        if (cmd == 0x16) load(&n); else apply(&n);
        break;
    case 0x17: case 0x19: /* 4x3 */
        n = identity();
        for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) n.m[i * 4 + j] = fx(a[i * 3 + j]);
        if (cmd == 0x17) load(&n); else apply(&n);
        break;
    case 0x1A: /* 3x3 */
        n = identity();
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) n.m[i * 4 + j] = fx(a[i * 3 + j]);
        apply(&n);
        break;
    case 0x1B: n = identity(), n.m[0] = fx(a[0]), n.m[5] = fx(a[1]), n.m[10] = fx(a[2]), apply(&n); break;
    case 0x1C: n = identity(), n.m[12] = fx(a[0]), n.m[13] = fx(a[1]), n.m[14] = fx(a[2]), apply(&n); break;
    case 0x20: col[0] = a[0] & 31, col[1] = (a[0] >> 5) & 31, col[2] = (a[0] >> 10) & 31; break;
    case 0x23: vertex((int16_t)a[0], (int16_t)(a[0] >> 16), (int16_t)a[1]); break;
    case 0x24: vertex((int16_t)(s10(a[0], 0) << 6), (int16_t)(s10(a[0], 10) << 6), (int16_t)(s10(a[0], 20) << 6)); break;
    case 0x25: vertex((int16_t)a[0], (int16_t)(a[0] >> 16), last_v[2]); break;
    case 0x26: vertex((int16_t)a[0], last_v[1], (int16_t)(a[0] >> 16)); break;
    case 0x27: vertex(last_v[0], (int16_t)a[0], (int16_t)(a[0] >> 16)); break;
    case 0x28: vertex((int16_t)(last_v[0] + s10(a[0], 0)), (int16_t)(last_v[1] + s10(a[0], 10)), (int16_t)(last_v[2] + s10(a[0], 20))); break;
    case 0x29: attr_next = a[0]; break;
    case 0x2A: tex_param = a[0]; break;
    case 0x40: /* BEGIN_VTXS */
        prim = a[0] & 3, prim_count = 0, attr_cur = attr_next;
        if (((tex_param >> 26) & 7) && !tex_logged) tex_logged = 1, rt_log("gx: textured polygons are not drawn");
        break;
    case 0x41: prim = -1; break;
    case 0x50: gx_swap(a[0]); break;
    case 0x60: vp[0] = (uint8_t)a[0], vp[1] = (uint8_t)(a[0] >> 8), vp[2] = (uint8_t)(a[0] >> 16), vp[3] = (uint8_t)(a[0] >> 24); break;
    default: break; /* lighting, texture coordinates, tests: nothing to draw */
    }
}

/* ---- rasterizing ---- */

typedef struct SV { float x, y, z, r, g, b; } SV; /* screen x, y (pixels, y down), depth, colour */

static int to_screen(const Vert *v, SV *s) {
    if (v->w <= 0) return 0; /* behind the eye: the polygon is dropped (no clipping against the near plane) */
    float vw = (float)(vp[2] - vp[0] + 1), vh = (float)(vp[3] - vp[1] + 1);
    s->x = (v->x / v->w + 1) * vw / 2 + vp[0];
    s->y = H - ((v->y / v->w + 1) * vh / 2 + vp[1]);
    s->z = v->z / v->w, s->r = v->r, s->g = v->g, s->b = v->b;
    return 1;
}

static void plot(int x, int y, float z, int r, int g, int b, int alpha, const Poly *p, uint32_t (*layer)[W]) {
    if (x < 0 || x >= W || y < 0 || y >= H) return;
    int equal = (p->attr >> 14) & 1;
    if (equal ? z > depth[y][x] + 1e-4f : z >= depth[y][x]) return;
    uint32_t dst = layer[y][x];
    int da = dst ? (dst >> 16) & 31 : 0;
    if (alpha < 31 && da) { /* blended with what is there; with nothing there, the polygon's own colour */
        int dr = dst & 31, dg = (dst >> 5) & 31, db = (dst >> 10) & 31;
        r = (r * (alpha + 1) + dr * (31 - alpha)) / 32;
        g = (g * (alpha + 1) + dg * (31 - alpha)) / 32;
        b = (b * (alpha + 1) + db * (31 - alpha)) / 32;
        alpha = SDL_max(alpha, da);
    }
    layer[y][x] = 0x80000000u | (uint32_t)alpha << 16 | (uint32_t)(b << 10 | g << 5 | r);
    if (!p->translucent || (p->attr >> 11) & 1) depth[y][x] = z;
}

static void triangle(const SV *a, const SV *b, const SV *c, int alpha, const Poly *p, uint32_t (*layer)[W]) {
    float area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
    if (SDL_fabsf(area) < 1e-6f) return;
    int x0 = SDL_max(0, (int)SDL_floorf(SDL_min(a->x, SDL_min(b->x, c->x))));
    int x1 = SDL_min(W - 1, (int)SDL_ceilf(SDL_max(a->x, SDL_max(b->x, c->x))));
    int y0 = SDL_max(0, (int)SDL_floorf(SDL_min(a->y, SDL_min(b->y, c->y))));
    int y1 = SDL_min(H - 1, (int)SDL_ceilf(SDL_max(a->y, SDL_max(b->y, c->y))));
    for (int y = y0; y <= y1; y++) {
        float py = y + 0.5f;
        for (int x = x0; x <= x1; x++) {
            float px = x + 0.5f;
            float w0 = ((b->x - px) * (c->y - py) - (b->y - py) * (c->x - px)) / area;
            float w1 = ((c->x - px) * (a->y - py) - (c->y - py) * (a->x - px)) / area;
            float w2 = 1 - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            plot(x, y, w0 * a->z + w1 * b->z + w2 * c->z, (int)(w0 * a->r + w1 * b->r + w2 * c->r + 0.5f),
                 (int)(w0 * a->g + w1 * b->g + w2 * c->g + 0.5f), (int)(w0 * a->b + w1 * b->b + w2 * c->b + 0.5f), alpha,
                 p, layer);
        }
    }
}

static void edge(const SV *a, const SV *b, const Poly *p, uint32_t (*layer)[W]) {
    int n = (int)SDL_ceilf(SDL_max(SDL_fabsf(b->x - a->x), SDL_fabsf(b->y - a->y))) + 1;
    for (int i = 0; i <= n; i++) {
        float t = (float)i / (float)n;
        plot((int)(a->x + (b->x - a->x) * t), (int)(a->y + (b->y - a->y) * t), a->z + (b->z - a->z) * t,
             (int)(a->r + (b->r - a->r) * t + 0.5f), (int)(a->g + (b->g - a->g) * t + 0.5f),
             (int)(a->b + (b->b - a->b) * t + 0.5f), 31, p, layer);
    }
}

static void draw_poly(const Poly *p, uint32_t (*layer)[W]) {
    SV s[4];
    for (int i = 0; i < p->n; i++) if (!to_screen(&verts[p->first + i], &s[i])) return;
    float area = 0; /* > 0: clockwise on screen (y down), the front */
    for (int i = 0; i < p->n; i++) {
        const SV *a = &s[i], *b = &s[(i + 1) % p->n];
        area += a->x * b->y - b->x * a->y;
    }
    int front = area > 0;
    if (!((p->attr >> (front ? 7 : 6)) & 1)) return; /* bit 6: back faces drawn, bit 7: front faces */
    int alpha = (p->attr >> 16) & 31;
    if (!alpha) { /* wireframe */
        for (int i = 0; i < p->n; i++) edge(&s[i], &s[(i + 1) % p->n], p, layer);
        return;
    }
    for (int i = 1; i + 1 < p->n; i++) triangle(&s[0], &s[i], &s[i + 1], alpha, p, layer);
}

void gx_swap(uint32_t param) {
    (void)param;
    int back = !shown;
    uint32_t clear = io_get32(0x350);
    int clear_alpha = (clear >> 16) & 31;
    uint32_t fill = clear_alpha ? 0x80000000u | (uint32_t)clear_alpha << 16 | (clear & 0x7FFF) : 0;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) layers[back][y][x] = fill, depth[y][x] = 1e30f;
    }
    for (int pass = 0; pass < 2; pass++) { /* opaque, then translucent */
        for (int i = 0; i < npolys; i++) if (polys[i].translucent == pass) draw_poly(&polys[i], layers[back]);
    }
    npolys = nverts = 0;
    prim = -1;
    swap_pending = 1;
}

void gx_frame_start(void) {
    if (swap_pending) shown = !shown, swap_pending = 0;
}

const uint32_t *gx_line(int y) { return y >= 0 && y < H ? layers[shown][y] : NULL; }

/* ---- the command interfaces ---- */

static void fifo_next(void) {
    while (fifo_at < fifo_ncmds && !params[fifo_cmds[fifo_at]]) run(fifo_cmds[fifo_at++], NULL);
    fifo_got = 0;
}

void gx_write(uint32_t off, uint32_t v) {
    if (off < 0x440) { /* the packed FIFO: a word of up to 4 commands, then their parameters in order */
        if (fifo_at < fifo_ncmds) {
            int cmd = fifo_cmds[fifo_at];
            fifo_args[fifo_got++] = v;
            if (fifo_got == params[cmd]) run(cmd, fifo_args), fifo_at++, fifo_next();
            return;
        }
        fifo_ncmds = fifo_at = 0;
        for (int i = 0; i < 4; i++) {
            uint8_t c = (uint8_t)(v >> (8 * i));
            if (c) fifo_cmds[fifo_ncmds++] = c;
        }
        fifo_next();
        return;
    }
    int cmd = (int)((off - 0x400) / 4);
    if (cmd > 0x72) return;
    if (!params[cmd]) {
        run(cmd, NULL);
        return;
    }
    if (port_cmd != cmd) port_cmd = cmd, port_got = 0;
    port_args[port_got++] = v;
    if (port_got == params[cmd]) run(cmd, port_args), port_cmd = -1, port_got = 0;
}

void gx_reset(void) {
    proj = pos = proj_stack = identity();
    for (int i = 0; i < 32; i++) pos_stack[i] = identity();
    mode = pos_sp = nverts = npolys = 0;
    prim = -1;
    fifo_ncmds = fifo_at = fifo_got = 0;
    port_cmd = -1;
    memset(layers, 0, sizeof layers);
    swap_pending = 0;
}
