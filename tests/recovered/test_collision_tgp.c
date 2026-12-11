/* Differential test for 0x22fbc -> 0x23070. The TGP is an external device
 * here: both machines get the same scripted coprocessor, which checks the
 * packet framing (Fn_sqr takes one argument, Fn_sinx/Fn_cosx two), logs every
 * word the CPU pushes and answers each complete packet with a reply derived
 * from its words. The replies are test data, not a claim about TGP maths;
 * the point is that the recovered block sends the same packets in the same
 * order and consumes the replies in the same registers and fields. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vf2/recovered/collision_tgp.h"
#include "vf2/native_runtime.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d case %u: %s\n", __LINE__, cases, #x); goto done; } } while (0)

typedef struct script_tgp {
    uint32_t log[64];
    unsigned logged, expected, have, pending;
    uint32_t packet[3], reply, mode;
} script_tgp;

static uint32_t mix(const uint32_t *words, unsigned count, uint32_t mode)
{
    uint32_t h = 2166136261u ^ mode;
    unsigned i;
    for (i = 0u; i < count; ++i) h = (h ^ words[i]) * 16777619u;
    /* Mode 1 answers with finite floats of either sign, mode 2 passes raw
     * bit patterns (NaNs and infinities included) straight through. */
    return mode == 1u ? (h & 0x80ffffffu) | 0x3c000000u : h;
}

static vf2_status tgp_write(void *ctx, uint32_t address, const void *source, size_t size)
{
    script_tgp *t = ctx;
    uint32_t v;
    if (address != 0x884000u || size != 4u || t->pending || t->logged >= 64u)
        return VF2_ERROR_INVALID_ARGUMENT;
    memcpy(&v, source, 4u);
    t->log[t->logged++] = v;
    if (t->have == 0u) {
        if (v == 0x0d001a1au) t->expected = 2u;
        else if (v == 0x12002424u || v == 0x12802525u) t->expected = 3u;
        else return VF2_ERROR_INVALID_ARGUMENT;
    }
    t->packet[t->have++] = v;
    if (t->have == t->expected) {
        t->reply = mix(t->packet, t->have, t->mode);
        t->pending = 1u;
        t->have = 0u;
    }
    return VF2_OK;
}

static vf2_status tgp_read(void *ctx, uint32_t address, void *destination, size_t size)
{
    script_tgp *t = ctx;
    if (address != 0x884000u || size != 4u || !t->pending) return VF2_ERROR_INVALID_ARGUMENT;
    memcpy(destination, &t->reply, 4u);
    t->pending = 0u;
    return VF2_OK;
}

static void setup(vf2_i960_cpu *cpu, uint32_t ip, uint32_t attacker, uint32_t defender)
{
    vf2_i960_cpu_reset(cpu, 0u, 0u, ip);
    cpu->registers[1] = 0x5ff780u; cpu->registers[31] = 0x5ff740u;
    (void)vf2_i960_cpu_enter_procedure(cpu, ip, 0x1000u);
    cpu->arithmetic_control = 0x104u; cpu->compare_result = VF2_I960_COMPARE_LESS;
    cpu->registers[VF2_I960_G0_REGISTER + 7u] = attacker;
    cpu->registers[VF2_I960_G0_REGISTER + 8u] = defender;
    cpu->registers[VF2_I960_G0_REGISTER + 11u] = 0x880000u;
    cpu->registers[VF2_I960_G0_REGISTER + 12u] = 0x4000u;
}

static int put8(vf2_model2a *a, vf2_model2a *b, uint32_t address, uint8_t v)
{
    return vf2_model2a_write(a, address, &v, 1u) == VF2_OK &&
           vf2_model2a_write(b, address, &v, 1u) == VF2_OK;
}

static int put16(vf2_model2a *a, vf2_model2a *b, uint32_t address, uint16_t v)
{
    const uint8_t h[2] = {(uint8_t)v, (uint8_t)(v >> 8u)};
    return vf2_model2a_write(a, address, h, 2u) == VF2_OK &&
           vf2_model2a_write(b, address, h, 2u) == VF2_OK;
}

static int put32(vf2_model2a *a, vf2_model2a *b, uint32_t address, uint32_t v)
{
    return vf2_model2a_write_u32(a, address, v) == VF2_OK &&
           vf2_model2a_write_u32(b, address, v) == VF2_OK;
}

static int same_script(const script_tgp *x, const script_tgp *y)
{
    return x->logged == y->logged && x->have == 0u && y->have == 0u &&
           !x->pending && !y->pending &&
           memcmp(x->log, y->log, x->logged * sizeof(x->log[0])) == 0;
}

int main(int argc, char **argv)
{
    vf2_model2a a = {0}, b = {0};
    script_tgp na = {0}, rb = {0};
    uint8_t *rom = NULL;
    size_t rs = 0u;
    unsigned cases = 0u, rejected = 0u, chained = 0u, side, i, j, k, mode, step;
    int result = EXIT_FAILURE;
    /* Defender distance at 0x5d8: around the 60.0 pivot, signs, tiny, huge. */
    const uint32_t positions[] = {
        0x42700000u, 0x42c80000u, 0x00000000u, 0x80000000u, 0xc2200000u, 0x3f800000u,
        0x447a0000u, 0x00000001u, 0x7f000000u, 0xc1200000u, 0x41f00000u, 0x42200000u};
    /* r9: the scaled factor from 0x22f28, including zero and subnormals. */
    const uint32_t factors[] = {0x3f800000u, 0x00000000u, 0x80000000u, 0x3f400000u,
                                0xc0000000u, 0x00000010u, 0x7f7fffffu, 0x41200000u};
    /* r6/r10: TGP angle words (opaque to the CPU here). */
    const uint32_t angles[] = {0u, 1u, 0x4000u, 0x8000u, 0xffffu, 0x7fffffffu, 0x80000000u, 0xffffffffu};
    /* Non-finite or zero-divisor inputs the recovery leaves to the original:
     * NaN and infinities in the distance, and a quotient that overflows. */
    const uint32_t refused[] = {0x7fc00000u, 0x7f800000u, 0xff800000u, 0x7f7fffffu};

    CHECK(argc == 2);
    CHECK(vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &rs) == VF2_OK);
    CHECK(vf2_model2a_initialize(&a) && vf2_model2a_initialize(&b));
    CHECK(vf2_model2a_attach_main_rom(&a, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_attach_main_rom(&b, rom, rs) == VF2_OK);
    CHECK(vf2_model2a_set_copro_callbacks(&a, tgp_read, tgp_write, &na) == VF2_OK);
    CHECK(vf2_model2a_set_copro_callbacks(&b, tgp_read, tgp_write, &rb) == VF2_OK);

    for (side = 0u; side < 2u; ++side)
    for (mode = 1u; mode < 3u; ++mode)
    for (i = 0u; i < sizeof(positions) / sizeof(positions[0]); ++i)
    for (j = 0u; j < sizeof(factors) / sizeof(factors[0]); ++j)
    for (k = 0u; k < sizeof(angles) / sizeof(angles[0]); ++k) {
        vf2_i960_cpu n, r;
        vf2_i960_snapshot_diff diff = {0};
        const uint32_t attacker = side ? 0x512980u : 0x510980u;
        const uint32_t defender = side ? 0x510980u : 0x512980u;
        vf2_status status;
        memset(&na, 0, sizeof(na)); memset(&rb, 0, sizeof(rb));
        na.mode = rb.mode = mode;
        CHECK(put32(&a, &b, defender + 0x5d8u, positions[i]));
        CHECK(put32(&a, &b, defender + 0x5e0u, 0x11111111u));
        CHECK(put32(&a, &b, defender + 0x5e4u, 0x22222222u));
        CHECK(put32(&a, &b, defender + 0x5e8u, 0x33333333u));
        setup(&n, 0x22fbcu, attacker, defender);
        n.registers[9] = factors[j];
        n.registers[6] = angles[k];
        n.registers[10] = angles[(k + i + 3u) % 8u];
        n.registers[3] = 0xdeadbeefu; n.registers[5] = 0x13579bdfu;
        n.registers[12] = 0x2468ace0u; n.registers[13] = 0x0badf00du;
        n.registers[15] = 0x5a5a5a5au;
        r = n;
        status = vf2_collision_tgp(&a, &n);
        if (status == VF2_ERROR_UNSUPPORTED) {
            CHECK(n.executed_instructions == 0u && na.logged == 0u);
            CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
            ++rejected;
            continue;
        }
        CHECK(status == VF2_OK);
        for (step = 0u; step < 48u && r.ip != 0x23070u; ++step)
            CHECK(vf2_i960_step(&r, &b, NULL) == VF2_OK);
        CHECK(r.ip == 0x23070u && n.ip == r.ip && n.local_frame_depth == 1u);
        CHECK(r.executed_instructions == n.executed_instructions && n.executed_instructions == 37u);
        CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(na.logged == 14u && same_script(&na, &rb));
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
        ++cases;
    }

    /* Inputs whose float steps are non-finite or divide by zero. */
    for (i = 0u; i < sizeof(refused) / sizeof(refused[0]); ++i) {
        vf2_i960_cpu n, r;
        vf2_i960_snapshot_diff diff = {0};
        memset(&na, 0, sizeof(na));
        CHECK(put32(&a, &b, 0x512980u + 0x5d8u, i < 3u ? refused[i] : 0xc21c0000u));
        setup(&n, 0x22fbcu, 0x510980u, 0x512980u);
        n.registers[9] = i < 3u ? 0x3f800000u : refused[i];
        r = n;
        CHECK(vf2_collision_tgp(&a, &n) == VF2_ERROR_UNSUPPORTED);
        CHECK(n.executed_instructions == 0u && na.logged == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
        ++rejected;
    }
    /* Unmeasured FIFO address and non-fighter roles. */
    for (i = 0u; i < 3u; ++i) {
        vf2_i960_cpu n, r;
        vf2_i960_snapshot_diff diff = {0};
        memset(&na, 0, sizeof(na));
        CHECK(put32(&a, &b, 0x512980u + 0x5d8u, 0x42c80000u));
        setup(&n, 0x22fbcu, i == 1u ? 0x510000u : 0x510980u, 0x512980u);
        if (i == 0u) n.registers[VF2_I960_G0_REGISTER + 12u] = 0x4004u;
        if (i == 2u) n.registers[VF2_I960_G0_REGISTER + 8u] = 0x510980u;
        r = n;
        CHECK(vf2_collision_tgp(&a, &n) == VF2_ERROR_UNSUPPORTED);
        CHECK(n.executed_instructions == 0u && na.logged == 0u);
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
        ++rejected;
    }

    /* Through the dispatcher: 0x22f28 -> 0x22fbc -> 0x23070 -> return, with
     * the 0x500028 gate at zero so the tail returns without a damage call. */
    CHECK(put32(&a, &b, 0x50016cu, 0x599000u));
    CHECK(put16(&a, &b, 0x500028u, 0u));
    for (side = 0u; side < 2u; ++side)
    for (i = 0u; i < 6u; ++i)
    for (k = 0u; k < 4u; ++k) {
        vf2_i960_cpu n, r;
        vf2_native_runtime_state state = {0};
        vf2_native_runtime_step_report report = {0};
        vf2_i960_snapshot_diff diff = {0};
        const uint32_t attacker = side ? 0x512980u : 0x510980u;
        const uint32_t defender = side ? 0x510980u : 0x512980u;
        memset(&na, 0, sizeof(na)); memset(&rb, 0, sizeof(rb));
        na.mode = rb.mode = 1u + (k & 1u);
        CHECK(put8(&a, &b, 0x599000u + 0x3351u, (uint8_t)((k & 2u) ? 0x40u : 0u)));
        CHECK(put8(&a, &b, defender + 0x6d8u, 0u));
        CHECK(put8(&a, &b, attacker + 0x1b1u, 4u));
        CHECK(put8(&a, &b, attacker + 0x1b0u, 4u));
        CHECK(put16(&a, &b, 0x50a0b0u, (uint16_t)(k * 3u)));
        CHECK(put32(&a, &b, 0x50a0a8u, 0x3f400000u));
        CHECK(put8(&a, &b, defender + 0x6d9u, (uint8_t)(2u + i)));
        CHECK(put8(&a, &b, 0x50a16eu, 1u));
        CHECK(put16(&a, &b, 0x50a14eu, 3u));
        CHECK(put16(&a, &b, 0x50a170u, 0u));
        CHECK(put16(&a, &b, 0x50a0b4u, 0x7fffu));
        CHECK(put32(&a, &b, defender + 0x5d8u, positions[i]));
        setup(&n, 0x22f28u, attacker, defender);
        n.registers[6] = 0x100u + i * 0x40u;
        n.registers[9] = factors[(i + k) % 4u];
        n.registers[10] = angles[k];
        r = n;
        CHECK(vf2_native_runtime_step(&a, &n, &state, &report) == VF2_OK && n.ip == 0x22fbcu);
        CHECK(vf2_native_runtime_step(&a, &n, &state, &report) == VF2_OK && n.ip == 0x23070u);
        CHECK(report.kind == VF2_NATIVE_RUNTIME_STEP_STATE_BLOCK && report.entry_address == 0x22fbcu);
        CHECK(vf2_native_runtime_step(&a, &n, &state, &report) == VF2_OK && n.ip == 0x1000u);
        CHECK(n.local_frame_depth == 0u && state.blocks_executed == 3u);
        CHECK(state.recovered_instruction_count == n.executed_instructions);
        for (step = 0u; step < 128u && r.local_frame_depth != 0u; ++step)
            CHECK(vf2_i960_step(&r, &b, NULL) == VF2_OK);
        CHECK(r.ip == 0x1000u && r.executed_instructions == n.executed_instructions);
        CHECK(n.interpreted_instructions == 0u && n.lifted_instructions == 0u);
        CHECK(na.logged == 14u && same_script(&na, &rb));
        CHECK(vf2_i960_compare_live_state(&r, &b, &n, &a, &diff) == VF2_OK && diff.equal);
        ++chained; ++cases;
    }

    CHECK(chained == 48u && cases > 2000u);
    printf("%u differential cases (%u via dispatcher), %u unchanged rejections, 14 TGP words each\n",
           cases, chained, rejected);
    result = EXIT_SUCCESS;
done:
    vf2_model2a_shutdown(&a); vf2_model2a_shutdown(&b);
    free(rom);
    return result;
}
