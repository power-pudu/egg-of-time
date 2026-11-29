/* The phone's copy of tools/recomp/recomp.py (--no-comments): the game's code translated to C, the same files
 * byte for byte (tools/gen_test.c checks it), for TCC to compile. */
#ifndef EGG_RECOMP_GEN_H
#define EGG_RECOMP_GEN_H

#include <stddef.h>

#include "rom_extract.h"

/* Writes funcs.h, <module>_<NN>.c, dispatch.c and sources.cmake to out_dir (created if missing). root holds
 * config/; recomp_dir holds overrides.txt and extra_code.txt; region is the game's code (YQUE, YQUP, YQUJ).
 * 1 on success; else 0, with why in err. */
int recomp_generate(const RomImage *img, const char *root, const char *recomp_dir, const char *region,
                    const char *out_dir, char *err, size_t err_size);

#endif
