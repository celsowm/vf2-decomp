#ifndef VF2_RECOVERED_COLLISION_TABLE_LEAF_H
#define VF2_RECOVERED_COLLISION_TABLE_LEAF_H
#include "vf2/i960/executor.h"
/* Partial recovery: only the bit-26-set path at 0x230d4. */
vf2_status vf2_collision_table_leaf(vf2_model2a *machine, vf2_i960_cpu *cpu);
#endif
