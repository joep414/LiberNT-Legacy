/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The version text of the desktop costs nothing where it is not visible
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/desktop.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>

/* Only a build with remote assistance shows the key */
#ifdef REMOTE_ASSISTANCE
#define KEY_LINES 1
#else
#define KEY_LINES 0
#endif

static BOOLEAN HaveKey;
static ULONG LinesDrawn, FontsMade;
static RECTL Clip;
static LONG LineHeight = 16;

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context,
                                      PVOID Environment)
{
    PUNICODE_STRING Key = Table->EntryContext;

    if (!HaveKey)
        return STATUS_OBJECT_NAME_NOT_FOUND;

    Key->Buffer[0] = L'K';
    Key->Length = sizeof(WCHAR);
    return STATUS_SUCCESS;
}

BOOL APIENTRY GreExtTextOutW(HDC hDC, INT X, INT Y, UINT Options, PRECTL Rect, PCWCH String, INT Count,
                             const INT *Dx, DWORD CodePage)
{
    LinesDrawn++;
    return TRUE;
}

BOOL FASTCALL GreGetTextExtentW(HDC hDC, PCWCH String, INT Count, PSIZE Size, UINT Flags)
{
    Size->cx = Count * 8;
    Size->cy = LineHeight;
    return TRUE;
}

static BOOLEAN DebuggerEnabled = TRUE;
PBOOLEAN KdDebuggerEnabled = &DebuggerEnabled;
BOOL g_PaintDesktopVersion, g_AlwaysDisplayVersion;
SPIVALUES gspv;
HGDIOBJ StockObjects[NB_STOCK_OBJECTS];
static BOOL Exclusive = TRUE;
static LONG CleanBoot;
static CLS Class;
static WND DesktopWindow;
static const RECTL Screen = {0, 0, 1024, 768};

INT FASTCALL GdiGetClipBox(HDC hDC, PRECTL Rect)
{
    *Rect = Clip;
    return SIMPLEREGION;
}

PWND FASTCALL UserGetWindowObject(HWND hWnd) { return &DesktopWindow; }
LONG NTAPI UserGetSystemMetrics(ULONG Index) { return CleanBoot; }

BOOL FASTCALL UserIsEnteredExclusive(VOID) { return Exclusive; }
HBRUSH APIENTRY NtGdiSelectBrush(HDC hDC, HBRUSH Brush) { return Brush; }
HFONT APIENTRY NtGdiSelectFont(HDC hDC, HFONT Font) { return Font; }
HFONT FASTCALL GreCreateFontIndirectW(const LOGFONTW *Font) { FontsMade++; return NULL; }
BOOL NTAPI GreDeleteObject(HGDIOBJ Object) { return TRUE; }
BOOL APIENTRY NtGdiPatBlt(HDC hDC, INT X, INT Y, INT Width, INT Height, DWORD Rop) { return TRUE; }
INT FASTCALL IntGdiSetBkMode(HDC hDC, INT Mode) { return Mode; }
COLORREF FASTCALL IntGdiSetTextColor(HDC hDC, COLORREF Color) { return Color; }
UINT FASTCALL IntGdiSetTextAlign(HDC hDC, UINT Mode) { return Mode; }
PVOID NTAPI GDIOBJ_LockObject(HGDIOBJ Object, UCHAR Type) { return NULL; }
BOOL FASTCALL UserSystemParametersInfo(UINT Action, UINT Param, PVOID Data, UINT Update)
{
    *(PRECTL)Data = Screen;
    return TRUE;
}

PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return NULL; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }

static ULONG Paint(LONG left, LONG top, LONG right, LONG bottom)
{
    POINTL Origin = {0, 0};

    RECTL_vSetRect(&Clip, left, top, right, bottom);
    LinesDrawn = FontsMade = 0;
    HOST_CHECK(IntPaintDesktopContent((HDC)1, &Origin));
    return LinesDrawn;
}

int main(void)
{
    ULONG Lines;

    DesktopWindow.pcls = &Class;
    g_AlwaysDisplayVersion = TRUE;

    Lines = Paint(0, 0, 1024, 768);
    HOST_CHECK(Lines >= 2);
    HOST_CHECK(FontsMade != 0);

    HOST_CHECK(Paint(0, 0, 1024, 600) == 0 && FontsMade == 0);
    HOST_CHECK(Paint(0, 0, 4, 768) == 0 && FontsMade == 0);
    HOST_CHECK(Paint(1000, 740, 1004, 768) == Lines);
    HOST_CHECK(Paint(1010, 768 - 5 - 16 * (LONG)Lines, 1012, 769 - 5 - 16 * (LONG)Lines) == Lines);

    gspv.ncm.lfCaptionFont.lfHeight = -100;
    LineHeight = 100;
    HOST_CHECK(Paint(0, 0, 1024, 600) == Lines);
    HOST_CHECK(Paint(0, 0, 1024, 100) == 0);

    /* A paint far from the text does not look for the key, there is room for its line */
    HaveKey = TRUE;
    HOST_CHECK(Paint(0, 0, 1024, 100) == 0);
    HOST_CHECK(Paint(0, 768 - 5 - 100 * (LONG)Lines - 100, 1024, 769 - 5 - 100 * (LONG)Lines - 100) == Lines + KEY_LINES);
    LineHeight = 16;
    gspv.ncm.lfCaptionFont.lfHeight = gspv.ncm.lfMenuFont.lfHeight = -12;
    HOST_CHECK(Paint(0, 0, 1024, 768) == Lines + KEY_LINES);
    HOST_CHECK(Paint(0, 0, 1024, 600) == 0);

    /* The place is only changed by a thread that keeps all others out */
    Exclusive = FALSE;
    HOST_CHECK(Paint(0, 0, 1024, 600) == 0);
    LineHeight = 32;
    HOST_CHECK(Paint(0, 0, 1024, 768) == Lines + KEY_LINES);
    LineHeight = 16;
    HOST_CHECK(Paint(0, 0, 1024, 600) == 0);
    Exclusive = TRUE;

    CleanBoot = 1;
    HOST_CHECK(Paint(0, 0, 1024, 600) != 0);
    return HOST_CHECK_DONE();
}
