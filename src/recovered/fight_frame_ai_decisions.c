/* Side-two character rules used by the stage-two CPU opponent.
 * The original evaluates prioritized predicates until one selects an
 * action state. The state itself is dispatched by the parent AI task. */
#include "fight_frame_internal.h"

typedef struct side_rule {
    uint32_t entry;
    fr_body evaluate;
} side_rule;

static uint32_t own(fr_ctx *x) { return FR_G(x, 7); }
static uint32_t opponent(fr_ctx *x) { return FR_G(x, 8); }
static uint32_t ai(fr_ctx *x) { return FR_G(x, 13); }

static int side_autonomous(fr_ctx *x)
{
    const int first_side = fr_bit(x, 0u, fr_ldob(x, ai(x) + 0xb5u));
    const int autonomous = !fr_bit(x, 1u, fr_ldob(x, first_side ?
                                     0x0050a0b8u : 0x0050a0b9u));
    fr_n(x, first_side && autonomous ? 5u : 4u);
    return autonomous;
}

static int side_test_bit(fr_ctx *x, unsigned bit, uint32_t addr)
{
    fr_n(x, 2u);
    return fr_bit(x, bit, fr_ld(x, addr));
}

static int side_near(fr_ctx *x, uint32_t limit, int include_limit)
{
    fr_cmpr(x, fr_ld(x, own(x) + 0x5f4u), limit);
    fr_n(x, 4u);
    return x->cpu->compare_result == VF2_I960_COMPARE_LESS ||
           (include_limit && x->cpu->compare_result == VF2_I960_COMPARE_EQUAL);
}

static int side_reaction_threshold(fr_ctx *x, uint32_t offset)
{
    const uint32_t roll = fr_ldob(x, ai(x) + 0xb1u);
    const uint32_t threshold = fr_ldob(x, ai(x) + offset);

    fr_cmpo(x, threshold, roll);
    fr_n(x, 4u);
    return roll <= threshold;
}

static void side_select(fr_ctx *x, uint32_t action)
{
    fr_stob(x, ai(x) + 0xa3u, action);
    fr_stob(x, ai(x) + 0xa6u, 1u);
    fr_n(x, 4u);
}

/* Take the rank-three close opportunity against a vulnerable opponent. */
static void side_close_opportunity(fr_ctx *x)
{
    uint32_t rank, hold, required = 25u;

    if (!side_autonomous(x)) return;
    rank = fr_ldob(x, ai(x) + 0xb2u);
    fr_cmpo(x, 3u, rank);
    fr_n(x, 2u);
    if (rank != 3u || !side_near(x, UINT32_C(0x40133333), 0) ||
        side_test_bit(x, 0u, own(x) + 0x1a4u) ||
        !side_test_bit(x, 4u, opponent(x) + 0x1a4u)) return;
    hold = fr_ldos(x, opponent(x) + 0x5bcu);
    fr_n(x, 4u);
    if (fr_bit(x, 20u, fr_ld(x, 0x00500068u))) {
        required *= 2u;
        fr_n(x, 1u);
    }
    fr_cmpi(x, hold, required);
    fr_n(x, 1u);
    if (hold < required ||
        side_test_bit(x, 16u, opponent(x) + 0x1a4u) ||
        !side_test_bit(x, 14u, opponent(x) + 0x1a4u)) return;
    side_select(x, 22u);
}

/* Only react to an opponent's committed attack if it has enough
 * animation remaining and neither side is already in a conflicting move. */
static void side_counter_attack(fr_ctx *x)
{
    uint32_t hp, remaining, required = 8u;
    int32_t level;

    if (!side_autonomous(x)) return;
    level = (int32_t)fr_ldib(x, ai(x) + 0x5bu);
    fr_cmpi(x, 0u, (uint32_t)level);
    fr_n(x, 2u);
    if (level < 0) return;
    hp = fr_ldos(x, own(x) + 0x1acu);
    fr_cmpi(x, hp, 90u);
    fr_n(x, 3u);
    if (hp <= 90u ||
        side_test_bit(x, 0u, own(x) + 0x5b8u) ||
        side_test_bit(x, 14u, opponent(x) + 0x1a4u) ||
        side_test_bit(x, 16u, opponent(x) + 0x1a4u) ||
        side_test_bit(x, 15u, opponent(x) + 0x1a4u) ||
        !side_test_bit(x, 1u, opponent(x) + 0x1a4u) ||
        !side_test_bit(x, 8u, opponent(x) + 0x1a4u) ||
        side_test_bit(x, 3u, opponent(x) + 0x1a4u) ||
        !side_near(x, UINT32_C(0x3fc00000), 1)) return;
    remaining = fr_ldos(x, opponent(x) + 0x808u) -
                fr_ldos(x, opponent(x) + 0x1aau);
    fr_n(x, 6u);
    if (fr_bit(x, 20u, fr_ld(x, 0x00500068u))) {
        required *= 2u;
        fr_n(x, 1u);
    }
    fr_cmpi(x, remaining, required);
    fr_n(x, 2u);
    if ((int32_t)remaining <= (int32_t)required) side_select(x, 25u);
}

static void side_escape_setup(fr_ctx *x)
{
    if (!side_autonomous(x) ||
        !side_test_bit(x, 8u, opponent(x) + 0x5b8u) ||
        side_test_bit(x, 0u, opponent(x) + 0x5b8u) ||
        side_test_bit(x, 8u, opponent(x) + 0x1a4u)) return;
    if (!side_test_bit(x, 6u, ai(x) + 0x40u)) {
        const uint32_t counter = fr_ldos(x, ai(x) + 0x84u);
        fr_cmpo(x, 0u, counter);
        fr_n(x, 2u);
        if (counter == 0u) return;
    }
    side_select(x, 19u);
}

static void side_follow_through(fr_ctx *x)
{
    if (side_reaction_threshold(x, 0x65u) &&
        side_test_bit(x, 24u, own(x) + 0x1a4u)) side_select(x, 11u);
}

static void side_recover_defense(fr_ctx *x)
{
    if (side_autonomous(x)) {
        const uint32_t count = fr_ldos(x, ai(x) + 0x8au);
        fr_cmpi(x, count, 192u);
        fr_n(x, 3u);
        if (count >= 192u) {
            side_select(x, 7u);
            return;
        }
    }
    if (side_reaction_threshold(x, 0x64u) &&
        (side_test_bit(x, 14u, own(x) + 0x1a4u) ||
         side_test_bit(x, 16u, own(x) + 0x1a4u))) side_select(x, 7u);
}

static void side_forced_stance(fr_ctx *x)
{
    if (side_test_bit(x, 0u, own(x) + 0x5b8u)) side_select(x, 3u);
}

static int side_own_inactive(fr_ctx *x)
{
    return !side_test_bit(x, 14u, own(x) + 0x1a4u) &&
           !side_test_bit(x, 16u, own(x) + 0x1a4u) &&
           !side_test_bit(x, 15u, own(x) + 0x1a4u);
}

static int side_opponent_inactive(fr_ctx *x)
{
    return !side_test_bit(x, 14u, opponent(x) + 0x1a4u) &&
           !side_test_bit(x, 16u, opponent(x) + 0x1a4u) &&
           !side_test_bit(x, 15u, opponent(x) + 0x1a4u);
}

static uint32_t side_timing_window(fr_ctx *x, uint32_t frames)
{
    if (side_test_bit(x, 20u, 0x00500068u)) {
        fr_n(x, 1u);
        return frames * 2u;
    }
    return frames;
}

static void side_defend_low(fr_ctx *x);

static void side_react_to_stance(fr_ctx *x)
{
    if (!side_test_bit(x, 18u, opponent(x) + 0x19cu) &&
        side_own_inactive(x) &&
        !side_test_bit(x, 8u, own(x) + 0x5b8u) &&
        !side_test_bit(x, 9u, own(x) + 0x5b8u) &&
        side_test_bit(x, 12u, opponent(x) + 0x804u) &&
        !side_test_bit(x, 14u, opponent(x) + 0x1a4u) &&
        !side_test_bit(x, 16u, opponent(x) + 0x1a4u))
        side_select(x, 4u);
}

static void side_hold_stance(fr_ctx *x)
{
    const int special = side_test_bit(x, 11u, ai(x) + 0x40u);

    if (side_test_bit(x, 4u, own(x)) ||
        side_test_bit(x, 4u, own(x) + 0x1a4u)) {
        side_select(x, 0u);
    } else if (special && !side_test_bit(x, 0u, ai(x) + 0x40u)) {
        side_defend_low(x);
    } else if (side_test_bit(x, 0u, own(x) + 0x1a4u)) {
        side_select(x, 0u);
    }
}

static void side_step_back(fr_ctx *x)
{
    uint32_t level, counter;

    if (!side_reaction_threshold(x, 0x66u) ||
        !side_test_bit(x, 8u, own(x) + 0x5b8u)) return;
    level = fr_ldib(x, ai(x) + 0x5bu);
    fr_cmpi(x, level, (uint32_t)-8);
    fr_n(x, 3u);
    if ((int32_t)level > -8) {
        if (side_test_bit(x, 8u, opponent(x) + 0x1a4u)) {
            const uint32_t roll = fr_ldob(x, ai(x) + 0xb1u);
            fr_cmpi(x, roll, 10u);
            fr_n(x, 3u);
            if (roll >= 10u) return;
        }
        counter = fr_ldis(x, ai(x) + 0x82u);
        fr_cmpi(x, 0u, counter);
        fr_n(x, 2u);
        if (counter != 0u) return;
    }
    side_select(x, 5u);
}

static void side_counter_step(fr_ctx *x)
{
    if (side_autonomous(x) &&
        side_test_bit(x, 8u, own(x) + 0x5b8u) &&
        !side_test_bit(x, 28u, opponent(x) + 0x1a4u) &&
        !side_test_bit(x, 8u, opponent(x) + 0x1a4u))
        side_select(x, 6u);
}

static void side_punish_recovery(fr_ctx *x)
{
    uint32_t frame, remaining, required;

    if (!side_autonomous(x)) return;
    if (!side_test_bit(x, 5u, ai(x) + 0x40u)) {
        const uint32_t buildup = fr_ldos(x, ai(x) + 0x88u);
        fr_cmpi(x, buildup, 96u);
        fr_n(x, 3u);
        if (buildup < 96u) return;
    }
    if (side_test_bit(x, 0u, own(x) + 0x5b8u) ||
        !side_opponent_inactive(x) ||
        !side_test_bit(x, 1u, opponent(x) + 0x1a4u) ||
        !side_test_bit(x, 8u, opponent(x) + 0x804u) ||
        side_test_bit(x, 3u, opponent(x) + 0x1a4u) ||
        !side_near(x, UINT32_C(0x3fc66666), 1)) return;
    frame = fr_ldos(x, opponent(x) + 0x1aau);
    remaining = fr_ldos(x, opponent(x) + 0x808u) - frame;
    fr_n(x, 4u);
    required = side_timing_window(x, 11u);
    fr_cmpi(x, remaining, required);
    fr_n(x, 2u);
    if ((int32_t)remaining < (int32_t)required) return;
    frame = fr_ldos(x, opponent(x) + 0x822u);
    fr_cmpi(x, frame, 30u);
    fr_n(x, 3u);
    if (frame < 30u) {
        remaining = fr_ldos(x, opponent(x) + 0x80cu) -
                    fr_ldos(x, opponent(x) + 0x80au);
        fr_n(x, 4u);
        required = side_timing_window(x, 20u);
        fr_cmpi(x, remaining, required);
        fr_n(x, 1u);
        if ((int32_t)remaining >= (int32_t)required) return;
    }
    side_select(x, 23u);
}

static void side_guard_reaction(fr_ctx *x)
{
    const uint32_t enemy = opponent(x) + 0x1a4u;

    if (!side_reaction_threshold(x, 0x5du)) return;
    if (side_test_bit(x, 25u, enemy) || side_test_bit(x, 26u, enemy)) {
        if (side_test_bit(x, 2u, enemy) || !side_test_bit(x, 8u, enemy))
            side_select(x, 9u);
    } else if (side_test_bit(x, 3u, enemy)) {
        if (side_test_bit(x, 2u, enemy) ||
            (!side_test_bit(x, 8u, enemy) && !side_test_bit(x, 15u, enemy)))
            side_select(x, 9u);
    }
}

static void side_react_attack_window(fr_ctx *x)
{
    const uint32_t enemy = opponent(x);
    int alt;

    if (side_test_bit(x, 0u, own(x) + 0x5b8u) ||
        side_test_bit(x, 4u, enemy + 0x1a4u) ||
        side_test_bit(x, 12u, enemy + 0x804u)) return;
    alt = side_test_bit(x, 17u, enemy + 0x804u);
    if (alt) {
        const uint32_t remaining = fr_ldos(x, enemy + 0x80cu) -
                                   fr_ldos(x, enemy + 0x1aau);
        uint32_t required;
        fr_n(x, 4u);
        required = side_timing_window(x, 8u);
        fr_cmpi(x, remaining, required);
        fr_n(x, 2u);
        if ((int32_t)remaining <= (int32_t)required) return;
    } else if (!side_test_bit(x, 8u, enemy + 0x804u) ||
               !side_test_bit(x, 2u, enemy + 0x1a4u)) return;
    if (side_test_bit(x, 14u, enemy + 0x1a4u) ||
        side_test_bit(x, 16u, enemy + 0x1a4u)) {
        if (!alt) return;
    } else if (side_reaction_threshold(x, 0x61u)) {
        side_select(x, 12u);
        return;
    }
    if (side_near(x, UINT32_C(0x3fc00000), 0)) {
        const uint32_t frame = fr_ldos(x, enemy + 0x1aau);
        const uint32_t until = fr_ldos(x, enemy + 0x80au) - frame;
        uint32_t remaining, required;

        fr_cmpi(x, 0u, until);
        fr_n(x, 4u);
        if ((int32_t)until < 0) return;
        remaining = fr_ldos(x, enemy + 0x80cu) - frame;
        fr_n(x, 3u);
        required = side_timing_window(x, 8u);
        fr_cmpi(x, remaining, required);
        fr_n(x, 2u);
        if ((int32_t)remaining >= (int32_t)required) {
            fr_st(x, 0x005001c0u, fr_ld(x, 0x005001c0u) + 1u);
            fr_n(x, 3u);
        }
    }
}

static void side_mid_ring_movement(fr_ctx *x)
{
    if (side_autonomous(x) && side_reaction_threshold(x, 0x66u) &&
        !side_test_bit(x, 8u, ai(x) + 0x40u) &&
        !side_test_bit(x, 9u, ai(x) + 0x40u) &&
        (side_test_bit(x, 10u, own(x) + 0x5b8u) ||
         side_test_bit(x, 13u, own(x) + 0x5b8u))) side_select(x, 16u);
}

static void side_attack_exposed(fr_ctx *x)
{
    if (side_reaction_threshold(x, 0x61u) &&
        !side_test_bit(x, 0u, own(x) + 0x5b8u) &&
        !side_test_bit(x, 8u, opponent(x) + 0x1a4u) &&
        side_test_bit(x, 0u, opponent(x) + 0x5b8u) &&
        side_opponent_inactive(x) &&
        side_near(x, UINT32_C(0x3fcccccd), 1)) side_select(x, 10u);
}

static void side_escape_corner(fr_ctx *x)
{
    if (side_autonomous(x) &&
        side_test_bit(x, 11u, own(x) + 0x5b8u) &&
        !side_test_bit(x, 8u, own(x) + 0x5b8u) &&
        !side_test_bit(x, 9u, own(x) + 0x5b8u)) side_select(x, 8u);
}

static void side_close_gap(fr_ctx *x)
{
    uint32_t reach;

    if (!side_autonomous(x)) return;
    if (side_test_bit(x, 6u, ai(x) + 0x40u)) {
        if (side_test_bit(x, 29u, own(x) + 0x1a4u)) side_select(x, 30u);
        return;
    }
    reach = side_test_bit(x, 0u, opponent(x) + 0x5b8u) ?
        UINT32_C(0x3fd9999a) : fr_ld(x, ai(x) + 0x44u);
    fr_cmpr(x, fr_ld(x, own(x) + 0x5f4u), reach);
    fr_n(x, 4u);
    if (x->cpu->compare_result != VF2_I960_COMPARE_LESS) side_select(x, 2u);
}

static void side_react_to_advance(fr_ctx *x)
{
    uint32_t frame, required;

    if (side_test_bit(x, 8u, own(x) + 0x5b8u) ||
        side_test_bit(x, 9u, own(x) + 0x5b8u) ||
        side_test_bit(x, 0u, own(x) + 0x5b8u) ||
        !side_test_bit(x, 18u, opponent(x) + 0x19cu) ||
        !side_test_bit(x, 12u, opponent(x) + 0x804u)) return;
    frame = fr_ldos(x, opponent(x) + 0x1aau);
    fr_n(x, 2u);
    required = side_timing_window(x, 8u);
    fr_cmpi(x, frame, required);
    fr_n(x, 1u);
    if (frame > required) side_select(x, 17u);
}

static void side_defend_mid(fr_ctx *x)
{
    if (side_reaction_threshold(x, 0x60u) &&
        !side_test_bit(x, 12u, ai(x) + 0x40u) &&
        !side_test_bit(x, 12u, own(x) + 0x804u) &&
        side_test_bit(x, 8u, opponent(x) + 0x1a4u) &&
        !side_test_bit(x, 2u, opponent(x) + 0x1a4u) &&
        side_test_bit(x, 2u, opponent(x) + 0x6b4u) &&
        side_near(x, UINT32_C(0x402ccccd), 1)) side_select(x, 14u);
}

static void side_defend_low(fr_ctx *x)
{
    if (side_reaction_threshold(x, 0x5fu) &&
        !side_test_bit(x, 12u, ai(x) + 0x40u) &&
        side_test_bit(x, 8u, opponent(x) + 0x1a4u) &&
        !side_test_bit(x, 2u, opponent(x) + 0x1a4u) &&
        !side_test_bit(x, 12u, own(x) + 0x804u) &&
        side_near(x, UINT32_C(0x402ccccd), 1)) side_select(x, 13u);
}

static void side_try_neutral_attack(fr_ctx *x)
{
    if (side_reaction_threshold(x, 0x5cu) &&
        !side_test_bit(x, 0u, own(x) + 0x5b8u) &&
        side_own_inactive(x) && side_opponent_inactive(x) &&
        !side_test_bit(x, 3u, opponent(x) + 0x1a4u) &&
        !side_test_bit(x, 4u, opponent(x) + 0x1a4u) &&
        !side_test_bit(x, 12u, opponent(x) + 0x1a4u)) side_select(x, 1u);
}

static void side_wait_and_reconsider(fr_ctx *x)
{
    const uint32_t clock = fr_ldos(x, ai(x) + 0x80u) & 31u;

    fr_cmpo(x, 0u, clock);
    fr_n(x, 4u);
    if (clock == 0u) {
        const uint32_t ip = x->cpu->ip;

        x->cpu->ip = 0x3fbdcu;
        fr_call(x, 0x94d0u, fr_random_94d0);
        x->cpu->ip = ip;
        fr_stob(x, ai(x) + 0xb1u, FR_G(x, 0));
        fr_stob(x, ai(x) + 0xa8u, fr_ldib(x, ai(x) + 0xa8u) + 1u);
        fr_st(x, ai(x) + 0x40u, fr_ld(x, ai(x) + 0x40u) & ~UINT32_C(0x1000));
        fr_n(x, 7u);
    }
    side_select(x, 0u);
}

static const side_rule character_rules[] = {
    {0x3f978u, side_close_opportunity},
    {0x3f148u, side_counter_attack},
    {0x3f5d0u, side_escape_setup},
    {0x3f0ecu, side_follow_through},
    {0x3f4f4u, side_recover_defense},
    {0x3fbacu, side_forced_stance},
    {0x3f834u, side_react_to_stance},
    {0x3ec08u, side_hold_stance},
    {0x3f664u, side_step_back},
    {0x3f6b8u, side_counter_step},
    {0x3f208u, side_punish_recovery},
    {0x3f558u, side_guard_reaction},
    {0x3ef50u, side_react_attack_window},
    {0x3f734u, side_mid_ring_movement},
    {0x3f3b4u, side_attack_exposed},
    {0x3f41cu, side_escape_corner},
    {0x3fa90u, side_close_gap},
    {0x3ec70u, side_react_to_advance},
    {0x3eef0u, side_defend_mid},
    {0x3edb4u, side_defend_low},
    {0x3eaf4u, side_try_neutral_attack},
    {0x3fbc8u, side_wait_and_reconsider},
};

vf2_status fr_side_decision_prefix(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    uint32_t *r = cpu->registers;
    unsigned i;

    if (cpu->ip == 0x3d52cu) {
        const uint32_t character = fr_ldob(&x, ai(&x) + 0xafu) & 15u;
        const uint32_t target = fr_ld(&x, 0x3d638u + 4u * character);

        if (target != 0x3e044u || x.status != VF2_OK)
            return VF2_ERROR_UNSUPPORTED;
        r[3] = character;
        r[4] = target;
        fr_n(&x, 4u);
        return vf2_i960_cpu_enter_procedure(cpu, target, 0x3d540u);
    }
    if (cpu->ip != 0x3e044u || cpu->local_frame_depth == 0u ||
        cpu->local_frames[cpu->local_frame_depth - 1u].registers[2] != 0x3d540u)
        return VF2_ERROR_UNSUPPORTED;

    r[15] = 0u;
    fr_stob(&x, ai(&x) + 0xa6u, 0u);
    fr_n(&x, 2u);
    for (i = 0u; i < sizeof(character_rules) / sizeof(character_rules[0]); ++i) {
        r[3] = fr_ldib(&x, ai(&x) + 0xa6u);
        fr_cmpi(&x, 0u, r[3]);
        fr_n(&x, 2u);
        if (r[3] != 0u) {
            fr_n(&x, 1u);
            if (x.status != VF2_OK) return x.status;
            return vf2_i960_cpu_return_procedure(cpu, m);
        }
        cpu->ip = 0x3e058u + i * 12u;
        fr_call(&x, character_rules[i].entry, character_rules[i].evaluate);
        if (x.status != VF2_OK) return x.status;
    }
    fr_n(&x, 1u);
    return vf2_i960_cpu_return_procedure(cpu, m);
}

static void side_reset_command(fr_ctx *x, uint32_t command)
{
    const uint32_t state = ai(x);

    fr_stob(x, state + 0x9eu, command);
    fr_stob(x, state + 0x9fu, 127u);
    fr_stob(x, state + 0xa0u, 127u);
    fr_stob(x, state + 0xa1u, 127u);
    fr_stob(x, state + 0xabu, 0u);
    fr_stob(x, state + 0xacu, 0u);
    fr_stos(x, state + 0x86u, 0u);
    fr_stos(x, state + 0x9cu, 0u);
    fr_stos(x, state + 0x92u, 0u);
    fr_stob(x, state + 0xa2u, 0u);
    fr_n(x, 19u);
}

static int side_take_new_action(fr_ctx *x)
{
    const uint32_t flags = fr_ld(x, ai(x) + 0x40u);

    fr_n(x, 2u);
    if (!fr_bit(x, 0u, flags)) return 0;
    fr_st(x, ai(x) + 0x40u, flags & ~UINT32_C(1));
    fr_n(x, 2u);
    return 1;
}

static void side_queue_action(fr_ctx *x, uint32_t table, uint32_t width,
                              uint32_t index, uint32_t rng_return)
{
    const uint32_t character = fr_ldob(x, ai(x) + 0xafu) & 15u;

    fr_n(x, 6u);
    side_reset_command(x, fr_ldob(x, table + character * width + index));
    x->cpu->ip = rng_return;
    fr_call(x, 0x94d0u, fr_random_94d0);
    fr_stob(x, ai(x) + 0xb1u, FR_G(x, 0));
    fr_n(x, 1u);
}

/* One fixed action pattern per character, selected on entry. */
static void side_start_fixed_action(fr_ctx *x)
{
    fr_n(x, 1u);
    if (side_take_new_action(x))
        side_queue_action(x, 0x3ce14u, 1u, 0u, 0x40a90u);
}

static void side_start_close_or_default(fr_ctx *x)
{
    if (side_near(x, 0x3fcccccdu, 1)) {
        const uint32_t variant = fr_ldos(x, ai(x) + 0x80u) & 3u;
        fr_n(x, 2u);
        if (side_take_new_action(x))
            side_queue_action(x, 0x3ce24u, 5u, variant, 0x43054u);
    }
    fr_n(x, 1u);
    if (side_take_new_action(x))
        side_queue_action(x, 0x3ce24u, 5u, 0u, 0x430d8u);
}

static void side_guard_if_close(fr_ctx *x)
{
    if (side_test_bit(x, 3u, opponent(x) + 0x1a4u) &&
        side_autonomous(x) && side_near(x, UINT32_C(0x3fe66666), 1)) {
        fr_stob(x, own(x) + 0x1200u,
                fr_ldob(x, own(x) + 0x1200u) | 0x10u);
        fr_n(x, 3u);
    }
}

static void side_start_attack(fr_ctx *x)
{
    static const uint32_t rng_returns[] = {0x3ff14u, 0x3ff9cu, 0x40024u, 0x400a8u};
    const uint32_t state = ai(x);
    uint32_t roll = fr_ldob(x, state + 0xb1u);
    const uint32_t rank = fr_ldob(x, state + 0xb2u);

    fr_cmpi(x, roll, 240u);
    fr_n(x, 4u);
    if (roll >= 240u) {
        if (side_take_new_action(x)) {
            const uint32_t limit = fr_ldob(x, 0x436fcu + fr_ldob(x, state + 0xafu));
            uint32_t index = fr_ldos(x, state + 0x80u) & 127u;

            fr_cmpi(x, 0u, index);
            fr_cmpi(x, limit, index);
            fr_n(x, 9u);
            if (index > limit) { index = limit; fr_n(x, 1u); }
            side_reset_command(x, index);
        }
        return;
    }
    if (!side_test_bit(x, 4u, state + 0x40u)) {
        roll &= 15u;
        fr_cmpi(x, 13u, roll);
        fr_n(x, 2u);
        if (roll >= 13u) {
            fr_n(x, 1u);
            if (side_take_new_action(x)) side_queue_action(x, 0x3cdb4u, 2u, 0u, 0x40134u);
            return;
        }
    }
    (void)side_test_bit(x, 11u, state + 0x40u);
    fr_n(x, 2u);
    for (uint32_t i = 0u; i < 3u; ++i) {
        fr_cmpo(x, i, rank);
        fr_n(x, 1u);
        if (rank == i) break;
    }
    if (side_take_new_action(x))
        side_queue_action(x, 0x3c554u + 0x80u * rank, 8u, roll & 7u, rng_returns[rank]);
    if (rank < 3u) fr_n(x, 1u);
    x->cpu->ip = 0x400b0u;
    fr_call(x, 0x432d4u, side_guard_if_close);
}

static void side_start_approach(fr_ctx *x)
{
    const uint32_t state = ai(x);
    uint32_t variant = 3u;

    fr_n(x, 1u);
    if (side_test_bit(x, 6u, state + 0x40u) ||
        side_near(x, UINT32_C(0x40400000), 1)) {
        variant = 0u;
        fr_n(x, 1u);
        if (side_near(x, UINT32_C(0x40333333), 1) &&
            !side_test_bit(x, 0u, opponent(x) + 0x5b8u)) {
            const uint32_t cadence = fr_ldos(x, state + 0x80u) & 1u;

            variant = cadence + 1u;
            fr_n(x, 3u);
            fr_cmpr(x, fr_ld(x, own(x) + 0x5f4u), UINT32_C(0x40000000));
            fr_n(x, 3u);
            if (x->cpu->compare_result != VF2_I960_COMPARE_LESS) {
                variant = cadence;
                fr_n(x, 2u);
            }
        }
    }
    if (side_take_new_action(x))
        side_queue_action(x, 0x3cd74u, 4u, variant, 0x42fb4u);
}

static void side_orient_command(fr_ctx *x)
{
    const uint32_t raw = FR_G(x, 5);
    uint32_t command = raw & ~UINT32_C(0xc0);
    const int flipped = fr_bit(x, 1u, fr_ld(x, own(x)));
    const uint32_t forward = flipped ? 7u : 6u;
    const uint32_t back = flipped ? 6u : 7u;

    fr_n(x, flipped ? 7u : 8u);
    if (fr_bit(x, 6u, raw)) { command |= 1u << forward; fr_n(x, 1u); }
    if (fr_bit(x, 7u, raw)) { command |= 1u << back; fr_n(x, 1u); }
    FR_G(x, 5) = command & 255u;
    fr_n(x, 5u);
}

/* The AI chooses one of the authored defensive input tables, then
 * orients its left/right bits for the fighter's facing. */
static void side_defense_table(fr_ctx *x)
{
    uint32_t table, resume;
    const uint32_t state = ai(x);
    if (!side_autonomous(x)) {
        const int block = fr_bit(x, 0u, fr_ldos(x, state + 0x80u));
        fr_stob(x, own(x) + 0x1200u, block ? 1u : 16u);
        fr_n(x, 4u);
        return;
    }

    const uint32_t timer = fr_ldos(x, state + 0x84u);
    fr_cmpo(x, 0u, timer);
    fr_n(x, 2u);
    if (timer != 0u) {
        table = 0x4367cu; resume = 0x41ef4u;
    } else {
        const uint32_t reaction = fr_ldos(x, state + 0x8au);
        int ready = reaction >= 192u;
        fr_cmpi(x, reaction, 192u);
        fr_n(x, 3u);
        if (!ready) {
            ready = fr_bit(x, 4u, fr_ldob(x, opponent(x) + 0x821u));
            fr_n(x, 2u);
        }
        if (ready) {
            table = 0x4361cu; resume = 0x41e64u;
        } else if (side_test_bit(x, 14u, opponent(x) + 0x1a4u) ||
                   side_test_bit(x, 16u, opponent(x) + 0x1a4u) ||
                   !side_near(x, 0x3ff33333u, 0)) {
            table = 0x4365cu; resume = 0x41ec4u;
        } else if (side_test_bit(x, 0u, own(x) + 0x5b8u)) {
            table = 0x4363cu; resume = 0x41e94u;
        } else {
            table = 0x435fcu; resume = 0x41e34u;
        }
    }
    const uint32_t roll = fr_ldob(x, state + 0xb1u) & 15u;
    const uint32_t cadence = fr_ldos(x, state + 0x80u) & 1u;
    FR_G(x, 5) = fr_ldob(x, table + 2u * roll + cadence);
    fr_n(x, 7u);
    x->cpu->ip = resume;
    fr_call(x, 0x434f4u, side_orient_command);
    fr_stob(x, own(x) + 0x1200u, FR_G(x, 5));
    fr_n(x, 1u);
}

static void side_write_phrase(fr_ctx *x)
{
    const uint32_t state = ai(x);
    const uint32_t wait = fr_ldos(x, state + 0x9cu);
    uint32_t duration = fr_ldob(x, state + 0xacu);
    uint32_t cursor, entry;

    fr_cmpo(x, 0u, wait);
    fr_n(x, 2u);
    if (wait != 0u) {
        fr_stos(x, state + 0x9cu, wait - 1u);
        fr_n(x, 2u);
        return;
    }
    fr_stos(x, state + 0x92u, fr_ldos(x, state + 0x92u) + 1u);
    fr_cmpo(x, 0u, duration);
    fr_n(x, 5u);
    if (duration != 0u) {
        fr_stob(x, own(x) + 0x1200u, fr_ldob(x, state + 0xadu));
        fr_stob(x, state + 0xacu, --duration);
        fr_cmpo(x, 0u, duration);
        fr_n(x, 6u);
        if (duration == 0u) {
            fr_stob(x, state + 0xabu, fr_ldob(x, state + 0xabu) + 1u);
            fr_n(x, 3u);
        }
        return;
    }
    entry = 0x00560000u + ((fr_ldob(x, state + 0xafu) & 15u) << 12u) +
            38u * fr_ldob(x, state + 0x9eu);
    cursor = fr_ldob(x, state + 0xabu);
    fr_cmpi(x, cursor, 10u);
    fr_n(x, 13u);
    if (cursor < 10u) {
        FR_G(x, 5) = fr_ldob(x, entry + 0x92u + cursor);
        fr_cmpi(x, 127u, FR_G(x, 5));
        fr_n(x, 4u);
        if (FR_G(x, 5) != 127u) {
            x->cpu->ip = 0x433a0u;
            fr_call(x, 0x434f4u, side_orient_command);
            fr_stob(x, own(x) + 0x1200u, FR_G(x, 5));
            fr_stob(x, state + 0xadu, FR_G(x, 5));
            duration = fr_ldob(x, entry + 0x9cu + cursor);
            fr_n(x, 3u);
            duration = side_timing_window(x, duration);
            fr_stob(x, state + 0xacu, duration);
            fr_n(x, 1u);
            return;
        }
    }
    {
        uint32_t phrase = fr_ldob(x, state + 0xa2u) & 3u;

        fr_cmpo(x, 3u, phrase);
        fr_n(x, 3u);
        if (phrase != 3u) {
            const uint32_t delay = fr_ldos(x, state + 0x94u + 2u * phrase) -
                                   fr_ldos(x, state + 0x92u);
            uint32_t command;

            fr_cmpi(x, 0u, delay);
            fr_n(x, 7u);
            if ((int32_t)delay < 0) fr_n(x, 1u);
            fr_stos(x, state + 0x9cu, (int32_t)delay < 0 ? 0u : delay);
            fr_stob(x, state + 0xa2u, ++phrase);
            command = fr_ldob(x, state + 0x9eu + phrase);
            fr_cmpo(x, 127u, command);
            fr_n(x, 10u);
            if (command != 127u) {
                fr_stob(x, state + 0x9eu, command);
                fr_stob(x, state + 0xabu, 0u);
                fr_stob(x, state + 0xacu, 0u);
                fr_n(x, 5u);
                return;
            }
        }
        fr_st(x, state + 0x40u, fr_ld(x, state + 0x40u) & ~UINT32_C(0x1000));
        fr_stob(x, state + 0x9eu, 0u);
        fr_stob(x, state + 0x9fu, 0u);
        fr_stob(x, state + 0xa0u, 0u);
        fr_stob(x, state + 0xa1u, 0u);
        fr_stos(x, state + 0x86u, 0u);
        fr_stob(x, state + 0xabu, 0u);
        fr_stob(x, state + 0xacu, 0u);
        fr_stos(x, state + 0x9cu, 0u);
        fr_stos(x, state + 0x92u, 0u);
        fr_stob(x, state + 0xa2u, 0u);
        fr_st(x, state + 0x40u, fr_ld(x, state + 0x40u) | 1u);
        fr_n(x, 26u);
        FR_G(x, 9) = 0x01000392u;
        FR_G(x, 0) = 3u;
        FR_G(x, 1) = 1u;
        x->cpu->ip = 0x434dcu;
        fr_n(x, 3u);
        fr_call(x, 0x8ef0u, fr_fill_text_8ef0);
        FR_G(x, 9) = 0x010003e4u;
        FR_G(x, 0) = 3u;
        FR_G(x, 1) = 1u;
        x->cpu->ip = 0x434f0u;
        fr_n(x, 3u);
        fr_call(x, 0x8ef0u, fr_fill_text_8ef0);
    }
}

static void side_clear_hud_field(fr_ctx *x, uint32_t address, uint32_t return_ip)
{
    FR_G(x, 9) = address;
    FR_G(x, 0) = 3u;
    FR_G(x, 1) = 1u;
    x->cpu->ip = return_ip;
    fr_n(x, 3u);
    fr_call(x, 0x8ef0u, fr_fill_text_8ef0);
}

static void side_clear_action(fr_ctx *x, uint32_t return_first, uint32_t return_second)
{
    const uint32_t state = ai(x);

    for (uint32_t i = 0u; i < 4u; ++i) fr_stob(x, state + 0x9eu + i, 0u);
    fr_stob(x, state + 0xabu, 0u);
    fr_stob(x, state + 0xacu, 0u);
    fr_stos(x, state + 0x86u, 0u);
    fr_stos(x, state + 0x9cu, 0u);
    fr_stos(x, state + 0x92u, 0u);
    fr_stob(x, state + 0xa2u, 0u);
    fr_st(x, state + 0x40u, fr_ld(x, state + 0x40u) | 1u);
    fr_n(x, 23u);
    side_clear_hud_field(x, 0x01000392u, return_first);
    side_clear_hud_field(x, 0x010003e4u, return_second);
}

static void side_crouch(fr_ctx *x)
{
    side_clear_action(x, 0x43174u, 0x43188u);
    if (side_test_bit(x, 30u, own(x) + 0x5b8u) ||
        side_test_bit(x, 1u, opponent(x) + 0x6b4u)) {
        fr_stob(x, own(x) + 0x1200u, 20u);
        fr_n(x, 2u);
    } else {
        fr_stob(x, own(x) + 0x1200u, 4u);
        fr_n(x, 3u);
    }
}

static void side_start_crouch(fr_ctx *x)
{
    x->cpu->ip = 0x411f0u;
    fr_call(x, 0x43104u, side_crouch);
}

static void side_crouch_and_cover(fr_ctx *x)
{
    x->cpu->ip = 0x430e4u;
    fr_call(x, 0x43104u, side_crouch);
    if (side_test_bit(x, 0u, own(x) + 0x5b8u)) {
        fr_stob(x, own(x) + 0x1200u, fr_ldob(x, own(x) + 0x1200u) | 0x10u);
        fr_n(x, 3u);
    }
}

static int side_react_action_supported(fr_ctx *x)
{
    const uint32_t enemy = opponent(x);
    const uint32_t hold = fr_ldos(x, enemy + 0x5bcu);
    const int32_t remaining = (int32_t)fr_ldos(x, enemy + 0x808u) -
                              (int32_t)fr_ldos(x, enemy + 0x1aau);
    const int32_t threshold = (fr_ld(x, 0x00500068u) & (1u << 20u)) ? 20 : 10;

    return hold == 0u || ((fr_ld(x, enemy + 0x1a4u) & 0x100u) &&
                         remaining < threshold);
}

static void side_react_action(fr_ctx *x)
{
    const uint32_t enemy = opponent(x);
    const uint32_t hold = fr_ldos(x, enemy + 0x5bcu);
    uint32_t limit, seen;

    fr_cmpo(x, 0u, hold);
    fr_n(x, 2u);
    if (hold != 0u) {
        const uint32_t remaining = fr_ldos(x, enemy + 0x808u) -
                                   fr_ldos(x, enemy + 0x1aau);
        uint32_t threshold;
        (void)side_test_bit(x, 8u, enemy + 0x1a4u);
        fr_n(x, 4u);
        threshold = side_timing_window(x, 10u);
        fr_cmpi(x, remaining, threshold);
        fr_n(x, 1u);
    }
    if (side_test_bit(x, 4u, own(x) + 0x1a4u) ||
        side_test_bit(x, 12u, own(x) + 0x1a4u)) return;
    limit = fr_ldos(x, 0x436dcu + 2u * (fr_ldob(x, ai(x) + 0xafu) & 15u));
    seen = fr_ldos(x, ai(x) + 0x8eu);
    fr_cmpi(x, seen, limit);
    fr_n(x, 5u);
    if (seen >= limit || side_reaction_threshold(x, 0x5fu)) {
        x->cpu->ip = 0x42344u;
        fr_call(x, 0x430e0u, side_crouch_and_cover);
    }
}

static void side_guard_command(fr_ctx *x)
{
    FR_G(x, 5) = 0x50u;
    fr_n(x, 1u);
    x->cpu->ip = 0x431a8u;
    fr_call(x, 0x434f4u, side_orient_command);
    fr_stob(x, own(x) + 0x1200u, FR_G(x, 5));
    fr_st(x, ai(x) + 0x40u, fr_ld(x, ai(x) + 0x40u) | 8u);
    fr_n(x, 4u);
}

static void side_update_guard_counter(fr_ctx *x)
{
    uint32_t counter, limit;

    if (!side_autonomous(x)) {
        fr_stob(x, ai(x) + 0xa7u, 0u);
        fr_n(x, 1u);
        return;
    }
    counter = fr_ldob(x, ai(x) + 0xa7u);
    fr_n(x, 1u);
    if (side_test_bit(x, 3u, ai(x) + 0x40u)) {
        ++counter;
        limit = fr_ldis(x, 0x4370cu + 2u * (fr_ldob(x, ai(x) + 0xafu) & 15u));
        fr_cmpi(x, counter, limit);
        fr_n(x, 6u);
        if ((int32_t)counter >= (int32_t)limit) {
            const uint32_t variant = fr_ldos(x, ai(x) + 0x80u) & 1u;
            counter = 0u;
            fr_n(x, 3u);
            if (side_take_new_action(x))
                side_queue_action(x, 0x3d034u, 2u, variant, 0x432c4u);
        }
    }
    fr_stob(x, ai(x) + 0xa7u, counter);
    fr_n(x, 1u);
}

static void side_idle_action(fr_ctx *x) { (void)x; }

static void side_guard_defensive(fr_ctx *x)
{
    side_clear_action(x, 0x41264u, 0x41278u);
    x->cpu->ip = 0x4127cu;
    fr_call(x, 0x431a0u, side_guard_command);
    x->cpu->ip = 0x41280u;
    fr_call(x, 0x431f0u, side_update_guard_counter);
}

/* 0x41398: keep the defensive state while no rank change or
 * pending phrase asks for another action. */
static int32_t side_defense_remaining(fr_ctx *x)
{
    const uint32_t rival = opponent(x);
    return (int32_t)fr_ldos(x, rival + 0x80cu) -
           (int32_t)fr_ldos(x, rival + 0x1aau);
}

/* The rank table dispatch updates r3 when it reads the flag word or
 * queues a phrase; those values feed the next rank comparison. */
static void side_rank_action(fr_ctx *x, uint32_t first_table, uint32_t variant,
                             const uint32_t returns[4])
{
    const uint32_t state = ai(x);
    uint32_t selector = fr_ldob(x, state + 0xb2u);
    fr_n(x, 1u);
    for (unsigned i = 0u; i < 4u; ++i) {
        if (i < 3u) {
            fr_cmpo(x, i, selector);
            fr_n(x, 1u);
            if (selector != i) continue;
        }
        selector = fr_ld(x, state + 0x40u);
        if (side_take_new_action(x)) {
            const uint32_t table = first_table + 0x40u * i;
            const uint32_t character = fr_ldob(x, state + 0xafu) & 15u;
            selector = fr_ldob(x, table + 4u * character + variant);
            side_queue_action(x, table, 4u, variant, returns[i]);
        }
    }
}

static void side_hold_defense(fr_ctx *x)
{
    const int32_t remaining = side_defense_remaining(x);
    const uint32_t mode = fr_ld(x, 0x500068u);
    const int expanded = (mode & (1u << 20u)) != 0u;
    const int32_t scale = expanded ? 2 : 1;
    int near = 1;

    fr_n(x, 8u + (unsigned)expanded);
    if (remaining > 14 * scale) {
        fr_n(x, 5u + (unsigned)expanded);
        if (remaining >= 26 * scale) {
            fr_cmpi(x, (uint32_t)remaining, (uint32_t)(26 * scale));
            return;
        }
        near = (fr_ld(x, own(x) + 0x1a4u) & 8u) != 0u;
        fr_n(x, 2u);
    }
    const float distance = fr_f(fr_ld(x, own(x) + 0x5f4u));
    const int close = distance < fr_f(0x3fb33333u);
    uint32_t variant = fr_ldos(x, ai(x) + 0x80u) & (near ? 1u : 3u);
    static const uint32_t near_returns[] = {0x416c0u, 0x41744u, 0x417c8u, 0x41848u};
    static const uint32_t far_returns[] = {0x4148cu, 0x41510u, 0x41594u, 0x41614u};
    fr_n(x, 6u);
    if (!close) {
        variant = (variant & 1u) + 2u;
        fr_n(x, near ? 1u : 2u);
    }
    side_rank_action(x, near ? 0x3ca94u : 0x3cb94u,
                     variant, near ? near_returns : far_returns);
}

/* Choose a delayed defense from the rank/pressure tables. A high
 * random roll selects the generic capped reaction instead. */
static void side_delay_action(fr_ctx *x)
{
    const uint32_t state = ai(x);
    const uint32_t roll = fr_ldob(x, state + 0xb1u);
    fr_st(x, 0x5001c0u, fr_ld(x, 0x5001c0u) + 1u);
    fr_cmpi(x, roll, 240u);
    fr_n(x, 7u);
    if (roll >= 240u) {
        if (side_take_new_action(x)) {
            const uint32_t character = fr_ldob(x, state + 0xafu);
            const uint32_t cap = fr_ldob(x, 0x436fcu + character);
            uint32_t reaction = fr_ldos(x, state + 0x80u) & 127u;
            fr_cmpi(x, cap, reaction);
            fr_n(x, 8u);
            if (reaction > cap) {
                reaction = cap;
                fr_n(x, 1u);
            }
            side_reset_command(x, reaction);
        }
        return;
    }

    const uint32_t variant = fr_ldos(x, state + 0x80u) & 3u;
    static const uint32_t returns[] = {0x41fd8u, 0x4205cu, 0x420e0u, 0x42160u};
    fr_n(x, 2u);
    side_rank_action(x, 0x3ce74u, variant, returns);
}

/* Steps on the measured branch to the common distance gate at 0x41a24.
 * A zero means the earlier opponent-motion reaction body would run. */
static unsigned side_reaction_gate_steps(fr_ctx *x, unsigned *motion_steps)
{
    const uint32_t state = ai(x);
    const uint32_t rival = opponent(x);
    const uint32_t id = fr_ldob(x, state + 0xafu) & 15u;
    const float distance = fr_f(fr_ld(x, own(x) + 0x5f4u));
    const float threshold = fr_f(fr_ld(x, 0x4369cu + 4u * id));
    const uint32_t options = fr_ld(x, 0x50016cu);
    unsigned steps = 3u;

    if (fr_ldob(x, options + 0x3351u) & (1u << 6u)) {
        steps += 2u;
        if (fr_ld(x, rival) & (1u << 29u)) {
            steps += 2u;
            if (fr_ld(x, rival + 0x1a4u) & (1u << 8u))
                return steps;
        }
    }
    steps += 2u;
    if (fr_ld(x, rival + 0x1a4u) & (1u << 15u))
        return steps;
    steps += 6u;
    if (distance > threshold)
        return steps;
    steps += 2u;
    if (fr_ld(x, state + 0x40u) & (1u << 9u))
        return steps;

    steps += 3u;
    if (fr_ldos(x, state + 0x8cu) >= 256u) {
        if (motion_steps != NULL) *motion_steps = steps;
        return 0u;
    }
    steps += 4u;
    const uint32_t roll = fr_ldob(x, state + 0xb1u);
    const uint32_t limit = fr_ldob(x, state + 0x63u);
    if (limit < roll)
        return steps;
    steps += 2u;
    if (fr_ldob(x, state + 0xaeu))
        return steps;
    steps += 5u;
    const int32_t motion = (int32_t)fr_ldis(x, rival + 0x5deu) -
                           (int32_t)fr_ldis(x, rival + 0x5dcu);
    if (motion <= 15) return steps;
    if (motion_steps != NULL) *motion_steps = steps;
    return 0u;
}

/* The motion gate selects a mirrored character-specific response.
 * The stronger negative-recovery response uses a separate table. */
static int side_motion_reaction_supported(fr_ctx *x)
{
    unsigned steps = 0u;
    (void)side_reaction_gate_steps(x, &steps);
    return x->status == VF2_OK && steps != 0u &&
           (int32_t)fr_ldis(x, ai(x) + 0x72u) >= -40;
}
static void side_motion_reaction(fr_ctx *x)
{
    unsigned steps = 0u;
    (void)side_reaction_gate_steps(x, &steps);
    const uint32_t side = fr_ldos(x, ai(x) + 0x80u) & 1u;
    fr_n(x, steps + 5u);
    if (side_take_new_action(x))
        side_queue_action(x, 0x3c9a4u, 2u, side, 0x41a1cu);
}

/* At mid-range or farther the AI preserves its running phrase unless
 * the appropriate reaction is fresh. The nearer declining edge returns
 * without touching the random stream. */
static int side_distant_reaction_supported(fr_ctx *x)
{
    const float distance = fr_f(fr_ld(x, own(x) + 0x5f4u));
    return distance > 2.0f && side_reaction_gate_steps(x, NULL) != 0u;
}

static void side_distant_reaction(fr_ctx *x)
{
    const uint32_t state = ai(x);
    const uint32_t distance = fr_ld(x, own(x) + 0x5f4u);
    const int far = fr_f(distance) > 4.0f;
    const unsigned steps = side_reaction_gate_steps(x, NULL);
    if (!far) {
        const uint32_t id = fr_ldob(x, state + 0xafu) & 15u;
        const uint32_t threshold = fr_ld(x, 0x4369cu + 4u * id);
        fr_cmpr(x, distance, threshold);
        fr_n(x, steps + 12u);
        if (x->cpu->compare_result == VF2_I960_COMPARE_LESS) return;
    } else {
        fr_n(x, steps + 7u);
    }

    const uint32_t flags = fr_ld(x, state + 0x40u);
    fr_n(x, 2u);
    if (fr_bit(x, far ? 6u : 7u, flags)) return;
    fr_n(x, 1u);
    if (side_take_new_action(x))
        side_queue_action(x, 0x3cd74u, 4u, far ? 3u : 0u, far ? 0x41c0cu : 0x41b7cu);
}

static int side_close_reaction_supported(fr_ctx *x)
{
    const float distance = fr_f(fr_ld(x, own(x) + 0x5f4u));
    return distance >= 0.0f && distance <= 2.0f && side_reaction_gate_steps(x, NULL) != 0u;
}

/* At the close range gate, a fresh reaction queues the first entry from
 * the character's pair of input phrases and advances the original RNG. */
static void side_close_reaction(fr_ctx *x)
{
    const uint32_t flags = fr_ld(x, ai(x) + 0x40u);

    fr_n(x, side_reaction_gate_steps(x, NULL) + 6u);
    if (fr_bit(x, 4u, flags)) return;
    fr_n(x, 1u);
    if (side_take_new_action(x))
        side_queue_action(x, 0x3cdb4u, 2u, 0u, 0x41aecu);
}

/* This defense only proceeds once the delay has expired and the
 * opponent's recovery is inside the current timing window. */
static int side_recovery_delay_supported(fr_ctx *x)
{
    const uint32_t state = ai(x);
    if (fr_ld(x, state + 0x40u) & 0x800u) return 0;
    if (fr_ldos(x, state + 0x90u) != 0u) return x->status == VF2_OK;
    const uint32_t rival = opponent(x);
    if (!(fr_ld(x, rival + 0x1a4u) & 1u) ||
        fr_ldos(x, rival + 0x1a8u) == 108u) return 0;
    const int32_t remaining = (int32_t)fr_ldos(x, rival + 0x80cu) -
                              (int32_t)fr_ldos(x, rival + 0x1aau);
    const int32_t window = (fr_ld(x, 0x500068u) & (1u << 20u)) ? 18 : 9;
    return x->status == VF2_OK && remaining >= window;
}

static void side_recovery_delay(fr_ctx *x)
{
    const uint32_t delay = fr_ldos(x, ai(x) + 0x90u);
    fr_cmpo(x, 0u, delay);
    fr_n(x, 4u);
    if (delay != 0u) return;

    const uint32_t rival = opponent(x);
    const uint32_t extended = fr_ld(x, 0x500068u) & (1u << 20u);
    const uint32_t remaining = fr_ldos(x, rival + 0x80cu) -
                               fr_ldos(x, rival + 0x1aau);
    fr_cmpi(x, remaining, extended ? 18u : 9u);
    fr_n(x, extended ? 13u : 12u);
}

vf2_status fr_side_action_step(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    uint32_t *r = cpu->registers;
    const uint32_t state = ai(&x);

    if (cpu->local_frame_depth < 2u ||
        cpu->local_frames[cpu->local_frame_depth - 1u].registers[2] != 0x3d49cu)
        return VF2_ERROR_UNSUPPORTED;

    if (cpu->ip == 0x3d540u) {
        const uint32_t action = fr_ldob(&x, state + 0xa3u) & 31u;
        const uint32_t target = fr_ld(&x, 0x3d35cu + 4u * action);
        fr_body act = NULL;

        if (target == 0x3fe64u && fr_ldob(&x, state + 0xb2u) < 4u &&
            (fr_ld(&x, state + 0x40u) & 0x800u) == 0u) act = side_start_attack;
        if (target == 0x42ed4u) act = side_start_approach;
        if (target == 0x42ed0u) act = side_idle_action;
        if (target == 0x422d4u && side_react_action_supported(&x)) act = side_react_action;
        if (target == 0x411ecu) act = side_start_crouch;
        if (target == 0x411f4u) act = side_guard_defensive;
        if (target == 0x401ccu && side_recovery_delay_supported(&x)) act = side_recovery_delay;
        if (target == 0x40a10u) act = side_start_fixed_action;
        if (target == 0x42fbcu) act = side_start_close_or_default;
        if (target == 0x41da4u) act = side_defense_table;
        if (target == 0x41f28u) act = side_delay_action;
        if (target == 0x41878u && side_distant_reaction_supported(&x)) act = side_distant_reaction;
        if (target == 0x41878u && side_close_reaction_supported(&x)) act = side_close_reaction;
        if (target == 0x41878u && side_motion_reaction_supported(&x)) act = side_motion_reaction;
        if (target == 0x41398u) act = side_hold_defense;
        if (act == NULL || x.status != VF2_OK) return VF2_ERROR_UNSUPPORTED;
        r[3] = action;
        r[4] = target;
        cpu->ip = 0x3d554u;
        fr_n(&x, 3u);
        fr_call(&x, target, act);
        return x.status;
    }
    if (cpu->ip != 0x3d554u) return VF2_ERROR_UNSUPPORTED;

    r[15] = fr_ld(&x, state + 0x40u);
    fr_n(&x, 2u);
    if (!fr_bit(&x, 0u, r[15])) {
        cpu->ip = 0x3d560u;
        fr_call(&x, 0x4332cu, side_write_phrase);
    }
    if (x.status != VF2_OK) return x.status;
    fr_n(&x, 1u);
    x.status = vf2_i960_cpu_return_procedure(cpu, m);
    if (x.status != VF2_OK) return x.status;
    FR_G(&x, 7) = fr_ld(&x, r[1] - 4u);
    FR_G(&x, 8) = fr_ld(&x, r[1] - 8u);
    r[1] -= 8u;
    fr_n(&x, 5u);
    if (x.status != VF2_OK) return x.status;
    return vf2_i960_cpu_return_procedure(cpu, m);
}
