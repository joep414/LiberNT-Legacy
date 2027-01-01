/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Smaller mipmap levels are the average of the level above them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/xddm_mipmap.c"
#include <hostcheck.h>

static DWORD features;

BOOL WINAPI IsProcessorFeaturePresent(DWORD feature) { return features >> feature & 1; }

static struct wined3d_format format_of(enum wined3d_format_id id, unsigned int bytes)
{
    struct wined3d_format format;

    memset(&format, 0, sizeof(format));
    format.id = id;
    format.byte_count = bytes;
    return format;
}

static struct wined3d_format colour_format(enum wined3d_format_id id, unsigned int bytes, DWORD red, DWORD red_offset,
        DWORD green, DWORD green_offset, DWORD blue, DWORD blue_offset, DWORD alpha, DWORD alpha_offset)
{
    struct wined3d_format format = format_of(id, bytes);

    format.red_size = red;
    format.red_offset = red_offset;
    format.green_size = green;
    format.green_offset = green_offset;
    format.blue_size = blue;
    format.blue_offset = blue_offset;
    format.alpha_size = alpha;
    format.alpha_offset = alpha_offset;
    return format;
}

static struct xddm_mipmap_level level_of(const void *data, unsigned int row_pitch, unsigned int slice_pitch,
        unsigned int width, unsigned int height, unsigned int depth)
{
    struct xddm_mipmap_level level = { (BYTE *)data, row_pitch, slice_pitch, width, height, depth };

    return level;
}

static void shrink(const struct wined3d_format *format, const void *source, void *target)
{
    struct xddm_mipmap_level from = level_of(source, 2 * format->byte_count, 4 * format->byte_count, 2, 2, 1);
    struct xddm_mipmap_level to = level_of(target, format->byte_count, format->byte_count, 1, 1, 1);

    HOST_CHECK(xddm_mipmap_supported(format));
    xddm_mipmap_shrink(format, &from, &to);
}

static void test_bytes(void)
{
    static const DWORD source[2][5] =
    {
        { 0xff000000, 0xff00ff01, 0x00ff0000, 0x00ff0000, 0x11111111 },
        { 0x00000001, 0x00000001, 0xffff00ff, 0xffff00ff, 0x11111111 },
    };
    const struct wined3d_format format = colour_format(WINED3DFMT_B8G8R8A8_UNORM, 4, 8, 16, 8, 8, 8, 0, 8, 24);
    struct xddm_mipmap_level from = level_of(source, 20, 40, 4, 2, 1);
    DWORD target[3] = { 0, 0, 0xcccccccc };
    struct xddm_mipmap_level to = level_of(target, 8, 8, 2, 1, 1);

    HOST_CHECK(xddm_mipmap_supported(&format));
    xddm_mipmap_shrink(&format, &from, &to);
    HOST_CHECK_MSG(target[0] == 0x80004001, "%#x", target[0]);
    HOST_CHECK_MSG(target[1] == 0x80ff0080, "%#x", target[1]);
    HOST_CHECK(target[2] == 0xcccccccc);
}

static void test_thin(void)
{
    static const DWORD source[4] = { 0x00000000, 0x04040404, 0x10101010, 0x20202020 };
    const struct wined3d_format format = colour_format(WINED3DFMT_B8G8R8X8_UNORM, 4, 8, 16, 8, 8, 8, 0, 0, 0);
    struct xddm_mipmap_level wide = level_of(source, 16, 16, 4, 1, 1), tall = level_of(source, 4, 16, 1, 4, 1);
    struct xddm_mipmap_level odd = level_of(source, 12, 12, 3, 1, 1);
    DWORD target[2] = { 0 };
    struct xddm_mipmap_level to = level_of(target, 8, 8, 2, 1, 1);

    xddm_mipmap_shrink(&format, &wide, &to);
    HOST_CHECK(target[0] == 0x02020202 && target[1] == 0x18181818);
    memset(target, 0, sizeof(target));
    to = level_of(target, 4, 8, 1, 2, 1);
    xddm_mipmap_shrink(&format, &tall, &to);
    HOST_CHECK(target[0] == 0x02020202 && target[1] == 0x18181818);
    memset(target, 0, sizeof(target));
    to = level_of(target, 4, 4, 1, 1, 1);
    xddm_mipmap_shrink(&format, &odd, &to);
    HOST_CHECK(target[0] == 0x02020202 && !target[1]);
}

static void test_volume(void)
{
    static const DWORD source[2][4] =
    {
        { 0x00000000, 0x08080808, 0x00000000, 0x08080808 },
        { 0x10101010, 0x10101010, 0x20202020, 0x20202020 },
    };
    static const BYTE luma[8] = { 0, 8, 0, 8, 16, 16, 32, 32 };
    const struct wined3d_format format = colour_format(WINED3DFMT_R8G8B8A8_UNORM, 4, 8, 0, 8, 8, 8, 16, 8, 24);
    const struct wined3d_format luminance = format_of(WINED3DFMT_L8_UNORM, 1);
    struct xddm_mipmap_level from = level_of(source, 8, 16, 2, 2, 2);
    DWORD target = 0;
    BYTE value = 0, values[3] = { 0 };
    struct xddm_mipmap_level to = level_of(&target, 4, 4, 1, 1, 1);

    xddm_mipmap_shrink(&format, &from, &to);
    HOST_CHECK_MSG(target == 0x0e0e0e0e, "%#x", target);
    from = level_of(luma, 2, 4, 2, 2, 2);
    to = level_of(&value, 1, 1, 1, 1, 1);
    xddm_mipmap_shrink(&luminance, &from, &to);
    HOST_CHECK(value == 14);
    from = level_of(luma, 1, 2, 1, 2, 4);
    to = level_of(values, 1, 2, 1, 1, 2);
    xddm_mipmap_shrink(&luminance, &from, &to);
    HOST_CHECK(values[0] == 4 && !values[1] && values[2] == 24);
}

static void test_fields(void)
{
    static const WORD high[4] = { 0xf800, 0xf800, 0x07e0, 0x001f }, argb1555[4] = { 0x8000, 0x8000, 0x7c00, 0x0000 };
    static const WORD argb4444[4] = { 0xf000, 0xf00f, 0x00f0, 0x0f0f };
    static const BYTE rgb332[4] = { 0xe0, 0xe0, 0x1c, 0x03 };
    static const DWORD wide[4] = { 0xc0000000, 0xfff003ff, 0x3ff00000, 0x000ffc00 };
    static const BYTE rgb888[12] = { 1, 2, 3, 5, 6, 7, 1, 2, 3, 5, 6, 7 };
    static const BYTE a8l8[8] = { 0, 255, 4, 255, 0, 0, 4, 0 }, a4l4[4] = { 0xf0, 0xf4, 0x00, 0x04 };
    struct wined3d_format format;
    BYTE bytes[4];
    WORD word;
    DWORD dword;

    format = colour_format(WINED3DFMT_B5G6R5_UNORM, 2, 5, 11, 6, 5, 5, 0, 0, 0);
    shrink(&format, high, &word);
    HOST_CHECK_MSG(word == ((16 << 11) | (16 << 5) | 8), "%#x", word);
    format = colour_format(WINED3DFMT_B5G5R5A1_UNORM, 2, 5, 10, 5, 5, 5, 0, 1, 15);
    shrink(&format, argb1555, &word);
    HOST_CHECK_MSG(word == (0x8000 | (8 << 10)), "%#x", word);
    format = colour_format(WINED3DFMT_B4G4R4A4_UNORM, 2, 4, 8, 4, 4, 4, 0, 4, 12);
    shrink(&format, argb4444, &word);
    HOST_CHECK_MSG(word == 0x8448, "%#x", word);
    format = colour_format(WINED3DFMT_B2G3R3_UNORM, 1, 3, 5, 3, 2, 2, 0, 0, 0);
    shrink(&format, rgb332, bytes);
    HOST_CHECK_MSG(bytes[0] == ((4 << 5) | (2 << 2) | 1), "%#x", bytes[0]);
    format = colour_format(WINED3DFMT_R10G10B10A2_UNORM, 4, 10, 0, 10, 10, 10, 20, 2, 30);
    shrink(&format, wide, &dword);
    HOST_CHECK_MSG(dword == ((2u << 30) | (512 << 20) | (256 << 10) | 256), "%#x", dword);
    format = colour_format(WINED3DFMT_B8G8R8_UNORM, 3, 8, 16, 8, 8, 8, 0, 0, 0);
    bytes[3] = 0xcc;
    shrink(&format, rgb888, bytes);
    HOST_CHECK(bytes[0] == 3 && bytes[1] == 4 && bytes[2] == 5 && bytes[3] == 0xcc);
    format = format_of(WINED3DFMT_L8A8_UNORM, 2);
    shrink(&format, a8l8, bytes);
    HOST_CHECK(bytes[0] == 2 && bytes[1] == 128);
    format = format_of(WINED3DFMT_L4A4_UNORM, 1);
    shrink(&format, a4l4, bytes);
    HOST_CHECK_MSG(bytes[0] == 0x82, "%#x", bytes[0]);
    format = colour_format(WINED3DFMT_A8_UNORM, 1, 0, 0, 0, 0, 0, 0, 8, 0);
    shrink(&format, rgb888, bytes);
    HOST_CHECK(bytes[0] == 3);
}

static void test_wide(void)
{
    static const WORD words[16] = { 0, 0, 0xffff, 1, 0, 4, 0xffff, 1, 0, 0, 0xffff, 1, 0, 4, 0xffff, 3 };
    static const float floats[8] = { 1.0f, -8.0f, 2.0f, 0.0f, 3.0f, 0.0f, 6.0f, 4.0f };
    struct wined3d_format format = colour_format(WINED3DFMT_R16G16B16A16_UNORM, 8, 16, 0, 16, 16, 16, 32, 16, 48);
    unsigned short halves[8], half[2];
    WORD target[4];
    float value[2];
    unsigned int i;

    shrink(&format, words, target);
    HOST_CHECK(target[0] == 0 && target[1] == 2 && target[2] == 0xffff && target[3] == 2);
    format = format_of(WINED3DFMT_L16_UNORM, 2);
    shrink(&format, words, target);
    HOST_CHECK(target[0] == 0x4000);
    format = colour_format(WINED3DFMT_R32G32_FLOAT, 8, 32, 0, 32, 32, 0, 0, 0, 0);
    shrink(&format, floats, value);
    HOST_CHECK(value[0] == 3.0f && value[1] == -1.0f);
    for (i = 0; i < ARRAY_SIZE(halves); ++i)
        halves[i] = float_32_to_16(&floats[i]);
    format = colour_format(WINED3DFMT_R16G16_FLOAT, 4, 16, 0, 16, 16, 0, 0, 0, 0);
    shrink(&format, halves, half);
    HOST_CHECK(float_16_to_32(&half[0]) == 3.0f && float_16_to_32(&half[1]) == -1.0f);
}

static void test_unsupported(void)
{
    static const enum wined3d_format_id ids[] =
    {
        WINED3DFMT_UNKNOWN, WINED3DFMT_DXT1, WINED3DFMT_P8_UINT, WINED3DFMT_YUY2, WINED3DFMT_D16_UNORM, WINED3DFMT_R8G8_SNORM,
        WINED3DFMT_R5G5_SNORM_L6_UNORM, WINED3DFMT_P8_UINT_A8_UNORM,
    };
    struct wined3d_format format;
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(ids); ++i)
    {
        format = format_of(ids[i], 2);
        HOST_CHECK_MSG(!xddm_mipmap_supported(&format), "%#x", ids[i]);
    }
}

static void test_row_choice(void)
{
    static const struct { DWORD features; average_row_func row; } tests[] =
    {
        { 0, average_dword_row },
        { 1 << PF_3DNOW_INSTRUCTIONS_AVAILABLE, average_dword_row },
        { 1 << PF_MMX_INSTRUCTIONS_AVAILABLE, average_dword_row_mmx },
        { 1 << PF_MMX_INSTRUCTIONS_AVAILABLE | 1 << PF_XMMI_INSTRUCTIONS_AVAILABLE, average_dword_row_mmx },
        { ~0u, average_dword_row_sse2 },
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        features = tests[i].features;
        HOST_CHECK_MSG(average_row_select() == tests[i].row, "%u", i);
    }
}

static void test_row_versions(void)
{
    static const DWORD versions[] = { 0, 1 << PF_MMX_INSTRUCTIONS_AVAILABLE, ~0u };
    const struct wined3d_format format = colour_format(WINED3DFMT_B8G8R8A8_UNORM, 4, 8, 16, 8, 8, 8, 0, 8, 24);
    static DWORD source[2][48], target[ARRAY_SIZE(versions)][32];
    struct xddm_mipmap_level from, to;
    unsigned int width, i, j;
    volatile long double one = 1.0L;

    srand(1);
    for (width = 1; width < 44; ++width)
    {
        for (i = 0; i < 2 * 48 * 4; ++i)
            ((BYTE *)source)[i] = rand() % 5 ? rand() : rand() & 1 ? 255 : 0;
        memset(target, 0xcc, sizeof(target));
        for (i = 0; i < ARRAY_SIZE(versions); ++i)
        {
            features = versions[i];
            from = level_of(&source[0][width % 3], sizeof(source[0]), sizeof(source), width, 2, 1);
            to = level_of(&target[i][width % 5], sizeof(target[i]), sizeof(target[i]), max(width / 2, 1), 1, 1);
            xddm_mipmap_shrink(&format, &from, &to);
            HOST_CHECK(one + one == 2.0L);
        }
        for (i = 1; i < ARRAY_SIZE(versions); ++i)
            for (j = 0; j < 32; ++j)
                HOST_CHECK_MSG(target[i][j] == target[0][j], "%u %u %u: %#x %#x", width, i, j, target[i][j], target[0][j]);
        HOST_CHECK(target[0][width % 5 + max(width / 2, 1)] == 0xcccccccc);
    }
}

int main(void)
{
    test_bytes();
    test_thin();
    test_volume();
    test_fields();
    test_wide();
    test_unsupported();
    test_row_choice();
    test_row_versions();
    return HOST_CHECK_DONE();
}
