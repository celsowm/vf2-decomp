#ifndef VF2_TGP_COLLISION_POSE_H
#define VF2_TGP_COLLISION_POSE_H

#include <stdint.h>

#include "vf2/model2a.h"
#include "vf2/tgp.h"

typedef struct vf2_tgp_collision_pose {
    uint32_t next_word;
    uint32_t remaining;
} vf2_tgp_collision_pose;

/* Collision commands 0x38/0x39 operate on two 30-point tables.
 * The affine matrix is supplied in the device's column-major 3x4 layout
 * (three basis vectors, then translation), as raw binary32 words. The C
 * primitive does not require executing TGP microcode. The caller supplies
 * the current pose matrix and owns the cursor. */
vf2_status vf2_tgp_collision_pose_select(vf2_tgp_collision_pose *pose,
                                         uint32_t side);
vf2_status vf2_tgp_collision_pose_point(vf2_tgp_collision_pose *pose,
                                        vf2_model2a *machine,
                                        const uint32_t matrix[12],
                                        const uint32_t xyz[3]);

/* Command 0x3e: orient both world-space point histories along the
 * fighter-to-fighter horizontal direction. Arguments are dx, dz and
 * the reference fighter's world x, y, z, encoded as binary32 words. */
vf2_status vf2_tgp_collision_relative(vf2_tgp *tgp, vf2_model2a *machine,
                                       const uint32_t args[5]);

/* Command 0x3a: quantized swept-sphere broad phase. It consumes the
 * two fighters' current and previous transformed points prepared by
 * the collision frame and returns one candidate bitmask per point. */
vf2_status vf2_tgp_collision_area(vf2_model2a *machine);

/* Command 0x3b: refine candidate pairs to actual contact bits using
 * the current or swept sphere distance. Reply: tested pairs, contacts,
 * and the maximum body and vertical penetration as binary32 words.
 * Args: response mode, swept mask for each side, body-exclusion mask
 * for each side (body penetration is omitted when both bits are set). */
vf2_status vf2_tgp_collision_narrow(vf2_tgp *tgp, vf2_model2a *machine,
                                    const uint32_t args[5], uint32_t reply[4]);

#endif
