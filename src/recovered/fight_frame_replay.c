/* The playback side of the fight recorder: apply both recorded poses,
 * keep the replay clock in sync, and publish the exit to the scheduler. */
#include "fight_frame_internal.h"

#define RECORD_RING UINT32_C(0x00535000)
#define RECORD_LAST 0xa9u

/* 0x3aadc drives the recorded positions of both fighters. The two
 * applications use bal: the outer task's locals are live across them. */
static void swap_replay_lane(fr_ctx *x)
{
    x->cpu->registers[15] = FR_G(x, 8);
    FR_G(x, 8) = FR_G(x, 7);
    FR_G(x, 7) = x->cpu->registers[15];
}

static uint32_t advance_replay_cursor(fr_ctx *x, uint32_t *r, uint32_t task)
{
    r[5] = fr_ld(x, task + 0x6cu);
    r[6] = fr_ld(x, task + 0x70u);
    r[15] = fr_ld(x, 0x500068u);
    fr_n(x, 4u);
    if (fr_bit(x, 17u, r[15])) {
        r[14] = fr_ldos(x, 0x500092u);
        fr_n(x, 2u);
        if (fr_bit(x, 0u, r[14])) goto compare_cursor;
    }
    ++r[5];
    r[15] = RECORD_LAST;
    fr_cmpo(x, r[5], r[15]);
    fr_n(x, 3u);
    if (r[5] > r[15]) {
        r[5] = 0u;
        fr_n(x, 1u);
    }
compare_cursor:
    fr_cmpo(x, r[5], r[6]);
    fr_n(x, 1u);
    if (r[5] == r[6]) return 0x3ac04u;

    fr_st(x, task + 0x6cu, r[5]);
    r[15] = fr_ld(x, 0x508000u);
    fr_n(x, 3u);
    if (fr_bit(x, 2u, r[15])) return 0x3abd0u;
    r[15] = fr_ld(x, 0x500068u);
    fr_n(x, 2u);
    if (fr_bit(x, 17u, r[15])) return 0x3abd0u;

    r[3] = fr_ld(x, 0x500704u);
    r[15] = fr_ldob(x, 0x50002bu);
    r[14] = 12u;
    fr_cmpo(x, r[14], r[15]);
    fr_n(x, 4u);
    if (r[14] == r[15]) return 0x3abd0u;
    r[14] = 13u;
    fr_cmpo(x, r[14], r[15]);
    fr_n(x, 2u);
    if (r[14] == r[15]) return 0x3abd0u;
    r[14] = fr_ldob(x, 0x50004cu);
    fr_cmpo(x, 1u, r[14]);
    fr_n(x, 2u);
    if (r[14] != 1u) {
        fr_n(x, 1u);
        if (fr_bit(x, 4u, r[3])) return 0x3ac04u;
    }
    r[14] = fr_ldob(x, 0x50004cu);
    fr_cmpo(x, 0u, r[14]);
    fr_n(x, 2u);
    if (r[14] == 0u) return 0x3abd0u;
    fr_n(x, 1u);
    return fr_bit(x, 5u, r[3]) ? 0x3ac04u : 0x3abd0u;
}

static void blend_replay_position(fr_ctx *x, uint32_t *r)
{
    for (unsigned i = 0u; i < 3u; ++i) {
        r[12u + i] = fr_ld(x, r[4] + 4u + i * 4u);
        r[8u + i] = fr_ld(x, r[7] + 0x18u + i * 4u);
        r[12u + i] = fr_mulr(r[11], fr_addr(r[8u + i], r[12u + i]));
    }
    for (unsigned i = 0u; i < 3u; ++i)
        fr_st(x, r[7] + 0x18u + i * 4u, r[12u + i]);
    fr_n(x, 9u);
}

static void blend_replay_heading(fr_ctx *x, uint32_t *r)
{
    r[13] = fr_ldis(x, r[4] + 0x20u);
    r[14] = (fr_ldis(x, r[7] + 0x26u) + r[13]);
    r[14] = (r[14] >> 1u) | (r[14] & UINT32_C(0x80000000));
    fr_stos(x, r[7] + 0x26u, r[14]);
    fr_n(x, 5u);
}

/* Half-speed playback averages only channels that are continuous across
 * the two recorded animation states. Joint recalculation is a separate call. */
static vf2_status replay_interpolate(fr_ctx *x, uint32_t *r)
{
    r[11] = UINT32_C(0x3f000000);
    FR_G(x, 0) = fr_ldos(x, r[7] + 0x1a8u);
    fr_cmpo(x, 0u, FR_G(x, 0));
    fr_n(x, 3u);
    x->cpu->ip = 0x3aec8u;
    if (FR_G(x, 0) == 0u) return x->status;
    FR_G(x, 1) = fr_ldos(x, r[4] + 0x22u);
    fr_cmpo(x, 0u, FR_G(x, 1));
    fr_n(x, 2u);
    if (FR_G(x, 1) == 0u) return x->status;
    fr_cmpo(x, FR_G(x, 0), FR_G(x, 1));
    fr_n(x, 1u);
    if (FR_G(x, 0) == FR_G(x, 1)) {
        r[12] = fr_ld(x, r[7] + 0x1a4u);
        r[13] = fr_ld(x, r[4] + 0x10u);
        r[6] = r[12] ^ r[13];
        fr_n(x, 4u);
        if (!fr_bit(x, 4u, r[6])) blend_replay_position(x, r);
        fr_n(x, 1u);
        if (!fr_bit(x, 6u, r[6])) blend_replay_heading(x, r);
    } else {
        r[12] = fr_ld(x, fr_ld(x, 0x0200d34cu + 4u * FR_G(x, 0)));
        r[13] = fr_ld(x, fr_ld(x, 0x0200d34cu + 4u * FR_G(x, 1)));
        r[6] = r[12] ^ r[13];
        r[15] = 0x400u;
        r[14] = r[15] & r[6];
        fr_cmpo(x, 0u, r[14]);
        fr_n(x, 8u);
        if (r[14] == 0u) {
            r[14] = fr_ld(x, r[4]);
            fr_n(x, 2u);
            if (!fr_bit(x, 2u, r[14])) blend_replay_position(x, r);
        }
        r[15] = 0x00100040u;
        r[14] = r[15] & r[6];
        fr_cmpo(x, 0u, r[14]);
        fr_n(x, 3u);
        if (r[14] == 0u) blend_replay_heading(x, r);
        fr_n(x, 1u);
    }
    r[5] = fr_ldos(x, r[4] + 0x22u);
    fr_cmpo(x, 0u, r[5]);
    fr_n(x, 2u);
    if (r[5] == 0u) return x->status;
    r[10] = FR_G(x, 7);
    FR_G(x, 7) = r[7];
    r[15] = fr_ldos(x, r[4] + 0x24u);
    r[14] = fr_ldos(x, r[7] + 0x1aau);
    fr_cmpo(x, r[14], r[15]);
    fr_n(x, 5u);
    if (r[14] == r[15]) {
        fr_n(x, 1u);
        x->cpu->ip = 0x3aec4u;
    } else {
        x->cpu->ip = 0x3ae04u;
    }
    return x->status;
}

static vf2_status replay_apply_record(fr_ctx *x, uint32_t *r)
{
    const uint32_t record = r[4], player = r[7];
    uint32_t prior, action;
    unsigned i;

    /* The replay clock can show a half-frame between recorded poses. */
    r[15] = fr_ld(x, 0x500068u);
    fr_n(x, 2u);
    if (fr_bit(x, 17u, r[15])) {
        r[14] = fr_ldos(x, 0x500092u);
        fr_n(x, 2u);
        if (fr_bit(x, 0u, r[14])) return replay_interpolate(x, r);
    }
    r[15] = fr_ld(x, record);
    fr_st(x, player, r[15]);
    r[15] = fr_ld(x, player) & ~UINT32_C(0x80000000);
    fr_st(x, player, r[15]);
    for (i = 0u; i < 3u; ++i) {
        r[15] = fr_ld(x, record + 4u + i * 4u);
        fr_st(x, player + 0x18u + i * 4u, r[15]);
    }
    r[15] = fr_ldis(x, record + 0x20u);
    fr_stos(x, player + 0x26u, r[15]);
    r[15] = fr_ldis(x, record + 0x24u);
    fr_stos(x, player + 0x1aau, r[15]);
    r[15] = fr_ld(x, record + 0x10u);
    fr_st(x, player + 0x1a4u, r[15]);
    r[15] = fr_ld(x, record + 0x1cu);
    fr_st(x, FR_G(x, 7) + 0x714u, r[15]);
    r[15] = fr_ld(x, record + 0x28u);
    fr_st(x, player + 0x650u, r[15]);
    fr_n(x, 21u);
    for (i = 0u; i < 2u; ++i) {
        const uint32_t voice = fr_ld(x, record + 0x14u + i * 4u);
        FR_G(x, 0) = voice;
        fr_cmpo(x, 0u, voice);
        fr_n(x, 2u);
        if (voice != 0u) {
            x->cpu->ip = i == 0u ? 0x3ae6cu : 0x3ae78u;
            fr_call(x, 0x43888u, fr_sound_queue_command);
        }
    }
    prior = fr_ldos(x, player + 0x1a8u);
    action = fr_ldos(x, record + 0x22u);
    r[6] = prior;
    r[5] = action;
    fr_stos(x, player + 0x1a8u, action);
    r[10] = FR_G(x, 7);
    FR_G(x, 7) = player;
    fr_cmpo(x, 0u, action);
    fr_n(x, 6u);
    x->cpu->ip = 0x3aec8u;
    if (action == 0u) return x->status;
    fr_cmpo(x, action, prior);
    fr_n(x, 1u);
    if (action != prior) {
        FR_G(x, 0) = fr_ldos(x, player + 0x1a8u);
        fr_cmpo(x, 0u, FR_G(x, 0));
        fr_n(x, 2u);
        if (FR_G(x, 0) != 0u) {
            FR_G(x, 0) = r[5];
            fr_n(x, 1u);
            x->cpu->ip = 0x3aeb4u;
        }
    } else {
        r[6] = fr_ldos(x, player + 0x1aau);
        r[5] = fr_ldos(x, player + 0x800u);
        fr_cmpo(x, 1u, r[6]);
        fr_n(x, 3u);
        x->cpu->ip = 0x3aebcu;
        if (r[6] != 1u) {
            fr_cmpo(x, r[6], r[5]);
            fr_n(x, r[6] <= r[5] ? 1u : 2u);
            x->cpu->ip = 0x3aec0u;
        }
    }
    return x->status;
}

/* Walk back from the KO through the winner's markers and the loser's
 * reaction. The two lanes have different units within each 96-byte record. */
static vf2_status find_replay_start(fr_ctx *x, uint32_t task)
{
    uint32_t *r = x->cpu->registers;
    int reaction_found = 0;

    if (fr_ld(x, task + 0x6cu) > RECORD_LAST ||
        fr_ld(x, task + 0x70u) > RECORD_LAST ||
        fr_ld(x, task + 0x7cu) > RECORD_LAST || x->status != VF2_OK)
        return VF2_ERROR_UNSUPPORTED;

    r[8] = 0u;
    r[9] = 0x30u;
    r[14] = fr_ldob(x, 0x50004du);
    fr_cmpo(x, 0u, r[14]);
    fr_n(x, 4u);
    if (r[14] != 0u) {
        r[15] = r[9];
        r[9] = r[8];
        r[8] = r[15];
        fr_n(x, 3u);
    }
    r[11] = fr_ld(x, task + 0x6cu);
    r[10] = fr_ld(x, task + 0x70u);
    fr_st(x, task + 0x40u, r[10]);
    fr_n(x, 3u);
    for (;;) {
        --r[10];
        r[15] = 0u;
        fr_cmpi(x, r[10], r[15]);
        fr_n(x, 3u);
        if ((int32_t)r[10] < 0) {
            r[10] = RECORD_LAST;
            fr_n(x, 1u);
        }
        fr_cmpo(x, r[10], r[11]);
        fr_n(x, 1u);
        if (r[10] == r[11]) break;

        r[13] = 0x60u;
        r[6] = r[13] * r[10];
        r[4] = fr_ld(x, RECORD_RING + r[6] + r[9] + 0x10u);
        fr_cmpo(x, 0u, r[4]);
        fr_n(x, 4u);
        if (r[4] == 0u) {
            ++r[10];
            r[15] = RECORD_LAST;
            fr_cmpo(x, r[10], r[15]);
            fr_n(x, 3u);
            if (r[10] > RECORD_LAST) {
                r[10] = 0u;
                fr_n(x, 1u);
            }
        } else {
            r[5] = r[4] & 0x4000u;
            fr_cmpo(x, 0u, r[5]);
            fr_n(x, 3u);
            if (r[5] == 0u) continue;
            fr_n(x, 1u);
        }
        fr_st(x, task + 0x40u, r[10]);
        fr_n(x, 1u);
        break;
    }
    r[10] = fr_ld(x, task + 0x7cu);
    fr_n(x, 1u);
    for (;;) {
        r[12] = r[4];
        --r[10];
        r[15] = 0u;
        fr_cmpi(x, r[10], r[15]);
        fr_n(x, 4u);
        if ((int32_t)r[10] < 0) {
            r[10] = RECORD_LAST;
            fr_n(x, 1u);
        }
        r[13] = 0x60u;
        r[6] = r[13] * r[10];
        fr_cmpo(x, r[10], r[11]);
        fr_n(x, 3u);
        if (r[10] == r[11]) break;
        r[4] = fr_ldos(x, RECORD_RING + r[6] + r[8] + 0x22u);
        fr_cmpo(x, 0u, r[4]);
        fr_n(x, 2u);
        if (r[4] == 0u) break;
        fr_cmpo(x, r[12], r[4]);
        fr_n(x, 1u);
        if (r[12] == r[4]) continue;

        r[13] = fr_ld(x, 0x0200d34cu + 4u * r[4]);
        r[5] = fr_ld(x, r[13]);
        fr_cmpo(x, 0u, r[5]);
        fr_n(x, 3u);
        if (r[5] == 0u) break;
        r[15] = 0x41110u;
        r[5] &= r[15];
        fr_cmpo(x, 0u, r[5]);
        fr_n(x, 3u);
        if (reaction_found && r[5] == 0u) break;
        reaction_found = r[5] != 0u;
    }
    ++r[10];
    r[15] = RECORD_LAST;
    fr_cmpo(x, r[10], r[15]);
    fr_n(x, 3u);
    if (r[10] > RECORD_LAST) {
        r[10] = 0u;
        fr_n(x, 1u);
    }
    fr_st(x, task + 0x6cu, r[10]);
    fr_n(x, 2u);
    return x->status == VF2_OK ? vf2_i960_cpu_return_procedure(x->cpu, x->m) : x->status;
}

int fr_replay_frame_address(uint32_t ip)
{
    return ip == 0x3a824u || ip == 0x3a90cu || ip == 0x3a910u ||
           ip == 0x3a954u || ip == 0x3a974u || ip == 0x3a9a4u ||
           ip == 0x3a9a8u || ip == 0x3aadcu || ip == 0x3ab14u || ip == 0x3ab2cu ||
           ip == 0x3abd0u || ip == 0x3ac04u || ip == 0x3ace8u ||
           ip == 0x3ae04u || ip == 0x3ae08u ||
           (ip >= 0x3aeb4u && ip <= 0x3aec8u && (ip & 3u) == 0u);
}

uint32_t fr_replay_diagnostic_return(const vf2_i960_cpu *cpu)
{
    if (cpu == NULL) return 0u;
    if (cpu->local_frame_depth == 3u && cpu->local_frames[1].registers[2] == 0x10dccu) {
        if (cpu->ip == 0x3a2e0u && cpu->local_frames[2].registers[2] == 0x3a9a4u)
            return 0x3a9a4u;
    }
    if (cpu->local_frame_depth == 3u &&
        (cpu->registers[30] == 0x3ab14u || cpu->registers[30] == 0x3ab2cu ||
         cpu->registers[30] == 0x3a954u || cpu->registers[30] == 0x3a974u)) {
        switch (cpu->local_frames[2].registers[2]) {
        case 0x3ae08u: return cpu->ip == 0x27ce0u ? 0x3ae08u : 0u;
        case 0x3aeb8u: return cpu->ip == 0x1a1e4u ? 0x3aeb8u : 0u;
        case 0x3aebcu: return cpu->ip == 0x26ef0u ? 0x3aebcu : 0u;
        case 0x3aec0u: return cpu->ip == 0x27130u ? 0x3aec0u : 0u;
        case 0x3aec4u: return cpu->ip == 0x27ce0u ? 0x3aec4u : 0u;
        case 0x3aec8u: return cpu->ip == 0x16504u ? 0x3aec8u : 0u;
        default: break;
        }
    }
    return 0u;
}

vf2_status fr_replay_frame_step(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    const uint32_t entry = cpu == NULL ? 0u : cpu->ip;
    uint32_t *r;

    if (machine != NULL && entry == 0x3a9a8u && cpu->local_frame_depth == 3u &&
        cpu->local_frames[1].registers[2] == 0x10dccu &&
        cpu->local_frames[2].registers[2] == 0x3a90cu)
        return find_replay_start(&x, FR_G(&x, 13));

    if (machine == NULL || cpu == NULL || cpu->local_frame_depth != 2u ||
        cpu->local_frames[1].registers[2] != 0x10dccu)
        return VF2_ERROR_UNSUPPORTED;
    r = cpu->registers;
    const uint32_t task = FR_G(&x, 13);
    switch (entry) {
    case 0x3a824u:
        r[14] = fr_ldob(&x, 0x50004du);
        fr_cmpo(&x, 2u, r[14]);
        fr_n(&x, 2u);
        if (r[14] == 2u) {
            fr_n(&x, 1u);
            return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
        }
        r[3] = fr_ld(&x, task + 0x80u) | 3u;
        fr_st(&x, task + 0x80u, r[3]);
        fr_n(&x, 4u);
        for (unsigned i = 0u; i < 3u; ++i) {
            r[15] = fr_ld(&x, 0x50013cu + 4u * i);
            fr_st(&x, 0x50a014u + 4u * i, r[15]);
        }
        r[7] = fr_ld(&x, 0x500804u);
        r[8] = fr_ld(&x, 0x500808u);
        r[3] = fr_ld(&x, 0x500814u);
        fr_stob(&x, r[3] + 0x40u, 3u);
        fr_st(&x, task + 0x18u, 0u);
        fr_st(&x, task + 0x1cu, 0xbf800000u);
        fr_st(&x, task + 0x20u, 0x40400000u);
        FR_G(&x, 7) = fr_ld(&x, 0x500804u);
        FR_G(&x, 8) = fr_ld(&x, 0x500808u);
        r[3] = fr_ld(&x, 0x50085cu);
        r[4] = fr_ld(&x, r[3] + 0x6cu);
        fr_st(&x, task + 0x6cu, r[4]);
        --r[4];
        fr_cmpi(&x, r[4], 0u);
        fr_n(&x, 25u);
        if ((int32_t)r[4] < 0) {
            r[4] = RECORD_LAST;
            fr_n(&x, 1u);
        }
        fr_st(&x, task + 0x70u, r[4]);
        r[15] = fr_ldob(&x, 0x50002bu);
        r[14] = 12u;
        fr_cmpo(&x, r[14], r[15]);
        fr_n(&x, 4u);
        cpu->ip = 0x3a910u;
        if (r[14] == r[15]) break;
        r[14] = 13u;
        fr_cmpo(&x, r[14], r[15]);
        fr_n(&x, 2u);
        if (r[14] == r[15]) break;
        if (x.status != VF2_OK) return x.status;
        fr_n(&x, 1u);
        return vf2_i960_cpu_enter_procedure(cpu, 0x3a9a8u, 0x3a90cu);
    case 0x3a90cu:
        fr_n(&x, 1u);
        cpu->ip = 0x3a910u;
        break;
    case 0x3a910u:
        r[15] = 0x3aadcu;
        fr_st(&x, task + 0x0cu, r[15]);
        r[5] = fr_ld(&x, task + 0x6cu);
        r[6] = r[5] + 1u;
        r[15] = RECORD_LAST;
        fr_cmpo(&x, r[6], r[15]);
        fr_n(&x, 6u);
        if (r[6] > RECORD_LAST) {
            r[6] = 0u;
            fr_n(&x, 1u);
        }
        fr_st(&x, task + 0x6cu, r[6]);
        r[13] = 0x60u;
        r[6] = r[13] * r[5];
        r[4] = RECORD_RING + r[6];
        r[15] = fr_ld(&x, r[4] + 0x10u);
        fr_st(&x, task + 0x5cu, r[15]);
        r[7] = FR_G(&x, 7);
        FR_G(&x, 14) = 0x3a954u;
        fr_n(&x, 8u);
        cpu->ip = 0x3ace8u;
        break;
    case 0x3a954u:
        r[4] += 0x30u;
        swap_replay_lane(&x);
        r[15] = fr_ld(&x, r[4] + 0x10u);
        fr_st(&x, task + 0x60u, r[15]);
        r[7] = FR_G(&x, 7);
        FR_G(&x, 14) = 0x3a974u;
        fr_n(&x, 8u);
        cpu->ip = 0x3ace8u;
        break;
    case 0x3a974u:
        swap_replay_lane(&x);
        r[15] = fr_ldob(&x, 0x50002bu);
        r[14] = 12u;
        fr_cmpo(&x, r[14], r[15]);
        fr_n(&x, 6u);
        if (r[14] != r[15]) {
            r[14] = 13u;
            fr_cmpo(&x, r[14], r[15]);
            fr_n(&x, 2u);
        }
        if (r[14] == r[15]) {
            if (x.status != VF2_OK) return x.status;
            fr_n(&x, 1u);
            return vf2_i960_cpu_enter_procedure(cpu, 0x3a2e0u, 0x3a9a4u);
        }
        /* fall through */
    case 0x3a9a4u:
        fr_n(&x, 1u);
        return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
    case 0x3aadcu:
        r[15] = fr_ld(&x, 0x508000u);
        fr_n(&x, 2u);
        cpu->ip = 0x3abd0u;
        if (fr_bit(&x, 5u, r[15])) break;
        FR_G(&x, 7) = fr_ld(&x, 0x500804u);
        FR_G(&x, 8) = fr_ld(&x, 0x500808u);
        r[5] = fr_ld(&x, task + 0x6cu);
        r[13] = 0x60u;
        r[6] = r[13] * r[5];
        r[4] = RECORD_RING + r[6];
        r[7] = FR_G(&x, 7);
        FR_G(&x, 14) = 0x3ab14u;
        fr_n(&x, 8u);
        cpu->ip = 0x3ace8u;
        break;
    case 0x3ab14u:
        r[4] += 0x30u;
        swap_replay_lane(&x);
        r[7] = FR_G(&x, 7);
        FR_G(&x, 14) = 0x3ab2cu;
        fr_n(&x, 6u);
        cpu->ip = 0x3ace8u;
        break;
    case 0x3ab2cu:
        swap_replay_lane(&x);
        fr_n(&x, 3u);
        cpu->ip = advance_replay_cursor(&x, r, task);
        break;
    case 0x3ac04u:
        r[15] = 0u;
        fr_st(&x, task, 0u);
        fr_n(&x, 2u);
        /* fall through */
    case 0x3abd0u:
        fr_n(&x, 1u);
        return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
    case 0x3ace8u:
        return replay_apply_record(&x, r);
    case 0x3ae04u:
        fr_n(&x, 1u);
        return vf2_i960_cpu_enter_procedure(cpu, 0x27ce0u, 0x3ae08u);
    case 0x3ae08u:
        fr_n(&x, 1u);
        cpu->ip = 0x3aec4u;
        break;
    case 0x3aeb4u: case 0x3aeb8u: case 0x3aebcu: case 0x3aec0u: case 0x3aec4u: {
        static const uint32_t children[] = {0x1a1e4u, 0x26ef0u, 0x27130u, 0x27ce0u, 0x16504u};
        fr_n(&x, 1u);
        return vf2_i960_cpu_enter_procedure(cpu, children[(entry - 0x3aeb4u) / 4u], entry + 4u);
    }
    case 0x3aec8u:
        FR_G(&x, 7) = r[10];
        cpu->ip = FR_G(&x, 14);
        fr_n(&x, 2u);
        break;
    default:
        return VF2_ERROR_UNSUPPORTED;
    }
    return x.status;
}

/* Identify the replay or looping fighter procedure which owns the
 * shared animation call. Apply the same bounded C leaves to both. */
static unsigned curve_base_depth(const vf2_i960_cpu *cpu)
{
    if (cpu == NULL || cpu->local_frame_depth < 3u ||
        cpu->local_frames[1].registers[2] != 0x10dccu)
        return 0u;
    const uint32_t caller = cpu->local_frames[2].registers[2];
    const unsigned base = (caller == 0x3ae08u || caller == 0x3aec4u) ? 3u :
        (cpu->local_frame_depth >= 4u &&
         ((caller == 0x14400u && cpu->local_frames[3].registers[2] == 0x1abf8u) ||
          ((caller == 0x3af78u || caller == 0x3b014u ||
            caller == 0x3abe0u || caller == 0x3abf8u) &&
           cpu->local_frames[3].registers[2] == 0x3acccu))) ? 4u : 0u;
    if (base == 0u || cpu->local_frame_depth > base + 3u ||
        (cpu->local_frame_depth > base && cpu->local_frames[base].registers[2] != 0x27d04u))
        return 0u;
    return base;
}

int fr_replay_curve_address(const vf2_i960_cpu *cpu)
{
    const unsigned base = curve_base_depth(cpu);
    if (base == 0u) return 0;
    switch (cpu->local_frame_depth - base) {
    case 0u: return cpu->ip == 0x27ce0u || cpu->ip == 0x27d00u;
    case 1u: return cpu->ip == 0x28184u || cpu->ip == 0x28268u ||
                    cpu->ip == 0x2826cu || cpu->ip == 0x28270u || cpu->ip == 0x28274u ||
                    cpu->ip == 0x28338u;
    case 2u: return (cpu->ip == 0x28918u && cpu->local_frames[base + 1u].registers[2] == 0x28274u) ||
                    (cpu->ip == 0x28780u && cpu->local_frames[base + 1u].registers[2] == 0x2826cu) ||
                    ((cpu->ip == 0x2776cu || cpu->ip == 0x2779cu) &&
                     cpu->local_frames[base + 1u].registers[2] == 0x28338u);
    case 3u: return cpu->ip == 0x28848u &&
                    cpu->local_frames[base + 1u].registers[2] == 0x28338u &&
                    cpu->local_frames[base + 2u].registers[2] == 0x2779cu;
    default: return 0;
    }
}

uint32_t fr_replay_curve_diagnostic_return(const vf2_i960_cpu *cpu)
{
    const unsigned base = curve_base_depth(cpu);
    if (base == 0u) return 0u;
    const unsigned depth = cpu->local_frame_depth - base;
    if (depth == 0u && cpu->ip == 0x27d04u) return cpu->local_frames[base - 1u].registers[2];
    if (depth == 1u && (cpu->ip == 0x28184u || cpu->ip == 0x28274u || cpu->ip == 0x28338u)) return 0x27d04u;
    if (depth == 2u) {
        const uint32_t caller = cpu->local_frames[base + 1u].registers[2];
        if ((cpu->ip == 0x2776cu || cpu->ip == 0x2779cu) && caller == 0x28338u) return 0x28338u;
        if (cpu->ip == 0x28780u && caller == 0x2826cu) return 0x2826cu;
        if (cpu->ip == 0x28918u && caller == 0x28274u) return 0x28274u;
    }
    return 0u;
}

/* Scale the two planar channels against the first record of the bank. */
static void blend_scale_axes(fr_ctx *x, uint32_t base)
{
    const uint32_t scale_x = fr_ld(x, base);
    const uint32_t scale_z = fr_ld(x, base + 8u);
    fr_n(x, 5u);
    if ((scale_x | scale_z) == 0u) return;
    fr_n(x, 1u);
    for (unsigned i = 0u; i < 8u; ++i) {
        const uint32_t row = base + 12u * i;
        fr_fifo(x, 0x0a001414u);
        fr_fifo(x, fr_ld(x, row));
        fr_fifo(x, scale_x);
        fr_st(x, row, fr_fifo_read(x));
        fr_fifo(x, 0x0a001414u);
        fr_fifo(x, fr_ld(x, row + 8u));
        fr_fifo(x, scale_z);
        fr_st(x, row + 8u, fr_fifo_read(x));
    }
    fr_n(x, 17u * 8u);
}

static vf2_status blend_prepare_delta(fr_ctx *x, uint32_t player)
{
    static const uint8_t keys[] = {0u, 0x80u, 3u, 4u, 0x83u};
    static const uint16_t offsets[] = {0x1e0u, 0x2d0u, 0x3c0u, 0x5a0u, 0x4b0u};
    uint32_t *r = x->cpu->registers;
    const uint32_t key = fr_ldob(x, player + 0x814u);
    unsigned pick = 0u;
    while (pick < sizeof(keys) && key != keys[pick]) ++pick;
    if (x->status != VF2_OK || (pick < sizeof(keys) && (!r[6] || (r[5] & 64u))))
        return VF2_ERROR_UNSUPPORTED; /* separate rotation-adjusted pose path */

    if (pick == sizeof(keys)) {
        fr_cmpo(x, 0x83u, key);
        fr_stob(x, player + 0xbddu, fr_ldob(x, player + 0xbddu) & ~2u);
        fr_n(x, 16u);
        return x->status == VF2_OK ? vf2_i960_cpu_return_procedure(x->cpu, x->m) : x->status;
    }

    const uint32_t bank_a = 0x50e000u, bank_b = 0x50e0f0u, delta = r[6] + 0xf0u;
    const uint32_t reference = r[6] + offsets[pick];
    for (unsigned word = 0u; word < 60u; ++word)
        fr_st(x, bank_a + word * 4u, fr_ld(x, reference + word * 4u));
    FR_G(x, 0) = reference + 240u;
    fr_n(x, 3u + 2u * pick + (pick == 3u ? 1u : 2u) + 2u + 20u * 6u);
    blend_scale_axes(x, bank_b + 0x90u);
    blend_scale_axes(x, bank_a + 0x90u);

    const int axis_flip = (fr_ld(x, player + 0x804u) & (1u << 21u)) != 0u;
    const uint32_t flags = fr_ld(x, player);
    const int mirrored = (flags & 0x40u) != 0u;
    fr_n(x, 6u + (axis_flip ? 1u : 0u) + (mirrored ? 1u : 0u));
    if (axis_flip != mirrored) {
        FR_G(x, 5) = bank_a;
        fr_cc(x, VF2_I960_COMPARE_EQUAL);
        fr_n(x, 1u);
        x->cpu->ip = 0x2792cu;
        fr_call(x, 0x28af8u, fr_mirror_pose_28af8);
    }

    const uint32_t duration = fr_ldos(x, player + 0x800u);
    const uint32_t span = duration - r[7];
    const unsigned shift = span == 8u ? 3u : span == 4u ? 2u : 1u;
    FR_G(x, 6) = duration;
    FR_G(x, 4) = flags;
    FR_G(x, 3) = 0u;
    fr_n(x, 1u + (span == 4u || span == 8u ? 5u : 6u) + 11u);
    fr_fifo(x, 0x00800101u);
    for (unsigned i = 0u; i < 12u; ++i) {
        const uint32_t pose = player + 0xbe8u + 6u * i;
        const uint32_t a = bank_a + 12u * i, b = bank_b + 12u * i;
        fr_fifo(x, 0x2a805555u);
        fr_fifo(x, fr_ldis(x, pose + 4u));
        fr_fifo(x, fr_ldis(x, pose));
        fr_fifo(x, fr_ldis(x, pose + 2u));
        for (unsigned j = 0u; j < 3u; ++j)
            fr_fifo(x, 0u - fr_ldis(x, b + 4u * j));
        for (unsigned j = 0u; j < 3u; ++j)
            fr_fifo(x, fr_ldis(x, a + 8u - 4u * j));
        for (unsigned j = 0u; j < 3u; ++j)
            FR_G(x, j) = fr_fifo_read_short(x);
        FR_G(x, 0) = (uint32_t)((int32_t)(0u - FR_G(x, 0)) >> shift);
        FR_G(x, 1) = (uint32_t)((int32_t)FR_G(x, 1) >> shift);
        FR_G(x, 2) = (uint32_t)((int32_t)(0u - FR_G(x, 2)) >> shift);
        fr_stos(x, delta + 12u * i + 4u, FR_G(x, 0));
        fr_stos(x, delta + 12u * i, FR_G(x, 1));
        fr_stos(x, delta + 12u * i + 8u, FR_G(x, 2));
    }
    fr_n(x, 34u * 12u);
    fr_fifo(x, 0x0b801717u);
    fr_fifo(x, 1u << shift);
    const uint32_t scale = fr_divr(fr_fifo_read(x), 0x3f800000u);
    fr_n(x, 9u);
    for (unsigned i = 36u; i < 60u; ++i) {
        const uint32_t a = fr_ld(x, bank_a + 4u * i);
        const uint32_t b = fr_ld(x, bank_b + 4u * i);
        fr_st(x, delta + 4u * i, fr_mulr(scale, fr_subr(b, a)));
    }
    fr_fifo(x, 0x01000202u);
    fr_cc(x, VF2_I960_COMPARE_EQUAL);
    fr_n(x, 10u * 24u + 3u);
    return x->status == VF2_OK ? vf2_i960_cpu_return_procedure(x->cpu, x->m) : x->status;
}

vf2_status fr_replay_curve_step(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t player, *r;

    if (!machine || !fr_replay_curve_address(cpu)) return VF2_ERROR_UNSUPPORTED;
    player = FR_G(&x, 7);
    r = cpu->registers;
    switch (cpu->ip) {
    case 0x27ce0u:
        r[15] = fr_ldos(&x, player + 0x1aau);
        fr_cmpo(&x, 1u, r[15]);
        fr_n(&x, 2u);
        cpu->ip = 0x27d00u;
        if (r[15] != 1u) break;
        r[15] = fr_ldos(&x, player + 0xc4eu);
        fr_cmpo(&x, 1u, r[15]);
        fr_n(&x, 2u);
        if (r[15] != 1u) break;
        r[15] = fr_ldos(&x, player + 0xc4cu);
        r[14] = fr_ldos(&x, player + 0x1a8u);
        fr_cmpo(&x, r[14], r[15]);
        fr_n(&x, 3u);
        if (r[14] == r[15]) {
            fr_n(&x, 1u);
            return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
        }
        break;
    case 0x27d00u:
        fr_n(&x, 1u);
        return vf2_i960_cpu_enter_procedure(cpu, 0x28184u, 0x27d04u);
    case 0x28184u: {
        const uint32_t mode = fr_ld(&x, 0x500068u);
        const uint32_t curve = fr_ld(&x, player + 0x854u);
        const uint32_t scratch = fr_ld(&x, player + 0xbd8u);

        if (x.status != VF2_OK || (mode & 0x120000u) != 0u || curve || !scratch)
            return VF2_ERROR_UNSUPPORTED;
        FR_G(&x, 6) = fr_ldos(&x, player + 0x1aau);
        r[6] = scratch;
        FR_G(&x, 5) = scratch + 0x690u;
        r[10] = curve;
        fr_cmpo(&x, 1u, FR_G(&x, 6));
        fr_n(&x, 9u);
        cpu->ip = 0x28270u;
        if (FR_G(&x, 6) == 1u) {
            r[15] = fr_ldob(&x, player + 0xbddu);
            fr_n(&x, 2u);
            cpu->ip = fr_bit(&x, 0u, r[15]) ? 0x28274u : 0x28268u;
        }
        break;
    }
    case 0x28268u:
        fr_n(&x, 1u);
        return vf2_i960_cpu_enter_procedure(cpu, 0x28780u, 0x2826cu);
    case 0x28270u:
        fr_n(&x, 1u);
        return vf2_i960_cpu_enter_procedure(cpu, 0x28918u, 0x28274u);
    case 0x2826cu:
        fr_n(&x, 1u);
        cpu->ip = 0x28274u;
        break;
    case 0x28274u: case 0x28338u:
        return fr_active_animation_apply(machine, cpu);
    case 0x2779cu:
        return blend_prepare_delta(&x, player);
    case 0x2776cu:
        r[5] = fr_ldob(&x, player + 0xbe4u);
        fr_cmpo(&x, 1u, r[5]);
        fr_n(&x, 2u);
        if (r[5] == 1u) {
            fr_stob(&x, player + 0xbe5u, r[3]);
            r[3] = 0u;
            fr_stob(&x, player + 0xbddu, 0u);
            fr_stob(&x, player + 0xbe4u, 0u);
            fr_n(&x, 5u);
            return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
        }
        r[5] = fr_ld(&x, player + 0x1a4u);
        r[6] = fr_ld(&x, player + 0xbd8u);
        r[7] = fr_ldos(&x, player + 0xbe0u);
        r[15] = fr_ld(&x, 0x500068u);
        fr_n(&x, 7u);
        if (fr_bit(&x, 20u, r[15])) {
            FR_G(&x, 6) >>= 1;
            fr_n(&x, 1u);
        }
        FR_G(&x, 5) = 0x50e0f0u;
        return x.status == VF2_OK ? vf2_i960_cpu_enter_procedure(cpu, 0x28848u, 0x2779cu) : x.status;
    case 0x28780u: case 0x28848u:
        return fr_active_curve_unpack(machine, cpu);
    case 0x28918u:
        return vf2_stage_two_active_animation_curve(machine, cpu);
    default:
        return VF2_ERROR_UNSUPPORTED;
    }
    return x.status;
}
