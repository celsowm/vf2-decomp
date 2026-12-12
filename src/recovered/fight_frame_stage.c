/* Stage display helpers of the in-fight frame (see fight_frame_internal.h).
 *
 * Every helper here starts from the stage profile picked by byte 0x500064:
 * a 256-byte record at 0x6eea0 + index * 256 whose first halfword holds
 * feature bits and whose byte 0xe is the stage type. Stage-specific
 * branches that are not ported yet mark the context unsupported; the
 * camera task checks the same conditions before it writes anything
 * (fr_stage_supported). */
#include "fight_frame_internal.h"

#define PROFILE_INDEX UINT32_C(0x00500064)
#define PROFILES UINT32_C(0x0006eea0)
#define ALT_PROFILE UINT32_C(0x0006fea0)
#define RING_INDEX UINT32_C(0x005001e4)
#define RING_BASE UINT32_C(0x0090e000)
#define FRAME_COUNTER UINT32_C(0x00500020)
#define NO_OBJECT UINT32_C(0xffff)

static uint32_t profile_base(fr_ctx *x)
{
    return fr_ldob(x, PROFILE_INDEX) << 8u;
}

static uint32_t stage_type(fr_ctx *x)
{
    return fr_ldob(x, PROFILES + 0xeu + profile_base(x));
}

int fr_stage_supported(fr_ctx *x)
{
    const uint32_t base = profile_base(x);
    const uint32_t features = fr_ldos(x, PROFILES + base);
    const uint32_t type = fr_ldob(x, PROFILES + 0xeu + base);

    if ((features & ((1u << 7u) | (1u << 9u) | (1u << 11u))) != 0u) {
        return 0;
    }
    return type != 1u && type != 3u && type != 4u && type != 5u && type != 7u;
}

/* Queues display object g0 = id with g1 = 0. */
static void queue_object(fr_ctx *x, uint32_t id)
{
    FR_G(x, 1) = 0u;
    FR_G(x, 0) = id;
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00007c60), fr_set_obj_7c60);
}

/* Pushes three words to the transform ring and sends the translate
 * packet that consumes them. */
static void ring_translate(fr_ctx *x, uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t index = fr_ld(x, RING_INDEX);

    fr_st(x, RING_BASE + index, a);
    index = (index + 4u) & ~UINT32_C(0x100);
    fr_st(x, RING_BASE + index, b);
    index = (index + 4u) & ~UINT32_C(0x100);
    fr_st(x, RING_BASE + index, c);
    fr_stob(x, RING_INDEX, index + 4u);
    fr_fifo(x, UINT32_C(0x37806f6f));
}

/* 0x20c0c: stage type 4 draws object 0x872 shifted to whichever side of
 * x = +-24 the camera is on. */
void fr_sub_20c0c(fr_ctx *x)
{
    const uint32_t profile = fr_ldob(x, PROFILE_INDEX);
    uint32_t cx = 0u;

    fr_cmpo(x, 4u, profile);
    fr_n(x, 3u);
    if (profile != 4u) {
        return;
    }
    cx = fr_ld(x, FR_G(x, 13) + 0x18u);
    fr_cmpr(x, cx, UINT32_C(0x41c00000));
    fr_n(x, 8u);
    if (!(fr_f(cx) <= 24.0f)) {
        fr_fifo(x, UINT32_C(0x00800101));
        ring_translate(x, UINT32_C(0x42400000), 0u, 0u);
        fr_n(x, 14u);
        queue_object(x, UINT32_C(0x872));
        fr_fifo(x, UINT32_C(0x01000202));
        fr_n(x, 3u);
        return;
    }
    fr_cmpr(x, cx, UINT32_C(0xc1c00000));
    fr_n(x, 2u);
    if (fr_f(cx) >= -24.0f) {
        return;
    }
    fr_fifo(x, UINT32_C(0x00800101));
    ring_translate(x, UINT32_C(0xc2400000), 0u, 0u);
    fr_n(x, 14u);
    queue_object(x, UINT32_C(0x872));
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 2u);
}

/* 0x20d34: stage type 4 adds objects 0xe87 and 0xe86. */
void fr_sub_20d34(fr_ctx *x)
{
    const uint32_t type = stage_type(x);

    fr_cmpo(x, 4u, type);
    fr_n(x, 4u);
    if (type != 4u) {
        return;
    }
    queue_object(x, UINT32_C(0xe87));
    queue_object(x, UINT32_C(0xe86));
}

/* 0x2ec24: stage type 11 draws two blinking objects beside the camera,
 * picked by the camera's 20x20 cell and heading octant. */
void fr_sub_2ec24(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 13);
    const uint32_t type = stage_type(x);
    uint32_t cx = 0u;
    uint32_t cz = 0u;
    uint32_t cell = 0u;
    uint32_t sides = 0u;
    uint32_t frame = 0u;
    uint32_t first = 0u;
    uint32_t second = 0u;
    uint32_t roll = 0u;

    fr_cmpo(x, 11u, type);
    fr_n(x, 4u);
    if (type != 11u) {
        return;
    }
    cx = fr_cvtzri(x, fr_ld(x, task + 0x18u)) + 10u;
    cz = fr_cvtzri(x, fr_ld(x, task + 0x20u)) + 10u;
    fr_cmpi(x, 0u, cx);
    fr_n(x, 8u);
    if (!((int32_t)cx <= 0)) {
        ++cell;
        fr_n(x, 1u);
    }
    fr_cmpi(x, 20u, cx);
    fr_n(x, 1u);
    if (!((int32_t)cx <= 20)) {
        ++cell;
        fr_n(x, 1u);
    }
    fr_cmpi(x, 0u, cz);
    fr_n(x, 1u);
    if (!((int32_t)cz <= 0)) {
        cell += 4u;
        fr_n(x, 1u);
    }
    fr_cmpi(x, 20u, cz);
    fr_n(x, 1u);
    if (!((int32_t)cz <= 20)) {
        cell += 4u;
        fr_n(x, 1u);
    }
    sides = fr_ld(x, UINT32_C(0x0002ee40) + cell * 4u) &
            fr_ld(x, UINT32_C(0x0002ee70) + (fr_ldos(x, task + 0x26u) >> 13u) * 4u);
    frame = fr_ld(x, FRAME_COUNTER);
    first = fr_ldos(x, UINT32_C(0x0002ee90) + (frame & 15u) * 2u);
    second = fr_ldos(x, UINT32_C(0x0002ee90) + ((frame + 8u) & 15u) * 2u);
    roll = fr_ldos(x, task + 0x26u) ^ (UINT32_C(1) << 15u);
    fr_n(x, 17u);
    if (fr_bit(x, 1u, sides)) {
        fr_fifo(x, UINT32_C(0x00800101));
        ring_translate(x, UINT32_C(0x41400000), UINT32_C(0x3f9851ec),
                       UINT32_C(0x41400000));
        fr_cmpi(x, 0u, roll);
        fr_n(x, 15u);
        if (roll != 0u) {
            const uint32_t index = fr_ld(x, RING_INDEX);
            fr_st(x, RING_BASE + index, roll);
            fr_stob(x, RING_INDEX, index + 4u);
            fr_fifo(x, UINT32_C(0x36806d6d));
            fr_n(x, 6u);
        }
        queue_object(x, first);
        fr_fifo(x, UINT32_C(0x01000202));
        fr_n(x, 2u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 0u, sides)) {
        fr_fifo(x, UINT32_C(0x00800101));
        ring_translate(x, UINT32_C(0xc1400000), UINT32_C(0x3f9851ec),
                       UINT32_C(0x41400000));
        fr_cmpi(x, 0u, roll);
        fr_n(x, 15u);
        if (roll != 0u) {
            const uint32_t index = fr_ld(x, RING_INDEX);
            fr_st(x, RING_BASE + index, roll);
            fr_stob(x, RING_INDEX, index + 4u);
            fr_fifo(x, UINT32_C(0x36806d6d));
            fr_n(x, 6u);
        }
        queue_object(x, second);
        fr_fifo(x, UINT32_C(0x01000202));
        fr_n(x, 2u);
    }
    {
        const uint32_t base = fr_ld(x, FR_G(x, 10) + 0x2008u);
        fr_st(x, FR_G(x, 10) + 0xb0u, 0u);
        fr_fifo(x, UINT32_C(0x1a003434));
        fr_st(x, FR_G(x, 10) + 0x1008u, base + 0x30u);
        fr_fifo(x, base);
        (void)fr_fifo_read(x);
        fr_n(x, 9u);
    }
}

/* 0x2fcbc: stage type 7 extras (not ported: refused by the gate). */
void fr_sub_2fcbc(fr_ctx *x)
{
    const uint32_t type = stage_type(x);

    fr_cmpo(x, 7u, type);
    fr_n(x, 4u);
    if (type == 7u) {
        fr_unsupported(x);
    }
}

/* 0x2f988: stage type 1 blinking object from the table at 0x2f9d4. */
void fr_sub_2f988(fr_ctx *x)
{
    const uint32_t type = stage_type(x);
    uint32_t id = 0u;

    fr_cmpo(x, 1u, type);
    fr_n(x, 4u);
    if (type != 1u) {
        return;
    }
    id = fr_ldos(x, UINT32_C(0x0002f9d4) +
                        ((fr_ld(x, FRAME_COUNTER) >> 3u) & 31u) * 2u);
    fr_cmpo(x, id, NO_OBJECT);
    fr_n(x, 6u);
    if (id != NO_OBJECT) {
        FR_G(x, 1) = 0u;
        FR_G(x, 0) = id;
        fr_n(x, 2u);
        fr_call(x, UINT32_C(0x00007c60), fr_set_obj_7c60);
    }
}

/* 0x2fb50: tail of yasi_disp. */
static void sub_2fb50(fr_ctx *x)
{
    fr_call(x, UINT32_C(0x0002f988), fr_sub_2f988);
}

/* 0x2eed0 happa_disp: resets the coprocessor's light state, then draws
 * stage type 1's falling leaves (not ported: refused by the gate). */
void fr_happa_disp_2eed0(fr_ctx *x)
{
    uint32_t type = 0u;

    fr_fifo(x, UINT32_C(0x09801313));
    fr_fifo(x, UINT32_C(0x09801313));
    fr_fifo(x, UINT32_C(0x09801313));
    (void)fr_fifo_read(x);
    type = stage_type(x);
    fr_cmpo(x, 1u, type);
    fr_n(x, 9u);
    if (type == 1u) {
        fr_unsupported(x);
    }
}

/* 0x2fa14 yasi_disp: stage type 1's palm trees (not ported: refused by
 * the gate), then 0x2fb50. */
void fr_yasi_disp_2fa14(fr_ctx *x)
{
    const uint32_t type = stage_type(x);

    fr_cmpo(x, 1u, type);
    fr_n(x, 4u);
    if (type == 1u) {
        fr_unsupported(x);
        return;
    }
    sub_2fb50(x);
}


/* Queues the stage piece in halfword table `table` (inside the profile
 * record) at slot `slot`, or the alternate table when feature bit 6 and
 * the camera's byte 0xdf bit 0 are both set. 0xffff is an empty slot. */
static void queue_piece(fr_ctx *x, uint32_t features, uint32_t table,
                        uint32_t alt_table, uint32_t slot)
{
    uint32_t id = fr_ldos(x, table + profile_base(x) + slot * 2u);

    fr_n(x, 2u);
    if (fr_bit(x, 6u, features)) {
        const uint32_t byte = fr_ldob(x, FR_G(x, 13) + 0xdfu);
        fr_n(x, 2u);
        if (fr_bit(x, 0u, byte)) {
            id = fr_ldos(x, alt_table + slot * 2u);
            fr_n(x, 1u);
        }
    }
    fr_cmpo(x, NO_OBJECT, id);
    fr_n(x, 2u);
    if (id != NO_OBJECT) {
        queue_object(x, id);
    }
}

/* Floor pieces 0..31 picked by the bits of `visible` (0x20ab8 and
 * 0x21100). Profile 9 drops four far pieces once the camera's z passes
 * 14 (only in the grid form, `grid` holds the piece table row). */
static void floor_pieces(fr_ctx *x, uint32_t features, uint32_t visible,
                         int grid, uint32_t row)
{
    uint32_t bit = 0u;

    for (bit = 0u; bit <= 31u; ++bit) {
        fr_n(x, 1u);
        if (fr_bit(x, bit, visible)) {
            uint32_t piece = bit;
            int skip = 0;

            if (grid) {
                const uint32_t index = fr_ldob(x, PROFILE_INDEX);
                piece = fr_ldob(x, UINT32_C(0x00021638) + row + bit);
                fr_cmpo(x, 9u, index);
                fr_n(x, 4u);
                if (index == 9u) {
                    const uint32_t z = fr_ld(x, FR_G(x, 13) + 0x20u);
                    fr_cmpr(x, z, UINT32_C(0x41600000));
                    fr_n(x, 4u);
                    if (!(fr_f(z) <= 14.0f)) {
                        static const uint32_t far_pieces[4] = {31u, 30u, 27u, 26u};
                        unsigned k = 0u;
                        for (k = 0u; k < 4u && !skip; ++k) {
                            fr_cmpo(x, far_pieces[k], piece);
                            fr_n(x, 1u);
                            skip = piece == far_pieces[k];
                        }
                    }
                }
            }
            if (!skip) {
                queue_piece(x, features, UINT32_C(0x0006ee38), UINT32_C(0x0006fe38),
                            piece);
            }
        }
        fr_cmpo(x, 31u, bit);
        fr_n(x, 2u);
    }
}

/* 0x20b44: profile 3's extra set pieces placed by the camera's x and z. */
static void profile3_pieces(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 13);
    const uint32_t cx = fr_ld(x, task + 0x18u);
    const uint32_t cz = fr_ld(x, task + 0x20u);
    const uint32_t edge = UINT32_C(0xc1566666);

    (void)fr_ld(x, task + 0x1cu);
    fr_cmpr(x, cz, edge);
    fr_n(x, 6u);
    if (!(fr_f(cz) <= fr_f(edge))) {
        queue_object(x, UINT32_C(0x1404));
    }
    fr_cmpr(x, cz, UINT32_C(0xc1800000));
    fr_n(x, 2u);
    if (!(fr_f(cz) >= -16.0f)) {
        queue_object(x, UINT32_C(0x1403));
        queue_object(x, UINT32_C(0x4e1));
        queue_object(x, UINT32_C(0x4e3));
        fr_n(x, 1u);
    } else {
        queue_object(x, UINT32_C(0x1402));
    }
    queue_object(x, UINT32_C(0x1402));
    fr_cmpr(x, cx, edge);
    fr_n(x, 2u);
    if (!(fr_f(cx) <= fr_f(edge))) {
        queue_object(x, UINT32_C(0x5c8));
    }
}

/* 0x209f8: the camera is inside the 128x128 floor; its 8x8 cell and
 * heading octant pick which of the 32 floor pieces show. */
static void floor_grid(fr_ctx *x, uint32_t features, uint32_t octant,
                       uint32_t cx, uint32_t cz)
{
    const uint32_t task = FR_G(x, 13);
    const uint32_t gx = (uint32_t)((int32_t)fr_cvtzri(x, fr_addr(UINT32_C(0x42800000), cx)) >> 3);
    const uint32_t gz = (uint32_t)((int32_t)fr_cvtzri(x, fr_addr(UINT32_C(0x42800000), cz)) >> 3);
    const uint32_t half = (octant & 1u) << 10u;
    uint32_t cell = 0u;
    uint32_t index = 0u;

    (void)fr_ld(x, UINT32_C(0x00020a24) + octant * 4u);
    fr_n(x, 10u);
    switch (octant >> 1u) {
    case 0u:
        cell = gx + (gz << 4u);
        fr_n(x, 3u);
        break;
    case 1u:
        cell = gz + ((15u - gx) << 4u);
        fr_n(x, 4u);
        break;
    case 2u:
        cell = (15u - gx) + ((15u - gz) << 4u);
        fr_n(x, 5u);
        break;
    default:
        cell = (15u - gz) + (gx << 4u);
        fr_n(x, 3u);
        break;
    }
    FR_G(x, 6) = fr_ld(x, UINT32_C(0x00070058) + half + cell * 4u);
    FR_G(x, 5) = fr_ld(x, UINT32_C(0x00070858) + cell * 4u);
    fr_st(x, task + 0xf0u, ~FR_G(x, 5) & FR_G(x, 6));
    (void)fr_ldos(x, PROFILES + profile_base(x));
    fr_n(x, 11u);
    floor_pieces(x, features, FR_G(x, 5) & FR_G(x, 6), 1, (octant >> 1u) << 5u);

    fr_st(x, task + 0xf4u, fr_ld(x, task + 0xf4u) & ~UINT32_C(1));
    index = fr_ldob(x, PROFILE_INDEX);
    fr_cmpo(x, 3u, index);
    fr_n(x, 6u);
    if (index == 3u) {
        profile3_pieces(x);
    }
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x0002eed0), fr_happa_disp_2eed0);
    fr_call(x, UINT32_C(0x0002fa14), fr_yasi_disp_2fa14);
}

/* 0x21084: the camera is off the floor; the coprocessor gives the
 * heading toward the origin and the whole far ring shows. */
static void floor_far(fr_ctx *x, uint32_t features, uint32_t cx, uint32_t cz)
{
    const uint32_t task = FR_G(x, 13);
    uint32_t heading = 0u;

    fr_fifo(x, UINT32_C(0x17802f2f));
    fr_fifo(x, 0u);
    fr_fifo(x, cz);
    fr_fifo(x, cx);
    fr_fifo(x, 0u);
    heading = (((fr_fifo_read(x) + 0x1000u) & 0xffffu) >> 13u);
    fr_st(x, task + 0xf4u, fr_ld(x, task + 0xf4u) | 1u);
    FR_G(x, 5) = fr_ld(x, UINT32_C(0x00021150) + heading * 4u);
    FR_G(x, 6) = UINT32_MAX;
    fr_st(x, task + 0xf0u, ~FR_G(x, 5));
    (void)fr_ldos(x, PROFILES + profile_base(x));
    fr_n(x, 26u);
    floor_pieces(x, features, FR_G(x, 5) & FR_G(x, 6), 0, 0u);
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 2u);
}

/* 0x20708 ground_disp: draws the floor and the stage set around the
 * camera, then the stage-specific extras. */
void fr_ground_disp_20708(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 13);
    const uint32_t base = profile_base(x);
    const uint32_t features = fr_ldos(x, PROFILES + base);
    uint32_t octant = 0u;

    fr_n(x, 4u);
    if (fr_bit(x, 12u, features)) {
        return;
    }
    fr_fifo(x, UINT32_C(0x00800101));
    fr_n(x, 3u);
    if (fr_bit(x, 3u, features)) {
        fr_fifo(x, UINT32_C(0x03000606));
        fr_fifo(x, fr_ld(x, UINT32_C(0x0050a014)) ^ UINT32_C(0x80000000));
        fr_fifo(x, fr_ld(x, UINT32_C(0x0050a018)) ^ UINT32_C(0x80000000));
        fr_fifo(x, fr_ld(x, UINT32_C(0x0050a01c)) ^ UINT32_C(0x80000000));
        fr_n(x, 11u);
    }
    {
        const uint32_t list = fr_ld(x, FR_G(x, 10) + 0x2008u);
        fr_st(x, FR_G(x, 10) + 0xb0u, 0u);
        fr_fifo(x, UINT32_C(0x1a003434));
        fr_st(x, FR_G(x, 10) + 0x1008u, list + 0x30u);
        fr_fifo(x, list);
        (void)fr_fifo_read(x);
    }
    octant = ((fr_ldos(x, task + 0x26u) + 0x1000u) & 0xffffu) >> 13u;
    fr_n(x, 16u);
    if (!fr_bit(x, 13u, features)) {
        /* 0x207c0: the near set, one piece per set bit of the mask. */
        uint32_t mask = fr_ldos(x, UINT32_C(0x00021628) + octant * 2u);
        uint32_t bit = 0u;

        fr_n(x, 2u);
        if (fr_bit(x, 3u, features)) {
            mask = fr_ldos(x, UINT32_C(0x00021170) + octant * 2u);
            fr_n(x, 1u);
        }
        fr_n(x, 2u);
        for (bit = 0u; bit <= 15u; ++bit) {
            fr_n(x, 1u);
            if (fr_bit(x, bit, mask)) {
                queue_piece(x, features, UINT32_C(0x0006ee78), UINT32_C(0x0006fe78), bit);
            }
            fr_cmpo(x, 15u, bit);
            fr_n(x, 2u);
        }
    }

    /* 0x2081c */
    fr_n(x, 2u);
    if (fr_bit(x, 11u, fr_ld(x, PROFILES + base))) {
        fr_unsupported(x);
        return;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 8u, features)) {
        queue_piece(x, features, UINT32_C(0x0006ee98), UINT32_C(0x0006fe98), 0u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 2u, features)) {
        /* 0x20878: the backdrop, sized by the stage range. */
        uint32_t size = fr_cvtzri(
            x, fr_addr(UINT32_C(0x3f000000),
                       fr_mulr(UINT32_C(0x40000000), fr_ld(x, UINT32_C(0x0050a00c)))));
        uint32_t id = 0u;

        fr_cmpo(x, 11u, size);
        fr_n(x, 7u);
        if (11u >= size) {
            size = 5u;
            fr_n(x, 1u);
        } else {
            size -= 12u;
            fr_cmpo(x, 4u, size);
            fr_n(x, 2u);
            if (!(4u >= size)) {
                size = 4u;
                fr_n(x, 1u);
            }
            fr_n(x, 1u);
        }
        id = fr_ldos(x, UINT32_C(0x0006eebc) + base + size * 2u);
        fr_n(x, 2u);
        if (fr_bit(x, 6u, features)) {
            const uint32_t byte = fr_ldob(x, task + 0xdfu);
            fr_n(x, 2u);
            if (fr_bit(x, 0u, byte)) {
                id = fr_ldos(x, UINT32_C(0x0006fe9c) + size * 2u);
                fr_n(x, 1u);
            }
        }
        fr_cmpo(x, NO_OBJECT, id);
        fr_n(x, 2u);
        if (id == NO_OBJECT) {
            id = fr_ldos(x, UINT32_C(0x0006eebc) + base);
            fr_cmpo(x, NO_OBJECT, id);
            fr_n(x, 2u);
        }
        if (id != NO_OBJECT) {
            queue_object(x, id);
            fr_n(x, 1u);
        }
    }

    /* 0x208f8 */
    fr_call(x, UINT32_C(0x00020c0c), fr_sub_20c0c);
    fr_call(x, UINT32_C(0x00020d34), fr_sub_20d34);
    fr_call(x, UINT32_C(0x0002ec24), fr_sub_2ec24);
    fr_call(x, UINT32_C(0x0002fcbc), fr_sub_2fcbc);
    fr_n(x, 1u);
    if (fr_bit(x, 7u, features)) {
        fr_unsupported(x);
        return;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 9u, features)) {
        fr_unsupported(x);
        return;
    }
    {
        const uint32_t type = fr_ldob(x, PROFILES + 0xeu + base);
        fr_cmpo(x, 3u, type);
        fr_n(x, 2u);
        if (type == 3u) {
            fr_unsupported(x);
            return;
        }
    }
    fr_n(x, 1u);
    if (!fr_bit(x, 1u, features)) {
        fr_fifo(x, UINT32_C(0x01000202));
        fr_n(x, 2u);
        return;
    }

    /* 0x209d0: the floor itself. */
    {
        const uint32_t cx = fr_ld(x, task + 0x18u);
        const uint32_t cz = fr_ld(x, task + 0x20u);
        const uint32_t ax = cx & UINT32_C(0x7fffffff);
        const uint32_t az = cz & UINT32_C(0x7fffffff);

        fr_cmpr(x, ax, UINT32_C(0x42800000));
        fr_n(x, 7u);
        if (fr_f(ax) >= 64.0f) {
            floor_far(x, features, cx, cz);
            return;
        }
        fr_cmpr(x, az, UINT32_C(0x42800000));
        fr_n(x, 2u);
        if (fr_f(az) >= 64.0f) {
            floor_far(x, features, cx, cz);
            return;
        }
        floor_grid(x, features, octant, cx, cz);
    }
}

/* 0x6ca84 object_control: runs the handler of every live object in the
 * three slots at 0x6cad4. A live object (bit 31 of its first word) runs
 * code that is not ported yet, so it is refused. */
void fr_object_control_6ca84(fr_ctx *x)
{
    uint32_t sp = x->cpu->registers[1] + 4u;
    uint32_t count = fr_ld(x, UINT32_C(0x0006cad0));
    uint32_t left = count;

    x->cpu->registers[1] = sp;
    fr_st(x, sp - 4u, FR_G(x, 13));
    fr_n(x, 3u);
    for (;;) {
        const uint32_t slot = fr_ld(x, UINT32_C(0x0006cad4) + (left - 1u) * 4u);
        uint32_t head = 0u;

        FR_G(x, 13) = fr_ld(x, slot);
        head = fr_ld(x, FR_G(x, 13));
        fr_n(x, 5u);
        if (fr_bit(x, 31u, head)) {
            fr_unsupported(x);
            return;
        }
        fr_cmpo(x, 1u, left);
        fr_n(x, 2u);
        if (!(1u < left--)) {
            break;
        }
    }
    FR_G(x, 13) = fr_ld(x, sp - 4u);
    x->cpu->registers[1] = sp - 4u;
    fr_n(x, 2u);
}

/* Nonzero when no object in object_control's slots is live. */
int fr_objects_idle(fr_ctx *x)
{
    const uint32_t count = fr_ld(x, UINT32_C(0x0006cad0));
    uint32_t i = 0u;

    for (i = 0u; i < count && i < 64u; ++i) {
        const uint32_t task = fr_ld(x, fr_ld(x, UINT32_C(0x0006cad4) + i * 4u));
        if ((fr_ld(x, task) & UINT32_C(0x80000000)) != 0u) {
            return 0;
        }
    }
    return count <= 64u;
}

/* Sends the scale packet 0x03800707 (sx, 1, sz) with sx = sz = `scale`. */
static void send_scale(fr_ctx *x, uint32_t scale)
{
    fr_fifo(x, UINT32_C(0x03800707));
    fr_fifo(x, scale);
    fr_fifo(x, UINT32_C(0x3f800000));
    fr_fifo(x, scale);
}

/* Sends the translate packet 0x03000606 (x, 0, 0). */
static void send_shift(fr_ctx *x, uint32_t dx)
{
    fr_fifo(x, UINT32_C(0x03000606));
    fr_fifo(x, dx);
    fr_fifo(x, 0u);
    fr_fifo(x, 0u);
}

/* 0x2025c: the backdrop dome scaled to the stage range (shared tail of
 * stage_disp and 0x202e8). */
static void dome_2025c(fr_ctx *x, uint32_t base, uint32_t features)
{
    uint32_t id = fr_ldos(x, UINT32_C(0x0006ee9a) + base);

    (void)fr_ld(x, PROFILES + base);
    fr_n(x, 3u);
    if (fr_bit(x, 6u, features)) {
        const uint32_t byte = fr_ldob(x, FR_G(x, 13) + 0xdfu);
        fr_n(x, 2u);
        if (fr_bit(x, 0u, byte)) {
            id = fr_ldos(x, UINT32_C(0x0006fe9a));
            fr_n(x, 1u);
        }
    }
    fr_cmpo(x, NO_OBJECT, id);
    fr_n(x, 2u);
    if (id == NO_OBJECT) {
        return;
    }
    fr_fifo(x, UINT32_C(0x00800101));
    send_scale(x, fr_divr(UINT32_C(0x40c00000), fr_ld(x, UINT32_C(0x0050a00c))));
    fr_n(x, 11u);
    queue_object(x, id);
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 2u);
}

/* 0x202e8: the sky ring (feature bit 3, ten pieces from the camera's
 * list at +0x150) or, failing that, the backdrop dome scaled to the
 * stage range (0x2025c). */
void fr_sub_202e8(fr_ctx *x)
{
    const uint32_t base = profile_base(x);
    const uint32_t features = fr_ld(x, PROFILES + base);
    uint32_t id = 0u;

    fr_n(x, 4u);
    if (!fr_bit(x, 3u, features)) {
        return;
    }
    id = fr_ldos(x, UINT32_C(0x0006ee98) + base);
    fr_cmpo(x, NO_OBJECT, id);
    fr_n(x, 3u);
    if (id != NO_OBJECT) {
        uint32_t left = 10u;

        fr_fifo(x, UINT32_C(0x00800101));
        fr_n(x, 4u);
        if (fr_bit(x, 4u, fr_ld(x, UINT32_C(0x00500068)))) {
            send_scale(x, fr_divr(UINT32_C(0x41300000), UINT32_C(0x40e00000)));
            fr_n(x, 9u);
        }
        send_shift(x, UINT32_C(0x411e6666));
        fr_n(x, 9u);
        for (;;) {
            const uint32_t piece = fr_ld(x, FR_G(x, 13) + 0x150u + (left - 1u) * 4u);
            FR_G(x, 1) = 0u;
            FR_G(x, 0) = piece;
            fr_n(x, 4u);
            fr_call(x, UINT32_C(0x00007c60), fr_set_obj_7c60);
            send_shift(x, UINT32_C(0xc00ccccd));
            fr_cmpo(x, 1u, left);
            fr_n(x, 10u);
            if (!(1u < left--)) {
                break;
            }
        }
        fr_fifo(x, UINT32_C(0x01000202));
        fr_n(x, 2u);
        queue_object(x, UINT32_C(0x764));
        return;
    }

    dome_2025c(x, base, features);
}

/* 0x30500: stage extras of feature bit 11 (refused by the gate). */
void fr_sub_30500(fr_ctx *x)
{
    fr_n(x, 4u);
    if (fr_bit(x, 11u, fr_ld(x, PROFILES + profile_base(x)))) {
        fr_unsupported(x);
    }
}

/* 0x21368: the stage's far pieces: feature bit 11's backdrop (refused by
 * the gate), profile 3's rail behind z = -16 and stage type 3's extras
 * (refused by the gate). */
void fr_sub_21368(fr_ctx *x)
{
    const uint32_t base = profile_base(x);
    uint32_t index = 0u;
    uint32_t type = 0u;

    fr_n(x, 4u);
    if (fr_bit(x, 11u, fr_ld(x, PROFILES + base))) {
        fr_unsupported(x);
        return;
    }
    index = fr_ldob(x, PROFILE_INDEX);
    fr_cmpo(x, 3u, index);
    fr_n(x, 3u);
    if (index == 3u) {
        const uint32_t cz = fr_ld(x, FR_G(x, 13) + 0x20u);
        fr_cmpr(x, cz, UINT32_C(0xc1800000));
        fr_n(x, 4u);
        if (!(fr_f(cz) >= -16.0f)) {
            queue_object(x, UINT32_C(0x1402));
        }
    }
    type = fr_ldob(x, PROFILES + 0xeu + base);
    fr_cmpo(x, 3u, type);
    fr_n(x, 2u);
    if (type == 3u) {
        fr_unsupported(x);
    }
}

/* Queues `id`, first queuing `fill` unless `id` is one of `skip`. */
static void queue_with_fill(fr_ctx *x, uint32_t id, const uint32_t *skip,
                            unsigned count, uint32_t fill, uint32_t lead)
{
    unsigned i = 0u;

    fr_n(x, lead);
    for (i = 0u; i < count; ++i) {
        fr_cmpo(x, skip[i], id);
        if (i != 0u) {
            fr_n(x, 2u);
        }
        if (id == skip[i]) {
            break;
        }
    }
    if (i == count) {
        queue_object(x, fill);
    }
    queue_object(x, id);
}

/* 0x20064 stage_disp: the ring itself. Feature bit 12 stages draw one
 * fixed piece; feature bit 3 stages build the ring edge from the eight
 * pieces in the camera's list at +0x100, each paired with a filler
 * piece; then the backdrop dome. */
void fr_stage_disp_20064(fr_ctx *x)
{
    static const uint32_t end_pieces[2] = {UINT32_C(0x68e), UINT32_C(0x6a6)};
    static const uint32_t side_pieces[4] = {UINT32_C(0x6bf), UINT32_C(0x6ff),
                                            UINT32_C(0x6df), UINT32_C(0x71f)};
    const uint32_t base = profile_base(x);
    const uint32_t features = fr_ld(x, PROFILES + base);
    const uint32_t list = FR_G(x, 13) + 0x100u;
    uint32_t id = 0u;
    uint32_t left = 6u;

    fr_n(x, 4u);
    if (fr_bit(x, 12u, features)) {
        queue_object(x, UINT32_C(0x8ff));
        fr_n(x, 1u);
        return;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 3u, features)) {
        id = fr_ldos(x, UINT32_C(0x0006ee98) + base);
        fr_cmpo(x, NO_OBJECT, id);
        fr_n(x, 3u);
    }
    if (fr_bit(x, 3u, features) && id != NO_OBJECT) {
        fr_fifo(x, UINT32_C(0x00800101));
        send_scale(x, fr_divr(UINT32_C(0x40c00000), fr_ld(x, UINT32_C(0x0050a00c))));
        send_shift(x, UINT32_C(0x40accccd));
        queue_with_fill(x, fr_ld(x, list + 7u * 4u), end_pieces, 2u,
                        UINT32_C(0x6a6), 23u);
        send_shift(x, UINT32_C(0xbfb33333));
        fr_n(x, 9u);
        for (;;) {
            queue_with_fill(x, fr_ld(x, list + left * 4u), side_pieces, 4u,
                            UINT32_C(0x6ff), 3u);
            send_shift(x, UINT32_C(0xbfcccccd));
            fr_cmpo(x, 1u, left);
            fr_n(x, 10u);
            if (!(1u < left--)) {
                break;
            }
        }
        send_shift(x, UINT32_C(0x3e4ccccd));
        queue_with_fill(x, fr_ld(x, list), end_pieces, 2u, UINT32_C(0x6a6), 11u);
        fr_fifo(x, UINT32_C(0x01000202));
        fr_n(x, 2u);
    }
    dome_2025c(x, base, features);
}

/* 0x30e74: stage type 12's animated piece, from the frame counter. */
void fr_sub_30e74(fr_ctx *x)
{
    const uint32_t id = fr_ldos(
        x, UINT32_C(0x00070fbc) + ((fr_ld(x, UINT32_C(0x00500020)) >> 1u) & 0xffu) * 2u);
    /* `ldos 0xffff` is a load from address 0xffff, not a constant. */
    const uint32_t none = fr_ldos(x, UINT32_C(0x0000ffff));

    fr_cmpo(x, none, id);
    fr_n(x, 7u);
    if (id != none) {
        queue_object(x, id);
    }
}

/* 0x30eac: stage type 7 and 12's ring-out splash. It starts when either
 * fighter's state at +0x1a8 is 0x40a with +0x1aa == 1 and then plays
 * 0xb1 frames of two pieces at that fighter's position. */
void fr_sub_30eac(fr_ctx *x)
{
    const uint32_t splash = fr_ld(x, UINT32_C(0x0050084c));
    uint32_t flags = fr_ld(x, splash + 0x40u);

    fr_n(x, 3u);
    if (!fr_bit(x, 0u, flags)) {
        const uint32_t first = fr_ld(x, UINT32_C(0x00500804));
        const uint32_t second = fr_ld(x, UINT32_C(0x00500808));
        const uint32_t state1 = fr_ldos(x, first + 0x1a8u);
        const uint32_t state2 = fr_ldos(x, second + 0x1a8u);

        fr_cmpo(x, UINT32_C(0x40a), state1);
        fr_n(x, 6u);
        if (state1 == UINT32_C(0x40a)) {
            const uint32_t phase = fr_ldos(x, first + 0x1aau);
            fr_cmpo(x, 1u, phase);
            fr_n(x, 2u);
            if (phase != 1u) {
                return;
            }
            fr_stob(x, splash + 0x45u, 0u);
            fr_n(x, 3u);
        } else {
            fr_cmpo(x, UINT32_C(0x40a), state2);
            fr_n(x, 1u);
            if (state2 != UINT32_C(0x40a)) {
                fr_n(x, 1u);
                return;
            }
            {
                const uint32_t phase = fr_ldos(x, second + 0x1aau);
                fr_cmpo(x, 1u, phase);
                fr_n(x, 2u);
                if (phase != 1u) {
                    return;
                }
            }
            fr_stob(x, splash + 0x45u, 1u);
            fr_n(x, 2u);
        }
        fr_stob(x, splash + 0x44u, 0u);
        fr_st(x, splash + 0x40u, flags | 1u);
        fr_n(x, 5u);
        return;
    }
    {
        const uint32_t frame = fr_ldob(x, splash + 0x44u);
        const uint32_t next = frame + 1u;
        uint32_t first = 0u;
        uint32_t second = 0u;
        uint32_t fighter = 0u;
        uint32_t index = 0u;

        fr_cmpo(x, UINT32_C(0xb1), next);
        fr_n(x, 4u);
        if (!(UINT32_C(0xb1) >= next)) {
            flags = fr_ld(x, splash + 0x40u);
            fr_st(x, splash + 0x40u, flags & ~1u);
            fr_n(x, 4u);
            return;
        }
        fr_stob(x, splash + 0x44u, next);
        first = fr_ldos(x, UINT32_C(0x00070cfc) + frame * 2u);
        second = fr_ldos(x, UINT32_C(0x00070e3c) + frame * 2u);
        fighter = fr_ld(x, UINT32_C(0x00500804));
        {
            const uint32_t which = fr_ldob(x, splash + 0x45u);
            fr_cmpo(x, 0u, which);
            fr_n(x, 6u);
            if (which != 0u) {
                fighter = fr_ld(x, UINT32_C(0x00500808));
                fr_n(x, 1u);
            }
        }
        fr_fifo(x, UINT32_C(0x00800101));
        index = fr_ld(x, RING_INDEX);
        {
            const uint32_t px = fr_ld(x, fighter + 0x1f4u);
            const uint32_t py = fr_subr(UINT32_C(0x3fc00000), fr_ld(x, fighter + 0x1f8u));
            const uint32_t pz = fr_ld(x, fighter + 0x1fcu);
            fr_st(x, RING_BASE + index, px);
            index = (index + 4u) & ~UINT32_C(0x100);
            fr_st(x, RING_BASE + index, py);
            index = (index + 4u) & ~UINT32_C(0x100);
            fr_st(x, RING_BASE + index, pz);
            fr_stob(x, RING_INDEX, index + 4u);
        }
        fr_fifo(x, UINT32_C(0x37806f6f));
        fr_cmpo(x, first, NO_OBJECT);
        fr_n(x, 19u);
        if (first != NO_OBJECT) {
            queue_object(x, first);
        }
        fr_cmpo(x, second, NO_OBJECT);
        fr_n(x, 1u);
        if (second != NO_OBJECT) {
            queue_object(x, second);
        }
        fr_fifo(x, UINT32_C(0x01000202));
        fr_n(x, 2u);
    }
}

/* 0x31408: stage type extras: type 12 runs 0x30e74 and 0x30eac, type 7
 * runs 0x30eac; types 4 and 5 run helpers that are refused by the gate. */
void fr_sub_31408(fr_ctx *x)
{
    const uint32_t type = stage_type(x);

    fr_cmpo(x, 4u, type);
    fr_n(x, 4u);
    if (type == 4u) {
        fr_unsupported(x);
        return;
    }
    fr_cmpo(x, 12u, type);
    fr_n(x, 1u);
    if (type == 12u) {
        fr_call(x, UINT32_C(0x00030e74), fr_sub_30e74);
        fr_call(x, UINT32_C(0x00030eac), fr_sub_30eac);
    }
    fr_cmpo(x, 7u, type);
    fr_n(x, 1u);
    if (type == 7u) {
        fr_call(x, UINT32_C(0x00030eac), fr_sub_30eac);
    }
    fr_cmpo(x, 5u, type);
    fr_n(x, 1u);
    if (type == 5u) {
        fr_unsupported(x);
    }
}
