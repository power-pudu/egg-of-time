/* The virtual gamepad's buttons in the style of the modern menus (mm_pad.c): vpad.c places them. Host thread. */
#pragma once

#include <SDL3/SDL.h>

enum { MM_PAD_WORDS = 12 };
enum { MM_PAD_ROUND, MM_PAD_BOX, MM_PAD_LEFT, MM_PAD_RIGHT }; /* LEFT, RIGHT: L and R, their outer top corner rounded */
/* The frame's colours, the window's `scale` (its pixels to a unit of the menus) and how opaque. */
void mm_pad_begin(SDL_Renderer *ren, float scale, float opacity);
void mm_pad_shape(SDL_FRect r, int shape, int lit);
/* Face b (vpad.c's B_*, or MM_PAD_WORDS + 0.. for Customize's two lines, Reset and Done) in the middle of r, k window pixels to one of its own. The letters are the menus'. */
void mm_pad_face(int b, SDL_FRect r, int k);
void mm_pad_drop(void); /* the renderer goes, and the faces with it */
