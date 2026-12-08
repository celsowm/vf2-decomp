#include "vf2/recovered/collision_scale.h"
#include <float.h>
#include <string.h>

_Static_assert(sizeof(float) == sizeof(uint32_t) && FLT_RADIX == 2 &&
               FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128, "binary32 required");

static vf2_status scale_product(uint32_t left, uint32_t right, uint32_t *out)
{
    float a, b, product;
    if ((left & 0x7f800000u) == 0x7f800000u ||
        (right & 0x7f800000u) == 0x7f800000u) return VF2_ERROR_UNSUPPORTED;
    memcpy(&a, &left, sizeof(a));
    memcpy(&b, &right, sizeof(b));
    product = a * b;
    memcpy(out, &product, sizeof(product));
    return VF2_OK;
}

vf2_status vf2_collision_scale(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    uint32_t scale, product, half, flags, base, mode, cc;
    uint8_t bytes[7];
    vf2_status status;
    if (m == NULL || cpu == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (cpu->local_frame_depth == 0u || cpu->local_frame_depth > VF2_I960_MAX_LOCAL_FRAMES ||
        (cpu->registers[0] & 7u) != 0u) return VF2_ERROR_UNSUPPORTED;
    if (cpu->ip == 0x22e98u) {
        base = cpu->registers[16];
        if (m->main_data == NULL || base < VF2_MAIN_DATA_BASE ||
            base > VF2_MAIN_DATA_BASE + VF2_MAIN_DATA_PRIMARY_SIZE - 7u)
            return VF2_ERROR_UNSUPPORTED;
        status = vf2_model2a_read(m, base, bytes, sizeof(bytes));
        if (status != VF2_OK) return status;
        if (bytes[0] != 17u) return VF2_ERROR_UNSUPPORTED;
        half = (uint32_t)bytes[1] | ((uint32_t)bytes[2] << 8u);
        scale = (uint32_t)bytes[3] | ((uint32_t)bytes[4] << 8u) |
                ((uint32_t)bytes[5] << 16u) | ((uint32_t)bytes[6] << 24u);
        status = scale_product(cpu->registers[9], scale, &product);
        if (status != VF2_OK) return status;
        cpu->registers[3] = scale;
        cpu->registers[6] = half;
        cpu->registers[9] = product;
        cpu->registers[15] = (uint32_t)bytes[6] << 24u;
        cpu->ip = 0x22fbcu;
        cpu->executed_instructions += 17u;
        return VF2_OK;
    }
    if (cpu->ip != 0x22edcu || cpu->registers[16] != 0u) return VF2_ERROR_UNSUPPORTED;
    base = cpu->registers[7];
    if (base < 0x50a800u || base >= 0x50c800u || (base & 31u) != 0u ||
        (cpu->registers[24] != 0x510980u && cpu->registers[24] != 0x512980u))
        return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(m, cpu->registers[24] + 0x1a4u, &flags);
    if (status != VF2_OK) return status;
    mode = ((flags & 16u) != 0u ? 2u : 0u) + (cpu->registers[8] == 3u ? 1u : 0u);
    status = vf2_model2a_read(m, base + 0x18u + 2u * mode, bytes, 2u);
    if (status == VF2_OK) status = vf2_model2a_read_u32(m, base + 8u + 4u * mode, &scale);
    if (status != VF2_OK) return status;
    half = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u);
    if ((half & 0x8000u) != 0u) half |= 0xffff0000u;
    status = scale_product(cpu->registers[9], scale, &product);
    if (status != VF2_OK) return status;
    cc = cpu->registers[8] == 3u ? 2u : cpu->registers[8] < 3u ? 1u : 4u;
    cpu->registers[6] = half;
    cpu->registers[9] = product;
    cpu->registers[13] = scale;
    cpu->registers[15] = flags;
    cpu->compare_result = cc == 2u ? VF2_I960_COMPARE_EQUAL :
                          cc == 1u ? VF2_I960_COMPARE_GREATER : VF2_I960_COMPARE_LESS;
    cpu->arithmetic_control = (cpu->arithmetic_control & ~7u) | cc;
    cpu->ip = 0x22f28u;
    cpu->executed_instructions += mode == 3u ? 6u : 7u;
    return VF2_OK;
}
