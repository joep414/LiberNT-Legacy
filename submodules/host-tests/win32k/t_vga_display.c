/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The VGA display driver shows on an emulated planar VGA what the engine drew
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>

#define __IOACCESS_H
static VOID WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value);
static VOID WRITE_REGISTER_UCHAR(PUCHAR Register, UCHAR Value);

#include "subsystems/win/win32k/drivers/displays/vga/vgaddi.c"
#include "subsystems/win/win32k/drivers/displays/framebuf/driver.c"
#include "subsystems/win/win32k/drivers/displays/framebuf/enable.c"
#include "subsystems/win/win32k/drivers/displays/framebuf/escape.c"
#include "subsystems/win/win32k/drivers/displays/framebuf/pointer.c"
#include "subsystems/win/win32k/drivers/displays/framebuf/shadow.c"
#include "subsystems/win/win32k/drivers/displays/framebuf/shadow_hooks.c"
#include <hostcheck.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 640
#define HEIGHT 480
#define STRIDE 80
#define ENGINE ((HDEV)0x1234)
#define MINIPORT ((HANDLE)0x5678)

static UCHAR Planes[4][STRIDE * HEIGHT];
static UCHAR Window[STRIDE * HEIGHT];
static UCHAR Sequencer[8], Graphics[16], SequencerIndex, GraphicsIndex;
static ULONG Writes, ModeSets, Resets, Maps, Allocations, Surfaces;
static ULONG FailIoctl, FailSurface, Bpp;
static UCHAR Dac[16][3];
static DHPDEV Pdev;
static HPALETTE Palette;
static ULONG PaletteBits[16];

static VOID WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value)
{
    switch ((ULONG_PTR)Port)
    {
        case 0x3C4: SequencerIndex = Value; break;
        case 0x3C5: Sequencer[SequencerIndex] = Value; break;
        case 0x3CE: GraphicsIndex = Value; break;
        case 0x3CF: Graphics[GraphicsIndex] = Value; break;
        default: HOST_CHECK_MSG(FALSE, "port %p", Port);
    }
}

static VOID WRITE_REGISTER_UCHAR(PUCHAR Register, UCHAR Value)
{
    ULONG Offset = (ULONG)(Register - Window), i;

    if (Offset >= sizeof(Window) || Graphics[1] || Graphics[3] || Graphics[5] || Graphics[8] != 0xFF)
    {
        HOST_CHECK_MSG(FALSE, "write at %u with registers %x %x %x %x", (unsigned)Offset, Graphics[1], Graphics[3],
                       Graphics[5], Graphics[8]);
        return;
    }
    for (i = 0; i < 4; i++)
    {
        if (Sequencer[2] & (1 << i))
            Planes[i][Offset] = Value;
    }
    Writes++;
}

DWORD APIENTRY EngDeviceIoControl(HANDLE hDevice, DWORD Code, LPVOID In, DWORD InLength, LPVOID Out, DWORD OutLength,
                                  LPDWORD Returned)
{
    PVIDEO_MODE_INFORMATION Mode = Out;
    PVIDEO_CLUT Clut = In;
    ULONG i;

    HOST_CHECK(hDevice == MINIPORT);
    if (Code == FailIoctl)
        return ERROR_INVALID_FUNCTION;
    switch (Code)
    {
        case IOCTL_VIDEO_QUERY_CURRENT_MODE:
            HOST_CHECK(OutLength >= sizeof(*Mode));
            memset(Mode, 0, sizeof(*Mode));
            Mode->Length = sizeof(*Mode);
            Mode->ModeIndex = 2;
            Mode->VisScreenWidth = WIDTH;
            Mode->VisScreenHeight = HEIGHT;
            Mode->ScreenStride = STRIDE;
            Mode->NumberOfPlanes = Bpp;
            Mode->BitsPerPlane = 1;
            Mode->Frequency = 60;
            Mode->NumberRedBits = Mode->NumberGreenBits = Mode->NumberBlueBits = 6;
            Mode->AttributeFlags = VIDEO_MODE_GRAPHICS | VIDEO_MODE_COLOR;
            break;
        case IOCTL_VIDEO_SET_CURRENT_MODE:
            HOST_CHECK(((PVIDEO_MODE)In)->RequestedMode == 2);
            memset(Planes, 0xA5, sizeof(Planes));
            Graphics[5] = 2;
            ModeSets++;
            break;
        case IOCTL_VIDEO_SET_COLOR_REGISTERS:
            HOST_CHECK(Clut->FirstEntry == 0 && Clut->NumEntries == 16);
            HOST_CHECK(InLength >= FIELD_OFFSET(VIDEO_CLUT, LookupTable) + 16 * sizeof(ULONG));
            for (i = 0; i < 16; i++)
            {
                Dac[i][0] = Clut->LookupTable[i].RgbArray.Red;
                Dac[i][1] = Clut->LookupTable[i].RgbArray.Green;
                Dac[i][2] = Clut->LookupTable[i].RgbArray.Blue;
            }
            break;
        case IOCTL_VIDEO_MAP_VIDEO_MEMORY:
            ((PVIDEO_MEMORY_INFORMATION)Out)->FrameBufferBase = Window;
            Maps++;
            break;
        case IOCTL_VIDEO_UNMAP_VIDEO_MEMORY:
            HOST_CHECK(((PVIDEO_MEMORY)In)->RequestedVirtualAddress == Window);
            Maps--;
            break;
        case IOCTL_VIDEO_RESET_DEVICE:
            Resets++;
            break;
        default:
            HOST_CHECK_MSG(FALSE, "ioctl %x", (unsigned)Code);
            return ERROR_INVALID_FUNCTION;
    }
    return NO_ERROR;
}

PVOID APIENTRY EngAllocMem(ULONG Flags, ULONG Size, ULONG Tag)
{
    Allocations++;
    return calloc(1, Size);
}

VOID APIENTRY EngFreeMem(PVOID Mem)
{
    Allocations--;
    free(Mem);
}

HPALETTE APIENTRY EngCreatePalette(ULONG Mode, ULONG Count, ULONG *Colors, FLONG Red, FLONG Green, FLONG Blue)
{
    HOST_CHECK(Mode == PAL_INDEXED && Count == 16);
    memcpy(PaletteBits, Colors, sizeof(PaletteBits));
    return Palette = (HPALETTE)0x77;
}

BOOL APIENTRY EngDeletePalette(HPALETTE Handle)
{
    HOST_CHECK(Handle == Palette);
    Palette = NULL;
    return TRUE;
}

static SURFOBJ *NewSurface(SIZEL Size, ULONG Format)
{
    SURFOBJ *pso;

    if (FailSurface && --FailSurface == 0)
        return NULL;
    pso = calloc(1, sizeof(*pso));
    pso->sizlBitmap = Size;
    pso->iBitmapFormat = Format;
    Surfaces++;
    return pso;
}

HBITMAP APIENTRY EngCreateBitmap(SIZEL Size, LONG Width, ULONG Format, ULONG Flags, PVOID Bits)
{
    SURFOBJ *pso = NewSurface(Size, Format);

    HOST_CHECK(Format == BMF_4BPP && (Flags & BMF_TOPDOWN) && Bits == NULL);
    if (pso == NULL)
        return NULL;
    pso->iType = STYPE_BITMAP;
    pso->lDelta = ((Size.cx * 4 + 31) & ~31) / 8;
    pso->pvBits = pso->pvScan0 = calloc(Size.cy, pso->lDelta);
    return (HBITMAP)pso;
}

HSURF APIENTRY EngCreateDeviceSurface(DHSURF dhsurf, SIZEL Size, ULONG Format)
{
    SURFOBJ *pso = NewSurface(Size, Format);

    if (pso == NULL)
        return NULL;
    pso->iType = STYPE_DEVICE;
    pso->dhsurf = dhsurf;
    return (HSURF)pso;
}

BOOL APIENTRY EngAssociateSurface(HSURF hsurf, HDEV hdev, FLONG Hooks)
{
    HOST_CHECK(hdev == ENGINE && Hooks == 0);
    return TRUE;
}

BOOL APIENTRY EngModifySurface(HSURF hsurf, HDEV hdev, FLONG Hooks, FLONG Flags, DHSURF dhsurf, PVOID Scan0, LONG Delta,
                               PVOID Reserved)
{
    SURFOBJ *pso = (SURFOBJ *)hsurf;

    HOST_CHECK(hdev == ENGINE && (Hooks & HOOK_SYNCHRONIZE) && (Hooks & HOOK_BITBLT));
    pso->dhsurf = dhsurf;
    pso->dhpdev = Pdev;
    pso->pvScan0 = Scan0;
    pso->lDelta = Delta;
    return TRUE;
}

SURFOBJ *APIENTRY EngLockSurface(HSURF hsurf) { return (SURFOBJ *)hsurf; }
VOID APIENTRY EngUnlockSurface(SURFOBJ *pso) { HOST_CHECK(pso != NULL); }

BOOL APIENTRY EngDeleteSurface(HSURF hsurf)
{
    SURFOBJ *pso = (SURFOBJ *)hsurf;

    if (pso->pvBits)
        free(pso->pvBits);
    free(pso);
    Surfaces--;
    return TRUE;
}

static VOID PutPixel(SURFOBJ *pso, LONG x, LONG y, UCHAR Color)
{
    PUCHAR Byte = (PUCHAR)pso->pvScan0 + y * pso->lDelta + x / 2;

    *Byte = (x & 1) ? (*Byte & 0xF0) | Color : (*Byte & 0x0F) | (Color << 4);
}

static UCHAR GetPixel4(SURFOBJ *pso, LONG x, LONG y)
{
    UCHAR Byte = ((PUCHAR)pso->pvScan0)[y * pso->lDelta + x / 2];

    return (x & 1) ? Byte & 0x0F : Byte >> 4;
}

BOOL APIENTRY EngBitBlt(SURFOBJ *Trg, SURFOBJ *Src, SURFOBJ *Mask, CLIPOBJ *Clip, XLATEOBJ *Xlate, RECTL *Rect,
                        POINTL *SrcPoint, POINTL *MaskPoint, BRUSHOBJ *Brush, POINTL *BrushPoint, ROP4 Rop4)
{
    LONG x, y;

    HOST_CHECK(Trg == ((PPDEV)Pdev)->psoShadow);
    for (y = max(Rect->top, 0); y < min(Rect->bottom, HEIGHT); y++)
    {
        for (x = max(Rect->left, 0); x < min(Rect->right, WIDTH); x++)
        {
            if (Clip && (x < Clip->rclBounds.left || x >= Clip->rclBounds.right || y < Clip->rclBounds.top ||
                         y >= Clip->rclBounds.bottom))
                continue;
            PutPixel(Trg, x, y, (UCHAR)(rand() & 15));
        }
    }
    return TRUE;
}

BOOL APIENTRY EngCopyBits(SURFOBJ *d, SURFOBJ *s, CLIPOBJ *c, XLATEOBJ *x, RECTL *r, POINTL *p) { return FALSE; }
BOOL APIENTRY EngLineTo(SURFOBJ *d, CLIPOBJ *c, BRUSHOBJ *b, LONG x1, LONG y1, LONG x2, LONG y2, RECTL *r, MIX m) { return FALSE; }
BOOL APIENTRY EngPaint(SURFOBJ *d, CLIPOBJ *c, BRUSHOBJ *b, POINTL *p, MIX m) { return FALSE; }
BOOL APIENTRY EngStretchBlt(SURFOBJ *d, SURFOBJ *s, SURFOBJ *m, CLIPOBJ *c, XLATEOBJ *x, COLORADJUSTMENT *a, POINTL *h,
                            RECTL *rd, RECTL *rs, POINTL *pm, ULONG i) { return FALSE; }
BOOL APIENTRY EngStretchBltROP(SURFOBJ *d, SURFOBJ *s, SURFOBJ *m, CLIPOBJ *c, XLATEOBJ *x, COLORADJUSTMENT *a, POINTL *h,
                               RECTL *rd, RECTL *rs, POINTL *pm, ULONG i, BRUSHOBJ *b, DWORD r) { return FALSE; }
BOOL APIENTRY EngAlphaBlend(SURFOBJ *d, SURFOBJ *s, CLIPOBJ *c, XLATEOBJ *x, RECTL *rd, RECTL *rs, BLENDOBJ *b) { return FALSE; }
BOOL APIENTRY EngTransparentBlt(SURFOBJ *d, SURFOBJ *s, CLIPOBJ *c, XLATEOBJ *x, RECTL *rd, RECTL *rs, ULONG t, ULONG r) { return FALSE; }
BOOL APIENTRY EngGradientFill(SURFOBJ *d, CLIPOBJ *c, XLATEOBJ *x, TRIVERTEX *v, ULONG nv, PVOID m, ULONG nm, RECTL *r,
                              POINTL *p, ULONG u) { return FALSE; }

static ULONG WrongPixels(VOID)
{
    SURFOBJ *Shadow = ((PPDEV)Pdev)->psoShadow;
    ULONG x, y, i, Color, Wrong = 0;

    for (y = 0; y < HEIGHT; y++)
    {
        for (x = 0; x < WIDTH; x++)
        {
            for (i = Color = 0; i < 4; i++)
                Color |= ((Planes[i][y * STRIDE + x / 8] >> (7 - x % 8)) & 1) << i;
            Wrong += Color != GetPixel4(Shadow, x, y);
        }
    }
    return Wrong;
}

static VOID Draw(SURFOBJ *pso, LONG Left, LONG Top, LONG Right, LONG Bottom, CLIPOBJ *Clip, ULONG MaxBytes)
{
    RECTL Rect = {Left, Top, Right, Bottom};
    ULONG Before = Writes, Wrong;

    HOST_CHECK(DrvBitBlt(pso, NULL, NULL, Clip, NULL, &Rect, NULL, NULL, NULL, NULL, 0xF0F0));
    Wrong = WrongPixels();
    HOST_CHECK_MSG(Wrong == 0, "%u wrong pixels after (%d,%d)-(%d,%d)", (unsigned)Wrong, (int)Left, (int)Top, (int)Right,
                   (int)Bottom);
    HOST_CHECK_MSG(Writes - Before == MaxBytes * 4, "%u writes", (unsigned)(Writes - Before));
}

int main(void)
{
    DRVENABLEDATA Enable;
    DEVMODEW DevMode = {{0}}, Listed;
    GDIINFO Gdi;
    DEVINFO Info;
    CLIPOBJ Clip = {0};
    SURFOBJ *pso;
    RECTL Rect = {3, 5, 13, 9};
    PUCHAR Entry;
    LONG Left, Width;
    ULONG i;

    HOST_CHECK(DrvEnableDriver(DDI_DRIVER_VERSION_NT5, sizeof(Enable), &Enable));

    Bpp = 1;
    HOST_CHECK(DrvGetModes(MINIPORT, 0, NULL) == 0);
    HOST_CHECK(FrameBufferEnablePDEV(&DevMode, NULL, 0, NULL, sizeof(Gdi), (PULONG)&Gdi, sizeof(Info), &Info, ENGINE, NULL,
                                     MINIPORT) == NULL);
    Bpp = 4;
    HOST_CHECK(DrvGetModes(MINIPORT, 0, NULL) == sizeof(DEVMODEW));
    HOST_CHECK(DrvGetModes(MINIPORT, sizeof(DEVMODEW) - 1, &Listed) == 0);
    HOST_CHECK(DrvGetModes(MINIPORT, sizeof(DEVMODEW), &Listed) == sizeof(DEVMODEW));
    HOST_CHECK(Listed.dmPelsWidth == WIDTH && Listed.dmPelsHeight == HEIGHT && Listed.dmBitsPerPel == 4);

    DevMode.dmPelsWidth = 800;
    HOST_CHECK(FrameBufferEnablePDEV(&DevMode, NULL, 0, NULL, sizeof(Gdi), (PULONG)&Gdi, sizeof(Info), &Info, ENGINE, NULL,
                                     MINIPORT) == NULL);
    HOST_CHECK(Allocations == 0);

    Pdev = FrameBufferEnablePDEV(&Listed, NULL, 0, NULL, sizeof(Gdi), (PULONG)&Gdi, sizeof(Info), &Info, ENGINE, NULL,
                                 MINIPORT);
    HOST_CHECK(Pdev != NULL);
    HOST_CHECK(Gdi.cBitsPixel * Gdi.cPlanes == 4 && Gdi.ulNumColors == 16 && Info.iDitherFormat == BMF_4BPP);
    HOST_CHECK(Info.hpalDefault == Palette && (Info.flGraphicsCaps & GCAPS_PALMANAGED) == 0);
    DrvCompletePDEV(Pdev, ENGINE);

    FailIoctl = IOCTL_VIDEO_SET_CURRENT_MODE;
    HOST_CHECK(DrvEnableSurface(Pdev) == NULL);
    FailIoctl = IOCTL_VIDEO_MAP_VIDEO_MEMORY;
    HOST_CHECK(DrvEnableSurface(Pdev) == NULL);
    FailIoctl = 0;
    for (i = 1; i <= 2; i++)
    {
        FailSurface = i;
        HOST_CHECK(DrvEnableSurface(Pdev) == NULL);
        HOST_CHECK(Surfaces == 0 && Maps == 0);
    }
    FailSurface = 0;

    pso = (SURFOBJ *)DrvEnableSurface(Pdev);
    HOST_CHECK(pso != NULL && Maps == 1 && Surfaces == 2);
    HOST_CHECK(WrongPixels() == 0);
    for (i = 0; i < 16; i++)
    {
        Entry = (PUCHAR)&PaletteBits[i];
        HOST_CHECK(Dac[i][0] == Entry[0] >> 2 && Dac[i][1] == Entry[1] >> 2 && Dac[i][2] == Entry[2] >> 2);
    }

    Draw(pso, 0, 0, WIDTH, HEIGHT, NULL, STRIDE * HEIGHT);
    for (Left = 0; Left < 9; Left++)
    {
        for (Width = 1; Width < 19; Width++)
            Draw(pso, Left, 10, Left + Width, 12, NULL, 2 * ((Left + Width + 7) / 8 - Left / 8));
    }
    Draw(pso, 633, 470, 700, 500, NULL, 10);
    Draw(pso, -20, -20, 3, 2, NULL, 2);
    Draw(pso, 20, 20, 20, 30, NULL, 0);

    Clip.iDComplexity = DC_RECT;
    Clip.rclBounds = (RECTL){17, 40, 23, 43};
    Draw(pso, 0, 30, WIDTH, 60, &Clip, 3);
    Clip.rclBounds = (RECTL){17, 100, 23, 103};
    Draw(pso, 0, 30, WIDTH, 60, &Clip, 0);

    for (Left = Rect.left; Left < Rect.right; Left++)
        PutPixel(pso, Left, 6, 9);
    DrvSynchronizeSurface(pso, &Rect, DSS_FLUSH_EVENT);
    HOST_CHECK(WrongPixels() == 0);

    HOST_CHECK(DrvAssertMode(Pdev, FALSE) && Resets == 1);
    memset(Planes, 0xFF, sizeof(Planes));
    HOST_CHECK(DrvAssertMode(Pdev, TRUE));
    HOST_CHECK(WrongPixels() == 0);
    FailIoctl = IOCTL_VIDEO_SET_CURRENT_MODE;
    HOST_CHECK(!DrvAssertMode(Pdev, TRUE));
    FailIoctl = 0;

    DrvDisableSurface(Pdev);
    HOST_CHECK(Surfaces == 0 && Maps == 0);
    DrvDisablePDEV(Pdev);
    HOST_CHECK(Allocations == 0 && Palette == NULL);

    return HOST_CHECK_DONE();
}
