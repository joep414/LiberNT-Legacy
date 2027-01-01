/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex textures for software vertex processing are answered apart from the card's
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/directx.c"
#include <hostcheck.h>

static struct wined3d_adapter Adapter;
static struct wined3d Wined3d;

static void describe(const struct wined3d_adapter *adapter, struct wined3d_format *format)
{
    if (format->id == WINED3DFMT_R32_FLOAT || format->id == WINED3DFMT_B8G8R8A8_UNORM)
        format->caps[WINED3D_GL_RES_TYPE_TEX_2D] |= WINED3D_FORMAT_CAP_TEXTURE;
    if (format->id == WINED3DFMT_R32_FLOAT)
        format->caps[WINED3D_GL_RES_TYPE_TEX_2D] |= WINED3D_FORMAT_CAP_VTF;
    if (format->id == WINED3DFMT_B8G8R8A8_UNORM || format->id == WINED3DFMT_DXT3)
        format->attrs |= WINED3D_FORMAT_ATTR_SOFTWARE_VTF;
}

static BOOL check(enum wined3d_format_id id, uint32_t usage, enum wined3d_resource_type type)
{
    return wined3d_check_device_format(&Wined3d, &Adapter, WINED3D_DEVICE_TYPE_HAL, WINED3DFMT_B8G8R8X8_UNORM, usage,
            WINED3D_BIND_SHADER_RESOURCE, type, id) == WINED3D_OK;
}

int main(void)
{
    const uint32_t card = WINED3DUSAGE_QUERY_VERTEXTEXTURE, cpu = card | WINED3DUSAGE_SOFTWAREPROCESSING;

    HOST_CHECK(wined3d_adapter_xddm_init_format_info(&Adapter, describe));
    HOST_CHECK(check(WINED3DFMT_R32_FLOAT, card, WINED3D_RTYPE_TEXTURE_2D));
    HOST_CHECK(check(WINED3DFMT_R32_FLOAT, cpu, WINED3D_RTYPE_TEXTURE_2D));
    HOST_CHECK(check(WINED3DFMT_B8G8R8A8_UNORM, 0, WINED3D_RTYPE_TEXTURE_2D));
    HOST_CHECK(!check(WINED3DFMT_B8G8R8A8_UNORM, card, WINED3D_RTYPE_TEXTURE_2D));
    HOST_CHECK(check(WINED3DFMT_B8G8R8A8_UNORM, cpu, WINED3D_RTYPE_TEXTURE_2D));
    HOST_CHECK(check(WINED3DFMT_DXT3, cpu, WINED3D_RTYPE_TEXTURE_2D));
    HOST_CHECK(check(WINED3DFMT_DXT3, cpu | WINED3DUSAGE_LEGACY_CUBEMAP, WINED3D_RTYPE_TEXTURE_2D));
    HOST_CHECK(check(WINED3DFMT_DXT3, cpu, WINED3D_RTYPE_TEXTURE_3D));
    HOST_CHECK(!check(WINED3DFMT_DXT3, card, WINED3D_RTYPE_TEXTURE_2D));
    HOST_CHECK(!check(WINED3DFMT_DXT3, WINED3DUSAGE_SOFTWAREPROCESSING, WINED3D_RTYPE_TEXTURE_2D));
    HOST_CHECK(!check(WINED3DFMT_DXT3, cpu | WINED3DUSAGE_QUERY_SRGBWRITE, WINED3D_RTYPE_TEXTURE_2D));
    HOST_CHECK(!check(WINED3DFMT_D16_UNORM, cpu, WINED3D_RTYPE_TEXTURE_2D));
    free(Adapter.formats);
    return HOST_CHECK_DONE();
}
