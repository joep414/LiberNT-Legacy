/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A pixel shader newer than the card is refused at creation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <strings.h>
#include "dll/directx/wine/wined3d/shader.c"
#include <hostcheck.h>

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *file, const char *function, const int line, const char *format, ...) { return 0; }

static struct wined3d_adapter Adapter;
static struct wined3d_device Device;
static struct wined3d_cs Cs;
static struct wined3d_state State;

static HRESULT create(DWORD version, DWORD instruction)
{
    const DWORD code[] = {version, instruction, 0x800f0000, 0xa0e40000, 0xffff};
    const struct wined3d_shader_desc desc = {code, ~(size_t)0};
    struct wined3d_shader shader;
    HRESULT hr;

    memset(&shader, 0, sizeof(shader));
    shader.device = &Device;
    list_init(&shader.constantsF);
    list_init(&shader.constantsI);
    list_init(&shader.constantsB);
    list_init(&shader.reg_maps.indexable_temps);
    hr = shader_set_function(&shader, &desc, WINED3D_SHADER_TYPE_PIXEL, NULL, 8);
    if (SUCCEEDED(hr))
        HOST_CHECK(shader.functionLength == sizeof(code) && !memcmp(shader.function, code, sizeof(code)));
    free(shader.byte_code);
    return hr;
}

int main(void)
{
    static const struct { unsigned int major, minor; BOOL old, middle, new; } cases[] =
    {
        {0, 0, FALSE, FALSE, FALSE},
        {1, 1, TRUE, FALSE, FALSE},
        {1, 3, TRUE, FALSE, FALSE},
        {1, 4, TRUE, TRUE, FALSE},
        {1, 0, TRUE, TRUE, FALSE},
        {2, 0, TRUE, TRUE, TRUE},
    };
    unsigned int i;

    Device.adapter = &Adapter;
    Device.cs = &Cs;
    Cs.c.state = &State;
    State.feature_level = WINED3D_FEATURE_LEVEL_9_3;
    Adapter.d3d_info.limits.varying_count = 32;
    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        Adapter.d3d_info.limits.ps_version = cases[i].major;
        Adapter.d3d_info.limits.ps_1x_minor_version = cases[i].minor;
        HOST_CHECK_MSG(SUCCEEDED(create(0xffff0101, 1)) == cases[i].old, "case %u", i);
        HOST_CHECK_MSG(SUCCEEDED(create(0xffff0104, 1)) == cases[i].middle, "case %u", i);
        HOST_CHECK_MSG(SUCCEEDED(create(0xffff0200, 0x02000001)) == cases[i].new, "case %u", i);
    }
    return HOST_CHECK_DONE();
}
