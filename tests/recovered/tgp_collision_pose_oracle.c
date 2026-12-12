#include "tgp_collision_pose_oracle.h"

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

static vf2_status compare_write(void *context, uint32_t address,
                               const void *source, size_t n)
{
    vf2_test_tgp_collision_oracle *probe = context;
    vf2_tgp_lle *device = probe->device;
    vf2_status status;
    uint32_t word, before = 0u, matrix[12];
    uint32_t base = 0u, historical = 0u, reply[4], reply_offset = 0u;
    int select = 0, transform = 0, area = 0, relative = 0, narrow = 0;

    if (n != 4u || address < ORACLE_FIFO || address >= ORACLE_FIFO_END)
        return probe->original_write(probe->original_context, address, source, n);
    word = decode_word((const uint8_t *)source);
    if (device->pc == ORACLE_HEADER_PC) {
        area = word == 0x1d003a3au;
        probe->used = 0u;
        probe->narrow_pending = word == 0x1d803b3bu;
        if (probe->narrow_pending && probe->narrow_tables == 0u) {
            status = check_synthetic_contacts(probe);
            if (status != VF2_OK) return status;
        }
        probe->pending = word == 0x1c003838u ? 1u : word == 0x1c803939u ? 3u :
                         (word == 0x1f003e3eu || probe->narrow_pending) ? 5u : 0u;
    } else if (probe->used < probe->pending) {
        probe->args[probe->used++] = word;
        select = probe->pending == 1u;
        transform = probe->pending == 3u && probe->used == 3u;
        relative = probe->pending == 5u && probe->used == 5u && !probe->narrow_pending;
        narrow = probe->narrow_pending && probe->used == 5u;
    }

    if (transform) {
        before = probe->native_pose.next_word;
        const uint32_t matrix_base = device->data[ORACLE_MATRIX] + 0x200u;

        if (matrix_base > 0x3f4u || before != device->data[ORACLE_CURSOR])
            return VF2_ERROR_UNSUPPORTED;
        memcpy(matrix, device->data + matrix_base, sizeof(matrix));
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
