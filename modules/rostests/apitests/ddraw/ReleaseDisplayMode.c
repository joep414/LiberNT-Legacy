/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Releasing DirectDraw gives the desktop its display mode back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <wine/test.h>

START_TEST(ReleaseDisplayMode)
{
    DEVMODEW before = { .dmSize = sizeof(before) }, during = { .dmSize = sizeof(during) }, after = { .dmSize = sizeof(after) };
    IDirectDraw *ddraw = NULL;
    HRESULT hr;
    HWND window;
    ULONG refs;

    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &before), "No current mode\n");
    window = CreateWindowW(L"static", L"ReleaseDisplayMode", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, NULL, NULL, NULL, NULL);
    hr = DirectDrawCreate(NULL, &ddraw, NULL);
    ok(hr == DD_OK, "DirectDrawCreate: %#lx\n", hr);
    if (!ddraw)
        return;
    hr = IDirectDraw_SetCooperativeLevel(ddraw, window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    ok(hr == DD_OK, "SetCooperativeLevel: %#lx\n", hr);
    hr = IDirectDraw_SetDisplayMode(ddraw, 640, 480, 8);
    if (hr != DD_OK)
    {
        skip("SetDisplayMode 640x480x8: %#lx\n", hr);
        IDirectDraw_Release(ddraw);
        DestroyWindow(window);
        return;
    }
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &during), "No current mode\n");
    ok(during.dmPelsWidth == 640 && during.dmPelsHeight == 480 && during.dmBitsPerPel == 8,
       "full screen: %lux%lux%lu\n", during.dmPelsWidth, during.dmPelsHeight, during.dmBitsPerPel);

    refs = IDirectDraw_Release(ddraw);
    ok(refs == 0, "%lu references left\n", refs);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &after), "No current mode\n");
    ok(after.dmPelsWidth == before.dmPelsWidth && after.dmPelsHeight == before.dmPelsHeight &&
       after.dmBitsPerPel == before.dmBitsPerPel, "after the release: %lux%lux%lu, expected %lux%lux%lu\n",
       after.dmPelsWidth, after.dmPelsHeight, after.dmBitsPerPel, before.dmPelsWidth, before.dmPelsHeight, before.dmBitsPerPel);
    DestroyWindow(window);
}
