/* Active two-fighter camera: set the viewport offsets, ease the two
 * fighter tracking points, and choose the camera composition mode. */
#include "fight_frame_internal.h"

static void ease_point_axis(fr_ctx *x, uint32_t block, unsigned axis, uint32_t target)
{
    const uint32_t blend = fr_ld(x, FR_G(x, 13) + 0x48u);
    const uint32_t offset = 4u * axis;
    const uint32_t change = fr_subr(fr_ld(x, block + 4u + offset), target);
    uint32_t velocity = fr_addr(
        fr_mulr(blend, fr_ld(x, block + 0x10u + offset)),
        fr_mulr(fr_subr(blend, 0x3f800000u), change));
    fr_st(x, block + 0x10u + offset, velocity);
    fr_n(x, 12u);
    if (fr_bit(x, 31u, fr_ld(x, block))) {
        velocity = fr_mulr(fr_ld(x, FR_G(x, 13) + 0x20cu), velocity);
        fr_n(x, 2u);
    }

    const uint32_t cached = fr_ld(x, block + 0x1cu + offset);
    uint32_t delta = fr_subr(cached, target);
    const uint32_t speed = velocity & 0x7fffffffu;
    const uint32_t distance = delta & 0x7fffffffu;
    fr_cmpo(x, speed, distance);
    fr_n(x, 5u);
    if (speed < distance) {
        const int negative = fr_bit(x, 31u, delta);
        delta = speed | (negative ? 0x80000000u : 0u);
        fr_n(x, 2u);
    }
    fr_st(x, block + 0x1cu + offset, fr_addr(delta, cached));
    fr_st(x, block + 4u + offset, target);
    fr_n(x, 4u);
}

static void ease_camera_point(fr_ctx *x)
{
    const uint32_t fighter = FR_G(x, 7);
    const uint32_t block = FR_G(x, 5);
    const uint32_t flags = fr_ld(x, fighter + 0x1a4u);
    uint32_t point[3];

    FR_G(x, 4) = 0u;
    const int use_alt = (flags & 0x20u) != 0u;
    point[0] = fr_ld(x, fighter + (use_alt ? 0x1f4u : 0x18u));
    point[2] = fr_ld(x, fighter + (use_alt ? 0x1fcu : 0x20u));
    fr_n(x, use_alt ? 8u : 7u);
    if (fr_bit(x, 4u, flags)) {
        point[1] = fr_ld(x, fighter + 0x1f8u);
        fr_n(x, 3u);
    } else {
        point[1] = fr_addr(fr_ld(x, fighter + 0x1cu), 0x3f666666u);
        fr_n(x, 4u);
    }
    fr_n(x, 1u);
    for (unsigned axis = 0u; axis < 3u; ++axis)
        ease_point_axis(x, block, axis, point[axis]);
    /* The original vertical target is not smoothed for composition. */
    fr_st(x, block + 0x20u, point[1]);
    fr_n(x, 1u);
}

vf2_status fr_active_camera_prefix(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r;
    uint32_t task, first, second, task_flags, runtime, active;

    if (machine == NULL || cpu == NULL || cpu->ip != 0x1d458u ||
        cpu->local_frame_depth != 2u)
        return VF2_ERROR_UNSUPPORTED;
    r = cpu->registers;
    task = FR_G(&x, 13);
    first = fr_ld(&x, 0x500804u);
    second = fr_ld(&x, 0x500808u);
    task_flags = fr_ld(&x, task);
    runtime = fr_ld(&x, 0x508000u);
    active = FR_G(&x, 7);
    if (!first || !second || (active != first && active != second) ||
        fr_ldob(&x, task + 0x40u) != 2u || (task_flags & (1u << 6u)) != 0u ||
        (runtime & (1u << 5u)) != 0u || (fr_ld(&x, active) & 0x80u) == 0u ||
        x.status != VF2_OK)
        return VF2_ERROR_UNSUPPORTED;

    fr_fifo(&x, 0x0b001616u);
    fr_fifo(&x, fr_ld(&x, 0x501084u));
    fr_fifo(&x, 0x435f3333u);
    fr_st(&x, task + 0x5cu, fr_fifo_read(&x));
    fr_fifo(&x, 0x0b001616u);
    fr_fifo(&x, fr_ld(&x, 0x501088u));
    fr_fifo(&x, 0x432ccccdu);
    r[15] = fr_fifo_read(&x);
    fr_st(&x, task + 0x60u, r[15]);
    r[3] = 2u;
    r[4] = 0x1f1c0u;
    fr_cc(&x, VF2_I960_COMPARE_NONE);
    fr_n(&x, 23u);
    if (x.status != VF2_OK)
        return x.status;
    vf2_status status = vf2_i960_cpu_enter_procedure(cpu, 0x1f1c0u, 0x1d4d8u);
    if (status != VF2_OK)
        return status;
    fr_n(&x, 1u);
    r[15] = fr_ld(&x, active);
    (void)fr_bit(&x, 7u, r[15]);
    FR_G(&x, 7) = first;
    FR_G(&x, 5) = task + 0x1bcu;
    fr_n(&x, 4u);
    cpu->ip = 0x1f1d8u;
    fr_call(&x, 0x1f254u, ease_camera_point);
    FR_G(&x, 7) = second;
    FR_G(&x, 5) = task + 0x1e4u;
    fr_n(&x, 2u);
    cpu->ip = 0x1f1e8u;
    fr_call(&x, 0x1f254u, ease_camera_point);

    FR_G(&x, 7) = first;
    FR_G(&x, 8) = second;
    FR_G(&x, 5) = task + 0x1bcu;
    FR_G(&x, 6) = task + 0x1e4u;
    FR_G(&x, 0) = 0u;
    r[7] = fr_ld(&x, first + 0x1a4u);
    r[8] = fr_ld(&x, second + 0x1a4u);
    r[9] = fr_ld(&x, first + 0x804u);
    r[10] = fr_ld(&x, second + 0x804u);
    fr_n(&x, 9u);
    for (unsigned i = 7u; i <= 10u; ++i) {
        fr_n(&x, 1u);
        if (fr_bit(&x, 18u, r[i])) {
            FR_G(&x, 0) = 1u;
            break;
        }
    }
    if (FR_G(&x, 0) == 0u) {
        for (unsigned i = 7u; i <= 8u; ++i) {
            fr_n(&x, 1u);
            if (fr_bit(&x, 14u, r[i])) {
                FR_G(&x, 0) = 2u;
                break;
            }
        }
    }
    fr_n(&x, FR_G(&x, 0) == 0u ? 1u : 2u);
    FR_G(&x, 1) = fr_ldis(&x, first + 0x5b6u);
    fr_n(&x, 1u);
    cpu->ip = 0x1f244u;
    return x.status;
}
