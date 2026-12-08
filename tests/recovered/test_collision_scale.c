#include <stdio.h>
#include <stdlib.h>
#include "vf2/recovered/collision_scale.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d case %u: %s\n", __LINE__, cases, #x); goto done; } } while (0)
static void setup(vf2_i960_cpu *cpu, uint32_t entry)
{
    vf2_i960_cpu_reset(cpu, 0u, 0u, entry);
    cpu->registers[1] = 0x5ff780u; cpu->registers[31] = 0x5ff740u;
    (void)vf2_i960_cpu_enter_procedure(cpu, entry, 0x1000u);
    cpu->arithmetic_control = 0x104u; cpu->compare_result = VF2_I960_COMPARE_LESS;
}
int main(int argc, char **argv)
{
    vf2_model2a a = {0}, b = {0};
    uint8_t *rom = NULL, *data = NULL;
    size_t rs = 0u, ds = 0u;
    unsigned cases = 0u, hit = 0u, miss = 0u, rejected = 0u, i, j, k, mode, side, step;
    int result = EXIT_FAILURE;
    const uint32_t floats[] = {0u, 0x80000000u, 1u, 0x80000001u, 0x3f000000u, 0xbf800000u, 0x3f800001u, 0x7f7fffffu};
    const uint16_t halves[] = {0u, 1u, 0x7fffu, 0x8000u, 0xffffu};
    const uint32_t modes[] = {0u, 2u, 3u, 4u, 0xffffffffu};
    CHECK(argc == 2);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &rs) == VF2_OK);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAIN_DATA, &data, &ds) == VF2_OK);
    CHECK(vf2_model2a_initialize(&a) && vf2_model2a_initialize(&b));
    CHECK(vf2_model2a_attach_main_rom(&a, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&b, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&a, data, ds) == VF2_OK);
    CHECK(vf2_model2a_attach_main_data(&b, data, ds) == VF2_OK);
    /* Discover actual type-17 records with the original executor. */
    for (i = 0u; i < 8192u; ++i) {
        vf2_i960_cpu lookup;
        uint32_t ptr;
        CHECK(vf2_model2a_read_u32(&b, 0x0200d34cu + i * 4u, &ptr) == VF2_OK);
        if (ptr < VF2_MAIN_DATA_BASE || ptr >= VF2_MAIN_DATA_BASE + VF2_MAIN_DATA_PRIMARY_SIZE - 8u) continue;
        setup(&lookup, 0x1ab34u);
        lookup.registers[16] = i; lookup.registers[17] = 17u;
        for (step = 0u; step < 240u && lookup.ip != 0x1000u; ++step)
            if (vf2_i960_step(&lookup, &b, NULL) != VF2_OK) break;
        if (lookup.ip != 0x1000u || lookup.registers[16] == 0u) continue;
        for (j = 0u; j < sizeof(floats)/sizeof(floats[0]); ++j) {
            vf2_i960_cpu n, r;
            vf2_i960_snapshot_diff diff = {0};
            setup(&n, 0x22e98u);
            n.registers[16] = lookup.registers[16]; n.registers[9] = floats[j]; r = n;
            CHECK(vf2_collision_scale(&a, &n) == VF2_OK);
            for (step = 0u; step < 17u; ++step) CHECK(vf2_i960_step(&r, &b, NULL) == VF2_OK);
            CHECK(r.ip == 0x22fbcu && n.ip == r.ip && n.local_frame_depth == 1u);
            CHECK(r.executed_instructions == n.executed_instructions && n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
            CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
            ++hit; ++cases;
        }
    }
    for (side = 0u; side < 2u; ++side)
    for (mode = 0u; mode < 2u; ++mode)
    for (i = 0u; i < sizeof(modes)/sizeof(modes[0]); ++i)
    for (j = 0u; j < sizeof(floats)/sizeof(floats[0]); ++j)
    for (k = 0u; k < sizeof(halves)/sizeof(halves[0]); ++k) {
        vf2_i960_cpu n, r;
        vf2_i960_snapshot_diff diff = {0};
        const uint32_t base = 0x50a800u + side * 0x1fe0u;
        const uint32_t fighter = side ? 0x512980u : 0x510980u;
        const uint32_t slot = mode * 2u + (modes[i] == 3u ? 1u : 0u);
        const uint8_t h[] = {(uint8_t)halves[k], (uint8_t)(halves[k] >> 8u)};
        CHECK(vf2_model2a_write_u32(&a, fighter + 0x1a4u, mode << 4u) == VF2_OK);
        CHECK(vf2_model2a_write_u32(&b, fighter + 0x1a4u, mode << 4u) == VF2_OK);
        CHECK(vf2_model2a_write(&a, base + 0x18u + slot * 2u, h, 2u) == VF2_OK);
        CHECK(vf2_model2a_write(&b, base + 0x18u + slot * 2u, h, 2u) == VF2_OK);
        CHECK(vf2_model2a_write_u32(&a, base + 8u + slot * 4u, floats[(j+k)%8u]) == VF2_OK);
        CHECK(vf2_model2a_write_u32(&b, base + 8u + slot * 4u, floats[(j+k)%8u]) == VF2_OK);
        setup(&n, 0x22edcu);
        n.registers[7] = base; n.registers[8] = modes[i]; n.registers[9] = floats[j]; n.registers[24] = fighter; r = n;
        CHECK(vf2_collision_scale(&a, &n) == VF2_OK);
        for (step = 0u; step < 8u && r.ip != 0x22f28u; ++step) CHECK(vf2_i960_step(&r, &b, NULL) == VF2_OK);
        CHECK(r.ip == 0x22f28u && n.ip == r.ip && n.local_frame_depth == 1u);
        CHECK(r.executed_instructions == n.executed_instructions && n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
        ++miss; ++cases;
    }
    for (i = 0u; i < 3u; ++i) {
        vf2_i960_cpu n, r;
        vf2_i960_snapshot_diff diff = {0};
        setup(&n, i == 0u ? 0x22e98u : 0x22edcu);
        n.registers[7] = i == 1u ? 0x50a801u : 0x50a800u;
        n.registers[24] = 0x510980u; n.registers[9] = 0x7fc00000u; r = n;
        CHECK(vf2_collision_scale(&a, &n) == VF2_ERROR_UNSUPPORTED);
        CHECK(n.executed_instructions == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
        ++rejected;
    }
    CHECK(hit > 0u && miss > 0u);
    printf("%u differential cases (%u hits, %u misses), %u unchanged rejections\n", cases, hit, miss, rejected);
    result = EXIT_SUCCESS;
done:
    vf2_model2a_shutdown(&a); vf2_model2a_shutdown(&b);
    free(rom); free(data);
    return result;
}
