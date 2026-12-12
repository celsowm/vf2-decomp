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

/* Stage 2's CPU opponent takes the side-2 wrapper and the normal
 * in-fight decision route. Enter its observation procedure with the same
 * saved fighter pointers, counters and scratch frame as the game. */
static int side2_ai_observation_supported(fr_ctx *x)
{
    const uint32_t mode = fr_ld(x, 0x0050002cu);
    const uint32_t round = fr_ld(x, 0x00500034u);

    return x->cpu->ip == SIDE2_BODY &&
           x->cpu->local_frame_depth != 0u &&
           fr_ldob(x, 0x00500054u) == 2u &&
           fr_ldob(x, 0x00500030u) == 9u &&
           (fr_ld(x, 0x00508000u) & 0x20u) == 0u &&
           (mode & 0xcu) == 0u && (mode & 0x300u) != 0u &&
           (round & 0x300u) != 0u && x->status == VF2_OK;
}

static vf2_status side2_ai_enter_observation(fr_ctx *x)
{
    uint32_t *r = x->cpu->registers;
    const uint32_t side = FR_G(x, 13);
    const uint32_t sp = r[1];
    vf2_status status;

    r[4] = fr_ldob(x, 0x0050a0b9u);
    fr_n(x, 2u);
    if (fr_bit(x, 0u, r[4])) {
        (void)fr_bit(x, 2u, r[4]);
        fr_n(x, 2u);
    } else {
        r[3] = fr_ld(x, 0x00500840u);
        r[15] = fr_ld(x, r[3]);
        (void)fr_bit(x, 3u, r[15]);
        fr_n(x, 3u);
    }
    fr_st(x, sp, FR_G(x, 7));
    fr_st(x, sp + 4u, FR_G(x, 8));
    r[1] = sp + 8u;
    FR_G(x, 7) = fr_ld(x, 0x00500808u);
    FR_G(x, 8) = fr_ld(x, 0x00500804u);
    fr_n(x, 7u);
    if (x->status != VF2_OK) return x->status;
    status = vf2_i960_cpu_enter_procedure(x->cpu, 0x3d4b8u, 0x3d49cu);
    if (status != VF2_OK) return status;

    r[15] = fr_ld(x, 0x00508000u);
    (void)fr_bit(x, 5u, r[15]);
    fr_stos(x, side + 0x80u, fr_ldos(x, side + 0x80u) + 1u);
    fr_stos(x, side + 0x86u, fr_ldos(x, side + 0x86u) + 1u);
    r[15] = 0u;
    fr_stob(x, FR_G(x, 7) + 0x1200u, 0u);
    r[3] = fr_ld(x, 0x0050002cu);
    r[5] = r[3] & 0xcu;
    fr_cmpo(x, 0u, r[5]);
    r[3] &= 0x300u;
    fr_cmpo(x, 0u, r[3]);
    r[4] = 0x300u;
    r[3] = fr_ld(x, 0x00500034u) & r[4];
    fr_cmpo(x, 0u, r[3]);
    fr_n(x, 22u);
    if (x->status != VF2_OK) return x->status;
    return vf2_i960_cpu_enter_procedure(x->cpu, 0x3d678u, 0x3d52cu);
}

/* Halfword observations decay while the triggering action is absent. */
static void side_tick_half(fr_ctx *x, unsigned reg, uint32_t addr, int sign)
{
    uint32_t value = sign ? fr_ldis(x, addr) : fr_ldos(x, addr);

    if (sign) fr_cmpi(x, 0u, value);
    else fr_cmpo(x, 0u, value);
    fr_n(x, 2u);
    if (value != 0u) {
        --value;
        fr_stos(x, addr, value);
        fr_n(x, 2u);
    }
    x->cpu->registers[reg] = value;
}

static int side_observation_uses_counters(fr_ctx *x)
{
    uint32_t *r = x->cpu->registers;
    int side_one;

    r[4] = fr_ldob(x, FR_G(x, 13) + 0xb5u);
    side_one = fr_bit(x, 0u, r[4]);
    r[3] = fr_ldob(x, side_one ? 0x0050a0b8u : 0x0050a0b9u);
    fr_n(x, 4u);
    if (fr_bit(x, 1u, r[3])) return 0;
    if (side_one) fr_n(x, 1u);
    return 1;
}

static int side_action_bit(fr_ctx *x, uint32_t fighter, unsigned bit)
{
    x->cpu->registers[15] = fr_ld(x, fighter + 0x1a4u);
    fr_n(x, 2u);
    return fr_bit(x, bit, x->cpu->registers[15]);
}

static void side_add_action_counter(fr_ctx *x, uint32_t addr, int reset)
{
    if (reset) {
        x->cpu->registers[15] = 0u;
        fr_stos(x, addr, 0u);
        fr_n(x, 2u);
    } else {
        x->cpu->registers[3] = fr_ldos(x, addr) + 1u;
        fr_stos(x, addr, x->cpu->registers[3]);
        fr_n(x, 4u);
    }
}

/* 0x3d678: capture relative health and advance the attack, stun and
 * recovery counters. Leave the next decision block at 0x3da3c. */
static vf2_status side2_ai_track_observations(fr_ctx *x)
{
    uint32_t *r = x->cpu->registers;
    const uint32_t cpu = FR_G(x, 7), opponent = FR_G(x, 8);
    const uint32_t side = FR_G(x, 13);
    unsigned index;

    if (x->cpu->local_frame_depth < 2u ||
        x->cpu->local_frames[x->cpu->local_frame_depth - 1u].registers[2] != 0x3d52cu ||
        fr_ldob(x, 0x00500054u) != 2u || fr_ldob(x, 0x00500030u) != 9u ||
        (fr_ld(x, side + 0x40u) & 0x800u) != 0u ||
        x->status != VF2_OK) return VF2_ERROR_UNSUPPORTED;

    r[3] = fr_ldos(x, cpu + 0x1acu);
    r[4] = fr_ldos(x, opponent + 0x1acu);
    r[5] = r[3] - r[4];
    fr_stos(x, side + 0x72u, r[5]);
    fr_n(x, 4u);
    for (index = 0u; index < 11u; ++index) {
        r[15] = fr_ldib(x, side + 0x50u + index);
        fr_stob(x, side + 0x5cu + index, r[15]);
        fr_n(x, 2u);
    }
    side_tick_half(x, 3u, side + 0x90u, 1);
    if (side_action_bit(x, cpu, 18u)) {
        r[15] = fr_ldis(x, side + 0x4cu);
        fr_stos(x, side + 0x82u, r[15]);
        fr_n(x, 3u);
    } else if (side_action_bit(x, opponent, 18u)) {
        r[15] = 0u;
        fr_stos(x, side + 0x82u, 0u);
        fr_n(x, 3u);
    } else {
        side_tick_half(x, 3u, side + 0x82u, 1);
    }
    r[7] = fr_ldob(x, cpu + 0x821u);
    fr_cmpo(x, 4u, r[7]);
    fr_n(x, 2u);
    if (r[7] == 4u) {
        r[15] = 180u;
        fr_stob(x, side + 0xaeu, r[15]);
        fr_n(x, 3u);
    } else {
        r[3] = fr_ldob(x, side + 0xaeu);
        fr_cmpo(x, 0u, r[3]);
        fr_n(x, 2u);
        if (r[3] != 0u) {
            fr_stob(x, side + 0xaeu, --r[3]);
            fr_n(x, 2u);
        }
    }
    r[7] = fr_ldis(x, side + 0x84u);
    fr_n(x, 1u);
    if (side_action_bit(x, cpu, 19u)) {
        r[15] = 320u;
        fr_stos(x, side + 0x84u, r[15]);
        fr_n(x, 3u);
    } else {
        fr_cmpi(x, 0u, r[7]);
        fr_n(x, 1u);
        if (r[7] != 0u) {
            fr_stos(x, side + 0x84u, --r[7]);
            fr_n(x, 2u);
        }
    }

    if (side_action_bit(x, cpu, 17u)) {
        r[15] = 0u;
        fr_stos(x, side + 0x88u, 0u);
        fr_n(x, 3u);
    } else {
        int accrue = 0;

        r[15] = fr_ld(x, cpu);
        fr_n(x, 2u);
        if (fr_bit(x, 4u, r[15])) {
            accrue = !side_action_bit(x, cpu, 14u) &&
                     !side_action_bit(x, cpu, 16u);
        } else {
            r[3] = fr_ldob(x, side + 0xa3u);
            fr_cmpo(x, 13u, r[3]);
            fr_n(x, 2u);
            accrue = r[3] == 13u;
            if (!accrue) fr_n(x, 1u);
        }
        if (accrue) {
            r[5] = fr_ldos(x, side + 0x88u) + 4u;
            fr_stos(x, side + 0x88u, r[5]);
            fr_n(x, 4u);
        } else {
            side_tick_half(x, 5u, side + 0x88u, 0);
        }
    }
    if (side_observation_uses_counters(x)) {
        const int active = side_action_bit(x, cpu, 14u) ||
                           side_action_bit(x, cpu, 16u);
        if (!active) fr_n(x, 1u);
        side_add_action_counter(x, side + 0x8au, !active);
    }
    if (side_observation_uses_counters(x)) {
        const int active = side_action_bit(x, opponent, 14u) ||
                           side_action_bit(x, opponent, 15u) ||
                           side_action_bit(x, opponent, 16u);
        side_add_action_counter(x, side + 0x8cu, !active);
    }
    if (side_observation_uses_counters(x)) {
        r[15] = fr_ld(x, opponent + 0x804u);
        fr_n(x, 2u);
        if (fr_bit(x, 12u, r[15])) {
            side_add_action_counter(x, side + 0x8eu, 0);
        } else {
            side_tick_half(x, 3u, side + 0x8eu, 0);
        }
    }
    if (!side_action_bit(x, opponent, 14u) &&
        !side_action_bit(x, opponent, 16u) &&
        !side_action_bit(x, opponent, 15u)) {
        r[15] = 0u;
        fr_stob(x, side + 0xa9u, 0u);
        fr_n(x, 2u);
    }

    r[7] = fr_ldob(x, side + 0xa3u);
    r[8] = fr_ldob(x, side + 0xa4u);
    fr_cmpo(x, r[7], r[8]);
    fr_n(x, 3u);
    if (r[7] != r[8]) {
        const uint32_t action = r[7];
        int restart;

        fr_cmpo(x, 20u, action);
        fr_n(x, 1u);
        restart = action == 20u;
        if (!restart) {
            fr_cmpo(x, 16u, action);
            fr_n(x, 1u);
            restart = action == 16u;
        }
        if (!restart) {
            fr_cmpo(x, 5u, action);
            fr_n(x, 1u);
            restart = action == 5u;
        }
        if (restart) {
            static const uint8_t bytes[] = {0x9eu, 0x9fu, 0xa0u, 0xa1u,
                                            0xabu, 0xacu, 0xa2u};
            static const uint8_t halves[] = {0x86u, 0x9cu, 0x92u};

            r[15] = 0u;
            for (index = 0u; index < sizeof(bytes); ++index)
                fr_stob(x, side + bytes[index], 0u);
            for (index = 0u; index < sizeof(halves); ++index)
                fr_stos(x, side + halves[index], 0u);
            r[3] = fr_ld(x, side + 0x40u) | 1u;
            fr_st(x, side + 0x40u, r[3]);
            fr_n(x, 23u);
            FR_G(x, 9) = 0x01000392u;
            FR_G(x, 0) = 3u;
            FR_G(x, 1) = 1u;
            x->cpu->ip = 0x3d960u;
            fr_n(x, 3u);
            fr_call(x, 0x8ef0u, fr_fill_text_8ef0);
            FR_G(x, 9) = 0x010003e4u;
            FR_G(x, 0) = 3u;
            FR_G(x, 1) = 1u;
            x->cpu->ip = 0x3d974u;
            fr_n(x, 3u);
            fr_call(x, 0x8ef0u, fr_fill_text_8ef0);
        }
        r[15] = fr_ldis(x, side + 0x4eu);
        fr_stos(x, side + 0x90u, r[15]);
        fr_stob(x, side + 0xa4u, action);
        fr_n(x, 3u);
        x->cpu->ip = 0x3d984u;
        fr_call(x, 0x94d0u, fr_random_94d0);
        fr_stob(x, side + 0xb1u, FR_G(x, 0));
        fr_n(x, 1u);
    }
    r[15] = fr_ld(x, side + 0x40u);
    (void)fr_bit(x, 11u, r[15]);
    fr_n(x, 2u);
    x->cpu->ip = 0x3da3cu;
    return x->status;
}

static uint32_t side_limit_skill(fr_ctx *x, uint32_t value,
                                 uint32_t low, uint32_t high)
{
    fr_cmpi(x, low, value);
    fr_n(x, 1u);
    if ((int32_t)value < (int32_t)low) {
        fr_n(x, 2u);
        return low;
    }
    fr_cmpi(x, high, value);
    fr_n(x, 1u);
    if ((int32_t)value > (int32_t)high) {
        fr_n(x, 1u);
        return high;
    }
    return value;
}

static void side_scale_parameter(fr_ctx *x, uint32_t source, uint32_t adjust)
{
    const uint32_t side = FR_G(x, 13);
    const uint32_t raw = fr_ldob(x, side + source) - adjust;
    uint32_t result = raw;

    fr_cmpi(x, 0u, result);
    fr_n(x, 4u);
    if ((int32_t)result < 0) {
        result = 0u;
        fr_n(x, 2u);
    } else {
        fr_cmpi(x, 255u, result);
        fr_n(x, 2u);
        if (result > 255u) { result = 255u; fr_n(x, 1u); }
    }
    fr_stob(x, side + source + 0xcu, result);
    fr_n(x, 1u);
}

/* 0x3da3c: summarize ring edges, scale the opponent's reaction parameters
 * by the health difference, and remember short attack histories. */
static vf2_status side2_ai_finish_observations(fr_ctx *x)
{
    const uint32_t cpu = FR_G(x, 7), opponent = FR_G(x, 8);
    const uint32_t side = FR_G(x, 13);
    const uint32_t fighter = fr_ldob(x, side + 0xafu) & 15u;
    const uint32_t hp = fr_ldos(x, cpu + 0x1acu);
    const uint32_t hp_limits = 0x4357cu + 8u * fighter;
    const uint32_t cap = 0x4353cu + 2u * fighter;
    const uint32_t low = fr_ldib(x, cap);
    uint32_t high = fr_ldib(x, cap + 1u);
    const int32_t difference = (int32_t)fr_ldis(x, side + 0x72u);
    const int32_t health_bias = difference < 0 ?
        (difference - 31) / 32 : difference / 32;
    uint32_t flags = fr_ld(x, side + 0x40u) & ~UINT32_C(0x3f0);
    uint32_t rank = 3u;
    uint32_t reaction = (uint32_t)health_bias;
    uint32_t level = fr_ldib(x, side + 0xa5u) + reaction;
    uint32_t recent = 0u;
    const uint32_t distances[4] = {fr_ld(x, cpu + 0x5f8u),
        fr_ld(x, cpu + 0x5fcu), fr_ld(x, cpu + 0x678u),
        fr_ld(x, opponent + 0x678u)};
    static const uint8_t tests[] = {6u, 7u, 4u, 5u, 8u, 9u};
    unsigned i;

    fr_n(x, 9u);
    for (i = 0u; i < 6u; ++i) {
        const uint32_t value = distances[i < 4u ? i / 2u : i - 2u];
        const int tight_limit = i < 4u && (i & 1u) != 0u;

        fr_cmpr(x, value, tight_limit ? UINT32_C(0x3fc00000)
                                      : UINT32_C(0x40600000));
        fr_n(x, tight_limit ? 2u : 3u);
        if (x->cpu->compare_result != VF2_I960_COMPARE_GREATER) {
            flags |= UINT32_C(1) << tests[i];
            fr_n(x, 1u);
        }
    }
    fr_st(x, side + 0x40u, flags);
    fr_n(x, 9u);
    while (rank != 0u) {
        uint32_t bound = fr_ldis(x, hp_limits + 2u * (3u - rank));

        fr_cmpi(x, hp, bound);
        fr_n(x, 1u);
        if ((int32_t)hp <= (int32_t)bound) break;
        --rank;
    }
    fr_stob(x, side + 0xb2u, rank);
    fr_n(x, rank != 0u ? 3u : 2u);
    fr_cmpi(x, 1u, (uint32_t)health_bias);
    fr_n(x, 8u);
    if (health_bias > 1) {
        fr_n(x, 3u);
        fr_cmpi(x, hp, 80u);
        if (hp <= 80u) {
            level -= 2u;
            reaction -= 2u;
            fr_n(x, 2u);
        }
    }
    fr_n(x, 2u);
    if (fr_bit(x, 4u, flags)) {
        const uint32_t edge_bias = fr_ldob(x, 0x4355cu + fighter);
        level -= edge_bias;
        reaction -= edge_bias;
        fr_n(x, 5u);
    }
    fr_n(x, 7u);
    if (fr_bit(x, 11u, flags)) { high = 0u; fr_n(x, 1u); }
    level = side_limit_skill(x, level, low, high);
    reaction = side_limit_skill(x, reaction, low, high);
    fr_stob(x, side + 0x5bu, level);
    fr_stob(x, side + 0xb3u, reaction);
    fr_n(x, 2u);
    if (side_observation_uses_counters(x)) {
        uint32_t adjust = reaction << 4u;
        static const uint8_t normal[] = {0x58u, 0x53u, 0x55u, 0x56u};

        fr_n(x, 1u);
        side_scale_parameter(x, 0x52u, adjust);
        adjust <<= 1u;
        fr_n(x, 1u);
        for (i = 0u; i < sizeof(normal); ++i)
            side_scale_parameter(x, normal[i], adjust);
        adjust <<= 1u;
        fr_n(x, 1u);
        side_scale_parameter(x, 0x5au, adjust);
        side_scale_parameter(x, 0x57u, adjust);
        {
            const uint32_t pressure = fr_ldib(x, side + 0xa8u);

            fr_cmpi(x, 13u, pressure);
            fr_n(x, 2u);
            if ((int32_t)pressure >= 13) {
                fr_stob(x, side + 0x5cu, 255u);
                fr_stob(x, side + 0x5du, 255u);
                fr_stob(x, side + 0x63u, 255u);
                fr_stob(x, side + 0xb2u, 3u);
                fr_n(x, 8u);
            }
        }
    }
    fr_n(x, 2u);
    if (fr_bit(x, 8u, fr_ld(x, opponent + 0x804u)) &&
        !side_action_bit(x, opponent, 1u) &&
        (side_action_bit(x, cpu, 17u) || side_action_bit(x, cpu, 14u))) {
        const uint32_t progress = fr_ldos(x, cpu + 0x1aau);
        fr_cmpo(x, 1u, progress);
        fr_n(x, 2u);
        if (progress == 1u) {
            const uint32_t slot = fr_ldob(x, side + 0xaau);
            fr_stob(x, side + 0xaau, (slot + 1u) & 3u);
            fr_stos(x, side + 0x68u + 2u * slot, fr_ldos(x, opponent + 0x1a8u));
            fr_n(x, 7u);
        }
    }
    flags &= ~(UINT32_C(1) << 10u);
    {
        uint32_t history[4];

        for (i = 0u; i < 4u; ++i) history[i] = fr_ldos(x, side + 0x68u + 2u * i);
        fr_cmpo(x, 0u, history[2]);
        fr_n(x, 8u);
        if (history[2] != 0u) {
            for (i = 0u; i < 3u; ++i) {
                unsigned j;
                recent = history[i];
                fr_n(x, 1u);
                for (j = i + 1u; j < 4u; ++j) {
                    fr_cmpo(x, recent, history[j]);
                    fr_n(x, 1u);
                    if (recent == history[j]) goto repeated_attack;
                }
            }
            recent = 0u;
            fr_n(x, 2u);
            goto save_history;
repeated_attack:
            flags |= UINT32_C(1) << 10u;
            fr_n(x, 1u);
        }
    }
save_history:
    fr_st(x, side + 0x40u, flags);
    fr_stos(x, side + 0x70u, recent);
    fr_n(x, 3u);
    if (x->status != VF2_OK) return x->status;
    return vf2_i960_cpu_return_procedure(x->cpu, x->m);
}

vf2_status fr_side_task_run(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx check = {m, cpu, VF2_OK};

    if (cpu->ip == 0x3d540u || cpu->ip == 0x3d554u)
        return fr_side_action_step(m, cpu);
    if (cpu->ip == 0x3d52cu || cpu->ip == 0x3e044u)
        return fr_side_decision_prefix(m, cpu);
    if (cpu->ip == 0x3d678u) return side2_ai_track_observations(&check);
    if (cpu->ip == 0x3da3cu) {
        if (cpu->local_frame_depth < 2u ||
            cpu->local_frames[cpu->local_frame_depth - 1u].registers[2] != 0x3d52cu)
            return VF2_ERROR_UNSUPPORTED;
        return side2_ai_finish_observations(&check);
    }
    if (!fr_side_task_supported(&check)) {
        if (!side2_ai_observation_supported(&check)) return VF2_ERROR_UNSUPPORTED;
        return side2_ai_enter_observation(&check);
    }
    return fr_run_entered(m, cpu, fr_side_task);
}
