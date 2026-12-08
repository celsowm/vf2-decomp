#ifndef VF2_RECOVERED_COLLISION_SCALE_H
#define VF2_RECOVERED_COLLISION_SCALE_H
#include "vf2/i960/executor.h"
/* Read-only collision scaling continuations; retain the caller frame. */
vf2_status vf2_collision_scale(vf2_model2a *m, vf2_i960_cpu *cpu);
#endif
