#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vf2/m68k_step.h"
#include "vf2/rom.h"
#include "vf2/scsp.h"
#include "vf2/sound_board.h"
#include "vf2/status.h"

/* B0-class table arms (ROM 0x13CA jump table) and the C0 class
 * (ROM 0x1E5A) against the original 68000 (v0885).
 *
 * Every B0 and C0 command, every selector and a spread of argument
 * bytes are filed alone on the booted board, then run twice: through
 * vf2_sound_board_dispatch_next and by the stepper from the drain
 * (0x7A6) to its jump at 0x265C. RAM (outside the drain's own count,
 * cursor and stack) and the SCSP must match exactly. The C must not
 * refuse any of them.
 *
 * Three board states: as booted (no live voices), 32 live voices
 * spread over all channels with mixed flags, and every voice live on
 * channel 5 or 15 with the hold table set, so the voice loops of the
 * 01, 02, 07, 0A, 40 and 7B arms and of C0 all find matches.
 *
 * B0 table entry 0x3A (the 0x1AC0 sample uploader) is left out: it
 * lowers the interrupt mask (MOVE #$2200,SR), and the stepper then
 * takes the pending level-2 interrupt of this bare harness. The
 * uploader has its own tests.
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
           (i >= 0x7e00u && i < 0x8000u);
}

typedef struct counts {
    unsigned cases;
    unsigned refused;
    unsigned mismatched;
    unsigned voice_hits;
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
    regs.a[7] = UINT32_C(0x7f00);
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
        fprintf(stderr, "b0c0: stepper did not finish %02x %02x %02x"
                " state=%d\n", command, payload, byte2, state);
        ++n->mismatched;
        ++failures;
        return;
    }
    if (c != VF2_OK) {
        fprintf(stderr, "b0c0: C refused %02x %02x %02x state=%d"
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
                fprintf(stderr, "b0c0: %02x %02x %02x state=%d "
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
            fprintf(stderr, "b0c0: SCSP differs %02x %02x %02x state=%d\n",
                    command, payload, byte2, state);
        }
        ++n->mismatched;
        ++failures;
    }
}

int main(int argc, char **argv)
{
    static const uint8_t byte2s[] = {
        0x00u, 0xffu, 0x01u, 0x10u, 0x1fu, 0x3fu, 0x7du, 0x7eu,
        0x7fu, 0x80u
    };
    static const uint32_t arms[] = {
        0x15deu, 0x164cu, 0x16bau, 0x174cu, 0x181cu, 0x18a8u, 0x18b6u,
        0x1912u, 0x194au, 0x1986u, 0x19c2u, 0x1a48u, 0x1a76u, 0x1a9au,
        0x1b4cu, 0x1c0au, 0x1de0u, 0x13dcu, 0x1e5cu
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
        fprintf(stderr, "b0c0-general: SKIP, sound ROM/sample bank absent\n");
        free(rom);
        free(samples);
        return 77;
    }
    if (vf2_sound_board_initialize(&base, rom, rom_size, samples,
                                   sample_size) != VF2_OK) {
        fprintf(stderr, "b0c0-general: board init failed\n");
        free(rom);
        free(samples);
        return 1;
    }
    /* The 0x181C volume arm needs the measured-ROM check or the
     * original fallback; the booted board has the measured ROM. */
    for (state = 0; state < 3; ++state) {
        for (cmd = 0xb0u; cmd <= 0xcfu; ++cmd) {
            /* B0 selects on payload & 0x7F, so 0..0x7F covers every
             * arm; C0 reads only the payload (all 256) and no
             * argument byte, so two argument values suffice. */
            const unsigned last = cmd < 0xc0u ? 0x80u : 0x100u;
            const size_t nb = cmd < 0xc0u ? sizeof(byte2s) : 2u;
            for (payload = 0u; payload < last; ++payload) {
                if (cmd < 0xc0u && payload == 0x3au) {
                    continue;
                }
                for (b = 0u; b < nb; ++b) {
                    run_case(rom, rom_size, samples, sample_size,
                             (uint8_t)cmd, (uint8_t)payload, byte2s[b],
                             state, &n);
                }
            }
        }
    }
    printf("b0c0-general: cases=%u refused=%u mismatched=%u"
           " c0-voice-clears=%u\n", n.cases, n.refused, n.mismatched,
           n.voice_hits);
    for (a = 0u; a < sizeof(arms) / sizeof(arms[0]); ++a) {
        printf("  arm %04x: %u\n", (unsigned)arms[a],
               n.by_handler[arms[a]]);
        /* Every arm must actually be reached. */
        CHECK(n.by_handler[arms[a]] > 0u);
    }
    CHECK(n.voice_hits > 0u);
    CHECK(n.refused == 0u);
    CHECK(n.mismatched == 0u);
    free(rom);
    free(samples);
    if (failures == 0) {
        puts("b0c0-general: PASS");
    }
    return failures == 0 ? 0 : 1;
}
