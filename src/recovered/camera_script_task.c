/* Camera task body at 0x1d458 when the camera runs a scripted move
 * (mode handler 0x21bec), as on the first frame of a fight.
 *
 * The routine talks to the geometry coprocessor (TGP) through its FIFO
 * word at g11 + g12: it writes a packet header and the arguments, then
 * reads the reply words. The coprocessor is treated as an external device,
 * so this port emits the same FIFO traffic and reads whatever the device
 * answers. (g10)[g12] is the second display port the routine feeds.
 *
 * Covered path: task flag bit 6 clear, runtime flag bit 5 clear, input
 * profile bits 3..6 clear, display control bit 0 clear, runtime mode 6
 * or 7 (the routine returns before the in-fight tail), and a camera
 * script whose step type dispatches to 0x21e9c then 0x21fd8. Anything
 * else is refused before the first write. */
#include "texture_bridge_internal.h"
#include "vf2/i960/executor.h"

#include <string.h>

#define CAMERA_TASK_ENTRY UINT32_C(0x0001d458)
#define CAMERA_SCRIPT_HANDLER UINT32_C(0x00021bec)
#define CAMERA_SCRIPT_SETUP UINT32_C(0x00021e9c)
#define CAMERA_SCRIPT_APPLY UINT32_C(0x00021fd8)
#define CAMERA_MODE_HANDLERS UINT32_C(0x0006e2e4)
#define CAMERA_SETUP_HANDLERS UINT32_C(0x0006e2cc)
#define CAMERA_APPLY_HANDLERS UINT32_C(0x0006e2d8)
#define CAMERA_RING_INDEX UINT32_C(0x005001e4)
#define CAMERA_RING_BASE UINT32_C(0x0090e000)

#define F_ONE UINT32_C(0x3f800000)

static float cam_float(uint32_t bits)
{
    float value = 0.0f;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static uint32_t cam_bits(float value)
{
    uint32_t bits = 0u;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/* i960 real ops as the executor performs them: dst = src2 op src1. */
static uint32_t real_add(uint32_t src1, uint32_t src2)
{
    return cam_bits(cam_float(src2) + cam_float(src1));
}

static uint32_t real_sub(uint32_t src1, uint32_t src2)
{
    return cam_bits(cam_float(src2) - cam_float(src1));
}

static uint32_t real_mul(uint32_t src1, uint32_t src2)
{
    return cam_bits(cam_float(src2) * cam_float(src1));
}

static uint32_t real_div(uint32_t src1, uint32_t src2)
{
    return cam_bits(cam_float(src2) / cam_float(src1));
}

static uint32_t int_to_real(uint32_t value)
{
    return cam_bits((float)(int32_t)value);
}

static vf2_status rd8(const vf2_model2a *m, uint32_t address, uint32_t *value)
{
    uint8_t byte = 0u;
    vf2_status status = vf2_model2a_read(m, address, &byte, sizeof(byte));
    *value = byte;
    return status;
}

static vf2_status rd16(const vf2_model2a *m, uint32_t address, uint32_t *value)
{
    uint8_t data[2] = {0u, 0u};
    vf2_status status = vf2_model2a_read(m, address, data, sizeof(data));
    *value = (uint32_t)data[0] | ((uint32_t)data[1] << 8u);
    return status;
}

static vf2_status rd16s(const vf2_model2a *m, uint32_t address, uint32_t *value)
{
    vf2_status status = rd16(m, address, value);
    *value = (uint32_t)(int32_t)(int16_t)(uint16_t)*value;
    return status;
}

static vf2_status wr8(vf2_model2a *m, uint32_t address, uint32_t value)
{
    const uint8_t byte = (uint8_t)value;
    return vf2_model2a_write(m, address, &byte, sizeof(byte));
}

static vf2_status wr16(vf2_model2a *m, uint32_t address, uint32_t value)
{
    const uint8_t data[2] = {(uint8_t)value, (uint8_t)(value >> 8u)};
    return vf2_model2a_write(m, address, data, sizeof(data));
}

#define TRY(expression)                                                     \
    do {                                                                    \
        status = (expression);                                              \
        if (status != VF2_OK) {                                             \
            return status;                                                  \
        }                                                                   \
    } while (0)

/* stt / ldt against a single address touch three consecutive words. */
static vf2_status store_triple(vf2_model2a *m, uint32_t address, const uint32_t *words)
{
    vf2_status status = VF2_OK;
    unsigned index = 0u;
    for (index = 0u; index < 3u && status == VF2_OK; ++index) {
        status = vf2_model2a_write_u32(m, address + index * 4u, words[index]);
    }
    return status;
}

static vf2_status load_triple(const vf2_model2a *m, uint32_t address, uint32_t *words)
{
    vf2_status status = VF2_OK;
    unsigned index = 0u;
    for (index = 0u; index < 3u && status == VF2_OK; ++index) {
        status = vf2_model2a_read_u32(m, address + index * 4u, &words[index]);
    }
    return status;
}

/* 0x1d990..0x1da28 and 0x1da38..0x1db70: when the halfword is nonzero,
 * append it (negated or not) to the ring at 0x90e000 and send the packet
 * header that consumes it. */
static vf2_status push_ring_word(vf2_model2a *m, uint32_t fifo, uint32_t source,
                                 int negate, uint32_t header, uint64_t *n)
{
    uint32_t value = 0u;
    uint32_t index = 0u;
    vf2_status status = VF2_OK;

    TRY(rd16s(m, source, &value));
    *n += 2u;
    if (value == 0u) {
        return VF2_OK;
    }
    TRY(vf2_model2a_read_u32(m, CAMERA_RING_INDEX, &index));
    if (negate) {
        value = 0u - value;
    }
    TRY(vf2_model2a_write_u32(m, CAMERA_RING_BASE + index, value));
    TRY(wr8(m, CAMERA_RING_INDEX, index + 4u));
    TRY(vf2_model2a_write_u32(m, fifo, header));
    *n += negate ? 7u : 6u;
    return VF2_OK;
}

/* 0x21f5c / 0x21ee8: per-axis step = (end - start) / frames. */
static vf2_status script_step(vf2_model2a *m, uint32_t from, uint32_t to,
                              uint32_t frames, uint32_t destination)
{
    uint32_t start[3];
    uint32_t end[3];
    uint32_t step[3];
    unsigned axis = 0u;
    vf2_status status = VF2_OK;

    TRY(load_triple(m, from, start));
    TRY(load_triple(m, to, end));
    for (axis = 0u; axis < 3u; ++axis) {
        step[axis] = real_div(frames, real_sub(start[axis], end[axis]));
    }
    return store_triple(m, destination, step);
}

/* 0x21bec: start a scripted camera move. Returns the instruction count of
 * the handler, its ret included. */
static vf2_status camera_script_start(vf2_model2a *m, uint32_t task, uint32_t fifo,
                                      uint32_t script, uint64_t *n)
{
    static const uint32_t prev_offsets[6] = {0x218u, 0x21cu, 0x220u, 0x298u, 0x29cu, 0x2a0u};
    static const uint32_t next_offsets[6] = {0x224u, 0x228u, 0x22cu, 0x2a4u, 0x2a8u, 0x2acu};
    const uint32_t zero[3] = {0u, 0u, 0u};
    uint32_t first = 0u;
    uint32_t second = 0u;
    uint32_t frames = 0u;
    uint32_t time = 0u;
    uint32_t value = 0u;
    uint32_t reply[6];
    uint32_t position[3];
    uint32_t speed = 0u;
    unsigned index = 0u;
    vf2_status status = VF2_OK;

    /* 0x21bec..0x21c38: mode 16, step counter and frame clear, dispatch. */
    TRY(wr8(m, task + 0x40u, 16u));
    TRY(wr8(m, task + 0x294u, 0u));
    TRY(wr16(m, task + 0x06u, 0u));
    *n += 10u;

    /* 0x21e9c: frame count of this step, time = 0. */
    TRY(rd16(m, script + 0x3cu, &first));
    TRY(rd16(m, script + 0x1cu, &second));
    frames = int_to_real(first - second);
    TRY(vf2_model2a_write_u32(m, task + 0x230u, frames));
    TRY(vf2_model2a_write_u32(m, task + 0x214u, 0u));
    TRY(rd8(m, task + 0x294u, &value));
    *n += 9u;
    /* The step counter was cleared above, so the previous-step slope is 0. */
    TRY(store_triple(m, task + 0x218u, zero));
    TRY(store_triple(m, task + 0x298u, zero));
    *n += 5u;

    TRY(rd8(m, script + 0x3eu, &value));
    *n += 2u;
    if (value == 0u) {
        TRY(store_triple(m, task + 0x224u, zero));
        TRY(store_triple(m, task + 0x2a4u, zero));
        *n += 5u;
    } else {
        uint32_t next_frames = 0u;
        TRY(rd16(m, script + 0x1cu, &first));
        TRY(rd16(m, script + 0x5cu, &second));
        next_frames = int_to_real((uint32_t)((int32_t)(second - first) >> 5));
        TRY(script_step(m, script, script + 0x40u, next_frames, task + 0x224u));
        TRY(script_step(m, script + 0x0cu, script + 0x4cu, next_frames, task + 0x2a4u));
        *n += 23u;
    }
    *n += 1u;

    /* 0x21c3c: count the frame and dispatch the apply handler. */
    TRY(rd16(m, task + 0x06u, &value));
    TRY(wr16(m, task + 0x06u, value + 1u));
    *n += 6u;

    /* 0x21fd8: six interpolations (position, then target). */
    TRY(vf2_model2a_read_u32(m, task + 0x230u, &frames));
    TRY(vf2_model2a_read_u32(m, task + 0x214u, &time));
    for (index = 0u; index < 6u; ++index) {
        uint32_t from = 0u;
        uint32_t to = 0u;
        uint32_t prev = 0u;
        uint32_t next = 0u;
        TRY(vf2_model2a_read_u32(m, script + index * 4u, &from));
        TRY(vf2_model2a_read_u32(m, script + 0x20u + index * 4u, &to));
        TRY(vf2_model2a_read_u32(m, task + prev_offsets[index], &prev));
        TRY(vf2_model2a_read_u32(m, task + next_offsets[index], &next));
        TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x19003232)));
        TRY(vf2_model2a_write_u32(m, fifo, frames));
        TRY(vf2_model2a_write_u32(m, fifo, time));
        TRY(vf2_model2a_write_u32(m, fifo, from));
        TRY(vf2_model2a_write_u32(m, fifo, to));
        TRY(vf2_model2a_write_u32(m, fifo, prev));
        TRY(vf2_model2a_write_u32(m, fifo, next));
        TRY(vf2_model2a_read_u32(m, fifo, &reply[index]));
        if (index < 3u) {
            TRY(vf2_model2a_write_u32(m, task + 0x18u + index * 4u, reply[index]));
        }
        *n += index == 0u ? 16u : (index < 3u ? 14u : 13u);
    }

    /* 0x2213c: advance time, then derive heading and pitch. */
    TRY(vf2_model2a_write_u32(m, task + 0x214u, real_add(F_ONE, time)));
    TRY(load_triple(m, task + 0x18u, position));
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x16002c2c)));
    TRY(vf2_model2a_write_u32(m, fifo, position[0]));
    TRY(vf2_model2a_write_u32(m, fifo, reply[3]));
    TRY(vf2_model2a_write_u32(m, fifo, position[1]));
    TRY(vf2_model2a_write_u32(m, fifo, reply[4]));
    TRY(vf2_model2a_write_u32(m, fifo, position[2]));
    TRY(vf2_model2a_write_u32(m, fifo, reply[5]));
    TRY(vf2_model2a_read_u32(m, fifo, &value));
    speed = real_div(value, real_sub(position[1], reply[4]));
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x13002626)));
    TRY(vf2_model2a_write_u32(m, fifo, speed));
    TRY(rd16s(m, fifo, &speed));
    *n += 21u;
    if ((int32_t)speed >= INT32_C(0x2000)) {
        speed = UINT32_C(0x2000);
        *n += 1u;
    }
    TRY(wr16(m, task + 0x24u, speed));
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x17802f2f)));
    TRY(vf2_model2a_write_u32(m, fifo, position[2]));
    TRY(vf2_model2a_write_u32(m, fifo, reply[5]));
    TRY(vf2_model2a_write_u32(m, fifo, reply[3]));
    TRY(vf2_model2a_write_u32(m, fifo, position[0]));
    TRY(vf2_model2a_read_u32(m, fifo, &value));
    TRY(wr16(m, task + 0x26u, value));
    *n += 10u;
    return VF2_OK;
}

/* 0x214dc: classify the camera position against the stage range. */
static vf2_status camera_range_flags(const vf2_model2a *m, uint32_t x, uint32_t y,
                                     uint32_t z, uint32_t *flags, uint64_t *n)
{
    uint32_t range = 0u;
    uint32_t negative = 0u;
    uint32_t result = 0u;
    uint32_t limit = 0u;
    vf2_status status = VF2_OK;

    TRY(vf2_model2a_read_u32(m, UINT32_C(0x0050a00c), &range));
    negative = range | UINT32_C(0x80000000);
    *n += 8u;
    if (!((int32_t)x <= (int32_t)range)) {
        result |= 1u << 3u;
        *n += 1u;
    }
    if (!(x <= negative)) {
        result |= 1u << 4u;
        *n += 1u;
    }
    if (!((int32_t)z <= (int32_t)range)) {
        result |= 1u << 1u;
        *n += 1u;
    }
    if (!(z <= negative)) {
        result |= 1u << 2u;
        *n += 1u;
    }
    if (result == 0u) {
        TRY(vf2_model2a_read_u32(m, UINT32_C(0x0050a148), &limit));
        *n += 3u;
        if (!(cam_float(y) > cam_float(limit))) {
            const uint32_t abs_x = x & UINT32_C(0x7fffffff);
            const uint32_t abs_z = z & UINT32_C(0x7fffffff);
            uint32_t bit = 1u;
            uint32_t sign_source = z;
            *n += 5u;
            if (!(abs_z >= abs_x)) {
                bit = 3u;
                sign_source = x;
                *n += 2u;
            }
            *n += 1u;
            if ((sign_source & UINT32_C(0x80000000)) != 0u) {
                ++bit;
                *n += 1u;
            }
            result |= UINT32_C(1) << bit;
            *n += 1u;
        }
    }
    *n += 2u;
    *flags = result;
    return VF2_OK;
}

vf2_status execute_camera_script_task(vf2_model2a *m, vf2_i960_cpu *cpu,
                                      uint64_t *instructions)
{
    uint32_t *const g = &cpu->registers[VF2_I960_G0_REGISTER];
    const uint32_t task = g[13];
    const uint32_t fifo = g[11] + g[12];
    const uint32_t port = g[10] + g[12];
    uint32_t flags = 0u;
    uint32_t runtime = 0u;
    uint32_t mode = 0u;
    uint32_t handler = 0u;
    uint32_t script = 0u;
    uint32_t step_type = 0u;
    uint32_t setup = 0u;
    uint32_t apply = 0u;
    uint32_t input_index = 0u;
    uint32_t input = 0u;
    uint32_t control = 0u;
    uint32_t run_mode = 0u;
    uint32_t value = 0u;
    uint32_t words[3];
    uint32_t scaled[3];
    uint32_t scale = 0u;
    uint32_t fighter = 0u;
    uint32_t pitch = 0u;
    uint32_t base = 0u;
    uint64_t n = 0u;
    unsigned index = 0u;
    vf2_status status = VF2_OK;

    if (m == NULL || cpu == NULL || instructions == NULL ||
        cpu->ip != CAMERA_TASK_ENTRY || cpu->local_frame_depth == 0u) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }

    TRY(vf2_model2a_read_u32(m, task, &flags));
    TRY(vf2_model2a_read_u32(m, UINT32_C(0x00508000), &runtime));
    TRY(rd8(m, task + 0x40u, &mode));
    TRY(vf2_model2a_read_u32(m, CAMERA_MODE_HANDLERS + mode * 4u, &handler));
    TRY(vf2_model2a_read_u32(m, task + 0x210u, &script));
    TRY(rd8(m, script + 0x1eu, &step_type));
    TRY(vf2_model2a_read_u32(m, CAMERA_SETUP_HANDLERS + step_type * 4u, &setup));
    TRY(vf2_model2a_read_u32(m, CAMERA_APPLY_HANDLERS + step_type * 4u, &apply));
    TRY(rd8(m, UINT32_C(0x00500064), &input_index));
    TRY(rd16(m, UINT32_C(0x0006eea0) + (input_index << 8u), &input));
    TRY(rd8(m, UINT32_C(0x0050009c), &control));
    TRY(rd8(m, UINT32_C(0x0050002b), &run_mode));
    if ((flags & (UINT32_C(1) << 6u)) != 0u ||
        (runtime & (UINT32_C(1) << 5u)) != 0u ||
        handler != CAMERA_SCRIPT_HANDLER ||
        setup != CAMERA_SCRIPT_SETUP || apply != CAMERA_SCRIPT_APPLY ||
        (input & UINT32_C(0x0078)) != 0u ||
        (control & 1u) != 0u ||
        (run_mode != 6u && run_mode != 7u)) {
        return VF2_ERROR_UNSUPPORTED;
    }

    /* 0x1d458..0x1d4d4: field-of-view replies, then the mode handler. */
    TRY(vf2_model2a_read_u32(m, UINT32_C(0x00501084), &value));
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x0b001616)));
    TRY(vf2_model2a_write_u32(m, fifo, value));
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x435f3333)));
    TRY(vf2_model2a_read_u32(m, fifo, &value));
    TRY(vf2_model2a_write_u32(m, task + 0x5cu, value));
    TRY(vf2_model2a_read_u32(m, UINT32_C(0x00501088), &value));
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x0b001616)));
    TRY(vf2_model2a_write_u32(m, fifo, value));
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x432ccccd)));
    TRY(vf2_model2a_read_u32(m, fifo, &value));
    TRY(vf2_model2a_write_u32(m, task + 0x60u, value));
    n += 24u;
    TRY(camera_script_start(m, task, fifo, script, &n));

    /* 0x1d4d8: keep the camera above the floor height for its x. */
    TRY(load_triple(m, task + 0x18u, &g[0]));
    TRY(rd16s(m, UINT32_C(0x0050a024), &value));
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x12002424)));
    TRY(vf2_model2a_write_u32(m, fifo, value));
    TRY(vf2_model2a_write_u32(m, fifo, g[0]));
    TRY(vf2_model2a_read_u32(m, fifo, &value));
    value = real_add(UINT32_C(0x3d4ccccd), value);
    n += 11u;
    if (cam_float(g[1]) < cam_float(value)) {
        g[1] = value;
        TRY(vf2_model2a_write_u32(m, task + 0x1cu, value));
        n += 2u;
    }
    n += 5u;

    /* 0x1d5cc: range flags, aim helper, per-frame globals. */
    TRY(camera_range_flags(m, g[0], g[1], g[2], &value, &n));
    g[0] = value;
    TRY(wr8(m, task + 0xfau, value));
    n += 2u;
    TRY(vf2_model2a_read_u32(m, task, &flags));
    TRY(vf2_model2a_write_u32(m, task, flags | (UINT32_C(1) << 8u)));
    n += 1u + 8u;
    for (index = 0u; index < 4u; ++index) {
        TRY(vf2_model2a_write_u32(m, UINT32_C(0x00500174) + index * 4u, 0u));
    }
    for (index = 0u; index < 2u; ++index) {
        TRY(vf2_model2a_read_u32(m, UINT32_C(0x00500804) + index * 4u, &fighter));
        TRY(rd8(m, fighter + 0x1b0u, &value));
        TRY(vf2_model2a_read_u32(m, UINT32_C(0x0050a0e0) + value * 4u, &value));
        TRY(vf2_model2a_write_u32(m, UINT32_C(0x0050109c) + index * 4u, value));
        g[7] = fighter;
    }
    TRY(wr16(m, UINT32_C(0x005010e8), 0u));
    TRY(wr16(m, UINT32_C(0x005010ea), 0u));
    n += 18u + 5u;
    TRY(vf2_model2a_read_u32(m, task, &flags));
    flags &= ~UINT32_C(1);
    TRY(vf2_model2a_write_u32(m, task, flags));
    n += 3u + 4u;

    /* 0x1d8e8: visibility flags from the display control byte. */
    flags &= ~(UINT32_C(1) << 1u);
    n += 6u;
    if ((control & 2u) == 0u) {
        flags |= UINT32_C(1) << 1u;
        n += 1u;
    }
    flags &= ~(UINT32_C(1) << 2u);
    TRY(rd8(m, task + 0xdeu, &value));
    n += 3u;
    if ((value & 1u) != 0u) {
        n += 2u;
        if ((control & 4u) == 0u) {
            flags |= UINT32_C(1) << 2u;
            n += 1u;
        }
    }
    TRY(vf2_model2a_write_u32(m, task, flags));
    n += 1u + 5u;

    /* 0x1d984: camera roll/yaw/pitch words through the ring. */
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x01800303)));
    n += 2u;
    TRY(push_ring_word(m, fifo, task + 0x24u, 1, UINT32_C(0x36006c6c), &n));
    TRY(push_ring_word(m, fifo, task + 0x26u, 1, UINT32_C(0x36806d6d), &n));
    TRY(push_ring_word(m, fifo, task + 0x28u, 1, UINT32_C(0x37006e6e), &n));
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x00800101)));
    n += 2u;
    TRY(push_ring_word(m, fifo, UINT32_C(0x00501022), 0, UINT32_C(0x36806d6d), &n));
    TRY(push_ring_word(m, fifo, UINT32_C(0x00501020), 0, UINT32_C(0x36006c6c), &n));

    /* 0x1daa0: transform both fighters' reference points. */
    TRY(vf2_model2a_read_u32(m, UINT32_C(0x00501098), &pitch));
    n += 3u;
    for (index = 0u; index < 2u; ++index) {
        const uint32_t origin[3] = {0u, 0u, pitch};
        TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x00800101)));
        n += 2u;
        TRY(push_ring_word(m, fifo, UINT32_C(0x005010e8) + index * 2u, 0,
                           UINT32_C(0x37006e6e), &n));
        TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x14802929)));
        TRY(store_triple(m, fifo, origin));
        TRY(load_triple(m, fifo, words));
        TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x01000202)));
        if (index == 0u) {
            TRY(store_triple(m, UINT32_C(0x0050108c), words));
            n += 1u;
        }
        TRY(vf2_model2a_read_u32(m, UINT32_C(0x0050109c) + index * 4u, &scale));
        scaled[0] = real_mul(scale, words[0]);
        scaled[1] = real_mul(scale, words[1]);
        scaled[2] = real_mul(scale, words[2]);
        TRY(store_triple(m, UINT32_C(0x005010ac) + index * 12u, scaled));
        n += 11u;
    }
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x01000202)));
    n += 3u;

    /* 0x21550: unit zoom, no shake offset. */
    TRY(vf2_model2a_write_u32(m, task + 0x13cu, F_ONE));
    TRY(vf2_model2a_write_u32(m, task + 0x140u, 0u));
    n += 6u;

    /* 0x1dbc0: projection pair from zoom and field of view. */
    TRY(vf2_model2a_read_u32(m, task + 0x140u, &value));
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x07000e0e)));
    TRY(vf2_model2a_write_u32(m, fifo, 0u));
    TRY(vf2_model2a_write_u32(m, fifo, 0u));
    TRY(vf2_model2a_write_u32(m, fifo, value));
    TRY(vf2_model2a_read_u32(m, task + 0x13cu, &value));
    TRY(vf2_model2a_read_u32(m, UINT32_C(0x00501084), &words[0]));
    TRY(vf2_model2a_read_u32(m, UINT32_C(0x00501088), &words[1]));
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x2f005e5e)));
    TRY(vf2_model2a_write_u32(m, fifo, value));
    TRY(vf2_model2a_write_u32(m, fifo, words[0]));
    TRY(vf2_model2a_write_u32(m, fifo, words[1]));
    TRY(vf2_model2a_write_u32(m, fifo, words[1]));
    TRY(vf2_model2a_read_u32(m, fifo, &words[0]));
    TRY(vf2_model2a_read_u32(m, fifo, &words[1]));
    TRY(vf2_model2a_read_u32(m, fifo, &words[1]));
    TRY(vf2_model2a_write_u32(m, UINT32_C(0x005010c8), words[0]));
    TRY(vf2_model2a_write_u32(m, UINT32_C(0x005010cc), words[1]));
    n += 19u;

    /* 0x1dc20: projection words to the display port. */
    base = g[10];
    TRY(vf2_model2a_write_u32(m, base + 0x90u, 0u));
    TRY(vf2_model2a_read_u32(m, UINT32_C(0x005010c8), &value));
    TRY(vf2_model2a_write_u32(m, port, value));
    TRY(vf2_model2a_read_u32(m, UINT32_C(0x005010cc), &value));
    TRY(vf2_model2a_write_u32(m, port, value));
    TRY(vf2_model2a_read_u32(m, UINT32_C(0x005010c4), &scale));
    TRY(vf2_model2a_read_u32(m, UINT32_C(0x005010c8), &value));
    value = real_mul(scale, value);
    TRY(vf2_model2a_write_u32(m, base + 0x160u, 0u));
    TRY(vf2_model2a_write_u32(m, port, value));
    n += 13u;

    /* 0x1dc60: camera position, mirrored, to the coprocessor. */
    TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x03000606)));
    for (index = 0u; index < 3u; ++index) {
        TRY(vf2_model2a_read_u32(m, task + 0x18u + index * 4u, &value));
        TRY(vf2_model2a_write_u32(m, fifo, value ^ UINT32_C(0x80000000)));
    }
    TRY(vf2_model2a_read_u32(m, task + 0xfcu, &value));
    n += 13u;
    if (value != 0u) {
        uint32_t frame = 0u;
        TRY(vf2_model2a_read_u32(m, UINT32_C(0x00500020), &frame));
        n += 2u;
        if ((frame & 1u) != 0u) {
            uint32_t decayed = 0u;
            TRY(vf2_model2a_write_u32(m, fifo, UINT32_C(0x03000606)));
            TRY(vf2_model2a_write_u32(m, fifo, 0u));
            TRY(vf2_model2a_write_u32(m, fifo, value));
            TRY(vf2_model2a_write_u32(m, fifo, 0u));
            decayed = real_mul(UINT32_C(0xbf000000), value);
            if (cam_float(UINT32_C(0x3bcccccd)) <
                cam_float(decayed & UINT32_C(0x7fffffff))) {
                TRY(vf2_model2a_write_u32(m, task + 0xfcu, decayed));
            } else {
                TRY(vf2_model2a_write_u32(m, task + 0xfcu, 0u));
            }
            n += 13u + 2u;
        }
    }

    /* 0x1dcfc: eye point to the display port, then leave outside a fight. */
    TRY(vf2_model2a_write_u32(m, base + 0xa0u, 0u));
    for (index = 0u; index < 3u; ++index) {
        TRY(vf2_model2a_read_u32(m, UINT32_C(0x0050108c) + index * 4u, &value));
        TRY(vf2_model2a_write_u32(m, port, value));
    }
    n += 9u + 3u + (run_mode == 7u ? 2u : 0u);
    set_unsigned_condition(cpu, run_mode, run_mode);

    account_nested_procedure(cpu, 5u, 5u);
    *instructions = n + 1u;
    return finish_recovered_procedure(m, cpu, n + 1u);
}
