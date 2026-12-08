#ifndef VF2_RECOVERED_STATE_LEAVES_H
#define VF2_RECOVERED_STATE_LEAVES_H

#include "vf2/i960/executor.h"

/* Ordinary RET and explicit continuation boundaries; only measured fighter bases are admitted. */
vf2_status vf2_state_leaf_execute(vf2_model2a *machine, vf2_i960_cpu *cpu);

#endif
