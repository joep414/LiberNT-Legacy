/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The copy progress window works and repaints only for what changed, and paints each item in one step
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <string.h>
#include <wchar.h>

static wchar_t *HostWmemcpy(wchar_t *Target, const wchar_t *Source, size_t Count)
{
    return (wchar_t *)memcpy(Target, Source, Count * sizeof(wchar_t));
}

#define wmemcpy HostWmemcpy

#include "traywndhost.h"

#define _PRECOMP_H__
#define __VSSYM32_H__
#define TMT_OPACITY 2430
#ifndef IDR_PROGRESSDIALOG
#define IDR_PROGRESSDIALOG 177
#endif
#include "dll/win32/shell32/COperationsProgressDialog.h"
#include "dll/win32/shell32/COperationsProgressDialog.cpp"

#define DIALOG_X 100
#define DIALOG_Y 60
#define SCREEN_DC ((HDC)0x5000)
#define MEMORY_DC ((HDC)0x6000)

struct FAKE_WINDOW
{
    int Id;
    WCHAR Text[600];
    RECT Rect;
    BOOL Visible;
    BOOL Enabled;
    unsigned Repaints;
    unsigned Invalidations;
};

static FAKE_WINDOW Windows[] =
{
    { 0 }, { IDC_OP_LOCATION }, { IDC_OP_SOURCE }, { IDC_OP_TO }, { IDC_OP_TARGET }, { IDC_OP_PERCENT },
    { IDC_OP_PAUSE }, { IDCANCEL }, { IDC_OP_GRAPH }, { IDC_OP_NAME }, { IDC_OP_TIME }, { IDC_OP_ITEMS },
    { IDC_OP_DETAILS },
};

static ULONGLONG Now = 1000000;
static LONG_PTR DialogUser;
static unsigned ScreenDraws, ScreenBlits, MemoryDraws, TextReads, Measures, TaskbarStates, TaskbarValues;
static BOOL FailMemoryDc;

static FAKE_WINDOW *Fake(HWND Window)
{
    return (FAKE_WINDOW *)Window;
}

static HWND Control(int Id)
{
    for (UINT i = 0; i < _countof(Windows); i++)
    {
        if (Windows[i].Id == Id)
            return (HWND)&Windows[i];
    }
    return NULL;
}

static unsigned Repaints(int Id)
{
    return Fake(Control(Id))->Repaints;
}

static unsigned AllRepaints(void)
{
    unsigned Total = 0;

    for (UINT i = 0; i < _countof(Windows); i++)
        Total += Windows[i].Repaints;
    return Total;
}

static void ResetCounters(void)
{
    for (UINT i = 0; i < _countof(Windows); i++)
        Windows[i].Repaints = Windows[i].Invalidations = 0;
    ScreenDraws = ScreenBlits = MemoryDraws = TextReads = Measures = TaskbarStates = TaskbarValues = 0;
}

static void Draw(HDC Dc)
{
    if (Dc == SCREEN_DC)
        ScreenDraws++;
    else
        MemoryDraws++;
}

struct STRING_IMAGE
{
    UINT Table;
    WORD Data[1024];
    DWORD Size;
};

static STRING_IMAGE StringImage;

static const WCHAR *ResourceString(UINT Id)
{
    switch (Id)
    {
        case IDS_OP_PERCENT: return L"%u%% complete";
        case IDS_OP_NAME: return L"Name: %s";
        case IDS_OP_TIME: return L"Time remaining: %s";
        case IDS_OP_ITEMS: return L"Items remaining: %s (%s)";
        case IDS_OP_SPEED: return L"Speed: %s/s";
        case IDS_OP_FROM: return L"%s %s items from %s";
        case IDS_OP_COUNT: return L"%s %s items";
        case IDS_OP_TO: return L"%s %s items to %s";
        case IDS_OP_CONNECT: return L" to ";
        case IDS_OP_PAUSE: return L"Pause";
        case IDS_OP_RESUME: return L"Resume";
        case IDS_OP_PAUSED: return L"Paused";
    }
    return L"Text";
}

extern "C" HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
extern "C" PVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
extern "C" PVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, PVOID Memory, SIZE_T Size) { return realloc(Memory, Size); }
extern "C" BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, PVOID Memory)
{
    free(Memory);
    return TRUE;
}

extern "C" HRSRC WINAPI FindResourceW(HMODULE Module, LPCWSTR Name, LPCWSTR Type)
{
    UINT First = ((UINT)(ULONG_PTR)Name - 1) << 4, Used = 0;

    TextReads++;
    (void)Module;
    (void)Type;
    for (UINT i = 0; i < 16; i++)
    {
        const WCHAR *Text = ResourceString(First + i);
        WORD Length = (WORD)wcslen(Text);

        StringImage.Data[Used++] = Length;
        memcpy(&StringImage.Data[Used], Text, Length * sizeof(WCHAR));
        Used += Length;
    }
    StringImage.Size = Used * sizeof(WORD);
    return (HRSRC)&StringImage;
}

extern "C" HGLOBAL WINAPI LoadResource(HMODULE Module, HRSRC Resource) { return (HGLOBAL)Resource; }
extern "C" LPVOID WINAPI LockResource(HGLOBAL Resource) { return ((STRING_IMAGE *)Resource)->Data; }
extern "C" DWORD WINAPI SizeofResource(HMODULE Module, HRSRC Resource) { return ((STRING_IMAGE *)Resource)->Size; }

extern "C" VOID WINAPI EnterCriticalSection(CRITICAL_SECTION *Lock) { Lock->OwningThread = UlongToHandle(1); }
extern "C" VOID WINAPI LeaveCriticalSection(CRITICAL_SECTION *Lock) { Lock->OwningThread = NULL; }
extern "C" DWORD WINAPI GetCurrentThreadId(VOID) { return 1; }
extern "C" ULONGLONG WINAPI GetTickCount64(VOID) { return Now; }
extern "C" DWORD WINAPI GetTickCount(VOID) { return (DWORD)Now; }
extern "C" int WINAPI MulDiv(int Number, int Numerator, int Denominator)
{
    return (int)((LONGLONG)Number * Numerator / Denominator);
}

extern "C" int WINAPI GetLocaleInfoW(LCID Locale, LCTYPE Type, LPWSTR Buffer, int Length)
{
    wcscpy(Buffer, L"3");
    return 2;
}

extern "C" int WINAPI GetNumberFormatW(LCID Locale, DWORD Flags, LPCWSTR Value, const NUMBERFMTW *Format,
                                       LPWSTR Buffer, int Length)
{
    return 0;
}

extern "C" LPWSTR WINAPI StrFormatByteSizeW(LONGLONG Size, LPWSTR Buffer, UINT Length)
{
    _snwprintf(Buffer, Length, L"%d bytes", (int)Size);
    return Buffer;
}

extern "C" INT WINAPI StrFromTimeIntervalW(LPWSTR Buffer, UINT Length, DWORD Milliseconds, INT Digits)
{
    return _snwprintf(Buffer, Length, L"%u min", (unsigned)(Milliseconds / 60000));
}

extern "C" HWND WINAPI GetDlgItem(HWND Dialog, int Id) { return Control(Id); }
extern "C" int WINAPI GetWindowTextLengthW(HWND Window) { return (int)wcslen(Fake(Window)->Text); }

extern "C" int WINAPI GetWindowTextW(HWND Window, LPWSTR Buffer, int Length)
{
    size_t Copy = min(wcslen(Fake(Window)->Text), (size_t)Length - 1);

    memcpy(Buffer, Fake(Window)->Text, Copy * sizeof(WCHAR));
    Buffer[Copy] = UNICODE_NULL;
    return (int)Copy;
}

extern "C" BOOL WINAPI SetWindowTextW(HWND Window, LPCWSTR Text)
{
    CHECK(wcslen(Text) < _countof(Fake(Window)->Text));
    wcscpy(Fake(Window)->Text, Text);
    Fake(Window)->Repaints++;
    return TRUE;
}

extern "C" BOOL WINAPI SetDlgItemTextW(HWND Dialog, int Id, LPCWSTR Text)
{
    return SetWindowTextW(Control(Id), Text);
}

extern "C" BOOL WINAPI GetWindowRect(HWND Window, LPRECT Rect)
{
    *Rect = Fake(Window)->Rect;
    Rect->left += DIALOG_X;
    Rect->right += DIALOG_X;
    Rect->top += DIALOG_Y;
    Rect->bottom += DIALOG_Y;
    return TRUE;
}

extern "C" int WINAPI MapWindowPoints(HWND From, HWND To, LPPOINT Points, UINT Count)
{
    for (UINT i = 0; i < Count; i++)
    {
        Points[i].x -= DIALOG_X;
        Points[i].y -= DIALOG_Y;
    }
    return 1;
}

extern "C" BOOL WINAPI MoveWindow(HWND Window, int X, int Y, int Width, int Height, BOOL Repaint)
{
    RECT Rect = { X, Y, X + Width, Y + Height };

    Fake(Window)->Rect = Rect;
    Fake(Window)->Repaints++;
    return TRUE;
}

extern "C" BOOL WINAPI InvalidateRect(HWND Window, const RECT *Rect, BOOL Erase)
{
    Fake(Window)->Repaints++;
    Fake(Window)->Invalidations++;
    return TRUE;
}

extern "C" BOOL WINAPI RedrawWindow(HWND Window, const RECT *Rect, HRGN Region, UINT Flags)
{
    Fake(Window)->Repaints++;
    return TRUE;
}

extern "C" BOOL WINAPI ShowWindow(HWND Window, int Command)
{
    BOOL WasVisible = Fake(Window)->Visible;

    Fake(Window)->Visible = Command != SW_HIDE;
    if (WasVisible != Fake(Window)->Visible)
        Fake(Window)->Repaints++;
    return WasVisible;
}

extern "C" BOOL WINAPI EnableWindow(HWND Window, BOOL Enable)
{
    BOOL WasDisabled = !Fake(Window)->Enabled;

    Fake(Window)->Enabled = !!Enable;
    if (WasDisabled == !!Enable)
        Fake(Window)->Repaints++;
    return WasDisabled;
}

extern "C" BOOL WINAPI IsWindowEnabled(HWND Window) { return Fake(Window)->Enabled; }
extern "C" BOOL WINAPI IsWindowVisible(HWND Window) { return Fake(Window)->Visible; }
extern "C" LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, int Index) { return DialogUser; }
extern "C" LONG WINAPI GetWindowLongW(HWND Window, int Index) { return 0; }
extern "C" BOOL WINAPI AdjustWindowRectEx(LPRECT Rect, DWORD Style, BOOL Menu, DWORD ExStyle) { return TRUE; }
extern "C" BOOL WINAPI SetWindowPos(HWND Window, HWND After, int X, int Y, int Width, int Height, UINT Flags)
{
    return TRUE;
}

extern "C" BOOL WINAPI SystemParametersInfoW(UINT Action, UINT Size, PVOID Value, UINT Flags) { return FALSE; }
extern "C" BOOL WINAPI IsThemeActive(void) { return FALSE; }
extern "C" DWORD WINAPI GetSysColor(int Index) { return 0; }
extern "C" LONG WINAPI RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Value, DWORD Flags, LPDWORD Type, PVOID Data,
                                    LPDWORD Size)
{
    return ERROR_FILE_NOT_FOUND;
}
extern "C" LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Result)
{
    return ERROR_FILE_NOT_FOUND;
}

extern "C" HDC WINAPI GetDC(HWND Window) { return SCREEN_DC; }
extern "C" int WINAPI ReleaseDC(HWND Window, HDC Dc) { return 1; }
extern "C" HDC WINAPI CreateCompatibleDC(HDC Dc) { return FailMemoryDc ? NULL : MEMORY_DC; }
extern "C" BOOL WINAPI DeleteDC(HDC Dc) { return TRUE; }
extern "C" HBITMAP WINAPI CreateCompatibleBitmap(HDC Dc, int Width, int Height) { return (HBITMAP)0x7000; }
extern "C" HGDIOBJ WINAPI SelectObject(HDC Dc, HGDIOBJ Object) { return (HGDIOBJ)0x7001; }
extern "C" BOOL WINAPI DeleteObject(HGDIOBJ Object) { return TRUE; }
extern "C" HGDIOBJ WINAPI GetStockObject(int Index) { return (HGDIOBJ)0x7002; }
extern "C" HBRUSH WINAPI CreateSolidBrush(COLORREF Color) { return (HBRUSH)0x7003; }
extern "C" HPEN WINAPI CreatePen(int Style, int Width, COLORREF Color) { return (HPEN)0x7004; }
extern "C" HANDLE WINAPI LoadImageW(HINSTANCE Instance, LPCWSTR Name, UINT Type, int Width, int Height, UINT Flags)
{
    return NULL;
}

extern "C" BOOL WINAPI GetTextExtentPoint32W(HDC Dc, LPCWSTR Text, int Length, LPSIZE Size)
{
    Measures++;
    Size->cx = Length * 7;
    Size->cy = 15;
    return TRUE;
}

extern "C" int WINAPI SetBkMode(HDC Dc, int Mode) { return 1; }
extern "C" COLORREF WINAPI SetTextColor(HDC Dc, COLORREF Color) { return 0; }
extern "C" BOOL WINAPI InflateRect(LPRECT Rect, int X, int Y)
{
    Rect->left -= X;
    Rect->right += X;
    Rect->top -= Y;
    Rect->bottom += Y;
    return TRUE;
}
extern "C" BOOL WINAPI OffsetRect(LPRECT Rect, int X, int Y)
{
    Rect->left += X;
    Rect->right += X;
    Rect->top += Y;
    Rect->bottom += Y;
    return TRUE;
}

extern "C" int WINAPI FillRect(HDC Dc, const RECT *Rect, HBRUSH Brush) { Draw(Dc); return 1; }
extern "C" int WINAPI FrameRect(HDC Dc, const RECT *Rect, HBRUSH Brush) { Draw(Dc); return 1; }
extern "C" BOOL WINAPI MoveToEx(HDC Dc, int X, int Y, LPPOINT Previous) { return TRUE; }
extern "C" BOOL WINAPI LineTo(HDC Dc, int X, int Y) { Draw(Dc); return TRUE; }
extern "C" BOOL WINAPI Ellipse(HDC Dc, int Left, int Top, int Right, int Bottom) { Draw(Dc); return TRUE; }
extern "C" BOOL WINAPI PolyBezierTo(HDC Dc, const POINT *Points, DWORD Count) { return TRUE; }
extern "C" BOOL WINAPI BeginPath(HDC Dc) { return TRUE; }
extern "C" BOOL WINAPI EndPath(HDC Dc) { return TRUE; }
extern "C" BOOL WINAPI CloseFigure(HDC Dc) { return TRUE; }
extern "C" BOOL WINAPI FillPath(HDC Dc) { Draw(Dc); return TRUE; }
extern "C" int WINAPI DrawTextW(HDC Dc, LPCWSTR Text, int Length, LPRECT Rect, UINT Format) { Draw(Dc); return 1; }
extern "C" BOOL WINAPI BitBlt(HDC Dc, int X, int Y, int Width, int Height, HDC Source, int SourceX, int SourceY,
                              DWORD Operation)
{
    CHECK(Dc == SCREEN_DC && Source == MEMORY_DC && Operation == SRCCOPY);
    ScreenBlits++;
    return TRUE;
}

class FAKE_TASKBAR : public ITaskbarList3
{
public:
    STDMETHODIMP QueryInterface(REFIID, void **) { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP HrInit() { return S_OK; }
    STDMETHODIMP AddTab(HWND) { return S_OK; }
    STDMETHODIMP DeleteTab(HWND) { return S_OK; }
    STDMETHODIMP ActivateTab(HWND) { return S_OK; }
    STDMETHODIMP SetActiveAlt(HWND) { return S_OK; }
    STDMETHODIMP MarkFullscreenWindow(HWND, BOOL) { return S_OK; }
    STDMETHODIMP SetProgressValue(HWND, ULONGLONG, ULONGLONG) { TaskbarValues++; return S_OK; }
    STDMETHODIMP SetProgressState(HWND, TBPFLAG) { TaskbarStates++; return S_OK; }
    STDMETHODIMP RegisterTab(HWND, HWND) { return S_OK; }
    STDMETHODIMP UnregisterTab(HWND) { return S_OK; }
    STDMETHODIMP SetTabOrder(HWND, HWND) { return S_OK; }
    STDMETHODIMP SetTabActive(HWND, HWND, DWORD) { return S_OK; }
    STDMETHODIMP ThumbBarAddButtons(HWND, UINT, LPTHUMBBUTTON) { return S_OK; }
    STDMETHODIMP ThumbBarUpdateButtons(HWND, UINT, LPTHUMBBUTTON) { return S_OK; }
    STDMETHODIMP ThumbBarSetImageList(HWND, HIMAGELIST) { return S_OK; }
    STDMETHODIMP SetOverlayIcon(HWND, HICON, LPCWSTR) { return S_OK; }
    STDMETHODIMP SetThumbnailTooltip(HWND, LPCWSTR) { return S_OK; }
    STDMETHODIMP SetThumbnailClip(HWND, RECT *) { return S_OK; }
};

static void Send(UINT Message, WPARAM wParam, LPARAM lParam)
{
    COperationsProgressDialog::DialogProc((HWND)&Windows[0], Message, wParam, lParam);
}

static void PaintControl(int Id)
{
    DRAWITEMSTRUCT Item = {};

    ResetCounters();
    Item.CtlID = Id;
    Item.hwndItem = Control(Id);
    Item.hDC = SCREEN_DC;
    Item.rcItem.right = 496;
    Item.rcItem.bottom = 100;
    Send(WM_DRAWITEM, Id, (LPARAM)&Item);
}

int main(void)
{
    typedef CComObject<COperationsProgressDialog> DIALOG;
    DIALOG *Dialog = new (calloc(1, sizeof(DIALOG))) DIALOG;

    for (UINT i = 0; i < _countof(Windows); i++)
        Windows[i].Enabled = TRUE;
    Windows[0].Visible = TRUE;
    DialogUser = (LONG_PTR)static_cast<COperationsProgressDialog *>(Dialog);
    Dialog->m_Window = (HWND)&Windows[0];
    Dialog->m_Modern = Dialog->m_ModernStarted = Dialog->m_Expanded = TRUE;
    Dialog->m_Flags = OPPROGDLG_ENABLEPAUSE;
    Dialog->m_Status = PDOPS_RUNNING;
    Dialog->m_Mode = PDM_RUN;
    Dialog->m_Action = SPACTION_COPYING;
    Dialog->m_Start = Dialog->m_SampleTime = Now;
    Dialog->m_Points = Dialog->m_Bytes = Dialog->m_SampleBytes = 1000;
    Dialog->m_TotalPoints = Dialog->m_TotalBytes = 4000;
    Dialog->m_Items = 7;
    Dialog->m_TotalItems = 107;
    Dialog->m_Source = Dialog->m_Target = L"Data";
    Dialog->m_Item = L"css1";
    Now += 100;
    Dialog->Layout();
    Dialog->Refresh();
    CHECK(!wcscmp(Fake(Control(IDC_OP_PERCENT))->Text, L"25% complete"));
    CHECK(!wcscmp(Fake(Control(IDC_OP_NAME))->Text, L"Name: css1"));
    CHECK(!wcscmp(Fake(Control(IDC_OP_SOURCE))->Text, L"<a id=\"source\">Data</a>"));
    CHECK(Repaints(IDC_OP_GRAPH) != 0);

    ResetCounters();
    Now += 100;
    Send(WM_TIMER, 1, 0);
    CHECK(Dialog->m_HistoryCount == 0);
    CHECK(AllRepaints() == 0);

    ResetCounters();
    Dialog->m_Item = L"css2";
    Dialog->Refresh();
    CHECK(!wcscmp(Fake(Control(IDC_OP_NAME))->Text, L"Name: css2"));
    CHECK(Repaints(IDC_OP_NAME) == 1);
    CHECK(AllRepaints() == 1);

    ResetCounters();
    Now += 100;
    Send(WM_TIMER, 1, 0);
    CHECK(Dialog->m_HistoryCount == 1);
    CHECK(Repaints(IDC_OP_GRAPH) == 1);
    CHECK(AllRepaints() == 1);

    ResetCounters();
    Dialog->m_Points = 2000;
    Dialog->Refresh();
    CHECK(!wcscmp(Fake(Control(IDC_OP_PERCENT))->Text, L"50% complete"));
    CHECK(Repaints(IDC_OP_GRAPH) == 1);
    CHECK(Repaints(IDC_OP_PERCENT) == 1);
    CHECK(Repaints(IDC_OP_SOURCE) == 0);

    ResetCounters();
    Dialog->m_Target = L"Longer target";
    Dialog->Refresh();
    CHECK(!wcscmp(Fake(Control(IDC_OP_TARGET))->Text, L"<a id=\"target\">Longer target</a>"));
    CHECK(Repaints(IDC_OP_TARGET) == 1);
    CHECK(AllRepaints() == 1);

    ResetCounters();
    Send(WM_COMMAND, IDC_OP_PAUSE, 0);
    CHECK(Dialog->m_Status == PDOPS_PAUSED);
    CHECK(Repaints(IDC_OP_PAUSE) == 1);
    CHECK(Repaints(IDC_OP_GRAPH) == 1);
    Send(WM_COMMAND, IDC_OP_PAUSE, 0);

    ResetCounters();
    Send(WM_COMMAND, IDC_OP_DETAILS, 0);
    CHECK(!Dialog->m_Expanded);
    CHECK(Fake(Control(IDC_OP_GRAPH))->Invalidations == 1);
    Send(WM_COMMAND, IDC_OP_DETAILS, 0);

    ResetCounters();
    Dialog->m_Mode = PDM_PREFLIGHT;
    Dialog->Refresh();
    ResetCounters();
    Dialog->Refresh();
    CHECK(Fake(Control(IDC_OP_GRAPH))->Invalidations == 1);
    CHECK(AllRepaints() == 1);
    Dialog->m_Mode = PDM_RUN;

    static FAKE_TASKBAR Taskbar;
    Dialog->m_Taskbar.p = &Taskbar;
    Dialog->Refresh();
    Now += 5000;
    Send(WM_TIMER, 1, 0);
    CHECK(TaskbarStates != 0);
    CHECK(TaskbarValues != 0);

    ResetCounters();
    Now += 100;
    Send(WM_TIMER, 1, 0);
    Send(WM_TIMER, 1, 0);
    CHECK(TextReads == 0);
    CHECK(Measures == 0);
    CHECK(TaskbarStates == 0);
    CHECK(TaskbarValues == 0);
    CHECK(AllRepaints() == 0);

    ResetCounters();
    Dialog->m_Points = 3000;
    Send(WM_TIMER, 1, 0);
    CHECK(!wcscmp(Fake(Control(IDC_OP_PERCENT))->Text, L"75% complete"));
    CHECK(TaskbarValues == 1);
    CHECK(TaskbarStates == 0);

    ResetCounters();
    Dialog->m_Status = PDOPS_PAUSED;
    Send(WM_TIMER, 1, 0);
    CHECK(!wcscmp(Fake(Control(IDC_OP_PERCENT))->Text, L"Paused"));
    CHECK(TaskbarStates == 1);
    Dialog->m_Status = PDOPS_RUNNING;
    Send(WM_TIMER, 1, 0);

    ResetCounters();
    Now += 1000;
    Send(WM_TIMER, 1, 0);
    CHECK(TaskbarStates == 1);
    CHECK(TaskbarValues == 1);
    CHECK(TextReads == 0);

    Now += 600000;
    Send(WM_TIMER, 1, 0);
    CHECK(wcsstr(Fake(Control(IDC_OP_TIME))->Text, L" min") != NULL);
    CHECK(wcscmp(Fake(Control(IDC_OP_TIME))->Text, L"Time remaining: 0 min"));

    Dialog->m_Expanded = FALSE;
    Dialog->Layout();
    Dialog->Refresh();
    ResetCounters();
    UINT History = Dialog->m_HistoryNext;
    Now += 300;
    Send(WM_TIMER, 1, 0);
    CHECK(Dialog->m_HistoryNext != History);
    CHECK(Repaints(IDC_OP_GRAPH) == 0);
    Dialog->m_Expanded = TRUE;
    Dialog->Layout();
    CHECK(Fake(Control(IDC_OP_LOCATION))->Rect.right - Fake(Control(IDC_OP_LOCATION))->Rect.left == 496);
    Send(WM_TIMER, 1, 0);
    CHECK(Fake(Control(IDC_OP_LOCATION))->Rect.right - Fake(Control(IDC_OP_LOCATION))->Rect.left < 496);
    Dialog->m_Taskbar.p = NULL;

    PaintControl(IDC_OP_GRAPH);
    CHECK(MemoryDraws != 0);
    CHECK(ScreenDraws == 0);
    CHECK(ScreenBlits == 1);

    PaintControl(IDC_OP_DETAILS);
    CHECK(MemoryDraws != 0);
    CHECK(ScreenDraws == 0);
    CHECK(ScreenBlits == 1);

    FailMemoryDc = TRUE;
    PaintControl(IDC_OP_GRAPH);
    CHECK(ScreenDraws != 0);
    CHECK(ScreenBlits == 0);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
