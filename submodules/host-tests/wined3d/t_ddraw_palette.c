/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ddraw.dll puts the palette of the primary surface on the display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

typedef int NTSTATUS;
#include "dll/directx/wine/ddraw/palette.c"
#include <hostcheck.h>

#define DEFAULT ((HPALETTE)0x10)
#define OWN ((HPALETTE)0x20)
#define PROCESS 7

static int cRedraws, cPalettes, cDcs, cDcsTaken, cRealizes, cReleased;
static UINT Usage = SYSPAL_STATIC;
static BOOL bManaged = TRUE, bForeground = TRUE, bCreateFails;
static PALETTEENTRY Screen[256], Colors[256], Entries[256];
static HPALETTE Selected = DEFAULT, Realized;
static struct ddraw_surface Primary;
static struct ddraw Ddraw = { .cooperative_level = DDSCL_EXCLUSIVE, .primary = &Primary };
static struct ddraw_palette Palette = { .ddraw = &Ddraw, .flags = DDPCAPS_8BIT | DDPCAPS_PRIMARYSURFACE };

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *p, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
void CDECL wined3d_mutex_lock(void) { }
void CDECL wined3d_mutex_unlock(void) { }
ULONG CDECL wined3d_palette_decref(struct wined3d_palette *p) { cReleased++; return 0; }
HRESULT ddraw_surface_update_frontbuffer(struct ddraw_surface *p, const RECT *prc, BOOL bRead, unsigned int Interval) { HOST_CHECK(p == &Primary); cRedraws++; return DD_OK; }

HRESULT CDECL wined3d_palette_set_entries(struct wined3d_palette *p, uint32_t Flags, unsigned int First, unsigned int Count, const PALETTEENTRY *pEntries)
{
    memcpy(Entries + First, pEntries, Count * sizeof(*pEntries));
    return WINED3D_OK;
}

HRESULT CDECL wined3d_palette_get_entries(const struct wined3d_palette *p, uint32_t Flags, unsigned int First, unsigned int Count, PALETTEENTRY *pEntries)
{
    memcpy(pEntries, Entries + First, Count * sizeof(*pEntries));
    return WINED3D_OK;
}

HDC WINAPI GetDC(HWND hwnd) { cDcs++; cDcsTaken++; return (HDC)1; }
int WINAPI ReleaseDC(HWND hwnd, HDC hdc) { HOST_CHECK(Selected == DEFAULT); cDcs--; return 1; }
int WINAPI GetDeviceCaps(HDC hdc, int Index) { HOST_CHECK(Index == RASTERCAPS); return bManaged ? RC_PALETTE : 0; }
UINT WINAPI SetSystemPaletteUse(HDC hdc, UINT Use) { UINT Old = Usage; Usage = Use; return Old; }
UINT WINAPI GetSystemPaletteUse(HDC hdc) { return Usage; }
DWORD WINAPI GetCurrentProcessId(VOID) { return PROCESS; }
HWND WINAPI GetForegroundWindow(VOID) { return (HWND)1; }
DWORD WINAPI GetWindowThreadProcessId(HWND hwnd, LPDWORD pProcess) { *pProcess = bForeground ? PROCESS : PROCESS + 1; return 1; }
HGDIOBJ WINAPI GetStockObject(int Index) { HOST_CHECK(Index == DEFAULT_PALETTE); return DEFAULT; }
HPALETTE WINAPI SelectPalette(HDC hdc, HPALETTE hpal, BOOL bBackground) { HPALETTE Old = Selected; HOST_CHECK(!bBackground); Selected = hpal; return Old; }

HPALETTE WINAPI CreatePalette(const LOGPALETTE *pPalette)
{
    HOST_CHECK(!cPalettes && pPalette->palVersion == 0x300 && pPalette->palNumEntries == 256);
    if (bCreateFails)
        return NULL;
    cPalettes++;
    memcpy(Colors, pPalette->palPalEntry, sizeof(Colors));
    return OWN;
}

BOOL WINAPI DeleteObject(HGDIOBJ hobj)
{
    HOST_CHECK(hobj == OWN && Selected != OWN);
    cPalettes--;
    return TRUE;
}

UINT WINAPI RealizePalette(HDC hdc)
{
    int i;

    cRealizes++;
    Realized = Selected;
    memset(Screen, 0, sizeof(Screen));
    for (i = 0; i < 256 && Selected == OWN; i++)
    {
        if (Usage == SYSPAL_STATIC && (i < 10 || i >= 246))
        {
            HOST_CHECK(Colors[i].peFlags == PC_EXPLICIT && Colors[i].peRed == i && !Colors[i].peGreen && !Colors[i].peBlue);
            continue;
        }
        HOST_CHECK(Colors[i].peFlags == PC_RESERVED);
        Screen[i] = Colors[i];
    }
    return 1;
}

BOOL WINAPI AnimatePalette(HPALETTE hpal, UINT First, UINT Count, const PALETTEENTRY *pEntries)
{
    UINT i;

    HOST_CHECK(hpal == OWN && First + Count <= 256);
    for (i = 0; i < Count; i++)
    {
        if (!(Colors[First + i].peFlags & PC_RESERVED))
            continue;
        Colors[First + i] = pEntries[i];
        if (Realized == OWN)
            Screen[First + i] = pEntries[i];
    }
    return TRUE;
}

UINT WINAPI GetSystemPaletteEntries(HDC hdc, UINT First, UINT Count, LPPALETTEENTRY pEntries)
{
    memcpy(pEntries, Screen + First, Count * sizeof(*pEntries));
    return Count;
}

static void Set(int First, int Count, int Seed)
{
    PALETTEENTRY e[256];
    int i;

    for (i = 0; i < Count; i++)
        e[i] = (PALETTEENTRY){ Seed + i, Seed * 3 + i, i, 0 };
    cRedraws = cRealizes = 0;
    HOST_CHECK(ddraw_palette_SetEntries(&Palette.IDirectDrawPalette_iface, 0, First, Count, e) == DD_OK);
}

static BOOL Shown(int First, int End)
{
    int i;

    for (i = First; i < End; i++)
    {
        if (Screen[i].peRed != Entries[i].peRed || Screen[i].peGreen != Entries[i].peGreen || Screen[i].peBlue != Entries[i].peBlue)
            return FALSE;
    }
    return TRUE;
}

static void LoseColors(void)
{
    Realized = DEFAULT;
    memset(Screen, 0x55, sizeof(Screen));
}

static void TestOneColorLost(int Index, int Channel, BOOL bRealizes)
{
    Set(0, 256, 60);
    HOST_CHECK(!cRedraws);
    Realized = DEFAULT;
    ((BYTE *)&Screen[Index])[Channel] ^= 1;
    cRealizes = 0;
    HOST_CHECK_MSG(ddraw_realize_palette(&Ddraw, &Palette) == !bRealizes, "colour %d, channel %d", Index, Channel);
    HOST_CHECK_MSG(!!cRealizes == bRealizes, "colour %d, channel %d", Index, Channel);
    Realized = OWN;
}

int main(void)
{
    HOST_CHECK(!ddraw_realize_palette(&Ddraw, NULL) && !cDcsTaken && !cRealizes);

    Set(0, 256, 9);
    HOST_CHECK(Shown(0, 256) && cRedraws == 1 && Usage == SYSPAL_NOSTATIC256);
    Set(230, 15, 77);
    HOST_CHECK(Shown(0, 256) && !cRedraws && !cRealizes);
    TestOneColorLost(0, 0, TRUE);
    TestOneColorLost(255, 1, TRUE);
    TestOneColorLost(100, 2, TRUE);
    LoseColors();
    Set(230, 15, 33);
    HOST_CHECK(Shown(0, 256) && cRedraws == 1 && cPalettes == 1);
    LoseColors();
    bForeground = FALSE;
    Set(230, 15, 34);
    HOST_CHECK(Shown(0, 256) && cRedraws == 1);
    bForeground = TRUE;
    Ddraw.device_state = DDRAW_DEVICE_STATE_LOST;
    Set(230, 15, 44);
    HOST_CHECK(!Ddraw.gdi_palette && !cPalettes && Usage == SYSPAL_STATIC && Realized == DEFAULT);
    Ddraw.device_state = DDRAW_DEVICE_STATE_OK;

    Ddraw.cooperative_level = DDSCL_NORMAL;
    Set(0, 256, 5);
    HOST_CHECK(Shown(10, 246) && !Shown(0, 10) && !Shown(246, 256) && cRedraws == 1 && Usage == SYSPAL_STATIC);
    Set(230, 20, 12);
    HOST_CHECK(Shown(10, 246) && !cRedraws);
    TestOneColorLost(9, 0, FALSE);
    TestOneColorLost(246, 0, FALSE);
    TestOneColorLost(10, 0, TRUE);
    TestOneColorLost(245, 0, TRUE);
    LoseColors();
    bForeground = FALSE;
    Set(230, 15, 34);
    HOST_CHECK(!cRealizes && Screen[100].peRed == 0x55 && cPalettes == 1 && cRedraws == 1);
    bForeground = TRUE;
    Set(230, 15, 35);
    HOST_CHECK(Shown(10, 246) && cRedraws == 1 && cPalettes == 1);

    Ddraw.cooperative_level = DDSCL_EXCLUSIVE;
    HOST_CHECK(!ddraw_realize_palette(&Ddraw, &Palette) && Shown(0, 256) && Usage == SYSPAL_NOSTATIC256 && cPalettes == 1);
    Ddraw.cooperative_level = DDSCL_NORMAL;
    ddraw_realize_palette(&Ddraw, &Palette);
    HOST_CHECK(Shown(10, 246) && !Shown(0, 10) && Usage == SYSPAL_STATIC && cPalettes == 1);

    Palette.flags = DDPCAPS_4BIT | DDPCAPS_PRIMARYSURFACE;
    HOST_CHECK(!ddraw_realize_palette(&Ddraw, &Palette) && !cPalettes && Realized == DEFAULT);
    Palette.flags = DDPCAPS_8BIT;
    Set(0, 256, 40);
    HOST_CHECK(!cRedraws && !cRealizes && !cPalettes);
    Palette.flags |= DDPCAPS_PRIMARYSURFACE;

    bCreateFails = TRUE;
    Set(0, 256, 41);
    HOST_CHECK(cRedraws == 1 && !cRealizes && !Ddraw.gdi_palette);
    bCreateFails = FALSE;

    HOST_CHECK(ddraw_can_realize_palette());
    bManaged = FALSE;
    HOST_CHECK(!ddraw_can_realize_palette());
    Set(0, 256, 6);
    HOST_CHECK(cRedraws == 1 && !cRealizes && !cPalettes);
    bManaged = TRUE;
    Set(0, 256, 7);
    HOST_CHECK(cPalettes == 1);
    bManaged = FALSE;
    cRealizes = 0;
    HOST_CHECK(!ddraw_realize_palette(&Ddraw, &Palette) && !cRealizes && !cPalettes && !Ddraw.gdi_palette);
    bManaged = TRUE;

    {
        struct ddraw_palette *pPalette = calloc(1, sizeof(*pPalette));

        *pPalette = Palette;
        pPalette->ref = 1;
        Primary.palette = pPalette;
        Set(0, 256, 8);
        HOST_CHECK(cPalettes == 1 && Realized == OWN);
        HOST_CHECK(ddraw_palette_Release(&pPalette->IDirectDrawPalette_iface) == 0 && cReleased == 1);
        HOST_CHECK(!Primary.palette && !cPalettes && !Ddraw.gdi_palette && Realized == DEFAULT && Usage == SYSPAL_STATIC);
    }
    HOST_CHECK(!cDcs);
    return HOST_CHECK_DONE();
}
