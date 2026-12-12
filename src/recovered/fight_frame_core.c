/* Shared machinery and the small leaf routines of the in-fight frame
 * (see fight_frame_internal.h). */
#include "fight_frame_internal.h"

#include <math.h>
#include <string.h>

static void fr_fail(fr_ctx *x, vf2_status status)
{
    if (x->status == VF2_OK && status != VF2_OK) {
        x->status = status;
    }
}

uint32_t fr_ld(fr_ctx *x, uint32_t address)
{
    uint32_t value = 0u;

    fr_fail(x, vf2_model2a_read_u32(x->m, address, &value));
    return value;
}

uint32_t fr_ldob(fr_ctx *x, uint32_t address)
{
    uint8_t byte = 0u;

    fr_fail(x, vf2_model2a_read(x->m, address, &byte, 1u));
    return byte;
}

uint32_t fr_ldos(fr_ctx *x, uint32_t address)
{
    uint8_t bytes[2] = {0u, 0u};

    fr_fail(x, vf2_model2a_read(x->m, address, bytes, 2u));
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u);
}

uint32_t fr_ldis(fr_ctx *x, uint32_t address)
{
    return (uint32_t)(int32_t)(int16_t)(uint16_t)fr_ldos(x, address);
}

uint32_t fr_ldib(fr_ctx *x, uint32_t address)
{
    return (uint32_t)(int32_t)(int8_t)(uint8_t)fr_ldob(x, address);
}

void fr_st(fr_ctx *x, uint32_t address, uint32_t value)
{
    fr_fail(x, vf2_model2a_write_u32(x->m, address, value));
}

void fr_stob(fr_ctx *x, uint32_t address, uint32_t value)
{
    const uint8_t byte = (uint8_t)value;

    fr_fail(x, vf2_model2a_write(x->m, address, &byte, 1u));
}

void fr_stos(fr_ctx *x, uint32_t address, uint32_t value)
{
    const uint8_t bytes[2] = {(uint8_t)value, (uint8_t)(value >> 8u)};

    fr_fail(x, vf2_model2a_write(x->m, address, bytes, 2u));
}

void fr_fifo(fr_ctx *x, uint32_t value)
{
    fr_st(x, FR_G(x, 11) + FR_G(x, 12), value);
}

uint32_t fr_fifo_read(fr_ctx *x)
{
    return fr_ld(x, FR_G(x, 11) + FR_G(x, 12));
}

uint32_t fr_fifo_read_short(fr_ctx *x)
{
    return fr_ldis(x, FR_G(x, 11) + FR_G(x, 12));
}

void fr_port(fr_ctx *x, uint32_t value)
{
    fr_st(x, FR_G(x, 10) + FR_G(x, 12), value);
}

void fr_cc(fr_ctx *x, vf2_i960_compare_result result)
{
    uint32_t bits = 0u;

    if (result == VF2_I960_COMPARE_LESS) {
        bits = 4u;
    } else if (result == VF2_I960_COMPARE_EQUAL) {
        bits = 2u;
    } else if (result == VF2_I960_COMPARE_GREATER) {
        bits = 1u;
    }
    x->cpu->compare_result = result;
    x->cpu->arithmetic_control =
        (x->cpu->arithmetic_control & ~UINT32_C(7)) | bits;
}

void fr_cmpo(fr_ctx *x, uint32_t src1, uint32_t src2)
{
    fr_cc(x, src1 < src2 ? VF2_I960_COMPARE_LESS
             : src1 > src2 ? VF2_I960_COMPARE_GREATER
                           : VF2_I960_COMPARE_EQUAL);
}

void fr_cmpi(fr_ctx *x, uint32_t src1, uint32_t src2)
{
    const int32_t a = (int32_t)src1;
    const int32_t b = (int32_t)src2;

    fr_cc(x, a < b ? VF2_I960_COMPARE_LESS
             : a > b ? VF2_I960_COMPARE_GREATER
                     : VF2_I960_COMPARE_EQUAL);
}

void fr_cmpr(fr_ctx *x, uint32_t src1, uint32_t src2)
{
    const float a = fr_f(src1);
    const float b = fr_f(src2);

    fr_cc(x, a < b ? VF2_I960_COMPARE_LESS
             : a > b ? VF2_I960_COMPARE_GREATER
                     : VF2_I960_COMPARE_EQUAL);
}

int fr_bit(fr_ctx *x, uint32_t bit, uint32_t value)
{
    const int set = (value & (UINT32_C(1) << (bit & 31u))) != 0u;

    fr_cc(x, set ? VF2_I960_COMPARE_EQUAL : VF2_I960_COMPARE_NONE);
    return set;
}

float fr_f(uint32_t bits)
{
    float value = 0.0f;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

uint32_t fr_b(float value)
{
    uint32_t bits = 0u;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

uint32_t fr_addr(uint32_t src1, uint32_t src2)
{
    return fr_b(fr_f(src2) + fr_f(src1));
}

uint32_t fr_subr(uint32_t src1, uint32_t src2)
{
    return fr_b(fr_f(src2) - fr_f(src1));
}

uint32_t fr_mulr(uint32_t src1, uint32_t src2)
{
    return fr_b(fr_f(src2) * fr_f(src1));
}

uint32_t fr_divr(uint32_t src1, uint32_t src2)
{
    return fr_b(fr_f(src2) / fr_f(src1));
}

uint32_t fr_cvtir(uint32_t value)
{
    return fr_b((float)(int32_t)value);
}

static uint32_t fr_round(fr_ctx *x, uint32_t bits, int truncate)
{
    const float value = fr_f(bits);
    double rounded = 0.0;

    if (!isfinite(value)) {
        fr_fail(x, VF2_ERROR_UNSUPPORTED);
        return 0u;
    }
    if (truncate) {
        rounded = trunc((double)value);
    } else {
        switch ((x->cpu->arithmetic_control >> 30u) & 3u) {
        case 0u: {
            const double lower = floor((double)value);
            const double fraction = (double)value - lower;
            if (fraction < 0.5) {
                rounded = lower;
            } else if (fraction > 0.5) {
                rounded = lower + 1.0;
            } else {
                rounded = fmod(fabs(lower), 2.0) == 0.0 ? lower : lower + 1.0;
            }
            break;
        }
        case 1u:
            rounded = floor((double)value);
            break;
        case 2u:
            rounded = ceil((double)value);
            break;
        default:
            rounded = trunc((double)value);
            break;
        }
    }
    if (rounded < -2147483648.0 || rounded > 2147483647.0) {
        fr_fail(x, VF2_ERROR_UNSUPPORTED);
        return 0u;
    }
    return (uint32_t)(int32_t)rounded;
}

uint32_t fr_cvtri(fr_ctx *x, uint32_t value)
{
    return fr_round(x, value, 0);
}

uint32_t fr_cvtzri(fr_ctx *x, uint32_t value)
{
    return fr_round(x, value, 1);
}

void fr_call(fr_ctx *x, uint32_t target, fr_body body)
{
    if (x->status != VF2_OK) {
        return;
    }
    fr_n(x, 1u);
    fr_fail(x, vf2_i960_cpu_enter_procedure(x->cpu, target, x->cpu->ip));
    if (x->status != VF2_OK) {
        return;
    }
    body(x);
    if (x->status != VF2_OK) {
        return;
    }
    fr_n(x, 1u);
    fr_fail(x, vf2_i960_cpu_return_procedure(x->cpu, x->m));
}

vf2_status fr_run_entered(vf2_model2a *m, vf2_i960_cpu *cpu, fr_body body)
{
    fr_ctx x;

    x.m = m;
    x.cpu = cpu;
    x.status = VF2_OK;
    body(&x);
    if (x.status != VF2_OK) {
        return x.status;
    }
    fr_n(&x, 1u);
    return vf2_i960_cpu_return_procedure(cpu, m);
}

/* 0x7b18 set_mmode: matrix mode word g0 to the display port. */
void fr_set_mmode_7b18(fr_ctx *x)
{
    fr_st(x, FR_G(x, 10) + 0x70u, 0u);
    fr_port(x, FR_G(x, 0));
    fr_n(x, 3u);
}

/* 0x7c60 set_obj: queue display object g0 through the coprocessor, unless
 * the polygon total at 0x50101c already exceeds the budget at 0x501018.
 * The object's 16-byte record at 0x20e0004 + g0 * 16 goes to the display
 * port with its last word set to -1; its polygon count (low half of that
 * word) is added to the total, and to 0x5010d0 when g1 is nonzero, in
 * which case the second word also advances by four per count of the
 * record's high half. g0 is left pointing at the record. */
void fr_set_obj_7c60(fr_ctx *x)
{
    const uint32_t budget = fr_ld(x, UINT32_C(0x00501018));
    const uint32_t used = fr_ld(x, UINT32_C(0x0050101c));
    uint32_t base = 0u;

    fr_cmpo(x, used, budget);
    fr_n(x, 3u);
    if (used > budget) {
        return;
    }
    fr_st(x, FR_G(x, 10) + 0xb0u, 0u);
    fr_fifo(x, UINT32_C(0x1a003434));
    base = fr_ld(x, FR_G(x, 10) + 0x2008u);
    fr_st(x, FR_G(x, 10) + 0x1008u, base + 0x30u);
    fr_fifo(x, base);
    (void)fr_fifo_read(x);
    fr_n(x, 9u);
    fr_set_obj_tail_7ca4(x);
}

/* 0x7ca4, the second half of set_obj, which set_obj_fifo (0x7dc4) also
 * jumps to once its own matrix has gone to the display port. */
void fr_set_obj_tail_7ca4(fr_ctx *x)
{
    uint32_t object[4];
    uint32_t count = 0u;
    uint32_t value = 0u;
    unsigned index = 0u;

    value = fr_ld(x, UINT32_C(0x00501010));
    fr_st(x, UINT32_C(0x00501010), value + 1u);
    FR_G(x, 0) = UINT32_C(0x020e0004) + FR_G(x, 0) * 16u;
    for (index = 0u; index < 4u; ++index) {
        object[index] = fr_ld(x, FR_G(x, 0) + index * 4u);
    }
    count = object[3] & UINT32_C(0xffff);
    fr_cmpo(x, 0u, FR_G(x, 1));
    fr_n(x, 9u);
    if (FR_G(x, 1) != 0u) {
        object[1] += (object[3] >> 16u) * 4u;
        value = fr_ld(x, UINT32_C(0x005010d0));
        fr_st(x, UINT32_C(0x005010d0), value + count);
        fr_n(x, 4u);
    }
    value = fr_ld(x, UINT32_C(0x0050101c));
    fr_st(x, UINT32_C(0x0050101c), value + count);
    object[3] = UINT32_MAX;
    fr_st(x, FR_G(x, 10) + 0x10u, object[0]);
    for (index = 0u; index < 4u; ++index) {
        fr_st(x, FR_G(x, 10) + FR_G(x, 12) + index * 4u, object[index]);
    }
    fr_n(x, 6u);
}

/* 0x7f24 set_window: six packed screen-window words from the halfword
 * pairs at g0 to the display port; g0 ends past them. */
void fr_set_window_7f24(fr_ctx *x)
{
    const uint32_t offset = fr_ld(x, UINT32_C(0x005013f0));
    unsigned index = 0u;

    fr_st(x, FR_G(x, 10) + 0x30u, FR_G(x, 12));
    fr_n(x, 4u);
    for (index = 0u; index < 6u; ++index) {
        const uint32_t low = fr_ldis(x, FR_G(x, 0));
        const uint32_t high = fr_ldis(x, FR_G(x, 0) + 2u);
        fr_port(x, (high << 16u) + (UINT32_C(0x17f) - low) + offset);
        FR_G(x, 0) += 4u;
        fr_cmpo(x, 1u, 6u - index);
        fr_n(x, 10u);
    }
}

/* 0x21550: unit zoom, no shake offset. */
void fr_sub_21550(fr_ctx *x)
{
    fr_st(x, FR_G(x, 13) + 0x13cu, UINT32_C(0x3f800000));
    fr_st(x, FR_G(x, 13) + 0x140u, 0u);
    fr_n(x, 5u);
}

/* 0x21220: empty. */
void fr_sub_21220(fr_ctx *x)
{
    (void)x;
}
