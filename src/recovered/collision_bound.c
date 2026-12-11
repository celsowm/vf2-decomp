#include "vf2/recovered/collision_bound.h"
#include <float.h>
#include <string.h>

_Static_assert(sizeof(float) == sizeof(uint32_t) && FLT_RADIX == 2 &&
               FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128, "binary32 required");

/* Measured fighter records and the RAM shadow base used by the neighbouring
 * collision recoveries; anything else stays with the original program. */
#define SHADOW_BASE 0x599000u

static vf2_i960_compare_result compare(uint32_t left, uint32_t right, int is_signed)
{
    if (is_signed ? (int32_t)left < (int32_t)right : left < right) return VF2_I960_COMPARE_LESS;
    if (left == right) return VF2_I960_COMPARE_EQUAL;
    return VF2_I960_COMPARE_GREATER;
}

static uint32_t compare_bits(vf2_i960_compare_result result)
{
    return result == VF2_I960_COMPARE_LESS ? 4u :
           result == VF2_I960_COMPARE_EQUAL ? 2u :
           result == VF2_I960_COMPARE_GREATER ? 1u : 0u;
}

static vf2_status read_byte(vf2_model2a *m, uint32_t address, uint32_t *out)
{
    uint8_t value = 0u;
    vf2_status status = vf2_model2a_read(m, address, &value, 1u);
    *out = value;
    return status;
}

static vf2_status read_half(vf2_model2a *m, uint32_t address, int sign, uint32_t *out)
{
    uint8_t bytes[2] = {0u, 0u};
    vf2_status status = vf2_model2a_read(m, address, bytes, 2u);
    *out = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u);
    if (sign && (*out & 0x8000u) != 0u) *out |= 0xffff0000u;
    return status;
}

vf2_status vf2_collision_bound(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    const uint32_t g7 = cpu != NULL ? cpu->registers[VF2_I960_G0_REGISTER + 7u] : 0u;
    const uint32_t g8 = cpu != NULL ? cpu->registers[VF2_I960_G0_REGISTER + 8u] : 0u;
    uint32_t r[16], shadow, offset, factor, floor_value, ceiling, old_r6;
    uint32_t count = 3u;
    vf2_i960_compare_result cc;
    int adjust = 0;
    vf2_status status;
    if (m == NULL || cpu == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (cpu->ip != 0x22f28u || cpu->local_frame_depth == 0u ||
        cpu->local_frame_depth > VF2_I960_MAX_LOCAL_FRAMES || (cpu->registers[0] & 7u) != 0u ||
        !((g7 == 0x510980u && g8 == 0x512980u) || (g7 == 0x512980u && g8 == 0x510980u)))
        return VF2_ERROR_UNSUPPORTED;
    memcpy(r, cpu->registers, sizeof(r));
    status = vf2_model2a_read_u32(m, 0x50016cu, &shadow);
    if (status != VF2_OK) return status;
    if (shadow != SHADOW_BASE) return VF2_ERROR_UNSUPPORTED;
    /* 0x22f28 ld; 0x22f30 ldob; 0x22f38 bbc 6 */
    status = read_byte(m, shadow + 0x3351u, &r[15]);
    if (status != VF2_OK) return status;
    if ((r[15] & 0x40u) != 0u) {
        /* 0x22f3c ldob g8+0x6d8; 0x22f40 cmpobl 1, r3 */
        status = read_byte(m, g8 + 0x6d8u, &r[3]);
        if (status != VF2_OK) return status;
        count += 2u;
        cc = compare(1u, r[3], 0);
        if (cc != VF2_I960_COMPARE_LESS) {
            /* 0x22f44 ldob g7+0x1b1; 0x22f48 cmpobe 4, r14 */
            status = read_byte(m, g7 + 0x1b1u, &r[14]);
            if (status != VF2_OK) return status;
            count += 2u;
            cc = compare(4u, r[14], 0);
            if (cc == VF2_I960_COMPARE_EQUAL) adjust = 1;
            else adjust = -1;
        }
    } else {
        cc = VF2_I960_COMPARE_NONE;
        adjust = -1;
    }
    if (adjust < 0) {
        /* 0x22f4c ldob g7+0x1b0; 0x22f50 cmpobne 4, r14 */
        status = read_byte(m, g7 + 0x1b0u, &r[14]);
        if (status != VF2_OK) return status;
        count += 2u;
        cc = compare(4u, r[14], 0);
        adjust = cc == VF2_I960_COMPARE_EQUAL;
    }
    if (adjust > 0) {
        float left, right, product;
        int64_t sum;
        /* 0x22f54 ldis; 0x22f5c addi; 0x22f60 ld; 0x22f68 mulr */
        status = read_half(m, 0x50a0b0u, 1, &offset);
        if (status == VF2_OK) status = vf2_model2a_read_u32(m, 0x50a0a8u, &factor);
        if (status != VF2_OK) return status;
        sum = (int64_t)(int32_t)r[6] + (int64_t)(int32_t)offset;
        /* Integer-overflow faults are not modelled: refuse them. */
        if (sum > INT32_MAX || sum < INT32_MIN) return VF2_ERROR_UNSUPPORTED;
        if ((factor & 0x7f800000u) == 0x7f800000u || (r[9] & 0x7f800000u) == 0x7f800000u)
            return VF2_ERROR_UNSUPPORTED;
        memcpy(&left, &factor, sizeof(left));
        memcpy(&right, &r[9], sizeof(right));
        product = right * left;
        r[6] = (uint32_t)(int32_t)sum;
        r[13] = factor;
        memcpy(&r[9], &product, sizeof(product));
        count += 4u;
    }
    /* 0x22f6c ldob g8+0x6d9; 0x22f70 ldob; 0x22f78 cmpoble r4, r3 */
    status = read_byte(m, g8 + 0x6d9u, &r[4]);
    if (status == VF2_OK) status = read_byte(m, 0x50a16eu, &r[3]);
    if (status != VF2_OK) return status;
    count += 3u;
    cc = compare(r[4], r[3], 0);
    if (cc == VF2_I960_COMPARE_GREATER) {
        /* 0x22f7c subo; ldos; mulo; mov; subo; ldos; cmpoble r3, r15 */
        status = read_half(m, 0x50a14eu, 0, &r[13]);
        if (status == VF2_OK) status = read_half(m, 0x50a170u, 0, &floor_value);
        if (status != VF2_OK) return status;
        r[4] = (r[4] - r[3]) * r[13];
        old_r6 = r[6];
        r[15] = old_r6;
        r[6] = old_r6 - r[4];
        r[3] = floor_value;
        count += 7u;
        cc = compare(r[3], r[15], 0);
        if (cc == VF2_I960_COMPARE_GREATER) {
            r[3] = 0u; /* 0x22fa0 */
            ++count;
        }
        /* 0x22fa4 cmpibge r6, r3 */
        ++count;
        cc = compare(r[6], r[3], 1);
        if (cc == VF2_I960_COMPARE_LESS) {
            r[6] = r[3]; /* 0x22fa8 */
            ++count;
        }
    }
    /* 0x22fac ldis; 0x22fb4 cmpible r6, r3 */
    status = read_half(m, 0x50a0b4u, 1, &ceiling);
    if (status != VF2_OK) return status;
    r[3] = ceiling;
    count += 2u;
    cc = compare(r[6], r[3], 1);
    if (cc == VF2_I960_COMPARE_GREATER) {
        r[6] = r[3]; /* 0x22fb8 */
        ++count;
    }
    memcpy(cpu->registers, r, sizeof(r));
    cpu->compare_result = cc;
    cpu->arithmetic_control = (cpu->arithmetic_control & ~7u) | compare_bits(cc);
    cpu->ip = 0x22fbcu;
    cpu->executed_instructions += count;
    return VF2_OK;
}
