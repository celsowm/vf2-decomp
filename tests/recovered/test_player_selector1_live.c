#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vf2/hybrid.h"
#include "vf2/i960/executor.h"
#include "vf2/i960/snapshot.h"
#include "vf2/model2a.h"
#include "vf2/rom.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

static void run_case(const char *rom_directory)
{
    vf2_model2a ref_machine;
    vf2_model2a native_machine;
    vf2_i960_cpu ref_cpu;
    vf2_i960_cpu native_cpu;
    vf2_i960_snapshot snap;
    vf2_i960_snapshot_diff diff;
    uint8_t *rom = NULL;
    uint8_t *data = NULL;
    size_t rom_size = 0u;
    size_t data_size = 0u;
    char snapshot_path[512];
    uint64_t start_instructions = 0u;
    uint64_t start_calls = 0u;
    uint64_t start_returns = 0u;

    memset(&ref_machine, 0, sizeof(ref_machine));
    memset(&native_machine, 0, sizeof(native_machine));
    memset(&diff, 0, sizeof(diff));
    vf2_i960_snapshot_init(&snap);
    CHECK(vf2_model2a_initialize(&ref_machine) != 0);
    CHECK(vf2_model2a_initialize(&native_machine) != 0);
    CHECK(vf2_romset_build_region(rom_directory, VF2_REGION_MAINCPU,
                                  &rom, &rom_size) == VF2_OK);
    CHECK(vf2_romset_build_region(rom_directory, VF2_REGION_MAIN_DATA,
                                  &data, &data_size) == VF2_OK);
    (void)snprintf(snapshot_path, sizeof(snapshot_path),
                   "%s/../../out/144b0-nonzero-before1a1e4.vf2snap",
                   rom_directory);
    CHECK(vf2_i960_snapshot_read_file(
        &snap, snapshot_path) == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(&snap, &ref_cpu, &ref_machine) == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(&snap, &native_cpu, &native_machine) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&ref_machine, rom, rom_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&ref_machine, data, data_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&native_machine, rom, rom_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&native_machine, data, data_size) == VF2_OK);
    start_instructions = snap.cpu.executed_instructions;
    start_calls = snap.cpu.procedure_calls;
    start_returns = snap.cpu.procedure_returns;
    while (ref_cpu.ip != UINT32_C(0x0001a048)) {
        CHECK(vf2_i960_step(&ref_cpu, &ref_machine, NULL) == VF2_OK);
        if (ref_cpu.executed_instructions - start_instructions > 512u) break;
    }
    CHECK(ref_cpu.ip == UINT32_C(0x0001a048));
    CHECK(ref_cpu.executed_instructions - start_instructions == UINT64_C(167));
    CHECK(ref_cpu.procedure_calls - start_calls == UINT64_C(1));
    CHECK(ref_cpu.procedure_returns - start_returns == UINT64_C(1));
    {
        const vf2_status native_setup =
            vf2_hybrid_player_selector1_setup_execute_for_test(
                &native_machine, &native_cpu);
        CHECK(native_setup == VF2_OK);
    }
    CHECK(native_cpu.ip == UINT32_C(0x0001a048));
    CHECK(native_cpu.executed_instructions - start_instructions == UINT64_C(167));
    CHECK(native_cpu.procedure_calls - start_calls == UINT64_C(1));
    CHECK(native_cpu.procedure_returns - start_returns == UINT64_C(1));
    CHECK(vf2_i960_compare_live_state(&ref_cpu, &ref_machine,
                                      &native_cpu, &native_machine, &diff) == VF2_OK);
    CHECK(diff.equal);
    if (!diff.equal) {
        fprintf(stderr, "selector1 diff component=%s offset=%zu expected=0x%08x actual=0x%08x bytes=%zu\n",
                diff.component, diff.first_offset, (unsigned)diff.expected_value,
                (unsigned)diff.actual_value, diff.differing_bytes);
    }
    start_instructions = ref_cpu.executed_instructions;
    start_calls = ref_cpu.procedure_calls;
    start_returns = ref_cpu.procedure_returns;
    while (ref_cpu.ip != UINT32_C(0x000144b8)) {
        CHECK(vf2_i960_step(&ref_cpu, &ref_machine, NULL) == VF2_OK);
        if (ref_cpu.executed_instructions - start_instructions > 4096u) break;
    }
    CHECK(ref_cpu.ip == UINT32_C(0x000144b8));
    CHECK(ref_cpu.executed_instructions - start_instructions == UINT64_C(4069));
    CHECK(ref_cpu.procedure_calls - start_calls == UINT64_C(3));
    CHECK(ref_cpu.procedure_returns - start_returns == UINT64_C(4));
    {
        const vf2_status continuation_status =
            vf2_hybrid_player_selector1_continuation_execute_for_test(
                &native_machine, &native_cpu);
        CHECK(continuation_status == VF2_OK);
    }
    CHECK(native_cpu.ip == UINT32_C(0x000144b8));
    CHECK(native_cpu.executed_instructions - start_instructions == UINT64_C(4069));
    CHECK(native_cpu.procedure_calls - start_calls == UINT64_C(3));
    CHECK(native_cpu.procedure_returns - start_returns == UINT64_C(4));
    memset(&diff, 0, sizeof(diff));
    CHECK(vf2_i960_compare_live_state(&ref_cpu, &ref_machine,
                                      &native_cpu, &native_machine, &diff) == VF2_OK);
    CHECK(diff.equal);
    if (!diff.equal) {
        fprintf(stderr, "selector1-cont diff component=%s offset=%zu expected=0x%08x actual=0x%08x bytes=%zu\n",
                diff.component, diff.first_offset, (unsigned)diff.expected_value,
                (unsigned)diff.actual_value, diff.differing_bytes);
    }
    puts("player-selector1-live ref=167+4069 native=167+4069 calls=4/4 rets=5/5");
    vf2_i960_snapshot_destroy(&snap);
    vf2_model2a_shutdown(&ref_machine);
    vf2_model2a_shutdown(&native_machine);
    free(rom);
    free(data);
}

static void run_return_tail_case(const char *rom_directory)
{
    vf2_model2a ref_machine;
    vf2_model2a native_machine;
    vf2_i960_cpu ref_cpu;
    vf2_i960_cpu native_cpu;
    vf2_i960_snapshot snap;
    vf2_i960_snapshot_diff diff;
    uint8_t *rom = NULL;
    uint8_t *data = NULL;
    size_t rom_size = 0u;
    size_t data_size = 0u;
    char snapshot_path[512];
    uint64_t start_instructions = 0u;
    uint64_t start_calls = 0u;
    uint64_t start_returns = 0u;

    memset(&ref_machine, 0, sizeof(ref_machine));
    memset(&native_machine, 0, sizeof(native_machine));
    memset(&diff, 0, sizeof(diff));
    vf2_i960_snapshot_init(&snap);
    CHECK(vf2_model2a_initialize(&ref_machine) != 0);
    CHECK(vf2_model2a_initialize(&native_machine) != 0);
    CHECK(vf2_romset_build_region(rom_directory, VF2_REGION_MAINCPU,
                                  &rom, &rom_size) == VF2_OK);
    CHECK(vf2_romset_build_region(rom_directory, VF2_REGION_MAIN_DATA,
                                  &data, &data_size) == VF2_OK);
    (void)snprintf(snapshot_path, sizeof(snapshot_path),
                   "%s/../../out/selector1-before-144b8.vf2snap",
                   rom_directory);
    CHECK(vf2_i960_snapshot_read_file(&snap, snapshot_path) == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(&snap, &ref_cpu, &ref_machine) == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(&snap, &native_cpu, &native_machine) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&ref_machine, rom, rom_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&ref_machine, data, data_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&native_machine, rom, rom_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&native_machine, data, data_size) == VF2_OK);
    start_instructions = snap.cpu.executed_instructions;
    start_calls = snap.cpu.procedure_calls;
    start_returns = snap.cpu.procedure_returns;
    while (ref_cpu.ip != UINT32_C(0x0001463c)) {
        CHECK(vf2_i960_step(&ref_cpu, &ref_machine, NULL) == VF2_OK);
        if (ref_cpu.executed_instructions - start_instructions > 128u) break;
    }
    CHECK(ref_cpu.ip == UINT32_C(0x0001463c));
    CHECK(ref_cpu.executed_instructions - start_instructions == UINT64_C(35));
    CHECK(ref_cpu.procedure_calls - start_calls == 0u);
    CHECK(ref_cpu.procedure_returns - start_returns == 0u);
    {
        const vf2_status tail_status =
            vf2_hybrid_player_selector1_return_tail_execute_for_test(
                &native_machine, &native_cpu);
        if (tail_status != VF2_OK) {
            fprintf(stderr, "selector1-tail status=%d ip=%08x depth=%u g7=%08x g8=%08x\n",
                    (int)tail_status, (unsigned)native_cpu.ip,
                    (unsigned)native_cpu.local_frame_depth,
                    (unsigned)native_cpu.registers[VF2_I960_G0_REGISTER + 7u],
                    (unsigned)native_cpu.registers[VF2_I960_G0_REGISTER + 8u]);
        }
        CHECK(tail_status == VF2_OK);
    }
    CHECK(native_cpu.ip == UINT32_C(0x0001463c));
    CHECK(native_cpu.executed_instructions - start_instructions == UINT64_C(35));
    CHECK(native_cpu.procedure_calls - start_calls == 0u);
    CHECK(native_cpu.procedure_returns - start_returns == 0u);
    CHECK(vf2_i960_compare_live_state(&ref_cpu, &ref_machine,
                                      &native_cpu, &native_machine, &diff) == VF2_OK);
    CHECK(diff.equal);
    if (!diff.equal) {
        fprintf(stderr, "selector1-tail diff component=%s offset=%zu expected=0x%08x actual=0x%08x bytes=%zu\n",
                diff.component, diff.first_offset, (unsigned)diff.expected_value,
                (unsigned)diff.actual_value, diff.differing_bytes);
    }
    puts("player-selector1-tail ref=35 native=35 calls=0/0 rets=0/0");
    vf2_i960_snapshot_destroy(&snap);
    vf2_model2a_shutdown(&ref_machine);
    vf2_model2a_shutdown(&native_machine);
    free(rom);
    free(data);
}

/* Branch variants of the 0x1a048 tail: the same derived park, with fighter
 * fields patched on both machines at 0x1a048, so the general translation
 * of 0x27130/0x28780 is checked on paths the live park does not take.
 * Only reference/native equality is pinned. */
typedef struct selector1_patch {
    uint32_t address;
    uint32_t size;
    uint32_t value;
    int or_bits;
} selector1_patch;

static void apply_patch(vf2_model2a *machine, const selector1_patch *patch)
{
    uint32_t value = 0u;
    uint8_t bytes[4] = {0u, 0u, 0u, 0u};
    CHECK(vf2_model2a_read(machine, patch->address, bytes, patch->size) == VF2_OK);
    value = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u) |
            ((uint32_t)bytes[2] << 16u) | ((uint32_t)bytes[3] << 24u);
    value = patch->or_bits ? (value | patch->value) : patch->value;
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8u);
    bytes[2] = (uint8_t)(value >> 16u);
    bytes[3] = (uint8_t)(value >> 24u);
    CHECK(vf2_model2a_write(machine, patch->address, bytes, patch->size) == VF2_OK);
}

static void run_variant(const char *rom_directory, const char *name,
                        const selector1_patch *patches, size_t patch_count)
{
    vf2_model2a ref_machine;
    vf2_model2a native_machine;
    vf2_i960_cpu ref_cpu;
    vf2_i960_cpu native_cpu;
    vf2_i960_snapshot snap;
    vf2_i960_snapshot_diff diff;
    uint8_t *rom = NULL;
    uint8_t *data = NULL;
    size_t rom_size = 0u;
    size_t data_size = 0u;
    size_t index = 0u;
    char snapshot_path[512];
    uint64_t start_instructions = 0u;
    uint64_t start_calls = 0u;
    uint64_t start_returns = 0u;
    vf2_status native_status = VF2_OK;

    memset(&ref_machine, 0, sizeof(ref_machine));
    memset(&native_machine, 0, sizeof(native_machine));
    memset(&diff, 0, sizeof(diff));
    vf2_i960_snapshot_init(&snap);
    CHECK(vf2_model2a_initialize(&ref_machine) != 0);
    CHECK(vf2_model2a_initialize(&native_machine) != 0);
    CHECK(vf2_romset_build_region(rom_directory, VF2_REGION_MAINCPU,
                                  &rom, &rom_size) == VF2_OK);
    CHECK(vf2_romset_build_region(rom_directory, VF2_REGION_MAIN_DATA,
                                  &data, &data_size) == VF2_OK);
    (void)snprintf(snapshot_path, sizeof(snapshot_path),
                   "%s/../../out/144b0-nonzero-before1a1e4.vf2snap",
                   rom_directory);
    CHECK(vf2_i960_snapshot_read_file(&snap, snapshot_path) == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(&snap, &ref_cpu, &ref_machine) == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(&snap, &native_cpu, &native_machine) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&ref_machine, rom, rom_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&ref_machine, data, data_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&native_machine, rom, rom_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&native_machine, data, data_size) == VF2_OK);
    while (ref_cpu.ip != UINT32_C(0x0001a048)) {
        CHECK(vf2_i960_step(&ref_cpu, &ref_machine, NULL) == VF2_OK);
        if (ref_cpu.executed_instructions - snap.cpu.executed_instructions > 512u) break;
    }
    CHECK(vf2_hybrid_player_selector1_setup_execute_for_test(
              &native_machine, &native_cpu) == VF2_OK);
    for (index = 0u; index < patch_count; ++index) {
        apply_patch(&ref_machine, &patches[index]);
        apply_patch(&native_machine, &patches[index]);
    }
    start_instructions = ref_cpu.executed_instructions;
    start_calls = ref_cpu.procedure_calls;
    start_returns = ref_cpu.procedure_returns;
    while (ref_cpu.ip != UINT32_C(0x000144b8)) {
        CHECK(vf2_i960_step(&ref_cpu, &ref_machine, NULL) == VF2_OK);
        if (ref_cpu.executed_instructions - start_instructions > 20000u) break;
    }
    CHECK(ref_cpu.ip == UINT32_C(0x000144b8));
    native_status = vf2_hybrid_player_selector1_continuation_execute_for_test(
        &native_machine, &native_cpu);
    CHECK(native_status == VF2_OK);
    CHECK(native_cpu.ip == ref_cpu.ip);
    CHECK(native_cpu.executed_instructions == ref_cpu.executed_instructions);
    CHECK(native_cpu.procedure_calls == ref_cpu.procedure_calls);
    CHECK(native_cpu.procedure_returns == ref_cpu.procedure_returns);
    CHECK(vf2_i960_compare_live_state(&ref_cpu, &ref_machine,
                                      &native_cpu, &native_machine, &diff) == VF2_OK);
    CHECK(diff.equal);
    if (native_status != VF2_OK || !diff.equal ||
        native_cpu.executed_instructions != ref_cpu.executed_instructions) {
        fprintf(stderr, "selector1-variant %s status=%d steps ref=%llu native=%llu diff=%s offset=%zu expected=0x%08x actual=0x%08x\n",
                name, (int)native_status,
                (unsigned long long)(ref_cpu.executed_instructions - start_instructions),
                (unsigned long long)(native_cpu.executed_instructions - start_instructions),
                diff.component, diff.first_offset,
                (unsigned)diff.expected_value, (unsigned)diff.actual_value);
    }
    printf("player-selector1-variant %s steps=%llu calls=%llu rets=%llu\n", name,
           (unsigned long long)(ref_cpu.executed_instructions - start_instructions),
           (unsigned long long)(ref_cpu.procedure_calls - start_calls),
           (unsigned long long)(ref_cpu.procedure_returns - start_returns));
    vf2_i960_snapshot_destroy(&snap);
    vf2_model2a_shutdown(&ref_machine);
    vf2_model2a_shutdown(&native_machine);
    free(rom);
    free(data);
}

#define F0 UINT32_C(0x00510980)
#define PATCHES(...) ((const selector1_patch[]){__VA_ARGS__}), \
    (sizeof((const selector1_patch[]){__VA_ARGS__}) / sizeof(selector1_patch))

static void run_variants(const char *rom_directory)
{
    /* +0x1a4 bit 17: mode 2, the stores then `ret` at 0x27768. */
    run_variant(rom_directory, "mode2",
                PATCHES({F0 + 0x1a4u, 4u, UINT32_C(1) << 17u, 1}));
    /* +0x804 bits 18/19: mode 1. */
    run_variant(rom_directory, "mode1",
                PATCHES({F0 + 0x804u, 4u, UINT32_C(1) << 18u, 1}));
    /* +0x800 width 20: r8 = 8, shift 3. */
    run_variant(rom_directory, "wide",
                PATCHES({F0 + 0x800u, 2u, 20u, 0}));
    /* +0x800 width 6: the 5..8 arm. */
    run_variant(rom_directory, "width6",
                PATCHES({F0 + 0x800u, 2u, 6u, 0}));
    /* +0x800 width 2: early clear/return. */
    run_variant(rom_directory, "narrow",
                PATCHES({F0 + 0x800u, 2u, 2u, 0}));
    /* +0xa00 set and +0x808 above the width: clrbit 1. */
    run_variant(rom_directory, "a00",
                PATCHES({F0 + 0xa00u, 1u, 1u, 0},
                        {F0 + 0x808u, 2u, 0x100u, 0}));
    /* +0xc30 bit 6: the 0x27390 FIFO block and the negated terms. */
    run_variant(rom_directory, "c30-bit6",
                PATCHES({F0 + 0xc30u, 4u, UINT32_C(1) << 6u, 1},
                        {F0 + 0xc04u, 2u, 0x123u, 0},
                        {F0 + 0x142u, 2u, 0xfff0u, 0}));
    /* +0x1a4 bit 20: same block plus the cmpobg 8 split. */
    run_variant(rom_directory, "1a4-bit20",
                PATCHES({F0 + 0x1a4u, 4u, UINT32_C(1) << 20u, 1}));
    /* +0xc30 bit 10 with +0x1a4 bit 9, both bit-11 arms. */
    run_variant(rom_directory, "c30-bit10",
                PATCHES({F0 + 0xc30u, 4u, UINT32_C(1) << 10u, 1},
                        {F0 + 0x1a4u, 4u, UINT32_C(1) << 9u, 1}));
    run_variant(rom_directory, "c30-bit10-11",
                PATCHES({F0 + 0xc30u, 4u, (UINT32_C(1) << 10u) | (UINT32_C(1) << 11u), 1},
                        {F0 + 0x1a4u, 4u, UINT32_C(1) << 9u, 1}));
    /* +0xc30 bit 10 with +0x1a4 bit 10: early return after the FIFO. */
    run_variant(rom_directory, "c30-bit10-early",
                PATCHES({F0 + 0xc30u, 4u, UINT32_C(1) << 10u, 1},
                        {F0 + 0x1a4u, 4u, UINT32_C(1) << 10u, 1}));
    /* +0x1a4 bit 8: the +0x6b2 counter and the +0x1222 hand-off. */
    run_variant(rom_directory, "1a4-bit8",
                PATCHES({F0 + 0x1a4u, 4u, UINT32_C(1) << 8u, 1},
                        {F0 + 0x1222u, 2u, 7u, 0}));
    /* +0x1a4 bit 23: +0x26 <- +0x616. */
    run_variant(rom_directory, "1a4-bit23",
                PATCHES({F0 + 0x1a4u, 4u, UINT32_C(1) << 23u, 1}));
    /* +0xbe4 == 1: early clear/return at 0x27150. */
    run_variant(rom_directory, "be4",
                PATCHES({F0 + 0xbe4u, 1u, 1u, 0}));
}

int main(int argc, char **argv)
{
    if (argc == 1) return 0;
    if (argc == 2) {
        run_case(argv[1]);
        run_return_tail_case(argv[1]);
        run_variants(argv[1]);
    }
    if (failures != 0) return 1;
    puts("player-selector1-live differential tests passed");
    return 0;
}
