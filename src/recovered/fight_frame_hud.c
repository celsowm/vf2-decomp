/* The fight HUD drawn by the game-display task 0x2b1f8 while its task word
 * has bit 30 clear: the two life bars (0x2c5f0), the round timer
 * (0x2cae0), the round-win markers (0x2c770) and the credit and
 * "press start" text of the two sides (0x2b27c), with the text and glyph
 * routines they share.
 *
 * Text goes to the character layer at 0x01000000, 64 halfword cells to a
 * row (row stride 0x80 bytes). Glyph halfwords from the font tables get
 * 0x8000 added, the attribute the layer uses for the HUD palette.
 *
 * The operator settings live at [0x50016c] + 0x3320..0x338d: bit 0 of
 * 0x3320 is free play, bit 1 shared coin slots; 0x3324 picks the coin
 * mode and 0x3325..0x3328 hold the custom coin ratios. */
#include "fight_frame_internal.h"

#define SETTINGS_POINTER UINT32_C(0x0050016c)
#define FRAME_COUNTER UINT32_C(0x00500020)
#define TIMER UINT32_C(0x00500028)
#define RUN_PHASE UINT32_C(0x00500031)
#define HUD_MODE UINT32_C(0x0050004c)
#define WINS_P1 UINT32_C(0x0050004f)
#define WINS_P2 UINT32_C(0x00500051)
#define WIN_STYLE UINT32_C(0x0050004d)
#define RUNTIME_FLAGS UINT32_C(0x00500068)
#define START_FLAGS UINT32_C(0x00500088)
#define MAX_HEALTH UINT32_C(0x005000a0)
#define CREDITS UINT32_C(0x005000a2)
#define BLINK_FLAGS UINT32_C(0x00500718)
#define MARKER_COLOURS UINT32_C(0x00503036)

/* Glyph tables: two halfwords (top, bottom) per character. */
#define CHAR_GLYPHS UINT32_C(0x02a69f02)
#define DIGIT_GLYPHS UINT32_C(0x02a69fc2)
#define GLYPH_ATTRIBUTE UINT32_C(0x8000)
#define ROW_BYTES UINT32_C(0x80)

/* Strings in the ROM's text table, terminated by a zero byte. */
#define TEXT_CREDIT UINT32_C(0x0201e0c6)
#define TEXT_CREDIT_SUFFIX UINT32_C(0x0201e0cf)
#define TEXT_CREDITS_SUFFIX UINT32_C(0x0201e0d3)
#define TEXT_SLASH_GAP UINT32_C(0x0201e0d8)
#define TEXT_FREE_PLAY UINT32_C(0x0201e0ab)
#define TEXT_INSERT_COIN UINT32_C(0x0201e0bd)
#define TEXT_START_A UINT32_C(0x0201e0e3)
#define TEXT_START_B UINT32_C(0x0201e0f2)
#define TEXT_COIN UINT32_C(0x0201e09c)
#define TEXT_COINS UINT32_C(0x0201e0a3)
#define TEXT_PLUS UINT32_C(0x000317fc)
#define SLASH UINT32_C(47)

#define G(n) FR_G(x, n)

static uint32_t settings(fr_ctx *x)
{
    return fr_ld(x, SETTINGS_POINTER);
}

/* divo/remo: the reference stepper refuses a zero divisor. */
static uint32_t divo(fr_ctx *x, uint32_t dividend, uint32_t divisor)
{
    if (divisor == 0u) {
        fr_unsupported(x);
        return 0u;
    }
    return dividend / divisor;
}

static uint32_t remo(fr_ctx *x, uint32_t dividend, uint32_t divisor)
{
    if (divisor == 0u) {
        fr_unsupported(x);
        return 0u;
    }
    return dividend % divisor;
}

/* cmpdeco 1, v, v: compares 1 with v, stores v - 1; bl loops while
 * 1 < v. Returns whether the loop goes round again. */
static int cmpdeco(fr_ctx *x, uint32_t *value)
{
    const uint32_t old = *value;

    fr_cmpo(x, 1u, old);
    *value = old - 1u;
    return 1u < old;
}

static void push(fr_ctx *x, uint32_t value)
{
    x->cpu->registers[1] += 4u;
    fr_st(x, x->cpu->registers[1] - 4u, value);
}

static uint32_t pop(fr_ctx *x)
{
    const uint32_t value = fr_ld(x, x->cpu->registers[1] - 4u);

    x->cpu->registers[1] -= 4u;
    return value;
}

/* Writes one two-cell glyph (top row, then the row below) at g9 and
 * advances g9 by one cell. */
static void put_glyph(fr_ctx *x, uint32_t table, uint32_t index)
{
    fr_stos(x, G(9), fr_ldos(x, table + index * 4u) + GLYPH_ATTRIBUTE);
    fr_stos(x, G(9) + ROW_BYTES,
            fr_ldos(x, table + index * 4u + 2u) + GLYPH_ATTRIBUTE);
    G(9) += 2u;
}

/* 0x8918: draw the zero-terminated string at g0 at g9. */
void fr_put_string_8918(fr_ctx *x)
{
    uint32_t c = 0u;

    fr_n(x, 1u);
    for (;;) {
        c = fr_ldob(x, G(0));
        fr_cmpo(x, 0u, c);
        fr_n(x, 2u);
        if (c == 0u || x->status != VF2_OK) {
            return;
        }
        G(0) += 1u;
        put_glyph(x, CHAR_GLYPHS, c);
        fr_n(x, 9u);
    }
}

/* 0x84c8: draw g0 in decimal at g9, without leading zeros. */
void fr_put_number_84c8(fr_ctx *x)
{
    uint32_t value = G(0);
    uint32_t power = UINT32_C(1000000000);
    int started = 0;

    fr_cmpo(x, 0u, value);
    fr_n(x, 2u);
    if (value == 0u) {
        /* 0x8524 */
        put_glyph(x, DIGIT_GLYPHS, 0u);
        fr_n(x, 7u);
        return;
    }
    fr_n(x, 3u);
    do {
        const uint32_t digit = value / power;

        fr_n(x, 2u);
        if (!started) {
            fr_cmpo(x, 0u, digit);
            fr_n(x, 1u);
            if (digit != 0u) {
                started = 1;
                fr_n(x, 1u);
            }
        } else {
            fr_cmpo(x, 1u, 1u);
        }
        if (started) {
            put_glyph(x, DIGIT_GLYPHS, digit);
            fr_n(x, 7u);
        }
        value %= power;
        power /= 10u;
        fr_cmpo(x, 0u, power);
        fr_n(x, 3u);
    } while (power != 0u);
}

/* 0x8954: one character glyph g0 at g9. */
void fr_put_char_8954(fr_ctx *x)
{
    put_glyph(x, CHAR_GLYPHS, G(0));
    fr_n(x, 8u);
}

/* 0x8980: one digit glyph g0 at g9. */
void fr_put_digit_8980(fr_ctx *x)
{
    put_glyph(x, DIGIT_GLYPHS, G(0));
    fr_n(x, 8u);
}

/* 0x8f1c: copy the tile block at g0 to g9. Header: base (i16, added to
 * each entry), format (i16: zero for byte entries, else halfwords), rows
 * and width (u32 each). g9 ends past the first row. */
void fr_put_block_8f1c(fr_ctx *x)
{
    uint32_t rows = 0u;
    uint32_t width = 0u;

    push(x, G(9));
    G(4) = fr_ldis(x, G(0));
    G(0) += 2u;
    G(7) = fr_ldis(x, G(0));
    G(0) += 2u;
    G(3) = fr_ld(x, G(0));
    G(0) += 4u;
    G(2) = fr_ld(x, G(0));
    G(0) += 4u;
    fr_cmpi(x, G(7), 0u);
    fr_n(x, 13u);
    rows = G(3);
    width = G(2);
    do {
        uint32_t count = width;

        fr_n(x, 1u);
        do {
            if (G(7) == 0u) {
                G(6) = fr_ldib(x, G(0));
                G(0) += 1u;
            } else {
                G(6) = fr_ldis(x, G(0));
                G(0) += 2u;
            }
            G(6) += G(4);
            fr_stos(x, G(9), G(6));
            G(9) += 2u;
            fr_n(x, 7u);
        } while (cmpdeco(x, &count) && x->status == VF2_OK);
        G(5) = count;
        G(9) -= 2u * width;
        G(9) += ROW_BYTES;
        fr_n(x, 6u);
    } while (cmpdeco(x, &rows) && x->status == VF2_OK);
    G(3) = rows;
    if (G(7) == 0u) {
        fr_n(x, 1u);
    }
    G(9) = pop(x);
    G(2) <<= 1u;
    G(9) += G(2);
    fr_n(x, 4u);
}

/* 0x8fe0: copy frame g5, cell g4 of the glyph sheet at g0 to g9. Header:
 * base (i16, added to each entry), marker (i16), width, height and
 * cells per row (u32 each); entries are halfwords. g9 is left where it
 * started. */
void fr_put_glyph_8fe0(fr_ctx *x)
{
    uint32_t marker = 0u;
    uint32_t stride = 0u;
    uint32_t rows = 0u;

    G(6) = fr_ldis(x, G(0));
    G(0) += 2u;
    marker = fr_ldis(x, G(0));
    G(0) += 2u;
    G(1) = fr_ld(x, G(0));
    G(0) += 4u;
    G(2) = fr_ld(x, G(0));
    G(0) += 4u;
    G(3) = fr_ld(x, G(0));
    G(0) += 4u;
    fr_cmpi(x, marker, 0u);
    fr_n(x, marker == 0u ? 14u : 13u);

    stride = (G(1) * G(3)) << 1u;
    G(0) += ((G(1) * G(2) * G(3) * G(5)) + G(1) * G(4)) << 1u;
    rows = G(2);
    fr_n(x, 10u);
    do {
        uint32_t count = G(1);

        fr_n(x, 1u);
        do {
            fr_stos(x, G(9), fr_ldis(x, G(0)) + G(6));
            G(0) += 2u;
            G(9) += 2u;
            fr_n(x, 7u);
        } while (cmpdeco(x, &count) && x->status == VF2_OK);
        G(9) -= 2u * G(1);
        G(9) += ROW_BYTES;
        G(0) -= 2u * G(1);
        G(0) += stride;
        fr_n(x, 9u);
    } while (cmpdeco(x, &rows) && x->status == VF2_OK);
    G(9) -= G(2) * ROW_BYTES;
    fr_n(x, 2u);
}

/* 0x281c: coin mode, in the ROM's order: 3 when mode 25 is picked
 * without shared slots, 2 for free play, 1 when the two slots differ (the
 * two custom ratios, or the mode's byte in the table at 0x28b8), else 0.
 * cc is equal for 0, greater otherwise. */
void fr_coin_mode_281c(fr_ctx *x)
{
    const uint32_t p = settings(x);
    uint32_t mode = 0u;

    (void)settings(x);
    mode = fr_ldob(x, p + 0x3324u);
    fr_cmpo(x, 25u, mode);
    fr_n(x, 4u);
    if (mode == 25u) {
        fr_n(x, 2u);
        if (!fr_bit(x, 1u, fr_ld(x, p + 0x3320u))) {
            G(0) = 3u;
            fr_cmpo(x, 1u, 0u);
            fr_n(x, 1u + 1u);
            return;
        }
    }
    (void)settings(x);
    fr_n(x, 3u);
    if (fr_bit(x, 0u, fr_ld(x, p + 0x3320u))) {
        G(0) = 2u;
        fr_cmpo(x, 1u, 0u);
        fr_n(x, 2u + 1u);
        return;
    }
    fr_n(x, 2u);
    if (fr_bit(x, 1u, fr_ld(x, p + 0x3320u))) {
        const uint32_t a = fr_ldob(x, p + 0x3327u);
        const uint32_t b = fr_ldob(x, p + 0x3328u);

        fr_cmpo(x, a, b);
        fr_n(x, 3u);
        if (a != b) {
            G(0) = 1u;
            fr_cmpo(x, 1u, 0u);
            fr_n(x, 2u + 1u);
            return;
        }
        fr_n(x, 1u);
    } else {
        const uint32_t m = fr_ldob(x, p + 0x3324u);

        G(0) = fr_ldob(x, UINT32_C(0x000028b8) + m);
        fr_cmpo(x, 0u, G(0));
        fr_n(x, 3u);
        if (G(0) != 0u) {
            G(0) = 1u;
            fr_cmpo(x, 1u, 0u);
            fr_n(x, 2u + 1u);
            return;
        }
    }
    G(0) = 0u;
    fr_cmpo(x, 0u, 0u);
    fr_n(x, 3u);
}

/* 0x26ec: coin ratio word for slot g0 (0 or 1): bytes coins, credits,
 * 0 packed as 0x00ccnn01-style with 0x010101 added; zero in mode 3. */
void fr_coin_ratio_26ec(fr_ctx *x)
{
    const uint32_t slot = G(0);
    uint32_t p = 0u;
    uint32_t flags = 0u;

    push(x, G(9));
    G(9) = settings(x);
    p = G(9);
    flags = fr_ld(x, p + 0x3320u);
    fr_n(x, 6u);
    if (fr_bit(x, 1u, flags)) {
        uint32_t a = fr_ldob(x, p + 0x3325u);
        uint32_t b = fr_ldob(x, p + 0x3326u);
        uint32_t c = fr_ldob(x, p + 0x3327u);

        fr_cmpo(x, 0u, slot);
        fr_n(x, 4u);
        if (slot != 0u) {
            c = fr_ldob(x, p + 0x3328u);
            fr_n(x, 1u);
        }
        G(0) = c | (a << 16u) | (b << 8u);
        fr_n(x, 5u);
    } else {
        const uint32_t mode = fr_ldob(x, p + 0x3324u);
        uint32_t entry = 0u;

        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x0000281c), fr_coin_mode_281c);
        if (x->status != VF2_OK) {
            return;
        }
        fr_cmpo(x, 3u, G(0));
        fr_n(x, 1u);
        if (G(0) == 3u) {
            G(0) = 0u;
            fr_n(x, 2u);
            G(9) = pop(x);
            fr_n(x, 2u);
            return;
        }
        fr_cmpo(x, 2u, G(0));
        fr_n(x, 1u);
        if (G(0) == 2u) {
            entry = fr_ldob(x, UINT32_C(0x000027ac) + mode * 2u);
            fr_n(x, 2u);
        } else {
            entry = fr_ldob(x, UINT32_C(0x000027ac) + mode * 2u);
            fr_cmpo(x, 0u, slot);
            fr_n(x, 2u);
            if (slot != 0u) {
                entry = fr_ldob(x, UINT32_C(0x000027ad) + mode * 2u);
                fr_n(x, 1u);
            }
        }
        G(0) = fr_ld(x, UINT32_C(0x000027e0) + entry * 4u);
        fr_n(x, 2u);
    }
    G(0) += UINT32_C(0x00010101);
    G(9) = pop(x);
    fr_n(x, 4u);
}

/* Byte 2 of a coin ratio word: the coins that slot takes per credit. */
static uint32_t ratio_coins(uint32_t word)
{
    return (word << 8u) >> 24u;
}

/* 0x2584: coins inserted towards the next credit per slot, g0 and g1. */
void fr_coin_progress_2584(fr_ctx *x)
{
    uint32_t r4 = 0u;
    uint32_t r5 = 0u;
    uint32_t r6 = 0u;
    uint32_t r7 = 0u;
    uint32_t r8 = 0u;
    uint32_t r9 = 0u;
    uint32_t p = 0u;

    G(0) = 0u;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x000026ec), fr_coin_ratio_26ec);
    r4 = ratio_coins(G(0));
    G(0) = 1u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x000026ec), fr_coin_ratio_26ec);
    r5 = ratio_coins(G(0));
    p = settings(x);
    r6 = fr_ldob(x, p + 0x3380u);
    r7 = fr_ldob(x, settings(x) + 0x3388u);
    r8 = fr_ldob(x, settings(x) + 0x3385u);
    r9 = fr_ldob(x, settings(x) + 0x338du);
    fr_n(x, 2u + 8u);
    fr_call(x, UINT32_C(0x0000281c), fr_coin_mode_281c);
    if (x->status != VF2_OK) {
        return;
    }
    fr_cmpo(x, 3u, G(0));
    fr_n(x, 1u);
    if (G(0) == 3u) {
        r6 = 0u;
        r7 = 0u;
        fr_n(x, 2u);
    } else {
        int shared = 0;

        fr_cmpo(x, 2u, G(0));
        fr_n(x, 1u);
        if (G(0) != 2u) {
            fr_n(x, 3u);
            shared = fr_bit(x, 1u, fr_ld(x, settings(x) + 0x3320u));
        }
        if (shared) {
            r6 = divo(x, r6 + r7, r4) + r8;
            r7 = r9;
            fr_n(x, 5u);
        } else {
            r6 = divo(x, r6, r4) + r8;
            r7 = divo(x, r7, r5) + r9;
            fr_n(x, 5u);
        }
    }
    G(0) = r6;
    G(1) = r7;
    fr_n(x, 2u);
}

/* 0x2a10: credit-meter state: g0 coins towards the next credit, g1 the
 * coins per credit, g2 and g9 the same for slot 2. */
void fr_coin_meter_2a10(fr_ctx *x)
{
    uint32_t mode = 0u;
    uint32_t r5 = 0u;
    uint32_t r6 = 0u;
    uint32_t r7 = 0u;
    uint32_t r8 = 0u;

    fr_call(x, UINT32_C(0x0000281c), fr_coin_mode_281c);
    if (x->status != VF2_OK) {
        return;
    }
    mode = G(0);
    fr_cmpo(x, 3u, mode);
    fr_n(x, 2u);
    if (mode == 3u) {
        G(0) = 0u;
        G(1) = 1u;
        G(2) = 0u;
        G(9) = 1u;
        fr_n(x, 4u);
        return;
    }
    G(0) = 0u;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x000026ec), fr_coin_ratio_26ec);
    r5 = ratio_coins(G(0));
    G(0) = 1u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x000026ec), fr_coin_ratio_26ec);
    r6 = ratio_coins(G(0));
    r7 = fr_ldob(x, settings(x) + 0x3380u);
    r8 = fr_ldob(x, settings(x) + 0x3388u);
    fr_cmpo(x, 2u, mode);
    fr_n(x, 2u + 4u + 1u);
    if (mode == 2u) {
        r7 = remo(x, r7, r5);
        r8 = remo(x, r8, r6);
        G(0) = r7;
        G(1) = r5;
        G(2) = r8;
        G(9) = r6;
        fr_n(x, 7u);
        return;
    }
    fr_n(x, 3u);
    if (fr_bit(x, 1u, fr_ld(x, settings(x) + 0x3320u))) {
        G(0) = remo(x, r7 + r8, r5);
        fr_n(x, 2u);
    } else {
        G(0) = remo(x, r7, r5);
        fr_n(x, 2u);
    }
    G(1) = r5;
    G(2) = 0u;
    G(9) = r5;
    fr_n(x, 4u);
}

/* 0x2c5f0: life bar of the fighter at g7. The shown value (task + 0x40
 * or 0x42) closes half the gap to the health at fighter + 0x1ac each
 * frame; the bar is 24 cells drawn from the sheet at r10, with a
 * flashing colour (task + 0x44 or 0x46) while health is above zero. */
void fr_life_bar_2c5f0(fr_ctx *x)
{
    const uint32_t task = G(13);
    const uint32_t side = fr_ldob(x, G(7) + 4u);
    uint32_t health = fr_ldos(x, G(7) + 0x1acu);
    uint32_t colour = 0u;
    uint32_t shown = 0u;
    uint32_t sheet = 0u;
    uint32_t step = 0u;
    uint32_t cells = 0u;
    uint32_t r7 = 0u;

    fr_cmpo(x, 0u, health);
    fr_n(x, 3u);
    if (0u < health) {
        const uint32_t max = fr_ldos(x, MAX_HEALTH);
        const uint32_t speed =
            divo(x, (max - health) << 2u, max) + 1u;
        const uint32_t phase_at = task + (side == 1u ? 0x57u : 0x56u);
        uint32_t phase = 0u;

        if (x->status != VF2_OK) {
            return;
        }
        fr_cmpo(x, 1u, side);
        fr_n(x, 6u);
        phase = ((fr_ldob(x, phase_at) + speed) << 26u) >> 26u;
        fr_stob(x, phase_at, phase);
        colour = fr_ldos(x, UINT32_C(0x0201e11c) + phase * 2u);
        fr_n(x, side == 1u ? 6u : 7u);
    } else {
        colour = UINT32_C(0x801f);
        fr_n(x, 2u);
    }

    fr_cmpo(x, 1u, side);
    fr_n(x, 1u);
    if (side != 1u) {
        fr_stos(x, task + 0x44u, colour);
        shown = fr_ldos(x, task + 0x40u);
        G(9) = UINT32_C(0x010001b4);
        sheet = UINT32_C(0x02a67e66);
        step = (uint32_t)-2;
    } else {
        fr_stos(x, task + 0x46u, colour);
        shown = fr_ldos(x, task + 0x42u);
        G(9) = UINT32_C(0x010001c6);
        sheet = UINT32_C(0x02a67fc6);
        step = 2u;
    }
    fr_n(x, 7u);
    if (!fr_bit(x, 28u, fr_ld(x, task))) {
        fr_cmpi(x, health, shown);
        fr_n(x, 1u);
        if (health == shown) {
            return;
        }
        if (side != 1u) {
            fr_n(x, 1u);
        }
    }

    /* 0x2c6b8: redraw. */
    {
        int32_t gap = (int32_t)(shown - health);

        if (gap < 0) {
            gap = (gap + 1) >> 1;
        } else {
            gap >>= 1;
        }
        health += (uint32_t)gap;
    }
    fr_cmpo(x, 1u, side);
    fr_stos(x, task + (side == 1u ? 0x42u : 0x40u), health);
    fr_n(x, side == 1u ? 5u : 6u);
    {
        const uint32_t max = fr_ldos(x, MAX_HEALTH);

        cells = 24u;
        health = divo(x, health * 192u, max);
        if (x->status != VF2_OK) {
            return;
        }
    }
    G(0) = sheet;
    G(4) = 0u;
    G(5) = 0u;
    fr_n(x, 8u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
    G(9) += step;
    fr_n(x, 1u);
    do {
        fr_cmpo(x, 1u, cells);
        if (cells == 1u) {
            r7 = (uint32_t)-9;
            fr_n(x, 3u);
        } else {
            fr_cmpo(x, 24u, cells);
            r7 = cells == 24u ? 9u : 0u;
            fr_n(x, 4u);
        }
        fr_cmpi(x, 0u, health);
        if (health == 0u) {
            G(4) = r7 + 10u;
            fr_n(x, 2u);
        } else {
            fr_cmpi(x, 8u, health);
            if ((int32_t)8 > (int32_t)health) {
                G(4) = health + 10u + r7;
                health = 0u;
                fr_n(x, 6u);
            } else {
                G(4) = r7 + 18u;
                health -= 8u;
                fr_n(x, 5u);
            }
        }
        G(0) = sheet;
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
        G(9) += step;
        fr_n(x, 3u);
    } while (cmpdeco(x, &cells) && x->status == VF2_OK);
    G(0) = sheet;
    G(4) = 0u;
    G(5) = 1u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
}

/* 0x2cae0: round timer, two digits, and the hundredths below it. The
 * timer at 0x500028 counts 64 ticks to a second (halved when runtime
 * flag 20 is set). */
void fr_timer_2cae0(fr_ctx *x)
{
    uint32_t ticks = fr_ldos(x, TIMER);
    uint32_t seconds = 0u;
    uint32_t tens = 0u;
    uint32_t fraction = 0u;

    fr_n(x, 3u);
    if (fr_bit(x, 20u, fr_ld(x, RUNTIME_FLAGS))) {
        ticks >>= 1u;
        fr_n(x, 1u);
    }
    seconds = ticks >> 6u;
    tens = seconds / 10u;
    G(9) = UINT32_C(0x010001b8);
    G(0) = UINT32_C(0x02a67d84);
    G(4) = tens;
    G(5) = 0u;
    fr_n(x, 7u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
    G(9) = UINT32_C(0x010001bc);
    G(0) = UINT32_C(0x02a67d84);
    G(4) = seconds - tens * 10u;
    G(5) = 0u;
    fr_n(x, 6u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
    fraction = ((ticks & 63u) * 100u) >> 6u;
    tens = fraction / 10u;
    G(9) = UINT32_C(0x01000240);
    G(0) = UINT32_C(0x02a67e0c);
    G(4) = tens;
    G(5) = 0u;
    fr_n(x, 10u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
    G(9) = UINT32_C(0x01000242);
    G(0) = UINT32_C(0x02a67e0c);
    G(4) = fraction - tens * 10u;
    G(5) = 0u;
    fr_n(x, 6u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
}

static void marker_glyph(fr_ctx *x, uint32_t sheet, uint32_t cell)
{
    G(0) = sheet;
    G(4) = cell;
    G(5) = 0u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
}

static void marker_win_p1_2c894(fr_ctx *x) { marker_glyph(x, UINT32_C(0x02a68126), 0u); }
static void marker_win_p2_2c8ac(fr_ctx *x) { marker_glyph(x, UINT32_C(0x02a68146), 1u); }
static void marker_flash_a_2c8c4(fr_ctx *x) { marker_glyph(x, UINT32_C(0x02a68166), 0u); }
static void marker_flash_b_2c8dc(fr_ctx *x) { marker_glyph(x, UINT32_C(0x02a68166), 1u); }

/* 0x2c924 / 0x2c944: g9 to the cell past the last win marker of side
 * 1 (counting left from 0x1000334) or side 2 (right from 0x1000344). */
static void marker_cell(fr_ctx *x, uint32_t wins_at, uint32_t start, int left)
{
    uint32_t wins = fr_ldob(x, wins_at);

    G(9) = start;
    fr_n(x, 2u);
    do {
        G(9) = left ? G(9) - 4u : G(9) + 4u;
        fr_n(x, 3u);
    } while (cmpdeco(x, &wins));
}

static void marker_cell_p1_2c924(fr_ctx *x)
{
    marker_cell(x, WINS_P1, UINT32_C(0x01000334), 1);
}

static void marker_cell_p2_2c944(fr_ctx *x)
{
    marker_cell(x, WINS_P2, UINT32_C(0x01000344), 0);
}

/* 0x2c770: round-win markers. From phase 13 on, the newest marker
 * flashes (colour cycle at task + 0x58) on the side 0x50004d names (1,
 * 2, or both for other values); before that every marker is drawn. */
void fr_win_markers_2c770(fr_ctx *x)
{
    const uint32_t task = G(13);
    uint32_t phase = fr_ldob(x, RUN_PHASE);
    uint32_t wins = 0u;

    fr_cmpo(x, 9u, phase);
    fr_n(x, 3u);
    if (phase == 9u) {
        return;
    }
    wins = fr_ldob(x, WINS_P1) | fr_ldob(x, WINS_P2);
    fr_cmpo(x, 0u, wins);
    fr_n(x, 4u);
    if (wins == 0u) {
        return;
    }
    phase = fr_ldob(x, RUN_PHASE);
    fr_cmpo(x, 13u, phase);
    fr_n(x, 3u);
    if (13u > phase) {
        uint32_t count = 0u;

        fr_stos(x, MARKER_COLOURS, UINT32_C(0x801f));
        fr_stos(x, MARKER_COLOURS + 2u, UINT32_C(0x800e));
        count = fr_ldob(x, WINS_P1);
        fr_cmpo(x, 0u, count);
        fr_n(x, 6u);
        if (count != 0u) {
            G(9) = UINT32_C(0x01000334);
            fr_n(x, 1u);
            do {
                G(9) -= 4u;
                fr_n(x, 1u);
                fr_call(x, UINT32_C(0x0002c894), marker_win_p1_2c894);
                fr_n(x, 2u);
            } while (cmpdeco(x, &count) && x->status == VF2_OK);
        }
        count = fr_ldob(x, WINS_P2);
        fr_cmpo(x, 0u, count);
        fr_n(x, 2u);
        if (count == 0u) {
            return;
        }
        G(9) = UINT32_C(0x01000344);
        fr_n(x, 1u);
        do {
            G(9) += 4u;
            fr_n(x, 1u);
            fr_call(x, UINT32_C(0x0002c8ac), marker_win_p2_2c8ac);
            fr_n(x, 2u);
        } while (cmpdeco(x, &count) && x->status == VF2_OK);
        fr_n(x, 1u);
        return;
    }

    {
        const uint32_t cycle =
            ((fr_ldob(x, task + 0x58u) + 2u) << 26u) >> 26u;
        uint32_t style = 0u;

        fr_stob(x, task + 0x58u, cycle);
        fr_stos(x, MARKER_COLOURS, fr_ldos(x, UINT32_C(0x0201e19c) + cycle * 2u));
        fr_stos(x, MARKER_COLOURS + 2u,
                fr_ldos(x, UINT32_C(0x0201e21c) + cycle * 2u));
        style = fr_ldob(x, WIN_STYLE);
        fr_cmpo(x, 1u, style);
        fr_n(x, 11u);
        if (style == 1u) {
            fr_call(x, UINT32_C(0x0002c944), marker_cell_p2_2c944);
            fr_call(x, UINT32_C(0x0002c8dc), marker_flash_b_2c8dc);
            fr_n(x, 1u);
            return;
        }
        style = fr_ldob(x, WIN_STYLE);
        fr_cmpo(x, 2u, style);
        fr_n(x, 2u);
        fr_call(x, UINT32_C(0x0002c924), marker_cell_p1_2c924);
        fr_call(x, UINT32_C(0x0002c8c4), marker_flash_a_2c8c4);
        if (style == 2u) {
            fr_call(x, UINT32_C(0x0002c944), marker_cell_p2_2c944);
            fr_call(x, UINT32_C(0x0002c8dc), marker_flash_b_2c8dc);
        }
        fr_n(x, 1u);
    }
}

static void call_string(fr_ctx *x, uint32_t text)
{
    G(0) = text;
    fr_call(x, UINT32_C(0x00008918), fr_put_string_8918);
}

/* "CREDIT n" or "CREDITS n" at g9 (the ten cells from base + 10). */
static void credit_count(fr_ctx *x, uint32_t base)
{
    uint32_t credits = 0u;

    G(9) = base + 10u;
    fr_n(x, 2u);
    call_string(x, TEXT_CREDIT);
    G(9) += 2u;
    credits = fr_ldos(x, CREDITS);
    G(0) = credits;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x000084c8), fr_put_number_84c8);
    G(9) += 2u;
    fr_cmpo(x, 2u, credits);
    fr_n(x, 3u);
    if (2u > credits) {
        G(0) = TEXT_CREDIT_SUFFIX;
    } else {
        G(0) = TEXT_CREDITS_SUFFIX;
        fr_n(x, 1u);
    }
    fr_call(x, UINT32_C(0x00008918), fr_put_string_8918);
}

static void fill_blank(fr_ctx *x)
{
    G(0) = 26u;
    G(1) = 2u;
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
}

static int coin_shared(fr_ctx *x)
{
    const uint32_t p = settings(x);
    const uint32_t mode = fr_ldob(x, p + 0x3324u);

    fr_cmpo(x, 25u, mode);
    fr_n(x, 3u);
    if (mode != 25u) {
        return 1;
    }
    fr_n(x, 2u);
    return fr_bit(x, 1u, fr_ld(x, p + 0x3320u));
}

static void push_meter_args(fr_ctx *x)
{
    push(x, G(0));
    push(x, G(1));
    push(x, G(2));
    push(x, G(9));
    fr_n(x, 8u);
}

static void pop_meter_args(fr_ctx *x)
{
    G(9) = pop(x);
    G(2) = pop(x);
    G(1) = pop(x);
    G(0) = pop(x);
    fr_n(x, 8u);
}

static int coin_mode_nonzero(fr_ctx *x)
{
    fr_call(x, UINT32_C(0x0000281c), fr_coin_mode_281c);
    return G(0) != 0u;
}

/* 0x2b660: "COIN(S) n/m" with the coin progress of each slot. */
static void coin_text(fr_ctx *x, uint32_t wanted, uint32_t r10, uint32_t r12)
{
    uint32_t r3 = 0u;
    uint32_t r4 = 0u;
    uint32_t r5 = 0u;
    uint32_t r6 = 0u;
    uint32_t r9 = 0u;
    uint32_t r13 = 0u;
    uint32_t r15 = 0u;
    uint32_t p = 0u;
    int free_play = 0;

    G(9) += 6u;
    fr_cmpo(x, 2u, wanted);
    fr_n(x, 3u);
    if (2u > wanted) {
        G(0) = TEXT_COIN;
    } else {
        G(0) = TEXT_COINS;
        fr_n(x, 1u);
    }
    fr_call(x, UINT32_C(0x00008918), fr_put_string_8918);
    G(0) = wanted;
    G(9) += 2u;
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x000084c8), fr_put_number_84c8);
    p = settings(x);
    r15 = fr_ldob(x, p + 0x332au);
    r3 = fr_ldob(x, p + 0x332du);
    fr_cmpo(x, 9u, r15);
    fr_n(x, 4u);
    if (!(9u >= r15)) {
        r15 = 2u;
        fr_n(x, 1u);
    }
    fr_cmpo(x, 9u, r3);
    fr_n(x, 1u);
    if (!(9u >= r3)) {
        r3 = 2u;
        fr_n(x, 1u);
    }
    fr_cmpo(x, wanted, r3);
    fr_n(x, 1u);
    if (!(wanted < r3)) {
        fr_stob(x, BLINK_FLAGS, fr_ldob(x, BLINK_FLAGS) | r12);
        fr_n(x, 3u);
    }
    fr_cmpo(x, 1u, r15);
    fr_n(x, 1u);
    if (r15 == 1u) {
        fr_cmpo(x, 1u, r3);
        fr_n(x, 1u);
    }
    if (r15 != 1u || !(1u >= r3)) {
        G(0) = SLASH;
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x00008954), fr_put_char_8954);
        G(0) = r3;
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x00008980), fr_put_digit_8980);
    }

    push_meter_args(x);
    fr_call(x, UINT32_C(0x00002a10), fr_coin_meter_2a10);
    if (x->status != VF2_OK) {
        return;
    }
    r3 = G(0);
    r4 = G(1);
    r5 = G(2);
    r6 = G(9);
    fr_n(x, 4u);
    pop_meter_args(x);
    r9 = fr_ldob(x, G(13) + 0x59u);
    r13 = fr_ldob(x, G(13) + 0x5au);
    G(9) += 2u;
    fr_n(x, 6u);
    free_play = fr_bit(x, 0u, fr_ld(x, settings(x) + 0x3320u));
    if (free_play) {
        fr_cmpo(x, 0u, r10);
        fr_n(x, 1u);
        if (r10 != 0u) {
            r3 = r5;
            r4 = r6;
            r9 = r13;
            fr_n(x, 4u);
        }
    } else {
        fr_call(x, UINT32_C(0x0000281c), fr_coin_mode_281c);
        if (x->status != VF2_OK) {
            return;
        }
        if (G(0) != 1u) {
            /* Only coin mode 1 keeps the slots in order. */
            uint32_t t = r5;

            r5 = r3;
            r3 = t;
            t = r6;
            r6 = r4;
            r4 = t;
            t = r13;
            r13 = r9;
            r9 = t;
            fr_cmpo(x, 1u, G(0));
            fr_n(x, 1u + 9u);
        } else {
            fr_cmpo(x, 1u, G(0));
            fr_n(x, 1u);
        }
        fr_cmpo(x, 1u, r13);
        fr_n(x, 1u);
        if (r13 == 1u) {
            fr_cmpo(x, 1u, r6);
            fr_n(x, 1u);
            if (r6 != 1u) {
                fr_cmpo(x, 0u, r5);
                fr_n(x, 1u);
                if (r5 != 0u) {
                    G(0) = TEXT_PLUS;
                    fr_n(x, 1u);
                    fr_call(x, UINT32_C(0x00008918), fr_put_string_8918);
                    G(9) += 2u;
                    G(0) = r5;
                    fr_n(x, 2u);
                    fr_call(x, UINT32_C(0x00008980), fr_put_digit_8980);
                    G(0) = SLASH;
                    fr_n(x, 1u);
                    fr_call(x, UINT32_C(0x00008954), fr_put_char_8954);
                    G(0) = r6;
                    fr_n(x, 1u);
                    fr_call(x, UINT32_C(0x00008980), fr_put_digit_8980);
                    G(9) += 2u;
                    fr_n(x, 1u);
                }
            }
        }
        coin_mode_nonzero(x);
        if (x->status != VF2_OK) {
            return;
        }
        fr_cmpo(x, 0u, G(0));
        fr_n(x, 1u);
        if (G(0) == 0u) {
            return;
        }
    }

    /* 0x2b7f4 */
    fr_cmpo(x, 1u, r9);
    fr_n(x, 1u);
    if (r9 != 1u) {
        return;
    }
    fr_cmpo(x, 1u, r4);
    fr_n(x, 1u);
    if (r4 == 1u) {
        return;
    }
    fr_cmpo(x, 0u, r3);
    fr_n(x, 1u);
    if (r3 == 0u) {
        return;
    }
    fr_n(x, 3u);
    if (fr_bit(x, 0u, fr_ld(x, settings(x) + 0x3320u))) {
        fr_n(x, 1u);
    } else {
        int plus = 0;

        fr_cmpo(x, 0u, r5);
        fr_n(x, 1u);
        if (r5 == 0u) {
            plus = coin_mode_nonzero(x);
            if (x->status != VF2_OK) {
                return;
            }
            fr_cmpo(x, 0u, G(0));
            fr_n(x, 1u);
        }
        if (!plus) {
            goto digits;
        }
    }
    G(0) = TEXT_PLUS;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00008918), fr_put_string_8918);
    G(9) += 2u;
    fr_n(x, 1u);
digits:
    G(0) = r3;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00008980), fr_put_digit_8980);
    G(0) = SLASH;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00008954), fr_put_char_8954);
    G(0) = r4;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00008980), fr_put_digit_8980);
    fr_n(x, 1u);
}

/* 0x2b27c: credit text of one side. HUD mode 0x50004c picks the side
 * (0: left at 0x1000082 with blink bit 8, else right at 0x10000c6 with
 * bit 4; 2 is the attract screen). The text blinks on bits 4, 6 and 7 of
 * the frame counter: "CREDIT(S) n", "INSERT COIN(S)", "FREE PLAY" or
 * "PRESS START", and the coin ratio. */
void fr_credit_text_2b27c(fr_ctx *x)
{
    const uint32_t task = G(13);
    const uint32_t hud = fr_ldob(x, HUD_MODE);
    const uint32_t frame = fr_ld(x, FRAME_COUNTER);
    uint32_t r6 = UINT32_C(0x01000082);
    uint32_t r7 = UINT32_C(0x010000c6);
    uint32_t r12 = 8u;
    uint32_t r8 = 0u;
    uint32_t word = 0u;

    fr_cmpo(x, 2u, hud);
    fr_n(x, 3u);
    if (hud == 2u) {
        /* 0x2b87c */
        uint32_t credits = 0u;

        fr_n(x, 2u);
        if (!fr_bit(x, 28u, fr_ld(x, task))) {
            return;
        }
        credits = fr_ldos(x, CREDITS);
        fr_cmpo(x, 0u, credits);
        fr_n(x, 2u);
        if (credits == 0u) {
            return;
        }
        {
            const uint32_t swap = fr_ldob(x, UINT32_C(0x00500066));

            fr_cmpo(x, 0u, swap);
            fr_n(x, 4u);
            if (swap != 0u) {
                r6 = UINT32_C(0x010000c6);
                r7 = UINT32_C(0x01000082);
                fr_n(x, 3u);
            }
        }
        credit_count(x, r6);
        G(9) = r7 + 14u;
        fr_n(x, 2u);
        call_string(x, TEXT_SLASH_GAP);
        return;
    }
    word = fr_ld(x, task);
    fr_n(x, 2u);
    if (!fr_bit(x, 27u, word)) {
        /* 0x2b90c */
        fr_stob(x, BLINK_FLAGS, fr_ldob(x, BLINK_FLAGS) & ~12u);
        G(9) = UINT32_C(0x01000082);
        fr_n(x, 5u);
        fill_blank(x);
        G(9) = UINT32_C(0x010000c6);
        fr_n(x, 1u);
        fill_blank(x);
        return;
    }
    fr_cmpo(x, 0u, hud);
    fr_n(x, 4u);
    if (hud != 0u) {
        r12 = 4u;
        r6 = UINT32_C(0x010000c6);
        r7 = UINT32_C(0x01000082);
        fr_n(x, 4u);
    }

    /* 0x2b2c0: the credit count, while credits are shown. */
    {
        const uint32_t runtime = fr_ld(x, RUNTIME_FLAGS);
        const uint32_t start = fr_ldos(x, START_FLAGS);
        const uint32_t now = fr_ld(x, task);
        int counted = 0;

        fr_n(x, 3u + 1u);
        if (fr_bit(x, 22u, runtime)) {
            counted = 1;
        } else {
            fr_n(x, 1u);
            counted = fr_bit(x, 0u, start);
        }
        if (!counted) {
            fr_n(x, 1u);
            if (fr_bit(x, 28u, now)) {
                fr_n(x, 1u);
                goto credit_line;
            }
            goto side_text;
        }
        /* 0x2b2e4 */
        fr_n(x, 1u);
        if (!fr_bit(x, 28u, now)) {
            fr_cmpo(x, 0u, frame & 0x7fu);
            fr_n(x, 3u);
            if ((frame & 0x7fu) != 0u) {
                goto side_text;
            }
        }
        {
            const uint32_t credits = fr_ldos(x, CREDITS);

            fr_cmpo(x, 0u, credits);
            fr_n(x, 2u);
            if (credits != 0u) {
                G(9) = r6;
                fr_n(x, 1u);
                fill_blank(x);
                fr_n(x, 1u);
                if (!fr_bit(x, 7u, frame)) {
                    goto credit_line;
                }
            }
        }
        /* 0x2b314: the "insert coin" banner. */
        fr_n(x, 2u);
        if (fr_bit(x, 22u, fr_ld(x, RUNTIME_FLAGS))) {
            G(9) = r6 + 14u;
            G(0) = UINT32_C(0x02a6f212);
            fr_n(x, 3u);
        } else {
            const uint32_t banner = fr_ldob(x, settings(x) + 0x3350u);

            fr_cmpo(x, 0u, banner);
            fr_n(x, 3u);
            if (banner == 0u) {
                G(9) = r6 + 14u;
                G(0) = UINT32_C(0x02a6f18a);
                fr_n(x, 3u);
            } else {
                G(9) = r6 + 8u;
                G(0) = UINT32_C(0x02a6f1be);
                fr_n(x, 2u);
            }
        }
        fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
        fr_n(x, 1u);
        goto side_text;
    }

credit_line:
    /* 0x2b368 */
    {
        const uint32_t credits = fr_ldos(x, CREDITS);

        fr_cmpo(x, 0u, credits);
        fr_n(x, 2u);
        if (credits != 0u) {
            credit_count(x, r6);
        }
    }

side_text:
    /* 0x2b3b4: coins towards the next credit, redrawn when it changes. */
    if (x->status != VF2_OK) {
        return;
    }
    G(9) = r7;
    fr_n(x, 1u);
    if (coin_shared(x)) {
        uint32_t r3 = 0u;
        uint32_t r4 = 0u;

        push(x, G(0));
        push(x, G(1));
        fr_n(x, 4u);
        fr_call(x, UINT32_C(0x00002584), fr_coin_progress_2584);
        if (x->status != VF2_OK) {
            return;
        }
        r3 = G(0);
        r4 = G(1);
        G(1) = pop(x);
        G(0) = pop(x);
        r8 = r3 + r4;
        fr_n(x, 2u + 4u + 1u + 3u);
        if (fr_bit(x, 0u, fr_ld(x, settings(x) + 0x3320u))) {
            fr_cmpo(x, 1u, hud);
            fr_n(x, 1u);
            if (hud != 1u) {
                r4 = r3;
                fr_n(x, 1u);
            }
            r8 = r4;
            fr_n(x, 1u);
        }
        {
            const uint32_t last = fr_ldob(x, task + 0x54u);

            fr_cmpo(x, last, r8);
            fr_n(x, 2u);
            if (last != r8) {
                fr_stob(x, task + 0x54u, r8);
                fr_n(x, 1u);
                fill_blank(x);
                G(9) = r7;
                fr_n(x, 1u);
            }
        }
    }

    /* 0x2b454 */
    fr_n(x, 1u);
    if (!fr_bit(x, 4u, frame)) {
        fr_n(x, 1u);
        if (!fr_bit(x, 3u, frame)) {
            fr_stob(x, BLINK_FLAGS, fr_ldob(x, BLINK_FLAGS) & ~r12);
            G(0) = r7;
            fr_n(x, 4u);
            fill_blank(x);
            return;
        }
    }
    /* 0x2b458 */
    fr_n(x, 1u);
    if (!fr_bit(x, 6u, frame)) {
        /* 0x2b618 */
        const uint32_t p = settings(x);
        int insert = 0;

        fr_n(x, 3u);
        if (!fr_bit(x, 1u, fr_ld(x, p + 0x3320u))) {
            const uint32_t mode = fr_ldob(x, p + 0x3324u);

            fr_cmpo(x, 25u, mode);
            fr_n(x, 2u);
            insert = mode == 25u;
        }
        if (!insert) {
            coin_text(x, r8, hud, r12);
            return;
        }
        fr_stob(x, BLINK_FLAGS, fr_ldob(x, BLINK_FLAGS) | r12);
        G(9) += 18u;
        G(0) = TEXT_INSERT_COIN;
        fr_n(x, 5u);
        fr_call(x, UINT32_C(0x00008918), fr_put_string_8918);
        fr_n(x, 1u);
        return;
    }
    if (!coin_shared(x)) {
        goto free_play_text;
    }
    {
        uint32_t limit = fr_ldob(x, settings(x) + 0x332du);

        fr_cmpo(x, 9u, limit);
        fr_n(x, 3u);
        if (!(9u >= limit)) {
            limit = 2u;
            fr_n(x, 1u);
        }
        fr_cmpo(x, r8, limit);
        fr_n(x, 1u);
        if (r8 >= limit) {
            goto free_play_text;
        }
    }
    fr_n(x, 1u);
    if (!fr_bit(x, 7u, frame)) {
        /* 0x2b564 */
        fr_n(x, 2u);
        if (!fr_bit(x, 0u, fr_ldos(x, START_FLAGS))) {
            const uint32_t banner = fr_ldob(x, settings(x) + 0x3350u);

            fr_cmpo(x, 0u, banner);
            fr_n(x, 3u);
            if (banner != 0u) {
                G(9) += 4u;
                G(0) = UINT32_C(0x02a6beb2);
                fr_n(x, 2u);
            } else {
                static const uint32_t limits[4] = {1u, 5u, 20u, 40u};
                static const uint32_t blocks[5] = {
                    UINT32_C(0x02a6bf16), UINT32_C(0x02a6c096),
                    UINT32_C(0x02a6c002), UINT32_C(0x02a6bf4e),
                    UINT32_C(0x02a6bfa2)};
                const uint32_t credits = fr_ldos(x, CREDITS);
                unsigned i = 0u;

                G(9) += 14u;
                G(0) = blocks[0];
                fr_n(x, 4u);
                for (i = 0u; i < 4u; ++i) {
                    fr_cmpo(x, limits[i], credits);
                    if (limits[i] > credits) {
                        break;
                    }
                    G(9) -= 2u;
                    G(0) = blocks[i + 1u];
                    /* subo, lda and the next compare (or the b); the
                     * limit 40 takes an addo to build. */
                    fr_n(x, i == 2u ? 4u : 3u);
                }
            }
            fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
            fr_n(x, 1u);
            return;
        }
    }
    /* 0x2b49c: "PRESS START". */
    {
        uint32_t r5 = 0u;
        uint32_t r9 = 0u;
        int show_b = 0;

        push_meter_args(x);
        fr_call(x, UINT32_C(0x00002a10), fr_coin_meter_2a10);
        if (x->status != VF2_OK) {
            return;
        }
        r5 = G(0);
        r9 = G(2);
        fr_n(x, 4u);
        pop_meter_args(x);
        fr_n(x, 3u);
        if (fr_bit(x, 0u, fr_ld(x, settings(x) + 0x3320u))) {
            fr_cmpo(x, 1u, hud);
            fr_n(x, 1u);
            if (hud != 1u) {
                r9 = r5;
                fr_n(x, 2u);
            }
            fr_cmpo(x, 0u, r9);
            fr_n(x, 1u);
            show_b = r9 != 0u;
        } else {
            fr_cmpo(x, 0u, r5);
            fr_n(x, 1u);
            if (r5 != 0u) {
                show_b = 1;
            } else {
                const int nonzero = coin_mode_nonzero(x);

                if (x->status != VF2_OK) {
                    return;
                }
                fr_cmpo(x, 0u, G(0));
                fr_n(x, 1u);
                if (nonzero) {
                    fr_cmpo(x, 0u, r9);
                    fr_n(x, 1u);
                    show_b = r9 != 0u;
                }
            }
        }
        if (!show_b) {
            fr_cmpo(x, 0u, r8);
            fr_n(x, 1u);
            show_b = r8 != 0u;
        }
        if (show_b) {
            G(9) += 8u;
            G(0) = TEXT_START_B;
        } else {
            G(9) += 12u;
            G(0) = TEXT_START_A;
        }
        fr_n(x, 3u);
        fr_call(x, UINT32_C(0x00008918), fr_put_string_8918);
        fr_n(x, 1u);
        return;
    }

free_play_text:
    /* 0x2b5f4 */
    fr_stob(x, BLINK_FLAGS, fr_ldob(x, BLINK_FLAGS) | r12);
    G(9) += 10u;
    G(0) = TEXT_FREE_PLAY;
    fr_n(x, 6u);
    fr_call(x, UINT32_C(0x00008918), fr_put_string_8918);
    fr_n(x, 1u);
}

/* 0x2b20c..0x2b238, the HUD half of the game-display task 0x2b1f8: both
 * life bars (g7 = each fighter record in turn), the timer unless task
 * bit 25 is set, the win markers and the credit text; then task bit 28
 * (redraw everything) is cleared and the task word stored. Called with
 * the task's own frame entered; counts the two loads, the bbs and the
 * clrbit/st around the calls. */
vf2_status fr_display_hud_run(vf2_model2a *m, vf2_i960_cpu *cpu,
                              uint32_t task_word)
{
    fr_ctx ctx;
    fr_ctx *x = &ctx;

    ctx.m = m;
    ctx.cpu = cpu;
    ctx.status = VF2_OK;
    G(7) = fr_ld(x, UINT32_C(0x00500804));
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x0002c5f0), fr_life_bar_2c5f0);
    G(7) = fr_ld(x, UINT32_C(0x00500808));
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x0002c5f0), fr_life_bar_2c5f0);
    fr_n(x, 1u);
    if (!fr_bit(x, 25u, task_word)) {
        fr_call(x, UINT32_C(0x0002cae0), fr_timer_2cae0);
    }
    fr_call(x, UINT32_C(0x0002c770), fr_win_markers_2c770);
    fr_call(x, UINT32_C(0x0002b27c), fr_credit_text_2b27c);
    fr_st(x, G(13), task_word & ~(UINT32_C(1) << 28u));
    fr_n(x, 2u);
    return x->status;
}

/* 0x2d174 on the frames where the low three bits of the frame counter
 * are zero: the result screen's blinking text at 0x1000b2e, drawn from
 * the block 0x2a6ad64 when frame bit 3 is clear and blanked (17 by 3
 * cells) when it is set. Counts the bbs and the instructions around the
 * call, beyond the five the handler takes on its other frames. */
vf2_status fr_result_blink_run(vf2_model2a *m, vf2_i960_cpu *cpu,
                               uint32_t frame)
{
    fr_ctx ctx;
    fr_ctx *x = &ctx;

    ctx.m = m;
    ctx.cpu = cpu;
    ctx.status = VF2_OK;
    fr_n(x, 1u);
    G(9) = UINT32_C(0x01000b2e);
    if (!fr_bit(x, 3u, frame)) {
        G(0) = UINT32_C(0x02a6ad64);
        fr_n(x, 2u);
        fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
        fr_n(x, 1u);
    } else {
        G(0) = 17u;
        G(1) = 3u;
        fr_n(x, 3u);
        fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
    }
    return x->status;
}

/* 0x63828: the no-overlay arm, admitted by the display task before it
 * draws anything. The other arm enters an untranslated tail via balx. */
static void round_banner_overlay_63828(fr_ctx *x)
{
    const uint32_t base = fr_ld(x, UINT32_C(0x0050016c));

    (void)fr_bit(x, 6u, fr_ldob(x, base + 0x3351u));
    fr_n(x, 3u);
}

static void banner_block(fr_ctx *x, uint32_t address, uint32_t resource)
{
    G(9) = address;
    G(0) = resource;
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
}

static void banner_glyph(fr_ctx *x, uint32_t address, uint32_t resource,
                         uint32_t digit)
{
    G(9) = address;
    G(0) = resource;
    G(4) = digit;
    G(5) = 0u;
    fr_n(x, 4u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
}

static void banner_marker_left_2c8f4(fr_ctx *x)
{
    G(0) = UINT32_C(0x02a68126);
    G(4) = 1u;
    G(5) = 0u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
}

static void banner_marker_right_2c90c(fr_ctx *x)
{
    G(0) = UINT32_C(0x02a68146);
    G(4) = 0u;
    G(5) = 0u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
}

/* 0x2c9b4: frame, win-marker slots and initial clock/scores. */
static void round_banner_frame_2c9b4(fr_ctx *x)
{
    uint32_t markers = 0u;
    uint32_t rate = 0u;

    fr_call(x, UINT32_C(0x00063828), round_banner_overlay_63828);
    banner_block(x, UINT32_C(0x010000b6), UINT32_C(0x02a67d0c));
    G(9) = UINT32_C(0x01000330);
    markers = fr_ldob(x, UINT32_C(0x00500052));
    fr_n(x, 2u);
    do {
        fr_call(x, UINT32_C(0x0002c8f4), banner_marker_left_2c8f4);
        G(9) -= 4u;
        fr_n(x, 3u);
    } while (cmpdeco(x, &markers) && x->status == VF2_OK);
    G(9) -= 6u;
    G(0) = UINT32_C(0x02a67e54);
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);

    G(9) = UINT32_C(0x01000348);
    markers = fr_ldob(x, UINT32_C(0x00500052));
    fr_n(x, 2u);
    do {
        fr_call(x, UINT32_C(0x0002c90c), banner_marker_right_2c90c);
        G(9) += 4u;
        fr_n(x, 3u);
    } while (cmpdeco(x, &markers) && x->status == VF2_OK);
    G(9) += 4u;
    G(0) = UINT32_C(0x02a67e54);
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
    banner_block(x, UINT32_C(0x010001b6), UINT32_C(0x02a67d38));
    banner_block(x, UINT32_C(0x010001c0), UINT32_C(0x02a67e44));

    rate = fr_ldib(x, UINT32_C(0x00500090));
    fr_n(x, 3u);
    if (fr_bit(x, 4u, fr_ld(x, UINT32_C(0x00500068)))) {
        rate >>= 1u;
        fr_n(x, 1u);
    }
    banner_glyph(x, UINT32_C(0x010001b8), UINT32_C(0x02a67d84),
                  (uint32_t)((int32_t)rate / 10));
    banner_glyph(x, UINT32_C(0x010001bc), UINT32_C(0x02a67d84),
                  (uint32_t)((int32_t)rate % 10));
    banner_glyph(x, UINT32_C(0x01000240), UINT32_C(0x02a67e0c), 0u);
    banner_glyph(x, UINT32_C(0x01000242), UINT32_C(0x02a67e0c), 0u);
}

static void round_banner_names_2cc8c(fr_ctx *x)
{
    G(7) = fr_ld(x, UINT32_C(0x00500804));
    G(8) = fr_ld(x, UINT32_C(0x00500808));
    G(0) = fr_ld(x, UINT32_C(0x0201e044) + 4u * fr_ldob(x, G(7) + 0x1b1u));
    G(9) = UINT32_C(0x01000304);
    fr_n(x, 5u);
    fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
    G(0) = fr_ld(x, UINT32_C(0x0201e070) + 4u * fr_ldob(x, G(8) + 0x1b1u));
    G(9) = UINT32_C(0x0100036c);
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
}

static void banner_fill(fr_ctx *x, uint32_t address, uint32_t width, uint32_t height)
{
    G(9) = address;
    G(0) = width;
    G(1) = height;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00008ef0), fr_fill_text_8ef0);
}

/* 0x2ccd0: display mode 1. The usual round banner and its side text,
 * followed by the shared 0x2dae8 decrement. */
void fr_round_banner_2ccd0(fr_ctx *x)
{
    uint32_t round = 0u;
    uint32_t side = 0u;

    fr_call(x, UINT32_C(0x0002c9b4), round_banner_frame_2c9b4);
    fr_call(x, UINT32_C(0x0002cc8c), round_banner_names_2cc8c);
    banner_fill(x, UINT32_C(0x01001192), 45u, 7u);
    banner_fill(x, UINT32_C(0x01000a0e), 49u, 7u);
    banner_fill(x, UINT32_C(0x01001100), 60u, 8u);

    fr_n(x, 2u);
    if (fr_bit(x, 4u, fr_ld(x, UINT32_C(0x00500068)))) {
        banner_block(x, UINT32_C(0x01001420), UINT32_C(0x02a6b07e));
    } else {
        const uint32_t first_round = fr_ldob(x, UINT32_C(0x00500055));
        uint32_t object = 0u;

        fr_cmpo(x, 1u, first_round);
        fr_n(x, 2u);
        if (first_round == 1u) {
            const uint32_t camera = fr_ld(x, UINT32_C(0x00500814));
            fr_stob(x, camera + 0x274u, 0u);
            fr_stob(x, camera + 0x27cu, 1u);
            fr_n(x, 5u);
        }
        object = fr_ld(x, UINT32_C(0x0050084c));
        fr_st(x, object + 0x40u, fr_ld(x, object + 0x40u) & ~UINT32_C(1));
        fr_n(x, 4u);
        banner_block(x, UINT32_C(0x01000530), UINT32_C(0x02a6b03c));
        round = fr_ldob(x, UINT32_C(0x00500055));
        banner_glyph(x, UINT32_C(0x01000544), UINT32_C(0x02a6a102), round);
        fr_n(x, 1u);
    }

    side = fr_ldob(x, UINT32_C(0x0050004c));
    fr_cmpo(x, 2u, side);
    fr_n(x, 2u);
    if (side != 2u) {
        uint32_t stage = fr_ldob(x, UINT32_C(0x00500054));

        fr_cmpo(x, 11u, stage);
        fr_n(x, 3u);
        if (stage == 11u) {
            G(9) = UINT32_C(0x01001682);
            G(0) = UINT32_C(0x02a6b892);
            fr_n(x, 1u);
            fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
        } else {
            G(9) = UINT32_C(0x01001682);
            G(0) = UINT32_C(0x02a6bb66);
            fr_n(x, 1u);
            fr_call(x, UINT32_C(0x00008f1c), fr_put_block_8f1c);
            G(9) = UINT32_C(0x0100169a);
            fr_cmpo(x, 10u, stage);
            fr_n(x, 2u);
            if (stage >= 10u) {
                stage -= 10u;
                banner_glyph(x, G(9), UINT32_C(0x02a6a1c6), 1u);
                G(9) = UINT32_C(0x0100169e);
                fr_n(x, 1u);
            }
            G(0) = UINT32_C(0x02a6a1c6);
            G(4) = stage;
            G(5) = 0u;
            fr_n(x, 3u);
            fr_call(x, UINT32_C(0x00008fe0), fr_put_glyph_8fe0);
            fr_n(x, 1u);
        }
    }
    fr_stos(x, UINT32_C(0x0050004a), fr_ldis(x, UINT32_C(0x0050004a)) - 1u);
    fr_n(x, 4u); /* branch 0x2ce20 and the three instructions before ret */
}
