/* The 3D engine (gx.c): geometry commands in, the 3D layer out. Game thread. */
#pragma once
#include <stdint.h>

void gx_write(uint32_t off, uint32_t v); /* a 32-bit write to I/O 0x400-0x5FF (the GX FIFO and command ports) */
void gx_swap(uint32_t param);            /* SWAP_BUFFERS: the polygons sent so far become the next frame's layer */
void gx_frame_start(void);               /* line 0: shows the layer the last SWAP_BUFFERS made */
/* Row y of the shown 3D layer, 256 pixels: 0 none, else bit 31, colour bits 0-14, alpha (0-31) bits 16-20. */
const uint32_t *gx_line(int y);
void gx_reset(void);
