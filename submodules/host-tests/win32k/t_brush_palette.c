/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device context realizes its brushes again after the palette of its surface changed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/engbrush.c"
#include "subsystems/win/win32k/gdi/ntgdi/dclife.c"
#include <hostrt.h>

static DC Dc;
static DC_ATTR Attributes;
static SURFACE Surface;
static PALETTE SurfacePalette, DcPalette;
static BRUSH Brush;
static ULONG Fills, Lines, Texts;

VOID NTAPI GDIOBJ_vReferenceObjectByPointer(POBJ pobj) { }
BOOLEAN DEVBMP_bIsDriverBitmap(PSURFACE psurf) { return FALSE; }
VOID FASTCALL DC_vUpdateFillBrush(PDC pdc) { Fills++; }
VOID FASTCALL DC_vUpdateLineBrush(PDC pdc) { Lines++; }
VOID FASTCALL DC_vUpdateTextBrush(PDC pdc) { Texts++; }

static VOID
Draw(const char *Case, ULONG Expected)
{
    Attributes.ulDirty_ = 0;
    Fills = Lines = Texts = 0;
    DC_vPrepareDCsForBlit(&Dc, NULL, NULL, NULL);
    HOST_CHECK_MSG(Fills == Expected && Lines == Expected && Texts == Expected, "%s: %u fill, %u line and %u text update(s), not %u", Case,
                   Fills, Lines, Texts, Expected);
    EBRUSHOBJ_vInit(&Dc.eboFill, &Brush, &Surface, 0, 0, &DcPalette);
}

int
main(void)
{
    Dc.dctype = DCTYPE_MEMORY;
    Dc.pdcattr = &Attributes;
    Dc.dclevel.pSurface = &Surface;
    Dc.dclevel.ppal = &DcPalette;
    *(PPALETTE *)&Surface.ppal = &SurfacePalette;
    Brush.flAttrs = BR_IS_NULL;
    SurfacePalette.ulTime = 3;
    Draw("a context without a realized brush", 0);
    Draw("nothing changed", 0);
    SurfacePalette.ulTime++;
    Draw("a new surface palette", 1);
    Draw("the surface palette is known", 0);
    DcPalette.ulTime++;
    Draw("a new palette of the context", 1);
    Draw("the palette of the context is known", 0);
    return HOST_CHECK_DONE();
}
