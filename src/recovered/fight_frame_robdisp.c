/* rob_disp, the fighter's body (see fight_frame_internal.h). g7 holds
 * the fighter record: 16 body parts, each with its own object at +0x40,
 * drawn at matrix slot part * 12 of the fighter's skeleton; a few parts
 * add extras through the handler table at 0x191d8. */
#include "fight_frame_internal.h"

#define RING_INDEX UINT32_C(0x005001e4)
#define RING_BASE UINT32_C(0x0090e000)
#define FIGHTER(x) FR_G(x, 7)
#define DISPLAY_LISTS UINT32_C(0x00501800)

static void queue_part(fr_ctx *x, uint32_t id)
{
    FR_G(x, 1) = fr_ldob(x, FIGHTER(x) + 4u);
    FR_G(x, 0) = id;
    fr_call(x, UINT32_C(0x00007c60), fr_set_obj_7c60);
}

/* One word pushed to the ring with its command; nothing for zero. */
static void ring_push(fr_ctx *x, uint32_t value, uint32_t command)
{
    fr_cmpi(x, 0u, value);
    if (value != 0u) {
        const uint32_t index = fr_ld(x, RING_INDEX);
        fr_st(x, RING_BASE + index, value);
        fr_stob(x, RING_INDEX, index + 4u);
        fr_fifo(x, command);
        fr_n(x, 6u);
    }
}

/* Three words pushed to the ring (10 instructions). */
static void ring_triple(fr_ctx *x, uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t index = fr_ld(x, RING_INDEX);

    fr_st(x, RING_BASE + index, a);
    index = (index + 4u) & ~UINT32_C(0x100);
    fr_st(x, RING_BASE + index, b);
    index = (index + 4u) & ~UINT32_C(0x100);
    fr_st(x, RING_BASE + index, c);
    fr_stob(x, RING_INDEX, index + 4u);
    fr_n(x, 10u);
}

/* 0x19e34 set_te_ptn: the hand pose object for part g0 (5 or 8). */
void fr_set_te_ptn_19e34(fr_ctx *x)
{
    const uint32_t table = fr_ld(x, FIGHTER(x) + 0x67cu);
    const uint32_t part = FR_G(x, 0);
    uint32_t right = 5u;
    uint32_t row = table;
    uint32_t pose = 0u;

    fr_n(x, 4u);
    if (fr_bit(x, 6u, fr_ld(x, FIGHTER(x)))) {
        right = 8u;
        fr_n(x, 1u);
    }
    fr_cmpi(x, 5u, part);
    fr_n(x, 2u);
    if (part != 5u) {
        row = table + 0x180u;
        fr_n(x, 1u);
    }
    pose = fr_ldob(x, FIGHTER(x) + 0x6cdu);
    fr_cmpi(x, right, part);
    fr_n(x, 2u);
    if (part != right) {
        pose = fr_ldob(x, FIGHTER(x) + 0x6c7u);
        fr_n(x, 1u);
    }
    FR_G(x, 1) = fr_ld(x, row + (pose & 31u) * 4u);
    fr_n(x, 2u);
}

/* Part 2 (the head): closes the fighter's display list and links it
 * into the list of its player (0x501804 + player * 8). A hat on the
 * head (bit 0 of +0x700) is refused by the gate. */
static void head_part(fr_ctx *x)
{
    const uint32_t port = FR_G(x, 10);
    uint32_t link = 0u;
    uint32_t tail = 0u;
    uint32_t mark = 0u;

    mark = fr_ld(x, port + 0x2008u);
    fr_st(x, port, port);
    fr_st(x, DISPLAY_LISTS, mark);
    link = UINT32_C(0x00501804) + fr_ldob(x, FIGHTER(x) + 4u) * 8u;
    tail = fr_ld(x, link + 4u);
    mark = fr_ld(x, port + 0x2008u);
    fr_cmpo(x, 0u, tail);
    fr_n(x, 9u);
    if (tail == 0u) {
        fr_st(x, link, mark);
    } else {
        fr_st(x, UINT32_C(0x00900000) + tail, mark | UINT32_C(0x80000000));
    }
    fr_n(x, 2u);
    fr_st(x, port + 0x1008u, fr_ld(x, DISPLAY_LISTS));
    link = UINT32_C(0x00501804) + fr_ldob(x, FIGHTER(x) + 4u) * 8u;
    tail = fr_ld(x, link);
    fr_st(x, link + 4u, fr_ld(x, port + 0x2008u));
    fr_st(x, port, tail | UINT32_C(0x80000000));
    fr_n(x, 12u);
    if (fr_bit(x, 0u, fr_ld(x, FIGHTER(x) + 0x700u))) {
        fr_unsupported(x);
    }
}

/* Parts 5 and 8 (the hands): a held fist on fighters with bit 27, on
 * the hand that bit 6 picks (part 8 without it, part 5 with it). */
static void fist_part(fr_ctx *x, uint32_t part)
{
    uint32_t side = 0u;
    int flipped = 0;

    fr_n(x, 2u);
    flipped = fr_bit(x, 6u, fr_ld(x, FIGHTER(x)));
    if (part == 8u) {
        if (flipped) {
            return;
        }
        side = UINT32_C(0x3cf5c28f);
        fr_n(x, 2u);
    } else {
        if (!flipped) {
            return;
        }
        side = UINT32_C(0xbcf5c28f);
        fr_n(x, 1u);
    }
    fr_n(x, 2u);
    if (!fr_bit(x, 27u, fr_ld(x, FIGHTER(x)))) {
        return;
    }
    fr_n(x, 2u);
    ring_triple(x, UINT32_C(0x3e19999a), UINT32_C(0x3c23d70a), side);
    fr_fifo(x, UINT32_C(0x37806f6f));
    fr_n(x, 4u);
    ring_push(x, UINT32_C(0x9df0), UINT32_C(0x37006e6e));
    fr_n(x, 2u);
    queue_part(x, UINT32_C(0x98a));
    fr_n(x, 1u);
}

/* Part 9: swaps in the fighter's face texture through 0x7b18. */
static void face_part(fr_ctx *x)
{
    const uint32_t shape = fr_ld(x, fr_ld(x, FIGHTER(x) + 0x190u) + 0x38u);
    uint32_t entry = 0u;
    uint32_t w0 = 0u;
    uint32_t w1 = 0u;
    uint32_t w3 = 0u;
    uint32_t player = 0u;
    uint32_t offset = 0u;
    uint32_t size = 0u;

    fr_n(x, 2u);
    if (fr_bit(x, 25u, fr_ld(x, UINT32_C(0x00500068)))) {
        fr_unsupported(x);
        return;
    }
    fr_cmpo(x, 0u, shape);
    fr_n(x, 3u);
    if (shape == 0u) {
        fr_n(x, 1u);
        return;
    }
    FR_G(x, 0) = 3u;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00007b18), fr_set_mmode_7b18);
    FR_G(x, 0) = fr_ld(x, shape + 8u);
    entry = UINT32_C(0x020e0004) + FR_G(x, 0) * 16u;
    FR_G(x, 0) = entry;
    w0 = fr_ld(x, entry);
    w1 = fr_ld(x, entry + 4u);
    (void)fr_ld(x, entry + 8u);
    w3 = fr_ld(x, entry + 12u);
    offset = w3 >> 16u;
    size = w3 & UINT32_C(0xffff);
    player = fr_ldob(x, FIGHTER(x) + 4u);
    fr_cmpo(x, 0u, player);
    fr_n(x, 8u);
    if (player != 0u) {
        w1 += offset * 4u;
        fr_st(x, UINT32_C(0x005010d0), fr_ld(x, UINT32_C(0x005010d0)) + size);
        fr_n(x, 4u);
    }
    fr_st(x, UINT32_C(0x0050101c), fr_ld(x, UINT32_C(0x0050101c)) + size);
    fr_st(x, FR_G(x, 10) + 0x10u, w0);
    {
        const uint32_t port = FR_G(x, 10) + FR_G(x, 12);
        fr_st(x, port, w0);
        fr_st(x, port + 4u, w1);
        fr_st(x, port + 8u, (player << 8u) + 4u);
        fr_st(x, port + 12u, UINT32_C(0xffffffff));
    }
    FR_G(x, 0) = 1u;
    fr_n(x, 9u);
    fr_call(x, UINT32_C(0x00007b18), fr_set_mmode_7b18);
    fr_n(x, 1u);
}

/* Whether part `part` is in view: its byte at +0x688 (set by 0x19ebc)
 * against the camera's mask at [0x500814]+0xfa. */
static int part_visible(fr_ctx *x, uint32_t part, uint32_t mask)
{
    const uint32_t mark = fr_ldob(x, FIGHTER(x) + 0x688u + part);
    const uint32_t rest = mark & ~mask;

    fr_cmpo(x, 0u, rest);
    fr_n(x, 6u);
    return fr_bit(x, 0u, (rest == 0u ? 1u : 0u) ^ mask);
}

/* The object of part 9 swaps to the shape's +0xc object when the
 * fighter's height at +0x1f8 is above 0.2 (0.4 with bit 15 of +0x1a4). */
static uint32_t part9_object(fr_ctx *x, uint32_t object)
{
    const uint32_t height = fr_ld(x, FIGHTER(x) + 0x1f8u);
    uint32_t limit = UINT32_C(0x3e4ccccd);

    fr_n(x, 3u);
    if (fr_bit(x, 15u, fr_ld(x, FIGHTER(x) + 0x1a4u))) {
        limit = UINT32_C(0x3ecccccd);
        fr_n(x, 1u);
    } else {
        fr_n(x, 2u);
    }
    fr_cmpr(x, limit, height);
    fr_n(x, 2u);
    if (!(fr_f(limit) > fr_f(height))) {
        return object;
    }
    {
        const uint32_t shape = fr_ld(x, fr_ld(x, FIGHTER(x) + 0x190u) + 0x38u);
        fr_cmpo(x, 0u, shape);
        fr_n(x, 3u);
        if (shape != 0u) {
            object = fr_ld(x, shape + 0xcu);
            fr_n(x, 1u);
        }
    }
    return object;
}

/* 0x18ef8 rob_disp. Refused paths: the replay modes of bit 25 of
 * 0x500068, the 0x2a and bit 25 fighter variants, and the foot pattern
 * table at +0x5f0. */
void fr_rob_disp_18ef8(fr_ctx *x)
{
    const uint32_t fighter = FIGHTER(x);
    uint32_t shape = 0u;
    uint32_t mask = 0u;
    uint32_t part = 0u;

    fr_n(x, 2u);
    if (!fr_bit(x, 7u, fr_ld(x, fighter))) {
        return;
    }
    {
        const uint32_t variant = fr_ldob(x, fighter + 0x2au);
        fr_cmpo(x, 0u, variant);
        fr_n(x, 2u);
        if (variant != 0u) {
            fr_unsupported(x);
            return;
        }
    }
    if ((fr_ld(x, UINT32_C(0x00500068)) & (UINT32_C(1) << 25u)) != 0u) {
        fr_unsupported(x);
        return;
    }
    fr_n(x, 2u);
    if (!fr_bit(x, 5u, fr_ld(x, UINT32_C(0x00508000)))) {
        fr_n(x, 2u);
        (void)fr_bit(x, 25u, fr_ld(x, UINT32_C(0x00500068)));
    }
    fr_st(x, fighter + 0x700u, fr_ld(x, fighter + 0x700u) & ~UINT32_C(0x40));
    shape = fr_ld(x, fr_ld(x, fighter + 0x190u) + 0x38u);
    fr_cmpo(x, 0u, shape);
    fr_n(x, 6u);
    if (shape != 0u) {
        fr_st(x, fighter + 0x64u, fr_ld(x, shape));
        fr_st(x, fighter + 0x44u, fr_ld(x, shape + 4u));
        fr_n(x, 4u);
    }
    fr_n(x, 4u);
    if (fr_bit(x, 25u, fr_ld(x, fighter))) {
        fr_unsupported(x);
        return;
    }
    mask = fr_ldob(x, fr_ld(x, UINT32_C(0x00500814)) + 0xfau);
    fr_n(x, 3u);
    for (part = 0u; part < 16u; ++part) {
        uint32_t object = 0u;

        fr_n(x, 2u);
        (void)fr_bit(x, 25u, fr_ld(x, UINT32_C(0x00500068)));
        if (part_visible(x, part, mask)) {
            fr_fifo(x, UINT32_C(0x00800101));
            fr_fifo(x, UINT32_C(0x1b803737));
            fr_fifo(x, fr_ldob(x, fighter + 4u));
            fr_fifo(x, part * 12u);
            object = fr_ld(x, fighter + 0x40u + part * 4u);
            {
                const uint32_t feet = fr_ld(x, fighter + 0x5f0u);
                fr_cmpo(x, 0u, feet);
                fr_n(x, 11u);
                if (feet != 0u) {
                    fr_unsupported(x);
                    return;
                }
            }
            fr_cmpi(x, 5u, part);
            fr_n(x, 1u);
            if (part != 5u) {
                fr_cmpi(x, 8u, part);
                fr_n(x, 1u);
            }
            if (part == 5u || part == 8u) {
                const uint32_t hands = fr_ld(x, fighter + 0x67cu);
                fr_cmpo(x, 0u, hands);
                fr_n(x, 2u);
                if (hands != 0u) {
                    FR_G(x, 0) = part;
                    fr_n(x, 1u);
                    fr_call(x, UINT32_C(0x00019e34), fr_set_te_ptn_19e34);
                    object = FR_G(x, 1);
                    fr_n(x, 1u);
                }
            }
            fr_cmpi(x, 9u, part);
            fr_n(x, 1u);
            if (part == 9u) {
                object = part9_object(x, object);
            }
            fr_n(x, 2u);
            (void)fr_bit(x, 25u, fr_ld(x, UINT32_C(0x00500068)));
            fr_n(x, 3u);
            queue_part(x, object);
            fr_n(x, 2u);
            switch (part) {
            case 2u:
                head_part(x);
                break;
            case 5u:
            case 8u:
                fist_part(x, part);
                break;
            case 9u:
                face_part(x);
                break;
            default:
                break;
            }
            if (x->status != VF2_OK) {
                return;
            }
            fr_fifo(x, UINT32_C(0x01000202));
            fr_n(x, 2u);
        }
        fr_cmpo(x, part + 1u, 16u);
        fr_n(x, 2u);
    }
    fr_n(x, 2u);
    if (fr_bit(x, 24u, fr_ld(x, fighter))) {
        fr_fifo(x, UINT32_C(0x00800101));
        fr_fifo(x, UINT32_C(0x03000606));
        fr_fifo(x, fr_ld(x, fighter + 0x1f4u));
        fr_fifo(x, UINT32_C(0x3dcccccd));
        fr_fifo(x, fr_ld(x, fighter + 0x1fcu));
        fr_n(x, 12u);
        ring_push(x, fr_ldis(x, fighter + 0x616u), UINT32_C(0x36806d6d));
        fr_fifo(x, UINT32_C(0x03800707));
        fr_fifo(x, UINT32_C(0x3f800000));
        fr_fifo(x, UINT32_C(0x3f800000));
        fr_fifo(x, UINT32_C(0x40400000));
        fr_n(x, 10u);
        ring_push(x, UINT32_C(0x4000), UINT32_C(0x36006c6c));
        FR_G(x, 1) = 0u;
        FR_G(x, 0) = UINT32_C(0x129);
        fr_n(x, 2u);
        fr_call(x, UINT32_C(0x00007c60), fr_set_obj_7c60);
        fr_fifo(x, UINT32_C(0x01000202));
        fr_n(x, 2u);
    }
    fr_n(x, 1u);
    fr_n(x, 2u);
    (void)fr_bit(x, 25u, fr_ld(x, UINT32_C(0x00500068)));
}
