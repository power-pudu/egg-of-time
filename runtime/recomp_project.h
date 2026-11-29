/* The recompiler's view of the game, for the phone's game build: a C copy of tools/recomp's dsdconfig.py (the
 * modules with dsd's functions, labels and relocations from config/), extracode.py (the code the game copies to
 * a fixed address, extra_code.txt) and recomp.py's overrides (overrides.txt). It must load exactly what the
 * Python does: tools/gen_test.c's `project` check compares the two. */
#ifndef EGG_RECOMP_PROJECT_H
#define EGG_RECOMP_PROJECT_H

#include <stddef.h>
#include <stdint.h>

#include "rom_extract.h"

/* uint32 keys to int values, for addresses. */
typedef struct RcMap {
    uint32_t *keys;
    int *vals; /* -1: empty slot */
    uint32_t cap;
    int count;
} RcMap;

typedef struct RcModule RcModule;

typedef struct RcFunction {
    RcModule *module;
    uint32_t addr, size; /* dsd's unknown functions (size 0) reach the next function */
    uint8_t thumb, unknown;
    char cname[32];      /* f_<module>_<addr> */
} RcFunction;

#define RC_RELOC_MODULES_MAX 24
typedef struct RcReloc {
    uint32_t from, to;
    char kind[24];
    int module_count; /* the modules it may point into; several when ambiguous, none for "none" */
    char modules[RC_RELOC_MODULES_MAX][8];
} RcReloc;

struct RcModule {
    char name[16];
    uint32_t base, size;
    const uint8_t *data;
    int overlay_id; /* -1: none (always resident) */
    int whole;      /* translated as one function with every instruction an entry (extracode.py) */
    RcFunction *functions; /* in symbols.txt's order (Python's dict order) */
    int function_count, function_cap;
    RcMap function_at;     /* address -> index in functions */
    RcFunction **sorted;   /* by address */
    RcMap labels;          /* address -> thumb */
    RcReloc *relocs;
    int reloc_count, reloc_cap;
    RcMap reloc_at;        /* from address -> index in relocs */
};

typedef struct RcProject {
    char region[5];
    uint32_t entry;
    RcModule *modules; /* main, itcm, dtcm, the overlays, then the extra modules */
    int count;
} RcProject;

typedef struct RcOverride {
    char module[16];
    uint32_t addr;
    char name[64];
    int wrap; /* the recompiled code stays, under its own name, for the runtime function to call */
} RcOverride;

typedef struct RcOverrides {
    RcOverride *items; /* in overrides.txt's order, a repeated (module, address) where it first came */
    int count;
} RcOverrides;

/* root holds config/; recomp_dir holds extra_code.txt. The modules' data stays img's. 1 on success. */
int rc_project_load(RcProject *p, const RomImage *img, const char *root, const char *recomp_dir, const char *region,
                    char *err, size_t err_size);
void rc_project_free(RcProject *p);
RcModule *rc_module(const RcProject *p, const char *name);
const RcFunction *rc_function_at(const RcModule *m, uint32_t addr);
const RcFunction *rc_function_containing(const RcModule *m, uint32_t addr);
const RcReloc *rc_reloc_at(const RcModule *m, uint32_t from);
int rc_label_thumb(const RcModule *m, uint32_t addr); /* -1: no label there */
int rc_contains(const RcModule *m, int64_t addr);
uint32_t rc_u16(const RcModule *m, uint32_t addr);
uint32_t rc_u32(const RcModule *m, uint32_t addr);

/* overrides.txt: YQUJ takes the jp= addresses. Every override must name a function of the project. */
int rc_overrides_load(RcOverrides *o, const RcProject *p, const char *path, char *err, size_t err_size);
void rc_overrides_free(RcOverrides *o);
const RcOverride *rc_override(const RcOverrides *o, const char *module, uint32_t addr);

int rc_map_get(const RcMap *m, uint32_t key); /* -1: not there */
int rc_map_put(RcMap *m, uint32_t key, int val); /* val >= 0; 0: out of memory */
void rc_map_free(RcMap *m);

#endif
