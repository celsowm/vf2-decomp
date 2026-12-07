#include "vf2/recovered/collision_table_leaf.h"

static vf2_status read_signed_half(vf2_model2a *m, uint32_t address, uint32_t *out)
{
    uint8_t b[2];
    vf2_status status = vf2_model2a_read(m, address, b, sizeof(b));
    if (status == VF2_OK) {
        *out = (uint32_t)b[0] | ((uint32_t)b[1] << 8u);
        if ((*out & 0x8000u) != 0u) *out |= 0xffff0000u;
    }
    return status;
}

vf2_status vf2_collision_table_leaf(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    uint32_t first, second, flags, a, b, c, mode, sum, index, table, value;
    uint64_t count;
    vf2_status status;
    if (m == NULL || cpu == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (cpu->ip != 0x230d4u || cpu->local_frame_depth == 0u ||
        cpu->local_frame_depth > VF2_I960_MAX_LOCAL_FRAMES ||
        (cpu->registers[0] & 7u) != 0u || m->main_data == NULL)
        return VF2_ERROR_UNSUPPORTED;
    first = cpu->registers[23]; second = cpu->registers[24];
    if (!((first == 0x510980u && second == 0x512980u) ||
          (first == 0x512980u && second == 0x510980u))) return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(m, second + 0x1a4u, &flags);
    if (status != VF2_OK) return status;
    if ((flags & 0x04000000u) == 0u) {
        uint8_t selector;
        if (cpu->registers[16] < 5u && (flags & 0x02000000u) != 0u)
            return vf2_collision_fixed_table(m, cpu);
        /* Argument five with bit 25 clear uses the nested command helper. */
        if (cpu->registers[16] == 5u && (flags & 0x02000000u) == 0u)
            return vf2_collision_argument5_nested(m, cpu);
        /* The g0=5, bit-25 path uses the fixed program-ROM table.
         * Other arguments remain unadmitted. */
        if (cpu->registers[16] != 5u || (flags & 0x02000000u) == 0u)
            return VF2_ERROR_UNSUPPORTED;
        status = vf2_model2a_read(m, first + 0x828u, &selector, 1u);
        if (status == VF2_OK)
            status = vf2_model2a_read_u32(m, 0x0201ccfcu + (uint32_t)selector * 4u, &table);
        if (status != VF2_OK) return status;
        index = (flags & 0x800u) != 0u ? 42u : 40u;
        status = vf2_model2a_read_u32(m, 0x23d98u + index * 4u, &value);
        if (status != VF2_OK) return status;
        cpu->registers[16] = value;
        cpu->compare_result = VF2_I960_COMPARE_EQUAL;
        cpu->arithmetic_control = (cpu->arithmetic_control & ~7u) | 2u;
        status = vf2_i960_cpu_return_procedure(cpu, m);
        if (status == VF2_OK) cpu->executed_instructions += index == 42u ? 14u : 12u;
        return status;
    }
    status = read_signed_half(m, first + 0x82au, &a);
    if (status == VF2_OK) status = read_signed_half(m, first + 0x26u, &b);
    if (status == VF2_OK) status = read_signed_half(m, second + 0x5b4u, &c);
    if (status == VF2_OK) status = vf2_model2a_read_u32(m, second + 0x142u, &mode);
    if (status != VF2_OK) return status;
    sum = a + b - c + 0x4000u;
    if ((mode & 0x8000u) != 0u) {
        table = 0x0201cc48u;
        index = (sum & 0x8000u) == 0u ? 1u : 0u;
        count = 16u + index;
    } else {
        table = 0x0201cc54u;
        index = (sum & 0x8000u) != 0u ? 1u : 0u;
        count = 16u + 2u * index;
    }
    status = vf2_model2a_read_u32(m, table + 4u * index, &value);
    if (status != VF2_OK) return status;
    cpu->registers[16] = value;
    cpu->compare_result = (sum & 0x8000u) != 0u ? VF2_I960_COMPARE_EQUAL : VF2_I960_COMPARE_NONE;
    cpu->arithmetic_control = (cpu->arithmetic_control & ~7u) | ((sum & 0x8000u) != 0u ? 2u : 0u);
    status = vf2_i960_cpu_return_procedure(cpu, m);
    if (status == VF2_OK) cpu->executed_instructions += count;
    return status;
}

/* The nested selector adjusts only command 0x2ce, using the second
 * fighter's saved float. Compare the IEEE-754 encodings directly:
 * both thresholds are positive and finite. NaNs remain unadmitted. */
vf2_status vf2_collision_adjust_command(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    uint32_t value, bits, cc, base;
    uint64_t count;
    vf2_status status;
    if (m == NULL || cpu == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (cpu->ip != 0x23238u || cpu->local_frame_depth == 0u ||
        cpu->local_frame_depth > VF2_I960_MAX_LOCAL_FRAMES ||
        (cpu->registers[0] & 7u) != 0u) return VF2_ERROR_UNSUPPORTED;
    value = cpu->registers[16];
    count = 3u;
    cc = value > 0x2ceu ? 4u : 1u;
    if (value == 0x2ceu) {
        base = cpu->registers[24];
        if (base != 0x510980u && base != 0x512980u)
            return VF2_ERROR_UNSUPPORTED;
        status = vf2_model2a_read_u32(m, base + 0x1f8u, &bits);
        if (status != VF2_OK) return status;
        if ((bits & 0x7fffffffu) > 0x7f800000u)
            return VF2_ERROR_UNSUPPORTED;
        if ((bits & 0x80000000u) == 0u && bits > 0x3f666666u) {
            count = 7u;
            cc = 1u;
        } else if ((bits & 0x80000000u) == 0u && bits > 0x3f19999au) {
            count = 11u;
            cc = 1u;
            value = 0xa7u;
        } else {
            count = 12u;
            cc = bits == 0x3f19999au ? 2u : 4u;
            value = 0x2cfu;
        }
    }
    cpu->registers[16] = value;
    cpu->compare_result = cc == 1u ? VF2_I960_COMPARE_GREATER :
        cc == 2u ? VF2_I960_COMPARE_EQUAL : VF2_I960_COMPARE_LESS;
    cpu->arithmetic_control = (cpu->arithmetic_control & ~7u) | cc;
    status = vf2_i960_cpu_return_procedure(cpu, m);
    if (status == VF2_OK) cpu->executed_instructions += count;
    return status;
}
