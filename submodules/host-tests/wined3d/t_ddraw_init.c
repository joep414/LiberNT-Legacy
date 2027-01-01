/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ddraw.dll uses the display driver when wined3d does not render on the display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

typedef int NTSTATUS;
#include "dll/directx/wine/ddraw/ddraw.c"
#include <hostcheck.h>

const GUID IID_IDirect3DRGBDevice = { 1 }, IID_IDirect3DHALDevice = { 2 }, IID_IDirect3DTnLHalDevice = { 3 };

static int Wined3d, Adapter, Output, Device, Context, Dc;
static struct ddraw_hal Hal;
static BOOL bRenders, bEmulates = TRUE, bShares, bTransforms;
static HRESULT hrDevice;
static LONG xDisplay;
static int cHal, cDc, cRefs, cEnumerated, cTransforming;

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
    pCaps->DevCaps = bTransforms ? WINED3DDEVCAPS_HWTRANSFORMANDLIGHT : 0;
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
struct ddraw_hal *ddraw_hal_create(HDC hdc, struct wined3d_device *pDevice)
{
    HOST_CHECK(hdc == (HDC)&Dc && cDc == 1 && pDevice == (struct wined3d_device *)&Device);
    cHal++;
    Hal.shared = bShares ? (struct xddm_device *)&Device : NULL;
    return &Hal;
}
void ddraw_hal_decref(struct ddraw_hal *p) { HOST_CHECK(p == &Hal); cHal--; }
void WINAPI wined3d_mutex_lock(void) { }
void WINAPI wined3d_mutex_unlock(void) { }

BOOL ddraw_hal_refresh(struct ddraw_hal *p) { return TRUE; }
BOOL ddraw_hal_available_memory(struct ddraw_hal *p, DWORD caps, DWORD *pTotal, DWORD *pFree) { *pTotal = *pFree = 4096; return TRUE; }
HRESULT CDECL wined3d_output_get_display_mode(const struct wined3d_output *p, struct wined3d_display_mode *pMode, enum wined3d_display_rotation *pRotation)
{
    memset(pMode, 0, sizeof(*pMode));
    return DD_OK;
}
HRESULT CDECL wined3d_check_device_format(const struct wined3d *p, const struct wined3d_adapter *a, enum wined3d_device_type Type,
                                          enum wined3d_format_id Mode, uint32_t Usage, unsigned int Bind, enum wined3d_resource_type ResourceType, enum wined3d_format_id Format)
{
    return WINED3DERR_NOTAVAILABLE;
}
HRESULT CDECL wined3d_device_get_device_caps(const struct wined3d_device *p, struct wined3d_caps *pCaps) { memset(pCaps, 0, sizeof(*pCaps)); return DD_OK; }

static void TestCaps(void)
{
    struct ddraw Ddraw = {0};
    DDCAPS Driver, Emulation;

    Ddraw.IDirectDraw7_iface.lpVtbl = &ddraw7_vtbl;
    Ddraw.hal = &Hal;
    Driver.dwSize = Emulation.dwSize = sizeof(Driver);
    Hal.caps2 = DDCAPS2_NONLOCALVIDMEM;
    HOST_CHECK(IDirectDraw7_GetCaps(&Ddraw.IDirectDraw7_iface, &Driver, &Emulation) == DD_OK);
    HOST_CHECK((Driver.dwCaps2 & DDCAPS2_NONLOCALVIDMEM) && !(Emulation.dwCaps2 & DDCAPS2_NONLOCALVIDMEM));
    Hal.caps2 = 0;
    HOST_CHECK(IDirectDraw7_GetCaps(&Ddraw.IDirectDraw7_iface, &Driver, NULL) == DD_OK && !(Driver.dwCaps2 & DDCAPS2_NONLOCALVIDMEM));
}

static HRESULT CALLBACK CountDevice(char *Description, char *Name, D3DDEVICEDESC7 *pDesc, void *pContext)
{
    cEnumerated++;
    cTransforming += IsEqualGUID(&pDesc->deviceGUID, &IID_IDirect3DTnLHalDevice);
    return DDENUMRET_OK;
}

static void TestInit(const char *What, BOOL bWddm, enum wined3d_device_type Type, LONG x, BOOL bNo3d, BOOL bHal)
{
    struct ddraw Ddraw = {0};

    bRenders = bWddm; xDisplay = x; hrDevice = DD_OK; cHal = cDc = cRefs = 0;
    HOST_CHECK_MSG(ddraw_init(&Ddraw, 0, Type) == DD_OK && cRefs == 1, "%s", What);
    HOST_CHECK_MSG(!!(Ddraw.flags & DDRAW_NO3D) == bNo3d, "%s", What);
    HOST_CHECK_MSG(cHal == bHal && Ddraw.hal == (bHal ? &Hal : NULL) && !cDc, "%s", What);
}

int main(void)
{
    struct ddraw Ddraw = {0};

    TestInit("the display driver is used without a WDDM adapter", FALSE, WINED3D_DEVICE_TYPE_HAL, 0, TRUE, TRUE);
    TestInit("emulation does not use the display driver", FALSE, WINED3D_DEVICE_TYPE_REF, 0, FALSE, FALSE);
    TestInit("a WDDM adapter keeps its route", TRUE, WINED3D_DEVICE_TYPE_HAL, 0, FALSE, FALSE);
    bShares = TRUE;
    TestInit("a display driver that renders shares its surfaces", TRUE, WINED3D_DEVICE_TYPE_HAL, 0, FALSE, TRUE);
    bShares = FALSE;
    TestInit("a display away from the origin has no HAL", FALSE, WINED3D_DEVICE_TYPE_HAL, 800, TRUE, FALSE);
    bEmulates = FALSE;
    TestInit("emulation without 3D does not use the display driver", FALSE, WINED3D_DEVICE_TYPE_REF, 0, TRUE, FALSE);

    bRenders = FALSE; xDisplay = 0; hrDevice = E_FAIL; cHal = cRefs = 0;
    HOST_CHECK(ddraw_init(&Ddraw, 0, WINED3D_DEVICE_TYPE_HAL) == E_FAIL && !cHal && !cRefs);

    HOST_CHECK(d3d7_EnumDevices(&Ddraw.IDirect3D7_iface, CountDevice, NULL) == D3D_OK && cEnumerated == 2 && !cTransforming);
    bTransforms = TRUE; cEnumerated = 0;
    HOST_CHECK(d3d7_EnumDevices(&Ddraw.IDirect3D7_iface, CountDevice, NULL) == D3D_OK && cEnumerated == 3 && cTransforming == 1);
    TestCaps();
    return HOST_CHECK_DONE();
}
