/* Android: loads the game library the phone built with TinyCC (runtime/game_build.c). Android's own loader refuses
 * it: TCC's 32-bit ARM code keeps absolute addresses in its literal pools, which need patching in the code
 * itself (text relocations, refused from API 23 on), and from Android 10 on an app may not map a file of its own
 * data folder as code anyway. This reads the library into anonymous memory, patches it, and only then makes its
 * code executable. */
#ifndef EGG_ELF_LOAD_H
#define EGG_ELF_LOAD_H

#include <stddef.h>

typedef struct ElfLib ElfLib;

/* Loads an ARM (32-bit) or AArch64 shared library, matching this build, its undefined symbols from resolve (NULL:
 * not found, refused unless weak). NULL, with why in err, on failure; nothing of it runs before it is whole. */
ElfLib *elf_load(const char *path, void *(*resolve)(const char *name), char *err, size_t err_size);
void *elf_symbol(const ElfLib *lib, const char *name); /* a defined symbol's address, or NULL */

#endif
