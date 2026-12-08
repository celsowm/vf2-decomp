#include <stdio.h>
#include <stdlib.h>
#include "vf2/native_runtime.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d index %u type %u: %s\n", __LINE__, index, type, #x); goto done; } } while (0)

int main(int argc, char **argv)
{
    vf2_model2a a = {0}, b = {0};
    uint8_t *rom = NULL, *data = NULL;
    size_t rs = 0u, ds = 0u;
    unsigned index = 0u, type = 0u, sample, step, cases = 0u, hits = 0u, misses = 0u, rejected = 0u;
    int result = EXIT_FAILURE;
    const uint32_t types[] = {17u, 0u, 8u, 3u, 5u, 15u, 22u, 0x103u, 0xffffffffu};
    CHECK(argc == 2);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &rs) == VF2_OK);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAIN_DATA, &data, &ds) == VF2_OK);
    CHECK(vf2_model2a_initialize(&a) && vf2_model2a_initialize(&b));
    CHECK(vf2_model2a_attach_main_rom(&a, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&b, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&a, data, ds) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&b, data, ds) == VF2_OK);
    /* All command indices for type 17, then other types on a fixed stride. */
    for (sample = 0u; sample < sizeof(types)/sizeof(types[0]); ++sample)
    for (index = 0u; index < 8192u; index += sample == 0u ? 1u : 31u) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_native_runtime_step_report report = {0};
        vf2_i960_snapshot_diff diff = {0};
        vf2_status status;
        type = types[sample];
        vf2_i960_cpu_reset(&n, 0u, 0u, 0x1ab34u);
        n.registers[1] = 0x5ff780u; n.registers[31] = 0x5ff740u;
        n.registers[16] = 0x12340000u | index; n.registers[17] = type;
        n.arithmetic_control = 0x104u; n.compare_result = VF2_I960_COMPARE_LESS;
        CHECK(vf2_i960_cpu_enter_procedure(&n, 0x1ab34u, 0x22e94u) == VF2_OK);
        r = n;
        status = vf2_native_runtime_step(&a, &n, &state, &report);
        if (status != VF2_OK) {
            CHECK(state.blocks_executed == 0u && state.recovered_instruction_count == 0u);
            CHECK(n.executed_instructions == 0u && n.procedure_calls == r.procedure_calls);
            CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
            ++rejected;
            continue;
        }
        for (step = 0u; step < 240u && r.ip != 0x22e94u; ++step)
            CHECK(vf2_i960_step(&r, &b, NULL) == VF2_OK);
        CHECK(r.ip == 0x22e94u && n.ip == r.ip);
        CHECK(r.executed_instructions == n.executed_instructions);
        CHECK(r.procedure_calls == n.procedure_calls && r.procedure_returns == n.procedure_returns);
        CHECK(state.blocks_executed == 1u && state.recovered_instruction_count == n.executed_instructions);
        CHECK(state.recovered_procedure_calls == 0u && state.recovered_procedure_returns == 1u);
        CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_STATE_LEAF && report.exit_address == 0x22e94u);
        CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK);
        if (!diff.equal) fprintf(stderr, "%s offset %zu expected %x actual %x\n", diff.component, diff.first_offset, (unsigned)diff.expected_value, (unsigned)diff.actual_value);
        CHECK(diff.equal);
        if (n.registers[16] == 0u) ++misses; else ++hits;
        ++cases;
    }
    CHECK(hits > 0u && misses > 0u && rejected > 0u);
    printf("%u differential cases (%u hits, %u misses), %u unchanged rejections\n", cases, hits, misses, rejected);
    result = EXIT_SUCCESS;
done:
    vf2_model2a_shutdown(&a); vf2_model2a_shutdown(&b);
    free(rom); free(data);
    return result;
}
