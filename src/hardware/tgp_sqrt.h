#ifndef VF2_TGP_SQRT_INTERNAL_H
#define VF2_TGP_SQRT_INTERNAL_H

#include "vf2/tgp.h"

/* The pose and collision commands use the same table interpolator.
 * It evaluates the normalized signed mantissa even on the negative
 * remainder that a swept vertical overlap can pass to it. */
vf2_status vf2_tgp_table_sqrt(vf2_tgp *tgp, float squared, float *inverse, float *length);

#endif
