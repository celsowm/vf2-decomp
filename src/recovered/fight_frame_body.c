/* Camera task body 0x1d458 (camera_control) for a frame of a fight: the
 * camera script step, the view matrix sent to the coprocessor, then the
 * stage, the fighters, their shadows and the extras, each drawn into its
 * own display list.
 *
 * fr_camera_control_supported lists what this port leaves to the
 * interpreter; the runtime checks it before running the body, so the
 * body's own refusals never fire after a write. */
#include "fight_frame_internal.h"

#define TASK(x) FR_G(x, 13)
#define PROFILE_INDEX UINT32_C(0x00500064)
#define PROFILES UINT32_C(0x0006eea0)
#define RING_INDEX UINT32_C(0x005001e4)
#define RING_BASE UINT32_C(0x0090e000)
#define DISPLAY_MARK UINT32_C(0x00501800)
#define RUN_MODE UINT32_C(0x0050002b)
#define VIEW_FLAGS UINT32_C(0x0050009c)
#define FIGHTER_1 UINT32_C(0x00500804)
#define FIGHTER_2 UINT32_C(0x00500808)
#define WINDOW UINT32_C(0x00501400)
#define LIGHT_CAMERA UINT32_C(0x0050108c)
#define LIGHT_FIGHTER_1 UINT32_C(0x005010ac)
#define LIGHT_FIGHTER_2 UINT32_C(0x005010b8)
#define POLY_COUNT UINT32_C(0x0050101c)
#define CAMERA_SCRIPT_START_MODE 15u
#define CAMERA_SCRIPT_MODE 16u
#define CAMERA_VICTORY_MODE 4u

static uint32_t features(fr_ctx *x)
{
    return fr_ldos(x, PROFILES + (fr_ldob(x, PROFILE_INDEX) << 8u));
}

static int fighter_supported(fr_ctx *x, uint32_t fighter)
{
    return (fr_ld(x, fighter + 0x700u) & 1u) == 0u && fr_ldob(x, fighter + 0x2au) == 0u &&
           (fr_ld(x, fighter) & (UINT32_C(1) << 25u)) == 0u && fr_ld(x, fighter + 0x5f0u) == 0u;
}

static int camera_scene_supported(fr_ctx *x)
{
    const uint32_t profile = features(x);

    return (profile & ((1u << 3u) | (1u << 4u) | (1u << 5u))) == 0u &&
        fr_stage_supported(x) &&
        (fr_ld(x, UINT32_C(0x00508060)) & (UINT32_C(1) << 28u)) == 0u &&
        (fr_ld(x, UINT32_C(0x00500068)) & (UINT32_C(1) << 25u)) == 0u && fr_objects_idle(x) &&
        fighter_supported(x, fr_ld(x, FIGHTER_1)) && fighter_supported(x, fr_ld(x, FIGHTER_2)) &&
        x->status == VF2_OK;
}

int fr_camera_control_supported(fr_ctx *x)
{
    const uint32_t task = TASK(x);
    const uint32_t mode = fr_ldob(x, task + 0x40u);

    return (fr_ld(x, task) & (1u << 6u)) == 0u &&
           ((mode == CAMERA_SCRIPT_MODE && fr_camera_script_supported(x)) ||
            (mode == CAMERA_SCRIPT_START_MODE && fr_camera_script_start_supported(x)) ||
            mode == CAMERA_VICTORY_MODE) && camera_scene_supported(x);
}

/* Appends one halfword to the transform ring and sends the command that
 * consumes it; nothing for a zero. 2 instructions, 6 more (7 when the
 * value is negated) when it is sent. */
static void ring_word(fr_ctx *x, uint32_t value, int negate, uint32_t command)
{
    fr_cmpi(x, 0u, value);
    fr_n(x, 2u);
    if (value != 0u) {
        const uint32_t index = fr_ld(x, RING_INDEX);
        fr_st(x, RING_BASE + index, negate ? 0u - value : value);
        fr_stob(x, RING_INDEX, index + 4u);
        fr_fifo(x, command);
        fr_n(x, negate ? 7u : 6u);
    }
}

/* Closes the display list in progress and links the next one at `list`
 * (17 instructions). */
static void link_list(fr_ctx *x, uint32_t list)
{
    const uint32_t port = FR_G(x, 10);
    uint32_t tail = 0u;
    uint32_t mark = fr_ld(x, port + 0x2008u);

    fr_st(x, port, port);
    fr_st(x, DISPLAY_MARK, mark);
    tail = fr_ld(x, list + 4u);
    mark = fr_ld(x, port + 0x2008u);
    fr_cmpo(x, 0u, tail);
    if (tail == 0u) {
        fr_st(x, list, mark);
    } else {
        fr_st(x, UINT32_C(0x00900000) + tail, mark | UINT32_C(0x80000000));
    }
    fr_st(x, port + 0x1008u, fr_ld(x, DISPLAY_MARK));
    tail = fr_ld(x, list);
    fr_st(x, list + 4u, fr_ld(x, port + 0x2008u));
    fr_st(x, port, tail | UINT32_C(0x80000000));
    fr_n(x, 17u);
}

/* Sends a light direction to the display port: register 0xa0, then the
 * three words (9 instructions). */
static void send_matrix(fr_ctx *x, uint32_t from)
{
    const uint32_t port = FR_G(x, 10);

    fr_st(x, port + 0xa0u, 0u);
    fr_st(x, port + FR_G(x, 12), fr_ld(x, from));
    fr_st(x, port + FR_G(x, 12), fr_ld(x, from + 4u));
    fr_st(x, port + FR_G(x, 12), fr_ld(x, from + 8u));
    fr_n(x, 9u);
}

static void set_window(fr_ctx *x)
{
    FR_G(x, 0) = WINDOW;
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00007f24), fr_set_window_7f24);
}

/* The camera's light seen from one fighter: rotate by the fighter's turn
 * (pushed to the ring), transform the light (0, 0, light), and scale the
 * result by the fighter's brightness into `destination`. The first
 * fighter's pass also keeps the unscaled direction for the camera. */
static void fighter_light(fr_ctx *x, uint32_t light, uint32_t turn, uint32_t brightness,
                          uint32_t destination, int first)
{
    const uint32_t fifo = FR_G(x, 11) + FR_G(x, 12);
    uint32_t dir[3];
    uint32_t scale = 0u;
    unsigned axis = 0u;

    fr_fifo(x, UINT32_C(0x00800101));
    fr_n(x, 2u);
    ring_word(x, fr_ldis(x, turn), 0, UINT32_C(0x37006e6e));
    fr_fifo(x, UINT32_C(0x14802929));
    fr_st(x, fifo, 0u);
    fr_st(x, fifo + 4u, 0u);
    fr_st(x, fifo + 8u, light);
    for (axis = 0u; axis < 3u; ++axis) {
        dir[axis] = fr_ld(x, fifo + axis * 4u);
    }
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 6u);
    if (first) {
        for (axis = 0u; axis < 3u; ++axis) {
            fr_st(x, LIGHT_CAMERA + axis * 4u, dir[axis]);
        }
        fr_n(x, 1u);
    }
    scale = fr_ld(x, brightness);
    for (axis = 0u; axis < 3u; ++axis) {
        fr_st(x, destination + axis * 4u, fr_mulr(scale, dir[axis]));
    }
    fr_n(x, 5u);
}

/* 0x1d4d8: keep the camera above the floor under it. */
static void camera_floor(fr_ctx *x)
{
    const uint32_t task = TASK(x);
    uint32_t floor = 0u;

    FR_G(x, 0) = fr_ld(x, task + 0x18u);
    FR_G(x, 1) = fr_ld(x, task + 0x1cu);
    FR_G(x, 2) = fr_ld(x, task + 0x20u);
    fr_fifo(x, UINT32_C(0x12002424));
    fr_fifo(x, fr_ldis(x, UINT32_C(0x0050a024)));
    fr_fifo(x, FR_G(x, 0));
    floor = fr_addr(UINT32_C(0x3d4ccccd), fr_fifo_read(x));
    fr_cmpr(x, FR_G(x, 1), floor);
    fr_n(x, 11u);
    if (fr_f(FR_G(x, 1)) < fr_f(floor)) {
        FR_G(x, 1) = floor;
        fr_st(x, task + 0x1cu, floor);
        fr_n(x, 2u);
    }
}

/* 0x1d8f4: which fighters to draw this frame (task bits 1 and 2). */
static void choose_fighters(fr_ctx *x)
{
    const uint32_t task = TASK(x);
    uint32_t flags = fr_ld(x, task) & ~UINT32_C(2);
    uint32_t mode = 0u;

    fr_n(x, 4u);
    if (!fr_bit(x, 1u, fr_ldob(x, VIEW_FLAGS))) {
        flags |= 2u;
        fr_n(x, 1u);
    }
    flags &= ~UINT32_C(4);
    fr_n(x, 3u);
    if (fr_bit(x, 0u, fr_ldob(x, task + 0xdeu))) {
        fr_n(x, 2u);
        if (!fr_bit(x, 2u, fr_ldob(x, VIEW_FLAGS))) {
            flags |= 4u;
            fr_n(x, 1u);
        }
    }
    fr_st(x, task, flags);
    fr_n(x, 1u);

    /* 0x1d92c: in run modes 8 and 9, from step 16 on, byte +0x2d4 hides
     * either fighter. */
    mode = fr_ldob(x, RUN_MODE);
    fr_cmpo(x, 8u, mode);
    fr_n(x, 3u);
    if (mode != 8u) {
        fr_cmpo(x, 9u, mode);
        fr_n(x, 2u);
        if (mode != 9u) {
            return;
        }
    }
    {
        const uint32_t step = fr_ldob(x, UINT32_C(0x00500031));
        uint32_t hide = 0u;
        fr_cmpo(x, step, 16u);
        fr_n(x, 3u);
        if (step < 16u) {
            return;
        }
        hide = fr_ldob(x, task + 0x2d4u);
        fr_n(x, 2u);
        if (fr_bit(x, 0u, hide)) {
            fr_st(x, task, fr_ld(x, task) & ~UINT32_C(2));
            fr_n(x, 3u);
        }
        fr_n(x, 1u);
        if (fr_bit(x, 1u, hide)) {
            fr_st(x, task, fr_ld(x, task) & ~UINT32_C(4));
            fr_n(x, 3u);
        }
    }
}

/* 0x1dbc0..0x1dd20: projection, screen offsets and the view matrix. */
static void send_view(fr_ctx *x)
{
    const uint32_t task = TASK(x);
    const uint32_t port = FR_G(x, 10);
    uint32_t a = 0u;
    uint32_t b = 0u;
    uint32_t c = 0u;
    uint32_t shake = 0u;
    unsigned axis = 0u;

    fr_fifo(x, UINT32_C(0x07000e0e));
    fr_fifo(x, 0u);
    fr_fifo(x, 0u);
    fr_fifo(x, fr_ld(x, task + 0x140u));
    fr_n(x, 7u);

    {
        const uint32_t zoom = fr_ld(x, task + 0x13cu);
        const uint32_t sx = fr_ld(x, UINT32_C(0x00501084));
        const uint32_t sy = fr_ld(x, UINT32_C(0x00501088));
        fr_fifo(x, UINT32_C(0x2f005e5e));
        fr_fifo(x, zoom);
        fr_fifo(x, sx);
        fr_fifo(x, sy);
        fr_fifo(x, sy);
        a = fr_fifo_read(x);
        b = fr_fifo_read(x);
        c = fr_fifo_read(x);
        (void)b;
        fr_st(x, UINT32_C(0x005010c8), a);
        fr_st(x, UINT32_C(0x005010cc), c);
        fr_n(x, 12u);
    }
    fr_st(x, port + 0x90u, 0u);
    fr_st(x, port + FR_G(x, 12), fr_ld(x, UINT32_C(0x005010c8)));
    fr_st(x, port + FR_G(x, 12), fr_ld(x, UINT32_C(0x005010cc)));
    fr_n(x, 7u);
    fr_st(x, port + 0x160u, 0u);
    fr_st(x, port + FR_G(x, 12),
          fr_mulr(fr_ld(x, UINT32_C(0x005010c4)), fr_ld(x, UINT32_C(0x005010c8))));
    fr_n(x, 6u);

    fr_fifo(x, UINT32_C(0x03000606));
    for (axis = 0u; axis < 3u; ++axis) {
        fr_fifo(x, fr_ld(x, task + 0x18u + axis * 4u) ^ UINT32_C(0x80000000));
    }
    fr_n(x, 11u);

    /* 0x1dc90: screen shake, halved every frame until it fades out. */
    shake = fr_ld(x, task + 0xfcu);
    fr_cmpo(x, 0u, shake);
    fr_n(x, 2u);
    if (shake != 0u) {
        fr_n(x, 2u);
        if (fr_bit(x, 0u, fr_ld(x, UINT32_C(0x00500020)))) {
            uint32_t next = 0u;
            fr_fifo(x, UINT32_C(0x03000606));
            fr_fifo(x, 0u);
            fr_fifo(x, shake);
            fr_fifo(x, 0u);
            next = fr_mulr(UINT32_C(0xbf000000), shake);
            fr_cmpr(x, UINT32_C(0x3bcccccd), next & UINT32_C(0x7fffffff));
            fr_n(x, 13u);
            if (fr_f(UINT32_C(0x3bcccccd)) < fr_f(next & UINT32_C(0x7fffffff))) {
                fr_st(x, task + 0xfcu, next);
            } else {
                fr_st(x, task + 0xfcu, 0u);
            }
            fr_n(x, 2u);
        }
    }
    send_matrix(x, LIGHT_CAMERA);
}

/* 0x1de64 / 0x1dec8: draw one fighter's body with its matrix, keep the
 * number of polygons it queued, then its shadow and hat. */
static void fighter_body(fr_ctx *x, uint32_t slot, uint32_t matrix, uint32_t count)
{
    uint32_t before = 0u;

    FR_G(x, 7) = fr_ld(x, slot);
    fr_n(x, 1u);
    send_matrix(x, matrix);
    fr_call(x, UINT32_C(0x00019ebc), fr_rob_area_check_19ebc);
    before = fr_ld(x, POLY_COUNT);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00018ef8), fr_rob_disp_18ef8);
    fr_stos(x, count, fr_ld(x, POLY_COUNT) - before);
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00061b88), fr_rob_kage_disp_outside_61b88);
    fr_call(x, UINT32_C(0x00062fac), fr_hat_off_disp_62fac);
}

/* 0x1e354 / 0x1e3bc: draw one fighter again (the reflection pass) and
 * add its polygons to the count. */
static void fighter_again(fr_ctx *x, uint32_t slot, uint32_t matrix, uint32_t count)
{
    uint32_t before = 0u;

    FR_G(x, 7) = fr_ld(x, slot);
    fr_n(x, 1u);
    send_matrix(x, matrix);
    before = fr_ld(x, POLY_COUNT);
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00018ef8), fr_rob_disp_18ef8);
    fr_stos(x, count, fr_ldos(x, count) + (fr_ld(x, POLY_COUNT) - before));
    fr_n(x, 5u);
    fr_call(x, UINT32_C(0x00062fac), fr_hat_off_disp_62fac);
}

/* 0x1e43c: a shadow blob (object 0x129) under each point of the task. */
static void blob(fr_ctx *x, uint32_t point)
{
    const uint32_t fifo = FR_G(x, 11) + FR_G(x, 12);
    unsigned axis = 0u;

    FR_G(x, 5) = point;
    fr_fifo(x, UINT32_C(0x00800101));
    fr_fifo(x, UINT32_C(0x03000606));
    for (axis = 0u; axis < 3u; ++axis) {
        fr_st(x, fifo + axis * 4u, fr_ld(x, point + 0x1cu + axis * 4u));
    }
    FR_G(x, 1) = 0u;
    FR_G(x, 0) = UINT32_C(0x129);
    fr_n(x, 9u);
    fr_call(x, UINT32_C(0x00007c60), fr_set_obj_7c60);
    fr_fifo(x, UINT32_C(0x01000202));
    fr_n(x, 2u);
}

static int task_bit(fr_ctx *x, uint32_t bit)
{
    fr_n(x, 2u);
    return fr_bit(x, bit, fr_ld(x, TASK(x)));
}

/* 0x1d458 camera_control, the in-fight frame. */
static void camera_scene(fr_ctx *x);

void fr_camera_control_1d458(fr_ctx *x)
{
    const uint32_t task = TASK(x);

    fr_n(x, 3u);
    if (fr_bit(x, 6u, fr_ld(x, task))) {
        fr_unsupported(x);
        return;
    }
    fr_n(x, 2u);
    if (!fr_bit(x, 5u, fr_ld(x, UINT32_C(0x00508000)))) {
        /* 0x1d470: the screen offsets for this resolution. */
        fr_fifo(x, UINT32_C(0x0b001616));
        fr_fifo(x, fr_ld(x, UINT32_C(0x00501084)));
        fr_fifo(x, UINT32_C(0x435f3333));
        fr_st(x, task + 0x5cu, fr_fifo_read(x));
        fr_fifo(x, UINT32_C(0x0b001616));
        fr_fifo(x, fr_ld(x, UINT32_C(0x00501088)));
        fr_fifo(x, UINT32_C(0x432ccccd));
        fr_st(x, task + 0x60u, fr_fifo_read(x));
        fr_n(x, 18u);
        if (fr_ldob(x, task + 0x40u) == CAMERA_VICTORY_MODE) {
            fr_call(x, UINT32_C(0x0006aec4), fr_camera_victory_6aec4);
        } else if (fr_ldob(x, task + 0x40u) == CAMERA_SCRIPT_START_MODE) {
            fr_call(x, UINT32_C(0x00021bec), fr_camera_script_start_21bec);
        } else if (fr_ldob(x, task + 0x40u) == CAMERA_SCRIPT_MODE) {
            fr_call(x, UINT32_C(0x00021c08), fr_camera_script_21c08);
        } else {
            fr_unsupported(x);
            return;
        }
        camera_floor(x);
        fr_n(x, 4u);
        if ((features(x) & ((1u << 3u) | (1u << 4u))) != 0u) {
            fr_unsupported(x);
            return;
        }
        (void)fr_bit(x, 4u, features(x));
        fr_n(x, 1u);
    }

    /* 0x1d5cc */
    fr_call(x, UINT32_C(0x000214dc), fr_area_check_214dc);
    fr_stob(x, task + 0xfau, FR_G(x, 0));
    fr_n(x, 1u);
    fr_call(x, UINT32_C(0x00020558), fr_camera_derived_state_update_20558);
    fr_st(x, UINT32_C(0x00500174), 0u);
    fr_st(x, UINT32_C(0x00500178), 0u);
    fr_st(x, UINT32_C(0x0050017c), 0u);
    fr_st(x, UINT32_C(0x00500180), 0u);
    FR_G(x, 7) = fr_ld(x, FIGHTER_1);
    fr_st(x, UINT32_C(0x0050109c), fr_ld(x, UINT32_C(0x0050a0e0) + fr_ldob(x, FR_G(x, 7) + 0x1b0u) * 4u));
    FR_G(x, 7) = fr_ld(x, FIGHTER_2);
    fr_st(x, UINT32_C(0x005010a0), fr_ld(x, UINT32_C(0x0050a0e0) + fr_ldob(x, FR_G(x, 7) + 0x1b0u) * 4u));
    fr_stos(x, UINT32_C(0x005010e8), 0u);
    fr_stos(x, UINT32_C(0x005010ea), 0u);
    fr_n(x, 17u);
    fr_call(x, UINT32_C(0x0001fc00), fr_send_lay_realtime_1fc00);
    fr_st(x, task, fr_ld(x, task) & ~UINT32_C(1));
    fr_n(x, 3u);
    camera_scene(x);
}

static void camera_scene(fr_ctx *x)
{
    const uint32_t task = TASK(x);
    uint32_t mode;

    fr_n(x, 4u);
    if (fr_bit(x, 3u, features(x))) {
        fr_unsupported(x);
        return;
    }

    /* 0x1d8e8 */
    fr_n(x, 2u);
    if (fr_bit(x, 0u, fr_ldob(x, VIEW_FLAGS))) {
        return;
    }
    choose_fighters(x);

    /* 0x1d984: camera rotation (roll, pitch, heading). */
    fr_fifo(x, UINT32_C(0x01800303));
    fr_n(x, 2u);
    ring_word(x, fr_ldis(x, task + 0x24u), 1, UINT32_C(0x36006c6c));
    ring_word(x, fr_ldis(x, task + 0x26u), 1, UINT32_C(0x36806d6d));
    ring_word(x, fr_ldis(x, task + 0x28u), 1, UINT32_C(0x37006e6e));
    fr_fifo(x, UINT32_C(0x00800101));
    fr_n(x, 2u);
    ring_word(x, fr_ldis(x, UINT32_C(0x00501022)), 0, UINT32_C(0x36806d6d));
    ring_word(x, fr_ldis(x, UINT32_C(0x00501020)), 0, UINT32_C(0x36006c6c));
    {
        const uint32_t light = fr_ld(x, UINT32_C(0x00501098));
        fr_n(x, 3u);
        fighter_light(x, light, UINT32_C(0x005010e8), UINT32_C(0x0050109c), LIGHT_FIGHTER_1, 1);
        fighter_light(x, light, UINT32_C(0x005010ea), UINT32_C(0x005010a0), LIGHT_FIGHTER_2, 0);
        fr_fifo(x, UINT32_C(0x01000202));
        fr_n(x, 2u);
    }
    fr_call(x, UINT32_C(0x00021550), fr_sub_21550);
    send_view(x);

    /* 0x1dd24: the attract and title run modes stop here. */
    mode = fr_ldob(x, RUN_MODE);
    fr_cmpo(x, 6u, mode);
    fr_n(x, 3u);
    if (mode == 6u) {
        return;
    }
    fr_cmpo(x, 7u, mode);
    fr_n(x, 2u);
    if (mode == 7u) {
        return;
    }
    fr_n(x, 4u);
    if (fr_bit(x, 28u, fr_ld(x, UINT32_C(0x00508060))) ||
        fr_bit(x, 25u, fr_ld(x, UINT32_C(0x00500068)))) {
        fr_unsupported(x);
        return;
    }

    /* 0x1dd60: ground and objects, then the stage. */
    set_window(x);
    fr_call(x, UINT32_C(0x00020708), fr_ground_disp_20708);
    fr_call(x, UINT32_C(0x0006ca84), fr_object_control_6ca84);
    fr_n(x, 4u);
    if (fr_bit(x, 4u, features(x))) {
        fr_unsupported(x);
        return;
    }
    fr_call(x, UINT32_C(0x0002173c), fr_make_kage_matrix_2173c);
    fr_call(x, UINT32_C(0x0001e52c), fr_calc_effect_matrix_1e52c);
    link_list(x, UINT32_C(0x0050183c));
    set_window(x);
    fr_call(x, UINT32_C(0x000202e8), fr_sub_202e8);
    fr_call(x, UINT32_C(0x00030500), fr_sub_30500);
    fr_call(x, UINT32_C(0x00021368), fr_sub_21368);
    fr_stob(x, task + 0xfau, fr_ldob(x, task + 0xfau) | 1u);
    fr_n(x, 3u);
    fr_call(x, UINT32_C(0x00061684), fr_rob_kage_set_flag_61684);

    /* 0x1de64: the fighters. */
    if (task_bit(x, 1u)) {
        fighter_body(x, FIGHTER_1, LIGHT_FIGHTER_1, UINT32_C(0x00500174));
    }
    if (task_bit(x, 2u)) {
        fighter_body(x, FIGHTER_2, LIGHT_FIGHTER_2, UINT32_C(0x00500176));
    }
    send_matrix(x, LIGHT_CAMERA);
    link_list(x, UINT32_C(0x00501844));
    link_list(x, UINT32_C(0x0050182c));
    set_window(x);
    fr_call(x, UINT32_C(0x00020400), fr_mirror_disp_20400);
    link_list(x, UINT32_C(0x0050184c));
    set_window(x);
    fr_call(x, UINT32_C(0x00020488), fr_mirror_rob_disp_20488);
    link_list(x, UINT32_C(0x00501834));
    link_list(x, UINT32_C(0x00501854));
    set_window(x);
    fr_call(x, UINT32_C(0x00020064), fr_stage_disp_20064);
    link_list(x, UINT32_C(0x0050185c));
    set_window(x);

    /* 0x1e230: shadows. */
    fr_stob(x, task + 0xfau, fr_ldob(x, task + 0xfau) & ~1u);
    fr_n(x, 3u);
    if (task_bit(x, 1u)) {
        FR_G(x, 7) = fr_ld(x, FIGHTER_1);
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x00061ac4), fr_rob_kage_disp_61ac4);
    }
    if (task_bit(x, 2u)) {
        FR_G(x, 7) = fr_ld(x, FIGHTER_2);
        fr_n(x, 1u);
        fr_call(x, UINT32_C(0x00061ac4), fr_rob_kage_disp_61ac4);
    }
    fr_call(x, UINT32_C(0x00021904), fr_name_char_kage_disp_21904);
    link_list(x, UINT32_C(0x00501864));
    link_list(x, UINT32_C(0x00501824));
    set_window(x);

    /* 0x1e354: the fighters' second pass, then the extras. */
    if (task_bit(x, 1u)) {
        fighter_again(x, FIGHTER_1, LIGHT_FIGHTER_1, UINT32_C(0x00500174));
    }
    if (task_bit(x, 2u)) {
        fighter_again(x, FIGHTER_2, LIGHT_FIGHTER_2, UINT32_C(0x00500176));
    }
    fr_call(x, UINT32_C(0x00021864), fr_name_char_disp_21864);
    fr_call(x, UINT32_C(0x00056ee0), fr_sub_56ee0);
    fr_call(x, UINT32_C(0x00021220), fr_sub_21220);
    fr_call(x, UINT32_C(0x00031408), fr_sub_31408);
    if (task_bit(x, 24u)) {
        blob(x, task + 0x1bcu);
        blob(x, task + 0x1e4u);
    }
    link_list(x, UINT32_C(0x0050186c));
}


/* Active fight joins the same scene builder after composing its camera.
 * Preflight before geometry FIFO writes, as with the intro and victory. */
vf2_status fr_active_camera_scene(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};

    if (machine == NULL || cpu == NULL || cpu->ip != 0x1d660u ||
        cpu->local_frame_depth != 2u || !camera_scene_supported(&x))
        return VF2_ERROR_UNSUPPORTED;
    return fr_run_entered(machine, cpu, camera_scene);
}
