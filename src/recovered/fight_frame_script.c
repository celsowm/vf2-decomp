/* Camera script handler 0x21c08 of the camera task (mode 16), which the
 * task body 0x1d458 calls through the mode table at 0x6e2e4.
 *
 * A camera script is a list of 32-byte keys: position (x, y, z) at +0,
 * target at +0xc, the key's frame at +0x1c and its step type at +0x1e.
 * The task keeps the current key in +0x210, the frame in halfword +6 and
 * the number of keys passed in byte +0x294. When the frame reaches the
 * next key's frame the handler moves to that key and runs its setup;
 * every frame then runs the key's apply handler, which writes the camera
 * position to +0x18 and derives the heading (+0x24) and pitch (+0x26)
 * with the geometry coprocessor.
 *
 * Step types: 0 jumps to the key (0x21c58, 0x21ce0), 1 moves in a
 * straight line (0x21ce4, 0x21d08), 2 eases along a curve whose slopes
 * come from the neighbouring keys (0x21e9c, 0x21fd8). */
#include "fight_frame_internal.h"

#define SCRIPT_KEY 0x210u
#define SCRIPT_FRAME 0x006u
#define SCRIPT_KEYS_PASSED 0x294u
#define SCRIPT_FRAMES 0x230u
#define SCRIPT_TIME 0x214u
#define F_ONE UINT32_C(0x3f800000)

/* Heading and pitch of the camera position (+0x18) looking at the target
 * (tx, ty, tz): the tail shared by every step type. 30 instructions, the
 * clamp's mov aside. */
static void aim(fr_ctx *x, uint32_t tx, uint32_t ty, uint32_t tz)
{
    const uint32_t task = FR_G(x, 13);
    const uint32_t px = fr_ld(x, task + 0x18u);
    const uint32_t py = fr_ld(x, task + 0x1cu);
    const uint32_t pz = fr_ld(x, task + 0x20u);
    uint32_t distance = 0u;
    uint32_t pitch = 0u;
    uint32_t heading = 0u;

    fr_fifo(x, UINT32_C(0x16002c2c));
    fr_fifo(x, px);
    fr_fifo(x, tx);
    fr_fifo(x, py);
    fr_fifo(x, ty);
    fr_fifo(x, pz);
    fr_fifo(x, tz);
    distance = fr_fifo_read(x);
    pitch = fr_divr(distance, fr_subr(py, ty));
    fr_fifo(x, UINT32_C(0x13002626));
    fr_fifo(x, pitch);
    pitch = fr_fifo_read_short(x);
    fr_cmpi(x, pitch, UINT32_C(0x2000));
    if (!((int32_t)pitch < INT32_C(0x2000))) {
        pitch = UINT32_C(0x2000);
        fr_n(x, 1u);
    }
    fr_stos(x, task + 0x24u, pitch);
    fr_fifo(x, UINT32_C(0x17802f2f));
    fr_fifo(x, pz);
    fr_fifo(x, tz);
    fr_fifo(x, tx);
    fr_fifo(x, px);
    heading = fr_fifo_read(x);
    fr_stos(x, task + 0x26u, heading);
}

/* 0x21c58: jump to the key. */
static void setup_jump(fr_ctx *x, uint32_t key)
{
    const uint32_t task = FR_G(x, 13);
    unsigned axis = 0u;

    for (axis = 0u; axis < 3u; ++axis) {
        fr_st(x, task + 0x18u + axis * 4u, fr_ld(x, key + axis * 4u));
    }
    aim(x, fr_ld(x, key + 0x0cu), fr_ld(x, key + 0x10u), fr_ld(x, key + 0x14u));
    fr_n(x, 30u);
}

/* Frames of the step that starts at this key, as a real. */
static uint32_t step_frames(fr_ctx *x, uint32_t key)
{
    return fr_cvtir(fr_ldos(x, key + 0x3cu) - fr_ldos(x, key + 0x1cu));
}

/* 0x21ce4: straight line; time starts at 0. */
static void setup_line(fr_ctx *x, uint32_t key)
{
    const uint32_t task = FR_G(x, 13);

    fr_st(x, task + SCRIPT_FRAMES, step_frames(x, key));
    fr_st(x, task + SCRIPT_TIME, 0u);
    fr_n(x, 8u);
}

/* Per-axis slope (to - from) / frames, stored as a triple. */
static void slope(fr_ctx *x, uint32_t from, uint32_t to, uint32_t frames, uint32_t destination)
{
    unsigned axis = 0u;

    for (axis = 0u; axis < 3u; ++axis) {
        const uint32_t a = fr_ld(x, from + axis * 4u);
        const uint32_t b = fr_ld(x, to + axis * 4u);
        fr_st(x, destination + axis * 4u, fr_divr(frames, fr_subr(a, b)));
    }
}

static void zero_triple(fr_ctx *x, uint32_t destination)
{
    unsigned axis = 0u;

    for (axis = 0u; axis < 3u; ++axis) {
        fr_st(x, destination + axis * 4u, 0u);
    }
}

/* 0x21e9c: curve. The slope into the key comes from the key before it
 * (unless this is the first key passed or that key's +0x1e byte is 0),
 * the slope out of it from the key after it (unless this key's +0x3e
 * byte, the next key's type, is 0). */
static void setup_curve(fr_ctx *x, uint32_t key)
{
    const uint32_t task = FR_G(x, 13);
    uint32_t passed = 0u;
    uint32_t next_type = 0u;

    fr_st(x, task + SCRIPT_FRAMES, step_frames(x, key));
    fr_st(x, task + SCRIPT_TIME, 0u);
    passed = fr_ldob(x, task + SCRIPT_KEYS_PASSED);
    fr_cmpo(x, 0u, passed);
    fr_n(x, 9u);
    if (passed != 0u) {
        const uint32_t prev_type = fr_ldob(x, key - 2u);
        fr_cmpo(x, 0u, prev_type);
        fr_n(x, 2u);
        passed = prev_type;
    }
    if (passed != 0u) {
        const int32_t span = (int32_t)(fr_ldos(x, key + 0x3cu) - fr_ldos(x, key - 4u)) >> 5;
        const uint32_t frames = fr_cvtir((uint32_t)span);
        slope(x, key - 0x20u, key + 0x20u, frames, task + 0x218u);
        slope(x, key - 0x14u, key + 0x2cu, frames, task + 0x298u);
        fr_n(x, 24u);
    } else {
        zero_triple(x, task + 0x218u);
        zero_triple(x, task + 0x298u);
        fr_n(x, 5u);
    }

    next_type = fr_ldob(x, key + 0x3eu);
    fr_cmpo(x, 0u, next_type);
    fr_n(x, 2u);
    if (next_type != 0u) {
        const int32_t span = (int32_t)(fr_ldos(x, key + 0x5cu) - fr_ldos(x, key + 0x1cu)) >> 5;
        const uint32_t frames = fr_cvtir((uint32_t)span);
        slope(x, key, key + 0x40u, frames, task + 0x224u);
        slope(x, key + 0x0cu, key + 0x4cu, frames, task + 0x2a4u);
        fr_n(x, 24u);
    } else {
        zero_triple(x, task + 0x224u);
        zero_triple(x, task + 0x2a4u);
        fr_n(x, 5u);
    }
    fr_n(x, 1u);
}

/* 0x21d08 and 0x21fd8: interpolate the six coordinates, then advance the
 * time and aim. A curve also hands the coprocessor both slopes. */
static void apply_step(fr_ctx *x, uint32_t key, int curve)
{
    static const uint32_t into[6] = {0x218u, 0x21cu, 0x220u, 0x298u, 0x29cu, 0x2a0u};
    static const uint32_t out[6] = {0x224u, 0x228u, 0x22cu, 0x2a4u, 0x2a8u, 0x2acu};
    const uint32_t task = FR_G(x, 13);
    const uint32_t frames = fr_ld(x, task + SCRIPT_FRAMES);
    const uint32_t time = fr_ld(x, task + SCRIPT_TIME);
    uint32_t value[6];
    unsigned index = 0u;

    fr_n(x, 2u);
    for (index = 0u; index < 6u; ++index) {
        const uint32_t from = fr_ld(x, key + index * 4u);
        const uint32_t to = fr_ld(x, key + 0x20u + index * 4u);
        if (curve) {
            const uint32_t slope_in = fr_ld(x, task + into[index]);
            const uint32_t slope_out = fr_ld(x, task + out[index]);
            fr_fifo(x, UINT32_C(0x19003232));
            fr_fifo(x, frames);
            fr_fifo(x, time);
            fr_fifo(x, from);
            fr_fifo(x, to);
            fr_fifo(x, slope_in);
            fr_fifo(x, slope_out);
            fr_n(x, 13u);
        } else {
            fr_fifo(x, UINT32_C(0x18803131));
            fr_fifo(x, from);
            fr_fifo(x, to);
            fr_fifo(x, time);
            fr_fifo(x, frames);
            fr_n(x, 9u);
        }
        value[index] = fr_fifo_read(x);
        if (index < 3u) {
            fr_st(x, task + 0x18u + index * 4u, value[index]);
            fr_n(x, 1u);
        }
    }
    fr_st(x, task + SCRIPT_TIME, fr_addr(F_ONE, time));
    aim(x, value[3], value[4], value[5]);
    fr_n(x, 30u);
}

int fr_camera_script_supported(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 13);
    uint32_t key = fr_ld(x, task + SCRIPT_KEY);

    if (fr_ldos(x, task + SCRIPT_FRAME) == fr_ldos(x, key + 0x3cu)) {
        key += 0x20u;
    }
    return x->status == VF2_OK && fr_ldob(x, key + 0x1eu) <= 2u;
}

int fr_camera_round_start_supported(fr_ctx *x)
{
    const uint32_t key = fr_ld(x, FR_G(x, 13) + SCRIPT_KEY);

    return x->status == VF2_OK && fr_ldob(x, key + 0x1eu) <= 2u;
}

/* 0x21c2c: set up the key the script has just reached, by its type. */
static void script_setup(fr_ctx *x, uint32_t key)
{
    const uint32_t type = fr_ldob(x, key + 0x1eu);

    fr_n(x, 3u);
    if (type == 0u) {
        setup_jump(x, key);
    } else if (type == 1u) {
        setup_line(x, key);
    } else {
        setup_curve(x, key);
    }
}

/* 0x21c3c: count the frame and run the key's apply handler. */
static void script_apply(fr_ctx *x, uint32_t key)
{
    const uint32_t task = FR_G(x, 13);
    uint32_t type = 0u;

    fr_stos(x, task + SCRIPT_FRAME, fr_ldos(x, task + SCRIPT_FRAME) + 1u);
    type = fr_ldob(x, key + 0x1eu);
    fr_n(x, 6u);
    if (type == 1u) {
        apply_step(x, key, 0);
    } else if (type == 2u) {
        apply_step(x, key, 1);
    }
}

/* 0x21c08: camera script, one frame. */
void fr_camera_script_21c08(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 13);
    uint32_t key = fr_ld(x, task + SCRIPT_KEY);
    const uint32_t frame = fr_ldos(x, task + SCRIPT_FRAME);
    const uint32_t key_end = fr_ldos(x, key + 0x3cu);

    if (!fr_camera_script_supported(x)) {
        fr_unsupported(x);
        return;
    }
    FR_G(x, 0) = key;
    fr_cmpo(x, frame, key_end);
    fr_n(x, 4u);
    if (frame == key_end) {
        key += 0x20u;
        FR_G(x, 0) = key;
        fr_st(x, task + SCRIPT_KEY, key);
        fr_stob(x, task + SCRIPT_KEYS_PASSED, fr_ldob(x, task + SCRIPT_KEYS_PASSED) + 1u);
        fr_n(x, 5u);
        script_setup(x, key);
    }
    script_apply(x, key);
}

/* 0x21bec: camera mode 15, the round-start sweep. The round start
 * (0x219d8) left a path at task + 0x210; switch to the script mode (16),
 * start the path from its first key with no key passed and frame 0, and
 * run that key as the script's first frame. */
void fr_camera_round_start_21bec(fr_ctx *x)
{
    const uint32_t task = FR_G(x, 13);
    uint32_t key = 0u;

    if (!fr_camera_round_start_supported(x)) {
        fr_unsupported(x);
        return;
    }
    fr_stob(x, task + 0x40u, 16u);
    fr_stob(x, task + SCRIPT_KEYS_PASSED, 0u);
    fr_stos(x, task + SCRIPT_FRAME, 0u);
    key = fr_ld(x, task + SCRIPT_KEY);
    FR_G(x, 0) = key;
    fr_n(x, 7u);
    script_setup(x, key);
    script_apply(x, key);
}
