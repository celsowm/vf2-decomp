/* fa_key (0x1b9ac): the fighters' input task.
 *
 * The round setup points descriptor 0x50081c at 0x1b9ac. Its first run
 * flags both fighters (0x1208 = 8) and moves the descriptor on to the
 * per-frame body 0x1b9dc, which reads the input word at 0x500700 into
 * each fighter's 0x1200 byte (bits 8..15 for g7, 16..23 for g8, kept at
 * zero unless the descriptor word enables that side) and runs the
 * per-fighter command step 0x1bac8 twice, swapping g7 and g8 between.
 *
 * 0x1bac8 is in fight_frame_command.c. fr_key_task_run rolls back a
 * frame that reaches an unsupported command matcher operation. */
#include "fight_frame_internal.h"

#define KEY_ENTRY UINT32_C(0x0001b9ac)
#define KEY_BODY UINT32_C(0x0001b9dc)
#define KEY_STEP UINT32_C(0x0001bac8)
#define KEY_INPUT UINT32_C(0x00500700)
#define KEY_SAVE_START 0x190u
#define KEY_SAVE_SIZE 0x1170u
#define KEY_TASK_SAVE 0x48u
#define KEY_MATCH_STACK_SAVE 0x200u

/* One side's input byte: `enable` is the descriptor bit for the side,
 * `control` the 0x50a0b8/9 byte, `task` the side's player task slot. */
static void key_read_side(fr_ctx *x, uint32_t enable, uint32_t control,
                          uint32_t task, uint32_t shift)
{
    uint32_t input = fr_ld(x, KEY_INPUT);
    uint32_t mode = 0u;

    fr_n(x, 3u);
    if (!fr_bit(x, enable, fr_ld(x, FR_G(x, 13)))) {
        input = 0u;
        fr_n(x, 1u);
    }
    mode = fr_ldob(x, control);
    fr_n(x, 2u);
    if (fr_bit(x, 0u, mode)) {
        fr_n(x, 1u);
        if (!fr_bit(x, 2u, mode)) {
            fr_n(x, 1u);
            return;
        }
    } else {
        fr_n(x, 3u);
        if (!fr_bit(x, 3u, fr_ld(x, fr_ld(x, task)))) {
            return;
        }
    }
    fr_stob(x, FR_G(x, 7) + 0x1200u, (uint32_t)((int32_t)input >> shift));
    fr_n(x, 2u);
}

/* 0x1b9dc */
static void key_body(fr_ctx *x)
{
    uint32_t selector = 0u;
    uint32_t swap = 0u;

    fr_n(x, 2u);
    if (fr_bit(x, 5u, fr_ld(x, UINT32_C(0x00508000)))) {
        return;
    }
    selector = fr_ldob(x, UINT32_C(0x0050002b));
    fr_n(x, 3u);
    fr_cmpo(x, 2u, selector);
    if (selector != 2u) {
        fr_n(x, 2u);
        fr_cmpo(x, 3u, selector);
        if (selector != 3u) {
            fr_n(x, 2u);
            if (fr_bit(x, 28u, fr_ld(x, UINT32_C(0x00508060)))) {
                return;
            }
        }
    }
    FR_G(x, 7) = fr_ld(x, UINT32_C(0x00500804));
    FR_G(x, 8) = fr_ld(x, UINT32_C(0x00500808));
    fr_n(x, 2u);
    key_read_side(x, 0u, UINT32_C(0x0050a0b8), UINT32_C(0x0050083c), 8u);
    fr_call(x, KEY_STEP, fr_key_step_1bac8);
    swap = FR_G(x, 8);
    FR_G(x, 8) = FR_G(x, 7);
    FR_G(x, 7) = swap;
    fr_n(x, 3u);
    key_read_side(x, 1u, UINT32_C(0x0050a0b9), UINT32_C(0x00500840), 16u);
    fr_call(x, KEY_STEP, fr_key_step_1bac8);
}

/* 0x1b9ac */
static void key_entry(fr_ctx *x)
{
    FR_G(x, 7) = fr_ld(x, UINT32_C(0x00500804));
    FR_G(x, 8) = fr_ld(x, UINT32_C(0x00500808));
    fr_st(x, FR_G(x, 7) + 0x1208u, 8u);
    fr_st(x, FR_G(x, 8) + 0x1208u, 8u);
    fr_st(x, FR_G(x, 13) + 0xcu, KEY_BODY);
    fr_n(x, 7u);
    key_body(x);
}

void fr_key_task_1b9ac(fr_ctx *x)
{
    if (x->cpu->ip == KEY_ENTRY) {
        key_entry(x);
    } else {
        key_body(x);
    }
}

int fr_key_task_supported(fr_ctx *x)
{
    const uint32_t ip = x->cpu->ip;

    return ip == KEY_ENTRY || ip == KEY_BODY;
}

/* On an unsupported command, restore the CPU, both fighters' command
 * state, the scheduler's task descriptor, and the matcher scratch stack. */
vf2_status fr_key_task_run(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    static uint8_t saved[2][KEY_SAVE_SIZE];
    static uint8_t task_saved[KEY_TASK_SAVE];
    uint8_t saved_stack[KEY_MATCH_STACK_SAVE];
    const uint32_t stack = cpu->registers[1];
    const int needs_stack = cpu->registers[29] == 0x00510880u &&
        stack >= VF2_WORK_RAM_BASE &&
        stack <= VF2_WORK_RAM_BASE + VF2_WORK_RAM_SIZE - KEY_MATCH_STACK_SAVE;
    const vf2_i960_cpu before = *cpu;
    const uint32_t task = cpu->registers[16u + 13u];
    uint32_t fighter[2] = {0u, 0u};
    vf2_status status = VF2_OK;
    size_t i = 0u;

    status = vf2_model2a_read_u32(m, UINT32_C(0x00500804), &fighter[0]);
    if (status == VF2_OK) {
        status = vf2_model2a_read_u32(m, UINT32_C(0x00500808), &fighter[1]);
    }
    for (i = 0u; status == VF2_OK && i < 2u; ++i) {
        status = vf2_model2a_read(m, fighter[i] + KEY_SAVE_START, saved[i],
                                  KEY_SAVE_SIZE);
    }
    if (status == VF2_OK) {
        status = vf2_model2a_read(m, task, task_saved, KEY_TASK_SAVE);
    }
    if (status != VF2_OK) {
        return status;
    }
    if (needs_stack) {
        status = vf2_model2a_read(m, stack, saved_stack, sizeof(saved_stack));
        if (status != VF2_OK) return status;
    }
    status = fr_run_entered(m, cpu, fr_key_task_1b9ac);
    if (status == VF2_ERROR_UNSUPPORTED) {
        *cpu = before;
        for (i = 0u; i < 2u; ++i) {
            if (vf2_model2a_write(m, fighter[i] + KEY_SAVE_START, saved[i],
                                  KEY_SAVE_SIZE) != VF2_OK) {
                return VF2_ERROR_OUT_OF_BOUNDS;
            }
        }
        if (needs_stack &&
            vf2_model2a_write(m, stack, saved_stack, sizeof(saved_stack)) != VF2_OK) {
            return VF2_ERROR_OUT_OF_BOUNDS;
        }
        if (vf2_model2a_write(m, task, task_saved, KEY_TASK_SAVE) != VF2_OK) {
            return VF2_ERROR_OUT_OF_BOUNDS;
        }
    }
    return status;
}
