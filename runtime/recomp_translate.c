/* The phone's copy of tools/recomp/translate.py: an ARMv5TE / Thumb (ARM946E-S) instruction decoder that writes C
 * for the runtime, one C function per game function. It must write exactly what the Python writes (without the
 * disassembly comments): the same lines in the same order, so its names, order of work and number formats follow
 * the Python's line for line. Python's integers do not overflow: addresses are int64_t here, and h() prints the
 * low 32 bits. Strings live in an arena freed with each function. */
#include <SDL3/SDL.h>
#include <stdarg.h>
#include <string.h>

#include "recomp_translate.h"

/* ---- arena and line lists ---- */

typedef struct Block {
    struct Block *next;
    size_t used, cap;
    char data[];
} Block;

typedef struct Arena {
    Block *head;
    int oom;
} Arena;

static void *arena_alloc(Arena *a, size_t n) {
    n = (n + 7) & ~(size_t)7;
    if (!a->head || a->head->used + n > a->head->cap) {
        size_t cap = n > 65536 ? n : 65536;
        Block *b = SDL_malloc(sizeof *b + cap);
        if (!b) {
            a->oom = 1;
            static char spare[1 << 16]; /* written to and thrown away: the translation fails on oom */
            return n <= sizeof spare ? spare : NULL;
        }
        b->next = a->head, b->used = 0, b->cap = cap;
        a->head = b;
    }
    void *p = a->head->data + a->head->used;
    a->head->used += n;
    return p;
}

static void arena_free(Arena *a) {
    for (Block *b = a->head, *next; b; b = next) next = b->next, SDL_free(b);
    a->head = NULL;
}

static char *vfmt(Arena *a, const char *fmt, va_list ap) {
    va_list cp;
    va_copy(cp, ap);
    int n = SDL_vsnprintf(NULL, 0, fmt, cp);
    va_end(cp);
    char *s = arena_alloc(a, (size_t)n + 1);
    if (s) SDL_vsnprintf(s, (size_t)n + 1, fmt, ap);
    return s ? s : "";
}

typedef struct Lines {
    const char **v;
    int n, cap;
} Lines;

typedef struct U32s {
    uint32_t *v;
    int n, cap;
} U32s;

typedef struct Dec {
    uint32_t addr;
    int size;
    int falls;     /* execution may continue at addr + size */
    int computed;  /* an intra-function computed jump (needs the dispatch switch) */
    int switch_n;  /* resolved jump-table targets */
    Lines lines;
    U32s local_targets;
} Dec;

typedef struct FT {
    RcGen *g;
    const RcFunction *f;
    const RcModule *m;
    int64_t faddr, fend;
    uint32_t entry;
    const char *any_name; /* whole-module mode: void any_name(CPU *cpu, uint32_t entry) */
    int thumb;
    RcMap labels;       /* set */
    RcMap resume_sites; /* set: where a saved thread can resume (call returns, SWI, MSR) */
    int has_dispatch;
    Dec *insns;
    int n_insns, cap_insns;
    RcMap insn_at;      /* address -> index in insns */
    Arena a;
} FT;

static void push_line(FT *t, Lines *l, const char *s) {
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 8;
        const char **v = arena_alloc(&t->a, (size_t)cap * sizeof *v);
        if (!v) return;
        if (l->n) memcpy(v, l->v, (size_t)l->n * sizeof *v);
        l->v = v, l->cap = cap;
    }
    l->v[l->n++] = s;
}

static void L(FT *t, Lines *l, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    push_line(t, l, vfmt(&t->a, fmt, ap));
    va_end(ap);
}

static char *S(FT *t, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char *s = vfmt(&t->a, fmt, ap);
    va_end(ap);
    return s;
}

static void cat(FT *t, Lines *dst, const Lines *src, const char *indent) {
    for (int i = 0; i < src->n; i++) push_line(t, dst, *indent ? S(t, "%s%s", indent, src->v[i]) : src->v[i]);
}

static void push_u32(FT *t, U32s *l, uint32_t v) {
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 4;
        uint32_t *nv = arena_alloc(&t->a, (size_t)cap * sizeof *nv);
        if (!nv) return;
        if (l->n) memcpy(nv, l->v, (size_t)l->n * sizeof *nv);
        l->v = nv, l->cap = cap;
    }
    l->v[l->n++] = v;
}

static void set_add(FT *t, RcMap *s, uint32_t v) {
    if (!rc_map_put(s, v, 1)) t->a.oom = 1;
}

static int set_has(const RcMap *s, uint32_t v) { return rc_map_get(s, v) >= 0; }

/* ---- helpers ---- */

static const char *const COND[] = {"EQ", "NE", "CS", "CC", "MI", "PL", "VS", "VC", "HI", "LS", "GE", "LT", "GT", "LE", "AL", "NV"};
enum { SHIFT_LSL, SHIFT_LSR, SHIFT_ASR, SHIFT_ROR, SHIFT_RRX };
static const char *const SHIFT_FN[] = {"lsl", "lsr", "asr", "ror"};
#define H "0x%08xu" /* h(v): the low 32 bits */
#define U(v) ((uint32_t)(v))

static int is_logical(int op) { return op == 0 || op == 1 || op == 8 || op == 9 || op == 12 || op == 13 || op == 14 || op == 15; }
static int is_no_write(int op) { return op >= 8 && op <= 11; }

static int64_t sext(int64_t v, int bits) {
    int64_t m = (int64_t)1 << (bits - 1);
    return (v & (m - 1)) - (v & m);
}

static int in_func(const FT *t, int64_t a) { return t->faddr <= a && a < t->fend; }
static uint32_t u16(const FT *t, int64_t a) { return rc_u16(t->m, U(a)); }
static uint32_t u32(const FT *t, int64_t a) { return rc_u32(t->m, U(a)); }

static const char *reg(FT *t, int n, int64_t pc) { return n == 15 ? S(t, H, U(pc)) : S(t, "R[%d]", n); }

/* read_const: the module's bytes at a, if all inside it; -1 if not. */
static int64_t literal(const FT *t, int64_t a, int size) {
    if (rc_contains(t->m, a) && a + size <= (int64_t)t->m->base + t->m->size) {
        uint32_t v = 0, o = U(a) - t->m->base;
        for (int k = 0; k < size; k++) v |= (uint32_t)t->m->data[o + k] << 8 * k;
        return v;
    }
    return -1;
}

/* ---- branches and calls ---- */

/* Branch or call to target (Thumb bit already stripped); returns the local target, or -1. */
static int64_t branch(FT *t, Lines *out, int64_t addr, int64_t target, int link, int64_t ret, int backward_poll, int same_mode) {
    if (!link && in_func(t, target)) {
        if (backward_poll && target <= addr) L(t, out, "RT_POLL_AT(cpu, " H ");", U(target));
        L(t, out, "goto L_%08x;", U(target));
        return target;
    }
    if (link && same_mode && !t->any_name && in_func(t, target) && target != t->faddr) {
        /* Thumb `bl` as a long branch within the function (e.g. to a shared epilogue): lr is clobbered. */
        L(t, out, "R[14] = " H ";", U(ret));
        if (backward_poll && target <= addr) L(t, out, "RT_POLL_AT(cpu, " H ");", U(target));
        L(t, out, "goto L_%08x;", U(target));
        return target;
    }
    if (link) set_add(t, &t->resume_sites, U(ret & ~(int64_t)1));
    if (link && t->any_name) { /* hand-written code: every call can be returned to from deeper frames */
        if (in_func(t, target)) {
            L(t, out, "rt_call_unwindable(cpu, " H ", NULL, %s, " H ");", U(ret), t->any_name, U(target));
        } else {
            const char *name = rc_gen_resolve(t->g, t->m, U(addr), target);
            if (name) L(t, out, "rt_call_unwindable(cpu, " H ", %s, NULL, 0);", U(ret), name);
            else L(t, out, "rt_call_unwindable(cpu, " H ", NULL, NULL, " H ");", U(ret), U(target));
        }
        return -1;
    }
    const char *name = rc_gen_resolve(t->g, t->m, U(addr), target);
    if (link) {
        if (name) L(t, out, "RT_CALL(%s, " H ");", name, U(ret));
        else L(t, out, "RT_CALL_ADDR(" H ", " H ");", U(target), U(ret));
    } else {
        if (name) L(t, out, "%s(cpu); return;", name);
        else L(t, out, "rt_jump(cpu, " H "); return;", U(target));
    }
    return -1;
}

static void reg_call(FT *t, Lines *out, const char *expr, int64_t ret) {
    set_add(t, &t->resume_sites, U(ret & ~(int64_t)1));
    L(t, out, "t = %s;", expr);
    if (t->any_name) L(t, out, "rt_call_unwindable(cpu, " H ", NULL, NULL, t);", U(ret));
    else L(t, out, "RT_CALL_ADDR(t, " H ");", U(ret));
}

static void computed_jump(FT *t, Lines *out, const char *expr) {
    t->has_dispatch = 1;
    L(t, out, "tgt = %s;", expr);
    L(t, out, "goto L__dispatch;");
}

/* ---- shifter operands ---- */

static const char *shift_imm_expr(FT *t, const char *v, int typ, int n) {
    switch (typ) {
    case SHIFT_LSL: return n == 0 ? v : S(t, "(%s << %d)", v, n);
    case SHIFT_LSR: return n == 32 ? "0u" : S(t, "(%s >> %d)", v, n);
    case SHIFT_ASR: return S(t, "(uint32_t)((int32_t)%s >> %d)", v, n < 31 ? n : 31);
    case SHIFT_ROR: return S(t, "rt_ror(%s, %d)", v, n);
    default: return S(t, "((cpu->c << 31) | (%s >> 1))", v); /* RRX */
    }
}

static const char *shift_imm_carry(FT *t, const char *v, int typ, int n) {
    if (typ == SHIFT_LSL) return n == 0 ? NULL : S(t, "((%s >> %d) & 1)", v, 32 - n);
    if (typ == SHIFT_LSR || typ == SHIFT_ASR || typ == SHIFT_ROR) return S(t, "((%s >> %d) & 1)", v, (n < 32 ? n : 32) - 1);
    return S(t, "(%s & 1)", v);
}

/* Operand 2: setup lines, the value, the carry (NULL: unchanged). */
static void arm_op2(FT *t, uint32_t ins, int64_t pc, int need_carry, Lines *setup, const char **val, const char **carry) {
    *carry = NULL;
    if (ins & (1u << 25)) {
        int rot = (int)((ins >> 8) & 0xF) * 2;
        uint32_t imm = ins & 0xFF, v = rot ? (imm >> rot) | (imm << (32 - rot)) : imm;
        if (need_carry && rot) *carry = S(t, "%u", v >> 31);
        *val = S(t, H, v);
        return;
    }
    int rm = ins & 0xF, typ = (ins >> 5) & 3;
    if (ins & 0x10) { /* register-specified shift */
        int rs = (ins >> 8) & 0xF;
        const char *src = reg(t, rm, pc + 4);
        L(t, setup, "m = %s, sa = %s & 0xFF;", src, reg(t, rs, pc + 4));
        if (need_carry) {
            L(t, setup, "sc = cpu->c; o2 = rt_%s_rc(m, sa, &sc);", SHIFT_FN[typ]);
            *val = "o2", *carry = "sc";
            return;
        }
        L(t, setup, "o2 = rt_%s_r(m, sa);", SHIFT_FN[typ]);
        *val = "o2";
        return;
    }
    int n = (ins >> 7) & 0x1F;
    if ((typ == SHIFT_LSR || typ == SHIFT_ASR) && n == 0) n = 32;
    if (typ == SHIFT_ROR && n == 0) typ = SHIFT_RRX;
    const char *src = reg(t, rm, pc);
    if (typ == SHIFT_LSL && n == 0) {
        *val = src;
        return;
    }
    L(t, setup, "m = %s;", src);
    if (need_carry) *carry = shift_imm_carry(t, "m", typ, n);
    *val = shift_imm_expr(t, "m", typ, n);
}

/* ---- data processing (ARM and Thumb) ---- */

/* Appends to out; returns whether execution falls through. */
static int dp(FT *t, Lines *out, int64_t addr, int op, int s, int rd, const char *a, const Lines *b_lines, const char *b,
              const char *b_carry) {
    int had_b_lines = b_lines && b_lines->n;
    if (b_lines) cat(t, out, b_lines, "");
    if (had_b_lines) {
        L(t, out, "o2v = %s;", b);
        b = "o2v";
        if (b_carry) {
            L(t, out, "scv = %s;", b_carry);
            b_carry = "scv";
        }
    }
    const char *val = NULL;
    if (s) {
        switch (op) {
        case 2: case 10: val = S(t, "rt_sub_s(cpu, %s, %s)", a, b); break;
        case 3: val = S(t, "rt_sub_s(cpu, %s, %s)", b, a); break;
        case 4: case 11: val = S(t, "rt_add_s(cpu, %s, %s)", a, b); break;
        case 5: val = S(t, "rt_adc_s(cpu, %s, %s)", a, b); break;
        case 6: val = S(t, "rt_sbc_s(cpu, %s, %s)", a, b); break;
        case 7: val = S(t, "rt_sbc_s(cpu, %s, %s)", b, a); break;
        default: {
            const char *logic;
            switch (op) {
            case 0: case 8: logic = S(t, "%s & %s", a, b); break;
            case 1: case 9: logic = S(t, "%s ^ %s", a, b); break;
            case 12: logic = S(t, "%s | %s", a, b); break;
            case 13: logic = b; break;
            case 14: logic = S(t, "%s & ~%s", a, b); break;
            default: logic = S(t, "~%s", b); break;
            }
            val = S(t, "rt_logic_s(cpu, %s)", logic);
            if (b_carry) L(t, out, "cpu->c = %s;", b_carry);
        }
        }
    } else {
        switch (op) {
        case 0: val = S(t, "%s & %s", a, b); break;
        case 1: val = S(t, "%s ^ %s", a, b); break;
        case 2: val = S(t, "%s - %s", a, b); break;
        case 3: val = S(t, "%s - %s", b, a); break;
        case 4: val = S(t, "%s + %s", a, b); break;
        case 5: val = S(t, "%s + %s + cpu->c", a, b); break;
        case 6: val = S(t, "%s - %s - (cpu->c ^ 1)", a, b); break;
        case 7: val = S(t, "%s - %s - (cpu->c ^ 1)", b, a); break;
        case 12: val = S(t, "%s | %s", a, b); break;
        case 13: val = b; break;
        case 14: val = S(t, "%s & ~%s", a, b); break;
        case 15: val = S(t, "~%s", b); break;
        default: /* TST/TEQ/CMP/CMN without S: not data processing */
            L(t, out, "rt_unimpl(cpu, " H ", 0);", U(addr));
            return 1;
        }
    }
    if (is_no_write(op)) {
        L(t, out, "(void)(%s);", val);
        return 1;
    }
    if (rd != 15) {
        L(t, out, "R[%d] = %s;", rd, val);
        return 1;
    }
    if (s) { /* writes to PC */
        L(t, out, "rt_exception_return(cpu, %s);", val);
        L(t, out, "return;");
        return 0;
    }
    if (op == 13 && !SDL_strcmp(b, "R[14]") && !had_b_lines) {
        L(t, out, "RT_RETURN(R[14]);");
        return 0;
    }
    computed_jump(t, out, val);
    return 0;
}

/* ---- loads and stores ---- */

static const char *load_expr(FT *t, const char *kind, const char *ad) {
    if (!SDL_strcmp(kind, "w")) return S(t, "rt_ldr32(%s)", ad);
    if (!SDL_strcmp(kind, "b")) return S(t, "rt_r8(%s)", ad);
    if (!SDL_strcmp(kind, "h")) return S(t, "rt_r16(%s)", ad);
    if (!SDL_strcmp(kind, "sb")) return S(t, "(uint32_t)(int8_t)rt_r8(%s)", ad);
    return S(t, "rt_ldrsh(%s)", ad);
}

static const char *store_stmt(FT *t, const char *kind, const char *ad, const char *val) {
    if (!SDL_strcmp(kind, "w")) return S(t, "rt_w32(%s, %s);", ad, val);
    if (!SDL_strcmp(kind, "b")) return S(t, "rt_w8(%s, %s);", ad, val);
    return S(t, "rt_w16(%s, %s);", ad, val);
}

/* The LDR/STR family; off_expr is the offset's magnitude. Returns whether execution falls through. */
static int single_transfer(FT *t, Lines *out, int64_t addr, int load, const char *kind, int rd, int rn, int pre, int up,
                           int wb, const Lines *off_lines, const char *off_expr, int64_t pc, int is_const_off,
                           int64_t const_off) {
    (void)addr;
    const char *sign = up ? "+" : "-";
    if (rn == 15 && load && pre && !wb && is_const_off && rd != 15) { /* PC-relative literal: a constant */
        int64_t a = up ? pc + const_off : pc - const_off;
        int size = !SDL_strcmp(kind, "w") ? 4 : (!SDL_strcmp(kind, "b") || !SDL_strcmp(kind, "sb")) ? 1 : 2;
        int64_t v = literal(t, a, size);
        if (v >= 0) {
            if (!SDL_strcmp(kind, "sb")) v = sext(v, 8);
            else if (!SDL_strcmp(kind, "sh")) v = sext(v, 16);
            L(t, out, "R[%d] = " H ";", rd, U(v));
            return 1;
        }
    }
    if (off_lines) cat(t, out, off_lines, "");
    L(t, out, "ad = %s;", reg(t, rn, pc));
    const char *new_base;
    if (pre) {
        L(t, out, "ad = ad %s %s;", sign, off_expr);
        new_base = "ad";
    } else {
        L(t, out, "nb = ad %s %s;", sign, off_expr);
        new_base = "nb";
    }
    int do_wb = (wb || !pre) && rn != 15;
    if (load) {
        L(t, out, "v = %s;", load_expr(t, kind, "ad"));
        if (do_wb) L(t, out, "R[%d] = %s;", rn, new_base);
        if (rd == 15) {
            if (rn == 13 && !pre && up && !SDL_strcmp(kind, "w")) {
                L(t, out, "RT_RETURN(v);"); /* ldr pc, [sp], #4 (pop pc) */
                return 0;
            }
            computed_jump(t, out, "v");
            return 0;
        }
        L(t, out, "R[%d] = v;", rd);
    } else {
        const char *val = rd == 15 ? S(t, H, U(pc + 4)) : S(t, "R[%d]", rd);
        push_line(t, out, store_stmt(t, kind, "ad", val));
        if (do_wb) L(t, out, "R[%d] = %s;", rn, new_base);
    }
    return 1;
}

int recomp_block_calls;

/* LDM/STM and Thumb's push, pop, ldmia, stmia (regs ascending). Returns falls; *unimpl set for the user-bank form. */
static int block_transfer(FT *t, Lines *out, int64_t addr, int load, int rn, const int *regs, int n, int pre, int up,
                          int wb, int user, int64_t pc_val, int thumb_ldm, int *unimpl) {
    *unimpl = 0;
    int has15 = 0, has_rn = 0, above_rn = 0;
    for (int i = 0; i < n; i++) has15 |= regs[i] == 15, has_rn |= regs[i] == rn, above_rn |= regs[i] > rn;
    if (user && !(load && has15)) {
        L(t, out, "rt_unimpl(cpu, " H ", 1); /* LDM/STM ^ user-bank transfer */", U(addr));
        *unimpl = 1;
        return 1;
    }
    const char *start = up ? (pre ? "4" : "0") : pre ? S(t, "-%d", 4 * n) : S(t, "-%d", 4 * n - 4);
    L(t, out, "ob = R[%d], ad = ob + (uint32_t)(%s);", rn, start);
    const char *wb_val = up ? S(t, "ob + %du", 4 * n) : S(t, "ob - %du", 4 * n);
    uint32_t mask = 0; /* the registers but the PC (the last), in one call where the compiler inlines nothing (rt_x_ldm) */
    int plain = n - has15;
    for (int i = 0; i < plain; i++) mask |= 1u << regs[i];
    int block = recomp_block_calls && plain > 1 && (load || !has15);
    if (load) {
        int pc_loaded = 0;
        if (block) L(t, out, "rt_x_ldm(cpu, ad, 0x%x);", mask);
        for (int i = block ? plain : 0; i < n; i++) {
            if (regs[i] == 15) {
                L(t, out, "npc = rt_r32(ad + %d);", 4 * i);
                pc_loaded = 1;
            } else {
                L(t, out, "R[%d] = rt_r32(ad + %d);", regs[i], 4 * i);
            }
        }
        if (wb) {
            if (!has_rn) L(t, out, "R[%d] = %s;", rn, wb_val);
            else if (!thumb_ldm && ((n == 1 && regs[0] == rn) || above_rn)) /* ARM9: Rn alone, or not the last */
                L(t, out, "R[%d] = %s;", rn, wb_val);
        }
        if (pc_loaded) {
            if (user) { /* ldm ..., {..., pc}^ : exception return */
                L(t, out, "rt_exception_return(cpu, npc);");
                L(t, out, "return;");
            } else if (rn == 13) {
                L(t, out, "RT_RETURN(npc);");
            } else {
                computed_jump(t, out, "npc");
            }
            return 0;
        }
        return 1;
    }
    if (block) L(t, out, "rt_x_stm(cpu, ad, 0x%x);", mask);
    for (int i = block ? n : 0; i < n; i++) {
        int r = regs[i];
        const char *val = r == rn ? "ob" : r == 15 ? S(t, H, U(pc_val)) : S(t, "R[%d]", r);
        L(t, out, "rt_w32(ad + %d, %s);", 4 * i, val);
    }
    if (wb) L(t, out, "R[%d] = %s;", rn, wb_val);
    return 1;
}

/* ---- ARM ---- */

static void unimpl_ins(FT *t, Dec *d, uint32_t ins) {
    d->lines.n = 0;
    L(t, &d->lines, "rt_unimpl(cpu, " H ", " H ");", d->addr, ins);
}

static uint32_t imm_rot(uint32_t w) {
    int rot = (int)((w >> 8) & 0xF) * 2;
    uint32_t imm = w & 0xFF;
    return rot ? (imm >> rot) | (imm << (32 - rot)) : imm;
}

/* N if w is `cmp reg, #N`; -1 if not. */
static int64_t arm_cmp_imm(uint32_t w, int reg_n) {
    if ((w & 0x0FFFF000) != (0x03500000u | (uint32_t)reg_n << 16)) return -1;
    return imm_rot(w);
}

/* Entry count of an MWCC `add<cond> pc, pc, reg, lsl #2` branch table. */
static int64_t arm_table_entries(FT *t, int64_t addr, int reg_n, int cond) {
    enum { LS = 9, LE = 13, CC = 3, LT = 11, HI = 8, GT = 12, CS = 2, GE = 10 };
    for (int back = 1; back < 5; back++) {
        int64_t a = addr - back * 4;
        if (!in_func(t, a)) break;
        uint32_t w = u32(t, a);
        int64_t n = arm_cmp_imm(w, reg_n);
        if (n >= 0) {
            if (cond == LS || cond == LE || cond == CC || cond == LT) return (cond == LS || cond == LE) ? n + 1 : n;
            break;
        }
        int wd = (w >> 12) & 0xF; /* only unconditional `mov rd, #imm` to another register may sit in between */
        if ((w & 0xFFF00000) != 0xE3A00000 || wd == reg_n || wd == 15) break;
    }
    for (int back = 1; back < 9; back++) { /* `cmp reg, #N ; b{hi,gt,cs,ge} default` */
        int64_t a = addr - back * 4;
        if (!in_func(t, a) || !in_func(t, a + 4)) break;
        int64_t n = arm_cmp_imm(u32(t, a), reg_n);
        uint32_t nxt = u32(t, a + 4);
        if (n >= 0 && (nxt & 0x0F000000) == 0x0A000000) {
            int bc = nxt >> 28;
            if (bc == HI || bc == GT) return n + 1;
            if (bc == CS || bc == GE) return n;
        }
    }
    int64_t count = 0, a = addr + 8; /* the table: a run of unconditional branches */
    while (in_func(t, a) && (u32(t, a) & 0xFF000000) == 0xEA000000) count++, a += 4;
    return count;
}

/* Appends `mov lr, pc ; mov pc, rX` as a call; 0 if not that. */
static int mov_lr_pc_call(FT *t, Lines *out, int64_t addr, uint32_t ins, int rd, int op, int s) {
    if (rd == 15 && op == 13 && !s && !(ins & (1u << 25)) && (ins & 0xFF0) == 0) {
        if (in_func(t, addr - 4) && (u32(t, addr - 4) & 0x0FFFFFFF) == 0x01A0E00F && (ins & 0xF) != 14) {
            reg_call(t, out, S(t, "R[%d]", ins & 0xF), addr + 4);
            return 1;
        }
    }
    return 0;
}

static int arm_dp(FT *t, Dec *d, Lines *out, uint32_t ins, int64_t addr, int64_t pc) {
    int op = (ins >> 21) & 0xF, s = (ins >> 20) & 1, rd = (ins >> 12) & 0xF, rn = (ins >> 16) & 0xF;
    if (is_no_write(op) && !s) {
        unimpl_ins(t, d, ins);
        cat(t, out, &d->lines, "");
        return 1;
    }
    int need_carry = s && is_logical(op);
    Lines b_lines = {0};
    const char *b, *b_carry;
    arm_op2(t, ins, pc, need_carry, &b_lines, &b, &b_carry);
    const char *a = reg(t, rn, (ins & 0x2000010) == 0x10 ? pc + 4 : pc);
    if (rd == 15 && op == 4 && rn == 15 && !s && (ins & 0x2000FF0) == 0x100) { /* addls pc, pc, rX, lsl #2 */
        int64_t count = arm_table_entries(t, addr, ins & 0xF, ins >> 28);
        for (int64_t i = 0; i < count; i++) push_u32(t, &d->local_targets, U(addr + 8 + 4 * i));
        d->switch_n += (int)count;
    }
    if (mov_lr_pc_call(t, out, addr, ins, rd, op, s)) return 1;
    int first = out->n;
    int falls = dp(t, out, addr, op, s, rd, a, &b_lines, b, b_carry);
    if (rd == 15)
        for (int i = first; i < out->n; i++)
            if (SDL_strstr(out->v[i], "L__dispatch")) d->computed = 1;
    return falls;
}

static int arm_bx(FT *t, Lines *out, int rm, int64_t addr, int link) {
    if (link) {
        reg_call(t, out, S(t, "R[%d]", rm), addr + 4);
        return 1;
    }
    if (rm == 14) {
        L(t, out, "RT_RETURN(R[14]);");
        return 0;
    }
    if (in_func(t, addr - 4) && (u32(t, addr - 4) & 0x0FFFFFFF) == 0x01A0E00F) { /* mov lr, pc ; bx rX: a call */
        reg_call(t, out, S(t, "R[%d]", rm), addr + 4);
        return 1;
    }
    L(t, out, "rt_jump(cpu, R[%d]); return;", rm);
    return 0;
}

static int arm_halfword(FT *t, Dec *d, Lines *out, uint32_t ins, int64_t addr, int64_t pc) {
    int load = (ins >> 20) & 1, sh = (ins >> 5) & 3;
    int pre = (ins >> 24) & 1, up = (ins >> 23) & 1, wb = (ins >> 21) & 1;
    int rd = (ins >> 12) & 0xF, rn = (ins >> 16) & 0xF;
    const char *off_expr;
    int is_const;
    int64_t off = 0;
    if (ins & (1u << 22)) {
        off = ((ins >> 4) & 0xF0) | (ins & 0xF);
        off_expr = S(t, H, U(off)), is_const = 1;
    } else {
        off_expr = reg(t, ins & 0xF, pc), is_const = 0;
    }
    if (!load && (sh == 2 || sh == 3)) { /* LDRD / STRD */
        if ((rd & 1) || rd == 14) {
            unimpl_ins(t, d, ins);
            cat(t, out, &d->lines, "");
            return 1;
        }
        const char *sign = up ? "+" : "-";
        L(t, out, "ad = %s;", reg(t, rn, pc));
        if (pre) L(t, out, "ad = ad %s %s;", sign, off_expr);
        const char *nb = pre ? "ad" : S(t, "ad %s %s", sign, off_expr);
        if (sh == 2) {
            L(t, out, "v0 = rt_r32(ad), v1 = rt_r32(ad + 4);");
            if (wb || !pre) L(t, out, "R[%d] = %s;", rn, nb);
            L(t, out, "R[%d] = v0; R[%d] = v1;", rd, rd + 1);
        } else {
            L(t, out, "rt_w32(ad, R[%d]); rt_w32(ad + 4, R[%d]);", rd, rd + 1);
            if (wb || !pre) L(t, out, "R[%d] = %s;", rn, nb);
        }
        return 1;
    }
    const char *kind = sh == 1 ? "h" : sh == 2 ? "sb" : "sh";
    return single_transfer(t, out, addr, load, kind, rd, rn, pre, up, wb, NULL, off_expr, pc, is_const, off);
}

static const char *half(FT *t, int r, int top) {
    return top ? S(t, "(int32_t)(int16_t)(R[%d] >> 16)", r) : S(t, "(int32_t)(int16_t)R[%d]", r);
}

static void arm_dsp_mul(FT *t, Lines *out, uint32_t ins) {
    int op = (ins >> 21) & 3, rd = (ins >> 16) & 0xF, rn = (ins >> 12) & 0xF, rs = (ins >> 8) & 0xF, rm = ins & 0xF;
    int x = (ins >> 5) & 1, y = (ins >> 6) & 1;
    if (op == 0) {
        L(t, out, "R[%d] = rt_qadd_flag(cpu, (uint32_t)(%s * %s), R[%d]);", rd, half(t, rm, x), half(t, rs, y), rn);
    } else if (op == 1) {
        const char *prod = S(t, "(uint32_t)(((int64_t)(int32_t)R[%d] * %s) >> 16)", rm, half(t, rs, y));
        if (x == 0) L(t, out, "R[%d] = rt_qadd_flag(cpu, %s, R[%d]);", rd, prod, rn);
        else L(t, out, "R[%d] = %s;", rd, prod);
    } else if (op == 2) {
        L(t, out, "acc = (((uint64_t)R[%d] << 32) | R[%d]) + (uint64_t)(int64_t)(%s * %s);", rd, rn,
          half(t, rm, x), half(t, rs, y));
        L(t, out, "R[%d] = (uint32_t)acc; R[%d] = (uint32_t)(acc >> 32);", rn, rd);
    } else {
        L(t, out, "R[%d] = (uint32_t)(%s * %s);", rd, half(t, rm, x), half(t, rs, y));
    }
}

/* Returns whether execution falls through when the instruction runs. */
static int arm_body(FT *t, Dec *d, Lines *out, uint32_t ins, int64_t addr, int64_t pc) {
    int top = (ins >> 25) & 7, rd = (ins >> 12) & 0xF, rn = (ins >> 16) & 0xF;
    if (top == 0) {
        if ((ins & 0x0FFFFFF0) == 0x012FFF10) return arm_bx(t, out, ins & 0xF, addr, 0);
        if ((ins & 0x0FFFFFF0) == 0x012FFF30) return arm_bx(t, out, ins & 0xF, addr, 1);
        if ((ins & 0x0FFF0FF0) == 0x016F0F10) return L(t, out, "R[%d] = rt_clz(R[%d]);", rd, ins & 0xF), 1;
        if ((ins & 0x0F900FF0) == 0x01000050) {
            int m = ins & 0xF, n = rn;
            switch ((ins >> 21) & 3) {
            case 0: L(t, out, "R[%d] = rt_qadd(cpu, R[%d], R[%d]);", rd, m, n); break;
            case 1: L(t, out, "R[%d] = rt_qsub(cpu, R[%d], R[%d]);", rd, m, n); break;
            case 2: L(t, out, "R[%d] = rt_qadd(cpu, R[%d], rt_qadd(cpu, R[%d], R[%d]));", rd, m, n, n); break;
            default: L(t, out, "R[%d] = rt_qsub(cpu, R[%d], rt_qadd(cpu, R[%d], R[%d]));", rd, m, n, n); break;
            }
            return 1;
        }
        if ((ins & 0x0F900090) == 0x01000080) return arm_dsp_mul(t, out, ins), 1;
        if ((ins & 0x0FB00FF0) == 0x01000090) {
            int rm = ins & 0xF;
            if (ins & (1u << 22)) L(t, out, "t = rt_r8(R[%d]); rt_w8(R[%d], R[%d]); R[%d] = t;", rn, rn, rm, rd);
            else L(t, out, "t = rt_ldr32(R[%d]); rt_w32(R[%d], R[%d]); R[%d] = t;", rn, rn, rm, rd);
            return 1;
        }
        if ((ins & 0x0FC000F0) == 0x00000090) {
            int rd_ = (ins >> 16) & 0xF, rn_ = (ins >> 12) & 0xF, rs = (ins >> 8) & 0xF, rm = ins & 0xF;
            if (ins & (1u << 21)) L(t, out, "R[%d] = R[%d] * R[%d] + R[%d];", rd_, rm, rs, rn_);
            else L(t, out, "R[%d] = R[%d] * R[%d];", rd_, rm, rs);
            if (ins & (1u << 20)) L(t, out, "cpu->n = R[%d] >> 31; cpu->z = R[%d] == 0;", rd_, rd_);
            return 1;
        }
        if ((ins & 0x0F8000F0) == 0x00800090) {
            int hi = (ins >> 16) & 0xF, lo = (ins >> 12) & 0xF, rs = (ins >> 8) & 0xF, rm = ins & 0xF;
            int sgn = (ins >> 22) & 1;
            const char *ty = sgn ? "int64_t" : "uint64_t", *cast = sgn ? "(int64_t)(int32_t)" : "(uint64_t)";
            L(t, out, "r = (uint64_t)((%s)%sR[%d] * %sR[%d]);", ty, cast, rm, cast, rs);
            if (ins & (1u << 21)) L(t, out, "r += ((uint64_t)R[%d] << 32) | R[%d];", hi, lo);
            L(t, out, "R[%d] = (uint32_t)r; R[%d] = (uint32_t)(r >> 32);", lo, hi);
            if (ins & (1u << 20)) L(t, out, "cpu->n = (uint32_t)(r >> 63); cpu->z = r == 0;");
            return 1;
        }
        if ((ins & 0x0E000090) == 0x00000090 && (ins & 0x60)) return arm_halfword(t, d, out, ins, addr, pc);
        if ((ins & 0x0FBF0FFF) == 0x010F0000) return L(t, out, "R[%d] = rt_mrs(cpu, %d);", rd, (ins >> 22) & 1), 1;
        if ((ins & 0x0FB0FFF0) == 0x0120F000) {
            set_add(t, &t->resume_sites, U(addr + 4));
            L(t, out, "rt_msr(cpu, %d, %d, R[%d]);", (ins >> 22) & 1, (ins >> 16) & 0xF, ins & 0xF);
            L(t, out, "RT_POLL_AT(cpu, " H ");", U(addr + 4));
            return 1;
        }
        if ((ins & 0x0FF000F0) == 0x01200070) return L(t, out, "rt_bkpt(cpu, " H ");", U(addr)), 1;
        return arm_dp(t, d, out, ins, addr, pc);
    }
    if (top == 1) {
        if ((ins & 0x0FB0F000) == 0x0320F000) {
            set_add(t, &t->resume_sites, U(addr + 4));
            L(t, out, "rt_msr(cpu, %d, %d, " H ");", (ins >> 22) & 1, (ins >> 16) & 0xF, imm_rot(ins));
            L(t, out, "RT_POLL_AT(cpu, " H ");", U(addr + 4));
            return 1;
        }
        return arm_dp(t, d, out, ins, addr, pc);
    }
    if (top == 2 || top == 3) {
        if (top == 3 && (ins & 0x10)) {
            unimpl_ins(t, d, ins);
            cat(t, out, &d->lines, "");
            return 1;
        }
        int load = (ins >> 20) & 1, byte = (ins >> 22) & 1;
        int pre = (ins >> 24) & 1, up = (ins >> 23) & 1, wb = (ins >> 21) & 1;
        Lines off_lines = {0};
        const char *off_expr;
        int is_const;
        int64_t off = 0;
        if (top == 2) {
            off = ins & 0xFFF;
            off_expr = S(t, H, U(off)), is_const = 1;
        } else {
            int rm = ins & 0xF, typ = (ins >> 5) & 3, n = (ins >> 7) & 0x1F;
            if ((typ == SHIFT_LSR || typ == SHIFT_ASR) && n == 0) n = 32;
            if (typ == SHIFT_ROR && n == 0) typ = SHIFT_RRX;
            L(t, &off_lines, "om = %s;", reg(t, rm, pc));
            off_expr = shift_imm_expr(t, "om", typ, n), is_const = 0;
        }
        return single_transfer(t, out, addr, load, byte ? "b" : "w", rd, rn, pre, up, wb, &off_lines, off_expr, pc, is_const, off);
    }
    if (top == 4) {
        int regs[16], n = 0;
        for (int r = 0; r < 16; r++)
            if (ins & (1u << r)) regs[n++] = r;
        if (!n) {
            unimpl_ins(t, d, ins);
            cat(t, out, &d->lines, "");
            return 1;
        }
        int unimpl;
        return block_transfer(t, out, addr, (ins >> 20) & 1, rn, regs, n, (ins >> 24) & 1, (ins >> 23) & 1, (ins >> 21) & 1,
                              (ins >> 22) & 1, addr + 12, 0, &unimpl);
    }
    if (top == 5) {
        int64_t target = U(pc + sext(ins & 0xFFFFFF, 24) * 4);
        int link = (ins >> 24) & 1;
        int64_t local = branch(t, out, addr, target, link, addr + 4, 1, 1);
        if (local >= 0) push_u32(t, &d->local_targets, U(local));
        return link;
    }
    if (top == 7) {
        if (ins & (1u << 24)) {
            set_add(t, &t->resume_sites, U(addr));
            L(t, out, "RT_SWI(cpu, %d, " H ");", (ins >> 16) & 0xFF, U(addr));
            return 1;
        }
        if (ins & 0x10) {
            int cp = (ins >> 8) & 0xF, opc1 = (ins >> 21) & 7, crn = rn, crm = ins & 0xF, opc2 = (ins >> 5) & 7;
            if (ins & (1u << 20)) {
                if (rd == 15) L(t, out, "rt_mrc_flags(cpu, %d, %d, %d, %d, %d);", cp, opc1, crn, crm, opc2);
                else L(t, out, "R[%d] = rt_mrc(cpu, %d, %d, %d, %d, %d);", rd, cp, opc1, crn, crm, opc2);
                return 1;
            }
            set_add(t, &t->resume_sites, U(addr)); /* cp15 wait-for-interrupt halts here */
            L(t, out, "RT_MCR(cpu, %d, %d, %d, %d, %d, %s, " H ");", cp, opc1, crn, crm, opc2, reg(t, rd, pc + 4), U(addr));
            return 1;
        }
    }
    unimpl_ins(t, d, ins);
    cat(t, out, &d->lines, "");
    return 1;
}

static void decode_arm(FT *t, Dec *d) {
    int64_t addr = d->addr, pc = addr + 8;
    uint32_t ins = u32(t, addr), cond = ins >> 28;
    if (cond == 0xF) {
        if (((ins >> 25) & 7) == 5) { /* BLX imm */
            int64_t target = U(pc + sext(ins & 0xFFFFFF, 24) * 4 + ((ins >> 23) & 2));
            branch(t, &d->lines, addr, target, 1, addr + 4, 1, 0);
            return;
        }
        if ((ins & 0x0D70F000) == 0x0550F000) {
            L(t, &d->lines, "/* pld */");
            return;
        }
        unimpl_ins(t, d, ins);
        return;
    }
    Lines body = {0};
    int falls = arm_body(t, d, &body, ins, addr, pc);
    d->lines.n = 0;
    if (cond != 14) {
        L(t, &d->lines, "if (COND_%s) {", COND[cond]);
        cat(t, &d->lines, &body, "    ");
        L(t, &d->lines, "}");
        d->falls = 1;
    } else {
        d->lines = body;
        d->falls = falls;
    }
}

/* ---- Thumb ---- */

/* MWCC Thumb switch: `add rY, pc ; ldrh rX, [rY, #k] ; lsl/asr ; add pc, rX` with `cmp rZ, #N`. 0 if not one. */
static int thumb_jump_table(FT *t, int64_t addr, int rx, U32s *targets) {
    for (int back = 1; back < 6; back++) {
        int64_t a = addr - back * 2;
        if (!in_func(t, a)) return 0;
        uint32_t hw = u16(t, a);
        if ((hw & 0xF800) == 0x8800 && (int)(hw & 7) == rx) { /* ldrh rx, [ry, #k] */
            int ry = (hw >> 3) & 7, k = (int)((hw >> 6) & 0x1F) * 2;
            int64_t b = a - 2;
            if (!in_func(t, b) || u16(t, b) != (0x4478u | (uint32_t)ry)) return 0; /* add ry, pc */
            int64_t n = -1;
            for (int back2 = 1; back2 < 6; back2++) {
                int64_t c = b - back2 * 2;
                if (in_func(t, c) && (u16(t, c) & 0xF800) == 0x2800) {
                    n = u16(t, c) & 0xFF;
                    break;
                }
            }
            if (n < 0) return 0;
            int64_t base = b + 4 + k;
            for (int64_t i = 0; i < n + 1; i++) push_u32(t, targets, U((addr + 4 + sext(u16(t, base + 2 * i), 16)) & ~(int64_t)1));
            return 1;
        }
    }
    return 0;
}

static void decode_thumb(FT *t, Dec *d) {
    int64_t addr = d->addr, pc = addr + 4;
    uint32_t hw = u16(t, addr);
    int top5 = hw >> 11, lo3 = hw & 7, mid3 = (hw >> 3) & 7;
    Lines *o = &d->lines;
    if (top5 <= 2) { /* shift by immediate */
        int typ = top5, n = (hw >> 6) & 0x1F;
        if ((typ == SHIFT_LSR || typ == SHIFT_ASR) && n == 0) n = 32;
        L(t, o, "m = R[%d];", mid3);
        const char *carry = shift_imm_carry(t, "m", typ, n);
        if (carry) L(t, o, "scv = %s;", carry);
        L(t, o, "R[%d] = rt_logic_s(cpu, %s);", lo3, shift_imm_expr(t, "m", typ, n));
        if (carry) L(t, o, "cpu->c = scv;");
        return;
    }
    if (top5 == 3) { /* add/sub register or imm3 */
        int imm = (hw >> 10) & 1, sub = (hw >> 9) & 1, v = (hw >> 6) & 7;
        const char *b = imm ? S(t, H, (uint32_t)v) : S(t, "R[%d]", v);
        dp(t, o, addr, sub ? 2 : 4, 1, lo3, S(t, "R[%d]", mid3), NULL, b, NULL);
        return;
    }
    if (top5 <= 7) { /* mov/cmp/add/sub imm8 */
        static const int ops[] = {13, 10, 4, 2};
        int rd = (hw >> 8) & 7;
        dp(t, o, addr, ops[top5 - 4], 1, rd, S(t, "R[%d]", rd), NULL, S(t, H, hw & 0xFF), NULL);
        return;
    }
    if ((hw & 0xFC00) == 0x4000) { /* ALU */
        int op = (hw >> 6) & 0xF, rd = lo3, rs = mid3;
        if (op == 2 || op == 3 || op == 4 || op == 7) {
            const char *fn = op == 2 ? "lsl" : op == 3 ? "lsr" : op == 4 ? "asr" : "ror";
            L(t, o, "sc = cpu->c; R[%d] = rt_logic_s(cpu, rt_%s_rc(R[%d], R[%d] & 0xFF, &sc)); cpu->c = sc;", rd, fn, rd, rs);
            return;
        }
        if (op == 9) {
            L(t, o, "R[%d] = rt_sub_s(cpu, 0, R[%d]);", rd, rs);
            return;
        }
        if (op == 13) {
            L(t, o, "R[%d] = rt_logic_s(cpu, R[%d] * R[%d]);", rd, rd, rs);
            return;
        }
        dp(t, o, addr, op, 1, rd, S(t, "R[%d]", rd), NULL, S(t, "R[%d]", rs), NULL);
        return;
    }
    if ((hw & 0xFC00) == 0x4400) { /* hi register ops / BX */
        int op = (hw >> 8) & 3, rd = lo3 | ((hw >> 4) & 8), rs = (hw >> 3) & 0xF;
        const char *src = reg(t, rs, pc);
        if (op == 3) {
            if (hw & 0x80) { /* BLX reg */
                reg_call(t, o, S(t, "R[%d]", rs), (addr + 2) | 1);
                return;
            }
            d->falls = 0;
            if (rs == 14) L(t, o, "RT_RETURN(R[14]);");
            else if (rs == 15) L(t, o, "rt_jump(cpu, " H "); return;", U(pc & ~(int64_t)3)); /* bx pc: ARM */
            else L(t, o, "rt_jump(cpu, R[%d]); return;", rs);
            return;
        }
        if (op == 1) {
            dp(t, o, addr, 10, 1, rd, reg(t, rd, pc), NULL, src, NULL);
            return;
        }
        int dpop = op == 0 ? 4 : 13;
        if (rd == 15) {
            const char *val;
            if (dpop == 4) {
                U32s targets = {0};
                if (thumb_jump_table(t, addr, rs, &targets) && targets.n) {
                    d->switch_n += targets.n;
                    for (int i = 0; i < targets.n; i++) push_u32(t, &d->local_targets, targets.v[i]);
                }
                val = S(t, H " + %s", U(pc), src);
            } else {
                if (rs == 14) {
                    d->falls = 0;
                    L(t, o, "RT_RETURN(R[14]);");
                    return;
                }
                val = src;
            }
            computed_jump(t, o, S(t, "(%s) & ~1u", val));
            d->computed = 1, d->falls = 0;
            return;
        }
        if (dpop == 4) L(t, o, "R[%d] = %s + %s;", rd, reg(t, rd, pc), src);
        else L(t, o, "R[%d] = %s;", rd, src);
        return;
    }
    if ((hw & 0xF800) == 0x4800) { /* ldr rd, [pc, #imm] */
        int rd = (hw >> 8) & 7;
        int64_t a = (pc & ~(int64_t)3) + (hw & 0xFF) * 4, v = literal(t, a, 4);
        if (v >= 0) L(t, o, "R[%d] = " H ";", rd, U(v));
        else L(t, o, "R[%d] = rt_ldr32(" H ");", rd, U(a));
        return;
    }
    if ((hw & 0xF000) == 0x5000) { /* register offset */
        static const char *const kinds[] = {"w", "h", "b", "sb", "w", "h", "b", "sh"};
        static const int loads[] = {0, 0, 0, 1, 1, 1, 1, 1};
        int op = (hw >> 9) & 7, ro = (hw >> 6) & 7;
        single_transfer(t, o, addr, loads[op], kinds[op], lo3, mid3, 1, 1, 0, NULL, S(t, "R[%d]", ro), pc, 0, 0);
        return;
    }
    if ((hw & 0xE000) == 0x6000) { /* imm5 word/byte */
        int byte = (hw >> 12) & 1, load = (hw >> 11) & 1;
        int64_t off = ((hw >> 6) & 0x1F) * (byte ? 1 : 4);
        single_transfer(t, o, addr, load, byte ? "b" : "w", lo3, mid3, 1, 1, 0, NULL, S(t, H, U(off)), pc, 1, off);
        return;
    }
    if ((hw & 0xF000) == 0x8000) { /* imm5 halfword */
        int64_t off = ((hw >> 6) & 0x1F) * 2;
        single_transfer(t, o, addr, (hw >> 11) & 1, "h", lo3, mid3, 1, 1, 0, NULL, S(t, H, U(off)), pc, 1, off);
        return;
    }
    if ((hw & 0xF000) == 0x9000) { /* sp-relative */
        int rd = (hw >> 8) & 7;
        int64_t off = (hw & 0xFF) * 4;
        single_transfer(t, o, addr, (hw >> 11) & 1, "w", rd, 13, 1, 1, 0, NULL, S(t, H, U(off)), pc, 1, off);
        return;
    }
    if ((hw & 0xF000) == 0xA000) { /* add rd, pc/sp, #imm */
        int rd = (hw >> 8) & 7;
        int64_t off = (hw & 0xFF) * 4;
        if (hw & (1u << 11)) L(t, o, "R[%d] = R[13] + " H ";", rd, U(off));
        else L(t, o, "R[%d] = " H ";", rd, U((pc & ~(int64_t)3) + off));
        return;
    }
    if ((hw & 0xFF00) == 0xB000) {
        L(t, o, "R[13] %s= " H ";", (hw & 0x80) ? "-" : "+", (hw & 0x7F) * 4);
        return;
    }
    if ((hw & 0xF600) == 0xB400) { /* push / pop */
        int pop = (hw >> 11) & 1, regs[9], n = 0, unimpl;
        for (int r = 0; r < 8; r++)
            if (hw & (1u << r)) regs[n++] = r;
        if (hw & 0x100) regs[n++] = pop ? 15 : 14;
        if (!n) { unimpl_ins(t, d, hw); return; }
        if (pop) d->falls = block_transfer(t, o, addr, 1, 13, regs, n, 0, 1, 1, 0, 0, 1, &unimpl);
        else d->falls = block_transfer(t, o, addr, 0, 13, regs, n, 1, 0, 1, 0, 0, 1, &unimpl);
        return;
    }
    if ((hw & 0xFF00) == 0xBE00) {
        L(t, o, "rt_bkpt(cpu, " H ");", U(addr));
        return;
    }
    if ((hw & 0xF000) == 0xC000) { /* ldmia / stmia */
        int load = (hw >> 11) & 1, rb = (hw >> 8) & 7, regs[8], n = 0, unimpl;
        for (int r = 0; r < 8; r++)
            if (hw & (1u << r)) regs[n++] = r;
        if (!n) { unimpl_ins(t, d, hw); return; }
        d->falls = block_transfer(t, o, addr, load, rb, regs, n, 0, 1, 1, 0, 0, 1, &unimpl);
        return;
    }
    if ((hw & 0xF000) == 0xD000) {
        int cond = (hw >> 8) & 0xF;
        if (cond == 0xF) {
            set_add(t, &t->resume_sites, U(addr));
            L(t, o, "RT_SWI(cpu, %d, " H ");", hw & 0xFF, U(addr));
            return;
        }
        if (cond == 0xE) { unimpl_ins(t, d, hw); return; }
        int64_t target = U(pc + sext(hw & 0xFF, 8) * 2);
        Lines body = {0};
        int64_t local = branch(t, &body, addr, target, 0, 0, 1, 1);
        if (local >= 0) push_u32(t, &d->local_targets, U(local));
        L(t, o, "if (COND_%s) {", COND[cond]);
        cat(t, o, &body, "    ");
        L(t, o, "}");
        return;
    }
    if ((hw & 0xF800) == 0xE000) {
        int64_t target = U(pc + sext(hw & 0x7FF, 11) * 2);
        int64_t local = branch(t, o, addr, target, 0, 0, 1, 1);
        if (local >= 0) push_u32(t, &d->local_targets, U(local));
        d->falls = 0;
        return;
    }
    if ((hw & 0xF800) == 0xF000) { /* BL/BLX prefix */
        uint32_t hw2 = in_func(t, addr + 2) || addr + 2 < (int64_t)t->m->base + t->m->size ? u16(t, addr + 2) : 0;
        if ((hw2 & 0xE800) == 0xE800) {
            int64_t off = sext(hw & 0x7FF, 11) * 4096 + ((hw2 & 0x7FF) << 1);
            int64_t target = U(pc + off);
            if (!(hw2 & 0x1000)) target &= ~(int64_t)3; /* BLX: an ARM target */
            d->size = 4;
            int64_t local = branch(t, o, addr, target, 1, (addr + 4) | 1, 1, (hw2 & 0x1000) != 0);
            if (local >= 0) push_u32(t, &d->local_targets, U(local));
            return;
        }
        L(t, o, "R[14] = " H ";", U(pc + sext(hw & 0x7FF, 11) * 4096));
        return;
    }
    if ((hw & 0xE800) == 0xE800) { /* lone BL/BLX suffix */
        int off = (hw & 0x7FF) << 1;
        reg_call(t, o, S(t, "(R[14] + " H ")%s", (uint32_t)off, (hw & 0x1000) ? "" : " & ~3u"), (addr + 2) | 1);
        return;
    }
    unimpl_ins(t, d, hw);
}

/* ---- functions ---- */

static Dec *decode(FT *t, uint32_t addr) {
    if (t->n_insns == t->cap_insns) {
        int cap = t->cap_insns ? t->cap_insns * 2 : 64;
        Dec *v = SDL_realloc(t->insns, (size_t)cap * sizeof *v);
        if (!v) {
            t->a.oom = 1;
            return NULL;
        }
        t->insns = v, t->cap_insns = cap;
    }
    Dec *d = &t->insns[t->n_insns];
    SDL_zerop(d);
    d->addr = addr, d->size = t->thumb ? 2 : 4, d->falls = 1;
    if (t->thumb) decode_thumb(t, d);
    else decode_arm(t, d);
    if (!rc_map_put(&t->insn_at, addr, t->n_insns)) t->a.oom = 1;
    t->n_insns++;
    return d;
}

static Dec *insn(const FT *t, uint32_t addr) {
    int k = rc_map_get(&t->insn_at, addr);
    return k < 0 ? NULL : &t->insns[k];
}

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

/* The addresses of the decoded instructions, sorted. */
static uint32_t *sorted_insns(FT *t) {
    uint32_t *v = arena_alloc(&t->a, (size_t)(t->n_insns + 1) * sizeof *v);
    if (!v) return NULL;
    for (int i = 0; i < t->n_insns; i++) v[i] = t->insns[i].addr;
    SDL_qsort(v, (size_t)t->n_insns, sizeof *v, cmp_u32);
    return v;
}

static void translate(FT *t) {
    int computed = 0;
    U32s work = {0};
    push_u32(t, &work, t->entry);
    while (work.n && !t->a.oom) {
        uint32_t a = work.v[--work.n];
        if (insn(t, a) || !in_func(t, a)) continue;
        Dec *d = decode(t, a);
        if (!d) return;
        computed |= d->computed && !d->switch_n;
        for (int i = 0; i < d->local_targets.n; i++) {
            set_add(t, &t->labels, d->local_targets.v[i]);
            push_u32(t, &work, d->local_targets.v[i]);
        }
        d = insn(t, a); /* decode may have moved the array */
        if (d->falls) push_u32(t, &work, U((int64_t)a + d->size));
    }
    if (computed || t->any_name) { /* an unresolved computed jump: every instruction, each one a target */
        for (int64_t a = t->faddr; a < t->fend && !t->a.oom;) {
            Dec *d = insn(t, U(a));
            if (!d) d = decode(t, U(a));
            if (!d) return;
            a += d->size;
        }
        for (int i = 0; i < t->n_insns; i++) set_add(t, &t->labels, t->insns[i].addr);
    }
    int any_computed = 0;
    for (int i = 0; i < t->n_insns; i++) any_computed |= t->insns[i].computed;
    if (t->any_name || any_computed) t->has_dispatch = 1;
    for (uint32_t s = 0; s < t->resume_sites.cap; s++)
        if (t->resume_sites.vals[s] >= 0 && insn(t, t->resume_sites.keys[s])) set_add(t, &t->labels, t->resume_sites.keys[s]);
}

typedef struct Out {
    char *s;
    size_t len, cap;
    int oom;
} Out;

static void out_put(Out *o, const char *s) {
    size_t n = SDL_strlen(s);
    if (o->len + n + 2 > o->cap) {
        size_t cap = (o->len + n + 2) * 2;
        char *ns = SDL_realloc(o->s, cap);
        if (!ns) {
            o->oom = 1;
            return;
        }
        o->s = ns, o->cap = cap;
    }
    if (o->len) o->s[o->len++] = '\n';
    memcpy(o->s + o->len, s, n + 1);
    o->len += n;
}

static void out_indented(Out *o, const char *s) { /* "        " + line */
    char buf[1024];
    SDL_snprintf(buf, sizeof buf, "        %s", s);
    if (SDL_strlen(s) + 8 < sizeof buf) out_put(o, buf);
    else o->oom = 1; /* no line is that long */
}

static void out_fmt(Out *o, const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    SDL_vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    out_put(o, buf);
}

/* The labels that are decoded instructions, sorted. */
static uint32_t *label_cases(FT *t, int *n) {
    uint32_t *v = arena_alloc(&t->a, (size_t)(t->labels.count + 1) * sizeof *v);
    *n = 0;
    if (!v) return NULL;
    for (uint32_t s = 0; s < t->labels.cap; s++)
        if (t->labels.vals[s] >= 0 && insn(t, t->labels.keys[s])) v[(*n)++] = t->labels.keys[s];
    SDL_qsort(v, (size_t)*n, sizeof *v, cmp_u32);
    return v;
}

char *rc_translate(RcGen *g, const RcFunction *f, uint32_t entry, const char *name, const char *any_name) {
    FT t = {0};
    t.g = g, t.f = f, t.m = f->module, t.faddr = f->addr, t.fend = (int64_t)f->addr + f->size;
    t.entry = entry, t.any_name = any_name, t.thumb = f->thumb;
    translate(&t);
    Out o = {0};
    uint32_t *addrs = sorted_insns(&t);
    int64_t first = t.n_insns ? addrs[0] : entry; /* min(insns, default=entry) */
    if (entry != first) set_add(&t, &t.labels, entry);
    int n_cases = 0;
    uint32_t *cases = t.has_dispatch ? label_cases(&t, &n_cases) : NULL;
    if (any_name) {
        out_fmt(&o, "void %s(CPU *cpu, uint32_t entry) {", name);
        out_put(&o, "    uint32_t tgt = entry;");
        out_put(&o, "    RT_SCRATCH;");
        out_put(&o, "    goto L__dispatch;");
    } else {
        out_fmt(&o, "void %s(CPU *cpu) {", name);
        out_put(&o, "    uint32_t tgt;");
        out_put(&o, "    RT_SCRATCH;");
        out_put(&o, "    if (__builtin_expect(cpu->resume_pc != 0, 0)) { tgt = cpu->resume_pc; cpu->resume_pc = 0; goto L__resume; }");
        if (entry != first) out_fmt(&o, "    goto L_%08x;", entry);
    }
    int64_t covered_end = -1;
    for (int i = 0; i < t.n_insns && !t.a.oom; i++) {
        uint32_t a = addrs[i];
        Dec *d = insn(&t, a);
        if (covered_end >= 0 && a < covered_end) continue; /* second half of a 4-byte Thumb BL */
        if (set_has(&t.labels, a)) out_fmt(&o, "L_%08x:;", a);
        out_put(&o, "    {");
        for (int k = 0; k < d->lines.n; k++) out_indented(&o, d->lines.v[k]);
        int64_t nxt = (int64_t)a + d->size;
        if (d->falls && !insn(&t, U(nxt))) { /* falls off the end (dsd split) or into undecoded bytes */
            Lines lines = {0};
            branch(&t, &lines, a, nxt, 0, 0, 0, 1);
            for (int k = 0; k < lines.n; k++) out_indented(&o, lines.v[k]);
        }
        out_put(&o, "    }");
        covered_end = nxt;
    }
    if (t.has_dispatch) {
        out_put(&o, "L__dispatch:");
        if (any_name) /* a jump to the return address is a return (Mobiclip's `mov pc, r6`) */
            out_put(&o, "    if (((tgt ^ cpu->ret_stack[cpu->ret_depth - 1]) & ~1u) == 0) return;");
        out_put(&o, "    switch (tgt & ~1u) {");
        for (int i = 0; i < n_cases; i++) out_fmt(&o, "    case " H ": goto L_%08x;", cases[i], cases[i]);
        out_put(&o, "    default: rt_jump(cpu, tgt); return;");
        out_put(&o, "    }");
    }
    if (!any_name) { /* save states: re-enter a thread at a resume site, poll target or branch target */
        int n = 0;
        uint32_t *v = label_cases(&t, &n);
        out_put(&o, "L__resume:");
        out_put(&o, "    switch (tgt & ~1u) {");
        for (int i = 0; i < n; i++) out_fmt(&o, "    case " H ": goto L_%08x;", v[i], v[i]);
        out_put(&o, "    default: rt_resume_failed(cpu, tgt); return;");
        out_put(&o, "    }");
    }
    out_put(&o, "}");
    int oom = t.a.oom || o.oom;
    arena_free(&t.a);
    SDL_free(t.insns);
    rc_map_free(&t.labels), rc_map_free(&t.resume_sites), rc_map_free(&t.insn_at);
    if (oom) {
        SDL_free(o.s);
        return NULL;
    }
    return o.s;
}
