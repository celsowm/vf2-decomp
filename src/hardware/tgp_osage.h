#ifndef VF2_TGP_OSAGE_H
#define VF2_TGP_OSAGE_H

#include "vf2/tgp_fighter_device.h"

/* Decode a terminated chain of strand records from the shared matrix bank. */
vf2_status vf2_tgp_osage_run(vf2_tgp_fighter_device *device, uint32_t start);

#endif
