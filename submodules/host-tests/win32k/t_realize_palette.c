/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Realized and animated palettes reach the colors of a 256-color display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/ntgdi/palette.c"
#include "subsystems/win/win32k/gdi/eng/xlateobj.c"
#include <hostrt.h>

typedef struct _TEST_PALETTE
{
    PALETTE Palette;
    PALETTEENTRY Colors[256];
} TEST_PALETTE;

static PDEVOBJ Device;
static SURFACE Screen;
static TEST_PALETTE ScreenPalette, Logical, Other, Third, Default;
static TEXTOBJ Font;
static DC Dc;
static ULONG Locked, Sets, First, Count, Allocations, Live, Releases;
static PALETTEENTRY Clut[256];
HGDIOBJ StockObjects[NB_STOCK_OBJECTS];

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE hsem) { HOST_CHECK(hsem == Device.hsemDevLock && Locked++ == 0); }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE hsem) { HOST_CHECK(hsem == Device.hsemDevLock && --Locked == 0); }
BOOL APIENTRY EngIsSemaphoreOwnedByCurrentThread(HSEMAPHORE hsem) { return hsem == Device.hsemDevLock && Locked != 0; }
VOID APIENTRY EngSetLastError(ULONG iError) { }
PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ hobj, UCHAR objt) { return objt == GDIObjType_DC_TYPE ? &Dc : NULL; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) { HOST_CHECK(Locked == 0); }
PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ hObj, DWORD ObjectType) { return ObjectType == GDI_OBJECT_TYPE_PALETTE ? hObj : NULL; }
VOID NTAPI GDIOBJ_vDereferenceObject(POBJ pobj) { }
HANDLE APIENTRY NtGdiGetStockObject(INT iObject) { return iObject == DEFAULT_PALETTE ? &Default : NULL; }
PPDEVOBJ NTAPI EngpGetPDEV(PUNICODE_STRING pustrDevice) { return &Device; }

VOID NTAPI
PDEVOBJ_vRelease(PPDEVOBJ ppdev)
{
    HOST_CHECK(ppdev == &Device && Locked == 0);
    Releases++;
}

PVOID APIENTRY
EngAllocMem(ULONG fl, ULONG cjMemSize, ULONG ulTag)
{
    Allocations++;
    Live++;
    return calloc(1, cjMemSize);
}

VOID APIENTRY
EngFreeMem(PVOID pv)
{
    Live--;
    free(pv);
}

static BOOL APIENTRY
SetPalette(DHPDEV dhpdev, PALOBJ *ppalo, FLONG fl, ULONG iStart, ULONG cColors)
{
    ULONG Colors[256], i;

    HOST_CHECK(Locked == 1 && dhpdev == (DHPDEV)0x5eed && fl == 0);
    HOST_CHECK(iStart + cColors <= 256);
    Sets++;
    First = iStart;
    Count = cColors;
    HOST_CHECK(PALOBJ_cGetColors(ppalo, iStart, cColors, Colors) == cColors);
    for (i = 0; i < cColors; i++)
        Clut[iStart + i] = *(PALETTEENTRY *)&Colors[i];
    return TRUE;
}

static PALETTEENTRY
Entry(ULONG i, BYTE Flags)
{
    return (PALETTEENTRY){ (BYTE)(i * 7 + 3), (BYTE)(i * 13 + 5), (BYTE)i, Flags };
}

static BOOL
Same(PALETTEENTRY a, PALETTEENTRY b)
{
    return a.peRed == b.peRed && a.peGreen == b.peGreen && a.peBlue == b.peBlue;
}

static VOID
Init(TEST_PALETTE *Test, ULONG Colors, BYTE Flags)
{
    ULONG i;

    RtlZeroMemory(Test, sizeof(*Test));
    Test->Palette.flFlags = PAL_INDEXED;
    Test->Palette.NumColors = Colors;
    Test->Palette.IndexedColors = Test->Colors;
    for (i = 0; i < Colors; i++)
        Test->Colors[i] = Entry(i, Flags);
}

static VOID
Reset(UINT Usage, ULONG Colors, BYTE Flags)
{
    ULONG i;

    Init(&ScreenPalette, 256, 0);
    for (i = 0; i < 256; i++)
        ScreenPalette.Colors[i] = (PALETTEENTRY){ (BYTE)i, (BYTE)i, (BYTE)i, 0 };
    RtlCopyMemory(Clut, ScreenPalette.Colors, sizeof(Clut));
    Init(&Logical, Colors, Flags);
    Init(&Third, 256, PC_RESERVED);
    RtlZeroMemory(&Device, sizeof(Device));
    Device.hsemDevLock = (HSEMAPHORE)&Device;
    Device.dhpdev = (DHPDEV)0x5eed;
    Device.gdiinfo.flRaster = RC_PALETTE;
    Device.DriverFunctions.SetPalette = SetPalette;
    Device.pSurface = &Screen;
    *(PPALETTE *)&Screen.ppal = &ScreenPalette.Palette;
    RtlZeroMemory(&Dc, sizeof(Dc));
    Dc.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE;
    Dc.dclevel.plfnt = &Font;
    Dc.dctype = DCTYPE_DIRECT;
    Dc.ppdev = &Device;
    Dc.dclevel.pSurface = &Screen;
    Dc.dclevel.ppal = &Logical.Palette;
    Dc.dclevel.hpal = (HPALETTE)&Logical;
    SystemPaletteUse = Usage;
    Sets = First = Count = Releases = 0;
}

static VOID
TestFullPalette(VOID)
{
    PALETTEENTRY Colors[4], Got[100];
    ULONG i, Time;

    Reset(SYSPAL_NOSTATIC256, 256, PC_RESERVED);
    HOST_CHECK(IntGdiRealizePalette((HDC)&Dc) == 256);
    HOST_CHECK(Sets == 1 && First == 0 && Count == 256);
    for (i = 0; i < 256; i++)
        HOST_CHECK_MSG(Same(Clut[i], Entry(i, 0)), "color %u is not at its own index", i);
    HOST_CHECK(ScreenPalette.Palette.ulTime == 1);
    HOST_CHECK(IntGdiRealizePalette((HDC)&Dc) == 0 && Sets == 1 && ScreenPalette.Palette.ulTime == 1);

    RtlFillMemory(Got, sizeof(Got), 0xff);
    HOST_CHECK(IntGetSystemPaletteEntries((HDC)&Dc, 200, 100, Got) == 56);
    for (i = 0; i < 56; i++)
        HOST_CHECK_MSG(Same(Got[i], Entry(200 + i, 0)) && Got[i].peFlags == 0, "system palette entry %u", 200 + i);
    HOST_CHECK(Got[56].peFlags == 0xff);
    HOST_CHECK(IntGetSystemPaletteEntries((HDC)&Dc, 256, 4, Got) == 0);
    HOST_CHECK(IntGetSystemPaletteEntries((HDC)&Dc, 300, 4, Got) == 0);

    for (i = 0; i < 4; i++)
        Colors[i] = Entry(100 + i, PC_RESERVED);
    Time = ScreenPalette.Palette.ulTime;
    HOST_CHECK(IntAnimatePalette((HPALETTE)&Logical, 20, 4, Colors) == 4);
    HOST_CHECK(Sets == 2 && First == 20 && Count == 4 && ScreenPalette.Palette.ulTime != Time);
    for (i = 0; i < 4; i++)
        HOST_CHECK_MSG(Same(Clut[20 + i], Colors[i]), "animated color %u", 20 + i);
    HOST_CHECK(Same(Clut[19], Entry(19, 0)) && Same(Clut[24], Entry(24, 0)));
    IntAnimatePalette((HPALETTE)&Logical, 20, 4, Colors);
    HOST_CHECK(Sets == 2);
    Colors[1] = Entry(50, PC_RESERVED);
    IntAnimatePalette((HPALETTE)&Third, 20, 4, Colors);
    HOST_CHECK(Sets == 2 && Releases == 3);
}

static VOID
TestSystemColors(VOID)
{
    ULONG i;

    Reset(SYSPAL_STATIC, 256, PC_NOCOLLAPSE);
    IntGdiRealizePalette((HDC)&Dc);
    HOST_CHECK(Sets == 1);
    for (i = 0; i < 10; i++)
        HOST_CHECK_MSG(Same(Clut[i], g_sysPalTemplate[i]) && Same(Clut[246 + i], g_sysPalTemplate[10 + i]), "system color %u is lost", i);
    HOST_CHECK(Same(Clut[10], Entry(0, 0)) && Same(Clut[245], Entry(235, 0)));

    Reset(SYSPAL_NOSTATIC, 256, PC_NOCOLLAPSE);
    IntGdiRealizePalette((HDC)&Dc);
    HOST_CHECK(Same(Clut[0], g_sysPalTemplate[0]) && Same(Clut[255], g_sysPalTemplate[19]));
    HOST_CHECK(Same(Clut[1], Entry(0, 0)) && Same(Clut[254], Entry(253, 0)));

    Reset(SYSPAL_STATIC, 3, 0);
    Logical.Colors[0] = g_sysPalTemplate[19];
    Logical.Colors[0].peFlags = 0;
    Logical.Colors[2] = Logical.Colors[1];
    IntGdiRealizePalette((HDC)&Dc);
    HOST_CHECK(Same(Clut[10], Entry(1, 0)) && Clut[11].peRed == 11);
    HOST_CHECK(Device.ajRealizedMap[0] == 255 && Device.ajRealizedMap[1] == 10 && Device.ajRealizedMap[2] == 10);

    Reset(SYSPAL_STATIC, 3, 0);
    Logical.Colors[0] = (PALETTEENTRY){ 77, 0, 0, PC_EXPLICIT };
    IntGdiRealizePalette((HDC)&Dc);
    HOST_CHECK(Device.ajRealizedMap[0] == 77 && Same(Clut[10], Entry(1, 0)));

    Reset(SYSPAL_STATIC, 1, 0);
    Logical.Colors[0] = ScreenPalette.Colors[50];
    IntGdiRealizePalette((HDC)&Dc);
    HOST_CHECK_MSG(Device.ajRealizedMap[0] == 10, "an entry that may still change is shared: %u", Device.ajRealizedMap[0]);

    Reset(SYSPAL_STATIC, 1, 0);
    Logical.Colors[0] = g_sysPalTemplate[19];
    Logical.Colors[0].peFlags = PC_NOCOLLAPSE;
    IntGdiRealizePalette((HDC)&Dc);
    HOST_CHECK_MSG(Device.ajRealizedMap[0] == 10, "a color that wants its own entry shares %u", Device.ajRealizedMap[0]);
}

static VOID
TestReservedColors(VOID)
{
    PALETTEENTRY Color = Entry(100, PC_RESERVED);

    Reset(SYSPAL_STATIC, 4, PC_RESERVED);
    Logical.Colors[2] = Logical.Colors[1];
    Logical.Colors[3] = Entry(1, 0);
    IntGdiRealizePalette((HDC)&Dc);
    HOST_CHECK(Device.ajRealizedMap[1] == 11 && Device.ajRealizedMap[2] == 12 && Device.ajRealizedMap[3] == 13);
    IntAnimatePalette((HPALETTE)&Logical, 1, 1, &Color);
    HOST_CHECK(Sets == 2 && First == 11 && Count == 1 && Same(Clut[11], Color) && Same(Clut[13], Entry(1, 0)));

    Reset(SYSPAL_STATIC, 256, PC_RESERVED);
    Logical.Colors[255] = g_sysPalTemplate[19];
    Logical.Colors[255].peFlags = PC_RESERVED;
    IntGdiRealizePalette((HDC)&Dc);
    HOST_CHECK_MSG(Device.ajRealizedMap[255] == 255, "the last color is shown as %u", Device.ajRealizedMap[255]);
    IntAnimatePalette((HPALETTE)&Logical, 255, 1, &Color);
    HOST_CHECK(Sets == 1 && Same(Clut[255], g_sysPalTemplate[19]));
}

static VOID
TestOtherDcs(VOID)
{
    Reset(SYSPAL_STATIC, 256, 0);
    Device.gdiinfo.flRaster = 0;
    HOST_CHECK(IntGdiRealizePalette((HDC)&Dc) == 0 && Sets == 0);
    Reset(SYSPAL_STATIC, 256, 0);
    Dc.dctype = DCTYPE_MEMORY;
    HOST_CHECK(IntGdiRealizePalette((HDC)&Dc) == 0 && Sets == 0);
}

static VOID
TestTranslation(VOID)
{
    EXLATEOBJ Xlate;

    Init(&Logical, 256, 0);
    Init(&Other, 256, PC_RESERVED);
    Logical.Colors[9] = Logical.Colors[5];
    Other.Colors[9] = Other.Colors[5];
    Allocations = Live = 0;
    EXLATEOBJ_vInitialize(&Xlate, &Logical.Palette, &Other.Palette, 0, 0, 0);
    HOST_CHECK((Xlate.xlo.flXlate & XO_TRIVIAL) && Allocations == 0);
    EXLATEOBJ_vCleanup(&Xlate);

    Other.Colors[200].peRed ^= 0x40;
    EXLATEOBJ_vInitialize(&Xlate, &Logical.Palette, &Other.Palette, 0, 0, 0);
    HOST_CHECK(!(Xlate.xlo.flXlate & XO_TRIVIAL) && Xlate.xlo.cEntries == 256 && Xlate.xlo.pulXlate[9] == 5);
    EXLATEOBJ_vCleanup(&Xlate);
    Init(&Other, 256, 0);
    Other.Colors[9] = Other.Colors[5];
    Other.Colors[200].peBlue ^= 0x40;
    EXLATEOBJ_vInitialize(&Xlate, &Logical.Palette, &Other.Palette, 0, 0, 0);
    HOST_CHECK(!(Xlate.xlo.flXlate & XO_TRIVIAL));
    EXLATEOBJ_vCleanup(&Xlate);
    Init(&Other, 256, 0);
    Other.Colors[9] = Other.Colors[5];
    Other.Palette.NumColors = 255;
    EXLATEOBJ_vInitialize(&Xlate, &Logical.Palette, &Other.Palette, 0, 0, 0);
    HOST_CHECK(!(Xlate.xlo.flXlate & XO_TRIVIAL) && Xlate.xlo.cEntries == 256);
    EXLATEOBJ_vCleanup(&Xlate);
    HOST_CHECK(Live == 0);
}

int
main(void)
{
    HOST_CHECK(SystemPaletteUse == SYSPAL_STATIC);
    TestFullPalette();
    TestSystemColors();
    TestReservedColors();
    TestOtherDcs();
    TestTranslation();
    return HOST_CHECK_DONE();
}
