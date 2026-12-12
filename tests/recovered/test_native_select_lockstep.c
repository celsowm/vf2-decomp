/* ROM-backed lockstep of the recovered native runtime against the i960
 * interpreter from the fighter-select screen.
 *
 * Fixture: out/fight-select.vf2snap, rebuilt from the ROM alone by
 * scripts/fight_fixtures.sh (reset, two coins, START; game selector 7).
 *
 * The attract-mode corridor was the only state the native runtime had
 * been compared on. From the select screen it first diverged at the
 * 0xc78 player layer (the 0x23f6c video commit leaves the condition
 * code of its 0x240d8 compare), the 0xa038 post-timer cluster (the
 * 0x112f8 counter advance had the wrong path counts and condition
 * codes), the 0x530 shadow verify and the 0x110b0 buffer gate. This
 * test pins the fixed corridor: 13 blocks / 807 instructions to the
 * 0x9ff8 final cluster with full state equality after every block.
 * The cluster's frame tick then reaches the select handler 0xc7ec,
 * which is not translated yet, so the next native step must refuse
 * rather than run the old measured shortcut that diverged here.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vf2/i960/executor.h"
#include "vf2/i960/snapshot.h"
#include "vf2/model2a.h"
#include "vf2/native_differential.h"
#include "vf2/native_runtime.h"
#include "vf2/rom.h"
#include "vf2/status.h"

#define FINAL_CLUSTER UINT32_C(0x00009ff8)

static int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        if (!(expression)) {                                                  \
            fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__,         \
                    #expression);                                             \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

static vf2_model2a reference_machine;
static vf2_model2a native_machine;

static int load(vf2_model2a *machine, vf2_i960_cpu *cpu,
                const vf2_i960_snapshot *snap,
                const uint8_t *rom, size_t rom_size,
                const uint8_t *data, size_t data_size)
{
    memset(machine, 0, sizeof(*machine));
    if (!vf2_model2a_initialize(machine) || machine->work_ram == NULL) {
        return 0;
    }
    return vf2_i960_snapshot_restore(snap, cpu, machine) == VF2_OK &&
           vf2_model2a_attach_main_rom(machine, rom, rom_size) == VF2_OK &&
           vf2_model2a_attach_main_data(machine, data, data_size) == VF2_OK;
}

int main(int argc, char **argv)
{
    const char *fixture = argc > 2 ? argv[2] : "out/fight-select.vf2snap";
    uint8_t *rom = NULL;
    uint8_t *data = NULL;
    size_t rom_size = 0u;
    size_t data_size = 0u;
    vf2_i960_snapshot snap;
    vf2_i960_cpu reference_cpu;
    vf2_i960_cpu native_cpu;
    vf2_native_runtime_state state;
    vf2_native_differential_report report;
    vf2_native_runtime_step_report step;
    vf2_status status;

    if (argc < 2) {
        printf("native-select-lockstep: no ROM directory, skipped\n");
        return 77;
    }
    if (vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom,
                                &rom_size) != VF2_OK ||
        vf2_romset_build_region(argv[1], VF2_REGION_MAIN_DATA, &data,
                                &data_size) != VF2_OK) {
        printf("native-select-lockstep: ROM set unavailable, skipped\n");
        return 77;
    }
    vf2_i960_snapshot_init(&snap);
    if (vf2_i960_snapshot_read_file(&snap, fixture) != VF2_OK) {
        fprintf(stderr, "native-select-lockstep: missing %s "
                        "(run scripts/fight_fixtures.sh)\n", fixture);
        return 1;
    }
    CHECK(load(&reference_machine, &reference_cpu, &snap, rom, rom_size,
               data, data_size));
    CHECK(load(&native_machine, &native_cpu, &snap, rom, rom_size,
               data, data_size));
    CHECK(vf2_native_runtime_initialize(&state, 4u) == VF2_OK);

    memset(&report, 0, sizeof(report));
    status = vf2_native_differential_run_until(
        &reference_machine, &reference_cpu, &native_machine, &native_cpu,
        &state, FINAL_CLUSTER, 64u, &report);
    if (status != VF2_OK || !report.reached_stop) {
        fprintf(stderr,
                "native-select-lockstep: status=%d blocks=%zu entry=0x%x "
                "ref=0x%x native=0x%x component=%s offset=%zu\n",
                (int)status, report.blocks_compared,
                (unsigned)report.last_step.entry_address,
                (unsigned)report.final_reference_address,
                (unsigned)report.final_native_address,
                report.diff.component, report.diff.first_offset);
    }
    CHECK(status == VF2_OK);
    CHECK(report.reached_stop);
    CHECK(report.blocks_compared == 13u);
    CHECK(report.reference_instructions_executed == UINT64_C(807));
    CHECK(native_cpu.ip == FINAL_CLUSTER);

    /* The final cluster's frame tick reaches the untranslated select
     * handler and must refuse. */
    memset(&step, 0, sizeof(step));
    status = vf2_native_runtime_step(&native_machine, &native_cpu, &state,
                                     &step);
    CHECK(status == VF2_ERROR_UNSUPPORTED);

    vf2_model2a_shutdown(&reference_machine);
    vf2_model2a_shutdown(&native_machine);
    vf2_i960_snapshot_destroy(&snap);
    free(rom);
    free(data);
    if (failures != 0) {
        fprintf(stderr, "%d native-select-lockstep check(s) failed\n",
                failures);
        return 1;
    }
    printf("native-select-lockstep: 13 blocks / 807 instructions equal, "
           "select handler refuses\n");
    return 0;
}
