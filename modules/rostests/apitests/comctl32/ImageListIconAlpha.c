/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An icon with alpha and an opaque mask stays transparent in an image list at every color depth
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

#define SIZE 16

static HICON create_glyph(void)
{
    static const BYTE opaque[SIZE * 2];
    BITMAPINFO info = { { sizeof(info.bmiHeader), SIZE, -SIZE, 1, 32, BI_RGB } };
    ICONINFO icon = { TRUE };
    DWORD *bits;
    HICON result = NULL;
    UINT i;

    icon.hbmColor = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    icon.hbmMask = CreateBitmap(SIZE, SIZE, 1, 1, opaque);
    ok(icon.hbmColor && icon.hbmMask, "No bitmaps\n");
    if (icon.hbmColor && icon.hbmMask)
    {
        for (i = 0; i < SIZE * SIZE; i++)
            bits[i] = i % SIZE < 4 ? 0xff0000ff : i % SIZE < 8 ? 0x800000ff : 0;
        result = CreateIconIndirect(&icon);
    }
    DeleteObject(icon.hbmColor);
    DeleteObject(icon.hbmMask);
    return result;
}

static void check_pixel(HDC dc, int x, COLORREF expected, UINT bpp, const char *how)
{
    COLORREF color = GetPixel(dc, x, 8);

    ok(abs(GetRValue(color) - GetRValue(expected)) <= 8 && abs(GetGValue(color) - GetGValue(expected)) <= 8 &&
       abs(GetBValue(color) - GetBValue(expected)) <= 8,
       "%u bpp, %s, x %d: got %06lx, expected %06lx\n", bpp, how, x, color, expected);
}

static void test_draw(UINT bpp)
{
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, SIZE, SIZE), old = SelectObject(dc, bitmap);
    RECT rc = { 0, 0, SIZE, SIZE };
    HIMAGELIST list = ImageList_Create(SIZE, SIZE, ILC_COLOR32, 1, 0);
    HICON icon = create_glyph();
    UINT i;

    ok(GetDeviceCaps(screen, BITSPIXEL) == bpp, "%d bpp\n", GetDeviceCaps(screen, BITSPIXEL));
    ReleaseDC(NULL, screen);
    ok(icon != NULL, "No icon\n");
    ok(ImageList_AddIcon(list, icon) == 0, "The icon was not added\n");
    for (i = 0; i < 2; i++)
    {
        const char *how = i ? "DrawIconEx" : "ImageList_Draw";

        FillRect(dc, &rc, GetStockObject(WHITE_BRUSH));
        ok(i ? DrawIconEx(dc, 0, 0, icon, SIZE, SIZE, 0, NULL, DI_NORMAL) : ImageList_Draw(list, 0, dc, 0, 0, ILD_NORMAL),
           "%s failed\n", how);
        check_pixel(dc, 1, RGB(0, 0, 255), bpp, how);
        check_pixel(dc, 5, RGB(127, 127, 255), bpp, how);
        check_pixel(dc, 12, RGB(255, 255, 255), bpp, how);
    }
    DestroyIcon(icon);
    ImageList_Destroy(list);
    DeleteObject(SelectObject(dc, old));
    DeleteDC(dc);
}

START_TEST(ImageListIconAlpha)
{
    static const UINT depths[] = { 32, 16 };
    DEVMODEW mode = { .dmSize = sizeof(mode) };
    UINT i;

    if (!EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &mode))
    {
        skip("No display mode\n");
        return;
    }
    mode.dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT;
    for (i = 0; i < ARRAY_SIZE(depths); i++)
    {
        mode.dmBitsPerPel = depths[i];
        if (ChangeDisplaySettingsExW(NULL, &mode, NULL, 0, NULL) != DISP_CHANGE_SUCCESSFUL)
        {
            skip("No %u bpp mode\n", depths[i]);
            continue;
        }
        test_draw(depths[i]);
    }
    ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
}
