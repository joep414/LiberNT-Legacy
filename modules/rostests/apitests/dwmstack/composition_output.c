/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that windows are only redirected while the compositor has a Direct3D output
 * COPYRIGHT:   Copyright 2026 Joseph Poma <jpoma128@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <dxgi.h>
#include <dwmapi.h>

static BOOL
HasHardwareAdapter(void)
{
    IDXGIFactory1 *Factory;
    IDXGIAdapter1 *Adapter;
    DXGI_ADAPTER_DESC1 Desc;
    BOOL Found = FALSE;
    UINT Index;

    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&Factory)))
        return TRUE;
    for (Index = 0; !Found && IDXGIFactory1_EnumAdapters1(Factory, Index, &Adapter) == S_OK; ++Index)
    {
        Found = SUCCEEDED(IDXGIAdapter1_GetDesc1(Adapter, &Desc)) && Desc.VendorId != 0 &&
                !(Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
                !(Desc.VendorId == 0x1414 && Desc.DeviceId == 0x008c);
        IDXGIAdapter1_Release(Adapter);
    }
    IDXGIFactory1_Release(Factory);
    return Found;
}

START_TEST(composition_output)
{
    BOOL Enabled = TRUE;
    HWND Output;
    SYSTEM_INFO Info;

    ok_hex(DwmIsCompositionEnabled(&Enabled), S_OK);
    Output = FindWindowW(L"DwmD3dCompositor", NULL);
    if (Enabled)
        ok(Output != NULL, "composition is enabled without a Direct3D compositor output\n");
    else
        ok(Output == NULL, "the desktop draws directly while a Direct3D compositor output exists\n");

    GetNativeSystemInfo(&Info);
    if (Info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL &&
        !IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE) && !HasHardwareAdapter())
    {
        ok(!Enabled, "the desktop is composed in software on a CPU without SSE2\n");
    }
}
