/* Transfer evaluated animation curves into the fighter's joint arrays
 * and update the derived tracking point for the active match. */
#include "fight_frame_internal.h"

static void copy_joint(fr_ctx *x, uint32_t *source, uint32_t target, int packed)
{
    for (unsigned i = 0u; i < 3u; ++i) {
        const uint32_t value = fr_ld(x, *source + 4u * i);
        if (packed)
            fr_stos(x, target + 2u * i, value);
        else
            fr_st(x, target + 4u * i, value);
    }
    *source += 12u;
}

/* Apply the packed angular deltas and the matching 24 float channels.
 * Each delta is indexed at its original four-byte stride. */
static void blend_transition(fr_ctx *x, uint32_t delta, uint32_t table, uint32_t tick)
{
    const uint32_t player = FR_G(x, 7);
    for (unsigned channel = 0u; channel < 36u; ++channel)
        fr_stos(x, player + 0xbe8u + 2u * channel,
                fr_ldis(x, delta + 4u * channel) * tick);
    fr_fifo(x, 0x0b801717u);
    fr_fifo(x, tick);
    const uint32_t weight = fr_fifo_read(x);
    for (unsigned channel = 0u; channel < 24u; ++channel) {
        const uint32_t dest = table + 0x720u + 4u * channel;
        const uint32_t change = fr_ld(x, delta + 144u + 4u * channel);
        fr_st(x, dest, fr_addr(fr_ld(x, dest), fr_mulr(weight, change)));
    }
    fr_n(x, 36u * 7u + 6u + 24u * 9u + 1u);
}

/* Ground-constrained transitions follow the stage floor, rather than
 * letting the authored joint heights clip through it. */
static void clamp_animated_height(fr_ctx *x, uint32_t player, uint32_t table)
{
    const uint32_t delta = fr_subr(fr_ld(x, table + 0x724u),
                                   fr_ld(x, player + 0x1cu));
    const uint32_t xmag = fr_ld(x, player + 0x18u) & 0x7fffffffu;
    const uint32_t zmag = fr_ld(x, player + 0x20u) & 0x7fffffffu;
    const uint32_t bound = fr_ld(x, 0x50a00cu);
    uint32_t floor = fr_ld(x, 0x50a010u);
    fr_n(x, 13u);
    if ((int32_t)xmag < (int32_t)bound) {
        fr_n(x, 2u);
        if ((int32_t)zmag < (int32_t)bound) {
            floor = 0u;
            fr_n(x, 1u);
        }
    }
    floor = fr_addr(0x3dcccccdu, floor);
    for (unsigned i = 0u; i < 7u; ++i) {
        const uint32_t dest = table + 0x730u + 12u * i;
        const uint32_t height = fr_ld(x, dest);
        const uint32_t adjusted = fr_addr(height, delta);
        if (fr_f(floor) > fr_f(adjusted)) {
            fr_st(x, dest, fr_addr(height, fr_subr(adjusted, floor)));
            fr_n(x, 3u);
        }
        fr_n(x, 7u);
    }
}

vf2_status fr_active_animation_apply(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t player, rival, flags, counter, blend, action, phase, mode;
    uint32_t source, table, target[4], action_tick, clock, end, pivot, transition;
    int blend_in, blend_out;

    if (!machine || !cpu || cpu->ip != 0x28274u ||
        (cpu->local_frame_depth != 5u &&
         !(cpu->local_frame_depth == 4u && fr_replay_curve_address(cpu))))
        return VF2_ERROR_UNSUPPORTED;
    player = FR_G(&x, 7);
    rival = FR_G(&x, 8);
    flags = fr_ld(&x, player);
    counter = fr_ldos(&x, player + 0x1aau);
    blend = fr_ldob(&x, player + 0xbddu);
    action = fr_ldos(&x, player + 0x1a8u);
    phase = fr_ld(&x, 0x500034u);
    mode = fr_ld(&x, player + 0x1a4u);
    action_tick = fr_ld(&x, player + 0x804u);
    clock = (action_tick & 0x20010u) != 0u ?
                fr_ldos(&x, player + 0xbe2u) + 1u : counter;
    end = fr_ldos(&x, player + 0xbdeu);
    pivot = fr_ldos(&x, player + 0xbe0u);
    transition = fr_ldob(&x, player + 0xbe5u);
    table = fr_ld(&x, player + 0xbd8u);
    blend_in = blend != 0u && blend != 2u && clock < end;
    blend_out = blend >= 2u && !blend_in && pivot < counter;

    /* The second frame can initialize extra constraints for three
     * opponent types. A fresh blend-out also prepares the delta table. */
    if (x.status != VF2_OK || !player || !rival ||
        (blend_out && !(transition & 1u)) ||
        (counter == 2u && (fr_ldob(&x, rival + 0x1b1u) == 10u ||
                           fr_ldob(&x, rival + 0x1b1u) == 6u ||
                           fr_ldob(&x, rival + 0x1b1u) == 8u)) ||
        fr_ld(&x, player + 0xc34u) != 0u ||
        action == (27u << 3u) || action == 0x519u || !table ||
        cpu->registers[6] != table || x.status != VF2_OK)
        return VF2_ERROR_UNSUPPORTED;

    source = table + 0x690u;
    for (unsigned i = 0u; i < 4u; ++i)
        target[i] = player + fr_ld(&x, 0x29714u + 4u * i);
    if (x.status != VF2_OK)
        return x.status;

    FR_G(&x, 6) = clock;
    if ((action_tick & 0x20010u) != 0u) {
        fr_stos(&x, player + 0xbe2u, clock);
        fr_n(&x, 3u);
    }

    if (blend_in) {
        FR_G(&x, 6) = end - clock;
        fr_n(&x, 14u);
        blend_transition(&x, table, table, FR_G(&x, 6));
        fr_n(&x, 2u);
    } else if (blend_out) {
        const uint32_t tick = counter - pivot;
        FR_G(&x, 6) = tick;
        if (tick == end - 1u) {
            transition |= 2u;
            fr_n(&x, 1u);
        }
        fr_stob(&x, player + 0xbe5u, transition);
        fr_n(&x, blend == 2u ? 22u : 24u);
        blend_transition(&x, table + 0xf0u, table, tick);
        fr_n(&x, 2u);
    } else {
        fr_n(&x, blend == 0u ? 7u : blend <= 2u ? 12u : 14u);
        for (unsigned i = 0u; i < 18u; ++i)
            fr_st(&x, player + 0xbe8u + 4u * i, 0u);
        fr_n(&x, 25u);
    }
    /* Most frames reach 0x28520 via a five-step conditional. The
     * first frame skips to it after only two steps. */
    fr_n(&x, counter < 2u ? 2u : counter == 2u ? 10u : 5u);
    if (counter == 2u)
        fr_st(&x, player + 0xc34u, 0u);
    if (flags & 4u)
        clamp_animated_height(&x, player, table);

    for (unsigned i = 0u; i < 4u; ++i)
        copy_joint(&x, &source, target[i], 1);
    copy_joint(&x, &source, player + 0x140u, 1);
    for (unsigned i = 0u; i < 7u; ++i)
        copy_joint(&x, &source, player + 0xba8u + 6u * i, 1);
    copy_joint(&x, &source, player + 0x80u, 0);
    for (unsigned i = 0u; i < 7u; ++i)
        copy_joint(&x, &source, player + 0xb00u + 12u * i, 0);
    FR_G(&x, 5) = player + 0xb54u;
    fr_n(&x, 148u);

    fr_n(&x, 3u);
    if (phase > 6u) {
        fr_n(&x, 3u);
        if (!(phase & 0x3f0000u)) {
            fr_n(&x, 4u);
            if (!(flags & (5u << 21u))) {
                fr_n(&x, 4u);
                if (!(mode & 0x6c111u)) {
                    fr_fifo(&x, 0x31806363u);
                    for (unsigned i = 0u; i < 3u; ++i)
                        fr_fifo(&x, fr_ld(&x, player + 0x18u + 4u * i));
                    fr_fifo(&x, fr_ldis(&x, player + 0x26u));
                    for (unsigned i = 0u; i < 3u; ++i)
                        fr_fifo(&x, fr_ld(&x, rival + 0x20cu + 4u * i));
                    for (unsigned i = 0u; i < 3u; ++i)
                        fr_st(&x, player + 0xb0cu + 4u * i, fr_fifo_read(&x));
                    fr_n(&x, 9u);
                }
            }
        }
    }
    fr_cmpo(&x, 0x519u, action);
    fr_n(&x, 7u);
    if (x.status != VF2_OK)
        return x.status;
    return vf2_i960_cpu_return_procedure(cpu, machine);
}
