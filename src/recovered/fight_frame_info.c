/* get_game_info (0x1645c), the task that refreshes what each fighter
 * knows about itself and its opponent every frame of a fight.
 *
 * For each live fighter (bit 31 of its status word) it runs get_my_info
 * 0x18144 with g7 the fighter and g8 the other: the ground height under
 * the fighter (calc_gyang_from_fu_vec 0x18e00 / 0x18e08 through the
 * coprocessor), its facing angle at 0x616, the speed control at 0x17b68
 * (the walk and dash steering that ends in the turn limit at 0x61a), the
 * distances to the stage edges (calc_stage_limit_dist 0x18d44) and the
 * landing time (calc_land_time 0x18c64). When both fighters are live it
 * runs get_en_info 0x18644 for each: the distance and angle to the
 * opponent and the flag word at 0x5b8 the move logic reads, which can
 * end in the throw-escape step 0x18bd4 (with calc_mht_adr 0x1ab34 and
 * the landing helper 0x18b58).
 *
 * Every reachable branch is translated. The jump table at 0x185d0 has
 * seven entries; a fighter whose index byte at 0x821 is past it is
 * refused before anything runs. Code the ROM never reaches
 * (0x18374..0x18388, 0x183e4..0x18420) is left out. */
#include "fight_frame_internal.h"

#define INFO_ENTRY UINT32_C(0x0001645c)
#define FIGHTER0 UINT32_C(0x00500804)
#define FIGHTER1 UINT32_C(0x00500808)
#define RUNTIME_FLAGS UINT32_C(0x00508000)
#define GROUND_RESULT UINT32_C(0x0050e000)
#define ESCAPE_TIMER UINT32_C(0x0050a0b6)
/* calc_mht_adr walks a motion list until it finds the id or an end
 * marker; the ROM's lists always end, this only keeps a corrupt state
 * finite. */
#define MHT_STEP_LIMIT 65536u

static int fr_eq(const fr_ctx *x)
{
    return x->cpu->compare_result == VF2_I960_COMPARE_EQUAL;
}

static int fr_gt(const fr_ctx *x)
{
    return x->cpu->compare_result == VF2_I960_COMPARE_GREATER;
}

static int fr_lt(const fr_ctx *x)
{
    return x->cpu->compare_result == VF2_I960_COMPARE_LESS;
}

static int fr_le(const fr_ctx *x)
{
    return fr_lt(x) || fr_eq(x);
}

/* concmpi, as the i960 manual gives it: with LESS set nothing changes;
 * otherwise EQUAL when src1 <= src2, GREATER when not. */
static void concmpi(fr_ctx *x, uint32_t src1, uint32_t src2)
{
    if ((x->cpu->arithmetic_control & UINT32_C(4)) == 0u) {
        fr_cmpi(x, (int32_t)src1 <= (int32_t)src2 ? 0u : 1u, 0u);
    }
}

/* alterbit: the bit follows the EQUAL the last test left. */
static uint32_t alterbit(const fr_ctx *x, uint32_t bit, uint32_t value)
{
    const uint32_t mask = UINT32_C(1) << bit;

    return (x->cpu->arithmetic_control & UINT32_C(2)) != 0u
        ? value | mask
        : value & ~mask;
}

static uint32_t sext16(uint32_t value)
{
    return (uint32_t)(int32_t)(int16_t)(uint16_t)value;
}

/* The angle window idiom: cmpi a, -w; concmpi a, w (EQUAL when a lies
 * between them, as the stepper keeps it). */
static void angle_window(fr_ctx *x, uint32_t angle, uint32_t width)
{
    fr_cmpi(x, angle, 0u - width);
    concmpi(x, angle, width);
}

/* The coprocessor's angle of (a, b): command 0x17802f2f with 0, a, b, 0,
 * then one word back (9 instructions with the lda and the ld). */
static uint32_t fifo_angle(fr_ctx *x, uint32_t a, uint32_t b)
{
    fr_fifo(x, UINT32_C(0x17802f2f));
    fr_fifo(x, 0u);
    fr_fifo(x, a);
    fr_fifo(x, b);
    fr_fifo(x, 0u);
    return fr_fifo_read(x);
}

/* The same command with four words of the caller's choosing. */
static uint32_t fifo_angle4(fr_ctx *x, uint32_t a, uint32_t b, uint32_t c,
                            uint32_t d)
{
    fr_fifo(x, UINT32_C(0x17802f2f));
    fr_fifo(x, a);
    fr_fifo(x, b);
    fr_fifo(x, c);
    fr_fifo(x, d);
    return fr_fifo_read(x);
}

static void fifo3(fr_ctx *x, const uint32_t v[3])
{
    const uint32_t port = FR_G(x, 11) + FR_G(x, 12);

    fr_st(x, port, v[0]);
    fr_st(x, port + 4u, v[1]);
    fr_st(x, port + 8u, v[2]);
}

static void fifo_load3(fr_ctx *x, uint32_t v[3])
{
    const uint32_t port = FR_G(x, 11) + FR_G(x, 12);

    v[0] = fr_ld(x, port);
    v[1] = fr_ld(x, port + 4u);
    v[2] = fr_ld(x, port + 8u);
}

static void load3(fr_ctx *x, uint32_t address, uint32_t v[3])
{
    v[0] = fr_ld(x, address);
    v[1] = fr_ld(x, address + 4u);
    v[2] = fr_ld(x, address + 8u);
}

static void store3(fr_ctx *x, uint32_t address, const uint32_t v[3])
{
    fr_st(x, address, v[0]);
    fr_st(x, address + 4u, v[1]);
    fr_st(x, address + 8u, v[2]);
}

/* 0x18e0c, the body of calc_gyang_from_fu_vec: both vectors at g0 and
 * g0 + 12 through command 0x14802929; with store (0x18e08) the results
 * go to g1. g0 is the coprocessor's angle of the two vectors, with
 * bit 15 flipped when the first one points the other way. */
static void gyang_body(fr_ctx *x, uint32_t store)
{
    const uint32_t g0 = FR_G(x, 0);
    uint32_t v[3];
    uint32_t a[3];
    uint32_t b[3];
    uint32_t r3 = 0u;
    uint32_t r7 = 0u;
    uint32_t r12 = 0u;

    load3(x, g0, v);
    fr_fifo(x, UINT32_C(0x14802929));
    fifo3(x, v);
    fifo_load3(x, a);
    load3(x, g0 + 12u, v);
    fr_fifo(x, UINT32_C(0x14802929));
    fifo3(x, v);
    fifo_load3(x, b);
    fr_cmpo(x, 0u, store ? 0u : 1u);
    fr_n(x, 11u);
    if (store) {
        store3(x, FR_G(x, 1), a);
        store3(x, FR_G(x, 1) + 12u, b);
        fr_n(x, 2u);
    }
    r7 = 0u;
    r12 = fr_ld(x, UINT32_C(0x0050a0bc));
    fr_cmpi(x, a[1], r12);
    fr_n(x, 3u);
    if (!fr_gt(x)) {
        r12 |= UINT32_C(0x80000000);
        fr_cmpr(x, a[1], r12);
        fr_n(x, 3u);
        if (!fr_lt(x)) {
            r3 = fifo_angle(x, a[2], a[0]);
            fr_n(x, 9u);
            fr_n(x, 1u);
            if (fr_bit(x, 31u, b[1])) {
                r7 ^= UINT32_C(0x8000);
                fr_n(x, 2u);
            }
            FR_G(x, 0) = r7 + r3;
            fr_n(x, 1u);
            return;
        }
    } else {
        r7 ^= UINT32_C(0x8000);
        fr_n(x, 1u);
    }
    r3 = fifo_angle(x, b[2], b[0]);
    FR_G(x, 0) = r7 + r3;
    fr_n(x, 10u);
}

/* 0x18e00 calc_gyang_from_fu_vec2: the angle only. */
static void gyang_18e00(fr_ctx *x)
{
    fr_n(x, 2u);
    gyang_body(x, 0u);
}

/* 0x18e08 calc_gyang_from_fu_vec: also stores both vectors at g1. */
static void gyang_18e08(fr_ctx *x)
{
    fr_n(x, 1u);
    gyang_body(x, 1u);
}

/* 0x18d44 calc_stage_limit_dist: the distance to the stage edge along
 * the direction -g0, the nearer of the x and z limits, into g1. */
static void stage_limit_18d44(fr_ctx *x)
{
    const uint32_t g7 = FR_G(x, 7);
    uint32_t r3 = 0u;
    uint32_t r4 = 0u;
    uint32_t r5 = 0u;
    uint32_t r6 = 0u;
    uint32_t r7 = 0u;
    uint32_t r8 = 0u;
    uint32_t r9 = 0u;
    const uint32_t r12 = 0u - FR_G(x, 0);

    fr_fifo(x, UINT32_C(0x10802121));
    fr_fifo(x, r12);
    r5 = fr_fifo_read(x);
    fr_fifo(x, UINT32_C(0x11002222));
    fr_fifo(x, r12);
    r6 = fr_fifo_read(x);
    r7 = fr_ld(x, UINT32_C(0x0050a00c));
    r8 = UINT32_C(0x461c4000);
    r9 = r8;
    r3 = fr_ld(x, g7 + 0x1f4u);
    fr_cmpi(x, 0u, r5);
    fr_n(x, 14u);
    if (!fr_eq(x)) {
        fr_n(x, 1u);
        if (!fr_lt(x)) {
            r3 ^= UINT32_C(0x80000000);
            fr_n(x, 1u);
        }
        r3 = fr_subr(r3, r7);
        r4 = fr_divr(r5, r6);
        r4 = fr_mulr(r3, r4);
        fr_fifo(x, UINT32_C(0x16802d2d));
        fr_fifo(x, r3);
        fr_fifo(x, r4);
        r8 = fr_fifo_read(x);
        fr_n(x, 8u);
    }
    r4 = fr_ld(x, g7 + 0x1fcu);
    fr_cmpi(x, 0u, r6);
    fr_n(x, 2u);
    if (!fr_eq(x)) {
        fr_n(x, 1u);
        if (!fr_lt(x)) {
            r4 ^= UINT32_C(0x80000000);
            fr_n(x, 1u);
        }
        r4 = fr_subr(r4, r7);
        r3 = fr_divr(r6, r5);
        r3 = fr_mulr(r4, r3);
        fr_fifo(x, UINT32_C(0x16802d2d));
        fr_fifo(x, r3);
        fr_fifo(x, r4);
        r9 = fr_fifo_read(x);
        fr_n(x, 8u);
    }
    FR_G(x, 1) = r8;
    fr_cmpr(x, r8, r9);
    fr_n(x, 3u);
    if (!fr_le(x)) {
        FR_G(x, 1) = r9;
        fr_n(x, 1u);
    }
}

/* 0x18c64 calc_land_time: while the fighter is airborne (status bit 2),
 * the frames until it falls to height g0, into g1. */
static void land_time_18c64(fr_ctx *x)
{
    const uint32_t g7 = FR_G(x, 7);
    const uint32_t g0 = FR_G(x, 0);
    uint32_t r3 = 0u;
    uint32_t r4 = 0u;
    uint32_t r5 = 0u;
    uint32_t r6 = 0u;
    uint32_t r15 = 0u;

    FR_G(x, 1) = 0u;
    r15 = fr_ld(x, g7);
    fr_n(x, 3u);
    if (!fr_bit(x, 2u, r15)) {
        return;
    }
    r5 = fr_subr(fr_ld(x, g7 + 0x5ccu), fr_ld(x, UINT32_C(0x0050a000)));
    r4 = fr_mulr(UINT32_C(0x3f000000), r5);
    r6 = fr_subr(fr_ld(x, g7 + 0x30u), r4);
    r4 = fr_subr(g0, fr_ld(x, g7 + 0x1f8u));
    r4 = fr_mulr(r5, r4);
    r4 = fr_mulr(UINT32_C(0x40000000), r4);
    r3 = fr_mulr(r6, r6);
    r4 = fr_addr(r3, r4);
    fr_fifo(x, UINT32_C(0x0d001a1a));
    fr_fifo(x, r4);
    r4 = fr_fifo_read(x);
    r4 = fr_subr(r6, r4);
    r4 = fr_divr(r5, r4);
    fr_fifo(x, UINT32_C(0x0c001818));
    fr_fifo(x, r4);
    FR_G(x, 1) = fr_fifo_read(x);
    fr_fifo(x, UINT32_C(0x0b801717));
    fr_fifo(x, FR_G(x, 1));
    r3 = fr_fifo_read(x);
    r4 = fr_addr(r3, UINT32_C(0x3f800000));
    r4 = fr_mulr(UINT32_C(0x3f000000), r4);
    r4 = fr_mulr(r4, r5);
    r4 = fr_subr(r4, fr_ld(x, g7 + 0x30u));
    r4 = fr_mulr(r3, r4);
    r4 = fr_addr(fr_ld(x, g7 + 0x1f8u), r4);
    r4 = fr_subr(UINT32_C(0x3ca3d70a), r4);
    fr_cmpr(x, r4, g0);
    fr_n(x, 42u);
    if (!fr_le(x)) {
        FR_G(x, 1) += 1u;
        fr_n(x, 1u);
    }
}

/* 0x18b58: when the fighter is airborne, project its height and the
 * shadow offset (command 0x2d805b5b) and mark it landed. */
static void land_18b58(fr_ctx *x)
{
    const uint32_t g7 = FR_G(x, 7);
    uint32_t r9 = fr_ld(x, g7);
    uint32_t r15 = 0u;

    fr_n(x, 2u);
    if (!fr_bit(x, 2u, r9)) {
        return;
    }
    fr_n(x, 2u);
    if (!fr_bit(x, 0u, fr_ldob(x, g7 + 0x840u))) {
        uint32_t r3 = 0u;
        uint32_t r4 = 0u;

        fr_fifo(x, UINT32_C(0x2d805b5b));
        fr_fifo(x, fr_ldis(x, g7 + 0x26u));
        fr_fifo(x, fr_ld(x, g7 + 0x80u));
        fr_fifo(x, fr_ld(x, g7 + 0x88u));
        r3 = fr_fifo_read(x);
        r4 = fr_fifo_read(x);
        fr_st(x, g7 + 0x18u, fr_subr(r3, fr_ld(x, g7 + 0x18u)));
        fr_st(x, g7 + 0x20u, fr_subr(r4, fr_ld(x, g7 + 0x20u)));
        fr_n(x, 16u);
    }
    fr_st(x, g7 + 0x84u,
          fr_subr(fr_ld(x, g7 + 0x1cu), fr_ld(x, g7 + 0x1f8u)));
    r9 &= ~UINT32_C(4);
    fr_st(x, g7, r9);
    r15 = fr_ld(x, g7 + 0x1a4u) & ~UINT32_C(0x10);
    fr_st(x, g7 + 0x1a4u, r15);
    fr_n(x, 9u);
}

/* 0x1ab34 calc_mht_adr: the entry of motion g0 whose type byte is g1,
 * or 0 when the list ends (type 0 or 8) first. */
static void mht_adr_1ab34(fr_ctx *x)
{
    uint32_t g0 = fr_ld(x, UINT32_C(0x0200d34c) +
                              4u * (FR_G(x, 0) & UINT32_C(0x1fff))) + 8u;
    uint32_t steps = 0u;

    fr_n(x, 4u);
    for (;;) {
        const uint32_t r3 = fr_ldob(x, g0);

        fr_cmpo(x, FR_G(x, 1), r3);
        fr_n(x, 2u);
        if (fr_eq(x)) {
            break;
        }
        fr_cmpo(x, 0u, r3);
        fr_n(x, 1u);
        if (!fr_eq(x)) {
            fr_cmpo(x, 8u, r3);
            fr_n(x, 1u);
        }
        if (fr_eq(x)) {
            g0 = 0u;
            fr_n(x, 1u);
            break;
        }
        g0 += fr_ldob(x, UINT32_C(0x0001b7f6) + r3);
        fr_n(x, 3u);
        if (++steps >= MHT_STEP_LIMIT || x->status != VF2_OK) {
            if (x->status == VF2_OK) {
                x->status = VF2_ERROR_OUT_OF_BOUNDS;
            }
            return;
        }
    }
    FR_G(x, 0) = g0;
}

/* 0x18bd4: the opponent g8 is caught in a throw escape; set both
 * fighters' motion words and the escape timing byte at 0x822. */
static void escape_18bd4(fr_ctx *x)
{
    const uint32_t g7 = FR_G(x, 7);
    const uint32_t g8 = FR_G(x, 8);
    const uint32_t r4 = fr_ldos(x, g8 + 0x19cu);
    uint32_t r3 = 0u;
    uint32_t r13 = 0u;
    uint32_t r15 = 0u;
    uint32_t g0 = 0u;

    FR_G(x, 0) = r4;
    FR_G(x, 1) = 5u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x0001ab34), mht_adr_1ab34);
    g0 = FR_G(x, 0);
    r3 = fr_ldos(x, g0 + 1u);
    fr_n(x, 2u);
    if (fr_bit(x, 15u, r4)) {
        r3 ^= UINT32_C(0x8000);
        fr_n(x, 1u);
    }
    fr_st(x, g7 + 0x198u, r3 + UINT32_C(0x11000000));
    fr_st(x, g7 + 0x1cu, fr_ld(x, g8 + 0x1cu));
    fr_n(x, 5u);
    fr_call(x, UINT32_C(0x00018b58), land_18b58);
    g0 = FR_G(x, 0);
    r15 = fr_ldib(x, g7 + 0x69cu);
    r15 = (uint32_t)((int32_t)r15 * 5);
    r13 = fr_ldib(x, g0 + 3u);
    r15 += 100u;
    r15 = (uint32_t)((int32_t)r13 * (int32_t)r15);
    r15 = (uint32_t)((int32_t)r15 / 100);
    fr_stob(x, g7 + 0x822u, r15);
    fr_st(x, g8 + 0x198u, r4 + UINT32_C(0x10000000));
    fr_st(x, g8, fr_ld(x, g8) & ~UINT32_C(0x10));
    fr_st(x, g7 + 0x1a4u, fr_ld(x, g7 + 0x1a4u) & ~(UINT32_C(1) << 21u));
    r3 = fr_ld(x, g8);
    r15 = fr_ld(x, g7);
    (void)fr_bit(x, 10u, r3);
    fr_st(x, g7, alterbit(x, 6u, r15));
    fr_n(x, 22u);
}

/* Shared tail of the 0x17b68 steering cases: the coprocessor angle to
 * the stage centre from (r6, r7), less the fighter's facing at 0x616,
 * into r5 (16 instructions up to and including the bbs on r3). Returns
 * the facing-relative angle tested by the caller. */
static uint32_t steer_angle(fr_ctx *x, uint32_t r6, uint32_t r7,
                            uint32_t *r8_out, uint32_t *r6_out)
{
    const uint32_t g7 = FR_G(x, 7);
    uint32_t r8 = fifo_angle(x, r7, r6);
    uint32_t facing = 0u;

    r8 += UINT32_C(0x2000);
    r8 &= UINT32_C(0xc000);
    facing = fr_ldis(x, g7 + 0x616u);
    *r8_out = r8;
    *r6_out = facing;
    return facing - r8;
}

/* 0x17b68, the speed control get_my_info calls: steer a walking or
 * dashing fighter (status bit 7) toward or around the ring edge and
 * clamp its turn into 0x61a. */
static void speed_control_17b68(fr_ctx *x)
{
    const uint32_t g7 = FR_G(x, 7);
    uint32_t r3 = 0u;
    uint32_t r4 = 0u;
    uint32_t r5 = 0u;
    uint32_t r6 = 0u;
    uint32_t r7 = 0u;
    uint32_t r8 = 0u;
    uint32_t r9 = 0u;
    uint32_t r10 = 0u;
    uint32_t r11 = 0u;
    uint32_t r13 = 0u;
    uint32_t r14 = 0u;
    uint32_t r15 = 0u;

    r15 = fr_ld(x, g7);
    fr_n(x, 2u);
    if (!fr_bit(x, 7u, r15)) {
        return;
    }
    r15 = fr_ld(x, RUNTIME_FLAGS);
    fr_n(x, 2u);
    if (fr_bit(x, 5u, r15)) {
        return;
    }
    fr_st(x, g7, fr_ld(x, g7) & ~UINT32_C(0x2000));
    r10 = 0u;
    r3 = fr_ld(x, g7 + 0x1f4u);
    r5 = fr_ld(x, g7 + 0x1fcu);
    FR_G(x, 4) = fr_ld(x, UINT32_C(0x0050a010));
    r11 = 1u;
    r14 = fr_ld(x, UINT32_C(0x0050a00c));
    r13 = r3 & ~UINT32_C(0x80000000);
    fr_cmpi(x, r13, r14);
    fr_n(x, 11u);
    if (fr_lt(x)) {
        r13 = r5 & ~UINT32_C(0x80000000);
        fr_cmpi(x, r13, r14);
        fr_n(x, 2u);
        if (fr_lt(x)) {
            FR_G(x, 4) = 0u;
            r11 = 0u;
            fr_n(x, 2u);
        }
    }
    r14 = fr_ldos(x, g7 + 0x624u);
    fr_cmpo(x, 0u, r14);
    fr_n(x, 2u);
    if (!fr_eq(x)) {
        fr_st(x, g7, fr_ld(x, g7) | UINT32_C(0x20));
        fr_n(x, 3u);
    }
    r15 = fr_ld(x, g7 + 0x1a4u);
    fr_n(x, 2u);
    if (fr_bit(x, 23u, r15)) {
        goto L17fe8;
    }
    r15 = fr_ld(x, g7);
    fr_n(x, 2u);
    if (fr_bit(x, 2u, r15)) {
        goto L17e08;
    }
    r14 = fr_ldos(x, g7 + 0x61cu);
    fr_cmpo(x, 0u, r14);
    fr_n(x, 2u);
    if (!fr_eq(x)) {
        goto L17c20;
    }
    r15 = fr_ld(x, g7 + 0x804u);
    fr_n(x, 2u);
    if (fr_bit(x, 4u, r15)) {
        fr_st(x, g7 + 0x1a4u, fr_ld(x, g7 + 0x1a4u) | UINT32_C(0x10));
        fr_n(x, 3u);
    }
    r4 = fr_ldos(x, g7 + 0x618u);
    fr_cmpo(x, 0u, r4);
    fr_n(x, 2u);
    if (fr_eq(x)) {
        return;
    }
    r15 = fr_ld(x, g7 + 0x1a4u);
    fr_n(x, 2u);
    if (!fr_bit(x, 29u, r15)) {
        return;
    }
    r15 = fr_ld(x, g7);
    fr_n(x, 2u);
    if (!fr_bit(x, 10u, r15)) {
        goto L17c8c;
    }
    fr_n(x, 1u);
    goto L17c9c;

L17c20:
    fr_st(x, g7 + 0x1a4u, fr_ld(x, g7 + 0x1a4u) & ~UINT32_C(0x10));
    r14 = fr_ldos(x, g7 + 0x60eu);
    fr_cmpo(x, 0u, r14);
    fr_n(x, 5u);
    if (!fr_eq(x)) {
        goto L17c58;
    }
    fr_cmpo(x, 0u, r11);
    fr_n(x, 1u);
    if (!fr_eq(x)) {
        r10 |= 1u;
        fr_n(x, 2u);
        goto L17e7c;
    }
    fr_st(x, g7 + 0x620u, r11);
    fr_st(x, g7 + 0x620u, 0u);
    r3 = 0u;
    fr_st(x, g7 + 0x30u, r3);
    fr_st(x, g7 + 0x1cu, r3);
    fr_n(x, 6u);

L17c58:
    r14 = fr_ld(x, g7 + 0x620u);
    fr_cmpo(x, 0u, r14);
    fr_n(x, 2u);
    if (!fr_eq(x)) {
        return;
    }
    r15 = fr_ld(x, g7 + 0x1a4u);
    fr_n(x, 2u);
    if (fr_bit(x, 14u, r15)) {
        goto L17d40;
    }
    r15 = fr_ld(x, g7 + 0x1a4u);
    fr_n(x, 2u);
    if (fr_bit(x, 16u, r15)) {
        goto L17d40;
    }
    r4 = fr_ldos(x, g7 + 0x618u);
    r13 = UINT32_C(0x9000);
    fr_cmpo(x, r13, r4);
    fr_n(x, 3u);
    if (!fr_eq(x)) {
        return;
    }
    r14 = fr_ldos(x, g7 + 0x614u);
    fr_n(x, 2u);
    if (fr_bit(x, 15u, r14)) {
        goto L17c9c;
    }
    r14 = fr_ldos(x, g7 + 0x614u);
    fr_n(x, 2u);
    if (!fr_bit(x, 12u, r14)) {
        return;
    }

L17c8c:
    r6 = fr_ld(x, g7 + 0x2a8u);
    r7 = fr_ld(x, g7 + 0x2b0u);
    r9 = 0u;
    fr_n(x, 4u);
    goto L17cb0;

L17c9c:
    r14 = fr_ldos(x, g7 + 0x614u);
    fr_n(x, 2u);
    if (fr_bit(x, 12u, r14)) {
        return;
    }
    r6 = fr_ld(x, g7 + 0x284u);
    r7 = fr_ld(x, g7 + 0x28cu);
    r9 = UINT32_MAX;
    fr_n(x, 3u);

L17cb0:
    r5 = steer_angle(x, r6, r7, &r8, &r6);
    r3 = r5 + FR_G(x, 12);
    fr_n(x, 16u);
    if (!fr_bit(x, 15u, r3)) {
        fr_st(x, g7 + 0x198u, UINT32_C(0x18b));
        r7 = UINT32_C(0x3000);
        r5 = 0u;
        fr_n(x, 5u);
    } else {
        fr_st(x, g7 + 0x198u, UINT32_C(0x0c02018a));
        r9 = ~r9;
        r7 = UINT32_C(0x5000);
        r5 = 0u;
        fr_n(x, 5u);
    }
    r15 = fr_ld(x, g7);
    fr_n(x, 2u);
    if (fr_bit(x, 6u, r15)) {
        r9 = ~r9;
        fr_n(x, 1u);
    }
    fr_cmpo(x, 0u, r9);
    fr_n(x, 1u);
    if (fr_eq(x)) {
        fr_st(x, g7, fr_ld(x, g7) ^ UINT32_C(0x40));
        fr_n(x, 3u);
    }
    fr_n(x, 1u);
    goto L18008;

L17d40:
    r3 = UINT32_C(0x6e03) & fr_ldos(x, g7 + 0x628u);
    fr_cmpo(x, 0u, r3);
    fr_n(x, 4u);
    if (fr_eq(x)) {
        return;
    }
    r6 = fr_ld(x, g7 + 0x1f4u);
    r7 = fr_ld(x, g7 + 0x1fcu);
    r5 = steer_angle(x, r6, r7, &r8, &r6);
    r3 = r5 + FR_G(x, 12);
    fr_n(x, 18u);
    if (!fr_bit(x, 15u, r3)) {
        r7 = UINT32_C(0x3000);
        r15 = fr_ld(x, g7 + 0x1a4u);
        fr_n(x, 3u);
        if (!fr_bit(x, 11u, r15)) {
            fr_st(x, g7 + 0x198u, UINT32_C(0x0c020183));
            r5 = 0u;
        } else {
            fr_st(x, g7 + 0x198u, UINT32_C(0x0c020184));
            r5 = UINT32_C(0x8000);
        }
    } else {
        r7 = UINT32_C(0x5000);
        r15 = fr_ld(x, g7 + 0x1a4u);
        fr_n(x, 3u);
        if (!fr_bit(x, 11u, r15)) {
            fr_st(x, g7 + 0x198u, UINT32_C(0x0c020182));
            r5 = 0u;
        } else {
            fr_st(x, g7 + 0x198u, UINT32_C(0x0c020185));
            r5 = UINT32_C(0x8000);
        }
    }
    fr_n(x, 4u);
    goto L18008;

L17e08:
    r15 = fr_ld(x, g7);
    fr_n(x, 2u);
    if (fr_bit(x, 3u, r15)) {
        return;
    }
    {
        uint32_t r6s = 0u;

        r5 = fr_addr(UINT32_C(0x3ca3d70a), FR_G(x, 4));
        r6s = fr_ld(x, g7 + 0x1cu);
        r3 = fr_addr(r5, fr_ld(x, g7 + 0x81cu));
        fr_cmpr(x, r6s, r3);
        fr_n(x, 7u);
        if (fr_ge(x)) {
            goto L17e68;
        }
        r10 |= 1u;
        r3 = fr_addr(r5, fr_ld(x, g7 + 0x84u));
        fr_cmpr(x, r6s, r3);
        fr_n(x, 5u);
        if (fr_ge(x)) {
            goto L17e68;
        }
    }

L17e44:
    fr_st(x, g7, fr_ld(x, g7) | UINT32_C(0x2000));
    fr_st(x, g7 + 0x1cu, FR_G(x, 4));
    fr_st(x, g7 + 0x620u, r11);
    fr_st(x, g7 + 0x30u, 0u);
    fr_n(x, 7u);
    fr_call(x, UINT32_C(0x00018b58), land_18b58);
    return;

L17e68:
    r14 = fr_ldos(x, g7 + 0x61cu);
    fr_cmpo(x, 0u, r14);
    fr_n(x, 2u);
    if (fr_eq(x)) {
        return;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 31u, FR_G(x, 4))) {
        goto L17e7c;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 0u, r10)) {
        goto L17e44;
    }
    return;

L17e7c:
    r15 = fr_ld(x, g7 + 0x1a4u);
    fr_n(x, 2u);
    if (!fr_bit(x, 14u, r15)) {
        r15 = fr_ld(x, g7 + 0x1a4u);
        fr_n(x, 2u);
        if (!fr_bit(x, 16u, r15)) {
            goto L17eb0;
        }
    }
    r3 = UINT32_C(0xfc00) & fr_ldos(x, g7 + 0x614u);
    fr_cmpo(x, 0u, r3);
    fr_n(x, 4u);
    if (!fr_eq(x)) {
        r6 = fr_ld(x, g7 + 0x1f4u);
        r7 = fr_ld(x, g7 + 0x1fcu);
        r5 = steer_angle(x, r6, r7, &r8, &r6);
        r15 = fr_ld(x, g7 + 0x1a4u);
        fr_n(x, 18u);
        if (!fr_bit(x, 11u, r15)) {
            r7 = UINT32_C(0x5000);
            r5 = 0u;
            fr_st(x, g7 + 0x198u, UINT32_C(0x0c020186));
        } else {
            r7 = UINT32_C(0x3000);
            r5 = UINT32_C(0x8000);
            fr_st(x, g7 + 0x198u, UINT32_C(0x0c020188));
        }
        fr_n(x, 5u);
        goto L17fb8;
    }
    r3 = UINT32_C(0x4e) & fr_ldos(x, g7 + 0x614u);
    fr_cmpo(x, 0u, r3);
    fr_n(x, 4u);
    if (!fr_eq(x)) {
        r6 = fr_ld(x, g7 + 0x1f4u);
        r7 = fr_ld(x, g7 + 0x1fcu);
        r5 = steer_angle(x, r6, r7, &r8, &r6);
        r15 = fr_ld(x, g7 + 0x1a4u);
        fr_n(x, 18u);
        if (!fr_bit(x, 11u, r15)) {
            r7 = UINT32_C(0x3000);
            r5 = 0u;
            fr_st(x, g7 + 0x198u, UINT32_C(0x0c020187));
            fr_n(x, 5u);
        } else {
            r7 = UINT32_C(0x5000);
            r5 = UINT32_C(0x8000);
            fr_st(x, g7 + 0x198u, UINT32_C(0x0c020189));
            fr_n(x, 4u);
        }
        goto L17fb8;
    }

L17eb0:
    r7 = 0u;
    r14 = fr_ldos(x, g7 + 0x614u);
    fr_cmpo(x, 0u, r14);
    fr_n(x, 3u);
    if (!fr_eq(x)) {
        goto L17fb8;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 0u, r10)) {
        goto L17e44;
    }
    return;

L17fb8:
    fr_st(x, g7, fr_ld(x, g7) | UINT32_C(0x2000));
    fr_st(x, g7 + 0x1cu, 0u);
    fr_st(x, g7 + 0x620u, 0u);
    fr_st(x, g7 + 0x30u, 0u);
    fr_n(x, 9u);
    fr_call(x, UINT32_C(0x00018b58), land_18b58);
    fr_cmpo(x, 0u, r7);
    fr_n(x, 1u);
    if (!fr_eq(x)) {
        goto L18008;
    }
    return;

L17fe8:
    r3 = 0u;
    fr_st(x, g7 + 0x30u, r3);
    fr_st(x, g7 + 0x1cu, r3);
    r14 = fr_ldos(x, g7 + 0x624u);
    fr_cmpo(x, 0u, r14);
    fr_n(x, 5u);
    if (fr_eq(x)) {
        return;
    }
    fr_st(x, g7 + 0x620u, 1u);
    fr_n(x, 2u);
    return;

L18008:
    /* Turn toward r6 + r5 from the current turn 0x5b4 + r5, at most
     * 0x1000 (or 0x7000 the other way) per frame, then clamp the
     * result to the cone of half-width r7 around r8 into 0x61a. */
    r4 = fr_ldis(x, g7 + 0x5b4u);
    r4 += r5;
    r6 += r5;
    r5 = sext16(r4 - r6);
    fr_n(x, 7u);
    if (fr_bit(x, 15u, r5)) {
        fr_n(x, 1u);
        if (!fr_bit(x, 14u, r5)) {
            r4 = UINT32_C(0xffff9000);
            fr_cmpi(x, r5, r4);
            fr_n(x, 2u);
            if (!fr_ge(x)) {
                r4 = r5;
                fr_n(x, 1u);
            }
        } else {
            r4 = UINT32_C(0xfffff000);
            fr_cmpi(x, r5, r4);
            fr_n(x, 2u);
            if (!fr_le(x)) {
                r4 = r5;
                fr_n(x, 2u);
            }
        }
    } else {
        fr_n(x, 1u);
        if (!fr_bit(x, 14u, r5)) {
            r4 = UINT32_C(0x1000);
            fr_cmpo(x, r5, r4);
            fr_n(x, 2u);
            if (!fr_ge(x)) {
                r4 = r5;
                fr_n(x, 2u);
            }
        } else {
            r4 = UINT32_C(0x7000);
            fr_cmpo(x, r5, r4);
            fr_n(x, 2u);
            if (!fr_le(x)) {
                r4 = r5;
                fr_n(x, 2u);
            }
        }
    }
    r6 += r4;
    r5 = sext16(r6 - r8);
    fr_n(x, 5u);
    if (!fr_bit(x, 14u, r7)) {
        r4 = 0u - r7;
        fr_cmpi(x, r5, r4);
        fr_n(x, 2u);
        if (!fr_lt(x)) {
            r4 = r7;
            fr_cmpi(x, r5, r4);
            fr_n(x, 2u);
            if (fr_le(x)) {
                fr_stos(x, g7 + 0x61au, r6);
                fr_n(x, 1u);
                return;
            }
        }
    } else {
        r4 = r7;
        fr_cmpo(x, r5, r4);
        fr_n(x, 2u);
        if (!fr_lt(x)) {
            r4 = 0u - r7;
            fr_cmpo(x, r5, r4);
            fr_n(x, 2u);
            if (fr_le(x)) {
                fr_stos(x, g7 + 0x61au, r6);
                fr_n(x, 1u);
                return;
            }
        }
    }
    r6 = r8 + r4;
    fr_stos(x, g7 + 0x61au, r6);
    fr_n(x, 2u);
}

/* 0x18144 get_my_info, with g7 the fighter and g8 the other. */
static void my_info_18144(fr_ctx *x)
{
    const uint32_t g7 = FR_G(x, 7);
    uint32_t r3 = 0u;
    uint32_t r4 = 0u;
    uint32_t r5 = 0u;
    uint32_t r6 = 0u;
    uint32_t r7 = 0u;
    uint32_t r9 = 0u;
    uint32_t r10 = 0u;
    uint32_t r11 = 0u;
    uint32_t r12 = 0u;
    uint32_t r14 = 0u;
    uint32_t r15 = 0u;

    r14 = fr_ldob(x, g7 + 0xa00u);
    fr_cmpo(x, 4u, r14);
    fr_n(x, 2u);
    if (fr_eq(x)) {
        fr_stob(x, g7 + 0xa00u, 0u);
        r5 = fr_ld(x, g7 + 0x1a4u);
        fr_n(x, 4u);
        if (fr_bit(x, 15u, r5)) {
            r5 &= ~UINT32_C(0x8000);
            r3 = fr_ldob(x, UINT32_C(0x0050a0ba));
            r4 = r3;
            r15 = fr_ld(x, UINT32_C(0x00500068));
            fr_n(x, 5u);
            if (fr_bit(x, 20u, r15)) {
                r4 = r3 << 1;
                fr_n(x, 1u);
            }
            fr_stob(x, ESCAPE_TIMER, r4);
            fr_st(x, g7 + 0x1a4u, r5);
            fr_n(x, 2u);
        }
    }

    r3 = fr_ldos(x, g7 + 0x614u);
    r4 = fr_ldos(x, g7 + 0x624u);
    r5 = r3 | r4;
    r6 = fr_ldos(x, g7 + 0x61cu);
    fr_stos(x, g7 + 0x61cu, r5);
    fr_stos(x, g7 + 0x60eu, r6);
    r4 = fr_ldos(x, g7 + 0x618u);
    fr_stos(x, g7 + 0x628u, r4 & ~r5);
    r4 = fr_ld(x, g7 + 0x1a4u);
    fr_n(x, 11u);
    if (!fr_bit(x, 14u, r4)) {
        fr_n(x, 1u);
        if (!fr_bit(x, 16u, r4)) {
            r11 = fr_ldis(x, g7 + 0x26u);
            fr_n(x, 2u);
            if (!fr_bit(x, 6u, r4)) {
                goto L184ec;
            }
        }
    }

    /* 0x181c0: the ground under the fighter. */
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x1b003636));
    fr_fifo(x, fr_ldob(x, g7 + 4u));
    fr_fifo(x, 12u);
    fr_fifo(x, UINT32_C(0x06800d0d));
    FR_G(x, 0) = UINT32_C(0x0001b79c);
    FR_G(x, 1) = GROUND_RESULT;
    fr_n(x, 12u);
    fr_call(x, UINT32_C(0x00018e08), gyang_18e08);
    r11 = FR_G(x, 0);
    fr_fifo(x, UINT32_C(0x1b003636));
    fr_fifo(x, fr_ldob(x, g7 + 4u));
    fr_fifo(x, 0xb4u);
    fr_fifo(x, UINT32_C(0x06800d0d));
    FR_G(x, 0) = UINT32_C(0x0001b7b4);
    fr_n(x, 10u);
    fr_call(x, UINT32_C(0x00018e00), gyang_18e00);
    FR_G(x, 2) = FR_G(x, 0);
    fr_fifo(x, UINT32_C(0x1b003636));
    fr_fifo(x, fr_ldob(x, g7 + 4u));
    fr_fifo(x, 0x90u);
    fr_fifo(x, UINT32_C(0x06800d0d));
    FR_G(x, 0) = UINT32_C(0x0001b7b4);
    fr_n(x, 10u);
    fr_call(x, UINT32_C(0x00018e00), gyang_18e00);
    FR_G(x, 3) = FR_G(x, 0);
    fr_fifo(x, UINT32_C(0x01000202));
    r3 = fr_ld(x, g7 + 0x1a4u);
    fr_n(x, 5u);
    if (!fr_bit(x, 14u, r3)) {
        fr_n(x, 1u);
        if (!fr_bit(x, 16u, r3)) {
            goto L182c8;
        }
    }
    r4 = fr_ld(x, GROUND_RESULT + 4u);
    r5 = UINT32_C(0x3ecccccd);
    r15 = fr_ld(x, g7 + 0x804u);
    fr_n(x, 4u);
    if (!fr_bit(x, 11u, r15)) {
        r5 |= UINT32_C(0x80000000);
        fr_n(x, 1u);
    }
    fr_cmpr(x, r4, r5);
    fr_n(x, 2u);
    if (fr_le(x)) {
        r3 |= UINT32_C(0x800);
        fr_n(x, 1u);
    } else {
        r3 &= ~UINT32_C(0x800);
        fr_n(x, 2u);
    }
    fr_st(x, g7 + 0x1a4u, r3);
    fr_n(x, 1u);

L182c8:
    {
        uint32_t a[3];
        uint32_t b[3];
        uint32_t p[3];
        uint32_t g0 = 0u;

        load3(x, g7 + 0x2a8u, a);
        load3(x, g7 + 0x284u, b);
        load3(x, g7 + 0x1f4u, p);
        fr_fifo(x, UINT32_C(0x15802b2b));
        fr_fifo(x, a[0]);
        fr_fifo(x, b[0]);
        fr_fifo(x, a[2]);
        fr_fifo(x, b[2]);
        r7 = fr_fifo_read(x);
        fr_st(x, g7 + 0x66cu, r7);
        g0 = 0u;
        FR_G(x, 0) = g0;
        r15 = fr_ld(x, UINT32_C(0x0050a0c4));
        r3 = fr_subr(p[1], a[1]) & ~UINT32_C(0x80000000);
        fr_cmpi(x, r3, r15);
        fr_n(x, 16u);
        if (!fr_gt(x)) {
            g0 |= 1u;
            fr_n(x, 1u);
        }
        r3 = fr_subr(p[1], b[1]) & ~UINT32_C(0x80000000);
        fr_cmpi(x, r3, r15);
        fr_n(x, 3u);
        if (!fr_gt(x)) {
            g0 |= 2u;
            fr_n(x, 1u);
        }
        FR_G(x, 0) = g0;
        fr_cmpo(x, 3u, g0);
        fr_n(x, 1u);
        if (fr_eq(x)) {
            /* 0x18450: both hands on the ground, aim between them. */
            b[0] = fr_addr(a[0], b[0]);
            b[2] = fr_addr(a[2], b[2]);
            b[0] = fr_mulr(UINT32_C(0x3f000000), b[0]);
            b[2] = fr_mulr(UINT32_C(0x3f000000), b[2]);
            fr_n(x, 6u);
            goto L18470;
        }
        fr_cmpo(x, 0u, g0);
        fr_n(x, 1u);
        if (!fr_eq(x)) {
            r3 = fr_ld(x, g7 + 0x1a4u);
            fr_n(x, 2u);
            if (fr_bit(x, 14u, r3) ||
                (fr_n(x, 1u), fr_bit(x, 16u, r3))) {
                fr_cmpo(x, 2u, g0);
                fr_n(x, 1u);
                if (!fr_eq(x)) {
                    b[0] = a[0];
                    b[1] = a[1];
                    b[2] = a[2];
                    fr_n(x, 2u);
                }
                goto L18470;
            }
        }
        /* 0x18344 */
        r15 = fr_ld(x, UINT32_C(0x0050a0cc));
        r3 = fr_subr(a[1], b[1]) & ~UINT32_C(0x80000000);
        fr_st(x, g7 + 0x670u, r3);
        fr_cmpi(x, r3, r15);
        fr_n(x, 5u);
        if (!fr_lt(x)) {
            r15 = fr_ld(x, UINT32_C(0x0050a0c0));
            fr_cmpi(x, r7, r15);
            fr_n(x, 2u);
            if (fr_gt(x)) {
                fr_stob(x, g7 + 0x60du, 0u);
                fr_cmpr(x, a[1], b[1]);
                fr_n(x, 4u);
                if (!fr_gt(x)) {
                    r11 = fifo_angle4(x, a[2], b[2], b[0], a[0]);
                } else {
                    r11 = fifo_angle4(x, b[2], a[2], a[0], b[0]);
                }
                fr_n(x, 8u);
                goto L184ec;
            }
        }
        fr_stob(x, g7 + 0x60du, 1u);
        fr_n(x, 3u);
        /* 0x1843c */
        r3 = FR_G(x, 3) - FR_G(x, 2);
        r3 = (uint32_t)((int32_t)(r3 << 16) >> 17);
        r11 = FR_G(x, 2) + r3;
        fr_n(x, 5u);
        goto L184ec;

L18470:
        r7 = fifo_angle4(x, p[2], b[2], b[0], p[0]);
        fr_stob(x, g7 + 0x60du, 2u);
        r11 = 0u;
        r3 = fr_ld(x, GROUND_RESULT + 4u);
        (void)fr_bit(x, 31u, r3);
        r11 = alterbit(x, 15u, r11);
        load3(x, GROUND_RESULT + 0xcu, a);
        b[0] = fr_subr(p[0], b[0]);
        a[0] = fr_mulr(a[0], b[0]);
        b[2] = fr_subr(p[2], b[2]);
        a[2] = fr_mulr(a[2], b[2]);
        a[0] = fr_addr(a[0], a[2]);
        fr_n(x, 20u);
        if (!fr_bit(x, 31u, a[0])) {
            r11 ^= UINT32_C(0x8000);
            fr_n(x, 1u);
        }
        r3 = fr_ld(x, g7 + 0x1a4u);
        fr_n(x, 2u);
        if (fr_bit(x, 14u, r3) || (fr_n(x, 1u), fr_bit(x, 16u, r3))) {
            (void)fr_bit(x, 15u, r11);
            r3 = alterbit(x, 11u, r3);
            fr_st(x, g7 + 0x1a4u, r3);
            fr_n(x, 3u);
        }
        r11 += r7;
        fr_n(x, 1u);
    }

L184ec:
    fr_stos(x, g7 + 0x616u, r11);
    r3 = fr_ld(x, g7 + 0x1a4u);
    r4 = fr_ld(x, g7);
    r3 = (r3 >> 15) ^ r4;
    (void)fr_bit(x, 6u, r3);
    fr_st(x, g7, alterbit(x, 10u, r4));
    {
        uint32_t r5p = g7 + 0x1f8u;

        r4 = fr_ld(x, r5p);
        r6 = 15u;
        fr_n(x, 11u);
        for (;;) {
            r5p += 12u;
            r3 = fr_ld(x, r5p);
            fr_cmpr(x, r4, r3);
            fr_n(x, 4u);
            if (!fr_le(x)) {
                r4 = r3;
                fr_n(x, 1u);
            }
            fr_cmpo(x, 1u, r6);
            r6 -= 1u;
            fr_n(x, 2u);
            if (!fr_lt(x)) {
                break;
            }
        }
    }
    fr_st(x, g7 + 0x674u, r4);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00017b68), speed_control_17b68);
    FR_G(x, 0) = fr_ldis(x, g7 + 0x5b4u);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00018d44), stage_limit_18d44);
    fr_st(x, g7 + 0x5f8u, FR_G(x, 1));
    FR_G(x, 0) ^= UINT32_C(0x8000);
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00018d44), stage_limit_18d44);
    fr_st(x, g7 + 0x5fcu, FR_G(x, 1));
    r7 = fr_ld(x, UINT32_C(0x0050a00c));
    r4 = fr_ld(x, g7 + 0x1f4u) & ~UINT32_C(0x80000000);
    r6 = fr_ld(x, g7 + 0x1fcu) & ~UINT32_C(0x80000000);
    fr_cmpi(x, r4, r6);
    fr_n(x, 7u);
    if (!fr_ge(x)) {
        r4 = r6;
        fr_n(x, 1u);
    }
    fr_st(x, g7 + 0x678u, fr_subr(r4, r7));
    FR_G(x, 0) = fr_ld(x, g7 + 0x81cu);
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00018c64), land_time_18c64);
    fr_stos(x, g7 + 0x5bcu, FR_G(x, 1));
    {
        const uint32_t other = fr_ld(x, UINT32_C(0x00500814));
        const uint32_t r13 = fr_ldis(x, other + 0x26u);
        const uint32_t r14l = fr_ldis(x, g7 + 0x5b4u);

        r4 = r14l - r13;
        r5 = fr_ld(x, g7);
        r12 = r4 ^ UINT32_C(0x8000);
        (void)fr_bit(x, 15u, r12);
        fr_st(x, g7, alterbit(x, 1u, r5));
    }
    r11 = 0u;
    r7 = fr_ld(x, g7 + 0x1a4u);
    r9 = fr_ldob(x, g7 + 0x821u);
    r10 = fr_ldos(x, g7 + 0x828u);
    fr_n(x, 15u);
    if (fr_bit(x, 8u, r7)) {
        /* 0x185c4: ld 0x185d0[r9 * 4]; bx. */
        fr_n(x, 2u);
        switch (r9) {
        case 0u:
            r11 |= 4u;
            fr_n(x, 1u);
            /* fall through */
        case 1u:
        case 3u:
        case 4u:
            fr_n(x, 1u);
            if (!fr_bit(x, 9u, r10)) {
                r11 |= 1u;
                fr_n(x, 2u);
            }
            break;
        case 2u:
        case 5u:
        case 6u:
            r11 |= 8u;
            fr_n(x, 2u);
            if (!fr_bit(x, 9u, r10)) {
                r11 |= 2u;
                fr_n(x, 1u);
            }
            break;
        default:
            fr_unsupported(x);
            return;
        }
        fr_cmpo(x, 0u, r11);
        fr_n(x, 1u);
        if (fr_eq(x)) {
            r11 |= UINT32_C(0x8000);
            fr_n(x, 1u);
        }
    }
    fr_st(x, g7 + 0x6b4u, r11);
    r15 = fr_ld(x, RUNTIME_FLAGS);
    fr_n(x, 3u);
    if (fr_bit(x, 5u, r15)) {
        return;
    }
    r5 = 30u;
    r4 = fr_ld(x, g7 + 0x1a4u);
    fr_n(x, 3u);
    if (fr_bit(x, 29u, r4)) {
        fr_n(x, 1u);
        if (fr_bit(x, 11u, r4)) {
            fr_stos(x, g7 + 0x6dau, r5);
            fr_n(x, 1u);
            return;
        }
    }
    r5 = fr_ldos(x, g7 + 0x6dau);
    fr_cmpo(x, 0u, r5);
    fr_n(x, 2u);
    if (fr_eq(x)) {
        return;
    }
    r5 -= 1u;
    fr_stos(x, g7 + 0x6dau, r5);
    fr_n(x, 2u);
}

/* The facing test get_en_info repeats: the fighter's facing at 0x5b4
 * less the opponent angle r11, as a signed short; the caller checks it
 * against +-0x1554. */
static uint32_t facing_delta(fr_ctx *x, uint32_t fighter, uint32_t r11)
{
    return sext16(fr_ldis(x, fighter + 0x5b4u) - r11);
}

/* 0x18644 get_en_info, with g7 the fighter and g8 the opponent. */
static void en_info_18644(fr_ctx *x)
{
    const uint32_t g7 = FR_G(x, 7);
    const uint32_t g8 = FR_G(x, 8);
    uint32_t r3 = 0u;
    uint32_t r4 = 0u;
    uint32_t r5 = 0u;
    uint32_t r6 = 0u;
    uint32_t r7 = 0u;
    uint32_t r8 = 0u;
    uint32_t r9 = 0u;
    uint32_t r10 = 0u;
    uint32_t r11 = 0u;
    uint32_t r12 = 0u;
    uint32_t r13 = 0u;
    uint32_t r14 = 0u;
    uint32_t r15 = 0u;
    const uint32_t width = UINT32_C(0x1554);

    r10 = 0u;
    r7 = fr_ld(x, g7 + 0x1a4u);
    r8 = fr_ld(x, g8 + 0x1a4u);
    fr_fifo(x, UINT32_C(0x15802b2b));
    fr_fifo(x, fr_ld(x, g7 + 0x1f4u));
    fr_fifo(x, fr_ld(x, g8 + 0x1f4u));
    fr_fifo(x, fr_ld(x, g7 + 0x1fcu));
    fr_fifo(x, fr_ld(x, g8 + 0x1fcu));
    r9 = fr_fifo_read(x);
    fr_st(x, g7 + 0x5f4u, r9);
    r11 = fifo_angle4(x, fr_ld(x, g7 + 0x1fcu), fr_ld(x, g8 + 0x1fcu),
                      fr_ld(x, g8 + 0x1f4u), fr_ld(x, g7 + 0x1f4u));
    r3 = UINT32_C(0x3ecccccd);
    fr_cmpi(x, r9, r3);
    fr_n(x, 28u);
    if (fr_gt(x)) {
        goto L18728;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 4u, r7)) {
        r4 = fr_ld(x, g7 + 0x2cu);
        r5 = fr_ld(x, g7 + 0x34u);
        fr_cmpo(x, 0u, r4);
        fr_n(x, 3u);
        if (!fr_eq(x)) {
            goto L186e8;
        }
        fr_cmpo(x, 0u, r5);
        fr_n(x, 1u);
        if (!fr_eq(x)) {
            goto L186e8;
        }
    }
    fr_n(x, 1u);
    if (!fr_bit(x, 4u, r8)) {
        goto L18728;
    }
    r4 = fr_ld(x, g7 + 0x2cu);
    r5 = fr_ld(x, g7 + 0x34u);
    fr_cmpo(x, 0u, r4);
    fr_n(x, 3u);
    if (fr_eq(x)) {
        fr_cmpo(x, 0u, r5);
        fr_n(x, 1u);
        if (fr_eq(x)) {
            goto L18728;
        }
    }

L186e8:
    /* Moving: use the angle of the motion when it is within a quarter
     * turn of the angle to the opponent, else its opposite. */
    r3 = fifo_angle4(x, 0u, r5, r4, 0u);
    r4 = r3 - r11 + UINT32_C(0x4000);
    fr_n(x, 12u);
    if (fr_bit(x, 15u, r4)) {
        r3 ^= UINT32_C(0x8000);
        fr_n(x, 1u);
    }
    r11 = r3;
    fr_n(x, 2u);
    goto L18734;

L18728:
    r3 = fr_ld(x, UINT32_C(0x0050a028));
    fr_cmpi(x, r9, r3);
    fr_n(x, 2u);
    if (fr_le(x)) {
        goto L18738;
    }

L18734:
    fr_stos(x, g7 + 0x5b6u, r11);
    fr_n(x, 1u);

L18738:
    r6 = fr_ldis(x, g7 + 0x5b4u);
    r4 = r11 - r6 + UINT32_C(0x4000);
    fr_n(x, 5u);
    if (fr_bit(x, 15u, r4)) {
        r10 |= 1u;
        fr_n(x, 1u);
    }
    r6 = fr_ldis(x, g8 + 0x5b4u);
    r4 = r11 - r6 + UINT32_C(0x4000);
    fr_n(x, 5u);
    if (!fr_bit(x, 15u, r4)) {
        r10 |= 2u;
        fr_n(x, 1u);
    }

    /* 0x18768: the guard and counter checks while no escape is timing. */
    r14 = fr_ldob(x, ESCAPE_TIMER);
    fr_cmpo(x, 0u, r14);
    fr_n(x, 2u);
    if (!fr_eq(x)) {
        goto L18890;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 4u, r7)) {
        goto L18890;
    }
    r3 = UINT32_C(0x0401c010) & r8;
    fr_cmpo(x, 0u, r3);
    fr_n(x, 3u);
    if (!fr_eq(x)) {
        goto L18890;
    }
    r3 = facing_delta(x, g7, r11);
    angle_window(x, r3, width);
    r4 = width;
    fr_n(x, 9u);
    if (!fr_eq(x)) {
        goto L18890;
    }
    r3 = facing_delta(x, g8, r11);
    angle_window(x, r3, r4);
    fr_n(x, 8u);
    if (fr_eq(x)) {
        goto L18858;
    }
    r3 = sext16(r3 ^ UINT32_C(0x8000));
    angle_window(x, r3, r4);
    fr_n(x, 7u);
    if (!fr_eq(x)) {
        goto L18890;
    }
    /* 0x187ec: the opponent faces away. */
    r4 = 0u;
    fr_n(x, 2u);
    if (fr_bit(x, 1u, r8)) {
        r15 = fr_ld(x, g8 + 0x844u);
        fr_n(x, 2u);
        if (fr_bit(x, 27u, r15)) {
            goto L18828;
        }
    }
    r3 = UINT32_C(0x10002604) & r8;
    fr_cmpo(x, 0u, r3);
    fr_n(x, 3u);
    if (fr_eq(x)) {
        goto L18890;
    }
    r15 = fr_ld(x, g8);
    fr_n(x, 2u);
    if (fr_bit(x, 8u, r15)) {
        goto L18840;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 25u, r8)) {
        goto L18840;
    }
    r3 = fr_ld(x, g7 + 0x62cu);
    r4 = fr_ld(x, g7 + 0x5f4u);
    fr_cmpr(x, r4, r3);
    fr_n(x, 4u);
    if (fr_gt(x)) {
        goto L1882c;
    }

L18828:
    r10 |= UINT32_C(0x100);
    fr_n(x, 1u);

L1882c:
    r3 = fr_ld(x, g7 + 0x668u);
    fr_cmpr(x, r4, r3);
    fr_n(x, 3u);
    if (fr_gt(x)) {
        goto L18890;
    }
    r10 |= UINT32_C(0x1000);
    fr_n(x, 2u);
    goto L18890;

L18840:
    r3 = fr_ld(x, g7 + 0x630u);
    r4 = fr_ld(x, g7 + 0x5f4u);
    fr_cmpr(x, r4, r3);
    fr_n(x, 4u);
    if (fr_gt(x)) {
        goto L18890;
    }
    r10 |= UINT32_C(0x200);
    fr_n(x, 2u);
    goto L18890;

L18858:
    /* The opponent faces this fighter. */
    r3 = UINT32_C(0x10002604) & r8;
    fr_cmpo(x, 0u, r3);
    fr_n(x, 3u);
    if (fr_eq(x)) {
        goto L18890;
    }
    r3 = fr_ld(x, g7 + 0x634u);
    r4 = fr_ld(x, g7 + 0x5f4u);
    fr_cmpr(x, r4, r3);
    fr_n(x, 4u);
    if (fr_gt(x)) {
        goto L18890;
    }
    r15 = fr_ld(x, g8);
    fr_n(x, 2u);
    if (!fr_bit(x, 8u, r15)) {
        fr_n(x, 1u);
        if (!fr_bit(x, 25u, r8)) {
            r10 |= UINT32_C(0x400);
            fr_n(x, 2u);
            goto L18890;
        }
    }
    r10 |= UINT32_C(0x2000);
    fr_n(x, 1u);

L18890:
    r15 = fr_ldob(x, fr_ld(x, UINT32_C(0x0050016c)) + 0x3351u);
    fr_n(x, 3u);
    if (fr_bit(x, 6u, r15)) {
        r15 = fr_ld(x, g8);
        fr_n(x, 2u);
        if (fr_bit(x, 29u, r15)) {
            goto L188c8;
        }
    }
    fr_n(x, 1u);
    if (fr_bit(x, 15u, r8)) {
        goto L188cc;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 8u, r8)) {
        goto L188cc;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 16u, r8)) {
        goto L188c8;
    }
    fr_n(x, 1u);
    if (!fr_bit(x, 14u, r8)) {
        goto L188cc;
    }
    fr_n(x, 1u);
    if (!fr_bit(x, 4u, r8)) {
        goto L188c8;
    }
    r14 = fr_ldos(x, g7 + 0x5bcu);
    fr_cmpo(x, 0u, r14);
    fr_n(x, 2u);
    if (!fr_eq(x)) {
        goto L188cc;
    }

L188c8:
    r10 |= UINT32_C(0x800);
    fr_n(x, 1u);

L188cc:
    fr_n(x, 1u);
    if (!fr_bit(x, 8u, r8)) {
        goto L18978;
    }
    fr_n(x, 1u);
    if (!fr_bit(x, 1u, r8)) {
        goto L18978;
    }
    r14 = fr_ldob(x, g8 + 0x19fu);
    fr_cmpo(x, 24u, r14);
    fr_n(x, 2u);
    if (fr_eq(x)) {
        goto L18978;
    }
    r3 = facing_delta(x, g7, r11);
    r4 = width;
    angle_window(x, r3, r4);
    fr_n(x, 9u);
    if (!fr_eq(x)) {
        goto L18978;
    }
    r3 = sext16(facing_delta(x, g8, r11) ^ UINT32_C(0x8000));
    angle_window(x, r3, r4);
    fr_n(x, 9u);
    if (!fr_eq(x)) {
        goto L18978;
    }
    /* 0x18928: the moves the distance allows. */
    r5 = UINT32_C(0x03ff8000);
    r3 = UINT32_C(0x40000000);
    fr_cmpi(x, r9, r3);
    fr_n(x, 3u);
    if (!fr_le(x)) {
        r5 &= ~(UINT32_C(3) << 22u);
        fr_n(x, 2u);
    }
    r3 = UINT32_C(0x3fe66666);
    fr_cmpi(x, r9, r3);
    fr_n(x, 2u);
    if (!fr_le(x)) {
        r5 &= ~(UINT32_C(0xb) << 18u);
        fr_n(x, 3u);
    }
    r3 = UINT32_C(0x3fcccccd);
    fr_cmpi(x, r9, r3);
    fr_n(x, 2u);
    if (!fr_le(x)) {
        r5 &= ~(UINT32_C(1) << 20u);
        fr_n(x, 1u);
    }
    r3 = fr_ld(x, g8 + 0x844u) & r5;
    r10 |= r3;
    fr_n(x, 3u);

L18978:
    r13 = UINT32_C(0x3c000000);
    r14 = fr_ld(x, g8 + 0x844u);
    r3 = r13 & r14;
    fr_cmpo(x, 0u, r3);
    fr_n(x, 4u);
    if (!fr_eq(x)) {
        r13 = fr_ldos(x, g8 + 0x84eu);
        r14 = fr_ldos(x, g8 + 0x1aau);
        fr_cmpo(x, r13, r14);
        fr_n(x, 3u);
        if (!fr_lt(x)) {
            r10 |= r3;
            fr_n(x, 1u);
        }
    }
    r13 = UINT32_C(0xc0000000);
    r14 = fr_ld(x, g8 + 0x844u);
    r10 |= r13 & r14;
    r3 = (r10 >> 5) ^ fr_ld(x, g7);
    (void)fr_bit(x, 10u, r3);
    r10 = alterbit(x, 3u, r10);
    fr_n(x, 11u);
    if (!fr_bit(x, 14u, r8)) {
        r3 = fr_ld(x, g7 + 0x5b8u) | fr_ld(x, g8 + 0x5b8u);
        fr_n(x, 4u);
        if (fr_bit(x, 1u, r3)) {
            goto L18a00;
        }
    }
    r3 = fr_ld(x, UINT32_C(0x0001b7ec));
    r15 = fr_ldob(x, fr_ld(x, UINT32_C(0x0050016c)) + 0x3351u);
    fr_n(x, 4u);
    if (fr_bit(x, 6u, r15)) {
        r3 = fr_ld(x, UINT32_C(0x0001b7f0));
        fr_n(x, 1u);
    }
    r13 = fr_ld(x, g7 + 0x5f4u);
    fr_cmpi(x, r13, r3);
    fr_n(x, 2u);
    if (fr_lt(x)) {
        goto L18a04;
    }

L18a00:
    r10 |= 4u;
    fr_n(x, 1u);

L18a04:
    r12 = ((fr_ld(x, g7) ^ fr_ld(x, g8)) << 15) ^ r7 ^ r8;
    fr_n(x, 7u);
    if (fr_bit(x, 21u, r12)) {
        r10 |= UINT32_C(0x10);
        fr_n(x, 1u);
    }
    fr_st(x, g7 + 0x5b8u, r10);
    r14 = fr_ldob(x, g8 + 0x19fu);
    fr_cmpo(x, 22u, r14);
    fr_n(x, 3u);
    if (!fr_eq(x)) {
        return;
    }
    r3 = fr_ldos(x, g7 + 0x1aau);
    r4 = fr_ldos(x, g7 + 0x80au) - 1u;
    fr_cmpo(x, r3, r4);
    fr_n(x, 4u);
    if (!fr_eq(x)) {
        return;
    }
    r3 = UINT32_C(0x3fb33333);
    fr_cmpi(x, r9, r3);
    fr_n(x, 2u);
    if (fr_gt(x)) {
        return;
    }
    fr_call(x, UINT32_C(0x00018bd4), escape_18bd4);
}

/* 0x1645c get_game_info. */
void fr_game_info_task_1645c(fr_ctx *x)
{
    uint32_t r3 = 0u;
    uint32_t r7 = 0u;
    uint32_t r8 = 0u;
    uint32_t r15 = 0u;

    FR_G(x, 7) = fr_ld(x, FIGHTER0);
    FR_G(x, 8) = fr_ld(x, FIGHTER1);
    r7 = fr_ld(x, FR_G(x, 7));
    r8 = fr_ld(x, FR_G(x, 8));
    fr_n(x, 5u);
    if (fr_bit(x, 31u, r7)) {
        fr_call(x, UINT32_C(0x00018144), my_info_18144);
    }
    FR_G(x, 7) = fr_ld(x, FIGHTER1);
    FR_G(x, 8) = fr_ld(x, FIGHTER0);
    fr_n(x, 3u);
    if (fr_bit(x, 31u, r8)) {
        fr_call(x, UINT32_C(0x00018144), my_info_18144);
    }
    r3 = r7 & r8;
    fr_n(x, 2u);
    if (fr_bit(x, 31u, r3)) {
        FR_G(x, 7) = fr_ld(x, FIGHTER0);
        FR_G(x, 8) = fr_ld(x, FIGHTER1);
        fr_n(x, 2u);
        fr_call(x, UINT32_C(0x00018644), en_info_18644);
        FR_G(x, 7) = fr_ld(x, FIGHTER1);
        FR_G(x, 8) = fr_ld(x, FIGHTER0);
        fr_n(x, 2u);
        fr_call(x, UINT32_C(0x00018644), en_info_18644);
    }
    r15 = fr_ld(x, RUNTIME_FLAGS);
    fr_n(x, 2u);
    if (fr_bit(x, 5u, r15)) {
        return;
    }
    fr_stob(x, FR_G(x, 7) + 0x1200u, 0u);
    fr_stob(x, FR_G(x, 8) + 0x1200u, 0u);
    r3 = fr_ldob(x, ESCAPE_TIMER);
    fr_cmpo(x, 0u, r3);
    fr_n(x, 6u);
    if (fr_eq(x)) {
        return;
    }
    fr_stob(x, ESCAPE_TIMER, r3 - 1u);
    fr_n(x, 2u);
}

/* The jump table at 0x185d0 covers index bytes 0..6; get_my_info reads
 * it when bit 8 of the fighter's 0x1a4 word is set. Nothing before the
 * read changes either, so this check stands for the whole run. */
int fr_game_info_task_supported(fr_ctx *x)
{
    uint32_t side = 0u;

    if (x->cpu->ip != INFO_ENTRY || x->cpu->local_frame_depth == 0u) {
        return 0;
    }
    for (side = 0u; side < 2u; ++side) {
        const uint32_t fighter = fr_ld(x, side == 0u ? FIGHTER0 : FIGHTER1);
        const uint32_t word = fr_ld(x, fighter);
        const uint32_t flags = fr_ld(x, fighter + 0x1a4u);

        if ((word & UINT32_C(0x80000000)) != 0u &&
            (flags & UINT32_C(0x100)) != 0u &&
            fr_ldob(x, fighter + 0x821u) > 6u) {
            return 0;
        }
    }
    return x->status == VF2_OK;
}

vf2_status fr_game_info_task_run(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x;

    x.m = m;
    x.cpu = cpu;
    x.status = VF2_OK;
    if (!fr_game_info_task_supported(&x)) {
        return VF2_ERROR_UNSUPPORTED;
    }
    return fr_run_entered(m, cpu, fr_game_info_task_1645c);
}
