#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vf2/i960/executor.h"
#include "vf2/i960/snapshot.h"
#include "vf2/model2a.h"
#include "vf2/rom.h"
#include "vf2/status.h"
#include "vf2/version.h"
#include "../vf2i960/tgp_lle.h"

#define VF2_PROBE_MAX_MUTATIONS 128u
#define VF2_PROBE_MAX_READS 128u

typedef enum vf2_probe_mutation_kind {
    VF2_PROBE_MUTATION_REGISTER = 0,
    VF2_PROBE_MUTATION_U8,
    VF2_PROBE_MUTATION_U16,
    VF2_PROBE_MUTATION_U32
} vf2_probe_mutation_kind;

typedef struct vf2_probe_mutation {
    vf2_probe_mutation_kind kind;
    uint32_t target;
    uint32_t value;
} vf2_probe_mutation;

typedef struct vf2_probe_options {
    const char *rom_directory;
    const char *snapshot_path;
    const char *output_snapshot_path;
    uint32_t stop_address;
    uint64_t max_steps;
    int has_stop_address;
    int has_set_ip;
    uint32_t set_ip;
    int trace;
    int memory_trace;
    int dump_registers;
    int has_raise_irq;
    int has_enter_interrupt;
    uint32_t raise_irq_mask;
    uint32_t enter_interrupt_vector;
    uint32_t enter_interrupt_level;
    int has_input;
    uint32_t input;
    vf2_probe_mutation mutations[VF2_PROBE_MAX_MUTATIONS];
    size_t mutation_count;
    uint32_t reads_u32[VF2_PROBE_MAX_READS];
    size_t read_u32_count;
} vf2_probe_options;

typedef struct vf2_probe_trace_context {
    int enabled;
    int memory_enabled;
    const vf2_i960_cpu *cpu;
} vf2_probe_trace_context;

static void print_usage(FILE *stream, const char *program)
{
    fprintf(
        stream,
        "vf2probe v%s\n"
        "Usage: %s --rom-dir <dir> --snapshot <file> [options]\n"
        "Options:\n"
        "  --until <address>          stop when IP reaches address\n"
        "  --max-steps <count>        instruction limit (default 100000)\n"
        "  --set-reg <reg=value>      mutate r0..r31, g0..g15 or fp\n"
        "  --set-ip <address>         force the instruction pointer\n"
        "  --set-u8 <addr=value>      mutate one byte\n"
        "  --set-u16 <addr=value>     mutate little-endian 16-bit value\n"
        "  --set-u32 <addr=value>     mutate little-endian 32-bit value\n"
        "  --read-u32 <address>       include final 32-bit memory value\n"
        "  --output-snapshot <file>   save the resulting CPU/machine state\n"
        "  --raise-irq <bits>         raise interrupt lines once after restore\n"
        "  --enter-interrupt <v=l>    enter interrupt vector v at level l once\n"
        "  --input <mask>              hold host input mask during execution\n"
        "  --trace                    emit one JSON record per instruction\n"
        "  --memory-trace             emit successful bus accesses plus steps\n"
        "  --dump-regs                include the final register file and\n"
        "                            compare/local-frame state in the final record\n",
        VF2_VERSION_STRING,
        program
    );
}

static int parse_u64(const char *text, uint64_t *value)
{
    char *end = NULL;
    unsigned long long parsed = 0u;
    if (text == NULL || value == NULL || text[0] == '\0') {
        return 0;
    }
    errno = 0;
    parsed = strtoull(text, &end, 0);
    if (errno != 0 || end == text || *end != '\0') {
        return 0;
    }
    *value = (uint64_t)parsed;
    return 1;
}

static int parse_u32(const char *text, uint32_t *value)
{
    uint64_t parsed = 0u;
    if (!parse_u64(text, &parsed) || parsed > UINT32_MAX) {
        return 0;
    }
    *value = (uint32_t)parsed;
    return 1;
}

static int parse_u32_value(const char *text, uint32_t *value)
{
    char *end = NULL;
    long long parsed = 0;
    if (text == NULL || value == NULL || text[0] == '\0') {
        return 0;
    }
    if (text[0] != '-') {
        return parse_u32(text, value);
    }
    errno = 0;
    parsed = strtoll(text, &end, 0);
    if (errno != 0 || end == text || *end != '\0' ||
        parsed < (long long)INT32_MIN || parsed > -1) {
        return 0;
    }
    *value = (uint32_t)(int32_t)parsed;
    return 1;
}

static int parse_register(const char *text, uint32_t *index)
{
    uint32_t parsed = 0u;
    if (text == NULL || index == NULL) {
        return 0;
    }
    if (strcmp(text, "fp") == 0) {
        *index = VF2_I960_FP_REGISTER;
        return 1;
    }
    if (text[0] == 'r' && parse_u32(text + 1, &parsed) &&
        parsed < VF2_I960_REGISTER_COUNT) {
        *index = parsed;
        return 1;
    }
    if (text[0] == 'g' && parse_u32(text + 1, &parsed) && parsed < 16u) {
        *index = VF2_I960_G0_REGISTER + parsed;
        return 1;
    }
    return 0;
}

static int parse_assignment(
    const char *text,
    char *left,
    size_t left_size,
    uint32_t *value
)
{
    const char *equals = text != NULL ? strchr(text, '=') : NULL;
    size_t length = 0u;
    if (equals == NULL || equals == text || left == NULL || left_size == 0u ||
        value == NULL) {
        return 0;
    }
    length = (size_t)(equals - text);
    if (length >= left_size) {
        return 0;
    }
    memcpy(left, text, length);
    left[length] = '\0';
    return parse_u32_value(equals + 1, value);
}

static int append_mutation(
    vf2_probe_options *options,
    vf2_probe_mutation_kind kind,
    uint32_t target,
    uint32_t value
)
{
    vf2_probe_mutation *mutation = NULL;
    if (options->mutation_count >= VF2_PROBE_MAX_MUTATIONS) {
        /*
         * This used to return a bare 0, which made the caller print the
         * whole usage block with no indication of which argument was
         * rejected. A run that seeds a 360-byte source needs 90 words here
         * plus register pins, and the limit is easy to cross by accident.
         * Say what went wrong and how many were already accepted.
         */
        fprintf(
            stderr,
            "vf2probe: too many mutations - at most %u of --set-reg / "
            "--set-u8 / --set-u16 / --set-u32 are accepted, and %u were "
            "already given\n",
            VF2_PROBE_MAX_MUTATIONS,
            (unsigned)options->mutation_count
        );
        return 0;
    }
    mutation = &options->mutations[options->mutation_count++];
    mutation->kind = kind;
    mutation->target = target;
    mutation->value = value;
    return 1;
}

static int parse_options(int argc, char **argv, vf2_probe_options *options)
{
    int index = 1;
    memset(options, 0, sizeof(*options));
    options->max_steps = UINT64_C(100000);

    while (index < argc) {
        const char *argument = argv[index];
        if (strcmp(argument, "--help") == 0 || strcmp(argument, "-h") == 0) {
            return -1;
        }
        if (strcmp(argument, "--rom-dir") == 0 && index + 1 < argc) {
            options->rom_directory = argv[++index];
        } else if (strcmp(argument, "--snapshot") == 0 && index + 1 < argc) {
            options->snapshot_path = argv[++index];
        } else if (strcmp(argument, "--output-snapshot") == 0 && index + 1 < argc) {
            options->output_snapshot_path = argv[++index];
        } else if (strcmp(argument, "--until") == 0 && index + 1 < argc) {
            if (!parse_u32(argv[++index], &options->stop_address)) {
                return 0;
            }
            options->has_stop_address = 1;
        } else if (strcmp(argument, "--max-steps") == 0 && index + 1 < argc) {
            if (!parse_u64(argv[++index], &options->max_steps)) {
                return 0;
            }
        } else if (strcmp(argument, "--trace") == 0) {
            options->trace = 1;
        } else if (strcmp(argument, "--memory-trace") == 0) {
            options->memory_trace = 1;
        } else if (strcmp(argument, "--dump-regs") == 0) {
            options->dump_registers = 1;
        } else if (strcmp(argument, "--raise-irq") == 0 && index + 1 < argc) {
            if (!parse_u32(argv[++index], &options->raise_irq_mask)) {
                return 0;
            }
            options->has_raise_irq = 1;
        } else if (strcmp(argument, "--input") == 0 && index + 1 < argc) {
            if (!parse_u32(argv[++index], &options->input)) {
                return 0;
            }
            options->has_input = 1;
        } else if (strcmp(argument, "--enter-interrupt") == 0 && index + 1 < argc) {
            char left[64];
            uint32_t vector = 0u;
            uint32_t level = 0u;
            if (!parse_assignment(argv[++index], left, sizeof(left), &level)) {
                return 0;
            }
            if (!parse_u32(left, &vector)) {
                return 0;
            }
            options->enter_interrupt_vector = vector;
            options->enter_interrupt_level = level;
            options->has_enter_interrupt = 1;
        } else if ((strcmp(argument, "--set-reg") == 0 ||
                    strcmp(argument, "--set-u8") == 0 ||
                    strcmp(argument, "--set-u16") == 0 ||
                    strcmp(argument, "--set-u32") == 0) &&
                   index + 1 < argc) {
            char left[64];
            uint32_t target = 0u;
            uint32_t value = 0u;
            vf2_probe_mutation_kind kind = VF2_PROBE_MUTATION_U32;
            if (!parse_assignment(argv[++index], left, sizeof(left), &value)) {
                return 0;
            }
            if (strcmp(argument, "--set-reg") == 0) {
                kind = VF2_PROBE_MUTATION_REGISTER;
                if (!parse_register(left, &target)) {
                    return 0;
                }
            } else {
                if (!parse_u32(left, &target)) {
                    return 0;
                }
                if (strcmp(argument, "--set-u8") == 0) {
                    kind = VF2_PROBE_MUTATION_U8;
                    if (value > UINT8_MAX) {
                        return 0;
                    }
                } else if (strcmp(argument, "--set-u16") == 0) {
                    kind = VF2_PROBE_MUTATION_U16;
                    if (value > UINT16_MAX) {
                        return 0;
                    }
                }
            }
            if (!append_mutation(options, kind, target, value)) {
                return 0;
            }
        } else if (strcmp(argument, "--set-ip") == 0 && index + 1 < argc) {
            if (!parse_u32(argv[++index], &options->set_ip)) {
                return 0;
            }
            options->has_set_ip = 1;
        } else if (strcmp(argument, "--read-u32") == 0 && index + 1 < argc) {
            if (options->read_u32_count >= VF2_PROBE_MAX_READS ||
                !parse_u32(argv[++index], &options->reads_u32[options->read_u32_count])) {
                return 0;
            }
            ++options->read_u32_count;
        } else {
            return 0;
        }
        ++index;
    }

    return options->rom_directory != NULL && options->snapshot_path != NULL;
}

static vf2_status initialize_machine(
    vf2_model2a *machine,
    const uint8_t *main_rom,
    size_t main_rom_size,
    const uint8_t *main_data,
    size_t main_data_size
)
{
    vf2_status status = VF2_OK;
    memset(machine, 0, sizeof(*machine));
    if (!vf2_model2a_initialize(machine)) {
        return VF2_ERROR_OUT_OF_MEMORY;
    }
    status = vf2_model2a_attach_main_rom(machine, main_rom, main_rom_size);
    if (status == VF2_OK) {
        status = vf2_model2a_attach_main_data(machine, main_data, main_data_size);
    }
    if (status != VF2_OK) {
        vf2_model2a_shutdown(machine);
    }
    return status;
}

static vf2_status apply_mutation(
    vf2_model2a *machine,
    vf2_i960_cpu *cpu,
    const vf2_probe_mutation *mutation
)
{
    uint8_t bytes[4];
    if (mutation->kind == VF2_PROBE_MUTATION_REGISTER) {
        cpu->registers[mutation->target] = mutation->value;
        return VF2_OK;
    }
    bytes[0] = (uint8_t)(mutation->value & 0xffu);
    bytes[1] = (uint8_t)((mutation->value >> 8u) & 0xffu);
    bytes[2] = (uint8_t)((mutation->value >> 16u) & 0xffu);
    bytes[3] = (uint8_t)((mutation->value >> 24u) & 0xffu);
    if (mutation->kind == VF2_PROBE_MUTATION_U8) {
        return vf2_model2a_write(machine, mutation->target, bytes, 1u);
    }
    if (mutation->kind == VF2_PROBE_MUTATION_U16) {
        return vf2_model2a_write(machine, mutation->target, bytes, 2u);
    }
    return vf2_model2a_write(machine, mutation->target, bytes, 4u);
}

static void trace_callback(
    const vf2_i960_trace_event *event,
    const vf2_i960_cpu *cpu,
    void *user_data
)
{
    vf2_probe_trace_context *context = (vf2_probe_trace_context *)user_data;
    if (context == NULL || !context->enabled || event == NULL || cpu == NULL) {
        return;
    }
    printf(
        "{\"type\":\"step\",\"step\":%" PRIu64
        ",\"ip_before\":%u,\"ip_after\":%u,\"size\":%u,\"mnemonic\":\"%s\""
        ",\"compare\":%u,\"arith\":%u}\n",
        event->step,
        event->ip_before,
        event->ip_after,
        (unsigned)event->instruction.size,
        event->instruction.mnemonic,
        (unsigned)cpu->compare_result,
        (unsigned)cpu->arithmetic_control
    );
}

static void memory_callback(
    const vf2_model2a_memory_access *access,
    void *user_data
)
{
    vf2_probe_trace_context *context = (vf2_probe_trace_context *)user_data;
    const uint8_t *bytes = NULL;
    size_t index = 0u;
    uint64_t step = 0u;
    if (context == NULL || !context->memory_enabled || context->cpu == NULL ||
        access == NULL || access->data == NULL) {
        return;
    }
    bytes = (const uint8_t *)access->data;
    step = context->cpu->executed_instructions + UINT64_C(1);
    printf(
        "{\"type\":\"memory\",\"step\":%" PRIu64
        ",\"kind\":\"%s\",\"address\":%u,\"size\":%zu,\"bytes\":\"",
        step,
        access->kind == VF2_MODEL2A_MEMORY_READ ? "read" : "write",
        access->address,
        access->size
    );
    for (index = 0u; index < access->size; ++index) {
        printf("%02x", (unsigned)bytes[index]);
    }
    puts("\"}");
}

static const char *compare_result_name(vf2_i960_compare_result result)
{
    switch (result) {
    case VF2_I960_COMPARE_NONE:
        return "none";
    case VF2_I960_COMPARE_LESS:
        return "less";
    case VF2_I960_COMPARE_EQUAL:
        return "equal";
    case VF2_I960_COMPARE_GREATER:
        return "greater";
    case VF2_I960_COMPARE_OVERFLOW:
        return "overflow";
    default:
        return "unknown";
    }
}

/*
 * The i960 register file is a flat 32-entry array: r0..r15 at 0..15,
 * g0..g14 at 16..30 and fp at 31. Name the entries the way --set-reg spells
 * them so a dumped contract can be replayed as mutations without a second
 * lookup table.
 */
static void print_register_name(size_t index, char *buffer, size_t buffer_size)
{
    if (index == VF2_I960_FP_REGISTER) {
        snprintf(buffer, buffer_size, "fp");
    } else if (index >= VF2_I960_G0_REGISTER) {
        snprintf(
            buffer, buffer_size, "g%u",
            (unsigned)(index - VF2_I960_G0_REGISTER)
        );
    } else {
        snprintf(buffer, buffer_size, "r%u", (unsigned)index);
    }
}

static void print_final(
    const vf2_probe_options *options,
    const vf2_i960_cpu *cpu,
    const vf2_model2a *machine,
    const vf2_i960_run_result *run_result
)
{
    size_t index = 0u;
    printf(
        "{\"type\":\"final\",\"status\":\"%s\",\"halt_reason\":\"%s\","
        "\"ip\":%u,\"run_instructions\":%" PRIu64
        ",\"executed_instructions\":%" PRIu64
        ",\"procedure_calls\":%" PRIu64 ",\"procedure_returns\":%" PRIu64
        ",\"reads_u32\":[",
        vf2_status_string(run_result->status),
        vf2_i960_halt_reason_name(run_result->halt_reason),
        cpu->ip,
        run_result->executed_instructions,
        cpu->executed_instructions,
        cpu->procedure_calls,
        cpu->procedure_returns
    );
    for (index = 0u; index < options->read_u32_count; ++index) {
        uint32_t value = 0u;
        vf2_status status = vf2_model2a_read_u32(
            machine, options->reads_u32[index], &value
        );
        if (index != 0u) {
            putchar(',');
        }
        if (status == VF2_OK) {
            printf(
                "{\"address\":%u,\"value\":%u}",
                options->reads_u32[index],
                value
            );
        } else {
            printf(
                "{\"address\":%u,\"error\":\"%s\"}",
                options->reads_u32[index],
                vf2_status_string(status)
            );
        }
    }
    if (options->dump_registers) {
        /*
         * A recovery's contract includes the register poststate, the compare
         * state and the local frame depth, not just the memory image. Until
         * this existed there was no way to read them back out of a run:
         * --trace records only ip/size/mnemonic, and the trace callback was
         * handed the whole CPU and ignored it.
         */
        printf("],\"compare\":\"%s\",\"local_frame_depth\":%u",
               compare_result_name(cpu->compare_result),
               cpu->local_frame_depth);
        printf(",\"registers\":{");
        for (index = 0u; index < VF2_I960_REGISTER_COUNT; ++index) {
            char name[8];
            print_register_name(index, name, sizeof(name));
            printf("%s\"%s\":%u", index != 0u ? "," : "", name,
                   cpu->registers[index]);
        }
        /* Close the registers object and then the record object. */
        puts("}}");
        return;
    }
    puts("]}");
}

static vf2_status write_output_snapshot(
    const char *path,
    const vf2_i960_cpu *cpu,
    const vf2_model2a *machine
)
{
    vf2_i960_snapshot output;
    vf2_status status = VF2_OK;
    if (path == NULL) {
        return VF2_OK;
    }
    vf2_i960_snapshot_init(&output);
    status = vf2_i960_snapshot_capture(&output, cpu, machine);
    if (status == VF2_OK) {
        status = vf2_i960_snapshot_write_file(&output, path);
    }
    vf2_i960_snapshot_destroy(&output);
    return status;
}

/* Opt-in TGP device (VF2_TGP_LLE=1), as in vf2i960 boot-trace/coverage:
 * the input snapshot needs its <snapshot>.tgp sidecar, and an output
 * snapshot gets one. */
static vf2_tgp_lle probe_tgp;
static uint8_t *probe_tgp_tables;

static int probe_tgp_enabled(void)
{
    const char *mode = getenv("VF2_TGP_LLE");
    return mode != NULL && mode[0] != '\0' && strcmp(mode, "0") != 0;
}

static vf2_status probe_tgp_attach(
    vf2_model2a *machine, const char *rom_directory, const char *snapshot_path
)
{
    char sidecar[4096];
    size_t tables_size = 0u;
    vf2_status status;
    if (!probe_tgp_enabled()) return VF2_OK;
    status = vf2_romset_build_region(rom_directory, VF2_REGION_COPRO_TGP_TABLES,
                                     &probe_tgp_tables, &tables_size);
    if (status != VF2_OK) return status;
    probe_tgp.trace = getenv("VF2_TGP_TRACE") != NULL ? stderr : NULL;
    probe_tgp.machine = machine;
    vf2_tgp_lle_init(&probe_tgp, probe_tgp_tables, tables_size);
    snprintf(sidecar, sizeof(sidecar), "%s.tgp", snapshot_path);
    status = vf2_tgp_lle_read_file(&probe_tgp, sidecar);
    if (status != VF2_OK) {
        fprintf(stderr, "TGP device: cannot read %s\n", sidecar);
        return status;
    }
    return vf2_tgp_lle_attach(&probe_tgp, machine);
}

static vf2_status probe_tgp_finish(
    vf2_model2a *machine, const char *output_snapshot_path, int write_sidecar
)
{
    vf2_status status = VF2_OK;
    if (!probe_tgp_enabled()) return VF2_OK;
    if (probe_tgp.stop_reason[0] != '\0')
        fprintf(stderr, "TGP device stop: %s\n", probe_tgp.stop_reason);
    if (write_sidecar && output_snapshot_path != NULL) {
        char sidecar[4096];
        snprintf(sidecar, sizeof(sidecar), "%s.tgp", output_snapshot_path);
        status = vf2_tgp_lle_write_file(&probe_tgp, sidecar);
    }
    vf2_tgp_lle_detach(machine);
    free(probe_tgp_tables);
    probe_tgp_tables = NULL;
    return status;
}

int main(int argc, char **argv)
{
    vf2_probe_options options;
    vf2_verify_summary verify_summary;
    vf2_i960_snapshot snapshot;
    vf2_model2a machine;
    vf2_i960_cpu cpu;
    vf2_i960_run_options run_options;
    vf2_i960_run_result run_result;
    vf2_probe_trace_context trace_context;
    uint8_t *main_rom = NULL;
    size_t main_rom_size = 0u;
    uint8_t *main_data = NULL;
    size_t main_data_size = 0u;
    size_t index = 0u;
    int machine_initialized = 0;
    int parsed = 0;
    vf2_status status = VF2_OK;

    memset(&verify_summary, 0, sizeof(verify_summary));
    memset(&machine, 0, sizeof(machine));
    memset(&cpu, 0, sizeof(cpu));
    memset(&run_options, 0, sizeof(run_options));
    memset(&run_result, 0, sizeof(run_result));
    memset(&trace_context, 0, sizeof(trace_context));
    vf2_i960_snapshot_init(&snapshot);

    parsed = parse_options(argc, argv, &options);
    if (parsed < 0) {
        print_usage(stdout, argv[0]);
        return EXIT_SUCCESS;
    }
    if (parsed == 0) {
        print_usage(stderr, argv[0]);
        return EXIT_FAILURE;
    }

    status = vf2_romset_verify(options.rom_directory, NULL, &verify_summary);
    if (status == VF2_OK) {
        status = vf2_romset_build_region(
            options.rom_directory, VF2_REGION_MAINCPU, &main_rom, &main_rom_size
        );
    }
    if (status == VF2_OK) {
        status = vf2_romset_build_region(
            options.rom_directory, VF2_REGION_MAIN_DATA, &main_data, &main_data_size
        );
    }
    if (status == VF2_OK) {
        status = initialize_machine(
            &machine, main_rom, main_rom_size, main_data, main_data_size
        );
        machine_initialized = status == VF2_OK;
    }
    if (status == VF2_OK) {
        status = vf2_i960_snapshot_read_file(&snapshot, options.snapshot_path);
    }
    if (status == VF2_OK) {
        status = vf2_i960_snapshot_restore(&snapshot, &cpu, &machine);
    }
    if (status == VF2_OK) {
        status = probe_tgp_attach(&machine, options.rom_directory,
                                  options.snapshot_path);
    }
    for (index = 0u; status == VF2_OK && index < options.mutation_count; ++index) {
        status = apply_mutation(&machine, &cpu, &options.mutations[index]);
    }
    if (status == VF2_OK && options.has_set_ip) {
        cpu.ip = options.set_ip;
    }
    if (status == VF2_OK && options.has_input) {
        status = vf2_model2a_set_input(&machine, options.input);
    }
    if (status == VF2_OK && options.has_raise_irq) {
        status = vf2_model2a_raise_interrupt(&machine, options.raise_irq_mask);
    }
    if (status == VF2_OK && options.has_enter_interrupt) {
        status = vf2_i960_cpu_enter_interrupt(
            &cpu, &machine,
            options.enter_interrupt_vector,
            options.enter_interrupt_level
        );
    }

    if (status == VF2_OK) {
        trace_context.enabled = options.trace || options.memory_trace;
        trace_context.memory_enabled = options.memory_trace;
        trace_context.cpu = &cpu;
        if (options.memory_trace) {
            status = vf2_model2a_set_memory_observer(
                &machine, memory_callback, &trace_context
            );
        }
    }
    if (status == VF2_OK) {
        run_options.stop_address = options.has_stop_address ? options.stop_address : UINT32_MAX;
        run_options.max_steps = options.max_steps;
        run_options.stop_on_self_branch = true;
        run_options.trace_callback = trace_context.enabled ? trace_callback : NULL;
        run_options.trace_user_data = &trace_context;
        status = vf2_i960_run(&cpu, &machine, &run_options, &run_result);
    } else {
        run_result.status = status;
        run_result.halt_reason = VF2_I960_HALT_NONE;
    }

    if (options.memory_trace && machine_initialized) {
        vf2_status observer_status = vf2_model2a_set_memory_observer(
            &machine, NULL, NULL
        );
        if (status == VF2_OK && observer_status != VF2_OK) {
            status = observer_status;
            run_result.status = observer_status;
        }
    }

    if (status == VF2_OK) {
        status = write_output_snapshot(options.output_snapshot_path, &cpu, &machine);
        if (status != VF2_OK) {
            run_result.status = status;
        }
    }

    if (machine_initialized) {
        vf2_status tgp_status = probe_tgp_finish(
            &machine, options.output_snapshot_path, status == VF2_OK);
        if (status == VF2_OK && tgp_status != VF2_OK) status = tgp_status;
    }
    print_final(&options, &cpu, &machine, &run_result);

    if (machine_initialized) {
        vf2_model2a_shutdown(&machine);
    }
    vf2_i960_snapshot_destroy(&snapshot);
    free(main_data);
    free(main_rom);
    return status == VF2_OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
