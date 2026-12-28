/* Between the phone's recompiler (recomp_gen.c) and its function translator (recomp_translate.c), the C copies of
 * tools/recomp's recomp.py and translate.py. */
#ifndef EGG_RECOMP_TRANSLATE_H
#define EGG_RECOMP_TRANSLATE_H

#include "recomp_project.h"

typedef struct RcGen RcGen;

/* 1: LDM and STM (each function's push and pop) as one call of the runtime's (rt_x_ldm, rt_x_stm in tcc_calls.c), not a
 * call a register: for TinyCC, which inlines nothing. 0 (the default): recomp.py's output. */
extern int recomp_block_calls;

/* The C function for a call or branch from `from` to target, or NULL when it must be dispatched at run time
 * (recomp.py's Recompiler.resolve). The name lives as long as the recompiler. */
const char *rc_gen_resolve(RcGen *g, const RcModule *m, uint32_t from, int64_t target);

/* Translates function f (from entry) into its C text, lines joined by '\n' (FunctionTranslator.emit, no comments).
 * any_name: whole-module mode. NULL when out of memory. */
char *rc_translate(RcGen *g, const RcFunction *f, uint32_t entry, const char *name, const char *any_name);

#endif
