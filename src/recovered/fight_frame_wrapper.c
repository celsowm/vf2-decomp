/* Active fighter scheduler wrapper: select the opponent and command table,
 * tick the contact cooldown, and snapshot this frame's action and flags.
 * Calls into the fighter bodies remain explicit handoff boundaries. */
#include "fight_frame_internal.h"
#include "vf2/recovered/collision_table_leaf.h"

enum {
    WRAPPER_ENTRY = 0x142f4u,
    WRAPPER_SELECT = 0x14310u,
    WRAPPER_CLEAR = 0x14374u,
    WRAPPER_SNAPSHOT = 0x1438cu,
    WRAPPER_RETURN = 0x14428u
};

static int active_fighter_context(vf2_model2a *machine, const vf2_i960_cpu *cpu)
{
    uint8_t phase = 0u, stage = 0u;
    uint32_t player[2];

    if (machine == NULL || cpu == NULL)
        return 0;
    return vf2_model2a_read(machine, 0x00500054u, &stage, 1u) == VF2_OK &&
           vf2_model2a_read(machine, 0x00500030u, &phase, 1u) == VF2_OK &&
           stage == 2u && ((phase >= 2u && phase <= 14u) || phase == 17u) &&
           vf2_model2a_read_u32(machine, 0x00500804u, &player[0]) == VF2_OK &&
           vf2_model2a_read_u32(machine, 0x00500808u, &player[1]) == VF2_OK &&
           player[0] != 0u && player[1] != 0u && player[0] != player[1] &&
           (cpu->registers[29] == player[0] || cpu->registers[29] == player[1]);
}

/* The wrapper always returns from a child to the next call site or
 * a short native leaf. Keeping the individual boundaries lets the
 * diagnostic runner attribute each remaining interpreted body. */
static const struct wrapper_call {
    uint32_t site, target;
} calls[] = {
    {0x14388u, 0x1442cu},
    {0x143e4u, 0x1b5c8u}, {0x143e8u, 0x146ecu},
    {0x143f4u, 0x1499cu}, {0x143f8u, 0x1b568u}, {0x143fcu, 0x1ab74u},
    {0x14400u, 0x17710u}, {0x14404u, 0x1791cu}, {0x14408u, 0x4b640u},
    {0x14410u, 0x27d04u}, {0x14414u, 0x16504u}, {0x14418u, 0x180bcu}
};

int fr_active_wrapper_supported(vf2_model2a *machine, const vf2_i960_cpu *cpu)
{
    return cpu != NULL && cpu->local_frame_depth == 2u &&
           active_fighter_context(machine, cpu);
}

int fr_active_wrapper_address(uint32_t address)
{
    if (address == WRAPPER_ENTRY || address == WRAPPER_SELECT ||
        address == WRAPPER_CLEAR || address == WRAPPER_SNAPSHOT ||
        address == WRAPPER_RETURN || address == 0x143ecu ||
        address == 0x1440cu || address == 0x1441cu)
        return 1;
    for (size_t i = 0u; i < sizeof(calls) / sizeof(calls[0]); ++i)
        if (address == calls[i].site) return 1;
    return 0;
}

static int action_selector_return(uint32_t address)
{
    return address == 0x15284u || address == 0x14afcu || address == 0x14b14u || address == 0x15690u || address == 0x1579cu || address == 0x15db8u || address == 0x15d9cu || address == 0x14f00u || address == 0x15018u || address == 0x15028u || address == 0x150ecu || address == 0x149ccu || address == 0x14a84u || address == 0x14be0u ||
           address == 0x14c70u || address == 0x14de8u || address == 0x14e10u ||
           address == 0x14e68u || address == 0x14ca8u || address == 0x14d0cu ||
           address == 0x14d44u || address == 0x14da8u;
}

static int action_lift_resume(uint32_t address)
{
    return address == 0x15058u || address == 0x151c8u;
}

static int action_sync_return(uint32_t address)
{
    return address == 0x15018u || address == 0x15020u || address == 0x14fd8u ||
           address == 0x14ca8u || address == 0x14cb8u || address == 0x14cd4u ||
           address == 0x14d44u || address == 0x14d54u || address == 0x14d70u;
}

uint32_t fr_active_wrapper_child_return(vf2_model2a *machine, const vf2_i960_cpu *cpu)
{
    uint32_t resume;

    if (cpu == NULL || !active_fighter_context(machine, cpu))
        return 0u;
    if ((cpu->ip == 0x28918u && cpu->local_frame_depth == 6u &&
         cpu->local_frames[5].registers[2] == 0x28274u) ||
        ((cpu->ip == 0x28274u || cpu->ip == 0x28338u) && cpu->local_frame_depth == 5u)) {
        if (cpu->local_frames[4].registers[2] == 0x27d04u &&
            cpu->local_frames[3].registers[2] == 0x1abf8u &&
            cpu->local_frames[2].registers[2] == 0x14400u)
            return cpu->ip == 0x28918u ? 0x28274u : 0x27d04u;
        return 0u;
    }
    if (cpu->local_frame_depth >= 3u && cpu->local_frames[2].registers[2] == 0x143fcu) {
        const uint32_t ip = cpu->ip;
        if (cpu->local_frame_depth == 3u && (ip == 0x1b5b8u || ip == 0x1b5c4u))
            return 0x143fcu;
        if (cpu->local_frame_depth >= 4u) {
            const uint32_t cue_resume = cpu->local_frames[3].registers[2];
            if (cue_resume == 0x1b5b8u || cue_resume == 0x1b5c4u) {
                if (cpu->local_frame_depth == 4u &&
                    (ip == 0x19ef8u || ip == 0x1a048u || ip == 0x1a0c8u || ip == 0x1a0ccu))
                    return cue_resume;
                if (cpu->local_frame_depth == 5u) {
                    const uint32_t child = cpu->local_frames[4].registers[2];
                    if ((child == 0x1a048u && ip == 0x1a1e4u) ||
                        (child == 0x1a0c8u && ip == 0x26ef0u) ||
                        (child == 0x1a0ccu && ip == 0x27130u))
                        return child;
                }
            }
        }
    }
    if (cpu->ip == 0x27d04u && cpu->local_frame_depth == 4u &&
        cpu->local_frames[3].registers[2] == 0x1abf8u &&
        cpu->local_frames[2].registers[2] == 0x14400u)
        return 0x14400u;
    if (cpu->ip == 0x27130u && cpu->local_frame_depth == 4u &&
        cpu->local_frames[3].registers[2] == 0x1abecu &&
        cpu->local_frames[2].registers[2] == 0x14400u)
        return 0x1abecu;
    if ((cpu->ip == 0x1abecu || cpu->ip == 0x1abd4u) && cpu->local_frame_depth == 3u &&
        cpu->local_frames[2].registers[2] == 0x14400u)
        return 0x14400u;
    if (cpu->ip == 0x1abf8u && cpu->local_frame_depth == 3u &&
        cpu->local_frames[2].registers[2] == 0x14400u)
        return 0x14400u;
    if (cpu->local_frame_depth >= 4u && cpu->local_frames[2].registers[2] == 0x14400u &&
        cpu->local_frames[3].registers[2] == 0x1abd4u) {
        if (cpu->local_frame_depth == 4u &&
            (cpu->ip == 0x19ef0u || cpu->ip == 0x19ef8u || cpu->ip == 0x1a048u ||
             cpu->ip == 0x1a0c8u || cpu->ip == 0x1a0ccu))
            return 0x1abd4u;
        if (cpu->local_frame_depth == 5u) {
            const uint32_t child_resume = cpu->local_frames[4].registers[2];
            if ((child_resume == 0x1a048u && cpu->ip == 0x1a1e4u) ||
                (child_resume == 0x1a0c8u && cpu->ip == 0x26ef0u) ||
                (child_resume == 0x1a0ccu && cpu->ip == 0x27130u))
                return child_resume;
        }
    }
    if (cpu->local_frame_depth >= 4u && cpu->local_frames[2].registers[2] == 0x143ecu &&
        (cpu->local_frames[3].registers[2] == 0x14790u ||
         cpu->local_frames[3].registers[2] == 0x148a4u)) {
        if (cpu->local_frame_depth == 4u &&
            (cpu->ip == 0x19ef0u || cpu->ip == 0x19ef8u || cpu->ip == 0x1a048u ||
             cpu->ip == 0x1a0c8u || cpu->ip == 0x1a0ccu))
            return cpu->local_frames[3].registers[2];
        if (cpu->local_frame_depth == 5u) {
            const uint32_t child_resume = cpu->local_frames[4].registers[2];
            if ((child_resume == 0x1a048u && cpu->ip == 0x1a1e4u) ||
                (child_resume == 0x1a0c8u && cpu->ip == 0x26ef0u) ||
                (child_resume == 0x1a0ccu && cpu->ip == 0x27130u))
                return child_resume;
        }
    }
    if (cpu->local_frame_depth == 3u && (cpu->ip == 0x14790u || cpu->ip == 0x148a4u) &&
        cpu->local_frames[2].registers[2] == 0x143ecu)
        return 0x143ecu;
    if (cpu->local_frame_depth >= 4u &&
        cpu->local_frames[2].registers[2] == 0x143f8u &&
        (cpu->local_frames[3].registers[2] == 0x14e84u ||
         action_lift_resume(cpu->local_frames[3].registers[2]))) {
        const uint32_t resume_action = cpu->local_frames[3].registers[2];
        const uint32_t ip = cpu->ip;
        if (cpu->local_frame_depth == 4u &&
            (ip == 0x1b694u || ip == 0x1b6c4u || ip == 0x1b714u))
            return resume_action;
        if (cpu->local_frame_depth == 5u) {
            const uint32_t child = cpu->local_frames[4].registers[2];
            if (child == 0x1b6c4u && ip == 0x230d4u) return child;
            if (child == 0x1b714u &&
                (ip == 0x19ef8u || ip == 0x1a048u || ip == 0x1a0c8u || ip == 0x1a0ccu))
                return child;
        }
        if (cpu->local_frame_depth == 6u && cpu->local_frames[4].registers[2] == 0x1b714u) {
            const uint32_t child = cpu->local_frames[5].registers[2];
            if ((child == 0x1a048u && ip == 0x1a1e4u) ||
                (child == 0x1a0c8u && ip == 0x26ef0u) ||
                (child == 0x1a0ccu && ip == 0x27130u))
                return child;
        }
    }
    if (cpu->local_frame_depth >= 5u && cpu->local_frame_depth <= 6u &&
        cpu->local_frames[2].registers[2] == 0x143f8u) {
        const unsigned depth = cpu->local_frame_depth;
        const int direct = action_selector_return(cpu->local_frames[3].registers[2]);
        const uint32_t parent = cpu->local_frames[3].registers[2];
        const int scaled = parent == 0x14b90u || parent == 0x14bacu ||
            parent == 0x14c20u || parent == 0x14c3cu ||
            parent == 0x14a4cu || parent == 0x14a64u || parent == 0x14ae4u ||
            parent == 0x14ad4u || parent == 0x14b04u ||
            parent == 0x14cb8u || parent == 0x14cd4u ||
            parent == 0x14d54u || parent == 0x14d70u;
        if ((direct && depth == 5u) ||
            (scaled && depth == 6u && cpu->local_frames[4].registers[2] == 0x1b680u)) {
            const uint32_t child_resume = cpu->local_frames[depth - 1u].registers[2];
            if ((child_resume == 0x1a048u && cpu->ip == 0x1a1e4u) ||
                (child_resume == 0x1a0c8u && cpu->ip == 0x26ef0u) ||
                (child_resume == 0x1a0ccu && cpu->ip == 0x27130u))
                return child_resume;
        }
        if (scaled && depth == 5u && cpu->local_frames[4].registers[2] == 0x1b680u &&
            (cpu->ip == 0x19ef0u || cpu->ip == 0x19ef8u || cpu->ip == 0x1a048u ||
             cpu->ip == 0x1a0c8u || cpu->ip == 0x1a0ccu))
            return 0x1b680u;
    }
    if (cpu->local_frame_depth == 4u && cpu->local_frames[2].registers[2] == 0x143f8u) {
        const uint32_t child_resume = cpu->local_frames[3].registers[2];
        if (cpu->ip == 0x1b680u &&
            (child_resume == 0x14b90u || child_resume == 0x14bacu ||
             child_resume == 0x14c20u || child_resume == 0x14c3cu ||
             child_resume == 0x14a4cu || child_resume == 0x14a64u ||
             child_resume == 0x14ae4u || child_resume == 0x14ad4u || child_resume == 0x14b04u ||
             child_resume == 0x14cb8u || child_resume == 0x14cd4u ||
             child_resume == 0x14d54u || child_resume == 0x14d70u))
            return child_resume;
        if ((action_selector_return(child_resume) &&
             (cpu->ip == 0x19ef0u || cpu->ip == 0x19ef8u || cpu->ip == 0x1a048u ||
              cpu->ip == 0x1a0c8u || cpu->ip == 0x1a0ccu)) ||
            ((child_resume == 0x14cb8u || child_resume == 0x14d54u) && cpu->ip == 0x1b654u) ||
            ((child_resume == 0x14cd4u || child_resume == 0x14d70u) && cpu->ip == 0x1b668u) ||
            ((child_resume == 0x14b90u || child_resume == 0x14c20u) && cpu->ip == 0x1b654u) ||
            ((child_resume == 0x14bacu || child_resume == 0x14c3cu) && cpu->ip == 0x1b668u) ||
            ((child_resume == 0x14a4cu || child_resume == 0x14ae4u) && cpu->ip == 0x1b668u) ||
            ((child_resume == 0x14ad4u || child_resume == 0x14b04u) && cpu->ip == 0x1b654u) ||
            (child_resume == 0x14a64u && cpu->ip == 0x1b654u) ||
            (child_resume == 0x14ec8u && cpu->ip == 0x1b668u) ||
            (child_resume == 0x14ef8u && cpu->ip == 0x1b654u) ||
            (child_resume == 0x14fd8u && cpu->ip == 0x1b668u) ||
            (child_resume == 0x15020u && cpu->ip == 0x1b654u) ||
            (child_resume == 0x14a74u && cpu->ip == 0x1b74cu))
            return child_resume;
    }
    if (cpu->local_frame_depth == 3u && cpu->local_frames[2].registers[2] == 0x143f8u &&
        (action_selector_return(cpu->ip) || action_sync_return(cpu->ip) || action_lift_resume(cpu->ip) || cpu->ip == 0x15730u || cpu->ip == 0x15590u || cpu->ip == 0x14ec8u || cpu->ip == 0x14ef8u || cpu->ip == 0x14a4cu || cpu->ip == 0x14a64u ||
         cpu->ip == 0x14e84u || cpu->ip == 0x14ae4u || cpu->ip == 0x14ad4u || cpu->ip == 0x14b04u ||
         cpu->ip == 0x14a74u || cpu->ip == 0x14b90u || cpu->ip == 0x14bacu ||
         cpu->ip == 0x14c20u || cpu->ip == 0x14c3cu))
        return 0x143f8u;
    if (cpu->local_frame_depth == 4u && cpu->ip == 0x14640u &&
        cpu->local_frames[2].registers[2] == 0x1438cu &&
        (cpu->local_frames[3].registers[2] == 0x14438u ||
         cpu->local_frames[3].registers[2] == 0x14444u))
        return cpu->local_frames[3].registers[2];
    if (cpu->local_frame_depth == 3u && cpu->local_frames[2].registers[2] == 0x1438cu &&
        (cpu->ip == 0x14438u || cpu->ip == 0x14444u))
        return 0x1438cu;
    if (cpu->local_frame_depth != 3u)
        return 0u;
    resume = cpu->local_frames[2].registers[2];
    for (size_t i = 0u; i < sizeof(calls) / sizeof(calls[0]); ++i)
        if (cpu->ip == calls[i].target && resume == calls[i].site + 4u)
            return resume;
    return 0u;
}

static void select_fighter(fr_ctx *x)
{
    uint32_t *const r = x->cpu->registers;
    uint32_t cooldown, mode, flags;

    r[15] = fr_ldob(x, 0x0050002bu);
    r[14] = 0xc0u;
    fr_n(x, 3u);
    if (fr_bit(x, r[15], r[14])) {
        x->cpu->ip = WRAPPER_RETURN;
        return;
    }
    FR_G(x, 7) = FR_G(x, 13);
    r[13] = fr_ldob(x, FR_G(x, 7) + 4u);
    r[12] = 1u - r[13];
    FR_G(x, 8) = fr_ld(x, 0x00500804u + 4u * r[12]);
    mode = fr_ld(x, FR_G(x, 7) + 0x1a4u);
    r[3] = mode;
    FR_G(x, 6) = 0x0201c8e4u;
    fr_n(x, 7u);
    if (!fr_bit(x, 25u, mode)) {
        FR_G(x, 6) = 0x0201c98cu;
        fr_n(x, 2u);
        if (!fr_bit(x, 26u, mode)) {
            FR_G(x, 6) = fr_ld(x, FR_G(x, 7) + 0x1a0u);
            fr_n(x, 1u);
        }
    }
    cooldown = fr_ldis(x, FR_G(x, 7) + 0x770u);
    r[3] = cooldown - 1u;
    fr_cmpo(x, 0u, cooldown);
    fr_n(x, 3u);
    if (cooldown != 0u) {
        fr_stos(x, FR_G(x, 7) + 0x770u, r[3]);
        fr_n(x, 1u);
    }
    flags = fr_ld(x, 0x00508000u);
    r[15] = flags;
    fr_n(x, 2u);
    x->cpu->ip = fr_bit(x, 5u, flags) ? 0x14410u : WRAPPER_CLEAR;
}

static void snapshot_action(fr_ctx *x)
{
    uint32_t *const r = x->cpu->registers;
    const uint32_t player = FR_G(x, 7);
    uint32_t flags = fr_ld(x, player) & ~1u;
    uint32_t action;

    r[3] = fr_ld(x, player + 0x1a4u);
    fr_st(x, player + 0x1e18u, r[3]);
    action = fr_ldis(x, player + 0x1a8u);
    r[3] = action;
    fr_stos(x, player + 0x1e1cu, action);
    fr_cmpo(x, 0u, action);
    fr_n(x, 7u);
    if (action == 0u) {
        flags |= 1u;
        fr_n(x, 1u);
    } else {
        r[15] = fr_ld(x, player);
        fr_n(x, 2u);
        if (fr_bit(x, 7u, r[15])) {
            const uint32_t cursor = fr_ldis(x, player + 0x1aau);
            uint32_t duration;

            fr_stos(x, player + 0xc4eu, cursor);
            r[4] = cursor + 1u;
            r[14] = fr_ldis(x, player + 0x1aeu);
            r[15] = r[14] + 1u;
            fr_stos(x, player + 0x1aeu, r[15]);
            fr_stos(x, player + 0x1aau, r[4]);
            duration = fr_ldis(x, player + 0x800u);
            r[3] = duration;
            fr_cmpo(x, r[4], duration);
            fr_n(x, 9u);
            if (r[4] > duration) {
                flags |= 1u;
                fr_n(x, 1u);
            }
        }
    }
    r[5] = flags;
    fr_st(x, player, flags);
    fr_n(x, 1u);
    x->cpu->ip = 0x143e4u;
}

vf2_status fr_active_wrapper_step(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = { .m = machine, .cpu = cpu, .status = VF2_OK };
    uint32_t *r;

    if (!fr_active_wrapper_supported(machine, cpu)) return VF2_ERROR_UNSUPPORTED;
    r = cpu->registers;
    switch (cpu->ip) {
    case WRAPPER_ENTRY:
        r[14] = fr_ldob(&x, 0x00530005u);
        fr_cmpo(&x, 0u, r[14]);
        fr_n(&x, 2u);
        if (r[14] == 0u) {
            cpu->ip = WRAPPER_SELECT;
        } else {
            r[15] = 0u;
            fr_stob(&x, 0x00530005u, 0u);
            fr_n(&x, 3u);
            cpu->ip = 0x13f08u;
        }
        break;
    case WRAPPER_SELECT:
        select_fighter(&x);
        break;
    case WRAPPER_CLEAR:
        r[15] = fr_ld(&x, FR_G(&x, 7)) & ~(UINT32_C(1) << 11u);
        fr_st(&x, FR_G(&x, 7), r[15]);
        r[14] = fr_ldob(&x, FR_G(&x, 7) + 4u);
        fr_cmpo(&x, 0u, r[14]);
        fr_n(&x, 5u);
        cpu->ip = r[14] == 0u ? 0x14388u : WRAPPER_SNAPSHOT;
        break;
    case WRAPPER_SNAPSHOT:
        snapshot_action(&x);
        break;
    case 0x143ecu:
        r[15] = 0u;
        fr_st(&x, FR_G(&x, 7) + 0x194u, 0u);
        fr_n(&x, 2u);
        cpu->ip = 0x143f4u;
        break;
    case 0x1440cu:
        fr_n(&x, 1u);
        cpu->ip = 0x14414u;
        break;
    case 0x1441cu:
        r[15] = fr_ld(&x, FR_G(&x, 7)) | (UINT32_C(1) << 7u);
        fr_st(&x, FR_G(&x, 7), r[15]);
        fr_n(&x, 3u);
        cpu->ip = WRAPPER_RETURN;
        break;
    case WRAPPER_RETURN:
        fr_n(&x, 1u);
        return vf2_i960_cpu_return_procedure(cpu, machine);
    default:
        for (size_t i = 0u; i < sizeof(calls) / sizeof(calls[0]); ++i) {
            if (cpu->ip == calls[i].site) {
                fr_n(&x, 1u);
                return vf2_i960_cpu_enter_procedure(cpu, calls[i].target, calls[i].site + 4u);
            }
        }
        return VF2_ERROR_UNSUPPORTED;
    }
    return x.status;
}

/* Each fast path validates its shape before modifying the live frame.
 * Unhandled variants remain at the original call entry for diagnostics. */
static int contact_action_selector(uint32_t target)
{
    return target == 0x14708u || target == 0x14714u || target == 0x14720u ||
           target == 0x14754u || target == 0x14760u || target == 0x14778u;
}

static void action_find_section(fr_ctx *x);

static int wrapper_leaf_shape(fr_ctx *x)
{
    const uint32_t player = FR_G(x, 7);

    if (player == 0u) return 0;
    switch (x->cpu->ip) {
    case 0x146ecu: {
        uint32_t target;

        const uint32_t incoming = fr_ld(x, player + 0x194u);
        if (incoming == 0u) return 1;
        target = fr_ld(x, 0x1b808u + 8u * fr_ldob(x, player + 0x197u));
        if (target == 0x147bcu) {
            if (fr_ldob(x, player + 0x197u) != fr_ldob(x, player + 0x19fu))
                return (incoming & 0x001fffffu) == 0u &&
                       fr_ldos(x, FR_G(x, 6) + 0x38u) != 0u;
            const uint32_t state = fr_ld(x, player + 0x1a4u);
            const uint32_t merged = incoming |
                (fr_ld(x, player + 0x19cu) & ~(state << 16u));
            return (state & 0x1000u) != 0u && fr_ldob(x, player + 0x1b2u) <= 1u &&
                   (merged & 0x80000u) == 0u && (merged & 0xffffu) != 0u &&
                   (merged & 0xffffu) != fr_ldos(x, player + 0x1a8u);
        }
        return target == 0x14798u || target == 0x147a4u || target == 0x147b8u || target == 0x14950u || target == 0x14984u ||
               contact_action_selector(target);
    }
    case 0x14790u:
        return 1;
    case 0x148a4u:
        return (fr_ld(x, player + 0x1a4u) & 0x1000u) != 0u;
    case 0x1b568u: case 0x1b5b8u: case 0x1b5c4u:
        return 1;
    case 0x1b5c8u:
        return 1;
    case 0x1499cu:
        if (fr_ld(x, player + 0x19cu) == 0u) return 1;
        return fr_ld(x, 0x1b80cu + 8u * fr_ldob(x, player + 0x19fu)) == 0x149b8u &&
               fr_ldob(x, player + 0x1b2u) != 0u;
    case 0x180bcu:
        return 1;
    default:
        return 0;
    }
}

static void wrapper_flag_tail(fr_ctx *x, uint32_t player)
{
    const uint32_t state = fr_ld(x, player + 0x1a4u);
    uint32_t slope = fr_ldis(x, player + 0x26u);
    uint32_t flags, mode;
    int set;

    fr_n(x, 3u);
    if (fr_bit(x, 6u, state)) {
        slope += fr_ldis(x, player + 0x812u);
        fr_n(x, 2u);
    }
    fr_stos(x, player + 0x5b4u, slope);
    fr_n(x, 3u);
    set = fr_bit(x, 3u, state);
    mode = fr_ldos(x, player + 0x810u);
    fr_n(x, 2u);
    if (fr_bit(x, 7u, mode) != set) {
        const uint32_t half = fr_ldos(x, player + 0x800u) >> 1u;
        const uint32_t cursor = fr_ldos(x, player + 0x1aau);

        fr_cmpo(x, cursor, half);
        set = set ? cursor > half : cursor <= half;
        fr_n(x, 4u);
    }
    flags = fr_ld(x, player);
    flags = set ? flags | (1u << 8u) : flags & ~(1u << 8u);
    fr_st(x, player, flags);
    fr_n(x, set ? 3u : 4u);
    fr_n(x, 2u);
    if (!fr_bit(x, 0u, state)) {
        fr_n(x, 2u);
        if (!fr_bit(x, 4u, flags)) {
            fr_stob(x, player + 0x6d8u, 0u);
            fr_n(x, 2u);
        }
    }
}

static vf2_status active_exchange_step(vf2_model2a *m, vf2_i960_cpu *cpu);
static vf2_status active_action_step(vf2_model2a *m, vf2_i960_cpu *cpu);
static vf2_status action_counter_motion(fr_ctx *x);

/* Find the requested contact cue in the current motion's six-byte
 * effect records. Cue 4 also accepts the general cue 1. */
static void contact_effect_record(fr_ctx *x)
{
    uint32_t *const r = x->cpu->registers;
    const uint32_t player = FR_G(x, 7);
    const uint32_t cue = FR_G(x, 0);

    r[10] = fr_ldob(x, player + 0x83cu);
    fr_cmpo(x, 0u, r[10]);
    fr_n(x, 2u);
    if (r[10]) {
        r[11] = fr_ld(x, player + 0x838u);
        fr_n(x, 1u);
        for (;;) {
            r[3] = fr_ldob(x, r[11] + 1u);
            fr_cmpo(x, r[3], cue);
            fr_n(x, 2u);
            if (r[3] == cue) break;
            fr_cmpo(x, 4u, cue);
            fr_n(x, 1u);
            if (cue == 4u) {
                fr_cmpo(x, 1u, r[3]);
                fr_n(x, 1u);
                if (r[3] == 1u) break;
            }
            r[11] += 6u;
            fr_cmpo(x, 1u, r[10]);
            const uint32_t remaining = r[10]--;
            fr_n(x, 3u);
            if (remaining <= 1u) {
                r[11] = 0u;
                fr_n(x, 1u);
                break;
            }
        }
    } else {
        r[11] = 0u;
        fr_n(x, 1u);
    }
    FR_G(x, 0) = r[11];
    fr_n(x, 1u);
}

vf2_status fr_active_wrapper_leaf(vf2_model2a *machine, vf2_i960_cpu *cpu)
{
    fr_ctx x = { .m = machine, .cpu = cpu, .status = VF2_OK };
    uint32_t player;

    if (fr_active_wrapper_child_return(machine, cpu) == 0u)
        return VF2_ERROR_UNSUPPORTED;
    if (cpu->ip == 0x230d4u)
        return vf2_collision_table_leaf(machine, cpu);
    if (cpu->ip == 0x1b694u || cpu->ip == 0x1b6c4u || cpu->ip == 0x1b714u)
        return action_counter_motion(&x);
    const uint64_t before = cpu->executed_instructions;
    vf2_status action_status = active_exchange_step(machine, cpu);
    if (action_status == VF2_ERROR_UNSUPPORTED && cpu->executed_instructions == before)
        action_status = active_action_step(machine, cpu);
    if (action_status != VF2_ERROR_UNSUPPORTED || cpu->executed_instructions != before)
        return action_status;
    if (!wrapper_leaf_shape(&x)) return x.status == VF2_OK ? VF2_ERROR_UNSUPPORTED : x.status;
    if (x.status != VF2_OK) return x.status;
    player = FR_G(&x, 7);

    switch (cpu->ip) {
    case 0x146ecu: {
        const uint32_t incoming = fr_ld(&x, player + 0x194u);

        cpu->registers[11] = incoming;
        fr_cmpo(&x, 0u, incoming);
        fr_n(&x, 2u);
        if (incoming) {
            const uint32_t slot = fr_ldob(&x, player + 0x197u);
            const uint32_t target = fr_ld(&x, 0x1b808u + 8u * slot);
            uint32_t current = 0u;

            fr_n(&x, 3u);
            if (target == 0x147bcu) {
                uint32_t *const r = cpu->registers;
                r[4] = target;
                r[5] = 0u;
                r[6] = fr_ld(&x, player);
                r[7] = fr_ld(&x, player + 0x1a4u);
                r[14] = fr_ldob(&x, player + 0x19fu);
                if (slot == r[14]) {
                    /* A follow-up in the active recoil slot keeps the pose
                     * cursor and merges compatible bits from the last hit. */
                    r[14] = fr_ldob(&x, player + 0x1b2u);
                    r[5] = 1u;
                    r[13] = r[7] << 16u;
                    r[3] = fr_ld(&x, player + 0x19cu) & ~r[13];
                    r[11] |= r[3];
                    fr_n(&x, 15u);
                    r[3] = fr_ldob(&x, fr_ld(&x, player + 0x190u) + 0x4cu);
                    fr_stob(&x, player + 0x5beu, r[3]);
                    fr_n(&x, 4u);
                    if ((r[11] & 0x40000u) != 0u) {
                        r[15] = 32u;
                        fr_stob(&x, player + 0x5beu, r[15]);
                        fr_n(&x, 2u);
                    }
                    FR_G(&x, 0) = incoming & 0xffffu;
                    FR_G(&x, 1) = 3u;
                    fr_n(&x, 3u);
                    cpu->ip = 0x14850u;
                    fr_call(&x, 0x1ab34u, action_find_section);
                    if (x.status != VF2_OK || FR_G(&x, 0) == 0u)
                        return VF2_ERROR_UNSUPPORTED;
                    r[15] = fr_ldob(&x, FR_G(&x, 0) + 2u) << 8u;
                    r[3] = fr_ldob(&x, FR_G(&x, 0) + 1u) | r[15];
                    if (r[3] == 0u) return VF2_ERROR_UNSUPPORTED;
                    FR_G(&x, 0) = incoming & 0xffffu;
                    r[13] = fr_ldos(&x, player + 0x1a8u);
                    fr_cmpo(&x, r[13], FR_G(&x, 0));
                    r[3] = fr_ldos(&x, player + 0x1aau);
                    fr_n(&x, 11u);
                    return x.status == VF2_OK ?
                        vf2_i960_cpu_enter_procedure(cpu, 0x19ef8u, 0x148a4u) : x.status;
                }
                r[15] = 0u;
                fr_stos(&x, player + 0x1a8u, 0u);
                fr_stob(&x, player + 0x1b2u, 0u);
                fr_st(&x, player + 0x5c4u, 0u);
                r[3] = fr_ldob(&x, fr_ld(&x, player + 0x190u) + 0x4cu);
                fr_stob(&x, player + 0x5beu, r[3]);
                FR_G(&x, 0) = fr_ldos(&x, FR_G(&x, 6) + 0x38u);
                r[13] = 0u;
                fr_cmpo(&x, r[13], FR_G(&x, 0));
                r[3] = fr_ldos(&x, player + 0x1aau);
                fr_n(&x, 28u);
                return x.status == VF2_OK ?
                    vf2_i960_cpu_enter_procedure(cpu, 0x19ef8u, 0x148a4u) : x.status;
            }
            if (target == 0x14984u) {
                uint32_t *const r = cpu->registers;

                r[3] = fr_ldos(&x, player + 0x194u);
                r[4] = target;
                FR_G(&x, 0) = r[3];
                fr_n(&x, 2u);
                cpu->ip = 0x14990u;
                fr_call(&x, 0x1b534u, contact_effect_record);
                fr_cmpo(&x, 0u, FR_G(&x, 0));
                fr_n(&x, 1u);
                if (FR_G(&x, 0) != 0u) {
                    fr_stob(&x, player + 0x60cu, r[3]);
                    fr_n(&x, 1u);
                }
                break;
            }
            if (target == 0x14950u) {
                const uint32_t response = fr_ldob(&x, player + 0x19fu);
                fr_cmpo(&x, 13u, response);
                fr_n(&x, 2u);
                if (response == 13u) {
                    fr_stos(&x, player + 0x5dcu, fr_ldos(&x, player + 0x194u) +
                                                 fr_ldos(&x, player + 0x5dcu));
                    const uint32_t variant = fr_ldob(&x, player + 0x196u);
                    fr_cmpo(&x, 1u, variant);
                    fr_n(&x, 6u);
                    if (variant == 1u) {
                        fr_n(&x, 1u);
                        break;
                    }
                } else {
                    fr_stob(&x, player + 0x1b2u, 0u);
                    fr_n(&x, 2u);
                }
                fr_st(&x, player + 0x19cu, incoming);
                fr_n(&x, 1u);
                break;
            }
            if (contact_action_selector(target)) {
                uint32_t *r = cpu->registers;
                uint32_t offset;
                r[3] = slot;
                r[4] = target;
                if (target == 0x14720u) {
                    const uint32_t profile = fr_ld(&x, 0x50016cu);
                    r[15] = fr_ldob(&x, profile + 0x3351u);
                    fr_n(&x, 3u);
                    if (fr_bit(&x, 6u, r[15])) {
                        r[14] = fr_ldos(&x, player + 0x1aau);
                        fr_cmpo(&x, 18u, r[14]);
                        fr_n(&x, 2u);
                        if (r[14] <= 18u) {
                            r[13] = slot;
                            r[14] = fr_ldob(&x, player + 0x19fu);
                            fr_cmpo(&x, r[13], r[14]);
                            fr_n(&x, 3u);
                            if (r[13] == r[14]) break;
                        }
                    }
                    offset = 0x1eu;
                } else if (target == 0x14760u || target == 0x14778u) {
                    r[13] = slot;
                    r[14] = fr_ldob(&x, player + 0x19fu);
                    fr_cmpo(&x, r[13], r[14]);
                    fr_n(&x, 3u);
                    if (r[13] == r[14]) break;
                    offset = target == 0x14760u ? 0x22u : 0x20u;
                } else {
                    offset = target == 0x14708u ? 0x26u :
                             target == 0x14714u ? 0x24u : 0x1cu;
                }
                FR_G(&x, 0) = fr_ldos(&x, FR_G(&x, 6) + offset);
                fr_n(&x, target == 0x14778u ? 2u : 3u);
                return x.status == VF2_OK ?
                    vf2_i960_cpu_enter_procedure(cpu, 0x19ef8u, 0x14790u) : x.status;
            }
            if (target == 0x14798u) {
                current = fr_ldob(&x, player + 0x19fu);
                fr_cmpo(&x, slot, current);
                fr_n(&x, 3u);
            }
            if (target == 0x147a4u || (target == 0x14798u && slot != current)) {
                fr_st(&x, player + 0x19cu, incoming);
                fr_stob(&x, player + 0x1b2u, 0u);
                fr_stos(&x, player + 0x1aeu, 0u);
                fr_n(&x, 5u);
            }
        }
        break;
    }
    case 0x148a4u: {
        uint32_t *const r = cpu->registers;
        r[15] = fr_ld(&x, player + 0x1a4u);
        fr_n(&x, 3u);
        if (r[5] & 1u) {
            r[4] = fr_ldos(&x, player + 0x80eu);
            fr_n(&x, 2u);
            if (r[3] > r[4]) {
                r[3] = r[4];
                fr_n(&x, 1u);
            }
            fr_stos(&x, player + 0x1aau, r[3]);
            fr_n(&x, 1u);
        }
        fr_n(&x, 1u);
        if (r[11] & 0x100000u) {
            for (unsigned i = 0; i < 3u; ++i) {
                r[15] = fr_ld(&x, FR_G(&x, 8) + 0x1f4u + 4u * i);
                fr_st(&x, player + 0x600u + 4u * i, r[15]);
            }
            fr_n(&x, 6u);
        }
        if (r[5] & 2u) return VF2_ERROR_UNSUPPORTED;
        if (fr_bit(&x, 19u, r[11])) return VF2_ERROR_UNSUPPORTED;
        fr_st(&x, player + 0x19cu, r[11]);
        fr_n(&x, 3u);
        break;
    }
    case 0x14790u:
        fr_st(&x, player + 0x19cu, cpu->registers[11]);
        fr_n(&x, 1u);
        break;
    case 0x1b5b8u: case 0x1b5c4u:
        break;
    case 0x1b568u: {
        uint32_t *const r = cpu->registers;
        const uint32_t cue = fr_ldob(&x, player + 0x60cu);
        FR_G(&x, 0) = cue;
        fr_cmpo(&x, 0u, cue);
        fr_n(&x, 2u);
        if (cue == 0u) break;
        fr_cmpo(&x, 31u, cue);
        fr_n(&x, 1u);
        if (cue == 31u) {
            FR_G(&x, 0) = fr_ldos(&x, player + 0x852u);
            fr_n(&x, 2u);
            return x.status == VF2_OK ?
                vf2_i960_cpu_enter_procedure(cpu, 0x19ef8u, 0x1b5c4u) : x.status;
        }
        cpu->ip = 0x1b578u;
        fr_call(&x, 0x1b534u, contact_effect_record);
        const uint32_t record = FR_G(&x, 0);
        fr_cmpo(&x, 0u, record);
        fr_n(&x, 1u);
        if (record == 0u) {
            r[15] = 0u;
            fr_stob(&x, player + 0x60cu, r[15]);
            fr_n(&x, 2u);
            break;
        }
        r[15] = fr_ldob(&x, record + 3u) << 8u;
        r[3] = fr_ldob(&x, record + 2u) + r[15];
        r[13] = fr_ldos(&x, player + 0x1aau);
        fr_cmpo(&x, r[13], r[3]);
        fr_n(&x, 6u);
        if (r[13] < r[3]) break;
        r[15] = fr_ldob(&x, record + 5u) << 8u;
        r[3] = fr_ldob(&x, record + 4u) + r[15];
        FR_G(&x, 0) = r[3];
        fr_n(&x, 6u);
        return x.status == VF2_OK ?
            vf2_i960_cpu_enter_procedure(cpu, 0x19ef8u, 0x1b5b8u) : x.status;
    }
    case 0x1b5c8u: {
        const uint32_t flags = fr_ld(&x, player);

        fr_n(&x, 2u);
        if (fr_bit(&x, 13u, flags)) {
            const uint32_t limit = fr_ldos(&x, player + 0x818u);

            fr_cmpo(&x, 0u, limit);
            fr_n(&x, 2u);
            if (limit != 0u) {
                const uint32_t cursor = fr_ldos(&x, player + 0x1aau);

                fr_cmpo(&x, cursor, limit);
                fr_n(&x, 2u);
                if (cursor < limit) {
                    fr_st(&x, player + 0x1a4u, fr_ld(&x, player + 0x1a4u) | (1u << 7u));
                    fr_stos(&x, player + 0x1aau, limit);
                    fr_n(&x, 4u);
                }
            }
        } else {
            fr_n(&x, 1u);
            if (!fr_bit(&x, 2u, flags)) break;
            const uint32_t vertical = fr_ld(&x, player + 0x30u);
            fr_n(&x, 2u);
            if (fr_bit(&x, 31u, vertical)) {
                fr_st(&x, player, flags & ~(1u << 3u));
                fr_n(&x, 3u);
            }
            const uint32_t turn = fr_ldos(&x, player + 0x818u) + 1u -
                                  fr_ldos(&x, player + 0x5bcu);
            fr_cmpi(&x, 0u, turn);
            fr_n(&x, 5u);
            const uint32_t cursor = fr_ldos(&x, player + 0x1aau);
            if ((int32_t)turn > 0) {
                fr_cmpo(&x, cursor, turn);
                fr_n(&x, cursor == turn ? 3u : 4u);
                if (cursor <= turn) break;
            }
            const uint32_t low = fr_ldos(&x, player + 0x816u);
            fr_cmpo(&x, cursor, low);
            fr_n(&x, 3u);
            if (cursor > low) {
                fr_stos(&x, player + 0x1aau, cursor - 1u);
                fr_n(&x, 4u);
            }
        }
        break;
    }
    case 0x1499cu: {
        const uint32_t result = fr_ld(&x, player + 0x19cu);

        fr_cmpo(&x, 0u, result);
        fr_n(&x, 2u);
        if (result != 0u) {
            const uint32_t action = fr_ldis(&x, player + 0x1a8u);

            fr_cmpi(&x, 0u, action);
            fr_n(&x, 8u);
            if (action == 0u) {
                fr_st(&x, player + 0x19cu, 0u);
                fr_n(&x, 2u);
            }
        }
        break;
    }
    case 0x180bcu:
        wrapper_flag_tail(&x, player);
        break;
    default:
        return VF2_ERROR_UNSUPPORTED;
    }
    if (x.status != VF2_OK) return x.status;
    fr_n(&x, 1u);
    return vf2_i960_cpu_return_procedure(cpu, machine);
}

/* Ordinary action arbitration. Selection/reset calls are
 * deliberately separate from the state-machine decisions around them. */
static vf2_status action_enter(fr_ctx *x, uint32_t target, uint32_t resume)
{
    if (x->status != VF2_OK) return x->status;
    fr_n(x, 1u);
    return vf2_i960_cpu_enter_procedure(x->cpu, target, resume);
}

static vf2_status action_return(fr_ctx *x)
{
    if (x->status != VF2_OK) return x->status;
    fr_n(x, 1u);
    return vf2_i960_cpu_return_procedure(x->cpu, x->m);
}

static vf2_status action_ordinary(fr_ctx *x, uint32_t player)
{
    uint32_t *const r = x->cpu->registers;
    const uint32_t selectors = FR_G(x, 6);
    r[7] = fr_ld(x, player + 0x1a4u);
    r[6] = fr_ld(x, player);
    fr_n(x, 3u);
    if (fr_bit(x, 3u, r[7])) {
        FR_G(x, 0) = fr_ldos(x, selectors + 4u);
        r[14] = fr_ldos(x, player + 0x810u);
        fr_n(x, 3u);
        if (fr_bit(x, 7u, r[14]))
            return action_enter(x, 0x19ef8u, 0x14a84u);
        return action_enter(x, 0x1b654u, 0x14a64u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 9u, r[7])) return action_return(x);
    r[14] = fr_ldos(x, player + 0x802u);
    fr_cmpo(x, 0u, r[14]);
    fr_n(x, 2u);
    int choose_default = 0;
    if (r[14] == 0u) {
        fr_n(x, 1u);
        choose_default = fr_bit(x, 0u, r[6]);
    }
    if (!choose_default) {
        r[13] = fr_ldos(x, selectors + 4u);
        r[14] = fr_ldos(x, player + 0x1a8u);
        fr_cmpi(x, r[13], r[14]);
        fr_n(x, 3u);
        if (r[13] == r[14]) return action_return(x);
        r[14] = fr_ldos(x, player + 0x810u);
        fr_n(x, 2u);
        if (fr_bit(x, 7u, r[14])) {
            FR_G(x, 0) = fr_ldos(x, selectors + 4u);
            fr_n(x, 1u);
            return action_enter(x, 0x1b668u, 0x14a4cu);
        }
        r[15] = fr_ld(x, player + 0x804u);
        fr_n(x, 2u);
        if (fr_bit(x, 13u, r[15])) {
            FR_G(x, 0) = fr_ldos(x, selectors + 0x12u);
            fr_n(x, 2u);
            if (!fr_bit(x, 1u, r[7])) return action_enter(x, 0x19ef8u, 0x14a84u);
            fr_n(x, 1u);
            return action_enter(x, 0x1b654u, 0x14a64u);
        }
        fr_n(x, 1u);
        if (fr_bit(x, 2u, r[7])) return action_return(x);
        fr_n(x, 1u);
    }

    r[14] = fr_ldob(x, player + 0x1b1u);
    fr_cmpo(x, 8u, r[14]);
    fr_n(x, 2u);
    if (r[14] == 8u)
        return action_enter(x, 0x1b74cu, 0x14a74u);
    FR_G(x, 0) = fr_ldos(x, selectors);
    fr_n(x, 1u);
    return action_enter(x, 0x19ef8u, 0x14a84u);
}

/* Directional choice 0x14b54: decide whether the requested movement
 * starts a new selector, cancels, or uses one of the existing handlers. */
static vf2_status action_direction(fr_ctx *x, uint32_t player, int right)
{
    uint32_t *r = x->cpu->registers;
    const uint32_t selectors = FR_G(x, 6);
    const uint32_t short_slot = right ? 8u : 6u;
    const uint32_t forward = right ? 0x2cu : 0x28u;
    const uint32_t return_offset = right ? 0x90u : 0u;
    r[7] = fr_ld(x, player + 0x1a4u);
    r[6] = fr_ld(x, player);
    fr_n(x, 3u);
    if (fr_bit(x, 3u, r[7])) {
        FR_G(x, 0) = fr_ldos(x, selectors + short_slot);
        fr_n(x, 2u);
        if (fr_bit(x, 10u, r[6])) {
            FR_G(x, 0) = right ? 0x46du : 0x46cu;
            fr_n(x, 1u);
        }
        r[14] = fr_ldos(x, player + 0x810u);
        fr_n(x, 2u);
        if (fr_bit(x, 7u, r[14])) goto select_action;
        FR_G(x, 0) = fr_ldos(x, selectors + short_slot);
        fr_n(x, 1u);
        return action_enter(x, 0x1b654u, 0x14b90u + return_offset);
    }

    fr_n(x, 1u);
    if (!fr_bit(x, 10u, r[7])) {
        fr_n(x, 1u);
        if (!fr_bit(x, 0u, r[6])) {
            r[14] = fr_ldos(x, player + 0x810u);
            fr_n(x, 2u);
            if (fr_bit(x, 7u, r[14])) {
                FR_G(x, 0) = fr_ldos(x, selectors + short_slot);
                fr_n(x, 1u);
                return action_enter(x, 0x1b668u, 0x14bacu + return_offset);
            }
        }
    } else {
        fr_n(x, 1u);
        if (fr_bit(x, 11u, r[7]) == right) {
            fr_n(x, 2u);
            if (!fr_bit(x, 0u, r[6])) return action_return(x);
            FR_G(x, 0) = fr_ldos(x, selectors + forward + 2u);
            fr_n(x, 2u);
            if (fr_bit(x, 1u, r[7])) {
                FR_G(x, 0) = fr_ldos(x, selectors + forward);
                fr_n(x, 1u);
            }
            goto select_action;
        }
    }
    FR_G(x, 0) = fr_ldos(x, selectors + forward);
    fr_n(x, 2u);
    if (fr_bit(x, 10u, r[6])) {
        FR_G(x, 0) = right ? 0x2e8u : 0x2e9u;
        fr_n(x, 2u);
    }
select_action:
    return action_enter(x, 0x19ef8u, 0x14be0u + return_offset);
}

/* Synchronize the newly selected pose to the other fighter's
 * active timing window when the paired action requests it. */
static vf2_status action_sync_finish(fr_ctx *x, uint32_t player)
{
    uint32_t *r = x->cpu->registers;
    const uint32_t other = FR_G(x, 8);
    r[15] = fr_ld(x, other + 0x1a4u);
    fr_n(x, 2u);
    if (fr_bit(x, 8u, r[15])) {
        r[7] = fr_ldos(x, player + 0x1aau);
        r[6] = fr_ldos(x, player + 0x800u);
        r[5] = r[6] - r[7];
        r[13] = fr_ldos(x, other + 0x1aau);
        r[14] = fr_ldos(x, other + 0x808u);
        r[4] = r[14] - r[13];
        r[13] = fr_ldob(x, player + 4u);
        r[4] += r[13];
        fr_cmpi(x, 1u, r[4]);
        fr_n(x, 9u);
        if ((int32_t)r[4] > 1) {
            r[6] = r[7] + r[5] / r[4];
            fr_n(x, 2u);
        }
        fr_stos(x, player + 0x1aau, r[6]);
        fr_n(x, 1u);
    }
    return action_return(x);
}

static vf2_status action_sync_select(fr_ctx *x, uint32_t player, int right)
{
    uint32_t *r = x->cpu->registers;
    const uint32_t selectors = FR_G(x, 6);
    const uint32_t short_slot = right ? 0xeu : 0xcu;
    const uint32_t follow_slot = right ? 0x34u : 0x30u;
    const uint32_t ret = right ? 0x9cu : 0u;

    r[7] = fr_ld(x, player + 0x1a4u);
    r[6] = fr_ld(x, player);
    fr_n(x, 3u);
    if (!fr_bit(x, 3u, r[7])) {
        FR_G(x, 0) = fr_ldos(x, selectors + short_slot);
        fr_n(x, 2u);
        if (fr_bit(x, 10u, r[6])) {
            FR_G(x, 0) = right ? 0x46bu : 0x46au;
            fr_n(x, 1u);
        }
        r[14] = fr_ldos(x, player + 0x810u);
        fr_n(x, 2u);
        if (!fr_bit(x, 7u, r[14]))
            return action_enter(x, 0x19ef8u, 0x14ca8u + ret);
        FR_G(x, 0) = fr_ldos(x, selectors + short_slot);
        fr_n(x, 1u);
        return action_enter(x, 0x1b654u, 0x14cb8u + ret);
    }
    fr_n(x, 1u);
    if (!fr_bit(x, 10u, r[7])) {
        fr_n(x, 1u);
        if (!fr_bit(x, 0u, r[6])) {
            r[14] = fr_ldos(x, player + 0x810u);
            fr_n(x, 2u);
            if (!fr_bit(x, 7u, r[14])) {
                FR_G(x, 0) = fr_ldos(x, selectors + short_slot);
                fr_n(x, 1u);
                return action_enter(x, 0x1b668u, 0x14cd4u + ret);
            }
        }
    } else {
        fr_n(x, 1u);
        if (fr_bit(x, 11u, r[7]) == right) {
            fr_n(x, 2u);
            if (!fr_bit(x, 0u, r[6])) {
                r[14] = fr_ldos(x, player + 0x810u);
                fr_n(x, 2u);
                if (!fr_bit(x, 7u, r[14])) return action_sync_finish(x, player);
                fr_n(x, 1u);
                return action_return(x);
            }
            FR_G(x, 0) = fr_ldos(x, selectors + follow_slot + 2u);
            fr_n(x, 2u);
            if (fr_bit(x, 1u, r[7])) {
                FR_G(x, 0) = fr_ldos(x, selectors + follow_slot);
                fr_n(x, 1u);
            }
            return action_enter(x, 0x19ef8u, 0x14d0cu + ret);
        }
    }
    FR_G(x, 0) = fr_ldos(x, selectors + follow_slot);
    fr_n(x, 2u);
    return action_enter(x, 0x19ef8u, 0x14d0cu + ret);
}

/* Timed advance: wind up, check for a held request, then select
 * the follow-up according to the action orientation. */
static vf2_status action_timed_advance(fr_ctx *x, uint32_t player, uint32_t entry)
{
    uint32_t *r = x->cpu->registers;
    const uint32_t selectors = FR_G(x, 6);
    if (entry == 0x14dc4u) {
        r[3] = fr_ldob(x, player + 0x1b2u);
        fr_cmpo(x, 0u, r[3]);
        fr_n(x, 2u);
        if (r[3] != 0u) {
            fr_cmpo(x, 1u, r[3]);
            fr_n(x, 1u);
            if (r[3] == 1u) goto wait_for_hold;
            fr_cmpo(x, 2u, r[3]);
            fr_n(x, 1u);
            if (r[3] == 2u) goto select_followup;
        }
        FR_G(x, 0) = fr_ldos(x, selectors + 0x1cu);
        r[14] = fr_ldos(x, player + 0x1a8u);
        fr_cmpo(x, FR_G(x, 0), r[14]);
        fr_n(x, 3u);
        if (FR_G(x, 0) != r[14])
            return action_enter(x, 0x19ef8u, 0x14de8u);
    }
    if (entry == 0x14e68u) return action_return(x);
    if (entry == 0x14e10u) {
        r[15] = 10u;
        fr_stos(x, player + 0x1aau, r[15]);
        fr_n(x, 2u);
    }
    r[14] = fr_ldob(x, player + 0x1b2u);
    r[15] = r[14] + 1u;
    fr_stob(x, player + 0x1b2u, r[15]);
    fr_n(x, 3u);
    if (entry == 0x14e10u) goto select_followup;

wait_for_hold:
    r[14] = fr_ldos(x, player + 0x1aau);
    fr_cmpo(x, 10u, r[14]);
    fr_n(x, 2u);
    if (r[14] < 10u) return action_return(x);
    r[15] = fr_ld(x, player + 0x5b8u);
    fr_n(x, 2u);
    if (!fr_bit(x, 2u, r[15])) {
        r[15] = 0u;
        fr_st(x, player + 0x19cu, 0u);
        fr_n(x, 2u);
        return action_return(x);
    }
    FR_G(x, 0) = fr_ldos(x, selectors + 0xa2u);
    fr_n(x, 1u);
    return action_enter(x, 0x19ef8u, 0x14e10u);

select_followup:
    r[15] = fr_ld(x, player);
    fr_n(x, 2u);
    if (!fr_bit(x, 0u, r[15])) return action_return(x);
    r[15] = fr_ld(x, player + 0x5b8u);
    fr_n(x, 2u);
    if (fr_bit(x, 2u, r[15])) {
        FR_G(x, 0) = fr_ldos(x, selectors + 0xa4u);
        r[4] = fr_ld(x, player);
        r[3] = (fr_ld(x, player + 0x1a4u) >> 15u) ^ r[4];
        fr_n(x, 6u);
        if (!fr_bit(x, 6u, r[3])) {
            FR_G(x, 0) = fr_ldos(x, selectors + 0xa6u);
            fr_n(x, 2u);
        }
    } else {
        FR_G(x, 0) = fr_ldos(x, selectors + 0x2au);
        fr_n(x, 1u);
    }
    return action_enter(x, 0x19ef8u, 0x14e68u);
}

/* Hit reaction: select the animation, consume the first motion delta,
 * wait for the grounded animation, and retire the action at its final key. */
/* Launch along the table-authored displacement from the opponent.
 * The TGP rotates the offset and returns the normalized bearing. */
static vf2_status action_packed_recoil(fr_ctx *x, uint32_t player, uint32_t request)
{
    uint32_t *const r = x->cpu->registers;
    r[15] = fr_ld(x, player + 0x1a4u) & ~UINT32_C(2);
    fr_st(x, player + 0x1a4u, r[15]);
    FR_G(x, 0) = request & 0xffffu;
    r[14] = fr_ldos(x, player + 0x1a8u);
    r[6] = fr_ldob(x, player + 0x5beu);
    r[15] = fr_ld(x, 0x500068u);
    const int extended = (r[15] & 0x100000u) != 0u;
    if (extended) r[6] <<= 1u;
    fr_stos(x, player + 0x5bcu, r[6]);
    fr_fifo(x, 0x0b801717u);
    fr_fifo(x, r[6]);
    r[6] = fr_fifo_read(x);
    r[3] = fr_subr(fr_ld(x, player + 0x5ccu), fr_ld(x, 0x50a000u));
    r[4] = fr_addr(0x3f800000u, r[6]);
    r[3] = fr_mulr(0x3f000000u, fr_mulr(r[3], r[4]));
    r[4] = fr_divr(r[6], fr_subr(fr_ld(x, player + 0x1f8u), fr_ld(x, player + 0x81cu)));
    fr_st(x, player + 0x30u, fr_addr(r[3], r[4]));
    fr_n(x, (FR_G(x, 0) == 0u ? 29u : 31u) + (extended ? 1u : 0u));

    r[5] = fr_ld(x, player + 0x698u);
    fr_fifo(x, 0x2d805b5bu);
    fr_fifo(x, fr_ldis(x, player + 0x26u));
    fr_fifo(x, fr_ld(x, player + 0x830u));
    fr_fifo(x, fr_ld(x, player + 0x834u));
    r[3] = fr_fifo_read(x);
    r[4] = fr_fifo_read(x);
    r[3] = fr_subr(fr_ld(x, player + 0x1f4u), fr_subr(r[3], fr_ld(x, player + 0x600u)));
    r[14] = fr_ld(x, player + 0x608u);
    r[13] = fr_ld(x, player + 0x1fcu);
    r[4] = fr_subr(r[13], fr_subr(r[4], r[14]));
    fr_fifo(x, 0x16802d2du);
    fr_fifo(x, r[3]);
    fr_fifo(x, r[4]);
    FR_G(x, 0) = fr_fifo_read(x);
    fr_cmpi(x, FR_G(x, 0), r[5]);
    fr_n(x, 25u);
    if ((int32_t)FR_G(x, 0) > (int32_t)r[5]) {
        FR_G(x, 1) = 0x3ecccccdu;
        r[5] = fr_subr(FR_G(x, 1), r[5]);
        FR_G(x, 0) = fr_divr(FR_G(x, 0), r[5]);
        r[3] = fr_mulr(FR_G(x, 0), r[3]);
        r[4] = fr_mulr(FR_G(x, 0), r[4]);
        fr_n(x, 5u);
    }
    fr_st(x, player + 0x2cu, fr_divr(r[6], r[3]));
    fr_st(x, player + 0x34u, fr_divr(r[6], r[4]));
    r[5] = 0u;
    r[15] = 0x17802f2fu;
    fr_fifo(x, r[15]);
    fr_fifo(x, 0u);
    fr_fifo(x, r[4]);
    fr_fifo(x, r[3]);
    fr_fifo(x, 0u);
    r[6] = fr_fifo_read(x);
    fr_stos(x, player + 0x5c2u, r[6]);
    fr_n(x, 13u);
    return action_enter(x, 0x18b14u, 0x15590u);
}

static vf2_status action_packed_recoil_finish(fr_ctx *x, uint32_t player)
{
    uint32_t *const r = x->cpu->registers;
    r[14] = fr_ldob(x, player + 0x1b2u);
    fr_stob(x, player + 0x1b2u, r[14] + 1u);
    r[15] = fr_ld(x, player + 0x19cu);
    const int impulse = fr_bit(x, 18u, r[15]);
    FR_G(x, 0) = impulse ? 0x009e0d5fu : 0x009e0e5fu;
    fr_n(x, 6u);
    x->cpu->ip = impulse ? 0x155c4u : 0x155b0u;
    fr_call(x, 0x439acu, fr_sound_dedup);
    x->cpu->ip = impulse ? 0x155c8u : 0x155b4u;
    fr_call(x, 0x43888u, fr_sound_queue_command);
    return action_return(x);
}

static void action_recoil_landing_sound(fr_ctx *x)
{
    const uint32_t player = FR_G(x, 7);
    const uint32_t commands = fr_ld(x, 0x0201e29cu + 4u * FR_G(x, 0));
    const uint32_t stage = fr_ldob(x, 0x500064u);
    uint32_t variant = fr_ldob(x, 0x6eeacu + 256u * stage);
    const uint32_t type = fr_ldob(x, player + 0x1b1u);
    fr_cmpo(x, 9u, type);
    fr_n(x, 6u);
    if (type == 9u) {
        FR_G(x, 0) = fr_ld(x, commands + 8u);
        fr_n(x, 3u);
        x->cpu->ip = 0x43994u;
        fr_call(x, 0x439acu, fr_sound_dedup);
        x->cpu->ip = 0x43998u;
        fr_call(x, 0x43888u, fr_sound_queue_command);
    } else {
        const uint32_t cue = fr_ldos(x, player + 0x624u);
        fr_cmpo(x, 0u, cue);
        fr_n(x, 2u);
        if (cue != 0u) { variant = 0u; fr_n(x, 2u); }
    }
    FR_G(x, 0) = fr_ld(x, commands + 4u * variant);
    fr_n(x, 2u);
    x->cpu->ip = 0x439a4u;
    fr_call(x, 0x439acu, fr_sound_dedup);
    x->cpu->ip = 0x439a8u;
    fr_call(x, 0x43888u, fr_sound_queue_command);
}

static vf2_status action_packed_recoil_land(fr_ctx *x, uint32_t player, uint32_t request)
{
    uint32_t *const r = x->cpu->registers;
    r[3] = 2u;
    r[15] = fr_ld(x, player);
    fr_n(x, 8u);
    if (fr_bit(x, 2u, r[15])) return action_return(x);
    r[15] = request;
    const int impulse = fr_bit(x, 18u, r[15]);
    FR_G(x, 0) = impulse ? 2u : 1u;
    x->cpu->ip = impulse ? 0x15618u : 0x1560cu;
    fr_n(x, 3u);
    fr_call(x, 0x43950u, action_recoil_landing_sound);
    fr_n(x, impulse ? 0u : 1u);
    r[3] = 0u;
    for (unsigned i = 0u; i < 3u; ++i) fr_st(x, player + 0x2cu + 4u * i, 0u);
    r[15] = 0u;
    fr_st(x, player + 0x19cu, 0u);
    r[13] = fr_ldos(x, player + 0x1aau);
    r[14] = fr_ldos(x, player + 0x80cu);
    fr_cmpi(x, r[13], r[14]);
    fr_n(x, 9u);
    if (r[13] <= r[14]) {
        r[15] = fr_ld(x, player + 0x1a4u) | 1u;
        fr_st(x, player + 0x1a4u, r[15]);
        fr_n(x, 3u);
    }
    return action_return(x);
}

static vf2_status action_impact(fr_ctx *x, uint32_t player, uint32_t entry)
{
    uint32_t *const r = x->cpu->registers;
    if (entry == 0x1499cu) {
        r[3] = fr_ldob(x, player + 0x1b2u);
        const uint32_t phase = r[3];
        const uint32_t arm = phase <= 4u ? phase : 4u;
        fr_cmpi(x, phase, arm);
        fr_n(x, 2u + arm);
        if (phase == 1u) goto first_delta;
        if (phase == 2u) goto grounded;
        if (phase == 3u) goto wait_for_key;
        if (phase == 4u) goto finish;

        r[14] = fr_ld(x, player);
        r[15] = r[14] | 0x10u;
        fr_st(x, player, r[15]);
        r[3] = 0u;
        for (unsigned i = 0u; i < 3u; ++i) fr_st(x, player + 0x2cu + 4u * i, 0u);
        FR_G(x, 0) = fr_ldos(x, player + 0x19cu);
        r[14] = fr_ldob(x, player + 0x19eu);
        fr_cmpo(x, 1u, r[14]);
        fr_n(x, 10u);
        if (r[14] != 1u) return action_enter(x, 0x19ef0u, 0x15690u);

        r[15] = fr_ld(x, player + 0x1a4u) & ~0x40u;
        fr_st(x, player + 0x1a4u, r[15]);
        r[3] = fr_ldis(x, player + 0x616u);
        fr_n(x, 6u);
        if (fr_bit(x, 11u, r[15])) {
            r[3] ^= 0x8000u;
            fr_n(x, 1u);
        }
        fr_stos(x, player + 0x26u, r[3]);
        fr_n(x, 1u);
        return action_enter(x, 0x19ef0u, 0x1579cu);
    }
    if (entry == 0x1579cu) goto retire;
    if (entry == 0x15730u) goto ground_impact;

    r[14] = fr_ldob(x, player + 0x19eu);
    fr_cmpo(x, 2u, r[14]);
    fr_n(x, 2u);
    if (r[14] == 2u) goto retire;
    r[14] = fr_ldob(x, player + 0x1b2u);
    r[15] = r[14] + 1u;
    fr_stob(x, player + 0x1b2u, r[15]);
    fr_n(x, 3u);

first_delta:
    r[13] = fr_ldos(x, player + 0x1aau);
    r[14] = fr_ldos(x, player + 0x80eu);
    fr_cmpo(x, r[13], r[14]);
    fr_n(x, 3u);
    if (r[13] < r[14]) return action_return(x);
    r[15] = fr_ld(x, 0x500068u);
    fr_n(x, 2u);
    if (fr_bit(x, 20u, r[15])) {
        for (unsigned i = 0; i < 3u; ++i) {
            r[13] = 0x3f000000u;
            r[10] = fr_mulr(r[13], fr_ld(x, player + 0x5e0u + 4u * i));
            r[14] = fr_ld(x, player + 0x2cu + 4u * i);
            r[15] = fr_addr(r[10], r[14]);
            fr_st(x, player + 0x2cu + 4u * i, r[15]);
        }
        fr_n(x, 19u);
    } else {
        for (unsigned i = 0; i < 3u; ++i) {
            r[15] = fr_ld(x, player + 0x5e0u + 4u * i);
            fr_st(x, player + 0x2cu + 4u * i, r[15]);
        }
        fr_n(x, 6u);
    }
    return action_enter(x, 0x18b14u, 0x15730u);

ground_impact:
    r[14] = fr_ldob(x, player + 0x1b2u);
    r[15] = r[14] + 1u;
    fr_stob(x, player + 0x1b2u, r[15]);
    fr_n(x, 3u);
grounded:
    r[15] = fr_ld(x, player);
    fr_n(x, 2u);
    if (fr_bit(x, 2u, r[15])) return action_return(x);
    r[15] = fr_ldis(x, player + 0x818u);
    fr_stos(x, player + 0x1aau, r[15]);
    fr_n(x, 3u);
    goto recovery_cue;

wait_for_key:
    r[13] = fr_ldos(x, player + 0x1aau);
    r[14] = fr_ldos(x, player + 0x818u);
    fr_cmpo(x, r[13], r[14]);
    fr_n(x, 3u);
    if (r[13] < r[14]) return action_return(x);
recovery_cue:
    FR_G(x, 0) = 0u;
    fr_n(x, 1u);
    x->cpu->ip = 0x1576cu;
    fr_call(x, 0x43950u, fr_animation_sound_variant);
    r[15] = 0u;
    fr_stob(x, player + 0x6d9u, r[15]);
    fr_n(x, 3u);

retire:
    r[15] = 4u;
    fr_stob(x, player + 0x1b2u, r[15]);
    fr_n(x, 2u);
finish:
    r[13] = fr_ldos(x, player + 0x1aau);
    r[14] = fr_ldos(x, player + 0x800u);
    fr_cmpo(x, r[13], r[14]);
    fr_n(x, 3u);
    if (r[13] < r[14]) return action_return(x);
    r[15] = fr_ld(x, player + 0x1a4u);
    fr_n(x, 2u);
    if (fr_bit(x, 15u, r[15])) {
        r[14] = fr_ld(x, player);
        r[15] = r[14] & ~0x10u;
        fr_st(x, player, r[15]);
        r[15] = 0u;
        fr_st(x, player + 0x19cu, r[15]);
        fr_n(x, 5u);
    } else {
        r[15] = 13u << 24;
        fr_st(x, player + 0x198u, r[15]);
        fr_n(x, 2u);
    }
    return action_return(x);
}

/* Linked reaction: hold for the partner, select the grounded pose,
 * and count down before the recovery action. */
static int grapple_grounded(fr_ctx *x, uint32_t player)
{
    const int32_t timer = (int32_t)fr_ldis(x, player + 0x5deu);
    const int32_t extension = 4 * (int32_t)fr_ldos(x, player + 0x5dcu);
    return timer <= 0 || timer <= extension;
}

static int grapple_reaction_tag(uint32_t tag)
{
    return tag <= 9u && tag != 2u;
}

static int grapple_wait_supported(fr_ctx *x, uint32_t player)
{
    const uint32_t phase = fr_ldob(x, player + 0x1b2u);
    const uint32_t tag = fr_ldob(x, player + 0x19eu);
    if (phase < 3u) {
        const uint32_t flags = fr_ld(x, player);
        if (phase < 2u && (!(flags & 1u) || (flags & 32u) ||
            (int32_t)fr_ldis(x, player + 0x1acu) <= 0))
            return x->status == VF2_OK;
        return (!grapple_grounded(x, player) || grapple_reaction_tag(tag)) && x->status == VF2_OK;
    }
    if (phase == 3u)
        return grapple_reaction_tag(tag) && x->status == VF2_OK;
    return (phase == 4u || phase == 5u) && x->status == VF2_OK;
}

/* Bounds-check both orientations of the recovery vector at the
 * torso and foot positions. Keep the game's float-bit comparisons. */
static int grapple_within_bounds(fr_ctx *x, uint32_t a, uint32_t b)
{
    uint32_t *const r = x->cpu->registers;
    FR_G(x, 0) = fr_addr(r[4], a);
    FR_G(x, 1) = fr_addr(r[5], b);
    fr_n(x, 2u);
    for (unsigned axis = 0u; axis < 2u; ++axis) {
        r[15] = fr_addr(0x3e4ccccdu, FR_G(x, axis) & 0x7fffffffu);
        r[14] = fr_ld(x, 0x50a00cu);
        fr_cmpi(x, r[15], r[14]);
        fr_n(x, 5u);
        if (axis == 0u && (int32_t)r[15] > (int32_t)r[14])
            return 0;
    }
    return (int32_t)r[15] <= (int32_t)r[14];
}

static void grapple_recovery_distances(fr_ctx *x, uint32_t player)
{
    uint32_t *const r = x->cpu->registers;
    r[12] = fr_ld(x, player + 0x1f4u);
    r[13] = fr_ld(x, player + 0x1fcu);
    r[8] = fr_ld(x, player + 0x200u);
    r[9] = fr_ld(x, player + 0x208u);
    r[10] = fr_ld(x, player + 0x284u);
    r[11] = fr_ld(x, player + 0x28cu);
    fr_fifo(x, 0x2d805b5bu);
    fr_fifo(x, fr_ldis(x, player + 0x26u));
    fr_fifo(x, 0x3f800000u);
    fr_fifo(x, 0u);
    r[4] = fr_fifo_read(x);
    r[5] = fr_fifo_read(x);
    fr_n(x, 16u);
    for (unsigned sign = 0u; sign < 2u; ++sign) {
        const unsigned distance = 2u + sign;
        FR_G(x, distance) = 0x461c4000u;
        fr_n(x, 1u);
        int accepted = grapple_within_bounds(x, r[8], r[9]);
        fr_n(x, 1u);
        if (accepted) {
            accepted = grapple_within_bounds(x, r[10], r[11]);
            fr_n(x, 1u);
        }
        if (accepted) {
            FR_G(x, 0) = fr_addr(r[4], r[12]);
            FR_G(x, 1) = fr_addr(r[5], r[13]);
            r[15] = 0x16802d2du;
            fr_fifo(x, r[15]);
            fr_fifo(x, FR_G(x, 0));
            fr_fifo(x, FR_G(x, 1));
            FR_G(x, distance) = fr_fifo_read(x);
            fr_n(x, 7u);
        }
        if (sign == 0u) {
            r[4] ^= 0x80000000u;
            r[5] ^= 0x80000000u;
            fr_n(x, 2u);
        }
    }
}

static vf2_status grapple_wait(fr_ctx *x, uint32_t player)
{
    uint32_t *const r = x->cpu->registers;
    FR_G(x, 0) = 0u;
    r[3] = fr_ldob(x, player + 0x1b2u);
    const uint32_t phase = r[3];
    r[6] = fr_ld(x, player + 0x5b8u);
    r[7] = fr_ld(x, player + 0x1a4u);
    fr_cmpi(x, phase, phase);
    fr_n(x, 5u + phase);
    if (phase == 4u) {
        fr_n(x, 1u);
        if (fr_bit(x, 2u, r[7])) {
            r[15] = 0u;
            fr_st(x, player + 0x19cu, r[15]);
            fr_n(x, 2u);
            return action_return(x);
        }
        goto select_pose;
    }
    if (phase == 5u) goto end_pose;
    if (phase < 2u) {
        if (phase == 0u) {
            r[15] = 0u;
            fr_stos(x, player + 0x5dcu, r[15]);
            fr_st(x, player + 0x1218u, r[15]);
            r[15] = r[7] | (1u << 16u);
            fr_st(x, player + 0x1a4u, r[15]);
            r[14] = fr_ldob(x, player + 0x1b2u);
            r[15] = r[14] + 1u;
            fr_stob(x, player + 0x1b2u, r[15]);
            fr_n(x, 8u);
        }
        r[3] = fr_ld(x, player);
        fr_n(x, 2u);
        if (!fr_bit(x, 0u, r[3])) goto select_pose;
        fr_n(x, 1u);
        if (fr_bit(x, 5u, r[3])) goto end_pose;
        r[14] = fr_ldis(x, player + 0x1acu);
        fr_cmpi(x, 0u, r[14]);
        fr_n(x, 2u);
        if ((int32_t)r[14] <= 0) goto end_pose;
        const uint32_t selectors = FR_G(x, 6);
        FR_G(x, 0) = fr_ldos(x, selectors + 0x3eu);
        fr_n(x, 2u);
        if (fr_bit(x, 11u, r[7])) {
            FR_G(x, 0) = fr_ldos(x, selectors + 0x40u);
            fr_n(x, 1u);
        }
        r[14] = fr_ldob(x, player + 0x1b2u);
        r[15] = r[14] + 1u;
        fr_stob(x, player + 0x1b2u, r[15]);
        fr_n(x, 3u);
    }
    if (phase <= 2u) {
        r[5] = fr_ldis(x, player + 0x5deu);
        fr_cmpi(x, 0u, r[5]);
        fr_n(x, 2u);
        if ((int32_t)r[5] > 0) {
            r[14] = fr_ldos(x, player + 0x5dcu);
            r[3] = 4u * r[14];
            fr_cmpi(x, r[3], r[5]);
            fr_n(x, 3u);
            if ((int32_t)r[5] > (int32_t)r[3]) {
                r[15] = r[5] - 1u;
                fr_stos(x, player + 0x5deu, r[15]);
                fr_n(x, 3u);
                goto select_pose;
            }
        }
        r[15] = 0u;
        fr_stos(x, player + 0x5deu, r[15]);
        r[14] = fr_ld(x, player);
        r[15] = r[14] & ~(1u << 4u);
        fr_st(x, player, r[15]);
        r[15] = 0u;
        fr_stos(x, player + 0x1aeu, r[15]);
        r[14] = fr_ldob(x, player + 0x1b2u);
        r[15] = r[14] + 1u;
        fr_stob(x, player + 0x1b2u, r[15]);
        fr_n(x, 10u);
    }
    r[10] = fr_ldob(x, player + 0x19eu);
    fr_cmpo(x, 0u, r[10]);
    fr_n(x, 2u);
    if (r[10] == 0u) {
        r[13] = 40u;
        r[14] = fr_ldos(x, player + 0x1aeu);
        fr_cmpo(x, r[13], r[14]);
        fr_n(x, 3u);
        if (r[14] < 40u) goto select_pose;
        r[14] = fr_ldob(x, player + 0x1b1u);
        fr_cmpo(x, 8u, r[14]);
        fr_n(x, 2u);
        if (r[14] == 8u) {
            r[13] = 60u;
            r[14] = fr_ldos(x, player + 0x1aeu);
            fr_cmpo(x, r[13], r[14]);
            fr_n(x, 3u);
            if (r[14] < 60u) goto select_pose;
        }
    }
    r[15] = fr_ld(x, player) & ~(1u << 29u);
    fr_st(x, player, r[15]);
    r[14] = fr_ldob(x, player + 0x1b2u);
    r[15] = r[14] + 1u;
    fr_stob(x, player + 0x1b2u, r[15]);
    r[14] = fr_ld(x, player);
    r[15] = r[14] & ~(1u << 6u);
    fr_st(x, player, r[15]);
    fr_n(x, 9u);
    const uint32_t selectors = FR_G(x, 6);
    static const uint8_t early_tags[] = {3u, 4u, 5u, 7u, 6u, 9u, 8u};
    static const uint8_t table[][4] = {
        {0x7au, 0x80u, 0x7eu, 0x7cu}, {0x72u, 0x78u, 0x76u, 0x74u},
        {0x6au, 0x70u, 0x6eu, 0x6cu}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u},
        {0x82u, 0x88u, 0x86u, 0x84u}, {0x8au, 0x90u, 0x8eu, 0x8cu}
    };
    for (unsigned i = 0u; i < sizeof(early_tags); ++i) {
        fr_cmpo(x, early_tags[i], r[10]);
        fr_n(x, 1u);
        if (r[10] != early_tags[i]) continue;

        const int direction = fr_bit(x, 0u, r[6]);
        fr_n(x, 1u);
        if (i == 3u || i == 4u) {
            if (direction != (i == 3u)) {
                fr_n(x, 1u);
                goto default_pose;
            }
            r[3] = 0x40200000u;
            r[13] = fr_ld(x, player + (i == 3u ? 0x5f8u : 0x5fcu));
            fr_cmpi(x, r[13], r[3]);
            fr_n(x, 3u);
            if ((int32_t)r[13] < (int32_t)r[3]) goto default_pose;
            const uint32_t offset = i == 3u ? 0x62u : 0x66u;
            FR_G(x, 0) = fr_ldos(x, selectors + offset);
            fr_n(x, 2u);
            if (fr_bit(x, 11u, r[7])) {
                FR_G(x, 0) = fr_ldos(x, selectors + offset + 2u);
                fr_n(x, 2u);
            }
        } else {
            const unsigned axis = direction ? 2u : 0u;
            FR_G(x, 0) = fr_ldos(x, selectors + table[i][axis]);
            fr_n(x, 2u);
            if (fr_bit(x, 11u, r[7])) {
                FR_G(x, 0) = fr_ldos(x, selectors + table[i][axis + 1u]);
                fr_n(x, 2u);
            }
        }
        goto enter_pose;
    }
    grapple_recovery_distances(x, player);
    r[10] = fr_ldob(x, player + 0x19eu);
    static const uint8_t boundary_tags[] = {11u, 12u, 2u, 10u};
    for (unsigned i = 0u; i < sizeof(boundary_tags); ++i) fr_cmpo(x, boundary_tags[i], r[10]);
    fr_n(x, 6u);
default_pose:
    ;
    const int alternate_side = fr_bit(x, 11u, r[7]);
    fr_n(x, 1u);
    if (!alternate_side) {
        const int airborne = fr_bit(x, 0u, r[6]);
        FR_G(x, 0) = fr_ldos(x, selectors + (airborne ? 0x4au : 0x42u));
        fr_n(x, 3u);
    } else {
        FR_G(x, 0) = fr_ldos(x, selectors + 0x48u);
        fr_n(x, 2u);
        if (!fr_bit(x, 0u, r[6])) {
            FR_G(x, 0) = fr_ldos(x, selectors + 0x50u);
            fr_n(x, 1u);
        }
    }
enter_pose:
    return action_enter(x, 0x19ef8u, 0x15d9cu);

select_pose:
    fr_cmpo(x, 0u, FR_G(x, 0));
    fr_n(x, 1u);
    return FR_G(x, 0) != 0u ? action_enter(x, 0x19ef8u, 0x15db8u) : action_return(x);

end_pose:
    r[15] = fr_ldis(x, player + 0x800u);
    fr_stos(x, player + 0x1aau, r[15]);
    fr_n(x, 2u);
    return action_return(x);
}

/* Finish a synchronized motion by advancing proportionally to the
 * opponent's remaining frames. When it has nearly finished, keep the end
 * frame rather than dividing by its remaining duration. */
static vf2_status action_sync_motion_tail(fr_ctx *x, uint32_t player)
{
    uint32_t *const r = x->cpu->registers;
    const uint32_t other = FR_G(x, 8);

    r[15] = fr_ld(x, other + 0x1a4u);
    fr_n(x, 2u);
    if (fr_bit(x, 8u, r[15])) {
        r[7] = fr_ldos(x, player + 0x1aau);
        r[6] = fr_ldos(x, player + 0x800u);
        r[5] = r[6] - r[7];
        r[13] = fr_ldos(x, other + 0x1aau);
        r[14] = fr_ldos(x, other + 0x808u);
        r[4] = r[14] - r[13] + fr_ldob(x, player + 4u);
        r[13] = fr_ldob(x, player + 4u);
        fr_cmpi(x, 1u, r[4]);
        fr_n(x, 9u);
        if ((int32_t)r[4] > 1) {
            r[6] = r[7] + r[5] / r[4];
            fr_n(x, 2u);
        }
        fr_stos(x, player + 0x1aau, r[6]);
        fr_n(x, 1u);
    }
    return action_return(x);
}

static vf2_status action_sync_motion(fr_ctx *x, uint32_t player)
{
    uint32_t *const r = x->cpu->registers;
    const uint32_t selectors = FR_G(x, 6);

    r[7] = fr_ld(x, player + 0x1a4u);
    r[6] = fr_ld(x, player);
    fr_n(x, 3u);
    if (!fr_bit(x, 3u, r[7])) {
        FR_G(x, 0) = fr_ldos(x, selectors + 0xau);
        r[14] = fr_ldos(x, player + 0x810u);
        fr_n(x, 3u);
        if (fr_bit(x, 7u, r[14]))
            return action_enter(x, 0x1b654u, 0x14b04u);
        return action_enter(x, 0x19ef8u, 0x14afcu);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 9u, r[7])) return action_return(x);
    fr_n(x, 1u);
    if (!fr_bit(x, 0u, r[6])) {
        r[13] = fr_ldos(x, selectors + 0xau);
        r[14] = fr_ldos(x, player + 0x1a8u);
        fr_cmpi(x, r[13], r[14]);
        fr_n(x, 3u);
        if (r[13] == r[14]) return action_sync_motion_tail(x, player);
        r[14] = fr_ldos(x, player + 0x810u);
        fr_n(x, 2u);
        if (!fr_bit(x, 7u, r[14])) {
            FR_G(x, 0) = fr_ldos(x, selectors + 0xau);
            fr_n(x, 1u);
            return action_enter(x, 0x1b668u, 0x14ae4u);
        }
        r[15] = fr_ld(x, player + 0x804u);
        fr_n(x, 2u);
        if (fr_bit(x, 13u, r[15])) {
            FR_G(x, 0) = fr_ldos(x, selectors + 0x16u);
            fr_n(x, 2u);
            if (fr_bit(x, 1u, r[7])) return action_enter(x, 0x1b654u, 0x14ad4u);
            return action_enter(x, 0x19ef8u, 0x14b14u);
        }
        fr_n(x, 1u);
        if (fr_bit(x, 2u, r[7])) return action_return(x);
        fr_n(x, 1u);
    }
    FR_G(x, 0) = fr_ldos(x, selectors + 2u);
    fr_n(x, 1u);
    return action_enter(x, 0x19ef8u, 0x14b14u);
}

/* Stagger: decay the incoming push velocity, then transition through
 * the authored stagger motion and release player control at its end. */
static vf2_status action_stagger(fr_ctx *x, uint32_t player, int resume)
{
    uint32_t *const r = x->cpu->registers;

    if (!resume) {
        r[13] = fr_ld(x, 0x1b7d8u);
        r[14] = fr_ld(x, player + 0x5d4u);
        r[15] = fr_b(fr_f(r[13]) + fr_f(r[14]));
        fr_st(x, player + 0x5d4u, r[15]);
        r[5] = fr_ldis(x, player + 0x5deu) - 1u;
        fr_stos(x, player + 0x5deu, r[5]);
        r[3] = fr_ldob(x, player + 0x1b2u);
        const uint32_t phase = r[3];
        fr_n(x, 8u);
        fr_cmpo(x, 0u, phase);
        fr_n(x, 1u);
        if (phase == 0u) {
            static const uint32_t from[] = {0x5e0u, 0x5e8u, 0x5e0u, 0x5e8u};
            static const uint32_t to[] = {0x2cu, 0x34u, 0x5c8u, 0x5d0u};
            r[15] = fr_ld(x, player) | (1u << 4u);
            fr_st(x, player, r[15]);
            r[14] = fr_ldob(x, player + 0x19eu);
            fr_cmpo(x, 1u, r[14]);
            fr_n(x, 5u);
            if (r[14] != 1u) {
                for (unsigned i = 0u; i < 4u; ++i) {
                    r[13] = fr_ld(x, player + from[i]);
                    r[14] = fr_ld(x, i < 2u ? 0x1b7dcu : 0x1b7e0u);
                    r[15] = fr_b(fr_f(r[13]) * fr_f(r[14]));
                    fr_st(x, player + to[i], r[15]);
                    fr_n(x, 4u);
                }
            }
            FR_G(x, 0) = fr_ldos(x, player + 0x19cu);
            fr_cmpo(x, 0u, FR_G(x, 0));
            fr_n(x, 2u);
            if (FR_G(x, 0)) return action_enter(x, 0x19ef0u, 0x15284u);
        } else {
            fr_cmpo(x, 1u, phase);
            fr_n(x, 1u);
            if (phase == 1u) {
                r[14] = fr_ldos(x, player + 0x80au);
                r[3] = r[14] - 1u;
                r[13] = fr_ldos(x, player + 0x1aau);
                fr_cmpo(x, r[13], r[3]);
                fr_n(x, 4u);
                if (r[13] < r[3]) return action_return(x);
                r[14] = phase;
                r[15] = phase + 1u;
                fr_stob(x, player + 0x1b2u, r[15]);
                fr_n(x, 3u);
            } else {
                fr_cmpo(x, 2u, phase);
                fr_n(x, 1u);
                if (phase != 2u) {
                    fr_cmpo(x, 3u, phase);
                    fr_n(x, 1u);
                }
            }
            if (phase <= 2u) {
                r[13] = fr_ldos(x, player + 0x80cu);
                r[3] = fr_ldos(x, player + 0x80au) - 1u;
                r[4] = r[5] - r[13] + r[3];
                fr_cmpi(x, 0u, r[4]);
                fr_n(x, 6u);
                if ((int32_t)r[4] >= 0) {
                    fr_stos(x, player + 0x1aau, r[3]);
                    fr_n(x, 1u);
                    return action_return(x);
                }
                r[15] = fr_ld(x, player) & ~(1u << 4u);
                fr_st(x, player, r[15]);
                r[14] = fr_ldob(x, player + 0x1b2u);
                r[15] = r[14] + 1u;
                fr_stob(x, player + 0x1b2u, r[15]);
                fr_n(x, 6u);
            }
            fr_cmpi(x, 0u, r[5]);
            fr_n(x, 1u);
            if ((int32_t)r[5] <= 0) {
                r[15] = 0u;
                fr_st(x, player + 0x19cu, 0u);
                r[3] = fr_ld(x, player + 0x1a4u);
                fr_n(x, 4u);
                if (!fr_bit(x, 24u, r[3])) {
                    r[3] &= ~1u;
                    fr_st(x, player + 0x1a4u, r[3]);
                    fr_n(x, 2u);
                }
            }
            return action_return(x);
        }
    }
    r[14] = fr_ldob(x, player + 0x1b2u);
    r[15] = r[14] + 1u;
    fr_stob(x, player + 0x1b2u, r[15]);
    fr_n(x, 3u);
    return action_return(x);
}

/* Locate one typed section in the selected motion record. */
static void action_find_section(fr_ctx *x)
{
    const uint32_t wanted = FR_G(x, 1);
    FR_G(x, 0) = fr_ld(x, 0x0200d34cu + 4u * (FR_G(x, 0) & 0x1fffu)) + 8u;
    fr_n(x, 4u);
    for (unsigned i = 0u; i < 32u && x->status == VF2_OK; ++i) {
        const uint32_t section = fr_ldob(x, FR_G(x, 0));
        fr_cmpo(x, wanted, section);
        fr_n(x, 2u);
        if (section == wanted) return;
        fr_cmpo(x, 0u, section);
        fr_n(x, 1u);
        if (section != 0u) {
            fr_cmpo(x, 8u, section);
            fr_n(x, 1u);
        }
        if (section == 0u || section == 8u) {
            FR_G(x, 0) = 0u;
            fr_n(x, 1u);
            return;
        }
        FR_G(x, 0) += fr_ldob(x, 0x1b7f6u + section);
        fr_n(x, 3u);
    }
    fr_unsupported(x);
}

static void action_swap_fighters(fr_ctx *x)
{
    x->cpu->registers[15] = FR_G(x, 8);
    FR_G(x, 8) = FR_G(x, 7);
    FR_G(x, 7) = x->cpu->registers[15];
    fr_n(x, 3u);
}

/* Test the opponent's incoming attack and find a response that fits
 * in its remaining motion window. */
static vf2_status action_counter_motion(fr_ctx *x)
{
    uint32_t *const r = x->cpu->registers;
    const uint32_t player = FR_G(x, 7);
    const uint32_t other = FR_G(x, 8);
    switch (x->cpu->ip) {
    case 0x1b694u:
        r[10] = fr_ldos(x, other + 0x6b2u);
        r[15] = fr_ld(x, player + 0x1a4u);
        fr_n(x, 3u);
        if (fr_bit(x, 13u, r[15])) {
            r[13] = fr_ldos(x, player + 0x6bcu);
            fr_cmpo(x, r[13], r[10]);
            fr_n(x, 2u);
            if (r[13] == r[10]) {
                r[3] = fr_ldos(x, player + 0x808u);
                fr_cmpo(x, 0u, r[3]);
                fr_n(x, 2u);
                if (r[3]) { --r[3]; fr_n(x, 1u); }
                r[4] = fr_ldos(x, player + 0x1aau);
                fr_cmpi(x, r[4], r[3]);
                fr_n(x, 2u);
                if ((int32_t)r[4] > (int32_t)r[3]) { r[4] = r[3]; fr_n(x, 1u); }
                fr_stos(x, player + 0x1aau, r[4]);
                FR_G(x, 0) = 1u;
                fr_n(x, 2u);
                return action_return(x);
            }
        }
        r[15] = fr_ld(x, player + 0x5b8u);
        fr_n(x, 2u);
        if (fr_bit(x, 0u, r[15])) break;
        FR_G(x, 0) = 0u;
        fr_n(x, 1u);
        action_swap_fighters(x);
        return action_enter(x, 0x230d4u, 0x1b6c4u);
    case 0x1b6c4u:
        action_swap_fighters(x);
        fr_cmpo(x, 0u, FR_G(x, 0));
        fr_n(x, 1u);
        if (FR_G(x, 0) == 0u) break;
        r[13] = fr_ldob(x, player + 4u);
        r[14] = fr_ldos(x, player + 0x808u);
        r[3] = r[14] - r[13] - fr_ldos(x, player + 0x1aau);
        FR_G(x, 1) = 2u;
        r[11] = FR_G(x, 0);
        fr_n(x, 7u);
        x->cpu->ip = 0x1b6f4u;
        fr_call(x, 0x1ab34u, action_find_section);
        r[15] = fr_ldob(x, FR_G(x, 0) + 2u) << 8u;
        r[4] = r[15] + fr_ldob(x, FR_G(x, 0) + 1u) - 1u;
        fr_cmpo(x, r[4], r[3]);
        fr_n(x, 6u);
        if (r[4] < r[3]) break;
        FR_G(x, 0) = r[11];
        fr_n(x, 1u);
        return action_enter(x, 0x19ef8u, 0x1b714u);
    case 0x1b714u:
        fr_stos(x, player + 0x6bcu, r[10]);
        FR_G(x, 0) = 1u;
        fr_n(x, 2u);
        return action_return(x);
    default:
        return VF2_ERROR_UNSUPPORTED;
    }
    FR_G(x, 0) = 0u;
    fr_n(x, 1u);
    return action_return(x);
}

/* When the partner has no follow-up collision record (or the current
 * fighter is already committed), select the ordinary synchronized pose. */
static vf2_status action_counter_fallback(fr_ctx *x, uint32_t player)
{
    uint32_t *const r = x->cpu->registers;
    const uint32_t selectors = FR_G(x, 6);
    r[15] = fr_ld(x, FR_G(x, 8) + 0x6b4u);
    fr_n(x, 2u);
    if (fr_bit(x, 1u, r[15])) {
        r[15] = fr_ld(x, player + 0x5b8u);
        (void)fr_bit(x, 0u, r[15]);
        fr_n(x, 2u);
    }
    r[7] = fr_ld(x, player + 0x1a4u);
    r[6] = fr_ld(x, player);
    fr_n(x, 3u);
    if (fr_bit(x, 3u, r[7])) {
        FR_G(x, 0) = fr_ldos(x, selectors + 0x14u);
        r[15] = fr_ld(x, player + 0x804u);
        fr_n(x, 3u);
        if (fr_bit(x, 13u, r[15])) {
            r[6] |= 1u << 13u;
            r[14] = fr_ldos(x, player + 0x802u);
            fr_cmpo(x, 0u, r[14]);
            fr_n(x, 3u);
            if (r[14] == 0u) {
                fr_n(x, 1u);
                if (!fr_bit(x, 0u, r[6])) return action_return(x);
                fr_n(x, 1u);
            } else {
                fr_n(x, 1u);
                if (fr_bit(x, 0u, r[6])) return action_return(x);
                r[14] = fr_ldos(x, player + 0x810u);
                fr_n(x, 2u);
                if (!fr_bit(x, 7u, r[14])) return action_sync_finish(x, player);
                fr_n(x, 1u);
                return action_return(x);
            }
        } else {
            fr_n(x, 1u);
            if (!fr_bit(x, 0u, r[6])) {
                r[14] = fr_ldos(x, player + 0x810u);
                fr_n(x, 2u);
                if (!fr_bit(x, 7u, r[14])) {
                    FR_G(x, 0) = fr_ldos(x, selectors + 0x1au);
                    fr_n(x, 1u);
                    return action_enter(x, 0x1b668u, 0x14fd8u);
                }
            }
        }
    } else {
        FR_G(x, 0) = fr_ldos(x, selectors + 0x1au);
        fr_n(x, 2u);
        if (!fr_bit(x, 0u, r[6])) {
            r[14] = fr_ldos(x, player + 0x810u);
            fr_n(x, 2u);
            return fr_bit(x, 7u, r[14]) ? action_enter(x, 0x1b654u, 0x15020u) :
                                           action_enter(x, 0x19ef8u, 0x15018u);
        }
    }
    return action_enter(x, 0x19ef8u, 0x15028u);
}

/* Guard recoil: consume the delay, select a motion, then hold and
 * release the original paired animation window. */
static vf2_status action_guard_recoil(fr_ctx *x, uint32_t player, uint32_t entry)
{
    uint32_t *const r = x->cpu->registers;
    const uint32_t other = FR_G(x, 8);
    if (entry == 0x151c8u) goto after_followup;
    if (entry == 0x150ecu) goto after_selector;
    if (entry == 0x1499cu) {
        r[13] = fr_ld(x, 0x1b7ccu);
        r[14] = fr_ld(x, player + 0x5d4u);
        r[15] = fr_addr(r[13], r[14]);
        fr_st(x, player + 0x5d4u, r[15]);
        r[5] = fr_ldis(x, player + 0x5deu) - 1u;
        fr_stos(x, player + 0x5deu, r[5]);
        r[14] = fr_ldob(x, player + 0x19eu);
        fr_cmpo(x, 1u, r[14]);
        fr_n(x, 9u);
        if (r[14] == 1u) return action_enter(x, 0x1b694u, 0x15058u);
    }
    r[3] = fr_ldob(x, player + 0x1b2u);
    const uint32_t phase = r[3];
    const uint32_t arm = phase < 4u ? phase : 3u;
    fr_cmpo(x, arm, phase);
    fr_n(x, 2u + arm);
    if (phase == 1u) goto hold_intro;
    if (phase == 2u) goto hold_loop;
    if (phase == 3u) goto release_motion;

    r[15] = fr_ld(x, player) | 16u;
    fr_st(x, player, r[15]);
    fr_n(x, 3u);
    static const uint16_t destination[] = {0x2cu, 0x34u, 0x5c8u, 0x5d0u};
    for (unsigned i = 0u; i < 4u; ++i) {
        r[13] = fr_ld(x, player + (i & 1u ? 0x5e8u : 0x5e0u));
        r[14] = fr_ld(x, i < 2u ? 0x1b7d0u : 0x1b7d4u);
        r[15] = fr_mulr(r[13], r[14]);
        fr_st(x, player + destination[i], r[15]);
        fr_n(x, 4u);
    }
    FR_G(x, 0) = fr_ldos(x, player + 0x19cu);
    fr_cmpo(x, 0u, FR_G(x, 0));
    fr_n(x, 2u);
    if (FR_G(x, 0) == 0u) {
        const uint32_t selectors = FR_G(x, 6);
        FR_G(x, 0) = fr_ldos(x, selectors + 0x14u);
        r[3] = fr_ld(x, player + 0x1a4u);
        fr_n(x, 3u);
        if (!fr_bit(x, 3u, r[3])) {
            FR_G(x, 0) = fr_ldos(x, selectors + 0x10u);
            fr_n(x, 1u);
        }
    }
    return action_enter(x, 0x19ef8u, 0x150ecu);

after_selector:
    r[15] = fr_ld(x, player + 0x1a4u) | 1u;
    fr_st(x, player + 0x1a4u, r[15]);
    r[14] = fr_ldob(x, player + 0xa00u);
    fr_cmpo(x, 0u, r[14]);
    fr_n(x, 5u);
    if (r[14] == 0u) {
        for (uint32_t i = 1u; i <= 3u; ++i) fr_stos(x, player + 0x806u + i * 2u, i);
        r[3] = 3u;
        fr_n(x, 7u);
    } else {
        r[3] = fr_ldos(x, player + 0x80cu);
        r[4] = fr_ldos(x, player + 0x800u);
        fr_cmpo(x, r[3], r[4]);
        fr_n(x, 3u);
        if (r[3] > r[4]) {
            fr_stos(x, player + 0x80cu, r[4]);
            fr_n(x, 1u);
        }
        r[3] = fr_ldos(x, player + 0x808u);
        fr_stos(x, player + 0x1aau, r[3]);
        fr_n(x, 2u);
    }
    r[14] = fr_ldob(x, player + 0x1b2u);
    r[15] = r[14] + 1u;
    fr_stob(x, player + 0x1b2u, r[15]);
    fr_n(x, 3u);

hold_intro:
    r[14] = fr_ldos(x, player + 0x80au);
    r[3] = r[14] - 1u;
    r[13] = fr_ldos(x, player + 0x1aau);
    fr_cmpo(x, r[13], r[3]);
    fr_n(x, 4u);
    if (r[13] < r[3]) return action_return(x);
    r[14] = fr_ldob(x, player + 0x1b2u);
    r[15] = r[14] + 1u;
    fr_stob(x, player + 0x1b2u, r[15]);
    fr_n(x, 3u);

hold_loop:
    r[13] = fr_ldos(x, player + 0x80cu);
    r[3] = fr_ldos(x, player + 0x80au) - 1u;
    r[4] = r[5] - r[13] + r[3];
    fr_cmpi(x, 0u, r[4]);
    fr_n(x, 6u);
    if ((int32_t)r[4] >= 0) {
        fr_stos(x, player + 0x1aau, r[3]);
        fr_n(x, 2u);
        goto partner;
    }
    r[14] = fr_ldob(x, player + 0x1b2u);
    r[15] = r[14] + 1u;
    fr_stob(x, player + 0x1b2u, r[15]);
    fr_n(x, 3u);

release_motion:
    fr_cmpi(x, 0u, r[5]);
    fr_n(x, 1u);
    if ((int32_t)r[5] <= 0) {
        fr_st(x, player + 0x19cu, 0u);
        fr_st(x, player + 0x1a4u, fr_ld(x, player + 0x1a4u) & ~1u);
        r[15] = fr_ld(x, player) & ~16u;
        fr_st(x, player, r[15]);
        fr_n(x, 8u);
    }

partner:
    r[10] = fr_ldos(x, other + 0x6b2u);
    r[13] = fr_ldos(x, player + 0x6bcu);
    fr_cmpo(x, r[13], r[10]);
    fr_n(x, 3u);
    if (r[13] == r[10]) return action_return(x);
    r[3] = fr_ld(x, other + 0x6b4u);
    fr_n(x, 2u);
    if (!fr_bit(x, 0u, r[3])) {
        fr_n(x, 1u);
        if (!fr_bit(x, 1u, r[3])) return action_return(x);
    }
    return action_enter(x, 0x1b694u, 0x151c8u);

after_followup:
    fr_cmpo(x, 0u, FR_G(x, 0));
    fr_n(x, 1u);
    if (FR_G(x, 0) != 0u) {
        fr_stob(x, player + 0x19eu, 1u);
        r[15] = 3u;
        fr_stob(x, player + 0x1b2u, r[15]);
        fr_n(x, 4u);
    }
    return action_return(x);
}

static vf2_status active_action_step(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    if (cpu == NULL || (cpu->ip != 0x1499cu && cpu->ip != 0x149ccu &&
                        cpu->ip != 0x14a4cu && cpu->ip != 0x14a64u &&
                        cpu->ip != 0x14a74u && cpu->ip != 0x14a84u &&
                        cpu->ip != 0x14e84u && cpu->ip != 0x14ae4u && cpu->ip != 0x14ad4u && cpu->ip != 0x14b04u &&
                        cpu->ip != 0x14b90u && cpu->ip != 0x14bacu && cpu->ip != 0x14c20u &&
                        cpu->ip != 0x14c3cu && cpu->ip != 0x15730u && cpu->ip != 0x15590u && cpu->ip != 0x14ec8u && cpu->ip != 0x14ef8u && !action_lift_resume(cpu->ip) && !action_selector_return(cpu->ip) && !action_sync_return(cpu->ip)))
        return VF2_ERROR_UNSUPPORTED;
    const uint32_t player = FR_G(&x, 7);
    uint32_t *const r = cpu->registers;

    if (action_sync_return(cpu->ip)) {
        fr_n(&x, 1u);
        return action_sync_finish(&x, player);
    }

    switch (cpu->ip) {
    case 0x1499cu: {
        const uint32_t request = fr_ld(&x, player + 0x19cu);
        if (request == 0u || x.status != VF2_OK) return VF2_ERROR_UNSUPPORTED;
        const uint32_t index = fr_ldob(&x, player + 0x19fu);
        const uint32_t target = fr_ld(&x, 0x1b80cu + 8u * index);
        const int fallback = target == 0x14f04u &&
            (!(fr_ld(&x, FR_G(&x, 8) + 0x6b4u) & 2u) ||
             (fr_ld(&x, player + 0x5b8u) & 1u));
        const int impact = target == 0x1564cu;
        const uint32_t recoil = target == 0x15308u ? fr_ldob(&x, player + 0x1b2u) : 2u;
        const int recoil_wait = recoil < 2u &&
            fr_ldos(&x, player + 0x1aau) < fr_ldos(&x, player + 0x80eu);
        const int recoil_land = target == 0x15308u && recoil == 2u && (request & 0x80000u) == 0u;
        const int recoil_launch = target == 0x15308u && recoil < 2u &&
            (request & 0x100000u) != 0u &&
            ((request & 0xffffu) == 0u || (request & 0xffffu) == fr_ldos(&x, player + 0x1a8u));
        if (x.status != VF2_OK || (target != 0x151e0u && target != 0x14a88u && target != 0x149ecu && target != 0x149b8u && target != 0x14b54u &&
                                         target != 0x14be4u && target != 0x14dc4u &&
                                         target != 0x14c74u && target != 0x14d10u && target != 0x14dacu &&
                                         !(target == 0x14e78u && (fr_ld(&x, FR_G(&x, 8) + 0x6b4u) & 1u)) &&
                                         !impact && !fallback && !recoil_wait && !recoil_launch && !recoil_land && target != 0x1502cu && !(target == 0x157dcu && grapple_wait_supported(&x, player))))
            return VF2_ERROR_UNSUPPORTED;
        r[14] = request;
        r[3] = index;
        r[4] = target;
        fr_cmpo(&x, 0u, request);
        fr_n(&x, 5u);
        if (recoil_land) return action_packed_recoil_land(&x, player, request);
        if (recoil_wait || recoil_launch) {
            r[3] = recoil;
            fr_n(&x, 2u);
            if (recoil == 0u) {
                r[15] = 1u;
                fr_stob(&x, player + 0x1b2u, r[15]);
                fr_n(&x, 3u);
            } else {
                fr_n(&x, 1u);
            }
            r[13] = fr_ldos(&x, player + 0x1aau);
            r[14] = fr_ldos(&x, player + 0x80eu);
            fr_cmpo(&x, r[13], r[14]);
            fr_n(&x, 3u);
            if (recoil_wait) return action_return(&x);
            return action_packed_recoil(&x, player, request);
        }
        if (target == 0x1502cu) return action_guard_recoil(&x, player, cpu->ip);
        if (fallback) return action_counter_fallback(&x, player);
        if (impact) return action_impact(&x, player, cpu->ip);
        if (target == 0x149ecu) return action_ordinary(&x, player);
        if (target == 0x14a88u) return action_sync_motion(&x, player);
        if (target == 0x151e0u) return action_stagger(&x, player, 0);
        if (target == 0x14e78u) {
            r[15] = fr_ld(&x, FR_G(&x, 8) + 0x6b4u);
            (void)fr_bit(&x, 0u, r[15]);
            fr_n(&x, 2u);
            return action_enter(&x, 0x1b694u, 0x14e84u);
        }
        if (target == 0x14b54u || target == 0x14be4u)
            return action_direction(&x, player, target == 0x14be4u);
        if (target == 0x14dacu) {
            r[13] = fr_ldos(&x, player + 0x1aau);
            r[14] = fr_ldos(&x, player + 0x800u);
            fr_cmpo(&x, r[13], r[14]);
            fr_n(&x, 3u);
            if (r[13] >= r[14]) {
                r[15] = 0u;
                fr_st(&x, player + 0x19cu, 0u);
                fr_n(&x, 2u);
            }
            return action_return(&x);
        }
        if (target == 0x14dc4u) return action_timed_advance(&x, player, target);
        if (target == 0x14c74u || target == 0x14d10u)
            return action_sync_select(&x, player, target == 0x14d10u);
        if (target == 0x157dcu) return grapple_wait(&x, player);
        r[14] = fr_ldob(&x, player + 0x1b2u);
        fr_cmpo(&x, 0u, r[14]);
        fr_n(&x, 2u);
        if (r[14] == 0u) {
            FR_G(&x, 0) = fr_ldos(&x, player + 0x19cu);
            fr_n(&x, 1u);
            return action_enter(&x, 0x19ef8u, 0x149ccu);
        }
        fr_n(&x, 1u);
        break;
    }
    case 0x149ccu:
        r[14] = fr_ldob(&x, player + 0x1b2u);
        r[15] = r[14] + 1u;
        fr_stob(&x, player + 0x1b2u, r[15]);
        fr_n(&x, 3u);
        break;
    case 0x14ae4u: case 0x14afcu: case 0x14b04u:
        fr_n(&x, 1u);
        return action_sync_motion_tail(&x, player);
    case 0x14ec8u: case 0x14ef8u: case 0x14f00u: case 0x15028u:
        return action_return(&x);
    case 0x14e84u: {
        const uint32_t selectors = FR_G(&x, 6);
        r[15] = fr_ld(&x, player + 0x1a4u) & ~1u;
        fr_st(&x, player + 0x1a4u, r[15]);
        fr_cmpo(&x, 0u, FR_G(&x, 0));
        fr_n(&x, 4u);
        if (FR_G(&x, 0) != 0u) return action_return(&x);
        r[7] = fr_ld(&x, player + 0x1a4u);
        r[6] = fr_ld(&x, player);
        fr_n(&x, 3u);
        if (fr_bit(&x, 3u, r[7])) {
            FR_G(&x, 0) = fr_ldos(&x, selectors + 0x18u);
            fr_n(&x, 2u);
            if (!fr_bit(&x, 0u, r[6])) {
                r[14] = fr_ldos(&x, player + 0x810u);
                fr_n(&x, 2u);
                if (!fr_bit(&x, 7u, r[14])) return action_enter(&x, 0x1b654u, 0x14ef8u);
            }
        } else {
            FR_G(&x, 0) = fr_ldos(&x, selectors + 0x10u);
            r[15] = fr_ld(&x, player + 0x804u);
            fr_n(&x, 3u);
            if (fr_bit(&x, 13u, r[15])) {
                r[6] |= 1u << 13u;
                r[14] = fr_ldos(&x, player + 0x802u);
                fr_cmpo(&x, 0u, r[14]);
                fr_n(&x, 3u);
                if (r[14] != 0u) return action_return(&x);
                fr_n(&x, 1u);
                if (!fr_bit(&x, 0u, r[6])) return action_return(&x);
                fr_n(&x, 1u);
            } else {
                fr_n(&x, 1u);
                if (!fr_bit(&x, 0u, r[6])) {
                    r[14] = fr_ldos(&x, player + 0x810u);
                    fr_n(&x, 2u);
                    if (fr_bit(&x, 7u, r[14])) {
                        FR_G(&x, 0) = fr_ldos(&x, selectors + 0x18u);
                        fr_n(&x, 1u);
                        return action_enter(&x, 0x1b668u, 0x14ec8u);
                    }
                }
            }
        }
        return action_enter(&x, 0x19ef8u, 0x14f00u);
    }
    case 0x15058u: case 0x150ecu: case 0x151c8u:
        return action_guard_recoil(&x, player, cpu->ip);
    case 0x15284u:
        return action_stagger(&x, player, 1);
    case 0x15590u:
        return action_packed_recoil_finish(&x, player);
    case 0x15690u: case 0x15730u: case 0x1579cu:
        return action_impact(&x, player, cpu->ip);
    case 0x14de8u: case 0x14e10u: case 0x14e68u:
        return action_timed_advance(&x, player, cpu->ip);
    case 0x14a74u:
        fr_n(&x, 1u);
        return action_enter(&x, 0x19ef8u, 0x14a84u);
    default:
        return action_return(&x);
    }
    r[14] = fr_ldos(&x, player + 0x1a8u);
    fr_cmpi(&x, 0u, r[14]);
    fr_n(&x, 2u);
    if (r[14] == 0u) {
        r[15] = 0u;
        fr_st(&x, player + 0x19cu, 0u);
        fr_n(&x, 2u);
    }
    return action_return(&x);
}


/* Consume each fighter's pending contact before arbitrating the exchange.
 * A fresh throw setup has its own movement-table continuation. */
static vf2_status exchange_fighter_update(fr_ctx *x)
{
    const uint32_t player = FR_G(x, 7);
    const uint32_t pending = fr_ld(x, player + 0x198u);
    const uint32_t queued = fr_ld(x, player + 0x654u);
    const uint32_t cursor = fr_ldos(x, player + 0x1aau);
    const uint32_t point = fr_ldos(x, player + 0x62au);
    const uint32_t kind = fr_ldob(x, player + 0x197u);
    if (x->status != VF2_OK || (!pending && (!queued || cursor != point) && kind == 27u))
        return VF2_ERROR_UNSUPPORTED;
    fr_cmpo(x, 0u, pending);
    fr_n(x, 2u);
    if (!pending) {
        fr_cmpo(x, 0u, queued);
        fr_n(x, 2u);
        if (queued) {
            fr_cmpo(x, cursor, point);
            fr_n(x, 3u);
        }
    }
    if (pending || (queued && cursor == point)) {
        fr_st(x, player + 0x194u, pending ? pending : queued);
        fr_st(x, player + 0x654u, 0u);
        fr_n(x, 3u);
        return action_return(x);
    }

    fr_cmpo(x, 28u, kind);
    fr_n(x, 3u);
    if (kind == 28u) {
        fr_stos(x, player + 0x1aau, cursor + 3u);
        fr_n(x, 4u);
    } else {
        fr_n(x, 2u);
        if (!fr_bit(x, 4u, fr_ld(x, player)) || kind == 13u) {
            if ((fr_ld(x, player) & 16u) != 0u) {
                fr_cmpo(x, 13u, kind);
                fr_n(x, 1u);
            }
            const uint32_t request = fr_ld(x, player + 0x194u);
            fr_cmpo(x, 0u, request);
            fr_n(x, 2u);
            if (request != 0u) {
                fr_st(x, player + 0x654u, 0u);
                fr_n(x, 2u);
            }
            return action_return(x);
        }
        fr_cmpo(x, 13u, kind);
        fr_n(x, 1u);
    }
    fr_st(x, player + 0x194u, 0u);
    fr_n(x, 2u);
    return action_return(x);
}

static vf2_status active_exchange_step(vf2_model2a *m, vf2_i960_cpu *cpu)
{
    fr_ctx x = {m, cpu, VF2_OK};
    uint32_t *const r = cpu->registers;

    switch (cpu->ip) {
    case 0x1442cu:
        r[10] = FR_G(&x, 7);
        r[11] = FR_G(&x, 8);
        fr_n(&x, 2u);
        return action_enter(&x, 0x14640u, 0x14438u);
    case 0x14438u:
        FR_G(&x, 7) = r[11];
        FR_G(&x, 8) = r[10];
        fr_n(&x, 2u);
        return action_enter(&x, 0x14640u, 0x14444u);
    case 0x14640u:
        return exchange_fighter_update(&x);
    case 0x14444u:
        break;
    default:
        return VF2_ERROR_UNSUPPORTED;
    }

    const uint32_t first = r[10], second = r[11];
    const uint32_t type0 = fr_ldob(&x, first + 0x19bu);
    const uint32_t type1 = fr_ldob(&x, second + 0x19bu);
    const uint32_t kind0 = fr_ldob(&x, first + 0x197u);
    const uint32_t kind1 = fr_ldob(&x, second + 0x197u);
    const int locked = type0 == 16u || type1 == 16u;
    const uint32_t receiver = kind0 == 24u ? second : first;
    const uint32_t defending_kind = fr_ldob(&x, receiver + 0x19fu);
    const int restricted = (kind0 == 24u || kind1 == 24u) &&
                           (defending_kind == 25u || defending_kind == 22u);

    /* Synchronized throws and paired motions have a separate continuation. */
    if (x.status != VF2_OK || (!locked && !restricted &&
        (kind0 == 25u || kind0 == 27u || kind0 == 16u ||
         kind1 == 25u || kind1 == 27u || kind1 == 16u)))
        return VF2_ERROR_UNSUPPORTED;

    fr_cmpo(&x, 16u, type0);
    fr_n(&x, 4u);
    if (type0 != 16u) {
        fr_cmpo(&x, 16u, type1);
        fr_n(&x, 2u);
    }
    if (!locked) {
        fr_cmpo(&x, 24u, kind0);
        fr_n(&x, 3u);
        if (kind0 != 24u) {
            fr_cmpo(&x, 24u, kind1);
            fr_n(&x, 1u);
            if (kind1 == 24u) fr_n(&x, 2u);
        }
        if (kind0 == 24u || kind1 == 24u) {
            fr_cmpo(&x, 25u, defending_kind);
            fr_n(&x, 2u);
            if (defending_kind != 25u) {
                fr_cmpo(&x, 22u, defending_kind);
                fr_n(&x, 1u);
            }
            if (restricted) {
                fr_st(&x, receiver + 0x194u, 1u << 24u);
                fr_st(&x, receiver + 0x1a4u, fr_ld(&x, receiver + 0x1a4u) & ~1u);
                fr_n(&x, 6u);
            } else {
                fr_n(&x, 2u);
            }
        }
        if (!restricted) {
            /* The four paired-action selectors are distinct comparisons.
             * For ordinary actions only the last condition survives. */
            fr_cmpo(&x, 16u, kind1);
            fr_n(&x, 6u);
        }
    }
    FR_G(&x, 7) = first;
    FR_G(&x, 8) = second;
    fr_st(&x, first + 0x198u, 0u);
    fr_st(&x, second + 0x198u, 0u);
    fr_n(&x, 5u);
    return action_return(&x);
}
