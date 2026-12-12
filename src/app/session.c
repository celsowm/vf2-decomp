#include "vf2/session.h"

#include <stdlib.h>
#include <string.h>

#include "vf2/game.h"
#include "vf2/hybrid/frame_wait.h"
#include "vf2/hybrid/player.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"
#include "vf2/tile.h"
#include "vf2/tgp_fighter_device.h"

struct vf2_session {
    uint8_t *maincpu;
    uint8_t *tables;
    uint8_t *copro_data;
    uint8_t *polygons;
    uint8_t *textures;
    uint8_t *audio_rom;
    uint8_t *sample_rom;
    vf2_model2a machine;
    vf2_i960_cpu cpu;
    vf2_native_runtime_state runtime;
    vf2_hybrid_frame_wait_state oracle_frame_wait;
    vf2_i960_snapshot snapshot;
    vf2_game game;
    vf2_tgp_fighter_device fighter_device;
    vf2_tgp fighter_tables;
    vf2_tgp_materials materials;
    uint32_t *pixels;
    int have_frame;
    int machine_ready;
    int audio_ready;
    vf2_status audio_status;
    uint32_t last_input;
    /* Sticky: set once the recovered native runtime runs a frame in this
     * session. The sound-drain service executes raw interpreter code on the
     * session CPU, which is only a verified operation on interpreter-driven
     * state, so it fails closed here (v0853). */
    int stepped_native;
    /* Nonzero ONLY during one original vf2_i960_step in the oracle.
     * The memory observer may ask which ORIGINAL instruction caused
     * the currently observed bus access, without guessing cpu.ip
     * after branches or interrupt entry. */
    int oracle_instruction_active;
    uint32_t oracle_instruction_ip;
    /* cpu.executed_instructions carried by the start snapshot (boot to the
     * cold dispatch).  Instruction counts are reported relative to this so the
     * split reflects only what this session ran.  interpreted starts at 0: it
     * is not part of the serialized snapshot. */
    uint64_t executed_baseline;
};

static vf2_status build_region(
    const char *dir, vf2_region_id region, uint8_t **data, size_t *size
)
{
    return vf2_romset_build_region(dir, region, data, size);
}

vf2_status vf2_session_open(
    const char *rom_directory,
    const char *snapshot_path,
    vf2_session **out_session
)
{
    vf2_session *s = NULL;
    uint8_t *main_data = NULL;
    size_t maincpu_size = 0u, main_data_size = 0u, tables_size = 0u;
    size_t copro_size = 0u, poly_size = 0u, audio_size = 0u, sample_size = 0u;
    vf2_status st = VF2_OK;

    if (rom_directory == NULL || snapshot_path == NULL || out_session == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    *out_session = NULL;
    s = (vf2_session *)calloc(1u, sizeof(*s));
    if (s == NULL) {
        return VF2_ERROR_OUT_OF_MEMORY;
    }
    vf2_i960_snapshot_init(&s->snapshot);

    st = build_region(rom_directory, VF2_REGION_MAINCPU, &s->maincpu, &maincpu_size);
    if (st == VF2_OK) st = build_region(rom_directory, VF2_REGION_MAIN_DATA, &main_data, &main_data_size);
    if (st == VF2_OK) st = build_region(rom_directory, VF2_REGION_COPRO_TGP_TABLES, &s->tables, &tables_size);
    if (st == VF2_OK) st = build_region(rom_directory, VF2_REGION_COPRO_DATA, &s->copro_data, &copro_size);
    if (st == VF2_OK) st = build_region(rom_directory, VF2_REGION_POLYGONS, &s->polygons, &poly_size);
    if (st == VF2_OK) st = build_region(rom_directory, VF2_REGION_AUDIOCPU, &s->audio_rom, &audio_size);
    if (st == VF2_OK) st = build_region(rom_directory, VF2_REGION_SAMPLES, &s->sample_rom, &sample_size);
    if (st == VF2_OK) {
        st = vf2_model2a_initialize(&s->machine) != 0
            ? VF2_OK : VF2_ERROR_OUT_OF_MEMORY;
        s->machine_ready = (st == VF2_OK);
    }
    if (st == VF2_OK) st = vf2_model2a_attach_main_rom(&s->machine, s->maincpu, maincpu_size);
    if (st == VF2_OK) {
        st = vf2_model2a_take_main_data(&s->machine, main_data, main_data_size);
        if (st == VF2_OK) main_data = NULL;
    }
    if (st == VF2_OK) st = vf2_i960_snapshot_read_file(&s->snapshot, snapshot_path);
    if (st == VF2_OK) st = vf2_i960_snapshot_restore(&s->snapshot, &s->cpu, &s->machine);
    if (st == VF2_OK) st = vf2_native_runtime_initialize(&s->runtime, 4u);
    if (st == VF2_OK) {
        st = vf2_hybrid_frame_wait_initialize(&s->oracle_frame_wait, 4u);
    }
    if (st == VF2_OK) st = vf2_game_initialize(&s->game);
    if (st == VF2_OK) {
        st = vf2_game_attach_graphics(
            &s->game, VF2_SESSION_WIDTH, VF2_SESSION_HEIGHT, s->tables,
            tables_size, s->copro_data, copro_size, s->polygons, poly_size
        );
    }
    if (st == VF2_OK) {
        /* Sound-board boot is real-ROM clean (v0825 S4a/8b: init OK
         * on the 0x80000 audio + 8MB sample regions; session-attach
         * leg pins attach + render determinism). No in-session
         * producer keys voices yet (8a hunt: unmapped), so session
         * audio renders init-state silence until the dispatch
         * bridge lands. Status is still reported for that reason. */
        s->audio_status = vf2_game_attach_audio(
            &s->game, s->audio_rom, audio_size, s->sample_rom, sample_size
        );
        s->audio_ready = (s->audio_status == VF2_OK);
    }
    if (st == VF2_OK) {
        st = vf2_game_attach_native_runtime(
            &s->game, &s->machine, &s->cpu, &s->runtime
        );
    }
    if (st == VF2_OK) {
        s->pixels = (uint32_t *)calloc(
            (size_t)VF2_SESSION_WIDTH * VF2_SESSION_HEIGHT, sizeof(uint32_t)
        );
        if (s->pixels == NULL) st = VF2_ERROR_OUT_OF_MEMORY;
    }
    free(main_data);
    if (st != VF2_OK) {
        vf2_session_close(s);
        return st;
    }
    s->executed_baseline = s->cpu.executed_instructions;
    *out_session = s;
    return VF2_OK;
}

vf2_status vf2_session_open_stage_two(const char *rom_directory, const char *opening,
                                     const char *affine_seed, vf2_session **out_session)
{
    vf2_tgp_affine_state initial;
    vf2_session *s = NULL;
    uint8_t stage = 0u, phase = 0u, motion_writer = 0u;
    vf2_status st;
    if (!out_session || !affine_seed) return VF2_ERROR_INVALID_ARGUMENT;
    *out_session = NULL;
    st = vf2_tgp_affine_seed_read(&initial, affine_seed);
    if (st != VF2_OK) return st;
    st = vf2_session_open(rom_directory, opening, &s);
    if (st != VF2_OK) return st;
    st = vf2_model2a_read(&s->machine, 0x500054u, &stage, 1u);
    if (st == VF2_OK) st = vf2_model2a_read(&s->machine, 0x500030u, &phase, 1u);
    if (st == VF2_OK) st = vf2_model2a_read(&s->machine, 0x5001e4u, &motion_writer, 1u);
    if (st == VF2_OK && (stage != 2u || phase != 1u || s->cpu.ip != 0xa010u ||
                         initial.motion_cursor * 4u != motion_writer))
        st = VF2_ERROR_UNSUPPORTED;
    if (st == VF2_OK)
        st = vf2_tgp_initialize(&s->fighter_tables, s->game.tgp->tables,
                                s->game.tgp->tables_size, NULL, 0u);
    /* CPU-to-TGP function words are arithmetic, not display packets.
     * The renderer still reads the geometry ring after each frame. */
    if (st == VF2_OK)
        st = vf2_model2a_set_copro_callbacks(&s->machine, NULL, NULL, NULL);
    if (st == VF2_OK)
        st = vf2_tgp_fighter_attach(&s->fighter_device, &s->machine, &s->fighter_tables);
    size_t texture_size = 0u;
    if (st == VF2_OK)
        st = build_region(rom_directory, VF2_REGION_TEXTURES, &s->textures, &texture_size);
    if (st != VF2_OK) {
        vf2_session_close(s);
        return st;
    }
    s->fighter_device.affine = initial;
    s->cpu.forbid_interpreter = true;
    s->runtime.split_stage_two_wrapper = 1;
    s->runtime.presentation_boundary = 0xa010u;
    s->machine.geometry_function_ports = 1;
    vf2_tgp_materials *const materials = &s->materials;
    materials->texture_rom = s->textures;
    materials->texture_rom_size = texture_size;
    materials->sheet[0] = s->machine.texture_ram0;
    materials->sheet[1] = s->machine.texture_ram1;
    materials->sheet_size[0] = s->machine.texture_ram0_size;
    materials->sheet_size[1] = s->machine.texture_ram1_size;
    materials->palette = s->machine.palette_ram;
    materials->palette_size = s->machine.palette_ram_size;
    /* The current board map keeps the 0x01810000 window in the larger
     * palette backing store, where the original boot writes and snapshot
     * already put the translation table. Read the same bytes as the CPU. */
    materials->translation = s->machine.palette_ram +
        (VF2_COLOR_TRANSLATION_BASE - VF2_PALETTE_RAM_BASE);
    materials->translation_size = VF2_COLOR_TRANSLATION_SIZE;
    materials->luma = s->machine.luma_ram;
    materials->luma_size = s->machine.luma_ram_size;
    materials->light[2] = 1.0f;
    s->game.tgp->materials = materials;
    *out_session = s;
    return VF2_OK;
}

vf2_status vf2_session_step(vf2_session *s, uint32_t input)
{
    vf2_native_runtime_run_report report;
    vf2_status st;

    if (s == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    /* The recovered native runtime taints the session for the sound-drain
     * service even if the frame fails midway. */
    s->stepped_native = 1;
    memset(&report, 0, sizeof(report));
    st = vf2_game_set_input(&s->game, input);
    if (st != VF2_OK) return st;
    s->last_input = input;
    st = vf2_game_run_native_frame(&s->game, 100000u, &report);
    if (st != VF2_OK) return st;
    st = vf2_game_read_pixels(
        &s->game, s->pixels, (size_t)VF2_SESSION_WIDTH * VF2_SESSION_HEIGHT
    );
    if (st == VF2_OK && s->machine.geometry_function_ports)
        st = vf2_tile_composite_fight_hud(
            s->machine.tile_ram, s->machine.tile_ram_size,
            s->machine.palette_ram, s->machine.palette_ram_size,
            s->pixels, VF2_SESSION_WIDTH, VF2_SESSION_HEIGHT
        );
    s->have_frame = (st == VF2_OK);
    return st;
}

vf2_status vf2_session_step_oracle(vf2_session *s, uint32_t input)
{
    /* HLE-TEMP (validation oracle; never shipped): advance one frame through
     * the pure i960 interpreter instead of the recovered runtime, driving the
     * frame interrupt with the same host-side scheduler the native path uses
     * (vf2_hybrid_frame_wait_observe, four visits to a frame-wait spin).  The
     * machine, ROM regions and start snapshot are those of this session, so a
     * per-frame work-RAM digest that equals vf2_session_step's digest proves
     * the recovered C reproduces the interpreter.  Returns with the CPU at the
     * vector-12 handler entry, exactly where vf2_session_step stops. */
    const uint64_t per_frame_budget = UINT64_C(50000000);
    uint64_t steps = 0u;
    vf2_status st;

    if (s == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    st = vf2_model2a_set_input(&s->machine, input);
    if (st != VF2_OK) return st;
    s->last_input = input;
    for (;;) {
        vf2_hybrid_frame_wait_report wait_report;
        st = vf2_hybrid_frame_wait_observe(
            &s->machine, &s->cpu, &s->oracle_frame_wait, &wait_report
        );
        if (st != VF2_OK) return st;
        if (wait_report.interrupt_injected) {
            return VF2_OK;
        }
        s->oracle_instruction_ip = s->cpu.ip;
        s->oracle_instruction_active = 1;
        st = vf2_i960_step(&s->cpu, &s->machine, NULL);
        s->oracle_instruction_active = 0;
        if (st != VF2_OK) return st;
        if (++steps >= per_frame_budget) return VF2_ERROR_UNSUPPORTED;
    }
}

vf2_status vf2_session_current_oracle_instruction_ip(
    const vf2_session *s,
    uint32_t *instruction_ip
)
{
    if (s == NULL || instruction_ip == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    if (!s->oracle_instruction_active || s->stepped_native) {
        return VF2_ERROR_UNSUPPORTED;
    }
    *instruction_ip = s->oracle_instruction_ip;
    return VF2_OK;
}

vf2_status vf2_session_capture_oracle_snapshot(
    vf2_session *s,
    vf2_i960_snapshot *destination
)
{
    if (s == NULL || destination == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    /* A native frame can leave the interpreter's CPU/machine in a
     * hybrid state not valid as an original oracle checkpoint. */
    if (!s->machine_ready || s->stepped_native) {
        return VF2_ERROR_UNSUPPORTED;
    }
    return vf2_i960_snapshot_capture(destination, &s->cpu, &s->machine);
}

vf2_status vf2_session_step_lifted(
    vf2_session *s, uint32_t input,
    const vf2_lift_entry *table, size_t count
)
{
    /* Mirror vf2_session_step_oracle's frame loop exactly, but take each unit
     * through the lifted>interpreter registry instead of a bare interpreter
     * step. Identical frame boundary and semantics -> identical per-frame
     * digest; the only change is that lifted bodies retire instructions as
     * lifted rather than interpreted. The two recognized frame-wait spins are
     * always single-stepped so vf2_hybrid_frame_wait_observe counts every
     * visit (a lifted body covering a spin would never yield); the corridor
     * table never owns them, this is defence in depth. */
    const uint32_t frame_wait_a = UINT32_C(0x00000f7c);
    const uint32_t frame_wait_b = UINT32_C(0x00010f98);
    const uint64_t per_frame_budget = UINT64_C(50000000);
    uint64_t steps = 0u;
    vf2_status st;

    if (s == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    st = vf2_model2a_set_input(&s->machine, input);
    if (st != VF2_OK) return st;
    s->last_input = input;
    for (;;) {
        vf2_hybrid_frame_wait_report wait_report;
        st = vf2_hybrid_frame_wait_observe(
            &s->machine, &s->cpu, &s->oracle_frame_wait, &wait_report
        );
        if (st != VF2_OK) return st;
        if (wait_report.interrupt_injected) {
            return VF2_OK;
        }
        if (s->cpu.ip == frame_wait_a || s->cpu.ip == frame_wait_b) {
            st = vf2_i960_step(&s->cpu, &s->machine, NULL);
        } else {
            vf2_lift_tier tier = VF2_LIFT_TIER_INTERPRETED;
            st = vf2_lift_dispatch_step(
                &s->machine, &s->cpu, table, count, &tier
            );
            /* A lifted body fails closed (VF2_ERROR_UNSUPPORTED) when this
             * context reaches an address inside the function that is not a
             * recovered block start -- a gap in the lifted CFG. The lifted
             * body has advanced cpu->ip to that gap with consistent state, so
             * defer the one gap instruction to the interpreter (the bottom
             * tier, and the oracle) and continue. This is the registry's
             * documented fallback, not the lifted code guessing. */
            if (st == VF2_ERROR_UNSUPPORTED && tier == VF2_LIFT_TIER_LIFTED) {
                st = vf2_i960_step(&s->cpu, &s->machine, NULL);
            }
        }
        if (st != VF2_OK) return st;
        if (++steps >= per_frame_budget) return VF2_ERROR_UNSUPPORTED;
    }
}

const uint32_t *vf2_session_pixels(vf2_session *s)
{
    return (s != NULL && s->have_frame) ? s->pixels : NULL;
}

vf2_status vf2_session_step_oracle_until(
    vf2_session *s,
    const uint32_t *inputs,
    size_t input_count,
    uint32_t stop_ip,
    uint32_t max_frames,
    vf2_session_until_report *report
)
{
    /* step_oracle's frame loop with an IP break: check arrival
     * before every interpreter step (covers call-landing), drive
     * the frame interrupt identically otherwise. */
    const uint64_t per_frame_budget = UINT64_C(50000000);
    uint64_t steps = 0u;
    uint32_t frames = 0u;
    uint64_t frame_steps = 0u;
    vf2_status st = VF2_OK;

    if (s == NULL || inputs == NULL || input_count == 0u ||
        max_frames == 0u || report == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    *report = (vf2_session_until_report){0};
    st = vf2_model2a_set_input(&s->machine, inputs[0]);
    if (st != VF2_OK) {
        return st;
    }
    s->last_input = inputs[0];
    for (;;) {
        vf2_hybrid_frame_wait_report wait_report;
        if (s->cpu.ip == stop_ip) {
            report->hit = 1;
            report->frame = frames;
            report->steps = steps;
            report->g0 = s->cpu.registers[VF2_I960_G0_REGISTER + 0u];
            report->g13 = s->cpu.registers[VF2_I960_G0_REGISTER + 13u];
            /* i960 call saves the return IP in the caller's pushed
             * frame (r2 slot); the callee working set is zeroed, so
             * a fresh arrival names its caller with no stack walk.
             * Guard depth for arrivals with no frame (reset edge). */
            report->ret_addr = 0u;
            if (s->cpu.local_frame_depth > 0u) {
                report->ret_addr =
                    s->cpu.local_frames[s->cpu.local_frame_depth - 1u]
                        .registers[2];
            }
            report->frames_completed = frames;
            return VF2_OK;
        }
        st = vf2_hybrid_frame_wait_observe(
            &s->machine, &s->cpu, &s->oracle_frame_wait, &wait_report
        );
        if (st != VF2_OK) {
            return st;
        }
        if (wait_report.interrupt_injected) {
            ++frames;
            if (frames >= max_frames) {
                report->frames_completed = frames;
                return VF2_OK;
            }
            st = vf2_model2a_set_input(
                &s->machine, inputs[frames % input_count]
            );
            if (st != VF2_OK) {
                return st;
            }
            s->last_input = inputs[frames % input_count];
            frame_steps = 0u;
            continue;
        }
        st = vf2_i960_step(&s->cpu, &s->machine, NULL);
        if (st != VF2_OK) {
            return st;
        }
        ++steps;
        if (++frame_steps >= per_frame_budget) {
            return VF2_ERROR_UNSUPPORTED;
        }
    }
}

vf2_status vf2_session_render_tile_layer(
    vf2_session *s, uint32_t *out, size_t width, size_t height,
    size_t palette_base
)
{
    if (s == NULL || out == NULL || width == 0u || height == 0u) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    return vf2_tile_render_layer(
        s->machine.tile_ram, s->machine.tile_ram_size,
        width / VF2_TILE_GLYPH_W, height / VF2_TILE_GLYPH_H,
        s->machine.main_data, s->machine.main_data_size,
        s->machine.palette_ram, s->machine.palette_ram_size,
        palette_base, out
    );
}

vf2_status vf2_session_render_audio(
    vf2_session *s, int16_t *left, int16_t *right, size_t frames
)
{
    if (s == NULL || left == NULL || right == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    if (!s->audio_ready) {
        memset(left, 0, frames * sizeof(*left));
        memset(right, 0, frames * sizeof(*right));
        return VF2_OK;
    }
    return vf2_game_render_audio(&s->game, left, right, frames);
}

vf2_status vf2_session_audio_status(const vf2_session *s)
{
    return s != NULL ? s->audio_status : VF2_ERROR_INVALID_ARGUMENT;
}

/* i960 sound-queue cells (v0746/v0825-8f: 16-entry ring at
 * 0x504020 stride 4, count/rcur/wcur, staged word, byte index)
 * and the Model 2A UART slot the drainer sends through. */
#define VF2_SESSION_SOUND_QUEUE_COUNT UINT32_C(0x00504001)
#define VF2_SESSION_SOUND_QUEUE_BYTE_INDEX UINT32_C(0x00504014)
#define VF2_SESSION_SOUND_UART_DATA UINT32_C(0x01c80000)
#define VF2_SESSION_SOUND_DRAIN_ENTRY UINT32_C(0x00043800)
#define VF2_SESSION_SOUND_PUMP_TICK_CAP 48u
/* Sound-drain interrupt (vector 15) service (v0853). */
#define VF2_SESSION_SOUND_ENABLE UINT32_C(0x00e80004)
#define VF2_SESSION_SOUND_IRQ_BIT UINT32_C(0x00000400)
#define VF2_SESSION_SOUND_IRQ_VECTOR 15u
#define VF2_SESSION_SOUND_IRQ_LEVEL 1u
#define VF2_SESSION_SOUND_TICK_STEP_CAP UINT64_C(4096)

vf2_status vf2_session_pump_audio(
    vf2_session *s,
    vf2_session_audio_pump_report *report
)
{
    vf2_sound_board *board = NULL;
    vf2_i960_cpu shadow;
    uint8_t board_count_before = 0u;
    uint32_t pending = 0u;
    uint32_t tick = 0u;

    if (s == NULL || report == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    *report = (vf2_session_audio_pump_report){0};
    report->drain_status = VF2_OK;
    report->stream_status = VF2_OK;
    report->voice_status = VF2_OK;
    if (!s->audio_ready || s->game.sound == NULL) {
        return VF2_ERROR_UNSUPPORTED;
    }
    board = s->game.sound;
    board_count_before = board->sound_ram[VF2_SOUND_COMMAND_COUNT];
    /* Drain ticks: while the queue holds entries -- or a partially
     * sent staged word remains (byte index 0..2; 0xff parks) --
     * run the drainer on a shadow CPU (session CPU untouched),
     * read the UART byte it sent, and file it on the board. */
    for (tick = 0u; tick < VF2_SESSION_SOUND_PUMP_TICK_CAP; ++tick) {
        uint8_t count = 0u;
        uint8_t byte_index = 0u;
        uint8_t emitted = 0u;
        vf2_status st = VF2_OK;
        if (vf2_model2a_read(&s->machine, VF2_SESSION_SOUND_QUEUE_COUNT,
                             &count, sizeof(count)) != VF2_OK ||
            vf2_model2a_read(&s->machine,
                             VF2_SESSION_SOUND_QUEUE_BYTE_INDEX,
                             &byte_index, sizeof(byte_index)) != VF2_OK) {
            report->drain_status = VF2_ERROR_OUT_OF_BOUNDS;
            break;
        }
        if (count == 0u && byte_index > 2u) {
            break;
        }
        memset(&shadow, 0, sizeof(shadow));
        vf2_i960_cpu_reset(&shadow, 0u, 0u,
                           VF2_SESSION_SOUND_DRAIN_ENTRY);
        shadow.registers[6] = UINT32_C(0x00e80004);
        st = vf2_hybrid_sound_43800_execute(&s->machine, &shadow);
        ++report->drain_ticks;
        if (st != VF2_OK) {
            report->drain_status = st;
            break;
        }
        if (vf2_model2a_read(&s->machine, VF2_SESSION_SOUND_UART_DATA,
                             &emitted, sizeof(emitted)) != VF2_OK) {
            report->drain_status = VF2_ERROR_OUT_OF_BOUNDS;
            break;
        }
        st = vf2_sound_board_file_uart_byte(board, emitted);
        if (st != VF2_OK) {
            /* 0xff reboot door and friends: hold the rest queued. */
            report->drain_status = st;
            break;
        }
        /* Record only bytes the sound-board receiver actually
         * accepted. The shadow transport is NOT original 68000 IRQ
         * timing, and adjacent bytes can cross frame boundaries. */
        if (report->observed_uart_count <
            VF2_SESSION_AUDIO_UART_SAMPLE_CAP) {
            report->observed_uart[report->observed_uart_count++] = emitted;
        } else {
            ++report->observed_uart_truncated;
        }
        ++report->bytes_moved;
    }
    report->entries_filed =
        (uint32_t)((board->sound_ram[VF2_SOUND_COMMAND_COUNT] -
                    board_count_before) &
                   UINT32_C(0xff));
    /* Dispatch each newly filed entry at the board's read cursor.
     * dispatch_next already models the drain epilogue for entries
     * it completes: an OK return has consumed inside itself
     * (count--, cursor += 4, handled = 1) -- every 90-class key-on
     * (the 0xed8 arm and both 512-byte page copies, which end at
     * 0xd90 and 0xed6), gate-hits, unlisted classes and the 0xf50
     * reaper-exhaust completion. Refused entries stop at their door,
     * so the pump advances past those (the T3 consume-even-refused
     * rule) -- EXACTLY one cursor step per entry either way. An
     * unconditional advance here would double-advance on OK and
     * silently skip the next filed entry (pinned by the E1r staged
     * pump leg through keyon_90_retired). */
    pending = report->entries_filed;
    while (pending > 0u) {
        vf2_sound_dispatch_report dispatch;
        vf2_status st = VF2_OK;
        uint16_t cursor = 0u;
        memset(&dispatch, 0, sizeof(dispatch));
        st = vf2_sound_board_dispatch_next(board, &dispatch);
        if (st == VF2_OK ||
            (st == VF2_ERROR_UNSUPPORTED &&
             (dispatch.handler_address == UINT32_C(0xcb2) ||
              dispatch.handler_address == UINT32_C(0xdf8)))) {
            ++report->entries_dispatched;
        } else {
            ++report->entries_refused;
        }
        if (st == VF2_OK &&
            dispatch.handler_address == UINT32_C(0x0ed6) &&
            dispatch.handled) {
            ++report->d92_keyons_retired;
        }
        if (st == VF2_OK &&
            dispatch.handler_address == UINT32_C(0x0d90) &&
            dispatch.handled) {
            ++report->keyon_90_retired;
        }
        if (!dispatch.handled) {
            cursor = (uint16_t)(((uint16_t)(board->sound_ram[VF2_SOUND_COMMAND_CURSOR] << 8u) |
                                board->sound_ram[VF2_SOUND_COMMAND_CURSOR + 1u]) +
                               4u) &
                     UINT16_C(0x0fff);
            board->sound_ram[VF2_SOUND_COMMAND_CURSOR] =
                (uint8_t)(cursor >> 8u);
            board->sound_ram[VF2_SOUND_COMMAND_CURSOR + 1u] =
                (uint8_t)cursor;
        }
        --pending;
    }
    /* Autonomous end-of-frame board advance: the sound CPU's timer
     * ISRs, one tick each per pumped frame. The L2 stream tick is the
     * measured 0x1f16 body (pokes + countdown decrements; a live
     * record refuses cleanly and is reported). The L1 voice tick is
     * the E1fd differential. A refusal never fails the frame: the
     * board simply stays put and the report names the status. */
    {
        vf2_sound_stream_maintenance_report stream_report;
        vf2_sound_voice_maintenance_report voice_report;
        memset(&stream_report, 0, sizeof(stream_report));
        memset(&voice_report, 0, sizeof(voice_report));
        report->stream_ticks = 1u;
        report->stream_status =
            vf2_sound_board_maintain_streams(board, &stream_report);
        report->voice_ticks = 1u;
        report->voice_status =
            vf2_sound_board_maintain_voices(board, &voice_report);
    }
    return VF2_OK;
}

vf2_status vf2_session_service_sound_drain(
    vf2_session *s,
    vf2_session_sound_drain_report *report
)
{
    uint32_t enable = 0u;
    uint8_t count_before = 0u;
    uint8_t count_after = 0u;
    vf2_status st = VF2_OK;

    if (s == NULL || report == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    *report = (vf2_session_sound_drain_report){0};
    /* Fail closed on a session the recovered native runtime last advanced:
     * this primitive runs raw interpreter instructions on the session CPU,
     * which is only verified on interpreter-driven state (a restored
     * snapshot state or oracle-stepped frames). */
    if (s->stepped_native) {
        return VF2_ERROR_UNSUPPORTED;
    }
    st = vf2_model2a_read_u32(&s->machine, VF2_SESSION_SOUND_ENABLE, &enable);
    if (st != VF2_OK) {
        return st;
    }
    report->armed = (enable & VF2_SESSION_SOUND_IRQ_BIT) != 0u ? 1u : 0u;
    if (report->armed == 0u) {
        /* The line is not armed: silicon would not service it either -- a
         * measured negative (the ROM only reaches 0x437d0 through the
         * enabled vector-15 entry), reported as zero work. */
        return VF2_OK;
    }
    if (vf2_model2a_read(&s->machine, VF2_SESSION_SOUND_QUEUE_COUNT,
                         &count_before, sizeof(count_before)) != VF2_OK) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    while ((enable & VF2_SESSION_SOUND_IRQ_BIT) != 0u) {
        uint32_t entry_ip = s->cpu.ip;
        vf2_i960_run_options options;
        vf2_i960_run_result result;

        if (report->ticks >= (uint32_t)VF2_SESSION_SOUND_DRAIN_TICK_CAP) {
            /* Still armed after the cap: the ROM shape this recovery pins
             * does not spin (its empty pass disarms), so refuse. */
            return VF2_ERROR_UNSUPPORTED;
        }
        /* UART-ready as the enabled device line: the ROM filer writes 0x421
         * on accept, so an armed enable is exactly the state silicon would
         * pend the request in. The ISR acknowledges it (its first act). */
        st = vf2_model2a_raise_interrupt(
            &s->machine, VF2_SESSION_SOUND_IRQ_BIT
        );
        if (st != VF2_OK) {
            return st;
        }
        st = vf2_i960_cpu_enter_interrupt(
            &s->cpu, &s->machine,
            VF2_SESSION_SOUND_IRQ_VECTOR, VF2_SESSION_SOUND_IRQ_LEVEL
        );
        if (st != VF2_OK) {
            return st;
        }
        memset(&options, 0, sizeof(options));
        options.stop_address = entry_ip;
        options.max_steps = VF2_SESSION_SOUND_TICK_STEP_CAP;
        options.stop_on_self_branch = true;
        st = vf2_i960_run(&s->cpu, &s->machine, &options, &result);
        if (st != VF2_OK) {
            return st;
        }
        if (result.halt_reason != VF2_I960_HALT_STOP_ADDRESS) {
            /* A tick that does not return to the interrupted IP is not a
             * verified shape; fail closed with the report as measured so
             * far. */
            return VF2_ERROR_UNSUPPORTED;
        }
        ++report->ticks;
        st = vf2_model2a_read_u32(
            &s->machine, VF2_SESSION_SOUND_ENABLE, &enable
        );
        if (st != VF2_OK) {
            return st;
        }
        if ((enable & VF2_SESSION_SOUND_IRQ_BIT) != 0u) {
            /* The drainer re-arms only after it stored a byte, so an armed
             * readback after the tick is exactly "one byte was sent". */
            uint8_t byte = 0u;
            if (vf2_model2a_read(&s->machine, VF2_SESSION_SOUND_UART_DATA,
                                 &byte, sizeof(byte)) != VF2_OK) {
                return VF2_ERROR_OUT_OF_BOUNDS;
            }
            if (report->bytes_moved >=
                (uint32_t)VF2_SESSION_SOUND_DRAIN_MAX_BYTES) {
                return VF2_ERROR_UNSUPPORTED;
            }
            report->bytes[report->bytes_moved++] = byte;
        }
    }
    if (vf2_model2a_read(&s->machine, VF2_SESSION_SOUND_QUEUE_COUNT,
                         &count_after, sizeof(count_after)) != VF2_OK) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    report->entries_popped =
        (uint32_t)(uint8_t)(count_before - count_after);
    return VF2_OK;
}

vf2_status vf2_session_set_memory_observer(
    vf2_session *s,
    vf2_model2a_memory_observer observer,
    void *context
)
{
    if (s == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    return vf2_model2a_set_memory_observer(
        &s->machine, observer, context
    );
}

vf2_status vf2_session_work_ram_digest(vf2_session *s, uint32_t *digest)
{
    /* FNV-1a over 0x00500000..0x005fffff as little-endian words: the work RAM
     * the recovered runtime owns.  Used for determinism checks only. */
    uint32_t hash = UINT32_C(2166136261);
    if (s == NULL || digest == NULL) return VF2_ERROR_INVALID_ARGUMENT;
    for (uint32_t a = UINT32_C(0x00500000); a < UINT32_C(0x00600000); a += 4u) {
        uint32_t w = 0u;
        vf2_status st = vf2_model2a_read_u32(&s->machine, a, &w);
        if (st != VF2_OK) return st;
        for (unsigned i = 0u; i < 4u; ++i) {
            hash = (hash ^ ((w >> (8u * i)) & 0xffu)) * UINT32_C(16777619);
        }
    }
    *digest = hash;
    return VF2_OK;
}

vf2_status vf2_session_read_work_ram(
    vf2_session *s,
    uint32_t address,
    uint8_t *destination,
    size_t size
)
{
    if (s == NULL || destination == NULL || size == 0u) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    if (address < UINT32_C(0x00500000) ||
        size > UINT32_C(0x00600000) - address) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    return vf2_model2a_read(&s->machine, address, destination, size);
}

uint32_t vf2_session_last_input(const vf2_session *s)
{
    return s != NULL ? s->last_input : 0u;
}

void vf2_session_instruction_counts(
    const vf2_session *s, uint64_t *executed, uint64_t *interpreted
)
{
    if (executed != NULL) {
        *executed = s != NULL
            ? s->cpu.executed_instructions - s->executed_baseline
            : 0u;
    }
    if (interpreted != NULL) {
        *interpreted = s != NULL ? s->cpu.interpreted_instructions : 0u;
    }
}

void vf2_session_close(vf2_session *s)
{
    if (s == NULL) return;
    vf2_game_shutdown(&s->game);
    vf2_i960_snapshot_destroy(&s->snapshot);
    if (s->machine_ready) vf2_model2a_shutdown(&s->machine);
    free(s->pixels);
    free(s->maincpu);
    free(s->tables);
    free(s->copro_data);
    free(s->polygons);
    free(s->textures);
    free(s->audio_rom);
    free(s->sample_rom);
    free(s);
}
