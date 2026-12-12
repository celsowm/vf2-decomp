/* Fighter ("rob") display helpers of the in-fight frame (see
 * fight_frame_internal.h). g7 holds the fighter record throughout. */
#include "fight_frame_internal.h"

#define RING_INDEX UINT32_C(0x005001e4)
#define RING_BASE UINT32_C(0x0090e000)
#define FIGHTER(x) FR_G(x, 7)

/* 0x19ebc rob_area_check: marks which of the fighter's 16 body points
 * are inside the stage area (0x214dc), one byte each at +0x688. */
void fr_rob_area_check_19ebc(fr_ctx *x)
{
    const uint32_t points = FIGHTER(x) + 0x1f4u;
    const uint32_t marks = FIGHTER(x) + 0x688u;
    uint32_t left = 16u;
    uint32_t i = 0u;

    fr_n(x, 4u);
    for (;;) {
        const uint32_t point = points + i * 3u * 4u;
        FR_G(x, 0) = fr_ld(x, point);
        FR_G(x, 1) = fr_ld(x, point + 4u);
        FR_G(x, 2) = fr_ld(x, point + 8u);
        fr_n(x, 3u);
        fr_call(x, UINT32_C(0x000214dc), fr_area_check_214dc);
        fr_stob(x, marks + i, FR_G(x, 0));
        ++i;
        fr_cmpo(x, 1u, left);
        fr_n(x, 4u);
        if (!(1u < left--)) {
            break;
        }
    }
}

/* 0x61ba0: the fighter's shadow parts. Each of the 15 parts in the
 * fighter's part table (by character, 0x61cfc) whose bit is set in g4
 * is drawn with its own matrix (0x1b803737), optional offset and the
 * mode in g5. */
void fr_rob_kage_parts_61ba0(fr_ctx *x)
{
    uint32_t table = 0u;
    uint32_t plain = 0u;
    uint32_t left = 15u;

    FR_G(x, 0) = 2u;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00007b18), fr_set_mmode_7b18);
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x22004444));
    fr_fifo(x, 0u);
    table = fr_ld(x, UINT32_C(0x00061cfc) +
                         (fr_ldob(x, FIGHTER(x) + 0x1b1u) % 13u) * 4u);
    fr_cmpo(x, UINT32_C(0x00062e44), table);
    plain = table == UINT32_C(0x00062e44) ? 1u : 0u;
    fr_n(x, 14u);
    for (;;) {
        const uint32_t part = fr_ld(x, table);

        fr_n(x, 2u);
        if (fr_bit(x, part & 31u, FR_G(x, 4))) {
            uint32_t flags = 0u;
            uint32_t object = 0u;

            fr_fifo(x, UINT32_C(0x00800101));
            fr_fifo(x, UINT32_C(0x1b803737));
            fr_fifo(x, fr_ldob(x, FIGHTER(x) + 4u));
            fr_fifo(x, part * 12u);
            flags = fr_ld(x, table + 8u);
            fr_n(x, 10u);
            if (fr_bit(x, 2u, flags)) {
                uint32_t index = fr_ld(x, RING_INDEX);
                FR_G(x, 0) = fr_ld(x, table + 0xcu);
                FR_G(x, 1) = fr_ld(x, table + 0x10u);
                FR_G(x, 2) = fr_ld(x, table + 0x14u);
                fr_st(x, RING_BASE + index, FR_G(x, 0));
                index = (index + 4u) & ~UINT32_C(0x100);
                fr_st(x, RING_BASE + index, FR_G(x, 1));
                index = (index + 4u) & ~UINT32_C(0x100);
                fr_st(x, RING_BASE + index, FR_G(x, 2));
                fr_stob(x, RING_INDEX, index + 4u);
                fr_fifo(x, UINT32_C(0x37806f6f));
                fr_n(x, 13u);
            }
            fr_n(x, 1u);
            if (fr_bit(x, 0u, flags)) {
                fr_fifo(x, UINT32_C(0x20804141));
                fr_n(x, 3u);
            } else {
                fr_fifo(x, UINT32_C(0x21004242));
                fr_n(x, 2u);
            }
            fr_fifo(x, UINT32_C(0x23004646));
            fr_fifo(x, FR_G(x, 5));
            object = fr_ld(x, table + 4u);
            FR_G(x, 1) = fr_ldob(x, FIGHTER(x) + 4u);
            fr_cmpo(x, 0u, plain);
            fr_n(x, 6u);
            if (plain != 0u) {
                FR_G(x, 1) = 0u;
                fr_n(x, 1u);
            }
            FR_G(x, 0) = object;
            fr_n(x, 1u);
            fr_call(x, UINT32_C(0x00007c60), fr_set_obj_7c60);
            fr_fifo(x, UINT32_C(0x01000202));
            fr_n(x, 2u);
        }
        table += 24u;
        fr_cmpo(x, 1u, left);
        fr_n(x, 3u);
        if (!(1u < left--)) {
            break;
        }
    }
    fr_fifo(x, UINT32_C(0x01000202));
    FR_G(x, 0) = 1u;
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00007b18), fr_set_mmode_7b18);
}

/* 0x61b88 rob_kage_disp_outside: the parts flagged at +0x684, mode 2,
 * unless the fighter is out of the ring (+0x2a). */
void fr_rob_kage_disp_outside_61b88(fr_ctx *x)
{
    const uint32_t out = fr_ldob(x, FIGHTER(x) + 0x2au);

    fr_cmpo(x, 0u, out);
    fr_n(x, 2u);
    if (out != 0u) {
        return;
    }
    FR_G(x, 4) = fr_ld(x, FIGHTER(x) + 0x684u);
    FR_G(x, 5) = 2u;
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00061ba0), fr_rob_kage_parts_61ba0);
}

/* 0x61ac4: the parts flagged at +0x680, mode 1; a fighter out of the
 * ring gets a single drop shadow from its name record instead. */
void fr_rob_kage_disp_61ac4(fr_ctx *x)
{
    const uint32_t out = fr_ldob(x, FIGHTER(x) + 0x2au);
    uint32_t record = 0u;
    uint32_t object = 0u;

    fr_cmpo(x, 0u, out);
    fr_n(x, 2u);
    if (out == 0u) {
        FR_G(x, 4) = fr_ld(x, FIGHTER(x) + 0x680u);
        FR_G(x, 5) = 1u;
        fr_n(x, 2u);
        fr_call(x, UINT32_C(0x00061ba0), fr_rob_kage_parts_61ba0);
        return;
    }
    record = UINT32_C(0x0050b100) + (fr_ldob(x, UINT32_C(0x0050b00c)) << 5u);
    object = fr_ld(x, record + 0x1cu);
    fr_cmpo(x, 0u, object);
    fr_n(x, 5u);
    if (object == 0u) {
        return;
    }
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x34006868));
    fr_fifo(x, UINT32_C(0x3d00));
    fr_fifo(x, UINT32_C(0x1b803737));
    fr_fifo(x, fr_ldob(x, FIGHTER(x) + 4u));
    fr_fifo(x, 0u);
    fr_fifo(x, UINT32_C(0x03000606));
    fr_fifo(x, 0u);
    /* `subr +1.0, r4, r4`: the reference decodes the literal as g6. */
    fr_fifo(x, fr_subr(FR_G(x, 6), fr_ld(x, record + 8u)));
    fr_fifo(x, 0u);
    FR_G(x, 1) = 0u;
    FR_G(x, 0) = object;
    fr_n(x, 24u);
    fr_call(x, UINT32_C(0x00007c60), fr_set_obj_7c60);
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 2u);
}

/* Pushes one word to the transform ring and sends `command`. */
static void ring_turn(fr_ctx *x, uint32_t value, uint32_t command)
{
    const uint32_t index = fr_ld(x, RING_INDEX);

    fr_st(x, RING_BASE + index, value);
    fr_stob(x, RING_INDEX, index + 4u);
    fr_fifo(x, command);
}

/* Roll by `roll` when it is not zero (6 instructions after its test). */
static void maybe_roll(fr_ctx *x, uint32_t roll)
{
    if (roll != 0u) {
        ring_turn(x, roll, UINT32_C(0x36806d6d));
        fr_n(x, 6u);
    }
}

/* Undoes a roll (7 instructions after its test, counted with the test). */
static void maybe_unroll(fr_ctx *x, uint32_t roll)
{
    fr_cmpi(x, 0u, roll);
    fr_n(x, 1u);
    if (roll != 0u) {
        ring_turn(x, 0u - roll, UINT32_C(0x36806d6d));
        fr_n(x, 7u);
    }
}

/* Selects light `light` (0x21804343) and resets the light state. */
static void select_light(fr_ctx *x, uint32_t light)
{
    fr_fifo(x, UINT32_C(0x21804343));
    fr_fifo(x, light);
    fr_fifo(x, UINT32_C(0x01000202));
    fr_fifo(x, UINT32_C(0x09801313));
    fr_fifo(x, UINT32_C(0x09801313));
    fr_fifo(x, UINT32_C(0x09801313));
    (void)fr_fifo_read(x);
}

static void scale_packet(fr_ctx *x, uint32_t sy, uint32_t sz)
{
    fr_fifo(x, UINT32_C(0x03800707));
    fr_fifo(x, UINT32_C(0x3f800000));
    fr_fifo(x, sy);
    fr_fifo(x, sz);
}

/* 0x61a14: which of the fighter's 16 shadow parts fall on the floor
 * (+0x680) or past its edge (+0x684), from each part's position pushed
 * along the shadow direction g5, g6 and the floor limits g3, g4. */
void fr_rob_kage_flags_61a14(fr_ctx *x)
{
    const uint32_t fighter = FIGHTER(x);
    uint32_t inside = 0u;
    uint32_t outside = 0u;
    uint32_t part = 0u;

    fr_n(x, 4u);
    if (fr_bit(x, 7u, fr_ld(x, fighter))) {
        const uint32_t phase = fr_ldob(x, fighter + 4u) ^ fr_ld(x, UINT32_C(0x00500020));

        fr_n(x, 4u);
        if (fr_bit(x, 0u, phase)) {
            return;
        }
        fr_n(x, 1u);
        for (part = 0u;; ++part) {
            const uint32_t joint = fr_ldob(x, UINT32_C(0x02007c68) + part);

            fr_cmpo(x, 0u, joint);
            fr_n(x, 2u);
            if (joint != 0u) {
                const uint32_t map = fr_ld(x, UINT32_C(0x02007bee) + part * 4u);
                const uint32_t slot = fr_ldob(x, map + ((joint - 1u) >> 1u)) >> 2u;
                const uint32_t at = fighter + 0xd00u + slot * 16u;
                const uint32_t px = fr_ld(x, at);
                const uint32_t py = fr_ld(x, at + 4u);
                const uint32_t pz = fr_ld(x, at + 8u);
                uint32_t ax = fr_addr(fr_mulr(py, FR_G(x, 5)), px) & UINT32_C(0x7fffffff);
                const uint32_t az = fr_addr(fr_mulr(py, FR_G(x, 6)), pz) & UINT32_C(0x7fffffff);

                (void)fr_ld(x, at + 12u);
                fr_cmpi(x, az, ax);
                fr_n(x, 13u);
                if (!((int32_t)az < (int32_t)ax)) {
                    ax = az;
                    fr_n(x, 1u);
                }
                fr_cmpi(x, 0u, py);
                fr_n(x, 1u);
                if (!(0 > (int32_t)py)) {
                    fr_cmpi(x, ax, FR_G(x, 3));
                    fr_n(x, 1u);
                    if (!((int32_t)ax > (int32_t)FR_G(x, 3))) {
                        inside |= UINT32_C(1) << part;
                        fr_n(x, 2u);
                        goto next;
                    }
                }
                fr_cmpi(x, ax, FR_G(x, 4));
                fr_n(x, 1u);
                if (!((int32_t)ax < (int32_t)FR_G(x, 4))) {
                    outside |= UINT32_C(1) << part;
                    fr_n(x, 1u);
                }
            }
        next:
            fr_cmpo(x, 15u, part);
            fr_n(x, 2u);
            if (part == 15u) {
                break;
            }
        }
        (void)fr_bit(x, 9u, inside);
        inside = (inside & ~1u) | ((inside >> 9u) & 1u);
        (void)fr_bit(x, 9u, outside);
        outside = (outside & ~1u) | ((outside >> 9u) & 1u);
        fr_n(x, 4u);
    }
    fr_st(x, fighter + 0x680u, inside);
    fr_st(x, fighter + 0x684u, outside);
    fr_n(x, 2u);
}

/* 0x61684 rob_kage_set_flag: loads the shadow lights into the
 * coprocessor and works out both fighters' shadow part flags. */
void fr_rob_kage_set_flag_61684(fr_ctx *x)
{
    uint32_t cosine = 0u;
    uint32_t sine = 0u;
    uint32_t scale = 0u;
    uint32_t ratio = 0u;
    uint32_t height = 0u;
    uint32_t lift = 0u;
    uint32_t roll = 0u;
    uint32_t pitch = 0u;
    uint32_t range = 0u;

    fr_fifo(x, UINT32_C(0x10802121));
    fr_fifo(x, fr_ldis(x, UINT32_C(0x00501020)));
    cosine = fr_fifo_read(x);
    fr_fifo(x, UINT32_C(0x11002222));
    fr_fifo(x, fr_ldis(x, UINT32_C(0x00501020)));
    sine = fr_fifo_read(x);
    scale = fr_divr(cosine, UINT32_C(0x3f800000));
    ratio = fr_mulr(scale, sine);
    height = fr_ld(x, UINT32_C(0x0050a010));
    lift = fr_mulr(ratio, height ^ UINT32_C(0x80000000));
    roll = fr_ldis(x, UINT32_C(0x00501022)) ^ 0x8000u;
    fr_fifo(x, UINT32_C(0x09801313));
    fr_fifo(x, UINT32_C(0x09801313));
    fr_fifo(x, UINT32_C(0x09801313));
    (void)fr_fifo_read(x);
    fr_fifo(x, UINT32_C(0x00800101));
    fr_cmpi(x, 0u, roll);
    fr_n(x, 26u);
    maybe_roll(x, roll);
    scale_packet(x, UINT32_C(0x3f800000), scale);
    fr_n(x, 7u);
    maybe_unroll(x, roll);

    select_light(x, 1u);
    fr_fifo(x, UINT32_C(0x00800101));
    fr_cmpi(x, 0u, roll);
    fr_n(x, 14u);
    maybe_roll(x, roll);
    fr_fifo(x, UINT32_C(0x03000606));
    fr_fifo(x, 0u);
    fr_fifo(x, height);
    fr_fifo(x, lift);
    scale_packet(x, UINT32_C(0x3f800000), scale);
    fr_n(x, 13u);
    maybe_unroll(x, roll);

    select_light(x, 2u);
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x01800303));
    pitch = fr_ldis(x, UINT32_C(0x00501020)) - 0x4000u;
    fr_cmpi(x, 0u, roll);
    fr_n(x, 19u);
    maybe_roll(x, roll);
    scale_packet(x, 0u, UINT32_C(0x3f800000));
    fr_cmpi(x, 0u, pitch);
    fr_n(x, 9u);
    if (pitch != 0u) {
        ring_turn(x, pitch, UINT32_C(0x36006c6c));
        fr_n(x, 6u);
    }
    maybe_unroll(x, roll);

    select_light(x, 0u);
    FR_G(x, 5) = fr_ld(x, UINT32_C(0x00501990));
    FR_G(x, 6) = fr_ld(x, UINT32_C(0x00501994));
    range = fr_ld(x, UINT32_C(0x0050a00c));
    FR_G(x, 3) = fr_subr(UINT32_C(0x3e99999a), range);
    FR_G(x, 4) = fr_addr(UINT32_C(0x3e4ccccd), range);
    FR_G(x, 7) = fr_ld(x, UINT32_C(0x00500804));
    fr_n(x, 19u);
    fr_call(x, UINT32_C(0x00061a14), fr_rob_kage_flags_61a14);
    FR_G(x, 7) = fr_ld(x, UINT32_C(0x00500808));
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00061a14), fr_rob_kage_flags_61a14);
}
