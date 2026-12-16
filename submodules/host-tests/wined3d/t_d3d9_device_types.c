/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device types of Direct3D 9 on a display without a WDDM adapter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/d3d9/directx.c"
#undef WINE_DEFAULT_DEBUG_CHANNEL
#define WINE_DEFAULT_DEBUG_CHANNEL(c)
#include "dll/directx/wine/d3d9/device.c"

#define RUNTIME d3d9
#define RUNTIME_DEVICE d3d9_device
#define RUNTIME_IFACE IDirect3D9Ex_iface
#define RUNTIME_CAPS D3DCAPS9
#define RUNTIME_CONVERSION
#define RUNTIME_LAST_TYPE D3DDEVTYPE_NULLREF
#define IRUNTIME IDirect3D9Ex
#define RUNTIME_INIT(p) d3d9_init(p, FALSE, FALSE)
#define CHECK_MULTISAMPLE(p, t) (p)->lpVtbl->CheckDeviceMultiSampleType(p, 0, t, D3DFMT_X8R8G8B8, TRUE, D3DMULTISAMPLE_NONE, NULL)
#define DEVICE_INIT(d, p, a, t, q) device_init(d, p, (p)->wined3d, a, t, NULL, D3DCREATE_SOFTWARE_VERTEXPROCESSING, q, NULL)
#include "device_types.h"
