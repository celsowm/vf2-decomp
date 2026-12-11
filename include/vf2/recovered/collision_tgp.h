#ifndef VF2_RECOVERED_COLLISION_TGP_H
#define VF2_RECOVERED_COLLISION_TGP_H
#include "vf2/i960/executor.h"
/* Collision continuation 0x22fbc -> 0x23070: scales the defender distance,
 * then asks the TGP for Fn_sqr, two Fn_sinx and two Fn_cosx results through
 * the FIFO at g11 + g12 and stores three of the replies in the defender
 * record. The TGP stays an external device: every packet word goes through
 * vf2_model2a_write_u32 and every reply through vf2_model2a_read_u32, so the
 * same coprocessor callbacks answer the recovered code and the original. */
vf2_status vf2_collision_tgp(vf2_model2a *m, vf2_i960_cpu *cpu);
#endif
