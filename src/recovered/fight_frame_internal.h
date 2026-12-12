/* Shared machinery for the in-fight frame routines that the camera task
 * 0x1d458 (camera_control) runs once a fight is under way: the stage,
 * fighter, shadow and effect display helpers it calls.
 *
 * Each routine is translated from the ROM with its exact instruction
 * count, so the native runtime can stand in for the whole call tree.
 * Calls between routines go through the real i960 frame helpers
 * (fr_call), which keeps procedure counts, frame depth and the caller's
 * local registers the same as the reference. Global registers are kept
 * in the cpu as the ROM leaves them, because callers read them back.
 *
 * Memory and FIFO accesses record the first failing status in the
 * context instead of returning it, so translated bodies read like the
 * ROM; every public entry checks the status before it returns. */
#ifndef VF2_RECOVERED_FIGHT_FRAME_INTERNAL_H
#define VF2_RECOVERED_FIGHT_FRAME_INTERNAL_H

#include "vf2/i960/executor.h"
#include "vf2/model2a.h"

#include <stdint.h>

typedef struct fr_ctx {
    vf2_model2a *m;
    vf2_i960_cpu *cpu;
    vf2_status status;
} fr_ctx;

typedef void (*fr_body)(fr_ctx *x);

#define FR_G(x, n) ((x)->cpu->registers[16u + (n)])

/* Counted instructions. */
static inline void fr_n(fr_ctx *x, uint64_t n)
{
    x->cpu->executed_instructions += n;
}

/* Marks an unported branch; the caller must have refused before writing. */
static inline void fr_unsupported(fr_ctx *x)
{
    if (x->status == VF2_OK) {
        x->status = VF2_ERROR_UNSUPPORTED;
    }
}

uint32_t fr_ld(fr_ctx *x, uint32_t address);
uint32_t fr_ldob(fr_ctx *x, uint32_t address);
uint32_t fr_ldos(fr_ctx *x, uint32_t address);
uint32_t fr_ldis(fr_ctx *x, uint32_t address);
uint32_t fr_ldib(fr_ctx *x, uint32_t address);
void fr_st(fr_ctx *x, uint32_t address, uint32_t value);
void fr_stob(fr_ctx *x, uint32_t address, uint32_t value);
void fr_stos(fr_ctx *x, uint32_t address, uint32_t value);

/* (g11)[g12] is the coprocessor FIFO, (g10)[g12] the display port. */
void fr_fifo(fr_ctx *x, uint32_t value);
uint32_t fr_fifo_read(fr_ctx *x);
uint32_t fr_fifo_read_short(fr_ctx *x);
void fr_port(fr_ctx *x, uint32_t value);

/* Condition codes the way the reference stepper sets them. */
void fr_cc(fr_ctx *x, vf2_i960_compare_result result);
/* The ROM's bge on the condition code the last compare left. Used after
 * fr_cmpr where an operand can be a NaN: this port, like the reference
 * interpreter, records an unordered compare as equal. */
static inline int fr_ge(const fr_ctx *x)
{
    return x->cpu->compare_result == VF2_I960_COMPARE_GREATER ||
        x->cpu->compare_result == VF2_I960_COMPARE_EQUAL;
}
void fr_cmpo(fr_ctx *x, uint32_t src1, uint32_t src2);
void fr_cmpi(fr_ctx *x, uint32_t src1, uint32_t src2);
void fr_cmpr(fr_ctx *x, uint32_t src1, uint32_t src2);
/* bbs/bbc/chkbit: EQUAL when the bit is set, NONE otherwise. Returns it. */
int fr_bit(fr_ctx *x, uint32_t bit, uint32_t value);

/* i960 real ops on single-precision bit patterns: dst = src2 op src1. */
float fr_f(uint32_t bits);
uint32_t fr_b(float value);
uint32_t fr_addr(uint32_t src1, uint32_t src2);
uint32_t fr_subr(uint32_t src1, uint32_t src2);
uint32_t fr_mulr(uint32_t src1, uint32_t src2);
uint32_t fr_divr(uint32_t src1, uint32_t src2);
uint32_t fr_cvtir(uint32_t value);
/* cvtri under the rounding mode in AC bits 30..31. */
uint32_t fr_cvtri(fr_ctx *x, uint32_t value);
uint32_t fr_cvtzri(fr_ctx *x, uint32_t value);

/* call target: counts the call and the callee's ret, enters a real frame
 * and runs the translated body. */
void fr_animation_sound_variant(fr_ctx *x);
void fr_call(fr_ctx *x, uint32_t target, fr_body body);
/* Runs a body whose frame is already entered (cpu->ip at its entry), then
 * counts its ret and returns. For tests that start inside a routine. */
vf2_status fr_run_entered(vf2_model2a *m, vf2_i960_cpu *cpu, fr_body body);

/* Translated routines (fight_frame_*.c), named after the shipped symbols
 * where the ROM carries one. Each is called with its frame entered. */
void fr_set_mmode_7b18(fr_ctx *x);
void fr_random_94d0(fr_ctx *x);
void fr_sound_queue_command(fr_ctx *x);
void fr_sound_dedup(fr_ctx *x);
void fr_set_obj_7c60(fr_ctx *x);
void fr_set_obj_tail_7ca4(fr_ctx *x);
void fr_set_window_7f24(fr_ctx *x);
void fr_area_check_214dc(fr_ctx *x);
void fr_sub_21550(fr_ctx *x);
void fr_sub_21220(fr_ctx *x);
void fr_camera_derived_state_update_20558(fr_ctx *x);
void fr_send_lay_realtime_1fc00(fr_ctx *x);
void fr_ground_disp_20708(fr_ctx *x);
void fr_sub_20c0c(fr_ctx *x);
void fr_sub_20d34(fr_ctx *x);
void fr_sub_2ec24(fr_ctx *x);
void fr_sub_2fcbc(fr_ctx *x);
void fr_sub_2f988(fr_ctx *x);
void fr_happa_disp_2eed0(fr_ctx *x);
void fr_yasi_disp_2fa14(fr_ctx *x);
void fr_object_control_6ca84(fr_ctx *x);
void fr_sub_202e8(fr_ctx *x);
void fr_sub_30500(fr_ctx *x);
void fr_sub_21368(fr_ctx *x);
void fr_stage_disp_20064(fr_ctx *x);
void fr_sub_30e74(fr_ctx *x);
void fr_sub_30eac(fr_ctx *x);
void fr_sub_31408(fr_ctx *x);

/* fight_frame_extras.c */
void fr_mirror_disp_20400(fr_ctx *x);
void fr_mirror_rob_disp_20488(fr_ctx *x);
void fr_name_char_disp_21864(fr_ctx *x);
void fr_name_char_kage_disp_21904(fr_ctx *x);
void fr_sub_56ee0(fr_ctx *x);
void fr_hat_off_disp_62fac(fr_ctx *x);

/* fight_frame_robdisp.c */
void fr_set_te_ptn_19e34(fr_ctx *x);
void fr_rob_disp_18ef8(fr_ctx *x);
void fr_make_kage_matrix_2173c(fr_ctx *x);
void fr_calc_effect_matrix_1e52c(fr_ctx *x);
void fr_rob_area_check_19ebc(fr_ctx *x);
void fr_rob_kage_parts_61ba0(fr_ctx *x);
void fr_rob_kage_disp_outside_61b88(fr_ctx *x);
void fr_rob_kage_disp_61ac4(fr_ctx *x);
void fr_rob_kage_flags_61a14(fr_ctx *x);
void fr_rob_kage_set_flag_61684(fr_ctx *x);
/* fight_frame_command.c: 0x1bac8 with g7 = the fighter. */
void fr_key_step_1bac8(fr_ctx *x);
/* fight_frame_key.c: the input task, rolled back on a refusal. */
vf2_status fr_key_task_run(vf2_model2a *m, vf2_i960_cpu *cpu);
/* fight_frame_scroll.c */
void fr_stage_scroll_24534(fr_ctx *x);
int fr_stage_scroll_supported(vf2_model2a *m);
vf2_status fr_stage_scroll_entered(vf2_model2a *m, vf2_i960_cpu *cpu);
/* fight_frame_body.c */
void fr_camera_control_1d458(fr_ctx *x);
/* Nonzero when the in-fight frame only takes ported branches; checked
 * before the body runs, so nothing is written on a refusal. */
int fr_camera_control_supported(fr_ctx *x);
/* fight_frame_osage.c: the fighters' hair (osage) task. */
void fr_set_obj_fifo_7dc4(fr_ctx *x);
void fr_osage_init_640f4(fr_ctx *x);
void fr_osage_dsp_6428c(fr_ctx *x);
/* Nonzero when osage_init / osage_dsp (g13 the task) only take ported
 * branches; the checks write nothing. */
int fr_osage_init_supported(fr_ctx *x);
int fr_osage_dsp_supported(fr_ctx *x);

/* fight_frame_script.c */
void fr_camera_point_reset_1f24c(fr_ctx *x);
void fr_camera_script_21c08(fr_ctx *x);
void fr_camera_script_start_21bec(fr_ctx *x);
int fr_camera_script_start_supported(fr_ctx *x);
/* Nonzero when the camera script's step type is one of the ported ones. */
int fr_camera_script_supported(fr_ctx *x);
/* Nonzero when no object in object_control's slots is live. */
int fr_objects_idle(fr_ctx *x);
void fr_camera_victory_6aec4(fr_ctx *x);

/* fight_frame_hud.c: the HUD the game-display task draws, and the text
 * and glyph routines it shares with the round script. */
void fr_fill_text_8ef0(fr_ctx *x);
void fr_round_banner_frame_2c9b4(fr_ctx *x);
void fr_round_banner_names_2cc8c(fr_ctx *x);
void fr_round_banner_2ccd0(fr_ctx *x);
void fr_put_string_8918(fr_ctx *x);
void fr_put_number_84c8(fr_ctx *x);
void fr_put_char_8954(fr_ctx *x);
void fr_put_digit_8980(fr_ctx *x);
void fr_put_block_8f1c(fr_ctx *x);
void fr_put_glyph_8fe0(fr_ctx *x);
void fr_coin_mode_281c(fr_ctx *x);
void fr_coin_ratio_26ec(fr_ctx *x);
void fr_coin_progress_2584(fr_ctx *x);
void fr_coin_meter_2a10(fr_ctx *x);
void fr_life_bar_2c5f0(fr_ctx *x);
void fr_timer_2cae0(fr_ctx *x);
void fr_win_markers_2c770(fr_ctx *x);
void fr_credit_text_2b27c(fr_ctx *x);
vf2_status fr_display_hud_run(vf2_model2a *m, vf2_i960_cpu *cpu,
                              uint32_t task_word);
vf2_status fr_result_blink_run(vf2_model2a *m, vf2_i960_cpu *cpu,
                               uint32_t frame);
/* Nonzero when the stage profile only takes ported branches. */
int fr_stage_supported(fr_ctx *x);

/* fa_key, the fighters' input task (fight_frame_key.c): 0x1b9ac first
 * run and the 0x1b9dc body, picked by the entry ip. */
void fr_key_task_1b9ac(fr_ctx *x);
int fr_key_task_supported(fr_ctx *x);
/* fight_frame_side.c: the per-side tasks 0x3d06c / 0x3d0e4 (first run). */
void fr_side_task(fr_ctx *x);
int fr_side_task_supported(fr_ctx *x);
vf2_status fr_side_task_run(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_side_decision_prefix(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_side_action_step(vf2_model2a *m, vf2_i960_cpu *cpu);
/* fight_frame_record.c: the fight recorder task 0x3a728 / 0x3a76c. */
void fr_record_task(fr_ctx *x);
int fr_record_task_supported(fr_ctx *x);
vf2_status fr_record_task_run(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_record_input_task_run(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_replay_watch_pose(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_result_select_pose(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_result_prepare_pose(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_result_restore_pose(vf2_model2a *machine, vf2_i960_cpu *cpu);
uint32_t fr_result_pose_child_return(const vf2_i960_cpu *cpu);
void fr_mirror_pose_28af8(fr_ctx *x);
vf2_status fr_active_curve_unpack(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_replay_slow_blend(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_replay_reset_blend(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_replay_expand_pose(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_selector_fields(fr_ctx *x, uint32_t player, uint32_t action,
                              uint32_t cursor, uint8_t field);
vf2_status fr_replay_selector_setup(vf2_model2a *machine, vf2_i960_cpu *cpu);
int fr_replay_frame_address(uint32_t ip);
vf2_status fr_replay_frame_step(vf2_model2a *machine, vf2_i960_cpu *cpu);
uint32_t fr_replay_diagnostic_return(const vf2_i960_cpu *cpu);
int fr_replay_curve_address(const vf2_i960_cpu *cpu);
uint32_t fr_replay_curve_diagnostic_return(const vf2_i960_cpu *cpu);
vf2_status fr_replay_curve_step(vf2_model2a *machine, vf2_i960_cpu *cpu);

/* fight_frame_coli.c: fa_coli, the collision task 0x221e8. Supported
 * when 0x508000 bit 5 is set or neither fighter is attacking; the check
 * writes nothing. */
void fr_coli_task_221e8(fr_ctx *x);
int fr_coli_task_supported(fr_ctx *x);
vf2_status fr_coli_task_run(vf2_model2a *m, vf2_i960_cpu *cpu);
/* fight_frame_sampling.c: sampling (0x51e7c), the move recorder for the
 * CPU opponent. Every branch is translated. */
void fr_sampling_task_51e7c(fr_ctx *x);
vf2_status fr_sampling_task_run(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_sampling_init(vf2_model2a *m, vf2_i960_cpu *cpu);

/* fight_frame_info.c: get_game_info (0x1645c), each fighter's view of
 * itself and its opponent. Supported unless a fighter's 0x821 index is
 * past get_my_info's jump table; the check writes nothing. */
void fr_game_info_task_1645c(fr_ctx *x);
int fr_game_info_task_supported(fr_ctx *x);
vf2_status fr_game_info_task_run(vf2_model2a *m, vf2_i960_cpu *cpu);

/* Round setup, progression and voice output (fight_frame_round.c). */
vf2_status fr_sound_queue_output_run(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_round_match_end_preflight(vf2_model2a *m, vf2_i960_cpu *cpu);
/* Entered ROUND_MASK_INT on the observed stage-two route, stopping at the
 * first fighter bootstrap call. Unsupported variants are read-only. */
vf2_status fr_stage_two_setup_prefix(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_stage_two_second_fighter_call(vf2_model2a *m, vf2_i960_cpu *cpu);
int fr_active_wrapper_supported(vf2_model2a *machine, const vf2_i960_cpu *cpu);
int fr_active_wrapper_address(uint32_t address);
uint32_t fr_active_wrapper_child_return(vf2_model2a *machine, const vf2_i960_cpu *cpu);
vf2_status fr_active_wrapper_leaf(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_wrapper_step(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_stage_two_finish_setup(vf2_model2a *m, vf2_i960_cpu *cpu);
int fr_stage_two_display_sweep_supported(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_stage_two_display_sweep(vf2_model2a *m, vf2_i960_cpu *cpu);
int fr_stage_two_dispatch_supported(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_stage_two_dispatch_prefix(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status vf2_stage_two_fighter_prefix(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status vf2_stage_two_fighter_late(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status vf2_stage_two_active_animation_prefix(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status vf2_stage_two_active_animation_curve(vf2_model2a *machine, vf2_i960_cpu *cpu);
int fr_animation_tail_address(const vf2_i960_cpu *cpu);
uint32_t fr_animation_tail_child(const vf2_i960_cpu *cpu);
vf2_status fr_animation_tail_step(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_animation_tail_adjust_height(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_animation_tail_adjust_joint(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_active_animation_apply(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_selector_step(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_animation_restart(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_animation_finish(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_active_display_hud(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_display_mode(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_display_events(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_camera_prefix(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_stage_two_camera_prefix(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_camera_heading(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_camera_allowance(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_camera_rotate(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_camera_view_targets(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_camera_frame(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_camera_environment(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status fr_active_camera_scene(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status vf2_stage_two_player_semantic_leaf(vf2_model2a *m, vf2_i960_cpu *cpu);
int fr_round_dispatch_supported(vf2_model2a *m, vf2_i960_cpu *cpu);
vf2_status fr_round_dispatch_a6c0(vf2_model2a *m, vf2_i960_cpu *cpu);

#endif
