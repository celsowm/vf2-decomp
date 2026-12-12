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

/* Return the firmware's approximation to sqrt(squared), including
 * the rounded multiply back by the full-magnitude argument. The vertical
 * response modes can feed a negative remainder after a swept contact;
 * the device still evaluates the same signed table expression. */
static vf2_status approximate_length(vf2_tgp *tgp, float squared, float *length)
{
    const uint32_t bits = to_bits(squared);
    const uint32_t mantissa = (bits & UINT32_C(0x807fffff)) | UINT32_C(0x3f800000);
    uint32_t term0, term1;
    vf2_status status;

    if (squared == 0.0f) {
        *length = 0.0f;
        return VF2_OK;
    }
    if (!isnormal(squared)) return VF2_ERROR_UNSUPPORTED;
    status = vf2_tgp_write_inverse_sqrt_base(tgp, bits);
    if (status == VF2_OK) status = vf2_tgp_read_inverse_sqrt(tgp, 0u, &term0);
    if (status == VF2_OK) status = vf2_tgp_read_inverse_sqrt(tgp, 1u, &term1);
    if (status != VF2_OK) return status;
    {
        const volatile float scaled = from_bits(mantissa) * from_bits(term0);
        const volatile float inverse = from_bits(term1) - scaled;

        *length = squared * inverse;
    }
    return VF2_OK;
}

vf2_status vf2_tgp_collision_relative(vf2_tgp *tgp, vf2_model2a *machine,
                                       const uint32_t args[5])
{
    float dx, dz, norm, length, c, s;
    vf2_status status;

    if (tgp == NULL || machine == NULL || args == NULL)
        return VF2_ERROR_INVALID_ARGUMENT;
    dx = from_bits(args[0]);
    dz = from_bits(args[1]);
    {
        const volatile float x2 = dx * dx, z2 = dz * dz;
        norm = x2 + z2;
    }
    if (norm == 0.0f) return VF2_ERROR_UNSUPPORTED;
    status = approximate_length(tgp, norm, &length);
    if (status != VF2_OK) return status;
    c = dx / length;
    s = dz / length;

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

typedef struct collision_center {
    float xyz[3];
} collision_center;

static collision_center center_delta(collision_center a, collision_center b)
{
    collision_center result;

    for (unsigned i = 0u; i < 3u; ++i) result.xyz[i] = a.xyz[i] - b.xyz[i];
    return result;
}

static float center_dot(collision_center a, collision_center b)
{
    const volatile float px = a.xyz[0] * b.xyz[0];
    const volatile float py = a.xyz[1] * b.xyz[1];
    const volatile float pz = a.xyz[2] * b.xyz[2];
    const volatile float xy = px + py;

    return xy + pz;
}

static float swept_squared(collision_center old, collision_center now)
{
    /* Minimize |old + t * movement|² on the closed interval [0, 1]. */
    const collision_center movement = center_delta(now, old);
    const float projection = -center_dot(old, movement);
    float span;

    if (projection <= 0.0f) return center_dot(old, old);
    span = center_dot(movement, movement);
    if (projection >= span) return center_dot(now, now);
    {
        const float time = projection / span;
        collision_center nearest;

        for (unsigned i = 0u; i < 3u; ++i) {
            const volatile float offset = time * movement.xyz[i];
            nearest.xyz[i] = old.xyz[i] + offset;
        }
        return center_dot(nearest, nearest);
    }
}

vf2_status vf2_tgp_collision_narrow(vf2_tgp *tgp, vf2_model2a *machine,
                                    const uint32_t args[5], uint32_t reply[4])
{
    collision_center centers[2][2][POSE_POINTS];
    float radii[POSE_POINTS], body_depth = 0.0f, vertical_depth = 0.0f;
    uint32_t masks[POSE_POINTS], tested = 0u, hits = 0u;

    if (tgp == NULL || machine == NULL || args == NULL || reply == NULL)
        return VF2_ERROR_INVALID_ARGUMENT;
    for (unsigned j = 0u; j < POSE_POINTS; ++j) {
        uint32_t bits;
        vf2_status status = vf2_model2a_read_u32(machine, 0x020078b4u + j * 16u, &bits);

        if (status != VF2_OK) return status;
        radii[j] = from_bits(bits);
        if (!isfinite(radii[j]) || radii[j] < 0.0f) return VF2_ERROR_UNSUPPORTED;
        for (unsigned side = 0u; side < 2u; ++side) {
            for (unsigned age = 0u; age < 2u; ++age) {
                const uint32_t pos = VF2_BUFFER_RAM_BASE + 4u * (AREA_POSITION_WORD +
                        side * POSE_SIDE_STRIDE + age * POSE_HISTORY_STRIDE + j * 3u);

                for (unsigned axis = 0u; axis < 3u; ++axis) {
                    status = vf2_model2a_read_u32(machine, pos + 4u * axis, &bits);
                    if (status != VF2_OK) return status;
                    centers[side][age][j].xyz[axis] = from_bits(bits);
                    if (!isfinite(centers[side][age][j].xyz[axis])) return VF2_ERROR_UNSUPPORTED;
                }
            }
        }
    }
    for (unsigned j = 0u; j < POSE_POINTS; ++j) {
        const uint32_t second_bit = UINT32_C(1) << j;
        uint32_t candidates;
        const vf2_status status = vf2_model2a_read_u32(machine,
            VF2_BUFFER_RAM_BASE + 4u * (AREA_MASK_WORD + j), &candidates);

        if (status != VF2_OK) return status;
        if (candidates >> POSE_POINTS) return VF2_ERROR_UNSUPPORTED;
        masks[j] = 0u;
        for (unsigned i = 0u; i < POSE_POINTS; ++i) {
            const uint32_t first_bit = UINT32_C(1) << i;
            collision_center now;
            float squared, radius, threshold;
            int swept;

            if (!(candidates & first_bit)) continue;
            ++tested;
            swept = (args[1] & first_bit) != 0u || (args[2] & second_bit) != 0u;
            now = center_delta(centers[1][0][j], centers[0][0][i]);
            if (swept) {
                const collision_center old = center_delta(centers[1][1][j], centers[0][1][i]);
                squared = swept_squared(old, now);
            } else {
                squared = center_dot(now, now);
            }
            radius = radii[i] + radii[j];
            threshold = radius * radius;
            if (squared >= threshold) continue;
            masks[j] |= first_bit;
            ++hits;

            if (args[0] == 4u || args[0] == 5u) {
                const volatile float x_squared = now.xyz[0] * now.xyz[0];
                const volatile float z_squared = now.xyz[2] * now.xyz[2];
                const volatile float remaining = threshold - x_squared;
                const float vertical_squared = remaining - z_squared;
                float reach;
                vf2_status sqrt_status;

                sqrt_status = approximate_length(tgp, vertical_squared, &reach);
                if (sqrt_status != VF2_OK) return sqrt_status;
                reach = args[0] == 4u ? reach - now.xyz[1] : reach + now.xyz[1];
                if (reach > vertical_depth) vertical_depth = reach;
            } else if (!swept && (!(args[3] & first_bit) || !(args[4] & second_bit))) {
                float distance;
                const vf2_status sqrt_status = approximate_length(tgp, squared, &distance);

                if (sqrt_status != VF2_OK) return sqrt_status;
                if (radius - distance > body_depth) body_depth = radius - distance;
            }
        }
    }
    for (unsigned j = 0u; j < POSE_POINTS; ++j) {
        const vf2_status status = vf2_model2a_write_u32(machine, VF2_BUFFER_RAM_BASE + 4u *
            (AREA_MASK_WORD + POSE_SIDE_STRIDE + j), masks[j]);

        if (status != VF2_OK) return status;
    }
    reply[0] = tested;
    reply[1] = hits;
    reply[2] = to_bits(body_depth);
    reply[3] = to_bits(vertical_depth);
    return VF2_OK;
}
