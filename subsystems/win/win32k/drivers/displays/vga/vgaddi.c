/*
 * PROJECT:     LiberNT VGA display driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     640x480 16 color planar screen behind the framebuffer driver's shadow surface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../framebuf/framebuf.h"
#include <ioaccess.h>

#define VGA_COLORS 16
#define VGA_PLANES 4

#define SEQUENCER_INDEX ((PUCHAR)0x3C4)
#define SEQUENCER_DATA ((PUCHAR)0x3C5)
#define GRAPHICS_INDEX ((PUCHAR)0x3CE)
#define GRAPHICS_DATA ((PUCHAR)0x3CF)

#define SEQUENCER_MAP_MASK 2
#define GRAPHICS_ENABLE_SET_RESET 1
#define GRAPHICS_DATA_ROTATE 3
#define GRAPHICS_MODE 5
#define GRAPHICS_BIT_MASK 8

static const PALETTEENTRY VgaPalette[VGA_COLORS] =
{
    {0x00, 0x00, 0x00, 0}, {0x80, 0x00, 0x00, 0}, {0x00, 0x80, 0x00, 0}, {0x80, 0x80, 0x00, 0},
    {0x00, 0x00, 0x80, 0}, {0x80, 0x00, 0x80, 0}, {0x00, 0x80, 0x80, 0}, {0x80, 0x80, 0x80, 0},
    {0xC0, 0xC0, 0xC0, 0}, {0xFF, 0x00, 0x00, 0}, {0x00, 0xFF, 0x00, 0}, {0xFF, 0xFF, 0x00, 0},
    {0x00, 0x00, 0xFF, 0}, {0xFF, 0x00, 0xFF, 0}, {0x00, 0xFF, 0xFF, 0}, {0xFF, 0xFF, 0xFF, 0},
};

static const LOGFONTW SystemFont = {16, 7, 0, 0, 700, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    DEFAULT_QUALITY, VARIABLE_PITCH | FF_DONTCARE, L"System"};
static const LOGFONTW VariableFont = {12, 9, 0, 0, 400, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_STROKE_PRECIS,
                                      PROOF_QUALITY, VARIABLE_PITCH | FF_DONTCARE, L"MS Sans Serif"};
static const LOGFONTW FixedFont = {12, 9, 0, 0, 400, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_STROKE_PRECIS,
                                   PROOF_QUALITY, FIXED_PITCH | FF_DONTCARE, L"Courier"};

static VOID VgaWriteGraphics(UCHAR Index, UCHAR Value)
{
    WRITE_PORT_UCHAR(GRAPHICS_INDEX, Index);
    WRITE_PORT_UCHAR(GRAPHICS_DATA, Value);
}

static VOID VgaWriteMapMask(UCHAR Mask)
{
    WRITE_PORT_UCHAR(SEQUENCER_INDEX, SEQUENCER_MAP_MASK);
    WRITE_PORT_UCHAR(SEQUENCER_DATA, Mask);
}

static UCHAR VgaPlaneByte(const UCHAR *Pixels, ULONG Plane)
{
    UCHAR Bits, Result = 0;
    ULONG i;

    for (i = 0; i < 4; i++)
    {
        Bits = (Pixels[i] >> Plane) & 0x11;
        Result = (Result << 2) | (((Bits >> 3) | Bits) & 3);
    }
    return Result;
}

static VOID VgaFlushRect(PPDEV ppdev, const RECTL *prcl)
{
    ULONG Left = prcl->left / 8, Right = (prcl->right + 7) / 8, Plane, x;
    const UCHAR *Source;
    PUCHAR Target;
    LONG y;

    VgaWriteGraphics(GRAPHICS_ENABLE_SET_RESET, 0);
    VgaWriteGraphics(GRAPHICS_DATA_ROTATE, 0);
    VgaWriteGraphics(GRAPHICS_MODE, 0);
    VgaWriteGraphics(GRAPHICS_BIT_MASK, 0xFF);
    for (Plane = 0; Plane < VGA_PLANES; Plane++)
    {
        VgaWriteMapMask((UCHAR)(1 << Plane));
        for (y = prcl->top; y < prcl->bottom; y++)
        {
            Source = ppdev->ShadowPtr + y * ppdev->psoShadow->lDelta;
            Target = (PUCHAR)ppdev->ScreenPtr + y * ppdev->ScreenDelta;
            for (x = Left; x < Right; x++)
                WRITE_REGISTER_UCHAR(Target + x, VgaPlaneByte(Source + x * 4, Plane));
        }
    }
    VgaWriteMapMask((1 << VGA_PLANES) - 1);
}

static VOID VgaFlushScreen(PPDEV ppdev)
{
    RECTL Screen = {0, 0, ppdev->ScreenWidth, ppdev->ScreenHeight};

    VgaFlushRect(ppdev, &Screen);
}

static VOID APIENTRY VgaPublish(SURFOBJ *pso, const RECTL *prcl, CLIPOBJ *pco, FRAMEBUF_SHADOW_OPERATION Operation)
{
    PPDEV ppdev = (PPDEV)pso->dhpdev;
    RECTL Rect;

    Rect.left = max(min(prcl->left, prcl->right), 0);
    Rect.top = max(min(prcl->top, prcl->bottom), 0);
    Rect.right = min(max(prcl->left, prcl->right), (LONG)ppdev->ScreenWidth);
    Rect.bottom = min(max(prcl->top, prcl->bottom), (LONG)ppdev->ScreenHeight);
    if (pco != NULL && pco->iDComplexity != DC_TRIVIAL)
    {
        Rect.left = max(Rect.left, pco->rclBounds.left);
        Rect.top = max(Rect.top, pco->rclBounds.top);
        Rect.right = min(Rect.right, pco->rclBounds.right);
        Rect.bottom = min(Rect.bottom, pco->rclBounds.bottom);
    }
    if (Rect.left < Rect.right && Rect.top < Rect.bottom)
        VgaFlushRect(ppdev, &Rect);
}

static BOOL VgaQueryMode(HANDLE hDriver, PVIDEO_MODE_INFORMATION Mode)
{
    ULONG Returned;

    if (EngDeviceIoControl(hDriver, IOCTL_VIDEO_QUERY_CURRENT_MODE, NULL, 0, Mode, sizeof(*Mode), &Returned))
        return FALSE;
    return Mode->NumberOfPlanes == VGA_PLANES && Mode->BitsPerPlane == 1 &&
           (Mode->AttributeFlags & VIDEO_MODE_GRAPHICS) != 0;
}

BOOL IntInitScreenInfo(PPDEV ppdev, LPDEVMODEW pDevMode, PGDIINFO pGdiInfo, PDEVINFO pDevInfo)
{
    VIDEO_MODE_INFORMATION Mode;

    if (!VgaQueryMode(ppdev->hDriver, &Mode))
        return FALSE;

    if ((pDevMode->dmPelsWidth != 0 && pDevMode->dmPelsWidth != Mode.VisScreenWidth) ||
        (pDevMode->dmPelsHeight != 0 && pDevMode->dmPelsHeight != Mode.VisScreenHeight) ||
        (pDevMode->dmBitsPerPel != 0 && pDevMode->dmBitsPerPel != VGA_PLANES))
    {
        return FALSE;
    }

    ppdev->ModeIndex = Mode.ModeIndex;
    ppdev->ScreenWidth = Mode.VisScreenWidth;
    ppdev->ScreenHeight = Mode.VisScreenHeight;
    ppdev->ScreenDelta = Mode.ScreenStride;
    ppdev->BitsPerPixel = VGA_PLANES;
    ppdev->ShadowPublish = VgaPublish;

    RtlZeroMemory(pGdiInfo, sizeof(*pGdiInfo));
    pGdiInfo->ulVersion = GDI_DRIVER_VERSION;
    pGdiInfo->ulTechnology = DT_RASDISPLAY;
    pGdiInfo->ulHorzSize = Mode.XMillimeter;
    pGdiInfo->ulVertSize = Mode.YMillimeter;
    pGdiInfo->ulHorzRes = Mode.VisScreenWidth;
    pGdiInfo->ulVertRes = Mode.VisScreenHeight;
    pGdiInfo->ulPanningHorzRes = Mode.VisScreenWidth;
    pGdiInfo->ulPanningVertRes = Mode.VisScreenHeight;
    pGdiInfo->cBitsPixel = VGA_PLANES;
    pGdiInfo->cPlanes = 1;
    pGdiInfo->ulNumColors = VGA_COLORS;
    pGdiInfo->ulVRefresh = Mode.Frequency;
    pGdiInfo->ulBltAlignment = 8;
    pGdiInfo->ulLogPixelsX = 96;
    pGdiInfo->ulLogPixelsY = 96;
    pGdiInfo->flTextCaps = TC_RA_ABLE;
    pGdiInfo->ulDACRed = Mode.NumberRedBits;
    pGdiInfo->ulDACGreen = Mode.NumberGreenBits;
    pGdiInfo->ulDACBlue = Mode.NumberBlueBits;
    pGdiInfo->ulAspectX = 0x24;
    pGdiInfo->ulAspectY = 0x24;
    pGdiInfo->ulAspectXY = 0x33;
    pGdiInfo->xStyleStep = 1;
    pGdiInfo->yStyleStep = 1;
    pGdiInfo->denStyleStep = 3;
    pGdiInfo->ciDevice.Red.x = 6700;
    pGdiInfo->ciDevice.Red.y = 3300;
    pGdiInfo->ciDevice.Green.x = 2100;
    pGdiInfo->ciDevice.Green.y = 7100;
    pGdiInfo->ciDevice.Blue.x = 1400;
    pGdiInfo->ciDevice.Blue.y = 800;
    pGdiInfo->ciDevice.AlignmentWhite.x = 3127;
    pGdiInfo->ciDevice.AlignmentWhite.y = 3290;
    pGdiInfo->ciDevice.RedGamma = 20000;
    pGdiInfo->ciDevice.GreenGamma = 20000;
    pGdiInfo->ciDevice.BlueGamma = 20000;
    pGdiInfo->ulPrimaryOrder = PRIMARY_ORDER_CBA;
    pGdiInfo->ulHTPatternSize = HT_PATSIZE_4x4_M;
    pGdiInfo->ulHTOutputFormat = HT_FORMAT_4BPP_IRGB;
    pGdiInfo->flHTFlags = HT_FLAG_ADDITIVE_PRIMS;

    RtlZeroMemory(pDevInfo, sizeof(*pDevInfo));
    pDevInfo->lfDefaultFont = SystemFont;
    pDevInfo->lfAnsiVarFont = VariableFont;
    pDevInfo->lfAnsiFixFont = FixedFont;
    pDevInfo->iDitherFormat = BMF_4BPP;
    pDevInfo->flGraphicsCaps2 = GCAPS2_SYNCFLUSH;
    ppdev->PaletteShift = (BYTE)(8 - Mode.NumberRedBits);
    return TRUE;
}

BOOL IntInitDefaultPalette(PPDEV ppdev, PDEVINFO pDevInfo)
{
    ppdev->DefaultPalette = EngCreatePalette(PAL_INDEXED, VGA_COLORS, (PULONG)VgaPalette, 0, 0, 0);
    pDevInfo->hpalDefault = ppdev->DefaultPalette;
    return ppdev->DefaultPalette != NULL;
}

static BOOL VgaSetMode(PPDEV ppdev)
{
    UCHAR Buffer[FIELD_OFFSET(VIDEO_CLUT, LookupTable) + VGA_COLORS * sizeof(ULONG)];
    PVIDEO_CLUT Clut = (PVIDEO_CLUT)Buffer;
    ULONG Returned, i;

    if (EngDeviceIoControl(ppdev->hDriver, IOCTL_VIDEO_SET_CURRENT_MODE, &ppdev->ModeIndex, sizeof(ULONG), NULL, 0,
                           &Returned))
    {
        return FALSE;
    }

    Clut->FirstEntry = 0;
    Clut->NumEntries = VGA_COLORS;
    for (i = 0; i < VGA_COLORS; i++)
    {
        Clut->LookupTable[i].RgbArray.Red = VgaPalette[i].peRed >> ppdev->PaletteShift;
        Clut->LookupTable[i].RgbArray.Green = VgaPalette[i].peGreen >> ppdev->PaletteShift;
        Clut->LookupTable[i].RgbArray.Blue = VgaPalette[i].peBlue >> ppdev->PaletteShift;
        Clut->LookupTable[i].RgbArray.Unused = 0;
    }
    return !EngDeviceIoControl(ppdev->hDriver, IOCTL_VIDEO_SET_COLOR_REGISTERS, Clut, sizeof(Buffer), NULL, 0,
                               &Returned);
}

ULONG APIENTRY DrvGetModes(IN HANDLE hDriver, IN ULONG cjSize, OUT DEVMODEW *pdm)
{
    VIDEO_MODE_INFORMATION Mode;

    if (!VgaQueryMode(hDriver, &Mode))
        return 0;
    if (pdm == NULL)
        return sizeof(DEVMODEW);
    if (cjSize < sizeof(DEVMODEW))
        return 0;

    RtlZeroMemory(pdm, sizeof(*pdm));
    memcpy(pdm->dmDeviceName, L"vga", sizeof(L"vga"));
    pdm->dmSpecVersion = DM_SPECVERSION;
    pdm->dmDriverVersion = DM_SPECVERSION;
    pdm->dmSize = sizeof(DEVMODEW);
    pdm->dmBitsPerPel = VGA_PLANES;
    pdm->dmPelsWidth = Mode.VisScreenWidth;
    pdm->dmPelsHeight = Mode.VisScreenHeight;
    pdm->dmDisplayFrequency = Mode.Frequency;
    pdm->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_DISPLAYFLAGS;
    return sizeof(DEVMODEW);
}

BOOL APIENTRY DrvSetPalette(IN DHPDEV dhpdev, IN PALOBJ *ppalo, IN FLONG fl, IN ULONG iStart, IN ULONG cColors)
{
    return FALSE;
}

HSURF APIENTRY DrvEnableSurface(IN DHPDEV dhpdev)
{
    PPDEV ppdev = (PPDEV)dhpdev;
    SIZEL Size = {ppdev->ScreenWidth, ppdev->ScreenHeight};
    VIDEO_MEMORY Memory = {NULL};
    VIDEO_MEMORY_INFORMATION Mapped;
    ULONG Returned;

    if (!VgaSetMode(ppdev) ||
        EngDeviceIoControl(ppdev->hDriver, IOCTL_VIDEO_MAP_VIDEO_MEMORY, &Memory, sizeof(Memory), &Mapped,
                           sizeof(Mapped), &Returned))
    {
        return NULL;
    }
    ppdev->ScreenPtr = Mapped.FrameBufferBase;
    ppdev->iDitherFormat = BMF_4BPP;

    ppdev->hSurfShadow = (HSURF)EngCreateBitmap(Size, 0, BMF_4BPP, BMF_TOPDOWN, NULL);
    if (ppdev->hSurfShadow != NULL && EngAssociateSurface(ppdev->hSurfShadow, ppdev->hDevEng, 0))
        ppdev->psoShadow = EngLockSurface(ppdev->hSurfShadow);
    if (ppdev->psoShadow != NULL)
    {
        ppdev->ShadowPtr = ppdev->psoShadow->pvScan0;
        ppdev->ShadowActive = TRUE;
        ppdev->hSurfEng = EngCreateDeviceSurface((DHSURF)ppdev, Size, BMF_4BPP);
    }
    if (ppdev->hSurfEng != NULL &&
        EngModifySurface(ppdev->hSurfEng, ppdev->hDevEng,
                         HOOK_BITBLT | HOOK_COPYBITS | HOOK_LINETO | HOOK_PAINT | HOOK_STRETCHBLT |
                             HOOK_STRETCHBLTROP | HOOK_ALPHABLEND | HOOK_TRANSPARENTBLT | HOOK_GRADIENTFILL |
                             HOOK_SYNCHRONIZE,
                         0, (DHSURF)ppdev, ppdev->ShadowPtr, ppdev->psoShadow->lDelta, NULL))
    {
        VgaFlushScreen(ppdev);
        return ppdev->hSurfEng;
    }

    DrvDisableSurface(dhpdev);
    return NULL;
}

VOID APIENTRY DrvDisableSurface(IN DHPDEV dhpdev)
{
    PPDEV ppdev = (PPDEV)dhpdev;
    VIDEO_MEMORY Memory = {ppdev->ScreenPtr};
    ULONG Returned;

    if (ppdev->hSurfEng != NULL)
        EngDeleteSurface(ppdev->hSurfEng);
    ppdev->hSurfEng = NULL;
    ppdev->ShadowActive = FALSE;
    ppdev->ShadowBatchActive = FALSE;
    ppdev->ShadowPtr = NULL;
    if (ppdev->psoShadow != NULL)
        EngUnlockSurface(ppdev->psoShadow);
    ppdev->psoShadow = NULL;
    if (ppdev->hSurfShadow != NULL)
        EngDeleteSurface(ppdev->hSurfShadow);
    ppdev->hSurfShadow = NULL;

    EngDeviceIoControl(ppdev->hDriver, IOCTL_VIDEO_UNMAP_VIDEO_MEMORY, &Memory, sizeof(Memory), NULL, 0, &Returned);
    ppdev->ScreenPtr = NULL;
}

BOOL APIENTRY DrvAssertMode(IN DHPDEV dhpdev, IN BOOL bEnable)
{
    PPDEV ppdev = (PPDEV)dhpdev;
    ULONG Returned;

    if (!bEnable)
        return !EngDeviceIoControl(ppdev->hDriver, IOCTL_VIDEO_RESET_DEVICE, NULL, 0, NULL, 0, &Returned);

    if (!VgaSetMode(ppdev))
        return FALSE;
    if (ppdev->ShadowActive)
        VgaFlushScreen(ppdev);
    return TRUE;
}
