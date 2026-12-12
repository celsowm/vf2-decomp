#ifndef VF2_TGP_SCALAR_H
#define VF2_TGP_SCALAR_H

#include "vf2/tgp.h"

/* Recovered scalar and curve operations used by the fighter pose. */
vf2_status vf2_tgp_scalar_command(vf2_tgp *tgp, uint32_t opcode,
                                  const uint32_t *args, size_t count,
                                  uint32_t *reply, size_t reply_capacity);

#endif
