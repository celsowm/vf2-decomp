/* ROM-backed differential fixture for the fight-phase fa_player shape.
 *
 * Fixture: out/fight-14288.vf2snap, rebuilt from the ROM alone by
 * scripts/fight_fixtures.sh (reset, two coins, START, PUNCH; first
 * fa_player entry 0x14288 of the round, game byte 0x0050002b == 7).
 *
 * Measured on the reference interpreter from that park:
 *   0x14288 -> 0x1428c  1622 steps / +4 / +4   (0x19ef8 corridor)
 *   0x14288 -> 0x142c0 10869 steps / +10 / +10 (head entered with
 *                       F0 0x80000800)
 *   0x14288 -> 0x14310 10895 steps / +11 / +11 (phase 7 skips the
 *                       0x4b5d0 call: 26 body steps / +1 / +1)
 *
 * The native corridor, head and body must reach each boundary with the
 * same counters and full live-state equality (registers, CC/AC, frames
 * and all mutable Model 2A memory).
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vf2/hybrid.h"
#include "vf2/i960/executor.h"
#include "vf2/i960/snapshot.h"
#include "vf2/model2a.h"
#include "vf2/rom.h"
#include "vf2/status.h"

#define FIGHT_ENTRY UINT32_C(0x00014288)
#define FIGHT_CORRIDOR_END UINT32_C(0x0001428c)
#define FIGHT_BODY UINT32_C(0x000142c0)
#define FIGHT_RETURN UINT32_C(0x00014310)

#define REF_TO_CORRIDOR UINT64_C(1622)
#define REF_TO_BODY UINT64_C(10869)
#define REF_TO_RETURN UINT64_C(10895)

static int failures = 0;
/* Optional second argument: another park at 0x14288. Counts are then
 * compared with the reference only, not with the pinned fight values. */
static const char *fixture_path = "out/fight-14288.vf2snap";
static int pinned_counts = 1;

#define CHECK(expression)                                                     \
    do {                                                                      \
        if (!(expression)) {                                                  \
            fprintf(                                                          \
                stderr,                                                       \
                "FAILED %s:%d: %s\n",                                         \
                __FILE__, __LINE__, #expression                               \
            );                                                                \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

static void reference_until(
    vf2_i960_cpu *cpu, vf2_model2a *machine, uint32_t stop, uint32_t limit
)
{
    uint32_t steps = 0u;

    while (cpu->ip != stop && steps < limit) {
        const vf2_status status = vf2_i960_step(cpu, machine, NULL);
        CHECK(status == VF2_OK);
        if (status != VF2_OK) {
            return;
        }
        ++steps;
    }
    CHECK(cpu->ip == stop);
}

static void compare_boundary(
    const char *label,
    const vf2_i960_cpu *reference_cpu, const vf2_model2a *reference_machine,
    const vf2_i960_cpu *native_cpu, const vf2_model2a *native_machine
)
{
    vf2_i960_snapshot_diff diff;
    vf2_status status = VF2_OK;

    memset(&diff, 0, sizeof(diff));
    status = vf2_i960_compare_live_state(
        reference_cpu, reference_machine, native_cpu, native_machine, &diff
    );
    if (status != VF2_OK || !diff.equal) {
        fprintf(
            stderr,
            "player-fight-14288@%s compare=%d component=%s offset=%zu "
            "expected=0x%08x actual=0x%08x\n",
            label, (int)status, diff.component, diff.first_offset,
            (unsigned)diff.expected_value, (unsigned)diff.actual_value
        );
    }
    CHECK(status == VF2_OK);
    CHECK(diff.equal);
}

static void run_rom_case(
    const uint8_t *main_rom, size_t main_rom_size,
    const uint8_t *main_data, size_t main_data_size
)
{
    vf2_model2a reference_machine;
    vf2_model2a native_machine;
    vf2_i960_cpu reference_cpu;
    vf2_i960_cpu native_cpu;
    vf2_i960_snapshot snap;
    vf2_status status = VF2_OK;
    uint64_t base_instructions = 0u;
    uint64_t base_calls = 0u;
    uint64_t base_returns = 0u;

    memset(&reference_machine, 0, sizeof(reference_machine));
    memset(&native_machine, 0, sizeof(native_machine));
    vf2_i960_snapshot_init(&snap);
    CHECK(vf2_model2a_initialize(&reference_machine));
    CHECK(vf2_model2a_initialize(&native_machine));
    if (reference_machine.work_ram == NULL ||
        native_machine.work_ram == NULL ||
        vf2_i960_snapshot_read_file(&snap, fixture_path) != VF2_OK) {
        fprintf(
            stderr,
            "player-fight-14288: missing %s "
            "(run scripts/fight_fixtures.sh)\n", fixture_path
        );
        ++failures;
        vf2_model2a_shutdown(&reference_machine);
        vf2_model2a_shutdown(&native_machine);
        vf2_i960_snapshot_destroy(&snap);
        return;
    }
    CHECK(vf2_i960_snapshot_restore(
              &snap, &reference_cpu, &reference_machine) == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(
              &snap, &native_cpu, &native_machine) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(
              &reference_machine, main_rom, main_rom_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(
              &reference_machine, main_data, main_data_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(
              &native_machine, main_rom, main_rom_size) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(
              &native_machine, main_data, main_data_size) == VF2_OK);
    CHECK(reference_cpu.ip == FIGHT_ENTRY);
    CHECK(native_cpu.ip == FIGHT_ENTRY);
    base_instructions = snap.cpu.executed_instructions;
    base_calls = snap.cpu.procedure_calls;
    base_returns = snap.cpu.procedure_returns;

    /* Corridor 0x14288 -> 0x1428c. */
    reference_until(&reference_cpu, &reference_machine,
                    FIGHT_CORRIDOR_END, 8192u);
    status = vf2_hybrid_player_19ef8_execute_for_test(
        &native_machine, &native_cpu);
    CHECK(status == VF2_OK);
    CHECK(native_cpu.ip == FIGHT_CORRIDOR_END);
    CHECK(!pinned_counts ||
          reference_cpu.executed_instructions - base_instructions ==
          REF_TO_CORRIDOR);
    CHECK(native_cpu.executed_instructions ==
          reference_cpu.executed_instructions);
    CHECK(native_cpu.procedure_calls == reference_cpu.procedure_calls);
    compare_boundary("corridor", &reference_cpu, &reference_machine,
                     &native_cpu, &native_machine);

    /* Head 0x1428c -> 0x142c0 with the fight F0 word 0x80000800. */
    reference_until(&reference_cpu, &reference_machine, FIGHT_BODY, 32768u);
    status = vf2_hybrid_player_1428c_execute_for_test(
        &native_machine, &native_cpu);
    CHECK(status == VF2_OK);
    CHECK(native_cpu.ip == FIGHT_BODY);
    CHECK(!pinned_counts ||
          reference_cpu.executed_instructions - base_instructions ==
          REF_TO_BODY);
    CHECK(native_cpu.executed_instructions ==
          reference_cpu.executed_instructions);
    CHECK(native_cpu.procedure_calls == reference_cpu.procedure_calls);
    CHECK(!pinned_counts ||
          native_cpu.procedure_calls - base_calls == UINT64_C(10));
    CHECK(!pinned_counts ||
          native_cpu.procedure_returns - base_returns == UINT64_C(10));
    CHECK(native_cpu.procedure_returns == reference_cpu.procedure_returns);
    compare_boundary("body", &reference_cpu, &reference_machine,
                     &native_cpu, &native_machine);

    /* Body 0x142c0 -> 0x14310 on the phase-7 path. */
    reference_until(&reference_cpu, &reference_machine, FIGHT_RETURN, 2048u);
    status = vf2_hybrid_player_142c0_execute_for_test(
        &native_machine, &native_cpu);
    CHECK(status == VF2_OK);
    CHECK(native_cpu.ip == FIGHT_RETURN);
    CHECK(!pinned_counts ||
          reference_cpu.executed_instructions - base_instructions ==
          REF_TO_RETURN);
    CHECK(native_cpu.executed_instructions ==
          reference_cpu.executed_instructions);
    CHECK(native_cpu.procedure_calls == reference_cpu.procedure_calls);
    CHECK(!pinned_counts ||
          native_cpu.procedure_calls - base_calls == UINT64_C(11));
    CHECK(!pinned_counts ||
          native_cpu.procedure_returns - base_returns == UINT64_C(11));
    CHECK(native_cpu.procedure_returns == reference_cpu.procedure_returns);
    compare_boundary("return", &reference_cpu, &reference_machine,
                     &native_cpu, &native_machine);

    printf(
        "player-fight-14288 ref=%llu native=%llu calls=%llu/%llu\n",
        (unsigned long long)(reference_cpu.executed_instructions -
                             base_instructions),
        (unsigned long long)(native_cpu.executed_instructions -
                             base_instructions),
        (unsigned long long)(reference_cpu.procedure_calls - base_calls),
        (unsigned long long)(native_cpu.procedure_calls - base_calls)
    );

    vf2_model2a_shutdown(&reference_machine);
    vf2_model2a_shutdown(&native_machine);
    vf2_i960_snapshot_destroy(&snap);
}

int main(int argc, char **argv)
{
    uint8_t *main_rom = NULL;
    uint8_t *main_data = NULL;
    size_t main_rom_size = 0u;
    size_t main_data_size = 0u;

    if (argc < 2 || argc > 3) {
        puts("player-fight-14288-live: pass a ROM directory "
             "[and a 0x14288 park] to run");
        return EXIT_SUCCESS;
    }
    if (argc == 3) {
        fixture_path = argv[2];
        pinned_counts = 0;
    }
    CHECK(vf2_romset_build_region(
              argv[1], VF2_REGION_MAINCPU, &main_rom, &main_rom_size) ==
          VF2_OK);
    CHECK(vf2_romset_build_region(
              argv[1], VF2_REGION_MAIN_DATA, &main_data, &main_data_size) ==
          VF2_OK);
    if (main_rom != NULL && main_data != NULL) {
        run_rom_case(main_rom, main_rom_size, main_data, main_data_size);
    }
    free(main_rom);
    free(main_data);
    if (failures != 0) {
        fprintf(stderr, "%d player-fight-14288-live check(s) failed\n",
                failures);
        return EXIT_FAILURE;
    }
    puts("player-fight-14288-live differential passed");
    return EXIT_SUCCESS;
}
