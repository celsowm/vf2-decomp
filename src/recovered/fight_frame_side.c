/* The two per-side fighter tasks that the fight start (round phase 8,
 * 0xdf60) points descriptors 0x500844 and 0x500848 at.
 *
 * 0x3d06c (side 1, g7 = fighter 0x500804) and 0x3d0e4 (side 2, g7 =
 * fighter 0x500808) run once: they mark the task block (g13 +0xb4 the
 * side index, +0xb5 the side bit), clear the fighter's 0x1200 input
 * byte, move the descriptor on to the per-frame body (0x3d3e0 or
 * 0x3d44c) and call 0x3d15c with the opponent in g8. 0x3d15c clears the
 * block's state, sets its flag word (+0x40 bit 0, bit 11 when 0x500068
 * bit 22 is set) and both fighters' character numbers (0..12) and, via
 * 0x3d228, loads the character's parameter row from the 0x3bd54 table
 * unless the side's 0x50a0b8/9 control byte has bit 1 set. */
#include "fight_frame_internal.h"

#define SIDE1_ENTRY UINT32_C(0x0003d06c)
#define SIDE2_ENTRY UINT32_C(0x0003d0e4)
#define SIDE1_BODY UINT32_C(0x0003d3e0)
#define SIDE2_BODY UINT32_C(0x0003d44c)
#define SIDE_PARAMS UINT32_C(0x0003bd54)
#define SIDE_LEVELS UINT32_C(0x0004356c)

/* 0x3d228: copy the character's parameter row into the block. */
static void side_params_3d228(fr_ctx *x)
{
    const uint32_t block = FR_G(x, 13);
    const uint32_t side = fr_ldob(x, block + 0xb5u);
    uint32_t control = 0u;
    uint32_t row = 0u;
    uint32_t mode = 1u;
    uint32_t i = 0u;

    fr_n(x, 2u);
    if (fr_bit(x, 0u, side)) {
        control = fr_ldob(x, UINT32_C(0x0050a0b8));
        fr_n(x, 2u);
        if (fr_bit(x, 1u, control)) {
            return;
        }
        fr_n(x, 1u);
    } else {
        control = fr_ldob(x, UINT32_C(0x0050a0b9));
        fr_n(x, 2u);
        if (fr_bit(x, 1u, control)) {
            return;
        }
    }
    row = (fr_ldob(x, block + 0xafu) & 15u) << 7u;
    fr_n(x, 6u);
    if (fr_bit(x, 11u, fr_ld(x, block + 0x40u))) {
        mode = 3u;
        fr_n(x, 1u);
    }
    row = SIDE_PARAMS + row + ((mode & 3u) << 5u);
    fr_n(x, 4u);
    fr_st(x, block + 0x44u, fr_ld(x, row));
    fr_stos(x, block + 0x4cu, fr_ldos(x, row + 0x08u));
    fr_stos(x, block + 0x4eu, fr_ldos(x, row + 0x0au));
    for (i = 0u; i < 11u; ++i) {
        fr_stob(x, block + 0x50u + i, fr_ldob(x, row + 0x0cu + i));
    }
    for (i = 0u; i < 11u; ++i) {
        fr_stob(x, block + 0x5cu + i, fr_ldob(x, block + 0x50u + i));
    }
    fr_n(x, 50u);
    fr_stob(x, block + 0xa5u,
            fr_ldob(x, SIDE_LEVELS + (fr_ldob(x, block + 0xafu) & 15u)));
    fr_n(x, 4u);
}

/* Character number of fighter f's +0x1b0 byte, folded to 0..12. */
static uint32_t side_character(fr_ctx *x, uint32_t fighter)
{
    uint32_t value = fr_ldob(x, fighter + 0x1b0u);

    fr_n(x, 3u);
    fr_cmpi(x, value, 13u);
    if ((int32_t)value >= 13) {
        value -= 13u;
        fr_n(x, 1u);
    }
    fr_n(x, 2u);
    return value & 15u;
}

/* 0x3d15c: reset the block and take both fighters' characters. */
static void side_reset_3d15c(fr_ctx *x)
{
    static const uint8_t halves[] = {
        0x92u, 0x9cu, 0x94u, 0x96u, 0x98u, 0x9au, 0x70u,
        0x82u, 0x84u, 0x86u, 0x88u, 0x8au, 0x8cu, 0x8eu
    };
    static const uint8_t bytes[] = {
        0xa2u, 0xaau, 0x9eu, 0x9fu, 0xa0u, 0xa1u, 0xabu,
        0xacu, 0xa7u, 0xa8u, 0xaeu, 0xa3u, 0xa4u
    };
    const uint32_t block = FR_G(x, 13);
    uint32_t flags = 0u;
    size_t i = 0u;

    fr_st(x, block + 0x68u, 0u);
    fr_st(x, block + 0x6cu, 0u);
    for (i = 0u; i < sizeof(halves); ++i) {
        fr_stos(x, block + halves[i], 0u);
    }
    for (i = 0u; i < sizeof(bytes); ++i) {
        fr_stob(x, block + bytes[i], 0u);
    }
    fr_n(x, 30u + 3u);
    if (fr_bit(x, 22u, fr_ld(x, UINT32_C(0x00500068)))) {
        flags |= UINT32_C(1) << 11u;
        fr_n(x, 1u);
    }
    fr_st(x, block + 0x40u, flags | 1u);
    fr_n(x, 2u);
    fr_stob(x, block + 0xafu, side_character(x, FR_G(x, 7)));
    fr_stob(x, block + 0xb0u, side_character(x, FR_G(x, 8)));
    fr_call(x, UINT32_C(0x0003d228), side_params_3d228);
}

static void side_entry(fr_ctx *x, uint32_t own, uint32_t other,
                       uint32_t index, uint32_t body, uint32_t bit)
{
    const uint32_t block = FR_G(x, 13);
    uint32_t sp = 0u;

    fr_stob(x, block + 0xb4u, index);
    fr_stob(x, fr_ld(x, own) + 0x1200u, 0u);
    fr_st(x, block + 0x0cu, body);
    fr_stob(x, block + 0xb5u, bit);
    sp = x->cpu->registers[1] + 4u;
    fr_st(x, sp - 4u, FR_G(x, 7));
    sp += 4u;
    fr_st(x, sp - 4u, FR_G(x, 8));
    x->cpu->registers[1] = sp;
    FR_G(x, 7) = fr_ld(x, own);
    FR_G(x, 8) = fr_ld(x, other);
    fr_n(x, 15u);
    fr_call(x, UINT32_C(0x0003d15c), side_reset_3d15c);
    FR_G(x, 7) = fr_ld(x, sp - 4u);
    sp -= 4u;
    FR_G(x, 8) = fr_ld(x, sp - 4u);
    sp -= 4u;
    x->cpu->registers[1] = sp;
    fr_n(x, 4u);
}

/* Human-controlled sides do not run the CPU opponent decision tree.
 * The wrappers differ: side 1 has already exchanged g7/g8 on the
 * stack before checking the control flag, but side 2 has not. */
static int side_uses_ai(fr_ctx *x, uint32_t side)
{
    const uint32_t ctl = fr_ldob(x, UINT32_C(0x0050a0b8) + side);

    if ((ctl & 1u) != 0u) {
        return (ctl & 4u) == 0u;
    }
    return (fr_ld(x, fr_ld(x, UINT32_C(0x0050083c) + 4u * side)) & 8u) == 0u;
}

static void side_skip_ai(fr_ctx *x, uint32_t side)
{
    const uint32_t ctl = fr_ldob(x, UINT32_C(0x0050a0b8) + side);
    const uint32_t sp = x->cpu->registers[1];

    if (side == 0u) {
        fr_st(x, sp, FR_G(x, 7));
        fr_st(x, sp + 4u, FR_G(x, 8));
        FR_G(x, 7) = fr_ld(x, UINT32_C(0x00500804));
        FR_G(x, 8) = fr_ld(x, UINT32_C(0x00500808));
        fr_n(x, 6u);
    }
    x->cpu->registers[4] = ctl;
    fr_n(x, 2u);
    if (fr_bit(x, 0u, ctl)) {
        (void)fr_bit(x, 2u, ctl);
        fr_n(x, 1u);
    } else {
        const uint32_t p = fr_ld(x, UINT32_C(0x0050083c) + 4u * side);
        x->cpu->registers[3] = p;
        x->cpu->registers[15] = fr_ld(x, p);
        (void)fr_bit(x, 3u, x->cpu->registers[15]);
        fr_n(x, 3u);
    }
    if (side == 0u) {
        FR_G(x, 7) = fr_ld(x, sp + 4u);
        FR_G(x, 8) = fr_ld(x, sp);
        fr_n(x, 4u);
    }
}

void fr_side_task(fr_ctx *x)
{
    switch (x->cpu->ip) {
    case SIDE1_ENTRY:
        side_entry(x, UINT32_C(0x00500804), UINT32_C(0x00500808), 0u,
                   SIDE1_BODY, 1u);
        break;
    case SIDE2_ENTRY:
        side_entry(x, UINT32_C(0x00500808), UINT32_C(0x00500804), 1u,
                   SIDE2_BODY, 2u);
        break;
    case SIDE1_BODY:
        side_skip_ai(x, 0u);
        break;
    case SIDE2_BODY:
        side_skip_ai(x, 1u);
        break;
    }
}

int fr_side_task_supported(fr_ctx *x)
{
    switch (x->cpu->ip) {
    case SIDE1_ENTRY:
    case SIDE2_ENTRY:
        return 1;
    case SIDE1_BODY:
    case SIDE2_BODY:
        return !side_uses_ai(x, x->cpu->ip == SIDE1_BODY ? 0u : 1u) &&
               x->status == VF2_OK;
    default:
        return 0;
    }
}

vf2_status fr_side_task_run(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx check = {m, cpu, VF2_OK};

    if (!fr_side_task_supported(&check)) return VF2_ERROR_UNSUPPORTED;
    return fr_run_entered(m, cpu, fr_side_task);
}
