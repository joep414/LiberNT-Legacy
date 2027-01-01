/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel services of an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define DIRECT3D_VERSION 0x0900
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winternl.h>
#include <objbase.h>
#include <winddi.h>
#include <d3dhal.h>
#include <d3d9caps.h>
#include <d3dnthal.h>
#include <d3dkmthk.h>
#include <prntfont.h>
#include <ntgdityp.h>
#include <psdk/ntgdi.h>

#include "xddm_kernel.h"

#define XDDM_RUNTIME_VERSION 0x0902
#define XDDM_MAX_DEPTH_FORMATS 32
#define XDDM_VERTEX_BUFFER DDSCAPS2_RESERVED1
#define XDDM_INDEX_BUFFER DDSCAPS2_RESERVED3
#define XDDM_COLOUR_OPERATIONS (D3DFORMAT_OP_OFFSCREEN_RENDERTARGET | D3DFORMAT_OP_SAME_FORMAT_RENDERTARGET)
#define XDDM_DISPLAY_OPERATIONS (D3DFORMAT_OP_DISPLAYMODE | D3DFORMAT_OP_3DACCELERATION)
#define XDDM_3D_CAPS (DDSCAPS_TEXTURE | DDSCAPS_3DDEVICE | DDSCAPS_ZBUFFER)
#define XDDM_LOCAL_CAPS (DDSCAPS_PRIMARYSURFACE | DDSCAPS_3DDEVICE | DDSCAPS_ZBUFFER | DDSCAPS_LOCALVIDMEM)
#define XDDM_MIP_CAPS (D3DPTFILTERCAPS_MIPFPOINT | D3DPTFILTERCAPS_MIPFLINEAR)

C_ASSERT(sizeof(D3DCAPS8) == FIELD_OFFSET(D3DCAPS9, DevCaps2));

static const struct
{
    DWORD format, flags, bits, masks[4];
}
pixel_formats[] =
{
    { D3DFMT_R8G8B8, DDPF_RGB, 24, { 0xff0000, 0xff00, 0xff, 0 } },
    { D3DFMT_A8R8G8B8, DDPF_RGB | DDPF_ALPHAPIXELS, 32, { 0xff0000, 0xff00, 0xff, 0xff000000 } },
    { D3DFMT_X8R8G8B8, DDPF_RGB, 32, { 0xff0000, 0xff00, 0xff, 0 } },
    { D3DFMT_R5G6B5, DDPF_RGB, 16, { 0xf800, 0x7e0, 0x1f, 0 } },
    { D3DFMT_X1R5G5B5, DDPF_RGB, 16, { 0x7c00, 0x3e0, 0x1f, 0 } },
    { D3DFMT_A1R5G5B5, DDPF_RGB | DDPF_ALPHAPIXELS, 16, { 0x7c00, 0x3e0, 0x1f, 0x8000 } },
    { D3DFMT_A4R4G4B4, DDPF_RGB | DDPF_ALPHAPIXELS, 16, { 0xf00, 0xf0, 0xf, 0xf000 } },
    { D3DFMT_R3G3B2, DDPF_RGB, 8, { 0xe0, 0x1c, 0x3, 0 } },
    { D3DFMT_A8, DDPF_ALPHA, 8, { 0, 0, 0, 0 } },
    { D3DFMT_A8R3G3B2, DDPF_RGB | DDPF_ALPHAPIXELS, 16, { 0xe0, 0x1c, 0x3, 0xff00 } },
    { D3DFMT_X4R4G4B4, DDPF_RGB, 16, { 0xf00, 0xf0, 0xf, 0 } },
    { D3DFMT_A8P8, DDPF_RGB | DDPF_PALETTEINDEXED8 | DDPF_ALPHAPIXELS, 16, { 0, 0, 0, 0xff00 } },
    { D3DFMT_P8, DDPF_RGB | DDPF_PALETTEINDEXED8, 8, { 0, 0, 0, 0 } },
    { D3DFMT_L8, DDPF_LUMINANCE, 8, { 0xff, 0, 0, 0 } },
    { D3DFMT_A8L8, DDPF_LUMINANCE | DDPF_ALPHAPIXELS, 16, { 0xff, 0, 0, 0xff00 } },
    { D3DFMT_A4L4, DDPF_LUMINANCE | DDPF_ALPHAPIXELS, 8, { 0xf, 0, 0, 0xf0 } },
    { D3DFMT_V8U8, DDPF_BUMPDUDV, 16, { 0xff, 0xff00, 0, 0 } },
    { D3DFMT_L6V5U5, DDPF_BUMPDUDV | DDPF_BUMPLUMINANCE, 16, { 0x1f, 0x3e0, 0xfc00, 0 } },
    { D3DFMT_X8L8V8U8, DDPF_BUMPDUDV | DDPF_BUMPLUMINANCE, 32, { 0xff, 0xff00, 0xff0000, 0 } },
    { D3DFMT_D16, DDPF_ZBUFFER, 16, { 0, 0xffff, 0, 0 } },
    { D3DFMT_D15S1, DDPF_ZBUFFER | DDPF_STENCILBUFFER, 16, { 1, 0xfffe, 0x1, 0 } },
    { D3DFMT_D24X8, DDPF_ZBUFFER, 32, { 0, 0xffffff00, 0, 0 } },
    { D3DFMT_D24S8, DDPF_ZBUFFER | DDPF_STENCILBUFFER, 32, { 8, 0xffffff00, 0xff, 0 } },
    { D3DFMT_D24X4S4, DDPF_ZBUFFER | DDPF_STENCILBUFFER, 32, { 4, 0xffffff00, 0xf, 0 } },
    { D3DFMT_D32, DDPF_ZBUFFER, 32, { 0, 0xffffffff, 0, 0 } },
};

static unsigned int count_bits(DWORD value)
{
    unsigned int count = 0;

    for (; value; value &= value - 1)
        ++count;
    return count;
}

static DWORD depth_format(const DDPIXELFORMAT *format)
{
    unsigned int stencil = format->dwFlags & DDPF_STENCILBUFFER ? format->dwStencilBitDepth : 0;
    unsigned int depth = format->dwZBitMask ? count_bits(format->dwZBitMask) : format->dwZBufferBitDepth - stencil;

    if (stencil)
        return depth == 15 && stencil == 1 ? D3DFMT_D15S1 : depth != 24 ? D3DFMT_UNKNOWN
                : stencil == 8 ? D3DFMT_D24S8 : stencil == 4 ? D3DFMT_D24X4S4 : D3DFMT_UNKNOWN;
    return depth == 16 ? D3DFMT_D16 : depth == 24 ? D3DFMT_D24X8 : depth == 32 ? D3DFMT_D32 : D3DFMT_UNKNOWN;
}

DWORD xddm_format_from_pixel_format(const DDPIXELFORMAT *format)
{
    const DWORD ignored = DDPF_COMPRESSED | DDPF_ALPHAPREMULT;
    unsigned int i;

    if (format->dwFlags & (DDPF_FOURCC | DDPF_D3DFORMAT))
        return format->dwFourCC;
    if (format->dwFlags & DDPF_ZBUFFER)
        return depth_format(format);
    for (i = 0; i < ARRAY_SIZE(pixel_formats); ++i)
    {
        if ((format->dwFlags & ~ignored) != pixel_formats[i].flags || format->dwRGBBitCount != pixel_formats[i].bits)
            continue;
        if ((format->dwFlags & (DDPF_PALETTEINDEXED8 | DDPF_ALPHA)) || (format->dwRBitMask == pixel_formats[i].masks[0]
                && format->dwGBitMask == pixel_formats[i].masks[1] && format->dwBBitMask == pixel_formats[i].masks[2]
                && (!(format->dwFlags & DDPF_ALPHAPIXELS) || format->dwRGBAlphaBitMask == pixel_formats[i].masks[3])))
            return pixel_formats[i].format;
    }
    return D3DFMT_UNKNOWN;
}

void xddm_format_to_pixel_format(DWORD format, DDPIXELFORMAT *pixel_format)
{
    unsigned int i;

    memset(pixel_format, 0, sizeof(*pixel_format));
    pixel_format->dwSize = sizeof(*pixel_format);
    for (i = 0; i < ARRAY_SIZE(pixel_formats); ++i)
    {
        if (pixel_formats[i].format != format)
            continue;
        pixel_format->dwFlags = pixel_formats[i].flags;
        pixel_format->dwRGBBitCount = pixel_formats[i].bits;
        pixel_format->dwRBitMask = pixel_formats[i].masks[0];
        pixel_format->dwGBitMask = pixel_formats[i].masks[1];
        pixel_format->dwBBitMask = pixel_formats[i].masks[2];
        pixel_format->dwRGBAlphaBitMask = pixel_formats[i].masks[3];
        return;
    }
    pixel_format->dwFlags = DDPF_FOURCC;
    pixel_format->dwFourCC = format;
}

const struct xddm_format *xddm_device_format(const struct xddm_device *device, DWORD format)
{
    unsigned int i;

    for (i = 0; i < device->info.format_count; ++i)
    {
        if (device->info.formats[i].format == format)
            return &device->info.formats[i];
    }
    return NULL;
}

static DWORD driver_info(struct xddm_device *device, const GUID *guid, void *data, DWORD size)
{
    DD_GETDRIVERINFODATA request;

    memset(&request, 0, sizeof(request));
    request.dwSize = sizeof(request);
    request.guidInfo = *guid;
    request.dwExpectedSize = size;
    request.lpvData = data;
    request.ddRVal = DDERR_GENERIC;
    if (NtGdiDdGetDriverInfo(device->object, &request) != DDHAL_DRIVER_HANDLED || request.ddRVal != DD_OK)
        return 0;
    return request.dwActualSize;
}

static BOOL driver_query(struct xddm_device *device, DWORD type, void *data, DWORD size)
{
    DD_GETDRIVERINFO2DATA *query = data;

    query->dwReserved = 0;
    query->dwMagic = D3DGDI2_MAGIC;
    query->dwType = type;
    query->dwExpectedSize = size;
    return driver_info(device, &GUID_DDStereoMode, data, size) == size;
}

static struct xddm_format *add_format(struct xddm_info *info, DWORD format, DWORD operations,
        const DDPIXELFORMAT *pixel_format)
{
    struct xddm_format *entry = &info->formats[info->format_count++];

    memset(entry, 0, sizeof(*entry));
    entry->format = format;
    entry->operations = operations;
    if (pixel_format)
    {
        entry->pixel_format = *pixel_format;
        entry->pixel_format.dwSize = sizeof(entry->pixel_format);
    }
    else
    {
        xddm_format_to_pixel_format(format, &entry->pixel_format);
    }
    return entry;
}

static struct xddm_format *find_or_add_format(struct xddm_info *info, DWORD format, const DDPIXELFORMAT *pixel_format)
{
    unsigned int i;

    for (i = 0; i < info->format_count; ++i)
    {
        if (info->formats[i].format == format)
            return &info->formats[i];
    }
    return add_format(info, format, 0, pixel_format);
}

static DWORD filter_caps(DWORD caps)
{
    DWORD result = caps & (D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MINFANISOTROPIC
            | D3DPTFILTERCAPS_MIPFPOINT | D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT
            | D3DPTFILTERCAPS_MAGFLINEAR | D3DPTFILTERCAPS_MAGFANISOTROPIC);

    if (result)
        return result;
    if (caps & D3DPTFILTERCAPS_NEAREST)
        result |= D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MAGFPOINT;
    if (caps & D3DPTFILTERCAPS_LINEAR)
        result |= D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MAGFLINEAR;
    if (caps & (D3DPTFILTERCAPS_MIPNEAREST | D3DPTFILTERCAPS_MIPLINEAR))
        result |= D3DPTFILTERCAPS_MIPFPOINT;
    if (caps & (D3DPTFILTERCAPS_LINEARMIPNEAREST | D3DPTFILTERCAPS_LINEARMIPLINEAR))
        result |= D3DPTFILTERCAPS_MIPFLINEAR;
    return result;
}

static void describe_level7_caps(D3DCAPS9 *caps, const D3DNTHALDEVICEDESC_V1 *desc,
        const D3DNTHAL_D3DEXTENDEDCAPS *extended)
{
    const D3DPRIMCAPS *triangle = &desc->dpcTriCaps;

    caps->DevCaps = desc->dwDevCaps & (D3DDEVCAPS_HWRASTERIZATION * 2 - 1);
    caps->PrimitiveMiscCaps = triangle->dwMiscCaps & (D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE
            | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW);
    caps->RasterCaps = triangle->dwRasterCaps & (D3DPRASTERCAPS_ZFOG * 2 - 1);
    caps->ZCmpCaps = triangle->dwZCmpCaps;
    caps->SrcBlendCaps = triangle->dwSrcBlendCaps;
    caps->DestBlendCaps = triangle->dwDestBlendCaps;
    caps->AlphaCmpCaps = triangle->dwAlphaCmpCaps;
    caps->ShadeCaps = triangle->dwShadeCaps;
    caps->TextureCaps = triangle->dwTextureCaps & (D3DPTEXTURECAPS_VOLUMEMAP - 1);
    caps->TextureFilterCaps = filter_caps(triangle->dwTextureFilterCaps);
    caps->TextureAddressCaps = triangle->dwTextureAddressCaps;
    if (caps->TextureCaps & D3DPTEXTURECAPS_CUBEMAP)
        caps->CubeTextureFilterCaps = caps->TextureFilterCaps;
    if (caps->TextureFilterCaps & XDDM_MIP_CAPS)
        caps->TextureCaps |= D3DPTEXTURECAPS_MIPMAP
                | (caps->TextureCaps & D3DPTEXTURECAPS_CUBEMAP ? D3DPTEXTURECAPS_MIPCUBEMAP : 0);

    caps->MaxTextureWidth = extended->dwMaxTextureWidth ? extended->dwMaxTextureWidth : 256;
    caps->MaxTextureHeight = extended->dwMaxTextureHeight ? extended->dwMaxTextureHeight : 256;
    caps->MaxTextureRepeat = extended->dwMaxTextureRepeat;
    caps->MaxTextureAspectRatio = extended->dwMaxTextureAspectRatio;
    caps->MaxAnisotropy = extended->dwMaxAnisotropy;
    caps->MaxVertexW = extended->dvMaxVertexW;
    caps->GuardBandLeft = extended->dvGuardBandLeft;
    caps->GuardBandTop = extended->dvGuardBandTop;
    caps->GuardBandRight = extended->dvGuardBandRight;
    caps->GuardBandBottom = extended->dvGuardBandBottom;
    caps->ExtentsAdjust = extended->dvExtentsAdjust;
    caps->StencilCaps = extended->dwStencilCaps;
    caps->FVFCaps = extended->dwFVFCaps;
    caps->TextureOpCaps = extended->dwTextureOpCaps;
    caps->MaxTextureBlendStages = max(1, extended->wMaxTextureBlendStages);
    caps->MaxSimultaneousTextures = max(1, extended->wMaxSimultaneousTextures);
    caps->VertexProcessingCaps = extended->dwVertexProcessingCaps;
    caps->MaxActiveLights = extended->dwMaxActiveLights;
    caps->MaxUserClipPlanes = extended->wMaxUserClipPlanes;
    caps->MaxVertexBlendMatrices = extended->wMaxVertexBlendMatrices;
    caps->MaxPointSize = 1.0f;
    caps->MaxPrimitiveCount = caps->MaxVertexIndex = 0xffff;
    caps->VertexShaderVersion = D3DVS_VERSION(0, 0);
    caps->PixelShaderVersion = D3DPS_VERSION(0, 0);
}

static DWORD render_depth(const DDPIXELFORMAT *format)
{
    if (!(format->dwFlags & DDPF_RGB) || (format->dwFlags & DDPF_PALETTEINDEXED8))
        return 0;
    switch (format->dwRGBBitCount)
    {
        case 16: return DDBD_16;
        case 24: return DDBD_24;
        case 32: return DDBD_32;
        default: return 0;
    }
}

static void describe_level7_formats(struct xddm_info *info, const D3DNTHAL_GLOBALDRIVERDATA *global,
        const DDSURFACEDESC *textures, const DDPIXELFORMAT *display, const DDPIXELFORMAT *depth,
        unsigned int depth_count)
{
    const DWORD texture_operations = D3DFORMAT_OP_TEXTURE
            | (info->caps.TextureCaps & D3DPTEXTURECAPS_CUBEMAP ? D3DFORMAT_OP_CUBETEXTURE : 0);
    struct xddm_format *entry;
    unsigned int i;
    DWORD format;

    for (i = 0; i < global->dwNumTextureFormats; ++i)
    {
        if ((format = xddm_format_from_pixel_format(&textures[i].ddpfPixelFormat)) == D3DFMT_UNKNOWN)
            continue;
        entry = find_or_add_format(info, format, &textures[i].ddpfPixelFormat);
        entry->operations |= texture_operations;
        if (render_depth(&entry->pixel_format) & global->hwCaps.dwDeviceRenderBitDepth)
            entry->operations |= XDDM_COLOUR_OPERATIONS;
    }
    if (info->display_format != D3DFMT_UNKNOWN && (render_depth(display) & global->hwCaps.dwDeviceRenderBitDepth))
        find_or_add_format(info, info->display_format, display)->operations
                |= XDDM_COLOUR_OPERATIONS | XDDM_DISPLAY_OPERATIONS;

    for (i = 0; i < depth_count; ++i)
    {
        if ((format = xddm_format_from_pixel_format(&depth[i])) != D3DFMT_UNKNOWN)
            find_or_add_format(info, format, &depth[i])->operations |= D3DFORMAT_OP_ZSTENCIL;
    }
    if (depth_count)
        return;
    if (global->hwCaps.dwDeviceZBufferBitDepth & DDBD_16)
        find_or_add_format(info, D3DFMT_D16, NULL)->operations |= D3DFORMAT_OP_ZSTENCIL;
    if (global->hwCaps.dwDeviceZBufferBitDepth & DDBD_24)
        find_or_add_format(info, D3DFMT_D24X8, NULL)->operations |= D3DFORMAT_OP_ZSTENCIL;
    if (global->hwCaps.dwDeviceZBufferBitDepth & DDBD_32)
        find_or_add_format(info, D3DFMT_D32, NULL)->operations |= D3DFORMAT_OP_ZSTENCIL;
}

static BOOL query_formats(struct xddm_device *device, struct xddm_info *info, const DDPIXELFORMAT *depth,
        unsigned int depth_count)
{
    DD_GETFORMATCOUNTDATA count;
    struct xddm_format *entry;
    DD_GETFORMATDATA data;
    unsigned int i, j;
    DWORD format;

    memset(&count, 0, sizeof(count));
    count.dwReserved = XDDM_RUNTIME_VERSION;
    if (!driver_query(device, D3DGDI2_TYPE_GETFORMATCOUNT, &count, sizeof(count))
            || !count.dwFormatCount || count.dwFormatCount > 0x1000)
        return FALSE;
    free(info->formats);
    info->format_count = 0;
    if (!(info->formats = calloc(count.dwFormatCount, sizeof(*info->formats))))
        return FALSE;
    for (i = 0; i < count.dwFormatCount; ++i)
    {
        memset(&data, 0, sizeof(data));
        data.dwFormatIndex = i;
        data.format.dwSize = XDDM_RUNTIME_VERSION;
        if (!driver_query(device, D3DGDI2_TYPE_GETFORMAT, &data, sizeof(data)))
            continue;
        if ((format = xddm_format_from_pixel_format(&data.format)) == D3DFMT_UNKNOWN)
            continue;
        entry = find_or_add_format(info, format, NULL);
        entry->operations |= data.format.dwOperations;
        entry->flip_samples |= data.format.MultiSampleCaps.wFlipMSTypes;
        entry->blt_samples |= data.format.MultiSampleCaps.wBltMSTypes;
        for (j = 0; j < depth_count; ++j)
        {
            if (xddm_format_from_pixel_format(&depth[j]) != format)
                continue;
            entry->pixel_format = depth[j];
            entry->pixel_format.dwSize = sizeof(entry->pixel_format);
        }
    }
    return info->format_count != 0;
}

static void query_queries(struct xddm_device *device, struct xddm_info *info)
{
    DD_GETD3DQUERYCOUNTDATA count;
    DD_GETD3DQUERYDATA data;
    unsigned int i;

    memset(&count, 0, sizeof(count));
    if (!driver_query(device, D3DGDI2_TYPE_GETD3DQUERYCOUNT, &count, sizeof(count))
            || !count.dwNumQueries || count.dwNumQueries > 0x100
            || !(info->queries = calloc(count.dwNumQueries, sizeof(*info->queries))))
        return;
    for (i = 0; i < count.dwNumQueries; ++i)
    {
        memset(&data, 0, sizeof(data));
        data.dwQueryIndex = i;
        if (driver_query(device, D3DGDI2_TYPE_GETD3DQUERY, &data, sizeof(data)))
            info->queries[info->query_count++] = data.QueryType;
    }
}

static BOOL query_new_driver(struct xddm_device *device, struct xddm_info *info, const DDPIXELFORMAT *depth,
        unsigned int depth_count)
{
    union
    {
        DD_GETDRIVERINFO2DATA query;
        D3DCAPS8 caps8;
        D3DCAPS9 caps9;
    } data;
    DD_DXVERSION version;

    memset(&version, 0, sizeof(version));
    version.dwDXVersion = XDDM_RUNTIME_VERSION;
    driver_query(device, D3DGDI2_TYPE_DXVERSION, &version, sizeof(version));

    memset(&data, 0, sizeof(data));
    if (driver_query(device, D3DGDI2_TYPE_GETD3DCAPS9, &data, sizeof(data.caps9)))
    {
        info->level = 9;
    }
    else
    {
        memset(&data, 0, sizeof(data));
        if (!driver_query(device, D3DGDI2_TYPE_GETD3DCAPS8, &data, sizeof(data.caps8)))
            return TRUE;
        info->level = 8;
        data.caps9.NumberOfAdaptersInGroup = 1;
        data.caps9.NumSimultaneousRTs = 1;
    }
    info->caps = data.caps9;
    info->caps.DeviceType = D3DDEVTYPE_HAL;
    info->caps.AdapterOrdinal = 0;
    if (info->level == 9)
        query_queries(device, info);
    return query_formats(device, info, depth, depth_count);
}

static void info_cleanup(struct xddm_info *info)
{
    free(info->formats);
    free(info->queries);
    memset(info, 0, sizeof(*info));
}

static BOOL query_3d(struct xddm_device *device, struct xddm_info *info, const DD_HALINFO *hal,
        const D3DNTHAL_GLOBALDRIVERDATA *global)
{
    struct
    {
        DWORD count;
        DDPIXELFORMAT formats[XDDM_MAX_DEPTH_FORMATS];
    } depth;
    DWORD callback_flags[3], heap_count, fourcc_count, size;
    D3DNTHAL_GLOBALDRIVERDATA current;
    D3DNTHAL_D3DEXTENDEDCAPS extended;
    DDSURFACEDESC *textures = NULL;
    BOOL result = FALSE;
    DD_HALINFO ignored;

    if (global->dwNumTextureFormats > 0x1000)
        return FALSE;
    if (global->dwNumTextureFormats)
    {
        if (!(textures = calloc(global->dwNumTextureFormats, sizeof(*textures))))
            return FALSE;
        if (!NtGdiDdQueryDirectDrawObject(device->object, &ignored, callback_flags, NULL, &current, NULL, textures,
                &heap_count, NULL, &fourcc_count, NULL) || current.dwNumTextureFormats != global->dwNumTextureFormats)
            goto done;
    }
    memset(&extended, 0, sizeof(extended));
    if (!driver_info(device, &GUID_D3DExtendedCaps, &extended, sizeof(extended)))
        memset(&extended, 0, sizeof(extended));
    memset(&depth, 0, sizeof(depth));
    size = driver_info(device, &GUID_ZPixelFormats, &depth, sizeof(depth));
    size = min(size, sizeof(depth));
    depth.count = size < sizeof(depth.count) ? 0
            : min(depth.count, (size - sizeof(depth.count)) / sizeof(depth.formats[0]));

    if (!(info->formats = calloc(global->dwNumTextureFormats + depth.count + 4, sizeof(*info->formats))))
        goto done;
    info->level = 7;
    info->max_vertex_count = global->hwCaps.dwMaxVertexCount;
    describe_level7_caps(&info->caps, &global->hwCaps, &extended);
    describe_level7_formats(info, global, textures, &hal->vmiData.ddpfDisplay, depth.formats, depth.count);
    result = !(hal->dwFlags & DDHALINFO_GETDRIVERINFO2) || query_new_driver(device, info, depth.formats, depth.count);

done:
    free(textures);
    return result;
}

static BOOL query_device(struct xddm_device *device)
{
    DWORD callback_flags[3], heap_count, fourcc_count;
    D3DNTHAL_GLOBALDRIVERDATA global;
    struct xddm_info info;
    DD_HALINFO hal;

    memset(&hal, 0, sizeof(hal));
    memset(&info, 0, sizeof(info));
    memset(&global, 0, sizeof(global));
    if (!NtGdiDdQueryDirectDrawObject(device->object, &hal, callback_flags, NULL, &global, NULL, NULL,
            &heap_count, NULL, &fourcc_count, NULL))
        return FALSE;
    info.caps1 = hal.ddCaps.dwCaps;
    info.caps2 = hal.ddCaps.dwCaps2;
    info.colour_key_caps = hal.ddCaps.dwCKeyCaps;
    info.fx_caps = hal.ddCaps.dwFXCaps;
    info.surface_caps = hal.ddCaps.ddsCaps.dwCaps;
    info.width = hal.vmiData.dwDisplayWidth;
    info.height = hal.vmiData.dwDisplayHeight;
    info.display_format = xddm_format_from_pixel_format(&hal.vmiData.ddpfDisplay);
    if ((info.caps1 & DDCAPS_3D) && query_3d(device, &info, &hal, &global))
    {
        info.usable = TRUE;
        info.nonlocal = (info.caps2 & DDCAPS2_NONLOCALVIDMEM) && (info.caps.DevCaps & D3DDEVCAPS_TEXTURENONLOCALVIDMEM);
        info.caps.DeviceType = D3DDEVTYPE_HAL;
        info.caps.Caps |= info.caps1 & D3DCAPS_READ_SCANLINE;
    }
    else
    {
        free(info.formats);
        free(info.queries);
        info.formats = NULL;
        info.queries = NULL;
        info.format_count = info.query_count = 0;
    }
    info_cleanup(&device->info);
    device->info = info;
    return TRUE;
}

struct xddm_device *xddm_device_create(HDC dc)
{
    struct xddm_device *device;

    if (!(device = calloc(1, sizeof(*device))))
        return NULL;
    device->refcount = 1;
    device->first_free_id = 1;
    InitializeCriticalSection(&device->lock);
    if ((device->object = NtGdiDdCreateDirectDrawObject(dc)) && query_device(device))
        return device;
    xddm_device_decref(device);
    return NULL;
}

void xddm_device_incref(struct xddm_device *device)
{
    InterlockedIncrement(&device->refcount);
}

void xddm_device_decref(struct xddm_device *device)
{
    LONG refcount = InterlockedDecrement(&device->refcount);

    assert(refcount >= 0);
    if (refcount)
        return;
    if (device->object)
        NtGdiDdDeleteDirectDrawObject(device->object);
    info_cleanup(&device->info);
    DeleteCriticalSection(&device->lock);
    free(device);
}

HRESULT xddm_device_restore(struct xddm_device *device, BOOL *new_mode)
{
    BOOL changed = FALSE;

    if (!NtGdiDdReenableDirectDrawObject(device->object, &changed))
        return DDERR_WRONGMODE;
    if (new_mode)
        *new_mode = changed;
    if (changed)
        ++device->mode;
    return !changed || query_device(device) ? DD_OK : DDERR_WRONGMODE;
}

HRESULT xddm_device_set_exclusive(struct xddm_device *device, BOOL exclusive)
{
    DD_SETEXCLUSIVEMODEDATA data;

    memset(&data, 0, sizeof(data));
    data.dwEnterExcl = exclusive;
    data.ddRVal = DDERR_GENERIC;
    return NtGdiDdSetExclusiveMode(device->object, &data) == DDHAL_DRIVER_HANDLED ? data.ddRVal : DDERR_UNSUPPORTED;
}

BOOL xddm_device_memory(struct xddm_device *device, DWORD caps, DWORD *total, DWORD *available)
{
    DD_GETAVAILDRIVERMEMORYDATA data;

    memset(&data, 0, sizeof(data));
    data.DDSCaps.dwCaps = caps;
    data.ddRVal = DDERR_GENERIC;
    if (NtGdiDdGetAvailDriverMemory(device->object, &data) != DDHAL_DRIVER_HANDLED || data.ddRVal != DD_OK)
        return FALSE;
    *total = data.dwTotal;
    *available = data.dwFree;
    return TRUE;
}

HRESULT xddm_device_wait_vertical_blank(struct xddm_device *device)
{
    DD_WAITFORVERTICALBLANKDATA data;

    memset(&data, 0, sizeof(data));
    data.dwFlags = DDWAITVB_BLOCKBEGIN;
    data.ddRVal = DDERR_GENERIC;
    return NtGdiDdWaitForVerticalBlank(device->object, &data) == DDHAL_DRIVER_HANDLED ? data.ddRVal : DDERR_UNSUPPORTED;
}

DWORD xddm_device_allocate_id(struct xddm_device *device)
{
    DWORD id, result = 0;

    EnterCriticalSection(&device->lock);
    for (id = device->first_free_id; id <= XDDM_MAX_SURFACE_ID && !result; ++id)
    {
        if (device->ids[id / 32] & (1u << (id % 32)))
            continue;
        device->ids[id / 32] |= 1u << (id % 32);
        device->first_free_id = id + 1;
        result = id;
    }
    LeaveCriticalSection(&device->lock);
    return result;
}

void xddm_device_free_id(struct xddm_device *device, DWORD id)
{
    if (!id)
        return;
    EnterCriticalSection(&device->lock);
    assert(id <= XDDM_MAX_SURFACE_ID && (device->ids[id / 32] & (1u << (id % 32))));
    device->ids[id / 32] &= ~(1u << (id % 32));
    device->first_free_id = min(device->first_free_id, id);
    LeaveCriticalSection(&device->lock);
}

static LONG compressed_pitch(const struct xddm_surface *surface, DWORD format, LONG pitch)
{
    LONG row, rows;

    if (format != D3DFMT_DXT1 && format != D3DFMT_DXT2 && format != D3DFMT_DXT3
            && format != D3DFMT_DXT4 && format != D3DFMT_DXT5)
        return pitch;
    row = (surface->width + 3) / 4 * (format == D3DFMT_DXT1 ? 8 : 16);
    rows = (surface->height + 3) / 4;
    return pitch < row || pitch >= row * rows ? row : pitch;
}

static DWORD surface_caps(const struct xddm_resource *resource, unsigned int index)
{
    const struct xddm_resource_desc *desc = &resource->desc;
    DWORD caps = resource->caps;

    if (resource->count > 1)
        caps |= DDSCAPS_COMPLEX;
    if (desc->levels > 1)
        caps |= DDSCAPS_MIPMAP;
    if (desc->buffers == 1)
        return caps;
    caps |= DDSCAPS_FLIP;
    if (!index)
        return caps | DDSCAPS_FRONTBUFFER;
    caps &= ~DDSCAPS_PRIMARYSURFACE;
    return index == 1 ? caps | DDSCAPS_BACKBUFFER : caps;
}

static DWORD surface_caps2(const struct xddm_resource *resource, unsigned int index)
{
    DWORD caps2 = resource->desc.caps2;

    if (index % resource->desc.levels)
        caps2 |= DDSCAPS2_MIPMAPSUBLEVEL;
    if (caps2 & DDSCAPS2_CUBEMAP)
        caps2 |= index ? DDSCAPS2_CUBEMAP_POSITIVEX << (index / resource->desc.levels) : DDSCAPS2_CUBEMAP_ALLFACES;
    return caps2;
}

static void attach_surfaces(const struct xddm_resource *resource)
{
    const struct xddm_surface *surfaces = resource->surfaces;
    unsigned int levels = resource->desc.levels, i;

    /* Drivers follow a flip chain until it ends, so the last buffer is not attached to the first. */
    for (i = 1; i < resource->count; ++i)
    {
        if (resource->desc.buffers > 1 || i % levels)
            NtGdiDdAttachSurface(surfaces[i - 1].handle, surfaces[i].handle);
        else
            NtGdiDdAttachSurface(surfaces[0].handle, surfaces[i].handle);
    }
}

static HRESULT place_resource(struct xddm_resource *resource)
{
    unsigned int count = resource->count, i;
    DD_CREATESURFACEDATA data;
    HANDLE *old, *handles;
    DDSURFACEDESC desc;
    struct
    {
        DD_SURFACE_GLOBAL global[XDDM_MAX_SURFACES];
        DD_SURFACE_LOCAL local[XDDM_MAX_SURFACES];
        DD_SURFACE_MORE more[XDDM_MAX_SURFACES];
        HANDLE old[XDDM_MAX_SURFACES], handles[XDDM_MAX_SURFACES];
    } *arrays;
    struct xddm_surface *surface;
    HRESULT hr;

    if (!(arrays = calloc(1, sizeof(*arrays))))
        return DDERR_OUTOFMEMORY;
    old = arrays->old;
    handles = arrays->handles;
    for (i = 0; i < count; ++i)
    {
        surface = &resource->surfaces[i];
        old[i] = surface->handle;
        arrays->global[i].wWidth = surface->width;
        arrays->global[i].wHeight = surface->height;
        arrays->global[i].ddpfSurface = resource->format.pixel_format;
        arrays->local[i].dwFlags = DDRAWISURF_HASPIXELFORMAT;
        arrays->local[i].ddsCaps.dwCaps = surface_caps(resource, i);
        arrays->more[i].ddsCapsEx.dwCaps2 = surface_caps2(resource, i);
        arrays->more[i].ddsCapsEx.dwCaps3 = resource->desc.samples;
        if (resource->desc.caps2 & DDSCAPS2_VOLUME)
            arrays->more[i].ddsCapsEx.dwVolumeDepth = surface->depth;
        arrays->more[i].dwMipMapCount = resource->desc.levels > 1 ? resource->desc.levels - i % resource->desc.levels : 0;
        arrays->more[i].dwSurfaceHandle = surface->id;
    }

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = resource->surfaces[0].width;
    desc.dwHeight = resource->surfaces[0].height;
    desc.ddpfPixelFormat = resource->format.pixel_format;
    desc.ddsCaps.dwCaps = surface_caps(resource, 0);
    if (resource->desc.levels > 1)
    {
        desc.dwFlags |= DDSD_MIPMAPCOUNT;
        desc.dwMipMapCount = resource->desc.levels;
    }
    if (resource->desc.buffers > 1)
    {
        desc.dwFlags |= DDSD_BACKBUFFERCOUNT;
        desc.dwBackBufferCount = resource->desc.buffers - 1;
    }

    memset(&data, 0, sizeof(data));
    data.dwSCnt = count;
    data.ddRVal = DDERR_GENERIC;
    hr = DDERR_UNSUPPORTED;
    if (NtGdiDdCreateSurface(resource->device->object, old, &desc, arrays->global, arrays->local, arrays->more, &data,
            handles) == DDHAL_DRIVER_HANDLED)
        hr = data.ddRVal;
    for (i = 0; hr == DD_OK && i < count; ++i)
    {
        surface = &resource->surfaces[i];
        surface->handle = handles[i];
        surface->pitch = compressed_pitch(surface, resource->format.format, arrays->global[i].lPitch);
        surface->slice_pitch = surface->pitch * surface->height;
        if ((resource->desc.caps2 & DDSCAPS2_VOLUME) && arrays->global[i].lSlicePitch)
            surface->slice_pitch = arrays->global[i].lSlicePitch;
    }
    free(arrays);
    if (hr != DD_OK)
        return hr;
    attach_surfaces(resource);
    if (!(resource->caps & XDDM_3D_CAPS))
        return DD_OK;
    return NtGdiDdCreateSurfaceEx(resource->device->object, resource->surfaces[0].handle, resource->surfaces[0].id);
}

static HRESULT flip(struct xddm_resource *resource, unsigned int target, DWORD flags)
{
    struct xddm_device *device = resource->device;
    DD_FLIPTOGDISURFACEDATA desktop;
    DD_FLIPDATA data;

    if (resource->shown == target)
        return DD_OK;
    if (!resource->shown != !target)
    {
        memset(&desktop, 0, sizeof(desktop));
        desktop.dwToGDI = !target;
        NtGdiDdFlipToGDISurface(device->object, &desktop);
    }
    for (;;)
    {
        memset(&data, 0, sizeof(data));
        data.dwFlags = flags & (DDFLIP_NOVSYNC | DDFLIP_INTERVAL2 | DDFLIP_INTERVAL3 | DDFLIP_INTERVAL4);
        data.ddRVal = DDERR_GENERIC;
        if (NtGdiDdFlip(resource->surfaces[resource->shown].handle, resource->surfaces[target].handle, NULL, NULL,
                &data) != DDHAL_DRIVER_HANDLED)
            return DDERR_UNSUPPORTED;
        if (data.ddRVal == DD_OK)
        {
            resource->shown = target;
            device->flipped = target ? resource : NULL;
            return DD_OK;
        }
        if (data.ddRVal != DDERR_WASSTILLDRAWING || (flags & DDFLIP_DONOTWAIT))
            return data.ddRVal;
        Sleep(0);
    }
}

HRESULT xddm_resource_flip(struct xddm_resource *resource, unsigned int target, DWORD flags)
{
    HRESULT hr;

    assert(target < resource->count);
    EnterCriticalSection(&resource->device->lock);
    hr = flip(resource, target, flags);
    LeaveCriticalSection(&resource->device->lock);
    return hr;
}

void xddm_device_show_desktop(struct xddm_device *device)
{
    EnterCriticalSection(&device->lock);
    if (device->flipped)
        flip(device->flipped, 0, 0);
    LeaveCriticalSection(&device->lock);
}

static void forget_flip(struct xddm_resource *resource)
{
    EnterCriticalSection(&resource->device->lock);
    if (resource->device->flipped == resource)
        resource->device->flipped = NULL;
    resource->shown = 0;
    LeaveCriticalSection(&resource->device->lock);
}

static void delete_surfaces(struct xddm_resource *resource)
{
    unsigned int i;

    if (resource->shown)
        xddm_device_show_desktop(resource->device);
    forget_flip(resource);
    for (i = 0; i < resource->count; ++i)
    {
        if (!resource->surfaces[i].handle)
            continue;
        xddm_resource_unlock(resource, i);
        NtGdiDdDeleteSurfaceObject(resource->surfaces[i].handle);
        resource->surfaces[i].handle = NULL;
    }
}

HRESULT xddm_resource_create(struct xddm_device *device, const struct xddm_resource_desc *desc,
        struct xddm_resource **out)
{
    unsigned int count = desc->levels * desc->layers * desc->buffers, i, level;
    struct xddm_resource *resource;
    HRESULT hr = DD_OK;

    *out = NULL;
    assert(desc->levels && desc->layers && desc->buffers && (desc->buffers == 1 || desc->levels * desc->layers == 1));
    if (count > XDDM_MAX_SURFACES)
        return DDERR_INVALIDPARAMS;
    if (!(resource = calloc(1, FIELD_OFFSET(struct xddm_resource, surfaces[count]))))
        return DDERR_OUTOFMEMORY;
    xddm_device_incref(device);
    resource->device = device;
    resource->desc = *desc;
    resource->format = *desc->format;
    resource->desc.format = &resource->format;
    resource->count = count;
    for (i = 0; i < count && hr == DD_OK; ++i)
    {
        level = i % desc->levels;
        resource->surfaces[i].width = max(1, desc->width >> level);
        resource->surfaces[i].height = max(1, desc->height >> level);
        resource->surfaces[i].depth = max(1, desc->depth >> level);
        if (!(resource->surfaces[i].id = xddm_device_allocate_id(device)))
            hr = DDERR_OUTOFMEMORY;
    }

    if (hr == DD_OK)
    {
        resource->caps = desc->caps | DDSCAPS_VIDEOMEMORY;
        if (!(desc->caps & DDSCAPS_NONLOCALVIDMEM))
            resource->caps |= DDSCAPS_LOCALVIDMEM;
        hr = place_resource(resource);
        if (hr == DDERR_OUTOFVIDEOMEMORY && device->info.nonlocal && (desc->caps & DDSCAPS_TEXTURE)
                && !(desc->caps & XDDM_LOCAL_CAPS))
        {
            resource->caps ^= DDSCAPS_LOCALVIDMEM | DDSCAPS_NONLOCALVIDMEM;
            hr = place_resource(resource);
        }
    }
    if (hr != DD_OK)
    {
        xddm_resource_destroy(resource);
        return hr;
    }
    *out = resource;
    return DD_OK;
}

HRESULT xddm_resource_restore(struct xddm_resource *resource)
{
    unsigned int i;

    for (i = 0; i < resource->count; ++i)
    {
        if (resource->surfaces[i].locked)
            return DDERR_SURFACEBUSY;
    }
    forget_flip(resource);
    return place_resource(resource);
}

void xddm_resource_destroy(struct xddm_resource *resource)
{
    struct xddm_device *device = resource->device;
    unsigned int i;

    delete_surfaces(resource);
    for (i = 0; i < resource->count; ++i)
        xddm_device_free_id(device, resource->surfaces[i].id);
    free(resource);
    xddm_device_decref(device);
}

BOOL xddm_resource_lost(const struct xddm_resource *resource)
{
    DD_GETBLTSTATUSDATA data;

    memset(&data, 0, sizeof(data));
    data.dwFlags = DDGBS_ISBLTDONE;
    return NtGdiDdGetBltStatus(resource->surfaces[0].handle, &data) == DDHAL_DRIVER_HANDLED
            && data.ddRVal == DDERR_SURFACELOST;
}

static RECTL to_rectl(const RECT *rect)
{
    RECTL result = { rect->left, rect->top, rect->right, rect->bottom };

    return result;
}

static HRESULT lock_surface(HANDLE handle, const RECT *rect, DWORD flags, void **memory)
{
    DD_LOCKDATA data;

    for (;;)
    {
        memset(&data, 0, sizeof(data));
        data.dwFlags = flags & (DDLOCK_READONLY | DDLOCK_WRITEONLY | DDLOCK_NOOVERWRITE | DDLOCK_DISCARDCONTENTS);
        data.ddRVal = DDERR_GENERIC;
        if (rect)
        {
            data.bHasRect = TRUE;
            data.rArea = to_rectl(rect);
        }
        if (NtGdiDdLock(handle, &data, NULL) != DDHAL_DRIVER_HANDLED)
            return DDERR_GENERIC;
        if (data.ddRVal != DDERR_WASSTILLDRAWING || (flags & DDLOCK_DONOTWAIT))
            break;
        Sleep(0);
    }
    if (data.ddRVal == DD_OK)
        *memory = data.lpSurfData;
    return data.ddRVal;
}

static HRESULT unlock_surface(HANDLE handle)
{
    DD_UNLOCKDATA data;

    memset(&data, 0, sizeof(data));
    data.ddRVal = DDERR_GENERIC;
    return NtGdiDdUnlock(handle, &data) == DDHAL_DRIVER_HANDLED ? data.ddRVal : DDERR_GENERIC;
}

HRESULT xddm_resource_lock(struct xddm_resource *resource, unsigned int index, const RECT *rect, DWORD flags,
        struct xddm_mapping *mapping)
{
    struct xddm_surface *surface = &resource->surfaces[index];
    HRESULT hr;

    assert(index < resource->count);
    mapping->data = NULL;
    mapping->pitch = surface->pitch;
    mapping->slice_pitch = surface->slice_pitch;
    if (surface->locked)
        return DDERR_SURFACEBUSY;
    if ((hr = lock_surface(surface->handle, rect, flags, &mapping->data)) == DD_OK)
        surface->locked = TRUE;
    return hr;
}

HRESULT xddm_resource_unlock(struct xddm_resource *resource, unsigned int index)
{
    struct xddm_surface *surface = &resource->surfaces[index];

    assert(index < resource->count);
    if (!surface->locked)
        return DDERR_NOTLOCKED;
    surface->locked = FALSE;
    return unlock_surface(surface->handle);
}

HRESULT xddm_resource_colour_key(struct xddm_resource *resource, const DWORD *colour_key)
{
    DD_SETCOLORKEYDATA data;
    HRESULT hr = DD_OK;
    unsigned int i;

    for (i = 0; i < resource->count && hr == DD_OK; ++i)
    {
        memset(&data, 0, sizeof(data));
        data.dwFlags = DDCKEY_SRCBLT;
        data.ckNew.dwColorSpaceLowValue = data.ckNew.dwColorSpaceHighValue = *colour_key;
        data.ddRVal = DDERR_GENERIC;
        hr = NtGdiDdSetColorKey(resource->surfaces[i].handle, &data) == DDHAL_DRIVER_HANDLED
                ? data.ddRVal : DDERR_UNSUPPORTED;
    }
    return hr;
}

static HRESULT blit(HANDLE dst, HANDLE src, const DD_BLTDATA *request)
{
    DD_BLTDATA data;

    for (;;)
    {
        data = *request;
        data.ddRVal = DDERR_GENERIC;
        if (NtGdiDdBlt(dst, src, &data) != DDHAL_DRIVER_HANDLED)
            return DDERR_UNSUPPORTED;
        if (data.ddRVal != DDERR_WASSTILLDRAWING)
            return data.ddRVal;
        Sleep(0);
    }
}

HRESULT xddm_resource_fill(struct xddm_resource *resource, unsigned int index, const RECT *rect, DWORD value)
{
    BOOL depth = !!(resource->caps & DDSCAPS_ZBUFFER);
    DD_BLTDATA data;

    if (!(resource->device->info.caps1 & (depth ? DDCAPS_BLTDEPTHFILL : DDCAPS_BLTCOLORFILL)))
        return DDERR_UNSUPPORTED;
    memset(&data, 0, sizeof(data));
    data.rDest = data.rOrigDest = to_rectl(rect);
    data.dwFlags = depth ? DDBLT_DEPTHFILL : DDBLT_COLORFILL;
    data.bltFX.dwSize = sizeof(data.bltFX);
    data.bltFX.dwFillColor = value;
    return blit(resource->surfaces[index].handle, NULL, &data);
}

HRESULT xddm_resource_copy(struct xddm_resource *dst, unsigned int dst_index, const RECT *dst_rect,
        struct xddm_resource *src, unsigned int src_index, const RECT *src_rect, const DWORD *colour_key)
{
    DD_BLTDATA data;

    if (!(dst->device->info.caps1 & DDCAPS_BLT))
        return DDERR_UNSUPPORTED;
    memset(&data, 0, sizeof(data));
    data.rDest = data.rOrigDest = to_rectl(dst_rect);
    data.rSrc = data.rOrigSrc = to_rectl(src_rect);
    data.dwFlags = DDBLT_ROP;
    data.dwROPFlags = SRCCOPY;
    data.bltFX.dwSize = sizeof(data.bltFX);
    data.bltFX.dwROP = SRCCOPY;
    if (colour_key)
    {
        data.dwFlags |= DDBLT_KEYSRCOVERRIDE;
        data.bltFX.ddckSrcColorkey.dwColorSpaceLowValue = *colour_key;
        data.bltFX.ddckSrcColorkey.dwColorSpaceHighValue = *colour_key;
    }
    return blit(dst->surfaces[dst_index].handle, src->surfaces[src_index].handle, &data);
}

static HANDLE create_buffer(struct xddm_device *device, DWORD caps, DWORD caps2, DWORD id, DWORD size, void **memory)
{
    DD_CREATESURFACEDATA data;
    DD_SURFACE_GLOBAL global;
    HANDLE old = NULL, handle = NULL;
    DD_SURFACE_LOCAL local;
    DD_SURFACE_MORE more;
    DDSURFACEDESC desc;

    memset(&data, 0, sizeof(data));
    memset(&global, 0, sizeof(global));
    memset(&local, 0, sizeof(local));
    memset(&more, 0, sizeof(more));
    memset(&desc, 0, sizeof(desc));
    global.dwLinearSize = size;
    local.ddsCaps.dwCaps = DDSCAPS_EXECUTEBUFFER | caps;
    more.ddsCapsEx.dwCaps2 = caps2;
    more.dwSurfaceHandle = id;
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_LINEARSIZE;
    desc.dwLinearSize = size;
    desc.ddsCaps = local.ddsCaps;
    data.dwSCnt = 1;
    data.ddRVal = DDERR_GENERIC;
    if (NtGdiDdCreateD3DBuffer(device->object, &old, &desc, &global, &local, &more, &data, &handle)
            != DDHAL_DRIVER_HANDLED || data.ddRVal != DD_OK)
        return NULL;
    *memory = local.ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY ? (void *)global.fpVidMem : NULL;
    return handle;
}

void xddm_buffer_destroy(struct xddm_buffer *buffer)
{
    struct xddm_device *device = buffer->device;

    if (buffer->handle)
        NtGdiDdDestroyD3DBuffer(buffer->handle);
    if (buffer->id)
        xddm_device_free_id(device, buffer->id);
    free(buffer);
    xddm_device_decref(device);
}

HRESULT xddm_buffer_create(struct xddm_device *device, BOOL indices, DWORD hints, DWORD size, struct xddm_buffer **out)
{
    const DWORD kind = (indices ? XDDM_INDEX_BUFFER : XDDM_VERTEX_BUFFER) | hints;
    struct xddm_buffer *buffer;
    HRESULT hr;

    *out = NULL;
    if (!(buffer = calloc(1, sizeof(*buffer))))
        return DDERR_OUTOFMEMORY;
    xddm_device_incref(device);
    buffer->device = device;
    buffer->size = size;
    buffer->id = xddm_device_allocate_id(device);
    if (buffer->id && (device->info.level < 8 || device->info.caps.DevCaps & (indices ? D3DDEVCAPS_HWINDEXBUFFER : D3DDEVCAPS_HWVERTEXBUFFER)))
        buffer->handle = create_buffer(device, DDSCAPS_VIDEOMEMORY | DDSCAPS_WRITEONLY, kind, buffer->id, size,
                &buffer->memory);
    if (buffer->id && !buffer->handle)
        buffer->handle = create_buffer(device, DDSCAPS_SYSTEMMEMORY, kind, buffer->id, size, &buffer->memory);
    hr = buffer->handle ? NtGdiDdCreateSurfaceEx(device->object, buffer->handle, buffer->id) : DDERR_OUTOFMEMORY;
    if (hr != DD_OK)
    {
        xddm_buffer_destroy(buffer);
        return hr;
    }
    *out = buffer;
    return DD_OK;
}

HRESULT xddm_buffer_lock(struct xddm_buffer *buffer, DWORD flags, void **memory)
{
    *memory = buffer->memory;
    return buffer->memory ? DD_OK : lock_surface(buffer->handle, NULL, flags | DDLOCK_WRITEONLY, memory);
}

void xddm_buffer_unlock(struct xddm_buffer *buffer)
{
    if (!buffer->memory)
        unlock_surface(buffer->handle);
}

static HRESULT create_index_buffer(struct xddm_context *context, DWORD capacity)
{
    if (!(context->index_id = xddm_device_allocate_id(context->device))
            || !(context->index_buffer = create_buffer(context->device, DDSCAPS_SYSTEMMEMORY, XDDM_INDEX_BUFFER, context->index_id,
            capacity * sizeof(*context->indices), (void **)&context->indices)))
        return DDERR_OUTOFMEMORY;
    context->index_capacity = capacity;
    return NtGdiDdCreateSurfaceEx(context->device->object, context->index_buffer, context->index_id);
}

HRESULT xddm_context_create(struct xddm_device *device, DWORD version, const struct xddm_surface *colour,
        const struct xddm_surface *depth, DWORD command_capacity, DWORD index_capacity, struct xddm_context **out)
{
    D3DNTHAL_CONTEXTCREATEI data;
    struct xddm_context *context;
    HRESULT hr;

    *out = NULL;
    if (!(context = calloc(1, sizeof(*context))))
        return DDERR_OUTOFMEMORY;
    xddm_device_incref(device);
    context->device = device;
    context->command_capacity = command_capacity;
    if (!(context->command_buffer = create_buffer(device, DDSCAPS_SYSTEMMEMORY, 0, 0, command_capacity, (void **)&context->commands)))
    {
        xddm_context_destroy(context);
        return DDERR_OUTOFMEMORY;
    }
    if (index_capacity && (hr = create_index_buffer(context, index_capacity)) != DD_OK)
    {
        xddm_context_destroy(context);
        return hr;
    }
    memset(&data, 0, sizeof(data));
    data.dwhContext = version;
    data.ddrval = DDERR_GENERIC;
    hr = NtGdiD3dContextCreate(device->object, colour->handle, depth ? depth->handle : NULL, &data)
            ? data.ddrval : DDERR_GENERIC;
    if (hr != DD_OK)
    {
        xddm_context_destroy(context);
        return hr;
    }
    context->handle = data.dwhContext;
    *out = context;
    return DD_OK;
}

void xddm_context_destroy(struct xddm_context *context)
{
    struct xddm_device *device = context->device;
    D3DNTHAL_CONTEXTDESTROYDATA data;

    if (context->handle)
    {
        memset(&data, 0, sizeof(data));
        data.dwhContext = context->handle;
        NtGdiD3dContextDestroy(&data);
    }
    if (context->command_buffer)
        NtGdiDdDestroyD3DBuffer(context->command_buffer);
    if (context->index_buffer)
        NtGdiDdDestroyD3DBuffer(context->index_buffer);
    if (context->index_id)
        xddm_device_free_id(device, context->index_id);
    free(context);
    xddm_device_decref(device);
}

static BOOL answer_queries(const struct xddm_context *context, const BYTE *data, DWORD size)
{
    const BYTE *next;
    D3DHAL_DP2RESPONSEQUERY query;
    D3DHAL_DP2RESPONSE response;
    BOOL answered = FALSE, more = FALSE;
    unsigned int i;

    for (; size >= sizeof(response); data += response.dwTotalSize, size -= response.dwTotalSize)
    {
        memcpy(&response, data, sizeof(response));
        if (response.bCommand == D3DDP2OP_RESPONSECONTINUE)
            more = TRUE;
        if (response.dwTotalSize < sizeof(response) || response.dwTotalSize > size)
            break;
        if (response.bCommand != D3DDP2OP_RESPONSEQUERY)
            continue;
        next = data + sizeof(response);
        for (i = 0; i < response.wStateCount; ++i)
        {
            if (data + response.dwTotalSize - next < sizeof(query))
                break;
            memcpy(&query, next, sizeof(query));
            next += sizeof(query);
            if (data + response.dwTotalSize - next < query.dwSize)
                break;
            context->response(context->response_owner, query.dwQueryID, next, query.dwSize);
            next += query.dwSize;
            answered = TRUE;
        }
    }
    return answered && more;
}

static HRESULT submit_commands(struct xddm_context *context, const struct xddm_batch *batch, DWORD *end)
{
    D3DNTHAL_DRAWPRIMITIVES2DATA data;

    for (;;)
    {
        memset(&data, 0, sizeof(data));
        data.dwhContext = context->handle;
        data.dwFlags = batch->buffer ? 0 : D3DNTHALDP2_USERMEMVERTICES;
        data.dwVertexType = batch->fvf;
        data.dwCommandOffset = batch->command_offset;
        data.dwCommandLength = batch->command_size;
        data.lpVertices = (void *)batch->vertices;
        data.dwVertexOffset = batch->vertex_offset;
        data.dwVertexLength = batch->vertex_count;
        data.dwVertexSize = batch->stride;
        if (NtGdiD3dDrawPrimitives2(context->command_buffer, batch->buffer ? batch->buffer->handle : NULL, &data, NULL, NULL, NULL, NULL)
                != DDHAL_DRIVER_HANDLED)
            return DDERR_GENERIC;
        if (data.ddrval != DDERR_WASSTILLDRAWING)
            break;
        Sleep(0);
    }
    *end = data.dwErrorOffset;
    return data.ddrval;
}

HRESULT xddm_context_submit(void *owner, const struct xddm_batch *batch, DWORD *error_offset)
{
    struct xddm_context *context = owner;
    struct xddm_batch more = *batch;
    HRESULT hr;
    DWORD size;

    assert(batch->commands == context->commands);
    hr = submit_commands(context, batch, error_offset);
    size = *error_offset;
    while (hr == DD_OK && context->response && answer_queries(context, context->commands + more.command_offset,
            min(size, context->command_capacity - more.command_offset)))
    {
        more.command_offset = more.command_size = more.vertex_count = 0;
        hr = submit_commands(context, &more, &size);
    }
    return hr;
}
