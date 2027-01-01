/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device types of Direct3D 8 on a display without a WDDM adapter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/d3d8/directx.c"
#undef WINE_DEFAULT_DEBUG_CHANNEL
#define WINE_DEFAULT_DEBUG_CHANNEL(c)
#include "dll/directx/wine/d3d8/device.c"

#define RUNTIME d3d8
#define RUNTIME_DEVICE d3d8_device
#define RUNTIME_IFACE IDirect3D8_iface
#define RUNTIME_CAPS D3DCAPS8
#define RUNTIME_LAST_TYPE D3DDEVTYPE_SW
#define IRUNTIME IDirect3D8
#define RUNTIME_INIT(p) d3d8_init(p)
#define CHECK_MULTISAMPLE(p, t) (p)->lpVtbl->CheckDeviceMultiSampleType(p, 0, t, D3DFMT_X8R8G8B8, TRUE, D3DMULTISAMPLE_NONE)
#define DEVICE_INIT(d, p, a, t, q) device_init(d, p, (p)->wined3d, a, t, NULL, D3DCREATE_SOFTWARE_VERTEXPROCESSING, q)
#define RUNTIME_VERSIONS \
    { 0, 0, D3DVS_VERSION(0, 0), D3DPS_VERSION(0, 0) }, \
    { 1, 1, D3DVS_VERSION(1, 1), D3DPS_VERSION(1, 4) }, \
    { 3, 3, D3DVS_VERSION(1, 1), D3DPS_VERSION(1, 4) }, \
    { 0, D3DPS_VERSION(1, 1), D3DVS_VERSION(0, 0), D3DPS_VERSION(1, 1) }, \
    { 3, D3DPS_VERSION(2, 0), D3DVS_VERSION(1, 1), D3DPS_VERSION(1, 4) }
#include "device_types.h"
