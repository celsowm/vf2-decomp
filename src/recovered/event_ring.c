#include "vf2/recovered/event_ring.h"

vf2_status vf2_event_ring_enqueue_2b194(vf2_model2a *machine,
                                      vf2_i960_cpu *cpu)
{
    uint32_t head;
    uint8_t event;
    vf2_status status;
    if (machine == NULL || cpu == NULL || cpu->ip != UINT32_C(0x2b194)) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    head = cpu->registers[8];
    if (cpu->registers[29] != UINT32_C(0x515b00) || head >= 16u ||
        (cpu->registers[30] & 3u) != 0u) {
        return VF2_ERROR_UNSUPPORTED;
    }
    event = (uint8_t)cpu->registers[3];
    status = vf2_model2a_write(machine, UINT32_C(0x515b5c) + head,
                              &event, sizeof(event));
    if (status != VF2_OK) {
        return status;
    }
    cpu->registers[8] = (head + 1u) & 15u;
    cpu->ip = cpu->registers[30];
    cpu->executed_instructions += 4u;
    return VF2_OK;
}
