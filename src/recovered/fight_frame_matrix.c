/* Shadow and effect matrices of the in-fight frame (see
 * fight_frame_internal.h). Both routines load a fixed view into the
 * coprocessor, turn it by the camera's roll, pitch and yaw at 0x501020
 * and read the resulting matrices back into work RAM. */
#include "fight_frame_internal.h"

#define RING_INDEX UINT32_C(0x005001e4)
#define RING_BASE UINT32_C(0x0090e000)
#define CAMERA_ANGLES UINT32_C(0x00501020)

/* Pushes one word to the transform ring. */
static void ring_push(fr_ctx *x, uint32_t value)
{
    const uint32_t index = fr_ld(x, RING_INDEX);

    fr_st(x, RING_BASE + index, value);
    fr_stob(x, RING_INDEX, index + 4u);
}

/* The rotation tail shared by both routines: roll (if any), the
 * 0x03800707 scale (1, 0, scale), pitch, then the roll undone. */
static void rotate_view(fr_ctx *x, uint32_t roll, uint32_t pitch, uint32_t scale)
{
    fr_cmpi(x, 0u, roll);
    if (roll != 0u) {
        ring_push(x, roll);
        fr_fifo(x, UINT32_C(0x36806d6d));
        fr_n(x, 6u);
    }
    fr_fifo(x, UINT32_C(0x03800707));
    fr_fifo(x, UINT32_C(0x3f800000));
    fr_fifo(x, 0u);
    fr_fifo(x, scale);
    fr_cmpi(x, 0u, pitch);
    fr_n(x, 8u);
    if (pitch != 0u) {
        ring_push(x, pitch);
        fr_fifo(x, UINT32_C(0x36006c6c));
        fr_n(x, 6u);
    }
    fr_cmpi(x, 0u, roll);
    fr_n(x, 1u);
    if (roll != 0u) {
        ring_push(x, 0u - roll);
        fr_fifo(x, UINT32_C(0x36806d6d));
        fr_n(x, 7u);
    }
}

/* Reads the 12-word matrix the coprocessor returns for 0x02800505. */
static void read_matrix(fr_ctx *x, uint32_t address)
{
    uint32_t i = 0u;

    fr_fifo(x, UINT32_C(0x22804545));
    fr_fifo(x, 0u);
    fr_fifo(x, UINT32_C(0x02800505));
    for (i = 0u; i < 12u; ++i) {
        fr_st(x, address + i * 4u, fr_fifo_read(x));
    }
    fr_fifo(x, UINT32_C(0x01000202));
}

/* Asks the coprocessor for 1 / f(angle) with command `command`. */
static uint32_t angle_query(fr_ctx *x, uint32_t command)
{
    fr_fifo(x, command);
    fr_fifo(x, fr_ldis(x, CAMERA_ANGLES));
    return fr_fifo_read(x);
}

/* 0x2173c make_kage_matrix: the shadow projection. */
void fr_make_kage_matrix_2173c(fr_ctx *x)
{
    const uint32_t cosine = angle_query(x, UINT32_C(0x10802121));
    const uint32_t scale = fr_divr(cosine, UINT32_C(0x3f800000));
    const uint32_t pitch = fr_ldis(x, CAMERA_ANGLES) - 0x4000u;
    const uint32_t roll = fr_ldis(x, CAMERA_ANGLES + 2u) ^ 0x8000u;

    fr_fifo(x, UINT32_C(0x00800101));
    fr_n(x, 15u);
    rotate_view(x, roll, pitch, scale);
    fr_fifo(x, UINT32_C(0x33806767));
    fr_fifo(x, UINT32_C(0x3d00));
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 6u);
}

/* 0x1e52c calc_effect_matrix: the three effect matrices at 0x501960,
 * 0x501900 and 0x501930, and the screen offsets at 0x501990 (left in
 * g0 and g1). */
void fr_calc_effect_matrix_1e52c(fr_ctx *x)
{
    uint32_t cosine = 0u;
    uint32_t sine = 0u;
    uint32_t scale = 0u;
    uint32_t ratio = 0u;
    uint32_t height = 0u;
    uint32_t lift = 0u;
    uint32_t roll = 0u;
    uint32_t pitch = 0u;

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
    read_matrix(x, UINT32_C(0x00501960));

    cosine = angle_query(x, UINT32_C(0x10802121));
    sine = angle_query(x, UINT32_C(0x11002222));
    scale = fr_divr(cosine, UINT32_C(0x3f800000));
    ratio = fr_mulr(scale, sine);
    height = fr_ld(x, UINT32_C(0x0050a010));
    lift = fr_mulr(ratio, height ^ UINT32_C(0x80000000));
    roll = fr_ldis(x, CAMERA_ANGLES + 2u) + 0x8000u;
    pitch = fr_ldis(x, CAMERA_ANGLES) - 0x4000u;
    fr_fifo(x, UINT32_C(0x12002424));
    fr_fifo(x, roll);
    fr_fifo(x, ratio);
    FR_G(x, 0) = fr_fifo_read(x) ^ UINT32_C(0x80000000);
    fr_fifo(x, UINT32_C(0x12802525));
    fr_fifo(x, roll);
    fr_fifo(x, ratio);
    FR_G(x, 1) = fr_fifo_read(x);
    fr_st(x, UINT32_C(0x00501990), FR_G(x, 0));
    fr_st(x, UINT32_C(0x00501994), FR_G(x, 1));
    fr_fifo(x, UINT32_C(0x00800101));
    fr_n(x, 94u);

    rotate_view(x, roll, pitch, scale);
    read_matrix(x, UINT32_C(0x00501900));
    fr_fifo(x, UINT32_C(0x00800101));
    fr_cmpi(x, 0u, roll);
    fr_n(x, 36u);
    if (roll != 0u) {
        ring_push(x, roll);
        fr_fifo(x, UINT32_C(0x36806d6d));
        fr_n(x, 6u);
    }
    fr_fifo(x, UINT32_C(0x03000606));
    fr_fifo(x, 0u);
    fr_fifo(x, height);
    fr_fifo(x, lift);
    fr_n(x, 6u);
    /* rotate_view without its first roll: the scale, pitch, roll undone. */
    fr_fifo(x, UINT32_C(0x03800707));
    fr_fifo(x, UINT32_C(0x3f800000));
    fr_fifo(x, 0u);
    fr_fifo(x, scale);
    fr_cmpi(x, 0u, pitch);
    fr_n(x, 8u);
    if (pitch != 0u) {
        ring_push(x, pitch);
        fr_fifo(x, UINT32_C(0x36006c6c));
        fr_n(x, 6u);
    }
    fr_cmpi(x, 0u, roll);
    fr_n(x, 1u);
    if (roll != 0u) {
        ring_push(x, 0u - roll);
        fr_fifo(x, UINT32_C(0x36806d6d));
        fr_n(x, 7u);
    }
    read_matrix(x, UINT32_C(0x00501930));
    fr_n(x, 33u);
}
