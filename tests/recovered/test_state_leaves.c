#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vf2/recovered/state_leaves.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"
#include "vf2/native_runtime.h"

static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); ++failures; } } while (0)
#define LINK UINT32_C(0x1000)

static void setup(vf2_i960_cpu *cpu, uint32_t entry, uint32_t base, uint32_t value)
{
    unsigned i;
    vf2_i960_cpu_reset(cpu, 0u, 0u, entry);
    for (i = 3u; i < 32u; ++i) cpu->registers[i] = UINT32_C(0x12340000) + i;
    cpu->registers[1] = UINT32_C(0x5ff780);
    cpu->registers[31] = UINT32_C(0x5ff740);
    CHECK(vf2_i960_cpu_enter_procedure(cpu, entry, LINK) == VF2_OK);
    cpu->registers[4] = value;
    cpu->registers[7] = base;
    cpu->registers[8] = base;
    cpu->compare_result = VF2_I960_COMPARE_GREATER;
    cpu->arithmetic_control = 1u;
}

static void exercise(vf2_model2a *native, vf2_model2a *reference, int has_rom,
                     uint32_t entry, uint32_t base, uint32_t value)
{
    vf2_i960_cpu a, b;
    vf2_native_runtime_state state = {0};
    vf2_native_runtime_step_report report = {0};
    uint8_t seed[32], expected[32], actual[32];
    const int clear = entry == UINT32_C(0x43d4c);
    const uint32_t addr = clear ? UINT32_C(0x504060) : base + UINT32_C(0x1a0);
    const unsigned count = clear ? 5u : 2u;
    unsigned i;
    memset(seed, (int)(value & 255u), sizeof(seed));
    memcpy(expected, seed, sizeof(seed));
    if (clear) { expected[11] = 0u; memset(expected + 20, 0, 4u); }
    else expected[12] = (uint8_t)value;
    /* Distinguish the target byte from its neighbors. */
    if (!clear) seed[12] ^= UINT8_C(0xff);
    setup(&a, entry, base, value);
    b = a;
    CHECK(vf2_model2a_write(native, addr, seed, sizeof(seed)) == VF2_OK);
    CHECK(vf2_model2a_write(reference, addr, seed, sizeof(seed)) == VF2_OK);
    CHECK(vf2_native_runtime_initialize(&state, 4u) == VF2_OK);
    CHECK(vf2_native_runtime_step(native, &a, &state, &report) == VF2_OK);
    CHECK(state.blocks_executed == 1u && state.task_bodies_executed == 0u);
    CHECK(state.recovered_instruction_count == count &&
          state.recovered_procedure_calls == 0u && state.recovered_procedure_returns == 1u);
    CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_STATE_LEAF &&
          report.entry_address == entry && report.exit_address == LINK);
    CHECK(report.recovered_instruction_count == count &&
          report.recovered_procedure_calls == 0u && report.recovered_procedure_returns == 1u);
    CHECK(strcmp(vf2_native_runtime_step_kind_name(report.kind), "state-leaf") == 0);
    CHECK(a.ip == LINK && a.executed_instructions == count);
    CHECK(a.procedure_returns == 1u && a.local_frame_depth == 0u);
    CHECK(a.interpreted_instructions == 0u && a.lifted_instructions == 0u);
    CHECK(vf2_model2a_read(native, addr, actual, sizeof(actual)) == VF2_OK);
    CHECK(memcmp(actual, expected, sizeof(actual)) == 0);
    if (has_rom) {
        vf2_i960_snapshot_diff diff = {0};
        for (i = 0u; i < count; ++i) CHECK(vf2_i960_step(&b, reference, NULL) == VF2_OK);
        CHECK(b.ip == LINK && b.executed_instructions == count);
        CHECK(vf2_i960_compare_live_state(&b, reference, &a, native, &diff) == VF2_OK);
        if (!diff.equal) fprintf(stderr, "entry=%x value=%x diff=%s offset=%zu\n", (unsigned)entry, (unsigned)value, diff.component, diff.first_offset);
        CHECK(diff.equal);
    }
}

int main(int argc, char **argv)
{
    vf2_model2a native = {0}, reference = {0};
    uint8_t *rom = NULL;
    size_t size = 0u;
    unsigned i, j, k;
    const uint32_t entries[] = {0x54c3cu, 0x54c44u};
    const uint32_t bases[] = {0x510980u, 0x512980u};
    if (argc > 2) return EXIT_FAILURE;
    if (argc == 2 && vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &size) != VF2_OK) return EXIT_FAILURE;
    if (!vf2_model2a_initialize(&native) || !vf2_model2a_initialize(&reference)) { ++failures; goto done; }
    if (rom != NULL) {
        CHECK(vf2_model2a_attach_main_rom(&native, rom, size) == VF2_OK);
        CHECK(vf2_model2a_attach_main_rom(&reference, rom, size) == VF2_OK);
    }
    for (i = 0u; i < 2u; ++i)
        for (j = 0u; j < 2u; ++j)
            for (k = 0u; k < 256u; ++k)
                exercise(&native, &reference, rom != NULL, entries[i], bases[j], UINT32_C(0xabcd0000) | k);
    for (k = 0u; k < 256u; ++k)
        exercise(&native, &reference, rom != NULL, UINT32_C(0x43d4c), bases[0], k);
    {
        vf2_i960_cpu cpu;
        vf2_native_runtime_state state = {0};
        vf2_native_runtime_step_report report = {0};
        setup(&cpu, entries[0], 0u, 0u);
        CHECK(vf2_native_runtime_step(&native, &cpu, &state, &report) == VF2_ERROR_UNSUPPORTED);
        CHECK(state.blocks_executed == 0u && state.recovered_instruction_count == 0u &&
              state.recovered_procedure_returns == 0u);
        CHECK(vf2_state_leaf_execute(&native, &cpu) == VF2_ERROR_UNSUPPORTED);
        CHECK(cpu.ip == entries[0] && cpu.executed_instructions == 0u);
        cpu.local_frame_depth = 0u;
        CHECK(vf2_state_leaf_execute(&native, &cpu) == VF2_ERROR_UNSUPPORTED);
        CHECK(vf2_state_leaf_execute(NULL, &cpu) == VF2_ERROR_INVALID_ARGUMENT);
    }
done:
    vf2_model2a_shutdown(&reference);
    vf2_model2a_shutdown(&native);
    free(rom);
    if (failures) return EXIT_FAILURE;
    puts("state leaves: 1280 cases passed");
    return EXIT_SUCCESS;
}
