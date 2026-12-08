#include "vf2/recovered/collision_record_walk.h"

/* Read-only record walk at 0x1ab34. All admitted pointers stay inside
 * the primary main-data ROM; malformed or unbounded chains reject. */
vf2_status vf2_collision_record_walk(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    uint32_t record, result = 0u;
    uint64_t count = 4u;
    unsigned i;
    vf2_status status;
    if (m == NULL || cpu == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (cpu->ip != 0x1ab34u || cpu->local_frame_depth == 0u ||
        cpu->local_frame_depth > VF2_I960_MAX_LOCAL_FRAMES ||
        (cpu->registers[0] & 7u) != 0u || m->main_data == NULL ||
        m->main_rom == NULL) return VF2_ERROR_UNSUPPORTED;
    status = vf2_model2a_read_u32(m, 0x0200d34cu + (cpu->registers[16] & 0x1fffu) * 4u, &record);
    if (status != VF2_OK) return status;
    if (record < VF2_MAIN_DATA_BASE ||
        record >= VF2_MAIN_DATA_BASE + VF2_MAIN_DATA_PRIMARY_SIZE - 8u)
        return VF2_ERROR_UNSUPPORTED;
    record += 8u;
    for (i = 0u; i < 32u; ++i) {
        uint8_t type, step;
        if (record >= VF2_MAIN_DATA_BASE + VF2_MAIN_DATA_PRIMARY_SIZE)
            return VF2_ERROR_UNSUPPORTED;
        status = vf2_model2a_read(m, record, &type, 1u);
        if (status != VF2_OK) return status;
        count += 2u;
        if ((uint32_t)type == cpu->registers[17]) {
            result = record;
            break;
        }
        ++count;
        if (type == 0u) { ++count; break; }
        ++count;
        if (type == 8u) { ++count; break; }
        status = vf2_model2a_read(m, 0x1b7f6u + (uint32_t)type, &step, 1u);
        if (status != VF2_OK) return status;
        if (step == 0u) return VF2_ERROR_UNSUPPORTED;
        count += 3u;
        record += (uint32_t)step;
    }
    if (i == 32u) return VF2_ERROR_UNSUPPORTED;
    cpu->registers[16] = result;
    cpu->compare_result = VF2_I960_COMPARE_EQUAL;
    cpu->arithmetic_control = (cpu->arithmetic_control & ~7u) | 2u;
    status = vf2_i960_cpu_return_procedure(cpu, m);
    if (status == VF2_OK) cpu->executed_instructions += count + 1u;
    return status;
}

/* Call and compare at 0x22e90: preserve the live enclosing frame and
 * stop at the first instruction of the hit or miss continuation. */
vf2_status vf2_collision_record_call(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    vf2_i960_cpu staged;
    vf2_status status;
    if (m == NULL || cpu == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (cpu->ip != 0x22e90u || cpu->local_frame_depth == 0u ||
        cpu->local_frame_depth >= VF2_I960_MAX_LOCAL_FRAMES ||
        (cpu->registers[0] & 7u) != 0u || cpu->registers[17] != 17u)
        return VF2_ERROR_UNSUPPORTED;
    staged = *cpu;
    status = vf2_i960_cpu_enter_procedure(&staged, 0x1ab34u, 0x22e94u);
    if (status == VF2_OK) status = vf2_collision_record_walk(m, &staged);
    if (status != VF2_OK) return status;
    if (staged.ip != 0x22e94u) return VF2_ERROR_UNSUPPORTED;
    if (staged.registers[16] == 0u) {
        staged.ip = 0x22edcu;
        staged.compare_result = VF2_I960_COMPARE_EQUAL;
        staged.arithmetic_control = (staged.arithmetic_control & ~7u) | 2u;
    } else {
        staged.ip = 0x22e98u;
        staged.compare_result = VF2_I960_COMPARE_LESS;
        staged.arithmetic_control = (staged.arithmetic_control & ~7u) | 4u;
    }
    staged.executed_instructions += 2u;
    *cpu = staged;
    return VF2_OK;
}
