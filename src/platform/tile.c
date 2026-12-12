#include "vf2/tile.h"

/* See include/vf2/tile.h and decomp/i960/notes/tile_layer_glyph_format.md. */

vf2_status vf2_tile_font_glyph(
    const uint8_t *main_data,
    size_t main_data_size,
    uint8_t ascii,
    uint8_t out[VF2_TILE_GLYPH_PIXELS]
)
{
    const size_t offset =
        (size_t)VF2_TILE_FONT_BASE + (size_t)ascii * VF2_TILE_GLYPH_BYTES;
    size_t y = 0u;
    size_t x = 0u;

    if (main_data == NULL || out == NULL ||
        offset + VF2_TILE_GLYPH_BYTES > main_data_size) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    for (y = 0u; y < VF2_TILE_GLYPH_H; ++y) {
        for (x = 0u; x < VF2_TILE_GLYPH_W; ++x) {
            const uint8_t byte = main_data[offset + y * 4u + (x >> 1)];
            out[y * VF2_TILE_GLYPH_W + x] =
                (x & 1u) ? (uint8_t)(byte >> 4u) : (uint8_t)(byte & 0x0fu);
        }
    }
    return VF2_OK;
}

uint8_t vf2_tile_name_char(uint16_t entry)
{
    return (uint8_t)(entry & 0x00ffu);
}

uint8_t vf2_tile_name_bank(uint16_t entry)
{
    return (uint8_t)(entry >> 8u);
}

vf2_status vf2_tile_render_row(
    const uint8_t *main_data,
    size_t main_data_size,
    const uint16_t *entries,
    size_t cols,
    uint8_t *out
)
{
    const size_t stride = cols * VF2_TILE_GLYPH_W;
    size_t col = 0u;

    if (main_data == NULL || entries == NULL || out == NULL || cols == 0u) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    for (col = 0u; col < cols; ++col) {
        uint8_t glyph[VF2_TILE_GLYPH_PIXELS];
        size_t y = 0u;
        const vf2_status status = vf2_tile_font_glyph(
            main_data, main_data_size, vf2_tile_name_char(entries[col]), glyph
        );
        if (status != VF2_OK) {
            return status;
        }
        for (y = 0u; y < VF2_TILE_GLYPH_H; ++y) {
            size_t x = 0u;
            for (x = 0u; x < VF2_TILE_GLYPH_W; ++x) {
                out[y * stride + col * VF2_TILE_GLYPH_W + x] =
                    glyph[y * VF2_TILE_GLYPH_W + x];
            }
        }
    }
    return VF2_OK;
}

uint32_t vf2_tile_palette_rgb555(uint16_t entry)
{
    const uint32_t r5 = (uint32_t)((entry >> 10) & 0x1fu);
    const uint32_t g5 = (uint32_t)((entry >> 5) & 0x1fu);
    const uint32_t b5 = (uint32_t)(entry & 0x1fu);
    const uint32_t r8 = (r5 << 3) | (r5 >> 2);
    const uint32_t g8 = (g5 << 3) | (g5 >> 2);
    const uint32_t b8 = (b5 << 3) | (b5 >> 2);
    return (r8 << 16) | (g8 << 8) | b8;
}

uint8_t vf2_tile_name_char_at(
    const uint8_t *tile_ram, size_t tile_ram_size, size_t row, size_t col
)
{
    const size_t off = (row * (size_t)VF2_TILE_NAME_STRIDE + col) * 2u;
    if (tile_ram == NULL || off + 1u >= tile_ram_size) {
        return 0u;
    }
    return vf2_tile_name_char(
        (uint16_t)(tile_ram[off] | ((uint16_t)tile_ram[off + 1u] << 8))
    );
}

vf2_status vf2_tile_render_layer(
    const uint8_t *tile_ram,
    size_t tile_ram_size,
    size_t cols,
    size_t rows,
    const uint8_t *main_data,
    size_t main_data_size,
    const uint8_t *palette_ram,
    size_t palette_size,
    size_t palette_base,
    uint32_t *out
)
{
    const size_t fb_w = cols * VF2_TILE_GLYPH_W;
    size_t row = 0u;

    if (tile_ram == NULL || out == NULL || cols == 0u || rows == 0u ||
        cols > (size_t)VF2_TILE_NAME_STRIDE ||
        (rows * (size_t)VF2_TILE_NAME_STRIDE) * 2u > tile_ram_size) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    for (row = 0u; row < rows; ++row) {
        uint16_t entries[VF2_TILE_NAME_STRIDE];
        uint32_t strip[VF2_TILE_NAME_STRIDE * VF2_TILE_GLYPH_W * VF2_TILE_GLYPH_H];
        size_t col = 0u, y = 0u;
        vf2_status status = VF2_OK;
        for (col = 0u; col < cols; ++col) {
            const size_t off =
                (row * (size_t)VF2_TILE_NAME_STRIDE + col) * 2u;
            entries[col] = (uint16_t)(tile_ram[off] |
                                      ((uint16_t)tile_ram[off + 1u] << 8));
        }
        status = vf2_tile_render_row_rgb(main_data, main_data_size, entries,
                                         cols, palette_ram, palette_size,
                                         palette_base, strip);
        if (status != VF2_OK) {
            return status;
        }
        for (y = 0u; y < VF2_TILE_GLYPH_H; ++y) {
            size_t px = 0u;
            for (px = 0u; px < fb_w; ++px) {
                out[(row * VF2_TILE_GLYPH_H + y) * fb_w + px] =
                    strip[y * fb_w + px];
            }
        }
    }
    return VF2_OK;
}

vf2_status vf2_tile_render_row_rgb(
    const uint8_t *main_data,
    size_t main_data_size,
    const uint16_t *entries,
    size_t cols,
    const uint8_t *palette_ram,
    size_t palette_size,
    size_t palette_base,
    uint32_t *out
)
{
    const size_t stride = cols * VF2_TILE_GLYPH_W;
    size_t col = 0u;

    if (main_data == NULL || entries == NULL || palette_ram == NULL ||
        out == NULL || cols == 0u) {
        return VF2_ERROR_OUT_OF_BOUNDS;
    }
    for (col = 0u; col < cols; ++col) {
        uint8_t glyph[VF2_TILE_GLYPH_PIXELS];
        size_t y = 0u;
        const vf2_status status = vf2_tile_font_glyph(
            main_data, main_data_size, vf2_tile_name_char(entries[col]), glyph
        );
        if (status != VF2_OK) {
            return status;
        }
        for (y = 0u; y < VF2_TILE_GLYPH_H; ++y) {
            size_t x = 0u;
            for (x = 0u; x < VF2_TILE_GLYPH_W; ++x) {
                const uint8_t index = glyph[y * VF2_TILE_GLYPH_W + x];
                const size_t pal = (palette_base + index) * 2u;
                uint16_t entry = 0u;
                if (pal + 1u >= palette_size) {
                    return VF2_ERROR_OUT_OF_BOUNDS;
                }
                entry = (uint16_t)(palette_ram[pal] |
                                   ((uint16_t)palette_ram[pal + 1u] << 8));
                out[y * stride + col * VF2_TILE_GLYPH_W + x] =
                    vf2_tile_palette_rgb555(entry);
            }
        }
    }
    return VF2_OK;
}

static uint16_t tile_word(const uint8_t *bytes, size_t word)
{
    return (uint16_t)(bytes[word * 2u] | ((uint16_t)bytes[word * 2u + 1u] << 8u));
}

/* The fight HUD uses the foreground category of the first tile plane.
 * Unlike the ROM font diagnostic, this reads live writable character RAM
 * and the name table's overlapping character/color fields. */
vf2_status vf2_tile_composite_fight_hud(
    const uint8_t *tile_ram, size_t tile_size,
    const uint8_t *palette_ram, size_t palette_size,
    uint32_t *pixels, size_t width, size_t height)
{
    if (!tile_ram || !palette_ram || !pixels || width == 0u || height == 0u ||
        width > 512u || height > 512u)
        return VF2_ERROR_INVALID_ARGUMENT;
    if (tile_size < 0x100000u || palette_size < 0x2000u)
        return VF2_ERROR_OUT_OF_BOUNDS;

    const uint16_t vscroll = tile_word(tile_ram, 0x5004u);
    const uint16_t hscroll = tile_word(tile_ram, 0x5000u);
    /* Window-paired and scanline-scroll modes need their own compositor. */
    if ((vscroll & 0xe000u) || (hscroll & 0x8000u)) return VF2_OK;

    for (size_t y = 0u; y < height; ++y) {
        const size_t sy = (y + (vscroll & 511u)) & 511u;
        for (size_t x = 0u; x < width;) {
            const size_t sx = (x + 512u - (hscroll & 511u)) & 511u;
            const uint16_t name = tile_word(tile_ram, (sy >> 3u) * 64u + (sx >> 3u));
            size_t run = 8u - (sx & 7u);
            if (width - x < run) run = width - x;
            if (name & 0x8000u) {
                const size_t row = 0x80000u + 32u * (size_t)(name & 0x3fffu) + 4u * (sy & 7u);
                const size_t bank = 16u * (size_t)((name >> 7u) & 255u);
                for (size_t k = 0u; k < run; ++k) {
                    const size_t px = (sx & 7u) + k;
                    const uint8_t packed = tile_ram[row + ((px >> 1u) ^ 1u)];
                    const unsigned pen = (px & 1u) ? packed & 15u : packed >> 4u;
                    if (pen != 0u) {
                        const uint16_t bgr = tile_word(palette_ram, bank + pen);
                        const uint16_t rgb = (uint16_t)(((bgr & 31u) << 10u) |
                                                       (bgr & 0x03e0u) |
                                                       ((bgr >> 10u) & 31u));
                        pixels[y * width + x + k] = 0xff000000u | vf2_tile_palette_rgb555(rgb);
                    }
                }
            }
            x += run;
        }
    }
    return VF2_OK;
}

/* Backdrop pixels come from tilemap 1; its two 64x64 planes can form a
 * window pair. Both priority categories sit below the fight geometry. */
vf2_status vf2_tile_draw_fight_backdrop(
    const uint8_t *tile_ram, size_t tile_size,
    const uint8_t *palette, size_t palette_size,
    const uint8_t *translation, size_t translation_size,
    uint32_t *pixels, size_t width, size_t height)
{
    if (!tile_ram || !palette || !translation || !pixels || !width || !height ||
        width > 512u || height > 512u)
        return VF2_ERROR_INVALID_ARGUMENT;
    if (tile_size < 0x100000u || palette_size < 0x2000u || translation_size < 0xc000u)
        return VF2_ERROR_OUT_OF_BOUNDS;

    const uint16_t vreg = tile_word(tile_ram, 0x5006u);
    const uint16_t hreg = tile_word(tile_ram, 0x5002u);
    if (vreg & 0x8000u) return VF2_OK;
    const unsigned window = (vreg >> 13u) & 3u;
    const unsigned vcut = (512u - (vreg & 511u)) & 511u;
    const unsigned vfirst = 2u ^ ((((1024u - (vreg & 1023u)) & 512u) == 0u) ? 1u : 0u);
    uint32_t colors[4096];
    for (unsigned i = 0u; i < 4096u; ++i) {
        const uint16_t bgr = tile_word(palette, i);
        uint32_t rgb = 0xff000000u;
        for (unsigned channel = 0u; channel < 3u; ++channel) {
            const unsigned c = ((uint32_t)bgr >> (5u * channel)) & 31u;
            const unsigned linear = tile_word(translation, 0x40u + channel * 0x2000u + (c << 8u)) & 255u;
            rgb |= (linear > 64u ? (linear - 64u) * 255u / 191u : 0u) << (16u - 8u * channel);
        }
        colors[i] = rgb;
    }
    for (size_t y = 0u; y < height; ++y) {
        const uint16_t scroll = (hreg & 0x8000u) ?
            tile_word(tile_ram, 0x4400u + y) : hreg;
        const size_t sy = (y + (vreg & 511u)) & 511u;
        const unsigned hfirst = 2u ^ ((scroll & 512u) ? 0u : 1u);
        for (size_t x = 0u; x < width; ++x) {
            unsigned plane = 2u;
            if (window == 1u) plane = vfirst ^ (y >= vcut);
            else if (window >= 2u) plane = hfirst ^ (x >= (scroll & 511u));
            const size_t sx = (x + 512u - (scroll & 511u)) & 511u;
            for (unsigned pass = 0u; pass < 2u; ++pass) {
                const uint16_t name = tile_word(tile_ram, plane * 0x1000u +
                                                 (sy >> 3u) * 64u + (sx >> 3u));
                const size_t row = 0x80000u + 32u * (size_t)(name & 0x3fffu) + 4u * (sy & 7u);
                const size_t px = sx & 7u;
                const uint8_t packed = tile_ram[row + ((px >> 1u) ^ 1u)];
                const unsigned pen = (px & 1u) ? packed & 15u : packed >> 4u;
                if (pen) {
                    pixels[y * width + x] = colors[16u * ((name >> 7u) & 255u) + pen];
                    break;
                }
                plane ^= 1u;
            }
        }
    }
    return VF2_OK;
}
