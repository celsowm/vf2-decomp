#include "vf2/tgp_collision_pose.h"

#include <math.h>
#include <string.h>

enum {
    POSE_FIRST_WORD = 0x3e80u,
    POSE_SIDE_STRIDE = 0x4000u,
    POSE_HISTORY_STRIDE = 0x60u,
    POSE_POINTS = 30u
};

static float from_bits(uint32_t word)
{
    float value;

    memcpy(&value, &word, sizeof(value));
    return value;
}

static uint32_t transform_component(const uint32_t matrix[12],
                                    const uint32_t xyz[3], unsigned row)
{
    /* The uploaded device rounds every float product and sum; don't
     * allow the host compiler to contract these into fused operations. */
    const volatile float mx = from_bits(matrix[row]) * from_bits(xyz[0]);
    const volatile float my = from_bits(matrix[row + 3u]) * from_bits(xyz[1]);
    const volatile float mz = from_bits(matrix[row + 6u]) * from_bits(xyz[2]);
    const volatile float xy = mx + my;
    const volatile float sum = xy + mz;
    const float result = sum + from_bits(matrix[row + 9u]);
    uint32_t bits;

    memcpy(&bits, &result, sizeof(bits));
    return bits;
}

vf2_status vf2_tgp_collision_pose_select(vf2_tgp_collision_pose *pose,
                                         uint32_t side)
{
    if (pose == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (side > 1u) return VF2_ERROR_UNSUPPORTED;
    pose->next_word = POSE_FIRST_WORD + side * POSE_SIDE_STRIDE;
    pose->remaining = POSE_POINTS;
    return VF2_OK;
}

vf2_status vf2_tgp_collision_pose_point(vf2_tgp_collision_pose *pose,
                                        vf2_model2a *machine,
                                        const uint32_t matrix[12],
                                        const uint32_t xyz[3])
{
    uint32_t current, history, old[3], next[3];
    unsigned i;

    if (pose == NULL || machine == NULL || matrix == NULL || xyz == NULL)
        return VF2_ERROR_INVALID_ARGUMENT;
    if (pose->remaining == 0u || pose->remaining > POSE_POINTS ||
        pose->next_word > VF2_TGP_BUFFER_WORD_MASK - POSE_HISTORY_STRIDE - 2u)
        return VF2_ERROR_OUT_OF_BOUNDS;

    current = VF2_BUFFER_RAM_BASE + 4u * pose->next_word;
    history = current + 4u * POSE_HISTORY_STRIDE;
    if (machine->buffer_ram == NULL ||
        history - VF2_BUFFER_RAM_BASE + 12u > machine->buffer_ram_size)
        return VF2_ERROR_OUT_OF_BOUNDS;
    for (i = 0u; i < 3u; ++i) {
        vf2_status status = vf2_model2a_read_u32(machine, current + 4u * i, &old[i]);

        if (status != VF2_OK) return status;
        next[i] = transform_component(matrix, xyz, i);
    }
    for (i = 0u; i < 3u; ++i) {
        vf2_status status = vf2_model2a_write_u32(machine, history + 4u * i, old[i]);

        if (status == VF2_OK)
            status = vf2_model2a_write_u32(machine, current + 4u * i, next[i]);
        if (status != VF2_OK) return status;
    }
    pose->next_word += 3u;
    --pose->remaining;
    return VF2_OK;
}

enum {
    AREA_POSITION_WORD = 0x3f40u,
    AREA_MASK_WORD = 0x3e20u,
    AREA_BUCKET_COUNT = 64u
};

static unsigned area_bucket(float value)
{
    const volatile float scaled = value * 16.0f;
    const float shifted = scaled + 31.5f;

    if (shifted <= 0.0f) return 0u;
    if (shifted >= (float)(AREA_BUCKET_COUNT - 1u)) return AREA_BUCKET_COUNT - 1u;
    return (unsigned)shifted;
}

static vf2_status read_bounds(const vf2_model2a *machine, unsigned side, unsigned point,
                              unsigned axis, float radius, unsigned *lower,
                              unsigned *upper)
{
    const uint32_t source = VF2_BUFFER_RAM_BASE + 4u *
        (AREA_POSITION_WORD + side * POSE_SIDE_STRIDE + 3u * point + axis);
    uint32_t current, previous;
    float a, b;
    vf2_status status = vf2_model2a_read_u32(machine, source, &current);

    if (status == VF2_OK)
        status = vf2_model2a_read_u32(machine, source + 4u * POSE_HISTORY_STRIDE, &previous);
    if (status != VF2_OK) return status;
    a = from_bits(current);
    b = from_bits(previous);
    if (!isfinite(a) || !isfinite(b)) return VF2_ERROR_UNSUPPORTED;
    *lower = area_bucket((a < b ? a : b) - radius);
    *upper = area_bucket((a > b ? a : b) + radius);
    return VF2_OK;
}

vf2_status vf2_tgp_collision_area(vf2_model2a *machine)
{
    uint32_t masks[POSE_POINTS];
    float radii[POSE_POINTS];
    unsigned axis, i;

    if (machine == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    for (i = 0u; i < POSE_POINTS; ++i) {
        uint32_t bits;
        const vf2_status status =
            vf2_model2a_read_u32(machine, 0x020078b4u + 16u * i, &bits);

        if (status != VF2_OK) return status;
        radii[i] = from_bits(bits);
        if (!isfinite(radii[i]) || radii[i] < 0.0f) return VF2_ERROR_UNSUPPORTED;
        masks[i] = UINT32_MAX;
    }

    /* A point covers from min(old,new)-r to max(old,new)+r. After
     * quantization, an interval overlaps B iff it began no later than
     * B ends and ends no earlier than B begins. Require all three axes. */
    for (axis = 0u; axis < 3u; ++axis) {
        uint32_t starts[AREA_BUCKET_COUNT] = {0u};
        uint32_t ends[AREA_BUCKET_COUNT] = {0u};

        for (i = 0u; i < POSE_POINTS; ++i) {
            unsigned lower, upper;
            const vf2_status status = read_bounds(machine, 0u, i, axis, radii[i], &lower, &upper);

            if (status != VF2_OK) return status;
            starts[lower] |= UINT32_C(1) << i;
            ends[upper] |= UINT32_C(1) << i;
        }
        for (i = 1u; i < AREA_BUCKET_COUNT; ++i) starts[i] |= starts[i - 1u];
        for (i = AREA_BUCKET_COUNT - 1u; i > 0u; --i) ends[i - 1u] |= ends[i];
        for (i = 0u; i < POSE_POINTS; ++i) {
            unsigned lower, upper;
            const vf2_status status = read_bounds(machine, 1u, i, axis, radii[i], &lower, &upper);

            if (status != VF2_OK) return status;
            masks[i] &= starts[upper] & ends[lower];
        }
    }
    for (i = 0u; i < POSE_POINTS; ++i) {
        const vf2_status status = vf2_model2a_write_u32(
            machine, VF2_BUFFER_RAM_BASE + 4u * (AREA_MASK_WORD + i), masks[i]);

        if (status != VF2_OK) return status;
    }
    return VF2_OK;
}

static uint32_t to_bits(float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

vf2_status vf2_tgp_collision_relative(vf2_tgp *tgp, vf2_model2a *machine,
                                       const uint32_t args[5])
{
    float dx, dz, norm, c, s;
    uint32_t term0, term1;
    vf2_status status;

    if (tgp == NULL || machine == NULL || args == NULL)
        return VF2_ERROR_INVALID_ARGUMENT;
    dx = from_bits(args[0]);
    dz = from_bits(args[1]);
    {
        const volatile float x2 = dx * dx, z2 = dz * dz;
        norm = x2 + z2;
    }
    if (!isnormal(norm)) return VF2_ERROR_UNSUPPORTED;

    /* The firmware uses the two inverse-square-root table terms
     * as a linear approximation evaluated at the mantissa in [1, 2). */
    status = vf2_tgp_write_inverse_sqrt_base(tgp, to_bits(norm));
    if (status == VF2_OK) status = vf2_tgp_read_inverse_sqrt(tgp, 0u, &term0);
    if (status == VF2_OK) status = vf2_tgp_read_inverse_sqrt(tgp, 1u, &term1);
    if (status != VF2_OK) return status;
    {
        const uint32_t mantissa = (to_bits(norm) & UINT32_C(0x007fffff)) |
                                  UINT32_C(0x3f800000);
        const volatile float scaled = from_bits(mantissa) * from_bits(term0);
        const float inverse = from_bits(term1) - scaled;

        const volatile float length = norm * inverse;

        c = dx / length;
        s = dz / length;
    }

    for (unsigned side = 0u; side < 2u; ++side) {
        for (unsigned age = 0u; age < 2u; ++age) {
            const uint32_t bank = side * POSE_SIDE_STRIDE + age * POSE_HISTORY_STRIDE;
            for (unsigned i = 0u; i < POSE_POINTS; ++i) {
                const uint32_t first = VF2_BUFFER_RAM_BASE + 4u * (POSE_FIRST_WORD + bank + 3u * i);
                const uint32_t out = VF2_BUFFER_RAM_BASE + 4u * (AREA_POSITION_WORD + bank + 3u * i);
                uint32_t sample[3];
                float transformed[3];

                for (unsigned axis = 0u; axis < 3u; ++axis) {
                    status = vf2_model2a_read_u32(machine, first + 4u * axis,
                                                  &sample[axis]);
                    if (status != VF2_OK) return status;
                }
                {
                    const float x = from_bits(sample[0]) - from_bits(args[2]);
                    const float z = from_bits(sample[2]) - from_bits(args[4]);
                    const volatile float xc = x * c, zs = z * s;
                    const volatile float zc = z * c, xs = x * s;

                    transformed[0] = xc + zs;
                    transformed[1] = from_bits(sample[1]) - from_bits(args[3]);
                    transformed[2] = zc - xs;
                }
                for (unsigned axis = 0u; axis < 3u; ++axis) {
                    status = vf2_model2a_write_u32(machine, out + 4u * axis,
                                                   to_bits(transformed[axis]));
                    if (status != VF2_OK) return status;
                }
            }
        }
    }
    return VF2_OK;
}
