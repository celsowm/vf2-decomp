#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "vf2/scsp.h"
#include "vf2/sound_board.h"
#include "vf2/status.h"

/* ROM-free original-shaped fixture for the AD 21 xx paths measured
 * from frame 342 (v0884: the A0 start is general; every A0 command
 * is matched against the 68000 by vf2_m68k_a0_general, and frame
 * 342 by vf2_m68k_frame342_dispatch_tests). No ROM is distributed
 * here: the bytes below are synthetic. */
static vf2_sound_board board;
static uint8_t fake_audio_rom[0x80000u];
static int failures;

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "ad21 guard line %u: %s\n", (unsigned)__LINE__, #x); \
    ++failures; } } while (0)

static void be32(size_t offset, uint32_t value)
{
    fake_audio_rom[offset] = (uint8_t)(value >> 24u);
    fake_audio_rom[offset + 1u] = (uint8_t)(value >> 16u);
    fake_audio_rom[offset + 2u] = (uint8_t)(value >> 8u);
    fake_audio_rom[offset + 3u] = (uint8_t)value;
}

static void setup(uint8_t third, uint8_t record_header)
{
    uint8_t *ring;
    memset(&board, 0, sizeof(board));
    memset(fake_audio_rom, 0, sizeof(fake_audio_rom));
    board.audio_rom = fake_audio_rom;
    board.audio_rom_size = sizeof(fake_audio_rom);
    vf2_scsp_initialize(&board.scsp);

    /* Actual original directory AD21 -> 0x6091A8;
     * row.max=0x007B, row[0] -> 0x60A6B2. */
    be32(0x8e12u + 0x21u * 4u, UINT32_C(0x6091a8));
    fake_audio_rom[0x91a8u] = 0x00u;
    fake_audio_rom[0x91a9u] = 0x7bu;
    be32(0x91aau, UINT32_C(0x60a6b2));
    fake_audio_rom[0xa6b2u] = record_header;
    be32(0xa6b6u, UINT32_C(0x60b000));
    be32(0x91aeu, UINT32_C(0x60a700));
    fake_audio_rom[0xa700u] = 0xcfu;
    be32(0x91b2u, UINT32_C(0x60a801));
    fake_audio_rom[0xa801u] = 0x10u;

    ring = board.sound_ram + VF2_SOUND_COMMAND_RING_BASE;
    ring[0] = 0xadu;
    ring[1] = 0x21u;
    ring[2] = third;
    board.sound_ram[VF2_SOUND_COMMAND_COUNT] = 1u;
    /* The original 0x7DC dispatcher scans *active command
     * descriptors* before switching by class. An all-zero test
     * board consumes every command as a no-op; frame 342 starts
     * with a live descriptor matching channel 0xD. Synthesize
     * precisely that prerequisite without staging any sample or
     * SCSP state. A0's own first-vacant stream descriptor bank
     * remains empty, as in the independently proven owner-ROM case. */
    {
        uint8_t *match = board.sound_ram +
            VF2_SOUND_COMMAND_DESCRIPTOR_BASE +
            13u * VF2_SOUND_COMMAND_DESCRIPTOR_BYTES;
        match[0] = 0x80u;
        match[1] = 0x0du;
    }
}

static void check_valid(void)
{
    vf2_sound_dispatch_report report = {0};
    vf2_status status;
    setup(0u, 0xcfu);
    status = vf2_sound_board_dispatch_next(&board, &report);
    CHECK(status == VF2_OK);
    CHECK(report.handled == 1);
    CHECK(report.handler_address == UINT32_C(0x1f02));
    CHECK(report.descriptors_updated == 1u);
    CHECK(board.sound_ram[VF2_SOUND_COMMAND_COUNT] == 0u);
    CHECK(board.sound_ram[VF2_SOUND_COMMAND_CURSOR] == 0u);
    CHECK(board.sound_ram[VF2_SOUND_COMMAND_CURSOR + 1u] == 4u);
}

static void check_neighbor(void)
{
    vf2_sound_dispatch_report report = {0};
    vf2_status status;
    const uint8_t *rec = board.sound_ram + VF2_SOUND_DESCRIPTOR_BASE +
                         VF2_SOUND_STREAM_DESCRIPTOR_BYTES;
    /* AD21 01: the next row entry, header bit7 set -> first free of
     * records 1..6 gets start + 1. */
    setup(1u, 0xcfu);
    status = vf2_sound_board_dispatch_next(&board, &report);
    CHECK(status == VF2_OK);
    CHECK(report.handler_address == UINT32_C(0x1f02));
    CHECK(rec[0] == 0x80u && rec[3] == 1u);
    CHECK(rec[4] == 0x00u && rec[5] == 0x60u && rec[6] == 0xa7u &&
          rec[7] == 0x01u);
    CHECK(board.sound_ram[VF2_SOUND_COMMAND_COUNT] == 0u);
}

static void check_low_header(void)
{
    vf2_sound_dispatch_report report = {0};
    vf2_status status;
    const uint8_t *rec = board.sound_ram + VF2_SOUND_DESCRIPTOR_BASE;
    /* Header bit7 clear -> record 0: 0x88, +4 = L(start + 4),
     * +8 = start + 8. */
    setup(0u, 0x4fu);
    status = vf2_sound_board_dispatch_next(&board, &report);
    CHECK(status == VF2_OK);
    CHECK(report.handler_address == UINT32_C(0x1ed2));
    CHECK(rec[0] == 0x88u && rec[3] == 1u);
    CHECK(rec[4] == 0x00u && rec[5] == 0x60u && rec[6] == 0xb0u &&
          rec[7] == 0x00u);
    CHECK(rec[8] == 0x00u && rec[9] == 0x60u && rec[10] == 0xa6u &&
          rec[11] == 0xbau);
    CHECK(board.sound_ram[VF2_SOUND_COMMAND_COUNT] == 0u);
}

static void check_odd_stream_held(void)
{
    vf2_sound_dispatch_report report = {0};
    vf2_status status;
    uint8_t before[0x100];
    /* AD21 02: odd low-header start -> MOVE.L from an odd address
     * (0x1EB8) is an address error; held, records untouched. */
    setup(2u, 0xcfu);
    memcpy(before, board.sound_ram + VF2_SOUND_DESCRIPTOR_BASE,
           sizeof(before));
    status = vf2_sound_board_dispatch_next(&board, &report);
    CHECK(status == VF2_ERROR_UNSUPPORTED);
    CHECK(report.handler_address == UINT32_C(0x1e98));
    CHECK(report.handled == 0);
    CHECK(board.sound_ram[VF2_SOUND_COMMAND_COUNT] == 1u);
    CHECK(memcmp(before, board.sound_ram + VF2_SOUND_DESCRIPTOR_BASE,
                 sizeof(before)) == 0);
}

int main(void)
{
    check_valid();
    check_neighbor();
    check_low_header();
    check_odd_stream_held();
    if (failures == 0) {
        puts("AD 21: high header, neighbor, low header and odd-stream guard PASS");
    }
    return failures != 0;
}
