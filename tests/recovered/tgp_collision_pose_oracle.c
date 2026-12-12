#include "tgp_collision_pose_oracle.h"
#include "vf2/tgp_scalar.h"

#include <stdio.h>
#include <string.h>

#define ORACLE_FIFO UINT32_C(0x00884000)
#define ORACLE_FIFO_END UINT32_C(0x00888000)
#define ORACLE_HEADER_PC 0x35u
#define ORACLE_CURSOR 0x3eu
#define ORACLE_MATRIX 0x3fu

static uint32_t decode_word(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8u |
           (uint32_t)p[2] << 16u | (uint32_t)p[3] << 24u;
}

static int equal_float_word(uint32_t a, uint32_t b)
{
    const uint32_t magnitude = UINT32_C(0x7fffffff);

    /* An IEEE NaN payload need not survive different host compiler
     * allocations in the instruction-level reference implementation. */
    return a == b || ((a & magnitude) > 0x7f800000u && (b & magnitude) > 0x7f800000u);
}

static int equal_float_words(const uint32_t *a, const uint32_t *b, size_t count)
{
    for (size_t i = 0u; i < count; ++i)
        if (!equal_float_word(a[i], b[i])) return 0;
    return 1;
}

static int equal_float_bytes(const uint8_t *a, const uint8_t *b, size_t count)
{
    for (size_t i = 0u; i < count; ++i)
        if (!equal_float_word(decode_word(a + 4u * i), decode_word(b + 4u * i))) return 0;
    return 1;
}

static vf2_status read_oracle(void *context, uint32_t address,
                              void *destination, size_t n)
{
    vf2_test_tgp_collision_oracle *probe = context;

    if (probe->replacement_remaining != 0u && address >= ORACLE_FIFO &&
        address < ORACLE_FIFO_END) {
        uint8_t *out = destination;

        if (n == 0u || n > 4u * probe->replacement_remaining || n % 4u != 0u) {
            probe->comparison = VF2_ERROR_UNSUPPORTED;
            return probe->comparison;
        }
        for (size_t i = 0u; i < n; i += 4u) {
            const uint32_t word = probe->replacement_reply[4u - probe->replacement_remaining];

            for (unsigned byte = 0u; byte < 4u; ++byte)
                out[i + byte] = (uint8_t)(word >> (8u * byte));
            --probe->replacement_remaining;
        }
        return VF2_OK;
    }
    return probe->original_read(probe->original_context, address, destination, n);
}

/* Exercise segment crossing, endpoint clamping and vertical replies
 * which the recorded gameplay fixture need not cover in one attack. */
static vf2_status check_synthetic_contacts(vf2_test_tgp_collision_oracle *probe)
{
    static const struct {
        uint32_t args[5];
        float first_now[3];
        float first_old[3];
        uint32_t hits;
    } cases[] = {
        {{0u, 1u, 0u, 0u, 0u}, {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, 1u},
        {{0u, 0u, 1u, 0u, 0u}, {1.0f, 0.0f, 0.0f}, {0.5f, 0.0f, 0.0f}, 0u},
        {{0u, 1u, 0u, 0u, 0u}, {0.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, 1u},
        {{0u, 0u, 0u, 1u, 1u}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1u},
        {{4u, 0u, 0u, 0u, 0u}, {0.08f, 0.06f, 0.02f}, {0.08f, 0.06f, 0.02f}, 1u},
        {{5u, 0u, 0u, 0u, 0u}, {0.08f, -0.06f, 0.02f}, {0.08f, -0.06f, 0.02f}, 1u}
    };
    vf2_model2a scratch;
    vf2_status status = VF2_OK;

    if (!vf2_model2a_initialize(&scratch)) return VF2_ERROR_OUT_OF_MEMORY;
    status = vf2_model2a_attach_main_data(&scratch, probe->shadow.main_data,
                                          probe->shadow.main_data_size);
    if (status != VF2_OK) goto done;
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        vf2_tgp_lle oracle = *probe->device;
        uint32_t reply[4], expected = 0u;

        memset(scratch.buffer_ram, 0, scratch.buffer_ram_size);
        status = vf2_model2a_write_u32(&scratch, 0x90f880u, 1u);
        if (status != VF2_OK) goto done;
        for (unsigned axis = 0u; axis < 3u; ++axis) {
            uint32_t now, old;
            memcpy(&now, &cases[i].first_now[axis], sizeof(now));
            memcpy(&old, &cases[i].first_old[axis], sizeof(old));
            status = vf2_model2a_write_u32(&scratch, 0x90fd00u + 4u * axis, now);
            if (status == VF2_OK)
                status = vf2_model2a_write_u32(&scratch, 0x90fe80u + 4u * axis, old);
            if (status != VF2_OK) goto done;
        }
        status = vf2_tgp_collision_narrow(&probe->native_tgp, &scratch, cases[i].args, reply);
        if (status != VF2_OK) goto done;
        if (reply[0] != 1u || reply[1] != cases[i].hits) {
            status = VF2_ERROR_UNSUPPORTED;
            goto done;
        }
        oracle.out_count = 0u;
        oracle.trace = NULL;
        status = vf2_tgp_lle_attach(&oracle, &scratch);
        if (status == VF2_OK) status = vf2_model2a_write_u32(&scratch, ORACLE_FIFO, 0x1d803b3bu);
        for (unsigned j = 0u; status == VF2_OK && j < 5u; ++j)
            status = vf2_model2a_write_u32(&scratch, ORACLE_FIFO, cases[i].args[j]);
        for (unsigned j = 0u; status == VF2_OK && j < 4u; ++j) {
            status = vf2_model2a_read_u32(&scratch, ORACLE_FIFO, &expected);
            if (status == VF2_OK && expected != reply[j]) {
                fprintf(stderr, "TGP narrow synthetic case %zu, word %u: %08x != %08x\n",
                        i, j, reply[j], expected);
                status = VF2_ERROR_UNSUPPORTED;
            }
        }
        vf2_tgp_lle_detach(&scratch);
        if (status != VF2_OK) goto done;
    }

done:
    vf2_model2a_shutdown(&scratch);
    return status;
}

static size_t matrix_input_words(uint32_t op)
{
    switch (op) {
    case 0x01u: case 0x02u: case 0x03u: case 0x05u: case 0x0cu: case 0x0du:
    case 0x0fu: case 0x12u: case 0x41u: case 0x42u: case 0x6cu: case 0x6du: case 0x6eu: case 0x6fu: return 0u;
    case 0x17u: case 0x18u: case 0x1au: case 0x21u: case 0x22u: case 0x26u: case 0x34u: case 0x43u: case 0x44u:
    case 0x45u: case 0x46u: case 0x67u: return 1u;
    case 0x13u: case 0x14u: case 0x15u: case 0x16u: case 0x24u: case 0x25u:
    case 0x27u: case 0x2du: case 0x35u: case 0x36u: case 0x37u: case 0x69u: return 2u;
    case 0x06u: case 0x07u: case 0x0eu: case 0x29u: case 0x2eu: case 0x30u: case 0x3fu: case 0x5bu: case 0x6au: return 3u;
    case 0x2bu: case 0x2fu: case 0x31u: case 0x5eu: return 4u;
    case 0x2cu: case 0x32u: case 0x3du: return 6u;
    case 0x63u: return 7u;
    case 0x11u: case 0x54u: case 0x55u: case 0x62u: return 9u;
    case 0x0bu: return 12u;
    case 0x6bu: return 17u;
    default: return SIZE_MAX;
    }
}

static size_t matrix_reply_words(uint32_t op)
{
    switch (op) {
    case 0x13u: case 0x14u: case 0x15u: case 0x16u: case 0x17u: case 0x18u: case 0x1au: case 0x21u: case 0x22u:
    case 0x24u: case 0x25u: case 0x26u: case 0x27u: case 0x2bu: case 0x2cu: case 0x2du: case 0x2eu: case 0x2fu:
    case 0x31u: case 0x32u: case 0x34u: case 0x6bu: return 1u;
    case 0x5bu: return 2u;
    case 0x05u: return 12u;
    case 0x12u: return 9u;
    case 0x0fu: case 0x29u: case 0x30u: case 0x54u: case 0x55u: case 0x5eu:
    case 0x63u: case 0x6au: return 3u;
    default: return 0u;
    }
}

static vf2_status compare_matrix_state(const vf2_tgp_affine_state *state,
                                        const vf2_tgp_lle *device, uint32_t opcode)
{
    const size_t offset = 0x3a0u + state->depth * 12u;

    if ((size_t)device->data[ORACLE_MATRIX] + 0x200u != offset ||
        !equal_float_words(state->stack[state->depth].words, device->data + offset, 12u)) {
        fprintf(stderr, "TGP affine state differs after opcode %02x at stack slot %zu\n",
                opcode, state->depth);
        for (unsigned i = 0u; i < 12u; ++i)
            if (state->stack[state->depth].words[i] != device->data[offset + i])
                fprintf(stderr, "  word %u: %08x != %08x\n", i,
                        state->stack[state->depth].words[i], device->data[offset + i]);
        return VF2_ERROR_UNSUPPORTED;
    }
    for (unsigned side = 0u; side < 2u; ++side)
        for (unsigned unit = 0u; unit < VF2_TGP_AFFINE_UNIT_COUNT; ++unit)
            if (!equal_float_words(state->units[side][unit].words,
                      device->data + 0x220u + side * 0xc0u + unit * 12u, 12u))
                return VF2_ERROR_UNSUPPORTED;
    return VF2_OK;
}

static vf2_status start_affine_command(vf2_test_tgp_collision_oracle *probe, uint32_t word)
{
    vf2_tgp_lle *device = probe->device;
    const uint32_t opcode = word & 0x7fu;
    const size_t words = matrix_input_words(opcode);

    probe->affine_pending = 0;
    if (word != ((opcode << 23u) | (opcode << 8u) | opcode) || words == SIZE_MAX) {
        /* Unsupported pose commands can modify the current stack. Only
         * resync at a boundary, keeping both unit banks independent. */
        if (opcode != 0x38u && opcode != 0x39u && opcode != 0x3au &&
            opcode != 0x3bu && opcode != 0x3eu) {
            probe->affine_needs_stack = 1;
            ++probe->unhandled[opcode];
        }
        return VF2_OK;
    }
    if (!probe->affine_seeded_units) {
        memcpy(probe->affine.units, device->data + 0x220u, sizeof(probe->affine.units));
        memcpy(probe->affine.inner, device->data + 0x40u, sizeof(probe->affine.inner));
        probe->affine.motion_cursor = device->data[0x3du] % VF2_TGP_AFFINE_MOTION_WORDS;
        probe->affine_seeded_units = 1;
    }
    if (probe->affine_needs_stack || probe->affine_checks == 0u) {
        const uint32_t base = device->data[ORACLE_MATRIX] + 0x200u;

        if (base < 0x3a0u || base > 0x3f4u || (base - 0x3a0u) % 12u != 0u)
            return VF2_ERROR_UNSUPPORTED;
        probe->affine.depth = (base - 0x3a0u) / 12u;
        memcpy(probe->affine.stack, device->data + 0x3a0u, sizeof(probe->affine.stack));
    } else {
        ++probe->affine_chained;
    }
    probe->affine_needs_stack = 0;
    probe->affine_opcode = opcode;
    probe->affine_used = 0u;
    probe->affine_total = words;
    probe->affine_fifo_offset = device->out_count;
    probe->affine_pending = 1;
    return VF2_OK;
}

static vf2_status compare_write(void *context, uint32_t address,
                               const void *source, size_t n)
{
    vf2_test_tgp_collision_oracle *probe = context;
    vf2_tgp_lle *device = probe->device;
    vf2_status status;
    uint32_t word, before = 0u, matrix[12];
    uint32_t base = 0u, historical = 0u, reply[4], reply_offset = 0u;
    uint32_t matrix_reply[12];
    int execute_affine;
    size_t matrix_out = 0u;
    int select = 0, transform = 0, area = 0, relative = 0, narrow = 0;

    if (n != 4u || address < ORACLE_FIFO || address >= ORACLE_FIFO_END)
        return probe->original_write(probe->original_context, address, source, n);
    word = decode_word((const uint8_t *)source);
    if (device->pc == ORACLE_HEADER_PC) {
        status = start_affine_command(probe, word);
        if (status != VF2_OK) return status;
        area = word == 0x1d003a3au;
        probe->used = 0u;
        probe->narrow_pending = word == 0x1d803b3bu;
        if (probe->narrow_pending && probe->narrow_tables == 0u) {
            status = check_synthetic_contacts(probe);
            if (status != VF2_OK) return status;
        }
        probe->pending = word == 0x1c003838u ? 1u : word == 0x1c803939u ? 3u :
                         (word == 0x1f003e3eu || probe->narrow_pending) ? 5u : 0u;
    } else {
        if (probe->affine_pending && probe->affine_used < probe->affine_total)
            probe->affine_args[probe->affine_used++] = word;
    }
    if (device->pc != ORACLE_HEADER_PC && probe->used < probe->pending) {
        probe->args[probe->used++] = word;
        select = probe->pending == 1u;
        transform = probe->pending == 3u && probe->used == 3u;
        relative = probe->pending == 5u && probe->used == 5u && !probe->narrow_pending;
        narrow = probe->narrow_pending && probe->used == 5u;
    }

    execute_affine = probe->affine_pending && probe->affine_used == probe->affine_total;
    if (execute_affine) {
        matrix_out = matrix_reply_words(probe->affine_opcode);
        status = vf2_tgp_affine_command(&probe->affine, probe->affine_opcode,
                                         probe->affine_args, probe->affine_total,
                                         matrix_reply, 12u);
        if (status == VF2_ERROR_UNSUPPORTED) {
            const uint32_t op = probe->affine_opcode;

            if (op >= 0x6cu && op <= 0x6fu) {
                const size_t oracle_cursor = device->data[0x3du] % VF2_TGP_AFFINE_MOTION_WORDS;
                if (probe->affine.motion_cursor != oracle_cursor) {
                    fprintf(stderr, "TGP motion cursor %zu, expected %zu near %02x\n",
                            probe->affine.motion_cursor, oracle_cursor, op);
                    return VF2_ERROR_UNSUPPORTED;
                }
                /* These inputs are written by the i960, not by the TGP. */
                const unsigned words = op == 0x6fu ? 3u : 1u;

                for (unsigned j = 0u; j < words; ++j) {
                    const size_t cursor = (probe->affine.motion_cursor + j) %
                                          VF2_TGP_AFFINE_MOTION_WORDS;
                    const size_t byte = 4u * (VF2_TGP_AFFINE_MOTION_BASE + cursor);

                    memcpy(probe->shadow.buffer_ram + byte, device->machine->buffer_ram + byte, 4u);
                }
            }
            status = vf2_tgp_affine_pose_command(&probe->affine, &probe->shadow,
                        &probe->native_tgp, op, probe->affine_args,
                        probe->affine_total, matrix_reply, 12u);
            if (status == VF2_ERROR_UNSUPPORTED)
                status = vf2_tgp_scalar_command(&probe->native_tgp, op,
                            probe->affine_args, probe->affine_total, matrix_reply, 12u);
        }
        if (status != VF2_OK) {
            fprintf(stderr, "TGP affine/scalar opcode %02x rejected: %s", probe->affine_opcode,
                    vf2_status_string(status));
            for (size_t j = 0u; j < probe->affine_total; ++j)
                fprintf(stderr, " %08x", probe->affine_args[j]);
            fputc('\n', stderr);
            return status;
        }
    }

    if (transform) {
        before = probe->native_pose.next_word;
        const uint32_t matrix_base = device->data[ORACLE_MATRIX] + 0x200u;

        if (matrix_base > 0x3f4u || before != device->data[ORACLE_CURSOR])
            return VF2_ERROR_UNSUPPORTED;
        if (!probe->affine_needs_stack && probe->affine_checks != 0u) {
            memcpy(matrix, probe->affine.stack[probe->affine.depth].words, sizeof(matrix));
            ++probe->affine_pose_points;
        } else {
            memcpy(matrix, device->data + matrix_base, sizeof(matrix));
        }
        base = 4u * before;
        historical = base + 0x180u;
        status = vf2_tgp_collision_pose_point(&probe->native_pose, &probe->shadow,
                                              matrix, probe->args);
        if (status != VF2_OK) return status;
    }
    if (relative) {
        status = vf2_tgp_collision_relative(&probe->native_tgp, &probe->shadow, probe->args);
        if (status != VF2_OK) return status;
    }
    if (area) {
        if (probe->relative_tables == 0u) return VF2_ERROR_UNSUPPORTED;
        status = vf2_tgp_collision_area(&probe->shadow);
        if (status != VF2_OK) return status;
    }
    if (narrow) {
        if (probe->area_tables == 0u) return VF2_ERROR_UNSUPPORTED;
        reply_offset = device->out_count;
        status = vf2_tgp_collision_narrow(&probe->native_tgp, &probe->shadow, probe->args, reply);
        if (status != VF2_OK) return status;
    }
    status = probe->original_write(probe->original_context, address, source, n);
    if (status != VF2_OK) return status;

    if (execute_affine) {
        probe->affine_pending = 0;
        status = compare_matrix_state(&probe->affine, device, probe->affine_opcode);
        if (status != VF2_OK) return status;
        if (probe->affine_opcode >= 0x6cu && probe->affine_opcode <= 0x6fu &&
            probe->affine.motion_cursor != device->data[0x3du] % VF2_TGP_AFFINE_MOTION_WORDS)
            return VF2_ERROR_UNSUPPORTED;
        if (probe->affine_opcode == 0x43u) {
            const size_t index = probe->affine_args[0];

            if (!equal_float_words(probe->affine.inner[index].words,
                                   device->data + 0x40u + 12u * index, 12u))
                return VF2_ERROR_UNSUPPORTED;
        }
        if (probe->affine_opcode == 0x34u) {
            const size_t byte = 4u * ((probe->affine_args[0] >> 2u) & VF2_TGP_BUFFER_WORD_MASK);

            if (!equal_float_bytes(probe->shadow.buffer_ram + byte,
                                   device->machine->buffer_ram + byte, 12u))
                return VF2_ERROR_UNSUPPORTED;
        }
        if (probe->affine_opcode == 0x67u) {
            const size_t byte = 4u * probe->affine_args[0];

            if (!equal_float_bytes(probe->shadow.buffer_ram + byte,
                                   device->machine->buffer_ram + byte, 12u))
                return VF2_ERROR_UNSUPPORTED;
        }
        if (probe->affine_opcode == 0x6bu) {
            for (unsigned j = 14u; j < 16u; ++j) {
                const size_t byte = 4u * probe->affine_args[j];

                if (!equal_float_bytes(probe->shadow.buffer_ram + byte,
                                       device->machine->buffer_ram + byte, 12u)) {
                    fprintf(stderr, "TGP IK global buffer differs at slot %zu\n", byte / 4u);
                    return VF2_ERROR_UNSUPPORTED;
                }
            }
        }
        if (device->out_count != probe->affine_fifo_offset + matrix_out) {
            fprintf(stderr, "TGP opcode %02x emitted %u queued words, expected %zu\n",
                    probe->affine_opcode, device->out_count, probe->affine_fifo_offset + matrix_out);
            return VF2_ERROR_UNSUPPORTED;
        }
        for (unsigned i = 0u; i < matrix_out; ++i) {
            const uint32_t idx = (device->out_head + probe->affine_fifo_offset + i) % VF2_TGP_LLE_FIFO_CAPACITY;

            if (!equal_float_word(device->fifo_out[idx], matrix_reply[i])) {
                fprintf(stderr, "TGP affine reply %02x word %u: %08x != %08x\n",
                        probe->affine_opcode, i, matrix_reply[i], device->fifo_out[idx]);
                return VF2_ERROR_UNSUPPORTED;
            }
        }
        ++probe->affine_checks;
    }
    if (narrow) {
        if (device->out_count != reply_offset + 4u ||
            memcmp(probe->shadow.buffer_ram + 0x1f880u,
                   device->machine->buffer_ram + 0x1f880u, 30u * 4u) != 0)
            return VF2_ERROR_UNSUPPORTED;
        for (unsigned i = 0u; i < 4u; ++i) {
            const uint32_t idx = (device->out_head + reply_offset + i) % VF2_TGP_LLE_FIFO_CAPACITY;

            if (device->fifo_out[idx] != reply[i]) {
                fprintf(stderr, "TGP narrow: table %zu word %u: got %08x, expected %08x\n",
                        probe->narrow_tables, i, reply[i], device->fifo_out[idx]);
                return VF2_ERROR_UNSUPPORTED;
            }
        }
        ++probe->narrow_tables;
        probe->narrow_hits += reply[1];
    }
    if (relative) {
        const uint32_t offsets[] = {0xfd00u, 0xfe80u, 0x1fd00u, 0x1fe80u};

        for (unsigned t = 0u; t < 4u; ++t) {
            const uint8_t *oracle = device->machine->buffer_ram + offsets[t];
            const uint8_t *native = probe->shadow.buffer_ram + offsets[t];
            for (unsigned i = 0u; i < 90u; ++i) {
                const uint32_t expected = decode_word(oracle + 4u * i);
                const uint32_t actual = decode_word(native + 4u * i);

                if (expected != actual) {
                    fprintf(stderr, "TGP relative: frame %zu, table %u, coordinate %u: "
                                    "%08x != %08x\n",
                            probe->relative_tables, t, i, actual, expected);
                    return VF2_ERROR_UNSUPPORTED;
                }
            }
        }
        ++probe->relative_tables;
    }
    if (area) {
        const uint8_t *oracle = device->machine->buffer_ram + 0xf880u;
        const uint8_t *native = probe->shadow.buffer_ram + 0xf880u;

        for (unsigned i = 0u; i < 30u; ++i) {
            const uint32_t expected = decode_word(oracle + 4u * i);
            const uint32_t actual = decode_word(native + 4u * i);

            if (expected != actual) {
                fprintf(stderr, "TGP area: table %zu sphere %u: got %08x, expected %08x\n",
                        probe->area_tables, i, actual, expected);
                return VF2_ERROR_UNSUPPORTED;
            }
        }
        ++probe->area_tables;
    }
    if (select) {
        status = vf2_tgp_collision_pose_select(&probe->native_pose, probe->args[0]);
        if (status != VF2_OK) return status;
        probe->side = probe->args[0];
        ++probe->tables[probe->side];
    }
    if (transform) {
        if (memcmp(probe->shadow.buffer_ram + base, device->machine->buffer_ram + base, 12u) != 0 ||
            memcmp(probe->shadow.buffer_ram + historical,
                   device->machine->buffer_ram + historical, 12u) != 0) {
            fprintf(stderr, "TGP collision pose: point %zu for side %u diverged at %x\n",
                    probe->points[probe->side], probe->side, before);
            return VF2_ERROR_UNSUPPORTED;
        }
        ++probe->points[probe->side];
    }
    if ((select || transform) && probe->native_pose.next_word != device->data[ORACLE_CURSOR]) {
        fprintf(stderr, "TGP collision pose: cursor %x != %x\n",
                probe->native_pose.next_word, device->data[ORACLE_CURSOR]);
        return VF2_ERROR_UNSUPPORTED;
    }
    return VF2_OK;
}

/* Test-only replacement lane. The reference device never receives this
 * command, and therefore cannot produce the mask or any reply for it. */
static vf2_status replace_narrow_write(vf2_test_tgp_collision_oracle *probe,
                                        uint32_t address, const void *source, size_t n)
{
    if (n == 4u && address >= ORACLE_FIFO && address < ORACLE_FIFO_END) {
        const uint32_t word = decode_word((const uint8_t *)source);

        if (probe->narrow_pending) {
            probe->args[probe->used++] = word;
            if (probe->used == 5u) {
                const vf2_status status = vf2_tgp_collision_narrow(
                    &probe->native_tgp, probe->device->machine, probe->args,
                    probe->replacement_reply);

                probe->narrow_pending = 0;
                if (status != VF2_OK) return status;
                probe->replacement_remaining = 4u;
                ++probe->narrow_tables;
                probe->narrow_hits += probe->replacement_reply[1];
            }
            return VF2_OK;
        }
        if (probe->device->pc == ORACLE_HEADER_PC && word == 0x1d803b3bu) {
            if (probe->replacement_remaining != 0u || probe->device->out_count != 0u)
                return VF2_ERROR_UNSUPPORTED;
            probe->narrow_pending = 1;
            probe->used = 0u;
            return VF2_OK;
        }
    }
    return probe->original_write(probe->original_context, address, source, n);
}

static vf2_status write_oracle(void *context, uint32_t address,
                               const void *source, size_t n)
{
    vf2_test_tgp_collision_oracle *probe = context;
    const vf2_status status = probe->replace_narrow
        ? replace_narrow_write(probe, address, source, n)
        : compare_write(context, address, source, n);

    /* An unsupported callback can fall through to ordinary device memory.
     * Preserve a mismatch even when the i960 doesn't see a write failure. */
    if (probe->comparison == VF2_OK && status != VF2_OK && n == 4u &&
        address >= ORACLE_FIFO && address < ORACLE_FIFO_END)
        probe->comparison = status;
    return status;
}

vf2_status vf2_test_tgp_collision_oracle_start(vf2_test_tgp_collision_oracle *probe,
                                                vf2_tgp_lle *device)
{
    vf2_model2a *machine;

    if (probe == NULL || device == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    machine = device->machine;
    memset(probe, 0, sizeof(*probe));
    if (machine == NULL || machine->buffer_ram == NULL ||
        machine->buffer_ram_size < 0x1fd00u || machine->copro_read_callback == NULL ||
        machine->copro_write_callback == NULL)
        return VF2_ERROR_INVALID_ARGUMENT;
    if (!vf2_model2a_initialize(&probe->shadow)) return VF2_ERROR_OUT_OF_MEMORY;
    probe->device = device;
    if (vf2_model2a_attach_main_data(&probe->shadow, machine->main_data,
                                     machine->main_data_size) != VF2_OK ||
        vf2_tgp_initialize(&probe->native_tgp, device->tables,
                            device->tables_size, NULL, 0u) != VF2_OK) {
        vf2_model2a_shutdown(&probe->shadow);
        probe->device = NULL;
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    /* Seed the pre-checkpoint world poses once. From here, the shadow
     * owns both point histories and independently chains 0x39→0x3e→0x3a. */
    memcpy(probe->shadow.buffer_ram + 0xfa00u,
           machine->buffer_ram + 0xfa00u, 0x300u);
    memcpy(probe->shadow.buffer_ram + 0x1fa00u,
           machine->buffer_ram + 0x1fa00u, 0x300u);
    memcpy(probe->shadow.buffer_ram + 0xe800u, machine->buffer_ram + 0xe800u, 0x800u);
    probe->original_read = machine->copro_read_callback;
    probe->original_write = machine->copro_write_callback;
    probe->original_context = machine->copro_callback_context;
    return vf2_model2a_set_copro_callbacks(machine, read_oracle, write_oracle, probe);
}

vf2_status vf2_test_tgp_collision_oracle_replace_narrow(
    vf2_test_tgp_collision_oracle *probe, vf2_tgp_lle *device)
{
    const vf2_status status = vf2_test_tgp_collision_oracle_start(probe, device);

    if (status == VF2_OK) probe->replace_narrow = 1;
    return status;
}

void vf2_test_tgp_collision_oracle_finish(vf2_test_tgp_collision_oracle *probe)
{
    if (probe->device == NULL) return;
    (void)vf2_model2a_set_copro_callbacks(probe->device->machine,
          probe->original_read, probe->original_write, probe->original_context);
    vf2_model2a_shutdown(&probe->shadow);
    probe->device = NULL;
}
