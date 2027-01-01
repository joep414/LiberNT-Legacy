/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D learns what an XDDM display driver can do and places surfaces, contexts and commands with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/xddm_kernel.c"
#include <hostcheck.h>

#define FAKE_OBJECT ((HANDLE)0x100)
#define FAKE_CONTEXT 0x7000
#define MAX_FAKE_SURFACES 256
#define FAKE_MEMORY 0x10000

const GUID GUID_D3DExtendedCaps = { 0x7de41f80, 0x9d93, 0x11d0, { 0x89, 0xab, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29 } };
const GUID GUID_ZPixelFormats = { 0x93869880, 0x36cf, 0x11d1, { 0x9b, 0x1b, 0x00, 0xaa, 0x00, 0xbb, 0xb8, 0xae } };
const GUID GUID_DDStereoMode = { 0xf828169c, 0xa8e8, 0x11d2, { 0xa1, 0xf2, 0x00, 0xa0, 0xc9, 0x83, 0xea, 0xf6 } };

struct fake_surface
{
    BOOL used, lost, locked, buffer, registered;
    DD_SURFACE_GLOBAL global;
    DD_SURFACE_LOCAL local;
    DD_SURFACE_MORE more;
    unsigned int attached[8], attached_count;
};

static struct
{
    unsigned int level;
    BOOL no_3d, no_depth_list, no_extended, stereo_answers, no_nonlocal, linear_size, wrong_mode, new_mode;
    BOOL refuse_nonlocal;
    DWORD local_surfaces;
    LONG objects, contexts, creates, places, sleeps, still_drawing, submits, blits, flips;
    DWORD registered_root;
    BOOL no_index_buffer, no_driver_buffer;
    DWORD buffer_caps, buffer_kind, buffer_creates;
    HANDLE draw_vertices;
    LONG locks;
    HRESULT register_result, submit_result;
    DWORD version_told;
    DWORD unparsed_offset;
    D3DNTHAL_DRAWPRIMITIVES2DATA draw;
    BYTE seen_commands[64];
    DWORD response[16], response_size, response_rounds;
    DD_BLTDATA blit;
    BOOL to_gdi;
    HANDLE blit_src, blit_dst, flip_from, flip_to, context_colour, context_depth;
    DWORD context_version;
    DD_SETCOLORKEYDATA colour_key;
    DDSURFACEDESC desc;
    DWORD lock_flags;
    BOOL lock_rect;
    struct fake_surface surfaces[MAX_FAKE_SURFACES];
} Drv;

static BYTE fake_memory[FAKE_MEMORY];
static WORD fake_indices[512];

VOID WINAPI Sleep(DWORD ms)
{
    Drv.sleeps++;
}

VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION section)
{
    section->RecursionCount = 0;
}

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION section)
{
    HOST_CHECK(section->RecursionCount++ == 0);
}

VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION section)
{
    HOST_CHECK(--section->RecursionCount == 0);
}

VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION section)
{
    HOST_CHECK(section->RecursionCount == 0);
}

static HANDLE fake_handle(unsigned int index)
{
    return (HANDLE)(ULONG_PTR)(0x1000 + index);
}

static struct fake_surface *fake_find(HANDLE handle)
{
    ULONG_PTR index = (ULONG_PTR)handle - 0x1000;

    return index < MAX_FAKE_SURFACES && Drv.surfaces[index].used ? &Drv.surfaces[index] : NULL;
}

static unsigned int fake_surface_count(void)
{
    unsigned int i, count = 0;

    for (i = 0; i < MAX_FAKE_SURFACES; i++)
        count += Drv.surfaces[i].used;
    return count;
}

HANDLE APIENTRY NtGdiDdCreateDirectDrawObject(HDC dc)
{
    Drv.objects++;
    return FAKE_OBJECT;
}

BOOL APIENTRY NtGdiDdDeleteDirectDrawObject(HANDLE object)
{
    HOST_CHECK(object == FAKE_OBJECT);
    HOST_CHECK(fake_surface_count() == 0);
    HOST_CHECK(Drv.contexts == 0);
    Drv.objects--;
    return TRUE;
}

BOOL APIENTRY NtGdiDdReenableDirectDrawObject(HANDLE object, BOOL *new_mode)
{
    *new_mode = Drv.new_mode;
    Drv.new_mode = FALSE;
    return !Drv.wrong_mode;
}

BOOL APIENTRY NtGdiDdQueryDirectDrawObject(HANDLE object, PDD_HALINFO info, DWORD *flags,
        LPD3DNTHAL_CALLBACKS callbacks, LPD3DNTHAL_GLOBALDRIVERDATA global, PDD_D3DBUFCALLBACKS buffers,
        LPDDSURFACEDESC formats, DWORD *heap_count, VIDEOMEMORY *heaps, DWORD *fourcc_count, DWORD *fourccs)
{
    static const DWORD texture_formats[] = { D3DFMT_R5G6B5, D3DFMT_A1R5G5B5, D3DFMT_A4R4G4B4, D3DFMT_DXT1 };
    unsigned int i;

    memset(info, 0, sizeof(*info));
    info->dwSize = sizeof(*info);
    info->vmiData.dwDisplayWidth = 640;
    info->vmiData.dwDisplayHeight = 480;
    xddm_format_to_pixel_format(D3DFMT_R5G6B5, &info->vmiData.ddpfDisplay);
    info->ddCaps.dwCaps = DDCAPS_BLT | DDCAPS_BLTCOLORFILL | DDCAPS_BLTDEPTHFILL | DDCAPS_READSCANLINE
            | (Drv.no_3d ? 0 : DDCAPS_3D);
    info->ddCaps.dwCaps2 = DDCAPS2_FLIPNOVSYNC | (Drv.no_nonlocal ? 0 : DDCAPS2_NONLOCALVIDMEM);
    info->ddCaps.dwFXCaps = DDFXCAPS_BLTSTRETCHX;
    info->ddCaps.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_3DDEVICE | DDSCAPS_ZBUFFER | DDSCAPS_FLIP;
    info->dwFlags = Drv.level >= 8 || Drv.stereo_answers ? DDHALINFO_GETDRIVERINFO2 : 0;
    memset(flags, 0, 3 * sizeof(*flags));
    *heap_count = *fourcc_count = 0;
    if (global)
    {
        memset(global, 0, sizeof(*global));
        global->dwSize = sizeof(*global);
        global->dwNumTextureFormats = Drv.no_3d ? 0 : ARRAYSIZE(texture_formats);
        global->hwCaps.dwDevCaps = D3DDEVCAPS_DRAWPRIMITIVES2EX | D3DDEVCAPS_TEXTURENONLOCALVIDMEM;
        global->hwCaps.dpcTriCaps.dwMiscCaps = D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | 8;
        global->hwCaps.dpcTriCaps.dwRasterCaps = D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_FOGVERTEX;
        global->hwCaps.dpcTriCaps.dwZCmpCaps = D3DPCMPCAPS_LESSEQUAL;
        global->hwCaps.dpcTriCaps.dwSrcBlendCaps = D3DPBLENDCAPS_SRCALPHA;
        global->hwCaps.dpcTriCaps.dwDestBlendCaps = D3DPBLENDCAPS_INVSRCALPHA;
        global->hwCaps.dpcTriCaps.dwTextureCaps = D3DPTEXTURECAPS_POW2 | D3DPTEXTURECAPS_CUBEMAP;
        global->hwCaps.dpcTriCaps.dwTextureFilterCaps = 0x3f;
        global->hwCaps.dpcTriCaps.dwTextureAddressCaps = D3DPTADDRESSCAPS_WRAP;
        global->hwCaps.dwDeviceRenderBitDepth = DDBD_16;
        global->hwCaps.dwDeviceZBufferBitDepth = DDBD_16;
        global->hwCaps.dwMaxVertexCount = 4096;
    }
    for (i = 0; formats && !Drv.no_3d && i < ARRAYSIZE(texture_formats); i++)
    {
        memset(&formats[i], 0, sizeof(formats[i]));
        formats[i].dwSize = sizeof(formats[i]);
        formats[i].dwFlags = DDSD_PIXELFORMAT | DDSD_CAPS;
        formats[i].ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        xddm_format_to_pixel_format(texture_formats[i], &formats[i].ddpfPixelFormat);
    }
    return TRUE;
}

static DWORD fake_query2(void *memory, DWORD size)
{
    static const struct
    {
        DWORD format, operations;
        WORD samples;
    } formats[] =
    {
        { D3DFMT_X8R8G8B8, D3DFORMAT_OP_DISPLAYMODE | D3DFORMAT_OP_3DACCELERATION | D3DFORMAT_OP_TEXTURE, 0xa },
        { D3DFMT_R5G6B5, D3DFORMAT_OP_TEXTURE | D3DFORMAT_OP_VOLUMETEXTURE, 0 },
        { D3DFMT_D24S8, D3DFORMAT_OP_ZSTENCIL, 8 },
        { D3DFMT_A16B16G16R16F, D3DFORMAT_OP_TEXTURE, 0 },
    };
    DD_GETDRIVERINFO2DATA header = *(DD_GETDRIVERINFO2DATA *)memory;
    DD_GETFORMATDATA *format = memory;
    DD_GETD3DQUERYDATA *query = memory;
    D3DCAPS9 *caps = memory;

    HOST_CHECK(header.dwMagic == D3DGDI2_MAGIC && header.dwExpectedSize == size);
    switch (header.dwType)
    {
        case D3DGDI2_TYPE_DXVERSION:
            HOST_CHECK(size == sizeof(DD_DXVERSION));
            Drv.version_told = ((DD_DXVERSION *)memory)->dwDXVersion;
            return size;
        case D3DGDI2_TYPE_GETD3DCAPS9:
            HOST_CHECK(size == sizeof(D3DCAPS9));
            if (Drv.level < 9)
                return 0;
            memset(caps, 0, sizeof(*caps));
            caps->MaxTextureWidth = 4096;
            caps->PixelShaderVersion = D3DPS_VERSION(2, 0);
            caps->NumSimultaneousRTs = 4;
            return size;
        case D3DGDI2_TYPE_GETD3DCAPS8:
            HOST_CHECK(size == sizeof(D3DCAPS8));
            memset(caps, 0, sizeof(D3DCAPS8));
            caps->MaxTextureWidth = 2048;
            caps->VertexShaderVersion = D3DVS_VERSION(1, 1);
            return size;
        case D3DGDI2_TYPE_GETFORMATCOUNT:
            HOST_CHECK(size == sizeof(DD_GETFORMATCOUNTDATA));
            ((DD_GETFORMATCOUNTDATA *)memory)->dwFormatCount = ARRAYSIZE(formats);
            return size;
        case D3DGDI2_TYPE_GETFORMAT:
            HOST_CHECK(size == sizeof(DD_GETFORMATDATA) && format->dwFormatIndex < ARRAYSIZE(formats));
            format->format.dwFlags = DDPF_D3DFORMAT;
            format->format.dwFourCC = formats[format->dwFormatIndex].format;
            format->format.dwOperations = formats[format->dwFormatIndex].operations;
            format->format.MultiSampleCaps.wFlipMSTypes = 0;
            format->format.MultiSampleCaps.wBltMSTypes = formats[format->dwFormatIndex].samples;
            return size;
        case D3DGDI2_TYPE_GETD3DQUERYCOUNT:
            HOST_CHECK(Drv.level == 9);
            ((DD_GETD3DQUERYCOUNTDATA *)memory)->dwNumQueries = 2;
            return size;
        case D3DGDI2_TYPE_GETD3DQUERY:
            HOST_CHECK(query->dwQueryIndex < 2);
            query->QueryType = query->dwQueryIndex ? D3DQUERYTYPE_OCCLUSION : D3DQUERYTYPE_EVENT;
            return size;
    }
    return 0;
}

DWORD APIENTRY NtGdiDdGetDriverInfo(HANDLE object, PDD_GETDRIVERINFODATA data)
{
    D3DNTHAL_D3DEXTENDEDCAPS extended;
    struct
    {
        DWORD count;
        DDPIXELFORMAT formats[2];
    } depth;

    data->ddRVal = DDERR_CURRENTLYNOTAVAIL;
    data->dwActualSize = 0;
    if (IsEqualGUID(&data->guidInfo, &GUID_D3DExtendedCaps) && !Drv.no_extended)
    {
        memset(&extended, 0, sizeof(extended));
        extended.dwSize = sizeof(extended);
        extended.dwMaxTextureWidth = 1024;
        extended.dwMaxTextureHeight = 512;
        extended.dvGuardBandLeft = -100.0f;
        extended.dwStencilCaps = 5;
        extended.dwTextureOpCaps = D3DTEXOPCAPS_MODULATE;
        extended.wMaxTextureBlendStages = 3;
        extended.wMaxSimultaneousTextures = 2;
        extended.dwMaxActiveLights = 8;
        HOST_CHECK(data->dwExpectedSize == sizeof(extended));
        memcpy(data->lpvData, &extended, sizeof(extended));
        data->dwActualSize = sizeof(extended);
        data->ddRVal = DD_OK;
    }
    else if (IsEqualGUID(&data->guidInfo, &GUID_ZPixelFormats) && !Drv.no_depth_list)
    {
        memset(&depth, 0, sizeof(depth));
        depth.count = 2;
        xddm_format_to_pixel_format(D3DFMT_D16, &depth.formats[0]);
        xddm_format_to_pixel_format(D3DFMT_D24S8, &depth.formats[1]);
        depth.formats[1].dwZBitMask = 0x00ffffff;
        depth.formats[1].dwStencilBitMask = 0xff000000;
        data->dwActualSize = sizeof(depth);
        memcpy(data->lpvData, &depth, min(data->dwExpectedSize, sizeof(depth)));
        data->ddRVal = DD_OK;
    }
    else if (IsEqualGUID(&data->guidInfo, &GUID_DDStereoMode))
    {
        HOST_CHECK(Drv.level >= 8 || Drv.stereo_answers);
        data->dwActualSize = Drv.level >= 8 ? fake_query2(data->lpvData, data->dwExpectedSize) : 24;
        if (data->dwActualSize)
            data->ddRVal = DD_OK;
    }
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdCreateSurface(HANDLE object, HANDLE *old, DDSURFACEDESC *desc, DD_SURFACE_GLOBAL *global,
        DD_SURFACE_LOCAL *local, DD_SURFACE_MORE *more, DD_CREATESURFACEDATA *data, HANDLE *handles)
{
    unsigned int i, j, k;

    Drv.creates++;
    Drv.desc = *desc;
    HOST_CHECK(data->dwSCnt && data->dwSCnt <= 128);
    HOST_CHECK(desc->dwSize == sizeof(*desc));
    if (local[0].ddsCaps.dwCaps & DDSCAPS_NONLOCALVIDMEM ? Drv.refuse_nonlocal
            : fake_surface_count() + data->dwSCnt > Drv.local_surfaces)
    {
        data->ddRVal = DDERR_OUTOFVIDEOMEMORY;
        return DDHAL_DRIVER_HANDLED;
    }
    for (i = 0, j = 0; i < data->dwSCnt; i++)
    {
        struct fake_surface *surface = fake_find(old[i]);

        HOST_CHECK(local[i].dwFlags & DDRAWISURF_HASPIXELFORMAT);
        HOST_CHECK(global[i].ddpfSurface.dwSize == sizeof(DDPIXELFORMAT));
        HOST_CHECK(global[i].wWidth && global[i].wHeight);
        HOST_CHECK(more[i].dwSurfaceHandle <= 0xffff);
        if (surface)
        {
            HOST_CHECK(surface->lost);
            k = surface - Drv.surfaces;
        }
        else
        {
            while (Drv.surfaces[j].used)
                j++;
            k = j;
        }
        Drv.surfaces[k].used = TRUE;
        Drv.surfaces[k].lost = FALSE;
        global[i].lPitch = global[i].wWidth * 2 + 16;
        if (Drv.linear_size)
            global[i].lPitch = max(1, (global[i].wWidth + 3) / 4) * max(1, (global[i].wHeight + 3) / 4) * 8;
        global[i].fpVidMem = 0x1000 * k;
        Drv.surfaces[k].global = global[i];
        Drv.surfaces[k].local = local[i];
        Drv.surfaces[k].more = more[i];
        handles[i] = fake_handle(k);
    }
    data->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

BOOL APIENTRY NtGdiDdDeleteSurfaceObject(HANDLE handle)
{
    struct fake_surface *surface = fake_find(handle);

    HOST_CHECK(surface && !surface->locked);
    if (surface)
        memset(surface, 0, sizeof(*surface));
    return TRUE;
}

BOOL APIENTRY NtGdiDdAttachSurface(HANDLE from, HANDLE to)
{
    struct fake_surface *a = fake_find(from), *b = fake_find(to);
    unsigned int i;

    HOST_CHECK(a && b && a != b);
    if (!a || !b)
        return FALSE;
    for (i = 0; i < a->attached_count; i++)
        HOST_CHECK(a->attached[i] != b - Drv.surfaces);
    HOST_CHECK(a->attached_count < ARRAYSIZE(a->attached));
    a->attached[a->attached_count++] = b - Drv.surfaces;
    return TRUE;
}

DWORD APIENTRY NtGdiDdCreateSurfaceEx(HANDLE object, HANDLE handle, DWORD id)
{
    unsigned int list[MAX_FAKE_SURFACES], count = 1, i, j, k;
    struct fake_surface *surface = fake_find(handle), *next;

    HOST_CHECK(surface && surface->more.dwSurfaceHandle == id && id);
    if (!surface)
        return DDERR_INVALIDPARAMS;
    if (FAILED(Drv.register_result))
        return Drv.register_result;
    list[0] = surface - Drv.surfaces;
    for (i = 0; i < count; i++)
    {
        surface = &Drv.surfaces[list[i]];
        HOST_CHECK(surface->used && surface->more.dwSurfaceHandle);
        surface->registered = TRUE;
        for (j = 0; j < surface->attached_count; j++)
        {
            next = &Drv.surfaces[surface->attached[j]];
            if (surface->local.ddsCaps.dwCaps & DDSCAPS_TEXTURE)
            {
                if ((next->more.ddsCapsEx.dwCaps2 & (DDSCAPS2_CUBEMAP | DDSCAPS2_MIPMAPSUBLEVEL)) == DDSCAPS2_CUBEMAP)
                    HOST_CHECK(i == 0 && next->global.wWidth == surface->global.wWidth);
                else
                    HOST_CHECK(next->global.wWidth < surface->global.wWidth
                            || next->global.wHeight < surface->global.wHeight
                            || next->more.ddsCapsEx.dwVolumeDepth < surface->more.ddsCapsEx.dwVolumeDepth);
            }
            for (k = 0; k < count && list[k] != surface->attached[j]; k++)
                ;
            if (k == count)
                list[count++] = surface->attached[j];
        }
    }
    Drv.registered_root = id;
    Drv.places++;
    return DD_OK;
}

DWORD APIENTRY NtGdiDdCreateD3DBuffer(HANDLE object, HANDLE *old, DDSURFACEDESC *desc, DD_SURFACE_GLOBAL *global,
        DD_SURFACE_LOCAL *local, DD_SURFACE_MORE *more, DD_CREATESURFACEDATA *data, HANDLE *handle)
{
    unsigned int k = 0;

    HOST_CHECK(data->dwSCnt == 1 && (local->ddsCaps.dwCaps & DDSCAPS_EXECUTEBUFFER));
    HOST_CHECK(!(local->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) != !(local->ddsCaps.dwCaps & DDSCAPS_VIDEOMEMORY));
    HOST_CHECK(desc->ddsCaps.dwCaps == local->ddsCaps.dwCaps);
    Drv.buffer_creates++;
    Drv.buffer_caps = local->ddsCaps.dwCaps;
    Drv.buffer_kind = more->ddsCapsEx.dwCaps2;
    if ((local->ddsCaps.dwCaps & DDSCAPS_VIDEOMEMORY) && Drv.no_driver_buffer)
    {
        data->ddRVal = DDERR_OUTOFVIDEOMEMORY;
        return DDHAL_DRIVER_HANDLED;
    }
    HOST_CHECK(global->dwLinearSize && global->dwLinearSize <= FAKE_MEMORY);
    if ((more->ddsCapsEx.dwCaps2 & XDDM_INDEX_BUFFER) && Drv.no_index_buffer)
    {
        data->ddRVal = DDERR_OUTOFMEMORY;
        return DDHAL_DRIVER_HANDLED;
    }
    while (Drv.surfaces[k].used)
        k++;
    Drv.surfaces[k].used = Drv.surfaces[k].buffer = TRUE;
    Drv.surfaces[k].more = *more;
    global->fpVidMem = (FLATPTR)(more->ddsCapsEx.dwCaps2 & XDDM_INDEX_BUFFER ? (void *)fake_indices : (void *)fake_memory);
    *handle = fake_handle(k);
    data->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdDestroyD3DBuffer(HANDLE handle)
{
    struct fake_surface *surface = fake_find(handle);

    HOST_CHECK(surface && surface->buffer);
    memset(surface, 0, sizeof(*surface));
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdLock(HANDLE handle, PDD_LOCKDATA data, HDC dc)
{
    struct fake_surface *surface = fake_find(handle);

    HOST_CHECK(surface && !surface->locked);
    Drv.locks++;
    Drv.lock_flags = data->dwFlags;
    Drv.lock_rect = data->bHasRect;
    if (surface->lost)
    {
        data->ddRVal = DDERR_SURFACELOST;
    }
    else if (Drv.still_drawing)
    {
        Drv.still_drawing--;
        data->ddRVal = DDERR_WASSTILLDRAWING;
    }
    else
    {
        surface->locked = TRUE;
        data->lpSurfData = fake_memory + (data->bHasRect ? data->rArea.top * surface->global.lPitch
                + data->rArea.left * 2 : 0);
        data->ddRVal = DD_OK;
    }
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdUnlock(HANDLE handle, PDD_UNLOCKDATA data)
{
    struct fake_surface *surface = fake_find(handle);

    HOST_CHECK(surface && surface->locked);
    surface->locked = FALSE;
    data->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdGetBltStatus(HANDLE handle, PDD_GETBLTSTATUSDATA data)
{
    struct fake_surface *surface = fake_find(handle);

    data->ddRVal = surface && surface->lost ? DDERR_SURFACELOST : DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdBlt(HANDLE dst, HANDLE src, PDD_BLTDATA data)
{
    Drv.blits++;
    if (Drv.still_drawing)
    {
        Drv.still_drawing--;
        data->ddRVal = DDERR_WASSTILLDRAWING;
        return DDHAL_DRIVER_HANDLED;
    }
    Drv.blit = *data;
    Drv.blit_dst = dst;
    Drv.blit_src = src;
    data->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdFlipToGDISurface(HANDLE object, PDD_FLIPTOGDISURFACEDATA data)
{
    Drv.to_gdi = data->dwToGDI;
    data->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdFlip(HANDLE from, HANDLE to, HANDLE from_left, HANDLE to_left, PDD_FLIPDATA data)
{
    Drv.flips++;
    Drv.flip_from = from;
    Drv.flip_to = to;
    data->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdSetColorKey(HANDLE handle, PDD_SETCOLORKEYDATA data)
{
    Drv.colour_key = *data;
    data->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdSetExclusiveMode(HANDLE object, PDD_SETEXCLUSIVEMODEDATA data)
{
    data->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdGetAvailDriverMemory(HANDLE object, PDD_GETAVAILDRIVERMEMORYDATA data)
{
    data->dwTotal = data->DDSCaps.dwCaps & DDSCAPS_NONLOCALVIDMEM ? 64 : 4;
    data->dwFree = data->dwTotal / 2;
    data->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiDdWaitForVerticalBlank(HANDLE object, PDD_WAITFORVERTICALBLANKDATA data)
{
    data->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

BOOL APIENTRY NtGdiD3dContextCreate(HANDLE object, HANDLE colour, HANDLE depth, D3DNTHAL_CONTEXTCREATEI *data)
{
    struct fake_surface *surface = fake_find(colour);

    HOST_CHECK(surface && surface->registered && (surface->local.ddsCaps.dwCaps & DDSCAPS_3DDEVICE));
    surface = fake_find(depth);
    HOST_CHECK(!depth || (surface && surface->registered && (surface->local.ddsCaps.dwCaps & DDSCAPS_ZBUFFER)));
    Drv.context_colour = colour;
    Drv.context_depth = depth;
    Drv.context_version = data->dwhContext;
    Drv.contexts++;
    data->dwhContext = FAKE_CONTEXT;
    data->ddrval = DD_OK;
    return TRUE;
}

DWORD APIENTRY NtGdiD3dContextDestroy(LPD3DNTHAL_CONTEXTDESTROYDATA data)
{
    HOST_CHECK(data->dwhContext == FAKE_CONTEXT);
    Drv.contexts--;
    data->ddrval = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

DWORD APIENTRY NtGdiD3dDrawPrimitives2(HANDLE commands, HANDLE vertices, LPD3DNTHAL_DRAWPRIMITIVES2DATA data,
        FLATPTR *command_memory, DWORD *command_size, FLATPTR *vertex_memory, DWORD *vertex_size)
{
    Drv.submits++;
    HOST_CHECK(fake_find(commands) && fake_find(commands)->buffer && (!vertices || fake_find(vertices)->buffer));
    Drv.draw_vertices = vertices;
    HOST_CHECK(data->dwhContext == FAKE_CONTEXT);
    if (Drv.still_drawing)
    {
        Drv.still_drawing--;
        data->ddrval = DDERR_WASSTILLDRAWING;
        return DDHAL_DRIVER_HANDLED;
    }
    Drv.draw = *data;
    memcpy(Drv.seen_commands, fake_memory + data->dwCommandOffset, min(data->dwCommandLength, 64));
    data->dwErrorOffset = data->dwCommandOffset + Drv.unparsed_offset;
    data->ddrval = Drv.submit_result;
    if (Drv.response_size && Drv.response_rounds)
    {
        Drv.response_rounds--;
        memcpy(fake_memory + data->dwCommandOffset, Drv.response, sizeof(Drv.response));
        data->dwErrorOffset = Drv.response_size;
    }
    return DDHAL_DRIVER_HANDLED;
}

static struct xddm_device *open_driver(unsigned int level)
{
    HOST_CHECK(Drv.objects == 0);
    memset(&Drv, 0, sizeof(Drv));
    Drv.level = level;
    Drv.local_surfaces = MAX_FAKE_SURFACES;
    return xddm_device_create(NULL);
}

static void test_level7_caps(void)
{
    struct xddm_device *device = open_driver(7);
    const struct xddm_format *format;
    const D3DCAPS9 *caps;

    HOST_CHECK(device != NULL);
    caps = &device->info.caps;
    HOST_CHECK(device->info.usable && device->info.level == 7 && device->info.nonlocal);
    HOST_CHECK(device->info.width == 640 && device->info.height == 480);
    HOST_CHECK(device->info.display_format == D3DFMT_R5G6B5);
    HOST_CHECK(device->info.max_vertex_count == 4096);
    HOST_CHECK(caps->DeviceType == D3DDEVTYPE_HAL);
    HOST_CHECK(caps->Caps & D3DCAPS_READ_SCANLINE);
    HOST_CHECK(caps->DevCaps == (D3DDEVCAPS_DRAWPRIMITIVES2EX | D3DDEVCAPS_TEXTURENONLOCALVIDMEM));
    HOST_CHECK(caps->PrimitiveMiscCaps == (D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW));
    HOST_CHECK(caps->RasterCaps == (D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_FOGVERTEX));
    HOST_CHECK(caps->SrcBlendCaps == D3DPBLENDCAPS_SRCALPHA && caps->DestBlendCaps == D3DPBLENDCAPS_INVSRCALPHA);
    HOST_CHECK(caps->TextureFilterCaps == (D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR
            | D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR | D3DPTFILTERCAPS_MIPFPOINT
            | D3DPTFILTERCAPS_MIPFLINEAR));
    HOST_CHECK(caps->CubeTextureFilterCaps == caps->TextureFilterCaps);
    HOST_CHECK(caps->TextureCaps == (D3DPTEXTURECAPS_POW2 | D3DPTEXTURECAPS_CUBEMAP | D3DPTEXTURECAPS_MIPMAP
            | D3DPTEXTURECAPS_MIPCUBEMAP));
    HOST_CHECK(caps->MaxTextureWidth == 1024 && caps->MaxTextureHeight == 512);
    HOST_CHECK(caps->GuardBandLeft == -100.0f && caps->StencilCaps == 5);
    HOST_CHECK(caps->TextureOpCaps == D3DTEXOPCAPS_MODULATE);
    HOST_CHECK(caps->MaxTextureBlendStages == 3 && caps->MaxSimultaneousTextures == 2);
    HOST_CHECK(caps->MaxActiveLights == 8 && caps->MaxStreams == 0);
    HOST_CHECK(caps->VertexShaderVersion == D3DVS_VERSION(0, 0) && caps->PixelShaderVersion == D3DPS_VERSION(0, 0));

    HOST_CHECK(device->info.format_count == 6);
    format = xddm_device_format(device, D3DFMT_R5G6B5);
    HOST_CHECK(format && format->operations == (D3DFORMAT_OP_TEXTURE | D3DFORMAT_OP_CUBETEXTURE
            | D3DFORMAT_OP_OFFSCREEN_RENDERTARGET | D3DFORMAT_OP_SAME_FORMAT_RENDERTARGET
            | D3DFORMAT_OP_DISPLAYMODE | D3DFORMAT_OP_3DACCELERATION));
    format = xddm_device_format(device, D3DFMT_DXT1);
    HOST_CHECK(format && format->operations == (D3DFORMAT_OP_TEXTURE | D3DFORMAT_OP_CUBETEXTURE));
    format = xddm_device_format(device, D3DFMT_D24S8);
    HOST_CHECK(format && format->operations == D3DFORMAT_OP_ZSTENCIL);
    HOST_CHECK(format && format->pixel_format.dwZBitMask == 0x00ffffff
            && format->pixel_format.dwStencilBitMask == 0xff000000);
    HOST_CHECK(!xddm_device_format(device, D3DFMT_X8R8G8B8));
    xddm_device_decref(device);
    HOST_CHECK(Drv.objects == 0);
}

static void test_level7_gaps(void)
{
    struct xddm_device *device;

    HOST_CHECK(Drv.objects == 0);
    memset(&Drv, 0, sizeof(Drv));
    Drv.level = 7;
    Drv.no_extended = Drv.no_depth_list = Drv.no_nonlocal = Drv.stereo_answers = TRUE;
    device = xddm_device_create(NULL);
    HOST_CHECK(device && device->info.usable && device->info.level == 7 && !device->info.nonlocal);
    HOST_CHECK(device->info.caps.MaxTextureWidth == 256 && device->info.caps.MaxTextureHeight == 256);
    HOST_CHECK(device->info.caps.MaxTextureBlendStages == 1 && device->info.caps.MaxSimultaneousTextures == 1);
    HOST_CHECK(xddm_device_format(device, D3DFMT_D16) != NULL);
    HOST_CHECK(xddm_device_format(device, D3DFMT_D24S8) == NULL);
    xddm_device_decref(device);

    memset(&Drv, 0, sizeof(Drv));
    Drv.no_3d = TRUE;
    device = xddm_device_create(NULL);
    HOST_CHECK(device && !device->info.usable && !device->info.format_count);
    xddm_device_decref(device);
}

static void test_new_drivers(void)
{
    struct xddm_device *device = open_driver(8);
    const struct xddm_format *format;

    HOST_CHECK(device->info.level == 8 && Drv.version_told == 0x0902);
    HOST_CHECK(device->info.caps.MaxTextureWidth == 2048);
    HOST_CHECK(device->info.caps.VertexShaderVersion == D3DVS_VERSION(1, 1));
    HOST_CHECK(device->info.caps.NumSimultaneousRTs == 1 && device->info.query_count == 0);
    HOST_CHECK(device->info.format_count == 4);
    format = xddm_device_format(device, D3DFMT_X8R8G8B8);
    HOST_CHECK(format && format->blt_samples == 0xa && format->flip_samples == 0);
    HOST_CHECK(format && format->pixel_format.dwFlags == DDPF_RGB && format->pixel_format.dwRBitMask == 0xff0000);
    format = xddm_device_format(device, D3DFMT_D24S8);
    HOST_CHECK(format && format->pixel_format.dwZBitMask == 0x00ffffff);
    format = xddm_device_format(device, D3DFMT_A16B16G16R16F);
    HOST_CHECK(format && format->pixel_format.dwFlags == DDPF_FOURCC
            && format->pixel_format.dwFourCC == D3DFMT_A16B16G16R16F);
    xddm_device_decref(device);

    device = open_driver(9);
    HOST_CHECK(device->info.level == 9 && device->info.caps.MaxTextureWidth == 4096);
    HOST_CHECK(device->info.caps.NumSimultaneousRTs == 4);
    HOST_CHECK(device->info.query_count == 2 && device->info.queries[0] == D3DQUERYTYPE_EVENT
            && device->info.queries[1] == D3DQUERYTYPE_OCCLUSION);
    xddm_device_decref(device);
}

static void test_formats(void)
{
    static const DWORD classical[] =
    {
        D3DFMT_R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_R5G6B5, D3DFMT_X1R5G5B5, D3DFMT_A1R5G5B5,
        D3DFMT_A4R4G4B4, D3DFMT_R3G3B2, D3DFMT_A8, D3DFMT_A8R3G3B2, D3DFMT_X4R4G4B4, D3DFMT_P8, D3DFMT_L8,
        D3DFMT_A8L8, D3DFMT_A4L4, D3DFMT_V8U8, D3DFMT_L6V5U5, D3DFMT_X8L8V8U8, D3DFMT_D16, D3DFMT_D15S1,
        D3DFMT_D24X8, D3DFMT_D24S8, D3DFMT_D32, D3DFMT_DXT1, D3DFMT_DXT5, D3DFMT_YUY2,
    };
    DDPIXELFORMAT format;
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(classical); i++)
    {
        xddm_format_to_pixel_format(classical[i], &format);
        HOST_CHECK(format.dwSize == sizeof(format) && !(format.dwFlags & DDPF_D3DFORMAT));
        HOST_CHECK_MSG(xddm_format_from_pixel_format(&format) == classical[i], "format %u gives %u",
                (unsigned int)classical[i], (unsigned int)xddm_format_from_pixel_format(&format));
    }
    memset(&format, 0, sizeof(format));
    format.dwFlags = DDPF_RGB;
    format.dwRGBBitCount = 16;
    format.dwRBitMask = 0x1234;
    HOST_CHECK(xddm_format_from_pixel_format(&format) == D3DFMT_UNKNOWN);
}

static struct xddm_resource_desc texture_desc(struct xddm_device *device, DWORD format, DWORD width, DWORD height,
        unsigned int levels)
{
    struct xddm_resource_desc desc;

    memset(&desc, 0, sizeof(desc));
    desc.caps = DDSCAPS_TEXTURE;
    desc.width = width;
    desc.height = height;
    desc.depth = desc.layers = desc.buffers = 1;
    desc.levels = levels;
    desc.format = xddm_device_format(device, format);
    HOST_CHECK(desc.format != NULL);
    return desc;
}

static void test_textures(void)
{
    struct xddm_device *device = open_driver(7);
    struct xddm_resource_desc desc = texture_desc(device, D3DFMT_R5G6B5, 64, 16, 7);
    struct xddm_resource *a, *b;
    struct fake_surface *surface;
    struct xddm_mapping mapping;
    RECT rect = { 4, 2, 8, 6 };
    DWORD total, available;
    unsigned int i;

    HOST_CHECK(xddm_resource_create(device, &desc, &a) == DD_OK);
    HOST_CHECK(a->count == 7 && Drv.registered_root == a->surfaces[0].id);
    HOST_CHECK(a->surfaces[0].id == 1 && a->surfaces[6].id == 7);
    HOST_CHECK(a->surfaces[5].width == 2 && a->surfaces[5].height == 1);
    HOST_CHECK((Drv.desc.dwFlags & DDSD_MIPMAPCOUNT) && Drv.desc.dwMipMapCount == 7);
    for (i = 0; i < 7; i++)
    {
        surface = fake_find(a->surfaces[i].handle);
        HOST_CHECK(surface->registered);
        HOST_CHECK(surface->local.ddsCaps.dwCaps == (DDSCAPS_TEXTURE | DDSCAPS_MIPMAP | DDSCAPS_COMPLEX
                | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM));
        HOST_CHECK(!!(surface->more.ddsCapsEx.dwCaps2 & DDSCAPS2_MIPMAPSUBLEVEL) == !!i);
        HOST_CHECK(surface->attached_count == (i < 6));
        HOST_CHECK(surface->more.dwMipMapCount == 7 - i);
    }

    Drv.still_drawing = 2;
    HOST_CHECK(xddm_resource_lock(a, 0, &rect, DDLOCK_WRITEONLY | DDLOCK_WAIT, &mapping) == DD_OK);
    HOST_CHECK(Drv.sleeps == 2 && Drv.lock_rect && Drv.lock_flags == DDLOCK_WRITEONLY);
    HOST_CHECK(mapping.pitch == 64 * 2 + 16 && mapping.data == fake_memory + 2 * mapping.pitch + 8);
    HOST_CHECK(xddm_resource_lock(a, 0, NULL, 0, &mapping) == DDERR_SURFACEBUSY);
    HOST_CHECK(xddm_resource_unlock(a, 0) == DD_OK);
    HOST_CHECK(xddm_resource_unlock(a, 0) == DDERR_NOTLOCKED);
    Drv.still_drawing = 1;
    HOST_CHECK(xddm_resource_lock(a, 0, NULL, DDLOCK_DONOTWAIT, &mapping) == DDERR_WASSTILLDRAWING);

    Drv.local_surfaces = 0;
    desc.levels = 1;
    HOST_CHECK(xddm_resource_create(device, &desc, &b) == DD_OK);
    surface = fake_find(b->surfaces[0].handle);
    HOST_CHECK(surface->local.ddsCaps.dwCaps == (DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_NONLOCALVIDMEM));
    HOST_CHECK(b->surfaces[0].id == 8);
    xddm_resource_destroy(a);
    Drv.refuse_nonlocal = TRUE;
    HOST_CHECK(xddm_resource_create(device, &desc, &a) == DDERR_OUTOFVIDEOMEMORY && !a);
    Drv.refuse_nonlocal = FALSE;
    HOST_CHECK(xddm_resource_create(device, &desc, &a) == DD_OK && a->surfaces[0].id == 1);
    xddm_resource_destroy(a);
    Drv.register_result = DDERR_GENERIC;
    HOST_CHECK(xddm_resource_create(device, &desc, &a) == DDERR_GENERIC && !a);
    Drv.register_result = DD_OK;
    xddm_resource_destroy(b);
    HOST_CHECK(fake_surface_count() == 0 && xddm_device_allocate_id(device) == 1);
    xddm_device_free_id(device, 1);

    HOST_CHECK(xddm_device_memory(device, DDSCAPS_NONLOCALVIDMEM, &total, &available) && total == 64 && available == 32);
    xddm_device_decref(device);
}

static void test_render_targets_stay_local(void)
{
    struct xddm_device *device = open_driver(7);
    struct xddm_resource_desc desc = texture_desc(device, D3DFMT_R5G6B5, 64, 64, 1);
    struct xddm_resource *resource;

    Drv.local_surfaces = 0;
    desc.caps |= DDSCAPS_3DDEVICE;
    HOST_CHECK(xddm_resource_create(device, &desc, &resource) == DDERR_OUTOFVIDEOMEMORY);
    desc.caps = DDSCAPS_ZBUFFER;
    desc.format = xddm_device_format(device, D3DFMT_D16);
    HOST_CHECK(xddm_resource_create(device, &desc, &resource) == DDERR_OUTOFVIDEOMEMORY);
    xddm_device_decref(device);
}

static void test_cube_and_volume(void)
{
    static const DWORD faces[] =
    {
        DDSCAPS2_CUBEMAP_POSITIVEX, DDSCAPS2_CUBEMAP_NEGATIVEX, DDSCAPS2_CUBEMAP_POSITIVEY,
        DDSCAPS2_CUBEMAP_NEGATIVEY, DDSCAPS2_CUBEMAP_POSITIVEZ, DDSCAPS2_CUBEMAP_NEGATIVEZ,
    };
    struct xddm_device *device = open_driver(8);
    struct xddm_resource_desc desc = texture_desc(device, D3DFMT_X8R8G8B8, 2048, 2048, 12);
    struct xddm_resource *resource;
    struct fake_surface *surface;
    unsigned int face, level;

    desc.layers = 6;
    desc.caps2 = DDSCAPS2_CUBEMAP;
    HOST_CHECK(xddm_resource_create(device, &desc, &resource) == DD_OK);
    HOST_CHECK(resource->count == 72);
    for (face = 0; face < 6; face++)
    {
        for (level = 0; level < 12; level++)
        {
            surface = fake_find(resource->surfaces[face * 12 + level].handle);
            HOST_CHECK(surface->registered && surface->global.wWidth == 2048u >> level);
            HOST_CHECK((surface->more.ddsCapsEx.dwCaps2 & ~DDSCAPS2_MIPMAPSUBLEVEL)
                    == (DDSCAPS2_CUBEMAP | (face || level ? faces[face] : DDSCAPS2_CUBEMAP_ALLFACES)));
        }
    }
    HOST_CHECK(fake_find(resource->surfaces[0].handle)->attached_count == 6);
    xddm_resource_destroy(resource);

    desc = texture_desc(device, D3DFMT_R5G6B5, 8, 4, 5);
    desc.depth = 16;
    desc.caps2 = DDSCAPS2_VOLUME;
    HOST_CHECK(xddm_resource_create(device, &desc, &resource) == DD_OK);
    surface = fake_find(resource->surfaces[4].handle);
    HOST_CHECK(surface->global.wWidth == 1 && surface->global.wHeight == 1);
    HOST_CHECK(surface->more.ddsCapsEx.dwVolumeDepth == 1 && (surface->more.ddsCapsEx.dwCaps2 & DDSCAPS2_VOLUME));
    HOST_CHECK(fake_find(resource->surfaces[0].handle)->more.ddsCapsEx.dwVolumeDepth == 16);
    HOST_CHECK(resource->surfaces[0].slice_pitch == resource->surfaces[0].pitch * 4);
    xddm_resource_destroy(resource);
    xddm_device_decref(device);
}

static void test_compressed_pitch(void)
{
    struct xddm_device *device = open_driver(7);
    struct xddm_resource_desc desc = texture_desc(device, D3DFMT_DXT1, 64, 32, 2);
    struct xddm_resource *resource;

    Drv.linear_size = TRUE;
    HOST_CHECK(xddm_resource_create(device, &desc, &resource) == DD_OK);
    HOST_CHECK(resource->surfaces[0].pitch == 16 * 8 && resource->surfaces[1].pitch == 8 * 8);
    xddm_resource_destroy(resource);
    Drv.linear_size = FALSE;
    HOST_CHECK(xddm_resource_create(device, &desc, &resource) == DD_OK);
    HOST_CHECK(resource->surfaces[0].pitch == 64 * 2 + 16);
    xddm_resource_destroy(resource);
    xddm_device_decref(device);
}

static void test_flip_chain(void)
{
    struct xddm_device *device = open_driver(7);
    struct xddm_resource_desc desc = texture_desc(device, D3DFMT_R5G6B5, 640, 480, 1);
    struct xddm_resource *chain;
    struct fake_surface *surface;
    HANDLE current, first;
    RECT from = { 0, 0, 320, 240 }, to = { 320, 240, 640, 480 };
    DWORD key = 0xf81f;

    desc.caps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_3DDEVICE;
    desc.buffers = 3;
    HOST_CHECK(xddm_resource_create(device, &desc, &chain) == DD_OK);
    HOST_CHECK(chain->count == 3);
    surface = fake_find(chain->surfaces[0].handle);
    HOST_CHECK(surface->local.ddsCaps.dwCaps == (DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER | DDSCAPS_FLIP
            | DDSCAPS_COMPLEX | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM));
    surface = fake_find(chain->surfaces[1].handle);
    HOST_CHECK(surface->local.ddsCaps.dwCaps == (DDSCAPS_BACKBUFFER | DDSCAPS_FLIP | DDSCAPS_COMPLEX
            | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM));
    surface = fake_find(chain->surfaces[2].handle);
    HOST_CHECK(surface->registered && !(surface->local.ddsCaps.dwCaps & DDSCAPS_BACKBUFFER));
    HOST_CHECK(!surface->attached_count);
    surface = fake_find(chain->surfaces[0].handle);
    HOST_CHECK(surface->attached_count == 1 && fake_handle(surface->attached[0]) == chain->surfaces[1].handle);
    surface = fake_find(chain->surfaces[1].handle);
    HOST_CHECK(surface->attached_count == 1 && fake_handle(surface->attached[0]) == chain->surfaces[2].handle);
    HOST_CHECK(xddm_resource_flip(chain, 1, DDFLIP_NOVSYNC) == DD_OK);
    HOST_CHECK(Drv.flip_from == chain->surfaces[0].handle && Drv.flip_to == chain->surfaces[1].handle && !Drv.to_gdi);
    HOST_CHECK(xddm_resource_flip(chain, 2, DDFLIP_NOVSYNC) == DD_OK);
    HOST_CHECK(Drv.flip_from == chain->surfaces[1].handle && Drv.flip_to == chain->surfaces[2].handle);
    xddm_device_show_desktop(device);
    HOST_CHECK(Drv.flip_from == chain->surfaces[2].handle && Drv.flip_to == chain->surfaces[0].handle && Drv.to_gdi);
    Drv.flip_from = NULL;
    xddm_device_show_desktop(device);
    HOST_CHECK(!Drv.flip_from);
    HOST_CHECK(xddm_resource_flip(chain, 1, DDFLIP_NOVSYNC) == DD_OK);
    HOST_CHECK(Drv.flip_from == chain->surfaces[0].handle);

    Drv.still_drawing = 3;
    HOST_CHECK(xddm_resource_copy(chain, 0, &to, chain, 1, &from, &key) == DD_OK);
    HOST_CHECK(Drv.sleeps == 3 && Drv.blit_src == chain->surfaces[1].handle);
    HOST_CHECK(Drv.blit.dwFlags == (DDBLT_ROP | DDBLT_KEYSRCOVERRIDE) && Drv.blit.dwROPFlags == SRCCOPY);
    HOST_CHECK(Drv.blit.bltFX.ddckSrcColorkey.dwColorSpaceLowValue == key);
    HOST_CHECK(Drv.blit.rDest.left == 320 && Drv.blit.rSrc.right == 320 && Drv.blit.rOrigDest.bottom == 480);
    HOST_CHECK(xddm_resource_fill(chain, 1, &from, 0x1234) == DD_OK);
    HOST_CHECK(Drv.blit.dwFlags == DDBLT_COLORFILL && Drv.blit.bltFX.dwFillColor == 0x1234 && !Drv.blit_src);
    HOST_CHECK(xddm_resource_colour_key(chain, &key) == DD_OK);
    HOST_CHECK(Drv.colour_key.ckNew.dwColorSpaceHighValue == key && Drv.colour_key.dwFlags == DDCKEY_SRCBLT);

    HOST_CHECK(!xddm_resource_lost(chain));
    for (key = 0; key < 3; key++)
        fake_find(chain->surfaces[key].handle)->lost = TRUE;
    HOST_CHECK(xddm_resource_lost(chain));
    Drv.wrong_mode = TRUE;
    HOST_CHECK(xddm_device_restore(device, NULL) == DDERR_WRONGMODE);
    Drv.wrong_mode = FALSE;
    HOST_CHECK(xddm_device_restore(device, NULL) == DD_OK && device->mode == 0);
    Drv.new_mode = TRUE;
    HOST_CHECK(xddm_device_restore(device, NULL) == DD_OK && device->mode == 1);
    HOST_CHECK(xddm_device_restore(device, NULL) == DD_OK && device->mode == 1);
    for (key = 0; key < 3; key++)
        fake_find(chain->surfaces[key].handle)->attached_count = 0;
    key = chain->surfaces[2].id;
    HOST_CHECK(xddm_resource_restore(chain) == DD_OK);
    HOST_CHECK(!xddm_resource_lost(chain) && chain->surfaces[2].id == key);
    Drv.flip_from = NULL;
    xddm_device_show_desktop(device);
    HOST_CHECK(!Drv.flip_from);
    HOST_CHECK(xddm_resource_flip(chain, 2, 0) == DD_OK);
    current = chain->surfaces[2].handle;
    first = chain->surfaces[0].handle;
    xddm_resource_destroy(chain);
    HOST_CHECK(Drv.flip_from == current && Drv.flip_to == first);
    xddm_device_decref(device);
}

static void test_context(void)
{
    struct xddm_device *device = open_driver(7);
    struct xddm_resource_desc desc = texture_desc(device, D3DFMT_R5G6B5, 64, 64, 1);
    struct xddm_resource *colour, *depth;
    struct xddm_context *context;
    struct xddm_buffer *buffer;
    struct xddm_batch batch;
    DWORD error = 0, id;
    unsigned int count;
    BYTE vertices[64];

    desc.caps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE;
    HOST_CHECK(xddm_resource_create(device, &desc, &colour) == DD_OK);
    desc.caps = DDSCAPS_ZBUFFER;
    desc.format = xddm_device_format(device, D3DFMT_D16);
    HOST_CHECK(xddm_resource_create(device, &desc, &depth) == DD_OK);
    HOST_CHECK(xddm_context_create(device, 3, &colour->surfaces[0], &depth->surfaces[0], 4096, 0, &context) == DD_OK);
    HOST_CHECK(!context->indices && !context->index_id);
    HOST_CHECK(Drv.context_version == 3 && Drv.context_colour == colour->surfaces[0].handle
            && Drv.context_depth == depth->surfaces[0].handle);
    HOST_CHECK(context->commands == fake_memory && context->command_capacity == 4096);

    memset(&batch, 0, sizeof(batch));
    batch.commands = context->commands;
    batch.command_offset = 8;
    batch.command_size = 12;
    batch.vertices = vertices;
    batch.fvf = D3DFVF_XYZRHW;
    batch.stride = 16;
    batch.vertex_count = 4;
    memset(fake_memory, 0xab, 32);
    Drv.still_drawing = 2;
    HOST_CHECK(xddm_context_submit(context, &batch, &error) == DD_OK);
    HOST_CHECK(Drv.submits == 3 && Drv.sleeps == 2 && Drv.seen_commands[0] == 0xab);
    HOST_CHECK(Drv.draw.dwFlags == D3DNTHALDP2_USERMEMVERTICES && Drv.draw.lpVertices == vertices);
    HOST_CHECK(Drv.draw.dwVertexType == D3DFVF_XYZRHW && Drv.draw.dwVertexSize == 16);
    HOST_CHECK(Drv.draw.dwVertexLength == 4 && Drv.draw.dwVertexOffset == 0);
    HOST_CHECK(Drv.draw.dwCommandOffset == 8 && Drv.draw.dwCommandLength == 12);
    HOST_CHECK(!Drv.draw_vertices);
    HOST_CHECK(xddm_buffer_create(device, FALSE, 0, 1000, &buffer) == DD_OK);
    batch.vertices = NULL;
    batch.buffer = buffer;
    batch.vertex_offset = 48;
    HOST_CHECK(xddm_context_submit(context, &batch, &error) == DD_OK);
    HOST_CHECK(Drv.draw_vertices == buffer->handle && !Drv.draw.dwFlags && !Drv.draw.lpVertices);
    HOST_CHECK(Drv.draw.dwVertexOffset == 48 && Drv.draw.dwVertexLength == 4 && Drv.draw.dwVertexSize == 16);
    xddm_buffer_destroy(buffer);
    batch.vertices = vertices;
    batch.buffer = NULL;
    batch.vertex_offset = 0;
    Drv.submit_result = D3DNTERR_COMMAND_UNPARSED;
    Drv.response_rounds = 1;
    Drv.unparsed_offset = 4;
    HOST_CHECK(xddm_context_submit(context, &batch, &error) == D3DNTERR_COMMAND_UNPARSED && error == 12);
    xddm_context_destroy(context);
    HOST_CHECK(Drv.contexts == 0);

    HOST_CHECK(xddm_context_create(device, 4, &colour->surfaces[0], NULL, 4096, 512, &context) == DD_OK && Drv.context_version == 4);
    HOST_CHECK(context->indices == (WORD *)fake_indices && context->index_capacity == 512 && context->index_id);
    HOST_CHECK(Drv.registered_root == context->index_id && fake_find(context->index_buffer)->registered);
    id = context->index_id;
    xddm_context_destroy(context);
    HOST_CHECK(!Drv.contexts && !(device->ids[id / 32] & (1u << (id % 32))));
    count = fake_surface_count();
    Drv.no_index_buffer = TRUE;
    HOST_CHECK(xddm_context_create(device, 4, &colour->surfaces[0], NULL, 4096, 512, &context) == DDERR_OUTOFMEMORY && !context);
    Drv.no_index_buffer = FALSE;
    Drv.register_result = DDERR_GENERIC;
    HOST_CHECK(xddm_context_create(device, 4, &colour->surfaces[0], NULL, 4096, 512, &context) == DDERR_GENERIC && !context);
    Drv.register_result = DD_OK;
    HOST_CHECK(!Drv.contexts && fake_surface_count() == count && !(device->ids[id / 32] & (1u << (id % 32))));
    xddm_resource_destroy(depth);
    xddm_resource_destroy(colour);
    HOST_CHECK(fake_surface_count() == 0);
    xddm_device_decref(device);
}

static struct
{
    unsigned int count;
    DWORD query, size, value;
} Answers;

static void answered(void *owner, DWORD query, const void *data, DWORD size)
{
    HOST_CHECK(owner == &Answers);
    Answers.count++;
    Answers.query = query;
    Answers.size = size;
    Answers.value = size >= sizeof(DWORD) ? *(const DWORD *)data : 0;
}

static unsigned int answer(struct xddm_context *context, const struct xddm_batch *batch, const DWORD *words, DWORD count, DWORD size)
{
    DWORD error = 0;

    memset(&Answers, 0, sizeof(Answers));
    memset(Drv.response, 0xee, sizeof(Drv.response));
    memcpy(Drv.response, words, count * sizeof(*words));
    Drv.response_size = size;
    Drv.response_rounds = 1;
    Drv.submits = 0;
    HOST_CHECK(xddm_context_submit(context, batch, &error) == DD_OK);
    return Answers.count;
}

static void test_responses(void)
{
    static const DWORD two[] = { 0x00020058, 32, 5, 4, 1, 6, 4, 77 };
    static const DWORD parts[] = { 0x00010058, 20, 5, 4, 1, 0x00000057, 8, 0x00010058, 20, 9, 4, 3 };
    static const DWORD long_data[] = { 0x00010058, 20, 5, 0xfffffff0, 1 };
    static const DWORD long_total[] = { 0x00010058, 0xfffffff8, 5, 4, 1 };
    static const DWORD short_total[] = { 0x00010058, 4, 5, 4, 1 };
    static const DWORD many[] = { 0xffff0058, 20, 5, 4, 1, 6, 4, 77 };
    static const DWORD odd[] = { 0x00010001, 20, 5, 4, 1 };
    static const DWORD empty[] = { 0x00000057, 0 };
    static const DWORD more[] = { 0x00010058, 20, 5, 4, 1, 0x00000057, 0 };
    DWORD error;
    static const DWORD cut[] = { 0x00010058, 12, 5, 0 };
    struct xddm_device *device = open_driver(9);
    struct xddm_resource_desc desc = texture_desc(device, D3DFMT_R5G6B5, 64, 64, 1);
    struct xddm_context *context;
    struct xddm_resource *colour;
    struct xddm_batch batch;

    desc.caps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE;
    HOST_CHECK(xddm_resource_create(device, &desc, &colour) == DD_OK);
    HOST_CHECK(xddm_context_create(device, 5, &colour->surfaces[0], NULL, 4096, 0, &context) == DD_OK);
    memset(&batch, 0, sizeof(batch));
    batch.commands = context->commands;
    batch.command_offset = 16;
    batch.command_size = 12;

    HOST_CHECK(answer(context, &batch, two, 8, 32) == 0);
    context->response = answered;
    context->response_owner = &Answers;
    HOST_CHECK(answer(context, &batch, two, 8, 32) == 2 && Answers.query == 6 && Answers.size == 4 && Answers.value == 77);
    HOST_CHECK(answer(context, &batch, two, 8, 20) == 0);
    HOST_CHECK(answer(context, &batch, parts, 12, 48) == 2 && Answers.query == 9 && Answers.value == 3);
    HOST_CHECK(answer(context, &batch, parts, 12, 0xffffffff) == 2);
    HOST_CHECK(answer(context, &batch, long_data, 5, 20) == 0);
    HOST_CHECK(answer(context, &batch, long_total, 5, 20) == 0);
    HOST_CHECK(answer(context, &batch, short_total, 5, 20) == 0);
    HOST_CHECK(answer(context, &batch, many, 8, 20) == 1 && Answers.query == 5);
    HOST_CHECK(answer(context, &batch, odd, 5, 20) == 0);
    HOST_CHECK(answer(context, &batch, two, 8, 7) == 0);
    HOST_CHECK(answer(context, &batch, empty, 2, 32) == 0);
    HOST_CHECK(answer(context, &batch, cut, 4, 12) == 0);
    HOST_CHECK(answer(context, &batch, two, 8, 32) == 2 && Drv.submits == 1);
    HOST_CHECK(Drv.draw.dwCommandLength == 12 && Drv.draw.dwCommandOffset == 16);
    batch.vertices = (const BYTE *)two;
    batch.vertex_count = 3;
    batch.stride = 8;
    HOST_CHECK(answer(context, &batch, more, 7, 28) == 1 && Drv.submits == 2);
    HOST_CHECK(!Drv.draw.dwCommandLength && !Drv.draw.dwCommandOffset && !Drv.draw.dwVertexLength);
    HOST_CHECK(answer(context, &batch, empty, 2, 8) == 0 && Drv.submits == 1);
    Drv.response_rounds = 3;
    memcpy(Drv.response, more, sizeof(more));
    Drv.response_size = sizeof(more);
    Drv.submits = Answers.count = 0;
    HOST_CHECK(xddm_context_submit(context, &batch, &error) == DD_OK && Answers.count == 3 && Drv.submits == 4);
    batch.vertex_count = 0;
    HOST_CHECK(answer(context, &batch, two, 8, 32) == 2);
    Drv.submit_result = D3DNTERR_COMMAND_UNPARSED;
    Drv.response_rounds = 1;
    memset(&Answers, 0, sizeof(Answers));
    HOST_CHECK(xddm_context_submit(context, &batch, &desc.width) == D3DNTERR_COMMAND_UNPARSED && !Answers.count);
    xddm_context_destroy(context);
    xddm_resource_destroy(colour);
    xddm_device_decref(device);
}

static void test_buffers(void)
{
    struct xddm_device *device = open_driver(8);
    struct xddm_buffer *buffer;
    unsigned int count, id;
    void *memory;

    device->info.caps.DevCaps |= D3DDEVCAPS_HWVERTEXBUFFER | D3DDEVCAPS_HWINDEXBUFFER;
    HOST_CHECK(xddm_buffer_create(device, FALSE, DDSCAPS2_RTPATCHES, 1000, &buffer) == DD_OK && buffer->size == 1000 && Drv.buffer_creates == 1);
    HOST_CHECK(Drv.buffer_caps == (DDSCAPS_EXECUTEBUFFER | DDSCAPS_VIDEOMEMORY | DDSCAPS_WRITEONLY));
    HOST_CHECK(Drv.buffer_kind == (DDSCAPS2_RESERVED1 | DDSCAPS2_RTPATCHES) && Drv.registered_root == buffer->id && buffer->id);
    id = buffer->id;
    memory = NULL;
    Drv.still_drawing = 2;
    HOST_CHECK(xddm_buffer_lock(buffer, DDLOCK_DISCARDCONTENTS, &memory) == DD_OK && memory == fake_memory);
    HOST_CHECK(Drv.locks == 3 && Drv.lock_flags == (DDLOCK_WRITEONLY | DDLOCK_DISCARDCONTENTS) && !Drv.lock_rect);
    HOST_CHECK(fake_find(buffer->handle)->locked);
    xddm_buffer_unlock(buffer);
    HOST_CHECK(!fake_find(buffer->handle)->locked);
    HOST_CHECK(xddm_buffer_lock(buffer, DDLOCK_NOOVERWRITE, &memory) == DD_OK);
    HOST_CHECK(Drv.lock_flags == (DDLOCK_WRITEONLY | DDLOCK_NOOVERWRITE));
    xddm_buffer_unlock(buffer);
    fake_find(buffer->handle)->lost = TRUE;
    HOST_CHECK(xddm_buffer_lock(buffer, 0, &memory) == DDERR_SURFACELOST && !memory);
    xddm_buffer_destroy(buffer);
    HOST_CHECK(!fake_surface_count() && !(device->ids[id / 32] & (1u << (id % 32))));

    HOST_CHECK(xddm_buffer_create(device, TRUE, 0, 64, &buffer) == DD_OK && Drv.buffer_kind == XDDM_INDEX_BUFFER);
    HOST_CHECK(Drv.buffer_caps & DDSCAPS_VIDEOMEMORY);
    xddm_buffer_destroy(buffer);

    Drv.buffer_creates = 0;
    Drv.no_driver_buffer = TRUE;
    HOST_CHECK(xddm_buffer_create(device, FALSE, 0, 64, &buffer) == DD_OK && Drv.buffer_creates == 2);
    HOST_CHECK(Drv.buffer_caps == (DDSCAPS_EXECUTEBUFFER | DDSCAPS_SYSTEMMEMORY));
    Drv.locks = 0;
    HOST_CHECK(xddm_buffer_lock(buffer, 0, &memory) == DD_OK && memory == fake_memory && !Drv.locks);
    xddm_buffer_unlock(buffer);
    xddm_buffer_destroy(buffer);
    Drv.no_driver_buffer = FALSE;

    device->info.caps.DevCaps &= ~D3DDEVCAPS_HWVERTEXBUFFER;
    HOST_CHECK(xddm_buffer_create(device, FALSE, 0, 64, &buffer) == DD_OK && (Drv.buffer_caps & DDSCAPS_SYSTEMMEMORY));
    xddm_buffer_destroy(buffer);
    HOST_CHECK(xddm_buffer_create(device, TRUE, 0, 64, &buffer) == DD_OK && (Drv.buffer_caps & DDSCAPS_VIDEOMEMORY));
    xddm_buffer_destroy(buffer);
    device->info.caps.DevCaps &= ~D3DDEVCAPS_HWINDEXBUFFER;
    HOST_CHECK(xddm_buffer_create(device, TRUE, 0, 64, &buffer) == DD_OK && (Drv.buffer_caps & DDSCAPS_SYSTEMMEMORY));
    xddm_buffer_destroy(buffer);

    count = fake_surface_count();
    Drv.no_index_buffer = TRUE;
    HOST_CHECK(xddm_buffer_create(device, TRUE, 0, 64, &buffer) == DDERR_OUTOFMEMORY && !buffer);
    Drv.register_result = DDERR_GENERIC;
    HOST_CHECK(xddm_buffer_create(device, FALSE, 0, 64, &buffer) == DDERR_GENERIC && !buffer);
    HOST_CHECK(fake_surface_count() == count && !(device->ids[id / 32] & (1u << (id % 32))) && device->refcount == 1);
    xddm_device_decref(device);
}

static void test_level7_buffers(void)
{
    struct xddm_device *device = open_driver(7);
    struct xddm_buffer *buffer;

    HOST_CHECK(xddm_buffer_create(device, FALSE, 0, 64, &buffer) == DD_OK && Drv.buffer_creates == 1);
    HOST_CHECK(Drv.buffer_caps & DDSCAPS_VIDEOMEMORY);
    xddm_buffer_destroy(buffer);
    xddm_device_decref(device);
}

int main(void)
{
    test_buffers();
    test_level7_buffers();
    test_responses();
    test_formats();
    test_level7_caps();
    test_level7_gaps();
    test_new_drivers();
    test_textures();
    test_render_targets_stay_local();
    test_cube_and_volume();
    test_compressed_pitch();
    test_flip_chain();
    test_context();
    return HOST_CHECK_DONE();
}
