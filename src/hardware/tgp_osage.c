/* Virtua Fighter 2's banked secondary-motion solver (function 0x4a).
 * Each strand contributes a render matrix to the FIFO and advances the
 * attachment for the next strand. Positions and damped velocities are fed
 * back into the caller's record stream for the next frame. */
#include "tgp_osage.h"
#include "tgp_sqrt.h"

#include <math.h>
#include <string.h>

enum {
    END = 0, MATRICES = 1, COLLIDERS = 2, DAMPING = 3, ROOT = 4, STRAND = 5,
    REQUIRE_SETUP = (1u << MATRICES) | (1u << COLLIDERS) | (1u << DAMPING) | (1u << ROOT),
    MATRIX_WORDS = VF2_TGP_AFFINE_WORDS,
    STRAND_WORDS = 11,
    MAX_STRANDS = VF2_TGP_FIGHTER_MAX_REPLY / (1 + MATRIX_WORDS),
    BANK_WORDS = VF2_TGP_BUFFER_WORD_MASK + 1u
};

typedef struct strand_update {
    uint32_t offset;
    uint32_t xyz_velocity[6];
} strand_update;

typedef struct osage_job {
    uint32_t replies[VF2_TGP_FIGHTER_MAX_REPLY];
    strand_update writes[MAX_STRANDS];
    uint32_t scratch[VF2_TGP_AFFINE_INNER_COUNT * MATRIX_WORDS];
    uint32_t incoming_matrix[MATRIX_WORDS];
    unsigned reply_count, write_count, seen;
} osage_job;

static uint32_t word(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static float real(uint32_t bits)
{
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

/* The DSP tests the result's sign, not an IEEE ordered comparison. This
 * preserves the branches taken with the game's degenerate matrices. */
static int negative(float x)
{
    return word(x) > UINT32_C(0x80000000);
}

static int positive(float x)
{
    const uint32_t bits = word(x);
    return bits != 0u && bits < UINT32_C(0x80000000);
}

/* Separate binary32 operations at the original rounding boundaries.
 * Resolve NaN operand precedence without depending on host register order. */
static float quiet_nan(float value)
{
    return real(word(value) | UINT32_C(0x00400000));
}

static float add(float a, float b)
{
    if (isnan(a)) return quiet_nan(a);
    if (isnan(b)) return quiet_nan(b);
    const volatile float result = a + b;
    return result;
}

static float subtract(float a, float b)
{
    if (isnan(a)) return quiet_nan(a);
    if (isnan(b)) return quiet_nan(b);
    const volatile float result = a - b;
    return result;
}

static float multiply(float a, float b)
{
    if (isnan(a)) return quiet_nan(a);
    if (isnan(b)) return quiet_nan(b);
    const volatile float result = a * b;
    return result;
}

static float dot(const float *a, const float *b, unsigned n)
{
    float result = multiply(a[0], b[0]);
    for (unsigned i = 1u; i < n; ++i)
        result = add(result, multiply(a[i], b[i]));
    return result;
}

static float inverse_length(vf2_tgp *tgp, float length_squared)
{
    /* Entry preflights the device's complete inverse-square-root table. */
    float inverse = 0.0f;
    (void)vf2_tgp_table_sqrt(tgp, length_squared, &inverse, NULL);
    return inverse;
}

static void transform(float out[3], const float matrix[12], const float p[3], int point)
{
    for (unsigned i = 0u; i < 3u; ++i) {
        const float row[3] = {matrix[i], matrix[i + 3u], matrix[i + 6u]};
        out[i] = dot(row, p, 3u);
        /* In the translation accumulation the matrix term wins a tie
         * between NaN payloads. The rotation columns don't add translation. */
        if (point) {
            const float shift = matrix[i + 9u];
            out[i] = isnan(shift) ? quiet_nan(shift) : add(out[i], shift);
        }
    }
}

static int project_plane(float p[3], const float *plane, unsigned n)
{
    const float distance = subtract(dot(p, plane, n), plane[n]);
    if (!negative(distance)) return 0;
    for (unsigned i = 0u; i < n; ++i)
        p[i] = subtract(p[i], multiply(distance, plane[i]));
    return 1;
}

static void project_sphere(vf2_tgp *tgp, float p[3], const float *sphere)
{
    float delta[3];
    for (unsigned i = 0u; i < 3u; ++i) delta[i] = subtract(p[i], sphere[i]);
    const float squared = dot(delta, delta, 3u);
    if (negative(subtract(squared, sphere[4]))) {
        const float scale = multiply(sphere[3], inverse_length(tgp, squared));
        for (unsigned i = 0u; i < 3u; ++i)
            p[i] = add(sphere[i], multiply(delta[i], scale));
    }
}

static void resolve_contacts(vf2_tgp *tgp, float p[3], const float c[30], uint32_t control)
{
    /* The initial three-dimensional plane takes precedence. The remaining
     * shapes are selected by the point's quadrant and height. */
    if (project_plane(p, c, 3u) || control == 1u) return;
    if (positive(p[1])) {
        if (negative(subtract(p[1], c[14]))) {
            const float squared = dot(p, p, 2u);
            if (negative(subtract(squared, c[15]))) {
                const float scale = multiply(c[14], inverse_length(tgp, squared));
                p[0] = multiply(p[0], scale);
                p[1] = multiply(p[1], scale);
            }
        } else {
            project_sphere(tgp, p, c + 4u);
            project_sphere(tgp, p, c + 9u);
        }
    } else if (positive(p[0])) {
        (void)project_plane(p, c + (negative(subtract(p[1], c[22])) ? 24u : 16u), 2u);
    } else {
        (void)project_plane(p, c + (negative(subtract(p[1], c[23])) ? 27u : 19u), 2u);
    }
}

static void solve_strand(vf2_tgp *tgp, osage_job *job, const uint32_t *in, uint32_t offset)
{
    /* These fields alias the matrix device's saved inner slots. Keep them
     * in word form, because the matrix transport does not canonicalize NaNs. */
    uint32_t *const active = job->scratch;
    float anchor[3], input[STRAND_WORDS], outer[12], m[12], v[12], colliders[30];
    float previous[3], velocity[3], p[3], direction[3], render[12];
    float next[3], damped[3], column[3], inverse, planar_squared;
    strand_update *const write = &job->writes[job->write_count++];

    memcpy(anchor, active + 0x22u, sizeof(anchor));
    memcpy(input, in, sizeof(input));
    memcpy(outer, job->incoming_matrix, sizeof(outer));
    memcpy(m, active + 0x3au, sizeof(m));
    memcpy(v, active + 0x46u, sizeof(v));
    memcpy(colliders, active + 2u, sizeof(colliders));
    transform(previous, m, input, 1);
    transform(velocity, v, input + 3u, 1);
    for (unsigned i = 0u; i < 3u; ++i)
        p[i] = add(add(previous[i], velocity[i]), input[i + 8u]);
    resolve_contacts(tgp, p, colliders, active[0x20u]);
    for (unsigned i = 0u; i < 3u; ++i)
        direction[i] = subtract(p[i], anchor[i]);
    inverse = inverse_length(tgp, dot(direction, direction, 3u));
    for (unsigned i = 0u; i < 3u; ++i)
        direction[i] = multiply(direction[i], inverse);

    planar_squared = subtract(1.0f, multiply(direction[2], direction[2]));
    inverse = inverse_length(tgp, planar_squared);
    render[0] = multiply(direction[1], inverse);
    render[1] = subtract(0.0f, multiply(direction[0], inverse));
    render[2] = 0.0f;
    memcpy(render + 3u, direction, sizeof(direction));
    render[6] = multiply(render[1], direction[2]);
    render[7] = subtract(0.0f, multiply(render[0], direction[2]));
    render[8] = multiply(planar_squared, inverse);
    memcpy(render + 9u, anchor, sizeof(anchor));
    for (unsigned i = 0u; i < 4u; ++i) {
        transform(column, outer, render + 3u * i, i == 3u);
        for (unsigned j = 0u; j < 3u; ++j) job->replies[job->reply_count++] = word(column[j]);
    }
    for (unsigned i = 0u; i < 3u; ++i) {
        next[i] = add(anchor[i], multiply(direction[i], input[7]));
        damped[i] = multiply(subtract(next[i], previous[i]), real(active[0x21u]));
        write->xyz_velocity[i] = word(next[i]);
        write->xyz_velocity[i + 3u] = word(damped[i]);
    }
    write->offset = offset;
    active[1] = offset;
    memcpy(active + 0x22u, next, sizeof(next));
    memcpy(active + 0x25u, previous, sizeof(previous));
    memcpy(active + 0x28u, damped, sizeof(damped));
    memcpy(active + 0x2bu, input + 8u, 3u * sizeof(float));
    memcpy(active + 0x2eu, render, sizeof(render));
}

static uint32_t bank_address(uint32_t cursor)
{
    return VF2_BUFFER_RAM_BASE + (cursor & VF2_TGP_BUFFER_WORD_MASK) * 4u;
}

static vf2_status plan(vf2_tgp_fighter_device *device, osage_job *job, uint32_t cursor)
{
    const unsigned budget = VF2_TGP_FIGHTER_MAX_REPLY - device->reply_count;
    static const unsigned payload[] = {0u, 36u, 30u, 2u, 3u, STRAND_WORDS};
    uint32_t data[36], consumed = 0u;

    for (;;) {
        uint32_t kind;
        const uint32_t next = cursor + 1u;
        vf2_status status = vf2_model2a_read_u32(device->machine, bank_address(cursor), &kind);
        if (status != VF2_OK) return status;
        if (kind > STRAND) return VF2_ERROR_UNSUPPORTED;
        if (job->reply_count + 1u + (kind == STRAND ? MATRIX_WORDS : 0u) > budget ||
            consumed + 1u + payload[kind] > BANK_WORDS)
            return VF2_ERROR_OUT_OF_BOUNDS;
        job->replies[job->reply_count++] = kind;
        job->scratch[0] = cursor;
        if (kind == END) return VF2_OK;
        for (unsigned i = 0u; i < payload[kind]; ++i) {
            status = vf2_model2a_read_u32(device->machine, bank_address(next + i), &data[i]);
            if (status != VF2_OK) return status;
        }
        switch (kind) {
        case MATRICES:
            memcpy(job->incoming_matrix, data, MATRIX_WORDS * sizeof(uint32_t));
            memcpy(job->scratch + 0x3au, data + MATRIX_WORDS, 2u * MATRIX_WORDS * sizeof(uint32_t));
            break;
        case COLLIDERS:
            memcpy(job->scratch + 2u, data, 30u * sizeof(uint32_t));
            break;
        case DAMPING:
            memcpy(job->scratch + 0x20u, data, 2u * sizeof(uint32_t));
            break;
        case ROOT:
            memcpy(job->scratch + 0x22u, data, 3u * sizeof(uint32_t));
            break;
        case STRAND:
            if ((job->seen & REQUIRE_SETUP) != REQUIRE_SETUP) return VF2_ERROR_UNSUPPORTED;
            solve_strand(device->tgp, job, data, next);
            break;
        default: return VF2_ERROR_UNSUPPORTED;
        }
        job->seen |= 1u << kind;
        consumed += 1u + payload[kind];
        cursor = next + payload[kind];
    }
}

vf2_status vf2_tgp_osage_run(vf2_tgp_fighter_device *device, uint32_t start)
{
    osage_job job = {0};
    vf2_status status;
    const uint32_t sqrt_before = device->tgp->inverse_sqrt_base;

    if (start > UINT16_MAX || device->affine.depth >= VF2_TGP_AFFINE_STACK_DEPTH ||
        device->reply_count > VF2_TGP_FIGHTER_MAX_REPLY ||
        device->tgp->tables == NULL ||
        device->tgp->tables_size < VF2_TGP_TABLE_WORD_COUNT * sizeof(uint32_t))
        return VF2_ERROR_INVALID_ARGUMENT;
    memcpy(job.scratch, device->affine.inner, sizeof(job.scratch));
    status = plan(device, &job, start);
    if (status != VF2_OK) {
        device->tgp->inverse_sqrt_base = sqrt_before;
        return status;
    }
    /* Each six-word write was read successfully from the same RAM in plan().
     * No reply or matrix is made visible on a rejected record stream. */
    for (unsigned i = 0u; i < job.write_count; ++i)
        for (unsigned j = 0u; j < 6u; ++j) {
            status = vf2_model2a_write_u32(device->machine, bank_address(job.writes[i].offset + j),
                                          job.writes[i].xyz_velocity[j]);
            if (status != VF2_OK) return status;
        }
    memcpy(device->affine.inner, job.scratch, sizeof(job.scratch));
    if (job.seen & (1u << MATRICES))
        memcpy(device->affine.stack[device->affine.depth].words,
               job.incoming_matrix, sizeof(job.incoming_matrix));
    for (unsigned i = 0u; i < job.reply_count; ++i) {
        unsigned slot = (device->reply_head + device->reply_count++) % VF2_TGP_FIGHTER_MAX_REPLY;
        device->replies[slot] = job.replies[i];
    }
    device->tgp->bank_register = 0u;
    return VF2_OK;
}
