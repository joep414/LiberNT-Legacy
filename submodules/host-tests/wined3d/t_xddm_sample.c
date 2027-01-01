/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex textures are read on the processor as a card reads them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/xddm_sample.c"
#include <hostcheck.h>

static struct wined3d_adapter Adapter;
static struct xddm_sample_texture Texture;

static void describe(const struct wined3d_adapter *adapter, struct wined3d_format *format)
{
}

static BOOL close_to(const float *value, float x, float y, float z, float w)
{
    return fabsf(value[0] - x) < 0.0001f && fabsf(value[1] - y) < 0.0001f && fabsf(value[2] - z) < 0.0001f
            && fabsf(value[3] - w) < 0.0001f;
}

static void set_level(unsigned int face, unsigned int level, const void *data, unsigned int row_pitch,
        unsigned int slice_pitch, unsigned int width, unsigned int height, unsigned int depth)
{
    const struct xddm_mipmap_level description = {(BYTE *)data, row_pitch, slice_pitch, width, height, depth};

    Texture.levels[face][level] = description;
}

static void start(enum wined3d_format_id id, const void *data, unsigned int row_pitch, unsigned int width, unsigned int height)
{
    memset(&Texture, 0, sizeof(Texture));
    Texture.format = wined3d_get_format(&Adapter, id, 0);
    Texture.face_count = Texture.level_count = 1;
    Texture.desc.address_u = Texture.desc.address_v = Texture.desc.address_w = WINED3D_TADDRESS_WRAP;
    Texture.desc.min_filter = Texture.desc.mag_filter = WINED3D_TEXF_POINT;
    Texture.desc.mip_filter = WINED3D_TEXF_NONE;
    set_level(0, 0, data, row_pitch, row_pitch * height, width, height, 1);
}

static const float *sample(float x, float y, float z, float lod)
{
    const float coordinates[] = {x, y, z, lod};
    static float result[4];

    xddm_sample(&Texture, coordinates, result);
    return result;
}

static void test_formats(void)
{
    static const struct
    {
        enum wined3d_format_id id;
        BYTE data[16];
        float value[4];
    }
    tests[] =
    {
        {WINED3DFMT_B8G8R8_UNORM, {0x33, 0x66, 0xff}, {1.0f, 0.4f, 0.2f, 1.0f}},
        {WINED3DFMT_B8G8R8A8_UNORM, {0x33, 0x66, 0xff, 0x99}, {1.0f, 0.4f, 0.2f, 0.6f}},
        {WINED3DFMT_B8G8R8X8_UNORM, {0x33, 0x66, 0xff, 0x99}, {1.0f, 0.4f, 0.2f, 1.0f}},
        {WINED3DFMT_R8G8B8A8_UNORM, {0x33, 0x66, 0xff, 0x99}, {0.2f, 0.4f, 1.0f, 0.6f}},
        {WINED3DFMT_R8G8B8X8_UNORM, {0x33, 0x66, 0xff, 0x99}, {0.2f, 0.4f, 1.0f, 1.0f}},
        {WINED3DFMT_B5G6R5_UNORM, {0x1f, 0x04}, {0.0f, 32.0f / 63.0f, 1.0f, 1.0f}},
        {WINED3DFMT_B5G5R5X1_UNORM, {0x00, 0xfc}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {WINED3DFMT_B5G5R5A1_UNORM, {0x00, 0x7c}, {1.0f, 0.0f, 0.0f, 0.0f}},
        {WINED3DFMT_B4G4R4A4_UNORM, {0x36, 0x9f}, {1.0f, 0.2f, 0.4f, 0.6f}},
        {WINED3DFMT_B4G4R4X4_UNORM, {0x36, 0x9f}, {1.0f, 0.2f, 0.4f, 1.0f}},
        {WINED3DFMT_B2G3R3_UNORM, {0xe1}, {1.0f, 0.0f, 1.0f / 3.0f, 1.0f}},
        {WINED3DFMT_B2G3R3A8_UNORM, {0xe1, 0x33}, {1.0f, 0.0f, 1.0f / 3.0f, 0.2f}},
        {WINED3DFMT_B10G10R10A2_UNORM, {0xff, 0x03, 0x00, 0x40}, {0.0f, 0.0f, 1.0f, 1.0f / 3.0f}},
        {WINED3DFMT_R10G10B10A2_UNORM, {0xff, 0x03, 0x00, 0x40}, {1.0f, 0.0f, 0.0f, 1.0f / 3.0f}},
        {WINED3DFMT_R16G16_UNORM, {0xff, 0xff, 0x33, 0x33}, {1.0f, 0.2f, 1.0f, 1.0f}},
        {WINED3DFMT_R16G16B16A16_UNORM, {0xff, 0xff, 0x33, 0x33, 0x66, 0x66, 0x99, 0x99}, {1.0f, 0.2f, 0.4f, 0.6f}},
        {WINED3DFMT_A8_UNORM, {0x33}, {0.0f, 0.0f, 0.0f, 0.2f}},
        {WINED3DFMT_L8_UNORM, {0x33}, {0.2f, 0.2f, 0.2f, 1.0f}},
        {WINED3DFMT_L8A8_UNORM, {0x33, 0x66}, {0.2f, 0.2f, 0.2f, 0.4f}},
        {WINED3DFMT_L4A4_UNORM, {0x63}, {0.2f, 0.2f, 0.2f, 0.4f}},
        {WINED3DFMT_L16_UNORM, {0x33, 0x33}, {0.2f, 0.2f, 0.2f, 1.0f}},
        {WINED3DFMT_R8G8_SNORM, {0x7f, 0x80}, {1.0f, -1.0f, 1.0f, 1.0f}},
        {WINED3DFMT_R8G8_SNORM_Cx, {0x00, 0x7f}, {0.0f, 1.0f, 0.0f, 1.0f}},
        {WINED3DFMT_R8G8_SNORM_Cx, {0x00, 0x00}, {0.0f, 0.0f, 1.0f, 1.0f}},
        {WINED3DFMT_R8G8_SNORM_Cx, {0x7f, 0x7f}, {1.0f, 1.0f, 0.0f, 1.0f}},
        {WINED3DFMT_R8G8B8A8_SNORM, {0x7f, 0x81, 0x00, 0x7f}, {1.0f, -1.0f, 0.0f, 1.0f}},
        {WINED3DFMT_R16G16_SNORM, {0xff, 0x7f, 0x01, 0x80}, {1.0f, -1.0f, 1.0f, 1.0f}},
        {WINED3DFMT_R16G16B16A16_SNORM, {0xff, 0x7f, 0x01, 0x80, 0, 0, 0xff, 0x7f}, {1.0f, -1.0f, 0.0f, 1.0f}},
        {WINED3DFMT_R5G5_SNORM_L6_UNORM, {0x2f, 0xfe}, {1.0f, -1.0f, 1.0f, 1.0f}},
        {WINED3DFMT_R8G8_SNORM_L8X8_UNORM, {0x7f, 0x81, 0x33, 0x55}, {1.0f, -1.0f, 0.2f, 1.0f}},
        {WINED3DFMT_R10G10B10_SNORM_A2_UNORM, {0xff, 0x05, 0x08, 0x40}, {1.0f, -1.0f, 0.0f, 1.0f / 3.0f}},
        {WINED3DFMT_R16_FLOAT, {0x00, 0xc0}, {-2.0f, 1.0f, 1.0f, 1.0f}},
        {WINED3DFMT_R16G16_FLOAT, {0x00, 0xc0, 0x00, 0x38}, {-2.0f, 0.5f, 1.0f, 1.0f}},
        {WINED3DFMT_R16G16B16A16_FLOAT, {0x00, 0xc0, 0x00, 0x38, 0x00, 0x42, 0x00, 0x00}, {-2.0f, 0.5f, 3.0f, 0.0f}},
        {WINED3DFMT_R32_FLOAT, {0x00, 0x00, 0x00, 0xc0}, {-2.0f, 1.0f, 1.0f, 1.0f}},
        {WINED3DFMT_R32G32_FLOAT, {0x00, 0x00, 0x00, 0xc0, 0x00, 0x00, 0x00, 0x3f}, {-2.0f, 0.5f, 1.0f, 1.0f}},
        {WINED3DFMT_R32G32B32A32_FLOAT, {0, 0, 0, 0xc0, 0, 0, 0, 0x3f, 0, 0, 0x40, 0x40, 0, 0, 0, 0}, {-2.0f, 0.5f, 3.0f, 0.0f}},
    };
    static const enum wined3d_format_id refused[] = {WINED3DFMT_UNKNOWN, WINED3DFMT_P8_UINT, WINED3DFMT_P8_UINT_A8_UNORM,
            WINED3DFMT_D16_UNORM, WINED3DFMT_X8D24_UNORM, WINED3DFMT_D24_UNORM_S8_UINT, WINED3DFMT_R32_UINT, WINED3DFMT_YV12,
            WINED3DFMT_R8G8_B8G8, WINED3DFMT_G8R8_G8B8};
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        const float *value;

        start(tests[i].id, tests[i].data, 16, 1, 1);
        HOST_CHECK_MSG(xddm_sample_supported(Texture.format), "format %u", i);
        value = sample(0.5f, 0.5f, 0.0f, 0.0f);
        HOST_CHECK_MSG(close_to(value, tests[i].value[0], tests[i].value[1], tests[i].value[2], tests[i].value[3]),
                "format %u: %f %f %f %f", i, value[0], value[1], value[2], value[3]);
    }
    for (i = 0; i < ARRAY_SIZE(refused); ++i)
        HOST_CHECK_MSG(!xddm_sample_supported(wined3d_get_format(&Adapter, refused[i], 0)), "refused %u", i);
}

static void test_blocks(void)
{
    static const BYTE dxt1[2][16] =
    {
        {0x00, 0xf8, 0x1f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x1f, 0x00, 0x00, 0x04, 0x00, 0x00},
        {0x1f, 0x00, 0x00, 0xf8, 0x00, 0x00, 0x00, 0xc0, 0xe0, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    };
    static const BYTE dxt3[16] = {0x60, 0, 0, 0, 0, 0, 0, 0, 0x00, 0xf8, 0x1f, 0x00, 0x04, 0x00, 0x00, 0x00};
    static const BYTE dxt5[16] = {0x33, 0x99, 0x08, 0, 0, 0, 0, 0, 0x00, 0xf8, 0x1f, 0x00, 0x04, 0x00, 0x00, 0x00};
    static const enum wined3d_format_id explicit_alpha[] = {WINED3DFMT_DXT2, WINED3DFMT_DXT3};
    static const enum wined3d_format_id alpha[] = {WINED3DFMT_DXT4, WINED3DFMT_DXT5};
    static const BYTE yuy2[] = {235, 128, 16, 128, 81, 90, 81, 240};
    static const BYTE uyvy[] = {128, 235, 128, 16, 90, 81, 240, 81};
    unsigned int i;

    start(WINED3DFMT_DXT1, dxt1, 16, 8, 8);
    HOST_CHECK(xddm_sample_supported(Texture.format));
    HOST_CHECK(close_to(sample(0.01f, 0.01f, 0.0f, 0.0f), 1.0f, 0.0f, 0.0f, 1.0f));
    HOST_CHECK(close_to(sample(5.5f / 8.0f, 1.5f / 8.0f, 0.0f, 0.0f), 0.0f, 0.0f, 1.0f, 1.0f));
    HOST_CHECK(close_to(sample(5.5f / 8.0f, 0.5f / 8.0f, 0.0f, 0.0f), 1.0f, 0.0f, 0.0f, 1.0f));
    HOST_CHECK(close_to(sample(0.5f / 8.0f, 4.5f / 8.0f, 0.0f, 0.0f), 0.0f, 0.0f, 1.0f, 1.0f));
    HOST_CHECK(close_to(sample(3.5f / 8.0f, 7.5f / 8.0f, 0.0f, 0.0f), 0.0f, 0.0f, 0.0f, 0.0f));
    HOST_CHECK(close_to(sample(7.5f / 8.0f, 7.5f / 8.0f, 0.0f, 0.0f), 0.0f, 1.0f, 0.0f, 1.0f));
    start(WINED3DFMT_DXT1, dxt1, 16, 2, 2);
    HOST_CHECK(close_to(sample(0.75f, 0.75f, 0.0f, 0.0f), 1.0f, 0.0f, 0.0f, 1.0f));
    for (i = 0; i < 2; ++i)
    {
        start(explicit_alpha[i], dxt3, 16, 4, 4);
        HOST_CHECK(xddm_sample_supported(Texture.format) && close_to(sample(1.5f / 4.0f, 0.1f, 0.0f, 0.0f), 0.0f, 0.0f, 1.0f, 0.4f));
        start(alpha[i], dxt5, 16, 4, 4);
        HOST_CHECK(xddm_sample_supported(Texture.format) && close_to(sample(1.5f / 4.0f, 0.1f, 0.0f, 0.0f), 0.0f, 0.0f, 1.0f, 0.6f));
    }

    for (i = 0; i < 2; ++i)
    {
        start(i ? WINED3DFMT_UYVY : WINED3DFMT_YUY2, i ? uyvy : yuy2, 8, 4, 1);
        HOST_CHECK(xddm_sample_supported(Texture.format) && close_to(sample(0.1f, 0.0f, 0.0f, 0.0f), 1.0f, 1.0f, 1.0f, 1.0f));
        HOST_CHECK(close_to(sample(0.3f, 0.0f, 0.0f, 0.0f), 0.0f, 0.0f, 0.0f, 1.0f));
        HOST_CHECK(close_to(sample(0.6f, 0.0f, 0.0f, 0.0f), 1.0f, 0.0f, 0.0f, 1.0f));
    }
}

static float at(float x, float y)
{
    return sample(x, y, 0.0f, 0.0f)[0];
}

static BOOL is(float value, float expected)
{
    return fabsf(value - expected) < 0.0001f;
}

static void test_addresses(void)
{
    static const float data[2][4] = {{0.0f, 1.0f, 2.0f, 3.0f}, {10.0f, 11.0f, 12.0f, 13.0f}};
    static const struct
    {
        enum wined3d_texture_address mode;
        float below, far_below, above, far_above;
    }
    tests[] =
    {
        {WINED3D_TADDRESS_WRAP, 3.0f, 2.0f, 0.0f, 1.0f},
        {WINED3D_TADDRESS_MIRROR, 0.0f, 2.0f, 3.0f, 2.0f},
        {WINED3D_TADDRESS_CLAMP, 0.0f, 0.0f, 3.0f, 3.0f},
        {WINED3D_TADDRESS_BORDER, 5.0f, 5.0f, 5.0f, 5.0f},
        {WINED3D_TADDRESS_MIRROR_ONCE, 0.0f, 3.0f, 3.0f, 3.0f},
    };
    const float *value;
    unsigned int i;

    start(WINED3DFMT_R32_FLOAT, data, 16, 4, 2);
    HOST_CHECK(at(0.0f, 0.0f) == 0.0f && at(0.26f, 0.49f) == 1.0f && at(0.99f, 0.5f) == 13.0f);
    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        Texture.desc.address_u = tests[i].mode;
        Texture.desc.address_v = WINED3D_TADDRESS_WRAP;
        Texture.desc.border_color[0] = 5.0f;
        Texture.desc.border_color[1] = 6.0f;
        Texture.desc.border_color[2] = 7.0f;
        Texture.desc.border_color[3] = 8.0f;
        HOST_CHECK_MSG(at(-0.1f, 0.1f) == tests[i].below && at(-1.3f, 0.1f) == tests[i].far_below
                && at(1.1f, 0.1f) == tests[i].above && at(3.35f, 0.1f) == tests[i].far_above,
                "mode %u: %f %f %f %f", i, at(-0.1f, 0.1f), at(-1.3f, 0.1f), at(1.1f, 0.1f), at(3.35f, 0.1f));
        Texture.desc.address_v = tests[i].mode;
        Texture.desc.address_u = WINED3D_TADDRESS_WRAP;
        HOST_CHECK_MSG(at(0.1f, 1.1f) == (tests[i].mode == WINED3D_TADDRESS_WRAP ? 0.0f
                : tests[i].mode == WINED3D_TADDRESS_BORDER ? 5.0f : 10.0f), "row mode %u", i);
    }
    Texture.desc.address_u = WINED3D_TADDRESS_BORDER;
    value = sample(-0.1f, 0.0f, 0.0f, 0.0f);
    HOST_CHECK(close_to(value, 5.0f, 6.0f, 7.0f, 8.0f));
    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        Texture.desc.address_u = Texture.desc.address_v = tests[i].mode;
        Texture.desc.mag_filter = WINED3D_TEXF_LINEAR;
        sample(INFINITY, -INFINITY, NAN, 0.0f);
        sample(NAN, 1e30f, -1e30f, NAN);
        sample(FLT_MAX, -FLT_MAX, 0.0f, INFINITY);
        sample(0.0f, 0.0f, 0.0f, -INFINITY);
    }
}

static void test_large_coordinates(void)
{
    static float data[4096];

    data[2048] = 9.0f;
    start(WINED3DFMT_R32_FLOAT, data, sizeof(data), 4096, 1);
    HOST_CHECK(at(600.5f, 0.0f) == 9.0f && at(-600.5f, 0.0f) == 9.0f);
}

static void test_filters(void)
{
    static const float data[2][2] = {{0.0f, 4.0f}, {8.0f, 12.0f}};
    static const float infinite[2] = {1.0f, INFINITY};
    static const float middle[1] = {100.0f}, least[1] = {200.0f};

    start(WINED3DFMT_R32_FLOAT, data, 8, 2, 2);
    Texture.desc.mag_filter = WINED3D_TEXF_LINEAR;
    HOST_CHECK(is(at(0.5f, 0.5f), 6.0f) && is(at(0.25f, 0.25f), 0.0f) && is(at(0.375f, 0.25f), 1.0f));
    HOST_CHECK(is(at(0.25f, 0.375f), 2.0f) && is(at(0.0f, 0.25f), 2.0f));
    Texture.desc.address_u = WINED3D_TADDRESS_CLAMP;
    HOST_CHECK(is(at(0.0f, 0.25f), 0.0f));
    Texture.desc.address_u = WINED3D_TADDRESS_BORDER;
    Texture.desc.border_color[0] = 50.0f;
    HOST_CHECK(is(at(0.0f, 0.25f), 25.0f));

    start(WINED3DFMT_R32_FLOAT, infinite, 8, 2, 1);
    Texture.desc.mag_filter = WINED3D_TEXF_LINEAR;
    Texture.desc.address_w = WINED3D_TADDRESS_BORDER;
    HOST_CHECK(sample(0.25f, 0.5f, 5.0f, 0.0f)[0] == 1.0f);

    start(WINED3DFMT_R32_FLOAT, data, 8, 4, 4);
    set_level(0, 0, data, 8, 16, 2, 2, 1);
    set_level(0, 1, middle, 4, 4, 1, 1, 1);
    set_level(0, 2, least, 4, 4, 1, 1, 1);
    Texture.level_count = 3;
    HOST_CHECK(is(sample(0.1f, 0.1f, 0.0f, 1.0f)[0], 0.0f));
    Texture.desc.min_filter = WINED3D_TEXF_LINEAR;
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.0f, 1.0f)[0], 12.0f));
    Texture.desc.mip_filter = WINED3D_TEXF_POINT;
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.0f, 0.0f)[0], 12.0f) && is(sample(0.5f, 0.5f, 0.0f, 0.4f)[0], 6.0f));
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.0f, 0.6f)[0], 100.0f) && is(sample(0.5f, 0.5f, 0.0f, 1.6f)[0], 200.0f));
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.0f, 9.0f)[0], 200.0f) && is(sample(0.5f, 0.5f, 0.0f, -3.0f)[0], 12.0f));
    Texture.desc.mip_filter = WINED3D_TEXF_LINEAR;
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.0f, 0.25f)[0], 0.75f * 6.0f + 25.0f) && is(sample(0.5f, 0.5f, 0.0f, 1.5f)[0], 150.0f));
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.0f, 2.5f)[0], 200.0f));
    Texture.desc.lod_bias = 1.0f;
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.0f, 0.5f)[0], 150.0f) && is(sample(0.5f, 0.5f, 0.0f, -1.0f)[0], 12.0f));
    Texture.desc.lod_bias = 0.0f;
    Texture.desc.mip_base_level = 1;
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.0f, 0.25f)[0], 100.0f) && is(sample(0.5f, 0.5f, 0.0f, -1.0f)[0], 100.0f));
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.0f, 1.5f)[0], 150.0f));
    Texture.desc.mip_filter = WINED3D_TEXF_NONE;
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.0f, 2.0f)[0], 100.0f));
    Texture.desc.mip_base_level = 7;
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.0f, 0.0f)[0], 200.0f));
}

static void test_volume(void)
{
    static const float data[2][2] = {{0.0f, 4.0f}, {8.0f, 12.0f}};

    start(WINED3DFMT_R32_FLOAT, data, 8, 2, 1);
    set_level(0, 0, data, 8, 8, 2, 1, 2);
    HOST_CHECK(is(sample(0.75f, 0.5f, 0.75f, 0.0f)[0], 12.0f) && is(sample(0.75f, 0.5f, 1.25f, 0.0f)[0], 4.0f));
    Texture.desc.address_w = WINED3D_TADDRESS_CLAMP;
    HOST_CHECK(is(sample(0.75f, 0.5f, 1.25f, 0.0f)[0], 12.0f));
    Texture.desc.mag_filter = WINED3D_TEXF_LINEAR;
    HOST_CHECK(is(sample(0.5f, 0.5f, 0.5f, 0.0f)[0], 6.0f) && is(sample(0.25f, 0.5f, 0.375f, 0.0f)[0], 2.0f));
}

static void test_cube(void)
{
    static const float data[6][4] =
    {
        {0.0f, 1.0f, 2.0f, 3.0f}, {10.0f, 11.0f, 12.0f, 13.0f}, {20.0f, 21.0f, 22.0f, 23.0f},
        {30.0f, 31.0f, 32.0f, 33.0f}, {40.0f, 41.0f, 42.0f, 43.0f}, {50.0f, 51.0f, 52.0f, 53.0f},
    };
    static const struct { float x, y, z, value; } tests[] =
    {
        { 2.0f, 1.0f, 1.0f, 0.0f }, { 2.0f, 1.0f, -1.0f, 1.0f }, { 2.0f, -1.0f, 1.0f, 2.0f },
        { -2.0f, 1.0f, -1.0f, 10.0f }, { -2.0f, 1.0f, 1.0f, 11.0f }, { -2.0f, -1.0f, -1.0f, 12.0f },
        { -1.0f, 2.0f, -1.0f, 20.0f }, { 1.0f, 2.0f, -1.0f, 21.0f }, { -1.0f, 2.0f, 1.0f, 22.0f },
        { -1.0f, -2.0f, 1.0f, 30.0f }, { 1.0f, -2.0f, 1.0f, 31.0f }, { -1.0f, -2.0f, -1.0f, 32.0f },
        { -1.0f, 1.0f, 2.0f, 40.0f }, { 1.0f, 1.0f, 2.0f, 41.0f }, { -1.0f, -1.0f, 2.0f, 42.0f },
        { 1.0f, 1.0f, -2.0f, 50.0f }, { -1.0f, 1.0f, -2.0f, 51.0f }, { 1.0f, -1.0f, -2.0f, 52.0f },
    };
    unsigned int i;

    start(WINED3DFMT_R32_FLOAT, data, 8, 2, 2);
    Texture.face_count = 6;
    for (i = 0; i < 6; ++i)
        set_level(i, 0, data[i], 8, 16, 2, 2, 1);
    for (i = 0; i < ARRAY_SIZE(tests); ++i)
        HOST_CHECK_MSG(is(sample(tests[i].x, tests[i].y, tests[i].z, 0.0f)[0], tests[i].value), "direction %u: %f", i,
                sample(tests[i].x, tests[i].y, tests[i].z, 0.0f)[0]);
    Texture.desc.mag_filter = WINED3D_TEXF_LINEAR;
    HOST_CHECK(is(sample(1.0f, 0.0f, 0.0f, 0.0f)[0], 1.5f) && is(sample(1.0f, 0.999999f, 0.999999f, 0.0f)[0], 0.0f));
    sample(0.0f, 0.0f, 0.0f, 0.0f);
    sample(NAN, INFINITY, 1.0f, 0.0f);
}

static void test_srgb(void)
{
    static const BYTE data[] = {0x05, 0x80, 0xff, 0x80};
    static const float value = 0.5f;

    start(WINED3DFMT_R8G8B8A8_UNORM, data, 4, 1, 1);
    Texture.desc.srgb_decode = TRUE;
    HOST_CHECK(close_to(sample(0.0f, 0.0f, 0.0f, 0.0f), 5.0f / 255.0f / 12.92f, 0.215861f, 1.0f, 128.0f / 255.0f));
    start(WINED3DFMT_R32_FLOAT, &value, 4, 1, 1);
    Texture.desc.srgb_decode = TRUE;
    HOST_CHECK(close_to(sample(0.0f, 0.0f, 0.0f, 0.0f), 0.5f, 1.0f, 1.0f, 1.0f));
}

static void test_missing(void)
{
    memset(&Texture, 0, sizeof(Texture));
    HOST_CHECK(close_to(sample(0.5f, 0.5f, 0.0f, 0.0f), 0.0f, 0.0f, 0.0f, 1.0f));
}

int main(void)
{
    HOST_CHECK(wined3d_adapter_xddm_init_format_info(&Adapter, describe));
    test_formats();
    test_blocks();
    test_addresses();
    test_large_coordinates();
    test_filters();
    test_volume();
    test_cube();
    test_srgb();
    test_missing();
    free(Adapter.formats);
    return HOST_CHECK_DONE();
}
