/* Game-display task body at 0x2b1f8, including the round-start banner.
 *
 * 0x2b1f8 (task word at g13):
 *   - runtime flag 0x508000 bit 5 set: return at once;
 *   - task word bit 30 clear: draw the HUD with fr_display_hud_run:
 *     both life bars (0x2c5f0), the round timer (0x2cae0, unless bit 25
 *     is set), the win markers (0x2c770) and the credit text (0x2b27c),
 *     then store the task word back without bit 28;
 *   - bits 24, 23 and 21 call the event helpers 0x2b9fc, 0x2bf50 and
 *     0x2b950 (not ported here);
 *   - call 0x2ab94, then return if task bit 26 is set, else call the mode
 *     handler [0x3178c + byte 0x500048 * 4].
 *
 * 0x2ab94 loads both fighter records into g7/g8, counts down the timers at
 * task bytes 0x6d and 0x6e (each stored back as a halfword, so the byte
 * after it is cleared), services bit 16's byte list and bit 13's reset-only
 * leg, then flushes one byte of the 16-entry event ring at task + 0x5c
 * to the sound latch 0x01c00008 when its head (0x5b) and tail (0x6c)
 * differ, and stores the ring indices and the task word back. Other
 * pending events and the in-fight phases 8 and 9 stay gated.
 *
 * The simple mode handlers 0x2db88..0x2db90 branch to 0x2dae8, which
 * decrements the signed halfword at 0x50004a. Mode 1 (0x2ccd0) draws the
 * round banner before that decrement. So does 0x2d174 (mode
 * 18, after the round's replay) on the seven frames in eight where the low
 * bits of the frame counter 0x500020 are nonzero; on the eighth it first
 * redraws the blinking result text (fr_result_blink_run). */
#include "vf2/recovered/fight_display_task.h"

#include "fight_frame_internal.h"

#define DISPLAY_TASK_ENTRY UINT32_C(0x0002b1f8)
#define RUNTIME_FLAGS UINT32_C(0x00508000)
#define FIGHTER0_RECORD UINT32_C(0x00500804)
#define FIGHTER1_RECORD UINT32_C(0x00500808)
#define RUN_MODE UINT32_C(0x0050002b)
#define RUN_PHASE UINT32_C(0x00500031)
#define MODE_INDEX UINT32_C(0x00500048)
#define MODE_HANDLERS UINT32_C(0x0003178c)
#define MODE_COUNTER UINT32_C(0x0050004a)
#define FRAME_COUNTER UINT32_C(0x00500020)
#define ROUND_BANNER_HANDLER UINT32_C(0x0002ccd0)
/* Mode 18, the screen after the round's replay. */
#define RESULT_HANDLER UINT32_C(0x0002d174)
#define STAGE_LOAD_HANDLER UINT32_C(0x0002db04)
#define STAGE_LOAD_WAIT_HANDLER UINT32_C(0x0002db88)
#define SOUND_LATCH UINT32_C(0x01c00008)

/* Event bits 0x2ab94 services before the phase check. */
#define PENDING_EVENT_BITS UINT32_C(0x000fe700)
#define RESET_CHANNELS_BIT (UINT32_C(1) << 13u)
#define QUEUE_LIST_BIT (UINT32_C(1) << 16u)
#define UNPORTED_EVENT_BITS (PENDING_EVENT_BITS & ~(RESET_CHANNELS_BIT | QUEUE_LIST_BIT))
/* Task bits whose helpers run before 0x2ab94 is called. */
#define PRE_EVENT_BITS UINT32_C(0x01a00000)

#define G(n) cpu->registers[16u + (n)]

static vf2_status read_u8(vf2_model2a *machine, uint32_t address, uint32_t *value)
{
    uint8_t byte = 0u;
    const vf2_status status = vf2_model2a_read(machine, address, &byte, 1u);

    *value = byte;
    return status;
}

static vf2_status write_u8(vf2_model2a *machine, uint32_t address, uint32_t value)
{
    const uint8_t byte = (uint8_t)value;

    return vf2_model2a_write(machine, address, &byte, 1u);
}

static vf2_status write_halfword(vf2_model2a *machine, uint32_t address, uint32_t value)
{
    const uint8_t bytes[2] = {(uint8_t)value, (uint8_t)(value >> 8u)};

    return vf2_model2a_write(machine, address, bytes, sizeof(bytes));
}

static vf2_status read_halfword(vf2_model2a *machine, uint32_t address, uint32_t *value)
{
    uint8_t bytes[2] = {0u, 0u};
    const vf2_status status = vf2_model2a_read(machine, address, bytes, sizeof(bytes));

    *value = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u);
    return status;
}

static void set_bit_condition(vf2_i960_cpu *cpu, int bit_set)
{
    cpu->arithmetic_control =
        (cpu->arithmetic_control & ~UINT32_C(7)) | (bit_set ? 2u : 0u);
    cpu->compare_result =
        bit_set ? VF2_I960_COMPARE_EQUAL : VF2_I960_COMPARE_NONE;
}

static vf2_status finish(vf2_model2a *machine, vf2_i960_cpu *cpu,
                         uint64_t instructions, uint64_t nested)
{
    cpu->executed_instructions += instructions;
    cpu->procedure_calls += nested;
    cpu->procedure_returns += nested;
    if (nested != 0u &&
        cpu->local_frame_depth + 1u > cpu->maximum_local_frame_depth) {
        cpu->maximum_local_frame_depth = cpu->local_frame_depth + 1u;
    }
    return vf2_i960_cpu_return_procedure(cpu, machine);
}

/* Down-counter at task + offset: if nonzero, store it minus one as a
 * halfword, and add the step's instructions to *instructions. */
static vf2_status count_down(vf2_model2a *machine, uint32_t address,
                             uint64_t *instructions)
{
    uint32_t value = 0u;
    vf2_status status = read_u8(machine, address, &value);

    if (status != VF2_OK) {
        return status;
    }
    *instructions += 4u;
    if (value != 0u) {
        *instructions += 1u;
        status = write_halfword(machine, address, value - 1u);
    }
    return status;
}

/* 0x2b180 / 0x2b194: enqueue one byte without a procedure frame. */
static void queue_event(fr_ctx *x, uint32_t task, uint32_t *head, uint8_t value,
                        uint32_t continuation)
{
    fr_stob(x, task + 0x5cu + *head, value);
    *head = (*head + 1u) & 15u;
    FR_G(x, 14) = continuation;
}

/* Mode 21 paints the stage loading screen once. The alternate overlay
 * arm is still gated before the task writes anything. */
static void stage_load_screen_2db04(fr_ctx *x)
{
    FR_G(x, 9) = 0x01000000u;
    FR_G(x, 0) = 62u;
    FR_G(x, 1) = 48u;
    fr_n(x, 3u);
    fr_call(x, 0x8ef0u, fr_fill_text_8ef0);
    fr_stos(x, 0x0100a004u, 0u);
    fr_stos(x, 0x0100a00cu, 0u);
    FR_G(x, 9) = 0x01004000u;
    FR_G(x, 0) = 0x02a6d916u;
    fr_n(x, 6u);
    fr_call(x, 0x8f1cu, fr_put_block_8f1c);
    (void)fr_bit(x, 6u, fr_ldob(x, fr_ld(x, 0x0050016cu) + 0x3351u));
    fr_stos(x, MODE_COUNTER, fr_ldos(x, MODE_COUNTER) - 1u);
    fr_n(x, 7u); /* Load/test, branch, then the shared decrement body. */
}

/* The active HUD uses the same life-bar, timer and text routines. Stop
 * before the event queue and mode dispatch rather than interpreting
 * the HUD along with those still-unported bodies. */
vf2_status fr_active_display_hud(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t runtime, task_word;
    vf2_status status;

    if (!machine || !cpu || cpu->ip != DISPLAY_TASK_ENTRY ||
        cpu->local_frame_depth != 2u)
        return VF2_ERROR_UNSUPPORTED;
    runtime = fr_ld(&x, RUNTIME_FLAGS);
    task_word = fr_ld(&x, G(13));
    if (x.status != VF2_OK || (runtime & (1u << 5u)) != 0u ||
        (task_word & ((1u << 30u) | PRE_EVENT_BITS)) != 0u)
        return VF2_ERROR_UNSUPPORTED;

    cpu->registers[15] = runtime;
    cpu->registers[3] = task_word;
    fr_cc(&x, VF2_I960_COMPARE_NONE);
    fr_n(&x, 4u);
    status = fr_display_hud_run(machine, cpu, task_word);
    if (status != VF2_OK)
        return status;
    /* The print call at 0x2b230 leaves the caller's architectural RIP. */
    cpu->registers[2] = 0x2b234u;
    cpu->registers[3] = task_word & ~(1u << 28u);
    fr_cc(&x, VF2_I960_COMPARE_NONE);
    fr_n(&x, 3u);
    cpu->ip = 0x2b25cu;
    return VF2_OK;
}

vf2_status vf2_fight_display_task_2b1f8(vf2_model2a *machine,
                                        vf2_i960_cpu *cpu)
{
    uint32_t runtime = 0u;
    uint32_t task_word = 0u;
    uint32_t run_mode = 0u;
    uint32_t phase = 0u;
    uint32_t mode_index = 0u;
    uint32_t handler = 0u;
    uint32_t fighter0 = 0u;
    uint32_t fighter1 = 0u;
    uint32_t head = 0u;
    uint32_t tail = 0u;
    uint32_t counter = 0u;
    uint32_t frame = 0u;
    uint64_t helper = 0u;
    uint32_t list_length = 0u;
    uint32_t sound_side = 0u;
    uint8_t event_list[4] = {0u};
    uint32_t task = 0u;
    int hud = 0;
    int bit26 = 0;
    vf2_status status = VF2_OK;

    if (machine == NULL || cpu == NULL || cpu->ip != DISPLAY_TASK_ENTRY ||
        cpu->local_frame_depth == 0u) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    task = G(13);

    /* Every read that decides the path comes first, so a refusal leaves
     * the machine untouched. */
    status = vf2_model2a_read_u32(machine, RUNTIME_FLAGS, &runtime);
    if (status != VF2_OK) {
        return status;
    }
    if ((runtime & (1u << 5u)) != 0u) {
        set_bit_condition(cpu, 1);
        return finish(machine, cpu, 3u, 0u);
    }
    status = vf2_model2a_read_u32(machine, task, &task_word);
    if (status == VF2_OK) status = read_u8(machine, RUN_MODE, &run_mode);
    if (status == VF2_OK) status = read_u8(machine, RUN_PHASE, &phase);
    if (status == VF2_OK) status = read_u8(machine, MODE_INDEX, &mode_index);
    if (status == VF2_OK) {
        status = vf2_model2a_read_u32(machine, MODE_HANDLERS + mode_index * 4u, &handler);
    }
    if (status != VF2_OK) {
        return status;
    }
    hud = (task_word & (1u << 30u)) == 0u;
    if (hud) {
        task_word &= ~(UINT32_C(1) << 28u);
    }
    bit26 = (task_word & (1u << 26u)) != 0u;
    if ((task_word & (PRE_EVENT_BITS | UNPORTED_EVENT_BITS)) != 0u ||
        (run_mode != 2u && run_mode != 3u && (phase == 8u || phase == 9u)) ||
        (!bit26 && handler != STAGE_LOAD_WAIT_HANDLER &&
         handler != UINT32_C(0x0002db8c) && handler != UINT32_C(0x0002db90) &&
         handler != RESULT_HANDLER && handler != ROUND_BANNER_HANDLER &&
         handler != STAGE_LOAD_HANDLER)) {
        return VF2_ERROR_UNSUPPORTED;
    }
    if (!bit26 && (handler == ROUND_BANNER_HANDLER || handler == STAGE_LOAD_HANDLER)) {
        fr_ctx check = {machine, cpu, VF2_OK};
        const uint32_t base = fr_ld(&check, UINT32_C(0x0050016c));
        const uint32_t overlay = fr_ldob(&check, base + 0x3351u);

        if (check.status != VF2_OK) {
            return check.status;
        }
        if ((overlay & (1u << 6u)) != 0u) {
            return VF2_ERROR_UNSUPPORTED;
        }
    }
    if ((task_word & RESET_CHANNELS_BIT) != 0u) {
        uint32_t digits = 0u;
        status = read_halfword(machine, UINT32_C(0x005000a2), &digits);
        if (status == VF2_OK) status = read_u8(machine, UINT32_C(0x0050004c), &sound_side);
        if (status != VF2_OK) {
            return status;
        }
        /* Only the channel reset, not the optional digit sequences. */
        if (digits != 0u) {
            return VF2_ERROR_UNSUPPORTED;
        }
    }
    if ((task_word & QUEUE_LIST_BIT) != 0u) {
        for (list_length = 0u; list_length < sizeof(event_list); ++list_length) {
            status = vf2_model2a_read(machine, UINT32_C(0x0002b1ad) + list_length,
                                     &event_list[list_length], 1u);
            if (status != VF2_OK) {
                return status;
            }
            if (event_list[list_length] == UINT8_MAX) {
                break;
            }
        }
        if (list_length == sizeof(event_list)) {
            return VF2_ERROR_UNSUPPORTED;
        }
    }
    if (!bit26 && handler == RESULT_HANDLER) {
        status = vf2_model2a_read_u32(machine, FRAME_COUNTER, &frame);
        if (status != VF2_OK) {
            return status;
        }
    }

    /* 0x2b20c: the HUD, while task bit 30 is clear. */
    if (hud) {
        status = fr_display_hud_run(machine, cpu, task_word);
        if (status != VF2_OK) {
            return status;
        }
    }

    /* 0x2ab94 */
    status = vf2_model2a_read_u32(machine, FIGHTER0_RECORD, &fighter0);
    if (status == VF2_OK) status = vf2_model2a_read_u32(machine, FIGHTER1_RECORD, &fighter1);
    if (status == VF2_OK) status = read_u8(machine, task + 0x5bu, &head);
    if (status == VF2_OK) status = read_u8(machine, task + 0x6cu, &tail);
    if (status != VF2_OK) {
        return status;
    }
    G(7) = fighter0;
    G(8) = fighter1;
    helper = 5u;
    status = count_down(machine, task + 0x6du, &helper);
    if (status == VF2_OK) status = count_down(machine, task + 0x6eu, &helper);
    if (status != VF2_OK) {
        return status;
    }
    if ((task_word & QUEUE_LIST_BIT) != 0u) {
        fr_ctx events = {machine, cpu, VF2_OK};
        uint32_t i = 0u;

        task_word &= ~QUEUE_LIST_BIT;
        for (i = 0u; i < list_length; ++i) {
            queue_event(&events, task, &head, event_list[i], UINT32_C(0x0002ac5c));
        }
        if (events.status != VF2_OK) {
            return events.status;
        }
        helper += 6u + 8u * list_length; /* setup, sentinel check and loop */
    }
    if ((task_word & RESET_CHANNELS_BIT) != 0u) {
        fr_ctx events = {machine, cpu, VF2_OK};
        uint32_t i = 0u;

        task_word &= ~RESET_CHANNELS_BIT;
        for (i = 0u; i < 4u; ++i) {
            queue_event(&events, task, &head, (uint8_t)(31u + 32u * i),
                        UINT32_C(0x0002ae90) + 8u * i);
        }
        if (events.status != VF2_OK) {
            return events.status;
        }
        /* The zero digit count exits after one extra compare for side 2. */
        helper += sound_side <= 1u ? 31u : 32u;
    }
    helper += 10u; /* the ten pending-event bit tests */
    helper += run_mode == 2u ? 3u : run_mode == 3u ? 5u : 10u;

    /* 0x2b154: flush one queued event byte to the sound latch. */
    helper += 1u;
    if (head != tail) {
        uint32_t event = 0u;
        status = read_u8(machine, task + 0x5cu + tail, &event);
        if (status != VF2_OK) {
            return status;
        }
        tail = (tail + 1u) & 15u;
        status = write_u8(machine, SOUND_LATCH, event);
        if (status != VF2_OK) {
            return status;
        }
        helper += 4u;
    }
    status = write_u8(machine, task + 0x5bu, head);
    if (status == VF2_OK) status = write_u8(machine, task + 0x6cu, tail);
    if (status == VF2_OK) status = vf2_model2a_write_u32(machine, task, task_word);
    if (status != VF2_OK) {
        return status;
    }
    helper += 4u;

    set_bit_condition(cpu, bit26);
    if (bit26) {
        return finish(machine, cpu, 8u + helper + 2u, 1u);
    }

    if (handler == ROUND_BANNER_HANDLER) {
        fr_ctx draw = {machine, cpu, VF2_OK};

        fr_call(&draw, ROUND_BANNER_HANDLER, fr_round_banner_2ccd0);
        if (draw.status != VF2_OK) {
            return draw.status;
        }
        /* callx and the handler's return were counted by fr_call. */
        return finish(machine, cpu, 8u + helper + 4u, 1u);
    }

    if (handler == STAGE_LOAD_HANDLER) {
        fr_ctx draw = {machine, cpu, VF2_OK};
        fr_call(&draw, STAGE_LOAD_HANDLER, stage_load_screen_2db04);
        if (draw.status != VF2_OK) {
            return draw.status;
        }
        return finish(machine, cpu, 8u + helper + 4u, 1u);
    }

    /* Mode handler stub: b 0x2dae8; ldis; lda -1; stis; ret. */
    status = read_halfword(machine, MODE_COUNTER, &counter);
    if (status == VF2_OK) {
        status = write_halfword(machine, MODE_COUNTER, (counter - 1u) & 0xffffu);
    }
    if (status != VF2_OK) {
        return status;
    }
    if (handler == RESULT_HANDLER) {
        if ((frame & 7u) == 0u) {
            /* The blinking text first; cc is what its routine left. */
            status = fr_result_blink_run(machine, cpu, frame);
            if (status != VF2_OK) {
                return status;
            }
            return finish(machine, cpu, 8u + helper + 5u + 9u, 2u);
        }
        /* ld, shlo, shro, cmpobne (0 against the nonzero low bits of the
         * frame counter: less), b 0x2dae8, then the shared stub. */
        cpu->arithmetic_control =
            (cpu->arithmetic_control & ~UINT32_C(7)) | 4u;
        cpu->compare_result = VF2_I960_COMPARE_LESS;
        return finish(machine, cpu, 8u + helper + 5u + 9u, 2u);
    }
    /* bbs, ldob, ld, callx, the five-instruction stub and the final ret. */
    return finish(machine, cpu, 8u + helper + 5u + 5u, 2u);
}
