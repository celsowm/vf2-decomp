/* ROM differential for result animation selection and replay record restore.
 * The fixtures create only work RAM and an entered scheduler frame. No
 * snapshots, captured pose data, or ROM contents are required in the tree. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "vf2/native_differential.h"
#include "vf2/rom.h"
#include "vf2/tgp_fighter_device.h"

enum {
    FIGHTER_A = 0x510980u, FIGHTER_B = 0x512980u,
    CAMERA = 0x515400u, REPLAY = 0x515d00u, SIDE = 0x510180u,
    RECORD = 0x535000u, RETURN = 0x10dccu
};

struct result_case {
    uint32_t entry;
    uint32_t condition;
    uint32_t state;
    uint32_t flags;
    uint16_t previous;
    uint16_t elapsed;
    uint32_t buttons;
    uint8_t winner;
    uint8_t previews;
};

static vf2_status write_byte(vf2_model2a *m, uint32_t address, uint8_t value)
{
    return vf2_model2a_write(m, address, &value, sizeof(value));
}

static int seed(vf2_model2a *m, vf2_i960_cpu *cpu, const struct result_case *c)
{
    const int wrapper_child = c->entry == 0x1ab74u || c->entry == 0x1abf8u || c->entry == 0x1442cu;
    const int first = c->entry == 0x3b038u || c->entry == 0x3aed0u || c->entry == 0x1442cu;
    const uint32_t player = first ? FIGHTER_A : FIGHTER_B;
    uint32_t i;

    vf2_i960_cpu_reset(cpu, 0u, 0u, 0x1000u);
    cpu->registers[1] = 0x5ff400u;
    cpu->registers[29] = (c->entry == 0x3aadcu || c->entry == 0x3a824u) ? REPLAY :
                         c->entry == 0x2b260u ? 0x515b00u :
                         wrapper_child ? player : SIDE;
    if (vf2_i960_cpu_enter_procedure(cpu, 0x10d54u, 0xa014u) != VF2_OK)
        return 0;
    if (c->entry == 0x1a1e4u || c->entry == 0x26ef0u || c->entry == 0x27130u) {
        cpu->registers[29] = REPLAY;
        cpu->registers[23] = player;
        cpu->registers[16] = c->condition;
        cpu->registers[30] = 0x3a974u;
        if (vf2_i960_cpu_enter_procedure(cpu, 0x3a824u, RETURN) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(cpu, c->entry, c->entry == 0x1a1e4u ? 0x3aeb8u :
                                         c->entry == 0x26ef0u ? 0x3aebcu : 0x3aec0u) != VF2_OK)
            return 0;
    } else if (c->entry == 0x19ef8u) {
        cpu->registers[29] = player;
        cpu->registers[23] = player;
        cpu->registers[24] = first ? FIGHTER_B : FIGHTER_A;
        cpu->registers[16] = c->condition;
        if (vf2_i960_cpu_enter_procedure(cpu, 0x142f4u, RETURN) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(cpu, 0x1499cu, 0x143f8u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(cpu, c->entry, 0x14be0u) != VF2_OK)
            return 0;
    } else if (wrapper_child) {
        cpu->registers[23] = player;
        cpu->registers[24] = first ? FIGHTER_B : FIGHTER_A;
        const uint32_t ret = c->entry == 0x1442cu ? 0x1438cu : 0x14400u;
        if (vf2_i960_cpu_enter_procedure(cpu, 0x142f4u, RETURN) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(cpu, c->entry, ret) != VF2_OK)
            return 0;
    } else if (vf2_i960_cpu_enter_procedure(cpu, c->entry, RETURN) != VF2_OK) {
        return 0;
    }
#define WORD(a,v) if (vf2_model2a_write_u32(m, (a), (v)) != VF2_OK) return 0
#define BYTE(a,v) if (write_byte(m, (a), (v)) != VF2_OK) return 0
    WORD(0x500804u, FIGHTER_A);
    WORD(0x500808u, FIGHTER_B);
    WORD(0x500814u, CAMERA);
    WORD(0x500860u, REPLAY);
    BYTE(0x500054u, 2u);
    BYTE(0x500030u, 17u);
    BYTE(0x500065u, c->winner);
    BYTE(0x500050u, (uint8_t)c->condition);
    BYTE(0x500090u, 96u);
    WORD(0x500068u, c->condition == 2u ? 2u : 0u);
    WORD(0x5000a0u, 45u);
    WORD(0x500028u, (uint32_t)c->elapsed << 6u);
    WORD(0x500700u, c->buttons);
    BYTE(player + 4u, (uint8_t)!first);
    BYTE(player + 0x1b1u, 3u);
    WORD(player, c->flags);
    WORD(player + 0x1a4u, c->state);
    WORD(player + 0x1acu, c->previous);
    WORD(REPLAY + 0x6cu, 5u);
    WORD(REPLAY + 0x70u, 1u);
    WORD(REPLAY + 0x80u, c->previews);
    for (i = 0u; i < 2u; ++i) {
        const uint32_t row = RECORD + 0x60u + i * 0x30u;
        WORD(row + 0x04u, 0x3f800000u + i);
        WORD(row + 0x08u, 0x40000000u + i);
        WORD(row + 0x0cu, 0x40400000u + i);
        WORD(row + 0x20u, 0xffffu);
        WORD(row + 0x24u, 19u);
    }
    if (c->entry == 0x1a1e4u) {
        WORD(0x50016cu, 0x510080u);
        WORD(player + 0x830u, 0x3f800000u);
        WORD(player + 0x828u, 0x01000000u);
        WORD(player + 0x804u, 0x12345678u);
    }
    if (c->entry == 0x19ef8u) {
        WORD(0x50016cu, 0x510080u);
        WORD(player + 0xbd8u, 0x520000u);
    }
    if (c->entry == 0x26ef0u) {
        WORD(player + 0x1a8u, c->condition);
        WORD(player + 0xbd8u, 0x520000u);
    }
    if (c->entry == 0x27130u) {
        BYTE(0x508008u, (uint8_t)c->condition);
        WORD(player + 0x800u, c->elapsed);
        WORD(player + 0xc30u, c->previous);
        WORD(player + 0xbdeu, 0x1234u);
    }
    if (c->entry == 0x3a824u) {
        const uint32_t source = 0x510080u;
        const uint32_t newest = c->condition == 0u ? 8u : 0u;
        const uint32_t marker = c->condition == 0u ? 6u : 0xa8u;
        BYTE(0x500030u, 15u);
        BYTE(0x50004du, c->winner);
        WORD(0x50085cu, source);
        WORD(source + 0x6cu, newest);
        WORD(REPLAY + 0x7cu, newest);
        WORD(RECORD + marker * 0x60u + 0x10u + (c->winner == 0u ? 0x30u : 0u),
             0x4000u);
        if (c->condition == 1u) {
            /* The stop marker and cursor both wrap around the ring. */
            WORD(RECORD + 0xa9u * 0x60u + 0x20u + 0x30u, 0x01880000u);
        }
    }
    if (c->entry == 0x3aadcu) {
        const uint32_t row = RECORD + 0x60u;
        BYTE(0x500030u, 15u);
        BYTE(0x50004cu, c->winner);
        WORD(0x500704u, c->buttons);
        WORD(0x508000u, c->condition == 1u ? 0x20u : 0u);
        WORD(REPLAY, 0x80000000u);
        WORD(REPLAY + 0x6cu, 1u);
        WORD(REPLAY + 0x70u, c->condition == 2u ? 2u : 55u);
        if (c->condition >= 4u) {
            WORD(0x500068u, 0x20000u);
            WORD(0x500092u, 1u);
            WORD(FIGHTER_A + 0x1a8u, 0x001302e2u);
            WORD(FIGHTER_A + 0x18u, 0x40400000u);
            WORD(row + 0x20u, c->condition == 4u ? 0x02e20003u : 0x02010003u);
        } else if (c->condition == 3u) {
            WORD(row + 0x14u, 0x00201002u);
        }
    }
    if (c->entry == 0x1ab74u) {
        WORD(player + 0x1a8u, (uint32_t)c->elapsed << 16 | 0x18au);
        WORD(player + 0x800u, 49u);  /* duration 49; no successor action */
        WORD(player + 0xbd8u, 0x5207c8u);
    }
    if (c->entry == 0x2b260u) {
        BYTE(0x500030u, c->condition == 0u ? 3u : c->condition <= 3u ? 7u : 17u);
        WORD(0x50016cu, 0x510080u);
        WORD(0x500070u, c->buttons);
        BYTE(0x500052u, c->previews);
        WORD(0x500048u, c->condition | 17u << 16);
        BYTE(0x50004cu, c->winner);
        BYTE(0x50004du, c->winner);
        BYTE(0x50004eu, (uint8_t)c->state);
        BYTE(0x500050u, (uint8_t)c->state);
    }
    if (c->entry == 0x1442cu) {
        BYTE(FIGHTER_A + 0x197u, (uint8_t)c->condition);
        BYTE(FIGHTER_B + 0x197u, (uint8_t)c->state);
        BYTE(FIGHTER_B + 0x19fu, (uint8_t)c->previous);
        WORD(FIGHTER_A + 0x198u, c->buttons);
        WORD(FIGHTER_B, c->flags);
    }
    if (c->entry == 0x1abf8u) {
        WORD(player + 0x1a8u, (uint32_t)c->elapsed << 16 | 0x188u);
        WORD(player + 0x82cu, RECORD + 0x400u);
        if (c->previews == 1u) {
            WORD(RECORD + 0x400u, 0x00001e01u);
        } else if (c->previews == 2u) {
            /* Two authored ramps due at once, one live and one expired. */
            WORD(RECORD + 0x400u, 0x00000112u);
            WORD(RECORD + 0x404u, 0x12000a1fu);
            WORD(RECORD + 0x408u, 0x17010001u);
            WORD(RECORD + 0x40cu, 0x00000001u);
        } else if (c->previews == 3u) {
            WORD(RECORD + 0x400u, 0x5f000204u);
            WORD(RECORD + 0x404u, 0x00009e13u);
        }
        BYTE(player + 0xa00u, (uint8_t)c->condition);
        WORD(player + 0x804u, 0x8100u);
        WORD(player + 0x808u, 0x00050003u);
        WORD(player + 0x80cu, 6u);
        WORD(player + 0x850u, 6u);
        WORD(player + 0x6c4u, 0x00020001u);
        WORD(player + 0x6c8u, 0x00020003u);
    }
#undef BYTE
#undef WORD
    return 1;
}

static int run_case(const uint8_t *rom, size_t rom_size,
                    const uint8_t *data, size_t data_size,
                    const struct result_case *test)
{
    vf2_model2a m[2] = {0};
    vf2_i960_cpu cpu[2];
    vf2_native_runtime_state state;
    vf2_native_differential_report report = {0};
    vf2_status status = VF2_ERROR_INVALID_ARGUMENT;
    int result = 0;
    const uint32_t stop = test->entry == 0x1ab74u ? 0x28918u :
                          test->entry == 0x1442cu ? 0x1438cu :
                          test->entry == 0x1a1e4u ? 0x3aeb8u :
                          test->entry == 0x26ef0u ? 0x3aebcu :
                          test->entry == 0x27130u ? 0x3aec0u :
                          test->entry == 0x19ef8u ? 0x14be0u :
                          test->entry == 0x3a824u && test->condition == 1u ? 0x3a90cu :
                          test->entry == 0x1abf8u ? 0x14400u :
                          test->entry == 0x3aadcu && test->condition >= 4u ? 0x3aec4u : RETURN;

    if (vf2_native_runtime_initialize(&state, 4u) != VF2_OK)
        return 0;
    state.split_stage_two_wrapper = 1;
    for (unsigned i = 0u; i < 2u; ++i) {
        if (!vf2_model2a_initialize(&m[i]) ||
            vf2_model2a_attach_main_rom(&m[i], rom, rom_size) != VF2_OK ||
            vf2_model2a_attach_main_data(&m[i], data, data_size) != VF2_OK ||
            !seed(&m[i], &cpu[i], test))
            goto done;
    }
    cpu[1].forbid_interpreter = true;
    status = vf2_native_differential_run_until(&m[0], &cpu[0], &m[1], &cpu[1],
                                               &state, stop, 20u, &report);
    result = status == VF2_OK && report.diff.equal && cpu[1].interpreted_instructions == 0u &&
             report.reference_instructions_executed == report.native_recovered_instructions;
done:
    if (!result)
        fprintf(stderr, "result pose %x state=%x condition=%x buttons=%x: %d, %x/%x, %s+%zx, %llx/%llx\n",
                test->entry, test->state, test->condition, test->buttons, status,
                report.final_reference_address, report.final_native_address,
                report.diff.component, report.diff.first_offset,
                (unsigned long long)report.diff.expected_value,
                (unsigned long long)report.diff.actual_value);
    for (unsigned i = 0u; i < 2u; ++i) vf2_model2a_shutdown(&m[i]);
    return result;
}

struct orbit_case {
    uint8_t mode, side, choice, type, profile;
    uint32_t flags, loser_pose, loser_action, radius;
};

static int seed_orbit(vf2_model2a *m, vf2_i960_cpu *cpu, const struct orbit_case *c)
{
    vf2_i960_cpu_reset(cpu, 0u, 0u, 0x1000u);
    cpu->registers[1] = 0x5ff400u;
    cpu->registers[29] = CAMERA;
    if (vf2_i960_cpu_enter_procedure(cpu, 0x10d54u, 0xa014u) != VF2_OK ||
        vf2_i960_cpu_enter_procedure(cpu, 0x1d458u, RETURN) != VF2_OK)
        return 0;
#define WORD(a,v) if (vf2_model2a_write_u32(m, (a), (v)) != VF2_OK) return 0
#define BYTE(a,v) if (write_byte(m, (a), (v)) != VF2_OK) return 0
    BYTE(0x500030u, c->mode >= 15u ? 5u : c->mode == 1u ? 7u : c->mode == 3u ? 15u : 17u);
    BYTE(0x500054u, 2u);
    BYTE(0x500064u, c->profile);
    BYTE(0x50004cu, c->side);
    BYTE(0x50004eu, c->choice);
    WORD(0x500804u, FIGHTER_A);
    WORD(0x500808u, FIGHTER_B);
    WORD(0x500814u, CAMERA);
    WORD(0x500860u, REPLAY);
    WORD(CAMERA, c->flags);
    BYTE(CAMERA + 0x40u, c->mode);
    WORD(CAMERA + 0x18u, 0x3f800000u);
    WORD(CAMERA + 0x1cu, 0x3f000000u);
    WORD(CAMERA + 0x20u, 0x40400000u);
    WORD(REPLAY + 0x54u, 0x3f000000u);
    WORD(REPLAY + 0x68u, c->radius);
    WORD(REPLAY + 0x74u, FIGHTER_A);
    WORD(REPLAY + 0x78u, FIGHTER_B);
    BYTE(FIGHTER_B + 4u, 1u);
    WORD(FIGHTER_A, c->mode == 1u ? c->loser_pose : 0u);
    WORD(FIGHTER_B + 0x1acu, c->loser_pose);
    WORD(FIGHTER_B + 0x1a4u, c->loser_action);
    for (unsigned side = 0u; side < 2u; ++side) {
        const uint32_t p = side == 0u ? FIGHTER_A : FIGHTER_B;
        BYTE(p + 0x1b1u, c->type);
        BYTE(p + 0x27u, 0x29u);
        WORD(p + 0x20cu, side == 0u ? 0x3e800000u : 0xbe800000u);
        WORD(p + 0x210u, 0x3fa00000u);
        WORD(p + 0x214u, 0x3f800000u);
        WORD(p + 0x260u, 0x3f000000u);
        WORD(p + 0x264u, 0x40000000u);
        WORD(p + 0x268u, 0x40200000u);
    }
    if (c->mode >= 15u) {
        const uint32_t keys = 0x535800u;
        WORD(CAMERA + 0x210u, keys);
        WORD(CAMERA + 0x214u, 0x40400000u);
        WORD(CAMERA + 0x230u, 0x42000000u);
        BYTE(CAMERA + 6u, c->choice);
        for (unsigned k = 0u; k < 3u; ++k) {
            const uint32_t key = keys + 32u * k;
            WORD(key + 0x00u, 0x3f800000u + (k << 22));
            WORD(key + 0x04u, 0x40000000u);
            WORD(key + 0x08u, 0x40400000u);
            WORD(key + 0x0cu, 0x3f800000u);
            WORD(key + 0x10u, 0x3f800000u);
            WORD(key + 0x14u, 0u);
            WORD(key + 0x1cu, (k == 2u ? 0u : 2u << 16) | (32u * k));
        }
    }
#undef WORD
#undef BYTE
    return 1;
}

static int run_orbit(const uint8_t *rom, size_t rom_size, const uint8_t *tables,
                     size_t tables_size, const struct orbit_case *test)
{
    vf2_model2a m[2] = {0};
    vf2_i960_cpu cpu[2];
    vf2_tgp tgp[2];
    vf2_tgp_fighter_device device[2];
    vf2_native_runtime_state state;
    vf2_native_differential_report report = {0};
    vf2_status status = VF2_ERROR_INVALID_ARGUMENT;
    int result = 0;

    if (vf2_native_runtime_initialize(&state, 4u) != VF2_OK)
        return 0;
    state.split_stage_two_wrapper = 1;
    for (unsigned i = 0u; i < 2u; ++i) {
        if (!vf2_model2a_initialize(&m[i]) ||
            vf2_model2a_attach_main_rom(&m[i], rom, rom_size) != VF2_OK ||
            vf2_tgp_initialize(&tgp[i], tables, tables_size, NULL, 0u) != VF2_OK ||
            vf2_tgp_fighter_attach(&device[i], &m[i], &tgp[i]) != VF2_OK ||
            !seed_orbit(&m[i], &cpu[i], test))
            goto done;
    }
    cpu[1].forbid_interpreter = true;
    status = vf2_native_differential_run_until(&m[0], &cpu[0], &m[1], &cpu[1],
                                               &state, 0x1d4d8u, 1u, &report);
    result = status == VF2_OK && report.diff.equal && cpu[1].interpreted_instructions == 0u &&
             report.reference_instructions_executed == report.native_recovered_instructions &&
             device[0].commands == device[1].commands;
done:
    if (!result)
        fprintf(stderr, "result camera %u type=%u side=%u/%u flags=%x: %d, %s+%zx, %llx/%llx, counts=%llu/%llu\n",
                test->mode, test->type, test->side, test->choice, test->flags, status,
                report.diff.component, report.diff.first_offset,
                (unsigned long long)report.diff.expected_value,
                (unsigned long long)report.diff.actual_value,
                (unsigned long long)report.reference_instructions_executed,
                (unsigned long long)report.native_recovered_instructions);
    for (unsigned i = 0u; i < 2u; ++i) vf2_model2a_shutdown(&m[i]);
    return result;
}

/* Synthetic ROM-backed differential for a linear or Hermite key channel,
 * followed by constant channels with distinct values for the mirror swaps. */
static int run_curve(const uint8_t *rom, size_t rom_size, const uint8_t *tables,
                     size_t tables_size, unsigned mode, unsigned frame, int mirrored)
{
    enum { table = 0x520000, values = 0x531000, counts = 0x532000, times = 0x533000 };
    vf2_model2a m[2] = {0};
    vf2_i960_cpu cpu[2];
    vf2_tgp tgp[2];
    vf2_tgp_fighter_device device[2];
    vf2_native_runtime_state state;
    vf2_native_differential_report report = {0};
    vf2_status status = VF2_ERROR_INVALID_ARGUMENT;
    int result = 0;
    const unsigned key_words = mode == 5u ? 2u : 6u;

    if (vf2_native_runtime_initialize(&state, 4u) != VF2_OK) return 0;
    state.split_stage_two_wrapper = 1;
    for (unsigned i = 0u; i < 2u; ++i) {
        if (!vf2_model2a_initialize(&m[i]) ||
            vf2_model2a_attach_main_rom(&m[i], rom, rom_size) != VF2_OK ||
            vf2_tgp_initialize(&tgp[i], tables, tables_size, NULL, 0u) != VF2_OK ||
            vf2_tgp_fighter_attach(&device[i], &m[i], &tgp[i]) != VF2_OK)
            goto done;
        vf2_i960_cpu_reset(&cpu[i], 0u, 0u, 0x1000u);
        cpu[i].registers[1] = 0x5ff400u;
        cpu[i].registers[21] = table + 0x690u;
        cpu[i].registers[22] = frame;
        cpu[i].registers[23] = FIGHTER_A;
        cpu[i].registers[27] = 0x884000u;
        cpu[i].registers[29] = FIGHTER_A;
        if (vf2_i960_cpu_enter_procedure(&cpu[i], 0x10d54u, 0xa014u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x142f4u, RETURN) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x1ab74u, 0x14400u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x27ce0u, 0x1abf8u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x28184u, 0x27d04u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x28918u, 0x28274u) != VF2_OK)
            goto done;
#define WORD(a,v) if (vf2_model2a_write_u32(&m[i], (a), (v)) != VF2_OK) goto done
#define BYTE(a,v) if (write_byte(&m[i], (a), (v)) != VF2_OK) goto done
        BYTE(0x500030u, 17u);
        BYTE(0x500054u, 2u);
        WORD(0x500804u, FIGHTER_A);
        WORD(0x500808u, FIGHTER_B);
        WORD(FIGHTER_A, mirrored ? 0x40u : 0u);
        WORD(FIGHTER_A + 0xbd8u, table);
        WORD(table + 0x780u, values);
        WORD(table + 0x784u, counts);
        WORD(table + 0x788u, times);
        BYTE(counts, 2u);
        WORD(times, 0x3f800000u);
        WORD(times + 4u, 0x40400000u);
        BYTE(table + 0x78cu, (uint8_t)mode);
        for (unsigned j = 0; j < key_words; ++j) {
            WORD(values + 4u * j, j == 0u ? 0x3f800000u :
                                 j == key_words / 2u ? 0x41200000u : 0x3f000000u);
        }
        for (unsigned j = 1; j < 60u; ++j) {
            BYTE(table + 0x78cu + j, 4u);
            WORD(values + 4u * (key_words + j - 1u), 0x40000000u + (j << 20));
        }
#undef WORD
#undef BYTE
    }
    cpu[1].forbid_interpreter = true;
    status = vf2_native_differential_run_until(&m[0], &cpu[0], &m[1], &cpu[1],
                                               &state, 0x28274u, 1u, &report);
    result = status == VF2_OK && report.diff.equal && cpu[1].interpreted_instructions == 0u &&
             report.reference_instructions_executed == report.native_recovered_instructions &&
             device[0].commands == device[1].commands;
done:
    if (!result)
        fprintf(stderr, "curve mode %u at frame %u mirror %d: status=%d, %s+%zx %llx/%llx\n",
                mode, frame, mirrored, status, report.diff.component, report.diff.first_offset,
                (unsigned long long)report.diff.expected_value,
                (unsigned long long)report.diff.actual_value);
    for (unsigned i = 0u; i < 2u; ++i) vf2_model2a_shutdown(&m[i]);
    return result;
}

static int run_transition(const uint8_t *rom, size_t rom_size, const uint8_t *tables,
                          size_t tables_size, unsigned frame, unsigned blend,
                          int clock_override)
{
    enum { table = 0x520000 };
    vf2_model2a m[2] = {0};
    vf2_i960_cpu cpu[2];
    vf2_tgp tgp[2];
    vf2_tgp_fighter_device device[2];
    vf2_native_runtime_state state;
    vf2_native_differential_report report = {0};
    vf2_status status = VF2_ERROR_INVALID_ARGUMENT;
    int result = 0;

    if (vf2_native_runtime_initialize(&state, 4u) != VF2_OK) return 0;
    state.split_stage_two_wrapper = 1;
    for (unsigned i = 0u; i < 2u; ++i) {
        if (!vf2_model2a_initialize(&m[i]) ||
            vf2_model2a_attach_main_rom(&m[i], rom, rom_size) != VF2_OK ||
            vf2_tgp_initialize(&tgp[i], tables, tables_size, NULL, 0u) != VF2_OK ||
            vf2_tgp_fighter_attach(&device[i], &m[i], &tgp[i]) != VF2_OK)
            goto done;
        vf2_i960_cpu_reset(&cpu[i], 0u, 0u, 0x1000u);
        cpu[i].registers[1] = 0x5ff400u;
        cpu[i].registers[23] = FIGHTER_A;
        cpu[i].registers[24] = FIGHTER_B;
        cpu[i].registers[27] = 0x884000u;
        cpu[i].registers[29] = FIGHTER_A;
        if (vf2_i960_cpu_enter_procedure(&cpu[i], 0x10d54u, 0xa014u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x142f4u, RETURN) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x1ab74u, 0x14400u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x27ce0u, 0x1abf8u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x28274u, 0x27d04u) != VF2_OK)
            goto done;
        cpu[i].registers[6] = table;
#define WORD(a,v) if (vf2_model2a_write_u32(&m[i], (a), (v)) != VF2_OK) goto done
#define BYTE(a,v) if (write_byte(&m[i], (a), (v)) != VF2_OK) goto done
        BYTE(0x500030u, 17u);
        BYTE(0x500054u, 2u);
        WORD(0x500804u, FIGHTER_A);
        WORD(0x500808u, FIGHTER_B);
        WORD(FIGHTER_A, clock_override ? 4u : 0u);
        WORD(FIGHTER_A + 0xbd8u, table);
        WORD(FIGHTER_A + 0x1a8u, (frame << 16) | 0x18au);
        WORD(FIGHTER_A + 0x804u, clock_override ? 0x10u : 0u);
        WORD(FIGHTER_A + 0xbe0u, 4u | 2u << 16);
        BYTE(FIGHTER_A + 0xbddu, (uint8_t)blend);
        BYTE(FIGHTER_A + 0xbdeu, 8u);
        BYTE(FIGHTER_A + 0xbe5u, 1u); /* the blend-out delta table is ready */
        BYTE(FIGHTER_B + 0x1b1u, 2u);
        for (unsigned j = 0; j < 120u; ++j)
            WORD(table + 4u * j, 0x3e800001u + j); /* distinct, finite angle and offset channels */
#undef WORD
#undef BYTE
    }
    cpu[1].forbid_interpreter = true;
    status = vf2_native_differential_run_until(&m[0], &cpu[0], &m[1], &cpu[1],
                                               &state, 0x27d04u, 1u, &report);
    result = status == VF2_OK && report.diff.equal && cpu[1].interpreted_instructions == 0u &&
             report.reference_instructions_executed == report.native_recovered_instructions &&
             device[0].commands == device[1].commands;
done:
    if (!result)
        fprintf(stderr, "transition blend=%u frame=%u clock=%d: status=%d, %s+%zx %llx/%llx\n",
                blend, frame, clock_override, status, report.diff.component, report.diff.first_offset,
                (unsigned long long)report.diff.expected_value,
                (unsigned long long)report.diff.actual_value);
    for (unsigned i = 0u; i < 2u; ++i) vf2_model2a_shutdown(&m[i]);
    return result;
}

static int run_joint(const uint8_t *rom, size_t rom_size, const uint8_t *tables,
                     size_t tables_size, unsigned joint, int use_saved_angles,
                     int left, int geometry_skip)
{
    vf2_model2a m[2] = {0};
    vf2_i960_cpu cpu[2];
    vf2_tgp tgp[2];
    vf2_tgp_fighter_device device[2];
    vf2_native_runtime_state state;
    vf2_native_differential_report report = {0};
    vf2_status status = VF2_ERROR_INVALID_ARGUMENT;
    int result = 0;
    const uint32_t ret = joint == 1u ? 0x27d94u : joint == 2u ? 0x27dd0u : 0x27fa4u;

    if (vf2_native_runtime_initialize(&state, 4u) != VF2_OK) return 0;
    state.split_stage_two_wrapper = 1;
    for (unsigned i = 0u; i < 2u; ++i) {
        if (!vf2_model2a_initialize(&m[i]) ||
            vf2_model2a_attach_main_rom(&m[i], rom, rom_size) != VF2_OK ||
            vf2_tgp_initialize(&tgp[i], tables, tables_size, NULL, 0u) != VF2_OK ||
            vf2_tgp_fighter_attach(&device[i], &m[i], &tgp[i]) != VF2_OK)
            goto done;
        vf2_i960_cpu_reset(&cpu[i], 0u, 0u, 0x1000u);
        cpu[i].registers[1] = 0x5ff400u;
        cpu[i].registers[16] = FIGHTER_A + 0x146u;
        cpu[i].registers[17] = joint;
        cpu[i].registers[19] = FIGHTER_A + 0xc06u;
        cpu[i].registers[20] = FIGHTER_A + 0xb00u;
        cpu[i].registers[21] = FIGHTER_A + 0xba8u;
        cpu[i].registers[22] = 0x296a0u;
        cpu[i].registers[23] = FIGHTER_A;
        cpu[i].registers[27] = 0x884000u;
        cpu[i].registers[29] = FIGHTER_A;
        if (vf2_i960_cpu_enter_procedure(&cpu[i], 0x10d54u, 0xa014u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x142f4u, RETURN) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x1ab74u, 0x14400u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x27ce0u, 0x1abf8u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x2901cu, ret) != VF2_OK)
            goto done;
#define WORD(a,v) if (vf2_model2a_write_u32(&m[i], (a), (v)) != VF2_OK) goto done
#define BYTE(a,v) if (write_byte(&m[i], (a), (v)) != VF2_OK) goto done
        BYTE(0x500030u, 17u);
        BYTE(0x500054u, 2u);
        WORD(0x500804u, FIGHTER_A);
        WORD(0x500808u, FIGHTER_B);
        WORD(FIGHTER_A, geometry_skip ? 0x200000u : left ? 64u : 0u);
        WORD(FIGHTER_A + 0x1a4u, 0x20cu);
        WORD(FIGHTER_A + 0xbe4u, 0x01200000u);
        WORD(FIGHTER_A + 0xb00u, left ? 0xbf800000u : 0x3f800000u);
        WORD(FIGHTER_A + 0xb04u, 0x3e800000u);
        WORD(FIGHTER_A + 0xb08u, 0x3fc00000u);
        WORD(FIGHTER_A + 0xb0cu, 0xbf800000u);
        WORD(FIGHTER_A + 0xb14u, 0x40000000u);
        BYTE(FIGHTER_A + 0xbdcu, (uint8_t)(use_saved_angles ? 1u << joint : 0u));
#undef WORD
#undef BYTE
    }
    cpu[1].forbid_interpreter = true;
    status = vf2_native_differential_run_until(&m[0], &cpu[0], &m[1], &cpu[1],
                                               &state, ret, 1u, &report);
    result = status == VF2_OK && report.diff.equal && cpu[1].interpreted_instructions == 0u &&
             report.reference_instructions_executed == report.native_recovered_instructions &&
             device[0].commands == device[1].commands;
done:
    if (!result)
        fprintf(stderr, "joint %u saved=%d mirror=%d skip=%d: status=%d, %s+%zx %llx/%llx\n",
                joint, use_saved_angles, left, geometry_skip, status, report.diff.component,
                report.diff.first_offset, (unsigned long long)report.diff.expected_value,
                (unsigned long long)report.diff.actual_value);
    for (unsigned i = 0u; i < 2u; ++i) vf2_model2a_shutdown(&m[i]);
    return result;
}

static int run_motion(const uint8_t *rom, size_t rom_size, const uint8_t *tables,
                      size_t tables_size, unsigned kind)
{
    vf2_model2a m[2] = {0};
    vf2_i960_cpu cpu[2];
    vf2_tgp tgp[2];
    vf2_tgp_fighter_device device[2];
    vf2_native_runtime_state state;
    vf2_native_differential_report report = {0};
    vf2_status status = VF2_ERROR_INVALID_ARGUMENT;
    int result = 0;
    const uint32_t entry = kind <= 2u ? 0x17710u : kind == 3u ? 0x1791cu : 0x4b640u;
    const uint32_t ret = kind <= 2u ? 0x14404u : kind == 3u ? 0x14408u : 0x1440cu;

    if (vf2_native_runtime_initialize(&state, 4u) != VF2_OK) return 0;
    state.split_stage_two_wrapper = 1;
    for (unsigned i = 0u; i < 2u; ++i) {
        if (!vf2_model2a_initialize(&m[i]) ||
            vf2_model2a_attach_main_rom(&m[i], rom, rom_size) != VF2_OK ||
            vf2_tgp_initialize(&tgp[i], tables, tables_size, NULL, 0u) != VF2_OK ||
            vf2_tgp_fighter_attach(&device[i], &m[i], &tgp[i]) != VF2_OK)
            goto done;
        vf2_i960_cpu_reset(&cpu[i], 0u, 0u, 0x1000u);
        cpu[i].registers[1] = 0x5ff400u;
        cpu[i].registers[23] = FIGHTER_A;
        cpu[i].registers[24] = FIGHTER_B;
        cpu[i].registers[27] = 0x884000u;
        cpu[i].registers[29] = FIGHTER_A;
        if (vf2_i960_cpu_enter_procedure(&cpu[i], 0x10d54u, 0xa014u) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], 0x142f4u, RETURN) != VF2_OK ||
            vf2_i960_cpu_enter_procedure(&cpu[i], entry, ret) != VF2_OK)
            goto done;
#define WORD(a,v) if (vf2_model2a_write_u32(&m[i], (a), (v)) != VF2_OK) goto done
#define BYTE(a,v) if (write_byte(&m[i], (a), (v)) != VF2_OK) goto done
        BYTE(0x500030u, 17u);
        BYTE(0x500054u, 2u);
        BYTE(0x50002bu, 9u);
        BYTE(0x500031u, 5u);
        WORD(0x500804u, FIGHTER_A);
        WORD(0x500808u, FIGHTER_B);
        WORD(FIGHTER_A, kind == 2u ? 4u : 0u);
        WORD(FIGHTER_A + 0x1a4u, kind == 0u ? 1u << 27 : kind < 3u ? 2u : 0u);
        WORD(FIGHTER_A + 0x5b4u, 0x02000000u);
        BYTE(FIGHTER_A + 0x840u, 1u);
        WORD(FIGHTER_A + 0x18u, 0x3f800000u);
        WORD(FIGHTER_A + 0x20u, 0x3f800000u);
        WORD(FIGHTER_A + 0x2cu, 0x3e4ccccdu);
        WORD(FIGHTER_A + 0x34u, 0x3ecccccd);
        WORD(FIGHTER_A + 0x5c8u, 0x3dcccccd);
        WORD(FIGHTER_A + 0x5d0u, 0x3e4ccccdu);
        WORD(FIGHTER_A + 0x5d8u, 0x3f800000u);
        WORD(0x50a000u, 0x3c888889u);
        WORD(0x50a004u, 0x3f800000u);
        WORD(0x50a008u, 0x3f800000u);
#undef WORD
#undef BYTE
    }
    cpu[1].forbid_interpreter = true;
    status = vf2_native_differential_run_until(&m[0], &cpu[0], &m[1], &cpu[1],
                                               &state, kind == 4u ? 0x14414u : ret, 1u, &report);
    result = status == VF2_OK && report.diff.equal && cpu[1].interpreted_instructions == 0u &&
             report.reference_instructions_executed == report.native_recovered_instructions &&
             device[0].commands == device[1].commands;
done:
    if (!result)
        fprintf(stderr, "motion %x case=%u: status=%d, %s+%zx %llx/%llx\n",
                entry, kind, status, report.diff.component, report.diff.first_offset,
                (unsigned long long)report.diff.expected_value,
                (unsigned long long)report.diff.actual_value);
    for (unsigned i = 0u; i < 2u; ++i) vf2_model2a_shutdown(&m[i]);
    return result;
}

static int run_vblank_colors(const uint8_t *rom, size_t rom_size, unsigned mode)
{
    vf2_model2a m[2] = {0};
    vf2_i960_cpu cpu[2];
    vf2_native_runtime_state state;
    vf2_native_differential_report report = {0};
    vf2_status status = VF2_ERROR_INVALID_ARGUMENT;
    int result = 0;

    if (vf2_native_runtime_initialize(&state, 4u) != VF2_OK) return 0;
    state.split_stage_two_wrapper = 1;
    for (unsigned i = 0u; i < 2u; ++i) {
        if (!vf2_model2a_initialize(&m[i]) ||
            vf2_model2a_attach_main_rom(&m[i], rom, rom_size) != VF2_OK)
            goto done;
        vf2_i960_cpu_reset(&cpu[i], 0u, 0u, 0x1000u);
        cpu[i].registers[1] = 0x5ff400u;
        if (vf2_i960_cpu_enter_procedure(&cpu[i], 0x0c78u, RETURN) != VF2_OK ||
            vf2_model2a_write_u32(&m[i], 0x00500834u, REPLAY) != VF2_OK ||
            vf2_model2a_write_u32(&m[i], 0x00503054u, mode) != VF2_OK ||
            vf2_model2a_write_u32(&m[i], 0x0050304cu, 1u) != VF2_OK ||
            vf2_model2a_write_u32(&m[i], 0x00503030u, 0x0777u) != VF2_OK ||
            write_byte(&m[i], 0x00500020u, 5u) != VF2_OK ||
            write_byte(&m[i], 0x0050002bu, 9u) != VF2_OK)
            goto done;
    }
    cpu[1].forbid_interpreter = true;
    status = vf2_native_differential_run_until(&m[0], &cpu[0], &m[1], &cpu[1],
                                               &state, 0x0c80u, 1u, &report);
    result = status == VF2_OK && report.diff.equal && cpu[1].interpreted_instructions == 0u &&
             report.reference_instructions_executed == report.native_recovered_instructions;
done:
    if (!result)
        fprintf(stderr, "vblank mode=%u: status=%d, %s+%zx %llx/%llx\n",
                mode, status, report.diff.component, report.diff.first_offset,
                (unsigned long long)report.diff.expected_value,
                (unsigned long long)report.diff.actual_value);
    for (unsigned i = 0u; i < 2u; ++i) vf2_model2a_shutdown(&m[i]);
    return result;
}

int main(int argc, char **argv)
{
    static const struct result_case cases[] = {
        {0x3b038u, 0, 4, 0, 1, 0, 0, 0, 0},    /* wait on current pose */
        {0x3b038u, 1, 0, 1, 4, 0, 0, 0, 0},    /* first table */
        {0x3b038u, 1, 0, 1, 4, 32, 0, 0, 0},   /* second at lower edge */
        {0x3b038u, 1, 0, 1, 4, 64, 0, 0, 0},   /* third at lower edge */
        {0x3b038u, 0, 0, 1, 45, 0, 0, 0, 0},   /* special prior value */
        {0x3b038u, 2, 0, 1, 45, 0, 0x100u, 0, 0},
        {0x3b0a0u, 1, 0, 1, 4, 32, 0x40000u, 1, 0},
        {0x3b0a0u, 1, 0, 1, 4, 32, 0x20000u, 1, 0},
        {0x3b0a0u, 0, 0, 1, 0, 0, 0, 0, 0},    /* losing side idle */
        {0x3b0a0u, 0, 0, 1, 1, 0, 0, 0, 0},    /* losing action */
        {0x3b0a0u, 0, 0x4000, 1, 1, 0, 0, 0, 0},
        {0x3aed0u, 0, 0, 1, 0, 0, 0, 1, 0},    /* result setup both sides */
        {0x3aed0u, 2, 0, 1, 0, 0, 0, 1, 3},    /* restore first record half */
        {0x3af9cu, 0, 0, 1, 0, 0, 0, 0, 3},    /* restore second record half */
        {0x1a1e4u, 0, 0, 0, 0, 0, 0, 0, 0},        /* clear the old selector */
        {0x1a1e4u, 0x2e2, 0, 0, 0, 0, 0, 0, 0},    /* movement, poses and transition profile */
        {0x1a1e4u, 0x197, 0, 0x40, 0, 0, 0, 0, 0}, /* pose transition with signed mirror */
        {0x1a1e4u, 0x505, 0, 0, 0, 0, 0, 0, 0},    /* pair and consume boundary */
        {0x1a1e4u, 0x284, 0, 0x40, 0, 0, 0, 0, 0}, /* pair and mirror owned pose */
        {0x19ef8u, 0, 0x200061u, 0x00000200u, 0, 0, 0, 0, 0}, /* clear selector */
        {0x19ef8u, 0x197, 0, 0x00000200u, 0, 0, 0, 0, 0},     /* start recorded pose */
        {0x26ef0u, 0x4e, 0, 0, 0, 0, 0, 0, 0},     /* expand an ordinary replay action */
        {0x26ef0u, 0, 0, 0, 0, 0, 0, 0, 0},        /* idle preserves all global cursors */
        {0x27130u, 1, 0, 0, 0, 0, 0, 0, 0},        /* busy buffer, defer blend */
        {0x27130u, 0, 0, 0, 0, 0, 0, 0, 0},        /* no pending blend */
        {0x27130u, 0, 0x20000, 0x4000000, 0, 2, 0, 0, 0}, /* short action */
        {0x3a824u, 0, 0, 0, 0, 0, 0, 0, 0},     /* replay searches for a winner marker */
        {0x3a824u, 1, 0, 0, 0, 0, 0, 1, 0},     /* reverse lane and wrap ring */
        {0x3a824u, 0, 0, 0, 0, 0, 0, 2, 0},     /* no replay after a draw */
        {0x3aadcu, 0, 0, 0, 0, 0, 0, 0, 0},     /* replay both idle poses */
        {0x3aadcu, 1, 0, 0, 0, 0, 0, 0, 0},     /* paused playback */
        {0x3aadcu, 2, 0, 0, 0, 0, 0, 0, 0},     /* terminal cursor */
        {0x3aadcu, 3, 0, 0, 0, 0, 0x10, 0, 0},  /* voice + skip button */
        {0x3aadcu, 4, 0, 0, 0, 0, 0, 0, 0},     /* same-action interpolation */
        {0x3aadcu, 5, 0, 0, 0, 0, 0, 0, 0},     /* different actions */
        {0x1ab74u, 0, 0, 0, 0, 48, 0, 0, 0},   /* below duration */
        {0x1ab74u, 0, 0, 0, 0, 49, 0, 0, 0},   /* exactly at last key */
        {0x1ab74u, 0, 0, 0, 0, 50, 0, 0, 0},   /* hold last key */
        {0x2b260u, 0, 0, 0, 0, 0, 4321, 0, 2},  /* opening displays saved time */
        {0x2b260u, 0, 0, 0, 0, 0, 0, 2, 1},     /* opening without player clock */
        {0x2b260u, 1, 0, 0, 0, 0, 0, 0, 1},     /* round banner follows opening */
        {0x2b260u, 2, 0, 0, 0, 0, 0, 0, 0},     /* countdown-only HUD */
        {0x2b260u, 3, 0, 0, 0, 0, 0, 0, 0},     /* ready graphic */
        {0x2b260u, 8, 1, 0, 0, 0, 0, 0, 0},     /* ring-out result */
        {0x2b260u, 8, 0, 0, 0, 0, 0, 2, 0},     /* draw */
        {0x2b260u, 10, 1, 0, 0, 0, 0, 0, 0},    /* match result */
        {0x1442cu, 0, 0, 0, 0, 0, 0, 0, 0},     /* ordinary exchange */
        {0x1442cu, 24, 0, 0x11u, 22, 0, 0x100u, 0, 0}, /* carry a pending request */
        {0x1abf8u, 0, 0, 0, 0, 2, 0, 0, 3},        /* queue an authored sound cue */
        {0x1abf8u, 0, 0, 0, 0, 2, 0, 0, 2},        /* run interleaved offset ramps */
        {0x1abf8u, 0, 0, 0, 0, 2, 0, 0, 1},        /* retain a future animation event */
        {0x1abf8u, 0, 0, 0, 0, 3, 0, 0, 0},     /* timed secondary offsets */
        {0x1abf8u, 1, 0x101103u, 0, 0, 8, 0, 0, 0}, /* cross all three windows */
        {0x1abf8u, 2, 0x8110u, 0x1000u, 0, 5, 0, 0, 0}, /* reach new guard state */
        {0x1abf8u, 3, 0x1011u, 0, 0, 4, 0, 0, 0}, /* hold the last window */
    };
    static const struct orbit_case orbits[] = {
        {3, 0, 0, 0, 0, 0x80000000u, 0, 0, 0x3f800000u},
        {3, 1, 0, 0, 1, 0x80000000u, 0, 0, 0x3f800000u},
        {7, 0, 0, 1, 2, 0, 1, 0, 0},      /* special yaw */
        {7, 1, 1, 8, 4, 0, 1, 0, 0},      /* alternate head + height cap */
        {7, 2, 0, 10, 9, 0, 1, 0, 0},
        {7, 0, 1, 8, 2, 0, 0, 0, 0},      /* loser cannot pose */
        {7, 1, 0, 10, 2, 0, 1, 0x10000, 0},
        {7, 1, 0, 8, 6, 0, 1, 0, 0},      /* orbit the loser instead */
        {8, 0, 0, 1, 2, 0, 1, 0, 0x40000000},
        {8, 0, 0, 8, 4, 0, 1, 0, 0x41000000}, /* beyond dolly cap */
        {8, 0, 0, 10, 9, 8, 1, 0, 0x40000000},
        {1, 0, 0, 3, 2, 0, 0, 0, 0},      /* wait for the fighters */
        {1, 0, 0, 3, 2, 0, 0x80, 0, 0},   /* reset both tracking points */
        {15, 0, 0, 3, 2, 0, 0, 0, 0},     /* start a camera script */
        {16, 0, 3, 3, 2, 0, 0, 0, 0},     /* interpolate within a key */
        {16, 0, 32, 3, 2, 0, 0, 0, 0}     /* enter the next key at its boundary */
    };
    uint8_t *tables = NULL;
    size_t tables_size = 0u;
    uint8_t *rom = NULL, *data = NULL;
    size_t rom_size = 0u, data_size = 0u;
    int result = 1;

    if (argc != 2) return 77;
    if (vf2_romset_build_region(argv[1], VF2_REGION_MAINCPU, &rom, &rom_size) != VF2_OK ||
        vf2_romset_build_region(argv[1], VF2_REGION_MAIN_DATA, &data, &data_size) != VF2_OK ||
        vf2_romset_build_region(argv[1], VF2_REGION_COPRO_TGP_TABLES, &tables, &tables_size) != VF2_OK) {
        free(rom);
        free(data);
        free(tables);
        return 77;
    }
    for (unsigned i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i)
        result &= run_case(rom, rom_size, data, data_size, &cases[i]);
    for (unsigned i = 0u; i < sizeof(orbits) / sizeof(orbits[0]); ++i)
        result &= run_orbit(rom, rom_size, tables, tables_size, &orbits[i]);
    for (unsigned mode = 5u; mode <= 6u; ++mode)
        for (unsigned frame = 1u; frame <= 4u; ++frame)
            for (int mirrored = 0; mirrored <= 1; ++mirrored)
                result &= run_curve(rom, rom_size, tables, tables_size, mode, frame, mirrored);
    result &= run_transition(rom, rom_size, tables, tables_size, 1u, 0u, 0);
    result &= run_transition(rom, rom_size, tables, tables_size, 2u, 0u, 0);
    result &= run_transition(rom, rom_size, tables, tables_size, 3u, 1u, 1);
    result &= run_transition(rom, rom_size, tables, tables_size, 4u, 2u, 0);
    result &= run_transition(rom, rom_size, tables, tables_size, 7u, 2u, 0);
    result &= run_transition(rom, rom_size, tables, tables_size, 11u, 3u, 0);
    result &= run_joint(rom, rom_size, tables, tables_size, 1u, 0, 0, 0);
    result &= run_joint(rom, rom_size, tables, tables_size, 1u, 0, 1, 0);
    result &= run_joint(rom, rom_size, tables, tables_size, 2u, 0, 0, 0);
    result &= run_joint(rom, rom_size, tables, tables_size, 2u, 0, 1, 0);
    result &= run_joint(rom, rom_size, tables, tables_size, 2u, 0, 1, 1);
    result &= run_joint(rom, rom_size, tables, tables_size, 5u, 1, 0, 0);
    for (unsigned kind = 0u; kind < 5u; ++kind)
        result &= run_motion(rom, rom_size, tables, tables_size, kind);
    for (unsigned mode = 1u; mode <= 3u; ++mode)
        result &= run_vblank_colors(rom, rom_size, mode);
    if (result) printf("Stage 2 result pose and camera: %zu ROM differential cases passed\n",
                       sizeof(cases) / sizeof(cases[0]) + sizeof(orbits) / sizeof(orbits[0]) + 36u);
    free(tables);
    free(rom);
    free(data);
    return result ? EXIT_SUCCESS : EXIT_FAILURE;
}
