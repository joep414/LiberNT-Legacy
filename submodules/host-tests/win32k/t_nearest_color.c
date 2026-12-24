/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Colors drawn to a 256-color surface get the nearest palette entry without a palette search per pixel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/ntgdi/palette.c"

static ULONG Searches;

static ULONG
CountedSearch(PPALETTE ppal, ULONG iColor)
{
    Searches++;
    return PALETTE_ulGetNearestPaletteIndex(ppal, iColor);
}

#define PALETTE_ulGetNearestPaletteIndex CountedSearch
#include "subsystems/win/win32k/gdi/eng/xlateobj.c"
#undef PALETTE_ulGetNearestPaletteIndex
#include <hostrt.h>

typedef struct _TEST_PALETTE
{
    PALETTE Palette;
    PALETTEENTRY Colors[1024];
} TEST_PALETTE;

static TEST_PALETTE Target;
static PALETTE Bgr;
static ULONG Live;
static BOOL FailAllocations;
HGDIOBJ StockObjects[NB_STOCK_OBJECTS];

PVOID APIENTRY
EngAllocMem(ULONG fl, ULONG cjMemSize, ULONG ulTag)
{
    PVOID Memory;

    if (FailAllocations)
        return NULL;
    Memory = malloc(cjMemSize);
    memset(Memory, (fl & FL_ZERO_MEMORY) ? 0 : 0xCC, cjMemSize);
    Live++;
    return Memory;
}

VOID APIENTRY
EngFreeMem(PVOID pv)
{
    HOST_CHECK(pv != NULL && Live != 0);
    Live--;
    free(pv);
}

static ULONG
Random(VOID)
{
    static ULONG State = 0x12345678;

    State ^= State << 13;
    State ^= State >> 17;
    State ^= State << 5;
    return State;
}

/* The first entry with the smallest squared distance */
static ULONG
Reference(ULONG Color)
{
    ULONG i, Best = 0;
    LONG r, g, b, Distance, Smallest = MAXLONG;

    for (i = 0; i < Target.Palette.NumColors; i++)
    {
        r = (LONG)(Color & 0xFF) - Target.Colors[i].peRed;
        g = (LONG)((Color >> 8) & 0xFF) - Target.Colors[i].peGreen;
        b = (LONG)((Color >> 16) & 0xFF) - Target.Colors[i].peBlue;
        Distance = r * r + g * g + b * b;
        if (Distance < Smallest)
        {
            Smallest = Distance;
            Best = i;
        }
    }
    return Best;
}

static VOID
SetTarget(ULONG Colors, BOOL Coarse)
{
    ULONG i, Value;

    RtlZeroMemory(&Target, sizeof(Target));
    Target.Palette.flFlags = PAL_INDEXED;
    Target.Palette.NumColors = Colors;
    Target.Palette.IndexedColors = Target.Colors;
    for (i = 0; i < Colors; i++)
    {
        Value = Coarse ? Random() & 0xC0C0C0 : Random();
        Target.Colors[i] = (PALETTEENTRY){ (BYTE)Value, (BYTE)(Value >> 8), (BYTE)(Value >> 16), (BYTE)(Value >> 24) };
    }
}

static VOID
TestSearch(VOID)
{
    static const ULONG Corners[] = { 0, 0xFFFFFF, 0xFF, 0xFF00, 0xFF0000, 0xFF00FF, 0xAA000000, 0xFFFFFFFF };
    static const ULONG Sizes[] = { 1, 2, 16, 255, 256, 1024 };
    ULONG Size, i, Color, Index, Bad = 0;

    for (Size = 0; Size < 2 * RTL_NUMBER_OF(Sizes); Size++)
    {
        SetTarget(Sizes[Size / 2], Size & 1);
        for (i = 0; i < 4000; i++)
        {
            Color = i < RTL_NUMBER_OF(Corners) ? Corners[i] : Random();
            Index = PALETTE_ulGetNearestPaletteIndex(&Target.Palette, Color);
            Bad += Index != Reference(Color);
        }
    }
    HOST_CHECK_MSG(Bad == 0, "%u colors got another entry than the nearest", (unsigned)Bad);
}

static VOID
TestTranslation(PPALETTE Source, ULONG Colors, BOOL Quantized, BOOL Fail)
{
    static ULONG Pixels[4096];
    ULONG Distinct = Fail ? 64 : 200, i, Color, Bad = 0;
    EXLATEOBJ Translation;

    SetTarget(Colors, FALSE);
    FailAllocations = Fail;
    Pixels[0] = 0;
    for (i = 1; i < Distinct; i++)
        Pixels[i] = Random();
    for (; i < RTL_NUMBER_OF(Pixels); i++)
        Pixels[i] = Pixels[Random() % Distinct] & 0xFFFFFF;

    EXLATEOBJ_vInitialize(&Translation, Source, &Target.Palette, 0, 0, 0);
    Searches = 0;
    for (i = 0; i < RTL_NUMBER_OF(Pixels); i++)
    {
        Color = Pixels[i];
        if (Source == &Bgr)
            Color = ((Color & 0xFF) << 16) | (Color & 0xFF00) | ((Color >> 16) & 0xFF);
        if (Quantized)
            Color = (Color & 0xF8F8F8) | 0x040404;
        Bad += XLATEOBJ_iXlate(&Translation.xlo, Pixels[i]) != Reference(Color);
    }
    HOST_CHECK_MSG(Bad == 0, "%u of %u pixels got another color", (unsigned)Bad, (unsigned)RTL_NUMBER_OF(Pixels));
    if (!Fail && Colors <= 256)
    {
        HOST_CHECK_MSG(Searches <= 4 * Distinct, "%u palette searches for %u pixels of %u colors",
                       (unsigned)Searches, (unsigned)RTL_NUMBER_OF(Pixels), (unsigned)Distinct);
    }
    EXLATEOBJ_vCleanup(&Translation);
    HOST_CHECK(Live == 0);
    EXLATEOBJ_vCleanup(&Translation);
    HOST_CHECK(Live == 0);
    FailAllocations = FALSE;
}

/* A palette that changes between two drawings changes the result of the second one */
static VOID
TestPaletteChange(VOID)
{
    EXLATEOBJ Translation;
    ULONG Round, i, Color, Bad = 0;

    for (Round = 0; Round < 4; Round++)
    {
        SetTarget(256, FALSE);
        EXLATEOBJ_vInitialize(&Translation, &gpalRGB, &Target.Palette, 0, 0, 0);
        for (i = 0; i < 1000; i++)
        {
            Color = (i % 50) * 0x050301;
            Bad += XLATEOBJ_iXlate(&Translation.xlo, Color) != Reference(Color);
        }
        EXLATEOBJ_vCleanup(&Translation);
    }
    HOST_CHECK_MSG(Bad == 0, "%u colors kept the entry of an earlier palette", (unsigned)Bad);
    HOST_CHECK(Live == 0);
}

static VOID
TestSingleColor(VOID)
{
    EXLATEOBJ Translation;

    SetTarget(256, FALSE);
    EXLATEOBJ_vInitialize(&Translation, &gpalRGB, &Target.Palette, 0, 0, 0);
    HOST_CHECK(XLATEOBJ_iXlate(&Translation.xlo, 0x123456) == Reference(0x123456));
    HOST_CHECK_MSG(Live == 0, "One color took %u allocations", (unsigned)Live);
    EXLATEOBJ_vCleanup(&Translation);
}

int main(void)
{
    gpalRGB.flFlags = PAL_RGB | PAL_BITFIELDS;
    gpalRGB.RedMask = 0xFF;
    gpalRGB.GreenMask = 0xFF00;
    gpalRGB.BlueMask = 0xFF0000;
    Bgr.flFlags = PAL_BGR | PAL_BITFIELDS;
    Bgr.RedMask = 0xFF0000;
    Bgr.GreenMask = 0xFF00;
    Bgr.BlueMask = 0xFF;

    TestSearch();
    TestTranslation(&gpalRGB, 256, FALSE, FALSE);
    TestTranslation(&Bgr, 256, TRUE, FALSE);
    TestTranslation(&gpalRGB, 16, FALSE, FALSE);
    TestTranslation(&Bgr, 16, FALSE, FALSE);
    TestTranslation(&gpalRGB, 1024, FALSE, FALSE);
    TestTranslation(&gpalRGB, 256, FALSE, TRUE);
    TestPaletteChange();
    TestSingleColor();
    return HOST_CHECK_DONE();
}
