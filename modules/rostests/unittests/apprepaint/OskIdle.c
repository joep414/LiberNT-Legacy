/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that the On-Screen Keyboard leaves its keys alone while nothing changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>
#include <precomp.h>

static LONG g_Texts, g_Layouts;

static BOOL WINAPI
TestSetWindowText(HWND hwnd, LPCWSTR text)
{
    g_Texts++;
    return SetWindowTextW(hwnd, text);
}

static HKL WINAPI
TestActivateKeyboardLayout(HKL hkl, UINT flags)
{
    g_Layouts++;
    return ActivateKeyboardLayout(hkl, flags);
}

#define SetWindowTextW TestSetWindowText
#define ActivateKeyboardLayout TestActivateKeyboardLayout
#define wWinMain OskMain
#include <main.c>
#undef wWinMain
#undef ActivateKeyboardLayout
#undef SetWindowTextW

static HWND
FindKey(INT scancode)
{
    INT i;

    for (i = 0; i < Globals.Keyboard->KeyCount; i++)
    {
        if ((Globals.Keyboard->Keys[i].scancode & SCANCODE_MASK) == scancode)
            return Globals.hKeys[i];
    }
    return NULL;
}

START_TEST(OskIdle)
{
    BYTE Keys[256] = { 0 };
    WCHAR Text[16], Expected[3];
    HWND hwndKey;
    LONG Count;
    INT Length;

    Globals.hInstance = GetModuleHandleW(NULL);
    Globals.bIsEnhancedKeyboard = TRUE;
    Globals.hMainWnd = CreateWindowExW(WS_EX_NOACTIVATE, L"Static", NULL, WS_POPUP, 0, 0, 800, 300, NULL, NULL,
                                       Globals.hInstance, NULL);
    if (!Globals.hMainWnd)
    {
        skip("no window\n");
        return;
    }
    SetKeyboardState(Keys);
    ok(OSK_SetKeys(SETKEYS_INIT) == 0, "no keys\n");

    OSK_Timer();
    g_Texts = g_Layouts = 0;
    OSK_Timer();
    Count = g_Texts;
    ok(Count == 0, "%ld texts set by a tick that changed nothing\n", Count);
    Count = g_Layouts;
    ok(Count == 0, "%ld layouts activated by a tick that changed nothing\n", Count);

    Keys[VK_SHIFT] = Keys[VK_LSHIFT] = 0x80;
    SetKeyboardState(Keys);
    OSK_SetKeys(SETKEYS_LANG);
    ok(g_Texts > 0, "Shift changed no key\n");
    hwndKey = FindKey(0x10);
    Length = ToUnicode(MapVirtualKeyW(0x10, MAPVK_VSC_TO_VK), 0x10, Keys, Expected, 2, 0);
    ok(Length == 1, "ToUnicode returned %d\n", Length);
    Expected[1] = 0;
    GetWindowTextW(hwndKey, Text, _countof(Text));
    ok(!wcscmp(Text, Expected), "the key shows %S, not %S\n", Text, Expected);
    g_Texts = 0;
    OSK_SetKeys(SETKEYS_LANG);
    Count = g_Texts;
    ok(Count == 0, "%ld texts set again\n", Count);

    ZeroMemory(Keys, sizeof(Keys));
    SetKeyboardState(Keys);
    OSK_SetKeys(SETKEYS_LANG);
    ok(g_Texts > 0, "releasing Shift changed no key\n");
    DestroyWindow(Globals.hMainWnd);
}

const struct test winetest_testlist[] =
{
    { "OskIdle", func_OskIdle },
    { 0, 0 }
};
