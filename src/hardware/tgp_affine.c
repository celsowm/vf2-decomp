#include "vf2/tgp_affine.h"
#include "vf2/tgp_scalar.h"
#include "tgp_sqrt.h"

#include <math.h>
#include <stdio.h>

#include <string.h>

static float to_float(uint32_t bits)
{
    float f;

    memcpy(&f, &bits, sizeof(f));
    return f;
}

static uint32_t to_word(float f)
{
    uint32_t bits;

    memcpy(&bits, &f, sizeof(bits));
    return bits;
}

static float pose_add(float lhs, float rhs)
{
    /* Raw extended-motion words can encode NaNs when read as floats.
     * The reference arithmetic chooses the new product's payload if both
     * operands are NaNs. Preserve that choice across host compilers. */
    if (isnan(rhs)) return to_float(to_word(rhs) | UINT32_C(0x00400000));
    return lhs + rhs;
}

static float row_dot(const uint32_t matrix[12], const uint32_t xyz[3], unsigned row)
{
    /* Preserve the device's rounding between stages, even where host FMA
     * contraction is available. */
    const volatile float x = to_float(matrix[row]) * to_float(xyz[0]);
    const volatile float y = to_float(matrix[row + 3u]) * to_float(xyz[1]);
    const volatile float z = to_float(matrix[row + 6u]) * to_float(xyz[2]);
    const volatile float xy = pose_add(x, y);

    return pose_add(xy, z);
}

static const vf2_tgp_affine identity = {{
    UINT32_C(0x3f800000), 0u, 0u, 0u, UINT32_C(0x3f800000), 0u,
    0u, 0u, UINT32_C(0x3f800000), 0u, 0u, 0u
}};

void vf2_tgp_affine_initialize(vf2_tgp_affine_state *state)
{
    if (state == NULL) return;
    memset(state, 0, sizeof(*state));
    state->stack[0] = identity;
}

void vf2_tgp_affine_point(const uint32_t matrix[12], const uint32_t xyz[3],
                          uint32_t result[3])
{
    uint32_t transformed[3];

    for (unsigned row = 0u; row < 3u; ++row) {
        const volatile float sum = row_dot(matrix, xyz, row);

        transformed[row] = to_word(pose_add(sum, to_float(matrix[row + 9u])));
    }
    memcpy(result, transformed, sizeof(transformed));
}

static void multiply(vf2_tgp_affine *current, const uint32_t rhs[12])
{
    vf2_tgp_affine product;

    for (unsigned col = 0u; col < 3u; ++col)
        for (unsigned row = 0u; row < 3u; ++row)
            product.words[col * 3u + row] = to_word(row_dot(current->words, rhs + col * 3u, row));
    vf2_tgp_affine_point(current->words, rhs + 9u, product.words + 9u);
    *current = product;
}

static vf2_status inverse_matrix(vf2_tgp_affine *current)
{
    vf2_tgp_affine inverse;
    float determinant, reciprocal;

    /* Adjugate of the basis, then -adjugate * translation. Only
     * after both are formed does the device divide by the determinant. */
    for (unsigned col = 0u; col < 3u; ++col) {
        for (unsigned row = 0u; row < 3u; ++row) {
            const unsigned a = (col + 1u) % 3u, b = (col + 2u) % 3u;
            const unsigned c = (row + 1u) % 3u, d = (row + 2u) % 3u;
            const volatile float x = to_float(current->words[c * 3u + a]) *
                                     to_float(current->words[d * 3u + b]);
            const volatile float y = to_float(current->words[d * 3u + a]) *
                                     to_float(current->words[c * 3u + b]);

            inverse.words[col * 3u + row] = to_word(x - y);
        }
    }
    determinant = row_dot(inverse.words, current->words, 0u);
    if (!isfinite(determinant) || determinant == 0.0f) return VF2_ERROR_UNSUPPORTED;
    reciprocal = 1.0f / determinant;
    for (unsigned row = 0u; row < 3u; ++row) {
        const float translated = row_dot(inverse.words, current->words + 9u, row);

        inverse.words[9u + row] = translated == 0.0f ? 0u : to_word(-translated);
    }
    for (unsigned i = 0u; i < 12u; ++i)
        inverse.words[i] = to_word(to_float(inverse.words[i]) * reciprocal);
    *current = inverse;
    return VF2_OK;
}

vf2_status vf2_tgp_affine_command(vf2_tgp_affine_state *state, uint32_t opcode,
                                  const uint32_t *args, size_t count,
                                  uint32_t *reply, size_t reply_capacity)
{
    vf2_tgp_affine *current;
    size_t required = 0u, out = 0u;

    if (state == NULL || state->depth >= VF2_TGP_AFFINE_STACK_DEPTH)
        return VF2_ERROR_INVALID_ARGUMENT;
    switch (opcode) {
    case 0x01u: case 0x02u: case 0x03u: case 0x0cu: case 0x0du: break;
    case 0x05u: out = 12u; break;
    case 0x06u: case 0x07u: case 0x0eu: required = 3u; break;
    case 0x43u: case 0x44u: case 0x45u: case 0x46u: required = 1u; break;
    case 0x0fu: case 0x56u: case 0x57u: out = 3u; break;
    case 0x0bu: required = 12u; break;
    case 0x11u: required = 9u; break;
    case 0x12u: out = 9u; break;
    case 0x29u: required = out = 3u; break;
    case 0x35u: case 0x36u: case 0x37u: required = 2u; break;
    case 0x3du: required = 6u; break;
    default: return VF2_ERROR_UNSUPPORTED;
    }
    if (count != required || (required != 0u && args == NULL))
        return VF2_ERROR_INVALID_ARGUMENT;
    if (out != 0u && (reply == NULL || reply_capacity < out))
        return VF2_ERROR_OUT_OF_BOUNDS;

    current = &state->stack[state->depth];
    switch (opcode) {
    case 0x01u:
        if (state->depth + 1u >= VF2_TGP_AFFINE_STACK_DEPTH)
            return VF2_ERROR_OUT_OF_BOUNDS;
        state->stack[++state->depth] = *current;
        break;
    case 0x02u:
        if (state->depth == 0u) return VF2_ERROR_OUT_OF_BOUNDS;
        --state->depth;
        break;
    case 0x03u:
        *current = identity;
        break;
    case 0x0cu:
        return inverse_matrix(current);
    case 0x0du:
        memset(current->words + 9u, 0, 3u * sizeof(*args));
        break;
    case 0x0eu:
        memcpy(current->words + 9u, args, 3u * sizeof(*args));
        break;
    case 0x0fu:
        memcpy(reply, current->words + 9u, 3u * sizeof(*reply));
        break;
    case 0x56u:
    case 0x57u:
        /* Return the current basis column verbatim, not a transformed point. */
        memcpy(reply, current->words + 3u * (opcode - 0x56u), 3u * sizeof(*reply));
        break;
    case 0x05u:
    case 0x12u:
        memcpy(reply, current->words, out * sizeof(*reply));
        break;
    case 0x06u:
        vf2_tgp_affine_point(current->words, args, current->words + 9u);
        break;
    case 0x07u:
        for (unsigned i = 0u; i < 9u; ++i)
            current->words[i] = to_word(to_float(current->words[i]) * to_float(args[i / 3u]));
        break;
    case 0x43u: case 0x44u: case 0x45u: case 0x46u: {
        vf2_tgp_affine *saved;

        if (args[0] >= VF2_TGP_AFFINE_INNER_COUNT) return VF2_ERROR_OUT_OF_BOUNDS;
        saved = &state->inner[args[0]];
        if (opcode == 0x43u)
            *saved = *current;
        else if (opcode == 0x44u)
            *current = *saved;
        else if (opcode == 0x45u)
            multiply(current, saved->words);
        else {
            vf2_tgp_affine combined = *saved;

            multiply(&combined, current->words);
            *current = combined;
        }
        break;
    }
    case 0x0bu:
        multiply(current, args);
        break;
    case 0x11u:
        memcpy(current->words, args, count * sizeof(*args));
        break;
    case 0x29u:
        vf2_tgp_affine_point(current->words, args, reply);
        break;
    case 0x35u: case 0x36u: case 0x37u: {
        vf2_tgp_affine *unit;
        const uint32_t index = args[1] / VF2_TGP_AFFINE_WORDS;

        if (args[0] >= 2u || index >= VF2_TGP_AFFINE_UNIT_COUNT ||
            args[1] % VF2_TGP_AFFINE_WORDS != 0u)
            return VF2_ERROR_OUT_OF_BOUNDS;
        unit = &state->units[args[0]][index];
        if (opcode == 0x35u)
            *unit = *current;
        else if (opcode == 0x36u)
            *current = *unit;
        else
            multiply(current, unit->words);
        break;
    }
    case 0x3du:
        for (unsigned side = 0u; side < 2u; ++side)
            for (unsigned i = 0u; i < VF2_TGP_AFFINE_UNIT_COUNT; ++i)
                for (unsigned axis = 0u; axis < 3u; ++axis) {
                    uint32_t *coordinate = &state->units[side][i].words[9u + axis];

                    *coordinate = to_word(to_float(*coordinate) + to_float(args[side * 3u + axis]));
                }
        break;
    default: return VF2_ERROR_UNSUPPORTED;
    }
    return VF2_OK;
}

static vf2_status pose_angle(vf2_tgp *tgp, uint32_t angle, float *c, float *s)
{
    uint32_t cos_bits, sin_bits;
    vf2_status status = vf2_tgp_write_sincos_base(tgp, angle);

    if (status == VF2_OK) status = vf2_tgp_read_sincos(tgp, 1u, &cos_bits);
    if (status == VF2_OK) status = vf2_tgp_read_sincos(tgp, 0u, &sin_bits);
    if (status != VF2_OK) return status;
    *c = to_float(cos_bits);
    *s = to_float(sin_bits);
    return VF2_OK;
}

static void rotate_columns(vf2_tgp_affine *matrix, unsigned a, unsigned b,
                           float c, float s)
{
    for (unsigned row = 0u; row < 3u; ++row) {
        const float u = to_float(matrix->words[a * 3u + row]);
        const float v = to_float(matrix->words[b * 3u + row]);
        const volatile float uc = u * c, vs = v * s;
        const volatile float vc = v * c, us = u * s;

        matrix->words[a * 3u + row] = to_word(uc - vs);
        matrix->words[b * 3u + row] = to_word(vc + us);
    }
}

static vf2_status pose_rotate(vf2_tgp_affine *matrix, vf2_tgp *tgp,
                              unsigned a, unsigned b, uint32_t angle)
{
    float c, s;
    const vf2_status status = pose_angle(tgp, angle, &c, &s);

    if (status != VF2_OK) return status;
    rotate_columns(matrix, a, b, c, s);
    return VF2_OK;
}

static uint32_t negate_word(float value)
{
    return value == 0.0f ? 0u : to_word(-value);
}

static vf2_status root_matrix(vf2_tgp_affine_state *state, vf2_tgp *tgp, const uint32_t *args)
{
    vf2_tgp_affine root;
    float cz, sz, cy, sy, cx, sx;
    vf2_status status;

    if (state->depth + 1u >= VF2_TGP_AFFINE_STACK_DEPTH)
        return VF2_ERROR_OUT_OF_BOUNDS;
    status = pose_angle(tgp, args[3], &cz, &sz);
    if (status == VF2_OK) status = pose_angle(tgp, args[4], &cy, &sy);
    if (status == VF2_OK) status = pose_angle(tgp, args[5], &cx, &sx);
    if (status != VF2_OK) return status;

    /* Direct construction of Rz(-a) Ry(-b) Rx(-c). Its intermediate
     * products are rounded in this order, not as three matrix products. */
    {
        const volatile float czsy = cz * sy, szsy = sz * sy;
        const volatile float czsx = cz * sx, szsx = sz * sx;
        const volatile float czcx = cz * cx, szcx = sz * cx;
        const volatile float czsysx = czsy * sx, szsysx = szsy * sx;
        const volatile float czsycx = czsy * cx, szsycx = szsy * cx;

        root.words[0] = to_word(cz * cy);
        root.words[1] = negate_word(sz * cy);
        root.words[2] = to_word(sy);
        root.words[3] = to_word(czsysx + szcx);
        root.words[4] = to_word(czcx - szsysx);
        root.words[5] = negate_word(cy * sx);
        root.words[6] = negate_word(czsycx - szsx);
        root.words[7] = to_word(czsx + szsycx);
        root.words[8] = to_word(cy * cx);
    }
    memcpy(root.words + 9u, args, 3u * sizeof(*args));
    status = pose_rotate(&root, tgp, 2u, 0u, args[6]);
    if (status == VF2_OK) status = pose_rotate(&root, tgp, 1u, 2u, args[7]);
    if (status == VF2_OK) status = pose_rotate(&root, tgp, 0u, 1u, args[8]);
    if (status == VF2_OK) state->stack[++state->depth] = root;
    return status;
}

static vf2_status validate_matrix_buffer(const vf2_model2a *machine, uint32_t offset)
{
    if (machine == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (offset > VF2_TGP_BUFFER_WORD_MASK - 11u || machine->buffer_ram == NULL ||
        (size_t)(offset + 12u) * 4u > machine->buffer_ram_size)
        return VF2_ERROR_OUT_OF_BOUNDS;
    return VF2_OK;
}

static vf2_status store_global(vf2_model2a *machine, uint32_t offset,
                              const vf2_tgp_affine *matrix)
{
    for (unsigned i = 0u; i < 12u; ++i) {
        const vf2_status status = vf2_model2a_write_u32(machine, VF2_BUFFER_RAM_BASE +
                                    4u * (offset + i), matrix->words[i]);
        if (status != VF2_OK) return status;
    }
    return VF2_OK;
}

static void inverse_orthogonal_point(const vf2_tgp_affine *matrix,
                                     const uint32_t xyz[3], float out[3])
{
    float delta[3];

    for (unsigned i = 0u; i < 3u; ++i)
        delta[i] = to_float(xyz[i]) - to_float(matrix->words[9u + i]);
    /* Invert by taking the dot product against each stored basis column. */
    for (unsigned i = 0u; i < 3u; ++i) {
        const uint32_t *column = matrix->words + i * 3u;
        const volatile float x = delta[0] * to_float(column[0]);
        const volatile float y = delta[1] * to_float(column[1]);
        const volatile float z = delta[2] * to_float(column[2]);
        const volatile float xy = x + y;

        out[i] = xy + z;
    }
}

static float clamp_unit(float value)
{
    return value < -1.0f ? -1.0f : value > 1.0f ? 1.0f : value;
}

static vf2_status two_bone_pose(vf2_tgp_affine *active, vf2_model2a *machine,
                                vf2_tgp *tgp, const uint32_t *args,
                                uint32_t *result)
{
    vf2_tgp_affine pose = *active;
    const float length_a = to_float(args[12]), length_b = to_float(args[13]);
    float center[3], distance, inv_planar, planar, px, py, pz, inv_distance;
    vf2_status status = validate_matrix_buffer(machine, args[14]);

    if (status == VF2_OK) status = validate_matrix_buffer(machine, args[15]);
    if (status != VF2_OK) return status;
    if (!isfinite(length_a) || !isfinite(length_b) || length_a <= 0.0f || length_b <= 0.0f)
        return VF2_ERROR_UNSUPPORTED;
    vf2_tgp_affine_point(pose.words, args, pose.words + 9u);
    status = pose_rotate(&pose, tgp, 0u, 1u, args[3]);
    if (status == VF2_OK) status = pose_rotate(&pose, tgp, 2u, 0u, args[4]);
    if (status == VF2_OK) status = pose_rotate(&pose, tgp, 1u, 2u, args[5]);
    if (status == VF2_OK) status = pose_rotate(&pose, tgp, 2u, 0u, args[6]);
    if (status == VF2_OK) status = pose_rotate(&pose, tgp, 1u, 2u, args[7]);
    if (status == VF2_OK) status = pose_rotate(&pose, tgp, 0u, 1u, args[8]);
    if (status != VF2_OK) return status;

    inverse_orthogonal_point(&pose, args + 9u, center);
    {
        const volatile float xx = center[0] * center[0], yy = center[1] * center[1];
        const volatile float zz = center[2] * center[2];
        const volatile float planar_squared = xx + yy;

        status = vf2_tgp_table_sqrt(tgp, planar_squared + zz, NULL, &distance);
        if (status != VF2_OK || distance == 0.0f) return VF2_ERROR_UNSUPPORTED;
        status = vf2_tgp_table_sqrt(tgp, planar_squared, &inv_planar, &planar);
        if (status != VF2_OK) return status;
    }
    inv_distance = 1.0f / distance;
    px = center[0] * inv_planar;
    py = to_float(negate_word(center[1])) * inv_planar;
    pz = center[2] * inv_distance;
    rotate_columns(&pose, 0u, 1u, clamp_unit(px), clamp_unit(py));
    rotate_columns(&pose, 2u, 0u, clamp_unit(planar * inv_distance), clamp_unit(pz));

    if (distance >= length_a + length_b) {
        /* An unreachable target leaves the limb aligned and straight. */
        *result = to_word(distance);
        status = store_global(machine, args[14], &pose);
    } else {
        const volatile float aa = length_a * length_a, bb = length_b * length_b;
        const volatile float dd = distance * distance;
        const volatile float sum_first = aa + dd, sum_second = aa + bb;
        const volatile float norm_first = (distance * length_a);
        const volatile float norm_second = (length_a * length_b);
        const float first = (sum_first - bb) / (2.0f * norm_first);
        const float second = (sum_second - dd) / (2.0f * norm_second);
        const volatile float cc_first = first * first, cc_second = second * second;
        float first_sine, second_sine;

        status = vf2_tgp_table_sqrt(tgp, 1.0f - cc_first, NULL, &first_sine);
        if (status != VF2_OK) return status;
        if (args[16] == 0u) first_sine = -first_sine;
        rotate_columns(&pose, 0u, 1u, clamp_unit(first), clamp_unit(first_sine));
        *result = pose.words[5];
        status = store_global(machine, args[14], &pose);
        if (status != VF2_OK) return status;

        status = vf2_tgp_table_sqrt(tgp, 1.0f - cc_second, NULL, &second_sine);
        if (status != VF2_OK) return status;
        if (args[16] != 0u) second_sine = -second_sine;
        /* Clamp after deriving the sine, just like the first elbow rotation.
         * A target inside the difference of the bone lengths can overshoot. */
        rotate_columns(&pose, 0u, 1u, clamp_unit(-second), clamp_unit(second_sine));
    }
    if (status != VF2_OK) return status;
    status = store_global(machine, args[15], &pose);
    if (status != VF2_OK) return status;
    *active = pose;
    return VF2_OK;
}

vf2_status vf2_tgp_affine_pose_command(vf2_tgp_affine_state *state,
                                       vf2_model2a *machine, vf2_tgp *tgp,
                                       uint32_t opcode, const uint32_t *args,
                                       size_t count, uint32_t *reply,
                                       size_t reply_capacity)
{
    vf2_tgp_affine *active;
    vf2_status status;

    if (state == NULL || state->depth >= VF2_TGP_AFFINE_STACK_DEPTH ||
        (count != 0u && args == NULL))
        return VF2_ERROR_INVALID_ARGUMENT;
    active = &state->stack[state->depth];
    if (opcode == 0x54u || opcode == 0x55u) {
        static const unsigned axis_order[2][9] = {
            {0u, 1u, 2u, 2u, 1u, 0u, 1u, 0u, 2u},
            {2u, 0u, 1u, 0u, 1u, 2u, 2u, 1u, 0u}
        };
        static const unsigned pairs[3][2] = {{1u, 2u}, {2u, 0u}, {0u, 1u}};
        const unsigned *order = axis_order[opcode - 0x54u];
        uint32_t vector[2];
        float inv;

        if (count != 9u || tgp == NULL) return VF2_ERROR_INVALID_ARGUMENT;
        if (reply == NULL || reply_capacity < 3u) return VF2_ERROR_OUT_OF_BOUNDS;
        *active = identity;
        for (unsigned i = 0u; i < 9u; ++i) {
            const unsigned axis = order[i];

            status = pose_rotate(active, tgp, pairs[axis][0], pairs[axis][1], args[i]);
            if (status != VF2_OK) return status;
        }
        vector[0] = active->words[8];
        vector[1] = active->words[6];
        status = vf2_tgp_scalar_command(tgp, 0x27u, vector, 2u, reply, 1u);
        if (status != VF2_OK) return status;
        {
            const float sine = to_float(active->words[7]);
            const volatile float squared = sine * sine;

            status = vf2_tgp_table_sqrt(tgp, 1.0f - squared, &inv, NULL);
            if (status != VF2_OK) return status;
            vector[0] = UINT32_C(0x3f800000);
            vector[1] = to_word(sine * inv);
        }
        status = vf2_tgp_scalar_command(tgp, 0x27u, vector, 2u, reply + 1u, 1u);
        if (status != VF2_OK) return status;
        vector[0] = active->words[4];
        vector[1] = active->words[1];
        return vf2_tgp_scalar_command(tgp, 0x27u, vector, 2u, reply + 2u, 1u);
    }
    if (opcode == 0x34u) {
        uint32_t offset;

        if (count != 1u || machine == NULL) return VF2_ERROR_INVALID_ARGUMENT;
        if (reply == NULL || reply_capacity == 0u) return VF2_ERROR_OUT_OF_BOUNDS;
        offset = (args[0] >> 2u) & VF2_TGP_BUFFER_WORD_MASK;
        status = validate_matrix_buffer(machine, offset);
        if (status == VF2_OK) status = store_global(machine, offset, active);
        if (status == VF2_OK) reply[0] = 0u;
        return status;
    }
    if (opcode == 0x41u || opcode == 0x42u) {
        const unsigned base = opcode == 0x41u ? 0u : 6u;
        const float x = to_float(active->words[base]);
        const float z = to_float(active->words[base + 2u]);
        const volatile float xx = x * x, zz = z * z;
        float scale, nx, nz;

        if (count != 0u || tgp == NULL) return VF2_ERROR_INVALID_ARGUMENT;
        status = vf2_tgp_table_sqrt(tgp, xx + zz, &scale, NULL);
        if (status != VF2_OK) return status;
        nx = x * scale;
        nz = z * scale;
        active->words[3] = to_word(nx);
        active->words[5] = to_word(nz);
        if (opcode == 0x41u) {
            active->words[6] = negate_word(nz);
            active->words[8] = to_word(nx);
        } else {
            active->words[0] = to_word(nz);
            active->words[2] = negate_word(nx);
        }
        return VF2_OK;
    }
    if (opcode == 0x6fu) {
        uint32_t offset[3];

        if (count != 0u || machine == NULL ||
            state->motion_cursor >= VF2_TGP_AFFINE_MOTION_WORDS)
            return VF2_ERROR_INVALID_ARGUMENT;
        for (unsigned i = 0u; i < 3u; ++i) {
            const size_t cursor = (state->motion_cursor + i) % VF2_TGP_AFFINE_MOTION_WORDS;
            const size_t word = VF2_TGP_AFFINE_MOTION_BASE + cursor;

            status = vf2_model2a_read_u32(machine, VF2_BUFFER_RAM_BASE +
                                         4u * (uint32_t)word, &offset[i]);
            if (status != VF2_OK) return status;
        }
        vf2_tgp_affine_point(active->words, offset, active->words + 9u);
        state->motion_cursor = (state->motion_cursor + 3u) % VF2_TGP_AFFINE_MOTION_WORDS;
        return VF2_OK;
    }
    if (opcode >= 0x6cu && opcode <= 0x6eu) {
        /* These commands consume the game's interpolated motion words
         * from its 64-word buffer; an angle is the raw 16-bit phase. */
        static const unsigned pairs[3][2] = {{1u, 2u}, {2u, 0u}, {0u, 1u}};
        const unsigned axis = opcode - 0x6cu;
        const size_t word = VF2_TGP_AFFINE_MOTION_BASE + state->motion_cursor;
        uint32_t angle;

        if (count != 0u || tgp == NULL || machine == NULL ||
            state->motion_cursor >= VF2_TGP_AFFINE_MOTION_WORDS)
            return VF2_ERROR_INVALID_ARGUMENT;
        status = vf2_model2a_read_u32(machine, VF2_BUFFER_RAM_BASE + 4u * (uint32_t)word, &angle);
        if (status != VF2_OK) return status;
        status = pose_rotate(active, tgp, pairs[axis][0], pairs[axis][1], angle);
        if (status == VF2_OK)
            state->motion_cursor = (state->motion_cursor + 1u) % VF2_TGP_AFFINE_MOTION_WORDS;
        return status;
    }
    if (opcode == 0x62u) {
        if (count != 9u || tgp == NULL) return VF2_ERROR_INVALID_ARGUMENT;
        return root_matrix(state, tgp, args);
    }
    if (opcode == 0x3fu) {
        if (count != 3u || tgp == NULL) return VF2_ERROR_INVALID_ARGUMENT;
        status = pose_rotate(active, tgp, 0u, 1u, args[0]);
        if (status == VF2_OK) status = pose_rotate(active, tgp, 2u, 0u, args[1]);
        if (status == VF2_OK) status = pose_rotate(active, tgp, 1u, 2u, args[2]);
        return status;
    }
    if (opcode == 0x6au) {
        float local[3];

        if (count != 3u) return VF2_ERROR_INVALID_ARGUMENT;
        if (reply == NULL || reply_capacity < 3u) return VF2_ERROR_OUT_OF_BOUNDS;
        inverse_orthogonal_point(active, args, local);
        for (unsigned i = 0u; i < 3u; ++i) reply[i] = to_word(local[i]);
        return VF2_OK;
    }
    if (opcode == 0x6bu) {
        if (count != 17u || tgp == NULL) return VF2_ERROR_INVALID_ARGUMENT;
        if (reply == NULL || reply_capacity == 0u) return VF2_ERROR_OUT_OF_BOUNDS;
        return two_bone_pose(active, machine, tgp, args, reply);
    }
    if (opcode == 0x67u || opcode == 0x69u) {
        const uint32_t offset = args[0];

        if (machine == NULL || count != (opcode == 0x67u ? 1u : 2u))
            return VF2_ERROR_INVALID_ARGUMENT;
        status = validate_matrix_buffer(machine, offset);
        if (status != VF2_OK) return status;
        if (opcode == 0x67u) return store_global(machine, offset, active);
        {
            uint32_t basis[9];
            float c, s;

            for (unsigned i = 0u; i < 9u; ++i) {
                status = vf2_model2a_read_u32(machine, VF2_BUFFER_RAM_BASE +
                      4u * (offset + i), &basis[i]);
                if (status != VF2_OK) return status;
            }
            status = pose_angle(tgp, args[1], &c, &s);
            if (status != VF2_OK) return status;
            for (unsigned i = 0u; i < 9u; i += 3u) {
                const float x = to_float(basis[i]), z = to_float(basis[i + 2u]);
                const volatile float xc = x * c, zs = z * s;
                const volatile float zc = z * c, xs = x * s;

                active->words[i] = to_word(xc - zs);
                active->words[i + 1u] = basis[i + 1u];
                active->words[i + 2u] = to_word(zc + xs);
            }
        }
        return VF2_OK;
    }
    return VF2_ERROR_UNSUPPORTED;
}

/* Opening fixture interchange. No host pointers, padding, or firmware. */
static int affine_seed_word(FILE *file, uint32_t *word, int writing)
{
    uint8_t b[4];
    if (writing) {
        for (unsigned j = 0u; j < 4u; ++j)
            b[j] = (uint8_t)(*word >> (8u * j));
        return fwrite(b, 1u, sizeof(b), file) == sizeof(b);
    }
    if (fread(b, 1u, sizeof(b), file) != sizeof(b)) return 0;
    *word = (uint32_t)b[0] | ((uint32_t)b[1] << 8u) |
        ((uint32_t)b[2] << 16u) | ((uint32_t)b[3] << 24u);
    return 1;
}

static int affine_seed_matrices(FILE *file, vf2_tgp_affine *matrices,
                                size_t count, int writing)
{
    for (size_t i = 0u; i < count; ++i)
        for (size_t j = 0u; j < VF2_TGP_AFFINE_WORDS; ++j)
            if (!affine_seed_word(file, &matrices[i].words[j], writing)) return 0;
    return 1;
}

static vf2_status affine_seed_file(vf2_tgp_affine_state *state,
                                   const char *path, int writing)
{
    static const uint8_t magic[8] = {'V', 'F', '2', 'A', 'F', 'F', 1u, 0u};
    uint8_t header[sizeof(magic)];
    uint32_t depth = writing ? (uint32_t)state->depth : 0u;
    uint32_t cursor = writing ? (uint32_t)state->motion_cursor : 0u;
    FILE *file = fopen(path, writing ? "wb" : "rb");
    int ok;
    if (!file) return VF2_ERROR_IO;

    ok = writing ? fwrite(magic, 1u, sizeof(magic), file) == sizeof(magic) :
        fread(header, 1u, sizeof(header), file) == sizeof(header) &&
            memcmp(header, magic, sizeof(header)) == 0;
    ok = ok && affine_seed_word(file, &depth, writing) &&
        affine_seed_word(file, &cursor, writing) &&
        depth < VF2_TGP_AFFINE_STACK_DEPTH && cursor < VF2_TGP_AFFINE_MOTION_WORDS;
    ok = ok && affine_seed_matrices(file, state->stack, VF2_TGP_AFFINE_STACK_DEPTH, writing) &&
        affine_seed_matrices(file, state->units[0], VF2_TGP_AFFINE_UNIT_COUNT, writing) &&
        affine_seed_matrices(file, state->units[1], VF2_TGP_AFFINE_UNIT_COUNT, writing) &&
        affine_seed_matrices(file, state->inner, VF2_TGP_AFFINE_INNER_COUNT, writing);
    if (!writing && ok) ok = fgetc(file) == EOF && !ferror(file);
    if (fclose(file) != 0) return VF2_ERROR_IO;
    if (!ok) return writing ? VF2_ERROR_IO : VF2_ERROR_BAD_SIZE;
    state->depth = depth;
    state->motion_cursor = cursor;
    return VF2_OK;
}

vf2_status vf2_tgp_affine_seed_read(vf2_tgp_affine_state *state, const char *path)
{
    vf2_tgp_affine_state staged = {0};
    vf2_status result;
    if (!state || !path) return VF2_ERROR_INVALID_ARGUMENT;
    result = affine_seed_file(&staged, path, 0);
    if (result == VF2_OK) *state = staged;
    return result;
}

vf2_status vf2_tgp_affine_seed_write(const vf2_tgp_affine_state *state, const char *path)
{
    vf2_tgp_affine_state staged;
    if (!state || !path || state->depth >= VF2_TGP_AFFINE_STACK_DEPTH ||
        state->motion_cursor >= VF2_TGP_AFFINE_MOTION_WORDS) return VF2_ERROR_INVALID_ARGUMENT;
    staged = *state;
    return affine_seed_file(&staged, path, 1);
}
