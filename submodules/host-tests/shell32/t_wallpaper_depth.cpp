/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The desktop loads its wallpaper again when the monitors or the color depth change
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <malloc.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>
#include <hostcheck.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>

#define SCREEN_DC ((HDC)1)

static int Width, Height, Depth, Dcs;
static BOOL NoDc;
static WCHAR Wallpaper[MAX_PATH + 1];
static ULONG Loads;

extern "C"
{
WINUSERAPI int WINAPI GetSystemMetrics(int Index)
{
    switch (Index)
    {
        case SM_CMONITORS: return 1;
        case SM_CXSCREEN: case SM_CXVIRTUALSCREEN: return Width;
        case SM_CYSCREEN: case SM_CYVIRTUALSCREEN: return Height;
    }
    HOST_CHECK_MSG(FALSE, "metric %d", Index);
    return 0;
}

WINUSERAPI HDC WINAPI GetDC(HWND Window)
{
    HOST_CHECK(Window == NULL);
    if (NoDc)
        return NULL;
    Dcs++;
    return SCREEN_DC;
}

WINUSERAPI int WINAPI ReleaseDC(HWND Window, HDC Dc)
{
    HOST_CHECK(Window == NULL && Dc == SCREEN_DC);
    Dcs--;
    return 1;
}

WINGDIAPI int WINAPI GetDeviceCaps(HDC Dc, int Index)
{
    HOST_CHECK(Dc == SCREEN_DC && (Index == BITSPIXEL || Index == PLANES));
    return Index == BITSPIXEL ? Depth : 1;
}

WINUSERAPI BOOL WINAPI SystemParametersInfoW(UINT Action, UINT Param, PVOID Value, UINT Flags)
{
    HOST_CHECK(Flags == 0);
    if (Action == SPI_GETDESKWALLPAPER)
    {
        HOST_CHECK(Param == RTL_NUMBER_OF(Wallpaper));
        memcpy(Value, Wallpaper, sizeof(Wallpaper));
        return TRUE;
    }
    HOST_CHECK(Action == SPI_SETDESKWALLPAPER && memcmp(Value, Wallpaper, sizeof(L"C:\\a.jpg")) == 0);
    Loads++;
    return TRUE;
}
}

#ifndef _countof
#define _countof RTL_NUMBER_OF
#endif

typedef struct _DESKTOP_VOLUMES *PDESKTOP_VOLUMES;

class CDesktopBrowser
{
public:
#include "wallpaper_state.h"
    BOOL _NoteMonitors();
    void _ReloadWallpaper();
};

#include "wallpaper_depth.h"

static CDesktopBrowser *Browser;

static void Change(const char *Case, int NewWidth, int NewHeight, int NewDepth, ULONG Expected)
{
    Width = NewWidth;
    Height = NewHeight;
    Depth = NewDepth;
    Loads = 0;
    Browser->_ReloadWallpaper();
    HOST_CHECK_MSG(Loads == Expected, "%s: the wallpaper is loaded %u times, not %u", Case, (unsigned)Loads, (unsigned)Expected);
    HOST_CHECK_MSG(Dcs == 0, "%s: %d screen DCs are left", Case, Dcs);
}

int main(void)
{
    Browser = (CDesktopBrowser *)calloc(1, sizeof(*Browser));
    memcpy(Wallpaper, L"C:\\a.jpg", sizeof(L"C:\\a.jpg"));
    Width = 1024;
    Height = 768;
    Depth = 16;
    Browser->_NoteMonitors();

    Change("nothing", 1024, 768, 16, 0);
    Change("more colors", 1024, 768, 32, 1);
    Change("the same colors again", 1024, 768, 32, 0);
    Change("fewer colors", 1024, 768, 16, 1);
    Change("another size", 800, 600, 16, 1);
    Change("another size and more colors", 1024, 768, 32, 1);
    NoDc = TRUE;
    Change("no screen DC", 1024, 768, 32, 0);
    NoDc = FALSE;
    Change("a screen DC again", 1024, 768, 32, 0);
    Wallpaper[0] = 0;
    Change("no wallpaper", 1024, 768, 16, 0);
    free(Browser);
    return HOST_CHECK_DONE();
}
