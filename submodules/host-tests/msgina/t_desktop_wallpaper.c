/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The lock screen takes the desktop wallpaper only when it shows the same file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "shim.h"

#define MAX_PATH 260
#define _wcsicmp wcscasecmp
#define _countof(array) (sizeof(array) / sizeof((array)[0]))
#define SPI_GETDESKWALLPAPER 0x73
#define WALLPAPER_COPY_ROUTINE 0xfffe0028

typedef void *HBITMAP, *HDC, *HGDIOBJ;
typedef unsigned long DWORD_PTR;
typedef unsigned int UINT;

static WCHAR Shown[MAX_PATH];
static BOOL QueryFails, NoDc, NoSelect, CopyFails;
static int Bitmap, Old, Dc, Selected, Dcs, Copies;

static BOOL SystemParametersInfoW(UINT Action, UINT Count, void *Buffer, UINT Flags)
{
    assert(Action == SPI_GETDESKWALLPAPER && Count == MAX_PATH && !Flags);
    if (QueryFails)
        return FALSE;
    wcscpy(Buffer, Shown);
    return TRUE;
}

static HDC CreateCompatibleDC(HDC Like)
{
    assert(!Like);
    if (NoDc)
        return NULL;
    Dcs++;
    return &Dc;
}

static BOOL DeleteDC(HDC Handle)
{
    assert(Handle == &Dc && !Selected);
    Dcs--;
    return TRUE;
}

static HGDIOBJ SelectObject(HDC Handle, HGDIOBJ Object)
{
    assert(Handle == &Dc);
    if (NoSelect)
        return NULL;
    Selected = Object == &Bitmap;
    return Selected ? (HGDIOBJ)&Old : (HGDIOBJ)&Bitmap;
}

static DWORD_PTR NtUserCallOneParam(DWORD_PTR Param, DWORD Routine)
{
    assert(Param == (DWORD_PTR)&Dc && Routine == WALLPAPER_COPY_ROUTINE && Selected);
    Copies++;
    return !CopyFails;
}

#include "desktop_wallpaper.h"

static void Check(const WCHAR *Path, BOOL Expected, int ExpectedCopies)
{
    Copies = 0;
    assert(!CopyDesktopWallpaper(&Bitmap, Path) == !Expected);
    assert(Copies == ExpectedCopies && !Dcs && !Selected);
    QueryFails = NoDc = NoSelect = CopyFails = FALSE;
}

int main(void)
{
    wcscpy(Shown, L"C:\\Web\\one.jpg");
    Check(L"c:\\web\\ONE.jpg", TRUE, 1);
    Check(L"C:\\Web\\two.jpg", FALSE, 0);
    QueryFails = TRUE;
    Check(L"C:\\Web\\one.jpg", FALSE, 0);
    NoDc = TRUE;
    Check(L"C:\\Web\\one.jpg", FALSE, 0);
    NoSelect = TRUE;
    Check(L"C:\\Web\\one.jpg", FALSE, 0);
    CopyFails = TRUE;
    Check(L"C:\\Web\\one.jpg", FALSE, 1);
    Shown[0] = 0;
    Check(L"", FALSE, 0);
    printf("PASS\n");
    return 0;
}
