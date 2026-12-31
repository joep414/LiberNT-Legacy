/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for changing the format of a surface with SetSurfaceDesc
 */

#include <wine/test.h>
#include <ddraw.h>

#define WIDTH 64
#define HEIGHT 32

static void InitDesc(DDSURFACEDESC *Desc, DWORD Bits, void *Memory)
{
    memset(Desc, 0, sizeof(*Desc));
    Desc->dwSize = sizeof(*Desc);
    Desc->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    Desc->dwWidth = WIDTH;
    Desc->dwHeight = HEIGHT;
    Desc->ddpfPixelFormat.dwSize = sizeof(Desc->ddpfPixelFormat);
    Desc->ddpfPixelFormat.dwFlags = DDPF_RGB;
    Desc->ddpfPixelFormat.dwRGBBitCount = Bits;
    if (Bits == 8)
    {
        Desc->ddpfPixelFormat.dwFlags |= DDPF_PALETTEINDEXED8;
    }
    else
    {
        Desc->ddpfPixelFormat.dwRBitMask = 0x00ff0000;
        Desc->ddpfPixelFormat.dwGBitMask = 0x0000ff00;
        Desc->ddpfPixelFormat.dwBBitMask = 0x000000ff;
    }

    if (Memory)
    {
        Desc->dwFlags |= DDSD_PITCH | DDSD_LPSURFACE;
        Desc->lPitch = WIDTH * Bits / 8;
        Desc->lpSurface = Memory;
    }
    else
    {
        Desc->dwFlags |= DDSD_CAPS;
        Desc->ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
    }
}

static void CheckLock(IDirectDrawSurface3 *Surface, DWORD Bits, void *Memory)
{
    DDSURFACEDESC Desc;
    HRESULT hr;

    memset(&Desc, 0, sizeof(Desc));
    Desc.dwSize = sizeof(Desc);
    hr = IDirectDrawSurface3_Lock(Surface, NULL, &Desc, DDLOCK_WAIT, NULL);
    ok(hr == DD_OK, "Lock returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    ok(Desc.lpSurface == Memory, "Got %p, expected %p\n", Desc.lpSurface, Memory);
    ok(Desc.lPitch == (LONG)(WIDTH * Bits / 8), "Got pitch %ld\n", Desc.lPitch);
    ok(Desc.ddpfPixelFormat.dwRGBBitCount == Bits, "Got %lu bits\n", Desc.ddpfPixelFormat.dwRGBBitCount);
    hr = IDirectDrawSurface3_Unlock(Surface, NULL);
    ok(hr == DD_OK, "Unlock returned 0x%08lx\n", hr);
}

START_TEST(SetSurfaceDesc)
{
    static BYTE Memory8[2][WIDTH * HEIGHT];
    static DWORD Memory32[WIDTH * HEIGHT];
    IDirectDrawSurface *Surface1, *Target1;
    IDirectDrawSurface3 *Surface, *Target;
    PALETTEENTRY Entries[256];
    IDirectDrawPalette *Palette;
    DDSURFACEDESC Desc;
    IDirectDraw *DDraw;
    COLORREF Color;
    HRESULT hr;
    ULONG Refs;
    UINT i;
    HDC hdc;

    hr = DirectDrawCreate(NULL, &DDraw, NULL);
    if (FAILED(hr))
    {
        skip("DirectDrawCreate returned 0x%08lx\n", hr);
        return;
    }
    hr = IDirectDraw_SetCooperativeLevel(DDraw, NULL, DDSCL_NORMAL);
    ok(hr == DD_OK, "SetCooperativeLevel returned 0x%08lx\n", hr);

    for (i = 0; i < 256; ++i)
    {
        Entries[i].peRed = i;
        Entries[i].peGreen = 255 - i;
        Entries[i].peBlue = i / 2;
        Entries[i].peFlags = 0;
    }
    hr = IDirectDraw_CreatePalette(DDraw, DDPCAPS_8BIT | DDPCAPS_ALLOW256, Entries, &Palette, NULL);
    ok(hr == DD_OK, "CreatePalette returned 0x%08lx\n", hr);

    /* A surface that is able to hold a render target copy at first */
    InitDesc(&Desc, 32, NULL);
    hr = IDirectDraw_CreateSurface(DDraw, &Desc, &Surface1, NULL);
    ok(hr == DD_OK, "CreateSurface returned 0x%08lx\n", hr);
    hr = IDirectDrawSurface_QueryInterface(Surface1, &IID_IDirectDrawSurface3, (void **)&Surface);
    ok(hr == DD_OK, "QueryInterface returned 0x%08lx\n", hr);
    IDirectDrawSurface_Release(Surface1);

    /* Media players turn it into a palettized surface on their own memory */
    for (i = 0; i < WIDTH * HEIGHT; ++i)
        Memory8[0][i] = (BYTE)(i * 7);
    InitDesc(&Desc, 8, Memory8[0]);
    hr = IDirectDrawSurface3_SetSurfaceDesc(Surface, &Desc, 0);
    ok(hr == DD_OK, "SetSurfaceDesc returned 0x%08lx\n", hr);
    CheckLock(Surface, 8, Memory8[0]);

    hr = IDirectDrawSurface3_SetPalette(Surface, Palette);
    ok(hr == DD_OK, "SetPalette returned 0x%08lx\n", hr);
    hr = IDirectDrawSurface3_GetDC(Surface, &hdc);
    ok(hr == DD_OK, "GetDC returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        Color = GetPixel(hdc, 10, 0);
        ok(Color == RGB(70, 185, 35), "Got color 0x%06lx\n", Color);
        hr = IDirectDrawSurface3_ReleaseDC(Surface, hdc);
        ok(hr == DD_OK, "ReleaseDC returned 0x%08lx\n", hr);
    }

    /* Other memory, the same format */
    memset(Memory8[1], 0x55, sizeof(Memory8[1]));
    InitDesc(&Desc, 8, Memory8[1]);
    hr = IDirectDrawSurface3_SetSurfaceDesc(Surface, &Desc, 0);
    ok(hr == DD_OK, "SetSurfaceDesc returned 0x%08lx\n", hr);
    CheckLock(Surface, 8, Memory8[1]);

    InitDesc(&Desc, 8, NULL);
    hr = IDirectDraw_CreateSurface(DDraw, &Desc, &Target1, NULL);
    ok(hr == DD_OK, "CreateSurface returned 0x%08lx\n", hr);
    hr = IDirectDrawSurface_QueryInterface(Target1, &IID_IDirectDrawSurface3, (void **)&Target);
    ok(hr == DD_OK, "QueryInterface returned 0x%08lx\n", hr);
    IDirectDrawSurface_Release(Target1);
    hr = IDirectDrawSurface3_Blt(Target, NULL, Surface, NULL, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "Blt returned 0x%08lx\n", hr);
    memset(&Desc, 0, sizeof(Desc));
    Desc.dwSize = sizeof(Desc);
    hr = IDirectDrawSurface3_Lock(Target, NULL, &Desc, DDLOCK_WAIT, NULL);
    ok(hr == DD_OK, "Lock returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(!memcmp(Desc.lpSurface, Memory8[1], WIDTH), "The pixels were not copied\n");
        IDirectDrawSurface3_Unlock(Target, NULL);
    }
    Refs = IDirectDrawSurface3_Release(Target);
    ok(Refs == 0, "Got %lu references\n", Refs);

    /* And back */
    InitDesc(&Desc, 32, Memory32);
    hr = IDirectDrawSurface3_SetSurfaceDesc(Surface, &Desc, 0);
    ok(hr == DD_OK, "SetSurfaceDesc returned 0x%08lx\n", hr);
    CheckLock(Surface, 32, Memory32);

    Refs = IDirectDrawSurface3_Release(Surface);
    ok(Refs == 0, "Got %lu references\n", Refs);
    Refs = IDirectDrawPalette_Release(Palette);
    ok(Refs == 0, "Got %lu palette references\n", Refs);
    Refs = IDirectDraw_Release(DDraw);
    ok(Refs == 0, "Got %lu ddraw references\n", Refs);
}
