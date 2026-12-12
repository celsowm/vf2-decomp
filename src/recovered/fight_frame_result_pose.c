/* End-of-replay handoff: seed each result slot, restore the selected
 * recorded fighter, and select the next animation from the result tables. */
#include "fight_frame_internal.h"

#define RECORD_RING UINT32_C(0x00535000)
#define RECORD_LAST 0xa9u

/* Pick this side's result animation. The stored halfword is the animation
 * index; the full action word drives the next pose task. */
static void result_winner_action(fr_ctx *x, uint32_t player)
{
    const uint32_t tables = 0x0201cb9cu;
    const uint32_t character = fr_ldob(x, player + 0x1b1u);
    uint32_t action = 0u, mode, buttons;
    int special = 0;

    mode = fr_ldob(x, 0x500050u);
    fr_cmpo(x, 0u, mode);
    fr_n(x, 4u);
    if (!mode) {
        const uint32_t target = fr_ldos(x, 0x5000a0u);
        const uint32_t current = fr_ldos(x, player + 0x1acu);
        action = fr_ldos(x, fr_ld(x, tables + 12u) + character * 2u);
        fr_cmpo(x, target, current);
        special = target == current;
        fr_n(x, 5u);
    }
    if (!special) {
        const uint32_t elapsed = fr_ldos(x, 0x500028u) >> 6u;
        const uint32_t third = fr_ldob(x, 0x500090u) / 3u;

        action = fr_ldos(x, fr_ld(x, tables) + character * 2u);
        fr_cmpo(x, elapsed, third);
        fr_n(x, 7u);
        if (elapsed >= third) {
            action = fr_ldos(x, fr_ld(x, tables + 4u) + character * 2u);
            fr_cmpo(x, elapsed, third * 2u);
            fr_n(x, 4u);
            if (elapsed >= third * 2u) {
                action = fr_ldos(x, fr_ld(x, tables + 8u) + character * 2u);
                fr_n(x, 2u);
            }
        }
    }
    fr_n(x, 2u);
    if (!fr_bit(x, 1u, fr_ld(x, 0x500068u))) {
        fr_cmpo(x, 0x3c9u, action);
        fr_n(x, 2u);
        if (action == 0x3c9u) {
            action = 0x3c8u;
            fr_n(x, 2u);
        } else {
            fr_cmpo(x, 0x3ccu, action);
            fr_n(x, 2u);
            if (action == 0x3ccu) {
                action = 0x3d5u;
                fr_n(x, 2u);
            }
        }
    }
    buttons = fr_ld(x, 0x500700u);
    mode = fr_ldob(x, player + 4u);
    fr_cmpo(x, 1u, mode);
    fr_n(x, 4u);
    buttons = (buttons >> (mode == 1u ? 16u : 8u)) & 7u;
    if (mode == 1u) fr_n(x, 1u);
    fr_cmpo(x, 0u, buttons);
    fr_n(x, 2u);
    if (buttons) {
        unsigned table = 0u;
        fr_n(x, 3u);
        if (!fr_bit(x, 2u, buttons)) {
            table = 1u;
            fr_n(x, 3u);
            if (!fr_bit(x, 0u, buttons)) {
                table = 2u;
                fr_n(x, 2u);
            }
        }
        action = fr_ldos(x, fr_ld(x, tables + table * 4u) + character * 2u);
    }
    FR_G(x, 0) = action;
    fr_stos(x, player + 0x1a8u, action);
    fr_stos(x, 0x500228u, action);
    fr_st(x, player + 0x198u, action);
    fr_stos(x, player + 0x1aau, 1u);
    fr_n(x, 7u);
}

static void result_other_action(fr_ctx *x, uint32_t player)
{
    const uint32_t last = fr_ldos(x, player + 0x1acu);
    uint32_t action;

    fr_cmpo(x, 0u, last);
    fr_n(x, 2u);
    if (!last) return;
    fr_n(x, 2u);
    if (fr_bit(x, 14u, fr_ld(x, player + 0x1a4u))) return;
    action = fr_ld(x, 0x0201cc04u + 4u * fr_ldob(x, player + 0x1b1u));
    FR_G(x, 0) = action;
    fr_stos(x, player + 0x1a8u, action);
    fr_st(x, player + 0x802u, 0u);
    fr_st(x, player + 0x198u, action);
    fr_stos(x, player + 0x1aau, 1u);
    fr_n(x, 9u);
}

vf2_status fr_result_select_pose(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t first, second, player, flags, mode;
    const int first_side = cpu != NULL && cpu->ip == 0x3b038u;
    int ready, other;
    uint32_t after;
    vf2_status status;

    if (machine == NULL || cpu == NULL || cpu->local_frame_depth != 2u ||
        (!first_side && cpu->ip != 0x3b0a0u))
        return VF2_ERROR_UNSUPPORTED;
    first = fr_ld(&x, 0x500804u);
    second = fr_ld(&x, 0x500808u);
    if (x.status != VF2_OK || !first || !second || first == second)
        return VF2_ERROR_UNSUPPORTED;
    player = first_side ? first : second;
    FR_G(&x, 7) = player;
    FR_G(&x, 8) = first_side ? second : first;
    if (first_side) FR_G(&x, 6) = fr_ld(&x, 0x500814u);
    flags = fr_ld(&x, player);
    fr_n(&x, first_side ? 6u : 5u);
    ready = fr_bit(&x, 0u, flags);
    if (!ready) {
        mode = fr_ld(&x, player + 0x1a4u);
        fr_n(&x, 2u);
        ready = fr_bit(&x, 9u, mode);
        if (!ready) {
            mode &= 0x004c9114u;
            fr_cmpo(&x, 0u, mode);
            fr_n(&x, 3u);
            ready = mode == 0u;
        }
    }
    if (ready) {
        fr_st(&x, FR_G(&x, 13) + 0xcu, first_side ? 0x3b130u : 0x3b1dcu);
        mode = fr_ldob(&x, 0x500065u);
        other = mode == (first_side ? 1u : 0u);
        fr_cmpo(&x, first_side ? 1u : 0u, mode);
        fr_n(&x, 5u);
        after = first_side ? (other ? 0x3b09cu : 0x3b094u)
                           : (other ? 0x3b0fcu : 0x3b0f4u);
        status = vf2_i960_cpu_enter_procedure(cpu, other ? 0x3b378u : 0x3b278u, after);
        if (status != VF2_OK) return status;
        if (other) result_other_action(&x, player);
        else result_winner_action(&x, player);
        fr_n(&x, 1u);
        if (x.status != VF2_OK) return x.status;
        status = vf2_i960_cpu_return_procedure(cpu, machine);
        if (status != VF2_OK) return status;
        if (!other) fr_n(&x, 1u);
    }
    fr_n(&x, 1u);
    return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
}

/* The two result slots inherit the replay cursor and bounds, then optionally
 * restore the selected fighter from the replay's terminal record. */
vf2_status fr_result_prepare_pose(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    static const uint32_t fields[] = {0x40u, 0x6cu, 0x70u, 0x7cu, 0x74u, 0x78u};
    fr_ctx x = {machine, cpu, VF2_OK};
    const uint32_t entry = cpu == NULL ? 0u : cpu->ip;
    const int first = entry == 0x3aed0u || entry == 0x3af78u;
    const int tail = entry == 0x3af78u || entry == 0x3b014u;
    uint32_t *r;
    uint32_t player_slot, player, rival, replay, camera = 0u, flags;
    uint32_t next;

    if (machine == NULL || cpu == NULL || cpu->local_frame_depth != 2u ||
        (!first && entry != 0x3af9cu && !tail) ||
        cpu->local_frames[1].registers[2] != 0x10dccu)
        return VF2_ERROR_UNSUPPORTED;
    r = cpu->registers;
    player_slot = first ? 0x500804u : 0x500808u;
    player = fr_ld(&x, player_slot);
    rival = fr_ld(&x, first ? 0x500808u : 0x500804u);
    replay = fr_ld(&x, 0x500860u);
    if (first && !tail) camera = fr_ld(&x, 0x500814u);
    if (x.status != VF2_OK || !player || !rival || (!tail && !replay) ||
        (first && !tail && !camera))
        return VF2_ERROR_UNSUPPORTED;
    if (!tail) {
        FR_G(&x, 7) = player;
        FR_G(&x, 8) = rival;
        r[3] = replay;
        for (unsigned i = 0u; i < sizeof(fields) / sizeof(fields[0]); ++i)
            fr_st(&x, FR_G(&x, 13) + fields[i], fr_ld(&x, replay + fields[i]));
        fr_stob(&x, first ? 0x50022eu : 0x50022fu, 0u);
        if (first) fr_stos(&x, 0x500228u, 0u);
        fr_stos(&x, first ? 0x50022au : 0x50022cu, 0u);
        fr_n(&x, first ? 21u : 19u);
        if (first) {
            FR_G(&x, 6) = camera;
            fr_stob(&x, camera + 0x40u, 7u);
            flags = fr_ld(&x, 0x500068u);
            fr_n(&x, 5u);
            if (!fr_bit(&x, 1u, flags)) {
                fr_stob(&x, camera + 0x40u, 5u);
                fr_n(&x, 2u);
            }
        }
        FR_G(&x, 0) = first ? 0u : 0x30u;
        FR_G(&x, 1) = replay;
        r[15] = fr_ld(&x, replay + 0x80u);
        fr_n(&x, 4u);
        if (fr_bit(&x, first ? 0u : 1u, r[15])) {
            if (x.status != VF2_OK) return x.status;
            fr_n(&x, 1u);
            return vf2_i960_cpu_enter_procedure(cpu, 0x3ac10u, first ? 0x3af78u : 0x3b014u);
        }
    }
    r[3] = player;
    r[15] = fr_ld(&x, player) | UINT32_C(0x80000000);
    fr_st(&x, player, r[15]);
    next = first ? 0x3b038u : 0x3b0a0u;
    r[15] = next;
    fr_st(&x, FR_G(&x, 13) + 0xcu, next);
    fr_n(&x, 7u);
    cpu->ip = next;
    return x.status;
}

/* Restore the recorded animation inputs. The animation subroutines remain
 * visible as individual calls; no pose is synthesized at this boundary. */
vf2_status fr_result_restore_pose(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r, player, replay, resume, index, record, at;
    const uint32_t entry = cpu == NULL ? 0u : cpu->ip;

    if (machine == NULL || cpu == NULL || cpu->local_frame_depth != 3u)
        return VF2_ERROR_UNSUPPORTED;
    resume = cpu->local_frames[2].registers[2];
    if (resume != 0x3af78u && resume != 0x3b014u &&
        resume != 0x3abe0u && resume != 0x3abf8u)
        return VF2_ERROR_UNSUPPORTED;

    r = cpu->registers;
    player = FR_G(&x, 7);
    switch (entry) {
    case 0x3ac10u:
        replay = FR_G(&x, 1);
        at = FR_G(&x, 0);
        index = fr_ld(&x, replay + 0x70u);
        if (x.status != VF2_OK || !replay || !player || index > RECORD_LAST ||
            (at != 0u && at != 0x30u))
            return VF2_ERROR_UNSUPPORTED;
        r[9] = fr_ldos(&x, player + 0x1a8u);
        r[5] = index;
        r[13] = 0x60u;
        r[6] = index * r[13];
        r[4] = RECORD_RING + r[6];
        record = r[4] + at;
        for (unsigned i = 0u; i < 3u; ++i)
            fr_st(&x, player + 0x18u + i * 4u, fr_ld(&x, record + 4u + i * 4u));
        fr_st(&x, player, fr_ld(&x, record));
        fr_stos(&x, player + 0x26u, fr_ldos(&x, record + 0x20u));
        fr_st(&x, player + 0x1a4u, fr_ld(&x, record + 0x10u));
        r[7] = fr_ldos(&x, record + 0x22u);
        r[8] = fr_ldos(&x, record + 0x24u);
        fr_st(&x, FR_G(&x, 13) + 0x18u, fr_ld(&x, record + 4u));
        fr_st(&x, FR_G(&x, 13) + 0x1cu, fr_ld(&x, record + 8u));
        r[15] = fr_ld(&x, player) | UINT32_C(0x80000000);
        fr_st(&x, player, r[15]);
        FR_G(&x, 0) = fr_ldos(&x, player + 0x1a8u);
        fr_stos(&x, player + 0x1a8u, r[7]);
        fr_stos(&x, player + 0x1aau, r[8]);
        fr_cmpo(&x, 0u, r[7]);
        fr_n(&x, 30u);
        cpu->ip = 0x3acd0u;
        if (r[7]) {
            fr_cmpo(&x, r[7], FR_G(&x, 0));
            fr_n(&x, 1u);
            cpu->ip = 0x3acc4u;
            if (r[7] != FR_G(&x, 0)) {
                FR_G(&x, 0) = r[7];
                fr_n(&x, 1u);
                cpu->ip = 0x3acbcu;
            }
        }
        break;
    case 0x3acbcu: case 0x3acc0u: case 0x3acc4u: case 0x3acc8u: case 0x3acccu: {
        static const uint32_t children[] = {0x1a1e4u, 0x26ef0u, 0x27130u, 0x27ce0u, 0x16504u};
        fr_n(&x, 1u);
        return vf2_i960_cpu_enter_procedure(cpu, children[(entry - 0x3acbcu) / 4u], entry + 4u);
    }
    case 0x3acd0u:
        r[15] = fr_ld(&x, player + 0x1a4u) & ~UINT32_C(0x80);
        fr_st(&x, player + 0x1a4u, r[15]);
        FR_G(&x, 2) = r[7];
        FR_G(&x, 3) = r[8];
        fr_n(&x, 6u);
        return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
    default:
        return VF2_ERROR_UNSUPPORTED;
    }
    return x.status;
}

uint32_t fr_result_pose_child_return(const vf2_i960_cpu *cpu)
{
    uint32_t resume, child;

    if (cpu == NULL || cpu->local_frame_depth != 4u)
        return 0u;
    resume = cpu->local_frames[2].registers[2];
    if (resume != 0x3af78u && resume != 0x3b014u &&
        resume != 0x3abe0u && resume != 0x3abf8u)
        return 0u;
    child = cpu->local_frames[3].registers[2];
    switch (child) {
    case 0x3acc0u: return cpu->ip == 0x1a1e4u ? child : 0u;
    case 0x3acc4u: return cpu->ip == 0x26ef0u ? child : 0u;
    case 0x3acc8u: return cpu->ip == 0x27130u ? child : 0u;
    case 0x3acccu: return cpu->ip == 0x27ce0u ? child : 0u;
    case 0x3acd0u: return cpu->ip == 0x16504u ? child : 0u;
    default: return 0u;
    }
}
