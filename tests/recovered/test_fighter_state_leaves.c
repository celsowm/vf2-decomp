#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vf2/native_runtime.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"

static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); ++failures; } } while (0)
#define LINK UINT32_C(0x1000)

static void run_case(vf2_model2a *a, vf2_model2a *b, int has_rom,
                     uint32_t base, uint32_t entry, uint32_t flags,
                     uint8_t mode, uint16_t left, uint16_t right)
{
    uint8_t seed[0x844], expected[0x844], actual[0x844];
    vf2_i960_cpu n, r;
    vf2_native_runtime_state state = {0};
    vf2_native_runtime_step_report report = {0};
    unsigned count, i;
    memset(seed, 0xa5, sizeof(seed));
    for (i = 0u; i < 4u; ++i) seed[i] = (uint8_t)(flags >> (8u*i));
    seed[0x840] = mode;
    seed[0x1aa] = (uint8_t)left; seed[0x1ab] = (uint8_t)(left >> 8u);
    seed[0x800] = (uint8_t)right; seed[0x801] = (uint8_t)(right >> 8u);
    /* Distinct coordinates detect wrong source/target offsets. */
    for (i = 0u; i < 12u; ++i) seed[0x1f4u+i] = (uint8_t)(i+1u);
    memcpy(expected, seed, sizeof(seed));
    if (entry == UINT32_C(0x18b14)) {
        count = 8u;
        if ((flags & 4u) == 0u) {
            memcpy(expected + 0x1c, seed + 0x1f8, 4u);
            count += 5u;
            if ((mode & 1u) == 0u) {
                memcpy(expected + 0x18, seed + 0x1f4, 4u);
                memcpy(expected + 0x20, seed + 0x1fc, 4u);
                count += 4u;
            }
        }
        expected[0] |= 12u;
        expected[0x1a4] |= 16u;
    } else {
        count = left < right ? 4u : 6u;
        if (left >= right) memset(expected + 0x19c, 0, 4u);
    }
    CHECK(vf2_model2a_write(a, base, seed, sizeof(seed)) == VF2_OK);
    CHECK(vf2_model2a_write(b, base, seed, sizeof(seed)) == VF2_OK);
    vf2_i960_cpu_reset(&n, 0u, 0u, entry);
    n.registers[1] = UINT32_C(0x5ff780);
    n.registers[31] = UINT32_C(0x5ff740);
    n.registers[23] = base;
    n.compare_result = VF2_I960_COMPARE_GREATER;
    n.arithmetic_control = UINT32_C(0x101);
    CHECK(vf2_i960_cpu_enter_procedure(&n, entry, LINK) == VF2_OK);
    r = n;
    CHECK(vf2_native_runtime_initialize(&state, 4u) == VF2_OK);
    CHECK(vf2_native_runtime_step(a, &n, &state, &report) == VF2_OK);
    CHECK(n.ip == LINK && n.executed_instructions == count && n.procedure_returns == 1u);
    CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
    CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_STATE_LEAF && report.recovered_instruction_count == count);
    CHECK(state.blocks_executed == 1u && state.task_bodies_executed == 0u && state.recovered_procedure_returns == 1u);
    CHECK(vf2_model2a_read(a, base, actual, sizeof(actual)) == VF2_OK);
    CHECK(memcmp(actual, expected, sizeof(actual)) == 0);
    if (has_rom) {
        vf2_i960_snapshot_diff diff = {0};
        for (i = 0u; i < count; ++i) CHECK(vf2_i960_step(&r, b, NULL) == VF2_OK);
        CHECK(r.ip == LINK && r.executed_instructions == count);
        CHECK(vf2_i960_compare_live_state(&r, b, &n, a, &diff) == VF2_OK);
        if (!diff.equal) fprintf(stderr, "entry=%x diff=%s offset=%zu\n", (unsigned)entry, diff.component, diff.first_offset);
        CHECK(diff.equal);
    }
}

int main(int argc, char **argv)
{
    vf2_model2a a = {0}, b = {0};
    const uint32_t bases[] = {0x510980u, 0x512980u};
    const uint16_t values[] = {0u, 1u, 255u, 256u, 32767u, 32768u, 65534u, 65535u};
    uint8_t *rom = NULL;
    size_t size = 0u;
    unsigned i, j, k;
    if (argc > 2) return EXIT_FAILURE;
    if (argc == 2 && vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &size) != VF2_OK) return EXIT_FAILURE;
    if (!vf2_model2a_initialize(&a) || !vf2_model2a_initialize(&b)) { ++failures; goto done; }
    if (rom != NULL) {
        CHECK(vf2_model2a_attach_main_rom(&a, rom, size) == VF2_OK);
        CHECK(vf2_model2a_attach_main_rom(&b, rom, size) == VF2_OK);
    }
    for (i = 0u; i < 2u; ++i) {
        for (j = 0u; j < 256u; ++j)
            for (k = 0u; k < 2u; ++k)
                run_case(&a, &b, rom != NULL, bases[i], 0x18b14u, UINT32_C(0xdead0000) | j, (uint8_t)k, 0u, 0u);
        for (j = 0u; j < 8u; ++j)
            for (k = 0u; k < 8u; ++k)
                run_case(&a, &b, rom != NULL, bases[i], 0x14dacu, 0u, 0u, values[j], values[k]);
    }
done:
    vf2_model2a_shutdown(&a);
    vf2_model2a_shutdown(&b);
    free(rom);
    if (failures) return EXIT_FAILURE;
    puts("fighter state leaves: 1152 cases passed");
    return EXIT_SUCCESS;
}
