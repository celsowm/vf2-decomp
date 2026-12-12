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
#define RD_ROUND_SETUP UINT32_C(0x0000d94c)
#define RD_PHASE_STEP UINT32_C(0x0000db80)
#define RD_ROUND_START UINT32_C(0x0000db98)
#define RD_WAIT_RELOAD UINT32_C(0x0000de64)
#define RD_WAIT UINT32_C(0x0000df38)
#define RD_FIGHT_START UINT32_C(0x0000df60)
#define RD_FIGHT UINT32_C(0x0000e474)
#define RD_TEXT_CLEAR UINT32_C(0x0000e544)
#define RD_STEP_E590 UINT32_C(0x0000e590)
#define RD_FIGHT_READY UINT32_C(0x0000deb0)
#define RD_STRIP UINT32_C(0x00579000)
#define RD_STRIP_STRIDE UINT32_C(1152)
/* A copy list longer than this is not a stage list. */
#define RD_LIST_LIMIT 4096u
#define RD_COUNT_LIMIT 0x00100000u

/* 0x43888: queue the sound command g0 in the 16-entry ring at 0x504020,
 * bracketed by the 0xe80004 handshake. While the game selector bit 2 or
 * 3 is set, a pending flag at 0x50016c->0x3351 bit 0 drops the command;
 * with 0x500068 bit 20 set, 0x9e.... commands are moved down by 0x20000. */
static void sound_queue_43888(fr_ctx *x)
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
    fr_call(x, fr_ld(x, RD_STAGE_TABLE +
                            (fr_ldob(x, UINT32_C(0x00503058)) << 5u)),
            stage_hook_none);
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
        fr_call(x, UINT32_C(0x00043888), sound_queue_43888);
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
    fr_call(x, UINT32_C(0x00043888), sound_queue_43888);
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

/* 0xdb98 (phase 4): with the round counter 0x500055 at 1 (the first
 * round, so the fighter re-placement before 0xdd0c is skipped) start the
 * fight: release the 0x500860 task, clear the stage scroll state, step the
 * phase, set the 64-frame counter, refresh the 0x500834 task, clear the
 * 0x535000 block, queue the round-start sounds and voices, then take the
 * 0xf0d8 counter step. fr_round_dispatch_supported checks the branches
 * this translation leaves out (0x500055 != 1, the 0x219d8 call). */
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
        fr_unsupported(x);
        return;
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
        fr_unsupported(x);
        return;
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
    fr_call(x, UINT32_C(0x00043888), sound_queue_43888);
    FR_G(x, 0) = UINT32_C(0x00bb7b00);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00043888), sound_queue_43888);
    fr_n(x, 2u);
    if (fr_bit(x, 4u, fr_ld(x, RD_FLAGS))) {
        FR_G(x, 0) = UINT32_C(0x00ad220c);
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x00043888), sound_queue_43888);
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
static void camera_point_reset_1f24c(fr_ctx *x)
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
        fr_call(x, UINT32_C(0x0001f24c), camera_point_reset_1f24c);
        FR_G(x, 7) = fr_ld(x, UINT32_C(0x00500808));
        FR_G(x, 5) = camera + 0x1e4u;
        fr_n(x, 2u);
        fr_call(x, UINT32_C(0x0001f24c), camera_point_reset_1f24c);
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
                fr_call(x, UINT32_C(0x00043888), sound_queue_43888);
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
static void fill_text_8ef0(fr_ctx *x)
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
    fr_call(x, UINT32_C(0x00008ef0), fill_text_8ef0);
    FR_G(x, 9) = UINT32_C(0x010003e4);
    FR_G(x, 0) = 3u;
    FR_G(x, 1) = 1u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008ef0), fill_text_8ef0);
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

/* 0xd380 (selector 9) with phases 2 to 11. */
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
    if (phase == 2u) {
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
    if (phase == 3u) {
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
    } else if (phase >= 9u && phase <= 11u) {
        static const uint32_t later[3] = {
            RD_FIGHT, RD_TEXT_CLEAR, RD_STEP_E590
        };

        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 4u * phase) !=
            later[phase - 9u]) {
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
        if (fr_ld(&x, UINT32_C(0x0000cfbc) + 16u) != RD_ROUND_START ||
            fr_ldob(&x, UINT32_C(0x00500055)) != 1u ||
            fr_ldob(&x, fr_ld(&x, UINT32_C(0x00500814)) + 0x40u) != 16u) {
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
    if (fr_ld(&x, RD_STAGE_TABLE + record) != RD_STAGE_HOOK_NONE ||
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
