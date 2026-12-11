#include <stdio.h>
#include <stdlib.h>
#include "vf2/recovered/collision_bound.h"
#include "vf2/native_runtime.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d case %u: %s\n", __LINE__, cases, #x); goto done; } } while (0)

static void setup(vf2_i960_cpu *cpu, uint32_t attacker, uint32_t defender)
{
    vf2_i960_cpu_reset(cpu, 0u, 0u, 0x22f28u);
    cpu->registers[1] = 0x5ff780u; cpu->registers[31] = 0x5ff740u;
    (void)vf2_i960_cpu_enter_procedure(cpu, 0x22f28u, 0x1000u);
    cpu->arithmetic_control = 0x104u; cpu->compare_result = VF2_I960_COMPARE_LESS;
    cpu->registers[VF2_I960_G0_REGISTER + 7u] = attacker;
    cpu->registers[VF2_I960_G0_REGISTER + 8u] = defender;
}

static int put8(vf2_model2a *a, vf2_model2a *b, uint32_t address, uint8_t v)
{
    return vf2_model2a_write(a, address, &v, 1u) == VF2_OK &&
           vf2_model2a_write(b, address, &v, 1u) == VF2_OK;
}

static int put16(vf2_model2a *a, vf2_model2a *b, uint32_t address, uint16_t v)
{
    const uint8_t h[2] = {(uint8_t)v, (uint8_t)(v >> 8u)};
    return vf2_model2a_write(a, address, h, 2u) == VF2_OK &&
           vf2_model2a_write(b, address, h, 2u) == VF2_OK;
}

static int put32(vf2_model2a *a, vf2_model2a *b, uint32_t address, uint32_t v)
{
    return vf2_model2a_write_u32(a, address, v) == VF2_OK &&
           vf2_model2a_write_u32(b, address, v) == VF2_OK;
}

int main(int argc, char **argv)
{
    vf2_model2a a = {0}, b = {0};
    uint8_t *rom = NULL;
    size_t rs = 0u;
    unsigned cases = 0u, adjusted = 0u, lowered = 0u, floored = 0u, capped = 0u, rejected = 0u;
    unsigned chained = 0u;
    unsigned side, opt, d8, t1, t0, i, j, k, step;
    int result = EXIT_FAILURE;
    /* Branch-shaping bytes: g8+0x6d8 against 1, type bytes against 4. */
    const uint8_t d8s[] = {0u, 1u, 2u, 0xffu};
    const uint8_t types[] = {3u, 4u, 5u};
    const uint32_t r6s[] = {0u, 1u, 0x7fu, 0x80u, 0x100u, 0x7fffu, 0xffff8000u, 0xffffffffu, 0x40000000u};
    const uint32_t floats[] = {0u, 0x80000000u, 1u, 0x3f000000u, 0xbf800000u, 0x7f7fffffu};
    const uint16_t offsets[] = {0u, 3u, 0xfff0u, 0x7fffu};
    /* {g8+0x6d9, 0x50a16e, 0x50a14e, 0x50a170, 0x50a0b4} */
    const uint16_t bounds[][5] = {
        {0u, 0u, 0u, 0u, 0x7fffu}, {5u, 2u, 3u, 0u, 0x7fffu}, {5u, 2u, 3u, 0x20u, 0x40u},
        {0xffu, 0u, 0xffffu, 0x10u, 0x8000u}, {2u, 2u, 7u, 0xffffu, 0u}, {9u, 1u, 0x100u, 0x80u, 0x90u},
        {3u, 0xfeu, 1u, 0u, 0xffffu}};
    CHECK(argc == 2);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &rs) == VF2_OK);
    CHECK(vf2_model2a_initialize(&a) && vf2_model2a_initialize(&b));
    CHECK(vf2_model2a_attach_main_rom(&a, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&b, rom, rs) == VF2_OK);
    CHECK(put32(&a, &b, 0x50016cu, 0x599000u));
    for (side = 0u; side < 2u; ++side)
    for (opt = 0u; opt < 2u; ++opt)
    for (d8 = 0u; d8 < sizeof(d8s); ++d8)
    for (t1 = 0u; t1 < sizeof(types); ++t1)
    for (t0 = 0u; t0 < sizeof(types); ++t0)
    for (i = 0u; i < sizeof(r6s)/sizeof(r6s[0]); ++i)
    for (j = 0u; j < sizeof(bounds)/sizeof(bounds[0]); ++j)
    for (k = 0u; k < sizeof(offsets)/sizeof(offsets[0]); ++k) {
        vf2_i960_cpu n, r;
        vf2_i960_snapshot_diff diff = {0};
        const uint32_t attacker = side ? 0x512980u : 0x510980u;
        const uint32_t defender = side ? 0x510980u : 0x512980u;
        vf2_status status;
        CHECK(put8(&a, &b, 0x599000u + 0x3351u, (uint8_t)(opt ? 0x40u : 0xbfu)));
        CHECK(put8(&a, &b, defender + 0x6d8u, d8s[d8]));
        CHECK(put8(&a, &b, attacker + 0x1b1u, types[t1]));
        CHECK(put8(&a, &b, attacker + 0x1b0u, types[t0]));
        CHECK(put16(&a, &b, 0x50a0b0u, offsets[k]));
        CHECK(put32(&a, &b, 0x50a0a8u, floats[(i + k) % 6u]));
        CHECK(put8(&a, &b, defender + 0x6d9u, (uint8_t)bounds[j][0]));
        CHECK(put8(&a, &b, 0x50a16eu, (uint8_t)bounds[j][1]));
        CHECK(put16(&a, &b, 0x50a14eu, bounds[j][2]));
        CHECK(put16(&a, &b, 0x50a170u, bounds[j][3]));
        CHECK(put16(&a, &b, 0x50a0b4u, bounds[j][4]));
        setup(&n, attacker, defender);
        n.registers[6] = r6s[i]; n.registers[9] = floats[(i + j) % 6u];
        n.registers[3] = 0xdeadbeefu; n.registers[4] = 0x13579bdfu;
        n.registers[13] = 0x2468ace0u; n.registers[14] = 0x0badf00du;
        r = n;
        status = vf2_collision_bound(&a, &n);
        if (status == VF2_ERROR_UNSUPPORTED) {
            CHECK(n.executed_instructions == 0u);
            CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
            ++rejected;
            continue;
        }
        CHECK(status == VF2_OK);
        for (step = 0u; step < 40u && r.ip != 0x22fbcu; ++step)
            CHECK(vf2_i960_step(&r, &b, NULL) == VF2_OK);
        CHECK(r.ip == 0x22fbcu && n.ip == r.ip && n.local_frame_depth == 1u);
        CHECK(r.executed_instructions == n.executed_instructions);
        CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
        if (n.registers[9] != r6s[i] && n.registers[13] == floats[(i + k) % 6u]) ++adjusted;
        if (bounds[j][0] > bounds[j][1]) ++lowered;
        if (n.registers[6] == n.registers[3] && n.compare_result != VF2_I960_COMPARE_GREATER) ++floored;
        if (n.compare_result == VF2_I960_COMPARE_GREATER) ++capped;
        ++cases;
    }
    /* Through the native dispatcher: record miss 0x22edc -> 0x22f28 -> 0x22fbc. */
    for (side = 0u; side < 2u; ++side)
    for (j = 0u; j < sizeof(bounds)/sizeof(bounds[0]); ++j)
    for (k = 0u; k < 4u; ++k) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_native_runtime_step_report report = {0};
        vf2_i960_snapshot_diff diff = {0};
        const uint32_t attacker = side ? 0x512980u : 0x510980u;
        const uint32_t defender = side ? 0x510980u : 0x512980u;
        const uint32_t table = 0x50a800u + side * 0x1fe0u;
        CHECK(put8(&a, &b, 0x599000u + 0x3351u, (uint8_t)((k & 1u) ? 0x40u : 0u)));
        CHECK(put8(&a, &b, defender + 0x6d8u, 0u));
        CHECK(put8(&a, &b, attacker + 0x1b1u, 4u));
        CHECK(put8(&a, &b, attacker + 0x1b0u, (uint8_t)((k & 2u) ? 4u : 3u)));
        CHECK(put32(&a, &b, defender + 0x1a4u, (k & 2u) << 3u));
        CHECK(put16(&a, &b, table + 0x18u + ((k & 2u) ? 4u : 0u), (uint16_t)(0x30u + k)));
        CHECK(put32(&a, &b, table + 8u + ((k & 2u) ? 8u : 0u), 0x3f400000u));
        CHECK(put8(&a, &b, defender + 0x6d9u, (uint8_t)bounds[j][0]));
        CHECK(put8(&a, &b, 0x50a16eu, (uint8_t)bounds[j][1]));
        CHECK(put16(&a, &b, 0x50a14eu, bounds[j][2]));
        CHECK(put16(&a, &b, 0x50a170u, bounds[j][3]));
        CHECK(put16(&a, &b, 0x50a0b4u, bounds[j][4]));
        setup(&n, attacker, defender);
        n.ip = 0x22edcu;
        n.registers[7] = table; n.registers[8] = 2u; n.registers[9] = 0x3f800000u;
        n.registers[VF2_I960_G0_REGISTER] = 0u;
        r = n;
        CHECK(vf2_native_runtime_step(&a, &n, &state, &report) == VF2_OK && n.ip == 0x22f28u);
        CHECK(vf2_native_runtime_step(&a, &n, &state, &report) == VF2_OK && n.ip == 0x22fbcu);
        CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_STATE_BLOCK && report.entry_address == 0x22f28u);
        CHECK(state.blocks_executed == 2u && state.recovered_instruction_count == n.executed_instructions);
        for (step = 0u; step < 48u && r.ip != 0x22fbcu; ++step)
            CHECK(vf2_i960_step(&r, &b, NULL) == VF2_OK);
        CHECK(r.ip == 0x22fbcu && r.executed_instructions == n.executed_instructions);
        CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
        ++chained; ++cases;
    }
    /* Unmeasured shadow base and non-fighter roles stay with the original. */
    for (i = 0u; i < 3u; ++i) {
        vf2_i960_cpu n, r;
        vf2_i960_snapshot_diff diff = {0};
        CHECK(put32(&a, &b, 0x50016cu, i == 0u ? 0x598000u : 0x599000u));
        setup(&n, i == 1u ? 0x510000u : 0x510980u, i == 2u ? 0x510980u : 0x512980u);
        r = n;
        CHECK(vf2_collision_bound(&a, &n) == VF2_ERROR_UNSUPPORTED);
        CHECK(n.executed_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
        ++rejected;
    }
    CHECK(chained == 56u && cases > 0u && adjusted > 0u && lowered > 0u && capped > 0u);
    printf("%u differential cases (%u adjusted, %u lowered, %u capped, %u via dispatcher), %u unchanged rejections\n",
           cases, adjusted, lowered, capped, chained, rejected);
    (void)floored;
    result = EXIT_SUCCESS;
done:
    vf2_model2a_shutdown(&a); vf2_model2a_shutdown(&b);
    free(rom);
    return result;
}
