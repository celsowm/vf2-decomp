#ifndef VF2_RECOVERED_COLLISION_RECORD_WALK_H
#define VF2_RECOVERED_COLLISION_RECORD_WALK_H
#include "vf2/i960/executor.h"
/* Bounded ROM record lookup, preserving full-width type comparison. */
vf2_status vf2_collision_record_walk(vf2_model2a *m, vf2_i960_cpu *cpu);
/* CALL + comparison; the enclosing procedure frame remains active. */
vf2_status vf2_collision_record_call(vf2_model2a *m, vf2_i960_cpu *cpu);
#endif
