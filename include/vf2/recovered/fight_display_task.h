#ifndef VF2_RECOVERED_FIGHT_DISPLAY_TASK_H
#define VF2_RECOVERED_FIGHT_DISPLAY_TASK_H

#include "vf2/i960/executor.h"

/* Recovered 0x2b1f8: the game-display task body once its setup bit (30)
 * is set. Runs the per-frame event and counter update at 0x2ab94 and the
 * mode handler chosen by byte 0x500048, then returns.
 *
 * Only the quiet path is admitted: no pending event bits in the task word,
 * no in-fight phase 8 or 9, and a mode handler that is one of the counter
 * stubs at 0x2db88..0x2db90. Anything else returns VF2_ERROR_UNSUPPORTED
 * before the first write, so the caller can fall back. */
vf2_status vf2_fight_display_task_2b1f8(vf2_model2a *machine,
                                        vf2_i960_cpu *cpu);

#endif
