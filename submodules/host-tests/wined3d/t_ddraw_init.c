/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ddraw.dll uses the display driver when wined3d does not render on the display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

typedef int NTSTATUS;
#include "dll/directx/wine/ddraw/ddraw.c"
#include <hostcheck.h>

static int Wined3d, Adapter, Output, Device, Context, Hal, Dc;
static BOOL bRenders, bEmulates = TRUE;
static HRESULT hrDevice;
static LONG xDisplay;
static int cHal, cDc, cRefs;

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
struct wined3d * CDECL wined3d_create(uint32_t Flags) { cRefs++; return (struct wined3d *)&Wined3d; }
ULONG CDECL wined3d_decref(struct wined3d *p) { return --cRefs; }
struct wined3d_adapter * CDECL wined3d_get_adapter(const struct wined3d *p, unsigned int i) { return (struct wined3d_adapter *)&Adapter; }
struct wined3d_output * CDECL wined3d_adapter_get_output(const struct wined3d_adapter *p, unsigned int i) { return (struct wined3d_output *)&Output; }
struct wined3d_device_context * CDECL wined3d_device_get_immediate_context(struct wined3d_device *p) { return (struct wined3d_device_context *)&Context; }

HRESULT CDECL wined3d_get_device_caps(const struct wined3d_adapter *p, enum wined3d_device_type Type, struct wined3d_caps *pCaps)
{
    memset(pCaps, 0, sizeof(*pCaps));
    if (Type == WINED3D_DEVICE_TYPE_HAL ? bRenders : bEmulates)
        pCaps->ddraw_caps.caps = WINEDDCAPS_3D;
    return DD_OK;
}

HRESULT CDECL wined3d_device_create(struct wined3d *p, struct wined3d_adapter *a, enum wined3d_device_type Type, HWND Window, unsigned int Flags,
                                    BYTE Alignment, const enum wined3d_feature_level *pLevels, unsigned int cLevels,
                                    struct wined3d_device_parent *pParent, struct wined3d_device **ppDevice)
{
    *ppDevice = (struct wined3d_device *)&Device;
    return hrDevice;
}

HRESULT CDECL wined3d_output_get_desc(const struct wined3d_output *p, struct wined3d_output_desc *pDesc)
{
    memset(pDesc, 0, sizeof(*pDesc));
    pDesc->desktop_rect.left = xDisplay;
    pDesc->desktop_rect.right = xDisplay + 800;
    pDesc->desktop_rect.bottom = 600;
    return DD_OK;
}

HDC WINAPI CreateDCW(LPCWSTR Driver, LPCWSTR Name, LPCWSTR Output, const DEVMODEW *pMode) { cDc++; return (HDC)&Dc; }
BOOL WINAPI DeleteDC(HDC hdc) { HOST_CHECK(hdc == (HDC)&Dc); cDc--; return TRUE; }
struct ddraw_hal *ddraw_hal_create(HDC hdc) { HOST_CHECK(hdc == (HDC)&Dc && cDc == 1); cHal++; return (struct ddraw_hal *)&Hal; }

static void TestInit(const char *What, BOOL bWddm, enum wined3d_device_type Type, LONG x, BOOL bNo3d, BOOL bHal)
{
    struct ddraw Ddraw = {0};

    bRenders = bWddm; xDisplay = x; hrDevice = DD_OK; cHal = cDc = cRefs = 0;
    HOST_CHECK_MSG(ddraw_init(&Ddraw, 0, Type) == DD_OK && cRefs == 1, "%s", What);
    HOST_CHECK_MSG(!!(Ddraw.flags & DDRAW_NO3D) == bNo3d, "%s", What);
    HOST_CHECK_MSG(cHal == bHal && Ddraw.hal == (bHal ? (struct ddraw_hal *)&Hal : NULL) && !cDc, "%s", What);
}

int main(void)
{
    struct ddraw Ddraw = {0};

    TestInit("the display driver is used without a WDDM adapter", FALSE, WINED3D_DEVICE_TYPE_HAL, 0, TRUE, TRUE);
    TestInit("emulation does not use the display driver", FALSE, WINED3D_DEVICE_TYPE_REF, 0, FALSE, FALSE);
    TestInit("a WDDM adapter keeps its route", TRUE, WINED3D_DEVICE_TYPE_HAL, 0, FALSE, FALSE);
    TestInit("a display away from the origin has no HAL", FALSE, WINED3D_DEVICE_TYPE_HAL, 800, TRUE, FALSE);
    bEmulates = FALSE;
    TestInit("emulation without 3D does not use the display driver", FALSE, WINED3D_DEVICE_TYPE_REF, 0, TRUE, FALSE);

    bRenders = FALSE; xDisplay = 0; hrDevice = E_FAIL; cHal = cRefs = 0;
    HOST_CHECK(ddraw_init(&Ddraw, 0, WINED3D_DEVICE_TYPE_HAL) == E_FAIL && !cHal && !cRefs);
    return HOST_CHECK_DONE();
}
