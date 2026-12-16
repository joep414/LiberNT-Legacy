/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ddraw.dll reports the pixel format the display driver scans out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

typedef int NTSTATUS;
#include "dll/directx/wine/ddraw/ddraw.c"
#include <hostcheck.h>

static struct wined3d_display_mode Mode;
static DDPIXELFORMAT Scanned;
static BOOL bHalWorks = TRUE;
static HRESULT hrGet, hrSet;
static enum wined3d_format_id Resized;
static struct ddraw_hal Hal;
static struct ddraw Ddraw;
DWORD force_refresh_rate;

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
void CDECL wined3d_mutex_lock(void) { }
void CDECL wined3d_mutex_unlock(void) { }
BOOL WINAPI SetRect(LPRECT prc, int l, int t, int r, int b) { prc->left = l; prc->top = t; prc->right = r; prc->bottom = b; return TRUE; }
BOOL WINAPI ClipCursor(const RECT *prc) { return TRUE; }

BOOL ddraw_hal_refresh(struct ddraw_hal *pHal)
{
    HOST_CHECK(pHal == &Hal);
    if (bHalWorks)
        pHal->format = Scanned;
    return bHalWorks;
}

HRESULT CDECL wined3d_output_get_display_mode(const struct wined3d_output *pOutput, struct wined3d_display_mode *pMode, enum wined3d_display_rotation *pRotation)
{
    *pMode = Mode;
    return hrGet;
}

HRESULT CDECL wined3d_output_set_display_mode(struct wined3d_output *pOutput, const struct wined3d_display_mode *pMode)
{
    if (SUCCEEDED(hrSet))
        Mode = *pMode;
    return hrSet;
}

HRESULT CDECL wined3d_swapchain_resize_buffers(struct wined3d_swapchain *pSwapchain, unsigned int cBuffers, unsigned int cx, unsigned int cy,
                                               enum wined3d_format_id Format, enum wined3d_multisample_type Type, unsigned int Quality, unsigned int Flags)
{
    Resized = Format;
    return WINED3D_OK;
}

static DDPIXELFORMAT Format(enum wined3d_format_id Id)
{
    DDPIXELFORMAT f = { sizeof(f) };

    ddrawformat_from_wined3dformat(&f, Id);
    return f;
}

static void TestReported(const char *What, enum wined3d_format_id Known, enum wined3d_format_id Shown, enum wined3d_format_id Want)
{
    DDPIXELFORMAT f = Format(Want);
    DDSURFACEDESC2 Desc = { sizeof(Desc) };

    Mode = (struct wined3d_display_mode){ 800, 600, 60, Known };
    Scanned = Format(Shown);
    HOST_CHECK_MSG(ddraw7_GetDisplayMode(&Ddraw.IDirectDraw7_iface, &Desc) == DD_OK, "%s", What);
    HOST_CHECK_MSG(!memcmp(&Desc.ddpfPixelFormat, &f, sizeof(f)), "%s: %u bpp", What, (unsigned int)Desc.ddpfPixelFormat.dwRGBBitCount);
    HOST_CHECK_MSG(Desc.lPitch == (LONG)(800 * f.dwRGBBitCount / 8), "%s: pitch %d", What, (int)Desc.lPitch);
    HOST_CHECK(Desc.dwWidth == 800 && Desc.dwHeight == 600 && Desc.dwRefreshRate == 60);
}

int main(void)
{
    struct ddraw_surface Primary = { .surface_desc.ddpfPixelFormat.dwSize = sizeof(DDPIXELFORMAT) };
    DDSURFACEDESC2 Desc = { sizeof(Desc) };

    Ddraw.hal = &Hal;
    TestReported("24 bpp", WINED3DFMT_B8G8R8X8_UNORM, WINED3DFMT_B8G8R8_UNORM, WINED3DFMT_B8G8R8_UNORM);
    TestReported("16 bpp with 5-5-5 colours", WINED3DFMT_B5G6R5_UNORM, WINED3DFMT_B5G5R5X1_UNORM, WINED3DFMT_B5G5R5X1_UNORM);
    TestReported("16 bpp", WINED3DFMT_B5G6R5_UNORM, WINED3DFMT_B5G6R5_UNORM, WINED3DFMT_B5G6R5_UNORM);
    TestReported("32 bpp", WINED3DFMT_B8G8R8X8_UNORM, WINED3DFMT_B8G8R8X8_UNORM, WINED3DFMT_B8G8R8X8_UNORM);
    TestReported("8 bpp", WINED3DFMT_P8_UINT, WINED3DFMT_P8_UINT, WINED3DFMT_P8_UINT);

    TestReported("8 bpp that is not palette-indexed", WINED3DFMT_P8_UINT, WINED3DFMT_B2G3R3_UNORM, WINED3DFMT_P8_UINT);
    TestReported("16 bpp with alpha", WINED3DFMT_B5G6R5_UNORM, WINED3DFMT_B5G5R5A1_UNORM, WINED3DFMT_B5G6R5_UNORM);

    Mode.format_id = WINED3DFMT_B5G6R5_UNORM;
    Scanned = Format(WINED3DFMT_B5G6R5_UNORM);
    Scanned.dwRBitMask = 0x123;
    HOST_CHECK(ddraw7_GetDisplayMode(&Ddraw.IDirectDraw7_iface, &Desc) == DD_OK && Desc.ddpfPixelFormat.dwGBitMask == 0x7e0);

    hrGet = WINED3DERR_NOTAVAILABLE;
    HOST_CHECK(ddraw7_GetDisplayMode(&Ddraw.IDirectDraw7_iface, &Desc) == WINED3DERR_NOTAVAILABLE);
    hrGet = WINED3D_OK;

    bHalWorks = FALSE;
    Hal.format = Format(WINED3DFMT_B8G8R8_UNORM);
    TestReported("a stale driver format", WINED3DFMT_B8G8R8X8_UNORM, WINED3DFMT_B8G8R8_UNORM, WINED3DFMT_B8G8R8X8_UNORM);
    bHalWorks = TRUE;
    Ddraw.hal = NULL;
    TestReported("no driver", WINED3DFMT_B8G8R8X8_UNORM, WINED3DFMT_B8G8R8_UNORM, WINED3DFMT_B8G8R8X8_UNORM);

    Ddraw.hal = &Hal;
    Ddraw.primary = &Primary;
    Scanned = Format(WINED3DFMT_B5G5R5X1_UNORM);
    HOST_CHECK(ddraw7_SetDisplayMode(&Ddraw.IDirectDraw7_iface, 640, 480, 16, 0, 0) == DD_OK && Mode.format_id == WINED3DFMT_B5G6R5_UNORM);
    HOST_CHECK(Resized == WINED3DFMT_B5G5R5X1_UNORM && Primary.surface_desc.ddpfPixelFormat.dwGBitMask == 0x3e0);
    HOST_CHECK(Ddraw.device_state == DDRAW_DEVICE_STATE_NOT_RESTORED);
    Scanned = Format(WINED3DFMT_B8G8R8X8_UNORM);
    HOST_CHECK(ddraw7_SetDisplayMode(&Ddraw.IDirectDraw7_iface, 640, 480, 32, 0, 0) == DD_OK && Resized == WINED3DFMT_B8G8R8X8_UNORM);
    HOST_CHECK(Primary.surface_desc.ddpfPixelFormat.dwRGBBitCount == 32);
    Resized = WINED3DFMT_UNKNOWN;
    hrSet = WINED3DERR_NOTAVAILABLE;
    HOST_CHECK(FAILED(ddraw7_SetDisplayMode(&Ddraw.IDirectDraw7_iface, 640, 480, 16, 0, 0)) && Resized == WINED3DFMT_UNKNOWN);
    HOST_CHECK(Primary.surface_desc.ddpfPixelFormat.dwRGBBitCount == 32);
    return HOST_CHECK_DONE();
}
