#ifndef VF2I960_TGP_LLE_H
#define VF2I960_TGP_LLE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "vf2/model2a.h"
#include "vf2/status.h"

/* Instruction-level model of the Model 2A coprocessor, a Fujitsu MB86234
 * (TGP), running the program the i960 uploads at boot (0x0e60..0x0e9c).
 * It answers the copro FIFO (0x00884000 window) and the function port
 * (0x00880000 window) for the reference interpreter's analysis sessions.
 *
 * Tool-only reference device, like the i960 interpreter: it is not linked
 * into the portable runtime and is not recovered code. The instruction set
 * and the Model 2 wiring (data RAM, register file, sincos/atan/inv/isqrt
 * table ports, buffer RAM bank) follow MAME's mb86233 core and model2
 * driver (BSD-3-Clause, copyright-holders Olivier Galibert and the MAME
 * team; reference copies in third_party/mame-mb86233 and
 * third_party/mame-model2-ref). The program and the tables come from the
 * user's own ROM set at run time; nothing derived from them is stored in
 * the repository.
 *
 * It fails closed: a read of the output FIFO while the TGP waits for input,
 * or a runaway TGP, stops the bus access with VF2_ERROR_INVALID_ARGUMENT
 * and records why in stop_reason. */

enum {
    VF2_TGP_LLE_PROGRAM_WORDS = 0x1000u,
    VF2_TGP_LLE_DATA_WORDS = 0x400u,
    VF2_TGP_LLE_FIFO_CAPACITY = 4096u,
    VF2_TGP_LLE_OPCODES = 0x80u
};

typedef struct vf2_tgp_lle {
    /* Device state; saved in the sidecar file. */
    uint32_t program[VF2_TGP_LLE_PROGRAM_WORDS];
    uint32_t data[VF2_TGP_LLE_DATA_WORDS];
    uint32_t st, a, b, d, p;
    uint32_t alu_stmask, alu_stset, alu_r1, alu_r2;
    uint16_t ppc, pc, sp, b0, b1, x0, x1, i0, i1, vsmr, pcs[4], mask, m;
    uint8_t r, rpc, c0, c1, sft, vsm;
    uint8_t gpio0, stall, halted, uploading;
    uint32_t bank_reg, sincos_base, inv_base, isqrt_base, atan_base[4];
    uint32_t fifo_in[VF2_TGP_LLE_FIFO_CAPACITY];
    uint32_t in_head, in_count;
    uint32_t fifo_out[VF2_TGP_LLE_FIFO_CAPACITY];
    uint32_t out_head, out_count;
    uint32_t upload_count, boots;

    /* Statistics. */
    uint64_t instructions, words_in, words_out, unimplemented;
    uint16_t first_unimplemented_pc;
    uint64_t header_calls[VF2_TGP_LLE_OPCODES];
    char stop_reason[96];

    /* Not saved: wiring supplied by the caller. */
    const uint8_t *tables;
    size_t tables_size;
    vf2_model2a *machine;
    FILE *trace;
} vf2_tgp_lle;

/* Powers the device off (halted, empty FIFOs, no program). tables is the
 * copro_tgp_tables region (VF2_REGION_COPRO_TGP_TABLES). */
void vf2_tgp_lle_init(vf2_tgp_lle *tgp, const uint8_t *tables,
                      size_t tables_size);
vf2_status vf2_tgp_lle_attach(vf2_tgp_lle *tgp, vf2_model2a *machine);
void vf2_tgp_lle_detach(vf2_model2a *machine);
vf2_status vf2_tgp_lle_write_file(const vf2_tgp_lle *tgp, const char *path);
/* Keeps tables, machine and trace from *tgp. */
vf2_status vf2_tgp_lle_read_file(vf2_tgp_lle *tgp, const char *path);

#endif
