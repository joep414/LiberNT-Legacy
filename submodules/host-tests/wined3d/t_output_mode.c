/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     wined3d asks the display driver for the depth of a 5-5-5 mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/wined3d/directx.c"
#include <hostcheck.h>

#define DEPTH(n) (1u << ((n) - 1))

static ULONG Supported, Current, Rate;
static int cTests, cChanges;

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }

const struct wined3d_format *wined3d_get_format(const struct wined3d_adapter *pAdapter, enum wined3d_format_id Id, unsigned int BindFlags)
{
    static struct wined3d_format Format;

    Format.id = Id;
    Format.byte_count = Id == WINED3DFMT_P8_UINT ? 1 : Id == WINED3DFMT_B8G8R8_UNORM ? 3 : Id == WINED3DFMT_B8G8R8X8_UNORM ? 4 : 2;
    return &Format;
}

BOOL WINAPI EnumDisplaySettingsW(LPCWSTR Device, DWORD Mode, LPDEVMODEW pMode)
{
    HOST_CHECK(Mode == ENUM_CURRENT_SETTINGS);
    pMode->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT;
    pMode->dmBitsPerPel = Current;
    pMode->dmPelsWidth = 640;
    pMode->dmPelsHeight = 480;
    return TRUE;
}

LONG WINAPI ChangeDisplaySettingsExW(LPCWSTR Device, LPDEVMODEW pMode, HWND hwnd, DWORD dwFlags, LPVOID lParam)
{
    BOOL bGood = pMode->dmBitsPerPel - 1 < 32 && (Supported & DEPTH(pMode->dmBitsPerPel));

    HOST_CHECK(pMode->dmPelsWidth == 640 && pMode->dmPelsHeight == 480);
    if (dwFlags & CDS_TEST)
    {
        cTests++;
        return bGood ? DISP_CHANGE_SUCCESSFUL : DISP_CHANGE_BADMODE;
    }
    if (!bGood)
        return DISP_CHANGE_BADMODE;
    cChanges++;
    Current = pMode->dmBitsPerPel;
    Rate = pMode->dmFields & DM_DISPLAYFREQUENCY ? pMode->dmDisplayFrequency : 0;
    return DISP_CHANGE_SUCCESSFUL;
}

static void TestMode(const char *What, enum wined3d_format_id Id, ULONG Modes, ULONG Before, ULONG After, int cAsked, int cSet)
{
    struct wined3d_display_mode Mode = { 640, 480, 75, Id, WINED3D_SCANLINE_ORDERING_UNKNOWN };
    struct wined3d_output Output = { .screen_format = WINED3DFMT_UNKNOWN };
    HRESULT hr;

    Supported = Modes;
    Current = Before;
    Rate = cTests = cChanges = 0;
    hr = wined3d_output_set_display_mode(&Output, &Mode);
    HOST_CHECK_MSG(hr == WINED3D_OK && Output.screen_format == Id, "%s: %#x", What, (unsigned int)hr);
    HOST_CHECK_MSG(Current == After, "%s: %u bpp", What, (unsigned int)Current);
    HOST_CHECK_MSG(cTests == cAsked && cChanges == cSet, "%s: %d tests, %d changes", What, cTests, cChanges);
    HOST_CHECK_MSG(Rate == (cSet ? 75 : 0), "%s: %u Hz", What, (unsigned int)Rate);
}

int main(void)
{
    struct wined3d_display_mode Mode = { 640, 480, 75, WINED3DFMT_B5G5R5X1_UNORM, WINED3D_SCANLINE_ORDERING_UNKNOWN };
    struct wined3d_output Output = { .screen_format = WINED3DFMT_UNKNOWN };

    TestMode("15 bpp is asked for as 15 bpp", WINED3DFMT_B5G5R5X1_UNORM, DEPTH(15) | DEPTH(16), 32, 15, 1, 1);
    TestMode("a display without 15 bpp gets 16 bpp", WINED3DFMT_B5G5R5X1_UNORM, DEPTH(16), 32, 16, 1, 1);
    TestMode("16 bpp is asked for as 16 bpp", WINED3DFMT_B5G6R5_UNORM, DEPTH(15) | DEPTH(16), 32, 16, 0, 1);
    TestMode("a 15 bpp mode already set is not set again", WINED3DFMT_B5G5R5X1_UNORM, DEPTH(15) | DEPTH(16), 15, 15, 1, 0);
    TestMode("8 bpp is asked for as it is", WINED3DFMT_P8_UINT, ~0u, 16, 8, 0, 1);
    TestMode("24 bpp is asked for as it is", WINED3DFMT_B8G8R8_UNORM, ~0u, 16, 24, 0, 1);
    TestMode("32 bpp is asked for as 32 bpp", WINED3DFMT_B8G8R8X8_UNORM, ~0u, 16, 32, 1, 1);
    TestMode("a display without 32 bpp gets 24 bpp", WINED3DFMT_B8G8R8X8_UNORM, DEPTH(8) | DEPTH(24), 8, 24, 1, 1);
    TestMode("a 24 bpp mode already set is not set again", WINED3DFMT_B8G8R8X8_UNORM, DEPTH(8) | DEPTH(24), 24, 24, 1, 0);

    Supported = DEPTH(32);
    Current = 32;
    cChanges = 0;
    HOST_CHECK(wined3d_output_set_display_mode(&Output, &Mode) == WINED3DERR_NOTAVAILABLE);
    HOST_CHECK(Current == 32 && !cChanges && Output.screen_format == WINED3DFMT_UNKNOWN);
    return HOST_CHECK_DONE();
}
