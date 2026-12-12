#include "vf2/tgp_fighter_device.h"
#include "vf2/tgp_scalar.h"
#include "tgp_osage.h"

#include <string.h>

enum { FUNCTION_WINDOW = 0x4000u, COPRO_FIFO = VF2_COPRO_PORT_BASE + FUNCTION_WINDOW };

static int payload_words(uint32_t opcode)
{
    /* Measured in an active fight: the 3D norm consumes XYZ. */
    if (opcode == 0x2eu) return 3;
    return vf2_tgp_command_payload_words(opcode);
}

static int reply_words(uint32_t opcode)
{
    if (opcode == 0x2eu) return 1;
    return vf2_tgp_command_reply_words(opcode);
}

static void reset_gameplay(vf2_tgp_fighter_device *device)
{
    vf2_tgp_affine_initialize(&device->affine);
    memset(&device->collision, 0, sizeof(device->collision));
    device->reply_head = 0u;
    device->reply_count = 0u;
    device->pending = 0;
}

static vf2_status run_command(vf2_tgp_fighter_device *device)
{
    uint32_t out[12] = {0u};
    const uint32_t op = device->opcode;
    const uint32_t *args = device->args;
    const int words = reply_words(op);
    vf2_status status;

    /* The osage packet reads an independent record stream and produces
     * a variable-size queue, not a fixed scalar reply. */
    if (op == 0x4au) {
        status = vf2_tgp_osage_run(device, args[0]);
        if (status != VF2_OK) return status;
        device->pending = 0;
        ++device->commands;
        return VF2_OK;
    }
    if (words < 0 || words > 12 ||
        (unsigned)words + device->reply_count > VF2_TGP_FIGHTER_MAX_REPLY)
        return VF2_ERROR_UNSUPPORTED;
    switch (op) {
    case 0x00u:
        reset_gameplay(device);
        status = VF2_OK;
        break;
    case 0x38u:
        status = vf2_tgp_collision_pose_select(&device->collision, args[0]);
        break;
    case 0x39u:
        status = vf2_tgp_collision_pose_point(&device->collision, device->machine,
                    device->affine.stack[device->affine.depth].words, args);
        break;
    case 0x3au:
        status = vf2_tgp_collision_area(device->machine);
        break;
    case 0x3bu:
        status = vf2_tgp_collision_narrow(device->tgp, device->machine, args, out);
        break;
    case 0x3eu:
        status = vf2_tgp_collision_relative(device->tgp, device->machine, args);
        break;
    default:
        status = vf2_tgp_affine_command(&device->affine, op, args, device->expected,
                                        out, sizeof(out) / sizeof(out[0]));
        if (status == VF2_ERROR_UNSUPPORTED)
            status = vf2_tgp_affine_pose_command(&device->affine, device->machine,
                device->tgp, op, args, device->expected, out, sizeof(out) / sizeof(out[0]));
        if (status == VF2_ERROR_UNSUPPORTED)
            status = vf2_tgp_scalar_command(device->tgp, op, args, device->expected,
                                            out, sizeof(out) / sizeof(out[0]));
        break;
    }
    if (status != VF2_OK) return status;
    for (unsigned i = 0u; i < (unsigned)words; ++i) {
        const unsigned index = (device->reply_head + device->reply_count) %
                               VF2_TGP_FIGHTER_MAX_REPLY;

        device->replies[index] = out[i];
        ++device->reply_count;
    }
    device->pending = 0;
    ++device->commands;
    return VF2_OK;
}

static vf2_status accept_word(vf2_tgp_fighter_device *device, uint32_t word)
{
    if (!device->pending) {
        const uint32_t op = word & 0x7fu;
        const int count = payload_words(op);

        device->opcode = op;
        if (word != ((op << 23u) | (op << 8u) | op) ||
            count < 0 || count > VF2_TGP_FIGHTER_MAX_ARGS)
            return VF2_ERROR_UNSUPPORTED;
        device->used = 0u;
        device->expected = (unsigned)count;
        device->pending = 1;
    } else {
        device->args[device->used++] = word;
    }
    if (device->used != device->expected) return VF2_OK;
    return run_command(device);
}

static vf2_status fail(vf2_tgp_fighter_device *device, vf2_status status)
{
    device->error = status;

    /* UNSUPPORTED on the bus would fall back to backing memory and discard
     * the error. Native device accesses in a recognized window must fail. */
    return status == VF2_ERROR_UNSUPPORTED ? VF2_ERROR_INVALID_ARGUMENT : status;
}

static int port_contains(uint32_t address, size_t size)
{
    const uint32_t end = VF2_COPRO_PORT_BASE + VF2_COPRO_PORT_SIZE;

    return address >= VF2_COPRO_PORT_BASE && address < end && size <= end - address;
}

static vf2_status fighter_write(void *opaque, uint32_t address, const void *source, size_t size)
{
    vf2_tgp_fighter_device *device = opaque;
    const uint8_t *bytes = source;
    const int uploading = device->machine->video_control != NULL &&
                          (device->machine->video_control[3] & 0x80u) != 0u;

    if (!port_contains(address, size)) return VF2_ERROR_UNSUPPORTED;
    if (device->error != VF2_OK) return fail(device, device->error);
    if (source == NULL || size == 0u || size > 16u || size % 4u != 0u)
        return fail(device, VF2_ERROR_BAD_SIZE);
    if (uploading) {
        /* The native device does not execute the game's uploaded code. */
        device->uploading = 1;
        return VF2_OK;
    }
    if (device->uploading) {
        device->uploading = 0;
        reset_gameplay(device);
    }
    for (size_t i = 0u; i < size; i += 4u) {
        uint32_t word = (uint32_t)bytes[i] | ((uint32_t)bytes[i + 1u] << 8u) |
                        ((uint32_t)bytes[i + 2u] << 16u) | ((uint32_t)bytes[i + 3u] << 24u);
        vf2_status status;

        if (address + (uint32_t)i < COPRO_FIFO) {
            const uint32_t tag = ((address + (uint32_t)i - VF2_COPRO_PORT_BASE) >> 4u) & 0xffu;

            word = (word & UINT32_C(0x800fffff)) | (tag << 23u);
        }
        status = accept_word(device, word);
        if (status != VF2_OK) return fail(device, status);
    }
    return VF2_OK;
}

static vf2_status fighter_read(void *opaque, uint32_t address, void *destination, size_t size)
{
    vf2_tgp_fighter_device *device = opaque;
    uint8_t *bytes = destination;
    unsigned needed;

    if (address < COPRO_FIFO || !port_contains(address, size)) return VF2_ERROR_UNSUPPORTED;
    if (device->error != VF2_OK) return fail(device, device->error);
    if (destination == NULL || size == 0u || size > 16u ||
        (size > 2u && size % 4u != 0u))
        return fail(device, VF2_ERROR_BAD_SIZE);
    needed = size < 4u ? 1u : (unsigned)(size / 4u);
    if (device->reply_count < needed) return fail(device, VF2_ERROR_OUT_OF_BOUNDS);
    for (size_t i = 0u; i < size; i += 4u) {
        const uint32_t word = device->replies[device->reply_head];

        device->reply_head = (device->reply_head + 1u) % VF2_TGP_FIGHTER_MAX_REPLY;
        --device->reply_count;
        for (unsigned j = 0u; j < 4u && i + j < size; ++j)
            bytes[i + j] = (uint8_t)(word >> (8u * j));
    }
    return VF2_OK;
}

vf2_status vf2_tgp_fighter_attach(vf2_tgp_fighter_device *device,
                                  vf2_model2a *machine, vf2_tgp *tgp)
{
    if (device == NULL || machine == NULL || tgp == NULL)
        return VF2_ERROR_INVALID_ARGUMENT;
    if (machine->copro_read_callback != NULL || machine->copro_write_callback != NULL)
        return VF2_ERROR_UNSUPPORTED;

    memset(device, 0, sizeof(*device));
    device->machine = machine;
    device->tgp = tgp;
    reset_gameplay(device);
    return vf2_model2a_set_copro_callbacks(machine, fighter_read, fighter_write, device);
}

void vf2_tgp_fighter_detach(vf2_tgp_fighter_device *device)
{
    if (device == NULL || device->machine == NULL) return;
    if (device->machine->copro_callback_context == device)
        (void)vf2_model2a_set_copro_callbacks(device->machine, NULL, NULL, NULL);
    device->machine = NULL;
}
