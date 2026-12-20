/* BLZ, the DS overlays' compression: decompressed from the end backwards (blz.c). */
#pragma once

#include <stdint.h>

/* in[0..size) decompressed into a new buffer of *out_size bytes (SDL_free it); NULL when malformed. */
uint8_t *blz_decompress(const uint8_t *in, uint32_t size, uint32_t *out_size);
