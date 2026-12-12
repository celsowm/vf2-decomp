/* ROM differential for the native strand solver. The game's normal
 * loader initializes the tool-only reference device from the user's ROM;
 * the test records are synthetic and do not depend on a snapshot. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tgp_lle.h"
#include "vf2/i960/executor.h"
#include "vf2/rom.h"
#include "vf2/tgp_fighter_device.h"

enum { PORT = 0x884000u, OSAGE = 0x25004a4au, OFFSET = 0x7a00u };
static vf2_tgp_lle reference;
static vf2_tgp tables_device;
static vf2_tgp_fighter_device native;
static vf2_model2a machine[2];

static uint32_t word(float x)
{
    uint32_t bits;
    memcpy(&bits, &x, sizeof(bits));
    return bits;
}

static void push(uint32_t **p, const float *floats, unsigned n)
{
    for (unsigned i = 0u; i < n; ++i) *(*p)++ = word(floats[i]);
}

static unsigned make_records(uint32_t *words, unsigned which, int malformed)
{
    float outer[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    float position[12], velocity[12];
    float collider[30] = {0, 1, 0, -100};
    float attachment[3] = {1, 2, 3};
    float strand[11] = {2, 3, 3.25f, .25f, .125f, .0625f, 0, 1, 0, 0, 0};
    uint32_t control = word(1.0f);
    float damping = .75f;
    uint32_t *cursor = words;

    memcpy(position, outer, sizeof(position));
    memcpy(velocity, outer, sizeof(velocity));
    switch (which) {
    case 1:
        strand[7] = .5f; strand[8] = .03125f; strand[9] = -.125f; damping = .5f;
        break;
    case 2:
        memset(attachment, 0, sizeof(attachment));
        strand[0] = .25f; strand[1] = -.25f; strand[2] = 1;
        collider[3] = 0;
        break;
    case 3:
        outer[9] = .5f; outer[10] = -.125f; outer[11] = .25f;
        memcpy(position, outer, sizeof(position));
        memcpy(velocity, outer, sizeof(velocity));
        break;
    case 5:
        outer[0] = 0; outer[1] = 1; outer[3] = -1; outer[4] = 0;
        position[9] = -.25f; position[10] = .125f; position[11] = .75f;
        velocity[0] = 0; velocity[2] = -1; velocity[6] = 1; velocity[8] = 0;
        velocity[11] = -.125f;
        break;
    case 6: case 11: case 14:
        collider[4] = 2; collider[5] = 3; collider[6] = 3;
        collider[7] = 1; collider[8] = 1;
        collider[9] = 2.5f; collider[10] = 3; collider[11] = which == 14u ? 3.5f : 5.0f;
        collider[12] = 1; collider[13] = 1;
        if (which == 11u) control = 1u;
        break;
    case 7:
        memset(attachment, 0, sizeof(attachment));
        strand[0] = .5f; strand[1] = .25f; strand[2] = 1;
        collider[14] = 1; collider[15] = 1;
        break;
    case 8: case 9: case 12: case 13:
        memset(attachment, 0, sizeof(attachment));
        strand[0] = which == 8u || which == 12u ? .75f : -.75f;
        strand[1] = -.25f; strand[2] = 1;
        collider[16] = 1; collider[18] = 2;
        collider[20] = 1; collider[21] = .25f;
        collider[22] = collider[23] = which < 12u ? -.5f : .25f;
        collider[24] = 1; collider[26] = 1.5f;
        collider[28] = 1; collider[29] = .5f;
        break;
    case 10:
        memset(attachment, 0, sizeof(attachment));
        strand[0] = .75f; strand[1] = -.25f; strand[2] = 1;
        collider[0] = .6f; collider[1] = .8f; collider[3] = 1;
        break;
    case 15: {
        const uint32_t qnan = UINT32_C(0x7ff0fedc);
        for (unsigned i = 0u; i < 3u; ++i) {
            memcpy(outer + 9u + i, &qnan, sizeof(qnan));
            memcpy(attachment + i, &qnan, sizeof(qnan));
            memcpy(strand + i, &qnan, sizeof(qnan));
        }
        break;
    }
    default:
        break;
    }

    *cursor++ = 1u;
    push(&cursor, outer, 12u);
    push(&cursor, position, 12u);
    push(&cursor, velocity, 12u);
    *cursor++ = 3u;
    *cursor++ = control;
    *cursor++ = word(damping);
    *cursor++ = 2u;
    push(&cursor, collider, 30u);
    *cursor++ = 4u;
    push(&cursor, attachment, 3u);
    *cursor++ = 5u;
    push(&cursor, strand, 11u);
    if (which == 4u) {
        strand[0] = -.5f; strand[1] = .25f; strand[2] = 1.0f;
        /* Exceed the former 32-word FIFO limit and chain the attachments. */
        for (unsigned i = 0u; i < 8u; ++i) {
            *cursor++ = 5u;
            push(&cursor, strand, 11u);
            strand[1] += .375f;
        }
    }
    *cursor++ = malformed ? 6u : 0u;
    return (unsigned)(cursor - words);
}

static int write_records(unsigned which, int malformed)
{
    uint32_t words[200];
    unsigned count = make_records(words, which, malformed);
    for (unsigned i = 0u; i < count; ++i)
        for (unsigned m = 0u; m < 2u; ++m)
            if (vf2_model2a_write_u32(&machine[m], VF2_BUFFER_RAM_BASE + 4u * (OFFSET + i),
                                     words[i]) != VF2_OK)
                return 0;
    return 1;
}

static int initialize(const uint8_t *rom, size_t rom_size, const uint8_t *tables, size_t size)
{
    vf2_i960_cpu cpu;

    for (unsigned i = 0u; i < 2u; ++i)
        if (!vf2_model2a_initialize(&machine[i])) return 0;
    if (vf2_model2a_attach_main_rom(&machine[0], rom, rom_size) != VF2_OK ||
        vf2_tgp_initialize(&tables_device, tables, size, NULL, 0u) != VF2_OK)
        return 0;
    vf2_tgp_lle_init(&reference, tables, size);
    if (vf2_tgp_lle_attach(&reference, &machine[0]) != VF2_OK ||
        vf2_tgp_fighter_attach(&native, &machine[1], &tables_device) != VF2_OK)
        return 0;
    vf2_i960_cpu_reset(&cpu, 0u, 0u, 0x1000u);
    cpu.registers[1] = 0x5ff400u;
    if (vf2_i960_cpu_enter_procedure(&cpu, 0xe60u, 0x1000u) != VF2_OK)
        return 0;
    for (unsigned i = 0u; i < 25000u && cpu.ip != 0x1000u; ++i)
        if (vf2_i960_step(&cpu, &machine[0], NULL) != VF2_OK) return 0;
    if (cpu.ip != 0x1000u) return 0;
    return vf2_model2a_write_u32(&machine[0], PORT, 0u) == VF2_OK &&
           vf2_model2a_write_u32(&machine[1], PORT, 0u) == VF2_OK &&
           reference.data[0x3f] == 0x1a0u && reference.out_count == 0u;
}

static int compare_case(unsigned which)
{
    if (!write_records(which, 0)) return 0;
    for (unsigned i = 0u; i < 2u; ++i) {
        if (vf2_model2a_write_u32(&machine[i], PORT, OSAGE) != VF2_OK ||
            vf2_model2a_write_u32(&machine[i], PORT, OFFSET) != VF2_OK)
            return 0;
    }
    const unsigned expected_replies = which == 4u ? 122u : 18u;
    if (reference.out_count != expected_replies || native.reply_count != expected_replies)
        return 0;
    for (unsigned i = 0u; i < expected_replies; ++i) {
        uint32_t expected = 0u, actual = 0u;
        if (vf2_model2a_read_u32(&machine[0], PORT, &expected) != VF2_OK ||
            vf2_model2a_read_u32(&machine[1], PORT, &actual) != VF2_OK ||
            actual != expected) {
            fprintf(stderr, "reply %u expected %08x, actual %08x\n", i, expected, actual);
            return 0;
        }
    }
    return memcmp(machine[0].buffer_ram, machine[1].buffer_ram, machine[0].buffer_ram_size) == 0 &&
           memcmp(reference.data + 0x40u, native.affine.inner, sizeof(native.affine.inner)) == 0 &&
           memcmp(reference.data + 0x3a0u, native.affine.stack[0].words,
                  sizeof(native.affine.stack[0].words)) == 0 &&
           tables_device.inverse_sqrt_base == reference.isqrt_base &&
           tables_device.bank_register == reference.bank_reg;
}

static int compare_folded_joint(void)
{
    /* A target near the hinge is inside |length_a - length_b|. The
     * DSP calculates the sine from the unbounded cosine, then limits
     * each component of the second rotation. */
    const uint32_t command = 0x35806b6bu;
    const uint32_t offsets[2] = {0x300u, 0x30cu};
    uint32_t args[17] = {0};

    args[9] = word(.015625f);
    args[10] = word(.01953125f);
    args[11] = word(.03125f);
    args[12] = word(.21875f);
    args[13] = word(.28125f);
    args[14] = offsets[0];
    args[15] = offsets[1];
    for (unsigned i = 0u; i < 2u; ++i) {
        if (vf2_model2a_write_u32(&machine[i], PORT, 0x01800303u) != VF2_OK ||
            vf2_model2a_write_u32(&machine[i], PORT, command) != VF2_OK)
            return 0;
        for (unsigned j = 0u; j < 17u; ++j)
            if (vf2_model2a_write_u32(&machine[i], PORT, args[j]) != VF2_OK) return 0;
    }
    uint32_t expected = 0u, actual = 0u;
    return vf2_model2a_read_u32(&machine[0], PORT, &expected) == VF2_OK &&
           vf2_model2a_read_u32(&machine[1], PORT, &actual) == VF2_OK &&
           expected == actual &&
           memcmp(machine[0].buffer_ram + 4u * offsets[0],
                  machine[1].buffer_ram + 4u * offsets[0], 24u * sizeof(uint32_t)) == 0;
}

static int reject_bad_record(void)
{
    vf2_tgp_affine_state before = native.affine;
    const uint32_t sqrt_before = tables_device.inverse_sqrt_base;
    return write_records(0u, 1) &&
           vf2_model2a_write_u32(&machine[1], PORT, OSAGE) == VF2_OK &&
           vf2_model2a_write_u32(&machine[1], PORT, OFFSET) != VF2_OK &&
           native.reply_count == 0u && tables_device.inverse_sqrt_base == sqrt_before &&
           memcmp(&before, &native.affine, sizeof(before)) == 0 &&
           memcmp(machine[0].buffer_ram, machine[1].buffer_ram, machine[0].buffer_ram_size) == 0;
}

int main(int argc, char **argv)
{
    uint8_t *rom = NULL, *tables = NULL;
    size_t rom_size = 0u, table_size = 0u;
    int rc = EXIT_FAILURE;

    if (argc != 2) return 77;
    if (vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &rom_size) != VF2_OK ||
        vf2_romset_build_region(argv[1], VF2_REGION_COPRO_TGP_TABLES, &tables, &table_size) != VF2_OK) {
        rc = 77;
        goto done;
    }
    if (!initialize(rom, rom_size, tables, table_size)) {
        fprintf(stderr, "TGP test loader did not reach idle FIFO: %s\n", reference.stop_reason);
        goto done;
    }
    for (unsigned i = 0u; i < 16u; ++i) {
        if (!compare_case(i)) {
            fprintf(stderr, "Osage case %u failed; oracle: %s\n", i, reference.stop_reason);
            goto done;
        }
    }
    if (!compare_folded_joint()) {
        fprintf(stderr, "folded two-bone pose disagrees with the oracle\n");
        goto done;
    }
    if (!reject_bad_record()) {
        fprintf(stderr, "invalid record was not rejected atomically\n");
        goto done;
    }
    puts("Osage FIFO, RAM and matrix state match 16 reference cases; folded joint matches");
    rc = EXIT_SUCCESS;
done:
    vf2_tgp_lle_detach(&machine[0]);
    vf2_tgp_fighter_detach(&native);
    for (unsigned i = 0u; i < 2u; ++i) vf2_model2a_shutdown(&machine[i]);
    free(rom);
    free(tables);
    return rc;
}
