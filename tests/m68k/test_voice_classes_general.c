#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vf2/m68k_step.h"
#include "vf2/rom.h"
#include "vf2/scsp.h"
#include "vf2/sound_board.h"
#include "vf2/status.h"

/* The voice classes 80, 90 and E0 against the original 68000.
 *
 * Every 80, 90 and E0 command with every payload and a spread of
 * argument bytes is filed alone, then run twice: through
 * vf2_sound_board_dispatch_next and by the stepper from the drain
 * (0x7A6) to its jump at 0x265C. RAM (outside the drain's own count,
 * cursor and the 68000 stack under its reset value 0x5000) and the
 * SCSP must match exactly.
 *
 * Three board states, as in vf2_m68k_b0_c0_general: as booted, 32
 * live voices with mixed flags (the 0xF12 allocator finds the free
 * ones), and every voice busy (the 0xF50 reaper takes the age-zero
 * voice). The 90 class therefore runs its whole key-on chain: the
 * head (byte2 == 0 joins the 80 body at 0x10E2), the LOW/HIGH walks,
 * the allocator or reaper, the 0xA8C setup author, the 0xC1E sample
 * tail and the 0xC68 engine with its three arms (0xED8 key-on, the
 * 0xCB2 and 0xDF8 512-byte page copies).
 *
 * The C may refuse only where the 68000 also fails (a $5000 index
 * of 0x8000 or more is negative as d3.w and reads below address 0).
 * Needs the owner's audio ROM and sample bank; skips (77) otherwise. */

static vf2_sound_board base;
static vf2_sound_board board;
static uint8_t step_ram[VF2_SOUND_RAM_BYTES];
static vf2_scsp step_scsp;
static uint8_t pre_ram[VF2_SOUND_RAM_BYTES];
static vf2_scsp pre_scsp;
static int failures;

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr, "FAIL:%d: %s\n", __LINE__, #c); ++failures; } \
} while (0)

static int skipped_byte(size_t i)
{
    return i == VF2_SOUND_COMMAND_COUNT ||
           (i >= VF2_SOUND_COMMAND_CURSOR &&
            i <= VF2_SOUND_COMMAND_CURSOR + 1u) ||
           (i >= 0x4e00u && i < 0x5000u);
}

typedef struct counts {
    unsigned cases;
    unsigned refused;
    unsigned mismatched;
    unsigned voice_hits;
    unsigned both_failed;
    unsigned by_handler[0x2000];
} counts;

static void seed_state(int state)
{
    unsigned k;
    uint8_t *ram = board.sound_ram;
    if (state == 0) {
        return;
    }
    for (k = 0u; k < 32u; ++k) {
        uint8_t *v = ram + VF2_SOUND_VOICE_TABLE_BASE + k * 16u;
        uint16_t slot = (uint16_t)(k * 0x20u);
        v[0] = (uint8_t)(slot >> 8u);
        v[1] = (uint8_t)slot;
        if (state == 1) {
            static const uint8_t flags[8] = {
                0x40u, 0x42u, 0x52u, 0x12u, 0x00u, 0x41u, 0x7fu, 0x02u
            };
            v[2] = flags[k & 7u];
            v[4] = (uint8_t)(k & 0x0fu);
        } else {
            v[2] = (k & 1u) ? 0x52u : 0x42u;
            v[4] = (k & 2u) ? 0x0fu : 0x05u;
        }
        v[3] = (uint8_t)(0x10u + k);
        v[8] = (uint8_t)(k * 8u);
        v[9] = (uint8_t)(k == 31u ? 0xffu : k);
        board.scsp.registers[slot + 0x0du] = (uint8_t)(0x30u + k);
        board.scsp.registers[slot + 0x13u] = (uint8_t)(0xa5u ^ k);
        board.scsp.registers[slot + 0x16u] = (uint8_t)(0x5au ^ k);
        board.scsp.registers[slot + 0x17u] = (uint8_t)(0xc3u ^ k);
    }
    for (k = 0u; k < 16u; ++k) {
        ram[0x4220u + k] = (uint8_t)(state == 2 ? 0x83u : k);
        ram[0x4240u + k] = (uint8_t)(0x40u | k);
    }
    ram[VF2_SOUND_SHARED_COUNTER_151E] = 32u;
}

static int stepper_run(const uint8_t *rom, size_t rom_size,
                       const uint8_t *samples, size_t sample_size)
{
    vf2_m68k_bus bus;
    vf2_m68k_regs regs;
    uint32_t steps = 0u;
    vf2_status s;
    memset(&bus, 0, sizeof(bus));
    bus.ram = step_ram;
    bus.ram_size = sizeof(step_ram);
    bus.rom = rom;
    bus.rom_size = rom_size;
    bus.sample_rom = samples;
    bus.sample_rom_size = sample_size;
    bus.scsp = &step_scsp;
    vf2_m68k_regs_reset(&regs);
    regs.pc = UINT32_C(0x7a6);
    regs.a[4] = UINT32_C(0x2506);
    regs.a[5] = VF2_SCSP_CPU_BASE;
    regs.a[6] = UINT32_C(0x1000);
    /* The sound CPU's reset stack (ROM long 0): the stack lives
     * at 0x4E00..0x4FFF, below the $5000 sample table. A harness
     * stack elsewhere would overlap table entries the C reads. */
    regs.a[7] = UINT32_C(0x5000);
    s = vf2_m68k_run(&bus, &regs, UINT32_C(0x265c), 0, 400000u, &steps);
    return s == VF2_OK && regs.pc == UINT32_C(0x265c);
}

static void run_case(const uint8_t *rom, size_t rom_size,
                     const uint8_t *samples, size_t sample_size,
                     uint8_t command, uint8_t payload, uint8_t byte2,
                     int state, counts *n)
{
    vf2_sound_dispatch_report report;
    vf2_status c;
    size_t i;

    board = base;
    (void)vf2_scsp_attach_sample_ram(&board.scsp, board.sound_ram,
                                     sizeof(board.sound_ram));
    seed_state(state);
    board.sound_ram[VF2_SOUND_COMMAND_RING_BASE] = command;
    board.sound_ram[VF2_SOUND_COMMAND_RING_BASE + 1u] = payload;
    board.sound_ram[VF2_SOUND_COMMAND_RING_BASE + 2u] = byte2;
    board.sound_ram[VF2_SOUND_COMMAND_RING_BASE + 3u] = 0u;
    board.sound_ram[VF2_SOUND_COMMAND_COUNT] = 1u;
    board.sound_ram[VF2_SOUND_COMMAND_CURSOR] = 0u;
    board.sound_ram[VF2_SOUND_COMMAND_CURSOR + 1u] = 0u;
    memcpy(pre_ram, board.sound_ram, sizeof(pre_ram));
    memcpy(&pre_scsp, &board.scsp, sizeof(pre_scsp));
    memcpy(step_ram, pre_ram, sizeof(step_ram));
    memcpy(&step_scsp, &pre_scsp, sizeof(step_scsp));
    (void)vf2_scsp_attach_sample_ram(&step_scsp, step_ram,
                                     sizeof(step_ram));
    ++n->cases;

    memset(&report, 0, sizeof(report));
    c = vf2_sound_board_dispatch_next(&board, &report);
    if (!stepper_run(rom, rom_size, samples, sample_size)) {
        if (c == VF2_OK) {
            fprintf(stderr, "voices: C finished, 68000 did not %02x %02x"
                    " %02x state=%d\n", command, payload, byte2, state);
            ++n->mismatched;
            ++failures;
        } else {
            ++n->both_failed;
        }
        return;
    }
    if (c != VF2_OK) {
        fprintf(stderr, "voices: C refused %02x %02x %02x state=%d"
                " handler=%05x status=%d\n", command, payload, byte2,
                state, (unsigned)report.handler_address, (int)c);
        ++n->refused;
        ++failures;
        return;
    }
    ++n->by_handler[report.handler_address & 0x1fffu];
    if (report.voices_cleared != 0u) {
        ++n->voice_hits;
    }
    for (i = 0u; i < VF2_SOUND_RAM_BYTES; ++i) {
        if (!skipped_byte(i) && board.sound_ram[i] != step_ram[i]) {
            if (n->mismatched < 8u) {
                fprintf(stderr, "voices: %02x %02x %02x state=%d "
                        "addr=%05x C=%02x S=%02x\n", command, payload,
                        byte2, state, (unsigned)i,
                        (unsigned)board.sound_ram[i],
                        (unsigned)step_ram[i]);
            }
            ++n->mismatched;
            ++failures;
            return;
        }
    }
    if (memcmp(board.scsp.registers, step_scsp.registers,
               VF2_SCSP_REGISTER_BYTES) != 0) {
        if (n->mismatched < 8u) {
            fprintf(stderr, "voices: SCSP differs %02x %02x %02x state=%d\n",
                    command, payload, byte2, state);
        }
        ++n->mismatched;
        ++failures;
    }
}

int main(int argc, char **argv)
{
    static const uint8_t byte2s[] = { 0x00u, 0x01u, 0x7fu, 0xffu };
    /* Paths that must be reached: 80 head, the 90 byte2 == 0 join,
     * the two engine page copies, the reaper with no age-zero voice
     * and the E0 head. */
    static const uint32_t paths[] = {
        0x0d90u, 0x0ed6u, 0x10e2u
    };
    static counts n;
    uint8_t *rom = NULL;
    uint8_t *samples = NULL;
    size_t rom_size = 0u;
    size_t sample_size = 0u;
    unsigned cmd;
    unsigned payload;
    size_t b;
    size_t a;
    int state;

    if (argc != 2) {
        fprintf(stderr, "usage: %s <vf2-rom-directory>\n", argv[0]);
        return 2;
    }
    if (vf2_romset_build_region(argv[1], VF2_REGION_AUDIOCPU,
                                &rom, &rom_size) != VF2_OK ||
        vf2_romset_build_region(argv[1], VF2_REGION_SAMPLES,
                                &samples, &sample_size) != VF2_OK ||
        rom == NULL || samples == NULL) {
        fprintf(stderr, "voices-general: SKIP, sound ROM/sample bank absent\n");
        free(rom);
        free(samples);
        return 77;
    }
    if (vf2_sound_board_initialize(&base, rom, rom_size, samples,
                                   sample_size) != VF2_OK) {
        fprintf(stderr, "voices-general: board init failed\n");
        free(rom);
        free(samples);
        return 1;
    }
    for (state = 0; state < 3; ++state) {
        for (cmd = 0x80u; cmd <= 0xefu; ++cmd) {
            if (cmd >= 0xa0u && cmd < 0xe0u) {
                continue;
            }
            for (payload = 0u; payload < 0x100u; ++payload) {
                for (b = 0u; b < sizeof(byte2s); ++b) {
                    run_case(rom, rom_size, samples, sample_size,
                             (uint8_t)cmd, (uint8_t)payload, byte2s[b],
                             state, &n);
                }
            }
        }
    }
    printf("voices-general: cases=%u refused=%u mismatched=%u"
           " both-failed=%u\n", n.cases, n.refused,
           n.mismatched, n.both_failed);
    for (a = 0u; a < sizeof(paths) / sizeof(paths[0]); ++a) {
        printf("  path %04x: %u\n", (unsigned)paths[a],
               n.by_handler[paths[a]]);
        CHECK(n.by_handler[paths[a]] > 0u);
    }
    CHECK(n.refused == 0u);
    CHECK(n.mismatched == 0u);
    free(rom);
    free(samples);
    if (failures == 0) {
        puts("voices-general: PASS");
    }
    return failures == 0 ? 0 : 1;
}
