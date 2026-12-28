/* The runtime's compiled copies of recomp.h's small functions, for the game code TinyCC builds on Android (recomp.h:
 * TinyCC inlines nothing). Generated code is their only caller. */
#include "rt.h"

RT_API uint32_t rt_x_logic_s(CPU *cpu, uint32_t r);
RT_API uint32_t rt_x_logic_s(CPU *cpu, uint32_t r) { return rt_logic_s(cpu, r); }
RT_API uint32_t rt_x_add_s(CPU *cpu, uint32_t a, uint32_t b);
RT_API uint32_t rt_x_add_s(CPU *cpu, uint32_t a, uint32_t b) { return rt_add_s(cpu, a, b); }
RT_API uint32_t rt_x_adc_s(CPU *cpu, uint32_t a, uint32_t b);
RT_API uint32_t rt_x_adc_s(CPU *cpu, uint32_t a, uint32_t b) { return rt_adc_s(cpu, a, b); }
RT_API uint32_t rt_x_sub_s(CPU *cpu, uint32_t a, uint32_t b);
RT_API uint32_t rt_x_sub_s(CPU *cpu, uint32_t a, uint32_t b) { return rt_sub_s(cpu, a, b); }
RT_API uint32_t rt_x_sbc_s(CPU *cpu, uint32_t a, uint32_t b);
RT_API uint32_t rt_x_sbc_s(CPU *cpu, uint32_t a, uint32_t b) { return rt_sbc_s(cpu, a, b); }
RT_API uint32_t rt_x_ror(uint32_t v, uint32_t n);
RT_API uint32_t rt_x_ror(uint32_t v, uint32_t n) { return rt_ror(v, n); }
RT_API uint32_t rt_x_clz(uint32_t v);
RT_API uint32_t rt_x_clz(uint32_t v) { return rt_clz(v); }
RT_API uint32_t rt_x_lsl_r(uint32_t v, uint32_t a);
RT_API uint32_t rt_x_lsl_r(uint32_t v, uint32_t a) { return rt_lsl_r(v, a); }
RT_API uint32_t rt_x_lsr_r(uint32_t v, uint32_t a);
RT_API uint32_t rt_x_lsr_r(uint32_t v, uint32_t a) { return rt_lsr_r(v, a); }
RT_API uint32_t rt_x_asr_r(uint32_t v, uint32_t a);
RT_API uint32_t rt_x_asr_r(uint32_t v, uint32_t a) { return rt_asr_r(v, a); }
RT_API uint32_t rt_x_ror_r(uint32_t v, uint32_t a);
RT_API uint32_t rt_x_ror_r(uint32_t v, uint32_t a) { return rt_ror_r(v, a); }
RT_API uint32_t rt_x_lsl_rc(uint32_t v, uint32_t a, uint32_t *c);
RT_API uint32_t rt_x_lsl_rc(uint32_t v, uint32_t a, uint32_t *c) { return rt_lsl_rc(v, a, c); }
RT_API uint32_t rt_x_lsr_rc(uint32_t v, uint32_t a, uint32_t *c);
RT_API uint32_t rt_x_lsr_rc(uint32_t v, uint32_t a, uint32_t *c) { return rt_lsr_rc(v, a, c); }
RT_API uint32_t rt_x_asr_rc(uint32_t v, uint32_t a, uint32_t *c);
RT_API uint32_t rt_x_asr_rc(uint32_t v, uint32_t a, uint32_t *c) { return rt_asr_rc(v, a, c); }
RT_API uint32_t rt_x_ror_rc(uint32_t v, uint32_t a, uint32_t *c);
RT_API uint32_t rt_x_ror_rc(uint32_t v, uint32_t a, uint32_t *c) { return rt_ror_rc(v, a, c); }
RT_API uint32_t rt_x_qadd(CPU *cpu, uint32_t a, uint32_t b);
RT_API uint32_t rt_x_qadd(CPU *cpu, uint32_t a, uint32_t b) { return rt_qadd(cpu, a, b); }
RT_API uint32_t rt_x_qsub(CPU *cpu, uint32_t a, uint32_t b);
RT_API uint32_t rt_x_qsub(CPU *cpu, uint32_t a, uint32_t b) { return rt_qsub(cpu, a, b); }
RT_API uint32_t rt_x_qadd_flag(CPU *cpu, uint32_t a, uint32_t b);
RT_API uint32_t rt_x_qadd_flag(CPU *cpu, uint32_t a, uint32_t b) { return rt_qadd_flag(cpu, a, b); }
RT_API uint32_t rt_x_r32(uint32_t a);
RT_API uint32_t rt_x_r32(uint32_t a) { return rt_r32(a); }
RT_API uint32_t rt_x_ldr32(uint32_t a);
RT_API uint32_t rt_x_ldr32(uint32_t a) { return rt_ldr32(a); }
RT_API uint32_t rt_x_r16(uint32_t a);
RT_API uint32_t rt_x_r16(uint32_t a) { return rt_r16(a); }
RT_API uint32_t rt_x_ldrsh(uint32_t a);
RT_API uint32_t rt_x_ldrsh(uint32_t a) { return rt_ldrsh(a); }
RT_API uint32_t rt_x_r8(uint32_t a);
RT_API uint32_t rt_x_r8(uint32_t a) { return rt_r8(a); }
RT_API void rt_x_ret_push(CPU *cpu, uint32_t ret);
RT_API void rt_x_ret_push(CPU *cpu, uint32_t ret) { rt_ret_push(cpu, ret); }
RT_API void rt_x_ret_pop(CPU *cpu);
RT_API void rt_x_ret_pop(CPU *cpu) { rt_ret_pop(cpu); }

/* The stores, with the watched word's case (RT_WATCH) out of line: inlined, its call made every store save and restore
 * registers. */
#define STORE(n, type, align)                                                                                      \
    static __attribute__((noinline)) void n##_other(uint32_t a, uint32_t v) { rt_##n(a, v); }                       \
    RT_API void rt_x_##n(uint32_t a, uint32_t v);                                                                  \
    RT_API void rt_x_##n(uint32_t a, uint32_t v) {                                                                 \
        uint32_t at = a & ~(uint32_t)(align);                                                                      \
        if (__builtin_expect(RT_IS_MAIN(at) && (at & ~3u) != rt_watch_word, 1)) {                                  \
            type t = (type)v;                                                                                      \
            memcpy(&rt_main_ram[at & (RT_MAIN_RAM_SIZE - 1)], &t, sizeof t);                                       \
            return;                                                                                                \
        }                                                                                                          \
        n##_other(a, v);                                                                                           \
    }
STORE(w32, uint32_t, 3)
STORE(w16, uint16_t, 1)
STORE(w8, uint8_t, 0)

/* The host's memory for the words a.. of a whole LDM or STM (64 bytes at most) in main RAM or in the DTCM, where the
 * stacks are; NULL: elsewhere, or across an edge. */
static inline uint8_t *block_at(uint32_t a) {
    enum { MOST = 64 };
    if (a - rt_dtcm_base <= RT_DTCM_SIZE - MOST) return &rt_dtcm[a - rt_dtcm_base];
    if (!RT_IS_MAIN(a) || !RT_IS_MAIN(a + MOST - 4)) return NULL;
    uint32_t at = a & (RT_MAIN_RAM_SIZE - 1);
    return at <= RT_MAIN_RAM_SIZE - MOST ? &rt_main_ram[at] : NULL;
}

RT_API void rt_x_ldm(CPU *cpu, uint32_t a, uint32_t regs);
RT_API void rt_x_ldm(CPU *cpu, uint32_t a, uint32_t regs) {
    const uint8_t *p = block_at(a & ~3u);
    if (__builtin_expect(!p, 0)) {
        for (; regs; regs &= regs - 1, a += 4) cpu->r[__builtin_ctz(regs)] = rt_r32(a);
        return;
    }
    for (; regs; regs &= regs - 1, p += 4) memcpy(&cpu->r[__builtin_ctz(regs)], p, 4);
}

RT_API void rt_x_stm(CPU *cpu, uint32_t a, uint32_t regs);
RT_API void rt_x_stm(CPU *cpu, uint32_t a, uint32_t regs) {
    uint8_t *p = rt_watch_word == ~0u ? block_at(a & ~3u) : NULL;
    if (__builtin_expect(!p, 0)) {
        for (; regs; regs &= regs - 1, a += 4) rt_w32(a, cpu->r[__builtin_ctz(regs)]);
        return;
    }
    for (; regs; regs &= regs - 1, p += 4) memcpy(p, &cpu->r[__builtin_ctz(regs)], 4);
}
