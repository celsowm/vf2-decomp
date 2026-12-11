#ifndef VF2_RECOVERED_COLLISION_BOUND_H
#define VF2_RECOVERED_COLLISION_BOUND_H
#include "vf2/i960/executor.h"
/* Read-only record-miss continuation 0x22f28 -> 0x22fbc: optional global
 * halfword/factor adjustment, then lower and upper bounds on r6. The caller
 * frame stays live. */
vf2_status vf2_collision_bound(vf2_model2a *m, vf2_i960_cpu *cpu);
#endif
