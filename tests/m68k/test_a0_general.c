#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vf2/m68k_step.h"
#include "vf2/rom.h"
#include "vf2/scsp.h"
#include "vf2/sound_board.h"
#include "vf2/status.h"

/* General A0-class music start (ROM 0x1E74..0x1F14) against the
 * original 68000 (v0884).
 *
 * Every A0 command (0xA0..0xAF), every payload index 0..0x7F and a
 * spread of selector bytes is filed alone on the booted board, then
 * run twice: once through vf2_sound_board_dispatch_next and once by
 * the stepper from the drain (0x7A6) to its jump at 0x265C. Whenever
 * the C dispatches, RAM (outside the drain's own count, cursor and
 * stack) and the SCSP must equal the original. When the C refuses,
 * it must leave RAM (but the drain's 0x250E command latch) and the
 * SCSP untouched, and the 68000 must stop at the same read: the row
 * word (0x1E90), the record header (0x1E9E) or the odd stream long
 * (0x1EB8).
 *
 * Three record states are swept: all stream records free, records
 * 1..6 busy (the DBF fall-through onto record 7) and record 0 busy.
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
    unsigned dispatched;
    unsigned refused;
    unsigned gated;
    unsigned low;
    unsigned high;
    unsigned record7;
    unsigned mismatched;
    unsigned fault_max;
    unsigned fault_header;
    unsigned fault_stream;
} counts;

static void run_case(const uint8_t *rom, size_t rom_size,
                     const uint8_t *samples, size_t sample_size,
                     uint8_t command, uint8_t payload, uint8_t byte2,
                     int state, counts *n)
{
    vf2_sound_dispatch_report report;
    vf2_m68k_bus bus;
    vf2_m68k_regs regs;
    uint32_t steps = 0u;
    vf2_status c;
    vf2_status s;
    size_t i;
    size_t r;

    board = base;
    (void)vf2_scsp_attach_sample_ram(&board.scsp, board.sound_ram,
                                     sizeof(board.sound_ram));
    board.sound_ram[VF2_SOUND_COMMAND_RING_BASE] = command;
    board.sound_ram[VF2_SOUND_COMMAND_RING_BASE + 1u] = payload;
    board.sound_ram[VF2_SOUND_COMMAND_RING_BASE + 2u] = byte2;
    board.sound_ram[VF2_SOUND_COMMAND_RING_BASE + 3u] = 0u;
    board.sound_ram[VF2_SOUND_COMMAND_COUNT] = 1u;
    board.sound_ram[VF2_SOUND_COMMAND_CURSOR] = 0u;
    board.sound_ram[VF2_SOUND_COMMAND_CURSOR + 1u] = 0u;
    for (r = 0u; r < 8u; ++r) {
        uint8_t *rec = board.sound_ram + VF2_SOUND_DESCRIPTOR_BASE +
                       r * VF2_SOUND_STREAM_DESCRIPTOR_BYTES;
        if ((state == 1 && r >= 1u && r <= 6u) ||
            (state == 2 && r == 0u)) {
            memset(rec, 0x5a, VF2_SOUND_STREAM_DESCRIPTOR_BYTES);
            rec[0] = 0x80u;
        }
    }
    memcpy(pre_ram, board.sound_ram, sizeof(pre_ram));
    memcpy(&pre_scsp, &board.scsp, sizeof(pre_scsp));
    memcpy(step_ram, pre_ram, sizeof(step_ram));
    memcpy(&step_scsp, &pre_scsp, sizeof(step_scsp));
    (void)vf2_scsp_attach_sample_ram(&step_scsp, step_ram,
                                     sizeof(step_ram));

    memset(&report, 0, sizeof(report));
    c = vf2_sound_board_dispatch_next(&board, &report);
    if (c != VF2_OK) {
        ++n->refused;
        /* 0x250E is the drain's own current-command latch, stored
         * before any handler runs (as the ROM does at 0x7C8). */
        board.sound_ram[VF2_SOUND_CURRENT_COMMAND] =
            pre_ram[VF2_SOUND_CURRENT_COMMAND];
        /* The original must fail at the same kind of read: the C
         * refuses only where the 68000 cannot finish the drain. */
        {
            vf2_m68k_bus rb;
            vf2_m68k_regs rr;
            uint32_t rs = 0u;
            vf2_status st;
            memset(&rb, 0, sizeof(rb));
            rb.ram = step_ram; rb.ram_size = sizeof(step_ram);
            rb.rom = rom; rb.rom_size = rom_size;
            rb.sample_rom = samples; rb.sample_rom_size = sample_size;
            rb.scsp = &step_scsp;
            vf2_m68k_regs_reset(&rr);
            rr.pc = UINT32_C(0x7a6); rr.a[4] = UINT32_C(0x2506);
            rr.a[5] = VF2_SCSP_CPU_BASE; rr.a[6] = UINT32_C(0x1000);
            rr.a[7] = UINT32_C(0x7f00);
            st = vf2_m68k_run(&rb, &rr, UINT32_C(0x265c), 0, 200000u, &rs);
            if (st == VF2_OK && rr.pc == UINT32_C(0x265c)) {
                fprintf(stderr, "a0: C refused but the 68000 finished "
                        "%02x %02x %02x state=%d\n", command, payload,
                        byte2, state);
                ++failures;
            } else if (rr.pc == UINT32_C(0x1e90)) {
                ++n->fault_max;
            } else if (rr.pc == UINT32_C(0x1e9e)) {
                ++n->fault_header;
            } else if (rr.pc == UINT32_C(0x1eb8)) {
                ++n->fault_stream;
            }
        }
        if (memcmp(board.sound_ram, pre_ram, sizeof(pre_ram)) != 0 ||
            memcmp(board.scsp.registers, pre_scsp.registers,
                   VF2_SCSP_REGISTER_BYTES) != 0) {
            size_t k = 0u;
            while (k < sizeof(pre_ram) && board.sound_ram[k] == pre_ram[k]) {
                ++k;
            }
            fprintf(stderr, "a0: refusal mutated %02x %02x %02x state=%d"
                    " addr=%05x\n", command, payload, byte2, state,
                    (unsigned)k);
            ++failures;
        }
        return;
    }
    ++n->dispatched;
    if (report.handler_address == UINT32_C(0x1eac)) {
        ++n->gated;
    } else if (report.handler_address == UINT32_C(0x1ed2)) {
        ++n->low;
    } else if (report.handler_address == UINT32_C(0x1f02)) {
        ++n->high;
        if (state == 1) {
            ++n->record7;
        }
    }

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
    s = vf2_m68k_run(&bus, &regs, UINT32_C(0x265c), 0, 200000u, &steps);
    if (s != VF2_OK || regs.pc != UINT32_C(0x265c)) {
        fprintf(stderr, "a0: stepper did not finish %02x %02x %02x state=%d"
                " status=%d pc=%05x\n", command, payload, byte2, state,
                (int)s, (unsigned)regs.pc);
        ++n->mismatched;
        ++failures;
        return;
    }
    for (i = 0u; i < VF2_SOUND_RAM_BYTES; ++i) {
        if (!skipped_byte(i) && board.sound_ram[i] != step_ram[i]) {
            if (n->mismatched < 8u) {
                fprintf(stderr, "a0: %02x %02x %02x state=%d "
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
        fprintf(stderr, "a0: SCSP differs %02x %02x %02x state=%d\n",
                command, payload, byte2, state);
        ++n->mismatched;
        ++failures;
    }
}

int main(int argc, char **argv)
{
    static const uint8_t byte2s[] = {
        0x00u, 0x01u, 0x02u, 0x0fu, 0x10u, 0x1fu, 0x20u,
        0x3fu, 0x7bu, 0x7cu, 0x7fu, 0x80u, 0xffu
    };
    uint8_t *rom = NULL;
    uint8_t *samples = NULL;
    size_t rom_size = 0u;
    size_t sample_size = 0u;
    counts n;
    unsigned cmd;
    unsigned payload;
    size_t b;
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
        fprintf(stderr, "a0-general: SKIP, sound ROM/sample bank absent\n");
        free(rom);
        free(samples);
        return 77;
    }
    if (vf2_sound_board_initialize(&base, rom, rom_size, samples,
                                   sample_size) != VF2_OK) {
        fprintf(stderr, "a0-general: board init failed\n");
        free(rom);
        free(samples);
        return 1;
    }
    memset(&n, 0, sizeof(n));
    for (state = 0; state < 3; ++state) {
        for (cmd = 0xa0u; cmd <= 0xafu; ++cmd) {
            for (payload = 0u; payload < 0x80u; ++payload) {
                for (b = 0u; b < sizeof(byte2s); ++b) {
                    run_case(rom, rom_size, samples, sample_size,
                             (uint8_t)cmd, (uint8_t)payload, byte2s[b],
                             state, &n);
                }
            }
        }
    }
    printf("a0-general: dispatched=%u (gated=%u low=%u high=%u record7=%u)"
           " refused=%u (68000 faults at 1e90=%u 1e9e=%u 1eb8=%u)"
           " mismatched=%u\n", n.dispatched, n.gated, n.low, n.high,
           n.record7, n.refused, n.fault_max, n.fault_header,
           n.fault_stream, n.mismatched);
    /* The sweep must actually reach both arms and the all-busy DBF
     * fall-through, or it proves nothing. */
    CHECK(n.low > 0u);
    CHECK(n.high > 0u);
    CHECK(n.record7 > 0u);
    CHECK(n.mismatched == 0u);
    CHECK(n.fault_max + n.fault_header + n.fault_stream == n.refused);
    free(rom);
    free(samples);
    if (failures == 0) {
        puts("a0-general: PASS");
    }
    return failures == 0 ? 0 : 1;
}
