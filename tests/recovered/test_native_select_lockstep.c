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
 * It then follows the timer's forced pick, the first round and replay,
 * and the start of round two through the first frame of its camera
 * script and its round banner. It follows the voice queue and the
 * remainder of the round through phases 16 and 17, then the match-end
 * statistics and the next stage entry, then follows the complete native
 * phase-zero dispatcher, both fighter bootstraps and display setup.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tgp_lle.h"
#include "tgp_collision_pose_oracle.h"
#include "vf2/hybrid/frame_wait.h"
#include "vf2/i960/executor.h"
#include "vf2/i960/snapshot.h"
#include "vf2/model2a.h"
#include "vf2/tgp_fighter_device.h"
#include "vf2/native_differential.h"
#include "vf2/native_runtime.h"
#include "vf2/platform.h"
#include "vf2/recovered/fight_display_task.h"
#include "vf2/rom.h"
#include "vf2/status.h"

#define FINAL_CLUSTER UINT32_C(0x00009ff8)
/* Texture selection, placement and setup now compare at separate native
 * boundaries. The original instruction total is unchanged. */
#define EXPECTED_FIGHT_BLOCKS ((size_t)19243u)
#define EXPECTED_FIGHT_INSTRUCTIONS UINT64_C(20784188)
#define DISPLAY_TASK UINT32_C(0x0002b1f8)
#define DISPLAY_RETURN UINT32_C(0x00010dcc)
#define DISPLAY_INSTRUCTIONS UINT64_C(12273)
#define SOUND_TASK UINT32_C(0x00043abc)
#define SOUND_INSTRUCTIONS UINT64_C(103)
#define NEXT_ROUND_ENTRY UINT32_C(0x00009ff8)
#define NEXT_ROUND_BLOCKS ((size_t)5704u)
#define NEXT_ROUND_INSTRUCTIONS UINT64_C(8351185)
#define PHASE16_RETURN UINT32_C(0x0000a010)
#define PHASE16_INSTRUCTIONS UINT64_C(414)
#define MATCH_END_WAIT_BLOCKS ((size_t)5401u)
#define MATCH_END_WAIT_INSTRUCTIONS UINT64_C(9459308)
#define MATCH_END_INSTRUCTIONS UINT64_C(38936)
#define NEXT_STAGE_BLOCKS ((size_t)16u)
#define DISPLAY_DIGITS UINT32_C(0x005000a2)
#define DISPLAY_COUNTER UINT32_C(0x0050004a)
#define DISPLAY_EVENT_BITS ((UINT32_C(1) << 13u) | (UINT32_C(1) << 16u))

static int failures = 0;
static const char *stage_two_export_prefix;
static int stage_two_fixture_exported;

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

/* Step the live runtime to the next main-loop scheduler entry. There
 * are several hundred blocks on early stage-card frames. */
static int next_fight_frame(vf2_i960_cpu *reference_cpu, vf2_i960_cpu *native_cpu,
                             vf2_native_runtime_state *state)
{
    vf2_native_differential_report report;
    const vf2_status status = vf2_native_differential_run_until_after(
        &reference_machine, reference_cpu, &native_machine, native_cpu,
        state, PHASE16_RETURN, 1u, 8192u, &report);

    if (status != VF2_OK || !report.reached_stop || !report.diff.equal) {
        fprintf(stderr, "stage-two frame: status=%d entry=0x%x ref=0x%x "
                        "native=0x%x %s offset=%zu\n", (int)status,
                report.last_step.entry_address, report.final_reference_address,
                report.final_native_address, report.diff.component,
                report.diff.first_offset);
        return 0;
    }
    return 1;
}

static void check_stage_two_control(vf2_i960_cpu *reference_cpu,
                                    vf2_i960_cpu *native_cpu,
                                    vf2_native_runtime_state *state)
{
    vf2_i960_snapshot fight;
    vf2_native_runtime_state start_state;
    const uint64_t interpreted_before = native_cpu->interpreted_instructions;
    uint8_t phase = 0u;
    uint8_t stage = 0u;
    uint32_t idle_action = 0u;
    uint32_t pressed_action = 0u;
    uint32_t released_action = 0u;
    uint32_t fighter = 0u;
    uint32_t opponent = 0u;
    uint32_t opponent_flags = 0u;
    uint32_t fight_phase_frames = 0u;
    uint32_t frame = 0u;

    for (frame = 0u; frame < 240u; ++frame) {
        if (!next_fight_frame(reference_cpu, native_cpu, state)) {
            CHECK(0);
            return;
        }
        CHECK(vf2_model2a_read(&native_machine, UINT32_C(0x00500030),
                               &phase, sizeof(phase)) == VF2_OK);
        if (phase == 9u) break;
    }
    CHECK(frame < 240u && phase == 9u);
    CHECK(vf2_model2a_read(&native_machine, UINT32_C(0x00500054),
                           &stage, sizeof(stage)) == VF2_OK && stage == 2u);
    CHECK(vf2_model2a_read_u32(&native_machine, UINT32_C(0x00500804), &fighter)
          == VF2_OK && fighter != 0u);
    CHECK(vf2_model2a_read_u32(&native_machine, UINT32_C(0x00500808), &opponent)
          == VF2_OK && opponent != 0u);
    CHECK(vf2_model2a_read_u32(&native_machine, opponent, &opponent_flags)
          == VF2_OK);
    if (failures != 0) return;

    printf("native-select-lockstep: stage 2 reached phase 9 after %u frames "
           "with %llu interpreted instructions in existing runtime bridges\n",
            (unsigned)(frame + 1u),
            (unsigned long long)(native_cpu->interpreted_instructions -
                                 interpreted_before));
    start_state = *state;
    vf2_i960_snapshot_init(&fight);
    CHECK(vf2_i960_snapshot_capture(&fight, reference_cpu, &reference_machine)
          == VF2_OK);
    for (frame = 0u; frame < 2u && failures == 0; ++frame) {
        CHECK(next_fight_frame(reference_cpu, native_cpu, state));
    }
    CHECK(vf2_model2a_read_u32(&native_machine, fighter + 0x1a8u, &idle_action)
          == VF2_OK);
    if (failures != 0) goto cleanup;
    CHECK(vf2_i960_snapshot_restore(&fight, reference_cpu, &reference_machine)
          == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(&fight, native_cpu, &native_machine)
          == VF2_OK);
    *state = start_state;
    CHECK(vf2_model2a_set_input(&reference_machine, VF2_PLATFORM_BUTTON_UP)
          == VF2_OK);
    CHECK(vf2_model2a_set_input(&native_machine, VF2_PLATFORM_BUTTON_UP)
          == VF2_OK);

    for (frame = 0u; frame < 12u && failures == 0; ++frame) {
        CHECK(vf2_model2a_read(&native_machine, UINT32_C(0x00500030),
                               &phase, sizeof(phase)) == VF2_OK);
        if (phase == 9u) ++fight_phase_frames;
        if (frame == 4u) {
            CHECK(vf2_model2a_set_input(&reference_machine, 0u) == VF2_OK);
            CHECK(vf2_model2a_set_input(&native_machine, 0u) == VF2_OK);
        }
        CHECK(next_fight_frame(reference_cpu, native_cpu, state));
        if (frame == 1u) {
            CHECK(vf2_model2a_read_u32(&native_machine, fighter + 0x1a8u,
                                       &pressed_action) == VF2_OK);
        }
        if (frame == 5u) {
            CHECK(vf2_model2a_read_u32(&native_machine, fighter + 0x1a8u,
                                       &released_action) == VF2_OK);
        }
    }
    CHECK((idle_action & UINT32_C(0xffff)) == UINT32_C(0x0505));
    CHECK((pressed_action & UINT32_C(0xffff)) == UINT32_C(0x02d5));
    CHECK((released_action & UINT32_C(0xffff)) == UINT32_C(0x02d6));
    if (failures == 0) {
        printf("native-select-lockstep: stage 2 player-one UP input changes "
               "0505 -> 02d5 -> 02d6 in 12 matching frames; "
               "%u in fight phase, opponent ring-out flag at entry: %s\n",
               (unsigned)fight_phase_frames,
               (opponent_flags & (UINT32_C(1) << 5u)) ? "set" : "clear");
    }

cleanup:
    vf2_i960_snapshot_destroy(&fight);
}

/* Isolate real player input from the unrecovered opponent AI. This
 * changes a side's control mode in the fixture, never in the game. */
static void check_stage_two_human_input(vf2_i960_cpu *reference_cpu,
                                         vf2_i960_cpu *native_cpu,
                                         vf2_native_runtime_state *state,
                                         vf2_tgp_lle device[2],
                                         uint32_t button)
{
    const uint8_t human_control = 5u;
    vf2_i960_snapshot checkpoint;
    uint32_t fighter = 0u;
    uint32_t action = 0u;
    uint8_t phase = 0u;

    vf2_i960_snapshot_init(&checkpoint);
    CHECK(vf2_i960_snapshot_capture(&checkpoint, reference_cpu,
                                    &reference_machine) == VF2_OK);
    if (failures == 0) {
        CHECK(vf2_i960_snapshot_restore(&checkpoint, native_cpu,
                                        &native_machine) == VF2_OK);
    }
    vf2_i960_snapshot_destroy(&checkpoint);
    if (failures != 0) return;

    device[1] = device[0];
    CHECK(vf2_tgp_lle_attach(&device[1], &native_machine) == VF2_OK);
    CHECK(vf2_native_runtime_initialize(state, 4u) == VF2_OK);
    CHECK(vf2_model2a_write(&reference_machine, UINT32_C(0x0050a0b9),
                            &human_control, sizeof(human_control)) == VF2_OK);
    CHECK(vf2_model2a_write(&native_machine, UINT32_C(0x0050a0b9),
                            &human_control, sizeof(human_control)) == VF2_OK);
    CHECK(vf2_model2a_read_u32(&native_machine, UINT32_C(0x00500804),
                               &fighter) == VF2_OK);
    CHECK(vf2_model2a_read_u32(&native_machine, fighter + 0x1a8u,
                               &action) == VF2_OK);
    CHECK((action & 0xffffu) == 0x0505u);
    for (unsigned frame = 0; failures == 0 && frame < 12u; ++frame) {
        if (frame == 0u || frame == 4u) {
            const uint32_t input = frame == 0u ? button : 0u;
            CHECK(vf2_model2a_set_input(&reference_machine, input) == VF2_OK);
            CHECK(vf2_model2a_set_input(&native_machine, input) == VF2_OK);
        }
        if (!next_fight_frame(reference_cpu, native_cpu, state)) {
            CHECK(0);
            return;
        }
        CHECK(vf2_model2a_read(&native_machine, UINT32_C(0x00500030),
                               &phase, sizeof(phase)) == VF2_OK);
        CHECK(phase == 9u);
        if (button == VF2_PLATFORM_BUTTON_UP && (frame == 1u || frame == 5u)) {
            CHECK(vf2_model2a_read_u32(&native_machine, fighter + 0x1a8u,
                                       &action) == VF2_OK);
            CHECK((action & 0xffffu) == (frame == 1u ? 0x02d5u : 0x02d6u));
        }
        if (button == VF2_PLATFORM_BUTTON_PUNCH && frame == 2u) {
            CHECK(vf2_model2a_read_u32(&native_machine, fighter + 0x1a8u,
                                       &action) == VF2_OK);
            CHECK((action & 0xffffu) == 0x0012u);
        }
    }
    if (failures == 0) {
        printf("stage-two TGP diagnostic: 12 matching live fight frames "
               "with opponent AI disabled; %s\n",
               button == VF2_PLATFORM_BUTTON_UP ?
                   "UP changes 0505 -> 02d5 -> 02d6" :
                   "PUNCH changes 0505 -> 0012");
    }
}

/* The real single-player gate: don't disable AI. The opponent must
 * observe the punch and actually enter its defensive action. */
static void check_stage_two_active_opponent(vf2_i960_cpu *reference_cpu,
                                            vf2_i960_cpu *native_cpu,
                                            vf2_native_runtime_state *state,
                                            vf2_tgp_lle device[2],
                                            uint32_t button)
{
    static vf2_tgp_lle initial_devices[2];
    vf2_model2a *machines[] = {&reference_machine, &native_machine};
    vf2_i960_snapshot checkpoint;
    const vf2_native_runtime_state initial = *state;
    const unsigned frames = button == VF2_PLATFORM_BUTTON_PUNCH ? 12u :
                            button == VF2_PLATFORM_BUTTON_UP ? 6u :
                            button == VF2_PLATFORM_BUTTON_KICK ? 3u : 7u;
    uint32_t fighter = 0u, opponent = 0u, opponent_task = 0u;
    uint32_t action = 0u;
    uint8_t phase = 0u;

    vf2_i960_snapshot_init(&checkpoint);
    CHECK(vf2_i960_snapshot_capture(&checkpoint, reference_cpu,
                                    &reference_machine) == VF2_OK);
    if (failures != 0) goto done;
    initial_devices[0] = device[0];
    initial_devices[1] = device[1];
    CHECK(vf2_model2a_read_u32(&native_machine, 0x00500804u, &fighter) == VF2_OK);
    CHECK(vf2_model2a_read_u32(&native_machine, 0x00500808u, &opponent) == VF2_OK);
    CHECK(vf2_model2a_read_u32(&native_machine, 0x00500848u, &opponent_task) == VF2_OK);
    CHECK(vf2_model2a_read_u32(&native_machine, fighter + 0x1a8u, &action) == VF2_OK);
    CHECK((action & 0xffffu) == 0x0505u);

    for (unsigned f = 0u; f < frames && failures == 0; ++f) {
        if (f == 0u || f == 4u) {
            CHECK(vf2_model2a_set_input(machines[0], f == 0u ? button : 0u) == VF2_OK);
            CHECK(vf2_model2a_set_input(machines[1], f == 0u ? button : 0u) == VF2_OK);
        }
        CHECK(next_fight_frame(reference_cpu, native_cpu, state));
        CHECK(vf2_model2a_read(&native_machine, 0x00500030u, &phase, 1u) == VF2_OK);
        CHECK(phase == 9u);
        if (button == VF2_PLATFORM_BUTTON_PUNCH && f == 3u) {
            uint8_t decision = 0u;

            CHECK(vf2_model2a_read_u32(&native_machine, fighter + 0x1a8u, &action) == VF2_OK);
            CHECK((action & 0xffffu) == 0x0012u);
            CHECK(vf2_model2a_read(&native_machine, opponent_task + 0xa3u,
                                   &decision, 1u) == VF2_OK);
            CHECK(decision == 14u);
            CHECK(vf2_model2a_read_u32(&native_machine, opponent + 0x1a8u,
                                       &action) == VF2_OK);
            CHECK((action & 0xffffu) == 0x03bau);
        } else if (button == VF2_PLATFORM_BUTTON_UP && (f == 1u || f == 5u)) {
            CHECK(vf2_model2a_read_u32(&native_machine, fighter + 0x1a8u, &action) == VF2_OK);
            CHECK((action & 0xffffu) == (f == 1u ? 0x02d5u : 0x02d6u));
        } else if ((button == VF2_PLATFORM_BUTTON_LEFT ||
                    button == VF2_PLATFORM_BUTTON_RIGHT) && (f == 1u || f == 5u)) {
            const uint32_t walk = button == VF2_PLATFORM_BUTTON_LEFT ? 0x004bu : 0x004du;
            uint32_t position = 0u;

            CHECK(vf2_model2a_read_u32(&native_machine, fighter + 0x1a8u, &action) == VF2_OK);
            CHECK((action & 0xffffu) == (f == 1u ? walk : 0x0505u));
            CHECK(vf2_model2a_read_u32(&native_machine, fighter + 0x18u, &position) == VF2_OK);
            if (f == 5u) {
                /* Both means of horizontal movement change X in
                 * opposite directions from -1.0 on this fixture. */
                if (button == VF2_PLATFORM_BUTTON_LEFT) CHECK(position < 0xbf800000u);
                else CHECK(position > 0xbf800000u);
            }
        }
    }
    if (failures == 0) {
        printf("stage-two TGP diagnostic: %u live frames with CPU opponent "
               "enabled; %s matches the ROM\n", frames,
               button == VF2_PLATFORM_BUTTON_PUNCH ? "punch and CPU defense" :
               button == VF2_PLATFORM_BUTTON_UP ? "UP press and release" :
               button == VF2_PLATFORM_BUTTON_KICK ? "KICK input matching" :
               button == VF2_PLATFORM_BUTTON_LEFT ? "LEFT movement and stop" :
               "RIGHT movement and stop");
    }
    CHECK(vf2_i960_snapshot_restore(&checkpoint, reference_cpu, machines[0]) == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(&checkpoint, native_cpu, machines[1]) == VF2_OK);
    device[0] = initial_devices[0];
    device[1] = initial_devices[1];
    *state = initial;

done:
    vf2_i960_snapshot_destroy(&checkpoint);
}

/* Compare the native wrapper and pose in the original active match. */
static void check_stage_two_wrapper_prefix(vf2_i960_cpu *reference_cpu,
                                           vf2_i960_cpu *native_cpu,
                                           vf2_native_runtime_state *state,
                                           vf2_tgp_lle device[2])
{
    static vf2_tgp_lle saved_devices[2];
    const vf2_native_runtime_state saved_state = *state;
    vf2_i960_snapshot initial;
    vf2_native_differential_report report;
    uint64_t interpreted;

    vf2_i960_snapshot_init(&initial);
    CHECK(vf2_i960_snapshot_capture(&initial, reference_cpu, &reference_machine) == VF2_OK);
    if (failures != 0) goto done;
    saved_devices[0] = device[0];
    saved_devices[1] = device[1];
    CHECK(vf2_native_differential_run_until(
        &reference_machine, reference_cpu, &native_machine, native_cpu,
        state, 0x142f4u, 512u, &report) == VF2_OK);
    CHECK(report.reached_stop && report.diff.equal);

    if (failures == 0) {
        state->split_stage_two_wrapper = 1;
        interpreted = native_cpu->interpreted_instructions;
        CHECK(vf2_native_differential_run_until(
            &reference_machine, reference_cpu, &native_machine, native_cpu,
            state, 0x14388u, 3u, &report) == VF2_OK);
        CHECK(report.reached_stop && report.diff.equal);
        CHECK(report.reference_instructions_executed == 25u);
        CHECK(report.native_recovered_instructions == 25u);
        CHECK(native_cpu->interpreted_instructions == interpreted);
        if (failures == 0)
            printf("stage-two active wrapper: 25 C instructions through the first fighter call\n");

        if (failures == 0) {
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x1ab74u, 32u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
        }
        if (failures == 0) {
            interpreted = native_cpu->interpreted_instructions;
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x28274u, 2u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            CHECK(report.reference_instructions_executed >= 1000u);
            CHECK(native_cpu->interpreted_instructions == interpreted);
            if (failures == 0)
                printf("stage-two animation: %llu C instructions through a live keyframe curve\n",
                       (unsigned long long)report.reference_instructions_executed);
        }
        if (failures == 0) {
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x27d04u, 1u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            CHECK(report.reference_instructions_executed == 215u);
            CHECK(native_cpu->interpreted_instructions == interpreted);
        }
        if (failures == 0) {
            interpreted = native_cpu->interpreted_instructions;
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x14418u, 32u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            const uint64_t fallback = native_cpu->interpreted_instructions - interpreted;
            CHECK(fallback <= report.reference_instructions_executed);
            CHECK(report.reference_instructions_executed >= fallback + 1600u);
            if (failures == 0)
                printf("stage-two active wrapper: %llu C, %llu diagnostic instructions through the fighter pose\n",
                       (unsigned long long)(report.reference_instructions_executed - fallback),
                       (unsigned long long)fallback);
        }
        if (failures == 0) {
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x1d458u, 128u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
        }
        if (failures == 0) {
            interpreted = native_cpu->interpreted_instructions;
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x1f244u, 1u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            CHECK(report.reference_instructions_executed >= 190u);
            CHECK(native_cpu->interpreted_instructions == interpreted);
            if (failures == 0)
                printf("stage-two camera: %llu C instructions through both fighter focus points\n",
                       (unsigned long long)report.reference_instructions_executed);
        }
        if (failures == 0) {
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x1f4d8u, 1u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            CHECK(report.reference_instructions_executed >= 30u);
            CHECK(native_cpu->interpreted_instructions == interpreted);
        }
        if (failures == 0) {
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x1f5b8u, 1u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            CHECK(report.reference_instructions_executed >= 45u);
            CHECK(native_cpu->interpreted_instructions == interpreted);
        }
        if (failures == 0) {
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x1f6fcu, 1u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            CHECK(native_cpu->interpreted_instructions == interpreted);
        }
        if (failures == 0) {
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x1d4d8u, 3u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            CHECK(native_cpu->interpreted_instructions == interpreted);
        }
        if (failures == 0) {
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x1d660u, 1u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            CHECK(native_cpu->interpreted_instructions == interpreted);
        }
        if (failures == 0) {
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x10dccu, 1u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            CHECK(report.reference_instructions_executed > 8000u);
            CHECK(native_cpu->interpreted_instructions == interpreted);
            if (failures == 0)
                printf("stage-two camera: %llu C instructions in the scene pass\n",
                       (unsigned long long)report.reference_instructions_executed);
        }
        if (failures == 0) {
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x2b1f8u, 128u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
        }
        if (failures == 0) {
            interpreted = native_cpu->interpreted_instructions;
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x2b25cu, 1u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            CHECK(report.reference_instructions_executed == 790u);
            CHECK(native_cpu->interpreted_instructions == interpreted);
        }
        if (failures == 0) {
            CHECK(vf2_native_differential_run_until(
                &reference_machine, reference_cpu, &native_machine, native_cpu,
                state, 0x10dccu, 2u, &report) == VF2_OK);
            CHECK(report.reached_stop && report.diff.equal);
            CHECK(native_cpu->interpreted_instructions == interpreted);
            if (failures == 0)
                printf("stage-two HUD: event queue and %llu instruction handler path in C\n",
                       (unsigned long long)report.reference_instructions_executed);
        }
    }
    CHECK(vf2_i960_snapshot_restore(&initial, reference_cpu, &reference_machine) == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(&initial, native_cpu, &native_machine) == VF2_OK);
    device[0] = saved_devices[0];
    device[1] = saved_devices[1];
    *state = saved_state;

done:
    vf2_i960_snapshot_destroy(&initial);
}

/* Seed the native FIFO once from the same mid-match checkpoint as the
 * interpreter. Thereafter the two machines execute independent device
 * calls: only the comparison lane uses the dumped TGP program. */
static void check_stage_two_native_device(vf2_i960_cpu *reference_cpu, vf2_i960_cpu *native_cpu,
                                           vf2_tgp_lle device[2], int natural_round,
                                           int second_round)
{
    static vf2_tgp_fighter_device native;
    static vf2_tgp tables;
    vf2_model2a *machines[2] = {&reference_machine, &native_machine};
    vf2_i960_cpu *cores[2] = {reference_cpu, native_cpu};
    vf2_hybrid_frame_wait_state wait[2];
    uint32_t opponents[2] = {0u, 0u}, health[2] = {0u, 0u};
    unsigned frame = 0u;
    int reached_contact = 0, reached_result = 0, reached_round_two = 0;
    const unsigned budget = second_round ? 92000000u : (natural_round ? 52000000u : 4000000u);

    vf2_tgp_lle_detach(&native_machine);
    CHECK(vf2_tgp_initialize(&tables, device[0].tables, device[0].tables_size,
                             NULL, 0u) == VF2_OK);
    CHECK(vf2_tgp_fighter_attach(&native, &native_machine, &tables) == VF2_OK);
    if (failures != 0) goto cleanup;
    memcpy(native.affine.stack, device[0].data + 0x3a0u, sizeof(native.affine.stack));
    memcpy(native.affine.units, device[0].data + 0x220u, sizeof(native.affine.units));
    memcpy(native.affine.inner, device[0].data + 0x40u, sizeof(native.affine.inner));
    native.affine.depth = (device[0].data[0x3fu] - 0x1a0u) / 12u;
    native.affine.motion_cursor = device[0].data[0x3du] % VF2_TGP_AFFINE_MOTION_WORDS;

    for (unsigned side = 0u; side < 2u; ++side) {
        uint32_t player = 0u;

        CHECK(vf2_model2a_read_u32(machines[side], 0x00500804u, &player) == VF2_OK);
        CHECK(vf2_model2a_read_u32(machines[side], 0x00500808u, &opponents[side]) == VF2_OK);
        if (!natural_round) {
            CHECK(vf2_model2a_write_u32(machines[side], player + 0x18u, 0xbe4ccccdu) == VF2_OK);
            CHECK(vf2_model2a_write_u32(machines[side], opponents[side] + 0x18u, 0x3e4ccccdu) == VF2_OK);
        }
        CHECK(vf2_hybrid_frame_wait_initialize(&wait[side], 4u) == VF2_OK);
    }
    for (unsigned n = 0u; failures == 0 && n < budget; ++n) {
        vf2_hybrid_frame_wait_report events[2];

        for (unsigned side = 0u; side < 2u; ++side)
            CHECK(vf2_hybrid_frame_wait_observe(machines[side], cores[side], &wait[side],
                                               &events[side]) == VF2_OK);
        CHECK(events[0].interrupt_injected == events[1].interrupt_injected);
        if (events[0].interrupt_injected) continue;
        if (reference_cpu->ip == PHASE16_RETURN) {
            uint32_t input;

            if (natural_round) {
                uint8_t phases[2] = {0u, 0u};

                for (unsigned side = 0u; side < 2u; ++side)
                    CHECK(vf2_model2a_read(machines[side], 0x00500030u, &phases[side], 1u) == VF2_OK);
                CHECK(phases[0] == phases[1]);
                if (phases[0] == 17u) {
                    reached_result = 1;
                    if (!second_round) break;
                }
                if (reached_result && phases[0] == 9u) {
                    reached_round_two = 1;
                    break;
                }
                input = frame % 20u < 6u ? VF2_PLATFORM_BUTTON_KICK :
                    ((frame / 45u) % 2u ? VF2_PLATFORM_BUTTON_LEFT : VF2_PLATFORM_BUTTON_RIGHT);
            } else {
                input = (frame >= 12u && (frame - 12u) % 20u < 5u) ? VF2_PLATFORM_BUTTON_KICK : 0u;
            }
            for (unsigned side = 0u; side < 2u; ++side)
                CHECK(vf2_model2a_set_input(machines[side], input) == VF2_OK);
            ++frame;
        }
        if (!natural_round && frame == 28u && reference_cpu->ip == 0x221e8u) reached_contact = 1;
        if (reached_contact && reference_cpu->ip == 0x10dccu) break;
        for (unsigned side = 0u; side < 2u; ++side)
            CHECK(vf2_i960_step(cores[side], machines[side], NULL) == VF2_OK);
        CHECK(native.error == VF2_OK);
        CHECK(reference_cpu->ip == native_cpu->ip);
        CHECK(memcmp(reference_cpu->registers, native_cpu->registers,
                     sizeof(reference_cpu->registers)) == 0);
        if (failures != 0)
            fprintf(stderr, "stage-two native TGP: frame %u step %u opcode %02x "
                            "after %zu commands, reference %x native %x (%s)\n",
                    frame, n, native.opcode, native.commands, reference_cpu->ip, native_cpu->ip,
                    vf2_status_string(native.error));
    }
    CHECK(natural_round ? reached_result && frame >= 900u && (!second_round || reached_round_two)
                        : frame == 28u && reached_contact && native_cpu->ip == 0x10dccu);
    CHECK(native.commands >= 24000u && native.pending == 0 && native.error == VF2_OK);
    for (unsigned side = 0u; side < 2u; ++side) {
        uint32_t target = opponents[side];

        if (natural_round) {
            CHECK(vf2_model2a_read_u32(machines[side], 0x00500804u, &target) == VF2_OK);
            CHECK(vf2_model2a_read_u32(machines[side], opponents[side] + 0x1acu, &health[side]) == VF2_OK);
            CHECK((health[side] & 0xffffu) == 176u);
        }
        CHECK(vf2_model2a_read_u32(machines[side], target + 0x1acu, &health[side]) == VF2_OK);
        CHECK((health[side] & 0xffffu) == (second_round ? 176u : (natural_round ? 142u : 131u)));
    }
    if (failures == 0)
        printf("stage-two native TGP: %zu C commands across %u frames, %s health %u/%u\n",
               native.commands, frame, second_round ? "second round, player" :
               (natural_round ? "round result, player" : "opponent"),
               health[0] & 0xffffu, health[1] & 0xffffu);

cleanup:
    vf2_tgp_fighter_detach(&native);
    CHECK(vf2_tgp_lle_attach(&device[1], &native_machine) == VF2_OK);
}

static void check_stage_two_landed_kick(vf2_i960_cpu *reference_cpu,
                                        vf2_i960_cpu *native_cpu,
                                        vf2_native_runtime_state *state,
                                        vf2_tgp_lle device[2])
{
    static vf2_tgp_lle initial_devices[2];
    vf2_i960_snapshot initial;
    vf2_i960_snapshot collision;
    vf2_hybrid_frame_wait_state wait;
    static vf2_test_tgp_collision_oracle pose_probe, native_contact;
    const vf2_native_runtime_state saved_state = *state;
    vf2_native_differential_report report;
    unsigned frame = 0u;
    uint32_t player = 0u, opponent = 0u, health = 0u;
    uint8_t phase = 0u;

    vf2_i960_snapshot_init(&initial);
    vf2_i960_snapshot_init(&collision);
    CHECK(vf2_i960_snapshot_capture(&initial, reference_cpu, &reference_machine) == VF2_OK);
    if (failures != 0) goto done;
    initial_devices[0] = device[0];
    initial_devices[1] = device[1];
    CHECK(vf2_model2a_read_u32(&reference_machine, 0x00500804u, &player) == VF2_OK);
    CHECK(vf2_model2a_read_u32(&reference_machine, 0x00500808u, &opponent) == VF2_OK);
    CHECK(vf2_model2a_write_u32(&reference_machine, player + 0x18u,
                                UINT32_C(0xbe4ccccd)) == VF2_OK);
    CHECK(vf2_model2a_write_u32(&reference_machine, opponent + 0x18u,
                                UINT32_C(0x3e4ccccd)) == VF2_OK);
    CHECK(vf2_hybrid_frame_wait_initialize(&wait, 4u) == VF2_OK);
    CHECK(vf2_test_tgp_collision_oracle_start(&pose_probe, &device[0]) == VF2_OK);

    for (unsigned step = 0u; failures == 0 && step < 4000000u; ++step) {
        vf2_hybrid_frame_wait_report wait_report;

        CHECK(vf2_hybrid_frame_wait_observe(&reference_machine, reference_cpu,
                                           &wait, &wait_report) == VF2_OK);
        if (wait_report.interrupt_injected) continue;
        if (frame == 28u && reference_cpu->ip == 0x221e8u) break;
        if (reference_cpu->ip == PHASE16_RETURN) {
            const uint32_t input = (frame >= 12u && (frame - 12u) % 20u < 5u)
                ? VF2_PLATFORM_BUTTON_KICK : 0u;
            CHECK(vf2_model2a_read(&reference_machine, 0x00500030u, &phase, 1u) == VF2_OK);
            CHECK(phase == 9u && frame < 28u);
            CHECK(vf2_model2a_set_input(&reference_machine, input) == VF2_OK);
            ++frame;
        }
        CHECK(vf2_i960_step(reference_cpu, &reference_machine, NULL) == VF2_OK);
    }
    CHECK(pose_probe.comparison == VF2_OK);
    CHECK(pose_probe.area_tables >= 27u && pose_probe.area_tables == pose_probe.relative_tables);
    CHECK(pose_probe.points[0] == 30u * (pose_probe.area_tables + 1u));
    CHECK(pose_probe.points[1] == 30u * (pose_probe.area_tables + 1u));
    if (failures == 0) {
        printf("stage-two TGP collision pose: %zu/%zu points and %zu relative/area tables "
               "match (0x38/0x39/0x3e/0x3a)\n", pose_probe.points[0],
               pose_probe.points[1], pose_probe.area_tables);
    }
    CHECK(frame == 28u && reference_cpu->ip == 0x221e8u);
    CHECK(vf2_model2a_read_u32(&reference_machine, opponent + 0x1acu, &health) == VF2_OK);
    CHECK((health & 0xffffu) == 176u);
    if (failures == 0) {
        CHECK(vf2_i960_snapshot_capture(&collision, reference_cpu,
                                        &reference_machine) == VF2_OK);
        CHECK(vf2_i960_snapshot_restore(&collision, native_cpu, &native_machine) == VF2_OK);
        device[1] = device[0];
        CHECK(vf2_tgp_lle_attach(&device[1], &native_machine) == VF2_OK);
        CHECK(vf2_test_tgp_collision_oracle_replace_narrow(&native_contact, &device[1]) == VF2_OK);
    }
    if (failures == 0) {
        const uint64_t interpreted = native_cpu->interpreted_instructions;

        CHECK(vf2_native_differential_run_until(
            &reference_machine, reference_cpu, &native_machine, native_cpu,
            state, UINT32_C(0x00010dcc), 3u, &report) == VF2_OK);
        CHECK(report.reached_stop && report.diff.equal);
        CHECK(report.reference_instructions_executed == UINT64_C(9186));
        CHECK(report.native_recovered_instructions == UINT64_C(9186));
        CHECK(native_cpu->interpreted_instructions == interpreted);
        CHECK(vf2_model2a_read_u32(&native_machine, opponent + 0x1acu, &health) == VF2_OK);
        CHECK((health & 0xffffu) == 131u);
        if (failures == 0)
            printf("stage-two close-range kick: 9186 C instructions match "
                   "through contact (native 0x3b); opponent health 176 -> 131 with AI enabled\n");
        else
            fprintf(stderr, "stage-two hit: ref %x C %x instr %llu %s @%zx "
                            "expected %x actual %x\n",
                    report.final_reference_address, report.final_native_address,
                    (unsigned long long)report.reference_instructions_executed,
                    report.diff.component, report.diff.first_offset,
                    (unsigned)report.diff.expected_value, (unsigned)report.diff.actual_value);
    }
    vf2_test_tgp_collision_oracle_finish(&pose_probe);
    vf2_test_tgp_collision_oracle_finish(&native_contact);
    CHECK(native_contact.comparison == VF2_OK && native_contact.replacement_remaining == 0u);
    CHECK(native_contact.narrow_tables == 1u && native_contact.narrow_hits == 2u);
    CHECK(pose_probe.comparison == VF2_OK);
    CHECK(pose_probe.narrow_tables >= 1u && pose_probe.narrow_hits >= 2u);
    CHECK(pose_probe.affine_checks >= 900u && pose_probe.affine_chained >= 400u);
    if (failures == 0)
        printf("stage-two TGP affine: %zu commands match, %zu chained, %zu native pose inputs\n",
               pose_probe.affine_checks, pose_probe.affine_chained, pose_probe.affine_pose_points);
    if (failures == 0)
        printf("stage-two TGP contact: %zu narrow tables and %zu contacts match (0x3b)\n",
               pose_probe.narrow_tables, pose_probe.narrow_hits);
    CHECK(vf2_i960_snapshot_restore(&initial, reference_cpu, &reference_machine) == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(&initial, native_cpu, &native_machine) == VF2_OK);
    device[0] = initial_devices[0];
    device[1] = initial_devices[1];
    if (failures == 0) {
        const int second_round = getenv("VF2_STAGE_TWO_SECOND_ROUND") != NULL;
        const int natural_round = second_round || getenv("VF2_STAGE_TWO_FULL_ROUND") != NULL;

        check_stage_two_native_device(reference_cpu, native_cpu, device, 0, 0);
        CHECK(vf2_i960_snapshot_restore(&initial, reference_cpu, &reference_machine) == VF2_OK);
        CHECK(vf2_i960_snapshot_restore(&initial, native_cpu, &native_machine) == VF2_OK);
        device[0] = initial_devices[0];
        device[1] = initial_devices[1];
        if (natural_round && failures == 0)
            check_stage_two_native_device(reference_cpu, native_cpu, device, 1, second_round);
        CHECK(vf2_i960_snapshot_restore(&initial, reference_cpu, &reference_machine) == VF2_OK);
        CHECK(vf2_i960_snapshot_restore(&initial, native_cpu, &native_machine) == VF2_OK);
        device[0] = initial_devices[0];
        device[1] = initial_devices[1];
    }
    *state = saved_state;

done:
    vf2_i960_snapshot_destroy(&collision);
    vf2_i960_snapshot_destroy(&initial);
}

/* Translate only the semantic state used by the native FIFO, not the
 * interpreter's execution state or the C layout of its checkpoint. */
static int seed_affine(vf2_tgp_affine_state *seed, const vf2_tgp_lle *source)
{
    const uint32_t pointer = source->data[0x3fu];
    if (pointer < 0x1a0u || (pointer - 0x1a0u) % 12u != 0u ||
        (pointer - 0x1a0u) / 12u >= VF2_TGP_AFFINE_STACK_DEPTH)
        return 0;
    memcpy(seed->stack, source->data + 0x3a0u, sizeof(seed->stack));
    memcpy(seed->units, source->data + 0x220u, sizeof(seed->units));
    memcpy(seed->inner, source->data + 0x40u, sizeof(seed->inner));
    seed->depth = (pointer - 0x1a0u) / 12u;
    seed->motion_cursor = source->data[0x3du] % VF2_TGP_AFFINE_MOTION_WORDS;
    return 1;
}

static int synchronize_motion_seed(vf2_tgp_affine_state *seed, vf2_model2a *machine)
{
    uint8_t writer = 0u;
    if (vf2_model2a_read(machine, 0x5001e4u, &writer, 1u) != VF2_OK || (writer & 3u))
        return 0;
    /* The FIFO is drained at the scheduler boundary. The CPU opening has
     * advanced the motion ring since the fighter-select device checkpoint. */
    seed->motion_cursor = writer / 4u;
    return 1;
}

static void export_stage_two_fixture(const vf2_i960_cpu *reference_cpu,
                                     const vf2_tgp_lle *device)
{
    char cpu_file[4096], seed_file[4096];
    vf2_tgp_affine_state seed = {0};
    vf2_i960_snapshot opening;
    int nc, ns;
    if (!stage_two_export_prefix) return;
    nc = snprintf(cpu_file, sizeof(cpu_file), "%s.vf2snap", stage_two_export_prefix);
    ns = snprintf(seed_file, sizeof(seed_file), "%s.vf2aff", stage_two_export_prefix);
    CHECK(nc > 0 && ns > 0 && (size_t)nc < sizeof(cpu_file) && (size_t)ns < sizeof(seed_file));
    CHECK(seed_affine(&seed, device));
    CHECK(synchronize_motion_seed(&seed, &reference_machine));
    if (failures != 0) return;
    vf2_i960_snapshot_init(&opening);
    CHECK(vf2_i960_snapshot_capture(&opening, reference_cpu, &reference_machine) == VF2_OK);
    if (failures == 0)
        CHECK(vf2_i960_snapshot_write_file(&opening, cpu_file) == VF2_OK);
    vf2_i960_snapshot_destroy(&opening);
    if (failures == 0)
        CHECK(vf2_tgp_affine_seed_write(&seed, seed_file) == VF2_OK);
    if (failures == 0) {
        stage_two_fixture_exported = 1;
        printf("Local Stage 2 opening: %s + %s\n", cpu_file, seed_file);
    }
}

/* Start at the original Stage 2 opening, never with a modified fighter.
 * Seed only the native device's affine registers from the booted fixture.
 * Reject interpreter calls so a successful route cannot hide a fallback. */
static void check_stage_two_strict_route(const vf2_i960_cpu *reference_cpu,
                                          vf2_i960_cpu *native_cpu,
                                          vf2_tgp_lle devices[2], unsigned route)
{
    static vf2_tgp_fighter_device fighter_device;
    static vf2_tgp tables;
    vf2_i960_snapshot opening;
    vf2_native_runtime_state state;
    uint64_t interpreted_before;
    const uint32_t saved_input = native_machine.input;
    const int synchronized = route >= 3u;
    const int winning = route == 4u;
    const unsigned synchronized_frames = 6120u;
    const int saved_geometry_ports = native_machine.geometry_function_ports;
    const char *const name = route == 0u ? "idle" : route == 1u ? "kick" :
                       route == 2u ? "advance-kick" : winning ? "synchronized kick-to-punch" : "synchronized opening kick";
    unsigned saw_hit_reaction = 0u;
    unsigned saw_ground_recovery = 0u;
    unsigned saw_simultaneous_contact = 0u;
    unsigned frame = 0u;
    unsigned results = 0u;
    uint8_t phase = 0u, last_phase = 0u, stage = 0u;
    vf2_status status = VF2_OK;

    vf2_i960_snapshot_init(&opening);
    CHECK(vf2_i960_snapshot_capture(&opening, reference_cpu, &reference_machine) == VF2_OK);
    CHECK(vf2_native_runtime_initialize(&state, 4u) == VF2_OK);
    if (failures != 0) goto done;
    vf2_tgp_lle_detach(&native_machine);
    CHECK(vf2_tgp_initialize(&tables, devices[0].tables, devices[0].tables_size, NULL, 0u)
          == VF2_OK);
    CHECK(vf2_tgp_fighter_attach(&fighter_device, &native_machine, &tables) == VF2_OK);
    if (failures != 0) goto restore;
    CHECK(seed_affine(&fighter_device.affine, &devices[0]));
    if (failures != 0) goto restore;

    if (synchronized) {
        CHECK(synchronize_motion_seed(&fighter_device.affine, &native_machine));
        native_machine.geometry_function_ports = 1;
    }

    interpreted_before = native_cpu->interpreted_instructions;
    native_cpu->forbid_interpreter = 1;
    state.split_stage_two_wrapper = 1;
    const unsigned frame_limit = synchronized ? synchronized_frames + 2u : 2400u;
    for (unsigned blocks = 0u; blocks < 2200000u && frame < frame_limit; ++blocks) {
        if (native_cpu->ip == PHASE16_RETURN) {
            uint32_t buttons = 0u;
            if ((route == 1u || synchronized) && frame % 20u < 6u) buttons = VF2_PLATFORM_BUTTON_KICK;
            if (route == 2u) {
                if (frame % 40u < 10u) buttons = VF2_PLATFORM_BUTTON_RIGHT;
                else if (frame % 40u < 18u) buttons = VF2_PLATFORM_BUTTON_KICK;
            }
            /* The timed punch burst interrupts the opponent's tiebreak
             * comeback. Keep the loss route as a separate regression. */
            if (winning && frame >= 5320u && frame < 5465u &&
                (frame - 5320u) % 10u < 3u)
                buttons = VF2_PLATFORM_BUTTON_PUNCH;
            ++frame;
            CHECK(vf2_model2a_read(&native_machine, 0x500054u, &stage, 1u) == VF2_OK);
            CHECK(vf2_model2a_read(&native_machine, 0x500030u, &phase, 1u) == VF2_OK);
            if (phase == 17u && last_phase != phase) ++results;
            if (stage != 2u || failures != 0 || (synchronized && frame > synchronized_frames)) break;
            last_phase = phase;
            CHECK(vf2_model2a_set_input(&native_machine, buttons) == VF2_OK);
        }
        saw_hit_reaction |= native_cpu->ip == 0x15730u;
        saw_ground_recovery |= native_cpu->ip == 0x15d9cu;
        saw_simultaneous_contact |= native_cpu->ip == 0x2223cu &&
            native_cpu->registers[16] != 0u && native_cpu->registers[6] != 0u;
        status = vf2_native_runtime_step(&native_machine, native_cpu, &state, NULL);
        if (status != VF2_OK || fighter_device.error != VF2_OK) break;
    }
    uint8_t winner = 0xffu, own_side = 0xffu;
    if (winning) {
        CHECK(vf2_model2a_read(&native_machine, 0x50004eu, &winner, 1u) == VF2_OK);
        CHECK(vf2_model2a_read(&native_machine, 0x50004cu, &own_side, 1u) == VF2_OK);
    }
    const int completed = winning ?
        stage == 3u && phase == 0u && results == 3u && winner == own_side :
        synchronized ?
        frame == synchronized_frames + 1u && stage == 2u && phase == 17u && results == 3u &&
        saw_hit_reaction && saw_ground_recovery && saw_simultaneous_contact :
        stage == 3u && results >= 2u;
    if (!completed || status != VF2_OK || fighter_device.error != VF2_OK) {
        fprintf(stderr, "strict Stage 2: route=%s frame=%u ip=%x phase=%u status=%d tgp=%d\n",
                name, frame, native_cpu->ip, phase,
                (int)status, (int)fighter_device.error);
    }
    CHECK(status == VF2_OK && fighter_device.error == VF2_OK);
    CHECK(completed);
    CHECK(native_cpu->interpreted_instructions == interpreted_before);
    if (failures == 0) {
        printf("strict Stage 2: %s %s after %u frames, zero interpreter instructions\n",
               name, synchronized && !winning ? "completes three rounds and the post-match camera sequence" : "reaches Stage 3",
               synchronized ? frame - 1u : frame);
    }

restore:
    native_machine.geometry_function_ports = saved_geometry_ports;
    vf2_tgp_fighter_detach(&fighter_device);
    CHECK(vf2_model2a_set_input(&native_machine, saved_input) == VF2_OK);
    CHECK(vf2_i960_snapshot_restore(&opening, native_cpu, &native_machine) == VF2_OK);
    CHECK(vf2_tgp_lle_attach(&devices[1], &native_machine) == VF2_OK);
done:
    vf2_i960_snapshot_destroy(&opening);
}

/* The short no-device test above has a stale sphere table. This independent
 * diagnostic enables the tool-only TGP after stage-2 initialization, using
 * the booted device from fighter select. The CPU reached this checkpoint
 * without that device, so this is not a full hardware match from reset. */
static void check_stage_two_with_tgp(vf2_i960_cpu *reference_cpu,
                                     vf2_i960_cpu *native_cpu,
                                     vf2_native_runtime_state *state,
                                     const char *rom_directory,
                                     const char *select_fixture)
{
    static vf2_tgp_lle device[2];
    vf2_model2a *machines[] = {&reference_machine, &native_machine};
    vf2_hybrid_frame_wait_state wait;
    vf2_native_differential_report report;
    uint8_t *tables = NULL;
    size_t tables_size = 0u;
    char sidecar[4096];
    unsigned frame;
    unsigned live_frames = 0u;
    uint8_t phase = 0u;
    uint32_t opponent = 0u;
    uint32_t flags = 0u;
    const int length = snprintf(sidecar, sizeof(sidecar), "%s.tgp", select_fixture);

    if (length < 0 || (size_t)length >= sizeof(sidecar) ||
        vf2_romset_build_region(rom_directory, VF2_REGION_COPRO_TGP_TABLES,
                                &tables, &tables_size) != VF2_OK) {
        printf("stage-two TGP diagnostic skipped: device tables unavailable\n");
        free(tables);
        return;
    }
    for (unsigned i = 0; i < 2u; ++i) {
        vf2_tgp_lle_init(&device[i], tables, tables_size);
        if (vf2_tgp_lle_read_file(&device[i], sidecar) != VF2_OK) {
            printf("stage-two TGP diagnostic skipped: missing fixture sidecar\n");
            goto cleanup_tgp;
        }
        CHECK(vf2_tgp_lle_attach(&device[i], machines[i]) == VF2_OK);
        if (failures != 0) goto cleanup_tgp;
    }
    export_stage_two_fixture(reference_cpu, &device[0]);
    for (unsigned route = 0u; route < 5u && failures == 0; ++route)
        check_stage_two_strict_route(reference_cpu, native_cpu, device, route);
    if (failures != 0) goto cleanup_tgp;
    for (frame = 0u; frame < 240u; ++frame) {
        CHECK(vf2_model2a_read(&native_machine, UINT32_C(0x00500030),
                               &phase, sizeof(phase)) == VF2_OK);
        if (phase == 9u || failures != 0) break;
        if (!next_fight_frame(reference_cpu, native_cpu, state)) {
            CHECK(0);
            goto cleanup_tgp;
        }
    }
    CHECK(phase == 9u);
    CHECK(vf2_model2a_read_u32(&native_machine, UINT32_C(0x00500808),
                               &opponent) == VF2_OK);
    CHECK(vf2_model2a_read_u32(&native_machine, opponent, &flags) == VF2_OK);
    CHECK((flags & (UINT32_C(1) << 5u)) == 0u);
    if (failures != 0) goto cleanup_tgp;

    check_stage_two_wrapper_prefix(reference_cpu, native_cpu, state, device);
    if (failures != 0) goto cleanup_tgp;
    check_stage_two_landed_kick(reference_cpu, native_cpu, state, device);
    if (failures != 0) goto cleanup_tgp;
    check_stage_two_active_opponent(reference_cpu, native_cpu, state, device,
                                    VF2_PLATFORM_BUTTON_PUNCH);
    if (failures != 0) goto cleanup_tgp;
    check_stage_two_active_opponent(reference_cpu, native_cpu, state, device,
                                    VF2_PLATFORM_BUTTON_KICK);
    if (failures != 0) goto cleanup_tgp;
    check_stage_two_active_opponent(reference_cpu, native_cpu, state, device,
                                    VF2_PLATFORM_BUTTON_UP);
    if (failures != 0) goto cleanup_tgp;
    check_stage_two_active_opponent(reference_cpu, native_cpu, state, device,
                                    VF2_PLATFORM_BUTTON_LEFT);
    if (failures != 0) goto cleanup_tgp;
    check_stage_two_active_opponent(reference_cpu, native_cpu, state, device,
                                    VF2_PLATFORM_BUTTON_RIGHT);
    if (failures != 0) goto cleanup_tgp;

    /* The first live sweep starts the side tasks. The second already
     * enters their per-frame bodies. Follow the CPU opponent through
     * its observation pass before running the original decision tree. */
    CHECK(next_fight_frame(reference_cpu, native_cpu, state));
    CHECK(vf2_native_differential_run_until(
        &reference_machine, reference_cpu, &native_machine, native_cpu,
        state, UINT32_C(0x0003d44c), 6u, &report) == VF2_OK);
    CHECK(report.reached_stop && report.diff.equal);
    CHECK(report.reference_instructions_executed == UINT64_C(136));
    CHECK(report.native_recovered_instructions == UINT64_C(136));
    if (failures != 0) goto cleanup_tgp;

    {
        const uint64_t interpreted = native_cpu->interpreted_instructions;

        CHECK(vf2_native_differential_run_until(
            &reference_machine, reference_cpu, &native_machine, native_cpu,
            state, UINT32_C(0x0003d678), 1u, &report) == VF2_OK);
        CHECK(report.reached_stop && report.diff.equal);
        CHECK(report.reference_instructions_executed == UINT64_C(34));
        CHECK(report.native_recovered_instructions == UINT64_C(34));
        CHECK(native_cpu->interpreted_instructions == interpreted);
        if (failures != 0) goto cleanup_tgp;
    }
    {
        const uint64_t interpreted = native_cpu->interpreted_instructions;

        CHECK(vf2_native_differential_run_until(
            &reference_machine, reference_cpu, &native_machine, native_cpu,
            state, UINT32_C(0x0003d52c), 2u, &report) == VF2_OK);
        CHECK(report.reached_stop && report.diff.equal);
        CHECK(native_cpu->interpreted_instructions == interpreted);
        if (failures == 0) {
            printf("stage-two AI: %llu native instructions in the opponent's observation pass\n",
                   (unsigned long long)report.reference_instructions_executed);
        } else {
            fprintf(stderr, "AI observations: %zu blocks, ref %x, C %x "
                            "state %s @%zx expected %x actual %x\n",
                    report.blocks_compared, report.final_reference_address,
                    report.final_native_address, report.diff.component,
                    report.diff.first_offset,
                    (unsigned)report.diff.expected_value,
                    (unsigned)report.diff.actual_value);
            goto cleanup_tgp;
        }
    }
    /* Continue the original to the 30th fight handler. Lockstep
     * already covered two fight boundaries before the AI task. Park
     * at the scheduler entry immediately after the 30th handler. */
    CHECK(vf2_hybrid_frame_wait_initialize(&wait, 4u) == VF2_OK);
    live_frames = 2u;
    for (unsigned step = 0u; failures == 0 && step < 4000000u; ++step) {
        vf2_hybrid_frame_wait_report wait_report;

        if (live_frames == 30u && reference_cpu->ip == PHASE16_RETURN) break;
        CHECK(vf2_hybrid_frame_wait_observe(&reference_machine, reference_cpu,
                                           &wait, &wait_report) == VF2_OK);
        if (wait_report.interrupt_injected) continue;
        if (reference_cpu->ip == UINT32_C(0x0000e474)) {
            CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x00500030),
                                   &phase, sizeof(phase)) == VF2_OK);
            CHECK(phase == 9u);
            ++live_frames;
        }
        CHECK(vf2_i960_step(reference_cpu, &reference_machine, NULL) == VF2_OK);
    }
    CHECK(live_frames == 30u && reference_cpu->ip == PHASE16_RETURN);
    CHECK(device[0].unimplemented == 0u && device[1].unimplemented == 0u);
    if (failures == 0) {
        printf("stage-two TGP diagnostic: 30 consecutive reference fight "
               "frames; native lockstep through opponent observations to "
               "the character decision at 0x3d52c\n");
        static vf2_tgp_lle checkpoint_device;
        vf2_i960_snapshot checkpoint;

        vf2_i960_snapshot_init(&checkpoint);
        CHECK(vf2_i960_snapshot_capture(&checkpoint, reference_cpu,
                                        &reference_machine) == VF2_OK);
        checkpoint_device = device[0];
        if (failures == 0) {
            check_stage_two_human_input(reference_cpu, native_cpu, state, device,
                                        VF2_PLATFORM_BUTTON_UP);
        }
        if (failures == 0) {
            CHECK(vf2_i960_snapshot_restore(&checkpoint, reference_cpu,
                                            &reference_machine) == VF2_OK);
            device[0] = checkpoint_device;
            if (failures == 0) {
                check_stage_two_human_input(reference_cpu, native_cpu, state, device,
                                            VF2_PLATFORM_BUTTON_PUNCH);
            }
        }
        vf2_i960_snapshot_destroy(&checkpoint);
    }

cleanup_tgp:
    vf2_tgp_lle_detach(&reference_machine);
    vf2_tgp_lle_detach(&native_machine);
    free(tables);
}

/* Advance from the natural win into the phase-zero setup without an
 * interpreter handoff until the synchronous fighter bootstraps. */
static void check_stage_two_setup(vf2_i960_cpu *reference_cpu,
                                  vf2_i960_cpu *native_cpu,
                                  vf2_native_runtime_state *state,
                                  const char *rom_directory,
                                  const char *select_fixture)
{
    vf2_native_differential_report dispatch;
    vf2_native_differential_report fighter;
    vf2_native_differential_report setup_tail;
    vf2_i960_snapshot_diff diff;
    vf2_native_differential_step_report step;
    uint32_t flags = 0u;
    uint64_t before = 0u;
    uint64_t interpreted = 0u;
    uint8_t phase = 0u;
    uint8_t stage = 0u;

    interpreted = native_cpu->interpreted_instructions;
    CHECK(vf2_native_differential_run_until(
        &reference_machine, reference_cpu, &native_machine, native_cpu,
        state, UINT32_C(0x0000d4ac), 2u, &dispatch) == VF2_OK);
    CHECK(dispatch.reached_stop && dispatch.diff.equal);
    CHECK(dispatch.blocks_compared == 2u);
    CHECK(dispatch.reference_instructions_executed == UINT64_C(286));
    CHECK(native_cpu->interpreted_instructions == interpreted);
    if (failures != 0) {
        fprintf(stderr, "stage-two dispatch: entry=0x%x ref=0x%x native=0x%x "
                        "%s offset=%zu expected=0x%x actual=0x%x steps=%llu\n",
                dispatch.last_step.entry_address, dispatch.final_reference_address,
                dispatch.final_native_address, dispatch.diff.component,
                dispatch.diff.first_offset, dispatch.diff.expected_value,
                dispatch.diff.actual_value,
                (unsigned long long)dispatch.reference_instructions_executed);
        return;
    }

    /* Reject the unported bit-21 route without moving CPU or machine. */
    before = native_cpu->executed_instructions;
    CHECK(vf2_model2a_read_u32(&reference_machine, UINT32_C(0x00500068),
                               &flags) == VF2_OK);
    CHECK(vf2_model2a_write_u32(&reference_machine, UINT32_C(0x00500068),
                                flags | (UINT32_C(1) << 21u)) == VF2_OK);
    CHECK(vf2_model2a_write_u32(&native_machine, UINT32_C(0x00500068),
                                flags | (UINT32_C(1) << 21u)) == VF2_OK);
    CHECK(vf2_native_runtime_step(&native_machine, native_cpu, state, NULL) ==
          VF2_ERROR_UNSUPPORTED);
    CHECK(native_cpu->executed_instructions == before);
    CHECK(vf2_i960_compare_live_state(reference_cpu, &reference_machine,
                                      native_cpu, &native_machine, &diff) ==
          VF2_OK && diff.equal);
    CHECK(vf2_model2a_write_u32(&reference_machine, UINT32_C(0x00500068),
                                flags) == VF2_OK);
    CHECK(vf2_model2a_write_u32(&native_machine, UINT32_C(0x00500068),
                                flags) == VF2_OK);
    if (failures != 0) {
        return;
    }

    interpreted = native_cpu->interpreted_instructions;
    CHECK(vf2_native_differential_step(&reference_machine, reference_cpu,
                                      &native_machine, native_cpu, state,
                                      &step) == VF2_OK);
    CHECK(step.matched);
    CHECK(step.reference_instructions_executed == UINT64_C(116));
    CHECK(step.native_recovered_instructions == UINT64_C(116));
    CHECK(native_cpu->ip == UINT32_C(0x00013f08));
    CHECK(native_cpu->interpreted_instructions == interpreted);
    if (!step.matched) {
        fprintf(stderr, "stage-two prefix: %s offset=%zu expected=0x%x "
                        "actual=0x%x\n",
                step.diff.component, step.diff.first_offset,
                step.diff.expected_value, step.diff.actual_value);
    }
    if (failures != 0) {
        return;
    }
    printf("native-select-lockstep: 116 native instructions of "
           "ROUND_MASK_INT match through the first fighter call\n");

    /* Reuse the native fighter blocks without using the scheduler-owned
     * task completion or running any interpretive continuation. */
    CHECK(vf2_native_differential_run_until(
        &reference_machine, reference_cpu, &native_machine, native_cpu,
        state, UINT32_C(0x000143fc), 6u, &fighter) == VF2_OK);
    CHECK(fighter.reached_stop && fighter.diff.equal);
    CHECK(fighter.blocks_compared == 6u);
    CHECK(fighter.reference_instructions_executed == UINT64_C(11870));
    CHECK(native_cpu->interpreted_instructions == interpreted);
    if (failures != 0) {
        fprintf(stderr, "stage-two first fighter: entry=0x%x ref=0x%x native=0x%x "
                        "%s offset=%zu expected=0x%x actual=0x%x steps=%llu\n",
                fighter.last_step.entry_address, fighter.final_reference_address,
                fighter.final_native_address, fighter.diff.component,
                fighter.diff.first_offset, fighter.diff.expected_value,
                fighter.diff.actual_value,
                (unsigned long long)fighter.reference_instructions_executed);
        return;
    }
    printf("native-select-lockstep: 11870 native instructions through "
           "the first fighter bootstrap to 0x143fc\n");

    CHECK(vf2_native_differential_run_until(
        &reference_machine, reference_cpu, &native_machine, native_cpu,
        state, PHASE16_RETURN, 96u, &setup_tail) == VF2_OK);
    CHECK(setup_tail.reached_stop && setup_tail.diff.equal);
    CHECK(setup_tail.reference_instructions_executed == UINT64_C(109278));
    CHECK(setup_tail.native_recovered_instructions == UINT64_C(109278));
    CHECK(native_cpu->interpreted_instructions == interpreted);
    if (failures != 0) {
        fprintf(stderr, "stage-two phase zero: entry=0x%x ref=0x%x native=0x%x "
                        "%s offset=%zu expected=0x%x actual=0x%x steps=%llu\n",
                setup_tail.last_step.entry_address, setup_tail.final_reference_address,
                setup_tail.final_native_address, setup_tail.diff.component,
                setup_tail.diff.first_offset, setup_tail.diff.expected_value,
                setup_tail.diff.actual_value,
                (unsigned long long)setup_tail.reference_instructions_executed);
        return;
    }
    CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x00500030),
                           &phase, sizeof(phase)) == VF2_OK && phase == 1u);
    CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x00500054),
                           &stage, sizeof(stage)) == VF2_OK && stage == 2u);
    if (failures == 0) {
        printf("native-select-lockstep: phase zero complete: 121550 native "
               "instructions to stage 2 phase 1\n");
        vf2_i960_snapshot stage_two;
        const vf2_native_runtime_state start_state = *state;

        vf2_i960_snapshot_init(&stage_two);
        CHECK(vf2_i960_snapshot_capture(&stage_two, reference_cpu,
                                        &reference_machine) == VF2_OK);
        if (failures == 0) check_stage_two_control(reference_cpu, native_cpu, state);
        if (failures == 0) {
            CHECK(vf2_i960_snapshot_restore(&stage_two, reference_cpu,
                                            &reference_machine) == VF2_OK);
            CHECK(vf2_i960_snapshot_restore(&stage_two, native_cpu,
                                            &native_machine) == VF2_OK);
            *state = start_state;
            if (failures == 0) {
                check_stage_two_with_tgp(reference_cpu, native_cpu, state,
                                         rom_directory, select_fixture);
            }
        }
        vf2_i960_snapshot_destroy(&stage_two);
    }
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
    vf2_status status;
    uint32_t display_task = 0u;
    uint32_t display_flags = 0u;
    uint8_t mode = 0u;
    uint8_t counter_before[2] = {0u, 0u};
    uint8_t counter_after[2] = {0u, 0u};

    if (argc > 4) {
        fprintf(stderr, "usage: %s <rom-dir> [fight-select snapshot] [local Stage 2 export prefix]\n", argv[0]);
        return 1;
    }
    if (argc == 4) stage_two_export_prefix = argv[3];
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

    /* From there the select screen keeps matching frame after frame:
     * the select tick's common path, the timer blink under 64 ticks and
     * the player task interpreted with the canonical stepper. When the
     * timer reaches zero the handler forces the pick (0xcb58) and sets up
     * the fight; both player tasks of the first fight frame match too,
     * and so does its camera task (0x1d458), which starts the scripted
     * intro move, and its display task (0x2b1f8). The next frame hands
     * the select screen over to the fight (selector 8 -> 9, handler
     * 0xd014) and runs both fighter tasks again, then that frame's camera
     * task: the next script step and the whole in-fight draw (stage,
     * fighters, shadows, extras), translated in fight_frame_*.c, then the
     * hair setup (osage_init, 0x640f4) and the hair draw (osage_dsp,
     * 0x6428c) of both fighters, translated in fight_frame_osage.c. In the
     * next 0x9ff8 cluster the frame dispatcher (0xa6c0) runs the round
     * setup (selector 9 phase 2, 0xd94c, about 225k instructions:
     * descriptors, round sounds, stage data load), translated in
     * fight_frame_round.c. The following frames run the key task
     * (0x1b9ac), the stage scroll and the texture uploads, whose word
     * decoder pauses at a frame boundary and resumes on the next frame,
     * and the dispatcher's later phases: the round start (4), the waits
     * (5 and 7), the "ready" call (6) and the fight start (8), which
     * starts the per-side tasks (0x3d06c/0x3d0e4) and the recorder
     * (0x3a728), then the fight itself (9), the text clear (10) and the
     * step to phase 11, the round result (12, 0xe5a8), the wait after
     * it with the operator statistics, their CRC and the replay copy
     * (13, 0xeb44), the close of the round (14, 0xedf4), which
     * restarts the 0x500860 task at 0x3a824, the replay, and the wait
     * for the replay (15, 0xf0f4). The replay task shares the fighters'
     * pose engine and runs on the same interpreter bridge as 0x142f4.
     * After the replay the camera task switches to mode 4 (0x6aec4),
     * the camera that frames the winner. Its aim comes from the
     * fighters' points the coprocessor returns (Fn_get_point); this
     * port drives the coprocessor as an external device, so those are
     * not real numbers and the camera ends up at a NaN depth: the floor
     * test then takes the far branch (an unordered compare reads as
     * equal here) and the stage draw converts the NaN with the
     * processor's masked invalid-operation result. The display task
     * (0x2b1f8) then draws the HUD (bit 30 clear: life bars, round
     * timer, win markers and the credit text) and blinks the result
     * text, translated in fight_frame_hud.c, followed by the idle task
     * (0x2eab0) and the kill_osage task (0x657dc), whose two record
     * checks now both mark the hair for removal. Phase 16 (0xf61c) then
     * prepares the next round and starts the per-side tasks (0x3aed0 and
     * 0x3af9c, which drive the pose engine on the interpreter bridge like
     * the replay task), and phase 17 (0xf85c) waits for the countdown,
     * stops them and goes back to phase 4 with the round counter at 2.
     * The second round's start (0xdb98) puts both fighters back and
     * starts the camera's round-start sweep (0x219d8, mode 15). The
     * collision task (0x221e8, fight_frame_coli.c) then runs its live
     * body: the body spheres, the bounds test, the coprocessor's contact
     * query and the push between the fighters. The sampling task
     * (0x51e7c, fight_frame_sampling.c) records both sides' moves for
     * the CPU opponent. The next frame's game-info task (0x1645c,
     * fight_frame_info.c) fills in each fighter's view of itself and of
     * its opponent. The camera task (0x1d458) starts the selected
     * round-start script through 0x21bec (mode 15 -> 16) and finishes
     * the in-fight draw. Stop at the first display task of this sweep. */
    memset(&report, 0, sizeof(report));
    status = vf2_native_differential_run_until_after(
        &reference_machine, &reference_cpu, &native_machine, &native_cpu,
        &state, DISPLAY_TASK, EXPECTED_FIGHT_BLOCKS, 40000u, &report);
    printf("native-select-lockstep: round-two display boundary after %zu blocks, "
           "%llu instructions, ref=0x%x native=0x%x\n",
           report.blocks_compared,
           (unsigned long long)report.reference_instructions_executed,
           (unsigned)report.final_reference_address,
           (unsigned)report.final_native_address);
    if (!report.diff.equal) {
        fprintf(stderr,
                "native-select-lockstep: entry=0x%x component=%s offset=%zu "
                "expected=0x%x actual=0x%x\n",
                (unsigned)report.last_step.entry_address, report.diff.component,
                report.diff.first_offset, (unsigned)report.diff.expected_value,
                (unsigned)report.diff.actual_value);
    }
    CHECK(status == VF2_OK);
    CHECK(report.reached_stop && report.diff.equal);
    CHECK(report.blocks_compared == EXPECTED_FIGHT_BLOCKS);
    CHECK(report.reference_instructions_executed ==
          EXPECTED_FIGHT_INSTRUCTIONS);
    CHECK(report.final_reference_address == DISPLAY_TASK);
    CHECK(report.final_native_address == DISPLAY_TASK);
    if (failures != 0) {
        goto cleanup;
    }

    display_task = reference_cpu.registers[VF2_I960_G0_REGISTER + 13u];
    CHECK(vf2_model2a_read_u32(&reference_machine, display_task,
                               &display_flags) == VF2_OK);
    CHECK((display_flags & DISPLAY_EVENT_BITS) == DISPLAY_EVENT_BITS);
    CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x00500048),
                           &mode, sizeof(mode)) == VF2_OK);
    CHECK(mode == 1u);
    CHECK(vf2_model2a_read(&reference_machine, DISPLAY_COUNTER,
                           counter_before, sizeof(counter_before)) == VF2_OK);
    {
        const uint8_t nonzero_digits[2] = {1u, 0u};
        uint8_t original_digits[2] = {0u, 0u};
        const uint64_t before = native_cpu.executed_instructions;
        vf2_i960_snapshot_diff diff;

        /* Bit 13 may also enqueue digits. That sibling is not recovered
         * and must refuse before updating the event ring or the HUD. */
        CHECK(vf2_model2a_read(&reference_machine, DISPLAY_DIGITS,
                               original_digits, sizeof(original_digits)) == VF2_OK);
        CHECK(original_digits[0] == 0u && original_digits[1] == 0u);
        CHECK(vf2_model2a_write(&reference_machine, DISPLAY_DIGITS,
                                nonzero_digits, sizeof(nonzero_digits)) == VF2_OK);
        CHECK(vf2_model2a_write(&native_machine, DISPLAY_DIGITS,
                                nonzero_digits, sizeof(nonzero_digits)) == VF2_OK);
        CHECK(vf2_fight_display_task_2b1f8(&native_machine, &native_cpu) ==
              VF2_ERROR_UNSUPPORTED);
        CHECK(native_cpu.executed_instructions == before);
        CHECK(vf2_i960_compare_live_state(&reference_cpu, &reference_machine,
                                          &native_cpu, &native_machine,
                                          &diff) == VF2_OK && diff.equal);
        CHECK(vf2_model2a_write(&reference_machine, DISPLAY_DIGITS,
                                original_digits, sizeof(original_digits)) == VF2_OK);
        CHECK(vf2_model2a_write(&native_machine, DISPLAY_DIGITS,
                                original_digits, sizeof(original_digits)) == VF2_OK);
    }
    status = vf2_native_differential_run_until(
        &reference_machine, &reference_cpu, &native_machine, &native_cpu,
        &state, DISPLAY_RETURN, 1u, &report);
    CHECK(status == VF2_OK);
    CHECK(report.reached_stop && report.diff.equal);
    CHECK(report.blocks_compared == 1u);
    CHECK(report.reference_instructions_executed == DISPLAY_INSTRUCTIONS);
    CHECK(vf2_model2a_read_u32(&reference_machine, display_task,
                               &display_flags) == VF2_OK);
    CHECK((display_flags & DISPLAY_EVENT_BITS) == 0u);
    CHECK(vf2_model2a_read(&reference_machine, DISPLAY_COUNTER,
                           counter_after, sizeof(counter_after)) == VF2_OK);
    CHECK((((uint32_t)counter_after[1] << 8u) | counter_after[0]) ==
          (((((uint32_t)counter_before[1] << 8u) | counter_before[0]) - 1u) & 0xffffu));

    status = vf2_native_differential_run_until(
        &reference_machine, &reference_cpu, &native_machine, &native_cpu,
        &state, SOUND_TASK, 16u, &report);
    CHECK(status == VF2_OK && report.reached_stop && report.diff.equal);
    CHECK(report.blocks_compared == 3u);
    CHECK(report.reference_instructions_executed == UINT64_C(107));
    CHECK(report.final_reference_address == SOUND_TASK);
    CHECK(report.final_native_address == SOUND_TASK);
    {
        uint32_t camera = 0u;
        uint8_t camera_mode = 0u;
        uint8_t passed = UINT8_MAX;
        uint8_t frame_bytes[2] = {0u, 0u};
        uint32_t replay = 0u;
        uint32_t flags = 0u;
        uint8_t selector = 0u;
        uint8_t phase = 0u;

        /* The round-start handler set up the first key rather than
         * advancing through a stale frame index from the first round. */
        CHECK(vf2_model2a_read_u32(&reference_machine, UINT32_C(0x00500814),
                                   &camera) == VF2_OK);
        CHECK(vf2_model2a_read(&reference_machine, camera + 0x40u,
                               &camera_mode, sizeof(camera_mode)) == VF2_OK);
        CHECK(vf2_model2a_read(&reference_machine, camera + 0x294u,
                               &passed, sizeof(passed)) == VF2_OK);
        CHECK(vf2_model2a_read(&reference_machine, camera + 6u,
                               frame_bytes, sizeof(frame_bytes)) == VF2_OK);
        CHECK(camera_mode == 16u);
        CHECK(passed == 0u);
        CHECK(frame_bytes[0] == 1u && frame_bytes[1] == 0u);

        /* Phase 15 stopped the replay task; the second round's start
         * left selector 9 in phase 5. */
        CHECK(vf2_model2a_read_u32(&reference_machine, UINT32_C(0x00500860),
                                   &replay) == VF2_OK);
        CHECK(vf2_model2a_read_u32(&reference_machine, replay, &flags) ==
              VF2_OK);
        CHECK((flags & UINT32_C(0x80000000)) == 0u);
        CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x0050002a),
                               &selector, sizeof(selector)) == VF2_OK);
        CHECK(selector == UINT8_C(9));
        CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x00500030),
                               &phase, sizeof(phase)) == VF2_OK);
        CHECK(phase == UINT8_C(5));
        {
            uint8_t round = 0u;

            CHECK(vf2_model2a_read(&reference_machine,
                                   UINT32_C(0x00500055), &round,
                                   sizeof(round)) == VF2_OK);
            CHECK(round == UINT8_C(2));
        }
    }

    if (failures == 0) {
        const uint32_t sound_task = reference_cpu.registers[VF2_I960_G0_REGISTER + 13u];
        const uint64_t instruction_before = native_cpu.executed_instructions;
        const size_t blocks_before = state.blocks_executed;
        uint32_t rd = 0u;
        uint32_t wr = 0u;
        uint32_t voice = 0u;
        uint32_t word = 0u;
        uint8_t phase = 0u;
        vf2_i960_snapshot_diff diff;

        CHECK(vf2_model2a_read_u32(&reference_machine, sound_task + 0x7cu,
                                   &rd) == VF2_OK);
        CHECK(vf2_model2a_read_u32(&reference_machine, sound_task + 0x78u,
                                   &wr) == VF2_OK);
        CHECK(wr == rd + 8u);
        CHECK(vf2_model2a_read_u32(&reference_machine, rd, &voice) == VF2_OK);
        CHECK(voice != 0u);

        /* An invalid cursor must not pop or clear the active stream. */
        CHECK(vf2_model2a_write_u32(&reference_machine, sound_task + 0x7cu,
                                    rd + 1u) == VF2_OK);
        CHECK(vf2_model2a_write_u32(&native_machine, sound_task + 0x7cu,
                                    rd + 1u) == VF2_OK);
        CHECK(vf2_native_runtime_step(&native_machine, &native_cpu, &state,
                                      NULL) == VF2_ERROR_UNSUPPORTED);
        CHECK(vf2_i960_compare_live_state(&reference_cpu, &reference_machine,
                                          &native_cpu, &native_machine,
                                          &diff) == VF2_OK && diff.equal);
        CHECK(native_cpu.executed_instructions == instruction_before);
        CHECK(state.blocks_executed == blocks_before);
        CHECK(vf2_model2a_write_u32(&reference_machine, sound_task + 0x7cu,
                                    rd) == VF2_OK);
        CHECK(vf2_model2a_write_u32(&native_machine, sound_task + 0x7cu,
                                    rd) == VF2_OK);

        status = vf2_native_differential_run_until(
            &reference_machine, &reference_cpu, &native_machine, &native_cpu,
            &state, DISPLAY_RETURN, 1u, &report);
        CHECK(status == VF2_OK && report.reached_stop && report.diff.equal);
        CHECK(report.blocks_compared == 1u);
        CHECK(report.reference_instructions_executed == SOUND_INSTRUCTIONS);
        CHECK(vf2_model2a_read_u32(&reference_machine, sound_task + 0x7cu,
                                   &word) == VF2_OK);
        CHECK(word == rd + 4u);
        CHECK(vf2_model2a_read_u32(&reference_machine, rd, &word) == VF2_OK);
        CHECK(word == 0u);
        CHECK(vf2_model2a_read_u32(&reference_machine, UINT32_C(0x00504074),
                                   &word) == VF2_OK);
        CHECK(word == voice + 7u);

        /* The other initial voice, later sound events and the second
         * round finish all run in lockstep. Stop before entering the
         * next dispatcher on the phase-16 frame. */
        status = vf2_native_differential_run_until_after(
            &reference_machine, &reference_cpu, &native_machine, &native_cpu,
            &state, NEXT_ROUND_ENTRY, NEXT_ROUND_BLOCKS, 8000u, &report);
        printf("native-select-lockstep: after sound, %zu blocks / %llu instructions "
               "to ref=0x%x native=0x%x\n", report.blocks_compared,
               (unsigned long long)report.reference_instructions_executed,
               (unsigned)report.final_reference_address,
               (unsigned)report.final_native_address);
        CHECK(status == VF2_OK && report.reached_stop && report.diff.equal);
        CHECK(report.blocks_compared == NEXT_ROUND_BLOCKS);
        CHECK(report.reference_instructions_executed == NEXT_ROUND_INSTRUCTIONS);
        CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x00500030),
                               &phase, sizeof(phase)) == VF2_OK);
        CHECK(phase == 16u);
        CHECK(vf2_model2a_read_u32(&reference_machine, rd + 4u, &word) == VF2_OK);
        CHECK(word == 0u);
        CHECK(vf2_model2a_read_u32(&reference_machine, sound_task + 0x7cu,
                                   &rd) == VF2_OK);
        CHECK(vf2_model2a_read_u32(&reference_machine, sound_task + 0x78u,
                                   &wr) == VF2_OK);
        CHECK(rd == wr);

        /* On the match-ending route, phase 16 starts the wait instead
         * of immediately taking the unrecovered 0xf23c branch. */
        CHECK(vf2_model2a_read_u32(&reference_machine, UINT32_C(0x00500068),
                                   &word) == VF2_OK);
        CHECK((word & 2u) != 0u);
        status = vf2_native_differential_run_until(
            &reference_machine, &reference_cpu, &native_machine, &native_cpu,
            &state, PHASE16_RETURN, 1u, &report);
        CHECK(status == VF2_OK && report.reached_stop && report.diff.equal);
        CHECK(report.blocks_compared == 1u);
        CHECK(report.reference_instructions_executed == PHASE16_INSTRUCTIONS);
        CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x00500030),
                               &phase, sizeof(phase)) == VF2_OK);
        CHECK(phase == 17u);

        status = vf2_native_differential_run_until_after(
            &reference_machine, &reference_cpu, &native_machine, &native_cpu,
            &state, NEXT_ROUND_ENTRY, MATCH_END_WAIT_BLOCKS, 7000u, &report);
        printf("native-select-lockstep: match-end wait, %zu blocks / %llu "
               "instructions to ref=0x%x native=0x%x\n",
               report.blocks_compared,
               (unsigned long long)report.reference_instructions_executed,
               (unsigned)report.final_reference_address,
               (unsigned)report.final_native_address);
        CHECK(status == VF2_OK && report.reached_stop && report.diff.equal);
        CHECK(report.blocks_compared == MATCH_END_WAIT_BLOCKS);
        CHECK(report.reference_instructions_executed == MATCH_END_WAIT_INSTRUCTIONS);
        CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x00500030),
                               &phase, sizeof(phase)) == VF2_OK);
        CHECK(phase == 17u);
        CHECK(vf2_model2a_read_u32(&reference_machine, UINT32_C(0x00500024),
                                   &word) == VF2_OK);
        CHECK((int32_t)word <= 0);

        /* The losing route (0xf544) is still unsupported. Ensure
         * preflight catches it before making any CPU or RAM changes. */
        {
            const uint64_t before = native_cpu.executed_instructions;
            const size_t blocks = state.blocks_executed;
            uint8_t winning_side = 0u;
            uint8_t own_side = 0u;
            uint8_t losing_side = 0u;

            CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x0050004c),
                                   &own_side, sizeof(own_side)) == VF2_OK);
            CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x0050004e),
                                   &winning_side, sizeof(winning_side)) == VF2_OK);
            CHECK(own_side <= 1u && winning_side == own_side);
            losing_side = (uint8_t)(winning_side ^ 1u);
            CHECK(vf2_model2a_write(&reference_machine, UINT32_C(0x0050004e),
                                    &losing_side, sizeof(losing_side)) == VF2_OK);
            CHECK(vf2_model2a_write(&native_machine, UINT32_C(0x0050004e),
                                    &losing_side, sizeof(losing_side)) == VF2_OK);
            CHECK(vf2_native_runtime_step(&native_machine, &native_cpu, &state,
                                          NULL) == VF2_ERROR_UNSUPPORTED);
            CHECK(vf2_i960_compare_live_state(&reference_cpu, &reference_machine,
                                              &native_cpu, &native_machine,
                                              &diff) == VF2_OK && diff.equal);
            CHECK(native_cpu.executed_instructions == before);
            CHECK(state.blocks_executed == blocks);
            CHECK(vf2_model2a_write(&reference_machine, UINT32_C(0x0050004e),
                                    &winning_side, sizeof(winning_side)) == VF2_OK);
            CHECK(vf2_model2a_write(&native_machine, UINT32_C(0x0050004e),
                                    &winning_side, sizeof(winning_side)) == VF2_OK);
        }

        if (failures == 0) {
            uint8_t stage = 0u;
            uint32_t base = 0u;
            uint32_t attempts = 0u;
            uint32_t wins = 0u;

            CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x00500054),
                                   &stage, sizeof(stage)) == VF2_OK && stage == 1u);
            CHECK(vf2_model2a_read_u32(&reference_machine, UINT32_C(0x0050016c),
                                       &base) == VF2_OK);
            CHECK(vf2_model2a_read_u32(&reference_machine, base + 0x3420u,
                                       &attempts) == VF2_OK);
            CHECK(vf2_model2a_read_u32(&reference_machine, base + 0x3424u,
                                       &wins) == VF2_OK);
            status = vf2_native_differential_run_until(
                &reference_machine, &reference_cpu, &native_machine, &native_cpu,
                &state, PHASE16_RETURN, 1u, &report);
            CHECK(status == VF2_OK && report.reached_stop && report.diff.equal);
            CHECK(report.blocks_compared == 1u);
            CHECK(report.reference_instructions_executed == MATCH_END_INSTRUCTIONS);
            CHECK(vf2_model2a_read_u32(&reference_machine, UINT32_C(0x0059c420),
                                       &word) == VF2_OK && word == attempts + 1u);
            CHECK(vf2_model2a_read_u32(&reference_machine, UINT32_C(0x0059c424),
                                       &word) == VF2_OK && word == wins + 1u);
            CHECK(vf2_model2a_read_u32(&reference_machine, UINT32_C(0x01d03420),
                                       &word) == VF2_OK && word == attempts + 1u);
            CHECK(vf2_model2a_read_u32(&reference_machine, UINT32_C(0x01d03424),
                                       &word) == VF2_OK && word == wins + 1u);

            status = vf2_native_differential_run_until_after(
                &reference_machine, &reference_cpu, &native_machine, &native_cpu,
                &state, NEXT_ROUND_ENTRY, NEXT_STAGE_BLOCKS, 32u, &report);
            printf("native-select-lockstep: after match result, %zu blocks / %llu "
                   "instructions to ref=0x%x native=0x%x\n",
                   report.blocks_compared,
                   (unsigned long long)report.reference_instructions_executed,
                   (unsigned)report.final_reference_address,
                   (unsigned)report.final_native_address);
            CHECK(status == VF2_OK && report.reached_stop && report.diff.equal);
            CHECK(report.blocks_compared == NEXT_STAGE_BLOCKS);
            CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x00500030),
                                   &phase, sizeof(phase)) == VF2_OK && phase == 0u);
            CHECK(vf2_model2a_read(&reference_machine, UINT32_C(0x00500054),
                                   &stage, sizeof(stage)) == VF2_OK && stage == 2u);
            if (failures == 0) {
                check_stage_two_setup(&reference_cpu, &native_cpu, &state,
                                      argv[1], fixture);
            }
        }
    }

cleanup:
    vf2_model2a_shutdown(&reference_machine);
    vf2_model2a_shutdown(&native_machine);
    vf2_i960_snapshot_destroy(&snap);
    free(rom);
    free(data);
    if (stage_two_export_prefix) CHECK(stage_two_fixture_exported);
    if (failures != 0) {
        fprintf(stderr, "%d native-select-lockstep check(s) failed\n",
                failures);
        return 1;
    }
    printf("native-select-lockstep: stage-two checks passed\n");
    return 0;
}
