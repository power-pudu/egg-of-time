/* BLZ, the DS overlays' compression (blz.h). */
#include "blz.h"

#include <string.h>

#include <SDL3/SDL.h>

static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* BLZ: in[0..size) compressed from its end; out has size + the footer's extra bytes. NULL when malformed. */
uint8_t *blz_decompress(const uint8_t *in, uint32_t size, uint32_t *out_size) {
    if (size < 8) return NULL;
    uint32_t info = rd32(in + size - 8), extra = rd32(in + size - 4);
    uint32_t header = in[size - 5], comp = info & 0xFFFFFF;
    if (comp > size || header > comp || header < 8) return NULL;
    uint32_t total = size + extra;
    uint8_t *out = SDL_malloc(total ? total : 1);
    if (!out) return NULL;
    memcpy(out, in, size);
    uint32_t src = size - header, dst = total, stop = size - comp;
    while (src > stop) {
        uint8_t flags = in[--src];
        for (int i = 0; i < 8 && src > stop; i++, flags <<= 1) {
            if (flags & 0x80) {
                if (src < stop + 2) goto bad;
                src -= 2;
                uint32_t v = in[src] | in[src + 1] << 8, n = (v >> 12) + 3, disp = (v & 0xFFF) + 3;
                for (uint32_t k = 0; k < n; k++) {
                    if (dst == 0 || dst - 1 + disp >= total) goto bad;
                    dst--;
                    out[dst] = out[dst + disp];
                }
            } else {
                if (dst == 0) goto bad;
                out[--dst] = in[--src];
            }
        }
    }
    *out_size = total;
    return out;
bad:
    SDL_free(out);
    return NULL;
}
