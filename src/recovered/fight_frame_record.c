/* The fight recorder task that the fight start (round phase 8, 0xdf60)
 * points descriptor 0x50085c at.
 *
 * Its first run (0x3a728) saves the 0x50a014..0x50a01c words into
 * 0x50013c..0x500144, clears the block's frame index (+0x6c) and moves
 * the descriptor on to 0x3a76c, which it then runs every frame: unless
 * 0x508000 bit 5 is set, it stores a 0x30-byte record of each fighter
 * (the 0x3a7c0 leaf, reached with bal) into the 170-entry ring at
 * 0x535000 (0x60 bytes per frame) and steps the index. The replay side
 * (0x3a824 on) is not translated. */
#include "fight_frame_internal.h"

#define RECORD_ENTRY UINT32_C(0x0003a728)
#define RECORD_BODY UINT32_C(0x0003a76c)
#define RECORD_RING UINT32_C(0x00535000)
#define RECORD_LAST 0xa9u

/* 0x3a7c0 (bal leaf, returns with bx (g14)): fighter r3 into record r4.
 * The fighter's +0x504078 voice pair is moved into the record and
 * cleared. */
static void record_fighter(fr_ctx *x, uint32_t fighter, uint32_t record)
{
    uint32_t slot = 0u;
    uint32_t i = 0u;

    fr_st(x, record, fr_ld(x, fighter));
    for (i = 0u; i < 3u; ++i) {
        fr_st(x, record + 0x04u + 4u * i, fr_ld(x, fighter + 0x18u + 4u * i));
    }
    fr_st(x, record + 0x10u, fr_ld(x, fighter + 0x1a4u));
    fr_stos(x, record + 0x20u, fr_ldos(x, fighter + 0x26u));
    fr_stos(x, record + 0x22u, fr_ldos(x, fighter + 0x1a8u));
    fr_stos(x, record + 0x24u, fr_ldos(x, fighter + 0x1aau));
    fr_st(x, record + 0x1cu, fr_ld(x, fighter + 0x714u));
    fr_st(x, record + 0x28u, fr_ld(x, fighter + 0x650u));
    slot = UINT32_C(0x00504078) + 4u * fr_ldob(x, fighter + 0x04u);
    fr_st(x, record + 0x14u, fr_ld(x, slot));
    fr_st(x, record + 0x18u, fr_ld(x, slot + 4u));
    fr_st(x, slot, 0u);
    fr_st(x, slot + 4u, 0u);
    fr_n(x, 23u);
}

/* 0x3a76c */
static void record_body(fr_ctx *x)
{
    const uint32_t block = FR_G(x, 13);
    uint32_t index = 0u;
    uint32_t record = 0u;

    fr_n(x, 2u);
    if (fr_bit(x, 5u, fr_ld(x, UINT32_C(0x00508000)))) {
        return;
    }
    index = fr_ld(x, block + 0x6cu);
    record = RECORD_RING + index * 0x60u;
    fr_n(x, 6u);
    FR_G(x, 14) = RECORD_BODY + 0x2cu;
    record_fighter(x, fr_ld(x, UINT32_C(0x00500804)), record);
    fr_n(x, 3u);
    FR_G(x, 14) = RECORD_BODY + 0x3cu;
    record_fighter(x, fr_ld(x, UINT32_C(0x00500808)), record + 0x30u);
    index += 1u;
    fr_n(x, 3u);
    fr_cmpo(x, index, RECORD_LAST);
    if (index > RECORD_LAST) {
        index = 0u;
        fr_n(x, 1u);
    }
    fr_st(x, block + 0x6cu, index);
    fr_n(x, 1u);
}

void fr_record_task(fr_ctx *x)
{
    if (x->cpu->ip == RECORD_ENTRY) {
        const uint32_t block = FR_G(x, 13);

        fr_st(x, UINT32_C(0x0050013c), fr_ld(x, UINT32_C(0x0050a014)));
        fr_st(x, UINT32_C(0x00500140), fr_ld(x, UINT32_C(0x0050a018)));
        fr_st(x, UINT32_C(0x00500144), fr_ld(x, UINT32_C(0x0050a01c)));
        fr_st(x, block + 0x6cu, 0u);
        fr_st(x, block + 0x0cu, RECORD_BODY);
        fr_n(x, 10u);
    }
    record_body(x);
}

int fr_record_task_supported(fr_ctx *x)
{
    const uint32_t ip = x->cpu->ip;

    return ip == RECORD_ENTRY || ip == RECORD_BODY;
}

vf2_status fr_record_task_run(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    return fr_run_entered(m, cpu, fr_record_task);
}

/* The compact input transcript used to reconstruct a round. Unlike
 * 0x3a76c's transform ring, this stores two held input bytes per frame. */
static void record_input_side(fr_ctx *x, uint32_t player, uint32_t out)
{
    uint32_t *const r = x->cpu->registers;
    const uint32_t held = fr_ldob(x, player + 0x1200u);

    r[9] = held;
    r[15] = held;
    r[14] = fr_ld(x, player);
    fr_n(x, 4u);
    if (fr_bit(x, 1u, r[14])) {
        r[9] = (held & ~0xc0u) | ((held & 0x40u) << 1u) | ((held & 0x80u) >> 1u);
        fr_cc(x, (held & 0x80u) ? VF2_I960_COMPARE_EQUAL : VF2_I960_COMPARE_NONE);
        fr_n(x, 4u);
    }
    fr_stob(x, out, r[9]);
    fr_n(x, 1u);
}

static void record_input_task(fr_ctx *x)
{
    uint32_t *const r = x->cpu->registers;
    const uint32_t self = FR_G(x, 13);

    if (x->cpu->ip == 0x39c40u) {
        fr_st(x, self + 0x4cu, 0u);
        fr_stos(x, self + 0x50u, 0u);
        r[5] = fr_ld(x, 0x00500168u);
        fr_st(x, self + 0x54u, r[5] + 0x14u);
        r[15] = 0x39c6cu;
        fr_st(x, self + 0xcu, r[15]);
        fr_n(x, 9u);
    }
    r[15] = fr_ld(x, 0x00508000u);
    fr_n(x, 2u);
    if (fr_bit(x, 5u, r[15])) return;

    r[4] = fr_ld(x, self + 0x54u);
    r[7] = fr_ld(x, 0x00500804u);
    r[8] = fr_ld(x, 0x00500808u);
    fr_n(x, 3u);
    record_input_side(x, r[7], r[4]);
    record_input_side(x, r[8], r[4] + 1u);
    fr_st(x, self + 0x54u, r[4] + 2u);
    r[4] = fr_ld(x, self + 0x54u);
    r[6] = fr_ld(x, 0x00500168u) + 0x14u;
    r[4] -= r[6];
    r[5] = 4096u;
    fr_cmpo(x, r[4], r[5]);
    fr_n(x, 8u);
    if (r[4] >= r[5]) {
        r[15] = 0u;
        fr_st(x, self, 0u);
        fr_n(x, 2u);
    }
}

vf2_status fr_record_input_task_run(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    return fr_run_entered(machine, cpu, record_input_task);
}

/* Two post-replay tasks watch the final animation counters and publish
 * the one-shot announcement when the pose enables it. */
vf2_status fr_replay_watch_pose(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t first, second, player, rival, running, flags, action;
    uint32_t counter, duration, pose, latched;
    int first_side;

    if (machine == NULL || cpu == NULL || cpu->local_frame_depth != 2u ||
        (cpu->ip != 0x3b130u && cpu->ip != 0x3b1dcu))
        return VF2_ERROR_UNSUPPORTED;
    first_side = cpu->ip == 0x3b130u;
    first = fr_ld(&x, 0x500804u);
    second = fr_ld(&x, 0x500808u);
    player = first_side ? first : second;
    rival = first_side ? second : first;
    running = fr_ld(&x, 0x508000u);
    flags = fr_ld(&x, player);
    action = fr_ldos(&x, player + 0x1a8u);
    counter = fr_ldos(&x, player + 0x1aau);
    duration = fr_ldos(&x, player + 0x800u);
    pose = fr_ld(&x, player + 0x1a4u);
    latched = fr_ldob(&x, first_side ? 0x50022eu : 0x50022fu);
    if (x.status != VF2_OK || !first || !second)
        return VF2_ERROR_UNSUPPORTED;

    FR_G(&x, 7) = player;
    FR_G(&x, 8) = rival;
    fr_n(&x, 5u);
    if (fr_bit(&x, 5u, running))
        goto done;
    if (first_side) {
        fr_n(&x, 2u);
        if (!fr_bit(&x, 31u, flags))
            goto stop;
        fr_n(&x, 2u);
        fr_cmpo(&x, 0u, action);
        if (!action)
            goto stop;
    }
    fr_cmpo(&x, 0u, latched);
    fr_n(&x, 5u);
    if (!latched) {
        fr_n(&x, 1u);
        if (fr_bit(&x, 23u, pose)) {
            fr_stob(&x, first_side ? 0x50022eu : 0x50022fu, 1u);
            fr_stos(&x, player + 0x802u, 0u);
            FR_G(&x, 0) = 0xba7b00u;
            fr_n(&x, 6u);
            cpu->ip = first_side ? 0x3b1a8u : 0x3b244u;
            fr_call(&x, 0x43888u, fr_sound_queue_command);
            FR_G(&x, 0) = 0xbb7b00u;
            fr_n(&x, 1u);
            cpu->ip = first_side ? 0x3b1b4u : 0x3b250u;
            fr_call(&x, 0x43888u, fr_sound_queue_command);
            fr_stos(&x, player + 0x802u, fr_ldos(&x, 0x500228u));
            fr_n(&x, 2u);
        }
    }
    fr_stos(&x, first_side ? 0x50022au : 0x50022cu, counter);
    fr_cmpo(&x, counter, duration);
    fr_n(&x, 3u);
    if (counter < duration)
        goto done;

stop:
    fr_st(&x, FR_G(&x, 13), 0u);
    fr_n(&x, 2u);

done:
    fr_n(&x, 1u);
    return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
}
