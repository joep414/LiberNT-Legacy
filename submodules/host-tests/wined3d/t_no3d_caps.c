/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Capabilities wined3d reports for an adapter it has no 3D for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/directx.c"
#include <hostcheck.h>

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
static void ShaderCaps(const struct wined3d_adapter *p, struct shader_caps *pCaps) { memset(pCaps, 0, sizeof(*pCaps)); }
static void OldShaderCaps(const struct wined3d_adapter *p, struct shader_caps *pCaps)
{
    memset(pCaps, 0, sizeof(*pCaps));
    pCaps->vs_version = 1;
    pCaps->vs_uniform_count = 96;
}
static void VertexCaps(const struct wined3d_adapter *p, struct wined3d_vertex_caps *pCaps) { memset(pCaps, 0, sizeof(*pCaps)); }
static void FragmentCaps(const struct wined3d_adapter *p, struct fragment_caps *pCaps) { memset(pCaps, 0, sizeof(*pCaps)); }

static void TestCaps(const char *What, D3DKMT_HANDLE hAdapter, enum wined3d_device_type Type, BOOL bRenders)
{
    static const struct wined3d_shader_backend_ops Shader = { .shader_get_caps = ShaderCaps };
    static const struct wined3d_vertex_pipe_ops Vertex = { .vp_get_caps = VertexCaps };
    static const struct wined3d_fragment_pipe_ops Fragment = { .get_caps = FragmentCaps };
    static const DWORD dwScreen = WINEDDSCAPS_BACKBUFFER | WINEDDSCAPS_COMPLEX | WINEDDSCAPS_FRONTBUFFER | WINEDDSCAPS_OWNDC;
    static const DWORD dwDevice = WINED3DDEVCAPS_EXECUTEVIDEOMEMORY | WINED3DDEVCAPS_TLVERTEXVIDEOMEMORY | WINED3DDEVCAPS_TEXTUREVIDEOMEMORY |
                                  WINED3DDEVCAPS_HWTRANSFORMANDLIGHT | WINED3DDEVCAPS_PUREDEVICE | WINED3DDEVCAPS_HWRASTERIZATION;
    struct wined3d_adapter Adapter = {0};
    struct wined3d_caps Caps;

    memset(&Caps, 0xff, sizeof(Caps));
    Adapter.kmt_adapter = hAdapter;
    Adapter.adapter_ops = &wined3d_adapter_no3d_ops;
    Adapter.shader_backend = &Shader;
    Adapter.vertex_pipe = &Vertex;
    Adapter.fragment_pipe = &Fragment;
    HOST_CHECK_MSG(wined3d_get_device_caps(&Adapter, Type, &Caps) == WINED3D_OK, "%s", What);
    HOST_CHECK_MSG(!!(Caps.ddraw_caps.caps & WINEDDCAPS_3D) == bRenders, "%s: caps %#x", What, Caps.ddraw_caps.caps);
    HOST_CHECK_MSG(!!(Caps.ddraw_caps.dds_caps & WINEDDSCAPS_3DDEVICE) == bRenders, "%s: surface caps %#x", What, Caps.ddraw_caps.dds_caps);
    HOST_CHECK_MSG((Caps.ddraw_caps.dds_caps & dwScreen) == dwScreen, "%s: surface caps %#x", What, Caps.ddraw_caps.dds_caps);
    HOST_CHECK_MSG(!(Caps.DevCaps & dwDevice), "%s: device caps %#x", What, Caps.DevCaps);
}

static void TestSoftwareVertexCaps(void)
{
    static const struct wined3d_shader_backend_ops Shader = { .shader_get_caps = OldShaderCaps };
    static const struct wined3d_vertex_pipe_ops Vertex = { .vp_get_caps = VertexCaps };
    static const struct wined3d_fragment_pipe_ops Fragment = { .get_caps = FragmentCaps };
    static struct wined3d_device Device;
    struct wined3d_adapter Adapter = {0};
    struct wined3d_caps Caps;

    Adapter.adapter_ops = &wined3d_adapter_no3d_ops;
    Adapter.shader_backend = &Shader;
    Adapter.vertex_pipe = &Vertex;
    Adapter.fragment_pipe = &Fragment;
    Adapter.d3d_info.limits.vs_version = 3;
    Adapter.d3d_info.limits.vs_uniform_count = 256;
    Device.adapter = &Adapter;
    Device.create_parms.device_type = WINED3D_DEVICE_TYPE_HAL;
    HOST_CHECK(wined3d_get_device_caps(&Adapter, WINED3D_DEVICE_TYPE_HAL, &Caps) == WINED3D_OK);
    HOST_CHECK(Caps.VertexShaderVersion == 1 && Caps.MaxVertexShaderConst == 96 && !Caps.VS20Caps.temp_count);
    HOST_CHECK(wined3d_device_get_device_caps(&Device, &Caps) == WINED3D_OK);
    HOST_CHECK(Caps.VertexShaderVersion == 1 && Caps.MaxVertexShaderConst == 96);
    Device.create_parms.flags = WINED3DCREATE_SOFTWARE_VERTEXPROCESSING;
    HOST_CHECK(wined3d_device_get_device_caps(&Device, &Caps) == WINED3D_OK);
    HOST_CHECK(Caps.VertexShaderVersion == 3 && Caps.MaxVertexShaderConst == 256 && Caps.VS20Caps.temp_count == 32);
    HOST_CHECK(Caps.MaxVertexShader30InstructionSlots && Caps.DeclTypes);
}

int main(void)
{
    TestSoftwareVertexCaps();
    TestCaps("HAL on a WDDM adapter", 1, WINED3D_DEVICE_TYPE_HAL, TRUE);
    TestCaps("reference device on a WDDM adapter", 1, WINED3D_DEVICE_TYPE_REF, TRUE);
    TestCaps("HAL without a WDDM adapter", 0, WINED3D_DEVICE_TYPE_HAL, FALSE);
    TestCaps("reference device without a WDDM adapter", 0, WINED3D_DEVICE_TYPE_REF, TRUE);
    return HOST_CHECK_DONE();
}
