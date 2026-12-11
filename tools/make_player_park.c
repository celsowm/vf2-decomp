/* Derive a fighter-code park snapshot from another ROM-built park.
 *
 * usage: make_player_park <rom-dir> <in.vf2snap> <out.vf2snap>
 *                         <stop-ip> <hit> [patch ...]
 *
 * The input snapshot must be parked at 0x1442c (the fa_rob exchange body),
 * where g7 is fighter0 and g8 is fighter1.  Each patch is
 * "<f0|f1>:<offset>:<size>:<value>" with size 1, 2 or 4 and is written to
 * that fighter's record before stepping.  The reference interpreter then
 * steps until ip == stop-ip for the hit-th time and the state is written
 * to out.vf2snap.  Nothing here reads or writes ROM bytes to disk: the
 * output holds only machine RAM and CPU state, like every other fixture in
 * out/, and stays local (out/ is ignored by git).
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vf2/i960/executor.h"
#include "vf2/i960/snapshot.h"
#include "vf2/model2a.h"
#include "vf2/rom.h"

#define PARK_ENTRY UINT32_C(0x0001442c)
#define STEP_LIMIT UINT32_C(1000000)

static int parse_u32(const char *text, uint32_t *value)
{
    char *end = NULL;
    unsigned long parsed = strtoul(text, &end, 0);
    if (end == text || *end != '\0' || parsed > UINT32_MAX) {
        return 0;
    }
    *value = (uint32_t)parsed;
    return 1;
}

static int apply_patch(vf2_model2a *machine, const vf2_i960_cpu *cpu,
                       const char *spec)
{
    char buffer[96];
    char *fields[4];
    char *cursor = buffer;
    uint32_t offset = 0u;
    uint32_t size = 0u;
    uint32_t value = 0u;
    uint32_t base = 0u;
    uint8_t bytes[4];
    size_t index = 0u;

    if (strlen(spec) >= sizeof(buffer)) {
        return 0;
    }
    strcpy(buffer, spec);
    for (index = 0u; index < 4u; ++index) {
        fields[index] = cursor;
        cursor = strchr(cursor, ':');
        if (index < 3u) {
            if (cursor == NULL) {
                return 0;
            }
            *cursor++ = '\0';
        }
    }
    if (strcmp(fields[0], "f0") == 0) {
        base = cpu->registers[16u + 7u];
    } else if (strcmp(fields[0], "f1") == 0) {
        base = cpu->registers[16u + 8u];
    } else {
        return 0;
    }
    if (base == 0u || !parse_u32(fields[1], &offset) ||
        !parse_u32(fields[2], &size) || !parse_u32(fields[3], &value) ||
        (size != 1u && size != 2u && size != 4u)) {
        return 0;
    }
    for (index = 0u; index < size; ++index) {
        bytes[index] = (uint8_t)(value >> (8u * index));
    }
    return vf2_model2a_write(machine, base + offset, bytes, size) == VF2_OK;
}

int main(int argc, char **argv)
{
    vf2_verify_summary summary;
    vf2_model2a machine;
    vf2_i960_cpu cpu;
    vf2_i960_snapshot snap;
    uint8_t *main_rom = NULL;
    uint8_t *main_data = NULL;
    size_t main_rom_size = 0u;
    size_t main_data_size = 0u;
    uint32_t stop_ip = 0u;
    uint32_t hit = 0u;
    uint32_t seen = 0u;
    uint32_t steps = 0u;
    int index = 0;
    int result = EXIT_FAILURE;

    if (argc < 6 || !parse_u32(argv[4], &stop_ip) ||
        !parse_u32(argv[5], &hit) || hit == 0u) {
        fprintf(stderr,
                "usage: %s <rom-dir> <in.vf2snap> <out.vf2snap> <stop-ip> "
                "<hit> [f0|f1:offset:size:value ...]\n",
                argv[0]);
        return EXIT_FAILURE;
    }

    memset(&summary, 0, sizeof(summary));
    memset(&machine, 0, sizeof(machine));
    memset(&cpu, 0, sizeof(cpu));
    vf2_i960_snapshot_init(&snap);

    if (vf2_romset_verify(argv[1], NULL, &summary) != VF2_OK ||
        vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &main_rom,
                                &main_rom_size) != VF2_OK ||
        vf2_romset_build_region(argv[1], VF2_REGION_MAIN_DATA, &main_data,
                                &main_data_size) != VF2_OK) {
        fprintf(stderr, "cannot load the ROM set from %s\n", argv[1]);
        goto done;
    }
    if (!vf2_model2a_initialize(&machine) ||
        vf2_i960_snapshot_read_file(&snap, argv[2]) != VF2_OK ||
        vf2_i960_snapshot_restore(&snap, &cpu, &machine) != VF2_OK ||
        vf2_model2a_attach_main_rom(&machine, main_rom, main_rom_size) !=
            VF2_OK ||
        vf2_model2a_attach_main_data(&machine, main_data, main_data_size) !=
            VF2_OK) {
        fprintf(stderr, "cannot restore %s\n", argv[2]);
        goto done;
    }
    if (cpu.ip != PARK_ENTRY) {
        fprintf(stderr, "%s is parked at 0x%08x, expected 0x%08x\n",
                argv[2], (unsigned)cpu.ip, (unsigned)PARK_ENTRY);
        goto done;
    }
    for (index = 6; index < argc; ++index) {
        if (!apply_patch(&machine, &cpu, argv[index])) {
            fprintf(stderr, "bad patch %s\n", argv[index]);
            goto done;
        }
    }
    while (steps < STEP_LIMIT) {
        if (cpu.ip == stop_ip && ++seen == hit) {
            break;
        }
        if (vf2_i960_step(&cpu, &machine, NULL) != VF2_OK) {
            fprintf(stderr, "step failed at 0x%08x\n", (unsigned)cpu.ip);
            goto done;
        }
        ++steps;
    }
    if (seen != hit) {
        fprintf(stderr, "0x%08x not reached %u times\n", (unsigned)stop_ip,
                (unsigned)hit);
        goto done;
    }
    vf2_i960_snapshot_destroy(&snap);
    vf2_i960_snapshot_init(&snap);
    if (vf2_i960_snapshot_capture(&snap, &cpu, &machine) != VF2_OK ||
        vf2_i960_snapshot_write_file(&snap, argv[3]) != VF2_OK) {
        fprintf(stderr, "cannot write %s\n", argv[3]);
        goto done;
    }
    printf("wrote %s at 0x%08x after %u steps (g7=0x%08x g8=0x%08x)\n",
           argv[3], (unsigned)cpu.ip, (unsigned)steps,
           (unsigned)cpu.registers[16u + 7u],
           (unsigned)cpu.registers[16u + 8u]);
    result = EXIT_SUCCESS;

done:
    vf2_i960_snapshot_destroy(&snap);
    vf2_model2a_shutdown(&machine);
    free(main_rom);
    free(main_data);
    return result;
}
