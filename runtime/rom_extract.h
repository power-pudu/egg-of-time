/* The game's ARM9 code read from the ROM in memory: the program, its ITCM and DTCM parts and the overlays,
 * decompressed and with DS Protect's encrypted code decrypted, as dsd's extraction holds them. The phone's game
 * build translates these (runtime/game_build.c); the PC's runs dsd instead. */
#ifndef EGG_ROM_EXTRACT_H
#define EGG_ROM_EXTRACT_H

#include <stddef.h>
#include <stdint.h>

typedef struct RomModule {
    char name[8];   /* "main", "itcm", "dtcm", "ov000"... */
    uint32_t base;  /* its address in memory */
    uint8_t *data;
    uint32_t size;
    int overlay_id; /* -1: not an overlay */
} RomModule;

typedef struct RomImage {
    uint32_t entry;     /* the ARM9 program's entry address */
    RomModule *modules; /* main, itcm, dtcm, then the overlays in the overlay table's order */
    int count;
} RomImage;

/* 1 on success; else 0, with why in err. */
int rom_extract(const uint8_t *rom, size_t size, RomImage *out, char *err, size_t err_size);
void rom_image_free(RomImage *img);

#endif
