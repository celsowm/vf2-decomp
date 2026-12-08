#include <stdio.h>
#include <stdlib.h>
#include "vf2/recovered/collision_table_leaf.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"
#include "vf2/native_runtime.h"
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d case %u: %s\n", __LINE__, cases, #x); goto done; } } while (0)
static vf2_status half(vf2_model2a *m, uint32_t addr, uint16_t v)
{
    uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8u)};
    return vf2_model2a_write(m, addr, b, sizeof(b));
}
int main(int argc, char **argv)
{
    vf2_model2a a = {0}, b = {0};
    uint8_t *rom = NULL, *data = NULL;
    size_t rs = 0, ds = 0;
    unsigned cases = 0, side, arg, mask, opt, sel, i, step, nested, marker_index, early_returns = 0u;
    int result = EXIT_FAILURE;
    const uint16_t selectors[] = {0u, 4u, 0x8004u, 0xffffu};
    const uint8_t markers[] = {0u, 1u, 255u};
    const uint16_t special_selectors[] = {0u, 4u, 5u, 29u, 0x8000u, 0x8004u, 0x8005u, 0x801du};
    CHECK(argc == 2);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &rs) == VF2_OK);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAIN_DATA, &data, &ds) == VF2_OK);
    CHECK(vf2_model2a_initialize(&a) && vf2_model2a_initialize(&b));
    CHECK(vf2_model2a_attach_main_rom(&a, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&b, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&a, data, ds) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&b, data, ds) == VF2_OK);
    for (nested = 0; nested < 2; ++nested)
    for (side = 0; side < 2; ++side)
    for (arg = 0; arg < 5; ++arg)
    for (mask = 0; mask < 16; ++mask)
    for (opt = 0; opt < 4u; ++opt)
    for (marker_index = 0; marker_index < (nested && opt != 0u ? 3u : 1u); ++marker_index)
    for (sel = 0; sel < (nested ? (opt == 0u ? 60u : 8u) : 4u); ++sel) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_native_runtime_step_report report = {0};
        vf2_i960_snapshot_diff d = {0};
        vf2_model2a *machines[] = {&a, &b};
        const uint32_t first = side ? 0x512980u : 0x510980u;
        const uint32_t second = side ? 0x510980u : 0x512980u;
        const uint32_t flags = (nested ? 0u : 0x02000000u) | ((mask & 1u) << 3u) | ((mask & 2u) << 20u);
        const uint8_t option = opt == 0u ? 0u : 0x40u;
        for (i = 0; i < 2; ++i) {
            vf2_model2a *m = machines[i];
            CHECK(vf2_model2a_write_u32(m, second + 0x1a4u, flags) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, 0x50016cu, 0x599000u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, 0x500828u, opt == 1u ? 0u : 0x515b00u) == VF2_OK);
            CHECK(vf2_model2a_write(m, 0x59c351u, &option, 1u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, first, (mask & 4u) << 4u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, second, 0u) == VF2_OK);
            CHECK(half(m, first + 0x828u, (nested ? (opt == 0u ? (uint16_t)((sel % 30u) | ((sel / 30u) << 15u)) : special_selectors[sel]) : selectors[sel])) == VF2_OK);
            CHECK(half(m, first + 0x82au, (mask & 8u) != 0u ? 0x4000u : 0u) == VF2_OK);
            CHECK(half(m, first + 0x26u, 0u) == VF2_OK);
            CHECK(half(m, second + 0x5b4u, 0u) == VF2_OK);
            CHECK(vf2_model2a_write(m, first + 0x85fu, &markers[marker_index], 1u) == VF2_OK);
            CHECK(half(m, second + 0x6dau, opt == 3u ? 1u : 0u) == VF2_OK);
        }
        vf2_i960_cpu_reset(&n, 0u, 0u, 0x230d4u);
        n.registers[1] = 0x5ff780u; n.registers[31] = 0x5ff740u;
        n.registers[23] = first; n.registers[24] = second;
        n.registers[29] = 0x515b00u; n.registers[16] = arg;
        n.arithmetic_control = 0x104u; n.compare_result = VF2_I960_COMPARE_LESS;
        CHECK(vf2_i960_cpu_enter_procedure(&n, 0x230d4u, 0x1000u) == VF2_OK);
        r = n;
        CHECK(vf2_native_runtime_initialize(&state, 4u) == VF2_OK);
        CHECK(vf2_native_runtime_step(&a, &n, &state, &report) == VF2_OK);
        CHECK(state.blocks_executed == 1u && state.task_bodies_executed == 0u);
        CHECK(state.recovered_instruction_count == n.executed_instructions);

        CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_STATE_LEAF && report.exit_address == 0x1000u);
        for (step = 0; step < 80 && r.ip != 0x1000u; ++step)
            CHECK(vf2_i960_step(&r, &b, NULL) == VF2_OK);
        CHECK(r.ip == 0x1000u && n.ip == 0x1000u);
        if (r.executed_instructions != n.executed_instructions)
            fprintf(stderr, "count ref=%llu native=%llu mask=%u opt=%u sel=%u\n", (unsigned long long)r.executed_instructions, (unsigned long long)n.executed_instructions, mask, opt, sel);
        CHECK(r.executed_instructions == n.executed_instructions);
        CHECK(r.procedure_calls == n.procedure_calls && r.procedure_returns == n.procedure_returns);
        CHECK(state.recovered_procedure_calls == r.procedure_calls - 1u);
        CHECK(state.recovered_procedure_returns == r.procedure_returns);
        if (nested && r.procedure_calls == 1u) {
            CHECK(opt != 0u && markers[marker_index] == 1u && arg == 2u && n.registers[16] == 0x59u);
            ++early_returns;
        }
        CHECK(r.maximum_local_frame_depth == n.maximum_local_frame_depth);
        CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &d) == VF2_OK);
        if (!d.equal) fprintf(stderr, "%s offset %zu exp %x act %x\n", d.component, d.first_offset, (unsigned)d.expected_value, (unsigned)d.actual_value);
        CHECK(d.equal);
        ++cases;
    }
    /* Unsupported argument, flags and shadow must leave the entry intact. */
    for (i = 0u; i < 5u; ++i) {
        vf2_i960_cpu n, r;
        vf2_i960_snapshot_diff d = {0};
        uint32_t flags = i >= 3u ? 0u : i == 1u ? 0x04000000u : 0x02000000u;
        uint8_t option = i == 3u ? 0x40u : 0u;
        uint16_t selector = i == 4u ? 30u : i == 3u ? 255u : 0u;
        uint32_t shadow = i == 2u ? 0u : 0x599000u;
        CHECK(vf2_model2a_write_u32(&a, 0x512980u + 0x1a4u, flags) == VF2_OK);
        CHECK(vf2_model2a_write_u32(&b, 0x512980u + 0x1a4u, flags) == VF2_OK);
        CHECK(vf2_model2a_write_u32(&a, 0x50016cu, shadow) == VF2_OK);
        CHECK(vf2_model2a_write_u32(&b, 0x50016cu, shadow) == VF2_OK);
        CHECK(vf2_model2a_write(&a, 0x59c351u, &option, 1u) == VF2_OK);
        CHECK(vf2_model2a_write(&b, 0x59c351u, &option, 1u) == VF2_OK);
        CHECK(half(&a, 0x510980u + 0x828u, selector) == VF2_OK);
        CHECK(half(&b, 0x510980u + 0x828u, selector) == VF2_OK);
        vf2_i960_cpu_reset(&n, 0u, 0u, 0x230d4u);
        n.registers[1] = 0x5ff780u; n.registers[31] = 0x5ff740u;
        n.registers[23] = 0x510980u; n.registers[24] = 0x512980u;
        n.registers[16] = i == 0u ? 6u : 0u;
        CHECK(vf2_i960_cpu_enter_procedure(&n, 0x230d4u, 0x1000u) == VF2_OK);
        r = n;
        CHECK(vf2_collision_fixed_table(&a, &n) == VF2_ERROR_UNSUPPORTED);
        CHECK(n.executed_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &d) == VF2_OK && d.equal);
    }
    CHECK(early_returns > 0u);
    printf("%u cases passed, %u early returns\n", cases, early_returns);
    result = EXIT_SUCCESS;
done:
    vf2_model2a_shutdown(&a); vf2_model2a_shutdown(&b);
    free(rom); free(data);
    return result;
}
