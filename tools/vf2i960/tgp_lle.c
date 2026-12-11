/* Instruction-level MB86234 (TGP) reference device; see tgp_lle.h.
 *
 * Ported to C from MAME's mb86233 core and model2 copro wiring
 * (license: BSD-3-Clause, copyright-holders: Olivier Galibert and the MAME
 * team). Only the floating point mode is modelled, as in MAME: the Sega
 * programs switch to it first and stay there. Interrupts are not modelled. */

#include "tgp_lle.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define F_ZRC UINT32_C(0x00000001)
#define F_ZRD UINT32_C(0x00000002)
#define F_SGD UINT32_C(0x00000008)
#define F_CPD UINT32_C(0x00000020)
#define F_OVD UINT32_C(0x00000080)
#define F_DVZD UINT32_C(0x00000800)
#define F_ZX0 UINT32_C(0x08000000)
#define F_ZX1 UINT32_C(0x10000000)
#define F_ZX2 UINT32_C(0x20000000)
#define F_ZC0 UINT32_C(0x40000000)
#define F_ZC1 UINT32_C(0x80000000)

#define ALU_MASK (F_ZRD | F_SGD | F_CPD | F_OVD | F_DVZD)
#define TGP_RUN_BUDGET 50000000ull

static float u2f(uint32_t v) { float f; memcpy(&f, &v, sizeof(f)); return f; }
static uint32_t f2u(float f) { uint32_t v; memcpy(&v, &f, sizeof(v)); return v; }

static uint32_t sext(uint32_t v, unsigned bits)
{
    const uint32_t m = UINT32_C(1) << (bits - 1u);
    v &= (UINT32_C(1) << bits) - 1u;
    return (v ^ m) - m;
}

/* Float to s32 the way x86 converts: NaN or out of range gives INT_MIN. */
static uint32_t f_to_s32(float f)
{
    if (!(f >= -2147483648.0f && f < 2147483648.0f)) return 0x80000000u;
    return (uint32_t)(int32_t)f;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint32_t set_exp(uint32_t val, uint32_t e)
{ return (val & 0x807fffffu) | ((e & 0xffu) << 23); }
static uint32_t set_mant(uint32_t val, uint32_t mant)
{ return (val & 0x7f800000u) | ((mant & 0x00800000u) << 8) | (mant & 0x007fffffu); }
static uint32_t get_exp(uint32_t val) { return (val >> 23) & 0xffu; }
static uint32_t get_mant(uint32_t val)
{ return (val & 0x80000000u) ? (val | 0x7f800000u) : (val & 0x807fffffu); }

static uint32_t table(const vf2_tgp_lle *t, uint32_t index)
{
    const size_t off = (size_t)index * 4u;
    if (t->tables == NULL || off + 4u > t->tables_size) return 0u;
    return le32(t->tables + off);
}

static void dev_reset(vf2_tgp_lle *t)
{
    t->pc = t->ppc = 0u;
    t->st = F_ZRC | F_ZRD | F_ZX0 | F_ZX1 | F_ZX2 | F_ZC0 | F_ZC1;
    t->sp = 0u;
    t->a = t->b = t->d = t->p = 0u;
    t->r = t->rpc = t->c0 = t->c1 = 1u;
    t->b0 = t->b1 = t->x0 = t->x1 = t->i0 = t->i1 = 0u;
    t->sft = t->vsm = 0u;
    t->vsmr = 7u;
    t->mask = 0u;
    t->m = 1u;
    t->alu_stmask = t->alu_stset = t->alu_r1 = t->alu_r2 = 0u;
    memset(t->pcs, 0, sizeof(t->pcs));
    t->stall = 0u;
}

void vf2_tgp_lle_init(vf2_tgp_lle *t, const uint8_t *tables, size_t tables_size)
{
    FILE *trace = t->trace;
    vf2_model2a *machine = t->machine;
    memset(t, 0, sizeof(*t));
    t->tables = tables;
    t->tables_size = tables_size;
    t->trace = trace;
    t->machine = machine;
    dev_reset(t);
    t->halted = 1u;
}

/* ---- FIFOs ---- */

static int fifo_push(uint32_t *q, uint32_t *head, uint32_t *count, uint32_t v)
{
    if (*count >= VF2_TGP_LLE_FIFO_CAPACITY) return 0;
    q[(*head + *count) % VF2_TGP_LLE_FIFO_CAPACITY] = v;
    ++*count;
    return 1;
}

static uint32_t fifo_pop(uint32_t *q, uint32_t *head, uint32_t *count)
{
    const uint32_t v = q[*head];
    *head = (*head + 1u) % VF2_TGP_LLE_FIFO_CAPACITY;
    --*count;
    return v;
}

/* ---- External (io) space: table ports and the buffer RAM bank ---- */

static uint32_t atan_read(const vf2_tgp_lle *t)
{
    const uint8_t ie = (uint8_t)(0x88u - (t->atan_base[3] >> 23));
    const int s0 = (t->atan_base[0] & 0x80000000u) != 0u;
    const int s1 = (t->atan_base[1] & 0x80000000u) != 0u;
    const int s2 = (t->atan_base[0] & 0x7fffffffu) <= (t->atan_base[1] & 0x7fffffffu);
    const uint32_t im = t->atan_base[3] & 0x7fffffu;
    uint32_t index = ie <= 0x17u ? (im | 0x800000u) >> ie : 0u;
    uint32_t result;
    if (index == 0x4000u) index = 0x3fffu;
    result = table(t, index | 0x4000u);
    if (s0 ^ s1 ^ s2) result >>= 16;
    if (s2) result += 0x4000u;
    if ((s0 && !s2) || (s1 && s2)) result += 0x8000u;
    return result & 0xffffu;
}

static uint32_t io_read(vf2_tgp_lle *t, uint32_t ea)
{
    ea &= 0xffffu;
    if ((t->bank_reg & 0xc00000u) != 0u) {
        uint32_t adr = (t->bank_reg & 0xff0000u) | ea;
        if (adr & 0x800000u) return 0u; /* copro_data is empty on VF2 */
        if ((adr & 0x400000u) && t->machine != NULL &&
            t->machine->buffer_ram != NULL) {
            const size_t off = (size_t)(adr & 0x7fffu) * 4u;
            if (off + 4u <= t->machine->buffer_ram_size)
                return le32(t->machine->buffer_ram + off);
        }
        return 0u;
    }
    if (ea >= 0x20u && ea <= 0x23u) {
        const uint32_t ang = t->sincos_base + (ea - 0x20u) * 0x4000u;
        uint32_t index = ang & 0x3fffu;
        uint32_t result;
        if (ang & 0x4000u) {
            const int v = 0x4000 - (int)index;
            index = (uint32_t)(v < 0x3fff ? v : 0x3fff);
        }
        result = table(t, index);
        if (ang & 0x8000u) result ^= 0x80000000u;
        return result;
    }
    if (ea >= 0x24u && ea <= 0x27u) return atan_read(t);
    if (ea >= 0x28u && ea <= 0x29u) {
        const uint32_t off = ea - 0x28u;
        const uint32_t index = ((t->inv_base >> 9) & 0x3ffeu) | (off & 1u);
        uint32_t result = table(t, index | 0x8000u);
        const uint8_t bexp = (uint8_t)((t->inv_base >> 23) & 0xffu);
        const uint8_t e = (uint8_t)((result >> 23) + (0x7fu - bexp));
        result = (result & 0x007fffffu) | ((uint32_t)e << 23);
        if ((t->inv_base & 0x80000000u) && off) result |= 0x80000000u;
        return result;
    }
    if (ea >= 0x2au && ea <= 0x2bu) {
        const uint32_t off = ea - 0x2au;
        const uint32_t index =
            0x2000u ^ (((t->isqrt_base >> 10) & 0x3ffeu) | (off & 1u));
        uint32_t result = table(t, index | 0xc000u);
        const uint8_t bexp = (uint8_t)((t->isqrt_base >> 24) & 0x7fu);
        const uint8_t e = (uint8_t)((result >> 23) + (0x3fu - bexp));
        result = (result & 0x807fffffu) | ((uint32_t)e << 23);
        if (!(off & 1u)) result &= 0x7fffffffu;
        return result;
    }
    return 0u;
}

static void io_write(vf2_tgp_lle *t, uint32_t ea, uint32_t v)
{
    ea &= 0xffffu;
    if ((t->bank_reg & 0xc00000u) != 0u) {
        const uint32_t adr = (t->bank_reg & 0xff0000u) | ea;
        if ((adr & 0x400000u) && !(adr & 0x800000u) && t->machine != NULL &&
            t->machine->buffer_ram != NULL) {
            const size_t off = (size_t)(adr & 0x7fffu) * 4u;
            if (off + 4u <= t->machine->buffer_ram_size) {
                uint8_t *p = t->machine->buffer_ram + off;
                p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
                p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
            }
        }
        return;
    }
    if (ea >= 0x20u && ea <= 0x23u) { t->sincos_base = v; return; }
    if (ea >= 0x24u && ea <= 0x27u) {
        t->atan_base[ea - 0x24u] = v;
        t->gpio0 = (uint8_t)((t->atan_base[0] & 0x7fffffffu) <=
                             (t->atan_base[1] & 0x7fffffffu));
        return;
    }
    if (ea >= 0x28u && ea <= 0x29u) { t->inv_base = v; return; }
    if (ea >= 0x2au && ea <= 0x2bu) { t->isqrt_base = v; return; }
}

/* ---- Internal data RAM: 0x000-0x0ff and 0x200-0x3ff ---- */

static uint32_t data_read(const vf2_tgp_lle *t, uint32_t ea)
{
    ea &= 0xffffu;
    if (ea < 0x100u || (ea >= 0x200u && ea < 0x400u)) return t->data[ea];
    return 0u;
}

static void data_write(vf2_tgp_lle *t, uint32_t ea, uint32_t v)
{
    ea &= 0xffffu;
    if (ea < 0x100u || (ea >= 0x200u && ea < 0x400u)) t->data[ea] = v;
}

static uint32_t program_read(const vf2_tgp_lle *t, uint32_t ea)
{
    ea &= 0xffffu;
    return ea < VF2_TGP_LLE_PROGRAM_WORDS ? t->program[ea] : 0u;
}

/* ---- Register file: 1 = input FIFO, 2 = output FIFO, 3 = bank ---- */

static uint32_t rf_read(vf2_tgp_lle *t, uint32_t r)
{
    if ((r & 0xfu) == 1u) {
        if (t->in_count == 0u) { t->stall = 1u; return 0u; }
        return fifo_pop(t->fifo_in, &t->in_head, &t->in_count);
    }
    return 0u;
}

static void rf_write(vf2_tgp_lle *t, uint32_t r, uint32_t v)
{
    switch (r & 0xfu) {
    case 2u:
        if (!fifo_push(t->fifo_out, &t->out_head, &t->out_count, v)) {
            snprintf(t->stop_reason, sizeof(t->stop_reason),
                     "output FIFO overflow (pc 0x%03x)", (unsigned)t->ppc);
        }
        ++t->words_out;
        if (t->trace != NULL) fprintf(t->trace, "  tgp> %08x\n", (unsigned)v);
        break;
    case 3u: t->bank_reg = v; break;
    default: break;
    }
}

static void note_unimplemented(vf2_tgp_lle *t)
{
    if (t->unimplemented++ == 0u) t->first_unimplemented_pc = t->ppc;
}

static uint32_t read_reg(vf2_tgp_lle *t, uint32_t r)
{
    r &= 0x3fu;
    if (r >= 0x20u && r < 0x30u) return rf_read(t, r & 0x1fu);
    switch (r) {
    case 0x00: return t->b0;
    case 0x01: return t->b1;
    case 0x02: return t->x0;
    case 0x03: return t->x1;
    case 0x0c: return t->c0;
    case 0x0d: return t->c1;
    case 0x10: return t->a;
    case 0x11: return get_exp(t->a);
    case 0x12: return get_mant(t->a);
    case 0x13: return t->b;
    case 0x14: return get_exp(t->b);
    case 0x15: return get_mant(t->b);
    case 0x19: return t->d;
    case 0x1a: return get_exp(t->d);
    case 0x1b: return get_mant(t->d);
    case 0x1c: return t->p;
    case 0x1d: return get_exp(t->p);
    case 0x1e: return get_mant(t->p);
    case 0x1f: return t->sft;
    case 0x34: return t->rpc;
    default: note_unimplemented(t); return 0u;
    }
}

static void write_reg(vf2_tgp_lle *t, uint32_t r, uint32_t v)
{
    r &= 0x3fu;
    if (r >= 0x20u && r < 0x30u) { rf_write(t, r & 0x1fu, v); return; }
    switch (r) {
    case 0x00: t->b0 = (uint16_t)v; break;
    case 0x01: t->b1 = (uint16_t)v; break;
    case 0x02: t->x0 = (uint16_t)v; break;
    case 0x03: t->x1 = (uint16_t)v; break;
    case 0x05: t->i0 = (uint16_t)v; break;
    case 0x06: t->i1 = (uint16_t)v; break;
    case 0x08: t->sp = (uint16_t)v; break;
    case 0x0a: t->vsm = (uint8_t)(v & 7u); t->vsmr = (uint16_t)((8u << t->vsm) - 1u); break;
    case 0x0c:
        t->c0 = (uint8_t)v;
        if (t->c0 == 1u) t->st |= F_ZC0; else t->st &= ~F_ZC0;
        break;
    case 0x0d:
        t->c1 = (uint8_t)v;
        if (t->c1 == 1u) t->st |= F_ZC1; else t->st &= ~F_ZC1;
        break;
    case 0x0f: break;
    case 0x10: t->a = v; break;
    case 0x11: t->a = set_exp(t->a, v); break;
    case 0x12: t->a = set_mant(t->a, v); break;
    case 0x13: t->b = v; break;
    case 0x14: t->b = set_exp(t->b, v); break;
    case 0x15: t->b = set_mant(t->b, v); break;
    case 0x19: t->d = v; break;
    case 0x1a: t->d = set_exp(t->d, v); break;
    case 0x1b: t->d = set_mant(t->d, v); break;
    case 0x1c: t->p = v; break;
    case 0x1d: t->p = set_exp(t->p, v); break;
    case 0x1e: t->p = set_mant(t->p, v); break;
    case 0x1f: t->sft = (uint8_t)v; break;
    case 0x34: t->rpc = (uint8_t)v; break;
    case 0x3c: t->mask = (uint16_t)v; break;
    default: note_unimplemented(t); break;
    }
}

/* ---- ALU ---- */

static void sz_int(vf2_tgp_lle *t, uint32_t v)
{ t->alu_stset = v ? ((v & 0x80000000u) ? F_SGD : 0u) : F_ZRD; }
static void sz_fp(vf2_tgp_lle *t, uint32_t v)
{ t->alu_stset = (v & 0x7fffffffu) ? ((v & 0x80000000u) ? F_SGD : 0u) : F_ZRD; }

static void alu_pre(vf2_tgp_lle *t, uint32_t alu)
{
    switch (alu) {
    case 0x00: break;
    case 0x01: t->alu_stmask = ALU_MASK; t->alu_r1 = t->d & t->a; sz_int(t, t->alu_r1); break;
    case 0x02: t->alu_stmask = ALU_MASK; t->alu_r1 = t->d | t->a; sz_int(t, t->alu_r1); break;
    case 0x03: t->alu_stmask = ALU_MASK; t->alu_r1 = t->d ^ t->a; sz_int(t, t->alu_r1); break;
    case 0x04: t->alu_stmask = ALU_MASK; t->alu_r1 = ~t->d; sz_int(t, t->alu_r1); break;
    case 0x05: t->alu_stmask = ALU_MASK; sz_fp(t, f2u(u2f(t->d) - u2f(t->a))); break;
    case 0x06: t->alu_stmask = ALU_MASK; t->alu_r1 = f2u(u2f(t->d) + u2f(t->a)); sz_fp(t, t->alu_r1); break;
    case 0x07: t->alu_stmask = ALU_MASK; t->alu_r1 = f2u(u2f(t->d) - u2f(t->a)); sz_fp(t, t->alu_r1); break;
    case 0x08: t->alu_stmask = 0u; t->alu_r1 = f2u(u2f(t->a) * u2f(t->b)); t->alu_stset = 0u; break;
    case 0x09:
        t->alu_stmask = ALU_MASK;
        t->alu_r1 = f2u(u2f(t->d) + u2f(t->p));
        t->alu_r2 = f2u(u2f(t->a) * u2f(t->b));
        sz_fp(t, t->alu_r1);
        break;
    case 0x0a:
        t->alu_stmask = ALU_MASK;
        t->alu_r1 = f2u(u2f(t->d) - u2f(t->p));
        t->alu_r2 = f2u(u2f(t->a) * u2f(t->b));
        sz_fp(t, t->alu_r1);
        break;
    case 0x0b: t->alu_stmask = ALU_MASK; t->alu_r1 = t->d & 0x7fffffffu; sz_fp(t, t->alu_r1); break;
    case 0x0c: t->alu_stmask = ALU_MASK; t->alu_r1 = f2u(u2f(t->d) + u2f(t->p)); sz_fp(t, t->alu_r1); break;
    case 0x0d:
        t->alu_stmask = ALU_MASK;
        t->alu_r1 = t->p;
        t->alu_r2 = f2u(u2f(t->a) * u2f(t->b));
        sz_fp(t, t->alu_r1);
        break;
    case 0x0e: t->alu_stmask = ALU_MASK; t->alu_r1 = f2u((float)(int32_t)t->d); sz_int(t, t->alu_r1); break;
    case 0x0f: {
        const float f = u2f(t->d);
        t->alu_stmask = ALU_MASK;
        switch ((t->m >> 1) & 3u) {
        case 0: t->alu_r1 = f_to_s32(roundf(f)); break;
        case 1: t->alu_r1 = f_to_s32(ceilf(f)); break;
        case 2: t->alu_r1 = f_to_s32(floorf(f)); break;
        default: t->alu_r1 = f_to_s32(f); break;
        }
        sz_int(t, t->alu_r1);
        break;
    }
    case 0x10: t->alu_stmask = ALU_MASK; t->alu_r1 = f2u(u2f(t->d) / u2f(t->a)); sz_fp(t, t->alu_r1); break;
    case 0x11: t->alu_stmask = ALU_MASK; t->alu_r1 = t->d ? (t->d ^ 0x80000000u) : 0u; sz_fp(t, t->alu_r1); break;
    case 0x13: t->alu_stmask = ALU_MASK; t->alu_r1 = f2u(u2f(t->b) + u2f(t->a)); sz_fp(t, t->alu_r1); break;
    case 0x14: t->alu_stmask = ALU_MASK; t->alu_r1 = f2u(u2f(t->b) - u2f(t->a)); sz_fp(t, t->alu_r1); break;
    case 0x16: t->alu_stmask = ALU_MASK; t->alu_r1 = t->d >> t->sft; sz_int(t, t->alu_r1); break;
    case 0x17: t->alu_stmask = ALU_MASK; t->alu_r1 = t->d << t->sft; sz_int(t, t->alu_r1); break;
    case 0x18: t->alu_stmask = ALU_MASK; t->alu_r1 = (uint32_t)((int32_t)t->d >> t->sft); sz_int(t, t->alu_r1); break;
    case 0x19: t->alu_stmask = ALU_MASK; t->alu_r1 = (uint32_t)((uint32_t)t->d << t->sft); sz_int(t, t->alu_r1); break;
    case 0x1a: t->alu_stmask = ALU_MASK; t->alu_r1 = t->d + t->a; sz_int(t, t->alu_r1); break;
    case 0x1b: t->alu_stmask = ALU_MASK; t->alu_r1 = t->d - t->a; sz_int(t, t->alu_r1); break;
    default: note_unimplemented(t); break;
    }
}

static void alu_update_st(vf2_tgp_lle *t)
{ t->st = (t->st & ~t->alu_stmask) | t->alu_stset; }

static void alu_post_1(vf2_tgp_lle *t, uint32_t alu)
{
    switch (alu) {
    case 0x01: case 0x02: case 0x03: case 0x04:
    case 0x0e: case 0x0f: case 0x16: case 0x17:
    case 0x18: case 0x19: case 0x1a: case 0x1b:
        t->d = t->alu_r1;
        alu_update_st(t);
        break;
    default: break;
    }
}

static void alu_post_2(vf2_tgp_lle *t, uint32_t alu)
{
    switch (alu) {
    case 0x05: alu_update_st(t); break;
    case 0x06: case 0x07: case 0x0b: case 0x0c:
    case 0x10: case 0x11: case 0x13: case 0x14:
        t->d = t->alu_r1;
        alu_update_st(t);
        break;
    case 0x08: t->p = t->alu_r1; break;
    case 0x09: case 0x0a: case 0x0d:
        t->d = t->alu_r1;
        t->p = t->alu_r2;
        alu_update_st(t);
        break;
    default: break;
    }
}

/* ---- Addressing ---- */

static uint16_t ea_pre(const vf2_tgp_lle *t, uint32_t r, int unit)
{
    const uint16_t b = unit ? t->b1 : t->b0;
    const uint16_t x = unit ? t->x1 : t->x0;
    switch (r & 0x180u) {
    case 0x000: return (uint16_t)(r & 0x7fu);
    case 0x080: case 0x100: return (uint16_t)((r & 0x7fu) + b + x);
    default:
        switch (r & 0x60u) {
        case 0x00: return (uint16_t)(b + x);
        case 0x20: return x;
        case 0x40: return (uint16_t)(b + (x & t->vsmr));
        default: return (uint16_t)(x & t->vsmr);
        }
    }
}

static void ea_post(vf2_tgp_lle *t, uint32_t r, int unit)
{
    uint16_t *x = unit ? &t->x1 : &t->x0;
    if (!(r & 0x100u)) return;
    if (!(r & 0x080u)) *x = (uint16_t)(*x + (unit ? t->i1 : t->i0));
    else *x = (uint16_t)(*x + sext(r, 5));
}

static void write_mem_internal_1(vf2_tgp_lle *t, uint32_t r, uint32_t v, int bank)
{
    uint16_t ea = ea_pre(t, r, 1);
    if (bank) ea = (uint16_t)(ea + 0x200u);
    data_write(t, ea, v);
    ea_post(t, r, 1);
}

static void write_mem_io_1(vf2_tgp_lle *t, uint32_t r, uint32_t v)
{
    io_write(t, ea_pre(t, r, 1), v);
    ea_post(t, r, 1);
}

static void pcs_push(vf2_tgp_lle *t)
{
    t->pcs[3] = t->pcs[2]; t->pcs[2] = t->pcs[1]; t->pcs[1] = t->pcs[0];
    t->pcs[0] = t->pc;
}

static void pcs_pop(vf2_tgp_lle *t)
{
    t->pc = t->pcs[0];
    t->pcs[0] = t->pcs[1]; t->pcs[1] = t->pcs[2]; t->pcs[2] = t->pcs[3];
}

/* Executes one instruction. Returns 0, or 1 when it stalled on an empty
 * input FIFO (the instruction is retried later). */
static int step(vf2_tgp_lle *t)
{
    uint32_t opcode;
    t->ppc = t->pc;
    opcode = program_read(t, t->pc);
    t->pc = (uint16_t)(t->pc + 1u);

    switch ((opcode >> 26) & 0x3fu) {
    case 0x00: { /* lab */
        const uint32_t r1 = opcode & 0x1ffu, r2 = (opcode >> 9) & 0x1ffu;
        const uint32_t alu = (opcode >> 21) & 0x1fu, op = (opcode >> 18) & 7u;
        uint32_t v1, v2;
        alu_pre(t, alu);
        switch (op) {
        case 0: case 1:
            v1 = data_read(t, ea_pre(t, r1, 0));
            v2 = io_read(t, ea_pre(t, r2, 1));
            ea_post(t, r1, 0); ea_post(t, r2, 1);
            t->a = v1; t->b = v2;
            break;
        case 3:
            v1 = data_read(t, ea_pre(t, r1, 0));
            v2 = data_read(t, (uint16_t)(ea_pre(t, r2, 1) + 0x200u));
            ea_post(t, r1, 0); ea_post(t, r2, 1);
            t->a = v1; t->b = v2;
            break;
        case 4:
            v1 = data_read(t, (uint16_t)(ea_pre(t, r1, 0) + 0x200u));
            v2 = data_read(t, ea_pre(t, r2, 1));
            ea_post(t, r1, 0); ea_post(t, r2, 1);
            t->a = v1; t->b = v2;
            break;
        default: note_unimplemented(t); break;
        }
        alu_post_1(t, alu);
        alu_post_2(t, alu);
        break;
    }

    case 0x07: { /* ld / mov */
        const uint32_t r1 = opcode & 0x1ffu, r2 = (opcode >> 9) & 0x1ffu;
        const uint32_t alu = (opcode >> 21) & 0x1fu, op = (opcode >> 18) & 7u;
        uint32_t v;
        alu_pre(t, alu);
        switch (op) {
        case 0: case 1:
            v = data_read(t, ea_pre(t, r1, 0)); ea_post(t, r1, 0);
            alu_post_1(t, alu); write_mem_io_1(t, r2, v);
            break;
        case 2:
            v = io_read(t, ea_pre(t, r1, 0)); ea_post(t, r1, 0);
            alu_post_1(t, alu); write_mem_internal_1(t, r2, v, 0);
            break;
        case 3:
            v = data_read(t, ea_pre(t, r1, 0)); ea_post(t, r1, 0);
            alu_post_1(t, alu); write_mem_internal_1(t, r2, v, 1);
            break;
        case 4:
            v = data_read(t, (uint16_t)(ea_pre(t, r1, 0) + 0x200u)); ea_post(t, r1, 0);
            alu_post_1(t, alu); write_mem_internal_1(t, r2, v, 0);
            break;
        case 5:
            v = program_read(t, ea_pre(t, r1, 0)); ea_post(t, r1, 0);
            alu_post_1(t, alu); write_mem_internal_1(t, r2, v, 0);
            break;
        case 7:
            switch (r2 >> 6) {
            case 0:
                v = read_reg(t, r2); if (t->stall) goto do_stall;
                alu_post_1(t, alu); write_mem_internal_1(t, r1, v, 0);
                break;
            case 1:
                v = read_reg(t, r2); if (t->stall) goto do_stall;
                alu_post_1(t, alu); write_mem_io_1(t, r1, v);
                break;
            case 2:
                v = data_read(t, (uint16_t)(ea_pre(t, r1, 1) + 0x200u)); ea_post(t, r1, 1);
                alu_post_1(t, alu); write_reg(t, r2, v);
                break;
            case 3:
                v = data_read(t, ea_pre(t, r1, 1)); ea_post(t, r1, 1);
                alu_post_1(t, alu); write_reg(t, r2, v);
                break;
            case 4:
                v = io_read(t, ea_pre(t, r1, 1)); ea_post(t, r1, 1);
                alu_post_1(t, alu); write_reg(t, r2, v);
                break;
            case 5:
                v = program_read(t, ea_pre(t, r1, 0)); ea_post(t, r1, 0);
                alu_post_1(t, alu); write_reg(t, r2, v);
                break;
            case 6:
                v = read_reg(t, r1); if (t->stall) goto do_stall;
                alu_post_1(t, alu); write_reg(t, r2, v);
                break;
            default:
                alu_post_1(t, alu); note_unimplemented(t);
                break;
            }
            break;
        default:
            alu_post_1(t, alu); note_unimplemented(t);
            break;
        }
        alu_post_2(t, alu);
        break;
    }

    case 0x0d: /* stm/clm */
        if (((opcode >> 17) & 7u) == 5u) t->m = (uint16_t)opcode;
        else note_unimplemented(t);
        break;

    case 0x0e: /* lipl / lia / lib / lid */
        switch ((opcode >> 24) & 3u) {
        case 0: t->p = (t->p & 0xff000000u) | (opcode & 0xffffffu); break;
        case 1: t->a = sext(opcode, 24); break;
        case 2: t->b = sext(opcode, 24); break;
        default: t->d = sext(opcode, 24); break;
        }
        break;

    case 0x0f: { /* rep / clr0 / clr1 / set */
        const uint32_t alu = (opcode >> 20) & 0x1fu, sub2 = (opcode >> 17) & 7u;
        alu_pre(t, alu);
        switch (sub2) {
        case 0:
            if (opcode & 0x0004u) t->a = 0u;
            if (opcode & 0x0008u) t->b = 0u;
            if (opcode & 0x0010u) t->d = 0u;
            break;
        case 1: case 3: break;
        case 2: {
            const uint8_t r = (opcode & 0x8000u) ? (uint8_t)read_reg(t, opcode) : (uint8_t)opcode;
            if (t->stall) goto do_stall;
            t->r = r;
            return 0; /* rep_start: the repeat counter starts after this */
        }
        default: note_unimplemented(t); break;
        }
        alu_post_1(t, alu);
        break;
    }

    case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
    case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f:
        write_reg(t, opcode >> 24, sext(opcode, 24)); /* ldi */
        break;

    case 0x2f: case 0x3f: {
        const uint32_t cond = (opcode >> 20) & 0x1fu, subtype = (opcode >> 17) & 7u;
        const uint16_t data = (uint16_t)(opcode & 0xffffu);
        int pass = 0;
        switch (cond) {
        case 0x00: pass = (t->st & F_ZRD) != 0u; break;
        case 0x01: pass = !(t->st & F_SGD); break;
        case 0x02: pass = (t->st & (F_ZRD | F_SGD)) != 0u; break;
        case 0x0a: pass = t->gpio0 != 0u; break;
        case 0x0b: case 0x0c: case 0x12: pass = 0; break; /* gpio1-3 low */
        case 0x10: pass = !(t->st & F_ZC0); break;
        case 0x11: pass = !(t->st & F_ZC1); break;
        case 0x16: pass = 1; break;
        default: note_unimplemented(t); break;
        }
        if (opcode & 0x40000000u) pass = !pass;
        if (pass) {
            uint32_t v;
            switch (subtype) {
            case 0: t->pc = data; break;
            case 1:
                if (opcode & 0x4000u) {
                    v = read_reg(t, opcode); if (t->stall) goto do_stall;
                } else {
                    v = data_read(t, ea_pre(t, opcode, 0)); ea_post(t, opcode, 0);
                }
                t->pc = (uint16_t)v;
                break;
            case 2: pcs_push(t); t->pc = data; break;
            case 3:
                if (opcode & 0x4000u) {
                    v = read_reg(t, opcode); if (t->stall) goto do_stall;
                } else {
                    v = data_read(t, ea_pre(t, opcode, 0)); ea_post(t, opcode, 0);
                }
                pcs_push(t);
                t->pc = (uint16_t)v;
                break;
            case 5: pcs_pop(t); break;
            case 6:
                v = data_read(t, ea_pre(t, opcode, 0)); ea_post(t, opcode, 0);
                write_reg(t, opcode >> 9, v);
                break;
            default: note_unimplemented(t); break;
            }
        }
        if (subtype < 2u) {
            if (cond == 0x10u && t->c0 != 1u) {
                --t->c0;
                if (t->c0 == 1u) t->st |= F_ZC0;
            } else if (cond == 0x11u && t->c1 != 1u) {
                --t->c1;
                if (t->c1 == 1u) t->st |= F_ZC1;
            }
        }
        break;
    }

    default:
        note_unimplemented(t);
        break;
    }

    if (t->r != 1u) {
        t->pc = t->ppc;
        --t->r;
    }
    return 0;

do_stall:
    t->pc = t->ppc;
    t->stall = 0u;
    return 1;
}

static vf2_status stop(vf2_tgp_lle *t, const char *reason)
{
    if (t->stop_reason[0] == '\0')
        snprintf(t->stop_reason, sizeof(t->stop_reason), "%s", reason);
    return VF2_ERROR_INVALID_ARGUMENT;
}

/* Runs until the TGP waits on an empty input FIFO (or, with until_output,
 * until it has queued a reply). */
static vf2_status run(vf2_tgp_lle *t, int until_output)
{
    uint64_t budget = TGP_RUN_BUDGET;
    if (t->halted) return VF2_OK;
    while (budget-- > 0u) {
        if (until_output && t->out_count > 0u) return VF2_OK;
        ++t->instructions;
        if (step(t)) return VF2_OK; /* waiting for input */
        if (t->stop_reason[0] != '\0') return VF2_ERROR_INVALID_ARGUMENT;
    }
    return stop(t, "TGP runaway (no input wait within budget)");
}

/* ---- i960 side ---- */

static void sync_upload(vf2_tgp_lle *t)
{
    const int uploading = t->machine != NULL && t->machine->video_control != NULL &&
                          (t->machine->video_control[3] & 0x80u) != 0u;
    if (uploading && !t->uploading) {
        t->uploading = 1u;
        t->upload_count = 0u;
        t->halted = 1u;
    } else if (!uploading && t->uploading) {
        t->uploading = 0u;
        dev_reset(t);
        t->halted = 0u;
        ++t->boots;
    }
}

static vf2_status push_word(vf2_tgp_lle *t, uint32_t word)
{
    const uint32_t op = word & 0x7fu;
    if (t->uploading) {
        t->program[t->upload_count++ % VF2_TGP_LLE_PROGRAM_WORDS] = word;
        return VF2_OK;
    }
    if (word == ((op << 23) | (op << 8) | op)) ++t->header_calls[op];
    if (t->trace != NULL) fprintf(t->trace, "i960> %08x\n", (unsigned)word);
    if (!fifo_push(t->fifo_in, &t->in_head, &t->in_count, word))
        return stop(t, "input FIFO overflow");
    ++t->words_in;
    return run(t, 0);
}

static vf2_status pop_word(vf2_tgp_lle *t, uint32_t *word)
{
    if (t->out_count == 0u) {
        vf2_status status = run(t, 1);
        if (status != VF2_OK) return status;
    }
    if (t->out_count == 0u) {
        char reason[96];
        snprintf(reason, sizeof(reason),
                 "i960 read with no reply while TGP waits for input (pc 0x%03x)",
                 (unsigned)t->pc);
        return stop(t, reason);
    }
    *word = fifo_pop(t->fifo_out, &t->out_head, &t->out_count);
    return VF2_OK;
}

static vf2_status lle_read(void *context, uint32_t address, void *destination,
                           size_t size)
{
    vf2_tgp_lle *t = (vf2_tgp_lle *)context;
    uint8_t *out = (uint8_t *)destination;
    size_t i;
    if (address < 0x00884000u || (uint64_t)address + size > 0x00888000u)
        return VF2_ERROR_UNSUPPORTED;
    sync_upload(t);
    if (size < 4u) {
        /* ldis/ldib: one FIFO word, low bytes. */
        uint32_t w = 0u;
        vf2_status status = pop_word(t, &w);
        if (status != VF2_OK) return status;
        for (i = 0u; i < size; ++i) out[i] = (uint8_t)(w >> (8u * i));
        return VF2_OK;
    }
    if (size % 4u != 0u || size > 16u) return stop(t, "FIFO read size");
    for (i = 0u; i < size; i += 4u) {
        uint32_t w = 0u;
        vf2_status status = pop_word(t, &w);
        if (status != VF2_OK) return status;
        out[i] = (uint8_t)w; out[i + 1u] = (uint8_t)(w >> 8);
        out[i + 2u] = (uint8_t)(w >> 16); out[i + 3u] = (uint8_t)(w >> 24);
    }
    return VF2_OK;
}

static vf2_status lle_write(void *context, uint32_t address, const void *source,
                            size_t size)
{
    vf2_tgp_lle *t = (vf2_tgp_lle *)context;
    const uint8_t *in = (const uint8_t *)source;
    size_t i;
    if ((uint64_t)address + size > 0x00888000u) return VF2_ERROR_UNSUPPORTED;
    sync_upload(t);
    if (size % 4u != 0u || size == 0u || size > 16u) return stop(t, "FIFO write size");
    for (i = 0u; i < size; i += 4u) {
        uint32_t w = le32(in + i);
        vf2_status status;
        if (address < 0x00884000u) {
            /* Function port: the opcode comes from the address. */
            const uint32_t a = (((address + (uint32_t)i) - 0x00880000u) >> 4) & 0xffu;
            w = (w & 0x800fffffu) | (a << 23);
        }
        status = push_word(t, w);
        if (status != VF2_OK) return status;
    }
    return VF2_OK;
}

vf2_status vf2_tgp_lle_attach(vf2_tgp_lle *t, vf2_model2a *machine)
{
    t->machine = machine;
    return vf2_model2a_set_copro_callbacks(machine, lle_read, lle_write, t);
}

void vf2_tgp_lle_detach(vf2_model2a *machine)
{
    (void)vf2_model2a_set_copro_callbacks(machine, NULL, NULL, NULL);
}

static const char tgp_lle_magic[8] = {'V', 'F', '2', 'T', 'G', 'P', 'L', '1'};

vf2_status vf2_tgp_lle_write_file(const vf2_tgp_lle *t, const char *path)
{
    static vf2_tgp_lle copy;
    FILE *file;
    int ok;
    copy = *t;
    copy.tables = NULL;
    copy.tables_size = 0u;
    copy.machine = NULL;
    copy.trace = NULL;
    file = fopen(path, "wb");
    if (file == NULL) return VF2_ERROR_IO;
    ok = fwrite(tgp_lle_magic, 1u, sizeof(tgp_lle_magic), file) == sizeof(tgp_lle_magic) &&
         fwrite(&copy, sizeof(copy), 1u, file) == 1u;
    if (fclose(file) != 0) ok = 0;
    return ok ? VF2_OK : VF2_ERROR_IO;
}

vf2_status vf2_tgp_lle_read_file(vf2_tgp_lle *t, const char *path)
{
    static vf2_tgp_lle loaded;
    char magic[sizeof(tgp_lle_magic)];
    FILE *file = fopen(path, "rb");
    int ok;
    if (file == NULL) return VF2_ERROR_IO;
    ok = fread(magic, 1u, sizeof(magic), file) == sizeof(magic) &&
         memcmp(magic, tgp_lle_magic, sizeof(magic)) == 0 &&
         fread(&loaded, sizeof(loaded), 1u, file) == 1u;
    fclose(file);
    if (!ok) return VF2_ERROR_BAD_SIZE;
    loaded.tables = t->tables;
    loaded.tables_size = t->tables_size;
    loaded.machine = t->machine;
    loaded.trace = t->trace;
    *t = loaded;
    return VF2_OK;
}
