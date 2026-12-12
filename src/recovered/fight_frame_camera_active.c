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

/* Resolve horizontal separation and heading from the two tracking points.
 * The rest of the composition task starts with the selected angle in r6. */
vf2_status fr_active_camera_heading(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r;
    uint32_t task;
    int hold = 0;

    if (machine == NULL || cpu == NULL || cpu->ip != 0x1f244u ||
        cpu->local_frame_depth != 3u)
        return VF2_ERROR_UNSUPPORTED;
    r = cpu->registers;
    task = FR_G(&x, 13);
    vf2_status status = vf2_i960_cpu_enter_procedure(cpu, 0x1f40cu, 0x1f248u);
    if (status != VF2_OK)
        return status;
    fr_n(&x, 1u);

    r[8] = fr_ld(&x, FR_G(&x, 5) + 0x1cu);
    r[9] = fr_ld(&x, FR_G(&x, 5) + 0x24u);
    r[10] = fr_ld(&x, FR_G(&x, 6) + 0x1cu);
    r[11] = fr_ld(&x, FR_G(&x, 6) + 0x24u);
    r[15] = fr_ldis(&x, task + 0xf8u);
    fr_stos(&x, task + 0x24u, r[15]);
    fr_cmpo(&x, 1u, FR_G(&x, 0));
    fr_n(&x, 7u);
    if (FR_G(&x, 0) == 1u) {
        r[5] = fr_ldob(&x, task + 0x2d1u);
        fr_stob(&x, task + 0x2d0u, r[5]);
        fr_n(&x, 3u);
        cpu->ip = 0x1f6fcu;
        return x.status;
    }

    fr_fifo(&x, 0x15802b2bu);
    fr_fifo(&x, r[8]);
    fr_fifo(&x, r[10]);
    fr_fifo(&x, r[9]);
    fr_fifo(&x, r[11]);
    r[4] = fr_fifo_read(&x);
    r[15] = 0x17802f2fu;
    fr_fifo(&x, r[15]);
    fr_fifo(&x, r[9]);
    fr_fifo(&x, r[11]);
    fr_fifo(&x, r[10]);
    fr_fifo(&x, r[8]);
    r[6] = fr_fifo_read(&x);
    fr_st(&x, task + 0x2d8u, r[4]);
    r[5] = 0u;
    r[3] = fr_ld(&x, task + 0x4cu);
    fr_cmpo(&x, r[4], r[3]);
    fr_n(&x, 18u);

    if (r[4] <= r[3]) {
        r[15] = fr_ld(&x, FR_G(&x, 7) + 0x1a4u);
        hold = fr_bit(&x, 4u, r[15]);
        fr_n(&x, 2u);
        if (!hold) {
            r[15] = fr_ld(&x, FR_G(&x, 8) + 0x1a4u);
            hold = fr_bit(&x, 4u, r[15]);
            fr_n(&x, 2u);
        }
        if (!hold) {
            r[3] = fr_ldob(&x, task + 0x2d1u);
            r[5] = fr_ldob(&x, task + 0x2d0u);
            fr_cmpo(&x, r[5], r[3]);
            fr_n(&x, 3u);
            if (r[5] < r[3]) {
                ++r[5];
                hold = 1;
                fr_n(&x, 1u);
            }
        }
    }
    fr_stob(&x, task + 0x2d0u, r[5]);
    if (hold) {
        r[6] = fr_ldis(&x, task + 0x26u);
        fr_n(&x, 3u);
    } else {
        r[6] += 0x4000u;
        r[3] = r[6] - fr_ldis(&x, task + 0x26u) + 0x4000u;
        r[13] = 0x4000u;
        fr_n(&x, 8u);
        if (fr_bit(&x, 15u, r[3])) {
            r[6] ^= 0x8000u;
            fr_n(&x, 1u);
        }
    }
    fr_stos(&x, task + 0x17cu, r[6]);
    fr_n(&x, 1u);
    cpu->ip = 0x1f4d8u;
    return x.status;
}

/* Compute the frame-specific angular allowance from the distance of the
 * fighters and their two tracking velocities. */
vf2_status fr_active_camera_allowance(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r;
    uint32_t task, low, high;

    if (machine == NULL || cpu == NULL || cpu->ip != 0x1f4d8u ||
        cpu->local_frame_depth != 4u)
        return VF2_ERROR_UNSUPPORTED;
    r = cpu->registers;
    task = FR_G(&x, 13);
    low = fr_ld(&x, task + 0x1b4u);
    high = fr_ld(&x, task + 0x1b8u);
    r[14] = fr_subr(low, high);
    fr_cmpr(&x, low, r[4]);
    fr_n(&x, 5u);
    if (cpu->compare_result != VF2_I960_COMPARE_LESS) {
        r[4] = low;
        fr_n(&x, 2u);
    } else {
        fr_cmpr(&x, high, r[4]);
        fr_n(&x, 2u);
        if (cpu->compare_result != VF2_I960_COMPARE_GREATER) {
            r[4] = high;
            fr_n(&x, 1u);
        }
    }
    r[4] = fr_divr(r[14], fr_subr(low, r[4]));
    r[12] = fr_ldis(&x, task + 0x1b0u);
    r[13] = fr_ldis(&x, task + 0x1b2u) - r[12];
    r[13] = fr_cvtri(&x, fr_mulr(r[4], fr_cvtir(r[13])));
    r[7] = r[12] + r[13];
    fr_stos(&x, task + 0x1aeu, r[7]);
    r[5] = fr_ldis(&x, task + 0x26u);
    r[3] = (uint32_t)(int32_t)(int16_t)(r[6] - r[5]);
    fr_n(&x, 14u);

    uint32_t length[2];
    for (unsigned fighter = 0u; fighter < 2u; ++fighter) {
        const uint32_t block = FR_G(&x, 5u + fighter);
        fr_fifo(&x, 0x17002e2eu);
        for (unsigned axis = 0u; axis < 3u; ++axis) {
            r[15] = fr_ld(&x, block + 0x10u + 4u * axis);
            fr_fifo(&x, r[15]);
        }
        length[fighter] = fr_fifo_read(&x);
        fr_n(&x, 9u);
    }
    FR_G(&x, 3) = length[0];
    r[12] = fr_mulr(fr_ld(&x, 0x50a150u), 0x44fa0000u);
    r[4] = fr_cvtri(&x, fr_mulr(fr_addr(length[0], length[1]), r[12]));
    fr_stos(&x, task + 0x1acu, r[4]);
    r[13] = fr_ldis(&x, task + 0x1a8u);
    fr_cmpi(&x, r[13], r[4]);
    fr_n(&x, 9u);
    if (cpu->compare_result == VF2_I960_COMPARE_GREATER) {
        r[13] = r[4];
        fr_n(&x, 1u);
    }
    cpu->ip = 0x1f5b8u;
    return x.status;
}

/* Limit the heading delta, then rotate the camera's X/Z displacement
 * around the midpoint of the fighters' eased tracking points. */
vf2_status fr_active_camera_rotate(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r;
    uint32_t task;

    if (machine == NULL || cpu == NULL || cpu->ip != 0x1f5b8u ||
        cpu->local_frame_depth != 4u)
        return VF2_ERROR_UNSUPPORTED;
    r = cpu->registers;
    task = FR_G(&x, 13);
    fr_cmpo(&x, 2u, FR_G(&x, 0));
    fr_n(&x, 1u);
    if (FR_G(&x, 0) == 2u) {
        r[4] = fr_ldis(&x, task + 0x1b2u);
        fr_n(&x, 2u);
        if (fr_bit(&x, 15u, r[3])) {
            r[4] = 0u - r[4];
            fr_cmpi(&x, r[3], r[4]);
            fr_n(&x, 2u);
            if ((int32_t)r[3] >= (int32_t)r[4])
                goto done;
        } else {
            fr_cmpi(&x, r[3], r[4]);
            fr_n(&x, 1u);
            if ((int32_t)r[3] <= (int32_t)r[4])
                goto done;
            fr_n(&x, 1u);
        }
        r[15] = fr_ldob(&x, task + 0x1aau);
        fr_cmpo(&x, 1u, r[15]);
        fr_n(&x, 2u);
        if (r[15] != 1u) {
            r[6] -= r[4];
            fr_n(&x, 2u);
            goto rotate;
        }
        FR_G(&x, 0) = 1u;
        r[7] = 0x3fffu;
        fr_n(&x, 2u);
    }

    r[15] = 0x400u;
    r[7] -= r[15];
    fr_n(&x, 3u);
    if (!fr_bit(&x, 15u, r[3])) {
        fr_cmpi(&x, r[3], r[7]);
        fr_n(&x, 1u);
        if ((int32_t)r[3] > (int32_t)r[7])
            goto snap;
        fr_cmpi(&x, r[13], r[3]);
        fr_n(&x, 1u);
        if ((int32_t)r[13] > (int32_t)r[3]) {
            r[13] = r[3];
            fr_n(&x, 1u);
        }
        fr_n(&x, 1u);
    } else {
        r[7] = 0u - r[7];
        fr_cmpi(&x, r[3], r[7]);
        fr_n(&x, 2u);
        if ((int32_t)r[3] < (int32_t)r[7])
            goto snap;
        r[13] = 0u - r[13];
        fr_cmpi(&x, r[13], r[3]);
        fr_n(&x, 2u);
        if ((int32_t)r[13] < (int32_t)r[3]) {
            r[13] = r[3];
            fr_n(&x, 1u);
        }
    }
    r[6] = r[5] + r[13];
    fr_n(&x, 2u);
    goto rotate;

snap:
    r[14] = fr_ldob(&x, task + 0x1aau);
    fr_cmpo(&x, 0u, r[14]);
    fr_n(&x, 2u);
    if (!r[14]) {
        r[6] -= r[7];
        fr_n(&x, 1u);
    }

rotate:
    fr_stos(&x, task + 0x26u, r[6]);
    r[3] = r[6] - r[5];
    r[4] = fr_mulr(0x3f000000u, fr_addr(r[8], r[10]));
    r[5] = fr_mulr(0x3f000000u, fr_addr(r[9], r[11]));
    for (unsigned axis = 0u; axis < 2u; ++axis) {
        fr_fifo(&x, 0x0a001414u);
        fr_fifo(&x, fr_ld(&x, task + 0x18u + 8u * axis));
        fr_fifo(&x, r[4u + axis]);
        r[12u + axis] = fr_fifo_read(&x);
    }
    fr_fifo(&x, 0x2d805b5bu);
    fr_fifo(&x, r[3]);
    fr_fifo(&x, r[12]);
    fr_fifo(&x, r[13]);
    for (unsigned axis = 0u; axis < 2u; ++axis)
        fr_st(&x, task + 0x18u + 8u * axis, fr_fifo_read(&x));
    for (unsigned axis = 0u; axis < 2u; ++axis) {
        const uint32_t address = task + 0x18u + 8u * axis;
        fr_fifo(&x, 0x09801313u);
        fr_fifo(&x, r[4u + axis]);
        fr_fifo(&x, fr_ld(&x, address));
        r[15] = fr_fifo_read(&x);
        fr_st(&x, address, r[15]);
    }
    fr_n(&x, 43u);

done:
    cpu->ip = 0x1f6fcu;
    return x.status;
}

static void camera_rotate_tracking_targets(fr_ctx *x)
{
    uint32_t *const r = x->cpu->registers;

    for (unsigned fighter = 0u; fighter < 2u; ++fighter) {
        const unsigned base = 8u + 2u * fighter;
        for (unsigned axis = 0u; axis < 2u; ++axis) {
            fr_fifo(x, 0x0a001414u);
            fr_fifo(x, r[base + axis]);
            fr_fifo(x, r[4u + axis]);
            r[12u + axis] = fr_fifo_read(x);
        }
        FR_G(x, 0) = 0u - r[6];
        r[15] = 0x2d805b5bu;
        fr_fifo(x, r[15]);
        fr_fifo(x, FR_G(x, 0));
        fr_fifo(x, r[12]);
        fr_fifo(x, r[13]);
        r[base] = fr_fifo_read(x);
        r[base + 1u] = fr_fifo_read(x);
        fr_n(x, 18u);
    }
}

/* Rotate each fighter into camera space and derive the minimum camera
 * distance needed to keep the higher tracking point in view. */
vf2_status fr_active_camera_view_targets(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r;
    uint32_t task;

    if (machine == NULL || cpu == NULL || cpu->ip != 0x1f6fcu ||
        cpu->local_frame_depth != 4u)
        return VF2_ERROR_UNSUPPORTED;
    r = cpu->registers;
    task = FR_G(&x, 13);
    fr_stob(&x, task + 0x1aau, FR_G(&x, 0));
    r[6] = fr_ldis(&x, task + 0x26u);
    r[4] = fr_ld(&x, task + 0x18u);
    r[5] = fr_ld(&x, task + 0x20u);
    fr_n(&x, 4u);

    camera_rotate_tracking_targets(&x);
    r[6] = r[7] = 0u;
    for (unsigned i = 0u; i < 4u; ++i)
        fr_st(&x, task + 0x180u + 4u * i, r[8u + i]);
    fr_n(&x, 4u);

    r[3] = fr_ld(&x, FR_G(&x, 5) + 0x20u);
    r[4] = fr_ld(&x, FR_G(&x, 6) + 0x20u);
    r[5] = r[3];
    fr_cmpr(&x, r[3], r[4]);
    fr_n(&x, 5u);
    if (!fr_ge(&x)) {
        r[5] = r[4];
        fr_n(&x, 1u);
    }
    r[5] = fr_mulr(fr_ld(&x, task + 0x60u), fr_addr(0x3f666666u, r[5]));
    r[13] = fr_ld(&x, task + 0x54u);
    r[14] = fr_ld(&x, task + 0x64u);
    r[3] = fr_subr(r[13], r[14]);
    r[5] = fr_divr(r[3], r[5]);
    fr_st(&x, task + 0x190u, r[5]);
    fr_n(&x, 9u);
    cpu->ip = 0x1f804u;
    return x.status;
}

/* Enforce the screen margins and camera floor, then record whether the
 * unsmoothed tracking points are outside the updated horizontal view. */
vf2_status fr_active_camera_frame(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r;
    uint32_t task, required, margin;

    if (machine == NULL || cpu == NULL || cpu->ip != 0x1f804u ||
        cpu->local_frame_depth != 4u)
        return VF2_ERROR_UNSUPPORTED;
    r = cpu->registers;
    task = FR_G(&x, 13);
    required = fr_addr(fr_subr(r[8], r[10]) & 0x7fffffffu,
                       fr_mulr(0x40000000u, fr_ld(&x, task + 0x50u)));
    r[4] = fr_divr(fr_mulr(0x40000000u, fr_ld(&x, task + 0x44u)),
                    fr_mulr(fr_ld(&x, task + 0x5cu), required));
    fr_st(&x, task + 0x194u, r[4]);
    fr_cmpr(&x, r[5], r[4]);
    fr_n(&x, 15u);
    if (!fr_ge(&x)) {
        r[5] = r[4];
        fr_n(&x, 1u);
    }
    r[4] = fr_divr(fr_ld(&x, task + 0x58u),
                    fr_mulr(0x3fe66666u, fr_ld(&x, task + 0x60u)));
    fr_st(&x, task + 0x198u, r[4]);
    fr_cmpr(&x, r[5], r[4]);
    fr_n(&x, 8u);
    if (!fr_ge(&x)) {
        r[5] = r[4];
        fr_n(&x, 1u);
    }
    FR_G(&x, 0) = r[9];
    fr_cmpr(&x, r[9], r[11]);
    fr_n(&x, 3u);
    if (cpu->compare_result == VF2_I960_COMPARE_GREATER) {
        FR_G(&x, 0) = r[11];
        fr_n(&x, 1u);
    }
    r[7] = fr_subr(r[5], FR_G(&x, 0));
    fr_st(&x, task + 0x19cu, r[7]);
    margin = fr_subr(fr_ld(&x, task + 0x50u),
        fr_divr(fr_ld(&x, task + 0x5cu), fr_mulr(fr_ld(&x, task + 0x44u), r[5])));
    fr_st(&x, task + 0x1a0u, margin);
    fr_n(&x, 9u);
    r[6] = r[5] = 0u;
    for (unsigned fighter = 0u; fighter < 2u; ++fighter) {
        const uint32_t sideways = r[8u + 2u * fighter];
        fr_n(&x, 2u);
        if ((sideways & 0x7fffffffu) > margin) {
            const uint32_t signed_margin = (margin & 0x7fffffffu) | (sideways & 0x80000000u);
            r[fighter ? 5u : 6u] = fr_subr(signed_margin, sideways);
            fr_n(&x, 3u);
        }
    }
    fr_n(&x, 1u);
    fr_cmpr(&x, r[6] & 0x7fffffffu, r[5] & 0x7fffffffu);
    fr_n(&x, 4u);
    if (!fr_ge(&x)) {
        r[6] = r[5];
        fr_n(&x, 1u);
    }
    fr_st(&x, task + 0x1a4u, r[6]);
    fr_n(&x, 1u);

    /* Set the camera height using the shallower fighter's depth. */
    r[5] = fr_ld(&x, task + 0x54u) ^ UINT32_C(0x80000000);
    r[4] = r[9];
    fr_cmpr(&x, r[9], r[11]);
    fr_n(&x, 5u);
    if (cpu->compare_result == VF2_I960_COMPARE_GREATER) {
        r[4] = r[11];
        fr_n(&x, 1u);
    }
    r[4] = fr_subr(r[7], r[4]);
    r[12] = fr_ldis(&x, task + 0x24u);
    fr_fifo(&x, 0x12002424u);
    fr_fifo(&x, r[12]);
    fr_fifo(&x, r[4]);
    r[13] = fr_fifo_read(&x);
    r[5] = fr_mulr(r[4], r[5]);
    fr_fifo(&x, 0x11002222u);
    fr_fifo(&x, r[12]);
    r[3] = fr_fifo_read(&x);
    r[5] = fr_divr(r[3], r[5]);
    r[5] = fr_divr(fr_ld(&x, task + 0x60u), r[5]);
    r[5] = fr_subr(r[13], r[5]);
    fr_st(&x, task + 0x1cu, r[5]);
    fr_n(&x, 17u);

    fr_fifo(&x, 0x2d805b5bu);
    fr_fifo(&x, fr_ldis(&x, task + 0x26u));
    fr_fifo(&x, r[6]);
    fr_fifo(&x, r[7]);
    r[12] = fr_fifo_read(&x);
    r[13] = fr_fifo_read(&x);
    fr_n(&x, 8u);
    for (unsigned axis = 0u; axis < 2u; ++axis) {
        const uint32_t address = task + 0x18u + 8u * axis;
        fr_fifo(&x, 0x09801313u);
        fr_fifo(&x, r[12u + axis]);
        fr_fifo(&x, fr_ld(&x, address));
        fr_st(&x, address, fr_fifo_read(&x));
        fr_n(&x, 7u);
    }

    for (unsigned fighter = 0u; fighter < 2u; ++fighter) {
        const uint32_t block = FR_G(&x, 5u + fighter);
        r[8u + 2u * fighter] = fr_ld(&x, block + 4u);
        r[9u + 2u * fighter] = fr_ld(&x, block + 0x0cu);
    }
    r[6] = fr_ldis(&x, task + 0x26u);
    r[4] = fr_ld(&x, task + 0x18u);
    r[5] = fr_ld(&x, task + 0x20u);
    fr_n(&x, 7u);
    camera_rotate_tracking_targets(&x);
    for (unsigned fighter = 0u; fighter < 2u; ++fighter) {
        const uint32_t block = FR_G(&x, 5u + fighter);
        uint32_t flags = fr_ld(&x, block) & 0x7fffffffu;
        r[4] = fr_subr(fr_ld(&x, task + 0x50u),
                      fr_divr(fr_ld(&x, task + 0x5cu), r[9u + 2u * fighter]));
        r[3] = r[8u + 2u * fighter] & 0x7fffffffu;
        fr_cmpi(&x, r[3], r[4]);
        fr_n(&x, 8u);
        if ((int32_t)r[3] >= (int32_t)r[4]) {
            flags |= 0x80000000u;
            fr_n(&x, 1u);
        }
        fr_st(&x, block, flags);
        fr_n(&x, 1u);
    }

    if (x.status != VF2_OK)
        return x.status;
    fr_n(&x, 1u);
    return vf2_i960_cpu_return_procedure(cpu, machine);
}

/* Constrain the camera against the stage floor, classify its position and
 * prepare the per-fighter lighting inputs before viewport construction. */
vf2_status fr_active_camera_environment(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r;
    uint32_t task, profile_index, profile;

    if (machine == NULL || cpu == NULL || cpu->ip != 0x1d4d8u ||
        cpu->local_frame_depth != 2u)
        return VF2_ERROR_UNSUPPORTED;
    r = cpu->registers;
    task = FR_G(&x, 13);
    profile_index = fr_ldob(&x, 0x500064u);
    profile = fr_ldos(&x, 0x6eea0u + (profile_index << 8u));
    if ((profile & (1u << 4u)) != 0u || x.status != VF2_OK)
        return VF2_ERROR_UNSUPPORTED;

    for (unsigned i = 0u; i < 3u; ++i)
        FR_G(&x, i) = fr_ld(&x, task + 0x18u + 4u * i);
    r[15] = 0x12002424u;
    fr_fifo(&x, r[15]);
    fr_fifo(&x, fr_ldis(&x, 0x50a024u));
    fr_fifo(&x, FR_G(&x, 0));
    r[13] = 0x3d4ccccdu;
    r[14] = fr_addr(r[13], fr_fifo_read(&x));
    fr_cmpr(&x, FR_G(&x, 1), r[14]);
    fr_n(&x, 11u);
    if (!fr_ge(&x)) {
        FR_G(&x, 1) = r[14];
        fr_st(&x, task + 0x1cu, r[14]);
        fr_n(&x, 2u);
    }
    r[12] = profile_index;
    r[4] = profile_index << 8u;
    r[3] = profile;
    fr_n(&x, 5u);
    if (fr_bit(&x, 3u, profile)) {
        r[13] = 0xbd178d50u;
        r[14] = fr_ld(&x, 0x50a014u);
        r[15] = fr_addr(r[13], r[14]);
        fr_st(&x, 0x50a014u, r[15]);
        fr_n(&x, 4u);
    }
    fr_cc(&x, VF2_I960_COMPARE_NONE);
    cpu->ip = 0x1d5d0u;
    fr_call(&x, 0x214dcu, fr_area_check_214dc);
    fr_stob(&x, task + 0xfau, FR_G(&x, 0));
    fr_n(&x, 1u);
    cpu->ip = 0x1d5d8u;
    fr_call(&x, 0x20558u, fr_camera_derived_state_update_20558);

    r[15] = 0u;
    for (unsigned i = 0u; i < 4u; ++i)
        fr_st(&x, 0x500174u + 4u * i, 0u);
    for (unsigned i = 0u; i < 2u; ++i) {
        FR_G(&x, 7) = fr_ld(&x, 0x500804u + 4u * i);
        const uint32_t id = fr_ldob(&x, FR_G(&x, 7) + 0x1b0u);
        fr_st(&x, 0x50109cu + 4u * i, fr_ld(&x, 0x50a0e0u + 4u * id));
    }
    r[3] = 0u;
    fr_stos(&x, 0x5010e8u, 0u);
    fr_stos(&x, 0x5010eau, 0u);
    fr_n(&x, 17u);
    cpu->ip = 0x1d654u;
    fr_call(&x, 0x1fc00u, fr_send_lay_realtime_1fc00);
    r[15] = fr_ld(&x, task) & ~1u;
    fr_st(&x, task, r[15]);
    fr_n(&x, 3u);
    cpu->ip = 0x1d660u;
    return x.status;
}
