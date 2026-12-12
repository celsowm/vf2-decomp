/* Camera helpers of the in-fight frame (see fight_frame_internal.h). */
#include "fight_frame_internal.h"

#define INPUT_PROFILE_INDEX UINT32_C(0x00500064)
#define INPUT_PROFILES UINT32_C(0x0006eea0)
#define STAGE_RANGE UINT32_C(0x0050a00c)

/* Input profile word of the current mode (0x6eea0 + byte 0x500064 * 256). */
static uint32_t input_profile(fr_ctx *x)
{
    return fr_ldos(x, INPUT_PROFILES + (fr_ldob(x, INPUT_PROFILE_INDEX) << 8u));
}

/* 0x214dc area_check: classify the point (g0, g1, g2) against the stage
 * range. Bits 3/4 and 1/2 flag x and z beyond +range / -range; inside the
 * range and not above the ceiling at 0x50a148, the dominant horizontal
 * axis and its sign pick one of bits 1..4 instead. Result in g0. */
void fr_area_check_214dc(fr_ctx *x)
{
    const uint32_t px = FR_G(x, 0);
    const uint32_t py = FR_G(x, 1);
    const uint32_t pz = FR_G(x, 2);
    const uint32_t range = fr_ld(x, STAGE_RANGE);
    const uint32_t negative = range | UINT32_C(0x80000000);
    uint32_t flags = 0u;

    fr_cmpi(x, px, range);
    fr_n(x, 4u);
    if (!((int32_t)px <= (int32_t)range)) {
        flags |= 1u << 3u;
        fr_n(x, 1u);
    }
    fr_cmpo(x, px, negative);
    fr_n(x, 1u);
    if (!(px <= negative)) {
        flags |= 1u << 4u;
        fr_n(x, 1u);
    }
    fr_cmpi(x, pz, range);
    fr_n(x, 1u);
    if (!((int32_t)pz <= (int32_t)range)) {
        flags |= 1u << 1u;
        fr_n(x, 1u);
    }
    fr_cmpo(x, pz, negative);
    fr_n(x, 1u);
    if (!(pz <= negative)) {
        flags |= 1u << 2u;
        fr_n(x, 1u);
    }
    fr_cmpo(x, 0u, flags);
    fr_n(x, 1u);
    if (flags == 0u) {
        const uint32_t ceiling = fr_ld(x, UINT32_C(0x0050a148));
        fr_cmpr(x, py, ceiling);
        fr_n(x, 3u);
        if (!(fr_f(py) > fr_f(ceiling))) {
            const uint32_t abs_x = px & UINT32_C(0x7fffffff);
            const uint32_t abs_z = pz & UINT32_C(0x7fffffff);
            uint32_t bit = 1u;
            uint32_t sign_source = pz;

            fr_cmpo(x, abs_z, abs_x);
            fr_n(x, 5u);
            if (!(abs_z >= abs_x)) {
                bit = 3u;
                sign_source = px;
                fr_n(x, 2u);
            }
            fr_n(x, 1u);
            if (fr_bit(x, 31u, sign_source)) {
                ++bit;
                fr_n(x, 1u);
            }
            flags |= UINT32_C(1) << bit;
            fr_n(x, 1u);
        }
    }
    FR_G(x, 0) = flags;
    fr_n(x, 1u);
}

/* 0x20558 camera_derived_state_update: with input profile bit 5 set and
 * the camera above the floor (y at task + 0x1c positive), derive the
 * stage-edge view slopes (task + 0x68..0x78) and the projected heading
 * words (task + 0x280..0x288) from the coprocessor. Task bit 8 is set
 * while that is skipped and cleared once it ran. */
void fr_camera_derived_state_update_20558(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 13);
    uint32_t flags = fr_ld(x, task) | (UINT32_C(1) << 8u);
    const uint32_t profile = input_profile(x);
    uint32_t cx = 0u;
    uint32_t cy = 0u;
    uint32_t cz = 0u;
    uint32_t inverse = 0u;
    uint32_t edge = 0u;
    uint32_t slopes[4];
    uint32_t reply[3];
    uint32_t heading = 0u;
    uint32_t pitch = 0u;
    unsigned index = 0u;

    fr_n(x, 6u);
    if (!fr_bit(x, 5u, profile)) {
        goto store;
    }
    cx = fr_ld(x, task + 0x18u);
    cy = fr_ld(x, task + 0x1cu);
    cz = fr_ld(x, task + 0x20u);
    fr_n(x, 2u);
    if (fr_bit(x, 31u, cy)) {
        goto store;
    }
    fr_cmpi(x, 0u, cy);
    fr_n(x, 1u);
    if (cy == 0u) {
        goto store;
    }
    inverse = fr_divr(cy, UINT32_C(0x3f800000));
    edge = fr_mulr(fr_ld(x, STAGE_RANGE), fr_ld(x, UINT32_C(0x0050a158)));
    slopes[0] = fr_mulr(inverse, fr_subr(cx, edge | UINT32_C(0x80000000)));
    slopes[1] = fr_mulr(inverse, fr_subr(cx, edge));
    slopes[2] = fr_mulr(inverse, fr_subr(cz, edge | UINT32_C(0x80000000)));
    slopes[3] = fr_mulr(inverse, fr_subr(cz, edge));
    for (index = 0u; index < 4u; ++index) {
        fr_st(x, task + 0x68u + index * 4u, slopes[index]);
    }
    fr_st(x, task + 0x78u, edge);
    fr_fifo(x, UINT32_C(0x13802727));
    fr_fifo(x, fr_ld(x, UINT32_C(0x005010cc)));
    fr_fifo(x, UINT32_C(0x43400000));
    heading = fr_fifo_read(x) - fr_ldis(x, task + 0x24u);
    pitch = fr_ldis(x, task + 0x26u);
    fr_n(x, 29u);
    if (fr_bit(x, 15u, heading + 0x4000u)) {
        pitch ^= UINT32_C(1) << 15u;
        fr_n(x, 1u);
    }
    fr_fifo(x, UINT32_C(0x11802323));
    fr_fifo(x, heading);
    reply[2] = fr_fifo_read(x);
    pitch = 0u - pitch;
    fr_fifo(x, UINT32_C(0x10802121));
    fr_fifo(x, pitch);
    reply[0] = fr_fifo_read(x);
    fr_fifo(x, UINT32_C(0x11002222));
    fr_fifo(x, pitch);
    reply[1] = fr_fifo_read(x);
    for (index = 0u; index < 3u; ++index) {
        fr_st(x, task + 0x280u + index * 4u, reply[index]);
    }
    flags &= ~(UINT32_C(1) << 8u);
    fr_n(x, 15u);
store:
    fr_st(x, task, flags);
    fr_n(x, 1u);
}

/* 0x1fc00 send_lay_realtime: with input profile bit 6 set, the low two
 * bits of fighter 0's byte 0xdf pick the stage light: a fixed one, or the
 * profile's own (0x6eea4..0x6eeaa); then bit 0 of that byte moves to
 * bit 1. */
void fr_send_lay_realtime_1fc00(fr_ctx *x)
{
    const uint32_t index = fr_ldob(x, INPUT_PROFILE_INDEX) << 8u;
    const uint32_t profile = fr_ldos(x, INPUT_PROFILES + index);
    uint32_t record = 0u;
    uint32_t byte = 0u;

    fr_n(x, 4u);
    if (!fr_bit(x, 6u, profile)) {
        return;
    }
    record = fr_ld(x, UINT32_C(0x00500814));
    byte = fr_ldob(x, record + 0xdfu);
    fr_n(x, 5u);
    switch (byte & 3u) {
    case 1u:
        fr_st(x, UINT32_C(0x00501098), UINT32_C(0x461c3c00));
        fr_stos(x, UINT32_C(0x00501020), UINT32_C(0x9d00));
        fr_stos(x, UINT32_C(0x00501022), UINT32_C(0xbf00));
        fr_n(x, 7u);
        break;
    case 2u:
        fr_st(x, UINT32_C(0x00501098), fr_ld(x, UINT32_C(0x0006eea4) + index));
        fr_stos(x, UINT32_C(0x00501020), fr_ldos(x, UINT32_C(0x0006eea8) + index));
        fr_stos(x, UINT32_C(0x00501022), fr_ldos(x, UINT32_C(0x0006eeaa) + index));
        fr_n(x, 6u);
        break;
    default:
        break;
    }
    byte = (byte & ~2u) | ((byte + byte) & 2u);
    fr_stob(x, record + 0xdfu, byte);
    fr_n(x, 5u);
}
