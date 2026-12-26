/*
 * PROJECT:     LiberNT Terminal unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that Terminal repaints only the cursor for a blink and only the hot item for a hover
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "terminal.h"
#include <apitest.h>
#include "../apprepaint/skipcontrast.h"

static bool UpdateBox(HWND window, RECT *box)
{
    return GetUpdateRect(window, box, FALSE) != FALSE;
}

static void KeyState(int key, bool down)
{
    BYTE keys[256];

    GetKeyboardState(keys);
    keys[key] = down ? 0x80 : 0;
    SetKeyboardState(keys);
}

static std::vector<ULONG> Capture(HWND window)
{
    RECT client;
    HDC hdc = GetDC(window), memory = CreateCompatibleDC(hdc);
    BITMAPINFO info = {};
    void *bits = NULL;
    HBITMAP bitmap;
    HGDIOBJ old;

    GetClientRect(window, &client);
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = client.right;
    info.bmiHeader.biHeight = -client.bottom;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    bitmap = CreateDIBSection(hdc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    old = SelectObject(memory, bitmap);
    BitBlt(memory, 0, 0, client.right, client.bottom, hdc, 0, 0, SRCCOPY);
    GdiFlush();
    std::vector<ULONG> pixels((ULONG *)bits, (ULONG *)bits + client.right * client.bottom);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(window, hdc);
    return pixels;
}

static void CheckPicture(HWND window, const char *name)
{
    std::vector<ULONG> partial, whole;
    int different = 0;

    UpdateWindow(window);
    partial = Capture(window);
    InvalidateRect(window, NULL, FALSE);
    UpdateWindow(window);
    whole = Capture(window);
    for (size_t i = 0; i < whole.size(); i++)
        different += ((partial[i] ^ whole[i]) & 0xFFFFFF) != 0;
    ok(different == 0, "%s: %d pixels differ from a whole repaint\n", name, different);
}

static void CheckBlink()
{
    TerminalWindow owner;
    TermView view(&owner);
    Profile profile;
    Tab tab;
    RECT box, client;
    HWND window;

    profile.Padding = 8;
    profile.CursorBlink = true;
    tab.Term.reset(new Session(1, profile, 40, 10));
    tab.Term->Screen().Write("one\r\ntwo\r\nthree", 15);
    window = view.Create(GetDesktopWindow());
    ok(window != NULL, "no view\n");
    if (!window)
        return;
    view.ApplyFont(96);
    view.SetTab(&tab);
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 500, 300, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    GetClientRect(window, &client);

    SendMessageW(window, WM_SETFOCUS, 0, 0);
    UpdateWindow(window);
    ValidateRect(window, NULL);
    SendMessageW(window, WM_TIMER, 1, 0);
    ok(UpdateBox(window, &box), "a blink did not repaint the cursor\n");
    ok(box.left == 8 + 5 * view.CellSize().cx && box.top == 8 + 2 * view.CellSize().cy &&
       box.right == box.left + view.CellSize().cx && box.bottom == box.top + view.CellSize().cy,
       "a blink repainted %s\n", wine_dbgstr_rect(&box));
    CheckPicture(window, "blink");
    SendMessageW(window, WM_KILLFOCUS, 0, 0);
    ok(UpdateBox(window, &box), "losing the focus did not repaint the cursor\n");
    ok(box.bottom - box.top == view.CellSize().cy, "losing the focus repainted %s\n", wine_dbgstr_rect(&box));
    CheckPicture(window, "focus");

    profile.CursorBlink = false;
    tab.Term->SetProfile(profile);
    SendMessageW(window, WM_SETFOCUS, 0, 0);
    ValidateRect(window, NULL);
    SendMessageW(window, WM_TIMER, 1, 0);
    ok(!UpdateBox(window, &box), "a steady cursor repainted %s\n", wine_dbgstr_rect(&box));
    DestroyWindow(window);
}

static int CheckHover(HWND window, int left, int right, const char *name)
{
    RECT box, client;
    int hits = 0;

    GetClientRect(window, &client);
    UpdateWindow(window);
    for (int y = 0; y < client.bottom; y += 16)
    {
        for (int x = left; x < right; x += 48)
        {
            SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
            if (!UpdateBox(window, &box))
                continue;
            if (!hits++)
                CheckPicture(window, name);
            ok(!EqualRect(&box, &client), "%s: a hover at %d,%d repainted everything\n", name, x, y);
            UpdateWindow(window);
        }
    }
    SendMessageW(window, WM_MOUSELEAVE, 0, 0);
    CheckPicture(window, name);
    return hits;
}

static void CheckSettings()
{
    HWND frame, page;
    int hits = 0;

    ShowSettings(NULL);
    frame = FindWindowW(L"LiberNT.TerminalSettings", NULL);
    ok(frame != NULL, "no settings window\n");
    if (!frame)
        return;
    page = FindWindowExW(frame, NULL, L"LiberNT.TerminalSettingsPage", NULL);
    ok(page != NULL, "no settings page\n");
    ok(CheckHover(frame, 40, 41, "rail") != 0, "no rail item reacted to the mouse\n");
    for (int section = 0; section < 5; section++)
    {
        RECT client;
        MSG next = { page, WM_KEYDOWN, VK_TAB };

        GetClientRect(page, &client);
        hits += CheckHover(page, 24, client.right, "page");
        KeyState(VK_CONTROL, true);
        SettingsPreTranslate(&next);
        KeyState(VK_CONTROL, false);
    }
    ok(hits != 0, "no page item reacted to the mouse\n");
    DestroyWindow(frame);
}

START_TEST(Repaint)
{
    SkipContrast();
    g_Instance = GetModuleHandleW(NULL);
    g_Settings = SettingsStore::Defaults();
    ok(ShellFrame::Startup(), "Startup failed\n");
    CheckBlink();
    CheckSettings();
}
