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

vf2_status fr_active_animation_apply(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t player, rival, flags, counter, blend, action, phase, mode;
    uint32_t source, target[4];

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
    /* Other flag and blend modes use additional transition curves. */
    if (x.status != VF2_OK || !player || !rival || counter <= 2u || blend > 1u ||
        (blend == 1u && fr_ldos(&x, player + 0xbdeu) > counter) ||
        (fr_ld(&x, player + 0x804u) & 0x20010u) != 0u ||
        fr_ld(&x, player + 0xc34u) != 0u || (flags & 4u) != 0u ||
        action == (27u << 3u) || action == 0x519u)
        return VF2_ERROR_UNSUPPORTED;

    source = fr_ld(&x, player + 0xbd8u) + 0x690u;
    for (unsigned i = 0u; i < 4u; ++i)
        target[i] = player + fr_ld(&x, 0x29714u + 4u * i);
    if (x.status != VF2_OK)
        return x.status;

    FR_G(&x, 6) = counter;
    fr_n(&x, blend == 1u ? 12u : 7u);

    /* Clear the 36 packed transition offsets before applying this pose. */
    for (unsigned i = 0u; i < 18u; ++i)
        fr_st(&x, player + 0xbe8u + 4u * i, 0u);
    fr_n(&x, 30u);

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
