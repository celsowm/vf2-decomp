/* 0x1bac8: a fighter's per-frame command step (g7 = the fighter).
 *
 * The input task (0x1b9dc) stores each frame's input byte at +0x1200 and
 * calls this once per fighter. It keeps a 64-entry ring of input records
 * at +0x1280 (4 bytes each: the held bits, the bits pressed this frame,
 * the bits released this frame, and a direction byte that keeps the last
 * vertical and horizontal direction), with the write index at +0x1202 and
 * read cursors at +0x1203..+0x1206, and turns the input into the move
 * request word at +0x194: guard, crouch and dash requests, the
 * get-up attacks (0x0dxx0000), throws and so on.
 *
 * The command pattern matcher that the bal targets 0x1c6cc, 0x1c6ec,
 * 0x1c70c and 0x1c758 run (a byte-code walk over the fighter's command
 * table) is incomplete: unsupported paths stop the run, and
 * fr_key_task_run rolls the frame back so the interpreter can take it. */
#include "fight_frame_internal.h"

#define CM_FLAGS 0x1208u
#define CM_INPUT 0x1200u
#define CM_HEAD 0x1202u
#define CM_READ 0x1203u
#define CM_RING 0x1280u
#define CM_REQUEST 0x194u
#define CM_SUB_RET_RING 0x1bd1cu
#define CM_SUB_RET_REPLAY 0x1c274u
#define CM_SUB_RET_CHECK 0x1bfacu
#define CM_SUB_RET_MAIN 0x1c114u

/* The routine's local registers, shared with its bal subroutines. */
typedef struct cm_regs {
    uint32_t r4, r5, r6, r7, r8, r9, r10, r11;
} cm_regs;

static uint32_t cm_g7(fr_ctx *x, uint32_t offset)
{
    return FR_G(x, 7) + offset;
}

static uint32_t cm_ring(fr_ctx *x, uint32_t index, uint32_t field)
{
    return FR_G(x, 7) + CM_RING + index * 4u + field;
}

/* Matcher entry points that are not yet translated. */
static void cm_matcher(fr_ctx *x)
{
    fr_unsupported(x);
}

/* Bounded command-table operations used by the stage-two release and
 * punch patterns. Alternatives are kept on the original scratch stack.
 * These are command data operations, not emulated i960 instructions. */
typedef struct cm_pattern {
    uint32_t r8, r9, r10, cursor;
    uint32_t base_sp;
} cm_pattern;

static uint32_t cm_pattern_operand(fr_ctx *x, uint32_t pointer, uint32_t size)
{
    uint32_t value = 0u;
    uint32_t index = 0u;
    for (index = 0u; index < size; ++index) {
        value |= fr_ldob(x, pointer + index) << (8u * index);
    }
    return value;
}

static void cm_pattern_save(fr_ctx *x, const cm_pattern *p, uint32_t sp)
{
    fr_st(x, sp, p->r8);
    fr_st(x, sp + 4u, p->r9);
    fr_st(x, sp + 8u, p->r10);
    fr_st(x, sp + 12u, p->cursor);
}

/* 0x1d0c8: move to the preceding input sample, unless the budget or
 * history cursor refuses it. Return 0 to unwind the current alternative. */
static int cm_pattern_history(fr_ctx *x, cm_pattern *p)
{
    const uint32_t limit = FR_G(x, 5);
    uint32_t stop = 0u;
    uint32_t pivot = 0u;
    uint32_t release = 0u;
    int32_t wrapped = 0;

    FR_G(x, 5) = limit - 1u;
    fr_cmpi(x, 0u, limit);
    fr_n(x, 2u);
    if ((int32_t)limit <= 0) return 0;
    stop = fr_ldob(x, FR_G(x, 13) + 0x40u);
    fr_cmpo(x, p->cursor, stop);
    fr_n(x, 2u);
    if (p->cursor == stop) return 0;

    p->cursor = (p->cursor - 1u) & 63u;
    p->r8 = fr_ldob(x, cm_ring(x, p->cursor, 0u)) & 0xf0u;
    release = fr_ldob(x, cm_ring(x, p->cursor, 2u));
    pivot = fr_ldob(x, cm_g7(x, 0x1242u));
    fr_n(x, 9u);
    fr_cmpo(x, pivot, p->cursor);
    fr_n(x, 1u);
    if (pivot <= p->cursor) { ++wrapped; fr_n(x, 1u); }
    fr_cmpo(x, pivot, stop);
    fr_n(x, 1u);
    if (pivot >= stop) { ++wrapped; fr_n(x, 1u); }
    fr_cmpo(x, stop, p->cursor);
    fr_n(x, 1u);
    if (stop <= p->cursor) { --wrapped; fr_n(x, 1u); }
    fr_cmpi(x, 1u, (uint32_t)wrapped);
    fr_n(x, 1u);
    if (wrapped >= 1) {
        p->r9 = release & 0xf0u;
        fr_n(x, 3u);
        return 1;
    }
    p->r9 = release & fr_ldob(x, FR_G(x, 13) + 0x42u);
    stop = release & fr_ldob(x, FR_G(x, 13) + 0x43u);
    fr_cmpo(x, p->r9, stop);
    fr_n(x, 5u);
    if (p->r9 != stop) return 0;
    fr_n(x, 1u);
    return 1;
}

/* Retry an earlier input sample while preserving the allowed hold mask. */
static int cm_pattern_retry_1d080(fr_ctx *x, cm_pattern *p)
{
    const uint32_t mask = FR_G(x, 2);

    fr_cmpo(x, 0u, mask);
    fr_n(x, 1u);
    if (mask == 0u) {
        fr_cmpo(x, p->r10, p->r8);
        fr_n(x, 1u);
        return p->r10 == p->r8 && cm_pattern_history(x, p);
    }
    fr_cmpo(x, mask, p->r10);
    fr_n(x, 1u);
    if (mask == p->r10) {
        const uint32_t count = FR_G(x, 3);
        FR_G(x, 3) = count - 1u;
        fr_cmpi(x, 0u, count);
        fr_n(x, 2u);
        if ((int32_t)count <= 0) return 0;
        fr_cmpo(x, p->r8, p->r8 & mask);
        fr_n(x, 2u);
        if ((p->r8 & mask) != p->r8) return 0;
        FR_G(x, 2) = p->r8;
        p->r10 = p->r8;
        fr_n(x, 3u);
        return cm_pattern_history(x, p);
    }
    fr_cmpo(x, p->r10, p->r8);
    fr_n(x, 1u);
    if (p->r10 != p->r8) {
        fr_cmpo(x, 0u, p->r8);
        fr_n(x, 1u);
        if (p->r8 != 0u) {
            fr_cmpo(x, p->r8, p->r8 & mask);
            fr_n(x, 2u);
            if ((p->r8 & mask) != p->r8) return 0;
            FR_G(x, 2) = p->r8;
            FR_G(x, 3) -= 1u;
            fr_n(x, 2u);
        }
        p->r10 = p->r8;
        fr_n(x, 2u);
    }
    return cm_pattern_history(x, p);
}

static void cm_accept_predicate(fr_ctx *x, cm_pattern *p, uint32_t bits, uint32_t bytes)
{
    p->r10 = bits;
    FR_G(x, 4) += bytes;
    FR_G(x, 2) = 0u;
    FR_G(x, 3) = 0u;
    fr_n(x, 5u);
}

static int cm_pattern_pop(fr_ctx *x, cm_pattern *p)
{
    const uint32_t sp = x->cpu->registers[1];
    uint32_t back = 0u;
    uint32_t kind = 0u;

    fr_cmpo(x, sp, p->base_sp);
    fr_n(x, 2u);
    if (sp <= p->base_sp) {
        back = sp - 20u;
        FR_G(x, 4) = fr_ld(x, back + 16u);
        x->cpu->registers[1] = back;
        fr_n(x, 5u);
        return 0;
    }
    back = sp - 32u;
    kind = fr_ldos(x, back + 30u);
    fr_cmpo(x, 0u, kind);
    fr_n(x, 3u);
    if (kind == 0u) {
        p->r8 = fr_ld(x, back);
        p->r9 = fr_ld(x, back + 4u);
        p->r10 = fr_ld(x, back + 8u);
        p->cursor = fr_ld(x, back + 12u);
        FR_G(x, 2) = fr_ld(x, back + 16u);
        FR_G(x, 3) = fr_ld(x, back + 20u);
        FR_G(x, 5) = fr_ld(x, back + 28u);
        fr_n(x, 3u);
    }
    FR_G(x, 4) = fr_ld(x, back + 24u);
    x->cpu->registers[1] = back;
    fr_n(x, 3u);
    return 1;
}

/* A match may consume all three cursors, or only the two history
 * cursors; a miss returns through the caller's BAL link. */
typedef enum cm_pattern_result {
    CM_PATTERN_MISS,
    CM_PATTERN_REQUEST,
    CM_PATTERN_FOLLOW_UP
} cm_pattern_result;

typedef enum cm_pattern_entry {
    CM_PATTERN_PRESS,
    CM_PATTERN_CHAIN,
    CM_PATTERN_RELEASE,
    CM_PATTERN_DOUBLE_TAP,
    CM_PATTERN_RESUME
} cm_pattern_entry;

static cm_pattern_result cm_walk_pattern(fr_ctx *x, const cm_regs *r,
                                         cm_pattern_entry entry)
{
    const uint32_t task = FR_G(x, 13);
    const uint32_t initial_sp = x->cpu->registers[1];
    const uint32_t phase = fr_ldob(x, 0x00500030u);
    const uint32_t pattern_input = FR_G(x, 0) & 0xffu;
    uint32_t i = 0u;
    cm_pattern p;

    if (task != 0x00510880u ||
        (entry == CM_PATTERN_DOUBLE_TAP &&
         (FR_G(x, 0) != 0xffu || FR_G(x, 7) != 0x512980u || FR_G(x, 4) != 0x36004u)) ||
        (entry == CM_PATTERN_RELEASE && (FR_G(x, 0) != 0u ||
            !((FR_G(x, 7) == 0x00512980u && FR_G(x, 4) == 0x36004u) ||
              (FR_G(x, 7) == 0x00510980u && FR_G(x, 4) == 0x346b8u)))) ||
        (entry == CM_PATTERN_PRESS && !((FR_G(x, 7) == 0x00510980u &&
                        (((pattern_input == 1u || pattern_input == 2u) && FR_G(x, 4) == 0x346b8u) ||
                         (pattern_input == 1u && FR_G(x, 4) == 0x349d7u))) ||
                       (FR_G(x, 7) == 0x00512980u &&
                        (((pattern_input == 1u || pattern_input == 2u || pattern_input == 4u || pattern_input == 6u) && FR_G(x, 4) == 0x36004u) ||
                         (pattern_input == 1u && (FR_G(x, 4) == 0x36220u || FR_G(x, 4) == 0x3624eu || FR_G(x, 4) == 0x364a9u)) ||
                         (pattern_input == 2u && (FR_G(x, 4) == 0x3615au || FR_G(x, 4) == 0x362b0u || FR_G(x, 4) == 0x363e6u || FR_G(x, 4) == 0x364a9u || FR_G(x, 4) == 0x364e1u)))))) ||
        (entry == CM_PATTERN_CHAIN &&
         (FR_G(x, 7) != 0x00512980u || FR_G(x, 4) != 0x36004u ||
          FR_G(x, 0) != 0x101u || fr_ld(x, cm_g7(x, 0x121cu)) != 0u)) ||
        fr_ldob(x, 0x00500054u) != 2u || (phase != 9u && phase != 13u && phase != 14u) ||
        initial_sp < VF2_WORK_RAM_BASE ||
        initial_sp > VF2_WORK_RAM_BASE + VF2_WORK_RAM_SIZE - 0x180u ||
        (entry == CM_PATTERN_PRESS &&
         ((FR_G(x, 0) > 0xffu && (FR_G(x, 0) & ~0xffu) != 0x500u) ||
          fr_ld(x, cm_g7(x, 0x121cu)) != 0u))) {
        fr_unsupported(x);
        return CM_PATTERN_MISS;
    }

    if (entry == CM_PATTERN_DOUBLE_TAP) {
        FR_G(x, 14) = 0x1c0ecu;
        const uint32_t history = fr_ldob(x, cm_g7(x, 0x1206u));
        fr_stob(x, task + 0x40u, history);
        fr_stob(x, task + 0x42u, 0xf0u);
        fr_stob(x, task + 0x43u, 0xf3u);
        fr_n(x, 7u);
    } else if (entry == CM_PATTERN_RESUME) {
        FR_G(x, 14) = 0x1c154u;
        fr_st(x, cm_g7(x, 0x1218u), 0u);
        fr_stob(x, task + 0x40u, fr_ldob(x, cm_g7(x, 0x1204u)));
        fr_n(x, 5u);
    } else {
        const int release = entry == CM_PATTERN_RELEASE;
        FR_G(x, 14) = release ? 0x1c3c8u : entry == CM_PATTERN_CHAIN ? 0x1c458u :
            (FR_G(x, 0) == 4u ? 0x1bf34u : 0x1c3a0u);
        fr_stob(x, task + 0x42u, 0xf4u);
        fr_stob(x, task + 0x43u, 0xffu);
        if (!release) fr_st(x, cm_g7(x, 0x1218u), 0u);
        fr_stob(x, task + 0x40u, fr_ldob(x, cm_g7(x, release ? 0x1205u : 0x1204u)));
        fr_n(x, release ? 8u : entry == CM_PATTERN_CHAIN ? 10u : 11u);
    }

    p.r8 = r->r8;
    p.r9 = r->r9;
    p.r10 = r->r10;
    p.cursor = r->r11; /* Original value saved before switching cursors. */
    p.base_sp = initial_sp + 20u;
    cm_pattern_save(x, &p, initial_sp);
    fr_st(x, initial_sp + 16u, FR_G(x, 4));
    x->cpu->registers[1] = p.base_sp;
    fr_st(x, task + 0x1214u, p.base_sp);
    p.cursor = (fr_ldob(x, cm_g7(x, CM_READ)) - 1u) & 63u;
    p.r8 &= 0xf0u;
    p.r9 &= 0xf0u;
    FR_G(x, 5) = (p.cursor - fr_ldob(x, cm_g7(x, 0x1242u))) & 63u;
    p.r10 = 0u;
    fr_n(x, 20u);
    if (fr_bit(x, 6u, fr_ldob(x, fr_ld(x, 0x0050016cu) + 0x3351u))) {
        p.r10 = p.r8;
        fr_n(x, 1u);
    }
    FR_G(x, 2) = 0u;
    FR_G(x, 3) = 0u;
    fr_n(x, 2u);

    for (i = 0u; i < 128u && x->status == VF2_OK; ++i) {
        const uint32_t pointer = FR_G(x, 4);
        const uint32_t op = fr_ldob(x, pointer);
        const uint32_t target = fr_ld(x, 0x1d250u + op * 4u);
        int reject = 0;
        fr_n(x, 3u);
        switch (target) {
        case 0x1c9ecu: {
            const uint32_t condition = cm_pattern_operand(x, pointer + 1u, 2u);
            fr_cmpo(x, condition, FR_G(x, 0));
            fr_n(x, 5u);
            reject = condition != FR_G(x, 0);
            if (!reject) { FR_G(x, 4) = pointer + 3u; fr_n(x, 2u); }
            break;
        }
        case 0x1ca08u: {
            const uint32_t condition = cm_pattern_operand(x, pointer + 1u, 2u);
            fr_cmpo(x, condition, FR_G(x, 0));
            fr_n(x, 5u);
            if (condition == FR_G(x, 0)) {
                FR_G(x, 4) = cm_pattern_operand(x, pointer + 3u, 4u);
                fr_n(x, 12u);
            } else {
                FR_G(x, 4) = pointer + 7u;
                fr_n(x, 2u);
            }
            break;
        }
        case 0x1ce38u:
        case 0x1ca54u: {
            const uint32_t sp = x->cpu->registers[1];
            if (sp - p.base_sp >= 320u) {
                fr_unsupported(x);
                return CM_PATTERN_MISS;
            }
            x->cpu->registers[1] = sp + 32u;
            if (target == 0x1ca54u) {
                cm_pattern_save(x, &p, sp);
                fr_st(x, sp + 16u, FR_G(x, 2));
                fr_st(x, sp + 20u, FR_G(x, 3));
                fr_st(x, sp + 28u, FR_G(x, 5));
            } else {
                fr_stos(x, sp + 30u, 1u);
            }
            fr_st(x, sp + 24u, cm_pattern_operand(x, pointer + 1u, 4u));
            FR_G(x, 4) = pointer + 5u;
            fr_n(x, target == 0x1ca54u ? 18u : 17u);
            break;
        }
        case 0x1c974u:
        case 0x1c988u:
        case 0x1c9c4u: {
            const uint32_t bit = fr_ldob(x, pointer + 1u) & 31u;
            const uint32_t field = target == 0x1c974u ? 0x5b8u : 0u;
            reject = fr_bit(x, bit, fr_ld(x, cm_g7(x, field))) == (target == 0x1c9c4u);
            fr_n(x, 3u);
            if (!reject) { FR_G(x, 4) = pointer + 2u; fr_n(x, 2u); }
            break;
        }
        case 0x1c8dcu:
            FR_G(x, 5) = fr_ldob(x, pointer + 1u);
            FR_G(x, 4) = pointer + 2u;
            fr_n(x, 3u);
            break;
        case 0x1c7f0u: {
            fr_cmpo(x, 0u, p.r9);
            fr_n(x, 1u);
            if (p.r9 == 0u) {
                reject = !cm_pattern_history(x, &p);
            } else {
                uint32_t bits = fr_ldob(x, pointer + 1u);
                const uint32_t mode = fr_ldob(x, pointer + 2u);
                fr_n(x, 4u);
                if ((mode & 1u) != 0u) { bits |= 1u << (r->r6 & 31u); fr_n(x, 1u); }
                if ((mode & 2u) != 0u) { bits |= 1u << (r->r7 & 31u); fr_n(x, 1u); }
                fr_cmpo(x, bits, p.r9);
                fr_n(x, 1u);
                reject = bits != p.r9;
                if (!reject) {
                    fr_cmpo(x, bits, p.r8);
                    fr_n(x, 1u);
                    reject = bits != p.r8;
                }
                if (!reject) cm_accept_predicate(x, &p, bits, 3u);
            }
            break;
        }
        case 0x1c84cu: {
            uint32_t bits = fr_ldob(x, pointer + 1u);
            const uint32_t mode = fr_ldob(x, pointer + 2u);

            fr_n(x, 5u);
            if (fr_bit(x, 0u, mode)) { bits |= 1u << (r->r6 & 31u); fr_n(x, 1u); }
            if (fr_bit(x, 1u, mode)) { bits |= 1u << (r->r7 & 31u); fr_n(x, 1u); }
            fr_cmpo(x, bits, p.r8);
            if (p.r8 == bits) {
                cm_accept_predicate(x, &p, bits, 3u);
            } else {
                fr_cmpo(x, p.r10, p.r8);
                fr_n(x, 1u);
                if (p.r10 != p.r8) {
                    fr_n(x, 1u);
                    reject = !cm_pattern_retry_1d080(x, &p);
                } else {
                    reject = !cm_pattern_history(x, &p);
                }
            }
            break;
        }
        case 0x1c87cu:
        case 0x1cf44u: {
            const uint32_t operand = fr_ldob(x, pointer + 1u);
            const uint32_t bit = operand == 8u ? r->r6 : operand == 9u ? r->r7 : operand;
            fr_n(x, operand == 8u ? 4u : operand == 9u ? 6u : 7u);
            const int inverted = target == 0x1cf44u;
            if (fr_bit(x, bit & 31u, p.r8) != inverted) {
                cm_accept_predicate(x, &p, p.r8, inverted ? 3u : 2u);
            } else {
                fr_cmpo(x, p.r10, p.r8);
                fr_n(x, 1u);
                if (p.r10 != p.r8) {
                    fr_n(x, 1u);
                    reject = !cm_pattern_retry_1d080(x, &p);
                } else {
                    reject = !cm_pattern_history(x, &p);
                }
            }
            break;
        }
        case 0x1cab8u:
            /* End of this table: discard all alternatives and restore
             * the original matcher cursor without a condition test. */
            FR_G(x, 4) = fr_ld(x, initial_sp + 16u);
            x->cpu->registers[1] = initial_sp;
            fr_n(x, 7u);
            return CM_PATTERN_MISS;
        case 0x1cac4u:
            /* Jump to a shared command sequence without a new alternative. */
            FR_G(x, 4) = cm_pattern_operand(x, pointer + 1u, 4u);
            fr_n(x, 12u);
            break;
        case 0x1caf4u: {
            /* Delay the rest of this pattern until the scripted frame. */
            const uint32_t slot = cm_pattern_operand(x, pointer + 1u, 2u);
            const uint32_t delay = fr_ldos(x, cm_g7(x, slot)) + fr_ldib(x, pointer + 3u);
            const uint32_t next_frame = fr_ldos(x, cm_g7(x, 0x1aau)) + 1u;

            FR_G(x, 4) = pointer + 4u;
            fr_cmpo(x, next_frame, delay);
            fr_n(x, 11u);
            if (next_frame < delay) {
                fr_stos(x, cm_g7(x, 0x120eu), delay);
                fr_st(x, cm_g7(x, 0x1218u), FR_G(x, 4));
                fr_n(x, 3u);
                return CM_PATTERN_REQUEST;
            }
            break;
        }
        case 0x1cd14u: {
            /* Resume a deferred pattern only in its authored frame window. */
            const uint32_t slot = cm_pattern_operand(x, pointer + 1u, 2u);
            const uint32_t limit = fr_ldos(x, cm_g7(x, slot)) + fr_ldib(x, pointer + 3u);
            const uint32_t frame = fr_ldos(x, cm_g7(x, 0x1aau)) + 1u;

            FR_G(x, 4) = pointer + 4u;
            fr_cmpo(x, frame, limit);
            reject = frame > limit;
            fr_n(x, reject ? 11u : 12u);
            break;
        }
        case 0x1cd84u: {
            /* Pick the live or saved history cursor for subsequent matching. */
            const uint32_t variant = fr_ldob(x, pointer + 1u);
            fr_cmpo(x, 0u, variant);
            fr_stob(x, task + 0x40u, fr_ldob(x, cm_g7(x, variant ? 0x1205u : 0x1204u)));
            FR_G(x, 4) = pointer + 2u;
            fr_n(x, variant ? 7u : 6u);
            break;
        }
        case 0x1ce7cu: {
            const uint32_t d = fr_ldob(x, cm_ring(x, p.cursor, 1u));
            uint32_t alternative = 1u;

            fr_n(x, 2u);
            if (!fr_bit(x, r->r6, d)) {
                fr_n(x, 1u);
                alternative = fr_bit(x, r->r7, d) ? 5u : 9u;
            }
            FR_G(x, 4) = cm_pattern_operand(x, pointer + alternative, 4u);
            fr_n(x, 12u);
            break;
        }
        case 0x1ccc4u: {
            const uint32_t value = fr_ld(x, cm_g7(x, 0x5f4u));
            fr_cmpr(x, value, cm_pattern_operand(x, pointer + 1u, 4u));
            fr_n(x, 13u);
            reject = x->cpu->compare_result == VF2_I960_COMPARE_GREATER;
            if (!reject) {
                FR_G(x, 4) = pointer + 5u;
                fr_n(x, 2u);
            }
            break;
        }
        case 0x1c918u:
            fr_st(x, cm_g7(x, 0x1218u), cm_pattern_operand(x, pointer + 1u, 4u));
            FR_G(x, 4) = pointer + 5u;
            fr_n(x, 10u);
            break;
        case 0x1c8e8u:
            fr_st(x, cm_g7(x, CM_REQUEST), cm_pattern_operand(x, pointer + 1u, 4u));
            fr_stos(x, cm_g7(x, 0x120eu), 0u);
            fr_n(x, 11u);
            return CM_PATTERN_REQUEST;
        case 0x1c950u:
            /* Queue the action while preserving the follow-up timer and
             * primary cursor; only the two history cursors consume it. */
            fr_st(x, cm_g7(x, CM_REQUEST), cm_pattern_operand(x, pointer + 1u, 4u));
            fr_n(x, 9u);
            return CM_PATTERN_FOLLOW_UP;
        default:
            fr_unsupported(x);
            return CM_PATTERN_MISS;
        }
        if (reject && !cm_pattern_pop(x, &p)) return CM_PATTERN_MISS;
    }
    fr_unsupported(x);
    return CM_PATTERN_MISS;
}

/* bal 0x1c5fc (g0 = 0 for the newest record, 1 while replaying): track a
 * direction held over consecutive frames in +0x123c/+0x123e/+0x1240. */
static void cm_hold_1c5fc(fr_ctx *x, cm_regs *r)
{
    const uint32_t slot = FR_G(x, 0);
    uint32_t count = 0u;
    uint32_t held = 0u;

    r->r4 = 7u;
    r->r5 = r->r9 & 7u;
    count = fr_ldob(x, cm_g7(x, 0x123cu) + slot);
    fr_n(x, 4u);
    fr_cmpo(x, 0u, count);
    if (count == 0u) {
        fr_n(x, 1u);
        fr_cmpo(x, 0u, r->r5);
        if (r->r5 != 0u) {
            fr_n(x, 1u);
            fr_cmpo(x, 7u, r->r5);
            if (r->r5 != 7u) {
                fr_stob(x, cm_g7(x, 0x123cu) + slot, 1u);
                fr_stob(x, cm_g7(x, 0x123eu) + slot, r->r5);
                r->r9 &= ~7u;
                fr_n(x, 4u);
            }
        }
        count = fr_ldob(x, cm_g7(x, CM_READ));
        fr_stob(x, cm_g7(x, 0x1240u) + slot, count);
        fr_stob(x, cm_g7(x, 0x1242u), count);
        fr_n(x, 5u);
        return;
    }
    held = fr_ldob(x, cm_g7(x, 0x123eu) + slot);
    fr_n(x, 2u);
    if (!fr_bit(x, 0u, FR_G(x, 6))) {
        fr_n(x, 1u);
        fr_cmpo(x, 4u, held);
        if (held == 4u) {
            fr_n(x, 1u);
            if (!fr_bit(x, 2u, r->r8)) {
                fr_n(x, 1u);
                fr_cmpo(x, 1u, r->r5);
                if (r->r5 == 1u) {
                    const uint32_t read = fr_ldob(x, cm_g7(x, CM_READ));

                    fr_stob(x, cm_g7(x, 0x1240u) + slot, read);
                    fr_stob(x, cm_g7(x, 0x1242u), read);
                    fr_n(x, 4u);
                    goto release;
                }
            }
        }
    }
    fr_n(x, 1u);
    fr_cmpo(x, 6u, held);
    if (held == 6u) {
        fr_n(x, 2u);
        fr_cmpo(x, 2u, r->r8 & 7u);
        if ((r->r8 & 7u) == 2u) {
            r->r9 |= UINT32_C(1) << 8u;
            fr_n(x, 1u);
        }
    }
    r->r5 |= held;
    fr_n(x, 2u);
    fr_cmpo(x, 7u, r->r5);
    if (r->r5 == 7u) {
        goto release;
    }
    count -= 1u;
    fr_n(x, 2u);
    fr_cmpo(x, 0u, count);
    if (count == 0u) {
        goto release;
    }
    fr_stob(x, cm_g7(x, 0x123cu) + slot, count);
    fr_stob(x, cm_g7(x, 0x123eu) + slot, r->r5);
    r->r9 &= ~7u;
    fr_n(x, 5u);
    return;
release:
    fr_stob(x, cm_g7(x, 0x123cu) + slot, 0u);
    r->r9 |= r->r5;
    fr_n(x, 4u);
}

/* The read cursor +0x1203 follows the head, at most 0x50a0bb records
 * behind; `from` is the cursor the distance is taken from. */
static void cm_catch_up(fr_ctx *x, uint32_t from)
{
    uint32_t head = fr_ldob(x, cm_g7(x, CM_HEAD));
    uint32_t lag = head - fr_ldob(x, from);
    uint32_t limit = 0u;

    fr_n(x, 4u);
    fr_cmpi(x, 0u, lag);
    if ((int32_t)lag < 0) {
        lag += 64u;
        fr_n(x, 2u);
    }
    limit = fr_ldob(x, UINT32_C(0x0050a0bb));
    fr_n(x, 2u);
    fr_cmpi(x, lag, limit);
    if ((int32_t)lag > (int32_t)limit) {
        lag = limit;
        fr_n(x, 1u);
    }
    fr_stob(x, cm_g7(x, CM_READ), (head - lag) & 63u);
    fr_n(x, 4u);
}

/* Shared request tail: store `request` at +0x194. */
static void cm_request(fr_ctx *x, uint32_t request)
{
    fr_st(x, cm_g7(x, CM_REQUEST), request);
}

typedef enum cm_exit {
    CM_EXIT_RET,      /* 0x1c5f8 */
    CM_EXIT_SYNC,     /* 0x1c5b8: read cursor = head, then the cursors */
    CM_EXIT_CURSORS,  /* 0x1c5c8: +0x1204..+0x1206 = read cursor */
    CM_EXIT_TWO,      /* 0x1c5d8: +0x1205/+0x1206 = read cursor */
    CM_EXIT_MAIN,     /* 0x1c114 */
    CM_EXIT_REPEAT    /* 0x1c184 */
} cm_exit;

/* bal 0x1bfb8 (or the fallthrough at 0x1bfb0): a direction tapped twice
 * starts a dash. Returns where control goes when it does not bx (g14). */
static cm_exit cm_dash_1bfb8(fr_ctx *x, cm_regs *r, int *returned)
{
    uint32_t head = 0u;
    uint32_t count = 0u;

    *returned = 1;
    fr_n(x, 2u);
    if (fr_bit(x, 25u, fr_ld(x, cm_g7(x, 0x1a4u)))) {
        goto bx;
    }
    fr_n(x, 2u);
    if (fr_bit(x, 26u, fr_ld(x, cm_g7(x, 0x1a4u)))) {
        goto bx;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 0u, FR_G(x, 6))) {
        goto bx;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 2u, r->r8)) {
        fr_n(x, 2u);
        fr_cmpo(x, 0u, r->r8 & 3u);
        if ((r->r8 & 3u) == 0u) {
            fr_st(x, cm_g7(x, CM_FLAGS), fr_ld(x, cm_g7(x, CM_FLAGS)) & ~1u);
            fr_n(x, 3u);
        }
        fr_n(x, 2u);
        if (fr_bit(x, 0u, fr_ld(x, cm_g7(x, CM_FLAGS)))) {
            goto bx;
        }
        r->r4 = fr_ldob(x, cm_g7(x, CM_HEAD));
        r->r5 = (r->r4 - 1u) & 63u;
        fr_n(x, 6u);
        if (fr_bit(x, 2u, fr_ldob(x, cm_ring(x, r->r5, 2u)))) {
            fr_stob(x, cm_g7(x, CM_READ), r->r4);
            fr_n(x, 1u);
        }
        fr_n(x, 1u);
        if (fr_bit(x, 12u, r->r10)) {
            *returned = 0;
            return CM_EXIT_RET;
        }
        fr_n(x, 1u);
        if (fr_bit(x, 4u, r->r8)) {
            cm_request(x, UINT32_C(11) << 24u);
        } else {
            cm_request(x, UINT32_C(5) << 25u);
        }
        fr_n(x, 3u);
        *returned = 0;
        return CM_EXIT_REPEAT;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 12u, r->r10)) {
        goto bx;
    }
    head = fr_ldob(x, cm_g7(x, CM_HEAD));
    r->r5 = (head - 1u) & 63u;
    fr_n(x, 6u);
    fr_cmpo(x, r->r5, fr_ldob(x, cm_g7(x, 0x1206u)));
    if (r->r5 == fr_ldob(x, cm_g7(x, 0x1206u))) {
        goto bx;
    }
    r->r5 = (r->r5 - 1u) & 63u;
    fr_n(x, 4u);
    if (!fr_bit(x, 2u, fr_ldob(x, cm_ring(x, r->r5, 0u)))) {
        goto bx;
    }
    r->r4 = 9u;
    fr_n(x, 3u);
    for (;;) {
        const uint32_t held = fr_ldob(x, cm_ring(x, r->r5, 0u)) & 7u;
        uint32_t shown = 0u;

        fr_n(x, 3u);
        fr_cmpo(x, 4u, held);
        if (held != 4u) {
            goto bx;
        }
        fr_n(x, 2u);
        if (fr_bit(x, 2u, fr_ldob(x, cm_ring(x, r->r5, 2u)))) {
            /* Match the second tap against the newest sample, then restore
             * the primary cursor without consuming the whole input ring. */
            uint32_t *const sp = &x->cpu->registers[1];
            const uint32_t top = *sp;
            const uint32_t newest = fr_ldob(x, cm_g7(x, CM_HEAD));

            r->r11 = fr_ldob(x, cm_g7(x, CM_READ));
            fr_stob(x, cm_g7(x, CM_READ), newest);
            FR_G(x, 0) = 0xffu;
            *sp += 4u;
            fr_st(x, top, FR_G(x, 14));
            fr_n(x, 7u);
            if (cm_walk_pattern(x, r, CM_PATTERN_DOUBLE_TAP) != CM_PATTERN_MISS)
                fr_unsupported(x);
            FR_G(x, 14) = fr_ld(x, top);
            *sp = top;
            fr_stob(x, cm_g7(x, CM_READ), r->r11);
            fr_stob(x, cm_g7(x, 0x1206u), newest);
            r->r11 = 0u;
            fr_n(x, 6u);
            return CM_EXIT_RET;
        }
        shown = fr_ldob(x, cm_g7(x, 0x1206u));
        fr_n(x, 2u);
        fr_cmpo(x, r->r5, shown);
        if (r->r5 == shown) {
            goto bx;
        }
        r->r5 = (r->r5 - 1u) & 63u;
        count = r->r4;
        r->r4 -= 1u;
        fr_n(x, 4u);
        fr_cmpo(x, 1u, count);
        if (count <= 1u) {
            fr_n(x, 1u);
            goto bx;
        }
    }
bx:
    fr_n(x, 1u);
    return CM_EXIT_RET;
}

/* 0x1bd38..0x1bea0: the get-up and rising requests (0x0dxx0000 + r5)
 * when the fighter lies down (+0x19f == 13). */
static void cm_getup(fr_ctx *x, cm_regs *r)
{
    uint32_t base = 0u;

    r->r5 = 0u;
    fr_n(x, 2u);
    fr_cmpo(x, 0u, r->r9);
    if (r->r9 != 0u) {
        r->r5 = 1u;
        fr_n(x, 1u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 2u, r->r9)) {
        uint32_t index = 0u;

        fr_n(x, 1u);
        if (fr_bit(x, 1u, r->r9)) {
            base = UINT32_C(0x0d0a0000);
            goto store;
        }
        index = r->r8 & 0xf0u;
        fr_n(x, 3u);
        fr_cmpo(x, 0u, index);
        if (index == 0u) {
            base = UINT32_C(0x0d020000);
            goto store;
        }
        {
            const uint32_t table = fr_ldis(x, UINT32_C(0x0001d1dc) + (index >> 4u) * 2u);
            const uint32_t other = fr_ld(x, UINT32_C(0x00500814));
            const uint32_t gap = fr_ldis(x, cm_g7(x, 0x5b4u)) - fr_ldis(x, other + 0x26u);

            fr_n(x, 8u);
            if (fr_bit(x, 15u, table - gap)) {
                base = UINT32_C(0x0d0c0000);
            } else {
                base = UINT32_C(0x0d0b0000);
            }
            goto store;
        }
    }
    fr_n(x, 1u);
    if (fr_bit(x, 1u, r->r9)) {
        fr_n(x, 1u);
        if (!fr_bit(x, 4u, r->r8)) {
            base = UINT32_C(0x0d040000);
            goto store;
        }
        fr_n(x, 1u);
        if (fr_bit(x, r->r7 & 31u, r->r8)) {
            base = UINT32_C(0x0d080000);
            goto store;
        }
        fr_n(x, 1u);
        if (fr_bit(x, r->r6 & 31u, r->r8)) {
            base = UINT32_C(0x0d090000);
            goto store;
        }
        base = UINT32_C(0x0d030000);
        goto store;
    }
    {
        uint32_t pressed = r->r8;

        fr_n(x, 3u);
        fr_cmpo(x, 0u, fr_ldob(x, cm_g7(x, 0x19eu)));
        if (fr_ldob(x, cm_g7(x, 0x19eu)) != 0u) {
            pressed = r->r9;
            fr_n(x, 1u);
        }
        fr_n(x, 1u);
        if (!fr_bit(x, 4u, pressed)) {
            fr_n(x, 1u);
            if (fr_bit(x, 5u, pressed)) {
                base = UINT32_C(0x0d050000);
                goto store;
            }
            fr_n(x, 1u);
            if (fr_bit(x, r->r7 & 31u, pressed)) {
                base = UINT32_C(0x0d060000);
                goto store;
            }
            fr_n(x, 1u);
            if (fr_bit(x, r->r6 & 31u, pressed)) {
                base = UINT32_C(0x0d070000);
                goto store;
            }
        }
        /* 0x1bea0: keep the current move's high half. */
        cm_request(x, (fr_ld(x, cm_g7(x, 0x19cu)) & UINT32_C(0xffff0000)) + r->r5);
        fr_n(x, 6u);
        return;
    }
store:
    cm_request(x, base + r->r5);
    fr_n(x, 4u);
}

/* 0x1c4b8..0x1c5b0: the stance requests from the held bits. Returns the
 * exit taken. */
static cm_exit cm_stance(fr_ctx *x, cm_regs *r)
{
    uint32_t state = 0u;

    fr_n(x, 1u);
    if (fr_bit(x, 0u, FR_G(x, 6))) {
        return CM_EXIT_RET;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 12u, r->r10)) {
        return CM_EXIT_RET;
    }
    fr_n(x, 3u);
    fr_cmpo(x, 0u, r->r8 & 0xf0u);
    if ((r->r8 & 0xf0u) != 0u) {
        fr_n(x, 1u);
        if (fr_bit(x, 26u, r->r10)) {
            cm_request(x, fr_ld(x, UINT32_C(0x0201cb84)));
            fr_n(x, 3u);
            return CM_EXIT_CURSORS;
        }
        fr_n(x, 1u);
        if (fr_bit(x, 25u, r->r10)) {
            cm_request(x, fr_ld(x, UINT32_C(0x0201cb88)));
            fr_n(x, 3u);
            return CM_EXIT_CURSORS;
        }
    }
    fr_n(x, 1u);
    if (fr_bit(x, 4u, r->r8)) {
        fr_n(x, 1u);
        if (fr_bit(x, r->r6 & 31u, r->r8)) {
            state = fr_ldob(x, cm_g7(x, 0x19fu));
            fr_n(x, 2u);
            fr_cmpo(x, 29u, state);
            if (state == 29u) {
                return CM_EXIT_RET;
            }
            cm_request(x, UINT32_C(5) << 24u);
            fr_n(x, 3u);
            return CM_EXIT_RET;
        }
        fr_n(x, 1u);
        if (fr_bit(x, r->r7 & 31u, r->r8)) {
            fr_n(x, 2u);
            if (fr_bit(x, 0u, fr_ld(x, cm_g7(x, 0x5b8u)))) {
                cm_request(x, UINT32_C(1) << 27u);
                fr_n(x, 3u);
                return CM_EXIT_TWO;
            }
            state = fr_ldob(x, cm_g7(x, 0x19fu));
            fr_n(x, 2u);
            fr_cmpo(x, 30u, state);
            if (state == 30u) {
                return CM_EXIT_RET;
            }
            cm_request(x, UINT32_C(3) << 25u);
            fr_n(x, 3u);
            return CM_EXIT_RET;
        }
        state = fr_ldob(x, cm_g7(x, 0x19fu));
        fr_n(x, 2u);
        fr_cmpo(x, 29u, state);
        if (state == 29u) {
            return CM_EXIT_RET;
        }
        fr_n(x, 1u);
        fr_cmpo(x, 30u, state);
        if (state == 30u) {
            return CM_EXIT_RET;
        }
        cm_request(x, UINT32_C(1) << 25u);
        fr_n(x, 3u);
        return CM_EXIT_RET;
    }
    fr_n(x, 1u);
    if (fr_bit(x, r->r6 & 31u, r->r8)) {
        state = fr_ldob(x, cm_g7(x, 0x19fu));
        fr_n(x, 2u);
        fr_cmpo(x, 26u, state);
        if (state == 26u) {
            return CM_EXIT_RET;
        }
        fr_n(x, 1u);
        fr_cmpo(x, 18u, state);
        if (state == 18u) {
            return CM_EXIT_RET;
        }
        cm_request(x, UINT32_C(3) << 24u);
        fr_n(x, 3u);
        return CM_EXIT_RET;
    }
    fr_n(x, 1u);
    if (fr_bit(x, r->r7 & 31u, r->r8)) {
        fr_n(x, 2u);
        if (fr_bit(x, 0u, fr_ld(x, cm_g7(x, 0x5b8u)))) {
            cm_request(x, UINT32_C(7) << 24u);
            fr_n(x, 3u);
            return CM_EXIT_TWO;
        }
        state = fr_ldob(x, cm_g7(x, 0x19fu));
        fr_n(x, 2u);
        fr_cmpo(x, 19u, state);
        if (state == 19u) {
            return CM_EXIT_RET;
        }
        cm_request(x, UINT32_C(1) << 26u);
        fr_n(x, 3u);
        return CM_EXIT_RET;
    }
    state = fr_ldob(x, cm_g7(x, 0x19fu));
    fr_n(x, 2u);
    fr_cmpo(x, 18u, state);
    if (state == 18u) {
        return CM_EXIT_RET;
    }
    fr_n(x, 1u);
    fr_cmpo(x, 19u, state);
    if (state == 19u) {
        return CM_EXIT_RET;
    }
    cm_request(x, UINT32_C(1) << 24u);
    fr_n(x, 3u);
    return CM_EXIT_RET;
}

/* 0x1c2d4..0x1c488 for one replayed record. Returns 1 when the walk goes
 * on to 0x1c488, 0 when it left through `*exit`. */
static int cm_record(fr_ctx *x, cm_regs *r, cm_exit *exit)
{
    uint32_t g0 = 0u;
    uint32_t r4 = 0u;

    g0 = r->r9 & 3u;
    fr_n(x, 7u);
    fr_bit(x, 0u, r->r9);
    fr_bit(x, 1u, r->r9);
    if (fr_bit(x, 25u, fr_ld(x, cm_g7(x, 0x1a4u)))) {
        goto extra;
    }
    fr_n(x, 2u);
    if (fr_bit(x, 26u, fr_ld(x, cm_g7(x, 0x1a4u)))) {
        goto extra;
    }
    fr_n(x, 1u);
    fr_cmpo(x, 0u, g0);
    if (g0 == 0u) {
        goto decide;
    }
extra:
    fr_bit(x, 2u, r->r9);
    g0 = (g0 & ~4u) | (r->r9 & 4u);
    g0 = (g0 & ~0x20u) | (((r->r9 >> 8u) & 1u) << 5u);
    fr_bit(x, 8u, r->r9);
    fr_n(x, 4u);
decide:
    FR_G(x, 0) = g0;
    fr_n(x, 1u);
    if (fr_bit(x, 12u, r->r10)) {
        /* 0x1c3cc: a fighter in a move takes its follow-up input. */
        uint32_t step = 0u;

        (void)fr_ld(x, cm_g7(x, 0x19cu));
        r4 = fr_ldob(x, cm_g7(x, 0x120cu));
        step = fr_ldob(x, cm_g7(x, 0x1b2u));
        fr_n(x, 6u);
        fr_cmpo(x, 2u, step);
        if (step == 2u) {
            fr_n(x, 1u);
            fr_cmpo(x, 0u, g0);
            if (g0 == 0u) {
                goto keep;
            }
            cm_matcher(x);
            *exit = CM_EXIT_RET;
            return 0;
        }
        fr_n(x, 1u);
        if (fr_bit(x, 6u, r4)) {
            goto keep;
        }
        {
            const uint32_t frame = fr_ldos(x, cm_g7(x, 0x1aau)) + 1u;
            const uint32_t end = fr_ldos(x, cm_g7(x, 0x80eu));

            fr_n(x, 4u);
            fr_cmpo(x, frame, end);
            if (!(frame < end)) {
                r4 |= 0x80u;
                fr_n(x, 1u);
            }
        }
        fr_n(x, 1u);
        if (!fr_bit(x, 5u, r->r8)) {
            fr_n(x, 2u);
            if (!fr_bit(x, 18u, fr_ld(x, cm_g7(x, 0x19cu)))) {
                cm_request(x, UINT32_C(0x09040000));
                r4 |= 0x80u;
                fr_n(x, 3u);
            }
        }
        goto follow;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 26u, r->r10)) {
        goto other;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 25u, r->r10)) {
        goto other;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 0u, FR_G(x, 6))) {
        goto other;
    }
    fr_n(x, 2u);
    if (fr_bit(x, 4u, fr_ld(x, cm_g7(x, CM_FLAGS)))) {
        goto other;
    }
    fr_n(x, 3u);
    if (fr_bit(x, 6u, fr_ldob(x, fr_ld(x, UINT32_C(0x0050016c)) + 0x3351u))) {
        fr_n(x, 1u);
        fr_cmpo(x, 0u, g0);
        if (g0 != 0u) {
            fr_n(x, 1u);
            fr_cmpo(x, 7u, g0);
            if (g0 != 7u) {
                goto other;
            }
        }
    }
    fr_n(x, 1u);
    if (!fr_bit(x, 5u, r->r9)) {
        fr_n(x, 1u);
        if (!fr_bit(x, 5u, r->r8)) {
            goto other;
        }
    }
    /* 0x1c34c: a throw request. */
    fr_n(x, 1u);
    if (fr_bit(x, r->r6 & 31u, r->r8)) {
        cm_request(x, UINT32_C(0x09010000));
        fr_n(x, 3u);
    } else {
        fr_n(x, 1u);
        if (fr_bit(x, r->r7 & 31u, r->r8)) {
            cm_request(x, UINT32_C(0x09020000));
            fr_n(x, 3u);
        } else {
            cm_request(x, UINT32_C(9) << 24u);
            fr_n(x, 2u);
        }
    }
    r4 = 0u;
    fr_n(x, 3u);
follow:
    /* 0x1c420 */
    fr_n(x, 2u);
    fr_cmpo(x, 0u, r4 & 7u);
    if ((r4 & 7u) == 0u) {
        r4 |= g0;
        fr_n(x, 1u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 7u, r4)) {
        fr_n(x, 2u);
        fr_cmpo(x, 0u, r4 & 7u);
        if ((r4 & 7u) != 0u) {
            const uint32_t charge = fr_ld(x, cm_g7(x, 0x19cu));
            if (charge & (1u << 18u)) {
                cm_matcher(x);
                *exit = CM_EXIT_RET;
                return 0;
            }
            FR_G(x, 0) = (r4 & 7u) + 0x100u;
            fr_stob(x, cm_g7(x, 0x120cu), r4 | 0x40u);
            fr_n(x, 6u);
            if (cm_walk_pattern(x, r, CM_PATTERN_CHAIN) == CM_PATTERN_MISS)
                fr_n(x, 1u); /* return through 0x1c458 */
            *exit = CM_EXIT_CURSORS;
            return 0;
        }
    }
keep:
    fr_stob(x, cm_g7(x, 0x120cu), r4);
    fr_n(x, 3u);
    fr_cmpo(x, 0u, fr_ld(x, cm_g7(x, CM_REQUEST)));
    if (fr_ld(x, cm_g7(x, CM_REQUEST)) != 0u) {
        *exit = CM_EXIT_CURSORS;
        return 0;
    }
    return 1;
other:
    /* 0x1c388 */
    fr_n(x, 1u);
    fr_cmpo(x, 0u, g0);
    if (g0 != 0u) {
        fr_n(x, 2u);
        if (fr_bit(x, 4u, fr_ld(x, FR_G(x, 7)))) {
            /* Hit-stun uses the same input table with a separate selector. */
            FR_G(x, 0) += 0x500u;
            fr_n(x, 2u);
        }
        const cm_pattern_result result = cm_walk_pattern(x, r, CM_PATTERN_PRESS);
        *exit = result == CM_PATTERN_FOLLOW_UP ? CM_EXIT_TWO :
                result == CM_PATTERN_REQUEST ? CM_EXIT_CURSORS : CM_EXIT_RET;
        return 0;
    }
    fr_n(x, 1u);
    if (fr_bit(x, 0u, FR_G(x, 6))) {
        return 1;
    }
    fr_n(x, 2u);
    if (fr_bit(x, 4u, fr_ld(x, cm_g7(x, CM_FLAGS)))) {
        return 1;
    }
    {
        const uint32_t released = fr_ldob(x, FR_G(x, 13) + 0x41u) | r->r9;

        fr_n(x, 3u);
        fr_cmpo(x, 0u, released);
        if (released == 0u) {
            return 1;
        }
    }
    FR_G(x, 0) = 0u;
    fr_n(x, 1u);
    const cm_pattern_result release_result = cm_walk_pattern(x, r, CM_PATTERN_RELEASE);
    if (release_result != CM_PATTERN_MISS) {
        *exit = release_result == CM_PATTERN_FOLLOW_UP ? CM_EXIT_TWO : CM_EXIT_CURSORS;
        return 0;
    }
    fr_n(x, 1u);  /* back to 0x1c488 */
    return 1;
}

/* 0x1c114 onwards: replay the records the read cursor has not reached. */
static cm_exit cm_replay(fr_ctx *x, cm_regs *r, int repeat)
{
    uint32_t head = 0u;
    uint32_t next = 0u;
    cm_exit exit = CM_EXIT_RET;

    if (repeat) {
        /* 0x1c184, then b 0x1c5f8. */
        cm_catch_up(x, cm_g7(x, CM_READ));
        fr_n(x, 1u);
        return CM_EXIT_RET;
    }
    fr_n(x, 2u);
    fr_cmpo(x, 0u, fr_ld(x, cm_g7(x, 0x1218u)));
    if (fr_ld(x, cm_g7(x, 0x1218u)) != 0u) {
        const uint32_t timer = fr_ldos(x, cm_g7(x, 0x120eu));

        fr_n(x, 2u);
        fr_cmpo(x, 0u, timer);
        if (timer != 0u) {
            fr_n(x, 2u);
            fr_cmpo(x, 0x7fffu, timer);
            if (timer != 0x7fffu) {
                const uint32_t frame = fr_ldos(x, cm_g7(x, 0x1aau)) + 1u;

                fr_n(x, 3u);
                fr_cmpo(x, frame, timer);
                if (frame < timer) {
                    return CM_EXIT_RET;
                }
                fr_stos(x, cm_g7(x, 0x120eu), 0u);
                fr_n(x, 2u);
            }
            const cm_pattern_result result = cm_walk_pattern(x, r, CM_PATTERN_RESUME);
            if (result == CM_PATTERN_MISS)
                fr_n(x, 1u); /* 0x1c154: consume history after the BAL returns. */
            return result == CM_PATTERN_FOLLOW_UP ? CM_EXIT_TWO : CM_EXIT_CURSORS;
        }
    }
    fr_stob(x, cm_g7(x, 0x123du), 0u);
    fr_n(x, 3u);
    if (fr_bit(x, 0u, FR_G(x, 6))) {
        fr_n(x, 2u);
        fr_cmpo(x, 0u, fr_ld(x, cm_g7(x, 0x121cu)));
        if (fr_ld(x, cm_g7(x, 0x121cu)) == 0u) {
            fr_n(x, 1u);
            fr_cmpo(x, 0u, FR_G(x, 4));
            if (FR_G(x, 4) == 0u) {
                fr_n(x, 2u);
                if (fr_bit(x, 4u, fr_ld(x, cm_g7(x, CM_FLAGS)))) {
                    return CM_EXIT_RET;
                }
                cm_catch_up(x, cm_g7(x, CM_READ));
                fr_n(x, 1u);
                return CM_EXIT_RET;
            }
        }
    } else {
        fr_n(x, 2u);
        if (!fr_bit(x, 4u, fr_ld(x, cm_g7(x, CM_FLAGS)))) {
            fr_n(x, 2u);
            if (fr_bit(x, 2u, fr_ld(x, cm_g7(x, CM_FLAGS)))) {
                cm_catch_up(x, cm_g7(x, 0x1204u));
            }
        }
    }
    /* 0x1c228 */
    head = fr_ldob(x, cm_g7(x, CM_HEAD));
    next = (fr_ldob(x, cm_g7(x, CM_READ)) + 1u) & 63u;
    fr_n(x, 6u);
    fr_cmpo(x, next, head);
    if (next == head) {
        r->r5 = head;
        goto store_read;
    }
    for (;;) {
        /* 0x1c248 */
        r->r5 = fr_ldob(x, cm_g7(x, CM_READ));
        r->r8 = fr_ldob(x, cm_ring(x, r->r5, 0u));
        r->r9 = fr_ldob(x, cm_ring(x, r->r5, 2u));
        fr_stob(x, FR_G(x, 13) + 0x41u, fr_ldob(x, cm_ring(x, r->r5, 3u)));
        FR_G(x, 0) = 1u;
        FR_G(x, 14) = CM_SUB_RET_REPLAY;
        fr_n(x, 7u);
        cm_hold_1c5fc(x, r);
        r->r5 = (fr_ldob(x, cm_g7(x, CM_READ)) + 1u) & 63u;
        fr_n(x, 4u);
store_read:
        {
            uint32_t distance = 0u;
            uint32_t limit = 0u;

            fr_stob(x, cm_g7(x, CM_READ), r->r5);
            distance = fr_ldob(x, cm_g7(x, CM_HEAD)) - r->r5;
            fr_n(x, 4u);
            fr_cmpi(x, 0u, distance);
            if ((int32_t)distance < 0) {
                distance = 0u - distance;
                fr_n(x, 1u);
            }
            fr_n(x, 1u);
            fr_cmpi(x, 0u, distance);
            if ((int32_t)distance < 0) {
                distance += 64u;
                fr_n(x, 2u);
            }
            limit = fr_ldob(x, UINT32_C(0x0050a0bb)) - 1u;
            fr_n(x, 3u);
            fr_cmpi(x, distance, limit);
            if (!((int32_t)distance > (int32_t)limit)) {
                fr_st(x, cm_g7(x, CM_FLAGS),
                      fr_ld(x, cm_g7(x, CM_FLAGS)) & ~0x10u);
                fr_n(x, 3u);
            }
        }
        if (!cm_record(x, r, &exit)) {
            return exit;
        }
        /* 0x1c488 */
        fr_n(x, 3u);
        fr_cmpo(x, fr_ldob(x, cm_g7(x, CM_READ)), fr_ldob(x, cm_g7(x, CM_HEAD)));
        if (fr_ldob(x, cm_g7(x, CM_READ)) == fr_ldob(x, cm_g7(x, CM_HEAD))) {
            break;
        }
        if (x->status != VF2_OK) {
            return CM_EXIT_RET;
        }
    }
    fr_n(x, 2u);
    fr_cmpo(x, 0u, fr_ldob(x, cm_g7(x, 0x123du)));
    if (fr_ldob(x, cm_g7(x, 0x123du)) != 0u) {
        fr_stob(x, cm_g7(x, CM_READ), fr_ldib(x, cm_g7(x, 0x1241u)));
        fr_n(x, 2u);
    }
    return cm_stance(x, r);
}

static void cm_exit_run(fr_ctx *x, cm_exit exit)
{
    const uint32_t read = cm_g7(x, CM_READ);

    switch (exit) {
    case CM_EXIT_SYNC:
        fr_stob(x, read, fr_ldob(x, cm_g7(x, CM_HEAD)));
        fr_n(x, 2u);
        /* fall through */
    case CM_EXIT_CURSORS:
        fr_stob(x, cm_g7(x, 0x1204u), fr_ldib(x, read));
        fr_n(x, 2u);
        /* fall through */
    case CM_EXIT_TWO:
        fr_stob(x, cm_g7(x, 0x1205u), fr_ldib(x, read));
        fr_stob(x, cm_g7(x, 0x1206u), fr_ldib(x, read));
        fr_n(x, 4u);
        break;
    default:
        break;
    }
}

void fr_key_step_1bac8(fr_ctx *x)
{
    cm_regs r = {0};
    uint32_t flags = 0u;
    uint32_t head = 0u;
    uint32_t previous = 0u;
    uint32_t direction = 0u;
    uint32_t next = 0u;
    cm_exit exit = CM_EXIT_RET;
    int returned = 0;

    fr_n(x, 2u);
    if (fr_bit(x, 3u, fr_ld(x, cm_g7(x, CM_FLAGS)))) {
        /* 0x1bad4: reset the command state to the current input. */
        const uint32_t input = fr_ldob(x, cm_g7(x, CM_INPUT));

        fr_st(x, cm_g7(x, CM_FLAGS), 0u);
        fr_st(x, cm_g7(x, 0x1218u), 0u);
        fr_stos(x, cm_g7(x, 0x120eu), 0u);
        fr_st(x, cm_g7(x, 0x121cu), 0u);
        fr_st(x, cm_g7(x, 0x123cu), 0u);
        fr_stob(x, cm_g7(x, 0x1280u), input);
        fr_stob(x, cm_g7(x, 0x1281u), input);
        fr_stob(x, cm_g7(x, CM_HEAD), 1u);
        fr_stob(x, cm_g7(x, CM_READ), 1u);
        fr_n(x, 13u);
        cm_exit_run(x, CM_EXIT_CURSORS);
        return;
    }

    /* 0x1bb30: count down the hold timer at +0x1220. */
    r.r10 = fr_ld(x, cm_g7(x, 0x1a4u));
    FR_G(x, 6) = 0u;
    fr_n(x, 4u);
    fr_cmpo(x, 0u, fr_ld(x, cm_g7(x, 0x121cu)));
    if (fr_ld(x, cm_g7(x, 0x121cu)) != 0u) {
        const uint32_t hold = fr_ldos(x, cm_g7(x, 0x1220u));

        fr_n(x, 2u);
        fr_cmpo(x, 0u, hold);
        if (hold != 0u) {
            fr_stos(x, cm_g7(x, 0x1220u), hold - 1u);
            fr_n(x, 3u);
        } else {
            fr_st(x, cm_g7(x, 0x121cu), 0u);
            fr_n(x, 2u);
        }
    }

    /* 0x1bb6c: pick the command table into g4. */
    fr_n(x, 2u);
    if (fr_bit(x, 4u, fr_ld(x, FR_G(x, 7)))) {
        fr_st(x, cm_g7(x, 0x1218u), 0u);
        fr_stos(x, cm_g7(x, 0x120eu), 0u);
        FR_G(x, 6) |= 1u;
        fr_n(x, 6u);
        goto table;
    }
    FR_G(x, 4) = fr_ld(x, cm_g7(x, 0x1218u));
    fr_n(x, 2u);
    if (fr_bit(x, 0u, r.r10)) {
        FR_G(x, 6) |= 1u;
        fr_n(x, 2u);
        goto flags;
    }
    fr_n(x, 1u);
    fr_cmpo(x, 0u, FR_G(x, 4));
    if (FR_G(x, 4) != 0u) {
        fr_n(x, 2u);
        fr_cmpo(x, 0u, fr_ldos(x, cm_g7(x, 0x120eu)));
        if (fr_ldos(x, cm_g7(x, 0x120eu)) != 0u) {
            goto flags;
        }
    }
table:
    FR_G(x, 4) = UINT32_C(0x0003927d);
    fr_n(x, 2u);
    if (!fr_bit(x, 25u, r.r10)) {
        FR_G(x, 4) = UINT32_C(0x000392b9);
        fr_n(x, 2u);
        if (!fr_bit(x, 26u, r.r10)) {
            FR_G(x, 4) = fr_ld(x, UINT32_C(0x0001d1fc) +
                                  fr_ldob(x, cm_g7(x, 0x1b1u)) * 4u);
            fr_n(x, 2u);
        }
    }
    fr_st(x, cm_g7(x, 0x1218u), 0u);
    fr_n(x, 2u);
flags:
    /* 0x1bbe8: +0x1208 bit 2 = old bit 1, bit 1 = g6 bit 0. */
    flags = fr_ld(x, cm_g7(x, CM_FLAGS));
    flags = (flags & ~4u) | (fr_bit(x, 1u, flags) ? 4u : 0u);
    flags = (flags & ~2u) | (fr_bit(x, 0u, FR_G(x, 6)) ? 2u : 0u);
    fr_st(x, cm_g7(x, CM_FLAGS), flags);
    fr_n(x, 6u);

    /* 0x1bc08: append this frame's input record to the ring. */
    head = fr_ldob(x, cm_g7(x, CM_HEAD));
    previous = (head - 1u) & 63u;
    r.r6 = fr_ldob(x, cm_ring(x, previous, 0u));
    r.r7 = fr_ldob(x, cm_ring(x, previous, 1u));
    r.r8 = fr_ldob(x, cm_g7(x, CM_INPUT));
    r.r9 = r.r8 & ~r.r6;
    fr_stob(x, cm_ring(x, head, 0u), r.r8);
    fr_stob(x, cm_ring(x, head, 2u), r.r9);
    r.r4 = r.r6 & ~r.r8;
    fr_stob(x, cm_ring(x, head, 3u), r.r4);
    fr_stob(x, FR_G(x, 13) + 0x41u, r.r4);
    direction = r.r8;
    fr_n(x, 17u);
    fr_cmpo(x, 0u, direction & 0xc0u);
    if ((direction & 0xc0u) == 0u) {
        direction |= r.r7 & 0xc0u;
        fr_n(x, 2u);
    }
    fr_n(x, 3u);
    fr_cmpo(x, 0u, direction & 0x30u);
    if ((direction & 0x30u) == 0u) {
        direction |= r.r7 & 0x30u;
        fr_n(x, 2u);
    }
    fr_stob(x, cm_ring(x, head, 1u), direction);
    head = (head + 1u) & 63u;
    fr_stob(x, cm_g7(x, CM_HEAD), head);
    next = (head + 1u) & 63u;
    fr_n(x, 8u);
    {
        uint32_t cursor = 0u;

        for (cursor = 0x1204u; cursor <= 0x1206u; ++cursor) {
            const uint32_t at = fr_ldob(x, cm_g7(x, cursor));

            if (cursor != 0x1204u) {
                fr_n(x, 2u);
            }
            fr_cmpo(x, head, at);
            if (at == head) {
                fr_stob(x, cm_g7(x, cursor), next);
                fr_n(x, 1u);
            }
        }
    }

    /* 0x1bce0: r6/r7 are the forward and back bits for this side. */
    fr_n(x, 2u);
    if (fr_bit(x, 1u, fr_ld(x, FR_G(x, 7)))) {
        r.r6 = 7u;
        r.r7 = 6u;
        fr_n(x, 2u);
    } else {
        r.r6 = 6u;
        r.r7 = 7u;
        fr_n(x, 3u);
    }
    fr_n(x, 1u);
    if (fr_bit(x, 0u, r.r10)) {
        fr_n(x, 1u);
        if (fr_bit(x, 24u, r.r10)) {
            fr_n(x, 1u);
            fr_cmpo(x, 0u, r.r9);
            if (r.r9 != 0u) {
                cm_request(x, UINT32_C(7) << 26u);
                fr_n(x, 3u);
                cm_exit_run(x, CM_EXIT_SYNC);
                return;
            }
        }
    }
    FR_G(x, 0) = 0u;
    FR_G(x, 14) = CM_SUB_RET_RING;
    fr_n(x, 2u);
    cm_hold_1c5fc(x, &r);

    /* 0x1bd1c */
    {
        const uint32_t state = fr_ld(x, FR_G(x, 7));

        fr_n(x, 2u);
        if (fr_bit(x, 5u, state)) {
            fr_n(x, 1u);
            if (fr_bit(x, 4u, state)) {
                return;
            }
            fr_n(x, 1u);
            if (fr_bit(x, 0u, r.r10)) {
                return;
            }
            cm_request(x, UINT32_C(1) << 24u);
            fr_n(x, 2u);
            return;
        }
    }
    {
        const uint32_t pose = fr_ldob(x, cm_g7(x, 0x19fu));

        fr_n(x, 2u);
        fr_cmpo(x, 13u, pose);
        if (pose == 13u) {
            fr_n(x, 2u);
            fr_cmpo(x, 0u, fr_ld(x, cm_g7(x, 0x1218u)));
            if (fr_ld(x, cm_g7(x, 0x1218u)) == 0u) {
                cm_getup(x, &r);
                cm_exit_run(x, CM_EXIT_SYNC);
                return;
            }
        }
    }

    /* 0x1bebc */
    fr_n(x, 1u);
    if (fr_bit(x, 2u, r.r9)) {
        int match = 0;
        fr_n(x, 2u);
        fr_cmpo(x, 0u, r.r9 & 3u);
        if ((r.r9 & 3u) != 0u) {
            fr_st(x, cm_g7(x, CM_FLAGS), fr_ld(x, cm_g7(x, CM_FLAGS)) | 1u);
            fr_n(x, 4u);
            exit = cm_replay(x, &r, 0);
            cm_exit_run(x, exit);
            return;
        }
        fr_st(x, cm_g7(x, CM_FLAGS), fr_ld(x, cm_g7(x, CM_FLAGS)) & ~1u);
        fr_stob(x, cm_g7(x, CM_READ), fr_ldob(x, cm_g7(x, CM_HEAD)));
        fr_n(x, 7u);
        fr_cmpo(x, 0u, fr_ld(x, cm_g7(x, 0x1218u)));
        if (fr_ld(x, cm_g7(x, 0x1218u)) != 0u) {
            fr_n(x, 2u);
            fr_cmpo(x, 0u, fr_ldos(x, cm_g7(x, 0x120eu)));
            if (fr_ldos(x, cm_g7(x, 0x120eu)) == 0u) {
                fr_n(x, 1u);
                match = 1;
            }
        } else {
            fr_n(x, 1u);
            if (!fr_bit(x, 0u, FR_G(x, 6))) {
                fr_n(x, 2u);
                if (!fr_bit(x, 4u, fr_ld(x, cm_g7(x, 0x1a4u)))) {
                    match = 1;
                }
            }
        }
        if (match) {
            FR_G(x, 0) = 4u;
            fr_n(x, 1u);
            if (cm_walk_pattern(x, &r, 0)) {
                cm_exit_run(x, CM_EXIT_CURSORS);
                return;
            }
            if (x->status != VF2_OK) return;
        }
        /* 0x1bf34 */
        {
            const uint32_t start = fr_ldob(x, cm_g7(x, 0x1240u));

            fr_stob(x, cm_g7(x, 0x1204u), start);
            fr_stob(x, cm_g7(x, 0x1205u), start);
            fr_st(x, cm_g7(x, 0x1218u), 0u);
            fr_stos(x, cm_g7(x, 0x120eu), 0u);
            fr_n(x, 9u);
        }
        fr_cmpo(x, 0u, fr_ldos(x, cm_g7(x, 0x1a8u)));
        if (fr_ldos(x, cm_g7(x, 0x1a8u)) != 0u) {
            int guard = 1;

            fr_n(x, 3u);
            if (fr_bit(x, 6u, fr_ldob(x, fr_ld(x, UINT32_C(0x0050016c)) + 0x3351u))) {
                fr_n(x, 3u);
                fr_cmpo(x, fr_ldos(x, cm_g7(x, 0x1a8u)), 0x207u);
                if (fr_ldos(x, cm_g7(x, 0x1a8u)) == 0x207u) {
                    guard = 0;
                }
            }
            if (guard) {
                const uint32_t limit = fr_ldib(x, cm_g7(x, 0x841u));
                const uint32_t frame = fr_ldis(x, cm_g7(x, 0x1aau));

                fr_n(x, 3u);
                fr_cmpi(x, limit, frame);
                if (!((int32_t)limit < (int32_t)frame)) {
                    cm_request(x, UINT32_C(3) << 27u);
                    fr_n(x, 3u);
                    return;
                }
            }
        }
        fr_n(x, 1u);
        if (fr_bit(x, 0u, FR_G(x, 6))) {
            return;
        }
        FR_G(x, 14) = CM_SUB_RET_CHECK;
        fr_n(x, 1u);
        exit = cm_dash_1bfb8(x, &r, &returned);
        if (returned) {
            fr_n(x, 1u);
            return;
        }
        if (exit == CM_EXIT_REPEAT) {
            exit = cm_replay(x, &r, 1);
        }
        cm_exit_run(x, exit);
        return;
    }
    /* 0x1bfb0 */
    FR_G(x, 14) = CM_SUB_RET_MAIN;
    fr_n(x, 1u);
    exit = cm_dash_1bfb8(x, &r, &returned);
    if (exit == CM_EXIT_REPEAT) {
        exit = cm_replay(x, &r, 1);
    } else if (returned || exit == CM_EXIT_MAIN) {
        exit = cm_replay(x, &r, 0);
    }
    cm_exit_run(x, exit);
    return;
}
