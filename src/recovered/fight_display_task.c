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

/* The initial fight display clears three text panels; later active
 * modes use the shared counter step without redrawing those panels. */
static void clear_fight_panels(fr_ctx *x)
{
    static const struct {
        uint32_t address, columns, rows, resume;
    } panels[] = {
        {0x1000530u, 13u, 3u, 0x2ce54u},
        {0x1000a20u, 32u, 7u, 0x2ce68u},
        {0x1001420u, 31u, 3u, 0x2ce7cu}
    };
    for (unsigned i = 0u; i < sizeof(panels) / sizeof(panels[0]); ++i) {
        FR_G(x, 9) = panels[i].address;
        FR_G(x, 0) = panels[i].columns;
        FR_G(x, 1) = panels[i].rows;
        fr_n(x, 3u);
        x->cpu->ip = panels[i].resume;
        fr_call(x, 0x8ef0u, fr_fill_text_8ef0);
    }
    fr_n(x, 1u);
    fr_stos(x, MODE_COUNTER, fr_ldis(x, MODE_COUNTER) - 1u);
    fr_n(x, 3u);
}

/* The large digits are two tiles wide by three high in a shared sheet.
 * The character variant first maps the code to a glyph index. */
static void fight_clock_glyph(fr_ctx *x, int numeric)
{
    const uint32_t sheet = 0x02a68186u;
    const uint32_t base = fr_ldos(x, sheet);
    const uint32_t code = FR_G(x, 0);
    const uint32_t glyph = numeric ? 40u + code : fr_ldob(x, 0x0201ed50u + code);
    const uint32_t first = sheet + 16u + (glyph & ~7u) * 12u + (glyph & 7u) * 4u;
    const uint32_t origin = FR_G(x, 9);

    for (unsigned row = 0u; row < 3u; ++row)
        for (unsigned col = 0u; col < 2u; ++col)
            fr_stos(x, origin + 128u * row + 2u * col,
                    base + fr_ldos(x, first + 32u * row + 2u * col));
    FR_G(x, 9) = origin + 4u;
    fr_n(x, numeric ? 83u : 82u);
    fr_cc(x, VF2_I960_COMPARE_EQUAL);
}

static void fight_clock_character(fr_ctx *x) { fight_clock_glyph(x, 0); }
static void fight_clock_digit(fr_ctx *x) { fight_clock_glyph(x, 1); }

static void fight_clock_call(fr_ctx *x, uint32_t code, uint32_t resume, int digit)
{
    FR_G(x, 0) = code;
    x->cpu->ip = resume;
    fr_call(x, digit ? 0x932cu : 0x9294u,
            digit ? fight_clock_digit : fight_clock_character);
}

static void fight_clock_time(fr_ctx *x)
{
    uint32_t ticks = FR_G(x, 0);

    fr_cmpo(x, 360000u, ticks);
    fr_n(x, 2u);
    if (ticks >= 360000u) {
        static const uint32_t codes[] = {45u,45u,34u,45u,45u,39u,45u,45u};
        static const uint32_t resumes[] = {
            0x2cc40u,0x2cc48u,0x2cc54u,0x2cc60u,0x2cc68u,0x2cc74u,0x2cc80u,0x2cc88u
        };
        for (unsigned i = 0u; i < sizeof(codes) / sizeof(codes[0]); ++i) {
            if (i != 0u)
                FR_G(x, 9) -= 8u;
            fight_clock_call(x, codes[i], resumes[i], 0);
        }
        fr_n(x, 12u);
        return;
    }

    fr_n(x, 2u);
    fight_clock_call(x, ticks % 10u, 0x2cbb8u, 1);
    FR_G(x, 9) -= 8u;
    ticks /= 10u;
    fr_n(x, 3u);
    fight_clock_call(x, ticks % 10u, 0x2cbc8u, 1);
    FR_G(x, 9) -= 8u;
    fr_n(x, 2u);
    fight_clock_call(x, 34u, 0x2cbd4u, 0);
    FR_G(x, 9) -= 8u;
    ticks /= 10u;
    fr_n(x, 3u);
    fight_clock_call(x, ticks % 10u, 0x2cbe4u, 1);
    ticks /= 10u;
    fr_cmpo(x, 0u, ticks);
    fr_n(x, 3u);
    if (!ticks)
        return;
    FR_G(x, 9) -= 8u;
    fr_n(x, 3u);
    fight_clock_call(x, ticks % 6u, 0x2cc00u, 1);
    ticks /= 6u;
    fr_cmpo(x, 0u, ticks);
    fr_n(x, 2u);
    if (!ticks)
        return;
    FR_G(x, 9) -= 8u;
    fr_n(x, 2u);
    fight_clock_call(x, 39u, 0x2cc14u, 0);
    FR_G(x, 9) -= 8u;
    fr_n(x, 2u);
    fight_clock_call(x, ticks % 10u, 0x2cc20u, 1);
    FR_G(x, 0) = ticks / 10u;
    fr_cmpo(x, 0u, FR_G(x, 0));
    fr_n(x, 3u);
    if (FR_G(x, 0)) {
        FR_G(x, 9) -= 8u;
        fr_n(x, 1u);
        fight_clock_call(x, FR_G(x, 0), 0x2cc34u, 1);
    }
}

static void advance_fight_clock(fr_ctx *x)
{
    const uint32_t side = fr_ldob(x, 0x50004cu);
    fr_cmpo(x, 1u, side);
    fr_n(x, 2u);
    if (side <= 1u) {
        const uint32_t base = fr_ld(x, 0x500070u);
        const uint32_t remaining = fr_ldos(x, 0x500028u);
        uint32_t period = fr_ldob(x, 0x500090u) << 6u;
        fr_n(x, 6u);
        if (fr_bit(x, 4u, fr_ld(x, 0x500068u))) {
            period >>= 1u;
            fr_n(x, 1u);
        }
        const uint32_t stage = fr_ldob(x, 0x500054u);
        fr_cmpo(x, 11u, stage);
        fr_n(x, 2u);
        if (stage < 11u) {
            FR_G(x, 0) = base + ((100u * (period - remaining)) >> 6u);
            FR_G(x, 9) = 0x10015f4u;
            fr_n(x, 6u);
            x->cpu->ip = 0x2cee4u;
            fr_call(x, 0x2cba0u, fight_clock_time);
            FR_G(x, 9) = 0x1001758u;
            FR_G(x, 0) = 0x2a6ba92u;
            fr_n(x, 2u);
            x->cpu->ip = 0x2cef8u;
            fr_call(x, 0x8f1cu, fr_put_block_8f1c);
        }
    }
    fr_stos(x, MODE_COUNTER, fr_ldis(x, MODE_COUNTER) - 1u);
    fr_n(x, 4u);
}

static void step_display_counter(fr_ctx *x)
{
    fr_stos(x, MODE_COUNTER, fr_ldis(x, MODE_COUNTER) - 1u);
    fr_n(x, 4u);
}


/* The opening frame draws the same panels as the round banner, but
 * starts the clock from the saved time rather than drawing round text. */
static void display_opening(fr_ctx *x)
{
    x->cpu->ip = 0x2c96cu;
    fr_call(x, 0x2c9b4u, fr_round_banner_frame_2c9b4);
    x->cpu->ip = 0x2c970u;
    fr_call(x, 0x2cc8cu, fr_round_banner_names_2cc8c);

    const uint32_t side = fr_ldob(x, 0x50004cu);
    fr_cmpo(x, 1u, side);
    fr_n(x, 2u);
    if (side <= 1u) {
        const uint32_t stage = fr_ldob(x, 0x500054u);
        fr_cmpo(x, 11u, stage);
        fr_n(x, 2u);
        if (stage < 11u) {
            FR_G(x, 0) = fr_ld(x, 0x500070u);
            FR_G(x, 9) = 0x10015f4u;
            fr_n(x, 2u);
            x->cpu->ip = 0x2c99cu;
            fr_call(x, 0x2cba0u, fight_clock_time);
            FR_G(x, 9) = 0x1001758u;
            FR_G(x, 0) = 0x2a6ba92u;
            fr_n(x, 2u);
            x->cpu->ip = 0x2c9b0u;
            fr_call(x, 0x8f1cu, fr_put_block_8f1c);
        }
    }
    step_display_counter(x);
}

static void display_ready(fr_ctx *x)
{
    FR_G(x, 9) = 0x01000a20u;
    FR_G(x, 0) = 0x02a6ab98u;
    fr_n(x, 2u);
    x->cpu->ip = 0x2ce3cu;
    fr_call(x, 0x8f1cu, fr_put_block_8f1c);
    step_display_counter(x);
}

/* The first results frame clears the prior banner and selects the
 * original artwork for a win, a ring-out, a timeout, or a draw. */
static void display_round_result(fr_ctx *x)
{
    const uint32_t winner = fr_ldob(x, 0x50004du);
    FR_G(x, 9) = 0x01000b2eu;
    FR_G(x, 0) = 17u;
    FR_G(x, 1) = 3u;
    fr_n(x, 3u);
    x->cpu->ip = 0x2cf10u;
    fr_call(x, 0x8ef0u, fr_fill_text_8ef0);
    fr_stob(x, MODE_INDEX, 9u);
    fr_cmpo(x, 2u, winner);
    fr_n(x, 4u);
    if (winner == 2u) {
        FR_G(x, 9) = 0x01000a22u;
        FR_G(x, 0) = 0x02a6a6cau;
        x->cpu->ip = 0x2cf9cu;
    } else {
        const uint32_t ending = fr_ldob(x, 0x500050u);
        fr_cmpo(x, 0u, ending);
        fr_n(x, 2u);
        if (ending == 0u) {
            FR_G(x, 9) = 0x01000a30u;
            FR_G(x, 0) = 0x02a6aaacu;
            x->cpu->ip = 0x2cf84u;
        } else {
            fr_cmpo(x, 1u, ending);
            fr_n(x, 2u);
            if (ending == 1u) {
                FR_G(x, 9) = 0x01000a14u;
                FR_G(x, 0) = 0x02a6add6u;
                x->cpu->ip = 0x2cf6cu;
            } else {
                FR_G(x, 9) = 0x01000a0eu;
                FR_G(x, 0) = 0x02a6b144u;
                x->cpu->ip = 0x2cf54u;
            }
        }
    }
    fr_n(x, 2u);
    fr_call(x, 0x8f1cu, fr_put_block_8f1c);
    step_display_counter(x);
}

static void display_match_result(fr_ctx *x)
{
    fr_stob(x, MODE_INDEX, 9u);
    FR_G(x, 9) = 0x01000a00u;
    FR_G(x, 0) = 64u;
    FR_G(x, 1) = 28u;
    fr_n(x, 5u);
    x->cpu->ip = 0x2cfc4u;
    fr_call(x, 0x8ef0u, fr_fill_text_8ef0);

    const uint32_t side = fr_ldob(x, 0x50004cu);
    fr_cmpo(x, 1u, side);
    fr_n(x, 2u);
    int alternate = side > 1u;
    if (!alternate) {
        const uint32_t choice = fr_ldob(x, 0x50004eu);
        fr_cmpo(x, side, choice);
        alternate = side == choice;
        fr_n(x, 3u);
    }
    FR_G(x, 9) = alternate ? 0x0100119au : 0x01001192u;
    FR_G(x, 0) = alternate ? 0x02a6b3feu : 0x02a6b610u;
    fr_n(x, 2u);
    x->cpu->ip = alternate ? 0x2d010u : 0x2cff8u;
    fr_call(x, 0x8f1cu, fr_put_block_8f1c);
    if (!alternate) fr_n(x, 1u);
    step_display_counter(x);
}

vf2_status fr_active_display_mode(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    const uint32_t flags = cpu ? cpu->registers[3] : 0u;
    uint32_t mode, handler;
    fr_body body;

    if (!machine || !cpu || cpu->ip != 0x2b260u || cpu->local_frame_depth != 2u)
        return VF2_ERROR_UNSUPPORTED;
    mode = fr_ldob(&x, MODE_INDEX);
    handler = fr_ld(&x, MODE_HANDLERS + 4u * mode);
    switch (handler) {
    case 0x2c968u:
    case ROUND_BANNER_HANDLER:
        body = (fr_ldob(&x, fr_ld(&x, 0x50016cu) + 0x3351u) & 0x40u) == 0u ?
                   (handler == ROUND_BANNER_HANDLER ? fr_round_banner_2ccd0 : display_opening) :
                   NULL;
        break;
    case 0x2ce24u: case 0x2cfa0u: body = step_display_counter; break;
    case 0x2ce28u: body = display_ready; break;
    case 0x2ce40u: body = clear_fight_panels; break;
    case 0x2ce80u: body = advance_fight_clock; break;
    case 0x2cefcu: body = display_round_result; break;
    case 0x2cfa4u: body = display_match_result; break;
    default: body = NULL; break;
    }
    if (x.status != VF2_OK || (!(flags & (1u << 26u)) && body == NULL))
        return VF2_ERROR_UNSUPPORTED;

    fr_n(&x, 1u);
    if (!fr_bit(&x, 26u, flags)) {
        cpu->registers[3] = mode;
        cpu->registers[5] = handler;
        fr_n(&x, 2u);
        cpu->ip = 0x2b278u;
        fr_call(&x, handler, body);
    }
    if (x.status != VF2_OK)
        return x.status;
    fr_n(&x, 1u);
    return vf2_i960_cpu_return_procedure(cpu, machine);
}

/* Count both sound holds down and service one queued byte between
 * frames. Score-announcement branches with pending prompts are gated. */
/* Serialize a combo score on its own voice channel. The hold timer
 * defers restoring that channel's credit announcement. */
static void display_score_voice(fr_ctx *x, uint32_t task, unsigned side, uint32_t points,
                                 uint32_t *head, uint32_t *flags, uint32_t *hold)
{
    const int right = side != 0u;
    const uint32_t fighter = FR_G(x, 7u + side);
    const uint32_t rival = FR_G(x, 8u - side);
    const uint32_t tens = points / 10u;

    queue_event(x, task, head, right ? 0x9fu : 0x97u, right ? 0x2b01cu : 0x2af84u);
    queue_event(x, task, head, right ? 0x98u : 0x90u, right ? 0x2b024u : 0x2af8cu);
    *flags |= 1u << (12u - side);
    queue_event(x, task, head, right ? 0x5fu : 0x1fu, right ? 0x2b030u : 0x2af98u);
    queue_event(x, task, head, right ? 0x7fu : 0x3fu, right ? 0x2b038u : 0x2afa0u);
    fr_n(x, 30u);
    if (tens != 0u) {
        queue_event(x, task, head, (uint8_t)((right ? 96u : 32u) + tens),
                    right ? 0x2b050u : 0x2afb8u);
        fr_n(x, 5u);
    }
    queue_event(x, task, head, (uint8_t)((right ? 64u : 0u) + points % 10u),
                right ? 0x2b060u : 0x2afc0u);
    *flags &= ~(1u << 13u);
    *hold = 36u;
    fr_cmpo(x, 30u, points);
    fr_n(x, right ? 11u : 9u);
    if (points < 30u) {
        static const uint32_t fields[] = {0x1a4u, 0x1a4u, 0x828u};
        static const unsigned bits[] = {18u, 14u, 14u};
        int keep = 0;
        for (unsigned i = 0u; i < 3u; ++i) {
            fr_n(x, 2u);
            if (fr_bit(x, bits[i], fr_ld(x, (i == 1u ? rival : fighter) + fields[i]))) {
                keep = 1;
                break;
            }
        }
        if (!keep) {
            *hold >>= 1u;
            fr_n(x, 1u);
        }
    }
    fr_stob(x, task + 0x6du + side, *hold);
    fr_n(x, 1u);
}

static void display_restore_voice(fr_ctx *x, uint32_t task, unsigned side, uint32_t credits,
                                   uint32_t human, uint32_t both, uint32_t *head,
                                   uint32_t *flags, uint32_t hold)
{
    const int right = side != 0u;
    const uint32_t bit = 1u << (12u - side);
    fr_n(x, 1u);
    if (hold != 0u) return;
    fr_n(x, 1u);
    if (!(*flags & bit)) return;

    *flags &= ~bit;
    queue_event(x, task, head, right ? 0x9fu : 0x97u, right ? 0x2b10cu : 0x2b0b8u);
    queue_event(x, task, head, right ? 0x5fu : 0x1fu, right ? 0x2b114u : 0x2b0c0u);
    queue_event(x, task, head, right ? 0x7fu : 0x3fu, right ? 0x2b11cu : 0x2b0c8u);
    fr_n(x, 20u);
    if (human == (right ? 0u : 1u)) return;
    fr_n(x, 1u);
    if (!credits) return;
    fr_n(x, 1u);
    if (human != side) {
        fr_n(x, 1u);
        if (both != side) return;
    }
    const uint32_t tens = credits / 10u;
    fr_n(x, 3u);
    if (tens) {
        queue_event(x, task, head, (uint8_t)((right ? 96u : 32u) + tens),
                    right ? 0x2b144u : 0x2b0f0u);
        fr_n(x, 7u);
    }
    queue_event(x, task, head, (uint8_t)((right ? 64u : 0u) + credits % 10u),
                right ? 0x2b154u : 0x2b0f8u);
    fr_n(x, right ? 8u : 6u);
}

static void active_display_sound_queue(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 13);
    uint32_t head = fr_ldob(x, task + 0x5bu);
    uint32_t tail = fr_ldob(x, task + 0x6cu);
    uint32_t flags = fr_ld(x, task);
    const uint32_t mode = fr_ldob(x, RUN_MODE);
    const uint32_t phase = fr_ldob(x, RUN_PHASE);
    uint32_t holds[2];

    FR_G(x, 7) = fr_ld(x, FIGHTER0_RECORD);
    FR_G(x, 8) = fr_ld(x, FIGHTER1_RECORD);
    fr_n(x, 5u);
    for (unsigned i = 0u; i < 2u; ++i) {
        const uint32_t offset = task + 0x6du + i;
        holds[i] = fr_ldob(x, offset);
        fr_n(x, 4u);
        if (holds[i]) {
            fr_stos(x, offset, holds[i] - 1u);
            fr_n(x, 1u);
        }
    }
    fr_n(x, 10u);
    if (flags & QUEUE_LIST_BIT) {
        uint32_t pointer = 0x2b1adu;

        flags &= ~QUEUE_LIST_BIT;
        fr_n(x, 4u);
        for (;;) {
            const uint32_t cue = fr_ldob(x, pointer++);
            fr_cmpo(x, cue, UINT8_MAX);
            fr_n(x, 2u);
            if (cue == UINT8_MAX || x->status != VF2_OK) break;
            queue_event(x, task, &head, (uint8_t)cue, 0x2ac5cu);
            fr_n(x, 6u);
        }
    }
    if (flags & (1u << 14u)) {
        const uint32_t announced = fr_ldob(x, 0x500065u);
        const uint32_t side = fr_ldob(x, 0x50004cu);
        flags &= ~(1u << 14u);
        fr_n(x, 5u);
        if (announced == 0u) {
            fr_n(x, 1u);
            if (side == 1u) fr_n(x, 1u);
            else {
                queue_event(x, task, &head, 0x92u, 0x2ae48u);
                fr_n(x, 5u);
            }
        } else {
            fr_n(x, 1u);
            if (announced == 1u) {
                fr_n(x, 2u);
                if (side == 0u) fr_n(x, 1u);
                else {
                    queue_event(x, task, &head, 0x9au, 0x2ae48u);
                    fr_n(x, 5u);
                }
            }
        }
    }
    if (mode == 2u || mode == 3u) {
        fr_n(x, mode == 2u ? 3u : 5u);
    } else {
        fr_n(x, phase == 8u ? 8u : 10u);
        if (phase == 8u || phase == 9u) {
            for (unsigned i = 0u; i < 2u; ++i) {
                const uint32_t fighter = FR_G(x, 7u + i);
                const uint32_t points = fr_ldos(x, fighter + 0x1e20u);
                const uint32_t human = fr_ldob(x, 0x50004cu);
                fr_stos(x, fighter + 0x1e20u, 0u);
                fr_cmpo(x, 0u, points);
                fr_n(x, points ? 7u : 6u);
                if (points && human != 1u - i)
                    display_score_voice(x, task, i, points, &head, &flags, &holds[i]);
            }
            const uint32_t credits = fr_ldos(x, 0x5000a2u);
            const uint32_t human = fr_ldob(x, 0x50004cu);
            const uint32_t both = fr_ldob(x, 0x500066u);
            fr_n(x, 3u);
            for (unsigned i = 0u; i < 2u; ++i)
                display_restore_voice(x, task, i, credits, human, both, &head, &flags, holds[i]);
        }
    }

    fr_cmpo(x, head, tail);
    fr_n(x, 1u);
    if (head != tail) {
        fr_stob(x, SOUND_LATCH, fr_ldob(x, task + 0x5cu + tail));
        tail = (tail + 1u) & 15u;
        fr_n(x, 4u);
    }
    fr_stob(x, task + 0x5bu, head);
    fr_stob(x, task + 0x6cu, tail);
    fr_st(x, task, flags);
    fr_n(x, 3u);
}

vf2_status fr_active_display_events(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t task, phase, mode;
    if (!machine || !cpu || cpu->ip != 0x2b25cu || cpu->local_frame_depth != 2u)
        return VF2_ERROR_UNSUPPORTED;
    task = FR_G(&x, 13);
    phase = fr_ldob(&x, RUN_PHASE);
    mode = fr_ldob(&x, RUN_MODE);
    const uint32_t flags = fr_ld(&x, task);
    if (x.status != VF2_OK || (flags & ((PENDING_EVENT_BITS | (3u << 11u)) & ~((1u << 14u) | (3u << 11u) | QUEUE_LIST_BIT))) != 0u)
        return VF2_ERROR_UNSUPPORTED;
    if ((flags & QUEUE_LIST_BIT) && fr_ldob(&x, 0x2b1b0u) != UINT8_MAX)
        return VF2_ERROR_UNSUPPORTED;
    if (mode != 2u && mode != 3u && (phase == 8u || phase == 9u)) {
        const uint32_t fighter0 = fr_ld(&x, FIGHTER0_RECORD);
        const uint32_t fighter1 = fr_ld(&x, FIGHTER1_RECORD);
        if (!fighter0 || !fighter1 || x.status != VF2_OK)
            return VF2_ERROR_UNSUPPORTED;
    }

    cpu->ip = 0x2b260u;
    fr_call(&x, 0x2ab94u, active_display_sound_queue);
    return x.status;
}
