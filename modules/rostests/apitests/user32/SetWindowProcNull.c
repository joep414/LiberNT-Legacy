/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a NULL window procedure puts back the one of the window class
 */

#include "precomp.h"

#define SUBCLASS_RESULT 0x1234

static LRESULT CALLBACK ClassProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static LRESULT CALLBACK SubclassProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return SUBCLASS_RESULT;
}

static void Test_Class(PCWSTR ClassName, BOOL Ansi)
{
    LONG_PTR (WINAPI *Set)(HWND, INT, LONG_PTR) = Ansi ? (PVOID)SetWindowLongPtrA : (PVOID)SetWindowLongPtrW;
    LONG_PTR Original, Previous;
    DWORD Error;
    HWND hWnd;

    hWnd = CreateWindowExW(0, ClassName, L"", WS_POPUP, 0, 0, 50, 50,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "%S: no window\n", ClassName);
    if (!hWnd)
        return;

    /* The first pass can return a handle that stands for the procedure in the other character set */
    Set(hWnd, GWLP_WNDPROC, (LONG_PTR)SubclassProc);
    Set(hWnd, GWLP_WNDPROC, 0);
    Original = Set(hWnd, GWLP_WNDPROC, (LONG_PTR)SubclassProc);
    ok(Original != 0 && Original != (LONG_PTR)SubclassProc,
       "%S: the class procedure is not back, got %p\n", ClassName, (PVOID)Original);
    ok(SendMessageW(hWnd, WM_USER + 5, 0, 0) == SUBCLASS_RESULT, "%S: not subclassed\n", ClassName);

    SetLastError(0xdeadbeef);
    Previous = Set(hWnd, GWLP_WNDPROC, 0);
    Error = GetLastError();
    ok(Previous == (LONG_PTR)SubclassProc, "%S: previous procedure %p\n", ClassName, (PVOID)Previous);
    ok(Error == 0xdeadbeef, "%S: error %lu\n", ClassName, Error);
    ok(SendMessageW(hWnd, WM_USER + 5, 0, 0) != SUBCLASS_RESULT, "%S: still subclassed\n", ClassName);
    ok(IsWindowUnicode(hWnd) == !Ansi, "%S: wrong character set\n", ClassName);

    Previous = Set(hWnd, GWLP_WNDPROC, (LONG_PTR)SubclassProc);
    ok(Previous == Original, "%S: got %p, expected %p\n", ClassName, (PVOID)Previous, (PVOID)Original);

    Set(hWnd, GWLP_WNDPROC, 0);
    DestroyWindow(hWnd);
}

START_TEST(SetWindowProcNull)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = ClassProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"SetWindowProcNull";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed\n");

    Test_Class(L"SetWindowProcNull", FALSE);
    Test_Class(L"SetWindowProcNull", TRUE);
    Test_Class(L"Static", FALSE);
    Test_Class(L"Static", TRUE);
    Test_Class(L"Button", FALSE);
    Test_Class(L"Edit", FALSE);
    Test_Class(L"ListBox", FALSE);
    Test_Class(L"#32770", FALSE);

    UnregisterClassW(L"SetWindowProcNull", Class.hInstance);
}
