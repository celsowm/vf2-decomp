#ifndef VF2_TEST_TGP_COLLISION_POSE_ORACLE_H
#define VF2_TEST_TGP_COLLISION_POSE_ORACLE_H

#include "tgp_lle.h"
#include "vf2/tgp_collision_pose.h"
#include "vf2/tgp_affine.h"

typedef struct vf2_test_tgp_collision_oracle {
    vf2_model2a shadow;
    vf2_tgp native_tgp;
    vf2_tgp_lle *device;
    vf2_model2a_copro_read_callback original_read;
    vf2_model2a_copro_write_callback original_write;
    void *original_context;
    vf2_tgp_collision_pose native_pose;
    vf2_tgp_affine_state affine;
    uint32_t affine_args[17];
    uint32_t affine_opcode;
    size_t affine_used;
    size_t affine_total;
    uint32_t affine_fifo_offset;
    size_t affine_checks;
    size_t affine_chained;
    size_t affine_pose_points;
    size_t unhandled[0x80];
    int affine_needs_stack;
    int affine_pending;
    int affine_seeded_units;
    uint32_t args[5];
    unsigned pending;
    unsigned used;
    int narrow_pending;
    size_t points[2];
    size_t tables[2];
    size_t area_tables;
    size_t relative_tables;
    size_t narrow_tables;
    size_t narrow_hits;
    uint32_t side;
    vf2_status comparison;
    int replace_narrow;
    uint32_t replacement_reply[4];
    unsigned replacement_remaining;
} vf2_test_tgp_collision_oracle;

vf2_status vf2_test_tgp_collision_oracle_start(vf2_test_tgp_collision_oracle *probe,
                                                vf2_tgp_lle *device);
vf2_status vf2_test_tgp_collision_oracle_replace_narrow(vf2_test_tgp_collision_oracle *probe,
                                                         vf2_tgp_lle *device);
void vf2_test_tgp_collision_oracle_finish(vf2_test_tgp_collision_oracle *probe);

#endif
