/* Game-display task body at 0x2b1f8.
 *
 * 0x2b1f8 (task word at g13):
 *   - runtime flag 0x508000 bit 5 set: return at once;
 *   - task word bit 30 clear: draw the HUD (fr_display_hud_2b20c) and
 *     store the word back without bit 28;
 *   - bits 24, 23 and 21 call the helpers 0x2b9fc, 0x2bf50 and 0x2b950,
 *     which are not ported: the task is refused while any of them is set;
 *   - call the event queue 0x2ab94, then return if task bit 26 is set,
 *     else call the mode handler [0x3178c + byte 0x500048 * 4].
 *
 * 0x2ab94 turns the task word's event bits into sound codes. Each code
 * goes into the 16-entry ring at task + 0x5c (head at 0x5b, tail at 0x6c),
 * and one queued code per frame is written to the sound latch 0x01c00008.
 * The timers at task bytes 0x6d and 0x6e count down (each stored back as
 * a halfword, so the byte after it is cleared). During the fight phases
 * 8 and 9, the hits each fighter took since the last frame (+0x1e20, then
 * cleared) are called out with their count and restart that side's timer.
 *
 * The mode handlers ported here are the ones the round's frames use:
 * 0x2ccd0 (the round intro text), 0x2d174 (the result screen after the
 * replay) and 0x2db88..0x2db90; every one ends at 0x2dae8, which
 * decrements the signed halfword at 0x50004a.
 *
 * Each routine is translated with its exact instruction count; the bal
 * helpers 0x2b180 and 0x2b194 leave g14 pointing after the last bal. */
#include "vf2/recovered/fight_display_task.h"

#include "fight_frame_internal.h"

#define DISPLAY_TASK_ENTRY UINT32_C(0x0002b1f8)
#define RUNTIME_FLAGS UINT32_C(0x00508000)
#define FIGHTER0_RECORD UINT32_C(0x00500804)
#define FIGHTER1_RECORD UINT32_C(0x00500808)
#define FIGHTER0_FLAGS UINT32_C(0x0050083c)
#define FIGHTER1_FLAGS UINT32_C(0x00500840)
#define SETTINGS_POINTER UINT32_C(0x0050016c)
#define FRAME_COUNTER UINT32_C(0x00500020)
#define RUN_MODE UINT32_C(0x0050002b)
#define RUN_PHASE UINT32_C(0x00500031)
#define MODE_INDEX UINT32_C(0x00500048)
#define MODE_COUNTER UINT32_C(0x0050004a)
#define GAME_MODE UINT32_C(0x0050004c)
#define ROUND_FLAGS UINT32_C(0x00500068)
#define ROUND_TIME UINT32_C(0x005000a2)
#define MODE_HANDLERS UINT32_C(0x0003178c)
#define SOUND_LATCH UINT32_C(0x01c00008)

#define HANDLER_COUNT UINT32_C(0x0002dae8)
#define HANDLER_ROUND_INTRO UINT32_C(0x0002ccd0)
#define HANDLER_RESULT UINT32_C(0x0002d174)

/* Task bits whose helpers run before 0x2ab94 is called. */
#define PRE_EVENT_BITS UINT32_C(0x01a00000)

#define G(n) FR_G(x, n)

/* ---- 0x2ab94: the event queue ------------------------------------- */

typedef struct events {
    uint32_t task;
    uint32_t head; /* r8 */
    uint32_t word; /* r10 */
} events;

/* bal 0x2b194: stob r3 at the ring head, advance it, bx (g14). */
static void push(fr_ctx *x, events *e, uint32_t code, uint32_t bal)
{
    fr_stob(x, e->task + 0x5cu + e->head, code);
    e->head = (e->head + 1u) & 15u;
    G(14) = bal + 4u;
    fr_n(x, 5u);
}

/* A list of codes ending in 0xff, pushed through bal 0x2b180, which
 * returns to the loop through r7. Counts the clrbit and three lda. */
static void push_list(fr_ctx *x, events *e, uint32_t bit, uint32_t list,
                      uint32_t bal)
{
    e->word &= ~(UINT32_C(1) << bit);
    fr_n(x, 4u);
    for (;;) {
        const uint32_t code = fr_ldob(x, list);

        fr_cmpo(x, code, 0xffu);
        fr_n(x, 2u);
        if (code == 0xffu || x->status != VF2_OK) {
            return;
        }
        list += 1u;
        fr_n(x, 1u);
        fr_stob(x, e->task + 0x5cu + e->head, code);
        e->head = (e->head + 1u) & 15u;
        G(14) = bal + 4u;
        fr_n(x, 5u);
    }
}

static uint32_t divo10(uint32_t value) { return value / 10u; }

/* The round time for side 0: tens (32 + n, when nonzero) and ones. */
static void time_side0(fr_ctx *x, events *e, uint32_t time, uint32_t mode,
                       uint32_t side_mode, uint32_t bal_tens,
                       uint32_t bal_ones)
{
    fr_cmpo(x, 1u, mode);
    fr_n(x, 1u);
    if (mode == 1u) {
        return;
    }
    fr_cmpo(x, 0u, time);
    fr_n(x, 1u);
    if (time == 0u) {
        return;
    }
    fr_cmpo(x, 0u, mode);
    fr_n(x, 1u);
    if (mode != 0u) {
        fr_cmpo(x, 0u, side_mode);
        fr_n(x, 1u);
        if (side_mode != 0u) {
            return;
        }
    }
    fr_cmpo(x, 0u, divo10(time));
    fr_n(x, 3u);
    if (divo10(time) != 0u) {
        fr_n(x, 2u);
        push(x, e, 32u + divo10(time), bal_tens);
    }
    fr_n(x, 1u);
    push(x, e, time % 10u, bal_ones);
}

/* The same for side 1: tens 0x60 + n and ones 0x40 + n. */
static void time_side1(fr_ctx *x, events *e, uint32_t time, uint32_t mode,
                       uint32_t side_mode, uint32_t bal_tens,
                       uint32_t bal_ones)
{
    fr_cmpo(x, 0u, mode);
    fr_n(x, 1u);
    if (mode == 0u) {
        return;
    }
    fr_cmpo(x, 0u, time);
    fr_n(x, 1u);
    if (time == 0u) {
        return;
    }
    fr_cmpo(x, 1u, mode);
    fr_n(x, 1u);
    if (mode != 1u) {
        fr_cmpo(x, 1u, side_mode);
        fr_n(x, 1u);
        if (side_mode != 1u) {
            return;
        }
    }
    fr_cmpo(x, 0u, divo10(time));
    fr_n(x, 3u);
    if (divo10(time) != 0u) {
        fr_n(x, 2u);
        push(x, e, 0x60u + divo10(time), bal_tens);
    }
    fr_n(x, 3u);
    push(x, e, 0x40u + time % 10u, bal_ones);
}

/* Bits 9 and 8: a random two-digit code for one side, unless that side's
 * flags word has bit 1 set, where it repeats every fourth frame. */
static void random_event(fr_ctx *x, events *e, uint32_t bit, uint32_t flags,
                         uint32_t prefix, uint32_t marker, uint32_t tens,
                         uint32_t ones, uint32_t base)
{
    uint32_t value = 0u;

    fr_call(x, UINT32_C(0x000094d0), fr_random_94d0);
    value = G(0) & 0xffu;
    fr_n(x, 5u);
    if (fr_bit(x, 1u, fr_ld(x, fr_ld(x, flags)))) {
        G(0) = fr_ld(x, FRAME_COUNTER) & 3u;
        fr_cmpo(x, 0u, G(0));
        fr_n(x, 3u);
        if (G(0) != 0u) {
            fr_n(x, 1u);
            return;
        }
    } else {
        uint32_t check = 0u;

        e->word &= ~(UINT32_C(1) << bit);
        value = fr_ldob(x, fr_ld(x, SETTINGS_POINTER) + 0x3001u);
        check = value % 17u;
        fr_cmpo(x, 0u, check);
        fr_n(x, 5u);
        if (check == 0u) {
            fr_n(x, 1u);
            push(x, e, prefix, base + 0x20u);
            e->word |= UINT32_C(1) << marker;
            fr_n(x, 1u);
        }
    }
    fr_n(x, 3u);
    push(x, e, tens + value / 16u, base + 0x34u);
    fr_n(x, 3u);
    push(x, e, ones + value % 16u, base + 0x44u);
}

/* Bit 18, one side: its code (or, with settings bit 6, the random
 * event's bit) and a second code while the round time is running. */
static void ready_side(fr_ctx *x, events *e, uint32_t random_bit,
                       uint32_t code, uint32_t second, uint32_t base)
{
    fr_n(x, 3u);
    if (fr_bit(x, 6u, fr_ldob(x, fr_ld(x, SETTINGS_POINTER) + 0x3351u))) {
        e->word |= UINT32_C(1) << random_bit;
        fr_n(x, 2u);
        return;
    }
    fr_n(x, 1u);
    push(x, e, code, base + 0x24u);
    {
        const uint32_t time = fr_ld(x, ROUND_TIME);

        fr_cmpo(x, 0u, time);
        fr_n(x, 2u);
        if (time == 0u) {
            return;
        }
    }
    fr_n(x, 1u);
    push(x, e, second, base + 0x38u);
}

/* One fighter's hits this frame (+0x1e20, cleared): its callout and the
 * count, then its timer: 36 frames, halved unless the count is 30 or more
 * or one of the three guard flags is set. Returns the timer byte r11/r12,
 * which keeps its earlier value when nothing was hit. */
static uint32_t hits(fr_ctx *x, events *e, int side, uint32_t timer)
{
    const uint32_t self = side == 0 ? G(7) : G(8);
    const uint32_t other = side == 0 ? G(8) : G(7);
    const uint32_t count = fr_ldos(x, self + 0x1e20u);
    const uint32_t mode = fr_ldob(x, GAME_MODE);
    const uint32_t base = side == 0 ? UINT32_C(0x0002af80) : UINT32_C(0x0002b018);

    fr_cmpo(x, 0u, count);
    fr_stos(x, self + 0x1e20u, 0u);
    fr_n(x, 6u);
    if (count == 0u) {
        return timer;
    }
    fr_cmpo(x, side == 0 ? 1u : 0u, mode);
    fr_n(x, 1u);
    if (mode == (side == 0 ? 1u : 0u)) {
        return timer;
    }
    fr_n(x, 1u);
    push(x, e, side == 0 ? 0x97u : 0x9fu, base);
    fr_n(x, 1u);
    push(x, e, side == 0 ? 0x90u : 0x98u, base + 8u);
    e->word |= UINT32_C(1) << (side == 0 ? 12u : 11u);
    fr_n(x, 2u);
    push(x, e, side == 0 ? 31u : 0x5fu, base + 0x14u);
    fr_n(x, 1u);
    push(x, e, side == 0 ? 0x3fu : 0x7fu, base + 0x1cu);
    fr_cmpo(x, 0u, count / 10u);
    fr_n(x, 5u);
    if (count / 10u != 0u) {
        push(x, e, (side == 0 ? 32u : 0x60u) + count / 10u, base + 0x34u);
    }
    fr_n(x, side == 0 ? 1u : 3u);
    push(x, e, (side == 0 ? 0u : 0x40u) + count % 10u,
         base + (side == 0 ? 0x3cu : 0x44u));
    e->word &= ~(UINT32_C(1) << 13u);
    timer = 36u;
    fr_cmpo(x, 30u, count);
    fr_n(x, 3u);
    if (count < 30u) {
        fr_n(x, 2u);
        if (!fr_bit(x, 18u, fr_ld(x, self + 0x1a4u))) {
            fr_n(x, 2u);
            if (!fr_bit(x, 14u, fr_ld(x, other + 0x1a4u))) {
                fr_n(x, 2u);
                if (!fr_bit(x, 14u, fr_ld(x, self + 0x828u))) {
                    timer >>= 1u;
                    fr_n(x, 1u);
                }
            }
        }
    }
    fr_stob(x, e->task + (side == 0 ? 0x6du : 0x6eu), timer);
    fr_n(x, 1u);
    return timer;
}

/* ldob, cmpo, subo, be and the stos of the decremented byte. */
static uint32_t count_down(fr_ctx *x, uint32_t address)
{
    const uint32_t value = fr_ldob(x, address);

    fr_cmpo(x, 0u, value);
    fr_n(x, 4u);
    if (value != 0u) {
        fr_stos(x, address, value - 1u);
        fr_n(x, 1u);
    }
    return value;
}

static void events_2ab94(fr_ctx *x)
{
    events ev;
    events *e = &ev;
    uint32_t tail = 0u;
    uint32_t r11 = 0u;
    uint32_t r12 = 0u;

    e->task = G(13);
    G(7) = fr_ld(x, FIGHTER0_RECORD);
    G(8) = fr_ld(x, FIGHTER1_RECORD);
    e->head = fr_ldob(x, e->task + 0x5bu);
    tail = fr_ldob(x, e->task + 0x6cu);
    e->word = fr_ld(x, e->task);
    fr_n(x, 5u);
    r11 = count_down(x, e->task + 0x6du);
    r12 = count_down(x, e->task + 0x6eu);

    fr_n(x, 1u);
    if (fr_bit(x, 19u, e->word)) {
        push_list(x, e, 19u, UINT32_C(0x0002b1b1), UINT32_C(0x0002ac00));
    }
    fr_n(x, 1u);
    if (fr_bit(x, 17u, e->word)) {
        push_list(x, e, 17u, UINT32_C(0x0002b1a8), UINT32_C(0x0002ac2c));
    }
    fr_n(x, 1u);
    if (fr_bit(x, 16u, e->word)) {
        push_list(x, e, 16u, UINT32_C(0x0002b1ad), UINT32_C(0x0002ac58));
    }
    fr_n(x, 1u);
    if (fr_bit(x, 10u, e->word)) {
        e->word &= ~(UINT32_C(1) << 10u);
        fr_n(x, 2u);
        push(x, e, 0xa0u, UINT32_C(0x0002ac68));
        fr_n(x, 1u);
        push(x, e, 0xa8u, UINT32_C(0x0002ac70));
    }
    fr_n(x, 1u);
    if (fr_bit(x, 9u, e->word)) {
        random_event(x, e, 9u, FIGHTER0_FLAGS, 0x92u, 7u, 32u, 0u,
                     UINT32_C(0x0002aca8));
    }
    fr_n(x, 1u);
    if (fr_bit(x, 8u, e->word)) {
        random_event(x, e, 8u, FIGHTER1_FLAGS, 0x9au, 6u, 0x60u, 0x40u,
                     UINT32_C(0x0002ad24));
    }
    fr_n(x, 1u);
    if (fr_bit(x, 18u, e->word)) {
        const uint32_t flags0 = fr_ld(x, fr_ld(x, FIGHTER0_FLAGS));
        const uint32_t flags1 = fr_ld(x, fr_ld(x, FIGHTER1_FLAGS));

        fr_n(x, 6u);
        if (fr_bit(x, 0u, flags0 | flags1)) {
            e->word &= ~(UINT32_C(1) << 18u);
            fr_n(x, 2u);
            if (fr_bit(x, 0u, flags0)) {
                ready_side(x, e, 9u, 0xa1u, 0x9au, UINT32_C(0x0002ad94));
            }
            fr_n(x, 1u);
            if (fr_bit(x, 0u, flags1)) {
                ready_side(x, e, 8u, 0xa9u, 0x92u, UINT32_C(0x0002add0));
            }
        }
    }
    fr_n(x, 1u);
    if (fr_bit(x, 14u, e->word)) {
        const uint32_t who = fr_ldob(x, UINT32_C(0x00500065));
        const uint32_t mode = fr_ldob(x, GAME_MODE);

        e->word &= ~(UINT32_C(1) << 14u);
        fr_cmpo(x, 0u, who);
        fr_n(x, 5u);
        if (who == 0u) {
            fr_cmpo(x, 1u, mode);
            fr_n(x, 1u);
            if (mode != 1u) {
                push(x, e, 0x92u, UINT32_C(0x0002ae44));
            } else {
                fr_n(x, 1u);
            }
        } else {
            fr_cmpo(x, 1u, who);
            fr_n(x, 1u);
            if (who == 1u) {
                fr_cmpo(x, 0u, mode);
                fr_n(x, 2u);
                if (mode != 0u) {
                    push(x, e, 0x9au, UINT32_C(0x0002ae44));
                } else {
                    fr_n(x, 1u);
                }
            }
        }
    }
    fr_n(x, 1u);
    if (fr_bit(x, 15u, e->word)) {
        const uint32_t flags = fr_ld(x, fr_ld(x, FIGHTER0_FLAGS));
        uint32_t code = 0x93u;

        e->word &= ~(UINT32_C(1) << 15u);
        fr_n(x, 5u);
        if (fr_bit(x, 3u, flags)) {
            code = 0x9bu;
            fr_n(x, 1u);
        }
        push(x, e, code, UINT32_C(0x0002ae68));
    }
    fr_n(x, 1u);
    if (fr_bit(x, 13u, e->word)) {
        const uint32_t time = fr_ldos(x, ROUND_TIME);
        const uint32_t mode = fr_ldob(x, GAME_MODE);
        const uint32_t side_mode = fr_ldob(x, UINT32_C(0x00500066));

        fr_n(x, 4u);
        push(x, e, 31u, UINT32_C(0x0002ae8c));
        fr_n(x, 1u);
        push(x, e, 0x3fu, UINT32_C(0x0002ae94));
        fr_n(x, 1u);
        push(x, e, 0x5fu, UINT32_C(0x0002ae9c));
        fr_n(x, 1u);
        push(x, e, 0x7fu, UINT32_C(0x0002aea4));
        time_side0(x, e, time, mode, side_mode, UINT32_C(0x0002aecc),
                   UINT32_C(0x0002aed4));
        time_side1(x, e, time, mode, side_mode, UINT32_C(0x0002aefc),
                   UINT32_C(0x0002af0c));
        e->word &= ~(UINT32_C(1) << 13u);
        fr_n(x, 1u);
    }

    /* 0x2af14: the hit callouts, outside run modes 2 and 3, in phases 8
     * and 9. */
    {
        const uint32_t run_mode = fr_ldob(x, RUN_MODE);
        int fight = 0;

        fr_cmpo(x, 2u, run_mode);
        fr_n(x, 3u);
        if (run_mode != 2u) {
            fr_cmpo(x, 3u, run_mode);
            fr_n(x, 2u);
            if (run_mode != 3u) {
                const uint32_t phase = fr_ldob(x, RUN_PHASE);

                fr_cmpo(x, 8u, phase);
                fr_n(x, 3u);
                if (phase == 8u) {
                    fight = 1;
                } else {
                    fr_cmpo(x, 9u, phase);
                    fr_n(x, 2u);
                    fight = phase == 9u;
                }
            }
        }
        if (fight) {
            uint32_t time = 0u;
            uint32_t mode = 0u;
            uint32_t side_mode = 0u;

            r11 = hits(x, e, 0, r11);
            r12 = hits(x, e, 1, r12);
            time = fr_ldos(x, ROUND_TIME);
            mode = fr_ldob(x, GAME_MODE);
            side_mode = fr_ldob(x, UINT32_C(0x00500066));
            fr_cmpo(x, 0u, r11);
            fr_n(x, 4u);
            if (r11 == 0u) {
                fr_n(x, 1u);
                if (fr_bit(x, 12u, e->word)) {
                    e->word &= ~(UINT32_C(1) << 12u);
                    fr_n(x, 2u);
                    push(x, e, 0x97u, UINT32_C(0x0002b0b4));
                    fr_n(x, 1u);
                    push(x, e, 31u, UINT32_C(0x0002b0bc));
                    fr_n(x, 1u);
                    push(x, e, 0x3fu, UINT32_C(0x0002b0c4));
                    time_side0(x, e, time, mode, side_mode,
                               UINT32_C(0x0002b0ec), UINT32_C(0x0002b0f4));
                }
            }
            fr_cmpo(x, 0u, r12);
            fr_n(x, 1u);
            if (r12 == 0u) {
                fr_n(x, 1u);
                if (fr_bit(x, 11u, e->word)) {
                    e->word &= ~(UINT32_C(1) << 11u);
                    fr_n(x, 2u);
                    push(x, e, 0x9fu, UINT32_C(0x0002b108));
                    fr_n(x, 1u);
                    push(x, e, 0x5fu, UINT32_C(0x0002b110));
                    fr_n(x, 1u);
                    push(x, e, 0x7fu, UINT32_C(0x0002b118));
                    time_side1(x, e, time, mode, side_mode,
                               UINT32_C(0x0002b140), UINT32_C(0x0002b150));
                }
            }
        }
    }

    /* 0x2b154: send one queued code to the sound latch. */
    fr_cmpo(x, e->head, tail);
    fr_n(x, 1u);
    if (e->head != tail) {
        const uint32_t code = fr_ldob(x, e->task + 0x5cu + tail);

        tail = (tail + 1u) & 15u;
        fr_stob(x, SOUND_LATCH, code);
        fr_n(x, 4u);
    }
    fr_stob(x, e->task + 0x5bu, e->head);
    fr_stob(x, e->task + 0x6cu, tail);
    fr_st(x, e->task, e->word);
    fr_n(x, 3u);
}

/* ---- mode handlers -------------------------------------------------- */

/* 0x2dae8: ldis, lda -1, stis. */
static void mode_count_2dae8(fr_ctx *x)
{
    fr_stos(x, MODE_COUNTER, fr_ldis(x, MODE_COUNTER) - 1u);
    fr_n(x, 3u);
}

/* 0x2db88..0x2db90: b 0x2dae8. */
static void mode_idle(fr_ctx *x)
{
    fr_n(x, 1u);
    mode_count_2dae8(x);
}

/* 0x2d174: every eighth frame, the blinking result text at 0x1000b2e,
 * drawn from the block 0x2a6ad64 or blanked (17 by 3 cells) on
 * alternate passes. */
static void mode_result_2d174(fr_ctx *x)
{
    const uint32_t frame = fr_ld(x, FRAME_COUNTER);

    fr_cmpo(x, 0u, frame & 7u);
    fr_n(x, 4u);
    if ((frame & 7u) == 0u) {
        fr_n(x, 1u);
        G(9) = UINT32_C(0x01000b2e);
        if (!fr_bit(x, 3u, frame)) {
            G(0) = UINT32_C(0x02a6ad64);
            fr_n(x, 2u);
            fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
            fr_n(x, 1u);
        } else {
            G(0) = 17u;
            G(1) = 3u;
            fr_n(x, 3u);
            fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
        }
    }
    mode_idle(x);
}

static void put_block(fr_ctx *x, uint32_t dest, uint32_t block)
{
    G(9) = dest;
    G(0) = block;
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
}

static void put_glyph(fr_ctx *x, uint32_t dest, uint32_t glyphs,
                      uint32_t index)
{
    G(9) = dest;
    G(0) = glyphs;
    G(4) = index;
    G(5) = 0u;
    fr_n(x, 4u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
}

static void fill_text(fr_ctx *x, uint32_t dest, uint32_t width,
                      uint32_t height)
{
    G(9) = dest;
    G(0) = width;
    G(1) = height;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
}

/* 0x63828: with settings bit 6 clear, nothing (refused otherwise). */
static void mode_gate_63828(fr_ctx *x)
{
    fr_n(x, 3u);
    if (fr_bit(x, 6u, fr_ldob(x, fr_ld(x, SETTINGS_POINTER) + 0x3351u))) {
        fr_unsupported(x);
    }
}

/* 0x2c8f4 and 0x2c90c: one win marker, glyph cell 1 or 0. */
static void marker0_2c8f4(fr_ctx *x)
{
    G(0) = UINT32_C(0x02a68126);
    G(4) = 1u;
    G(5) = 0u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
}

static void marker1_2c90c(fr_ctx *x)
{
    G(0) = UINT32_C(0x02a68146);
    G(4) = 0u;
    G(5) = 0u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
}

/* The marker rows: one marker per round to win (at least one), stepping
 * g9 by delta after each; cmpdeco 1 and bl close the loop. */
static void marker_row(fr_ctx *x, uint32_t start, uint32_t target,
                       fr_body marker, uint32_t delta)
{
    uint32_t count = fr_ldob(x, UINT32_C(0x00500052));

    G(9) = start;
    fr_n(x, 2u);
    for (;;) {
        const uint32_t old = count;

        fr_call(x, target, marker);
        G(9) += delta;
        fr_cmpo(x, 1u, old);
        count = old - 1u;
        fr_n(x, 3u);
        if (!(1u < old) || x->status != VF2_OK) {
            return;
        }
    }
}

/* 0x2c9b4: the round's frame, win markers, timer digits and dividers. */
static void intro_frame_2c9b4(fr_ctx *x)
{
    int32_t time = 0;

    fr_call(x, UINT32_C(0x00063828), mode_gate_63828);
    put_block(x, UINT32_C(0x010000b6), UINT32_C(0x02a67d0c));
    marker_row(x, UINT32_C(0x01000330), UINT32_C(0x0002c8f4), marker0_2c8f4,
               UINT32_C(0xfffffffc));
    G(9) -= 6u;
    G(0) = UINT32_C(0x02a67e54);
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
    marker_row(x, UINT32_C(0x01000348), UINT32_C(0x0002c90c), marker1_2c90c,
               4u);
    G(9) += 4u;
    G(0) = UINT32_C(0x02a67e54);
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
    put_block(x, UINT32_C(0x010001b6), UINT32_C(0x02a67d38));
    put_block(x, UINT32_C(0x010001c0), UINT32_C(0x02a67e44));
    time = (int32_t)fr_ldib(x, UINT32_C(0x00500090));
    fr_n(x, 3u);
    if (fr_bit(x, 4u, fr_ld(x, ROUND_FLAGS))) {
        time = (int32_t)((uint32_t)time >> 1u);
        fr_n(x, 1u);
    }
    put_glyph(x, UINT32_C(0x010001b8), UINT32_C(0x02a67d84),
              (uint32_t)(time / 10));
    put_glyph(x, UINT32_C(0x010001bc), UINT32_C(0x02a67d84),
              (uint32_t)(time % 10));
    put_glyph(x, UINT32_C(0x01000240), UINT32_C(0x02a67e0c), 0u);
    put_glyph(x, UINT32_C(0x01000242), UINT32_C(0x02a67e0c), 0u);
}

/* 0x2cc8c: both fighters' name plates, by character byte +0x1b1. */
static void name_plates_2cc8c(fr_ctx *x)
{
    G(7) = fr_ld(x, FIGHTER0_RECORD);
    G(8) = fr_ld(x, FIGHTER1_RECORD);
    G(9) = UINT32_C(0x01000304);
    G(0) = fr_ld(x, UINT32_C(0x0201e044) + fr_ldob(x, G(7) + 0x1b1u) * 4u);
    fr_n(x, 5u);
    fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
    G(0) = fr_ld(x, UINT32_C(0x0201e070) + fr_ldob(x, G(8) + 0x1b1u) * 4u);
    G(9) = UINT32_C(0x0100036c);
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
}

/* 0x2ccd0: the round intro. Frame and name plates, three cleared text
 * areas, the "round N" text (and, in round 1, the camera's start flags),
 * or the final-round text with round-flags bit 4, then the stage number
 * outside game mode 2 (stage 11 has its own text). */
static void mode_round_intro_2ccd0(fr_ctx *x)
{
    fr_call(x, UINT32_C(0x0002c9b4), intro_frame_2c9b4);
    fr_call(x, UINT32_C(0x0002cc8c), name_plates_2cc8c);
    fill_text(x, UINT32_C(0x01001192), 45u, 7u);
    fill_text(x, UINT32_C(0x01000a0e), 49u, 7u);
    fill_text(x, UINT32_C(0x01001100), 60u, 8u);
    fr_n(x, 2u);
    if (fr_bit(x, 4u, fr_ld(x, ROUND_FLAGS))) {
        put_block(x, UINT32_C(0x01001420), UINT32_C(0x02a6b07e));
    } else {
        const uint32_t round = fr_ldob(x, UINT32_C(0x00500055));
        uint32_t record = 0u;

        fr_cmpo(x, 1u, round);
        fr_n(x, 2u);
        if (round == 1u) {
            const uint32_t camera = fr_ld(x, UINT32_C(0x00500814));

            fr_stob(x, camera + 0x274u, 0u);
            fr_stob(x, camera + 0x27cu, 1u);
            fr_n(x, 5u);
        }
        record = fr_ld(x, UINT32_C(0x0050084c));
        fr_st(x, record + 0x40u, fr_ld(x, record + 0x40u) & ~UINT32_C(1));
        fr_n(x, 4u);
        put_block(x, UINT32_C(0x01000530), UINT32_C(0x02a6b03c));
        put_glyph(x, UINT32_C(0x01000544), UINT32_C(0x02a6a102),
                  fr_ldob(x, UINT32_C(0x00500055)));
        fr_n(x, 1u);
    }
    {
        const uint32_t mode = fr_ldob(x, GAME_MODE);

        fr_cmpo(x, 2u, mode);
        fr_n(x, 2u);
        if (mode != 2u) {
            uint32_t stage = fr_ldob(x, UINT32_C(0x00500054));

            G(9) = UINT32_C(0x01001682);
            fr_cmpo(x, 11u, stage);
            fr_n(x, 3u);
            if (stage == 11u) {
                G(0) = UINT32_C(0x02a6b892);
                fr_n(x, 1u);
                fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
            } else {
                G(0) = UINT32_C(0x02a6bb66);
                fr_n(x, 1u);
                fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
                G(9) = UINT32_C(0x0100169a);
                fr_cmpo(x, 10u, stage);
                fr_n(x, 2u);
                if (!(10u > stage)) {
                    stage -= 10u;
                    G(0) = UINT32_C(0x02a6a1c6);
                    G(4) = 1u;
                    G(5) = 0u;
                    fr_n(x, 4u);
                    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
                    G(9) = UINT32_C(0x0100169e);
                    fr_n(x, 1u);
                }
                G(0) = UINT32_C(0x02a6a1c6);
                G(4) = stage;
                G(5) = 0u;
                fr_n(x, 3u);
                fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
                fr_n(x, 1u);
            }
        }
    }
    mode_idle(x);
}

static fr_body mode_handler(uint32_t handler)
{
    switch (handler) {
    case UINT32_C(0x0002db88):
    case UINT32_C(0x0002db8c):
    case UINT32_C(0x0002db90):
        return mode_idle;
    case HANDLER_COUNT:
        return mode_count_2dae8;
    case HANDLER_RESULT:
        return mode_result_2d174;
    case HANDLER_ROUND_INTRO:
        return mode_round_intro_2ccd0;
    default:
        return NULL;
    }
}

/* ---- 0x2b1f8 --------------------------------------------------------- */

static void display_task_2b1f8(fr_ctx *x)
{
    uint32_t word = 0u;
    uint32_t handler = 0u;

    fr_n(x, 2u);
    if (fr_bit(x, 5u, fr_ld(x, RUNTIME_FLAGS))) {
        return;
    }
    word = fr_ld(x, G(13));
    fr_n(x, 2u);
    if (!fr_bit(x, 30u, word)) {
        fr_display_hud_2b20c(x, word);
        word &= ~(UINT32_C(1) << 28u);
    }
    fr_n(x, 3u);
    if (fr_bit(x, 24u, word) || fr_bit(x, 23u, word) ||
        fr_bit(x, 21u, word)) {
        fr_unsupported(x);
        return;
    }
    fr_call(x, UINT32_C(0x0002ab94), events_2ab94);
    fr_n(x, 1u);
    if (fr_bit(x, 26u, word)) {
        return;
    }
    handler = fr_ld(x, MODE_HANDLERS + fr_ldob(x, MODE_INDEX) * 4u);
    fr_n(x, 2u);
    if (mode_handler(handler) == NULL) {
        fr_unsupported(x);
        return;
    }
    fr_call(x, handler, mode_handler(handler));
}

/* Reads only: whether every branch the task will take is ported. */
static int display_task_supported(fr_ctx *x)
{
    uint32_t word = 0u;
    uint32_t handler = 0u;

    if (fr_ld(x, RUNTIME_FLAGS) & (UINT32_C(1) << 5u)) {
        return x->status == VF2_OK;
    }
    word = fr_ld(x, G(13));
    if ((word & PRE_EVENT_BITS) != 0u) {
        return 0;
    }
    if ((word & (UINT32_C(1) << 26u)) != 0u) {
        return x->status == VF2_OK;
    }
    handler = fr_ld(x, MODE_HANDLERS + fr_ldob(x, MODE_INDEX) * 4u);
    if (mode_handler(handler) == NULL) {
        return 0;
    }
    if (handler == HANDLER_ROUND_INTRO &&
        (fr_ldob(x, fr_ld(x, SETTINGS_POINTER) + 0x3351u) & 0x40u) != 0u) {
        return 0;
    }
    return x->status == VF2_OK;
}

vf2_status vf2_fight_display_task_2b1f8(vf2_model2a *machine,
                                        vf2_i960_cpu *cpu)
{
    fr_ctx check;

    if (machine == NULL || cpu == NULL || cpu->ip != DISPLAY_TASK_ENTRY ||
        cpu->local_frame_depth == 0u) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    check.m = machine;
    check.cpu = cpu;
    check.status = VF2_OK;
    if (!display_task_supported(&check)) {
        return check.status != VF2_OK ? check.status : VF2_ERROR_UNSUPPORTED;
    }
    return fr_run_entered(machine, cpu, display_task_2b1f8);
}
