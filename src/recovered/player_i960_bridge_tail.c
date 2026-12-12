#include "fight_frame_internal.h"

/* Earlier sixth-dispatch corridors and the original player bridge. */
#define vf2_hybrid_i960_run_tail vf2_hybrid_i960_run_tail_base
#include "player_i960_bridge_tail_previous.inc"
#undef vf2_hybrid_i960_run_tail

/* Generalized table/state publisher: 0x4b640 -> 0x14414. */
#include "player_i960_bridge_4b640.inc"

/* Semantic player record-stream parser: 0x28178 -> 0x14400. */
#include "player_i960_bridge_28178.inc"

/* Recovered table-driven pose RPC helper: 0x176a0 -> dynamic caller return. */
#include "player_i960_bridge_176a0.inc"

/* Sixteen unrolled joint tails all share one semantic C implementation. */
#include "player_i960_bridge_pose_joint.inc"

/* Generalized non-TGP control-flow family: 0x17710 -> 0x14404. */
#define VF2_PLAYER_17710_ENTRY UINT32_C(0x00017710)
#define VF2_PLAYER_17710_RET UINT32_C(0x00017918)
#define VF2_PLAYER_17710_STOP UINT32_C(0x00014404)

static void player_17710_compat_set_compare_result(
    vf2_i960_cpu *cpu,
    vf2_i960_compare_result result
)
{
    uint32_t condition_bits = 0u;

    if (result == VF2_I960_COMPARE_LESS) {
        condition_bits = UINT32_C(4);
    } else if (result == VF2_I960_COMPARE_EQUAL) {
        condition_bits = UINT32_C(2);
    } else if (result == VF2_I960_COMPARE_GREATER) {
        condition_bits = UINT32_C(1);
    }
    cpu->compare_result = result;
    cpu->arithmetic_control =
        (cpu->arithmetic_control & ~UINT32_C(7)) | condition_bits;
}

static vf2_status player_execute_17710_fast_exit(
    vf2_model2a *machine,
    vf2_i960_cpu *cpu
)
{
    (void)machine;
    (void)cpu;
    return VF2_ERROR_UNSUPPORTED;
}

#define player_read_u8 player_tail_read_u8
#define player_read_u16 player_tail_read_u16
#define player_write_u16 player_tail_write_u16
#define player_set_compare_result player_17710_compat_set_compare_result
#include "player_i960_bridge_17710.inc"
#undef player_execute_17710_fast_exit
#undef player_set_compare_result
#undef player_write_u16
#undef player_read_u16
#undef player_read_u8

/* Full semantic TGP planar-rotation tail, including nonzero angles. */
#include "player_i960_bridge_17710_rotation.inc"

static void player_bridge_result(
    vf2_i960_run_result *result,
    const vf2_i960_cpu *cpu,
    uint64_t start_count
)
{
    if (result != NULL && cpu != NULL) {
        memset(result, 0, sizeof(*result));
        result->halt_reason = VF2_I960_HALT_STOP_ADDRESS;
        result->status = VF2_OK;
        result->halt_address = cpu->ip;
        result->executed_instructions =
            cpu->executed_instructions - start_count;
    }
}

static vf2_status vf2_hybrid_i960_run_tail_4b640(
    vf2_i960_cpu *cpu,
    vf2_model2a *machine,
    const vf2_i960_run_options *options,
    vf2_i960_run_result *result
)
{
    const uint64_t start_count = cpu != NULL
        ? cpu->executed_instructions : 0u;

    if (cpu != NULL && machine != NULL && options != NULL &&
        cpu->ip == VF2_PLAYER_4B640_ENTRY &&
        options->trace_callback == NULL &&
        options->stop_address != VF2_PLAYER_4B640_RETURN) {
        vf2_i960_run_options continuation_options;
        vf2_i960_run_result continuation_result;
        uint64_t recovered_count = 0u;
        vf2_status status = player_execute_4b640_general(
            machine, cpu, options->max_steps, &recovered_count
        );

        if (status == VF2_OK && options->stop_address == VF2_PLAYER_4B640_STOP) {
            player_bridge_result(result, cpu, start_count);
            return VF2_OK;
        }
        if (status != VF2_OK) {
            if (status != VF2_ERROR_UNSUPPORTED) {
                return status;
            }
            return vf2_hybrid_i960_run_tail_base(
                cpu, machine, options, result
            );
        }
        if (options->max_steps == recovered_count) {
            if (result != NULL) {
                memset(result, 0, sizeof(*result));
                result->halt_reason = VF2_I960_HALT_MAX_STEPS;
                result->status = VF2_OK;
                result->halt_address = cpu->ip;
                result->executed_instructions = recovered_count;
            }
            return VF2_OK;
        }

        continuation_options = *options;
        if (continuation_options.max_steps != 0u) {
            continuation_options.max_steps -= recovered_count;
        }
        memset(&continuation_result, 0, sizeof(continuation_result));
        status = vf2_hybrid_i960_run_tail_base(
            cpu, machine, &continuation_options, &continuation_result
        );
        if (result != NULL) {
            *result = continuation_result;
            result->status = status;
            result->halt_address = cpu->ip;
            result->executed_instructions =
                cpu->executed_instructions - start_count;
        }
        return status;
    }
    return vf2_hybrid_i960_run_tail_base(cpu, machine, options, result);
}

static vf2_status vf2_hybrid_i960_run_tail_28178(
    vf2_i960_cpu *cpu,
    vf2_model2a *machine,
    const vf2_i960_run_options *options,
    vf2_i960_run_result *result
)
{
    const uint64_t start_count = cpu != NULL
        ? cpu->executed_instructions : 0u;

    if (cpu != NULL && machine != NULL && options != NULL &&
        cpu->ip == VF2_PLAYER_28178_STREAM_ENTRY &&
        options->trace_callback == NULL &&
        options->stop_address != VF2_PLAYER_28178_STREAM_FIRST_RETURN) {
        vf2_i960_run_options continuation_options;
        vf2_i960_run_result continuation_result;
        uint64_t recovered_count = 0u;
        vf2_status status = player_execute_28178_stream(
            machine, cpu, options->max_steps, &recovered_count
        );

        if (status == VF2_OK &&
            options->stop_address == VF2_PLAYER_28178_STREAM_STOP) {
            player_bridge_result(result, cpu, start_count);
            return VF2_OK;
        }
        if (status != VF2_OK) {
            if (status != VF2_ERROR_UNSUPPORTED) {
                return status;
            }
            return vf2_hybrid_i960_run_tail_4b640(
                cpu, machine, options, result
            );
        }
        if (options->max_steps == recovered_count) {
            if (result != NULL) {
                memset(result, 0, sizeof(*result));
                result->halt_reason = VF2_I960_HALT_MAX_STEPS;
                result->status = VF2_OK;
                result->halt_address = cpu->ip;
                result->executed_instructions = recovered_count;
            }
            return VF2_OK;
        }

        continuation_options = *options;
        if (continuation_options.max_steps != 0u) {
            continuation_options.max_steps -= recovered_count;
        }
        memset(&continuation_result, 0, sizeof(continuation_result));
        status = vf2_hybrid_i960_run_tail_4b640(
            cpu, machine, &continuation_options, &continuation_result
        );
        if (result != NULL) {
            *result = continuation_result;
            result->status = status;
            result->halt_address = cpu->ip;
            result->executed_instructions =
                cpu->executed_instructions - start_count;
        }
        return status;
    }
    return vf2_hybrid_i960_run_tail_4b640(cpu, machine, options, result);
}

static vf2_status vf2_hybrid_i960_run_tail_176a0(
    vf2_i960_cpu *cpu,
    vf2_model2a *machine,
    const vf2_i960_run_options *options,
    vf2_i960_run_result *result
)
{
    const uint64_t start_count = cpu != NULL
        ? cpu->executed_instructions : 0u;
    vf2_status status = VF2_ERROR_UNSUPPORTED;

    if (cpu != NULL && machine != NULL && options != NULL &&
        cpu->ip == VF2_PLAYER_176A0_ENTRY &&
        options->trace_callback == NULL &&
        cpu->local_frame_depth != 0u &&
        options->stop_address ==
            cpu->local_frames[cpu->local_frame_depth - 1u].registers[2]) {
        status = player_execute_176a0(machine, cpu, options->max_steps);
        if (status == VF2_OK) {
            player_bridge_result(result, cpu, start_count);
            return VF2_OK;
        }
        if (status != VF2_ERROR_UNSUPPORTED) {
            return status;
        }
    }
    return vf2_hybrid_i960_run_tail_28178(cpu, machine, options, result);
}

static vf2_status vf2_hybrid_i960_run_tail_17710(
    vf2_i960_cpu *cpu,
    vf2_model2a *machine,
    const vf2_i960_run_options *options,
    vf2_i960_run_result *result
)
{
    const uint64_t start_count = cpu != NULL
        ? cpu->executed_instructions : 0u;
    vf2_status status = VF2_ERROR_UNSUPPORTED;

    if (cpu != NULL && machine != NULL && options != NULL &&
        cpu->ip == VF2_PLAYER_17710_ENTRY &&
        options->stop_address == VF2_PLAYER_17710_STOP &&
        options->trace_callback == NULL &&
        cpu->local_frame_depth >= 3u &&
        cpu->registers[VF2_I960_G0_REGISTER + 7u] != 0u &&
        cpu->registers[VF2_I960_G0_REGISTER + 8u] != 0u &&
        (cpu->registers[0] & UINT32_C(7)) == 0u &&
        cpu->local_frames[cpu->local_frame_depth - 1u].registers[2] ==
            VF2_PLAYER_17710_STOP) {
        vf2_player_17710_plan recognition;

        /* Prepare once without mutation to distinguish a real TGP fall-through
         * from an ordinary scalar path whose caller supplied a short budget. */
        status = player_prepare_17710(machine, cpu, &recognition, false);
        if (status == VF2_OK) {
            status = player_execute_17710(machine, cpu, options->max_steps);
            if (status == VF2_OK) {
                player_bridge_result(result, cpu, start_count);
                return VF2_OK;
            }
            if (status != VF2_ERROR_UNSUPPORTED) {
                return status;
            }
            /* Recognized scalar path + insufficient budget: preserve the raw
             * executor fallback. Do not reinterpret it as a rotation path. */
            return vf2_hybrid_i960_run_tail_176a0(
                cpu, machine, options, result
            );
        }
        if (status != VF2_ERROR_UNSUPPORTED) {
            return status;
        }

        status = player_execute_17710_rotation(
            machine, cpu, options->max_steps
        );
        if (status == VF2_OK) {
            player_bridge_result(result, cpu, start_count);
            return VF2_OK;
        }
        if (status != VF2_ERROR_UNSUPPORTED) {
            return status;
        }
    }
    return vf2_hybrid_i960_run_tail_176a0(cpu, machine, options, result);
}

/* Full scalar motion integration family: 0x1791c -> 0x14408. */
#include "player_i960_bridge_1791c.inc"

static vf2_status vf2_hybrid_i960_run_tail_1791c(
    vf2_i960_cpu *cpu,
    vf2_model2a *machine,
    const vf2_i960_run_options *options,
    vf2_i960_run_result *result
)
{
    const uint64_t start_count = cpu != NULL
        ? cpu->executed_instructions : 0u;
    vf2_status status = VF2_ERROR_UNSUPPORTED;

    if (cpu != NULL && machine != NULL && options != NULL &&
        cpu->ip == VF2_PLAYER_1791C_ENTRY &&
        options->stop_address == VF2_PLAYER_1791C_STOP &&
        options->trace_callback == NULL) {
        status = player_execute_1791c(machine, cpu, options->max_steps, false);
        if (status == VF2_OK) {
            player_bridge_result(result, cpu, start_count);
            return VF2_OK;
        }
        if (status != VF2_ERROR_UNSUPPORTED) {
            return status;
        }
    }
    return vf2_hybrid_i960_run_tail_17710(cpu, machine, options, result);
}

/* Fully recovered observed player pose corridor: 0x16504 -> 0x14418. */
#include "player_i960_bridge_pose_data.inc"
#define vf2_hybrid_i960_run_tail_previous vf2_hybrid_i960_run_tail_1791c
#define vf2_hybrid_i960_run_tail vf2_hybrid_i960_run_tail_pose
#include "player_i960_bridge_pose_logic.inc"
#undef vf2_hybrid_i960_run_tail
#undef vf2_hybrid_i960_run_tail_previous

/* Complete player state update immediately following the pose corridor. */
#include "player_i960_bridge_status_logic.inc"


/* Use the semantic pose blocks directly. The legacy aggregate wrapper
 * admits a single scheduler fixture using full-state CRCs; a round setup
 * has different frame ancestry and uses the same per-joint operations. */
static vf2_status stage_two_pose_step(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    uint32_t selector = 0u;

    if (cpu->ip == VF2_PLAYER_POSE_ZERO_ENTRY) {
        vf2_player_pose_zero_plan plan;
        vf2_status status = player_pose_prepare_zero(m, cpu, &plan);

        if (status == VF2_OK) {
            status = player_pose_apply_zero(m, cpu, &plan);
        }
        if (status == VF2_OK) {
            if (plan.write_branch_vector != 0u) {
                cpu->registers[12] = plan.branch_vector[0];
                cpu->registers[13] = plan.branch_vector[1];
                cpu->registers[14] = plan.branch_vector[2];
            }
            cpu->registers[15] = plan.current_angle;
            /* 0x16634 is the final side-bit test before the first joint. */
            player_pose_final_set_compare(cpu, (plan.side & 1u) != 0u
                ? VF2_I960_COMPARE_EQUAL : VF2_I960_COMPARE_NONE);
        }
        return status;
    }
    if (cpu->ip == VF2_PLAYER_POSE_TEN_ENTRY) {
        return player_pose_execute_ten(m, cpu);
    }
    if (cpu->ip == VF2_PLAYER_POSE_FINAL_ENTRY) {
        return player_pose_execute_final(m, cpu, 0u, cpu->local_frame_depth != 5u);
    }
    for (selector = 0u; selector < VF2_PLAYER_POSE_JOINT_COUNT; ++selector) {
        if (cpu->ip == player_pose_joint_entries[selector]) {
            return player_pose_execute_joint(m, cpu, selector, 0u);
        }
        if (player_pose_prepare_descriptor_for(selector, cpu->ip) != NULL) {
            return player_pose_execute_preparation(m, cpu, selector);
        }
        if (player_pose_diag_descriptor_for(selector, cpu->ip) != NULL) {
            return player_pose_execute_diagnostics(m, cpu, selector);
        }
    }
    return VF2_ERROR_UNSUPPORTED;
}

/* Unlike the hybrid run adapters above, this entry never falls back to
 * the interpreter when a semantic implementation refuses a branch. */
vf2_status vf2_stage_two_player_semantic_leaf(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    switch (cpu->ip) {
    case UINT32_C(0x00028178):
        return player_execute_28178_stream(m, cpu, 0u, NULL);
    case UINT32_C(0x00017710): {
        vf2_player_17710_plan plan;
        const bool live = cpu->local_frame_depth == 3u;
        vf2_status status = player_prepare_17710(m, cpu, &plan, live);
        if (status == VF2_OK && plan.rotate_pose) {
            const uint32_t port = cpu->registers[27] + cpu->registers[28];
            uint32_t base[2], position[2], reply[2];
            if (port != 0x884000u) return VF2_ERROR_UNSUPPORTED;
            for (unsigned i = 0u; i < 2u && status == VF2_OK; ++i) {
                status = vf2_model2a_read_u32(m, plan.player + 0x1f4u + 8u * i, &base[i]);
                if (status == VF2_OK)
                    status = vf2_model2a_read_u32(m, plan.player + 0x18u + 8u * i, &position[i]);
            }
            if (status == VF2_OK) status = vf2_model2a_write_u32(m, port, 0x2d805b5bu);
            if (status == VF2_OK) status = vf2_model2a_write_u32(m, port, plan.rotation);
            for (unsigned i = 0u; i < 2u && status == VF2_OK; ++i) {
                const float delta = player_planar_rotation_float(position[i]) -
                                    player_planar_rotation_float(base[i]);
                status = vf2_model2a_write_u32(m, port, player_planar_rotation_bits(delta));
            }
            for (unsigned i = 0u; i < 2u && status == VF2_OK; ++i)
                status = vf2_model2a_read_u32(m, port, &reply[i]);
            for (unsigned i = 0u; i < 2u && status == VF2_OK; ++i) {
                const float rotated = player_planar_rotation_float(base[i]) +
                                      player_planar_rotation_float(reply[i]);
                status = vf2_model2a_write_u32(m, plan.player + 0x18u + 8u * i,
                                              player_planar_rotation_bits(rotated));
            }
        }
        if (status == VF2_OK) {
            status = player_apply_17710(m, cpu, &plan);
            if (status == VF2_OK && !live)
                player_pose_final_set_compare(cpu, VF2_I960_COMPARE_NONE);
        }
        return status;
    }
    case UINT32_C(0x0001791c): {
        const vf2_status status = player_execute_1791c(m, cpu, 0u, cpu->local_frame_depth == 3u);
        if (status == VF2_OK) {
            player_pose_final_set_compare(cpu, VF2_I960_COMPARE_NONE);
        }
        return status;
    }
    case UINT32_C(0x0004b640): {
        const int setup_call = cpu->local_frame_depth == 5u;
        const vf2_status status = player_execute_4b640_general(m, cpu, 0u, NULL);
        if (status == VF2_OK && setup_call) {
            player_pose_final_set_compare(cpu, VF2_I960_COMPARE_LESS);
        }
        return status;
    }
    case VF2_PLAYER_POSE_ZERO_ENTRY: {
        /* The aggregate returns from the pose frame. Intermediate
         * scratch registers are not visible to its caller. */
        const unsigned depth = cpu->local_frame_depth;
        if (depth != 3u && depth != 4u && depth != 5u)
            return VF2_ERROR_UNSUPPORTED;
        const uint32_t resume = cpu->local_frames[depth - 1u].registers[2];
        if (!((resume == VF2_PLAYER_POSE_RETURN && (depth == 3u || depth == 5u)) ||
              (resume == 0x3aec8u && depth == 3u) ||
              (resume == 0x3acd0u && depth == 4u)))
            return VF2_ERROR_UNSUPPORTED;
        const int setup_call = depth == 5u;
        vf2_status status = VF2_OK;
        for (uint32_t block = 0u; block < 33u && status == VF2_OK &&
             cpu->ip != resume; ++block) {
            status = stage_two_pose_step(m, cpu);
        }
        if (status == VF2_OK && cpu->ip == resume) {
            if (setup_call) player_pose_final_set_compare(cpu, VF2_I960_COMPARE_GREATER);
            return VF2_OK;
        }
        return status == VF2_OK ? VF2_ERROR_UNSUPPORTED : status;
    }
    default:
        return VF2_ERROR_UNSUPPORTED;
    }
}
