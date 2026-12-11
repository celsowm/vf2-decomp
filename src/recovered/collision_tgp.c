#include "vf2/recovered/collision_tgp.h"
#include <float.h>
#include <math.h>
#include <string.h>

_Static_assert(sizeof(float) == sizeof(uint32_t) && FLT_RADIX == 2 &&
               FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128, "binary32 required");

/* Measured fighter records and the coprocessor FIFO word used by every
 * collision recovery (VF2_COPRO_PORT_BASE + 0x4000). */
#define FIGHTER_A 0x510980u
#define FIGHTER_B 0x512980u
#define TGP_FIFO 0x884000u

/* TGP packet headers, (op << 23) | (op << 8) | op, see docs/TGP_COMMANDS.md. */
#define TGP_SQR 0x0d001a1au
#define TGP_SINX 0x12002424u
#define TGP_COSX 0x12802525u

/* Immediates loaded with lda: 60.0f, 0.6f, 2.0f. */
#define F_SIXTY 0x42700000u
#define F_SCALE 0x3f19999au
#define F_TWO 0x40000000u

static float from_bits(uint32_t bits)
{
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static uint32_t to_bits(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/* One FIFO round trip: header, arguments, then one reply word. */
static vf2_status tgp_call(vf2_model2a *m, uint32_t header, const uint32_t *args,
                           unsigned count, uint32_t *reply)
{
    unsigned i;
    vf2_status status = vf2_model2a_write_u32(m, TGP_FIFO, header);
    for (i = 0u; status == VF2_OK && i < count; ++i)
        status = vf2_model2a_write_u32(m, TGP_FIFO, args[i]);
    if (status == VF2_OK) status = vf2_model2a_read_u32(m, TGP_FIFO, reply);
    return status;
}

vf2_status vf2_collision_tgp(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    uint32_t *g;
    uint32_t defender, attacker, pos_bits, r4, r5, r6, r12, args[2];
    float acc;
    vf2_status status;

    if (m == NULL || cpu == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    g = &cpu->registers[VF2_I960_G0_REGISTER];
    attacker = g[7];
    defender = g[8];
    if (cpu->ip != 0x22fbcu || cpu->local_frame_depth == 0u ||
        cpu->local_frame_depth > VF2_I960_MAX_LOCAL_FRAMES ||
        (cpu->registers[0] & 7u) != 0u ||
        !((attacker == FIGHTER_A && defender == FIGHTER_B) ||
          (attacker == FIGHTER_B && defender == FIGHTER_A)) ||
        g[11] + g[12] != TGP_FIFO)
        return VF2_ERROR_UNSUPPORTED;

    /* ld 0x5d8(g8), r4 ; r4 = ((r4 - 60) * 0.6 + 60) ; r4 = r9 / r4 ; r4 *= 2.
     * Binary32 throughout; a non-finite step is left to the original before
     * anything is written, since its fault behaviour is unmeasured. */
    status = vf2_model2a_read_u32(m, defender + 0x5d8u, &pos_bits);
    if (status != VF2_OK) return status;
    acc = from_bits(pos_bits);
    if (!isfinite(acc)) return VF2_ERROR_UNSUPPORTED;
    acc = acc - from_bits(F_SIXTY);
    if (!isfinite(acc)) return VF2_ERROR_UNSUPPORTED;
    acc = acc * from_bits(F_SCALE);
    if (!isfinite(acc)) return VF2_ERROR_UNSUPPORTED;
    acc = acc + from_bits(F_SIXTY);
    if (!isfinite(acc) || !isfinite(from_bits(cpu->registers[9])) || acc == 0.0f)
        return VF2_ERROR_UNSUPPORTED;
    acc = from_bits(cpu->registers[9]) / acc;
    if (!isfinite(acc)) return VF2_ERROR_UNSUPPORTED;
    acc = acc * from_bits(F_TWO);
    if (!isfinite(acc)) return VF2_ERROR_UNSUPPORTED;
    r4 = to_bits(acc);

    /* r4 = Fn_sqr(r4) */
    status = tgp_call(m, TGP_SQR, &r4, 1u, &r4);
    if (status != VF2_OK) return status;
    /* r5 = Fn_sinx(r6, r4) ; st r5, 0x5e4(g8) */
    args[0] = cpu->registers[6]; args[1] = r4;
    status = tgp_call(m, TGP_SINX, args, 2u, &r5);
    if (status == VF2_OK) status = vf2_model2a_write_u32(m, defender + 0x5e4u, r5);
    if (status != VF2_OK) return status;
    /* r4 = Fn_cosx(r6, r4) */
    status = tgp_call(m, TGP_COSX, args, 2u, &r4);
    if (status != VF2_OK) return status;
    /* subi r10, 0, r12 ; r5 = Fn_sinx(r12, r4) ; r6 = Fn_cosx(r12, r4) */
    r12 = 0u - cpu->registers[10];
    args[0] = r12; args[1] = r4;
    status = tgp_call(m, TGP_SINX, args, 2u, &r5);
    if (status == VF2_OK) status = tgp_call(m, TGP_COSX, args, 2u, &r6);
    /* st r5, 0x5e0(g8) ; st r6, 0x5e8(g8) */
    if (status == VF2_OK) status = vf2_model2a_write_u32(m, defender + 0x5e0u, r5);
    if (status == VF2_OK) status = vf2_model2a_write_u32(m, defender + 0x5e8u, r6);
    if (status != VF2_OK) return status;

    cpu->registers[3] = F_SIXTY;
    cpu->registers[4] = r4;
    cpu->registers[5] = r5;
    cpu->registers[6] = r6;
    cpu->registers[12] = r12;
    cpu->registers[13] = F_TWO;
    cpu->registers[15] = TGP_COSX;
    cpu->ip = 0x23070u;
    cpu->executed_instructions += 37u;
    return VF2_OK;
}
