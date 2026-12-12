#ifndef VF2_TGP_AFFINE_H
#define VF2_TGP_AFFINE_H

#include <stddef.h>
#include <stdint.h>

#include "vf2/status.h"
#include "vf2/tgp.h"

enum {
    VF2_TGP_AFFINE_WORDS = 12,
    VF2_TGP_AFFINE_STACK_DEPTH = 8,
    VF2_TGP_AFFINE_UNIT_COUNT = 16,
    VF2_TGP_AFFINE_INNER_COUNT = 8,
    VF2_TGP_AFFINE_MOTION_BASE = 0x3800,
    VF2_TGP_AFFINE_MOTION_WORDS = 64
};

/* Each column is a three-component vector. The fourth column is the
 * translation. Words retain the original binary32 encoding. */
typedef struct vf2_tgp_affine {
    uint32_t words[VF2_TGP_AFFINE_WORDS];
} vf2_tgp_affine;

typedef struct vf2_tgp_affine_state {
    vf2_tgp_affine stack[VF2_TGP_AFFINE_STACK_DEPTH];
    vf2_tgp_affine units[2][VF2_TGP_AFFINE_UNIT_COUNT];
    vf2_tgp_affine inner[VF2_TGP_AFFINE_INNER_COUNT];
    size_t depth;
    size_t motion_cursor;
} vf2_tgp_affine_state;

/* Portable, versioned affine seed for locally generated gameplay fixtures. */
vf2_status vf2_tgp_affine_seed_read(vf2_tgp_affine_state *state, const char *path);
vf2_status vf2_tgp_affine_seed_write(const vf2_tgp_affine_state *state, const char *path);

void vf2_tgp_affine_initialize(vf2_tgp_affine_state *state);
void vf2_tgp_affine_point(const uint32_t matrix[12], const uint32_t xyz[3],
                          uint32_t result[3]);

/* Payload for the recovered matrix commands, independent of FIFO framing.
 * All non-null reply buffers supply at least reply_capacity words. */
vf2_status vf2_tgp_affine_command(vf2_tgp_affine_state *state, uint32_t opcode,
                                  const uint32_t *args, size_t count,
                                  uint32_t *reply, size_t reply_capacity);

/* Pose commands using the Model 2 matrix buffer or sine/cosine table. */
vf2_status vf2_tgp_affine_pose_command(vf2_tgp_affine_state *state,
                                       vf2_model2a *machine, vf2_tgp *tgp,
                                       uint32_t opcode, const uint32_t *args,
                                       size_t count, uint32_t *reply,
                                       size_t reply_capacity);

#endif
