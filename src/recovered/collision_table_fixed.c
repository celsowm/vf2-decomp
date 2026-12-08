#include "vf2/recovered/collision_table_leaf.h"

static vf2_status read_half(vf2_model2a *m, uint32_t addr, uint32_t *value)
{
    uint8_t b[2];
    vf2_status status = vf2_model2a_read(m, addr, b, sizeof(b));
    if (status == VF2_OK) {
        *value = (uint32_t)b[0] | ((uint32_t)b[1] << 8u);
        if ((*value & 0x8000u) != 0u) *value |= 0xffff0000u;
    }
    return status;
}

/* Arguments 0..4, bit 26 clear. The original selects a fixed or
 * variable table according to bit 25, including the persistent
 * configuration override and the early command-0x59 return. */
vf2_status vf2_collision_fixed_table(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    uint32_t first, second, flags, shadow, table, selector, global;
    uint32_t a, b, c, f1, f2, index, value, sum, bits;
    int nested;
    uint8_t low, options, marker;
    uint64_t count = 36u;
    vf2_status status;
    if (m == NULL || cpu == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (cpu->ip != 0x230d4u || cpu->registers[16] > 4u ||
        cpu->local_frame_depth == 0u || cpu->local_frame_depth > VF2_I960_MAX_LOCAL_FRAMES ||
        (cpu->registers[0] & 7u) != 0u || m->main_data == NULL)
        return VF2_ERROR_UNSUPPORTED;
    first = cpu->registers[23]; second = cpu->registers[24];
    if (!((first == 0x510980u && second == 0x512980u) ||
          (first == 0x512980u && second == 0x510980u))) return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(m, second + 0x1a4u, &flags);
    if (status != VF2_OK) return status;
    if ((flags & 0x04000000u) != 0u) return VF2_ERROR_UNSUPPORTED;
    nested = (flags & 0x02000000u) == 0u;
    if (nested && cpu->local_frame_depth >= VF2_I960_MAX_LOCAL_FRAMES)
        return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read(m, first + 0x828u, &low, 1u);
    if (status != VF2_OK) return status;
    status = vf2_model2a_read_u32(m, 0x0201ccfcu + (uint32_t)low * 4u, &table);
    if (status == VF2_OK) status = read_half(m, first + 0x828u, &selector);
    if (status == VF2_OK) status = vf2_model2a_read_u32(m, 0x50016cu, &shadow);
    if (status != VF2_OK) return status;
    if (shadow != 0x599000u) return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read(m, shadow + 0x3351u, &options, 1u);
    if (status != VF2_OK) return status;
    if (nested && low >= 30u)
        return VF2_ERROR_UNSUPPORTED;
    if ((options & 0x40u) != 0u) {
        status = vf2_model2a_read_u32(m, 0x500828u, &global);
        if (status != VF2_OK) return status;
        count += 2u;
        if (global == cpu->registers[29]) {
            ++count;
            if (low == 4u) {
                status = read_half(m, second + 0x6dau, &value);
                if (status != VF2_OK) return status;
                count += value != 0u ? 3u : 2u;
                if (value != 0u) table = 0x23e48u;
            }
        }
    }
    status = vf2_model2a_read_u32(m, first, &f1);
    if (status == VF2_OK) status = vf2_model2a_read_u32(m, second, &f2);
    if (status == VF2_OK) status = read_half(m, first + 0x82au, &a);
    if (status == VF2_OK) status = read_half(m, first + 0x26u, &b);
    if (status == VF2_OK) status = read_half(m, second + 0x5b4u, &c);
    if (status != VF2_OK) return status;
    index = ((selector >> 15u) ^ ((f1 ^ f2) >> 6u) ^ (flags >> 21u)) & 1u;
    if ((flags & 8u) != 0u) { index += 4u; ++count; }
    sum = a + b - c + 0x4000u;
    if ((sum & 0x8000u) == 0u) { index += 2u; ++count; }
    if (nested && (options & 0x40u) != 0u) {
        status = vf2_model2a_read(m, first + 0x85fu, &marker, 1u);
        if (status != VF2_OK) return status;
        count += 2u;
        if (marker == 1u) {
            ++count;
            if (cpu->registers[16] == 2u) {
                ++count;
                if (index < 2u) {
                    cpu->registers[16] = 0x59u;
                    cpu->compare_result = VF2_I960_COMPARE_GREATER;
                    cpu->arithmetic_control = (cpu->arithmetic_control & ~7u) | 1u;
                    status = vf2_i960_cpu_return_procedure(cpu, m);
                    if (status == VF2_OK) cpu->executed_instructions += count + 4u;
                    return status;
                }
            }
        }
    }
    index += cpu->registers[16] * 8u;
    if (nested) {
        if (table != 0x23e48u && (table < 0x02000000u || table > 0x023fff60u || (table & 3u) != 0u))
            return VF2_ERROR_UNSUPPORTED;
        status = vf2_model2a_read_u32(m, table + index * 4u, &value);
        if (status != VF2_OK) return status;
        if (value == 0x2ceu) {
            status = vf2_model2a_read_u32(m, second + 0x1f8u, &bits);
            if (status != VF2_OK) return status;
            if ((bits & 0x7fffffffu) > 0x7f800000u) return VF2_ERROR_UNSUPPORTED;
        }
        cpu->registers[16] = value;
        status = vf2_i960_cpu_enter_procedure(cpu, 0x23238u, 0x23234u);
        if (status == VF2_OK) status = vf2_collision_adjust_command(m, cpu);
        if (status == VF2_OK) status = vf2_i960_cpu_return_procedure(cpu, m);
        if (status == VF2_OK) cpu->executed_instructions += count + 4u;
        return status;
    }
    status = vf2_model2a_read_u32(m, 0x23d98u + index * 4u, &value);
    if (status != VF2_OK) return status;
    cpu->registers[16] = value;
    cpu->compare_result = VF2_I960_COMPARE_EQUAL;
    cpu->arithmetic_control = (cpu->arithmetic_control & ~7u) | 2u;
    status = vf2_i960_cpu_return_procedure(cpu, m);
    if (status == VF2_OK) cpu->executed_instructions += count;
    return status;
}
