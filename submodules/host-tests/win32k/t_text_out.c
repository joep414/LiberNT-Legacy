/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Text reaches the display driver as STROBJ and FONTOBJ glyph strings, and EngTextOut renders them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/textout.c"
#include "subsystems/win/win32k/gdi/eng/string.c"
#include "subsystems/win/win32k/gdi/eng/clip.c"
#include "subsystems/win/win32k/gdi/eng/mem.c"
#include "subsystems/win/win32k/gdi/eng/sort.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#define PanSynchronize PanSynchronizeUnderTest
#include "subsystems/win/win32k/gdi/eng/pandisp.c"
#undef PanSynchronize
#include <hostrt.h>
#include <stdio.h>

static char Log[4096];

static VOID Note(const char *What)
{
    strcat(Log, What);
    strcat(Log, ";");
}

static VOID Check(const char *Name, const char *Want)
{
    HOST_CHECK_MSG(strcmp(Log, Want) == 0, "%s: did \"%s\", should do \"%s\"", Name, Log, Want);
    Log[0] = 0;
}

static LONG Allocations(VOID)
{
    return (LONG)(HostPoolAllocations - HostPoolFrees);
}

VOID APIENTRY EngSetLastError(ULONG iError)
{
}

VOID NTAPI EXLATEOBJ_vInitialize(PEXLATEOBJ pexlo, PPALETTE ppalSrc, PPALETTE ppalDst, COLORREF crSrcBackColor,
                                 COLORREF crDstBackColor, COLORREF crDstForeColor)
{
    Note("xlate");
}

VOID NTAPI EXLATEOBJ_vCleanup(PEXLATEOBJ pexlo)
{
}

static SURFACE MaskSurface;

HBITMAP APIENTRY EngCreateBitmap(SIZEL sizl, LONG lWidth, ULONG iFormat, ULONG fl, PVOID pvBits)
{
    if (iFormat != BMF_8BPP || !(fl & BMF_TOPDOWN) || lWidth < sizl.cx || pvBits != NULL)
    {
        Note("bad mask format");
        return NULL;
    }
    MaskSurface.SurfObj.sizlBitmap = sizl;
    MaskSurface.SurfObj.lDelta = lWidth;
    MaskSurface.SurfObj.iBitmapFormat = iFormat;
    MaskSurface.SurfObj.pvScan0 = MaskSurface.SurfObj.pvBits = calloc(1, (size_t)lWidth * sizl.cy);
    return (HBITMAP)&MaskSurface;
}

SURFOBJ *APIENTRY EngLockSurface(HSURF hsurf)
{
    return &((SURFACE *)hsurf)->SurfObj;
}

VOID APIENTRY EngUnlockSurface(SURFOBJ *pso)
{
}

BOOL APIENTRY EngDeleteSurface(HSURF hsurf)
{
    free(((SURFACE *)hsurf)->SurfObj.pvBits);
    RtlZeroMemory(&MaskSurface, sizeof(MaskSurface));
    return TRUE;
}

BOOL APIENTRY EngBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo,
                        RECTL *prclTrg, POINTL *pptlSrc, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush, ROP4 rop4)
{
    char Text[96];

    snprintf(Text, sizeof(Text), "fill %ld,%ld,%ld,%ld color %lu rop %lx", (long)prclTrg->left, (long)prclTrg->top,
             (long)prclTrg->right, (long)prclTrg->bottom, (unsigned long)pbo->iSolidColor, (unsigned long)rop4);
    Note(Text);
    return TRUE;
}

BOOL APIENTRY IntEngMaskBlt(SURFOBJ *psoDest, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxloDest, XLATEOBJ *pxloSource,
                            RECTL *prclDest, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrushOrg, BOOL bSubpixel,
                            BOOL bStandardSmoothing)
{
    char Text[512];
    int n, x, y;

    n = snprintf(Text, sizeof(Text), "mask %ld,%ld,%ld,%ld from %ld,%ld color %lu %s%s:", (long)prclDest->left,
                 (long)prclDest->top, (long)prclDest->right, (long)prclDest->bottom, (long)pptlMask->x,
                 (long)pptlMask->y, (unsigned long)pbo->iSolidColor, bSubpixel ? "subpixel " : "",
                 bStandardSmoothing ? "gray" : "mono");
    for (y = 0; y < prclDest->bottom - prclDest->top && n < 480; y++)
    {
        n += snprintf(Text + n, sizeof(Text) - n, " ");
        for (x = 0; x < prclDest->right - prclDest->left && n < 480; x++)
            n += snprintf(Text + n, sizeof(Text) - n, "%02x",
                          ((BYTE *)psoMask->pvScan0)[(y + pptlMask->y) * psoMask->lDelta + x + pptlMask->x]);
    }
    Note(Text);
    return TRUE;
}

BOOL APIENTRY EngCopyBits(SURFOBJ *psoDest, SURFOBJ *psoSrc, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prclDest,
                          POINTL *pptlSrc)
{
    Note("pan sync");
    return TRUE;
}

static const SIZE Ppi = { 96, 96 };

static POINTL Pt(LONG x, LONG y)
{
    POINTL p = { x, y };
    return p;
}

static POINTQF Adv(LONGLONG x)
{
    POINTQF q;

    q.x.QuadPart = x;
    q.y.QuadPart = 0;
    return q;
}

static STROBJ *DriverString;
static FONTOBJ *DriverFont;
static CLIPOBJ *DriverClip;
static int DriverCaches, FontsDestroyed;
static BOOL DriverResult = TRUE;

static BOOL APIENTRY TestTextOut(SURFOBJ *pso, STROBJ *pstro, FONTOBJ *pfo, CLIPOBJ *pco, RECTL *prclExtra,
                                RECTL *prclOpaque, BRUSHOBJ *pboFore, BRUSHOBJ *pboOpaque, POINTL *pptlOrg, MIX mix)
{
    char Text[128];
    ULONG c;
    PGLYPHPOS pgp;
    BOOL bMore;

    snprintf(Text, sizeof(Text), "DrvTextOut mix %lx extra %s opaque %s fore %lu", (unsigned long)mix,
             prclExtra ? "set" : "null", prclOpaque ? "set" : "null", (unsigned long)pboFore->iSolidColor);
    Note(Text);
    DriverString = pstro;
    DriverFont = pfo;
    DriverClip = pco;
    STROBJ_vEnumStart(pstro);
    bMore = STROBJ_bEnum(pstro, &c, &pgp);
    snprintf(Text, sizeof(Text), "enum %lu more %d", (unsigned long)c, bMore);
    Note(Text);
    if (DriverCaches)
        pfo->pvConsumer = malloc(16);
    return DriverResult;
}

static VOID APIENTRY TestDestroyFont(FONTOBJ *pfo)
{
    Note("DrvDestroyFont");
    FontsDestroyed++;
    free(pfo->pvConsumer);
    pfo->pvConsumer = NULL;
}

static VOID TestPolicy(VOID)
{
    HOST_CHECK_MSG(EngpSelectTextGlyphs(FALSE, TRUE, FALSE, GCAPS_GRAY16) == EngpTextGlyphsGdi,
                   "plain GDI text without a hooked TestTextOut");
    HOST_CHECK_MSG(EngpSelectTextGlyphs(TRUE, TRUE, FALSE, 0) == EngpTextGlyphsMono, "monochrome text goes to TestTextOut");
    HOST_CHECK_MSG(EngpSelectTextGlyphs(TRUE, FALSE, TRUE, GCAPS_GRAY16) == EngpTextGlyphsGray16,
                   "antialiased text goes to a GCAPS_GRAY16 driver");
    HOST_CHECK_MSG(EngpSelectTextGlyphs(TRUE, FALSE, TRUE, 0) == EngpTextGlyphsGdi,
                   "antialiased text stays in GDI without GCAPS_GRAY16");
    HOST_CHECK_MSG(EngpSelectTextGlyphs(TRUE, FALSE, FALSE, GCAPS_GRAY16) == EngpTextGlyphsGdi,
                   "ClearType and other smoothing stay in GDI");
    HOST_CHECK_MSG(EngpGlyphRowBytes(10, FALSE) == 2 && EngpGlyphRowBytes(8, FALSE) == 1,
                   "monochrome glyph rows are byte aligned");
    HOST_CHECK_MSG(EngpGlyphRowBytes(3, TRUE) == 2 && EngpGlyphRowBytes(4, TRUE) == 2, "4 bpp glyph rows are byte aligned");
    HOST_CHECK_MSG(EngpGlyphBitsSize(10, 3, FALSE) == 24 && EngpGlyphBitsSize(1, 1, FALSE) == 20,
                   "glyph bits are DWORD padded");
}

static VOID TestMonochromeString(VOID)
{
    static const BYTE Coverage[3 * 12] =
    {
        0xFF, 0x00, 0x80, 0x7F, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x11, 0x22,
        0x00, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x33, 0x44,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x55, 0x66,
    };
    static const BYTE Dot[1] = { 0xFF };
    ESTROBJ estro;
    ULONG c;
    PGLYPHPOS pgp;
    GLYPHBITS *pgb;
    GLYPHDATA *pgd;
    PVOID pv;
    HGLYPH hg;
    FONTINFO fi;
    POINTQF w[2];
    FONTOBJ Foreign = { 0 };

    HOST_CHECK_MSG(ESTROBJ_bInit(&estro, 4, FO_TYPE_TRUETYPE, 1252, Ppi), "ESTROBJ_bInit");
    HOST_CHECK_MSG(ESTROBJ_bAddGlyph(&estro, Coverage, 12, 10, 3, Pt(1, -9), Pt(20, 30), Adv(7LL << 36)), "first glyph");
    HOST_CHECK_MSG(ESTROBJ_bAddGlyph(&estro, Dot, 1, 1, 1, Pt(0, -2), Pt(27, 30), Adv(2LL << 36)), "second glyph");
    ESTROBJ_vFinalize(&estro);

    HOST_CHECK_MSG(estro.StrObj.cGlyphs == 2, "the STROBJ counts its glyphs");
    HOST_CHECK_MSG(estro.StrObj.pgp != NULL, "the whole GLYPHPOS array is published");
    HOST_CHECK_MSG(estro.StrObj.ulCharInc == 0, "no fixed pitch is claimed");
    HOST_CHECK_MSG(estro.StrObj.rclBkGround.left == 21 && estro.StrObj.rclBkGround.top == 21 &&
                       estro.StrObj.rclBkGround.right == 31 && estro.StrObj.rclBkGround.bottom == 29,
                   "the background box bounds every glyph");
    HOST_CHECK_MSG(estro.FontObj.cxMax == 10, "cxMax is the widest glyph");
    HOST_CHECK_MSG(estro.FontObj.iUniq == 0, "the FONTOBJ is not cacheable across calls");
    HOST_CHECK_MSG(!(estro.FontObj.flFontType & FO_GRAY16), "the FONTOBJ reports monochrome glyphs");
    HOST_CHECK_MSG((estro.FontObj.flFontType & (FO_TYPE_RASTER | FO_TYPE_TRUETYPE)) == (FO_TYPE_RASTER | FO_TYPE_TRUETYPE),
                   "font type %#lx does not say that the glyphs are bitmaps", (unsigned long)estro.FontObj.flFontType);
    HOST_CHECK_MSG(STROBJ_dwGetCodePage(&estro.StrObj) == 1252, "the code page is kept");

    STROBJ_vEnumStart(&estro.StrObj);
    c = 99;
    pgp = NULL;
    HOST_CHECK_MSG(STROBJ_bEnum(&estro.StrObj, &c, &pgp) == FALSE, "STROBJ_bEnum returns the last batch");
    HOST_CHECK_MSG(c == 2 && pgp == estro.StrObj.pgp, "STROBJ_bEnum returns every glyph");
    HOST_CHECK_MSG(pgp != NULL && pgp[0].ptl.x == 20 && pgp[0].ptl.y == 30 && pgp[1].ptl.x == 27,
                   "positions are the character origins");
    if (pgp == NULL)
        return;
    c = 99;
    HOST_CHECK_MSG(STROBJ_bEnum(&estro.StrObj, &c, &pgp) == FALSE && c == 0, "a finished enumeration stays finished");
    STROBJ_vEnumStart(&estro.StrObj);
    c = 0;
    HOST_CHECK_MSG(STROBJ_bEnum(&estro.StrObj, &c, &pgp) == FALSE && c == 2, "STROBJ_vEnumStart restarts the enumeration");
    STROBJ_vEnumStart(&estro.StrObj);
    c = 0;
    HOST_CHECK_MSG(STROBJ_bEnumPositionsOnly(&estro.StrObj, &c, &pgp) == FALSE && c == 2 && pgp[1].ptl.x == 27,
                   "STROBJ_bEnumPositionsOnly");

    pgb = pgp[0].pgdf->pgb;
    HOST_CHECK_MSG(pgb->ptlOrigin.x == 1 && pgb->ptlOrigin.y == -9, "glyph origin");
    HOST_CHECK_MSG(pgb->sizlBitmap.cx == 10 && pgb->sizlBitmap.cy == 3, "glyph size");
    HOST_CHECK_MSG(pgb->aj[0] == 0xA0 && pgb->aj[1] == 0xC0 && pgb->aj[2] == 0x40 && pgb->aj[3] == 0x00 &&
                       pgb->aj[4] == 0x00 && pgb->aj[5] == 0x40,
                   "1 bpp rows, most significant bit leftmost, threshold at half coverage");
    HOST_CHECK_MSG(((ULONG_PTR)pgb & 3) == 0 && ((ULONG_PTR)pgp[1].pgdf->pgb & 3) == 0, "glyph bits are DWORD aligned");
    HOST_CHECK_MSG(pgp[1].pgdf->pgb->aj[0] == 0x80 && pgp[1].pgdf->pgb->ptlOrigin.y == -2, "the second glyph");

    hg = pgp[1].hg;
    pv = NULL;
    HOST_CHECK_MSG(FONTOBJ_cGetGlyphs(&estro.FontObj, FO_GLYPHBITS, 1, &hg, &pv) == 1, "FONTOBJ_cGetGlyphs bitmaps");
    pgd = pv;
    HOST_CHECK_MSG(pgd != NULL && pgd->gdf.pgb == pgp[1].pgdf->pgb && pgd->hg == hg,
                   "FONTOBJ_cGetGlyphs returns the glyph's GLYPHDATA");
    HOST_CHECK_MSG(FONTOBJ_cGetGlyphs(&estro.FontObj, FO_PATHOBJ, 1, &hg, &pv) == 0, "FONTOBJ_cGetGlyphs has no outlines");
    hg = 2;
    HOST_CHECK_MSG(FONTOBJ_cGetGlyphs(&estro.FontObj, FO_GLYPHBITS, 1, &hg, &pv) == 0,
                   "FONTOBJ_cGetGlyphs rejects an unknown handle");
    hg = 0;
    HOST_CHECK_MSG(FONTOBJ_cGetGlyphs(&Foreign, FO_GLYPHBITS, 1, &hg, &pv) == 0, "FONTOBJ_cGetGlyphs rejects another font");

    memset(&fi, 0xCC, sizeof(fi));
    FONTOBJ_vGetInfo(&estro.FontObj, sizeof(fi), &fi);
    HOST_CHECK_MSG(fi.cjThis == sizeof(fi) && fi.cjMaxGlyph1 == 24 && fi.cjMaxGlyph4 == 0 && fi.cGlyphsSupported == 2,
                   "FONTOBJ_vGetInfo");

    HOST_CHECK_MSG(STROBJ_bGetAdvanceWidths(&estro.StrObj, 0, 2, w) && w[0].x.QuadPart == (7LL << 36) &&
                       w[1].x.QuadPart == (2LL << 36),
                   "STROBJ_bGetAdvanceWidths");
    HOST_CHECK_MSG(!STROBJ_bGetAdvanceWidths(&estro.StrObj, 1, 2, w), "STROBJ_bGetAdvanceWidths past the string");
    HOST_CHECK_MSG(STROBJ_fxCharacterExtra(&estro.StrObj) == 0 && STROBJ_fxBreakExtra(&estro.StrObj) == 0,
                   "no extra spacing");

    ESTROBJ_vCleanup(&estro);
}

static VOID TestGlyphPart(VOID)
{
    static const BYTE Coverage[4 * 4] =
    {
        0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0xFF,
        0x00, 0xFF, 0x00, 0xFF,
        0xFF, 0x00, 0xFF, 0x00,
    };
    static const RECTL Part = { 1, 2, 4, 4 };
    ESTROBJ estro;
    GLYPHBITS *pgb;
    GLYPHDATA *pgd;

    HOST_CHECK_MSG(ESTROBJ_bInit(&estro, 1, FO_TYPE_TRUETYPE, 1252, Ppi), "ESTROBJ_bInit");
    HOST_CHECK_MSG(ESTROBJ_bAddGlyphPart(&estro, Coverage, 4, 4, 4, &Part, Pt(-3, -8), Pt(40, 50), Adv(5LL << 36)),
                   "a clipped glyph is added");
    ESTROBJ_vFinalize(&estro);

    HOST_CHECK_MSG(estro.StrObj.cGlyphs == 1, "one glyph");
    pgb = estro.StrObj.pgp[0].pgdf->pgb;
    pgd = &estro.pgd[0];
    HOST_CHECK_MSG(pgb->ptlOrigin.x == -2 && pgb->ptlOrigin.y == -6, "the origin moves to the visible part");
    HOST_CHECK_MSG(pgb->sizlBitmap.cx == 3 && pgb->sizlBitmap.cy == 2, "the bitmap is the visible part");
    HOST_CHECK_MSG(pgb->aj[0] == 0xA0 && pgb->aj[1] == 0x40, "the bits come from the visible rows and columns");
    HOST_CHECK_MSG(pgd->rclInk.left == -2 && pgd->rclInk.top == -6 && pgd->rclInk.right == 1 && pgd->rclInk.bottom == -4,
                   "the ink box is the visible part");
    HOST_CHECK_MSG(estro.StrObj.pgp[0].ptl.x == 40 && estro.StrObj.pgp[0].ptl.y == 50,
                   "the character origin is not clipped");
    HOST_CHECK_MSG(estro.StrObj.rclBkGround.left == 38 && estro.StrObj.rclBkGround.top == 44 &&
                       estro.StrObj.rclBkGround.right == 41 && estro.StrObj.rclBkGround.bottom == 46,
                   "the background box bounds the visible part");

    ESTROBJ_vCleanup(&estro);
}

static VOID TestGray16(VOID)
{
    static const BYTE Coverage[2 * 4] = { 0x00, 0xFF, 0x88, 0x00, 0x11, 0x77, 0xEE, 0x00 };
    ESTROBJ estro;
    GLYPHBITS *pgb;
    FONTINFO fi;

    HOST_CHECK_MSG(ESTROBJ_bInit(&estro, 1, FO_TYPE_TRUETYPE | FO_GRAY16, 0, Ppi), "ESTROBJ_bInit gray");
    HOST_CHECK_MSG((estro.FontObj.flFontType & (FO_TYPE_RASTER | FO_GRAY16)) == (FO_TYPE_RASTER | FO_GRAY16),
                   "font type %#lx does not say that the gray glyphs are bitmaps", (unsigned long)estro.FontObj.flFontType);
    HOST_CHECK_MSG(ESTROBJ_bAddGlyph(&estro, Coverage, 4, 3, 2, Pt(0, 0), Pt(0, 0), Adv(0)), "gray glyph");
    ESTROBJ_vFinalize(&estro);
    pgb = estro.pgp[0].pgdf->pgb;
    HOST_CHECK_MSG(pgb->aj[0] == 0x0F && pgb->aj[1] == 0x80 && pgb->aj[2] == 0x17 && pgb->aj[3] == 0xE0,
                   "4 bpp alpha, high nibble leftmost, 0..15");
    FONTOBJ_vGetInfo(&estro.FontObj, sizeof(fi), &fi);
    HOST_CHECK_MSG(fi.cjMaxGlyph4 == 20 && fi.cjMaxGlyph1 == 0, "FONTOBJ_vGetInfo gray");
    ESTROBJ_vCleanup(&estro);
}

static VOID TestManyGlyphs(VOID)
{
    static BYTE Coverage[32 * 32];
    ESTROBJ estro;
    ULONG i;
    BOOL Ok = TRUE;
    LONG Before = Allocations();

    memset(Coverage, 0xFF, sizeof(Coverage));
    HOST_CHECK_MSG(ESTROBJ_bInit(&estro, 300, FO_TYPE_TRUETYPE, 0, Ppi), "ESTROBJ_bInit many");
    for (i = 0; i < 300; i++)
        Ok &= ESTROBJ_bAddGlyph(&estro, Coverage, 32, 32, 32, Pt(0, -32), Pt(i * 33, 40), Adv(0));
    HOST_CHECK_MSG(Ok, "the glyph bits grow past their first buffer");
    ESTROBJ_vFinalize(&estro);
    for (i = 0; i < 300; i++)
    {
        GLYPHBITS *pgb = estro.pgp[i].pgdf->pgb;
        Ok &= pgb->sizlBitmap.cx == 32 && pgb->ptlOrigin.y == -32 && pgb->aj[0] == 0xFF && pgb->aj[127] == 0xFF &&
              (PBYTE)pgb >= estro.pjBits &&
              (PBYTE)pgb + EngpGlyphBitsSize(32, 32, FALSE) <= estro.pjBits + estro.cjBitsUsed;
    }
    HOST_CHECK_MSG(Ok, "every glyph points into the final buffer");
    ESTROBJ_vCleanup(&estro);
    HOST_CHECK_MSG(Allocations() == Before, "no leak after growth");

    HostPoolFailAfter = 0;
    HOST_CHECK_MSG(!ESTROBJ_bInit(&estro, 4, FO_TYPE_TRUETYPE, 0, Ppi), "ESTROBJ_bInit reports allocation failure");
    HostPoolFailAfter = 1;
    HOST_CHECK_MSG(!ESTROBJ_bInit(&estro, 4, FO_TYPE_TRUETYPE, 0, Ppi),
                   "ESTROBJ_bInit reports the second allocation failing");
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Allocations() == Before, "no leak after a failed init");
    HOST_CHECK_MSG(ESTROBJ_bInit(&estro, 4, FO_TYPE_TRUETYPE, 0, Ppi), "ESTROBJ_bInit again");
    HostPoolFailAfter = 0;
    HOST_CHECK_MSG(!ESTROBJ_bAddGlyph(&estro, Coverage, 32, 32, 32, Pt(0, 0), Pt(0, 0), Adv(0)),
                   "ESTROBJ_bAddGlyph reports allocation failure");
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(estro.StrObj.cGlyphs == 0, "a failed glyph is not counted");
    ESTROBJ_vCleanup(&estro);
    HOST_CHECK_MSG(Allocations() == Before, "no leak after a failed glyph");
}

static VOID TestDriverCall(VOID)
{
    static const BYTE Dot[1] = { 0xFF };
    static PDEVOBJ Device;
    static SURFACE Screen;
    static PALETTE Palette;
    ESTROBJ estro;
    CLIPOBJ Clip = { 0 };
    BRUSHOBJ Fore = { 5 }, Back = { 9 };
    POINTL Org = { 0, 0 };

    Device.DriverFunctions.TextOut = TestTextOut;
    Device.DriverFunctions.DestroyFont = TestDestroyFont;
    Screen.SurfObj.hdev = (HDEV)&Device;
    Screen.flags = HOOK_TEXTOUT;
    *(PPALETTE *)&Screen.ppal = &Palette;

    ESTROBJ_bInit(&estro, 1, FO_TYPE_TRUETYPE, 0, Ppi);
    ESTROBJ_bAddGlyph(&estro, Dot, 1, 1, 1, Pt(0, 0), Pt(3, 4), Adv(0));
    ESTROBJ_vFinalize(&estro);
    HOST_CHECK_MSG(IntEngTextOut(&Screen.SurfObj, &estro, &Clip, &Fore, &Back, &Org), "IntEngTextOut");
    Check("TestTextOut gets the whole string with the copy mix and no opaque rectangle",
          "DrvTextOut mix d0d extra null opaque null fore 5;enum 1 more 0;");
    HOST_CHECK_MSG(DriverString == &estro.StrObj && DriverFont == &estro.FontObj && DriverClip == &Clip,
                   "TestTextOut gets the STROBJ, FONTOBJ and clip");

    DriverCaches = 1;
    HOST_CHECK_MSG(IntEngTextOut(&Screen.SurfObj, &estro, &Clip, &Fore, &Back, &Org), "IntEngTextOut with a caching driver");
    Check("a driver's font cache is released after the call",
          "DrvTextOut mix d0d extra null opaque null fore 5;enum 1 more 0;DrvDestroyFont;");
    HOST_CHECK_MSG(estro.FontObj.pvConsumer == NULL && FontsDestroyed == 1, "pvConsumer is cleared");
    DriverCaches = 0;

    DriverResult = FALSE;
    HOST_CHECK_MSG(!IntEngTextOut(&Screen.SurfObj, &estro, &Clip, &Fore, &Back, &Org), "a TestTextOut failure is reported");
    Log[0] = 0;
    DriverResult = TRUE;
    ESTROBJ_vCleanup(&estro);
}

static VOID TestEngTextOut(VOID)
{
    static const BYTE Coverage[2 * 3] = { 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00 };
    static const BYTE Gray[1 * 2] = { 0x88, 0xFF };
    static SURFACE Screen;
    static PALETTE Palette;
    ESTROBJ estro;
    CLIPOBJ Clip = { 0 };
    BRUSHOBJ Fore = { 5 }, Back = { 9 };
    POINTL Org = { 0, 0 };
    RECTL Opaque = { 0, 0, 40, 20 };
    LONG Before = Allocations();

    Screen.SurfObj.iType = STYPE_BITMAP;
    Screen.SurfObj.sizlBitmap.cx = 64;
    Screen.SurfObj.sizlBitmap.cy = 64;
    *(PPALETTE *)&Screen.ppal = &Palette;

    ESTROBJ_bInit(&estro, 3, FO_TYPE_TRUETYPE, 0, Ppi);
    ESTROBJ_bAddGlyph(&estro, Coverage, 3, 3, 2, Pt(1, -2), Pt(10, 12), Adv(0));
    ESTROBJ_bAddGlyph(&estro, Coverage, 3, 3, 2, Pt(-2, -1), Pt(1, 0), Adv(0));
    ESTROBJ_vFinalize(&estro);

    HOST_CHECK_MSG(EngTextOut(&Screen.SurfObj, &estro.StrObj, &estro.FontObj, &Clip, NULL, &Opaque, &Fore, &Back, &Org,
                              0x0D0D),
                   "EngTextOut");
    Check("EngTextOut paints the opaque rectangle, then every glyph through its mask",
          "fill 0,0,40,20 color 9 rop f0f0;xlate;xlate;mask 11,10,14,12 from 0,0 color 5 mono: ff00ff 00ff00;"
          "mask 0,0,2,1 from 1,1 color 5 mono: ff00;");

    Screen.SurfObj.iType = STYPE_DEVBITMAP;
    HOST_CHECK_MSG(!EngTextOut(&Screen.SurfObj, &estro.StrObj, &estro.FontObj, &Clip, NULL, NULL, &Fore, &Back, &Org,
                               0x0D0D),
                   "EngTextOut refuses a device-managed surface");
    Check("nothing drawn on a device-managed surface", "");
    Screen.SurfObj.iType = STYPE_BITMAP;

    HOST_CHECK_MSG(!EngTextOut(&Screen.SurfObj, &estro.StrObj, &estro.FontObj, &Clip, NULL, NULL, &Fore, &Back, &Org,
                               0x0D07),
                   "EngTextOut refuses a mix it cannot render");
    Check("nothing drawn with another mix", "");

    estro.StrObj.ulCharInc = 6;
    HOST_CHECK_MSG(EngTextOut(&Screen.SurfObj, &estro.StrObj, &estro.FontObj, &Clip, NULL, NULL, &Fore, &Back, &Org,
                              0x0D0D),
                   "EngTextOut fixed pitch");
    Check("fixed pitch places the glyphs after the first by ulCharInc",
          "xlate;xlate;mask 11,10,14,12 from 0,0 color 5 mono: ff00ff 00ff00;mask 14,11,17,13 from 0,0 color 5 mono: ff00ff 00ff00;");
    estro.StrObj.ulCharInc = 0;
    ESTROBJ_vCleanup(&estro);

    ESTROBJ_bInit(&estro, 1, FO_TYPE_TRUETYPE | FO_GRAY16, 0, Ppi);
    ESTROBJ_bAddGlyph(&estro, Gray, 2, 2, 1, Pt(0, 0), Pt(5, 5), Adv(0));
    ESTROBJ_vFinalize(&estro);
    HOST_CHECK_MSG(EngTextOut(&Screen.SurfObj, &estro.StrObj, &estro.FontObj, &Clip, NULL, NULL, &Fore, &Back, &Org,
                              0x0D0D),
                   "EngTextOut gray");
    Check("4 bpp alpha becomes 8 bit coverage", "xlate;xlate;mask 5,5,7,6 from 0,0 color 5 gray: 88ff;");
    ESTROBJ_vCleanup(&estro);
    HOST_CHECK_MSG(Allocations() == Before, "no leak after EngTextOut");
}

static VOID TestPanTextOut(VOID)
{
    static const BYTE Dot[1] = { 0xFF };
    static SURFACE Device, Shadow;
    static PALETTE Palette;
    static PANDEV Pan;
    ESTROBJ estro;
    CLIPOBJ Clip = { 0 };
    BRUSHOBJ Fore = { 5 }, Back = { 9 };
    POINTL Org = { 0, 0 };

    Shadow.SurfObj.iType = STYPE_BITMAP;
    Shadow.SurfObj.sizlBitmap.cx = 16;
    Shadow.SurfObj.sizlBitmap.cy = 16;
    *(PPALETTE *)&Shadow.ppal = &Palette;
    Pan.psoShadow = &Shadow.SurfObj;
    Device.SurfObj.iType = STYPE_DEVICE;
    Device.SurfObj.dhpdev = (DHPDEV)&Pan;
    gPan = (DHPDEV)&Pan;

    ESTROBJ_bInit(&estro, 1, FO_TYPE_TRUETYPE, 0, Ppi);
    ESTROBJ_bAddGlyph(&estro, Dot, 1, 1, 1, Pt(0, 0), Pt(3, 4), Adv(0));
    ESTROBJ_vFinalize(&estro);
    HOST_CHECK_MSG(PanTextOut(&Device.SurfObj, &estro.StrObj, &estro.FontObj, &Clip, NULL, NULL, &Fore, &Back, &Org, 0x0D0D),
                   "PanTextOut");
    Check("the panning display draws text in its shadow surface, then shows it",
          "xlate;xlate;mask 3,4,4,5 from 0,0 color 5 mono: ff;pan sync;");
    ESTROBJ_vCleanup(&estro);
}

static VOID TestClipIntersect(VOID)
{
    static RECTL Rects[3] = { { 0, 0, 10, 10 }, { 20, 0, 30, 10 }, { 0, 10, 30, 20 } };
    XCLIPOBJ Dc = { 0 }, Out;
    RECTL r = { 5, 5, 25, 15 }, Far = { 50, 50, 60, 60 }, Inside = { 2, 2, 4, 4 };
    ULONG c;
    LONG Before = Allocations();

    Dc.iDComplexity = DC_COMPLEX;
    Dc.rclBounds.right = 30;
    Dc.rclBounds.bottom = 20;
    Dc.Rects = Rects;
    Dc.RectCount = 3;
    HOST_CHECK_MSG(IntEngIntersectClipRect(&Out, &Dc, &r, &c), "IntEngIntersectClipRect");
    HOST_CHECK_MSG(c == 3 && Out.iDComplexity == DC_COMPLEX && Out.RectCount == 3 && Out.Rects[0].left == 5 &&
                       Out.Rects[0].top == 5 && Out.Rects[0].right == 10 && Out.Rects[0].bottom == 10 &&
                       Out.Rects[1].left == 20 && Out.Rects[1].right == 25 && Out.Rects[2].left == 5 &&
                       Out.Rects[2].top == 10 && Out.Rects[2].right == 25 && Out.Rects[2].bottom == 15 &&
                       Out.rclBounds.left == 5 && Out.rclBounds.top == 5 && Out.rclBounds.right == 25 &&
                       Out.rclBounds.bottom == 15,
                   "the clipped region keeps the DC's shape");
    IntEngFreeClipResources(&Out);
    HOST_CHECK_MSG(IntEngIntersectClipRect(&Out, &Dc, &Inside, &c), "IntEngIntersectClipRect one rectangle");
    HOST_CHECK_MSG(c == 1 && Out.iDComplexity == DC_RECT && Out.rclBounds.left == 2 && Out.rclBounds.right == 4,
                   "one rectangle stays a rectangle");
    IntEngFreeClipResources(&Out);
    HOST_CHECK_MSG(IntEngIntersectClipRect(&Out, &Dc, &Far, &c), "IntEngIntersectClipRect disjoint");
    HOST_CHECK_MSG(c == 0, "a disjoint rectangle clips everything");
    IntEngFreeClipResources(&Out);
    Dc.iDComplexity = DC_RECT;
    HOST_CHECK_MSG(IntEngIntersectClipRect(&Out, &Dc, &r, &c), "IntEngIntersectClipRect with a rectangular DC");
    HOST_CHECK_MSG(c == 1 && Out.rclBounds.left == 5 && Out.rclBounds.right == 25 && Out.rclBounds.bottom == 15,
                   "a rectangular DC clips to the intersection");
    IntEngFreeClipResources(&Out);
    Dc.iDComplexity = DC_COMPLEX;
    HostPoolFailAfter = 0;
    HOST_CHECK_MSG(!IntEngIntersectClipRect(&Out, &Dc, &r, &c), "IntEngIntersectClipRect reports allocation failure");
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Allocations() == Before, "no leak after clip intersection");
}

int main(void)
{
    TestPolicy();
    TestMonochromeString();
    TestGlyphPart();
    TestGray16();
    TestManyGlyphs();
    TestDriverCall();
    TestEngTextOut();
    TestPanTextOut();
    TestClipIntersect();
    return HOST_CHECK_DONE();
}
