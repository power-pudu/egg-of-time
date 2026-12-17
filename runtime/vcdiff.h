/* xdelta3 (VCDIFF, RFC 3284) patches for translation mods (translation.c), decoded here for those xdelta3 refuses:
 * patches made from the dump as ndstool repacks it. */
#pragma once

#include <stddef.h>
#include <stdint.h>

/* Applies the patch to the ROM, or, when its window checksums fail, to the ROM rebuilt the way ndstool lays it out.
 * Only the default code table and uncompressed sections are decoded (xdelta3 itself is needed for the others).
 * On success returns 1 with the patched ROM (malloc'd) in *out and *out_size, and in note what to log (lines, may
 * be empty); on failure returns 0 with the reason in err. */
int vcdiff_apply_rom(const uint8_t *patch, size_t patch_size, const uint8_t *rom, size_t rom_size, uint8_t **out,
                     size_t *out_size, char *note, size_t note_size, char *err, size_t err_size);
