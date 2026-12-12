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

    return probe->original_read(probe->original_context, address, destination, n);
}

static vf2_status compare_write(void *context, uint32_t address,
                               const void *source, size_t n)
{
    vf2_test_tgp_collision_oracle *probe = context;
    vf2_tgp_lle *device = probe->device;
    vf2_status status;
    uint32_t word, before = 0u, matrix[12];
    uint32_t base = 0u, historical = 0u;
    int select = 0, transform = 0, area = 0, relative = 0;

    if (n != 4u || address < ORACLE_FIFO || address >= ORACLE_FIFO_END)
        return probe->original_write(probe->original_context, address, source, n);
    word = decode_word((const uint8_t *)source);
    if (device->pc == ORACLE_HEADER_PC) {
        area = word == 0x1d003a3au;
        probe->used = 0u;
        probe->pending = word == 0x1c003838u ? 1u : word == 0x1c803939u ? 3u :
                         word == 0x1f003e3eu ? 5u : 0u;
    } else if (probe->used < probe->pending) {
        probe->args[probe->used++] = word;
        select = probe->pending == 1u;
        transform = probe->pending == 3u && probe->used == 3u;
        relative = probe->pending == 5u && probe->used == 5u;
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
    status = probe->original_write(probe->original_context, address, source, n);
    if (status != VF2_OK) return status;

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

static vf2_status write_oracle(void *context, uint32_t address,
                               const void *source, size_t n)
{
    vf2_test_tgp_collision_oracle *probe = context;
    const vf2_status status = compare_write(context, address, source, n);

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

void vf2_test_tgp_collision_oracle_finish(vf2_test_tgp_collision_oracle *probe)
{
    if (probe->device == NULL) return;
    (void)vf2_model2a_set_copro_callbacks(probe->device->machine,
          probe->original_read, probe->original_write, probe->original_context);
    vf2_model2a_shutdown(&probe->shadow);
    probe->device = NULL;
}
