/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Renderer wined3d picks for WDDM displays and for XP-style display drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/directx.c"
#include <hostcheck.h>

static char Calls[16];
static BOOL HasOwner, DriverRenders, OpenGlRenders;
static struct wined3d_adapter Adapter;
struct wined3d_settings wined3d_settings;

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }

static struct wined3d_adapter *Tried(const char *Name, BOOL Works)
{
    HOST_CHECK(strlen(Calls) + 1 < sizeof(Calls));
    strcat(Calls, Name);
    Adapter.output_count = 1;
    return Works ? &Adapter : NULL;
}

struct wined3d_adapter *wined3d_adapter_gl_create(unsigned int o, unsigned int f) { return Tried("G", OpenGlRenders); }
struct wined3d_adapter *wined3d_adapter_vk_create(unsigned int o, unsigned int f) { return Tried("V", TRUE); }
struct wined3d_adapter *wined3d_adapter_xddm_create(unsigned int o, unsigned int f) { return Tried("X", DriverRenders); }
BOOL wined3d_get_primary_adapter_luid(LUID *p) { return FALSE; }
BOOL WINAPI AllocateLocallyUniqueId(PLUID p) { Tried("N", FALSE); return FALSE; }
DWORD WINAPI GetLastError(void) { return 0; }
LPWSTR WINAPI lstrcpynW(LPWSTR d, LPCWSTR s, int n) { d[0] = 0; return d; }
NTSTATUS WINAPI D3DKMTOpenAdapterFromGdiDisplayName(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *p) { p->hAdapter = 1; return HasOwner ? 0 : STATUS_UNSUCCESSFUL; }
NTSTATUS WINAPI D3DKMTCloseAdapter(const D3DKMT_CLOSEADAPTER *p) { return 0; }

BOOL WINAPI EnumDisplayDevicesW(LPCWSTR n, DWORD i, PDISPLAY_DEVICEW p, DWORD f)
{
    memset(p->DeviceName, 0, sizeof(p->DeviceName));
    p->StateFlags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE;
    return i == 0;
}

static void Check(const char *What, enum wined3d_renderer Renderer, uint32_t Flags, BOOL Owner, BOOL Driver, BOOL OpenGl, const char *Expected)
{
    struct { struct wined3d Object; struct wined3d_adapter *Adapters[1]; } Object = {0};
    HRESULT hr;

    Calls[0] = 0;
    HasOwner = Owner;
    DriverRenders = Driver;
    OpenGlRenders = OpenGl;
    wined3d_settings.renderer = Renderer;
    hr = wined3d_init(&Object.Object, Flags);
    HOST_CHECK_MSG(!strcmp(Calls, Expected), "%s: tried %s, expected %s", What, Calls, Expected);
    HOST_CHECK_MSG(SUCCEEDED(hr) == (Expected[strlen(Expected) - 1] != 'N'), "%s: hr %#x", What, (unsigned)hr);
}

int main(void)
{
    Check("XP-style driver with 3D", WINED3D_RENDERER_AUTO, 0, FALSE, TRUE, TRUE, "X");
    Check("XP-style driver without 3D", WINED3D_RENDERER_AUTO, 0, FALSE, FALSE, TRUE, "XN");
    Check("XP-style driver, 3D not wanted", WINED3D_RENDERER_AUTO, WINED3D_NO3D, FALSE, TRUE, TRUE, "N");
    Check("XP-style driver, OpenGL configured", WINED3D_RENDERER_OPENGL, 0, FALSE, TRUE, TRUE, "G");
    Check("XP-style driver, Vulkan configured", WINED3D_RENDERER_VULKAN, 0, FALSE, TRUE, TRUE, "V");
    Check("WDDM display", WINED3D_RENDERER_AUTO, 0, TRUE, FALSE, TRUE, "G");
    Check("WDDM display without a renderer", WINED3D_RENDERER_AUTO, 0, TRUE, FALSE, FALSE, "GXN");
    return HOST_CHECK_DONE();
}
