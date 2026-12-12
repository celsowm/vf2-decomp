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

/* 0xd380 (selector 9) with phase 2. */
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
    fr_st(x, UINT32_C(0x00500034), phase << 1u);
    fr_n(x, 6u);
    fr_call(x, RD_ROUND_SETUP, round_setup_d94c);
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

    x.m = m;
    x.cpu = &scratch;
    x.status = VF2_OK;
    if (fr_ldob(&x, RD_PHASE) != 2u ||
        fr_ld(&x, UINT32_C(0x0000cfbc) + 8u) != RD_ROUND_SETUP) {
        return 0;
    }
    if (head_reaches_1344(&x) && !service_short_path(&x, 0)) {
        return 0;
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
