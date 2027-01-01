/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The end of a Direct3D 7 scene reaches a display driver that draws on the visible surface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

typedef int NTSTATUS;
#include "dll/directx/wine/ddraw/device.c"
#include <hostcheck.h>

static int Wined3dDevice, Context, cFlushes;
static HRESULT hrScene;

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
void WINAPI wined3d_mutex_lock(void) { }
void WINAPI wined3d_mutex_unlock(void) { }
HRESULT CDECL wined3d_device_end_scene(struct wined3d_device *p) { HOST_CHECK(p == (struct wined3d_device *)&Wined3dDevice); return hrScene; }
void CDECL wined3d_device_context_flush(struct wined3d_device_context *p) { HOST_CHECK(p == (struct wined3d_device_context *)&Context); cFlushes++; }

int main(void)
{
    struct ddraw_hal Hal = {0};
    struct ddraw Ddraw = {0};
    struct d3d_device Device = {0};

    Device.IDirect3DDevice7_iface.lpVtbl = &d3d_device7_fpu_setup_vtbl;
    Device.ddraw = &Ddraw;
    Device.wined3d_device = (struct wined3d_device *)&Wined3dDevice;
    Device.immediate_context = (struct wined3d_device_context *)&Context;
    HOST_CHECK(IDirect3DDevice7_EndScene(&Device.IDirect3DDevice7_iface) == D3D_OK && !cFlushes);
    Ddraw.hal = &Hal;
    HOST_CHECK(IDirect3DDevice7_EndScene(&Device.IDirect3DDevice7_iface) == D3D_OK && !cFlushes);
    Hal.shared = (struct xddm_device *)&Hal;
    HOST_CHECK(IDirect3DDevice7_EndScene(&Device.IDirect3DDevice7_iface) == D3D_OK && cFlushes == 1);
    hrScene = WINED3DERR_INVALIDCALL;
    HOST_CHECK(IDirect3DDevice7_EndScene(&Device.IDirect3DDevice7_iface) == D3DERR_SCENE_NOT_IN_SCENE && cFlushes == 1);
    return HOST_CHECK_DONE();
}
