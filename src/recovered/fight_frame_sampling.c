/* sampling (0x51e7c), the task that records each side's moves for the
 * CPU opponent, run every frame of a fight.
 *
 * For each side (g1, with g7 the side's fighter and g8 the other) it
 * calls hit_and_guard_check 0x51f98 (the side's hit, guard and throw
 * flags into 0x500086[g1], g13 + 0x54[g1] and g13 + 0x27a[g1]),
 * rank_check 0x52974 when the side's player task word has bit 3 set,
 * make_action_table 0x520d0 (the move-sequence recogniser, with the bal
 * leaves recog_sample 0x52378 and reject_sample 0x53884 and the action
 * table update 0x52518), and make_personal_table 0x52e7c (per-player
 * move statistics). Then it counts down g13 + 0x204[g1] and clears the
 * side's bit of 0x503054 when it runs out.
 *
 * Every branch is translated. The bal leaves run in their caller's frame,
 * so they share its locals through a struct, the way the ROM shares the
 * registers. */
#include "fight_frame_internal.h"

#define SAMPLING_ENTRY UINT32_C(0x00051e7c)
#define FIGHTER0 UINT32_C(0x00500804)
#define FIGHTER1 UINT32_C(0x00500808)
#define PLAYER_TASK0 UINT32_C(0x0050083c)
#define PLAYER_TASK1 UINT32_C(0x00500840)
#define SIDE_FLAGS UINT32_C(0x00500086)
#define RANK_FLAGS UINT32_C(0x00500088)
#define SAMPLE_BITS UINT32_C(0x00503054)
#define RANDOM_BASE UINT32_C(0x00500850)
#define PERSONAL_TABLE UINT32_C(0x0056f000)
#define ACTION_SAMPLES UINT32_C(0x00560000)
#define ACTION_TABLE (UINT32_C(29) << 20)
/* make_action_table gives up after this many passes; the ROM's loop
 * always ends long before, this only keeps a corrupt state finite. */
#define ACTION_PASS_LIMIT 4096u

/* One routine's local registers r0..r15. A bal leaf runs in its caller's
 * frame, so it takes the caller's struct. */
typedef struct sampling_locals {
    uint32_t r[16];
} sampling_locals;

static int fr_gt(const fr_ctx *x)
{
    return x->cpu->compare_result == VF2_I960_COMPARE_GREATER;
}

static int fr_lt(const fr_ctx *x)
{
    return x->cpu->compare_result == VF2_I960_COMPARE_LESS;
}

static int fr_eq(const fr_ctx *x)
{
    return x->cpu->compare_result == VF2_I960_COMPARE_EQUAL;
}

static int fr_le(const fr_ctx *x)
{
    return fr_lt(x) || fr_eq(x);
}

/* cmpinco src1, src2, dst: compare src1 with src2, return src2 + 1. */
static uint32_t cmpinco(fr_ctx *x, uint32_t src1, uint32_t src2)
{
    fr_cmpo(x, src1, src2);
    return src2 + 1u;
}

/* concmpo, as the i960 manual gives it: with LESS set nothing changes;
 * otherwise EQUAL when src1 <= src2, GREATER when not. */
static void concmpo(fr_ctx *x, uint32_t src1, uint32_t src2)
{
    if ((x->cpu->arithmetic_control & UINT32_C(4)) == 0u) {
        fr_cmpo(x, src1 <= src2 ? 0u : 1u, 0u);
    }
}

/* scanbit: the highest set bit (31 when none); a hit leaves OVERFLOW,
 * a miss NONE, without touching the arithmetic controls. */
static uint32_t scanbit(fr_ctx *x, uint32_t value)
{
    uint32_t bit = 32u;

    while (bit-- > 0u) {
        if ((value & (UINT32_C(1) << bit)) != 0u) {
            x->cpu->compare_result = VF2_I960_COMPARE_OVERFLOW;
            return bit;
        }
    }
    x->cpu->compare_result = VF2_I960_COMPARE_NONE;
    return 31u;
}

/* The game's LCG at *0x500850 + 0x1fe: steps it, returns bit 0 of the
 * new value's high half (remo 2). */
static uint32_t random_bit(fr_ctx *x)
{
    const uint32_t base = fr_ld(x, RANDOM_BASE);
    uint32_t seed = fr_ld(x, base + 0x1feu);

    seed = seed * UINT32_C(0x41c64e6f) + UINT32_C(0x303b);
    fr_stos(x, base + 0x1feu, seed);
    FR_G(x, 0) = (seed >> 16) % 2u;
    return FR_G(x, 0);
}

/* 0x51f98 hit_and_guard_check, g7 the fighter, g1 the side. */
static void hit_and_guard_check_51f98(fr_ctx *x)
{
    const uint32_t f = FR_G(x, 7);
    const uint32_t g1 = FR_G(x, 1);
    const uint32_t g13 = FR_G(x, 13);
    const uint32_t frame = fr_ldos(x, f + 0x1aau);
    const uint32_t end = fr_ldos(x, f + 0x808u);
    uint32_t r7 = fr_ldos(x, f + 0x80au) - 1u;
    uint32_t r8 = frame;

    fr_cmpo(x, r7, r8);
    concmpo(x, end, r8);
    fr_n(x, 7u);
    if (!fr_eq(x)) {
        fr_n(x, 1u);
        return;
    }
    r7 = fr_ld(x, f + 0x1a4u);
    fr_n(x, 2u);
    if (fr_bit(x, 18u, r7)) {
        fr_n(x, 2u);
    } else {
        fr_n(x, 1u);
        if (!fr_bit(x, 8u, r7)) {
            fr_stob(x, SIDE_FLAGS + g1, 0u);
            fr_stob(x, g13 + 0x27au + g1, 0u);
            fr_n(x, 3u);
            return;
        }
        (void)fr_ldob(x, f + 0x821u);
        fr_n(x, 1u);
    }
    fr_cmpo(x, end, fr_ldos(x, f + 0x1aau));
    fr_n(x, 3u);
    if (fr_eq(x)) {
        r7 = fr_ldob(x, SIDE_FLAGS + g1) | 1u;
        r8 = fr_ldob(x, g13 + 0x54u + g1) | 1u;
        fr_stob(x, SIDE_FLAGS + g1, r7);
        fr_stob(x, g13 + 0x54u + g1, r8);
        fr_stob(x, g13 + 0x27au + g1, r7);
        fr_n(x, 7u);
    }
    r7 = fr_ld(x, f + 0x1234u);
    r8 = fr_ld(x, g13 + 0x6cu + 4u * g1);
    fr_st(x, g13 + 0x6cu + 4u * g1, r7);
    fr_cmpo(x, r7, r8);
    fr_n(x, 5u);
    if (!fr_eq(x)) {
        r7 = fr_ldob(x, SIDE_FLAGS + g1) | 2u;
        r8 = fr_ldob(x, g13 + 0x54u + g1) | 2u;
        fr_stob(x, SIDE_FLAGS + g1, r7);
        fr_stob(x, g13 + 0x54u + g1, r8);
        fr_stob(x, g13 + 0x27au + g1, r7);
        fr_n(x, 7u);
        return;
    }
    r7 = fr_ld(x, f + 0x1238u);
    r8 = fr_ld(x, g13 + 0x74u + 4u * g1);
    fr_st(x, g13 + 0x74u + 4u * g1, r7);
    fr_cmpo(x, r7, r8);
    fr_n(x, 5u);
    if (!fr_eq(x)) {
        r7 = fr_ldob(x, SIDE_FLAGS + g1) | 4u;
        r8 = fr_ldob(x, g13 + 0x54u + g1) | 4u;
        fr_stob(x, SIDE_FLAGS + g1, r7);
        fr_stob(x, g13 + 0x54u + g1, r8);
        fr_stob(x, g13 + 0x27au + g1, r7);
        fr_n(x, 7u);
    }
}

/* The two bounded scans of rank_check: one point when every one of the
 * first r9 + 1 counters at g13 + 0x234 reaches its threshold byte. */
static int rank_scan(fr_ctx *x, uint32_t r5, uint32_t r9)
{
    const uint32_t g13 = FR_G(x, 13);
    uint32_t r6 = 0u;

    for (;;) {
        const uint32_t r7 = fr_ldob(x, g13 + 0x234u + r6);
        const uint32_t r12 = fr_ldob(x, r5 + 2u * r6);

        fr_cmpo(x, r7, r12);
        fr_n(x, 4u);
        if (fr_lt(x)) {
            return 0;
        }
        r6 = cmpinco(x, r9, r6);
        fr_n(x, 2u);
        if (!fr_gt(x)) {
            return 1;
        }
    }
}

/* 0x52974 rank_check, g1 the side, g7 / g8 the fighters. */
static void rank_check_52974(fr_ctx *x)
{
    const uint32_t g13 = FR_G(x, 13);
    const uint32_t g1 = FR_G(x, 1);
    sampling_locals l = {{0u}};
    uint32_t *r = l.r;

    r[3] = fr_ldos(x, RANK_FLAGS);
    fr_n(x, 2u);
    if (!fr_bit(x, 0u, r[3])) {
        return;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 7u, r[3])) {
        return;
    }
    r[8] = fr_ldob(x, g13 + 0x231u);
    r[9] = fr_ldob(x, g13 + 0x232u);
    r[4] = fr_ldob(x, g13 + 0x230u);
    fr_n(x, 4u);
    if (fr_bit(x, 1u, r[3])) {
        r[5] = fr_ldos(x, g13 + 0x244u);
        r[3] &= ~UINT32_C(2);
        fr_cmpo(x, 0u, r[5]);
        fr_n(x, 4u);
        if (!fr_gt(x) && !fr_lt(x)) {
            r[3] &= ~UINT32_C(8);
            fr_n(x, 2u);
        } else {
            for (;;) {
                r[6] = scanbit(x, r[5]);
                fr_n(x, 2u);
                if (x->cpu->compare_result == VF2_I960_COMPARE_NONE) {
                    break;
                }
                r[7] = fr_ldob(x, g13 + 0x234u + r[6]) + 1u;
                fr_stob(x, g13 + 0x234u + r[6], r[7]);
                r[5] &= ~(UINT32_C(1) << (r[6] & 31u));
                fr_n(x, 5u);
            }
        }
        fr_stos(x, g13 + 0x244u, r[5]);
        r[6] = fr_ldob(x, UINT32_C(0x00500054));
        fr_cmpo(x, 7u, r[6]);
        fr_n(x, 4u);
        if (fr_gt(x)) {
            ++r[4];
            fr_n(x, 1u);
        } else {
            fr_n(x, 1u);
            if (fr_bit(x, 3u, r[3])) {
                ++r[4];
                fr_n(x, 1u);
            }
        }
    }
    fr_n(x, 1u);
    if (fr_bit(x, 2u, r[3])) {
        ++r[6];
        fr_stob(x, UINT32_C(0x00500054), r[6]);
        r[15] = fr_ld(x, UINT32_C(0x005001c0));
        r[15] = fr_ld(x, UINT32_C(0x0050016c));
        r[15] = fr_ldob(x, r[15] + 0x3351u);
        fr_n(x, 6u);
        if (fr_bit(x, 6u, r[15])) {
            r[5] = fr_ldis(x, UINT32_C(0x00050a28) + 4u * r[6]);
            fr_n(x, 2u);
        } else {
            r[5] = fr_ldis(x, UINT32_C(0x00050a2c) + 4u * r[6]);
            fr_n(x, 1u);
        }
        fr_cmpo(x, r[15], r[5]);
        fr_n(x, 2u);
        if (fr_lt(x)) {
            ++r[4];
            fr_n(x, 1u);
        }
        r[5] = fr_ld(x, UINT32_C(0x00050954) + 4u * r[8]);
        r[3] &= ~UINT32_C(4);
        r[10] = fr_ld(x, UINT32_C(0x00500070));
        r[11] = UINT32_C(0xa410);
        fr_cmpo(x, r[10], r[11]);
        r[6] = 0u;
        fr_n(x, 7u);
        if (fr_lt(x) && rank_scan(x, r[5], r[9])) {
            ++r[4];
            r[11] = UINT32_C(0x9858);
            fr_cmpo(x, r[10], r[11]);
            r[6] = 0u;
            ++r[5];
            fr_n(x, 6u);
            if (fr_lt(x) && rank_scan(x, r[5], r[9])) {
                ++r[4];
                fr_n(x, 1u);
            }
        }
    }
    fr_stos(x, RANK_FLAGS, r[3]);
    fr_stob(x, g13 + 0x230u, r[4]);
    r[4] = fr_ld(x, FR_G(x, 8) + 0x1a4u);
    fr_n(x, 4u);
    if (fr_bit(x, 4u, r[4]) && (fr_n(x, 1u), fr_bit(x, 14u, r[4]))) {
        r[13] = r[3] | 16u;
        fr_stos(x, RANK_FLAGS, r[13]);
        fr_n(x, 3u);
    } else {
        fr_n(x, 1u);
        if (fr_bit(x, 4u, r[3])) {
            r[13] = r[3] & ~UINT32_C(16);
            fr_stos(x, RANK_FLAGS, r[13]);
            r[3] = 0u;
            fr_stob(x, g13 + 0x233u, r[3]);
            fr_n(x, 4u);
        }
    }
    r[3] = fr_ldob(x, g13 + 0x27au + g1);
    fr_stob(x, g13 + 0x27au + g1, 0u);
    fr_n(x, 4u);
    if (!fr_bit(x, 1u, r[3])) {
        return;
    }
    r[7] = fr_ldos(x, FR_G(x, 7) + 0x1a8u);
    r[3] = fr_ldos(x, g13 + 0x244u);
    r[5] = fr_ld(x, UINT32_C(0x00050928) + 4u * r[8]);
    r[11] = UINT32_C(0xffff);
    r[14] = fr_ldob(x, UINT32_C(0x00050a1f) + r[8]);
    r[8] = 0u;
    r[6] = 0u;
    fr_n(x, 7u);
    for (;;) {
        /* 0x52b38 */
        r[10] = r[5] + 2u * r[8];
        r[4] = fr_ldos(x, r[10] + 16u * r[6]);
        fr_cmpo(x, 0u, r[4]);
        fr_n(x, 5u);
        if (!fr_eq(x)) {
            int matched = 0;

            fr_cmpo(x, r[11], r[4]);
            fr_n(x, 2u);
            if (fr_eq(x)) {
                fr_n(x, 1u);
                if (fr_bit(x, 4u, r[13])) {
                    r[12] = fr_ldob(x, g13 + 0x233u) + 1u;
                    fr_stob(x, g13 + 0x233u, r[12]);
                    fr_cmpo(x, r[14], r[12]);
                    fr_n(x, 5u);
                    if (!fr_gt(x)) {
                        r[3] |= UINT32_C(1) << (r[6] & 31u);
                        fr_stos(x, g13 + 0x244u, r[3]);
                        fr_n(x, 3u);
                        matched = 2;
                    }
                }
            }
            if (matched == 0) {
                /* 0x52b54 */
                r[15] = fr_ld(x, UINT32_C(0x0050016c));
                r[15] = fr_ldob(x, r[15] + 0x3351u);
                fr_n(x, 3u);
                if (fr_bit(x, 6u, r[15])) {
                    r[15] = UINT32_C(0x46);
                    fr_cmpo(x, r[15], r[4]);
                    fr_n(x, 2u);
                    if (fr_eq(x)) {
                        r[4] = UINT32_C(0x274);
                        fr_n(x, 1u);
                    }
                }
                fr_cmpo(x, r[7], r[4]);
                ++r[8];
                fr_n(x, 3u);
                if (fr_eq(x)) {
                    r[3] |= UINT32_C(1) << (r[6] & 31u);
                    fr_stos(x, g13 + 0x244u, r[3]);
                    fr_n(x, 2u);
                    return;
                }
                fr_cmpo(x, 8u, r[8]);
                fr_n(x, 2u);
                if (fr_gt(x)) {
                    continue;
                }
            }
        }
        /* 0x52b88 */
        r[6] = cmpinco(x, r[9], r[6]);
        r[8] = 0u;
        fr_n(x, 3u);
        if (!fr_gt(x)) {
            fr_n(x, 1u);
            return;
        }
    }
}

/* 0x53884 reject_sample (bal leaf): forget the matched sample when it is
 * one of the throw-escape entries. */
static void reject_sample_53884(fr_ctx *x, sampling_locals *l)
{
    uint32_t *r = l->r;
    const uint32_t g13 = FR_G(x, 13);
    const uint32_t g1 = FR_G(x, 1);

    r[12] = fr_ldob(x, g13 + 0x5cu + g1);
    fr_cmpo(x, 8u, r[12]);
    fr_n(x, 3u);
    if (!fr_eq(x)) {
        r[14] = fr_ldob(x, UINT32_C(0x00050910));
        r[15] = fr_ldob(x, UINT32_C(0x00050911));
        fr_cmpo(x, r[15], r[12]);
        concmpo(x, r[14], r[12]);
        fr_n(x, 5u);
        if (!fr_eq(x)) {
            r[13] = fr_ldob(x, FR_G(x, 7) + 0x1b1u);
            r[14] = fr_ldob(x, UINT32_C(0x00050912) + 2u * r[13]);
            r[15] = fr_ldob(x, UINT32_C(0x00050913) + 2u * r[13]);
            fr_cmpo(x, r[15], r[12]);
            concmpo(x, r[14], r[12]);
            fr_n(x, 6u);
        }
        if (fr_eq(x)) {
            r[12] = UINT32_C(0xff);
            fr_stob(x, g13 + 0x5cu + g1, r[12]);
            fr_n(x, 2u);
        } else {
            fr_n(x, 1u);
        }
    }
    fr_n(x, 1u);
}

/* 0x52378 recog_sample (bal leaf): match the side's move ring
 * (r6 + 0x7c, read from r4 up to r5) against the character's sample
 * table at g4. */
static void recog_sample_52378(fr_ctx *x, sampling_locals *l)
{
    uint32_t *r = l->r;
    const uint32_t g13 = FR_G(x, 13);
    const uint32_t g1 = FR_G(x, 1);
    const uint32_t g4 = FR_G(x, 4);

    fr_cmpo(x, r[4], r[5]);
    r[8] = 0u;
    r[9] = 0u;
    r[12] = UINT32_C(0xff);
    r[13] = UINT32_C(0x7f);
    fr_stob(x, g13 + 0x5cu + g1, r[12]);
    fr_n(x, 7u);
    if (fr_eq(x)) {
        fr_n(x, 1u);
        return;
    }
    r[7] = fr_ldob(x, g13 + 0x4cu + g1);
    fr_stob(x, g13 + 0x4eu + g1, r[9]);
    r[14] = fr_ldob(x, g4);
    r[15] = 38u;
    fr_n(x, 4u);
    for (;;) {
        /* recog_sample_loop 0x523b0 */
        fr_cmpo(x, r[14], r[7]);
        fr_n(x, 2u);
        if (fr_le(x)) {
            break;
        }
        r[3] = g4 + r[7] * r[15];
        fr_n(x, 2u);
        for (;;) {
            /* recog_sample_loop1 0x523c0 */
            r[10] = fr_ldos(x, r[3] + 0x88u + 2u * r[8]);
            r[11] = fr_ldos(x, r[6] + 0x7cu + 2u * r[4]);
            fr_cmpo(x, r[10], r[11]);
            fr_n(x, 4u);
            if (!fr_eq(x)) {
                break;
            }
            r[4] = cmpinco(x, 31u, r[4]);
            ++r[8];
            fr_n(x, 3u);
            if (!fr_gt(x)) {
                r[4] = 0u;
                fr_n(x, 1u);
            }
            /* recog_sample_skip 0x523e8 */
            fr_cmpo(x, 5u, r[8]);
            fr_n(x, 2u);
            if (fr_le(x)) {
                break;
            }
            fr_cmpo(x, r[5], r[4]);
            fr_n(x, 2u);
            if (fr_eq(x)) {
                /* recog_sample_scan_end2 0x524d8 */
                r[4] = fr_ldob(x, g13 + 0x50u + g1);
                fr_stob(x, g13 + 0x4cu + g1, r[7]);
                fr_stob(x, g13 + 0x5cu + g1, r[13]);
                fr_n(x, 5u);
                return;
            }
            fr_n(x, 1u);
        }
        /* recog_sample_next_sample 0x523fc */
        fr_cmpo(x, r[9], r[8]);
        fr_n(x, 2u);
        if (fr_lt(x)) {
            r[9] = r[8];
            fr_stob(x, g13 + 0x4eu + g1, r[9]);
            fr_stob(x, g13 + 0x5cu + g1, r[7]);
            fr_n(x, 3u);
        }
        ++r[7];
        r[4] = fr_ldob(x, g13 + 0x50u + g1);
        r[8] = 0u;
        fr_n(x, 4u);
    }
    /* recog_sample_scan_end1 0x5242c */
    r[7] = fr_ldob(x, g13 + 0x5cu + g1);
    fr_cmpo(x, r[12], r[7]);
    fr_n(x, 3u);
    if (!fr_eq(x)) {
        r[3] = g4 + r[7] * r[15];
        r[10] = fr_ldos(x, r[3] + 0x88u + 2u * r[9]);
        r[13] = UINT32_C(0xffff);
        fr_cmpo(x, r[13], r[10]);
        fr_n(x, 6u);
        if (fr_eq(x)) {
            r[4] += r[9];
            fr_cmpo(x, 31u, r[4]);
            fr_n(x, 3u);
            if (fr_lt(x)) {
                r[4] = r[4] - 31u - 1u;
                fr_n(x, 2u);
            }
            fr_stob(x, g13 + 0x50u + g1, r[4]);
            r[8] = 0u;
            fr_stob(x, g13 + 0x4cu + g1, r[8]);
            fr_n(x, 5u);
            return;
        }
    }
    /* recog_sample_scan_end1_2 0x52488 */
    r[4] = cmpinco(x, 31u, r[4]);
    fr_n(x, 2u);
    if (!fr_gt(x)) {
        r[4] = 0u;
        fr_n(x, 1u);
    }
    fr_stob(x, g13 + 0x50u + g1, r[4]);
    r[8] = 0u;
    fr_stob(x, g13 + 0x4cu + g1, r[8]);
    fr_n(x, 5u);
}

/* 0x5271c (bal leaf in 0x52518's frame): move the entry's weight byte
 * (g5 + 0x45 + r6 * 4) by +2 for a hit, 0 for a guard, -2 for a whiff,
 * clamped to 0xff. */
static void weight_5271c(fr_ctx *x, sampling_locals *l)
{
    uint32_t *r = l->r;
    const uint32_t g5 = FR_G(x, 5);

    r[14] = fr_ldob(x, FR_G(x, 13) + 0x54u + FR_G(x, 1));
    FR_G(x, 0) = 2u;
    fr_n(x, 3u);
    if (!fr_bit(x, 1u, r[14])) {
        FR_G(x, 0) = 0u;
        fr_n(x, 2u);
        if (!fr_bit(x, 2u, r[14])) {
            FR_G(x, 0) = (uint32_t)-2;
            fr_n(x, 2u);
            if (!fr_bit(x, 0u, r[14])) {
                FR_G(x, 0) = 0u;
                fr_n(x, 1u);
            }
        }
    }
    r[13] = UINT32_C(0xff);
    r[12] = fr_ldob(x, g5 + 0x45u + 4u * r[6]) + FR_G(x, 0);
    fr_cmpo(x, r[13], r[12]);
    fr_n(x, 5u);
    if (fr_lt(x)) {
        r[12] = r[13];
        fr_n(x, 1u);
    }
    fr_cmpo(x, 0u, r[12]);
    fr_n(x, 2u);
    if (!fr_le(x)) {
        r[12] = 0u;
        fr_n(x, 1u);
    }
    fr_stob(x, g5 + 0x45u + 4u * r[6], r[12]);
    fr_n(x, 2u);
}

/* 0x5284c (bal leaf in 0x52518's frame): pick the slot r6 of the four
 * at g5 + 0x44 to overwrite. */
static void pick_slot_5284c(fr_ctx *x, sampling_locals *l)
{
    uint32_t *r = l->r;
    const uint32_t g5 = FR_G(x, 5);

    r[10] = UINT32_C(0x7f);
    r[6] = 0u;
    fr_n(x, 2u);
    for (;;) {
        fr_cmpo(x, 4u, r[6]);
        fr_n(x, 2u);
        if (fr_eq(x)) {
            break;
        }
        r[11] = fr_ldob(x, g5 + 0x46u + 4u * r[6]);
        fr_cmpo(x, 7u, r[11]);
        fr_n(x, 3u);
        if (fr_eq(x)) {
            fr_n(x, 1u);
            return;
        }
        fr_cmpo(x, 12u, r[11]);
        concmpo(x, 9u, r[11]);
        fr_n(x, 3u);
        if (fr_eq(x)) {
            fr_n(x, 1u);
            return;
        }
        fr_cmpo(x, r[10], r[11]);
        fr_n(x, 2u);
        if (fr_eq(x)) {
            break;
        }
        ++r[6];
        fr_n(x, 2u);
    }
    r[6] = 0u;
    r[10] = 0u;
    r[12] = UINT32_C(0xff);
    fr_n(x, 3u);
    for (;;) {
        r[11] = fr_ldob(x, g5 + 0x45u + 4u * r[10]);
        fr_cmpo(x, r[12], r[11]);
        fr_n(x, 3u);
        if (!fr_lt(x)) {
            fr_n(x, 1u);
            if (fr_gt(x)) {
                r[6] = r[10];
                r[12] = r[11];
                fr_n(x, 2u);
            } else {
                fr_n(x, 11u);
                if (!fr_bit(x, 0u, random_bit(x))) {
                    r[6] = r[10];
                    fr_n(x, 1u);
                }
                r[12] = r[11];
                fr_n(x, 1u);
            }
        }
        r[10] = cmpinco(x, 3u, r[10]);
        fr_n(x, 2u);
        if (!fr_gt(x)) {
            break;
        }
    }
    fr_n(x, 1u);
}

/* 0x52774: the action table slot for a new entry, in g0. */
static void pick_action_52774(fr_ctx *x)
{
    const uint32_t g5 = FR_G(x, 5);
    uint32_t r3 = 0u;
    uint32_t r4 = fr_ldob(x, g5);
    uint32_t r5 = 0u;
    uint32_t r6 = 0u;
    uint32_t r7 = 0u;
    uint32_t r8 = 0u;
    uint32_t r9 = 0u;
    uint32_t r15 = 0u;
    const uint32_t r10 = UINT32_C(0x7f);

    fr_n(x, 2u);
    for (;;) {
        fr_cmpo(x, r4, r5);
        fr_n(x, 2u);
        if (fr_eq(x)) {
            break;
        }
        r7 = fr_ldob(x, g5 + 1u + r5);
        fr_cmpo(x, 7u, r7);
        fr_n(x, 3u);
        if (fr_eq(x)) {
            FR_G(x, 0) = r5;
            fr_n(x, 1u);
            return;
        }
        fr_cmpo(x, 12u, r7);
        concmpo(x, 9u, r7);
        fr_n(x, 3u);
        if (fr_eq(x)) {
            FR_G(x, 0) = r5;
            fr_n(x, 1u);
            return;
        }
        ++r5;
        fr_n(x, 2u);
    }
    r5 = 0u;
    r7 = 0u;
    r8 = 0u;
    r9 = 0u;
    fr_n(x, 5u);
    for (;;) {
        /* 0x527bc */
        r6 = 0u;
        r3 = g5 + (r7 << 4);
        fr_n(x, 3u);
        for (;;) {
            r15 = fr_ldob(x, r3 + 0x44u + 4u * r6);
            fr_cmpo(x, r10, r15);
            fr_n(x, 3u);
            if (fr_eq(x)) {
                break;
            }
            r15 = fr_ldob(x, r3 + 0x45u + 4u * r6);
            r9 += r15;
            r6 = cmpinco(x, 3u, r6);
            fr_n(x, 4u);
            if (!fr_gt(x)) {
                break;
            }
        }
        fr_cmpo(x, r9, r8);
        fr_n(x, 2u);
        if (!fr_gt(x)) {
            fr_n(x, 1u);
            if (fr_lt(x)) {
                r5 = r7;
                fr_n(x, 1u);
            } else {
                fr_n(x, 11u);
                if (!fr_bit(x, 0u, random_bit(x))) {
                    r5 = r7;
                    fr_n(x, 1u);
                }
            }
            r8 = r9;
            fr_n(x, 1u);
        }
        ++r7;
        fr_cmpo(x, r4, r7);
        fr_n(x, 3u);
        if (!fr_gt(x)) {
            break;
        }
    }
    FR_G(x, 0) = r5;
    fr_n(x, 1u);
}

/* Sets the side's bit of 0x503054 and restarts its countdown. */
static void mark_sampled(fr_ctx *x)
{
    const uint32_t g1 = FR_G(x, 1);

    fr_stob(x, FR_G(x, 13) + 0x204u + g1, 32u);
    fr_cmpo(x, 0u, g1);
    fr_n(x, 4u);
    if (fr_eq(x)) {
        fr_st(x, SAMPLE_BITS, fr_ld(x, SAMPLE_BITS) | 1u);
        fr_n(x, 4u);
    } else {
        fr_st(x, SAMPLE_BITS, fr_ld(x, SAMPLE_BITS) | 2u);
        fr_n(x, 3u);
    }
}

/* 0x52518: file the recognised sample r7 (g13 + 0x60) with the follow-up
 * r8 (g13 + 0x62) into the character's action table. */
static void add_action_52518(fr_ctx *x)
{
    const uint32_t g13 = FR_G(x, 13);
    const uint32_t g1 = FR_G(x, 1);
    sampling_locals l = {{0u}};
    uint32_t *r = l.r;

    r[7] = fr_ldob(x, g13 + 0x60u + g1);
    r[8] = fr_ldob(x, g13 + 0x62u + g1);
    r[9] = fr_ldos(x, g13 + 0x40u + 2u * g1);
    FR_G(x, 5) = ACTION_TABLE;
    r[12] = FR_G(x, 6) * UINT32_C(0x454);
    FR_G(x, 5) += r[12];
    r[4] = fr_ldob(x, FR_G(x, 5));
    r[5] = 0u;
    fr_n(x, 9u);
    for (;;) {
        fr_cmpo(x, r[4], r[5]);
        fr_n(x, 2u);
        if (fr_le(x)) {
            break;
        }
        r[10] = fr_ldob(x, FR_G(x, 5) + 1u + r[5]);
        fr_cmpo(x, r[7], r[10]);
        fr_n(x, 3u);
        if (fr_eq(x)) {
            /* 0x52568: the sample has an entry. */
            r[5] <<= 4;
            FR_G(x, 5) += r[5];
            r[6] = 0u;
            r[12] = UINT32_C(0x7f);
            fr_n(x, 4u);
            for (;;) {
                const uint32_t g5 = FR_G(x, 5);

                r[11] = fr_ldob(x, g5 + 0x44u + 4u * r[6]);
                fr_cmpo(x, r[8], r[11]);
                fr_n(x, 3u);
                if (fr_eq(x)) {
                    /* 0x52614 */
                    fr_n(x, 1u);
                    FR_G(x, 14) = UINT32_C(0x00052618);
                    weight_5271c(x, &l);
                    r[11] = fr_ldos(x, g5 + 0x46u + 4u * r[6]);
                    r[10] = fr_ldos(x, g13 + 0x44u + 2u * g1);
                    r[9] += r[10];
                    fr_cmpo(x, r[9], r[11]);
                    fr_n(x, 5u);
                    if (!fr_eq(x)) {
                        fr_stos(x, g5 + 0x46u + 4u * r[6], r[9]);
                        fr_n(x, 2u);
                    }
                    break;
                }
                r[14] = fr_ldob(x, g13 + 0x54u + g1);
                fr_n(x, 2u);
                if (!fr_bit(x, 1u, r[14])) {
                    break;
                }
                fr_cmpo(x, r[11], r[12]);
                fr_n(x, 2u);
                if (!fr_eq(x)) {
                    r[6] = cmpinco(x, 3u, r[6]);
                    fr_n(x, 2u);
                    if (fr_gt(x)) {
                        continue;
                    }
                    fr_n(x, 1u);
                    FR_G(x, 14) = UINT32_C(0x000525a8);
                    pick_slot_5284c(x, &l);
                }
                /* 0x525a8 */
                r[10] = fr_ldos(x, g13 + 0x44u + 2u * g1);
                r[9] += r[10];
                fr_stob(x, g5 + 0x44u + 4u * r[6], r[8]);
                fr_stos(x, g5 + 0x46u + 4u * r[6], r[9]);
                r[12] = 128u;
                fr_stob(x, g5 + 0x45u + 4u * r[6], r[12]);
                r[15] = 32u;
                fr_n(x, 6u);
                mark_sampled(x);
                fr_n(x, 1u);
                break;
            }
            fr_stob(x, g13 + 0x54u + g1, 0u);
            fr_n(x, 2u);
            return;
        }
        ++r[5];
        fr_n(x, 2u);
    }
    /* 0x52640: a new entry. */
    r[14] = fr_ldob(x, g13 + 0x54u + g1);
    fr_n(x, 2u);
    if (fr_bit(x, 1u, r[14])) {
        r[12] = UINT32_C(0x41);
        r[4] = cmpinco(x, r[12], r[4]);
        fr_n(x, 3u);
        if (!fr_gt(x)) {
            --r[4];
            fr_n(x, 1u);
            fr_call(x, UINT32_C(0x00052774), pick_action_52774);
            r[5] = FR_G(x, 0);
            fr_n(x, 1u);
        }
        fr_stob(x, FR_G(x, 5), r[4]);
        fr_stob(x, FR_G(x, 5) + 1u + r[5], r[7]);
        r[5] <<= 4;
        FR_G(x, 5) += r[5];
        r[10] = fr_ldos(x, g13 + 0x44u + 2u * g1);
        r[9] += r[10];
        fr_stob(x, FR_G(x, 5) + 0x44u, r[8]);
        fr_stos(x, FR_G(x, 5) + 0x46u, r[9]);
        r[12] = 128u;
        fr_stob(x, FR_G(x, 5) + 0x45u, r[12]);
        r[6] = 1u;
        r[12] = 127u;
        fr_n(x, 12u);
        for (;;) {
            fr_cmpo(x, 4u, r[6]);
            fr_n(x, 2u);
            if (fr_le(x)) {
                break;
            }
            fr_stob(x, FR_G(x, 5) + 0x44u + 4u * r[6], r[12]);
            fr_stob(x, FR_G(x, 5) + 0x45u + 4u * r[6], r[12]);
            fr_stob(x, FR_G(x, 5) + 0x46u + 4u * r[6], r[12]);
            fr_stob(x, FR_G(x, 5) + 0x47u + 4u * r[6], r[12]);
            ++r[6];
            fr_n(x, 6u);
        }
        mark_sampled(x);
    }
    fr_stob(x, g13 + 0x54u + g1, 0u);
    fr_n(x, 2u);
}

/* 0x520d0 make_action_table, g1 the side, g6 the character. */
static void make_action_table_520d0(fr_ctx *x)
{
    const uint32_t g13 = FR_G(x, 13);
    const uint32_t g1 = FR_G(x, 1);
    const uint32_t f = FR_G(x, 7);
    sampling_locals l = {{0u}};
    uint32_t *r = l.r;
    unsigned passes = 0u;

    r[12] = FR_G(x, 6) << 12;
    FR_G(x, 4) += r[12];
    r[4] = fr_ldob(x, g13 + 0x50u + g1);
    r[5] = fr_ldob(x, g13 + 0x52u + g1);
    r[6] = g13 + (g1 << 6);
    r[10] = fr_ldob(x, g13 + 0x56u + g1);
    fr_n(x, 8u);
    if (fr_bit(x, 0u, r[10])) {
        fr_stos(x, g13 + 0x44u + 2u * g1,
                fr_ldos(x, g13 + 0x44u + 2u * g1) + 1u);
        fr_n(x, 3u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 1u, r[10])) {
        fr_stos(x, g13 + 0x40u + 2u * g1,
                fr_ldos(x, g13 + 0x40u + 2u * g1) + 1u);
        fr_n(x, 3u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 2u, r[10])) {
        fr_stos(x, g13 + 0x48u + 2u * g1,
                fr_ldos(x, g13 + 0x48u + 2u * g1) + 1u);
        fr_n(x, 3u);
    }
    r[8] = fr_ldos(x, f + 0x1aau);
    r[15] = fr_ldob(x, g13 + 0x5au + g1);
    fr_cmpo(x, 2u, r[8]);
    fr_n(x, 4u);
    if (fr_eq(x)) {
        r[15] = 0u;
        fr_stob(x, g13 + 0x5au + g1, r[15]);
        fr_n(x, 2u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 0u, r[15])) {
        return;
    }
    r[7] = fr_ldos(x, f + 0x1a8u);
    fr_cmpo(x, 1u, r[8]);
    fr_n(x, 3u);
    if (!fr_eq(x)) {
        return;
    }
    r[15] &= 1u;
    fr_stob(x, g13 + 0x5au + g1, r[15]);
    fr_stos(x, r[6] + 0x7cu + 2u * r[5], r[7]);
    r[5] = cmpinco(x, 31u, r[5]);
    fr_n(x, 5u);
    if (!fr_gt(x)) {
        r[5] = 0u;
        fr_n(x, 1u);
    }
    fr_stob(x, g13 + 0x52u + g1, r[5]);
    fr_n(x, 1u);
    for (;;) {
        if (++passes > ACTION_PASS_LIMIT) {
            if (x->status == VF2_OK) {
                x->status = VF2_ERROR_OUT_OF_BOUNDS;
            }
            return;
        }
        /* 0x52198 */
        fr_n(x, 1u);
        FR_G(x, 14) = UINT32_C(0x0005219c);
        recog_sample_52378(x, &l);
        fr_n(x, 1u);
        FR_G(x, 14) = UINT32_C(0x000521a0);
        reject_sample_53884(x, &l);
        r[12] = UINT32_C(0xff);
        r[8] = fr_ldob(x, g13 + 0x60u + g1);
        r[7] = fr_ldob(x, g13 + 0x5cu + g1);
        fr_cmpo(x, r[12], r[8]);
        fr_n(x, 5u);
        if (fr_eq(x)) {
            fr_cmpo(x, r[12], r[7]);
            r[12] >>= 1;
            fr_n(x, 3u);
            if (fr_eq(x)) {
                /* 0x522fc */
                r[12] = 0u;
                fr_stob(x, g13 + 0x56u + g1, r[12]);
                fr_stos(x, g13 + 0x44u + 2u * g1, r[12]);
                fr_stos(x, g13 + 0x40u + 2u * g1, r[12]);
                fr_n(x, 5u);
                return;
            }
            fr_cmpo(x, r[12], r[7]);
            fr_n(x, 2u);
            if (fr_eq(x)) {
                /* 0x522ac */
                r[15] = fr_ldob(x, g13 + 0x56u + g1);
                fr_n(x, 2u);
                if (fr_bit(x, 0u, r[15])) {
                    return;
                }
                r[12] = fr_ldos(x, f + 0x1aau);
                r[15] |= 1u;
                fr_stos(x, g13 + 0x44u + 2u * g1, r[12]);
                fr_stob(x, g13 + 0x56u + g1, r[15]);
                fr_n(x, 5u);
                return;
            }
            fr_stob(x, g13 + 0x60u + g1, r[7]);
            r[13] = fr_ldos(x, f + 0x1aau);
            r[14] = fr_ldos(x, g13 + 0x44u + 2u * g1);
            r[12] = 2u;
            r[14] -= r[13];
            r[13] -= 1u;
            fr_stob(x, g13 + 0x56u + g1, r[12]);
            fr_stos(x, g13 + 0x40u + 2u * g1, r[13]);
            fr_stos(x, g13 + 0x44u + 2u * g1, r[14]);
            fr_n(x, 10u);
            continue;
        }
        /* 0x5220c */
        r[13] = fr_ldos(x, f + 0x1aau);
        r[9] = fr_ldos(x, g13 + 0x48u + 2u * g1);
        r[8] = fr_ldos(x, g13 + 0x40u + 2u * g1);
        r[9] -= r[13];
        r[8] -= r[9];
        fr_cmpo(x, r[7], r[12]);
        r[14] = r[12] >> 1;
        fr_n(x, 8u);
        if (fr_eq(x)) {
            /* 0x5231c */
            r[15] = 30u;
            fr_cmpo(x, r[15], r[8]);
            r[13] = 0u;
            fr_n(x, 4u);
            if (!fr_gt(x)) {
                fr_stob(x, g13 + 0x56u + g1, r[13]);
                fr_stos(x, g13 + 0x44u + 2u * g1, r[13]);
                fr_stos(x, g13 + 0x40u + 2u * g1, r[13]);
                fr_stob(x, g13 + 0x60u + g1, r[12]);
                fr_n(x, 4u);
            }
            r[8] = 0u;
            r[15] = fr_ldob(x, g13 + 0x56u + g1) & 2u;
            fr_stob(x, g13 + 0x54u + g1, r[8]);
            fr_stob(x, g13 + 0x56u + g1, r[15]);
            fr_stos(x, g13 + 0x48u + 2u * g1, r[13]);
            fr_n(x, 6u);
            return;
        }
        fr_cmpo(x, r[7], r[14]);
        fr_n(x, 2u);
        if (fr_eq(x)) {
            /* 0x522d4 */
            r[15] = fr_ldob(x, g13 + 0x56u + g1);
            fr_n(x, 2u);
            if (fr_bit(x, 2u, r[15])) {
                return;
            }
            r[12] = fr_ldos(x, f + 0x1aau);
            r[15] |= 4u;
            fr_stos(x, g13 + 0x48u + 2u * g1, r[12]);
            fr_stob(x, g13 + 0x56u + g1, r[15]);
            fr_n(x, 5u);
            return;
        }
        fr_stos(x, g13 + 0x48u + 2u * g1, r[9]);
        fr_stos(x, g13 + 0x40u + 2u * g1, r[8]);
        r[15] = 30u;
        fr_cmpo(x, r[15], r[8]);
        fr_n(x, 5u);
        if (!fr_le(x)) {
            fr_stob(x, g13 + 0x62u + g1, r[7]);
            fr_n(x, 1u);
            fr_call(x, UINT32_C(0x00052518), add_action_52518);
        }
        fr_stob(x, g13 + 0x60u + g1, r[7]);
        fr_stob(x, g13 + 0x62u + g1, r[12]);
        r[12] = 2u;
        r[13] -= 1u;
        r[14] = fr_ldos(x, g13 + 0x48u + 2u * g1);
        r[15] = 0u;
        fr_stob(x, g13 + 0x56u + g1, r[12]);
        fr_stos(x, g13 + 0x40u + 2u * g1, r[13]);
        fr_stos(x, g13 + 0x44u + 2u * g1, r[14]);
        fr_stos(x, g13 + 0x48u + 2u * g1, r[15]);
        fr_n(x, 11u);
    }
}

/* 0x52e7c make_personal_table, g0 the player slot offset: count the
 * side's hits, guards and whiffs per stance into the table at g2. */
static void make_personal_table_52e7c(fr_ctx *x)
{
    const uint32_t f = FR_G(x, 7);
    uint32_t r4 = 0u;
    uint32_t r5 = 0u;
    uint32_t r6 = 0u;
    uint32_t r7 = 0u;
    uint32_t r8 = 0u;
    uint32_t r10 = fr_ldos(x, f + 0x1aau);
    uint32_t r11 = fr_ldos(x, f + 0x80au);

    fr_cmpo(x, r10, r11);
    fr_n(x, 5u);
    if (!fr_eq(x)) {
        return;
    }
    r10 = fr_ldob(x, SIDE_FLAGS + FR_G(x, 1));
    fr_stob(x, SIDE_FLAGS + FR_G(x, 1), 0u);
    FR_G(x, 1) += FR_G(x, 0);
    r11 = fr_ld(x, f + 0x1a4u);
    r4 = FR_G(x, 2) + (FR_G(x, 1) << 10);
    r6 = 7u;
    fr_n(x, 8u);
    if (!fr_bit(x, 18u, r11)) {
        r6 = fr_ldob(x, f + 0x821u);
        fr_n(x, 1u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 1u, r10)) {
        fr_stos(x, r4 + 0x16u, fr_ldis(x, r4 + 0x16u) + 1u);
        fr_stos(x, r4 + 0x18u + 2u * r6, fr_ldis(x, r4 + 0x18u + 2u * r6) + 1u);
        fr_n(x, 6u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 2u, r10)) {
        fr_stos(x, r4 + 0x28u, fr_ldis(x, r4 + 0x28u) + 1u);
        fr_stos(x, r4 + 0x2au + 2u * r6, fr_ldis(x, r4 + 0x2au + 2u * r6) + 1u);
        fr_n(x, 6u);
    }
    fr_n(x, 1u);
    if (!fr_bit(x, 0u, r10)) {
        return;
    }
    fr_stos(x, r4 + 0x4u, fr_ldis(x, r4 + 0x4u) + 1u);
    fr_stos(x, r4 + 0x6u + 2u * r6, fr_ldis(x, r4 + 0x6u + 2u * r6) + 1u);
    r7 = fr_ldos(x, f + 0x1a8u);
    r5 = 0u;
    fr_n(x, 9u);
    for (;;) {
        r8 = fr_ldos(x, r4 + 0x44u + 2u * r5);
        r5 = cmpinco(x, 256u, r5);
        fr_n(x, 3u);
        if (fr_le(x)) {
            return;
        }
        fr_cmpo(x, r7, r8);
        fr_n(x, 2u);
        if (fr_eq(x)) {
            return;
        }
        fr_cmpo(x, 0u, r8);
        fr_n(x, 2u);
        if (fr_eq(x)) {
            break;
        }
    }
    fr_stos(x, r4 + 0x3au, r5);
    fr_stos(x, r4 + 0x42u + 2u * r5, r7);
    fr_n(x, 2u);
}

/* One side of sampling: g1 the side, `task` its player task pointer. */
static void sampling_side(fr_ctx *x, uint32_t side, uint32_t own,
                          uint32_t other, uint32_t task)
{
    uint32_t r4 = 0u;
    uint32_t r15 = 0u;

    FR_G(x, 1) = side;
    FR_G(x, 2) = PERSONAL_TABLE;
    FR_G(x, 4) = ACTION_SAMPLES;
    FR_G(x, 5) = ACTION_TABLE;
    FR_G(x, 7) = fr_ld(x, own);
    FR_G(x, 8) = fr_ld(x, other);
    FR_G(x, 6) = fr_ldob(x, FR_G(x, 7) + 0x1b1u);
    fr_n(x, 7u);
    fr_call(x, UINT32_C(0x00051f98), hit_and_guard_check_51f98);
    r4 = side == 0u ? 2u : 1u;
    r15 = fr_ld(x, fr_ld(x, task));
    fr_n(x, 4u);
    if (fr_bit(x, 3u, r15)) {
        r4 = 0u;
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x00052974), rank_check_52974);
    }
    FR_G(x, 1) = side;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x000520d0), make_action_table_520d0);
    FR_G(x, 0) = r4;
    FR_G(x, 1) = side;
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00052e7c), make_personal_table_52e7c);
    r15 = fr_ldob(x, FR_G(x, 13) + 0x204u + FR_G(x, 1));
    fr_cmpo(x, 0u, r15);
    fr_stob(x, FR_G(x, 13) + 0x204u + FR_G(x, 1), r15 - 1u);
    fr_n(x, 4u);
    if (!fr_lt(x)) {
        fr_st(x, SAMPLE_BITS,
              fr_ld(x, SAMPLE_BITS) & ~(UINT32_C(1) << side));
        fr_n(x, 3u);
    }
}

/* 0x51e7c sampling, g13 the task. */
void fr_sampling_task_51e7c(fr_ctx *x)
{
    sampling_side(x, 0u, FIGHTER0, FIGHTER1, PLAYER_TASK0);
    sampling_side(x, 1u, FIGHTER1, FIGHTER0, PLAYER_TASK1);
}

vf2_status fr_sampling_task_run(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    if (cpu->ip != SAMPLING_ENTRY) {
        return VF2_ERROR_UNSUPPORTED;
    }
    return fr_run_entered(m, cpu, fr_sampling_task_51e7c);
}

/* Initialize the per-fighter move recorder. The persisted sample replay
 * (flag 0 at +0x1fd) is a separate path, not a cleared live recorder. */
vf2_status fr_sampling_init(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t flags, *r;
    const uint32_t task = cpu == NULL ? 0u : FR_G(&x, 13);

    if (machine == NULL || cpu == NULL || cpu->ip != 0x51d3cu ||
        cpu->local_frame_depth != 2u || task != 0x514e00u ||
        (fr_ldob(&x, task + 0x1fdu) & 1u) != 0u || x.status != VF2_OK)
        return VF2_ERROR_UNSUPPORTED;

    r = cpu->registers;
    FR_G(&x, 2) = 0x56f000u;
    FR_G(&x, 4) = 0x560000u;
    FR_G(&x, 5) = 0x1d00000u;
    FR_G(&x, 7) = fr_ld(&x, 0x500804u);
    FR_G(&x, 8) = fr_ld(&x, 0x500808u);
    for (unsigned i = 0u; i < 3u; ++i) fr_st(&x, task + 0x40u + 4u * i, 0u);
    for (unsigned i = 0u; i < 2u; ++i) {
        fr_st(&x, task + 0x54u + 4u * i, 0u);
        fr_st(&x, task + 0x5cu + 4u * i, UINT32_MAX);
    }
    r[12] = r[13] = UINT32_MAX;
    r[14] = 0u;
    for (unsigned i = 0u; i < 3u; ++i) {
        fr_st(&x, task + 0x64u + 8u * i, fr_ld(&x, FR_G(&x, 7) + 0x1230u + 4u * i));
        fr_st(&x, task + 0x68u + 8u * i, fr_ld(&x, FR_G(&x, 8) + 0x1230u + 4u * i));
    }
    FR_G(&x, 1) = 1u;
    r[10] = 0u;
    fr_stob(&x, task + 0x1fdu, 0u);
    flags = fr_ldos(&x, 0x500088u);
    r[11] = flags;
    fr_n(&x, 30u);
    if (!fr_bit(&x, 8u, flags)) {
        fr_n(&x, 1u);
        if (!fr_bit(&x, 7u, flags)) {
            const uint32_t control = fr_ld(&x, 0x500070u);

            fr_cmpo(&x, 0u, control);
            r[12] = r[13] = r[14] = 0u;
            fr_n(&x, 4u);
            if (control == 0u) {
                fr_st(&x, 0x5001c0u, 0u);
                fr_stob(&x, task + 0x230u, 0u);
                fr_stos(&x, task + 0x244u, 0u);
                for (unsigned i = 0u; i < 4u; ++i)
                    fr_st(&x, task + 0x234u + 4u * i, 0u);
                fr_stob(&x, task + 0x246u, 0u);
                fr_stob(&x, task + 0x247u, 0u);
                fr_n(&x, 8u);
                if (!fr_bit(&x, 5u, flags)) {
                    const uint32_t first = FR_G(&x, 7);
                    FR_G(&x, 7) = FR_G(&x, 8);
                    FR_G(&x, 8) = first;
                    fr_n(&x, 3u);
                }
                r[13] = fr_ldob(&x, FR_G(&x, 7) + 0x1b1u);
                fr_stob(&x, task + 0x231u, r[13]);
                r[14] = fr_ldob(&x, 0x50a14u + r[13]);
                fr_stob(&x, task + 0x232u, r[14]);
                fr_n(&x, 4u);
            }
        }
    }
    r[15] = 0x51e7cu;
    fr_st(&x, task + 0x0cu, r[15]);
    fr_n(&x, 2u);
    cpu->ip = r[15];
    return x.status;
}
