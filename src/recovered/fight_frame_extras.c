/* Mirror pass, name plates, the ring marker and the hat check of the
 * in-fight frame (see fight_frame_internal.h). */
#include "fight_frame_internal.h"

#define PROFILE_INDEX UINT32_C(0x00500064)
#define PROFILES UINT32_C(0x0006eea0)
#define RING_INDEX UINT32_C(0x005001e4)
#define RING_BASE UINT32_C(0x0090e000)
#define NAME_PLATES UINT32_C(0x0050b100)
#define NAME_PLATE_COUNT UINT32_C(0x0201ee54)

static uint32_t profile_base(fr_ctx *x)
{
    return fr_ldob(x, PROFILE_INDEX) << 8u;
}

static void queue_object(fr_ctx *x, uint32_t id)
{
    FR_G(x, 1) = 0u;
    FR_G(x, 0) = id;
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x00007c60), fr_set_obj_7c60);
}

/* `stt` of three words to the coprocessor port. */
static void fifo_triple(fr_ctx *x, uint32_t from)
{
    const uint32_t port = FR_G(x, 11) + FR_G(x, 12);

    fr_st(x, port, fr_ld(x, from));
    fr_st(x, port + 4u, fr_ld(x, from + 4u));
    fr_st(x, port + 8u, fr_ld(x, from + 8u));
}

/* A roll angle pushed to the ring with its rotate command; no push for
 * a zero angle (6 instructions when taken). */
static void push_roll(fr_ctx *x, uint32_t roll)
{
    fr_cmpi(x, 0u, roll);
    if (roll != 0u) {
        const uint32_t index = fr_ld(x, RING_INDEX);
        fr_st(x, RING_BASE + index, roll);
        fr_stob(x, RING_INDEX, index + 4u);
        fr_fifo(x, UINT32_C(0x36806d6d));
        fr_n(x, 6u);
    }
}

/* 0x20400 mirror_disp: the mirror floor piece of feature bit 5 stages. */
void fr_mirror_disp_20400(fr_ctx *x)
{
    const uint32_t base = profile_base(x);
    const uint32_t features = fr_ldos(x, PROFILES + base);
    uint32_t id = 0u;
    uint32_t scale = 0u;

    fr_n(x, 4u);
    if (!fr_bit(x, 5u, features)) {
        return;
    }
    id = fr_ldos(x, UINT32_C(0x0006ee9c) + base);
    fr_cmpo(x, UINT32_C(0xffff), id);
    fr_n(x, 3u);
    if (id == UINT32_C(0xffff)) {
        return;
    }
    fr_fifo(x, UINT32_C(0x00800101));
    scale = fr_divr(UINT32_C(0x40c00000), fr_ld(x, UINT32_C(0x0050a00c)));
    fr_fifo(x, UINT32_C(0x03800707));
    fr_fifo(x, scale);
    fr_fifo(x, UINT32_C(0x3f800000));
    fr_fifo(x, scale);
    fr_n(x, 11u);
    queue_object(x, id);
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 2u);
}

/* 0x20488 mirror_rob_disp: the fighters drawn upside down on feature
 * bit 5 stages, which the gate refuses. */
void fr_mirror_rob_disp_20488(fr_ctx *x)
{
    const uint32_t features = fr_ldos(x, PROFILES + profile_base(x));

    fr_n(x, 4u);
    if (fr_bit(x, 5u, features)) {
        fr_unsupported(x);
    }
}

/* One name plate record of 32 bytes: +0 flags (bit 0 hides it),
 * +4 position, +0x12 roll, +0x18 or +0x1c object. */
static void name_plate(fr_ctx *x, uint32_t plate, uint32_t object)
{
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x03000606));
    fifo_triple(x, plate + 4u);
    fr_n(x, 8u);
    push_roll(x, fr_ldis(x, plate + 0x12u));
    queue_object(x, object);
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 2u);
}

/* Steps to the next record: 4 instructions with the loop test. Returns
 * whether the loop goes on. */
static int next_plate(fr_ctx *x, uint32_t *plate, uint32_t *left)
{
    const uint32_t count = *left;

    *plate += 32u;
    fr_cmpo(x, 1u, count);
    *left = count - 1u;
    fr_n(x, 4u);
    return 1u < count;
}

/* 0x21864 name_char_disp: the fighters' name plates. */
void fr_name_char_disp_21864(fr_ctx *x)
{
    uint32_t plate = NAME_PLATES;
    uint32_t left = 0u;

    fr_n(x, 2u);
    if (!fr_bit(x, 7u, fr_ld(x, FR_G(x, 13)))) {
        return;
    }
    left = fr_ld(x, NAME_PLATE_COUNT);
    fr_n(x, 2u);
    do {
        fr_n(x, 2u);
        if (!fr_bit(x, 0u, fr_ld(x, plate))) {
            fr_n(x, 1u);
            name_plate(x, plate, fr_ld(x, plate + 0x18u));
        }
    } while (next_plate(x, &plate, &left));
}

/* 0x21904 name_char_kage_disp: the name plates' shadows. */
void fr_name_char_kage_disp_21904(fr_ctx *x)
{
    uint32_t plate = NAME_PLATES;
    uint32_t left = 0u;

    fr_n(x, 2u);
    if (!fr_bit(x, 7u, fr_ld(x, FR_G(x, 13)))) {
        return;
    }
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x34006868));
    fr_fifo(x, UINT32_C(0x00003d00));
    left = fr_ld(x, NAME_PLATE_COUNT);
    fr_n(x, 8u);
    do {
        fr_n(x, 2u);
        if (!fr_bit(x, 0u, fr_ld(x, plate))) {
            const uint32_t object = fr_ld(x, plate + 0x1cu);
            fr_cmpo(x, 0u, object);
            fr_n(x, 2u);
            if (object != 0u) {
                name_plate(x, plate, object);
            }
        }
    } while (next_plate(x, &plate, &left));
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 2u);
}

/* 0x56ee0: the spinning ring marker of the training mode, at the
 * position held by the record at [0x500814]. */
void fr_sub_56ee0(fr_ctx *x)
{
    const uint32_t record = fr_ld(x, UINT32_C(0x00500814));
    const uint32_t shown = fr_ldob(x, record + 0xb0u);
    uint32_t angle = 0u;

    fr_cmpo(x, 1u, shown);
    fr_n(x, 3u);
    if (shown != 1u) {
        return;
    }
    fr_n(x, 2u);
    if (fr_bit(x, 9u, fr_ld(x, UINT32_C(0x00508000)))) {
        return;
    }
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x03000606));
    fr_fifo(x, fr_ld(x, record + 0xb4u));
    fr_fifo(x, fr_ld(x, record + 0xb8u));
    fr_fifo(x, fr_ld(x, record + 0xbcu));
    fr_fifo(x, UINT32_C(0x03800707));
    fr_fifo(x, UINT32_C(0x3dcccccd));
    fr_fifo(x, UINT32_C(0x3dcccccd));
    fr_fifo(x, UINT32_C(0x3dcccccd));
    angle = fr_ldos(x, record + 0xb2u) + UINT32_C(0x200);
    fr_stos(x, record + 0xb2u, angle);
    fr_n(x, 24u);
    push_roll(x, fr_ldis(x, record + 0xb2u));
    queue_object(x, UINT32_C(0x164));
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 3u);
}

/* 0x62fac hat_off_disp: the fighter's knocked-off hat. This ports the
 * paths that draw nothing; a hat in flight (bit 0 of +0x700) is
 * refused. */
void fr_hat_off_disp_62fac(fr_ctx *x)
{
    const uint32_t fighter = FR_G(x, 7);
    uint32_t state = 0u;
    uint32_t pose = 0u;

    fr_n(x, 2u);
    if (!fr_bit(x, 25u, fr_ld(x, UINT32_C(0x00500068)))) {
        const uint32_t mask = fr_ldob(x, FR_G(x, 13) + 0xfau);
        const uint32_t bit = fr_ldob(x, fighter + 0x756u);
        const uint32_t rest = bit & ~mask;
        uint32_t flag = 0u;

        fr_cmpo(x, 0u, rest);
        flag = (rest == 0u ? 1u : 0u) ^ mask;
        fr_n(x, 7u);
        if (!fr_bit(x, 0u, flag)) {
            return;
        }
    }
    FR_G(x, 8) = fr_ld(x, UINT32_C(0x00500804) +
                              (1u - fr_ldob(x, fighter + 4u)) * 4u);
    {
        const uint32_t knock = fr_ld(x, UINT32_C(0x00500230));
        fr_cmpo(x, 0u, knock);
        fr_n(x, 5u);
        if (knock != 0u) {
            fr_n(x, 2u);
            if (fr_bit(x, 1u, fr_ld(x, fighter + 0x700u))) {
                fr_n(x, 2u);
                if (fr_bit(x, 3u, fr_ld(x, fighter + 0x700u))) {
                    fr_st(x, fighter + 0x700u, fr_ld(x, fighter + 0x700u) | 0x10u);
                    pose = fr_ldob(x, fighter + 0x1b0u);
                    fr_cmpo(x, 3u, pose);
                    fr_n(x, 5u);
                    if (pose == 3u) {
                        fr_st(x, fighter + 0x48u, UINT32_C(0xad2));
                        fr_n(x, 2u);
                    }
                    fr_cmpo(x, 16u, pose);
                    fr_n(x, 1u);
                    if (pose == 16u) {
                        fr_st(x, fighter + 0x48u, UINT32_C(0xac5));
                        fr_n(x, 2u);
                    }
                }
            }
        }
    }
    state = fr_ld(x, fighter + 0x700u);
    fr_n(x, 2u);
    if (fr_bit(x, 0u, state)) {
        fr_unsupported(x);
        return;
    }
    fr_st(x, fighter + 0x700u, fr_ld(x, fighter + 0x700u) & ~UINT32_C(2));
    fr_n(x, 3u);
}
