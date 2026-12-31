/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the exports of the WPD class installer that media player setups call
 */

#include "precomp.h"

typedef void (WINAPI *PFN_DO_CMD)(HWND, HINSTANCE, LPSTR, INT);
typedef HRESULT (WINAPI *PFN_MIGRATE)(BOOL, BOOL, DWORD *);

START_TEST(ClassInstaller)
{
    static CHAR Empty[] = "", Unknown[] = "unknown";
    PFN_DO_CMD DoCmd;
    PFN_MIGRATE Migrate;
    HMODULE Module;
    DWORD Count;
    HRESULT hr;

    Module = LoadLibraryW(L"wpd_ci.dll");
    ok(Module != NULL, "wpd_ci.dll not loaded, error %lu\n", GetLastError());
    if (!Module)
        return;

    DoCmd = (PFN_DO_CMD)GetProcAddress(Module, "DoCmd");
    Migrate = (PFN_MIGRATE)GetProcAddress(Module, "MigrateMTPDevicesInstalledAsMSC");
    ok(DoCmd != NULL, "DoCmd not exported\n");
    ok(Migrate != NULL, "MigrateMTPDevicesInstalledAsMSC not exported\n");
    ok(GetProcAddress(Module, "RescanBus") != NULL, "RescanBus not exported\n");
    ok(GetProcAddress(Module, "WpdClassInstaller") != NULL, "WpdClassInstaller not exported\n");

    /* Neither call names a command, so no device is removed or enumerated */
    if (DoCmd)
    {
        DoCmd(NULL, Module, NULL, SW_HIDE);
        DoCmd(NULL, Module, Empty, SW_HIDE);
        DoCmd(NULL, Module, Unknown, SW_HIDE);
    }

    /* Only counts the devices */
    if (Migrate)
    {
        Count = 0xdeadbeef;
        hr = Migrate(FALSE, FALSE, &Count);
        ok(hr == S_OK, "got 0x%08lX\n", hr);
        ok(Count != 0xdeadbeef, "count not set\n");
        trace("%lu MTP devices installed as mass storage\n", Count);
        hr = Migrate(FALSE, FALSE, NULL);
        ok(hr == S_OK, "got 0x%08lX\n", hr);
    }

    FreeLibrary(Module);
}
