/* Cheats, chosen on the System Settings menu's Cheats page (their settings are display settings, kept in
 * eggoftime.ini):
 *   - EXP and TP multipliers: what each defeated enemy gives is multiplied as the battle adds it to its rewards
 *     (rt_ct_battle_rewards), so the results, level ups and techs learned all follow from the multiplied total.
 *   - Infinite HP and MP: each frame, the party's HP and MP are put back to their maximum, in battle and out of it.
 *     A member who is down (HP 0) stays down: only a hit bigger than the maximum HP knocks one out.
 *   - Infinite money: each frame, the gold is put back to the most the game allows, 9,999,999.
 *   - Turn-based battles: the battle also pauses while a member's command list (Attack, Tech, Item) is up, not only
 *     in its tech and item lists as Wait does; Battle Mode is kept on Wait while it is on.
 *   - No random encounters: an event's battle with plain flags (the field's enemies) ends as it starts, as if won
 *     without a fight; the story's battles (bosses) still start.
 *
 * The game's data, Chrono Trigger DS: the characters' stats, 0x60 bytes each (Crono, Marle, Lucca, Robo, Frog, Ayla,
 * Magus): +0 max HP, +2 HP, +4 max MP, +6 MP (main 0x0202b244 and 0x0202b304 set HP and MP, capped at the maximum).
 * 0x8e0 bytes after them, the gold, 32-bit (main 0x0202c874 adds to it, up to 9,999,999).
 * 0x20 bytes before them, a pointer to the party: a character per slot, 0x80 set for none (main 0x0202a834).
 * In battle (overlays 0 and 3), two pointers in overlay 0's data: the members' battle copies, 0x80 bytes per party
 * slot (+3 HP, +7 MP, 16-bit and unaligned; +0x1d bit 7: down), written back to the stats when the battle ends
 * (ov003 0x021433c4); and the rewards, +0x4ee the EXP and +0x548 the TP (16-bit, as they are shared out: ov003
 * 0x0213044c, 0x0212fa50).
 * The battle's pause, in the same block as the members' copies (ov003): +0x15d5 nonzero stops the battle's time
 * (read by ov003 0x02131fd4 and 0x0216d868); +0x15d6 is Battle Mode as the battle began (0xff Wait, 0 Active, from
 * the save configuration *(0x020708d0) byte 0 bit 6: ov003 0x0215307c). The command menu (ov003 0x021621f0) puts
 * +0x15d6 in +0x15d5 for its tech and item lists and 0 on its command list (ov003 0x0216228c); +0x14eb bit 7: no
 * member commanded, +0x14f1: the list open (0 the commands).
 * The field's event scripts: opcode 0xd8 starts a battle (ov004 0x0212e5b0, the same in the Japanese version), two
 * flag bytes after it. It runs twice: the first time it sets the event state's +0x3b bit 0 (battle under way) and
 * waits; once the battle has ended (+0x3c bit 0) it clears that and steps past its 3 bytes. The event state is
 * *(0x020708d4); the script's position, 16-bit, at 0x0207b448, in *(0x0207b50c) + 0x2001. Flags seen: the Guardia
 * Forest's enemies 02 00, Magus's castle's 12 40 and 80 00, Magus 93 e0. The field's enemies' scripts take the player's control first (opcode 0xe3 00:
 * the event state's +0x43, 1 = the player walks; ov004 0x0212ea3c), and a battle's end gives it back. */
#include <SDL3/SDL.h>

#include "cheats.h"
#include "dispatch.h"
#include "display.h"
#include "rt.h"

#define STATS GAME_ADDR(0x0207291cu, 0x0207293cu)
#define PARTY (STATS - 0x20u)
#define GOLD (STATS + 0x8e0u)
#define GOLD_MAX 9999999u
#define BATTLE_MEMBERS GAME_ADDR(0x02118c0cu, 0x02118c2cu)
#define BATTLE_REWARDS GAME_ADDR(0x02118c10u, 0x02118c30u)
#define REWARD_EXP 0x4eeu
#define REWARD_TP 0x548u
#define CONFIG GAME_ADDR(0x020708d0u, 0x020708f0u)
#define PAUSE 0x15d5u
#define BATTLE_WAIT 0x15d6u
#define COMMANDED 0x14ebu
#define LIST_OPEN 0x14f1u
#define EVENT_STATE GAME_ADDR(0x020708d4u, 0x020708f4u)
#define EVENT_PC GAME_ADDR(0x0207b448u, 0x0207b468u)
#define EVENT_SCRIPT GAME_ADDR(0x0207b50cu, 0x0207b52cu)

static const int multipliers[] = {1, 2, 4, 8, 10}; /* SET_CHEAT_EXP and SET_CHEAT_TP values */

static int in_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }

/* What the enemy just added to the 16-bit reward at a (from was there before) multiplied, up to 0xFFFF. */
static void multiply_reward(uint32_t a, uint32_t from, int setting) {
    uint32_t now = rt_r16(a), m = (uint32_t)multipliers[display_setting_get(setting)];
    if (now <= from || m == 1) return;
    rt_w16(a, SDL_min(now + (now - from) * (m - 1), 0xFFFFu));
}

/* ov000 0x021111f4 (Japanese 0x02111214), when an enemy is defeated: adds its EXP, gold and TP to the battle's
 * rewards (and its item to the drops). */
void rt_ct_battle_rewards(CPU *cpu) {
    uint32_t rewards = rt_r32(BATTLE_REWARDS);
    uint32_t exp = rt_r16(rewards + REWARD_EXP), tp = rt_r16(rewards + REWARD_TP);
    rt_call_wrapped(cpu, "ov000", GAME_ADDR(0x021111f4u, 0x02111214u));
    if (!in_ram(rewards)) return;
    multiply_reward(rewards + REWARD_EXP, exp, SET_CHEAT_EXP);
    multiply_reward(rewards + REWARD_TP, tp, SET_CHEAT_TP);
}

/* ov003 0x0216228c, each frame the battle's command list is up: it unpauses the battle, then takes the keys (and may
 * open a list or the targets, or close the menu). Turn-based battles pauses it again while the command list stays. */
void rt_ct_battle_command(CPU *cpu) {
    rt_call_wrapped(cpu, "ov003", 0x0216228cu);
    uint32_t b = rt_r32(BATTLE_MEMBERS);
    if (!display_setting_get(SET_CHEAT_TURNS) || !in_ram(b)) return;
    if (!(rt_r8(b + COMMANDED) & 0x80) && !rt_r8(b + LIST_OPEN)) rt_w8(b + PAUSE, 0xff);
}

/* 16-bit values in the battle copies are unaligned. */
static uint32_t r16u(uint32_t a) { return rt_r8(a) | rt_r8(a + 1) << 8; }
static void w16u(uint32_t a, uint32_t v) { rt_w8(a, v & 0xFF), rt_w8(a + 1, v >> 8); }

void cheats_frame(void) {
    if (display_setting_get(SET_CHEAT_TURNS)) { /* Battle Mode: Wait, and in a battle already begun */
        uint32_t cfg = rt_r32(CONFIG), b = rt_r32(BATTLE_MEMBERS);
        if (in_ram(cfg)) rt_w8(cfg, rt_r8(cfg) | 0x40u);
        if (rt_overlay_resident(0) && rt_overlay_resident(3) && in_ram(b)) rt_w8(b + BATTLE_WAIT, 0xff);
    }
    if (display_setting_get(SET_CHEAT_GOLD)) rt_w32(GOLD, GOLD_MAX);
    int hp = display_setting_get(SET_CHEAT_HP), mp = display_setting_get(SET_CHEAT_MP);
    if (!hp && !mp) return;
    for (uint32_t c = 0; c < 7; c++) {
        uint32_t s = STATS + 0x60u * c;
        if (hp && rt_r16(s + 2)) rt_w16(s + 2, rt_r16(s));
        if (mp) rt_w16(s + 6, rt_r16(s + 4));
    }
    uint32_t members = rt_r32(BATTLE_MEMBERS), party = rt_r32(PARTY);
    if (!rt_overlay_resident(0) || !rt_overlay_resident(3) || !in_ram(members) || !in_ram(party)) return;
    for (uint32_t slot = 0; slot < 3; slot++) {
        uint32_t c = rt_r8(party + slot), b = members + 0x80u * slot, s = STATS + 0x60u * c;
        if (c >= 7 || (rt_r8(b + 0x1d) & 0x80)) continue;
        if (hp && r16u(b + 3)) w16u(b + 3, rt_r16(s));
        if (mp) w16u(b + 7, rt_r16(s + 4));
    }
}


/* The event script at its position (op 0 there), 0 when it is not in RAM. */
static uint32_t event_script(void) {
    uint32_t script = rt_r32(EVENT_SCRIPT) + 0x2001u + rt_r16(EVENT_PC);
    return in_ram(script) ? script : 0;
}

/* 1 if the battle at a (opcode 0xd8) is one No random encounters skips: the field's enemies'.
 * shortcut: a boss = 0x80 in the second flag byte, from four samples (Guardia Forest's enemies 02 00, Magus's
 * castle's 12 40 and 80 00, Magus 93 e0); change if a boss turns out skipped. */
static int skipped_battle(uint32_t a) {
    uint32_t st = rt_r32(EVENT_STATE);
    return display_setting_get(SET_CHEAT_ENCOUNTERS) && a && in_ram(st) && !(rt_r8(st + 0x3b) & 1) &&
           rt_r8(a) == 0xd8 && !(rt_r8(a + 2) & 0x80);
}

/* ov004 0x0212e5b0, the event opcode 0xd8 (a battle): No random encounters marks a skipped battle as ended before it
 * starts, so the script goes on past it as after a battle, and gives the player's control back. */
void rt_ct_event_battle(CPU *cpu) {
    uint32_t script = event_script();
    if (skipped_battle(script)) {
        uint32_t st = rt_r32(EVENT_STATE);
        rt_w8(st + 0x3c, rt_r8(st + 0x3c) | 1);
        rt_w8(st + 0x43, 1); /* the player's control back, as a battle's end gives it */
    }
    rt_call_wrapped(cpu, "ov004", 0x0212e5b0u);
}

/* The field enemies' battles: their scripts take the player's control (0xe3 00), set the enemies up and show them,
 * move the camera (0xe7) and the party to its places (0xd9, 6 bytes), then start the battle (0xd8). With a skipped
 * battle within reach after 0xe3 00, the script goes straight past it: the enemies never show and the player keeps
 * control. shortcut: the battle is found by its bytes (0xd9 7 bytes before a 0xd8) within 0x80 bytes, not by
 * decoding the opcodes between; decode them if a false match turns up. */
void rt_ct_event_control(CPU *cpu) {
    uint32_t script = event_script();
    if (script && display_setting_get(SET_CHEAT_ENCOUNTERS) && rt_r8(script + 1) == 0)
        for (uint32_t i = 9; i < 0x80; i++)
            if (rt_r8(script + i - 7) == 0xd9 && skipped_battle(script + i)) {
                rt_w16(EVENT_PC, rt_r16(EVENT_PC) + i);
                rt_ct_event_battle(cpu); /* ends at once, the script going on after it */
                return;
            }
    rt_call_wrapped(cpu, "ov004", 0x0212ea3cu);
}

