#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vf2/native_runtime.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"

#define LINK UINT32_C(0x1000)
#define TALLY UINT32_C(0x18ac8)
#define DAMAGE UINT32_C(0x18a54)
static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static void setup(vf2_i960_cpu *cpu, uint32_t entry, uint32_t amount, uint32_t defender, uint32_t attacker)
{
    vf2_i960_cpu_reset(cpu, 0u, 0u, entry);
    cpu->registers[1] = 0x5ff780u;
    cpu->registers[31] = 0x5ff740u;
    cpu->registers[16] = amount;
    cpu->registers[23] = defender;
    cpu->registers[24] = attacker;
    cpu->compare_result = VF2_I960_COMPARE_LESS;
    cpu->arithmetic_control = 0x104u;
    CHECK(vf2_i960_cpu_enter_procedure(cpu, entry, LINK) == VF2_OK);
}

static void seed(vf2_model2a *m, uint8_t tally, uint16_t hp, uint32_t defender, uint32_t attacker)
{
    uint8_t h[2] = {(uint8_t)hp, (uint8_t)(hp >> 8u)};
    CHECK(vf2_model2a_write_u32(m, 0x50016cu, 0x599000u) == VF2_OK);
    CHECK(vf2_model2a_write(m, 0x59c001u, &tally, 1u) == VF2_OK);
    CHECK(vf2_model2a_write(m, 0x1d03001u, &tally, 1u) == VF2_OK);
    CHECK(vf2_model2a_write(m, defender + 0x1acu, h, 2u) == VF2_OK);
    CHECK(vf2_model2a_write_u32(m, defender, 0x12340005u) == VF2_OK);
    CHECK(vf2_model2a_write_u32(m, attacker + 0x1e20u, 0xabcdffffu) == VF2_OK);
}

static void run_case(vf2_model2a *a, vf2_model2a *b, int has_rom, uint32_t entry,
                     uint32_t defender, uint32_t attacker, uint32_t amount,
                     uint8_t tally, uint16_t hp, uint8_t fighter_type)
{
    vf2_i960_cpu n, r;
    vf2_native_runtime_state state = {0};
    vf2_native_runtime_step_report report = {0};
    uint8_t actual, bytes[2];
    uint32_t word;
    const int32_t signed_hp = (int32_t)hp - (hp >= 0x8000u ? 65536 : 0);
    const int32_t remaining = entry == DAMAGE ? signed_hp - (int32_t)amount : 0;
    const unsigned count = entry == TALLY ? 15u : (remaining <= 0 ? 28u : 24u) + (amount > 40u ? 5u : 0u);
    const unsigned calls = entry == TALLY ? 0u : 1u;
    const uint8_t next = (uint8_t)((tally & 0xf0u) + ((amount / 10u) * 16u) +
                                  ((tally + amount % 10u) & 15u));
    unsigned i;
    seed(a, tally, hp, defender, attacker);
    seed(b, tally, hp, defender, attacker);
    CHECK(vf2_model2a_write(a, defender + 0x1b1u, &fighter_type, 1u) == VF2_OK);
    CHECK(vf2_model2a_write(b, defender + 0x1b1u, &fighter_type, 1u) == VF2_OK);
    setup(&n, entry, amount, defender, attacker);
    r = n;
    CHECK(vf2_native_runtime_initialize(&state, 4u) == VF2_OK);
    CHECK(vf2_native_runtime_step(a, &n, &state, &report) == VF2_OK);
    CHECK(n.ip == LINK && n.executed_instructions == count && n.local_frame_depth == 0u);
    CHECK(n.procedure_calls == calls + 1u && n.procedure_returns == calls + 1u);
    CHECK(n.maximum_local_frame_depth == calls + 1u);
    CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
    CHECK(state.blocks_executed == 1u && state.task_bodies_executed == 0u);
    CHECK(state.recovered_instruction_count == count && state.recovered_procedure_calls == calls && state.recovered_procedure_returns == calls + 1u);
    CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_STATE_LEAF && report.recovered_instruction_count == count && report.recovered_procedure_calls == calls && report.recovered_procedure_returns == calls + 1u);
    CHECK(vf2_model2a_read(a, 0x59c001u, &actual, 1u) == VF2_OK && actual == next);
    CHECK(vf2_model2a_read(a, 0x1d03001u, &actual, 1u) == VF2_OK && actual == next);
    if (entry == DAMAGE) {
        CHECK(vf2_model2a_read(a, defender + 0x1acu, bytes, 2u) == VF2_OK);
        CHECK(((uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u)) == (remaining <= 0 ? 0u : (uint32_t)remaining));
        CHECK(vf2_model2a_read_u32(a, defender, &word) == VF2_OK && word == (remaining <= 0 ? 0x12340025u : 0x12340005u));
        CHECK(vf2_model2a_read_u32(a, attacker + 0x1e20u, &word) == VF2_OK && word == (0xabcd0000u | amount));
    }
    if (has_rom) {
        vf2_i960_snapshot_diff diff = {0};
        for (i = 0u; i < count; ++i) CHECK(vf2_i960_step(&r, b, NULL) == VF2_OK);
        CHECK(r.ip == LINK && r.executed_instructions == n.executed_instructions);
        CHECK(r.procedure_calls == n.procedure_calls && r.procedure_returns == n.procedure_returns && r.maximum_local_frame_depth == n.maximum_local_frame_depth);
        CHECK(vf2_i960_compare_live_state(&r, b, &n, a, &diff) == VF2_OK);
        if (!diff.equal) fprintf(stderr, "entry=%x damage=%u hp=%u diff=%s offset=%zu expected=%x actual=%x\n", (unsigned)entry, (unsigned)amount, (unsigned)hp, diff.component, diff.first_offset, (unsigned)diff.expected_value, (unsigned)diff.actual_value);
        CHECK(diff.equal);
    }
}

static void collision_case(vf2_model2a *a, vf2_model2a *b, int has_rom,
                           uint32_t defender, uint32_t attacker, uint32_t amount,
                           uint16_t hp, uint16_t gate, uint32_t entry,
                           uint32_t mode, uint8_t fighter_type)
{
    vf2_i960_cpu n, r;
    vf2_native_runtime_state state = {0};
    vf2_native_runtime_step_report report = {0};
    uint8_t g[2] = {(uint8_t)gate, (uint8_t)(gate >> 8u)}, h[2];
    unsigned i;
    const int enabled = gate != 0u && gate < 0x8000u;
    const int32_t signed_hp = (int32_t)hp - (hp >= 0x8000u ? 65536 : 0);
    const uint32_t remaining = enabled ? (signed_hp > (int32_t)amount ? (uint32_t)signed_hp - amount : 0u) : hp;
    const uint32_t scaled = ((amount >> 1u) - 7u) * 2u;
    const uint16_t expected_halfword = (uint16_t)((mode & 0x100000u) != 0u ? scaled << 1u : scaled);
    const unsigned count = (enabled ? 12u + (remaining == 0u ? 28u : 24u) + (amount > 40u ? 5u : 0u) : 4u) +
        (entry == 0x22dacu ? ((mode & 0x100000u) != 0u ? 9u : 8u) : 0u);
    seed(a, 0x12u, hp, defender, attacker);
    seed(b, 0x12u, hp, defender, attacker);
    CHECK(vf2_model2a_write(a, 0x500028u, g, 2u) == VF2_OK);
    CHECK(vf2_model2a_write(b, 0x500028u, g, 2u) == VF2_OK);
    CHECK(vf2_model2a_write_u32(a, 0x500068u, mode) == VF2_OK);
    CHECK(vf2_model2a_write_u32(b, 0x500068u, mode) == VF2_OK);
    CHECK(vf2_model2a_write(a, defender + 0x1b1u, &fighter_type, 1u) == VF2_OK);
    CHECK(vf2_model2a_write(b, defender + 0x1b1u, &fighter_type, 1u) == VF2_OK);
    CHECK(vf2_model2a_write_u32(a, defender + 0x5dcu, 0xdeadbeefu) == VF2_OK);
    CHECK(vf2_model2a_write_u32(b, defender + 0x5dcu, 0xdeadbeefu) == VF2_OK);
    setup(&n, entry, 0x1234u, attacker, defender);
    n.registers[11] = amount;
    r = n;
    CHECK(vf2_native_runtime_step(a, &n, &state, &report) == VF2_OK);
    CHECK(n.ip == LINK && n.executed_instructions == count);
    CHECK(n.registers[23] == attacker && n.registers[24] == defender);
    CHECK(n.registers[16] == (enabled ? amount : 0x1234u));
    CHECK(state.recovered_procedure_calls == (enabled ? 2u : 0u));
    CHECK(state.recovered_procedure_returns == (enabled ? 3u : 1u));
    CHECK(state.recovered_instruction_count == count);
    CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
    CHECK(vf2_model2a_read(a, defender + 0x1acu, h, 2u) == VF2_OK);
    CHECK(((uint32_t)h[0] | ((uint32_t)h[1] << 8u)) == remaining);
    {
        uint32_t word;
        CHECK(vf2_model2a_read_u32(a, defender + 0x5dcu, &word) == VF2_OK);
        CHECK(word == (entry == 0x22dacu ? ((uint32_t)expected_halfword << 16u) | 0xbeefu : 0xdeadbeefu));
    }
    if (has_rom) {
        vf2_i960_snapshot_diff diff = {0};
        for (i = 0u; i < count; ++i) CHECK(vf2_i960_step(&r, b, NULL) == VF2_OK);
        CHECK(r.ip == LINK && r.executed_instructions == count);
        CHECK(vf2_i960_compare_live_state(&r, b, &n, a, &diff) == VF2_OK);
        if (!diff.equal) fprintf(stderr, "collision gate=%x diff=%s offset=%zu refip=%x r14=%x refcount=%llu ncount=%llu\n", (unsigned)gate, diff.component, diff.first_offset, (unsigned)r.ip, (unsigned)r.registers[14], (unsigned long long)r.executed_instructions, (unsigned long long)n.executed_instructions);
        CHECK(diff.equal);
    }
}

/* Exercise the caller and its child through the full native dispatcher. */
static void command_collision_cases(vf2_model2a *a, vf2_model2a *b)
{
    const uint32_t amounts[] = {0u, 14u, 40u, 41u, 65535u};
    const uint16_t gates[] = {0u, 1u, 32768u};
    unsigned join, side, path, variant, mode, gate, amount, hp, i, step, cases = 0u;
    for (join = 0; join < 2; ++join)
    for (side = 0; side < 2; ++side)
    for (path = 0; path < 3; ++path)
    for (variant = 0; variant < 2; ++variant)
    for (mode = 0; mode < 2; ++mode)
    for (gate = 0; gate < 3; ++gate)
    for (amount = 0; amount < 5; ++amount)
    for (hp = 0; hp < 2; ++hp) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_native_runtime_step_report report = {0};
        vf2_i960_snapshot_diff diff = {0};
        vf2_model2a *machines[] = {a, b};
        const uint32_t first = side ? 0x512980u : 0x510980u;
        const uint32_t second = side ? 0x510980u : 0x512980u;
        const uint32_t flags = (path == 0u ? 0x04000000u : path == 1u ? 0x02000000u : 0u) | ((join | variant) << 11u);
        const uint8_t g[] = {(uint8_t)gates[gate], (uint8_t)(gates[gate] >> 8u)};
        const uint8_t selector = (uint8_t)(variant ? 29u : 0u), option = 0u, type = 0u;
        for (i = 0; i < 2; ++i) {
            vf2_model2a *m = machines[i];
            seed(m, 0x12u, hp ? 100u : 0u, second, first);
            CHECK(vf2_model2a_write_u32(m, first + 0x1a4u, 0x400000u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, second + 0x1a4u, flags) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, first + 0x828u, (variant ? 0x40000000u : 0u) | selector) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, second + 0x142u, mode << 15u) == VF2_OK);
            CHECK(vf2_model2a_write(m, 0x59c351u, &option, 1u) == VF2_OK);
            CHECK(vf2_model2a_write(m, second + 0x1b1u, &type, 1u) == VF2_OK);
            CHECK(vf2_model2a_write(m, 0x500028u, g, 2u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, 0x500068u, mode << 20u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, second + 0x198u, 0xdeadbeefu) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, second + 0x5dcu, 0x12345678u) == VF2_OK);
        }
        setup(&n, join ? 0x22e24u : 0x22d8cu, 0x1234u, first, second);
        n.registers[11] = amounts[amount];
        r = n;
        CHECK(vf2_native_runtime_step(a, &n, &state, &report) == VF2_OK);
        for (step = 0; step < 120 && r.ip != LINK; ++step) {
            vf2_status status = vf2_i960_step(&r, b, NULL);
            CHECK(status == VF2_OK);
            if (status != VF2_OK) break;
        }
        CHECK(r.ip == LINK && n.ip == LINK);
        CHECK(r.executed_instructions == n.executed_instructions);
        CHECK(r.procedure_calls == n.procedure_calls && r.procedure_returns == n.procedure_returns);
        CHECK(r.maximum_local_frame_depth == n.maximum_local_frame_depth);
        CHECK(state.blocks_executed == 1u && state.recovered_instruction_count == n.executed_instructions);
        CHECK(state.recovered_procedure_calls == r.procedure_calls - 1u && state.recovered_procedure_returns == r.procedure_returns);
        CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_STATE_LEAF && report.entry_address == (join ? 0x22e24u : 0x22d8cu) && report.exit_address == LINK);
        CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, b, &n, a, &diff) == VF2_OK);
        if (!diff.equal) fprintf(stderr, "caller path=%u case=%u diff=%s offset=%zu expected=%x actual=%x\n", path, cases, diff.component, diff.first_offset, (unsigned)diff.expected_value, (unsigned)diff.actual_value);
        CHECK(diff.equal);
        ++cases;
        if (failures) return;
    }
    printf("command collision caller: %u cases passed\n", cases);
    /* No state mutation on an unadmitted branch, child or damage continuation. */
    for (i = 0; i < 3; ++i) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_i960_snapshot_diff diff = {0};
        const uint8_t selector = 30u, g[] = {1u, 0u};
        CHECK(vf2_model2a_write_u32(a, 0x510980u + 0x1a4u, i == 0u ? 0u : 0x400000u) == VF2_OK);
        CHECK(vf2_model2a_write_u32(b, 0x510980u + 0x1a4u, i == 0u ? 0u : 0x400000u) == VF2_OK);
        CHECK(vf2_model2a_write_u32(a, 0x512980u + 0x1a4u, 0u) == VF2_OK);
        CHECK(vf2_model2a_write_u32(b, 0x512980u + 0x1a4u, 0u) == VF2_OK);
        CHECK(vf2_model2a_write(a, 0x510980u + 0x828u, &selector, 1u) == VF2_OK);
        CHECK(vf2_model2a_write(b, 0x510980u + 0x828u, &selector, 1u) == VF2_OK);
        CHECK(vf2_model2a_write(a, 0x500028u, g, 2u) == VF2_OK);
        CHECK(vf2_model2a_write(b, 0x500028u, g, 2u) == VF2_OK);
        setup(&n, 0x22d8cu, 0u, 0x510980u, 0x512980u);
        n.registers[11] = i == 2u ? 65536u : 14u;
        r = n;
        CHECK(vf2_native_runtime_step(a, &n, &state, NULL) == VF2_ERROR_UNSUPPORTED);
        CHECK(n.executed_instructions == 0u && n.procedure_calls == r.procedure_calls);
        CHECK(state.blocks_executed == 0u && state.recovered_instruction_count == 0u);
        CHECK(vf2_i960_compare_live_state(&r, b, &n, a, &diff) == VF2_OK && diff.equal);
    }
}

static void collision_exit_cases(vf2_model2a *a, vf2_model2a *b)
{
    const uint32_t values[] = {0u, 1u, 2u, 0x7fffffffu, 0x80000000u,
                               0xfffffffeu, 0xffffffffu, 0x12345678u};
    unsigned side, v, cc, step, cases = 0u;
    for (side = 0; side < 2; ++side)
    for (v = 0; v < sizeof(values)/sizeof(values[0]); ++v)
    for (cc = 0; cc < 8; ++cc) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_native_runtime_step_report report = {0};
        vf2_i960_snapshot_diff diff = {0};
        uint32_t actual, base = side ? 0x512980u : 0x510980u;
        CHECK(vf2_model2a_write_u32(a, base + 0x1234u, values[v]) == VF2_OK);
        CHECK(vf2_model2a_write_u32(b, base + 0x1234u, values[v]) == VF2_OK);
        setup(&n, 0x230a0u, 0x1234u, base, side ? 0x510980u : 0x512980u);
        n.arithmetic_control = 0x100u | cc;
        r = n;
        CHECK(vf2_native_runtime_step(a, &n, &state, &report) == VF2_OK);
        for (step = 0; step < 4; ++step) CHECK(vf2_i960_step(&r, b, NULL) == VF2_OK);
        CHECK(r.ip == LINK && n.ip == LINK && n.executed_instructions == 4u);
        CHECK(state.blocks_executed == 1u && state.recovered_instruction_count == 4u);
        CHECK(state.recovered_procedure_calls == 0u && state.recovered_procedure_returns == 1u);
        CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_STATE_LEAF && report.entry_address == 0x230a0u && report.exit_address == LINK);
        CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(vf2_model2a_read_u32(a, base + 0x1234u, &actual) == VF2_OK && actual == values[v] - 1u);
        CHECK(vf2_i960_compare_live_state(&r, b, &n, a, &diff) == VF2_OK && diff.equal);
        ++cases;
    }
    printf("collision counter exit: %u cases passed\n", cases);
}

static void collision_join_rejections(vf2_model2a *a, vf2_model2a *b)
{
    unsigned i;
    for (i = 0; i < 5; ++i) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_i960_snapshot_diff diff = {0};
        const uint32_t first = i == 0u ? 0u : 0x400000u;
        const uint32_t second = i == 1u ? 0x810u : i == 2u ? 0u : 0x800u;
        const uint8_t selector = i == 3u ? 30u : 0u;
        const uint8_t gate[] = {1u, 0u};
        CHECK(vf2_model2a_write_u32(a, 0x510980u + 0x1a4u, first) == VF2_OK);
        CHECK(vf2_model2a_write_u32(b, 0x510980u + 0x1a4u, first) == VF2_OK);
        CHECK(vf2_model2a_write_u32(a, 0x512980u + 0x1a4u, second) == VF2_OK);
        CHECK(vf2_model2a_write_u32(b, 0x512980u + 0x1a4u, second) == VF2_OK);
        CHECK(vf2_model2a_write(a, 0x510980u + 0x828u, &selector, 1u) == VF2_OK);
        CHECK(vf2_model2a_write(b, 0x510980u + 0x828u, &selector, 1u) == VF2_OK);
        CHECK(vf2_model2a_write(a, 0x500028u, gate, 2u) == VF2_OK);
        CHECK(vf2_model2a_write(b, 0x500028u, gate, 2u) == VF2_OK);
        setup(&n, 0x22e24u, 0u, 0x510980u, 0x512980u);
        n.registers[11] = i == 4u ? 65536u : 14u;
        r = n;
        CHECK(vf2_native_runtime_step(a, &n, &state, NULL) == VF2_ERROR_UNSUPPORTED);
        CHECK(n.executed_instructions == 0u && state.blocks_executed == 0u);
        CHECK(state.recovered_instruction_count == 0u && state.recovered_procedure_calls == 0u && state.recovered_procedure_returns == 0u);
        CHECK(vf2_i960_compare_live_state(&r, b, &n, a, &diff) == VF2_OK && diff.equal);
    }
}

/* Stop before the next unrecovered call; the outer frame must remain live. */
static void collision_argument4_cases(vf2_model2a *a, vf2_model2a *b)
{
    const uint32_t amounts[] = {0u, 14u, 41u, 65535u, 0xffffffffu};
    const uint32_t floats[] = {0x3f000000u, 0x3f400000u, 0x3f800000u};
    unsigned side, path, bit, f, mode, amount, variant, i, step, cases = 0u;
    for (side = 0; side < 2; ++side)
    for (path = 0; path < 3; ++path)
    for (bit = 0; bit < 2; ++bit)
    for (f = 0; f < 3; ++f)
    for (mode = 0; mode < 2; ++mode)
    for (amount = 0; amount < 5; ++amount)
    for (variant = 0; variant < 2; ++variant) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_native_runtime_step_report report = {0};
        vf2_i960_snapshot_diff diff = {0};
        vf2_model2a *machines[] = {a, b};
        const uint32_t first = side ? 0x512980u : 0x510980u;
        const uint32_t second = side ? 0x510980u : 0x512980u;
        const uint32_t flags = (path == 0u ? 0x04000000u : path == 1u ? 0x02000000u : 0u) | (bit << 4u);
        const uint8_t option = 0u;
        for (i = 0; i < 2; ++i) {
            vf2_model2a *m = machines[i];
            CHECK(vf2_model2a_write_u32(m, 0x50016cu, 0x599000u) == VF2_OK);
            CHECK(vf2_model2a_write(m, 0x59c351u, &option, 1u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, second + 0x1a4u, flags) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, first + 0x828u, variant ? 0x4000001du : 0u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, second + 0x142u, variant << 15u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, second + 0x1f8u, floats[f]) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, 0x500068u, mode << 20u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, second + 0x198u, 0xdeadbeefu) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, second + 0x5dcu, 0x12345678u) == VF2_OK);
            CHECK(vf2_model2a_write_u32(m, second + 0x700u, variant ? 0xffffffffu : 0x12345670u) == VF2_OK);
        }
        setup(&n, 0x22e38u, 0x1234u, first, second);
        n.registers[11] = amounts[amount];
        r = n;
        CHECK(vf2_native_runtime_step(a, &n, &state, &report) == VF2_OK);
        for (step = 0; step < 120 && r.ip != 0x22e90u; ++step) {
            vf2_status status = vf2_i960_step(&r, b, NULL);
            CHECK(status == VF2_OK);
            if (status != VF2_OK) break;
        }
        CHECK(r.ip == 0x22e90u && n.ip == r.ip && n.local_frame_depth == 1u);
        if (r.executed_instructions != n.executed_instructions) fprintf(stderr, "arg4 count ref=%llu native=%llu\n", (unsigned long long)r.executed_instructions, (unsigned long long)n.executed_instructions);
        CHECK(r.executed_instructions == n.executed_instructions);
        CHECK(r.procedure_calls == n.procedure_calls && r.procedure_returns == n.procedure_returns);
        CHECK(r.maximum_local_frame_depth == n.maximum_local_frame_depth);
        CHECK(state.blocks_executed == 1u && state.recovered_instruction_count == n.executed_instructions);
        CHECK(state.recovered_procedure_calls == r.procedure_calls - 1u && state.recovered_procedure_returns == r.procedure_returns);
        CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_STATE_BLOCK && report.entry_address == 0x22e38u && report.exit_address == 0x22e90u);
        CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, b, &n, a, &diff) == VF2_OK);
        if (!diff.equal) fprintf(stderr, "arg4 case=%u diff=%s offset=%zu expected=%x actual=%x\n", cases, diff.component, diff.first_offset, (unsigned)diff.expected_value, (unsigned)diff.actual_value);
        CHECK(diff.equal);
        ++cases;
        if (failures) return;
    }
    printf("collision argument-four prefix: %u cases passed\n", cases);
    /* A rejected table or second adjustment must not commit staged state. */
    for (i = 0; i < 2; ++i) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_i960_snapshot_diff diff = {0};
        uint32_t flags = i ? 0x04000010u : 0u;
        CHECK(vf2_model2a_write_u32(a, 0x512980u + 0x1a4u, flags) == VF2_OK);
        CHECK(vf2_model2a_write_u32(b, 0x512980u + 0x1a4u, flags) == VF2_OK);
        CHECK(vf2_model2a_write_u32(a, 0x510980u + 0x828u, 30u) == VF2_OK);
        CHECK(vf2_model2a_write_u32(b, 0x510980u + 0x828u, 30u) == VF2_OK);
        CHECK(vf2_model2a_write_u32(a, 0x512980u + 0x1f8u, 0x7fc00000u) == VF2_OK);
        CHECK(vf2_model2a_write_u32(b, 0x512980u + 0x1f8u, 0x7fc00000u) == VF2_OK);
        setup(&n, 0x22e38u, 0x1234u, 0x510980u, 0x512980u);
        r = n;
        CHECK(vf2_native_runtime_step(a, &n, &state, NULL) == VF2_ERROR_UNSUPPORTED);
        CHECK(n.executed_instructions == 0u && n.procedure_calls == r.procedure_calls && n.procedure_returns == r.procedure_returns);
        CHECK(state.blocks_executed == 0u && state.recovered_instruction_count == 0u);
        CHECK(vf2_i960_compare_live_state(&r, b, &n, a, &diff) == VF2_OK && diff.equal);
    }
}

int main(int argc, char **argv)
{
    vf2_model2a a = {0}, b = {0};
    uint8_t *rom = NULL, *data = NULL;
    size_t size = 0u, data_size = 0u;
    const uint32_t amounts[] = {0u, 1u, 9u, 10u, 15u, 39u, 40u, 41u, 255u, 65535u, 0xffffffffu};
    const uint16_t hps[] = {0u, 1u, 9u, 10u, 39u, 40u, 41u, 100u, 32767u, 32768u, 65535u};
    unsigned i, j, k;
    if (argc > 2) return EXIT_FAILURE;
    if (argc == 2 && vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &size) != VF2_OK) return EXIT_FAILURE;
    if (!vf2_model2a_initialize(&a) || !vf2_model2a_initialize(&b)) { ++failures; goto done; }
    if (rom != NULL) {
        CHECK(vf2_model2a_attach_main_rom(&a, rom, size) == VF2_OK);
        CHECK(vf2_model2a_attach_main_rom(&b, rom, size) == VF2_OK);
    }
    for (i = 0u; i < 256u; ++i)
        for (j = 0u; j < sizeof(amounts)/sizeof(amounts[0]); ++j)
            run_case(&a, &b, rom != NULL, TALLY, 0x510980u, 0x512980u, amounts[j], (uint8_t)i, 0u, 0u);
    for (i = 0u; i < 2u; ++i)
        for (j = 0u; j <= 40u; ++j)
            for (k = 0u; k < sizeof(hps)/sizeof(hps[0]); ++k)
                run_case(&a, &b, rom != NULL, DAMAGE, i ? 0x512980u : 0x510980u, i ? 0x510980u : 0x512980u, j, (uint8_t)(j*7u + k), hps[k], 0u);
    {
        const uint16_t gates[] = {0u, 1u, 32767u, 32768u, 65535u};
        unsigned gate;
        for (i = 0u; i < 2u; ++i)
            for (j = 0u; j <= 40u; ++j)
                for (k = 0u; k < 8u; ++k)
                    for (gate = 0u; gate < 5u; ++gate)
                        collision_case(&a, &b, rom != NULL, i ? 0x512980u : 0x510980u,
                                       i ? 0x510980u : 0x512980u, j, hps[k], gates[gate], 0x23070u, 0u, 0u);
        for (i = 0u; i < 2u; ++i)
            for (j = 0u; j <= 40u; ++j)
                for (k = 0u; k < 8u; ++k)
                    for (gate = 0u; gate < 5u; ++gate) {
                        unsigned mode;
                        for (mode = 0u; mode < 2u; ++mode)
                            collision_case(&a, &b, rom != NULL, i ? 0x512980u : 0x510980u,
                                           i ? 0x510980u : 0x512980u, j, hps[k], gates[gate],
                                           0x22dacu, 0x80000001u | (mode << 20u), 0u);
                    }
    }
    {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_i960_snapshot_diff diff = {0};
        /* The unit fixtures do not run the reference machine. Reset both
         * before the fail-closed full-state comparison. */
        vf2_model2a_shutdown(&a);
        vf2_model2a_shutdown(&b);
        if (!vf2_model2a_initialize(&a) || !vf2_model2a_initialize(&b)) {
            ++failures; goto done;
        }
        seed(&a, 0xffu, 100u, 0x510980u, 0x512980u);
        seed(&b, 0xffu, 100u, 0x510980u, 0x512980u);
        setup(&n, DAMAGE, 41u, 0x510980u, 0x512980u);
        r = n;
        CHECK(vf2_native_runtime_step(&a, &n, &state, NULL) == VF2_ERROR_UNSUPPORTED);
        CHECK(n.executed_instructions == 0u && n.procedure_calls == r.procedure_calls);
        CHECK(state.blocks_executed == 0u && state.recovered_instruction_count == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
        {
            const uint8_t gate[] = {1u, 0u};
            CHECK(vf2_model2a_write(&a, 0x500028u, gate, sizeof(gate)) == VF2_OK);
            CHECK(vf2_model2a_write(&b, 0x500028u, gate, sizeof(gate)) == VF2_OK);
            setup(&n, 0x22dacu, 0u, 0x512980u, 0x510980u);
            n.registers[11] = 41u;
            r = n;
            CHECK(vf2_native_runtime_step(&a, &n, &state, NULL) == VF2_ERROR_UNSUPPORTED);
            CHECK(state.blocks_executed == 0u && state.recovered_instruction_count == 0u);
            CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
            setup(&n, 0x22dacu, 0u, 0x512980u, 0u);
            r = n;
            CHECK(vf2_native_runtime_step(&a, &n, &state, NULL) == VF2_ERROR_UNSUPPORTED);
            CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
        }
    }
    if (rom != NULL) {
        const uint32_t high[] = {41u, 42u, 100u, 255u, 32768u, 65535u};
        unsigned type;
        CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAIN_DATA, &data, &data_size) == VF2_OK);
        if (data == NULL) goto done;
        CHECK(vf2_model2a_attach_main_rom(&a, rom, size) == VF2_OK);
        CHECK(vf2_model2a_attach_main_rom(&b, rom, size) == VF2_OK);
        CHECK(vf2_model2a_attach_main_data(&a, data, data_size) == VF2_OK);
        CHECK(vf2_model2a_attach_main_data(&b, data, data_size) == VF2_OK);
        for (i = 0u; i < 2u; ++i)
            for (type = 0u; type < 11u; ++type)
                for (j = 0u; j < sizeof(high)/sizeof(high[0]); ++j)
                    for (k = 0u; k < sizeof(hps)/sizeof(hps[0]); ++k)
                        run_case(&a, &b, 1, DAMAGE, i ? 0x512980u : 0x510980u,
                                 i ? 0x510980u : 0x512980u, high[j],
                                 (uint8_t)(j*7u + k), hps[k], (uint8_t)type);
        for (i = 0u; i < 2u; ++i)
            for (type = 0u; type < 11u; ++type)
                for (j = 0u; j < sizeof(high)/sizeof(high[0]); ++j)
                    for (k = 0u; k < sizeof(hps)/sizeof(hps[0]); ++k) {
                        unsigned mode;
                        collision_case(&a, &b, 1, i ? 0x512980u : 0x510980u,
                                       i ? 0x510980u : 0x512980u, high[j], hps[k], 1u,
                                       0x23070u, 0u, (uint8_t)type);
                        for (mode = 0u; mode < 2u; ++mode)
                            collision_case(&a, &b, 1, i ? 0x512980u : 0x510980u,
                                           i ? 0x510980u : 0x512980u, high[j], hps[k], 1u,
                                           0x22dacu, mode << 20u, (uint8_t)type);
                    }
        command_collision_cases(&a, &b);
        collision_exit_cases(&a, &b);
        collision_join_rejections(&a, &b);
        collision_argument4_cases(&a, &b);
        /* Reject foreign columns, nonzero commands and out-of-range damage
         * before touching health, tally, frames or counters. The nonzero
         * cell is a temporary synthetic mutation of the in-memory image. */
        {
            vf2_i960_cpu n, r;
            vf2_native_runtime_state state = {0};
            vf2_i960_snapshot_diff diff = {0};
            uint32_t row = 0u;
            uint8_t type_id = 11u;
            unsigned rejection;
            size_t offset;
            CHECK(vf2_model2a_read_u32(&a, 0x0201e44cu + 14u * 4u, &row) == VF2_OK);
            if (row < 0x02000000u || (size_t)(row - 0x02000000u) >= data_size) {
                ++failures; goto done;
            }
            offset = (size_t)(row - 0x02000000u);
            for (rejection = 0u; rejection < 3u; ++rejection) {
                const uint8_t saved = data[offset];
                type_id = rejection == 0u ? 11u : 0u;
                CHECK(vf2_model2a_write(&a, 0x510980u + 0x1b1u, &type_id, 1u) == VF2_OK);
                CHECK(vf2_model2a_write(&b, 0x510980u + 0x1b1u, &type_id, 1u) == VF2_OK);
                if (rejection == 1u) data[offset] = 1u;
                setup(&n, DAMAGE, rejection == 2u ? 65536u : 41u, 0x510980u, 0x512980u);
                r = n;
                CHECK(vf2_native_runtime_step(&a, &n, &state, NULL) == VF2_ERROR_UNSUPPORTED);
                CHECK(n.executed_instructions == 0u && n.procedure_calls == r.procedure_calls);
                CHECK(state.blocks_executed == 0u && state.recovered_instruction_count == 0u);
                CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
                {
                    const uint8_t gate[] = {1u, 0u};
                    CHECK(vf2_model2a_write(&a, 0x500028u, gate, sizeof(gate)) == VF2_OK);
                    CHECK(vf2_model2a_write(&b, 0x500028u, gate, sizeof(gate)) == VF2_OK);
                    setup(&n, 0x22dacu, 0u, 0x512980u, 0x510980u);
                    n.registers[11] = rejection == 2u ? 65536u : 41u;
                    r = n;
                    CHECK(vf2_native_runtime_step(&a, &n, &state, NULL) == VF2_ERROR_UNSUPPORTED);
                    CHECK(state.blocks_executed == 0u && state.recovered_instruction_count == 0u);
                    CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
                }
                data[offset] = saved;
            }
        }
    }
done:
    vf2_model2a_shutdown(&a);
    vf2_model2a_shutdown(&b);
    free(rom);
    free(data);
    if (failures) return EXIT_FAILURE;
    puts(argc == 2 ? "damage and collision: 21654 cases passed" : "damage and collision: 13558 cases passed (no ROM)");
    return EXIT_SUCCESS;
}
