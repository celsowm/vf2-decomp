#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vf2/model2a.h"
#include "vf2/tgp.h"
#include "vf2/tgp_affine.h"
#include "vf2/tgp_scalar.h"

static int failures = 0;

#define CHECK(expression)                                           \
    do {                                                            \
        if (!(expression)) {                                        \
            fprintf(stderr, "FAILED %s:%d: %s\n",                \
                    __FILE__, __LINE__, #expression);              \
            ++failures;                                             \
        }                                                           \
    } while (0)

static void write_le32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8u);
    data[2] = (uint8_t)(value >> 16u);
    data[3] = (uint8_t)(value >> 24u);
}

static uint32_t float_bits(float value)
{
    uint32_t bits = 0u;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static void test_tgp_tables_and_scalar_services(void)
{
    static uint8_t tables[VF2_TGP_TABLE_WORD_COUNT * sizeof(uint32_t)];
    vf2_tgp tgp;
    uint32_t value = 0u;

    memset(tables, 0, sizeof(tables));
    write_le32(tables + 0u * 4u, UINT32_C(0x12345678));
    write_le32(tables + 0x3fffu * 4u, UINT32_C(0x87654321));
    write_le32(tables + 0x4000u * 4u, UINT32_C(0x12345678));
    write_le32(tables + 0x8000u * 4u, UINT32_C(0x3f800000));
    write_le32(tables + 0x8001u * 4u, UINT32_C(0x3f800000));
    write_le32(tables + 0xe000u * 4u, UINT32_C(0x3f800000));

    CHECK(
        vf2_tgp_initialize(&tgp, tables, sizeof(tables), NULL, 0u) == VF2_OK
    );
    CHECK(vf2_tgp_write_sincos_base(&tgp, 0u) == VF2_OK);
    CHECK(vf2_tgp_read_sincos(&tgp, 0u, &value) == VF2_OK);
    CHECK(value == UINT32_C(0x12345678));
    CHECK(vf2_tgp_write_sincos_base(&tgp, UINT32_C(0x4001)) == VF2_OK);
    CHECK(vf2_tgp_read_sincos(&tgp, 0u, &value) == VF2_OK);
    CHECK(value == UINT32_C(0x87654321));
    CHECK(vf2_tgp_write_sincos_base(&tgp, UINT32_C(0x8000)) == VF2_OK);
    CHECK(vf2_tgp_read_sincos(&tgp, 0u, &value) == VF2_OK);
    CHECK(value == UINT32_C(0x92345678));

    CHECK(vf2_tgp_write_inverse_base(&tgp, 0u) == VF2_OK);
    CHECK(vf2_tgp_read_inverse(&tgp, 0u, &value) == VF2_OK);
    CHECK(value == UINT32_C(0x7f000000));
    CHECK(
        vf2_tgp_write_inverse_base(&tgp, UINT32_C(0x80000000)) == VF2_OK
    );
    CHECK(vf2_tgp_read_inverse(&tgp, 1u, &value) == VF2_OK);
    CHECK(value == UINT32_C(0xff000000));

    CHECK(vf2_tgp_write_inverse_sqrt_base(&tgp, 0u) == VF2_OK);
    CHECK(vf2_tgp_read_inverse_sqrt(&tgp, 0u, &value) == VF2_OK);
    CHECK(value == UINT32_C(0x5f000000));
    {
        const uint32_t vector[2] = {UINT32_C(0x80000000), 0u};
        uint32_t reply[2] = {1u, 1u};

        /* Make the synthetic inverse-sqrt bias exceed its positive slope. */
        write_le32(tables + 0xe001u * 4u, UINT32_C(0x40000000));
        CHECK(vf2_tgp_scalar_command(&tgp, 0x5au, vector, 2u, reply, 2u) == VF2_OK);
        CHECK(reply[0] == UINT32_C(0x80000000) && reply[1] == 0u);
        CHECK(vf2_tgp_scalar_command(&tgp, 0x5au, vector, 2u, reply, 1u) == VF2_ERROR_OUT_OF_BOUNDS);
    }
    {
        const uint32_t pairs[4] = {float_bits(1.0f), float_bits(2.0f),
                                   float_bits(3.0f), float_bits(4.0f)};
        CHECK(vf2_tgp_scalar_command(&tgp, 0x59u, pairs, 4u, &value, 1u) == VF2_OK);
        CHECK(value == float_bits(14.0f));
    }
    {
        const uint32_t pairs[6] = {float_bits(1.0f), float_bits(2.0f),
                                   float_bits(3.0f), float_bits(4.0f),
                                   float_bits(-5.0f), float_bits(6.0f)};
        uint32_t sum[3];
        CHECK(vf2_tgp_scalar_command(&tgp, 0x5cu, pairs, 6u, sum, 3u) == VF2_OK);
        CHECK(sum[0] == float_bits(3.0f) && sum[1] == float_bits(7.0f) &&
              sum[2] == float_bits(1.0f));
    }

    write_le32(tables + 0x4000u * 4u, UINT32_C(0x12345678));
    write_le32(tables + 0x4080u * 4u, UINT32_C(0x56780000));
    CHECK(vf2_tgp_write_atan_word(&tgp, 0u, 0u) == VF2_OK);
    CHECK(vf2_tgp_write_atan_word(&tgp, 1u, 0u) == VF2_OK);
    CHECK(vf2_tgp_write_atan_word(&tgp, 2u, 0u) == VF2_OK);
    CHECK(vf2_tgp_write_atan_word(&tgp, 3u, UINT32_C(0x3c000000)) == VF2_OK);
    CHECK(vf2_tgp_read_atan(&tgp, &value) == VF2_OK);
    CHECK(value == UINT32_C(0x9678));
}

static void test_tgp_fifos_and_banked_memory(void)
{
    static uint8_t tables[VF2_TGP_TABLE_WORD_COUNT * sizeof(uint32_t)];
    static uint8_t copro_data[8u * sizeof(uint32_t)];
    vf2_tgp tgp;
    vf2_model2a *machine = NULL;
    uint32_t value = 0u;
    uint32_t index = 0u;
    const uint32_t expected_packet =
        (UINT32_C(0xdeadbeef) & UINT32_C(0x800fffff)) |
        ((UINT32_C(0x24) >> 2u) << 23u);

    memset(tables, 0, sizeof(tables));
    memset(copro_data, 0, sizeof(copro_data));
    write_le32(copro_data + 2u * 4u, UINT32_C(0xaabbccdd));
    CHECK(
        vf2_tgp_initialize(
            &tgp, tables, sizeof(tables), copro_data, sizeof(copro_data)
        ) == VF2_OK
    );
    CHECK(vf2_tgp_input_empty(&tgp));
    CHECK(vf2_tgp_write_function_port(&tgp, UINT32_C(0x24), UINT32_C(0xdeadbeef)) == VF2_OK);
    CHECK(!vf2_tgp_input_empty(&tgp));
    CHECK(vf2_tgp_read_input(&tgp, &value) == VF2_OK);
    CHECK(value == expected_packet);
    CHECK(vf2_tgp_read_input(&tgp, &value) == VF2_ERROR_OUT_OF_BOUNDS);

    for (index = 0u; index < VF2_TGP_FIFO_WORD_COUNT; ++index) {
        CHECK(vf2_tgp_write_output(&tgp, index + UINT32_C(0x100)) == VF2_OK);
    }
    CHECK(vf2_tgp_write_output(&tgp, 0u) == VF2_ERROR_OUT_OF_BOUNDS);
    CHECK(vf2_tgp_read_output(&tgp, &value) == VF2_OK);
    CHECK(value == UINT32_C(0x100));

    machine = (vf2_model2a *)calloc(1u, sizeof(*machine));
    CHECK(machine != NULL);
    if (machine == NULL) {
        return;
    }
    CHECK(vf2_model2a_initialize(machine) != 0);
    CHECK(vf2_tgp_set_bank(&tgp, UINT32_C(0x400000)) == VF2_OK);
    CHECK(
        vf2_tgp_write_banked_memory(
            &tgp, machine, 0u, UINT32_C(0xaabbccdd)
        ) == VF2_OK
    );
    CHECK(
        vf2_tgp_write_banked_memory(
            &tgp, machine, 3u, UINT32_C(0x11223344)
        ) == VF2_OK
    );
    CHECK(vf2_tgp_read_banked_memory(&tgp, machine, 3u, &value) == VF2_OK);
    CHECK(value == UINT32_C(0x11223344));
    CHECK(vf2_tgp_set_bank(&tgp, UINT32_C(0x400003)) == VF2_OK);
    CHECK(vf2_tgp_read_banked_memory(&tgp, machine, 0u, &value) == VF2_OK);
    CHECK(value == UINT32_C(0xaabbccdd));

    CHECK(vf2_tgp_set_bank(&tgp, UINT32_C(0x800000)) == VF2_OK);
    CHECK(vf2_tgp_read_banked_memory(&tgp, machine, 2u, &value) == VF2_OK);
    CHECK(value == UINT32_C(0xaabbccdd));
    CHECK(vf2_tgp_upload_program_word(&tgp, 0u, UINT32_C(0xfeedface)) == VF2_OK);
    CHECK(vf2_tgp_upload_program_word(&tgp, VF2_TGP_PROGRAM_WORD_COUNT, 0u) == VF2_ERROR_OUT_OF_BOUNDS);
    vf2_model2a_shutdown(machine);
    free(machine);
}

static void test_tgp_polygon_rom_window(void)
{
    static uint8_t tables[VF2_TGP_TABLE_WORD_COUNT * sizeof(uint32_t)];
    static uint8_t polygon_rom[8u * sizeof(uint32_t)];
    vf2_tgp tgp;
    uint32_t value = 0u;

    memset(tables, 0, sizeof(tables));
    memset(polygon_rom, 0, sizeof(polygon_rom));
    polygon_rom[0] = 0x11u;
    polygon_rom[1] = 0x22u;
    polygon_rom[2] = 0x33u;
    polygon_rom[3] = 0x44u;
    CHECK(vf2_tgp_initialize(
        &tgp, tables, sizeof(tables), NULL, 0u
    ) == VF2_OK);
    CHECK(vf2_tgp_attach_polygon_rom(
        &tgp, polygon_rom, sizeof(polygon_rom)
    ) == VF2_OK);
    CHECK(vf2_tgp_read_polygon_word(&tgp, 0u, &value) == VF2_OK);
    CHECK(value == UINT32_C(0x44332211));
    CHECK(vf2_tgp_read_polygon_word(&tgp, UINT32_C(8), &value) == VF2_OK);
    CHECK(value == UINT32_C(0x44332211));
    CHECK(vf2_tgp_attach_polygon_rom(
        &tgp, polygon_rom, 3u * sizeof(uint32_t)
    ) == VF2_ERROR_INVALID_ARGUMENT);
}

static void test_tgp_reference_projection(void)
{
    vf2_platform platform;
    vf2_tgp_matrix matrix;
    const vf2_tgp_vertex vertices[3] = {
        {-1.0f, -1.0f, 0.0f, 1.0f},
        {1.0f, -1.0f, 0.0f, 1.0f},
        {-1.0f, 1.0f, 0.0f, 1.0f}
    };
    vf2_tgp_screen_vertex projected;

    CHECK(vf2_platform_initialize(&platform, 8u, 8u) == VF2_OK);
    vf2_tgp_matrix_identity(&matrix);
    CHECK(vf2_tgp_project_vertex(
        &matrix, &vertices[0], 8u, 8u, &projected
    ) == VF2_OK);
    CHECK(projected.x == 0 && projected.y == 7);
    CHECK(vf2_platform_begin_frame(&platform, 0u) == VF2_OK);
    CHECK(vf2_tgp_render_triangle(
        &platform, &matrix, vertices, UINT32_C(0x12345678)
    ) == VF2_OK);
    CHECK(platform.pixels[0] == UINT32_C(0x12345678));
    {
        const vf2_tgp_vertex nearer[3] = {
            {-1.0f, -1.0f, -0.5f, 1.0f},
            {1.0f, -1.0f, -0.5f, 1.0f},
            {-1.0f, 1.0f, -0.5f, 1.0f}
        };
        CHECK(vf2_tgp_render_triangle(
            &platform, &matrix, nearer, UINT32_C(0xaabbccdd)
        ) == VF2_OK);
        CHECK(platform.pixels[0] == UINT32_C(0xaabbccdd));
    }
    CHECK(vf2_tgp_project_vertex(
        &matrix,
        &(vf2_tgp_vertex){0.0f, 0.0f, 0.0f, 0.0f},
        8u,
        8u,
        &projected
    ) == VF2_ERROR_UNSUPPORTED);
    CHECK(vf2_platform_end_frame(&platform) == VF2_OK);
    vf2_platform_shutdown(&platform);
}

static void test_tgp_geometry_stream_framing(void)
{
    const uint32_t stream[] = {
        UINT32_C(0x00800000),
        UINT32_C(0x00100000), UINT32_C(0x00200000),
        UINT32_C(0x00800000), UINT32_C(0x00000002),
        UINT32_C(0x01000000),
        UINT32_C(0x00300000), UINT32_C(0x00400000),
        UINT32_C(0x00000001), UINT32_C(0x00000002),
        UINT32_C(0x00000003), UINT32_C(0x00000004),
        UINT32_C(0x00000005), UINT32_C(0x00000006),
        UINT32_C(0x00000000),
        UINT32_C(0x02800000),
        UINT32_C(0x00000000), UINT32_C(0x00000002),
        UINT32_C(0x000000aa), UINT32_C(0x000000bb),
        UINT32_C(0x07800000)
    };
    vf2_tgp_geometry_stream_report report;
    size_t command_words = 0u;

    CHECK(vf2_tgp_geometry_command_words(
        stream, sizeof(stream) / sizeof(stream[0]), &command_words
    ) == VF2_OK);
    CHECK(command_words == 5u);
    CHECK(vf2_tgp_scan_geometry_stream(
        stream, sizeof(stream) / sizeof(stream[0]), &report
    ) == VF2_OK);
    CHECK(report.ended != 0);
    CHECK(report.words_consumed == sizeof(stream) / sizeof(stream[0]));
    CHECK(report.commands == 4u);
    CHECK(report.object_commands == 1u);
    CHECK(report.direct_commands == 1u);
    CHECK(report.polygon_data_commands == 1u);
    CHECK(report.polygon_data_words == 2u);
    CHECK(vf2_tgp_geometry_command_words(
        stream, 2u, &command_words
    ) == VF2_ERROR_OUT_OF_BOUNDS);
    CHECK(vf2_tgp_geometry_command_words(
        (const uint32_t[]){UINT32_C(0x0f800000)}, 1u, &command_words
    ) == VF2_OK);
    CHECK(vf2_tgp_geometry_command_words(
        (const uint32_t[]){UINT32_C(0x03800000)}, 1u, &command_words
    ) == VF2_ERROR_OUT_OF_BOUNDS);
}

static void test_tgp_geometry_execution(void)
{
    static uint8_t tables[VF2_TGP_TABLE_WORD_COUNT * sizeof(uint32_t)];
    vf2_tgp tgp;
    vf2_platform platform;
    vf2_tgp_geometry_stream_report report;
    uint32_t direct_stream[] = {
        UINT32_C(0x01000000), UINT32_C(0), UINT32_C(0),
        0u, 0u, 0u, 0u, 0u, 0u,
        UINT32_C(2), UINT32_C(0), UINT32_C(0),
        0u, 0u, 0u, UINT32_C(0),
        UINT32_C(0x07800000)
    };
    uint32_t object_stream[2u + 3u + 11u + 5u + 1u];
    size_t offset = 0u;

    memset(tables, 0, sizeof(tables));
    CHECK(vf2_tgp_initialize(
        &tgp, tables, sizeof(tables), NULL, 0u
    ) == VF2_OK);
    CHECK(vf2_platform_initialize(&platform, 16u, 16u) == VF2_OK);
    CHECK(vf2_platform_begin_frame(&platform, 0u) == VF2_OK);
    ((uint32_t *)direct_stream)[3] = float_bits(-1.0f);
    ((uint32_t *)direct_stream)[4] = float_bits(-1.0f);
    ((uint32_t *)direct_stream)[5] = float_bits(0.0f);
    ((uint32_t *)direct_stream)[6] = float_bits(1.0f);
    ((uint32_t *)direct_stream)[7] = float_bits(-1.0f);
    ((uint32_t *)direct_stream)[8] = float_bits(0.0f);
    direct_stream[12] = float_bits(-1.0f);
    direct_stream[13] = float_bits(1.0f);
    direct_stream[14] = float_bits(0.0f);
    CHECK(vf2_tgp_execute_geometry_stream(
        &tgp,
        direct_stream,
        sizeof(direct_stream) / sizeof(direct_stream[0]),
        &platform,
        UINT32_C(0x12345678),
        &report
    ) == VF2_OK);
    CHECK(report.ended != 0);
    CHECK(report.commands == 2u);
    CHECK(report.direct_commands == 1u);
    CHECK(report.object_links == 1u);
    CHECK(report.rendered_triangles == 1u);
    CHECK(platform.pixels[0] == UINT32_C(0x12345678));
    CHECK(vf2_platform_end_frame(&platform) == VF2_OK);

    memset(object_stream, 0, sizeof(object_stream));
    object_stream[offset++] = UINT32_C(0x03800000);
    object_stream[offset++] = UINT32_C(2);
    object_stream[offset++] = UINT32_C(0x02800000);
    object_stream[offset++] = UINT32_C(0);
    object_stream[offset++] = UINT32_C(11);
    object_stream[offset++] = float_bits(-1.0f);
    object_stream[offset++] = float_bits(-1.0f);
    object_stream[offset++] = float_bits(0.0f);
    object_stream[offset++] = float_bits(1.0f);
    object_stream[offset++] = float_bits(-1.0f);
    object_stream[offset++] = float_bits(0.0f);
    object_stream[offset++] = UINT32_C(2);
    object_stream[offset++] = float_bits(-1.0f);
    object_stream[offset++] = float_bits(1.0f);
    object_stream[offset++] = float_bits(0.0f);
    object_stream[offset++] = UINT32_C(0);
    object_stream[offset++] = UINT32_C(0x00800000);
    object_stream[offset++] = UINT32_C(0);
    object_stream[offset++] = UINT32_C(0);
    object_stream[offset++] = UINT32_C(0);
    object_stream[offset++] = UINT32_C(1);
    object_stream[offset++] = UINT32_C(0x07800000);
    CHECK(offset == sizeof(object_stream) / sizeof(object_stream[0]));
    CHECK(vf2_platform_begin_frame(&platform, 0u) == VF2_OK);
    CHECK(vf2_tgp_execute_geometry_stream(
        &tgp,
        object_stream,
        sizeof(object_stream) / sizeof(object_stream[0]),
        &platform,
        UINT32_C(0xaabbccdd),
        &report
    ) == VF2_OK);
    CHECK(report.ended != 0);
    CHECK(report.object_commands == 1u);
    CHECK(report.polygon_data_commands == 1u);
    CHECK(report.object_links == 1u);
    CHECK(report.rendered_triangles == 1u);
    CHECK(platform.pixels[0] == UINT32_C(0xaabbccdd));
    CHECK(vf2_platform_end_frame(&platform) == VF2_OK);
    vf2_platform_shutdown(&platform);
}

static void test_live_geometry_jump(void)
{
    static uint8_t tables[VF2_TGP_TABLE_WORD_COUNT * sizeof(uint32_t)];
    static uint32_t ring[0x8000u];
    vf2_tgp tgp;
    vf2_platform platform;
    vf2_tgp_geometry_stream_report report;
    uint32_t triangle[] = {
        0x01000000u, 0u, 0u,
        0u, 0u, 0u, 0u, 0u, 0u,
        2u, 0u, 0u, 0u, 0u, 0u, 0u, 0x07800000u
    };
    CHECK(vf2_tgp_initialize(&tgp, tables, sizeof(tables), NULL, 0u) == VF2_OK);
    CHECK(vf2_platform_initialize(&platform, 16u, 16u) == VF2_OK);
    CHECK(vf2_platform_begin_frame(&platform, 0u) == VF2_OK);
    ring[0] = 0x80000100u;
    ring[1] = 0x07800000u; /* A linear walker would stop here. */
    ring[64] = 0x01800000u;
    ring[67] = (8u << 16u) | 138u; /* Center after the VF2 vertical sync offset. */
    triangle[3] = float_bits(-6.0f);
    triangle[4] = float_bits(-6.0f);
    triangle[5] = float_bits(2.0f);
    triangle[6] = float_bits(6.0f);
    triangle[7] = float_bits(-6.0f);
    triangle[8] = float_bits(2.0f);
    triangle[12] = float_bits(-6.0f);
    triangle[13] = float_bits(6.0f);
    triangle[14] = float_bits(2.0f);
    memcpy(ring + 71u, triangle, sizeof(triangle));
    CHECK(vf2_tgp_execute_geometry_ring(&tgp, ring, 0x8000u, 0u, &platform,
                                        0x00abcdefu, &report) == VF2_OK);
    CHECK(report.ended && report.direct_commands == 1u && report.rendered_triangles == 1u);
    CHECK(platform.pixels[8u * 16u + 6u] == 0x00abcdefu);
    CHECK(vf2_platform_end_frame(&platform) == VF2_OK);
    vf2_platform_shutdown(&platform);
}

static void test_live_geometry_texture(void)
{
    static uint8_t tables[VF2_TGP_TABLE_WORD_COUNT * sizeof(uint32_t)];
    static uint32_t ring[0x8000u];
    static uint8_t polygon[32u * 4u], texture[32u];
    static uint8_t palette[0x2002u], translation[0xc000u], luma[0x20000u], sheet[64u];
    static vf2_tgp_materials m;
    vf2_tgp tgp;
    vf2_platform platform;
    vf2_tgp_geometry_stream_report report;
    const uint32_t poly[] = {float_bits(-6.0f), float_bits(-6.0f), float_bits(2.0f),
        float_bits(6.0f), float_bits(-6.0f), float_bits(2.0f),
        0x102u, 0u, 0u, float_bits(1.0f),
        float_bits(-6.0f), float_bits(6.0f), float_bits(2.0f), 0u, 0u, 0u};
    for (unsigned i = 0u; i < sizeof(poly) / sizeof(*poly); ++i)
        write_le32(polygon + 4u * i, poly[i]);
    m.texture_rom = texture;
    m.texture_rom_size = sizeof(texture);
    m.palette = palette;
    m.palette_size = sizeof(palette);
    m.translation = translation;
    m.translation_size = sizeof(translation);
    m.luma = luma;
    m.luma_size = sizeof(luma);
    m.sheet[0] = sheet;
    m.sheet_size[0] = sizeof(sheet);
    palette[0x2000u] = 31u;
    luma[32u] = 16u;
    translation[(31u * 256u + 15u) * 2u] = 255u;
    memset(sheet, 0x11, sizeof(sheet));

    /* Load the actual texture header through geometry parameter RAM.
     * UVs at ROM index zero all sample texel (0,0). */
    ring[0] = 0x01800000u;
    ring[3] = (8u << 16u) | 138u;
    ring[7] = 0x02000000u;
    ring[8] = 0x800008u;
    ring[9] = 4u;
    ring[10] = 0x4000u;
    ring[14] = 0x00800000u;
    ring[16] = 0x800008u;
    ring[17] = 0x800000u;
    ring[18] = 1u;
    ring[19] = 0x07800000u;
    CHECK(vf2_tgp_initialize(&tgp, tables, sizeof(tables), NULL, 0u) == VF2_OK);
    CHECK(vf2_tgp_attach_polygon_rom(&tgp, polygon, sizeof(polygon)) == VF2_OK);
    tgp.materials = &m;
    CHECK(vf2_platform_initialize(&platform, 16u, 16u) == VF2_OK);
    CHECK(vf2_platform_begin_frame(&platform, 0x112233u) == VF2_OK);
    CHECK(vf2_tgp_execute_geometry_ring(&tgp, ring, 0x8000u, 0u, &platform,
                                      0xabcdefu, &report) == VF2_OK);
    CHECK(report.ended && report.material_triangles == 1u);
    CHECK(platform.pixels[8u * 16u + 6u] == 0xffff0000u);
    CHECK(platform.pixels[0] == 0x112233u);
    CHECK(vf2_platform_end_frame(&platform) == VF2_OK);

    /* A transparent texel must not write either color or occlusion. */
    CHECK(vf2_platform_begin_frame(&platform, 0x112233u) == VF2_OK);
    ring[10] = 0x6000u;
    memset(sheet, 0xff, sizeof(sheet));
    CHECK(vf2_tgp_execute_geometry_ring(&tgp, ring, 0x8000u, 0u, &platform,
                                      0xabcdefu, &report) == VF2_OK);
    CHECK(platform.pixels[8u * 16u + 6u] == 0x112233u);
    CHECK(platform.depth[8u * 16u + 6u] > 2.0f);
    CHECK(vf2_platform_end_frame(&platform) == VF2_OK);
    vf2_platform_shutdown(&platform);
}

static void test_tgp_command_header_decode(void)
{
    /* Header words measured in the MAME 3D frame
     * (decomp/i960/notes/mame_3d_frame_geometry_format.md): a header equals
     * (op << 23) | (op << 8) | op for the 7-bit opcode. */
    static const struct { uint32_t word; uint32_t opcode; } headers[] = {
        { UINT32_C(0x00800101), 0x01u },
        { UINT32_C(0x03000606), 0x06u },
        { UINT32_C(0x05800b0b), 0x0bu },
        { UINT32_C(0x13802727), 0x27u },
        { UINT32_C(0x1f803f3f), 0x3fu },
        { UINT32_C(0x35806b6b), 0x6bu },
        { UINT32_C(0x00000000), 0x00u }
    };
    /* Payload words (vertex/matrix floats, immediates) are not headers. */
    static const uint32_t payloads[] = {
        UINT32_C(0x3cf78560), UINT32_C(0x3d6ff662), UINT32_C(0xbd7a469b),
        UINT32_C(0x421c0000), UINT32_C(0x41500000), UINT32_C(0x00040401),
        UINT32_C(0x000000c9)
    };
    size_t i;

    for (i = 0u; i < sizeof(headers) / sizeof(headers[0]); ++i) {
        CHECK(vf2_tgp_is_command_header(headers[i].word));
        CHECK(vf2_tgp_command_opcode(headers[i].word) == headers[i].opcode);
    }
    for (i = 0u; i < sizeof(payloads) / sizeof(payloads[0]); ++i) {
        CHECK(!vf2_tgp_is_command_header(payloads[i]));
    }
    /* The opcode is 7 bits: 0x27 and 0x07 are distinct (the 5-bit decode would
     * merge them). 0x13802727 is opcode 0x27, not 0x07. */
    CHECK(vf2_tgp_command_opcode(UINT32_C(0x13802727)) != 0x07u);
    CHECK(vf2_tgp_is_command_header(UINT32_C(0x03800707)));          /* op 0x07 */
    CHECK(vf2_tgp_command_opcode(UINT32_C(0x03800707)) == 0x07u);

    /* Measured argument counts (docs/TGP_COMMANDS.md); unmeasured opcodes and
     * 0x70..0x7f fail closed (-1). */
    CHECK(vf2_tgp_command_payload_words(0x0bu) == 12);
    CHECK(vf2_tgp_command_payload_words(0x34u) == 1);
    CHECK(vf2_tgp_command_payload_words(0x01u) == 0);
    CHECK(vf2_tgp_command_payload_words(0x02u) == 0);
    CHECK(vf2_tgp_command_payload_words(0x13u) == 2);  /* Fn_add */
    CHECK(vf2_tgp_command_payload_words(0x00u) == 0);
    CHECK(vf2_tgp_command_payload_words(0x29u) == 3);  /* Fn_point_trans */
    CHECK(vf2_tgp_command_payload_words(0x37u) == 2);
    CHECK(vf2_tgp_command_payload_words(0x39u) == 3);
    CHECK(vf2_tgp_command_payload_words(0x3fu) == 3);  /* Fn_zyx_rot */
    CHECK(vf2_tgp_command_payload_words(0x1fu) == -1); /* not measured */
    CHECK(vf2_tgp_command_payload_words(0x7fu) == -1);
    CHECK(vf2_tgp_command_reply_words(0x13u) == 1);
    CHECK(vf2_tgp_command_reply_words(0x29u) == 3);
    CHECK(vf2_tgp_command_reply_words(0x0bu) == 0);
    CHECK(vf2_tgp_command_reply_words(0x4au) == -1);   /* data-dependent */
    CHECK(vf2_tgp_command_reply_words(0x7fu) == -1);
    CHECK(strcmp(vf2_tgp_command_name(0x3fu), "Fn_zyx_rot") == 0);
    CHECK(strcmp(vf2_tgp_command_name(0x0bu), "Fn_mul_matrix") == 0);
    CHECK(vf2_tgp_command_name(0x70u) == NULL);

    /* Framer over a synthetic stream: Fn_mul_matrix (0x0b, 12 args),
     * push_matrix (0x01, 0), Fn_mov_matrix (0x34, 1), Fn_zyx_rot (0x3f, 3,
     * one of them 0.0, which looks like a header but is consumed as an
     * argument), and an unmeasured op 0x1f (header-delimited to 2 here). */
    {
        static const uint32_t hdr0b = UINT32_C(0x05800b0b);
        static const uint32_t hdr01 = UINT32_C(0x00800101);
        static const uint32_t hdr34 = UINT32_C(0x1a003434);
        static const uint32_t hdr3f = UINT32_C(0x1f803f3f);
        static const uint32_t hdr1f = UINT32_C(0x0f801f1f);
        const uint32_t pay = UINT32_C(0x12345678); /* not a header */
        const uint32_t zero = UINT32_C(0x00000000); /* 0.0f: header-shaped */
        uint32_t stream[32];
        size_t n = 0u, pos = 0u;
        vf2_tgp_command cmd;
        size_t k;

        CHECK(vf2_tgp_is_command_header(hdr34)); /* 0x1a003434 -> op 0x34 */
        CHECK(vf2_tgp_command_opcode(hdr34) == 0x34u);
        CHECK(vf2_tgp_command_opcode(hdr1f) == 0x1fu);
        CHECK(!vf2_tgp_is_command_header(pay));
        CHECK(vf2_tgp_is_command_header(zero));

        stream[n++] = hdr0b; for (k = 0u; k < 12u; ++k) stream[n++] = pay;
        stream[n++] = hdr01;
        stream[n++] = hdr34; stream[n++] = pay;
        stream[n++] = hdr3f; stream[n++] = pay; stream[n++] = zero; stream[n++] = pay;
        stream[n++] = hdr1f; stream[n++] = pay; stream[n++] = pay;

        pos = vf2_tgp_next_command(stream, n, 0u, &cmd);
        CHECK(cmd.opcode == 0x0bu && cmd.payload_count == 12u && cmd.length_verified && pos == 13u);
        pos = vf2_tgp_next_command(stream, n, pos, &cmd);
        CHECK(cmd.opcode == 0x01u && cmd.payload_count == 0u && cmd.length_verified && pos == 14u);
        pos = vf2_tgp_next_command(stream, n, pos, &cmd);
        CHECK(cmd.opcode == 0x34u && cmd.payload_count == 1u && cmd.length_verified && pos == 16u);
        pos = vf2_tgp_next_command(stream, n, pos, &cmd);
        CHECK(cmd.opcode == 0x3fu && cmd.payload_count == 3u && cmd.length_verified && pos == 20u);
        pos = vf2_tgp_next_command(stream, n, pos, &cmd);
        CHECK(cmd.opcode == 0x1fu && cmd.payload_count == 2u && !cmd.length_verified && pos == 23u);
        CHECK(pos == n); /* framed the whole synthetic stream */
        /* A fixed-length command cut short is an error, not a short frame. */
        CHECK(vf2_tgp_next_command(stream, 18u, 16u, &cmd) == 0u);
        CHECK(vf2_tgp_next_command(stream, n, 1u, &cmd) == 0u); /* not a header */
    }
}

static void test_tgp_affine_basis_axes(void)
{
    vf2_tgp_affine_state state;
    uint32_t matrix[12], reply[3];

    for (unsigned i = 0; i < 12u; ++i)
        matrix[i] = float_bits((float)(i + 1u));
    vf2_tgp_affine_initialize(&state);
    CHECK(vf2_tgp_affine_command(&state, 0x0bu, matrix, 12u, NULL, 0u) == VF2_OK);
    CHECK(vf2_tgp_affine_command(&state, 0x56u, NULL, 0u, reply, 3u) == VF2_OK);
    CHECK(memcmp(reply, matrix, sizeof(reply)) == 0);
    CHECK(vf2_tgp_affine_command(&state, 0x57u, NULL, 0u, reply, 3u) == VF2_OK);
    CHECK(memcmp(reply, matrix + 3u, sizeof(reply)) == 0);
}

int main(void)
{
    test_tgp_command_header_decode();
    test_tgp_affine_basis_axes();
    test_tgp_tables_and_scalar_services();
    test_tgp_fifos_and_banked_memory();
    test_tgp_polygon_rom_window();
    test_tgp_reference_projection();
    test_tgp_geometry_stream_framing();
    test_tgp_geometry_execution();
    test_live_geometry_jump();
    test_live_geometry_texture();
    if (failures != 0) {
        fprintf(stderr, "%d TGP test(s) failed\n", failures);
        return 1;
    }
    puts("TGP tests passed");
    return 0;
}
