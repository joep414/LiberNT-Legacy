/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ddraw.dll creates display surfaces in formats that the display driver cannot render to
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

typedef int NTSTATUS;
#include "dll/directx/wine/ddraw/ddraw_private.h"
#include <hostcheck.h>

WINE_DEFAULT_DEBUG_CHANNEL(ddraw);

#define PRIMARY (DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_FRONTBUFFER | DDSCAPS_VIDEOMEMORY)

static int Device, Texture, cTries;
static unsigned int Renders, Samples;
static struct wined3d_resource_desc Created;
static HRESULT hrMemory;
static const struct wined3d_parent_ops ddraw_texture_wined3d_parent_ops, ddraw_surface_wined3d_parent_ops;
const struct wined3d_parent_ops ddraw_null_wined3d_parent_ops;

static void ddraw_surface_init(struct ddraw_surface *surface, struct ddraw *ddraw, struct wined3d_texture *wined3d_texture, unsigned int sub_resource_idx) { }
static void ddraw_surface_sync_color_keys(struct ddraw_surface *surface) { }
static HRESULT ddraw_surface_reserve_memory(struct wined3d_texture *wined3d_texture, unsigned int count) { return DD_OK; }
#include "ddraw_surface_create.h"

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
void ddraw_update_lost_surfaces(struct ddraw *ddraw) { }
unsigned int CDECL wined3d_calculate_format_pitch(const struct wined3d_adapter *p, enum wined3d_format_id Format, unsigned int Width) { return Width; }
void CDECL wined3d_texture_get_pitch(const struct wined3d_texture *p, unsigned int Level, unsigned int *pRow, unsigned int *pSlice) { *pRow = *pSlice = 640; }
ULONG CDECL wined3d_texture_incref(struct wined3d_texture *p) { return 1; }
ULONG CDECL wined3d_texture_decref(struct wined3d_texture *p) { return 1; }
ULONG CDECL wined3d_device_incref(struct wined3d_device *p) { return 1; }
struct wined3d_resource * CDECL wined3d_texture_get_resource(struct wined3d_texture *p) { return (struct wined3d_resource *)p; }
void CDECL wined3d_resource_set_parent(struct wined3d_resource *p, void *Parent, const struct wined3d_parent_ops *pOps) { }
void CDECL wined3d_texture_set_sub_resource_parent(struct wined3d_texture *p, unsigned int i, void *Parent, const struct wined3d_parent_ops *pOps) { }
void * CDECL wined3d_texture_get_sub_resource_parent(struct wined3d_texture *p, unsigned int i) { return NULL; }
HRESULT CDECL wined3d_texture_get_sub_resource_desc(const struct wined3d_texture *p, unsigned int i, struct wined3d_sub_resource_desc *pDesc) { return DD_OK; }
HRESULT CDECL wined3d_texture_update_desc(struct wined3d_texture *p, unsigned int i, void *pMemory, unsigned int Pitch) { return DD_OK; }

/* The rules of resource_init() and of a driver that samples only square textures */
HRESULT CDECL wined3d_texture_create(struct wined3d_device *p, const struct wined3d_resource_desc *pDesc, UINT Layers, UINT Levels, uint32_t Flags,
                                     const struct wined3d_sub_resource_data *pData, void *Parent, const struct wined3d_parent_ops *pOps, struct wined3d_texture **ppTexture)
{
    unsigned int Bytes = pDesc->format == WINED3DFMT_P8_UINT ? 1 : pDesc->format == WINED3DFMT_B5G6R5_UNORM ? 2 : 4;

    cTries++;
    if (FAILED(hrMemory))
        return hrMemory;
    if ((pDesc->bind_flags & WINED3D_BIND_SHADER_RESOURCE) && (pDesc->width != pDesc->height || !(Samples & Bytes)))
        return WINED3DERR_INVALIDCALL;
    if ((pDesc->bind_flags & WINED3D_BIND_RENDER_TARGET) && !(Renders & Bytes))
        return WINED3DERR_INVALIDCALL;
    Created = *pDesc;
    *ppTexture = (struct wined3d_texture *)&Texture;
    return WINED3D_OK;
}

static HRESULT Create(unsigned int Version, DWORD Caps, DWORD Bits)
{
    struct ddraw Ddraw = { .wined3d_device = (struct wined3d_device *)&Device };
    struct ddraw_texture *p = calloc(1, sizeof(*p));
    DDPIXELFORMAT *pFormat = &p->surface_desc.ddpfPixelFormat;
    HRESULT hr;

    list_init(&Ddraw.surface_list);
    p->version = Version;
    p->surface_desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    p->surface_desc.dwWidth = 640;
    p->surface_desc.dwHeight = 480;
    p->surface_desc.ddsCaps.dwCaps = Caps;
    pFormat->dwSize = sizeof(*pFormat);
    pFormat->dwFlags = Bits == 8 ? DDPF_RGB | DDPF_PALETTEINDEXED8 : DDPF_RGB;
    pFormat->dwRGBBitCount = Bits;
    pFormat->dwRBitMask = Bits == 16 ? 0xf800 : Bits == 32 ? 0xff0000 : 0;
    pFormat->dwGBitMask = Bits == 16 ? 0x07e0 : Bits == 32 ? 0x00ff00 : 0;
    pFormat->dwBBitMask = Bits == 16 ? 0x001f : Bits == 32 ? 0x0000ff : 0;
    memset(&Created, 0, sizeof(Created));
    cTries = 0;
    hr = ddraw_texture_init(p, &Ddraw, 1, 1, false, false, true);
    if (SUCCEEDED(hr))
        free(p->root);
    free(p);
    return hr;
}

int main(void)
{
    Renders = Samples = 2;
    HOST_CHECK(Create(1, PRIMARY, 16) == DD_OK && Created.bind_flags == WINED3D_BIND_RENDER_TARGET);
    HOST_CHECK_MSG(Create(1, PRIMARY, 8) == DD_OK, "a palette display surface without 3D");
    HOST_CHECK(Created.format == WINED3DFMT_P8_UINT && !Created.bind_flags);
    HOST_CHECK(Created.access == (WINED3D_RESOURCE_ACCESS_GPU | WINED3D_RESOURCE_ACCESS_MAP_R | WINED3D_RESOURCE_ACCESS_MAP_W));
    HOST_CHECK_MSG(Create(1, PRIMARY, 32) == DD_OK && !Created.bind_flags, "a 32-bit display surface of a 16-bit engine");
    HOST_CHECK(Create(7, PRIMARY, 8) == DD_OK && !Created.bind_flags);
    HOST_CHECK(Create(1, (PRIMARY & ~DDSCAPS_PRIMARYSURFACE) | DDSCAPS_BACKBUFFER, 8) == DD_OK && !Created.bind_flags);

    HOST_CHECK_MSG(Create(1, PRIMARY | DDSCAPS_3DDEVICE, 8) == WINED3DERR_INVALIDCALL, "3D that was asked for is not dropped");
    HOST_CHECK(Create(7, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY, 8) == WINED3DERR_INVALIDCALL);
    HOST_CHECK(Create(1, DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY, 8) == WINED3DERR_INVALIDCALL && cTries == 1);

    Renders = 7;
    HOST_CHECK_MSG(Create(1, PRIMARY, 8) == DD_OK && Created.bind_flags == WINED3D_BIND_RENDER_TARGET, "a format that can be rendered keeps 3D");

    hrMemory = WINED3DERR_OUTOFVIDEOMEMORY;
    HOST_CHECK(Create(1, PRIMARY, 8) == WINED3DERR_OUTOFVIDEOMEMORY);
    return HOST_CHECK_DONE();
}
