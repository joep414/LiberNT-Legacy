/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that moving a window does not lay out its caption buttons again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>

typedef int (WINAPI *MUL_DIV)(int, int, int);

static MUL_DIV pMulDiv;
static UINT Layouts;

/* Every caption button that is laid out has its width scaled */
static int WINAPI
HookMulDiv(int Number, int Numerator, int Denominator)
{
    Layouts++;
    return pMulDiv(Number, Numerator, Denominator);
}

static UINT
PatchImport(HMODULE Module, PVOID Old, PVOID New)
{
    PBYTE Base = (PBYTE)Module;
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PIMAGE_IMPORT_DESCRIPTOR Import;
    PVOID *Thunk;
    DWORD Protection;
    UINT Count = 0;

    for (Import = (PIMAGE_IMPORT_DESCRIPTOR)(Base + Directory->VirtualAddress); Import->Name; Import++)
    {
        for (Thunk = (PVOID *)(Base + Import->FirstThunk); *Thunk; Thunk++)
        {
            if (*Thunk != Old || !VirtualProtect(Thunk, sizeof(*Thunk), PAGE_READWRITE, &Protection))
                continue;
            *Thunk = New;
            VirtualProtect(Thunk, sizeof(*Thunk), Protection, &Protection);
            Count++;
        }
    }
    return Count;
}

static LRESULT CloseButtonHit(HWND Window)
{
    TITLEBARINFOEX Info = { sizeof(Info) };
    const RECT *Close = &Info.rgrect[5];

    SendMessageW(Window, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info);
    return SendMessageW(Window, WM_NCHITTEST, 0,
                        MAKELPARAM((Close->left + Close->right) / 2, (Close->top + Close->bottom) / 2));
}

START_TEST(CaptionButtonsMove)
{
    WNDCLASSW Class = { 0 };
    HMODULE Uxtheme = GetModuleHandleW(L"uxtheme.dll");
    HWND Window;
    UINT i;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"CaptionButtonsMove";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_NOACTIVATE, Class.lpszClassName, L"Move", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 300, 200,
                             NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    UpdateWindow(Window);

    pMulDiv = (MUL_DIV)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "MulDiv");
    if (!IsAppThemed() || !PatchImport(Uxtheme, pMulDiv, HookMulDiv))
    {
        skip("The caption buttons are not laid out by the theme\n");
        DestroyWindow(Window);
        return;
    }

    ok(CloseButtonHit(Window) == HTCLOSE, "No close button before the move\n");

    Layouts = 0;
    ok(SetWindowPos(Window, NULL, 40, 40, 320, 210, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW), "SetWindowPos failed\n");
    ok(Layouts != 0, "A new size did not lay out the caption buttons\n");
    ok(CloseButtonHit(Window) == HTCLOSE, "No close button after the resize\n");

    for (i = 1; i <= 3; i++)
    {
        Layouts = 0;
        ok(SetWindowPos(Window, NULL, 40 + i * 5, 40 + i * 7, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW),
           "SetWindowPos failed\n");
        ok(Layouts == 0, "Move %u scaled %u caption button sizes\n", i, Layouts);
        ok(CloseButtonHit(Window) == HTCLOSE, "No close button after move %u\n", i);
    }

    SetWindowLongW(Window, GWL_STYLE, GetWindowLongW(Window, GWL_STYLE) & ~(WS_MINIMIZEBOX | WS_MAXIMIZEBOX));
    ok(SetWindowPos(Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED),
       "SetWindowPos failed\n");
    ok(CloseButtonHit(Window) == HTCLOSE, "No close button after the frame changed\n");
    PatchImport(Uxtheme, HookMulDiv, pMulDiv);
    DestroyWindow(Window);
}
