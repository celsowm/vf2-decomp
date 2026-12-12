#include "vf2/tgp_scalar.h"
#include "tgp_sqrt.h"

#include <math.h>
#include <string.h>

static float binary32(uint32_t word)
{
    float value;

    memcpy(&value, &word, sizeof(value));
    return value;
}

static uint32_t as_word(float value)
{
    uint32_t word;

    memcpy(&word, &value, sizeof(word));
    return word;
}

static vf2_status table_angle(vf2_tgp *tgp, const uint32_t args[2], uint32_t *word)
{
    const uint32_t x = args[0] & UINT32_C(0x7fffffff);
    const uint32_t y = args[1] & UINT32_C(0x7fffffff);
    const uint32_t larger = x <= y ? y : x;
    const uint32_t smaller = x <= y ? x : y;
    const float ratio = larger == 0u ? 0.0f : binary32(smaller) / binary32(larger);
    const uint32_t index = as_word(ratio);
    vf2_status status = vf2_tgp_write_atan_word(tgp, 0u, args[0]);

    if (status == VF2_OK) status = vf2_tgp_write_atan_word(tgp, 1u, args[1]);
    if (status == VF2_OK)
        status = vf2_tgp_write_atan_word(tgp, 3u, index <= 0x37ffffffu ? 0u : index);
    if (status != VF2_OK) return status;
    return vf2_tgp_read_atan(tgp, word);
}

static vf2_status evaluate_spline(const uint32_t args[6], uint32_t *reply)
{
    const float tick = binary32(UINT32_C(0x3d088880));
    const volatile float span = binary32(args[0]) * tick;
    const volatile float time = binary32(args[1]) * tick;
    float inv_span, t;

    if (!isfinite(span) || span == 0.0f) return VF2_ERROR_UNSUPPORTED;
    inv_span = 1.0f / span;
    t = inv_span * time;
    {
        const volatile float first = binary32(args[2]) * inv_span;
        const volatile float last = binary32(args[3]) * inv_span;
        const volatile float diff = first - last;
        const volatile float twice = diff + diff;
        const float a = binary32(args[4]);
        const volatile float sum = a + binary32(args[5]);
        const volatile float leading = twice + sum;
        const volatile float x = leading * t;
        const volatile float y = x - twice;
        const volatile float z = y - diff;
        const volatile float w = z - sum;
        const volatile float shifted = w - a;
        const volatile float inner = shifted * t;
        const volatile float next = (a + inner);
        const volatile float scaled = next * t;
        const volatile float polynomial = first + scaled;

        *reply = as_word(polynomial * span);
    }
    return VF2_OK;
}

vf2_status vf2_tgp_scalar_command(vf2_tgp *tgp, uint32_t opcode,
                                  const uint32_t *args, size_t count,
                                  uint32_t *reply, size_t reply_capacity)
{
    size_t expected, out = 1u;
    vf2_status status;
    float result;

    switch (opcode) {
    case 0x17u: case 0x18u: case 0x1au: case 0x21u: case 0x22u: case 0x26u: expected = 1u; break;
    case 0x13u: case 0x14u: case 0x15u: case 0x16u:
    case 0x24u: case 0x25u: case 0x27u: case 0x2du: expected = 2u; break;
    case 0x2eu: expected = 3u; break;
    case 0x30u: expected = 3u; out = 3u; break;
    case 0x5au: expected = 2u; out = 2u; break;
    case 0x5bu: expected = 3u; out = 2u; break;
    case 0x2bu: case 0x2fu: case 0x31u: case 0x59u: expected = 4u; break;
    case 0x5cu: expected = 6u; out = 3u; break;
    case 0x5eu: expected = 4u; out = 3u; break;
    case 0x63u: expected = 7u; out = 3u; break;
    case 0x2cu: case 0x32u: expected = 6u; break;
    default: return VF2_ERROR_UNSUPPORTED;
    }
    if (tgp == NULL || args == NULL || count != expected)
        return VF2_ERROR_INVALID_ARGUMENT;
    if (reply == NULL || reply_capacity < out) return VF2_ERROR_OUT_OF_BOUNDS;
    switch (opcode) {
    case 0x13u: result = binary32(args[0]) + binary32(args[1]); break;
    case 0x14u: result = binary32(args[0]) - binary32(args[1]); break;
    case 0x15u: result = binary32(args[0]) * binary32(args[1]); break;
    case 0x16u:
        if (binary32(args[1]) == 0.0f) return VF2_ERROR_UNSUPPORTED;
        result = binary32(args[0]) / binary32(args[1]);
        break;
    case 0x17u: {
        int32_t integer;

        memcpy(&integer, args, sizeof(integer));
        result = (float)integer;
        break;
    }
    case 0x18u: {
        const float value = binary32(args[0]);

        reply[0] = value >= -2147483648.0f && value < 2147483648.0f
            ? (uint32_t)(int32_t)value : UINT32_C(0x80000000);
        return VF2_OK;
    }
    case 0x2fu: {
        const uint32_t delta[2] = {
            as_word(binary32(args[1]) - binary32(args[0])),
            as_word(binary32(args[3]) - binary32(args[2]))
        };

        return table_angle(tgp, delta, reply);
    }
    case 0x1au:
    case 0x2bu: case 0x2cu: case 0x2du: case 0x2eu: case 0x30u: case 0x5au: {
        float squared = binary32(args[0]);

        if (opcode != 0x1au) {
            const int paired = opcode == 0x2bu || opcode == 0x2cu;
            const float x = paired
                ? binary32(args[1]) - binary32(args[0]) : squared;
            const float y = paired
                ? binary32(args[3]) - binary32(args[2]) : binary32(args[1]);
            const volatile float xx = x * x, yy = y * y;
            const volatile float xy = xx + yy;

            squared = xy;
            if (opcode == 0x2cu || opcode == 0x2eu || opcode == 0x30u) {
                const float z = opcode == 0x2cu
                    ? binary32(args[5]) - binary32(args[4]) : binary32(args[2]);
                const volatile float zz = z * z;

                squared = xy + zz;
            }
        }
        if (opcode == 0x30u || opcode == 0x5au) {
            status = vf2_tgp_table_sqrt(tgp, squared, &result, NULL);
            if (status != VF2_OK) return status;
            for (unsigned i = 0u; i < out; ++i)
                reply[i] = as_word(binary32(args[i]) * result);
            return VF2_OK;
        }
        status = vf2_tgp_table_sqrt(tgp, squared, NULL, &result);
        if (status != VF2_OK) return status;
        break;
    }
    case 0x21u: case 0x22u: case 0x24u: case 0x25u: case 0x5bu: {
        const uint32_t cosine = opcode == 0x22u || opcode == 0x25u || opcode == 0x5bu;
        uint32_t table_word;

        status = vf2_tgp_write_sincos_base(tgp, args[0]);
        if (status == VF2_OK) status = vf2_tgp_read_sincos(tgp, cosine, &table_word);
        if (status != VF2_OK) return status;
        if (opcode == 0x21u || opcode == 0x22u) {
            reply[0] = table_word;
            return VF2_OK;
        }
        if (opcode == 0x5bu) {
            uint32_t sine_word;
            status = vf2_tgp_read_sincos(tgp, 0u, &sine_word);
            if (status != VF2_OK) return status;
            {
                const float c = binary32(table_word), s = binary32(sine_word);
                const float x = binary32(args[1]), y = binary32(args[2]);
                const volatile float xc = x * c, ys = y * s;
                const volatile float yc = y * c, xs = x * s;

                reply[0] = as_word(xc - ys);
                reply[1] = as_word(yc + xs);
            }
            return VF2_OK;
        }
        result = binary32(args[1]) * binary32(table_word);
        break;
    }
    case 0x31u: {
        const float start = binary32(args[0]), stop = binary32(args[1]);
        const volatile float diff = stop - start;
        const volatile float scaled = diff * binary32(args[2]);
        const float duration = binary32(args[3]);
        if (duration == 0.0f) return VF2_ERROR_UNSUPPORTED;
        {
            const volatile float progress = scaled / duration;

            result = start + progress;
        }
        break;
    }
    case 0x5eu:
        for (unsigned i = 0u; i < 3u; ++i)
            reply[i] = as_word(binary32(args[i + 1u]) * binary32(args[0]));
        return VF2_OK;
    case 0x63u: {
        uint32_t cosine, sine;

        status = vf2_tgp_write_sincos_base(tgp, args[3]);
        if (status == VF2_OK) status = vf2_tgp_read_sincos(tgp, 1u, &cosine);
        if (status == VF2_OK) status = vf2_tgp_read_sincos(tgp, 0u, &sine);
        if (status != VF2_OK) return status;
        {
            const float origin_x = binary32(args[0]), origin_z = binary32(args[2]);
            const float target_x = binary32(args[4]), target_z = binary32(args[6]);
            const float c = binary32(cosine), s = binary32(sine);
            const volatile float xc = target_x * c, zs = target_z * s;
            const volatile float ox_c = origin_x * c, oz_s = origin_z * s;
            const volatile float xs = target_x * s, zc = target_z * c;
            const volatile float ox_s = origin_x * s, oz_c = origin_z * c;
            const volatile float x = xc + zs, z = zc + ox_s;
            const volatile float x0 = x - oz_s, z0 = z - xs;

            reply[0] = as_word(x0 - ox_c);
            reply[1] = as_word(binary32(args[5]) - binary32(args[1]));
            reply[2] = as_word(z0 - oz_c);
        }
        return VF2_OK;
    }
    case 0x26u: {
        const float sine = binary32(args[0]);
        const volatile float squared = sine * sine;
        uint32_t vector[2] = {UINT32_C(0x3f800000), 0u};
        float inverse;

        status = vf2_tgp_table_sqrt(tgp, 1.0f - squared, &inverse, NULL);
        if (status != VF2_OK) return status;
        vector[1] = as_word(sine * inverse);
        return table_angle(tgp, vector, reply);
    }
    case 0x27u: return table_angle(tgp, args, reply);
    case 0x59u: {
        const volatile float x = binary32(args[0]) * binary32(args[1]);
        const volatile float y = binary32(args[2]) * binary32(args[3]);
        result = x + y;
        break;
    }
    case 0x5cu:
        for (unsigned axis = 0u; axis < 3u; ++axis)
            reply[axis] = as_word(binary32(args[2u * axis]) + binary32(args[2u * axis + 1u]));
        return VF2_OK;
    case 0x32u: return evaluate_spline(args, reply);
    default: return VF2_ERROR_UNSUPPORTED;
    }
    reply[0] = as_word(result);
    return VF2_OK;
}
