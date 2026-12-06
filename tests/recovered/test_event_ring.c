#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vf2/recovered/event_ring.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"
#include "vf2/native_runtime.h"

#define ENTRY UINT32_C(0x2b194)
#define LINK UINT32_C(0x2ac6c)
#define REGISTRY UINT32_C(0x515b00)

static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", \
    __LINE__, #x); ++failures; } } while (0)

static void setup(vf2_i960_cpu *cpu, uint32_t head, uint32_t value)
{
    vf2_i960_cpu_reset(cpu, 0u, 0u, ENTRY);
    cpu->registers[3] = value;
    cpu->registers[8] = head;
    cpu->registers[29] = REGISTRY;
    cpu->registers[30] = LINK;
    cpu->compare_result = VF2_I960_COMPARE_LESS;
    cpu->arithmetic_control = 4u;
}

static void run_cases(const uint8_t *rom, size_t rom_size)
{
    vf2_model2a native = {0}, reference = {0};
    uint32_t head, value;
    if (!vf2_model2a_initialize(&native) ||
        !vf2_model2a_initialize(&reference)) {
        ++failures;
        goto cleanup;
    }
    if (rom != NULL) {
        CHECK(vf2_model2a_attach_main_rom(&reference, rom, rom_size) == VF2_OK);
        CHECK(vf2_model2a_attach_main_rom(&native, rom, rom_size) == VF2_OK);
    }
    for (head = 0; head < 16u; ++head) {
        for (value = 0; value < 256u; ++value) {
            vf2_i960_cpu a, b;
            uint8_t before[18], actual[18], expected[18];
            uint32_t step;
            vf2_native_runtime_state state = {0};
            vf2_native_runtime_step_report report = {0};
            memset(before, 0x5a, sizeof(before));
            memcpy(expected, before, sizeof(expected));
            expected[head + 1u] = (uint8_t)value;
            setup(&a, head, value | UINT32_C(0xabcd0000));
            setup(&b, head, value | UINT32_C(0xabcd0000));
            CHECK(vf2_model2a_write(&native, REGISTRY + 0x5bu,
                                    before, sizeof(before)) == VF2_OK);
            CHECK(vf2_model2a_write(&reference, REGISTRY + 0x5bu,
                                    before, sizeof(before)) == VF2_OK);
            CHECK(vf2_native_runtime_initialize(&state, 4u) == VF2_OK);
            CHECK(vf2_native_runtime_step(&native, &a, &state, &report) == VF2_OK);
            CHECK(state.blocks_executed == 1u && state.recovered_instruction_count == 4u);
            CHECK(report.entry_address == ENTRY && report.exit_address == LINK);
            CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_TASK &&
                  report.task_kind == VF2_HYBRID_TASK_GAME_DISP &&
                  report.recovered_instruction_count == 4u);
            CHECK(vf2_model2a_read(&native, REGISTRY + 0x5bu,
                                   actual, sizeof(actual)) == VF2_OK);
            CHECK(memcmp(actual, expected, sizeof(actual)) == 0);
            CHECK(a.registers[8] == ((head + 1u) & 15u));
            CHECK(a.ip == LINK && a.executed_instructions == 4u);
            CHECK(a.interpreted_instructions == 0u && a.lifted_instructions == 0u);
            CHECK(a.compare_result == VF2_I960_COMPARE_LESS &&
                  a.arithmetic_control == 4u);
            CHECK(a.procedure_calls == 0u && a.procedure_returns == 0u);
            if (rom != NULL) {
                for (step = 0; step < 4u; ++step) {
                    if (vf2_i960_step(&b, &reference, NULL) != VF2_OK) {
                        ++failures;
                        break;
                    }
                }
                CHECK(b.ip == LINK && b.executed_instructions == 4u);
                /* Full-state comparisons are expensive: check all registers
                 * and ring bytes on every case, full state on each head's
                 * final value. */
                CHECK(memcmp(a.registers, b.registers, sizeof(a.registers)) == 0);
                CHECK(a.compare_result == b.compare_result &&
                      a.arithmetic_control == b.arithmetic_control);
                CHECK(vf2_model2a_read(&reference, REGISTRY + 0x5bu,
                                       actual, sizeof(actual)) == VF2_OK);
                CHECK(memcmp(actual, expected, sizeof(actual)) == 0);
                if (value == 255u) {
                    vf2_i960_snapshot_diff diff = {0};
                    CHECK(vf2_i960_compare_live_state(&b, &reference, &a,
                                                     &native, &diff) == VF2_OK);
                    CHECK(diff.equal);
                }
            }
        }
    }
    {
        vf2_i960_cpu cpu;
        vf2_native_runtime_state state = {0};
        setup(&cpu, 16u, 0u);
        CHECK(vf2_native_runtime_step(&native, &cpu, &state, NULL) == VF2_ERROR_UNSUPPORTED);
        CHECK(state.blocks_executed == 0u && state.recovered_instruction_count == 0u);
        CHECK(vf2_event_ring_enqueue_2b194(&native, &cpu) == VF2_ERROR_UNSUPPORTED);
        CHECK(cpu.ip == ENTRY && cpu.executed_instructions == 0u);
        setup(&cpu, 0u, 0u);
        cpu.registers[29] = 0u;
        CHECK(vf2_event_ring_enqueue_2b194(&native, &cpu) == VF2_ERROR_UNSUPPORTED);
        CHECK(vf2_event_ring_enqueue_2b194(NULL, &cpu) == VF2_ERROR_INVALID_ARGUMENT);
    }
cleanup:
    vf2_model2a_shutdown(&reference);
    vf2_model2a_shutdown(&native);
}

int main(int argc, char **argv)
{
    uint8_t *rom = NULL;
    size_t rom_size = 0u;
    if (argc == 2) {
        if (vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU,
                                    &rom, &rom_size) != VF2_OK) {
            return EXIT_FAILURE;
        }
    } else if (argc != 1) {
        return EXIT_FAILURE;
    }
    run_cases(rom, rom_size);
    free(rom);
    if (failures != 0) return EXIT_FAILURE;
    puts("event ring 2b194: 4096 cases passed");
    return EXIT_SUCCESS;
}
