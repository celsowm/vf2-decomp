/* Round setup: selector 9 (in-fight) phase 2 of the frame dispatcher.
 *
 * 0xa6c0 dispatches on the game selector; selector 9 is 0xd380, whose
 * phase table at 0xcfbc sends phase 2 to 0xd94c. That routine runs once
 * when a round starts: it resets the fighter and stage descriptors,
 * queues the round's sound commands (0x43888), loads the stage's work
 * data (0x24314: copy lists, the 64-byte-wide texture strip at 0x579000
 * and its copies into 0x1004000 / 0x1006000), and advances the phase.
 *
 * Every routine is translated with the exact instruction count and the
 * condition code the ROM leaves. fr_round_dispatch_supported checks,
 * without writing, every branch the translation does not cover. */
#include "fight_frame_internal.h"

#define RD_PHASE UINT32_C(0x00500030)
#define RD_FLAGS UINT32_C(0x00500068)
#define RD_STAGE UINT32_C(0x00500064)
#define RD_STAGE_TABLE UINT32_C(0x0002502c)
#define RD_STAGE_HOOK_NONE UINT32_C(0x000244d0)
#define RD_STAGE_HOOK_SCROLL UINT32_C(0x000244d4)
#define RD_STAGE_WAIT UINT32_C(0x0000d844)
#define RD_ROUND_SETUP UINT32_C(0x0000d94c)
#define RD_PHASE_STEP UINT32_C(0x0000db80)
#define RD_ROUND_START UINT32_C(0x0000db98)
#define RD_WAIT_RELOAD UINT32_C(0x0000de64)
#define RD_WAIT UINT32_C(0x0000df38)
#define RD_FIGHT_START UINT32_C(0x0000df60)
#define RD_FIGHT UINT32_C(0x0000e474)
#define RD_TEXT_CLEAR UINT32_C(0x0000e544)
#define RD_STEP_E590 UINT32_C(0x0000e590)
#define RD_RESULT UINT32_C(0x0000e5a8)
#define RD_RESULT_WAIT UINT32_C(0x0000eb44)
#define RD_ROUND_CLOSE UINT32_C(0x0000edf4)
#define RD_REPLAY_WAIT UINT32_C(0x0000f0f4)
#define RD_FIGHT_READY UINT32_C(0x0000deb0)
#define RD_NEXT_ROUND UINT32_C(0x0000f61c)
#define RD_NEXT_ROUND_WAIT UINT32_C(0x0000f85c)
#define RD_STRIP UINT32_C(0x00579000)
#define RD_STRIP_STRIDE UINT32_C(1152)
/* A copy list longer than this is not a stage list. */
#define RD_LIST_LIMIT 4096u
#define RD_COUNT_LIMIT 0x00100000u

/* 0x43888: queue the sound command g0 in the 16-entry ring at 0x504020,
 * bracketed by the 0xe80004 handshake. While the game selector bit 2 or
 * 3 is set, a pending flag at 0x50016c->0x3351 bit 0 drops the command;
 * with 0x500068 bit 20 set, 0x9e.... commands are moved down by 0x20000. */
void fr_sound_queue_command(fr_ctx *x)
{
    uint32_t g0 = FR_G(x, 0);
    uint32_t count = 0u;

    fr_n(x, 2u);
    fr_cmpo(x, UINT32_C(0x00ae101f), g0);
    if (g0 != UINT32_C(0x00ae101f)) {
        const uint32_t masked = fr_ld(x, UINT32_C(0x0050002c)) & 0xcu;

        fr_n(x, 4u);
        fr_cmpo(x, 0u, masked);
        if (masked != 0u) {
            const uint32_t base = fr_ld(x, UINT32_C(0x0050016c));

            fr_n(x, 3u);
            if (fr_bit(x, 0u, fr_ldob(x, base + UINT32_C(0x3351)))) {
                return;
            }
        }
        fr_n(x, 2u);
        if (fr_bit(x, 20u, fr_ld(x, RD_FLAGS))) {
            const uint32_t high = g0 & UINT32_C(0x00ff0000);

            fr_n(x, 4u);
            fr_cmpo(x, UINT32_C(0x009e0000), high);
            if (high == UINT32_C(0x009e0000)) {
                g0 -= UINT32_C(0x00020000);
                FR_G(x, 0) = g0;
                fr_n(x, 2u);
            }
        }
    }
    fr_st(x, UINT32_C(0x00e80004), 33u);
    fr_st(x, UINT32_C(0x00e80004), 33u);
    count = fr_ldob(x, UINT32_C(0x00504001));
    fr_n(x, 7u);
    fr_cmpo(x, count, 16u);
    if (count < 16u) {
        const uint32_t index = fr_ldob(x, UINT32_C(0x00504003));

        fr_stob(x, UINT32_C(0x00504001), count + 1u);
        fr_st(x, UINT32_C(0x00504020) + index * 4u, g0);
        fr_stob(x, UINT32_C(0x00504003), (index + 1u) & 15u);
        fr_n(x, 8u);
    }
    fr_st(x, UINT32_C(0x00e80004), UINT32_C(0x421));
    fr_st(x, UINT32_C(0x00e80004), UINT32_C(0x421));
    fr_n(x, 3u);
}

/* 0x43abc, non-mode-1 sound_queue_output. The voice list is a second
 * ring: its words are script pointers, not the 0x43888 command words.
 * Opcodes 0 and 1 are an end marker and a command followed by a delay;
 * validate the selected opcode and all its inputs before popping a slot. */
vf2_status fr_sound_queue_output_run(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    const uint32_t task = cpu->registers[VF2_I960_G0_REGISTER + 13u];
    const uint32_t first = task + 0x40u;
    const uint32_t last = task + 0x74u;
    fr_ctx x = {machine, cpu, VF2_OK};
    const uint32_t mode = fr_ldob(&x, UINT32_C(0x00500f00));
    const uint32_t latch = fr_ldob(&x, UINT32_C(0x0050406b));
    const uint32_t counter = fr_ldos(&x, UINT32_C(0x00504070));
    const int pop_slot = (latch & 1u) != 0u || counter == 0u;
    uint32_t next_counter = counter;
    uint32_t rd = 0u;
    uint32_t wr = 0u;
    uint32_t stream = 0u;
    uint32_t opcode = 0u;
    uint32_t command = 0u;
    uint32_t delay = 0u;

    if (mode == 1u) {
        return VF2_ERROR_UNSUPPORTED;
    }
    if (pop_slot) {
        rd = fr_ld(&x, task + 0x7cu);
        wr = fr_ld(&x, task + 0x78u);
        if (x.status != VF2_OK) {
            return x.status;
        }
        if (rd < first || rd > last || ((rd - first) & 3u) != 0u ||
            wr < first || wr > last || ((wr - first) & 3u) != 0u) {
            return VF2_ERROR_UNSUPPORTED;
        }
        stream = fr_ld(&x, rd);
        next_counter = 0u;
    } else {
        stream = fr_ld(&x, UINT32_C(0x00504074));
        if (stream != 0u) {
            --next_counter;
        }
    }

    if ((!pop_slot || rd != wr) && stream != 0u && next_counter == 0u) {
        if (stream < VF2_MAIN_DATA_BASE ||
            stream - VF2_MAIN_DATA_BASE >= VF2_MAIN_DATA_PRIMARY_SIZE) {
            return VF2_ERROR_UNSUPPORTED;
        }
        opcode = fr_ldob(&x, stream);
        if (x.status != VF2_OK) {
            return x.status;
        }
        if (opcode > 1u) {
            return VF2_ERROR_UNSUPPORTED;
        }
        if (opcode == 1u) {
            if (stream - VF2_MAIN_DATA_BASE > VF2_MAIN_DATA_PRIMARY_SIZE - 7u) {
                return VF2_ERROR_UNSUPPORTED;
            }
            command = fr_ld(&x, stream + 1u);
            delay = fr_ldos(&x, stream + 5u);
        }
    }
    if (x.status != VF2_OK) {
        return x.status;
    }

    fr_n(&x, (latch & 1u) != 0u ? 4u : 6u);
    if (pop_slot) {
        /* 0x43cb4: install this slot, clear it and reset the latch/count.
         * On an empty ring the hardware path does that but does not advance. */
        fr_stos(&x, UINT32_C(0x00504070), 0u);
        fr_st(&x, UINT32_C(0x00504074), stream);
        fr_st(&x, rd, 0u);
        fr_stob(&x, UINT32_C(0x0050406b), 0u);
        fr_cmpo(&x, rd, wr);
        fr_n(&x, 13u);
        if (rd == wr) {
            goto finish;
        }
        fr_st(&x, task + 0x7cu, rd == last ? first : rd + 4u);
        fr_n(&x, rd == last ? 2u : 4u);
    }

    /* 0x43d08: a null stream returns. Otherwise a positive countdown
     * is reduced before the next byte is dispatched. */
    fr_cmpo(&x, 0u, stream);
    fr_n(&x, 4u);
    if (stream == 0u) {
        goto finish;
    }
    fr_n(&x, 1u); /* compare 0 with the current countdown */
    if (!pop_slot && counter != 0u) {
        fr_stos(&x, UINT32_C(0x00504070), next_counter);
        fr_cmpo(&x, 0u, next_counter);
        fr_n(&x, 3u);
        if (next_counter != 0u) {
            goto finish;
        }
    } else {
        fr_cmpo(&x, 0u, 0u);
    }

    fr_n(&x, 4u); /* fetch opcode, bump stream, table lookup and branch */
    if (opcode == 0u) {
        /* 0x43d4c: clear the active script and latch. */
        fr_st(&x, UINT32_C(0x00504074), 0u);
        fr_stob(&x, UINT32_C(0x0050406b), 0u);
        fr_n(&x, 4u);
    } else {
        /* 0x43d68: non-mode-1 adds both prefix commands, even when the
         * underlying 16-entry command ring is already full. */
        FR_G(&x, 0) = UINT32_C(0x00ba7b00);
        fr_n(&x, 3u);
        fr_call(&x, UINT32_C(0x00043888), fr_sound_queue_command);
        FR_G(&x, 0) = UINT32_C(0x00bb7b00);
        fr_n(&x, 1u);
        fr_call(&x, UINT32_C(0x00043888), fr_sound_queue_command);
        FR_G(&x, 0) = command;
        fr_n(&x, 1u);
        fr_call(&x, UINT32_C(0x00043888), fr_sound_queue_command);
        fr_stos(&x, UINT32_C(0x00504070), delay);
        fr_st(&x, UINT32_C(0x00504074), stream + 7u);
        fr_n(&x, 5u);
    }

finish:
    if (x.status != VF2_OK) {
        return x.status;
    }
    fr_n(&x, 1u);
    return vf2_i960_cpu_return_procedure(cpu, machine);
}

/* 0x23ee8: halfword copy list at g0: {source, destination} pairs until a
 * zero source; the source's first word times 16 halfwords follow it. */
static void copy_halves_23ee8(fr_ctx *x)
{
    for (;;) {
        const uint32_t source = fr_ld(x, FR_G(x, 0));
        uint32_t destination = 0u;
        uint32_t count = 0u;
        uint32_t i = 0u;

        FR_G(x, 0) += 4u;
        fr_n(x, 4u);
        fr_cmpi(x, 0u, source);
        if (source == 0u || x->status != VF2_OK) {
            return;
        }
        destination = fr_ld(x, FR_G(x, 0));
        FR_G(x, 0) += 4u;
        count = fr_ld(x, source) << 4u;
        fr_n(x, 6u);
        for (i = 0u; i < count && x->status == VF2_OK; ++i) {
            fr_stos(x, destination + 2u * i,
                    fr_ldos(x, source + 4u + 2u * i));
        }
        fr_n(x, 2u * ((uint64_t)count + 1u) + 5u * (uint64_t)count);
        fr_cc(x, VF2_I960_COMPARE_EQUAL);
    }
}

/* 0x23f30: word fill list at g0: {destination, count * 2, words...}
 * until a zero destination. */
static void copy_words_23f30(fr_ctx *x)
{
    for (;;) {
        const uint32_t destination = fr_ld(x, FR_G(x, 0));
        uint32_t count = 0u;
        uint32_t i = 0u;

        FR_G(x, 0) += 4u;
        fr_n(x, 4u);
        fr_cmpi(x, 0u, destination);
        if (destination == 0u || x->status != VF2_OK) {
            return;
        }
        count = (uint32_t)((int32_t)fr_ld(x, FR_G(x, 0)) / 2);
        FR_G(x, 0) += 4u;
        fr_n(x, 3u);
        for (i = 0u; i < count && x->status == VF2_OK; ++i) {
            fr_st(x, destination + 4u * i, fr_ld(x, FR_G(x, 0)));
            FR_G(x, 0) += 4u;
        }
        fr_n(x, 2u * ((uint64_t)count + 1u) + 5u * (uint64_t)count);
        fr_cc(x, VF2_I960_COMPARE_EQUAL);
    }
}

static void copy_quad(fr_ctx *x, uint32_t destination, uint32_t source)
{
    uint32_t i = 0u;

    for (i = 0u; i < 16u; i += 4u) {
        fr_st(x, destination + i, fr_ld(x, source + i));
    }
}

/* cmpdeco 1, n, n; bl loop: the body runs n times, or once for n = 0;
 * the last compare is EQUAL (n = 1) or GREATER (n = 0). */
static uint32_t loop_runs(uint32_t n)
{
    return n == 0u ? 1u : n;
}

static void loop_end_cc(fr_ctx *x, uint32_t n)
{
    fr_cc(x, n == 0u ? VF2_I960_COMPARE_GREATER : VF2_I960_COMPARE_EQUAL);
}

static void stage_hook_none(fr_ctx *x)
{
    (void)x;
}

static void stage_hook_scroll_244d4(fr_ctx *x)
{
    const uint32_t camera = fr_ld(x, UINT32_C(0x00500814));

    fr_stob(x, UINT32_C(0x00503048), 0u);
    fr_stob(x, UINT32_C(0x00503040), 0xffu);
    fr_stob(x, UINT32_C(0x00503041), 0xffu);
    fr_stob(x, UINT32_C(0x00503042), 0xffu);
    fr_stob(x, UINT32_C(0x00503043), 0xffu);
    fr_stob(x, UINT32_C(0x00503045), 0xffu);
    fr_st(x, camera + 0xdfu, fr_ld(x, camera + 0xdfu) & ~UINT32_C(1));
    fr_n(x, 16u);
}

/* 0x24314: load the stage's work data. The stage byte at 0x500064 picks a
 * 32-byte record at 0x2502c: hook, halfword list, word list, strip. */
static void stage_load_24314(fr_ctx *x)
{
    const uint32_t stage = fr_ldob(x, RD_STAGE);
    const uint32_t record = stage << 5u;
    uint32_t strip = 0u;
    uint32_t rows = 0u;
    uint32_t column = 0u;
    uint32_t destination = RD_STRIP;
    uint32_t fill = 0u;
    uint32_t edge = 0u;
    uint32_t i = 0u;
    uint32_t j = 0u;
    uint32_t quad[4];

    fr_stob(x, UINT32_C(0x00503058), stage);
    FR_G(x, 0) = fr_ld(x, RD_STAGE_TABLE + 8u + record);
    fr_n(x, 4u);
    fr_call(x, UINT32_C(0x00023ee8), copy_halves_23ee8);
    FR_G(x, 0) = fr_ld(x, RD_STAGE_TABLE + 12u + record);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00023f30), copy_words_23f30);
    if (x->status != VF2_OK) {
        return;
    }

    /* 0x24340: 18 columns of 64-byte rows into the strip. */
    strip = fr_ld(x, RD_STAGE_TABLE + 16u + record);
    rows = fr_ldos(x, strip);
    fr_stos(x, UINT32_C(0x0050303c), rows);
    fr_stos(x, UINT32_C(0x0050303e), fr_ldos(x, strip + 2u));
    fr_n(x, 10u);
    for (column = 0u; column < 18u && x->status == VF2_OK; ++column) {
        uint32_t source = fr_ld(x, strip + 4u + 4u * column);
        uint32_t row_destination = destination;

        for (i = 0u; i < loop_runs(rows) && x->status == VF2_OK; ++i) {
            for (j = 0u; j < 64u; j += 16u) {
                copy_quad(x, row_destination + j, source + j);
            }
            source += 64u;
            row_destination += RD_STRIP_STRIDE;
        }
        loop_end_cc(x, rows);
        destination += 64u;
        fr_n(x, 3u + 12u * (uint64_t)loop_runs(rows) + 4u);
    }
    fr_cc(x, VF2_I960_COMPARE_EQUAL);

    /* 0x243c4: clear two quads, then repeat the strip's last row and its
     * first row into the two 128-byte-stride areas. */
    for (i = 0u; i < 32u; i += 4u) {
        fr_st(x, UINT32_C(0x00503100) + i, UINT32_MAX);
    }
    rows = fr_ldos(x, UINT32_C(0x0050303c));
    fill = 64u - rows;
    edge = RD_STRIP + (rows - 1u) * RD_STRIP_STRIDE;
    for (i = 0u; i < 4u; ++i) {
        quad[i] = fr_ld(x, edge + 4u * i);
    }
    destination = UINT32_C(0x01004000) + 128u * rows;
    fr_n(x, 5u + 11u);
    for (i = 0u; i < loop_runs(fill) && x->status == VF2_OK; ++i) {
        for (j = 0u; j < 128u; j += 4u) {
            fr_st(x, destination + j, quad[(j >> 2u) & 3u]);
        }
        destination += 128u;
    }
    loop_end_cc(x, fill);
    fr_n(x, 11u * (uint64_t)loop_runs(fill));
    for (i = 0u; i < 4u; ++i) {
        quad[i] = fr_ld(x, RD_STRIP + 4u * i);
    }
    destination = UINT32_C(0x01006000);
    fr_n(x, 3u);
    for (i = 0u; i < 64u && x->status == VF2_OK; ++i) {
        for (j = 0u; j < 128u; j += 4u) {
            fr_st(x, destination + j, quad[(j >> 2u) & 3u]);
        }
        destination += 128u;
    }
    fr_cc(x, VF2_I960_COMPARE_EQUAL);
    fr_n(x, 11u * 64u);

    fr_stob(x, UINT32_C(0x00503001), 1u);
    fr_st(x, UINT32_C(0x00503028), 0u);
    fr_st(x, UINT32_C(0x0050302c), 0u);
    fr_stos(x, UINT32_C(0x0050304a), 0u);
    fr_n(x, 11u);
    {
        const uint32_t hook = fr_ld(x, RD_STAGE_TABLE +
                            (fr_ldob(x, UINT32_C(0x00503058)) << 5u));
        fr_call(x, hook, hook == RD_STAGE_HOOK_SCROLL
                         ? stage_hook_scroll_244d4 : stage_hook_none);
    }
}

/* 0x6d85c: copy the two 0x50016c pointers 0x3318/0x331c to 0x50018c and
 * clear the five bytes at 0x500199. */
static void reset_6d85c(fr_ctx *x)
{
    const uint32_t a = fr_ld(x, fr_ld(x, UINT32_C(0x0050016c)) + 0x3318u);
    const uint32_t b = fr_ld(x, fr_ld(x, UINT32_C(0x0050016c)) + 0x331cu);
    uint32_t i = 0u;

    fr_st(x, UINT32_C(0x0050018c), a);
    fr_st(x, UINT32_C(0x00500190), b);
    for (i = 0u; i < 5u; ++i) {
        fr_stob(x, UINT32_C(0x00500199) + i, 0u);
    }
    fr_n(x, 11u);
}

/* 0xd918: both fighters' 0x69c/0x69d bytes to 0 and 99. */
static void fighter_reset_d918(fr_ctx *x)
{
    uint32_t p = fr_ld(x, UINT32_C(0x00500804));

    fr_stob(x, p + 0x69cu, 0u);
    fr_stob(x, p + 0x69du, 0x63u);
    p = fr_ld(x, UINT32_C(0x00500808));
    fr_stob(x, p + 0x69cu, 0u);
    fr_stob(x, p + 0x69du, 0x63u);
    fr_n(x, 10u);
}

/* 0x43fd0: the round-start sound commands. */
static void round_sounds_43fd0(fr_ctx *x)
{
    static const uint32_t normal[4] = {
        UINT32_C(0x00cd74f8), UINT32_C(0x00ca7ef8),
        UINT32_C(0x00cb7ff8), UINT32_C(0x00ad2100)};
    static const uint32_t alternate[4] = {
        UINT32_C(0x00cd74f8), UINT32_C(0x00ca7af8),
        UINT32_C(0x00cb7bf8), UINT32_C(0x00ad2101)};
    const uint32_t *commands = normal;
    uint32_t i = 0u;

    fr_n(x, 2u);
    if (fr_bit(x, 20u, fr_ld(x, RD_FLAGS))) {
        commands = alternate;
        fr_n(x, 4u);
    } else {
        fr_n(x, 5u);
    }
    for (i = 0u; i < 4u; ++i) {
        FR_G(x, 0) = commands[i];
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x00043888), fr_sound_queue_command);
    }
}

static void set_descriptor(fr_ctx *x, uint32_t slot, uint32_t routine)
{
    const uint32_t descriptor = fr_ld(x, slot);

    fr_st(x, descriptor, fr_ld(x, descriptor) | UINT32_C(0x80000000));
    fr_st(x, descriptor + 12u, routine);
    fr_n(x, 7u);
}

/* 0xd94c: round setup (phase 2), ending in the 0xf0d8 counter step. */
static void round_setup_d94c(fr_ctx *x)
{
    uint32_t mode = 0u;
    uint32_t profile = 0u;
    uint32_t p = 0u;
    uint32_t word = 0u;

    fr_st(x, RD_FLAGS, fr_ld(x, RD_FLAGS) & ~(UINT32_C(1) << 23u));
    fr_stos(x, UINT32_C(0x005000a0), fr_ldos(x, UINT32_C(0x0050a708)));
    mode = fr_ldob(x, UINT32_C(0x0050004c));
    fr_n(x, 7u);
    fr_cmpo(x, 1u, mode);
    if (mode <= 1u) {
        fr_stos(x, UINT32_C(0x005000a0), fr_ldos(x, UINT32_C(0x0050a70a)));
        fr_n(x, 2u);
    }
    profile = fr_ldos(x, UINT32_C(0x005000a0));
    fr_stos(x, fr_ld(x, UINT32_C(0x00500804)) + 0x1acu, profile);
    fr_stos(x, fr_ld(x, UINT32_C(0x00500808)) + 0x1acu, profile);
    fr_n(x, 5u);
    set_descriptor(x, UINT32_C(0x0050081c), UINT32_C(0x0001b9ac));
    set_descriptor(x, UINT32_C(0x00500828), UINT32_C(0x000221cc));
    set_descriptor(x, UINT32_C(0x00500850), UINT32_C(0x00051d3c));
    set_descriptor(x, UINT32_C(0x00500824), UINT32_C(0x0001645c));
    set_descriptor(x, UINT32_C(0x0050084c), UINT32_C(0x0002eaa0));
    FR_G(x, 0) = UINT32_C(0x00bd1a50);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00043888), fr_sound_queue_command);
    fr_call(x, UINT32_C(0x00024314), stage_load_24314);
    fr_st(x, RD_FLAGS, fr_ld(x, RD_FLAGS) & ~(UINT32_C(1) << 14u));
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x0006d85c), reset_6d85c);
    fr_stob(x, UINT32_C(0x00500048), 0u);
    p = fr_ld(x, UINT32_C(0x00500834));
    word = fr_ld(x, p);
    profile = fr_ldos(x, UINT32_C(0x005000a0));
    word = (word & ~(UINT32_C(1) << 30u)) | (UINT32_C(1) << 28u);
    fr_stos(x, p + 0x40u, profile);
    fr_stos(x, p + 0x42u, profile);
    fr_st(x, p, word);
    p = fr_ld(x, UINT32_C(0x00500864));
    fr_st(x, p, fr_ld(x, p) | (UINT32_C(1) << 30u) | (UINT32_C(1) << 27u) |
                    (UINT32_C(1) << 29u));
    fr_n(x, 2u + 8u + 6u);
    fr_call(x, UINT32_C(0x0000d918), fighter_reset_d918);
    fr_call(x, UINT32_C(0x00043fd0), round_sounds_43fd0);
    if (x->status != VF2_OK) {
        return;
    }
    mode = fr_ldob(x, UINT32_C(0x0050004c));
    fr_n(x, 3u);
    fr_cmpo(x, 1u, mode);
    if (mode > 1u) {
        fr_stob(x, UINT32_C(0x00500052), fr_ldob(x, UINT32_C(0x00500059)));
        fr_n(x, 2u);
    } else {
        const uint32_t round = fr_ldob(x, UINT32_C(0x00500054));

        fr_stob(x, UINT32_C(0x00500052), fr_ldob(x, UINT32_C(0x0050005a)));
        fr_n(x, 4u);
        fr_cmpo(x, 11u, round);
        if (round >= 11u) {
            fr_n(x, 1u);
        }
    }
    fr_stos(x, UINT32_C(0x00500028), 0u);
    fr_stob(x, UINT32_C(0x00500055), 1u);
    fr_stob(x, UINT32_C(0x0050004f), 0u);
    fr_stob(x, UINT32_C(0x00500051), 0u);
    fr_st(x, RD_FLAGS, fr_ld(x, RD_FLAGS) & ~(UINT32_C(1) << 1u));
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    fr_n(x, 15u);
    /* 0xf0d8 */
    fr_st(x, UINT32_C(0x00500024), fr_ld(x, UINT32_C(0x00500024)) - 1u);
    fr_n(x, 3u);
}

/* 0xdb80 (phase 3): step the phase and take the 0xf0d8 counter step. */
static void phase_step_db80(fr_ctx *x)
{
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    fr_n(x, 4u);
    fr_st(x, UINT32_C(0x00500024), fr_ld(x, UINT32_C(0x00500024)) - 1u);
    fr_n(x, 3u);
}

/* 0x43a40: queue the voice sample g0 (with level g1). 0x500864 points at
 * the voice task; its +0x78 cursor walks the 14 slots +0x40..+0x74 and
 * steps back when it would meet the +0x7c read cursor. The old slot gets
 * the sample word from the table at 0x201e2cc, also kept at 0x504074. */
static void voice_queue_43a40(fr_ctx *x)
{
    const uint32_t task = fr_ld(x, UINT32_C(0x00500864));
    const uint32_t slot = fr_ld(x, task + 0x78u);
    const uint32_t first = task + 0x40u;
    const uint32_t last = task + 0x74u;
    uint32_t cursor = fr_ld(x, task + 0x78u);
    uint32_t reader = 0u;
    uint32_t word = 0u;
    int check = 1;

    fr_n(x, 6u);
    fr_cmpo(x, last, cursor);
    if (cursor != last) {
        fr_st(x, task + 0x78u, cursor + 4u);
        fr_n(x, 4u);
    } else {
        fr_st(x, task + 0x78u, first);
        cursor = fr_ld(x, task + 0x78u);
        reader = fr_ld(x, task + 0x7cu);
        fr_n(x, 4u);
        fr_cmpo(x, cursor, reader);
        if (cursor != reader) {
            check = 0;
        } else {
            fr_st(x, task + 0x78u, last);
            fr_n(x, 1u);
        }
    }
    if (check) {
        cursor = fr_ld(x, task + 0x78u);
        reader = fr_ld(x, task + 0x7cu);
        fr_n(x, 3u);
        fr_cmpo(x, cursor, reader);
        if (cursor == reader) {
            fr_st(x, task + 0x78u, fr_ld(x, task + 0x78u) - 4u);
            fr_n(x, 3u);
        }
    }
    fr_stob(x, UINT32_C(0x0050406b), FR_G(x, 1));
    word = fr_ld(x, UINT32_C(0x0201e2cc) + FR_G(x, 0));
    fr_st(x, slot, word);
    fr_st(x, UINT32_C(0x00504074), fr_ld(x, slot));
    fr_n(x, 5u);
}

/* 0xa124: clear the 16 KB block at 0x535000 with 1024 zero quads. */
static void clear_block_a124(fr_ctx *x)
{
    uint32_t i = 0u;

    for (i = 0u; i < 4096u && x->status == VF2_OK; ++i) {
        fr_st(x, UINT32_C(0x00535000) + 4u * i, 0u);
    }
    fr_n(x, 6u + 4u * 1024u);
    fr_cc(x, VF2_I960_COMPARE_EQUAL);
}

/* 0x94d0: the random step. Add the four timer words at 0xf00000,
 * shifted by 4, 8, 12 and 16, to the 0x500098 seed and return bits 4..19
 * of the new seed in g0. */
void fr_random_94d0(fr_ctx *x)
{
    uint32_t seed = fr_ld(x, UINT32_C(0x00500098));

    seed += fr_ld(x, UINT32_C(0x00f00000)) << 4u;
    seed += fr_ld(x, UINT32_C(0x00f00004)) << 8u;
    seed += fr_ld(x, UINT32_C(0x00f00008)) << 12u;
    seed += fr_ld(x, UINT32_C(0x00f0000c)) << 16u;
    fr_st(x, UINT32_C(0x00500098), seed);
    FR_G(x, 0) = (seed >> 4u) & UINT32_C(0xffff);
    fr_n(x, 18u);
}

/* 0x219d8: put the camera in mode 15 (the round-start sweep) and pick its
 * path from the eight words at 0x6e328 with the random step. */
static void camera_round_start_219d8(fr_ctx *x)
{
    const uint32_t camera = fr_ld(x, UINT32_C(0x00500814));

    fr_stob(x, camera + 0x40u, 15u);
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x000094d0), fr_random_94d0);
    fr_st(x, camera + 0x210u,
          fr_ld(x, UINT32_C(0x0006e328) + (FR_G(x, 0) & 7u) * 4u));
    fr_n(x, 3u);
}

/* 0xdba4 / 0xdc58: put a fighter back for the next round. Its side byte
 * (+4), the 0x1b0 byte copied to 0x1b1 (less 13 from 14 up), facing
 * (+0x18: -1.0 for side 0, 1.0 for side 1), clear +0x1c/+0x20, the
 * 0x26 halfword (3 or 1 << 14), the task entry 0x13f08, clear +0x2a and
 * +0x624, keep the task word's top byte with bit 31 set, and restart its
 * hair task at osage_init (0x640f4). */
static void fighter_replace(fr_ctx *x, uint32_t slot, uint32_t side,
                            uint32_t facing, uint32_t angle,
                            uint32_t hair_slot)
{
    const uint32_t g7 = fr_ld(x, slot);
    uint32_t value = 0u;

    FR_G(x, 7) = g7;
    fr_stob(x, g7 + 4u, side);
    fr_stob(x, g7 + 0x1b1u, fr_ldib(x, g7 + 0x1b0u));
    value = fr_ldob(x, g7 + 0x1b1u);
    fr_n(x, 7u);
    fr_cmpo(x, 13u, value);
    if (!(13u > value)) {
        fr_stob(x, g7 + 0x1b1u, fr_ldib(x, g7 + 0x1b1u) - 13u);
        fr_n(x, 3u);
    }
    fr_st(x, g7 + 0x18u, facing);
    fr_st(x, g7 + 0x1cu, 0u);
    fr_st(x, g7 + 0x20u, 0u);
    fr_stos(x, g7 + 0x26u, angle);
    fr_st(x, g7 + 0x0cu, UINT32_C(0x00013f08));
    fr_stob(x, g7 + 0x2au, 0u);
    fr_stos(x, g7 + 0x624u, 0u);
    fr_st(x, g7, (fr_ld(x, g7) & UINT32_C(0xff000000)) |
                     (UINT32_C(1) << 31u));
    fr_n(x, 19u);
    {
        const uint32_t hair = fr_ld(x, hair_slot);

        fr_st(x, hair, fr_ld(x, hair) | (UINT32_C(1) << 31u));
        fr_st(x, hair + 0xcu, UINT32_C(0x000640f4));
        fr_n(x, 7u);
    }
}

/* Save ROUND_MASK_INT's caller registers on its i960 stack before the
 * two immediate fighter calls. Scalar stores are one word; stq saves
 * four words, but retires a single instruction. */
static void round_mask_save(fr_ctx *x, uint32_t first, uint32_t count)
{
    const uint32_t sp = x->cpu->registers[1];
    uint32_t i = 0u;

    x->cpu->registers[1] = sp + count * 4u;
    for (i = 0u; i < count; ++i) {
        fr_st(x, sp + i * 4u, x->cpu->registers[first + i]);
    }
    fr_n(x, 2u);
}

vf2_status fr_stage_two_setup_prefix(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    const uint32_t left = UINT32_C(0x00510980);
    const uint32_t right = UINT32_C(0x00512980);
    const uint32_t display = UINT32_C(0x00515b00);
    const uint32_t left_hair = UINT32_C(0x00515f00);
    const uint32_t right_hair = UINT32_C(0x00516180);
    /* One local word, six register quads and three global words. */
    const uint32_t stack_bytes = 112u;
    fr_ctx x = {m, cpu, VF2_OK};
    uint32_t flags = 0u;
    uint32_t own_fighter = 0u;
    uint32_t opponent = 0u;
    uint32_t reg = 0u;

    if (m == NULL || cpu == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    if (cpu->ip != UINT32_C(0x0000d4ac) || cpu->local_frame_depth == 0u ||
        cpu->local_frame_depth >= VF2_I960_MAX_LOCAL_FRAMES ||
        m->work_ram == NULL || m->work_ram_size != VF2_WORK_RAM_SIZE ||
        cpu->registers[1] < UINT32_C(0x00516480) ||
        cpu->registers[1] > VF2_WORK_RAM_BASE + VF2_WORK_RAM_SIZE -
                              stack_bytes - 128u ||
        (cpu->registers[1] & 3u) != 0u) {
        return VF2_ERROR_UNSUPPORTED;
    }
    flags = fr_ld(&x, RD_FLAGS);
    if ((flags & ((UINT32_C(1) << 23u) | (UINT32_C(1) << 21u))) != 0u ||
        fr_ldob(&x, UINT32_C(0x0050002b)) != 9u ||
        fr_ldob(&x, RD_PHASE) != 0u ||
        fr_ldob(&x, UINT32_C(0x00500054)) != 2u ||
        fr_ldob(&x, UINT32_C(0x0050004c)) != 0u ||
        fr_ld(&x, UINT32_C(0x00500804)) != left ||
        fr_ld(&x, UINT32_C(0x00500808)) != right ||
        fr_ld(&x, UINT32_C(0x00500834)) != display ||
        fr_ld(&x, UINT32_C(0x00500868)) != left_hair ||
        fr_ld(&x, UINT32_C(0x0050086c)) != right_hair) {
        return x.status == VF2_OK ? VF2_ERROR_UNSUPPORTED : x.status;
    }
    opponent = fr_ldob(&x, UINT32_C(0x0001250b));
    own_fighter = fr_ldob(&x, left + 0x1b0u);
    if (x.status != VF2_OK) {
        return x.status;
    }

    /* Same-character handling is outside the measured route. */
    if (own_fighter == opponent) {
        return VF2_ERROR_UNSUPPORTED;
    }

    /* Activate the stage-entry display and select the CPU's fighter. */
    fr_st(&x, RD_FLAGS, flags | (UINT32_C(1) << 16u));
    fr_st(&x, RD_FLAGS, flags | (UINT32_C(1) << 16u) | (UINT32_C(1) << 14u));
    fr_stob(&x, UINT32_C(0x00500048), 21u);
    fr_st(&x, display, fr_ld(&x, display) | (UINT32_C(1) << 30u));
    fr_stob(&x, right + 0x1b0u, opponent);
    fr_n(&x, 27u);

    fighter_replace(&x, UINT32_C(0x00500804), 0u, UINT32_C(0xbf800000),
                    UINT32_C(3) << 14u, UINT32_C(0x00500868));
    fighter_replace(&x, UINT32_C(0x00500808), 1u, UINT32_C(0x3f800000),
                    UINT32_C(1) << 14u, UINT32_C(0x0050086c));
    cpu->registers[3] = right_hair;
    cpu->registers[4] = 1u;
    cpu->registers[5] = UINT32_C(0x000640f4);
    cpu->registers[13] = own_fighter;
    cpu->registers[14] = opponent;
    cpu->registers[15] = 0u;

    round_mask_save(&x, 3u, 1u);
    for (reg = 4u; reg <= 24u; reg += 4u) {
        round_mask_save(&x, reg, 4u);
    }
    for (reg = 28u; reg <= 30u; ++reg) {
        round_mask_save(&x, reg, 1u);
    }
    FR_G(&x, 13) = left;
    cpu->registers[3] = UINT32_C(0x00013f08);
    if (x.status != VF2_OK) {
        return x.status;
    }

    fr_n(&x, 3u);
    return vf2_i960_cpu_enter_procedure(cpu, UINT32_C(0x00013f08),
                                        UINT32_C(0x0000d764));
}

vf2_status fr_stage_two_second_fighter_call(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    const uint32_t fighter = fr_ld(&x, UINT32_C(0x00500808));
    const uint32_t target = fr_ld(&x, fighter + 0x0cu);

    if (cpu->ip != UINT32_C(0x0000d764) || cpu->local_frame_depth != 3u ||
        cpu->local_frames[2].registers[2] != UINT32_C(0x0000d4a8) ||
        fr_ldob(&x, RD_PHASE) != 0u ||
        fr_ldob(&x, UINT32_C(0x00500054)) != 2u ||
        fighter != UINT32_C(0x00512980) ||
        target != UINT32_C(0x00013f08) || x.status != VF2_OK) {
        return VF2_ERROR_UNSUPPORTED;
    }
    FR_G(&x, 13) = fighter;
    cpu->registers[3] = target;
    fr_n(&x, 3u);
    return vf2_i960_cpu_enter_procedure(cpu, target, UINT32_C(0x0000d774));
}

static void round_mask_restore(fr_ctx *x, uint32_t first, uint32_t count)
{
    const uint32_t sp = x->cpu->registers[1] - count * 4u;
    uint32_t i = 0u;
    for (i = 0u; i < count; ++i) {
        x->cpu->registers[first + i] = fr_ld(x, sp + i * 4u);
    }
    x->cpu->registers[1] = sp;
    fr_n(x, 2u);
}

vf2_status fr_stage_two_finish_setup(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    uint32_t flags = fr_ld(&x, RD_FLAGS);
    uint32_t reg = 0u;

    if (fr_ldob(&x, RD_PHASE) != 0u ||
        fr_ldob(&x, UINT32_C(0x00500054)) != 2u ||
        cpu->local_frame_depth < 3u ||
        cpu->local_frames[2].registers[2] != UINT32_C(0x0000d4a8) ||
        x.status != VF2_OK) {
        return VF2_ERROR_UNSUPPORTED;
    }
    switch (cpu->ip) {
    case UINT32_C(0xd774):
        if (cpu->local_frame_depth != 3u ||
            cpu->registers[1] < VF2_WORK_RAM_BASE + 112u ||
            cpu->registers[1] > VF2_WORK_RAM_BASE + VF2_WORK_RAM_SIZE) {
            return VF2_ERROR_UNSUPPORTED;
        }
        for (reg = 30u; reg >= 28u; --reg) round_mask_restore(&x, reg, 1u);
        for (reg = 24u; reg >= 4u; reg -= 4u) round_mask_restore(&x, reg, 4u);
        round_mask_restore(&x, 3u, 1u);
        if (x.status != VF2_OK) return x.status;
        fr_n(&x, 1u);
        return vf2_i960_cpu_enter_procedure(cpu, 0xcf18u, 0xd7f0u);
    case UINT32_C(0xcf18):
        if (cpu->local_frame_depth != 4u || (flags & (1u << 15u)) != 0u) {
            return VF2_ERROR_UNSUPPORTED;
        }
        (void)fr_bit(&x, 15u, flags);
        cpu->registers[3] = fr_ldob(&x, 0x1250cu);
        fr_stob(&x, RD_STAGE, cpu->registers[3]);
        fr_st(&x, 0x0050a00cu, fr_ld(&x, 0x0050a704u));
        cpu->registers[15] = flags & ~(1u << 15u);
        fr_st(&x, RD_FLAGS, cpu->registers[15]);
        if (x.status != VF2_OK) return x.status;
        fr_n(&x, 11u);
        return vf2_i960_cpu_enter_procedure(cpu, 0x1fcc0u, 0xcfa4u);
    case UINT32_C(0xcfa4):
        if (cpu->local_frame_depth != 4u) return VF2_ERROR_UNSUPPORTED;
        cpu->registers[15] = flags & ~(1u << 21u);
        fr_st(&x, RD_FLAGS, cpu->registers[15]);
        if (x.status != VF2_OK) return x.status;
        fr_n(&x, 4u);
        return vf2_i960_cpu_return_procedure(cpu, m);
    case UINT32_C(0xd7f0):
        if (cpu->local_frame_depth != 3u || (flags & (1u << 23u)) != 0u) {
            return VF2_ERROR_UNSUPPORTED;
        }
        fr_stob(&x, RD_PHASE, 1u);
        (void)fr_bit(&x, 23u, flags);
        cpu->registers[3] = 0x0100a00cu;
        fr_stos(&x, cpu->registers[3], fr_ldos(&x, cpu->registers[3]) | 0x8000u);
        cpu->registers[4] = fr_ldos(&x, cpu->registers[3] + 2u) | 0x8000u;
        fr_stos(&x, cpu->registers[3] + 2u, cpu->registers[4]);
        fr_st(&x, 0x00500024u, 64u);
        cpu->registers[15] = 63u;
        fr_st(&x, 0x00500024u, 63u);
        if (x.status != VF2_OK) return x.status;
        fr_n(&x, 18u);
        for (reg = 0u; reg < 3u; ++reg) {
            x.status = vf2_i960_cpu_return_procedure(cpu, m);
            if (x.status != VF2_OK) return x.status;
            fr_n(&x, 1u);
        }
        return VF2_OK;
    default:
        return VF2_ERROR_UNSUPPORTED;
    }
}

/* Bit 16 selects the scheduler's one-entry display-only list. */
int fr_stage_two_display_sweep_supported(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};

    return fr_ldob(&x, UINT32_C(0x0050002a)) == 9u &&
           fr_ldob(&x, RD_PHASE) == 1u &&
           fr_ldob(&x, UINT32_C(0x00500054)) == 2u &&
           (fr_ld(&x, RD_FLAGS) & (1u << 16u)) != 0u &&
           fr_ld(&x, 0x10ea0u) == 0x00500834u &&
           fr_ld(&x, 0x00500834u) == 0x00515b00u &&
           fr_ld(&x, 0x00515b0cu) == 0x0002b1f8u &&
           (fr_ld(&x, 0x00515b00u) & (1u << 31u)) != 0u &&
           x.status == VF2_OK;
}

vf2_status fr_stage_two_display_sweep(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    if (!fr_stage_two_display_sweep_supported(m, cpu)) {
        return VF2_ERROR_UNSUPPORTED;
    }
    if (cpu->ip == 0xa010u && cpu->local_frame_depth == 0u) {
        fr_n(&x, 1u);
        return vf2_i960_cpu_enter_procedure(cpu, 0x10d54u, 0xa014u);
    }
    if (cpu->local_frame_depth != 1u ||
        cpu->local_frames[0].registers[2] != 0xa014u) {
        return VF2_ERROR_UNSUPPORTED;
    }
    if (cpu->ip == 0x10e94u && cpu->registers[5] == 0x10ea0u &&
        cpu->registers[6] == 0x10ea4u) {
        cpu->registers[5] += 4u;
        fr_cmpo(&x, cpu->registers[5], cpu->registers[6]);
        fr_n(&x, 4u);
        return vf2_i960_cpu_return_procedure(cpu, m);
    }
    if (cpu->ip != 0x10d54u) {
        return VF2_ERROR_UNSUPPORTED;
    }

    FR_G(&x, 0) = 3u;
    fr_n(&x, 1u);
    cpu->ip = 0x10d5cu;
    fr_call(&x, 0x7b18u, fr_set_mmode_7b18);
    FR_G(&x, 0) = 1u;
    fr_n(&x, 1u);
    cpu->ip = 0x10d64u;
    fr_call(&x, 0x7b18u, fr_set_mmode_7b18);
    cpu->registers[15] = fr_ld(&x, RD_FLAGS);
    (void)fr_bit(&x, 16u, cpu->registers[15]);
    cpu->registers[5] = 0x10ea0u;
    cpu->registers[6] = 0x10ea4u;
    cpu->registers[3] = 0x00500834u;
    FR_G(&x, 13) = 0x00515b00u;
    (void)fr_bit(&x, 31u, fr_ld(&x, FR_G(&x, 13)));
    cpu->registers[4] = 0x0002b1f8u;
    if (x.status != VF2_OK) return x.status;
    fr_n(&x, 11u);
    return vf2_i960_cpu_enter_procedure(cpu, 0x2b1f8u, 0x10e94u);
}

/* Phase 1 holds the stage card, then hands control to ordinary round
 * setup. The overlay arm is preflighted by the dispatcher. */
static void stage_wait_d844(fr_ctx *x)
{
    uint32_t flags = fr_ld(x, RD_FLAGS);
    uint32_t window = 0u;
    uint32_t base = 0u;

    fr_n(x, 2u);
    if (!fr_bit(x, 23u, flags)) {
        fr_stob(x, UINT32_C(0x00500048), 22u);
        window = fr_ld(x, UINT32_C(0x00550000));
        fr_cmpo(x, 1u, window);
        fr_n(x, 4u);
        if (window == 1u) goto wait;
        window = fr_ld(x, UINT32_C(0x00500700));
        fr_cmpo(x, 0u, window);
        fr_n(x, 2u);
        if (window == 0u) {
            window = fr_ld(x, UINT32_C(0x00500024));
            fr_cmpi(x, 0u, window);
            fr_n(x, 2u);
            if ((int32_t)window > 0) goto wait;
        }
        fr_st(x, RD_FLAGS, flags & ~(1u << 16u));
        fr_n(x, 3u);
    }
    fr_stob(x, RD_PHASE, 2u);
    window = fr_ld(x, UINT32_C(0x00500814));
    window = fr_ldob(x, window + 0x40u);
    fr_cmpo(x, 16u, window);
    fr_n(x, 5u);
    if (window != 16u) {
        fr_call(x, UINT32_C(0x000219d8), camera_round_start_219d8);
    }
    base = fr_ld(x, UINT32_C(0x0050016c));
    (void)fr_bit(x, 6u, fr_ldob(x, base + 0x3351u));
    fr_stos(x, 0x0100a00cu, fr_ldos(x, 0x0100a00cu) & 0x7fffu);
    fr_stos(x, 0x0100a00eu, fr_ldos(x, 0x0100a00eu) & 0x7fffu);
    FR_G(x, 9) = 0x01000000u;
    FR_G(x, 0) = 64u;
    FR_G(x, 1) = 48u;
    fr_n(x, 13u);
    fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
wait:
    fr_st(x, UINT32_C(0x00500024), fr_ld(x, UINT32_C(0x00500024)) - 1u);
    fr_n(x, 4u);
}

/* 0xdb98 (phase 4): after the first round (round counter 0x500055 not 1)
 * put both fighters back; then start the fight: release the 0x500860
 * task, clear the stage scroll state, start the camera's round-start
 * sweep (0x219d8) unless it is in mode 16, step the phase, set the
 * 64-frame counter, refresh the 0x500834 task, clear the 0x535000 block,
 * queue the round-start sounds and voices, then take the 0xf0d8 counter
 * step. */
static void round_start_db98(fr_ctx *x)
{
    uint32_t p = 0u;
    uint32_t word = 0u;
    uint32_t profile = 0u;
    uint32_t mode = 0u;

    mode = fr_ldob(x, UINT32_C(0x00500055));
    fr_n(x, 2u);
    fr_cmpo(x, 1u, mode);
    if (mode != 1u) {
        fighter_replace(x, UINT32_C(0x00500804), 0u, UINT32_C(0xbf800000),
                        UINT32_C(3) << 14u, UINT32_C(0x00500868));
        fighter_replace(x, UINT32_C(0x00500808), 1u, UINT32_C(0x3f800000),
                        UINT32_C(1) << 14u, UINT32_C(0x0050086c));
    }
    p = fr_ld(x, UINT32_C(0x00500860));
    fr_st(x, p, fr_ld(x, p) & ~(UINT32_C(1) << 31u));
    p = fr_ld(x, UINT32_C(0x00500814));
    fr_stos(x, p + 0x28u, 0u);
    fr_st(x, UINT32_C(0x0050a014), 0u);
    mode = fr_ldob(x, p + 0x40u);
    fr_n(x, 12u);
    fr_cmpo(x, 16u, mode);
    if (mode != 16u) {
        fr_call(x, UINT32_C(0x000219d8), camera_round_start_219d8);
    }
    fr_stob(x, UINT32_C(0x00500048), 1u);
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    fr_st(x, RD_FLAGS, fr_ld(x, RD_FLAGS) & ~UINT32_C(1));
    fr_st(x, UINT32_C(0x00500024), 64u);
    p = fr_ld(x, UINT32_C(0x00500834));
    word = fr_ld(x, p);
    profile = fr_ldos(x, UINT32_C(0x005000a0));
    fr_stos(x, p + 0x40u, profile);
    fr_stos(x, p + 0x42u, profile);
    fr_st(x, p, word | UINT32_C(0x1a012000));
    fr_n(x, 18u);
    fr_call(x, UINT32_C(0x0000a124), clear_block_a124);
    fr_st(x, RD_FLAGS, fr_ld(x, RD_FLAGS) & ~(UINT32_C(1) << 24u));
    fr_stob(x, fr_ld(x, UINT32_C(0x00500814)) + 0x2d4u, 0u);
    p = fr_ld(x, UINT32_C(0x00500804));
    fr_stos(x, p + 0x1e20u, 0u);
    fr_stos(x, p + 0x3e20u, 0u);
    FR_G(x, 0) = UINT32_C(0x00ba7b00);
    fr_n(x, 11u);
    fr_call(x, UINT32_C(0x00043888), fr_sound_queue_command);
    FR_G(x, 0) = UINT32_C(0x00bb7b00);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00043888), fr_sound_queue_command);
    fr_n(x, 2u);
    if (fr_bit(x, 4u, fr_ld(x, RD_FLAGS))) {
        FR_G(x, 0) = UINT32_C(0x00ad220c);
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x00043888), fr_sound_queue_command);
        fr_n(x, 1u);
    } else {
        FR_G(x, 0) = UINT32_C(0x50);
        FR_G(x, 1) = 1u;
        fr_n(x, 2u);
        fr_call(x, UINT32_C(0x00043a40), voice_queue_43a40);
        FR_G(x, 0) = (fr_ldob(x, UINT32_C(0x00500055)) - 1u) << 2u;
        FR_G(x, 1) = 0u;
        fr_n(x, 6u);
        fr_call(x, UINT32_C(0x00043a40), voice_queue_43a40);
        fr_n(x, 2u);
    }
    /* 0xde60 b 0xf0d8 */
    fr_st(x, UINT32_C(0x00500024), fr_ld(x, UINT32_C(0x00500024)) - 1u);
    fr_n(x, 3u);
}

/* 0xf0d8: the shared tail of the phase routines, the 0x500024 countdown. */
static void counter_step_f0d8(fr_ctx *x)
{
    fr_st(x, UINT32_C(0x00500024), fr_ld(x, UINT32_C(0x00500024)) - 1u);
    fr_n(x, 3u);
}

/* Phases 5 and 7 wait for the 0x500024 countdown to run out, then step the
 * phase. 0xde64 (phase 5) first clears 0x500028, sets the 0x500048 state to
 * 2 and, when it steps, reloads the countdown with 32. 0xdf38 (phase 7)
 * only waits. */
static void countdown_phase(fr_ctx *x, int reload)
{
    int32_t counter = 0;

    if (reload) {
        fr_stos(x, UINT32_C(0x00500028), 0u);
        fr_stob(x, UINT32_C(0x00500048), 2u);
        fr_n(x, 4u);
    }
    counter = (int32_t)fr_ld(x, UINT32_C(0x00500024));
    fr_n(x, 3u);
    fr_cmpi(x, 0u, (uint32_t)counter);
    if (counter <= 0) {
        if (reload) {
            fr_st(x, UINT32_C(0x00500024), 32u);
            fr_n(x, 2u);
        }
        fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
        fr_n(x, 4u);
    }
    counter_step_f0d8(x);
}

static void wait_reload_de64(fr_ctx *x)
{
    countdown_phase(x, 1);
}

static void wait_df38(fr_ctx *x)
{
    countdown_phase(x, 0);
}

/* 0x1f24c: reset the fighter g7's camera point block at g5 (g4 = -1 picks
 * the reset; the 0x1f254 entry with g4 = 0 eases toward the point and is
 * not translated). The point is the fighter's +0x18/+0x1c/+0x20 position,
 * or +0x1f4/+0x1f8/+0x1fc when 0x1a4 bit 5 is set; with 0x1a4 bit 4 clear
 * the height is +0x1c plus 0.9. */
void fr_camera_point_reset_1f24c(fr_ctx *x)
{
    const uint32_t fighter = FR_G(x, 7);
    const uint32_t block = FR_G(x, 5);
    const uint32_t flags = fr_ld(x, fighter + 0x1a4u);
    uint32_t px = 0u;
    uint32_t py = 0u;
    uint32_t pz = 0u;

    FR_G(x, 4) = UINT32_C(0xffffffff);
    fr_n(x, 2u + 4u);
    fr_cmpo(x, 0u, flags & 32u);
    if ((flags & 32u) != 0u) {
        px = fr_ld(x, fighter + 0x1f4u);
        pz = fr_ld(x, fighter + 0x1fcu);
        fr_n(x, 3u);
    } else {
        px = fr_ld(x, fighter + 0x18u);
        pz = fr_ld(x, fighter + 0x20u);
        fr_n(x, 2u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 4u, flags)) {
        py = fr_ld(x, fighter + 0x1f8u);
        fr_n(x, 2u);
    } else {
        py = fr_addr(fr_ld(x, fighter + 0x1cu), UINT32_C(0x3f666666));
        fr_n(x, 3u);
    }
    fr_n(x, 1u);
    fr_cmpo(x, 0u, FR_G(x, 4));
    fr_st(x, block, 0u);
    fr_st(x, block + 0x04u, px);
    fr_st(x, block + 0x1cu, px);
    fr_st(x, block + 0x10u, 0u);
    fr_st(x, block + 0x08u, py);
    fr_st(x, block + 0x20u, py);
    fr_st(x, block + 0x14u, 0u);
    fr_st(x, block + 0x0cu, pz);
    fr_st(x, block + 0x24u, pz);
    fr_st(x, block + 0x18u, 0u);
    fr_n(x, 11u);
}

/* 0xdeb0 (phase 6): set the 0x500048 state to 3, queue voice 0x54, clear
 * the 0x500834 task's bit 29, set a 42-frame countdown, mark the camera
 * task (0x500814 +0x40 = 1) and, when the first fighter's flag word has
 * bit 7 set, reset both fighters' camera points; then step the phase. */
static void fight_ready_deb0(fr_ctx *x)
{
    uint32_t p = 0u;
    uint32_t camera = 0u;

    fr_stob(x, UINT32_C(0x00500048), 3u);
    FR_G(x, 0) = UINT32_C(0x54);
    FR_G(x, 1) = 1u;
    fr_n(x, 4u);
    fr_call(x, UINT32_C(0x00043a40), voice_queue_43a40);
    p = fr_ld(x, UINT32_C(0x00500834));
    fr_st(x, p, fr_ld(x, p) & ~(UINT32_C(1) << 29u));
    fr_st(x, UINT32_C(0x00500024), 42u);
    camera = fr_ld(x, UINT32_C(0x00500814));
    fr_stob(x, camera + 0x40u, 1u);
    FR_G(x, 7) = fr_ld(x, UINT32_C(0x00500804));
    fr_n(x, 12u);
    if (fr_bit(x, 7u, fr_ld(x, FR_G(x, 7)))) {
        FR_G(x, 5) = camera + 0x1bcu;
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x0001f24c), fr_camera_point_reset_1f24c);
        FR_G(x, 7) = fr_ld(x, UINT32_C(0x00500808));
        FR_G(x, 5) = camera + 0x1e4u;
        fr_n(x, 2u);
        fr_call(x, UINT32_C(0x0001f24c), fr_camera_point_reset_1f24c);
    }
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    fr_n(x, 4u);
    counter_step_f0d8(x);
}

/* Set bit 31 of the task word at [slot] and point its +0x0c entry at
 * routine: the mov/ld/ld/setbit/st/lda/st run the phase routines repeat. */
static void task_start(fr_ctx *x, uint32_t slot, uint32_t routine)
{
    const uint32_t task = fr_ld(x, slot);

    fr_st(x, task, fr_ld(x, task) | (UINT32_C(1) << 31u));
    fr_st(x, task + 0x0cu, routine);
    fr_n(x, 7u);
}

/* 0xdf60 (phase 8): the fight starts. Clear the 0x500834 task's bit 25,
 * the 0x500860 task's +0x80 bits 0 and 1 and the 0x500068 bit 17; start
 * the 0x50081c task at 0x1b9ac and, unless 0x500068 bit 4 is set or a
 * fighter's +0x1b1 is 9, start the 0x500854 task at 0x39c40 and save both
 * fighters' bytes into the 0x531000 slot picked by 0x5000ae. Then start
 * the 0x50085c/0x500844/0x500848 tasks, set the 0x500028 timer, queue
 * voice 0x58, set the 0x500048 state to 4, set the 0x50081c task's bits 0
 * and 1, queue the first round's stage sound and step the phase. The
 * restore branch at 0xe0b8 (0x508000 bit 9 clear with all of the 0x70700
 * input bits held) is not translated; fr_round_dispatch_supported keeps
 * it on the interpreter. */
static void fight_start_df60(fr_ctx *x)
{
    uint32_t p = 0u;
    uint32_t value = 0u;
    uint32_t flags = 0u;

    p = fr_ld(x, UINT32_C(0x00500834));
    fr_st(x, p, fr_ld(x, p) & ~(UINT32_C(1) << 25u));
    p = fr_ld(x, UINT32_C(0x00500860));
    fr_st(x, p + 0x80u, fr_ld(x, p + 0x80u) & ~UINT32_C(3));
    fr_st(x, RD_FLAGS, fr_ld(x, RD_FLAGS) & ~(UINT32_C(1) << 17u));
    fr_n(x, 12u + 3u);
    if (!fr_bit(x, 9u, fr_ld(x, UINT32_C(0x00508000)))) {
        const uint32_t mask = UINT32_C(0x00070700);
        const uint32_t held = fr_ld(x, UINT32_C(0x00500700)) & mask;

        fr_n(x, 4u);
        fr_cmpo(x, mask, held);
        if (held == mask) {
            fr_unsupported(x);
            return;
        }
    }
    task_start(x, UINT32_C(0x0050081c), UINT32_C(0x0001b9ac));
    fr_n(x, 2u);
    if (!fr_bit(x, 4u, fr_ld(x, RD_FLAGS))) {
        uint32_t a = fr_ldob(x, fr_ld(x, UINT32_C(0x00500804)) + 0x1b1u);
        uint32_t b = 9u;

        fr_n(x, 3u);
        fr_cmpo(x, 9u, a);
        if (a != 9u) {
            b = fr_ldob(x, fr_ld(x, UINT32_C(0x00500808)) + 0x1b1u);
            fr_n(x, 3u);
            fr_cmpo(x, 9u, b);
        }
        if (a == 9u || b == 9u) {
            fr_n(x, 1u);
        } else {
            uint32_t slot = 0u;
            uint32_t f = 0u;

            task_start(x, UINT32_C(0x00500854), UINT32_C(0x00039c40));
            slot = UINT32_C(0x00531000) +
                   fr_ldob(x, UINT32_C(0x005000ae)) * UINT32_C(4096);
            fr_st(x, UINT32_C(0x00500168), slot);
            slot = fr_ld(x, UINT32_C(0x00500168));
            fr_st(x, slot, fr_ld(x, slot + 8u));
            f = fr_ld(x, UINT32_C(0x00500804));
            fr_stob(x, slot + 0x0cu, fr_ldob(x, f + 0x1b0u));
            fr_stob(x, slot + 0xfffu, fr_ldob(x, f + 0x69cu));
            f = fr_ld(x, UINT32_C(0x00500808));
            fr_stob(x, slot + 0x10u, fr_ldob(x, f + 0x1b0u));
            fr_stob(x, slot + 0xffeu, fr_ldob(x, f + 0x69cu));
            fr_st(x, slot + 4u, fr_ld(x, UINT32_C(0x0050a00c)));
            fr_n(x, 30u - 7u);
        }
    }
    /* 0xe32c */
    task_start(x, UINT32_C(0x0050085c), UINT32_C(0x0003a728));
    task_start(x, UINT32_C(0x00500844), UINT32_C(0x0003d06c));
    task_start(x, UINT32_C(0x00500848), UINT32_C(0x0003d0e4));
    value = fr_ldob(x, UINT32_C(0x00500090)) << 6u;
    fr_n(x, 4u);
    if (fr_bit(x, 4u, fr_ld(x, RD_FLAGS))) {
        value >>= 1u;
        fr_n(x, 1u);
    }
    fr_n(x, 2u);
    if (fr_bit(x, 20u, fr_ld(x, RD_FLAGS))) {
        value <<= 1u;
        fr_n(x, 1u);
    }
    fr_stos(x, UINT32_C(0x00500028), value);
    FR_G(x, 0) = UINT32_C(0x58);
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00043a40), voice_queue_43a40);
    fr_stob(x, UINT32_C(0x00500048), 4u);
    p = fr_ld(x, UINT32_C(0x0050081c));
    fr_st(x, p, fr_ld(x, p) | 1u);
    fr_st(x, p, fr_ld(x, p) | 2u);
    value = fr_ldob(x, UINT32_C(0x00500055));
    fr_n(x, 11u);
    fr_cmpo(x, 1u, value);
    if (value == 1u) {
        fr_n(x, 2u);
        if (fr_bit(x, 11u, fr_ld(x, UINT32_C(0x00508000)))) {
            int call = 1;

            FR_G(x, 0) = fr_ld(x, UINT32_C(0x0201e900) +
                                  4u * (fr_ldob(x, UINT32_C(0x00500064)) &
                                        15u));
            flags = fr_ld(x, UINT32_C(0x00500700));
            fr_n(x, 5u);
            if (!fr_bit(x, 4u, flags)) {
                fr_n(x, 1u);
                if (fr_bit(x, 5u, flags)) {
                    FR_G(x, 0) = UINT32_C(0x00ad1016);
                    fr_n(x, 2u);
                }
            } else {
                fr_n(x, 1u);
                if (!fr_bit(x, 5u, flags)) {
                    FR_G(x, 0) = UINT32_C(0x00ad1017);
                    fr_n(x, 1u);
                } else {
                    fr_n(x, 1u);
                    call = 0;
                }
            }
            if (call) {
                fr_call(x, UINT32_C(0x00043888), fr_sound_queue_command);
            }
        }
    }
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    fr_n(x, 4u);
    counter_step_f0d8(x);
}

/* 0xe474 (phase 9): the fight. Set the 0x500048 state to 5; while
 * neither fighter's flag word has bit 5 set, count the 0x500028 round
 * timer down (at zero set 0x500068 bit 0 and end the round). The round
 * end steps the phase, stops the two per-side tasks (0x500844/0x500848)
 * and hands the recorder's frame index (0x50085c +0x6c) to the 0x500860
 * task's +0x7c. Every path ends in the 0xf0d8 counter step. */
static void fight_e474(fr_ctx *x)
{
    uint32_t p = 0u;
    uint32_t timer = 0u;
    int over = 0;

    fr_stob(x, UINT32_C(0x00500048), 5u);
    fr_n(x, 2u + 3u);
    over = fr_bit(x, 5u, fr_ld(x, fr_ld(x, UINT32_C(0x00500804))));
    if (!over) {
        fr_n(x, 3u);
        over = fr_bit(x, 5u, fr_ld(x, fr_ld(x, UINT32_C(0x00500808))));
    }
    if (!over) {
        timer = fr_ldos(x, UINT32_C(0x00500028));
        fr_n(x, 2u);
        fr_cmpo(x, 0u, timer);
        if (timer != 0u) {
            fr_stos(x, UINT32_C(0x00500028), fr_ldis(x, UINT32_C(0x00500028)) - 1u);
            fr_n(x, 4u);
            counter_step_f0d8(x);
            return;
        }
        fr_st(x, RD_FLAGS, fr_ld(x, RD_FLAGS) | 1u);
        fr_n(x, 3u);
    }
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    p = fr_ld(x, UINT32_C(0x00500844));
    fr_st(x, p, fr_ld(x, p) & ~(UINT32_C(1) << 31u));
    p = fr_ld(x, UINT32_C(0x00500848));
    fr_st(x, p, fr_ld(x, p) & ~(UINT32_C(1) << 31u));
    p = fr_ld(x, UINT32_C(0x0050085c));
    fr_st(x, fr_ld(x, UINT32_C(0x00500860)) + 0x7cu, fr_ld(x, p + 0x6cu));
    fr_n(x, 3u + 10u + 6u);
    counter_step_f0d8(x);
}

/* 0x8ef0: fill g1 rows of g0 halfwords at g9 (row stride 0x80) with 32,
 * the blank character; g9 ends past the last row and g1 at zero. */
void fr_fill_text_8ef0(fr_ctx *x)
{
    /* Both loops are cmpdeco/bl loops, so each runs at least once. */
    const uint32_t width = FR_G(x, 0) == 0u ? 1u : FR_G(x, 0);
    uint32_t rows = 0u;
    uint32_t i = 0u;

    fr_n(x, 1u);
    do {
        for (i = 0u; i < width; ++i) {
            fr_stos(x, FR_G(x, 9) + 2u * i, 32u);
        }
        FR_G(x, 9) += 0x80u;
        rows = FR_G(x, 1);
        FR_G(x, 1) = rows - 1u;
        fr_cmpo(x, 1u, rows);
        fr_n(x, 2u + 4u * width + 3u);
    } while (1u < rows);
}

/* 0xe544 (phase 10): blank the two 3-character text fields at
 * 0x1000392 and 0x10003e4, clear the 0x500024 counter and step the
 * phase. */
static void text_clear_e544(fr_ctx *x)
{
    FR_G(x, 9) = UINT32_C(0x01000392);
    FR_G(x, 0) = 3u;
    FR_G(x, 1) = 1u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
    FR_G(x, 9) = UINT32_C(0x010003e4);
    FR_G(x, 0) = 3u;
    FR_G(x, 1) = 1u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
    fr_st(x, UINT32_C(0x00500024), 0u);
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    fr_n(x, 2u + 4u);
    counter_step_f0d8(x);
}

/* 0xe590 (phase 11): step the phase. */
static void phase_step_e590(fr_ctx *x)
{
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    fr_n(x, 4u);
    counter_step_f0d8(x);
}

static void byte_step(fr_ctx *x, uint32_t address)
{
    fr_stob(x, address, fr_ldib(x, address) + 1u);
    fr_n(x, 3u);
}

static void flag_set(fr_ctx *x, uint32_t address, uint32_t bit)
{
    fr_st(x, address, fr_ld(x, address) | (UINT32_C(1) << bit));
    fr_n(x, 3u);
}

static void flag_clear(fr_ctx *x, uint32_t address, uint32_t bit)
{
    fr_st(x, address, fr_ld(x, address) & ~(UINT32_C(1) << bit));
    fr_n(x, 3u);
}

/* 0x5451c: unless 0x50004c > 1, add the round's time bonus (0x500090 *
 * 64 less the 0x500028 timer left, times 100 / 64) to the 0x500070
 * score while it is under 0x57e40, then count the round (0x50008d) and,
 * for a win by the side 0x50004c names, its rounds won (0x50008e) and
 * best time (0x50006e). */
static void round_score_5451c(fr_ctx *x)
{
    uint32_t mode = fr_ldob(x, UINT32_C(0x0050004c));
    uint32_t score = 0u;
    uint32_t left = 0u;
    uint32_t best = 0u;
    uint32_t bonus = 0u;
    uint32_t result = 0u;

    fr_n(x, 2u);
    fr_cmpo(x, 1u, mode);
    if (1u < mode) {
        return;
    }
    score = fr_ld(x, UINT32_C(0x00500070));
    left = fr_ldos(x, UINT32_C(0x00500028));
    best = fr_ldos(x, UINT32_C(0x0050006e));
    bonus = (fr_ldob(x, UINT32_C(0x00500090)) << 6u) - left;
    bonus = (bonus * 100u) >> 6u;
    fr_n(x, 4u + 2u + 3u + 1u + 2u);
    fr_cmpo(x, UINT32_C(0x00057e40), score);
    if (!(UINT32_C(0x00057e40) <= score)) {
        fr_st(x, UINT32_C(0x00500070), score + bonus);
        fr_n(x, 1u);
    }
    result = fr_ldob(x, UINT32_C(0x0050004d));
    fr_n(x, 2u);
    fr_cmpo(x, 2u, result);
    if (result == 2u) {
        return;
    }
    mode = fr_ldob(x, UINT32_C(0x0050004c));
    fr_n(x, 2u);
    fr_cmpo(x, 1u, mode);
    byte_step(x, UINT32_C(0x0050008d));
    result = fr_ldob(x, UINT32_C(0x0050004d));
    fr_n(x, 2u);
    fr_cmpo(x, mode == 1u ? 1u : 0u, result);
    if (result != (mode == 1u ? 1u : 0u)) {
        return;
    }
    byte_step(x, UINT32_C(0x0050008e));
    fr_n(x, 1u);
    fr_cmpo(x, bonus, best);
    if (bonus > best) {
        return;
    }
    fr_stos(x, UINT32_C(0x0050006e), bonus);
    fr_n(x, mode == 1u ? 1u : 2u);
}

/* 0xe5a8 (phase 12): the round result. Decide the winner (by the
 * 0x1ac halfwords, the 0x500066 byte or the 0x50004c mode when both
 * fighters are down or the time ran out (0x500068 bit 0 sets the
 * 0x500050 kind to 2)), mark the loser's flag word bit 5, count the
 * winner's rounds (0x50004f / 0x500051 against 0x500052 needed) and the
 * match end, score the round (0x5451c), queue the result sounds and
 * voice, update the 0x500834 task and the streak counters, then wait 96
 * frames in state 6 and step the phase. */
static void round_result_e5a8(fr_ctx *x)
{
    const uint32_t f1 = fr_ld(x, UINT32_C(0x00500804));
    const uint32_t f2 = fr_ld(x, UINT32_C(0x00500808));
    uint32_t r3 = f1;
    uint32_t r4 = f2;
    uint32_t a = 0u;
    uint32_t b = 0u;
    uint32_t p = 0u;
    int outcome = 0; /* 1: e740 (side 1 wins), 2: e7a0 (side 2), 3: draw */
    int end = 0;     /* 1: through 0xe800 */

    fr_n(x, 4u);
    if (fr_bit(x, 0u, fr_ld(x, RD_FLAGS))) {
        fr_stob(x, UINT32_C(0x00500050), 2u);
        a = fr_ldos(x, f1 + 0x1acu);
        b = fr_ldos(x, f2 + 0x1acu);
        fr_n(x, 2u + 3u);
        fr_cmpo(x, a, b);
        if (a < b) {
            outcome = 1;
        } else {
            a = fr_ldos(x, f1 + 0x1acu);
            b = fr_ldos(x, f2 + 0x1acu);
            fr_n(x, 3u);
            fr_cmpo(x, a, b);
            if (a > b) {
                outcome = 2;
            }
        }
    } else {
        fr_stob(x, UINT32_C(0x00500050), 0u);
        a = fr_ldos(x, f1 + 0x1acu);
        fr_n(x, 2u + 2u);
        fr_cmpo(x, 0u, a);
        if (a != 0u) {
            b = fr_ldos(x, f2 + 0x1acu);
            fr_n(x, 2u);
            fr_cmpo(x, 0u, b);
            if (b != 0u) {
                fr_n(x, 2u);
                if (!fr_bit(x, 4u, fr_ld(x, RD_FLAGS))) {
                    fr_stob(x, UINT32_C(0x00500050), 1u);
                    fr_n(x, 2u);
                }
            }
        }
        fr_n(x, 2u);
        if (!fr_bit(x, 5u, fr_ld(x, f1))) {
            outcome = 2;
        } else {
            fr_n(x, 2u);
            if (!fr_bit(x, 5u, fr_ld(x, f2))) {
                outcome = 1;
            } else {
                fr_n(x, 1u);
            }
        }
    }
    if (outcome == 0) {
        /* 0xe630 */
        fr_n(x, 2u);
        if (!fr_bit(x, 4u, fr_ld(x, RD_FLAGS))) {
            outcome = 3;
        } else {
            uint32_t v = 0u;

            a = fr_ldos(x, f1 + 0x1acu);
            b = fr_ldos(x, f2 + 0x1acu);
            fr_n(x, 3u);
            fr_cmpo(x, a, b);
            if (a < b) {
                outcome = 1;
            } else {
                a = fr_ldos(x, f1 + 0x1acu);
                b = fr_ldos(x, f2 + 0x1acu);
                fr_n(x, 3u);
                fr_cmpo(x, a, b);
                if (a > b) {
                    outcome = 2;
                } else {
                    v = fr_ldob(x, UINT32_C(0x00500066));
                    fr_n(x, 2u);
                    fr_cmpo(x, 0u, v);
                    if (v == 0u) {
                        outcome = 2;
                    } else {
                        v = fr_ldob(x, UINT32_C(0x00500066));
                        fr_n(x, 2u);
                        fr_cmpo(x, 1u, v);
                        if (v == 1u) {
                            outcome = 1;
                        } else {
                            v = fr_ldob(x, UINT32_C(0x0050004c));
                            fr_n(x, 2u);
                            fr_cmpo(x, 1u, v);
                            if (1u < v) {
                                v = fr_ld(x, UINT32_C(0x00500020));
                                fr_n(x, 2u);
                                fr_cmpo(x, 0u, v);
                                if (v != 0u) {
                                    outcome = 1;
                                } else {
                                    fr_n(x, 1u);
                                    outcome = 2;
                                }
                            } else {
                                v = fr_ldob(x, UINT32_C(0x0050004c));
                                fr_n(x, 2u);
                                fr_cmpo(x, 1u, v);
                                if (v == 1u) {
                                    outcome = 2;
                                } else {
                                    fr_n(x, 1u);
                                    outcome = 1;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if (outcome == 3) {
        /* 0xe698: a draw counts as a round for both sides. */
        fr_stob(x, UINT32_C(0x0050004d), 2u);
        fr_stob(x, UINT32_C(0x00500065), fr_ldib(x, UINT32_C(0x0050004d)));
        fr_n(x, 4u);
        byte_step(x, UINT32_C(0x0050004f));
        byte_step(x, UINT32_C(0x00500051));
        a = fr_ldob(x, UINT32_C(0x0050004f));
        b = fr_ldob(x, UINT32_C(0x00500051));
        fr_n(x, 3u);
        fr_cmpo(x, a, b);
        if (a != b) {
            fr_stob(x, UINT32_C(0x0050004e), 0u);
            a = fr_ldob(x, UINT32_C(0x00500052));
            b = fr_ldob(x, UINT32_C(0x0050004f));
            fr_n(x, 2u + 3u);
            fr_cmpo(x, a, b);
            if (a <= b) {
                end = 1;
            } else {
                fr_stob(x, UINT32_C(0x0050004e), 1u);
                a = fr_ldob(x, UINT32_C(0x00500052));
                b = fr_ldob(x, UINT32_C(0x00500051));
                fr_n(x, 2u + 3u);
                fr_cmpo(x, a, b);
                if (a <= b) {
                    end = 1;
                } else {
                    fr_stob(x, UINT32_C(0x0050004e), 2u);
                    fr_n(x, 2u + 1u);
                }
            }
        }
    } else {
        const uint32_t loser = outcome == 1 ? r3 : r4;
        const uint32_t side = outcome == 1 ? 1u : 0u;
        const uint32_t wins = outcome == 1 ? UINT32_C(0x00500051)
                                           : UINT32_C(0x0050004f);

        flag_set(x, loser, 5u);
        fr_stob(x, UINT32_C(0x0050004d), side);
        fr_stob(x, UINT32_C(0x00500065), fr_ldib(x, UINT32_C(0x0050004d)));
        fr_n(x, 4u);
        byte_step(x, wins);
        a = fr_ldob(x, UINT32_C(0x00500052));
        b = fr_ldob(x, wins);
        fr_n(x, 3u);
        fr_cmpo(x, a, b);
        if (!(a > b)) {
            fr_stob(x, UINT32_C(0x0050004e), side);
            fr_n(x, 3u);
            end = 1;
        }
    }
    if (end) {
        /* 0xe800: the match is over. */
        fr_stob(x, UINT32_C(0x00500065), fr_ldib(x, UINT32_C(0x0050004e)));
        fr_n(x, 2u);
        flag_set(x, RD_FLAGS, 1u);
        flag_set(x, UINT32_C(0x00500240), 0u);
    }
    /* 0xe838 */
    flag_set(x, UINT32_C(0x00500240), 2u);
    a = fr_ldob(x, UINT32_C(0x00500054));
    fr_n(x, 2u);
    fr_cmpo(x, 11u, a);
    if (!(11u <= a)) {
        fr_call(x, UINT32_C(0x0005451c), round_score_5451c);
    }
    a = fr_ldob(x, UINT32_C(0x00500f00));
    fr_n(x, 2u);
    fr_cmpo(x, 1u, a);
    if (a != 1u) {
        FR_G(x, 0) = UINT32_C(0x00ba7b00);
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x00043888), fr_sound_queue_command);
        FR_G(x, 0) = UINT32_C(0x00bb7b00);
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x00043888), fr_sound_queue_command);
    }
    /* 0xe880 */
    fr_n(x, 2u);
    if (fr_bit(x, 1u, fr_ld(x, RD_FLAGS))) {
        int marks = 0;

        a = fr_ldob(x, UINT32_C(0x0050004c));
        fr_n(x, 2u);
        fr_cmpo(x, 1u, a);
        if (1u < a) {
            marks = 1;
        } else {
            fr_st(x, UINT32_C(0x00500074), fr_ld(x, UINT32_C(0x00500070)));
            r4 = fr_ldob(x, UINT32_C(0x00500054));
            fr_n(x, 2u + 2u);
            fr_cmpo(x, 11u, r4);
            if (r4 != 11u) {
                a = fr_ldob(x, UINT32_C(0x0050004c));
                b = fr_ldob(x, UINT32_C(0x0050004e));
                fr_n(x, 3u);
                fr_cmpo(x, a, b);
            }
            if (r4 == 11u || a == b) {
                uint32_t h = 0u;

                fr_stob(x, UINT32_C(0x00500067), r4 + 1u);
                fr_n(x, 2u);
                flag_set(x, UINT32_C(0x00500240), 1u);
                h = fr_ldos(x, UINT32_C(0x00500088));
                fr_n(x, 2u);
                if (fr_bit(x, 0u, h)) {
                    fr_n(x, 1u);
                    if (!fr_bit(x, 7u, h)) {
                        fr_stos(x, UINT32_C(0x00500088), h | 2u);
                        fr_n(x, 2u);
                    }
                }
                marks = 1;
            }
        }
        if (marks) {
            /* 0xe904 */
            flag_set(x, UINT32_C(0x00500240), 5u);
            a = fr_ldob(x, UINT32_C(0x00500065));
            fr_n(x, 2u);
            fr_cmpo(x, 0u, a);
            if (a != 0u) {
                flag_set(x, UINT32_C(0x00500240), 3u);
                fr_n(x, 1u);
            } else {
                flag_set(x, UINT32_C(0x00500240), 4u);
            }
        }
    }
    /* 0xe950: the result voice. */
    a = fr_ldob(x, UINT32_C(0x00500050));
    fr_n(x, 2u);
    fr_cmpo(x, 0u, a);
    if (a == 0u) {
        a = fr_ldos(x, UINT32_C(0x005000a0));
        b = fr_ldos(x, r3 + 0x1acu);
        fr_n(x, 3u);
        fr_cmpo(x, a, b);
        if (a == b) {
            FR_G(x, 0) = 108u;
            fr_n(x, 2u);
        } else {
            a = fr_ldos(x, UINT32_C(0x005000a0));
            b = fr_ldos(x, r4 + 0x1acu);
            fr_n(x, 3u);
            fr_cmpo(x, a, b);
            FR_G(x, 0) = a == b ? 108u : 112u;
            fr_n(x, 2u);
        }
    } else {
        a = fr_ldob(x, UINT32_C(0x00500050));
        fr_n(x, 2u);
        fr_cmpo(x, 1u, a);
        if (a == 1u) {
            FR_G(x, 0) = 124u;
            fr_n(x, 2u);
        } else {
            a = fr_ldob(x, UINT32_C(0x0050004d));
            fr_n(x, 2u);
            fr_cmpo(x, 2u, a);
            if (a == 2u) {
                FR_G(x, 0) = 116u;
                fr_n(x, 1u);
            } else {
                FR_G(x, 0) = 120u;
                fr_n(x, 2u);
            }
        }
    }
    FR_G(x, 1) = 0u;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00043a40), voice_queue_43a40);
    /* 0xe9c8 */
    flag_set(x, fr_ld(x, UINT32_C(0x00500834)), 14u);
    fr_n(x, 1u + 2u);
    if (fr_bit(x, 1u, fr_ld(x, RD_FLAGS))) {
        a = fr_ldob(x, UINT32_C(0x0050004c));
        fr_n(x, 2u);
        fr_cmpo(x, 2u, a);
        if (a == 2u) {
            uint32_t count = 0u;

            p = fr_ld(x, UINT32_C(0x00500834));
            fr_st(x, p, fr_ld(x, p) | (UINT32_C(1) << 21u) |
                            (UINT32_C(1) << 13u));
            r3 = fr_ldob(x, UINT32_C(0x0050004e));
            r4 = fr_ldob(x, UINT32_C(0x00500066));
            fr_n(x, 5u + 3u);
            fr_cmpo(x, r3, r4);
            if (r3 == r4) {
                count = (fr_ldos(x, UINT32_C(0x005000a2)) + 1u) & 0xffffu;
                fr_stos(x, UINT32_C(0x005000a2), count);
                fr_n(x, 3u + 2u);
                fr_cmpo(x, 0u, count & 3u);
                if ((count & 3u) == 0u) {
                    fr_n(x, 1u);
                    if (fr_bit(x, 0u, r4)) {
                        flag_clear(x, RD_FLAGS, 19u);
                    } else {
                        flag_clear(x, RD_FLAGS, 18u);
                        fr_n(x, 1u);
                    }
                }
                count = fr_ldos(x, UINT32_C(0x005000a2));
                fr_n(x, 2u);
                fr_cmpo(x, 20u, count);
                if (count == 20u) {
                    uint32_t kind = fr_ldob(
                        x, fr_ld(x, UINT32_C(0x00500804) + 4u * (r4 & 1u)) +
                               0x1b1u);

                    fr_n(x, 4u);
                    fr_cmpo(x, 3u, kind);
                    if (kind == 3u) {
                        fr_st(x, UINT32_C(0x00500230),
                              1u - fr_ld(x, UINT32_C(0x00500230)));
                        fr_n(x, 3u);
                    }
                }
                fr_st(x, UINT32_C(0x0050023c),
                      fr_ld(x, UINT32_C(0x0050023c)) + 1u);
                fr_n(x, 3u + 1u);
            } else {
                fr_stos(x, UINT32_C(0x005000a2), 1u);
                fr_stob(x, UINT32_C(0x00500066), r3);
                fr_st(x, UINT32_C(0x0050023c), 1u);
                fr_n(x, 5u);
            }
            /* 0xead8 */
            a = fr_ldob(x, fr_ld(x, UINT32_C(0x00500804)) + 0x1b1u);
            b = fr_ldob(x, fr_ld(x, UINT32_C(0x00500808)) + 0x1b1u);
            fr_n(x, 4u + 1u);
            fr_cmpo(x, 4u, a);
            if (a == 4u) {
                fr_n(x, 1u);
                fr_cmpo(x, 4u, b);
            }
            if (a == 4u && b == 4u) {
                fr_n(x, 1u);
            } else {
                fr_st(x, UINT32_C(0x0050023c), 0u);
                fr_n(x, 2u);
            }
        }
    }
    /* 0xeb08 */
    fr_st(x, UINT32_C(0x00500024), 96u);
    fr_stob(x, UINT32_C(0x00500048), 6u);
    fr_stos(x, UINT32_C(0x00500092), 0u);
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    fr_n(x, 2u + 2u + 2u + 3u + 1u);
    counter_step_f0d8(x);
}

/* 0x9480: the table CRC-16 of g2 bytes from g0, stepping g1 + 1 bytes
 * at a time, through the 256 halfwords at 0x02000000; the result is in
 * g0. */
static void crc16_9480(fr_ctx *x)
{
    uint32_t address = FR_G(x, 0);
    const uint32_t stride = FR_G(x, 1) + 1u;
    int32_t left = (int32_t)(FR_G(x, 2) - 1u);
    uint32_t crc = 0u;
    int32_t old = 0;

    fr_n(x, 4u);
    do {
        const uint32_t low = (crc << 8u) & UINT32_C(0xff00);
        const uint32_t index = ((crc >> 8u) ^ fr_ldob(x, address)) & 0xffu;

        address += stride;
        crc = fr_ldos(x, UINT32_C(0x02000000) + 2u * index) ^ low;
        old = left;
        left -= 1;
        fr_n(x, 12u);
    } while (0 < old);
    fr_cmpi(x, 0u, (uint32_t)old);
    FR_G(x, 0) = crc;
    FR_G(x, 1) = stride - 1u;
    fr_n(x, 1u);
}

/* 0x5ff7c: the CRC of the 0x644 operator-data bytes at +0x33a8 of the
 * 0x50016c backup block, kept at 0x01d03304. */
static void backup_crc_5ff7c(fr_ctx *x)
{
    FR_G(x, 0) = fr_ld(x, UINT32_C(0x0050016c)) + UINT32_C(0x33a8);
    FR_G(x, 2) = UINT32_C(0x644);
    FR_G(x, 1) = 0u;
    fr_n(x, 4u);
    fr_call(x, UINT32_C(0x00009480), crc16_9480);
    fr_stos(x, UINT32_C(0x01d03304), FR_G(x, 0));
    fr_n(x, 1u);
}

static void byte_count(fr_ctx *x, uint32_t address)
{
    fr_stob(x, address, fr_ldob(x, address) + 1u);
    fr_n(x, 3u);
}

/* 0x6d270: count the finished match in the operator statistics: a
 * one-player match (0x50004c 0 or 1) at 0x500194 and, by how it ended,
 * 0x500195 (draw) or 0x500196..0x500198 (by the 0x500050 kind); a
 * versus match at 0x500199 and 0x50019a (draw) or 0x50019b..0x50019d.
 * Then refresh the statistics CRC. */
static void match_stats_6d270(fr_ctx *x)
{
    const uint32_t mode = fr_ldob(x, UINT32_C(0x0050004c));
    uint32_t kind = 0u;
    uint32_t base = 0u;

    (void)fr_ld(x, UINT32_C(0x0050016c));
    fr_n(x, 3u);
    fr_cmpo(x, 1u, mode);
    if (1u < mode) {
        byte_count(x, UINT32_C(0x00500199));
        fr_n(x, 2u);
        fr_cmpo(x, 2u, fr_ldob(x, UINT32_C(0x0050004d)));
        if (fr_ldob(x, UINT32_C(0x0050004d)) == 2u) {
            byte_count(x, UINT32_C(0x0050019a));
        } else {
            fr_n(x, 2u);
            fr_cmpo(x, 1u, fr_ldob(x, UINT32_C(0x0050004d)));
            fr_n(x, fr_ldob(x, UINT32_C(0x0050004d)) == 1u ? 3u : 1u);
            base = UINT32_C(0x0050019b);
        }
    } else {
        fr_n(x, 2u);
        fr_cmpo(x, 1u, mode);
        byte_count(x, UINT32_C(0x00500194));
        fr_n(x, mode == 1u ? 3u + 2u : 2u);
        fr_cmpo(x, 2u, fr_ldob(x, UINT32_C(0x0050004d)));
        if (fr_ldob(x, UINT32_C(0x0050004d)) == 2u) {
            fr_n(x, 1u);
            byte_count(x, UINT32_C(0x00500195));
            fr_n(x, 1u);
        } else {
            base = UINT32_C(0x00500196);
        }
    }
    if (base != 0u) {
        kind = fr_ldob(x, UINT32_C(0x00500050));
        fr_n(x, 2u);
        fr_cmpo(x, 0u, kind);
        if (kind != 0u) {
            fr_n(x, 2u);
            fr_cmpo(x, 1u, kind);
        }
        byte_count(x, base + (kind == 0u ? 0u : kind == 1u ? 1u : 2u));
        fr_n(x, 1u);
    }
    fr_call(x, UINT32_C(0x0005ff7c), backup_crc_5ff7c);
}

/* 0x39e34: keep the round for the replay: the slot at 0x5a0010 +
 * (round - 1) * 0x4050 gets the 0x50a00c seed, the winner, both
 * fighters' characters (+0x1b0) and costumes (+0x69c), the 0x50085c
 * task's 17 words from +0x40 and the 16 KB recording at 0x535000. */
static void replay_save_39e34(fr_ctx *x)
{
    const uint32_t f1 = fr_ld(x, UINT32_C(0x00500804));
    const uint32_t f2 = fr_ld(x, UINT32_C(0x00500808));
    const uint32_t slot =
        UINT32_C(0x005a0010) +
        (fr_ldob(x, UINT32_C(0x00500054)) - 1u) * UINT32_C(0x4050);
    uint32_t task = 0u;
    uint32_t from = 0u;
    uint32_t to = 0u;
    uint32_t count = 0u;
    uint32_t old = 0u;
    uint32_t i = 0u;

    FR_G(x, 7) = f1;
    FR_G(x, 8) = f2;
    FR_G(x, 5) = slot;
    fr_st(x, slot, fr_ld(x, UINT32_C(0x0050a00c)));
    fr_stob(x, slot + 5u, fr_ldib(x, f1 + 0x1b0u));
    fr_stob(x, slot + 6u, fr_ldib(x, f1 + 0x69cu));
    fr_stob(x, slot + 7u, fr_ldib(x, f2 + 0x1b0u));
    fr_stob(x, slot + 8u, fr_ldib(x, f2 + 0x69cu));
    fr_n(x, 8u + 2u + 8u + 2u);
    fr_cmpo(x, 0u, fr_ldob(x, UINT32_C(0x0050004d)));
    if (fr_ldob(x, UINT32_C(0x0050004d)) == 0u) {
        fr_stob(x, slot + 4u, 0u);
        fr_n(x, 3u);
    } else {
        fr_stob(x, slot + 4u, 1u);
        fr_n(x, 2u);
    }
    task = fr_ld(x, UINT32_C(0x0050085c));
    FR_G(x, 6) = task;
    fr_n(x, 4u);
    for (from = task + 0x40u, to = slot + 0xcu; from < task + 0x84u;
         from += 4u, to += 4u) {
        fr_st(x, to, fr_ld(x, from));
        fr_n(x, 5u);
    }
    fr_cmpo(x, from, task + 0x84u);
    fr_n(x, 3u);
    from = UINT32_C(0x00535000);
    to = slot + 0x50u;
    count = 1024u;
    do {
        for (i = 0u; i < 4u; ++i) {
            FR_G(x, i) = fr_ld(x, from + 4u * i);
        }
        for (i = 0u; i < 4u; ++i) {
            fr_st(x, to + 4u * i, FR_G(x, i));
        }
        from += 16u;
        to += 16u;
        old = count;
        count -= 1u;
        fr_n(x, 6u);
    } while (1u < old);
    fr_cmpo(x, 1u, old);
}

static void task_stop(fr_ctx *x, uint32_t slot)
{
    const uint32_t task = fr_ld(x, slot);

    fr_st(x, task, fr_ld(x, task) & ~(UINT32_C(1) << 31u));
    fr_n(x, 5u);
}

/* 0xeb44 (phase 13): after the result, count the frames (0x500092)
 * while the 0x500700 input bits of the side in 0x500065 are all held,
 * keep the 0x500048 state at 7 and wait for the 0x500024 countdown.
 * When it runs out, count the match in the statistics (0x6d270), hand
 * the winner's 0x1f4..0x1fc words to the 0x500860 task, stop the
 * 0x50081c task's bits 0 and 1, step the phase, keep a one-player round
 * for the replay (0x39e34) and stop the 0x50085c, 0x500854 and 0x500858
 * tasks. A drawn final round that ends the match (0xebe0) stays on the
 * interpreter. */
static void result_wait_eb44(fr_ctx *x)
{
    const uint32_t side = fr_ldob(x, UINT32_C(0x00500065));
    const uint32_t shift = side << 3u;
    const uint32_t mask = shift < 32u ? UINT32_C(0x700) << shift : 0u;
    uint32_t winner = 0u;
    uint32_t task = 0u;
    uint32_t r7 = 0u;

    fr_n(x, 6u);
    fr_cmpo(x, mask, fr_ld(x, UINT32_C(0x00500700)) & mask);
    fr_n(x, 1u);
    if ((fr_ld(x, UINT32_C(0x00500700)) & mask) == mask) {
        fr_stos(x, UINT32_C(0x00500092),
                fr_ldis(x, UINT32_C(0x00500092)) + 1u);
        fr_n(x, 3u);
    }
    fr_stob(x, UINT32_C(0x00500048), 7u);
    fr_n(x, 4u);
    fr_cmpi(x, 0u, fr_ld(x, UINT32_C(0x00500024)));
    if ((int32_t)fr_ld(x, UINT32_C(0x00500024)) > 0) {
        counter_step_f0d8(x);
        return;
    }
    fr_st(x, UINT32_C(0x00500240),
          fr_ld(x, UINT32_C(0x00500240)) & ~(UINT32_C(1) << 2u));
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x0006d270), match_stats_6d270);
    /* 0xebac; the supported check keeps 0xebe0 off this path. */
    winner = fr_ldob(x, UINT32_C(0x0050004d));
    fr_n(x, 2u);
    fr_cmpo(x, 2u, winner);
    if (winner == 2u) {
        const uint32_t w1 = fr_ldob(x, UINT32_C(0x0050004f));
        const uint32_t w2 = fr_ldob(x, UINT32_C(0x00500051));

        fr_n(x, 3u);
        fr_cmpo(x, w1, w2);
        if (w1 == w2) {
            fr_n(x, 3u);
            fr_cmpo(x, fr_ldob(x, UINT32_C(0x00500052)), w1);
        }
    }
    /* 0xed1c */
    task = fr_ld(x, UINT32_C(0x00500860));
    r7 = fr_ld(x, UINT32_C(0x00500804));
    fr_n(x, 5u);
    fr_cmpo(x, 0u, winner);
    if (winner != 0u) {
        r7 = fr_ld(x, UINT32_C(0x00500808));
        fr_n(x, 3u);
    }
    fr_st(x, task + 0x44u, fr_ld(x, r7 + 0x1f4u));
    fr_st(x, task + 0x48u, fr_ld(x, r7 + 0x1f8u));
    fr_st(x, task + 0x4cu, fr_ld(x, r7 + 0x1fcu));
    task = fr_ld(x, UINT32_C(0x0050081c));
    fr_st(x, task, fr_ld(x, task) & ~UINT32_C(3));
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    fr_n(x, 6u + 7u + 3u + 2u);
    fr_cmpo(x, 2u, fr_ldob(x, UINT32_C(0x0050004c)));
    if (fr_ldob(x, UINT32_C(0x0050004c)) != 2u) {
        fr_call(x, UINT32_C(0x00039e34), replay_save_39e34);
    }
    task_stop(x, UINT32_C(0x0050085c));
    task_stop(x, UINT32_C(0x00500854));
    task_stop(x, UINT32_C(0x00500858));
    fr_n(x, 1u);
    counter_step_f0d8(x);
}

static void task_start_at(fr_ctx *x, uint32_t slot, uint32_t routine)
{
    const uint32_t task = fr_ld(x, slot);

    fr_st(x, task, fr_ld(x, task) | (UINT32_C(1) << 31u));
    fr_st(x, task + 0xcu, routine);
    fr_n(x, 7u);
}

/* 0xedf4 (phase 14): close the round. Blank the two text fields and the
 * 64 x 33 text area at 0x1000500, stop the fighters' and the round's
 * tasks and restart the 0x500860 one at 0x3a824, hand it the winner and
 * loser (by 0x50004e when the match is over), then either go to phase 16
 * with the 0x500828 task at 0x221cc (a match won by time, a draw or with
 * 0x500068 bit 20) or keep the 0x500092 hold count (and, after 31 frames
 * of holding, mark the 0x500068 continue bit of that side), set the
 * 0x500048 state to 17 and step the phase. */
static void round_close_edf4(fr_ctx *x)
{
    static const uint32_t stops[6] = {
        UINT32_C(0x00500858), UINT32_C(0x00500854), UINT32_C(0x00500844),
        UINT32_C(0x00500850), UINT32_C(0x00500848), UINT32_C(0x00500828)
    };
    uint32_t r7 = 0u;
    uint32_t r8 = 0u;
    uint32_t flags = 0u;
    uint32_t held = 0u;
    uint32_t task = 0u;
    uint32_t i = 0u;

    FR_G(x, 9) = UINT32_C(0x01000392);
    FR_G(x, 0) = 3u;
    FR_G(x, 1) = 1u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
    FR_G(x, 9) = UINT32_C(0x010003e4);
    FR_G(x, 0) = 3u;
    FR_G(x, 1) = 1u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
    task_stop(x, UINT32_C(0x00500804));
    task_stop(x, UINT32_C(0x00500808));
    task_stop(x, UINT32_C(0x0050081c));
    task_start_at(x, UINT32_C(0x00500860), UINT32_C(0x0003a824));
    for (i = 0u; i < 6u; ++i) {
        task_stop(x, stops[i]);
    }
    task = fr_ld(x, UINT32_C(0x0050081c));
    fr_st(x, task, fr_ld(x, task) & ~UINT32_C(3));
    FR_G(x, 9) = UINT32_C(0x01000500);
    FR_G(x, 0) = 64u;
    FR_G(x, 1) = 33u;
    fr_n(x, 7u + 4u);
    fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
    /* 0xef50 */
    r7 = fr_ld(x, UINT32_C(0x00500804));
    r8 = fr_ld(x, UINT32_C(0x00500808));
    fr_n(x, 4u + 2u);
    if (!fr_bit(x, 1u, fr_ld(x, RD_FLAGS))) {
        fr_cmpo(x, 0u, fr_ldob(x, UINT32_C(0x0050004d)));
        if (fr_ldob(x, UINT32_C(0x0050004d)) != 0u) {
            r7 = r8;
            r8 = fr_ld(x, UINT32_C(0x00500804));
            fr_n(x, 4u);
        }
    } else {
        fr_cmpo(x, 0u, fr_ldob(x, UINT32_C(0x0050004e)));
        if (fr_ldob(x, UINT32_C(0x0050004e)) != 0u) {
            r7 = r8;
            r8 = fr_ld(x, UINT32_C(0x00500804));
            fr_n(x, 3u);
        }
    }
    task = fr_ld(x, UINT32_C(0x00500860));
    fr_st(x, task + 0x74u, r7);
    fr_st(x, task + 0x78u, r8);
    fr_n(x, 3u + 2u);
    fr_cmpo(x, 2u, fr_ldob(x, UINT32_C(0x00500050)));
    if (fr_ldob(x, UINT32_C(0x00500050)) != 2u) {
        fr_n(x, 2u);
        fr_cmpo(x, 2u, fr_ldob(x, UINT32_C(0x0050004d)));
        if (fr_ldob(x, UINT32_C(0x0050004d)) != 2u) {
            fr_n(x, 2u);
            if (!fr_bit(x, 20u, fr_ld(x, RD_FLAGS))) {
                /* 0xf024 */
                uint32_t value = UINT32_C(320);

                held = fr_ldos(x, UINT32_C(0x00500092));
                fr_n(x, 1u + 1u + 2u);
                fr_cmpo(x, 31u, held);
                if (!(31u > held)) {
                    const uint32_t side = fr_ldob(x, UINT32_C(0x00500065));
                    uint32_t bit = 0u;
                    int set = 0;

                    flags = fr_ld(x, RD_FLAGS);
                    fr_n(x, 3u);
                    fr_cmpo(x, 1u, side);
                    fr_n(x, 1u);
                    if (side != 1u) {
                        if (!fr_bit(x, 18u, flags)) {
                            fr_n(x, 2u);
                            fr_cmpo(x, 1u, fr_ldob(x, UINT32_C(0x0050004c)));
                            if (fr_ldob(x, UINT32_C(0x0050004c)) != 1u) {
                                bit = UINT32_C(3) << 17u;
                                fr_n(x, 2u);
                                set = 1;
                            }
                        }
                    } else if (!fr_bit(x, 19u, flags)) {
                        fr_n(x, 2u);
                        fr_cmpo(x, 0u, fr_ldob(x, UINT32_C(0x0050004c)));
                        if (fr_ldob(x, UINT32_C(0x0050004c)) != 0u) {
                            bit = UINT32_C(5) << 17u;
                            fr_n(x, 1u);
                            set = 1;
                        }
                    }
                    if (set) {
                        value = (value - 1u) << 1u;
                        fr_st(x, RD_FLAGS, flags | bit);
                        fr_st(x, UINT32_C(0x0050a000), UINT32_C(0x3a3117c4));
                        fr_n(x, 6u);
                    }
                }
                /* 0xf098 */
                fr_st(x, UINT32_C(0x00500092), value);
                fr_stob(x, UINT32_C(0x00500048), 17u);
                task = fr_ld(x, UINT32_C(0x00500834));
                fr_st(x, task, fr_ld(x, task) | (UINT32_C(1) << 13u));
                fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
                fr_n(x, 1u + 2u + 4u + 3u + 1u);
                counter_step_f0d8(x);
                return;
            }
        }
    }
    /* 0xefd8 */
    fr_stob(x, RD_PHASE, 16u);
    fr_n(x, 2u);
    task_stop(x, UINT32_C(0x00500860));
    task_start_at(x, UINT32_C(0x00500828), UINT32_C(0x000221cc));
    fr_n(x, 1u);
    counter_step_f0d8(x);
}

/* 0xf0f4 (phase 15): set the 0x500048 state to 18, clear the 0x500024
 * countdown and let the replay task run while the 0x500092 count lasts.
 * Then stop the 0x500858, replay, 0x500844 and 0x500848 tasks, blank
 * the 64 x 33 text area, clear the 0x500068 continue bit 17 (unless bit
 * 20) with a new 0x50a000 seed and step the phase. */
static void replay_wait_f0f4(fr_ctx *x)
{
    uint32_t flags = 0u;

    fr_stob(x, UINT32_C(0x00500048), 18u);
    fr_st(x, UINT32_C(0x00500024), 0u);
    fr_n(x, 4u + 3u);
    if (fr_bit(x, 31u, fr_ld(x, fr_ld(x, UINT32_C(0x00500860))))) {
        const uint32_t left = fr_ldos(x, UINT32_C(0x00500092));

        fr_n(x, 2u);
        fr_cmpo(x, 0u, left);
        if (left != 0u) {
            fr_stos(x, UINT32_C(0x00500092),
                    fr_ldis(x, UINT32_C(0x00500092)) - 1u);
            fr_n(x, 4u);
            counter_step_f0d8(x);
            return;
        }
    }
    fr_n(x, 1u);
    task_stop(x, UINT32_C(0x00500858));
    task_stop(x, UINT32_C(0x00500860));
    task_stop(x, UINT32_C(0x00500844));
    task_stop(x, UINT32_C(0x00500848));
    FR_G(x, 9) = UINT32_C(0x01000500);
    FR_G(x, 0) = 64u;
    FR_G(x, 1) = 33u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
    flags = fr_ld(x, RD_FLAGS);
    fr_n(x, 3u);
    if (!fr_bit(x, 20u, flags)) {
        fr_st(x, RD_FLAGS, flags & ~(UINT32_C(1) << 17u));
        fr_st(x, UINT32_C(0x0050a000), UINT32_C(0x3b32674f));
        fr_n(x, 4u);
    }
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    fr_n(x, 4u);
    counter_step_f0d8(x);
}

/* The time and accumulated operator statistics are low-word first. The
 * ROM clears carry before each paired subc/addc, so the resulting memory
 * values are the modulo-2^64 difference/sum. The following CRC compare
 * replaces the arithmetic condition before control returns. */
static uint64_t operator_time(fr_ctx *x, uint32_t address)
{
    const uint32_t low = fr_ld(x, address);
    const uint32_t high = fr_ld(x, address + 4u);

    return ((uint64_t)high << 32u) | low;
}

static void store_operator_time(fr_ctx *x, uint32_t address, uint64_t value)
{
    fr_st(x, address, (uint32_t)value);
    fr_st(x, address + 4u, (uint32_t)(value >> 32u));
}

static void record_stage_attempt_6d8b4(fr_ctx *x)
{
    const uint32_t base = fr_ld(x, UINT32_C(0x0050016c));
    const uint32_t own = fr_ldob(x, UINT32_C(0x0050004c));
    const uint32_t slot = (fr_ldob(x, UINT32_C(0x00500054)) - 1u) * 16u;
    const uint32_t attempts = fr_ld(x, base + 0x3420u + slot) + 1u;
    uint64_t time = 0u;
    uint64_t started = 0u;
    uint64_t elapsed = 0u;

    fr_cmpo(x, 2u, own);
    fr_st(x, UINT32_C(0x01d03420) + slot, attempts);
    fr_st(x, UINT32_C(0x0059c420) + slot, attempts);
    started = operator_time(x, UINT32_C(0x0050018c));
    time = operator_time(x, base + 0x3318u);
    elapsed = time - started;
    elapsed += operator_time(x, base + 0x3428u + slot);
    store_operator_time(x, UINT32_C(0x01d03428) + slot, elapsed);
    store_operator_time(x, UINT32_C(0x0059c428) + slot, elapsed);
    fr_n(x, 24u);
    fr_call(x, UINT32_C(0x0005ff7c), backup_crc_5ff7c);
}

static void record_stage_win_6d970(fr_ctx *x)
{
    const uint32_t base = fr_ld(x, UINT32_C(0x0050016c));
    const uint64_t now = operator_time(x, base + 0x3318u);
    const uint64_t start = operator_time(x, UINT32_C(0x005000b0));
    const uint64_t previous = operator_time(x, UINT32_C(0x00500184));
    uint32_t slot = 0u;
    uint32_t wins = 0u;

    store_operator_time(x, UINT32_C(0x00500184), previous + (now - start));
    store_operator_time(x, UINT32_C(0x005000b0),
                        operator_time(x, base + 0x3318u));
    slot = (fr_ldob(x, UINT32_C(0x00500054)) - 1u) * 16u;
    wins = fr_ld(x, fr_ld(x, UINT32_C(0x0050016c)) + 0x3424u + slot) + 1u;
    fr_st(x, UINT32_C(0x01d03424) + slot, wins);
    fr_st(x, UINT32_C(0x0059c424) + slot, wins);
    fr_n(x, 20u);
    fr_call(x, UINT32_C(0x0005ff7c), backup_crc_5ff7c);
}

/* 0xf23c: the winning one-player route before stage 11. Record the
 * attempt, elapsed time and win, then arm phase 0 for the next stage.
 * Different winners, versus, and the final-stage path stay gated. */
static void match_won_f23c(fr_ctx *x)
{
    uint32_t stage = 0u;
    uint32_t stage_task = 0u;
    uint32_t own = 0u;
    uint32_t winner = 0u;

    fr_call(x, UINT32_C(0x0006d8b4), record_stage_attempt_6d8b4);
    fr_st(x, UINT32_C(0x00500240), fr_ld(x, UINT32_C(0x00500240)) & ~1u);
    own = fr_ldob(x, UINT32_C(0x0050004c));
    fr_cmpo(x, 1u, own);
    own = fr_ldob(x, UINT32_C(0x0050004c));
    winner = fr_ldob(x, UINT32_C(0x0050004e));
    fr_cmpo(x, own, winner);
    fr_st(x, RD_FLAGS, fr_ld(x, RD_FLAGS) & ~(1u << 4u));
    stage = fr_ldob(x, UINT32_C(0x00500054));
    fr_cmpo(x, 11u, stage);
    fr_n(x, 13u);

    fr_call(x, UINT32_C(0x0006d970), record_stage_win_6d970);
    fr_st(x, UINT32_C(0x00500240), fr_ld(x, UINT32_C(0x00500240)) & ~2u);
    stage = fr_ldob(x, UINT32_C(0x00500054)) + 1u;
    fr_stob(x, UINT32_C(0x00500054), stage);
    fr_stob(x, UINT32_C(0x00500067), stage);
    stage_task = fr_ld(x, UINT32_C(0x00500850));
    fr_stos(x, stage_task + 0x244u, 0u);
    fr_stob(x, RD_PHASE, 0u);
    fr_n(x, 13u);
    counter_step_f0d8(x);
}

/* 0xf208: either start another round or record the winning match and
 * advance to the next stage. */
static void ret_10080(fr_ctx *x)
{
    (void)x;
}

static void next_round_start_f208(fr_ctx *x)
{
    fr_n(x, 2u);
    if (fr_bit(x, 1u, fr_ld(x, RD_FLAGS))) {
        match_won_f23c(x);
        return;
    }
    fr_stob(x, RD_PHASE, 4u);
    fr_stob(x, UINT32_C(0x00500055),
            fr_ldib(x, UINT32_C(0x00500055)) + 1u);
    fr_n(x, 5u);
    fr_call(x, UINT32_C(0x00010080), ret_10080);
    fr_n(x, 1u);
    counter_step_f0d8(x);
}

/* 0xf930: stop the per-side tasks 0x500884 and 0x500888, flag the
 * 0x500834 task (bit 16) and go on at 0xf208. */
static void side_tasks_stop_f930(fr_ctx *x)
{
    uint32_t task = 0u;

    task_stop(x, UINT32_C(0x00500884));
    task_stop(x, UINT32_C(0x00500888));
    task = fr_ld(x, UINT32_C(0x00500834));
    fr_st(x, task, fr_ld(x, task) | (UINT32_C(1) << 16u));
    fr_n(x, 6u);
    next_round_start_f208(x);
}

/* 0xf918: a start input skips the wait: queue sounds 0xba7b00 and
 * 0xbb7b00, then 0xf930. */
static void start_skip_f918(fr_ctx *x)
{
    FR_G(x, 0) = UINT32_C(0x00ba7b00);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00043888), fr_sound_queue_command);
    FR_G(x, 0) = UINT32_C(0x00bb7b00);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00043888), fr_sound_queue_command);
    side_tasks_stop_f930(x);
}

/* 0xf85c, the tail of phase 16 and all of phase 17: unless 0x508000 bit
 * 2 is set (or mode 11 with 0x500068 bit 1), a start input of a side
 * other than 0x50004c skips the wait (0xf918); so does the countdown
 * running out while neither fighter's 0x770 halfword is set (0xf930).
 * Otherwise count the 0x500024 countdown down. */
static void next_round_wait_f85c(fr_ctx *x)
{
    uint32_t side = 0u;
    uint32_t r5 = 0u;

    fr_n(x, 2u);
    if (!fr_bit(x, 2u, fr_ld(x, UINT32_C(0x00508000)))) {
        const uint32_t mode = fr_ldob(x, UINT32_C(0x00500054));
        int go_on = 1;

        fr_n(x, 6u);
        fr_cmpo(x, mode, 11u);
        if (mode == 11u) {
            fr_n(x, 2u);
            go_on = !fr_bit(x, 1u, fr_ld(x, RD_FLAGS));
        }
        if (go_on) {
            const uint32_t input = fr_ld(x, UINT32_C(0x00500704));
            uint32_t own = fr_ldob(x, UINT32_C(0x0050004c));

            fr_n(x, 3u);
            fr_cmpo(x, 1u, own);
            if (own != 1u) {
                fr_n(x, 1u);
                if (fr_bit(x, 4u, input)) {
                    start_skip_f918(x);
                    return;
                }
            }
            own = fr_ldob(x, UINT32_C(0x0050004c));
            fr_n(x, 2u);
            fr_cmpo(x, 0u, own);
            if (own != 0u) {
                fr_n(x, 1u);
                if (fr_bit(x, 5u, input)) {
                    start_skip_f918(x);
                    return;
                }
            }
        }
    }
    side = fr_ldob(x, UINT32_C(0x00500091));
    fr_n(x, 4u);
    fr_cmpo(x, 1u, side);
    if (side != 1u) {
        fr_n(x, 2u);
    }
    r5 = fr_ldos(x, fr_ld(x, UINT32_C(0x00500804)) + 0x770u) |
         fr_ldos(x, fr_ld(x, UINT32_C(0x00500808)) + 0x770u);
    fr_n(x, 6u);
    fr_cmpo(x, 0u, r5);
    if (r5 == 0u) {
        const uint32_t count = fr_ld(x, UINT32_C(0x00500024));

        fr_n(x, 2u);
        fr_cmpi(x, 0u, count);
        if ((int32_t)count <= 0) {
            side_tasks_stop_f930(x);
            return;
        }
    }
    fr_n(x, 1u);
    counter_step_f0d8(x);
}

/* 0xf61c (phase 16), the step into the next round when the match goes
 * on: mark the 0x500834 task (bit 27 off, bit 28 on), start the 0x500850
 * task at 0x51d3c, copy the 0x500065 side into 0x500091, then reload the
 * 0x500024 countdown with 160. With the 0x500068 bit 1 set and the side
 * neither 0x50004c nor 2, flip 0x500091 bit 0 and on stage 7 flag the
 * 0x50084c task (0x40 bit 1) when the side's fighter has no more of the
 * 0x1ac halfword than the other. Set the 0x500048 state to 8 and its
 * 0x50004a count to 1; with bit 1 also state 10, update the 0x500088
 * stage mask, mark the 0x500864 task and queue sound 0xad1006. Start the
 * 0x500884, 0x500888 and 0x500828 tasks (0x3aed0, 0x3af9c, 0x221cc), step
 * the phase and go on at 0xf85c. Side 2 goes straight to 0xf208. */
static void next_round_f61c(fr_ctx *x)
{
    uint32_t task = 0u;
    uint32_t side = 0u;
    uint32_t flags = 0u;

    task = fr_ld(x, UINT32_C(0x00500834));
    fr_st(x, task, (fr_ld(x, task) & ~(UINT32_C(1) << 27u)) |
                       (UINT32_C(1) << 28u));
    fr_n(x, 5u);
    task_start_at(x, UINT32_C(0x00500850), UINT32_C(0x00051d3c));
    fr_stob(x, UINT32_C(0x00500091), fr_ldib(x, UINT32_C(0x00500065)));
    side = fr_ldob(x, UINT32_C(0x00500065));
    fr_n(x, 4u);
    fr_cmpo(x, 2u, side);
    if (side == 2u) {
        next_round_start_f208(x);
        return;
    }
    flags = fr_ld(x, RD_FLAGS);
    fr_n(x, 2u);
    if (!fr_bit(x, 1u, flags)) {
        fr_n(x, 3u);
    } else {
        const uint32_t own = fr_ldob(x, UINT32_C(0x0050004c));

        fr_n(x, 3u);
        fr_cmpo(x, 2u, own);
        if (own == 2u) {
            fr_n(x, 3u);
        } else {
            const uint32_t current = fr_ldob(x, UINT32_C(0x00500065));

            fr_n(x, 2u);
            fr_cmpo(x, current, own);
            if (current == own) {
                fr_n(x, 3u);
            } else {
                const uint32_t flipped =
                    fr_ldob(x, UINT32_C(0x00500091)) ^ 1u;
                uint32_t stage = 0u;

                fr_stob(x, UINT32_C(0x00500091), flipped);
                stage = fr_ldob(x, RD_STAGE);
                fr_n(x, 5u);
                fr_cmpo(x, 7u, stage);
                if (stage == 7u) {
                    uint32_t r10 = 0u;
                    uint32_t r11 = 0u;
                    uint32_t r8 = 0u;
                    uint32_t r9 = 0u;

                    fr_n(x, 1u);
                    fr_cmpo(x, 1u, flipped);
                    if (flipped == 1u) {
                        r10 = fr_ld(x, UINT32_C(0x00500804));
                        r11 = fr_ld(x, UINT32_C(0x00500808));
                        fr_n(x, 2u);
                    } else {
                        r10 = fr_ld(x, UINT32_C(0x00500808));
                        r11 = fr_ld(x, UINT32_C(0x00500804));
                        fr_n(x, 3u);
                    }
                    r8 = fr_ldos(x, r10 + 0x1acu);
                    r9 = fr_ldos(x, r11 + 0x1acu);
                    fr_n(x, 3u);
                    fr_cmpo(x, r8, r9);
                    if (r8 <= r9) {
                        task = fr_ld(x, UINT32_C(0x0050084c));
                        fr_st(x, task + 0x40u,
                              fr_ld(x, task + 0x40u) | 2u);
                        fr_n(x, 4u);
                    }
                }
                fr_n(x, 2u);
            }
        }
    }
    fr_st(x, UINT32_C(0x00500024), 160u);
    fr_stob(x, UINT32_C(0x00500048), 8u);
    fr_stos(x, UINT32_C(0x0050004a), 1u);
    flags = fr_ld(x, RD_FLAGS);
    fr_n(x, 6u);
    if (fr_bit(x, 1u, flags)) {
        uint32_t mask = 0u;

        fr_stob(x, UINT32_C(0x00500048), 10u);
        mask = fr_ldos(x, UINT32_C(0x00500088));
        fr_n(x, 4u);
        if (!fr_bit(x, 8u, mask)) {
            const uint32_t bit =
                (6u - fr_ldob(x, UINT32_C(0x00500065))) & 31u;

            fr_n(x, 3u);
            if (fr_bit(x, bit, mask)) {
                fr_n(x, 1u);
                if (fr_bit(x, 7u, mask)) {
                    mask = UINT32_C(1) << 8u;
                    fr_n(x, 1u);
                } else {
                    mask = UINT32_C(3) << 8u;
                    fr_n(x, 2u);
                }
            }
            fr_stos(x, UINT32_C(0x00500088), mask & ~(UINT32_C(1) << 7u));
            fr_n(x, 2u);
        }
        task = fr_ld(x, UINT32_C(0x00500864));
        fr_st(x, task, (fr_ld(x, task) & ~(UINT32_C(1) << 29u)) |
                           (UINT32_C(1) << 28u));
        FR_G(x, 0) = UINT32_C(0x00ad1006);
        fr_n(x, 6u);
        fr_call(x, UINT32_C(0x00043888), fr_sound_queue_command);
        {
            const uint32_t own = fr_ldob(x, UINT32_C(0x0050004c));
            const uint32_t other = fr_ldob(x, UINT32_C(0x0050004e));

            fr_n(x, 3u);
            fr_cmpo(x, own, other);
            if (own == other) {
                fr_n(x, 1u);
            }
        }
    }
    fr_n(x, 2u);
    task_start_at(x, UINT32_C(0x00500884), UINT32_C(0x0003aed0));
    task_start_at(x, UINT32_C(0x00500888), UINT32_C(0x0003af9c));
    task_start_at(x, UINT32_C(0x00500828), UINT32_C(0x000221cc));
    fr_stob(x, RD_PHASE, fr_ldib(x, RD_PHASE) + 1u);
    fr_n(x, 4u);
    next_round_wait_f85c(x);
}

/* 0x313d8: with all of the 0x171730 input bits held, flag the 0x50084c
 * task (0x40 bit 1). */
static void input_hold_313d8(fr_ctx *x)
{
    const uint32_t mask = UINT32_C(0x00171730);
    const uint32_t held = fr_ld(x, UINT32_C(0x00500700)) & mask;

    fr_n(x, 4u);
    fr_cmpo(x, mask, held);
    if (held == mask) {
        const uint32_t task = fr_ld(x, UINT32_C(0x0050084c));

        fr_st(x, task + 0x40u, fr_ld(x, task + 0x40u) | 2u);
        fr_n(x, 4u);
    }
}

/* 0x1344, the coin/start join check, while it returns -1 at once: with
 * 0x508000 bit 1 set, or with neither start input (0x500700 bits 4 and
 * 5) both pressed and allowed by its player's task (bit 3 of the word at
 * 0x50083c / 0x500840). Returns 1 when that is the path. */
static int service_short_path(fr_ctx *x, int count)
{
    uint32_t input = 0u;

    if (count) {
        FR_G(x, 0) = UINT32_MAX;
        fr_n(x, 4u);
    }
    if (fr_bit(x, 1u, fr_ld(x, UINT32_C(0x00508000)))) {
        return 1;
    }
    input = fr_ld(x, UINT32_C(0x00500700));
    if (count) {
        fr_n(x, 2u);
    }
    if (fr_bit(x, 4u, input)) {
        if (count) {
            fr_n(x, 3u);
        }
        if (!fr_bit(x, 3u, fr_ld(x, fr_ld(x, UINT32_C(0x0050083c))))) {
            return 0;
        }
    }
    if (count) {
        fr_n(x, 1u);
    }
    if (fr_bit(x, 5u, input)) {
        if (count) {
            fr_n(x, 3u);
        }
        if (!fr_bit(x, 3u, fr_ld(x, fr_ld(x, UINT32_C(0x00500840))))) {
            return 0;
        }
    }
    return 1;
}

static void service_check_1344(fr_ctx *x)
{
    if (!service_short_path(x, 1)) {
        fr_unsupported(x);
    }
}

/* The observed post-win mode_control path. The selector-9 handler
 * is entered with phase 0 and also performs the short join check. */
int fr_stage_two_dispatch_supported(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    vf2_i960_cpu scratch;
    fr_ctx x = {m, cpu, VF2_OK};
    uint32_t flags = 0u;
    const uint32_t flag_mask = (1u << 1u) | (1u << 5u) | (1u << 17u) |
                               (1u << 21u) | (1u << 23u);

    if (cpu->local_frame_depth > VF2_I960_MAX_LOCAL_FRAMES - 4u ||
        fr_ldob(&x, UINT32_C(0x0050002a)) != 9u ||
        fr_ldob(&x, RD_PHASE) != 0u ||
        fr_ldob(&x, UINT32_C(0x00500031)) != 17u ||
        fr_ldob(&x, UINT32_C(0x00500054)) != 2u) {
        return 0;
    }
    flags = fr_ld(&x, RD_FLAGS);
    if (fr_ldob(&x, UINT32_C(0x00500067)) > 11u ||
        fr_ldob(&x, UINT32_C(0x0050004c)) != 0u ||
        fr_ldob(&x, UINT32_C(0x0050004e)) != 0u ||
        (flags & flag_mask) != ((1u << 1u) | (1u << 5u)) ||
        (fr_ld(&x, UINT32_C(0x00508000)) & (1u << 5u)) != 0u ||
        (fr_ld(&x, UINT32_C(0x00500700)) & UINT32_C(0x00171730)) ==
            UINT32_C(0x00171730) ||
        fr_ld(&x, UINT32_C(0x0000a71c)) != UINT32_C(0x0000d380) ||
        fr_ld(&x, UINT32_C(0x0000cfbc)) != UINT32_C(0x0000d4ac) ||
        x.status != VF2_OK) {
        return 0;
    }

    /* The read-only join check exercises the branch helpers' CC writes. */
    scratch = *cpu;
    x.cpu = &scratch;
    return service_short_path(&x, 0) && x.status == VF2_OK;
}

vf2_status fr_stage_two_dispatch_prefix(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};

    if (cpu->ip != UINT32_C(0x0000a6c0) || cpu->local_frame_depth == 0u ||
        !fr_stage_two_dispatch_supported(m, cpu)) {
        return VF2_ERROR_UNSUPPORTED;
    }

    /* mode_control: mirror selector 9 and enter its handler. */
    cpu->registers[15] = fr_ld(&x, UINT32_C(0x00508000));
    (void)fr_bit(&x, 5u, cpu->registers[15]);
    cpu->registers[3] = 9u;
    cpu->registers[4] = 1u << 9u;
    cpu->registers[5] = UINT32_C(0x0000d380);
    fr_stob(&x, UINT32_C(0x0050002b), 9u);
    fr_st(&x, UINT32_C(0x0050002c), 1u << 9u);
    if (x.status != VF2_OK) {
        return x.status;
    }
    fr_n(&x, 8u);
    x.status = vf2_i960_cpu_enter_procedure(cpu, UINT32_C(0x0000d380),
                                              UINT32_C(0x0000a6f4));

    /* ROUND_MASK_INT shares selector 9's input debounce and join check.
     * Save the real return PCs; the frames stay live at the next block. */
    fr_stob(&x, UINT32_C(0x0050406a), 0u);
    fr_n(&x, 2u);
    cpu->ip = UINT32_C(0x0000d390);
    fr_call(&x, UINT32_C(0x000313d8), input_hold_313d8);
    cpu->registers[14] = 0u; /* Own side from the final mode check. */
    cpu->registers[15] = fr_ld(&x, RD_FLAGS);
    FR_G(&x, 0) = 2u;
    fr_n(&x, 17u);
    cpu->ip = UINT32_C(0x0000d404);
    fr_call(&x, UINT32_C(0x00001344), service_check_1344);
    fr_cmpi(&x, 0u, FR_G(&x, 0));

    cpu->registers[15] = 0u;
    cpu->registers[3] = 0u;
    cpu->registers[4] = 1u;
    cpu->registers[5] = UINT32_C(0x0000d4ac);
    fr_stob(&x, UINT32_C(0x00500031), 0u);
    fr_st(&x, UINT32_C(0x00500034), 1u);
    if (x.status != VF2_OK) {
        return x.status;
    }
    fr_n(&x, 8u);
    return vf2_i960_cpu_enter_procedure(cpu, UINT32_C(0x0000d4ac),
                                        UINT32_C(0x0000d4a8));
}

/* Read-only walk of the 0xd380 head: 1 when it reaches 0x1344. */
static int head_reaches_1344(fr_ctx *x)
{
    const uint32_t previous = fr_ldob(x, UINT32_C(0x00500031));
    const uint32_t flags = fr_ld(x, RD_FLAGS);

    if (previous >= 13u && (flags & 2u) != 0u) {
        const uint32_t round = fr_ldob(x, UINT32_C(0x00500067));
        const uint32_t mode = fr_ldob(x, UINT32_C(0x0050004c));
        const uint32_t side = fr_ldob(x, UINT32_C(0x0050004e));

        if (round > 11u || (mode == 0u && side == 1u) ||
            (mode == 1u && side == 0u)) {
            return 0;
        }
    }
    return (flags & (UINT32_C(1) << 5u)) != 0u &&
           (flags & (UINT32_C(1) << 17u)) == 0u;
}

/* 0xd380 (selector 9) with phases 2 to 15. */
static void selector9_d380(fr_ctx *x)
{
    uint32_t previous = 0u;
    uint32_t flags = 0u;
    uint32_t phase = 0u;

    fr_stob(x, UINT32_C(0x0050406a), 0u);
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x000313d8), input_hold_313d8);
    previous = fr_ldob(x, UINT32_C(0x00500031));
    fr_n(x, 2u);
    fr_cmpo(x, 13u, previous);
    if (previous >= 13u) {
        uint32_t round = 0u;
        uint32_t mode = 0u;
        uint32_t side = 0u;

        fr_n(x, 2u);
        if (!fr_bit(x, 1u, fr_ld(x, RD_FLAGS))) {
            goto check_service;
        }
        round = fr_ldob(x, UINT32_C(0x00500067));
        fr_n(x, 2u);
        fr_cmpo(x, 11u, round);
        if (round > 11u) {
            goto dispatch;
        }
        mode = fr_ldob(x, UINT32_C(0x0050004c));
        fr_n(x, 2u);
        fr_cmpo(x, 0u, mode);
        if (mode == 0u) {
            side = fr_ldob(x, UINT32_C(0x0050004e));
            fr_n(x, 2u);
            fr_cmpo(x, 1u, side);
            if (side == 1u) {
                goto dispatch;
            }
        }
        mode = fr_ldob(x, UINT32_C(0x0050004c));
        fr_n(x, 2u);
        fr_cmpo(x, 1u, mode);
        if (mode == 1u) {
            side = fr_ldob(x, UINT32_C(0x0050004e));
            fr_n(x, 2u);
            fr_cmpo(x, 0u, side);
            if (side == 0u) {
                goto dispatch;
            }
        }
    }
check_service:
    flags = fr_ld(x, RD_FLAGS);
    fr_n(x, 2u);
    if (!fr_bit(x, 5u, flags)) {
        goto dispatch;
    }
    fr_n(x, 2u);
    if (fr_bit(x, 17u, fr_ld(x, RD_FLAGS))) {
        goto dispatch;
    }
    FR_G(x, 0) = 2u;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00001344), service_check_1344);
    fr_n(x, 1u);
    fr_cmpi(x, 0u, FR_G(x, 0));
    if (FR_G(x, 0) == 0u) {
        fr_unsupported(x);
        return;
    }
dispatch:
    phase = fr_ldob(x, RD_PHASE);
    fr_stob(x, UINT32_C(0x00500031), phase);
    fr_st(x, UINT32_C(0x00500034), UINT32_C(1) << (phase & 31u));
    fr_n(x, 6u);
    if (phase == 1u) {
        fr_call(x, RD_STAGE_WAIT, stage_wait_d844);
    } else if (phase == 2u) {
        fr_call(x, RD_ROUND_SETUP, round_setup_d94c);
    } else if (phase == 3u) {
        fr_call(x, RD_PHASE_STEP, phase_step_db80);
    } else if (phase == 4u) {
        fr_call(x, RD_ROUND_START, round_start_db98);
    } else if (phase == 5u) {
        fr_call(x, RD_WAIT_RELOAD, wait_reload_de64);
    } else if (phase == 6u) {
        fr_call(x, RD_FIGHT_READY, fight_ready_deb0);
    } else if (phase == 7u) {
        fr_call(x, RD_WAIT, wait_df38);
    } else if (phase == 8u) {
        fr_call(x, RD_FIGHT_START, fight_start_df60);
    } else if (phase == 9u) {
        fr_call(x, RD_FIGHT, fight_e474);
    } else if (phase == 10u) {
        fr_call(x, RD_TEXT_CLEAR, text_clear_e544);
    } else if (phase == 11u) {
        fr_call(x, RD_STEP_E590, phase_step_e590);
    } else if (phase == 12u) {
        fr_call(x, RD_RESULT, round_result_e5a8);
    } else if (phase == 13u) {
        fr_call(x, RD_RESULT_WAIT, result_wait_eb44);
    } else if (phase == 14u) {
        fr_call(x, RD_ROUND_CLOSE, round_close_edf4);
    } else if (phase == 15u) {
        fr_call(x, RD_REPLAY_WAIT, replay_wait_f0f4);
    } else if (phase == 16u) {
        fr_call(x, RD_NEXT_ROUND, next_round_f61c);
    } else if (phase == 17u) {
        fr_call(x, RD_NEXT_ROUND_WAIT, next_round_wait_f85c);
    } else {
        fr_unsupported(x);
    }
}

static int halves_list_ok(fr_ctx *x, uint32_t list)
{
    uint32_t i = 0u;

    for (i = 0u; i < RD_LIST_LIMIT; ++i) {
        const uint32_t source = fr_ld(x, list + 8u * i);

        if (source == 0u) {
            return x->status == VF2_OK;
        }
        if (fr_ld(x, source) >= RD_COUNT_LIMIT) {
            return 0;
        }
    }
    return 0;
}

static int words_list_ok(fr_ctx *x, uint32_t list)
{
    uint32_t i = 0u;

    for (i = 0u; i < RD_LIST_LIMIT; ++i) {
        uint32_t count = 0u;

        if (fr_ld(x, list) == 0u) {
            return x->status == VF2_OK;
        }
        count = fr_ld(x, list + 4u);
        if (count >= RD_COUNT_LIMIT) {
            return 0;
        }
        list += 8u + 4u * (count / 2u);
    }
    return 0;
}

static int match_won_supported(fr_ctx *x)
{
    const uint32_t own = fr_ldob(x, UINT32_C(0x0050004c));
    const uint32_t winner = fr_ldob(x, UINT32_C(0x0050004e));
    const uint32_t stage = fr_ldob(x, UINT32_C(0x00500054));

    return x->status == VF2_OK && own <= 1u && winner == own &&
           stage >= 1u && stage <= 10u;
}

/* With the end-of-match flag set the wait itself is recovered. Only
 * inspect paths that actually reach the match-end arm of 0xf208.
 * Phase 16 reloads the countdown before entering the wait. */
static int match_end_wait_supported(fr_ctx *x, uint32_t phase)
{
    if (phase == 16u && fr_ldob(x, UINT32_C(0x00500065)) == 2u) {
        return match_won_supported(x); /* direct branch to 0xf208 */
    }
    if ((fr_ld(x, UINT32_C(0x00508000)) & 4u) == 0u &&
        fr_ldob(x, UINT32_C(0x00500054)) != 11u) {
        const uint32_t input = fr_ld(x, UINT32_C(0x00500704));
        const uint32_t own = fr_ldob(x, UINT32_C(0x0050004c));

        if ((own != 1u && (input & (1u << 4u)) != 0u) ||
            (own != 0u && (input & (1u << 5u)) != 0u)) {
            return match_won_supported(x);
        }
    }
    if (phase == 17u && (int32_t)fr_ld(x, UINT32_C(0x00500024)) <= 0) {
        const uint32_t left = fr_ld(x, UINT32_C(0x00500804));
        const uint32_t right = fr_ld(x, UINT32_C(0x00500808));
        const uint32_t pending_left = fr_ldos(x, left + 0x770u);
        const uint32_t pending_right = fr_ldos(x, right + 0x770u);

        if ((pending_left | pending_right) == 0u) {
            return match_won_supported(x);
        }
    }
    return x->status == VF2_OK;
}

/* Called before any final-cluster mutation, as that block includes
 * the selector-9 dispatcher and would otherwise partially commit on
 * a known unsupported end-of-match branch. */
vf2_status fr_round_match_end_preflight(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    const uint32_t phase = fr_ldob(&x, RD_PHASE);

    if (x.status != VF2_OK || (phase != 16u && phase != 17u)) {
        return x.status;
    }
    if ((fr_ld(&x, RD_FLAGS) & 2u) != 0u &&
        (fr_ld(&x, UINT32_C(0x00508000)) & (1u << 5u)) == 0u &&
        !match_end_wait_supported(&x, phase)) {
        return x.status == VF2_OK ? VF2_ERROR_UNSUPPORTED : x.status;
    }
    return x.status;
}

int fr_round_dispatch_supported(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    /* The walk sets condition codes; keep them off the real cpu. */
    vf2_i960_cpu scratch = *cpu;
    fr_ctx x;
    uint32_t record = 0u;
    uint32_t rows = 0u;
    uint32_t phase = 0u;

    x.m = m;
    x.cpu = &scratch;
    x.status = VF2_OK;
    phase = fr_ldob(&x, RD_PHASE);
    if (phase == 1u) {
        const uint32_t base = fr_ld(&x, UINT32_C(0x0050016c));
        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 4u) != RD_STAGE_WAIT ||
            fr_ldob(&x, UINT32_C(0x00500054)) != 2u ||
            (fr_ldob(&x, base + 0x3351u) & (1u << 6u)) != 0u ||
            (fr_ld(&x, RD_FLAGS) & (1u << 23u)) != 0u) {
            return 0;
        }
    } else if (phase == 3u) {
        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 12u) != RD_PHASE_STEP) {
            return 0;
        }
    } else if (phase >= 5u && phase <= 7u) {
        static const uint32_t routines[3] = {
            RD_WAIT_RELOAD, RD_FIGHT_READY, RD_WAIT
        };

        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 4u * phase) !=
            routines[phase - 5u]) {
            return 0;
        }
    } else if (phase >= 9u && phase <= 12u) {
        static const uint32_t later[4] = {
            RD_FIGHT, RD_TEXT_CLEAR, RD_STEP_E590, RD_RESULT
        };

        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 4u * phase) !=
            later[phase - 9u]) {
            return 0;
        }
    } else if (phase == 15u) {
        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 60u) != RD_REPLAY_WAIT) {
            return 0;
        }
    } else if (phase == 16u || phase == 17u) {
        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 4u * phase) !=
                (phase == 16u ? RD_NEXT_ROUND : RD_NEXT_ROUND_WAIT) ||
            ((fr_ld(&x, RD_FLAGS) & 2u) != 0u &&
             !match_end_wait_supported(&x, phase))) {
            return 0;
        }
    } else if (phase == 14u) {
        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 56u) != RD_ROUND_CLOSE) {
            return 0;
        }
    } else if (phase == 13u) {
        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 52u) != RD_RESULT_WAIT ||
            ((int32_t)fr_ld(&x, UINT32_C(0x00500024)) <= 0 &&
             fr_ldob(&x, UINT32_C(0x0050004d)) == 2u &&
             fr_ldob(&x, UINT32_C(0x0050004f)) ==
                 fr_ldob(&x, UINT32_C(0x00500051)) &&
             fr_ldob(&x, UINT32_C(0x00500052)) <=
                 fr_ldob(&x, UINT32_C(0x0050004f)))) {
            return 0;
        }
    } else if (phase == 8u) {
        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 32u) != RD_FIGHT_START ||
            (!(fr_ld(&x, UINT32_C(0x00508000)) & (UINT32_C(1) << 9u)) &&
             (fr_ld(&x, UINT32_C(0x00500700)) & UINT32_C(0x00070700)) ==
                 UINT32_C(0x00070700))) {
            return 0;
        }
    } else if (phase == 4u) {
        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 16u) != RD_ROUND_START) {
            return 0;
        }
    } else if (phase != 2u ||
               fr_ld(&x, UINT32_C(0x0000cfbc) + 8u) != RD_ROUND_SETUP) {
        return 0;
    }
    if (head_reaches_1344(&x) && !service_short_path(&x, 0)) {
        return 0;
    }
    if (phase != 2u) {
        return x.status == VF2_OK;
    }
    record = fr_ldob(&x, RD_STAGE) << 5u;
    if ((fr_ld(&x, RD_STAGE_TABLE + record) != RD_STAGE_HOOK_NONE &&
         fr_ld(&x, RD_STAGE_TABLE + record) != RD_STAGE_HOOK_SCROLL) ||
        !halves_list_ok(&x, fr_ld(&x, RD_STAGE_TABLE + 8u + record)) ||
        !words_list_ok(&x, fr_ld(&x, RD_STAGE_TABLE + 12u + record))) {
        return 0;
    }
    rows = fr_ldos(&x, fr_ld(&x, RD_STAGE_TABLE + 16u + record));
    return x.status == VF2_OK && rows >= 1u && rows <= 64u;
}

vf2_status fr_round_dispatch_a6c0(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x;

    x.m = m;
    x.cpu = cpu;
    x.status = VF2_OK;
    /* 0xa6c0: ld, bbs, ldob, stob, shlo, st, ld; then the callx. */
    fr_n(&x, 7u);
    fr_call(&x, UINT32_C(0x0000d380), selector9_d380);
    if (x.status != VF2_OK) {
        return x.status;
    }
    fr_n(&x, 1u);
    return vf2_i960_cpu_return_procedure(cpu, m);
}
