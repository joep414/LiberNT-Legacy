/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display driver gets the pattern of a brush top-down and in the right order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/engbrush.c"
#include <hostrt.h>

#define ROWS 8
#define STRIDE 4

typedef struct
{
    SURFACE Surface;
    BYTE Bits[ROWS * STRIDE];
} TEST_SURFACE;

static TEST_SURFACE Copies[2];
static ULONG Live, Locks, Calls;
static BOOL FailCreate, SameMask;
static BYTE Expected[ROWS];

HBITMAP APIENTRY
EngCreateBitmap(SIZEL sizl, LONG lWidth, ULONG iFormat, ULONG fl, PVOID pvBits)
{
    TEST_SURFACE *Copy = &Copies[Live];

    if (FailCreate)
        return NULL;
    HOST_CHECK(Live < 2 && (fl & BMF_TOPDOWN) && pvBits == NULL);
    HOST_CHECK(sizl.cx == 8 && sizl.cy == ROWS && iFormat == BMF_1BPP);
    memset(Copy->Bits, 0, sizeof(Copy->Bits));
    Copy->Surface.SurfObj.sizlBitmap = sizl;
    Copy->Surface.SurfObj.iBitmapFormat = iFormat;
    Copy->Surface.SurfObj.pvBits = Copy->Surface.SurfObj.pvScan0 = Copy->Bits;
    Copy->Surface.SurfObj.lDelta = STRIDE;
    Live++;
    return (HBITMAP)Copy;
}

BOOL APIENTRY
EngDeleteSurface(HSURF hsurf)
{
    HOST_CHECK(Live != 0 && ((TEST_SURFACE *)hsurf == &Copies[0] || (TEST_SURFACE *)hsurf == &Copies[1]));
    Live--;
    return TRUE;
}

PVOID NTAPI
GDIOBJ_ShareLockObj(HGDIOBJ hObj, DWORD ObjectType)
{
    Locks++;
    return &((TEST_SURFACE *)hObj)->Surface;
}

VOID NTAPI
GDIOBJ_vDereferenceObject(POBJ pobj)
{
    HOST_CHECK(Locks != 0);
    Locks--;
}

/* Walks the bits as the display drivers of XP do */
static VOID
ReadRows(SURFOBJ *pso, const char *Name)
{
    PBYTE Row = pso->pvScan0, End = Row + pso->lDelta * pso->sizlBitmap.cy;
    ULONG Rows = 0;

    for (; Row < End; Row += pso->lDelta, Rows++)
        HOST_CHECK_MSG(*Row == Expected[Rows], "%s row %u is 0x%02x, not 0x%02x", Name, Rows, *Row, Expected[Rows]);
    HOST_CHECK_MSG(Rows == ROWS, "the driver found %u row(s) of the %s, not %u", Rows, Name, ROWS);
}

static BOOL APIENTRY
DriverRealizeBrush(BRUSHOBJ *pbo, SURFOBJ *psoTarget, SURFOBJ *psoPattern, SURFOBJ *psoMask, XLATEOBJ *pxlo, ULONG iHatch)
{
    Calls++;
    HOST_CHECK(iHatch == 3);
    ReadRows(psoPattern, "pattern");
    if (psoMask)
        ReadRows(psoMask, "mask");
    HOST_CHECK((psoMask == psoPattern) == SameMask);
    return TRUE;
}

static VOID
Fill(TEST_SURFACE *Surface, BOOL BottomUp)
{
    SURFOBJ *pso = &Surface->Surface.SurfObj;
    LONG y;

    pso->sizlBitmap.cx = 8;
    pso->sizlBitmap.cy = ROWS;
    pso->iBitmapFormat = BMF_1BPP;
    pso->pvBits = Surface->Bits;
    pso->lDelta = BottomUp ? -STRIDE : STRIDE;
    pso->pvScan0 = BottomUp ? Surface->Bits + (ROWS - 1) * STRIDE : Surface->Bits;
    for (y = 0; y < ROWS; y++)
        ((PBYTE)pso->pvScan0)[y * pso->lDelta] = Expected[y];
}

int
main(void)
{
    static TEST_SURFACE Pattern, Mask;
    static SURFACE Target;
    static EBRUSHOBJ Brush;
    XLATEOBJ xlo;
    ULONG i;

    for (i = 0; i < ROWS; i++)
        Expected[i] = (BYTE)(0x11 * (i + 1));
    RtlZeroMemory(&xlo, sizeof(xlo));
    Brush.psurfTrg = &Target;

    for (i = 0; i < 4; i++)
    {
        Fill(&Pattern, i & 1);
        Fill(&Mask, i & 2);
        SameMask = FALSE;
        HOST_CHECK(EBRUSHOBJ_bCallRealizeBrush(&Brush, DriverRealizeBrush, &Pattern.Surface.SurfObj, &Mask.Surface.SurfObj, &xlo, 3));
        HOST_CHECK(EBRUSHOBJ_bCallRealizeBrush(&Brush, DriverRealizeBrush, &Pattern.Surface.SurfObj, NULL, &xlo, 3));
        SameMask = TRUE;
        HOST_CHECK(EBRUSHOBJ_bCallRealizeBrush(&Brush, DriverRealizeBrush, &Pattern.Surface.SurfObj, &Pattern.Surface.SurfObj, &xlo, 3));
        HOST_CHECK(Live == 0 && Locks == 0);
    }
    HOST_CHECK(Calls == 12);

    FailCreate = TRUE;
    Fill(&Pattern, TRUE);
    HOST_CHECK(!EBRUSHOBJ_bCallRealizeBrush(&Brush, DriverRealizeBrush, &Pattern.Surface.SurfObj, NULL, &xlo, 3));
    HOST_CHECK(Calls == 12 && Live == 0 && Locks == 0);
    return HOST_CHECK_DONE();
}
