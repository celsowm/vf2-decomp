/* 0x24534: the stage scroll update the vblank handler runs at 0xc78.
 *
 * Once the round setup has loaded a stage (0x503001 != 0), every frame
 * shifts the scroll history (0x503010/0x503012 take the previous
 * 0x50300c/0x50300e, which take fighter 0x500814's +0x24/+0x26), works the
 * horizontal and vertical layer offsets out of the old values and walks a
 * 32-column window of the stage strip: each column whose cached index in
 * 0x503100 differs from the wanted one is copied again by 0x24f3c from the
 * strip at 0x579000 into the layer at 0x1004000. It then writes the
 * horizontal offset into 0x100a00c and calls the stage's vblank hook from
 * the 32-byte record at 0x25030 with the vertical offset in g0.
 *
 * The simple hooks store g0 into 0x100a004. Stage two also runs the
 * effect-slot hook at 0x2468c. It advances four timed effect slots and draws their templates. */
#include "fight_frame_internal.h"

#define SC_FLAGS UINT32_C(0x00500068)
#define SC_LOADED UINT32_C(0x00503001)
#define SC_STAGE UINT32_C(0x00500064)
#define SC_STAGE_CACHE UINT32_C(0x00503058)
#define SC_FIGHTER UINT32_C(0x00500814)
#define SC_COLUMNS UINT32_C(0x00503100)
#define SC_HOOKS UINT32_C(0x00025030)
#define SC_LAYER_X UINT32_C(0x0100a00c)
#define SC_LAYER_Y UINT32_C(0x0100a004)
#define SC_HOOK_STORE_A UINT32_C(0x00024680)
#define SC_HOOK_STORE_B UINT32_C(0x00024f30)
#define SC_HOOK_EFFECTS UINT32_C(0x0002468c)

/* 0x24f3c: record column g2 as the one shown in slot g1, then copy the
 * strip's column g2 (rows at stride 1152) into the layer's column g1
 * (rows at stride 128). The row count is the halfword at 0x50303c. */
static void column_copy_24f3c(fr_ctx *x)
{
    const uint32_t slot = FR_G(x, 1);
    const uint32_t column = FR_G(x, 2);
    uint32_t source = UINT32_C(0x00579000) + (column << 2u);
    uint32_t destination = UINT32_C(0x01004000) + (slot << 2u);
    uint32_t rows = 0u;
    uint32_t runs = 0u;
    uint32_t i = 0u;

    fr_stob(x, SC_COLUMNS + slot, column);
    rows = fr_ldos(x, UINT32_C(0x0050303c));
    fr_n(x, 10u);
    /* cmpdeco 1, r11, r11; bl: runs rows times, or once for rows = 0. */
    runs = rows == 0u ? 1u : rows;
    for (i = 0u; i < runs; ++i) {
        fr_st(x, destination, fr_ld(x, source));
        source += 1152u;
        destination += 128u;
    }
    fr_n(x, 6u * (uint64_t)runs);
    fr_cc(x, rows == 0u ? VF2_I960_COMPARE_GREATER : VF2_I960_COMPARE_EQUAL);
}

/* 0x24680 / 0x24f30: stos g0, 0x100a004. */
static void hook_store_y(fr_ctx *x)
{
    fr_stos(x, SC_LAYER_Y, FR_G(x, 0));
    fr_n(x, 1u);
}

/* Preflight the bounded random selection without rewriting the seed.
 * Slots zero and two cannot both start on the same update. The original
 * discards the conflicting slot and draws again. */
static int scroll_effect_plan(vf2_model2a *m)
{
    uint8_t slots[4];
    uint32_t seed = 0u;
    uint32_t increment = 0u;
    uint32_t i = 0u;

    if (vf2_model2a_read(m, 0x00503040u, slots, sizeof(slots)) != VF2_OK ||
        vf2_model2a_read_u32(m, 0x00500098u, &seed) != VF2_OK) {
        return 0;
    }
    for (i = 0u; i < 4u; ++i) {
        uint32_t timer = 0u;
        if (vf2_model2a_read_u32(m, 0x00f00000u + i * 4u, &timer) != VF2_OK) {
            return 0;
        }
        increment += timer << (4u + i * 4u);
    }
    for (i = 0u; i < 64u; ++i) {
        uint32_t pick = 0u;
        seed += increment;
        pick = (seed >> 4u) & 0xffu;
        if (pick < 4u && slots[pick] == 0xffu) slots[pick] = 0u;
        if ((slots[0] | slots[2]) == 0xffu) return 1;
        slots[pick == 0u ? 0u : 2u] = 0xffu;
    }
    return 0;
}

/* Type 0/1 alternates the display templates associated with each slot. */
static void effect_repeat_row(fr_ctx *x, uint32_t destination, uint32_t source,
                              uint32_t rows, uint32_t bytes,
                              uint32_t row_cost, uint32_t setup_cost)
{
    uint32_t row = 0u;
    for (row = 0u; row < rows && x->status == VF2_OK; ++row) {
        uint32_t column = 0u;
        for (column = 0u; column < bytes; column += 2u) {
            fr_stos(x, destination + row * 32u + column, fr_ldos(x, source + column));
        }
    }
    fr_n(x, setup_cost + (uint64_t)rows * row_cost);
}

static void effect_draw(fr_ctx *x, uint32_t slot, uint32_t variant)
{
    fr_n(x, slot < 2u ? 3u : slot == 2u ? 2u : 1u);
    if (slot == 0u) {
        effect_repeat_row(x, 0x01800760u, variant ? 0x24c8cu : 0x24c6cu,
                          37u, 32u, 7u, 4u);
        effect_repeat_row(x, 0x01800c82u, variant ? 0x24c96u : 0x24c76u,
                          12u, 8u, 7u, 8u);
        effect_repeat_row(x, 0x01800e02u, variant ? 0x24c98u : 0x24c78u,
                          6u, 8u, 7u, 8u);
    } else if (slot == 1u) {
        const uint32_t flags = fr_ld(x, 0x00503048u);
        fr_st(x, 0x00503048u, variant ? flags & ~2u : flags | 2u);
        fr_n(x, 3u);
        effect_repeat_row(x, 0x01800c8au, variant ? 0x24cd6u : 0x24cb6u,
                          12u, 22u, 6u, 7u);
        effect_repeat_row(x, 0x01800e0cu, variant ? 0x24d18u : 0x24cf8u,
                          6u, 22u, 6u, 7u);
    } else if (slot == 2u) {
        uint32_t column = 0u;
        const uint32_t art = variant ? 0x02aa85e6u : 0x02aa8346u;
        if (variant) fr_n(x, 1u);
        for (column = 0u; column < 8u; ++column) {
            const uint32_t cached = fr_ldob(x, SC_COLUMNS + 24u + column);
            fr_n(x, 2u);
            if (cached == 24u + column) {
                FR_G(x, 9) = 0x01004460u + column * 4u;
                FR_G(x, 0) = art + column * 0x54u;
                fr_n(x, 2u);
                fr_call(x, 0x8f1cu, fr_put_block_8f1c);
            }
        }
    } else {
        const uint32_t target = fr_ld(x, SC_FIGHTER) + 0xdfu;
        const uint32_t flags = fr_ld(x, target);
        fr_st(x, target, variant ? flags & ~1u : flags | 1u);
        fr_n(x, 4u);
    }
    fr_n(x, 1u); /* Branch to the common counter increment. */
}

static void hook_effects_2468c(fr_ctx *x)
{
    uint32_t attempt = 0u;
    uint32_t slot = 0u;

    fr_stos(x, SC_LAYER_Y, FR_G(x, 0));
    fr_n(x, 1u);
    for (attempt = 0u; attempt < 64u && x->status == VF2_OK; ++attempt) {
        uint32_t pick = 0u;
        fr_call(x, 0x94d0u, fr_random_94d0);
        FR_G(x, 0) &= 0xffu;
        pick = FR_G(x, 0);
        fr_n(x, 3u);
        for (slot = 0u; slot < 4u; ++slot) {
            fr_n(x, 1u);
            if (pick == slot) {
                fr_n(x, 3u);
                if (fr_ldob(x, 0x00503040u + slot) == 0xffu) {
                    fr_stob(x, 0x00503040u + slot, 0u);
                    fr_n(x, 3u);
                    break;
                }
            }
            fr_n(x, slot == 3u ? 1u : 3u);
        }
        fr_n(x, 5u);
        if ((fr_ldob(x, 0x00503040u) | fr_ldob(x, 0x00503042u)) == 0xffu) {
            break;
        }
        fr_stob(x, pick == 0u ? 0x00503040u : 0x00503042u, 0xffu);
        fr_n(x, 4u);
    }
    if (attempt == 64u) {
        fr_unsupported(x);
        return;
    }

    fr_n(x, 1u);
    for (slot = 0u; slot < 4u && x->status == VF2_OK; ++slot) {
        const uint32_t pointer = 0x00503040u + slot;
        const uint32_t age = fr_ldob(x, pointer);
        fr_n(x, 3u);
        if (age != 0xffu) {
            const uint32_t action = fr_ldob(x, 0x24d70u + age);
            fr_n(x, action == 0u ? 2u : 3u);
            if (action < 2u) {
                effect_draw(x, slot, action);
                fr_stob(x, pointer, age + 1u);
                fr_n(x, 3u);
            } else if (action == 0xffu) {
                fr_stob(x, pointer, 0xffu);
                fr_n(x, 5u);
            } else {
                fr_stob(x, pointer, age + 1u);
                fr_n(x, 6u);
            }
        }
        fr_n(x, slot == 3u ? 1u : 3u);
    }
    fr_cc(x, VF2_I960_COMPARE_EQUAL);
}

int fr_stage_scroll_supported(vf2_model2a *m)
{
    uint8_t stage = 0u;
    uint32_t hook = 0u;

    if (vf2_model2a_read(m, SC_STAGE, &stage, 1u) != VF2_OK) {
        return 0;
    }
    /* 0x24568 stores 0x500064 into the cache before the hook reads it. */
    if (vf2_model2a_read_u32(m, SC_HOOKS + ((uint32_t)stage << 5u), &hook) !=
        VF2_OK) {
        return 0;
    }
    return hook == SC_HOOK_STORE_A || hook == SC_HOOK_STORE_B ||
           (hook == SC_HOOK_EFFECTS && scroll_effect_plan(m));
}

void fr_stage_scroll_24534(fr_ctx *x)
{
    uint32_t stage = 0u;
    uint32_t fighter = 0u;
    uint32_t old_x = 0u;
    uint32_t old_y = 0u;
    uint32_t g0 = 0u;
    uint32_t g1 = 0u;
    uint32_t g2 = 0u;
    uint32_t g4 = 0u;
    uint32_t count = 0u;
    uint32_t record = 0u;
    uint32_t hook = 0u;

    fr_n(x, 2u);
    if (fr_bit(x, 14u, fr_ld(x, SC_FLAGS))) {
        return;
    }
    fr_n(x, 2u);
    fr_cmpo(x, 0u, fr_ldob(x, SC_LOADED));
    if (x->cpu->compare_result == VF2_I960_COMPARE_EQUAL) {
        return;
    }

    /* 0x2454c: keep the stage cache current. */
    stage = fr_ldob(x, SC_STAGE);
    fr_cmpo(x, stage, fr_ldob(x, SC_STAGE_CACHE));
    fr_n(x, 3u);
    if (x->cpu->compare_result != VF2_I960_COMPARE_EQUAL) {
        fr_stob(x, SC_STAGE_CACHE, stage);
        fr_n(x, 1u);
    }

    /* 0x24568: shift the scroll history by one frame. */
    fighter = fr_ld(x, SC_FIGHTER);
    old_x = fr_ldis(x, UINT32_C(0x00503010));
    fr_stos(x, UINT32_C(0x00503010), fr_ldis(x, UINT32_C(0x0050300c)));
    fr_stos(x, UINT32_C(0x0050300c), fr_ldis(x, fighter + 0x24u));
    old_y = fr_ldos(x, UINT32_C(0x00503012));
    fr_stos(x, UINT32_C(0x00503012), fr_ldos(x, UINT32_C(0x0050300e)));
    fr_stos(x, UINT32_C(0x0050300e), fr_ldos(x, fighter + 0x26u));
    fr_n(x, 11u);

    /* 0x245b8: horizontal offset (g4, g6) and vertical offset (g0). */
    g4 = (old_x - 736u) >> 4u;
    FR_G(x, 6) = g4;
    g4 = (0u - g4) & 0x3ffu;
    g1 = ((~old_y + 1u) << 16u) >> 16u;
    g0 = ((0u - (g1 >> 4u)) << 23u) >> 23u;
    g1 >>= 8u;
    g2 = g1;
    g1 = g2 & 31u;
    fr_n(x, 7u + 14u);

    /* 0x2460c: 32 slots, refreshing those that show another column. */
    FR_G(x, 0) = g0;
    for (count = 32u; count >= 1u; --count) {
        const uint32_t shown = fr_ldob(x, SC_COLUMNS + g1);

        fr_cmpo(x, shown, g2);
        fr_n(x, 2u);
        if (shown != g2) {
            FR_G(x, 1) = g1;
            FR_G(x, 2) = g2;
            fr_call(x, UINT32_C(0x00024f3c), column_copy_24f3c);
        }
        g2 = (g2 + 1u) & 0xffu;
        g1 = g2 & 31u;
        fr_cmpo(x, 1u, count);
        fr_n(x, 5u);
        if (count == 1u) {
            break;
        }
    }
    FR_G(x, 1) = g1;
    FR_G(x, 2) = g2;

    /* 0x24630: the horizontal offset keeps 0x100a00c's top bit. */
    g4 += UINT32_C(0x2000) + (fr_ldob(x, UINT32_C(0x0050303e)) << 3u);
    g4 |= (fr_ldos(x, SC_LAYER_X) >> 15u) << 15u;
    fr_stos(x, SC_LAYER_X, g4);
    FR_G(x, 4) = g4;
    fr_n(x, 10u);

    /* 0x24664: the stage's vblank hook. */
    record = fr_ldob(x, SC_STAGE_CACHE) << 5u;
    hook = fr_ld(x, SC_HOOKS + record);
    fr_n(x, 3u);
    if (hook == SC_HOOK_STORE_A || hook == SC_HOOK_STORE_B) {
        fr_call(x, hook, hook_store_y);
    } else if (hook == SC_HOOK_EFFECTS) {
        fr_call(x, hook, hook_effects_2468c);
    } else {
        fr_unsupported(x);
    }
}

vf2_status fr_stage_scroll_entered(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    return fr_run_entered(m, cpu, fr_stage_scroll_24534);
}
