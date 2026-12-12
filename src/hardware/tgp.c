#include "vf2/tgp.h"
#include "tgp_sqrt.h"
#include "vf2/texture_link.h"

#include <string.h>
#include <math.h>
#include <float.h>

static uint32_t read_le32(const uint8_t *data)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) |
           ((uint32_t)data[3] << 24u);
}

static int is_power_of_two(size_t value)
{
    return value != 0u && (value & (value - 1u)) == 0u;
}

static vf2_status read_table_word(
    const vf2_tgp *tgp,
    uint32_t word_index,
    uint32_t *value
)
{
    const size_t word_count = tgp->tables_size / sizeof(uint32_t);

    if (tgp->tables == NULL || value == NULL ||
        (size_t)word_index >= word_count) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    *value = read_le32(tgp->tables + (size_t)word_index * sizeof(uint32_t));
    return VF2_OK;
}

static vf2_status fifo_push(
    uint32_t *fifo,
    uint8_t *write_index,
    uint8_t *count,
    uint32_t value
)
{
    if (*count >= VF2_TGP_FIFO_WORD_COUNT) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    fifo[*write_index] = value;
    *write_index = (uint8_t)((*write_index + 1u) % VF2_TGP_FIFO_WORD_COUNT);
    ++*count;
    return VF2_OK;
}

static vf2_status fifo_pop(
    uint32_t *fifo,
    uint8_t *read_index,
    uint8_t *count,
    uint32_t *value
)
{
    if (value == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    if (*count == 0u) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    *value = fifo[*read_index];
    *read_index = (uint8_t)((*read_index + 1u) % VF2_TGP_FIFO_WORD_COUNT);
    --*count;
    return VF2_OK;
}

vf2_status vf2_tgp_initialize(
    vf2_tgp *tgp,
    const uint8_t *tables,
    size_t tables_size,
    const uint8_t *copro_data,
    size_t copro_data_size
)
{
    if (tgp == NULL || tables == NULL ||
        tables_size < (size_t)VF2_TGP_TABLE_WORD_COUNT * sizeof(uint32_t) ||
        (tables_size % sizeof(uint32_t)) != 0u ||
        (copro_data == NULL && copro_data_size != 0u) ||
        (copro_data_size % sizeof(uint32_t)) != 0u) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    memset(tgp, 0, sizeof(*tgp));
    tgp->tables = tables;
    tgp->tables_size = tables_size;
    tgp->copro_data = copro_data;
    tgp->copro_data_size = copro_data_size;
    vf2_tgp_matrix_identity(&tgp->geometry_matrix);
    tgp->geometry_focus_x = 1.0f;
    tgp->geometry_focus_y = 1.0f;
    return VF2_OK;
}

void vf2_tgp_reset(vf2_tgp *tgp)
{
    const uint8_t *tables = NULL;
    size_t tables_size = 0u;
    const uint8_t *copro_data = NULL;
    size_t copro_data_size = 0u;
    const uint8_t *polygon_rom = NULL;
    size_t polygon_rom_size = 0u;

    if (tgp == NULL) {
        return;
    }
    tables = tgp->tables;
    tables_size = tgp->tables_size;
    copro_data = tgp->copro_data;
    copro_data_size = tgp->copro_data_size;
    polygon_rom = tgp->polygon_rom;
    polygon_rom_size = tgp->polygon_rom_size;
    memset(tgp, 0, sizeof(*tgp));
    tgp->tables = tables;
    tgp->tables_size = tables_size;
    tgp->copro_data = copro_data;
    tgp->copro_data_size = copro_data_size;
    tgp->polygon_rom = polygon_rom;
    tgp->polygon_rom_size = polygon_rom_size;
    vf2_tgp_matrix_identity(&tgp->geometry_matrix);
    tgp->geometry_focus_x = 1.0f;
    tgp->geometry_focus_y = 1.0f;
}

vf2_status vf2_tgp_attach_polygon_rom(
    vf2_tgp *tgp,
    const uint8_t *polygon_rom,
    size_t polygon_rom_size
)
{
    const size_t word_count = polygon_rom_size / sizeof(uint32_t);

    if (tgp == NULL || polygon_rom == NULL ||
        polygon_rom_size < sizeof(uint32_t) ||
        (polygon_rom_size % sizeof(uint32_t)) != 0u ||
        !is_power_of_two(word_count)) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    tgp->polygon_rom = polygon_rom;
    tgp->polygon_rom_size = polygon_rom_size;
    return VF2_OK;
}

vf2_status vf2_tgp_read_polygon_word(
    const vf2_tgp *tgp,
    uint32_t word_address,
    uint32_t *value
)
{
    const size_t word_count = tgp == NULL
        ? 0u : tgp->polygon_rom_size / sizeof(uint32_t);
    const size_t mask = word_count == 0u ? 0u : word_count - 1u;

    if (tgp == NULL || value == NULL || tgp->polygon_rom == NULL ||
        word_count == 0u || !is_power_of_two(word_count)) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    *value = read_le32(tgp->polygon_rom +
                       (word_address & (uint32_t)mask) * sizeof(uint32_t));
    return VF2_OK;
}

vf2_status vf2_tgp_upload_program_word(
    vf2_tgp *tgp,
    uint32_t word_index,
    uint32_t value
)
{
    if (tgp == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    if (word_index >= VF2_TGP_PROGRAM_WORD_COUNT) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    tgp->program[word_index] = value;
    return VF2_OK;
}

vf2_status vf2_tgp_set_bank(vf2_tgp *tgp, uint32_t value)
{
    if (tgp == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    tgp->bank_register = value;
    return VF2_OK;
}

vf2_status vf2_tgp_write_function_port(
    vf2_tgp *tgp,
    uint32_t byte_offset,
    uint32_t value
)
{
    const uint32_t port_tag = ((byte_offset >> 2u) & UINT32_C(0xff)) << 23u;
    const uint32_t packet = (value & UINT32_C(0x800fffff)) | port_tag;

    if (tgp == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    return fifo_push(
        tgp->input_fifo, &tgp->input_write, &tgp->input_count, packet
    );
}

vf2_status vf2_tgp_read_input(vf2_tgp *tgp, uint32_t *value)
{
    if (tgp == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    return fifo_pop(
        tgp->input_fifo, &tgp->input_read, &tgp->input_count, value
    );
}

vf2_status vf2_tgp_write_output(vf2_tgp *tgp, uint32_t value)
{
    if (tgp == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    return fifo_push(
        tgp->output_fifo, &tgp->output_write, &tgp->output_count, value
    );
}

vf2_status vf2_tgp_read_output(vf2_tgp *tgp, uint32_t *value)
{
    if (tgp == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    return fifo_pop(
        tgp->output_fifo, &tgp->output_read, &tgp->output_count, value
    );
}

int vf2_tgp_input_empty(const vf2_tgp *tgp)
{
    return tgp == NULL || tgp->input_count == 0u;
}

int vf2_tgp_output_empty(const vf2_tgp *tgp)
{
    return tgp == NULL || tgp->output_count == 0u;
}

void vf2_tgp_matrix_identity(vf2_tgp_matrix *matrix)
{
    if (matrix == NULL) {
        return;
    }
    memset(matrix, 0, sizeof(*matrix));
    matrix->values[0] = 1.0f;
    matrix->values[5] = 1.0f;
    matrix->values[10] = 1.0f;
    matrix->values[15] = 1.0f;
}

vf2_status vf2_tgp_project_vertex(
    const vf2_tgp_matrix *matrix,
    const vf2_tgp_vertex *vertex,
    uint32_t width,
    uint32_t height,
    vf2_tgp_screen_vertex *screen_vertex
)
{
    float clip_x = 0.0f;
    float clip_y = 0.0f;
    float clip_z = 0.0f;
    float clip_w = 0.0f;
    float normalized_x = 0.0f;
    float normalized_y = 0.0f;

    if (matrix == NULL || vertex == NULL || screen_vertex == NULL ||
        width == 0u || height == 0u) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    clip_x = matrix->values[0] * vertex->x +
             matrix->values[4] * vertex->y +
             matrix->values[8] * vertex->z +
             matrix->values[12] * vertex->w;
    clip_y = matrix->values[1] * vertex->x +
             matrix->values[5] * vertex->y +
             matrix->values[9] * vertex->z +
             matrix->values[13] * vertex->w;
    clip_z = matrix->values[2] * vertex->x +
             matrix->values[6] * vertex->y +
             matrix->values[10] * vertex->z +
             matrix->values[14] * vertex->w;
    clip_w = matrix->values[3] * vertex->x +
             matrix->values[7] * vertex->y +
             matrix->values[11] * vertex->z +
             matrix->values[15] * vertex->w;
    if (clip_w <= 0.0f) {
        return VF2_ERROR_UNSUPPORTED;
    }
    normalized_x = clip_x / clip_w;
    normalized_y = clip_y / clip_w;
    screen_vertex->x = (int32_t)(((normalized_x + 1.0f) *
                                  (float)(width - 1u) * 0.5f) + 0.5f);
    screen_vertex->y = (int32_t)(((1.0f - normalized_y) *
                                  (float)(height - 1u) * 0.5f) + 0.5f);
    screen_vertex->depth = clip_z / clip_w;
    return VF2_OK;
}

vf2_status vf2_tgp_render_triangle(
    vf2_platform *platform,
    const vf2_tgp_matrix *matrix,
    const vf2_tgp_vertex *vertices,
    uint32_t color
)
{
    vf2_tgp_screen_vertex projected[3];
    size_t index = 0u;
    vf2_status status = VF2_OK;

    if (platform == NULL || matrix == NULL || vertices == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0u; index < 3u; ++index) {
        status = vf2_tgp_project_vertex(
            matrix,
            &vertices[index],
            platform->width,
            platform->height,
            &projected[index]
        );
        if (status != VF2_OK) {
            return status;
        }
    }
    return vf2_platform_fill_triangle_depth(
        platform,
        projected[0].x,
        projected[0].y,
        projected[0].depth,
        projected[1].x,
        projected[1].y,
        projected[1].depth,
        projected[2].x,
        projected[2].y,
        projected[2].depth,
        color
    );
}

uint32_t vf2_tgp_command_opcode(uint32_t word)
{
    return (word >> 23u) & UINT32_C(0x7f);
}

int vf2_tgp_is_command_header(uint32_t word)
{
    const uint32_t opcode = (word >> 23u) & UINT32_C(0x7f);
    return word == ((opcode << 23u) | (opcode << 8u) | opcode);
}

/* The TGP command table (docs/TGP_COMMANDS.md, decomp/tgp/commands.csv). The
 * names are the firmware's, from the command table of Sega's PS2 port of VF2
 * 2.1 (SLPM-62547), indexed by opcode. The word counts are measured: the FIFO
 * words the TGP program the i960 uploads takes after each header, and the
 * replies it pushes, over 3000 attract frames on an emulated TGP (m2-hle2,
 * which follows MAME's mb86233 core). -1: never sent in that run, or (0x4a
 * replies) data-dependent. Every measured count equals the PS2 table's. */
typedef struct tgp_command_info {
    const char *name;
    int args;
    int replies;
} tgp_command_info;

static const tgp_command_info tgp_commands[] = {
    { "Fn_initialize", 0, 0 }, /* 0x00 */
    { "Fn_push_matrix", 0, 0 }, /* 0x01 */
    { "Fn_pop_matrix", 0, 0 }, /* 0x02 */
    { "Fn_base_matrix", 0, 0 }, /* 0x03 */
    { "Fn_load_matrix", -1, -1 }, /* 0x04 */
    { "Fn_get_matrix", 0, 12 }, /* 0x05 */
    { "Fn_trans", 3, 0 }, /* 0x06 */
    { "Fn_scale", 3, 0 }, /* 0x07 */
    { "Fn_x_rot", -1, -1 }, /* 0x08 */
    { "Fn_y_rot", -1, -1 }, /* 0x09 */
    { "Fn_z_rot", -1, -1 }, /* 0x0a */
    { "Fn_mul_matrix", 12, 0 }, /* 0x0b */
    { "Fn_inv_matrix", 0, 0 }, /* 0x0c */
    { "Fn_base_point", 0, 0 }, /* 0x0d */
    { "Fn_load_point", 3, 0 }, /* 0x0e */
    { "Fn_get_point", 0, 3 }, /* 0x0f */
    { "Fn_base_3x3", -1, -1 }, /* 0x10 */
    { "Fn_load_3x3", 9, 0 }, /* 0x11 */
    { "Fn_get_3x3", 0, 9 }, /* 0x12 */
    { "Fn_add", 2, 1 }, /* 0x13 */
    { "Fn_sub", 2, 1 }, /* 0x14 */
    { "Fn_mul", 2, 1 }, /* 0x15 */
    { "Fn_div", 2, 1 }, /* 0x16 */
    { "Fn_cvtws", 1, 1 }, /* 0x17 */
    { "Fn_cvtsw", 1, 1 }, /* 0x18 */
    { "Fn_sqr_r", -1, -1 }, /* 0x19 */
    { "Fn_sqr", 1, 1 }, /* 0x1a */
    { "Fn_put_c", -1, -1 }, /* 0x1b */
    { "Fn_get_c", -1, -1 }, /* 0x1c */
    { "Fn_add_c", -1, -1 }, /* 0x1d */
    { "Fn_sub_c", -1, -1 }, /* 0x1e */
    { "Fn_mul_c", -1, -1 }, /* 0x1f */
    { "Fn_div_c", -1, -1 }, /* 0x20 */
    { "Fn_sin", 1, 1 }, /* 0x21 */
    { "Fn_cos", 1, 1 }, /* 0x22 */
    { "Fn_tan", -1, -1 }, /* 0x23 */
    { "Fn_sinx", 2, 1 }, /* 0x24 */
    { "Fn_cosx", 2, 1 }, /* 0x25 */
    { "Fn_asin", 1, 1 }, /* 0x26 */
    { "Fn_atan", 2, 1 }, /* 0x27 */
    { "Fn_tri_shin", -1, -1 }, /* 0x28 */
    { "Fn_point_trans", 3, 3 }, /* 0x29 */
    { "Fn_get_inner", -1, -1 }, /* 0x2a */
    { "Fn_get_2d_r", 4, 1 }, /* 0x2b */
    { "Fn_get_3d_r", 6, 1 }, /* 0x2c */
    { "Fn_get_2d_len", 2, 1 }, /* 0x2d */
    { "Fn_get_3d_len", -1, -1 }, /* 0x2e */
    { "Fn_get_2d_dir", 4, 1 }, /* 0x2f */
    { "Fn_regular_vector", 3, 3 }, /* 0x30 */
    { "Fn_fcurve_lin", 4, 1 }, /* 0x31 */
    { "Fn_fcurve_spl", 6, 1 }, /* 0x32 */
    { "Fn_coli_dist", -1, -1 }, /* 0x33 */
    { "Fn_mov_matrix", 1, 1 }, /* 0x34 */
    { "Fn_st_unit_mat", 2, 0 }, /* 0x35 */
    { "Fn_ld_unit_mat", 2, 0 }, /* 0x36 */
    { "Fn_mul_unit_mat", 2, 0 }, /* 0x37 */
    { "Fn_coli_set_ball_adrs", 1, 0 }, /* 0x38 */
    { "Fn_coli_point_trans", 3, 0 }, /* 0x39 */
    { "Fn_area_table_gen", 0, 0 }, /* 0x3a */
    { "Fn_calc_coli_flag", 5, 4 }, /* 0x3b */
    { "Fn_coli_sink", -1, -1 }, /* 0x3c */
    { "Fn_coli_trans_mat", 6, 0 }, /* 0x3d */
    { "Fn_coli_trans_xz", 5, 0 }, /* 0x3e */
    { "Fn_zyx_rot", 3, 0 }, /* 0x3f */
    { "Fn_calc_unit", -1, -1 }, /* 0x40 */
    { "Fn_kage_leave_x_axis", 0, 0 }, /* 0x41 */
    { "Fn_kage_leave_z_axis", 0, 0 }, /* 0x42 */
    { "Fn_get_matrix_inner", 1, 0 }, /* 0x43 */
    { "Fn_load_matrix_inner", 1, 0 }, /* 0x44 */
    { "Fn_mul_matrix_inner", 1, 0 }, /* 0x45 */
    { "Fn_mul_matrix_inner_rev", 1, 0 }, /* 0x46 */
    { "Fn_mul_matrix_rev", -1, -1 }, /* 0x47 */
    { "Fn_read_ram", -1, -1 }, /* 0x48 */
    { "Fn_write_ram", -1, -1 }, /* 0x49 */
    { "Fn_osage", 1, -1 }, /* 0x4a */
    { "Fn_ken2", -1, -1 }, /* 0x4b */
    { "Fn_ken3", -1, -1 }, /* 0x4c */
    { "Fn_ken4", -1, -1 }, /* 0x4d */
    { "Fn_ken5", -1, -1 }, /* 0x4e */
    { "Fn_base_zy", -1, -1 }, /* 0x4f */
    { "Fn_base_yz", -1, -1 }, /* 0x50 */
    { "Fn_get_glo_ang", -1, -1 }, /* 0x51 */
    { "Fn_base_zyx_ang", -1, -1 }, /* 0x52 */
    { "Fn_base_zyx", -1, -1 }, /* 0x53 */
    { "Fn_get_sm_ang_f", 9, 3 }, /* 0x54 */
    { "Fn_get_sm_ang_r", 9, 3 }, /* 0x55 */
    { "Fn_get_x_axis", 0, 3 }, /* 0x56 */
    { "Fn_get_y_axis", 0, 3 }, /* 0x57 */
    { "Fn_get_z_axis", -1, -1 }, /* 0x58 */
    { "Fn_get_inner_2d", 4, 1 }, /* 0x59 */
    { "Fn_regular_vector_2d", 2, 2 }, /* 0x5a */
    { "Fn_rot_2d", 3, 2 }, /* 0x5b */
    { "Fn_add3", 6, 3 }, /* 0x5c */
    { "Fn_sub3", -1, -1 }, /* 0x5d */
    { "Fn_mul3", 4, 3 }, /* 0x5e */
    { "Fn_div3", -1, -1 }, /* 0x5f */
    { "Fn_calc_unit_2", -1, -1 }, /* 0x60 */
    { "Fn_calc_unit_1", -1, -1 }, /* 0x61 */
    { "Fn_calc_unit_hara", 9, 0 }, /* 0x62 */
    { "Fn_get_loc_pos", 7, 3 }, /* 0x63 */
    { "Fn_2d_coli_put", -1, -1 }, /* 0x64 */
    { "Fn_2d_coli_coli", -1, -1 }, /* 0x65 */
    { "Fn_2d_coli_get", -1, -1 }, /* 0x66 */
    { "Fn_st_glb_mat", 1, 0 }, /* 0x67 */
    { "Fn_ld_glb_mat", -1, -1 }, /* 0x68 */
    { "Fn_mul_mot_yrot", 2, 0 }, /* 0x69 */
    { "Fn_glo_to_loc", 3, 3 }, /* 0x6a */
    { "Fn_calc_unit_2_fast", 17, 1 }, /* 0x6b */
    { "Fn_x_rot_e", 0, 0 }, /* 0x6c */
    { "Fn_y_rot_e", 0, 0 }, /* 0x6d */
    { "Fn_z_rot_e", 0, 0 }, /* 0x6e */
    { "Fn_trans_e", 0, 0 }, /* 0x6f */
};

#define TGP_COMMAND_COUNT (sizeof(tgp_commands) / sizeof(tgp_commands[0]))

int vf2_tgp_command_payload_words(uint32_t opcode)
{
    return opcode < TGP_COMMAND_COUNT ? tgp_commands[opcode].args : -1;
}

int vf2_tgp_command_reply_words(uint32_t opcode)
{
    return opcode < TGP_COMMAND_COUNT ? tgp_commands[opcode].replies : -1;
}

const char *vf2_tgp_command_name(uint32_t opcode)
{
    return opcode < TGP_COMMAND_COUNT ? tgp_commands[opcode].name : NULL;
}

size_t vf2_tgp_next_command(
    const uint32_t *words,
    size_t count,
    size_t pos,
    vf2_tgp_command *cmd
)
{
    uint32_t opcode = 0u;
    int fixed = 0;
    size_t payload = 0u;

    if (words == NULL || cmd == NULL || pos >= count ||
        !vf2_tgp_is_command_header(words[pos])) {
        return 0u;
    }
    opcode = vf2_tgp_command_opcode(words[pos]);
    fixed = vf2_tgp_command_payload_words(opcode);
    if (fixed >= 0) {
        payload = (size_t)fixed;
        if (pos + 1u + payload > count) {
            return 0u; /* truncated */
        }
        cmd->length_verified = 1;
    } else {
        /* header-delimited: payload runs until the next header */
        size_t j = pos + 1u;
        while (j < count && !vf2_tgp_is_command_header(words[j])) {
            ++j;
        }
        payload = j - (pos + 1u);
        cmd->length_verified = 0;
    }
    cmd->opcode = opcode;
    cmd->header_index = pos;
    cmd->payload_index = pos + 1u;
    cmd->payload_count = payload;
    return pos + 1u + payload;
}

static vf2_status geometry_count_words(
    const uint32_t *words,
    size_t word_count,
    size_t *command_words, int ring
)
{
    const uint32_t opcode = (words[0] >> 23u) & UINT32_C(0x1f);
    size_t required = 1u;
    size_t count = 0u;

    switch (opcode) {
    case 0x00u:
    case 0x0fu:
    case 0x1fu:
        break;
    case 0x11u:
        if (!ring) return VF2_ERROR_UNSUPPORTED;
        /* fall through */
    case 0x01u:
        required = 5u;
        break;
    case 0x12u:
        if (!ring) return VF2_ERROR_UNSUPPORTED;
        /* fall through */
    case 0x02u:
        required = 9u;
        if (word_count < required) {
            return VF2_ERROR_OUT_OF_BOUNDS;
        }
        for (;;) {
            const uint32_t attribute = words[required++];
            if ((attribute & UINT32_C(3)) == 0u) {
                break;
            }
            if (word_count - required < 5u) {
                return VF2_ERROR_OUT_OF_BOUNDS;
            }
            required += 5u;
            if ((attribute & UINT32_C(1)) != 0u) {
                if (word_count - required < 3u) {
                    return VF2_ERROR_OUT_OF_BOUNDS;
                }
                required += 3u;
            }
        }
        break;
    case 0x13u:
        if (!ring) return VF2_ERROR_UNSUPPORTED;
        /* fall through */
    case 0x03u:
        required = 7u;
        break;
    case 0x04u:
    case 0x05u:
    case 0x15u:
        required = 3u;
        if (word_count < required) {
            return VF2_ERROR_OUT_OF_BOUNDS;
        }
        count = (size_t)words[2];
        if (count > SIZE_MAX - required) {
            return VF2_ERROR_OUT_OF_BOUNDS;
        }
        required += count;
        break;
    case 0x06u:
        required = 3u;
        if (word_count < required) {
            return VF2_ERROR_OUT_OF_BOUNDS;
        }
        count = (size_t)words[2];
        if (count > (SIZE_MAX - required) / 2u) {
            return VF2_ERROR_OUT_OF_BOUNDS;
        }
        required += count * 2u;
        break;
    case 0x07u:
    case 0x08u:
    case 0x10u:
    case 0x16u:
    case 0x17u:
    case 0x18u:
        required = 2u;
        break;
    case 0x19u: required = ring ? 3u : 2u; break;
    case 0x1au:
    case 0x1cu: required = ring ? 4u : 2u; break;
    case 0x1bu: required = ring ? 13u : 2u;
        break;
    case 0x09u:
        required = 3u;
        break;
    case 0x0au:
        required = 4u;
        break;
    case 0x0bu:
        required = 13u;
        break;
    case 0x0cu:
        required = 4u;
        break;
    case 0x0du:
        required = 3u;
        break;
    case 0x14u:
        required = 3u;
        if (word_count < required) {
            return VF2_ERROR_OUT_OF_BOUNDS;
        }
        count = (size_t)words[2];
        if (count > SIZE_MAX - required) {
            return VF2_ERROR_OUT_OF_BOUNDS;
        }
        required += count;
        break;
    case 0x0eu:
        if (!ring) return VF2_ERROR_UNSUPPORTED;
        required = 34u;
        if (word_count < required) return VF2_ERROR_OUT_OF_BOUNDS;
        count = (size_t)words[33];
        if (count > (word_count - required) / 3u) return VF2_ERROR_OUT_OF_BOUNDS;
        required += count * 3u;
        break;
    case 0x1du:
        if (!ring) return VF2_ERROR_UNSUPPORTED;
        required = 3u;
        if (word_count < required) return VF2_ERROR_OUT_OF_BOUNDS;
        count = (size_t)words[2];
        if (count > (word_count - required) / 3u) return VF2_ERROR_OUT_OF_BOUNDS;
        required += count * 3u;
        break;
    case 0x1eu:
        if (!ring) return VF2_ERROR_UNSUPPORTED;
        required = 2u;
        break;
    default:
        return VF2_ERROR_UNSUPPORTED;
    }
    if (required > word_count) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    *command_words = required;
    return VF2_OK;
}

vf2_status vf2_tgp_geometry_command_words(
    const uint32_t *words,
    size_t word_count,
    size_t *command_words
)
{
    if (words == NULL || command_words == NULL || word_count == 0u) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    if ((words[0] & UINT32_C(0x80000000)) != 0u) {
        return VF2_ERROR_UNSUPPORTED;
    }
    return geometry_count_words(words, word_count, command_words, 0);
}

vf2_status vf2_tgp_scan_geometry_stream(
    const uint32_t *words,
    size_t word_count,
    vf2_tgp_geometry_stream_report *report
)
{
    vf2_tgp_geometry_stream_report local = {0};

    if (words == NULL || report == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    while (local.words_consumed < word_count) {
        const size_t remaining = word_count - local.words_consumed;
        const uint32_t opcode = words[local.words_consumed];
        const uint32_t command_class = (opcode >> 23u) & UINT32_C(0x1f);
        size_t command_words = 0u;
        vf2_status status = vf2_tgp_geometry_command_words(
            words + local.words_consumed,
            remaining,
            &command_words
        );
        if (status != VF2_OK) {
            return status;
        }
        local.words_consumed += command_words;
        ++local.commands;
        if (command_words > local.max_command_words) {
            local.max_command_words = command_words;
        }
        if (command_class == 0x01u) {
            ++local.object_commands;
        } else if (command_class == 0x02u) {
            ++local.direct_commands;
        } else if (command_class == 0x05u || command_class == 0x15u) {
            ++local.polygon_data_commands;
            local.polygon_data_words += command_words - 3u;
        }
        if (command_class == 0x0fu || command_class == 0x1fu) {
            local.ended = 1;
            break;
        }
    }
    *report = local;
    return VF2_OK;
}

static float geometry_float(uint32_t bits)
{
    float value = 0.0f;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

typedef struct vf2_tgp_geometry_source {
    const vf2_tgp *tgp;
    const uint32_t *ram;
    uint32_t base;
    int polygon_rom;
} vf2_tgp_geometry_source;

static vf2_status geometry_source_read(
    const vf2_tgp_geometry_source *source,
    uint32_t offset,
    uint32_t *value
)
{
    if (source == NULL || value == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    if (source->polygon_rom != 0) {
        return vf2_tgp_read_polygon_word(
            source->tgp, source->base + offset, value
        );
    }
    if (source->ram == NULL ||
        source->base >= VF2_TGP_POLYGON_RAM_WORD_COUNT ||
        offset >= VF2_TGP_POLYGON_RAM_WORD_COUNT - source->base) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    *value = source->ram[source->base + offset];
    return VF2_OK;
}

static vf2_tgp_vertex geometry_transform_point(
    const vf2_tgp *tgp,
    vf2_tgp_vertex point
)
{
    const vf2_tgp_matrix *matrix = &tgp->geometry_matrix;
    vf2_tgp_vertex result;

    result.x = (matrix->values[0] * point.x +
                matrix->values[4] * point.y +
                matrix->values[8] * point.z +
                matrix->values[12] * point.w) * tgp->geometry_focus_x;
    result.y = (matrix->values[1] * point.x +
                matrix->values[5] * point.y +
                matrix->values[9] * point.z +
                matrix->values[13] * point.w) * tgp->geometry_focus_y;
    result.z = matrix->values[2] * point.x +
               matrix->values[6] * point.y +
               matrix->values[10] * point.z +
               matrix->values[14] * point.w;
    result.w = matrix->values[3] * point.x +
               matrix->values[7] * point.y +
               matrix->values[11] * point.z +
               matrix->values[15] * point.w;
    return result;
}

typedef struct geometry_material {
    const vf2_tgp_materials *memory;
    vf2_texture_header header;
    float u[4], v[4];
    uint32_t shades[128];
    int checker;
} geometry_material;

static uint16_t geometry_word16(const uint8_t *data, size_t bytes, size_t word)
{
    if (!data || word >= bytes / 2u) return 0u;
    return (uint16_t)(data[word * 2u] | ((uint16_t)data[word * 2u + 1u] << 8u));
}

static int geometry_texture_word(const vf2_tgp_materials *m, uint32_t ptr, uint16_t *value)
{
    if (ptr & 0x800000u) {
        *value = m->parameter_ram[ptr & 0xffffu];
        return 1;
    }
    const size_t words = m->texture_rom_size / 2u;
    if (!m->texture_rom || words == 0u) return 0;
    *value = geometry_word16(m->texture_rom, m->texture_rom_size, (ptr & 0x7fffffu) % words);
    return 1;
}

static uint32_t geometry_monitor_gamma(uint32_t value)
{
    return value > 64u ? (value - 64u) * 255u / 191u : 0u;
}

static uint32_t geometry_color(const vf2_tgp_materials *m, uint16_t bgr, uint32_t shade)
{
    uint32_t rgb = 0xff000000u;
    for (unsigned channel = 0u; channel < 3u; ++channel) {
        const uint32_t value = ((uint32_t)bgr >> (5u * channel)) & 31u;
        const uint16_t color = geometry_word16(m->translation, m->translation_size,
                                              channel * 0x2000u + value * 0x100u + shade);
        const uint32_t output = geometry_monitor_gamma(color & 0xffu);
        rgb |= output << (16u - 8u * channel);
    }
    return rgb;
}

static void geometry_normal_state(const vf2_tgp *tgp, const float *normal,
                                  vf2_tgp_vertex point, float transformed[3],
                                  float *facing)
{
    const float *a = tgp->geometry_matrix.values;
    transformed[0] = a[0] * normal[0] + a[4] * normal[1] + a[8] * normal[2];
    transformed[1] = a[1] * normal[0] + a[5] * normal[1] + a[9] * normal[2];
    transformed[2] = a[2] * normal[0] + a[6] * normal[1] + a[10] * normal[2];
    const float px = a[0] * point.x + a[4] * point.y + a[8] * point.z + a[12];
    const float py = a[1] * point.x + a[5] * point.y + a[9] * point.z + a[13];
    const float pz = a[2] * point.x + a[6] * point.y + a[10] * point.z + a[14];
    *facing = transformed[0] * px + transformed[1] * py + transformed[2] * pz;
}

static unsigned geometry_light(const vf2_tgp *tgp, uint32_t attr,
                               const float *normal, float facing)
{
    const unsigned index = (attr >> 18u) & 31u;
    const vf2_tgp_materials *m = tgp->materials;
    /* A checkpoint starts after earlier display lists; until a new
     * parameter is observed, show the material under full illumination. */
    if (!(m->lighting_loaded & (1u << index))) return 255u;
    const uint32_t parameter = m->lighting[index];
    const float light = normal[0] * m->light[0] +
                        normal[1] * m->light[1] +
                        normal[2] * m->light[2];
    const float diffuse = light * facing < 0.0f ? 0.0f : fabsf(light);
    const float level = diffuse * (float)(parameter & 255u) + (float)((parameter >> 8u) & 255u);
    return isfinite(level) ? (unsigned)fminf(255.0f, fmaxf(0.0f, level)) : 0u;
}

static int geometry_load_material(vf2_tgp *tgp, geometry_material *out,
                                  uint32_t uv, uint32_t th, unsigned count,
                                  uint32_t attr, const float *normal, float facing)
{
    const vf2_tgp_materials *m = tgp->materials;
    uint16_t words[4];
    out->memory = m;
    if (!m || !m->palette || !m->translation || !m->luma) return 0;
    for (unsigned i = 0u; i < 4u; ++i)
        if (!geometry_texture_word(m, th + i, &words[i])) return 0;
    vf2_texture_header_decode(words, &out->header);
    out->checker = (words[0] & 0x8000u) != 0u;
    if ((out->header.renderer & 2u) &&
        (!m->sheet[out->header.sheet] || m->sheet_size[out->header.sheet] == 0u))
        return 0;
    const unsigned lighting = geometry_light(tgp, attr, normal, facing);
    const uint16_t color = geometry_word16(m->palette, m->palette_size,
                                          out->header.color_base + 0x1000u);
    const unsigned shades = (out->header.renderer & 2u) ? 128u : 1u;
    for (unsigned i = 0u; i < shades; ++i) {
        size_t address = ((out->header.luma_base + i) & 0x7fffu) * 4u;
        uint32_t shade = lighting >> 2u;
        if ((out->header.renderer & 2u) && address < m->luma_size)
            shade = ((uint32_t)m->luma[address] * lighting) >> 8u;
        out->shades[i] = geometry_color(m, color, shade < 64u ? shade : 63u);
    }
    /* Hardware point order is the old second point, old first point,
     * first new point, second new point. */
    static const unsigned order[4] = {1u, 0u, 2u, 3u};
    for (unsigned i = 0u; i < count; ++i) {
        uint16_t x, y;
        if (!geometry_texture_word(m, uv + i * 2u, &y) ||
            !geometry_texture_word(m, uv + i * 2u + 1u, &x)) return 0;
        out->u[order[i]] = vf2_texture_uv_texels(x);
        out->v[order[i]] = vf2_texture_uv_texels(y);
    }
    return 1;
}

typedef struct geometry_uv_point {
    float x, y, z, u, v;
} geometry_uv_point;

static geometry_uv_point geometry_near_intersect(geometry_uv_point a, geometry_uv_point b)
{
    const float t = (0.001f - a.z) / (b.z - a.z);
    return (geometry_uv_point){a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), 0.001f,
                               a.u + t * (b.u - a.u), a.v + t * (b.v - a.v)};
}

typedef struct geometry_texel_axis {
    uint32_t lo, hi;
    float mix;
} geometry_texel_axis;

static geometry_texel_axis geometry_filter_axis(float at, uint32_t span, int mirror, int wrap)
{
    if (mirror) {
        const float period = (float)(span * 2u);
        at = fmodf(at, period);
        if (at < 0.0f) at += period;
        if (at >= (float)span) at = period - at;
    }
    const float left = floorf(at - 0.5f);
    const uint32_t mask = span - 1u;
    geometry_texel_axis axis = {(uint32_t)(int32_t)left & mask, 0u, at - 0.5f - left};
    axis.hi = (axis.lo + 1u) & mask;
    if (!wrap && axis.hi == 0u) {
        if (axis.mix >= 0.5f) axis.lo = 0u;
        else axis.hi = axis.lo;
    }
    return axis;
}

static int geometry_sample_material(const geometry_material *mat, float u, float v)
{
    const vf2_texture_header *h = &mat->header;
    const geometry_texel_axis x = geometry_filter_axis(u, h->tex_width, h->mirror_x, h->wrap_x);
    const geometry_texel_axis y = geometry_filter_axis(v, h->tex_height, h->mirror_y, h->wrap_y);
    const uint32_t xs[2] = {x.lo, x.hi}, ys[2] = {y.lo, y.hi};
    const float xw[2] = {1.0f - x.mix, x.mix}, yw[2] = {1.0f - y.mix, y.mix};
    const uint8_t *const sheet = mat->memory->sheet[h->sheet];
    const size_t bytes = mat->memory->sheet_size[h->sheet];
    const int cutout = (h->renderer & 1u) != 0u;
    float luma = 0.0f, alpha = 0.0f;
    for (unsigned j = 0u; j < 2u; ++j)
        for (unsigned i = 0u; i < 2u; ++i) {
            const uint8_t pen = vf2_texture_sheet_texel(sheet, bytes,
                (h->tex_x + xs[i]) & 2047u, (h->tex_y + ys[j]) & 1023u);
            if (!cutout || pen != 15u) {
                const float weight = xw[i] * yw[j];
                luma += (float)(pen * 8u) * weight;
                alpha += weight;
            }
        }
    if (cutout && alpha < 0.5f) return -1;
    if (cutout) luma /= alpha;
    return (int)fminf(127.0f, luma);
}

static void geometry_fill_material(vf2_tgp *tgp, vf2_platform *platform,
                                   const geometry_uv_point p[3], const geometry_material *mat,
                                   vf2_tgp_geometry_stream_report *report)
{
    const vf2_texture_header *h = &mat->header;
    const int textured = (h->renderer & 2u) != 0u;
    const int cutout = (h->renderer & 1u) != 0u;
    if (!textured && cutout) return;
    float x[3], y[3], iz[3], u[3], v[3];
    for (unsigned i = 0u; i < 3u; ++i) {
        iz[i] = 1.0f / p[i].z;
        x[i] = tgp->geometry_center_x + p[i].x * iz[i];
        y[i] = (float)platform->height - tgp->geometry_center_y + 130.0f - p[i].y * iz[i];
        if (!isfinite(x[i]) || !isfinite(y[i])) return;
        u[i] = p[i].u * iz[i];
        v[i] = p[i].v * iz[i];
    }
    const float det = (y[1] - y[2]) * (x[0] - x[2]) + (x[2] - x[1]) * (y[0] - y[2]);
    if (fabsf(det) < 1.0e-7f || !isfinite(det)) return;
    const float minx = fmaxf(0.0f, floorf(fminf(x[0], fminf(x[1], x[2]))));
    const float miny = fmaxf(0.0f, floorf(fminf(y[0], fminf(y[1], y[2]))));
    const float maxx = fminf((float)platform->width - 1.0f, ceilf(fmaxf(x[0], fmaxf(x[1], x[2]))));
    const float maxy = fminf((float)platform->height - 1.0f, ceilf(fmaxf(y[0], fmaxf(y[1], y[2]))));
    if (minx > maxx || miny > maxy) return;
    const float invdet = 1.0f / det;
    for (uint32_t sy = (uint32_t)miny; sy <= (uint32_t)maxy; ++sy) {
        const float dy = (float)sy + 0.5f - y[2];
        for (uint32_t sx = (uint32_t)minx; sx <= (uint32_t)maxx; ++sx) {
            if (mat->checker && ((sx ^ sy) & 1u) == 0u) continue;
            const float dx = (float)sx + 0.5f - x[2];
            const float a = ((y[1] - y[2]) * dx + (x[2] - x[1]) * dy) * invdet;
            const float b = ((y[2] - y[0]) * dx + (x[0] - x[2]) * dy) * invdet;
            const float c = 1.0f - a - b;
            if (a < 0.0f || b < 0.0f || c < 0.0f) continue;
            const float depth = 1.0f / (a * iz[0] + b * iz[1] + c * iz[2]);
            const size_t pixel = (size_t)sy * platform->width + sx;
            if (!isfinite(depth) || depth >= platform->depth[pixel]) continue;
            int shade = 0;
            if (textured) {
                const float tu = (a * u[0] + b * u[1] + c * u[2]) * depth;
                const float tv = (a * v[0] + b * v[1] + c * v[2]) * depth;
                if (!isfinite(tu) || !isfinite(tv)) continue;
                shade = geometry_sample_material(mat, tu, tv);
                if (shade < 0) continue;
            }
            platform->depth[pixel] = depth;
            platform->pixels[pixel] = mat->shades[shade];
        }
    }
    ++report->rendered_triangles;
    ++report->material_triangles;
}

static void geometry_draw_material(vf2_tgp *tgp, vf2_platform *platform,
                                   const vf2_tgp_vertex *points, unsigned count,
                                   const geometry_material *material,
                                   vf2_tgp_geometry_stream_report *report)
{
    geometry_uv_point transformed[4];
    for (unsigned i = 0u; i < count; ++i) {
        const vf2_tgp_vertex v = geometry_transform_point(tgp, points[i]);
        if (!isfinite(v.x) || !isfinite(v.y) || !isfinite(v.z)) return;
        transformed[i] = (geometry_uv_point){v.x, v.y, v.z, material->u[i], material->v[i]};
    }
    const unsigned tris = count - 2u;
    for (unsigned i = 0u; i < tris; ++i) {
        const geometry_uv_point p[3] = {transformed[0],
            transformed[i == 0u ? 1u : 3u], transformed[count == 3u || i != 0u ? 2u : 3u]};
        geometry_uv_point clipped[4];
        unsigned n = 0u;
        for (unsigned j = 0u; j < 3u; ++j) {
            const geometry_uv_point a = p[j], b = p[(j + 1u) % 3u];
            const int inside_a = a.z >= 0.001f, inside_b = b.z >= 0.001f;
            if (inside_a) clipped[n++] = a;
            if (inside_a != inside_b) clipped[n++] = geometry_near_intersect(a, b);
        }
        for (unsigned j = 1u; j + 1u < n; ++j) {
            const geometry_uv_point triangle[3] = {clipped[0], clipped[j], clipped[j + 1u]};
            geometry_fill_material(tgp, platform, triangle, material, report);
        }
    }
}

static vf2_status geometry_render_screen(vf2_tgp *tgp, vf2_platform *platform,
                                         const vf2_tgp_vertex *points, size_t count,
                                         uint32_t color, vf2_tgp_geometry_stream_report *report)
{
    int32_t x[4], y[4];
    for (size_t i = 0u; i < count; ++i) {
        const vf2_tgp_vertex p = points[i];
        if (!isfinite(p.z) || p.z < 0.0001f) return VF2_OK;
        const float sx = tgp->geometry_center_x + p.x / p.z;
        const float sy = (float)platform->height - tgp->geometry_center_y + 130.0f - p.y / p.z;
        /* Bound before integer conversion and edge-product arithmetic. */
        if (!isfinite(sx) || !isfinite(sy) || fabsf(sx) > 1048576.0f ||
            fabsf(sy) > 1048576.0f) return VF2_OK;
        x[i] = (int32_t)sx;
        y[i] = (int32_t)sy;
    }
    vf2_status st = vf2_platform_fill_triangle_depth(platform,
                        x[0], y[0], points[0].z, x[1], y[1], points[1].z,
                        x[2], y[2], points[2].z, color);
    if (st != VF2_OK) return st;
    ++report->rendered_triangles;
    if (count == 4u) {
        st = vf2_platform_fill_triangle_depth(platform,
                 x[1], y[1], points[1].z, x[2], y[2], points[2].z,
                 x[3], y[3], points[3].z, color);
        if (st == VF2_OK) ++report->rendered_triangles;
    }
    return st;
}

static vf2_status geometry_render_polygon(
    vf2_tgp *tgp,
    vf2_platform *platform,
    const vf2_tgp_vertex *points,
    size_t point_count,
    uint32_t color,
    vf2_tgp_geometry_stream_report *report
)
{
    vf2_tgp_matrix identity;
    vf2_tgp_vertex transformed[4];
    size_t index = 0u;
    vf2_status status = VF2_OK;

    if (point_count != 3u && point_count != 4u) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    vf2_tgp_matrix_identity(&identity);
    for (index = 0u; index < point_count; ++index) {
        transformed[index] = geometry_transform_point(tgp, points[index]);
    }
    if (tgp->geometry_screen_projection)
        return geometry_render_screen(tgp, platform, transformed, point_count, color, report);
    status = vf2_tgp_render_triangle(
        platform, &identity, transformed, color
    );
    if (status != VF2_OK) {
        return status;
    }
    ++report->rendered_triangles;
    if (point_count == 4u) {
        vf2_tgp_vertex second[3] = {
            transformed[0], transformed[2], transformed[3]
        };
        status = vf2_tgp_render_triangle(
            platform, &identity, second, color
        );
        if (status != VF2_OK) {
            return status;
        }
        ++report->rendered_triangles;
    }
    return VF2_OK;
}

static vf2_tgp_vertex geometry_read_point_words(
    const uint32_t *words,
    size_t offset
)
{
    vf2_tgp_vertex point;

    point.x = geometry_float(words[offset]);
    point.y = geometry_float(words[offset + 1u]);
    point.z = geometry_float(words[offset + 2u]);
    point.w = 1.0f;
    return point;
}

static vf2_status geometry_execute_direct(
    vf2_tgp *tgp,
    const uint32_t *words,
    size_t command_words,
    vf2_platform *platform,
    uint32_t color,
    vf2_tgp_geometry_stream_report *report
)
{
    vf2_tgp_vertex p0;
    vf2_tgp_vertex p1;
    size_t offset = 9u;

    p0 = geometry_read_point_words(words, 3u);
    p1 = geometry_read_point_words(words, 6u);
    while (offset < command_words) {
        const uint32_t attribute = words[offset++];
        vf2_tgp_vertex points[4];
        size_t point_count = 0u;
        vf2_status status = VF2_OK;

        if ((attribute & UINT32_C(3)) == 0u) {
            break;
        }
        if (offset + 5u > command_words) {
            return VF2_ERROR_OUT_OF_BOUNDS;
        }
        offset += 2u;
        points[0] = p0;
        points[1] = p1;
        points[2] = geometry_read_point_words(words, offset);
        offset += 3u;
        point_count = 3u;
        if ((attribute & UINT32_C(1)) != 0u) {
            if (offset + 3u > command_words) {
                return VF2_ERROR_OUT_OF_BOUNDS;
            }
            points[3] = geometry_read_point_words(words, offset);
            offset += 3u;
            point_count = 4u;
        }
        status = geometry_render_polygon(
            tgp, platform, points, point_count, color, report
        );
        if (status != VF2_OK) {
            return status;
        }
        ++report->object_links;
        switch ((attribute >> 8u) & UINT32_C(3)) {
        case 0u:
        case 2u:
            p0 = points[2];
            p1 = point_count == 4u ? points[3] : points[2];
            break;
        case 1u:
            p1 = points[2];
            break;
        case 3u:
            p0 = point_count == 4u ? points[3] : points[2];
            break;
        }
    }
    return VF2_OK;
}

static vf2_status geometry_execute_object(
    vf2_tgp *tgp,
    const vf2_tgp_geometry_source *source,
    uint32_t link_count, uint32_t uv, uint32_t th,
    vf2_platform *platform,
    uint32_t color,
    vf2_tgp_geometry_stream_report *report
)
{
    vf2_tgp_vertex p0;
    vf2_tgp_vertex p1;
    uint32_t offset = 0u;
    uint32_t link_limit = link_count == 0u ? UINT32_C(0xfffff) : link_count;
    vf2_status status = VF2_OK;
    uint32_t value = 0u;

    status = geometry_source_read(source, offset++, &value);
    if (status != VF2_OK) {
        return status;
    }
    p0.x = geometry_float(value);
    status = geometry_source_read(source, offset++, &value);
    if (status != VF2_OK) {
        return status;
    }
    p0.y = geometry_float(value);
    status = geometry_source_read(source, offset++, &value);
    if (status != VF2_OK) {
        return status;
    }
    p0.z = geometry_float(value);
    p0.w = 1.0f;
    status = geometry_source_read(source, offset++, &value);
    if (status != VF2_OK) {
        return status;
    }
    p1.x = geometry_float(value);
    status = geometry_source_read(source, offset++, &value);
    if (status != VF2_OK) {
        return status;
    }
    p1.y = geometry_float(value);
    status = geometry_source_read(source, offset++, &value);
    if (status != VF2_OK) {
        return status;
    }
    p1.z = geometry_float(value);
    p1.w = 1.0f;

    for (uint32_t link = 0u; link < link_limit; ++link) {
        uint32_t attribute = 0u;
        vf2_tgp_vertex points[4];
        size_t point_count = 3u;
        float normal[3] = {0.0f, 0.0f, 0.0f};

        status = geometry_source_read(source, offset++, &attribute);
        if (status != VF2_OK) {
            return status;
        }
        if (!(attribute & 3u) || (tgp->geometry_screen_projection && attribute == 0x00040401u))
            break;
        if (tgp->geometry_screen_projection || (tgp->geometry_mode & 3u) < 2u) {
            for (unsigned component = 0u; component < 3u; ++component) {
                status = geometry_source_read(source, offset++, &value);
                if (status != VF2_OK) return status;
                normal[component] = geometry_float(value);
            }
        }
        points[0] = p0;
        points[1] = p1;
        for (size_t component = 0u; component < 3u; ++component) {
            status = geometry_source_read(source, offset++, &value);
            if (status != VF2_OK) {
                return status;
            }
            if (component == 0u) {
                points[2].x = geometry_float(value);
            } else if (component == 1u) {
                points[2].y = geometry_float(value);
            } else {
                points[2].z = geometry_float(value);
            }
        }
        points[2].w = 1.0f;
        if ((attribute & UINT32_C(1)) != 0u) {
            point_count = 4u;
            for (size_t component = 0u; component < 3u; ++component) {
                status = geometry_source_read(source, offset++, &value);
                if (status != VF2_OK) {
                    return status;
                }
                if (component == 0u) {
                    points[3].x = geometry_float(value);
                } else if (component == 1u) {
                    points[3].y = geometry_float(value);
                } else {
                    points[3].z = geometry_float(value);
                }
            }
            points[3].w = 1.0f;
        } else if (tgp->geometry_screen_projection) {
            /* The unused fourth vertex still occupies three words on the bus. */
            offset += 3u;
        }
        if (!tgp->geometry_screen_projection || ((attribute >> 8u) & 3u) != 0u) {
            int consumed = 0;
            if (tgp->geometry_screen_projection && tgp->materials) {
                float facing = 0.0f, transformed[3];
                geometry_material material;
                geometry_normal_state(tgp, normal, points[2], transformed, &facing);
                if (!(attribute & (1u << 17u)) && facing < 0.0f) {
                    consumed = 1;
                } else if (geometry_load_material(tgp, &material, uv, th, (unsigned)point_count,
                                                  attribute, transformed, facing)) {
                    geometry_draw_material(tgp, platform, points, (unsigned)point_count, &material, report);
                    consumed = 1;
                }
            }
            if (!consumed) {
                status = geometry_render_polygon(tgp, platform, points, point_count, color, report);
                if (status != VF2_OK) return status;
            }
        }
        if (tgp->geometry_screen_projection && tgp->materials) {
            uv += (uint32_t)point_count * 2u;
            th += (uint32_t)vf2_texture_header_advance_words(attribute);
        }
        ++report->object_links;
        switch ((attribute >> 8u) & UINT32_C(3)) {
        case 0u:
        case 2u:
            p0 = points[2];
            p1 = point_count == 4u ? points[3] : points[2];
            break;
        case 1u:
            p1 = points[2];
            break;
        case 3u:
            p0 = point_count == 4u ? points[3] : points[2];
            break;
        }
    }
    return VF2_OK;
}

static void geometry_write_matrix(vf2_tgp *tgp, const uint32_t *words)
{
    vf2_tgp_matrix *matrix = &tgp->geometry_matrix;

    matrix->values[0] = geometry_float(words[1]);
    matrix->values[4] = geometry_float(words[4]);
    matrix->values[8] = geometry_float(words[7]);
    matrix->values[12] = geometry_float(words[10]);
    matrix->values[1] = geometry_float(words[2]);
    matrix->values[5] = geometry_float(words[5]);
    matrix->values[9] = geometry_float(words[8]);
    matrix->values[13] = geometry_float(words[11]);
    matrix->values[2] = geometry_float(words[3]);
    matrix->values[6] = geometry_float(words[6]);
    matrix->values[10] = geometry_float(words[9]);
    matrix->values[14] = geometry_float(words[12]);
    matrix->values[3] = 0.0f;
    matrix->values[7] = 0.0f;
    matrix->values[11] = 0.0f;
    matrix->values[15] = 1.0f;
}

vf2_status vf2_tgp_execute_geometry_stream(
    vf2_tgp *tgp,
    const uint32_t *words,
    size_t word_count,
    vf2_platform *platform,
    uint32_t color,
    vf2_tgp_geometry_stream_report *report
)
{
    vf2_tgp_geometry_stream_report local = {0};

    if (tgp == NULL || words == NULL || platform == NULL ||
        report == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    while (local.words_consumed < word_count) {
        const size_t remaining = word_count - local.words_consumed;
        const uint32_t *command = words + local.words_consumed;
        const uint32_t command_class =
            (command[0] >> 23u) & UINT32_C(0x1f);
        size_t command_words = 0u;
        vf2_status status = vf2_tgp_geometry_command_words(
            command, remaining, &command_words
        );

        if (status != VF2_OK) {
            return status;
        }
        switch (command_class) {
        case 0x01u: {
            vf2_tgp_geometry_source source;
            const uint32_t object_address = command[3];

            source.tgp = tgp;
            source.polygon_rom =
                (object_address & UINT32_C(0x00800000)) != 0u;
            source.base = source.polygon_rom != 0
                ? object_address & UINT32_C(0x7fffff)
                : object_address & UINT32_C(0x7fff);
            source.ram = source.polygon_rom != 0 ? NULL :
                ((object_address & UINT32_C(0x01000000)) != 0u
                    ? tgp->polygon_ram1 : tgp->polygon_ram0);
            status = geometry_execute_object(
                tgp, &source, command[4], command[1], command[2], platform, color, &local
            );
            if (status != VF2_OK) {
                return status;
            }
            ++local.object_commands;
            break;
        }
        case 0x02u:
            status = geometry_execute_direct(
                tgp, command, command_words, platform, color, &local
            );
            if (status != VF2_OK) {
                return status;
            }
            ++local.direct_commands;
            break;
        case 0x05u:
        case 0x15u: {
            const uint32_t address = command[1];
            const uint32_t count = command[2];
            uint32_t *destination =
                (address & UINT32_C(0x01000000)) != 0u
                    ? tgp->polygon_ram1 : tgp->polygon_ram0;
            const uint32_t index = address & UINT32_C(0x7fff);

            if (count > VF2_TGP_POLYGON_RAM_WORD_COUNT - index) {
                return VF2_ERROR_OUT_OF_BOUNDS;
            }
            memcpy(destination + index, command + 3u,
                   (size_t)count * sizeof(uint32_t));
            ++local.polygon_data_commands;
            local.polygon_data_words += count;
            break;
        }
        case 0x07u:
            tgp->geometry_mode = command[1];
            break;
        case 0x09u:
            tgp->geometry_focus_x = geometry_float(command[1]);
            tgp->geometry_focus_y = geometry_float(command[2]);
            break;
        case 0x0bu:
            geometry_write_matrix(tgp, command);
            break;
        case 0x0cu:
            tgp->geometry_matrix.values[12] = geometry_float(command[1]);
            tgp->geometry_matrix.values[13] = geometry_float(command[2]);
            tgp->geometry_matrix.values[14] = geometry_float(command[3]);
            break;
        default:
            break;
        }
        local.words_consumed += command_words;
        ++local.commands;
        if (command_words > local.max_command_words) {
            local.max_command_words = command_words;
        }
        if (command_class == 0x0fu || command_class == 0x1fu) {
            local.ended = 1;
            break;
        }
    }
    *report = local;
    return VF2_OK;
}

/* Execute the real RAM9 display list, whose jump words can splice an
 * object list into the current scene. Math FIFO words are not geometry. */
vf2_status vf2_tgp_execute_geometry_ring(vf2_tgp *tgp, const uint32_t *ring,
                                         size_t words, uint32_t start,
                                         vf2_platform *platform, uint32_t color,
                                         vf2_tgp_geometry_stream_report *report)
{
    vf2_tgp_geometry_stream_report total = {0};
    size_t index = (start & 0x1ffffu) >> 2u;
    if (!tgp || !ring || words != 0x8000u || !platform || !report ||
        !platform->frame_open || !platform->depth)
        return VF2_ERROR_INVALID_ARGUMENT;
    /* The software platform defaults to normalized depth; the geometriser
     * compares positive distances in world units. */
    for (size_t i = 0u; i < platform->pixel_count; ++i) platform->depth[i] = FLT_MAX;
    tgp->geometry_screen_projection = 1;
    tgp->geometry_center_x = (float)platform->width * 0.5f;
    tgp->geometry_center_y = (float)platform->height * 0.5f;
    for (size_t guard = 0u; guard < words; ++guard) {
        const uint32_t word = ring[index];
        const uint32_t op = (word >> 23u) & 31u;
        size_t used = 0u;
        if (word & 0x80000000u) {
            index = (word & 0x1ffffu) >> 2u;
            continue;
        }
        vf2_status st = geometry_count_words(ring + index, words - index, &used, 1);
        if (st != VF2_OK) { tgp->geometry_screen_projection = 0; *report = total; return st; }
        if (op == 0x0fu || op == 0x1fu) {
            total.ended = 1;
            break;
        }
        if (tgp->materials) {
            vf2_tgp_materials *const m = tgp->materials;
            if (op == 0x0au || op == 0x1au) {
                for (unsigned i = 0u; i < 3u; ++i)
                    m->light[i] = geometry_float(ring[index + 1u + i]);
            } else if (op == 0x06u) {
                uint32_t slot = (ring[index + 1u] >> 2u) & 31u;
                for (uint32_t i = 0u; i < ring[index + 2u]; ++i) {
                    m->lighting[slot] = ring[index + 3u + i * 2u];
                    m->lighting_loaded |= 1u << slot;
                    slot = (slot + 1u) & 31u;
                }
            } else if (op == 0x04u && (ring[index + 1u] & 0x800000u)) {
                uint32_t slot = ring[index + 1u] & 0xffffu;
                for (uint32_t i = 0u; i < ring[index + 2u]; ++i)
                    m->parameter_ram[(slot + i) & 0xffffu] = (uint16_t)ring[index + 3u + i];
            }
        }
        if (op == 0x03u || op == 0x13u) {
            const uint32_t packed = ring[index + 3u];
            const int32_t cx = (int32_t)((packed >> 16u) & 0xfffu);
            const int32_t cy = (int32_t)(packed & 0xfffu);
            tgp->geometry_center_x = (float)(cx < 2048 ? cx : cx - 4096);
            tgp->geometry_center_y = (float)(cy < 2048 ? cy : cy - 4096);
        }
        if (op == 0x11u || op == 0x12u || op == 0x17u ||
            op == 0x19u || op == 0x1bu || op == 0x1cu ||
            op == 0x01u || op == 0x02u || op == 0x05u || op == 0x15u ||
            op == 0x07u || op == 0x09u || op == 0x0bu || op == 0x0cu) {
            const uint32_t *command = ring + index;
            uint32_t short_command[13];
            vf2_tgp_geometry_stream_report part = {0};
            if (op >= 0x11u && op != 0x15u) {
                /* Eye-mode aliases have the same operand layout. */
                if (used > 13u) {
                    index = (index + used) & 0x7fffu;
                    continue;
                }
                memcpy(short_command, command, used * sizeof(*command));
                short_command[0] &= ~(1u << 27u);
                command = short_command;
            }
            st = vf2_tgp_execute_geometry_stream(tgp, command, used, platform, color, &part);
            if (st != VF2_OK && st != VF2_ERROR_UNSUPPORTED && st != VF2_ERROR_OUT_OF_BOUNDS) {
                tgp->geometry_screen_projection = 0;
                *report = total;
                return st;
            }
            total.rendered_triangles += part.rendered_triangles;
            total.material_triangles += part.material_triangles;
            total.object_commands += part.object_commands;
            total.direct_commands += part.direct_commands;
            total.polygon_data_commands += part.polygon_data_commands;
        }
        total.words_consumed += used;
        ++total.commands;
        index = (index + used) & 0x7fffu;
    }
    tgp->geometry_screen_projection = 0;
    *report = total;
    return total.ended ? VF2_OK : VF2_ERROR_UNSUPPORTED;
}

vf2_status vf2_tgp_write_sincos_base(vf2_tgp *tgp, uint32_t value)
{
    if (tgp == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    tgp->sincos_base = value;
    return VF2_OK;
}

vf2_status vf2_tgp_read_sincos(
    const vf2_tgp *tgp,
    uint32_t word_offset,
    uint32_t *value
)
{
    uint32_t angle = 0u;
    uint32_t index = 0u;
    vf2_status status = VF2_OK;

    if (tgp == NULL || value == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    angle = tgp->sincos_base + word_offset * UINT32_C(0x4000);
    index = angle & UINT32_C(0x3fff);
    if ((angle & UINT32_C(0x4000)) != 0u) {
        const uint32_t mirrored = UINT32_C(0x4000) - index;
        index = mirrored < UINT32_C(0x3fff) ? mirrored : UINT32_C(0x3fff);
    }
    status = read_table_word(tgp, index, value);
    if (status == VF2_OK && (angle & UINT32_C(0x8000)) != 0u) {
        *value ^= UINT32_C(0x80000000);
    }
    return status;
}

vf2_status vf2_tgp_write_atan_word(
    vf2_tgp *tgp,
    uint32_t word_index,
    uint32_t value
)
{
    if (tgp == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    if (word_index >= 4u) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    tgp->atan_base[word_index] = value;
    return VF2_OK;
}

vf2_status vf2_tgp_read_atan(const vf2_tgp *tgp, uint32_t *value)
{
    uint32_t index = 0u;
    uint32_t result = 0u;
    uint8_t exponent = 0u;
    int sign0 = 0;
    int sign1 = 0;
    int ordered = 0;

    if (tgp == NULL || value == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    exponent = (uint8_t)(UINT32_C(0x88) - (tgp->atan_base[3] >> 23u));
    sign0 = (tgp->atan_base[0] & UINT32_C(0x80000000)) != 0u;
    sign1 = (tgp->atan_base[1] & UINT32_C(0x80000000)) != 0u;
    ordered = (tgp->atan_base[0] & UINT32_C(0x7fffffff)) <=
              (tgp->atan_base[1] & UINT32_C(0x7fffffff));
    if (exponent <= UINT8_C(0x17)) {
        index = ((tgp->atan_base[3] & UINT32_C(0x7fffff)) |
                 UINT32_C(0x800000)) >> exponent;
    }
    if (index == UINT32_C(0x4000)) {
        index = UINT32_C(0x3fff);
    }
    if (read_table_word(tgp, index | UINT32_C(0x4000), &result) != VF2_OK) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    if ((sign0 ^ sign1 ^ ordered) != 0) {
        result >>= 16u;
    }
    if (ordered) {
        result += UINT32_C(0x4000);
    }
    if ((sign0 != 0 && !ordered) || (sign1 != 0 && ordered)) {
        result += UINT32_C(0x8000);
    }
    *value = result & UINT32_C(0xffff);
    return VF2_OK;
}

vf2_status vf2_tgp_write_inverse_base(vf2_tgp *tgp, uint32_t value)
{
    if (tgp == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    tgp->inverse_base = value;
    return VF2_OK;
}

vf2_status vf2_tgp_read_inverse(
    const vf2_tgp *tgp,
    uint32_t word_offset,
    uint32_t *value
)
{
    uint32_t index = 0u;
    uint32_t result = 0u;
    uint8_t exponent = 0u;

    if (tgp == NULL || value == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    if (word_offset > 1u) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    index = ((tgp->inverse_base >> 9u) & UINT32_C(0x3ffe)) | word_offset;
    if (read_table_word(tgp, index | UINT32_C(0x8000), &result) != VF2_OK) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    exponent = (uint8_t)((result >> 23u) +
               (UINT32_C(0x7f) - ((tgp->inverse_base >> 23u) & UINT32_C(0xff))));
    result = (result & UINT32_C(0x007fffff)) |
             ((uint32_t)exponent << 23u);
    if ((tgp->inverse_base & UINT32_C(0x80000000)) != 0u && word_offset != 0u) {
        result |= UINT32_C(0x80000000);
    }
    *value = result;
    return VF2_OK;
}

vf2_status vf2_tgp_write_inverse_sqrt_base(vf2_tgp *tgp, uint32_t value)
{
    if (tgp == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    tgp->inverse_sqrt_base = value;
    return VF2_OK;
}

vf2_status vf2_tgp_read_inverse_sqrt(
    const vf2_tgp *tgp,
    uint32_t word_offset,
    uint32_t *value
)
{
    uint32_t index = 0u;
    uint32_t result = 0u;
    uint8_t exponent = 0u;

    if (tgp == NULL || value == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    if (word_offset > 1u) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    index = UINT32_C(0x2000) ^
            (((tgp->inverse_sqrt_base >> 10u) & UINT32_C(0x3ffe)) |
             word_offset);
    if (read_table_word(tgp, index | UINT32_C(0xc000), &result) != VF2_OK) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    exponent = (uint8_t)((result >> 23u) +
               (UINT32_C(0x3f) - ((tgp->inverse_sqrt_base >> 24u) & UINT32_C(0x7f))));
    result = (result & UINT32_C(0x807fffff)) |
             ((uint32_t)exponent << 23u);
    if (word_offset == 0u) {
        result &= UINT32_C(0x7fffffff);
    }
    *value = result;
    return VF2_OK;
}

vf2_status vf2_tgp_table_sqrt(vf2_tgp *tgp, float squared, float *inverse, float *length)
{
    uint32_t bits, mantissa, term0, term1;
    float normalized, slope, bias, reciprocal;
    vf2_status status;

    if (tgp == NULL || (length == NULL && inverse == NULL))
        return VF2_ERROR_INVALID_ARGUMENT;
    memcpy(&bits, &squared, sizeof(bits));
    mantissa = (bits & UINT32_C(0x807fffff)) | UINT32_C(0x3f800000);
    status = vf2_tgp_write_inverse_sqrt_base(tgp, bits);
    if (status == VF2_OK) status = vf2_tgp_read_inverse_sqrt(tgp, 0u, &term0);
    if (status == VF2_OK) status = vf2_tgp_read_inverse_sqrt(tgp, 1u, &term1);
    if (status != VF2_OK) return status;
    memcpy(&normalized, &mantissa, sizeof(normalized));
    memcpy(&slope, &term0, sizeof(slope));
    memcpy(&bias, &term1, sizeof(bias));
    {
        const volatile float scaled = normalized * slope;
        const volatile float rounded = bias - scaled;

        reciprocal = rounded;
    }
    if (inverse != NULL) *inverse = reciprocal;
    if (length != NULL) *length = squared * reciprocal;
    return VF2_OK;
}

vf2_status vf2_tgp_read_banked_memory(
    const vf2_tgp *tgp,
    const vf2_model2a *machine,
    uint32_t word_offset,
    uint32_t *value
)
{
    uint32_t address = 0u;
    uint32_t index = 0u;

    if (tgp == NULL || machine == NULL || value == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    /* The Model 2A window decodes the bank selector in bits 16..23;
     * low register bits are not part of the external address. */
    address = (tgp->bank_register & UINT32_C(0x00ff0000)) |
              (word_offset & UINT32_C(0x0000ffff));
    index = address & UINT32_C(0x7fffff);
    if ((address & UINT32_C(0x800000)) != 0u) {
        const size_t words = tgp->copro_data_size / sizeof(uint32_t);
        const size_t mask = words == 0u ? 0u : words - 1u;
        if (words == 0u || (words & mask) != 0u) {
            return VF2_ERROR_OUT_OF_BOUNDS;
        }
        *value = read_le32(tgp->copro_data +
                           (size_t)(index & (uint32_t)mask) * sizeof(uint32_t));
        return VF2_OK;
    }
    if ((address & UINT32_C(0x400000)) != 0u) {
        return vf2_model2a_read_u32(
            machine,
            VF2_BUFFER_RAM_BASE + (index & VF2_TGP_BUFFER_WORD_MASK) * 4u,
            value
        );
    }
    *value = 0u;
    return VF2_OK;
}

vf2_status vf2_tgp_write_banked_memory(
    const vf2_tgp *tgp,
    vf2_model2a *machine,
    uint32_t word_offset,
    uint32_t value
)
{
    uint32_t address = 0u;
    uint32_t index = 0u;

    if (tgp == NULL || machine == NULL) {
        return VF2_ERROR_INVALID_ARGUMENT;
    }
    /* Match the Model 2A bank window: only the high bank byte is decoded. */
    address = (tgp->bank_register & UINT32_C(0x00ff0000)) |
              (word_offset & UINT32_C(0x0000ffff));
    index = address & UINT32_C(0x7fffff);
    if ((address & UINT32_C(0x400000)) != 0u) {
        return vf2_model2a_write_u32(
            machine,
            VF2_BUFFER_RAM_BASE + (index & VF2_TGP_BUFFER_WORD_MASK) * 4u,
            value
        );
    }
    return VF2_OK;
}
