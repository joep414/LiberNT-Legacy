/*
 * Default allocator-presenter for the VMR7
 *
 * Copyright 2023 Zebediah Figura for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <assert.h>
#include "quartz_private.h"
#include "evcode.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(quartz);

struct vmr7_presenter
{
    IVMRImagePresenter IVMRImagePresenter_iface;
    IVMRSurfaceAllocator IVMRSurfaceAllocator_iface;
    IVMRWindowlessControl IVMRWindowlessControl_iface;
    LONG refcount;

    IVMRSurfaceAllocatorNotify *notify;

    IDirectDraw7 *ddraw;
    IDirectDrawSurface7 *frontbuffer;
    IDirectDrawSurface7 *primary;
    HWND window;

    SIZE native_size, aspect_ratio;

    /* Guards everything below, the window and the surfaces: the stream thread presents while the
     * application thread moves, repaints or detaches the video. */
    CRITICAL_SECTION cs;
    IDirectDrawSurface7 *current;
    RECT src, dst;
    DWORD aspect_mode;
    COLORREF border_color, color_key;
};

static struct vmr7_presenter *impl_from_IVMRImagePresenter(IVMRImagePresenter *iface)
{
    return CONTAINING_RECORD(iface, struct vmr7_presenter, IVMRImagePresenter_iface);
}

static HRESULT WINAPI image_presenter_QueryInterface(IVMRImagePresenter *iface, REFIID iid, void **out)
{
    struct vmr7_presenter *presenter = impl_from_IVMRImagePresenter(iface);

    TRACE("presenter %p, iid %s, out %p.\n", presenter, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IVMRImagePresenter))
        *out = iface;
    else if (IsEqualGUID(iid, &IID_IVMRSurfaceAllocator))
        *out = &presenter->IVMRSurfaceAllocator_iface;
    else if (IsEqualGUID(iid, &IID_IVMRWindowlessControl))
        *out = &presenter->IVMRWindowlessControl_iface;
    else
    {
        *out = NULL;
        WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI image_presenter_AddRef(IVMRImagePresenter *iface)
{
    struct vmr7_presenter *presenter = impl_from_IVMRImagePresenter(iface);
    ULONG refcount = InterlockedIncrement(&presenter->refcount);

    TRACE("%p increasing refcount to %lu.\n", presenter, refcount);
    return refcount;
}

static ULONG WINAPI image_presenter_Release(IVMRImagePresenter *iface)
{
    struct vmr7_presenter *presenter = impl_from_IVMRImagePresenter(iface);
    ULONG refcount = InterlockedDecrement(&presenter->refcount);

    TRACE("%p decreasing refcount to %lu.\n", presenter, refcount);
    if (!refcount)
    {
        if (presenter->frontbuffer)
            IDirectDrawSurface7_Release(presenter->frontbuffer);
        if (presenter->primary)
            IDirectDrawSurface7_Release(presenter->primary);
        IDirectDraw7_Release(presenter->ddraw);
        presenter->cs.DebugInfo->Spare[0] = 0;
        DeleteCriticalSection(&presenter->cs);
        free(presenter);
    }
    return refcount;
}

static HRESULT WINAPI image_presenter_StartPresenting(IVMRImagePresenter *iface, DWORD_PTR cookie)
{
    TRACE("iface %p, cookie %#Ix.\n", iface, cookie);
    return S_OK;
}

static HRESULT WINAPI image_presenter_StopPresenting(IVMRImagePresenter *iface, DWORD_PTR cookie)
{
    TRACE("iface %p, cookie %#Ix.\n", iface, cookie);
    return S_OK;
}

static void fill_border(HDC dc, HBRUSH brush, LONG left, LONG top, LONG right, LONG bottom)
{
    RECT rect = {left, top, right, bottom};

    if (left < right && top < bottom)
        FillRect(dc, &rect, brush);
}

/* Shows the current surface at the video position. The caller holds the lock. */
static HRESULT vmr7_presenter_draw(struct vmr7_presenter *presenter)
{
    RECT src = presenter->src, dst = presenter->dst, video = dst;
    LONG width = dst.right - dst.left, height = dst.bottom - dst.top;
    const SIZE *aspect = &presenter->aspect_ratio;
    HRESULT hr;

    if (!presenter->current || !presenter->primary || !IsWindow(presenter->window)
            || IsRectEmpty(&src) || IsRectEmpty(&dst))
        return S_OK;

    if (presenter->aspect_mode == VMR_ARMODE_LETTER_BOX && aspect->cx > 0 && aspect->cy > 0)
    {
        LONG fit_width = MulDiv(height, aspect->cx, aspect->cy);
        LONG fit_height = MulDiv(width, aspect->cy, aspect->cx);
        HBRUSH brush;
        HDC dc;

        if (fit_width < width)
        {
            video.left += (width - fit_width) / 2;
            video.right = video.left + fit_width;
        }
        else if (fit_height < height)
        {
            video.top += (height - fit_height) / 2;
            video.bottom = video.top + fit_height;
        }

        if (!EqualRect(&video, &dst) && (dc = GetDC(presenter->window)))
        {
            if ((brush = CreateSolidBrush(presenter->border_color)))
            {
                fill_border(dc, brush, dst.left, dst.top, dst.right, video.top);
                fill_border(dc, brush, dst.left, video.bottom, dst.right, dst.bottom);
                fill_border(dc, brush, dst.left, video.top, video.left, video.bottom);
                fill_border(dc, brush, video.right, video.top, dst.right, video.bottom);
                DeleteObject(brush);
            }
            ReleaseDC(presenter->window, dc);
        }
        if (IsRectEmpty(&video))
            return S_OK;
    }

    /* The source position is in units of the native video size. */
    if (presenter->native_size.cx > 0 && presenter->native_size.cy > 0)
    {
        DDSURFACEDESC2 desc = {.dwSize = sizeof(desc)};

        if (SUCCEEDED(IDirectDrawSurface7_GetSurfaceDesc(presenter->current, &desc)))
        {
            src.left = MulDiv(src.left, desc.dwWidth, presenter->native_size.cx);
            src.right = MulDiv(src.right, desc.dwWidth, presenter->native_size.cx);
            src.top = MulDiv(src.top, desc.dwHeight, presenter->native_size.cy);
            src.bottom = MulDiv(src.bottom, desc.dwHeight, presenter->native_size.cy);
        }
    }

    MapWindowPoints(presenter->window, NULL, (POINT *)&video, 2);

    hr = IDirectDrawSurface7_Blt(presenter->primary, &video, presenter->current, &src, DDBLT_WAIT, NULL);
    if (hr == DDERR_SURFACELOST && SUCCEEDED(IDirectDraw7_RestoreAllSurfaces(presenter->ddraw)))
        hr = IDirectDrawSurface7_Blt(presenter->primary, &video, presenter->current, &src, DDBLT_WAIT, NULL);
    if (FAILED(hr))
        WARN("Failed to blit, hr %#lx.\n", hr);
    return hr;
}

static HRESULT WINAPI image_presenter_PresentImage(IVMRImagePresenter *iface,
        DWORD_PTR cookie, VMRPRESENTATIONINFO *info)
{
    struct vmr7_presenter *presenter = impl_from_IVMRImagePresenter(iface);
    IVMRSurfaceAllocatorNotify *notify;
    HRESULT hr;

    TRACE("iface %p, cookie %#Ix, info %p.\n", iface, cookie, info);

    TRACE("flags %#lx, surface %p, start %s, end %s, aspect ratio %ldx%ld,\n",
            info->dwFlags, info->lpSurf, debugstr_time(info->rtStart),
            debugstr_time(info->rtEnd), info->szAspectRatio.cx, info->szAspectRatio.cy);
    TRACE("src %s, dst %s, type-specific flags %#lx, interlace flags %#lx.\n",
            wine_dbgstr_rect(&info->rcSrc), wine_dbgstr_rect(&info->rcDst),
            info->dwTypeSpecificFlags, info->dwInterlaceFlags);

    if (info->dwFlags & VMRSample_SrcDstRectsValid)
        FIXME("Ignoring src/dst rects.\n");

    EnterCriticalSection(&presenter->cs);
    /* The surfaces are gone once the allocator has freed them. */
    if (presenter->frontbuffer)
        presenter->current = info->lpSurf;
    hr = vmr7_presenter_draw(presenter);
    if ((notify = presenter->notify))
        IVMRSurfaceAllocatorNotify_AddRef(notify);
    LeaveCriticalSection(&presenter->cs);

    if (notify)
    {
        IVMRSurfaceAllocatorNotify_NotifyEvent(notify, EC_VMR_SURFACE_FLIPPED, hr, 0);
        IVMRSurfaceAllocatorNotify_Release(notify);
    }

    return S_OK;
}

static const IVMRImagePresenterVtbl image_presenter_vtbl =
{
    image_presenter_QueryInterface,
    image_presenter_AddRef,
    image_presenter_Release,
    image_presenter_StartPresenting,
    image_presenter_StopPresenting,
    image_presenter_PresentImage,
};

static struct vmr7_presenter *impl_from_IVMRSurfaceAllocator(IVMRSurfaceAllocator *iface)
{
    return CONTAINING_RECORD(iface, struct vmr7_presenter, IVMRSurfaceAllocator_iface);
}

static HRESULT WINAPI surface_allocator_QueryInterface(IVMRSurfaceAllocator *iface, REFIID iid, void **out)
{
    struct vmr7_presenter *presenter = impl_from_IVMRSurfaceAllocator(iface);

    return IVMRImagePresenter_QueryInterface(&presenter->IVMRImagePresenter_iface, iid, out);
}

static ULONG WINAPI surface_allocator_AddRef(IVMRSurfaceAllocator *iface)
{
    struct vmr7_presenter *presenter = impl_from_IVMRSurfaceAllocator(iface);

    return IVMRImagePresenter_AddRef(&presenter->IVMRImagePresenter_iface);
}

static ULONG WINAPI surface_allocator_Release(IVMRSurfaceAllocator *iface)
{
    struct vmr7_presenter *presenter = impl_from_IVMRSurfaceAllocator(iface);

    return IVMRImagePresenter_Release(&presenter->IVMRImagePresenter_iface);
}

static HRESULT vmr7_presenter_attach_surface(IDirectDrawSurface7 *surface, IDirectDrawSurface7 *attachment)
{
    IDirectDrawSurface4 *surface4, *attachment4;
    HRESULT hr;

    if (FAILED(hr = IDirectDrawSurface7_QueryInterface(surface, &IID_IDirectDrawSurface4, (void **)&surface4)))
        return hr;
    if (FAILED(hr = IDirectDrawSurface7_QueryInterface(attachment, &IID_IDirectDrawSurface4, (void **)&attachment4)))
    {
        IDirectDrawSurface4_Release(surface4);
        return hr;
    }
    hr = IDirectDrawSurface4_AddAttachedSurface(surface4, attachment4);
    IDirectDrawSurface4_Release(attachment4);
    IDirectDrawSurface4_Release(surface4);
    return hr;
}

static HRESULT vmr7_presenter_create_flip_chain(struct vmr7_presenter *presenter,
        DDSURFACEDESC2 *surface_desc, DWORD count)
{
    IDirectDrawSurface7 *last, *next;
    HRESULT hr;
    DWORD i;

    assert(count);

    if (FAILED(hr = IDirectDraw7_CreateSurface(presenter->ddraw, surface_desc, &presenter->frontbuffer, NULL)))
        return hr;

    last = presenter->frontbuffer;
    for (i = 1; i < count; ++i)
    {
        if (FAILED(hr = IDirectDraw7_CreateSurface(presenter->ddraw, surface_desc, &next, NULL)))
            break;
        hr = vmr7_presenter_attach_surface(last, next);
        IDirectDrawSurface7_Release(next);
        if (FAILED(hr))
            break;
        last = next;
    }

    if (FAILED(hr))
    {
        IDirectDrawSurface7_Release(presenter->frontbuffer);
        presenter->frontbuffer = NULL;
    }
    return hr;
}

static HRESULT WINAPI surface_allocator_AllocateSurface(IVMRSurfaceAllocator *iface,
        DWORD_PTR id, VMRALLOCATIONINFO *info, DWORD *count, IDirectDrawSurface7 **surface)
{
    struct vmr7_presenter *presenter = impl_from_IVMRSurfaceAllocator(iface);
    DDSURFACEDESC2 surface_desc = {.dwSize = sizeof(surface_desc)};
    IVMRSurfaceAllocatorNotify *notify;
    HRESULT hr;

    TRACE("presenter %p, id %#Ix, info %p, count %p, surface %p.\n", presenter, id, info, count, surface);

    if (info->lpHdr->biSize != sizeof(*info->lpHdr))
    {
        WARN("Invalid BITMAPINFOHEADER size %lu.\n", info->lpHdr->biSize);
        return DDERR_INVALIDPIXELFORMAT;
    }

    surface_desc.dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT | DDSD_CAPS;
    surface_desc.dwWidth = info->lpHdr->biWidth;
    surface_desc.dwHeight = info->lpHdr->biHeight;
    surface_desc.ddpfPixelFormat.dwSize = sizeof(surface_desc.ddpfPixelFormat);
    surface_desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN;
    if (info->dwFlags & AMAP_DXVA_TARGET)
    {
        surface_desc.dwFlags |= DDSD_BACKBUFFERCOUNT;
        surface_desc.ddsCaps.dwCaps |= DDSCAPS_FLIP | DDSCAPS_COMPLEX;
        surface_desc.dwBackBufferCount = *count;
    }
    /* TODO: AMAP_FORCE_SYSMEM and the AMAP_ALLOW_SYSMEM fallback to system memory. */

    if (info->lpHdr->biCompression == BI_RGB || info->lpHdr->biCompression == BI_BITFIELDS)
    {
        DDSURFACEDESC2 primary_desc;
        DWORD *mask;

        primary_desc.dwSize = sizeof(primary_desc);
        if (FAILED(hr = IDirectDrawSurface7_GetSurfaceDesc(presenter->primary, &primary_desc)))
            return hr;
        if (info->lpHdr->biBitCount != primary_desc.ddpfPixelFormat.dwRGBBitCount)
            return E_FAIL;

        if (info->lpHdr->biCompression == BI_RGB)
        {
            if (info->lpHdr->biBitCount != 32)
            {
                FIXME("Unhandled bit depth %u.\n", info->lpHdr->biBitCount);
                return E_NOTIMPL;
            }

            surface_desc.ddpfPixelFormat.dwFlags = DDPF_RGB;
            surface_desc.ddpfPixelFormat.dwRGBBitCount = 32;
            surface_desc.ddpfPixelFormat.dwRBitMask = 0x00ff0000;
            surface_desc.ddpfPixelFormat.dwGBitMask = 0x0000ff00;
            surface_desc.ddpfPixelFormat.dwBBitMask = 0x000000ff;
        }
        else
        {
            mask = (DWORD *)((BITMAPINFO *)info->lpHdr)->bmiColors;
            surface_desc.ddpfPixelFormat.dwFlags = DDPF_RGB;
            surface_desc.ddpfPixelFormat.dwRGBBitCount = info->lpHdr->biBitCount;
            surface_desc.ddpfPixelFormat.dwRBitMask = mask[0];
            surface_desc.ddpfPixelFormat.dwGBitMask = mask[1];
            surface_desc.ddpfPixelFormat.dwBBitMask = mask[2];
        }
    }
    else
    {
        surface_desc.ddpfPixelFormat.dwFlags = DDPF_FOURCC;
        surface_desc.ddpfPixelFormat.dwFourCC = info->lpHdr->biCompression;
    }

    EnterCriticalSection(&presenter->cs);

    if (info->dwFlags & AMAP_DXVA_TARGET)
        hr = IDirectDraw7_CreateSurface(presenter->ddraw, &surface_desc, &presenter->frontbuffer, NULL);
    else
        hr = vmr7_presenter_create_flip_chain(presenter, &surface_desc, *count + 1);
    if (FAILED(hr))
    {
        LeaveCriticalSection(&presenter->cs);
        WARN("Failed to create surface, hr %#lx.\n", hr);
        return hr;
    }
    *surface = presenter->frontbuffer;
    ++*count;

    presenter->native_size = info->szNativeSize;
    presenter->aspect_ratio = info->szAspectRatio;
    SetRect(&presenter->src, 0, 0, info->szNativeSize.cx, info->szNativeSize.cy);
    if ((notify = presenter->notify))
        IVMRSurfaceAllocatorNotify_AddRef(notify);

    LeaveCriticalSection(&presenter->cs);

    if (notify)
    {
        IVMRSurfaceAllocatorNotify_NotifyEvent(notify, EC_VMR_RENDERDEVICE_SET, VMR_RENDER_DEVICE_VIDMEM, 0);
        IVMRSurfaceAllocatorNotify_Release(notify);
    }

    return S_OK;
}

static HRESULT WINAPI surface_allocator_FreeSurface(IVMRSurfaceAllocator *iface, DWORD_PTR id)
{
    struct vmr7_presenter *presenter = impl_from_IVMRSurfaceAllocator(iface);

    TRACE("presenter %p, id %#Ix.\n", presenter, id);

    EnterCriticalSection(&presenter->cs);
    presenter->current = NULL;
    if (presenter->frontbuffer)
    {
        IDirectDrawSurface7_Release(presenter->frontbuffer);
        presenter->frontbuffer = NULL;
    }
    LeaveCriticalSection(&presenter->cs);

    return S_OK;
}

static HRESULT WINAPI surface_allocator_PrepareSurface(IVMRSurfaceAllocator *iface,
        DWORD_PTR id, IDirectDrawSurface7 *surface, DWORD flags)
{
    TRACE("iface %p, id %#Ix, surface %p, flags %#lx.\n", iface, id, surface, flags);
    return S_OK;
}

static HRESULT WINAPI surface_allocator_AdviseNotify(IVMRSurfaceAllocator *iface,
        IVMRSurfaceAllocatorNotify *notify)
{
    struct vmr7_presenter *presenter = impl_from_IVMRSurfaceAllocator(iface);
    RECT rect = {0, 0, 0, 0};

    TRACE("presenter %p, notify %p.\n", presenter, notify);

    /* No reference is taken: the filter owns the presenter. A NULL notify detaches it. */
    EnterCriticalSection(&presenter->cs);
    presenter->notify = notify;
    LeaveCriticalSection(&presenter->cs);

    if (!notify)
        return S_OK;

    IVMRSurfaceAllocatorNotify_SetDDrawDevice(notify, presenter->ddraw,
            MonitorFromRect(&rect, MONITOR_DEFAULTTOPRIMARY));
    return S_OK;
}

static const IVMRSurfaceAllocatorVtbl surface_allocator_vtbl =
{
    surface_allocator_QueryInterface,
    surface_allocator_AddRef,
    surface_allocator_Release,
    surface_allocator_AllocateSurface,
    surface_allocator_FreeSurface,
    surface_allocator_PrepareSurface,
    surface_allocator_AdviseNotify,
};

static struct vmr7_presenter *impl_from_IVMRWindowlessControl(IVMRWindowlessControl *iface)
{
    return CONTAINING_RECORD(iface, struct vmr7_presenter, IVMRWindowlessControl_iface);
}

static HRESULT WINAPI windowless_control_QueryInterface(IVMRWindowlessControl *iface, REFIID iid, void **out)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    return IVMRImagePresenter_QueryInterface(&presenter->IVMRImagePresenter_iface, iid, out);
}

static ULONG WINAPI windowless_control_AddRef(IVMRWindowlessControl *iface)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    return IVMRImagePresenter_AddRef(&presenter->IVMRImagePresenter_iface);
}

static ULONG WINAPI windowless_control_Release(IVMRWindowlessControl *iface)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    return IVMRImagePresenter_Release(&presenter->IVMRImagePresenter_iface);
}

static HRESULT WINAPI windowless_control_GetNativeVideoSize(IVMRWindowlessControl *iface,
        LONG *width, LONG *height, LONG *aspect_width, LONG *aspect_height)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    TRACE("iface %p, width %p, height %p, aspect_width %p, aspect_height %p.\n",
            iface, width, height, aspect_width, aspect_height);

    if (width)
        *width = presenter->native_size.cx;
    if (height)
        *height = presenter->native_size.cy;
    if (aspect_width)
        *aspect_width = presenter->aspect_ratio.cx;
    if (aspect_height)
        *aspect_height = presenter->aspect_ratio.cy;

    TRACE("Returning size (%ld, %ld), aspect ratio (%ld, %ld).\n",
            presenter->native_size.cx, presenter->native_size.cy,
            presenter->aspect_ratio.cx, presenter->aspect_ratio.cy);
    return S_OK;
}

static HRESULT WINAPI windowless_control_GetMinIdealVideoSize(
        IVMRWindowlessControl *iface, LONG *width, LONG *height)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    TRACE("presenter %p, width %p, height %p.\n", presenter, width, height);

    if (!width || !height)
        return E_POINTER;
    *width = *height = 1;
    return S_OK;
}

static HRESULT WINAPI windowless_control_GetMaxIdealVideoSize(
        IVMRWindowlessControl *iface, LONG *width, LONG *height)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    TRACE("presenter %p, width %p, height %p.\n", presenter, width, height);

    if (!width || !height)
        return E_POINTER;
    /* Windows reports one more than the size of the screen. */
    *width = GetSystemMetrics(SM_CXSCREEN) + 1;
    *height = GetSystemMetrics(SM_CYSCREEN) + 1;
    return S_OK;
}

static HRESULT WINAPI windowless_control_SetVideoPosition(
        IVMRWindowlessControl *iface, const RECT *source, const RECT *dest)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);
    HRESULT hr = S_OK;

    TRACE("presenter %p, source %s, dest %s.\n", presenter, wine_dbgstr_rect(source), wine_dbgstr_rect(dest));

    if (!source && !dest)
        return E_POINTER;

    EnterCriticalSection(&presenter->cs);
    if (source && (source->left < 0 || source->top < 0 || source->right < source->left || source->bottom < source->top
            || source->right > presenter->native_size.cx || source->bottom > presenter->native_size.cy))
        hr = E_INVALIDARG;
    if (dest && (dest->right < dest->left || dest->bottom < dest->top))
        hr = E_INVALIDARG;
    if (SUCCEEDED(hr))
    {
        if (source)
            presenter->src = *source;
        if (dest)
            presenter->dst = *dest;
    }
    LeaveCriticalSection(&presenter->cs);
    return hr;
}

static HRESULT WINAPI windowless_control_GetVideoPosition(
        IVMRWindowlessControl *iface, RECT *source, RECT *dest)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    TRACE("presenter %p, source %p, dest %p.\n", presenter, source, dest);

    if (!source && !dest)
        return E_POINTER;

    EnterCriticalSection(&presenter->cs);
    if (source)
        *source = presenter->src;
    if (dest)
        *dest = presenter->dst;
    LeaveCriticalSection(&presenter->cs);
    return S_OK;
}

static HRESULT WINAPI windowless_control_GetAspectRatioMode(
        IVMRWindowlessControl *iface, DWORD *mode)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    TRACE("presenter %p, mode %p.\n", presenter, mode);

    if (!mode)
        return E_POINTER;
    *mode = presenter->aspect_mode;
    return S_OK;
}

static HRESULT WINAPI windowless_control_SetAspectRatioMode(
        IVMRWindowlessControl *iface, DWORD mode)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    TRACE("presenter %p, mode %#lx.\n", presenter, mode);

    if (mode != VMR_ARMODE_NONE && mode != VMR_ARMODE_LETTER_BOX)
        return E_INVALIDARG;
    presenter->aspect_mode = mode;
    return S_OK;
}

static HRESULT WINAPI windowless_control_SetVideoClippingWindow(
        IVMRWindowlessControl *iface, HWND window)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);
    IDirectDrawClipper *clipper;
    HRESULT hr;

    TRACE("iface %p, window %p.\n", iface, window);

    if (!IsWindow(window))
        return E_INVALIDARG;

    if (FAILED(hr = IDirectDraw7_CreateClipper(presenter->ddraw, 0, &clipper, NULL)))
    {
        ERR("Failed to create clipper, hr %#lx.\n", hr);
        return hr;
    }

    EnterCriticalSection(&presenter->cs);
    if (FAILED(hr = IDirectDrawClipper_SetHWnd(clipper, 0, window)))
        ERR("Failed to set clip window, hr %#lx.\n", hr);
    if (FAILED(hr = IDirectDrawSurface7_SetClipper(presenter->primary, clipper)))
        ERR("Failed to set clipper, hr %#lx.\n", hr);
    IDirectDrawClipper_Release(clipper);

    presenter->window = window;
    LeaveCriticalSection(&presenter->cs);

    return S_OK;
}

static HRESULT WINAPI windowless_control_RepaintVideo(
        IVMRWindowlessControl *iface, HWND window, HDC dc)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);
    HRESULT hr;

    TRACE("presenter %p, window %p, dc %p.\n", presenter, window, dc);

    EnterCriticalSection(&presenter->cs);
    hr = presenter->frontbuffer ? vmr7_presenter_draw(presenter) : VFW_E_BUFFER_NOTSET;
    LeaveCriticalSection(&presenter->cs);
    return hr;
}

static HRESULT WINAPI windowless_control_DisplayModeChanged(IVMRWindowlessControl *iface)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    /* A lost surface is restored when the next image is shown. */
    TRACE("presenter %p.\n", presenter);
    return S_OK;
}

/* Copies the front buffer into a bottom-up 32-bit DIB. The caller holds the lock. */
static HRESULT vmr7_presenter_copy_image(struct vmr7_presenter *presenter, BYTE **image)
{
    IDirectDrawSurface7 *source = presenter->current ? presenter->current : presenter->frontbuffer, *copy;
    DDSURFACEDESC2 desc = {.dwSize = sizeof(desc)}, copy_desc = {.dwSize = sizeof(copy_desc)};
    BITMAPINFOHEADER *header;
    unsigned int stride, y;
    HRESULT hr;

    if (FAILED(hr = IDirectDrawSurface7_GetSurfaceDesc(source, &desc)))
        return hr;

    copy_desc.dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT | DDSD_CAPS;
    copy_desc.dwWidth = desc.dwWidth;
    copy_desc.dwHeight = desc.dwHeight;
    copy_desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN;
    copy_desc.ddpfPixelFormat.dwSize = sizeof(copy_desc.ddpfPixelFormat);
    copy_desc.ddpfPixelFormat.dwFlags = DDPF_RGB;
    copy_desc.ddpfPixelFormat.dwRGBBitCount = 32;
    copy_desc.ddpfPixelFormat.dwRBitMask = 0x00ff0000;
    copy_desc.ddpfPixelFormat.dwGBitMask = 0x0000ff00;
    copy_desc.ddpfPixelFormat.dwBBitMask = 0x000000ff;
    if (FAILED(hr = IDirectDraw7_CreateSurface(presenter->ddraw, &copy_desc, &copy, NULL)))
        return hr;

    if (SUCCEEDED(hr = IDirectDrawSurface7_Blt(copy, NULL, source, NULL, DDBLT_WAIT, NULL))
            && SUCCEEDED(hr = IDirectDrawSurface7_Lock(copy, NULL, &copy_desc, DDLOCK_READONLY | DDLOCK_WAIT, NULL)))
    {
        stride = desc.dwWidth * 4;
        if ((header = CoTaskMemAlloc(sizeof(*header) + stride * desc.dwHeight)))
        {
            memset(header, 0, sizeof(*header));
            header->biSize = sizeof(*header);
            header->biWidth = desc.dwWidth;
            header->biHeight = desc.dwHeight;
            header->biPlanes = 1;
            header->biBitCount = 32;
            header->biCompression = BI_RGB;
            header->biSizeImage = stride * desc.dwHeight;
            for (y = 0; y < desc.dwHeight; ++y)
                memcpy((BYTE *)(header + 1) + (desc.dwHeight - 1 - y) * stride,
                        (BYTE *)copy_desc.lpSurface + y * copy_desc.lPitch, stride);
            *image = (BYTE *)header;
        }
        else
        {
            hr = E_OUTOFMEMORY;
        }
        IDirectDrawSurface7_Unlock(copy, NULL);
    }

    IDirectDrawSurface7_Release(copy);
    return hr;
}

static HRESULT WINAPI windowless_control_GetCurrentImage(IVMRWindowlessControl *iface, BYTE **image)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);
    HRESULT hr;

    TRACE("presenter %p, image %p.\n", presenter, image);

    if (!image)
        return E_POINTER;
    *image = NULL;

    EnterCriticalSection(&presenter->cs);
    hr = presenter->frontbuffer ? vmr7_presenter_copy_image(presenter, image) : E_FAIL;
    LeaveCriticalSection(&presenter->cs);
    return hr;
}

static HRESULT WINAPI windowless_control_SetBorderColor(IVMRWindowlessControl *iface, COLORREF color)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);
    IVMRSurfaceAllocatorNotify *notify;

    TRACE("presenter %p, color %#08lx.\n", presenter, color);

    EnterCriticalSection(&presenter->cs);
    presenter->border_color = color;
    if ((notify = presenter->notify))
        IVMRSurfaceAllocatorNotify_AddRef(notify);
    LeaveCriticalSection(&presenter->cs);

    if (notify)
    {
        IVMRSurfaceAllocatorNotify_SetBorderColor(notify, color);
        IVMRSurfaceAllocatorNotify_Release(notify);
    }
    return S_OK;
}

static HRESULT WINAPI windowless_control_GetBorderColor(IVMRWindowlessControl *iface, COLORREF *color)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    TRACE("presenter %p, color %p.\n", presenter, color);

    if (!color)
        return E_POINTER;
    *color = presenter->border_color;
    return S_OK;
}

static HRESULT WINAPI windowless_control_SetColorKey(IVMRWindowlessControl *iface, COLORREF color)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    TRACE("presenter %p, color %#08lx.\n", presenter, color);

    /* Only an overlay would use this. */
    presenter->color_key = color;
    return S_OK;
}

static HRESULT WINAPI windowless_control_GetColorKey(IVMRWindowlessControl *iface, COLORREF *color)
{
    struct vmr7_presenter *presenter = impl_from_IVMRWindowlessControl(iface);

    TRACE("presenter %p, color %p.\n", presenter, color);

    if (!color)
        return E_POINTER;
    *color = presenter->color_key;
    return S_OK;
}

static const IVMRWindowlessControlVtbl windowless_control_vtbl =
{
    windowless_control_QueryInterface,
    windowless_control_AddRef,
    windowless_control_Release,
    windowless_control_GetNativeVideoSize,
    windowless_control_GetMinIdealVideoSize,
    windowless_control_GetMaxIdealVideoSize,
    windowless_control_SetVideoPosition,
    windowless_control_GetVideoPosition,
    windowless_control_GetAspectRatioMode,
    windowless_control_SetAspectRatioMode,
    windowless_control_SetVideoClippingWindow,
    windowless_control_RepaintVideo,
    windowless_control_DisplayModeChanged,
    windowless_control_GetCurrentImage,
    windowless_control_SetBorderColor,
    windowless_control_GetBorderColor,
    windowless_control_SetColorKey,
    windowless_control_GetColorKey,
};

HRESULT vmr7_presenter_create(IUnknown *outer, IUnknown **out)
{
    struct vmr7_presenter *object;
    HRESULT hr;

    DDSURFACEDESC2 primary_desc =
    {
        .dwSize = sizeof(DDSURFACEDESC2),
        .dwFlags = DDSD_CAPS,
        .ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE,
    };

    TRACE("outer %p, out %p.\n", outer, out);

    if (outer)
        FIXME("Ignoring outer %p.\n", outer);

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;
    object->IVMRImagePresenter_iface.lpVtbl = &image_presenter_vtbl;
    object->IVMRSurfaceAllocator_iface.lpVtbl = &surface_allocator_vtbl;
    object->IVMRWindowlessControl_iface.lpVtbl = &windowless_control_vtbl;
    object->refcount = 1;

    if (FAILED(hr = DirectDrawCreateEx(NULL, (void **)&object->ddraw, &IID_IDirectDraw7, NULL)))
    {
        ERR("Failed to create ddraw object, hr %#lx.\n", hr);
        free(object);
        return hr;
    }

    if (FAILED(hr = IDirectDraw7_SetCooperativeLevel(object->ddraw, NULL, DDSCL_NORMAL)))
        ERR("Failed to set cooperative level, hr %#lx.\n", hr);

    if (FAILED(hr = IDirectDraw7_CreateSurface(object->ddraw, &primary_desc, &object->primary, NULL)))
    {
        ERR("Failed to create primary surface, hr %#lx.\n", hr);
        IDirectDraw7_Release(object->ddraw);
        free(object);
        return hr;
    }

    InitializeCriticalSectionEx(&object->cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
    object->cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": vmr7_presenter.cs");
    object->color_key = RGB(0x10, 0, 0x10);

    TRACE("Created VMR7 default presenter %p.\n", object);
    *out = (IUnknown *)&object->IVMRSurfaceAllocator_iface;
    return S_OK;
}
