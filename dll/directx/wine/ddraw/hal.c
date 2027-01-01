/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Video memory surfaces driven by an XDDM display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winternl.h>
#include <winddi.h>
#include <d3dnthal.h>
#include <d3dkmthk.h>
#include <prntfont.h>
#include <ntgdityp.h>
#include <psdk/ntgdi.h>

#include "hal.h"

#define HAL_CAPS (DDCAPS_BLT | DDCAPS_BLTCOLORFILL | DDCAPS_BLTDEPTHFILL | DDCAPS_BLTSTRETCH | DDCAPS_COLORKEY \
        | DDCAPS_COLORKEYHWASSIST | DDCAPS_READSCANLINE)
#define HAL_3D_SURFACE_CAPS (DDSCAPS_3DDEVICE | DDSCAPS_ZBUFFER)
#define HAL_SURFACE_CAPS (DDSCAPS_BACKBUFFER | DDSCAPS_COMPLEX | DDSCAPS_FLIP | DDSCAPS_FRONTBUFFER \
        | DDSCAPS_LOCALVIDMEM | DDSCAPS_OFFSCREENPLAIN | DDSCAPS_PRIMARYSURFACE | DDSCAPS_VIDEOMEMORY \
        | HAL_3D_SURFACE_CAPS)
#define HAL_FLIP_FLAGS (DDFLIP_NOVSYNC | DDFLIP_INTERVAL2 | DDFLIP_INTERVAL3 | DDFLIP_INTERVAL4 | DDFLIP_WAIT)

static BOOL hal_is_indexed(const DDPIXELFORMAT *format)
{
    return (format->dwFlags & DDPF_PALETTEINDEXED8) && format->dwRGBBitCount == 8;
}

BOOL ddraw_hal_same_format(const DDPIXELFORMAT *a, const DDPIXELFORMAT *b)
{
    if (hal_is_indexed(a) && hal_is_indexed(b))
        return TRUE;
    return a->dwFlags == b->dwFlags && a->dwRGBBitCount == b->dwRGBBitCount && a->dwRBitMask == b->dwRBitMask
            && a->dwGBitMask == b->dwGBitMask && a->dwBBitMask == b->dwBBitMask;
}

static BOOL hal_rect_contains(const RECT *outer, const RECT *inner)
{
    return inner->left >= outer->left && inner->top >= outer->top
            && inner->right <= outer->right && inner->bottom <= outer->bottom;
}

static BOOL hal_rects_touch(const RECT *a, const RECT *b)
{
    return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
}

static void hal_surface_invalidate(struct ddraw_hal_surface *surface, const RECT *rect)
{
    if (!rect || hal_rects_touch(&surface->cached, rect))
        memset(&surface->cached, 0, sizeof(surface->cached));
}

static void hal_surface_set_cached(struct ddraw_hal_surface *surface, const RECT *rect)
{
    if (surface->handle != surface->hal->gdi && !ddraw_hal_surface_is_cached(surface, rect))
        surface->cached = *rect;
}

void ddraw_hal_surface_attach(struct ddraw_hal_surface *surface, struct wined3d_texture *texture)
{
    if (!surface->chain)
        return;
    surface->texture = texture;
    wined3d_xddm_texture_attach(texture, surface->chain, surface->index);
}

void ddraw_hal_surface_sync(struct ddraw_hal_surface *surface, BOOL write)
{
    if (surface->texture)
        wined3d_xddm_texture_sync(surface->texture, write);
}

static BOOL hal_query(struct ddraw_hal *hal)
{
    DWORD callback_flags[3], heap_count, fourcc_count;
    DD_HALINFO info;

    hal->usable = FALSE;
    memset(&info, 0, sizeof(info));
    if (!NtGdiDdQueryDirectDrawObject(hal->object, &info, callback_flags, NULL, NULL, NULL, NULL,
            &heap_count, NULL, &fourcc_count, NULL))
        return FALSE;

    hal->caps = info.ddCaps.dwCaps & HAL_CAPS;
    hal->caps2 = hal->shared ? info.ddCaps.dwCaps2 & DDCAPS2_NONLOCALVIDMEM : 0;
    hal->colour_key_caps = info.ddCaps.dwCKeyCaps & DDCKEYCAPS_SRCBLT;
    hal->fx_caps = info.ddCaps.dwFXCaps & (DDFXCAPS_BLTSTRETCHX | DDFXCAPS_BLTSTRETCHY
            | DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY);
    hal->surface_caps = info.ddCaps.ddsCaps.dwCaps & HAL_SURFACE_CAPS;
    hal->width = info.vmiData.dwDisplayWidth;
    hal->height = info.vmiData.dwDisplayHeight;
    hal->format = info.vmiData.ddpfDisplay;
    hal->usable = TRUE;
    return TRUE;
}

struct ddraw_hal *ddraw_hal_create(HDC dc, struct wined3d_device *device)
{
    struct ddraw_hal *hal;

    if (!(hal = calloc(1, sizeof(*hal))))
        return NULL;
    hal->refcount = 1;
    if (device && (hal->shared = wined3d_xddm_device_acquire(device)))
    {
        hal->device = device;
        hal->object = wined3d_xddm_device_object(hal->shared);
        wined3d_xddm_device_refresh(hal->shared, &hal->mode);
    }
    else if (!(hal->object = NtGdiDdCreateDirectDrawObject(dc)))
    {
        free(hal);
        return NULL;
    }
    if (!hal_query(hal))
    {
        ddraw_hal_decref(hal);
        return NULL;
    }
    return hal;
}

void ddraw_hal_decref(struct ddraw_hal *hal)
{
    LONG refcount = InterlockedDecrement(&hal->refcount);

    assert(refcount >= 0);
    if (refcount)
        return;
    if (hal->shared)
        wined3d_xddm_device_release(hal->shared);
    else
        NtGdiDdDeleteDirectDrawObject(hal->object);
    free(hal);
}

BOOL ddraw_hal_refresh(struct ddraw_hal *hal)
{
    BOOL new_mode = FALSE, result;
    DWORD mode;

    if (hal->shared)
    {
        if ((result = wined3d_xddm_device_refresh(hal->shared, &mode)))
        {
            new_mode = mode != hal->mode;
            hal->mode = mode;
        }
    }
    else
    {
        result = NtGdiDdReenableDirectDrawObject(hal->object, &new_mode);
    }
    if (!result)
    {
        hal->usable = FALSE;
        return FALSE;
    }
    if (!new_mode && hal->usable)
        return TRUE;
    if (new_mode)
    {
        hal->visible = hal->gdi;
        if (hal->exclusive)
        {
            hal->exclusive = FALSE;
            ddraw_hal_set_exclusive(hal, TRUE);
        }
    }
    return hal_query(hal);
}

BOOL ddraw_hal_supports(const struct ddraw_hal *hal, const DDPIXELFORMAT *format,
        DWORD caps, DWORD caps2, DWORD width, DWORD height)
{
    if (!hal->usable || caps2 || (caps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_TEXTURE | DDSCAPS_OVERLAY
            | DDSCAPS_MIPMAP | DDSCAPS_NONLOCALVIDMEM | DDSCAPS_OWNDC)))
        return FALSE;
    if (caps & HAL_3D_SURFACE_CAPS & ~hal->surface_caps)
        return FALSE;
    if (caps & DDSCAPS_ZBUFFER)
        return !(caps & (DDSCAPS_3DDEVICE | DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP))
                && (format->dwFlags & DDPF_ZBUFFER) && (format->dwZBufferBitDepth == 16
                || format->dwZBufferBitDepth == 24 || format->dwZBufferBitDepth == 32);
    if (!hal_is_indexed(format) && (format->dwFlags != DDPF_RGB || (format->dwRGBBitCount != 16
            && format->dwRGBBitCount != 24 && format->dwRGBBitCount != 32)))
        return FALSE;
    if (!ddraw_hal_same_format(format, &hal->format))
        return FALSE;
    return !(caps & DDSCAPS_PRIMARYSURFACE) || (width == hal->width && height == hal->height);
}

void ddraw_hal_set_exclusive(struct ddraw_hal *hal, BOOL exclusive)
{
    DD_SETEXCLUSIVEMODEDATA data;

    if (hal->exclusive == exclusive)
        return;
    memset(&data, 0, sizeof(data));
    data.dwEnterExcl = exclusive;
    data.ddRVal = DDERR_GENERIC;
    if (NtGdiDdSetExclusiveMode(hal->object, &data) == DDHAL_DRIVER_HANDLED && data.ddRVal == DD_OK)
        hal->exclusive = exclusive;
    else if (!exclusive)
        hal->exclusive = FALSE;
}

static HRESULT hal_flip(struct ddraw_hal *hal, HANDLE current, HANDLE target, DWORD flags, BOOL wait)
{
    DD_FLIPTOGDISURFACEDATA gdi_data;
    DD_FLIPDATA data;

    if (hal->gdi && (current == hal->gdi || target == hal->gdi))
    {
        memset(&gdi_data, 0, sizeof(gdi_data));
        gdi_data.dwToGDI = target == hal->gdi;
        NtGdiDdFlipToGDISurface(hal->object, &gdi_data);
    }
    for (;;)
    {
        memset(&data, 0, sizeof(data));
        data.dwFlags = flags & HAL_FLIP_FLAGS;
        data.ddRVal = DDERR_GENERIC;
        if (NtGdiDdFlip(current, target, NULL, NULL, &data) != DDHAL_DRIVER_HANDLED)
            return DDERR_UNSUPPORTED;
        if (data.ddRVal != DDERR_WASSTILLDRAWING || !wait)
            return data.ddRVal;
        Sleep(0);
    }
}

void ddraw_hal_show_gdi(struct ddraw_hal *hal)
{
    HANDLE gdi = hal->gdi, visible = hal->visible;

    if (!gdi || visible == gdi)
        return;
    if (hal->shared)
    {
        wined3d_xddm_device_show_desktop(hal->shared);
        hal->visible = gdi;
        return;
    }
    if (hal_flip(hal, visible, gdi, 0, TRUE) == DD_OK)
        hal->visible = gdi;
}

BOOL ddraw_hal_available_memory(struct ddraw_hal *hal, DWORD caps, DWORD *total, DWORD *available)
{
    DD_GETAVAILDRIVERMEMORYDATA data;

    memset(&data, 0, sizeof(data));
    data.DDSCaps.dwCaps = caps;
    data.ddRVal = DDERR_GENERIC;
    if (NtGdiDdGetAvailDriverMemory(hal->object, &data) != DDHAL_DRIVER_HANDLED || data.ddRVal != DD_OK)
        return FALSE;
    *total = data.dwTotal;
    *available = data.dwFree;
    return TRUE;
}

BOOL ddraw_hal_wait_vertical_blank(struct ddraw_hal *hal, DWORD flags, BOOL *in_vblank)
{
    DD_WAITFORVERTICALBLANKDATA data;

    memset(&data, 0, sizeof(data));
    data.dwFlags = flags;
    data.ddRVal = DDERR_GENERIC;
    if (NtGdiDdWaitForVerticalBlank(hal->object, &data) != DDHAL_DRIVER_HANDLED || data.ddRVal != DD_OK)
        return FALSE;
    *in_vblank = !!data.bIsInVB;
    return TRUE;
}

BOOL ddraw_hal_scan_line(struct ddraw_hal *hal, DWORD *line, HRESULT *result)
{
    DD_GETSCANLINEDATA data;

    memset(&data, 0, sizeof(data));
    data.ddRVal = DDERR_GENERIC;
    if (NtGdiDdGetScanLine(hal->object, &data) != DDHAL_DRIVER_HANDLED
            || (data.ddRVal != DD_OK && data.ddRVal != DDERR_VERTICALBLANKINPROGRESS))
        return FALSE;
    *line = data.dwScanLine;
    *result = data.ddRVal;
    return TRUE;
}

static HRESULT hal_place_chain(struct ddraw_hal *hal, struct ddraw_hal_surface **surfaces, unsigned int count)
{
    struct xddm_storage *chain = surfaces[0]->chain;
    unsigned int i;
    HRESULT hr;

    if (chain)
        hr = wined3d_xddm_chain_restore(chain);
    else
        hr = wined3d_xddm_chain_create(hal->device, &surfaces[0]->format, surfaces[0]->caps, surfaces[0]->width,
                surfaces[0]->height, count, &chain);
    if (hr != DD_OK)
        return hr;
    for (i = 0; i < count; ++i)
    {
        if (!surfaces[i]->chain)
        {
            surfaces[i]->chain = chain;
            surfaces[i]->index = i;
            if (i)
                wined3d_xddm_chain_incref(chain);
        }
        assert(surfaces[i]->chain == chain);
        surfaces[i]->handle = wined3d_xddm_chain_surface(chain, surfaces[i]->index, &surfaces[i]->pitch);
        if (surfaces[i]->caps & DDSCAPS_PRIMARYSURFACE)
            hal->gdi = hal->visible = surfaces[i]->handle;
    }
    return DD_OK;
}

static HRESULT hal_place_surfaces(struct ddraw_hal *hal, struct ddraw_hal_surface **surfaces, unsigned int count)
{
    HANDLE *old_handles, *new_handles;
    DD_CREATESURFACEDATA data;
    DD_SURFACE_GLOBAL *global;
    DD_SURFACE_LOCAL *local;
    DD_SURFACE_MORE *more;
    DDSURFACEDESC desc;
    unsigned int i;
    HRESULT hr;

    if (hal->shared)
        return hal_place_chain(hal, surfaces, count);
    old_handles = calloc(count, sizeof(*old_handles));
    new_handles = calloc(count, sizeof(*new_handles));
    global = calloc(count, sizeof(*global));
    local = calloc(count, sizeof(*local));
    more = calloc(count, sizeof(*more));
    if (!old_handles || !new_handles || !global || !local || !more)
    {
        hr = DDERR_OUTOFMEMORY;
        goto done;
    }

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = surfaces[0]->width;
    desc.dwHeight = surfaces[0]->height;
    desc.ddpfPixelFormat = surfaces[0]->format;
    desc.ddsCaps.dwCaps = surfaces[0]->caps;
    for (i = 0; i < count; ++i)
    {
        old_handles[i] = surfaces[i]->handle;
        global[i].wWidth = surfaces[i]->width;
        global[i].wHeight = surfaces[i]->height;
        global[i].ddpfSurface = surfaces[i]->format;
        local[i].dwFlags = DDRAWISURF_HASPIXELFORMAT;
        local[i].ddsCaps.dwCaps = surfaces[i]->caps;
    }

    memset(&data, 0, sizeof(data));
    data.dwSCnt = count;
    data.ddRVal = DDERR_GENERIC;
    if (NtGdiDdCreateSurface(hal->object, old_handles, &desc, global, local, more, &data, new_handles)
            != DDHAL_DRIVER_HANDLED)
        hr = DDERR_UNSUPPORTED;
    else
        hr = data.ddRVal;
    if (hr != DD_OK)
        goto done;

    for (i = 0; i < count; ++i)
    {
        surfaces[i]->handle = new_handles[i];
        surfaces[i]->pitch = global[i].lPitch;
        hal_surface_invalidate(surfaces[i], NULL);
        if (surfaces[i]->caps & DDSCAPS_PRIMARYSURFACE)
            hal->gdi = hal->visible = surfaces[i]->handle;
    }
    /* Drivers follow the chain until it ends, so the last buffer is not attached to the first. */
    for (i = 1; i < count; ++i)
        NtGdiDdAttachSurface(surfaces[i - 1]->handle, surfaces[i]->handle);

done:
    free(more);
    free(local);
    free(global);
    free(new_handles);
    free(old_handles);
    return hr;
}

HRESULT ddraw_hal_create_surfaces(struct ddraw_hal *hal, const DDPIXELFORMAT *format, DWORD caps,
        DWORD width, DWORD height, unsigned int count, struct ddraw_hal_surface **surfaces)
{
    unsigned int i;
    HRESULT hr;

    assert(count);
    memset(surfaces, 0, count * sizeof(*surfaces));
    if ((caps & DDSCAPS_PRIMARYSURFACE) && hal->gdi)
        return DDERR_PRIMARYSURFACEALREADYEXISTS;

    for (i = 0; i < count; ++i)
    {
        if (!(surfaces[i] = calloc(1, sizeof(*surfaces[i]))))
        {
            hr = DDERR_OUTOFMEMORY;
            goto fail;
        }
        InterlockedIncrement(&hal->refcount);
        surfaces[i]->hal = hal;
        surfaces[i]->width = width;
        surfaces[i]->height = height;
        surfaces[i]->format = *format;
        surfaces[i]->caps = (caps & HAL_SURFACE_CAPS) | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
        if (i)
        {
            surfaces[i]->caps &= ~(DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER);
            if (i == 1)
                surfaces[i]->caps |= DDSCAPS_BACKBUFFER;
        }
    }
    if ((hr = hal_place_surfaces(hal, surfaces, count)) == DD_OK)
        return DD_OK;

fail:
    for (i = 0; i < count; ++i)
    {
        if (surfaces[i])
            ddraw_hal_surface_destroy(surfaces[i]);
        surfaces[i] = NULL;
    }
    return hr;
}

HRESULT ddraw_hal_restore_surfaces(struct ddraw_hal_surface **surfaces, unsigned int count)
{
    struct ddraw_hal *hal = surfaces[0]->hal;
    unsigned int i;

    if (!ddraw_hal_refresh(hal))
        return DDERR_WRONGMODE;
    for (i = 0; i < count; ++i)
    {
        if (!(surfaces[i]->caps & DDSCAPS_ZBUFFER) && !ddraw_hal_same_format(&surfaces[i]->format, &hal->format))
            return DDERR_WRONGMODE;
        if ((surfaces[i]->caps & DDSCAPS_PRIMARYSURFACE)
                && (surfaces[i]->width != hal->width || surfaces[i]->height != hal->height))
            return DDERR_WRONGMODE;
        if (surfaces[i]->locked)
            return DDERR_SURFACEBUSY;
    }
    return hal_place_surfaces(hal, surfaces, count);
}

void ddraw_hal_surface_destroy(struct ddraw_hal_surface *surface)
{
    struct ddraw_hal *hal = surface->hal;

    if (surface->handle)
    {
        if (surface->dc)
            ddraw_hal_surface_release_dc(surface);
        if (surface->locked)
            ddraw_hal_surface_unlock(surface);
        if (surface->handle == hal->gdi)
            hal->gdi = hal->visible = NULL;
        else if (surface->handle == hal->visible)
            hal->visible = hal->gdi;
        if (surface->chain)
            wined3d_xddm_chain_decref(surface->chain);
        else
            NtGdiDdDeleteSurfaceObject(surface->handle);
    }
    free(surface);
    ddraw_hal_decref(hal);
}

HRESULT ddraw_hal_surface_status(const struct ddraw_hal_surface *surface, BOOL flip, DWORD flags)
{
    DD_GETFLIPSTATUSDATA flip_data;
    DD_GETBLTSTATUSDATA blt_data;

    if (flip)
    {
        memset(&flip_data, 0, sizeof(flip_data));
        flip_data.dwFlags = flags;
        return NtGdiDdGetFlipStatus(surface->handle, &flip_data) == DDHAL_DRIVER_HANDLED ? flip_data.ddRVal : DD_OK;
    }
    memset(&blt_data, 0, sizeof(blt_data));
    blt_data.dwFlags = flags;
    return NtGdiDdGetBltStatus(surface->handle, &blt_data) == DDHAL_DRIVER_HANDLED ? blt_data.ddRVal : DD_OK;
}

BOOL ddraw_hal_surface_lost(const struct ddraw_hal_surface *surface)
{
    return ddraw_hal_surface_status(surface, FALSE, DDGBS_ISBLTDONE) == DDERR_SURFACELOST;
}

static HRESULT hal_lock(struct ddraw_hal_surface *surface, const RECT *rect, DWORD flags, void **data)
{
    DD_LOCKDATA lock;

    *data = NULL;
    if (surface->locked)
        return DDERR_SURFACEBUSY;
    ddraw_hal_surface_sync(surface, !(flags & DDLOCK_READONLY));
    for (;;)
    {
        memset(&lock, 0, sizeof(lock));
        lock.dwFlags = flags & (DDLOCK_READONLY | DDLOCK_WRITEONLY);
        lock.ddRVal = DDERR_GENERIC;
        if (rect)
        {
            lock.bHasRect = TRUE;
            lock.rArea.left = rect->left;
            lock.rArea.top = rect->top;
            lock.rArea.right = rect->right;
            lock.rArea.bottom = rect->bottom;
        }
        if (NtGdiDdLock(surface->handle, &lock, NULL) != DDHAL_DRIVER_HANDLED)
            return DDERR_GENERIC;
        if (lock.ddRVal != DDERR_WASSTILLDRAWING || (flags & DDLOCK_DONOTWAIT))
            break;
        Sleep(0);
    }
    if (lock.ddRVal != DD_OK)
        return lock.ddRVal;
    surface->locked = TRUE;
    *data = lock.lpSurfData;
    return DD_OK;
}

HRESULT ddraw_hal_surface_lock(struct ddraw_hal_surface *surface, const RECT *rect, DWORD flags, void **data)
{
    HRESULT hr = hal_lock(surface, rect, flags, data);

    if (hr == DD_OK && !(flags & DDLOCK_READONLY))
        hal_surface_invalidate(surface, rect);
    return hr;
}

HRESULT ddraw_hal_surface_unlock(struct ddraw_hal_surface *surface)
{
    DD_UNLOCKDATA data;

    if (!surface->locked)
        return DDERR_NOTLOCKED;
    surface->locked = FALSE;
    memset(&data, 0, sizeof(data));
    data.ddRVal = DDERR_GENERIC;
    if (NtGdiDdUnlock(surface->handle, &data) != DDHAL_DRIVER_HANDLED)
        return DDERR_GENERIC;
    return data.ddRVal;
}

static HRESULT hal_blt(struct ddraw_hal_surface *dst, struct ddraw_hal_surface *src, const DD_BLTDATA *request,
        BOOL wait)
{
    DD_BLTDATA data;

    for (;;)
    {
        data = *request;
        data.ddRVal = DDERR_GENERIC;
        if (NtGdiDdBlt(dst->handle, src ? src->handle : NULL, &data) != DDHAL_DRIVER_HANDLED)
            return DDERR_UNSUPPORTED;
        if (data.ddRVal != DDERR_WASSTILLDRAWING || !wait)
            return data.ddRVal;
        Sleep(0);
    }
}

static void hal_fill_memory(BYTE *memory, LONG pitch, LONG width, LONG height, unsigned int pixel_size, DWORD colour)
{
    LONG x, y;

    for (y = 0; y < height; ++y, memory += pitch)
    {
        switch (pixel_size)
        {
            case 1:
                memset(memory, (BYTE)colour, width);
                break;
            case 2:
                for (x = 0; x < width; ++x)
                    ((WORD *)memory)[x] = (WORD)colour;
                break;
            case 3:
                for (x = 0; x < width; ++x)
                {
                    memory[x * 3] = (BYTE)colour;
                    memory[x * 3 + 1] = (BYTE)(colour >> 8);
                    memory[x * 3 + 2] = (BYTE)(colour >> 16);
                }
                break;
            default:
                assert(pixel_size == 4);
                for (x = 0; x < width; ++x)
                    ((DWORD *)memory)[x] = colour;
                break;
        }
    }
}

HRESULT ddraw_hal_surface_fill(struct ddraw_hal_surface *surface, const RECT *rect, DWORD colour, BOOL wait)
{
    BOOL depth = !!(surface->caps & DDSCAPS_ZBUFFER);
    DD_BLTDATA data;
    void *memory;
    HRESULT hr;

    if (surface->locked)
        return DDERR_SURFACEBUSY;
    if (surface->hal->caps & (depth ? DDCAPS_BLTDEPTHFILL : DDCAPS_BLTCOLORFILL))
    {
        memset(&data, 0, sizeof(data));
        data.rDest.left = data.rOrigDest.left = rect->left;
        data.rDest.top = data.rOrigDest.top = rect->top;
        data.rDest.right = data.rOrigDest.right = rect->right;
        data.rDest.bottom = data.rOrigDest.bottom = rect->bottom;
        data.dwFlags = depth ? DDBLT_DEPTHFILL : DDBLT_COLORFILL;
        data.bltFX.dwSize = sizeof(data.bltFX);
        data.bltFX.dwFillColor = colour;
        ddraw_hal_surface_sync(surface, TRUE);
        hr = hal_blt(surface, NULL, &data, wait);
        if (hr == DD_OK)
            hal_surface_invalidate(surface, rect);
        if (hr != DDERR_UNSUPPORTED)
            return hr;
    }

    if ((hr = ddraw_hal_surface_lock(surface, rect, wait ? DDLOCK_WRITEONLY : DDLOCK_WRITEONLY | DDLOCK_DONOTWAIT,
            &memory)) != DD_OK)
        return hr;
    hal_fill_memory(memory, surface->pitch, rect->right - rect->left, rect->bottom - rect->top,
            surface->format.dwRGBBitCount / 8, colour);
    return ddraw_hal_surface_unlock(surface);
}

static BOOL hal_can_stretch(const struct ddraw_hal *hal, LONG dst_size, LONG src_size, DWORD stretch, DWORD shrink)
{
    if (dst_size == src_size)
        return TRUE;
    return (hal->caps & DDCAPS_BLTSTRETCH) && (hal->fx_caps & (dst_size > src_size ? stretch : shrink));
}

HRESULT ddraw_hal_surface_copy(struct ddraw_hal_surface *dst, const RECT *dst_rect,
        struct ddraw_hal_surface *src, const RECT *src_rect, const DWORD *colour_key, BOOL wait)
{
    LONG dst_width = dst_rect->right - dst_rect->left, dst_height = dst_rect->bottom - dst_rect->top;
    LONG src_width = src_rect->right - src_rect->left, src_height = src_rect->bottom - src_rect->top;
    const struct ddraw_hal *hal = dst->hal;
    DD_BLTDATA data;
    HRESULT hr;

    if (dst->locked || src->locked)
        return DDERR_SURFACEBUSY;
    if (src->hal != hal || !(hal->caps & DDCAPS_BLT) || !ddraw_hal_same_format(&dst->format, &src->format))
        return DDERR_UNSUPPORTED;
    if (colour_key && (!(hal->caps & DDCAPS_COLORKEY) || !(hal->colour_key_caps & DDCKEYCAPS_SRCBLT)))
        return DDERR_UNSUPPORTED;
    if (!hal_can_stretch(hal, dst_width, src_width, DDFXCAPS_BLTSTRETCHX, DDFXCAPS_BLTSHRINKX)
            || !hal_can_stretch(hal, dst_height, src_height, DDFXCAPS_BLTSTRETCHY, DDFXCAPS_BLTSHRINKY))
        return DDERR_UNSUPPORTED;
    if (dst == src && (dst_width != src_width || dst_height != src_height) && hal_rects_touch(dst_rect, src_rect))
        return DDERR_UNSUPPORTED;

    memset(&data, 0, sizeof(data));
    data.rDest.left = data.rOrigDest.left = dst_rect->left;
    data.rDest.top = data.rOrigDest.top = dst_rect->top;
    data.rDest.right = data.rOrigDest.right = dst_rect->right;
    data.rDest.bottom = data.rOrigDest.bottom = dst_rect->bottom;
    data.rSrc.left = data.rOrigSrc.left = src_rect->left;
    data.rSrc.top = data.rOrigSrc.top = src_rect->top;
    data.rSrc.right = data.rOrigSrc.right = src_rect->right;
    data.rSrc.bottom = data.rOrigSrc.bottom = src_rect->bottom;
    data.dwFlags = DDBLT_ROP;
    data.bltFX.dwSize = sizeof(data.bltFX);
    data.bltFX.dwROP = SRCCOPY;
    if (colour_key)
    {
        data.dwFlags |= DDBLT_KEYSRCOVERRIDE;
        data.bltFX.ddckSrcColorkey.dwColorSpaceLowValue = *colour_key;
        data.bltFX.ddckSrcColorkey.dwColorSpaceHighValue = *colour_key;
    }
    ddraw_hal_surface_sync(src, FALSE);
    ddraw_hal_surface_sync(dst, TRUE);
    hr = hal_blt(dst, src, &data, wait);
    if (hr == DD_OK)
        hal_surface_invalidate(dst, dst_rect);
    return hr;
}

HRESULT ddraw_hal_surface_flip(struct ddraw_hal_surface *current, struct ddraw_hal_surface *target,
        DWORD flags, BOOL wait)
{
    struct ddraw_hal *hal = current->hal;
    HRESULT hr;

    if (current->locked || target->locked)
        return DDERR_SURFACEBUSY;
    if (target->hal != hal || target->chain != current->chain)
        return DDERR_UNSUPPORTED;
    if (current->chain)
    {
        ddraw_hal_surface_sync(current, FALSE);
        ddraw_hal_surface_sync(target, FALSE);
        hr = wined3d_xddm_chain_flip(target->chain, target->index,
                (flags & HAL_FLIP_FLAGS) | (wait ? 0 : DDFLIP_DONOTWAIT));
    }
    else
    {
        hr = hal_flip(hal, current->handle, target->handle, flags, wait);
    }
    if (hr == DD_OK)
        hal->visible = target->handle;
    return hr;
}

HRESULT ddraw_hal_surface_get_dc(struct ddraw_hal_surface *surface, HDC *dc)
{
    D3DKMT_CREATEDCFROMMEMORY desc;
    NTSTATUS status;
    HRESULT hr;

    *dc = NULL;
    if (surface->dc)
        return DDERR_DCALREADYCREATED;
    if (surface->caps & DDSCAPS_ZBUFFER)
        return DDERR_CANTCREATEDC;
    memset(&desc, 0, sizeof(desc));
    if (surface->format.dwRGBBitCount == 32)
        desc.Format = D3DDDIFMT_X8R8G8B8;
    else if (surface->format.dwRGBBitCount == 24)
        desc.Format = D3DDDIFMT_R8G8B8;
    else if (hal_is_indexed(&surface->format))
        desc.Format = D3DDDIFMT_P8;
    else
        desc.Format = surface->format.dwGBitMask == 0x7e0 ? D3DDDIFMT_R5G6B5 : D3DDDIFMT_X1R5G5B5;
    if ((hr = ddraw_hal_surface_lock(surface, NULL, 0, &desc.pMemory)) != DD_OK)
        return hr;
    desc.Width = surface->width;
    desc.Height = surface->height;
    desc.Pitch = surface->pitch;
    desc.hDeviceDc = CreateCompatibleDC(NULL);
    status = D3DKMTCreateDCFromMemory(&desc);
    DeleteDC(desc.hDeviceDc);
    if (status)
    {
        ddraw_hal_surface_unlock(surface);
        return DDERR_CANTCREATEDC;
    }
    surface->dc = desc.hDc;
    surface->bitmap = desc.hBitmap;
    *dc = desc.hDc;
    return DD_OK;
}

HRESULT ddraw_hal_surface_release_dc(struct ddraw_hal_surface *surface)
{
    D3DKMT_DESTROYDCFROMMEMORY desc;

    if (!surface->dc)
        return DDERR_NODC;
    assert(surface->locked);
    GdiFlush();
    desc.hDc = surface->dc;
    desc.hBitmap = surface->bitmap;
    D3DKMTDestroyDCFromMemory(&desc);
    surface->dc = NULL;
    surface->bitmap = NULL;
    return ddraw_hal_surface_unlock(surface);
}

BOOL ddraw_hal_surface_is_cached(const struct ddraw_hal_surface *surface, const RECT *rect)
{
    return surface->cached.left < surface->cached.right && hal_rect_contains(&surface->cached, rect);
}

HRESULT ddraw_hal_surface_read(struct ddraw_hal_surface *surface, const RECT *rect, void *system, LONG system_pitch)
{
    size_t row_size = (size_t)(rect->right - rect->left) * surface->format.dwRGBBitCount / 8;
    BYTE *dst = system;
    const BYTE *src;
    void *memory;
    HRESULT hr;
    LONG y;

    if ((hr = hal_lock(surface, rect, DDLOCK_READONLY, &memory)) != DD_OK)
        return hr;
    src = memory;
    for (y = rect->top; y < rect->bottom; ++y, dst += system_pitch, src += surface->pitch)
        memcpy(dst, src, row_size);
    hal_surface_set_cached(surface, rect);
    return ddraw_hal_surface_unlock(surface);
}

static DWORD hal_read_pixel(const BYTE *pixel, unsigned int pixel_size)
{
    if (pixel_size == 1)
        return *pixel;
    if (pixel_size == 2)
        return *(const WORD *)pixel;
    if (pixel_size == 3)
        return pixel[0] | pixel[1] << 8 | pixel[2] << 16;
    return *(const DWORD *)pixel;
}

HRESULT ddraw_hal_surface_write(struct ddraw_hal_surface *surface, const RECT *rect,
        const void *system, LONG system_pitch, const DWORD *colour_key, BOOL mirrored)
{
    unsigned int pixel_size = surface->format.dwRGBBitCount / 8;
    LONG width = rect->right - rect->left, x, start, y;
    const BYTE *src = system;
    DWORD mask, key = 0;
    void *memory;
    BYTE *dst;
    HRESULT hr;

    assert(!colour_key || !mirrored);
    if (hal_is_indexed(&surface->format))
        mask = 0xff;
    else
        mask = surface->format.dwRBitMask | surface->format.dwGBitMask | surface->format.dwBBitMask;
    if (colour_key)
        key = *colour_key & mask;
    if ((hr = hal_lock(surface, rect, DDLOCK_WRITEONLY, &memory)) != DD_OK)
        return hr;
    dst = memory;
    for (y = rect->top; y < rect->bottom; ++y, dst += surface->pitch, src += system_pitch)
    {
        if (!colour_key)
        {
            memcpy(dst, src, (size_t)width * pixel_size);
            continue;
        }
        for (x = 0; x < width; ++x)
        {
            start = x;
            while (x < width && (hal_read_pixel(src + x * pixel_size, pixel_size) & mask) != key)
                ++x;
            if (x != start)
                memcpy(dst + start * pixel_size, src + start * pixel_size, (size_t)(x - start) * pixel_size);
        }
    }
    if (mirrored)
        hal_surface_set_cached(surface, rect);
    else
        hal_surface_invalidate(surface, rect);
    return ddraw_hal_surface_unlock(surface);
}
