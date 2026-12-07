#include <stdio.h>
#include <stdlib.h>
#include "vf2/recovered/collision_table_leaf.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"
#include "vf2/native_runtime.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d case %u: %s\n", __LINE__, cases, #x); goto done; } } while (0)

int main(int argc, char **argv)
{
    vf2_model2a a = {0}, b = {0};
    uint8_t *rom = NULL, *data = NULL;
    size_t rs = 0, ds = 0;
    unsigned cases = 0, side, i, j, k, l, step;
    int result = EXIT_FAILURE;
    const uint8_t markers[] = {0u, 1u, 255u};
    const uint8_t options[] = {0u, 0x40u, 0xffu};
    CHECK(argc == 2);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &rs) == VF2_OK);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAIN_DATA, &data, &ds) == VF2_OK);
    CHECK(vf2_model2a_initialize(&a) && vf2_model2a_initialize(&b));
    CHECK(vf2_model2a_attach_main_rom(&a, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&b, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&a, data, ds) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&b, data, ds) == VF2_OK);
    for (side = 0; side < 2; ++side)
        for (i = 0; i < 30; ++i)
            for (j = 0; j < 2; ++j)
                for (k = 0; k < 3; ++k)
                    for (l = 0; l < 3; ++l) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_native_runtime_step_report report = {0};
        vf2_i960_snapshot_diff d = {0};
        vf2_model2a *machines[] = {&a, &b};
        uint32_t first = side ? 0x512980u : 0x510980u;
        uint32_t second = side ? 0x510980u : 0x512980u;
        uint8_t selector = (uint8_t)i;
        unsigned m;
        for (m = 0; m < 2; ++m) {
            CHECK(vf2_model2a_write_u32(machines[m], second + 0x1a4u, j << 11u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(machines[m], 0x50016cu, 0x599000u) == VF2_OK);
            CHECK(vf2_model2a_write(machines[m], first + 0x828u, &selector, 1u) == VF2_OK);
            CHECK(vf2_model2a_write(machines[m], 0x59c351u, &options[k], 1u) == VF2_OK);
            CHECK(vf2_model2a_write(machines[m], first + 0x85fu, &markers[l], 1u) == VF2_OK);
        }
        vf2_i960_cpu_reset(&n, 0, 0, 0x230d4u);
        n.registers[1] = 0x5ff780u; n.registers[31] = 0x5ff740u;
        n.registers[23] = first; n.registers[24] = second; n.registers[16] = 5u;
        n.arithmetic_control = 0x104u; n.compare_result = VF2_I960_COMPARE_LESS;
        CHECK(vf2_i960_cpu_enter_procedure(&n, 0x230d4u, 0x1000u) == VF2_OK);
        r = n;
        CHECK(vf2_native_runtime_initialize(&state, 4u) == VF2_OK);
        CHECK(vf2_native_runtime_step(&a, &n, &state, &report) == VF2_OK);
        CHECK(state.blocks_executed == 1u && state.task_bodies_executed == 0u);
        CHECK(state.recovered_instruction_count == n.executed_instructions);
        CHECK(state.recovered_procedure_calls == 1u &&
              state.recovered_procedure_returns == 2u);
        CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_STATE_LEAF);
        CHECK(report.entry_address == 0x230d4u && report.exit_address == 0x1000u);
        CHECK(report.recovered_instruction_count == n.executed_instructions);
        CHECK(report.recovered_procedure_calls == 1u &&
              report.recovered_procedure_returns == 2u);
        for (step = 0; step < 40 && r.ip != 0x1000u; ++step)
            CHECK(vf2_i960_step(&r, &b, NULL) == VF2_OK);
        CHECK(r.ip == 0x1000u && n.ip == 0x1000u);
        if (r.executed_instructions != n.executed_instructions)
            fprintf(stderr, "count ref=%llu native=%llu\n", (unsigned long long)r.executed_instructions, (unsigned long long)n.executed_instructions);
        CHECK(r.executed_instructions == n.executed_instructions);
        CHECK(r.procedure_calls == n.procedure_calls && n.procedure_calls == 2u);
        CHECK(r.procedure_returns == n.procedure_returns && n.procedure_returns == 2u);
        CHECK(r.maximum_local_frame_depth == n.maximum_local_frame_depth);
        CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &d) == VF2_OK);
        if (!d.equal) fprintf(stderr, "%s offset %zu exp %x act %x\n", d.component, d.first_offset, (unsigned)d.expected_value, (unsigned)d.actual_value);
        CHECK(d.equal);
        ++cases;
    }
    /* A foreign selector or shadow base must not create a child frame. */
    for (i = 0; i < 2; ++i) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_i960_snapshot_diff d = {0};
        uint8_t selector = i == 0u ? 30u : 0u;
        uint32_t shadow = i == 0u ? 0x599000u : 0u;
        CHECK(vf2_model2a_write_u32(&a, 0x512980u + 0x1a4u, 0u) == VF2_OK);
        CHECK(vf2_model2a_write_u32(&b, 0x512980u + 0x1a4u, 0u) == VF2_OK);
        CHECK(vf2_model2a_write(&a, 0x510980u + 0x828u, &selector, 1u) == VF2_OK);
        CHECK(vf2_model2a_write(&b, 0x510980u + 0x828u, &selector, 1u) == VF2_OK);
        CHECK(vf2_model2a_write_u32(&a, 0x50016cu, shadow) == VF2_OK);
        CHECK(vf2_model2a_write_u32(&b, 0x50016cu, shadow) == VF2_OK);
        vf2_i960_cpu_reset(&n, 0, 0, 0x230d4u);
        n.registers[1] = 0x5ff780u; n.registers[31] = 0x5ff740u;
        n.registers[23] = 0x510980u; n.registers[24] = 0x512980u; n.registers[16] = 5u;
        CHECK(vf2_i960_cpu_enter_procedure(&n, 0x230d4u, 0x1000u) == VF2_OK);
        r = n;
        CHECK(vf2_native_runtime_initialize(&state, 4u) == VF2_OK);
        CHECK(vf2_native_runtime_step(&a, &n, &state, NULL) == VF2_ERROR_UNSUPPORTED);
        CHECK(state.blocks_executed == 0u && state.task_bodies_executed == 0u);
        CHECK(state.recovered_instruction_count == 0u &&
              state.recovered_procedure_calls == 0u &&
              state.recovered_procedure_returns == 0u);
        CHECK(n.executed_instructions == 0u && n.procedure_calls == r.procedure_calls);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &d) == VF2_OK && d.equal);
    }
    printf("%u cases passed\n", cases);
    result = EXIT_SUCCESS;
done:
    vf2_model2a_shutdown(&a); vf2_model2a_shutdown(&b);
    free(rom); free(data);
    return result;
}
