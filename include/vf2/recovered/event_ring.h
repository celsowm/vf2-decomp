#ifndef VF2_RECOVERED_EVENT_RING_H
#define VF2_RECOVERED_EVENT_RING_H

#include "vf2/i960/executor.h"

/* Recovered 0x2b194: BAL-linked event enqueue; no architectural RET.
 * Only the observed game-display registry and valid ring indices are admitted.
 * Admitted by the native dispatcher under the same guards. */
vf2_status vf2_event_ring_enqueue_2b194(vf2_model2a *machine,
                                      vf2_i960_cpu *cpu);

#endif
