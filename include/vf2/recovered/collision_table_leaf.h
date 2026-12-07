#ifndef VF2_RECOVERED_COLLISION_TABLE_LEAF_H
#define VF2_RECOVERED_COLLISION_TABLE_LEAF_H
#include "vf2/i960/executor.h"
/* Guarded recovery of the collision table and command helpers. */
vf2_status vf2_collision_table_leaf(vf2_model2a *machine, vf2_i960_cpu *cpu);
vf2_status vf2_collision_adjust_command(vf2_model2a *machine, vf2_i960_cpu *cpu);
/* Guarded argument-five nested path; called by the table entry. */
vf2_status vf2_collision_argument5_nested(vf2_model2a *machine, vf2_i960_cpu *cpu);
/* Arguments zero through four, bit 26 clear; guarded fixed/variable tables. */
vf2_status vf2_collision_fixed_table(vf2_model2a *m, vf2_i960_cpu *cpu);
#endif
