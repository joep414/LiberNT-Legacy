/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a folder view does not fill the background of its labels again after erasing itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <commctrl.h>
#include <shellutils.h>

typedef BOOL (WINAPI *EXT_TEXT_OUT)(HDC, INT, INT, UINT, LPCRECT, LPCWSTR, UINT, CONST INT *);

static EXT_TEXT_OUT g_ExtTextOut;
static UINT g_Fills;

static LRESULT CALLBACK
HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

class CHostBrowser : public IShellBrowser
{
public:
    HWND m_hwnd;

    CHostBrowser() : m_hwnd(NULL)
    {
        WNDCLASSW wc = { 0 };
        wc.lpfnWndProc = HostWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"FolderViewLabelFillHost";
        RegisterClassW(&wc);
        m_hwnd = CreateWindowExW(0, wc.lpszClassName, L"host", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                 0, 0, 400, 300, NULL, NULL, wc.hInstance, NULL);
    }

    ~CHostBrowser()
    {
        if (m_hwnd)
            DestroyWindow(m_hwnd);
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IOleWindow) || IsEqualIID(riid, IID_IShellBrowser))
        {
            *ppv = static_cast<IShellBrowser *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP GetWindow(HWND *phwnd) override { *phwnd = m_hwnd; return S_OK; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP InsertMenusSB(HMENU, LPOLEMENUGROUPWIDTHS) override { return E_NOTIMPL; }
    STDMETHODIMP SetMenuSB(HMENU, HOLEMENU, HWND) override { return E_NOTIMPL; }
    STDMETHODIMP RemoveMenusSB(HMENU) override { return E_NOTIMPL; }
    STDMETHODIMP SetStatusTextSB(LPCOLESTR) override { return E_NOTIMPL; }
    STDMETHODIMP EnableModelessSB(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP TranslateAcceleratorSB(MSG *, WORD) override { return E_NOTIMPL; }
    STDMETHODIMP BrowseObject(PCUIDLIST_RELATIVE, UINT) override { return E_NOTIMPL; }
    STDMETHODIMP GetViewStateStream(DWORD, IStream **) override { return E_NOTIMPL; }
    STDMETHODIMP GetControlWindow(UINT, HWND *) override { return E_NOTIMPL; }
    STDMETHODIMP SendControlMsg(UINT, UINT, WPARAM, LPARAM, LRESULT *) override { return E_NOTIMPL; }
    STDMETHODIMP QueryActiveShellView(IShellView **) override { return E_NOTIMPL; }
    STDMETHODIMP OnViewWindowActive(IShellView *) override { return E_NOTIMPL; }
    STDMETHODIMP SetToolbarItems(LPTBBUTTONSB, UINT, UINT) override { return E_NOTIMPL; }
};

static BOOL WINAPI
HookExtTextOut(HDC hdc, INT x, INT y, UINT Options, LPCRECT Box, LPCWSTR Text, UINT Length, CONST INT *Dx)
{
    if ((Options & ETO_OPAQUE) && !Length)
        g_Fills++;
    return g_ExtTextOut(hdc, x, y, Options, Box, Text, Length, Dx);
}

static UINT
PatchImport(HMODULE Module, PVOID Old, PVOID New)
{
    PBYTE Base = (PBYTE)Module;
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    UINT Count = 0;

    if (!Directory->VirtualAddress)
        return 0;
    for (PIMAGE_IMPORT_DESCRIPTOR Import = (PIMAGE_IMPORT_DESCRIPTOR)(Base + Directory->VirtualAddress); Import->Name; Import++)
    {
        for (PVOID *Thunk = (PVOID *)(Base + Import->FirstThunk); *Thunk; Thunk++)
        {
            DWORD Protection;

            if (*Thunk != Old || !VirtualProtect(Thunk, sizeof(*Thunk), PAGE_READWRITE, &Protection))
                continue;
            *Thunk = New;
            VirtualProtect(Thunk, sizeof(*Thunk), Protection, &Protection);
            Count++;
        }
    }
    return Count;
}

static VOID
RunMessages(VOID)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

static VOID
ReadPixels(HWND List, DWORD *Pixels, INT Width, INT Height)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), Width, -Height, 1, 32, BI_RGB } };
    HDC Screen = GetDC(List), Memory = CreateCompatibleDC(Screen);
    PVOID Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);

    ok(BitBlt(Memory, 0, 0, Width, Height, Screen, 0, 0, SRCCOPY), "BitBlt failed\n");
    GdiFlush();
    if (Bits)
        CopyMemory(Pixels, Bits, Width * Height * sizeof(DWORD));
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(List, Screen);
}

static UINT
CountDifferences(const DWORD *First, const DWORD *Second, INT Count)
{
    UINT Differences = 0;

    for (INT i = 0; i < Count; i++)
        Differences += (First[i] ^ Second[i]) & 0xFFFFFF ? 1 : 0;
    return Differences;
}

static VOID
CheckView(IShellView *ShellView, HWND List, UINT Mode)
{
    const INT Width = 260, Height = 150;
    CHeapPtr<DWORD, CLocalAllocator> First, Second;
    HMODULE Module = NULL;
    UINT Dark = 0;

    g_Fills = 0;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)GetClassLongPtrW(List, GCLP_WNDPROC), &Module);
    ok(Module != NULL, "No module for the list view\n");
    if (!Module || !First.AllocateBytes(Width * Height * sizeof(DWORD)) || !Second.AllocateBytes(Width * Height * sizeof(DWORD)))
        return;
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    ReadPixels(List, First, Width, Height);
    for (INT i = 0; i < Width * Height; i++)
        Dark += (First[i] & 0xFFFFFF) != (First[Width * Height - 1] & 0xFFFFFF);
    ok(Dark != 0, "Mode %u: the view is empty\n", Mode);

    ok(PatchImport(Module, (PVOID)g_ExtTextOut, (PVOID)HookExtTextOut) != 0, "The fills cannot be counted\n");
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    PatchImport(Module, (PVOID)HookExtTextOut, (PVOID)g_ExtTextOut);
    ok(g_Fills == 0, "Mode %u: %u labels were filled after the view was erased\n", Mode, g_Fills);
    ReadPixels(List, Second, Width, Height);
    ok(CountDifferences(First, Second, Width * Height) == 0, "Mode %u: a repaint changed %u pixels\n", Mode,
       CountDifferences(First, Second, Width * Height));

    ok_hex(ShellView->Refresh(), S_OK);
    RunMessages();
    UpdateWindow(List);
    ReadPixels(List, Second, Width, Height);
    ok(CountDifferences(First, Second, Width * Height) == 0, "Mode %u: a refresh changed %u pixels\n", Mode,
       CountDifferences(First, Second, Width * Height));
}

START_TEST(FolderViewLabelFill)
{
    static const UINT Modes[] = { FVM_DETAILS, FVM_LIST, FVM_ICON };
    WCHAR Dir[MAX_PATH];
    CComPtr<IShellFolder> Desktop, Folder;
    PIDLIST_RELATIVE Pidl = NULL;
    RECT rc = { 0, 0, 300, 200 };
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    g_ExtTextOut = (EXT_TEXT_OUT)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "ExtTextOutW");
    GetWindowsDirectoryW(Dir, _countof(Dir));
    {
        CHostBrowser Browser;

        SetWindowPos(Browser.m_hwnd, HWND_TOPMOST, 0, 0, 400, 300, SWP_NOACTIVATE);
        ok_hex(SHGetDesktopFolder(&Desktop), S_OK);
        ok_hex(Desktop->ParseDisplayName(NULL, NULL, Dir, NULL, &Pidl, NULL), S_OK);
        if (Pidl)
            ok_hex(Desktop->BindToObject(Pidl, NULL, IID_PPV_ARG(IShellFolder, &Folder)), S_OK);
        for (UINT i = 0; Folder && i < _countof(Modes); i++)
        {
            CComPtr<IShellView> ShellView;
            FOLDERSETTINGS Settings = { Modes[i], 0 };
            HWND View = NULL, List;

            hr = Folder->CreateViewObject(Browser.m_hwnd, IID_PPV_ARG(IShellView, &ShellView));
            ok_hex(hr, S_OK);
            if (SUCCEEDED(hr))
                hr = ShellView->CreateViewWindow(NULL, &Settings, &Browser, &rc, &View);
            ok_hex(hr, S_OK);
            if (!View)
                continue;
            RunMessages();
            List = FindWindowExW(View, NULL, WC_LISTVIEWW, NULL);
            if (List)
                CheckView(ShellView, List, Modes[i]);
            else
                skip("The view has no list view control\n");
            ShellView->DestroyViewWindow();
        }
        Folder.Release();
        Desktop.Release();
    }
    ILFree(Pidl);
    CoUninitialize();
}
