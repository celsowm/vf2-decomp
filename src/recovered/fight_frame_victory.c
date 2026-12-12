/* Camera mode 4 (0x6aec4): the camera that frames the winner after the
 * replay. The 0x500860 task (+0x50 aim, +0x64 angle, +0x74/+0x78 the
 * winner and loser) and the camera task (0x500814: +0x18 position,
 * +0x24 pitch, +0x26 heading) are updated through the geometry
 * coprocessor's FIFO, which this port drives as an external device. */
#include "fight_frame_internal.h"

#define WIN_TASK UINT32_C(0x00500860)
#define CAMERA_TASK UINT32_C(0x00500814)
#define F_HALF UINT32_C(0x3f000000)

static uint32_t tgp_distance(fr_ctx *x, const uint32_t a[3],
                             const uint32_t b[3])
{
    fr_fifo(x, UINT32_C(0x16002c2c));
    fr_fifo(x, a[0]);
    fr_fifo(x, b[0]);
    fr_fifo(x, a[1]);
    fr_fifo(x, b[1]);
    fr_fifo(x, a[2]);
    fr_fifo(x, b[2]);
    return fr_fifo_read(x);
}

static uint32_t tgp_heading(fr_ctx *x, uint32_t a, uint32_t b, uint32_t c,
                            uint32_t d)
{
    fr_fifo(x, UINT32_C(0x17802f2f));
    fr_fifo(x, a);
    fr_fifo(x, b);
    fr_fifo(x, c);
    fr_fifo(x, d);
    return fr_fifo_read(x);
}

static void load3(fr_ctx *x, uint32_t address, uint32_t out[3])
{
    out[0] = fr_ld(x, address);
    out[1] = fr_ld(x, address + 4u);
    out[2] = fr_ld(x, address + 8u);
}

static void store3(fr_ctx *x, uint32_t address)
{
    fr_st(x, address, FR_G(x, 0));
    fr_st(x, address + 4u, FR_G(x, 1));
    fr_st(x, address + 8u, FR_G(x, 2));
}

/* 0x6b074: the point to look at: the loser (+0x78) when the 0x500068
 * continue bit of the winning side (18 for side 1, 19 for side 2) is
 * set, else the middle of the two fighters, whose heading from the
 * loser to the winner, plus +0x66, goes to +0x64. */
static void aim_point_6b074(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 5);
    const uint32_t winner = fr_ld(x, task + 0x74u);
    const uint32_t loser = fr_ld(x, task + 0x78u);
    const uint32_t flags = fr_ld(x, task + 0x5cu);
    const uint32_t side = fr_ldob(x, UINT32_C(0x0050004d));
    uint32_t w[3];
    uint32_t l[3];
    uint32_t a = 0u;
    uint32_t b = 0u;
    uint32_t c = 0u;
    uint32_t d = 0u;
    uint32_t i = 0u;

    fr_n(x, 5u);
    fr_cmpo(x, 0u, side);
    fr_n(x, 1u);
    if (fr_bit(x, side != 0u ? 19u : 18u, flags)) {
        load3(x, loser + 0x1f4u, l);
        for (i = 0u; i < 3u; ++i) {
            FR_G(x, i) = l[i];
        }
        fr_n(x, 2u);
        return;
    }
    load3(x, winner + 0x1f4u, w);
    load3(x, loser + 0x1f4u, l);
    for (i = 0u; i < 3u; ++i) {
        FR_G(x, i) = fr_mulr(F_HALF, fr_addr(l[i], w[i]));
    }
    a = w[0];
    b = w[2];
    c = l[0];
    d = l[2];
    fr_n(x, 9u + 4u + 2u);
    fr_cmpo(x, 0u, side);
    if (side != 0u) {
        a = l[0];
        c = w[0];
        b = l[2];
        d = w[2];
        fr_n(x, 6u);
    }
    fr_stos(x, task + 0x64u,
            tgp_heading(x, b, d, c, a) + fr_ldos(x, task + 0x66u));
    fr_n(x, 7u + 3u);
}

/* 0x6b130: step g0..g2 from the point at g3 toward the target in g0..g2
 * by at most g4, with the height step scaled by 0.3. */
static void approach_6b130(fr_ctx *x)
{
    uint32_t from[3];
    uint32_t target[3];
    uint32_t distance = 0u;
    uint32_t scale = 0u;
    uint32_t i = 0u;

    load3(x, FR_G(x, 3), from);
    for (i = 0u; i < 3u; ++i) {
        target[i] = FR_G(x, i);
    }
    {
        const uint32_t a[3] = {from[0], from[1], from[2]};
        distance = tgp_distance(x, a, target);
    }
    fr_cmpr(x, distance, FR_G(x, 4));
    fr_n(x, 1u + 9u + 2u);
    if (fr_f(distance) <= fr_f(FR_G(x, 4))) {
        return;
    }
    FR_G(x, 0) = fr_subr(from[0], FR_G(x, 0));
    FR_G(x, 1) = fr_mulr(UINT32_C(0x3e99999a), fr_subr(from[1], FR_G(x, 1)));
    FR_G(x, 2) = fr_subr(from[2], FR_G(x, 2));
    scale = fr_divr(distance, FR_G(x, 4));
    for (i = 0u; i < 3u; ++i) {
        FR_G(x, i) = fr_addr(from[i], fr_mulr(scale, FR_G(x, i)));
    }
    fr_n(x, 12u);
}

/* 0x6af94: put the camera g3 away from the aim point g0..g2 on the
 * +0x64 heading, at the camera task's height. */
static void orbit_6af94(fr_ctx *x)
{
    const uint32_t angle =
        fr_ldos(x, FR_G(x, 5) + 0x64u) - (UINT32_C(1) << 14u);
    uint32_t dx = 0u;
    uint32_t dz = 0u;

    fr_fifo(x, UINT32_C(0x12802525));
    fr_fifo(x, angle);
    fr_fifo(x, FR_G(x, 3));
    dx = fr_fifo_read(x);
    fr_fifo(x, UINT32_C(0x12002424));
    fr_fifo(x, angle);
    fr_fifo(x, FR_G(x, 3));
    dz = fr_fifo_read(x);
    FR_G(x, 0) = fr_addr(dx, FR_G(x, 0));
    FR_G(x, 2) = fr_addr(dz, FR_G(x, 2));
    FR_G(x, 1) = fr_ld(x, FR_G(x, 6) + 0x1cu);
    fr_n(x, 3u + 5u + 5u + 3u);
}

/* 0x6afe0: aim the camera at g0..g2 from the 0x500860 aim point: the
 * pitch (+0x24, at most 0x2000) and the heading (+0x26). */
static void look_6afe0(fr_ctx *x)
{
    uint32_t aim[3];
    uint32_t cam[3];
    uint32_t distance = 0u;
    uint32_t slope = 0u;
    uint32_t pitch = 0u;
    uint32_t i = 0u;

    load3(x, FR_G(x, 5) + 0x50u, aim);
    for (i = 0u; i < 3u; ++i) {
        cam[i] = FR_G(x, i);
    }
    distance = tgp_distance(x, cam, aim);
    fr_cmpr(x, distance, UINT32_C(0x3c23d70a));
    fr_n(x, 1u + 9u + 3u);
    if (!(fr_f(distance) > fr_f(UINT32_C(0x3c23d70a)))) {
        distance = UINT32_C(0x3c23d70a);
        fr_n(x, 1u);
    }
    slope = fr_divr(distance, fr_subr(FR_G(x, 1), aim[1]));
    fr_fifo(x, UINT32_C(0x13002626));
    fr_fifo(x, slope);
    pitch = fr_fifo_read_short(x);
    fr_cmpi(x, pitch, UINT32_C(0x2000));
    fr_n(x, 2u + 4u + 2u);
    if (!((int32_t)pitch < 0x2000)) {
        pitch = UINT32_C(0x2000);
        fr_n(x, 1u);
    }
    fr_stos(x, FR_G(x, 6) + 0x24u, pitch);
    fr_stos(x, FR_G(x, 6) + 0x26u,
            tgp_heading(x, FR_G(x, 2), aim[2], aim[0], FR_G(x, 0)));
    fr_n(x, 1u + 7u + 1u);
}

void fr_camera_victory_6aec4(fr_ctx *x)
{
    const uint32_t f1 = fr_ld(x, UINT32_C(0x00500804));
    const uint32_t f2 = fr_ld(x, UINT32_C(0x00500808));
    uint32_t a[3];
    uint32_t b[3];
    uint32_t span = 0u;
    uint32_t i = 0u;

    FR_G(x, 5) = fr_ld(x, WIN_TASK);
    FR_G(x, 6) = fr_ld(x, CAMERA_TASK);
    load3(x, f1 + 0x1f4u, a);
    load3(x, f2 + 0x1f4u, b);
    fr_n(x, 8u);
    fr_cmpo(x, 1u, fr_ldob(x, UINT32_C(0x0050004d)));
    if (fr_ldob(x, UINT32_C(0x0050004d)) != 1u) {
        uint32_t t = 0u;

        for (i = 0u; i < 3u; ++i) {
            t = a[i];
            a[i] = b[i];
            b[i] = t;
        }
        fr_n(x, 2u);
    }
    for (i = 0u; i < 3u; ++i) {
        FR_G(x, i) = a[i];
    }
    span = tgp_distance(x, a, b);
    span = fr_addr(UINT32_C(0x40000000), fr_mulr(UINT32_C(0x3fc00000), span));
    fr_n(x, 9u + 4u);
    fr_call(x, UINT32_C(0x0006b074), aim_point_6b074);
    FR_G(x, 3) = FR_G(x, 5) + 0x50u;
    FR_G(x, 4) = UINT32_C(0x3dcccccd);
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x0006b130), approach_6b130);
    store3(x, FR_G(x, 5) + 0x50u);
    FR_G(x, 3) = span;
    fr_n(x, 2u);
    fr_call(x, UINT32_C(0x0006af94), orbit_6af94);
    FR_G(x, 3) = FR_G(x, 6) + 0x18u;
    FR_G(x, 4) = UINT32_C(0x3d4ccccd);
    fr_cmpr(x, span, UINT32_C(0x41000000));
    fr_n(x, 5u);
    if (!(fr_f(span) < fr_f(UINT32_C(0x41000000)))) {
        FR_G(x, 4) = UINT32_C(0x3dcccccd);
        fr_n(x, 1u);
    }
    fr_call(x, UINT32_C(0x0006b130), approach_6b130);
    store3(x, FR_G(x, 6) + 0x18u);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x0006afe0), look_6afe0);
}
