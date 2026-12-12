/* Transfer evaluated animation curves into the fighter's joint arrays
 * and update the derived tracking point for the active match. */
#include "fight_frame_internal.h"

static void copy_joint(fr_ctx *x, uint32_t *source, uint32_t target, int packed)
{
    for (unsigned i = 0u; i < 3u; ++i) {
        const uint32_t value = fr_ld(x, *source + 4u * i);
        if (packed)
            fr_stos(x, target + 2u * i, value);
        else
            fr_st(x, target + 4u * i, value);
    }
    *source += 12u;
}

/* Apply the packed angular deltas and the matching 24 float channels.
 * Each delta is indexed at its original four-byte stride. */
static void blend_transition(fr_ctx *x, uint32_t delta, uint32_t table, uint32_t tick)
{
    const uint32_t player = FR_G(x, 7);
    for (unsigned channel = 0u; channel < 36u; ++channel)
        fr_stos(x, player + 0xbe8u + 2u * channel,
                fr_ldis(x, delta + 4u * channel) * tick);
    fr_fifo(x, 0x0b801717u);
    fr_fifo(x, tick);
    const uint32_t weight = fr_fifo_read(x);
    for (unsigned channel = 0u; channel < 24u; ++channel) {
        const uint32_t dest = table + 0x720u + 4u * channel;
        const uint32_t change = fr_ld(x, delta + 144u + 4u * channel);
        fr_st(x, dest, fr_addr(fr_ld(x, dest), fr_mulr(weight, change)));
    }
    fr_n(x, 36u * 7u + 6u + 24u * 9u + 1u);
}

/* Ground-constrained transitions follow the stage floor, rather than
 * letting the authored joint heights clip through it. */
static void clamp_animated_height(fr_ctx *x, uint32_t player, uint32_t table)
{
    const uint32_t delta = fr_subr(fr_ld(x, table + 0x724u),
                                   fr_ld(x, player + 0x1cu));
    const uint32_t xmag = fr_ld(x, player + 0x18u) & 0x7fffffffu;
    const uint32_t zmag = fr_ld(x, player + 0x20u) & 0x7fffffffu;
    const uint32_t bound = fr_ld(x, 0x50a00cu);
    uint32_t floor = fr_ld(x, 0x50a010u);
    fr_n(x, 13u);
    if ((int32_t)xmag < (int32_t)bound) {
        fr_n(x, 2u);
        if ((int32_t)zmag < (int32_t)bound) {
            floor = 0u;
            fr_n(x, 1u);
        }
    }
    floor = fr_addr(0x3dcccccdu, floor);
    for (unsigned i = 0u; i < 7u; ++i) {
        const uint32_t dest = table + 0x730u + 12u * i;
        const uint32_t height = fr_ld(x, dest);
        const uint32_t adjusted = fr_addr(height, delta);
        if (fr_f(floor) > fr_f(adjusted)) {
            fr_st(x, dest, fr_addr(height, fr_subr(adjusted, floor)));
            fr_n(x, 3u);
        }
        fr_n(x, 7u);
    }
}

vf2_status fr_active_animation_apply(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t player, rival, flags, counter, blend, action, phase, mode;
    uint32_t source, table, target[4], action_tick, clock, end, pivot, transition;
    int blend_in, blend_out;
    const int resumed = cpu != NULL && cpu->ip == 0x28338u;

    if (!machine || !cpu || (cpu->ip != 0x28274u && !resumed) ||
        (cpu->local_frame_depth != 5u &&
         !(cpu->local_frame_depth == 4u && fr_replay_curve_address(cpu))))
        return VF2_ERROR_UNSUPPORTED;
    player = FR_G(&x, 7);
    rival = FR_G(&x, 8);
    flags = fr_ld(&x, player);
    counter = fr_ldos(&x, player + 0x1aau);
    blend = fr_ldob(&x, player + 0xbddu);
    action = fr_ldos(&x, player + 0x1a8u);
    phase = fr_ld(&x, 0x500034u);
    mode = fr_ld(&x, player + 0x1a4u);
    action_tick = fr_ld(&x, player + 0x804u);
    clock = (action_tick & 0x20010u) != 0u ?
                fr_ldos(&x, player + 0xbe2u) + 1u : counter;
    end = fr_ldos(&x, player + 0xbdeu);
    pivot = fr_ldos(&x, player + 0xbe0u);
    transition = fr_ldob(&x, player + 0xbe5u);
    table = fr_ld(&x, player + 0xbd8u);
    blend_in = blend != 0u && blend != 2u && clock < end;
    blend_out = blend >= 2u && !blend_in && pivot < counter;

    /* The second frame can initialize extra constraints for three
     * opponent types. Keep those combinations fail-closed. */
    if (x.status != VF2_OK || !player || !rival ||
        (counter == 2u && (fr_ldob(&x, rival + 0x1b1u) == 10u ||
                           fr_ldob(&x, rival + 0x1b1u) == 6u ||
                           fr_ldob(&x, rival + 0x1b1u) == 8u)) ||
        fr_ld(&x, player + 0xc34u) != 0u ||
        action == (27u << 3u) || action == 0x519u || !table ||
        cpu->registers[6] != table || x.status != VF2_OK)
        return VF2_ERROR_UNSUPPORTED;

    source = table + 0x690u;
    for (unsigned i = 0u; i < 4u; ++i)
        target[i] = player + fr_ld(&x, 0x29714u + 4u * i);
    if (x.status != VF2_OK)
        return x.status;

    if (!resumed && blend_out && !(transition & 1u)) {
        /* Save the actual parent registers across the pose-delta builder. */
        uint32_t *r = cpu->registers;
        r[14] = 0x20010u;
        r[15] = blend;
        if (blend != 2u) r[3] = end;
        r[4] = counter;
        r[7] = pivot;
        r[13] = transition;
        FR_G(&x, 6) = clock;
        const int uses_alt_clock = (action_tick & 0x20010u) != 0u;
        if (uses_alt_clock) fr_stos(&x, player + 0xbe2u, clock);
        (void)fr_bit(&x, 0u, transition);
        fr_n(&x, (blend == 2u ? 15u : 17u) + (uses_alt_clock ? 3u : 0u));
        return x.status == VF2_OK ?
            vf2_i960_cpu_enter_procedure(cpu, 0x2776cu, 0x28338u) : x.status;
    }

    if (!resumed) {
        FR_G(&x, 6) = clock;
        if ((action_tick & 0x20010u) != 0u) {
            fr_stos(&x, player + 0xbe2u, clock);
            fr_n(&x, 3u);
        }
    }

    if (resumed) {
        const uint32_t tick = cpu->registers[4] - cpu->registers[7];
        transition = cpu->registers[13] | 1u;
        if (tick == end - 1u) {
            transition |= 2u;
            fr_n(&x, 1u);
        }
        FR_G(&x, 6) = tick;
        fr_stob(&x, player + 0xbe5u, transition);
        fr_n(&x, 9u);
        blend_transition(&x, table + 0xf0u, table, tick);
        fr_n(&x, 2u);
    } else if (blend_in) {
        FR_G(&x, 6) = end - clock;
        fr_n(&x, 14u);
        blend_transition(&x, table, table, FR_G(&x, 6));
        fr_n(&x, 2u);
    } else if (blend_out) {
        const uint32_t tick = counter - pivot;
        FR_G(&x, 6) = tick;
        if (tick == end - 1u) {
            transition |= 2u;
            fr_n(&x, 1u);
        }
        fr_stob(&x, player + 0xbe5u, transition);
        fr_n(&x, blend == 2u ? 22u : 24u);
        blend_transition(&x, table + 0xf0u, table, tick);
        fr_n(&x, 2u);
    } else {
        fr_n(&x, blend == 0u ? 7u : blend <= 2u ? 12u : 14u);
        for (unsigned i = 0u; i < 18u; ++i)
            fr_st(&x, player + 0xbe8u + 4u * i, 0u);
        fr_n(&x, 25u);
    }
    /* Most frames reach 0x28520 via a five-step conditional. The
     * first frame skips to it after only two steps. */
    fr_n(&x, counter < 2u ? 2u : counter == 2u ? 10u : 5u);
    if (counter == 2u)
        fr_st(&x, player + 0xc34u, 0u);
    if (flags & 4u)
        clamp_animated_height(&x, player, table);

    for (unsigned i = 0u; i < 4u; ++i)
        copy_joint(&x, &source, target[i], 1);
    copy_joint(&x, &source, player + 0x140u, 1);
    for (unsigned i = 0u; i < 7u; ++i)
        copy_joint(&x, &source, player + 0xba8u + 6u * i, 1);
    copy_joint(&x, &source, player + 0x80u, 0);
    for (unsigned i = 0u; i < 7u; ++i)
        copy_joint(&x, &source, player + 0xb00u + 12u * i, 0);
    FR_G(&x, 5) = player + 0xb54u;
    fr_n(&x, 148u);

    fr_n(&x, 3u);
    if (phase > 6u) {
        fr_n(&x, 3u);
        if (!(phase & 0x3f0000u)) {
            fr_n(&x, 4u);
            if (!(flags & (5u << 21u))) {
                fr_n(&x, 4u);
                if (!(mode & 0x6c111u)) {
                    fr_fifo(&x, 0x31806363u);
                    for (unsigned i = 0u; i < 3u; ++i)
                        fr_fifo(&x, fr_ld(&x, player + 0x18u + 4u * i));
                    fr_fifo(&x, fr_ldis(&x, player + 0x26u));
                    for (unsigned i = 0u; i < 3u; ++i)
                        fr_fifo(&x, fr_ld(&x, rival + 0x20cu + 4u * i));
                    for (unsigned i = 0u; i < 3u; ++i)
                        fr_st(&x, player + 0xb0cu + 4u * i, fr_fifo_read(&x));
                    fr_n(&x, 9u);
                }
            }
        }
    }
    fr_cmpo(&x, 0x519u, action);
    fr_n(&x, 7u);
    if (x.status != VF2_OK)
        return x.status;
    return vf2_i960_cpu_return_procedure(cpu, machine);
}

/* A repeating authored action resets its event cursor, refreshes
 * the pose blend, and starts again at keyframe one. */
vf2_status fr_active_animation_restart(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r = cpu->registers;
    const uint32_t player = FR_G(&x, 7);

    if (cpu->ip == 0x1abd4u) {
        fr_n(&x, 1u);
        cpu->ip = 0x1abecu;
    }
    if (cpu->ip == 0x1abecu) {
        r[15] = 1u;
        fr_stos(&x, player + 0x1aau, 1u);
        if (x.status != VF2_OK) return x.status;
        fr_n(&x, 3u);
        return vf2_i960_cpu_enter_procedure(cpu, 0x27ce0u, 0x1abf8u);
    }

    const uint32_t action = fr_ldos(&x, player + 0x1a8u);
    const uint32_t counter = fr_ldos(&x, player + 0x1aau);
    const uint32_t duration = fr_ldos(&x, player + 0x800u);
    const uint32_t successor = fr_ldos(&x, player + 0x802u);
    if (x.status != VF2_OK || !action) return VF2_ERROR_UNSUPPORTED;
    if (counter <= 1u && counter <= duration) {
        r[14] = action;
        r[3] = counter;
        r[4] = duration;
        if (counter == 0u) {
            fr_cmpo(&x, 0u, counter);
            fr_n(&x, 5u);
            cpu->ip = 0x1abecu;
            return fr_active_animation_restart(machine, cpu);
        }
        fr_cmpo(&x, counter, duration);
        fr_n(&x, 7u);
        return vf2_i960_cpu_enter_procedure(cpu, 0x27ce0u, 0x1abf8u);
    }
    if (counter <= duration || successor == 0u || successor == 0xfffeu)
        return VF2_ERROR_UNSUPPORTED;
    r[14] = action;
    r[3] = counter;
    r[4] = duration;
    FR_G(&x, 0) = successor;
    r[13] = 0xffffu;
    fr_cmpo(&x, r[13], successor);
    if (successor != 0xffffu) {
        r[13] = 0xfffeu;
        fr_cmpo(&x, 0u, successor);
        fr_n(&x, 13u);
        return vf2_i960_cpu_enter_procedure(cpu, 0x19ef8u, 0x1abd4u);
    }
    r[15] = fr_ld(&x, player + 0x6d0u);
    fr_st(&x, player + 0x82cu, r[15]);
    r[15] = fr_ld(&x, player + 0x1a4u);
    fr_st(&x, player + 0xbd4u, r[15]);
    if (x.status != VF2_OK) return x.status;
    fr_n(&x, 14u);
    return vf2_i960_cpu_enter_procedure(cpu, 0x27130u, 0x1abecu);
}

/* Advance the event windows stored on the current action. Each threshold
 * can release more than one window in the same frame. */
static void animation_action_windows(fr_ctx *x, uint32_t player)
{
    const uint32_t window = fr_ldob(x, player + 0xa00u);
    const uint32_t frame = fr_ldos(x, player + 0x1aau);
    uint32_t flags = fr_ld(x, player + 0x1a4u);
    const int32_t cursor = (int32_t)frame;
    fr_n(x, 4u);
    if (window == 0u) return;
    fr_n(x, window == 1u ? 1u : window == 2u ? 2u : 3u);

    if (window == 1u || window > 3u) {
        const uint32_t timing_flags = fr_ld(x, player + 0x804u);
        const uint32_t first = fr_ldos(x, player + 0x808u);
        fr_n(x, 3u);
        if (timing_flags & 0x100u) {
            fr_n(x, 1u);
            if (timing_flags & 0x8000u) {
                fr_n(x, 1u);
                if (cursor >= (int32_t)first) {
                    flags &= ~(1u << 16u);
                    fr_n(x, 1u);
                }
            }
        }
        fr_n(x, 1u);
        if (cursor < (int32_t)first) goto store;
        flags &= ~2u;
        fr_stob(x, player + 0xa00u, fr_ldob(x, player + 0xa00u) + 1u);
        fr_n(x, 4u);
    }
    if (window != 3u) {
        fr_n(x, 2u);
        if (cursor < (int32_t)fr_ldos(x, player + 0x80au)) goto store;
        fr_n(x, 1u);
        if (flags & (1u << 8u)) {
            flags &= ~(1u << 15u);
            fr_n(x, 1u);
        }
        flags = (flags & ~0x10010100u) | 4u;
        fr_stos(x, player + 0x1224u, 0u);
        fr_stob(x, player + 0xa00u, fr_ldob(x, player + 0xa00u) + 1u);
        fr_n(x, 8u);
    }
    fr_n(x, 1u);
    if (flags & (1u << 12u)) {
        fr_n(x, 1u);
        if (flags & (1u << 4u)) {
            const uint32_t protection = fr_ldos(x, player + 0x850u);
            fr_n(x, 2u);
            if (protection != 0u) {
                fr_n(x, 1u);
                if (cursor >= (int32_t)protection) {
                    flags &= ~1u;
                    fr_n(x, 1u);
                }
            }
        }
    }
    fr_n(x, 2u);
    if (cursor >= (int32_t)fr_ldos(x, player + 0x80cu)) {
        flags &= ~0x1001u;
        fr_stob(x, player + 0xa00u, fr_ldob(x, player + 0xa00u) + 1u);
        fr_n(x, 5u);
    }

store:
    fr_st(x, player + 0x1a4u, flags);
    fr_n(x, 1u);
}

static void animation_special_windows(fr_ctx *x, uint32_t player)
{
    static const uint16_t guarded_actions[] = {0x2deu, 0x8du, 0x8bu, 0x99u};
    const uint32_t action = fr_ldos(x, player + 0x1a8u);
    const uint32_t frame = fr_ldos(x, player + 0x1aau);
    fr_n(x, 1u);
    for (unsigned i = 0u; i < 2u; ++i) {
        for (unsigned j = 0u; j < sizeof(guarded_actions) / sizeof(guarded_actions[0]); ++j) {
            fr_n(x, 2u);
            if (action == guarded_actions[j]) {
                fr_n(x, 2u);
                if (frame == (i == 0u ? 16u : 28u)) {
                    uint32_t flags = fr_ld(x, player + 0x1a4u);
                    flags = i == 0u ? flags | 16u : flags & ~16u;
                    fr_st(x, player + 0x1a4u, flags);
                    fr_n(x, 3u);
                }
                break;
            }
        }
    }
    fr_n(x, action == 0x59u ? 2u : 4u);
    if (action == 0x59u || action == 0x5bu) {
        fr_n(x, 2u);
        if (frame == 20u) {
            fr_st(x, player + 0x1a4u, fr_ld(x, player + 0x1a4u) | (1u << 24u));
            fr_n(x, 3u);
        }
    }
}

void fr_sound_dedup(fr_ctx *x)
{
    const uint32_t command = FR_G(x, 0);
    const uint32_t count = fr_ldob(x, 0x50406au);
    fr_cmpo(x, 4u, count);
    fr_n(x, 2u);
    if (count >= 4u) return;
    fr_n(x, 2u);
    for (uint32_t slot = count + 1u; slot != 0u; --slot) {
        const uint32_t prior = fr_ld(x, 0x504074u + 4u * slot);
        fr_cmpo(x, command, prior);
        fr_n(x, 2u);
        if (command == prior) return;
        fr_cmpo(x, 1u, slot);
        fr_n(x, 2u);
    }
    fr_st(x, 0x504078u + 4u * count, command);
    fr_stob(x, 0x50406au, count + 1u);
    fr_n(x, 5u);
}

static void animation_sound_pair(fr_ctx *x, uint32_t command,
                                 uint32_t emit, uint32_t done)
{
    FR_G(x, 0) = command;
    x->cpu->ip = emit;
    fr_call(x, 0x439acu, fr_sound_dedup);
    x->cpu->ip = done;
    fr_call(x, 0x43888u, fr_sound_queue_command);
}

/* Stage-specific voice variation for the two generic cues. */
void fr_animation_sound_variant(fr_ctx *x)
{
    const uint32_t player = FR_G(x, 7);
    const uint32_t table = fr_ld(x, 0x0201e29cu + 4u * FR_G(x, 0));
    const uint32_t profile = fr_ldob(x, 0x500064u);
    uint32_t voice = fr_ldob(x, 0x6eeacu + (profile << 8));
    const uint32_t fighter = fr_ldob(x, player + 0x1b1u);
    fr_cmpo(x, 9u, fighter);
    fr_n(x, 6u);
    if (fighter == 9u) {
        fr_n(x, 3u);
        animation_sound_pair(x, fr_ld(x, table + 8u), 0x43994u, 0x43998u);
    } else {
        const uint32_t sub = fr_ldos(x, player + 0x624u);
        fr_cmpo(x, 0u, sub);
        fr_n(x, 2u);
        if (sub != 0u) {
            voice = 0u;
            fr_n(x, 2u);
        }
    }
    fr_n(x, 2u);
    animation_sound_pair(x, fr_ld(x, table + 4u * voice), 0x439a4u, 0x439a8u);
}

static void animation_event_audio(fr_ctx *x, uint32_t record, uint32_t tick, uint32_t due)
{
    fr_cmpo(x, tick, due);
    fr_n(x, 3u);
    if (tick != due) return;
    uint32_t command = 0u;
    for (unsigned i = 0u; i < 4u; ++i)
        command |= fr_ldob(x, record + 3u + i) << (8u * i);
    fr_n(x, 10u);
    fr_cmpo(x, command, 0x009e187fu);
    fr_n(x, 2u);
    if (command == 0x009e187fu) {
        FR_G(x, 0) = 0u;
        fr_n(x, 2u);
        x->cpu->ip = 0x1af58u;
        fr_call(x, 0x43950u, fr_animation_sound_variant);
        return;
    }
    fr_cmpo(x, command, 0x009e155fu);
    fr_n(x, 2u);
    if (command == 0x009e155fu) {
        FR_G(x, 0) = 1u;
        fr_n(x, 2u);
        x->cpu->ip = 0x1af70u;
        fr_call(x, 0x43950u, fr_animation_sound_variant);
        return;
    }
    fr_n(x, 1u);
    animation_sound_pair(x, command, 0x1af7cu, 0x1af80u);
}

static void animation_character_cue(fr_ctx *x, uint32_t player, uint32_t record,
                                     uint32_t tick, uint32_t due)
{
    fr_n(x, 3u); /* frame comparison and record advance */
    if (tick != due) return;
    const uint32_t group = fr_ldob(x, record + 3u);
    const uint32_t busy = fr_ldos(x, 0x504070u);
    fr_n(x, 3u);
    if (busy) return;
    const uint32_t fighter = fr_ldob(x, player + 0x1b1u);
    const uint32_t table = fr_ld(x, 0x0201e44cu + 4u * group);
    const uint32_t cue = fr_ld(x, table + 4u * fighter);
    fr_n(x, 4u);
    if (!cue) return;
    const uint32_t enabled = fr_ldob(x, 0x500f00u);
    fr_n(x, 2u);
    if (enabled != 1u) {
        FR_G(x, 0) = 0xbd7b00u;
        fr_n(x, 1u);
        x->cpu->ip = 0x1b09cu;
        fr_call(x, 0x43888u, fr_sound_queue_command);
    }
    fr_n(x, 1u);
    animation_sound_pair(x, cue, 0x1b0a4u, 0x1b0a8u);
    const uint32_t marks = fr_ld(x, 0x0201e498u + 4u * group);
    fr_n(x, 2u);
    if (marks) {
        const uint32_t mark = fr_ldos(x, marks + 2u * fighter);
        fr_n(x, 2u);
        if (mark) {
            fr_stos(x, player + 0x770u, mark);
            fr_n(x, 1u);
        }
    }
}

/* Reload the per-character collision/animation descriptor. */
static void animation_actor_descriptor(fr_ctx *x)
{
    const uint32_t descriptor = FR_G(x, 0), player = FR_G(x, 7);
    fr_cmpo(x, 0u, descriptor);
    fr_n(x, 1u);
    if (!descriptor) return;
    fr_st(x, player + 0x76cu, descriptor);
    fr_stos(x, player + 0x6b0u, fr_ldis(x, descriptor));
    fr_stos(x, player + 0x6acu, fr_ldis(x, descriptor + 4u));
    fr_stos(x, player + 0x6aeu, fr_ldis(x, descriptor + 6u));
    fr_st(x, player + 0x6a0u, fr_ld(x, descriptor + 8u));
    fr_st(x, player + 0x6a4u, fr_ld(x, descriptor + 12u));
    fr_st(x, player + 0x6b8u, fr_ld(x, descriptor + 16u));
    fr_n(x, 13u);
}

/* Evaluate a buffered input sequence for a queued animation.
 * Preview it without writing or changing CPU flags during shape checks. */
static int animation_buffered_input(fr_ctx *x, uint32_t player, uint32_t record, int execute)
{
    const uint32_t mode = fr_ld(x, 0x50002cu);
    unsigned steps = 3u;
    if (execute) fr_cmpo(x, 8u, mode);
    if (mode == 8u) {
        const uint32_t submode = fr_ld(x, 0x500034u);
        steps += 3u;
        if (execute) fr_cmpo(x, 0x20u, submode);
        if (submode == 0x20u) {
            if (execute) fr_n(x, steps + 2u);
            return 0;
        }
    }

    uint32_t command = fr_ldob(x, record + 3u) | (fr_ldob(x, record + 4u) << 8u);
    const uint32_t mask = fr_ldob(x, record + 7u);
    const uint32_t result = fr_ldos(x, record + 5u);
    const uint32_t check_gate = fr_ldob(x, record + 8u) != 0u ||
                           result == 0x485u || result == 0x486u;
    const uint32_t input_field = (mask == 0xf7u ? 0x1280u : 0x1282u);
    const uint32_t flags = fr_ld(x, player);
    steps += (result == 0x485u ? 10u : 13u) + 5u + (mask == 0xf7u);
    const int mirrored = execute ? fr_bit(x, 1u, flags) : (flags & 2u) != 0u;
    if (execute) (void)fr_bit(x, 8u, command);
    ++steps;
    if (command & 0x100u) {
        command ^= mirrored ? 0x180u : 0x140u;
        steps += 3u;
    } else {
        if (execute) (void)fr_bit(x, 9u, command);
        ++steps;
        if (command & 0x200u) {
            command ^= mirrored ? 0x240u : 0x280u;
            steps += mirrored ? 2u : 3u;
        }
    }

    uint32_t slot = fr_ldob(x, player + 0x1202u);
    ++steps;
    for (unsigned probe = 0u; probe < 64u; ++probe) {
        slot = (slot - 1u) & 63u;
        const uint32_t held = fr_ldob(x, player + input_field + 4u * slot);
        int allowed = 1;
        if (execute) fr_cmpo(x, 0u, check_gate);
        steps += 5u;
        if (check_gate) {
            const uint32_t gate = fr_ldob(x, player + 0x1280u + 4u * slot);
            allowed = (gate & 0x10u) != 0u;
            if (execute) (void)fr_bit(x, 4u, gate);
            steps += 2u;
        }
        if (allowed) {
            if (execute) fr_cmpo(x, command, held & mask);
            steps += 2u;
            if (command == (held & mask)) {
                if (execute) {
                    fr_st(x, player + 0x60cu, 31u);
                    fr_stob(x, player + 0x852u, result);
                    fr_stob(x, player + 0x853u, result >> 8u);
                    fr_n(x, steps + 7u);
                }
                return 1;
            }
        }
        const uint32_t oldest = fr_ldob(x, player + 0x1204u);
        if (execute) fr_cmpo(x, slot, oldest);
        steps += 2u;
        if (slot == oldest) {
            if (execute) fr_n(x, steps + 2u);
            return 0;
        }
    }
    return -1;
}

static unsigned animation_event_size(uint32_t kind)
{
    switch (kind) {
    case 1u: return 3u;
    case 5u: case 6u: case 7u: case 9u: case 13u: case 16u: return 4u;
    case 10u: return 9u;
    case 4u: case 18u: return 7u;
    default: return 0u;
    }
}

vf2_status fr_active_animation_finish(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    if (!m || !cpu || cpu->ip != 0x1abf8u || cpu->local_frame_depth != 3u ||
        cpu->local_frames[2].registers[2] != 0x14400u)
        return VF2_ERROR_UNSUPPORTED;

    const uint32_t player = FR_G(&x, 7);
    const uint32_t event = fr_ld(&x, player + 0x82cu);
    const uint32_t tick = fr_ldos(&x, player + 0x1aau);
    const int double_time = (fr_ld(&x, 0x500068u) & (1u << 20u)) != 0u;
    uint32_t cursor = event;
    unsigned event_test_steps = 0u, events = 0u;
    int stop_on_buffered_input = 0;
    for (;;) {
        const uint32_t kind = fr_ldob(&x, cursor);
        if (kind == 0u) break;
        uint32_t due = fr_ldob(&x, cursor + 1u) | (fr_ldob(&x, cursor + 2u) << 8);
        if (double_time) due <<= 1;
        event_test_steps += double_time ? 9u : 8u;
        if (tick < due) break;
        const unsigned size = animation_event_size(kind);
        if (events == 16u || size == 0u || (kind == 18u && fr_ldob(&x, cursor + 3u) > 1u))
            return VF2_ERROR_UNSUPPORTED;
        if (kind == 10u) {
            stop_on_buffered_input = animation_buffered_input(&x, player, cursor, 0);
            if (stop_on_buffered_input < 0) return VF2_ERROR_UNSUPPORTED;
        }
        cursor += size;
        ++events;
        event_test_steps += 4u;
        if (stop_on_buffered_input) break;
    }
    if (x.status != VF2_OK) return VF2_ERROR_UNSUPPORTED;
    animation_action_windows(&x, player);
    fr_n(&x, 3u);
    if (fr_ldob(&x, fr_ld(&x, 0x50016cu) + 0x3351u) & 64u)
        animation_special_windows(&x, player);

    fr_n(&x, (stop_on_buffered_input ? 1u : 3u) + event_test_steps);
    uint32_t next_record = event;
    for (unsigned i = 0u; i < events; ++i) {
        const uint32_t record = next_record;
        const uint32_t kind = fr_ldob(&x, record);
        next_record += animation_event_size(kind);
        FR_G(&x, 4) = record;
        if (kind == 1u) {
            fr_st(&x, player + 0x1a4u, fr_ld(&x, player + 0x1a4u) ^ (1u << 21u));
            fr_n(&x, 5u);
            continue;
        }
        if (kind >= 5u && kind <= 7u) {
            const uint32_t mask = 1u << (fr_ldob(&x, record + 3u) & 31u);
            const uint32_t flags = fr_ld(&x, player + 0x1a4u);
            fr_st(&x, player + 0x1a4u,
                  kind == 5u ? flags | mask : kind == 6u ? flags & ~mask : flags ^ mask);
            fr_n(&x, 6u);
            continue;
        }
        if (kind == 10u) {
            if (animation_buffered_input(&x, player, record, 1) > 0) {
                if (x.status != VF2_OK) return x.status;
                fr_n(&x, 1u);
                return vf2_i960_cpu_return_procedure(cpu, m);
            }
            continue;
        }
        if (kind == 13u) {
            uint32_t flags = fr_ld(&x, player + 0x1a4u);
            const uint32_t cue = fr_ldob(&x, record + 3u);
            flags |= 1u << 27u;
            fr_cmpo(&x, 0u, cue);
            fr_n(&x, 7u);
            if (cue != 0u) {
                flags &= ~(1u << 27u);
                fr_n(&x, 1u);
            }
            fr_st(&x, player + 0x1a4u, flags);
            continue;
        }
        if (kind == 16u) {
            const uint32_t group = fr_ldob(&x, record + 3u);
            const uint32_t fighter = fr_ldob(&x, player + 0x1b1u);
            const uint32_t base = fr_ld(&x, 0x02006278u + 4u * group);
            FR_G(&x, 0) = fr_ld(&x, base + 4u * fighter);
            fr_n(&x, 6u);
            x.cpu->ip = 0x1b2c8u;
            fr_call(&x, 0x4b604u, animation_actor_descriptor);
            continue;
        }
        if (kind == 4u || kind == 9u) {
            uint32_t due = fr_ldob(&x, record + 1u) | (fr_ldob(&x, record + 2u) << 8);
            if (double_time) due <<= 1;
            if (kind == 4u) animation_event_audio(&x, record, tick, due);
            else animation_character_cue(&x, player, record, tick, due);
            continue;
        }
        const uint32_t slot = player + 0x6c4u + 6u * fr_ldob(&x, record + 3u);
        const uint32_t target = fr_ldob(&x, record + 4u);
        const uint32_t limit = fr_ldob(&x, record + 5u) | (fr_ldob(&x, record + 6u) << 8);
        const int32_t remaining = (int32_t)limit - (int32_t)(tick & 0xffu);
        fr_n(&x, 13u); /* fields, end-frame check and cursor advance */
        if (remaining > 0) {
            const int32_t origin = (int32_t)fr_ldis(&x, slot + 2u);
            fr_stob(&x, slot, (uint32_t)remaining + 1u);
            fr_stob(&x, slot + 1u, target);
            fr_stos(&x, slot + 4u, (uint32_t)(((int32_t)target * 256 - origin) /
                                             (remaining + 1)));
            fr_n(&x, 9u);
        } else {
            fr_stob(&x, slot, 1u);
            fr_stob(&x, slot + 1u, target);
            fr_stos(&x, slot + 2u, target << 8);
            fr_n(&x, 6u);
        }
    }
    FR_G(&x, 4) = cursor;
    fr_st(&x, player + 0x82cu, cursor);
    uint32_t state = fr_ld(&x, player + 0x1a4u);
    fr_n(&x, 3u);
    if (state & (1u << 20u)) {
        state &= ~(1u << 20u);
        fr_st(&x, player + 0x1a4u, state);
        fr_stos(&x, player + 0x26u, fr_ldos(&x, player + 0x26u) ^ 0x8000u);
        fr_stos(&x, player + 0x61au, fr_ldos(&x, player + 0x61au) ^ 0x8000u);
        fr_n(&x, 9u);
    }
    fr_n(&x, 4u);
    if (fr_ld(&x, player + 0x804u) & 0x80u) {
        state |= 0x20u;
        fr_n(&x, 1u);
    }
    if (state & 0x80u) {
        state &= ~0x80u;
        fr_fifo(&x, 0x2d805b5bu);
        fr_fifo(&x, fr_ldis(&x, player + 0x26u));
        fr_fifo(&x, fr_ld(&x, player + 0x80u));
        fr_fifo(&x, fr_ld(&x, player + 0x88u));
        const uint32_t horiz = fr_fifo_read(&x);
        const uint32_t depth = fr_fifo_read(&x);
        fr_st(&x, player + 0x18u, fr_subr(horiz, fr_ld(&x, player + 0x1f4u)));
        fr_st(&x, player + 0x20u, fr_subr(depth, fr_ld(&x, player + 0x1fcu)));
        fr_n(&x, 17u);
    }
    fr_st(&x, player + 0x1a4u, state);
    const uint32_t flags = fr_ld(&x, player);
    fr_n(&x, 3u);
    if (flags & (1u << 12u)) {
        fr_st(&x, player, flags & ~(1u << 12u));
        fr_st(&x, player + 0x1a4u, state | 1u);
        fr_n(&x, 5u);
    }

    fr_n(&x, 2u);
    for (unsigned slot = 0u; slot < 2u; ++slot) {
        const uint32_t address = player + 0x6c4u + 6u * slot;
        const uint32_t ticks = fr_ldob(&x, address);
        fr_n(&x, 5u);
        if (ticks != 0u) {
            fr_stob(&x, address, ticks - 1u);
            fr_stos(&x, address + 2u,
                fr_ldis(&x, address + 2u) + fr_ldis(&x, address + 4u));
            fr_n(&x, 8u);
        }
    }
    fr_cmpo(&x, 0u, 1u);
    fr_n(&x, 1u);
    return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, m) : x.status;
}

static unsigned selector_field_size(uint32_t field)
{
    switch (field) {
    case 1u: case 7u: case 12u: return 3u;
    case 2u: case 17u: return 7u;
    case 3u: return 14u;
    case 4u: return 17u;
    case 9u: return 15u;
    case 10u: return 6u;
    case 11u: return 11u;
    default: return 0u;
    }
}

static void selector_extended_field(fr_ctx *x, uint32_t player, uint32_t action,
                                    uint32_t cursor, uint32_t field)
{
    if (field == 17u) {
        /* Collision-only angle and velocity override: selector setup
         * advances past it without changing fighter animation fields. */
        fr_n(x, 5u);
        return;
    }
    if (field == 3u) {
        static const uint16_t offsets[] = {
            0x80eu, 0x80fu, 0x816u, 0x817u, 0x818u, 0x819u,
            0x81cu, 0x81du, 0x81eu, 0x81fu, 0x840u, 0x850u, 0x851u
        };
        for (unsigned i = 0u; i < 13u; ++i)
            fr_stob(x, player + offsets[i], fr_ldob(x, cursor + 1u + i));
        fr_n(x, 31u);
        return;
    }
    if (field == 7u) {
        /* Authored body turn, before the mirrored tail. */
        fr_stob(x, player + 0x812u, fr_ldob(x, cursor + 1u));
        fr_stob(x, player + 0x813u, fr_ldob(x, cursor + 2u));
        fr_n(x, 9u);
        return;
    }
    if (field == 9u) {
        /* Packed local displacement, reaction direction, and speed. */
        uint32_t speed = 0u;
        for (unsigned i = 0u; i < 8u; ++i)
            fr_stob(x, player + 0x830u + i, fr_ldob(x, cursor + 1u + i));
        fr_stob(x, player + 0x5beu, fr_ldob(x, cursor + 9u));
        for (unsigned i = 0u; i < 4u; ++i)
            speed |= fr_ldob(x, cursor + 10u + i) << (8u * i);
        fr_st(x, player + 0x5ccu, fr_mulr(speed, fr_ld(x, 0x50a000u)) | 0x80000000u);
        fr_stos(x, player + 0x81au, fr_ldob(x, cursor + 14u));
        fr_n(x, 39u);
        return;
    }
    if (field == 10u) {
        const uint32_t count = fr_ldob(x, player + 0x83cu);
        fr_cmpo(x, 0u, count);
        if (count == 0u) fr_st(x, player + 0x838u, cursor);
        fr_stob(x, player + 0x83cu, count + 1u);
        fr_n(x, count == 0u ? 10u : 9u);
        return;
    }
    if (field == 12u) {
        fr_stob(x, player + 0x841u, fr_ldob(x, cursor + 1u));
        fr_stob(x, player + 0x842u, fr_ldob(x, cursor + 2u));
        fr_n(x, 12u);
        return;
    }
    const int mirror = (fr_ld(x, player) & 0x40u) != 0u;
    unsigned steps = 58u;
    if (field == 4u) {
        steps += (action == 0xbdu ? 2u : 0u) + (action == 0x12eu ? 1u : 0u) +
                 (mirror ? 4u : 0u);
    } else {
        static const uint16_t mirrored_actions[] = {
            0x242u, 0x226u, 0x322u, 0x210u, 0x211u, 0x26u,
            0x2c3u, 0x2b3u, 0x122u, 0x25cu, 0x276u, 0x278u
        };
        for (unsigned i = 0u; i < 12u; ++i) {
            if (action == mirrored_actions[i]) {
                steps -= 2u * (11u - i);
                break;
            }
        }
        if (mirror) ++steps;
    }
    if (x->status == VF2_OK)
        x->status = fr_selector_fields(x, player, action, cursor, (uint8_t)field);
    fr_n(x, steps);
}

/* Initialize a recorded action from the ordinary selector format. The
 * action stream here is game data: pose byte pairs and a stream boundary. */
vf2_status fr_replay_selector_setup(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r = cpu->registers;
    const uint32_t action = FR_G(&x, 0), player = FR_G(&x, 7);
    const uint32_t profile = fr_ld(&x, 0x50016cu);
    const uint32_t flags = fr_ldob(&x, profile + 0x3351u);
    uint32_t source = 0u, duration_source = 0u, cursor = 0u;
    unsigned entries = 0u;
    uint32_t end = 0u;

    if (x.status != VF2_OK || action > 0x1fffu || !player ||
        (flags & 0x40u) != 0u)
        return VF2_ERROR_UNSUPPORTED;
    if (action != 0u) {
        source = fr_ld(&x, 0x0200d34cu + 4u * action);
        duration_source = fr_ld(&x, 0x02120004u + 4u * action);
        if (!source || !duration_source) return VF2_ERROR_UNSUPPORTED;
        cursor = source + 8u;
        while (entries < 16u) {
            const uint32_t field = fr_ldob(&x, cursor);
            const unsigned size = selector_field_size(field);
            if (size == 0u) break;
            ++entries;
            cursor += size;
        }
        end = fr_ldob(&x, cursor);
        if ((end != 0u && end != 8u) || x.status != VF2_OK)
            return VF2_ERROR_UNSUPPORTED;
    }
    static const uint16_t halfwords[] = {0x802, 0x812, 0x850, 0x818};
    static const uint16_t bytes[] = {0xa00, 0x83c, 0x841, 0x823};
    r[15] = 0u;
    for (unsigned i = 0; i < 4u; ++i) {
        fr_stos(&x, player + halfwords[i], 0u);
        fr_stob(&x, player + bytes[i], 0u);
    }
    fr_st(&x, player + 0x844u, 0u);
    fr_st(&x, player + 0x854u, 0u);
    fr_cmpo(&x, 0u, action);
    fr_n(&x, 12u);

    if (action != 0u) {
        static const uint16_t bytes_from_action[] = {0x810, 0x811, 0x814, 0x815};
        r[11] = source;
        r[14] = fr_ldos(&x, duration_source);
        fr_stos(&x, player + 0x800u, r[14]);
        fr_stos(&x, player + 0x80au, r[14]);
        fr_stos(&x, player + 0x80cu, r[14]);
        fr_st(&x, player + 0xbd4u, fr_ld(&x, player + 0x1a4u));
        fr_st(&x, player + 0xc30u, fr_ld(&x, player + 0x804u));
        r[14] = fr_ldob(&x, source);
        for (unsigned i = 1u; i < 4u; ++i)
            r[14] |= fr_ldob(&x, source + i) << (i * 8u);
        fr_n(&x, 20u);
        const uint32_t special[] = {0x28u, 0xdbu, 0x19bu};
        for (unsigned i = 0u; i < 3u; ++i) {
            fr_cmpo(&x, special[i], action);
            fr_n(&x, 2u);
            if (action == special[i]) {
                if (i == 0u) r[14] |= 0x80u;
                else r[14] &= ~(1u << 25);
                fr_n(&x, 1u);
            }
        }
        r[15] = flags;
        (void)fr_bit(&x, 6u, r[15]);
        fr_n(&x, 3u);
        fr_st(&x, player + 0x804u, r[14]);
        for (unsigned i = 0u; i < 4u; ++i)
            fr_stob(&x, player + bytes_from_action[i], fr_ldob(&x, source + 4u + i));
        r[11] += 8u;
        r[3] = r[14] & ~(1u << 21);
        fr_n(&x, 13u);
        if (fr_bit(&x, 6u, r[3])) {
            fr_stos(&x, player + 0x812u, 0x8000u);
            fr_n(&x, 2u);
        }
        fr_n(&x, 1u);
        if (fr_bit(&x, 8u, r[3])) {
            fr_n(&x, 1u);
            if (fr_bit(&x, 15u, r[3])) {
                r[3] = (r[3] & ~0x8000u) | 0x10000u;
                fr_n(&x, 2u);
            }
        }
        fr_st(&x, player + 0x1a4u, r[3]);
        fr_n(&x, 1u);
        for (unsigned i = 0u; i < entries; ++i) {
            const uint32_t field = fr_ldob(&x, r[11]);
            if (field == 1u) {
                fr_stob(&x, player + 0x802u, fr_ldob(&x, r[11] + 1u));
                fr_stob(&x, player + 0x803u, fr_ldob(&x, r[11] + 2u));
                r[11] += 3u;
                fr_n(&x, 9u);
            } else if (field == 2u) {
                fr_stob(&x, player + 0x808u, fr_ldob(&x, r[11] + 1u));
                fr_stob(&x, player + 0x809u, fr_ldob(&x, r[11] + 2u));
                fr_stos(&x, player + 0x80au, fr_ldob(&x, r[11] + 3u) |
                                          (fr_ldob(&x, r[11] + 4u) << 8));
                uint32_t end_pose = fr_ldob(&x, r[11] + 5u) |
                                    (fr_ldob(&x, r[11] + 6u) << 8);
                if (action == 0x12eu) end_pose = 0x49u;
                if (action == 0x375u) end_pose = 46u;
                fr_stos(&x, player + 0x80cu, end_pose);
                fr_stob(&x, player + 0xa00u, 1u);
                fr_st(&x, player + 0x1a4u, fr_ld(&x, player + 0x1a4u) | 2u);
                r[11] += 7u;
                fr_n(&x, 37u + (action == 0x12eu || action == 0x375u));
            } else {
                selector_extended_field(&x, player, action, r[11], field);
                r[11] += selector_field_size(field);
            }
        }
        r[11] += end == 8u ? 1u : 0u;
        fr_n(&x, end == 8u ? 8u : 7u);
        fr_st(&x, player + 0x82cu, r[11]);
        fr_st(&x, player + 0x6d0u, r[11]);
        if (fr_bit(&x, 6u, fr_ld(&x, player))) {
            fr_stos(&x, player + 0x812u, 0u - fr_ldos(&x, player + 0x812u));
            fr_stos(&x, player + 0x82au, 0u - fr_ldos(&x, player + 0x82au));
            fr_st(&x, player + 0x830u, fr_ld(&x, player + 0x830u) ^ 0x80000000u);
            fr_n(&x, 9u);
        }
    }
    (void)fr_bit(&x, 6u, flags);
    fr_n(&x, 4u);
    return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
}

/* The common no-blend case resets the pending blend state. Plan the
 * decision first so a real blend can still be handed to diagnostics. */
vf2_status fr_replay_reset_blend(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    const vf2_i960_compare_result saved_compare = cpu->compare_result;
    const uint32_t saved_ac = cpu->arithmetic_control;
    const uint32_t player = FR_G(&x, 7);
    const uint32_t busy = fr_ldob(&x, 0x508008u);
    uint32_t mode = 0u;
    uint32_t duration = 0u;

    if (!player || x.status != VF2_OK) return VF2_ERROR_UNSUPPORTED;
    fr_cmpo(&x, 0u, busy);
    uint64_t steps = 4u;
    if (busy == 0u) {
        steps += 2u;
        if (fr_bit(&x, 26u, fr_ld(&x, player))) {
            uint32_t latch = fr_ldob(&x, player + 0xbe4u);
            fr_cmpo(&x, 1u, latch);
            steps += 2u;
            if (latch != 1u) {
                duration = fr_ldos(&x, player + 0x800u);
                uint32_t action_flags = fr_ld(&x, player + 0x1a4u);
                steps += 3u;
                if (fr_bit(&x, 17u, action_flags)) {
                    mode = 2u;
                } else {
                    uint32_t action_type = fr_ld(&x, player + 0x804u) & 0xc0000u;
                    fr_cmpo(&x, 0u, action_type);
                    steps += 4u;
                    if (action_type != 0u) {
                        mode = 1u;
                    } else {
                        uint32_t prior = fr_ld(&x, player + 0xc30u);
                        steps += 2u;
                        if (fr_bit(&x, 23u, prior)) goto reset;
                        prior &= 0x8040u;
                        fr_cmpo(&x, 0x8040u, prior);
                        steps += 3u;
                        if (prior == 0x8040u) goto reset;
                        uint32_t marker = fr_ldob(&x, player + 0x814u);
                        steps += 3u;
                        fr_cmpo(&x, 4u, marker);
                        if (marker == 4u) goto reset;
                        steps += 2u;
                        fr_cmpo(&x, 0x7fu, marker);
                        if (marker == 0x7fu) {
                            mode = 1u;
                        } else {
                            steps += 3u;
                            mode = (action_flags & 0x6600u) != 0u ? 1u : 3u;
                        }
                    }
                }
                if (duration > 2u) {
                    cpu->compare_result = saved_compare;
                    cpu->arithmetic_control = saved_ac;
                    return VF2_ERROR_UNSUPPORTED;
                }
                steps += 4u;
                fr_cmpo(&x, 2u, duration);
            }
        }
    }
reset:
    if (x.status != VF2_OK) return x.status;
    fr_stos(&x, player + 0xbe2u, 0u);
    fr_stob(&x, player + 0xbe5u, mode);
    fr_stob(&x, player + 0xbddu, 0u);
    fr_stob(&x, player + 0xbe4u, 0u);
    cpu->executed_instructions += steps + 5u;
    return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
}

/* Enter a selected action while keeping the authored setup, scratch
 * expansion and blend as independently testable procedure boundaries. */
vf2_status fr_active_selector_step(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = {machine, cpu, VF2_OK};
    uint32_t *r = cpu->registers;
    const uint32_t player = FR_G(&x, 7);

    switch (cpu->ip) {
    case 0x1b654u: case 0x1b668u: {
        const uint32_t duration = fr_ldos(&x, player + 0x800u);
        if (x.status != VF2_OK || duration == 0u) return VF2_ERROR_UNSUPPORTED;
        r[5] = duration;
        r[4] = fr_ldos(&x, player + 0x1aau);
        const int remaining = cpu->ip == 0x1b654u;
        if (remaining) r[4] = r[5] - r[4] + 2u;
        r[14] = fr_ld(&x, player + 0x1a4u);
        r[15] = r[14] | 0x20u;
        fr_st(&x, player + 0x1a4u, r[15]);
        fr_n(&x, remaining ? 9u : 6u);
        return x.status == VF2_OK ? vf2_i960_cpu_enter_procedure(cpu, 0x19ef8u, 0x1b680u) : x.status;
    }
    case 0x1b680u:
        if (r[5] == 0u) return VF2_ERROR_UNSUPPORTED;
        r[3] = fr_ldos(&x, player + 0x800u);
        r[4] = (r[4] * r[3]) / r[5];
        fr_stos(&x, player + 0x1aau, r[4]);
        fr_n(&x, 5u);
        return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;

    case 0x19ef0u: case 0x19ef8u: {
        const uint32_t action = FR_G(&x, 0);
        const uint32_t profile = fr_ld(&x, 0x50016cu);
        const uint32_t options = fr_ldob(&x, profile + 0x3351u);

        if (!player || x.status != VF2_OK || (action != 0u && (options & 0x40u)))
            return VF2_ERROR_UNSUPPORTED;
        r[10] = cpu->ip == 0x19ef0u;
        fr_n(&x, r[10]);
        fr_st(&x, player + 0x5ccu, 0u);
        fr_stos(&x, player + 0x60cu, 0u);
        r[15] = fr_ld(&x, player) & ~(1u << 9u);
        fr_st(&x, player, r[15]);
        r[7] = fr_ld(&x, player + 0x1a4u);
        fr_cmpo(&x, 0u, action);
        fr_n(&x, 10u);
        if (!action) {
            fr_st(&x, player + 0x1a4u, r[7] & 0x814068u);
            fr_stos(&x, player + 0x1a8u, 0u);
            fr_n(&x, 6u);
            return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
        }

        r[15] |= 1u << 11u;
        fr_st(&x, player, r[15]);
        fr_n(&x, 4u);
        if (fr_bit(&x, 14u, action)) {
            r[7] &= ~0x200060u;
            fr_stob(&x, player + 0xbe4u, 1u);
            fr_n(&x, 5u);
        }
        (void)fr_bit(&x, 6u, options);
        fr_n(&x, 4u);
        if (fr_bit(&x, 13u, action)) {
            r[7] &= ~0x200020u;
            fr_stob(&x, player + 0xbe4u, 1u);
            fr_n(&x, 4u);
        }
        fr_n(&x, 1u);
        if (fr_bit(&x, 6u, r[7])) {
            fr_cmpo(&x, 1u, r[10]);
            fr_n(&x, 1u);
            if (r[10] != 1u || !fr_bit(&x, 14u, r[7])) {
                fr_stos(&x, player + 0x26u,
                        fr_ldis(&x, player + 0x26u) + fr_ldis(&x, player + 0x812u));
                fr_n(&x, r[10] == 1u ? 5u : 4u);
            } else {
                fr_stos(&x, player + 0x26u, fr_ldis(&x, player + 0x616u));
                fr_n(&x, 4u);
            }
        }
        fr_n(&x, 1u);
        if (fr_bit(&x, 5u, r[7])) {
            fr_st(&x, player + 0x18u, fr_ld(&x, player + 0x1f4u));
            fr_st(&x, player + 0x20u, fr_ld(&x, player + 0x1fcu));
            fr_st(&x, player + 0x80u, 0u);
            fr_st(&x, player + 0x88u, 0u);
            fr_n(&x, 8u);
        }
        fr_n(&x, 1u);
        if (fr_bit(&x, 23u, r[7])) {
            fr_st(&x, player + 0x1cu, fr_ld(&x, 0x50a010u));
            fr_n(&x, 2u);
        }
        fr_n(&x, 1u);
        if (fr_bit(&x, 21u, r[7])) {
            fr_st(&x, player, fr_ld(&x, player) ^ 0x40u);
            fr_n(&x, 3u);
        }
        fr_n(&x, 1u);
        if (fr_bit(&x, 15u, action)) {
            fr_st(&x, player, fr_ld(&x, player) ^ 0x40u);
            fr_n(&x, 3u);
        }
        r[11] = action;
        r[13] = 0x1fffu;
        FR_G(&x, 0) = action & r[13];
        fr_stos(&x, player + 0x1a8u, FR_G(&x, 0));
        r[15] = 1u;
        fr_stos(&x, player + 0x1aau, 1u);
        fr_n(&x, 7u);
        return x.status == VF2_OK ? vf2_i960_cpu_enter_procedure(cpu, 0x1a1e4u, 0x1a048u) : x.status;
    }
    case 0x1a048u:
        if (fr_ld(&x, 0x500068u) & 0x100000u) return VF2_ERROR_UNSUPPORTED;
        r[15] = fr_ld(&x, 0x500068u);
        (void)fr_bit(&x, 20u, r[15]);
        r[8] = fr_ld(&x, player + 0x1a4u);
        r[15] = fr_ld(&x, 0x508000u);
        fr_n(&x, 5u);
        if (!fr_bit(&x, 16u, r[15])) {
            r[14] = fr_ldob(&x, player + 0x1b1u);
            fr_cmpo(&x, 8u, r[14]);
            fr_n(&x, 2u);
            if (r[14] == 8u) {
                fr_n(&x, 1u);
                if (fr_bit(&x, 9u, r[7])) {
                    fr_n(&x, 1u);
                    if (!fr_bit(&x, 9u, r[8])) {
                        r[7] |= 0x20u;
                        fr_n(&x, 1u);
                    }
                }
            }
        }
        fr_n(&x, 1u);
        if (fr_bit(&x, 15u, r[11])) {
            r[4] = fr_ld(&x, player + 0x804u);
            fr_n(&x, 2u);
            if (fr_bit(&x, 21u, r[4])) {
                r[3] = r[4] | (1u << 21u);
                fr_st(&x, player + 0x804u, r[3]);
                r[15] = fr_ld(&x, player);
                fr_n(&x, 4u);
                if (!fr_bit(&x, 6u, r[15])) {
                    r[8] |= 1u << 21u;
                    fr_n(&x, 1u);
                }
            }
        }
        fr_n(&x, 1u);
        if (fr_bit(&x, 8u, r[8])) {
            r[14] = fr_ldos(&x, player + 0x6b2u);
            r[15] = r[14] + 1u;
            fr_stos(&x, player + 0x6b2u, r[15]);
            fr_n(&x, 3u);
        }
        fr_n(&x, 1u);
        if (fr_bit(&x, 23u, r[8])) {
            r[15] = fr_ldis(&x, player + 0x616u);
            fr_stos(&x, player + 0x26u, r[15]);
            fr_n(&x, 2u);
        }
        fr_n(&x, 1u);
        if (fr_bit(&x, 5u, r[7])) {
            r[8] |= 0x80u;
            fr_n(&x, 1u);
        }
        fr_st(&x, player + 0x1a4u, r[8]);
        fr_n(&x, 2u);
        return x.status == VF2_OK ? vf2_i960_cpu_enter_procedure(cpu, 0x26ef0u, 0x1a0c8u) : x.status;
    case 0x1a0c8u:
        fr_n(&x, 1u);
        return vf2_i960_cpu_enter_procedure(cpu, 0x27130u, 0x1a0ccu);
    case 0x1a0ccu:
        r[15] = fr_ld(&x, player);
        fr_n(&x, 2u);
        if (fr_bit(&x, 4u, r[15])) {
            fr_stos(&x, player + 0x1224u, 0u);
            fr_n(&x, 2u);
        } else {
            fr_n(&x, 1u);
            if (fr_bit(&x, 8u, r[8])) {
                r[3] = fr_ldos(&x, player + 0x1222u);
                fr_stos(&x, player + 0x1222u, 0u);
                fr_cmpo(&x, 0u, r[3]);
                fr_stos(&x, player + 0x1224u, r[3]);
                fr_n(&x, 4u);
                if (r[3] == 0u) fr_n(&x, 2u);
                else {
                    fr_st(&x, player + 0x1228u, fr_ld(&x, player + 0x122cu));
                    fr_n(&x, 4u);
                }
            }
        }
        fr_n(&x, 2u);
        return x.status == VF2_OK ? vf2_i960_cpu_return_procedure(cpu, machine) : x.status;
    default:
        return VF2_ERROR_UNSUPPORTED;
    }
}
