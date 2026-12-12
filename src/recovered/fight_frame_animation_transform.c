/* Apply fighter joint transforms to the geometry coprocessor and
 * recover the constrained tracking angles used by the rendered pose. */
#include "fight_frame_internal.h"

/* Hand the evaluated joint positions and angles to the four paired arm
 * and leg solves. The coprocessor receives the two sides in bank order. */
static void send_joint_xyz(fr_ctx *x, uint32_t base)
{
    for (unsigned i = 0u; i < 3u; ++i) {
        x->cpu->registers[12u + i] = fr_ld(x, base + 4u * i);
        fr_fifo(x, x->cpu->registers[12u + i]);
    }
}

static void send_joint_angles(fr_ctx *x, uint32_t base, unsigned a, unsigned b, unsigned c)
{
    const unsigned offset[3] = {a, b, c};
    for (unsigned i = 0u; i < 3u; ++i) {
        x->cpu->registers[12u + i] = fr_ldis(x, base + offset[i]);
        fr_fifo(x, x->cpu->registers[12u + i]);
    }
}

static void emit_joint_pair(fr_ctx *x, unsigned pair, uint32_t side)
{
    static const uint8_t banks[4] = {0x30u, 0x54u, 0x84u, 0xa8u};
    const uint32_t bank = (side & 1u) ? 0x3b00u : 0x3a00u;
    uint32_t *const r = x->cpu->registers;

    if (pair == 0u || pair == 1u || pair == 3u)
        fr_fifo(x, 0x01000202u);
    if (pair == 0u || pair == 2u)
        fr_fifo(x, 0x00800101u);
    fr_fifo(x, 0x09801313u);
    fr_fifo(x, 0x09801313u);
    fr_fifo(x, 0x09801313u);
    (void)fr_fifo_read(x);
    fr_fifo(x, 0x35806b6bu);
    send_joint_xyz(x, FR_G(x, 6));
    send_joint_angles(x, FR_G(x, 5), 4u, 2u, 0u);
    send_joint_angles(x, FR_G(x, 3), 2u, 0u, 4u);
    send_joint_xyz(x, FR_G(x, 4));
    r[12] = fr_ld(x, FR_G(x, 6) + 16u);
    r[13] = fr_ld(x, FR_G(x, 6) + 12u);
    fr_fifo(x, r[12]);
    fr_fifo(x, r[13]);

    (void)fr_bit(x, 0u, side);
    fr_fifo(x, bank + banks[pair]);
    fr_fifo(x, bank + banks[pair] - 12u);
    fr_fifo(x, pair >= 2u);
    FR_G(x, 6) += 20u;
    FR_G(x, 5) += 6u;
    FR_G(x, 4) += 12u;
    FR_G(x, 3) += 6u;
    FR_G(x, 1) += 1u;
    FR_G(x, 0) += 14u;
    r[15] = fr_fifo_read(x);
    /* This is a continuing CPU procedure: preserve the local registers
     * the next call saves, including the final bus response. */
    fr_n(x, (pair == 1u ? 43u : pair == 3u ? 44u : 45u) +
            ((side & 1u) == 0u));
}

static uint32_t animation_tail_frame(const vf2_i960_cpu *cpu, unsigned depth)
{
    if (depth == 4u && cpu->local_frames[3].registers[2] == 0x1abf8u &&
        cpu->local_frames[2].registers[2] == 0x14400u)
        return 0x1abf8u;
    if (depth == 4u && cpu->local_frames[3].registers[2] == 0x3acccu) {
        const uint32_t resume = cpu->local_frames[2].registers[2];
        if (resume == 0x3af78u || resume == 0x3b014u ||
            resume == 0x3abe0u || resume == 0x3abf8u)
            return 0x3acccu;
    }
    if (depth == 3u) {
        const uint32_t resume = cpu->local_frames[2].registers[2];
        if (resume == 0x3ae08u || resume == 0x3aec4u || resume == 0x14414u)
            return resume;
    }
    return 0u;
}

uint32_t fr_animation_tail_child(const vf2_i960_cpu *cpu)
{
    if (cpu == NULL || cpu->local_frame_depth < 4u ||
        !animation_tail_frame(cpu, cpu->local_frame_depth - 1u))
        return 0u;
    const uint32_t resume = cpu->local_frames[cpu->local_frame_depth - 1u].registers[2];
    if (cpu->ip == 0x2901cu &&
        (resume == 0x27d94u || resume == 0x27dd0u || resume == 0x27fa4u))
        return resume;
    if (cpu->ip == 0x29414u && resume == 0x28178u)
        return resume;
    return 0u;
}

int fr_animation_tail_address(const vf2_i960_cpu *cpu)
{
    if (cpu == NULL || !animation_tail_frame(cpu, cpu->local_frame_depth))
        return 0;
    switch (cpu->ip) {
    case 0x27d04u: case 0x27d94u: case 0x27dd0u: case 0x27fa4u: case 0x28178u: return 1;
    default: return 0;
    }
}

vf2_status fr_animation_tail_step(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    if (!m || !fr_animation_tail_address(cpu)) return VF2_ERROR_UNSUPPORTED;

    const uint32_t player = FR_G(&x, 7);
    const uint32_t side = fr_ldob(&x, player + 4u);
    const uint32_t bank = (side & 1u) ? 0x3b00u : 0x3a00u;
    uint32_t *const r = cpu->registers;
    uint32_t target, ret;
    if (x.status != VF2_OK) return x.status;
    switch (cpu->ip) {
    case 0x27d04u:
        fr_fifo(&x, 0x31006262u);
        send_joint_xyz(&x, player + 0x80u);
        send_joint_angles(&x, player, 0x144u, 0x142u, 0x140u);
        send_joint_angles(&x, player, 0xc02u, 0xc00u, 0xc04u);
        fr_fifo(&x, 0x33806767u);
        (void)fr_bit(&x, 0u, side);
        fr_fifo(&x, bank);
        FR_G(&x, 6) = 0x296a0u;
        FR_G(&x, 5) = player + 0xba8u;
        FR_G(&x, 4) = player + 0xb00u;
        FR_G(&x, 1) = 1u;
        FR_G(&x, 0) = player + 0x146u;
        FR_G(&x, 3) = player + 0xc06u;
        r[15] = 0x00800101u;
        fr_fifo(&x, r[15]);
        fr_n(&x, (side & 1u) ? 28u : 29u);
        target = 0x2901cu;
        ret = 0x27d94u;
        break;
    case 0x27d94u:
        fr_fifo(&x, 0x33806767u);
        (void)fr_bit(&x, 0u, side);
        fr_fifo(&x, bank + 12u);
        r[15] = 0x00800101u;
        fr_fifo(&x, r[15]);
        fr_n(&x, (side & 1u) ? 8u : 9u);
        target = 0x2901cu;
        ret = 0x27dd0u;
        break;
    case 0x27dd0u:
        emit_joint_pair(&x, 0u, side);
        emit_joint_pair(&x, 1u, side);
        r[15] = 0x01000202u;
        fr_fifo(&x, r[15]);
        fr_n(&x, 2u);
        target = 0x2901cu;
        ret = 0x27fa4u;
        break;
    case 0x27fa4u:
        emit_joint_pair(&x, 2u, side);
        emit_joint_pair(&x, 3u, side);
        r[15] = 0x01000202u;
        fr_fifo(&x, r[15]);
        fr_n(&x, 2u);
        target = 0x29414u;
        ret = 0x28178u;
        break;
    case 0x28178u:
        fr_stos(&x, player + 0xc4cu, fr_ldos(&x, player + 0x1a8u));
        fr_n(&x, 3u);
        return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, m) : x.status;
    default: return VF2_ERROR_UNSUPPORTED;
    }
    if (x.status != VF2_OK) return x.status;
    fr_n(&x, 1u);
    return vf2_i960_cpu_enter_procedure(cpu, target, ret);
}

vf2_status fr_animation_tail_adjust_height(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    if (!m || cpu->ip != 0x29414u || !fr_animation_tail_child(cpu))
        return VF2_ERROR_UNSUPPORTED;
    const uint32_t player = FR_G(&x, 7);
    const uint32_t type = fr_ldob(&x, player + 0x1b1u);
    if (x.status != VF2_OK || type == 6u || type == 8u || type == 10u)
        return VF2_ERROR_UNSUPPORTED;

    fr_cmpo(&x, 8u, type);
    fr_st(&x, player + 0xc50u, 0u);
    fr_n(&x, 8u);
    return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, m) : x.status;
}

static void log_joint_angle(fr_ctx *x, uint32_t angle, uint32_t command)
{
    fr_cmpi(x, 0u, angle);
    fr_n(x, 1u);
    if (angle != 0u) {
        const uint32_t cursor = fr_ld(x, 0x5001e4u);
        fr_st(x, 0x90e000u + cursor, angle);
        fr_stob(x, 0x5001e4u, cursor + 4u);
        fr_fifo(x, command);
        fr_n(x, 6u);
    }
}

/* Advance the tracking twist at most one notch per frame and preserve
 * the equivalent angle when the fighter's pose is mirrored. */
static void adjust_tracking_twist(fr_ctx *x, uint32_t player)
{
    const uint32_t mode = fr_ld(x, player + 0x1a4u);
    fr_n(x, 4u);
    if (!(mode & 0x16000u)) {
        fr_n(x, 3u);
        if (mode & 0x20cu) {
            uint32_t point[3];
            fr_fifo(x, 0x35006a6au);
            send_joint_xyz(x, player + 0xb0cu);
            for (unsigned i = 0u; i < 3u; ++i) point[i] = fr_fifo_read(x);
            fr_fifo(x, 0x13802727u);
            fr_fifo(x, point[0]);
            fr_fifo(x, point[2]);
            int32_t aim = (int32_t)fr_fifo_read_short(x);
            const int mirror = (fr_ld(x, player) & 64u) != 0u;
            fr_n(x, 14u);
            if (mirror) {
                aim = -aim;
                fr_n(x, 1u);
            }
            if (aim < 0) {
                aim = 0;
                fr_n(x, 1u);
            } else {
                fr_n(x, 2u);
                if (aim <= 0x2000) {
                    aim /= 2;
                    fr_n(x, 2u);
                } else {
                    fr_n(x, 2u);
                    if (aim > 0x6000) return;
                    aim = 0x1000;
                    fr_n(x, 2u);
                }
            }
            int32_t previous = (int32_t)fr_ldis(x, player + 0xbe6u);
            fr_n(x, 6u);
            if (mirror) {
                previous = -previous;
                fr_n(x, 1u);
            }
            if (aim - previous > 0x100) {
                aim = previous + 0x100;
                fr_n(x, 3u);
                if (aim > 0x1000) {
                    aim = 0x1000;
                    fr_n(x, 2u);
                }
            } else {
                fr_n(x, 2u);
                if (aim - previous < -0x100) {
                    aim = previous - 0x100;
                    fr_n(x, 2u);
                    if (aim < 0) {
                        aim = 0;
                        fr_n(x, 1u);
                    }
                }
            }
            if (mirror) {
                aim = -aim;
                fr_n(x, 1u);
            }
            fr_stos(x, player + 0xbe6u, (uint32_t)aim);
            fr_n(x, 3u);
            return;
        }
    }
    fr_stos(x, player + 0xbe6u, 0u);
    fr_n(x, 3u);
}

static int32_t limit_twist(fr_ctx *x, int32_t angle, int32_t cap)
{
    fr_cmpi(x, (uint32_t)cap, (uint32_t)angle);
    fr_n(x, 2u);
    if (angle < cap) {
        fr_cmpi(x, (uint32_t)-cap, (uint32_t)angle);
        fr_n(x, 2u);
        if (angle < -cap) {
            angle = -cap;
            fr_n(x, 1u);
        }
    } else {
        angle = cap;
        fr_n(x, 2u);
    }
    return angle;
}

static void derive_yaw_pitch(fr_ctx *x, uint32_t point[3], uint32_t dest)
{
    uint32_t yaw = 0u;
    uint32_t pitch = 0u;
    const uint32_t player = FR_G(x, 7);
    const uint32_t joint = FR_G(x, 1);
    uint32_t flags = 0u;
    int smooth = 0;

    fr_n(x, 1u);
    if (joint == 2u) {
        flags = fr_ld(x, player);
        fr_n(x, 2u);
        if (flags & (1u << 21u)) {
            fr_st(x, player, flags & ~(1u << 21u));
            fr_n(x, 3u);
        } else {
            int set_yaw = 1;
            fr_n(x, 1u);
            if ((int32_t)point[1] < 0) {
                point[1] = 0u;
                fr_n(x, 2u);
                if ((int32_t)point[0] >= 0) {
                    fr_n(x, 3u);
                    if (fr_f(0x3f000000u) >= fr_f(point[0])) {
                        const uint32_t previous = fr_ldos(x, dest + 4u);
                        set_yaw = previous != 0x8000u;
                        fr_n(x, 3u + (unsigned)set_yaw);
                    }
                } else {
                    fr_n(x, 3u);
                    if (fr_f(0xbf000000u) <= fr_f(point[0])) {
                        set_yaw = fr_ldos(x, dest + 4u) != 0u;
                        fr_n(x, 2u);
                    }
                }
            }
            if (set_yaw) {
                const int32_t former = (int32_t)fr_ldis(x, dest + 4u);
                fr_fifo(x, 0x13802727u);
                fr_fifo(x, point[0]);
                fr_fifo(x, point[1]);
                const int32_t wanted = (int32_t)(0u - fr_fifo_read(x));
                fr_n(x, 9u);
                const int32_t angle = limit_twist(x, wanted - former, 0x800) + former;
                fr_stos(x, dest + 4u, (uint32_t)angle);
                fr_n(x, 2u);
            }
            smooth = 1;
        }
    }

    if (!smooth) {
        fr_fifo(x, 0x13802727u);
        fr_fifo(x, point[0]);
        fr_fifo(x, point[1]);
        yaw = 0u - fr_fifo_read_short(x);
        fr_stos(x, dest + 4u, yaw);
        fr_n(x, 7u);
    }
    fr_fifo(x, 0x16802d2du);
    fr_fifo(x, point[0]);
    fr_fifo(x, point[1]);
    const uint32_t distance = fr_fifo_read(x);
    fr_fifo(x, 0x13802727u);
    fr_fifo(x, distance);
    fr_fifo(x, point[2]);
    pitch = fr_fifo_read_short(x);
    fr_n(x, 10u);

    if (smooth) {
        const int32_t former = (int32_t)fr_ldis(x, dest + 2u);
        FR_G(x, 2) = (uint32_t)former;
        fr_n(x, 3u);
        const int32_t step = limit_twist(x, (int32_t)pitch - former, 0x400);
        fr_n(x, 1u);
        pitch = (uint32_t)limit_twist(x, step + former, 0x2000);
        fr_stos(x, dest + 2u, pitch);
        fr_n(x, 2u);
    } else {
        fr_stos(x, dest + 2u, pitch);
        fr_n(x, 1u);
        log_joint_angle(x, yaw, 0x37006e6eu);
        log_joint_angle(x, pitch, 0x36806d6du);
    }
}

vf2_status fr_animation_tail_adjust_joint(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    if (!m || cpu->ip != 0x2901cu || !fr_animation_tail_child(cpu))
        return VF2_ERROR_UNSUPPORTED;

    const uint32_t player = FR_G(&x, 7);
    const uint32_t joint = FR_G(&x, 1);
    const uint32_t dest = FR_G(&x, 0);
    if (joint != 1u && joint != 2u && joint != 5u) return VF2_ERROR_UNSUPPORTED;
    fr_n(&x, 1u);
    if (joint == 2u) {
        fr_n(&x, 1u);
        log_joint_angle(&x, fr_ldis(&x, player + 0xbe6u), 0x36006c6cu);
    }
    fr_fifo(&x, 0x03000606u);
    send_joint_xyz(&x, FR_G(&x, 6));
    fr_fifo(&x, 0x1f803f3fu);
    send_joint_angles(&x, FR_G(&x, 5), 4u, 2u, 0u);
    FR_G(&x, 5) += 6u;
    const uint32_t offsets = FR_G(&x, 3);
    fr_n(&x, 11u);
    log_joint_angle(&x, fr_ldis(&x, offsets + 2u), 0x36806d6du);
    log_joint_angle(&x, fr_ldis(&x, offsets), 0x36006c6cu);
    log_joint_angle(&x, fr_ldis(&x, offsets + 4u), 0x37006e6eu);
    FR_G(&x, 3) += 6u;
    fr_n(&x, 6u);
    if (fr_bit(&x, joint, fr_ldob(&x, player + 0xbdcu))) {
        fr_n(&x, 3u);
        log_joint_angle(&x, fr_ldos(&x, dest + 4u), 0x37006e6eu);
        log_joint_angle(&x, fr_ldos(&x, dest + 2u), 0x36806d6du);
    } else {
        fr_n(&x, 1u);
        if (joint == 1u) adjust_tracking_twist(&x, player);
        uint32_t point[3];
        fr_fifo(&x, 0x35006a6au);
        send_joint_xyz(&x, FR_G(&x, 4));
        for (unsigned i = 0u; i < 3u; ++i) point[i] = fr_fifo_read(&x);
        fr_n(&x, 5u);
        derive_yaw_pitch(&x, point, dest);
    }
    FR_G(&x, 6) += 12u;
    FR_G(&x, 4) += 12u;
    FR_G(&x, 0) += 6u;
    FR_G(&x, 1) += 1u;
    fr_n(&x, 5u);
    return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, m) : x.status;
}
