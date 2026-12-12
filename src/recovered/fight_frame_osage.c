/* The fighters' hair task: osage_init (0x640f4), which a fight starts once
 * per fighter, and osage_dsp (0x6428c), which it then runs every frame.
 *
 * Each fighter's task (g13) points at its fighter (+0x40), at a script of
 * hair records in ROM (+0x44) and at a work buffer (+0x48, +0x4c its size).
 * osage_dsp walks the script twice. First it copies every record's kind
 * into the buffer and hands the record to a setup routine that loads the
 * coprocessor (the root joint, a collision capsule, extras, a hanging
 * point, a hair strand). Then it starts the coprocessor's hair program on
 * the buffer and walks the records again as the replies come back,
 * queueing each strand that is on screen for display.
 *
 * The coprocessor is an external device here: the native code issues the
 * same FIFO and port accesses in the same order, and the replies come from
 * the machine. Instruction counts follow the ROM's basic blocks. */
#include "fight_frame_internal.h"

#define RING_INDEX UINT32_C(0x005001e4)
#define RING_BASE UINT32_C(0x0090e000)
#define LIGHT_LIST UINT32_C(0x0050e400)
#define LIGHT_FIRST UINT32_C(0x0050e404)
#define LIST_SLOTS UINT32_C(0x00501804)
#define MIRROR_SLOT UINT32_C(0x00501834)
#define SIGN UINT32_C(0x80000000)

/* The ROM's size table at 0x640c0: the bytes each record kind takes in
 * the script and in the buffer after its kind word. */
static const uint32_t script_sizes[6] = { 0u, 0x20u, 0x3cu, 0x8u, 0x14u, 0x40u };
static const uint32_t buffer_sizes[6] = { 0u, 0x90u, 0x78u, 0x8u, 0xcu, 0x2cu };

static uint32_t task_flags(fr_ctx *x)
{
    return fr_ld(x, FR_G(x, 13));
}

/* ld (g13); setbit/clrbit; st (g13): three instructions, counted by the
 * caller. */
static void task_set(fr_ctx *x, unsigned bit)
{
    fr_st(x, FR_G(x, 13), task_flags(x) | (UINT32_C(1) << bit));
}

static void task_clear(fr_ctx *x, unsigned bit)
{
    fr_st(x, FR_G(x, 13), task_flags(x) & ~(UINT32_C(1) << bit));
}

static uint32_t fifo_address(fr_ctx *x)
{
    return FR_G(x, 11) + FR_G(x, 12);
}

/* stt/ldt on the FIFO touch three consecutive words. */
static void fifo_store3(fr_ctx *x, const uint32_t v[3])
{
    const uint32_t port = fifo_address(x);

    fr_st(x, port, v[0]);
    fr_st(x, port + 4u, v[1]);
    fr_st(x, port + 8u, v[2]);
}

static void fifo_load3(fr_ctx *x, uint32_t v[3])
{
    const uint32_t port = fifo_address(x);

    v[0] = fr_ld(x, port);
    v[1] = fr_ld(x, port + 4u);
    v[2] = fr_ld(x, port + 8u);
}

static void store3(fr_ctx *x, uint32_t address, uint32_t a, uint32_t b, uint32_t c)
{
    fr_st(x, address, a);
    fr_st(x, address + 4u, b);
    fr_st(x, address + 8u, c);
}

static void load3(fr_ctx *x, uint32_t address, uint32_t v[3])
{
    v[0] = fr_ld(x, address);
    v[1] = fr_ld(x, address + 4u);
    v[2] = fr_ld(x, address + 8u);
}

/* 0x14802929: three words in, three back. */
static void point_trans(fr_ctx *x, uint32_t a, uint32_t b, uint32_t c, uint32_t out[3])
{
    fr_fifo(x, UINT32_C(0x14802929));
    fr_fifo(x, a);
    fr_fifo(x, b);
    fr_fifo(x, c);
    out[0] = fr_fifo_read(x);
    out[1] = fr_fifo_read(x);
    out[2] = fr_fifo_read(x);
}

static void point_trans_g(fr_ctx *x, unsigned first)
{
    uint32_t out[3];

    point_trans(x, FR_G(x, first), FR_G(x, first + 1u), FR_G(x, first + 2u), out);
    FR_G(x, first) = out[0];
    FR_G(x, first + 1u) = out[1];
    FR_G(x, first + 2u) = out[2];
}

/* A joint's matrix from the fighter's skeleton: the command, the
 * fighter's index and the joint times twelve. */
static void joint_matrix(fr_ctx *x, uint32_t command, uint32_t joint)
{
    fr_fifo(x, command);
    fr_fifo(x, fr_ldob(x, FR_G(x, 7) + 4u));
    fr_fifo(x, joint * 12u);
}

/* Twelve FIFO replies stored word by word from `to`. */
static void fifo_matrix_to(fr_ctx *x, uint32_t to)
{
    unsigned index = 0u;

    for (index = 0u; index < 12u; ++index) {
        fr_st(x, to + index * 4u, fr_fifo_read(x));
    }
}

/* ldl 0xf00008 and the ROM's conversion of the free-running timer. */
static uint32_t timer_ticks(fr_ctx *x)
{
    uint32_t count = 0u;

    (void)fr_ld(x, UINT32_C(0x00f00008));
    count = fr_ld(x, UINT32_C(0x00f0000c)) & UINT32_C(0x000fffff);
    count = UINT32_C(0x000fffff) - count;
    count -= 18u;
    return count / 25u;
}

static void list_slot_link(fr_ctx *x, uint32_t slot)
{
    const uint32_t link = fr_ld(x, slot + 4u);
    const uint32_t base = fr_ld(x, FR_G(x, 10) + 0x2008u);

    fr_cmpo(x, 0u, link);
    if (link == 0u) {
        fr_st(x, slot, base);
    } else {
        fr_st(x, link + UINT32_C(0x00900000), base | SIGN);
    }
}

/* Closes the list opened at `slot` and links the port's next list. */
static void list_slot_close(fr_ctx *x, uint32_t slot)
{
    const uint32_t first = fr_ld(x, slot);
    uint32_t base = fr_ld(x, FR_G(x, 10) + 0x2008u);
    uint32_t previous = 0u;

    fr_st(x, slot + 4u, base);
    fr_st(x, FR_G(x, 10), first | SIGN);
    base = fr_ld(x, FR_G(x, 10) + 0x2008u);
    previous = fr_ld(x, UINT32_C(0x00501800));
    fr_st(x, previous + UINT32_C(0x00900000), base | SIGN);
}

static void list_start(fr_ctx *x)
{
    const uint32_t base = fr_ld(x, FR_G(x, 10) + 0x2008u);

    fr_st(x, FR_G(x, 10), FR_G(x, 10));
    fr_st(x, UINT32_C(0x00501800), base);
}

/* 0x7dc4 set_obj_fifo: twelve coprocessor replies (an object's matrix)
 * always come off the FIFO. Unless g2 is 1, the polygon budget is spent,
 * the matrix's first scale is past 1 or its depth is under 0.2, they go
 * to the display port and to the list at g3, and set_obj's second half
 * queues object g0. */
void fr_set_obj_fifo_7dc4(fr_ctx *x)
{
    const uint32_t port = fifo_address(x);
    uint32_t matrix[12];
    uint32_t used = 0u;
    unsigned index = 0u;

    for (index = 0u; index < 12u; ++index) {
        matrix[index] = fr_ld(x, port + (index & 3u) * 4u);
    }
    fr_cmpo(x, 1u, FR_G(x, 2));
    fr_n(x, 4u);
    if (FR_G(x, 2) == 1u) {
        return;
    }
    FR_G(x, 2) = fr_ld(x, UINT32_C(0x00501018));
    used = fr_ld(x, UINT32_C(0x0050101c));
    fr_cmpo(x, used, FR_G(x, 2));
    fr_n(x, 3u);
    if (used > FR_G(x, 2)) {
        return;
    }
    FR_G(x, 4) = matrix[0] & ~SIGN;
    fr_cmpo(x, UINT32_C(0x3f800000), FR_G(x, 4));
    fr_n(x, 4u);
    if (UINT32_C(0x3f800000) < FR_G(x, 4)) {
        return;
    }
    FR_G(x, 4) = matrix[11] & ~SIGN;
    fr_cmpo(x, UINT32_C(0x3e4ccccd), FR_G(x, 4));
    fr_n(x, 4u);
    if (UINT32_C(0x3e4ccccd) > FR_G(x, 4)) {
        return;
    }
    fr_st(x, FR_G(x, 10) + 0xb0u, 0u);
    for (index = 0u; index < 12u; ++index) {
        fr_st(x, FR_G(x, 10) + FR_G(x, 12) + (index & 3u) * 4u, matrix[index]);
    }
    for (index = 0u; index < 12u; ++index) {
        fr_st(x, FR_G(x, 3) + index * 4u, matrix[index]);
    }
    FR_G(x, 3) += 48u;
    fr_n(x, 12u);
    fr_set_obj_tail_7ca4(x);
}

/* 0x655f8: the swing of the hair in the wind. Some stages set the wind's
 * strength (and bit 10, the stronger table); on the others only the
 * fighter the attract demo picked swings. Each frame advances the angle
 * at +0x130 and stores the push at +0x138..+0x140; a fighter that is
 * stunned (bit 4) or off the ground (bit 6) gets none. */
static void wind(fr_ctx *x)
{
    uint32_t stage = 0u;
    uint32_t strength = 0u;
    int set_strong = 0;
    int swings = 0;

    fr_n(x, 2u);
    if (fr_bit(x, 4u, task_flags(x))) {
        goto still;
    }
    fr_n(x, 2u);
    if (fr_bit(x, 6u, task_flags(x))) {
        goto still;
    }
    fr_st(x, FR_G(x, 13) + 0x134u, UINT32_C(0xf000));
    task_set(x, 10u);
    stage = fr_ldob(x, UINT32_C(0x00500064));
    fr_cmpo(x, 8u, stage);
    fr_n(x, 8u);
    if (stage == 8u) {
        strength = UINT32_C(0x7000);
        set_strong = 1;
    } else {
        fr_cmpo(x, 1u, stage);
        fr_n(x, 2u);
        if (stage != 1u) {
            fr_cmpo(x, 14u, stage);
            fr_n(x, 2u);
        }
        if (stage == 1u || stage == 14u) {
            strength = UINT32_C(0xf000);
            set_strong = 1;
        } else {
            fr_cmpo(x, 5u, stage);
            fr_n(x, 2u);
            if (stage == 5u) {
                strength = UINT32_C(0xc000);
            } else {
                fr_cmpo(x, 0u, stage);
                fr_n(x, 2u);
                if (stage == 0u) {
                    strength = UINT32_C(0x8000);
                }
            }
        }
    }
    if (strength != 0u) {
        fr_st(x, FR_G(x, 13) + 0x134u, strength);
        if (set_strong) {
            task_set(x, 10u);
        } else {
            task_clear(x, 10u);
        }
        fr_n(x, 6u);
    } else {
        uint32_t mode = 0u;
        uint32_t demo = 0u;
        uint32_t own = 0u;
        uint32_t state = 0u;

        fr_n(x, 1u);
        mode = fr_ldob(x, UINT32_C(0x00500031));
        fr_n(x, 3u);
        if (!fr_bit(x, mode, UINT32_C(0x00030000))) {
            goto still;
        }
        demo = fr_ldob(x, UINT32_C(0x00500065));
        own = fr_ldob(x, FR_G(x, 7) + 4u);
        fr_cmpo(x, demo, own);
        fr_n(x, 3u);
        if (demo != own) {
            goto still;
        }
        state = fr_ldob(x, FR_G(x, 7) + 0x1b1u);
        fr_cmpo(x, 1u, state);
        fr_n(x, 2u);
        if (state == 1u) {
            goto still;
        }
    }
    swings = 1;

still:
    if (swings) {
        uint32_t table = 0u;
        uint32_t angle = 0u;
        uint32_t step = 0u;
        uint32_t power = 0u;
        uint32_t cosine = 0u;
        uint32_t sine = 0u;
        uint32_t push = 0u;

        task_set(x, 9u);
        table = fr_ld(x, UINT32_C(0x000654e0) +
                             fr_ldob(x, FR_G(x, 7) + 0x1b0u) * 4u);
        fr_n(x, 7u);
        if (!fr_bit(x, 10u, task_flags(x))) {
            table += 8u;
            fr_n(x, 1u);
        }
        FR_G(x, 0) = fr_ldos(x, table);
        FR_G(x, 2) = fr_ld(x, table + 4u);
        angle = fr_ld(x, FR_G(x, 13) + 0x130u) + FR_G(x, 0);
        fr_st(x, FR_G(x, 13) + 0x130u, angle);
        fr_fifo(x, UINT32_C(0x10802121));
        fr_fifo(x, angle);
        step = fr_fifo_read(x);
        step = fr_addr(step, UINT32_C(0x40000000));
        power = fr_mulr(FR_G(x, 2), step);
        power = fr_mulr(power, fr_ld(x, UINT32_C(0x0050a000)));
        strength = fr_ld(x, FR_G(x, 13) + 0x134u);
        fr_fifo(x, UINT32_C(0x12802525));
        fr_fifo(x, strength);
        fr_fifo(x, power);
        cosine = fr_fifo_read(x);
        fr_fifo(x, UINT32_C(0x12002424));
        fr_fifo(x, strength);
        fr_fifo(x, power);
        sine = fr_fifo_read(x);
        push = fr_ld(x, UINT32_C(0x0050a000));
        fr_cmpr(x, power, push);
        fr_n(x, 28u);
        if (x->cpu->compare_result != VF2_I960_COMPARE_GREATER) {
            push = power;
            fr_n(x, 1u);
        }
        store3(x, FR_G(x, 13) + 0x138u, cosine, push, sine);
        fr_n(x, 2u);
        return;
    }
    task_clear(x, 9u);
    fr_st(x, FR_G(x, 13) + 0x130u, 0u);
    store3(x, FR_G(x, 13) + 0x138u, 0u, 0u, 0u);
    fr_n(x, 9u);
}

/* 0x64864 os_set_matrix: the hair's root joint. Loads the joint's matrix,
 * applies up to three rotations and an offset from the record, keeps the
 * root's height at +0xf4, pushes the root by the wind, and fills the
 * buffer with the joint matrix (+0), the root's last two frames (+0x30)
 * and the pushed root (+0x60), keeping a history of frames from +0x54. */
static void set_matrix(fr_ctx *x)
{
    static const uint32_t rotations[3] = {
        UINT32_C(0x37006e6e), UINT32_C(0x36806d6d), UINT32_C(0x36006c6c)
    };
    const uint32_t script = FR_G(x, 9);
    const uint32_t buffer = FR_G(x, 8);
    uint32_t joint = 0u;
    uint32_t index = 0u;
    uint32_t history = 0u;
    uint32_t slot = 0u;
    uint32_t push = 0u;
    uint32_t words[3];
    unsigned axis = 0u;
    unsigned row = 0u;

    fr_fifo(x, UINT32_C(0x00800101));
    joint = fr_ld(x, script);
    joint_matrix(x, UINT32_C(0x1b003636), joint);
    FR_G(x, 0) = fr_ld(x, script + 4u);
    FR_G(x, 1) = fr_ld(x, script + 8u);
    FR_G(x, 2) = fr_ld(x, script + 12u);
    fr_n(x, 11u);
    for (axis = 0u; axis < 3u; ++axis) {
        const uint32_t angle = FR_G(x, axis);
        if (axis != 0u) {
            fr_n(x, 1u);
        }
        fr_cmpi(x, 0u, angle);
        if (angle != 0u) {
            index = fr_ld(x, RING_INDEX);
            fr_st(x, RING_BASE + index, angle);
            fr_stob(x, RING_INDEX, index + 4u);
            fr_fifo(x, rotations[axis]);
            fr_n(x, 6u);
        }
    }
    load3(x, script + 0x10u, words);
    FR_G(x, 0) = words[0];
    FR_G(x, 1) = words[1];
    FR_G(x, 2) = words[2];
    index = fr_ld(x, RING_INDEX);
    fr_st(x, RING_BASE + index, FR_G(x, 0));
    index = (index + 4u) & ~UINT32_C(0x100);
    fr_st(x, RING_BASE + index, FR_G(x, 1));
    index = (index + 4u) & ~UINT32_C(0x100);
    fr_st(x, RING_BASE + index, FR_G(x, 2));
    fr_stob(x, RING_INDEX, index + 4u);
    fr_fifo(x, UINT32_C(0x37806f6f));
    fr_fifo(x, UINT32_C(0x21804343));
    fr_fifo(x, 0u);
    fr_fifo(x, UINT32_C(0x07800f0f));
    FR_G(x, 0) = fr_fifo_read(x);
    FR_G(x, 1) = fr_fifo_read(x);
    FR_G(x, 2) = fr_fifo_read(x);
    FR_G(x, 1) ^= SIGN;
    FR_G(x, 0) = fr_ld(x, FR_G(x, 13) + 0xe4u);
    FR_G(x, 1) = fr_addr(FR_G(x, 1), FR_G(x, 0));
    fr_st(x, FR_G(x, 13) + 0xf4u, FR_G(x, 1));
    fr_fifo(x, UINT32_C(0x06000c0c));
    fr_fifo(x, UINT32_C(0x09801313));
    fr_fifo(x, UINT32_C(0x09801313));
    fr_fifo(x, UINT32_C(0x09801313));
    (void)fr_fifo_read(x);
    fr_fifo(x, UINT32_C(0x21804343));
    fr_fifo(x, 1u);
    load3(x, FR_G(x, 13) + 0x138u, words);
    FR_G(x, 4) = words[0];
    FR_G(x, 5) = words[1];
    FR_G(x, 6) = words[2];
    push = fr_ld(x, UINT32_C(0x0050a000));
    push = fr_mulr(fr_ld(x, script + 0x1cu), push ^ SIGN);
    FR_G(x, 5) = fr_addr(FR_G(x, 5), push);
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x06800d0d));
    point_trans_g(x, 4u);
    fr_n(x, 57u);
    if (fr_bit(x, 0u, task_flags(x))) {
        store3(x, FR_G(x, 13) + 0x114u, FR_G(x, 4), FR_G(x, 5), FR_G(x, 6));
        fr_n(x, 1u);
    }
    fr_fifo(x, UINT32_C(0x2b805757));
    FR_G(x, 0) = fr_fifo_read(x);
    FR_G(x, 1) = fr_fifo_read(x);
    FR_G(x, 2) = fr_fifo_read(x);
    store3(x, FR_G(x, 13) + 0xe8u, FR_G(x, 0), FR_G(x, 1), FR_G(x, 2));
    fr_fifo(x, UINT32_C(0x01000202));
    history = fr_ld(x, FR_G(x, 13) + 0x50u);
    fr_n(x, 11u);
    if (fr_bit(x, 0u, task_flags(x))) {
        fr_fifo(x, UINT32_C(0x01800303));
        fr_n(x, 3u);
    } else {
        fr_fifo(x, UINT32_C(0x05800b0b));
        slot = FR_G(x, 13) + history;
        for (row = 0u; row < 4u; ++row) {
            load3(x, slot + row * 12u, words);
            fifo_store3(x, words);
        }
        fr_n(x, 11u);
    }
    fr_fifo(x, UINT32_C(0x02800505));
    fifo_matrix_to(x, buffer + 0x30u);
    fr_fifo(x, UINT32_C(0x07000e0e));
    fr_fifo(x, FR_G(x, 4));
    fr_fifo(x, FR_G(x, 5));
    fr_fifo(x, FR_G(x, 6));
    fr_fifo(x, UINT32_C(0x02800505));
    fifo_matrix_to(x, buffer + 0x60u);
    fr_fifo(x, UINT32_C(0x22004444));
    fr_fifo(x, 0u);
    fr_fifo(x, UINT32_C(0x02800505));
    slot = FR_G(x, 13) + history;
    for (row = 0u; row < 4u; ++row) {
        fifo_load3(x, words);
        store3(x, slot + row * 12u, words[0], words[1], words[2]);
    }
    fr_st(x, FR_G(x, 13) + 0x50u, history + 0x30u);
    fr_fifo(x, UINT32_C(0x01000202));
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x22804545));
    fr_fifo(x, 0u);
    fr_fifo(x, UINT32_C(0x02800505));
    fifo_matrix_to(x, buffer);
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 113u);
}

/* One end of a capsule: the cosine and sine of its angle and its radius
 * times the cosine (os_set_coli's first frame). */
static void capsule_end(fr_ctx *x, uint32_t buffer, uint32_t angle, uint32_t to)
{
    fr_fifo(x, UINT32_C(0x11002222));
    fr_fifo(x, angle);
    fr_st(x, buffer + to, fr_fifo_read(x));
    fr_fifo(x, UINT32_C(0x10802121));
    fr_fifo(x, angle);
    fr_st(x, buffer + to + 4u, fr_fifo_read(x));
    {
        const uint32_t a = fr_ld(x, buffer + to);
        const uint32_t b = fr_ld(x, buffer + 0x38u);
        fr_st(x, buffer + to + 8u, fr_mulr(a, b));
    }
}

/* One plane of a capsule, projected through the second joint. */
static void capsule_plane(fr_ctx *x, uint32_t buffer, uint32_t script,
                          uint32_t angle_at, uint32_t height_at,
                          uint32_t plane_at, uint32_t end_at,
                          uint32_t slope_at, uint32_t ax, uint32_t az)
{
    uint32_t r4 = 0u;
    uint32_t r5 = 0u;
    uint32_t r6 = 0u;
    uint32_t r8 = 0u;
    uint32_t r9 = 0u;
    uint32_t r10 = 0u;
    uint32_t inner = 0u;
    const uint32_t angle = fr_ld(x, script + angle_at);

    fr_fifo(x, UINT32_C(0x2d805b5b));
    fr_fifo(x, angle);
    fr_fifo(x, FR_G(x, 4));
    fr_fifo(x, FR_G(x, 5));
    r4 = fr_fifo_read(x);
    r5 = fr_fifo_read(x);
    fr_fifo(x, UINT32_C(0x2c805959));
    fr_fifo(x, r4);
    fr_fifo(x, ax);
    fr_fifo(x, r5);
    fr_fifo(x, az);
    inner = fr_fifo_read(x);
    r6 = fr_ld(x, script + height_at);
    r6 = fr_addr(inner, r6);
    store3(x, buffer + plane_at, r4, r5, r6);
    r8 = fr_ld(x, buffer + end_at);
    r9 = fr_ld(x, buffer + end_at + 4u);
    r10 = fr_ld(x, buffer + end_at + 8u);
    FR_G(x, 0) = fr_mulr(r10, r4);
    FR_G(x, 1) = fr_mulr(r6, r8);
    FR_G(x, 2) = fr_mulr(r9, r4);
    FR_G(x, 3) = fr_mulr(r5, r8);
    FR_G(x, 0) = fr_subr(FR_G(x, 0), FR_G(x, 1));
    FR_G(x, 2) = fr_subr(FR_G(x, 2), FR_G(x, 3));
    fr_st(x, buffer + slope_at, fr_divr(FR_G(x, 2), FR_G(x, 0)));
}

/* 0x64e5c os_set_coli: a collision capsule between two points of a joint,
 * with two planes seen from a second joint. Its radii and end angles are
 * worked out on the first frame only. */
static void set_coli(fr_ctx *x)
{
    const uint32_t script = FR_G(x, 9);
    const uint32_t buffer = FR_G(x, 8);
    uint32_t joint = 0u;
    uint32_t value = 0u;
    uint32_t a[3];
    uint32_t b[3];
    uint32_t ax = 0u;
    uint32_t az = 0u;

    fr_n(x, 2u);
    if (fr_bit(x, 0u, task_flags(x))) {
        static const uint32_t radii[3][2] = {
            { 0x0cu, 0x1cu }, { 0x18u, 0x30u }, { 0x1cu, 0x38u }
        };
        unsigned index = 0u;

        for (index = 0u; index < 3u; ++index) {
            value = fr_ld(x, script + radii[index][0]);
            fr_st(x, buffer + radii[index][1], value);
            fr_st(x, buffer + radii[index][1] + 4u, fr_mulr(value, value));
        }
        capsule_end(x, buffer, fr_ld(x, script + 0x20u) - UINT32_C(0x4000), 0x40u);
        capsule_end(x, buffer, fr_ld(x, script + 0x24u) + UINT32_C(0x4000), 0x4cu);
        value = fr_ld(x, buffer + 0x54u);
        fr_st(x, buffer + 0x54u, value ^ SIGN);
        fr_n(x, 49u);
    }

    fr_fifo(x, UINT32_C(0x00800101));
    joint = fr_ld(x, script);
    joint_matrix(x, UINT32_C(0x1b003636), joint);
    a[0] = fr_ld(x, script + 4u);
    a[2] = fr_ld(x, script + 8u);
    point_trans(x, a[0], 0u, a[2], b);
    FR_G(x, 4) = b[0];
    FR_G(x, 5) = b[1];
    FR_G(x, 6) = b[2];
    a[0] = fr_ld(x, script + 0x10u);
    a[2] = fr_ld(x, script + 0x14u);
    point_trans(x, a[0], 0u, a[2], b);
    FR_G(x, 0) = b[0];
    FR_G(x, 1) = b[1];
    FR_G(x, 2) = b[2];
    fr_fifo(x, UINT32_C(0x22004444));
    fr_fifo(x, 1u);
    point_trans_g(x, 4u);
    store3(x, buffer + 0x10u, FR_G(x, 4), FR_G(x, 5), FR_G(x, 6));
    point_trans_g(x, 0u);
    store3(x, buffer + 0x24u, FR_G(x, 0), FR_G(x, 1), FR_G(x, 2));
    joint = fr_ld(x, script + 0x28u);
    joint_matrix(x, UINT32_C(0x1b803737), joint);
    fr_fifo(x, UINT32_C(0x2b005656));
    FR_G(x, 4) = fr_fifo_read(x);
    FR_G(x, 5) = fr_fifo_read(x);
    (void)fr_fifo_read(x);
    fr_fifo(x, UINT32_C(0x07800f0f));
    ax = fr_fifo_read(x);
    az = fr_fifo_read(x);
    (void)fr_fifo_read(x);
    fr_fifo(x, UINT32_C(0x2d005a5a));
    fr_fifo(x, FR_G(x, 4));
    fr_fifo(x, FR_G(x, 5));
    FR_G(x, 4) = fr_fifo_read(x);
    FR_G(x, 5) = fr_fifo_read(x);
    capsule_plane(x, buffer, script, 0x2cu, 0x30u, 0x60u, 0x40u, 0x58u, ax, az);
    capsule_plane(x, buffer, script, 0x34u, 0x38u, 0x6cu, 0x4cu, 0x5cu, ax, az);
    fr_fifo(x, UINT32_C(0x01000202));
    load3(x, FR_G(x, 13) + 0xe8u, a);
    value = fr_ld(x, FR_G(x, 13) + 0xf4u);
    store3(x, buffer, a[0], a[1], a[2]);
    fr_st(x, buffer + 0xcu, value);
    fr_n(x, 143u);
}

/* 0x64ca0 os_set_tsukene: the hanging point of a strand, by the record's
 * kind: 0 a point on a joint, 2 a point on a joint seen from another,
 * 3 a point in the hair root's space, 1 the last point again. */
static void set_tsukene(fr_ctx *x)
{
    const uint32_t script = FR_G(x, 9);
    const uint32_t kind = fr_ld(x, script);
    uint32_t joint = 0u;
    uint32_t words[3];

    (void)fr_ld(x, UINT32_C(0x00064cb0) + kind * 4u);
    fr_n(x, 3u);
    switch (kind) {
    case 0u:
        joint = fr_ld(x, script + 4u);
        fr_fifo(x, UINT32_C(0x00800101));
        joint_matrix(x, UINT32_C(0x1b003636), joint);
        load3(x, script + 8u, words);
        FR_G(x, 0) = words[0];
        FR_G(x, 1) = words[1];
        FR_G(x, 2) = words[2];
        point_trans_g(x, 0u);
        fr_fifo(x, UINT32_C(0x22004444));
        fr_fifo(x, 1u);
        point_trans_g(x, 0u);
        fr_fifo(x, UINT32_C(0x01000202));
        store3(x, FR_G(x, 13) + 0xfcu, FR_G(x, 0), FR_G(x, 1), FR_G(x, 2));
        fr_n(x, 34u);
        break;
    case 2u:
        joint = fr_ld(x, script + 4u);
        fr_fifo(x, UINT32_C(0x00800101));
        load3(x, script + 8u, words);
        FR_G(x, 0) = words[0];
        FR_G(x, 1) = words[1];
        FR_G(x, 2) = words[2];
        fr_fifo(x, UINT32_C(0x22004444));
        fr_fifo(x, 1u);
        joint_matrix(x, UINT32_C(0x1b803737), joint);
        point_trans_g(x, 0u);
        fr_fifo(x, UINT32_C(0x21804343));
        fr_fifo(x, 2u);
        fr_fifo(x, UINT32_C(0x01000202));
        store3(x, FR_G(x, 13) + 0xfcu, FR_G(x, 0), FR_G(x, 1), FR_G(x, 2));
        fr_n(x, 30u);
        break;
    case 3u:
        fr_fifo(x, UINT32_C(0x00800101));
        load3(x, script + 8u, words);
        FR_G(x, 0) = words[0];
        FR_G(x, 1) = words[1];
        FR_G(x, 2) = words[2];
        fr_fifo(x, UINT32_C(0x22004444));
        fr_fifo(x, 2u);
        point_trans_g(x, 0u);
        fr_fifo(x, UINT32_C(0x01000202));
        store3(x, FR_G(x, 13) + 0xfcu, FR_G(x, 0), FR_G(x, 1), FR_G(x, 2));
        fr_n(x, 19u);
        break;
    default:
        load3(x, FR_G(x, 13) + 0xfcu, words);
        FR_G(x, 0) = words[0];
        FR_G(x, 1) = words[1];
        FR_G(x, 2) = words[2];
        fr_n(x, 1u);
        break;
    }
    store3(x, FR_G(x, 8), FR_G(x, 0), FR_G(x, 1), FR_G(x, 2));
    store3(x, FR_G(x, 13) + 0x108u, FR_G(x, 0), FR_G(x, 1), FR_G(x, 2));
    fr_n(x, 2u);
}

/* 0x651bc os_set_osage: a hair strand. On the first frame it starts at
 * the hanging point, along the record's rest direction scaled to the
 * strand's length; later frames only give it the record's pull (the
 * second one in a pose, none off the ground), scaled by the frame's fall
 * step at +0x144. */
static void set_osage(fr_ctx *x)
{
    const uint32_t script = FR_G(x, 9);
    const uint32_t buffer = FR_G(x, 8);
    uint32_t r[3];
    uint32_t words[3];
    uint32_t flags = 0u;
    uint32_t fall = 0u;

    fr_n(x, 2u);
    if (fr_bit(x, 0u, task_flags(x))) {
        load3(x, FR_G(x, 13) + 0x114u, words);
        FR_G(x, 0) = words[0];
        FR_G(x, 1) = words[1];
        FR_G(x, 2) = words[2];
        load3(x, script + 0x28u, r);
        fr_fifo(x, UINT32_C(0x2e005c5c));
        fr_fifo(x, r[0]);
        fr_fifo(x, FR_G(x, 0));
        fr_fifo(x, r[1]);
        fr_fifo(x, FR_G(x, 1));
        fr_fifo(x, r[2]);
        fr_fifo(x, FR_G(x, 2));
        FR_G(x, 0) = fr_fifo_read(x);
        FR_G(x, 1) = fr_fifo_read(x);
        FR_G(x, 2) = fr_fifo_read(x);
        fr_fifo(x, UINT32_C(0x18003030));
        fr_fifo(x, FR_G(x, 0));
        fr_fifo(x, FR_G(x, 1));
        fr_fifo(x, FR_G(x, 2));
        FR_G(x, 0) = fr_fifo_read(x);
        FR_G(x, 1) = fr_fifo_read(x);
        FR_G(x, 2) = fr_fifo_read(x);
        r[0] = fr_ld(x, script + 0x24u);
        fr_fifo(x, UINT32_C(0x2f005e5e));
        fr_fifo(x, r[0]);
        fr_fifo(x, FR_G(x, 0));
        fr_fifo(x, FR_G(x, 1));
        fr_fifo(x, FR_G(x, 2));
        FR_G(x, 0) = fr_fifo_read(x);
        FR_G(x, 1) = fr_fifo_read(x);
        FR_G(x, 2) = fr_fifo_read(x);
        load3(x, FR_G(x, 13) + 0x108u, r);
        fr_fifo(x, UINT32_C(0x2e005c5c));
        fr_fifo(x, FR_G(x, 0));
        fr_fifo(x, r[0]);
        fr_fifo(x, FR_G(x, 1));
        fr_fifo(x, r[1]);
        fr_fifo(x, FR_G(x, 2));
        fr_fifo(x, r[2]);
        r[0] = fr_fifo_read(x);
        r[1] = fr_fifo_read(x);
        r[2] = fr_fifo_read(x);
        store3(x, FR_G(x, 13) + 0x108u, r[0], r[1], r[2]);
        store3(x, buffer, r[0], r[1], r[2]);
        load3(x, script + 0xcu, words);
        store3(x, buffer + 0xcu, words[0], words[1], words[2]);
        fr_st(x, buffer + 0x18u, fr_ld(x, script + 0x18u));
        fr_st(x, buffer + 0x1cu, fr_ld(x, script + 0x24u));
        load3(x, script + 0x28u, words);
        store3(x, buffer + 0x20u, words[0], words[1], words[2]);
        fr_n(x, 54u);
        return;
    }
    flags = task_flags(x);
    fall = fr_ld(x, FR_G(x, 13) + 0x144u);
    fr_n(x, 3u);
    if (fr_bit(x, 7u, flags)) {
        r[0] = 0u;
        r[1] = 0u;
        r[2] = 0u;
        fr_n(x, 3u);
    } else {
        fr_n(x, 1u);
        if (fr_bit(x, 1u, flags)) {
            load3(x, script + 0x34u, r);
            fr_n(x, 1u);
        } else {
            load3(x, script + 0x28u, r);
            fr_n(x, 2u);
        }
        fr_cmpo(x, 0u, fall);
        fr_n(x, 1u);
        if (fall != 0u) {
            fr_fifo(x, UINT32_C(0x2f005e5e));
            fr_fifo(x, fall);
            fr_fifo(x, r[0]);
            fr_fifo(x, r[1]);
            fr_fifo(x, r[2]);
            r[0] = fr_fifo_read(x);
            r[1] = fr_fifo_read(x);
            r[2] = fr_fifo_read(x);
            fr_n(x, 10u);
        }
    }
    store3(x, buffer + 0x20u, r[0], r[1], r[2]);
    fr_n(x, 1u);
}

/* 0x65318 os_set_etc: the record's first word and its damping, which is
 * 0.8 off the ground; a stunned fighter's first word becomes 1. */
static void set_etc(fr_ctx *x)
{
    const uint32_t script = FR_G(x, 9);
    const uint32_t buffer = FR_G(x, 8);
    uint32_t damping = 0u;

    fr_st(x, buffer, fr_ld(x, script));
    damping = fr_ld(x, script + 4u);
    fr_n(x, 5u);
    if (fr_bit(x, 6u, task_flags(x))) {
        damping = UINT32_C(0x3f4ccccd);
        fr_n(x, 1u);
    }
    fr_st(x, buffer + 4u, damping);
    fr_n(x, 3u);
    if (fr_bit(x, 4u, task_flags(x))) {
        fr_st(x, buffer, 1u);
        fr_n(x, 2u);
    }
}

static const fr_body setup_bodies[6] = {
    NULL, set_matrix, set_coli, set_etc, set_tsukene, set_osage
};

static const uint32_t setup_targets[6] = {
    0u, UINT32_C(0x00064864), UINT32_C(0x00064e5c), UINT32_C(0x00065318),
    UINT32_C(0x00064ca0), UINT32_C(0x000651bc)
};

/* 0x640f0: the reply handler of the records that queue nothing. */
static void no_reply(fr_ctx *x)
{
    (void)x;
}

/* Sends one strand's matrix to set_obj_fifo with model `model_at` of its
 * record; a strand that was queued adds the record's light word to the
 * light list. */
static void queue_strand(fr_ctx *x, uint32_t script, uint32_t model_at)
{
    uint32_t mark = 0u;
    int hidden = 0;
    int empty = 0;

    FR_G(x, 3) = fr_ld(x, LIGHT_LIST);
    FR_G(x, 2) = task_flags(x);
    hidden = fr_bit(x, 5u, FR_G(x, 2));
    FR_G(x, 0) = fr_ld(x, script + model_at);
    FR_G(x, 2) = hidden ? 1u : 0u;
    fr_cmpo(x, 0u, FR_G(x, 0));
    FR_G(x, 1) = fr_ldob(x, FR_G(x, 7) + 4u);
    empty = FR_G(x, 0) == 0u;
    FR_G(x, 2) |= empty ? 1u : 0u;
    mark = FR_G(x, 3);
    fr_n(x, 10u);
    fr_call(x, UINT32_C(0x00007dc4), fr_set_obj_fifo_7dc4);
    fr_cmpo(x, FR_G(x, 3), mark);
    fr_n(x, 1u);
    if (FR_G(x, 3) != mark) {
        fr_st(x, FR_G(x, 3), fr_ld(x, script + 0x1cu));
        FR_G(x, 3) += 4u;
        fr_st(x, LIGHT_LIST, FR_G(x, 3));
        fr_n(x, 4u);
    }
}

/* 0x653f0: a strand's reply. With the fighters' detail on (0x500068 bit
 * 25) and the fighter not in its plain look, the strand uses its detailed
 * model (+0x20), otherwise the plain one (+0x18). Its first word goes to
 * +0xf8, and for the first two frames its speed is cleared. */
static void strand_reply(fr_ctx *x)
{
    const uint32_t script = FR_G(x, 9);
    uint32_t frames = 0u;
    int detailed = 0;

    fr_n(x, 2u);
    if (fr_bit(x, 25u, fr_ld(x, UINT32_C(0x00500068)))) {
        fr_n(x, 2u);
        detailed = !fr_bit(x, 5u, fr_ld(x, FR_G(x, 7) + 0x700u));
    }
    if (detailed) {
        queue_strand(x, script, 0x20u);
        fr_n(x, 1u);
    } else {
        fr_n(x, 2u);
        if (fr_bit(x, 8u, task_flags(x))) {
            fr_cmpo(x, script, UINT32_C(0x00069524));
            fr_n(x, 2u);
            if (script == UINT32_C(0x00069524)) {
                task_clear(x, 5u);
                fr_n(x, 3u);
            }
        }
        queue_strand(x, script, 0x18u);
    }
    fr_st(x, FR_G(x, 13) + 0xf8u, fr_ld(x, FR_G(x, 8)));
    frames = fr_ldos(x, FR_G(x, 13) + 6u);
    fr_cmpo(x, 2u, frames);
    fr_n(x, 4u);
    if (!(2u <= frames)) {
        store3(x, FR_G(x, 8) + 0xcu, 0u, 0u, 0u);
        fr_n(x, 4u);
    }
}

static const fr_body reply_bodies[6] = {
    NULL, no_reply, no_reply, no_reply, no_reply, strand_reply
};

static const uint32_t reply_targets[6] = {
    0u, UINT32_C(0x000640f0), UINT32_C(0x000640f0), UINT32_C(0x000640f0),
    UINT32_C(0x000640f0), UINT32_C(0x000653f0)
};

/* 0x65384 osage_copro: start the coprocessor's hair program on the buffer
 * and handle each record as its reply arrives. */
static void osage_copro(fr_ctx *x)
{
    const uint32_t size = fr_ld(x, FR_G(x, 13) + 0x4cu);
    uint32_t kind = 0u;

    fr_fifo(x, UINT32_C(0x25004a4a));
    fr_fifo(x, size);
    FR_G(x, 9) = fr_ld(x, FR_G(x, 13) + 0x44u);
    FR_G(x, 8) = fr_ld(x, FR_G(x, 13) + 0x48u);
    fr_n(x, 6u);
    for (;;) {
        (void)fr_fifo_read(x);
        kind = fr_ld(x, FR_G(x, 9));
        FR_G(x, 9) += 4u;
        FR_G(x, 8) += 4u;
        fr_cmpo(x, 0u, kind);
        fr_n(x, 5u);
        if (kind == 0u || x->status != VF2_OK) {
            return;
        }
        if (kind > 5u) {
            fr_unsupported(x);
            return;
        }
        (void)fr_ld(x, UINT32_C(0x000653d4) + kind * 4u);
        fr_call(x, reply_targets[kind], reply_bodies[kind]);
        (void)fr_ld(x, UINT32_C(0x000640c0) + kind * 8u);
        (void)fr_ld(x, UINT32_C(0x000640c4) + kind * 8u);
        FR_G(x, 9) += script_sizes[kind];
        FR_G(x, 8) += buffer_sizes[kind];
        fr_n(x, 5u);
    }
}

/* 0x6534c: bit 1 (the second pull direction) for a fighter whose first
 * strand word is negative, unless it is in pose 3 with its hair swinging. */
static void pose_direction(fr_ctx *x)
{
    const uint32_t pose = fr_ldob(x, FR_G(x, 7) + 0x1b1u);
    uint32_t first = 0u;

    fr_cmpo(x, 3u, pose);
    fr_n(x, 2u);
    if (pose == 3u) {
        fr_n(x, 2u);
        if (fr_bit(x, 9u, task_flags(x))) {
            task_clear(x, 1u);
            fr_n(x, 4u);
            return;
        }
    }
    first = fr_ld(x, FR_G(x, 13) + 0xf8u);
    fr_cmpi(x, 0u, first);
    fr_n(x, 2u);
    if ((int32_t)first < 0) {
        task_set(x, 1u);
        fr_n(x, 3u);
    } else {
        task_clear(x, 1u);
        fr_n(x, 4u);
    }
}

/* The strands queued this frame drawn again in the stage's reflection
 * (stages with profile bit 5, for fighters with look bit 2). */
static void reflected_strands(fr_ctx *x)
{
    uint32_t entry = LIGHT_FIRST;
    uint32_t end = 0u;
    unsigned index = 0u;

    list_start(x);
    list_slot_link(x, MIRROR_SLOT);
    fr_n(x, 9u);
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x06000c0c));
    fr_fifo(x, UINT32_C(0x09801313));
    fr_fifo(x, UINT32_C(0x09801313));
    fr_fifo(x, UINT32_C(0x09801313));
    (void)fr_fifo_read(x);
    fr_fifo(x, UINT32_C(0x21804343));
    fr_fifo(x, 0u);
    fr_fifo(x, UINT32_C(0x01000202));
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x03800707));
    fr_fifo(x, UINT32_C(0x3f800000));
    fr_fifo(x, UINT32_C(0xbf800000));
    fr_fifo(x, UINT32_C(0x3f800000));
    fr_fifo(x, UINT32_C(0x22804545));
    fr_fifo(x, 0u);
    end = fr_ld(x, LIGHT_LIST);
    fr_n(x, 30u);
    for (;;) {
        fr_cmpo(x, entry, end);
        fr_n(x, 1u);
        if (entry == end || x->status != VF2_OK) {
            break;
        }
        fr_fifo(x, UINT32_C(0x00800101));
        fr_fifo(x, UINT32_C(0x05800b0b));
        for (index = 0u; index < 12u; ++index) {
            fr_fifo(x, fr_ld(x, entry + index * 4u));
        }
        entry += 0x30u;
        FR_G(x, 0) = fr_ld(x, entry);
        entry += 4u;
        fr_cmpo(x, 0u, FR_G(x, 0));
        fr_n(x, 33u);
        if (FR_G(x, 0) != 0u) {
            FR_G(x, 1) = fr_ldob(x, FR_G(x, 7) + 4u);
            fr_n(x, 2u);
            fr_call(x, UINT32_C(0x00007c60), fr_set_obj_7c60);
        }
        fr_fifo(x, UINT32_C(0x01000202));
        fr_n(x, 3u);
    }
    fr_fifo(x, UINT32_C(0x01000202));
    list_slot_close(x, MIRROR_SLOT);
    fr_n(x, 12u);
}

/* Walks a script the way both loops do: zero when a record kind is out of
 * range, a hanging point's kind is unknown or the records would run past
 * the buffer (the ROM's error path). */
static int script_supported(fr_ctx *x, uint32_t script, uint32_t start)
{
    uint32_t buffer = start;
    unsigned guard = 0u;

    for (guard = 0u; guard < 1024u && x->status == VF2_OK; ++guard) {
        const uint32_t kind = fr_ld(x, script);
        script += 4u;
        buffer += 4u;
        if (kind == 0u) {
            return x->status == VF2_OK && buffer < start + 0x800u;
        }
        if (kind > 5u) {
            return 0;
        }
        if (kind == 4u && fr_ld(x, script) > 3u) {
            return 0;
        }
        script += script_sizes[kind];
        buffer += buffer_sizes[kind];
    }
    return 0;
}

int fr_osage_dsp_supported(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 13);
    int supported = 0;

    if (x->status == VF2_OK) {
        supported = script_supported(x, fr_ld(x, task + 0x44u),
                                     fr_ld(x, task + 0x48u));
    }
    x->status = VF2_OK;
    return supported;
}

/* 0x6428c osage_dsp. */
void fr_osage_dsp_6428c(fr_ctx *x)
{
    uint32_t value = 0u;
    uint32_t kind = 0u;
    uint32_t slot = 0u;

    fr_n(x, 2u);
    if (fr_bit(x, 3u, task_flags(x))) {
        return;
    }
    FR_G(x, 7) = fr_ld(x, FR_G(x, 13) + 0x40u);
    value = fr_ldob(x, UINT32_C(0x0050002b));
    fr_n(x, 4u);
    if (fr_bit(x, value, UINT32_C(0x000000c0))) {
        value = fr_ld(x, fr_ld(x, UINT32_C(0x00500838)));
        fr_n(x, 3u);
        if (!fr_bit(x, 31u, value)) {
            return;
        }
        task_set(x, 4u);
        task_clear(x, 1u);
        fr_fifo(x, UINT32_C(0x01800303));
        fr_n(x, 9u);
    } else {
        task_clear(x, 4u);
        value = task_flags(x);
        fr_n(x, 5u);
        if (fr_bit(x, value, UINT32_C(0x00000300))) {
            value = fr_ldob(x, UINT32_C(0x00500031));
            fr_n(x, 3u);
            if (fr_bit(x, value, 3u)) {
                return;
            }
        }
        fr_n(x, 2u);
        if (!fr_bit(x, 7u, fr_ld(x, FR_G(x, 7)))) {
            return;
        }
    }

    task_clear(x, 8u);
    {
        const uint32_t pad = fr_ld(x, UINT32_C(0x00500814));
        const uint32_t own = fr_ldob(x, FR_G(x, 7) + 4u);
        int held = 0;

        fr_cmpo(x, 0u, own);
        fr_n(x, 6u);
        if (own == 0u) {
            held = fr_bit(x, 1u, fr_ld(x, pad));
            fr_n(x, held ? 3u : 2u);
        } else {
            held = fr_bit(x, 2u, fr_ld(x, pad));
            fr_n(x, 2u);
        }
        if (!held) {
            task_set(x, 5u);
            fr_n(x, 3u);
        } else {
            fr_n(x, 2u);
            if (!fr_bit(x, 27u, fr_ld(x, FR_G(x, 7)))) {
                task_clear(x, 5u);
                fr_n(x, 4u);
            } else {
                task_set(x, 8u);
                task_set(x, 5u);
                fr_n(x, 6u);
            }
        }
    }

    value = task_flags(x);
    fr_n(x, 2u);
    if (!fr_bit(x, 2u, value)) {
        fr_n(x, 1u);
        if (!fr_bit(x, 0u, value)) {
            fr_st(x, FR_G(x, 13) + 0x120u, timer_ticks(x));
            fr_n(x, 7u);
        }
    }

    list_start(x);
    slot = LIST_SLOTS + fr_ldob(x, FR_G(x, 7) + 4u) * 8u;
    list_slot_link(x, slot);
    fr_st(x, LIGHT_LIST, LIGHT_FIRST);
    fr_n(x, 3u + 6u + 2u);

    {
        uint32_t lift = 0u;
        uint32_t height = 0u;

        fr_n(x, 4u);
        if (fr_bit(x, 4u, task_flags(x))) {
            lift = UINT32_C(0xc479f99a);
            fr_n(x, 2u);
        } else {
            uint32_t words[3];
            uint32_t ground = 0u;

            load3(x, FR_G(x, 7) + 0x20cu, words);
            words[0] &= ~SIGN;
            words[2] &= ~SIGN;
            fr_cmpi(x, words[0], words[2]);
            fr_n(x, 4u);
            if (!((int32_t)words[0] > (int32_t)words[2])) {
                words[0] = words[2];
                fr_n(x, 1u);
            }
            ground = fr_ld(x, UINT32_C(0x0050a00c));
            fr_cmpi(x, words[0], ground);
            fr_n(x, 2u);
            if ((int32_t)words[0] > (int32_t)ground) {
                lift = UINT32_C(0xbf000000);
                fr_n(x, 1u);
            } else {
                lift = 0u;
                fr_n(x, 2u);
            }
        }
        fr_st(x, FR_G(x, 13) + 0xe4u, lift);
        lift = fr_addr(lift, UINT32_C(0x3f000000));
        height = fr_ld(x, FR_G(x, 7) + 0x210u);
        fr_cmpr(x, height, lift);
        fr_n(x, 6u);
        if (x->cpu->compare_result != VF2_I960_COMPARE_LESS) {
            task_clear(x, 6u);
            task_clear(x, 7u);
            fr_n(x, 7u);
        } else {
            uint32_t state = 0u;

            task_set(x, 6u);
            state = fr_ldob(x, FR_G(x, 7) + 0x1b1u);
            fr_cmpo(x, 5u, state);
            fr_n(x, 5u);
            if (state == 5u) {
                task_clear(x, 7u);
                fr_n(x, 4u);
            } else {
                task_set(x, 7u);
                fr_n(x, 3u);
            }
        }
    }

    fr_call(x, UINT32_C(0x000655f8), wind);

    {
        uint32_t fall = 0u;

        fr_n(x, 2u);
        if (fr_bit(x, 20u, fr_ld(x, UINT32_C(0x00500068)))) {
            fall = fr_divr(UINT32_C(0x3b32674f), fr_ld(x, UINT32_C(0x0050a000)));
            fr_n(x, 3u);
        } else {
            fall = 0u;
            fr_n(x, 2u);
        }
        fr_st(x, FR_G(x, 13) + 0x144u, fall);
    }
    fr_st(x, FR_G(x, 13) + 0x50u, UINT32_C(0x54));
    FR_G(x, 9) = fr_ld(x, FR_G(x, 13) + 0x44u);
    FR_G(x, 8) = fr_ld(x, FR_G(x, 13) + 0x48u);
    fr_n(x, 5u);

    for (;;) {
        kind = fr_ld(x, FR_G(x, 9));
        FR_G(x, 9) += 4u;
        fr_st(x, FR_G(x, 8), kind);
        FR_G(x, 8) += 4u;
        fr_cmpo(x, 0u, kind);
        fr_n(x, 5u);
        if (kind == 0u || x->status != VF2_OK) {
            break;
        }
        if (kind > 5u) {
            fr_unsupported(x);
            return;
        }
        (void)fr_ld(x, UINT32_C(0x00064524) + kind * 4u);
        fr_call(x, setup_targets[kind], setup_bodies[kind]);
        (void)fr_ld(x, UINT32_C(0x000640c0) + kind * 8u);
        (void)fr_ld(x, UINT32_C(0x000640c4) + kind * 8u);
        FR_G(x, 9) += script_sizes[kind];
        FR_G(x, 8) += buffer_sizes[kind];
        fr_n(x, 5u);
    }

    {
        const uint32_t limit = fr_ld(x, FR_G(x, 13) + 0x48u) + 0x800u;

        fr_cmpo(x, FR_G(x, 8), limit);
        fr_n(x, 4u);
        if (!(FR_G(x, 8) < limit)) {
            fr_unsupported(x);
            return;
        }
    }

    fr_fifo(x, UINT32_C(0x00800101));
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00065384), osage_copro);
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x0006534c), pose_direction);

    slot = LIST_SLOTS + fr_ldob(x, FR_G(x, 7) + 4u) * 8u;
    list_slot_close(x, slot);
    value = fr_ldos(x, UINT32_C(0x0006eea0) +
                           (fr_ldob(x, UINT32_C(0x00500064)) << 8u));
    fr_n(x, 16u);
    if (fr_bit(x, 5u, value)) {
        fr_n(x, 2u);
        if (fr_bit(x, 2u, fr_ldos(x, FR_G(x, 7) + 0x6d6u))) {
            reflected_strands(x);
        }
    }

    value = fr_ldos(x, FR_G(x, 13) + 6u);
    fr_stos(x, FR_G(x, 13) + 6u, value + 1u);
    value = task_flags(x);
    fr_n(x, 5u);
    if (!fr_bit(x, 2u, value)) {
        fr_n(x, 1u);
        if (!fr_bit(x, 0u, value)) {
            const uint32_t demo = fr_ldob(x, UINT32_C(0x00500000));

            fr_cmpo(x, 0u, demo);
            fr_n(x, 2u);
            if (demo == 0u) {
                uint32_t before = 0u;
                uint32_t after = 0u;

                fr_st(x, FR_G(x, 13) + 0x124u, timer_ticks(x));
                before = fr_ld(x, FR_G(x, 13) + 0x120u);
                after = fr_ld(x, FR_G(x, 13) + 0x124u);
                fr_st(x, FR_G(x, 13) + 0x128u, after - before);
                task_set(x, 2u);
                fr_n(x, 14u);
            }
        }
    }
    task_clear(x, 0u);
    fr_n(x, 3u);
}

/* The hair script osage_init picks, read without counting: a special
 * script on the bonus rounds, one by level for the final pair, or the
 * character's own. */
static uint32_t chosen_script(fr_ctx *x, uint32_t fighter)
{
    const uint32_t mode = fr_ldob(x, UINT32_C(0x0050002b));
    uint32_t entry = 0u;

    if ((mode == 14u || mode == 15u) &&
        fr_ldob(x, UINT32_C(0x0050004c)) != fr_ldob(x, fighter + 4u)) {
        return UINT32_C(0x000696d4);
    }
    if (fr_ldob(x, UINT32_C(0x0050004c)) == 2u &&
        fr_ldob(x, fr_ld(x, UINT32_C(0x00500804)) + 0x1b1u) == 4u &&
        fr_ldob(x, fr_ld(x, UINT32_C(0x00500808)) + 0x1b1u) == 4u) {
        uint32_t level = fr_ld(x, UINT32_C(0x0050023c)) - 2u;
        if ((int32_t)level >= 0) {
            if (level > 4u) {
                level = 4u;
            }
            entry = UINT32_C(0x000697e8) + level * 8u;
            if (fr_ldob(x, UINT32_C(0x00500066)) != fr_ldob(x, fighter + 4u)) {
                entry += 4u;
            }
            return fr_ld(x, entry);
        }
    }
    entry = UINT32_C(0x000658a4) + fr_ldob(x, fighter + 0x1b0u) * 4u;
    if (entry >= UINT32_C(0x0006590c)) {
        return UINT32_C(0x0006590c);
    }
    return fr_ld(x, entry);
}

int fr_osage_init_supported(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 13);
    const uint32_t instance = fr_ldob(x, task + 4u);
    uint32_t fighter = 0u;
    int supported = 0;

    if (x->status == VF2_OK) {
        fighter = fr_ld(x, instance == 0u ? UINT32_C(0x00500804)
                                          : UINT32_C(0x00500808));
        if ((fr_ld(x, fighter) & UINT32_C(0x80)) == 0u) {
            supported = 1;
        } else if ((task_flags(x) & UINT32_C(0x8)) != 0u) {
            /* osage_init clears bit 3 before the first frame. */
            supported = 0;
        } else {
            supported = script_supported(
                x, chosen_script(x, fighter),
                instance == 0u ? UINT32_C(0x0091e800) : UINT32_C(0x0091f000));
        }
        supported = supported && x->status == VF2_OK;
    }
    x->status = VF2_OK;
    return supported;
}

/* 0x640f4 osage_init: bind the task to its fighter and buffer, pick the
 * hair script, then run the first frame. */
void fr_osage_init_640f4(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 13);
    const uint32_t instance = fr_ldob(x, task + 4u);
    uint32_t value = 0u;
    uint32_t script = 0u;
    int chosen = 0;

    fr_cmpo(x, 0u, instance);
    fr_n(x, 2u);
    if (instance == 0u) {
        fr_st(x, task + 0x40u, fr_ld(x, UINT32_C(0x00500804)));
        fr_st(x, task + 0x48u, UINT32_C(0x0091e800));
        fr_st(x, task + 0x4cu, UINT32_C(0x00007a00));
        fr_n(x, 7u);
    } else {
        fr_st(x, task + 0x40u, fr_ld(x, UINT32_C(0x00500808)));
        fr_st(x, task + 0x48u, UINT32_C(0x0091f000));
        fr_st(x, task + 0x4cu, UINT32_C(0x00007c00));
        fr_n(x, 6u);
    }
    fr_stos(x, task + 6u, 0u);
    store3(x, task + 0x138u, 0u, 0u, 0u);
    FR_G(x, 7) = fr_ld(x, task + 0x40u);
    fr_n(x, 9u);
    if (!fr_bit(x, 7u, fr_ld(x, FR_G(x, 7)))) {
        return;
    }

    FR_G(x, 7) = fr_ld(x, task + 0x40u);
    value = fr_ldob(x, UINT32_C(0x0050002b));
    fr_cmpo(x, 14u, value);
    fr_n(x, 4u);
    if (value != 14u) {
        fr_cmpo(x, 15u, value);
        fr_n(x, 2u);
    }
    if (value == 14u || value == 15u) {
        const uint32_t round = fr_ldob(x, UINT32_C(0x0050004c));
        const uint32_t own = fr_ldob(x, FR_G(x, 7) + 4u);

        fr_cmpo(x, round, own);
        fr_n(x, 3u);
        if (round != own) {
            script = UINT32_C(0x000696d4);
            fr_n(x, 3u);
            chosen = 1;
        }
    }
    if (!chosen) {
        const uint32_t round = fr_ldob(x, UINT32_C(0x0050004c));

        fr_cmpo(x, 2u, round);
        fr_n(x, 2u);
        if (round == 2u) {
            const uint32_t state0 = fr_ldob(x, fr_ld(x, UINT32_C(0x00500804)) + 0x1b1u);
            const uint32_t state1 = fr_ldob(x, fr_ld(x, UINT32_C(0x00500808)) + 0x1b1u);

            fr_cmpo(x, 4u, state0);
            fr_n(x, 5u);
            if (state0 == 4u) {
                fr_cmpo(x, 4u, state1);
                fr_n(x, 1u);
            }
            if (state0 == 4u && state1 == 4u) {
                uint32_t level = fr_ld(x, UINT32_C(0x0050023c)) - 2u;

                fr_cmpi(x, 0u, level);
                fr_n(x, 3u);
                if ((int32_t)level >= 0) {
                    uint32_t entry = 0u;
                    uint32_t demo = 0u;
                    uint32_t own = 0u;

                    fr_cmpo(x, 4u, level);
                    fr_n(x, 1u);
                    if (level > 4u) {
                        level = 4u;
                        fr_n(x, 1u);
                    }
                    entry = UINT32_C(0x000697e8) + level * 8u;
                    demo = fr_ldob(x, UINT32_C(0x00500066));
                    own = fr_ldob(x, FR_G(x, 7) + 4u);
                    fr_cmpo(x, demo, own);
                    fr_n(x, 4u);
                    if (demo != own) {
                        entry += 4u;
                        fr_n(x, 1u);
                    }
                    script = fr_ld(x, entry);
                    fr_n(x, 3u);
                    chosen = 1;
                }
            }
        }
    }
    if (!chosen) {
        const uint32_t entry = UINT32_C(0x000658a4) +
                               fr_ldob(x, FR_G(x, 7) + 0x1b0u) * 4u;

        fr_cmpo(x, entry, UINT32_C(0x0006590c));
        fr_n(x, 4u);
        if (entry < UINT32_C(0x0006590c)) {
            script = fr_ld(x, entry);
            fr_n(x, 3u);
        } else {
            script = UINT32_C(0x0006590c);
            fr_n(x, 2u);
        }
    }
    fr_st(x, task + 0x44u, script);

    fr_st(x, task + 0x10u, UINT32_C(0x00501500));
    value = task_flags(x);
    value &= ~UINT32_C(0x2);
    value |= UINT32_C(0x1);
    value &= ~(UINT32_C(0x4) | UINT32_C(0x8) | UINT32_C(0x20) | UINT32_C(0x100));
    fr_st(x, task, value);
    fr_n(x, 10u);
    fr_call(x, UINT32_C(0x0006428c), fr_osage_dsp_6428c);
    fr_st(x, task + 0xcu, UINT32_C(0x0006428c));
    fr_n(x, 2u);
}
