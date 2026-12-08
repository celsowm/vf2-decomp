#include "vf2/recovered/state_leaves.h"
#include "vf2/recovered/collision_table_leaf.h"
#include "fighter_state_leaves.inc"
#include "damage_leaves.inc"

vf2_status vf2_state_leaf_execute(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    uint32_t base;
    uint64_t count;
    vf2_status status;
    const uint8_t zero = 0u;
    if (machine == NULL || cpu == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (cpu->local_frame_depth == 0u ||
        cpu->local_frame_depth > VF2_I960_MAX_LOCAL_FRAMES ||
        (cpu->registers[0] & 7u) != 0u) return VF2_ERROR_UNSUPPORTED;
    switch (cpu->ip) {
    case UINT32_C(0x22e38):
        return collision_argument4_prefix(machine, cpu);
    case UINT32_C(0x54c3c):
    case UINT32_C(0x54c44): {
        const uint8_t value = (uint8_t)cpu->registers[4];
        base = cpu->registers[cpu->ip == UINT32_C(0x54c3c) ? 7u : 8u];
        if (base != UINT32_C(0x510980) && base != UINT32_C(0x512980))
            return VF2_ERROR_UNSUPPORTED;
        status = vf2_model2a_write(machine, base + UINT32_C(0x1ac),
                                  &value, sizeof(value));
        count = 2u;
        break;
    }
    case UINT32_C(0x18b14):
    case UINT32_C(0x14dac):
        base = cpu->registers[23];
        if (base != UINT32_C(0x510980) && base != UINT32_C(0x512980))
            return VF2_ERROR_UNSUPPORTED;
        status = cpu->ip == UINT32_C(0x18b14)
            ? restore_fighter_position(machine, cpu, base, &count)
            : clear_fighter_field_if_due(machine, cpu, base, &count);
        break;
    case UINT32_C(0x22e24):
        status = collision_command_join(machine, cpu, &count);
        break;
    case UINT32_C(0x230a0):
        status = collision_counter_exit(machine, cpu, &count);
        break;
    case UINT32_C(0x22d8c):
        status = collision_command_damage_tail(machine, cpu, &count);
        break;
    case UINT32_C(0x22dac):
        status = collision_scaled_damage_tail(machine, cpu, &count);
        break;
    case UINT32_C(0x23070):
        status = collision_damage_tail(machine, cpu, &count);
        break;
    case UINT32_C(0x18ac8):
        status = damage_tally(machine, cpu, &count);
        break;
    case UINT32_C(0x18a54):
        status = apply_damage_zero_selection(machine, cpu, &count);
        break;
    case UINT32_C(0x43d4c):
        status = vf2_model2a_write_u32(machine, UINT32_C(0x504074), 0u);
        if (status == VF2_OK)
            status = vf2_model2a_write(machine, UINT32_C(0x50406b),
                                      &zero, sizeof(zero));
        count = 5u;
        break;
    default:
        return VF2_ERROR_UNSUPPORTED;
    }
    if (status != VF2_OK) return status;
    status = vf2_i960_cpu_return_procedure(cpu, machine);
    if (status == VF2_OK) cpu->executed_instructions += count;
    return status;
}
