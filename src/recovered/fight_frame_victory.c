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

/* Set the initial replay orbit from the two recorded fighter positions. */
static void replay_orbit_start_6ad90(fr_ctx *x)
{
    uint32_t a[3], b[3];
    uint32_t span, heading, offset;
    FR_G(x, 5) = fr_ld(x, WIN_TASK);
    FR_G(x, 6) = fr_ld(x, CAMERA_TASK);
    const uint32_t replay = FR_G(x, 5);
    const uint32_t camera = FR_G(x, 6);
    const uint32_t first = fr_ld(x, replay + 0x74u);
    const uint32_t second = fr_ld(x, replay + 0x78u);

    load3(x, first + 0x1f4u, a);
    load3(x, second + 0x1f4u, b);
    for (unsigned i = 0u; i < 3u; ++i) FR_G(x, i) = a[i];
    heading = tgp_heading(x, a[2], b[2], b[0], a[0]);
    span = fr_addr(0x40000000u, fr_mulr(0x3fc00000u, tgp_distance(x, a, b)));
    offset = ((fr_ldob(x, 0x500055u) & 3u) + 1u) << 13;
    fr_stos(x, replay + 0x66u, offset);
    fr_stos(x, replay + 0x64u, heading + offset);
    fr_n(x, 6u + 7u + 9u + 4u + 8u);
    fr_call(x, 0x6b074u, aim_point_6b074);
    store3(x, replay + 0x50u);
    FR_G(x, 3) = span;
    fr_n(x, 2u);
    fr_call(x, 0x6af94u, orbit_6af94);

    const uint32_t action = fr_ldos(x, first + 0x1a8u);
    fr_cmpo(x, action, 0x323u);
    fr_n(x, 3u);
    int high = action == 0x323u;
    for (unsigned i = 0u; !high && i < 2u; ++i) {
        const uint32_t y = fr_ld(x, (i == 0u ? first : second) + 0x1cu);
        fr_cmpr(x, y, 0x3fa66666u);
        fr_n(x, i == 0u ? 4u : 3u);
        high = fr_f(y) > fr_f(0x3fa66666u);
    }
    if (high) {
        FR_G(x, 1) = 0x3e4ccccdu;
        fr_n(x, 2u);
    } else {
        const uint32_t rotation = fr_ldos(x, replay + 0x66u);
        fr_cmpo(x, rotation, 0u);
        fr_n(x, 3u);
        int close = rotation == 0u;
        if (!close) {
            fr_cmpo(x, rotation, 0x8000u);
            fr_n(x, 2u);
            close = rotation == 0x8000u;
        }
        if (!close) {
            close = fr_bit(x, 0u, fr_ldos(x, first + 0x1aau));
            fr_n(x, 2u);
        }
        FR_G(x, 1) = close ? 0x40600000u : 0x3fc00000u;
        fr_n(x, close ? 2u : 1u);
    }
    store3(x, camera + 0x18u);
    fr_n(x, 1u);
    fr_call(x, 0x6afe0u, look_6afe0);
    fr_stob(x, camera + 0x40u, fr_ldob(x, camera + 0x40u) + 1u);
    fr_n(x, 3u);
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

/* Clamp the result camera's height for the two stage profiles that
 * provide an explicit upper bound. */
static void result_height_6bf64(fr_ctx *x)
{
    const uint32_t profile = fr_ldob(x, 0x500064u);

    fr_cmpo(x, 9u, profile);
    fr_n(x, 3u);
    if (profile != 9u) {
        fr_cmpo(x, 4u, profile);
        fr_n(x, 2u);
        if (profile != 4u) return;
    }
    const uint32_t cap = fr_ld(x, FR_G(x, 5) + 0x54u);
    fr_cmpr(x, FR_G(x, 1), cap);
    fr_n(x, 3u);
    if (x->cpu->compare_result == VF2_I960_COMPARE_GREATER) {
        FR_G(x, 1) = cap;
        fr_n(x, 1u);
    }
}

static void result_camera_6b27c(fr_ctx *x)
{
    uint32_t aim[3];

    FR_G(x, 5) = fr_ld(x, WIN_TASK);
    FR_G(x, 6) = fr_ld(x, CAMERA_TASK);
    load3(x, fr_ld(x, FR_G(x, 5) + 0x74u) + 0x1f4u, aim);
    for (unsigned i = 0u; i < 3u; ++i) FR_G(x, i) = aim[i];
    FR_G(x, 3) = FR_G(x, 5) + 0x50u;
    FR_G(x, 4) = 0x3c23d70au;
    fr_n(x, 7u);
    x->cpu->ip = 0x6b2a8u;
    fr_call(x, 0x6b130u, approach_6b130);
    store3(x, FR_G(x, 5) + 0x50u);
    load3(x, FR_G(x, 5) + 0x44u, aim);
    for (unsigned i = 0u; i < 3u; ++i) FR_G(x, i) = aim[i];
    FR_G(x, 3) = FR_G(x, 6) + 0x18u;
    FR_G(x, 4) = 0x3c23d70au;
    fr_n(x, 4u);
    x->cpu->ip = 0x6b2c0u;
    fr_call(x, 0x6b130u, approach_6b130);
    x->cpu->ip = 0x6b2c4u;
    fr_call(x, 0x6bf64u, result_height_6bf64);
    store3(x, FR_G(x, 6) + 0x18u);
    const uint32_t minimum = 0x3dcccccdu;
    const uint32_t height = fr_ld(x, FR_G(x, 6) + 0x1cu);
    fr_cmpr(x, height, minimum);
    fr_n(x, 5u);
    if (!fr_ge(x)) {
        fr_st(x, FR_G(x, 6) + 0x1cu, minimum);
        fr_n(x, 1u);
    }
    x->cpu->ip = 0x6b2e4u;
    fr_call(x, 0x6afe0u, look_6afe0);
}

/* Some camera profiles mark the opposite character for the next
 * scene when the heading shows the stage's constrained side. */
static void result_mark_6bf98(fr_ctx *x)
{
    const uint32_t profile = fr_ldob(x, 0x500064u);
    const uint32_t camera = FR_G(x, 6);

    fr_cmpo(x, profile, 5u);
    fr_n(x, 4u);
    if (profile == 5u) {
        const uint32_t heading = fr_ldos(x, camera + 0x26u);
        fr_cmpo(x, heading, 0x9c71u);
        fr_n(x, 3u);
        if (heading < 0x9c71u) return;
        fr_cmpo(x, heading, 0xe38eu);
        fr_n(x, 2u);
        if (heading > 0xe38eu) return;
        fr_n(x, 1u);
    } else {
        fr_cmpo(x, profile, 6u);
        fr_n(x, 2u);
        if (profile == 6u) {
            fr_n(x, 1u);
        } else {
            fr_cmpo(x, profile, 8u);
            fr_n(x, 2u);
            if (profile != 8u) {
                fr_n(x, 1u);
                return;
            }
            const uint32_t heading = fr_ldos(x, camera + 0x26u);
            fr_cmpo(x, heading, 0xf1c7u);
            fr_n(x, 3u);
            if (heading <= 0xf1c7u) {
                fr_cmpo(x, heading, 0x871cu);
                fr_n(x, 2u);
                if (heading >= 0x871cu) {
                    fr_n(x, 1u);
                    return;
                }
            }
        }
    }

    const uint32_t side = fr_ldob(x, FR_G(x, 0) + 4u);
    const uint32_t other = fr_ld(x, 0x500804u + 4u * (1u - side));
    const uint32_t action = fr_ld(x, other + 0x1a4u);
    fr_n(x, 5u);
    if (fr_bit(x, 22u, action)) {
        fr_st(x, 0x500068u, fr_ld(x, 0x500068u) | (1u << 24u));
        fr_n(x, 3u);
    } else {
        fr_cmpo(x, 0u, side);
        fr_stob(x, camera + 0x2d4u, side == 0u ? 1u : 2u);
        fr_n(x, side == 0u ? 5u : 4u);
    }
}

static void result_camera_begin_6b19c(fr_ctx *x)
{
    uint32_t aim[3], offset[3], yaw, type, slot, table;

    FR_G(x, 5) = fr_ld(x, WIN_TASK);
    FR_G(x, 6) = fr_ld(x, CAMERA_TASK);
    const uint32_t winner = fr_ld(x, FR_G(x, 5) + 0x74u);
    (void)fr_ld(x, FR_G(x, 5) + 0x78u);
    fr_st(x, FR_G(x, 6), fr_ld(x, FR_G(x, 6)) & ~(1u << 3u));
    fr_st(x, FR_G(x, 6), fr_ld(x, FR_G(x, 6)) & ~(1u << 4u));
    load3(x, winner + 0x1f4u, aim);
    for (unsigned i = 0u; i < 3u; ++i) FR_G(x, i) = aim[i];
    store3(x, FR_G(x, 5) + 0x50u);
    yaw = fr_ldos(x, winner + 0x26u);
    type = fr_ldob(x, winner + 0x1b1u);
    fr_cmpo(x, 8u, type);
    fr_n(x, 15u);
    if (type == 8u) {
        fr_st(x, FR_G(x, 6), fr_ld(x, FR_G(x, 6)) | (1u << 4u));
        yaw -= 0x4000u;
        fr_n(x, 5u);
    }
    slot = 12u * (fr_ldob(x, 0x500055u) & 3u);
    table = type == 8u ? 0x7be58u : type == 10u ? 0x7be88u : 0x7be28u;
    load3(x, table + slot, offset);
    fr_cmpo(x, 10u, type);
    fr_n(x, type == 8u || type == 10u ? 8u : 7u);

    fr_fifo(x, 0x2d805b5bu);
    fr_fifo(x, yaw);
    fr_fifo(x, offset[0]);
    fr_fifo(x, offset[2]);
    FR_G(x, 0) = fr_addr(FR_G(x, 0), fr_fifo_read(x));
    FR_G(x, 1) = fr_addr(FR_G(x, 1), offset[1]);
    FR_G(x, 2) = fr_addr(FR_G(x, 2), fr_fifo_read(x));
    fr_n(x, 11u);
    x->cpu->ip = 0x6b25cu;
    fr_call(x, 0x6bf64u, result_height_6bf64);
    store3(x, FR_G(x, 5) + 0x44u);
    store3(x, FR_G(x, 6) + 0x18u);
    fr_n(x, 2u);
    x->cpu->ip = 0x6b268u;
    fr_call(x, 0x6afe0u, look_6afe0);
    FR_G(x, 0) = fr_ld(x, FR_G(x, 5) + 0x78u);
    fr_n(x, 1u);
    x->cpu->ip = 0x6b270u;
    fr_call(x, 0x6bf98u, result_mark_6bf98);
    fr_stob(x, FR_G(x, 6) + 0x40u, fr_ldob(x, FR_G(x, 6) + 0x40u) + 1u);
    fr_n(x, 3u);
    result_camera_6b27c(x);
}

/* Result modes 7/8: start from a fighter's head, then slowly pull the
 * camera out along their heading. If the loser can still pose, the
 * alternate result selects them instead; otherwise it skips to mode 9. */
static void result_head(fr_ctx *x, uint32_t fighter, int use_special_head)
{
    uint32_t head[3];
    load3(x, fighter + 0x20cu, head);
    fr_n(x, 1u);
    if (use_special_head) {
        const uint32_t type = fr_ldob(x, fighter + 0x1b1u);
        fr_cmpo(x, 8u, type);
        fr_n(x, 2u);
        if (type == 8u) {
            load3(x, fighter + 0x260u, head);
            fr_n(x, 1u);
        }
        fr_cmpo(x, 10u, type);
        fr_n(x, 1u);
        if (type == 10u) {
            load3(x, fighter + 0x260u, head);
            fr_n(x, 1u);
        }
    }
    for (unsigned i = 0u; i < 3u; ++i) FR_G(x, i) = head[i];
}

static void result_orbit_heading(fr_ctx *x, uint32_t fighter)
{
    const uint32_t type = fr_ldob(x, fighter + 0x1b1u);
    const uint32_t yaw = fr_ldos(x, fighter + 0x26u);
    fr_cmpo(x, 1u, type);
    fr_n(x, type == 1u ? 7u : 6u);
    fr_stos(x, FR_G(x, 5) + 0x64u, yaw + (type == 1u ? 0x9000u : 0x8000u));
}

static void result_orbit_begin_6b2e8(fr_ctx *x)
{
    fr_stos(x, FR_G(x, 13) + 0x42u, 1u);
    FR_G(x, 5) = fr_ld(x, WIN_TASK);
    FR_G(x, 6) = fr_ld(x, CAMERA_TASK);
    uint32_t focus = fr_ld(x, FR_G(x, 5) + 0x74u);
    uint32_t other = fr_ld(x, FR_G(x, 5) + 0x78u);
    const uint32_t side = fr_ldob(x, 0x50004cu);
    const uint32_t camera = FR_G(x, 6);
    int alternate = 0;
    fr_n(x, 8u);
    fr_cmpo(x, 0u, side);
    if (side == 0u) {
        const uint32_t choice = fr_ldob(x, 0x50004eu);
        fr_cmpo(x, 0u, choice);
        alternate = choice != 0u;
        fr_n(x, alternate ? 2u : 3u);
    } else {
        fr_cmpo(x, 1u, side);
        fr_n(x, 1u);
        if (side == 1u) {
            const uint32_t choice = fr_ldob(x, 0x50004eu);
            fr_cmpo(x, 1u, choice);
            alternate = choice != 1u;
            fr_n(x, 2u);
        } else {
            fr_n(x, 1u);
        }
    }

    if (alternate) {
        fr_st(x, camera, fr_ld(x, camera) | 8u);
        const uint32_t ready = fr_ldos(x, other + 0x1acu);
        fr_cmpo(x, 0u, ready);
        fr_n(x, 5u);
        int skip_pose = ready == 0u;
        if (!skip_pose) {
            skip_pose = fr_bit(x, 16u, fr_ld(x, other + 0x1a4u));
            fr_n(x, 2u);
        }
        if (skip_pose) {
            fr_stob(x, camera + 0x40u, 9u);
            fr_n(x, 2u);
            return;
        }
        const uint32_t tmp = focus;
        focus = other;
        other = tmp;
        fr_n(x, 4u);
    }
    result_head(x, focus, !alternate);
    store3(x, FR_G(x, 5) + 0x50u);
    fr_n(x, 1u);
    result_orbit_heading(x, focus);
    FR_G(x, 3) = 0x3fc00000u;
    fr_n(x, 3u);
    if (!fr_bit(x, 3u, fr_ld(x, camera))) {
        const uint32_t type = fr_ldob(x, focus + 0x1b1u);
        fr_cmpo(x, 8u, type);
        if (type == 8u) FR_G(x, 3) = 0x40400000u;
        fr_cmpo(x, 10u, type);
        if (type == 10u) FR_G(x, 3) = 0x40000000u;
        fr_n(x, type == 8u || type == 10u ? 4u : 3u);
    }
    fr_st(x, FR_G(x, 5) + 0x68u, FR_G(x, 3));
    FR_G(x, 1) = 0x3fc00000u;
    fr_n(x, 2u);
    x->cpu->ip = 0x6b3acu;
    fr_call(x, 0x6bf64u, result_height_6bf64);
    fr_st(x, camera + 0x1cu, FR_G(x, 1));
    fr_n(x, 1u);
    x->cpu->ip = 0x6b3b4u;
    fr_call(x, 0x6af94u, orbit_6af94);
    store3(x, camera + 0x18u);
    fr_n(x, 1u);
    x->cpu->ip = 0x6b3bcu;
    fr_call(x, 0x6afe0u, look_6afe0);
    FR_G(x, 0) = other;
    fr_n(x, 1u);
    x->cpu->ip = 0x6b3c4u;
    fr_call(x, 0x6bf98u, result_mark_6bf98);
    fr_stob(x, camera + 0x40u, fr_ldob(x, camera + 0x40u) + 1u);
    fr_n(x, 3u);
}

static void result_orbit_6b410(fr_ctx *x)
{
    FR_G(x, 5) = fr_ld(x, WIN_TASK);
    FR_G(x, 6) = fr_ld(x, CAMERA_TASK);
    const uint32_t camera = FR_G(x, 6);
    const uint32_t winner = fr_ld(x, FR_G(x, 5) + 0x74u);
    const uint32_t loser = fr_ld(x, FR_G(x, 5) + 0x78u);
    const int alternate = fr_bit(x, 3u, fr_ld(x, camera));
    const uint32_t focus = alternate ? loser : winner;
    fr_n(x, alternate ? 9u : 6u);
    result_head(x, focus, 1);
    FR_G(x, 3) = FR_G(x, 5) + 0x50u;
    FR_G(x, 4) = 0x3ca3d70au;
    fr_n(x, 2u);
    x->cpu->ip = 0x6b464u;
    fr_call(x, 0x6b130u, approach_6b130);
    store3(x, FR_G(x, 5) + 0x50u);
    uint32_t limit = 0x40a00000u;
    fr_n(x, 4u);
    if (!fr_bit(x, 3u, fr_ld(x, camera))) {
        const uint32_t type = fr_ldob(x, focus + 0x1b1u);
        fr_cmpo(x, 8u, type);
        if (type == 8u) limit = 0x40f33333u;
        fr_cmpo(x, 10u, type);
        if (type == 10u) limit = 0x40a9999au;
        fr_n(x, type == 8u || type == 10u ? 4u : 3u);
    }
    FR_G(x, 3) = fr_addr(0x3ca3d70au, fr_ld(x, FR_G(x, 5) + 0x68u));
    fr_cmpr(x, FR_G(x, 3), limit);
    fr_n(x, 5u);
    if (!fr_ge(x)) {
        fr_st(x, FR_G(x, 5) + 0x68u, FR_G(x, 3));
        fr_n(x, 1u);
    }
    result_orbit_heading(x, focus);
    x->cpu->ip = 0x6b4d0u;
    fr_call(x, 0x6af94u, orbit_6af94);
    FR_G(x, 3) = camera + 0x18u;
    FR_G(x, 4) = 0x3c23d70au;
    FR_G(x, 1) = fr_ld(x, focus + 0x210u);
    fr_n(x, 3u);
    x->cpu->ip = 0x6b4e4u;
    fr_call(x, 0x6bf64u, result_height_6bf64);
    x->cpu->ip = 0x6b4e8u;
    fr_call(x, 0x6b130u, approach_6b130);
    store3(x, camera + 0x18u);
    FR_G(x, 1) = fr_ld(x, camera + 0x1cu);
    fr_cmpr(x, FR_G(x, 1), 0x3dcccccdu);
    fr_n(x, 5u);
    if (!fr_ge(x)) {
        fr_st(x, camera + 0x1cu, 0x3dcccccdu);
        fr_n(x, 1u);
    }
    x->cpu->ip = 0x6b508u;
    fr_call(x, 0x6afe0u, look_6afe0);
}

/* End-of-match shot: frame the defeated fighter, then crane upward. */
static void match_camera_begin_6b50c(fr_ctx *x)
{
    FR_G(x, 5) = fr_ld(x, WIN_TASK);
    FR_G(x, 6) = fr_ld(x, CAMERA_TASK);
    const uint32_t camera = FR_G(x, 6);
    const uint32_t focus = fr_ld(x, FR_G(x, 5) + 0x78u);
    fr_st(x, camera + 0x18u, fr_ld(x, focus + 0x1f4u));
    fr_st(x, camera + 0x1cu, 0x40000000u);
    fr_st(x, camera + 0x20u, fr_ld(x, focus + 0x1fcu));
    fr_stos(x, camera + 0x24u, 0xc100u);
    uint32_t yaw = fr_ldos(x, focus + 0x616u);
    fr_stos(x, camera + 0x26u, yaw);
    fr_stos(x, camera + 0x28u, 0u);
    fr_n(x, 17u);
    if (!fr_bit(x, 11u, fr_ld(x, focus + 0x1a4u))) {
        yaw += 0x8000u;
        fr_stos(x, camera + 0x26u, yaw);
        fr_n(x, 3u);
    }
    fr_stob(x, camera + 0x40u, fr_ldob(x, camera + 0x40u) + 1u);
    fr_n(x, 3u);
}

static void match_camera_lift_6b57c(fr_ctx *x)
{
    FR_G(x, 6) = fr_ld(x, CAMERA_TASK);
    const uint32_t height = fr_addr(0x3ca3d70au, fr_ld(x, FR_G(x, 6) + 0x1cu));
    fr_cmpr(x, height, 0x41c80000u);
    fr_n(x, 7u);
    if (x->cpu->compare_result != VF2_I960_COMPARE_GREATER) {
        fr_st(x, FR_G(x, 6) + 0x1cu, height);
        fr_n(x, 1u);
    }
}

/* Hand off from the scripted intro to the camera that tracks both fighters. */
static void camera_reset_1f148(fr_ctx *x)
{
    const uint32_t camera = FR_G(x, 13);
    fr_st(x, camera + 0x18u, 0u);
    fr_st(x, camera + 0x1cu, 0x3f4f5c29u);
    fr_st(x, camera + 0x20u, 0xc0a0a3d7u);
    fr_stos(x, camera + 0x24u, fr_ldis(x, camera + 0xf8u));
    fr_stos(x, camera + 0x26u, 0u);
    fr_st(x, camera + 0x178u, 0u);
    fr_stob(x, camera + 0x1aau, 0u);
    fr_stob(x, camera + 0x2d0u, 0u);
    FR_G(x, 7) = fr_ld(x, 0x500804u);
    fr_n(x, 16u);
    if (!fr_bit(x, 7u, fr_ld(x, FR_G(x, 7)))) return;

    FR_G(x, 5) = camera + 0x1bcu;
    fr_n(x, 1u);
    x->cpu->ip = 0x1f1a0u;
    fr_call(x, 0x1f24cu, fr_camera_point_reset_1f24c);
    FR_G(x, 7) = fr_ld(x, 0x500808u);
    FR_G(x, 5) = camera + 0x1e4u;
    fr_n(x, 2u);
    x->cpu->ip = 0x1f1b0u;
    fr_call(x, 0x1f24cu, fr_camera_point_reset_1f24c);
    fr_stob(x, camera + 0x40u, fr_ldob(x, camera + 0x40u) + 1u);
    fr_n(x, 3u);
}

vf2_status fr_stage_two_camera_prefix(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r, mode;
    static const struct { uint32_t address; fr_body body; } modes[] = {
        [1] = {0x1f148u, camera_reset_1f148},
        [3] = {0x6ad90u, replay_orbit_start_6ad90},
        [5] = {0x6b19cu, result_camera_begin_6b19c},
        [6] = {0x6b27cu, result_camera_6b27c},
        [7] = {0x6b2e8u, result_orbit_begin_6b2e8},
        [8] = {0x6b410u, result_orbit_6b410},
        [9] = {0x6b50cu, match_camera_begin_6b50c},
        [10] = {0x6b57cu, match_camera_lift_6b57c},
        [15] = {0x21becu, fr_camera_script_start_21bec},
        [16] = {0x21c08u, fr_camera_script_21c08}
    };

    if (machine == NULL || cpu == NULL || cpu->ip != 0x1d458u ||
        cpu->local_frame_depth != 2u ||
        (fr_ld(&x, FR_G(&x, 13)) & (1u << 6u)) != 0u ||
        (fr_ld(&x, 0x508000u) & (1u << 5u)) != 0u ||
        x.status != VF2_OK)
        return VF2_ERROR_UNSUPPORTED;

    mode = fr_ldob(&x, FR_G(&x, 13) + 0x40u);
    if (mode >= sizeof(modes) / sizeof(modes[0]) || modes[mode].body == NULL ||
        (mode == 15u && !fr_camera_script_start_supported(&x)) ||
        (mode == 16u && !fr_camera_script_supported(&x)) || x.status != VF2_OK)
        return VF2_ERROR_UNSUPPORTED;

    r = cpu->registers;
    fr_fifo(&x, 0x0b001616u);
    fr_fifo(&x, fr_ld(&x, 0x501084u));
    fr_fifo(&x, 0x435f3333u);
    fr_st(&x, FR_G(&x, 13) + 0x5cu, fr_fifo_read(&x));
    fr_fifo(&x, 0x0b001616u);
    fr_fifo(&x, fr_ld(&x, 0x501088u));
    fr_fifo(&x, 0x432ccccdu);
    r[15] = fr_fifo_read(&x);
    fr_st(&x, FR_G(&x, 13) + 0x60u, r[15]);
    r[3] = mode;
    r[4] = modes[mode].address;
    fr_cc(&x, VF2_I960_COMPARE_NONE);
    fr_n(&x, 23u);
    cpu->ip = 0x1d4d8u;
    fr_call(&x, r[4], modes[mode].body);
    return x.status;
}
