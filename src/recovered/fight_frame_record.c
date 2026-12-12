/* The fight recorder task that the fight start (round phase 8, 0xdf60)
 * points descriptor 0x50085c at.
 *
 * Its first run (0x3a728) saves the 0x50a014..0x50a01c words into
 * 0x50013c..0x500144, clears the block's frame index (+0x6c) and moves
 * the descriptor on to 0x3a76c, which it then runs every frame: unless
 * 0x508000 bit 5 is set, it stores a 0x30-byte record of each fighter
 * (the 0x3a7c0 leaf, reached with bal) into the 170-entry ring at
 * 0x535000 (0x60 bytes per frame) and steps the index. The replay side
 * (0x3a824 on) is not translated. */
#include "fight_frame_internal.h"

#define RECORD_ENTRY UINT32_C(0x0003a728)
#define RECORD_BODY UINT32_C(0x0003a76c)
#define RECORD_RING UINT32_C(0x00535000)
#define RECORD_LAST 0xa9u

/* 0x3a7c0 (bal leaf, returns with bx (g14)): fighter r3 into record r4.
 * The fighter's +0x504078 voice pair is moved into the record and
 * cleared. */
static void record_fighter(fr_ctx *x, uint32_t fighter, uint32_t record)
{
    uint32_t slot = 0u;
    uint32_t i = 0u;

    fr_st(x, record, fr_ld(x, fighter));
    for (i = 0u; i < 3u; ++i) {
        fr_st(x, record + 0x04u + 4u * i, fr_ld(x, fighter + 0x18u + 4u * i));
    }
    fr_st(x, record + 0x10u, fr_ld(x, fighter + 0x1a4u));
    fr_stos(x, record + 0x20u, fr_ldos(x, fighter + 0x26u));
    fr_stos(x, record + 0x22u, fr_ldos(x, fighter + 0x1a8u));
    fr_stos(x, record + 0x24u, fr_ldos(x, fighter + 0x1aau));
    fr_st(x, record + 0x1cu, fr_ld(x, fighter + 0x714u));
    fr_st(x, record + 0x28u, fr_ld(x, fighter + 0x650u));
    slot = UINT32_C(0x00504078) + 4u * fr_ldob(x, fighter + 0x04u);
    fr_st(x, record + 0x14u, fr_ld(x, slot));
    fr_st(x, record + 0x18u, fr_ld(x, slot + 4u));
    fr_st(x, slot, 0u);
    fr_st(x, slot + 4u, 0u);
    fr_n(x, 23u);
}

/* 0x3a76c */
static void record_body(fr_ctx *x)
{
    const uint32_t block = FR_G(x, 13);
    uint32_t index = 0u;
    uint32_t record = 0u;

    fr_n(x, 2u);
    if (fr_bit(x, 5u, fr_ld(x, UINT32_C(0x00508000)))) {
        return;
    }
    index = fr_ld(x, block + 0x6cu);
    record = RECORD_RING + index * 0x60u;
    fr_n(x, 6u);
    FR_G(x, 14) = RECORD_BODY + 0x2cu;
    record_fighter(x, fr_ld(x, UINT32_C(0x00500804)), record);
    fr_n(x, 3u);
    FR_G(x, 14) = RECORD_BODY + 0x3cu;
    record_fighter(x, fr_ld(x, UINT32_C(0x00500808)), record + 0x30u);
    index += 1u;
    fr_n(x, 3u);
    fr_cmpo(x, index, RECORD_LAST);
    if (index > RECORD_LAST) {
        index = 0u;
        fr_n(x, 1u);
    }
    fr_st(x, block + 0x6cu, index);
    fr_n(x, 1u);
}

void fr_record_task(fr_ctx *x)
{
    if (x->cpu->ip == RECORD_ENTRY) {
        const uint32_t block = FR_G(x, 13);

        fr_st(x, UINT32_C(0x0050013c), fr_ld(x, UINT32_C(0x0050a014)));
        fr_st(x, UINT32_C(0x00500140), fr_ld(x, UINT32_C(0x0050a018)));
        fr_st(x, UINT32_C(0x00500144), fr_ld(x, UINT32_C(0x0050a01c)));
        fr_st(x, block + 0x6cu, 0u);
        fr_st(x, block + 0x0cu, RECORD_BODY);
        fr_n(x, 10u);
    }
    record_body(x);
}

int fr_record_task_supported(fr_ctx *x)
{
    const uint32_t ip = x->cpu->ip;

    return ip == RECORD_ENTRY || ip == RECORD_BODY;
}

vf2_status fr_record_task_run(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    return fr_run_entered(m, cpu, fr_record_task);
}
