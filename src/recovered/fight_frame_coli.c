/* fa_coli, the fighters' collision task (0x221e8), run every frame of a
 * fight.
 *
 * Unless 0x508000 bit 5 is set, it calls the body push 0x23524 with g7/g8
 * the two fighters, then the guard-height check 0x22298 and the contact
 * query 0x22404 once for each side, and the hit resolution 0x225cc when a
 * query finds a hit.
 *
 * 0x23524 sends both fighters' positions to the coprocessor, builds each
 * fighter's 30 body spheres (0x2396c, into +0xd00) and the per-side
 * bounds masks (+0x614 / +0x618 / +0x624), picks the push table from both
 * fighters' state words (0x233d0), asks the coprocessor which spheres
 * touch (0x1d803b3b), folds the answer into the 16-word contact table at
 * g13 + 0x40 (0x238f8) and pushes the fighters apart (0x23694, a bal
 * leaf).
 *
 * The attack side of 0x22404 checks the contact masks and transforms
 * the collision point. A hit suspends the outer sweep at the resolution
 * boundary; the long effect and damage path is not yet fully recovered. */
#include "fight_frame_internal.h"

#define COLI_ENTRY UINT32_C(0x000221e8)
#define COLI_FLAGS UINT32_C(0x00508000)
#define FIGHTER0 UINT32_C(0x00500804)
#define FIGHTER1 UINT32_C(0x00500808)
/* Body sphere tables (word per side), the 30 slot bytes, sphere radii. */
#define SPHERE_TABLES UINT32_C(0x00023944)
#define SPHERE_SLOTS UINT32_C(0x0002394c)
#define SPHERE_RADII UINT32_C(0x020078a8)
/* Bounds planes: count word, then 16-byte entries. */
#define PLANE_COUNT UINT32_C(0x00023bb8)
#define PLANES UINT32_C(0x00023bbc)
#define SPHERE_BITS UINT32_C(0x02007b76)
#define CONTACT_REPLY UINT32_C(0x0091f880)
#define SPHERE_ORDER UINT32_C(0x00023284)
#define ATTACK_SPHERES UINT32_C(0x02007aca)

static int fr_g(const fr_ctx *x)
{
    return x->cpu->compare_result == VF2_I960_COMPARE_GREATER;
}

static uint32_t setbit(uint32_t value, uint32_t bit)
{
    return value | (UINT32_C(1) << (bit & 31u));
}

/* 0x23878: g3's sphere bits mapped through the word table at 0x2007b76. */
static void sphere_bits_23878(fr_ctx *x)
{
    const uint32_t in = FR_G(x, 3);
    uint32_t out = 0u;
    uint32_t i = 0u;

    fr_n(x, 3u);
    for (i = 0u; i < 30u; ++i) {
        fr_n(x, 1u);
        if (fr_bit(x, i, in)) {
            out = setbit(out, fr_ld(x, SPHERE_BITS + 4u * i));
            fr_n(x, 2u);
        }
        fr_cmpo(x, 29u, i);
        fr_n(x, 2u);
    }
    FR_G(x, 3) = out;
    fr_n(x, 1u);
}

/* 0x2396c, g7 the fighter: copy its 30 body spheres from the side's
 * table into +0xd00 (with the radius word), then test each against the
 * stage bounds and the floor, recording which ones cross into +0x614,
 * +0x618 and +0x624 and the deepest bounds push into +0x644 / +0x64c. */
static void body_spheres_2396c(fr_ctx *x)
{
    const uint32_t f = FR_G(x, 7);
    const uint32_t g13 = FR_G(x, 13);
    const uint32_t table = fr_ld(x, SPHERE_TABLES + 4u * fr_ldob(x, f + 4u));
    const uint32_t c = UINT32_C(0x3d4ccccd);
    uint32_t i = 0u;
    uint32_t r3 = 0u;
    uint32_t r6 = 0u;
    uint32_t r7 = 0u;
    uint32_t r11 = 0u;

    fr_n(x, 4u);
    for (i = 0u; i < 30u; ++i) {
        const uint32_t slot = fr_ldob(x, SPHERE_SLOTS + i);
        const uint32_t src = table + 12u * i;
        const uint32_t dst = f + 0xd00u + 16u * slot;
        const uint32_t a = fr_ld(x, src);
        const uint32_t b = fr_ld(x, src + 4u);
        const uint32_t d = fr_ld(x, src + 8u);
        const uint32_t radius = fr_ld(x, SPHERE_RADII + 0xcu + 16u * slot);

        fr_st(x, dst, a);
        fr_st(x, dst + 4u, b);
        fr_st(x, dst + 8u, d);
        fr_st(x, dst + 12u, radius);
        fr_cmpo(x, 29u, i);
        fr_n(x, 7u);
    }

    fr_st(x, g13 + 0xfcu, fr_addr(0u, c));
    fr_st(x, g13 + 0x100u, UINT32_C(0xbdcccccd));
    fr_st(x, g13 + 0x104u, fr_addr(fr_ld(x, UINT32_C(0x0050a010)), c));
    fr_st(x, g13 + 0x108u, fr_addr(fr_ld(x, f + 0x1cu), c));
    fr_st(x, g13 + 0x10cu, 0u);
    fr_st(x, g13 + 0x110u, 0u);
    fr_st(x, g13 + 0x114u, 0u);
    fr_st(x, g13 + 0x118u, 0u);
    fr_n(x, 19u);
    for (i = 4u; i >= 1u; --i) {
        fr_st(x, g13 + 0x11cu + 4u * (4u - i), 0u);
        fr_cmpo(x, 1u, i);
        fr_n(x, 4u);
    }
    fr_n(x, 3u);
    for (i = 4u; i >= 1u; --i) {
        fr_st(x, g13 + 0x12cu + 4u * (4u - i), 0u);
        fr_cmpo(x, 1u, i);
        fr_n(x, 4u);
    }
    FR_G(x, 4) = 0u;
    fr_n(x, 2u);

    for (r3 = 0u; r3 < 30u; ++r3) {
        const uint32_t q = f + 0xd00u + 16u * r3;
        const uint32_t r4 = fr_ld(x, q);
        uint32_t r5 = fr_ld(x, q + 4u);
        const uint32_t r15 = fr_ld(x, q + 12u);
        uint32_t word = 0u;

        r6 = fr_ld(x, q + 8u);
        r7 = fr_subr(r15, r5);
        r5 = fr_addr(r15, r5);
        fr_n(x, 4u);

        fr_cmpr(x, r7, fr_ld(x, g13 + 0xfcu));
        fr_n(x, 3u);
        if (!fr_g(x)) {
            word = fr_ld(x, g13 + 0x10cu);
            fr_st(x, g13 + 0x10cu, setbit(word, r3));
            fr_n(x, 3u);
        }
        fr_cmpr(x, r5, fr_ld(x, g13 + 0x100u));
        fr_n(x, 3u);
        if (!fr_g(x)) {
            word = fr_ld(x, g13 + 0x110u);
            fr_st(x, g13 + 0x110u, setbit(word, r3));
            fr_n(x, 3u);
        }
        fr_cmpr(x, r7, fr_ld(x, g13 + 0x104u));
        fr_n(x, 3u);
        if (!fr_g(x)) {
            word = fr_ld(x, g13 + 0x114u);
            fr_st(x, g13 + 0x114u, setbit(word, r3));
            fr_n(x, 3u);
        }
        fr_n(x, 2u);
        if (!fr_bit(x, 2u, fr_ld(x, f))) {
            fr_n(x, 2u);
            if (!fr_bit(x, 23u, fr_ld(x, f + 0x1a4u))) {
                fr_cmpr(x, r7, fr_ld(x, g13 + 0x108u));
                fr_n(x, 3u);
                if (!fr_g(x)) {
                    word = fr_ld(x, g13 + 0x118u);
                    fr_st(x, g13 + 0x118u, setbit(word, r3));
                    fr_n(x, 3u);
                }
            }
        }

        r11 = fr_ld(x, PLANE_COUNT);
        fr_n(x, 1u);
        do {
            const uint32_t e = PLANES + 16u * (r11 - 1u);
            uint32_t r8 = 0u;
            uint32_t r9 = 0u;
            uint32_t r10 = 0u;

            r11 -= 1u;
            r8 = fr_mulr(r4, fr_ld(x, e));
            r9 = fr_mulr(r6, fr_ld(x, e + 4u));
            r10 = fr_ld(x, UINT32_C(0x0050a00c)) ^ UINT32_C(0x80000000);
            r10 = fr_addr(r10, r8);
            r10 = fr_addr(r10, r9);
            fr_cmpi(x, 0u, r10);
            fr_n(x, 9u);
            if ((int32_t)r10 < 0) {
                fr_n(x, 2u);
                if (fr_bit(x, r3, fr_ld(x, g13 + 0x110u))) {
                    const uint32_t slot = g13 + 0x12cu + 4u * r11;

                    fr_cmpr(x, r10, fr_ld(x, slot));
                    fr_n(x, 3u);
                    if (!fr_g(x)) {
                        fr_st(x, slot, r10);
                        fr_n(x, 1u);
                    }
                }
            } else {
                const uint32_t slot = g13 + 0x11cu + 4u * r11;

                FR_G(x, 4) = setbit(FR_G(x, 4), r3);
                fr_st(x, slot, fr_ld(x, slot) + 1u);
                fr_n(x, 5u);
            }
            fr_cmpi(x, 0u, r11);
            fr_n(x, 1u);
        } while ((int32_t)r11 > 0);
        fr_cmpo(x, 29u, r3);
        fr_n(x, 2u);
    }

    FR_G(x, 3) = fr_ld(x, g13 + 0x114u) & FR_G(x, 4);
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00023878), sphere_bits_23878);
    fr_stos(x, f + 0x624u, FR_G(x, 3));
    FR_G(x, 4) = ~FR_G(x, 4);
    FR_G(x, 3) = fr_ld(x, g13 + 0x10cu) & FR_G(x, 4);
    fr_n(x, 4u);
    fr_call(x, UINT32_C(0x00023878), sphere_bits_23878);
    fr_stos(x, f + 0x614u, FR_G(x, 3));
    FR_G(x, 3) = fr_ld(x, g13 + 0x118u);
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00023878), sphere_bits_23878);
    fr_stos(x, f + 0x618u, FR_G(x, 3));
    fr_n(x, 1u);

    r11 = fr_ld(x, PLANE_COUNT);
    r6 = r11;
    r3 = 0u;
    fr_n(x, 3u);
    do {
        uint32_t r15 = 0u;

        r11 -= 1u;
        r15 = fr_ld(x, g13 + 0x11cu + 4u * r11);
        fr_cmpi(x, r3, r15);
        fr_n(x, 3u);
        if ((int32_t)r3 < (int32_t)r15) {
            r3 = r15;
            r6 = r11;
            fr_n(x, 2u);
        }
        fr_cmpi(x, 0u, r11);
        fr_n(x, 1u);
    } while ((int32_t)r11 > 0);
    r7 = fr_ld(x, g13 + 0x12cu + 4u * r6);
    fr_st(x, f + 0x644u, fr_mulr(r7, fr_ld(x, PLANES + 16u * r6)));
    fr_st(x, f + 0x64cu, fr_mulr(r7, fr_ld(x, PLANES + 16u * r6 + 4u)));
    fr_n(x, 6u);
}

/* 0x233d0: g6 from both fighters' state words, then the six push
 * parameters of the table it picks into the task block. */
static void push_mode_233d0(fr_ctx *x)
{
    const uint32_t g13 = FR_G(x, 13);
    uint32_t f0 = 0u;
    uint32_t f1 = 0u;
    uint32_t r3 = 0u;
    uint32_t r4 = 0u;
    uint32_t r7 = 0u;
    uint32_t r8 = 0u;
    uint32_t r9 = 0u;
    uint32_t r10 = 0u;
    uint32_t r11 = 0u;
    uint32_t r12 = 0u;
    uint32_t g6 = 0u;
    int special = 0;
    uint32_t i = 0u;
    static const uint32_t moves[3] = {0x242u, 0x241u, 0x6cu};

    f0 = fr_ld(x, FIGHTER0);
    f1 = fr_ld(x, FIGHTER1);
    FR_G(x, 7) = f0;
    FR_G(x, 8) = f1;
    r7 = fr_ld(x, f0 + 0x1a4u);
    r8 = fr_ld(x, f1 + 0x1a4u);
    r9 = r7 | r8;
    r10 = r7 & r8;
    r11 = r7 ^ r8;
    fr_n(x, 9u);

    /* 0x23398: either fighter in move 0x242, 0x241 or 0x6c. */
    r3 = fr_ldos(x, f0 + 0x1a8u);
    r4 = fr_ldos(x, f1 + 0x1a8u);
    fr_n(x, 2u);
    for (i = 0u; i < 3u && !special; ++i) {
        fr_n(x, 2u);
        fr_cmpo(x, r3, moves[i]);
        if (r3 == moves[i]) {
            special = 1;
            break;
        }
        fr_n(x, 1u);
        fr_cmpo(x, r4, moves[i]);
        if (r4 == moves[i]) {
            special = 1;
        }
    }
    if (special) {
        g6 = setbit(g6, 1u);
        fr_n(x, 2u);
    } else {
        fr_n(x, 2u);
        if (fr_bit(x, 18u, r9)) {
            g6 = setbit(g6, 0u);
            fr_n(x, 2u);
        } else {
            fr_n(x, 1u);
            if (fr_bit(x, 8u, r11)) {
                fr_n(x, 3u);
                fr_cmpo(x, 41u, fr_ldob(x, f0 + 0x820u));
                if (fr_ldob(x, f0 + 0x820u) != 41u) {
                    fr_n(x, 2u);
                    fr_cmpo(x, 41u, fr_ldob(x, f1 + 0x820u));
                    if (fr_ldob(x, f1 + 0x820u) != 41u) {
                        g6 = setbit(g6, 1u);
                        fr_n(x, 2u);
                    }
                }
            } else {
                fr_n(x, 1u);
                if (fr_bit(x, 8u, r10)) {
                    g6 = setbit(g6, 2u);
                    fr_n(x, 2u);
                }
            }
        }
    }
    /* 0x23434 */
    fr_n(x, 1u);
    if (fr_bit(x, 14u, r9)) {
        g6 = setbit(g6, 3u);
        fr_n(x, 2u);
    }
    FR_G(x, 6) = g6;

    r12 = UINT32_C(0x000232c4);
    fr_n(x, 2u);
    if (!fr_bit(x, 0u, g6)) {
        int fallback = 0;

        fr_n(x, 1u);
        if (fr_bit(x, 2u, g6)) {
            fr_n(x, 1u);
        } else {
            fr_n(x, 1u);
            if (fr_bit(x, 16u, r7)) {
                fr_n(x, 1u);
                if (fr_bit(x, 15u, r7)) {
                    fallback = 1;
                } else {
                    fr_n(x, 1u);
                    if (!fr_bit(x, 22u, r8)) {
                        fallback = 1;
                    } else {
                        fr_n(x, 2u);
                        if (fr_bit(x, 12u, fr_ld(x, f1 + 0x804u))) {
                            r12 = UINT32_C(0x0002333c);
                            fr_n(x, 2u);
                        } else {
                            fr_n(x, 2u);
                            if (fr_bit(x, 4u, fr_ld(x, f1 + 0x804u))) {
                                r12 = UINT32_C(0x0002333c);
                                fr_n(x, 2u);
                            } else {
                                fr_n(x, 1u);
                                fallback = 1;
                            }
                        }
                    }
                }
            } else {
                fr_n(x, 1u);
                if (fr_bit(x, 16u, r8)) {
                    fr_n(x, 1u);
                    if (fr_bit(x, 15u, r8)) {
                        fallback = 1;
                    } else {
                        fr_n(x, 1u);
                        if (!fr_bit(x, 22u, r7)) {
                            fallback = 1;
                        } else {
                            fr_n(x, 2u);
                            if (fr_bit(x, 12u, fr_ld(x, f0 + 0x804u))) {
                                r12 = UINT32_C(0x00023354);
                                fr_n(x, 2u);
                            } else {
                                fr_n(x, 2u);
                                if (fr_bit(x, 4u, fr_ld(x, f0 + 0x804u))) {
                                    r12 = UINT32_C(0x00023354);
                                    fr_n(x, 2u);
                                } else {
                                    fr_n(x, 1u);
                                    fallback = 1;
                                }
                            }
                        }
                    }
                } else {
                    fr_n(x, 1u);
                    if (fr_bit(x, 1u, g6)) {
                        fr_n(x, 1u);
                        if (fr_bit(x, 8u, r7)) {
                            r12 = UINT32_C(0x0002330c);
                        } else {
                            r12 = UINT32_C(0x00023324);
                        }
                        fr_n(x, 2u);
                    }
                }
            }
        }
        if (fallback) {
            /* 0x234cc */
            fr_n(x, 1u);
            if (!fr_bit(x, 16u, r7)) {
                r12 = UINT32_C(0x000232f4);
                fr_n(x, 2u);
            } else {
                fr_n(x, 1u);
                if (!fr_bit(x, 16u, r8)) {
                    r12 = UINT32_C(0x000232dc);
                    fr_n(x, 2u);
                } else {
                    fr_n(x, 1u);
                }
            }
        }
    }

    fr_st(x, g13 + 0xb4u, fr_ld(x, r12));
    fr_st(x, g13 + 0xb8u, fr_ld(x, r12 + 4u));
    fr_st(x, g13 + 0xc0u, fr_ld(x, r12 + 8u));
    fr_st(x, g13 + 0xc4u, fr_ld(x, r12 + 12u));
    fr_st(x, g13 + 0xbcu, fr_ld(x, r12 + 16u));
    fr_st(x, g13 + 0x88u, fr_ld(x, r12 + 20u));
    fr_n(x, 12u);
}

/* 0x238a4, g7 the fighter: g3 = its attack's sphere bits while +0x1a4
 * bit 8 is set and the attack is live, else 0. */
static void attack_spheres_238a4(fr_ctx *x)
{
    const uint32_t f = FR_G(x, 7);
    uint32_t bits = 0u;
    uint32_t move = 0u;
    uint32_t i = 0u;

    FR_G(x, 3) = 0u;
    fr_n(x, 4u);
    if (!fr_bit(x, 8u, fr_ld(x, f + 0x1a4u))) {
        return;
    }
    {
        const uint32_t r13 = fr_ldos(x, f + 0x1aau);
        const uint32_t r14 = fr_ldos(x, f + 0x808u);

        fr_cmpo(x, r13, r14);
        fr_n(x, 3u);
        if (r13 < r14) {
            return;
        }
    }
    move = fr_ldob(x, f + 0x820u);
    fr_cmpo(x, move, 41u);
    fr_n(x, 3u);
    if (move == 41u) {
        return;
    }
    bits = fr_ld(x, ATTACK_SPHERES + 4u * move);
    fr_n(x, 3u);
    for (i = 0u; i < 30u; ++i) {
        fr_n(x, 2u);
        if (fr_bit(x, fr_ldob(x, SPHERE_ORDER + i), bits)) {
            FR_G(x, 3) = setbit(FR_G(x, 3), i);
            fr_n(x, 1u);
        }
        fr_cmpo(x, 29u, i);
        fr_n(x, 2u);
    }
}

/* 0x238f8: fold the coprocessor's 30 contact words into the 16-word
 * table at g13 + 0x40 through the sphere order bytes. */
static void contact_table_238f8(fr_ctx *x)
{
    const uint32_t table = FR_G(x, 13) + 0x40u;
    uint32_t i = 0u;
    uint32_t j = 0u;

    fr_n(x, 4u);
    for (i = 0u; i < 30u; ++i) {
        const uint32_t r7 = fr_ldob(x, SPHERE_ORDER + i);
        const uint32_t r10 = fr_ld(x, CONTACT_REPLY + 4u * i);

        fr_n(x, 3u);
        for (j = 0u; j < 30u; ++j) {
            fr_n(x, 1u);
            if (fr_bit(x, j, r10)) {
                const uint32_t slot = table + 4u * fr_ldob(x, SPHERE_ORDER + j);

                fr_st(x, slot, setbit(fr_ld(x, slot), r7));
                fr_n(x, 4u);
            }
            fr_cmpo(x, 29u, j);
            fr_n(x, 2u);
        }
        fr_cmpo(x, 29u, i);
        fr_n(x, 2u);
    }
}

/* 0x2364c: the fighters' offset (x, z) through coprocessor command
 * 0x18003030 into g13 + 0xc8..0xd0. */
static void push_axis_2364c(fr_ctx *x)
{
    const uint32_t g13 = FR_G(x, 13);
    const uint32_t a = FR_G(x, 7) + 0x1f4u;
    const uint32_t b = FR_G(x, 8) + 0x1f4u;
    const uint32_t dx = fr_subr(fr_ld(x, a), fr_ld(x, b));
    const uint32_t dz = fr_subr(fr_ld(x, a + 8u), fr_ld(x, b + 8u));

    fr_fifo(x, UINT32_C(0x18003030));
    fr_fifo(x, dx);
    fr_fifo(x, 0u);
    fr_fifo(x, dz);
    fr_st(x, g13 + 0xc8u, fr_fifo_read(x));
    fr_st(x, g13 + 0xccu, fr_fifo_read(x));
    fr_st(x, g13 + 0xd0u, fr_fifo_read(x));
    fr_n(x, 16u);
}

/* The locals 0x23524 shares with its bal leaf 0x23694. */
typedef struct body_locals {
    uint32_t r4;
    uint32_t r6;
    uint32_t r8;
    uint32_t r10;
    uint32_t r11;
} body_locals;

/* 0x2383c / 0x23858: ease a fighter's +0x650 push down by 0.03. */
static void push_decay(fr_ctx *x, uint32_t f)
{
    uint32_t v = fr_subr(UINT32_C(0x3cf5c28f), fr_ld(x, f + 0x650u));

    fr_n(x, 4u);
    if (fr_bit(x, 31u, v)) {
        v = 0u;
        fr_n(x, 1u);
    }
    fr_st(x, f + 0x650u, v);
    fr_n(x, 1u);
}

/* 0x23694 (bal leaf, returns with bx (g14)): the push between the
 * fighters, the bounds push of each, the move through coprocessor
 * command 0x1e803d3d and the push decay. */
static void push_fighters_23694(fr_ctx *x, body_locals *l)
{
    const uint32_t g13 = FR_G(x, 13);
    uint32_t f0 = 0u;
    uint32_t f1 = 0u;
    uint32_t r8 = 0u;
    uint32_t r9 = 0u;
    uint32_t r10 = 0u;
    uint32_t r12 = 0u;
    uint32_t r13 = 0u;
    uint32_t r14 = 0u;
    uint32_t r15 = 0u;

    f0 = fr_ld(x, FIGHTER0);
    f1 = fr_ld(x, FIGHTER1);
    FR_G(x, 7) = f0;
    FR_G(x, 8) = f1;
    fr_n(x, 3u);
    if (fr_bit(x, 3u, FR_G(x, 6))) {
        fr_call(x, UINT32_C(0x0002364c), push_axis_2364c);
    }
    {
        const uint32_t contacts = fr_ld(x, g13 + 0x148u);

        fr_cmpo(x, 0u, contacts);
        fr_n(x, 2u);
        if (contacts == 0u) {
            fr_call(x, UINT32_C(0x0002364c), push_axis_2364c);
            fr_n(x, 3u);
        } else {
            const uint32_t mode = fr_ld(x, g13 + 0x88u);

            fr_cmpo(x, 5u, mode);
            fr_n(x, 2u);
            if (mode == 5u || mode == 4u) {
                const uint32_t f = mode == 5u ? f0 : f1;
                const uint32_t cap = UINT32_C(0x3e4ccccd);
                const uint32_t old = fr_ld(x, f + 0x650u);
                uint32_t v = 0u;

                if (mode == 4u) {
                    fr_cmpo(x, 4u, mode);
                    fr_n(x, 1u);
                }
                v = fr_addr(FR_G(x, 5), old);
                fr_cmpr(x, cap, v);
                fr_n(x, 5u);
                if (!fr_g(x)) {
                    v = cap;
                    FR_G(x, 5) = fr_subr(old, cap);
                    fr_n(x, 2u);
                }
                fr_st(x, f + 0x650u, v);
                if (mode == 5u) {
                    r9 = FR_G(x, 5);
                } else {
                    r13 = FR_G(x, 5);
                }
                fr_n(x, 5u);
            } else {
                uint32_t r3 = 0u;
                uint32_t r4 = 0u;
                uint32_t r6 = 0u;
                uint32_t r11 = 0u;
                const uint32_t k = UINT32_C(0x3e99999a);

                fr_cmpo(x, 4u, mode);
                fr_n(x, 1u);
                r4 = fr_subr(l->r4, l->r8);
                r6 = fr_subr(l->r6, l->r10);
                r8 = fr_ld(x, g13 + 0xc8u);
                r10 = fr_ld(x, g13 + 0xd0u);
                r9 = fr_mulr(r8, k);
                r11 = fr_mulr(l->r11, k);
                r4 = fr_subr(r9, r4);
                r6 = fr_subr(r11, r6);
                r4 = fr_mulr(r4, r8);
                r6 = fr_mulr(r6, r10);
                r4 = fr_addr(r4, r6);
                l->r4 = r4;
                l->r6 = r6;
                l->r11 = r11;
                fr_n(x, 13u);
                if (fr_bit(x, 31u, r4)) {
                    r4 ^= UINT32_C(0x80000000);
                    FR_G(x, 4) = fr_addr(FR_G(x, 4), r4);
                    l->r4 = r4;
                    fr_n(x, 2u);
                }
                r12 = fr_ld(x, g13 + 0xc8u);
                r13 = fr_ld(x, g13 + 0xccu);
                r14 = fr_ld(x, g13 + 0xd0u);
                r3 = fr_ld(x, g13 + 0xc0u) ^ UINT32_C(0x80000000);
                r3 = fr_mulr(FR_G(x, 4), r3);
                r8 = fr_mulr(r3, r12);
                r9 = fr_mulr(r3, r13);
                r10 = fr_mulr(r3, r14);
                r3 = fr_mulr(FR_G(x, 4), fr_ld(x, g13 + 0xc4u));
                r12 = fr_mulr(r3, r12);
                r13 = fr_mulr(r3, r13);
                r14 = fr_mulr(r3, r14);
                fr_n(x, 14u);
            }
        }
    }
    /* 0x237b0 */
    fr_st(x, g13 + 0xd4u, r8);
    fr_st(x, g13 + 0xd8u, r9);
    fr_st(x, g13 + 0xdcu, r10);
    fr_st(x, g13 + 0xe0u, r12);
    fr_st(x, g13 + 0xe4u, r13);
    fr_st(x, g13 + 0xe8u, r14);
    r8 = fr_subr(fr_ld(x, f0 + 0x644u), r8);
    r10 = fr_subr(fr_ld(x, f0 + 0x64cu), r10);
    r12 = fr_subr(fr_ld(x, f1 + 0x644u), r12);
    r14 = fr_subr(fr_ld(x, f1 + 0x64cu), r14);
    l->r8 = r8;
    l->r10 = r10;
    r15 = UINT32_C(0x1e803d3d);
    fr_fifo(x, r15);
    fr_fifo(x, r8);
    fr_fifo(x, r9);
    fr_fifo(x, r10);
    fr_fifo(x, r12);
    fr_fifo(x, r13);
    fr_fifo(x, r14);
    fr_st(x, f0 + 0x18u, fr_addr(fr_ld(x, f0 + 0x18u), r8));
    fr_st(x, f0 + 0x20u, fr_addr(fr_ld(x, f0 + 0x20u), r10));
    fr_st(x, f1 + 0x18u, fr_addr(fr_ld(x, f1 + 0x18u), r12));
    fr_st(x, f1 + 0x20u, fr_addr(fr_ld(x, f1 + 0x20u), r14));
    fr_n(x, 34u);
    push_decay(x, f0);
    push_decay(x, f1);
    fr_n(x, 1u);
}

/* 0x23524, g7/g8 the two fighters. */
static void body_push_23524(fr_ctx *x)
{
    const uint32_t g13 = FR_G(x, 13);
    body_locals l;
    uint32_t r5 = 0u;
    uint32_t r11 = 0u;
    uint32_t r12 = 0u;
    uint32_t i = 0u;

    l.r4 = fr_ld(x, FR_G(x, 7) + 0x1f4u);
    r5 = fr_ld(x, FR_G(x, 7) + 0x1f8u);
    l.r6 = fr_ld(x, FR_G(x, 7) + 0x1fcu);
    l.r8 = fr_ld(x, FR_G(x, 8) + 0x1f4u);
    l.r10 = fr_ld(x, FR_G(x, 8) + 0x1fcu);
    fr_fifo(x, UINT32_C(0x1f003e3e));
    fr_fifo(x, fr_subr(l.r4, l.r8));
    fr_fifo(x, fr_subr(l.r6, l.r10));
    fr_fifo(x, l.r4);
    fr_fifo(x, r5);
    fr_fifo(x, l.r6);
    fr_n(x, 14u);
    for (i = 16u; i >= 1u; --i) {
        fr_st(x, g13 + 0x40u + 4u * (16u - i), 0u);
        fr_cmpo(x, 1u, i);
        fr_n(x, 4u);
    }
    fr_fifo(x, UINT32_C(0x1d003a3a));
    FR_G(x, 7) = fr_ld(x, FIGHTER0);
    FR_G(x, 9) = UINT32_C(0x01000550);
    fr_n(x, 4u);
    fr_call(x, UINT32_C(0x0002396c), body_spheres_2396c);
    FR_G(x, 7) = fr_ld(x, FIGHTER1);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x0002396c), body_spheres_2396c);
    fr_call(x, UINT32_C(0x000233d0), push_mode_233d0);
    fr_n(x, 1u);
    if (fr_bit(x, 0u, FR_G(x, 6))) {
        fr_call(x, UINT32_C(0x0002364c), push_axis_2364c);
        fr_n(x, 1u);
        return;
    }
    FR_G(x, 7) = fr_ld(x, FIGHTER0);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x000238a4), attack_spheres_238a4);
    r11 = FR_G(x, 3);
    FR_G(x, 7) = fr_ld(x, FIGHTER1);
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x000238a4), attack_spheres_238a4);
    r12 = FR_G(x, 3);
    l.r11 = r11;
    {
        const uint32_t r3 = fr_ld(x, g13 + 0x88u);
        const uint32_t r13 = fr_ld(x, g13 + 0xb4u);
        const uint32_t r14 = fr_ld(x, g13 + 0xb8u);
        uint32_t r15 = 0u;

        fr_fifo(x, UINT32_C(0x1d803b3b));
        fr_fifo(x, r3);
        fr_fifo(x, r11);
        fr_fifo(x, r12);
        fr_fifo(x, r13);
        fr_fifo(x, r14);
        fr_st(x, g13 + 0x144u, fr_fifo_read(x));
        fr_st(x, g13 + 0x148u, fr_fifo_read(x));
        FR_G(x, 4) = fr_fifo_read(x);
        FR_G(x, 5) = fr_fifo_read(x);
        r15 = fr_addr(fr_ld(x, g13 + 0xf0u), fr_ld(x, g13 + 0xf4u));
        fr_st(x, g13 + 0xf4u, fr_ld(x, g13 + 0xf0u));
        r15 = fr_addr(fr_ld(x, g13 + 0xecu), r15);
        fr_st(x, g13 + 0xf0u, fr_ld(x, g13 + 0xecu));
        r15 = fr_addr(FR_G(x, 5), r15);
        fr_st(x, g13 + 0xecu, FR_G(x, 5));
        FR_G(x, 5) = fr_divr(UINT32_C(0x40800000), r15);
        fr_n(x, 28u);
    }
    fr_call(x, UINT32_C(0x000238f8), contact_table_238f8);
    fr_n(x, 1u);
    FR_G(x, 14) = UINT32_C(0x00023648);
    push_fighters_23694(x, &l);
}

/* 0x22298: g7's +0x6dc guard mask, the spheres of its 16 that sit low
 * enough while g8 attacks (+0x1a4 bit 8 set and bit 1 clear). */
static uint32_t low_spheres(fr_ctx *x, uint32_t f, uint32_t limit)
{
    const uint32_t r4 = fr_ld(x, f + 0x1f4u);
    uint32_t r5 = fr_ld(x, UINT32_C(0x0050a010));
    const uint32_t r6 = fr_ld(x, f + 0x1fcu);
    const uint32_t r14 = fr_ld(x, UINT32_C(0x0050a00c));
    uint32_t r10 = 0u;
    uint32_t mask = 0u;
    uint32_t i = 0u;

    fr_n(x, 5u);
    fr_cmpi(x, r4 & UINT32_C(0x7fffffff), r14);
    if ((int32_t)(r4 & UINT32_C(0x7fffffff)) < (int32_t)r14) {
        fr_n(x, 2u);
        fr_cmpi(x, r6 & UINT32_C(0x7fffffff), r14);
        if ((int32_t)(r6 & UINT32_C(0x7fffffff)) < (int32_t)r14) {
            r5 = 0u;
            fr_n(x, 1u);
        }
    }
    r10 = fr_addr(r5, fr_ld(x, limit));
    fr_n(x, 4u);
    for (i = 0u; i < 16u; ++i) {
        fr_cmpr(x, fr_ld(x, f + 0x1f8u + 12u * i), r10);
        fr_n(x, 3u);
        if (!fr_ge(x)) {
            mask = setbit(mask, i);
            fr_n(x, 1u);
        }
        fr_cmpo(x, 15u, i);
        fr_n(x, 3u);
    }
    return mask;
}

static void guard_mask_22298(fr_ctx *x)
{
    const uint32_t f = FR_G(x, 7);
    const uint32_t r7 = fr_ld(x, f + 0x1a4u);
    const uint32_t r8 = fr_ld(x, FR_G(x, 8) + 0x1a4u);
    const uint32_t r6 = fr_ldob(x, FR_G(x, 8) + 0x821u);
    uint32_t r11 = 0u;
    uint32_t r14 = 0u;

    fr_n(x, 5u);
    if (!fr_bit(x, 8u, r8)) {
        goto store;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 1u, r8)) {
        goto store;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 14u, r7)) {
        r14 = fr_ldos(x, f + 0x61cu);
        fr_cmpo(x, 0u, r14);
        fr_n(x, 2u);
        if (r14 != 0u) {
            fr_cmpi(x, 4u, r6);
            fr_n(x, 1u);
            if (r6 != 4u) {
                fr_cmpi(x, 5u, r6);
                fr_n(x, 1u);
                if (r6 != 5u) {
                    r11 = low_spheres(x, f, UINT32_C(0x0050a174));
                    fr_n(x, 1u);
                    goto store;
                }
            }
        }
    }
    /* 0x22320 */
    r14 = fr_ldos(x, f + 0x61cu);
    fr_cmpo(x, 0u, r14);
    fr_n(x, 2u);
    if (r14 != 0u) {
        goto store;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 14u, r7)) {
        goto store;
    }
    fr_cmpi(x, 6u, r6);
    fr_n(x, 1u);
    if (r6 != 6u) {
        fr_cmpi(x, 5u, r6);
        fr_n(x, 1u);
        if (r6 != 5u) {
            fr_cmpi(x, 2u, r6);
            fr_n(x, 1u);
            if (r6 != 2u) {
                goto store;
            }
        }
        fr_n(x, 1u);
        if (fr_bit(x, 12u, r7)) {
            r11 = UINT32_C(0xffff);
            fr_n(x, 2u);
            goto store;
        }
    }
    /* 0x2233c */
    fr_cmpr(x, fr_ld(x, f + 0x1f8u), fr_ld(x, f + 0x6e4u));
    fr_n(x, 4u);
    if (fr_ge(x)) {
        r11 = UINT32_C(0xffff);
        fr_n(x, 2u);
        goto store;
    }
    r11 = low_spheres(x, f, UINT32_C(0x0050a178));
    fr_n(x, 1u);
store:
    fr_stos(x, f + 0x6dcu, r11);
    fr_n(x, 1u);
}

static void clear_attack_latch(fr_ctx *x, uint32_t side, uint32_t link)
{
    const uint32_t latch = FR_G(x, 13) + 0x90u;

    FR_G(x, 14) = link;
    fr_stos(x, latch, fr_ldos(x, latch) & ~(UINT32_C(1) << (side & 31u)));
    fr_n(x, 5u);
}

static int ignore_throw_contact(fr_ctx *x, uint32_t action)
{
    static const uint16_t throws[] = {0x139u, 0x93u, 42u, 0x27eu, 0x330u, 0x127u};

    FR_G(x, 14) = 0x2244cu;
    fr_n(x, 4u);
    if (fr_bit(x, 0u, fr_ld(x, FR_G(x, 7) + 0x5b8u))) {
        for (unsigned i = 0u; i < sizeof(throws) / sizeof(throws[0]); ++i) {
            fr_cmpo(x, throws[i], action);
            fr_n(x, 2u);
            if (action == throws[i]) {
                fr_n(x, 2u);
                return 1;
            }
        }
    }
    fr_n(x, 1u);
    return 0;
}

static uint32_t contact_masks(fr_ctx *x, uint32_t attacks, uint32_t side)
{
    const uint32_t table = FR_G(x, 13) + 0x40u;
    uint32_t hit = 0u;

    while (attacks != 0u) {
        unsigned bit = 31u;

        while ((attacks & (UINT32_C(1) << bit)) == 0u) --bit;
        if (side != 1u) {
            hit |= fr_ld(x, table + 4u * bit);
            fr_n(x, 6u);
        } else {
            uint32_t matches = 0u;

            fr_n(x, 4u);
            for (unsigned i = 16u; i > 1u; --i) {
                if ((fr_ld(x, table + 4u * (i - 1u)) &
                     (UINT32_C(1) << bit)) != 0u) {
                    matches |= UINT32_C(1) << (i - 1u);
                    fr_n(x, 1u);
                }
                fr_n(x, 4u);
            }
            fr_n(x, 3u);
            hit |= matches;
        }
        attacks &= ~(UINT32_C(1) << bit);
    }
    fr_n(x, 2u);
    return hit;
}

static void contact_in_opponent_space(fr_ctx *x, uint32_t side, uint32_t defender)
{
    /* scanbit left a value of 31 when its input mask became empty. */
    const uint32_t point = fr_ldob(x, 0x232a5u + 2u * 31u);
    const uint32_t position = (side == 1u ? 0x0091fb80u : 0x0090fb80u) + 12u * point;
    const uint32_t angle = fr_ldis(x, defender + 0x26u);

    fr_cmpo(x, 1u, side);
    fr_n(x, side == 1u ? 4u : 5u);
    fr_fifo(x, 0x00800101u);
    fr_fifo(x, 0x01800303u);
    fr_cmpi(x, 0u, angle);
    fr_n(x, 6u);
    if (angle != 0u) {
        const uint32_t cursor = fr_ld(x, 0x005001e4u);
        fr_st(x, 0x0090e000u + cursor, 0u - angle);
        fr_stob(x, 0x005001e4u, cursor + 4u);
        fr_fifo(x, 0x36806d6du);
        fr_n(x, 7u);
    }
    fr_fifo(x, 0x03000606u);
    for (unsigned i = 0u; i < 3u; ++i)
        fr_fifo(x, fr_ld(x, defender + 0x18u + 4u * i) ^ UINT32_C(0x80000000));
    fr_fifo(x, 0x14802929u);
    for (unsigned i = 0u; i < 3u; ++i) fr_fifo(x, fr_ld(x, position + 4u * i));
    {
        uint32_t local[3];
        for (unsigned i = 0u; i < 3u; ++i) local[i] = fr_fifo_read(x);
        fr_fifo(x, 0x01000202u);
        for (unsigned i = 0u; i < 3u; ++i) fr_st(x, defender + 0x65cu + 4u * i, local[i]);
    }
    FR_G(x, 9) = 0x01000550u;
    fr_n(x, 23u);
}

/* 0x22404: check the attack window, use the coprocessor's sphere-contact
 * matrix, and transform a confirmed contact into the defender's space. */
static void contact_query_22404(fr_ctx *x)
{
    const uint32_t g13 = FR_G(x, 13);
    const uint32_t f = FR_G(x, 7), defender = FR_G(x, 8);
    const uint32_t side = fr_ldob(x, f + 4u);
    const uint32_t prior = fr_ldos(x, g13 + 0x8cu + 2u * side);
    const uint32_t action = fr_ldos(x, f + 0x1a8u);
    const uint32_t latch = g13 + 0x90u;
    uint32_t hit = 0u;

    fr_stos(x, g13 + 0x8cu + 2u * side, action);
    fr_n(x, 6u);
    if (!fr_bit(x, 8u, fr_ld(x, f + 0x1a4u))) {
        clear_attack_latch(x, side, 0x22428u);
        fr_n(x, 1u);
        goto no_contact;
    }
    fr_cmpo(x, prior, action);
    fr_n(x, 1u);
    if (prior != action) clear_attack_latch(x, side, 0x22434u);
    fr_n(x, 2u);
    if (fr_bit(x, side, fr_ldos(x, latch))) goto no_contact;
    {
        const uint32_t age = fr_ldos(x, f + 0x1aau);
        const uint32_t start = fr_ldos(x, f + 0x808u);

        fr_cmpo(x, age, start);
        fr_n(x, 3u);
        if (age < start) goto no_contact;
    }
    {
        const int ignored = ignore_throw_contact(x, action);

        fr_cmpo(x, 0u, (uint32_t)ignored);
        fr_n(x, 1u);
        if (ignored) goto no_contact;
    }
    fr_n(x, 4u);
    hit = contact_masks(x, fr_ld(x, ATTACK_SPHERES + 4u * fr_ldob(x, f + 0x820u)), side);
    hit &= ~fr_ldos(x, defender + 0x6dcu);
    fr_stos(x, defender + 0x6d4u, hit);
    fr_cmpo(x, 0u, hit);
    fr_n(x, 4u);
    if (hit == 0u) goto no_contact;
    fr_stos(x, latch, fr_ldos(x, latch) | (UINT32_C(1) << (side & 31u)));
    FR_G(x, 0) = 1u;
    fr_n(x, 4u);
    contact_in_opponent_space(x, side, defender);
    return;

no_contact:
    FR_G(x, 0) = 0u;
    fr_n(x, 1u);
}

void fr_coli_task_221e8(fr_ctx *x)
{
    uint32_t r6 = 0u;
    uint32_t f0 = 0u;
    uint32_t f1 = 0u;
    int active;

    fr_n(x, 2u);
    if (fr_bit(x, 5u, fr_ld(x, COLI_FLAGS))) {
        return;
    }
    f0 = fr_ld(x, FIGHTER0);
    f1 = fr_ld(x, FIGHTER1);
    active = ((fr_ld(x, f0 + 0x1a4u) | fr_ld(x, f1 + 0x1a4u)) & 0x100u) != 0u;
    FR_G(x, 7) = f0;
    FR_G(x, 8) = f1;
    fr_n(x, 4u);
    if (active) x->cpu->ip = 0x22210u;
    fr_call(x, UINT32_C(0x00023524), body_push_23524);
    FR_G(x, 7) = f0;
    FR_G(x, 8) = f1;
    if (active) x->cpu->ip = 0x22214u;
    fr_call(x, UINT32_C(0x00022298), guard_mask_22298);
    FR_G(x, 7) = f1;
    FR_G(x, 8) = f0;
    fr_n(x, 2u);
    if (active) x->cpu->ip = 0x22220u;
    fr_call(x, UINT32_C(0x00022298), guard_mask_22298);
    FR_G(x, 7) = f0;
    FR_G(x, 8) = f1;
    fr_n(x, 2u);
    if (active) x->cpu->ip = 0x2222cu;
    fr_call(x, UINT32_C(0x00022404), contact_query_22404);
    r6 = FR_G(x, 0);
    FR_G(x, 7) = f1;
    FR_G(x, 8) = f0;
    fr_n(x, 3u);
    if (active) x->cpu->ip = 0x2223cu;
    fr_call(x, UINT32_C(0x00022404), contact_query_22404);
    if (FR_G(x, 0) != 0u || r6 != 0u) {
        x->cpu->registers[6] = r6;
        x->cpu->registers[7] = f0;
        x->cpu->registers[8] = f1;
        x->cpu->registers[15] = fr_ld(x, COLI_FLAGS);
        x->cpu->ip = 0x2223cu;
        return;
    }
    fr_cmpo(x, 0u, FR_G(x, 0));
    fr_n(x, 1u);
    fr_cmpo(x, 0u, r6);
    fr_n(x, 1u);
    x->cpu->ip = COLI_ENTRY;
}

/* Dispatch a single hit or arbitrate two contacts. Equal priority
 * runs the second fighter's resolver first, using the real call frame. */
static vf2_status coli_dispatch_contact(fr_ctx *x)
{
    uint32_t *const r = x->cpu->registers;
    if (x->cpu->local_frame_depth == 0u) return VF2_ERROR_UNSUPPORTED;
    if (x->cpu->ip == 0x22290u) goto resolve;
    if (x->cpu->ip == 0x22280u) {
        fr_n(x, 1u);
        goto first;
    }

    const uint32_t second_contact = FR_G(x, 0);
    const uint32_t first_contact = r[6];
    fr_cmpo(x, 0u, second_contact);
    fr_n(x, 1u);
    if (second_contact == 0u) {
        fr_cmpo(x, 0u, first_contact);
        fr_n(x, 1u);
        if (first_contact) goto first;
        fr_n(x, 1u);
        return vf2_i960_cpu_return_procedure(x->cpu, x->m);
    }
    fr_cmpo(x, 0u, first_contact);
    fr_n(x, 1u);
    if (first_contact == 0u) goto resolve;

    r[4] = fr_ld(x, FR_G(x, 7) + 0x804u);
    r[5] = fr_ld(x, FR_G(x, 8) + 0x804u);
    fr_n(x, 3u);
    if (fr_bit(x, 15u, r[5])) {
        fr_n(x, 1u);
        if (!fr_bit(x, 15u, r[4])) goto first;
        fr_n(x, 1u);
    } else {
        fr_n(x, 1u);
        if (fr_bit(x, 15u, r[4])) goto resolve;
    }
    r[13] = fr_ldos(x, FR_G(x, 7) + 0x822u);
    r[14] = fr_ldos(x, FR_G(x, 8) + 0x822u);
    fr_cmpo(x, r[13], r[14]);
    fr_n(x, 3u);
    if (r[13] > r[14]) goto resolve;
    fr_n(x, 1u);
    if (r[13] < r[14]) goto first;

    r[13] = fr_ldos(x, FR_G(x, 7) + 0x808u);
    r[14] = fr_ldos(x, FR_G(x, 8) + 0x808u);
    fr_cmpo(x, r[13], r[14]);
    fr_n(x, 3u);
    if (r[13] < r[14]) goto resolve;
    fr_n(x, 1u);
    if (r[13] > r[14]) goto first;
    if (x->status != VF2_OK) return x->status;
    fr_n(x, 1u);
    return vf2_i960_cpu_enter_procedure(x->cpu, 0x22290u, 0x22280u);

first:
    FR_G(x, 7) = r[7];
    FR_G(x, 8) = r[8];
    fr_n(x, 2u);
resolve:
    if (x->status != VF2_OK) return x->status;
    fr_n(x, 1u);
    return vf2_i960_cpu_enter_procedure(x->cpu, 0x225ccu, 0x22294u);
}

int fr_coli_task_supported(fr_ctx *x)
{
    return (x->cpu->ip == COLI_ENTRY || x->cpu->ip == 0x2223cu ||
            x->cpu->ip == 0x22280u || x->cpu->ip == 0x22290u) &&
           x->cpu->local_frame_depth != 0u;
}

vf2_status fr_coli_task_run(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};

    if (cpu->ip != COLI_ENTRY) return coli_dispatch_contact(&x);
    fr_coli_task_221e8(&x);
    if (x.status != VF2_OK || cpu->ip == 0x2223cu) return x.status;
    fr_n(&x, 1u);
    return vf2_i960_cpu_return_procedure(cpu, m);
}
