#include <stdio.h>
#include <stdlib.h>
#include "vf2/recovered/collision_record_walk.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d index %u variant %u: %s\n", __LINE__, index, variant, #x); goto done; } } while (0)

int main(int argc, char **argv)
{
    vf2_model2a a = {0}, b = {0};
    uint8_t *rom = NULL, *data = NULL;
    size_t rs = 0u, ds = 0u;
    unsigned index = 0u, variant = 0u, step, hits = 0u, misses = 0u, rejected = 0u;
    int result = EXIT_FAILURE;
    CHECK(argc == 2);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &rs) == VF2_OK);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAIN_DATA, &data, &ds) == VF2_OK);
    CHECK(vf2_model2a_initialize(&a) && vf2_model2a_initialize(&b));
    CHECK(vf2_model2a_attach_main_rom(&a, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&b, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&a, data, ds) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&b, data, ds) == VF2_OK);
    for (variant = 0u; variant < 2u; ++variant)
    for (index = 0u; index < 8192u; ++index) {
        vf2_i960_cpu n, r;
        vf2_i960_snapshot_diff diff = {0};
        vf2_status status;
        vf2_i960_cpu_reset(&n, 0u, 0u, 0x22e90u);
        n.registers[1] = 0x5ff780u; n.registers[31] = 0x5ff740u;
        n.registers[16] = (variant ? 0x12340000u : 0u) | index;
        n.registers[17] = 17u;
        n.arithmetic_control = 0x104u; n.compare_result = VF2_I960_COMPARE_LESS;
        CHECK(vf2_i960_cpu_enter_procedure(&n, 0x22e90u, 0x1000u) == VF2_OK);
        n.registers[6] = 0xabcdef01u; n.registers[9] = 0x3f800000u;
        r = n;
        status = vf2_collision_record_call(&a, &n);
        if (status != VF2_OK) {
            CHECK(status == VF2_ERROR_UNSUPPORTED);
            CHECK(n.executed_instructions == 0u && n.procedure_calls == r.procedure_calls && n.procedure_returns == r.procedure_returns);
            CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
            ++rejected;
            continue;
        }
        for (step = 0u; step < 240u && r.ip != 0x22edcu && r.ip != 0x22e98u; ++step)
            CHECK(vf2_i960_step(&r, &b, NULL) == VF2_OK);
        CHECK(r.ip == n.ip && (n.ip == 0x22edcu || n.ip == 0x22e98u));
        CHECK(n.local_frame_depth == 1u && r.local_frame_depth == n.local_frame_depth);
        CHECK(r.executed_instructions == n.executed_instructions);
        CHECK(r.procedure_calls == n.procedure_calls && n.procedure_calls == 2u);
        CHECK(r.procedure_returns == n.procedure_returns && n.procedure_returns == 1u);
        CHECK(r.maximum_local_frame_depth == n.maximum_local_frame_depth);
        CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK);
        if (!diff.equal) fprintf(stderr, "%s offset %zu expected %x actual %x\n", diff.component, diff.first_offset, (unsigned)diff.expected_value, (unsigned)diff.actual_value);
        CHECK(diff.equal);
        if (n.ip == 0x22edcu) ++misses; else ++hits;
    }
    CHECK(hits > 0u && misses > 0u && rejected > 0u);
    printf("%u differential cases (%u hits, %u misses), %u unchanged rejections\n", hits + misses, hits, misses, rejected);
    result = EXIT_SUCCESS;
done:
    vf2_model2a_shutdown(&a); vf2_model2a_shutdown(&b);
    free(rom); free(data);
    return result;
}
