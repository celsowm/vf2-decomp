#include "vf2/recovered/collision_table_leaf.h"

/* Argument-five, bit-26/25-clear path. Resolve every ROM lookup and
 * admission condition before creating the nested procedure frame. */
vf2_status vf2_collision_argument5_nested(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    uint32_t first, second, flags, shadow, table, command, index, bits;
    uint8_t selector, options, marker;
    uint64_t count = 16u;
    vf2_status status;
    if (m == NULL || cpu == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (cpu->ip != 0x230d4u || cpu->registers[16] != 5u ||
        cpu->local_frame_depth == 0u || cpu->local_frame_depth >= VF2_I960_MAX_LOCAL_FRAMES ||
        (cpu->registers[0] & 7u) != 0u || m->main_data == NULL)
        return VF2_ERROR_UNSUPPORTED;
    first = cpu->registers[23]; second = cpu->registers[24];
    if (!((first == 0x510980u && second == 0x512980u) ||
          (first == 0x512980u && second == 0x510980u))) return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(m, second + 0x1a4u, &flags);
    if (status != VF2_OK) return status;
    if ((flags & 0x06000000u) != 0u) return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read(m, first + 0x828u, &selector, 1u);
    if (status != VF2_OK) return status;
    if (selector >= 30u) return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(m, 0x0201ccfcu + (uint32_t)selector * 4u, &table);
    if (status == VF2_OK) status = vf2_model2a_read_u32(m, 0x50016cu, &shadow);
    if (status != VF2_OK) return status;
    if (shadow != 0x599000u) return VF2_ERROR_UNSUPPORTED;
    index = (flags & 0x800u) != 0u ? 42u : 40u;
    if (index == 42u) count += 2u;
    if (table < 0x02000000u || table > 0x023fff54u || (table & 3u) != 0u)
        return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read(m, shadow + 0x3351u, &options, 1u);
    if (status != VF2_OK) return status;
    if ((options & 0x40u) != 0u) {
        status = vf2_model2a_read(m, first + 0x85fu, &marker, 1u);
        if (status != VF2_OK) return status;
        count += marker == 1u ? 3u : 2u;
    }
    status = vf2_model2a_read_u32(m, table + index * 4u, &command);
    if (status != VF2_OK) return status;
    if (command == 0x2ceu) {
        status = vf2_model2a_read_u32(m, second + 0x1f8u, &bits);
        if (status != VF2_OK) return status;
        if ((bits & 0x7fffffffu) > 0x7f800000u) return VF2_ERROR_UNSUPPORTED;
    }
    cpu->registers[3] = index;
    cpu->registers[8] = selector;
    cpu->registers[11] = table;
    cpu->registers[15] = (options & 0x40u) != 0u ? marker : options;
    cpu->registers[16] = command;
    status = vf2_i960_cpu_enter_procedure(cpu, 0x23238u, 0x23234u);
    if (status == VF2_OK) status = vf2_collision_adjust_command(m, cpu);
    if (status == VF2_OK) status = vf2_i960_cpu_return_procedure(cpu, m);
    if (status == VF2_OK) cpu->executed_instructions += count;
    return status;
}
