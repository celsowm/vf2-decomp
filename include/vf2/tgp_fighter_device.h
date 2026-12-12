#ifndef VF2_TGP_FIGHTER_DEVICE_H
#define VF2_TGP_FIGHTER_DEVICE_H

#include "vf2/tgp_affine.h"
#include "vf2/tgp_collision_pose.h"

enum {
    VF2_TGP_FIGHTER_MAX_ARGS = 17,
    VF2_TGP_FIGHTER_MAX_REPLY = 4096
};

/* Native function-port and FIFO endpoint. This owns no ROM or machine;
 * the caller supplies the TGP data tables and the Model 2A memory.
 * The first unsupported command fails closed; there is no guest fallback. */
typedef struct vf2_tgp_fighter_device {
    vf2_tgp_affine_state affine;
    vf2_tgp_collision_pose collision;
    vf2_model2a *machine;
    vf2_tgp *tgp;
    vf2_status error;
    uint32_t opcode;
    uint32_t args[VF2_TGP_FIGHTER_MAX_ARGS];
    uint32_t replies[VF2_TGP_FIGHTER_MAX_REPLY];
    unsigned used;
    unsigned expected;
    unsigned reply_head;
    unsigned reply_count;
    int pending;
    int uploading;
    size_t commands;
} vf2_tgp_fighter_device;

vf2_status vf2_tgp_fighter_attach(vf2_tgp_fighter_device *device,
                                  vf2_model2a *machine, vf2_tgp *tgp);
void vf2_tgp_fighter_detach(vf2_tgp_fighter_device *device);

#endif
